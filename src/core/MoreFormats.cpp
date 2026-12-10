#include "core/MoreFormats.h"

#include <QBuffer>
#include <QHash>
#include <QObject>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QStringList>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace {

// --- Bytes -----------------------------------------------------------------------------------------

struct Reader {
    const QByteArray& d;
    bool big = true;
    bool ok(qsizetype at, qsizetype n) const { return at >= 0 && n >= 0 && at + n <= d.size(); }
    quint8 u8(qsizetype at) const { return ok(at, 1) ? quint8(d[at]) : 0; }
    quint16 u16(qsizetype at) const
    {
        if (!ok(at, 2))
            return 0;
        const quint16 a = quint8(d[at]), b = quint8(d[at + 1]);
        return big ? quint16(a << 8 | b) : quint16(b << 8 | a);
    }
    quint32 u32(qsizetype at) const
    {
        if (!ok(at, 4))
            return 0;
        quint32 v = 0;
        for (int i = 0; i < 4; ++i)
            v |= quint32(quint8(d[at + (big ? i : 3 - i)])) << (24 - 8 * i);
        return v;
    }
    float f32(qsizetype at) const
    {
        const quint32 v = u32(at);
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    double f64(qsizetype at) const
    {
        if (!ok(at, 8))
            return 0;
        quint64 v = 0;
        for (int i = 0; i < 8; ++i)
            v |= quint64(quint8(d[at + (big ? i : 7 - i)])) << (56 - 8 * i);
        double f;
        std::memcpy(&f, &v, 8);
        return f;
    }
};

struct Writer {
    QByteArray out;
    void u8(int v) { out.append(char(v & 0xff)); }
    void u16(int v)
    {
        u8(v >> 8);
        u8(v);
    }
    void u32(quint32 v)
    {
        u16(int(v >> 16));
        u16(int(v & 0xffff));
    }
    void u16le(int v)
    {
        u8(v);
        u8(v >> 8);
    }
    void f32(float f)
    {
        quint32 v;
        std::memcpy(&v, &f, 4);
        u32(v);
    }
    void f32le(float f)
    {
        quint32 v;
        std::memcpy(&v, &f, 4);
        for (int i = 0; i < 4; ++i)
            u8(int(v >> (8 * i)));
    }
    void text(const char* s, int size)
    {
        const int n = int(std::min<size_t>(std::strlen(s), size_t(size)));
        out.append(s, n);
        out.append(QByteArray(size - n, '\0'));
    }
    void zeros(int n) { out.append(QByteArray(n, '\0')); }
    void fill(int n, char c) { out.append(QByteArray(n, c)); }
};

bool fail(QString* error, const QString& text)
{
    if (error)
        *error = text;
    return false;
}

QImage argb(const QImage& image)
{
    return image.convertToFormat(QImage::Format_ARGB32);
}

bool hasAlpha(const QImage& img)
{
    if (!img.hasAlphaChannel())
        return false;
    for (int y = 0; y < img.height(); ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x)
            if (qAlpha(row[x]) != 255)
                return true;
    }
    return false;
}

bool sane(qint64 w, qint64 h)
{
    return w > 0 && h > 0 && w <= 65535 && h <= 65535 && w * h <= 400'000'000;
}

double toLinear(int v)
{
    const double c = v / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

int fromLinear(double v)
{
    if (!(v > 0))
        return 0;
    const double c = v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
    return std::clamp(int(std::lround(c * 255)), 0, 255);
}

// El byte de 8 bits que corresponde a 'v' de 'bits' bits.
inline int to8(quint32 v, int bits)
{
    return bits >= 8 ? int(v >> (bits - 8)) : int(v * 255 / ((1u << bits) - 1));
}

} // namespace

// --- DPX ---------------------------------------------------------------------------------------

namespace Dpx {

QByteArray encode(const QImage& source)
{
    const QImage img = argb(source);
    const bool alpha = hasAlpha(img);
    const int w = img.width(), h = img.height();
    // 10 bits RGB: una palabra por píxel. 8 bits RGBA: cuatro bytes por píxel (filas de 32 bits).
    const qint64 rowBytes = alpha ? qint64(w) * 4 : qint64(w) * 4;
    const quint32 offset = 2048;
    const quint32 size = quint32(offset + rowBytes * h);
    Writer o;
    o.out.reserve(qsizetype(size));
    o.text("SDPX", 4);
    o.u32(offset);
    o.text("V2.0", 8);
    o.u32(size);
    o.u32(1);     // ditto
    o.u32(1664);  // genérico
    o.u32(384);   // de la industria
    o.u32(0);     // del usuario
    o.zeros(100); // nombre
    o.zeros(24);  // fecha
    o.text("Kaint", 100);
    o.zeros(200); // proyecto
    o.zeros(200); // copyright
    o.u32(0xffffffffu);
    o.zeros(104);
    // Cabecera de la imagen (768).
    o.u16(0);  // de arriba abajo, de izquierda a derecha
    o.u16(1);  // un elemento
    o.u32(quint32(w));
    o.u32(quint32(h));
    for (int e = 0; e < 8; ++e) {
        if (e > 0) {
            o.fill(72, char(0xff));
            continue;
        }
        const int bits = alpha ? 8 : 10;
        o.u32(0);                       // sin signo
        o.u32(0);                       // código bajo
        o.f32(0);
        o.u32((1u << bits) - 1);        // código alto
        o.f32(2.047f);
        o.u8(alpha ? 51 : 50);          // RGBA o RGB
        o.u8(2);                        // transferencia lineal
        o.u8(2);                        // colorimetría
        o.u8(bits);
        o.u16(alpha ? 0 : 1);           // relleno «método A» en 10 bits
        o.u16(0);                       // sin compresión
        o.u32(offset);
        o.u32(0);
        o.u32(0);
        o.zeros(32);
    }
    o.zeros(52);
    // Orientación (1408), película (1664) y televisión (1920), sin datos.
    while (o.out.size() < qsizetype(offset))
        o.u8(0xff);
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (alpha) {
                o.u8(qRed(row[x]));
                o.u8(qGreen(row[x]));
                o.u8(qBlue(row[x]));
                o.u8(qAlpha(row[x]));
            } else {
                auto ten = [](int v) { return quint32(v) * 1023 / 255; };
                o.u32(ten(qRed(row[x])) << 22 | ten(qGreen(row[x])) << 12 | ten(qBlue(row[x])) << 2);
            }
        }
    }
    return o.out;
}

