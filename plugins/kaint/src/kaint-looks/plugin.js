// Kaint Looks (paint.js): efectos de luz y de estilo para Kaint y Kaint.HTML. Escritos para Kaint
// por SSSerch (MIT); los nombres y los controles principales son los de los efectos que pidió la
// comunidad (los de Photoshop Touch), pero los algoritmos son propios.
//
// En Kaint de escritorio no se ejecuta esto, sino lo mismo en C++ (src/core/plugins/
// CatalogEffects.cpp), mucho más rápido: si se cambia algo aquí, hay que cambiarlo también allí y
// subir la versión del paquete.
//
// Todos trabajan con los píxeles RGBA de 8 bits de Kaint, de 0 a 1, y escalan sus tamaños con la
// imagen (1000 px de lado = escala 1), así que la vista previa y el resultado se parecen.
"use strict";
const { range, select, checkbox, color } = paintDotJs.controls;

const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const mix = (a, b, t) => a + (b - a) * t;
const luma = (r, g, b) => 0.299 * r + 0.587 * g + 0.114 * b;
const scaleOf = (w, h) => Math.max(w, h) / 1000;

function smoothstep(e0, e1, x) {
    const t = clamp((x - e0) / (e1 - e0), 0, 1);
    return t * t * (3 - 2 * t);
}

function reporter(progress) {
    return typeof progress === "function" ? progress : () => {};
}

// Canales R, G y B de 0 a 1.
function planes(source, n) {
    const r = new Float32Array(n), g = new Float32Array(n), b = new Float32Array(n);
    for (let i = 0, p = 0; i < n; ++i, p += 4) {
        r[i] = source[p] / 255;
        g[i] = source[p + 1] / 255;
        b[i] = source[p + 2] / 255;
    }
    return [r, g, b];
}

// Desenfoque de caja separable (tres pasadas, casi gaussiano) de un canal, en su sitio.
function blur(a, w, h, radius) {
    const r = Math.round(radius / 1.73);
    if (r < 1)
        return a;
    const tmp = new Float32Array(a.length), d = 2 * r + 1;
    for (let pass = 0; pass < 3; ++pass) {
        for (let y = 0; y < h; ++y) {
            const row = y * w;
            let s = 0;
            for (let k = -r; k <= r; ++k)
                s += a[row + clamp(k, 0, w - 1)];
            for (let x = 0; x < w; ++x) {
                tmp[row + x] = s / d;
                s += a[row + Math.min(x + r + 1, w - 1)] - a[row + Math.max(x - r, 0)];
            }
        }
        for (let x = 0; x < w; ++x) {
            let s = 0;
            for (let k = -r; k <= r; ++k)
                s += tmp[clamp(k, 0, h - 1) * w + x];
            for (let y = 0; y < h; ++y) {
                a[y * w + x] = s / d;
                s += tmp[Math.min(y + r + 1, h - 1) * w + x] - tmp[Math.max(y - r, 0) * w + x];
            }
        }
    }
    return a;
}

// Ruido determinista de 0 a 1 por píxel y semilla.
function hash(x, y, seed) {
    let h = Math.imul(x | 0, 0x27d4eb2d) ^ Math.imul(y | 0, 0x165667b1) ^ Math.imul(seed | 0, 0x9e3779b9);
    h = Math.imul(h ^ (h >>> 15), 0x85ebca6b);
    h = Math.imul(h ^ (h >>> 13), 0xc2b2ae35);
    return ((h ^ (h >>> 16)) >>> 8) / 16777216;
}

// Ruido suave (de valor) de 0 a 1.
function noise(x, y, seed) {
    const ix = Math.floor(x), iy = Math.floor(y), tx = x - ix, ty = y - iy;
    const sx = tx * tx * (3 - 2 * tx), sy = ty * ty * (3 - 2 * ty);
    const top = mix(hash(ix, iy, seed), hash(ix + 1, iy, seed), sx);
    return mix(top, mix(hash(ix, iy + 1, seed), hash(ix + 1, iy + 1, seed), sx), sy);
}

// Números aleatorios repetibles (mulberry32).
function rng(seed) {
    let s = seed >>> 0;
    return () => {
        s = (s + 0x6d2b79f5) >>> 0;
        let t = Math.imul(s ^ (s >>> 15), 1 | s);
        t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
        return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
    };
}

