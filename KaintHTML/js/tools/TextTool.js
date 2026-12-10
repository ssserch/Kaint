// Texto (src/app/tools/TextTool.cpp): se escribe en un campo oculto (así funcionan las flechas,
// Inicio, Fin, borrar y los métodos de entrada) y se dibuja en la vista previa de la capa hasta
// aplicarlo con Esc, Terminar o un clic fuera. Como en Kaint, lo escrito aparece en el historial al
// momento ("Texto", o "Editar texto" al retomarlo) y al terminar se añade "Finalizar texto".
import { Tool } from "./Tool.js";
import { StepRecorder } from "./EditableSteps.js";
import { AppState } from "../AppState.js";
import { cloneCanvas, compositeTool, context, createCanvas, OraNames, unionRect } from "../core/Raster.js";
import { Settings } from "../Settings.js";
import { zalgo } from "../core/Zalgo.js";
import { miniCursor, toolPixelCursor } from "../ui/Icons.js";
import { tr } from "../i18n.js";
import { gifTextIntact } from "../core/GifText.js";

// El tirador de mover de Kaint (Handles::draw, Shape::Move): un recuadro con una cruz de cuatro
// flechas.
function drawMoveHandle(ctx, c) {
    const dark = "rgba(30,30,30,0.9)", light = "rgba(255,255,255,0.94)";
    ctx.save();
    ctx.lineWidth = 1;
    ctx.strokeStyle = dark;
    ctx.fillStyle = light;
    ctx.beginPath();
    ctx.roundRect(c.x - 9 + 0.5, c.y - 9 + 0.5, 17, 17, 3);
    ctx.fill();
    ctx.stroke();
    ctx.lineWidth = 1.4;
    ctx.beginPath();
    ctx.moveTo(c.x - 6, c.y);
    ctx.lineTo(c.x + 6, c.y);
    ctx.moveTo(c.x, c.y - 6);
    ctx.lineTo(c.x, c.y + 6);
    ctx.stroke();
    ctx.fillStyle = dark;
    for (const [dx, dy] of [[1, 0], [-1, 0], [0, 1], [0, -1]]) {
        const tx = c.x + dx * 7, ty = c.y + dy * 7, sx = -dy, sy = dx;
        ctx.beginPath();
        ctx.moveTo(tx, ty);
        ctx.lineTo(tx - dx * 3 + sx * 2.5, ty - dy * 3 + sy * 2.5);
        ctx.lineTo(tx - dx * 3 - sx * 2.5, ty - dy * 3 - sy * 2.5);
        ctx.closePath();
        ctx.fill();
    }
    ctx.restore();
}

// El del teclado en pantalla: el mismo recuadro con una «A» cursiva (azul mientras se ve).
function drawKeyboardHandle(ctx, c, open) {
    ctx.save();
    ctx.lineWidth = 1;
    ctx.strokeStyle = "rgba(30,30,30,0.9)";
    ctx.fillStyle = open ? "#0078d7" : "rgba(255,255,255,0.94)";
    ctx.beginPath();
    ctx.roundRect(c.x - 9 + 0.5, c.y - 9 + 0.5, 17, 17, 3);
    ctx.fill();
    ctx.stroke();
    ctx.fillStyle = open ? "#fff" : "rgba(30,30,30,0.95)";
    ctx.font = "italic bold 13px Georgia, \"Times New Roman\", serif";
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    ctx.fillText("A", c.x, c.y + 1);
    ctx.restore();
}

// Texto editable (Configuración > Herramientas; activado de fábrica), como en GIMP y en Kaint
// (TextTool.cpp): se recuerda cada texto terminado (lo escrito, sus opciones, el área, lo que había
// debajo y cómo quedó) y un clic con Texto encima lo vuelve a editar. Cambiarlo como imagen no
// avisa: el paso que lo cambió lo dice en el historial (al deshacerlo, vuelve a ser texto).
const textRecords = [];
const editableOn = () => Settings.get("editableText") !== false;

function alive(r) {
    // (Abierto de un archivo: no tiene paso en el historial; vive mientras viva su capa.)
    if (r.loaded)
        return r.doc.layers.includes(r.layer);
    const h = r.doc.history, i = h.steps.indexOf(r.step);
    return i >= 0 && i <= h.index && r.doc.layers.includes(r.layer);
}

function pruneRecords() {
    for (let i = textRecords.length - 1; i >= 0; i--)
        if (!alive(textRecords[i]))
            textRecords.splice(i, 1);
}

