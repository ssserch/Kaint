// Mover píxeles y Mover selección (src/app/tools/MoveTools.cpp y TransformBox):
// arrastrar mueve, los tiradores y el borde (con la mano) cambian el tamaño (Mayús: proporción),
// el botón derecho o arrastrar justo fuera del borde gira alrededor del punto central (que se
// puede mover) y el icono de abajo a la derecha mueve. Como en Kaint, cada arrastre es un paso
// del historial y los píxeles siguen "flotando" mientras ese paso sea el último (moverlos otra vez
// no los degrada). Sin selección, un clic con Mover píxeles selecciona todo el lienzo.
import { AppState } from "../AppState.js";
import { Tool } from "./Tool.js";
import { Selection } from "../core/Selection.js";
import { clampRect, cloneCanvas, context, createCanvas, unionRect } from "../core/Raster.js";
import { drawTransformed, isNearest, prefiltered } from "../core/Resample.js";
import { handCursor, iconCursor, rotateCursor, toolPixelCursor } from "../ui/Icons.js";
import { hollowHandles, ringHandle } from "./EditableSteps.js";
import { Settings } from "../Settings.js";
import { tr } from "../i18n.js";
import { drawScene } from "../core/Scene3D.js";

// Distancias en la pantalla, como TransformBox de Kaint: franja junto al borde en la que se estira
// con la mano, franja de fuera en la que se gira y radio de los tiradores.
const kEdgeBand = 6, kRotateBand = 30, kHitRadius = 8;

// Caja de transformación: rectángulo base, desplazamiento, escala y giro, y el punto de giro
// ('pivot', en las coordenadas del rectángulo base; null: su centro), que sigue a la caja.
class TransformBox {
    constructor(rect) {
        this.base = rect;
        this.tx = 0;
        this.ty = 0;
        this.sx = 1;
        this.sy = 1;
        this.angle = 0;
        this.pivot = null;
    }

    // Punto de giro en la imagen.
    pivotPoint() {
        const b = this.base;
        return this.matrix().transformPoint(this.pivot || { x: b.x + b.w / 2, y: b.y + b.h / 2 });
    }

    pivotMoved() {
        const b = this.base;
        return !!this.pivot && Math.hypot(this.pivot.x - (b.x + b.w / 2), this.pivot.y - (b.y + b.h / 2)) > 0.5;
    }

    setPivot(p) {
        const q = this.matrix().inverse().transformPoint(p);
        this.pivot = { x: q.x, y: q.y };
    }

    // Gira 'delta' radianes alrededor de 'p' (un punto de la imagen).
    rotateAround(delta, p) {
        const c = this.center(), cs = Math.cos(delta), sn = Math.sin(delta), dx = c.x - p.x, dy = c.y - p.y;
        this.tx += p.x + dx * cs - dy * sn - c.x;
        this.ty += p.y + dx * sn + dy * cs - c.y;
        this.angle += delta;
    }

    // Esquinas en la imagen: arriba a la izquierda, arriba a la derecha, abajo a la derecha y abajo a
    // la izquierda.
    corners() {
        const h = this.handles();
        return [h[0], h[2], h[4], h[6]];
    }

    center() {
        return { x: this.base.x + this.base.w / 2 + this.tx, y: this.base.y + this.base.h / 2 + this.ty };
    }

    matrix() {
        // Compuesta a mano (en dobles): con translate/rotate/scale de DOMMatrix, las esquinas
        // ajustadas a píxeles quedaban a una millonésima del entero.
        const c0 = { x: this.base.x + this.base.w / 2, y: this.base.y + this.base.h / 2 }, c = this.center();
        const cs = Math.cos(this.angle), sn = Math.sin(this.angle);
        const a = cs * this.sx, b = sn * this.sx, cc = -sn * this.sy, d = cs * this.sy;
        return new DOMMatrix([a, b, cc, d, c.x - (a * c0.x + cc * c0.y), c.y - (b * c0.x + d * c0.y)]);
    }

    isIdentity() {
        return !this.tx && !this.ty && this.sx === 1 && this.sy === 1 && !this.angle;
    }

    save() {
        return { tx: this.tx, ty: this.ty, sx: this.sx, sy: this.sy, angle: this.angle };
    }

    restore(state) {
        Object.assign(this, state);
    }

    same(state) {
        return this.tx === state.tx && this.ty === state.ty && this.sx === state.sx && this.sy === state.sy && this.angle === state.angle;
    }

    // Tiradores: esquinas y centros de los lados (en la imagen).
    handles() {
        const m = this.matrix(), b = this.base;
        const pts = [[0, 0], [0.5, 0], [1, 0], [1, 0.5], [1, 1], [0.5, 1], [0, 1], [0, 0.5]];
        return pts.map(([fx, fy]) => m.transformPoint({ x: b.x + fx * b.w, y: b.y + fy * b.h }));
    }

    // Punto de la imagen en las coordenadas de la caja (sin girar ni mover; centro en 0, 0).
    local(p) {
        const c = this.center(), dx = p.x - c.x, dy = p.y - c.y, cs = Math.cos(-this.angle), sn = Math.sin(-this.angle);
        return { x: dx * cs - dy * sn, y: dx * sn + dy * cs };
    }

    inside(p) {
        const l = this.local(p);
        return Math.abs(l.x) <= Math.abs((this.base.w * this.sx) / 2) && Math.abs(l.y) <= Math.abs((this.base.h * this.sy) / 2);
    }

    // Arrastrar un tirador: el lado contrario se queda quieto.
    resize(handle, p, keepRatio) {
        const l = this.local(p), hw = (this.base.w * this.sx) / 2, hh = (this.base.h * this.sy) / 2;
        let left = -hw, right = hw, top = -hh, bottom = hh;
        if ([0, 6, 7].includes(handle)) left = l.x;
        if ([2, 3, 4].includes(handle)) right = l.x;
        if ([0, 1, 2].includes(handle)) top = l.y;
        if ([4, 5, 6].includes(handle)) bottom = l.y;
        let sx = (right - left) / this.base.w, sy = (bottom - top) / this.base.h;
        if (keepRatio && handle % 2 === 0) {
            const k = Math.max(Math.abs(sx / this.sx), Math.abs(sy / this.sy));
            sx = Math.sign(sx || 1) * Math.abs(this.sx) * k;
            sy = Math.sign(sy || 1) * Math.abs(this.sy) * k;
            if ([0, 6].includes(handle)) left = right - sx * this.base.w;
            else right = left + sx * this.base.w;
            if ([0, 2].includes(handle)) top = bottom - sy * this.base.h;
            else bottom = top + sy * this.base.h;
        }
        if (Math.abs(sx) < 1e-3 || Math.abs(sy) < 1e-3)
            return;
        const mid = { x: (left + right) / 2, y: (top + bottom) / 2 }, cs = Math.cos(this.angle), sn = Math.sin(this.angle);
        this.tx += mid.x * cs - mid.y * sn;
        this.ty += mid.x * sn + mid.y * cs;
        this.sx = sx;
        this.sy = sy;
    }