// Oscurecimiento de los bordes: 1 en el centro, 1 - amount en las esquinas.
function vignette(x, y, w, h, amount) {
    const u = (x + 0.5) / w * 2 - 1, v = (y + 0.5) / h * 2 - 1;
    return 1 - amount * smoothstep(0.35, 1.45, Math.sqrt(u * u + v * v));
}

function hexRgb(hex, fallback) {
    const m = /^#?([0-9a-f]{6})/i.exec(String(hex || ""));
    if (!m)
        return fallback;
    const n = parseInt(m[1], 16);
    return [((n >> 16) & 255) / 255, ((n >> 8) & 255) / 255, (n & 255) / 255];
}

function write(destination, p, r, g, b) {
    destination[p] = clamp(r, 0, 1) * 255;
    destination[p + 1] = clamp(g, 0, 1) * 255;
    destination[p + 2] = clamp(b, 0, 1) * 255;
}

// ---------------------------------------------------------------- Moonlight
// Noche de luna: casi sin color, de un azul marino en las sombras a un blanco azulado en las
// luces, más oscura, y con un halo frío en las zonas claras.
function moonlit({ source, destination, width: w, height: h, values: v, progress }) {
    const report = reporter(progress), n = w * h, s = scaleOf(w, h);
    const strength = v.strength / 100, blue = v.blue / 100, gamma = 1 + v.darkness / 45, glow = v.glow / 100;
    const [R, G, B] = planes(source, n);
    let halo = null;
    if (glow > 0) {
        halo = new Float32Array(n);
        for (let i = 0; i < n; ++i)
            halo[i] = smoothstep(0.55, 1, luma(R[i], G[i], B[i]));
        blur(halo, w, h, 18 * s + 2);
    }
    report(0.5);
    for (let i = 0, p = 0; i < n; ++i, p += 4) {
        const l = luma(R[i], G[i], B[i]);
        const t = Math.pow(l, gamma);
        // Degradado de la noche y un poco del color de antes.
        let r = mix(t, mix(0.015, 0.78, t), blue) + (R[i] - l) * 0.2;
        let g = mix(t, mix(0.03, 0.86, t), blue) + (G[i] - l) * 0.2;
        let b = mix(t, mix(0.1, 1.0, t), blue) + (B[i] - l) * 0.2;
        if (halo) {
            const k = halo[i] * glow * 0.6;
            r += (1 - r) * k * 0.75;
            g += (1 - g) * k * 0.85;
            b += (1 - b) * k;
        }
        write(destination, p, mix(R[i], r, strength), mix(G[i], g, strength), mix(B[i], b, strength));
    }
    report(1);
}

// ---------------------------------------------------------------- Sunny Afternoon
// Tarde de sol: tonos cálidos, sombras algo rojizas, una bruma dorada, resplandor en las luces y
// los bordes un poco más oscuros.
function afternoon({ source, destination, width: w, height: h, values: v, progress }) {
    const report = reporter(progress), n = w * h, s = scaleOf(w, h);
    const amount = v.intensity / 100, warmth = v.warmth / 100, haze = v.haze / 100, glow = v.glow / 100, vig = v.vignette / 100;
    const [R, G, B] = planes(source, n);
    for (let i = 0; i < n; ++i) {
        const l = luma(R[i], G[i], B[i]);
        let r = R[i] * (1 + 0.14 * warmth), g = G[i] * (1 + 0.04 * warmth), b = B[i] * (1 - 0.16 * warmth);
        // Sombras cálidas.
        const sh = (1 - l) * (1 - l) * 0.12 * warmth;
        r += sh * 0.9;
        g += sh * 0.35;
        b += sh * 0.2;
        // Bruma dorada (menos contraste).
        const k = haze * 0.35 * (1 - l * 0.4);
        R[i] = mix(r, 1.0, k);
        G[i] = mix(g, 0.88, k);
        B[i] = mix(b, 0.68, k);
    }
    report(0.4);
    let gR = null, gG = null, gB = null;
    if (glow > 0) {
        gR = new Float32Array(n); gG = new Float32Array(n); gB = new Float32Array(n);
        for (let i = 0; i < n; ++i) {
            const k = smoothstep(0.45, 1, luma(R[i], G[i], B[i]));
            gR[i] = R[i] * k; gG[i] = G[i] * k; gB[i] = B[i] * k;
        }
        const radius = 25 * s + 2;
        blur(gR, w, h, radius); blur(gG, w, h, radius); blur(gB, w, h, radius);
    }
    report(0.8);
    for (let y = 0, i = 0; y < h; ++y)
        for (let x = 0; x < w; ++x, ++i) {
            let r = R[i], g = G[i], b = B[i];
            if (gR) {
                // Trama.
                r = 1 - (1 - r) * (1 - gR[i] * glow);
                g = 1 - (1 - g) * (1 - gG[i] * glow);
                b = 1 - (1 - b) * (1 - gB[i] * glow);
            }
            const m = vignette(x, y, w, h, vig * 0.6), p = i * 4;
            // (Viñeta tostada: el azul baja algo más.) Con menos intensidad, más de la imagen de antes.
            write(destination, p, mix(source[p] / 255, r * m, amount), mix(source[p + 1] / 255, g * Math.pow(m, 1.15), amount),
                  mix(source[p + 2] / 255, b * Math.pow(m, 1.35), amount));
        }
    report(1);
}