QImage decode(const QByteArray& data, QString* error)
{
    Reader r{data};
    if (data.size() < 1664) {
        fail(error, QObject::tr("El archivo DPX está dañado."));
        return {};
    }
    if (data.startsWith("XPDS"))
        r.big = false;
    else if (!data.startsWith("SDPX")) {
        fail(error, QObject::tr("No es un archivo DPX."));
        return {};
    }
    const quint32 offset0 = r.u32(4);
    const int w = int(r.u32(772)), h = int(r.u32(776));
    if (!sane(w, h)) {
        fail(error, QObject::tr("El archivo DPX está dañado."));
        return {};
    }
    const int e = 780;
    const int descriptor = r.u8(e + 20), bits = r.u8(e + 23), packing = r.u16(e + 24), encoding = r.u16(e + 26);
    quint32 offset = r.u32(e + 28);
    if (offset == 0 || offset == 0xffffffffu)
        offset = offset0;
    if (encoding != 0) {
        fail(error, QObject::tr("Este DPX está comprimido y Kaint no lo puede leer."));
        return {};
    }
    int channels = 3;
    if (descriptor == 51 || descriptor == 52)
        channels = 4;
    else if (descriptor == 6 || (descriptor >= 1 && descriptor <= 4))
        channels = 1;
    else if (descriptor != 50) {
        fail(error, QObject::tr("Kaint no sabe leer este tipo de DPX."));
        return {};
    }
    QImage out(w, h, QImage::Format_ARGB32);
    const qint64 samplesPerRow = qint64(w) * channels;
    std::vector<quint32> samples(static_cast<size_t>(samplesPerRow));
    qsizetype at = offset;
    for (int y = 0; y < h; ++y) {
        if (bits == 8) {
            const qint64 rowBytes = (samplesPerRow + 3) / 4 * 4;
            if (!r.ok(at, rowBytes))
                break;
            for (qint64 i = 0; i < samplesPerRow; ++i)
                samples[size_t(i)] = r.u8(at + i);
            at += rowBytes;
        } else if (bits == 16) {
            const qint64 rowBytes = (samplesPerRow * 2 + 3) / 4 * 4;
            if (!r.ok(at, rowBytes))
                break;
            for (qint64 i = 0; i < samplesPerRow; ++i)
                samples[size_t(i)] = r.u16(at + i * 2);
            at += rowBytes;
        } else if (bits == 10) {
            if (packing == 0) {
                // Empaquetado sin relleno: los bits seguidos en palabras de 32.
                const qint64 words = (samplesPerRow * 10 + 31) / 32;
                if (!r.ok(at, words * 4))
                    break;
                for (qint64 i = 0; i < samplesPerRow; ++i) {
                    const qint64 bit = i * 10;
                    const quint64 pair = quint64(r.u32(at + bit / 32 * 4)) | quint64(r.u32(at + (bit / 32 + 1) * 4)) << 32;
                    samples[size_t(i)] = quint32((pair >> (bit % 32)) & 1023);
                }
                at += words * 4;
            } else {
                // Método A (bits altos) o B (bits bajos): tres muestras por palabra.
                const qint64 words = (samplesPerRow + 2) / 3;
                if (!r.ok(at, words * 4))
                    break;
                for (qint64 i = 0; i < samplesPerRow; ++i) {
                    const quint32 word = r.u32(at + i / 3 * 4);
                    const int k = int(i % 3);
                    samples[size_t(i)] = packing == 1 ? (word >> (22 - 10 * k)) & 1023 : (word >> (20 - 10 * k)) & 1023;
                }
                at += words * 4;
            }
        } else if (bits == 12) {
            const qint64 rowBytes = (samplesPerRow * 2 + 3) / 4 * 4;
            if (!r.ok(at, rowBytes))
                break;
            for (qint64 i = 0; i < samplesPerRow; ++i)
                samples[size_t(i)] = (r.u16(at + i * 2) >> (packing == 1 ? 4 : 0)) & 4095;
            at += rowBytes;
        } else {
            fail(error, QObject::tr("Kaint no sabe leer este tipo de DPX."));
            return {};
        }
        QRgb* row = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const quint32* s = &samples[size_t(x) * size_t(channels)];
            if (channels == 1) {
                const int v = to8(s[0], bits);
                row[x] = qRgb(v, v, v);
            } else if (channels == 3) {
                row[x] = qRgb(to8(s[0], bits), to8(s[1], bits), to8(s[2], bits));
            } else if (descriptor == 52) {
                row[x] = qRgba(to8(s[3], bits), to8(s[2], bits), to8(s[1], bits), to8(s[0], bits));
            } else {
                row[x] = qRgba(to8(s[0], bits), to8(s[1], bits), to8(s[2], bits), to8(s[3], bits));
            }
        }
    }
    return out;
}

} // namespace Dpx

// --- Cineon ------------------------------------------------------------------------------------

