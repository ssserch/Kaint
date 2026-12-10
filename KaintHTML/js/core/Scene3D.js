// Capas 3D, como Scene3D de Kaint: un modelo (glTF/GLB, OBJ con su MTL, FBX) que se ve en la capa
// desde un ángulo, con un tamaño, una posición y una luz. La capa guarda la escena (un objeto que no
// se cambia: para cambiarla se pone otra, así entra en el historial como cualquier propiedad) y sus
// píxeles son la escena dibujada; «Renderizar como imagen» la quita y deja solo los píxeles.

import { tr } from "../i18n.js";
import { zlibDecompress } from "./Codecs.js";

export const ModelExtensions = [".glb", ".gltf", ".obj", ".fbx", ".mtl"];
export const isModelFile = (name) => /\.(glb|gltf|obj|fbx|mtl)$/i.test(name || "");

export function defaultView() {
    return { yaw: 30, pitch: -20, roll: 0, scale: 1, x: 0, y: 0, perspective: true,
             lightYaw: -40, lightPitch: 45, lightColor: "#ffffff", lightIntensity: 1, ambient: 0.35, smooth: true };
}

// Los acompañantes de un modelo (el .mtl y las texturas del .obj, el .bin del .gltf...) entre los
// archivos elegidos a la vez, por su nombre (sin la carpeta y sin distinguir mayúsculas).
export function companionsFrom(files) {
    const byName = new Map();
    for (const f of files)
        byName.set(f.name.toLowerCase(), f);
    return async (name) => {
        const file = byName.get(String(name).split(/[\\/]/).pop().toLowerCase());
        return file ? new Uint8Array(await file.arrayBuffer()) : null;
    };
}

// --- Matrices (4 × 4, por columnas, como glTF) -------------------------------------------------

const identity = () => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1];
function mul(a, b) {
    const o = new Array(16).fill(0);
    for (let c = 0; c < 4; ++c)
        for (let r = 0; r < 4; ++r) {
            let s = 0;
            for (let k = 0; k < 4; ++k)
                s += a[k * 4 + r] * b[c * 4 + k];
            o[c * 4 + r] = s;
        }
    return o;
}
const translation = (x, y, z) => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1];
const scaling = (x, y, z) => [x, 0, 0, 0, 0, y, 0, 0, 0, 0, z, 0, 0, 0, 0, 1];
function rotation(axis, deg) {
    const a = (deg * Math.PI) / 180, c = Math.cos(a), s = Math.sin(a);
    if (axis === 0)
        return [1, 0, 0, 0, 0, c, s, 0, 0, -s, c, 0, 0, 0, 0, 1];
    if (axis === 1)
        return [c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, 0, 0, 0, 1];
    return [c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1];
}
function quaternion(x, y, z, w) {
    return [1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0,
            2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0,
            2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0, 0, 0, 0, 1];
}
const point = (m, x, y, z) => [m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13], m[2] * x + m[6] * y + m[10] * z + m[14]];
function direction(m, x, y, z) {
    const v = [m[0] * x + m[4] * y + m[8] * z, m[1] * x + m[5] * y + m[9] * z, m[2] * x + m[6] * y + m[10] * z];
    const l = Math.hypot(v[0], v[1], v[2]) || 1;
    return [v[0] / l, v[1] / l, v[2] / l];
}

// --- El modelo ----------------------------------------------------------------------------------

class Builder {
    constructor() {
        this.pos = [];
        this.nor = [];
        this.uv = [];
        this.mat = [];
        this.materials = [];
        this.warnings = [];
    }
    // Un vértice: { p: [x,y,z], n: [x,y,z] | null, t: [u,v] | null } (v de arriba abajo).
    triangle(a, b, c, material) {
        for (const v of [a, b, c]) {
            this.pos.push(v.p[0], v.p[1], v.p[2]);
            if (v.n)
                this.nor.push(v.n[0], v.n[1], v.n[2]);
            else
                this.nor.push(0, 0, 0);
            this.uv.push(v.t ? v.t[0] : 0, v.t ? v.t[1] : 0);
        }
        this.mat.push(material);
    }
    finish(name) {
        const positions = new Float32Array(this.pos);
        let lo = [Infinity, Infinity, Infinity], hi = [-Infinity, -Infinity, -Infinity];
        for (let i = 0; i < positions.length; i += 3)
            for (let k = 0; k < 3; ++k) {
                lo[k] = Math.min(lo[k], positions[i + k]);
                hi[k] = Math.max(hi[k], positions[i + k]);
            }
        const center = [0, 1, 2].map((k) => (lo[k] + hi[k]) / 2);
        let r = 0;
        for (let i = 0; i < positions.length; i += 3)
            r = Math.max(r, (positions[i] - center[0]) ** 2 + (positions[i + 1] - center[1]) ** 2 + (positions[i + 2] - center[2]) ** 2);
        return { name, positions, normals: new Float32Array(this.nor), uvs: new Float32Array(this.uv), materialOf: Int32Array.from(this.mat),
                 materials: this.materials, center, radius: r > 0 ? Math.sqrt(r) : 1, warnings: [...new Set(this.warnings)] };
    }
}

// Una imagen (textura) como { width, height, data }; null si no se puede leer.
async function decodeTexture(bytes, name = "texture.png") {
    if (!bytes?.length)
        return null;
    let canvas = null;
    try {
        const bmp = await createImageBitmap(new Blob([bytes]));
        canvas = new OffscreenCanvas(bmp.width, bmp.height);
        canvas.getContext("2d").drawImage(bmp, 0, 0);
        bmp.close?.();
    } catch {
        // TGA, DDS...: con los lectores de Kaint.
        try {
            const { openFile } = await import("./ImageIO.js");
            const doc = await openFile(new File([bytes], name));
            canvas = doc.flattened();
        } catch {
            return null;
        }
    }
    let w = canvas.width, h = canvas.height;
    if (w > 4096 || h > 4096) {
        const k = 4096 / Math.max(w, h);
        const small = new OffscreenCanvas(Math.max(1, Math.round(w * k)), Math.max(1, Math.round(h * k)));
        small.getContext("2d").drawImage(canvas, 0, 0, small.width, small.height);
        canvas = small;
        w = small.width;
        h = small.height;
    }
    const img = canvas.getContext("2d").getImageData(0, 0, w, h);
    return { width: w, height: h, data: img.data };
}

