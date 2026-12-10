// Los formatos de los complementos de archivo de GIMP que Kaint no tenía (src/core/GimpFormats.cpp
// de Kaint): Sun Raster, X Window Dump, Alias PIX, pincel y patrón de GIMP, KISS CEL, MacPaint,
// cursor de X11, DCX (PCX de varias páginas), cursor animado de Windows (todos sus fotogramas),
// código C, cabecera C, tabla HTML, PostScript (la imagen que lleva dentro: lo que escriben Kaint y
// GIMP; el escritorio, con Ghostscript, lee cualquiera) y, solo para guardar, DICOM. Las imágenes son
// { width, height, data } en RGBA, sin el DOM (también sirven en el Web Worker de la vista previa).
import { decodeIcoAll, decodePcx, encodeIcoImages, encodePcx, icoToCur } from "./Codecs.js";

class Out {
    constructor(size = 1 << 16) {
        this.buf = new Uint8Array(size);
        this.length = 0;
    }
    reserve(n) {
        if (this.length + n <= this.buf.length)
            return;
        let size = this.buf.length * 2;
        while (size < this.length + n)
            size *= 2;
        const next = new Uint8Array(size);
        next.set(this.buf.subarray(0, this.length));
        this.buf = next;
    }
    u8(v) { this.reserve(1); this.buf[this.length++] = v & 255; }
    be16(v) { this.u8(v >> 8); this.u8(v); }
    be32(v) { this.be16(v >>> 16); this.be16(v & 0xffff); }
    le16(v) { this.u8(v); this.u8(v >> 8); }
    le32(v) { this.le16(v & 0xffff); this.le16(v >>> 16); }
    bytes(b) { this.reserve(b.length); this.buf.set(b, this.length); this.length += b.length; }
    text(s) { this.bytes(new TextEncoder().encode(s)); }
    result() { return this.buf.slice(0, this.length); }
}

const be16 = (b, i) => ((b[i] << 8) | b[i + 1]) >>> 0;
const be32 = (b, i) => ((b[i] << 24) | (b[i + 1] << 16) | (b[i + 2] << 8) | b[i + 3]) >>> 0;
const le16 = (b, i) => (b[i] | (b[i + 1] << 8)) >>> 0;
const le32 = (b, i) => (b[i] | (b[i + 1] << 8) | (b[i + 2] << 16) | (b[i + 3] << 24)) >>> 0;
const ascii = (b, i, n) => String.fromCharCode(...b.subarray(i, i + n));
// (Como los demás códecs: el error lleva el nombre del formato; quien abre el archivo lo explica.)
const damaged = (what) => new Error(what);
const badSize = (w, h) => !(w > 0 && h > 0 && w <= 65535 && h <= 65535 && w * h <= 16384 * 16384);
const image = (w, h) => ({ width: w, height: h, data: new Uint8ClampedArray(w * h * 4) });

function hasAlpha(img) {
    for (let i = 3; i < img.data.length; i += 4)
        if (img.data[i] !== 255)
            return true;
    return false;
}

// Sobre blanco (los formatos sin transparencia).
function opaque(img) {
    const out = image(img.width, img.height), s = img.data, d = out.data;
    for (let i = 0; i < s.length; i += 4) {
        const a = s[i + 3];
        for (let c = 0; c < 3; c++)
            d[i + c] = Math.round((s[i + c] * a + 255 * (255 - a)) / 255);
        d[i + 3] = 255;
    }
    return out;
}

// --- Sun Raster ----------------------------------------------------------------------------------

export function encodeSunRaster(img) {
    const { width: w, height: h, data } = img, alpha = hasAlpha(img), bpp = alpha ? 4 : 3, rowBytes = (w * bpp + 1) & ~1;
    const raw = new Uint8Array(rowBytes * h);
    for (let y = 0; y < h; y++)
        for (let x = 0, p = y * rowBytes; x < w; x++) {
            const i = (y * w + x) * 4;
            // (Orden estándar: XBGR y BGR; la X, la transparencia.)
            if (alpha) raw[p++] = data[i + 3];
            raw[p++] = data[i + 2]; raw[p++] = data[i + 1]; raw[p++] = data[i];
        }
    const rle = new Out(raw.length / 2 + 64);
    for (let i = 0; i < raw.length;) {
        let run = 1;
        while (i + run < raw.length && run < 256 && raw[i + run] === raw[i]) run++;
        if (run >= 3 || (raw[i] === 0x80 && run === 2)) {
            rle.u8(0x80); rle.u8(run - 1); rle.u8(raw[i]);
        } else {
            for (let k = 0; k < run; k++) {
                rle.u8(raw[i]);
                if (raw[i] === 0x80) rle.u8(0);
            }
        }
        i += run;
    }
    const body = rle.result(), out = new Out(32 + body.length);
    for (const v of [0x59a66a95, w, h, bpp * 8, body.length, 2, 0, 0]) out.be32(v);
    out.bytes(body);
    return out.result();
}

export function decodeSunRaster(b) {
    if (b.length < 32 || be32(b, 0) !== 0x59a66a95)
        throw damaged("Sun Raster");
    const w = be32(b, 4), h = be32(b, 8), depth = be32(b, 12), type = be32(b, 20), maptype = be32(b, 24), maplen = be32(b, 28);
    if (badSize(w, h) || ![1, 8, 24, 32].includes(depth) || type > 3 || 32 + maplen > b.length)
        throw damaged("Sun Raster");
    const map = [];
    if (maptype === 1 && maplen >= 3) {
        const n = Math.floor(maplen / 3);
        for (let i = 0; i < n; i++) map.push([b[32 + i], b[32 + n + i], b[32 + 2 * n + i]]);
    }
    const rowBytes = Math.floor((w * depth + 15) / 16) * 2, need = rowBytes * h;
    let px = b.subarray(32 + maplen);
    if (type === 2) {
        const plain = new Uint8Array(need);
        let o = 0;
        for (let i = 0; i < px.length && o < need;) {
            const v = px[i++];
            if (v !== 0x80) plain[o++] = v;
            else if (i < px.length && px[i] === 0) { plain[o++] = 0x80; i++; }
            else if (i + 1 < px.length) { const n = Math.min(px[i] + 1, need - o); plain.fill(px[i + 1], o, o + n); o += n; i += 2; }
            else break;
        }
        if (o < need) throw damaged("Sun Raster");
        px = plain;
    }
    if (px.length < need)
        throw damaged("Sun Raster");
    let alpha = false;
    if (depth === 32)
        for (let y = 0; y < h && !alpha; y++)
            for (let x = 0; x < w && !alpha; x++) alpha = px[y * rowBytes + x * 4] !== 0;
    const out = image(w, h), d = out.data;
    for (let y = 0; y < h; y++)
        for (let x = 0; x < w; x++) {
            const s = y * rowBytes, i = (y * w + x) * 4;
            let c;
            if (depth === 1) {
                const bit = (px[s + (x >> 3)] >> (7 - (x & 7))) & 1;
                c = map.length >= 2 ? [...map[bit], 255] : bit ? [0, 0, 0, 255] : [255, 255, 255, 255];
            } else if (depth === 8) {
                const v = px[s + x];
                c = v < map.length ? [...map[v], 255] : [v, v, v, 255];
            } else if (depth === 24) {
                const p = s + x * 3;
                c = type === 3 ? [px[p], px[p + 1], px[p + 2], 255] : [px[p + 2], px[p + 1], px[p], 255];
            } else {
                const p = s + x * 4, a = alpha ? px[p] : 255;
                c = type === 3 ? [px[p + 1], px[p + 2], px[p + 3], a] : [px[p + 3], px[p + 2], px[p + 1], a];
            }
            d.set(c, i);
        }
    return out;
}

