// Menú Ajustes: correcciones de color que no mueven píxeles.

#include "core/effects/EffectUtils.h"

namespace fx {

namespace {

using Lut = std::array<uint8_t, 256>;

void applyLuts(const RenderArgs& a, const Lut& lr, const Lut& lg, const Lut& lb)
{
    mapStraight(a, [&](QRgb c) { return qRgba(lr[qRed(c)], lg[qGreen(c)], lb[qBlue(c)], qAlpha(c)); });
}

// --- Ajustes --------------------------------------------------------------------

void renderBlackWhite(const RenderArgs& a)
{
    mapStraight(a, [](QRgb c) {
        const int i = intensity(c);
        return qRgba(i, i, i, qAlpha(c));
    });
}

void renderBrightnessContrast(const RenderArgs& a)
{
    const BrightnessContrast bc(ival(a.values, "brightness"), ival(a.values, "contrast"));
    mapStraight(a, [&](QRgb c) { return bc.apply(c); });
}

void renderCurves(const RenderArgs& a)
{
    const CurvesValue cv = a.values.value(QStringLiteral("curves")).value<CurvesValue>();
    if (cv.mode == CurvesValue::Luminosity) {
        const Lut lum = cv.lut(0);
        mapStraight(a, [&](QRgb c) {
            const int i = intensity(c);
            const int diff = lum[size_t(i)] - i;
            return qRgba(clamp255(qRed(c) + diff), clamp255(qGreen(c) + diff), clamp255(qBlue(c) + diff), qAlpha(c));
        });
        return;
    }
    applyLuts(a, cv.lut(1), cv.lut(2), cv.lut(3));
}

void renderExposure(const RenderArgs& a)
{
    const double factor = std::pow(2.0, dval(a.values, "exposure"));
    Lut lut;
    for (int i = 0; i < 256; ++i)
        lut[size_t(i)] = uint8_t(toSrgb(toLinear(i) * factor));
    applyLuts(a, lut, lut, lut);
}

std::any prepareLocalLuminance(const QImage& src, const QRect& roi, const ParamValues& v, const EffectContext&)
{
    // Luminosidad media del entorno de cada píxel. El radio va en % del lado mayor de la zona
    // (1,25 por defecto, como Paint.NET).
    std::atomic_bool never{false};
    const int px = std::max(1, int(std::lround(dval(v, "radius") / 100.0 * std::max(roi.width(), roi.height()))));
    return tentBlur(src, roi, px, never);
}

void renderHighlightsShadows(const RenderArgs& a)
{
    const QImage blurred = std::any_cast<QImage>(a.state);
    const double shadows = ival(a.values, "shadows") / 100.0;
    const double highlights = ival(a.values, "highlights") / 100.0;
    const double clarity = ival(a.values, "clarity") / 100.0;
    const ConstPixels in(a.src), bl(blurred);
    const Pixels out(a.dst);
    forRows(a, [&](int y) {
        const QRgb* s = in.row(y);
        const QRgb* b = bl.row(y - a.roi.top());
        QRgb* d = out.row(y);
        for (int x = a.roi.left(); x <= a.roi.right(); ++x) {
            if (qAlpha(s[x]) == 0) {
                d[x] = 0;
                continue;
            }
            const QRgb u = qUnpremultiply(s[x]);
            const double local = intensityF(qUnpremultiply(b[x - a.roi.left()]));
            const double localLin = toLinear(int(std::lround(local * 255)));
            const double wShadow = std::pow(1.0 - local, 2.0);
            const double wHighlight = std::pow(local, 2.0);
            const double wMid = 4.0 * local * (1.0 - local);
            auto ch = [&](int c) {
                double l = toLinear(c);
                if (shadows > 0)
                    l += (1 - l) * shadows * 1.5 * wShadow * (1 - l);
                else
                    l *= 1.0 + shadows * wShadow;
                if (highlights > 0)
                    l += (1 - l) * highlights * wHighlight;
                else
                    l *= 1.0 + highlights * 0.75 * wHighlight;
                l += clarity * (l - localLin) * wMid;
                return toSrgb(std::clamp(l, 0.0, 1.0));
            };
            d[x] = qPremultiply(qRgba(ch(qRed(u)), ch(qGreen(u)), ch(qBlue(u)), qAlpha(u)));
        }
    });
}

void renderHueSaturation(const RenderArgs& a)
{
    // HueSaturationLightness de Paint.NET, con su HSV en coma flotante (h 0..360, s y v 0..1). Para
    // la vista previa en tiempo real: sin fmod ni floor, sin pasar por HSV si el matiz no cambia
    // (la ida y vuelta da el mismo color) y con un caché por hilo de los colores ya calculados (las
    // zonas de un mismo color se calculan una vez).
    const int hueDelta = ival(a.values, "hue");
    const int satFactor = ival(a.values, "saturation") * 1024 / 100;
    const int lightness = ival(a.values, "lightness");
    const int blendAlpha = std::abs(lightness) * 255 / 100;
    const int blendTo = lightness > 0 ? 255 : 0;
    const bool rotate = ((hueDelta % 360) + 360) % 360 != 0;
    auto compute = [&](int r, int g, int b) {
        r = clamp255(r);
        g = clamp255(g);
        b = clamp255(b);
        const int mx = std::max({r, g, b}), mn = std::min({r, g, b});
        if (rotate && mx != mn) {
            const double v = mx / 255.0, delta = (mx - mn) / 255.0, s = delta / v;
            const double rf = r / 255.0, gf = g / 255.0, bf = b / 255.0;
            double h;
            if (r == mx)
                h = (gf - bf) / delta;
            else if (g == mx)
                h = 2 + (bf - rf) / delta;
            else
                h = 4 + (rf - gf) / delta;
            h *= 60;
            if (h < 0)
                h += 360;
            // fmod(h + hueDelta + 720, 360) restando 360 (exacto).
            h = h + hueDelta + 720.0;
            while (h >= 360.0)
                h -= 360.0;
            const double hh = h / 60.0;
            const int k = int(hh);
            const double f = hh - k;
            const double p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
            double rr, gg, bb;
            switch (k) {
            case 0: rr = v, gg = t, bb = p; break;
            case 1: rr = q, gg = v, bb = p; break;
            case 2: rr = p, gg = v, bb = t; break;
            case 3: rr = p, gg = q, bb = v; break;
            case 4: rr = t, gg = p, bb = v; break;
            default: rr = v, gg = p, bb = q; break;
            }
            r = clamp255f(float(rr * 255));
            g = clamp255f(float(gg * 255));
            b = clamp255f(float(bb * 255));
        }
        if (lightness != 0) {
            auto mix = [&](int x) { return x + ((blendTo - x) * blendAlpha + 127) / 255; };
            r = mix(r);
            g = mix(g);
            b = mix(b);
        }
        return uint32_t((r << 16) | (g << 8) | b);
    };
    struct Cache {
        quint64 stamp = ~quint64(0);
        std::array<uint32_t, 1 << 14> keys;
        std::array<uint32_t, 1 << 14> values;
    };
    const quint64 stamp = (quint64(uint32_t(hueDelta + 1000)) << 40) | (quint64(uint32_t(satFactor)) << 16) | quint64(uint16_t(lightness + 1000));
    mapStraight(a, [&](QRgb c) {
        thread_local Cache cache;
        if (cache.stamp != stamp) {
            cache.stamp = stamp;
            cache.keys.fill(0xffffffffu);
        }
        const uint32_t rgb = c & 0xffffffu;
        const uint32_t slot = (rgb * 2654435761u) >> 18;
        if (cache.keys[slot] != rgb) {
            const int i = intensity(c);
            cache.keys[slot] = rgb;
            cache.values[slot] = compute((i * 1024 + (qRed(c) - i) * satFactor) >> 10, (i * 1024 + (qGreen(c) - i) * satFactor) >> 10,
                                         (i * 1024 + (qBlue(c) - i) * satFactor) >> 10);
        }
        return (c & 0xff000000u) | cache.values[slot];
    });
}

// Balance de color como el de GIMP: cada rango (sombras, medios tonos, luces) solo actúa en su
// zona de luminosidad; con "conservar la luminosidad" el resultado mantiene la del original.
void renderColorBalance(const RenderArgs& a)
{
    struct Range {
        double cr, mg, yb;
    };
    auto range = [&a](const char* prefix) {
        auto v = [&](const char* k) {
            return a.values.value(QLatin1String(prefix) + QLatin1String(k)).toInt() / 100.0;
        };
        return Range{v("CyanRed"), v("MagentaGreen"), v("YellowBlue")};
    };
    const Range shadows = range("shadows"), midtones = range("midtones"), highlights = range("highlights");
    const bool preserve = bval(a.values, "preserve");
    auto map = [](double value, double lightness, double s, double m, double h) {
        constexpr double ka = 0.25, kb = 0.333, scale = 0.7;
        s *= std::clamp((lightness - kb) / -ka + 0.5, 0.0, 1.0) * scale;
        m *= std::clamp((lightness - kb) / ka + 0.5, 0.0, 1.0) * std::clamp((lightness + kb - 1) / -ka + 0.5, 0.0, 1.0) * scale;
        h *= std::clamp((lightness + kb - 1) / ka + 0.5, 0.0, 1.0) * scale;
        return std::clamp(value + s + m + h, 0.0, 1.0);
    };
    mapStraight(a, [&](QRgb c) {
        const QColor in(c);
        const double l = in.lightnessF();
        const double r = map(qRed(c) / 255.0, l, shadows.cr, midtones.cr, highlights.cr);
        const double g = map(qGreen(c) / 255.0, l, shadows.mg, midtones.mg, highlights.mg);
        const double b = map(qBlue(c) / 255.0, l, shadows.yb, midtones.yb, highlights.yb);
        QColor out = QColor::fromRgbF(float(r), float(g), float(b));
        if (preserve) {
            float h, sat, light;
            out.getHslF(&h, &sat, &light);
            out = QColor::fromHslF(h < 0 ? 0 : h, sat, float(l));
        }
        return qRgba(out.red(), out.green(), out.blue(), qAlpha(c));
    });
}

void renderInvertAlpha(const RenderArgs& a)
{
    mapStraight(a, [](QRgb c) { return qRgba(qRed(c), qGreen(c), qBlue(c), 255 - qAlpha(c)); });
}

void renderInvert(const RenderArgs& a)
{
    mapStraight(a, [](QRgb c) { return qRgba(255 - qRed(c), 255 - qGreen(c), 255 - qBlue(c), qAlpha(c)); });
}

void renderLevels(const RenderArgs& a)
{
    const LevelsValue lv = a.values.value(QStringLiteral("levels")).value<LevelsValue>();
    applyLuts(a, lv.lut(0), lv.lut(1), lv.lut(2));
}

std::any prepareAutoLevel(const QImage& src, const QRect& roi, const ParamValues&, const EffectContext&)
{
    return LevelsValue::automatic(src, roi);
}

void renderAutoLevel(const RenderArgs& a)
{
    const LevelsValue lv = std::any_cast<LevelsValue>(a.state);
    applyLuts(a, lv.lut(0), lv.lut(1), lv.lut(2));
}

Lut posterizeLevels(int count)
{
    // CalcLevels de Paint.NET.
    count = std::clamp(count, 2, 64);
    std::vector<uint8_t> t1(size_t(count), 0);
    for (int i = 1; i < count; ++i)
        t1[size_t(i)] = uint8_t((255 * i) / (count - 1));
    Lut levels{};
    int j = 0, k = 0;
    for (int i = 0; i < 256; ++i) {
        levels[size_t(i)] = t1[size_t(std::min(j, count - 1))];
        k += count;
        if (k > 255) {
            k -= 255;
            ++j;
        }
    }
    return levels;
}

void renderPosterize(const RenderArgs& a)
{
    // Cada canal solo si su casilla está marcada (también el alfa, como Paint.NET 5).
    auto lut = [&](const char* key, const char* on) {
        if (!a.values.value(QLatin1String(on), true).toBool()) {
            Lut identity;
            for (int i = 0; i < 256; ++i)
                identity[size_t(i)] = uint8_t(i);
            return identity;
        }
        return posterizeLevels(ival(a.values, key));
    };
    const Lut r = lut("red", "redOn"), g = lut("green", "greenOn"), b = lut("blue", "blueOn"), al = lut("alpha", "alphaOn");
    mapStraight(a, [&](QRgb c) {
        return qRgba(r[size_t(qRed(c))], g[size_t(qGreen(c))], b[size_t(qBlue(c))], al[size_t(qAlpha(c))]);
    });
}

void renderSepia(const RenderArgs& a)
{
    // Desaturar + Niveles con gamma (R 0,8 / G 1,0 / B 1,2), como Paint.NET.
    const double k = ival(a.values, "intensity") / 50.0;
    LevelsValue lv;
    lv.gamma = {std::pow(0.8, std::max(1.0, k)), 1.0, std::pow(1.2, std::max(1.0, k))};
    const Lut lr = lv.lut(0), lg = lv.lut(1), lb = lv.lut(2);
    mapStraight(a, [&](QRgb c) {
        const int i = intensity(c);
        const QRgb sepia = qRgba(lr[size_t(i)], lg[size_t(i)], lb[size_t(i)], qAlpha(c));
        return k >= 1 ? sepia : lerpStraight(c, sepia, k);
    });
}

void renderTemperatureTint(const RenderArgs& a)
{
    const double t = ival(a.values, "temperature") / 100.0;
    const double tint = ival(a.values, "tint") / 100.0;
    const double gr = 1.0 + 0.35 * t + 0.10 * tint;
    const double gg = 1.0 - 0.25 * tint;
    const double gb = 1.0 - 0.35 * t + 0.10 * tint;
    Lut lr, lg, lb;
    for (int i = 0; i < 256; ++i) {
        const double l = toLinear(i);
        lr[size_t(i)] = uint8_t(toSrgb(l * gr));
        lg[size_t(i)] = uint8_t(toSrgb(l * gg));
        lb[size_t(i)] = uint8_t(toSrgb(l * gb));
    }
    applyLuts(a, lr, lg, lb);
}

} // namespace

void registerAdjustments(QList<const Effect*>& list)
{
    using P = EffectParam;
    auto add = [&](SimpleEffect::Def def, bool straight = true) {
        def.straight = straight;
        list.append(new SimpleEffect(std::move(def)));
    };
    auto key = [](const char* s) { return QKeySequence(QString::fromLatin1(s)); };

    add({"autolevel", QObject::tr("Nivel automático"), {}, "adjustlevels", key("Ctrl+Shift+L"), {}, renderAutoLevel,
         prepareAutoLevel});
    add({"blackwhite", QObject::tr("Blanco y negro"), {}, "color-mode-black-white", key("Ctrl+Shift+G"), {},
         renderBlackWhite});
    add({"brightness", QObject::tr("Brillo y contraste"), {}, "adjustrgb", key("Ctrl+Shift+T"),
         {P::integer("brightness", QObject::tr("Brillo"), -100, 100, 0),
          P::integer("contrast", QObject::tr("Contraste"), -100, 100, 0)},
         renderBrightnessContrast});
    add({"curves", QObject::tr("Curvas"), {}, "adjustcurves", key("Ctrl+Shift+M"), {P::curves("curves")}, renderCurves});
    add({"exposure", QObject::tr("Exposición"), {}, "brightness-high", {},
         {P::real("exposure", QString(), -5, 5, 0, 2)}, renderExposure});
    add({"highlightsshadows", QObject::tr("Iluminaciones y sombras"), {}, "contrast", {},
         {P::integer("highlights", QObject::tr("Iluminaciones"), -100, 100, 0),
          P::integer("shadows", QObject::tr("Sombras"), -100, 100, 0),
          P::integer("clarity", QObject::tr("Claridad"), -100, 100, 0),
          P::real("radius", QObject::tr("Radio"), 0.25, 20, 1.25, 2)},
         renderHighlightsShadows, prepareLocalLuminance},
        false);
    {
        P hue = P::integer("hue", QObject::tr("Matiz"), -180, 180, 0);
        hue.gradient = {QColor(0, 255, 255), QColor(0, 0, 255), QColor(255, 0, 255), QColor(255, 0, 0),
                        QColor(255, 255, 0), QColor(0, 255, 0), QColor(0, 255, 255)};
        P sat = P::integer("saturation", QObject::tr("Saturación"), 0, 200, 100);
        // Como en Paint.NET: los colores de Matiz, con el blanco de la falta de saturación a la
        // izquierda (lo pinta el deslizador).
        sat.gradient = hue.gradient;
        P light = P::integer("lightness", QObject::tr("Claridad"), -100, 100, 0);
        light.gradient = {QColor(0, 0, 0), QColor(128, 128, 128), QColor(255, 255, 255)};
        add({"huesat", QObject::tr("Matiz y saturación"), {}, "adjusthsl", key("Ctrl+Shift+U"), {hue, sat, light},
             renderHueSaturation});
    }
    {
        auto slider = [](const QString& tab, const char* key, const QString& label, QColor from, QColor to) {
            P p = P::integer(QString::fromLatin1(key), label, -100, 100, 0);
            p.gradient = {from, QColor(235, 235, 235), to};
            p.tab = tab;
            return p;
        };
        QList<P> params;
        const QList<std::pair<const char*, QString>> ranges{{"shadows", QObject::tr("Sombras")},
                                                            {"midtones", QObject::tr("Medios tonos")},
                                                            {"highlights", QObject::tr("Luces")}};
        for (const auto& [prefix, tab] : ranges) {
            const QString base = QString::fromLatin1(prefix);
            params << slider(tab, (base + QStringLiteral("CyanRed")).toLatin1().constData(), QObject::tr("Cian ↔ rojo"),
                             QColor(0, 200, 220), QColor(230, 40, 40))
                   << slider(tab, (base + QStringLiteral("MagentaGreen")).toLatin1().constData(),
                             QObject::tr("Magenta ↔ verde"), QColor(220, 40, 200), QColor(40, 190, 60))
                   << slider(tab, (base + QStringLiteral("YellowBlue")).toLatin1().constData(),
                             QObject::tr("Amarillo ↔ azul"), QColor(240, 210, 30), QColor(40, 80, 230));
        }
        params << P::boolean(QStringLiteral("preserve"), QObject::tr("Conservar la luminosidad"), true);
        add({"colorbalance", QObject::tr("Balance de color"), {}, "color-management", {}, params, renderColorBalance});
    }
    add({"invertalpha", QObject::tr("Invertir alfa"), {}, "edit-select-invert", key("Ctrl+Alt+I"), {},
         renderInvertAlpha});
    add({"invert", QObject::tr("Invertir colores"), {}, "color-mode-invert-image", key("Ctrl+Shift+I"), {},
         renderInvert});
    add({"levels", QObject::tr("Niveles"), {}, "adjustlevels", key("Ctrl+L"), {P::levels("levels")}, renderLevels});
    {
        auto channel = [](const char* key, const char* on, const QString& label) {
            P p = P::integer(key, label, 2, 64, 16).linked("linked");
            p.enableKey = QString::fromLatin1(on);
            return p;
        };
        add({"posterize", QObject::tr("Posterización"), {}, "colorfx", key("Ctrl+Shift+P"),
             {channel("red", "redOn", QObject::tr("Rojo")), channel("green", "greenOn", QObject::tr("Verde")),
              channel("blue", "blueOn", QObject::tr("Azul")), channel("alpha", "alphaOn", QObject::tr("Alfa")),
              P::boolean("redOn", QObject::tr("Rojo"), true), P::boolean("greenOn", QObject::tr("Verde"), true),
              P::boolean("blueOn", QObject::tr("Azul"), true), P::boolean("alphaOn", QObject::tr("Alfa"), true),
              P::boolean("linked", QObject::tr("Vinculado"), true)},
             renderPosterize});
    }
    add({"sepia", QObject::tr("Sepia"), {}, "colorfx", key("Ctrl+Shift+E"),
         {P::integer("intensity", QObject::tr("Intensidad"), 0, 100, 50)}, renderSepia});
    {
        P temperature = P::integer("temperature", QObject::tr("Temperatura"), -100, 100, 0);
        temperature.gradient = {QColor(60, 130, 255), QColor(235, 235, 235), QColor(255, 140, 30)};
        P tint = P::integer("tint", QObject::tr("Tinte"), -100, 100, 0);
        tint.gradient = {QColor(240, 110, 220), QColor(235, 235, 235), QColor(100, 210, 100)};
        add({"temperature", QObject::tr("Temperatura y tinte"), {}, "color-management", {}, {temperature, tint},
             renderTemperatureTint});
    }
}

} // namespace fx
