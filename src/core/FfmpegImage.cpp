#include "core/FfmpegImage.h"

#include <QCoreApplication>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <utility>

namespace FfmpegImage {

namespace {

#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS) || defined(Q_OS_WASM)
constexpr bool kCanRunPrograms = false;
#else
constexpr bool kCanRunPrograms = true;
#endif

// Lo que tiene este FFmpeg: decodificadores y codificadores de vídeo, formatos de salida y filtros
// (los dos últimos solo se preguntan si hacen falta).
struct Capabilities {
    bool codecsLoaded = false, muxersLoaded = false, filtersLoaded = false;
    QSet<QString> decoders, encoders, muxers, filters;
};

QMutex& capabilitiesMutex()
{
    static QMutex mutex;
    return mutex;
}

Capabilities& capabilities()
{
    static Capabilities c;
    return c;
}

// Ejecuta ffmpeg y espera a que termine (sin ventana de consola: QProcess la oculta en Windows).
bool run(const QStringList& args, int timeoutMs, QByteArray* out = nullptr, QByteArray* err = nullptr)
{
    const QString ffmpeg = executable();
    if (ffmpeg.isEmpty())
        return false;
    QProcess process;
    process.setProgram(ffmpeg);
    process.setArguments(args);
    process.setStandardInputFile(QProcess::nullDevice());
    process.start(QIODevice::ReadOnly);
    if (!process.waitForStarted(10000))
        return false;
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(3000);
        return false;
    }
    if (out)
        *out = process.readAllStandardOutput();
    if (err)
        *err = process.readAllStandardError();
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

// Los nombres de «(decoders: a b c)» en una línea de «ffmpeg -codecs».
QStringList namesAfter(const QString& line, QLatin1String key)
{
    const qsizetype at = line.indexOf(key);
    if (at < 0)
        return {};
    const qsizetype start = at + key.size();
    const qsizetype end = line.indexOf(QLatin1Char(')'), start);
    return line.mid(start, end < 0 ? -1 : end - start).split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

// (Con el mutex tomado.)
void loadCodecs(Capabilities& c)
{
    c.codecsLoaded = true;
    QByteArray out;
    if (!run({QStringLiteral("-hide_banner"), QStringLiteral("-codecs")}, 15000, &out))
        return;
    // « DEVILS jpegxl   JPEG XL (decoders: libjxl) (encoders: libjxl)»: sin lista, el códec se llama
    // como su decodificador y su codificador.
    for (const QString& raw : QString::fromUtf8(out).split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        const QStringList parts = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() < 2 || parts[0].size() != 6 || parts[0][2] != QLatin1Char('V') || parts[1] == QLatin1String("="))
            continue;
        if (parts[0][0] == QLatin1Char('D')) {
            const QStringList names = namesAfter(line, QLatin1String("(decoders: "));
            for (const QString& n : names.isEmpty() ? QStringList{parts[1]} : names)
                c.decoders.insert(n);
        }
        if (parts[0][1] == QLatin1Char('E')) {
            const QStringList names = namesAfter(line, QLatin1String("(encoders: "));
            for (const QString& n : names.isEmpty() ? QStringList{parts[1]} : names)
                c.encoders.insert(n);
        }
    }
}

void loadMuxers(Capabilities& c)
{
    c.muxersLoaded = true;
    QByteArray out;
    if (!run({QStringLiteral("-hide_banner"), QStringLiteral("-muxers")}, 15000, &out))
        return;
    // « E  avif            AVIF».
    for (const QString& raw : QString::fromUtf8(out).split(QLatin1Char('\n'))) {
        const QStringList parts = raw.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 2 && parts[0].size() <= 3 && parts[0].contains(QLatin1Char('E')) && parts[1] != QLatin1String("="))
            for (const QString& n : parts[1].split(QLatin1Char(',')))
                c.muxers.insert(n);
    }
}

void loadFilters(Capabilities& c)
{
    c.filtersLoaded = true;
    QByteArray out;
    if (!run({QStringLiteral("-hide_banner"), QStringLiteral("-filters")}, 15000, &out))
        return;
    // « TSC zscale            V->V       Apply resizing...».
    for (const QString& raw : QString::fromUtf8(out).split(QLatin1Char('\n'))) {
        const QStringList parts = raw.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 3 && parts[2].contains(QLatin1String("->")))
            c.filters.insert(parts[1]);
    }
}

bool known(const QString& suffix)
{
    static const QStringList all{QStringLiteral("avif"), QStringLiteral("heic"), QStringLiteral("jxl"), QStringLiteral("exr"),
                                 QStringLiteral("jp2")};
    return all.contains(suffix);
}

