// Documento: capas, selección e historial (como src/core/Document.cpp y Commands.cpp de Kaint).
// Eventos: "layers" (lista o propiedades), "pixels" ({layer, rect}), "selection", "active",
// "size", "history" y "modified".
import { cloneCanvas, context, createCanvas, drawBlended } from "./Raster.js";
import { Selection } from "./Selection.js";
import { tr } from "../i18n.js";
import { drawScene } from "./Scene3D.js";

let nextLayerId = 1;

// Tras cada cambio del historial (antes del evento "history"): changed(doc, pushed). El texto
// editable marca así el paso que convierte un texto en imagen (TextTool.js).
export const HistoryHooks = { changed: null };

// Alpha-Lock: 'pixels' vuelve a tener el alfa de 'before' (RGBA del mismo tamaño); donde era
// transparente, queda como estaba.
export function preserveAlpha(pixels, before) {
    for (let i = 0; i < pixels.length; i += 4) {
        const a = before[i + 3];
        if (a === 0) {
            pixels[i] = before[i]; pixels[i + 1] = before[i + 1]; pixels[i + 2] = before[i + 2]; pixels[i + 3] = 0;
        } else {
            pixels[i + 3] = a;
        }
    }
}

export class Layer {
    constructor(width, height, name) {
        this.canvas = createCanvas(width, height);
        this.ctx = context(this.canvas);
        this.name = name;
        this.visible = true;
        this.opacity = 255;
        this.blend = "normal";
        // Bloquear la transparencia (Alpha-Lock): lo que se pinta solo cambia el color, no el alfa.
        this.alphaLock = false;
        // Editor de GIF: la animación por puntos clave de este fotograma (Motion.js; null: ninguna).
        this.motion = null;
        // Editor de GIF: la pista de este fotograma (como en Filmora; las de número más alto, encima).
        this.track = 0;
        // Y el espacio vacío (ms) antes de él en su pista.
        this.gap = 0;
        // Capa 3D (Scene3D.js): el modelo y cómo se ve (null: una capa normal). No se cambia: se pone
        // otra; sus píxeles son la escena dibujada (setProps la vuelve a dibujar al cambiarla).
        this.scene3d = null;
        this.id = nextLayerId++;
    }

    props() {
        return { name: this.name, visible: this.visible, opacity: this.opacity, blend: this.blend, alphaLock: this.alphaLock,
                 motion: this.motion, track: this.track || 0, gap: this.gap || 0, scene3d: this.scene3d || null,
                 gifText: this.gifText || null };
    }

    setProps(p) {
        const before = this.scene3d;
        Object.assign(this, p);
        if (this.scene3d && this.scene3d !== before)
            drawScene(this);
    }

    duplicate(name) {
        const copy = new Layer(this.canvas.width, this.canvas.height, name);
        copy.ctx.drawImage(this.canvas, 0, 0);
        copy.setProps({ visible: this.visible, opacity: this.opacity, blend: this.blend, alphaLock: this.alphaLock, motion: this.motion,
                        track: this.track || 0, gap: this.gap || 0, gifText: this.gifText || null });
        copy.scene3d = this.scene3d || null; // (los píxeles ya son la escena dibujada)
        return copy;
    }

    // Sustituye el lienzo (cambiar el tamaño, girar...).
    replaceCanvas(canvas) {
        this.canvas = canvas;
        this.ctx = context(canvas);
    }
}

export class History {
    constructor(name, icon) {
        this.steps = [{ name, icon, undo() {}, redo() {} }];
        this.index = 0;
    }

    canUndo() {
        return this.index > 0;
    }

    canRedo() {
        return this.index < this.steps.length - 1;
    }
}

export class Document extends EventTarget {
    constructor(width, height, { name = "", background = "#ffffff", historyName, historyIcon = "document-new", dpi = 96 } = {}) {
        super();
        this.width = width;
        this.height = height;
        // Resolución (píxeles por pulgada): el tamaño de impresión y las unidades de las reglas.
        this.dpi = dpi;
        // Perfil de color (ColorProfiles.js); null es sRGB.
        this.colorProfile = null;
        this.name = name;
        this.fileHandle = null;
        this.fileName = "";
        this.layers = [];
        this.active = 0;
        this.selection = Selection.none(width, height);
        // Vista previa de la capa activa mientras se pinta, se mueve o se ajusta un efecto.
        this.preview = null;
        this.history = new History(historyName ?? tr("Imagen nueva"), historyIcon);
        this.cleanIndex = 0;
        const bg = new Layer(width, height, tr("Fondo"));
        if (background) {
            bg.ctx.fillStyle = background;
            bg.ctx.fillRect(0, 0, width, height);
        }
        this.layers.push(bg);
    }