// ---------------------------------------------------------------- Grainy Night
// Foto de noche con mucho grano: oscura, apagada, con un tono verdoso o azul y grano grueso, más
// fuerte en las sombras.
function nightGrain({ source, destination, width: w, height: h, values: v, progress }) {
    const report = reporter(progress), n = w * h;
    const amount = v.grain / 100, size = Math.max(1, v.size), gamma = 1 + (100 - v.brightness) / 50, keep = v.color / 100;
    const seed = Math.round(v.seed) | 0;
    const tint = { green: [0.9, 1.0, 0.88], blue: [0.84, 0.94, 1.08], warm: [1.08, 0.96, 0.82], none: [1, 1, 1] }[v.tint] || [1, 1, 1];
    for (let y = 0; y < h; ++y) {
        if ((y & 63) === 0)
            report(y / h);
        for (let x = 0; x < w; ++x) {
            const p = (y * w + x) * 4;
            const r0 = source[p] / 255, g0 = source[p + 1] / 255, b0 = source[p + 2] / 255;
            const l = luma(r0, g0, b0);
            const t = Math.pow(l, gamma);
            const f = l > 1e-4 ? t / l : 0;
            let r = mix(t, r0 * f, keep) * tint[0], g = mix(t, g0 * f, keep) * tint[1], b = mix(t, b0 * f, keep) * tint[2];
            // Grano: de luminancia (de su tamaño) y un poco de color, más fuerte en las sombras.
            const lum = size > 1 ? noise(x / size, y / size, seed) * 0.7 + hash(x, y, seed + 7) * 0.3 : hash(x, y, seed);
            const k = amount * 0.42 * (1 - 0.6 * t);
            const gl = (lum - 0.5) * k;
            r += gl + (hash(x, y, seed + 11) - 0.5) * k * 0.25;
            g += gl + (hash(x, y, seed + 13) - 0.5) * k * 0.25;
            b += gl + (hash(x, y, seed + 17) - 0.5) * k * 0.25;
            write(destination, p, r, g, b);
        }
    }
    report(1);
}