    // Píxel a píxel (TransformBox::snappedToPixels de Kaint): sin giro, o girada 90°, 180° o
    // 270°, las esquinas caen en píxeles enteros y el tamaño cambia de píxel en píxel. Con otros
    // giros no se toca (la imagen se remuestrea igualmente).
    snapToPixels() {
        const quarter = this.angle / (Math.PI / 2), k = Math.round(quarter);
        if (Math.abs(quarter - k) > 1e-9 || this.base.w <= 0 || this.base.h <= 0)
            return;
        const m = this.matrix(), b = this.base;
        const a = m.transformPoint({ x: b.x, y: b.y }), c = m.transformPoint({ x: b.x + b.w, y: b.y + b.h });
        const axis = (from, to) => {
            const x0 = Math.round(from);
            let x1 = Math.round(to);
            if (x0 === x1)
                x1 = x0 + (to >= from ? 1 : -1);
            return [x0, x1];
        };
        const [x0, x1] = axis(a.x, c.x), [y0, y1] = axis(a.y, c.y);
        // La mitad de la diagonal, vuelta a los ejes de la caja (sin el giro), da la escala.
        const hx = (x1 - x0) / 2, hy = (y1 - y0) / 2, cs = Math.cos(-this.angle), sn = Math.sin(-this.angle);
        this.sx = (2 * (hx * cs - hy * sn)) / b.w;
        this.sy = (2 * (hx * sn + hy * cs)) / b.h;
        this.tx = (x0 + x1) / 2 - (b.x + b.w / 2);
        this.ty = (y0 + y1) / 2 - (b.y + b.h / 2);
    }
}

// Tirador al que equivale un punto de la pantalla cerca del contorno (a menos de kEdgeBand): el del
// lado más cercano (1 arriba, 3 derecha, 5 abajo, 7 izquierda) o, cerca de sus extremos, el de la
// esquina; -1 si está lejos. También devuelve la distancia al contorno.
function edgeHandle(corners, p) {
    const kCornerBand = 10;
    let handle = -1, distance = Infinity;
    for (let i = 0; i < 4; ++i) {
        const a = corners[i], b = corners[(i + 1) % 4], abx = b.x - a.x, aby = b.y - a.y;
        const len = Math.hypot(abx, aby);
        const t = len > 0 ? Math.max(0, Math.min(1, ((p.x - a.x) * abx + (p.y - a.y) * aby) / (len * len))) : 0;
        const d = Math.hypot(p.x - (a.x + abx * t), p.y - (a.y + aby * t));
        if (d >= distance)
            continue;
        distance = d;
        handle = d > kEdgeBand ? -1 : t * len < kCornerBand ? (2 * i) % 8 : (1 - t) * len < kCornerBand ? (2 * i + 2) % 8 : 2 * i + 1;
    }
    return { handle, distance };
}

// Tiradores de Kaint (Handles::draw): redondos, el botón de restablecer el punto de giro y el icono
// de mover (cuadro con cuatro flechas).
// 'hot': con el puntero encima y 'pressed', pulsado (el botón de volver a centrar el punto de giro
// cambia de colores).
function drawHandle(ctx, c, shape, hot = false, angle = 0, pressed = false) {
    const dark = "rgba(30,30,30,0.9)", light = "rgba(255,255,255,0.94)";
    ctx.save();
    ctx.lineWidth = 1;
    if (shape === "circle" && hollowHandles()) {
        ringHandle(ctx, c, true);
    } else if (shape === "circle") {
        // (Con más borde que antes, para que se vean bien.)
        ctx.beginPath();
        ctx.arc(c.x, c.y, 5, 0, Math.PI * 2);
        ctx.fillStyle = light;
        ctx.fill();
        ctx.strokeStyle = dark;
        ctx.lineWidth = 1.6;
        ctx.stroke();
    } else if (shape === "resetPivot") {
        ctx.translate(c.x, c.y);
        // Inclinado según hacia dónde se movió el punto de giro desde el centro.
        ctx.rotate(angle);
        ctx.rotate(Math.PI / 4);
        // Como el de Paint.NET: un rombo pequeño con la flecha de volver, gris claro en reposo, azul
        // claro con el puntero encima y algo más oscuro al pulsarlo.
        const ink = "rgb(0,103,192)";
        ctx.fillStyle = pressed ? "rgb(204,228,247)" : hot ? "rgb(229,241,251)" : "rgba(238,238,238,0.96)";
        ctx.strokeStyle = pressed ? "rgb(0,84,153)" : hot ? "rgb(0,120,215)" : "rgb(160,160,160)";
        ctx.fillRect(-6, -6, 12, 12);
        ctx.strokeRect(-6, -6, 12, 12);
        ctx.rotate(-Math.PI / 4);
        ctx.beginPath();
        ctx.arc(0, 0, 3.5, (-30 * Math.PI) / 180, (-300 * Math.PI) / 180, true);
        ctx.strokeStyle = ink;
        ctx.lineWidth = 1.4;
        ctx.stroke();
        ctx.beginPath();
        ctx.moveTo(1.5, -5.5);
        ctx.lineTo(4.5, -3.5);
        ctx.lineTo(1.5, -1.5);
        ctx.closePath();
        ctx.fillStyle = ink;
        ctx.fill();
    } else if (shape === "move") {
        ctx.beginPath();
        ctx.roundRect(c.x - 9, c.y - 9, 18, 18, 3);
        ctx.fillStyle = light;
        ctx.fill();
        ctx.strokeStyle = dark;
        ctx.stroke();
        ctx.beginPath();
        ctx.moveTo(c.x - 6, c.y);
        ctx.lineTo(c.x + 6, c.y);
        ctx.moveTo(c.x, c.y - 6);
        ctx.lineTo(c.x, c.y + 6);
        ctx.lineWidth = 1.4;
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
    }
    ctx.restore();
}

// Punto de giro (Handles::drawPivot): círculo con una cruz girada como la caja.
// Como en Paint.NET, los tiradores laten: su opacidad sigue un seno de 2 s entre 0,25 y 1,5 (cortado en
// 1), cada uno desfasado una décima de periodo (Handles::pulse de Kaint). Sin animaciones, 1.
function handlePulse(index) {
    if (document.documentElement.classList.contains("no-animations"))
        return 1;
    return Math.min(1, 0.875 + 0.625 * Math.sin(2 * Math.PI * (performance.now() / 2000 + index / 10)));
}

function drawPivot(ctx, c, angle) {
    ctx.save();
    ctx.translate(c.x, c.y);
    ctx.rotate(angle);
    // Hueco: un círculo con una cruz dentro, con un halo blanco (como los tiradores de Paint.NET).
    ctx.beginPath();
    ctx.arc(0, 0, 6, 0, Math.PI * 2);
    ctx.moveTo(-4, 0);
    ctx.lineTo(4, 0);
    ctx.moveTo(0, -4);
    ctx.lineTo(0, 4);
    ctx.lineCap = "round";
    ctx.strokeStyle = "rgba(255,255,255,0.94)";
    ctx.lineWidth = 2.8;
    ctx.stroke();
    ctx.strokeStyle = "rgba(30,30,30,0.9)";
    ctx.lineWidth = 1;
    ctx.stroke();
    ctx.restore();
}

