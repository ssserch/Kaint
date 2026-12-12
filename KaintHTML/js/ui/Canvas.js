// Lienzo (src/app/Canvas.cpp de Kaint): muestra la imagen compuesta con el zum (100 % = un
// píxel de la imagen por píxel físico de la pantalla), el damero, la sombra, la cuadrícula de
// píxeles, la selección con hormigas y lo que dibuje la herramienta; reparte el ratón a la
// herramienta y se desplaza con la rueda, el botón central o la barra espaciadora.
import { checkerPattern, clampRect, context, createCanvas, drawBlended, unionRect } from "../core/Raster.js";
import { handCursor, icon, outlineCursor, paintMini, pdnCursors } from "./Icons.js";
import { Settings } from "../Settings.js";
import { pixelsPerUnit } from "./Units.js";
import { isSrgb, transformPixels } from "../core/ColorProfiles.js";

const kMargin = 24;
// Dedos: lo que espera el primero antes de usar la herramienta (por si llega el segundo), lo que
// puede moverse mientras tanto sin empezar el trazo y hasta cuándo el segundo deshace el trazo.
const kTouchDelay = 90;
const kTouchSlop = 8;
const kTouchUndoWindow = 400;
// Grosor de las reglas (Ver > Reglas).
export const kRuler = 20;

export const ZoomPresets = [0.01, 0.02, 0.03, 0.04, 0.05, 0.06, 0.08, 0.12, 0.16, 0.2, 0.25, 1 / 3, 0.5, 2 / 3, 1, 1.5, 2, 3,
                            4, 5, 6, 8, 10, 12, 14, 16, 20, 24, 28, 32, 40, 48, 56, 64];

export class CanvasView extends EventTarget {
    constructor(canvas, workspace) {
        super();
        this.canvas = canvas;
        this.workspace = workspace;
        // En Android (Kaint.APK y el navegador), sin esperar al compositor: el trazo sigue al dedo con
        // menos retraso.
        const android = !!window.KaintAndroid || /Android/i.test(navigator.userAgent);
        this.android = android;
        // Antes, en Android, sin esperar al compositor (desynchronized): con algunas GPU el lienzo se
        // quedaba congelado mientras se dibujaba (la vista seguía moviéndose por dentro: el zum y la
        // posición de abajo cambiaban, pero no se veía). Ahora, el modo normal. Al volver a la app o
        // al recuperar el contexto, se hace un búfer nuevo y se vuelve a dibujar todo.
        this.ctx = canvas.getContext("2d");
        if (android) {
            const recover = () => {
                if (this.ctx.isContextLost?.())
                    return;
                const w = this.canvas.width;
                this.canvas.width = w;
                this.render();
            };
            document.addEventListener("visibilitychange", () => {
                if (document.visibilityState === "visible")
                    setTimeout(recover, 60);
            });
            window.addEventListener("pageshow", () => setTimeout(recover, 60));
            canvas.addEventListener("contextrestored", recover);
        }
        this.doc = null;
        this.tool = null;
        this.zoom = 1;
        this.origin = { x: 0, y: 0 };
        // Giro de la vista (radianes), alrededor del centro: con dos dedos, como en las aplicaciones de
        // dibujo del móvil. Las coordenadas de "vista" de las herramientas son las de la vista sin
        // girar; las de la pantalla se convierten con screenToView.
        this.rotation = 0;
        this.fitOnResize = true;
        this.pixelGrid = false;
        this.mouse = null;
        this.panning = null;
        this.spaceDown = false;
        this.antsOffset = 0;
        this.overlayAnts = false;
        this.pending = false;
        this.listeners = [];
        this.hScroll = workspace.querySelector(".scrollbar.h");
        this.vScroll = workspace.querySelector(".scrollbar.v");
        this.hRuler = workspace.querySelector("canvas.ruler.h");
        this.vRuler = workspace.querySelector("canvas.ruler.v");
        // Miniatura que acompaña al puntero del sistema (Icons.miniCursor).
        this.miniIcon = document.createElement("canvas");
        this.miniIcon.className = "mini-pointer";
        workspace.appendChild(this.miniIcon);
        this.rulersVisible = !!Settings.get("rulers");
        workspace.classList.toggle("rulers", this.rulersVisible);
        // También el lienzo: mostrar u ocultar las barras de desplazamiento o las reglas le cambia el
        // tamaño sin cambiar el del área de trabajo.
        const observer = new ResizeObserver(() => this.resized());
        observer.observe(workspace);
        observer.observe(canvas);
        this.installEvents();
        this.installScrollbars();
        this.installRotationChip();
        // Barras de desplazamiento (Configuración): en el teléfono, ocultas por defecto (como en las
        // aplicaciones de dibujo del móvil: la imagen se mueve con dos dedos).
        this.applyScrollbarSetting();
        window.addEventListener("kaint-settings", (e) => {
            if (e.detail?.key === "scrollbars" || e.detail?.key === "scrollbarH" || e.detail?.key === "scrollbarV")
                this.applyScrollbarSetting();
        });
        // Las hormigas avanzan 25 píxeles por segundo (una vuelta del patrón en 0,32 s), casi como
        // en Paint.NET, como en Kaint: 1 px cada 40 ms (a 1 px cada 120 ms se arrastraban).
        setInterval(() => this.stepAnts(), 40);
        window.addEventListener("kaint-settings", () => {
            this.clampOrigin();
            this.update();
        });
    }

    // En los teléfonos, el búfer del lienzo como mucho al doble de los píxeles CSS: con 2,75 o 3, como
    // en muchos Android, cada fotograma movía casi el doble de píxeles sin que se note la diferencia.
    get dpr() {
        const d = window.devicePixelRatio || 1;
        return this.android ? Math.min(d, 2) : d;
    }

    // Píxeles CSS por píxel de la imagen.
    get scale() {
        return this.zoom / this.dpr;
    }

    viewSize() {
        return { w: this.canvas.clientWidth, h: this.canvas.clientHeight };
    }

    // De la pantalla (relativa al lienzo) a la vista sin girar, y al revés.
    screenToView(x, y) {
        if (!this.rotation)
            return { x, y };
        const v = this.viewSize(), cx = v.w / 2, cy = v.h / 2;
        const c = Math.cos(-this.rotation), s = Math.sin(-this.rotation);
        return { x: cx + (x - cx) * c - (y - cy) * s, y: cy + (x - cx) * s + (y - cy) * c };
    }

    viewToScreen(x, y) {
        if (!this.rotation)
            return { x, y };
        const v = this.viewSize(), cx = v.w / 2, cy = v.h / 2;
        const c = Math.cos(this.rotation), s = Math.sin(this.rotation);
        return { x: cx + (x - cx) * c - (y - cy) * s, y: cy + (x - cx) * s + (y - cy) * c };
    }

    // Un paso del zum o del desplazamiento suaves por fotograma, hasta llegar.
    startSmooth() {
        if (this.smoothFrame)
            return;
        const step = () => {
            this.smoothFrame = 0;
            let more = false;
            if (this.smoothZoom) {
                const lz = Math.log(this.zoom), lt = Math.log(this.smoothZoom.target);
                if (Math.abs(lt - lz) < 0.003) {
                    this.setZoom(this.smoothZoom.target, this.smoothZoom.anchor);
                    this.smoothZoom = null;
                } else {
                    this.setZoom(Math.exp(lz + (lt - lz) * 0.3), this.smoothZoom.anchor);
                    more = true;
                }
            }
            if (this.smoothScroll) {
                const { x, y } = this.smoothScroll;
                if (Math.abs(x) < 1 && Math.abs(y) < 1) {
                    this.scrollByScreen(x, y);
                    this.smoothScroll = null;
                } else {
                    const sx = x * 0.3, sy = y * 0.3;
                    this.scrollByScreen(sx, sy);
                    this.smoothScroll = { x: x - sx, y: y - sy };
                    more = true;
                }
            }
            if (more)
                this.smoothFrame = requestAnimationFrame(step);
        };
        this.smoothFrame = requestAnimationFrame(step);
    }

    // Un desplazamiento en la pantalla (dedo, rueda, Mano) en la vista sin girar.
    scrollByScreen(dx, dy) {
        if (this.rotation) {
            const c = Math.cos(-this.rotation), s = Math.sin(-this.rotation);
            [dx, dy] = [dx * c - dy * s, dx * s + dy * c];
        }
        this.scrollBy(dx, dy);
    }

    setRotation(angle) {
        // Entre -180° y 180°.
        angle = Math.atan2(Math.sin(angle), Math.cos(angle));
        if (Math.abs(angle) < 1e-6)
            angle = 0;
        if (angle === this.rotation)
            return;
        this.rotation = angle;
        this.update();
        this.updateRotationChip();
        this.dispatchEvent(new Event("rotation"));
    }

    // Con la vista girada, un aviso con el ángulo en una esquina del área de trabajo: al tocarlo, la
    // imagen vuelve derecha (con una animación).
    installRotationChip() {
        const chip = document.createElement("button");
        chip.type = "button";
        chip.className = "rotation-chip";
        chip.addEventListener("pointerdown", (e) => e.stopPropagation());
        chip.addEventListener("click", () => {
            const from = this.rotation;
            if (!from)
                return;
            const start = performance.now(), ms = Settings.get("animations") ? 220 : 0;
            const step = (now) => {
                const t = ms ? Math.min(1, (now - start) / ms) : 1;
                this.setRotation(from * (1 - (1 - (1 - t) ** 3)));
                if (t < 1)
                    requestAnimationFrame(step);
            };
            requestAnimationFrame(step);
        });
        this.workspace.appendChild(chip);
        this.rotationChip = chip;
        this.updateRotationChip();
    }

    updateRotationChip() {
        const chip = this.rotationChip;
        if (!chip)
            return;
        chip.classList.toggle("shown", !!this.rotation);
        const deg = Math.round((this.rotation * 180) / Math.PI);
        chip.textContent = `⟲ ${deg}°`;
        chip.title = deg ? "0°" : "";
    }

    applyScrollbarSetting() {
        const value = Settings.get("scrollbars");
        const phone = matchMedia("(pointer: coarse)").matches && Math.min(screen.width, screen.height) <= 600;
        this.workspace.classList.toggle("no-scrollbars", value === undefined || value === null ? phone : !value);
        // Y cada una por separado (Configuración > Lienzo).
        this.workspace.classList.toggle("no-hscroll", Settings.get("scrollbarH") === false);
        this.workspace.classList.toggle("no-vscroll", Settings.get("scrollbarV") === false);
    }

    imageToView(x, y) {
        return { x: this.origin.x + x * this.scale, y: this.origin.y + y * this.scale };
    }

    viewToImage(x, y) {
        return { x: (x - this.origin.x) / this.scale, y: (y - this.origin.y) / this.scale };
    }

    // --- Documento -------------------------------------------------------------------------

    setDocument(doc) {
        if (this.doc) {
            this.doc.viewState = { zoom: this.zoom, origin: { ...this.origin }, fit: this.fitOnResize };
            for (const [type, fn] of this.listeners)
                this.doc.removeEventListener(type, fn);
        }
        this.listeners = [];
        this.doc = doc;
        if (!doc) {
            this.update();
            return;
        }
        const on = (type, fn) => {
            doc.addEventListener(type, fn);
            this.listeners.push([type, fn]);
        };
        on("pixels", (e) => {
            this.noteLayerChange(e.detail.layer, e.detail.rect);
            this.invalidate(e.detail.rect);
        });
        on("layers", () => this.invalidate(null));
        on("selection", () => this.update());
        // Deshacer y rehacer cambian lo que hay bajo el puntero (el cuadro de la selección, la forma
        // que se edita): la herramienta vuelve a elegir su cursor sin esperar a que se mueva el ratón.
        on("history", () => setTimeout(() => this.refreshToolCursor(), 0));
        on("size", () => {
            doc.compositeCanvas = null;
            this.clampOrigin();
            this.update();
            this.emitZoom();
        });
        if (!doc.compositeCanvas)
            this.invalidate(null);
        if (doc.viewState) {
            this.zoom = doc.viewState.zoom;
            this.origin = { ...doc.viewState.origin };
            this.fitOnResize = doc.viewState.fit;
            this.clampOrigin();
        } else {
            this.zoomToWindow();
        }
        this.update();
        this.emitZoom();
    }

