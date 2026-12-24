#include "core/Selection.h"

#include "core/Pixels.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace {

QRect maskBounds(const QImage& mask)
{
    int top = -1, bottom = -1, left = mask.width(), right = -1;
    for (int y = 0; y < mask.height(); ++y) {
        const uchar* row = mask.constScanLine(y);
        int x0 = 0;
        while (x0 < mask.width() && row[x0] == 0)
            ++x0;
        if (x0 == mask.width())
            continue;
        int x1 = mask.width() - 1;
        while (x1 > x0 && row[x1] == 0)
            --x1;
        if (top < 0)
            top = y;
        bottom = y;
        left = std::min(left, x0);
        right = std::max(right, x1);
    }
    if (top < 0)
        return {};
    return QRect(QPoint(left, top), QPoint(right, bottom));
}

// Contorno de una máscara con marching squares (vértices entre centros de píxel, dentro a la
// derecha) y una pasada de Chaikin para redondear los escalones.
QPainterPath smoothContour(const QImage& mask, const QRect& bounds)
{
    const int w = mask.width(), h = mask.height();
    auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && mask.constScanLine(y)[x] >= 128; };
    // Puntos con coordenadas dobladas para que sean enteros.
    auto key = [](QPoint p) { return (quint64(quint32(p.x())) << 32) | quint32(p.y()); };
    std::vector<std::pair<QPoint, QPoint>> segs;
    std::unordered_map<quint64, size_t> from;
    for (int y = bounds.top() - 1; y <= bounds.bottom(); ++y)
        for (int x = bounds.left() - 1; x <= bounds.right(); ++x) {
            const int code = in(x, y) << 3 | in(x + 1, y) << 2 | in(x + 1, y + 1) << 1 | in(x, y + 1);
            if (code == 0 || code == 15)
                continue;
            const QPoint T(2 * x + 2, 2 * y + 1), R(2 * x + 3, 2 * y + 2), B(2 * x + 2, 2 * y + 3), L(2 * x + 1, 2 * y + 2);
            auto add = [&](QPoint a, QPoint b) {
                from[key(a)] = segs.size();
                segs.emplace_back(a, b);
            };
            switch (code) {
            case 8: add(T, L); break;
            case 4: add(R, T); break;
            case 2: add(B, R); break;
            case 1: add(L, B); break;
            case 12: add(R, L); break;
            case 6: add(B, T); break;
            case 3: add(L, R); break;
            case 9: add(T, B); break;
            case 14: add(B, L); break;
            case 13: add(R, B); break;
            case 11: add(T, R); break;
            case 7: add(L, T); break;
            case 10: add(T, L), add(B, R); break;
            case 5: add(R, T), add(L, B); break;
            }
        }

    QPainterPath path;
    std::vector<bool> used(segs.size(), false);
    for (size_t start = 0; start < segs.size(); ++start) {
        if (used[start])
            continue;
        QPolygonF loop;
        for (size_t i = start; !used[i];) {
            used[i] = true;
            loop << QPointF(segs[i].first) / 2.0;
            const auto next = from.find(key(segs[i].second));
            if (next == from.end())
                break;
            i = next->second;
        }
        if (loop.size() < 3)
            continue;
        QPolygonF smooth;
        smooth.reserve(loop.size() * 2 + 1);
        for (qsizetype i = 0; i < loop.size(); ++i) {
            const QPointF a = loop[i], b = loop[(i + 1) % loop.size()];
            smooth << a * 0.75 + b * 0.25 << a * 0.25 + b * 0.75;
        }
        smooth << smooth.first();
        path.addPolygon(smooth);
        path.closeSubpath();
    }
    return path;
}

QImage emptyMask(QSize size)
{
    QImage mask(size, QImage::Format_Alpha8);
    mask.fill(0);
    return mask;
}