class MoveToolBase extends Tool {
    get options() {
        return ["finish"];
    }

    hint() {
        return tr("Arrastra la selección para moverla. Arrastre los controles para cambiar el tamaño. Arrastra con el botón derecho del ratón, o justo fuera del borde, para rotar.");
    }

    cursor() {
        return toolPixelCursor(this.id) || iconCursor(this.icon, null, null, "move");
    }

    // La sesión (píxeles o selección levantados) sigue viva mientras su paso sea el último del
    // historial de la imagen activa.
    session() {
        const s = this.current;
        if (!s || s.doc !== this.doc)
            return null;
        if (this.drag?.session === s)
            return s;
        const h = s.doc.history;
        if (!s.step || h.steps[h.index] !== s.step || (s.layer && s.layer !== s.doc.activeLayer))
            return null;
        return s;
    }

    // Caja que se ve y se agarra: la de la sesión o la de la selección (guardada mientras la
    // selección y su recuadro no cambien, para conservar su punto de giro).
    restBox() {
        const s = this.session();
        if (s)
            return s.box;
        const sel = this.doc?.selection, b = this.restBounds(sel);
        if (!b)
            return null;
        const r = this.rest?.bounds;
        if (this.rest?.selection !== sel || r.x !== b.x || r.y !== b.y || r.w !== b.w || r.h !== b.h)
            this.rest = { selection: sel, bounds: { ...b }, box: new TransformBox(b) };
        return this.rest.box;
    }

    // El recuadro de la caja sin nada levantado: el de la selección.
    restBounds(sel) {
        return sel?.shapeBounds?.() ?? sel?.bounds() ?? null;
    }

    // Lo que se ve de la caja en la pantalla: tiradores, esquinas, límites, punto de giro, botón de
    // restablecerlo y el icono de mover.
    viewGeometry(box) {
        const toView = (p) => this.view.imageToView(p.x, p.y);
        const corners = box.corners().map(toView);
        const xs = corners.map((c) => c.x), ys = corners.map((c) => c.y);
        const bounds = { x0: Math.min(...xs), y0: Math.min(...ys), x1: Math.max(...xs), y1: Math.max(...ys) };
        const pivot = toView(box.pivotPoint());
        // El botón de volver al centro, junto al punto de giro del lado hacia el que se movió (como
        // Paint.NET): movido a la derecha, a su derecha; a la izquierda, a su izquierda (y lo mismo
        // arriba y abajo). Se inclina solo según esa dirección (antes también giraba según lo lejos
        // que quedaba y, al arrastrar el punto, daba vueltas).
        const center = { x: (corners[0].x + corners[2].x) / 2, y: (corners[0].y + corners[2].y) / 2 };
        const dx = pivot.x - center.x, dy = pivot.y - center.y, dist = Math.hypot(dx, dy);
        const reset = dist < 1 ? { x: pivot.x + 18, y: pivot.y + 18 } : { x: pivot.x + (dx / dist) * 24, y: pivot.y + (dy / dist) * 24 };
        return { handles: box.handles().map(toView), corners, bounds, pivot, reset, resetAngle: Math.atan2(dy, dx),
                 moveIcon: { x: bounds.x1 + 16, y: bounds.y1 + 16 } };
    }

    // Qué hace el botón en ese punto, como TransformBox::hit de Kaint: restablecer o mover el punto
    // de giro, un tirador, el icono de mover, la mano junto al borde (estira hacia ese lado), girar
    // justo fuera o con el botón derecho, y si no, mover.
    hit(e, box) {
        if (e.button === "right")
            return { kind: "rotate" };
        if (!box)
            return { kind: "move" };
        const g = this.viewGeometry(box), near = (v, r) => Math.hypot(v.x - e.vx, v.y - e.vy) <= r;
        if (box.pivotMoved() && near(g.reset, 9))
            return { kind: "resetPivot" };
        if (near(g.pivot, kHitRadius))
            return { kind: "pivot" };
        const handle = g.handles.findIndex((v) => near(v, kHitRadius));
        if (handle >= 0)
            return { kind: "resize", handle };
        if (near(g.moveIcon, 10))
            return { kind: "move" };
        const inside = box.inside({ x: e.x, y: e.y });
        const room = Math.min(g.bounds.x1 - g.bounds.x0, g.bounds.y1 - g.bounds.y0) > 4 * kEdgeBand;
        const edge = edgeHandle(g.corners, { x: e.vx, y: e.vy });
        if (edge.handle >= 0 && (!inside || room))
            return { kind: "resize", handle: edge.handle };
        if (!inside && edge.distance <= kRotateBand)
            return { kind: "rotate" };
        return { kind: "move" };
    }

    onPointerDown(e) {
        const doc = this.doc;
        if (!doc || (e.button !== "left" && e.button !== "right"))
            return;
        const rest = this.restBox();
        let hit = this.hit(e, rest);
        // El punto de giro no levanta nada: solo se coloca (o vuelve al centro: al soltar encima del
        // botón, como un botón; mientras, se ve pulsado).
        if (hit.kind === "resetPivot") {
            this.resetPress = rest;
            this.view.update();
            return;
        }
        if (hit.kind === "pivot") {
            this.drag = { kind: "pivot", box: rest, session: null };
            return;
        }
        const session = this.begin(e);
        if (!session)
            return;
        // La caja nueva (píxeles recién levantados) conserva el punto de giro de la que se veía.
        if (session.box !== rest && rest && !session.step && session.box.isIdentity())
            session.box.pivot = rest.pivot;
        if (this.selectedAll)
            hit = { kind: "move" };
        const box = session.box, p = { x: e.x, y: e.y }, pivot = box.pivotPoint();
        this.drag = { ...hit, session, start: box.save(), from: p, pivot, fromAngle: Math.atan2(p.y - pivot.y, p.x - pivot.x) };
        if (hit.kind === "resize")
            this.view.setCursor(handCursor(true));
    }

    onPointerMove(e) {
        if (!this.drag) {
            this.hoverCursor(e);
            return;
        }
        if (this.drag.kind === "pivot") {
            this.drag.box.setPivot({ x: e.x, y: e.y });
            this.view.update();
            return;
        }
        this.applyMove(e);
    }

    // La capa se vuelve a dibujar una vez por fotograma: con ratones rápidos llegaban decenas de
    // movimientos por fotograma y cada uno la redibujaba (iba a tirones).
    scheduleRender(session) {
        this.renderPending = session;
        if (!this.renderFrame)
            this.renderFrame = requestAnimationFrame(() => {
                this.renderFrame = 0;
                const s = this.renderPending;
                this.renderPending = null;
                if (s && this.drag?.session === s)
                    this.render(s);
            });
    }

    cancelRender() {
        if (this.renderFrame)
            cancelAnimationFrame(this.renderFrame);
        this.renderFrame = 0;
        this.renderPending = null;
    }

