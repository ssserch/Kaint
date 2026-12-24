#include "core/Scene3D.h"

#include "core/Layer.h"
#include "core/Parallel.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QObject>
#include <QQuaternion>
#include <QSet>
#include <QRegularExpression>
#include <QUrl>
#include <QXmlStreamReader>
#include <QtEndian>
#include <QtMath>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>

namespace Scene3D {

void Model::finish()
{
    if (vertices.empty())
        return;
    QVector3D lo = vertices.front().pos, hi = lo;
    for (const Vertex& v : vertices) {
        lo = QVector3D(std::min(lo.x(), v.pos.x()), std::min(lo.y(), v.pos.y()), std::min(lo.z(), v.pos.z()));
        hi = QVector3D(std::max(hi.x(), v.pos.x()), std::max(hi.y(), v.pos.y()), std::max(hi.z(), v.pos.z()));
    }
    center = (lo + hi) / 2;
    float r = 0;
    for (const Vertex& v : vertices)
        r = std::max(r, (v.pos - center).lengthSquared());
    radius = r > 0 ? std::sqrt(r) : 1.0f;
}

const QStringList& suffixes()
{
    static const QStringList list = {QStringLiteral("glb"), QStringLiteral("gltf"), QStringLiteral("obj"), QStringLiteral("fbx"),
                                     QStringLiteral("dae"), QStringLiteral("mtl")};
    return list;
}

bool isModelFile(const QString& path)
{
    return suffixes().contains(QFileInfo(path).suffix().toLower());
}

QString openFilter()
{
    return QObject::tr("Modelos 3D") + QStringLiteral(" (*.glb *.gltf *.obj *.fbx *.dae)");
}

namespace {

QImage decodeImage(const QByteArray& data)
{
    if (data.isEmpty())
        return {};
    QImage img = QImage::fromData(data);
    if (img.isNull())
        return {};
    // Más grande no se nota en una capa y cuesta memoria y tiempo.
    if (img.width() > 4096 || img.height() > 4096)
        img = img.scaled(4096, 4096, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    img = img.convertToFormat(kLayerFormat);
    img.setColorSpace(QColorSpace());
    return img;
}

// Una ruta de dentro del archivo (con barras de Windows, «./», %20...): primero tal cual y, si no
// está, solo el nombre (muchos modelos traen la ruta de la máquina donde se hicieron).
QByteArray fetch(const std::function<QByteArray(const QString&)>& companion, QString name)
{
    if (!companion || name.isEmpty())
        return {};
    name.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (name.startsWith(QLatin1String("./")))
        name = name.mid(2);
    QByteArray data = companion(name);
    if (data.isEmpty() && name.contains(QLatin1Char('%')))
        data = companion(QUrl::fromPercentEncoding(name.toUtf8()));
    if (data.isEmpty() && name.contains(QLatin1Char('/')))
        data = companion(name.section(QLatin1Char('/'), -1));
    return data;
}

void addTriangle(Model& m, const Vertex& a, const Vertex& b, const Vertex& c, int material)
{
    m.vertices.push_back(a);
    m.vertices.push_back(b);
    m.vertices.push_back(c);
    m.materialOf.push_back(material);
}

// Un número con punto decimal (y exponente), sin depender del idioma del sistema: strtod usa su
// separador decimal, y con el español «0,5,1» se leía como 0,5 y 1. Devuelve dónde acaba (p si no
// hay número).
const char* parseNumber(const char* p, const char* e, double* out)
{
    const char* s = p;
    bool negative = false;
    if (p < e && (*p == '+' || *p == '-'))
        negative = *p++ == '-';
    double v = 0;
    bool digits = false;
    while (p < e && *p >= '0' && *p <= '9') {
        v = v * 10 + (*p++ - '0');
        digits = true;
    }
    if (p < e && *p == '.') {
        ++p;
        double f = 0.1;
        while (p < e && *p >= '0' && *p <= '9') {
            v += (*p++ - '0') * f;
            f *= 0.1;
            digits = true;
        }
    }
    if (!digits)
        return s;
    if (p < e && (*p == 'e' || *p == 'E')) {
        const char* q = p + 1;
        bool down = false;
        if (q < e && (*q == '+' || *q == '-'))
            down = *q++ == '-';
        if (q < e && *q >= '0' && *q <= '9') {
            int ex = 0;
            while (q < e && *q >= '0' && *q <= '9')
                ex = std::min(ex * 10 + (*q++ - '0'), 400);
            v *= std::pow(10.0, down ? -ex : ex);
            p = q;
        }
    }
    *out = negative ? -v : v;
    return p;
}

// --- OBJ y MTL ----------------------------------------------------------------------------------

struct Line {
    const char* p;
    const char* e;
    void skip()
    {
        while (p < e && (*p == ' ' || *p == '\t'))
            ++p;
    }
    QByteArray word()
    {
        skip();
        const char* s = p;
        while (p < e && *p != ' ' && *p != '\t')
            ++p;
        return QByteArray(s, p - s);
    }
    float number()
    {
        skip();
        if (p >= e)
            return 0;
        double v = 0;
        const char* end = parseNumber(p, e, &v);
        if (end == p) { // algo que no es un número: se salta
            word();
            return 0;
        }
        p = end;
        return float(v);
    }
    QString rest()
    {
        skip();
        return QString::fromUtf8(p, e - p).trimmed();
    }
    bool done()
    {
        skip();
        return p >= e;
    }
};

template <typename F>
void forEachLine(const QByteArray& data, F&& f)
{
    const char* p = data.constData();
    const char* end = p + data.size();
    while (p < end) {
        const char* nl = static_cast<const char*>(std::memchr(p, '\n', end - p));
        const char* e = nl ? nl : end;
        const char* le = e;
        if (le > p && le[-1] == '\r')
            --le;
        Line line{p, le};
        line.skip();
        if (line.p < le && *line.p != '#')
            f(line);
        p = e + 1;
    }
}

void parseMtl(const QByteArray& data, Model& m, QHash<QString, int>& index, const std::function<QByteArray(const QString&)>& companion)
{
    int cur = -1;
    forEachLine(data, [&](Line& line) {
        const QByteArray key = line.word();
        if (key == "newmtl") {
            const QString name = line.rest();
            cur = index.value(name, -1);
            if (cur < 0) {
                cur = int(m.materials.size());
                index.insert(name, cur);
                m.materials.push_back(Material{name, Qt::white, QImage()});
            }
            return;
        }
        if (cur < 0)
            return;
        Material& mat = m.materials[cur];
        if (key == "Kd") {
            const float r = line.number(), g = line.number(), b = line.number();
            mat.color.setRgbF(std::clamp(r, 0.f, 1.f), std::clamp(g, 0.f, 1.f), std::clamp(b, 0.f, 1.f), mat.color.alphaF());
        } else if (key == "d") {
            mat.color.setAlphaF(std::clamp(line.number(), 0.f, 1.f));
        } else if (key == "Tr") {
            mat.color.setAlphaF(std::clamp(1.f - line.number(), 0.f, 1.f));
        } else if (key == "map_Kd" || key == "map_Ka") {
            if (key == "map_Ka" && !mat.texture.isNull())
                return;
            // Las opciones (-s 1 1 1, -clamp on...) van antes del nombre.
            static const QHash<QByteArray, int> options = {{"-s", 3}, {"-o", 3}, {"-t", 3}, {"-mm", 2}, {"-bm", 1}, {"-clamp", 1},
                                                          {"-blendu", 1}, {"-blendv", 1}, {"-texres", 1}, {"-imfchan", 1},
                                                          {"-boost", 1}, {"-cc", 1}, {"-type", 1}};
            for (;;) {
                Line probe = line;
                const QByteArray w = probe.word();
                if (!w.startsWith('-'))
                    break;
                line = probe;
                for (int i = 0; i < options.value(w, 0); ++i)
                    line.word();
            }
            const QString file = line.rest();
            const QImage img = decodeImage(fetch(companion, file));
            if (!img.isNull())
                mat.texture = img;
            else if (!file.isEmpty())
                m.warnings << QObject::tr("No se encontró la textura «%1».").arg(file);
        }
    });
}

std::shared_ptr<Model> loadObj(const QByteArray& data, const std::function<QByteArray(const QString&)>& companion)
{
    auto m = std::make_shared<Model>();
    std::vector<QVector3D> P, N;
    std::vector<QVector2D> T;
    QHash<QString, int> index;
    int cur = -1;
    std::vector<Vertex> poly;
    forEachLine(data, [&](Line& line) {
        const QByteArray key = line.word();
        if (key == "v") {
            const float x = line.number(), y = line.number(), z = line.number();
            P.emplace_back(x, y, z);
        } else if (key == "vt") {
            const float u = line.number(), v = line.number();
            T.emplace_back(u, 1.0f - v); // en la imagen, de arriba abajo
        } else if (key == "vn") {
            const float x = line.number(), y = line.number(), z = line.number();
            N.emplace_back(x, y, z);
        } else if (key == "f") {
            poly.clear();
            while (!line.done()) {
                const QByteArray w = line.word();
                const QList<QByteArray> parts = w.split('/');
                auto at = [](const QList<QByteArray>& parts, int i, qsizetype count) -> qsizetype {
                    if (i >= parts.size() || parts[i].isEmpty())
                        return -1;
                    const long n = std::strtol(parts[i].constData(), nullptr, 10);
                    const qsizetype k = n < 0 ? count + n : n - 1;
                    return k >= 0 && k < count ? k : -1;
                };
                const qsizetype pi = at(parts, 0, qsizetype(P.size()));
                if (pi < 0)
                    continue;
                Vertex v;
                v.pos = P[pi];
                if (const qsizetype ti = at(parts, 1, qsizetype(T.size())); ti >= 0)
                    v.uv = T[ti];
                if (const qsizetype ni = at(parts, 2, qsizetype(N.size())); ni >= 0)
                    v.normal = N[ni];
                poly.push_back(v);
            }
            for (size_t i = 2; i < poly.size(); ++i)
                addTriangle(*m, poly[0], poly[i - 1], poly[i], cur);
        } else if (key == "usemtl") {
            const QString name = line.rest();
            cur = index.value(name, -1);
            if (cur < 0) {
                cur = int(m->materials.size());
                index.insert(name, cur);
                m->materials.push_back(Material{name, Qt::white, QImage()});
            }
        } else if (key == "mtllib") {
            const QString file = line.rest();
            const QByteArray mtl = fetch(companion, file);
            if (mtl.isEmpty())
                m->warnings << QObject::tr("No se encontró «%1» (los materiales): ábrelo junto con el modelo.").arg(file);
            else
                parseMtl(mtl, *m, index, companion);
        }
    });
    return m;
}

// --- glTF y GLB ---------------------------------------------------------------------------------

struct Gltf {
    QJsonObject root;
    std::vector<QByteArray> buffers;
    QHash<int, QImage> images;
    std::function<QByteArray(const QString&)> companion;
    Model* model = nullptr;

    QJsonObject obj(const char* list, int i) const { return root.value(QLatin1String(list)).toArray().at(i).toObject(); }

    // Los bytes de una vista de búfer.
    QByteArray view(int i) const
    {
        const QJsonObject v = obj("bufferViews", i);
        const int b = v.value(QLatin1String("buffer")).toInt(-1);
        if (b < 0 || b >= int(buffers.size()))
            return {};
        const qsizetype off = v.value(QLatin1String("byteOffset")).toInteger(), len = v.value(QLatin1String("byteLength")).toInteger();
        if (off < 0 || len < 0 || off + len > buffers[b].size())
            return {};
        return buffers[b].mid(off, len);
    }

    // Los valores de un accesor, como números (los enteros normalizados, de 0 a 1).
    std::vector<float> read(int i, int* comps) const
    {
        const QJsonObject a = obj("accessors", i);
        static const QHash<QString, int> kinds = {{"SCALAR", 1}, {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}, {"MAT4", 16}};
        const int n = kinds.value(a.value(QLatin1String("type")).toString(), 0);
        const int type = a.value(QLatin1String("componentType")).toInt();
        const qsizetype count = a.value(QLatin1String("count")).toInteger();
        const bool normalized = a.value(QLatin1String("normalized")).toBool();
        *comps = n;
        const int size = type == 5120 || type == 5121 ? 1 : type == 5122 || type == 5123 ? 2 : 4;
        std::vector<float> out;
        if (n <= 0 || count <= 0 || count > 50'000'000)
            return out;
        out.assign(size_t(count) * n, 0.0f);
        if (!a.contains(QLatin1String("bufferView")))
            return out; // todo ceros (sin «sparse»)
        const int vi = a.value(QLatin1String("bufferView")).toInt();
        const QJsonObject v = obj("bufferViews", vi);
        const int b = v.value(QLatin1String("buffer")).toInt(-1);
        if (b < 0 || b >= int(buffers.size()))
            return {};
        const QByteArray& buf = buffers[b];
        const qsizetype base = v.value(QLatin1String("byteOffset")).toInteger() + a.value(QLatin1String("byteOffset")).toInteger();
        const qsizetype stride = std::max<qsizetype>(v.value(QLatin1String("byteStride")).toInteger(), qsizetype(size) * n);
        if (base < 0 || base + stride * (count - 1) + qsizetype(size) * n > buf.size())
            return {};
        const uchar* d = reinterpret_cast<const uchar*>(buf.constData());
        for (qsizetype k = 0; k < count; ++k)
            for (int c = 0; c < n; ++c) {
                const uchar* p = d + base + k * stride + c * size;
                float f = 0;
                switch (type) {
                case 5120: f = normalized ? std::max(-1.f, *reinterpret_cast<const qint8*>(p) / 127.f) : *reinterpret_cast<const qint8*>(p); break;
                case 5121: f = normalized ? *p / 255.f : *p; break;
                case 5122: f = normalized ? std::max(-1.f, qFromLittleEndian<qint16>(p) / 32767.f) : qFromLittleEndian<qint16>(p); break;
                case 5123: f = normalized ? qFromLittleEndian<quint16>(p) / 65535.f : qFromLittleEndian<quint16>(p); break;
                case 5125: f = float(qFromLittleEndian<quint32>(p)); break;
                default: f = qFromLittleEndian<float>(p); break;
                }
                out[size_t(k) * n + c] = f;
            }
        return out;
    }

    std::vector<quint32> indices(int i) const
    {
        const QJsonObject a = obj("accessors", i);
        const int type = a.value(QLatin1String("componentType")).toInt();
        const qsizetype count = a.value(QLatin1String("count")).toInteger();
        std::vector<quint32> out;
        if (count <= 0 || count > 100'000'000 || !a.contains(QLatin1String("bufferView")))
            return out;
        const QJsonObject v = obj("bufferViews", a.value(QLatin1String("bufferView")).toInt());
        const int b = v.value(QLatin1String("buffer")).toInt(-1);
        if (b < 0 || b >= int(buffers.size()))
            return out;
        const int size = type == 5121 ? 1 : type == 5123 ? 2 : 4;
        const qsizetype base = v.value(QLatin1String("byteOffset")).toInteger() + a.value(QLatin1String("byteOffset")).toInteger();
        const qsizetype stride = std::max<qsizetype>(v.value(QLatin1String("byteStride")).toInteger(), size);
        if (base < 0 || base + stride * (count - 1) + size > buffers[b].size())
            return out;
        const uchar* d = reinterpret_cast<const uchar*>(buffers[b].constData()) + base;
        out.resize(count);
        for (qsizetype k = 0; k < count; ++k) {
            const uchar* p = d + k * stride;
            out[k] = size == 1 ? *p : size == 2 ? qFromLittleEndian<quint16>(p) : qFromLittleEndian<quint32>(p);
        }
        return out;
    }

    QImage image(int textureIndex)
    {
        const int src = obj("textures", textureIndex).value(QLatin1String("source")).toInt(-1);
        if (src < 0)
            return {};
        if (images.contains(src))
            return images.value(src);
        const QJsonObject im = obj("images", src);
        QByteArray bytes;
        const QString uri = im.value(QLatin1String("uri")).toString();
        if (im.contains(QLatin1String("bufferView")))
            bytes = view(im.value(QLatin1String("bufferView")).toInt());
        else if (uri.startsWith(QLatin1String("data:")))
            bytes = QByteArray::fromBase64(uri.section(QLatin1Char(','), 1).toLatin1());
        else
            bytes = fetch(companion, uri);
        QImage img = decodeImage(bytes);
        if (img.isNull() && !uri.isEmpty() && !uri.startsWith(QLatin1String("data:")))
            model->warnings << QObject::tr("No se encontró la textura «%1».").arg(uri);
        images.insert(src, img);
        return img;
    }

    void node(int i, const QMatrix4x4& parent, int depth)
    {
        if (depth > 64)
            return;
        const QJsonObject n = obj("nodes", i);
        QMatrix4x4 local;
        const QJsonArray mat = n.value(QLatin1String("matrix")).toArray();
        if (mat.size() == 16) {
            for (int c = 0; c < 4; ++c)
                for (int r = 0; r < 4; ++r)
                    local(r, c) = float(mat.at(c * 4 + r).toDouble());
        } else {
            const QJsonArray t = n.value(QLatin1String("translation")).toArray();
            const QJsonArray q = n.value(QLatin1String("rotation")).toArray();
            const QJsonArray s = n.value(QLatin1String("scale")).toArray();
            if (t.size() == 3)
                local.translate(float(t[0].toDouble()), float(t[1].toDouble()), float(t[2].toDouble()));
            if (q.size() == 4)
                local.rotate(QQuaternion(float(q[3].toDouble()), float(q[0].toDouble()), float(q[1].toDouble()), float(q[2].toDouble())));
            if (s.size() == 3)
                local.scale(float(s[0].toDouble()), float(s[1].toDouble()), float(s[2].toDouble()));
        }
        const QMatrix4x4 world = parent * local;
        if (n.contains(QLatin1String("mesh")))
            mesh(n.value(QLatin1String("mesh")).toInt(), world);
        for (const QJsonValue c : n.value(QLatin1String("children")).toArray())
            node(c.toInt(), world, depth + 1);
    }

    QHash<int, int> materialIndex;
    int material(int i)
    {
        if (i < 0)
            return -1;
        if (materialIndex.contains(i))
            return materialIndex.value(i);
        const QJsonObject mo = obj("materials", i);
        Material mat;
        mat.name = mo.value(QLatin1String("name")).toString();
        const QJsonObject pbr = mo.value(QLatin1String("pbrMetallicRoughness")).toObject();
        const QJsonArray f = pbr.value(QLatin1String("baseColorFactor")).toArray();
        if (f.size() == 4)
            mat.color.setRgbF(std::clamp(f[0].toDouble(), 0.0, 1.0), std::clamp(f[1].toDouble(), 0.0, 1.0),
                              std::clamp(f[2].toDouble(), 0.0, 1.0), std::clamp(f[3].toDouble(), 0.0, 1.0));
        int tex = pbr.value(QLatin1String("baseColorTexture")).toObject().value(QLatin1String("index")).toInt(-1);
        if (tex < 0) // el modelo antiguo (brillo y especular)
            tex = mo.value(QLatin1String("extensions")).toObject().value(QLatin1String("KHR_materials_pbrSpecularGlossiness")).toObject()
                      .value(QLatin1String("diffuseTexture")).toObject().value(QLatin1String("index")).toInt(-1);
        if (tex < 0) {
            // Sin textura de color, la emisiva (los escaneos y los modelos «sin luz» llevan ahí sus
            // colores), con su factor: con toda la luz ambiente se ve tal cual.
            tex = mo.value(QLatin1String("emissiveTexture")).toObject().value(QLatin1String("index")).toInt(-1);
            const QJsonArray e = mo.value(QLatin1String("emissiveFactor")).toArray();
            if (tex >= 0 && e.size() == 3)
                mat.color.setRgbF(mat.color.redF() * std::clamp(e[0].toDouble(), 0.0, 1.0), mat.color.greenF() * std::clamp(e[1].toDouble(), 0.0, 1.0),
                                  mat.color.blueF() * std::clamp(e[2].toDouble(), 0.0, 1.0), mat.color.alphaF());
        }
        if (tex >= 0)
            mat.texture = image(tex);
        const int k = int(model->materials.size());
        model->materials.push_back(mat);
        materialIndex.insert(i, k);
        return k;
    }

    void mesh(int i, const QMatrix4x4& world)
    {
        const QJsonObject me = obj("meshes", i);
        for (const QJsonValue pv : me.value(QLatin1String("primitives")).toArray()) {
            const QJsonObject p = pv.toObject();
            const int mode = p.value(QLatin1String("mode")).toInt(4);
            if (mode < 4 || mode > 6)
                continue; // puntos y líneas
            const QJsonObject attr = p.value(QLatin1String("attributes")).toObject();
            if (!attr.contains(QLatin1String("POSITION")))
                continue;
            int pc = 0, nc = 0, tc = 0;
            const std::vector<float> pos = read(attr.value(QLatin1String("POSITION")).toInt(), &pc);
            const std::vector<float> nor = attr.contains(QLatin1String("NORMAL")) ? read(attr.value(QLatin1String("NORMAL")).toInt(), &nc)
                                                                                 : std::vector<float>{};
            const std::vector<float> uv = attr.contains(QLatin1String("TEXCOORD_0"))
                                              ? read(attr.value(QLatin1String("TEXCOORD_0")).toInt(), &tc) : std::vector<float>{};
            if (pc < 3 || pos.empty())
                continue;
            const size_t count = pos.size() / pc;
            std::vector<quint32> idx;
            if (p.contains(QLatin1String("indices")))
                idx = indices(p.value(QLatin1String("indices")).toInt());
            else
                for (size_t k = 0; k < count; ++k)
                    idx.push_back(quint32(k));
            const int mat = material(p.value(QLatin1String("material")).toInt(-1));
            auto vert = [&](quint32 k) {
                Vertex v;
                if (k >= count)
                    return v;
                v.pos = world.map(QVector3D(pos[k * pc], pos[k * pc + 1], pos[k * pc + 2]));
                if (nc >= 3 && (k + 1) * nc <= nor.size())
                    v.normal = world.mapVector(QVector3D(nor[k * nc], nor[k * nc + 1], nor[k * nc + 2])).normalized();
                if (tc >= 2 && (k + 1) * tc <= uv.size())
                    v.uv = QVector2D(uv[k * tc], uv[k * tc + 1]);
                return v;
            };
            if (mode == 4) {
                for (size_t k = 0; k + 2 < idx.size(); k += 3)
                    addTriangle(*model, vert(idx[k]), vert(idx[k + 1]), vert(idx[k + 2]), mat);
            } else if (mode == 5) {
                for (size_t k = 0; k + 2 < idx.size(); ++k)
                    k % 2 ? addTriangle(*model, vert(idx[k + 1]), vert(idx[k]), vert(idx[k + 2]), mat)
                          : addTriangle(*model, vert(idx[k]), vert(idx[k + 1]), vert(idx[k + 2]), mat);
            } else {
                for (size_t k = 1; k + 1 < idx.size(); ++k)
                    addTriangle(*model, vert(idx[0]), vert(idx[k]), vert(idx[k + 1]), mat);
            }
        }
    }
};

std::shared_ptr<Model> loadGltf(const QByteArray& data, const std::function<QByteArray(const QString&)>& companion, QString* error)
{
    QByteArray json, bin;
    if (data.startsWith("glTF")) {
        if (data.size() < 20) {
            *error = QObject::tr("El archivo GLB está incompleto.");
            return {};
        }
        const uchar* d = reinterpret_cast<const uchar*>(data.constData());
        qsizetype pos = 12;
        while (pos + 8 <= data.size()) {
            const quint32 len = qFromLittleEndian<quint32>(d + pos), type = qFromLittleEndian<quint32>(d + pos + 4);
            if (pos + 8 + qsizetype(len) > data.size())
                break;
            if (type == 0x4E4F534Au)
                json = data.mid(pos + 8, len);
            else if (type == 0x004E4942u && bin.isEmpty())
                bin = data.mid(pos + 8, len);
            pos += 8 + ((qsizetype(len) + 3) & ~qsizetype(3));
        }
    } else {
        json = data;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (!doc.isObject()) {
        *error = QObject::tr("El glTF no es válido (%1).").arg(pe.errorString());
        return {};
    }
    auto m = std::make_shared<Model>();
    Gltf g;
    g.root = doc.object();
    g.companion = companion;
    g.model = m.get();
    const QJsonArray buffers = g.root.value(QLatin1String("buffers")).toArray();
    for (int i = 0; i < buffers.size(); ++i) {
        const QString uri = buffers[i].toObject().value(QLatin1String("uri")).toString();
        QByteArray b;
        if (uri.isEmpty())
            b = bin;
        else if (uri.startsWith(QLatin1String("data:")))
            b = QByteArray::fromBase64(uri.section(QLatin1Char(','), 1).toLatin1());
        else if ((b = fetch(companion, uri)).isEmpty())
            m->warnings << QObject::tr("No se encontró «%1» (los datos del modelo): ábrelo junto con el modelo.").arg(uri);
        g.buffers.push_back(b);
    }
    // La escena por defecto; si no hay, los nodos que no son hijos de otro.
    QJsonArray roots;
    const QJsonArray scenes = g.root.value(QLatin1String("scenes")).toArray();
    if (!scenes.isEmpty())
        roots = scenes.at(std::clamp(g.root.value(QLatin1String("scene")).toInt(0), 0, int(scenes.size()) - 1))
                    .toObject().value(QLatin1String("nodes")).toArray();
    const QJsonArray nodes = g.root.value(QLatin1String("nodes")).toArray();
    if (roots.isEmpty()) {
        QSet<int> children;
        for (const QJsonValue n : nodes)
            for (const QJsonValue c : n.toObject().value(QLatin1String("children")).toArray())
                children.insert(c.toInt());
        for (int i = 0; i < nodes.size(); ++i)
            if (!children.contains(i))
                roots.append(i);
    }
    for (const QJsonValue r : roots)
        g.node(r.toInt(), QMatrix4x4(), 0);
    if (nodes.isEmpty()) // sin nodos: las mallas tal cual
        for (int i = 0; i < g.root.value(QLatin1String("meshes")).toArray().size(); ++i)
            g.mesh(i, QMatrix4x4());
    return m;
}

// --- FBX ----------------------------------------------------------------------------------------

struct FbxProp {
    char type = 0;
    double number = 0;
    QByteArray text;
    std::vector<double> array;
    bool isNumber() const { return type != 'S' && type != 'R' && !std::strchr("fdlibA", type); }
};

struct FbxNode {
    QByteArray name;
    std::vector<FbxProp> props;
    std::vector<FbxNode> children;

    const FbxNode* child(const char* n) const
    {
        for (const FbxNode& c : children)
            if (c.name == n)
                return &c;
        return nullptr;
    }
    const std::vector<double>* array(const char* n) const
    {
        const FbxNode* c = child(n);
        if (!c || c->props.empty())
            return nullptr;
        return &c->props[0].array;
    }
    QByteArray text(const char* n) const
    {
        const FbxNode* c = child(n);
        return c && !c->props.empty() ? c->props[0].text : QByteArray();
    }
};

struct FbxBinary {
    const uchar* d;
    qsizetype size;
    bool wide;
    bool ok = true;

    template <typename T>
    T get(qsizetype& pos)
    {
        if (pos + qsizetype(sizeof(T)) > size) {
            ok = false;
            pos = size;
            return T{};
        }
        const T v = qFromLittleEndian<T>(d + pos);
        pos += sizeof(T);
        return v;
    }

    bool prop(qsizetype& pos, FbxProp& p)
    {
        if (pos >= size)
            return false;
        p.type = char(d[pos++]);
        switch (p.type) {
        case 'Y': p.number = get<qint16>(pos); return ok;
        case 'C': p.number = pos < size ? d[pos] : 0; ++pos; return pos <= size;
        case 'I': p.number = get<qint32>(pos); return ok;
        case 'F': p.number = get<float>(pos); return ok;
        case 'D': p.number = get<double>(pos); return ok;
        case 'L': p.number = double(get<qint64>(pos)); return ok;
        case 'S':
        case 'R': {
            const quint32 len = get<quint32>(pos);
            if (!ok || pos + qsizetype(len) > size)
                return false;
            p.text = QByteArray(reinterpret_cast<const char*>(d + pos), len);
            pos += len;
            return true;
        }
        case 'f':
        case 'd':
        case 'l':
        case 'i':
        case 'b': {
            const quint32 count = get<quint32>(pos), encoding = get<quint32>(pos), length = get<quint32>(pos);
            if (!ok || pos + qsizetype(length) > size || count > 200'000'000u)
                return false;
            const int elem = p.type == 'd' || p.type == 'l' ? 8 : p.type == 'b' ? 1 : 4;
            QByteArray raw;
            if (encoding == 1) {
                // zlib: qUncompress quiere delante el tamaño final (big endian).
                QByteArray z(4, '\0');
                qToBigEndian<quint32>(count * elem, reinterpret_cast<uchar*>(z.data()));
                z.append(reinterpret_cast<const char*>(d + pos), length);
                raw = qUncompress(z);
            } else {
                raw = QByteArray(reinterpret_cast<const char*>(d + pos), length);
            }
            pos += length;
            if (raw.size() < qsizetype(count) * elem)
                return false;
            const uchar* r = reinterpret_cast<const uchar*>(raw.constData());
            p.array.resize(count);
            for (quint32 k = 0; k < count; ++k) {
                const uchar* q = r + size_t(k) * elem;
                switch (p.type) {
                case 'f': p.array[k] = qFromLittleEndian<float>(q); break;
                case 'd': p.array[k] = qFromLittleEndian<double>(q); break;
                case 'l': p.array[k] = double(qFromLittleEndian<qint64>(q)); break;
                case 'i': p.array[k] = qFromLittleEndian<qint32>(q); break;
                default: p.array[k] = *q; break;
                }
            }
            return true;
        }
        default:
            return false;
        }
    }

    // Un nodo (false: el registro vacío que cierra una lista, o un error).
    bool node(qsizetype& pos, FbxNode& n, int depth)
    {
        const qsizetype start = pos;
        const quint64 end = wide ? get<quint64>(pos) : get<quint32>(pos);
        const quint64 count = wide ? get<quint64>(pos) : get<quint32>(pos);
        const quint64 listLen = wide ? get<quint64>(pos) : get<quint32>(pos);
        Q_UNUSED(listLen);
        if (!ok || pos >= size)
            return false;
        const int nameLen = d[pos++];
        if (end == 0)
            return false;
        if (qsizetype(end) > size || qsizetype(end) <= start || pos + nameLen > size || depth > 64) {
            ok = false;
            return false;
        }
        n.name = QByteArray(reinterpret_cast<const char*>(d + pos), nameLen);
        pos += nameLen;
        for (quint64 k = 0; k < count; ++k) {
            FbxProp p;
            if (!prop(pos, p)) {
                ok = false;
                return false;
            }
            n.props.push_back(std::move(p));
        }
        while (pos < qsizetype(end)) {
            FbxNode c;
            if (!node(pos, c, depth + 1))
                break;
            n.children.push_back(std::move(c));
        }
        if (!ok)
            return false;
        pos = qsizetype(end);
        return true;
    }
};

// El FBX de texto (7.x y 6.x): «Nombre: valor, valor, ... { hijos }»; los arrays, «*N { a: ... }».
struct FbxAscii {
    const char* p;
    const char* e;

    void space(bool lines)
    {
        while (p < e) {
            if (*p == ' ' || *p == '\t' || *p == '\r' || (lines && *p == '\n')) {
                ++p;
            } else if (*p == ';' && lines) {
                while (p < e && *p != '\n')
                    ++p;
            } else {
                break;
            }
        }
    }

    static bool ident(char c) { return std::isalnum(uchar(c)) || c == '_' || c == '|' || c == '-' || c == '.'; }

    void nodes(std::vector<FbxNode>& out, bool nested, int depth)
    {
        while (p < e) {
            space(true);
            if (p >= e)
                return;
            if (*p == '}') {
                ++p;
                if (nested)
                    return;
                continue;
            }
            const char* s = p;
            while (p < e && ident(*p))
                ++p;
            if (p >= e || *p != ':' || p == s) {
                // Algo que no se entiende: se salta la línea.
                while (p < e && *p != '\n')
                    ++p;
                continue;
            }
            FbxNode n;
            n.name = QByteArray(s, p - s);
            ++p;
            for (;;) {
                space(false);
                if (p >= e || *p == '\n' || *p == ';')
                    break;
                if (*p == ',') {
                    ++p;
                    space(true);
                    continue;
                }
                if (*p == '{') {
                    ++p;
                    if (depth < 64)
                        nodes(n.children, true, depth + 1);
                    break;
                }
                FbxProp prop;
                if (*p == '*') {
                    ++p;
                    std::strtol(p, const_cast<char**>(&p), 10);
                    space(true);
                    if (p < e && *p == '{')
                        ++p;
                    space(true);
                    while (p < e && ident(*p))
                        ++p;
                    if (p < e && *p == ':')
                        ++p;
                    prop.type = 'd';
                    while (p < e) {
                        space(true);
                        if (p >= e || *p == '}') {
                            ++p;
                            break;
                        }
                        if (*p == ',') {
                            ++p;
                            continue;
                        }
                        double v = 0;
                        const char* end = parseNumber(p, e, &v);
                        if (end == p) {
                            ++p;
                            continue;
                        }
                        prop.array.push_back(v);
                        p = end;
                    }
                } else if (*p == '"') {
                    const char* q = ++p;
                    while (p < e && *p != '"')
                        ++p;
                    prop.type = 'S';
                    prop.text = QByteArray(q, p - q);
                    if (p < e)
                        ++p;
                } else {
                    const char* q = p;
                    while (p < e && *p != ',' && *p != '\n' && *p != '{' && *p != '\r' && *p != ' ' && *p != '\t')
                        ++p;
                    const QByteArray w(q, p - q);
                    bool ok = false;
                    const double v = w.toDouble(&ok);
                    if (ok) {
                        prop.type = 'D';
                        prop.number = v;
                    } else {
                        prop.type = 'S';
                        prop.text = w;
                    }
                }
                n.props.push_back(std::move(prop));
            }
            // Arrays de 6.x («Vertices: 1,2,3,...» en varias líneas): ya quedaron como números
            // sueltos; se juntan en uno.
            if (n.props.size() > 1 && std::all_of(n.props.begin(), n.props.end(), [](const FbxProp& q) { return q.type == 'D'; })
                && (n.name == "Vertices" || n.name == "PolygonVertexIndex" || n.name == "Normals" || n.name == "UV"
                    || n.name == "UVIndex" || n.name == "NormalsIndex" || n.name == "Materials")) {
                FbxProp a;
                a.type = 'd';
                for (const FbxProp& q : n.props)
                    a.array.push_back(q.number);
                n.props = {a};
            } else if (n.props.size() == 1 && n.props[0].type == 'D'
                       && (n.name == "Materials" || n.name == "UVIndex" || n.name == "NormalsIndex")) {
                FbxProp a;
                a.type = 'd';
                a.array.push_back(n.props[0].number);
                n.props = {a};
            }
            out.push_back(std::move(n));
        }
    }
};

QString fbxKey(const FbxProp& p)
{
    return p.type == 'S' || p.type == 'R' ? QString::fromUtf8(p.text) : QString::number(qint64(p.number));
}

// Los Properties70 (o Properties60) de un objeto: nombre → los números del final.
QHash<QByteArray, std::vector<double>> fbxProperties(const FbxNode& n)
{
    QHash<QByteArray, std::vector<double>> out;
    for (const char* list : {"Properties70", "Properties60"})
        if (const FbxNode* props = n.child(list))
            for (const FbxNode& p : props->children) {
                if (p.props.empty())
                    continue;
                std::vector<double> values;
                for (const FbxProp& q : p.props)
                    if (q.isNumber())
                        values.push_back(q.number);
                out.insert(p.props[0].text, values);
            }
    return out;
}

QMatrix4x4 fbxRotation(const std::vector<double>& r)
{
    QMatrix4x4 m;
    if (r.size() >= 3) {
        m.rotate(float(r[2]), 0, 0, 1);
        m.rotate(float(r[1]), 0, 1, 0);
        m.rotate(float(r[0]), 1, 0, 0);
    }
    return m;
}

std::shared_ptr<Model> loadFbx(const QByteArray& data, const std::function<QByteArray(const QString&)>& companion, QString* error)
{
    std::vector<FbxNode> top;
    if (data.startsWith("Kaydara FBX Binary")) {
        if (data.size() < 27) {
            *error = QObject::tr("El archivo FBX está incompleto.");
            return {};
        }
        const quint32 version = qFromLittleEndian<quint32>(reinterpret_cast<const uchar*>(data.constData()) + 23);
        FbxBinary b{reinterpret_cast<const uchar*>(data.constData()), data.size(), version >= 7500};
        qsizetype pos = 27;
        while (pos < data.size()) {
            FbxNode n;
            if (!b.node(pos, n, 0))
                break;
            top.push_back(std::move(n));
        }
    } else {
        FbxAscii a{data.constData(), data.constData() + data.size()};
        a.nodes(top, false, 0);
    }
    const FbxNode* objects = nullptr;
    const FbxNode* connections = nullptr;
    const FbxNode* settings = nullptr;
    for (const FbxNode& n : top) {
        if (n.name == "Objects")
            objects = &n;
        else if (n.name == "Connections")
            connections = &n;
        else if (n.name == "GlobalSettings")
            settings = &n;
    }
    if (!objects) {
        *error = QObject::tr("No es un archivo FBX que Kaint entienda.");
        return {};
    }
    // Los objetos por su identificador (7.x: un número; 6.x: el nombre).
    QHash<QString, const FbxNode*> byId;
    for (const FbxNode& o : objects->children)
        if (!o.props.empty())
            byId.insert(fbxKey(o.props[0]), &o);
    // Conexiones hijo → padre (en orden: el de los materiales importa).
    std::vector<std::pair<QString, QString>> links;
    if (connections)
        for (const FbxNode& c : connections->children)
            if (c.props.size() >= 3)
                links.emplace_back(fbxKey(c.props[1]), fbxKey(c.props[2]));
    auto parentsOf = [&](const QString& id, const char* kind) {
        QStringList out;
        for (const auto& [child, parent] : links)
            if (child == id && byId.contains(parent) && byId.value(parent)->name == kind)
                out << parent;
        return out;
    };
    auto childrenOf = [&](const QString& id, const char* kind) {
        QStringList out;
        for (const auto& [child, parent] : links)
            if (parent == id && byId.contains(child) && byId.value(child)->name == kind)
                out << child;
        return out;
    };
    // La transformación de un Model, con las de sus padres.
    std::function<QMatrix4x4(const QString&, int)> world = [&](const QString& id, int depth) -> QMatrix4x4 {
        const FbxNode* n = byId.value(id);
        if (!n || depth > 64)
            return {};
        const auto props = fbxProperties(*n);
        QMatrix4x4 m;
        const auto t = props.value("Lcl Translation"), s = props.value("Lcl Scaling");
        if (t.size() >= 3)
            m.translate(float(t[0]), float(t[1]), float(t[2]));
        m *= fbxRotation(props.value("PreRotation"));
        m *= fbxRotation(props.value("Lcl Rotation"));
        if (s.size() >= 3)
            m.scale(float(s[0]), float(s[1]), float(s[2]));
        const QStringList parents = parentsOf(id, "Model");
        return parents.isEmpty() ? m : world(parents.first(), depth + 1) * m;
    };
    QHash<QString, int> materialIndex;
    auto model = std::make_shared<Model>();
    auto material = [&](const QString& id) -> int {
        if (materialIndex.contains(id))
            return materialIndex.value(id);
        const FbxNode* n = byId.value(id);
        Material mat;
        if (n) {
            mat.name = n->props.size() > 1 ? QString::fromUtf8(n->props[1].text).section(QChar(0), 0, 0) : QString();
            const auto props = fbxProperties(*n);
            auto c = props.value("DiffuseColor");
            if (c.size() < 3)
                c = props.value("Diffuse");
            if (c.size() >= 3)
                mat.color.setRgbF(std::clamp(c[0], 0.0, 1.0), std::clamp(c[1], 0.0, 1.0), std::clamp(c[2], 0.0, 1.0));
            const auto opacity = props.value("Opacity");
            if (!opacity.empty() && opacity[0] > 0)
                mat.color.setAlphaF(std::clamp(opacity[0], 0.0, 1.0));
            // La textura difusa (la primera que tenga): incrustada (Video) o junto al archivo.
            for (const QString& tex : childrenOf(id, "Texture")) {
                const FbxNode* t = byId.value(tex);
                QByteArray bytes;
                for (const QString& video : childrenOf(tex, "Video"))
                    if (bytes.isEmpty())
                        bytes = byId.value(video)->text("Content");
                QString file = QString::fromUtf8(t->text("RelativeFilename"));
                if (bytes.isEmpty() && !file.isEmpty())
                    bytes = fetch(companion, file);
                if (bytes.isEmpty()) {
                    const QString full = QString::fromUtf8(t->text("FileName"));
                    bytes = fetch(companion, full);
                    if (file.isEmpty())
                        file = full;
                }
                mat.texture = decodeImage(bytes);
                if (!mat.texture.isNull())
                    break;
                if (!file.isEmpty())
                    model->warnings << QObject::tr("No se encontró la textura «%1».").arg(file.section(QLatin1Char('/'), -1).section(QLatin1Char('\\'), -1));
            }
        }
        const int k = int(model->materials.size());
        model->materials.push_back(mat);
        materialIndex.insert(id, k);
        return k;
    };
    // Una malla: Geometry (7.x) o un Model con los vértices dentro (6.x).
    auto addMesh = [&](const FbxNode& g, const QString& modelId, const QMatrix4x4& m) {
        const std::vector<double>* verts = g.array("Vertices");
        const std::vector<double>* poly = g.array("PolygonVertexIndex");
        if (!verts || !poly || verts->size() < 9)
            return;
        // Geometric*: solo de esta malla, no de los hijos.
        QMatrix4x4 geo = m;
        if (byId.contains(modelId)) {
            const auto props = fbxProperties(*byId.value(modelId));
            const auto gt = props.value("GeometricTranslation"), gs = props.value("GeometricScaling");
            if (gt.size() >= 3)
                geo.translate(float(gt[0]), float(gt[1]), float(gt[2]));
            geo *= fbxRotation(props.value("GeometricRotation"));
            if (gs.size() >= 3)
                geo.scale(float(gs[0]), float(gs[1]), float(gs[2]));
        }
        struct Element {
            const std::vector<double>* data = nullptr;
            const std::vector<double>* index = nullptr;
            QByteArray mapping;
            bool indexed = false;
        };
        auto element = [&](const char* layer, const char* dataName, const char* indexName) {
            Element el;
            const FbxNode* n = g.child(layer);
            if (!n)
                return el;
            el.data = n->array(dataName);
            el.index = n->array(indexName);
            el.mapping = n->text("MappingInformationType");
            el.indexed = n->text("ReferenceInformationType") == "IndexToDirect" || n->text("ReferenceInformationType") == "Index";
            return el;
        };
        const Element normals = element("LayerElementNormal", "Normals", "NormalsIndex");
        const Element uvs = element("LayerElementUV", "UV", "UVIndex");
        const Element mats = element("LayerElementMaterial", "Materials", "MaterialsIndex");
        // Los materiales de la malla, en el orden de las conexiones con su Model.
        std::vector<int> localMaterials;
        for (const QString& mid : childrenOf(modelId, "Material"))
            localMaterials.push_back(material(mid));
        auto pick = [](const Element& el, qsizetype corner, qsizetype vertex, qsizetype polygon, int comps, double* out) {
            if (!el.data)
                return false;
            qsizetype k = el.mapping == "ByPolygonVertex" ? corner
                          : el.mapping == "ByPolygon"     ? polygon
                          : el.mapping == "AllSame"       ? 0
                                                          : vertex;
            if (el.indexed && el.index) {
                if (k < 0 || k >= qsizetype(el.index->size()))
                    return false;
                k = qsizetype((*el.index)[k]);
            }
            if (k < 0 || (k + 1) * comps > qsizetype(el.data->size()))
                return false;
            for (int c = 0; c < comps; ++c)
                out[c] = (*el.data)[k * comps + c];
            return true;
        };
        const qsizetype vcount = qsizetype(verts->size() / 3);
        std::vector<Vertex> face;
        qsizetype polygon = 0;
        for (qsizetype corner = 0; corner < qsizetype(poly->size()); ++corner) {
            const qint64 raw = qint64((*poly)[corner]);
            const bool last = raw < 0;
            const qsizetype v = last ? qsizetype(~raw) : qsizetype(raw);
            if (v >= 0 && v < vcount) {
                Vertex vx;
                vx.pos = geo.map(QVector3D(float((*verts)[v * 3]), float((*verts)[v * 3 + 1]), float((*verts)[v * 3 + 2])));
                double n[3], t[2];
                if (pick(normals, corner, v, polygon, 3, n))
                    vx.normal = geo.mapVector(QVector3D(float(n[0]), float(n[1]), float(n[2]))).normalized();
                if (pick(uvs, corner, v, polygon, 2, t))
                    vx.uv = QVector2D(float(t[0]), float(1.0 - t[1]));
                face.push_back(vx);
            }
            if (last) {
                double mi = 0;
                int mat = -1;
                if (pick(mats, corner, v, polygon, 1, &mi) && mi >= 0 && mi < double(localMaterials.size()))
                    mat = localMaterials[size_t(mi)];
                else if (!localMaterials.empty())
                    mat = localMaterials.front();
                for (size_t k = 2; k < face.size(); ++k)
                    addTriangle(*model, face[0], face[k - 1], face[k], mat);
                face.clear();
                ++polygon;
            }
        }
    };
    // El eje vertical del archivo (algunos programas usan Z hacia arriba).
    QMatrix4x4 up;
    if (settings) {
        const auto props = fbxProperties(*settings);
        const auto axis = props.value("UpAxis"), sign = props.value("UpAxisSign");
        if (!axis.empty() && int(axis[0]) == 2)
            up.rotate(-90.0f * float(sign.empty() || sign[0] >= 0 ? 1 : -1), 1, 0, 0);
        else if (!axis.empty() && int(axis[0]) == 0)
            up.rotate(90.0f, 0, 0, 1);
    }
    for (const FbxNode& o : objects->children) {
        if (o.props.empty())
            continue;
        const QString id = fbxKey(o.props[0]);
        if (o.name == "Geometry") {
            const QStringList owners = parentsOf(id, "Model");
            if (owners.isEmpty())
                addMesh(o, QString(), up);
            for (const QString& owner : owners)
                addMesh(o, owner, up * world(owner, 0));
        } else if (o.name == "Model" && o.child("Vertices")) {
            addMesh(o, id, up * world(id, 0));
        }
    }
    return model;
}

// --- COLLADA (.dae) -----------------------------------------------------------------------------
//
// XML que se enlaza por id («#algo») por todo el archivo: se lee entero a un árbol pequeño y se
// busca en él. Mallas en triángulos, polígonos (polylist, polygons), tiras y abanicos; normales y
// coordenadas UV; materiales con su color o su textura (la imagen, por su ruta relativa); la
// colocación de cada nodo (matrix, translate, rotate, scale, lookat); el eje vertical (up_axis) y
// la unidad. Los modelos con esqueleto (instance_controller, como los que exporta Blender o los de
// The Models Resource) se ven en la pose de la escena, con sus pesos; las animaciones, no.

struct DaeNode {
    QString name; // sin el prefijo del espacio de nombres
    std::vector<std::pair<QString, QString>> attrs;
    QByteArray text;
    std::vector<std::unique_ptr<DaeNode>> children;
    DaeNode* parent = nullptr;

    QString attr(const char* key) const
    {
        for (const auto& [k, v] : attrs)
            if (k == QLatin1String(key))
                return v;
        return {};
    }
    const DaeNode* child(const char* n) const
    {
        for (const auto& c : children)
            if (c->name == QLatin1String(n))
                return c.get();
        return nullptr;
    }
    std::vector<const DaeNode*> all(const char* n) const
    {
        std::vector<const DaeNode*> out;
        for (const auto& c : children)
            if (c->name == QLatin1String(n))
                out.push_back(c.get());
        return out;
    }
    QString trimmed() const { return QString::fromUtf8(text).trimmed(); }
};

std::unique_ptr<DaeNode> parseDae(const QByteArray& data, QString* error)
{
    QXmlStreamReader xml(data);
    auto root = std::make_unique<DaeNode>();
    DaeNode* cur = root.get();
    while (!xml.atEnd()) {
        switch (xml.readNext()) {
        case QXmlStreamReader::StartElement: {
            auto n = std::make_unique<DaeNode>();
            n->name = xml.name().toString();
            const QXmlStreamAttributes attributes = xml.attributes();
            n->attrs.reserve(size_t(attributes.size()));
            for (const QXmlStreamAttribute& a : attributes)
                n->attrs.emplace_back(a.name().toString(), a.value().toString());
            n->parent = cur;
            DaeNode* raw = n.get();
            cur->children.push_back(std::move(n));
            cur = raw;
            break;
        }
        case QXmlStreamReader::EndElement:
            if (cur->parent)
                cur = cur->parent;
            break;
        case QXmlStreamReader::Characters:
            // (Todo, también los espacios: un número largo puede llegar partido en dos trozos.)
            if (cur != root.get())
                cur->text += xml.text().toUtf8();
            break;
        default:
            break;
        }
    }
    if (xml.hasError()) {
        *error = QObject::tr("El archivo COLLADA está dañado (línea %1: %2).").arg(xml.lineNumber()).arg(xml.errorString());
        return {};
    }
    return root;
}

std::vector<float> daeFloats(const QByteArray& t)
{
    std::vector<float> out;
    out.reserve(size_t(t.size() / 6));
    const char* p = t.constData();
    const char* e = p + t.size();
    while (p < e) {
        while (p < e && std::isspace(static_cast<unsigned char>(*p)))
            ++p;
        if (p >= e)
            break;
        double v = 0;
        const char* q = parseNumber(p, e, &v);
        if (q == p) {
            // NaN, INF... o algo que no es un número: cuenta como 0 y se salta.
            while (q < e && !std::isspace(static_cast<unsigned char>(*q)))
                ++q;
            v = 0;
        }
        out.push_back(float(v));
        p = q;
    }
    return out;
}

std::vector<int> daeInts(const QByteArray& t)
{
    std::vector<int> out;
    out.reserve(size_t(t.size() / 3));
    const char* p = t.constData();
    const char* e = p + t.size();
    while (p < e) {
        while (p < e && std::isspace(static_cast<unsigned char>(*p)))
            ++p;
        if (p >= e)
            break;
        bool negative = false;
        if (*p == '-' || *p == '+')
            negative = *p++ == '-';
        long v = 0;
        const char* start = p;
        while (p < e && *p >= '0' && *p <= '9')
            v = v * 10 + (*p++ - '0');
        if (p == start) {
            while (p < e && !std::isspace(static_cast<unsigned char>(*p)))
                ++p;
            continue;
        }
        out.push_back(int(negative ? -v : v));
    }
    return out;
}

QString daeRef(const QString& url)
{
    return url.startsWith(QLatin1Char('#')) ? url.mid(1) : url;
}

// La normal con la matriz del vértice (la inversa traspuesta de su parte 3×3).
QVector3D normalTransform(const QMatrix4x4& m, const QVector3D& n)
{
    const QMatrix3x3 nm = m.normalMatrix();
    const float* d = nm.constData(); // por columnas
    const QVector3D r(d[0] * n.x() + d[3] * n.y() + d[6] * n.z(), d[1] * n.x() + d[4] * n.y() + d[7] * n.z(),
                      d[2] * n.x() + d[5] * n.y() + d[8] * n.z());
    return r.isNull() ? QVector3D() : r.normalized();
}

// Una matriz de COLLADA: 16 números por filas (como espera QMatrix4x4).
QMatrix4x4 daeMatrix(const float* v)
{
    return QMatrix4x4(v);
}

std::shared_ptr<Model> loadDae(const QByteArray& data, const std::function<QByteArray(const QString&)>& companion, QString* error)
{
    const std::unique_ptr<DaeNode> doc = parseDae(data, error);
    if (!doc)
        return {};
    const DaeNode* collada = doc->child("COLLADA");
    if (!collada) {
        *error = QObject::tr("No es un archivo COLLADA.");
        return {};
    }
    // Todo lo que tiene id, para seguir los «#algo».
    QHash<QString, const DaeNode*> ids;
    {
        std::vector<const DaeNode*> stack{collada};
        while (!stack.empty()) {
            const DaeNode* n = stack.back();
            stack.pop_back();
            const QString id = n->attr("id");
            if (!id.isEmpty() && !ids.contains(id))
                ids.insert(id, n);
            for (const auto& c : n->children)
                stack.push_back(c.get());
        }
    }
    auto byRef = [&](const QString& url) -> const DaeNode* { return ids.value(daeRef(url)); };

    auto model = std::make_shared<Model>();

    // El eje vertical y la unidad del archivo: Kaint usa Y hacia arriba.
    QMatrix4x4 up;
    bool blender = false;
    if (const DaeNode* asset = collada->child("asset")) {
        if (const DaeNode* contributor = asset->child("contributor"))
            if (const DaeNode* tool = contributor->child("authoring_tool"))
                blender = tool->trimmed().contains(QLatin1String("Blender"), Qt::CaseInsensitive);
        if (const DaeNode* axis = asset->child("up_axis")) {
            const QString a = axis->trimmed().toUpper();
            if (a == QLatin1String("Z_UP"))
                up.rotate(-90.0f, 1, 0, 0);
            else if (a == QLatin1String("X_UP"))
                up.rotate(90.0f, 0, 0, 1);
        }
        if (const DaeNode* unit = asset->child("unit")) {
            bool ok = false;
            const double meter = unit->attr("meter").toDouble(&ok);
            if (ok && meter > 0 && std::isfinite(meter))
                up.scale(float(meter));
        }
    }

    // Los datos (<source>): números con su accessor (cuántos por elemento).
    struct Source {
        std::vector<float> data;
        int stride = 1;
        int offset = 0;
        int count = 0;
        float at(int index, int k) const
        {
            const size_t i = size_t(offset) + size_t(index) * size_t(stride) + size_t(k);
            return index >= 0 && k < stride && i < data.size() ? data[i] : 0.0f;
        }
        int size() const { return stride > 0 ? int((data.size() - std::min(data.size(), size_t(offset))) / size_t(stride)) : 0; }
    };
    QHash<QString, std::shared_ptr<Source>> sources;
    auto source = [&](const QString& url) -> std::shared_ptr<Source> {
        const QString id = daeRef(url);
        if (auto it = sources.constFind(id); it != sources.constEnd())
            return *it;
        auto s = std::make_shared<Source>();
        if (const DaeNode* n = ids.value(id)) {
            if (const DaeNode* fa = n->child("float_array"))
                s->data = daeFloats(fa->text);
            else if (const DaeNode* ia = n->child("int_array"))
                for (int v : daeInts(ia->text))
                    s->data.push_back(float(v));
            if (const DaeNode* tc = n->child("technique_common"))
                if (const DaeNode* acc = tc->child("accessor")) {
                    s->stride = std::max(1, acc->attr("stride").toInt());
                    s->offset = std::max(0, acc->attr("offset").toInt());
                    s->count = acc->attr("count").toInt();
                }
        }
        sources.insert(id, s);
        return s;
    };
    auto names = [&](const QString& url) -> QStringList {
        const DaeNode* n = byRef(url);
        const DaeNode* na = n ? n->child("Name_array") : nullptr;
        if (!na)
            na = n ? n->child("IDREF_array") : nullptr;
        return na ? na->trimmed().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts) : QStringList();
    };

    // --- Mallas -------------------------------------------------------------------------------
    struct Corner {
        int pos = -1;
        QVector3D normal;
        QVector2D uv;
    };
    struct Group {
        QString material; // el símbolo (lo enlaza bind_material)
        std::vector<Corner> corners; // de tres en tres
    };
    struct Mesh {
        std::shared_ptr<Source> positions;
        std::vector<Group> groups;
    };
    QHash<QString, std::shared_ptr<Mesh>> meshes;
    auto meshFor = [&](const QString& url) -> std::shared_ptr<Mesh> {
        const QString id = daeRef(url);
        if (auto it = meshes.constFind(id); it != meshes.constEnd())
            return *it;
        auto mesh = std::make_shared<Mesh>();
        meshes.insert(id, mesh);
        const DaeNode* geometry = ids.value(id);
        const DaeNode* m = geometry ? geometry->child("mesh") : nullptr;
        if (!m)
            return mesh; // (convex_mesh, spline, brep: no se dibujan)
        // <vertices>: la posición (y a veces la normal y la UV) por el índice VERTEX.
        const DaeNode* vertices = m->child("vertices");
        std::shared_ptr<Source> vNormal, vUv;
        if (vertices)
            for (const DaeNode* in : vertices->all("input")) {
                const QString sem = in->attr("semantic");
                if (sem == QLatin1String("POSITION"))
                    mesh->positions = source(in->attr("source"));
                else if (sem == QLatin1String("NORMAL"))
                    vNormal = source(in->attr("source"));
                else if (sem == QLatin1String("TEXCOORD") && !vUv)
                    vUv = source(in->attr("source"));
            }
        if (!mesh->positions)
            return mesh;
        for (const auto& c : m->children) {
            const QString kind = c->name;
            const bool triangles = kind == QLatin1String("triangles");
            const bool polylist = kind == QLatin1String("polylist");
            const bool polygons = kind == QLatin1String("polygons");
            const bool strips = kind == QLatin1String("tristrips");
            const bool fans = kind == QLatin1String("trifans");
            if (!triangles && !polylist && !polygons && !strips && !fans)
                continue; // (lines, linestrips: sin superficie)
            int stride = 1, vOffset = -1, nOffset = -1, tOffset = -1, tSet = std::numeric_limits<int>::max();
            std::shared_ptr<Source> normals = vNormal, uvs = vUv;
            for (const DaeNode* in : c->all("input")) {
                const int off = in->attr("offset").toInt();
                stride = std::max(stride, off + 1);
                const QString sem = in->attr("semantic");
                if (sem == QLatin1String("VERTEX")) {
                    vOffset = off;
                } else if (sem == QLatin1String("NORMAL")) {
                    nOffset = off;
                    normals = source(in->attr("source"));
                } else if (sem == QLatin1String("TEXCOORD")) {
                    // La primera colección de UV (set 0, o la de número más bajo).
                    const int set = in->attr("set").isEmpty() ? 0 : in->attr("set").toInt();
                    if (set < tSet) {
                        tSet = set;
                        tOffset = off;
                        uvs = source(in->attr("source"));
                    }
                }
            }
            if (vOffset < 0)
                continue;
            Group g;
            g.material = c->attr("material");
            auto corner = [&](const std::vector<int>& p, size_t i) {
                Corner k;
                const size_t base = i * size_t(stride);
                if (base + size_t(stride) > p.size())
                    return k;
                const int vi = p[base + size_t(vOffset)];
                k.pos = vi >= 0 && vi < mesh->positions->size() ? vi : -1;
                const int ni = nOffset >= 0 ? p[base + size_t(nOffset)] : vi;
                if (normals && (nOffset >= 0 || vNormal))
                    k.normal = QVector3D(normals->at(ni, 0), normals->at(ni, 1), normals->at(ni, 2));
                const int ti = tOffset >= 0 ? p[base + size_t(tOffset)] : vi;
                if (uvs && (tOffset >= 0 || vUv))
                    k.uv = QVector2D(uvs->at(ti, 0), 1.0f - uvs->at(ti, 1)); // en la imagen, de arriba abajo
                return k;
            };
            auto push = [&](const Corner& a, const Corner& b, const Corner& d) {
                if (a.pos < 0 || b.pos < 0 || d.pos < 0)
                    return;
                g.corners.push_back(a);
                g.corners.push_back(b);
                g.corners.push_back(d);
            };
            auto fan = [&](const std::vector<int>& p, size_t first, size_t n) {
                if (n < 3)
                    return;
                const Corner a = corner(p, first);
                Corner prev = corner(p, first + 1);
                for (size_t k = 2; k < n; ++k) {
                    const Corner cur = corner(p, first + k);
                    push(a, prev, cur);
                    prev = cur;
                }
            };
            if (triangles) {
                for (const DaeNode* pn : c->all("p")) {
                    const std::vector<int> p = daeInts(pn->text);
                    const size_t n = p.size() / size_t(stride);
                    for (size_t i = 0; i + 2 < n; i += 3)
                        push(corner(p, i), corner(p, i + 1), corner(p, i + 2));
                }
            } else if (polylist) {
                const DaeNode* vc = c->child("vcount");
                const DaeNode* pn = c->child("p");
                if (!pn)
                    continue;
                const std::vector<int> p = daeInts(pn->text);
                const std::vector<int> counts = vc ? daeInts(vc->text) : std::vector<int>();
                size_t at = 0;
                for (int n : counts) {
                    if (n <= 0)
                        continue;
                    fan(p, at, size_t(n));
                    at += size_t(n);
                }
            } else if (polygons) {
                // Cada <p>, un polígono; <ph> trae el contorno en su <p> (los agujeros, <h>, no).
                std::vector<const DaeNode*> parts = c->all("p");
                for (const DaeNode* ph : c->all("ph"))
                    if (const DaeNode* pp = ph->child("p"))
                        parts.push_back(pp);
                for (const DaeNode* pn : parts) {
                    const std::vector<int> p = daeInts(pn->text);
                    fan(p, 0, p.size() / size_t(stride));
                }
            } else if (strips) {
                for (const DaeNode* pn : c->all("p")) {
                    const std::vector<int> p = daeInts(pn->text);
                    const size_t n = p.size() / size_t(stride);
                    for (size_t k = 2; k < n; ++k) {
                        if (k % 2 == 0)
                            push(corner(p, k - 2), corner(p, k - 1), corner(p, k));
                        else
                            push(corner(p, k - 1), corner(p, k - 2), corner(p, k));
                    }
                }
            } else if (fans) {
                for (const DaeNode* pn : c->all("p")) {
                    const std::vector<int> p = daeInts(pn->text);
                    fan(p, 0, p.size() / size_t(stride));
                }
            }
            if (!g.corners.empty())
                mesh->groups.push_back(std::move(g));
        }
        return mesh;
    };

    // --- Materiales ---------------------------------------------------------------------------
    QHash<QString, int> materialIndex; // por id de <material>
    QHash<QString, QImage> images;     // por ruta, para no leer dos veces la misma textura
    QSet<QString> missing;
    auto imagePath = [&](const DaeNode* image) -> QString {
        if (!image)
            return {};
        const DaeNode* init = image->child("init_from");
        if (!init)
            return {};
        QString path = init->trimmed();
        if (const DaeNode* ref = init->child("ref")) // COLLADA 1.5
            path = ref->trimmed();
        if (path.startsWith(QLatin1String("file:"), Qt::CaseInsensitive)) {
            const QUrl url(path);
            path = url.isLocalFile() ? url.toLocalFile() : url.path();
            // («file:///C:/...» se queda en «/C:/...»: sin la barra de delante.)
            if (path.size() > 2 && path[0] == QLatin1Char('/') && path[2] == QLatin1Char(':'))
                path = path.mid(1);
        }
        return path;
    };
    // De «texture="algo"» a la imagen: el sampler2D y su surface (1.4), o la imagen directamente.
    auto textureImage = [&](const DaeNode* effect, const QString& tex) -> const DaeNode* {
        auto findParam = [&](const QString& sid) -> const DaeNode* {
            std::vector<const DaeNode*> stack{effect};
            while (!stack.empty()) {
                const DaeNode* n = stack.back();
                stack.pop_back();
                if (n->name == QLatin1String("newparam") && n->attr("sid") == sid)
                    return n;
                for (const auto& c : n->children)
                    stack.push_back(c.get());
            }
            return nullptr;
        };
        if (const DaeNode* param = findParam(tex)) {
            if (const DaeNode* sampler = param->child("sampler2D")) {
                if (const DaeNode* inst = sampler->child("instance_image")) // 1.5
                    return byRef(inst->attr("url"));
                if (const DaeNode* src = sampler->child("source"))
                    if (const DaeNode* surfaceParam = findParam(src->trimmed()))
                        if (const DaeNode* surface = surfaceParam->child("surface"))
                            if (const DaeNode* init = surface->child("init_from"))
                                return ids.value(init->trimmed());
            }
            if (const DaeNode* surface = param->child("surface"))
                if (const DaeNode* init = surface->child("init_from"))
                    return ids.value(init->trimmed());
        }
        return ids.value(tex);
    };
    auto color = [](const DaeNode* c) -> QColor {
        const std::vector<float> v = c ? daeFloats(c->text) : std::vector<float>();
        if (v.size() < 3)
            return {};
        auto ch = [](float x) { return std::clamp(x, 0.0f, 1.0f); };
        return QColor::fromRgbF(ch(v[0]), ch(v[1]), ch(v[2]), v.size() > 3 ? ch(v[3]) : 1.0f);
    };
    auto material = [&](const QString& materialId) -> int {
        if (materialId.isEmpty())
            return -1;
        if (auto it = materialIndex.constFind(materialId); it != materialIndex.constEnd())
            return *it;
        Material mat;
        const DaeNode* node = ids.value(materialId);
        mat.name = node && !node->attr("name").isEmpty() ? node->attr("name") : materialId;
        const DaeNode* effect = nullptr;
        if (node)
            if (const DaeNode* ie = node->child("instance_effect"))
                effect = byRef(ie->attr("url"));
        const DaeNode* profile = effect ? effect->child("profile_COMMON") : nullptr;
        const DaeNode* technique = profile ? profile->child("technique") : nullptr;
        const DaeNode* shading = nullptr;
        if (technique)
            for (const char* kind : {"phong", "blinn", "lambert", "constant"})
                if ((shading = technique->child(kind)))
                    break;
        if (shading) {
            const DaeNode* diffuse = shading->child("diffuse");
            if (!diffuse)
                diffuse = shading->child("emission"); // (constant)
            if (diffuse) {
                if (const DaeNode* c = diffuse->child("color"); c && color(c).isValid())
                    mat.color = color(c);
                if (const DaeNode* t = diffuse->child("texture")) {
                    const QString path = imagePath(textureImage(effect, t->attr("texture")));
                    if (!path.isEmpty()) {
                        auto it = images.constFind(path);
                        if (it == images.constEnd())
                            it = images.insert(path, decodeImage(fetch(companion, path)));
                        mat.texture = *it;
                        if (mat.texture.isNull())
                            missing.insert(path.section(QLatin1Char('/'), -1).section(QLatin1Char('\\'), -1));
                    }
                }
            }
            if (shading->name != QLatin1String("lambert") && shading->name != QLatin1String("constant")) {
                const QColor spec = color(shading->child("specular") ? shading->child("specular")->child("color") : nullptr);
                if (spec.isValid())
                    mat.specular = float(std::max({spec.redF(), spec.greenF(), spec.blueF()})) * 0.6f;
                if (const DaeNode* sh = shading->child("shininess"))
                    if (const DaeNode* f = sh->child("float")) {
                        const std::vector<float> v = daeFloats(f->text);
                        if (!v.empty() && v[0] > 0)
                            mat.shininess = std::clamp(v[0] <= 1.0f ? v[0] * 128.0f : v[0], 2.0f, 256.0f);
                    }
            }
        }
        const int index = int(model->materials.size());
        model->materials.push_back(mat);
        materialIndex.insert(materialId, index);
        return index;
    };

    // --- Esqueletos (instance_controller) -----------------------------------------------------
    struct Skin {
        QString geometry;
        QMatrix4x4 bindShape;
        QStringList joints;
        std::vector<QMatrix4x4> inverseBind;
        std::vector<std::vector<std::pair<int, float>>> weights; // por vértice (índice de posición)
    };
    auto readSkin = [&](const DaeNode* controller) -> std::optional<Skin> {
        const DaeNode* skin = controller ? controller->child("skin") : nullptr;
        if (!skin) {
            // (morph: la malla de base.)
            if (const DaeNode* morph = controller ? controller->child("morph") : nullptr) {
                Skin s;
                s.geometry = daeRef(morph->attr("source"));
                return s;
            }
            return std::nullopt;
        }
        Skin s;
        s.geometry = daeRef(skin->attr("source"));
        if (const DaeNode* bsm = skin->child("bind_shape_matrix")) {
            const std::vector<float> v = daeFloats(bsm->text);
            if (v.size() >= 16)
                s.bindShape = daeMatrix(v.data());
        }
        if (const DaeNode* joints = skin->child("joints"))
            for (const DaeNode* in : joints->all("input")) {
                const QString sem = in->attr("semantic");
                if (sem == QLatin1String("JOINT")) {
                    s.joints = names(in->attr("source"));
                } else if (sem == QLatin1String("INV_BIND_MATRIX")) {
                    const auto src = source(in->attr("source"));
                    for (size_t i = 0; i + 16 <= src->data.size(); i += 16)
                        s.inverseBind.push_back(daeMatrix(src->data.data() + i));
                }
            }
        if (const DaeNode* vw = skin->child("vertex_weights")) {
            int stride = 1, jOffset = -1, wOffset = -1;
            std::shared_ptr<Source> weights;
            for (const DaeNode* in : vw->all("input")) {
                const int off = in->attr("offset").toInt();
                stride = std::max(stride, off + 1);
                if (in->attr("semantic") == QLatin1String("JOINT"))
                    jOffset = off;
                else if (in->attr("semantic") == QLatin1String("WEIGHT")) {
                    wOffset = off;
                    weights = source(in->attr("source"));
                }
            }
            const std::vector<int> counts = vw->child("vcount") ? daeInts(vw->child("vcount")->text) : std::vector<int>();
            const std::vector<int> v = vw->child("v") ? daeInts(vw->child("v")->text) : std::vector<int>();
            if (jOffset >= 0 && wOffset >= 0 && weights) {
                s.weights.resize(counts.size());
                size_t at = 0;
                for (size_t i = 0; i < counts.size(); ++i)
                    for (int k = 0; k < counts[i] && at + size_t(stride) <= v.size(); ++k, at += size_t(stride))
                        s.weights[i].emplace_back(v[at + size_t(jOffset)], weights->at(v[at + size_t(wOffset)], 0));
            }
        }
        return s;
    };

    // --- La escena ----------------------------------------------------------------------------
    // Primero se recorren los nodos (con su colocación en el mundo) para tener los de los huesos;
    // después, lo que se dibuja.
    struct Placed {
        const DaeNode* node;
        QMatrix4x4 world;
    };
    std::vector<Placed> placed;
    QHash<const DaeNode*, QMatrix4x4> worldOf;
    std::function<void(const DaeNode*, const QMatrix4x4&, int)> visit = [&](const DaeNode* node, const QMatrix4x4& parent, int depth) {
        if (depth > 64)
            return; // (instance_node que se llaman a sí mismos)
        QMatrix4x4 local;
        for (const auto& t : node->children) {
            const std::vector<float> v = (t->name == QLatin1String("matrix") || t->name == QLatin1String("translate")
                                          || t->name == QLatin1String("rotate") || t->name == QLatin1String("scale")
                                          || t->name == QLatin1String("lookat"))
                                             ? daeFloats(t->text)
                                             : std::vector<float>();
            if (t->name == QLatin1String("matrix") && v.size() >= 16) {
                local *= daeMatrix(v.data());
            } else if (t->name == QLatin1String("translate") && v.size() >= 3) {
                local.translate(v[0], v[1], v[2]);
            } else if (t->name == QLatin1String("rotate") && v.size() >= 4) {
                local.rotate(v[3], v[0], v[1], v[2]);
            } else if (t->name == QLatin1String("scale") && v.size() >= 3) {
                local.scale(v[0], v[1], v[2]);
            } else if (t->name == QLatin1String("lookat") && v.size() >= 9) {
                QMatrix4x4 look;
                look.lookAt(QVector3D(v[0], v[1], v[2]), QVector3D(v[3], v[4], v[5]), QVector3D(v[6], v[7], v[8]));
                local *= look.inverted();
            }
        }
        const QMatrix4x4 world = parent * local;
        worldOf.insert(node, world);
        placed.push_back({node, world});
        for (const auto& c : node->children) {
            if (c->name == QLatin1String("node")) {
                visit(c.get(), world, depth + 1);
            } else if (c->name == QLatin1String("instance_node")) {
                if (const DaeNode* other = byRef(c->attr("url")))
                    visit(other, world, depth + 1);
            }
        }
    };
    const DaeNode* sceneNode = nullptr;
    if (const DaeNode* scene = collada->child("scene"))
        if (const DaeNode* ivs = scene->child("instance_visual_scene"))
            sceneNode = byRef(ivs->attr("url"));
    if (!sceneNode)
        if (const DaeNode* lib = collada->child("library_visual_scenes"))
            sceneNode = lib->child("visual_scene");
    if (sceneNode)
        for (const DaeNode* n : sceneNode->all("node"))
            visit(n, QMatrix4x4(), 0);

    // Los huesos por su sid (dentro del esqueleto que diga instance_controller), su nombre o su id.
    auto findJoint = [&](const QString& name, const std::vector<const DaeNode*>& roots) -> const DaeNode* {
        auto search = [&](const DaeNode* root, const char* key) -> const DaeNode* {
            std::vector<const DaeNode*> stack{root};
            while (!stack.empty()) {
                const DaeNode* n = stack.back();
                stack.pop_back();
                if (n->name == QLatin1String("node") && n->attr(key) == name)
                    return n;
                for (const auto& c : n->children)
                    stack.push_back(c.get());
            }
            return nullptr;
        };
        for (const char* key : {"sid", "name", "id"}) {
            for (const DaeNode* r : roots)
                if (const DaeNode* j = search(r, key))
                    return j;
            if (sceneNode)
                if (const DaeNode* j = search(sceneNode, key))
                    return j;
        }
        return nullptr;
    };

    auto addMesh = [&](const Mesh& mesh, const DaeNode* instance, const std::function<QMatrix4x4(int)>& matrixFor) {
        // Del símbolo de cada grupo de triángulos al material (bind_material de la instancia).
        QHash<QString, QString> bound;
        if (const DaeNode* bm = instance ? instance->child("bind_material") : nullptr)
            if (const DaeNode* tc = bm->child("technique_common"))
                for (const DaeNode* im : tc->all("instance_material"))
                    bound.insert(im->attr("symbol"), daeRef(im->attr("target")));
        for (const Group& g : mesh.groups) {
            const int mat = material(bound.value(g.material, g.material));
            for (size_t i = 0; i + 2 < g.corners.size(); i += 3) {
                Vertex v[3];
                for (int k = 0; k < 3; ++k) {
                    const Corner& c = g.corners[i + size_t(k)];
                    const QMatrix4x4 m = up * matrixFor(c.pos);
                    const QVector3D p(mesh.positions->at(c.pos, 0), mesh.positions->at(c.pos, 1), mesh.positions->at(c.pos, 2));
                    v[k].pos = m.map(p);
                    v[k].normal = c.normal.isNull() ? QVector3D() : normalTransform(m, c.normal);
                    v[k].uv = c.uv;
                }
                addTriangle(*model, v[0], v[1], v[2], mat);
            }
        }
    };

    bool any = false;
    for (const Placed& pl : placed) {
        for (const auto& c : pl.node->children) {
            if (c->name == QLatin1String("instance_geometry")) {
                const auto mesh = meshFor(c->attr("url"));
                const QMatrix4x4 world = pl.world;
                addMesh(*mesh, c.get(), [&world](int) { return world; });
                any = true;
            } else if (c->name == QLatin1String("instance_controller")) {
                const std::optional<Skin> skin = readSkin(byRef(c->attr("url")));
                if (!skin)
                    continue;
                const auto mesh = meshFor(skin->geometry);
                any = true;
                std::vector<const DaeNode*> roots;
                for (const DaeNode* sk : c->all("skeleton"))
                    if (const DaeNode* r = byRef(sk->trimmed()))
                        roots.push_back(r);
                // Cada hueso: su sitio en la escena por la inversa de su sitio al enlazar la malla.
                // Sin el hueso, el de enlazar (la malla se queda como en bind_shape_matrix).
                // Los .dae de Blender: bind_shape_matrix es el sitio de la malla dentro de su nodo (el
                // objeto del esqueleto, «Armature», si cuelga de él), que Blender vuelve a aplicar al
                // importarlo; la norma de COLLADA no lo aplica. Como Blender: si no, los modelos de The
                // Models Resource salían boca abajo (su Armature los gira 180° y los escala).
                const QMatrix4x4 bindShape = blender ? pl.world * skin->bindShape : skin->bindShape;
                std::vector<QMatrix4x4> jointMatrix(size_t(skin->joints.size()));
                for (int j = 0; j < skin->joints.size(); ++j) {
                    const QMatrix4x4 inverseBind = size_t(j) < skin->inverseBind.size() ? skin->inverseBind[size_t(j)] : QMatrix4x4();
                    const DaeNode* joint = findJoint(skin->joints[j], roots);
                    jointMatrix[size_t(j)] = joint && worldOf.contains(joint) ? worldOf.value(joint) * inverseBind : QMatrix4x4();
                }
                if (skin->weights.empty() || jointMatrix.empty()) {
                    // (Sin pesos, o un morph: la malla en el sitio del nodo.)
                    const QMatrix4x4 world = blender ? bindShape : pl.world * bindShape;
                    addMesh(*mesh, c.get(), [&world](int) { return world; });
                    continue;
                }
                const Skin& s = *skin;
                QHash<int, QMatrix4x4> cache;
                const QMatrix4x4 base = bindShape;
                addMesh(*mesh, c.get(), [&](int pos) -> QMatrix4x4 {
                    if (auto it = cache.constFind(pos); it != cache.constEnd())
                        return *it;
                    QMatrix4x4 blended;
                    blended.fill(0.0f);
                    float total = 0.0f;
                    if (pos >= 0 && size_t(pos) < s.weights.size())
                        for (const auto& [j, w] : s.weights[size_t(pos)]) {
                            if (w == 0.0f)
                                continue;
                            const QMatrix4x4 jm = j >= 0 && size_t(j) < jointMatrix.size() ? jointMatrix[size_t(j)] : QMatrix4x4();
                            blended += jm * w;
                            total += w;
                        }
                    QMatrix4x4 result = total > 1e-6f ? (blended * (1.0f / total)) * base : pl.world * base;
                    cache.insert(pos, result);
                    return result;
                });
            }
        }
    }
    // Sin escena (o sin nada en ella): todas las mallas, tal cual.
    if (!any)
        if (const DaeNode* lib = collada->child("library_geometries"))
            for (const DaeNode* g : lib->all("geometry")) {
                const auto mesh = meshFor(g->attr("id"));
                addMesh(*mesh, nullptr, [](int) { return QMatrix4x4(); });
            }
    for (const QString& file : std::as_const(missing))
        model->warnings << QObject::tr("No se encontró la textura «%1».").arg(file);
    return model;
}

} // namespace

std::shared_ptr<Model> load(const QByteArray& data, const QString& suffixIn, const std::function<QByteArray(const QString&)>& companion,
                            QString* error)
{
    QString dummy;
    if (!error)
        error = &dummy;
    const QString suffix = suffixIn.toLower();
    std::shared_ptr<Model> m;
    if (suffix == QLatin1String("mtl")) {
        *error = QObject::tr("Un .mtl solo tiene los materiales: abre el .obj (con el .mtl a su lado o junto con él).");
        return {};
    }
    if (suffix == QLatin1String("glb") || suffix == QLatin1String("gltf") || data.startsWith("glTF"))
        m = loadGltf(data, companion, error);
    else if (suffix == QLatin1String("fbx"))
        m = loadFbx(data, companion, error);
    else if (suffix == QLatin1String("obj"))
        m = loadObj(data, companion);
    else if (suffix == QLatin1String("dae") || data.left(512).contains("<COLLADA"))
        m = loadDae(data, companion, error);
    else
        *error = QObject::tr("Kaint no abre modelos .%1.").arg(suffix);
    if (!m)
        return {};
    if (m->vertices.empty()) {
        *error = QObject::tr("El archivo no tiene ninguna malla que dibujar.");
        return {};
    }
    m->finish();
    return m;
}

std::shared_ptr<Model> loadFile(const QString& path, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return {};
    }
    const QByteArray data = f.readAll();
    const QDir dir = QFileInfo(path).absoluteDir();
    auto companion = [dir](const QString& name) -> QByteArray {
        QFile c(QDir::isAbsolutePath(name) ? name : dir.filePath(name));
        if (!c.open(QIODevice::ReadOnly) || c.size() > 512LL * 1024 * 1024)
            return {};
        return c.readAll();
    };
    auto m = load(data, QFileInfo(path).suffix(), companion, error);
    if (m)
        m->name = QFileInfo(path).completeBaseName();
    return m;
}

// --- Dibujar ------------------------------------------------------------------------------------

namespace {

struct ScreenTri {
    float x[3], y[3];
    float depth[3]; // más grande: más cerca
    float invw[3];  // 1/w (perspectiva correcta)
    float u[3], v[3];
    float shade[3][3]; // la luz en cada vértice (r, g, b)
    float spec[3][3];  // el brillo en cada vértice (se suma)
    int material;
    int minY, maxY;
};

// --- Pincel 3D --------------------------------------------------------------------------------

// El recorrido del trazo: los nodos, con una curva suave (Catmull-Rom) entre ellos o con rectas
// (partidas en trozos, para que las puntas finas se vean graduales).
std::vector<QVector3D> strokePath(const Stroke& s)
{
    const std::vector<QVector3D>& n = s.nodes;
    std::vector<QVector3D> out;
    if (n.empty())
        return out;
    const int steps = s.smooth && n.size() > 2 ? 10 : 4;
    for (size_t i = 0; i + 1 < n.size(); ++i) {
        const QVector3D p1 = n[i], p2 = n[i + 1];
        const QVector3D p0 = i > 0 ? n[i - 1] : p1, p3 = i + 2 < n.size() ? n[i + 2] : p2;
        for (int k = 0; k < steps; ++k) {
            const float t = float(k) / steps;
            if (s.smooth && n.size() > 2) {
                const float t2 = t * t, t3 = t2 * t;
                out.push_back(0.5f * (2 * p1 + (p2 - p0) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (3 * p1 - p0 - 3 * p2 + p3) * t3));
            } else {
                out.push_back(p1 + (p2 - p1) * t);
            }
        }
    }
    out.push_back(n.back());
    // Sin puntos repetidos (darían una dirección nula).
    std::vector<QVector3D> clean;
    for (const QVector3D& p : out)
        if (clean.empty() || (p - clean.back()).lengthSquared() > 1e-12f)
            clean.push_back(p);
    return clean;
}

// Un lado de la sección del trazo: de (x0, y0) a (x1, y1), con la normal de cada punta.
struct ProfileEdge {
    QVector2D a, b, na, nb;
};

std::vector<ProfileEdge> profileOf(Stroke::Style style)
{
    std::vector<ProfileEdge> e;
    auto flat = [&](const std::vector<QVector2D>& poly) {
        for (size_t i = 0; i < poly.size(); ++i) {
            const QVector2D a = poly[i], b = poly[(i + 1) % poly.size()];
            const QVector2D d = b - a;
            const QVector2D n = QVector2D(d.y(), -d.x()).normalized();
            e.push_back({a, b, n, n});
        }
    };
    switch (style) {
    case Stroke::Style::Tube: {
        constexpr int sides = 14;
        for (int i = 0; i < sides; ++i) {
            const float a0 = float(2 * M_PI * i / sides), a1 = float(2 * M_PI * (i + 1) / sides);
            const QVector2D p0(std::cos(a0), std::sin(a0)), p1(std::cos(a1), std::sin(a1));
            e.push_back({p0, p1, p0, p1});
        }
        break;
    }
    case Stroke::Style::Ribbon: flat({{1, -0.12f}, {1, 0.12f}, {-1, 0.12f}, {-1, -0.12f}}); break;
    case Stroke::Style::Square: flat({{0.9f, -0.9f}, {0.9f, 0.9f}, {-0.9f, 0.9f}, {-0.9f, -0.9f}}); break;
    case Stroke::Style::Star: {
        std::vector<QVector2D> poly;
        for (int i = 0; i < 10; ++i) {
            const float a = float(M_PI / 2 + M_PI * i / 5), r = i % 2 ? 0.45f : 1.1f;
            poly.emplace_back(r * std::cos(a), r * std::sin(a));
        }
        // (En el sentido contrario a las agujas del reloj, como los demás.)
        flat(poly);
        break;
    }
    }
    return e;
}

void strokeTriangle(Model& m, const QVector3D& a, const QVector3D& na, const QVector3D& b, const QVector3D& nb, const QVector3D& c,
                    const QVector3D& nc, int material)
{
    if ((b - a).lengthSquared() <= 0 && (c - a).lengthSquared() <= 0)
        return;
    m.vertices.push_back({a, na, {}});
    m.vertices.push_back({b, nb, {}});
    m.vertices.push_back({c, nc, {}});
    m.materialOf.push_back(material);
}

void addSphere(Model& m, const QVector3D& center, float r, int material)
{
    constexpr int lat = 8, lon = 14;
    auto at = [&](int i, int j) {
        const float th = float(M_PI * i / lat), ph = float(2 * M_PI * j / lon);
        return QVector3D(std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph));
    };
    for (int i = 0; i < lat; ++i)
        for (int j = 0; j < lon; ++j) {
            const QVector3D a = at(i, j), b = at(i + 1, j), c = at(i + 1, j + 1), d = at(i, j + 1);
            strokeTriangle(m, center + a * r, a, center + b * r, b, center + c * r, c, material);
            strokeTriangle(m, center + a * r, a, center + c * r, c, center + d * r, d, material);
        }
}

} // namespace