// Distancia (euclídea, al cuadrado) de cada píxel al más cercano con 'inside' igual al pedido:
// transformada de Felzenszwalb y Huttenlocher, separable y lineal.
std::vector<float> squaredDistance(const QImage& mask, bool toInside)
{
    const int w = mask.width(), h = mask.height();
    constexpr float inf = 1e20f;
    std::vector<float> d(size_t(w) * h);
    for (int y = 0; y < h; ++y) {
        const uchar* row = mask.constScanLine(y);
        for (int x = 0; x < w; ++x)
            d[size_t(y) * w + x] = ((row[x] >= 128) == toInside) ? 0.0f : inf;
    }
    auto pass = [](float* f, int n, int stride, std::vector<float>& tmp, std::vector<int>& v, std::vector<float>& z) {
        tmp.resize(n);
        v.resize(n);
        z.resize(n + 1);
        for (int i = 0; i < n; ++i)
            tmp[i] = f[i * stride];
        int k = 0;
        v[0] = 0;
        z[0] = -inf;
        z[1] = inf;
        for (int q = 1; q < n; ++q) {
            float s = ((tmp[q] + float(q) * q) - (tmp[v[k]] + float(v[k]) * v[k])) / (2.0f * (q - v[k]));
            while (s <= z[k]) {
                --k;
                s = ((tmp[q] + float(q) * q) - (tmp[v[k]] + float(v[k]) * v[k])) / (2.0f * (q - v[k]));
            }
            ++k;
            v[k] = q;
            z[k] = s;
            z[k + 1] = inf;
        }
        k = 0;
        for (int q = 0; q < n; ++q) {
            while (z[k + 1] < q)
                ++k;
            const float dq = float(q - v[k]);
            f[q * stride] = dq * dq + tmp[v[k]];
        }
    };
    std::vector<float> tmp, z;
    std::vector<int> v;
    for (int x = 0; x < w; ++x)
        pass(d.data() + x, h, w, tmp, v, z);
    for (int y = 0; y < h; ++y)
        pass(d.data() + size_t(y) * w, w, 1, tmp, v, z);
    return d;
}

QPainterPath rectPath(QSize canvas)
{
    QPainterPath p;
    p.addRect(QRectF(QPointF(0, 0), QSizeF(canvas)));
    return p;
}

} // namespace

Selection Selection::fromPath(const QPainterPath& path, QSize canvas, bool antialias)
{
    if (path.isEmpty() || canvas.isEmpty())
        return {};

    QImage mask = emptyMask(canvas);
    {
        QPainter p(&mask);
        p.setRenderHint(QPainter::Antialiasing, antialias);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 255));
        p.drawPath(path);
    }
    const QRect bounds = path.boundingRect().toAlignedRect().intersected(QRect(QPoint(0, 0), canvas));
    if (bounds.isEmpty())
        return {};

    Selection s;
    s.d = std::make_shared<Data>();
    s.d->hasPath = true;
    s.d->path = path;
    s.d->mask = mask;
    s.d->bounds = bounds;
    return s;
}

Selection Selection::fromRect(const QRect& rect, QSize canvas)
{
    QPainterPath p;
    p.addRect(QRectF(rect.normalized()));
    return fromPath(p, canvas, false);
}

QPainterPath Selection::smoothOutline(const QImage& source)
{
    if (source.isNull())
        return {};
    const QImage mask = source.format() == QImage::Format_Alpha8 ? source : source.convertToFormat(QImage::Format_Alpha8);
    const QRect bounds = maskBounds(mask);
    return bounds.isEmpty() ? QPainterPath() : smoothContour(mask, bounds);
}

Selection Selection::fromMaskSmooth(const QImage& source)
{
    if (source.isNull())
        return {};
    const QImage mask = source.format() == QImage::Format_Alpha8 ? source : source.convertToFormat(QImage::Format_Alpha8);
    const QRect bounds = maskBounds(mask);
    if (bounds.isEmpty())
        return {};
    return fromPath(smoothContour(mask, bounds), mask.size(), true);
}

