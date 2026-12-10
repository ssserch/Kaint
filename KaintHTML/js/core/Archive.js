// Archivos comprimidos con imágenes (Archive de Kaint): abrir un ZIP, un tar o un tar.gz eligiendo
// qué imágenes (solo se descomprimen las elegidas) y guardar varias imágenes en un ZIP o un tar.gz.
import { zip } from "./Zip.js";

export function archiveKind(name) {
    const n = name.toLowerCase();
    if (n.endsWith(".zip"))
        return "zip";
    if (n.endsWith(".tar.gz") || n.endsWith(".tgz"))
        return "tar.gz";
    if (n.endsWith(".tar"))
        return "tar";
    return null;
}

export const isArchive = (name) => !!archiveKind(name);

const skipped = (name) => !name || name.endsWith("/") || name.startsWith("__MACOSX/") || name.split("/").pop().startsWith("._");

async function streamBytes(data, transform) {
    const stream = new Blob([data]).stream().pipeThrough(transform);
    return new Uint8Array(await new Response(stream).arrayBuffer());
}

export const gzip = (data) => streamBytes(data, new CompressionStream("gzip"));
export const gunzip = (data) => streamBytes(data, new DecompressionStream("gzip"));

// Las entradas de un ZIP sin descomprimirlas: [{ name, size, read() }].
function zipEntries(buffer) {
    const view = new DataView(buffer);
    let end = buffer.byteLength - 22;
    while (end >= 0 && view.getUint32(end, true) !== 0x06054b50)
        --end;
    if (end < 0)
        throw new Error("ZIP");
    const count = view.getUint16(end + 10, true);
    let p = view.getUint32(end + 16, true);
    const dec = new TextDecoder(), entries = [];
    for (let i = 0; i < count; ++i) {
        const method = view.getUint16(p + 10, true);
        const compressed = view.getUint32(p + 20, true), size = view.getUint32(p + 24, true);
        const nameLen = view.getUint16(p + 28, true), extraLen = view.getUint16(p + 30, true), commentLen = view.getUint16(p + 32, true);
        const local = view.getUint32(p + 42, true);
        const name = dec.decode(new Uint8Array(buffer, p + 46, nameLen));
        entries.push({
            name, size,
            read: async () => {
                const start = local + 30 + view.getUint16(local + 26, true) + view.getUint16(local + 28, true);
                const raw = new Uint8Array(buffer, start, compressed);
                if (method === 0)
                    return raw.slice();
                if (method === 8)
                    return streamBytes(raw, new DecompressionStream("deflate-raw"));
                throw new Error("ZIP");
            },
        });
        p += 46 + nameLen + extraLen + commentLen;
    }
    return entries;
}

function tarEntries(bytes) {
    const entries = [], dec = new TextDecoder();
    const text = (at, n) => {
        let e = at;
        while (e < at + n && bytes[e])
            e++;
        return dec.decode(bytes.subarray(at, e));
    };
    let at = 0, longName = "";
    while (at + 512 <= bytes.length && bytes[at]) {
        const size = parseInt(text(at + 124, 12).trim() || "0", 8) || 0;
        const type = String.fromCharCode(bytes[at + 156] || 48);
        const data = at + 512;
        let name = longName || text(at, 100);
        if (!longName && text(at + 257, 5) === "ustar" && bytes[at + 345])
            name = `${text(at + 345, 155)}/${name}`;
        longName = "";
        if (type === "L")
            longName = text(data, size);
        else if (type === "0" || type === "7")
            entries.push({ name, size, read: async () => bytes.slice(data, data + size) });
        at = data + Math.ceil(size / 512) * 512;
    }
    return entries;
}

// Las entradas de un archivo comprimido (File o Blob con nombre): [{ name, size, read() }].
export async function listArchive(file) {
    const kind = archiveKind(file.name);
    const buffer = await file.arrayBuffer();
    const entries = kind === "zip" ? zipEntries(buffer)
        : tarEntries(kind === "tar.gz" ? await gunzip(new Uint8Array(buffer)) : new Uint8Array(buffer));
    return entries.filter((e) => !skipped(e.name));
}

function tarBlob(files) {
    const enc = new TextEncoder(), parts = [];
    const header = (name, size, type) => {
        const h = new Uint8Array(512);
        const put = (at, s) => h.set(enc.encode(s), at);
        const octal = (at, width, v) => put(at, v.toString(8).padStart(width - 1, "0"));
        h.set(name.subarray(0, 99), 0);
        octal(100, 8, 0o644); octal(108, 8, 0); octal(116, 8, 0); octal(124, 12, size); octal(136, 12, 0);
        h[156] = type.charCodeAt(0);
        put(257, "ustar"); put(263, "00");
        h.fill(32, 148, 156);
        const sum = h.reduce((a, b) => a + b, 0);
        put(148, sum.toString(8).padStart(6, "0"));
        h[154] = 0;
        return h;
    };
    const pad = (n) => new Uint8Array((512 - (n % 512)) % 512);
    for (const { name, data } of files) {
        const n = enc.encode(name);
        if (n.length > 99) {
            const body = new Uint8Array(n.length + 1);
            body.set(n);
            parts.push(header(enc.encode("././@LongLink"), body.length, "L"), body, pad(body.length));
        }
        parts.push(header(n, data.length, "0"), data, pad(data.length));
    }
    parts.push(new Uint8Array(1024));
    return new Blob(parts);
}

// files: [{ name, data: Uint8Array }] → Blob del archivo.
export async function writeArchive(kind, files) {
    if (kind === "zip")
        return zip(files);
    const tar = tarBlob(files);
    if (kind === "tar")
        return new Blob([tar], { type: "application/x-tar" });
    return new Blob([await gzip(new Uint8Array(await tar.arrayBuffer()))], { type: "application/gzip" });
}
