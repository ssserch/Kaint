// Más formatos que Kaint lee y escribe por su cuenta (como src/core/MoreFormats.cpp): de cine (DPX y
// Cineon), de astronomía (FITS), de alto rango (PFM y Radiance HDR), de Amiga (IFF ILBM y PBM), de
// medicina (DICOM, solo lectura) y PDF (solo escritura). Las imágenes son { width, height, data }
// con data en RGBA de 8 bits.
import { zlibCompress } from "./Codecs.js";

const fail = (what) => new Error(what);

function reader(b, big = true) {
    const dv = new DataView(b.buffer, b.byteOffset, b.byteLength);
    const r = {
        big,
        ok: (at, n) => at >= 0 && n >= 0 && at + n <= b.length,
        u8: (at) => (at < b.length ? b[at] : 0),
        u16: (at) => (r.ok(at, 2) ? dv.getUint16(at, !r.big) : 0),
        i16: (at) => (r.ok(at, 2) ? dv.getInt16(at, !r.big) : 0),
        u32: (at) => (r.ok(at, 4) ? dv.getUint32(at, !r.big) : 0),
        i32: (at) => (r.ok(at, 4) ? dv.getInt32(at, !r.big) : 0),
        f32: (at) => (r.ok(at, 4) ? dv.getFloat32(at, !r.big) : 0),
        f64: (at) => (r.ok(at, 8) ? dv.getFloat64(at, !r.big) : 0),
    };
    return r;
}

const ascii = (b, at, n) => String.fromCharCode(...b.subarray(at, Math.min(b.length, at + n)));
const sane = (w, h) => w > 0 && h > 0 && w <= 65535 && h <= 65535 && w * h <= 400e6;
const blank = (w, h) => ({ width: w, height: h, data: new Uint8ClampedArray(w * h * 4) });
const to8 = (v, bits) => (bits >= 8 ? v >>> (bits - 8) : Math.round((v * 255) / ((1 << bits) - 1)));

function hasAlpha(img) {
    const d = img.data;
    for (let i = 3; i < d.length; i += 4)
        if (d[i] !== 255)
            return true;
    return false;
}

const LINEAR = new Float64Array(256).map((_, i) => {
    const c = i / 255;
    return c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4);
});

function fromLinear(v) {
    if (!(v > 0))
        return 0;
    const c = v <= 0.0031308 ? v * 12.92 : 1.055 * Math.pow(v, 1 / 2.4) - 0.055;
    return Math.max(0, Math.min(255, Math.round(c * 255)));
}

class Out {
    constructor(size = 1 << 16) {
        this.buf = new Uint8Array(size);
        this.dv = new DataView(this.buf.buffer);
        this.length = 0;
    }
    reserve(n) {
        if (this.length + n <= this.buf.length)
            return;
        const next = new Uint8Array(Math.max(this.buf.length * 2, this.length + n));
        next.set(this.buf.subarray(0, this.length));
        this.buf = next;
        this.dv = new DataView(next.buffer);
    }
    u8(v) {
        this.reserve(1);
        this.buf[this.length++] = v & 0xff;
    }
    u16(v) {
        this.reserve(2);
        this.dv.setUint16(this.length, v & 0xffff);
        this.length += 2;
    }
    u32(v) {
        this.reserve(4);
        this.dv.setUint32(this.length, v >>> 0);
        this.length += 4;
    }
    f32(v, little = false) {
        this.reserve(4);
        this.dv.setFloat32(this.length, v, little);
        this.length += 4;
    }
    text(s) {
        this.reserve(s.length);
        for (let i = 0; i < s.length; i++)
            this.buf[this.length++] = s.charCodeAt(i) & 0xff;
    }
    bytes(a) {
        this.reserve(a.length);
        this.buf.set(a, this.length);
        this.length += a.length;
    }
    zeros(n) {
        this.reserve(n);
        this.buf.fill(0, this.length, this.length + n);
        this.length += n;
    }
    result() {
        return this.buf.slice(0, this.length);
    }
}

// Campo de texto de tamaño fijo (relleno de ceros) en 'b' a partir de 'at'.
function putText(b, at, s, size) {
    for (let i = 0; i < Math.min(s.length, size); i++)
        b[at + i] = s.charCodeAt(i);
}

// --- DPX -------------------------------------------------------------------------------------------