namespace Cineon {

QByteArray encode(const QImage& source)
{
    const QImage img = argb(source);
    const int w = img.width(), h = img.height();
    const quint32 offset = 2048;
    Writer o;
    o.u32(0x802a5fd7u);
    o.u32(offset);
    o.u32(1024);
    o.u32(1024);
    o.u32(0);
    o.u32(quint32(offset + qint64(w) * h * 4));
    o.text("V4.5", 8);
    o.zeros(100);
    o.zeros(12);
    o.zeros(12);
    o.zeros(36);
    // Información de la imagen (192).
    o.u8(0);  // de izquierda a derecha y de arriba abajo
    o.u8(3);  // tres canales
    o.zeros(2);
    for (int c = 0; c < 8; ++c) {
        if (c >= 3) {
            o.zeros(28);
            continue;
        }
        o.u8(0);
        o.u8(c + 1);  // rojo, verde, azul
        o.u8(10);
        o.u8(0);
        o.u32(quint32(w));
        o.u32(quint32(h));
        o.f32(0);
        o.f32(0);
        o.f32(1023);
        o.f32(2.048f);
    }
    o.zeros(32);   // punto blanco y primarios
    o.zeros(200);  // etiqueta
    o.zeros(28);
    // Formato de los datos (680): píxeles juntos, 32 bits con tres muestras (justificado a la izquierda).
    o.u8(0);
    o.u8(5);
    o.u8(0);
    o.u8(0);
    o.u32(0);
    o.u32(0);
    o.zeros(20);
    while (o.out.size() < qsizetype(offset))
        o.u8(0);
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            auto ten = [](int v) { return quint32(v) * 1023 / 255; };
            o.u32(ten(qRed(row[x])) << 22 | ten(qGreen(row[x])) << 12 | ten(qBlue(row[x])) << 2);
        }
    }
    return o.out;
}

QImage decode(const QByteArray& data, QString* error)
{
    Reader r{data};
    if (data.size() < 1024) {
        fail(error, QObject::tr("El archivo Cineon está dañado."));
        return {};
    }
    if (r.u32(0) != 0x802a5fd7u) {
        r.big = false;
        if (r.u32(0) != 0x802a5fd7u) {
            fail(error, QObject::tr("No es un archivo Cineon."));
            return {};
        }
    }
    const quint32 offset = r.u32(4);
    const int channels = std::clamp(int(r.u8(193)), 1, 8);
    const int bits = r.u8(196 + 2);
    const int w = int(r.u32(196 + 4)), h = int(r.u32(196 + 8));
    const int packing = r.u8(681);
    if (!sane(w, h)) {
        fail(error, QObject::tr("El archivo Cineon está dañado."));
        return {};
    }
    const int used = channels >= 3 ? 3 : 1;
    QImage out(w, h, QImage::Format_ARGB32);
    const qint64 perRow = qint64(w) * channels;
    std::vector<quint32> s(static_cast<size_t>(perRow));
    qsizetype at = offset;
    for (int y = 0; y < h; ++y) {
        if (bits == 10 && packing == 5) {
            const qint64 words = (perRow + 2) / 3;
            if (!r.ok(at, words * 4))
                break;
            for (qint64 i = 0; i < perRow; ++i)
                s[size_t(i)] = (r.u32(at + i / 3 * 4) >> (22 - 10 * int(i % 3))) & 1023;
            at += words * 4;
        } else if (bits == 8) {
            const qint64 rowBytes = (perRow + 3) / 4 * 4;
            if (!r.ok(at, rowBytes))
                break;
            for (qint64 i = 0; i < perRow; ++i)
                s[size_t(i)] = r.u8(at + i);
            at += rowBytes;
        } else if (bits == 10) {
            // Bits seguidos (sin justificar).
            const qint64 words = (perRow * 10 + 31) / 32;
            if (!r.ok(at, words * 4))
                break;
            for (qint64 i = 0; i < perRow; ++i) {
                const qint64 bit = i * 10;
                const quint64 pair = quint64(r.u32(at + bit / 32 * 4)) << 32 | quint64(r.u32(at + (bit / 32 + 1) * 4));
                s[size_t(i)] = quint32((pair >> (54 - bit % 32)) & 1023);
            }
            at += words * 4;
        } else {
            fail(error, QObject::tr("Kaint no sabe leer este tipo de Cineon."));
            return {};
        }
        QRgb* row = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const quint32* p = &s[size_t(x) * size_t(channels)];
            if (used == 1) {
                const int v = to8(p[0], bits);
                row[x] = qRgb(v, v, v);
            } else {
                row[x] = qRgb(to8(p[0], bits), to8(p[1], bits), to8(p[2], bits));
            }
        }
    }
    return out;
}

} // namespace Cineon

// --- FITS --------------------------------------------------------------------------------------

namespace Fits {

namespace {

QByteArray card(const QString& key, const QString& value)
{
    QByteArray c = key.leftJustified(8, QLatin1Char(' ')).toLatin1();
    if (!value.isNull())
        c += "= " + value.rightJustified(20, QLatin1Char(' ')).toLatin1();
    return c.leftJustified(80, ' ', true);
}

} // namespace

QByteArray encode(const QImage& source)
{
    const QImage img = argb(source);
    const int w = img.width(), h = img.height();
    bool gray = true;
    for (int y = 0; y < h && gray; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x)
            if (qRed(row[x]) != qGreen(row[x]) || qGreen(row[x]) != qBlue(row[x])) {
                gray = false;
                break;
            }
    }
    QByteArray header;
    header += card(QStringLiteral("SIMPLE"), QStringLiteral("T"));
    header += card(QStringLiteral("BITPIX"), QStringLiteral("8"));
    header += card(QStringLiteral("NAXIS"), gray ? QStringLiteral("2") : QStringLiteral("3"));
    header += card(QStringLiteral("NAXIS1"), QString::number(w));
    header += card(QStringLiteral("NAXIS2"), QString::number(h));
    if (!gray)
        header += card(QStringLiteral("NAXIS3"), QStringLiteral("3"));
    header += card(QStringLiteral("CREATOR"), QStringLiteral("'Kaint   '"));
    header += card(QStringLiteral("END"), QString());
    header = header.leftJustified((header.size() + 2879) / 2880 * 2880, ' ');
    QByteArray body;
    const int planes = gray ? 1 : 3;
    body.reserve(qsizetype(w) * h * planes);
    // Los planos rojo, verde y azul; las filas, de abajo arriba (el origen de FITS está abajo).
    for (int p = 0; p < planes; ++p)
        for (int y = h - 1; y >= 0; --y) {
            const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
            for (int x = 0; x < w; ++x)
                body.append(char(p == 0 ? qRed(row[x]) : p == 1 ? qGreen(row[x]) : qBlue(row[x])));
        }
    body.append(QByteArray((2880 - body.size() % 2880) % 2880, '\0'));
    return header + body;
}

