#include "app/GifExport.h"
#include "app/dialogs/ProgressDialog.h"

#include "app/VideoFrames.h"
#include "core/Apng.h"
#include "core/Document.h"
#include "core/ImageIO.h"
#include "core/ModernFormats.h"

#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHash>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QProcess>
#include <QProgressDialog>
#include <chrono>
#include <thread>
#include <atomic>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>

namespace GifExport {

namespace {

// Los codificadores de este FFmpeg (ffmpeg -encoders), leídos una vez. Vacío si no se pudo saber
// (entonces se prueba con los de siempre).
const QStringList& ffmpegEncoders(const QString& ffmpeg)
{
    static QHash<QString, QStringList> known;
    auto it = known.find(ffmpeg);
    if (it == known.end()) {
        QStringList names;
        QProcess process;
        process.start(ffmpeg, {QStringLiteral("-hide_banner"), QStringLiteral("-encoders")});
        if (process.waitForFinished(10000)) {
            // Cada uno: « V....D libx264   libx264 H.264 ...» (seis letras y su nombre).
            for (const QString& line : QString::fromUtf8(process.readAllStandardOutput()).split(QLatin1Char('\n'))) {
                const QStringList parts = line.simplified().split(QLatin1Char(' '));
                if (parts.size() >= 2 && parts[0].size() == 6)
                    names << parts[1];
            }
        }
        it = known.insert(ffmpeg, names);
    }
    return *it;
}

bool hasEncoder(const QString& ffmpeg, const QString& name)
{
    const QStringList& all = ffmpegEncoders(ffmpeg);
    return all.isEmpty() || all.contains(name);
}

// El códec de vídeo del WebM que tiene este FFmpeg: VP9 y, si no, VP8 (los dos con transparencia) o
// AV1. Vacío si no tiene ninguno (algunas distribuciones compilan FFmpeg sin libvpx).
QString webmCodec(const QString& ffmpeg)
{
    for (const char* name : {"libvpx-vp9", "libvpx", "libaom-av1", "libsvtav1"})
        if (hasEncoder(ffmpeg, QLatin1String(name)))
            return QLatin1String(name);
    return {};
}

QString noWebmCodecText()
{
    return QObject::tr("Este FFmpeg no tiene ningún códec de vídeo para WebM (VP9, VP8 o AV1: libvpx, libaom o SVT-AV1). "
                       "Instala un FFmpeg con libvpx o exporta como MP4.");
}

bool writeFile(const QString& path, const QByteArray& data, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
        if (error)
            *error = QObject::tr("No se pudo escribir «%1».").arg(QDir::toNativeSeparators(path));
        return false;
    }
    return true;
}

QList<Gif::Frame> visible(const QList<Gif::Frame>& frames)
{
    QList<Gif::Frame> out;
    for (const Gif::Frame& f : frames)
        if (!f.hidden && !f.image.isNull())
            out << f;
    return out;
}

QImage prepared(const QImage& image, const VideoOptions& o, bool keepAlpha)
{
    QImage out = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (o.scale > 1)
        out = out.scaled(out.size() * o.scale, Qt::IgnoreAspectRatio, Qt::FastTransformation);
    if (!keepAlpha) {
        QImage flat(out.size(), QImage::Format_RGB32);
        flat.fill(o.background);
        QPainter p(&flat);
        p.drawImage(0, 0, out);
        p.end();
        return flat;
    }
    return out;
}

// Hasta dónde llega el audio (el final del último clip, también de los silenciados: el vídeo dura lo
// que la línea de tiempo del editor de GIF).
qint64 videoEnd(const QList<Audio::Clip>& audio)
{
    qint64 end = 0;
    for (const Audio::Clip& c : audio)
        if (c.duration > 0)
            end = std::max<qint64>(end, c.end());
    return end;
}

// Con FFmpeg: los fotogramas como PNG en una carpeta temporal y una lista con la duración de cada
// uno (vídeo de duración variable, sin redondear las duraciones del GIF).
bool encodeWithFfmpeg(const QList<Gif::Frame>& frames, Format format, const QString& path, int loops, int webpQuality,
                      const VideoOptions& o, QWidget* progressParent, QString* error)
{
    const QString ffmpeg = ffmpegPath();
    if (ffmpeg.isEmpty()) {
        if (error)
            *error = QObject::tr("Para exportar en este formato hace falta FFmpeg (https://ffmpeg.org). Instálalo (en Linux, el "
                                 "paquete «ffmpeg») o pon ffmpeg junto a Kaint y vuelve a intentarlo.");
        return false;
    }
    // Los códecs que tenga este FFmpeg: el WebM sin VP9 ni VP8 (con AV1) pierde la transparencia.
    QString webm;
    if (format == Format::WebM) {
        webm = webmCodec(ffmpeg);
        if (webm.isEmpty()) {
            if (error)
                *error = noWebmCodecText();
            return false;
        }
    }
    QTemporaryDir dir;
    if (!dir.isValid()) {
        if (error)
            *error = QObject::tr("No se pudo crear una carpeta temporal.");
        return false;
    }
    const bool alpha = format != Format::Mp4 && !(format == Format::WebM && !webm.startsWith(QLatin1String("libvpx")));
    QString list = QStringLiteral("ffconcat version 1.0\n");
    for (int i = 0; i < frames.size(); ++i) {
        const QString name = QStringLiteral("f%1.png").arg(i, 5, 10, QLatin1Char('0'));
        if (!prepared(frames[i].image, o, alpha).save(dir.filePath(name), "PNG")) {
            if (error)
                *error = QObject::tr("No se pudo escribir «%1».").arg(dir.filePath(name));
            return false;
        }
    }
    const int repeat = format == Format::WebP ? 1 : std::max(1, o.repeat);
    QString last;
    for (int r = 0; r < repeat; ++r)
        for (int i = 0; i < frames.size(); ++i) {
            last = QStringLiteral("f%1.png").arg(i, 5, 10, QLatin1Char('0'));
            list += QStringLiteral("file '%1'\nduration %2\n").arg(last).arg(std::max(1, frames[i].delayMs) / 1000.0, 0, 'f', 3);
        }
    // Con un audio más largo que la animación, el vídeo dura lo que el audio: después del último
    // fotograma, nada (el fondo), como en la vista previa del editor de GIF.
    qint64 videoMs = 0;
    for (const Gif::Frame& f : frames)
        videoMs += std::max(1, f.delayMs);
    videoMs *= repeat;
    if (format == Format::Mp4 || format == Format::WebM) {
        const qint64 audioEnd = videoEnd(o.audio);
        if (audioEnd > videoMs) {
            QImage blank(frames.first().image.size(), QImage::Format_ARGB32_Premultiplied);
            blank.fill(Qt::transparent);
            last = QStringLiteral("pad.png");
            if (!prepared(blank, o, alpha).save(dir.filePath(last), "PNG")) {
                if (error)
                    *error = QObject::tr("No se pudo escribir «%1».").arg(dir.filePath(last));
                return false;
            }
            list += QStringLiteral("file '%1'\nduration %2\n").arg(last).arg((audioEnd - videoMs) / 1000.0, 0, 'f', 3);
            videoMs = audioEnd;
        }
    }
    // (La duración del último solo cuenta si se repite su nombre al final.)
    list += QStringLiteral("file '%1'\n").arg(last);
    QFile listFile(dir.filePath(QStringLiteral("list.txt")));
    if (!listFile.open(QIODevice::WriteOnly) || listFile.write(list.toUtf8()) < 0) {
        if (error)
            *error = QObject::tr("No se pudo crear una carpeta temporal.");
        return false;
    }
    listFile.close();
    const int crf[3][3] = {{17, 23, 28}, {24, 32, 40}, {95, 85, 70}};
    const int q = std::clamp(o.quality, 0, 2);
    QStringList args{QStringLiteral("-y"), QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                     QStringLiteral("-progress"), QStringLiteral("pipe:1"), QStringLiteral("-f"), QStringLiteral("concat"),
                     QStringLiteral("-safe"), QStringLiteral("0"), QStringLiteral("-i"), listFile.fileName()};
    // El audio (solo en los vídeos): cada clip recortado, con su volumen y sus fundidos, colocado en
    // su momento y todos mezclados; lo que pasa del final del vídeo se corta.
    const bool withAudio = (format == Format::Mp4 || format == Format::WebM)
                           && std::any_of(o.audio.cbegin(), o.audio.cend(), [](const Audio::Clip& c) { return !c.muted && c.duration > 0; });
    if (withAudio) {
        QStringList chains, labels;
        int input = 1;
        for (const Audio::Clip& c : o.audio) {
            if (c.muted || c.duration <= 0 || c.start >= videoMs)
                continue;
            const QString file = dir.filePath(QStringLiteral("a%1.%2").arg(input).arg(c.suffix.isEmpty() ? QStringLiteral("bin") : c.suffix));
            if (!writeFile(file, c.data, error))
                return false;
            args << QStringLiteral("-i") << file;
            QString chain = QStringLiteral("[%1:a]atrim=start=%2:duration=%3,asetpts=PTS-STARTPTS,volume='%4':eval=frame")
                                .arg(input)
                                .arg(c.offset / 1000.0, 0, 'f', 3)
                                .arg(c.duration / 1000.0, 0, 'f', 3)
                                .arg(Audio::ffmpegVolumeExpression(c));
            if (c.fadeIn > 0)
                chain += QStringLiteral(",afade=t=in:st=0:d=%1").arg(c.fadeIn / 1000.0, 0, 'f', 3);
            if (c.fadeOut > 0)
                chain += QStringLiteral(",afade=t=out:st=%1:d=%2")
                             .arg(std::max(0, c.duration - c.fadeOut) / 1000.0, 0, 'f', 3)
                             .arg(c.fadeOut / 1000.0, 0, 'f', 3);
            if (c.start > 0)
                chain += QStringLiteral(",adelay=delays=%1:all=1").arg(c.start);
            const QString label = QStringLiteral("[a%1]").arg(input);
            chains << chain + label;
            labels << label;
            ++input;
        }
        const QString mix = labels.size() == 1 ? labels.first() + QStringLiteral("anull")
                                               : labels.join(QString()) + QStringLiteral("amix=inputs=%1:duration=longest:normalize=0").arg(labels.size());
        chains << mix + QStringLiteral(",atrim=0:%1[aout]").arg(videoMs / 1000.0, 0, 'f', 3);
        args << QStringLiteral("-filter_complex") << chains.join(QLatin1Char(';')) << QStringLiteral("-map") << QStringLiteral("0:v")
             << QStringLiteral("-map") << QStringLiteral("[aout]");
        if (format == Format::Mp4)
            args << QStringLiteral("-c:a") << QStringLiteral("aac") << QStringLiteral("-b:a") << QStringLiteral("192k");
        else if (hasEncoder(ffmpeg, QStringLiteral("libopus")))
            args << QStringLiteral("-c:a") << QStringLiteral("libopus") << QStringLiteral("-b:a") << QStringLiteral("160k");
        else if (hasEncoder(ffmpeg, QStringLiteral("libvorbis")))
            args << QStringLiteral("-c:a") << QStringLiteral("libvorbis") << QStringLiteral("-q:a") << QStringLiteral("5");
        else
            args << QStringLiteral("-c:a") << QStringLiteral("opus") << QStringLiteral("-strict") << QStringLiteral("-2")
                 << QStringLiteral("-b:a") << QStringLiteral("160k");
    }
    args << QStringLiteral("-fps_mode") << QStringLiteral("vfr");
    switch (format) {
    case Format::Mp4:
        // H.264 en 4:2:0 necesita medidas pares.
        args << QStringLiteral("-vf") << QStringLiteral("pad=ceil(iw/2)*2:ceil(ih/2)*2:color=%1").arg(o.background.name());
        // H.264 con x264 o, si este FFmpeg no lo tiene, MPEG-4 (lo trae siempre).
        if (hasEncoder(ffmpeg, QStringLiteral("libx264")))
            args << QStringLiteral("-c:v") << QStringLiteral("libx264") << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
                 << QStringLiteral("-crf") << QString::number(crf[0][q]) << QStringLiteral("-preset") << QStringLiteral("medium");
        else
            args << QStringLiteral("-c:v") << QStringLiteral("mpeg4") << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
                 << QStringLiteral("-q:v") << QString::number(q == 0 ? 2 : q == 1 ? 4 : 7);
        args << QStringLiteral("-movflags") << QStringLiteral("+faststart");
        break;
    case Format::WebM:
        args << QStringLiteral("-c:v") << webm;
        if (webm == QLatin1String("libvpx-vp9")) {
            args << QStringLiteral("-pix_fmt") << QStringLiteral("yuva420p") << QStringLiteral("-b:v") << QStringLiteral("0")
                 << QStringLiteral("-crf") << QString::number(crf[1][q]) << QStringLiteral("-row-mt") << QStringLiteral("1");
        } else if (webm == QLatin1String("libvpx")) {
            // VP8: su crf va de 4 a 63 y necesita un máximo de bits por segundo.
            args << QStringLiteral("-pix_fmt") << QStringLiteral("yuva420p") << QStringLiteral("-b:v") << QStringLiteral("8M")
                 << QStringLiteral("-crf") << QString::number(q == 0 ? 8 : q == 1 ? 14 : 22) << QStringLiteral("-auto-alt-ref")
                 << QStringLiteral("0");
        } else {
            // AV1 (sin transparencia: lo transparente va sobre el fondo, con medidas pares).
            args << QStringLiteral("-vf") << QStringLiteral("pad=ceil(iw/2)*2:ceil(ih/2)*2:color=%1").arg(o.background.name())
                 << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p") << QStringLiteral("-crf") << QString::number(crf[1][q]);
            if (webm == QLatin1String("libaom-av1"))
                args << QStringLiteral("-b:v") << QStringLiteral("0") << QStringLiteral("-cpu-used") << QStringLiteral("6")
                     << QStringLiteral("-row-mt") << QStringLiteral("1");
            else
                args << QStringLiteral("-preset") << QStringLiteral("8");
        }
        break;
    case Format::WebP:
        args << QStringLiteral("-c:v") << QStringLiteral("libwebp_anim") << QStringLiteral("-loop") << QString::number(std::max(0, loops));
        if (webpQuality >= 100)
            args << QStringLiteral("-lossless") << QStringLiteral("1");
        else
            args << QStringLiteral("-quality") << QString::number(webpQuality);
        break;
    case Format::Apng:
        break;
    }
    args << path;
    QProcess process;
    process.setProgram(ffmpeg);
    process.setArguments(args);
    process.start();
    if (!process.waitForStarted(10000)) {
        if (error)
            *error = QObject::tr("No se pudo ejecutar FFmpeg (%1).").arg(ffmpeg);
        return false;
    }
    const int total = int(frames.size()) * repeat;
    std::unique_ptr<ProgressDialog> progress;
    if (progressParent) {
        progress = std::make_unique<ProgressDialog>(QObject::tr("Exportando…"), QObject::tr("Cancelar"), 0, total, progressParent);
        progress->setWindowModality(Qt::WindowModal);
        progress->setMinimumDuration(400);
    }
    QByteArray out;
    bool canceled = false;
    while (!process.waitForFinished(50)) {
        out += process.readAllStandardOutput();
        // «frame=N» en cada informe de -progress.
        const qsizetype at = out.lastIndexOf("frame=");
        if (progress && at >= 0) {
            const qsizetype end = out.indexOf('\n', at);
            if (end > at)
                progress->setValue(std::min(total, out.mid(at + 6, end - at - 6).trimmed().toInt()));
        }
        QCoreApplication::processEvents();
        if (progress && progress->wasCanceled()) {
            canceled = true;
            process.kill();
            process.waitForFinished(3000);
            break;
        }
        if (process.state() == QProcess::NotRunning)
            break;
    }
    if (canceled) {
        QFile::remove(path);
        if (error)
            error->clear();
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 || !QFileInfo(path).size()) {
        if (error)
            *error = QObject::tr("FFmpeg no pudo exportar: %1").arg(QString::fromUtf8(process.readAllStandardError()).trimmed().left(600));
        return false;
    }
    return true;
}

} // namespace

