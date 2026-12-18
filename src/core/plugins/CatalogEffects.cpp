// Kaint Looks (de SSSerch, MIT) y PhotoCraft Render (porte de PhotoCraft, de ArtCraft Team and the
// PhotoCraft contributors, MIT OR Apache-2.0) en C++: los mismos cálculos que plugins/kaint/src/
// kaint-looks/plugin.js y plugins/photocraft/src/photocraft-render/plugin.js, paso por paso (con
// las mismas semillas y el mismo orden de los números aleatorios), repartidos entre los núcleos
// donde cada fila no depende de las demás. Si se cambia un plugin.js, hay que cambiar esto y subir
// la versión del paquete (con otra versión se usa el plugin.js).
#include "core/plugins/CatalogEffects.h"

#include "core/Parallel.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <mutex>
#include <vector>

namespace CatalogEffects {

namespace {

std::atomic_bool g_enabled{true};

using Report = std::function<void(double)>;
using Floats = std::vector<float>;
using Rgb = std::array<double, 3>;

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180;

inline double clampd(double v, double lo, double hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}
inline double mixd(double a, double b, double t)
{
    return a + (b - a) * t;
}
inline double luma(double r, double g, double b)
{
    return 0.299 * r + 0.587 * g + 0.114 * b;
}
// Math.round (las mitades, hacia arriba).
inline double jsRound(double v)
{
    return std::floor(v + 0.5);
}
// Como al guardar en un Uint8ClampedArray: NaN da 0 y se redondea al par más cercano.
inline uint8_t toByte(double v)
{
    if (!(v > 0))
        return 0;
    if (v >= 255)
        return 255;
    return uint8_t(std::nearbyint(v));
}

// Los valores del diálogo (los de plugin.js: números, booleanos y textos).
struct Values {
    const QJsonObject& o;
    double num(const char* key, double def) const
    {
        const QJsonValue v = o.value(QLatin1String(key));
        return v.isDouble() ? v.toDouble() : v.isBool() ? double(v.toBool()) : def;
    }
    bool flag(const char* key, bool def) const
    {
        const QJsonValue v = o.value(QLatin1String(key));
        return v.isBool() ? v.toBool() : v.isDouble() ? v.toDouble() != 0 : def;
    }
    QString text(const char* key, const char* def) const
    {
        const QJsonValue v = o.value(QLatin1String(key));
        return v.isString() ? v.toString() : QString::fromLatin1(def);
    }
};

Rgb hexRgb(const QString& hex, const Rgb& fallback)
{
    const QString t = hex.startsWith(QLatin1Char('#')) ? hex.mid(1) : hex;
    if (t.size() < 6)
        return fallback;
    for (int i = 0; i < 6; ++i)
        if (!isxdigit(t.at(i).unicode() < 128 ? t.at(i).toLatin1() : 'x'))
            return fallback;
    const uint n = t.left(6).toUInt(nullptr, 16);
    return {((n >> 16) & 255) / 255.0, ((n >> 8) & 255) / 255.0, (n & 255) / 255.0};
}

// Filas [0, h) entre los núcleos; fn(y) por fila. Deja de repartir al cancelar.
template <typename Fn>
void eachRow(int h, const std::atomic_bool& cancel, Fn&& fn)
{
    parallelRows(
        0, h,
        [&](int y0, int y1) {
            if (cancel)
                return;
            for (int y = y0; y < y1; ++y)
                fn(y);
        },
        8);
}

// ================================================================ Kaint Looks

inline double smooth(double e0, double e1, double x)
{
    const double t = clampd((x - e0) / (e1 - e0), 0, 1);
    return t * t * (3 - 2 * t);
}

inline double scaleOf(int w, int h)
{
    return std::max(w, h) / 1000.0;
}

struct Planes {
    Floats r, g, b;
};

Planes planes(const uint8_t* src, int n)
{
    Planes p{Floats(size_t(n)), Floats(size_t(n)), Floats(size_t(n))};
    for (int i = 0; i < n; ++i) {
        p.r[size_t(i)] = float(src[size_t(i) * 4] / 255.0);
        p.g[size_t(i)] = float(src[size_t(i) * 4 + 1] / 255.0);
        p.b[size_t(i)] = float(src[size_t(i) * 4 + 2] / 255.0);
    }
    return p;
}

// blur(): desenfoque de caja separable, tres pasadas, en su sitio. Las filas, en paralelo; las
// columnas, por bloques (con una suma por columna, el mismo orden de sumas que plugin.js).
void boxBlur(Floats& a, int w, int h, double radius, const std::atomic_bool& cancel)
{
    const int r = int(jsRound(radius / 1.73));
    if (r < 1)
        return;
    Floats tmp(a.size());
    const double d = 2 * r + 1;
    constexpr int kBlock = 64;
    const int blocks = (w + kBlock - 1) / kBlock;
    for (int pass = 0; pass < 3 && !cancel; ++pass) {
        eachRow(h, cancel, [&](int y) {
            const float* row = a.data() + size_t(y) * size_t(w);
            float* out = tmp.data() + size_t(y) * size_t(w);
            double s = 0;
            for (int k = -r; k <= r; ++k)
                s += row[std::clamp(k, 0, w - 1)];
            for (int x = 0; x < w; ++x) {
                out[x] = float(s / d);
                s += double(row[std::min(x + r + 1, w - 1)]) - double(row[std::max(x - r, 0)]);
            }
        });
        parallelRows(
            0, blocks,
            [&](int b0, int b1) {
                std::vector<double> s;
                for (int b = b0; b < b1 && !cancel; ++b) {
                    const int x0 = b * kBlock, n = std::min(w, x0 + kBlock) - x0;
                    s.assign(size_t(n), 0.0);
                    for (int k = -r; k <= r; ++k) {
                        const float* row = tmp.data() + size_t(std::clamp(k, 0, h - 1)) * size_t(w) + x0;
                        for (int i = 0; i < n; ++i)
                            s[size_t(i)] += row[i];
                    }
                    for (int y = 0; y < h; ++y) {
                        float* out = a.data() + size_t(y) * size_t(w) + x0;
                        const float* add = tmp.data() + size_t(std::min(y + r + 1, h - 1)) * size_t(w) + x0;
                        const float* sub = tmp.data() + size_t(std::max(y - r, 0)) * size_t(w) + x0;
                        for (int i = 0; i < n; ++i) {
                            out[i] = float(s[size_t(i)] / d);
                            s[size_t(i)] += double(add[i]) - double(sub[i]);
                        }
                    }
                }
            },
            1);
    }
}

// hash(): ruido determinista de 0 a 1 por píxel y semilla (las mismas multiplicaciones de 32 bits).
inline double hashLooks(int x, int y, int seed)
{
    uint32_t h = (uint32_t(x) * 0x27d4eb2du) ^ (uint32_t(y) * 0x165667b1u) ^ (uint32_t(seed) * 0x9e3779b9u);
    h = (h ^ (h >> 15)) * 0x85ebca6bu;
    h = (h ^ (h >> 13)) * 0xc2b2ae35u;
    return double((h ^ (h >> 16)) >> 8) / 16777216.0;
}

inline double noise(double x, double y, int seed)
{
    const double fx = std::floor(x), fy = std::floor(y), tx = x - fx, ty = y - fy;
    const int ix = int(fx), iy = int(fy);
    const double sx = tx * tx * (3 - 2 * tx), sy = ty * ty * (3 - 2 * ty);
    const double top = mixd(hashLooks(ix, iy, seed), hashLooks(ix + 1, iy, seed), sx);
    return mixd(top, mixd(hashLooks(ix, iy + 1, seed), hashLooks(ix + 1, iy + 1, seed), sx), sy);
}

// rng(): mulberry32.
struct Rng {
    uint32_t s;
    double operator()()
    {
        s += 0x6d2b79f5u;
        uint32_t t = (s ^ (s >> 15)) * (1u | s);
        t = (t + (t ^ (t >> 7)) * (61u | t)) ^ t;
        return double(t ^ (t >> 14)) / 4294967296.0;
    }
};

inline double vignette(int x, int y, int w, int h, double amount)
{
    const double u = (x + 0.5) / w * 2 - 1, v = (y + 0.5) / h * 2 - 1;
    return 1 - amount * smooth(0.35, 1.45, std::sqrt(u * u + v * v));
}

inline void write(uint8_t* d, double r, double g, double b)
{
    d[0] = toByte(clampd(r, 0, 1) * 255);
    d[1] = toByte(clampd(g, 0, 1) * 255);
    d[2] = toByte(clampd(b, 0, 1) * 255);
}

struct Job {
    const uint8_t* src;
    uint8_t* dst;
    int w, h;
    Values v;
    const Report& report;
    const std::atomic_bool& cancel;
    int n() const { return w * h; }
};

// ---------------------------------------------------------------- Moonlight
bool moonlight(const Job& j)
{
    const int w = j.w, h = j.h, n = j.n();
    const double s = scaleOf(w, h);
    const double strength = j.v.num("strength", 100) / 100, blue = j.v.num("blue", 70) / 100;
    const double gamma = 1 + j.v.num("darkness", 45) / 45, glow = j.v.num("glow", 35) / 100;
    const Planes P = planes(j.src, n);
    Floats halo;
    if (glow > 0) {
        halo.resize(static_cast<size_t>(n));
        for (size_t i = 0; i < size_t(n); ++i)
            halo[i] = float(smooth(0.55, 1, luma(P.r[i], P.g[i], P.b[i])));
        boxBlur(halo, w, h, 18 * s + 2, j.cancel);
    }
    j.report(0.5);
    eachRow(h, j.cancel, [&](int y) {
        for (size_t i = size_t(y) * size_t(w), e = i + size_t(w); i < e; ++i) {
            const double R = P.r[i], G = P.g[i], B = P.b[i];
            const double l = luma(R, G, B), t = std::pow(l, gamma);
            double r = mixd(t, mixd(0.015, 0.78, t), blue) + (R - l) * 0.2;
            double g = mixd(t, mixd(0.03, 0.86, t), blue) + (G - l) * 0.2;
            double b = mixd(t, mixd(0.1, 1.0, t), blue) + (B - l) * 0.2;
            if (!halo.empty()) {
                const double k = double(halo[i]) * glow * 0.6;
                r += (1 - r) * k * 0.75;
                g += (1 - g) * k * 0.85;
                b += (1 - b) * k;
            }
            write(j.dst + i * 4, mixd(R, r, strength), mixd(G, g, strength), mixd(B, b, strength));
        }
    });
    return !j.cancel;
}

// ---------------------------------------------------------------- Sunny Afternoon
bool sunnyAfternoon(const Job& j)
{
    const int w = j.w, h = j.h, n = j.n();
    const double s = scaleOf(w, h);
    const double amount = j.v.num("intensity", 100) / 100, warmth = j.v.num("warmth", 60) / 100;
    const double haze = j.v.num("haze", 30) / 100, glow = j.v.num("glow", 40) / 100, vig = j.v.num("vignette", 25) / 100;
    Planes P = planes(j.src, n);
    eachRow(h, j.cancel, [&](int y) {
        for (size_t i = size_t(y) * size_t(w), e = i + size_t(w); i < e; ++i) {
            const double R = P.r[i], G = P.g[i], B = P.b[i];
            const double l = luma(R, G, B);
            double r = R * (1 + 0.14 * warmth), g = G * (1 + 0.04 * warmth), b = B * (1 - 0.16 * warmth);
            const double sh = (1 - l) * (1 - l) * 0.12 * warmth;
            r += sh * 0.9;
            g += sh * 0.35;
            b += sh * 0.2;
            const double k = haze * 0.35 * (1 - l * 0.4);
            P.r[i] = float(mixd(r, 1.0, k));
            P.g[i] = float(mixd(g, 0.88, k));
            P.b[i] = float(mixd(b, 0.68, k));
        }
    });
    j.report(0.4);
    Floats gR, gG, gB;
    if (glow > 0) {
        gR.resize(static_cast<size_t>(n));
        gG.resize(static_cast<size_t>(n));
        gB.resize(static_cast<size_t>(n));
        for (size_t i = 0; i < size_t(n); ++i) {
            const double k = smooth(0.45, 1, luma(P.r[i], P.g[i], P.b[i]));
            gR[i] = float(P.r[i] * k);
            gG[i] = float(P.g[i] * k);
            gB[i] = float(P.b[i] * k);
        }
        const double radius = 25 * s + 2;
        boxBlur(gR, w, h, radius, j.cancel);
        boxBlur(gG, w, h, radius, j.cancel);
        boxBlur(gB, w, h, radius, j.cancel);
    }
    j.report(0.8);
    eachRow(h, j.cancel, [&](int y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * size_t(w) + size_t(x);
            double r = P.r[i], g = P.g[i], b = P.b[i];
            if (!gR.empty()) {
                r = 1 - (1 - r) * (1 - gR[i] * glow);
                g = 1 - (1 - g) * (1 - gG[i] * glow);
                b = 1 - (1 - b) * (1 - gB[i] * glow);
            }
            const double m = vignette(x, y, w, h, vig * 0.6);
            const uint8_t* p = j.src + i * 4;
            write(j.dst + i * 4, mixd(p[0] / 255.0, r * m, amount), mixd(p[1] / 255.0, g * std::pow(m, 1.15), amount),
                  mixd(p[2] / 255.0, b * std::pow(m, 1.35), amount));
        }
    });
    return !j.cancel;
}

// ---------------------------------------------------------------- Grainy Night
bool grainyNight(const Job& j)
{
    const int w = j.w, h = j.h;
    const double amount = j.v.num("grain", 60) / 100, size = std::max(1.0, j.v.num("size", 2));
    const double gamma = 1 + (100 - j.v.num("brightness", 60)) / 50, keep = j.v.num("color", 35) / 100;
    const int seed = int(jsRound(j.v.num("seed", 1)));
    const QString tintName = j.v.text("tint", "green");
    const Rgb tint = tintName == QLatin1String("green") ? Rgb{0.9, 1.0, 0.88}
                     : tintName == QLatin1String("blue") ? Rgb{0.84, 0.94, 1.08}
                     : tintName == QLatin1String("warm") ? Rgb{1.08, 0.96, 0.82}
                                                         : Rgb{1, 1, 1};
    std::atomic_int doneRows{0};
    eachRow(h, j.cancel, [&](int y) {
        for (int x = 0; x < w; ++x) {
            const size_t p = (size_t(y) * size_t(w) + size_t(x)) * 4;
            const double r0 = j.src[p] / 255.0, g0 = j.src[p + 1] / 255.0, b0 = j.src[p + 2] / 255.0;
            const double l = luma(r0, g0, b0);
            const double t = std::pow(l, gamma);
            const double f = l > 1e-4 ? t / l : 0;
            double r = mixd(t, r0 * f, keep) * tint[0], g = mixd(t, g0 * f, keep) * tint[1], b = mixd(t, b0 * f, keep) * tint[2];
            const double lum = size > 1 ? noise(x / size, y / size, seed) * 0.7 + hashLooks(x, y, seed + 7) * 0.3 : hashLooks(x, y, seed);
            const double k = amount * 0.42 * (1 - 0.6 * t);
            const double gl = (lum - 0.5) * k;
            r += gl + (hashLooks(x, y, seed + 11) - 0.5) * k * 0.25;
            g += gl + (hashLooks(x, y, seed + 13) - 0.5) * k * 0.25;
            b += gl + (hashLooks(x, y, seed + 17) - 0.5) * k * 0.25;
            write(j.dst + p, r, g, b);
        }
        if ((++doneRows & 63) == 0)
            j.report(double(doneRows) / h);
    });
    return !j.cancel;
}

// ---------------------------------------------------------------- TV Monitor
bool tvMonitor(const Job& j)
{
    const int w = j.w, h = j.h, n = j.n();
    const double amount = j.v.num("intensity", 100) / 100;
    const double period = std::max(2.0, j.v.num("lines", 4)), scan = (j.v.num("scanlines", 60) / 100) * amount;
    const double mask = (j.v.num("mask", 40) / 100) * amount, glow = (j.v.num("glow", 40) / 100) * amount;
    const double k = (j.v.num("curvature", 25) / 100) * 0.18 * amount, vig = (j.v.num("vignette", 45) / 100) * amount;
    Floats R(static_cast<size_t>(n)), G(static_cast<size_t>(n)), B(static_cast<size_t>(n)), A(static_cast<size_t>(n));
    const uint8_t* src = j.src;
    eachRow(h, j.cancel, [&](int y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * size_t(w) + size_t(x);
            const double u = ((x + 0.5) / w) * 2 - 1, vv = ((y + 0.5) / h) * 2 - 1;
            const double d = 1 + k * (u * u + vv * vv);
            const double sx = ((u * d + 1) / 2) * w - 0.5, sy = ((vv * d + 1) / 2) * h - 0.5;
            if (sx < -0.5 || sy < -0.5 || sx > w - 0.5 || sy > h - 0.5) {
                A[i] = 1;
                continue;
            }
            const int x0 = std::clamp(int(std::floor(sx)), 0, w - 1), y0 = std::clamp(int(std::floor(sy)), 0, h - 1);
            const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
            const double fx = clampd(sx - x0, 0, 1), fy = clampd(sy - y0, 0, 1);
            const size_t p00 = (size_t(y0) * size_t(w) + size_t(x0)) * 4, p10 = (size_t(y0) * size_t(w) + size_t(x1)) * 4;
            const size_t p01 = (size_t(y1) * size_t(w) + size_t(x0)) * 4, p11 = (size_t(y1) * size_t(w) + size_t(x1)) * 4;
            const double w00 = (1 - fx) * (1 - fy) / 255, w10 = fx * (1 - fy) / 255, w01 = (1 - fx) * fy / 255, w11 = fx * fy / 255;
            R[i] = float(src[p00] * w00 + src[p10] * w10 + src[p01] * w01 + src[p11] * w11);
            G[i] = float(src[p00 + 1] * w00 + src[p10 + 1] * w10 + src[p01 + 1] * w01 + src[p11 + 1] * w11);
            B[i] = float(src[p00 + 2] * w00 + src[p10 + 2] * w10 + src[p01 + 2] * w01 + src[p11 + 2] * w11);
            A[i] = float(src[p00 + 3] * w00 + src[p10 + 3] * w10 + src[p01 + 3] * w01 + src[p11 + 3] * w11);
        }
    });
    j.report(0.35);
    Floats gR, gG, gB;
    if (glow > 0) {
        gR = R;
        gG = G;
        gB = B;
        const double radius = period * 2.5;
        boxBlur(gR, w, h, radius, j.cancel);
        boxBlur(gG, w, h, radius, j.cancel);
        boxBlur(gB, w, h, radius, j.cancel);
    }
    j.report(0.7);
    const double triad = std::max(1.0, jsRound(period / 3));
    eachRow(h, j.cancel, [&](int y) {
        const double line = 0.5 + 0.5 * std::cos((2 * kPi * (std::fmod(double(y), period) + 0.5)) / period - kPi);
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * size_t(w) + size_t(x), p = i * 4;
            double r = R[i], g = G[i], b = B[i];
            const double l = luma(r, g, b);
            const double f = 1 - scan * 0.8 * (1 - line) * (1 - 0.35 * l);
            const int col = int(std::floor(x / triad)) % 3;
            const double dim = 1 - mask * 0.55;
            r *= f * (col == 0 ? 1 + mask * 0.25 : dim);
            g *= f * (col == 1 ? 1 + mask * 0.25 : dim);
            b *= f * (col == 2 ? 1 + mask * 0.25 : dim);
            if (!gR.empty()) {
                r = 1 - (1 - r) * (1 - gR[i] * glow * 0.7);
                g = 1 - (1 - g) * (1 - gG[i] * glow * 0.7);
                b = 1 - (1 - b) * (1 - gB[i] * glow * 0.7);
            }
            const double m = vignette(x, y, w, h, vig * 0.8);
            write(j.dst + p, r * m, g * m, b * m);
            j.dst[p + 3] = toByte(clampd(A[i], 0, 1) * 255);
        }
    });
    return !j.cancel;
}