// RGB de 10 bits (el habitual) o RGBA de 8 si hay transparencia.
export function encodeDpx(img) {
    const { width: w, height: h, data } = img, alpha = hasAlpha(img);
    const offset = 2048, size = offset + w * 4 * h;
    const b = new Uint8Array(size), dv = new DataView(b.buffer);
    putText(b, 0, "SDPX", 4);
    dv.setUint32(4, offset);
    putText(b, 8, "V2.0", 8);
    dv.setUint32(16, size);
    dv.setUint32(20, 1);
    dv.setUint32(24, 1664);
    dv.setUint32(28, 384);
    putText(b, 160, "Kaint", 100);
    dv.setUint32(660, 0xffffffff);
    dv.setUint16(768, 0);
    dv.setUint16(770, 1);
    dv.setUint32(772, w);
    dv.setUint32(776, h);
    b.fill(0xff, 780 + 72, 780 + 72 * 8);
    const bits = alpha ? 8 : 10;
    dv.setUint32(780 + 12, (1 << bits) - 1);
    dv.setFloat32(780 + 16, 2.047);
    b[780 + 20] = alpha ? 51 : 50;
    b[780 + 21] = 2; // lineal
    b[780 + 22] = 2;
    b[780 + 23] = bits;
    dv.setUint16(780 + 24, alpha ? 0 : 1); // 10 bits: rellenos hasta 32 (método A)
    dv.setUint32(780 + 28, offset);
    let at = offset;
    for (let i = 0; i < w * h; i++, at += 4) {
        const p = i * 4;
        if (alpha) {
            b[at] = data[p];
            b[at + 1] = data[p + 1];
            b[at + 2] = data[p + 2];
            b[at + 3] = data[p + 3];
        } else {
            const r = (data[p] << 2) | (data[p] >> 6), g = (data[p + 1] << 2) | (data[p + 1] >> 6), bl = (data[p + 2] << 2) | (data[p + 2] >> 6);
            dv.setUint32(at, ((r << 22) | (g << 12) | (bl << 2)) >>> 0);
        }
    }
    return b;
}

// Muestras de 'bits' bits, empaquetadas como dice 'packing' (0: seguidas; 1: rellenas hasta 32
// bits por la derecha; 2: por la izquierda), a partir de 'at': [muestras, bytes leídos].
function readSamples(r, at, count, bits, packing) {
    const s = new Uint32Array(count);
    if (bits === 8) {
        for (let i = 0; i < count; i++)
            s[i] = r.u8(at + i);
        return [s, Math.ceil(count / 4) * 4];
    }
    if (bits === 16) {
        for (let i = 0; i < count; i++)
            s[i] = r.u16(at + 2 * i);
        return [s, Math.ceil(count / 2) * 4];
    }
    if (bits === 12 && packing) {
        for (let i = 0; i < count; i++)
            s[i] = packing === 1 ? r.u16(at + 2 * i) >> 4 : r.u16(at + 2 * i) & 0xfff;
        return [s, Math.ceil(count / 2) * 4];
    }
    if (bits === 10 && packing) {
        for (let i = 0; i < count; i++) {
            const word = r.u32(at + Math.floor(i / 3) * 4), k = i % 3;
            s[i] = (word >>> ((packing === 1 ? 22 : 20) - 10 * k)) & 1023;
        }
        return [s, Math.ceil(count / 3) * 4];
    }
    // Bits seguidos.
    const words = Math.ceil((count * bits) / 32);
    for (let i = 0; i < count; i++) {
        const bit = i * bits, word = Math.floor(bit / 32);
        const pair = (BigInt(r.u32(at + word * 4)) << 32n) | BigInt(r.u32(at + (word + 1) * 4));
        s[i] = Number((pair >> BigInt(64 - bits - (bit % 32))) & BigInt((1 << bits) - 1));
    }
    return [s, words * 4];
}

export function decodeDpx(b) {
    const r = reader(b, true);
    const magic = ascii(b, 0, 4);
    if (magic === "XPDS")
        r.big = false;
    else if (magic !== "SDPX")
        throw fail("DPX");
    const w = r.u32(772), h = r.u32(776);
    if (!sane(w, h))
        throw fail("DPX");
    const e = 780, descriptor = r.u8(e + 20), bits = r.u8(e + 23), packing = r.u16(e + 24);
    if (r.u16(e + 26) !== 0)
        throw fail("DPX RLE");
    let at = r.u32(e + 28) || r.u32(4);
    const channels = descriptor === 50 ? 3 : descriptor === 51 || descriptor === 52 ? 4 : 1;
    const out = blank(w, h), d = out.data;
    for (let y = 0; y < h; y++) {
        const [s, used] = readSamples(r, at, w * channels, bits, packing);
        at += used;
        for (let x = 0; x < w; x++) {
            const p = (y * w + x) * 4, q = x * channels;
            if (channels === 1) {
                d[p] = d[p + 1] = d[p + 2] = to8(s[q], bits);
                d[p + 3] = 255;
            } else if (descriptor === 52) {
                d[p + 3] = to8(s[q], bits);
                d[p + 2] = to8(s[q + 1], bits);
                d[p + 1] = to8(s[q + 2], bits);
                d[p] = to8(s[q + 3], bits);
            } else {
                d[p] = to8(s[q], bits);
                d[p + 1] = to8(s[q + 1], bits);
                d[p + 2] = to8(s[q + 2], bits);
                d[p + 3] = channels === 4 ? to8(s[q + 3], bits) : 255;
            }
        }
    }
    return out;
}

// --- Cineon ------------------------------------------------------------------------------------