bool isVideoFile(const QString& path)
{
    static const QStringList kinds{QStringLiteral("mp4"), QStringLiteral("webm"), QStringLiteral("mov"), QStringLiteral("mkv"),
                                   QStringLiteral("avi"), QStringLiteral("m4v"), QStringLiteral("ogv"), QStringLiteral("wmv"),
                                   QStringLiteral("mpg"), QStringLiteral("mpeg"), QStringLiteral("flv"), QStringLiteral("3gp")};
    return kinds.contains(QFileInfo(path).suffix().toLower());
}

QString videoPatterns()
{
    return QStringLiteral("*.mp4 *.webm *.mov *.mkv *.avi *.m4v *.ogv *.wmv *.mpg *.mpeg *.flv *.3gp");
}

namespace {

// (Al milisegundo: a 60 por segundo, 17 ms; el GIF la redondea a centésimas al guardarlo.)
int delayForFps(double fps)
{
    return std::max(Gif::kMinEditDelayMs, int(std::lround(1000.0 / fps)));
}

// Sin FFmpeg: con los códecs del sistema (Media Foundation, en Windows), con los mismos límites.
bool decodeWithSystem(const QString& path, QList<QImage>* frames, int* delayMs, QWidget* progressParent, QString* error)
{
    std::unique_ptr<ProgressDialog> progress;
    if (progressParent) {
        progress = std::make_unique<ProgressDialog>(QObject::tr("Leyendo el vídeo…"), QObject::tr("Cancelar"), 0, 0, progressParent);
        progress->setWindowModality(Qt::WindowModal);
        progress->setMinimumDuration(400);
        progress->setAutoClose(false);
        progress->setAutoReset(false);
    }
    double fps = 25;
    const bool ok = VideoFrames::decode(
        path, 60, 1500, frames, &fps,
        [&progress](int done, int total) {
            if (progress) {
                // (Sin el total, la barra va y viene.)
                if (progress->maximum() != std::max(0, total))
                    progress->setMaximum(std::max(0, total));
                progress->setValue(total > 0 ? std::min(total, done) : 0);
            }
            QCoreApplication::processEvents();
            return !(progress && progress->wasCanceled());
        },
        error);
    if (!ok) {
        if (error && !error->isEmpty())
            *error = QObject::tr("Windows no pudo leer el vídeo: %1\nCon FFmpeg (https://ffmpeg.org) junto a Kaint se abren más formatos.")
                         .arg(*error);
        return false;
    }
    *delayMs = delayForFps(fps);
    return true;
}

} // namespace

