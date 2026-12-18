/*
 * MIT License
 *
 * Copyright (c) 2026 ArtCraft Team and the PhotoCraft contributors
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */
// PhotoCraft Render para Kaint (paint.js): Lighting Effects, Lens Flare y Fibers de PhotoCraft
// (https://github.com/storytold/photocraft, MIT OR Apache-2.0; aquí, con la licencia MIT de
// arriba), portados de crates/algo/src/render.rs, lens_flare.rs y lens_flare_data.rs (las tablas
// de cada objetivo, convertidas con plugins/build-paintjs.py). Porte a Kaint: SSSerch.
// Los mismos cálculos que PhotoCraft, sobre los píxeles RGBA de 8 bits de Kaint (sRGB, de 0 a 1);
// los "bounds" de PhotoCraft son aquí la imagen (o el rectángulo de la selección).
"use strict";
const { range, select, checkbox, color } = paintDotJs.controls;

const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const DEG = Math.PI / 180;

function hexRgb(hex, fallback) {
    const m = /^#?([0-9a-f]{6})/i.exec(String(hex || ""));
    if (!m)
        return fallback;
    const n = parseInt(m[1], 16);
    return [((n >> 16) & 255) / 255, ((n >> 8) & 255) / 255, (n & 255) / 255];
}

function smoothstep(e0, e1, x) {
    if (e1 <= e0)
        return x >= e1 ? 1 : 0;
    const t = clamp((x - e0) / (e1 - e0), 0, 1);
    return t * t * (3 - 2 * t);
}

function reporter(progress) {
    return typeof progress === "function" ? progress : () => {};
}