QImage decode(const QByteArray& data, QString* error)
{
    if (!data.startsWith("SIMPLE")) {
        fail(error, QObject::tr("No es un archivo FITS."));
        return {};
    }
    QHash<QString, QString> keys;
    qsizetype at = 0;
    bool end = false;
    while (!end && at + 80 <= data.size()) {
        const QString line = QString::fromLatin1(data.mid(at, 80));
        at += 80;
        const QString key = line.left(8).trimmed();
        if (key == QLatin1String("END"))
            end = true;
        else if (line.mid(8, 2) == QLatin1String("= ")) {
            QString value = line.mid(10);
            const int slash = value.indexOf(QLatin1Char('/'));
            if (slash >= 0 && !value.trimmed().startsWith(QLatin1Char('\'')))
                value = value.left(slash);
            keys.insert(key, value.trimmed());
        }
    }
    if (!end) {
        fail(error, QObject::tr("El archivo FITS está dañado."));
        return {};
    }
    at = (at + 2879) / 2880 * 2880;
    const int bitpix = keys.value(QStringLiteral("BITPIX")).toInt();
    const int naxis = keys.value(QStringLiteral("NAXIS")).toInt();
    const int w = keys.value(QStringLiteral("NAXIS1")).toInt(), h = naxis >= 2 ? keys.value(QStringLiteral("NAXIS2")).toInt() : 1;
    const int planes = naxis >= 3 ? std::max(1, keys.value(QStringLiteral("NAXIS3")).toInt()) : 1;
    const double bscale = keys.contains(QStringLiteral("BSCALE")) ? keys.value(QStringLiteral("BSCALE")).toDouble() : 1.0;
    const double bzero = keys.value(QStringLiteral("BZERO")).toDouble();
    const int bytes = std::abs(bitpix) / 8;
    if (!sane(w, h) || (bitpix != 8 && bitpix != 16 && bitpix != 32 && bitpix != 64 && bitpix != -32 && bitpix != -64)) {
        fail(error, QObject::tr("Kaint no sabe leer este tipo de FITS."));
        return {};
    }
    const int used = planes >= 3 ? 3 : 1;
    const qint64 planeSize = qint64(w) * h;
    if (at + planeSize * used * bytes > data.size()) {
        fail(error, QObject::tr("El archivo FITS está dañado."));
        return {};
    }
    Reader r{data};
    auto raw = [&](qint64 i) -> double {
        const qsizetype p = at + qsizetype(i) * bytes;
        switch (bitpix) {
        case 8: return r.u8(p);
        case 16: return qint16(r.u16(p));
        case 32: return qint32(r.u32(p));
        case 64: return double(qint64(quint64(r.u32(p)) << 32 | r.u32(p + 4)));
        case -32: return r.f32(p);
        default: return r.f64(p);
        }
    };
    std::vector<float> values(static_cast<size_t>(planeSize * used));
    double lo = std::numeric_limits<double>::max(), hi = std::numeric_limits<double>::lowest();
    for (qint64 i = 0; i < planeSize * used; ++i) {
        const double v = bzero + bscale * raw(i);
        values[size_t(i)] = float(v);
        if (std::isfinite(v)) {
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
    }
    // 8 bits: tal cual; los demás, del mínimo al máximo.
    if (bitpix == 8 && bscale == 1.0 && bzero == 0.0) {
        lo = 0;
        hi = 255;
    }
    const double range = hi > lo ? hi - lo : 1.0;
    QImage out(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y) {
        QRgb* row = reinterpret_cast<QRgb*>(out.scanLine(h - 1 - y));
        for (int x = 0; x < w; ++x) {
            int c[3];
            for (int p = 0; p < 3; ++p) {
                const float v = values[size_t((used == 3 ? p : 0) * planeSize + qint64(y) * w + x)];
                c[p] = std::isfinite(v) ? std::clamp(int(std::lround((v - lo) / range * 255)), 0, 255) : 0;
            }
            row[x] = qRgb(c[0], c[1], c[2]);
        }
    }
    return out;
}

} // namespace Fits

// --- PFM ---------------------------------------------------------------------------------------

namespace Pfm {

QByteArray encode(const QImage& source)
{
    const QImage img = argb(source);
    const int w = img.width(), h = img.height();
    Writer o;
    o.out = QStringLiteral("PF\n%1 %2\n-1.0\n").arg(w).arg(h).toLatin1();
    double table[256];
    for (int i = 0; i < 256; ++i)
        table[i] = toLinear(i);
    for (int y = h - 1; y >= 0; --y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            o.f32le(float(table[qRed(row[x])]));
            o.f32le(float(table[qGreen(row[x])]));
            o.f32le(float(table[qBlue(row[x])]));
        }
    }
    return o.out;
}

QImage decode(const QByteArray& data, QString* error)
{
    // Tres líneas de texto: el tipo, el tamaño y la escala (negativa: bytes al revés).
    qsizetype at = 0;
    QList<QByteArray> fields;
    while (fields.size() < 4 && at < data.size() && at < 256) {
        while (at < data.size() && std::isspace(uchar(data[at])))
            ++at;
        const qsizetype start = at;
        while (at < data.size() && !std::isspace(uchar(data[at])))
            ++at;
        fields << data.mid(start, at - start);
    }
    ++at;
    if (fields.size() < 4 || (fields[0] != "PF" && fields[0] != "Pf")) {
        fail(error, QObject::tr("No es un archivo PFM."));
        return {};
    }
    const int channels = fields[0] == "PF" ? 3 : 1;
    const int w = fields[1].toInt(), h = fields[2].toInt();
    const double scale = fields[3].toDouble();
    if (!sane(w, h) || at + qint64(w) * h * channels * 4 > data.size()) {
        fail(error, QObject::tr("El archivo PFM está dañado."));
        return {};
    }
    Reader r{data};
    r.big = scale > 0;
    QImage out(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y) {
        QRgb* row = reinterpret_cast<QRgb*>(out.scanLine(h - 1 - y));
        for (int x = 0; x < w; ++x) {
            const qsizetype p = at + (qsizetype(y) * w + x) * channels * 4;
            const int rr = fromLinear(r.f32(p));
            row[x] = channels == 3 ? qRgb(rr, fromLinear(r.f32(p + 4)), fromLinear(r.f32(p + 8))) : qRgb(rr, rr, rr);
        }
    }
    return out;
}

} // namespace Pfm