// ---------------------------------------------------------------- Scratches
bool scratches(const Job& j)
{
    const int w = j.w, h = j.h, n = j.n();
    const double s = scaleOf(w, h);
    const double sepia = j.v.num("sepia", 70) / 100, grain = j.v.num("grain", 35) / 100, vig = j.v.num("vignette", 55) / 100;
    const double soft = j.v.num("softness", 0) / 100, scale = j.v.num("scale", 100) / 100;
    const double slope = std::tan(clampd(j.v.num("angle", 0), -60, 60) * kPi / 180);
    const Rgb tone = hexRgb(j.v.text("color", "#ebe4d3"), Rgb{0.92, 0.89, 0.83});
    const int seed = int(jsRound(j.v.num("seed", 1)));
    Rng random{uint32_t(int64_t(seed) * 7919 + 13)};
    Floats R(static_cast<size_t>(n)), G(static_cast<size_t>(n)), B(static_cast<size_t>(n));
    eachRow(h, j.cancel, [&](int y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * size_t(w) + size_t(x), p = i * 4;
            const double r0 = j.src[p] / 255.0, g0 = j.src[p + 1] / 255.0, b0 = j.src[p + 2] / 255.0;
            const double l = luma(r0, g0, b0) * 0.9 + 0.06;
            const double m = vignette(x, y, w, h, vig * 0.75);
            const double gr = (hashLooks(x, y, seed) - 0.5) * grain * 0.18;
            R[i] = float((mixd(r0 * 0.9 + 0.06, l * 1.07 + 0.04, sepia) + gr) * m);
            G[i] = float((mixd(g0 * 0.9 + 0.06, l * 0.88 + 0.02, sepia) + gr) * m);
            B[i] = float((mixd(b0 * 0.9 + 0.06, l * 0.66, sepia) + gr) * m);
        }
    });
    if (j.cancel)
        return false;
    j.report(0.4);
    // Las rayas (en orden: cada una gasta sus números aleatorios como en plugin.js).
    const double intensity = j.v.num("intensity", 50);
    const int count = int(jsRound((intensity / 100) * 14 * std::max(1.0, w / 1000.0) + (intensity > 0 ? 1 : 0)));
    for (int k = 0; k < count; ++k) {
        const double x0 = random() * w;
        const double drift = (random() - 0.5) * 0.04;
        const double wob = (0.5 + random() * 2) * s * scale;
        const double freq = (0.002 + random() * 0.01) / scale;
        const double ya = random() < 0.6 ? 0 : random() * h;
        const double yb = random() < 0.6 ? h : ya + random() * (h - ya);
        const double width = (0.6 + random() * 1.2) * std::max(1.0, s) * scale * (1 + soft * 3);
        const bool light = random() < 0.8;
        const double power = (0.35 + random() * 0.5) * (1 - soft * 0.6);
        const double phase = random() * 100;
        const int yEnd = int(std::min(double(h), std::ceil(yb)));
        for (int y = int(std::floor(ya)); y < yEnd; ++y) {
            const double cx = x0 + slope * (y - h / 2.0) + drift * (y - ya) + std::sin(y * freq + phase) * wob;
            const double flicker = power * (0.6 + 0.4 * noise(y * 0.05, k, seed));
            const double xa = std::max(0.0, std::floor(cx - width - 1)), xb = std::min(double(w - 1), std::ceil(cx + width + 1));
            for (double xd = xa; xd <= xb; ++xd) {
                const int x = int(xd);
                const double a = flicker * clampd(1 - std::abs(x + 0.5 - cx) / width, 0, 1);
                if (a <= 0)
                    continue;
                const size_t i = size_t(y) * size_t(w) + size_t(x);
                if (light) {
                    R[i] = float(mixd(R[i], tone[0], a));
                    G[i] = float(mixd(G[i], tone[1], a));
                    B[i] = float(mixd(B[i], tone[2], a));
                } else {
                    R[i] = float(mixd(R[i], 0.08, a));
                    G[i] = float(mixd(G[i], 0.08 * 0.97, a));
                    B[i] = float(mixd(B[i], 0.08 * 0.9, a));
                }
            }
        }
    }
    j.report(0.7);
    // Las motas de polvo.
    const double dust = j.v.num("dust", 40);
    const int specks = int(jsRound((dust / 100) * 500 * (n / 1e6) + (dust > 0 ? 2 : 0)));
    for (int k = 0; k < specks; ++k) {
        const double cx = random() * w;
        const double cy = random() * h;
        const double ra = random();
        const double rb = random();
        const double rad = (0.6 + ra * rb * 4) * std::max(1.0, s);
        const double t = random() < 0.7 ? 0.05 : 0.95;
        const double power = 0.5 + random() * 0.5;
        const int ya = std::max(0, int(std::floor(cy - rad - 1))), yb = std::min(h - 1, int(std::ceil(cy + rad + 1)));
        const int xa = std::max(0, int(std::floor(cx - rad - 1))), xb = std::min(w - 1, int(std::ceil(cx + rad + 1)));
        for (int y = ya; y <= yb; ++y)
            for (int x = xa; x <= xb; ++x) {
                const double dx = x + 0.5 - cx, dy = y + 0.5 - cy;
                const double a = power * clampd(rad + 0.5 - std::sqrt(dx * dx + dy * dy), 0, 1);
                if (a <= 0)
                    continue;
                const size_t i = size_t(y) * size_t(w) + size_t(x);
                R[i] = float(mixd(R[i], t, a));
                G[i] = float(mixd(G[i], t, a));
                B[i] = float(mixd(B[i], t, a));
            }
    }
    for (size_t i = 0; i < size_t(n); ++i)
        write(j.dst + i * 4, R[i], G[i], B[i]);
    return !j.cancel;
}