bool decodeVideo(const QString& path, QList<QImage>* frames, int* delayMs, QWidget* progressParent, QString* error)
{
    const QString ffmpeg = ffmpegPath();
    if (ffmpeg.isEmpty() && VideoFrames::canDecode())
        return decodeWithSystem(path, frames, delayMs, progressParent, error);
    if (ffmpeg.isEmpty()) {
        if (error)
            *error = QObject::tr("Para abrir vídeo hace falta FFmpeg (https://ffmpeg.org). Instálalo (en Linux, el paquete «ffmpeg») "
                                 "o pon ffmpeg junto a Kaint y vuelve a intentarlo.");
        return false;
    }
    // Fotogramas por segundo (hasta 60) y duración (ffprobe va con FFmpeg; sin él, 25 por segundo).
    double fps = 25, duration = 0;
    const QString probe = QFileInfo(ffmpeg).absolutePath() + QStringLiteral("/ffprobe") + QFileInfo(ffmpeg).suffix().prepend(
                              QFileInfo(ffmpeg).suffix().isEmpty() ? QString() : QStringLiteral("."));
    QProcess info;
    info.start(QFileInfo::exists(probe) ? probe : QStringLiteral("ffprobe"),
               {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-select_streams"), QStringLiteral("v:0"),
                QStringLiteral("-show_entries"), QStringLiteral("stream=avg_frame_rate:format=duration"), QStringLiteral("-of"),
                QStringLiteral("default=nw=1"), path});
    if (info.waitForFinished(15000)) {
        for (const QByteArray& line : info.readAllStandardOutput().split('\n')) {
            if (line.startsWith("avg_frame_rate=")) {
                const QList<QByteArray> parts = line.mid(15).trimmed().split('/');
                const double num = parts.value(0).toDouble(), den = parts.size() > 1 ? parts[1].toDouble() : 1;
                if (num > 0 && den > 0)
                    fps = std::min(60.0, num / den);
            } else if (line.startsWith("duration=")) {
                duration = line.mid(9).trimmed().toDouble();
            }
        }
    }
    if (duration > 0 && fps * duration > 1500)
        fps = 1500 / duration;
    fps = std::max(0.5, fps);
    QTemporaryDir dir;
    if (!dir.isValid()) {
        if (error)
            *error = QObject::tr("No se pudo crear una carpeta temporal.");
        return false;
    }
    QProcess process;
    process.setProgram(ffmpeg);
    process.setArguments({QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-progress"), QStringLiteral("pipe:1"),
                          QStringLiteral("-i"), path, QStringLiteral("-vf"), QStringLiteral("fps=%1").arg(fps, 0, 'f', 4),
                          QStringLiteral("-frames:v"), QStringLiteral("1500"), dir.filePath(QStringLiteral("f%05d.png"))});
    process.start();
    if (!process.waitForStarted(10000)) {
        if (error)
            *error = QObject::tr("No se pudo ejecutar FFmpeg (%1).").arg(ffmpeg);
        return false;
    }
    const int expected = duration > 0 ? int(std::ceil(duration * fps)) : 0;
    std::unique_ptr<ProgressDialog> progress;
    if (progressParent) {
        progress = std::make_unique<ProgressDialog>(QObject::tr("Leyendo el vídeo…"), QObject::tr("Cancelar"), 0,
                                                     std::max(1, expected), progressParent);
        progress->setWindowModality(Qt::WindowModal);
        progress->setMinimumDuration(400);
    }
    QByteArray out;
    while (!process.waitForFinished(50)) {
        out += process.readAllStandardOutput();
        const qsizetype at = out.lastIndexOf("frame=");
        if (progress && at >= 0) {
            const qsizetype end = out.indexOf('\n', at);
            if (end > at)
                progress->setValue(std::min(std::max(1, expected), out.mid(at + 6, end - at - 6).trimmed().toInt()));
        }
        QCoreApplication::processEvents();
        if (progress && progress->wasCanceled()) {
            process.kill();
            process.waitForFinished(3000);
            if (error)
                error->clear();
            return false;
        }
        if (process.state() == QProcess::NotRunning)
            break;
    }
    QStringList files = QDir(dir.path()).entryList({QStringLiteral("f*.png")}, QDir::Files, QDir::Name);
    for (const QString& f : std::as_const(files)) {
        QImage image(dir.filePath(f));
        if (!image.isNull())
            frames->append(image.convertToFormat(QImage::Format_ARGB32_Premultiplied));
    }
    if (frames->isEmpty()) {
        if (error)
            *error = QObject::tr("FFmpeg no pudo leer el vídeo: %1").arg(QString::fromUtf8(process.readAllStandardError()).trimmed().left(600));
        return false;
    }
    *delayMs = delayForFps(fps);
    return true;
}