// ---------------------------------------------------------------- Lighting Effects (render.rs)
// Sombreado Blinn-Phong de la imagen como superficie (con relieve de un canal) bajo una luz
// focal, puntual o infinita.
function lighting({ source, destination, width: w, height: h, values: v, progress }) {
    const report = reporter(progress);
    const short = Math.max(1, Math.min(w, h));
    const hscale = (clamp(v.height, 0, 100) / 100) * 0.06 * short;
    const gloss = clamp(v.gloss, -100, 100);
    const shininess = Math.pow(2, 1 + ((gloss + 100) / 200) * 7);
    const specK = ((gloss + 100) / 200) * 0.7;
    const metal = (clamp(v.metallic, -100, 100) + 100) / 200;
    const expo = Math.pow(2, clamp(v.exposure, -100, 100) / 50);
    const ambient = (clamp(v.ambience, -100, 100) / 100) * 0.5;
    const kind = v.lightType;
    const [lr, lg, lb] = hexRgb(v.color, [1, 1, 1]);
    const intensity = clamp(v.intensity, -100, 100);
    const lpx = (v.lightX / 100) * w, lpy = (v.lightY / 100) * h, lpz = clamp(v.lightZ / 100, 0, 10) * short;

    // El relieve: el canal elegido (blanco alto, o al revés).
    let hm = null;
    if (v.texture !== "none" && hscale > 0) {
        hm = new Float32Array(w * h);
        const ch = { red: 0, green: 1, blue: 2, alpha: 3 }[v.texture];
        for (let i = 0, p = 0; i < w * h; ++i, p += 4) {
            const t = ch === undefined ? (0.299 * source[p] + 0.587 * source[p + 1] + 0.114 * source[p + 2]) / 255 : source[p + ch] / 255;
            hm[i] = v.whiteIsHigh ? t : 1 - t;
        }
    }

    let ix = 0, iy = 0, iz = 1, axx = 0, axy = 0, axz = 0, outer = 0, inner = 0, reach = 1;
    if (kind === "infinite") {
        const a = v.angle * DEG, e = clamp(v.elevation, 0, 90) * DEG;
        ix = Math.cos(a) * Math.cos(e);
        iy = -Math.sin(a) * Math.cos(e);
        iz = Math.sin(e);
        const m = Math.max(Math.hypot(ix, iy, iz), 1e-9);
        ix /= m; iy /= m; iz /= m;
    } else if (kind === "point") {
        reach = Math.max(1, clamp(v.radius / 100, 0.01, 10) * short);
    } else {
        axx = (v.targetX / 100) * w - lpx;
        axy = (v.targetY / 100) * h - lpy;
        axz = -lpz;
        const m = Math.max(Math.hypot(axx, axy, axz), 1e-9);
        axx /= m; axy /= m; axz /= m;
        const cone = clamp(v.cone, 1, 89);
        outer = Math.cos(cone * DEG);
        inner = Math.max(Math.cos(cone * (clamp(v.hotspot, 0, 100) / 100) * DEG), outer + 1e-4);
    }

    for (let y = 0; y < h; ++y) {
        if ((y & 31) === 0)
            report(y / h);
        const fy = y + 0.5;
        for (let x = 0; x < w; ++x) {
            const p = (y * w + x) * 4;
            let nx = 0, ny = 0, nz = 1;
            if (hm) {
                const row = y * w;
                const hx = (hm[row + Math.min(x + 1, w - 1)] - hm[row + Math.max(x - 1, 0)]) * 0.5 * hscale;
                const hy = (hm[Math.min(y + 1, h - 1) * w + x] - hm[Math.max(y - 1, 0) * w + x]) * 0.5 * hscale;
                const m = Math.max(Math.sqrt(hx * hx + hy * hy + 1), 1e-9);
                nx = -hx / m; ny = -hy / m; nz = 1 / m;
            }
            let dx = ix, dy = iy, dz = iz, atten = 1;
            if (kind !== "infinite") {
                const fx = x + 0.5;
                const vx = lpx - fx, vy = lpy - fy, vz = lpz;
                const m = Math.max(Math.sqrt(vx * vx + vy * vy + vz * vz), 1e-9);
                dx = vx / m; dy = vy / m; dz = vz / m;
                if (kind === "point") {
                    const k = clamp(1 - Math.sqrt(vx * vx + vy * vy) / reach, 0, 1);
                    atten = k * k;
                } else {
                    atten = smoothstep(outer, inner, -(dx * axx + dy * axy + dz * axz));
                }
            }
            const r = source[p] / 255, g = source[p + 1] / 255, b = source[p + 2] / 255;
            let litR = ambient, litG = ambient, litB = ambient, sR = 0, sG = 0, sB = 0;
            if (atten > 0) {
                const inten = (intensity / 50) * atten;
                const ndl = Math.max(0, nx * dx + ny * dy + nz * dz);
                const hz = dz + 1, hm2 = Math.max(Math.sqrt(dx * dx + dy * dy + hz * hz), 1e-9);
                const s = Math.pow(Math.max(0, (nx * dx + ny * dy + nz * hz) / hm2), shininess) * specK * Math.max(inten, 0);
                litR += ndl * inten * lr;
                litG += ndl * inten * lg;
                litB += ndl * inten * lb;
                // Los brillos metálicos toman el color de la superficie; los de plástico, el de la luz.
                sR = s * (lr * (1 - metal) + r * metal);
                sG = s * (lg * (1 - metal) + g * metal);
                sB = s * (lb * (1 - metal) + b * metal);
            }
            destination[p] = clamp((r * litR + sR) * expo, 0, 1) * 255;
            destination[p + 1] = clamp((g * litG + sG) * expo, 0, 1) * 255;
            destination[p + 2] = clamp((b * litB + sB) * expo, 0, 1) * 255;
        }
    }
    report(1);
}

// ---------------------------------------------------------------- Lens Flare (lens_flare.rs)
// Los elementos de cada objetivo, a lo largo del eje que va del centro del destello (t = 0) al
// centro de la imagen (t = 1); tamaños en 1/800 del ancho. Entre dos brillos medidos, la mezcla.
const FLARE = /*@FLARE_DATA@*/ null;

// Suma 'weight' veces el perfil 'knots' ([d, r, g, b, ...]) a la distancia d; nada fuera de él.
function addProfile(knots, d, light, at, weight) {
    const n = knots.length / 4;
    if (d < knots[0] || d > knots[(n - 1) * 4])
        return;
    let lo = 0, hi = n;
    while (lo < hi) {
        const mid = (lo + hi) >> 1;
        if (knots[mid * 4] < d)
            lo = mid + 1;
        else
            hi = mid;
    }
    const i = lo;
    if (i === 0) {
        light[at] += weight * knots[1]; light[at + 1] += weight * knots[2]; light[at + 2] += weight * knots[3];
        return;
    }
    const a = (i - 1) * 4, b = i * 4, span = knots[b] - knots[a];
    const f = span > 0 ? (d - knots[a]) / span : 0;
    for (let k = 1; k <= 3; ++k)
        light[at + k - 1] += weight * (knots[a + k] + (knots[b + k] - knots[a + k]) * f);
}