    applyMove(e) {
        const p = { x: e.x, y: e.y }, d = this.drag, box = d.session.box;
        // Píxel a píxel (por defecto, como la selección): nada queda a medio píxel.
        const snap = !AppState.selectionAntialias();
        if (d.kind === "move") {
            box.tx = Math.round(d.start.tx + p.x - d.from.x);
            box.ty = Math.round(d.start.ty + p.y - d.from.y);
            if (snap)
                box.snapToPixels();
        } else if (d.kind === "resize") {
            box.resize(d.handle, p, e.shift);
            if (snap)
                box.snapToPixels();
        } else {
            // Alrededor del punto de giro del principio del arrastre (desde la caja de entonces, así
            // el ajuste a píxeles no se va acumulando).
            box.restore(d.start);
            let delta = Math.atan2(p.y - d.pivot.y, p.x - d.pivot.x) - d.fromAngle;
            if (e.shift)
                delta = Math.round((d.start.angle + delta) / (Math.PI / 12)) * (Math.PI / 12) - d.start.angle;
            box.rotateAround(delta, d.pivot);
            if (snap)
                box.snapToPixels();
            this.setHint(tr("Ángulo: %1°", ((-box.angle * 180) / Math.PI).toFixed(2)));
            this.view.setCursor(rotateCursor(this.angleTo(box, e), true));
        }
        this.scheduleRender(d.session);
    }

    onPointerUp(e) {
        if (this.resetPress) {
            const box = this.resetPress;
            this.resetPress = null;
            if (e && this.hit(e, box).kind === "resetPivot")
                box.pivot = null;
            this.view.update();
            return;
        }
        const d = this.drag;
        if (!d)
            return;
        this.cancelRender();
        this.drag = null;
        this.selectedAll = false;
        if (d.kind === "pivot") {
            this.view.update();
            return;
        }
        this.setHint(this.hint());
        if (d.kind === "resize" && e)
            this.hoverCursor(e);
        if (d.session.box.same(d.start)) {
            this.unmoved(d.session);
            return;
        }
        this.commit(d.session, this.name, this.icon);
    }

    hoverCursor(e) {
        const box = this.restBox();
        if (!box || this.doc.selection.isEmpty()) {
            this.view.setCursor(this.cursor());
            return;
        }
        const hit = this.hit(e, box);
        if ((hit.kind === "resetPivot") !== !!this.resetHot) {
            this.resetHot = hit.kind === "resetPivot";
            this.view.update();
        }
        this.view.setCursor(hit.kind === "resize" ? handCursor(false)
                            : hit.kind === "rotate" ? rotateCursor(this.angleTo(box, e))
                            : hit.kind === "pivot" || hit.kind === "resetPivot" ? "default" : this.cursor());
    }

    // Dirección (en la vista) desde el puntero hacia el punto de giro: la de la flecha de girar.
    angleTo(box, e) {
        const c = box.pivotPoint(), v = this.view.imageToView(c.x, c.y);
        return Math.atan2(v.y - e.vy, v.x - e.vx);
    }

    isBusy() {
        return !!this.drag && this.drag.kind !== "pivot";
    }

    // Se deja de arrastrar sin aplicar nada (Esc, deshacer durante el arrastre).
    cancel() {
        if (this.resetPress) {
            this.resetPress = null;
            this.view.update();
        }
        const d = this.drag;
        if (!d)
            return;
        this.cancelRender();
        this.drag = null;
        this.selectedAll = false;
        if (d.kind === "pivot") {
            this.view.update();
            return;
        }
        d.session.box.restore(d.start);
        this.unmoved(d.session);
        this.view.update();
    }

    finish() {
        this.cancel();
        this.current = null;
    }

    deactivate() {
        this.finish();
        this.view.update();
    }

    onKeyDown(e) {
        // Flechas: mover un píxel, como un arrastre corto.
        const step = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[e.key];
        if (!step || this.drag || !this.doc || this.doc.selection.isEmpty())
            return false;
        const session = this.begin({ button: "left", ctrl: false });
        if (!session)
            return false;
        session.box.tx += step[0];
        session.box.ty += step[1];
        this.render(session);
        this.commit(session, this.name, this.icon);
        return true;
    }

    // Como el cuadro de transformación de Kaint: tiradores redondos, el punto de giro (un círculo
    // con una cruz que gira con la caja), el botón para devolverlo al centro si se movió y el icono
    // de mover abajo a la derecha. El contorno es el de la selección (lo dibuja el lienzo).
    paintOverlay(ctx, view) {
        const s = this.session();
        const dragging = this.drag && this.drag.kind !== "pivot";
        const box = dragging ? this.drag.session.box : this.restBox();
        if (!box || (!s && this.doc.selection.isEmpty()))
            return;
        // La selección se ve donde quedará; mientras se arrastra (salvo que en Configuración no se
        // oculte nada), solo el icono de mover y, al girar, el punto de giro: sin el contorno
        // tampoco (MoveSelectedTool::paintOverlay de Kaint).
        const hide = dragging && Settings.get("hideMoveBox") !== false;
        if (s && dragging && !hide)
            view.strokeSelection(ctx, s.selBase, selectionMatrix(s, box.matrix()));
        const g = this.viewGeometry(box);
        ctx.save();
        // Los tiradores laten como en Paint.NET (handlePulse), cada uno con su desfase.
        if (!hide)
            g.handles.forEach((v, i) => {
                ctx.globalAlpha = handlePulse(i + 1);
                drawHandle(ctx, v, "circle");
            });
        if (!hide || this.drag.kind === "rotate") {
            ctx.globalAlpha = handlePulse(0);
            drawPivot(ctx, g.pivot, box.angle);
            ctx.globalAlpha = 1;
            if (box.pivotMoved() && !hide)
                drawHandle(ctx, g.reset, "resetPivot", !!this.resetHot, g.resetAngle, this.resetPress === box);
        }
        ctx.globalAlpha = handlePulse(9);
        drawHandle(ctx, g.moveIcon, "move");
        ctx.restore();
    }

    hidesSelectionOutline() {
        return !!this.drag && this.drag.kind !== "pivot" && Settings.get("hideMoveBox") !== false;
    }
}

// Lo que ocupa lo dibujado en una capa (null si está vacía).
function alphaBounds(layer) {
    const w = layer.canvas.width, h = layer.canvas.height, data = layer.ctx.getImageData(0, 0, w, h).data;
    let x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (let y = 0, i = 3; y < h; y++)
        for (let x = 0; x < w; x++, i += 4)
            if (data[i]) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                y1 = y;
            }
    return x1 < 0 ? null : { x: x0, y: y0, w: x1 - x0 + 1, h: y1 - y0 + 1 };
}

// La matriz que lleva la selección de una sesión de Mover a la imagen: la del recuadro o, si es la
// forma de algo pegado (en sus propios píxeles), esa desde donde se pegó.
function selectionMatrix(session, matrix) {
    return session.selAt ? matrix.multiply(new DOMMatrix().translate(session.selAt.x, session.selAt.y)) : matrix;
}

export class MoveSelectedTool extends MoveToolBase {
    get options() { return ["interpolation", "gamma", "selectionQuality", "finish"]; }