// --- X Window Dump -------------------------------------------------------------------------------

export function encodeXwd(input) {
    const img = opaque(input), { width: w, height: h, data } = img, name = "kaint";
    const out = new Out(110 + w * h * 4);
    for (const v of [100 + name.length + 1, 7, 2, 24, w, h, 0, 1, 32, 1, 32, 32, w * 4, 4, 0xff0000, 0xff00, 0xff, 8, 256, 0, w, h, 0, 0, 0])
        out.be32(v);
    out.text(name);
    out.u8(0);
    for (let i = 0; i < data.length; i += 4) { out.u8(0); out.u8(data[i]); out.u8(data[i + 1]); out.u8(data[i + 2]); }
    return out.result();
}

export function decodeXwd(b) {
    if (b.length < 100)
        throw damaged("X Window Dump");
    const f = Array.from({ length: 25 }, (_, k) => be32(b, k * 4));
    const [headerSize, version, format, depth, w, h, , byteOrder, , bitOrder, , bpp, bpl, visual, rm, gm, bm, , , ncolors] = f;
    if (version !== 7 || headerSize < 100 || badSize(w, h) || format > 2 || ncolors > 65536 || ![1, 4, 8, 16, 24, 32].includes(bpp) || bpl < Math.ceil((w * bpp) / 8))
        throw damaged("X Window Dump");
    const colors = new Map();
    let pos = headerSize;
    for (let i = 0; i < ncolors; i++, pos += 12)
        if (pos + 12 <= b.length) colors.set(be32(b, pos), [b[pos + 4], b[pos + 6], b[pos + 8]]);
    if (pos + bpl * h > b.length)
        throw damaged("X Window Dump");
    const masked = (visual === 4 || visual === 5) && rm && gm && bm && bpp >= 15;
    const channel = (v, mask) => {
        let shift = 0;
        while (!((mask >>> shift) & 1)) shift++;
        return Math.round((((v & mask) >>> shift) * 255) / Math.max(1, mask >>> shift));
    };
    const out = image(w, h), d = out.data;
    for (let y = 0; y < h; y++) {
        const s = pos + bpl * y;
        for (let x = 0; x < w; x++) {
            let v = 0;
            if (bpp === 1) v = (b[s + (x >> 3)] >> (bitOrder ? 7 - (x & 7) : x & 7)) & 1;
            else if (bpp === 4) { const c = b[s + (x >> 1)]; v = (x & 1) === (bitOrder ? 0 : 1) ? c >> 4 : c & 15; }
            else {
                const n = bpp / 8, p = s + x * n;
                for (let k = 0; k < n; k++) v = (v | (b[p + k] << (byteOrder ? 8 * (n - 1 - k) : 8 * k))) >>> 0;
            }
            let c;
            if (masked) c = [channel(v, rm), channel(v, gm), channel(v, bm)];
            else if (colors.has(v)) c = colors.get(v);
            else if (depth === 1) c = v ? [0, 0, 0] : [255, 255, 255];
            else { const g = Math.round((v * 255) / Math.max(1, 2 ** Math.min(depth, 31) - 1)); c = [g, g, g]; }
            d.set([...c, 255], (y * w + x) * 4);
        }
    }
    return out;
}

// --- Alias PIX -----------------------------------------------------------------------------------

export function encodeAliasPix(input) {
    const img = opaque(input), { width: w, height: h, data } = img, out = new Out(10 + w * h);
    for (const v of [w, h, 0, 0, 24]) out.be16(v);
    for (let y = 0; y < h; y++)
        for (let x = 0; x < w;) {
            const i = (y * w + x) * 4;
            let run = 1;
            while (x + run < w && run < 255 && data[i + run * 4] === data[i] && data[i + run * 4 + 1] === data[i + 1] && data[i + run * 4 + 2] === data[i + 2]) run++;
            out.u8(run); out.u8(data[i + 2]); out.u8(data[i + 1]); out.u8(data[i]);
            x += run;
        }
    return out.result();
}

export function decodeAliasPix(b) {
    const w = be16(b, 0), h = be16(b, 2), depth = be16(b, 8);
    if (b.length < 10 || badSize(w, h) || (depth !== 24 && depth !== 8))
        throw damaged("Alias PIX");
    const out = image(w, h), d = out.data, total = w * h, step = depth === 24 ? 4 : 2;
    for (let i = 0; i < total * 4; i += 4) d[i + 3] = 255;
    for (let p = 10, i = 0; i < total && p + step <= b.length; p += step) {
        const count = b[p];
        if (!count) break;
        const c = depth === 24 ? [b[p + 3], b[p + 2], b[p + 1], 255] : [b[p + 1], b[p + 1], b[p + 1], 255];
        for (let k = 0; k < count && i < total; k++, i++) d.set(c, i * 4);
    }
    return out;
}

// --- Pincel y patrón de GIMP ---------------------------------------------------------------------

export function encodeGimpBrush(img, name = "Kaint") {
    const { width: w, height: h, data } = img;
    // En grises si todo es gris y opaco: la máscara (lo negro pinta del todo).
    let gray = true;
    for (let i = 0; i < data.length && gray; i += 4) gray = data[i + 3] === 255 && data[i] === data[i + 1] && data[i + 1] === data[i + 2];
    const title = new TextEncoder().encode(`${name || "Kaint"}\0`), out = new Out(28 + title.length + w * h * 4);
    for (const v of [28 + title.length, 2, w, h, gray ? 1 : 4, 0x47494d50, 10]) out.be32(v);
    out.bytes(title);
    for (let i = 0; i < data.length; i += 4)
        if (gray) out.u8(255 - data[i]);
        else { out.u8(data[i]); out.u8(data[i + 1]); out.u8(data[i + 2]); out.u8(data[i + 3]); }
    return out.result();
}

export function decodeGimpBrush(b) {
    const headerSize = be32(b, 0), version = be32(b, 4), w = be32(b, 8), h = be32(b, 12), bytes = be32(b, 16);
    if (b.length < 20 || badSize(w, h) || (version !== 1 && version !== 2) || (bytes !== 1 && bytes !== 4) || headerSize < 20
        || (version === 2 && be32(b, 20) !== 0x47494d50) || headerSize + w * h * bytes > b.length)
        throw damaged("GBR");
    const out = image(w, h), d = out.data;
    for (let i = 0, s = headerSize; i < w * h; i++, s += bytes)
        d.set(bytes === 1 ? [255 - b[s], 255 - b[s], 255 - b[s], 255] : [b[s], b[s + 1], b[s + 2], b[s + 3]], i * 4);
    return out;
}

export function encodeGimpPattern(img, name = "Kaint") {
    const { width: w, height: h, data } = img, bytes = hasAlpha(img) ? 4 : 3;
    const title = new TextEncoder().encode(`${name || "Kaint"}\0`), out = new Out(24 + title.length + w * h * bytes);
    for (const v of [24 + title.length, 1, w, h, bytes, 0x47504154]) out.be32(v);
    out.bytes(title);
    for (let i = 0; i < data.length; i += 4) {
        out.u8(data[i]); out.u8(data[i + 1]); out.u8(data[i + 2]);
        if (bytes === 4) out.u8(data[i + 3]);
    }
    return out.result();
}