export function encodeCineon(img) {
    const { width: w, height: h, data } = img;
    const offset = 2048, size = offset + w * h * 4;
    const b = new Uint8Array(size), dv = new DataView(b.buffer);
    dv.setUint32(0, 0x802a5fd7);
    dv.setUint32(4, offset);
    dv.setUint32(8, 1024);
    dv.setUint32(12, 1024);
    dv.setUint32(20, size);
    putText(b, 24, "V4.5", 8);
    b[192] = 0;
    b[193] = 3;
    for (let c = 0; c < 3; c++) {
        const at = 196 + 28 * c;
        b[at + 1] = c + 1;
        b[at + 2] = 10;
        dv.setUint32(at + 4, w);
        dv.setUint32(at + 8, h);
        dv.setFloat32(at + 20, 1023);
        dv.setFloat32(at + 24, 2.047);
    }
    b[681] = 5; // palabras de 32 bits justificadas a la izquierda
    let at = offset;
    for (let i = 0; i < w * h; i++, at += 4) {
        const p = i * 4;
        const r = (data[p] << 2) | (data[p] >> 6), g = (data[p + 1] << 2) | (data[p + 1] >> 6), bl = (data[p + 2] << 2) | (data[p + 2] >> 6);
        dv.setUint32(at, ((r << 22) | (g << 12) | (bl << 2)) >>> 0);
    }
    return b;
}

export function decodeCineon(b) {
    const r = reader(b, true);
    if (b.length < 1024)
        throw fail("Cineon");
    if (r.u32(0) !== 0x802a5fd7) {
        r.big = false;
        if (r.u32(0) !== 0x802a5fd7)
            throw fail("Cineon");
    }
    const offset = r.u32(4), channels = Math.max(1, Math.min(8, r.u8(193))), bits = r.u8(198);
    const w = r.u32(200), h = r.u32(204), packing = r.u8(681);
    if (!sane(w, h))
        throw fail("Cineon");
    if (bits !== 8 && bits !== 10)
        throw fail("Cineon");
    const out = blank(w, h), d = out.data;
    let at = offset;
    for (let y = 0; y < h; y++) {
        const [s, used] = readSamples(r, at, w * channels, bits, bits === 10 && packing === 5 ? 1 : 0);
        at += used;
        for (let x = 0; x < w; x++) {
            const p = (y * w + x) * 4, q = x * channels;
            if (channels >= 3) {
                d[p] = to8(s[q], bits);
                d[p + 1] = to8(s[q + 1], bits);
                d[p + 2] = to8(s[q + 2], bits);
            } else {
                d[p] = d[p + 1] = d[p + 2] = to8(s[q], bits);
            }
            d[p + 3] = 255;
        }
    }
    return out;
}

// --- FITS --------------------------------------------------------------------------------------

const card = (key, value) => (key.padEnd(8) + (value === undefined ? "" : "= " + String(value).padStart(20))).padEnd(80);

// 8 bits por canal: tres planos de color (o uno, en grises), de abajo arriba.
export function encodeFits(img) {
    const { width: w, height: h, data } = img;
    let gray = true;
    for (let i = 0; i < w * h * 4 && gray; i += 4)
        gray = data[i] === data[i + 1] && data[i] === data[i + 2];
    const planes = gray ? 1 : 3;
    let header = card("SIMPLE", "T") + card("BITPIX", 8) + card("NAXIS", gray ? 2 : 3) + card("NAXIS1", w) + card("NAXIS2", h);
    if (!gray)
        header += card("NAXIS3", 3);
    header += card("CREATOR", "'Kaint'") + card("END");
    header = header.padEnd(Math.ceil(header.length / 2880) * 2880);
    const body = w * h * planes, out = new Uint8Array(header.length + Math.ceil(body / 2880) * 2880);
    putText(out, 0, header, header.length);
    let at = header.length;
    for (let c = 0; c < planes; c++)
        for (let y = h - 1; y >= 0; y--)
            for (let x = 0; x < w; x++)
                out[at++] = data[(y * w + x) * 4 + c];
    return out;
}

export function decodeFits(b) {
    if (ascii(b, 0, 6) !== "SIMPLE")
        throw fail("FITS");
    const keys = {};
    let at = 0;
    for (; at + 80 <= b.length; at += 80) {
        const line = ascii(b, at, 80), key = line.slice(0, 8).trim();
        if (key === "END") {
            at += 80;
            break;
        }
        if (line[8] === "=")
            keys[key] = line.slice(10).split("/")[0].trim().replace(/^'|'$/g, "").trim();
    }
    at = Math.ceil(at / 2880) * 2880;
    const bitpix = parseInt(keys.BITPIX), naxis = parseInt(keys.NAXIS);
    const w = parseInt(keys.NAXIS1), h = naxis >= 2 ? parseInt(keys.NAXIS2) : 1;
    const planes = naxis >= 3 ? Math.max(1, parseInt(keys.NAXIS3) || 1) : 1;
    const bzero = parseFloat(keys.BZERO) || 0, bscale = parseFloat(keys.BSCALE) || 1;
    if (!sane(w, h) || ![8, 16, 32, -32, -64].includes(bitpix))
        throw fail("FITS");
    const r = reader(b, true), size = Math.abs(bitpix) / 8, used = planes >= 3 ? 3 : 1;
    const read = bitpix === 8 ? (o) => r.u8(o) : bitpix === 16 ? (o) => r.i16(o) : bitpix === 32 ? (o) => r.i32(o) : bitpix === -32 ? (o) => r.f32(o) : (o) => r.f64(o);
    const values = new Float64Array(w * h * used);
    let lo = Infinity, hi = -Infinity;
    for (let c = 0; c < used; c++)
        for (let i = 0; i < w * h; i++) {
            const v = bzero + bscale * read(at + (c * w * h + i) * size);
            values[c * w * h + i] = v;
            if (Number.isFinite(v)) {
                lo = Math.min(lo, v);
                hi = Math.max(hi, v);
            }
        }
    const direct = bitpix === 8 && bscale === 1 && bzero === 0, range = hi > lo ? hi - lo : 1;
    const level = (v) => (!Number.isFinite(v) ? 0 : direct ? v : Math.round(((v - lo) / range) * 255));
    const out = blank(w, h), d = out.data;
    for (let y = 0; y < h; y++)
        for (let x = 0; x < w; x++) {
            const i = y * w + x, p = ((h - 1 - y) * w + x) * 4;
            d[p] = level(values[i]);
            d[p + 1] = level(values[(used === 3 ? w * h : 0) + i]);
            d[p + 2] = level(values[(used === 3 ? 2 * w * h : 0) + i]);
            d[p + 3] = 255;
        }
    return out;
}