std::shared_ptr<const Model> emptyModel()
{
    static const std::shared_ptr<const Model> model = [] {
        auto m = std::make_shared<Model>();
        m->center = QVector3D();
        m->radius = 1.0f;
        return m;
    }();
    return model;
}

void addStrokes(Model& into, const std::vector<Stroke>& strokes, float radius)
{
    for (const Stroke& s : strokes) {
        if (s.nodes.empty())
            continue;
        Material mat;
        mat.name = QStringLiteral("stroke");
        mat.color = s.color;
        mat.color.setAlpha(255);
        mat.stroke = true;
        if (s.finish == Stroke::Finish::Glossy) {
            mat.specular = 0.55f;
            mat.shininess = 48.0f;
        } else if (s.finish == Stroke::Finish::Metal) {
            mat.specular = 0.9f;
            mat.shininess = 22.0f;
            mat.metal = true;
        }
        const int material = int(into.materials.size());
        into.materials.push_back(mat);
        const float r = std::max(1e-5f, s.thickness * radius);
        const std::vector<QVector3D> path = strokePath(s);
        if (path.size() < 2) {
            addSphere(into, path.front(), r, material);
            continue;
        }
        // Las distancias (para las puntas finas) y los marcos de cada punto (transporte paralelo:
        // la sección no se retuerce).
        const size_t n = path.size();
        std::vector<float> along(n, 0.0f);
        for (size_t i = 1; i < n; ++i)
            along[i] = along[i - 1] + (path[i] - path[i - 1]).length();
        const float total = std::max(1e-9f, along.back());
        std::vector<QVector3D> T(n), N(n), B(n);
        for (size_t i = 0; i < n; ++i)
            T[i] = (path[std::min(i + 1, n - 1)] - path[i > 0 ? i - 1 : 0]).normalized();
        {
            const QVector3D up = std::abs(T[0].y()) < 0.9f ? QVector3D(0, 1, 0) : QVector3D(1, 0, 0);
            N[0] = QVector3D::crossProduct(T[0], up).normalized();
            B[0] = QVector3D::crossProduct(T[0], N[0]);
        }
        for (size_t i = 1; i < n; ++i) {
            QVector3D v = N[i - 1] - T[i] * QVector3D::dotProduct(N[i - 1], T[i]);
            if (v.lengthSquared() < 1e-10f) {
                const QVector3D up = std::abs(T[i].y()) < 0.9f ? QVector3D(0, 1, 0) : QVector3D(1, 0, 0);
                v = QVector3D::crossProduct(T[i], up);
            }
            N[i] = v.normalized();
            B[i] = QVector3D::crossProduct(T[i], N[i]);
        }
        const float taper = std::clamp(s.taper, 0.0f, 1.0f);
        std::vector<float> rad(n);
        for (size_t i = 0; i < n; ++i) {
            const float t = along[i] / total;
            rad[i] = r * std::max(0.02f, 1 - taper * (1 - std::sqrt(std::clamp(4 * t * (1 - t), 0.0f, 1.0f))));
        }
        const std::vector<ProfileEdge> profile = profileOf(s.style);
        auto point = [&](size_t i, QVector2D p) { return path[i] + (N[i] * p.x() + B[i] * p.y()) * rad[i]; };
        auto normal = [&](size_t i, QVector2D q) { return (N[i] * q.x() + B[i] * q.y()).normalized(); };
        for (size_t i = 0; i + 1 < n; ++i)
            for (const ProfileEdge& e : profile) {
                const QVector3D a0 = point(i, e.a), b0 = point(i, e.b), a1 = point(i + 1, e.a), b1 = point(i + 1, e.b);
                const QVector3D na0 = normal(i, e.na), nb0 = normal(i, e.nb), na1 = normal(i + 1, e.na), nb1 = normal(i + 1, e.nb);
                strokeTriangle(into, a0, na0, b0, nb0, b1, nb1, material);
                strokeTriangle(into, a0, na0, b1, nb1, a1, na1, material);
            }
        // Las puntas: redondas en el tubo; planas en los demás.
        for (int end = 0; end < 2; ++end) {
            const size_t i = end ? n - 1 : 0;
            const QVector3D out = end ? T[i] : -T[i];
            if (s.style == Stroke::Style::Tube) {
                constexpr int rings = 4;
                for (int k = 0; k < rings; ++k) {
                    const float f0 = float(M_PI / 2 * k / rings), f1 = float(M_PI / 2 * (k + 1) / rings);
                    for (const ProfileEdge& e : profile) {
                        auto cap = [&](QVector2D p, float f, QVector3D* nrm) {
                            const QVector3D dir = (N[i] * p.x() + B[i] * p.y()) * std::cos(f) + out * std::sin(f);
                            *nrm = dir;
                            return path[i] + dir * rad[i];
                        };
                        QVector3D na0, nb0, na1, nb1;
                        const QVector3D a0 = cap(e.a, f0, &na0), b0 = cap(e.b, f0, &nb0), a1 = cap(e.a, f1, &na1), b1 = cap(e.b, f1, &nb1);
                        strokeTriangle(into, a0, na0, b0, nb0, b1, nb1, material);
                        if (k + 1 < rings)
                            strokeTriangle(into, a0, na0, b1, nb1, a1, na1, material);
                    }
                }
            } else {
                for (const ProfileEdge& e : profile)
                    strokeTriangle(into, path[i], out, point(i, e.a), out, point(i, e.b), out, material);
            }
        }
    }
}