    static fromImage(image, name) {
        const doc = new Document(image.width, image.height, { name, background: null, historyName: tr("Abrir imagen"),
                                                               historyIcon: "document-open" });
        doc.layers[0].ctx.drawImage(image, 0, 0);
        return doc;
    }

    emit(type, detail = {}) {
        this.dispatchEvent(new CustomEvent(type, { detail }));
    }

    get rect() {
        return { x: 0, y: 0, w: this.width, h: this.height };
    }

    get activeLayer() {
        return this.layers[this.active];
    }

    isModified() {
        return this.history.index !== this.cleanIndex;
    }

    markSaved() {
        this.cleanIndex = this.history.index;
        this.emit("modified");
    }

    displayName() {
        return this.fileName || this.name || tr("Sin título");
    }

    setActiveIndex(i) {
        i = Math.max(0, Math.min(this.layers.length - 1, i));
        if (i === this.active)
            return;
        this.active = i;
        this.emit("active");
    }

    setSelection(selection) {
        this.selection = selection;
        this.emit("selection");
    }

    pixelsChanged(layer, rect = null) {
        this.emit("pixels", { layer, rect: rect || this.rect });
    }

    layersChanged() {
        this.emit("layers");
        this.emit("pixels", { layer: null, rect: this.rect });
    }

    setPreview(preview, rect = null) {
        this.preview = preview;
        this.emit("pixels", { layer: preview?.layer ?? this.activeLayer, rect: rect || this.rect });
    }

    // La imagen compuesta (capas visibles) de un rectángulo, en 'ctx'.
    composite(ctx, rect = this.rect, { includeHidden = false } = {}) {
        ctx.clearRect(rect.x, rect.y, rect.w, rect.h);
        for (const layer of this.layers) {
            if (!layer.visible && !includeHidden)
                continue;
            const source = this.preview && this.preview.layer === layer ? this.preview.canvas : layer.canvas;
            drawBlended(ctx, source, layer.blend, layer.opacity, rect);
        }
    }

    flattened() {
        const canvas = createCanvas(this.width, this.height);
        this.composite(context(canvas));
        return canvas;
    }

    // --- Historial ------------------------------------------------------------------------

    push(step) {
        const h = this.history;
        h.steps.splice(h.index + 1);
        if (this.cleanIndex > h.index)
            this.cleanIndex = -1;
        h.steps.push(step);
        h.index = h.steps.length - 1;
        HistoryHooks.changed?.(this, true);
        this.emit("history");
        this.emit("modified");
    }

    undo() {
        const h = this.history;
        if (!h.canUndo())
            return;
        h.steps[h.index].undo();
        h.index--;
        HistoryHooks.changed?.(this, false);
        this.emit("history");
        this.emit("modified");
    }

    redo() {
        const h = this.history;
        if (!h.canRedo())
            return;
        h.index++;
        h.steps[h.index].redo();
        HistoryHooks.changed?.(this, false);
        this.emit("history");
        this.emit("modified");
    }

    goTo(index) {
        while (this.history.index > index)
            this.undo();
        while (this.history.index < index)
            this.redo();
    }

    // Píxeles de una capa: 'before' es el ImageData del rectángulo antes del cambio.
    pushPixels(layer, rect, before, name, icon) {
        if (!rect || rect.w <= 0 || rect.h <= 0)
            return;
        const after = layer.ctx.getImageData(rect.x, rect.y, rect.w, rect.h);
        // Alpha-Lock: el cambio (pincel, relleno, efecto, pegar...) solo cambia el color; el alfa de
        // cada píxel se queda como estaba.
        if (layer.alphaLock) {
            preserveAlpha(after.data, before.data);
            layer.ctx.putImageData(after, rect.x, rect.y);
            this.pixelsChanged(layer, rect);
        }
        const apply = (data) => {
            layer.ctx.putImageData(data, rect.x, rect.y);
            this.pixelsChanged(layer, rect);
        };
        this.push({ name, icon, bytes: before.data.length + after.data.length, undo: () => apply(before), redo: () => apply(after) });
    }