// --- Radiance HDR ------------------------------------------------------------------------------

namespace Hdr {

QByteArray encode(const QImage& source)
{
    const QImage img = argb(source);
    const int w = img.width(), h = img.height();
    QByteArray out = QStringLiteral("#?RADIANCE\n# Kaint\nFORMAT=32-bit_rle_rgbe\n\n-Y %1 +X %2\n").arg(h).arg(w).toLatin1();
    double table[256];
    for (int i = 0; i < 256; ++i)
        table[i] = toLinear(i);
    std::vector<uchar> line(size_t(w) * 4);
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            const double r = table[qRed(row[x])], g = table[qGreen(row[x])], b = table[qBlue(row[x])];
            const double v = std::max({r, g, b});
            uchar* p = &line[size_t(x) * 4];
            if (v < 1e-32) {
                p[0] = p[1] = p[2] = p[3] = 0;
            } else {
                int e;
                const double m = std::frexp(v, &e) * 256.0 / v;
                p[0] = uchar(std::min(255.0, r * m));
                p[1] = uchar(std::min(255.0, g * m));
                p[2] = uchar(std::min(255.0, b * m));
                p[3] = uchar(e + 128);
            }
        }
        if (w < 8 || w > 0x7fff) {
            out.append(reinterpret_cast<const char*>(line.data()), qsizetype(line.size()));
            continue;
        }
        // RLE de líneas nuevas: cada canal por separado, en tramos de hasta 128 (repetidos o no).
        out.append(char(2));
        out.append(char(2));
        out.append(char(w >> 8));
        out.append(char(w & 0xff));
        for (int c = 0; c < 4; ++c) {
            int x = 0;
            while (x < w) {
                int run = 1;
                while (x + run < w && run < 127 && line[size_t(x + run) * 4 + size_t(c)] == line[size_t(x) * 4 + size_t(c)])
                    ++run;
                if (run >= 3) {
                    out.append(char(128 + run));
                    out.append(char(line[size_t(x) * 4 + size_t(c)]));
                    x += run;
                    continue;
                }
                int n = 0;
                while (x + n < w && n < 128) {
                    int r2 = 1;
                    while (x + n + r2 < w && r2 < 3 && line[size_t(x + n + r2) * 4 + size_t(c)] == line[size_t(x + n) * 4 + size_t(c)])
                        ++r2;
                    if (r2 >= 3)
                        break;
                    ++n;
                }
                out.append(char(n));
                for (int k = 0; k < n; ++k)
                    out.append(char(line[size_t(x + k) * 4 + size_t(c)]));
                x += n;
            }
        }
    }
    return out;
}

QImage decode(const QByteArray& data, QString* error)
{
    if (!data.startsWith("#?")) {
        fail(error, QObject::tr("No es un archivo Radiance HDR."));
        return {};
    }
    // La cabecera hasta una línea vacía; luego el tamaño («-Y alto +X ancho»).
    qsizetype at = data.indexOf("\n\n");
    if (at < 0) {
        fail(error, QObject::tr("El archivo Radiance HDR está dañado."));
        return {};
    }
    at += 2;
    const qsizetype eol = data.indexOf('\n', at);
    const QStringList size = QString::fromLatin1(data.mid(at, eol - at)).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    at = eol + 1;
    if (size.size() != 4 || eol < 0) {
        fail(error, QObject::tr("El archivo Radiance HDR está dañado."));
        return {};
    }
    const bool rowsFirst = size[0].endsWith(QLatin1Char('Y'));
    const int h = (rowsFirst ? size[1] : size[3]).toInt(), w = (rowsFirst ? size[3] : size[1]).toInt();
    const bool flipY = rowsFirst ? size[0] == QLatin1String("+Y") : size[2] == QLatin1String("+Y");
    if (!sane(w, h)) {
        fail(error, QObject::tr("El archivo Radiance HDR está dañado."));
        return {};
    }
    QImage out(w, h, QImage::Format_ARGB32);
    std::vector<uchar> line(size_t(w) * 4);
    auto byte = [&](qsizetype i) { return i < data.size() ? uchar(data[i]) : uchar(0); };
    for (int y = 0; y < h && at < data.size(); ++y) {
        if (w >= 8 && w <= 0x7fff && byte(at) == 2 && byte(at + 1) == 2 && !(byte(at + 2) & 0x80)) {
            at += 4;
            for (int c = 0; c < 4; ++c) {
                int x = 0;
                while (x < w && at < data.size()) {
                    int n = byte(at++);
                    if (n > 128) {
                        n -= 128;
                        const uchar v = byte(at++);
                        for (int k = 0; k < n && x < w; ++k)
                            line[size_t(x++) * 4 + size_t(c)] = v;
                    } else {
                        for (int k = 0; k < n && x < w; ++k)
                            line[size_t(x++) * 4 + size_t(c)] = byte(at++);
                    }
                }
            }
        } else {
            // Sin comprimir (o la RLE antigua: un píxel 1,1,1 repite el anterior).
            int x = 0, shift = 0;
            while (x < w && at + 4 <= data.size()) {
                const uchar p[4] = {byte(at), byte(at + 1), byte(at + 2), byte(at + 3)};
                at += 4;
                if (p[0] == 1 && p[1] == 1 && p[2] == 1 && x > 0) {
                    const int n = p[3] << shift;
                    for (int k = 0; k < n && x < w; ++k, ++x)
                        std::memcpy(&line[size_t(x) * 4], &line[size_t(x - 1) * 4], 4);
                    shift += 8;
                    continue;
                }
                std::memcpy(&line[size_t(x) * 4], p, 4);
                ++x;
                shift = 0;
            }
        }
        QRgb* row = reinterpret_cast<QRgb*>(out.scanLine(flipY ? h - 1 - y : y));
        for (int x = 0; x < w; ++x) {
            const uchar* p = &line[size_t(x) * 4];
            if (p[3] == 0) {
                row[x] = qRgb(0, 0, 0);
                continue;
            }
            const double f = std::ldexp(1.0, int(p[3]) - 136);
            row[x] = qRgb(fromLinear(p[0] * f), fromLinear(p[1] * f), fromLinear(p[2] * f));
        }
    }
    return out;
}

} // namespace Hdr