Selection Selection::fromMask(const QImage& source)
{
    if (source.isNull())
        return {};
    QImage mask = source.format() == QImage::Format_Alpha8 ? source : source.convertToFormat(QImage::Format_Alpha8);
    const QRect bounds = maskBounds(mask);
    if (bounds.isEmpty())
        return {};

    Selection s;
    s.d = std::make_shared<Data>();
    s.d->mask = mask;
    s.d->bounds = bounds;
    return s;
}

bool Selection::isRectangular() const
{
    if (!d || !d->hasPath)
        return false;
    const QPolygonF poly = d->path.toFillPolygon();
    if (poly.size() < 4 || poly.size() > 5)
        return false;
    const QRectF r = poly.boundingRect();
    auto near = [](qreal a, qreal b) { return std::abs(a - b) < 1e-6; };
    return std::all_of(poly.begin(), poly.end(), [&](const QPointF& pt) {
        return (near(pt.x(), r.left()) || near(pt.x(), r.right()))
            && (near(pt.y(), r.top()) || near(pt.y(), r.bottom()));
    });
}

const QPainterPath& Selection::path() const
{
    static const QPainterPath empty;
    return d ? d->path : empty;
}

const QImage& Selection::mask() const
{
    static const QImage empty;
    return d ? d->mask : empty;
}

int Selection::coverage(int x, int y) const
{
    if (!d)
        return 255;
    if (x < 0 || y < 0 || x >= d->mask.width() || y >= d->mask.height())
        return 0;
    return d->mask.constScanLine(y)[x];
}

const QVector<QLineF>& Selection::outline() const
{
    static const QVector<QLineF> empty;
    if (!d)
        return empty;
    if (d->outlineValid)
        return d->outline;

    // Bordes horizontales y verticales entre píxeles seleccionados (>= 128) y no
    // seleccionados, fusionando tramos consecutivos.
    const QImage& m = d->mask;
    const int w = m.width();
    const int h = m.height();
    auto sel = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < w && y < h && m.constScanLine(y)[x] >= 128;
    };

    // Cada tramo lleva el interior a su derecha según su sentido (en la pantalla, con y hacia
    // abajo): los horizontales con el interior debajo van de izquierda a derecha y con el interior
    // encima, al revés; los verticales con el interior a la izquierda bajan y con él a la derecha
    // suben. Así el lienzo dibuja el contorno en los píxeles de dentro.
    QVector<QLineF> lines;
    const QRect b = d->bounds.adjusted(-1, -1, 1, 1);
    for (int y = std::max(0, b.top()); y <= std::min(h, b.bottom() + 1); ++y) {
        int start = -1;
        bool below = false;
        auto flush = [&](int x) {
            if (start >= 0)
                lines.append(below ? QLineF(start, y, x, y) : QLineF(x, y, start, y));
            start = -1;
        };
        for (int x = std::max(0, b.left()); x <= std::min(w, b.right() + 1); ++x) {
            const bool edge = x < w && sel(x, y) != sel(x, y - 1);
            const bool in = edge && sel(x, y);
            if (start >= 0 && (!edge || in != below))
                flush(x);
            if (edge && start < 0) {
                start = x;
                below = in;
            }
        }
        flush(std::min(w, b.right() + 1));
    }
    for (int x = std::max(0, b.left()); x <= std::min(w, b.right() + 1); ++x) {
        int start = -1;
        bool right = false;
        auto flush = [&](int y) {
            if (start >= 0)
                lines.append(right ? QLineF(x, y, x, start) : QLineF(x, start, x, y));
            start = -1;
        };
        for (int y = std::max(0, b.top()); y <= std::min(h, b.bottom() + 1); ++y) {
            const bool edge = y < h && sel(x, y) != sel(x - 1, y);
            const bool in = edge && sel(x, y);
            if (start >= 0 && (!edge || in != right))
                flush(y);
            if (edge && start < 0) {
                start = y;
                right = in;
            }
        }
        flush(std::min(h, b.bottom() + 1));
    }
    d->outline = lines;
    d->outlineValid = true;
    return d->outline;
}