    pushSelection(before, name = tr("Selección"), icon = "rectangleselect") {
        const after = this.selection;
        if (before.equals(after))
            return;
        this.push({ name, icon, undo: () => this.setSelection(before), redo: () => this.setSelection(after) });
    }

    // Lista de capas y capa activa (añadir, borrar, mover...): estado antes y después.
    layerState() {
        return { layers: [...this.layers], active: this.active, props: this.layers.map((l) => l.props()) };
    }

    restoreLayerState(state) {
        this.layers = [...state.layers];
        state.layers.forEach((l, i) => l.setProps(state.props[i]));
        this.active = Math.min(state.active, this.layers.length - 1);
        this.layersChanged();
        this.emit("active");
    }

    pushLayers(before, name, icon) {
        const after = this.layerState();
        // Lo que guarda el paso: las capas que solo están en uno de los dos estados.
        const only = (a, b) => a.layers.filter((l) => !b.layers.includes(l)).reduce((n, l) => n + l.canvas.width * l.canvas.height * 4, 0);
        this.push({ name, icon, bytes: only(before, after) + only(after, before),
                    undo: () => this.restoreLayerState(before), redo: () => this.restoreLayerState(after) });
    }

    // Todo el documento (tamaño, capas con sus píxeles y selección): girar, recortar, acoplar...
    snapshot() {
        return {
            width: this.width, height: this.height, dpi: this.dpi, colorProfile: this.colorProfile, active: this.active, selection: this.selection,
            layers: this.layers.map((l) => ({ layer: l, canvas: cloneCanvas(l.canvas), props: l.props() })),
        };
    }

    restore(snap) {
        const sizeChanged = snap.width !== this.width || snap.height !== this.height;
        this.width = snap.width;
        this.height = snap.height;
        const dpiChanged = (snap.dpi !== undefined && snap.dpi !== this.dpi) || snap.colorProfile !== this.colorProfile;
        if (snap.dpi !== undefined)
            this.dpi = snap.dpi;
        this.colorProfile = snap.colorProfile ?? null;
        this.layers = snap.layers.map(({ layer, canvas, props }) => {
            layer.replaceCanvas(cloneCanvas(canvas));
            layer.setProps(props);
            return layer;
        });
        this.active = Math.min(snap.active, this.layers.length - 1);
        this.selection = snap.selection;
        if (sizeChanged || dpiChanged)
            this.emit("size");
        this.emit("selection");
        this.layersChanged();
        this.emit("active");
    }

    pushSnapshot(before, name, icon) {
        const after = this.snapshot();
        const bytes = (snap) => snap.layers.reduce((n, l) => n + l.canvas.width * l.canvas.height * 4, 0);
        this.push({ name, icon, bytes: bytes(before) + bytes(after), undo: () => this.restore(before), redo: () => this.restore(after) });
    }

    // Lo que ocupan los pasos del historial (los píxeles que guardan para deshacer y rehacer).
    historyBytes() {
        return this.history.steps.reduce((n, s) => n + (s.bytes || 0), 0);
    }

    // Descarta los pasos más antiguos mientras el historial ocupe más de 'limit' bytes, como
    // History::trim de Kaint: siempre se puede deshacer al menos el último paso. El más reciente
    // de los descartados queda como el estado inicial. Devuelve cuántos se descartaron.
    trimHistory(limit) {
        const h = this.history;
        if (limit <= 0)
            return 0;
        let total = this.historyBytes(), k = 0;
        while (total > limit && k < h.index - 1)
            total -= h.steps[++k].bytes || 0;
        if (!k)
            return 0;
        const base = h.steps[k];
        h.steps.splice(0, k + 1, { name: base.name, icon: base.icon, undo() {}, redo() {} });
        h.index -= k;
        this.cleanIndex = this.cleanIndex >= k ? this.cleanIndex - k : -1;
        this.emit("history");
        this.emit("modified");
        return k;
    }
}
