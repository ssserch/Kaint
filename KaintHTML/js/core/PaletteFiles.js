// Archivos de paleta (como src/core/Palette.cpp de Kaint): .txt de Paint.NET, .gpl de GIMP, .aco y
// .act de Photoshop y .ase (Adobe Swatch Exchange). Los colores son { r, g, b, a }; las que no son
// .txt no guardan la transparencia.
import { parsePalette, serializePalette } from "../AppState.js";

export const PaletteFormats = [
    { ext: "txt", name: "Paint.NET", mime: "text/plain" },
    { ext: "gpl", name: "GIMP", mime: "text/plain" },
    { ext: "aco", name: "Photoshop (ACO)", mime: "application/octet-stream" },
    { ext: "act", name: "Photoshop (ACT)", mime: "application/octet-stream" },
    { ext: "ase", name: "Adobe Swatch Exchange", mime: "application/octet-stream" },
];
export const PaletteAccept = ".txt,.gpl,.aco,.act,.ase,text/plain";

const COUNT = 96;
const rgb = (r, g, b) => ({ r: clamp(r), g: clamp(g), b: clamp(b), a: 255 });
const clamp = (v) => Math.max(0, Math.min(255, Math.round(v)));

function fitted(colors) {
    colors = colors.slice(0, COUNT);
    while (colors.length && colors.length < COUNT)
        colors.push({ r: 255, g: 255, b: 255, a: 255 });
    return colors;
}

function fromHsv(h, s, v) {
    const i = Math.floor(h * 6) % 6, f = h * 6 - Math.floor(h * 6), p = v * (1 - s), q = v * (1 - f * s), t = v * (1 - (1 - f) * s);
    const [r, g, b] = [[v, t, p], [q, v, p], [p, v, t], [p, q, v], [t, p, v], [v, p, q]][i];
    return rgb(r * 255, g * 255, b * 255);
}

const fromCmyk = (c, m, y, k) => rgb(255 * (1 - c) * (1 - k), 255 * (1 - m) * (1 - k), 255 * (1 - y) * (1 - k));

// CIE L*a*b* (D50, como Photoshop) a sRGB.
function fromLab(l, a, b) {
    const finv = (t) => (t > 6 / 29 ? t * t * t : 3 * (6 / 29) ** 2 * (t - 4 / 29));
    const fy = (l + 16) / 116, x = 0.9642 * finv(fy + a / 500), y = finv(fy), z = 0.8249 * finv(fy - b / 200);
    const gamma = (c) => {
        c = Math.max(0, Math.min(1, c));
        return 255 * (c <= 0.0031308 ? 12.92 * c : 1.055 * Math.pow(c, 1 / 2.4) - 0.055);
    };
    return rgb(gamma(3.1338561 * x - 1.6168667 * y - 0.4906146 * z), gamma(-0.9787684 * x + 1.9161415 * y + 0.033454 * z),
               gamma(0.0719453 * x - 0.2289914 * y + 1.4052427 * z));
}

function decodeAco(b) {
    const dv = new DataView(b.buffer, b.byteOffset, b.byteLength), u16 = (o) => (o + 2 <= b.length ? dv.getUint16(o) : 0);
    const version = u16(0), count = u16(2), colors = [];
    if (version !== 1 && version !== 2)
        return [];
    let at = 4;
    for (let i = 0; i < count && at + 10 <= b.length; i++) {
        const space = u16(at), w = u16(at + 2), x = u16(at + 4), y = u16(at + 6), z = u16(at + 8);
        at += 10;
        if (version === 2)
            at += 4 + 2 * u16(at + 2);
        if (space === 0)
            colors.push(rgb(w / 257, x / 257, y / 257));
        else if (space === 1)
            colors.push(fromHsv(w / 65536, x / 65535, y / 65535));
        else if (space === 2)
            colors.push(fromCmyk(1 - w / 65535, 1 - x / 65535, 1 - y / 65535, 1 - z / 65535));
        else if (space === 7)
            colors.push(fromLab(w / 100, ((x << 16) >> 16) / 100, ((y << 16) >> 16) / 100));
        else if (space === 8) {
            const v = 255 * (1 - Math.min(1, w / 10000));
            colors.push(rgb(v, v, v));
        }
    }
    return colors;
}

function encodeAco(colors) {
    const parts = [];
    const u16 = (v) => parts.push((v >> 8) & 255, v & 255);
    for (const version of [1, 2]) {
        u16(version);
        u16(colors.length);
        for (const c of colors) {
            u16(0);
            u16(c.r * 257);
            u16(c.g * 257);
            u16(c.b * 257);
            u16(0);
            if (version === 2) {
                const name = hex(c);
                u16(0);
                u16(name.length + 1);
                for (const ch of name)
                    u16(ch.charCodeAt(0));
                u16(0);
            }
        }
    }
    return new Uint8Array(parts);
}