// ---------------------------------------------------------------- Comic
bool comic(const Job& j)
{
    const int w = j.w, h = j.h, n = j.n();
    const double s = scaleOf(w, h);
    const int levels = std::max(2, int(jsRound(j.v.num("levels", 4))));
    const double sat = j.v.num("saturation", 135) / 100, edges = j.v.num("edges", 60) / 100;
    Planes P = planes(j.src, n);
    const double soften = 1.5 * s + 1;
    boxBlur(P.r, w, h, soften, j.cancel);
    boxBlur(P.g, w, h, soften, j.cancel);
    boxBlur(P.b, w, h, soften, j.cancel);
    Floats L(static_cast<size_t>(n));
    for (size_t i = 0; i < size_t(n); ++i)
        L[i] = float(luma(P.r[i], P.g[i], P.b[i]));
    j.report(0.3);
    Floats ink(static_cast<size_t>(n));
    const double th = 0.5 - edges * 0.44;
    eachRow(h, j.cancel, [&](int y) {
        const size_t ym = size_t(std::max(y - 1, 0)) * size_t(w), yp = size_t(std::min(y + 1, h - 1)) * size_t(w), yc = size_t(y) * size_t(w);
        for (int x = 0; x < w; ++x) {
            const size_t xm = size_t(std::max(x - 1, 0)), xp = size_t(std::min(x + 1, w - 1)), xc = size_t(x);
            const double gx = double(L[ym + xp]) + 2.0 * L[yc + xp] + L[yp + xp] - L[ym + xm] - 2.0 * L[yc + xm] - L[yp + xm];
            const double gy = double(L[yp + xm]) + 2.0 * L[yp + xc] + L[yp + xp] - L[ym + xm] - 2.0 * L[ym + xc] - L[ym + xp];
            ink[yc + xc] = float(smooth(th, th * 1.6 + 0.02, std::sqrt(gx * gx + gy * gy)));
        }
    });
    const int grow = int(jsRound((j.v.num("thickness", 2) - 1) * std::max(1.0, s)));
    if (grow > 0) {
        Floats tmp(static_cast<size_t>(n));
        eachRow(h, j.cancel, [&](int y) {
            const float* row = ink.data() + size_t(y) * size_t(w);
            for (int x = 0; x < w; ++x) {
                float m = 0;
                for (int k = std::max(0, x - grow); k <= std::min(w - 1, x + grow); ++k)
                    m = std::max(m, row[k]);
                tmp[size_t(y) * size_t(w) + size_t(x)] = m;
            }
        });
        eachRow(h, j.cancel, [&](int y) {
            for (int x = 0; x < w; ++x) {
                float m = 0;
                for (int k = std::max(0, y - grow); k <= std::min(h - 1, y + grow); ++k)
                    m = std::max(m, tmp[size_t(k) * size_t(w) + size_t(x)]);
                ink[size_t(y) * size_t(w) + size_t(x)] = m;
            }
        });
    }
    j.report(0.7);
    const double cell = std::max(3.0, j.v.num("dotSize", 6) * std::max(1.0, s));
    const double cs = 0.70710678118654752440, sn = 0.70710678118654752440;
    const bool dots = j.v.flag("dots", true);
    const double inkStrength = j.v.num("inkStrength", 90) / 100;
    eachRow(h, j.cancel, [&](int y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * size_t(w) + size_t(x);
            const double l = L[i];
            const double q = jsRound(l * (levels - 1)) / (levels - 1);
            const double f = (q + 0.04) / (l + 0.04);
            double r = (l + (P.r[i] - l) * sat) * f, g = (l + (P.g[i] - l) * sat) * f, b = (l + (P.b[i] - l) * sat) * f;
            if (dots && l < 0.5) {
                const double u = (x * cs + y * sn) / cell, vv = (-x * sn + y * cs) / cell;
                const double du = u - std::floor(u) - 0.5, dv = vv - std::floor(vv) - 0.5;
                const double radius = 0.45 * std::sqrt(clampd((0.5 - l) / 0.5, 0, 1));
                const double a = clampd((radius - std::sqrt(du * du + dv * dv)) * cell, 0, 1) * 0.4;
                r *= 1 - a;
                g *= 1 - a;
                b *= 1 - a;
            }
            const double k = ink[i] * inkStrength;
            write(j.dst + i * 4, mixd(r, 0.04, k), mixd(g, 0.04, k), mixd(b, 0.05, k));
        }
    });
    return !j.cancel;
}

