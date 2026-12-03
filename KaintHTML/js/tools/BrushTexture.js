// Textura del pincel avanzado (ToolSettings::brushTexture de Kaint, como el papel de PhotoCraft y
// FireAlpaca): una imagen en escala de grises cuyo brillo marca dónde pinta el trazo (donde es
// oscura, el pincel pinta menos). Kaint guarda una copia en su carpeta; aquí se guarda en el
// navegador (IndexedDB, como las fuentes y el fondo) con su nombre, que es lo que guarda la opción
// de la herramienta (AppState: brushTexture).
import { context, createCanvas } from "../core/Raster.js";

const DB = "kaint-brush-textures", STORE = "textures";

function openDb() {
    return new Promise((resolve, reject) => {
        const req = indexedDB.open(DB, 1);
        req.onupgradeneeded = () => req.result.createObjectStore(STORE);
        req.onsuccess = () => resolve(req.result);
        req.onerror = () => reject(req.error);
    });
}

async function request(mode, fn) {
    const db = await openDb();
    return new Promise((resolve, reject) => {
        const t = db.transaction(STORE, mode);
        const r = fn(t.objectStore(STORE));
        t.oncomplete = () => resolve(r?.result);
        t.onerror = () => reject(t.error);
    });
}

// Las texturas leídas ({ width, height, data: Uint8Array en gris }), por nombre; las que se están
// leyendo, y la última a su escala.
const loaded = new Map();
const loading = new Map();
let scaled = { key: "", texture: null };

// Lo que acepta el diálogo de abrir (las imágenes de Kaint: PNG, JPEG, BMP, WebP, GIF...).
export const BrushTextureAccept = "image/*,.png,.jpg,.jpeg,.bmp,.webp,.gif";

// Guarda la imagen elegida (en gris, como mucho de 1024 px de lado) y devuelve su nombre, o null si
// no se pudo leer.
export async function storeBrushTexture(file) {
    let bitmap;
    try {
        bitmap = await createImageBitmap(file);
    } catch {
        return null;
    }
    const k = Math.min(1, 1024 / Math.max(bitmap.width, bitmap.height));
    const width = Math.max(1, Math.round(bitmap.width * k)), height = Math.max(1, Math.round(bitmap.height * k));
    const canvas = createCanvas(width, height), ctx = context(canvas);
    ctx.imageSmoothingQuality = "high";
    ctx.drawImage(bitmap, 0, 0, width, height);
    bitmap.close?.();
    const rgba = ctx.getImageData(0, 0, width, height).data, data = new Uint8Array(width * height);
    // El gris de Qt (qGray), como la copia en gris de Kaint.
    for (let i = 0, j = 0; i < data.length; ++i, j += 4)
        data[i] = (rgba[j] * 11 + rgba[j + 1] * 16 + rgba[j + 2] * 5) >> 5;
    const name = String(file.name || "textura").replace(/\.[^.]*$/, "") || "textura";
    const texture = { width, height, data };
    loaded.set(name, texture);
    scaled = { key: "", texture: null };
    try {
        await request("readwrite", (s) => s.put(texture, name));
    } catch {
        // Sin almacenamiento: sirve mientras Kaint siga abierto.
    }
    return name;
}

// Lee la textura guardada con ese nombre (si aún no se leyó).
export function preloadBrushTexture(name) {
    if (!name || loaded.has(name))
        return Promise.resolve(loaded.get(name) || null);
    if (!loading.has(name))
        loading.set(name, request("readonly", (s) => s.get(name)).then((texture) => {
            loading.delete(name);
            if (texture?.data && texture.width > 0 && texture.height > 0)
                loaded.set(name, texture);
            return loaded.get(name) || null;
        }, () => {
            loading.delete(name);
            return null;
        }));
    return loading.get(name);
}

// La textura con ese nombre a su escala (%, de 10 a 400), ya en gris: { width, height, data }; null
// si no hay o aún se está leyendo (se empieza a leer para el próximo trazo).
export function brushTexture(name, scale = 100) {
    if (!name)
        return null;
    const source = loaded.get(name);
    if (!source) {
        preloadBrushTexture(name);
        return null;
    }
    scale = Math.min(400, Math.max(10, Math.round(scale)));
    const key = `${name}|${scale}`;
    if (scaled.key === key)
        return scaled.texture;
    let texture = source;
    if (scale !== 100) {
        const width = Math.max(1, Math.round((source.width * scale) / 100)), height = Math.max(1, Math.round((source.height * scale) / 100));
        const from = createCanvas(source.width, source.height), image = new ImageData(source.width, source.height), d = image.data;
        for (let i = 0, j = 0; i < source.data.length; ++i, j += 4) {
            d[j] = d[j + 1] = d[j + 2] = source.data[i];
            d[j + 3] = 255;
        }
        context(from).putImageData(image, 0, 0);
        const to = createCanvas(width, height), ctx = context(to);
        ctx.imageSmoothingQuality = "high";
        ctx.drawImage(from, 0, 0, width, height);
        const rgba = ctx.getImageData(0, 0, width, height).data, data = new Uint8Array(width * height);
        for (let i = 0, j = 0; i < data.length; ++i, j += 4)
            data[i] = rgba[j];
        texture = { width, height, data };
    }
    scaled = { key, texture };
    return texture;
}
