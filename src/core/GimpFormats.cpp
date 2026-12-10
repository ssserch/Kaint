#include "core/GimpFormats.h"

#include "core/ExtraFormats.h"
#include "core/Gif.h"

#include <QBuffer>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QObject>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUuid>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <functional>
#include <vector>

namespace {

// Lectura con límites: pasado el final, ceros y 'bad'.
struct Reader {
    const QByteArray& d;
    qsizetype pos = 0;
    bool bad = false;
    bool has(qsizetype n) const { return n >= 0 && pos + n <= d.size(); }
    quint8 u8()
    {
        if (!has(1)) {
            bad = true;
            return 0;
        }
        return quint8(d[pos++]);
    }
    quint16 be16()
    {
        const quint16 hi = u8();
        return quint16(hi << 8 | u8());
    }
    quint32 be32()
    {
        const quint32 hi = be16();
        return hi << 16 | be16();
    }
    quint16 le16()
    {
        const quint16 lo = u8();
        return quint16(lo | u8() << 8);
    }
    quint32 le32()
    {
        const quint32 lo = le16();
        return lo | quint32(le16()) << 16;
    }
};

void be16(QByteArray& o, quint32 v)
{
    o.append(char(v >> 8));
    o.append(char(v));
}
void be32(QByteArray& o, quint32 v)
{
    be16(o, v >> 16);
    be16(o, v);
}
void le16(QByteArray& o, quint32 v)
{
    o.append(char(v));
    o.append(char(v >> 8));
}
void le32(QByteArray& o, quint32 v)
{
    le16(o, v);
    le16(o, v >> 16);
}

QImage fail(QString* error, const QString& format)
{
    if (error)
        *error = QObject::tr("El archivo %1 está dañado o no es compatible.").arg(format);
    return {};
}

bool badSize(qint64 w, qint64 h)
{
    return w <= 0 || h <= 0 || w > 65535 || h > 65535 || w * h > qint64(16384) * 16384;
}

QImage argb(const QImage& image)
{
    return image.convertToFormat(QImage::Format_ARGB32);
}

bool transparent(const QImage& img)
{
    for (int y = 0; y < img.height(); ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x)
            if (qAlpha(row[x]) != 255)
                return true;
    }
    return false;
}

// Sobre blanco (para los formatos sin transparencia).
QImage opaque(const QImage& image)
{
    QImage out(image.size(), QImage::Format_RGB32);
    out.fill(Qt::white);
    QPainter p(&out);
    p.drawImage(0, 0, image);
    p.end();
    return out;
}

// Un archivo C: el nombre como identificador (letras, números y _).
QString identifier(const QString& name, const QString& fallback)
{
    QString id;
    for (const QChar c : name)
        id += c.isLetterOrNumber() && c.unicode() < 128 ? c : QLatin1Char('_');
    if (id.isEmpty() || id.front().isDigit())
        id.prepend(fallback + QLatin1Char('_'));
    return id;
}

// PackBits (MacPaint, por filas).
void packBits(QByteArray& out, const uchar* p, int n)
{
    for (int i = 0; i < n;) {
        int run = 1;
        while (i + run < n && run < 128 && p[i + run] == p[i])
            ++run;
        if (run >= 2) {
            out.append(char(257 - run));
            out.append(char(p[i]));
            i += run;
            continue;
        }
        int lit = 1;
        while (i + lit < n && lit < 128 && !(i + lit + 1 < n && p[i + lit] == p[i + lit + 1]))
            ++lit;
        out.append(char(lit - 1));
        out.append(reinterpret_cast<const char*>(p + i), lit);
        i += lit;
    }
}

} // namespace

// --- Sun Raster ----------------------------------------------------------------------------------

namespace SunRaster {

QByteArray encode(const QImage& image)
{
    const QImage img = argb(image);
    const bool alpha = transparent(img);
    const int w = img.width(), h = img.height(), bpp = alpha ? 4 : 3, rowBytes = (w * bpp + 1) & ~1;
    QByteArray raw(qsizetype(rowBytes) * h, '\0');
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        uchar* p = reinterpret_cast<uchar*>(raw.data()) + qsizetype(rowBytes) * y;
        for (int x = 0; x < w; ++x) {
            // (Orden estándar: XBGR y BGR; la X, la transparencia.)
            if (alpha)
                *p++ = uchar(qAlpha(row[x]));
            *p++ = uchar(qBlue(row[x]));
            *p++ = uchar(qGreen(row[x]));
            *p++ = uchar(qRed(row[x]));
        }
    }
    // RLE: 0x80 n v = n + 1 veces v; 0x80 0 = un 0x80.
    QByteArray rle;
    const uchar* s = reinterpret_cast<const uchar*>(raw.constData());
    for (qsizetype i = 0, n = raw.size(); i < n;) {
        int run = 1;
        while (i + run < n && run < 256 && s[i + run] == s[i])
            ++run;
        if (run >= 3 || (s[i] == 0x80 && run == 2)) {
            rle.append(char(0x80));
            rle.append(char(run - 1));
            rle.append(char(s[i]));
        } else {
            for (int k = 0; k < run; ++k) {
                rle.append(char(s[i]));
                if (s[i] == 0x80)
                    rle.append('\0');
            }
        }
        i += run;
    }
    QByteArray out;
    be32(out, 0x59a66a95);
    be32(out, w);
    be32(out, h);
    be32(out, bpp * 8);
    be32(out, quint32(rle.size()));
    be32(out, 2);
    be32(out, 0);
    be32(out, 0);
    return out + rle;
}

QImage decode(const QByteArray& data, QString* error)
{
    Reader r{data};
    const QString name = QStringLiteral("Sun Raster");
    if (r.be32() != 0x59a66a95)
        return fail(error, name);
    const quint32 w = r.be32(), h = r.be32(), depth = r.be32();
    r.be32();
    const quint32 type = r.be32(), maptype = r.be32(), maplen = r.be32();
    if (r.bad || badSize(w, h) || (depth != 1 && depth != 8 && depth != 24 && depth != 32) || type > 3 || !r.has(maplen))
        return fail(error, name);
    QList<QRgb> map;
    if (maptype == 1 && maplen >= 3) {
        const int n = int(maplen / 3);
        const uchar* m = reinterpret_cast<const uchar*>(data.constData() + r.pos);
        for (int i = 0; i < n; ++i)
            map << qRgb(m[i], m[n + i], m[2 * n + i]);
    }
    r.pos += maplen;
    const qsizetype rowBytes = ((qsizetype(w) * depth + 15) / 16) * 2, need = rowBytes * h;
    QByteArray pixels = data.mid(r.pos);
    if (type == 2) {
        QByteArray plain;
        plain.reserve(need);
        const uchar* s = reinterpret_cast<const uchar*>(pixels.constData());
        for (qsizetype i = 0, n = pixels.size(); i < n && plain.size() < need;) {
            const uchar b = s[i++];
            if (b != 0x80) {
                plain.append(char(b));
            } else if (i < n && s[i] == 0) {
                plain.append(char(0x80));
                ++i;
            } else if (i + 1 < n) {
                plain.append(qsizetype(s[i]) + 1, char(s[i + 1]));
                i += 2;
            } else {
                break;
            }
        }
        pixels = plain;
    }
    if (pixels.size() < need)
        return fail(error, name);
    // De 32 bits: la X es la transparencia si alguna no es 0 (si no, relleno).
    bool alpha = false;
    if (depth == 32)
        for (quint32 y = 0; y < h && !alpha; ++y)
            for (quint32 x = 0; x < w && !alpha; ++x)
                alpha = pixels[y * rowBytes + x * 4] != 0;
    QImage out(int(w), int(h), QImage::Format_ARGB32);
    for (quint32 y = 0; y < h; ++y) {
        const uchar* s = reinterpret_cast<const uchar*>(pixels.constData()) + y * rowBytes;
        QRgb* d = reinterpret_cast<QRgb*>(out.scanLine(int(y)));
        for (quint32 x = 0; x < w; ++x) {
            if (depth == 1) {
                const int bit = s[x >> 3] >> (7 - (x & 7)) & 1;
                d[x] = map.size() >= 2 ? map[bit] : bit ? qRgb(0, 0, 0) : qRgb(255, 255, 255);
            } else if (depth == 8) {
                d[x] = s[x] < map.size() ? map[s[x]] : qRgb(s[x], s[x], s[x]);
            } else if (depth == 24) {
                const uchar* p = s + x * 3;
                d[x] = type == 3 ? qRgb(p[0], p[1], p[2]) : qRgb(p[2], p[1], p[0]);
            } else {
                const uchar* p = s + x * 4;
                const int a = alpha ? p[0] : 255;
                d[x] = type == 3 ? qRgba(p[1], p[2], p[3], a) : qRgba(p[3], p[2], p[1], a);
            }
        }
    }
    return out;
}

} // namespace SunRaster

// --- X Window Dump -------------------------------------------------------------------------------