function changedAsImage(r) {
    const now = r.layer.ctx.getImageData(r.rect.x, r.rect.y, r.rect.w, r.rect.h).data, was = r.drawn;
    if (now.length !== was.length)
        return true;
    for (let i = 0; i < now.length; i++)
        if (now[i] !== was[i])
            return true;
    return false;
}

// Texto editable en el archivo (OpenRaster, como las capas de texto del XCF de GIMP; el mismo JSON
// que Kaint para el escritorio): antes de guardar, los textos de cada capa van a layer.editableTexts
// (el atributo «kaint-texts»); al abrir, vuelven a ser textos que se pueden editar.
export async function storeTexts(doc) {
    pruneRecords();
    const color = (c) => [c.r, c.g, c.b, c.a ?? 255];
    for (const layer of doc.layers) {
        const texts = [];
        for (const r of textRecords) {
            if (r.doc !== doc || r.layer !== layer)
                continue;
            const st = r.state, s = st.settings;
            texts.push({ area: [r.rect.x, r.rect.y, r.rect.w, r.rect.h], pos: [st.pos.x, st.pos.y], text: st.text,
                         primary: color(st.primary), secondary: color(st.secondary), fontFamily: s.fontFamily || "", fontSize: s.fontSize,
                         fontMetric: s.fontMetric || "points", textRendering: s.textRendering || "smooth", bold: !!s.bold, italic: !!s.italic,
                         underline: !!s.underline, strikeout: !!s.strikeout, zalgo: !!s.zalgo, zalgoType: s.zalgoType ?? 1,
                         textAlign: s.textAlign || "left", antialias: s.antialias !== false, blend: OraNames[s.blend] || OraNames.normal,
                         under: r.under.toDataURL("image/png").split(",")[1], changed: changedAsImage(r) });
        }
        layer.editableTexts = texts.length ? JSON.stringify(texts) : "";
    }
}

export async function adoptTexts(doc) {
    const fromOra = Object.fromEntries(Object.entries(OraNames).map(([k, v]) => [v, k]));
    const color = (a, fallback) => (Array.isArray(a) && a.length === 4 ? { r: +a[0], g: +a[1], b: +a[2], a: +a[3] } : fallback);
    for (const layer of doc.layers) {
        if (!layer.editableTexts)
            continue;
        let texts = [];
        try {
            texts = JSON.parse(layer.editableTexts);
        } catch {}
        layer.editableTexts = "";
        for (const o of Array.isArray(texts) ? texts : []) {
            const [x, y, w, h] = (o.area || []).map(Number);
            if (!(w > 0 && h > 0 && x >= 0 && y >= 0 && x + w <= doc.width && y + h <= doc.height))
                continue;
            let under;
            try {
                const bytes = Uint8Array.from(atob(String(o.under || "")), (c) => c.charCodeAt(0));
                const image = await createImageBitmap(new Blob([bytes], { type: "image/png" }));
                if (image.width !== w || image.height !== h)
                    continue;
                under = createCanvas(w, h);
                context(under).drawImage(image, 0, 0);
            } catch {
                continue;
            }
            const settings = { fontFamily: String(o.fontFamily || ""), fontSize: Math.min(2000, Math.max(1, Number(o.fontSize) || 12)),
                               fontMetric: o.fontMetric === "fixed96" ? "fixed96" : "points",
                               textRendering: ["sharpModern", "sharpClassic"].includes(o.textRendering) ? o.textRendering : "smooth",
                               bold: !!o.bold, italic: !!o.italic, underline: !!o.underline, strikeout: !!o.strikeout, zalgo: !!o.zalgo,
                               zalgoType: Number(o.zalgoType) || 1, textAlign: ["center", "right"].includes(o.textAlign) ? o.textAlign : "left",
                               antialias: o.antialias !== false, blend: fromOra[o.blend] || "normal" };
            // (Si ya se había cambiado como imagen, sigue así: al volver a editarlo, el aviso.)
            textRecords.push({ doc, layer, rect: { x, y, w, h }, under, wasChanged: !!o.changed, loaded: true, step: null,
                               state: { pos: { x: Number(o.pos?.[0]) || 0, y: Number(o.pos?.[1]) || 0 }, text: String(o.text ?? ""),
                                        primary: color(o.primary, { r: 0, g: 0, b: 0, a: 255 }),
                                        secondary: color(o.secondary, { r: 255, g: 255, b: 255, a: 255 }), settings },
                               drawn: o.changed ? new Uint8ClampedArray(0) : layer.ctx.getImageData(x, y, w, h).data });
        }
    }
}