export function decodeGimpPattern(b) {
    const headerSize = be32(b, 0), version = be32(b, 4), w = be32(b, 8), h = be32(b, 12), bytes = be32(b, 16);
    if (b.length < 24 || version !== 1 || be32(b, 20) !== 0x47504154 || badSize(w, h) || bytes < 1 || bytes > 4 || headerSize < 24
        || headerSize + w * h * bytes > b.length)
        throw damaged("PAT");
    const out = image(w, h), d = out.data;
    for (let i = 0, s = headerSize; i < w * h; i++, s += bytes)
        d.set(bytes <= 2 ? [b[s], b[s], b[s], bytes === 2 ? b[s + 1] : 255] : [b[s], b[s + 1], b[s + 2], bytes === 4 ? b[s + 3] : 255], i * 4);
    return out;
}

// --- KISS CEL ------------------------------------------------------------------------------------

export function encodeKissCel(img) {
    const { width: w, height: h, data } = img, out = new Out(32 + w * h * 4);
    out.text("KiSS"); out.u8(0x20); out.u8(32); out.le16(0); out.le16(w); out.le16(h); out.le16(0); out.le16(0);
    for (let i = 0; i < 16; i++) out.u8(0);
    for (let i = 0; i < data.length; i += 4) { out.u8(data[i + 2]); out.u8(data[i + 1]); out.u8(data[i]); out.u8(data[i + 3]); }
    return out.result();
}

export function decodeKissCel(b) {
    let w, h, bpp = 4, pos = 4;
    if (ascii(b, 0, 4) === "KiSS") {
        if (b[4] !== 0x20 && b[4] !== 0x21) throw damaged("KISS CEL");
        bpp = b[5]; w = le16(b, 8); h = le16(b, 10); pos = 32;
    } else {
        w = le16(b, 0); h = le16(b, 2);
    }
    const rowBytes = bpp === 32 ? w * 4 : bpp === 8 ? w : (w + 1) >> 1;
    if (badSize(w, h) || ![4, 8, 32].includes(bpp) || pos + rowBytes * h > b.length)
        throw damaged("KISS CEL");
    const out = image(w, h), d = out.data;
    for (let y = 0; y < h; y++)
        for (let x = 0; x < w; x++) {
            const s = pos + rowBytes * y, i = (y * w + x) * 4;
            if (bpp === 32) { d.set([b[s + x * 4 + 2], b[s + x * 4 + 1], b[s + x * 4], b[s + x * 4 + 3]], i); continue; }
            // Sin su paleta (.kcf), en grises; el 0 es transparente.
            const v = bpp === 8 ? b[s + x] : (x & 1 ? b[s + (x >> 1)] & 15 : b[s + (x >> 1)] >> 4) * 17;
            if (v) d.set([v, v, v, 255], i);
        }
    return out;
}

// --- MacPaint ------------------------------------------------------------------------------------

const MacW = 576, MacH = 720, MacRow = MacW / 8;

function packBits(out, p) {
    for (let i = 0; i < p.length;) {
        let run = 1;
        while (i + run < p.length && run < 128 && p[i + run] === p[i]) run++;
        if (run >= 2) { out.u8(257 - run); out.u8(p[i]); i += run; continue; }
        let lit = 1;
        while (i + lit < p.length && lit < 128 && !(i + lit + 1 < p.length && p[i + lit] === p[i + lit + 1])) lit++;
        out.u8(lit - 1);
        out.bytes(p.subarray(i, i + lit));
        i += lit;
    }
}

export function encodeMacPaint(input) {
    // En blanco y negro, tramado (Floyd-Steinberg) y recortado a 576 × 720.
    const img = opaque(input), lum = new Float32Array(MacW * MacH).fill(255);
    for (let y = 0; y < Math.min(MacH, img.height); y++)
        for (let x = 0; x < Math.min(MacW, img.width); x++) {
            const i = (y * img.width + x) * 4;
            lum[y * MacW + x] = (img.data[i] * 11 + img.data[i + 1] * 16 + img.data[i + 2] * 5) / 32;
        }
    const out = new Out(512 + 60000);
    for (let i = 0; i < 512; i++) out.u8(0);
    const bits = new Uint8Array(MacRow);
    for (let y = 0; y < MacH; y++) {
        bits.fill(0);
        for (let x = 0; x < MacW; x++) {
            const old = lum[y * MacW + x], now = old < 128 ? 0 : 255, err = old - now;
            if (!now) bits[x >> 3] |= 0x80 >> (x & 7);
            const spread = (dx, dy, k) => {
                if (x + dx >= 0 && x + dx < MacW && y + dy < MacH) lum[(y + dy) * MacW + x + dx] += err * k;
            };
            spread(1, 0, 7 / 16); spread(-1, 1, 3 / 16); spread(0, 1, 5 / 16); spread(1, 1, 1 / 16);
        }
        packBits(out, bits);
    }
    return out.result();
}

export function decodeMacPaint(b) {
    // Con la cabecera de MacBinary (128 bytes) delante o sin ella, como lo decide GIMP.
    let macBinary = b.length > 128 && b[1] > 0 && b[1] < 64;
    for (let i = 101; i <= 125 && macBinary; i++) macBinary = b[i] === 0;
    let pos = macBinary ? 640 : 512;
    if (b.length <= pos)
        throw damaged("MacPaint");
    const bits = new Uint8Array(MacRow * MacH);
    let o = 0;
    while (pos < b.length && o < bits.length) {
        const n = (b[pos++] << 24) >> 24;
        if (n >= 0) { const c = Math.min(n + 1, b.length - pos, bits.length - o); bits.set(b.subarray(pos, pos + c), o); o += c; pos += c; }
        else if (n !== -128 && pos < b.length) { const c = Math.min(1 - n, bits.length - o); bits.fill(b[pos++], o, o + c); o += c; }
    }
    const out = image(MacW, MacH), d = out.data;
    for (let i = 0; i < MacW * MacH; i++) {
        const v = bits[i >> 3] & (0x80 >> (i & 7)) ? 0 : 255;
        d[i * 4] = d[i * 4 + 1] = d[i * 4 + 2] = v;
        d[i * 4 + 3] = 255;
    }
    return out;
}

// --- Cursor de X11 -------------------------------------------------------------------------------

const XcurImage = 0xfffd0002;

export function encodeXCursor(frames) {
    if (frames.some((f) => f.width > 0x7fff || f.height > 0x7fff))
        throw new Error("32767 × 32767");
    const out = new Out();
    out.text("Xcur"); out.le32(16); out.le32(0x10000); out.le32(frames.length);
    let pos = 16 + 12 * frames.length;
    for (const f of frames) {
        out.le32(XcurImage); out.le32(Math.max(f.width, f.height)); out.le32(pos);
        pos += 36 + 4 * f.width * f.height;
    }
    for (const f of frames) {
        for (const v of [36, XcurImage, Math.max(f.width, f.height), 1, f.width, f.height, 0, 0, Math.max(0, Math.round(f.delay ?? 100))]) out.le32(v);
        // ARGB premultiplicado, en little endian (B, G, R, A).
        const s = f.data;
        for (let i = 0; i < s.length; i += 4) {
            const a = s[i + 3];
            out.u8(Math.round((s[i + 2] * a) / 255)); out.u8(Math.round((s[i + 1] * a) / 255)); out.u8(Math.round((s[i] * a) / 255)); out.u8(a);
        }
    }
    return out.result();
}