namespace Xwd {

QByteArray encode(const QImage& image)
{
    const QImage img = opaque(image);
    const int w = img.width(), h = img.height();
    const QByteArray name("kaint");
    QByteArray out;
    const quint32 header[25] = {quint32(100 + name.size() + 1), 7, 2, 24, quint32(w), quint32(h), 0, 1, 32, 1, 32, 32, quint32(w * 4), 4,
                                0xff0000, 0xff00, 0xff, 8, 256, 0, quint32(w), quint32(h), 0, 0, 0};
    for (quint32 v : header)
        be32(out, v);
    out += name;
    out.append('\0');
    out.reserve(out.size() + qsizetype(w) * h * 4);
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x)
            be32(out, row[x] & 0xffffff);
    }
    return out;
}

QImage decode(const QByteArray& data, QString* error)
{
    Reader r{data};
    const QString name = QStringLiteral("X Window Dump");
    quint32 f[25];
    for (quint32& v : f)
        v = r.be32();
    const quint32 headerSize = f[0], version = f[1], format = f[2], depth = f[3], w = f[4], h = f[5], byteOrder = f[7],
                  bitOrder = f[9], bpp = f[11], bpl = f[12], visual = f[13], ncolors = f[19];
    const quint32 masks[3] = {f[14], f[15], f[16]};
    if (r.bad || version != 7 || headerSize < 100 || badSize(w, h) || format > 2 || ncolors > 65536
        || (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) || bpl < (qint64(w) * bpp + 7) / 8)
        return fail(error, name);
    r.pos = headerSize;
    QHash<quint32, QRgb> colors;
    for (quint32 i = 0; i < ncolors; ++i) {
        const quint32 pixel = r.be32();
        const int red = r.be16() >> 8, green = r.be16() >> 8, blue = r.be16() >> 8;
        r.u8();
        r.u8();
        colors.insert(pixel, qRgb(red, green, blue));
    }
    if (r.bad || !r.has(qsizetype(bpl) * h))
        return fail(error, name);
    const uchar* base = reinterpret_cast<const uchar*>(data.constData()) + r.pos;
    const bool masked = (visual == 4 || visual == 5) && masks[0] && masks[1] && masks[2] && bpp >= 15;
    auto channel = [](quint32 v, quint32 mask) {
        int shift = 0;
        while (!(mask >> shift & 1))
            ++shift;
        const quint32 max = mask >> shift;
        return int(((v & mask) >> shift) * 255 / std::max<quint32>(1, max));
    };
    QImage out(int(w), int(h), QImage::Format_RGB32);
    for (quint32 y = 0; y < h; ++y) {
        const uchar* s = base + qsizetype(bpl) * y;
        QRgb* d = reinterpret_cast<QRgb*>(out.scanLine(int(y)));
        for (quint32 x = 0; x < w; ++x) {
            quint32 v = 0;
            if (bpp == 1) {
                v = s[x >> 3] >> (bitOrder ? 7 - (x & 7) : (x & 7)) & 1;
            } else if (bpp == 4) {
                const uchar b = s[x >> 1];
                v = (x & 1) == (bitOrder ? 0u : 1u) ? b >> 4 : b & 15;
            } else {
                const int n = int(bpp / 8);
                const uchar* p = s + qsizetype(x) * n;
                for (int k = 0; k < n; ++k)
                    v |= quint32(p[k]) << (byteOrder ? 8 * (n - 1 - k) : 8 * k);
            }
            if (masked)
                d[x] = qRgb(channel(v, masks[0]), channel(v, masks[1]), channel(v, masks[2]));
            else if (colors.contains(v))
                d[x] = colors.value(v);
            else if (depth == 1)
                d[x] = v ? qRgb(0, 0, 0) : qRgb(255, 255, 255);
            else {
                const int g = int(v * 255 / std::max<quint32>(1, (1u << std::min<quint32>(depth, 31)) - 1));
                d[x] = qRgb(g, g, g);
            }
        }
    }
    return out;
}

} // namespace Xwd

// --- Alias PIX -----------------------------------------------------------------------------------

namespace AliasPix {

QByteArray encode(const QImage& image)
{
    const QImage img = opaque(image);
    const int w = img.width(), h = img.height();
    QByteArray out;
    for (quint32 v : {quint32(w), quint32(h), 0u, 0u, 24u})
        be16(out, v);
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w;) {
            int run = 1;
            while (x + run < w && run < 255 && row[x + run] == row[x])
                ++run;
            out.append(char(run));
            out.append(char(qBlue(row[x])));
            out.append(char(qGreen(row[x])));
            out.append(char(qRed(row[x])));
            x += run;
        }
    }
    return out;
}

QImage decode(const QByteArray& data, QString* error)
{
    Reader r{data};
    const quint32 w = r.be16(), h = r.be16();
    r.be16();
    r.be16();
    const quint32 depth = r.be16();
    if (r.bad || badSize(w, h) || (depth != 24 && depth != 8))
        return fail(error, QStringLiteral("Alias PIX"));
    QImage out(int(w), int(h), QImage::Format_RGB32);
    out.fill(Qt::black);
    const qint64 total = qint64(w) * h;
    for (qint64 i = 0; i < total;) {
        const int count = r.u8();
        QRgb c;
        if (depth == 24) {
            const int b = r.u8(), g = r.u8(), red = r.u8();
            c = qRgb(red, g, b);
        } else {
            const int v = r.u8();
            c = qRgb(v, v, v);
        }
        if (r.bad || count == 0)
            break;
        for (int k = 0; k < count && i < total; ++k, ++i)
            reinterpret_cast<QRgb*>(out.scanLine(int(i / w)))[i % w] = c;
    }
    return out;
}

} // namespace AliasPix

// --- Pincel y patrón de GIMP ---------------------------------------------------------------------

namespace GimpBrush {

QByteArray encode(const QImage& image, const QString& name)
{
    const QImage img = argb(image);
    const int w = img.width(), h = img.height();
    // En grises si todo es gris y opaco: la máscara (lo negro pinta del todo).
    bool gray = true;
    for (int y = 0; y < h && gray; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w && gray; ++x)
            gray = qAlpha(row[x]) == 255 && qRed(row[x]) == qGreen(row[x]) && qGreen(row[x]) == qBlue(row[x]);
    }
    const QByteArray title = (name.isEmpty() ? QStringLiteral("Kaint") : name).toUtf8() + '\0';
    QByteArray out;
    for (quint32 v : {quint32(28 + title.size()), 2u, quint32(w), quint32(h), gray ? 1u : 4u, 0x47494d50u, 10u})
        be32(out, v);
    out += title;
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (gray) {
                out.append(char(255 - qRed(row[x])));
                continue;
            }
            out.append(char(qRed(row[x])));
            out.append(char(qGreen(row[x])));
            out.append(char(qBlue(row[x])));
            out.append(char(qAlpha(row[x])));
        }
    }
    return out;
}

QImage decode(const QByteArray& data, QString* error)
{
    Reader r{data};
    const QString name = QObject::tr("pincel de GIMP");
    const quint32 headerSize = r.be32(), version = r.be32(), w = r.be32(), h = r.be32(), bytes = r.be32();
    if (r.bad || badSize(w, h) || (version != 1 && version != 2) || (bytes != 1 && bytes != 4) || headerSize < 20
        || (version == 2 && r.be32() != 0x47494d50) || !Reader{data, headerSize}.has(qsizetype(w) * h * bytes))
        return fail(error, name);
    const uchar* s = reinterpret_cast<const uchar*>(data.constData()) + headerSize;
    QImage out(int(w), int(h), QImage::Format_ARGB32);
    for (quint32 y = 0; y < h; ++y) {
        QRgb* d = reinterpret_cast<QRgb*>(out.scanLine(int(y)));
        for (quint32 x = 0; x < w; ++x, s += bytes)
            d[x] = bytes == 1 ? qRgb(255 - s[0], 255 - s[0], 255 - s[0]) : qRgba(s[0], s[1], s[2], s[3]);
    }
    return out;
}

} // namespace GimpBrush

namespace GimpPattern {

QByteArray encode(const QImage& image, const QString& name)
{
    const QImage img = argb(image);
    const int w = img.width(), h = img.height(), bytes = transparent(img) ? 4 : 3;
    const QByteArray title = (name.isEmpty() ? QStringLiteral("Kaint") : name).toUtf8() + '\0';
    QByteArray out;
    for (quint32 v : {quint32(24 + title.size()), 1u, quint32(w), quint32(h), quint32(bytes), 0x47504154u})
        be32(out, v);
    out += title;
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            out.append(char(qRed(row[x])));
            out.append(char(qGreen(row[x])));
            out.append(char(qBlue(row[x])));
            if (bytes == 4)
                out.append(char(qAlpha(row[x])));
        }
    }
    return out;
}