const QVector<QPolygonF>& Selection::contours() const
{
    static const QVector<QPolygonF> empty;
    if (!d)
        return empty;
    if (d->contoursValid)
        return d->contours;

    // Cada tramo de outline() va de esquina a esquina con el interior a su derecha: de donde acaba
    // uno sale otro (dos, si dos píxeles se tocan solo por la esquina), así que seguirlos siempre
    // vuelve al principio.
    const QVector<QLineF>& lines = outline();
    const qint64 stride = qint64(d->mask.width()) + 2;
    auto key = [stride](const QPointF& p) { return qint64(p.y()) * stride + qint64(p.x()); };
    // Tramos que salen de cada vértice (como mucho, dos).
    std::unordered_map<qint64, std::pair<int, int>> from;
    from.reserve(size_t(lines.size()));
    for (int i = 0; i < lines.size(); ++i) {
        auto [it, added] = from.try_emplace(key(lines[i].p1()), i, -1);
        if (!added)
            it->second.second = i;
    }
    std::vector<bool> used(size_t(lines.size()), false);
    QVector<QPolygonF> loops;
    for (int start = 0; start < lines.size(); ++start) {
        if (used[size_t(start)])
            continue;
        QPolygonF loop;
        int i = start;
        while (i >= 0 && !used[size_t(i)]) {
            used[size_t(i)] = true;
            loop << lines[i].p1();
            const auto next = from.find(key(lines[i].p2()));
            if (next == from.end())
                break;
            // Con dos salidas, la que gira a la derecha (hacia el interior): cada grupo de píxeles
            // lleva su propio contorno aunque se toquen por una esquina.
            const int a = next->second.first, b = next->second.second;
            auto free = [&](int k) { return k >= 0 && !used[size_t(k)]; };
            if (free(a) && free(b)) {
                const QPointF in = lines[i].p2() - lines[i].p1();
                auto turn = [&](int k) {
                    const QPointF out = lines[k].p2() - lines[k].p1();
                    return in.x() * out.y() - in.y() * out.x();
                };
                i = turn(a) >= turn(b) ? a : b;
            } else {
                i = free(a) ? a : free(b) ? b : -1;
            }
        }
        if (loop.size() >= 4)
            loops.append(loop);
    }
    d->contours = loops;
    d->contoursValid = true;
    return d->contours;
}

Selection Selection::combined(const Selection& other, SelectionMode mode) const
{
    if (mode == SelectionMode::Replace)
        return other;
    if (isEmpty()) {
        if (mode == SelectionMode::Union || mode == SelectionMode::Xor)
            return other;
        return {};
    }
    if (other.isEmpty()) {
        if (mode == SelectionMode::Intersect)
            return {};
        return *this;
    }

    const QSize canvas = canvasSize();
    if (isPathBased() && other.isPathBased()) {
        const QPainterPath& a = d->path;
        const QPainterPath& b = other.d->path;
        QPainterPath result;
        switch (mode) {
        case SelectionMode::Union: result = a.united(b); break;
        case SelectionMode::Exclude: result = a.subtracted(b); break;
        case SelectionMode::Intersect: result = a.intersected(b); break;
        case SelectionMode::Xor: result = a.subtracted(b).united(b.subtracted(a)); break;
        case SelectionMode::Replace: result = b; break;
        }
        return fromPath(result, canvas);
    }

    // Combinación píxel a píxel de las máscaras.
    QImage result = emptyMask(canvas);
    const QImage& ma = d->mask;
    const QImage& mb = other.d->mask;
    for (int y = 0; y < canvas.height(); ++y) {
        const uchar* ra = ma.constScanLine(y);
        const uchar* rb = mb.constScanLine(y);
        uchar* out = result.scanLine(y);
        for (int x = 0; x < canvas.width(); ++x) {
            const int a = ra[x];
            const int b = rb[x];
            int v = 0;
            switch (mode) {
            case SelectionMode::Union: v = std::max(a, b); break;
            case SelectionMode::Exclude: v = a * (255 - b) / 255; break;
            case SelectionMode::Intersect: v = std::min(a, b); break;
            case SelectionMode::Xor: v = std::abs(a - b); break;
            case SelectionMode::Replace: v = b; break;
            }
            out[x] = uchar(v);
        }
    }
    return fromMask(result);
}