// ---------------------------------------------------------------- TV Monitor
// Pantalla de tubo: la imagen curvada, con líneas de barrido, la máscara de franjas RGB, un poco
// de resplandor y las esquinas oscuras. La intensidad lo hace todo a la vez más o menos fuerte.
function crt({ source, destination, width: w, height: h, values: v, progress }) {
    const report = reporter(progress), n = w * h, amount = v.intensity / 100;
    const period = Math.max(2, v.lines), scan = (v.scanlines / 100) * amount, mask = (v.mask / 100) * amount;
    const glow = (v.glow / 100) * amount;
    const k = (v.curvature / 100) * 0.18 * amount, vig = (v.vignette / 100) * amount;
    // La imagen curvada (bilineal), y fuera de ella, negro.
    const R = new Float32Array(n), G = new Float32Array(n), B = new Float32Array(n), A = new Float32Array(n);
    for (let y = 0; y < h; ++y) {
        for (let x = 0; x < w; ++x) {
            const i = y * w + x;
            const u = ((x + 0.5) / w) * 2 - 1, vv = ((y + 0.5) / h) * 2 - 1;
            const d = 1 + k * (u * u + vv * vv);
            const sx = ((u * d + 1) / 2) * w - 0.5, sy = ((vv * d + 1) / 2) * h - 0.5;
            if (sx < -0.5 || sy < -0.5 || sx > w - 0.5 || sy > h - 0.5) {
                A[i] = 1;
                continue;
            }
            const x0 = clamp(Math.floor(sx), 0, w - 1), y0 = clamp(Math.floor(sy), 0, h - 1);
            const x1 = Math.min(x0 + 1, w - 1), y1 = Math.min(y0 + 1, h - 1);
            const fx = clamp(sx - x0, 0, 1), fy = clamp(sy - y0, 0, 1);
            const p00 = (y0 * w + x0) * 4, p10 = (y0 * w + x1) * 4, p01 = (y1 * w + x0) * 4, p11 = (y1 * w + x1) * 4;
            const w00 = (1 - fx) * (1 - fy) / 255, w10 = fx * (1 - fy) / 255, w01 = (1 - fx) * fy / 255, w11 = fx * fy / 255;
            R[i] = source[p00] * w00 + source[p10] * w10 + source[p01] * w01 + source[p11] * w11;
            G[i] = source[p00 + 1] * w00 + source[p10 + 1] * w10 + source[p01 + 1] * w01 + source[p11 + 1] * w11;
            B[i] = source[p00 + 2] * w00 + source[p10 + 2] * w10 + source[p01 + 2] * w01 + source[p11 + 2] * w11;
            A[i] = source[p00 + 3] * w00 + source[p10 + 3] * w10 + source[p01 + 3] * w01 + source[p11 + 3] * w11;
        }
    }
    report(0.35);
    let gR = null, gG = null, gB = null;
    if (glow > 0) {
        gR = R.slice(); gG = G.slice(); gB = B.slice();
        const radius = period * 2.5;
        blur(gR, w, h, radius); blur(gG, w, h, radius); blur(gB, w, h, radius);
    }
    report(0.7);
    const triad = Math.max(1, Math.round(period / 3));
    for (let y = 0; y < h; ++y) {
        // Las líneas: oscuras entre medias (menos donde la imagen es clara).
        const line = 0.5 + 0.5 * Math.cos((2 * Math.PI * (y % period + 0.5)) / period - Math.PI);
        for (let x = 0; x < w; ++x) {
            const i = y * w + x, p = i * 4;
            let r = R[i], g = G[i], b = B[i];
            const l = luma(r, g, b);
            const f = 1 - scan * 0.8 * (1 - line) * (1 - 0.35 * l);
            const col = Math.floor(x / triad) % 3;
            const dim = 1 - mask * 0.55;
            r *= f * (col === 0 ? 1 + mask * 0.25 : dim);
            g *= f * (col === 1 ? 1 + mask * 0.25 : dim);
            b *= f * (col === 2 ? 1 + mask * 0.25 : dim);
            if (gR) {
                r = 1 - (1 - r) * (1 - gR[i] * glow * 0.7);
                g = 1 - (1 - g) * (1 - gG[i] * glow * 0.7);
                b = 1 - (1 - b) * (1 - gB[i] * glow * 0.7);
            }
            const m = vignette(x, y, w, h, vig * 0.8);
            write(destination, p, r * m, g * m, b * m);
            destination[p + 3] = clamp(A[i], 0, 1) * 255;
        }
    }
    report(1);
}