QImage decode(const QByteArray& data, QString* error)
{
    Reader r{data};
    const quint32 headerSize = r.be32(), version = r.be32(), w = r.be32(), h = r.be32(), bytes = r.be32(), magic = r.be32();
    if (r.bad || version != 1 || magic != 0x47504154 || badSize(w, h) || bytes < 1 || bytes > 4 || headerSize < 24
        || !Reader{data, headerSize}.has(qsizetype(w) * h * bytes))
        return fail(error, QObject::tr("patrón de GIMP"));
    const uchar* s = reinterpret_cast<const uchar*>(data.constData()) + headerSize;
    QImage out(int(w), int(h), QImage::Format_ARGB32);
    for (quint32 y = 0; y < h; ++y) {
        QRgb* d = reinterpret_cast<QRgb*>(out.scanLine(int(y)));
        for (quint32 x = 0; x < w; ++x, s += bytes)
            d[x] = bytes <= 2 ? qRgba(s[0], s[0], s[0], bytes == 2 ? s[1] : 255) : qRgba(s[0], s[1], s[2], bytes == 4 ? s[3] : 255);
    }
    return out;
}

} // namespace GimpPattern

// --- KISS CEL ------------------------------------------------------------------------------------

namespace KissCel {

QByteArray encode(const QImage& image)
{
    const QImage img = argb(image);
    const int w = img.width(), h = img.height();
    QByteArray out("KiSS");
    out.append(char(0x20));
    out.append(char(32));
    le16(out, 0);
    le16(out, w);
    le16(out, h);
    le16(out, 0);
    le16(out, 0);
    out.append(16, '\0');
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            out.append(char(qBlue(row[x])));
            out.append(char(qGreen(row[x])));
            out.append(char(qRed(row[x])));
            out.append(char(qAlpha(row[x])));
        }
    }
    return out;
}

QImage decode(const QByteArray& data, QString* error)
{
    Reader r{data};
    quint32 w, h, bpp = 4;
    if (data.startsWith("KiSS")) {
        r.pos = 4;
        const quint32 mark = r.u8();
        bpp = r.u8();
        r.pos = 8;
        w = r.le16();
        h = r.le16();
        r.pos = 32;
        if (mark != 0x20 && mark != 0x21)
            return fail(error, QStringLiteral("KISS CEL"));
    } else {
        w = r.le16();
        h = r.le16();
    }
    const qsizetype rowBytes = bpp == 32 ? qsizetype(w) * 4 : bpp == 8 ? qsizetype(w) : (qsizetype(w) + 1) / 2;
    if (r.bad || badSize(w, h) || (bpp != 4 && bpp != 8 && bpp != 32) || !r.has(rowBytes * h))
        return fail(error, QStringLiteral("KISS CEL"));
    QImage out(int(w), int(h), QImage::Format_ARGB32);
    for (quint32 y = 0; y < h; ++y) {
        const uchar* s = reinterpret_cast<const uchar*>(data.constData()) + r.pos + rowBytes * y;
        QRgb* d = reinterpret_cast<QRgb*>(out.scanLine(int(y)));
        for (quint32 x = 0; x < w; ++x) {
            if (bpp == 32) {
                d[x] = qRgba(s[x * 4 + 2], s[x * 4 + 1], s[x * 4], s[x * 4 + 3]);
                continue;
            }
            // Sin su paleta (.kcf), en grises; el 0 es transparente.
            const int v = bpp == 8 ? s[x] : (x & 1 ? s[x >> 1] & 15 : s[x >> 1] >> 4) * 17;
            d[x] = v ? qRgb(v, v, v) : qRgba(0, 0, 0, 0);
        }
    }
    return out;
}

} // namespace KissCel

// --- MacPaint ------------------------------------------------------------------------------------

namespace MacPaint {

constexpr int W = 576, H = 720, RowBytes = W / 8;

QByteArray encode(const QImage& image)
{
    // En blanco y negro, tramado (Floyd-Steinberg) y recortado a 576 × 720.
    QImage page(W, H, QImage::Format_RGB32);
    page.fill(Qt::white);
    {
        QPainter p(&page);
        p.drawImage(0, 0, image);
    }
    std::vector<float> lum(size_t(W) * H);
    for (int y = 0; y < H; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(page.constScanLine(y));
        for (int x = 0; x < W; ++x)
            lum[size_t(y) * W + x] = float(qGray(row[x]));
    }
    QByteArray out(512, '\0');
    std::vector<uchar> bits(RowBytes);
    for (int y = 0; y < H; ++y) {
        std::fill(bits.begin(), bits.end(), uchar(0));
        for (int x = 0; x < W; ++x) {
            const float old = lum[size_t(y) * W + x], now = old < 128 ? 0.0f : 255.0f, err = old - now;
            if (now == 0)
                bits[x >> 3] |= uchar(0x80 >> (x & 7));
            auto spread = [&](int dx, int dy, float k) {
                if (x + dx >= 0 && x + dx < W && y + dy < H)
                    lum[size_t(y + dy) * W + x + dx] += err * k;
            };
            spread(1, 0, 7 / 16.0f);
            spread(-1, 1, 3 / 16.0f);
            spread(0, 1, 5 / 16.0f);
            spread(1, 1, 1 / 16.0f);
        }
        packBits(out, bits.data(), RowBytes);
    }
    return out;
}

QImage decode(const QByteArray& data, QString* error)
{
    // Con la cabecera de MacBinary (128 bytes) delante o sin ella, como lo decide GIMP.
    bool macBinary = data.size() > 128 && quint8(data[1]) > 0 && quint8(data[1]) < 64;
    for (int i = 101; i <= 125 && macBinary; ++i)
        macBinary = data[i] == 0;
    qsizetype pos = macBinary ? 640 : 512;
    if (data.size() <= pos)
        return fail(error, QStringLiteral("MacPaint"));
    QByteArray bits;
    bits.reserve(RowBytes * H);
    const uchar* s = reinterpret_cast<const uchar*>(data.constData());
    while (pos < data.size() && bits.size() < RowBytes * H) {
        const int n = qint8(s[pos++]);
        if (n >= 0) {
            const int count = std::min<qsizetype>(n + 1, data.size() - pos);
            bits.append(reinterpret_cast<const char*>(s + pos), count);
            pos += count;
        } else if (n != -128 && pos < data.size()) {
            bits.append(1 - n, char(s[pos++]));
        }
    }
    bits.resize(RowBytes * H, '\0');
    QImage out(W, H, QImage::Format_RGB32);
    for (int y = 0; y < H; ++y) {
        QRgb* d = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < W; ++x)
            d[x] = quint8(bits[y * RowBytes + (x >> 3)]) & (0x80 >> (x & 7)) ? qRgb(0, 0, 0) : qRgb(255, 255, 255);
    }
    return out;
}

} // namespace MacPaint

// --- Cursor de X11 -------------------------------------------------------------------------------

namespace XCursor {

constexpr quint32 ImageType = 0xfffd0002;

QByteArray encode(const QList<QImage>& frames, const QList<int>& delays, QString* error)
{
    for (const QImage& f : frames)
        if (f.width() > 0x7fff || f.height() > 0x7fff || f.isNull()) {
            if (error)
                *error = QObject::tr("Este formato admite imágenes de hasta 32767 × 32767 píxeles.");
            return {};
        }
    const quint32 n = quint32(frames.size());
    QByteArray out("Xcur");
    le32(out, 16);
    le32(out, 0x10000);
    le32(out, n);
    quint32 pos = 16 + 12 * n;
    for (const QImage& f : frames) {
        le32(out, ImageType);
        le32(out, quint32(std::max(f.width(), f.height())));
        le32(out, pos);
        pos += 36 + 4 * quint32(f.width()) * quint32(f.height());
    }
    for (int i = 0; i < frames.size(); ++i) {
        const QImage img = frames[i].convertToFormat(QImage::Format_ARGB32_Premultiplied);
        for (quint32 v : {36u, ImageType, quint32(std::max(img.width(), img.height())), 1u, quint32(img.width()), quint32(img.height()), 0u,
                          0u, quint32(std::max(0, delays.value(i, 100)))})
            le32(out, v);
        for (int y = 0; y < img.height(); ++y) {
            const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
            for (int x = 0; x < img.width(); ++x)
                le32(out, row[x]);
        }
    }
    return out;
}

QList<QImage> decode(const QByteArray& data, QList<int>* delays, QString* error)
{
    Reader r{data};
    QList<QImage> frames;
    if (!data.startsWith("Xcur")) {
        fail(error, QObject::tr("cursor de X11"));
        return frames;
    }
    r.pos = 4;
    const quint32 header = r.le32();
    r.le32();
    const quint32 ntoc = r.le32();
    r.pos = header;
    if (r.bad || ntoc > 4096 || !r.has(qsizetype(ntoc) * 12)) {
        fail(error, QObject::tr("cursor de X11"));
        return frames;
    }
    for (quint32 t = 0; t < ntoc; ++t) {
        Reader e{data, qsizetype(header) + 12 * t};
        const quint32 type = e.le32();
        e.le32();
        const quint32 pos = e.le32();
        if (type != ImageType)
            continue;
        Reader c{data, pos};
        c.le32();
        c.le32();
        c.le32();
        c.le32();
        const quint32 w = c.le32(), h = c.le32();
        c.le32();
        c.le32();
        const quint32 delay = c.le32();
        if (c.bad || badSize(w, h) || w > 0x7fff || h > 0x7fff || !c.has(qsizetype(w) * h * 4))
            continue;
        QImage img(int(w), int(h), QImage::Format_ARGB32_Premultiplied);
        for (quint32 y = 0; y < h; ++y) {
            QRgb* d = reinterpret_cast<QRgb*>(img.scanLine(int(y)));
            for (quint32 x = 0; x < w; ++x) {
                const QRgb v = c.le32();
                // (Premultiplicado: un color mayor que su alfa es un archivo mal hecho.)
                const int a = qAlpha(v);
                d[x] = qRgba(std::min(qRed(v), a), std::min(qGreen(v), a), std::min(qBlue(v), a), a);
            }
        }
        frames << img.convertToFormat(QImage::Format_ARGB32);
        if (delays)
            *delays << int(std::min<quint32>(delay, 65535));
    }
    if (frames.isEmpty())
        fail(error, QObject::tr("cursor de X11"));
    return frames;
}

} // namespace XCursor