Selection Selection::transformed(const QTransform& transform, bool smooth) const
{
    if (!d || transform.isIdentity())
        return *this;
    return transformedTo(transform, canvasSize(), smooth);
}

Selection Selection::transformedTo(const QTransform& transform, QSize canvas, bool smooth) const
{
    if (!d || canvas.isEmpty())
        return {};
    if (d->hasPath)
        return fromPath(transform.map(d->path), canvas);

    QImage result = emptyMask(canvas);
    {
        QPainter p(&result);
        p.setRenderHint(QPainter::SmoothPixmapTransform, smooth && (!transform.isAffine() || transform.isRotating()));
        p.setTransform(transform);
        p.drawImage(0, 0, d->mask);
    }
    return fromMask(result);
}

Selection Selection::placed(QPoint offset, QSize canvas) const
{
    if (!d || canvas.isEmpty())
        return {};
    if (d->hasPath)
        return fromPath(d->path.translated(offset), canvas);
    QImage result = emptyMask(canvas);
    const QRect target = QRect(offset, d->mask.size()).intersected(result.rect());
    for (int y = target.top(); y <= target.bottom(); ++y)
        std::memcpy(result.scanLine(y) + target.left(), d->mask.constScanLine(y - offset.y()) + (target.left() - offset.x()),
                    size_t(target.width()));
    return fromMask(result);
}

Selection Selection::inverted(QSize canvas) const
{
    if (!d)
        return {};
    if (d->hasPath)
        return fromPath(rectPath(canvas).subtracted(d->path), canvas);

    QImage result = d->mask.copy();
    for (int y = 0; y < result.height(); ++y) {
        uchar* row = result.scanLine(y);
        for (int x = 0; x < result.width(); ++x)
            row[x] = uchar(255 - row[x]);
    }
    return fromMask(result);
}

QString Selection::toJson() const
{
    QList<QPolygonF> polygons;
    if (d && d->hasPath) {
        polygons = d->path.toFillPolygons();
    } else if (d) {
        const QImage& m = d->mask;
        struct Run {
            int x0, x1, y0;
        };
        QList<Run> open;
        auto flush = [&](const Run& r, int yEnd) {
            polygons.append(QPolygonF(QRectF(QPointF(r.x0, r.y0), QPointF(r.x1, yEnd))));
        };
        for (int y = d->bounds.top(); y <= d->bounds.bottom() + 1; ++y) {
            QList<std::pair<int, int>> runs;
            if (y <= d->bounds.bottom()) {
                const uchar* row = m.constScanLine(y);
                int x = d->bounds.left();
                while (x <= d->bounds.right()) {
                    while (x <= d->bounds.right() && row[x] < 128)
                        ++x;
                    const int start = x;
                    while (x <= d->bounds.right() && row[x] >= 128)
                        ++x;
                    if (x > start)
                        runs.append({start, x});
                }
            }
            QList<Run> next;
            for (const Run& r : std::as_const(open)) {
                const auto it = std::find(runs.begin(), runs.end(), std::make_pair(r.x0, r.x1));
                if (it != runs.end()) {
                    next.append(r);
                    runs.erase(it);
                } else {
                    flush(r, y);
                }
            }
            for (const auto& [x0, x1] : runs)
                next.append({x0, x1, y});
            open = next;
        }
    }

    QJsonArray list;
    for (const QPolygonF& poly : std::as_const(polygons)) {
        QStringList coords;
        for (const QPointF& pt : poly)
            coords << QString::number(pt.x(), 'g', 10) << QString::number(pt.y(), 'g', 10);
        list.append(coords.join(QLatin1Char(',')));
    }
    QJsonObject obj;
    obj.insert(QStringLiteral("polygonList"), list);
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented));
}