// ---------------------------------------------------------------- Scratches
// Película vieja: rayas (con su suavidad, inclinación, escala y color), virada a sepia, con los
// negros lavados, motas de polvo, grano y viñeta.
function scratches({ source, destination, width: w, height: h, values: v, progress }) {
    const report = reporter(progress), n = w * h, s = scaleOf(w, h);
    const sepia = v.sepia / 100, grain = v.grain / 100, vig = v.vignette / 100;
    const soft = v.softness / 100, scale = v.scale / 100, slope = Math.tan((clamp(v.angle, -60, 60) * Math.PI) / 180);
    const tone = hexRgb(v.color, [0.92, 0.89, 0.83]);
    const seed = Math.round(v.seed) | 0, random = rng(seed * 7919 + 13);
    const R = new Float32Array(n), G = new Float32Array(n), B = new Float32Array(n);
    for (let y = 0, i = 0; y < h; ++y)
        for (let x = 0; x < w; ++x, ++i) {
            const p = i * 4;
            const r0 = source[p] / 255, g0 = source[p + 1] / 255, b0 = source[p + 2] / 255;
            const l = luma(r0, g0, b0) * 0.9 + 0.06;
            const m = vignette(x, y, w, h, vig * 0.75);
            const gr = (hash(x, y, seed) - 0.5) * grain * 0.18;
            R[i] = (mix(r0 * 0.9 + 0.06, l * 1.07 + 0.04, sepia) + gr) * m;
            G[i] = (mix(g0 * 0.9 + 0.06, l * 0.88 + 0.02, sepia) + gr) * m;
            B[i] = (mix(b0 * 0.9 + 0.06, l * 0.66, sepia) + gr) * m;
        }
    report(0.4);
    // Rayas: finas (más anchas y tenues cuanto más suaves), de arriba abajo o a trozos, con la
    // inclinación pedida; la mayoría claras (del color elegido).
    const count = Math.round((v.intensity / 100) * 14 * Math.max(1, w / 1000) + (v.intensity > 0 ? 1 : 0));
    for (let k = 0; k < count; ++k) {
        const x0 = random() * w, drift = (random() - 0.5) * 0.04, wob = (0.5 + random() * 2) * s * scale;
        const freq = (0.002 + random() * 0.01) / scale;
        const ya = random() < 0.6 ? 0 : random() * h, yb = random() < 0.6 ? h : ya + random() * (h - ya);
        const width = (0.6 + random() * 1.2) * Math.max(1, s) * scale * (1 + soft * 3), light = random() < 0.8;
        const power = (0.35 + random() * 0.5) * (1 - soft * 0.6), phase = random() * 100;
        for (let y = Math.floor(ya); y < Math.min(h, Math.ceil(yb)); ++y) {
            const cx = x0 + slope * (y - h / 2) + drift * (y - ya) + Math.sin(y * freq + phase) * wob;
            const flicker = power * (0.6 + 0.4 * noise(y * 0.05, k, seed));
            for (let x = Math.max(0, Math.floor(cx - width - 1)); x <= Math.min(w - 1, Math.ceil(cx + width + 1)); ++x) {
                const a = flicker * clamp(1 - Math.abs(x + 0.5 - cx) / width, 0, 1);
                if (a <= 0)
                    continue;
                const i = y * w + x;
                if (light) {
                    R[i] = mix(R[i], tone[0], a); G[i] = mix(G[i], tone[1], a); B[i] = mix(B[i], tone[2], a);
                } else {
                    R[i] = mix(R[i], 0.08, a); G[i] = mix(G[i], 0.08 * 0.97, a); B[i] = mix(B[i], 0.08 * 0.9, a);
                }
            }
        }
    }
    report(0.7);
    // Motas de polvo: manchas pequeñas y suaves, oscuras o claras.
    const specks = Math.round((v.dust / 100) * 500 * (n / 1e6) + (v.dust > 0 ? 2 : 0));
    for (let k = 0; k < specks; ++k) {
        const cx = random() * w, cy = random() * h, rad = (0.6 + random() * random() * 4) * Math.max(1, s);
        const t = random() < 0.7 ? 0.05 : 0.95, power = 0.5 + random() * 0.5;
        for (let y = Math.max(0, Math.floor(cy - rad - 1)); y <= Math.min(h - 1, Math.ceil(cy + rad + 1)); ++y)
            for (let x = Math.max(0, Math.floor(cx - rad - 1)); x <= Math.min(w - 1, Math.ceil(cx + rad + 1)); ++x) {
                const dx = x + 0.5 - cx, dy = y + 0.5 - cy;
                const a = power * clamp(rad + 0.5 - Math.sqrt(dx * dx + dy * dy), 0, 1);
                if (a <= 0)
                    continue;
                const i = y * w + x;
                R[i] = mix(R[i], t, a); G[i] = mix(G[i], t, a); B[i] = mix(B[i], t, a);
            }
    }
    for (let i = 0; i < n; ++i)
        write(destination, i * 4, R[i], G[i], B[i]);
    report(1);
}