    invalidate(rect) {
        const doc = this.doc;
        if (!doc)
            return;
        const full = { x: 0, y: 0, w: doc.width, h: doc.height };
        doc.compositeDirty = rect ? unionRect(doc.compositeDirty, clampRect(rect, doc.width, doc.height)) : full;
        this.update();
    }

    updateComposite() {
        const doc = this.doc;
        if (!doc.compositeCanvas || doc.compositeCanvas.width !== doc.width || doc.compositeCanvas.height !== doc.height) {
            doc.compositeCanvas = createCanvas(doc.width, doc.height);
            doc.compositeDirty = { x: 0, y: 0, w: doc.width, h: doc.height };
        }
        const dirty = doc.compositeDirty;
        if (dirty && dirty.w > 0 && dirty.h > 0) {
            const ctx = context(doc.compositeCanvas);
            this.compositeLayers(doc, ctx, dirty);
            // Con otro perfil de color, la imagen se ve convertida a sRGB (como Kaint).
            if (doc.colorProfile && !isSrgb(doc.colorProfile)) {
                const part = ctx.getImageData(dirty.x, dirty.y, dirty.w, dirty.h);
                transformPixels(part.data, doc.colorProfile, null);
                ctx.putImageData(part, dirty.x, dirty.y);
            }
            this.updateDisplay(doc, dirty);
        }
        doc.compositeDirty = null;
    }

    // La composición de las capas para la vista, como Document.composite, pero con las capas de
    // debajo de la activa ya compuestas (y las de encima, si son todas normales: así se pueden
    // juntar): al pintar en una imagen con muchas capas, cada fotograma compone tres lienzos en vez
    // de todas las capas (lo que más tardaba en el teléfono).
    compositeLayers(doc, ctx, rect) {
        const layers = doc.layers, focus = doc.activeLayer, at = layers.indexOf(focus);
        if (layers.length < 4 || at < 0 || (doc.preview && doc.preview.layer !== focus)) {
            this.layerCache = null;
            doc.composite(ctx, rect);
            return;
        }
        const key = `${at}|${layers.map((l) => `${l.id}:${l.visible ? 1 : 0}:${l.opacity}:${l.blend}`).join(",")}`;
        let c = this.layerCache;
        if (!c || c.doc !== doc || c.key !== key || c.w !== doc.width || c.h !== doc.height || c.focus !== focus) {
            const full = { x: 0, y: 0, w: doc.width, h: doc.height };
            const aboveNormal = layers.slice(at + 1).every((l) => !l.visible || l.blend === "normal");
            c = this.layerCache = { doc, key, focus, w: doc.width, h: doc.height, below: createCanvas(doc.width, doc.height),
                                    above: aboveNormal ? createCanvas(doc.width, doc.height) : null, dirtyBelow: full, dirtyAbove: full };
        }
        const refresh = (canvas, from, to, r) => {
            const g = context(canvas);
            g.clearRect(r.x, r.y, r.w, r.h);
            for (let i = from; i < to; i++)
                if (layers[i].visible)
                    drawBlended(g, layers[i].canvas, layers[i].blend, layers[i].opacity, r);
        };
        if (c.dirtyBelow) {
            refresh(c.below, 0, at, clampRect(c.dirtyBelow, doc.width, doc.height));
            c.dirtyBelow = null;
        }
        if (c.above && c.dirtyAbove) {
            refresh(c.above, at + 1, layers.length, clampRect(c.dirtyAbove, doc.width, doc.height));
            c.dirtyAbove = null;
        }
        ctx.clearRect(rect.x, rect.y, rect.w, rect.h);
        ctx.drawImage(c.below, rect.x, rect.y, rect.w, rect.h, rect.x, rect.y, rect.w, rect.h);
        if (focus.visible)
            drawBlended(ctx, doc.preview?.layer === focus ? doc.preview.canvas : focus.canvas, focus.blend, focus.opacity, rect);
        if (c.above) {
            ctx.drawImage(c.above, rect.x, rect.y, rect.w, rect.h, rect.x, rect.y, rect.w, rect.h);
        } else {
            for (let i = at + 1; i < layers.length; i++)
                if (layers[i].visible)
                    drawBlended(ctx, layers[i].canvas, layers[i].blend, layers[i].opacity, rect);
        }
    }

    // Una capa cambió: la composición guardada de las de debajo o de encima de la activa se rehace en
    // esa zona (los cambios de la activa no la tocan).
    noteLayerChange(layer, rect) {
        const c = this.layerCache;
        if (!c || layer === c.focus)
            return;
        const r = rect || { x: 0, y: 0, w: c.w, h: c.h };
        const i = layer ? c.doc.layers.indexOf(layer) : -1, at = c.doc.layers.indexOf(c.focus);
        if (layer && i < 0) {
            this.layerCache = null;
            return;
        }
        if (!layer || i < at)
            c.dirtyBelow = unionRect(c.dirtyBelow, r);
        if (!layer || i > at)
            c.dirtyAbove = unionRect(c.dirtyAbove, r);
    }

    // Lo que se dibuja en pantalla: una copia de la composición en un lienzo acelerado (la
    // composición, para leer y escribir píxeles, vive en la memoria del procesador, y dibujarla en
    // cada fotograma la volvía a subir entera a la GPU mientras se pintaba) y, al alejar el zum,
    // sus reducciones a la mitad, a un cuarto... (como los mipmaps): se escala desde la más cercana
    // en vez de desde la imagen entera. Solo se copia y se reduce la zona que cambia.
    updateDisplay(doc, rect) {
        const source = doc.compositeCanvas;
        let d = doc.display;
        if (!d || d.source !== source) {
            const canvas = document.createElement("canvas");
            canvas.width = source.width;
            canvas.height = source.height;
            d = doc.display = { source, canvas, ctx: canvas.getContext("2d"), levels: [] };
            rect = { x: 0, y: 0, w: source.width, h: source.height };
        }
        const part = context(source).getImageData(rect.x, rect.y, rect.w, rect.h);
        d.ctx.putImageData(part, rect.x, rect.y);
        for (const level of d.levels)
            if (level)
                level.dirty = unionRect(level.dirty, rect);
    }

    // La reducción 'k' (0: la imagen entera), al día.
    displayLevel(doc, k) {
        const d = doc.display;
        if (!d)
            return doc.compositeCanvas;
        let prev = d.canvas;
        for (let i = 1; i <= k; i++) {
            const w = Math.max(1, Math.ceil(prev.width / 2)), h = Math.max(1, Math.ceil(prev.height / 2));
            let level = d.levels[i];
            if (!level) {
                const canvas = document.createElement("canvas");
                canvas.width = w;
                canvas.height = h;
                level = d.levels[i] = { canvas, ctx: canvas.getContext("2d"), dirty: { x: 0, y: 0, w: d.canvas.width, h: d.canvas.height } };
            }
            if (level.dirty) {
                // La zona (en píxeles de la imagen) en los de esta reducción, desde la anterior.
                const s = 2 ** i, r = level.dirty;
                const x0 = Math.max(0, Math.floor(r.x / s)), y0 = Math.max(0, Math.floor(r.y / s));
                const x1 = Math.min(w, Math.ceil((r.x + r.w) / s)), y1 = Math.min(h, Math.ceil((r.y + r.h) / s));
                if (x1 > x0 && y1 > y0) {
                    const sw = Math.min(prev.width - x0 * 2, (x1 - x0) * 2), sh = Math.min(prev.height - y0 * 2, (y1 - y0) * 2);
                    const c = level.ctx;
                    c.clearRect(x0, y0, x1 - x0, y1 - y0);
                    c.imageSmoothingEnabled = true;
                    c.imageSmoothingQuality = "medium";
                    c.drawImage(prev, x0 * 2, y0 * 2, sw, sh, x0, y0, sw / 2, sh / 2);
                }
                level.dirty = null;
            }
            prev = level.canvas;
        }
        return prev;
    }

    // --- Zum y desplazamiento --------------------------------------------------------------

    emitZoom() {
        this.updateCursor();
        this.dispatchEvent(new Event("zoom"));
    }

    // Límites del origen como en Kaint: con overscroll (Configuración), la imagen se puede llevar
    // hasta que su borde llega al centro de la vista; si no, centrada si cabe o con un margen.
    originLimits(content, view) {
        if (Settings.get("overscroll") !== false)
            return [view / 2 - content, view / 2];
        if (content + 2 * kMargin <= view)
            return [(view - content) / 2, (view - content) / 2];
        return [view - content - kMargin, kMargin];
    }

    clampOrigin() {
        if (!this.doc)
            return;
        const v = this.viewSize();
        const clampAxis = (pos, content, view) => {
            const [lo, hi] = this.originLimits(content, view);
            return Math.min(hi, Math.max(lo, pos));
        };
        this.origin.x = Math.round(clampAxis(this.origin.x, this.doc.width * this.scale, v.w));
        this.origin.y = Math.round(clampAxis(this.origin.y, this.doc.height * this.scale, v.h));
        this.updateScrollbars();
    }

    setZoom(zoom, anchor = null) {
        if (!this.doc)
            return;
        zoom = Math.min(64, Math.max(0.01, zoom));
        const v = this.viewSize();
        const a = anchor || { x: v.w / 2, y: v.h / 2 };
        const img = this.viewToImage(a.x, a.y);
        this.zoom = zoom;
        this.origin = { x: a.x - img.x * this.scale, y: a.y - img.y * this.scale };
        this.fitOnResize = false;
        this.clampOrigin();
        this.update();
        this.emitZoom();
    }

    zoomIn(anchor = null) {
        // (Durante el zum suave, desde el destino: varios toques seguidos se suman.)
        const from = this.smoothZoom?.target ?? this.zoom;
        const next = ZoomPresets.find((z) => z > from * 1.0001);
        this.zoomStepTo(next ?? 64, anchor);
    }

    zoomOut(anchor = null) {
        const from = this.smoothZoom?.target ?? this.zoom;
        const prev = [...ZoomPresets].reverse().find((z) => z < from * 0.9999);
        this.zoomStepTo(prev ?? 0.01, anchor);
    }

    // El zum de los botones: animado con el zum suave (Configuración).
    zoomStepTo(z, anchor) {
        if (Settings.get("smoothNavigation") !== true || !this.doc || this.rotation) {
            this.setZoom(z, anchor);
            return;
        }
        this.smoothZoom = { target: z, anchor };
        this.smoothScroll = null;
        this.startSmooth();
    }

    fitZoom() {
        const v = this.viewSize();
        if (!this.doc || v.w <= 0 || v.h <= 0)
            return 1;
        const z = Math.min((v.w - 2 * kMargin) / this.doc.width, (v.h - 2 * kMargin) / this.doc.height) * this.dpr;
        return Math.min(1, Math.max(0.01, z));
    }

    zoomToWindow() {
        if (!this.doc)
            return;
        this.setRotation(0);
        this.zoom = this.fitZoom();
        this.origin = { x: -1e9, y: -1e9 };
        this.clampOrigin();
        const v = this.viewSize();
        this.origin.x = Math.round((v.w - this.doc.width * this.scale) / 2);
        this.origin.y = Math.round((v.h - this.doc.height * this.scale) / 2);
        this.clampOrigin();
        this.fitOnResize = true;
        this.update();
        this.emitZoom();
    }