function addLevel(level, weight, g, light) {
    if (weight <= 0)
        return;
    const { w, h, unit } = g;
    const point = (t, perp) => [g.cx + t * g.ax + perp * unit * g.nx, g.cy + t * g.ay + perp * unit * g.ny];
    for (const [t, perp, knots] of level.r) {
        const reach = knots[knots.length - 4] * unit;
        const [px, py] = point(t, perp);
        const x0 = clamp(Math.floor(px - reach), 0, w) || 0, x1 = clamp(Math.ceil(px + reach), 0, w) || 0;
        const y0 = clamp(Math.floor(py - reach), 0, h) || 0, y1 = clamp(Math.ceil(py + reach), 0, h) || 0;
        for (let y = y0; y < y1; ++y) {
            const fy = y + 0.5 - py;
            for (let x = x0; x < x1; ++x) {
                const fx = x + 0.5 - px;
                addProfile(knots, Math.sqrt(fx * fx + fy * fy) / unit, light, (y * w + x) * 3, weight);
            }
        }
    }
    for (const [t, perp, angle, half0, taper0, width0, r, gg, b] of level.s) {
        const [px, py] = point(t, perp);
        const sin = Math.sin(angle * DEG), cos = Math.cos(angle * DEG);
        const half = Math.max(half0, 1e-3), taper = clamp(taper0, 0.01, 1), width = Math.max(width0, 1e-3);
        for (let y = 0; y < h; ++y) {
            const fy = y + 0.5 - py;
            for (let x = 0; x < w; ++x) {
                const fx = x + 0.5 - px;
                const across = (-fx * sin + fy * cos) / unit / width;
                if (!(Math.abs(across) <= 4))
                    continue;
                const along = Math.abs((fx * cos + fy * sin) / unit);
                const k = weight * (1 - smoothstep(half * (1 - taper), half, along)) * Math.exp(-across * across);
                const at = (y * w + x) * 3;
                light[at] += k * r; light[at + 1] += k * gg; light[at + 2] += k * b;
            }
        }
    }
    // Rayos de un píxel desde el centro, sin suavizado: cada píxel que cruzan, una vez.
    for (const [angle, r0u, r1u, fade0, r, gg, b] of level.y) {
        const sin = Math.sin(angle * DEG), cos = Math.cos(angle * DEG);
        const r0 = r0u * unit, r1 = r1u * unit, length = Math.max(r1 - r0, 1e-6), fade = Math.max(fade0, 1e-3);
        const sx = g.cx + r0 * cos, sy = g.cy + r0 * sin, ex = g.cx + r1 * cos, ey = g.cy + r1 * sin;
        if (Math.max(sx, ex) < -1 || Math.min(sx, ex) > w + 1 || Math.max(sy, ey) < -1 || Math.min(sy, ey) > h + 1)
            continue;
        const steps = clamp(Math.ceil((r1 - r0) / 0.35), 0, 1e6);
        let lx = NaN, ly = NaN;
        for (let i = 0; i < steps; ++i) {
            const rad = r0 + i * 0.35;
            const X = Math.floor(g.cx + rad * cos), Y = Math.floor(g.cy + rad * sin);
            if (X === lx && Y === ly)
                continue;
            lx = X; ly = Y;
            if (X < 0 || Y < 0 || X >= w || Y >= h)
                continue;
            const pos = (rad - r0) / length;
            const env = weight * clamp(Math.min(pos, 1 - pos) / fade, 0, 1);
            const at = (Y * w + X) * 3;
            light[at] += env * r; light[at + 1] += env * gg; light[at + 2] += env * b;
        }
    }
}