// Los textos del editor de GIF (la capa es el texto): si ya estaban cambiados como imagen la última
// vez que se miró el historial.
const gifTextStates = new WeakMap();

export function hasEditableText(doc) {
    if (!doc || !editableOn())
        return false;
    pruneRecords();
    const layer = doc.activeLayer;
    return textRecords.some((r) => r.doc === doc && r.layer === layer && !changedAsImage(r)) || (!!layer?.gifText && gifTextIntact(layer));
}

// Tras cada cambio del historial (HistoryHooks): como GIMP, sin aviso; si el último paso cambió como
// imagen un texto que estaba intacto, su nombre lo dice (con la herramienta Texto se puede volver a
// editar, con el aviso de que se perderá lo hecho como imagen).
export function noteTextHistory(doc, pushed) {
    if (!editableOn())
        return;
    pruneRecords();
    let converted = false;
    for (const r of textRecords) {
        if (r.doc !== doc)
            continue;
        const now = changedAsImage(r);
        converted ||= now && !r.wasChanged;
        r.wasChanged = now;
    }
    // (Del editor de GIF, solo la capa activa: comprobarlo dibuja el texto.)
    const layer = doc.activeLayer;
    if (layer?.gifText) {
        const now = !gifTextIntact(layer);
        if (gifTextStates.has(layer))
            converted ||= now && !gifTextStates.get(layer);
        gifTextStates.set(layer, now);
    }
    const h = doc.history, step = h.steps[h.index], mark = tr("texto convertido en imagen");
    if (converted && pushed && h.index > 0 && step && !String(step.name).includes(mark))
        step.name = `${step.name} (${mark})`;
}

export class TextTool extends Tool {
    constructor(app) {
        super(app);
        this.steps = new StepRecorder(this);
        this.input = document.getElementById("text-input");
        this.input.addEventListener("input", () => this.editing && this.changed());
        this.input.addEventListener("keydown", (e) => {
            if (!this.editing)
                return;
            e.stopPropagation();
            if (e.key === "Escape") {
                e.preventDefault();
                this.finish();
            } else {
                setTimeout(() => this.render(), 0);
            }
        });
        // Alto de la página sin el teclado en pantalla (para saber si se ve: el de Android encoge la
        // vista o, en Kaint.APK, la página entera).
        this.fullHeight = window.innerHeight;
        const viewportChanged = () => {
            this.fullHeight = Math.max(this.fullHeight, window.innerHeight);
            // Se cerró el teclado por su cuenta (el botón Atrás de Android): la «A» lo vuelve a abrir
            // al primer toque. Solo si antes se vio abierto (no todos los navegadores encogen la vista).
            const visible = this.keyboardVisible();
            if (visible) {
                this.keyboardSeen = true;
            } else if (this.keyboardSeen) {
                this.keyboardSeen = false;
                this.softKeyboard = false;
            }
            if (this.editing)
                this.repaint();
        };
        window.addEventListener("resize", viewportChanged);
        window.visualViewport?.addEventListener("resize", viewportChanged);
        screen.orientation?.addEventListener?.("change", () => (this.fullHeight = window.innerHeight));
        this.caretOn = true;
        setInterval(() => {
            if (!this.editing)
                return;
            this.caretOn = !this.caretOn || !Settings.get("animations");
            this.repaint();
        }, 530);
    }

    get id() { return "text"; }
    get name() { return tr("Texto"); }
    get icon() { return "text"; }
    get letter() { return "T"; }
    get options() { return ["text", "antialias", "blend", "selectionQuality", "finish"]; }

    hint() {
        return this.editing
            ? tr("Escribe el texto. Flechas, Inicio y Fin mueven el cursor; arrastra el tirador o con el botón derecho para moverlo. Esc o Terminar: aplicar.")
            : tr("Haz clic donde quieras empezar a escribir con el color principal.");
    }

    cursor() {
        // Sobre el tirador, el de mover (como en Kaint).
        if (this.overHandle)
            return "move";
        return toolPixelCursor(this.id) || miniCursor("text", true);
    }

    wantsKeyboard() {
        return !!this.editing;
    }

    get recordsSteps() {
        return true;
    }

    activate() {
        this.onSettings = () => this.editing && !this.restoring && this.changed();
        AppState.addEventListener("tools", this.onSettings);
        AppState.addEventListener("colors", this.onSettings);
    }

