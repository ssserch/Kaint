#include "core/Archive.h"

#include "core/Zip.h"

#include <QFile>
#include <QFileInfo>
#include <QObject>

#include <zlib.h>

#include <cstring>

namespace Archive {

Kind kindOf(const QString& path)
{
    const QString name = QFileInfo(path).fileName().toLower();
    if (name.endsWith(QLatin1String(".zip")))
        return Kind::Zip;
    if (name.endsWith(QLatin1String(".tar.gz")) || name.endsWith(QLatin1String(".tgz")))
        return Kind::TarGz;
    if (name.endsWith(QLatin1String(".tar")))
        return Kind::Tar;
    return Kind::None;
}

QString suffixOf(Kind kind)
{
    switch (kind) {
    case Kind::Zip: return QStringLiteral("zip");
    case Kind::Tar: return QStringLiteral("tar");
    case Kind::TarGz: return QStringLiteral("tar.gz");
    default: return {};
    }
}

QByteArray gzip(const QByteArray& data)
{
    z_stream zs{};
    if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MAX_WBITS + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return {};
    QByteArray out(qsizetype(deflateBound(&zs, uLong(data.size()))) + 32, Qt::Uninitialized);
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.constData()));
    zs.avail_in = uInt(data.size());
    zs.next_out = reinterpret_cast<Bytef*>(out.data());
    zs.avail_out = uInt(out.size());
    const int ret = deflate(&zs, Z_FINISH);
    const qsizetype size = qsizetype(zs.total_out);
    deflateEnd(&zs);
    if (ret != Z_STREAM_END)
        return {};
    out.resize(size);
    return out;
}

QByteArray gunzip(const QByteArray& data, qint64 maxSize)
{
    if (data.size() < 18 || uchar(data[0]) != 0x1f || uchar(data[1]) != 0x8b)
        return {};
    z_stream zs{};
    if (inflateInit2(&zs, MAX_WBITS + 16) != Z_OK)
        return {};
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.constData()));
    zs.avail_in = uInt(data.size());
    QByteArray out;
    char chunk[1 << 16];
    int ret = Z_OK;
    while (ret != Z_STREAM_END) {
        zs.next_out = reinterpret_cast<Bytef*>(chunk);
        zs.avail_out = sizeof chunk;
        ret = inflate(&zs, Z_NO_FLUSH);
        if (ret != Z_OK && ret != Z_STREAM_END) {
            inflateEnd(&zs);
            return {};
        }
        out.append(chunk, qsizetype(sizeof chunk - zs.avail_out));
        if (out.size() > maxSize) {
            inflateEnd(&zs);
            return {};
        }
        if (ret == Z_OK && zs.avail_in == 0 && zs.avail_out != 0)
            break;
    }
    inflateEnd(&zs);
    return out;
}

namespace {

bool skipped(const QString& name)
{
    return name.isEmpty() || name.endsWith(QLatin1Char('/')) || name.startsWith(QLatin1String("__MACOSX/"))
           || QFileInfo(name).fileName().startsWith(QLatin1String("._"));
}

qint64 octal(const char* p, int n)
{
    qint64 v = 0;
    for (int i = 0; i < n && p[i]; ++i) {
        if (p[i] == ' ')
            continue;
        if (p[i] < '0' || p[i] > '7')
            break;
        v = v * 8 + (p[i] - '0');
    }
    return v;
}

// Las entradas de un tar: nombre -> {inicio, tamaño}. (ustar, con los nombres largos de GNU.)
QList<std::pair<QString, std::pair<qint64, qint64>>> tarEntries(const QByteArray& tar)
{
    QList<std::pair<QString, std::pair<qint64, qint64>>> entries;
    qint64 at = 0;
    QString longName;
    while (at + 512 <= tar.size()) {
        const char* h = tar.constData() + at;
        if (h[0] == 0)
            break;
        const qint64 size = octal(h + 124, 12);
        const char type = h[156];
        const qint64 data = at + 512;
        if (data + size > tar.size())
            break;
        QString name;
        if (!longName.isEmpty()) {
            name = longName;
            longName.clear();
        } else {
            name = QString::fromUtf8(h, qsizetype(strnlen(h, 100)));
            if (std::memcmp(h + 257, "ustar", 5) == 0 && h[345]) {
                const QString prefix = QString::fromUtf8(h + 345, qsizetype(strnlen(h + 345, 155)));
                name = prefix + QLatin1Char('/') + name;
            }
        }
        if (type == 'L') {
            longName = QString::fromUtf8(tar.constData() + data, qsizetype(strnlen(tar.constData() + data, size_t(size))));
        } else if (type == '0' || type == 0 || type == '7') {
            entries.append({name, {data, size}});
        }
        at = data + (size + 511) / 512 * 512;
    }
    return entries;
}

QByteArray readArchive(const QString& path, Kind kind, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return {};
    }
    QByteArray data = f.readAll();
    if (kind == Kind::TarGz) {
        data = gunzip(data);
        if (data.isEmpty() && error)
            *error = QObject::tr("El archivo comprimido está dañado.");
    }
    return data;
}

} // namespace