    // Como en Paint.NET (y Kaint): la imagen como la deja «Zum a ventana» (al 100 % si cabe, si no
    // ajustada) y centrada. Así no hay barras de desplazamiento y el botón cambia de icono.
    atWindowZoom() {
        if (!this.doc || this.rotation)
            return false;
        const z = this.fitZoom();
        if (Math.abs(this.zoom - z) > z * 1e-6)
            return false;
        const v = this.viewSize();
        const cx = (v.w - this.doc.width * this.scale) / 2, cy = (v.h - this.doc.height * this.scale) / 2;
        return Math.abs(this.origin.x - cx) <= 1 && Math.abs(this.origin.y - cy) <= 1;
    }

    // El botón: a la ventana; si ya está así (sin tocar nada desde entonces), a la vista de antes.
    toggleZoomToWindow() {
        if (!this.doc)
            return;
        if (this.beforeFit && this.atWindowZoom()) {
            const { zoom, center } = this.beforeFit;
            this.beforeFit = null;
            this.setZoom(zoom);
            this.centerOn(center.x, center.y);
            this.emitZoom();
            return;
        }
        if (this.atWindowZoom()) {
            this.beforeFit = null;
            return;
        }
        const v = this.viewSize();
        this.beforeFit = { zoom: this.zoom, center: this.viewToImage(v.w / 2, v.h / 2) };
        this.zoomToWindow();
    }

    zoomToRect(r) {
        if (!this.doc || r.w <= 0 || r.h <= 0)
            return;
        // Justo ese rectángulo, sin margen: llena la vista a lo ancho o a lo alto y queda centrado.
        const v = this.viewSize();
        this.setZoom(Math.min(v.w / r.w, v.h / r.h) * this.dpr);
        this.centerOn(r.x + r.w / 2, r.y + r.h / 2);
    }

    centerOn(x, y) {
        const v = this.viewSize();
        this.origin = { x: v.w / 2 - x * this.scale, y: v.h / 2 - y * this.scale };
        this.clampOrigin();
        this.update();
    }

    scrollBy(dx, dy) {
        this.origin.x -= dx;
        this.origin.y -= dy;
        this.fitOnResize = false;
        this.clampOrigin();
        this.update();
    }

    resized() {
        const dpr = this.dpr, v = this.viewSize();
        this.canvas.width = Math.max(1, Math.round(v.w * dpr));
        this.canvas.height = Math.max(1, Math.round(v.h * dpr));
        if (this.doc && this.fitOnResize)
            this.zoomToWindow();
        else
            this.clampOrigin();
        this.render();
    }

    // El color del área de trabajo (--workspace del tema): getComputedStyle en cada fotograma obligaba
    // al navegador a recalcular los estilos. Se vuelve a leer cuando cambian las clases o el estilo
    // de la página (el tema).
    workspaceColor() {
        const root = document.documentElement;
        const key = `${root.className}|${root.getAttribute("style") ?? ""}`;
        if (key !== this.workspaceKey) {
            this.workspaceKey = key;
            this.workspaceFill = getComputedStyle(root).getPropertyValue("--workspace").trim() || "#cfcfcf";
        }
        return this.workspaceFill;
    }

    // El patrón del damero, el mismo mientras no cambie el brillo.
    checker(ctx) {
        const brightness = Settings.get("checkerBrightness");
        if (!this.checkerFill || this.checkerBrightness !== brightness) {
            this.checkerBrightness = brightness;
            this.checkerFill = checkerPattern(ctx, brightness);
        }
        return this.checkerFill;
    }

    // --- Barras de desplazamiento ----------------------------------------------------------

    installScrollbars() {
        for (const [bar, horizontal] of [[this.hScroll, true], [this.vScroll, false]]) {
            const thumb = bar.querySelector(".thumb");
            let start = null;
            const at = (e) => (horizontal ? e.clientX : e.clientY);
            // Lo que se mueve el origen por cada píxel que se mueve el pulgar (lo inverso de
            // updateScrollbars): así el pulgar se queda justo bajo el ratón o el dedo.
            const ratio = () => {
                const v = this.viewSize(), view = horizontal ? v.w : v.h;
                const [lo, hi] = this.originLimits((horizontal ? this.doc.width : this.doc.height) * this.scale, view);
                const track = horizontal ? bar.clientWidth : bar.clientHeight;
                const size = horizontal ? thumb.offsetWidth : thumb.offsetHeight;
                return (hi - lo) / Math.max(1, track - size);
            };
            const moveTo = (origin, delta) => {
                if (horizontal) this.origin.x = origin.x - delta;
                else this.origin.y = origin.y - delta;
                this.fitOnResize = false;
                this.clampOrigin();
                this.update();
            };
            const begin = (e) => {
                e.preventDefault();
                this.stopInertia();
                bar.setPointerCapture(e.pointerId);
                start = { pos: at(e), origin: { ...this.origin }, id: e.pointerId };
                bar.classList.add("dragging");
            };
            const end = () => {
                start = null;
                bar.classList.remove("dragging");
            };
            bar.addEventListener("pointerdown", (e) => {
                if (!this.doc || e.button !== 0)
                    return;
                if (e.target === thumb) {
                    begin(e);
                    return;
                }
                const r = thumb.getBoundingClientRect();
                // Con el dedo, el pulgar salta bajo él y se sigue arrastrando (acertar en una barra
                // estrecha con el dedo cuesta); con el ratón, como siempre, una página.
                if (e.pointerType !== "mouse" && thumb.style.display !== "none") {
                    const center = horizontal ? (r.left + r.right) / 2 : (r.top + r.bottom) / 2;
                    moveTo({ ...this.origin }, (at(e) - center) * ratio());
                    begin(e);
                    return;
                }
                const before = horizontal ? e.clientX < r.left : e.clientY < r.top;
                const page = (horizontal ? this.viewSize().w : this.viewSize().h) * 0.9;
                horizontal ? this.scrollBy(before ? -page : page, 0) : this.scrollBy(0, before ? -page : page);
            });
            bar.addEventListener("pointermove", (e) => {
                if (!start || e.pointerId !== start.id || !this.doc)
                    return;
                moveTo(start.origin, (at(e) - start.pos) * ratio());
            });
            bar.addEventListener("pointerup", end);
            bar.addEventListener("pointercancel", end);
            bar.addEventListener("lostpointercapture", end);
        }
    }

    updateScrollbars() {
        const v = this.viewSize();
        const atWindow = this.atWindowZoom();
        if (atWindow !== this.lastAtWindow) {
            this.lastAtWindow = atWindow;
            this.dispatchEvent(new Event("zoom"));
        }
        for (const [bar, horizontal] of [[this.hScroll, true], [this.vScroll, false]]) {
            const thumb = bar.querySelector(".thumb");
            // Sin imagen, o con la vista como la deja «Zum a ventana»: sin barras.
            if (!this.doc || atWindow) {
                thumb.style.display = "none";
                continue;
            }
            // Como las barras de Kaint: recorren todo lo que se puede desplazar el origen.
            const view = horizontal ? v.w : v.h;
            const [lo, hi] = this.originLimits((horizontal ? this.doc.width : this.doc.height) * this.scale, view);
            const track = horizontal ? bar.clientWidth : bar.clientHeight;
            if (hi - lo < 1) {
                thumb.style.display = "none";
                continue;
            }
            const total = hi - lo + view;
            const pos = hi - (horizontal ? this.origin.x : this.origin.y);
            const size = Math.max(24, (track * view) / total);
            const at = Math.min(track - size, Math.max(0, (pos / (hi - lo)) * (track - size)));
            thumb.style.display = "block";
            if (horizontal) { thumb.style.left = `${at}px`; thumb.style.width = `${size}px`; }
            else { thumb.style.top = `${at}px`; thumb.style.height = `${size}px`; }
        }
    }

    // --- Dibujo ----------------------------------------------------------------------------

    // Un dibujo en el próximo fotograma. Si el navegador deja de dar fotogramas (requestAnimationFrame
    // se para en algunas WebView de Android con poca memoria o al volver de otra app), el lienzo no
    // se queda congelado: pasado un momento se dibuja igual.
    update() {
        if (this.pending && performance.now() - this.pendingAt < 250)
            return;
        this.pending = true;
        this.pendingAt = performance.now();
        const token = (this.frameToken = (this.frameToken || 0) + 1);
        const run = () => {
            if (token !== this.frameToken || !this.pending)
                return;
            this.pending = false;
            clearTimeout(this.frameFallback);
            try {
                this.render();
            } catch (err) {
                console.error(err);
            }
        };
        requestAnimationFrame(run);
        clearTimeout(this.frameFallback);
        this.frameFallback = setTimeout(run, 300);
    }

    // La imagen tal como se ve, recortada a la vista y en coordenadas del área de trabajo: las
    // ventanas flotantes miran si la tapan (translucidez solo sobre la imagen). Solo se avisa si
    // cambió.
    reportImageRect(r, v) {
        let rect = null;
        if (r) {
            const x0 = Math.max(0, r.x), y0 = Math.max(0, r.y), x1 = Math.min(v.w, r.x + r.w), y1 = Math.min(v.h, r.y + r.h);
            if (x1 > x0 && y1 > y0)
                rect = { x: x0 + this.canvas.offsetLeft, y: y0 + this.canvas.offsetTop, w: x1 - x0, h: y1 - y0 };
        }
        const key = rect ? `${Math.round(rect.x)},${Math.round(rect.y)},${Math.round(rect.w)},${Math.round(rect.h)}` : "";
        if (key === this.imageRectKey)
            return;
        this.imageRectKey = key;
        this.onImageRect?.(rect);
    }

    stepAnts() {
        const selection = this.doc && !this.doc.selection.isEmpty();
        if (!selection && !this.overlayAnts)
            return;
        this.antsOffset = (this.antsOffset + 1) % 8;
        // (Las hormigas no cuentan como movimiento: con ellas, la imagen no se vería siempre con la
        // calidad rápida.)
        if (!this.pending)
            this.antsOnly = true;
        this.update();
    }