    deactivate() {
        AppState.removeEventListener("tools", this.onSettings);
        AppState.removeEventListener("colors", this.onSettings);
        this.finish();
    }

    font() {
        // Puntos: según los PPP de la imagen; fijo: a 96 PPP (FontMetric de Kaint).
        const s = this.settings, px = (s.fontSize * (s.fontMetric === "fixed96" ? 96 : this.doc?.dpi || 96)) / 72;
        return { css: `${s.italic ? "italic " : ""}${s.bold ? "bold " : ""}${px}px ${s.fontFamily}`, px, line: px * 1.25 };
    }

    // Rectángulo del texto en la imagen.
    layout() {
        const ctx = context(this.temp), f = this.font();
        ctx.font = f.css;
        const lines = this.input.value.split("\n");
        const widths = lines.map((l) => ctx.measureText(l).width);
        const w = Math.max(f.px * 0.5, ...widths);
        return { lines, widths, w, h: lines.length * f.line, f };
    }

    // Tiradores, como en Kaint: el de mover (la cruz con cuatro flechas) abajo a la derecha del texto
    // y, con pantalla táctil, el del teclado en pantalla (una «A» cursiva) arriba a la derecha. En
    // coordenadas de la vista.
    handles() {
        const l = this.layout(), view = this.view;
        const b = view.imageToView(this.pos.x + l.w + 2, this.pos.y + l.h + 2), t = view.imageToView(this.pos.x + l.w + 2, this.pos.y - 2);
        return { move: { x: b.x + 16, y: b.y + 16 }, keyboard: this.touchScreen() ? { x: t.x + 16, y: t.y - 16 } : null };
    }

    touchScreen() {
        return this.usedTouch || matchMedia("(pointer: coarse)").matches;
    }

    // Con el dedo, los tiradores se agarran desde más lejos.
    hits(e, c) {
        return !!c && Math.hypot(e.vx - c.x, e.vy - c.y) <= (e.pointerType === "touch" ? 22 : 11);
    }

    // Posición del cursor (índice en el texto) más cercana al punto de la imagen (x, y).
    indexAt(x, y) {
        const l = this.layout(), f = l.f, s = this.settings;
        const row = Math.max(0, Math.min(l.lines.length - 1, Math.floor((y - this.pos.y) / f.line)));
        const line = l.lines[row];
        const ctx = context(this.temp);
        ctx.font = f.css;
        const start = this.pos.x + (s.textAlign === "center" ? (l.w - l.widths[row]) / 2 : s.textAlign === "right" ? l.w - l.widths[row] : 0);
        let best = 0, bestDistance = Infinity;
        for (let i = 0; i <= line.length; ++i) {
            const d = Math.abs(start + ctx.measureText(line.slice(0, i)).width - x);
            if (d < bestDistance) {
                bestDistance = d;
                best = i;
            }
        }
        let index = best;
        for (let r = 0; r < row; ++r)
            index += l.lines[r].length + 1;
        return index;
    }

    // El teclado en pantalla se ve (el campo tiene el foco y la vista o la página encogió).
    keyboardVisible() {
        if (document.activeElement !== this.input)
            return false;
        const vv = window.visualViewport;
        return (vv && vv.height < window.innerHeight * 0.8) || window.innerHeight < this.fullHeight * 0.8;
    }

    // El teclado en pantalla abierto, según lo que se pidió (softKeyboard) y no midiendo la vista ni
    // mirando el foco: la medida fallaba en algunos navegadores y en Kaint.APK, y la «A» no lo cerraba.
    keyboardOn() {
        return !!this.softKeyboard;
    }

    // Abre o cierra el teclado en pantalla. Se llama al soltar el dedo (solo entonces deja el
    // navegador sacar el teclado): para abrirlo, el campo pierde el foco y lo recupera; para
    // cerrarlo, lo pierde.
    toggleKeyboard() {
        const open = !this.keyboardOn();
        this.input.blur();
        this.softKeyboard = open;
        this.keyboardSeen = false;
        if (open)
            this.input.focus({ preventScroll: true });
        this.repaint();
    }