function lensFlare({ source, destination, width: w, height: h, values: v, progress }) {
    const report = reporter(progress);
    const levels = FLARE[v.lens] || FLARE.zoom;
    const brightness = clamp(Number(v.brightness) || 100, 10, 300);
    const cx = (v.centerX / 100) * w, cy = (v.centerY / 100) * h;
    const ax = w / 2 - cx, ay = h / 2 - cy, len = Math.hypot(ax, ay);
    if (![cx, cy, len].every(Number.isFinite))
        return;
    const g = { w, h, cx, cy, ax, ay, unit: Math.max(w / 800, 1e-6),
                nx: len > 1e-6 ? -ay / len : 0, ny: len > 1e-6 ? ax / len : 1 };
    // Los dos brillos medidos alrededor del pedido y el peso del segundo.
    let lo = levels[0], hi = lo, f = 0;
    if (brightness > lo.b) {
        const i = levels.findIndex((l) => l.b >= brightness);
        if (i < 0) {
            lo = hi = levels[levels.length - 1];
        } else {
            hi = levels[i];
            lo = levels[i - 1] || hi;
            const span = hi.b - lo.b;
            f = span > 0 ? (brightness - lo.b) / span : 0;
        }
    }
    const light = new Float32Array(w * h * 3);
    report(0.1);
    addLevel(lo, 1 - f, g, light);
    report(0.5);
    if (lo !== hi)
        addLevel(hi, f, g, light);
    report(0.9);
    // La luz, en modo Trama (screen).
    for (let i = 0, p = 0; i < w * h; ++i, p += 4)
        for (let k = 0; k < 3; ++k) {
            const l = light[i * 3 + k];
            const a = Number.isFinite(l) ? clamp(l, 0, 1) : 0;
            const c = source[p + k] / 255;
            destination[p + k] = (c + a * Math.max(1 - c, 0)) * 255;
        }
    report(1);
}

// ---------------------------------------------------------------- Fibers (render.rs)
function hash01(x, y, c, seed) {
    let h = Math.imul(x, 0x8da6b343) ^ Math.imul(y, 0xd8163841) ^ Math.imul(c, 0xcb1ab31f) ^ Math.imul(seed, 0x9e3779b9);
    h ^= h >>> 16;
    h = Math.imul(h, 0x7feb352d);
    h ^= h >>> 15;
    h = Math.imul(h, 0x846ca68b);
    h ^= h >>> 16;
    return (h >>> 8) / 16777216;
}

// Vetas verticales entre los dos colores: la varianza, lo rápido que cambia el color entre
// fibras (y lo cortas que son); la fuerza, lo que se estira cada fibra.
// El ruido de valor de PhotoCraft (value_noise: bilineal con suavizado entre los puntos de una
// rejilla), calculado por filas: en una fila, y es la misma para todos los píxeles, así que se
// interpola primero en vertical cada punto de la rejilla y luego, por píxel, solo en horizontal
// (el mismo resultado, sin repetir los hash de los puntos que comparten los píxeles vecinos).
function fibers({ destination, width: w, height: h, values: v, progress }) {
    const report = reporter(progress);
    const variance = clamp(v.variance, 1, 64), strength = clamp(v.strength, 1, 64);
    const seed = Math.round(v.seed) >>> 0;
    const fg = hexRgb(v.foreground, [0, 0, 0]), bg = hexRgb(v.background, [1, 1, 1]);
    const fx = 0.08 + (variance / 64) * 0.6;
    const fy = (fx / (2 + strength * 1.5)) * (0.5 + variance / 32);
    // Cuatro octavas y el grano fino por columna (la textura de pelo).
    const layers = [];
    for (let o = 0, amp = 1, ax = fx, ay = fy; o < 4; ++o, amp *= 0.55, ax *= 2, ay *= 2)
        layers.push({ ax, ay, amp, seed: (seed + o * 977) >>> 0 });
    layers.push({ ax: 0.9, ay: fy * 0.25, amp: 0, seed: (seed ^ 0x5bd1) >>> 0 });
    let norm = 0;
    for (const l of layers) {
        norm += l.amp;
        const n = Math.floor((w - 1) * l.ax) + 2;
        l.ix = new Int32Array(w);
        l.sx = new Float32Array(w);
        for (let x = 0; x < w; ++x) {
            const X = x * l.ax, i = Math.floor(X), t = X - i;
            l.ix[x] = i;
            l.sx[x] = t * t * (3 - 2 * t);
        }
        l.row = new Float64Array(n);
    }
    const contrast = 1.6 + variance / 40;
    for (let y = 0; y < h; ++y) {
        if ((y & 31) === 0)
            report(y / h);
        for (const l of layers) {
            const Y = y * l.ay, iy = Math.floor(Y), t = Y - iy, sy = t * t * (3 - 2 * t);
            for (let k = 0; k < l.row.length; ++k) {
                const a = hash01(k, iy, 0, l.seed);
                l.row[k] = a + (hash01(k, iy + 1, 0, l.seed) - a) * sy;
            }
        }
        const [o0, o1, o2, o3, gr] = layers;
        for (let x = 0; x < w; ++x) {
            let i = o0.ix[x], r = o0.row;
            let sum = (r[i] + (r[i + 1] - r[i]) * o0.sx[x]) * o0.amp;
            i = o1.ix[x]; r = o1.row;
            sum += (r[i] + (r[i + 1] - r[i]) * o1.sx[x]) * o1.amp;
            i = o2.ix[x]; r = o2.row;
            sum += (r[i] + (r[i + 1] - r[i]) * o2.sx[x]) * o2.amp;
            i = o3.ix[x]; r = o3.row;
            sum += (r[i] + (r[i + 1] - r[i]) * o3.sx[x]) * o3.amp;
            i = gr.ix[x]; r = gr.row;
            const grain = r[i] + (r[i + 1] - r[i]) * gr.sx[x] - 0.5;
            const t = clamp((sum / norm - 0.5) * contrast + 0.5 + grain * 0.25, 0, 1);
            const p = (y * w + x) * 4;
            destination[p] = (fg[0] + (bg[0] - fg[0]) * t) * 255;
            destination[p + 1] = (fg[1] + (bg[1] - fg[1]) * t) * 255;
            destination[p + 2] = (fg[2] + (bg[2] - fg[2]) * t) * 255;
            destination[p + 3] = 255;
        }
    }
    report(1);
}