// --- PFM ---------------------------------------------------------------------------------------

export function encodePfm(img) {
    const { width: w, height: h, data } = img;
    const out = new Out(32 + w * h * 12);
    out.text(`PF\n${w} ${h}\n-1.0\n`);
    for (let y = h - 1; y >= 0; y--)
        for (let x = 0; x < w; x++)
            for (let c = 0; c < 3; c++)
                out.f32(LINEAR[data[(y * w + x) * 4 + c]], true);
    return out.result();
}

// Las cabeceras de texto de PFM y HDR: las palabras (o líneas) y dónde empiezan los datos.
function words(b, count) {
    const out = [];
    let at = 0;
    while (out.length < count && at < b.length) {
        while (at < b.length && /\s/.test(String.fromCharCode(b[at])))
            at++;
        let word = "";
        while (at < b.length && !/\s/.test(String.fromCharCode(b[at])))
            word += String.fromCharCode(b[at++]);
        out.push(word);
    }
    return [out, at + 1];
}

export function decodePfm(b) {
    const [[kind, ws, hs, scales], at] = words(b, 4);
    if (kind !== "PF" && kind !== "Pf")
        throw fail("PFM");
    const w = parseInt(ws), h = parseInt(hs), scale = parseFloat(scales), channels = kind === "PF" ? 3 : 1;
    if (!sane(w, h) || !scale)
        throw fail("PFM");
    const r = reader(b, scale > 0), out = blank(w, h), d = out.data;
    for (let y = 0; y < h; y++)
        for (let x = 0; x < w; x++) {
            const p = ((h - 1 - y) * w + x) * 4, o = at + (y * w + x) * channels * 4;
            for (let c = 0; c < 3; c++)
                d[p + c] = fromLinear(r.f32(o + (channels === 3 ? c : 0) * 4));
            d[p + 3] = 255;
        }
    return out;
}

// --- Radiance HDR ------------------------------------------------------------------------------

function rgbe(r, g, b, out, at) {
    const v = Math.max(r, g, b);
    if (v < 1e-32) {
        out[at] = out[at + 1] = out[at + 2] = out[at + 3] = 0;
        return;
    }
    let e = Math.floor(Math.log2(v)) + 1, m = v / Math.pow(2, e);
    if (m >= 1) {
        m /= 2;
        e++;
    }
    const scale = (m * 256) / v;
    out[at] = Math.min(255, Math.floor(r * scale));
    out[at + 1] = Math.min(255, Math.floor(g * scale));
    out[at + 2] = Math.min(255, Math.floor(b * scale));
    out[at + 3] = e + 128;
}

// RLE de una línea (de un canal), el de los HDR «nuevos».
function rleChannel(out, data) {
    const n = data.length;
    let cur = 0;
    while (cur < n) {
        let begRun = cur, runCount = 0, oldRunCount = 0;
        while (runCount < 4 && begRun < n) {
            begRun += runCount;
            oldRunCount = runCount;
            runCount = 1;
            while (begRun + runCount < n && runCount < 127 && data[begRun] === data[begRun + runCount])
                runCount++;
        }
        if (oldRunCount > 1 && oldRunCount === begRun - cur) {
            out.u8(128 + oldRunCount);
            out.u8(data[cur]);
            cur = begRun;
        }
        while (cur < begRun) {
            const count = Math.min(128, begRun - cur);
            out.u8(count);
            out.bytes(data.subarray(cur, cur + count));
            cur += count;
        }
        if (runCount >= 4) {
            out.u8(128 + runCount);
            out.u8(data[begRun]);
            cur += runCount;
        }
    }
}