// Lo que hace falta para leer o escribir 'suffix' (con el mutex tomado). OpenEXR guarda la luz
// lineal: sin zscale no se puede pasar a sRGB y saldría oscura.
bool supports(const QString& suffix, bool writing)
{
    Capabilities& c = capabilities();
    if (!c.codecsLoaded)
        loadCodecs(c);
    if (suffix == QLatin1String("exr") && !c.filtersLoaded)
        loadFilters(c);
    if (writing && suffix == QLatin1String("avif") && !c.muxersLoaded)
        loadMuxers(c);
    if (suffix == QLatin1String("avif"))
        return writing ? c.encoders.contains(QStringLiteral("libaom-av1")) && c.muxers.contains(QStringLiteral("avif"))
                       : c.decoders.contains(QStringLiteral("libdav1d")) || c.decoders.contains(QStringLiteral("libaom-av1"));
    if (suffix == QLatin1String("heic"))
        return !writing && c.decoders.contains(QStringLiteral("hevc"));
    if (suffix == QLatin1String("jxl"))
        return (writing ? c.encoders : c.decoders).contains(QStringLiteral("libjxl"));
    if (suffix == QLatin1String("exr"))
        return (writing ? c.encoders : c.decoders).contains(QStringLiteral("exr")) && c.filters.contains(QStringLiteral("zscale"));
    if (suffix == QLatin1String("jp2")) {
        const QSet<QString>& set = writing ? c.encoders : c.decoders;
        return set.contains(QStringLiteral("libopenjpeg")) || set.contains(QStringLiteral("jpeg2000"));
    }
    return false;
}

// AVIF y HEIC con transparencia: el alfa es otra imagen del archivo (un grupo «Alpha» con el flujo
// del color y el del alfa). Sus números, o {-1, -1}. Con una cuadrícula de teselas (las fotos de los
// iPhone), no: esa la junta FFmpeg.
std::pair<int, int> alphaStreams(const QString& info)
{
    if (info.contains(QLatin1String("Tile Grid")))
        return {-1, -1};
    static const QRegularExpression stream(QStringLiteral("Stream #\\d+:(\\d+)"));
    QList<int> members;
    bool inAlpha = false;
    for (const QString& line : info.split(QLatin1Char('\n'))) {
        if (line.contains(QLatin1String("Stream group"))) {
            if (inAlpha)
                break;
            inAlpha = line.contains(QLatin1String(": Alpha"));
            continue;
        }
        if (inAlpha) {
            const QRegularExpressionMatch m = stream.match(line);
            if (m.hasMatch())
                members << m.captured(1).toInt();
        }
    }
    if (members.size() < 2)
        return {-1, -1};
    return {members[0], members[1]};
}

bool hasTransparency(const QImage& image)
{
    for (int y = 0; y < image.height(); ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x)
            if (qAlpha(row[x]) != 255)
                return true;
    }
    return false;
}

// La distancia de Butteraugli para una calidad de 0 a 99 (la fórmula de libjxl,
// JxlEncoderDistanceFromQuality, la misma que usa ModernFormats).
double jxlDistance(int quality)
{
    const double q = std::clamp(quality, 0, 99);
    return q >= 30 ? 0.1 + (100 - q) * 0.09 : 53.0 / 3000.0 * q * q - 23.0 / 20.0 * q + 25.0;
}

QString errorText(const QByteArray& err)
{
    const QString text = QString::fromUtf8(err).trimmed();
    return text.isEmpty() ? QString() : QStringLiteral(": ") + text.left(400);
}

} // namespace

QString executable()
{
    if (!kCanRunPrograms)
        return {};
    // El que va junto a Kaint (Windows) y, si no, el del sistema.
    static const QString path = [] {
        const QString name = QStringLiteral("ffmpeg");
        const QString beside = QStandardPaths::findExecutable(name, {QCoreApplication::applicationDirPath()});
        return beside.isEmpty() ? QStandardPaths::findExecutable(name) : beside;
    }();
    return path;
}

bool canRead(const QString& suffix)
{
    if (!known(suffix) || executable().isEmpty())
        return false;
    QMutexLocker lock(&capabilitiesMutex());
    return supports(suffix, false);
}

bool canWrite(const QString& suffix)
{
    if (!known(suffix) || executable().isEmpty())
        return false;
    QMutexLocker lock(&capabilitiesMutex());
    return supports(suffix, true);
}