bool canEncode(Format format)
{
    if (format != Format::Mp4 && format != Format::WebM)
        return true;
    const QString ffmpeg = ffmpegPath();
    return !ffmpeg.isEmpty() && (format != Format::WebM || !webmCodec(ffmpeg).isEmpty());
}

QString ffmpegPath()
{
    const QString name = QStringLiteral("ffmpeg");
    const QString beside = QStandardPaths::findExecutable(name, {QCoreApplication::applicationDirPath()});
    if (!beside.isEmpty())
        return beside;
    return QStandardPaths::findExecutable(name);
}

QString extension(Format format)
{
    switch (format) {
    case Format::Apng: return QStringLiteral("png");
    case Format::WebP: return QStringLiteral("webp");
    case Format::Mp4: return QStringLiteral("mp4");
    case Format::WebM: return QStringLiteral("webm");
    }
    return {};
}

QString filter(Format format)
{
    switch (format) {
    case Format::Apng: return QObject::tr("PNG animado (*.png *.apng)");
    case Format::WebP: return QObject::tr("WebP animado (*.webp)");
    case Format::Mp4: return QObject::tr("Vídeo MP4 (*.mp4)");
    case Format::WebM: return QObject::tr("Vídeo WebM (*.webm)");
    }
    return {};
}