export function encodeHdr(img) {
    const { width: w, height: h, data } = img;
    const out = new Out(128 + w * h * 4);
    out.text(`#?RADIANCE\n# Kaint\nFORMAT=32-bit_rle_rgbe\n\n-Y ${h} +X ${w}\n`);
    const line = new Uint8Array(w * 4), planes = [0, 1, 2, 3].map(() => new Uint8Array(w));
    for (let y = 0; y < h; y++) {
        for (let x = 0; x < w; x++) {
            const p = (y * w + x) * 4;
            rgbe(LINEAR[data[p]], LINEAR[data[p + 1]], LINEAR[data[p + 2]], line, x * 4);
        }
        if (w < 8 || w > 0x7fff) {
            out.bytes(line);
            continue;
        }
        out.u8(2);
        out.u8(2);
        out.u16(w);
        for (let c = 0; c < 4; c++) {
            for (let x = 0; x < w; x++)
                planes[c][x] = line[x * 4 + c];
            rleChannel(out, planes[c]);
        }
    }
    return out.result();
}

export function decodeHdr(b) {
    let at = 0, line = "", format = "", size = null;
    const next = () => {
        let s = "";
        while (at < b.length && b[at] !== 10)
            s += String.fromCharCode(b[at++]);
        at++;
        return s;
    };
    line = next();
    if (!line.startsWith("#?"))
        throw fail("HDR");
    while (at < b.length) {
        line = next();
        if (line === "")
            break;
        if (line.startsWith("FORMAT="))
            format = line.slice(7);
    }
    if (format && format !== "32-bit_rle_rgbe")
        throw fail("HDR XYZE");
    size = next().trim().split(/\s+/);
    const h = parseInt(size[1]), w = parseInt(size[3]);
    if (!sane(w, h))
        throw fail("HDR");
    const out = blank(w, h), d = out.data, scan = new Uint8Array(w * 4);
    for (let y = 0; y < h && at < b.length; y++) {
        if (w >= 8 && w <= 0x7fff && b[at] === 2 && b[at + 1] === 2 && ((b[at + 2] << 8) | b[at + 3]) === w) {
            at += 4;
            for (let c = 0; c < 4; c++)
                for (let x = 0; x < w && at < b.length;) {
                    let count = b[at++];
                    if (count > 128) {
                        count -= 128;
                        const v = b[at++];
                        for (let i = 0; i < count && x < w; i++)
                            scan[(x++) * 4 + c] = v;
                    } else {
                        for (let i = 0; i < count && x < w; i++)
                            scan[(x++) * 4 + c] = b[at++];
                    }
                }
        } else {
            // Sin comprimir (o con el RLE antiguo: 1 1 1 n repite el anterior).
            let shift = 0;
            for (let x = 0; x < w && at + 4 <= b.length;) {
                if (b[at] === 1 && b[at + 1] === 1 && b[at + 2] === 1 && x > 0) {
                    const count = b[at + 3] << shift;
                    for (let i = 0; i < count && x < w; i++, x++)
                        scan.copyWithin(x * 4, (x - 1) * 4, x * 4);
                    shift += 8;
                } else {
                    scan.set(b.subarray(at, at + 4), x * 4);
                    x++;
                    shift = 0;
                }
                at += 4;
            }
        }
        for (let x = 0; x < w; x++) {
            const e = scan[x * 4 + 3], p = (y * w + x) * 4;
            const f = e ? Math.pow(2, e - 136) : 0;
            d[p] = fromLinear((scan[x * 4] + 0.5) * f);
            d[p + 1] = fromLinear((scan[x * 4 + 1] + 0.5) * f);
            d[p + 2] = fromLinear((scan[x * 4 + 2] + 0.5) * f);
            d[p + 3] = 255;
        }
    }
    return out;
}

// --- IFF (ILBM y PBM) --------------------------------------------------------------------------

function byteRun1(out, row) {
    const n = row.length;
    let i = 0;
    while (i < n) {
        let run = 1;
        while (i + run < n && run < 128 && row[i + run] === row[i])
            run++;
        if (run >= 3) {
            out.u8(257 - run);
            out.u8(row[i]);
            i += run;
            continue;
        }
        let lit = 0;
        while (i + lit < n && lit < 128) {
            if (i + lit + 2 < n && row[i + lit] === row[i + lit + 1] && row[i + lit] === row[i + lit + 2])
                break;
            lit++;
        }
        out.u8(lit - 1);
        out.bytes(row.subarray(i, i + lit));
        i += lit;
    }
}

function chunk(out, id, body) {
    out.text(id);
    out.u32(body.length);
    out.bytes(body);
    if (body.length & 1)
        out.u8(0);
}