    onPointerDown(e) {
        if (!this.doc || (e.button !== "left" && e.button !== "right"))
            return;
        if (e.pointerType === "touch")
            this.usedTouch = true;
        if (this.editing) {
            const h = this.handles();
            if (e.button === "right" || this.hits(e, h.move)) {
                this.drag = { from: { x: e.x, y: e.y }, start: { ...this.pos } };
                // Mover el texto no saca el teclado en pantalla (si estaba abierto, sigue).
                this.focusInput(e, false);
                return;
            }
            if (this.hits(e, h.keyboard)) {
                this.keyboardTap = true;
                e.original?.preventDefault();
                return;
            }
            // Dentro del texto (con un margen de una línea), el cursor va donde se pulsa.
            const l = this.layout(), m = l.f.line;
            if (e.x >= this.pos.x - m && e.y >= this.pos.y - m && e.x <= this.pos.x + l.w + m && e.y <= this.pos.y + l.h + m) {
                const at = this.indexAt(e.x, e.y);
                this.focusInput(e);
                this.input.setSelectionRange(at, at);
                this.caretOn = true;
                this.repaint();
                return;
            }
            this.finish();
        }
        if (e.button === "left" && editableOn()) {
            pruneRecords();
            const at = (layer) => [...textRecords].reverse().find((t) => t.doc === this.doc && t.layer === layer
                && e.x >= t.rect.x && e.y >= t.rect.y && e.x < t.rect.x + t.rect.w && e.y < t.rect.y + t.rect.h);
            // El texto de la capa activa; si ahí no hay, el de la capa visible más alta que tenga uno
            // (como GIMP: un clic en un texto lo edita y su capa pasa a ser la activa).
            let r = at(this.doc.activeLayer);
            for (let k = this.doc.layers.length - 1; !r && k >= 0; k--) {
                const layer = this.doc.layers[k];
                if (layer !== this.doc.activeLayer && layer.visible && (r = at(layer)))
                    this.doc.setActiveIndex(k);
            }
            if (r) {
                this.reopen(r, e);
                return;
            }
        }
        if (e.button !== "left" && !this.editing)
            return;
        this.editing = true;
        this.resumed = false;
        this.pos = { x: e.x, y: e.y };
        this.layer = this.doc.activeLayer;
        this.start = cloneCanvas(this.layer.canvas);
        this.preview = cloneCanvas(this.layer.canvas);
        this.temp = createCanvas(this.doc.width, this.doc.height);
        this.bounds = null;
        this.steps.start();
        this.input.value = "";
        this.doc.setPreview({ layer: this.layer, canvas: this.preview });
        this.focusInput(e);
        this.setHint(this.hint());
        this.render();
    }

    // El campo oculto recibe el teclado al momento (sin que el clic devuelva el foco al lienzo). Con
    // el dedo, darle el foco saca el teclado en pantalla: con 'open' en false, solo si ya estaba
    // abierto.
    focusInput(e, open = true) {
        e.original?.preventDefault();
        if (e.pointerType === "touch") {
            if (!open && !this.softKeyboard)
                return;
            this.softKeyboard = true;
        }
        this.input.focus({ preventScroll: true });
    }

    onPointerMove(e) {
        if (!this.drag) {
            const over = !!this.editing && e.pointerType !== "touch" && this.hits(e, this.handles().move);
            if (over !== !!this.overHandle) {
                this.overHandle = over;
                this.view.updateCursor();
            }
            return;
        }
        this.pos = { x: this.drag.start.x + e.x - this.drag.from.x, y: this.drag.start.y + e.y - this.drag.from.y };
        this.drag.moved = true;
        this.render();
    }

    onPointerUp() {
        if (this.keyboardTap) {
            this.keyboardTap = false;
            this.toggleKeyboard();
            return;
        }
        const moved = this.drag?.moved;
        this.drag = null;
        if (moved)
            this.changed();
    }

    // Lo escrito (o movido, o con otras opciones) se ve y queda en el historial al momento.
    changed() {
        this.render();
        if (!this.input.value && !this.resumed)
            return;
        this.steps.changed();
        this.commitLive();
    }

    commitLive() {
        const name = this.resumed ? tr("Editar texto") : this.name;
        this.steps.commit({ layer: this.layer, preview: this.preview, rect: this.bounds, base: this.start, state: this.saveState(),
                            createText: name, editText: name, icon: this.icon, live: true });
    }

    saveState() {
        const s = this.settings;
        return { pos: { ...this.pos }, text: this.input.value, primary: { ...AppState.primary }, secondary: { ...AppState.secondary },
                 settings: { fontFamily: s.fontFamily, fontSize: s.fontSize, bold: s.bold, italic: s.italic, underline: s.underline,
                             zalgo: s.zalgo, zalgoType: s.zalgoType,
                             textAlign: s.textAlign, antialias: s.antialias, blend: s.blend, strikeout: !!s.strikeout,
                             fontMetric: s.fontMetric, textRendering: s.textRendering } };
    }