// ---------------------------------------------------------------- HDR Look
bool hdrLook(const Job& j)
{
    const int w = j.w, h = j.h, n = j.n();
    const double s = scaleOf(w, h);
    const double strength = (j.v.num("strength", 55) / 100) * 2.5, lift = j.v.num("shadows", 35) / 100;
    const double sat = 1 + (j.v.num("saturation", 25) / 100) * 0.7;
    Floats L(static_cast<size_t>(n));
    for (size_t i = 0; i < size_t(n); ++i)
        L[i] = float(luma(j.src[i * 4], j.src[i * 4 + 1], j.src[i * 4 + 2]) / 255);
    Floats M = L;
    boxBlur(M, w, h, j.v.num("radius", 25) * s + 1, j.cancel);
    j.report(0.6);
    eachRow(h, j.cancel, [&](int y) {
        for (size_t i = size_t(y) * size_t(w), e = i + size_t(w); i < e; ++i) {
            const double l = L[i], m0 = M[i];
            double t = l + (l - m0) * strength;
            t += lift * 0.35 * (1 - m0) * (1 - m0) * (1 - t);
            t = clampd(t, 0, 1);
            const double f = (t + 0.02) / (l + 0.02);
            const double r = (j.src[i * 4] / 255.0) * f, g = (j.src[i * 4 + 1] / 255.0) * f, b = (j.src[i * 4 + 2] / 255.0) * f;
            const double m = luma(r, g, b);
            write(j.dst + i * 4, m + (r - m) * sat, m + (g - m) * sat, m + (b - m) * sat);
        }
    });
    return !j.cancel;
}