namespace {

// Lo que hace la vista con el espacio del modelo (lo mismo que render(), sin el dibujo al doble).
struct Frame {
    QVector3D center;
    float radius = 1.0f;
    float fit = 1.0f;
    QMatrix4x4 rot;
    float camera = 1.0f;
    float cx = 0, cy = 0;
    bool perspective = true;
};

Frame frameOf(const Scene& scene, QSize size)
{
    Frame f;
    if (const Model* m = scene.model.get()) {
        f.center = m->center;
        f.radius = m->radius;
    }
    const View& view = scene.view;
    f.fit = 0.4f * std::min(size.width(), size.height()) / std::max(1e-6f, f.radius) * std::max(0.01f, view.scale);
    f.rot.rotate(view.roll, 0, 0, 1);
    f.rot.rotate(view.pitch, 1, 0, 0);
    f.rot.rotate(view.yaw, 0, 1, 0);
    f.camera = 3.0f * f.radius * f.fit;
    f.cx = size.width() / 2.0f + float(view.offset.x());
    f.cy = size.height() / 2.0f + float(view.offset.y());
    f.perspective = view.perspective;
    return f;
}

} // namespace

QPointF project(const Scene& scene, QSize size, const QVector3D& point, float* depth)
{
    const Frame f = frameOf(scene, size);
    const QVector3D p = f.rot.map(point - f.center) * f.fit;
    const float w = f.perspective ? f.camera / std::max(f.camera - p.z(), 1e-3f) : 1.0f;
    if (depth)
        *depth = p.z();
    return QPointF(f.cx + p.x() * w, f.cy - p.y() * w);
}