    // --- Capa 3D delante (Layer3D::boxPress de Kaint) -------------------------------------------
    // Sin Girar, Mover o Tamaño elegidos en su barra, el cuadro rodea el modelo dibujado y lo que se
    // hace con él cambia la vista del modelo (no sus píxeles): dentro se mueve, con los tiradores
    // cambia el tamaño (sin estirarlo) y justo fuera del borde, o con el botón derecho, gira.

    model3d() {
        const c = this.app.layer3d;
        return c?.active() && !c.engaged ? c : null;
    }

    // El cuadro del modelo (con su punto de giro) mientras la escena no cambie.
    modelBox() {
        const l = this.app.layer3d.layer;
        if (this.model?.layer !== l || this.model.scene !== l.scene3d) {
            const b = alphaBounds(l);
            this.model = { layer: l, scene: l.scene3d, box: b ? new TransformBox(b) : null };
        }
        return this.model.box;
    }

    // La vista con lo que se le hizo al cuadro: el centro del modelo va donde lo lleva y el giro y
    // la escala del cuadro son los del modelo.
    modelView(box, view) {
        const m = box.matrix(), det = m.a * m.d - m.b * m.c;
        if (det <= 1e-9)
            return null;
        const cx = this.doc.width / 2, cy = this.doc.height / 2;
        const o = m.transformPoint({ x: cx + (view.x || 0), y: cy + (view.y || 0) });
        let roll = ((view.roll || 0) - (Math.atan2(m.b, m.a) * 180) / Math.PI) % 360;
        if (roll > 180) roll -= 360;
        if (roll <= -180) roll += 360;
        return { ...view, x: o.x - cx, y: o.y - cy, roll, scale: Math.min(50, Math.max(0.02, view.scale * Math.sqrt(det))) };
    }

    hint() {
        return this.model3d() ? tr("Arrastra el modelo 3D para moverlo y los controles para cambiar su tamaño. Arrastra con el botón derecho del ratón, o justo fuera del borde, para girarlo.")
                              : super.hint();
    }

    isBusy() {
        return !!this.drag3d || super.isBusy();
    }

    onPointerDown(e) {
        const c = this.model3d();
        if (!c)
            return super.onPointerDown(e);
        const box = (e.button === "left" || e.button === "right") && this.modelBox();
        if (!box)
            return;
        const hit = this.hit(e, box);
        if (hit.kind === "resetPivot") {
            box.pivot = null;
            this.view.update();
            return;
        }
        const l = c.layer, p = { x: e.x, y: e.y }, pivot = box.pivotPoint();
        this.drag3d = { ...hit, box, layer: l, scene: l.scene3d, view: l.scene3d.view, next: null, frame: 0, start: box.save(), from: p, pivot,
                        fromAngle: Math.atan2(p.y - pivot.y, p.x - pivot.x) };
        if (hit.kind === "resize")
            this.view.setCursor(handCursor(true));
    }

    onPointerMove(e) {
        const d = this.drag3d;
        if (!d) {
            if (!this.model3d())
                return super.onPointerMove(e);
            const box = this.modelBox();
            const hit = box ? this.hit(e, box) : { kind: "none" };
            if ((hit.kind === "resetPivot") !== !!this.resetHot) {
                this.resetHot = hit.kind === "resetPivot";
                this.view.update();
            }
            this.view.setCursor(!box ? "default" : hit.kind === "resize" ? handCursor(false) : hit.kind === "rotate" ? rotateCursor(this.angleTo(box, e))
                                : hit.kind === "pivot" || hit.kind === "resetPivot" ? "default" : "move");
            return;
        }
        const box = d.box, p = { x: e.x, y: e.y };
        if (d.kind === "pivot") {
            box.setPivot(p);
            this.view.update();
            return;
        }
        if (d.kind === "move") {
            box.tx = d.start.tx + p.x - d.from.x;
            box.ty = d.start.ty + p.y - d.from.y;
        } else if (d.kind === "resize") {
            box.resize(d.handle, p, true);
            // Por un lado, también proporcional.
            if (d.handle % 2) {
                const k = d.handle === 1 || d.handle === 5 ? Math.abs(box.sy) : Math.abs(box.sx);
                box.sx = Math.sign(box.sx || 1) * k;
                box.sy = Math.sign(box.sy || 1) * k;
            }
        } else {
            box.restore(d.start);
            let delta = Math.atan2(p.y - d.pivot.y, p.x - d.pivot.x) - d.fromAngle;
            if (e.shift)
                delta = Math.round((d.start.angle + delta) / (Math.PI / 12)) * (Math.PI / 12) - d.start.angle;
            box.rotateAround(delta, d.pivot);
            this.setHint(tr("Ángulo: %1°", ((-box.angle * 180) / Math.PI).toFixed(2)));
            this.view.setCursor(rotateCursor(this.angleTo(box, e), true));
        }
        const v = this.modelView(box, d.view);
        if (v)
            d.next = v;
        // Uno por fotograma, sin suavizar (al soltar se dibuja bien).
        if (d.next && !d.frame)
            d.frame = requestAnimationFrame(() => {
                d.frame = 0;
                if (this.drag3d !== d || d.layer.scene3d !== d.scene)
                    return;
                drawScene(d.layer, { ...d.scene, view: d.next }, true);
                this.doc.pixelsChanged(d.layer);
            });
        this.view.update();
    }

    onPointerUp(e) {
        const d = this.drag3d;
        if (!d)
            return super.onPointerUp(e);
        this.drag3d = null;
        cancelAnimationFrame(d.frame);
        this.setHint(this.hint());
        if (d.kind !== "pivot") {
            d.box.restore(d.start);
            const c = this.app.layer3d;
            if (d.next && c.layer === d.layer && d.layer.scene3d === d.scene)
                c.apply({ view: d.next }, d.kind === "move" ? tr("Mover el modelo 3D") : d.kind === "resize" ? tr("Tamaño del modelo 3D") : tr("Girar el modelo 3D"));
        }
        this.view.update();
    }

    cancel() {
        const d = this.drag3d;
        if (d) {
            this.drag3d = null;
            cancelAnimationFrame(d.frame);
            d.box.restore(d.start);
            if (d.next && d.layer.scene3d === d.scene) {
                drawScene(d.layer);
                this.doc?.pixelsChanged(d.layer);
            }
            this.view?.update();
        }
        super.cancel();
    }

    onKeyDown(e) {
        const c = this.model3d();
        if (!c)
            return super.onKeyDown(e);
        const step = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[e.key];
        if (!step || this.drag3d)
            return false;
        const k = e.shiftKey ? 10 : 1, v = c.layer.scene3d.view;
        c.apply({ view: { x: (v.x || 0) + step[0] * k, y: (v.y || 0) + step[1] * k } }, tr("Mover el modelo 3D"));
        return true;
    }

