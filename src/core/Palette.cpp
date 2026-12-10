#include "core/Palette.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <QDir>
#include <QFileInfo>
#include <QObject>
#include <QRegularExpression>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringList>
#include <QTextStream>

namespace Palette {

QList<QColor> defaultColors()
{
    static const uint32_t rgb[64] = {
        0x000000, 0x404040, 0xff0000, 0xff6a00, 0xffd800, 0xb6ff00, 0x4cff00, 0x00ff21, 0x00ff90, 0x00ffff, 0x0094ff,
        0x0026ff, 0x4800ff, 0xb200ff, 0xff00dc, 0xff006e, 0xffffff, 0x808080, 0x7f0000, 0x7f3300, 0x7f6a00, 0x5b7f00,
        0x267f00, 0x007f0e, 0x007f46, 0x007f7f, 0x004a7f, 0x00137f, 0x21007f, 0x57007f, 0x7f006e, 0x7f0037, 0xa0a0a0,
        0x303030, 0xff7f7f, 0xffb27f, 0xffe97f, 0xdaff7f, 0xa5ff7f, 0x7fff8e, 0x7fffc5, 0x7fffff, 0x7fc9ff, 0x7f92ff,
        0xa17fff, 0xd67fff, 0xff7fed, 0xff7fb6, 0xc0c0c0, 0x606060, 0x7f3f3f, 0x7f593f, 0x7f743f, 0x6d7f3f, 0x527f3f,
        0x3f7f47, 0x3f7f62, 0x3f7f7f, 0x3f647f, 0x3f497f, 0x503f7f, 0x6b3f7f, 0x7f3f76, 0x7f3f5b,
    };
    QList<QColor> colors;
    for (uint32_t c : rgb)
        colors.append(QColor::fromRgba(0xff000000u | c));
    for (int i = 0; i < 32; ++i)
        colors.append(QColor::fromRgba(0x80000000u | rgb[i]));
    return colors;
}

QList<QColor> rainbowColors()
{
    QList<QColor> colors;
    for (double lightness : {0.2, 0.32, 0.44, 0.56, 0.68, 0.8})
        for (int column = 0; column < 16; ++column)
            colors.append(QColor::fromHslF(float(column / 16.0), 1.0f, float(lightness)).toRgb());
    return colors;
}

QList<QColor> smallColors()
{
    QList<QColor> colors = defaultColors().mid(0, 32);
    while (colors.size() < kColorCount)
        colors.append(Qt::white);
    return colors;
}

QList<QColor> parse(const QString& text)
{
    QList<QColor> colors;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (QString line : lines) {
        const int comment = int(line.indexOf(QLatin1Char(';')));
        if (comment >= 0)
            line.truncate(comment);
        line = line.trimmed();
        if (line.isEmpty())
            continue;
        bool ok = false;
        const uint v = line.toUInt(&ok, 16);
        if (!ok)
            continue;
        colors.append(QColor::fromRgba(line.size() <= 6 ? (0xff000000u | v) : v));
        if (colors.size() == kColorCount)
            break;
    }
    while (colors.size() < kColorCount)
        colors.append(Qt::white);
    return colors;
}

QString serialize(const QList<QColor>& colors)
{
    QString out;
    QTextStream ts(&out);
    ts << "; Archivo de paleta de Kaint (compatible con Paint.NET)\n"
       << "; Las líneas que empiezan por punto y coma son comentarios\n"
       << "; Los colores se escriben como hexadecimal de 8 cifras: aarrggbb\n";
    for (int i = 0; i < kColorCount; ++i) {
        const QColor c = colors.value(i, Qt::white);
        ts << QStringLiteral("%1").arg(c.rgba(), 8, 16, QLatin1Char('0')).toUpper() << '\n';
    }
    return out;
}

namespace {

// Rellena (de blanco) o recorta a los 96 colores de la paleta.
QList<QColor> fitted(QList<QColor> colors)
{
    if (colors.size() > kColorCount)
        colors.resize(kColorCount);
    while (!colors.isEmpty() && colors.size() < kColorCount)
        colors.append(Qt::white);
    return colors;
}

quint16 be16(const QByteArray& d, qsizetype at)
{
    return at + 2 <= d.size() ? quint16((uchar(d[at]) << 8) | uchar(d[at + 1])) : 0;
}

quint32 be32(const QByteArray& d, qsizetype at)
{
    return (quint32(be16(d, at)) << 16) | be16(d, at + 2);
}

float beFloat(const QByteArray& d, qsizetype at)
{
    const quint32 bits = be32(d, at);
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

void put16(QByteArray& out, quint16 v)
{
    out.append(char(v >> 8)).append(char(v & 0xff));
}

void put32(QByteArray& out, quint32 v)
{
    put16(out, quint16(v >> 16));
    put16(out, quint16(v & 0xffff));
}

void putFloat(QByteArray& out, float f)
{
    quint32 bits;
    std::memcpy(&bits, &f, 4);
    put32(out, bits);
}

// CIE L*a*b* (D50, como Photoshop) a sRGB.
QColor fromLab(double l, double a, double b)
{
    auto finv = [](double t) { return t > 6.0 / 29 ? t * t * t : 3 * (6.0 / 29) * (6.0 / 29) * (t - 4.0 / 29); };
    const double fy = (l + 16) / 116, fx = fy + a / 500, fz = fy - b / 200;
    const double x = 0.9642 * finv(fx), y = finv(fy), z = 0.8249 * finv(fz);
    // D50 → sRGB lineal (con la adaptación de Bradford incluida).
    const double r = 3.1338561 * x - 1.6168667 * y - 0.4906146 * z;
    const double g = -0.9787684 * x + 1.9161415 * y + 0.0334540 * z;
    const double bl = 0.0719453 * x - 0.2289914 * y + 1.4052427 * z;
    auto gamma = [](double c) {
        c = std::clamp(c, 0.0, 1.0);
        return c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(c, 1 / 2.4) - 0.055;
    };
    return QColor::fromRgbF(float(gamma(r)), float(gamma(g)), float(gamma(bl)));
}

// Muestras de Photoshop (.aco): la versión 1 (sin nombres) y, detrás, la 2 (con nombres).
QList<QColor> decodeAco(const QByteArray& d)
{
    QList<QColor> colors;
    qsizetype at = 0;
    const quint16 version = be16(d, at);
    if (version != 1 && version != 2)
        return {};
    const int count = be16(d, at + 2);
    at += 4;
    for (int i = 0; i < count && at + 10 <= d.size(); ++i) {
        const quint16 space = be16(d, at);
        const quint16 w = be16(d, at + 2), x = be16(d, at + 4), y = be16(d, at + 6), z = be16(d, at + 8);
        at += 10;
        if (version == 2) {
            const quint16 length = be16(d, at + 2);
            at += 4 + 2 * qsizetype(length);
        }
        switch (space) {
        case 0: colors << QColor::fromRgb(w >> 8, x >> 8, y >> 8); break;
        case 1: colors << QColor::fromHsvF(float(w / 65536.0), float(x / 65535.0), float(y / 65535.0)).toRgb(); break;
        case 2:
            colors << QColor::fromCmykF(float(1 - w / 65535.0), float(1 - x / 65535.0), float(1 - y / 65535.0),
                                        float(1 - z / 65535.0))
                          .toRgb();
            break;
        case 7: colors << fromLab(w / 100.0, qint16(x) / 100.0, qint16(y) / 100.0); break;
        case 8: {
            const int v = qRound(255 * (1 - std::min(1.0, w / 10000.0)));
            colors << QColor(v, v, v);
            break;
        }
        default: break;
        }
    }
    return colors;
}

QByteArray encodeAco(const QList<QColor>& colors)
{
    QByteArray out;
    for (quint16 version : {quint16(1), quint16(2)}) {
        put16(out, version);
        put16(out, quint16(colors.size()));
        for (int i = 0; i < colors.size(); ++i) {
            const QColor c = colors[i].toRgb();
            put16(out, 0);
            put16(out, quint16(c.red() * 257));
            put16(out, quint16(c.green() * 257));
            put16(out, quint16(c.blue() * 257));
            put16(out, 0);
            if (version == 2) {
                const QString name = c.name(QColor::HexRgb).toUpper();
                put16(out, 0);
                put16(out, quint16(name.size() + 1));
                for (QChar ch : name)
                    put16(out, ch.unicode());
                put16(out, 0);
            }
        }
    }
    return out;
}

// Tabla de colores de Photoshop (.act): 256 colores RGB y, opcionalmente, cuántos se usan.
QList<QColor> decodeAct(const QByteArray& d)
{
    if (d.size() < 768)
        return {};
    int count = 256;
    if (d.size() >= 772) {
        const int used = be16(d, 768);
        if (used > 0 && used <= 256)
            count = used;
    }
    QList<QColor> colors;
    for (int i = 0; i < count; ++i)
        colors << QColor(uchar(d[3 * i]), uchar(d[3 * i + 1]), uchar(d[3 * i + 2]));
    return colors;
}

QByteArray encodeAct(const QList<QColor>& colors)
{
    QByteArray out(772, '\0');
    const int count = int(std::min<qsizetype>(colors.size(), 256));
    for (int i = 0; i < count; ++i) {
        const QColor c = colors[i].toRgb();
        out[3 * i] = char(c.red());
        out[3 * i + 1] = char(c.green());
        out[3 * i + 2] = char(c.blue());
    }
    out[768] = char(count >> 8);
    out[769] = char(count & 0xff);
    out[770] = char(0xff);
    out[771] = char(0xff);
    return out;
}

// Adobe Swatch Exchange (.ase): bloques de color (RGB, CMYK, LAB o grises en coma flotante) y de
// grupo, que se pasan por alto.
QList<QColor> decodeAse(const QByteArray& d)
{
    if (!d.startsWith("ASEF"))
        return {};
    const quint32 blocks = be32(d, 8);
    QList<QColor> colors;
    qsizetype at = 12;
    for (quint32 i = 0; i < blocks && at + 6 <= d.size(); ++i) {
        const quint16 type = be16(d, at);
        const quint32 length = be32(d, at + 2);
        const qsizetype body = at + 6;
        at = body + qsizetype(length);
        if (type != 0x0001 || at > d.size())
            continue;
        const qsizetype model = body + 2 + 2 * qsizetype(be16(d, body));
        const QByteArray name = d.mid(model, 4);
        const qsizetype v = model + 4;
        if (name == "RGB ")
            colors << QColor::fromRgbF(std::clamp(beFloat(d, v), 0.f, 1.f), std::clamp(beFloat(d, v + 4), 0.f, 1.f),
                                       std::clamp(beFloat(d, v + 8), 0.f, 1.f));
        else if (name == "CMYK")
            colors << QColor::fromCmykF(std::clamp(beFloat(d, v), 0.f, 1.f), std::clamp(beFloat(d, v + 4), 0.f, 1.f),
                                        std::clamp(beFloat(d, v + 8), 0.f, 1.f), std::clamp(beFloat(d, v + 12), 0.f, 1.f))
                          .toRgb();
        else if (name == "LAB ")
            colors << fromLab(beFloat(d, v) * 100.0, beFloat(d, v + 4), beFloat(d, v + 8));
        else if (name == "Gray") {
            const int g = qRound(255 * std::clamp(beFloat(d, v), 0.f, 1.f));
            colors << QColor(g, g, g);
        }
    }
    return colors;
}

QByteArray encodeAse(const QList<QColor>& colors)
{
    QByteArray out("ASEF");
    put16(out, 1);
    put16(out, 0);
    put32(out, quint32(colors.size()));
    for (const QColor& color : colors) {
        const QColor c = color.toRgb();
        const QString name = c.name(QColor::HexRgb).toUpper();
        QByteArray body;
        put16(body, quint16(name.size() + 1));
        for (QChar ch : name)
            put16(body, ch.unicode());
        put16(body, 0);
        body.append("RGB ");
        putFloat(body, c.redF());
        putFloat(body, c.greenF());
        putFloat(body, c.blueF());
        put16(body, 2);
        put16(out, 0x0001);
        put32(out, quint32(body.size()));
        out.append(body);
    }
    return out;
}

// Paleta de GIMP (.gpl): «R G B nombre» por línea, detrás de la cabecera.
QList<QColor> decodeGpl(const QString& text)
{
    QList<QColor> colors;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString& raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || !line.at(0).isDigit())
            continue;
        const QStringList parts = line.split(QRegularExpression(QStringLiteral("\\s+")));
        if (parts.size() < 3)
            continue;
        bool r = false, g = false, b = false;
        const int red = parts[0].toInt(&r), green = parts[1].toInt(&g), blue = parts[2].toInt(&b);
        if (r && g && b)
            colors << QColor(std::clamp(red, 0, 255), std::clamp(green, 0, 255), std::clamp(blue, 0, 255));
    }
    return colors;
}

QString encodeGpl(const QList<QColor>& colors)
{
    QString out = QStringLiteral("GIMP Palette\nName: Kaint\nColumns: 16\n#\n");
    for (const QColor& color : colors) {
        const QColor c = color.toRgb();
        out += QStringLiteral("%1 %2 %3\t%4\n")
                   .arg(c.red(), 3)
                   .arg(c.green(), 3)
                   .arg(c.blue(), 3)
                   .arg(c.name(QColor::HexRgb).toUpper());
    }
    return out;
}

} // namespace

