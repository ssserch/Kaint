// Los textos del editor de GIF (Añadir texto): la capa es a la vez el texto (lo escrito, su fuente,
// su tamaño, su color, negrita y contorno, que se vuelven a editar en «Animación del fotograma») y
// su imagen, como en GIMP y en GifEditor::renderText y GifEditor::textIntact de Kaint.

import { context, createCanvas } from "./Raster.js";

// El texto dibujado en el centro de una imagen transparente de w × h: un salto de línea o «\n»
// (barra invertida y n) parte la línea.
export function renderGifText(t, w, h) {
    const canvas = createCanvas(w, h), ctx = context(canvas);
    const px = Math.max(1, t.size || 32), family = t.family || "sans-serif";
    ctx.font = `${t.bold ? "bold " : ""}${px}px ${/[,"]/.test(family) ? family : `"${family}", sans-serif`}`;
    ctx.textAlign = "center";
    ctx.textBaseline = "top";
    ctx.lineJoin = "round";
    const lines = String(t.text).split(/\n|\\n/), lineHeight = px * 1.2;
    let y = (h - lineHeight * lines.length) / 2;
    for (const line of lines) {
        if (t.outline) {
            ctx.strokeStyle = "#000000";
            ctx.lineWidth = Math.max(1, px / 8);
            ctx.strokeText(line, w / 2, y);
        }
        ctx.fillStyle = t.color || "#ffffff";
        ctx.fillText(line, w / 2, y);
        y += lineHeight;
    }
    return canvas;
}

// Si la capa de un texto se ve aún como su texto (no se cambió como imagen: pintando encima, con un
// efecto...). Como en GIMP, volver a editarlo como texto pierde lo hecho como imagen. (Con un margen
// y premultiplicado: al guardar con transparencia, los bordes suaves se redondean.)
export function gifTextIntact(layer) {
    const t = layer?.gifText;
    if (!t)
        return false;
    const w = layer.canvas.width, h = layer.canvas.height;
    const a = layer.ctx.getImageData(0, 0, w, h).data, b = context(renderGifText(t, w, h)).getImageData(0, 0, w, h).data;
    for (let i = 0; i < a.length; i += 4) {
        const aa = a[i + 3], ba = b[i + 3];
        if (Math.abs(aa - ba) > 3)
            return false;
        for (let c = 0; c < 3; c++)
            if (Math.abs((a[i + c] * aa) / 255 - (b[i + c] * ba) / 255) > 3)
                return false;
    }
    return true;
}