paintDotJs.registerPlugin({
    effects: [
        {
            id: "lighting",
            name: "Lighting Effects",
            category: "Render",
            controls: [
                select("lightType", "Light type", "spot", [["spot", "Spot"], ["point", "Point"], ["infinite", "Infinite"]]),
                range("lightX", "Light X (%)", -100, 200, 25),
                range("lightY", "Light Y (%)", -100, 200, 20),
                range("lightZ", "Light height (%)", 0, 1000, 60),
                range("targetX", "Spot target X (%)", -100, 200, 50),
                range("targetY", "Spot target Y (%)", -100, 200, 55),
                range("cone", "Spot cone (°)", 1, 89, 45),
                range("hotspot", "Spot hotspot (%)", 0, 100, 50),
                range("radius", "Point reach (%)", 1, 1000, 80),
                range("angle", "Infinite angle (°)", 0, 360, 135),
                range("elevation", "Infinite elevation (°)", 0, 90, 45),
                color("color", "Light color", "#ffffff"),
                range("intensity", "Intensity", -100, 100, 75),
                range("gloss", "Gloss", -100, 100, 0),
                range("metallic", "Metallic", -100, 100, 0),
                range("exposure", "Exposure", -100, 100, 0),
                range("ambience", "Ambience", -100, 100, 8),
                select("texture", "Texture", "none", [["none", "None"], ["luminance", "Luminance"], ["red", "Red"], ["green", "Green"],
                                                      ["blue", "Blue"], ["alpha", "Alpha"]]),
                range("height", "Texture height", 0, 100, 50),
                checkbox("whiteIsHigh", "White is high", true),
            ],
            render: lighting,
        },
        {
            id: "lensflare",
            name: "Lens Flare",
            category: "Render",
            controls: [
                select("lens", "Lens type", "zoom", [["zoom", "50–300 mm zoom"], ["prime35", "35 mm prime"], ["prime105", "105 mm prime"],
                                                     ["moviePrime", "Movie prime"]]),
                range("brightness", "Brightness (%)", 10, 300, 100),
                range("centerX", "Center X (%)", 0, 100, 30),
                range("centerY", "Center Y (%)", 0, 100, 30),
            ],
            render: lensFlare,
        },
        {
            id: "fibers",
            name: "Fibers",
            category: "Render",
            controls: [
                range("variance", "Variance", 1, 64, 16),
                range("strength", "Strength", 1, 64, 4),
                color("foreground", "Color 1", "#000000"),
                color("background", "Color 2", "#ffffff"),
                range("seed", "Seed", 0, 9999, 1),
            ],
            render: fibers,
        },
    ],
});
