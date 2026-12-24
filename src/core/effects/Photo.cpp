// Efectos > Foto y Efectos > Objeto

#include "core/Raster.h"
#include "core/Resample.h"
#include "core/effects/EffectUtils.h"

#include <cstring>
#include <limits>

namespace fx {

namespace {

void renderGlow(const RenderArgs& a)
{
    const QImage blurred = tentBlur(a.src, a.roi, std::max(1, int(std::lround(dval(a.values, "radius")))), a.cancel);
    if (blurred.isNull())
        return;
    const BrightnessContrast bc(ival(a.values, "brightness"), ival(a.values, "contrast"));
    const ConstPixels in(a.src), bl(blurred);
    const Pixels out(a.dst);
    forRows(a, [&](int y) {
        const QRgb* s = in.row(y);
        const QRgb* b = bl.row(y - a.roi.top());
        QRgb* d = out.row(y);
        for (int x = a.roi.left(); x <= a.roi.right(); ++x) {
            const QRgb top = bc.apply(qUnpremultiply(b[x - a.roi.left()]));
            d[x] = qPremultiply(blendStraight(qUnpremultiply(s[x]), top, opScreen));
        }
    });
}

void renderRedEye(const RenderArgs& a)
{
    // UnaryPixelOps.RedEyeRemove de Paint.NET. Paint.NET 5 tiene un solo control, "Fuerza": 3
    // equivale a la tolerancia 70 y la saturación 90 %.
    const double force = dval(a.values, "force");
    const int tolerance = int(std::lround(100 - 10 * force));
    const double strength = std::clamp(1.2 - 0.1 * force, 0.0, 1.0);
    mapStraight(a, [&](QRgb c) {
        const int r = qRed(c), g = qGreen(c), b = qBlue(c);
        const int mx = std::max({r, g, b}), mn = std::min({r, g, b});
        const int saturation = (mx == 0 || mx == mn) ? 0 : int((mx - mn) * 255.0 / mx);
        const int difference = r - std::max(b, g);
        if (difference > tolerance && saturation > 100) {
            const double i = 255.0 * intensityF(c);
            return qRgba(int(i * strength), g, b, qAlpha(c));
        }
        return c;
    });
}

void renderSharpen(const RenderArgs& a)
{
    // SharpenEffect de Paint.NET: se aleja de la mediana local. Con Umbral solo se refuerzan
    // las diferencias mayores (no el ruido de zonas lisas).
    const int threshold = int(std::lround(dval(a.values, "threshold") * 2.55));
    localHistogram(a, std::max(1, int(std::lround(dval(a.values, "amount")))), [threshold](QRgb c, const LocalHistogram& h) {
        const QRgb median = histogramPercentile(h, 50);
        if (threshold > 0) {
            const int diff = std::max({std::abs(qRed(c) - qRed(median)), std::abs(qGreen(c) - qGreen(median)),
                                       std::abs(qBlue(c) - qBlue(median))});
            if (diff < threshold)
                return c;
        }
        return lerpStraight(c, median, -0.5);
    });
}

void renderSoftenPortrait(const RenderArgs& a)
{
    const double softness = dval(a.values, "softness");
    const int lighting = ival(a.values, "lighting");
    const int warmth = ival(a.values, "warmth");
    const QImage blurred = tentBlur(a.src, a.roi, int(std::lround(softness * 3)), a.cancel);
    if (blurred.isNull())
        return;
    const BrightnessContrast bc(lighting, -lighting / 2);
    const double redAdjust = 1.0 + warmth / 100.0, blueAdjust = 1.0 - warmth / 100.0;
    const ConstPixels in(a.src), bl(blurred);
    const Pixels out(a.dst);
    forRows(a, [&](int y) {
        const QRgb* s = in.row(y);
        const QRgb* b = bl.row(y - a.roi.top());
        QRgb* d = out.row(y);
        for (int x = a.roi.left(); x <= a.roi.right(); ++x) {
            const QRgb su = qUnpremultiply(s[x]);
            const int i = intensity(su);
            const QRgb grey = qRgba(clamp255(int(i * redAdjust)), i, clamp255(int(i * blueAdjust)), qAlpha(su));
            const QRgb top = bc.apply(qUnpremultiply(b[x - a.roi.left()]));
            d[x] = qPremultiply(blendStraight(grey, top, opOverlay));
        }
    });
}

void renderStraighten(const RenderArgs& a)
{
    // Gira alrededor del centro y amplía lo justo para cubrir toda la selección.
    const double angle = dval(a.values, "angle");
    const double th = std::abs(angle) * M_PI / 180.0;
    const double w = a.roi.width(), h = a.roi.height();
    const double s = std::max((w * std::cos(th) + h * std::sin(th)) / w, (w * std::sin(th) + h * std::cos(th)) / h);
    const QPointF c = QRectF(a.roi).center();
    QTransform t;
    t.translate(c.x(), c.y());
    t.rotate(angle);
    t.scale(s, s);
    t.translate(-c.x(), -c.y());
    const Resample::Interpolation interp = ival(a.values, "sampling") == 0   ? Resample::Interpolation::Bicubic
                                         : ival(a.values, "sampling") == 1 ? Resample::Interpolation::Bilinear
                                                                            : Resample::Interpolation::NearestNeighbor;
    for (int y = a.roi.top(); y <= a.roi.bottom(); ++y)
        std::memset(a.dst.scanLine(y) + a.roi.left() * 4, 0, size_t(a.roi.width()) * 4);
    const QImage region = a.src.copy(a.roi);
    Resample::drawTransformed(a.dst, region, QTransform::fromTranslate(a.roi.left(), a.roi.top()) * t, interp, a.roi);
    if (a.ctx.progress)
        a.ctx.progress->done = a.ctx.progress->total.load();
}

void renderVignette(const RenderArgs& a)
{
    // VignetteEffect de Paint.NET (en luz lineal).
    const QPointF off = pval(a.values, "offset");
    const double amount = dval(a.values, "amount");
    const double amount1 = 1.0 - amount;
    const double xc = a.roi.left() + a.roi.width() * (1 + off.x()) * 0.5;
    const double yc = a.roi.top() + a.roi.height() * (1 + off.y()) * 0.5;
    double radius = std::max(a.roi.width(), a.roi.height()) * 0.5 * dval(a.values, "radius");
    radius *= radius;
    const double radiusR = M_PI / (8 * radius);
    std::array<double, 256> lin;
    for (int i = 0; i < 256; ++i)
        lin[size_t(i)] = toLinear(i);
    const ConstPixels in(a.src);
    const Pixels out(a.dst);
    forRows(a, [&](int y) {
        const double iy2 = (y - yc) * (y - yc);
        const QRgb* s = in.row(y);
        QRgb* d = out.row(y);
        for (int x = a.roi.left(); x <= a.roi.right(); ++x) {
            const double ix = x - xc;
            const double dd = (iy2 + ix * ix) * radiusR;
            double factor = std::cos(dd);
            if (factor <= 0 || dd > M_PI) {
                factor = amount1;
            } else {
                factor *= factor;
                factor *= factor;
                factor = amount1 + amount * factor;
            }
            const QRgb u = qUnpremultiply(s[x]);
            d[x] = qPremultiply(qRgba(toSrgb(lin[size_t(qRed(u))] * factor), toSrgb(lin[size_t(qGreen(u))] * factor),
                                      toSrgb(lin[size_t(qBlue(u))] * factor), qAlpha(u)));
        }
    });
}

void renderDropShadow(const RenderArgs& a)
{
    // Sombra: el alfa del objeto desplazado, desenfocado y teñido, debajo del objeto.
    const int blur = int(std::lround(dval(a.values, "radius")));
    const double distanceF = dval(a.values, "distance");
    const int distance = int(std::ceil(distanceF));
    const double ang = -dval(a.values, "angle") * M_PI / 180.0;
    const QPoint offset(int(std::lround(std::cos(ang) * distanceF)), int(std::lround(std::sin(ang) * distanceF)));
    const QColor color = cval(a.values, "color");
    const int opacity = int(std::lround(dval(a.values, "opacity") * 255));
    const bool onlyShadow = bval(a.values, "only");

    // Silueta (alfa) desplazada sobre la región necesaria.
    const int margin = tentMargin(blur) + distance + 1;
    const QRect big = a.roi.adjusted(-margin, -margin, margin, margin).intersected(a.src.rect());
    QImage silhouette(big.size(), QImage::Format_ARGB32_Premultiplied);
    silhouette.fill(Qt::transparent);
    const ConstPixels in(a.src);
    for (int y = 0; y < big.height(); ++y) {
        QRgb* row = reinterpret_cast<QRgb*>(silhouette.scanLine(y));
        const int sy = big.top() + y - offset.y();
        if (sy < 0 || sy >= in.h)
            continue;
        for (int x = 0; x < big.width(); ++x) {
            const int sx = big.left() + x - offset.x();
            if (sx >= 0 && sx < in.w) {
                const int al = qAlpha(in.at(sx, sy));
                row[x] = qRgba(al, al, al, al);
            }
        }
    }
    const QImage blurred = tentBlur(silhouette, QRect(a.roi.topLeft() - big.topLeft(), a.roi.size()), blur, a.cancel);
    if (blurred.isNull())
        return;
    const ConstPixels sh(blurred);
    const Pixels out(a.dst);
    forRows(a, [&](int y) {
        const QRgb* s = in.row(y);
        const QRgb* b = sh.row(y - a.roi.top());
        QRgb* d = out.row(y);
        for (int x = a.roi.left(); x <= a.roi.right(); ++x) {
            const int al = qAlpha(b[x - a.roi.left()]) * opacity / 255 * color.alpha() / 255;
            const QRgb shadow = qPremultiply(qRgba(color.red(), color.green(), color.blue(), al));
            d[x] = onlyShadow ? shadow : overPixel(shadow, s[x]);
        }
    });
}

// Cuánto cubre (0-255) cada píxel de 'area' la forma de 'alpha' (el alfa de los píxeles de 'region')
// agrandada 'grow' píxeles, con el borde suave: el máximo, entre los píxeles q con alfa, de
// grow + alfa(q) - distancia a q. (Un píxel cubierto a medias tiene el borde en su centro; uno
// entero, medio píxel más allá.) Con la distancia al píxel con alfa más cercano se sabe ya qué queda
// dentro y qué fuera; solo en el borde, de un par de píxeles, se buscan los que cubren más. Devuelve
// una imagen con esa cobertura en los cuatro canales.
QImage grownCoverage(const std::vector<uchar>& alpha, const QRect& region, const QRect& area, double grow, const std::atomic_bool& cancel)
{
    const int w = region.width(), h = region.height(), limit = int(std::ceil(grow)) + 1;
    constexpr qint16 kNone = std::numeric_limits<qint16>::max();
    // En cada columna, a cuántas filas está el más cercano (kNone: a más de 'limit').
    std::vector<qint16> nearRow(size_t(w) * size_t(h), kNone);
    parallelRows(0, w, [&](int x0, int x1) {
        for (int y = 0; y < h && !cancel; ++y) {
            const uchar* a = alpha.data() + size_t(y) * size_t(w);
            qint16* row = nearRow.data() + size_t(y) * size_t(w);
            for (int x = x0; x < x1; ++x) {
                const qint16 up = y > 0 ? row[x - w] : kNone;
                row[x] = a[x] ? qint16(0) : up != kNone && up > -limit ? qint16(up - 1) : kNone;
            }
        }
        for (int y = h - 2; y >= 0 && !cancel; --y) {
            qint16* row = nearRow.data() + size_t(y) * size_t(w);
            for (int x = x0; x < x1; ++x) {
                const qint16 down = row[x + w];
                if (down != kNone && down >= 0 && down < limit && down + 1 < std::abs(int(row[x])))
                    row[x] = qint16(down + 1);
            }
        }
    }, 64);

    QImage out(area.size(), QImage::Format_ARGB32_Premultiplied);
    const Pixels cover(out);
    const int left = area.left() - region.left(), top = area.top() - region.top();
    parallelRows(0, area.height(), [&](int r0, int r1) {
        // Las columnas más cercanas: la envolvente inferior de las parábolas (x - q)² + filas(q)².
        std::vector<int> hull(static_cast<size_t>(w));
        std::vector<double> from(static_cast<size_t>(w));
        for (int r = r0; r < r1 && !cancel; ++r) {
            const int y = top + r;
            const qint16* row = nearRow.data() + size_t(y) * size_t(w);
            int n = 0;
            for (int q = 0; q < w; ++q) {
                if (row[q] == kNone)
                    continue;
                const double fq = double(row[q]) * row[q] + double(q) * q;
                double start = 0;
                while (n > 0) {
                    const int v = hull[size_t(n - 1)];
                    start = (fq - (double(row[v]) * row[v] + double(v) * v)) / (2.0 * (q - v));
                    if (start > from[size_t(n - 1)])
                        break;
                    --n;
                }
                hull[size_t(n)] = q;
                from[size_t(n)] = n == 0 ? -1.0 : start;
                ++n;
            }
            QRgb* d = cover.row(r);
            for (int c = 0, i = 0; c < area.width(); ++c) {
                const int x = left + c;
                while (i + 1 < n && from[size_t(i + 1)] < x)
                    ++i;
                double nearest = grow + 1; // a partir de aquí no llega nada
                double best = -nearest;
                if (n > 0) {
                    const int q = hull[size_t(i)];
                    nearest = std::hypot(q - x, row[q]);
                    best = alpha[size_t(y + row[q]) * size_t(w) + size_t(q)] / 255.0 - nearest;
                }
                if (grow + best < 1) {
                    // Los que pueden cubrir más: a menos de un píxel más lejos (el alfa no da para más).
                    double farthest = std::min(1 - best, grow + 1);
                    const int reach = nearest < farthest ? int(farthest) : -1;
                    for (int dy = -std::min(reach, y); dy <= std::min(reach, h - 1 - y); ++dy) {
                        const double outer = farthest * farthest - dy * dy, inner = nearest * nearest - dy * dy;
                        if (outer <= 0)
                            continue;
                        const uchar* line = alpha.data() + size_t(y + dy) * size_t(w);
                        for (int dx = inner > 0 ? int(std::sqrt(inner)) : 0, end = int(std::sqrt(outer)); dx <= end; ++dx) {
                            const int al = std::max(x >= dx ? line[x - dx] : 0, x + dx < w ? line[x + dx] : 0);
                            if (al)
                                best = std::max(best, al / 255.0 - std::sqrt(double(dx * dx + dy * dy)));
                        }
                        farthest = std::min(farthest, 1 - best);
                    }
                }
                const int v = clamp255(int(std::floor((grow + best) * 255 + 0.5)));
                d[c] = qRgba(v, v, v, v);
            }
        }
    });
    return cancel ? QImage() : out;
}

// Contorno del objeto: un trazo alrededor de lo que tiene píxeles en la capa (un texto, un recorte...).
void renderObjectOutline(const RenderArgs& a)
{
    const double width = dval(a.values, "width");
    const int position = ival(a.values, "position");
    const int blur = int(std::lround(dval(a.values, "blur")));
    const QColor color = cval(a.values, "color");
    const bool only = bval(a.values, "only");
    const double outside = position == 0 ? width : position == 1 ? width / 2 : 0;
    const double inside = width - outside;

    const ConstPixels in(a.src);
    // Lo de fuera de la imagen cuenta como vacío: por dentro, el contorno sigue también sus bordes.
    const QRect everything = a.src.rect().adjusted(-1, -1, 1, 1);
    const int soft = blur > 0 ? tentMargin(blur) : 0;
    const QRect area = a.roi.adjusted(-soft, -soft, soft, soft).intersected(everything);
    auto mask = [&](double grow, bool inverted) {
        const int margin = int(std::ceil(grow)) + 2;
        const QRect region = area.adjusted(-margin, -margin, margin, margin).intersected(everything);
        std::vector<uchar> alpha(size_t(region.width()) * size_t(region.height()));
        parallelRows(0, region.height(), [&](int r0, int r1) {
            for (int r = r0; r < r1; ++r) {
                uchar* row = alpha.data() + size_t(r) * size_t(region.width());
                const int y = region.top() + r;
                for (int c = 0; c < region.width(); ++c) {
                    const int x = region.left() + c;
                    const int al = x >= 0 && y >= 0 && x < in.w && y < in.h ? qAlpha(in.at(x, y)) : 0;
                    row[c] = uchar(inverted ? 255 - al : al);
                }
            }
        }, 64);
        const QImage cover = grownCoverage(alpha, region, area, grow, a.cancel);
        return cover.isNull() ? cover : tentBlur(cover, QRect(a.roi.topLeft() - area.topLeft(), a.roi.size()), blur, a.cancel);
    };
    const QImage outer = outside > 0 ? mask(outside, false) : QImage();
    const QImage inner = inside > 0 ? mask(inside, true) : QImage();
    if (a.cancel)
        return;
    const Pixels out(a.dst);
    auto stroke = [&](const QImage& cover, int x, int y) {
        const int al = cover.isNull() ? 0 : qAlpha(ConstPixels(cover).at(x - a.roi.left(), y - a.roi.top()));
        return qPremultiply(qRgba(color.red(), color.green(), color.blue(), al * color.alpha() / 255));
    };
    forRows(a, [&](int y) {
        const QRgb* s = in.row(y);
        QRgb* d = out.row(y);
        for (int x = a.roi.left(); x <= a.roi.right(); ++x) {
            const int al = qAlpha(s[x]);
            // Por fuera, debajo del objeto; por dentro, encima de él y con su transparencia.
            const QRgb below = stroke(outer, x, y), above = scalePixel(stroke(inner, x, y), al);
            if (only) {
                d[x] = overPixel(scalePixel(below, 255 - al), above);
                continue;
            }
            const int keep = 255 - qAlpha(stroke(inner, x, y));
            const QRgb kept = scalePixel(s[x], keep);
            const QRgb object = qRgba(std::min(al, qRed(kept) + qRed(above)), std::min(al, qGreen(kept) + qGreen(above)),
                                      std::min(al, qBlue(kept) + qBlue(above)), al);
            d[x] = overPixel(below, object);
        }
    });
}

} // namespace

void registerPhoto(QList<const Effect*>& list)
{
    using P = EffectParam;
    auto add = [&](SimpleEffect::Def def) { list.append(new SimpleEffect(std::move(def))); };
    add({"glow", QObject::tr("Resplandor"), catPhoto(), {}, {},
         {P::real("radius", QObject::tr("Radio"), 1, 20, 6, 1),
          P::integer("brightness", QObject::tr("Brillo"), -100, 100, 10),
          P::integer("contrast", QObject::tr("Contraste"), -100, 100, 10)},
         renderGlow});
    {
        SimpleEffect::Def redeye{"redeye", QObject::tr("Eliminar ojos rojos"), catPhoto(), {}, {},
                                 {P::integer("force", QObject::tr("Fuerza"), 1, 5, 3)}, renderRedEye};
        redeye.note = QObject::tr("Para obtener mejores resultados, utilice primero las herramientas de selección para "
                                  "seleccionar cada ojo.");
        add(redeye);
    }
    add({"sharpen", QObject::tr("Enfocar"), catPhoto(), {}, {},
         {P::real("amount", QObject::tr("Cantidad"), 1, 20, 2, 2), P::real("threshold", QObject::tr("Umbral"), 0, 100, 0, 2)},
         renderSharpen});
    add({"softenportrait", QObject::tr("Suavizado de retrato"), catPhoto(), {}, {},
         {P::real("softness", QObject::tr("Suavizado"), 0, 10, 5, 1), P::integer("lighting", QObject::tr("Iluminación"), -20, 20, 0),
          P::integer("warmth", QObject::tr("Temperatura"), 0, 20, 10)},
         renderSoftenPortrait});
    add({"straighten", QObject::tr("Enderezar"), catPhoto(), "transform-rotate", {},
         {P::angle("angle", QObject::tr("Ángulo"), -45, 45, 0),
          P::choice("sampling", QObject::tr("Muestreo"),
                    {QObject::tr("Bicúbico"), QObject::tr("Bilineal"), QObject::tr("Vecino más próximo")}, 0)},
         renderStraighten});
    add({"vignette", QObject::tr("Viñeta"), catPhoto(), {}, {},
         {P::offset("offset", QObject::tr("Centrar")), P::real("radius", QObject::tr("Radio"), 0.1, 4, 0.5, 2),
          P::real("amount", QObject::tr("Intensidad"), 0, 1, 1, 2)},
         renderVignette});
}

void registerObject(QList<const Effect*>& list)
{
    using P = EffectParam;
    SimpleEffect::Def def{"dropshadow", QObject::tr("Sombra paralela"), catObject(), {}, {},
                          {P::real("radius", QObject::tr("Radio de sombra"), 0, 100, 10, 1),
                           P::real("distance", QObject::tr("Distancia"), 0, 100, 10, 1),
                           P::angle("angle", QObject::tr("Ángulo"), -180, 180, -45),
                           P::real("opacity", QObject::tr("Opacidad"), 0, 1, 0.75, 2),
                           P::color("color", QObject::tr("Color"), P::ColorDefault::Black),
                           P::boolean("only", QObject::tr("Solo proyectar sombra"), false)},
                          renderDropShadow};
    def.note = QObject::tr("Este efecto requiere una capa con transparencia. Asegúrese de que el objeto para el que desea "
                           "una sombra paralela esté en su propia capa.");
    list.append(new SimpleEffect(std::move(def)));

    // Como «Outline Object» de los complementos de Paint.NET, para el trazo de un texto.
    SimpleEffect::Def outline{"outlineobject", QObject::tr("Contorno del objeto"), catObject(), {}, {},
                              {P::real("width", QObject::tr("Ancho"), 0.5, 100, 5, 1),
                               P::choice("position", QObject::tr("Posición"),
                                         {QObject::tr("Por fuera"), QObject::tr("Centrado"), QObject::tr("Por dentro")}, 0),
                               P::real("blur", QObject::tr("Desenfoque"), 0, 100, 0, 1),
                               P::color("color", QObject::tr("Color"), P::ColorDefault::Black),
                               P::boolean("only", QObject::tr("Solo el contorno"), false)},
                              renderObjectOutline};
    outline.note = QObject::tr("Este efecto requiere una capa con transparencia. Asegúrese de que el texto o el objeto al que "
                               "desea poner un contorno esté en su propia capa.");
    list.append(new SimpleEffect(std::move(outline)));
}

} // namespace fx