    render() {
        const ctx = this.ctx, dpr = this.dpr, v = this.viewSize();
        ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
        // Con una imagen o un vídeo de fondo (tema personalizado), alrededor de la imagen se ve la
        // capa de detrás (Background.js).
        if (document.documentElement.classList.contains("workspace-media")) {
            ctx.clearRect(0, 0, v.w, v.h);
        } else {
            ctx.fillStyle = this.workspaceColor();
            ctx.fillRect(0, 0, v.w, v.h);
        }
        const doc = this.doc;
        if (!doc) {
            this.updateScrollbars();
            this.renderRulers();
            this.reportImageRect(null, v);
            return;
        }
        this.updateComposite();
        // Mientras algo se mueve (dedos, zum, rueda, un trazo: un fotograma tras otro), el escalado
        // rápido; al pararse, se vuelve a dibujar con el de calidad alta. El de calidad alta de una
        // imagen grande en cada fotograma era lo que más tardaba.
        const now = performance.now();
        if (!this.antsOnly) {
            const moving = now - (this.lastRenderAt || -1e9) < 120;
            this.lastRenderAt = now;
            this.moving = moving;
            clearTimeout(this.settleTimer);
            if (moving)
                this.settleTimer = setTimeout(() => {
                    this.lastRenderAt = -1e9;
                    this.moving = false;
                    this.update();
                }, 160);
        }
        this.antsOnly = false;
        const x = this.origin.x, y = this.origin.y, w = doc.width * this.scale, h = doc.height * this.scale;
        this.reportImageRect({ x, y, w, h }, v);
        // Con la vista girada, todo lo de encima (imagen, selección, herramientas) se dibuja girado
        // alrededor del centro.
        if (this.rotation) {
            ctx.translate(v.w / 2, v.h / 2);
            ctx.rotate(this.rotation);
            ctx.translate(-v.w / 2, -v.h / 2);
        }
        // Lo que se ve de la vista sin girar (con el giro, el rectángulo que la contiene).
        const reach = this.rotation ? Math.hypot(v.w, v.h) / 2 : 0;
        const view0 = { x: this.rotation ? v.w / 2 - reach : 0, y: this.rotation ? v.h / 2 - reach : 0 };
        const view1 = { x: this.rotation ? v.w / 2 + reach : v.w, y: this.rotation ? v.h / 2 + reach : v.h };
        // Lo visible de la imagen (con un margen para la sombra): con mucho zum, la sombra y el damero
        // de toda la imagen (miles de píxeles fuera de la vista) costaban en cada fotograma.
        const vx0 = Math.max(x, view0.x - 24), vy0 = Math.max(y, view0.y - 24);
        const vx1 = Math.min(x + w, view1.x + 24), vy1 = Math.min(y + h, view1.y + 24);
        // Sombra bajo el lienzo, como Paint.NET: unos marcos cada vez más claros, como la de Kaint
        // (el desenfoque de una sombra del tamaño de la vista en cada fotograma costaba mucho al
        // girar o pellizcar).
        if (Settings.get("dropShadow") && vx1 > vx0 && vy1 > vy0) {
            ctx.save();
            ctx.lineWidth = 1;
            for (let i = 1; i <= 6; i++) {
                ctx.strokeStyle = `rgba(0,0,0,${(0.3 * (7 - i)) / 6})`;
                ctx.strokeRect(vx0 - i + 1.5, vy0 - i + 2.5, vx1 - vx0 + 2 * i - 2, vy1 - vy0 + 2 * i - 2);
            }
            ctx.restore();
        }
        ctx.save();
        ctx.beginPath();
        ctx.rect(x, y, w, h);
        ctx.clip();
        ctx.fillStyle = this.checker(ctx);
        ctx.save();
        ctx.translate(Math.round(x), Math.round(y));
        // (El damero empieza en la esquina de la imagen; solo se pinta lo que se ve.)
        const cx0 = Math.max(0, Math.floor((view0.x - x) / 16) * 16), cy0 = Math.max(0, Math.floor((view0.y - y) / 16) * 16);
        ctx.fillRect(cx0, cy0, Math.max(0, Math.min(w + 1, view1.x - x + 16) - cx0), Math.max(0, Math.min(h + 1, view1.y - y + 16) - cy0));
        ctx.restore();
        // Al alejar, desde la reducción más cercana que aún tenga al menos la resolución de la pantalla.
        const device = this.scale * this.dpr;
        const level = device < 1 ? Math.max(0, Math.floor(Math.log2(1 / device))) : 0;
        // (Girada, suavizada solo si se pide en Ver, como en Kaint: si no, el pixel art se ve nítido.)
        ctx.imageSmoothingEnabled = this.zoom < 1 || (!!this.rotation && Settings.get("smoothRotation") === true);
        ctx.imageSmoothingQuality = this.moving ? "low" : "high";
        ctx.drawImage(this.displayLevel(doc, level), x, y, w, h);
        ctx.restore();
        if (this.pixelGrid && this.zoom >= 2)
            this.drawPixelGrid(ctx, v);
        this.drawSelection(ctx);
        this.renderRulers();
        if (this.tool && !this.layer3d?.routes(this.tool)) {
            ctx.save();
            this.tool.paintOverlay?.(ctx, this);
            ctx.restore();
            const diameter = this.tool.brushDiameter?.() ?? 0;
            if (diameter > 0 && this.mouse && !this.panning && !this.outlineInCursor) {
                const r = (diameter * this.scale) / 2;
                if (r >= 2) {
                    ctx.beginPath();
                    ctx.arc(this.mouse.vx, this.mouse.vy, r + 1, 0, Math.PI * 2);
                    ctx.strokeStyle = "rgba(255,255,255,0.75)";
                    ctx.lineWidth = 1;
                    ctx.stroke();
                    ctx.beginPath();
                    ctx.arc(this.mouse.vx, this.mouse.vy, r, 0, Math.PI * 2);
                    ctx.strokeStyle = "rgba(0,0,0,0.75)";
                    ctx.stroke();
                }
            }
        }
        this.drawRemotePointers(ctx);
        this.updateScrollbars();
    }

    // Punteros de los demás participantes de la sesión colaborativa: un triángulo de su color y, al
    // lado, su nombre con el icono de su herramienta.
    drawRemotePointers(ctx) {
        const list = this.remotePointers;
        if (!list?.length)
            return;
        this.pointerIcons ??= new Map();
        const iconFor = (name) => {
            if (!name)
                return null;
            if (!this.pointerIcons.has(name)) {
                const element = icon(name, 16);
                if (element.tagName === "IMG" && !element.complete)
                    element.addEventListener("load", () => this.update(), { once: true });
                this.pointerIcons.set(name, element);
            }
            const element = this.pointerIcons.get(name);
            return element.tagName === "SPAN" || (element.tagName === "IMG" && !element.complete) ? null : element;
        };
        ctx.save();
        // Primero, debajo de todos los punteros, lo que cada uno está dibujando (un esbozo: el cambio de
        // verdad llega al terminar).
        for (const p of list) {
            const live = p.live;
            if (!live?.kind || !live.path?.length)
                continue;
            const erase = !live.color;
            const width = Math.max(1, live.size * this.scale);
            ctx.save();
            ctx.globalAlpha = erase ? 0.45 : 0.85;
            ctx.strokeStyle = ctx.fillStyle = erase ? p.color : live.color;
            ctx.lineCap = ctx.lineJoin = "round";
            ctx.lineWidth = live.kind === 1 ? width : Math.max(1.5, Math.min(width, 6));
            if (erase)
                ctx.setLineDash([6, 4]);
            const pts = live.path.map((q) => this.imageToView(q.x, q.y));
            const a = pts[0], b = pts[pts.length - 1];
            ctx.beginPath();
            if (live.kind === 2) {
                ctx.moveTo(a.x, a.y);
                ctx.lineTo(b.x, b.y);
                ctx.stroke();
            } else if (live.kind === 3) {
                ctx.strokeRect(Math.min(a.x, b.x), Math.min(a.y, b.y), Math.abs(b.x - a.x), Math.abs(b.y - a.y));
            } else if (pts.length === 1) {
                ctx.arc(a.x, a.y, width / 2, 0, Math.PI * 2);
                ctx.fill();
            } else {
                ctx.moveTo(a.x, a.y);
                for (let i = 1; i < pts.length; i++)
                    ctx.lineTo(pts[i].x, pts[i].y);
                ctx.stroke();
            }
            ctx.restore();
        }
        const font = getComputedStyle(document.documentElement).getPropertyValue("--font").trim() || "sans-serif";
        ctx.font = `12px ${font}`;
        ctx.textBaseline = "middle";
        ctx.lineJoin = "round";
        for (const p of list) {
            const v = this.imageToView(p.x, p.y);
            const arrow = new Path2D();
            arrow.moveTo(v.x, v.y);
            arrow.lineTo(v.x, v.y + 16);
            arrow.lineTo(v.x + 4.4, v.y + 12.2);
            arrow.lineTo(v.x + 11.5, v.y + 11.5);
            arrow.closePath();
            ctx.save();
            ctx.translate(1, 1);
            ctx.strokeStyle = "rgba(0,0,0,0.25)";
            ctx.lineWidth = 3;
            ctx.stroke(arrow);
            ctx.restore();
            ctx.fillStyle = p.color;
            ctx.strokeStyle = "#ffffff";
            ctx.lineWidth = 1.5;
            ctx.fill(arrow);
            ctx.stroke(arrow);
            const image = iconFor(p.tool);
            const h = 18, w = 4 + (image ? 19 : 0) + ctx.measureText(p.name).width + 6;
            const x = v.x + 10, y = v.y + 16;
            ctx.beginPath();
            if (ctx.roundRect) ctx.roundRect(x, y, w, h, 4); else ctx.rect(x, y, w, h);
            ctx.fillStyle = p.color;
            ctx.fill();
            ctx.strokeStyle = "#ffffff";
            ctx.lineWidth = 1;
            ctx.stroke();
            let tx = x + 4;
            if (image) {
                ctx.fillStyle = "rgba(255,255,255,0.92)";
                ctx.beginPath();
                if (ctx.roundRect) ctx.roundRect(tx - 1, y, 18, 18, 3); else ctx.rect(tx - 1, y, 18, 18);
                ctx.fill();
                ctx.drawImage(image, tx, y + 1, 16, 16);
                tx += 19;
            }
            const c = p.color.replace("#", "");
            const gray = (parseInt(c.slice(0, 2), 16) * 11 + parseInt(c.slice(2, 4), 16) * 16 + parseInt(c.slice(4, 6), 16) * 5) / 32;
            ctx.fillStyle = gray > 165 ? "#000000" : "#ffffff";
            ctx.fillText(p.name, tx, y + h / 2 + 0.5);
            if (p.bubble)
                this.drawBubble(ctx, v, p.bubble, p.color);
        }
        ctx.restore();
    }

    // Su último mensaje del chat: un globo encima del puntero, con un pico hacia él (hasta 5 líneas).
    drawBubble(ctx, v, text, color) {
        const maxWidth = 240, lineHeight = 16, lines = [];
        let line = "";
        for (const word of text.split(/\s+/)) {
            const next = line ? `${line} ${word}` : word;
            if (ctx.measureText(next).width > maxWidth && line) {
                lines.push(line);
                line = word;
            } else {
                line = next;
            }
        }
        if (line)
            lines.push(line);
        if (lines.length > 5) {
            lines.length = 5;
            lines[4] += "…";
        }
        const w = Math.min(maxWidth, Math.max(...lines.map((l) => ctx.measureText(l).width))) + 16;
        const h = lines.length * lineHeight + 10;
        const x = v.x + 4, y = v.y - 12 - h;
        ctx.save();
        // Un solo contorno con la cola (antes, el globo y la cola eran dos figuras y se veía la línea
        // del borde entre ellas).
        const r = 8;
        ctx.beginPath();
        ctx.moveTo(x + r, y);
        ctx.arcTo(x + w, y, x + w, y + h, r);
        ctx.arcTo(x + w, y + h, x, y + h, r);
        ctx.lineTo(x + 22, y + h);
        ctx.lineTo(v.x + 2, v.y - 2);
        ctx.lineTo(x + 10, y + h);
        ctx.arcTo(x, y + h, x, y, r);
        ctx.arcTo(x, y, x + w, y, r);
        ctx.closePath();
        ctx.shadowColor = "rgba(0,0,0,0.25)";
        ctx.shadowBlur = 4;
        ctx.shadowOffsetY = 1;
        ctx.fillStyle = "rgba(255,255,255,0.96)";
        ctx.fill();
        ctx.shadowColor = "transparent";
        ctx.strokeStyle = color;
        ctx.lineWidth = 1.5;
        ctx.stroke();
        ctx.fillStyle = "#141414";
        ctx.textBaseline = "top";
        lines.forEach((l, i) => ctx.fillText(l, x + 8, y + 6 + i * lineHeight, maxWidth));
        ctx.restore();
    }

    // --- Desplazamiento automático ------------------------------------------------------------

    // Como en Kaint: al arrastrar con una herramienta junto al borde (o fuera) de la vista, se
    // desplaza más deprisa cuanto más lejos esté el puntero.
    updateAutoScroll(te, buttons) {
        const tool = this.tool;
        if (!buttons || !Settings.get("autoScroll") || !tool || tool.id === "pan" || tool.id === "zoom" || this.panning) {
            this.stopAutoScroll();
            return;
        }
        const v = this.viewSize(), margin = 20;
        const axis = (p, size) => (p < margin ? -(margin - p) : p > size - margin ? p - (size - margin) : 0);
        const clamp = (d) => Math.max(-40, Math.min(40, d * 0.6));
        this.autoScroll = { dx: clamp(axis(te.vx, v.w)), dy: clamp(axis(te.vy, v.h)), event: te };
        if (!this.autoScroll.dx && !this.autoScroll.dy) {
            this.stopAutoScroll();
            return;
        }
        if (!this.autoScrollTimer)
            this.autoScrollTimer = setInterval(() => this.autoScrollStep(), 16);
    }