// --- IFF (ILBM y PBM) --------------------------------------------------------------------------

namespace Iff {

namespace {

void byteRun1(QByteArray& out, const uchar* src, int n)
{
    int i = 0;
    while (i < n) {
        int run = 1;
        while (i + run < n && run < 128 && src[i + run] == src[i])
            ++run;
        if (run >= 3) {
            out.append(char(1 - run));
            out.append(char(src[i]));
            i += run;
            continue;
        }
        int lit = 0;
        while (i + lit < n && lit < 128) {
            if (i + lit + 2 < n && src[i + lit] == src[i + lit + 1] && src[i + lit] == src[i + lit + 2])
                break;
            ++lit;
        }
        out.append(char(lit - 1));
        out.append(reinterpret_cast<const char*>(src + i), lit);
        i += lit;
    }
}

void chunk(QByteArray& out, const char* id, const QByteArray& body)
{
    Writer w;
    w.out.append(id, 4);
    w.u32(quint32(body.size()));
    out += w.out + body;
    if (body.size() & 1)
        out.append('\0');
}

} // namespace

QByteArray encode(const QImage& source)
{
    const QImage img = argb(source);
    const int w = img.width(), h = img.height();
    Writer bmhd;
    bmhd.u16(w);
    bmhd.u16(h);
    bmhd.u16(0);
    bmhd.u16(0);
    bmhd.u8(24);  // planos
    bmhd.u8(0);   // sin máscara
    bmhd.u8(1);   // ByteRun1
    bmhd.u8(0);
    bmhd.u16(0);
    bmhd.u8(1);
    bmhd.u8(1);
    bmhd.u16(w);
    bmhd.u16(h);
    const int rowBytes = (w + 15) / 16 * 2;
    QByteArray body;
    std::vector<uchar> plane(static_cast<size_t>(rowBytes));
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int p = 0; p < 24; ++p) {
            std::fill(plane.begin(), plane.end(), 0);
            const int shift = p < 8 ? 16 + p : p < 16 ? 8 + (p - 8) : p - 16;
            for (int x = 0; x < w; ++x)
                if ((row[x] >> shift) & 1)
                    plane[size_t(x >> 3)] |= uchar(0x80 >> (x & 7));
            byteRun1(body, plane.data(), rowBytes);
        }
    }
    QByteArray form("ILBM");
    chunk(form, "BMHD", bmhd.out);
    chunk(form, "BODY", body);
    QByteArray out;
    chunk(out, "FORM", form);
    return out;
}

QImage decode(const QByteArray& data, QString* error)
{
    Reader r{data};
    if (!data.startsWith("FORM") || data.size() < 12 || (data.mid(8, 4) != "ILBM" && data.mid(8, 4) != "PBM ")) {
        fail(error, QObject::tr("No es una imagen IFF (ILBM o PBM)."));
        return {};
    }
    const bool pbm = data.mid(8, 4) == "PBM ";
    int w = 0, h = 0, planes = 0, masking = 0, compression = 0;
    QList<QRgb> cmap;
    quint32 camg = 0;
    QByteArray body;
    for (qsizetype at = 12; at + 8 <= data.size();) {
        const QByteArray id = data.mid(at, 4);
        const quint32 len = r.u32(at + 4);
        const qsizetype start = at + 8;
        if (id == "BMHD") {
            w = r.u16(start);
            h = r.u16(start + 2);
            planes = r.u8(start + 8);
            masking = r.u8(start + 9);
            compression = r.u8(start + 10);
        } else if (id == "CMAP") {
            for (quint32 i = 0; i + 3 <= len; i += 3)
                cmap << qRgb(r.u8(start + i), r.u8(start + i + 1), r.u8(start + i + 2));
        } else if (id == "CAMG") {
            camg = r.u32(start);
        } else if (id == "BODY") {
            body = data.mid(start, len);
        }
        at = start + qsizetype(len) + (len & 1);
    }
    if (!sane(w, h) || body.isEmpty() || planes < 1 || planes > 32) {
        fail(error, QObject::tr("La imagen IFF está dañada."));
        return {};
    }
    // Extra Half-Brite: 32 colores más, los mismos a la mitad de brillo.
    if ((camg & 0x80) && cmap.size() >= 32)
        for (int i = 0; i < 32; ++i)
            cmap << qRgb(qRed(cmap[i]) / 2, qGreen(cmap[i]) / 2, qBlue(cmap[i]) / 2);
    const bool ham = (camg & 0x800) && !pbm && (planes == 6 || planes == 8);
    const int rowBytes = pbm ? (w + 1) / 2 * 2 : (w + 15) / 16 * 2;
    const int rows = pbm ? 1 : planes + (masking == 1 ? 1 : 0);
    QByteArray raw;
    raw.reserve(qsizetype(rowBytes) * rows * h);
    if (compression == 1) {
        qsizetype i = 0;
        const qsizetype need = qsizetype(rowBytes) * rows * h;
        while (i < body.size() && raw.size() < need) {
            const int n = qint8(body[i++]);
            if (n >= 0) {
                raw.append(body.mid(i, n + 1));
                i += n + 1;
            } else if (n != -128) {
                raw.append(QByteArray(1 - n, i < body.size() ? body[i] : '\0'));
                ++i;
            }
        }
    } else {
        raw = body;
    }
    raw.append(QByteArray(std::max<qsizetype>(0, qsizetype(rowBytes) * rows * h - raw.size()), '\0'));
    QImage out(w, h, QImage::Format_ARGB32);
    auto color = [&](int i) { return i < cmap.size() ? cmap[i] : qRgb(i, i, i); };
    for (int y = 0; y < h; ++y) {
        QRgb* row = reinterpret_cast<QRgb*>(out.scanLine(y));
        const uchar* line = reinterpret_cast<const uchar*>(raw.constData()) + qsizetype(rowBytes) * rows * y;
        QRgb hamColor = color(0);
        for (int x = 0; x < w; ++x) {
            if (pbm) {
                row[x] = color(line[x]);
                continue;
            }
            quint32 v = 0;
            for (int p = 0; p < planes; ++p)
                if (line[qsizetype(p) * rowBytes + (x >> 3)] & (0x80 >> (x & 7)))
                    v |= 1u << p;
            if (planes == 24 || planes == 32) {
                row[x] = qRgba(int(v & 0xff), int((v >> 8) & 0xff), int((v >> 16) & 0xff), planes == 32 ? int(v >> 24) : 255);
            } else if (ham) {
                const int bits = planes - 2, ctl = int(v >> bits), val = int(v & ((1u << bits) - 1));
                const int c8 = bits == 4 ? val * 17 : val << 2 | val >> 4;
                if (ctl == 0)
                    hamColor = color(val);
                else if (ctl == 1)
                    hamColor = qRgb(qRed(hamColor), qGreen(hamColor), c8);
                else if (ctl == 2)
                    hamColor = qRgb(c8, qGreen(hamColor), qBlue(hamColor));
                else
                    hamColor = qRgb(qRed(hamColor), c8, qBlue(hamColor));
                row[x] = hamColor;
            } else {
                row[x] = color(int(v));
            }
        }
    }
    return out;
}

} // namespace Iff