// [{ width, height, data, delay }]
export function decodeXCursor(b) {
    if (ascii(b, 0, 4) !== "Xcur")
        throw damaged("Xcursor");
    const header = le32(b, 4), ntoc = le32(b, 12), frames = [];
    if (ntoc > 4096 || header + ntoc * 12 > b.length)
        throw damaged("Xcursor");
    for (let t = 0; t < ntoc; t++) {
        const e = header + 12 * t;
        if (le32(b, e) !== XcurImage)
            continue;
        const p = le32(b, e + 8);
        if (p + 36 > b.length)
            continue;
        const w = le32(b, p + 16), h = le32(b, p + 20), delay = le32(b, p + 32);
        if (badSize(w, h) || w > 0x7fff || h > 0x7fff || p + 36 + w * h * 4 > b.length)
            continue;
        const img = image(w, h), d = img.data;
        for (let i = 0, s = p + 36; i < w * h; i++, s += 4) {
            const a = b[s + 3], un = (c) => (a ? Math.min(255, Math.round((Math.min(c, a) * 255) / a)) : 0);
            d.set([un(b[s + 2]), un(b[s + 1]), un(b[s]), a], i * 4);
        }
        frames.push({ ...img, delay: Math.min(delay, 65535) });
    }
    if (!frames.length)
        throw damaged("Xcursor");
    return frames;
}

// --- DCX -----------------------------------------------------------------------------------------

export function encodeDcx(pages) {
    const encoded = pages.slice(0, 1023).map((p) => encodePcx(p));
    const out = new Out(4100 + encoded.reduce((n, e) => n + e.length, 0));
    out.le32(0x3ade68b1);
    let pos = 4 + 4 * 1024;
    for (const e of encoded) { out.le32(pos); pos += e.length; }
    for (let i = encoded.length; i < 1024; i++) out.le32(0);
    for (const e of encoded) out.bytes(e);
    return out.result();
}

export function decodeDcx(b) {
    if (b.length < 8 || le32(b, 0) !== 0x3ade68b1)
        throw damaged("DCX");
    const offsets = [];
    for (let i = 0; i < 1024 && 4 + i * 4 + 4 <= b.length; i++) {
        const o = le32(b, 4 + i * 4);
        if (!o) break;
        offsets.push(o);
    }
    const pages = [];
    offsets.forEach((o, i) => {
        const end = offsets[i + 1] > o ? offsets[i + 1] : b.length;
        try {
            pages.push(decodePcx(b.subarray(o, end)));
        } catch {
            // (Una página dañada no impide abrir las demás.)
        }
    });
    if (!pages.length)
        throw damaged("DCX");
    return pages;
}

// --- Cursor animado de Windows -------------------------------------------------------------------

// Reducida (promediando) para que quepa en 256 × 256, como un icono.
function fit256(img) {
    const k = Math.max(img.width, img.height) / 256;
    if (k <= 1)
        return img;
    const w = Math.max(1, Math.round(img.width / k)), h = Math.max(1, Math.round(img.height / k)), out = image(w, h);
    for (let y = 0; y < h; y++)
        for (let x = 0; x < w; x++) {
            const x0 = Math.floor((x * img.width) / w), x1 = Math.max(x0 + 1, Math.floor(((x + 1) * img.width) / w));
            const y0 = Math.floor((y * img.height) / h), y1 = Math.max(y0 + 1, Math.floor(((y + 1) * img.height) / h));
            const sum = [0, 0, 0, 0];
            let n = 0;
            for (let sy = y0; sy < y1; sy++)
                for (let sx = x0; sx < x1; sx++, n++) {
                    const i = (sy * img.width + sx) * 4, a = img.data[i + 3];
                    sum[0] += img.data[i] * a; sum[1] += img.data[i + 1] * a; sum[2] += img.data[i + 2] * a; sum[3] += a;
                }
            const o = (y * w + x) * 4;
            if (sum[3]) out.data.set([sum[0] / sum[3], sum[1] / sum[3], sum[2] / sum[3], sum[3] / n], o);
        }
    return { ...out, delay: img.delay };
}

// Los fotogramas ({ width, height, data, delay }); los de más de 256 × 256, reducidos.
export async function encodeAni(frames) {
    frames = frames.map(fit256);
    const list = new Out();
    list.text("fram");
    for (const f of frames) {
        const cur = icoToCur(await encodeIcoImages([f]));
        list.text("icon"); list.le32(cur.length); list.bytes(cur);
        if (cur.length & 1) list.u8(0);
    }
    const jiffies = (f) => Math.max(1, Math.round(((f?.delay ?? 100) * 60) / 1000));
    const body = new Out();
    body.text("ACON");
    body.text("anih"); body.le32(36);
    for (const v of [36, frames.length, frames.length, 0, 0, 0, 0, jiffies(frames[0]), 1]) body.le32(v);
    body.text("rate"); body.le32(frames.length * 4);
    for (const f of frames) body.le32(jiffies(f));
    const l = list.result();
    body.text("LIST"); body.le32(l.length); body.bytes(l);
    const all = body.result(), out = new Out(8 + all.length);
    out.text("RIFF"); out.le32(all.length); out.bytes(all);
    return out.result();
}

// [{ width, height, data, delay }]
export async function decodeAni(b) {
    if (ascii(b, 0, 4) !== "RIFF" || ascii(b, 8, 4) !== "ACON")
        throw damaged("ANI");
    const icons = [], rate = [], seq = [];
    let dispRate = 6;
    const walk = (pos, end) => {
        while (pos + 8 <= end) {
            const id = ascii(b, pos, 4), size = le32(b, pos + 4), body = pos + 8;
            if (size > end - body) break;
            if (id === "anih" && size >= 36) dispRate = Math.max(1, le32(b, body + 28));
            else if (id === "rate" || id === "seq ") for (let i = 0; i < size / 4 && i < 65536; i++) (id === "rate" ? rate : seq).push(le32(b, body + i * 4));
            else if (id === "LIST" && size >= 4) walk(body + 4, body + size);
            else if (id === "icon") icons.push(b.subarray(body, body + size));
            pos = body + size + (size & 1);
        }
    };
    walk(12, b.length);
    const images = [];
    for (const icon of icons) {
        let all = [];
        try {
            all = await decodeIcoAll(icon);
        } catch {
            // (Un cursor como icono: el tipo 2 por el 1.)
            const copy = icon.slice();
            copy[2] = 1;
            all = await decodeIcoAll(copy).catch(() => []);
        }
        images.push(all.length ? all.reduce((a, c) => (c.width * c.height > a.width * a.height ? c : a)) : null);
    }
    const frames = [], steps = seq.length || images.length;
    for (let i = 0; i < steps; i++) {
        const img = images[seq.length ? seq[i] : i];
        if (img) frames.push({ width: img.width, height: img.height, data: img.data, delay: Math.round(((rate[i] ?? dispRate) * 1000) / 60) });
    }
    if (!frames.length)
        throw damaged("ANI");
    return frames;
}

// --- Leer el código C, la cabecera C, la tabla HTML y el PostScript --------------------------------

function latin1(b) {
    let s = "";
    for (let i = 0; i < b.length; i += 0x8000)
        s += String.fromCharCode.apply(null, b.subarray(i, i + 0x8000));
    return s;
}

const isSpace = (c) => c === 32 || (c >= 9 && c <= 13);