    autoScrollStep() {
        const a = this.autoScroll;
        if (!a || !this.doc || !this.tool) {
            this.stopAutoScroll();
            return;
        }
        const before = { ...this.origin };
        this.scrollBy(a.dx, a.dy);
        if (before.x === this.origin.x && before.y === this.origin.y)
            return;
        const p = this.viewToImage(a.event.vx, a.event.vy);
        this.tool.onPointerMove?.({ ...a.event, x: p.x, y: p.y });
    }

    // La vista se movió (rueda) bajo el puntero mientras se arrastra con una herramienta: le
    // llega la nueva posición en la imagen, como si se hubiera movido el ratón.
    followPointer(view) {
        const te = this.dragEvent;
        if (!te || !this.tool || this.panning)
            return;
        const p = this.viewToImage(view.x, view.y);
        this.dragEvent = { ...te, vx: view.x, vy: view.y, x: p.x, y: p.y };
        this.tool.onPointerMove?.(this.dragEvent);
        this.update();
    }

    stopAutoScroll() {
        clearInterval(this.autoScrollTimer);
        this.autoScrollTimer = null;
        this.autoScroll = null;
    }

    // --- Reglas ------------------------------------------------------------------------------

    setRulersVisible(on) {
        this.rulersVisible = on;
        Settings.set("rulers", on);
        this.workspace.classList.toggle("rulers", on);
        this.resized();
        this.dispatchEvent(new Event("rulers"));
    }