// --- DICOM -------------------------------------------------------------------------------------

namespace Dicom {

namespace {

bool longLength(const QByteArray& vr)
{
    static const QList<QByteArray> vrs{"OB", "OW", "OF", "SQ", "UT", "UN", "OD", "OL", "UC", "UR", "OV", "SV", "UV"};
    return vrs.contains(vr);
}

struct Parser {
    const QByteArray& d;
    Reader r;
    bool explicitVr = true;
    QHash<quint32, QByteArray> values;
    qsizetype pixelAt = -1;
    qint64 pixelLength = 0;
    bool encapsulated = false;
    // Dónde acaba la meta (grupo 0002), que siempre va explícita y en little endian.
    qsizetype metaEnd = -1;

    explicit Parser(const QByteArray& data)
        : d(data)
        , r{data, false}
    {
    }

    // Recorre elementos desde 'at' hasta 'end' (o hasta un delimitador); 'top': los que cuentan.
    qsizetype parse(qsizetype at, qsizetype end, bool top, int depth = 0)
    {
        while (at + 8 <= end && depth < 16) {
            const quint16 group = r.u16(at), element = r.u16(at + 2);
            const quint32 tag = quint32(group) << 16 | element;
            if (group == 0xfffe) {
                // Delimitadores de elemento o de secuencia.
                const quint32 len = r.u32(at + 4);
                if (element == 0xe00d || element == 0xe0dd)
                    return at + 8;
                at += 8;
                if (element == 0xe000 && len != 0xffffffffu)
                    at += len;
                else if (element == 0xe000)
                    at = parse(at, end, false, depth + 1);
                continue;
            }
            const bool meta = group == 0x0002;
            if (!meta && top && metaEnd < 0)
                metaEnd = at;
            const bool ex = explicitVr || meta;
            QByteArray vr;
            quint32 len;
            qsizetype value;
            if (ex) {
                vr = d.mid(at + 4, 2);
                if (longLength(vr)) {
                    len = r.u32(at + 8);
                    value = at + 12;
                } else {
                    len = r.u16(at + 6);
                    value = at + 8;
                }
            } else {
                len = r.u32(at + 4);
                value = at + 8;
            }
            if (tag == 0x7fe00010 && top) {
                pixelAt = value;
                encapsulated = len == 0xffffffffu;
                pixelLength = encapsulated ? d.size() - value : qint64(len);
                return end;
            }
            if (len == 0xffffffffu) {
                // Secuencia de largo indefinido: sus elementos hasta el delimitador.
                at = parse(value, end, false, depth + 1);
                continue;
            }
            if (top && len < 4096)
                values.insert(tag, d.mid(value, len));
            at = value + qsizetype(len);
        }
        return at;
    }