// --- DCX -----------------------------------------------------------------------------------------

namespace Dcx {

QByteArray encode(const QList<QImage>& pages)
{
    QByteArray out;
    le32(out, 0x3ade68b1);
    QList<QByteArray> encoded;
    for (const QImage& p : pages.mid(0, 1023))
        encoded << Pcx::encode(p);
    quint32 pos = 4 + 4 * 1024;
    for (const QByteArray& e : std::as_const(encoded)) {
        le32(out, pos);
        pos += quint32(e.size());
    }
    out.append((1024 - encoded.size()) * 4, '\0');
    for (const QByteArray& e : std::as_const(encoded))
        out += e;
    return out;
}

QList<QImage> decode(const QByteArray& data, QString* error)
{
    Reader r{data};
    QList<QImage> pages;
    if (r.le32() != 0x3ade68b1) {
        fail(error, QStringLiteral("DCX"));
        return pages;
    }
    QList<quint32> offsets;
    for (int i = 0; i < 1024; ++i) {
        const quint32 o = r.le32();
        if (r.bad || o == 0)
            break;
        offsets << o;
    }
    for (int i = 0; i < offsets.size(); ++i) {
        const quint32 end = i + 1 < offsets.size() && offsets[i + 1] > offsets[i] ? offsets[i + 1] : quint32(data.size());
        const QImage page = Pcx::decode(data.mid(offsets[i], end - offsets[i]));
        if (!page.isNull())
            pages << page;
    }
    if (pages.isEmpty())
        fail(error, QStringLiteral("DCX"));
    return pages;
}

} // namespace Dcx

// --- Cursor animado de Windows -------------------------------------------------------------------

namespace Ani {

namespace {

// La versión más grande de un icono o cursor (el lector de iconos de Qt).
QImage largest(QByteArray icon)
{
    for (int attempt = 0; attempt < 2; ++attempt) {
        QBuffer buffer(&icon);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, "ico");
        QImage best;
        const int count = std::max(1, reader.imageCount());
        for (int i = 0; i < count; ++i) {
            if (i > 0 && !reader.jumpToImage(i))
                break;
            const QImage img = reader.read();
            if (!img.isNull() && qint64(img.width()) * img.height() > qint64(best.width()) * best.height())
                best = img;
        }
        if (!best.isNull())
            return best.convertToFormat(QImage::Format_ARGB32);
        // Un cursor (tipo 2): como icono.
        if (icon.size() < 4 || icon[2] != 2)
            break;
        icon[2] = 1;
    }
    return {};
}

} // namespace

QByteArray encode(const QList<QImage>& frames, const QList<int>& delays, QString* error)
{
    QByteArray list("fram");
    for (const QImage& f : frames) {
        QImage img = f.convertToFormat(QImage::Format_ARGB32);
        if (img.width() > 256 || img.height() > 256)
            img = img.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QByteArray cur = Ico::encodeImages({img}, error);
        if (cur.size() < 22)
            return {};
        // Cursor: tipo 2 y el punto activo (arriba a la izquierda) en lugar de los planos y los bits.
        cur[2] = 2;
        for (int k = 10; k < 14; ++k)
            cur[k] = 0;
        list += "icon";
        le32(list, quint32(cur.size()));
        list += cur;
        if (cur.size() & 1)
            list.append('\0');
    }
    auto jiffies = [&delays](int i) { return quint32(std::max(1, int(std::lround(delays.value(i, 100) * 60.0 / 1000.0)))); };
    QByteArray body("ACON");
    body += "anih";
    le32(body, 36);
    for (quint32 v : {36u, quint32(frames.size()), quint32(frames.size()), 0u, 0u, 0u, 0u, jiffies(0), 1u})
        le32(body, v);
    body += "rate";
    le32(body, quint32(frames.size()) * 4);
    for (int i = 0; i < frames.size(); ++i)
        le32(body, jiffies(i));
    body += "LIST";
    le32(body, quint32(list.size()));
    body += list;
    QByteArray out("RIFF");
    le32(out, quint32(body.size()));
    return out + body;
}

QList<QImage> decode(const QByteArray& data, QList<int>* delays, QString* error)
{
    QList<QImage> icons, frames;
    QList<quint32> rate, seq;
    quint32 dispRate = 6;
    if (!data.startsWith("RIFF") || data.mid(8, 4) != "ACON") {
        fail(error, QObject::tr("cursor animado de Windows"));
        return frames;
    }
    // Los bloques (dentro de LIST, los de 'fram').
    std::function<void(qsizetype, qsizetype)> walk = [&](qsizetype pos, qsizetype end) {
        while (pos + 8 <= end) {
            Reader r{data, pos};
            const QByteArray id = data.mid(pos, 4);
            r.pos += 4;
            const quint32 size = r.le32();
            const qsizetype body = pos + 8, next = body + size + (size & 1);
            if (size > quint32(end - body))
                break;
            if (id == "anih" && size >= 36) {
                Reader a{data, body + 28};
                dispRate = std::max<quint32>(1, a.le32());
            } else if (id == "rate" || id == "seq ") {
                Reader a{data, body};
                for (quint32 i = 0; i < size / 4 && i < 65536; ++i)
                    (id == "rate" ? rate : seq) << a.le32();
            } else if (id == "LIST" && size >= 4) {
                walk(body + 4, body + size);
            } else if (id == "icon") {
                icons << largest(data.mid(body, size));
            }
            pos = next;
        }
    };
    walk(12, data.size());
    icons.removeAll(QImage());
    if (icons.isEmpty()) {
        fail(error, QObject::tr("cursor animado de Windows"));
        return frames;
    }
    const int steps = seq.isEmpty() ? int(icons.size()) : int(seq.size());
    for (int i = 0; i < steps; ++i) {
        const int index = seq.isEmpty() ? i : int(seq[i]);
        if (index < 0 || index >= icons.size())
            continue;
        frames << icons[index];
        if (delays)
            *delays << int(std::lround(rate.value(i, dispRate) * 1000.0 / 60.0));
    }
    return frames;
}

} // namespace Ani

// --- Solo para guardar ---------------------------------------------------------------------------

// --- Código C, cabecera C, tabla HTML y PostScript ----------------------------------------------