// ================================================================ PhotoCraft Render

inline double smoothPc(double e0, double e1, double x)
{
    if (e1 <= e0)
        return x >= e1 ? 1 : 0;
    const double t = clampd((x - e0) / (e1 - e0), 0, 1);
    return t * t * (3 - 2 * t);
}

// ---------------------------------------------------------------- Lighting Effects
bool lighting(const Job& j)
{
    const int w = j.w, h = j.h, n = j.n();
    const Values& v = j.v;
    const double shortSide = std::max(1, std::min(w, h));
    const double hscale = (clampd(v.num("height", 50), 0, 100) / 100) * 0.06 * shortSide;
    const double gloss = clampd(v.num("gloss", 0), -100, 100);
    const double shininess = std::pow(2, 1 + ((gloss + 100) / 200) * 7);
    const double specK = ((gloss + 100) / 200) * 0.7;
    const double metal = (clampd(v.num("metallic", 0), -100, 100) + 100) / 200;
    const double expo = std::pow(2, clampd(v.num("exposure", 0), -100, 100) / 50);
    const double ambient = (clampd(v.num("ambience", 8), -100, 100) / 100) * 0.5;
    const QString kindName = v.text("lightType", "spot");
    const int kind = kindName == QLatin1String("infinite") ? 2 : kindName == QLatin1String("point") ? 1 : 0;
    const Rgb light = hexRgb(v.text("color", "#ffffff"), Rgb{1, 1, 1});
    const double lr = light[0], lg = light[1], lb = light[2];
    const double intensity = clampd(v.num("intensity", 75), -100, 100);
    const double lpx = (v.num("lightX", 25) / 100) * w, lpy = (v.num("lightY", 20) / 100) * h;
    const double lpz = clampd(v.num("lightZ", 60) / 100, 0, 10) * shortSide;

    Floats hm;
    const QString texture = v.text("texture", "none");
    if (texture != QLatin1String("none") && hscale > 0) {
        hm.resize(static_cast<size_t>(n));
        const int ch = texture == QLatin1String("red")     ? 0
                       : texture == QLatin1String("green") ? 1
                       : texture == QLatin1String("blue")  ? 2
                       : texture == QLatin1String("alpha") ? 3
                                                           : -1;
        const bool whiteIsHigh = v.flag("whiteIsHigh", true);
        for (size_t i = 0, p = 0; i < size_t(n); ++i, p += 4) {
            const double t = ch < 0 ? (0.299 * j.src[p] + 0.587 * j.src[p + 1] + 0.114 * j.src[p + 2]) / 255 : j.src[p + size_t(ch)] / 255.0;
            hm[i] = float(whiteIsHigh ? t : 1 - t);
        }
    }

    double ix = 0, iy = 0, iz = 1, axx = 0, axy = 0, axz = 0, outer = 0, inner = 0, reach = 1;
    if (kind == 2) {
        const double a = v.num("angle", 135) * kDeg, e = clampd(v.num("elevation", 45), 0, 90) * kDeg;
        ix = std::cos(a) * std::cos(e);
        iy = -std::sin(a) * std::cos(e);
        iz = std::sin(e);
        const double m = std::max(std::sqrt(ix * ix + iy * iy + iz * iz), 1e-9);
        ix /= m;
        iy /= m;
        iz /= m;
    } else if (kind == 1) {
        reach = std::max(1.0, clampd(v.num("radius", 80) / 100, 0.01, 10) * shortSide);
    } else {
        axx = (v.num("targetX", 50) / 100) * w - lpx;
        axy = (v.num("targetY", 55) / 100) * h - lpy;
        axz = -lpz;
        const double m = std::max(std::sqrt(axx * axx + axy * axy + axz * axz), 1e-9);
        axx /= m;
        axy /= m;
        axz /= m;
        const double cone = clampd(v.num("cone", 45), 1, 89);
        outer = std::cos(cone * kDeg);
        inner = std::max(std::cos(cone * (clampd(v.num("hotspot", 50), 0, 100) / 100) * kDeg), outer + 1e-4);
    }

    std::atomic_int doneRows{0};
    eachRow(h, j.cancel, [&](int y) {
        const double fy = y + 0.5;
        for (int x = 0; x < w; ++x) {
            const size_t p = (size_t(y) * size_t(w) + size_t(x)) * 4;
            double nx = 0, ny = 0, nz = 1;
            if (!hm.empty()) {
                const size_t row = size_t(y) * size_t(w);
                const double hx = (double(hm[row + size_t(std::min(x + 1, w - 1))]) - hm[row + size_t(std::max(x - 1, 0))]) * 0.5 * hscale;
                const double hy = (double(hm[size_t(std::min(y + 1, h - 1)) * size_t(w) + size_t(x)])
                                   - hm[size_t(std::max(y - 1, 0)) * size_t(w) + size_t(x)])
                                  * 0.5 * hscale;
                const double m = std::max(std::sqrt(hx * hx + hy * hy + 1), 1e-9);
                nx = -hx / m;
                ny = -hy / m;
                nz = 1 / m;
            }
            double dx = ix, dy = iy, dz = iz, atten = 1;
            if (kind != 2) {
                const double fx = x + 0.5;
                const double vx = lpx - fx, vy = lpy - fy, vz = lpz;
                const double m = std::max(std::sqrt(vx * vx + vy * vy + vz * vz), 1e-9);
                dx = vx / m;
                dy = vy / m;
                dz = vz / m;
                if (kind == 1) {
                    const double k = clampd(1 - std::sqrt(vx * vx + vy * vy) / reach, 0, 1);
                    atten = k * k;
                } else {
                    atten = smoothPc(outer, inner, -(dx * axx + dy * axy + dz * axz));
                }
            }
            const double r = j.src[p] / 255.0, g = j.src[p + 1] / 255.0, b = j.src[p + 2] / 255.0;
            double litR = ambient, litG = ambient, litB = ambient, sR = 0, sG = 0, sB = 0;
            if (atten > 0) {
                const double inten = (intensity / 50) * atten;
                const double ndl = std::max(0.0, nx * dx + ny * dy + nz * dz);
                const double hz = dz + 1, hm2 = std::max(std::sqrt(dx * dx + dy * dy + hz * hz), 1e-9);
                const double s = std::pow(std::max(0.0, (nx * dx + ny * dy + nz * hz) / hm2), shininess) * specK * std::max(inten, 0.0);
                litR += ndl * inten * lr;
                litG += ndl * inten * lg;
                litB += ndl * inten * lb;
                sR = s * (lr * (1 - metal) + r * metal);
                sG = s * (lg * (1 - metal) + g * metal);
                sB = s * (lb * (1 - metal) + b * metal);
            }
            j.dst[p] = toByte(clampd((r * litR + sR) * expo, 0, 1) * 255);
            j.dst[p + 1] = toByte(clampd((g * litG + sG) * expo, 0, 1) * 255);
            j.dst[p + 2] = toByte(clampd((b * litB + sB) * expo, 0, 1) * 255);
        }
        if ((++doneRows & 31) == 0)
            j.report(double(doneRows) / h);
    });
    return !j.cancel;
}