bool encode(const QList<Gif::Frame>& all, Format format, const QString& path, int loops, int webpQuality, const VideoOptions& video,
            QWidget* progressParent, QString* error)
{
    const QList<Gif::Frame> frames = visible(all);
    if (frames.isEmpty()) {
        if (error)
            *error = QObject::tr("No hay fotogramas que guardar.");
        return false;
    }
    if (format == Format::Apng) {
        QList<Gif::Frame> scaled = frames;
        if (video.scale > 1)
            for (Gif::Frame& f : scaled)
                f.image = prepared(f.image, video, true);
        const QByteArray data = Apng::encode(scaled, loops, error);
        return !data.isEmpty() && writeFile(path, data, error);
    }
    if (format == Format::WebP && ModernFormats::canWriteAnimatedWebP()) {
        QList<Gif::Frame> scaled = frames;
        if (video.scale > 1)
            for (Gif::Frame& f : scaled)
                f.image = prepared(f.image, video, true);
        const QByteArray data = ModernFormats::encodeAnimatedWebP(scaled, webpQuality, loops, error);
        return !data.isEmpty() && writeFile(path, data, error);
    }
    return encodeWithFfmpeg(frames, format, path, loops, webpQuality, video, progressParent, error);
}

QString exportAnimation(QWidget* parent, Document* doc, Format format, const QString& directory)
{
    if (!doc)
        return {};
    const QList<Gif::Frame> frames = visible(ImageIO::animationFrames(doc, 100, false));
    if (frames.isEmpty())
        return {};
    const bool video = format == Format::Mp4 || format == Format::WebM;
    if (video && ffmpegPath().isEmpty()) {
        QMessageBox::warning(parent, QObject::tr("Exportar"),
                             QObject::tr("Para exportar vídeo hace falta FFmpeg (https://ffmpeg.org). Instálalo (en Linux, el paquete "
                                         "«ffmpeg») o pon ffmpeg junto a Kaint y vuelve a intentarlo."));
        return {};
    }
    if (!canEncode(format)) {
        QMessageBox::warning(parent, QObject::tr("Exportar"), noWebmCodecText());
        return {};
    }
    int total = 0;
    for (const Gif::Frame& f : frames)
        total += std::max(1, f.delayMs);

    // Las opciones: repeticiones, tamaño, calidad y fondo (vídeo); calidad (WebP).
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Exportar como %1").arg(format == Format::Apng   ? QObject::tr("PNG animado")
                                                           : format == Format::WebP ? QObject::tr("WebP animado")
                                                           : format == Format::Mp4  ? QStringLiteral("MP4")
                                                                                    : QStringLiteral("WebM")));
    auto* form = new QFormLayout;
    auto* repeat = new QSpinBox(&dlg);
    repeat->setRange(1, 100);
    // Que el vídeo dure unos segundos aunque el GIF sea corto.
    repeat->setValue(std::clamp(int(std::ceil(5000.0 / std::max(1, total))), 1, 20));
    repeat->setSuffix(QObject::tr(" veces"));
    auto* durationLabel = new QLabel(&dlg);
    const qint64 audioEnd = video ? videoEnd(doc->audioClips()) : 0;
    auto syncDuration = [=] {
        durationLabel->setText(QObject::tr("%1 s").arg(std::max<qint64>(qint64(total) * repeat->value(), audioEnd) / 1000.0, 0, 'f', 1));
    };
    QObject::connect(repeat, &QSpinBox::valueChanged, &dlg, syncDuration);
    syncDuration();
    auto* scale = new QComboBox(&dlg);
    for (int s : {1, 2, 3, 4})
        scale->addItem(QStringLiteral("%1 % (%2 × %3)").arg(s * 100).arg(doc->size().width() * s).arg(doc->size().height() * s), s);
    scale->setToolTip(QObject::tr("Más grande sin suavizar (para pixel art: los vídeos pequeños se ven borrosos)."));
    auto* quality = new QComboBox(&dlg);
    quality->addItems({QObject::tr("Alta"), QObject::tr("Media"), QObject::tr("Baja (archivo más pequeño)")});
    auto* webpQuality = new QSpinBox(&dlg);
    webpQuality->setRange(1, 100);
    webpQuality->setValue(90);
    webpQuality->setToolTip(QObject::tr("100: sin pérdida."));
    QColor background = Qt::white;
    auto* backgroundButton = new QPushButton(&dlg);
    auto paintBackground = [&] {
        QPixmap pm(16, 16);
        pm.fill(background);
        backgroundButton->setIcon(QIcon(pm));
        backgroundButton->setText(background.name());
    };
    paintBackground();
    // Blanco o negro (un clic cambia de uno a otro).
    QObject::connect(backgroundButton, &QPushButton::clicked, &dlg, [&] {
        background = background == QColor(Qt::white) ? QColor(Qt::black) : QColor(Qt::white);
        paintBackground();
    });
    if (video) {
        form->addRow(QObject::tr("Repetir la animación:"), repeat);
        form->addRow(QObject::tr("Duración del vídeo:"), durationLabel);
        form->addRow(QObject::tr("Calidad:"), quality);
        if (format == Format::Mp4) {
            backgroundButton->setToolTip(QObject::tr("El MP4 no tiene transparencia: lo transparente va sobre este color (blanco o negro)."));
            form->addRow(QObject::tr("Fondo:"), backgroundButton);
        }
    }
    if (format == Format::WebP)
        form->addRow(QObject::tr("Calidad:"), webpQuality);
    form->addRow(QObject::tr("Tamaño:"), scale);
    auto* note = new QLabel(&dlg);
    note->setWordWrap(true);
    note->setText(format == Format::Apng   ? QObject::tr("Sin pérdida y con transparencia de 8 bits; lo abren los navegadores y Discord.")
                  : format == Format::WebP ? QObject::tr("Con transparencia y mucho más ligero que el GIF.")
                  : format == Format::Mp4  ? QObject::tr("H.264: se ve en cualquier teléfono, navegador y red social.")
                                           : QObject::tr("VP9 con transparencia (para la web)."));
    if (video && !doc->audioClips().isEmpty())
        note->setText(note->text() + QLatin1Char(' ') + QObject::tr("Lleva las pistas de audio del editor de GIF."));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto* layout = new QVBoxLayout(&dlg);
    layout->addLayout(form);
    layout->addWidget(note);
    layout->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return {};

    const QString base = doc->displayName().section(QLatin1Char('.'), 0, 0);
    QString path = QFileDialog::getSaveFileName(parent, QObject::tr("Exportar"),
                                                QDir(directory).filePath(QStringLiteral("%1.%2").arg(base, extension(format))), filter(format));
    if (path.isEmpty())
        return {};
    if (QFileInfo(path).suffix().isEmpty())
        path += QLatin1Char('.') + extension(format);
    VideoOptions options;
    options.repeat = repeat->value();
    options.scale = scale->currentData().toInt();
    options.quality = quality->currentIndex();
    options.background = background;
    if (video)
        options.audio = doc->audioClips();
    QString error;
    bool ok = false;
    if (video) {
        // FFmpeg: su propia ventana de progreso (los fotogramas que lleva).
        QApplication::setOverrideCursor(Qt::WaitCursor);
        ok = encode(frames, format, path, doc->gifLoops(), webpQuality->value(), options, parent, &error);
        QApplication::restoreOverrideCursor();
    } else {
        // PNG y WebP animados: en otro hilo, con la ventana de progreso del renderizado.
        ProgressDialog progress(QObject::tr("Renderizando «%1»…").arg(QFileInfo(path).fileName()), QString(), 0, 0, parent);
        progress.setWindowTitle(QApplication::applicationName());
        progress.setWindowModality(Qt::WindowModal);
        progress.setMinimumDuration(0);
        progress.setCancelButton(nullptr);
        progress.show();
        auto done = std::make_shared<std::atomic_bool>(false);
        const int loops = doc->gifLoops(), webp = webpQuality->value();
        std::thread worker([&, done] {
            QString e;
            ok = encode(frames, format, path, loops, webp, options, nullptr, &e);
            error = e;
            done->store(true);
        });
        while (!done->load()) {
            QApplication::processEvents(QEventLoop::AllEvents, 30);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        worker.join();
    }
    if (!ok) {
        if (!error.isEmpty())
            QMessageBox::warning(parent, QObject::tr("Exportar"), error);
        return {};
    }
    return path;
}

} // namespace GifExport