Selection Selection::fromJson(const QString& json, QSize canvas, bool* ok)
{
    if (ok)
        *ok = false;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    const QJsonArray list = doc.object().value(QStringLiteral("polygonList")).toArray();
    if (!doc.isObject() || list.isEmpty())
        return {};
    QPainterPath path;
    for (const QJsonValue& v : list) {
        const QStringList parts = v.toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
        QPolygonF poly;
        for (int i = 0; i + 1 < parts.size(); i += 2)
            poly << QPointF(parts[i].trimmed().toDouble(), parts[i + 1].trimmed().toDouble());
        if (poly.size() >= 3) {
            path.addPolygon(poly);
            path.closeSubpath();
        }
    }
    if (path.isEmpty())
        return {};
    if (ok)
        *ok = true;
    return fromPath(path, canvas);
}

Selection Selection::grown(double radius) const
{
    if (!d || radius == 0)
        return *this;
    const QImage& source = d->mask;
    const int w = source.width(), h = source.height();
    // Al ampliar cuenta la distancia a lo seleccionado; al reducir, a lo no seleccionado.
    const bool grow = radius > 0;
    const double r = std::abs(radius);
    const std::vector<float> dist = squaredDistance(source, grow);
    QImage result = emptyMask(source.size());
    for (int y = 0; y < h; ++y) {
        uchar* out = result.scanLine(y);
        for (int x = 0; x < w; ++x) {
            const double dd = std::sqrt(double(dist[size_t(y) * w + x]));
            const double coverage = grow ? std::clamp(r - dd + 1.0, 0.0, 1.0) : std::clamp(dd - r, 0.0, 1.0);
            out[x] = uchar(std::lround(coverage * 255));
        }
    }
    return fromMask(result);
}

Selection Selection::feathered(double radius) const
{
    if (!d || radius <= 0)
        return *this;
    const QImage& source = d->mask;
    const int w = source.width(), h = source.height();
    const double sigma = radius / 2.0;
    const int half = int(std::ceil(sigma * 3));
    std::vector<float> kernel(size_t(2 * half + 1));
    float sum = 0;
    for (int i = -half; i <= half; ++i)
        sum += kernel[size_t(i + half)] = float(std::exp(-(i * i) / (2 * sigma * sigma)));
    for (float& k : kernel)
        k /= sum;
    std::vector<float> a(size_t(w) * h), b(size_t(w) * h);
    for (int y = 0; y < h; ++y) {
        const uchar* row = source.constScanLine(y);
        for (int x = 0; x < w; ++x)
            a[size_t(y) * w + x] = row[x];
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float acc = 0;
            for (int i = -half; i <= half; ++i)
                acc += kernel[size_t(i + half)] * a[size_t(y) * w + std::clamp(x + i, 0, w - 1)];
            b[size_t(y) * w + x] = acc;
        }
    QImage result = emptyMask(source.size());
    for (int y = 0; y < h; ++y) {
        uchar* out = result.scanLine(y);
        for (int x = 0; x < w; ++x) {
            float acc = 0;
            for (int i = -half; i <= half; ++i)
                acc += kernel[size_t(i + half)] * b[size_t(std::clamp(y + i, 0, h - 1)) * w + x];
            out[x] = uchar(std::clamp(std::lround(acc), 0L, 255L));
        }
    }
    return fromMask(result);
}