// ---------------------------------------------------------------- Lens Flare
struct Radial {
    double t, perp;
    std::vector<double> knots; // d, r, g, b, d, r, g, b...
};
struct Streak {
    double t, perp, angle, half, taper, width, r, g, b;
};
struct Ray {
    double angle, r0, r1, fade, r, g, b;
};
struct Level {
    double b = 0;
    std::vector<Radial> radials;
    std::vector<Streak> streaks;
    std::vector<Ray> rays;
};
using Flare = QHash<QString, std::vector<Level>>;

// Las tablas de los objetivos: el "const FLARE = {...};" del plugin.js (una línea), leídas una vez.
std::shared_ptr<const Flare> flareTables(const QByteArray& script)
{
    static std::mutex mutex;
    static size_t cachedKey = 0;
    static std::shared_ptr<const Flare> cached;
    const size_t key = qHash(script);
    const std::lock_guard lock(mutex);
    if (cached && key == cachedKey)
        return cached;
    static const QByteArray marker("const FLARE = ");
    const qsizetype at = script.indexOf(marker);
    if (at < 0)
        return nullptr;
    const qsizetype begin = at + marker.size();
    qsizetype end = script.indexOf('\n', begin);
    if (end < 0)
        end = script.size();
    QByteArray json = script.mid(begin, end - begin).trimmed();
    if (json.endsWith(';'))
        json.chop(1);
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    if (root.isEmpty())
        return nullptr;
    auto flare = std::make_shared<Flare>();
    for (auto it = root.begin(); it != root.end(); ++it) {
        std::vector<Level> levels;
        for (const QJsonValue& lv : it.value().toArray()) {
            const QJsonObject o = lv.toObject();
            Level level;
            level.b = o.value(QLatin1String("b")).toDouble();
            for (const QJsonValue& rv : o.value(QLatin1String("r")).toArray()) {
                const QJsonArray a = rv.toArray();
                Radial radial{a.at(0).toDouble(), a.at(1).toDouble(), {}};
                const QJsonArray knots = a.at(2).toArray();
                radial.knots.reserve(size_t(knots.size()));
                for (const QJsonValue& k : knots)
                    radial.knots.push_back(k.toDouble());
                if (radial.knots.size() >= 4 && radial.knots.size() % 4 == 0)
                    level.radials.push_back(std::move(radial));
            }
            for (const QJsonValue& sv : o.value(QLatin1String("s")).toArray()) {
                const QJsonArray a = sv.toArray();
                level.streaks.push_back({a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble(), a.at(3).toDouble(),
                                         a.at(4).toDouble(), a.at(5).toDouble(), a.at(6).toDouble(), a.at(7).toDouble(),
                                         a.at(8).toDouble()});
            }
            for (const QJsonValue& yv : o.value(QLatin1String("y")).toArray()) {
                const QJsonArray a = yv.toArray();
                level.rays.push_back({a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble(), a.at(3).toDouble(), a.at(4).toDouble(),
                                      a.at(5).toDouble(), a.at(6).toDouble()});
            }
            levels.push_back(std::move(level));
        }
        if (!levels.empty())
            flare->insert(it.key(), std::move(levels));
    }
    if (flare->isEmpty())
        return nullptr;
    cached = flare;
    cachedKey = key;
    return cached;
}

struct FlareGeometry {
    int w, h;
    double cx, cy, ax, ay, unit, nx, ny;
};

inline void addTo(float* at, double r, double g, double b)
{
    at[0] = float(at[0] + r);
    at[1] = float(at[1] + g);
    at[2] = float(at[2] + b);
}

inline void addProfile(const std::vector<double>& k, double d, float* at, double weight)
{
    const size_t n = k.size() / 4;
    if (d < k[0] || d > k[(n - 1) * 4])
        return;
    size_t lo = 0, hi = n;
    while (lo < hi) {
        const size_t mid = (lo + hi) >> 1;
        if (k[mid * 4] < d)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo == 0) {
        addTo(at, weight * k[1], weight * k[2], weight * k[3]);
        return;
    }
    const size_t a = (lo - 1) * 4, b = lo * 4;
    const double span = k[b] - k[a];
    const double f = span > 0 ? (d - k[a]) / span : 0;
    addTo(at, weight * (k[a + 1] + (k[b + 1] - k[a + 1]) * f), weight * (k[a + 2] + (k[b + 2] - k[a + 2]) * f),
          weight * (k[a + 3] + (k[b + 3] - k[a + 3]) * f));
}