QImage decode(const QString& suffix, const QByteArray& data, QString* error)
{
    auto fail = [error](const QString& message) {
        if (error)
            *error = message;
        return QImage();
    };
    if (!canRead(suffix))
        return fail(QObject::tr("Para abrir este formato hace falta FFmpeg (https://ffmpeg.org)."));
    // (Por archivos: AVIF y HEIC necesitan poder ir y venir por el archivo, y una tubería no puede.)
    QTemporaryDir dir;
    if (!dir.isValid())
        return fail(QObject::tr("No se pudo crear una carpeta temporal."));
    const QString in = dir.filePath(QStringLiteral("in.") + suffix), out = dir.filePath(QStringLiteral("out.png"));
    {
        QFile file(in);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
            return fail(QObject::tr("No se pudo crear una carpeta temporal."));
    }
    const QStringList input{QStringLiteral("-hide_banner"), QStringLiteral("-nostdin"), QStringLiteral("-loglevel"),
                            QStringLiteral("error"),        QStringLiteral("-y"),       QStringLiteral("-i"),
                            in};
    const QStringList output{QStringLiteral("-frames:v"), QStringLiteral("1"),     QStringLiteral("-pix_fmt"),
                             QStringLiteral("rgba"),      QStringLiteral("-c:v"),  QStringLiteral("png"),
                             QStringLiteral("-f"),        QStringLiteral("image2"), QStringLiteral("-update"),
                             QStringLiteral("1"),         out};
    QList<QStringList> attempts;
    if (suffix == QLatin1String("avif") || suffix == QLatin1String("heic")) {
        // (Sin salida, ffmpeg solo describe el archivo y termina con error.)
        QByteArray info;
        run({QStringLiteral("-hide_banner"), QStringLiteral("-nostdin"), QStringLiteral("-i"), in}, 15000, nullptr, &info);
        const auto [color, alpha] = alphaStreams(QString::fromUtf8(info));
        if (alpha >= 0)
            attempts << input
                            + QStringList{QStringLiteral("-filter_complex"),
                                          QStringLiteral("[0:%1][0:%2]alphamerge,format=rgba[o]").arg(color).arg(alpha),
                                          QStringLiteral("-map"), QStringLiteral("[o]")}
                            + output;
    }
    // OpenEXR: de luz lineal a sRGB, y el alfa (que en EXR siempre va premultiplicado) a alfa normal.
    if (suffix == QLatin1String("exr"))
        attempts << input
                        + QStringList{QStringLiteral("-vf"),
                                      QStringLiteral("unpremultiply=inplace=1,zscale=t=iec61966-2-1,format=rgba")}
                        + output
                 << input + QStringList{QStringLiteral("-vf"), QStringLiteral("zscale=t=iec61966-2-1,format=rgba")} + output;
    attempts << input + output;
    QByteArray err;
    for (const QStringList& args : std::as_const(attempts)) {
        QFile::remove(out);
        if (!run(args, 120000, nullptr, &err))
            continue;
        QImage image(out, "PNG");
        if (!image.isNull())
            return image.convertToFormat(QImage::Format_ARGB32);
    }
    return fail(QObject::tr("FFmpeg no pudo abrir la imagen%1").arg(errorText(err)));
}