QList<QColor> decode(const QByteArray& data, const QString& suffix)
{
    const QString ext = suffix.toLower();
    if (data.startsWith("ASEF") || ext == QLatin1String("ase"))
        return fitted(decodeAse(data));
    if (ext == QLatin1String("aco"))
        return fitted(decodeAco(data));
    if (ext == QLatin1String("act"))
        return fitted(decodeAct(data));
    if (data.startsWith("GIMP Palette") || ext == QLatin1String("gpl"))
        return fitted(decodeGpl(QString::fromUtf8(data)));
    return parse(QString::fromUtf8(data));
}

QByteArray encode(const QList<QColor>& colors, const QString& suffix)
{
    const QString ext = suffix.toLower();
    QList<QColor> list = colors.mid(0, kColorCount);
    while (list.size() < kColorCount)
        list.append(Qt::white);
    if (ext == QLatin1String("ase"))
        return encodeAse(list);
    if (ext == QLatin1String("aco"))
        return encodeAco(list);
    if (ext == QLatin1String("act"))
        return encodeAct(list);
    if (ext == QLatin1String("gpl"))
        return encodeGpl(list).toUtf8();
    return serialize(list).toUtf8();
}

QString openFilter()
{
    return QObject::tr("Paletas (*.txt *.gpl *.aco *.act *.ase)") + QStringLiteral(";;")
           + QObject::tr("Paletas de Paint.NET (*.txt)") + QStringLiteral(";;") + QObject::tr("Paletas de GIMP (*.gpl)")
           + QStringLiteral(";;") + QObject::tr("Muestras de Photoshop (*.aco *.act)") + QStringLiteral(";;")
           + QObject::tr("Adobe Swatch Exchange (*.ase)") + QStringLiteral(";;") + QObject::tr("Todos los archivos (*)");
}

QString saveFilter()
{
    return QObject::tr("Paletas de Paint.NET (*.txt)") + QStringLiteral(";;") + QObject::tr("Paletas de GIMP (*.gpl)")
           + QStringLiteral(";;") + QObject::tr("Muestras de Photoshop (*.aco)") + QStringLiteral(";;")
           + QObject::tr("Tabla de colores de Photoshop (*.act)") + QStringLiteral(";;")
           + QObject::tr("Adobe Swatch Exchange (*.ase)");
}

QList<QColor> load(const QString& path, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return {};
    }
    const QList<QColor> colors = decode(f.readAll(), QFileInfo(path).suffix());
    if (colors.isEmpty() && error)
        *error = QObject::tr("El archivo no tiene colores que Kaint sepa leer.");
    return colors;
}

bool save(const QList<QColor>& colors, const QString& path, QString* error)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    f.write(encode(colors, QFileInfo(path).suffix()));
    if (!f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}

QString userFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/Palettes");
}

QStringList available()
{
    QStringList names;
    const QDir dir(userFolder());
    for (const QFileInfo& fi : dir.entryInfoList({QStringLiteral("*.txt")}, QDir::Files, QDir::Name))
        names << fi.completeBaseName();
    return names;
}

} // namespace Palette