// ILBM de 24 bits comprimido (ByteRun1).
export function encodeIff(img) {
    const { width: w, height: h, data } = img;
    const bmhd = new Out(20);
    bmhd.u16(w);
    bmhd.u16(h);
    bmhd.u16(0);
    bmhd.u16(0);
    bmhd.u8(24);
    bmhd.u8(0);
    bmhd.u8(1);
    bmhd.u8(0);
    bmhd.u16(0);
    bmhd.u8(1);
    bmhd.u8(1);
    bmhd.u16(w);
    bmhd.u16(h);
    const rowBytes = Math.ceil(w / 16) * 2, plane = new Uint8Array(rowBytes), body = new Out(w * h * 3 + 64);
    for (let y = 0; y < h; y++)
        for (let p = 0; p < 24; p++) {
            plane.fill(0);
            const c = p >> 3, bit = p & 7;
            for (let x = 0; x < w; x++)
                if ((data[(y * w + x) * 4 + c] >> bit) & 1)
                    plane[x >> 3] |= 0x80 >> (x & 7);
            byteRun1(body, plane);
        }
    const form = new Out(body.length + 64);
    form.text("ILBM");
    chunk(form, "BMHD", bmhd.result());
    chunk(form, "BODY", body.result());
    const out = new Out(form.length + 8);
    chunk(out, "FORM", form.result());
    return out.result();
}

function unpackRow(b, at, out, compressed) {
    if (!compressed) {
        out.set(b.subarray(at, at + out.length));
        return at + out.length;
    }
    let o = 0;
    while (o < out.length && at < b.length) {
        const n = (b[at++] << 24) >> 24;
        if (n >= 0) {
            for (let i = 0; i <= n && o < out.length; i++)
                out[o++] = b[at++];
        } else if (n !== -128) {
            const v = b[at++];
            for (let i = 0; i < 1 - n && o < out.length; i++)
                out[o++] = v;
        }
    }
    return at;
}

// ILBM de 1 a 8 planos con paleta (también EHB y HAM), de 24 y 32 bits, y PBM (de Deluxe Paint).
export function decodeIff(b) {
    if (ascii(b, 0, 4) !== "FORM" || !["ILBM", "PBM "].includes(ascii(b, 8, 4)))
        throw fail("IFF");
    const pbm = ascii(b, 8, 4) === "PBM ", r = reader(b, true);
    let w = 0, h = 0, planes = 0, masking = 0, compression = 0, transparent = -1, cmap = [], camg = 0, body = -1, bodyEnd = 0;
    for (let at = 12; at + 8 <= b.length;) {
        const id = ascii(b, at, 4), len = r.u32(at + 4), data = at + 8;
        if (id === "BMHD") {
            w = r.u16(data);
            h = r.u16(data + 2);
            planes = b[data + 8];
            masking = b[data + 9];
            compression = b[data + 10];
            transparent = r.u16(data + 12);
        } else if (id === "CMAP") {
            for (let i = 0; i + 2 < len; i += 3)
                cmap.push([b[data + i], b[data + i + 1], b[data + i + 2]]);
        } else if (id === "CAMG") {
            camg = r.u32(data);
        } else if (id === "BODY") {
            body = data;
            bodyEnd = data + len;
        }
        at = data + len + (len & 1);
    }
    if (!sane(w, h) || body < 0 || !planes)
        throw fail("IFF");
    if (!cmap.length && planes <= 8)
        cmap = Array.from({ length: 1 << planes }, (_, i) => Array(3).fill(Math.round((i * 255) / ((1 << planes) - 1))));
    const ham = (camg & 0x800) !== 0 && (planes === 6 || planes === 8), ehb = (camg & 0x80) !== 0 && planes === 6;
    const out = blank(w, h), d = out.data;
    const rowBytes = pbm ? w + (w & 1) : Math.ceil(w / 16) * 2;
    const stored = pbm ? 1 : planes + (masking === 1 ? 1 : 0);
    const row = new Uint8Array(rowBytes * stored);
    let at = body;
    for (let y = 0; y < h && at < bodyEnd; y++) {
        for (let p = 0; p < stored; p++)
            at = unpackRow(b, at, row.subarray(p * rowBytes, (p + 1) * rowBytes), compression === 1);
        let hr = 0, hg = 0, hb = 0;
        for (let x = 0; x < w; x++) {
            const o = (y * w + x) * 4;
            let v = 0;
            if (pbm) {
                v = row[x];
            } else {
                for (let p = 0; p < planes; p++)
                    if (row[p * rowBytes + (x >> 3)] & (0x80 >> (x & 7)))
                        v |= 1 << p;
            }
            let alpha = 255;
            if (masking === 1 && !pbm && !(row[planes * rowBytes + (x >> 3)] & (0x80 >> (x & 7))))
                alpha = 0;
            if (planes === 24 || planes === 32) {
                d[o] = v & 0xff;
                d[o + 1] = (v >> 8) & 0xff;
                d[o + 2] = (v >> 16) & 0xff;
                d[o + 3] = planes === 32 ? (v >>> 24) & 0xff : alpha;
                continue;
            }
            if (ham) {
                const bits = planes - 2, ctrl = v >> bits, value = v & ((1 << bits) - 1);
                const scaled = bits === 4 ? (value << 4) | value : (value << 2) | (value >> 4);
                if (ctrl === 0)
                    [hr, hg, hb] = cmap[value] || [0, 0, 0];
                else if (ctrl === 1)
                    hb = scaled;
                else if (ctrl === 2)
                    hr = scaled;
                else
                    hg = scaled;
                d[o] = hr;
                d[o + 1] = hg;
                d[o + 2] = hb;
            } else {
                let c = cmap[v];
                if (!c && ehb && v >= 32)
                    c = (cmap[v - 32] || [0, 0, 0]).map((k) => k >> 1);
                c = c || [0, 0, 0];
                d[o] = c[0];
                d[o + 1] = c[1];
                d[o + 2] = c[2];
            }
            d[o + 3] = masking === 2 && v === transparent ? 0 : alpha;
        }
    }
    return out;
}