// ---------------------------------------------------------------- Comic
// Cómic: colores planos y vivos en pocos tonos, contornos de tinta y, si se quiere, puntos de
// trama en las sombras.
function comic({ source, destination, width: w, height: h, values: v, progress }) {
    const report = reporter(progress), n = w * h, s = scaleOf(w, h);
    const levels = Math.max(2, Math.round(v.levels)), sat = v.saturation / 100, edges = v.edges / 100;
    const [R, G, B] = planes(source, n);
    const smooth = 1.5 * s + 1;
    blur(R, w, h, smooth); blur(G, w, h, smooth); blur(B, w, h, smooth);
    const L = new Float32Array(n);
    for (let i = 0; i < n; ++i)
        L[i] = luma(R[i], G[i], B[i]);
    report(0.3);
    // Tinta: bordes (Sobel) de la luminancia suavizada, engordados al grosor pedido.
    let ink = new Float32Array(n);
    const th = 0.5 - edges * 0.44;
    for (let y = 0; y < h; ++y)
        for (let x = 0; x < w; ++x) {
            const xm = Math.max(x - 1, 0), xp = Math.min(x + 1, w - 1), ym = Math.max(y - 1, 0) * w, yp = Math.min(y + 1, h - 1) * w, yc = y * w;
            const gx = L[ym + xp] + 2 * L[yc + xp] + L[yp + xp] - L[ym + xm] - 2 * L[yc + xm] - L[yp + xm];
            const gy = L[yp + xm] + 2 * L[yp + x] + L[yp + xp] - L[ym + xm] - 2 * L[ym + x] - L[ym + xp];
            ink[yc + x] = smoothstep(th, th * 1.6 + 0.02, Math.sqrt(gx * gx + gy * gy));
        }
    const grow = Math.round((v.thickness - 1) * Math.max(1, s));
    if (grow > 0) {
        const tmp = new Float32Array(n);
        for (let y = 0; y < h; ++y)
            for (let x = 0; x < w; ++x) {
                let m = 0;
                for (let k = Math.max(0, x - grow); k <= Math.min(w - 1, x + grow); ++k)
                    m = Math.max(m, ink[y * w + k]);
                tmp[y * w + x] = m;
            }
        for (let y = 0; y < h; ++y)
            for (let x = 0; x < w; ++x) {
                let m = 0;
                for (let k = Math.max(0, y - grow); k <= Math.min(h - 1, y + grow); ++k)
                    m = Math.max(m, tmp[k * w + x]);
                ink[y * w + x] = m;
            }
    }
    report(0.7);
    const cell = Math.max(3, v.dotSize * Math.max(1, s)), cos = Math.SQRT1_2, sin = Math.SQRT1_2;
    for (let y = 0, i = 0; y < h; ++y)
        for (let x = 0; x < w; ++x, ++i) {
            const l = L[i];
            // Tonos planos: la luminancia en pocos niveles, con el color (más vivo) encima.
            const q = Math.round(l * (levels - 1)) / (levels - 1);
            const f = (q + 0.04) / (l + 0.04);
            let r = (l + (R[i] - l) * sat) * f, g = (l + (G[i] - l) * sat) * f, b = (l + (B[i] - l) * sat) * f;
            if (v.dots && l < 0.5) {
                // Puntos a 45°, más grandes cuanto más oscuro.
                const u = (x * cos + y * sin) / cell, vv = (-x * sin + y * cos) / cell;
                const du = u - Math.floor(u) - 0.5, dv = vv - Math.floor(vv) - 0.5;
                const radius = 0.45 * Math.sqrt(clamp((0.5 - l) / 0.5, 0, 1));
                const a = clamp((radius - Math.sqrt(du * du + dv * dv)) * cell, 0, 1) * 0.4;
                r *= 1 - a; g *= 1 - a; b *= 1 - a;
            }
            const k = ink[i] * (v.inkStrength / 100);
            write(destination, i * 4, mix(r, 0.04, k), mix(g, 0.04, k), mix(b, 0.05, k));
        }
    report(1);
}

