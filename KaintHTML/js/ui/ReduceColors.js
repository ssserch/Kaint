// Imagen > Reducir colores (ReduceColorsDialog de Kaint, como en GIMP o IrfanView): la capa con 2 a
// 256 colores (los de un BMP de 1, 2, 4 u 8 bits), con su paleta a la vista. Un clic en un color de
// la paleta lo cambia por otro (todos los píxeles de ese color). Se ve en el lienzo mientras se
// elige. Usa el mismo cuantificador que el efecto Cuantización, en segundo plano.
import { startEffect } from "../core/EffectRunner.js";
import { findEffect } from "../core/Effects.js";
import { context, createCanvas, hex } from "../core/Raster.js";
import { colorDialog } from "./ColorDialog.js";
import { Dialog, el, numberInput, select } from "./Dialogs.js";
import { tr } from "../i18n.js";

// Un color RGBA (sin premultiplicar, como en ImageData) en un número, y al revés.
const pack = (r, g, b, a) => ((a << 24) | (r << 16) | (g << 8) | b) >>> 0;
const unpack = (v) => ({ r: (v >>> 16) & 255, g: (v >>> 8) & 255, b: v & 255, a: v >>> 24 });

// El tono (0 a 359; -1 sin color) y la luminosidad (0 a 255) de HSL, como QColor::hslHue y
// QColor::lightness (para ordenar la paleta igual que Kaint).
function hsl(v) {
    const { r, g, b } = unpack(v), max = Math.max(r, g, b), min = Math.min(r, g, b), light = (max + min) >> 1;
    if (max === min)
        return { hue: -1, light };
    const d = max - min;
    let h = max === r ? (g - b) / d : max === g ? 2 + (b - r) / d : 4 + (r - g) / d;
    h *= 60;
    if (h < 0)
        h += 360;
    return { hue: Math.round(h) % 360, light };
}