// Sin los comentarios de C (las cadenas, intactas).
function stripCComments(s) {
    const parts = [], n = s.length;
    let i = 0, last = 0;
    while (i < n) {
        const c = s.charCodeAt(i);
        if (c === 34) {
            for (i++; i < n && s[i] !== "\"" && s[i] !== "\n";)
                i += s[i] === "\\" ? 2 : 1;
            i = Math.min(i + 1, n);
        } else if (c === 47 && s[i + 1] === "*") {
            parts.push(s.slice(last, i), " ");
            const end = s.indexOf("*/", i + 2);
            i = last = end < 0 ? n : end + 2;
        } else if (c === 47 && s[i + 1] === "/") {
            parts.push(s.slice(last, i));
            const end = s.indexOf("\n", i);
            i = last = end < 0 ? n : end;
        } else {
            i++;
        }
    }
    parts.push(s.slice(last));
    return parts.join("");
}

const CEscapes = { n: 10, r: 13, t: 9, b: 8, f: 12, a: 7, v: 11 };

// Las cadenas de C, sin escapes; las seguidas ("ab" "cd", aunque las separe una línea), juntas.
function cStrings(s) {
    const groups = [], n = s.length;
    let joining = false, cur = null;
    for (let i = 0; i < n;) {
        const c = s.charCodeAt(i);
        if (c !== 34) {
            if (c !== 92 && !isSpace(c) && joining) {
                groups.push(cur.result());
                joining = false;
            }
            i++;
            continue;
        }
        if (!joining)
            cur = new Out(1024);
        for (i++; i < n && s.charCodeAt(i) !== 34;) {
            const ch = s.charCodeAt(i++);
            if (ch !== 92 || i >= n) {
                cur.u8(ch);
                continue;
            }
            const e = s[i++];
            if (e >= "0" && e <= "7") {
                let v = e.charCodeAt(0) - 48;
                for (let k = 0; k < 2 && i < n && s[i] >= "0" && s[i] <= "7"; k++)
                    v = v * 8 + s.charCodeAt(i++) - 48;
                cur.u8(v);
            } else if (e === "x") {
                let v = 0;
                for (let k = 0; k < 2 && i < n && /[0-9a-fA-F]/.test(s[i]); k++)
                    v = v * 16 + parseInt(s[i++], 16);
                cur.u8(v);
            } else if (e !== "\n" && e !== "\r") { // (Con «\» al final, la línea sigue.)
                cur.u8(CEscapes[e] ?? e.charCodeAt(0));
            }
        }
        i++;
        joining = true;
    }
    if (joining)
        groups.push(cur.result());
    return groups;
}