function decodeAct(b) {
    if (b.length < 768)
        return [];
    let count = 256;
    if (b.length >= 772) {
        const used = (b[768] << 8) | b[769];
        if (used > 0 && used <= 256)
            count = used;
    }
    return Array.from({ length: count }, (_, i) => rgb(b[3 * i], b[3 * i + 1], b[3 * i + 2]));
}

function encodeAct(colors) {
    const out = new Uint8Array(772), count = Math.min(colors.length, 256);
    colors.slice(0, count).forEach((c, i) => out.set([c.r, c.g, c.b], 3 * i));
    out.set([count >> 8, count & 255, 0xff, 0xff], 768);
    return out;
}

function decodeAse(b) {
    if (String.fromCharCode(...b.subarray(0, 4)) !== "ASEF")
        return [];
    const dv = new DataView(b.buffer, b.byteOffset, b.byteLength), colors = [];
    const f = (o) => (o + 4 <= b.length ? Math.max(0, Math.min(1, dv.getFloat32(o))) : 0);
    const blocks = dv.getUint32(8);
    let at = 12;
    for (let i = 0; i < blocks && at + 6 <= b.length; i++) {
        const type = dv.getUint16(at), length = dv.getUint32(at + 2), body = at + 6;
        at = body + length;
        if (type !== 1 || at > b.length)
            continue;
        const model = body + 2 + 2 * dv.getUint16(body), name = String.fromCharCode(...b.subarray(model, model + 4)), v = model + 4;
        if (name === "RGB ")
            colors.push(rgb(f(v) * 255, f(v + 4) * 255, f(v + 8) * 255));
        else if (name === "CMYK")
            colors.push(fromCmyk(f(v), f(v + 4), f(v + 8), f(v + 12)));
        else if (name === "LAB ")
            colors.push(fromLab(dv.getFloat32(v) * 100, dv.getFloat32(v + 4), dv.getFloat32(v + 8)));
        else if (name === "Gray")
            colors.push(rgb(f(v) * 255, f(v) * 255, f(v) * 255));
    }
    return colors;
}

function encodeAse(colors) {
    const parts = [];
    const u16 = (v) => parts.push((v >> 8) & 255, v & 255);
    const u32 = (v) => {
        u16(v >>> 16);
        u16(v & 0xffff);
    };
    const f32 = (v) => {
        const dv = new DataView(new ArrayBuffer(4));
        dv.setFloat32(0, v);
        parts.push(...new Uint8Array(dv.buffer));
    };
    parts.push(..."ASEF".split("").map((c) => c.charCodeAt(0)));
    u16(1);
    u16(0);
    u32(colors.length);
    for (const c of colors) {
        const name = hex(c);
        u16(1);
        u32(2 + 2 * (name.length + 1) + 4 + 12 + 2);
        u16(name.length + 1);
        for (const ch of name)
            u16(ch.charCodeAt(0));
        u16(0);
        parts.push(..."RGB ".split("").map((ch) => ch.charCodeAt(0)));
        f32(c.r / 255);
        f32(c.g / 255);
        f32(c.b / 255);
        u16(2);
    }
    return new Uint8Array(parts);
}

function decodeGpl(text) {
    const colors = [];
    for (const raw of text.split(/\r?\n/)) {
        const m = /^\s*(\d+)\s+(\d+)\s+(\d+)/.exec(raw);
        if (m)
            colors.push(rgb(+m[1], +m[2], +m[3]));
    }
    return colors;
}

const hex = (c) => "#" + [c.r, c.g, c.b].map((v) => v.toString(16).padStart(2, "0")).join("").toUpperCase();

const encodeGpl = (colors) => "GIMP Palette\nName: Kaint\nColumns: 16\n#\n"
    + colors.map((c) => `${String(c.r).padStart(3)} ${String(c.g).padStart(3)} ${String(c.b).padStart(3)}\t${hex(c)}`).join("\n") + "\n";

// Los colores del archivo (por la extensión o la firma); [] si no tiene.
export function decodePalette(bytes, ext) {
    ext = (ext || "").toLowerCase();
    const head = String.fromCharCode(...bytes.subarray(0, 12));
    if (head.startsWith("ASEF") || ext === "ase")
        return fitted(decodeAse(bytes));
    if (ext === "aco")
        return fitted(decodeAco(bytes));
    if (ext === "act")
        return fitted(decodeAct(bytes));
    const text = new TextDecoder().decode(bytes);
    if (head.startsWith("GIMP Palette") || ext === "gpl")
        return fitted(decodeGpl(text));
    return parsePalette(text);
}

export function encodePalette(colors, ext) {
    const list = fitted(colors.length ? colors : [{ r: 255, g: 255, b: 255, a: 255 }]);
    switch (ext) {
    case "ase": return encodeAse(list);
    case "aco": return encodeAco(list);
    case "act": return encodeAct(list);
    case "gpl": return new TextEncoder().encode(encodeGpl(list));
    default: return new TextEncoder().encode(serializePalette(list));
    }
}