namespace {

// Sin los comentarios de C (las cadenas, intactas).
QByteArray stripCComments(const QByteArray& s)
{
    QByteArray out;
    out.reserve(s.size());
    const qsizetype n = s.size();
    for (qsizetype i = 0; i < n;) {
        const char c = s[i];
        if (c == '"') {
            const qsizetype start = i++;
            while (i < n && s[i] != '"' && s[i] != '\n')
                i += s[i] == '\\' ? 2 : 1;
            i = std::min(i + 1, n);
            out.append(s.constData() + start, i - start);
        } else if (c == '/' && i + 1 < n && s[i + 1] == '*') {
            const qsizetype end = s.indexOf("*/", i + 2);
            i = end < 0 ? n : end + 2;
            out.append(' ');
        } else if (c == '/' && i + 1 < n && s[i + 1] == '/') {
            const qsizetype end = s.indexOf('\n', i);
            i = end < 0 ? n : end;
        } else {
            out.append(c);
            ++i;
        }
    }
    return out;
}

int hexDigit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

// Las cadenas de C, sin escapes; las seguidas ("ab" "cd", aunque las separe una línea), juntas.
QList<QByteArray> cStrings(const QByteArray& s)
{
    QList<QByteArray> groups;
    bool joining = false;
    const qsizetype n = s.size();
    for (qsizetype i = 0; i < n;) {
        const char c = s[i];
        if (c != '"') {
            if (c != '\\' && !std::isspace(uchar(c)))
                joining = false;
            ++i;
            continue;
        }
        if (!joining)
            groups.append(QByteArray());
        QByteArray& g = groups.last();
        for (++i; i < n && s[i] != '"';) {
            const char ch = s[i++];
            if (ch != '\\' || i >= n) {
                g.append(ch);
                continue;
            }
            const char e = s[i++];
            if (e >= '0' && e <= '7') {
                int v = e - '0';
                for (int k = 0; k < 2 && i < n && s[i] >= '0' && s[i] <= '7'; ++k)
                    v = v * 8 + (s[i++] - '0');
                g.append(char(v));
            } else if (e == 'x') {
                int v = 0;
                for (int k = 0; k < 2 && i < n && hexDigit(s[i]) >= 0; ++k)
                    v = v * 16 + hexDigit(s[i++]);
                g.append(char(v));
            } else if (e != '\n' && e != '\r') { // (Con «\» al final, la línea sigue.)
                static const char from[] = "nrtbfav", to[] = "\n\r\t\b\f\a\v";
                const char* f = e ? std::strchr(from, e) : nullptr;
                g.append(f ? to[f - from] : e);
            }
        }
        ++i;
        joining = true;
    }
    return groups;
}

// Los números (sin signo) de s entre from y to, como mucho max.
QList<int> integers(const QByteArray& s, qsizetype from, qsizetype to, qsizetype max)
{
    QList<int> out;
    to = std::min(to, s.size());
    for (qsizetype i = std::max<qsizetype>(from, 0); i < to && out.size() < max;) {
        if (s[i] < '0' || s[i] > '9') {
            ++i;
            continue;
        }
        int v = 0;
        for (; i < to && s[i] >= '0' && s[i] <= '9'; ++i)
            v = std::min(v * 10 + (s[i] - '0'), 1 << 24);
        out << v;
    }
    return out;
}

// Un color de HTML o de CSS: #rgb, #rrggbb, #rrggbbaa, rrggbb, un nombre, rgb() o rgba(). Si no,
// transparente.
QRgb htmlColor(QString v)
{
    v = v.trimmed();
    static const QRegularExpression rgb(QStringLiteral("^rgba?\\(\\s*([\\d.]+)\\s*,\\s*([\\d.]+)\\s*,\\s*([\\d.]+)\\s*"
                                                       "(?:,\\s*([\\d.]+)\\s*(%?))?\\s*\\)$"),
                                        QRegularExpression::CaseInsensitiveOption);
    if (const QRegularExpressionMatch m = rgb.match(v); m.hasMatch()) {
        double a = m.captured(4).isEmpty() ? 1.0 : m.captured(4).toDouble();
        if (!m.captured(5).isEmpty())
            a /= 100;
        auto c = [](const QString& n) { return std::clamp(int(std::lround(n.toDouble())), 0, 255); };
        return qRgba(c(m.captured(1)), c(m.captured(2)), c(m.captured(3)), std::clamp(int(std::lround(a * 255)), 0, 255));
    }
    // (#rrggbbaa, como en CSS: QColor lo leería como #aarrggbb.)
    static const QRegularExpression rgba8(QStringLiteral("^#([0-9a-fA-F]{8})$"));
    if (const QRegularExpressionMatch m = rgba8.match(v); m.hasMatch()) {
        const uint n = m.captured(1).toUInt(nullptr, 16);
        return qRgba(int(n >> 24), int(n >> 16 & 255), int(n >> 8 & 255), int(n & 255));
    }
    static const QRegularExpression bare(QStringLiteral("^[0-9a-fA-F]{6}$"));
    if (bare.match(v).hasMatch())
        v.prepend(QLatin1Char('#'));
    const QColor color = QColor::fromString(v);
    return color.isValid() ? color.rgba() : 0;
}

} // namespace

namespace CSource {

QByteArray encode(const QImage& image, const QString& name)
{
    const QImage img = argb(image);
    const int w = img.width(), h = img.height(), bpp = transparent(img) ? 4 : 3;
    const QString id = identifier(name, QStringLiteral("image"));
    QByteArray out = QStringLiteral("/* Kaint %1 C-Source image dump (%2.c) */\n\n"
                                    "static const struct {\n"
                                    "  unsigned int  width;\n"
                                    "  unsigned int  height;\n"
                                    "  unsigned int  bytes_per_pixel; /* 3:RGB, 4:RGBA */\n"
                                    "  unsigned char pixel_data[%3 * %4 * %5 + 1];\n"
                                    "} %6 = {\n"
                                    "  %3, %4, %5,\n"
                                    "  \"")
                         .arg(bpp == 4 ? QStringLiteral("RGBA") : QStringLiteral("RGB"), name)
                         .arg(w)
                         .arg(h)
                         .arg(bpp)
                         .arg(id)
                         .toUtf8();
    int column = 0;
    auto put = [&](uchar c) {
        if (column >= 72) {
            out += "\"\n  \"";
            column = 0;
        }
        // (Con tres cifras octales: la siguiente letra no se confunde con el número.)
        if (c >= 32 && c < 127 && c != '"' && c != '\\' && c != '?') {
            out.append(char(c));
            ++column;
        } else {
            out += QByteArray("\\") + QByteArray::number(c, 8).rightJustified(3, '0');
            column += 4;
        }
    };
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            put(uchar(qRed(row[x])));
            put(uchar(qGreen(row[x])));
            put(uchar(qBlue(row[x])));
            if (bpp == 4)
                put(uchar(qAlpha(row[x])));
        }
    }
    out += "\",\n};\n\n";
    return out;
}

// El struct (o las macros _WIDTH, _HEIGHT y _BYTES_PER_PIXEL) y la última cadena: los píxeles.
QImage decode(const QByteArray& data, QString* error)
{
    const QString format = QStringLiteral("C");
    const QByteArray code = stripCComments(data);
    const QString text = QString::fromLatin1(code);
    static const QRegularExpression init(
        QStringLiteral("\\}\\s*\\w+\\s*=\\s*\\{\\s*(\\d+)\\s*,\\s*(\\d+)\\s*,\\s*(\\d+)\\s*,"));
    static const QRegularExpression macro(QStringLiteral("#\\s*define\\s+\\w*_(WIDTH|HEIGHT|BYTES_PER_PIXEL)\\s*\\(?\\s*(\\d+)"));
    qint64 w = 0, h = 0, bpp = 0;
    if (const QRegularExpressionMatch m = init.match(text); m.hasMatch()) {
        w = m.captured(1).toLongLong();
        h = m.captured(2).toLongLong();
        bpp = m.captured(3).toLongLong();
    } else {
        for (auto it = macro.globalMatch(text); it.hasNext();) {
            const QRegularExpressionMatch m = it.next();
            const QString key = m.captured(1);
            (key == QLatin1String("WIDTH") ? w : key == QLatin1String("HEIGHT") ? h : bpp) = m.captured(2).toLongLong();
        }
    }
    if (badSize(w, h) || bpp < 2 || bpp > 4)
        return fail(error, format);
    const QList<QByteArray> strings = cStrings(code);
    if (strings.isEmpty())
        return fail(error, format);
    QByteArray pixels = strings.last();
    const qint64 size = w * h * bpp;
    // RLE (de GIMP): un byte n; con 128, el píxel siguiente n - 128 veces; si no, n píxeles tal cual.
    if (text.contains(QLatin1String("rle_pixel_data"))) {
        QByteArray raw;
        raw.reserve(size);
        for (qsizetype i = 0; i < pixels.size() && raw.size() < size;) {
            const int n = uchar(pixels[i++]);
            if (n & 128) {
                const QByteArray pixel = pixels.mid(i, bpp);
                if (pixel.size() < bpp)
                    break;
                for (int k = 0; k < (n & 127); ++k)
                    raw += pixel;
                i += bpp;
            } else {
                raw += pixels.mid(i, n * bpp);
                i += n * bpp;
            }
        }
        pixels = raw;
    }
    if (pixels.size() < size)
        return fail(error, format);
    QImage img(int(w), int(h), bpp == 4 ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    const uchar* p = reinterpret_cast<const uchar*>(pixels.constData());
    for (int y = 0; y < h; ++y) {
        QRgb* row = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < w; ++x, p += bpp) {
            if (bpp == 2) { // RGB565, el byte bajo primero.
                const int v = p[0] | p[1] << 8;
                row[x] = qRgb((v >> 11) * 255 / 31, (v >> 5 & 63) * 255 / 63, (v & 31) * 255 / 31);
            } else {
                row[x] = qRgba(p[0], p[1], p[2], bpp == 4 ? p[3] : 255);
            }
        }
    }
    return img;
}

} // namespace CSource

namespace CHeader {

QByteArray encode(const QImage& image, const QString& name)
{
    const QImage img = opaque(image);
    const int w = img.width(), h = img.height();
    QByteArray out = QStringLiteral("/*  Kaint header image file format (RGB): %1.h  */\n\n"
                                    "static unsigned int width = %2;\n"
                                    "static unsigned int height = %3;\n\n"
                                    "/*  Call this macro repeatedly.  After each use, the pixel data can be extracted  */\n\n"
                                    "#define HEADER_PIXEL(data,pixel) {\\\n"
                                    "pixel[0] = (((data[0] - 33) << 2) | ((data[1] - 33) >> 4)); \\\n"
                                    "pixel[1] = ((((data[1] - 33) & 0xF) << 4) | ((data[2] - 33) >> 2)); \\\n"
                                    "pixel[2] = ((((data[2] - 33) & 0x3) << 6) | ((data[3] - 33))); \\\n"
                                    "data += 4; \\\n"
                                    "}\n"
                                    "static char *header_data =\n\t\"")
                         .arg(name)
                         .arg(w)
                         .arg(h)
                         .toUtf8();
    int count = 0;
    auto put = [&out](int c) {
        c += 33;
        if (c == '"' || c == '\\')
            out.append('\\');
        out.append(char(c));
    };
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (count && count % 16 == 0)
                out += "\"\n\t\"";
            const int r = qRed(row[x]), g = qGreen(row[x]), b = qBlue(row[x]);
            put(r >> 2);
            put(((r & 3) << 4) | (g >> 4));
            put(((g & 15) << 2) | (b >> 6));
            put(b & 63);
            ++count;
        }
    }
    out += "\";\n";
    return out;
}