async function fetchCompanion(companion, name) {
    if (!companion || !name)
        return null;
    let n = String(name).replace(/\\/g, "/").replace(/^\.\//, "");
    let data = await companion(n);
    if (!data && n.includes("%")) {
        try {
            data = await companion(decodeURIComponent(n));
        } catch {
            // Mal codificado.
        }
    }
    return data;
}

const text = (bytes) => new TextDecoder().decode(bytes);
const lines = (s) => s.split(/\r?\n/);

// --- OBJ y MTL ----------------------------------------------------------------------------------

const MtlOptions = { "-s": 3, "-o": 3, "-t": 3, "-mm": 2, "-bm": 1, "-clamp": 1, "-blendu": 1, "-blendv": 1, "-texres": 1, "-imfchan": 1,
                     "-boost": 1, "-cc": 1, "-type": 1 };

async function parseMtl(bytes, b, index, companion) {
    let cur = null;
    for (const raw of lines(text(bytes))) {
        const line = raw.trim();
        if (!line || line[0] === "#")
            continue;
        const words = line.split(/\s+/);
        const key = words[0];
        if (key === "newmtl") {
            const name = line.slice(6).trim();
            if (!index.has(name)) {
                index.set(name, b.materials.length);
                b.materials.push({ name, color: [1, 1, 1, 1], texture: null });
            }
            cur = b.materials[index.get(name)];
        } else if (!cur) {
            continue;
        } else if (key === "Kd") {
            cur.color = [+words[1] || 0, +words[2] || 0, +words[3] || 0, cur.color[3]].map((v) => Math.min(1, Math.max(0, v)));
        } else if (key === "d") {
            cur.color[3] = Math.min(1, Math.max(0, +words[1]));
        } else if (key === "Tr") {
            cur.color[3] = Math.min(1, Math.max(0, 1 - words[1]));
        } else if (key === "map_Kd" || (key === "map_Ka" && !cur.texture)) {
            let i = 1;
            while (i < words.length && words[i].startsWith("-"))
                i += 1 + (MtlOptions[words[i]] || 0);
            const file = words.slice(i).join(" ");
            const tex = await decodeTexture(await fetchCompanion(companion, file), file);
            if (tex)
                cur.texture = tex;
            else if (file)
                b.warnings.push(tr("No se encontró la textura «%1».", file));
        }
    }
}

async function loadObj(bytes, companion) {
    const b = new Builder();
    const P = [], T = [], N = [], index = new Map();
    let cur = -1;
    const at = (s, count) => {
        if (!s)
            return -1;
        const n = parseInt(s, 10);
        const k = n < 0 ? count + n : n - 1;
        return k >= 0 && k < count ? k : -1;
    };
    for (const raw of lines(text(bytes))) {
        const line = raw.trim();
        if (!line || line[0] === "#")
            continue;
        const w = line.split(/\s+/);
        switch (w[0]) {
        case "v": P.push([+w[1] || 0, +w[2] || 0, +w[3] || 0]); break;
        case "vt": T.push([+w[1] || 0, 1 - (+w[2] || 0)]); break;
        case "vn": N.push([+w[1] || 0, +w[2] || 0, +w[3] || 0]); break;
        case "f": {
            const poly = [];
            for (let i = 1; i < w.length; ++i) {
                const parts = w[i].split("/");
                const pi = at(parts[0], P.length);
                if (pi < 0)
                    continue;
                const ti = at(parts[1], T.length), ni = at(parts[2], N.length);
                poly.push({ p: P[pi], t: ti >= 0 ? T[ti] : null, n: ni >= 0 ? N[ni] : null });
            }
            for (let i = 2; i < poly.length; ++i)
                b.triangle(poly[0], poly[i - 1], poly[i], cur);
            break;
        }
        case "usemtl": {
            const name = line.slice(6).trim();
            if (!index.has(name)) {
                index.set(name, b.materials.length);
                b.materials.push({ name, color: [1, 1, 1, 1], texture: null });
            }
            cur = index.get(name);
            break;
        }
        case "mtllib": {
            const file = line.slice(6).trim();
            const mtl = await fetchCompanion(companion, file);
            if (mtl)
                await parseMtl(mtl, b, index, companion);
            else
                b.warnings.push(tr("No se encontró «%1» (los materiales): ábrelo junto con el modelo.", file));
            break;
        }
        }
    }
    return b;
}

// --- glTF y GLB ---------------------------------------------------------------------------------

async function loadGltf(bytes, companion) {
    let json = bytes, bin = null;
    const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    if (bytes.length >= 12 && dv.getUint32(0, true) === 0x46546C67) {
        let pos = 12;
        json = null;
        while (pos + 8 <= bytes.length) {
            const len = dv.getUint32(pos, true), type = dv.getUint32(pos + 4, true);
            if (pos + 8 + len > bytes.length)
                break;
            if (type === 0x4E4F534A)
                json = bytes.subarray(pos + 8, pos + 8 + len);
            else if (type === 0x004E4942 && !bin)
                bin = bytes.subarray(pos + 8, pos + 8 + len);
            pos += 8 + ((len + 3) & ~3);
        }
        if (!json)
            throw new Error(tr("El archivo GLB está incompleto."));
    }
    let root;
    try {
        root = JSON.parse(text(json));
    } catch (e) {
        throw new Error(tr("El glTF no es válido (%1).", e.message));
    }
    const b = new Builder();
    const dataUri = (uri) => Uint8Array.from(atob(uri.slice(uri.indexOf(",") + 1)), (c) => c.charCodeAt(0));
    const buffers = [];
    for (const buf of root.buffers || []) {
        let data = null;
        if (!buf.uri)
            data = bin;
        else if (buf.uri.startsWith("data:"))
            data = dataUri(buf.uri);
        else if (!(data = await fetchCompanion(companion, buf.uri)))
            b.warnings.push(tr("No se encontró «%1» (los datos del modelo): ábrelo junto con el modelo.", buf.uri));
        buffers.push(data);
    }
    const view = (i) => {
        const v = root.bufferViews?.[i];
        const buf = v && buffers[v.buffer];
        if (!buf)
            return null;
        return buf.subarray(v.byteOffset || 0, (v.byteOffset || 0) + v.byteLength);
    };
    const kinds = { SCALAR: 1, VEC2: 2, VEC3: 3, VEC4: 4, MAT4: 16 };
    const sizes = { 5120: 1, 5121: 1, 5122: 2, 5123: 2, 5125: 4, 5126: 4 };
    // Los valores de un accesor, como números (los enteros normalizados, de 0 a 1).
    const read = (i) => {
        const a = root.accessors?.[i];
        if (!a)
            return null;
        const n = kinds[a.type] || 0, size = sizes[a.componentType] || 4, count = a.count || 0;
        const out = new Float32Array(count * n);
        if (a.bufferView === undefined)
            return { n, data: out };
        const v = root.bufferViews[a.bufferView], buf = buffers[v?.buffer];
        if (!buf)
            return null;
        const base = (v.byteOffset || 0) + (a.byteOffset || 0), stride = Math.max(v.byteStride || 0, size * n);
        if (count && base + stride * (count - 1) + size * n > buf.length)
            return null;
        const d = new DataView(buf.buffer, buf.byteOffset, buf.byteLength), norm = !!a.normalized;
        for (let k = 0; k < count; ++k)
            for (let c = 0; c < n; ++c) {
                const p = base + k * stride + c * size;
                let f;
                switch (a.componentType) {
                case 5120: f = norm ? Math.max(-1, d.getInt8(p) / 127) : d.getInt8(p); break;
                case 5121: f = norm ? d.getUint8(p) / 255 : d.getUint8(p); break;
                case 5122: f = norm ? Math.max(-1, d.getInt16(p, true) / 32767) : d.getInt16(p, true); break;
                case 5123: f = norm ? d.getUint16(p, true) / 65535 : d.getUint16(p, true); break;
                case 5125: f = d.getUint32(p, true); break;
                default: f = d.getFloat32(p, true);
                }
                out[k * n + c] = f;
            }
        return { n, data: out };
    };
    const images = new Map();
    const image = async (texIndex) => {
        const src = root.textures?.[texIndex]?.source;
        if (src === undefined)
            return null;
        if (images.has(src))
            return images.get(src);
        const im = root.images?.[src] || {};
        let data = null;
        if (im.bufferView !== undefined)
            data = view(im.bufferView);
        else if (im.uri?.startsWith("data:"))
            data = dataUri(im.uri);
        else if (im.uri)
            data = await fetchCompanion(companion, im.uri);
        const tex = await decodeTexture(data, im.uri || "texture.png");
        if (!tex && im.uri && !im.uri.startsWith("data:"))
            b.warnings.push(tr("No se encontró la textura «%1».", im.uri));
        images.set(src, tex);
        return tex;
    };
    const materials = new Map();
    const material = async (i) => {
        if (i === undefined || i < 0)
            return -1;
        if (materials.has(i))
            return materials.get(i);
        const m = root.materials?.[i] || {};
        const pbr = m.pbrMetallicRoughness || {};
        let f = pbr.baseColorFactor || [1, 1, 1, 1];
        let tex = pbr.baseColorTexture?.index;
        if (tex === undefined)
            tex = m.extensions?.KHR_materials_pbrSpecularGlossiness?.diffuseTexture?.index;
        if (tex === undefined && m.emissiveTexture?.index !== undefined) {
            // Sin textura de color, la emisiva (escaneos y modelos «sin luz»), con su factor (Scene3D.cpp).
            tex = m.emissiveTexture.index;
            const e = m.emissiveFactor || [1, 1, 1];
            f = [f[0] * e[0], f[1] * e[1], f[2] * e[2], f[3]];
        }
        const k = b.materials.length;
        b.materials.push({ name: m.name || "", color: f.map((v) => Math.min(1, Math.max(0, v))), texture: tex !== undefined ? await image(tex) : null });
        materials.set(i, k);
        return k;
    };
    const mesh = async (i, world) => {
        for (const p of root.meshes?.[i]?.primitives || []) {
            const mode = p.mode ?? 4;
            if (mode < 4 || mode > 6 || p.attributes?.POSITION === undefined)
                continue;
            const pos = read(p.attributes.POSITION);
            if (!pos || pos.n < 3)
                continue;
            const nor = p.attributes.NORMAL !== undefined ? read(p.attributes.NORMAL) : null;
            const uv = p.attributes.TEXCOORD_0 !== undefined ? read(p.attributes.TEXCOORD_0) : null;
            const count = pos.data.length / pos.n;
            let idx;
            if (p.indices !== undefined) {
                const r = read(p.indices);
                idx = r ? r.data : [];
            } else {
                idx = Array.from({ length: count }, (_, k) => k);
            }
            const mat = await material(p.material);
            const vert = (k) => {
                if (k >= count)
                    return { p: [0, 0, 0] };
                const P = pos.data, o = k * pos.n;
                const v = { p: point(world, P[o], P[o + 1], P[o + 2]), n: null, t: null };
                if (nor && nor.n >= 3)
                    v.n = direction(world, nor.data[k * nor.n], nor.data[k * nor.n + 1], nor.data[k * nor.n + 2]);
                if (uv && uv.n >= 2)
                    v.t = [uv.data[k * uv.n], uv.data[k * uv.n + 1]];
                return v;
            };
            if (mode === 4) {
                for (let k = 0; k + 2 < idx.length; k += 3)
                    b.triangle(vert(idx[k]), vert(idx[k + 1]), vert(idx[k + 2]), mat);
            } else if (mode === 5) {
                for (let k = 0; k + 2 < idx.length; ++k)
                    k % 2 ? b.triangle(vert(idx[k + 1]), vert(idx[k]), vert(idx[k + 2]), mat) : b.triangle(vert(idx[k]), vert(idx[k + 1]), vert(idx[k + 2]), mat);
            } else {
                for (let k = 1; k + 1 < idx.length; ++k)
                    b.triangle(vert(idx[0]), vert(idx[k]), vert(idx[k + 1]), mat);
            }
        }
    };
    const node = async (i, parent, depth) => {
        const n = root.nodes?.[i];
        if (!n || depth > 64)
            return;
        let local;
        if (n.matrix?.length === 16) {
            local = n.matrix.slice();
        } else {
            local = identity();
            if (n.translation)
                local = mul(local, translation(...n.translation));
            if (n.rotation)
                local = mul(local, quaternion(...n.rotation));
            if (n.scale)
                local = mul(local, scaling(...n.scale));
        }
        const world = mul(parent, local);
        if (n.mesh !== undefined)
            await mesh(n.mesh, world);
        for (const c of n.children || [])
            await node(c, world, depth + 1);
    };
    let roots = root.scenes?.[Math.min(root.scene || 0, (root.scenes?.length || 1) - 1)]?.nodes;
    if (!roots?.length) {
        const children = new Set((root.nodes || []).flatMap((n) => n.children || []));
        roots = (root.nodes || []).map((_, i) => i).filter((i) => !children.has(i));
    }
    for (const r of roots)
        await node(r, identity(), 0);
    if (!root.nodes?.length)
        for (let i = 0; i < (root.meshes?.length || 0); ++i)
            await mesh(i, identity());
    return b;
}

// --- FBX ----------------------------------------------------------------------------------------

// Nodo: { name, props: [{ type, value | array | text }], children }.
function parseFbxBinary(bytes) {
    const d = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const version = d.getUint32(23, true), wide = version >= 7500;
    const pending = [];
    const u = (pos) => (wide ? Number(d.getBigUint64(pos, true)) : d.getUint32(pos, true));
    const word = wide ? 8 : 4;
    let pos = 27;
    const prop = () => {
        const type = String.fromCharCode(bytes[pos++]);
        switch (type) {
        case "Y": pos += 2; return { type, value: d.getInt16(pos - 2, true) };
        case "C": pos += 1; return { type, value: bytes[pos - 1] };
        case "I": pos += 4; return { type, value: d.getInt32(pos - 4, true) };
        case "F": pos += 4; return { type, value: d.getFloat32(pos - 4, true) };
        case "D": pos += 8; return { type, value: d.getFloat64(pos - 8, true) };
        case "L": {
            // (Los identificadores no caben en un Number: la clave, como texto.)
            const big = d.getBigInt64(pos, true);
            pos += 8;
            return { type, value: Number(big), key: big.toString() };
        }
        case "S":
        case "R": {
            const len = d.getUint32(pos, true);
            pos += 4;
            const raw = bytes.subarray(pos, pos + len);
            pos += len;
            return { type, raw, text: type === "S" ? new TextDecoder().decode(raw) : "" };
        }
        case "f": case "d": case "l": case "i": case "b": {
            const count = d.getUint32(pos, true), encoding = d.getUint32(pos + 4, true), length = d.getUint32(pos + 8, true);
            pos += 12;
            const p = { type, count, encoding, raw: bytes.subarray(pos, pos + length), array: null };
            pos += length;
            pending.push(p);
            return p;
        }
        default:
            throw new Error(tr("No es un archivo FBX que Kaint entienda."));
        }
    };
    const node = (depth) => {
        const end = u(pos), count = u(pos + word);
        pos += word * 3;
        const nameLen = bytes[pos++];
        if (end === 0)
            return null;
        if (end > bytes.length || depth > 64)
            throw new Error(tr("No es un archivo FBX que Kaint entienda."));
        const name = new TextDecoder().decode(bytes.subarray(pos, pos + nameLen));
        pos += nameLen;
        const n = { name, props: [], children: [] };
        for (let k = 0; k < count; ++k)
            n.props.push(prop());
        while (pos < end) {
            const c = node(depth + 1);
            if (!c)
                break;
            n.children.push(c);
        }
        pos = end;
        return n;
    };
    const top = [];
    while (pos + word * 3 + 1 <= bytes.length) {
        const n = node(0);
        if (!n)
            break;
        top.push(n);
    }
    return { top, pending };
}

async function decodeFbxArrays(pending) {
    for (const p of pending) {
        const elem = p.type === "d" || p.type === "l" ? 8 : p.type === "b" ? 1 : 4;
        let raw = p.raw;
        if (p.encoding === 1) {
            try {
                raw = await zlibDecompress(raw);
            } catch {
                raw = new Uint8Array(0);
            }
        }
        const d = new DataView(raw.buffer, raw.byteOffset, raw.byteLength);
        const n = Math.min(p.count, Math.floor(raw.length / elem));
        const out = new Float64Array(n);
        for (let k = 0; k < n; ++k) {
            const o = k * elem;
            out[k] = p.type === "f" ? d.getFloat32(o, true) : p.type === "d" ? d.getFloat64(o, true) : p.type === "l" ? Number(d.getBigInt64(o, true))
                : p.type === "i" ? d.getInt32(o, true) : raw[o];
        }
        p.array = out;
    }
}

// El FBX de texto (7.x y 6.x): «Nombre: valor, valor, ... { hijos }»; los arrays, «*N { a: ... }».
function parseFbxAscii(s) {
    let p = 0;
    const e = s.length;
    const space = (lines) => {
        while (p < e) {
            const c = s[p];
            if (c === " " || c === "\t" || c === "\r" || (lines && c === "\n"))
                ++p;
            else if (c === ";" && lines)
                while (p < e && s[p] !== "\n") ++p;
            else
                break;
        }
    };
    const ident = (c) => /[A-Za-z0-9_|\-.]/.test(c);
    const arrays = new Set(["Vertices", "PolygonVertexIndex", "Normals", "UV", "UVIndex", "NormalsIndex", "Materials"]);
    const nodes = (out, nested, depth) => {
        while (p < e) {
            space(true);
            if (p >= e)
                return;
            if (s[p] === "}") {
                ++p;
                if (nested)
                    return;
                continue;
            }
            const start = p;
            while (p < e && ident(s[p]))
                ++p;
            if (p >= e || s[p] !== ":" || p === start) {
                while (p < e && s[p] !== "\n")
                    ++p;
                continue;
            }
            const n = { name: s.slice(start, p), props: [], children: [] };
            ++p;
            for (;;) {
                space(false);
                if (p >= e || s[p] === "\n" || s[p] === ";")
                    break;
                if (s[p] === ",") {
                    ++p;
                    space(true);
                    continue;
                }
                if (s[p] === "{") {
                    ++p;
                    if (depth < 64)
                        nodes(n.children, true, depth + 1);
                    break;
                }
                if (s[p] === "*") {
                    ++p;
                    while (p < e && /[0-9]/.test(s[p]))
                        ++p;
                    space(true);
                    if (s[p] === "{")
                        ++p;
                    space(true);
                    while (p < e && ident(s[p]))
                        ++p;
                    if (s[p] === ":")
                        ++p;
                    const close = s.indexOf("}", p);
                    const body = s.slice(p, close < 0 ? e : close);
                    p = close < 0 ? e : close + 1;
                    n.props.push({ type: "d", array: Float64Array.from(body.split(",").map((v) => v.trim()).filter(Boolean).map(Number)) });
                } else if (s[p] === '"') {
                    const close = s.indexOf('"', p + 1);
                    n.props.push({ type: "S", text: s.slice(p + 1, close < 0 ? e : close) });
                    p = close < 0 ? e : close + 1;
                } else {
                    const start2 = p;
                    while (p < e && !",\n{\r \t".includes(s[p]))
                        ++p;
                    const w = s.slice(start2, p), v = Number(w);
                    n.props.push(w !== "" && !Number.isNaN(v) ? { type: "D", value: v } : { type: "S", text: w });
                }
            }
            // Arrays de 6.x («Vertices: 1,2,3,...» en varias líneas).
            if (arrays.has(n.name) && n.props.length && n.props.every((q) => q.type === "D"))
                n.props = [{ type: "d", array: Float64Array.from(n.props.map((q) => q.value)) }];
            out.push(n);
        }
    };
    const top = [];
    nodes(top, false, 0);
    return top;
}

const child = (n, name) => n?.children.find((c) => c.name === name);
const arrayOf = (n, name) => child(n, name)?.props[0]?.array || null;
const textOf = (n, name) => {
    const q = child(n, name)?.props[0];
    return q ? q.text ?? "" : "";
};
const keyOf = (q) => (q.type === "S" || q.type === "R" ? q.text : q.key ?? String(q.value));
const isNumber = (q) => "YCIFDL".includes(q.type);

function fbxProperties(n) {
    const out = new Map();
    for (const list of ["Properties70", "Properties60"])
        for (const q of child(n, list)?.children || [])
            if (q.props.length)
                out.set(q.props[0].text, q.props.filter(isNumber).map((v) => v.value));
    return out;
}

function fbxRotation(r) {
    let m = identity();
    if (r?.length >= 3) {
        m = mul(m, rotation(2, r[2]));
        m = mul(m, rotation(1, r[1]));
        m = mul(m, rotation(0, r[0]));
    }
    return m;
}

async function loadFbx(bytes, companion) {
    let top;
    const head = text(bytes.subarray(0, 20));
    if (head.startsWith("Kaydara FBX Binary")) {
        const parsed = parseFbxBinary(bytes);
        await decodeFbxArrays(parsed.pending);
        top = parsed.top;
    } else {
        top = parseFbxAscii(text(bytes));
    }
    const objects = top.find((n) => n.name === "Objects");
    if (!objects)
        throw new Error(tr("No es un archivo FBX que Kaint entienda."));
    const connections = top.find((n) => n.name === "Connections");
    const settings = top.find((n) => n.name === "GlobalSettings");
    const byId = new Map();
    for (const o of objects.children)
        if (o.props.length)
            byId.set(keyOf(o.props[0]), o);
    const links = (connections?.children || []).filter((c) => c.props.length >= 3).map((c) => [keyOf(c.props[1]), keyOf(c.props[2])]);
    const parentsOf = (id, kind) => links.filter(([c, p]) => c === id && byId.get(p)?.name === kind).map(([, p]) => p);
    const childrenOf = (id, kind) => links.filter(([c, p]) => p === id && byId.get(c)?.name === kind).map(([c]) => c);
    const world = (id, depth = 0) => {
        const n = byId.get(id);
        if (!n || depth > 64)
            return identity();
        const props = fbxProperties(n);
        let m = identity();
        const t = props.get("Lcl Translation"), sc = props.get("Lcl Scaling");
        if (t?.length >= 3)
            m = mul(m, translation(t[0], t[1], t[2]));
        m = mul(m, fbxRotation(props.get("PreRotation")));
        m = mul(m, fbxRotation(props.get("Lcl Rotation")));
        if (sc?.length >= 3)
            m = mul(m, scaling(sc[0], sc[1], sc[2]));
        const parents = parentsOf(id, "Model");
        return parents.length ? mul(world(parents[0], depth + 1), m) : m;
    };
    const b = new Builder();
    const materials = new Map();
    const material = async (id) => {
        if (materials.has(id))
            return materials.get(id);
        const n = byId.get(id);
        const mat = { name: "", color: [1, 1, 1, 1], texture: null };
        if (n) {
            mat.name = (n.props[1]?.text || "").split("\u0000")[0];
            const props = fbxProperties(n);
            const c = props.get("DiffuseColor")?.length >= 3 ? props.get("DiffuseColor") : props.get("Diffuse");
            if (c?.length >= 3)
                mat.color = [c[0], c[1], c[2], 1].map((v) => Math.min(1, Math.max(0, v)));
            const op = props.get("Opacity");
            if (op?.length && op[0] > 0)
                mat.color[3] = Math.min(1, op[0]);
            for (const tex of childrenOf(id, "Texture")) {
                const t = byId.get(tex);
                let data = null;
                for (const video of childrenOf(tex, "Video")) {
                    const content = child(byId.get(video), "Content")?.props[0];
                    if (!data && content?.raw?.length)
                        data = content.raw;
                }
                let file = textOf(t, "RelativeFilename");
                if (!data && file)
                    data = await fetchCompanion(companion, file);
                if (!data) {
                    const full = textOf(t, "FileName");
                    data = await fetchCompanion(companion, full);
                    file ||= full;
                }
                mat.texture = await decodeTexture(data, file || "texture.png");
                if (mat.texture)
                    break;
                if (file)
                    b.warnings.push(tr("No se encontró la textura «%1».", file.split(/[\\/]/).pop()));
            }
        }
        const k = b.materials.length;
        b.materials.push(mat);
        materials.set(id, k);
        return k;
    };
    const addMesh = async (g, modelId, m) => {
        const verts = arrayOf(g, "Vertices"), poly = arrayOf(g, "PolygonVertexIndex");
        if (!verts || !poly || verts.length < 9)
            return;
        let geo = m;
        const owner = byId.get(modelId);
        if (owner) {
            const props = fbxProperties(owner);
            const gt = props.get("GeometricTranslation"), gs = props.get("GeometricScaling");
            if (gt?.length >= 3)
                geo = mul(geo, translation(gt[0], gt[1], gt[2]));
            geo = mul(geo, fbxRotation(props.get("GeometricRotation")));
            if (gs?.length >= 3)
                geo = mul(geo, scaling(gs[0], gs[1], gs[2]));
        }
        const element = (layer, dataName, indexName) => {
            const n = child(g, layer);
            if (!n)
                return null;
            const ref = textOf(n, "ReferenceInformationType");
            return { data: arrayOf(n, dataName), index: arrayOf(n, indexName), mapping: textOf(n, "MappingInformationType"),
                     indexed: ref === "IndexToDirect" || ref === "Index" };
        };
        const normals = element("LayerElementNormal", "Normals", "NormalsIndex");
        const uvs = element("LayerElementUV", "UV", "UVIndex");
        const mats = element("LayerElementMaterial", "Materials", "MaterialsIndex");
        const local = [];
        for (const mid of childrenOf(modelId, "Material"))
            local.push(await material(mid));
        const pick = (el, corner, vertex, polygon, comps) => {
            if (!el?.data)
                return null;
            let k = el.mapping === "ByPolygonVertex" ? corner : el.mapping === "ByPolygon" ? polygon : el.mapping === "AllSame" ? 0 : vertex;
            if (el.indexed && el.index) {
                if (k < 0 || k >= el.index.length)
                    return null;
                k = el.index[k];
            }
            if (k < 0 || (k + 1) * comps > el.data.length)
                return null;
            return Array.from(el.data.subarray(k * comps, k * comps + comps));
        };
        const vcount = verts.length / 3;
        let face = [], polygon = 0;
        for (let corner = 0; corner < poly.length; ++corner) {
            const raw = poly[corner], last = raw < 0, v = last ? -raw - 1 : raw;
            if (v >= 0 && v < vcount) {
                const n = pick(normals, corner, v, polygon, 3), t = pick(uvs, corner, v, polygon, 2);
                face.push({ p: point(geo, verts[v * 3], verts[v * 3 + 1], verts[v * 3 + 2]), n: n ? direction(geo, n[0], n[1], n[2]) : null,
                            t: t ? [t[0], 1 - t[1]] : null });
            }
            if (last) {
                const mi = pick(mats, corner, v, polygon, 1);
                const mat = mi && mi[0] >= 0 && mi[0] < local.length ? local[mi[0]] : local.length ? local[0] : -1;
                for (let k = 2; k < face.length; ++k)
                    b.triangle(face[0], face[k - 1], face[k], mat);
                face = [];
                ++polygon;
            }
        }
    };
    let up = identity();
    if (settings) {
        const props = fbxProperties(settings);
        const axis = props.get("UpAxis"), sign = props.get("UpAxisSign");
        if (axis?.length && axis[0] === 2)
            up = rotation(0, -90 * (!sign?.length || sign[0] >= 0 ? 1 : -1));
        else if (axis?.length && axis[0] === 0)
            up = rotation(2, 90);
    }
    for (const o of objects.children) {
        if (!o.props.length)
            continue;
        const id = keyOf(o.props[0]);
        if (o.name === "Geometry") {
            const owners = parentsOf(id, "Model");
            if (!owners.length)
                await addMesh(o, "", up);
            for (const owner of owners)
                await addMesh(o, owner, mul(up, world(owner)));
        } else if (o.name === "Model" && child(o, "Vertices")) {
            await addMesh(o, id, mul(up, world(id)));
        }
    }
    return b;
}

// El modelo de un archivo ('companion(nombre)': los archivos que lo acompañan).
export async function loadModel(bytes, fileName, companion) {
    const ext = String(fileName).split(".").pop().toLowerCase();
    if (ext === "mtl")
        throw new Error(tr("Un .mtl solo tiene los materiales: abre el .obj (con el .mtl a su lado o junto con él)."));
    let b;
    if (ext === "glb" || ext === "gltf")
        b = await loadGltf(bytes, companion);
    else if (ext === "fbx")
        b = await loadFbx(bytes, companion);
    else if (ext === "obj")
        b = await loadObj(bytes, companion);
    else
        throw new Error(tr("Kaint no abre modelos .%1.", ext));
    if (!b.mat.length)
        throw new Error(tr("El archivo no tiene ninguna malla que dibujar."));
    return b.finish(String(fileName).replace(/\.[^.]+$/, ""));
}

// --- Dibujar ------------------------------------------------------------------------------------

function sample(tex, u, v, smooth, out) {
    const w = tex.width, h = tex.height, d = tex.data;
    u -= Math.floor(u);
    v -= Math.floor(v);
    if (!smooth) {
        const o = (Math.min(h - 1, (v * h) | 0) * w + Math.min(w - 1, (u * w) | 0)) * 4;
        out[0] = d[o]; out[1] = d[o + 1]; out[2] = d[o + 2]; out[3] = d[o + 3];
        return;
    }
    const fx = u * w - 0.5, fy = v * h - 0.5, x0 = Math.floor(fx), y0 = Math.floor(fy), ax = fx - x0, ay = fy - y0;
    const xa = ((x0 % w) + w) % w, xb = (((x0 + 1) % w) + w) % w, ya = ((y0 % h) + h) % h, yb = (((y0 + 1) % h) + h) % h;
    const o00 = (ya * w + xa) * 4, o10 = (ya * w + xb) * 4, o01 = (yb * w + xa) * 4, o11 = (yb * w + xb) * 4;
    for (let c = 0; c < 4; ++c) {
        const top = d[o00 + c] * (1 - ax) + d[o10 + c] * ax, bottom = d[o01 + c] * (1 - ax) + d[o11 + c] * ax;
        out[c] = top * (1 - ay) + bottom * ay;
    }
}

function hexColor(s) {
    const m = /^#?([0-9a-f]{6})$/i.exec(s || "");
    const n = m ? parseInt(m[1], 16) : 0xffffff;
    return [((n >> 16) & 255) / 255, ((n >> 8) & 255) / 255, (n & 255) / 255];
}

// La escena en un ImageData de w × h (fondo transparente). 'fast': sin suavizar los bordes.
export function renderScene(scene, width, height, fast = false) {
    const model = scene?.model;
    const out = new ImageData(Math.max(1, width), Math.max(1, height));
    if (!model || !model.materialOf.length)
        return out;
    const ss = !fast && width * height <= 2_600_000 ? 2 : 1;
    const W = width * ss, H = height * ss;
    const view = { ...defaultView(), ...scene.view };
    const fit = (0.4 * Math.min(W, H)) / Math.max(1e-6, model.radius) * Math.max(0.01, view.scale);
    let rot = identity();
    rot = mul(rot, rotation(2, view.roll));
    rot = mul(rot, rotation(0, view.pitch));
    rot = mul(rot, rotation(1, view.yaw));
    const camera = 3 * model.radius * fit;
    const cx = W / 2 + view.x * ss, cy = H / 2 + view.y * ss;
    const ly = (view.lightYaw * Math.PI) / 180, lp = (view.lightPitch * Math.PI) / 180;
    const L = [Math.cos(lp) * Math.sin(ly), Math.sin(lp), Math.cos(lp) * Math.cos(ly)];
    const lc = hexColor(view.lightColor).map((c) => c * view.lightIntensity);
    const ambient = Math.min(1, Math.max(0, view.ambient));
    const P = model.positions, N = model.normals, T = model.uvs, [mx, my, mz] = model.center;
    const mats = model.materials.map((m) => {
        const tex = scene.texture || m.texture || null;
        const tinted = !scene.texture;
        return { tex, r: tinted ? m.color[0] : 1, g: tinted ? m.color[1] : 1, b: tinted ? m.color[2] : 1, a: m.color[3] ?? 1 };
    });
    const plain = { tex: scene.texture || null, r: 0.85, g: 0.85, b: 0.85, a: 1 };
    const color = new Float32Array(W * H * 3);
    const alpha = new Uint8Array(W * H);
    const zbuf = new Float32Array(W * H).fill(-Infinity);
    const sx = [0, 0, 0], sy = [0, 0, 0], depth = [0, 0, 0], invw = [0, 0, 0], su = [0, 0, 0], sv = [0, 0, 0];
    const shade = [[0, 0, 0], [0, 0, 0], [0, 0, 0]], px = [[0, 0, 0], [0, 0, 0], [0, 0, 0]], texel = [0, 0, 0, 0];
    const tris = model.materialOf.length;
    for (let t = 0; t < tris; ++t) {
        let behind = false;
        for (let k = 0; k < 3; ++k) {
            const o = (t * 3 + k) * 3;
            const x = P[o] - mx, y = P[o + 1] - my, z = P[o + 2] - mz;
            const vx = (rot[0] * x + rot[4] * y + rot[8] * z) * fit, vy = (rot[1] * x + rot[5] * y + rot[9] * z) * fit,
                  vz = (rot[2] * x + rot[6] * y + rot[10] * z) * fit;
            px[k][0] = vx; px[k][1] = vy; px[k][2] = vz;
            let w = 1;
            if (view.perspective) {
                const zc = camera - vz;
                if (zc <= camera * 0.05)
                    behind = true;
                w = camera / Math.max(zc, 1e-3);
            }
            sx[k] = cx + vx * w;
            sy[k] = cy - vy * w;
            invw[k] = view.perspective ? w / camera : 1;
            depth[k] = view.perspective ? invw[k] : vz;
            const to = (t * 3 + k) * 2;
            su[k] = T[to] * invw[k];
            sv[k] = T[to + 1] * invw[k];
        }
        if (behind)
            continue;
        const ax = px[1][0] - px[0][0], ay = px[1][1] - px[0][1], az = px[1][2] - px[0][2];
        const bx = px[2][0] - px[0][0], by = px[2][1] - px[0][1], bz = px[2][2] - px[0][2];
        let fx = ay * bz - az * by, fy = az * bx - ax * bz, fz = ax * by - ay * bx;
        const fl = Math.hypot(fx, fy, fz);
        if (!fl)
            continue;
        fx /= fl; fy /= fl; fz /= fl;
        if (fz < 0) {
            fx = -fx; fy = -fy; fz = -fz;
        }
        for (let k = 0; k < 3; ++k) {
            const o = (t * 3 + k) * 3;
            let nx = fx, ny = fy, nz = fz;
            if (N[o] || N[o + 1] || N[o + 2]) {
                const x = N[o], y = N[o + 1], z = N[o + 2];
                nx = rot[0] * x + rot[4] * y + rot[8] * z;
                ny = rot[1] * x + rot[5] * y + rot[9] * z;
                nz = rot[2] * x + rot[6] * y + rot[10] * z;
                const l = Math.hypot(nx, ny, nz) || 1;
                nx /= l; ny /= l; nz /= l;
                if (nx * fx + ny * fy + nz * fz < 0) {
                    nx = -nx; ny = -ny; nz = -nz;
                }
            }
            const dd = Math.max(0, nx * L[0] + ny * L[1] + nz * L[2]);
            for (let c = 0; c < 3; ++c)
                shade[k][c] = (ambient + dd * lc[c]) * invw[k];
        }
        const mi = model.materialOf[t];
        const m = mi >= 0 && mi < mats.length ? mats[mi] : plain;
        const area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
        if (Math.abs(area) < 1e-8)
            continue;
        const inv = 1 / area;
        const x0 = Math.max(0, Math.floor(Math.min(sx[0], sx[1], sx[2]))), x1 = Math.min(W - 1, Math.ceil(Math.max(sx[0], sx[1], sx[2])));
        const y0 = Math.max(0, Math.floor(Math.min(sy[0], sy[1], sy[2]))), y1 = Math.min(H - 1, Math.ceil(Math.max(sy[0], sy[1], sy[2])));
        for (let y = y0; y <= y1; ++y) {
            const py = y + 0.5;
            for (let x = x0; x <= x1; ++x) {
                const pxx = x + 0.5;
                const w0 = ((sx[1] - pxx) * (sy[2] - py) - (sx[2] - pxx) * (sy[1] - py)) * inv;
                const w1 = ((sx[2] - pxx) * (sy[0] - py) - (sx[0] - pxx) * (sy[2] - py)) * inv;
                const w2 = 1 - w0 - w1;
                if (w0 < 0 || w1 < 0 || w2 < 0)
                    continue;
                const i = y * W + x;
                const z = w0 * depth[0] + w1 * depth[1] + w2 * depth[2];
                if (z <= zbuf[i])
                    continue;
                const iw = w0 * invw[0] + w1 * invw[1] + w2 * invw[2];
                const k = iw > 0 ? 1 / iw : 1;
                let r = m.r, g = m.g, bl = m.b, a = m.a;
                if (m.tex) {
                    sample(m.tex, (w0 * su[0] + w1 * su[1] + w2 * su[2]) * k, (w0 * sv[0] + w1 * sv[1] + w2 * sv[2]) * k, view.smooth, texel);
                    r *= texel[0] / 255; g *= texel[1] / 255; bl *= texel[2] / 255; a *= texel[3] / 255;
                }
                if (a < 0.5)
                    continue;
                zbuf[i] = z;
                color[i * 3] = r * (w0 * shade[0][0] + w1 * shade[1][0] + w2 * shade[2][0]) * k;
                color[i * 3 + 1] = g * (w0 * shade[0][1] + w1 * shade[1][1] + w2 * shade[2][1]) * k;
                color[i * 3 + 2] = bl * (w0 * shade[0][2] + w1 * shade[1][2] + w2 * shade[2][2]) * k;
                alpha[i] = 255;
            }
        }
    }
    const d = out.data;
    for (let y = 0; y < height; ++y)
        for (let x = 0; x < width; ++x) {
            let r = 0, g = 0, b = 0, a = 0;
            for (let j = 0; j < ss; ++j)
                for (let i = 0; i < ss; ++i) {
                    const s = (y * ss + j) * W + x * ss + i;
                    if (alpha[s]) {
                        r += color[s * 3]; g += color[s * 3 + 1]; b += color[s * 3 + 2]; ++a;
                    }
                }
            const o = (y * width + x) * 4;
            if (!a) {
                d[o] = d[o + 1] = d[o + 2] = 255; // el «transparente» de Kaint: blanco con alfa 0
                continue;
            }
            d[o] = Math.min(255, Math.round((r / a) * 255));
            d[o + 1] = Math.min(255, Math.round((g / a) * 255));
            d[o + 2] = Math.min(255, Math.round((b / a) * 255));
            d[o + 3] = Math.round((a * 255) / (ss * ss));
        }
    return out;
}

// Dibuja la escena de la capa en su lienzo. 'fast' (mientras se gira con el ratón): sin suavizar
// y, en imágenes grandes, a la mitad (se amplía).
export function drawScene(layer, scene = layer.scene3d, fast = false) {
    if (!scene)
        return;
    const w = layer.canvas.width, h = layer.canvas.height;
    if (fast && w * h > 1_200_000) {
        const sw = Math.max(1, Math.round(w / 2)), sh = Math.max(1, Math.round(h / 2));
        const small = new OffscreenCanvas(sw, sh);
        small.getContext("2d").putImageData(renderScene(scene, sw, sh, true), 0, 0);
        layer.ctx.clearRect(0, 0, w, h);
        layer.ctx.save();
        layer.ctx.imageSmoothingEnabled = true;
        layer.ctx.drawImage(small, 0, 0, w, h);
        layer.ctx.restore();
        return;
    }
    layer.ctx.putImageData(renderScene(scene, w, h, fast), 0, 0);
}