    historyChanged() {
        if (this.steps.pushing)
            return;
        const step = this.steps.top();
        if (step) {
            this.resumeFrom(step);
        } else if (this.editing) {
            this.editing = false;
            this.drag = null;
            this.steps.leave();
            this.input.value = "";
            this.softKeyboard = false;
            this.input.blur();
            if (this.doc?.preview?.canvas === this.preview)
                this.doc.setPreview(null);
            this.setHint(this.hint());
        }
    }

    // Texto editable: retoma un texto recordado (con el aviso si se cambió como imagen: perderá lo
    // hecho como imagen; conserva el texto, su tamaño, su color y su posición).
    async reopen(r, e) {
        if (changedAsImage(r)) {
            const { confirmDialog } = await import("../ui/Dialogs.js");
            const ok = await confirmDialog(tr("Editar el texto"),
                                           tr("Este texto se cambió como imagen.") + "\n\n" + tr("Si lo vuelves a editar como texto, perderá todo lo que le hiciste como imagen (por ejemplo, si lo estiraste): solo conservará el texto, su tamaño, su color y su posición."),
                                           tr("Editar como texto"), "dialog-warning");
            if (!ok || this.editing)
                return;
        }
        textRecords.splice(textRecords.indexOf(r), 1);
        const doc = this.doc, st = r.state, base = cloneCanvas(r.layer.canvas), ctx = context(base);
        ctx.clearRect(r.rect.x, r.rect.y, r.rect.w, r.rect.h);
        ctx.drawImage(r.under, r.rect.x, r.rect.y);
        this.restoring = true;
        AppState.updateTools(st.settings);
        AppState.setPrimary(st.primary);
        AppState.setSecondary(st.secondary);
        this.restoring = false;
        this.editing = true;
        this.resumed = true;
        this.pos = { ...st.pos };
        this.layer = r.layer;
        this.start = base;
        this.preview = cloneCanvas(r.layer.canvas);
        this.temp = createCanvas(doc.width, doc.height);
        this.bounds = null;
        this.steps.start();
        // El área del texto de antes también se rehace (se borra lo que quedaba de él).
        this.steps.rect = { ...r.rect };
        this.input.value = st.text;
        doc.setPreview({ layer: this.layer, canvas: this.preview });
        this.focusInput(e);
        this.setHint(this.hint());
        this.render();
        this.changed();
    }

    // Se vuelve a un paso del texto: su posición, lo escrito, sus opciones y colores.
    resumeFrom(step) {
        const st = step.state;
        this.restoring = true;
        AppState.updateTools(st.settings);
        AppState.setPrimary(st.primary);
        AppState.setSecondary(st.secondary);
        this.restoring = false;
        this.editing = true;
        this.resumed = true;
        this.pos = { ...st.pos };
        this.layer = step.layer;
        this.start = cloneCanvas(step.base);
        this.preview = cloneCanvas(this.layer.canvas);
        this.temp = createCanvas(this.doc.width, this.doc.height);
        this.bounds = step.rect;
        this.steps.resume(step);
        // Los cambios siguientes van en un paso nuevo ("Editar texto").
        this.steps.last = null;
        this.input.value = st.text;
        this.doc.setPreview({ layer: this.layer, canvas: this.preview });
        this.render();
        // Con el dedo y el teclado en pantalla cerrado, deshacer no lo vuelve a abrir.
        if (!this.usedTouch || this.softKeyboard)
            this.input.focus({ preventScroll: true });
        this.setHint(this.hint());
    }

    beforeHistoryJump() {
        if (this.editing && this.steps.dirty)
            this.commitLive();
    }