// ---------------------------------------------------------------- HDR Look
// Mucho detalle local (lo que se separa de la media de alrededor, aumentado), sombras levantadas
// y algo más de color.
function hdr({ source, destination, width: w, height: h, values: v, progress }) {
    const report = reporter(progress), n = w * h, s = scaleOf(w, h);
    const strength = (v.strength / 100) * 2.5, lift = v.shadows / 100, sat = 1 + (v.saturation / 100) * 0.7;
    const L = new Float32Array(n);
    for (let i = 0, p = 0; i < n; ++i, p += 4)
        L[i] = luma(source[p], source[p + 1], source[p + 2]) / 255;
    const M = blur(L.slice(), w, h, v.radius * s + 1);
    report(0.6);
    for (let i = 0, p = 0; i < n; ++i, p += 4) {
        const l = L[i];
        let t = l + (l - M[i]) * strength;
        t += lift * 0.35 * (1 - M[i]) * (1 - M[i]) * (1 - t);
        t = clamp(t, 0, 1);
        const f = (t + 0.02) / (l + 0.02);
        const r = (source[p] / 255) * f, g = (source[p + 1] / 255) * f, b = (source[p + 2] / 255) * f;
        const m = luma(r, g, b);
        write(destination, p, m + (r - m) * sat, m + (g - m) * sat, m + (b - m) * sat);
    }
    report(1);
}

paintDotJs.registerPlugin({
    effects: [
        {
            id: "moonlit",
            name: "Moonlight",
            category: "Photo",
            controls: [
                range("strength", "Intensity", 0, 100, 100),
                range("blue", "Moonlight tint", 0, 100, 70),
                range("darkness", "Darkness", 0, 100, 45),
                range("glow", "Cold glow", 0, 100, 35),
            ],
            render: moonlit,
        },
        {
            id: "afternoon",
            name: "Sunny Afternoon",
            category: "Photo",
            controls: [
                range("intensity", "Intensity", 0, 100, 100),
                range("warmth", "Warmth", 0, 100, 60),
                range("haze", "Golden haze", 0, 100, 30),
                range("glow", "Glow", 0, 100, 40),
                range("vignette", "Vignette", 0, 100, 25),
            ],
            render: afternoon,
        },
        {
            id: "nightgrain",
            name: "Grainy Night",
            category: "Photo",
            controls: [
                range("grain", "Intensity", 0, 100, 60),
                range("brightness", "Brightness", 0, 100, 60),
                range("size", "Grain size", 1, 6, 2),
                range("color", "Color", 0, 100, 35),
                select("tint", "Tint", "green", [["green", "Green"], ["blue", "Blue"], ["warm", "Warm"], ["none", "None"]]),
                range("seed", "Seed", 0, 9999, 1),
            ],
            render: nightGrain,
        },
        {
            id: "crt",
            name: "TV Monitor",
            category: "Stylize",
            controls: [
                range("intensity", "Intensity", 0, 100, 100),
                range("lines", "Line spacing (px)", 2, 16, 4),
                range("scanlines", "Scanlines", 0, 100, 60),
                range("mask", "RGB mask", 0, 100, 40),
                range("glow", "Glow", 0, 100, 40),
                range("curvature", "Curvature", 0, 100, 25),
                range("vignette", "Vignette", 0, 100, 45),
            ],
            render: crt,
        },
        {
            id: "wornfilm",
            name: "Scratches",
            category: "Photo",
            controls: [
                range("intensity", "Intensity", 0, 100, 50),
                range("softness", "Softness", 0, 100, 0),
                range("angle", "Angle (°)", -45, 45, 0),
                range("scale", "Scale (%)", 25, 400, 100),
                color("color", "Color", "#ebe4d3"),
                range("sepia", "Toning", 0, 100, 70),
                range("dust", "Dust", 0, 100, 40),
                range("grain", "Grain", 0, 100, 35),
                range("vignette", "Vignette", 0, 100, 55),
                range("seed", "Seed", 0, 9999, 1),
            ],
            render: scratches,
        },
        {
            id: "comic",
            name: "Comic",
            category: "Artistic",
            controls: [
                range("levels", "Colors", 2, 8, 4),
                range("inkStrength", "Intensity", 0, 100, 90),
                range("edges", "Edges", 0, 100, 60),
                range("saturation", "Saturation (%)", 0, 200, 135),
                range("thickness", "Ink thickness", 1, 5, 2),
                checkbox("dots", "Halftone dots in shadows", true),
                range("dotSize", "Dot size", 3, 20, 6),
            ],
            render: comic,
        },
        {
            id: "hdrdetail",
            name: "HDR Look",
            category: "Photo",
            controls: [
                range("strength", "Intensity", 0, 100, 55),
                range("radius", "Radius", 1, 100, 25),
                range("shadows", "Lift shadows", 0, 100, 35),
                range("saturation", "Saturation", 0, 100, 25),
            ],
            render: hdr,
        },
    ],
});