bool list(const QString& path, QList<Entry>* entries, QString* error)
{
    const Kind kind = kindOf(path);
    const QByteArray data = readArchive(path, kind, error);
    if (data.isEmpty())
        return false;
    entries->clear();
    if (kind == Kind::Zip) {
        const ZipReader zip(data);
        if (!zip.isValid()) {
            if (error)
                *error = QObject::tr("El archivo comprimido está dañado.");
            return false;
        }
        QStringList names = zip.names();
        names.sort(Qt::CaseInsensitive);
        for (const QString& n : std::as_const(names))
            if (!skipped(n))
                entries->append({n, zip.size(n)});
        return true;
    }
    for (const auto& [name, span] : tarEntries(data))
        if (!skipped(name))
            entries->append({name, span.second});
    return true;
}

bool extract(const QString& path, const QStringList& names, QHash<QString, QByteArray>* out, QString* error)
{
    const Kind kind = kindOf(path);
    const QByteArray data = readArchive(path, kind, error);
    if (data.isEmpty())
        return false;
    out->clear();
    if (kind == Kind::Zip) {
        const ZipReader zip(data);
        for (const QString& n : names)
            if (zip.contains(n))
                out->insert(n, zip.read(n));
        return true;
    }
    for (const auto& [name, span] : tarEntries(data))
        if (names.contains(name))
            out->insert(name, data.mid(span.first, span.second));
    return true;
}

QByteArray write(Kind kind, const Files& files)
{
    if (kind == Kind::Zip) {
        ZipWriter zip;
        for (const auto& [name, bytes] : files)
            zip.add(name, bytes);
        return zip.finish();
    }
    QByteArray tar;
    auto field = [](char* at, int width, qint64 value) {
        const QByteArray s = QByteArray::number(value, 8).rightJustified(width - 1, '0');
        std::memcpy(at, s.constData(), size_t(width - 1));
        at[width - 1] = 0;
    };
    for (const auto& [name, bytes] : files) {
        const QByteArray n = name.toUtf8();
        if (n.size() > 99) {
            // Nombre largo (GNU): una entrada «././@LongLink» con el nombre delante.
            char h[512] = {};
            std::memcpy(h, "././@LongLink", 13);
            field(h + 100, 8, 0644);
            field(h + 108, 8, 0);
            field(h + 116, 8, 0);
            field(h + 124, 12, n.size() + 1);
            field(h + 136, 12, 0);
            h[156] = 'L';
            std::memcpy(h + 257, "ustar  ", 8);
            std::memset(h + 148, ' ', 8);
            unsigned sum = 0;
            for (unsigned char c : h)
                sum += c;
            field(h + 148, 7, sum);
            tar.append(h, 512);
            QByteArray body = n + '\0';
            body.append(QByteArray((512 - body.size() % 512) % 512, '\0'));
            tar.append(body);
        }
        char h[512] = {};
        std::memcpy(h, n.constData(), size_t(std::min<qsizetype>(n.size(), 99)));
        field(h + 100, 8, 0644);
        field(h + 108, 8, 0);
        field(h + 116, 8, 0);
        field(h + 124, 12, bytes.size());
        field(h + 136, 12, 0);
        h[156] = '0';
        std::memcpy(h + 257, "ustar", 6);
        std::memcpy(h + 263, "00", 2);
        std::memset(h + 148, ' ', 8);
        unsigned sum = 0;
        for (unsigned char c : h)
            sum += c;
        field(h + 148, 7, sum);
        tar.append(h, 512);
        tar.append(bytes);
        tar.append(QByteArray((512 - bytes.size() % 512) % 512, '\0'));
    }
    tar.append(QByteArray(1024, '\0'));
    return kind == Kind::TarGz ? gzip(tar) : tar;
}

} // namespace Archive