    render() {
        const doc = this.doc, s = this.settings, l = this.layout(), f = l.f, c = AppState.primary;
        // Dos pasadas, con el color opaco (la cobertura) y con el de verdad, compuestas como en
        // Kaint (compositeTool): así funcionan "Sobrescribir" y los colores translúcidos sin suavizado.
        if (this.real?.width !== doc.width || this.real?.height !== doc.height)
            this.real = createCanvas(doc.width, doc.height);
        // Zalgo: las mismas letras con sus marcas (no ocupan ancho: el cursor y la alineación son los
        // de siempre); cada letra lleva siempre las mismas, según su sitio.
        const drawn = s.zalgo ? l.lines.map((line, i) => zalgo(line, s.zalgoType ?? 1, Math.imul(i, 7919) >>> 0)) : l.lines;
        for (const [canvas, alpha] of [[this.temp, 255], [this.real, c.a ?? 255]]) {
            const ctx = context(canvas);
            ctx.clearRect(0, 0, doc.width, doc.height);
            ctx.font = f.css;
            ctx.textBaseline = "top";
            // Suave o nítido (lo más parecido del navegador al ajuste a la cuadrícula de Kaint).
            ctx.textRendering = { sharpModern: "optimizeLegibility", sharpClassic: "optimizeSpeed" }[s.textRendering] || "geometricPrecision";
            ctx.fillStyle = `rgba(${c.r},${c.g},${c.b},${alpha / 255})`;
            l.lines.forEach((line, i) => {
                const x = s.textAlign === "center" ? this.pos.x + (l.w - l.widths[i]) / 2 : s.textAlign === "right" ? this.pos.x + l.w - l.widths[i] : this.pos.x;
                const y = this.pos.y + i * f.line;
                ctx.fillText(drawn[i], x, y);
                if (s.underline && line)
                    ctx.fillRect(x, y + f.px * 1.05, l.widths[i], Math.max(1, f.px / 14));
                if (s.strikeout && line)
                    ctx.fillRect(x, y + f.px * 0.55, l.widths[i], Math.max(1, f.px / 14));
            });
        }
        let area = { x: this.pos.x - 4, y: this.pos.y - 4, w: l.w + f.px + 8, h: l.h + 8 };
        if (s.zalgo) {
            // Las marcas suben y bajan mucho más que la línea (y el navegador no las cuenta al medir
            // el texto): se mira dónde quedó tinta en lo ya dibujado, con margen de sobra.
            const extra = Math.ceil(f.px * 3);
            const scan = this.clampBox({ x: this.pos.x - f.px - 4, y: this.pos.y - extra, w: l.w + 2 * f.px + 8, h: l.h + 2 * extra });
            if (scan) {
                const d = context(this.temp).getImageData(scan.x, scan.y, scan.w, scan.h).data;
                let x0 = Infinity, y0 = Infinity, x1 = -1, y1 = -1;
                for (let y = 0; y < scan.h; ++y)
                    for (let x = 0; x < scan.w; ++x)
                        if (d[(y * scan.w + x) * 4 + 3]) {
                            if (x < x0) x0 = x;
                            if (x > x1) x1 = x;
                            if (y < y0) y0 = y;
                            if (y > y1) y1 = y;
                        }
                if (x1 >= 0) {
                    this.zalgoInk = { x: scan.x + x0, y: scan.y + y0, w: x1 - x0 + 1, h: y1 - y0 + 1 };
                    area = unionRect(area, { x: scan.x + x0 - 2, y: scan.y + y0 - 2, w: x1 - x0 + 5, h: y1 - y0 + 5 });
                }
            }
        }
        if (!s.zalgo)
            this.zalgoInk = null;
        const box = this.clampBox(area);
        const pctx = context(this.preview), dirty = unionRect(this.bounds, box);
        if (dirty) {
            pctx.clearRect(dirty.x, dirty.y, dirty.w, dirty.h);
            pctx.drawImage(this.start, dirty.x, dirty.y, dirty.w, dirty.h, dirty.x, dirty.y, dirty.w, dirty.h);
            if (box)
                compositeTool(pctx, this.temp, this.real, box, { mode: s.blend, antialias: s.antialias, width: doc.width,
                                                               clip: doc.selection.clipMask(AppState.selectionAntialias()) });
            doc.pixelsChanged(this.layer, dirty);
        }
        this.bounds = box;
        this.caretOn = true;
    }

    clampBox(r) {
        const doc = this.doc;
        const x0 = Math.max(0, Math.floor(r.x)), y0 = Math.max(0, Math.floor(r.y));
        const x1 = Math.min(doc.width, Math.ceil(r.x + r.w)), y1 = Math.min(doc.height, Math.ceil(r.y + r.h));
        return x1 > x0 && y1 > y0 ? { x: x0, y: y0, w: x1 - x0, h: y1 - y0 } : null;
    }

