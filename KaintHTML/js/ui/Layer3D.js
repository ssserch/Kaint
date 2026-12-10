// Las capas 3D en la ventana (como Layer3D de Kaint): la barra de arriba (girar, mover, tamaño,
// textura, luz y «Renderizar como imagen»), lo que hace el puntero en el lienzo con una capa 3D
// delante y abrir o importar un modelo. Lo que cambia entra en el historial como un cambio de las
// propiedades de la capa, que vuelve a dibujar la escena.

import { tr } from "../i18n.js";
import { Document, Layer } from "../core/Document.js";
import { openFile } from "../core/ImageIO.js";
import { defaultView, drawScene, loadModel } from "../core/Scene3D.js";
import { checkbox, Dialog, el, message, slider } from "./Dialogs.js";
import { icon } from "./Icons.js";

// Las herramientas que siguen sirviendo con una capa 3D (elegir, ver, tomar colores y Mover píxeles,
// que mueve, gira y cambia el tamaño del modelo con su cuadro); las demás se ponen en gris y, si ya
// estaba una, el puntero mueve el modelo.
const Compatible = new Set(["rectangleselect", "ellipseselect", "lassoselect", "magicwand", "magneticlasso", "objectselection",
                            "moveselection", "moveselectedpixels", "zoom", "pan", "colorpicker"]);

export class Layer3DController {
    static compatible(id) {
        return Compatible.has(id);
    }

    constructor(app) {
        this.app = app;
        this.mode = "rotate";
        this.drag = null;
        // Con Girar, Mover o Tamaño pulsado, también las herramientas compatibles mueven el modelo
        // (hasta cambiar de herramienta).
        this.engaged = false;
        this.wasActive = false;
        const button = (id, iconName, text, title, run) => {
            const b = el("button", { className: "tbutton", title, dataset: { mode: id || "", icon: iconName || "" } },
                         [iconName ? icon(iconName, 16) : "", el("span", { textContent: text })]);
            b.addEventListener("click", run);
            return b;
        };
        this.modes = [
            button("rotate", "object-rotate-right", tr("Girar"), tr("Arrastra en el lienzo para girar el modelo (con Mayús, se mueve; con Ctrl, cambia de tamaño)."),
                   () => this.setMode("rotate")),
            button("move", "moveselectedpixels", tr("Mover"), tr("Arrastra en el lienzo para mover el modelo."), () => this.setMode("move")),
            button("size", "transform-scale", tr("Tamaño"), tr("Arrastra hacia arriba o hacia abajo para cambiar el tamaño del modelo."),
                   () => this.setMode("size")),
        ];
        this.noTexture = button(null, null, tr("Texturas del modelo"), tr("Vuelve a las texturas que trae el modelo."),
                                () => this.apply({ texture: null }, tr("Textura del modelo 3D")));
        const render = el("button", { className: "layer3d-render", textContent: tr("Renderizar como imagen"),
                                      title: tr("Convierte la capa 3D en una capa normal con lo que se ve ahora (ya se puede pintar en ella).") });
        render.addEventListener("click", () => this.rasterize());
        this.bar = el("div", { className: "toolbar layer3d-bar", hidden: true }, [
            el("b", { className: "layer3d-title", textContent: "3D" }), ...this.modes, el("span", { className: "sep" }),
            button(null, "layer-import", tr("Textura…"), tr("Elige una imagen como textura de todo el modelo."), () => this.chooseTexture()),
            this.noTexture,
            button(null, "effect-brightness", tr("Iluminación…"), "", () => this.lighting()),
            button(null, "zoom-fit-best", tr("Restablecer la vista"), "", () => this.resetView()),
            el("span", { className: "sep" }), render,
        ]);
        document.getElementById("workspace").appendChild(this.bar);
        this.setMode("rotate", false);
        for (const type of ["document", "layers", "active"])
            app.addEventListener(type, () => this.refresh());
        app.tools?.addEventListener("changed", () => {
            this.engaged = false;
            app.view?.updateCursor?.();
            app.refreshHint?.();
        });
    }

    // Si el puntero, con esta herramienta, mueve el modelo.
    routes(tool) {
        return !!tool && this.active() && (this.engaged || !Compatible.has(tool.id));
    }

    get layer() {
        const l = this.app.doc?.activeLayer;
        return l?.scene3d ? l : null;
    }

    active() {
        return !!this.layer && !this.app.inGifEditor?.();
    }

    // El botón del modo elegido (su texto de ayuda va en la barra de estado).
    modeButton() {
        return this.modes.find((b) => b.dataset.mode === this.mode) || null;
    }

    setMode(mode, engage = true) {
        this.mode = mode;
        this.engaged = engage;
        this.app.view?.updateCursor?.();
        this.app.refreshHint?.();
        for (const b of this.modes)
            b.classList.toggle("checked", b.dataset.mode === mode);
    }

    refresh() {
        const l = this.layer;
        this.bar.hidden = !l;
        if (l)
            this.noTexture.disabled = !l.scene3d.texture;
        const active = this.active();
        if (active !== this.wasActive) {
            this.wasActive = active;
            this.engaged = false;
            const tools = this.app.tools;
            tools?.setBlocked(active ? tools.tools.filter((t) => !Compatible.has(t.id)).map((t) => t.id) : []);
            this.app.refreshHint?.();
            this.app.view?.updateCursor?.();
            this.app.view?.update?.();
        }
    }