    paintOverlay(ctx, view) {
        if (!this.model3d())
            return super.paintOverlay(ctx, view);
        const d = this.drag3d, box = d?.box || this.modelBox();
        if (!box)
            return;
        const g = this.viewGeometry(box), dragging = !!d && d.kind !== "pivot";
        ctx.save();
        ctx.beginPath();
        g.corners.forEach((c, i) => (i ? ctx.lineTo(c.x, c.y) : ctx.moveTo(c.x, c.y)));
        ctx.closePath();
        ctx.lineWidth = 3;
        ctx.strokeStyle = "rgba(255,255,255,0.85)";
        ctx.stroke();
        ctx.lineWidth = 1;
        ctx.strokeStyle = "rgba(0,0,0,0.85)";
        ctx.stroke();
        if (!dragging) {
            g.handles.forEach((v, i) => {
                ctx.globalAlpha = handlePulse(i + 1);
                drawHandle(ctx, v, "circle");
            });
            ctx.globalAlpha = handlePulse(0);
            drawPivot(ctx, g.pivot, box.angle);
            ctx.globalAlpha = 1;
            if (box.pivotMoved())
                drawHandle(ctx, g.reset, "resetPivot", !!this.resetHot, g.resetAngle, false);
        } else if (d.kind === "rotate") {
            drawPivot(ctx, g.pivot, box.angle);
        }
        ctx.globalAlpha = handlePulse(9);
        drawHandle(ctx, g.moveIcon, "move");
        ctx.restore();
    }

    activate() {
        super.activate();
        if (!this.watchingSampling) {
            this.watchingSampling = true;
            AppState.addEventListener("tools", () => this.applySampling());
        }
    }

    // El muestreo y la corrección gamma de la barra se aplican al momento a lo que se mueve
    // (MoveSelectedTool::applySampling de Kaint).
    applySampling() {
        const s = this.session();
        if (!s?.step || this.drag || s.sampling === `${this.settings.moveInterpolation || "bicubic"}/${this.settings.moveGamma !== false}`)
            return;
        const doc = s.doc, layer = s.layer, a = s.step.area;
        this.render(s, true);
        doc.preview = null;
        layer.ctx.clearRect(a.x, a.y, a.w, a.h);
        layer.ctx.drawImage(s.preview, a.x, a.y, a.w, a.h, a.x, a.y, a.w, a.h);
        s.step.after = layer.ctx.getImageData(a.x, a.y, a.w, a.h);
        doc.pixelsChanged(layer, a);
    }

    get id() { return "moveselectedpixels"; }
    get name() { return tr("Mover píxeles"); }
    get icon() { return "moveselectedpixels"; }
    get letter() { return "M"; }

    // Todo el lienzo seleccionado (sin selección o con Seleccionar todo): el recuadro se ajusta a lo
    // que tiene píxeles la capa activa (como Paint.NET y MoveSelectedTool::lift de Kaint: los
    // tiradores, en las esquinas del dibujo y no del lienzo; antes, al girar un dibujo más pequeño
    // que el lienzo, quedaban lejos de él).
    restBounds(sel) {
        const b = super.restBounds(sel);
        return b && this.wholeCanvas(sel) ? this.contentRect() ?? b : b;
    }

    // Con todo el lienzo seleccionado, el contorno va donde los tiradores (lo que tiene píxeles):
    // antes rodeaba el lienzo entero y los tiradores solo el dibujo, y la selección parecía rota
    // (MoveSelectedTool::selectionOutlineRect de Kaint). Al mover, la selección ya es la de lo levantado.
    selectionOutlineRect() {
        return this.wholeCanvas(this.doc?.selection) ? this.contentRect() : null;
    }

    wholeCanvas(sel) {
        if (!Settings.get("moveContentOnly"))
            return false;
        const r = sel?.rect, doc = this.doc;
        return !!r && !sel.path && r.x === 0 && r.y === 0 && r.w === doc.width && r.h === doc.height;
    }

    // Lo que tiene píxeles la capa activa (null si está vacía o llena), mientras no cambie (cada
    // cambio de sus píxeles es un paso del historial).
    contentRect() {
        const doc = this.doc, layer = doc?.activeLayer, h = doc?.history, step = h ? h.steps[h.index] ?? null : null;
        if (!layer)
            return null;
        const c = this.content;
        if (c?.doc === doc && c.layer === layer && c.step === step && c.width === doc.width && c.height === doc.height)
            return c.rect;
        const w = doc.width, hh = doc.height, d = layer.ctx.getImageData(0, 0, w, hh).data;
        let x0 = w, y0 = hh, x1 = -1, y1 = -1;
        for (let y = 0; y < hh; ++y) {
            const row = y * w * 4;
            let first = -1, last = -1;
            for (let x = 0; x < w; ++x)
                if (d[row + x * 4 + 3]) {
                    if (first < 0)
                        first = x;
                    last = x;
                }
            if (first >= 0) {
                x0 = Math.min(x0, first);
                x1 = Math.max(x1, last);
                y0 = Math.min(y0, y);
                y1 = y;
            }
        }
        const rect = x1 < 0 || (x0 === 0 && y0 === 0 && x1 === w - 1 && y1 === hh - 1) ? null : { x: x0, y: y0, w: x1 - x0 + 1, h: y1 - y0 + 1 };
        this.content = { doc, layer, step, width: w, height: hh, rect };
        return rect;
    }

    // Sesión para arrastrar: la que sigue viva o, si no, los píxeles de la selección levantados.
    // Sin selección, como en Paint.NET, el clic selecciona todo el lienzo (ya se ve al pulsar).
    begin(e) {
        const doc = this.doc;
        if (!doc.activeLayer)
            return null;
        let session = e.ctrl ? null : this.session();
        if (!session && doc.selection.isEmpty()) {
            const before = doc.selection;
            doc.setSelection(Selection.rect(doc.width, doc.height, 0, 0, doc.width, doc.height));
            doc.pushSelection(before, tr("Seleccionar todo"), "edit-select-all");
            this.selectedAll = true;
        }
        if (!session) {
            session = this.lift(!!e.ctrl);
            this.current = session;
        }
        return session;
    }

    // Levanta los píxeles seleccionados y deja el hueco (con Ctrl, una copia donde estaban).
    lift(keepCopy) {
        const doc = this.doc, layer = doc.activeLayer;
        // Con todo el lienzo seleccionado, solo lo que tiene píxeles (restBounds).
        let sel = doc.selection;
        const content = this.wholeCanvas(sel) ? this.contentRect() : null;
        if (content)
            sel = Selection.rect(doc.width, doc.height, content.x, content.y, content.w, content.h);
        const b = sel.bounds();
        const floating = createCanvas(b.w, b.h);
        const f = context(floating);
        f.drawImage(layer.canvas, -b.x, -b.y);
        f.globalCompositeOperation = "destination-in";
        f.drawImage(sel.clipCanvas(AppState.selectionAntialias()), -b.x, -b.y);
        const base = cloneCanvas(layer.canvas);
        if (!keepCopy) {
            const h = context(base);
            h.globalCompositeOperation = "destination-out";
            h.drawImage(sel.clipCanvas(AppState.selectionAntialias()), 0, 0);
        }
        return { doc, layer, base, floating, selBase: sel, box: new TransformBox(b), preview: createCanvas(doc.width, doc.height), step: null };
    }