// Devuelve el ImageData de la capa con los colores reducidos (y los cambios de la paleta), o null.
export async function reduceColorsDialog(doc, layer) {
    const effect = findEffect("quantize");
    if (!effect)
        return null;
    const w = layer.canvas.width, h = layer.canvas.height;
    const source = layer.ctx.getImageData(0, 0, w, h);
    // (Con transparencia, uno de los colores es el transparente.)
    let transparent = false;
    for (let i = 3; i < source.data.length && !transparent; i += 4)
        transparent = source.data[i] < 128;
    const preview = createCanvas(w, h), previewCtx = context(preview);

    const dlg = new Dialog(tr("Reducir colores"), { iconName: "effect-quantize" });
    const colors = select([[2, tr("2 colores (1 bit)")], [4, tr("4 colores (2 bits)")], [16, tr("16 colores (4 bits)")],
                           [256, tr("256 colores (8 bits)")]], 16);
    const algorithm = select([[1, tr("Octree")], [0, tr("Corte a la mediana")]], 1);
    const dither = numberInput(0, 0, 8);
    dither.title = tr("0, sin tramado (colores planos, como el pixel art); hasta 8, más tramado.");
    const count = el("span", { className: "count" });
    const grid = el("div", { className: "palette" });
    const byLight = el("button", { className: "pushbutton", type: "button", textContent: tr("Ordenar por brillo") });
    const byHue = el("button", { className: "pushbutton", type: "button", textContent: tr("Ordenar por matiz") });
    dlg.body.appendChild(el("div", { className: "reduce-colors" }, [
        el("div", { className: "form" }, [
            el("span", { textContent: tr("Colores:") }), colors,
            el("span", { textContent: tr("Paleta:") }), algorithm,
            el("span", { textContent: tr("Tramado:") }), dither,
        ]),
        el("div", { textContent: tr("Paleta:") }),
        grid,
        el("div", { className: "sort" }, [count, byLight, byHue]),
        el("div", { className: "note", textContent: tr("Un clic en un color de la paleta lo cambia por otro; arrastra un color sobre otro para cambiarlos de sitio (el primero es el índice 0, el transparente de los tiles). Al guardar como BMP, PNG o GIF de 8 bits o menos, se usan estos colores en este orden.") }),
    ]));
    const ok = dlg.addButton(tr("Aceptar"), "ok", { isDefault: true });
    dlg.addButton(tr("Cancelar"), null);

    // La capa cuantizada, la paleta (los colores de la capa cuantizada, en el orden elegido), los
    // cambios de la paleta (original → nuevo) y el resultado con ellos.
    let quantized = null, palette = [], edits = new Map(), result = null, job = null;

    const showPalette = () => {
        grid.replaceChildren(...palette.map((original, i) => {
            const c = unpack(edits.get(original) ?? original);
            const cell = el("button", { type: "button", className: i === 0 ? "cell first" : "cell", title: `${i} · #${hex(c)}`, draggable: true });
            cell.style.setProperty("--c", `rgba(${c.r},${c.g},${c.b},${c.a / 255})`);
            cell.addEventListener("click", () => editColor(i));
            // Arrastrar un color sobre otro los intercambia (el orden de la paleta al guardar).
            cell.addEventListener("dragstart", (e) => e.dataTransfer.setData("text/x-kaint-palette", String(i)));
            cell.addEventListener("dragover", (e) => e.preventDefault());
            cell.addEventListener("drop", (e) => {
                e.preventDefault();
                const from = Number(e.dataTransfer.getData("text/x-kaint-palette"));
                if (Number.isInteger(from) && from !== i && palette[from] !== undefined) {
                    [palette[from], palette[i]] = [palette[i], palette[from]];
                    showPalette();
                }
            });
            return cell;
        }));
        count.textContent = palette.length === 1 ? tr("1 color") : tr("%1 colores", palette.length);
    };

    const applyEdits = () => {
        result = new ImageData(new Uint8ClampedArray(quantized.data), w, h);
        if (edits.size) {
            const d = result.data;
            for (let i = 0; i < d.length; i += 4) {
                if (!d[i + 3])
                    continue;
                const to = edits.get(pack(d[i], d[i + 1], d[i + 2], d[i + 3]));
                if (to === undefined)
                    continue;
                const c = unpack(to);
                d[i] = c.r; d[i + 1] = c.g; d[i + 2] = c.b; d[i + 3] = c.a;
            }
        }
        previewCtx.putImageData(result, 0, 0);
        doc.setPreview({ layer, canvas: preview });
        showPalette();
    };

    const recompute = () => {
        job?.cancel();
        ok.disabled = true;
        dlg.element.classList.add("busy");
        const n = Number(colors.value);
        const values = { algorithm: Number(algorithm.value), colors: Math.max(2, transparent ? n - 1 : n), dither: dither.read(), threshold: 128 };
        const mine = (job = startEffect(effect, source, values, { x: 0, y: 0, w, h }, {}));
        mine.promise.then((out) => {
            if (job !== mine || !out)
                return;
            job = null;
            dlg.element.classList.remove("busy");
            quantized = out;
            palette = [];
            const seen = new Set(), d = out.data;
            for (let i = 0; i < d.length && palette.length < 256; i += 4) {
                if (!d[i + 3])
                    continue;
                const v = pack(d[i], d[i + 1], d[i + 2], d[i + 3]);
                if (!seen.has(v)) {
                    seen.add(v);
                    palette.push(v);
                }
            }
            edits = new Map();
            applyEdits();
            ok.disabled = false;
        }, () => {
            if (job === mine) {
                job = null;
                dlg.element.classList.remove("busy");
            }
        });
    };

    async function editColor(index) {
        const original = palette[index];
        if (original === undefined)
            return;
        const chosen = await colorDialog(unpack(edits.get(original) ?? original), tr("Color de la paleta"));
        if (!chosen || !quantized)
            return;
        // (La opacidad es la del color original.)
        edits.set(original, pack(chosen.r, chosen.g, chosen.b, original >>> 24));
        applyEdits();
    }

    const sortPalette = (byHueToo) => {
        if (!quantized)
            return;
        const key = new Map(palette.map((c) => [c, hsl(edits.get(c) ?? c)]));
        palette = [...palette].sort((a, b) => {
            const x = key.get(a), y = key.get(b);
            return byHueToo && x.hue !== y.hue ? x.hue - y.hue : x.light - y.light;
        });
        showPalette();
    };
    byLight.addEventListener("click", () => sortPalette(false));
    byHue.addEventListener("click", () => sortPalette(true));
    for (const control of [colors, algorithm])
        control.addEventListener("change", recompute);
    dither.addEventListener("input", recompute);
    dlg.onClose = () => {
        job?.cancel();
        job = null;
        doc.setPreview(null);
    };
    recompute();
    const r = await dlg.exec();
    if (r && result)
        // El orden de la paleta, para guardar con paleta (0xRRGGBB).
        doc.paletteOrder = palette.map((c) => (edits.get(c) ?? c) & 0xffffff);
    return r && result ? result : null;
}