    paintOverlay(ctx, view) {
        if (!this.editing)
            return;
        const l = this.layout(), f = l.f;
        let left = this.pos.x - 2, right = this.pos.x + l.w + 2, top = this.pos.y - 2, bottom = this.pos.y + l.h + 2;
        // La caja de líneas de puntos abarca también las marcas del zalgo.
        if (this.settings.zalgo && this.zalgoInk) {
            const z = this.zalgoInk;
            left = Math.min(left, z.x - 2);
            right = Math.max(right, z.x + z.w + 2);
            top = Math.min(top, z.y - 2);
            bottom = Math.max(bottom, z.y + z.h + 2);
        }
        const a = view.imageToView(left, top), b = view.imageToView(right, bottom);
        ctx.setLineDash([3, 3]);
        ctx.strokeStyle = "rgba(0,0,0,0.6)";
        ctx.lineWidth = 1;
        ctx.strokeRect(a.x + 0.5, a.y + 0.5, b.x - a.x, b.y - a.y);
        ctx.setLineDash([]);
        const h = this.handles();
        drawMoveHandle(ctx, h.move);
        if (h.keyboard)
            drawKeyboardHandle(ctx, h.keyboard, this.keyboardOn());
        if (!this.caretOn)
            return;
        // Cursor de texto en la posición del campo oculto.
        const caret = this.input.selectionStart ?? this.input.value.length;
        const before = this.input.value.slice(0, caret).split("\n");
        const row = before.length - 1;
        const tctx = context(this.temp);
        tctx.font = f.css;
        const s = this.settings;
        const lineX = s.textAlign === "center" ? (l.w - l.widths[row]) / 2 : s.textAlign === "right" ? l.w - l.widths[row] : 0;
        const x = this.pos.x + lineX + tctx.measureText(before[row]).width, y = this.pos.y + row * f.line;
        const p = view.imageToView(x, y), q = view.imageToView(x, y + f.px * 1.15);
        ctx.strokeStyle = "#000";
        ctx.lineWidth = 1.5;
        ctx.beginPath();
        ctx.moveTo(p.x, p.y);
        ctx.lineTo(q.x, q.y);
        ctx.stroke();
    }

    isBusy() {
        return !!this.drag;
    }

    finish() {
        if (!this.editing)
            return;
        this.editing = false;
        this.drag = null;
        this.overHandle = false;
        this.softKeyboard = false;
        this.input.blur();
        const doc = this.doc, layer = this.layer;
        if (!this.input.value.trim() && !this.resumed) {
            // Nada escrito: no queda nada.
            doc.preview = null;
            doc.pixelsChanged(layer, null);
            this.steps.leave();
        } else {
            this.render();
            if (this.steps.dirty)
                this.commitLive();
            doc.preview = null;
            // Texto editable: lo que se recordará (lo de debajo sale de la capa de antes de escribir).
            const b = this.bounds && editableOn() && this.input.value.trim()
                ? { x: Math.max(0, Math.floor(this.bounds.x)), y: Math.max(0, Math.floor(this.bounds.y)) } : null;
            let record = null;
            if (b) {
                b.w = Math.min(doc.width, Math.ceil(this.bounds.x + this.bounds.w)) - b.x;
                b.h = Math.min(doc.height, Math.ceil(this.bounds.y + this.bounds.h)) - b.y;
                if (b.w > 0 && b.h > 0) {
                    const under = createCanvas(b.w, b.h);
                    context(under).drawImage(this.start, b.x, b.y, b.w, b.h, 0, 0, b.w, b.h);
                    record = { doc, layer, rect: b, under, state: this.saveState(), wasChanged: false };
                }
            }
            this.steps.finish(tr("Finalizar texto"), this.icon);
            doc.pixelsChanged(layer, null);
            if (record) {
                record.step = doc.history.steps[doc.history.index];
                record.drawn = layer.ctx.getImageData(b.x, b.y, b.w, b.h).data;
                textRecords.push(record);
            }
        }
        this.input.value = "";
        this.setHint(this.hint());
        this.app.view.canvas.focus({ preventScroll: true });
    }

    // Deshacer en mitad de un arrastre: vuelve al último paso o, si no hay, se descarta.
    cancel() {
        if (!this.editing)
            return;
        this.drag = null;
        const step = this.steps.top();
        if (step) {
            this.resumeFrom(step);
            return;
        }
        this.editing = false;
        this.input.value = "";
        this.softKeyboard = false;
        this.input.blur();
        this.steps.leave();
        this.doc.setPreview(null);
        this.setHint(this.hint());
    }
}