// El struct (o las macros _WIDTH, _HEIGHT y _BYTES_PER_PIXEL) y la última cadena: los píxeles (RGB,
// RGBA o RGB565; con o sin el RLE de GIMP).
export function decodeCSource(b) {
    const code = stripCComments(latin1(b));
    let w = 0, h = 0, bpp = 0;
    const m = /\}\s*\w+\s*=\s*\{\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,/.exec(code);
    if (m) {
        [w, h, bpp] = [+m[1], +m[2], +m[3]];
    } else {
        for (const d of code.matchAll(/#\s*define\s+\w*_(WIDTH|HEIGHT|BYTES_PER_PIXEL)\s*\(?\s*(\d+)/g)) {
            if (d[1] === "WIDTH") w = +d[2];
            else if (d[1] === "HEIGHT") h = +d[2];
            else bpp = +d[2];
        }
    }
    if (badSize(w, h) || bpp < 2 || bpp > 4)
        throw damaged("C");
    const strings = cStrings(code);
    if (!strings.length)
        throw damaged("C");
    let px = strings[strings.length - 1];
    const size = w * h * bpp;
    // RLE: un byte n; con 128, el píxel siguiente n - 128 veces; si no, n píxeles tal cual.
    if (code.includes("rle_pixel_data")) {
        const raw = new Uint8Array(size);
        let o = 0;
        for (let i = 0; i < px.length && o < size;) {
            const n = px[i++];
            if (n & 128) {
                if (i + bpp > px.length)
                    break;
                for (let k = 0; k < (n & 127) && o + bpp <= size; k++, o += bpp)
                    raw.set(px.subarray(i, i + bpp), o);
                i += bpp;
            } else {
                const chunk = px.subarray(i, Math.min(i + n * bpp, i + size - o));
                raw.set(chunk, o);
                o += chunk.length;
                i += n * bpp;
            }
        }
        if (o < size)
            throw damaged("C");
        px = raw;
    }
    if (px.length < size)
        throw damaged("C");
    const img = image(w, h), d = img.data;
    for (let p = 0, q = 0; q < d.length; p += bpp, q += 4) {
        if (bpp === 2) {
            const v = px[p] | (px[p + 1] << 8);
            d[q] = ((v >> 11) * 255 / 31) | 0;
            d[q + 1] = (((v >> 5) & 63) * 255 / 63) | 0;
            d[q + 2] = ((v & 31) * 255 / 31) | 0;
            d[q + 3] = 255;
        } else {
            d[q] = px[p]; d[q + 1] = px[p + 1]; d[q + 2] = px[p + 2]; d[q + 3] = bpp === 4 ? px[p + 3] : 255;
        }
    }
    return img;
}

// width y height; en RGB, la cadena de header_data (cuatro letras por píxel, de 6 bits desde el «!»);
// indexada, la paleta de header_data_cmap ({r, g, b}...) y un índice por píxel.
export function decodeCHeader(b) {
    const code = stripCComments(latin1(b));
    const w = +(/\bwidth\s*=\s*(\d+)/.exec(code)?.[1] ?? 0), h = +(/\bheight\s*=\s*(\d+)/.exec(code)?.[1] ?? 0);
    if (badSize(w, h))
        throw damaged("C");
    const img = image(w, h), d = img.data;
    const cmapAt = code.indexOf("header_data_cmap");
    if (cmapAt >= 0) {
        const cmapStart = code.indexOf("=", cmapAt), cmapEnd = cmapStart < 0 ? -1 : code.indexOf(";", cmapStart);
        const re = /header_data\s*\[\s*\]\s*=/g;
        re.lastIndex = Math.max(cmapEnd, 0);
        const found = cmapEnd < 0 ? null : re.exec(code);
        if (!found)
            throw damaged("C");
        const ints = (from, to, max) => {
            const out = [], r = /\d+/g;
            r.lastIndex = from;
            for (let m; out.length < max && (m = r.exec(code)) && m.index + m[0].length <= to;)
                out.push(Math.min(+m[0], 1 << 24));
            return out;
        };
        const cmap = ints(cmapStart, cmapEnd, 768);
        const dataStart = code.indexOf("=", found.index), dataEnd = code.indexOf(";", dataStart);
        const index = ints(dataStart, dataEnd < 0 ? code.length : dataEnd, w * h);
        if (index.length < w * h)
            throw damaged("C");
        for (let k = 0; k < w * h; k++) {
            const i = index[k] * 3;
            if (i + 2 < cmap.length) {
                d[k * 4] = Math.min(cmap[i], 255); d[k * 4 + 1] = Math.min(cmap[i + 1], 255); d[k * 4 + 2] = Math.min(cmap[i + 2], 255);
            }
            d[k * 4 + 3] = 255;
        }
        return img;
    }
    let chars = new Uint8Array(0);
    for (const s of cStrings(code))
        if (s.length > chars.length)
            chars = s;
    if (chars.length < w * h * 4)
        throw damaged("C");
    for (let p = 0; p < d.length; p += 4) {
        const a = (chars[p] - 33) & 63, bb = (chars[p + 1] - 33) & 63, c = (chars[p + 2] - 33) & 63, e = (chars[p + 3] - 33) & 63;
        d[p] = (a << 2) | (bb >> 4); d[p + 1] = ((bb & 15) << 4) | (c >> 2); d[p + 2] = ((c & 3) << 6) | e; d[p + 3] = 255;
    }
    return img;
}

const HtmlNames = {
    black: "000000", silver: "c0c0c0", gray: "808080", grey: "808080", white: "ffffff", maroon: "800000", red: "ff0000", purple: "800080",
    fuchsia: "ff00ff", magenta: "ff00ff", green: "008000", lime: "00ff00", olive: "808000", yellow: "ffff00", navy: "000080", blue: "0000ff",
    teal: "008080", aqua: "00ffff", cyan: "00ffff", orange: "ffa500",
};
let colorContext;

// Un color de HTML o de CSS: #rgb, #rrggbb, #rrggbbaa, rrggbb, un nombre, rgb() o rgba(). Si no,
// transparente.
function htmlColor(v) {
    v = v.trim();
    let m = /^rgba?\(\s*([\d.]+)\s*,\s*([\d.]+)\s*,\s*([\d.]+)\s*(?:,\s*([\d.]+)\s*(%?))?\s*\)$/i.exec(v);
    const clamp = (x) => Math.min(Math.max(Math.round(x), 0), 255);
    if (m) {
        let a = m[4] ? +m[4] : 1;
        if (m[5]) a /= 100;
        return [clamp(+m[1]), clamp(+m[2]), clamp(+m[3]), clamp(a * 255)];
    }
    if (HtmlNames[v.toLowerCase()])
        v = `#${HtmlNames[v.toLowerCase()]}`;
    else if (/^[0-9a-f]{6}$/i.test(v))
        v = `#${v}`;
    m = /^#([0-9a-f]{3}|[0-9a-f]{6}|[0-9a-f]{8})$/i.exec(v);
    if (m) {
        let hex = m[1];
        if (hex.length === 3)
            hex = hex.replace(/./g, "$&$&");
        const n = (k) => parseInt(hex.slice(k, k + 2), 16);
        return [n(0), n(2), n(4), hex.length === 8 ? n(6) : 255];
    }
    // Los demás nombres de CSS, con un lienzo (si lo hay: en el Web Worker y en Node puede no haberlo).
    try {
        colorContext ??= new OffscreenCanvas(1, 1).getContext("2d");
        colorContext.fillStyle = "#010203";
        colorContext.fillStyle = v;
        const parsed = colorContext.fillStyle;
        if (parsed !== "#010203")
            return parsed.startsWith("#") ? htmlColor(parsed) : htmlColor(parsed.replace(/\s+/g, ""));
    } catch {
        // (Sin lienzo: transparente.)
    }
    return [0, 0, 0, 0];
}

// La primera tabla: cada fila (<tr>), una fila de píxeles; cada celda (<td> o <th>), colspan × rowspan
// píxeles del color de su fondo (bgcolor o background en el estilo); sin color, transparentes.
export function decodeHtmlTable(b) {
    const text = latin1(b), tag = /<\s*(\/?)\s*(table|tr|td|th)\b([^>]*)>/gi, cells = [], busy = [];
    let depth = 0, row = -1, x = 0, width = 0, height = 0;
    for (let m; (m = tag.exec(text));) {
        const closing = m[1] !== "", name = m[2].toLowerCase();
        if (name === "table") {
            if (!closing) depth++;
            else if (--depth <= 0) break;
            continue;
        }
        if (depth !== 1 || closing)
            continue;
        if (name === "tr") {
            row++;
            x = 0;
            continue;
        }
        if (row < 0)
            row = 0;
        const attrs = m[3];
        const span = (re) => Math.min(Math.max(parseInt(re.exec(attrs)?.[1] ?? "1", 10) || 1, 1), 65535);
        const cw = span(/\bcolspan\s*=\s*["']?\s*(\d+)/i), ch = span(/\browspan\s*=\s*["']?\s*(\d+)/i);
        const style = /background(?:-color)?\s*:\s*([^;"']+)/i.exec(attrs), bg = /\bbgcolor\s*=\s*["']?\s*([^"'\s>]+)/i.exec(attrs);
        const color = style ? htmlColor(style[1]) : bg ? htmlColor(bg[1]) : [0, 0, 0, 0];
        while (x < busy.length && busy[x] > row)
            x++;
        if (x + cw > 65535 || row + ch > 65535)
            throw damaged("HTML");
        for (let k = x; k < x + cw; k++)
            busy[k] = row + ch;
        cells.push({ x, y: row, w: cw, h: ch, color });
        x += cw;
        width = Math.max(width, x);
        height = Math.max(height, row + ch);
    }
    height = Math.max(height, row + 1);
    if (!cells.length || badSize(width, height))
        throw damaged("HTML");
    const img = image(width, height), d = img.data;
    for (const c of cells) {
        if (!c.color[3])
            continue;
        for (let y = c.y; y < c.y + c.h; y++)
            for (let i = (y * width + c.x) * 4, end = i + c.w * 4; i < end; i += 4)
                d.set(c.color, i);
    }
    return img;
}

// ASCII85 desde pos hasta «~>».
function ascii85(s, pos) {
    const out = new Out(4096), n = s.length;
    let tuple = 0, count = 0, i = pos;
    while (i < n && isSpace(s.charCodeAt(i)))
        i++;
    if (s[i] === "<" && s[i + 1] === "~")
        i += 2;
    while (i < n) {
        const c = s.charCodeAt(i++);
        if (c === 126) {
            if (s[i] === ">")
                i++;
            break;
        }
        if (isSpace(c))
            continue;
        if (c === 122 && count === 0) {
            out.be32(0);
            continue;
        }
        if (c < 33 || c > 117) {
            i--;
            break;
        }
        tuple = tuple * 85 + (c - 33);
        if (++count === 5) {
            out.be32(tuple % 4294967296);
            tuple = 0;
            count = 0;
        }
    }
    if (count > 1) {
        for (let k = count; k < 5; k++)
            tuple = tuple * 85 + 84;
        const last = new Out(4);
        last.be32(tuple % 4294967296);
        out.bytes(last.result().subarray(0, count - 1));
    }
    return { bytes: out.result(), pos: i };
}

// RunLengthDecode: n < 128, n + 1 bytes tal cual; n > 128, el siguiente 257 - n veces; 128, el final.
function runLength(b) {
    const out = new Out(b.length * 2 + 16);
    for (let i = 0; i < b.length;) {
        const n = b[i++];
        if (n === 128)
            break;
        if (n < 128) {
            out.bytes(b.subarray(i, i + n + 1));
            i += n + 1;
        } else if (i < b.length) {
            out.bytes(new Uint8Array(257 - n).fill(b[i++]));
        }
    }
    return out.result();
}

// La imagen que lleva dentro: la primera image (grises de 8 o de 1 bit) o colorimage (RGB o CMYK de
// 8 bits, de una fuente o de una por canal), en hexadecimal o en ASCII85 con o sin RunLength. Es lo
// que escriben Kaint y GIMP; lo demás (el dibujo, el texto) no se ve.
export function decodePostScript(b) {
    let ps = b;
    if (b.length >= 30 && b[0] === 0xc5 && b[1] === 0xd0 && b[2] === 0xd3 && b[3] === 0xc6) {
        const offset = le32(b, 4), length = le32(b, 8);
        if (offset + length <= b.length)
            ps = b.subarray(offset, offset + length);
    }
    const s = latin1(ps);
    if (!s.slice(0, 1024).includes("%!"))
        throw damaged("PostScript");
    const opRe = /(^|[\s}])(colorimage|image)(?=\s|$)/;
    let head = "", op = "", dataAt = -1;
    for (let i = 0; i < s.length && dataAt < 0;) {
        let end = i;
        while (end < s.length && s[end] !== "\n" && s[end] !== "\r")
            end++;
        let line = s.slice(i, end);
        const start = i;
        i = end + 1;
        const comment = line.indexOf("%");
        if (comment >= 0)
            line = line.slice(0, comment);
        const m = opRe.exec(line);
        if (!m) {
            head += `${line} `;
            continue;
        }
        const opStart = m.index + m[1].length;
        head += line.slice(0, opStart);
        op = m[2];
        dataAt = start + opStart + op.length;
    }
    let g = null;
    for (const m of head.matchAll(/(\d+)\s+(\d+)\s+(\d+)\s*\[([^\]]*)\]/g))
        g = m;
    if (dataAt < 0 || !g)
        throw damaged("PostScript");
    const w = +g[1], h = +g[2], bpc = +g[3], matrix = g[4].trim().split(/\s+/).map(Number);
    const after = head.slice(g.index + g[0].length).trim();
    let components = 1, planes = false;
    if (op === "colorimage") {
        const c = /\b(true|false)\s+(\d)$/.exec(after);
        components = c ? +c[2] : 3;
        planes = !!c && c[1] === "true";
    }
    if (badSize(w, h) || ![1, 3, 4].includes(components) || !(bpc === 8 || (bpc === 1 && components === 1)))
        throw damaged("PostScript");
    const rowBytes = planes ? w : Math.ceil((w * components * bpc) / 8), lineBytes = rowBytes * (planes ? components : 1), needed = lineBytes * h;
    let pixels;
    if (after.includes("ASCII85Decode")) {
        // (GIMP escribe cada fila de cada canal en un bloque, que acaba en «~>».)
        const rle = after.includes("RunLengthDecode"), out = new Out(needed + 16);
        for (let i = dataAt; out.length < needed && i < s.length;) {
            const block = ascii85(s, i);
            if (block.pos === i || !block.bytes.length)
                break;
            i = block.pos;
            out.bytes(rle ? runLength(block.bytes) : block.bytes);
        }
        pixels = out.result();
    } else {
        const out = new Uint8Array(needed);
        let n = 0, high = -1;
        for (let i = dataAt; i < s.length && n < needed; i++) {
            const c = s.charCodeAt(i), v = c >= 48 && c <= 57 ? c - 48 : c >= 97 && c <= 102 ? c - 87 : c >= 65 && c <= 70 ? c - 55 : -1;
            if (v >= 0) {
                if (high < 0) high = v;
                else { out[n++] = (high << 4) | v; high = -1; }
            } else if (!isSpace(c)) {
                break;
            }
        }
        pixels = out.subarray(0, n);
    }
    if (pixels.length < needed)
        throw damaged("PostScript");
    const img = image(w, h), d = img.data;
    for (let y = 0; y < h; y++) {
        const src = y * lineBytes;
        for (let x = 0; x < w; x++) {
            const q = (y * w + x) * 4;
            let r, gg, bb;
            if (bpc === 1) {
                r = gg = bb = (pixels[src + (x >> 3)] >> (7 - (x & 7))) & 1 ? 255 : 0;
            } else {
                const c = (k) => (planes ? pixels[src + k * rowBytes + x] : pixels[src + x * components + k]);
                if (components === 1) r = gg = bb = c(0);
                else if (components === 3) [r, gg, bb] = [c(0), c(1), c(2)];
                else [r, gg, bb] = [255 - Math.min(255, c(0) + c(3)), 255 - Math.min(255, c(1) + c(3)), 255 - Math.min(255, c(2) + c(3))];
            }
            d[q] = r; d[q + 1] = gg; d[q + 2] = bb; d[q + 3] = 255;
        }
    }
    // La matriz lleva de la página a la imagen y el «scale» de antes, a la página: con d y la escala
    // vertical del mismo signo, las filas van de abajo arriba; con a y la horizontal de distinto
    // signo, de derecha a izquierda.
    let scale = null;
    for (const m of head.slice(0, g.index).matchAll(/([-\d.]+)\s+([-\d.]+)\s+scale\b/g))
        scale = m;
    const sx = scale ? +scale[1] : 1, sy = scale ? +scale[2] : 1;
    if (matrix.length === 6) {
        if (matrix[3] * sy > 0)
            for (let y = 0; y < h >> 1; y++) {
                const a = d.slice(y * w * 4, (y + 1) * w * 4);
                d.copyWithin(y * w * 4, (h - 1 - y) * w * 4, (h - y) * w * 4);
                d.set(a, (h - 1 - y) * w * 4);
            }
        if (matrix[0] * sx < 0) {
            const u = new Uint32Array(d.buffer);
            for (let y = 0; y < h; y++)
                u.subarray(y * w, (y + 1) * w).reverse();
        }
    }
    // Los ppp: los píxeles entre el ancho de la caja en puntos (1/72 de pulgada).
    let box = null;
    for (const m of s.slice(0, 8192).matchAll(/%%(?:HiRes)?BoundingBox:\s*([-\d.]+)\s+([-\d.]+)\s+([-\d.]+)\s+([-\d.]+)/g))
        if (!box || m[0].includes("HiRes"))
            box = m;
    const points = box ? box[3] - box[1] : 0;
    if (points > 0) {
        const dpi = Math.round((w * 72 / points) * 100) / 100;
        if (dpi >= 1 && dpi <= 100000)
            img.dpi = dpi;
    }
    return img;
}

// --- Guardar como código C, cabecera C, tabla HTML, PostScript y DICOM ---------------------------

const identifier = (name) => {
    let id = String(name || "image").replace(/[^A-Za-z0-9_]/g, "_");
    if (!id || /^[0-9]/.test(id)) id = `image_${id}`;
    return id;
};

export function encodeCSource(img, name = "image") {
    const { width: w, height: h, data } = img, bpp = hasAlpha(img) ? 4 : 3;
    const out = new Out(w * h * bpp * 2 + 512);
    out.text(`/* Kaint ${bpp === 4 ? "RGBA" : "RGB"} C-Source image dump (${name}.c) */\n\nstatic const struct {\n  unsigned int  width;\n  unsigned int  height;\n` +
             `  unsigned int  bytes_per_pixel; /* 3:RGB, 4:RGBA */\n  unsigned char pixel_data[${w} * ${h} * ${bpp} + 1];\n} ${identifier(name)} = {\n  ${w}, ${h}, ${bpp},\n  "`);
    let column = 0;
    const put = (c) => {
        if (column >= 72) { out.text("\"\n  \""); column = 0; }
        // (Con tres cifras octales: la siguiente letra no se confunde con el número.)
        if (c >= 32 && c < 127 && c !== 34 && c !== 92 && c !== 63) { out.u8(c); column++; }
        else { out.text(`\\${c.toString(8).padStart(3, "0")}`); column += 4; }
    };
    for (let i = 0; i < data.length; i += 4) {
        put(data[i]); put(data[i + 1]); put(data[i + 2]);
        if (bpp === 4) put(data[i + 3]);
    }
    out.text("\",\n};\n\n");
    return out.result();
}

export function encodeCHeader(input, name = "image") {
    const img = opaque(input), { width: w, height: h, data } = img, out = new Out(w * h * 5 + 1024);
    out.text(`/*  Kaint header image file format (RGB): ${name}.h  */\n\nstatic unsigned int width = ${w};\nstatic unsigned int height = ${h};\n\n` +
             "/*  Call this macro repeatedly.  After each use, the pixel data can be extracted  */\n\n#define HEADER_PIXEL(data,pixel) {\\\n" +
             "pixel[0] = (((data[0] - 33) << 2) | ((data[1] - 33) >> 4)); \\\npixel[1] = ((((data[1] - 33) & 0xF) << 4) | ((data[2] - 33) >> 2)); \\\n" +
             "pixel[2] = ((((data[2] - 33) & 0x3) << 6) | ((data[3] - 33))); \\\ndata += 4; \\\n}\nstatic char *header_data =\n\t\"");
    const put = (c) => {
        c += 33;
        if (c === 34 || c === 92) out.u8(92);
        out.u8(c);
    };
    for (let i = 0, n = 0; i < data.length; i += 4, n++) {
        if (n && n % 16 === 0) out.text("\"\n\t\"");
        const r = data[i], g = data[i + 1], b = data[i + 2];
        put(r >> 2); put(((r & 3) << 4) | (g >> 4)); put(((g & 15) << 2) | (b >> 6)); put(b & 63);
    }
    out.text("\";\n");
    return out.result();
}

export function encodeHtmlTable(img) {
    const { width: w, height: h, data } = img, out = new Out(w * h * 8 + 1024);
    out.text("<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n<title>Kaint</title>\n</head>\n<body>\n" +
             "<table style=\"border-collapse:collapse;table-layout:fixed\" cellpadding=\"0\" cellspacing=\"0\">\n<colgroup>" +
             "<col style=\"width:1px\">".repeat(w) + "</colgroup>\n");
    const hex = (v) => v.toString(16).padStart(2, "0");
    for (let y = 0; y < h; y++) {
        out.text("<tr style=\"height:1px\">");
        for (let x = 0; x < w;) {
            const i = (y * w + x) * 4, same = (j) => data[j] === data[i] && data[j + 1] === data[i + 1] && data[j + 2] === data[i + 2] && data[j + 3] === data[i + 3];
            let run = 1;
            while (x + run < w && same(i + run * 4)) run++;
            let cell = "<td";
            if (run > 1) cell += ` colspan="${run}"`;
            const a = data[i + 3];
            if (a === 255) cell += ` style="background:#${hex(data[i])}${hex(data[i + 1])}${hex(data[i + 2])}"`;
            else if (a > 0) cell += ` style="background:rgba(${data[i]},${data[i + 1]},${data[i + 2]},${(a / 255).toFixed(3)})"`;
            out.text(`${cell}></td>`);
            x += run;
        }
        out.text("</tr>\n");
    }
    out.text("</table>\n</body>\n</html>\n");
    return out.result();
}

export function encodePostScript(input, eps, dpi = 72) {
    const img = opaque(input), { width: w, height: h, data } = img;
    // A su resolución (los puntos de PostScript son 1/72 de pulgada).
    const pw = (w * 72) / (dpi || 72), ph = (h * 72) / (dpi || 72), out = new Out(w * h * 7 + 1024);
    out.text(`${eps ? "%!PS-Adobe-3.0 EPSF-3.0" : "%!PS-Adobe-3.0"}\n%%Creator: Kaint\n%%BoundingBox: 0 0 ${Math.ceil(pw)} ${Math.ceil(ph)}\n` +
             `%%HiResBoundingBox: 0 0 ${pw.toFixed(3)} ${ph.toFixed(3)}\n%%LanguageLevel: 2\n%%Pages: 1\n%%EndComments\n%%Page: 1 1\ngsave\n` +
             `${pw.toFixed(3)} ${ph.toFixed(3)} scale\n${w} ${h} 8 [${w} 0 0 -${h} 0 ${h}]\ncurrentfile /ASCIIHexDecode filter false 3 colorimage\n`);
    const hex = "0123456789abcdef";
    let column = 0;
    for (let i = 0; i < data.length; i += 4)
        for (let c = 0; c < 3; c++) {
            out.u8(hex.charCodeAt(data[i + c] >> 4)); out.u8(hex.charCodeAt(data[i + c] & 15));
            if (++column === 36) { out.u8(10); column = 0; }
        }
    out.text(">\ngrestore\nshowpage\n%%Trailer\n%%EOF\n");
    return out.result();
}

// Un UID nuevo bajo 2.25 (un UUID como número decimal).
function newUid() {
    const bytes = crypto.getRandomValues(new Uint8Array(16));
    bytes[6] = (bytes[6] & 0x0f) | 0x40;
    bytes[8] = (bytes[8] & 0x3f) | 0x80;
    let n = 0n;
    for (const v of bytes) n = n * 256n + BigInt(v);
    return `2.25.${n.toString()}`;
}

export function encodeDicom(input) {
    const img = opaque(input), { width: w, height: h, data } = img;
    if (w > 0xffff || h > 0xffff)
        throw new Error("65535 × 65535");
    const element = (out, group, tag, vr, value) => {
        let v = typeof value === "string" ? new TextEncoder().encode(value) : value;
        if (v.length & 1) {
            const padded = new Uint8Array(v.length + 1);
            padded.set(v);
            padded[v.length] = vr === "UI" || vr === "OB" ? 0 : 32;
            v = padded;
        }
        out.le16(group); out.le16(tag); out.text(vr);
        if (vr === "OB") { out.le16(0); out.le32(v.length); } else out.le16(v.length);
        out.bytes(v);
    };
    const us = (v) => new Uint8Array([v & 255, v >> 8]);
    const sopClass = "1.2.840.10008.5.1.4.1.1.7", instance = newUid();
    const meta = new Out();
    element(meta, 2, 1, "OB", new Uint8Array([0, 1]));
    element(meta, 2, 2, "UI", sopClass);
    element(meta, 2, 3, "UI", instance);
    element(meta, 2, 0x10, "UI", "1.2.840.10008.1.2.1");
    element(meta, 2, 0x12, "UI", "2.25.329800735698586629295641978511506172918");
    element(meta, 2, 0x13, "SH", "KAINT");
    const m = meta.result(), out = new Out(w * h * 3 + 2048);
    for (let i = 0; i < 128; i++) out.u8(0);
    out.text("DICM");
    element(out, 2, 0, "UL", new Uint8Array([m.length & 255, (m.length >> 8) & 255, (m.length >> 16) & 255, m.length >>> 24]));
    out.bytes(m);
    element(out, 8, 0x16, "UI", sopClass);
    element(out, 8, 0x18, "UI", instance);
    element(out, 8, 0x60, "CS", "OT");
    element(out, 8, 0x64, "CS", "WSD");
    element(out, 0x10, 0x10, "PN", "");
    element(out, 0x10, 0x20, "LO", "");
    element(out, 0x20, 0x0d, "UI", newUid());
    element(out, 0x20, 0x0e, "UI", newUid());
    element(out, 0x20, 0x13, "IS", "1");
    element(out, 0x28, 0x02, "US", us(3));
    element(out, 0x28, 0x04, "CS", "RGB");
    element(out, 0x28, 0x06, "US", us(0));
    element(out, 0x28, 0x10, "US", us(h));
    element(out, 0x28, 0x11, "US", us(w));
    element(out, 0x28, 0x100, "US", us(8));
    element(out, 0x28, 0x101, "US", us(8));
    element(out, 0x28, 0x102, "US", us(7));
    element(out, 0x28, 0x103, "US", us(0));
    const pixels = new Uint8Array(w * h * 3);
    for (let i = 0, o = 0; i < data.length; i += 4) { pixels[o++] = data[i]; pixels[o++] = data[i + 1]; pixels[o++] = data[i + 2]; }
    element(out, 0x7fe0, 0x10, "OB", pixels);
    return out.result();
}