    // Como las de paint.js (Configuración > Lienzo): oscuras, con una marca corta y el número cada
    // 1, 2, 5, 10, 20, 40... píxeles (al menos 35 px entre marcas), o del color de la barra de
    // herramientas con marcas intermedias. Resaltan la selección y la posición del cursor.
    renderRulers() {
        if (!this.rulersVisible)
            return;
        // 0: según el tema (oscura con los temas oscuros); 1: del color de la barra; 2: oscura.
        const style = Settings.get("rulerStyle");
        // 3: como la de Paint.NET 5 (Kaint: Ruler::Style::PaintNet).
        if (style === 3) {
            this.renderPdnRulers();
            return;
        }
        this.workspace.classList.remove("ruler-pdn");
        const paintJs = style === 2 || (style !== 1 && document.documentElement.classList.contains("dark"));
        this.workspace.classList.toggle("ruler-classic", !paintJs);
        const styles = getComputedStyle(document.documentElement);
        const theme = (name, fallback) => styles.getPropertyValue(name).trim() || fallback;
        const colors = paintJs ? { bg: "#202020", tick: "#a8a8a8", text: "#e5e5e5", edge: "#575757" }
                               : { bg: theme("--toolbar", "#fff"), tick: theme("--text", "#000"), text: theme("--text", "#000"), edge: theme("--line", "#999") };
        const accent = theme("--accent", "#3399ff");
        for (const vertical of [false, true]) {
            const canvas = vertical ? this.vRuler : this.hRuler;
            if (!canvas)
                continue;
            const dpr = this.dpr, w = canvas.clientWidth, h = canvas.clientHeight;
            if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
                canvas.width = Math.round(w * dpr);
                canvas.height = Math.round(h * dpr);
            }
            const ctx = canvas.getContext("2d");
            ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
            // Azul: en degradado hacia el lienzo, como en Paint.NET.
            if (!paintJs && document.documentElement.classList.contains("blue")) {
                const g = vertical ? ctx.createLinearGradient(0, 0, w, 0) : ctx.createLinearGradient(0, 0, 0, h);
                g.addColorStop(0, "#fbfdff");
                g.addColorStop(1, "#f2f6fc");
                ctx.fillStyle = g;
            } else {
                ctx.fillStyle = colors.bg;
            }
            ctx.fillRect(0, 0, w, h);
            const doc = this.doc;
            if (doc) {
                // En la unidad de medida elegida (Ver > Píxeles, Pulgadas o Centímetros).
                const unit = Settings.get("unit") ?? 0, ppu = pixelsPerUnit(unit, doc.dpi);
                const t = kRuler, length = vertical ? h : w, origin = vertical ? this.origin.y : this.origin.x, s = this.scale * ppu;
                const b = doc.selection.bounds();
                if (b) {
                    ctx.globalAlpha = paintJs ? 0.45 : 0.35;
                    ctx.fillStyle = accent;
                    const a = origin + (vertical ? b.y : b.x) * this.scale, size = (vertical ? b.h : b.w) * this.scale;
                    vertical ? ctx.fillRect(0, a, t, size) : ctx.fillRect(a, 0, size, t);
                    ctx.globalAlpha = 1;
                }
                // paint.js: en píxeles 1, 2, 5, 10, 20, 40, 80... con al menos 35 px entre marcas; si
                // no (o en pulgadas y centímetros), 1, 2, 5 × 10^n con al menos ~60 px.
                let step = 1;
                if (paintJs && unit === 0) {
                    while (step * s < 35 && step < 1e7)
                        step *= step === 2 ? 2.5 : 2;
                } else {
                    const minGap = paintJs ? 35 : 60;
                    outer: for (let mag = 1e-3; mag < 1e7; mag *= 10)
                        for (const k of [1, 2, 5])
                            if (k * mag * s >= minGap) {
                                step = k * mag;
                                break outer;
                            }
                }
                const minor = paintJs ? step : step / 5;
                const first = Math.ceil(-origin / s / minor) * minor - minor, last = (length - origin) / s;
                ctx.font = `10px ${theme("--font", "sans-serif")}`;
                ctx.lineWidth = 1;
                for (let value = first; value <= last; value += minor) {
                    const pos = Math.round(origin + value * s) + 0.5;
                    const major = Math.abs(value / step - Math.round(value / step)) < 1e-6;
                    const tick = paintJs ? 6 : major ? t : t / 3;
                    ctx.strokeStyle = colors.tick;
                    ctx.beginPath();
                    if (vertical) {
                        ctx.moveTo(t - tick, pos);
                        ctx.lineTo(t, pos);
                    } else {
                        ctx.moveTo(pos, t - tick);
                        ctx.lineTo(pos, t);
                    }
                    ctx.stroke();
                    if (!major)
                        continue;
                    ctx.fillStyle = colors.text;
                    const label = String(Math.abs(value) < step * 1e-6 ? 0 : Number(value.toPrecision(6)));
                    if (vertical) {
                        // Como paint.js, de abajo arriba sobre la marca.
                        ctx.save();
                        ctx.translate(t - 9, pos + 2);
                        ctx.rotate(-Math.PI / 2);
                        ctx.fillText(label, 0, 0);
                        ctx.restore();
                    } else {
                        ctx.fillText(label, pos + 2, 12);
                    }
                }
                // Como en Paint.NET, la marca se queda en la última posición del puntero aunque salga.
                // Con zum, la marca ocupa lo que mide en pantalla el píxel bajo el puntero (a 100 %,
                // una línea): una franja algo transparente, para que se lean los números, con sus bordes.
                if (this.lastMouse) {
                    const px = Math.floor(vertical ? this.lastMouse.y : this.lastMouse.x);
                    const p0 = this.imageToView(px, px), p1 = this.imageToView(px + 1, px + 1);
                    const a = vertical ? p0.y : p0.x, b = vertical ? p1.y : p1.x;
                    const from = Math.min(a, b), size = Math.abs(b - a);
                    ctx.strokeStyle = accent;
                    if (size <= 1.5) {
                        const m = this.imageToView(this.lastMouse.x, this.lastMouse.y);
                        const c = Math.round(vertical ? m.y : m.x) + 0.5;
                        ctx.beginPath();
                        vertical ? (ctx.moveTo(0, c), ctx.lineTo(t, c)) : (ctx.moveTo(c, 0), ctx.lineTo(c, t));
                        ctx.stroke();
                    } else {
                        ctx.save();
                        ctx.globalAlpha = 0.43;
                        ctx.fillStyle = accent;
                        vertical ? ctx.fillRect(0, from, t, size) : ctx.fillRect(from, 0, size, t);
                        ctx.restore();
                        const e0 = Math.round(from) + 0.5, e1 = Math.round(from + size) - 0.5;
                        ctx.beginPath();
                        for (const e of [e0, e1])
                            vertical ? (ctx.moveTo(0, e), ctx.lineTo(t, e)) : (ctx.moveTo(e, 0), ctx.lineTo(e, t));
                        ctx.stroke();
                    }
                }
            }
            ctx.strokeStyle = colors.edge;
            ctx.beginPath();
            vertical ? (ctx.moveTo(w - 0.5, 0), ctx.lineTo(w - 0.5, h)) : (ctx.moveTo(0, h - 0.5), ctx.lineTo(w, h - 0.5));
            ctx.stroke();
        }
    }

    // Como la regla de Paint.NET 5 (y la de Kaint con ese estilo): fondo liso, la marca de cada
    // número a todo lo alto con el número a su derecha y las divisiones de una regla de verdad (la
    // mitad más larga; en pulgadas, mitades, cuartos, octavos y dieciseisavos).
    renderPdnRulers() {
        const dark = document.documentElement.classList.contains("dark");
        this.workspace.classList.remove("ruler-classic");
        this.workspace.classList.add("ruler-pdn");
        this.workspace.classList.toggle("ruler-pdn-dark", dark);
        const colors = dark ? { bg: "#1c1c1c", tick: "#8c8c8c", text: "#d6d6d6", edge: "#3a3a3a", mark: "#4ca8ff" }
                            : { bg: "#f9f9f9", tick: "#767676", text: "#1e1e1e", edge: "#d0d0d0", mark: "#0067c0" };
        const styles = getComputedStyle(document.documentElement);
        const unit = Settings.get("unit") ?? 0;
        const corner = this.workspace.querySelector(".ruler-corner");
        if (corner)
            corner.textContent = ["px", "in", "cm"][unit] || "px";
        for (const vertical of [false, true]) {
            const canvas = vertical ? this.vRuler : this.hRuler;
            if (!canvas)
                continue;
            const dpr = this.dpr, w = canvas.clientWidth, h = canvas.clientHeight;
            if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
                canvas.width = Math.round(w * dpr);
                canvas.height = Math.round(h * dpr);
            }
            const ctx = canvas.getContext("2d");
            ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
            ctx.fillStyle = colors.bg;
            ctx.fillRect(0, 0, w, h);
            const doc = this.doc, t = kRuler;
            if (doc) {
                const ppu = pixelsPerUnit(unit, doc.dpi), length = vertical ? h : w, origin = vertical ? this.origin.y : this.origin.x;
                const s = this.scale * ppu;
                const b = doc.selection.bounds();
                if (b) {
                    ctx.globalAlpha = 0.22;
                    ctx.fillStyle = colors.mark;
                    const a = origin + (vertical ? b.y : b.x) * this.scale, size = (vertical ? b.h : b.w) * this.scale;
                    vertical ? ctx.fillRect(0, a, t, size) : ctx.fillRect(a, 0, size, t);
                    ctx.globalAlpha = 1;
                }
                let step = 1;
                outer: for (let mag = 1e-3; mag < 1e7; mag *= 10)
                    for (const k of [1, 2, 5])
                        if (k * mag * s >= 50) {
                            step = k * mag;
                            break outer;
                        }
                const inches = unit === 1 && step >= 1;
                let divisions = inches ? 16 : 10;
                while (divisions > 1 && (step / divisions) * s < 4)
                    divisions /= 2;
                const tickLength = (i) => {
                    if (i === 0)
                        return t;
                    if (inches)
                        return i % 8 === 0 ? (t * 11) / 20 : i % 4 === 0 ? (t * 8) / 20 : i % 2 === 0 ? (t * 6) / 20 : (t * 4) / 20;
                    return divisions === 10 && i === 5 ? t / 2 : t / 4;
                };
                ctx.font = `10px ${styles.getPropertyValue("--font").trim() || "sans-serif"}`;
                ctx.lineWidth = 1;
                const first = Math.floor(-origin / s / step) * step - step, last = (length - origin) / s;
                for (let value = first; value <= last + step; value += step) {
                    const base = origin + value * s;
                    ctx.strokeStyle = colors.tick;
                    ctx.beginPath();
                    for (let i = 0; i < divisions; ++i) {
                        const pos = Math.floor(origin + (value + (step * i) / divisions) * s) + 0.5, tk = tickLength(i);
                        vertical ? (ctx.moveTo(t - tk, pos), ctx.lineTo(t, pos)) : (ctx.moveTo(pos, t - tk), ctx.lineTo(pos, t));
                    }
                    ctx.stroke();
                    const label = String(Math.abs(value) < step * 1e-6 ? 0 : Number(value.toPrecision(6)));
                    ctx.fillStyle = colors.text;
                    if (vertical) {
                        ctx.save();
                        ctx.translate(10, Math.floor(base) + 3);
                        ctx.rotate(-Math.PI / 2);
                        ctx.fillText(label, -ctx.measureText(label).width, 0);
                        ctx.restore();
                    } else {
                        ctx.fillText(label, Math.floor(base) + 3, 10);
                    }
                }
                if (this.lastMouse) {
                    const px = Math.floor(vertical ? this.lastMouse.y : this.lastMouse.x);
                    const p0 = this.imageToView(px, px), p1 = this.imageToView(px + 1, px + 1);
                    const a = vertical ? p0.y : p0.x, bb = vertical ? p1.y : p1.x, from = Math.min(a, bb), size = Math.abs(bb - a);
                    if (size <= 1.5) {
                        const m = this.imageToView(this.lastMouse.x, this.lastMouse.y), c = Math.floor(vertical ? m.y : m.x) + 0.5;
                        ctx.strokeStyle = colors.mark;
                        ctx.beginPath();
                        vertical ? (ctx.moveTo(0, c), ctx.lineTo(t, c)) : (ctx.moveTo(c, 0), ctx.lineTo(c, t));
                        ctx.stroke();
                    } else {
                        ctx.globalAlpha = 0.35;
                        ctx.fillStyle = colors.mark;
                        vertical ? ctx.fillRect(0, from, t, size) : ctx.fillRect(from, 0, size, t);
                        ctx.globalAlpha = 1;
                    }
                }
            }
            ctx.strokeStyle = colors.edge;
            ctx.beginPath();
            vertical ? (ctx.moveTo(w - 0.5, 0), ctx.lineTo(w - 0.5, h)) : (ctx.moveTo(0, h - 0.5), ctx.lineTo(w, h - 0.5));
            ctx.stroke();
        }
    }

    drawPixelGrid(ctx, v) {
        const doc = this.doc, s = this.scale;
        const x0 = Math.max(0, Math.floor(-this.origin.x / s)), y0 = Math.max(0, Math.floor(-this.origin.y / s));
        const x1 = Math.min(doc.width, Math.ceil((v.w - this.origin.x) / s)), y1 = Math.min(doc.height, Math.ceil((v.h - this.origin.y) / s));
        ctx.save();
        ctx.strokeStyle = "#bbbbbb";
        ctx.lineWidth = 1 / this.dpr;
        ctx.setLineDash([1, 1]);
        ctx.beginPath();
        for (let x = x0; x <= x1; ++x) {
            const vx = Math.round((this.origin.x + x * s) * this.dpr) / this.dpr + 0.5 / this.dpr;
            ctx.moveTo(vx, this.origin.y + y0 * s);
            ctx.lineTo(vx, this.origin.y + y1 * s);
        }
        for (let y = y0; y <= y1; ++y) {
            const vy = Math.round((this.origin.y + y * s) * this.dpr) / this.dpr + 0.5 / this.dpr;
            ctx.moveTo(this.origin.x + x0 * s, vy);
            ctx.lineTo(this.origin.x + x1 * s, vy);
        }
        ctx.stroke();
        ctx.restore();
    }

    // Interior azul translúcido (con las herramientas de selección) y las hormigas en movimiento.
    drawSelection(ctx) {
        const sel = this.doc.selection;
        if (sel.isEmpty() || this.tool?.hidesSelectionOutline?.())
            return;
        // Con todo el lienzo seleccionado, el rectángulo que muestra la herramienta (Mover píxeles: lo
        // que tiene píxeles, donde están sus tiradores).
        const shown = sel.rect && !sel.path ? this.tool?.selectionOutlineRect?.() : null;
        if (shown) {
            const { x, y, w, h } = shown;
            this.strokeOutline(ctx, [[x, y, x + w, y, x + w, y + h, x, y + h]]);
            return;
        }
        if (this.tool?.highlightSelection) {
            if (sel.tintCanvas === undefined) {
                const b = sel.bounds();
                const tint = createCanvas(b.w, b.h), tc = context(tint), img = tc.createImageData(b.w, b.h);
                for (let y = 0; y < b.h; ++y)
                    for (let x = 0; x < b.w; ++x) {
                        const m = sel.mask[(b.y + y) * sel.width + b.x + x], i = (y * b.w + x) * 4;
                        // El lavanda translúcido de Paint.NET 5 (sobre blanco, #e4eaf7).
                        img.data[i] = 30; img.data[i + 1] = 80; img.data[i + 2] = 188; img.data[i + 3] = (m * 31) / 255;
                    }
                tc.putImageData(img, 0, 0);
                sel.tintCanvas = tint;
            }
            const b = sel.bounds(), p = this.imageToView(b.x, b.y);
            ctx.save();
            ctx.imageSmoothingEnabled = this.zoom < 1;
            ctx.drawImage(sel.tintCanvas, p.x, p.y, b.w * this.scale, b.h * this.scale);
            ctx.restore();
        }
        this.strokeSelection(ctx, sel);
    }

    // Contorno de una selección con hormigas ('transform': donde quedará al moverla): el trazado de
    // las que salen de uno (elipse, lazo...), como en Kaint, o los bordes de los píxeles.
    strokeSelection(ctx, sel, transform = null) {
        if (sel.path)
            this.strokePath(ctx, sel.path, transform);
        else
            this.strokeOutline(ctx, sel.outline(), transform);
    }

    // Una línea negra de un píxel de la pantalla y, encima, trazos blancos que avanzan por el
    // contorno (las hormigas de Paint.NET): se distinguen sobre cualquier color (las grises y casi
    // blancas de antes apenas se veían sobre lo oscuro o lo muy claro).
    strokeAnts(ctx, path) {
        ctx.save();
        // Trazos de 4 px de la pantalla (8 con la pantalla al 200 %).
        const unit = Math.max(1, Math.round(this.dpr)) / this.dpr;
        ctx.lineWidth = 1 / this.dpr;
        ctx.lineCap = "butt";
        ctx.lineJoin = "bevel";
        ctx.setLineDash([]);
        ctx.strokeStyle = "#000";
        ctx.stroke(path);
        ctx.setLineDash([4 * unit, 4 * unit]);
        ctx.lineDashOffset = -this.antsOffset * unit;
        ctx.strokeStyle = "#fff";
        ctx.stroke(path);
        ctx.restore();
    }

    // Un trazado en coordenadas de la imagen, suavizado como en Kaint.
    strokePath(ctx, path, transform = null) {
        let m = new DOMMatrix([this.scale, 0, 0, this.scale, this.origin.x, this.origin.y]);
        if (transform)
            m = m.multiply(transform);
        const view = new Path2D();
        view.addPath(path, m);
        this.strokeAnts(ctx, view);
    }

    // Contornos cerrados [[x, y, x, y, ...], ...] en coordenadas de la imagen; sin transformar, en
    // píxeles enteros de la pantalla para que se vean nítidos.
    // Sin transformar, el contorno va en el primer píxel de dentro por los cuatro lados (como en
    // Kaint): los contornos llevan el interior a su derecha y cada vértice se corre medio píxel de la
    // pantalla hacia ese lado (en las esquinas, hacia los dos). Con el zum por debajo del 100 % (los
    // píxeles de la imagen miden menos que los de la pantalla), suavizado y sin los vértices a menos
    // de medio píxel del anterior: los escalones se ven como una línea seguida y no como dientes.
    strokeOutline(ctx, loops, transform = null) {
        const px = (n) => Math.round(n * this.dpr) / this.dpr;
        const half = 0.5 / this.dpr;
        const smooth = !transform && this.scale * this.dpr < 1;
        const path = new Path2D();
        for (const loop of loops) {
            const n = loop.length / 2;
            let lastX = 0, lastY = 0, count = 0;
            for (let i = 0; i < n; ++i) {
                let p = { x: loop[i * 2], y: loop[i * 2 + 1] };
                if (transform) {
                    p = transform.transformPoint(p);
                    const v = this.imageToView(p.x, p.y);
                    i ? path.lineTo(v.x, v.y) : path.moveTo(v.x, v.y);
                    continue;
                }
                if (smooth) {
                    const v = this.imageToView(p.x, p.y), x = v.x + half, y = v.y + half;
                    if (count && Math.abs(x - lastX) + Math.abs(y - lastY) < half)
                        continue;
                    count++ ? path.lineTo(x, y) : path.moveTo(x, y);
                    lastX = x;
                    lastY = y;
                    continue;
                }
                const prev = (i + n - 1) % n, next = (i + 1) % n;
                const din = [Math.sign(loop[i * 2] - loop[prev * 2]), Math.sign(loop[i * 2 + 1] - loop[prev * 2 + 1])];
                const dout = [Math.sign(loop[next * 2] - loop[i * 2]), Math.sign(loop[next * 2 + 1] - loop[i * 2 + 1])];
                const nin = [-din[1], din[0]], nout = [-dout[1], dout[0]];
                const o = nin[0] === nout[0] && nin[1] === nout[1] ? nin : [nin[0] + nout[0], nin[1] + nout[1]];
                const v = this.imageToView(p.x, p.y), x = px(v.x) + o[0] * half, y = px(v.y) + o[1] * half;
                i ? path.lineTo(x, y) : path.moveTo(x, y);
            }
            // Una isla de menos de un píxel de la pantalla: un punto.
            if (smooth && count === 1)
                path.lineTo(lastX + 1 / this.dpr, lastY);
            path.closePath();
        }
        this.strokeAnts(ctx, path);
    }

    // Rectángulo de la imagen dibujado como una selección rectangular (la herramienta Zum).
    drawMarchingRect(ctx, r, tint = true) {
        const a = this.imageToView(r.x, r.y), b = this.imageToView(r.x + r.w, r.y + r.h);
        if (tint) {
            ctx.fillStyle = "rgba(30,80,188,0.12)";
            ctx.fillRect(a.x, a.y, b.x - a.x, b.y - a.y);
        }
        this.strokeOutline(ctx, [[r.x, r.y, r.x + r.w, r.y, r.x + r.w, r.y + r.h, r.x, r.y + r.h]]);
    }

    setOverlayAnts(on) {
        this.overlayAnts = on;
    }

    // Aviso breve junto al puntero, encima de la imagen (a una herramienta le falta algo para
    // empezar: el origen del Tampón de clonar o del Pincel corrector). Se va solo a los pocos segundos.
    showNotice(text) {
        if (!this.notice) {
            this.notice = document.createElement("div");
            this.notice.className = "canvas-notice";
            this.notice.setAttribute("role", "status");
            this.workspace.appendChild(this.notice);
        }
        const box = this.notice, v = this.viewSize();
        box.textContent = text;
        box.classList.add("shown");
        // Debajo y a la derecha del puntero (encima si no cabe), sin salirse de la vista.
        const pointer = this.lastPointer || { x: v.w / 2, y: v.h / 2 };
        const w = box.offsetWidth, h = box.offsetHeight;
        let x = pointer.x + 18, y = pointer.y + 22;
        if (y + h > v.h - 6)
            y = pointer.y - 14 - h;
        x = Math.max(6, Math.min(x, v.w - 6 - w));
        y = Math.max(6, Math.min(y, v.h - 6 - h));
        box.style.left = `${this.canvas.offsetLeft + x}px`;
        box.style.top = `${this.canvas.offsetTop + y}px`;
        clearTimeout(this.noticeTimer);
        this.noticeTimer = setTimeout(() => box.classList.remove("shown"), 3500);
    }

    hideNotice() {
        clearTimeout(this.noticeTimer);
        this.notice?.classList.remove("shown");
    }

    // --- Ratón -----------------------------------------------------------------------------

    toolEvent(e) {
        const rect = this.canvas.getBoundingClientRect();
        const sx = e.clientX - rect.left, sy = e.clientY - rect.top;
        // (Con la vista girada, las herramientas trabajan en la vista sin girar.)
        const { x: vx, y: vy } = this.screenToView(sx, sy);
        const p = this.viewToImage(vx, vy);
        // Donde está el puntero (también el dedo o el lápiz): junto a él salen los avisos.
        this.lastPointer = { x: sx, y: sy };
        return {
            x: p.x, y: p.y, vx, vy, button: e.button === 2 ? "right" : e.button === 1 ? "middle" : "left",
            shift: e.shiftKey, ctrl: e.ctrlKey || e.metaKey, alt: e.altKey, pressure: e.pressure || 0.5,
            pointerType: e.pointerType, original: e,
        };
    }

    updateCursor() {
        this.outlineInCursor = false;
        if (this.panning) {
            this.setCursor(handCursor(true));
        } else if (this.spaceDown) {
            this.setCursor(handCursor(false));
        } else if (this.layer3d?.routes(this.tool)) {
            // Capa 3D: el puntero normal (lo que hace es mover el modelo).
            this.setCursor("default");
        } else {
            const outline = this.brushCursor();
            this.outlineInCursor = !!outline && !this.outlineNearEdge;
            this.setCursor(this.outlineInCursor ? outline.css : this.doc && this.tool ? this.tool.cursor?.() || "default" : "default");
        }
    }

    // Cursor del lienzo; uno con miniatura sobre el puntero del sistema (miniCursor) lleva al
    // lado la miniatura, que sigue al ratón.
    setCursor(css) {
        this.canvas.style.cursor = css;
        const mini = css?.mini || null;
        // Se repinta siempre: algunas llevan los colores activos (el degradado).
        if (mini)
            paintMini(this.miniIcon, mini.name);
        this.mini = mini;
        this.placeMini();
    }

    // Abajo a la derecha de la flecha (o de la I), como en los cursores de Kaint.
    placeMini() {
        const show = !!(this.mini && this.mouse && !this.panning && !this.spaceDown);
        this.miniIcon.style.display = show ? "block" : "none";
        if (!show)
            return;
        const [dx, dy] = this.mini.ibeam ? [5, 3] : [12, 13];
        // (Junto al puntero en la pantalla, también con la vista girada.)
        const at = this.viewToScreen(this.mouse.vx, this.mouse.vy);
        this.miniIcon.style.transform = `translate(${Math.round(this.canvas.offsetLeft + at.x + dx)}px, ${Math.round(this.canvas.offsetTop + at.y + dy)}px)`;
    }

    // Con los pinceles, el contorno va en el propio cursor si cabe: así no se queda atrás del
    // puntero (dibujado en el lienzo, llega un fotograma o más tarde).
    brushCursor() {
        // Con los cursores de Paint.NET el cursor es la cruz y el contorno se dibuja en el lienzo.
        if (pdnCursors())
            return null;
        const diameter = this.doc ? this.tool?.brushDiameter?.() ?? 0 : 0;
        const r = (diameter * this.scale) / 2;
        return r >= 2 ? outlineCursor(this.tool.icon, r) : null;
    }

    // Los navegadores no dejan que un cursor de más de 32 px tape su propia interfaz: junto al
    // borde de la ventana el contorno vuelve a dibujarse en el lienzo.
    checkOutlineEdge(e) {
        const half = this.brushCursor()?.half ?? 0;
        const near = half > 16 && (e.clientX < half || e.clientY < half || window.innerWidth - e.clientX < half
                                   || window.innerHeight - e.clientY < half);
        if (near !== !!this.outlineNearEdge) {
            this.outlineNearEdge = near;
            this.updateCursor();
        }
    }

    // --- Dedos ------------------------------------------------------------------------------
    // En las pantallas táctiles, como en las aplicaciones de dibujo: un dedo usa la herramienta y
    // dos mueven la imagen (arrastrando) y la acercan o alejan (pellizcando), con inercia al
    // soltar. El primer dedo espera un instante antes de pintar: si llega el segundo, no deja
    // marca; si llega con el trazo recién empezado, el trazo se deshace.

    // true: el evento táctil es del gesto y la herramienta no lo ve.
    touchDown(e) {
        this.touches.set(e.pointerId, { x: e.clientX, y: e.clientY });
        this.stopInertia();
        if (this.touches.size === 1) {
            this.touchBlocked = false;
            // La Mano ya mueve la imagen con un dedo (y ahora con inercia).
            if (this.tool?.id === "pan")
                return false;
            this.touchPending = { down: e, moves: [], id: e.pointerId, x: e.clientX, y: e.clientY,
                                  timer: setTimeout(() => this.flushTouch(), kTouchDelay) };
            return true;
        }
        if (this.touchPending) {
            clearTimeout(this.touchPending.timer);
            this.touchPending = null;
        } else if (this.dragEvent?.pointerType === "touch") {
            this.abortTouchStroke();
        }
        this.panning = null;
        if (this.touches.size === 2)
            this.startGesture();
        return true;
    }

    touchMove(e) {
        if (!this.touches.has(e.pointerId))
            return false;
        this.touches.set(e.pointerId, { x: e.clientX, y: e.clientY });
        if (this.gesture) {
            // Una vez por fotograma: cada dedo manda varios movimientos por fotograma y cada uno
            // recolocaba la vista, las barras y el zum de la barra de estado (iba a tirones).
            if (!this.gestureFrame)
                this.gestureFrame = requestAnimationFrame(() => {
                    this.gestureFrame = 0;
                    this.updateGesture();
                });
            return true;
        }
        if (this.touchBlocked)
            return true;
        const p = this.touchPending;
        if (p && p.id === e.pointerId) {
            if (Math.hypot(e.clientX - p.x, e.clientY - p.y) < kTouchSlop) {
                p.moves.push(e);
                return true;
            }
            // Se movió lo bastante: era un trazo; sigue como con el ratón.
            this.flushTouch();
        }
        return false;
    }

    touchUp(e) {
        if (!this.touches.delete(e.pointerId))
            return false;
        if (this.gesture) {
            if (this.touches.size < 2)
                this.endGesture();
            this.touchBlocked = this.touches.size > 0;
            return true;
        }
        if (this.touchBlocked) {
            this.touchBlocked = this.touches.size > 0;
            return true;
        }
        if (this.touchPending?.id === e.pointerId) {
            // El navegador se quedó el toque: no llegó a empezar nada.
            if (e.type === "pointercancel") {
                clearTimeout(this.touchPending.timer);
                this.touchPending = null;
                return true;
            }
            // Un toque corto (sin moverse): la herramienta recibe el toque entero.
            this.flushTouch();
        }
        return false;
    }

    // El primer dedo, que esperaba, empieza de verdad con lo que se movió mientras tanto.
    flushTouch() {
        const p = this.touchPending;
        if (!p)
            return;
        clearTimeout(p.timer);
        this.touchPending = null;
        this.pointerDown(p.down);
        this.strokeStart = performance.now();
        for (const m of p.moves)
            this.pointerMove(m);
    }

    // El segundo dedo llegó con el trazo ya empezado: se termina y, si acababa de empezar, se
    // deshace sin dejar nada que rehacer (era el principio del gesto, no un trazo).
    abortTouchStroke() {
        const doc = this.doc, te = this.dragEvent;
        this.dragEvent = null;
        this.stopAutoScroll();
        if (!doc || !te)
            return;
        const recent = performance.now() - (this.strokeStart || 0) < kTouchUndoWindow;
        const before = doc.history.index;
        this.tool?.onPointerUp?.(te);
        if (!recent)
            return;
        if (doc.history.index === before + 1) {
            doc.undo();
            doc.history.steps.splice(doc.history.index + 1);
            doc.emit("history");
        } else if (this.tool?.isBusy?.()) {
            this.tool.cancel?.();
        }
        this.update();
    }

    touchPoints() {
        const rect = this.canvas.getBoundingClientRect();
        const [a, b] = [...this.touches.values()];
        return {
            mid: { x: (a.x + b.x) / 2 - rect.left, y: (a.y + b.y) / 2 - rect.top },
            dist: Math.max(1, Math.hypot(a.x - b.x, a.y - b.y)),
            angle: Math.atan2(b.y - a.y, b.x - a.x),
        };
    }

    startGesture() {
        if (!this.doc)
            return;
        const { mid, dist, angle } = this.touchPoints();
        const u = this.screenToView(mid.x, mid.y);
        this.gesture = { dist, angle, zoom: this.zoom, rotation: this.rotation, rotating: false,
                         image: this.viewToImage(u.x, u.y), samples: [] };
        this.fitOnResize = false;
        this.touchBlocked = true;
        this.stopAutoScroll();
        this.updateCursor();
    }

    // Con dos dedos, como en las aplicaciones de dibujo del móvil: pellizcar acerca o aleja, girarlos
    // gira la imagen (Configuración: «Girar la imagen con dos dedos»; con imán a 0°, 90°, 180° y 270°)
    // y arrastrarlos la mueve, todo a la vez, con el punto de la imagen que estaba entre los dedos
    // siempre entre ellos; cerca del 100 % se queda en él.
    updateGesture() {
        const g = this.gesture;
        if (!g || this.touches.size < 2 || !this.doc)
            return;
        const { mid, dist, angle } = this.touchPoints();
        let zoom = Math.min(64, Math.max(0.01, (g.zoom * dist) / g.dist));
        if (Math.abs(zoom - 1) < 0.04)
            zoom = 1;
        if (Settings.get("touchRotate") !== false) {
            let turn = Math.atan2(Math.sin(angle - g.angle), Math.cos(angle - g.angle));
            // Hasta girar un poco (8°) solo se pellizca: así acercar no tuerce la imagen sin querer.
            if (!g.rotating && Math.abs(turn) > (8 * Math.PI) / 180) {
                g.rotating = true;
                g.angle = angle;
                turn = 0;
            }
            if (g.rotating) {
                let r = g.rotation + turn;
                const quarter = Math.round(r / (Math.PI / 2)) * (Math.PI / 2);
                if (Math.abs(r - quarter) < (5 * Math.PI) / 180)
                    r = quarter;
                this.setRotation(r);
            }
        }
        const changed = zoom !== this.zoom;
        this.zoom = zoom;
        const u = this.screenToView(mid.x, mid.y);
        this.origin = { x: u.x - g.image.x * this.scale, y: u.y - g.image.y * this.scale };
        this.clampOrigin();
        this.update();
        if (changed)
            this.emitZoom();
        const now = performance.now();
        g.samples.push({ t: now, x: mid.x, y: mid.y });
        while (g.samples.length > 2 && now - g.samples[0].t > 100)
            g.samples.shift();
    }

    endGesture() {
        if (this.gestureFrame) {
            cancelAnimationFrame(this.gestureFrame);
            this.gestureFrame = 0;
            this.updateGesture();
        }
        const g = this.gesture;
        this.gesture = null;
        if (!g)
            return;
        this.flingFrom(g.samples);
    }

    // Inercia: la imagen sigue con la velocidad de los últimos 100 ms y se frena poco a poco.
    flingFrom(samples) {
        if (Settings.get("smoothDrag") === false || !samples || samples.length < 2)
            return;
        const a = samples[0], b = samples[samples.length - 1], dt = b.t - a.t;
        if (dt <= 0 || performance.now() - b.t > 80)
            return;
        let vx = (b.x - a.x) / dt, vy = (b.y - a.y) / dt;
        if (Math.hypot(vx, vy) < 0.25)
            return;
        let last = performance.now();
        const step = (now) => {
            const ms = Math.min(48, now - last);
            last = now;
            const before = { ...this.origin };
            this.scrollByScreen(-vx * ms, -vy * ms);
            const decay = Math.pow(0.996, ms);
            vx *= decay;
            vy *= decay;
            // Se para al frenar o al llegar al límite.
            if (Math.hypot(vx, vy) < 0.03 || (before.x === this.origin.x && before.y === this.origin.y)) {
                this.inertia = 0;
                return;
            }
            this.inertia = requestAnimationFrame(step);
        };
        this.inertia = requestAnimationFrame(step);
    }

    stopInertia() {
        if (this.inertia) {
            cancelAnimationFrame(this.inertia);
            this.inertia = 0;
        }
    }

    installEvents() {
        const c = this.canvas;
        this.touches = new Map();
        this.touchPending = null;
        this.touchBlocked = false;
        this.gesture = null;
        this.inertia = 0;
        c.addEventListener("contextmenu", (e) => e.preventDefault());
        c.addEventListener("pointerdown", (e) => {
            // Con el dedo y una herramienta que escribe (Texto), el foco se queda en su campo: si el
            // lienzo se lo quitaba, el teclado en pantalla se cerraba al tocar (y se volvía a abrir
            // al dárselo otra vez, al mover el texto), y la «A» no sabía si estaba abierto.
            if (!(e.pointerType === "touch" && this.tool?.wantsKeyboard?.()))
                c.focus({ preventScroll: true });
            if (!this.doc)
                return;
            c.setPointerCapture(e.pointerId);
            // Sin los eventos de ratón que el navegador emula tras soltar el dedo: su mousedown
            // devolvía el foco al lienzo y el Texto se quedaba sin teclado (las letras cambiaban de
            // herramienta).
            if (e.pointerType === "touch")
                e.preventDefault();
            if (e.pointerType === "touch" && this.touchDown(e))
                return;
            this.stopInertia();
            this.pointerDown(e);
        });
        c.addEventListener("pointermove", (e) => {
            if (!this.doc)
                return;
            if (e.pointerType === "touch" && this.touchMove(e))
                return;
            this.pointerMove(e);
        });
        const up = (e) => {
            if (e.pointerType === "touch" && this.touchUp(e))
                return;
            this.pointerUp(e);
        };
        c.addEventListener("pointerup", up);
        c.addEventListener("pointercancel", up);
        c.addEventListener("pointerleave", (e) => {
            if (e.pointerType === "touch" && (this.gesture || this.touchBlocked || this.touchPending))
                return;
            this.mouse = null;
            this.placeMini();
            cancelAnimationFrame(this.cursorFrame);
            this.cursorFrame = 0;
            this.dispatchEvent(new CustomEvent("cursor", { detail: null }));
            this.update();
        });
        c.addEventListener("dblclick", (e) => this.tool?.onDoubleClick?.(this.toolEvent(e)));
        c.addEventListener("wheel", (e) => {
            if (!this.doc)
                return;
            e.preventDefault();
            this.stopInertia();
            const rect = c.getBoundingClientRect();
            const anchor = this.screenToView(e.clientX - rect.left, e.clientY - rect.top);
            const unit = e.deltaMode === 1 ? 16 : e.deltaMode === 2 ? 400 : 1;
            // Como en Kaint: Ctrl+rueda acerca o aleja hacia el puntero con pasos de 1,12 por
            // muesca (parando en el 100 %), Mayús+rueda desplaza en horizontal y la rueda sola, en
            // vertical.
            // Alt + rueda gira la vista (de 15 en 15°; con Mayús, de grado en grado), como en Kaint.
            if (e.altKey && !e.ctrlKey && !e.metaKey) {
                const delta = e.deltaY || e.deltaX;
                if (!delta)
                    return;
                const step = e.shiftKey ? 1 : 15, deg = (this.rotation * 180) / Math.PI + (delta > 0 ? step : -step);
                this.setRotation((Math.round(deg / step) * step * Math.PI) / 180);
                return;
            }
            // Zum y desplazamiento suaves (Configuración, como Kaint y PhotoCraft): el destino se
            // acumula y la vista va hacia él poco a poco.
            const smooth = Settings.get("smoothNavigation") === true;
            if (e.ctrlKey || e.metaKey) {
                const notches = e.deltaMode === 1 ? e.deltaY / 3 : e.deltaMode === 2 ? e.deltaY : e.deltaY / 100;
                const from = smooth && this.smoothZoom ? this.smoothZoom.target : this.zoom;
                let z = from * Math.pow(1.12, -notches);
                if ((from < 1 && z > 1) || (from > 1 && z < 1))
                    z = 1;
                if (smooth) {
                    this.smoothZoom = { target: Math.min(64, Math.max(0.01, z)), anchor };
                    this.smoothScroll = null;
                    this.startSmooth();
                    return;
                }
                this.setZoom(z, anchor);
            } else {
                const dx = e.shiftKey && !e.deltaX ? e.deltaY * unit : e.deltaX * unit;
                const dy = e.shiftKey && !e.deltaX ? 0 : e.deltaY * unit;
                if (smooth) {
                    const left = this.smoothScroll || { x: 0, y: 0 };
                    this.smoothScroll = { x: left.x + dx, y: left.y + dy };
                    this.startSmooth();
                    return;
                }
                this.scrollByScreen(dx, dy);
            }
            this.followPointer(anchor);
        }, { passive: false });
    }

    pointerDown(e) {
        const te = this.toolEvent(e);
        if (e.button === 1 || (this.spaceDown && e.button === 0) || (e.button === 0 && this.tool?.id === "pan")) {
            this.panning = { x: e.clientX, y: e.clientY, samples: [] };
            this.updateCursor();
            e.preventDefault();
            return;
        }
        if (e.button === 3 || e.button === 4) {
            this.tool?.extraButton?.(te, true);
            return;
        }
        // Como en Kaint: el extremo borrador del lápiz usa la Goma mientras se pinta.
        if (e.pointerType === "pen" && (e.button === 5 || (e.buttons & 32)) && Settings.get("tabletEraser") !== false && this.tool?.id !== "eraser") {
            this.dispatchEvent(new CustomEvent("pen-eraser", { detail: true }));
            te.button = "left";
        }
        // Capa 3D: lo que pintaría gira el modelo (con Mayús lo mueve; con Ctrl, el tamaño). Las
        // herramientas 2D no la cambian como imagen (para eso, «Renderizar como imagen»).
        if (e.button === 0 && this.layer3d?.routes(this.tool)) {
            this.drag3d = true;
            this.layer3d.press(te);
            return;
        }
        this.dragEvent = te;
        this.tool?.onPointerDown?.(te);
        this.update();
    }

    refreshToolCursor() {
        if (!this.doc || !this.tool || !this.mouse || this.dragEvent || this.panning)
            return;
        this.setCursor(this.tool.cursor?.() ?? "default");
        this.tool.onPointerMove?.({ ...this.mouse, buttons: 0 });
    }

    // La posición del puntero para la barra de estado y las reglas, una vez por fotograma (con el
    // lápiz o el dedo llegan muchos movimientos por fotograma).
    emitCursor(te) {
        this.cursorEvent = te;
        if (this.cursorFrame)
            return;
        this.cursorFrame = requestAnimationFrame(() => {
            this.cursorFrame = 0;
            this.dispatchEvent(new CustomEvent("cursor", { detail: this.cursorEvent }));
        });
    }

    // Como Kaint (y Paint.NET): con las herramientas de pintar, las flechas mueven el pincel de un
    // píxel al siguiente (con Ctrl, diez); si se está pintando, el trazo sigue. El navegador no deja
    // mover el puntero del sistema: lo sigue el contorno del pincel.
    nudgePointer(e) {
        const d = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[e.key];
        if (!d || e.altKey || e.shiftKey || e.metaKey || !this.doc || this.panning || !this.tool?.arrowKeysMovePointer?.())
            return false;
        const step = e.ctrlKey ? 10 : 1;
        let from = this.mouse;
        if (!from) {
            const v = this.viewSize(), at = this.lastPointer || { x: v.w / 2, y: v.h / 2 };
            const view = this.screenToView(at.x, at.y);
            from = { ...this.viewToImage(view.x, view.y), pressure: 0.5, pointerType: "mouse" };
        }
        const x = Math.floor(from.x) + 0.5 + d[0] * step, y = Math.floor(from.y) + 0.5 + d[1] * step;
        const v = this.imageToView(x, y);
        const te = { button: "left", pressure: 0.5, pointerType: "mouse", ...from, x, y, vx: v.x, vy: v.y,
                     shift: false, ctrl: false, alt: false, original: null };
        this.mouse = te;
        this.lastMouse = { x, y };
        if (this.dragEvent)
            this.dragEvent = te;
        this.dispatchEvent(new CustomEvent("cursor", { detail: te }));
        this.tool.onPointerMove?.(te);
        this.update();
        return true;
    }

    pointerMove(e) {
        const te = this.toolEvent(e);
        this.mouse = te;
        this.lastMouse = { x: te.x, y: te.y };
        this.placeMini();
        this.checkOutlineEdge(e);
        this.emitCursor(te);
        if (this.panning) {
            this.scrollByScreen(this.panning.x - e.clientX, this.panning.y - e.clientY);
            this.panning.x = e.clientX;
            this.panning.y = e.clientY;
            // Con el arrastre suave (Configuración), la vista sigue deslizándose al soltarla.
            {
                const now = performance.now(), samples = this.panning.samples;
                samples.push({ t: now, x: e.clientX, y: e.clientY });
                while (samples.length > 2 && now - samples[0].t > 100)
                    samples.shift();
            }
            return;
        }
        if (this.drag3d) {
            this.layer3d?.move(te);
            return;
        }
        this.updateAutoScroll(te, e.buttons);
        if (this.dragEvent)
            this.dragEvent = te;
        // Eventos agrupados (trazos más finos con lápices y ratones rápidos).
        const events = e.getCoalescedEvents ? e.getCoalescedEvents() : [e];
        for (const ce of events.length ? events : [e])
            this.tool?.onPointerMove?.(this.toolEvent(ce));
        this.update();
    }

    pointerUp(e) {
        this.stopAutoScroll();
        if (!this.doc)
            return;
        if (this.drag3d && (e.button === 0 || e.type === "pointercancel")) {
            this.drag3d = false;
            this.layer3d?.release();
            return;
        }
        if (e.button === 0 || e.button === 2 || e.type === "pointercancel")
            this.dragEvent = null;
        if (this.panning) {
            const samples = this.panning.samples;
            this.panning = null;
            this.updateCursor();
            if (e.type === "pointerup")
                this.flingFrom(samples);
            return;
        }
        if (e.button === 3 || e.button === 4) {
            this.tool?.extraButton?.(this.toolEvent(e), false);
            return;
        }
        this.tool?.onPointerUp?.(this.toolEvent(e));
        if (this.penEraser)
            this.dispatchEvent(new CustomEvent("pen-eraser", { detail: false }));
        this.update();
    }
}