QVector3D unproject(const Scene& scene, QSize size, QPointF pos, float depth)
{
    const Frame f = frameOf(scene, size);
    const float w = f.perspective ? f.camera / std::max(f.camera - depth, 1e-3f) : 1.0f;
    const QVector3D p(float(pos.x() - f.cx) / w, -float(pos.y() - f.cy) / w, depth);
    return f.rot.inverted().map(p / f.fit) + f.center;
}

float pixelsPerUnit(const Scene& scene, QSize size)
{
    return frameOf(scene, size).fit;
}

Scene merged(const Scene& lower, const Scene& upper, QSize size)
{
    Scene out = lower;
    const Frame fl = frameOf(lower, size), fu = frameOf(upper, size);
    const QMatrix4x4 back = fl.rot.inverted();
    const QVector3D shift(fu.cx - fl.cx, -(fu.cy - fl.cy), 0);
    auto place = [&](const QVector3D& x) { return back.map((fu.rot.map(x - fu.center) * fu.fit + shift) / fl.fit) + fl.center; };
    auto turn = [&](const QVector3D& v) { return v.isNull() ? v : back.mapVector(fu.rot.mapVector(v)); };
    const Model* top = upper.model.get();
    if (top && !top->vertices.empty()) {
        auto m = std::make_shared<Model>(lower.model ? *lower.model : *emptyModel());
        // La textura elegida a mano de cada una, ya en sus materiales (si no, la de abajo taparía
        // también los de arriba).
        auto bake = [](std::vector<Material>& mats, const QImage& texture) {
            if (texture.isNull())
                return;
            for (Material& mat : mats)
                if (!mat.stroke) {
                    mat.texture = texture;
                    mat.color = QColor(255, 255, 255, mat.color.alpha());
                }
        };
        bake(m->materials, lower.texture);
        out.texture = QImage();
        const int base = int(m->materials.size());
        std::vector<Material> mats = top->materials;
        bake(mats, upper.texture);
        // (Lo que no tenía material, con el gris de render(), o con la textura elegida a mano.)
        Material plain;
        plain.color = upper.texture.isNull() ? QColor::fromRgbF(0.85f, 0.85f, 0.85f) : QColor(Qt::white);
        plain.texture = upper.texture;
        mats.push_back(plain);
        m->materials.insert(m->materials.end(), mats.begin(), mats.end());
        for (const Vertex& v : top->vertices)
            m->vertices.push_back({place(v.pos), turn(v.normal), v.uv});
        for (int mat : top->materialOf)
            m->materialOf.push_back(mat >= 0 ? base + mat : base + int(mats.size()) - 1);
        m->warnings << top->warnings;
        out.model = m;
    }
    const float ratio = (fu.fit * fu.radius) / std::max(1e-9f, fl.fit * fl.radius);
    for (Stroke s : upper.strokes) {
        for (QVector3D& node : s.nodes)
            node = place(node);
        s.thickness *= ratio;
        out.strokes.push_back(s);
    }
    if (out.source.isEmpty())
        out.source = upper.source;
    return out;
}