// Math.floor/ceil y luego clamp(..., lo, hi) || 0.
inline int clampedIndex(double v, int lo, int hi)
{
    if (!(v == v))
        return 0;
    return int(clampd(v, lo, hi));
}

void addLevel(const Level& level, double weight, const FlareGeometry& g, Floats& light, const std::atomic_bool& cancel)
{
    if (weight <= 0)
        return;
    const int w = g.w, h = g.h;
    const double unit = g.unit;
    auto point = [&](double t, double perp) {
        return std::array<double, 2>{g.cx + t * g.ax + perp * unit * g.nx, g.cy + t * g.ay + perp * unit * g.ny};
    };
    // Los círculos y las estelas: cada fila solo depende de sí misma (y en cada píxel se suman en el
    // mismo orden que en plugin.js).
    parallelRows(
        0, h,
        [&](int y0, int y1) {
            if (cancel)
                return;
            for (const Radial& radial : level.radials) {
                const double reach = radial.knots[radial.knots.size() - 4] * unit;
                const auto [px, py] = point(radial.t, radial.perp);
                const int x0 = clampedIndex(std::floor(px - reach), 0, w), x1 = clampedIndex(std::ceil(px + reach), 0, w);
                const int ya = std::max(y0, clampedIndex(std::floor(py - reach), 0, h));
                const int yb = std::min(y1, clampedIndex(std::ceil(py + reach), 0, h));
                for (int y = ya; y < yb; ++y) {
                    const double fy = y + 0.5 - py;
                    for (int x = x0; x < x1; ++x) {
                        const double fx = x + 0.5 - px;
                        addProfile(radial.knots, std::sqrt(fx * fx + fy * fy) / unit, light.data() + (size_t(y) * size_t(w) + size_t(x)) * 3,
                                   weight);
                    }
                }
            }
            for (const Streak& st : level.streaks) {
                const auto [px, py] = point(st.t, st.perp);
                const double sn = std::sin(st.angle * kDeg), cs = std::cos(st.angle * kDeg);
                const double half = std::max(st.half, 1e-3), taper = clampd(st.taper, 0.01, 1), width = std::max(st.width, 1e-3);
                for (int y = y0; y < y1; ++y) {
                    const double fy = y + 0.5 - py;
                    for (int x = 0; x < w; ++x) {
                        const double fx = x + 0.5 - px;
                        const double across = (-fx * sn + fy * cs) / unit / width;
                        if (!(std::abs(across) <= 4))
                            continue;
                        const double along = std::abs((fx * cs + fy * sn) / unit);
                        const double k = weight * (1 - smoothPc(half * (1 - taper), half, along)) * std::exp(-across * across);
                        addTo(light.data() + (size_t(y) * size_t(w) + size_t(x)) * 3, k * st.r, k * st.g, k * st.b);
                    }
                }
            }
        },
        8);
    // Los rayos, uno detrás de otro (cada píxel que cruzan, una vez).
    for (const Ray& ray : level.rays) {
        const double sn = std::sin(ray.angle * kDeg), cs = std::cos(ray.angle * kDeg);
        const double r0 = ray.r0 * unit, r1 = ray.r1 * unit, length = std::max(r1 - r0, 1e-6), fade = std::max(ray.fade, 1e-3);
        const double sx = g.cx + r0 * cs, sy = g.cy + r0 * sn, ex = g.cx + r1 * cs, ey = g.cy + r1 * sn;
        if (std::max(sx, ex) < -1 || std::min(sx, ex) > w + 1 || std::max(sy, ey) < -1 || std::min(sy, ey) > h + 1)
            continue;
        const double steps = clampd(std::ceil((r1 - r0) / 0.35), 0, 1e6);
        bool first = true;
        double lx = 0, ly = 0;
        for (int i = 0; i < steps; ++i) {
            const double rad = r0 + i * 0.35;
            const double X = std::floor(g.cx + rad * cs), Y = std::floor(g.cy + rad * sn);
            if (!first && X == lx && Y == ly)
                continue;
            first = false;
            lx = X;
            ly = Y;
            if (X < 0 || Y < 0 || X >= w || Y >= h)
                continue;
            const double pos = (rad - r0) / length;
            const double env = weight * clampd(std::min(pos, 1 - pos) / fade, 0, 1);
            addTo(light.data() + (size_t(Y) * size_t(w) + size_t(X)) * 3, env * ray.r, env * ray.g, env * ray.b);
        }
    }
}

bool lensFlare(const Job& j, const QByteArray& script)
{
    const std::shared_ptr<const Flare> flare = flareTables(script);
    if (!flare)
        return false;
    const int w = j.w, h = j.h, n = j.n();
    const QString lens = j.v.text("lens", "zoom");
    const auto found = flare->constFind(lens);
    const auto zoom = flare->constFind(QStringLiteral("zoom"));
    if (found == flare->cend() && zoom == flare->cend())
        return false;
    const std::vector<Level>& levels = found != flare->cend() ? *found : *zoom;
    double brightness = j.v.num("brightness", 100);
    if (!(brightness != 0))
        brightness = 100;
    brightness = clampd(brightness, 10, 300);
    const double cx = (j.v.num("centerX", 30) / 100) * w, cy = (j.v.num("centerY", 30) / 100) * h;
    const double ax = w / 2.0 - cx, ay = h / 2.0 - cy, len = std::sqrt(ax * ax + ay * ay);
    if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(len))
        return true;
    const FlareGeometry g{w, h, cx, cy, ax, ay, std::max(w / 800.0, 1e-6), len > 1e-6 ? -ay / len : 0, len > 1e-6 ? ax / len : 1};
    const Level* lo = &levels.front();
    const Level* hi = lo;
    double f = 0;
    if (brightness > lo->b) {
        const auto it = std::find_if(levels.begin(), levels.end(), [&](const Level& l) { return l.b >= brightness; });
        if (it == levels.end()) {
            lo = hi = &levels.back();
        } else {
            hi = &*it;
            lo = it == levels.begin() ? hi : &*(it - 1);
            const double span = hi->b - lo->b;
            f = span > 0 ? (brightness - lo->b) / span : 0;
        }
    }
    Floats light(size_t(n) * 3);
    j.report(0.1);
    addLevel(*lo, 1 - f, g, light, j.cancel);
    j.report(0.5);
    if (lo != hi)
        addLevel(*hi, f, g, light, j.cancel);
    if (j.cancel)
        return false;
    j.report(0.9);
    eachRow(h, j.cancel, [&](int y) {
        for (size_t i = size_t(y) * size_t(w), e = i + size_t(w); i < e; ++i)
            for (size_t k = 0; k < 3; ++k) {
                const double l = light[i * 3 + k];
                const double a = std::isfinite(l) ? clampd(l, 0, 1) : 0;
                const double c = j.src[i * 4 + k] / 255.0;
                j.dst[i * 4 + k] = toByte((c + a * std::max(1 - c, 0.0)) * 255);
            }
    });
    return !j.cancel;
}