QByteArray encode(const QString& suffix, const QImage& source, int quality, QString* error)
{
    auto fail = [error](const QString& message) {
        if (error)
            *error = message;
        return QByteArray();
    };
    if (!canWrite(suffix))
        return fail(QObject::tr("Para guardar en este formato hace falta FFmpeg (https://ffmpeg.org)."));
    QTemporaryDir dir;
    if (!dir.isValid())
        return fail(QObject::tr("No se pudo crear una carpeta temporal."));
    const QImage image = source.convertToFormat(QImage::Format_ARGB32);
    const bool alpha = hasTransparency(image);
    const QString in = dir.filePath(QStringLiteral("in.png")), out = dir.filePath(QStringLiteral("out.") + suffix);
    // (Poca compresión: es solo para pasársela a FFmpeg.)
    if (!image.save(in, "PNG", 80))
        return fail(QObject::tr("No se pudo crear una carpeta temporal."));
    quality = std::clamp(quality, 0, 100);
    QStringList args{QStringLiteral("-hide_banner"), QStringLiteral("-nostdin"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                     QStringLiteral("-y"),           QStringLiteral("-i"),       in};
    const QString rgb = alpha ? QStringLiteral("rgba") : QStringLiteral("rgb24");
    if (suffix == QLatin1String("avif")) {
        // Como ModernFormats (libavif): 4:4:4 desde calidad 90, velocidad 6, y el alfa como una segunda
        // imagen en grises. El color, en BT.601 de rango limitado (lo que hace FFmpeg) y sRGB.
        const QString chroma = quality >= 90 ? QStringLiteral("yuv444p") : QStringLiteral("yuv420p");
        if (alpha)
            args << QStringLiteral("-filter_complex")
                 << QStringLiteral("[0:v]format=yuva444p,split[c][a];[c]format=%1[cc];[a]alphaextract[al]").arg(chroma)
                 << QStringLiteral("-map") << QStringLiteral("[cc]") << QStringLiteral("-map") << QStringLiteral("[al]");
        else
            args << QStringLiteral("-pix_fmt") << chroma;
        args << QStringLiteral("-c:v") << QStringLiteral("libaom-av1") << QStringLiteral("-still-picture") << QStringLiteral("1")
             << QStringLiteral("-crf") << QString::number(std::lround((100 - quality) * 63 / 100.0)) << QStringLiteral("-b:v")
             << QStringLiteral("0") << QStringLiteral("-cpu-used") << QStringLiteral("6") << QStringLiteral("-row-mt")
             << QStringLiteral("1") << QStringLiteral("-colorspace:v:0") << QStringLiteral("bt470bg")
             << QStringLiteral("-color_primaries:v:0") << QStringLiteral("bt709") << QStringLiteral("-color_trc:v:0")
             << QStringLiteral("iec61966-2-1") << QStringLiteral("-color_range:v:0") << QStringLiteral("tv") << QStringLiteral("-f")
             << QStringLiteral("avif");
    } else if (suffix == QLatin1String("jxl")) {
        // Con 100, sin pérdida (distancia 0).
        args << QStringLiteral("-pix_fmt") << rgb << QStringLiteral("-c:v") << QStringLiteral("libjxl") << QStringLiteral("-distance")
             << (quality >= 100 ? QStringLiteral("0") : QString::number(jxlDistance(quality), 'f', 3)) << QStringLiteral("-f")
             << QStringLiteral("image2") << QStringLiteral("-update") << QStringLiteral("1");
    } else if (suffix == QLatin1String("exr")) {
        // Luz lineal en media precisión, comprimida sin pérdida (ZIP). El alfa, premultiplicado (así lo
        // pide el formato, y el FFmpeg nuevo no acepta otra cosa).
        args << QStringLiteral("-vf")
             << (alpha ? QStringLiteral("zscale=tin=iec61966-2-1:t=linear,format=gbrapf32le,premultiply=inplace=1")
                       : QStringLiteral("zscale=tin=iec61966-2-1:t=linear,format=gbrpf32le"))
             << QStringLiteral("-c:v") << QStringLiteral("exr") << QStringLiteral("-format") << QStringLiteral("half")
             << QStringLiteral("-compression") << QStringLiteral("zip16") << QStringLiteral("-f") << QStringLiteral("image2")
             << QStringLiteral("-update") << QStringLiteral("1");
    } else {
        // JPEG 2000 sin pérdida: OpenJPEG lo hace así por defecto; el de FFmpeg, con la ondícula 5/3.
        bool openJpeg;
        {
            QMutexLocker lock(&capabilitiesMutex());
            openJpeg = capabilities().encoders.contains(QStringLiteral("libopenjpeg"));
        }
        args << QStringLiteral("-pix_fmt") << rgb << QStringLiteral("-c:v");
        if (openJpeg) {
            // OpenJPEG usa 6 niveles y falla si la imagen es más pequeña que 2^5 (32 px) en algún lado.
            int levels = 1;
            for (int side = std::min(image.width(), image.height()); side > 1 && levels < 6; side /= 2)
                ++levels;
            args << QStringLiteral("libopenjpeg") << QStringLiteral("-numresolution") << QString::number(levels);
        } else
            args << QStringLiteral("jpeg2000") << QStringLiteral("-pred") << QStringLiteral("dwt53");
        args << QStringLiteral("-f") << QStringLiteral("image2") << QStringLiteral("-update") << QStringLiteral("1");
    }
    args << QStringLiteral("-frames:v") << QStringLiteral("1") << out;
    QByteArray err;
    // (AVIF de una foto grande puede tardar un rato.)
    if (!run(args, 600000, nullptr, &err))
        return fail(QObject::tr("FFmpeg no pudo guardar la imagen%1").arg(errorText(err)));
    QFile file(out);
    if (!file.open(QIODevice::ReadOnly) || file.size() == 0)
        return fail(QObject::tr("FFmpeg no pudo guardar la imagen%1").arg(errorText(err)));
    return file.readAll();
}

} // namespace FfmpegImage