namespace {

inline QRgb sample(const QImage& tex, float u, float v, bool smooth)
{
    const int w = tex.width(), h = tex.height();
    u -= std::floor(u);
    v -= std::floor(v);
    if (!smooth) {
        const int x = std::min(w - 1, int(u * w)), y = std::min(h - 1, int(v * h));
        return reinterpret_cast<const QRgb*>(tex.constScanLine(y))[x];
    }
    const float fx = u * w - 0.5f, fy = v * h - 0.5f;
    const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
    const float ax = fx - x0, ay = fy - y0;
    auto at = [&](int x, int y) {
        x = ((x % w) + w) % w;
        y = ((y % h) + h) % h;
        return reinterpret_cast<const QRgb*>(tex.constScanLine(y))[x];
    };
    const QRgb c00 = at(x0, y0), c10 = at(x0 + 1, y0), c01 = at(x0, y0 + 1), c11 = at(x0 + 1, y0 + 1);
    auto mix = [&](int shift) {
        const float a = ((c00 >> shift) & 255) * (1 - ax) + ((c10 >> shift) & 255) * ax;
        const float b = ((c01 >> shift) & 255) * (1 - ax) + ((c11 >> shift) & 255) * ax;
        return int(a * (1 - ay) + b * ay + 0.5f);
    };
    return qRgba(mix(16), mix(8), mix(0), mix(24));
}

} // namespace