    // La capa con los píxeles en su sitio nuevo. Como en Paint.NET (Configuración), los movidos
    // reemplazan a los de debajo, también a los transparentes.
    render(s, exact = false) {
        const doc = s.doc, p = context(s.preview), m = s.box.matrix();
        // Solo se vuelve a dibujar la zona que cambia (donde estaban los píxeles y donde quedan): con
        // la capa entera en cada movimiento, las imágenes grandes iban a tirones.
        const now = this.floatingBounds(s, m);
        const area = s.drawn && s.drawnFor === s.preview ? unionRect(s.drawn, now) : { x: 0, y: 0, w: doc.width, h: doc.height };
        s.drawn = now;
        s.drawnFor = s.preview;
        if (area.w <= 0 || area.h <= 0)
            return;
        p.save();
        p.setTransform(1, 0, 0, 1, 0, 0);
        p.beginPath();
        p.rect(area.x, area.y, area.w, area.h);
        p.clip();
        p.globalCompositeOperation = "source-over";
        p.clearRect(area.x, area.y, area.w, area.h);
        p.drawImage(s.base, area.x, area.y, area.w, area.h, area.x, area.y, area.w, area.h);
        const smooth = s.box.sx !== 1 || s.box.sy !== 1 || !!s.box.angle;
        const full = m.multiply(new DOMMatrix().translate(s.box.base.x, s.box.base.y));
        if (Settings.get("replacePixels") && !s.blend) {
            // La máscara de la selección colocada tal como quedará (pixelada o suavizada, según la
            // calidad de la selección): con la escalada suavizada se salía medio píxel.
            const maskSmooth = smooth && AppState.selectionAntialias();
            p.setTransform(selectionMatrix(s, m));
            p.globalCompositeOperation = "destination-out";
            p.imageSmoothingEnabled = maskSmooth;
            p.drawImage(s.selBase.maskCanvas(), 0, 0);
            p.globalCompositeOperation = "source-over";
            // Como FloatingPixels::render de Kaint: lo remuestreado, recortado a la selección en su
            // sitio nuevo. Si no, al estirar el remuestreo dejaba un halo fuera de ella que se quedaba
            // en la capa (y, con Ctrl, que deja una copia, se iba acumulando).
            if (!s.clipCanvas || s.clipCanvas.width !== doc.width || s.clipCanvas.height !== doc.height)
                s.clipCanvas = createCanvas(doc.width, doc.height);
            const t = context(s.clipCanvas);
            t.save();
            t.setTransform(1, 0, 0, 1, 0, 0);
            t.globalCompositeOperation = "source-over";
            t.clearRect(area.x, area.y, area.w, area.h);
            t.beginPath();
            t.rect(area.x, area.y, area.w, area.h);
            t.clip();
            this.drawFloating(s, t, full, exact);
            t.setTransform(selectionMatrix(s, m));
            t.globalCompositeOperation = "destination-in";
            t.imageSmoothingEnabled = maskSmooth;
            t.drawImage(s.selBase.maskCanvas(), 0, 0);
            t.restore();
            p.setTransform(1, 0, 0, 1, 0, 0);
            p.drawImage(s.clipCanvas, area.x, area.y, area.w, area.h, area.x, area.y, area.w, area.h);
        } else {
            this.drawFloating(s, p, full, exact);
        }
        p.restore();
        doc.setPreview({ layer: s.layer, canvas: s.preview }, area);
    }

    // Rectángulo (en la imagen) que ocupan los píxeles con la transformación 'm', con un margen para
    // lo que el remuestreo pinta fuera del borde.
    floatingBounds(s, m) {
        const b = s.box.base;
        const pts = [[b.x, b.y], [b.x + b.w, b.y], [b.x, b.y + b.h], [b.x + b.w, b.y + b.h]].map(([x, y]) => m.transformPoint({ x, y }));
        const x0 = Math.floor(Math.min(...pts.map((q) => q.x))) - 3, y0 = Math.floor(Math.min(...pts.map((q) => q.y))) - 3;
        const x1 = Math.ceil(Math.max(...pts.map((q) => q.x))) + 3, y1 = Math.ceil(Math.max(...pts.map((q) => q.y))) + 3;
        return clampRect({ x: x0, y: y0, w: x1 - x0, h: y1 - y0 }, s.doc.width, s.doc.height);
    }

    // Los píxeles levantados con la transformación, el muestreo y la gamma de la barra
    // (FloatingPixels::render de Kaint): al reducir se promedian antes por áreas; el bicúbico y el
    // bilineal con gamma se calculan aquí (mientras se arrastra, si la zona es grande, se ve antes
    // con el del navegador; al soltar queda el exacto).
    drawFloating(s, p, full, exact) {
        const doc = s.doc, interp = this.settings.moveInterpolation || "bicubic", gamma = this.settings.moveGamma !== false;
        s.sampling = `${interp}/${gamma}`;
        if (full.a === 1 && full.b === 0 && full.c === 0 && full.d === 1 && Number.isInteger(full.e) && Number.isInteger(full.f)) {
            p.setTransform(1, 0, 0, 1, 0, 0);
            p.imageSmoothingEnabled = false;
            p.drawImage(s.floating, full.e, full.f);
            return;
        }
        // Mientras se arrastra una zona grande, directamente con el navegador (también al reducir: el
        // promedio por áreas en JavaScript se recalculaba en cada paso y las imágenes grandes iban a
        // tirones). Al soltar queda el exacto.
        const ours = isNearest(interp) ? exact || interp === "nearestaa" : interp !== "bilinear" || gamma;
        const fw = s.floating.width, fh = s.floating.height;
        const corners = [[0, 0], [fw, 0], [0, fh], [fw, fh]].map(([x, y]) => ({ x: full.a * x + full.c * y + full.e, y: full.b * x + full.d * y + full.f }));
        const bx0 = Math.max(0, Math.floor(Math.min(...corners.map((q) => q.x))) - 2), by0 = Math.max(0, Math.floor(Math.min(...corners.map((q) => q.y))) - 2);
        const bx1 = Math.min(doc.width, Math.ceil(Math.max(...corners.map((q) => q.x))) + 2), by1 = Math.min(doc.height, Math.ceil(Math.max(...corners.map((q) => q.y))) + 2);
        if (!exact && !(ours && (bx1 - bx0) * (by1 - by0) <= 40000)) {
            p.setTransform(full);
            p.imageSmoothingEnabled = !isNearest(interp);
            p.imageSmoothingQuality = interp === "bicubic" || interp === "anisotropic" ? "high" : interp === "multisample" ? "medium" : "low";
            p.drawImage(s.floating, 0, 0);
            return;
        }
        if (s.floatingFor !== s.floating) {
            s.floatingFor = s.floating;
            s.floatingData = context(s.floating).getImageData(0, 0, s.floating.width, s.floating.height);
            s.prefilter = {};
        }
        // El vecino más próximo no se promedia al reducir: como en Paint.NET, cada píxel es uno de la
        // imagen (promediado se veía suavizado, casi como el bicúbico).
        const pre = isNearest(interp) ? { image: s.floatingData, matrix: full } : prefiltered(s.floatingData, full, gamma, s.prefilter);
        const m = pre.matrix, iw = pre.image.width, ih = pre.image.height;
        const xs = [0, iw, 0, iw].map((x, i) => m.a * x + m.c * [0, 0, ih, ih][i] + m.e);
        const ys = [0, iw, 0, iw].map((x, i) => m.b * x + m.d * [0, 0, ih, ih][i] + m.f);
        const x0 = Math.max(0, Math.floor(Math.min(...xs)) - 2), y0 = Math.max(0, Math.floor(Math.min(...ys)) - 2);
        const x1 = Math.min(doc.width, Math.ceil(Math.max(...xs)) + 2), y1 = Math.min(doc.height, Math.ceil(Math.max(...ys)) + 2);
        if (x1 <= x0 || y1 <= y0)
            return;
        // El vecino más próximo exacto (el píxel bajo el centro de cada uno) al soltar; mientras se
        // arrastra, el del navegador, que da lo mismo. Mientras se arrastra, el remuestreo exacto (en
        // JavaScript) solo en zonas pequeñas.
        if (ours && (exact || (x1 - x0) * (y1 - y0) <= 40000)) {
            const tmp = new ImageData(x1 - x0, y1 - y0);
            drawTransformed(tmp, pre.image, new DOMMatrix().translate(-x0, -y0).multiply(m), interp, gamma);
            const c = createCanvas(tmp.width, tmp.height);
            context(c).putImageData(tmp, 0, 0);
            p.setTransform(1, 0, 0, 1, 0, 0);
            p.drawImage(c, x0, y0);
            return;
        }
        let source = s.floating;
        if (pre.image !== s.floatingData) {
            if (s.prefilter.canvasFor !== pre.image) {
                s.prefilter.canvasFor = pre.image;
                s.prefilter.canvas = createCanvas(iw, ih);
                context(s.prefilter.canvas).putImageData(pre.image, 0, 0);
            }
            source = s.prefilter.canvas;
        }
        p.setTransform(m);
        p.imageSmoothingEnabled = !isNearest(interp);
        p.imageSmoothingQuality = interp === "bicubic" || interp === "anisotropic" ? "high" : interp === "multisample" ? "medium" : "low";
        p.drawImage(source, 0, 0);
    }