    // La escena nueva en la capa activa (con su paso en el historial).
    apply(changes, name) {
        const doc = this.app.doc, l = this.layer;
        if (!l)
            return;
        const scene = { ...l.scene3d, ...changes, view: { ...l.scene3d.view, ...(changes.view || {}) } };
        const before = doc.layerState();
        l.setProps({ scene3d: scene });
        doc.layersChanged();
        doc.pushLayers(before, name, "layer-properties");
    }

    // --- Puntero -------------------------------------------------------------------------------

    press(te) {
        const l = this.layer;
        if (!l)
            return;
        this.drag = { x: te.x, y: te.y, scene: l.scene3d, view: l.scene3d.view, moved: false, frame: 0 };
    }

    move(te) {
        const d = this.drag, l = this.layer, doc = this.app.doc;
        if (!d || !l || l.scene3d !== d.scene)
            return;
        const dx = te.x - d.x, dy = te.y - d.y, v = { ...d.scene.view };
        const moving = te.shift || this.mode === "move", sizing = te.ctrl || (this.mode === "size" && !moving);
        const perPixel = 180 / Math.max(200, Math.min(doc.width, doc.height));
        if (sizing) {
            v.scale = Math.min(50, Math.max(0.02, v.scale * Math.exp(-dy * 0.004)));
        } else if (moving) {
            v.x += dx;
            v.y += dy;
        } else {
            v.yaw = (v.yaw + dx * perPixel) % 360;
            v.pitch = Math.min(180, Math.max(-180, v.pitch + dy * perPixel));
        }
        d.view = v;
        d.moved = true;
        // Uno por fotograma (mientras se arrastra, sin suavizar).
        if (!d.frame)
            d.frame = requestAnimationFrame(() => {
                d.frame = 0;
                if (this.drag !== d || this.layer !== l)
                    return;
                drawScene(l, { ...d.scene, view: d.view }, true);
                doc.pixelsChanged(l);
            });
    }

    release() {
        const d = this.drag;
        this.drag = null;
        if (!d)
            return;
        cancelAnimationFrame(d.frame);
        const l = this.layer;
        if (!l || !d.moved || l.scene3d !== d.scene)
            return;
        this.apply({ view: d.view }, this.mode === "move" ? tr("Mover el modelo 3D") : this.mode === "size" ? tr("Tamaño del modelo 3D") : tr("Girar el modelo 3D"));
    }

    // --- La barra ------------------------------------------------------------------------------

    resetView() {
        const l = this.layer;
        if (!l)
            return;
        const old = l.scene3d.view, v = defaultView();
        // La luz se queda como está: solo el ángulo, el tamaño y la posición.
        for (const k of ["lightYaw", "lightPitch", "lightColor", "lightIntensity", "ambient", "perspective", "smooth"])
            v[k] = old[k];
        this.apply({ view: v }, tr("Restablecer la vista 3D"));
    }

    async chooseTexture() {
        const [file] = await this.app.pickFiles(false);
        if (!file || !this.layer)
            return;
        try {
            const canvas = (await openFile(file)).flattened();
            let w = canvas.width, h = canvas.height, source = canvas;
            if (w > 4096 || h > 4096) {
                const k = 4096 / Math.max(w, h);
                source = new OffscreenCanvas(Math.round(w * k), Math.round(h * k));
                source.getContext("2d").drawImage(canvas, 0, 0, source.width, source.height);
                w = source.width;
                h = source.height;
            }
            const data = source.getContext("2d").getImageData(0, 0, w, h).data;
            this.apply({ texture: { width: w, height: h, data } }, tr("Textura del modelo 3D"));
        } catch {
            await message(tr("Textura del modelo 3D"), tr("No se pudo abrir «%1».", file.name));
        }
    }