// ---------------------------------------------------------------- Fibers
inline double hash01(int x, int y, int c, uint32_t seed)
{
    uint32_t h = (uint32_t(x) * 0x8da6b343u) ^ (uint32_t(y) * 0xd8163841u) ^ (uint32_t(c) * 0xcb1ab31fu) ^ (seed * 0x9e3779b9u);
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return double(h >> 8) / 16777216.0;
}

bool fibers(const Job& j)
{
    const int w = j.w, h = j.h;
    const double variance = clampd(j.v.num("variance", 16), 1, 64), strength = clampd(j.v.num("strength", 4), 1, 64);
    const uint32_t seed = uint32_t(int64_t(jsRound(j.v.num("seed", 1))));
    const Rgb fg = hexRgb(j.v.text("foreground", "#000000"), Rgb{0, 0, 0});
    const Rgb bg = hexRgb(j.v.text("background", "#ffffff"), Rgb{1, 1, 1});
    const double fx = 0.08 + (variance / 64) * 0.6;
    const double fy = (fx / (2 + strength * 1.5)) * (0.5 + variance / 32);
    struct Layer {
        double ax, ay, amp;
        uint32_t seed;
        std::vector<int> ix;
        Floats sx;
        size_t n = 0;
    };
    std::vector<Layer> layers;
    {
        double amp = 1, ax = fx, ay = fy;
        for (uint32_t o = 0; o < 4; ++o, amp *= 0.55, ax *= 2, ay *= 2)
            layers.push_back({ax, ay, amp, seed + o * 977u, {}, {}});
    }
    layers.push_back({0.9, fy * 0.25, 0, seed ^ 0x5bd1u, {}, {}});
    double norm = 0;
    for (Layer& l : layers) {
        norm += l.amp;
        l.n = size_t(std::floor((w - 1) * l.ax)) + 2;
        l.ix.resize(size_t(w));
        l.sx.resize(size_t(w));
        for (int x = 0; x < w; ++x) {
            const double X = x * l.ax, i = std::floor(X), t = X - i;
            l.ix[size_t(x)] = int(i);
            l.sx[size_t(x)] = float(t * t * (3 - 2 * t));
        }
    }
    const double contrast = 1.6 + variance / 40;
    std::atomic_int doneRows{0};
    parallelRows(
        0, h,
        [&](int y0, int y1) {
            std::array<std::vector<double>, 5> rows;
            for (size_t k = 0; k < 5; ++k)
                rows[k].resize(layers[k].n);
            for (int y = y0; y < y1 && !j.cancel; ++y) {
                for (size_t li = 0; li < 5; ++li) {
                    const Layer& l = layers[li];
                    const double Y = y * l.ay, fiy = std::floor(Y), t = Y - fiy, sy = t * t * (3 - 2 * t);
                    const int iy = int(fiy);
                    std::vector<double>& row = rows[li];
                    for (size_t k = 0; k < l.n; ++k) {
                        const double a = hash01(int(k), iy, 0, l.seed);
                        row[k] = a + (hash01(int(k), iy + 1, 0, l.seed) - a) * sy;
                    }
                }
                for (int x = 0; x < w; ++x) {
                    double sum = 0, grain = 0;
                    for (size_t li = 0; li < 5; ++li) {
                        const Layer& l = layers[li];
                        const size_t i = size_t(l.ix[size_t(x)]);
                        const std::vector<double>& r = rows[li];
                        const double value = r[i] + (r[i + 1] - r[i]) * l.sx[size_t(x)];
                        if (li < 4)
                            sum = li == 0 ? value * l.amp : sum + value * l.amp;
                        else
                            grain = value - 0.5;
                    }
                    const double t = clampd((sum / norm - 0.5) * contrast + 0.5 + grain * 0.25, 0, 1);
                    uint8_t* p = j.dst + (size_t(y) * size_t(w) + size_t(x)) * 4;
                    p[0] = toByte((fg[0] + (bg[0] - fg[0]) * t) * 255);
                    p[1] = toByte((fg[1] + (bg[1] - fg[1]) * t) * 255);
                    p[2] = toByte((fg[2] + (bg[2] - fg[2]) * t) * 255);
                    p[3] = 255;
                }
                if ((++doneRows & 31) == 0)
                    j.report(double(doneRows) / h);
            }
        },
        8);
    return !j.cancel;
}

constexpr const char* kLooks = "kaint.looks";
constexpr const char* kPhotoCraftRender = "kaint.photocraft.render";
// Las versiones de los paquetes que se portaron.
constexpr const char* kLooksVersion = "1.0.0";
constexpr const char* kPhotoCraftRenderVersion = "1.0.0";

} // namespace

bool has(const QString& pluginId, const QString& version, const QString& effectId)
{
    if (!g_enabled)
        return false;
    if (pluginId == QLatin1String(kLooks) && version == QLatin1String(kLooksVersion))
        return QStringList{QStringLiteral("moonlit"),  QStringLiteral("afternoon"), QStringLiteral("nightgrain"), QStringLiteral("crt"),
                           QStringLiteral("wornfilm"), QStringLiteral("comic"),     QStringLiteral("hdrdetail")}
            .contains(effectId);
    if (pluginId == QLatin1String(kPhotoCraftRender) && version == QLatin1String(kPhotoCraftRenderVersion))
        return effectId == QLatin1String("lighting") || effectId == QLatin1String("lensflare") || effectId == QLatin1String("fibers");
    return false;
}

bool render(const QString& pluginId, const QString& effectId, const uint8_t* rgba, int w, int h, const QJsonObject& values, uint8_t* out,
            const QByteArray& script, const std::function<void(double)>& progress, const std::atomic_bool& cancel)
{
    if (w <= 0 || h <= 0)
        return false;
    // (Desde varios hilos: que no se pisen al avisar.)
    std::mutex reportMutex;
    const Report report = [&](double f) {
        if (!progress)
            return;
        const std::lock_guard lock(reportMutex);
        progress(f);
    };
    const Job job{rgba, out, w, h, Values{values}, report, cancel};
    bool ok = false;
    if (pluginId == QLatin1String(kLooks)) {
        if (effectId == QLatin1String("moonlit"))
            ok = moonlight(job);
        else if (effectId == QLatin1String("afternoon"))
            ok = sunnyAfternoon(job);
        else if (effectId == QLatin1String("nightgrain"))
            ok = grainyNight(job);
        else if (effectId == QLatin1String("crt"))
            ok = tvMonitor(job);
        else if (effectId == QLatin1String("wornfilm"))
            ok = scratches(job);
        else if (effectId == QLatin1String("comic"))
            ok = comic(job);
        else if (effectId == QLatin1String("hdrdetail"))
            ok = hdrLook(job);
    } else if (pluginId == QLatin1String(kPhotoCraftRender)) {
        if (effectId == QLatin1String("lighting"))
            ok = lighting(job);
        else if (effectId == QLatin1String("lensflare"))
            ok = lensFlare(job, script);
        else if (effectId == QLatin1String("fibers"))
            ok = fibers(job);
    }
    if (ok)
        report(1);
    return ok;
}

void setEnabled(bool on)
{
    g_enabled = on;
}

bool enabled()
{
    return g_enabled;
}

} // namespace CatalogEffects