    unmoved(s) {
        // Se soltó sin mover: la capa no cambia (la selección de todo, si se hizo, se queda).
        if (s.doc.preview?.canvas === s.preview)
            s.doc.setPreview(null);
        if (!s.step)
            this.current = null;
    }

    // Un paso del historial con la capa y la selección de antes y de después.
    commit(s, name, icon, selectionBefore = s.doc.selection) {
        const doc = s.doc, layer = s.layer;
        this.render(s, true);
        // Solo la zona que cambia: donde estaban los píxeles (al levantarlos, su sitio de antes; si
        // no, donde quedaron en el paso anterior) y donde quedan. Con la capa entera, cada paso
        // guardaba dos copias de toda la imagen y al soltar una grande había una pausa.
        const now = this.floatingBounds(s, s.box.matrix());
        const area = unionRect(s.committed || this.floatingBounds(s, new DOMMatrix()), now);
        s.committed = now;
        if (area.w <= 0 || area.h <= 0) {
            this.current = s;
            return;
        }
        const before = layer.ctx.getImageData(area.x, area.y, area.w, area.h);
        doc.preview = null;
        layer.ctx.clearRect(area.x, area.y, area.w, area.h);
        layer.ctx.drawImage(s.preview, area.x, area.y, area.w, area.h, area.x, area.y, area.w, area.h);
        const after = layer.ctx.getImageData(area.x, area.y, area.w, area.h);
        let selAfter = s.selBase.transformed(selectionMatrix(s, s.box.matrix()), this.settings.selectionAntialias, doc.width, doc.height);
        // (Con todo lo pegado que tiene píxeles fuera del lienzo: su recuadro.)
        if (s.selAt && selAfter.isEmpty())
            selAfter = Selection.rect(doc.width, doc.height, now.x, now.y, now.w, now.h);
        const apply = (data, sel) => {
            layer.ctx.putImageData(data, area.x, area.y);
            doc.setSelection(sel);
            doc.pixelsChanged(layer, area);
        };
        s.step = { name, icon, bytes: before.data.length + after.data.length, after, area,
                   undo: () => apply(before, selectionBefore), redo: () => apply(s.step.after, selAfter) };
        doc.selection = selAfter;
        doc.push(s.step);
        doc.pixelsChanged(layer, area);
        doc.emit("selection");
        this.current = s;
    }

    // Píxeles pegados: se colocan como un paso "Pegar" y quedan flotando (sin hueco debajo) para
    // moverlos después.
    // 'shape': la forma de lo pegado (en sus píxeles, entera); sin ella, el rectángulo. 'blend': se
    // mezcla con lo de debajo en vez de reemplazarlo (lo que viene de fuera con transparencia).
    startFloating(image, x, y, name, shape = null, blend = false) {
        const doc = this.doc;
        this.finish();
        const floating = createCanvas(image.width, image.height);
        context(floating).drawImage(image, 0, 0);
        const rect = { x, y, w: image.width, h: image.height };
        const s = {
            doc, layer: doc.activeLayer, base: cloneCanvas(doc.activeLayer.canvas), floating,
            // En los píxeles de lo pegado y con su sitio aparte (selAt): colocada en el lienzo quedaba
            // cortada si lo pegado es más grande que él y, al encogerlo, la selección era solo la del
            // trozo que había cabido (1.3.2).
            selBase: shape && !shape.isEmpty() ? shape : Selection.rect(image.width, image.height, 0, 0, image.width, image.height),
            selAt: { x, y },
            box: new TransformBox(rect), preview: createCanvas(doc.width, doc.height), step: null, blend,
        };
        this.render(s);
        this.commit(s, name, "edit-paste");
    }
}

export class MoveSelectionTool extends MoveToolBase {
    // Como en Kaint, solo Mover selección tiñe de azul el interior; Mover píxeles
    // deja ver los píxeles tal cual.
    get highlightSelection() {
        return true;
    }

    get options() { return ["moveQuality", "finish"]; }

    get id() { return "moveselection"; }
    get name() { return tr("Mover selección"); }
    get icon() { return "moveselection"; }
    get letter() { return "M"; }

    begin(e) {
        const doc = this.doc;
        let session = e.ctrl ? null : this.session();
        if (!session) {
            if (doc.selection.isEmpty())
                return null;
            session = { doc, selBase: doc.selection, box: new TransformBox(doc.selection.shapeBounds()), step: null };
            this.current = session;
        }
        return session;
    }

    render() {
        this.view.update();
    }

    unmoved(s) {
        if (!s.step)
            this.current = null;
        this.view.update();
    }

    commit(s, name, icon) {
        const doc = s.doc, before = doc.selection;
        const after = s.selBase.transformed(s.box.matrix(), AppState.selectionAntialias());
        s.step = { name, icon, undo: () => doc.setSelection(before), redo: () => doc.setSelection(after) };
        doc.setSelection(after);
        doc.push(s.step);
        this.current = s;
    }

    paintOverlay(ctx, view) {
        if (this.drag?.session)
            view.strokeSelection(ctx, this.drag.session.selBase, this.drag.session.box.matrix());
        super.paintOverlay(ctx, view);
    }
}