    async lighting() {
        const l = this.layer, doc = this.app.doc;
        if (!l)
            return;
        const scene = l.scene3d, v = { ...scene.view }, defaults = defaultView();
        const dlg = new Dialog(tr("Iluminación del modelo 3D"), { iconName: "effect-brightness" });
        // Como los efectos: sin oscurecer la imagen, para ver bien cómo queda.
        dlg.backdrop.classList.add("see-through");
        dlg.element.classList.add("effect-dialog");
        // Una fila por valor: deslizador, número y «Restablecer» (al valor de fábrica).
        const controls = [];
        const row = (label, key, min, max, scale) => {
            const s = slider(Math.round(v[key] * scale), min, max, 1, () => preview());
            const reset = el("button", { className: "tbutton layer3d-reset", title: tr("Restablecer") }, [icon("edit-undo", 16)]);
            reset.addEventListener("click", () => {
                s.set(Math.round(defaults[key] * scale));
                preview();
            });
            s.append(reset);
            controls.push({ key, scale, s });
            return el("div", { className: "layer3d-row" }, [el("span", { textContent: label }), s]);
        };
        const color = el("input", { type: "color", value: v.lightColor });
        const perspective = checkbox(tr("Perspectiva (lo lejano se ve más pequeño)"), v.perspective);
        const smooth = checkbox(tr("Texturas suavizadas"), v.smooth);
        const restore = el("button", { textContent: tr("Restablecer todos") });
        restore.addEventListener("click", () => {
            for (const c of controls)
                c.s.set(Math.round(defaults[c.key] * c.scale));
            color.value = defaults.lightColor;
            perspective.input.checked = defaults.perspective;
            smooth.input.checked = defaults.smooth;
            preview();
        });
        dlg.body.append(row(tr("Dirección de la luz (horizontal):"), "lightYaw", -180, 180, 1),
                        row(tr("Dirección de la luz (vertical):"), "lightPitch", -90, 90, 1),
                        row(tr("Intensidad:"), "lightIntensity", 0, 200, 100), row(tr("Luz ambiente:"), "ambient", 0, 100, 100),
                        el("div", { className: "layer3d-row" }, [el("span", { textContent: tr("Color de la luz:") }), color]),
                        perspective, smooth, el("div", { className: "layer3d-restore" }, [restore]));
        let frame = 0;
        const preview = () => {
            for (const c of controls)
                v[c.key] = c.s.value() / c.scale;
            Object.assign(v, { lightColor: color.value, perspective: perspective.input.checked, smooth: smooth.input.checked });
            if (!frame)
                frame = requestAnimationFrame(() => {
                    frame = 0;
                    if (this.layer === l && l.scene3d === scene) {
                        drawScene(l, { ...scene, view: v }, true);
                        doc.pixelsChanged(l);
                    }
                });
        };
        for (const input of [color, perspective.input, smooth.input])
            input.addEventListener("input", preview);
        dlg.addButton(tr("Aceptar"), "ok", { isDefault: true });
        dlg.addButton(tr("Cancelar"), null);
        const ok = (await dlg.exec()) === "ok";
        cancelAnimationFrame(frame);
        if (this.layer !== l || l.scene3d !== scene)
            return;
        // Lo de antes otra vez (la vista previa no entra en el historial) y, si se aceptó, el cambio.
        drawScene(l);
        doc.pixelsChanged(l);
        if (ok)
            this.apply({ view: v }, tr("Iluminación del modelo 3D"));
    }

    rasterize() {
        const doc = this.app.doc, l = this.layer;
        if (!l)
            return;
        const before = doc.layerState();
        l.setProps({ scene3d: null });
        doc.layersChanged();
        doc.pushLayers(before, tr("Renderizar como imagen"), "layer-properties");
    }

    // --- Abrir e importar ----------------------------------------------------------------------

    static async sceneFor(file, companion) {
        const model = await loadModel(new Uint8Array(await file.arrayBuffer()), file.name, companion);
        return { model, view: defaultView(), texture: null, source: file.name };
    }

    static async warn(file, scene) {
        const w = scene.model.warnings;
        if (w.length)
            await message(tr("Modelo 3D"), tr("«%1» se abrió, pero:\n\n%2", file.name, [...w.slice(0, 8), w.length > 8 ? "…" : ""].join("\n").trim()),
                          "dialog-information");
    }

    static failed(title, file, e) {
        const why = e instanceof Error && e.message ? `\n${e.message}` : "";
        return message(title, tr("No se pudo abrir «%1».", file.name) + why);
    }

    // Una imagen nueva (fondo blanco) con el modelo en una capa 3D.
    async openModel(file, companion) {
        let scene;
        try {
            scene = await Layer3DController.sceneFor(file, companion);
        } catch (e) {
            await Layer3DController.failed(tr("Abrir"), file, e);
            return;
        }
        const doc = new Document(1280, 960, { name: file.name.replace(/\.[^.]+$/, ""), historyName: tr("Abrir imagen"), historyIcon: "document-open" });
        const layer = new Layer(doc.width, doc.height, tr("Capa %1", 2));
        layer.setProps({ scene3d: scene });
        doc.layers.push(layer);
        doc.active = 1;
        this.app.addDocument(doc);
        await Layer3DController.warn(file, scene);
    }

    // El modelo en una capa 3D nueva, encima de la activa.
    async importModel(file, companion) {
        const doc = this.app.doc;
        if (!doc)
            return this.openModel(file, companion);
        let scene;
        try {
            scene = await Layer3DController.sceneFor(file, companion);
        } catch (e) {
            await Layer3DController.failed(tr("Importar desde archivo"), file, e);
            return;
        }
        if (this.app.doc !== doc)
            return;
        let n = doc.layers.length + 1;
        while (doc.layers.some((l) => l.name === tr("Capa %1", n)))
            ++n;
        const before = doc.layerState();
        const layer = new Layer(doc.width, doc.height, tr("Capa %1", n));
        layer.setProps({ scene3d: scene });
        doc.layers.splice(doc.active + 1, 0, layer);
        doc.active += 1;
        doc.layersChanged();
        doc.emit("active");
        doc.pushLayers(before, tr("Importar modelo 3D"), "layer-import");
        await Layer3DController.warn(file, scene);
    }
}