// width y height; en RGB, la cadena de header_data (cuatro letras por píxel, de 6 bits desde el «!»);
// indexada, la paleta de header_data_cmap ({r, g, b}...) y un índice por píxel.
QImage decode(const QByteArray& data, QString* error)
{
    const QString format = QStringLiteral("C");
    const QByteArray code = stripCComments(data);
    const QString text = QString::fromLatin1(code);
    static const QRegularExpression widthRe(QStringLiteral("\\bwidth\\s*=\\s*(\\d+)"));
    static const QRegularExpression heightRe(QStringLiteral("\\bheight\\s*=\\s*(\\d+)"));
    const qint64 w = widthRe.match(text).captured(1).toLongLong(), h = heightRe.match(text).captured(1).toLongLong();
    if (badSize(w, h))
        return fail(error, format);
    QImage img(int(w), int(h), QImage::Format_RGB32);
    const qsizetype cmapAt = code.indexOf("header_data_cmap");
    if (cmapAt >= 0) {
        static const QRegularExpression dataRe(QStringLiteral("header_data\\s*\\[\\s*\\]\\s*="));
        const qsizetype cmapStart = code.indexOf('=', cmapAt), cmapEnd = cmapStart < 0 ? -1 : code.indexOf(';', cmapStart);
        const qsizetype dataAt = cmapEnd < 0 ? -1 : text.indexOf(dataRe, cmapEnd);
        if (dataAt < 0)
            return fail(error, format);
        const QList<int> cmap = integers(code, cmapStart, cmapEnd, 256 * 3);
        const qsizetype dataStart = code.indexOf('=', dataAt);
        const qsizetype dataEnd = code.indexOf(';', dataStart);
        const QList<int> index = integers(code, dataStart, dataEnd < 0 ? code.size() : dataEnd, w * h);
        if (index.size() < w * h)
            return fail(error, format);
        qsizetype k = 0;
        for (int y = 0; y < h; ++y) {
            QRgb* row = reinterpret_cast<QRgb*>(img.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const qsizetype i = qsizetype(index[k++]) * 3;
                row[x] = i + 2 < cmap.size() ? qRgb(std::min(cmap[i], 255), std::min(cmap[i + 1], 255), std::min(cmap[i + 2], 255))
                                             : qRgb(0, 0, 0);
            }
        }
        return img;
    }
    QByteArray chars;
    for (const QByteArray& s : cStrings(code))
        if (s.size() > chars.size())
            chars = s;
    if (chars.size() < w * h * 4)
        return fail(error, format);
    const uchar* p = reinterpret_cast<const uchar*>(chars.constData());
    for (int y = 0; y < h; ++y) {
        QRgb* row = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < w; ++x, p += 4) {
            const int a = (p[0] - 33) & 63, b = (p[1] - 33) & 63, c = (p[2] - 33) & 63, d = (p[3] - 33) & 63;
            row[x] = qRgb(a << 2 | b >> 4, (b & 15) << 4 | c >> 2, (c & 3) << 6 | d);
        }
    }
    return img;
}

} // namespace CHeader

namespace HtmlTable {

QByteArray encode(const QImage& image)
{
    const QImage img = argb(image);
    const int w = img.width(), h = img.height();
    QByteArray out("<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n<title>Kaint</title>\n</head>\n<body>\n"
                   "<table style=\"border-collapse:collapse;table-layout:fixed\" cellpadding=\"0\" cellspacing=\"0\">\n<colgroup>");
    for (int x = 0; x < w; ++x)
        out += "<col style=\"width:1px\">";
    out += "</colgroup>\n";
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        out += "<tr style=\"height:1px\">";
        for (int x = 0; x < w;) {
            int run = 1;
            while (x + run < w && row[x + run] == row[x])
                ++run;
            out += "<td";
            if (run > 1)
                out += " colspan=\"" + QByteArray::number(run) + '"';
            const QRgb c = row[x];
            if (qAlpha(c) == 255)
                out += " style=\"background:#" + QByteArray::number(c & 0xffffff, 16).rightJustified(6, '0') + '"';
            else if (qAlpha(c) > 0)
                out += QStringLiteral(" style=\"background:rgba(%1,%2,%3,%4)\"")
                           .arg(qRed(c))
                           .arg(qGreen(c))
                           .arg(qBlue(c))
                           .arg(qAlpha(c) / 255.0, 0, 'f', 3)
                           .toUtf8();
            out += "></td>";
            x += run;
        }
        out += "</tr>\n";
    }
    out += "</table>\n</body>\n</html>\n";
    return out;
}

// La primera tabla: cada fila (<tr>), una fila de píxeles; cada celda (<td> o <th>), colspan × rowspan
// píxeles del color de su fondo (bgcolor o background en el estilo); sin color, transparentes.
QImage decode(const QByteArray& data, QString* error)
{
    const QString format = QStringLiteral("HTML");
    const QString text = QString::fromLatin1(data);
    constexpr auto ci = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression tag(QStringLiteral("<\\s*(/?)\\s*(table|tr|td|th)\\b([^>]*)>"), ci);
    static const QRegularExpression colspanRe(QStringLiteral("\\bcolspan\\s*=\\s*[\"']?\\s*(\\d+)"), ci);
    static const QRegularExpression rowspanRe(QStringLiteral("\\browspan\\s*=\\s*[\"']?\\s*(\\d+)"), ci);
    static const QRegularExpression bgcolorRe(QStringLiteral("\\bbgcolor\\s*=\\s*[\"']?\\s*([^\"'\\s>]+)"), ci);
    static const QRegularExpression styleRe(QStringLiteral("background(?:-color)?\\s*:\\s*([^;\"']+)"), ci);
    struct Cell {
        int x, y, w, h;
        QRgb color;
    };
    QList<Cell> cells;
    std::vector<int> busy; // Hasta qué fila ocupa cada columna una celda de arriba (rowspan).
    int depth = 0, row = -1, x = 0, width = 0, height = 0;
    for (auto it = tag.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        const bool closing = !m.capturedView(1).isEmpty();
        const QString name = m.captured(2).toLower();
        if (name == QLatin1String("table")) {
            if (!closing)
                ++depth;
            else if (--depth <= 0)
                break;
            continue;
        }
        if (depth != 1 || closing)
            continue;
        if (name == QLatin1String("tr")) {
            ++row;
            x = 0;
            continue;
        }
        if (row < 0)
            row = 0;
        const QString attrs = m.captured(3);
        const int cw = std::clamp(colspanRe.match(attrs).captured(1).toInt(), 1, 65535);
        const int ch = std::clamp(rowspanRe.match(attrs).captured(1).toInt(), 1, 65535);
        QRgb color = 0;
        if (const QRegularExpressionMatch style = styleRe.match(attrs); style.hasMatch())
            color = htmlColor(style.captured(1));
        else if (const QRegularExpressionMatch bg = bgcolorRe.match(attrs); bg.hasMatch())
            color = htmlColor(bg.captured(1));
        while (x < int(busy.size()) && busy[x] > row)
            ++x;
        if (qint64(x) + cw > 65535 || qint64(row) + ch > 65535)
            return fail(error, format);
        if (int(busy.size()) < x + cw)
            busy.resize(x + cw, 0);
        std::fill(busy.begin() + x, busy.begin() + x + cw, row + ch);
        cells.append({x, row, cw, ch, color});
        x += cw;
        width = std::max(width, x);
        height = std::max(height, row + ch);
    }
    height = std::max(height, row + 1);
    if (cells.isEmpty() || badSize(width, height))
        return fail(error, format);
    QImage img(width, height, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    for (const Cell& c : std::as_const(cells))
        if (qAlpha(c.color))
            for (int y = c.y; y < c.y + c.h; ++y)
                std::fill_n(reinterpret_cast<QRgb*>(img.scanLine(y)) + c.x, c.w, c.color);
    return img;
}

} // namespace HtmlTable

namespace PostScript {

QByteArray encode(const QImage& image, bool eps)
{
    const QImage img = opaque(image);
    const int w = img.width(), h = img.height();
    // A su resolución (los puntos de PostScript son 1/72 de pulgada).
    const double dpi = image.dotsPerMeterX() > 0 ? image.dotsPerMeterX() * 0.0254 : 72.0;
    const double pw = w * 72.0 / dpi, ph = h * 72.0 / dpi;
    QByteArray out = (eps ? QByteArray("%!PS-Adobe-3.0 EPSF-3.0\n") : QByteArray("%!PS-Adobe-3.0\n"));
    out += QStringLiteral("%%Creator: Kaint\n%%BoundingBox: 0 0 %1 %2\n%%HiResBoundingBox: 0 0 %3 %4\n%%LanguageLevel: 2\n"
                          "%%Pages: 1\n%%EndComments\n%%Page: 1 1\ngsave\n%3 %4 scale\n%5 %6 8 [%5 0 0 -%6 0 %6]\n"
                          "currentfile /ASCIIHexDecode filter false 3 colorimage\n")
               .arg(int(std::ceil(pw)))
               .arg(int(std::ceil(ph)))
               .arg(pw, 0, 'f', 3)
               .arg(ph, 0, 'f', 3)
               .arg(w)
               .arg(h)
               .toLatin1();
    static const char hex[] = "0123456789abcdef";
    int column = 0;
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x)
            for (int c : {qRed(row[x]), qGreen(row[x]), qBlue(row[x])}) {
                out.append(hex[c >> 4]);
                out.append(hex[c & 15]);
                if (++column == 36) {
                    out.append('\n');
                    column = 0;
                }
            }
    }
    out += ">\ngrestore\nshowpage\n%%Trailer\n%%EOF\n";
    return out;
}