// --- DICOM -------------------------------------------------------------------------------------

const LONG_VR = ["OB", "OW", "OF", "SQ", "UT", "UN", "OD", "OL", "OV", "UC", "UR", "SV", "UV"];

// Sin comprimir (implícito o explícito, en los dos órdenes) o con JPEG básico (si el navegador lo
// lee); en grises (con la ventana del archivo) o en color. El primer fotograma.
export async function decodeDicom(b) {
    const start = b.length >= 132 && ascii(b, 128, 4) === "DICM" ? 132 : 0;
    const r = reader(b, false);
    let explicit = true;
    const values = new Map();
    const header = (at, isExplicit) => {
        if (r.u16(at) === 0xfffe)
            return { len: r.u32(at + 4), head: 8 };
        if (isExplicit) {
            const vr = ascii(b, at + 4, 2);
            return LONG_VR.includes(vr) ? { len: r.u32(at + 8), head: 12 } : { len: r.u16(at + 6), head: 8 };
        }
        return { len: r.u32(at + 4), head: 8 };
    };
    // Secuencias de longitud indefinida: hasta su delimitador.
    const skipSeq = (at) => {
        while (at + 8 <= b.length) {
            const g = r.u16(at), e = r.u16(at + 2), len = r.u32(at + 4);
            if (g === 0xfffe && e === 0xe0dd)
                return at + 8;
            if (g !== 0xfffe)
                return at;
            at = len === 0xffffffff ? skipItem(at + 8) : at + 8 + len;
        }
        return b.length;
    };
    const skipItem = (at) => {
        while (at + 8 <= b.length) {
            if (r.u16(at) === 0xfffe && r.u16(at + 2) === 0xe00d)
                return at + 8;
            const { len, head } = header(at, explicit);
            at = len === 0xffffffff ? skipSeq(at + head) : at + head + len;
        }
        return b.length;
    };
    const parse = (at, meta) => {
        while (at + 8 <= b.length) {
            const group = r.u16(at), element = r.u16(at + 2);
            if (meta && group !== 2)
                return at;
            const key = ((group << 16) | element) >>> 0;
            const { len, head } = header(at, meta || explicit);
            if (len === 0xffffffff) {
                if (key === 0x7fe00010) {
                    values.set(key, { at: at + head, len: -1 });
                    return b.length;
                }
                at = skipSeq(at + head);
                continue;
            }
            values.set(key, { at: at + head, len });
            at += head + len;
        }
        return at;
    };
    const text = (key) => {
        const v = values.get(key);
        return v ? ascii(b, v.at, v.len).replace(/[\0\s]+$/, "").trim() : "";
    };
    const us = (key, fallback = 0) => (values.has(key) ? r.u16(values.get(key).at) : fallback);
    const ds = (key) => parseFloat(text(key).split("\\")[0]);

    const metaEnd = parse(start, true);
    const syntax = text(0x00020010);
    if (syntax === "1.2.840.10008.1.2")
        explicit = false;
    if (syntax === "1.2.840.10008.1.2.2")
        r.big = true;
    if (!syntax && metaEnd + 6 <= b.length)
        explicit = /[A-Z]{2}/.test(ascii(b, metaEnd + 4, 2));
    parse(metaEnd, false);

    const w = us(0x00280011), h = us(0x00280010), pixels = values.get(0x7fe00010);
    if (!sane(w, h) || !pixels)
        throw fail("DICOM");
    const photometric = text(0x00280004) || "MONOCHROME2", samples = us(0x00280002, 1);
    if (syntax.startsWith("1.2.840.10008.1.2.4.")) {
        // Fragmentos del primer fotograma (tras la tabla de posiciones).
        const parts = [];
        for (let at = pixels.at, first = true; at + 8 <= b.length;) {
            const g = r.u16(at), e = r.u16(at + 2), len = r.u32(at + 4);
            if (g !== 0xfffe || e !== 0xe000)
                break;
            const piece = b.subarray(at + 8, at + 8 + len);
            at += 8 + len;
            if (first) {
                first = false;
                continue;
            }
            if (parts.length && piece[0] === 0xff && piece[1] === 0xd8)
                break;
            parts.push(piece);
        }
        const bitmap = await createImageBitmap(new Blob(parts, { type: "image/jpeg" }));
        const canvas = new OffscreenCanvas(bitmap.width, bitmap.height), ctx = canvas.getContext("2d");
        ctx.drawImage(bitmap, 0, 0);
        const data = ctx.getImageData(0, 0, bitmap.width, bitmap.height).data;
        return { width: bitmap.width, height: bitmap.height, data };
    }
    if ((syntax && !syntax.startsWith("1.2.840.10008.1.2")) || syntax.startsWith("1.2.840.10008.1.2.5") || syntax.endsWith(".99"))
        throw fail("DICOM");
    const allocated = us(0x00280100, 16), stored = us(0x00280101, allocated), signed = us(0x00280103) === 1;
    const planar = us(0x00280006), size = allocated / 8, out = blank(w, h), d = out.data;
    const sample = (i) => {
        const o = pixels.at + i * size;
        let v = allocated === 8 ? r.u8(o) : allocated === 16 ? r.u16(o) : r.u32(o);
        if (stored < 32)
            v = (v & ((2 ** stored) - 1)) >>> 0;
        if (signed && v >= 2 ** (stored - 1))
            v -= 2 ** stored;
        return v;
    };
    if (samples >= 3) {
        const level = (v) => (allocated > 8 ? v >> (allocated - 8) : v);
        for (let i = 0; i < w * h; i++) {
            const at = (c) => (planar ? c * w * h + i : i * samples + c);
            let R = level(sample(at(0))), G = level(sample(at(1))), B = level(sample(at(2)));
            if (photometric.startsWith("YBR")) {
                const y = R, cb = G - 128, cr = B - 128;
                R = y + 1.402 * cr;
                G = y - 0.344136 * cb - 0.714136 * cr;
                B = y + 1.772 * cb;
            }
            d[i * 4] = R;
            d[i * 4 + 1] = G;
            d[i * 4 + 2] = B;
            d[i * 4 + 3] = 255;
        }
        return out;
    }
    const slope = ds(0x00281053) || 1, intercept = ds(0x00281052) || 0;
    const real = new Float64Array(w * h);
    let lo = Infinity, hi = -Infinity;
    for (let i = 0; i < w * h; i++) {
        const v = sample(i) * slope + intercept;
        real[i] = v;
        lo = Math.min(lo, v);
        hi = Math.max(hi, v);
    }
    let center = ds(0x00281050), width = ds(0x00281051);
    if (!(width > 1)) {
        center = (lo + hi) / 2;
        width = Math.max(2, hi - lo + 1);
    }
    const invert = photometric === "MONOCHROME1";
    for (let i = 0; i < w * h; i++) {
        const x = real[i];
        let v = x <= center - 0.5 - (width - 1) / 2 ? 0 : x > center - 0.5 + (width - 1) / 2 ? 255
              : Math.round(((x - (center - 0.5)) / (width - 1) + 0.5) * 255);
        if (invert)
            v = 255 - v;
        d[i * 4] = d[i * 4 + 1] = d[i * 4 + 2] = v;
        d[i * 4 + 3] = 255;
    }
    return out;
}