    QString text(quint32 tag) const { return QString::fromLatin1(values.value(tag)).trimmed().remove(QChar(0)); }
    int us(quint32 tag) const
    {
        const QByteArray v = values.value(tag);
        if (v.size() < 2)
            return 0;
        return r.big ? (uchar(v[0]) << 8 | uchar(v[1])) : (uchar(v[1]) << 8 | uchar(v[0]));
    }
    double ds(quint32 tag, double fallback) const
    {
        bool ok = false;
        const double v = text(tag).section(QLatin1Char('\\'), 0, 0).toDouble(&ok);
        return ok ? v : fallback;
    }
};

} // namespace

QImage decode(const QByteArray& data, QString* error)
{
    qsizetype start = 0;
    if (data.size() >= 132 && data.mid(128, 4) == "DICM")
        start = 132;
    Parser p(data);
    // La meta (siempre explícita y en little endian) dice cómo va el resto.
    p.parse(start, data.size(), true);
    const QString syntax = p.text(0x00020010);
    const qsizetype body = p.metaEnd >= 0 ? p.metaEnd : start;
    if (syntax == QLatin1String("1.2.840.10008.1.2"))
        p.explicitVr = false;
    if (syntax == QLatin1String("1.2.840.10008.1.2.2"))
        p.r.big = true;
    // Sin meta (los antiguos de ACR-NEMA): explícito si tras la etiqueta vienen dos letras.
    if (syntax.isEmpty() && body + 6 <= data.size())
        p.explicitVr = std::isupper(uchar(data[body + 4])) && std::isupper(uchar(data[body + 5]));
    if (syntax != QLatin1String("1.2.840.10008.1.2.1")) {
        const QHash<quint32, QByteArray> meta = p.values;
        p.values.clear();
        p.pixelAt = -1;
        p.parse(body, data.size(), true);
        for (auto it = meta.cbegin(); it != meta.cend(); ++it)
            if ((it.key() >> 16) == 0x0002)
                p.values.insert(it.key(), it.value());
    }
    if (p.pixelAt < 0) {
        fail(error, start ? QObject::tr("El archivo DICOM no tiene imagen.") : QObject::tr("No es un archivo DICOM."));
        return {};
    }
    const int rows = p.us(0x00280010), cols = p.us(0x00280011);
    const int spp = std::max(1, p.us(0x00280002)), allocated = std::max(8, p.us(0x00280100));
    const int stored = p.us(0x00280101) ? p.us(0x00280101) : allocated;
    const bool isSigned = p.us(0x00280103) == 1, planar = p.us(0x00280006) == 1;
    const QString photometric = p.text(0x00280004);
    if (!sane(cols, rows)) {
        fail(error, QObject::tr("El archivo DICOM está dañado."));
        return {};
    }
    // Comprimido con JPEG: el primer fragmento, con el lector de JPEG.
    if (p.encapsulated) {
        qsizetype at = p.pixelAt;
        // La tabla de desplazamientos y luego los fragmentos.
        for (int item = 0; item < 2 && at + 8 <= data.size(); ++item) {
            const quint32 len = p.r.u32(at + 4);
            if (p.r.u16(at) != 0xfffe || p.r.u16(at + 2) != 0xe000)
                break;
            if (item == 1) {
                QImage img = QImage::fromData(data.mid(at + 8, len));
                if (img.isNull()) {
                    fail(error, QObject::tr("Este DICOM está comprimido de una forma que Kaint no sabe leer."));
                    return {};
                }
                return img.convertToFormat(QImage::Format_ARGB32);
            }
            at += 8 + qsizetype(len);
        }
        fail(error, QObject::tr("Este DICOM está comprimido de una forma que Kaint no sabe leer."));
        return {};
    }
    const int bytes = allocated / 8;
    const qint64 count = qint64(rows) * cols * spp;
    if (p.pixelAt + count * bytes > data.size()) {
        fail(error, QObject::tr("El archivo DICOM está dañado."));
        return {};
    }
    QImage out(cols, rows, QImage::Format_ARGB32);
    if (spp >= 3) {
        for (int y = 0; y < rows; ++y) {
            QRgb* row = reinterpret_cast<QRgb*>(out.scanLine(y));
            for (int x = 0; x < cols; ++x) {
                int c[3];
                for (int k = 0; k < 3; ++k) {
                    const qint64 i = planar ? qint64(k) * rows * cols + qint64(y) * cols + x : (qint64(y) * cols + x) * spp + k;
                    c[k] = bytes == 1 ? p.r.u8(p.pixelAt + i) : p.r.u16(p.pixelAt + i * 2) >> std::max(0, stored - 8);
                }
                if (photometric.startsWith(QLatin1String("YBR"))) {
                    const double yy = c[0], cb = c[1] - 128, cr = c[2] - 128;
                    row[x] = qRgb(std::clamp(int(yy + 1.402 * cr), 0, 255), std::clamp(int(yy - 0.344136 * cb - 0.714136 * cr), 0, 255),
                                  std::clamp(int(yy + 1.772 * cb), 0, 255));
                } else {
                    row[x] = qRgb(c[0], c[1], c[2]);
                }
            }
        }
        return out;
    }
    // Grises: el valor del aparato (pendiente y desplazamiento) y la ventana del archivo (o del mínimo
    // al máximo).
    const double slope = p.ds(0x00281053, 1.0), intercept = p.ds(0x00281052, 0.0);
    std::vector<double> v(size_t(qint64(rows) * cols));
    const quint32 mask = stored >= 32 ? 0xffffffffu : (1u << stored) - 1;
    double lo = std::numeric_limits<double>::max(), hi = std::numeric_limits<double>::lowest();
    for (qint64 i = 0; i < qint64(v.size()); ++i) {
        quint32 raw = bytes == 1 ? p.r.u8(p.pixelAt + i) : bytes == 2 ? p.r.u16(p.pixelAt + i * 2) : p.r.u32(p.pixelAt + i * 4);
        raw &= mask;
        qint64 s = raw;
        if (isSigned && stored < 32 && (raw & (1u << (stored - 1))))
            s = qint64(raw) - (qint64(1) << stored);
        v[size_t(i)] = s * slope + intercept;
        lo = std::min(lo, v[size_t(i)]);
        hi = std::max(hi, v[size_t(i)]);
    }
    double center = p.ds(0x00281050, std::numeric_limits<double>::quiet_NaN());
    double width = p.ds(0x00281051, std::numeric_limits<double>::quiet_NaN());
    if (!std::isfinite(center) || !std::isfinite(width) || width <= 1) {
        center = (lo + hi) / 2;
        width = std::max(1.0, hi - lo);
    }
    const bool invert = photometric == QLatin1String("MONOCHROME1");
    for (int y = 0; y < rows; ++y) {
        QRgb* row = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < cols; ++x) {
            const double t = (v[size_t(qint64(y) * cols + x)] - (center - width / 2)) / width;
            int g = std::clamp(int(std::lround(t * 255)), 0, 255);
            if (invert)
                g = 255 - g;
            row[x] = qRgb(g, g, g);
        }
    }
    return out;
}

} // namespace Dicom

// --- PDF ---------------------------------------------------------------------------------------

namespace PdfExport {

QByteArray encode(const QImage& image, int dpi)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    {
        QPdfWriter pdf(&buffer);
        dpi = std::max(1, dpi);
        pdf.setResolution(dpi);
        pdf.setCreator(QStringLiteral("Kaint"));
        const QSizeF points(image.width() * 72.0 / dpi, image.height() * 72.0 / dpi);
        pdf.setPageSize(QPageSize(points, QPageSize::Point, QString(), QPageSize::ExactMatch));
        pdf.setPageMargins(QMarginsF(0, 0, 0, 0));
        QPainter p(&pdf);
        p.drawImage(QRect(0, 0, image.width(), image.height()), image);
    }
    return bytes;
}

} // namespace PdfExport