namespace {

// Un EPS de DOS: la cabecera binaria dice dónde está el PostScript (lo demás es su vista previa).
QByteArray psPart(const QByteArray& data)
{
    if (data.size() >= 30 && data.startsWith("\xC5\xD0\xD3\xC6")) {
        Reader r{data, 4};
        const qint64 offset = r.le32(), length = r.le32();
        if (offset + length <= data.size())
            return data.mid(offset, length);
    }
    return data;
}

// ASCII85 desde i hasta «~>» (i queda detrás).
QByteArray ascii85(const QByteArray& s, qsizetype& i)
{
    QByteArray out;
    quint32 tuple = 0;
    int count = 0;
    const qsizetype n = s.size();
    while (i < n && std::isspace(uchar(s[i])))
        ++i;
    if (i + 1 < n && s[i] == '<' && s[i + 1] == '~')
        i += 2;
    while (i < n) {
        const char c = s[i++];
        if (c == '~') {
            if (i < n && s[i] == '>')
                ++i;
            break;
        }
        if (std::isspace(uchar(c)))
            continue;
        if (c == 'z' && count == 0) {
            out.append(4, '\0');
            continue;
        }
        if (c < '!' || c > 'u') {
            --i;
            break;
        }
        tuple = tuple * 85 + quint32(c - '!');
        if (++count == 5) {
            be32(out, tuple);
            tuple = 0;
            count = 0;
        }
    }
    if (count > 1) {
        for (int k = count; k < 5; ++k)
            tuple = tuple * 85 + 84;
        QByteArray last;
        be32(last, tuple);
        out += last.left(count - 1);
    }
    return out;
}

// RunLengthDecode: n < 128, n + 1 bytes tal cual; n > 128, el siguiente 257 - n veces; 128, el final.
QByteArray runLength(const QByteArray& s)
{
    QByteArray out;
    for (qsizetype i = 0; i < s.size();) {
        const int n = uchar(s[i++]);
        if (n == 128)
            break;
        if (n < 128) {
            out += s.mid(i, n + 1);
            i += n + 1;
        } else if (i < s.size()) {
            out.append(257 - n, s[i++]);
        }
    }
    return out;
}

QByteArray hexData(const QByteArray& s, qsizetype i, qint64 needed)
{
    QByteArray out;
    out.reserve(needed);
    for (int high = -1; i < s.size() && out.size() < needed; ++i) {
        const int v = hexDigit(s[i]);
        if (v >= 0) {
            if (high < 0) {
                high = v;
            } else {
                out.append(char(high << 4 | v));
                high = -1;
            }
        } else if (!std::isspace(uchar(s[i]))) {
            break;
        }
    }
    return out;
}

// La imagen que lleva dentro: la primera image (grises de 8 o de 1 bit) o colorimage (RGB o CMYK de
// 8 bits, de una fuente o de una por canal), en hexadecimal o en ASCII85 con o sin RunLength. Es lo
// que escriben Kaint y GIMP; lo demás (el dibujo, el texto) no se ve.
QImage ownImage(const QByteArray& ps)
{
    static const QRegularExpression opRe(QStringLiteral("(^|[\\s}])(colorimage|image)(?=\\s|$)"));
    QByteArray head;
    QString op;
    qsizetype dataAt = -1;
    for (qsizetype i = 0; i < ps.size() && dataAt < 0;) {
        qsizetype end = i;
        while (end < ps.size() && ps[end] != '\n' && ps[end] != '\r')
            ++end;
        QByteArray line = ps.mid(i, end - i);
        const qsizetype start = i;
        i = end + 1;
        if (const qsizetype comment = line.indexOf('%'); comment >= 0)
            line.truncate(comment);
        const QRegularExpressionMatch m = opRe.match(QString::fromLatin1(line));
        if (!m.hasMatch()) {
            head += line + ' ';
            continue;
        }
        head += line.left(m.capturedStart(2));
        op = m.captured(2);
        dataAt = start + m.capturedEnd(2);
    }
    if (dataAt < 0)
        return {};
    const QString code = QString::fromLatin1(head);
    static const QRegularExpression geometry(QStringLiteral("(\\d+)\\s+(\\d+)\\s+(\\d+)\\s*\\[([^\\]]*)\\]"));
    QRegularExpressionMatch g;
    for (auto it = geometry.globalMatch(code); it.hasNext();)
        g = it.next();
    if (!g.hasMatch())
        return {};
    const qint64 w = g.captured(1).toLongLong(), h = g.captured(2).toLongLong(), bpc = g.captured(3).toLongLong();
    const QStringList matrix = g.captured(4).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const QString after = code.mid(g.capturedEnd()).trimmed();
    int components = 1;
    bool planes = false;
    if (op == QLatin1String("colorimage")) {
        static const QRegularExpression comps(QStringLiteral("\\b(true|false)\\s+(\\d)$"));
        const QRegularExpressionMatch c = comps.match(after);
        components = c.hasMatch() ? c.captured(2).toInt() : 3;
        planes = c.hasMatch() && c.captured(1) == QLatin1String("true");
    }
    if (badSize(w, h) || (components != 1 && components != 3 && components != 4) || !(bpc == 8 || (bpc == 1 && components == 1)))
        return {};
    const qint64 rowBytes = planes ? w : (w * components * bpc + 7) / 8;
    const qint64 lineBytes = rowBytes * (planes ? components : 1);
    const qint64 needed = lineBytes * h;
    QByteArray pixels;
    if (after.contains(QLatin1String("ASCII85Decode"))) {
        // (GIMP escribe cada fila de cada canal en un bloque, que acaba en «~>».)
        const bool rle = after.contains(QLatin1String("RunLengthDecode"));
        for (qsizetype i = dataAt; pixels.size() < needed && i < ps.size();) {
            const qsizetype before = i;
            const QByteArray block = ascii85(ps, i);
            if (i == before || block.isEmpty())
                break;
            pixels += rle ? runLength(block) : block;
        }
    } else {
        pixels = hexData(ps, dataAt, needed);
    }
    if (pixels.size() < needed)
        return {};
    QImage img(int(w), int(h), QImage::Format_RGB32);
    for (int y = 0; y < h; ++y) {
        const uchar* src = reinterpret_cast<const uchar*>(pixels.constData()) + y * lineBytes;
        QRgb* row = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            if (bpc == 1) {
                const int v = src[x >> 3] >> (7 - (x & 7)) & 1 ? 255 : 0;
                row[x] = qRgb(v, v, v);
                continue;
            }
            int c[4];
            for (int k = 0; k < components; ++k)
                c[k] = planes ? src[k * rowBytes + x] : src[x * components + k];
            if (components == 1)
                row[x] = qRgb(c[0], c[0], c[0]);
            else if (components == 3)
                row[x] = qRgb(c[0], c[1], c[2]);
            else
                row[x] = qRgb(255 - std::min(255, c[0] + c[3]), 255 - std::min(255, c[1] + c[3]), 255 - std::min(255, c[2] + c[3]));
        }
    }
    // La matriz lleva de la página a la imagen y el «scale» de antes, a la página: con d y la escala
    // vertical del mismo signo, las filas van de abajo arriba (GIMP pone la escala negativa; Kaint, d);
    // con a y la horizontal de distinto signo, de derecha a izquierda.
    static const QRegularExpression scaleRe(QStringLiteral("([-\\d.]+)\\s+([-\\d.]+)\\s+scale\\b"));
    QRegularExpressionMatch scale;
    for (auto it = scaleRe.globalMatch(code.left(g.capturedStart())); it.hasNext();)
        scale = it.next();
    const double sx = scale.hasMatch() ? scale.captured(1).toDouble() : 1, sy = scale.hasMatch() ? scale.captured(2).toDouble() : 1;
    if (matrix.size() == 6) {
        if (matrix[3].toDouble() * sy > 0)
            for (int y = 0; y < h / 2; ++y)
                std::swap_ranges(reinterpret_cast<QRgb*>(img.scanLine(y)), reinterpret_cast<QRgb*>(img.scanLine(y)) + w,
                                 reinterpret_cast<QRgb*>(img.scanLine(int(h) - 1 - y)));
        if (matrix[0].toDouble() * sx < 0)
            for (int y = 0; y < h; ++y)
                std::reverse(reinterpret_cast<QRgb*>(img.scanLine(y)), reinterpret_cast<QRgb*>(img.scanLine(y)) + w);
    }
    // Los ppp: los píxeles entre el ancho de la caja en puntos (1/72 de pulgada).
    static const QRegularExpression box(QStringLiteral("%%(?:HiRes)?BoundingBox:\\s*([-\\d.]+)\\s+([-\\d.]+)\\s+([-\\d.]+)\\s+([-\\d.]+)"));
    QRegularExpressionMatch b;
    for (auto it = box.globalMatch(QString::fromLatin1(ps.left(8192))); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        if (!b.hasMatch() || m.captured(0).contains(QLatin1String("HiRes")))
            b = m;
    }
    if (const double points = b.captured(3).toDouble() - b.captured(1).toDouble(); points > 0) {
        const double dpi = std::round(w * 72.0 / points * 100) / 100;
        if (dpi >= 1 && dpi <= 100000) {
            img.setDotsPerMeterX(int(std::lround(dpi / 0.0254)));
            img.setDotsPerMeterY(int(std::lround(dpi / 0.0254)));
        }
    }
    return img;
}