// --- PDF ---------------------------------------------------------------------------------------

// PDF de una página con la imagen (a 'dpi' puntos por pulgada).
export async function encodePdf(img, dpi = 96) {
    const { width: w, height: h, data } = img, alpha = hasAlpha(img);
    const rgb = new Uint8Array(w * h * 3), mask = alpha ? new Uint8Array(w * h) : null;
    for (let i = 0; i < w * h; i++) {
        rgb[i * 3] = data[i * 4];
        rgb[i * 3 + 1] = data[i * 4 + 1];
        rgb[i * 3 + 2] = data[i * 4 + 2];
        if (mask)
            mask[i] = data[i * 4 + 3];
    }
    const pw = ((w * 72) / dpi).toFixed(2), ph = ((h * 72) / dpi).toFixed(2);
    const content = `q ${pw} 0 0 ${ph} 0 0 cm /Im0 Do Q`;
    const image = await zlibCompress(rgb), smask = mask ? await zlibCompress(mask) : null;
    const objects = [
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        `<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ${pw} ${ph}] /Resources << /XObject << /Im0 4 0 R >> >> /Contents 5 0 R >>`,
        [`<< /Type /XObject /Subtype /Image /Width ${w} /Height ${h} /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /FlateDecode${smask ? " /SMask 6 0 R" : ""} /Length ${image.length} >>`, image],
        [`<< /Length ${content.length} >>`, new TextEncoder().encode(content)],
    ];
    if (smask)
        objects.push([`<< /Type /XObject /Subtype /Image /Width ${w} /Height ${h} /ColorSpace /DeviceGray /BitsPerComponent 8 /Filter /FlateDecode /Length ${smask.length} >>`, smask]);
    const out = new Out(image.length + (smask?.length || 0) + 2048), offsets = [];
    out.text("%PDF-1.4\n%\xe2\xe3\xcf\xd3\n");
    objects.forEach((o, i) => {
        offsets.push(out.length);
        out.text(`${i + 1} 0 obj\n`);
        if (typeof o === "string") {
            out.text(o + "\n");
        } else {
            out.text(o[0] + "\nstream\n");
            out.bytes(o[1]);
            out.text("\nendstream\n");
        }
        out.text("endobj\n");
    });
    const xref = out.length;
    out.text(`xref\n0 ${objects.length + 1}\n0000000000 65535 f \n`);
    for (const o of offsets)
        out.text(`${String(o).padStart(10, "0")} 00000 n \n`);
    out.text(`trailer\n<< /Size ${objects.length + 1} /Root 1 0 R >>\nstartxref\n${xref}\n%%EOF\n`);
    return out.result();
}