QImage render(const Scene& scene, QSize size, bool fast)
{
    QImage out(size, kLayerFormat);
    out.fill(kTransparent);
    const Model* model = scene.model.get();
    // Con trazos del pincel 3D: el modelo y sus tubos (con el centro y el radio del modelo, para
    // que dibujar no cambie el tamaño de lo que ya hay).
    Model combined;
    if (!scene.strokes.empty()) {
        combined = model ? *model : *emptyModel();
        addStrokes(combined, scene.strokes, combined.radius);
        model = &combined;
    }
    if (!model || model->vertices.empty() || size.isEmpty())
        return out;
    // Bordes suaves: se dibuja al doble y se reduce (si no es enorme).
    const int ss = !fast && qint64(size.width()) * size.height() <= 2'600'000 ? 2 : 1;
    const int W = size.width() * ss, H = size.height() * ss;
    const View& view = scene.view;
    const float fit = 0.4f * std::min(W, H) / std::max(1e-6f, model->radius) * std::max(0.01f, view.scale);
    QMatrix4x4 rot;
    rot.rotate(view.roll, 0, 0, 1);
    rot.rotate(view.pitch, 1, 0, 0);
    rot.rotate(view.yaw, 0, 1, 0);
    const float camera = 3.0f * model->radius * fit; // distancia de la cámara (en píxeles)
    const float cx = W / 2.0f + float(view.offset.x()) * ss, cy = H / 2.0f + float(view.offset.y()) * ss;
    const float ly = qDegreesToRadians(view.lightYaw), lp = qDegreesToRadians(view.lightPitch);
    const QVector3D light = QVector3D(std::cos(lp) * std::sin(ly), std::sin(lp), std::cos(lp) * std::cos(ly)).normalized();
    const float lr = view.lightColor.redF() * view.lightIntensity, lg = view.lightColor.greenF() * view.lightIntensity,
                lb = view.lightColor.blueF() * view.lightIntensity;
    const float ambient = std::clamp(view.ambient, 0.0f, 1.0f);
    // (Para el brillo: entre la luz y la cámara, que mira por el eje z.)
    const QVector3D half = (light + QVector3D(0, 0, 1)).normalized();

    const int triCount = model->triangleCount();
    std::vector<ScreenTri> tris;
    tris.reserve(size_t(triCount));
    for (int t = 0; t < triCount; ++t) {
        ScreenTri st;
        QVector3D p[3];
        bool behind = false;
        for (int k = 0; k < 3; ++k) {
            const Vertex& v = model->vertices[size_t(t) * 3 + k];
            p[k] = rot.map(v.pos - model->center) * fit;
            float w = 1.0f;
            if (view.perspective) {
                const float zc = camera - p[k].z();
                if (zc <= camera * 0.05f)
                    behind = true;
                w = camera / std::max(zc, 1e-3f);
            }
            st.x[k] = cx + p[k].x() * w;
            st.y[k] = cy - p[k].y() * w;
            st.invw[k] = view.perspective ? w / camera : 1.0f;
            st.depth[k] = view.perspective ? st.invw[k] : p[k].z();
            st.u[k] = v.uv.x() * st.invw[k];
            st.v[k] = v.uv.y() * st.invw[k];
        }
        if (behind)
            continue;
        // La luz: con la normal hacia la cámara (las caras de atrás se ven igual de iluminadas).
        QVector3D fn = QVector3D::crossProduct(p[1] - p[0], p[2] - p[0]);
        if (fn.lengthSquared() <= 0)
            continue;
        fn.normalize();
        if (fn.z() < 0)
            fn = -fn;
        st.material = model->materialOf[size_t(t)];
        const Material* mat = st.material >= 0 && st.material < int(model->materials.size()) ? &model->materials[size_t(st.material)] : nullptr;
        const float specular = mat ? mat->specular : 0.0f;
        // Lo metálico: menos luz difusa y el brillo del color del material.
        const float diffuse = mat && mat->metal ? 0.55f : 1.0f;
        const float sr = mat && mat->metal ? float(mat->color.redF()) : 1.0f, sg = mat && mat->metal ? float(mat->color.greenF()) : 1.0f,
                    sb = mat && mat->metal ? float(mat->color.blueF()) : 1.0f;
        for (int k = 0; k < 3; ++k) {
            const Vertex& v = model->vertices[size_t(t) * 3 + k];
            QVector3D n = fn;
            if (!v.normal.isNull()) {
                n = rot.mapVector(v.normal).normalized();
                if (QVector3D::dotProduct(n, fn) < 0)
                    n = -n;
            }
            const float d = std::max(0.0f, QVector3D::dotProduct(n, light)) * diffuse;
            st.shade[k][0] = ambient + d * lr;
            st.shade[k][1] = ambient + d * lg;
            st.shade[k][2] = ambient + d * lb;
            for (float& c : st.shade[k])
                c *= st.invw[k];
            float glint = 0;
            if (specular > 0)
                glint = specular * std::pow(std::max(0.0f, QVector3D::dotProduct(n, half)), mat->shininess);
            st.spec[k][0] = glint * lr * sr * st.invw[k];
            st.spec[k][1] = glint * lg * sg * st.invw[k];
            st.spec[k][2] = glint * lb * sb * st.invw[k];
        }
        const float y0 = std::min({st.y[0], st.y[1], st.y[2]}), y1 = std::max({st.y[0], st.y[1], st.y[2]});
        st.minY = std::max(0, int(std::floor(y0)));
        st.maxY = std::min(H - 1, int(std::ceil(y1)));
        const float x0 = std::min({st.x[0], st.x[1], st.x[2]}), x1 = std::max({st.x[0], st.x[1], st.x[2]});
        if (st.minY > st.maxY || x1 < 0 || x0 >= W)
            continue;
        tris.push_back(st);
    }

    // Las texturas (la elegida a mano, para todos) y los colores de cada material.
    struct Mat {
        const QImage* tex;
        float r, g, b, a;
    };
    std::vector<Mat> mats;
    for (const Material& m : model->materials) {
        const QImage* tex = !scene.texture.isNull() && !m.stroke ? &scene.texture : (m.texture.isNull() ? nullptr : &m.texture);
        const bool tinted = scene.texture.isNull() || m.stroke;
        mats.push_back({tex, tinted ? float(m.color.redF()) : 1.f, tinted ? float(m.color.greenF()) : 1.f,
                        tinted ? float(m.color.blueF()) : 1.f, float(m.color.alphaF())});
    }
    const Mat plain{scene.texture.isNull() ? nullptr : &scene.texture, 0.85f, 0.85f, 0.85f, 1.f};

    // (Las direcciones de las filas, antes de repartirlas entre hilos: scanLine() no es seguro
    // desde varios a la vez.)
    QImage big(W, H, kLayerFormat);
    big.fill(kTransparent);
    uchar* const bigBits = big.bits();
    const qsizetype bigStride = big.bytesPerLine();
    std::vector<float> zbuf(size_t(W) * H, -std::numeric_limits<float>::infinity());
    const bool smooth = view.smooth;
    parallelRows(0, H, [&](int r0, int r1) {
        for (const ScreenTri& st : tris) {
            const int ya = std::max(r0, st.minY), yb = std::min(r1 - 1, st.maxY);
            if (ya > yb)
                continue;
            const float area = (st.x[1] - st.x[0]) * (st.y[2] - st.y[0]) - (st.x[2] - st.x[0]) * (st.y[1] - st.y[0]);
            if (std::abs(area) < 1e-8f)
                continue;
            const float inv = 1.0f / area;
            const Mat& m = st.material >= 0 && st.material < int(mats.size()) ? mats[size_t(st.material)] : plain;
            const int xa = std::max(0, int(std::floor(std::min({st.x[0], st.x[1], st.x[2]})))),
                      xb = std::min(W - 1, int(std::ceil(std::max({st.x[0], st.x[1], st.x[2]}))));
            for (int y = ya; y <= yb; ++y) {
                const float py = y + 0.5f;
                QRgb* line = reinterpret_cast<QRgb*>(bigBits + y * bigStride);
                float* zl = zbuf.data() + size_t(y) * W;
                for (int x = xa; x <= xb; ++x) {
                    const float px = x + 0.5f;
                    float w0 = ((st.x[1] - px) * (st.y[2] - py) - (st.x[2] - px) * (st.y[1] - py)) * inv;
                    float w1 = ((st.x[2] - px) * (st.y[0] - py) - (st.x[0] - px) * (st.y[2] - py)) * inv;
                    float w2 = 1.0f - w0 - w1;
                    if (w0 < 0 || w1 < 0 || w2 < 0)
                        continue;
                    const float z = w0 * st.depth[0] + w1 * st.depth[1] + w2 * st.depth[2];
                    if (z <= zl[x])
                        continue;
                    const float iw = w0 * st.invw[0] + w1 * st.invw[1] + w2 * st.invw[2];
                    const float k = iw > 0 ? 1.0f / iw : 1.0f;
                    float r = m.r, g = m.g, b = m.b, a = m.a;
                    if (m.tex) {
                        const float u = (w0 * st.u[0] + w1 * st.u[1] + w2 * st.u[2]) * k;
                        const float v = (w0 * st.v[0] + w1 * st.v[1] + w2 * st.v[2]) * k;
                        const QRgb c = sample(*m.tex, u, v, smooth);
                        r *= qRed(c) / 255.0f;
                        g *= qGreen(c) / 255.0f;
                        b *= qBlue(c) / 255.0f;
                        a *= qAlpha(c) / 255.0f;
                    }
                    if (a < 0.5f) // recortes (hojas, pelo...): sin mezclar, para no depender del orden
                        continue;
                    zl[x] = z;
                    const float sr = (w0 * st.shade[0][0] + w1 * st.shade[1][0] + w2 * st.shade[2][0]) * k;
                    const float sg = (w0 * st.shade[0][1] + w1 * st.shade[1][1] + w2 * st.shade[2][1]) * k;
                    const float sb = (w0 * st.shade[0][2] + w1 * st.shade[1][2] + w2 * st.shade[2][2]) * k;
                    const float pr = (w0 * st.spec[0][0] + w1 * st.spec[1][0] + w2 * st.spec[2][0]) * k;
                    const float pg = (w0 * st.spec[0][1] + w1 * st.spec[1][1] + w2 * st.spec[2][1]) * k;
                    const float pb = (w0 * st.spec[0][2] + w1 * st.spec[1][2] + w2 * st.spec[2][2]) * k;
                    line[x] = qRgba(std::clamp(int((r * sr + pr) * 255.0f + 0.5f), 0, 255), std::clamp(int((g * sg + pg) * 255.0f + 0.5f), 0, 255),
                                    std::clamp(int((b * sb + pb) * 255.0f + 0.5f), 0, 255), 255);
                }
            }
        }
    }, 16);
    if (ss == 1)
        return big;
    // Reducir a la mitad, con el alfa (el borde: medio transparente, sin halo blanco).
    uchar* const outBits = out.bits();
    const qsizetype outStride = out.bytesPerLine();
    parallelRows(0, size.height(), [&](int r0, int r1) {
        for (int y = r0; y < r1; ++y) {
            const QRgb* a = reinterpret_cast<const QRgb*>(bigBits + (2 * y) * bigStride);
            const QRgb* b = reinterpret_cast<const QRgb*>(bigBits + (2 * y + 1) * bigStride);
            QRgb* o = reinterpret_cast<QRgb*>(outBits + y * outStride);
            for (int x = 0; x < size.width(); ++x) {
                const QRgb s[4] = {a[2 * x], a[2 * x + 1], b[2 * x], b[2 * x + 1]};
                int r = 0, g = 0, bl = 0, al = 0;
                for (QRgb c : s) {
                    const int ca = qAlpha(c);
                    r += qRed(c) * ca;
                    g += qGreen(c) * ca;
                    bl += qBlue(c) * ca;
                    al += ca;
                }
                if (al == 0)
                    continue;
                o[x] = qRgba(r / al, g / al, bl / al, (al + 2) / 4);
            }
        }
    });
    return out;
}

} // namespace Scene3D