QString ghostscript()
{
    for (const char* name : {"gs", "gswin64c", "gswin32c"})
        if (const QString path = QStandardPaths::findExecutable(QString::fromLatin1(name)); !path.isEmpty())
            return path;
#ifdef Q_OS_WIN
    // (El instalador no lo pone en el PATH: C:\Program Files\gs\gs10.05.1\bin.)
    for (const QString& root : {qEnvironmentVariable("ProgramFiles"), qEnvironmentVariable("ProgramFiles(x86)")}) {
        const QDir dir(root + QStringLiteral("/gs"));
        for (const QString& version : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed))
            for (const char* exe : {"gswin64c.exe", "gswin32c.exe"})
                if (const QString path = dir.filePath(version + QStringLiteral("/bin/") + QLatin1String(exe)); QFileInfo::exists(path))
                    return path;
    }
#endif
    return {};
}

// Con Ghostscript, a 150 ppp, como mucho 64 páginas; las de PostScript, sobre blanco (como el PDF);
// el EPS, recortado a su caja y con transparencia.
QList<QImage> render(const QByteArray& ps, bool eps, const QString& gs)
{
    QList<QImage> pages;
#if QT_CONFIG(process)
    QTemporaryDir dir;
    QFile in(dir.filePath(QStringLiteral("in.ps")));
    if (!dir.isValid() || !in.open(QIODevice::WriteOnly) || in.write(ps) != ps.size())
        return {};
    in.close();
    QStringList args{QStringLiteral("-q"),          QStringLiteral("-dSAFER"),           QStringLiteral("-dBATCH"),
                     QStringLiteral("-dNOPAUSE"),   QStringLiteral("-sDEVICE=pngalpha"), QStringLiteral("-r150"),
                     QStringLiteral("-dLastPage=64"), QStringLiteral("-dTextAlphaBits=4"), QStringLiteral("-dGraphicsAlphaBits=4")};
    if (eps)
        args << QStringLiteral("-dEPSCrop");
    args << QStringLiteral("-sOutputFile=") + dir.filePath(QStringLiteral("p%03d.png")) << in.fileName();
    QProcess process;
    process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    process.start(gs, args);
    if (!process.waitForFinished(120000)) {
        process.kill();
        process.waitForFinished();
        return {};
    }
    const int dpm = int(std::lround(150 / 0.0254));
    for (int i = 1; i <= 64; ++i) {
        QImage page(dir.filePath(QStringLiteral("p%1.png").arg(i, 3, 10, QLatin1Char('0'))));
        if (page.isNull())
            break;
        page = eps ? argb(page) : opaque(page);
        page.setDotsPerMeterX(dpm);
        page.setDotsPerMeterY(dpm);
        pages << page;
    }
#else
    Q_UNUSED(ps);
    Q_UNUSED(eps);
    Q_UNUSED(gs);
#endif
    return pages;
}

} // namespace

// Lo que escriben Kaint y GIMP (una imagen), con su propio lector, exacto; lo demás, con Ghostscript
// (y, sin él, la imagen que lleve dentro).
QList<QImage> decode(const QByteArray& data, QString* error)
{
    const QByteArray ps = psPart(data);
    if (!ps.left(1024).contains("%!")) {
        fail(error, QStringLiteral("PostScript"));
        return {};
    }
    const bool eps = ps != data || ps.left(ps.indexOf('\n')).contains("EPSF");
    const qsizetype creatorAt = ps.indexOf("%%Creator:");
    const QByteArray creator = creatorAt < 0 ? QByteArray() : ps.mid(creatorAt, ps.indexOf('\n', creatorAt) - creatorAt);
    const bool raster = creator.contains("Kaint") || creator.contains("GIMP");
    auto own = [&ps]() -> QList<QImage> {
        const QImage img = ownImage(ps);
        return img.isNull() ? QList<QImage>() : QList<QImage>{img};
    };
    QList<QImage> pages = raster ? own() : QList<QImage>();
    const QString gs = pages.isEmpty() ? ghostscript() : QString();
    if (pages.isEmpty() && !gs.isEmpty())
        pages = render(ps, eps, gs);
    if (pages.isEmpty() && !raster)
        pages = own();
    if (pages.isEmpty()) {
        if (gs.isEmpty() && !raster) {
            if (error)
                *error = QObject::tr("Para abrir este PostScript hace falta Ghostscript.");
        } else {
            fail(error, QStringLiteral("PostScript"));
        }
    }
    return pages;
}

} // namespace PostScript

namespace DicomExport {

namespace {

// Un UID nuevo bajo 2.25 (un UUID como número decimal).
QByteArray newUid()
{
    QByteArray n = QUuid::createUuid().toRfc4122();
    QByteArray digits;
    while (std::any_of(n.begin(), n.end(), [](char c) { return c != 0; })) {
        int rest = 0;
        for (char& c : n) {
            const int v = rest * 256 + quint8(c);
            c = char(v / 10);
            rest = v % 10;
        }
        digits.prepend(char('0' + rest));
    }
    return "2.25." + (digits.isEmpty() ? QByteArray("0") : digits);
}

// Un elemento explícito, en little endian (el valor, con su relleno hasta un número par).
void element(QByteArray& out, quint16 group, quint16 tag, const char* vr, QByteArray value)
{
    if (value.size() & 1)
        value.append(qstrcmp(vr, "UI") == 0 || qstrcmp(vr, "OB") == 0 ? '\0' : ' ');
    le16(out, group);
    le16(out, tag);
    out += vr;
    if (qstrcmp(vr, "OB") == 0) {
        le16(out, 0);
        le32(out, quint32(value.size()));
    } else {
        le16(out, quint32(value.size()));
    }
    out += value;
}

QByteArray us(quint16 v)
{
    QByteArray b;
    le16(b, v);
    return b;
}

} // namespace

QByteArray encode(const QImage& image)
{
    const QImage img = opaque(image);
    const int w = img.width(), h = img.height();
    if (w > 0xffff || h > 0xffff)
        return {};
    const QByteArray sopClass("1.2.840.10008.5.1.4.1.1.7"), instance = newUid();
    QByteArray meta;
    element(meta, 2, 1, "OB", QByteArray("\x00\x01", 2));
    element(meta, 2, 2, "UI", sopClass);
    element(meta, 2, 3, "UI", instance);
    element(meta, 2, 0x10, "UI", "1.2.840.10008.1.2.1");
    element(meta, 2, 0x12, "UI", "2.25.329800735698586629295641978511506172918");
    element(meta, 2, 0x13, "SH", "KAINT");
    QByteArray length;
    le32(length, quint32(meta.size()));
    QByteArray out(128, '\0');
    out += "DICM";
    element(out, 2, 0, "UL", length);
    out += meta;
    element(out, 8, 0x16, "UI", sopClass);
    element(out, 8, 0x18, "UI", instance);
    element(out, 8, 0x60, "CS", "OT");
    element(out, 8, 0x64, "CS", "WSD");
    element(out, 0x10, 0x10, "PN", {});
    element(out, 0x10, 0x20, "LO", {});
    element(out, 0x20, 0x0d, "UI", newUid());
    element(out, 0x20, 0x0e, "UI", newUid());
    element(out, 0x20, 0x13, "IS", "1");
    element(out, 0x28, 0x02, "US", us(3));
    element(out, 0x28, 0x04, "CS", "RGB");
    element(out, 0x28, 0x06, "US", us(0));
    element(out, 0x28, 0x10, "US", us(quint16(h)));
    element(out, 0x28, 0x11, "US", us(quint16(w)));
    element(out, 0x28, 0x100, "US", us(8));
    element(out, 0x28, 0x101, "US", us(8));
    element(out, 0x28, 0x102, "US", us(7));
    element(out, 0x28, 0x103, "US", us(0));
    QByteArray pixels;
    pixels.reserve(qsizetype(w) * h * 3 + 1);
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            pixels.append(char(qRed(row[x])));
            pixels.append(char(qGreen(row[x])));
            pixels.append(char(qBlue(row[x])));
        }
    }
    element(out, 0x7fe0, 0x10, "OB", pixels);
    return out;
}

} // namespace DicomExport
