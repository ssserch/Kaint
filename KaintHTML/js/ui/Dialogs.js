// Diálogos de Kaint: la base modal (con el parpadeo de atención de paint.js al pulsar fuera),
// las tareas con opciones (TaskDialog) y los de Imagen y Capas, Configuración y Acerca de.
import { icon, originalPackUrl, packSlots } from "./Icons.js";
import { shortcutLabel } from "./Actions.js";
import { BlendModes, BlendNames, checkerPattern, thumbnail } from "../core/Raster.js";
import { delayFromName, MIN_DELAY, nameWithDelay } from "../core/Codecs.js";
import { MAX_WORKERS } from "../core/EffectRunner.js";
import { remember, Settings } from "../Settings.js";
import { AppState, defaultTools, LocalToolSettings, setToolDefaults, toolDefaults } from "../AppState.js";
import { ToolOptionsPanel } from "./ToolOptions.js";
import { CustomShapes } from "../core/CustomShapes.js";
import { DEFAULT_PACK, IconPacks, validId } from "../IconPacks.js";
import { download } from "../core/ImageIO.js";
import { Plugins } from "../plugins/Plugins.js";
import { UserFonts } from "../UserFonts.js";
import { REPOSITORY, VERSION } from "../version.js";
import { baseColors, ColorRoles, CustomBases, customColors, glassFrameColor, listedScheme, Presets, readDesign, resolveScheme, themeChoices, themeFromJson, themeToJson, Win7WindowColors, Win8DefaultColor,
         Win8StartColors, Win8WindowColors } from "./Themes.js";
import { BackgroundAccept, BackgroundDefaults, backgroundAlignment, backgroundType, clearBackground, isVideoFile, loadBackgroundFile, storeBackground } from "./Background.js";
import { unzip, zip } from "../core/Zip.js";
import { CustomLanguages, currentCustomLanguage, currentLanguage, plain, tr, trn } from "../i18n.js";
import { ResampleMethods } from "../core/Resample.js";
import { Effects } from "../core/Effects.js";
import { Customization } from "../Customization.js";
import { popupMenu } from "./Menu.js";
import { installPinch, isPhone, mobileMode, PanelScaleRange } from "./Mobile.js";
import { collabSettingsPage } from "../collab/CollabUI.js";

let openDialogs = 0;
// Todos los abiertos, también los que no bloquean (el último, delante).
const dialogStack = [];
// Configuración, mientras está abierta (se cierra al abrir desde ella la ventana de la sesión).
let openSettings = null;

export function dialogOpen() {
    return openDialogs > 0;
}

// Cierra el diálogo de delante, como con Esc (Atrás en Kaint.APK). Devuelve si había alguno.
export function closeTopDialog() {
    const top = dialogStack.at(-1);
    top?.close(null);
    return !!top;
}

// Cierra Configuración si está abierta (sus cambios ya están aplicados).
export function closeSettingsDialog() {
    openSettings?.close(null);
}

export function el(tag, props = {}, children = []) {
    const e = document.createElement(tag);
    for (const [k, v] of Object.entries(props)) {
        if (k === "style" && typeof v === "object") Object.assign(e.style, v);
        else if (k === "dataset") Object.assign(e.dataset, v);
        else if (k.startsWith("on")) e.addEventListener(k.slice(2), v);
        else if (k in e) {
            // Las propiedades de solo lectura (como "list") van como atributo.
            try { e[k] = v; } catch { e.setAttribute(k, v); }
        } else e.setAttribute(k, v);
    }
    for (const c of [].concat(children))
        if (c != null) e.append(c);
    return e;
}

export class Dialog {
    // 'modeless': no bloquea lo de detrás (se puede seguir editando la imagen con él abierto), como la
    // ventana de la sesión de Kaint.
    constructor(title, { iconName = null, modeless = false } = {}) {
        this.modeless = modeless;
        this.backdrop = el("div", { className: modeless ? "backdrop modeless" : "backdrop" });
        this.element = el("div", { className: "dialog", role: "dialog" });
        // Cabecera (se arrastra)
        const head = el("div", { className: "title" });
        if (iconName)
            head.appendChild(icon(iconName, 16));
        head.appendChild(el("span", { textContent: plain(title) }));
        const close = el("button", { className: "close", title: tr("Cerrar") });
        close.addEventListener("click", () => this.close(null));
        head.appendChild(close);
        this.element.appendChild(head);
        this.body = el("div", { className: "body" });
        this.element.appendChild(this.body);
        this.buttons = el("div", { className: "buttons" });
        this.element.appendChild(this.buttons);
        this.backdrop.appendChild(this.element);
        this.defaultValue = undefined;
        this.makeDraggable(head);
        this.lastAttention = 0;
        // Pulsar fuera: el diálogo llama la atención (sombra y título parpadean cinco veces).
        this.backdrop.addEventListener("pointerdown", (e) => {
            if (e.target !== this.backdrop)
                return;
            const now = performance.now();
            if (now - this.lastAttention < 250)
                return;
            this.lastAttention = now;
            this.element.classList.remove("attention");
            void this.element.offsetWidth;
            this.element.classList.add("attention");
            clearTimeout(this.attentionTimer);
            this.attentionTimer = setTimeout(() => this.element.classList.remove("attention"), 850);
        });
        this.backdrop.addEventListener("keydown", (e) => {
            e.stopPropagation();
            if (e.key === "Escape") {
                e.preventDefault();
                this.close(null);
            } else if (e.key === "Enter" && e.target.tagName !== "TEXTAREA" && e.target.tagName !== "BUTTON" && this.defaultValue !== undefined) {
                e.preventDefault();
                this.accept(this.defaultValue);
            }
        });
    }

    // Se mueve arrastrando la cabecera (también con el dedo: la cabecera no deja que el navegador se
    // quede el gesto, kaint.css) y la cabecera nunca sale de la pantalla. En el teléfono, pellizcar
    // con dos dedos sobre la ventana cambia su tamaño (se recuerda para las siguientes).
    makeDraggable(handle) {
        let start = null;
        handle.addEventListener("pointerdown", (e) => {
            if (e.target.closest("button") || e.button > 0 || this.fillsScreen())
                return;
            const r = this.element.getBoundingClientRect();
            // La posición sin la escala (offsetLeft/Top) y la de lo que se ve (para no salirse).
            start = { x: e.clientX, y: e.clientY, left: this.element.offsetLeft, top: this.element.offsetTop, rect: r, id: e.pointerId };
            handle.setPointerCapture(e.pointerId);
        });
        handle.addEventListener("pointermove", (e) => {
            if (!start || e.pointerId !== start.id)
                return;
            const r = start.rect;
            const dx = Math.min(innerWidth - 48 - r.left, Math.max(48 - r.right, e.clientX - start.x));
            const dy = Math.min(innerHeight - 32 - r.top, Math.max(-r.top, e.clientY - start.y));
            this.element.style.position = "fixed";
            this.element.style.margin = "0";
            this.element.style.left = `${start.left + dx}px`;
            this.element.style.top = `${start.top + dy}px`;
        });
        const end = () => (start = null);
        handle.addEventListener("pointerup", end);
        handle.addEventListener("pointercancel", end);
        handle.addEventListener("lostpointercapture", end);
        if (isPhone())
            this.setScale(Number(Settings.get("phoneDialogScale")) || 1);
        installPinch(this.element, {
            begin: () => (isPhone() && !this.fillsScreen() ? this.scale || 1 : null),
            update: (scale) => this.setScale(scale),
            end: (scale) => Settings.set("phoneDialogScale", scale),
        });
    }

    // En el teléfono, este diálogo ocupa toda la pantalla en vez de ser una ventana (kaint.css): sin
    // mover ni cambiar de tamaño, con una flecha para volver en lugar de la X.
    fillScreenOnPhone() {
        this.element.classList.add("fill-on-phone");
        this.back = el("button", { className: "back", title: tr("Volver") });
        this.back.addEventListener("click", () => this.close(null));
        this.element.querySelector(".title").prepend(this.back);
    }

    fillsScreen() {
        return isPhone() && this.element.classList.contains("fill-on-phone");
    }

    setScale(scale) {
        this.scale = scale;
        this.element.style.scale = scale === 1 ? "" : String(scale);
    }

    addButton(text, value, { isDefault = false } = {}) {
        const b = el("button", { className: "pushbutton" + (isDefault ? " default" : ""), textContent: plain(text) });
        b.addEventListener("click", () => this.accept(value));
        this.buttons.appendChild(b);
        if (isDefault)
            this.defaultValue = value;
        return b;
    }

    // Antes de aceptar se puede comprobar algo (validate devuelve false para seguir abierto).
    accept(value) {
        if (value !== null && this.validate && this.validate(value) === false)
            return;
        this.close(value);
    }

    exec() {
        if (!this.modeless)
            openDialogs++;
        // Al cerrarse, el foco vuelve a donde estaba (por ejemplo, al diálogo de un efecto después
        // de elegir un color).
        this.returnFocus = document.activeElement;
        dialogStack.push(this);
        document.body.appendChild(this.backdrop);
        // El foco entra ya (si no, un Esc o un Intro pulsado justo al abrirse se perdía); se repite
        // tras el primer pintado por si el navegador aún no lo aceptaba.
        // (A pantalla completa en el teléfono, no a un campo: sacaría el teclado nada más abrirse.)
        const focus = (this.fillsScreen() && this.back) || this.element.querySelector("input, select, textarea") || this.element.querySelector(".pushbutton.default")
            || this.element.querySelector(".title .close");
        focus?.focus({ preventScroll: true });
        setTimeout(() => this.backdrop.contains(document.activeElement) || focus?.focus({ preventScroll: true }), 0);
        return new Promise((resolve) => (this.resolve = resolve));
    }

    close(value) {
        if (!this.resolve)
            return;
        if (!this.modeless)
            openDialogs--;
        dialogStack.splice(dialogStack.indexOf(this), 1);
        this.backdrop.remove();
        if (this.returnFocus?.isConnected)
            this.returnFocus.focus({ preventScroll: true });
        const resolve = this.resolve;
        this.resolve = null;
        this.onClose?.(value);
        resolve(value);
    }
}

// --- Controles ---------------------------------------------------------------------------

export function numberInput(value, min, max, step = 1, decimals = 0) {
    const input = el("input", { type: "number", value: String(value), min: String(min), max: String(max), step: String(step) });
    input.read = () => {
        const v = parseFloat(input.value);
        return Number.isFinite(v) ? Math.min(max, Math.max(min, decimals ? v : Math.round(v))) : min;
    };
    return input;
}

export function checkbox(text, checked) {
    const input = el("input", { type: "checkbox", checked });
    const label = el("label", {}, [input, plain(text)]);
    label.input = input;
    return label;
}

// Una etiqueta con varios controles (un desplegable y un botón, como «Tema: … Personalizar…») no se
// asocia a ninguno: si no, el navegador pasa el :hover de la etiqueta a su primer control y, con el
// puntero sobre el botón, se marcaba el desplegable. (Las de un solo control, como las casillas,
// siguen asociadas.)
function unlinkLabels(node) {
    if (!(node instanceof Element))
        return;
    for (const label of node.matches("label") ? [node] : node.querySelectorAll("label"))
        if (!label.htmlFor && label.querySelectorAll("input, select, textarea, button").length > 1)
            label.htmlFor = "kaint-no-control";
}
if (typeof document !== "undefined" && document.body)
    new MutationObserver((records) => {
        for (const r of records)
            r.addedNodes.forEach(unlinkLabels);
    }).observe(document.body, { childList: true, subtree: true });

export function select(options, value) {
    const s = el("select");
    for (const [v, text] of options)
        s.appendChild(el("option", { value: v, textContent: plain(text) }));
    s.value = value;
    // Elegido con el ratón, deja de tener el foco: si no, se quedaba resaltado (Firefox lo pinta del
    // color de la selección) aunque el puntero ya no esté encima. Con el teclado, lo conserva.
    s.addEventListener("pointerdown", () => (s.byPointer = true));
    s.addEventListener("change", () => {
        if (s.byPointer)
            s.blur();
        s.byPointer = false;
    });
    return s;
}

// Deslizador con su número al lado.
export function slider(value, min, max, step = 1, onChange = null) {
    const range = el("input", { type: "range", min, max, step, value });
    const number = numberInput(value, min, max, step, step < 1 ? 2 : 0);
    const row = el("div", { style: { display: "flex", gap: "6px", alignItems: "center" } }, [range, number]);
    range.style.flex = "1";
    range.addEventListener("input", () => {
        number.value = range.value;
        onChange?.(parseFloat(range.value));
    });
    number.addEventListener("input", () => {
        range.value = number.value;
        onChange?.(number.read());
    });
    row.value = () => number.read();
    row.set = (v) => {
        range.value = number.value = v;
    };
    return row;
}

// --- Tareas ------------------------------------------------------------------------------

// Pregunta con opciones grandes (icono, título y explicación), como TaskDialog de Kaint.
export class TaskDialog extends Dialog {
    constructor(title, iconName, question, image = null) {
        super(title, { iconName });
        this.task = el("div", { className: "task" });
        const q = el("div", { className: "question" });
        if (image)
            q.appendChild(image);
        else if (iconName)
            q.appendChild(icon(iconName, 32));
        q.appendChild(el("div", { textContent: question, style: { whiteSpace: "pre-wrap", maxWidth: "420px" } }));
        this.task.appendChild(q);
        this.body.appendChild(this.task);
        this.buttons.remove();
        this.count = 0;
    }

    addChoice(iconName, title, description, isDefault = false) {
        const value = this.count++;
        const b = el("button", { className: "choice-button" }, [icon(iconName, 24), el("b", { textContent: plain(title) }),
                                                                 el("small", { textContent: description })]);
        b.addEventListener("click", () => this.close(value));
        this.task.appendChild(b);
        if (isDefault) {
            this.defaultValue = value;
            setTimeout(() => b.focus(), 0);
        }
        return value;
    }
}

// Abrir un GIF animado > Elegir los fotogramas (GifFramesDialog.cpp de Kaint): las miniaturas de
// todos con su número y su duración; un clic marca o desmarca cada uno, con botones para todos,
// ninguno o invertir. Devuelve { frames, asImages } o null.
export async function gifFramesDialog(doc, fileName) {
    const dlg = new Dialog(tr("Elegir los fotogramas"), { iconName: "document-open" });
    dlg.body.classList.add("gif-frames-dialog");
    const chosen = new Set(doc.layers.map((_, i) => i));
    const grid = el("div", { className: "gif-frames" });
    const count = el("span", { className: "count" });
    const openAs = select([["layers", tr("Capas de una imagen")], ["images", tr("Imágenes aparte")]], "layers");
    openAs.title = tr("Capas de una imagen: un fotograma en cada capa (se puede guardar como GIF animado). Imágenes aparte: cada fotograma se abre como una imagen.");
    const cells = doc.layers.map((layer, i) => {
        const cell = el("button", { className: "gif-frame", title: layer.name }, [
            thumbnail(layer.canvas, 96, 96, true, true),
            el("span", { textContent: tr("%1 · %2 ms", i + 1, delayFromName(layer.name, 100)) }),
        ]);
        cell.addEventListener("click", () => {
            chosen.has(i) ? chosen.delete(i) : chosen.add(i);
            sync();
        });
        return cell;
    });
    grid.append(...cells);
    const button = (text, fn) => {
        const b = el("button", { className: "pushbutton", textContent: text });
        b.addEventListener("click", () => {
            fn();
            sync();
        });
        return b;
    };
    const open = dlg.addButton(tr("Abrir"), "open", { isDefault: true });
    dlg.addButton(tr("Cancelar"), null);
    const sync = () => {
        cells.forEach((cell, i) => {
            cell.classList.toggle("checked", chosen.has(i));
            cell.setAttribute("aria-pressed", String(chosen.has(i)));
        });
        count.textContent = tr("%1 de %2", chosen.size, cells.length);
        open.disabled = chosen.size === 0;
        // Uno solo se abre como una imagen normal.
        openAs.disabled = chosen.size < 2;
    };
    dlg.validate = () => chosen.size > 0;
    dlg.body.append(
        el("p", { textContent: tr("Elige los fotogramas de «%1» que quieres abrir (un clic marca o desmarca cada uno).", fileName), style: { maxWidth: "640px" } }),
        grid,
        el("div", { className: "row-buttons" }, [
            button(tr("Todos"), () => cells.forEach((_, i) => chosen.add(i))),
            button(tr("Ninguno"), () => chosen.clear()),
            button(tr("Invertir"), () => cells.forEach((_, i) => (chosen.has(i) ? chosen.delete(i) : chosen.add(i)))),
            count, el("span", { style: { flex: "1" } }), el("span", { textContent: tr("Abrir como:") }), openAs,
        ]));
    sync();
    if ((await dlg.exec()) !== "open")
        return null;
    return { frames: [...chosen].sort((a, b) => a - b), asImages: openAs.value === "images" };
}

export async function message(title, text, iconName = "dialog-warning") {
    const dlg = new Dialog(title, { iconName });
    dlg.body.appendChild(el("div", { className: "task" }, [
        el("div", { className: "question" }, [icon(iconName, 32), el("div", { textContent: text, style: { whiteSpace: "pre-wrap", maxWidth: "420px" } })]),
    ]));
    dlg.addButton(tr("Aceptar"), true, { isDefault: true });
    return dlg.exec();
}

// Pregunta con Sí (el texto de 'yesText') y Cancelar: verdadero si se eligió sí.
export async function confirmDialog(title, text, yesText, iconName = "dialog-question") {
    const dlg = new Dialog(title, { iconName });
    dlg.body.appendChild(el("div", { className: "task" }, [
        el("div", { className: "question" }, [icon(iconName, 32), el("div", { textContent: text, style: { whiteSpace: "pre-wrap", maxWidth: "420px" } })]),
    ]));
    dlg.addButton(yesText, true);
    dlg.addButton(tr("Cancelar"), null, { isDefault: true });
    return (await dlg.exec()) === true;
}

// --- Imagen ------------------------------------------------------------------------------

// Tamaño en memoria de una capa (o de varias), como en los diálogos de Kaint.
function memoryText(w, h, layers = 1) {
    const mb = (w * h * 4 * layers) / (1024 * 1024), lang = currentLanguage();
    const n = (v, d) => v.toLocaleString(lang, { minimumFractionDigits: d, maximumFractionDigits: d });
    return mb >= 1024 ? tr("%1 GB", n(mb / 1024, 2)) : tr("%1 MB", n(mb, 1));
}

const MAX_SIDE = 65535;

// Recuadro con título (QGroupBox).
function groupBox(title, children) {
    return el("fieldset", { className: "group" }, [el("legend", { textContent: title }), ...children]);
}

// Tamaño como en los diálogos de Paint.NET (SizeEditor de Kaint): por porcentaje o absoluto,
// "Mantener la relación de aspecto", tamaño en píxeles y tamaño de impresión (resolución en
// píxeles/pulgada o píxeles/cm y ancho/alto en pulgadas o centímetros).
function sizeEditor(original, dpi, allowPercent, onChange) {
    const aspect = original.h > 0 ? original.w / original.h : 1;
    let currentDpi = dpi, updating = false;
    const element = el("div", { className: "size-editor" });
    let byPercent = null, percent = null, percentRow = null;
    if (allowPercent) {
        const name = `size-${Math.random().toString(36).slice(2)}`;
        // De fábrica, por tamaño absoluto (como Paint.NET y Kaint).
        byPercent = el("input", { type: "radio", name });
        const byAbsolute = el("input", { type: "radio", name, checked: true });
        percent = numberInput(100, 1, 10000);
        percentRow = el("span", { className: "with-unit" }, [percent, el("span", { textContent: "%" })]);
        element.append(el("div", { className: "row" }, [el("label", {}, [byPercent, tr("Por porcentaje:")]), percentRow]),
                       el("label", { className: "row" }, [byAbsolute, tr("Por tamaño absoluto")]));
        byPercent.addEventListener("change", () => updateMode());
        byAbsolute.addEventListener("change", () => updateMode());
        percent.addEventListener("input", () => onPercent());
    }
    const keep = checkbox(tr("Mantener la relación de aspecto"), true);
    element.appendChild(keep);

    // Como en Paint.NET: cada número en su campo y la unidad a la derecha.
    const width = numberInput(original.w, 1, MAX_SIDE), height = numberInput(original.h, 1, MAX_SIDE);
    const resolution = numberInput(0, 0.01, 99999, 0.01, 2);
    // Píxeles/centímetro por defecto; se recuerda la última unidad elegida.
    const unit = remember("resolutionUnit") === 0 ? 0 : 1;
    const resolutionUnit = select([["0", tr("píxeles/pulgada")], ["1", tr("píxeles/cm")]], String(unit));
    const printWidth = numberInput(0, 0.01, 999999, 0.01, 2), printHeight = numberInput(0, 0.01, 999999, 0.01, 2);
    const printUnit = select([["0", tr("pulgadas")], ["1", tr("centímetros")]], String(unit));
    const printHeightUnit = el("span");
    const label = (text) => el("label", { textContent: text });
    element.append(
        groupBox(tr("Tamaño en píxeles"), [el("div", { className: "size-grid" }, [
            label(tr("Anchura:")), width, el("span", { textContent: tr("píxeles") }),
            label(tr("Altura:")), height, el("span", { textContent: tr("píxeles") }),
            label(tr("Resolución:")), resolution, resolutionUnit,
        ])]),
        groupBox(tr("Tamaño de la impresión"), [el("div", { className: "size-grid" }, [
            label(tr("Anchura:")), printWidth, printUnit,
            label(tr("Altura:")), printHeight, printHeightUnit,
        ])]),
    );
    const fixed = (input, v) => (input.value = v.toFixed(2));
    const unitPixels = () => (resolutionUnit.value === "1" ? currentDpi / 2.54 : currentDpi);
    const clampSide = (v) => Math.min(MAX_SIDE, Math.max(1, Math.round(v)));
    const changed = () => onChange?.({ w: width.read(), h: height.read() });
    const syncPrint = () => {
        printHeightUnit.textContent = printUnit.selectedOptions[0]?.textContent || "";
        fixed(printWidth, width.read() / unitPixels());
        fixed(printHeight, height.read() / unitPixels());
    };
    const onPixels = (widthChanged) => {
        if (updating)
            return;
        if (keep.input.checked) {
            if (widthChanged)
                height.value = clampSide(width.read() / aspect);
            else
                width.value = clampSide(height.read() * aspect);
        }
        syncPrint();
        changed();
    };
    const setValue = (w, h) => {
        width.value = w;
        height.value = h;
        syncPrint();
        changed();
    };
    function onPercent() {
        if (!percent || !byPercent.checked)
            return;
        const f = percent.read() / 100;
        setValue(clampSide(original.w * f), clampSide(original.h * f));
    }
    function updateMode() {
        const p = byPercent?.checked ?? false;
        if (percent)
            percent.disabled = !p;
        for (const w of [width, height, printWidth, printHeight, keep.input])
            w.disabled = p;
        keep.classList.toggle("disabled", p);
        if (p)
            onPercent();
    }
    const onPrint = (widthChanged) => {
        if (widthChanged)
            width.value = clampSide(printWidth.read() * unitPixels());
        else
            height.value = clampSide(printHeight.read() * unitPixels());
        onPixels(widthChanged);
    };
    width.addEventListener("input", () => onPixels(true));
    height.addEventListener("input", () => onPixels(false));
    printWidth.addEventListener("input", () => onPrint(true));
    printHeight.addEventListener("input", () => onPrint(false));
    resolution.addEventListener("input", () => {
        // La resolución exacta solo cambia cuando se escribe otra (el campo la muestra redondeada).
        currentDpi = resolutionUnit.value === "1" ? resolution.read() * 2.54 : resolution.read();
        if (keep.input.checked && !byPercent?.checked) {
            width.value = clampSide(printWidth.read() * unitPixels());
            onPixels(true);
        } else {
            syncPrint();
            changed();
        }
    });
    resolutionUnit.addEventListener("change", () => {
        const u = Number(resolutionUnit.value);
        fixed(resolution, u === 1 ? currentDpi / 2.54 : currentDpi);
        remember("resolutionUnit", u);
        printUnit.value = String(u);
        syncPrint();
    });
    printUnit.addEventListener("change", () => {
        resolutionUnit.value = printUnit.value;
        resolutionUnit.dispatchEvent(new Event("change"));
    });
    keep.input.addEventListener("change", () => keep.input.checked && onPixels(true));
    fixed(resolution, unit === 1 ? dpi / 2.54 : dpi);
    syncPrint();
    updateMode();
    return {
        element,
        value: () => ({ w: width.read(), h: height.read() }),
        dpi: () => currentDpi,
        setKeepAspect(on) { keep.input.checked = on; },
        // El ancho con el foco y su número elegido, para escribir directamente.
        focusWidth() {
            width.focus();
            width.select();
        },
    };
}

export async function newImageDialog(width, height, dpi = 96) {
    const dlg = new Dialog(tr("Imagen nueva"), { iconName: "document-new" });
    const memory = el("div");
    const size = sizeEditor({ w: width, h: height }, dpi, false, (s) => (memory.textContent = tr("Nuevo tamaño: %1", memoryText(s.w, s.h))));
    size.setKeepAspect(false);
    const bg = select([["white", tr("Blanco")], ["secondary", tr("Color secundario")], ["transparent", tr("Transparente")]], "white");
    memory.textContent = tr("Nuevo tamaño: %1", memoryText(width, height));
    // Como en Paint.NET: el tamaño en memoria arriba; el fondo, abajo.
    dlg.body.appendChild(el("div", { className: "size-dialog" }, [
        memory, size.element, el("div", { className: "row" }, [el("label", { textContent: tr("Fondo:") }), bg]),
    ]));
    dlg.addButton(tr("Aceptar"), "ok", { isDefault: true });
    dlg.addButton(tr("Cancelar"), null);
    // Como en Paint.NET: el ancho, elegido, listo para escribir el tamaño.
    setTimeout(() => size.focusWidth(), 0);
    const r = await dlg.exec();
    return r ? { width: size.value().w, height: size.value().h, background: bg.value, dpi: size.dpi() } : null;
}

export async function resizeDialog(width, height, dpi = 96) {
    const dlg = new Dialog(tr("Cambiar el tamaño"), { iconName: "transform-scale" });
    const method = select(ResampleMethods.map(([id, name]) => [id, tr(name)]), "adaptive");
    const gamma = checkbox(tr("Corrección gamma (en luz lineal)"), false);
    gamma.title = tr("Calcula el remuestreo en luz lineal: los detalles finos conservan su brillo");
    const memory = el("span");
    const update = (s) => (memory.textContent = tr("%1 × %2 (%3 por capa)", s.w, s.h, memoryText(s.w, s.h)));
    const size = sizeEditor({ w: width, h: height }, dpi, true, update);
    update(size.value());
    dlg.body.appendChild(el("div", { className: "size-dialog" }, [
        el("div", { className: "row" }, [el("label", { textContent: tr("Remuestreo:") }), method]),
        el("div", { className: "row indent" }, [gamma]),
        size.element,
        el("div", { className: "row" }, [el("span", { textContent: tr("Tamaño actual: %1 × %2 · nuevo:", width, height) }), memory]),
    ]));
    dlg.addButton(tr("Aceptar"), "ok", { isDefault: true });
    dlg.addButton(tr("Cancelar"), null);
    const r = await dlg.exec();
    return r ? { width: size.value().w, height: size.value().h, method: method.value, gamma: gamma.input.checked, dpi: size.dpi() } : null;
}

// Una flecha negra hacia (dx, dy), como las del anclaje de Paint.NET (sobre sus casillas gris
// claro): asta fina y punta triangular, en 15 px.
function anchorArrow(dx, dy) {
    const len = Math.hypot(dx, dy), ux = dx / len, uy = dy / len, px = -uy, py = ux, c = 7.5;
    const tip = [c + ux * 6, c + uy * 6], tail = [c - ux * 6, c - uy * 6], base = [tip[0] - ux * 5, tip[1] - uy * 5];
    const f = (v) => v.toFixed(2);
    const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="15" height="15" viewBox="0 0 15 15">`
        + `<line x1="${f(tail[0])}" y1="${f(tail[1])}" x2="${f(base[0] + ux * 0.5)}" y2="${f(base[1] + uy * 0.5)}" stroke="#000" stroke-width="1.4"/>`
        + `<polygon points="${f(tip[0])},${f(tip[1])} ${f(base[0] + px * 3.5)},${f(base[1] + py * 3.5)} ${f(base[0] - px * 3.5)},${f(base[1] - py * 3.5)}" fill="#000"/></svg>`;
    return el("img", { src: `data:image/svg+xml,${encodeURIComponent(svg)}`, width: 15, height: 15, alt: "" });
}

// La casilla del ancla, como en Paint.NET: una imagen (marco gris, fondo blanco, una nube gris y
// montañas azules) en 16 px.
function anchorPicture() {
    const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" viewBox="0 0 16 16">`
        + `<rect x="0.5" y="0.5" width="15" height="15" fill="#fff" stroke="#6d6e71"/>`
        + `<g fill="#c4c6c8"><ellipse cx="4.6" cy="5" rx="1.7" ry="1.5"/><ellipse cx="6.6" cy="4.2" rx="2.1" ry="2"/>`
        + `<rect x="3" y="4.6" width="5.8" height="2.2" rx="1"/></g>`
        + `<polygon points="1.5,14.5 4,11 6.6,7.4 8.4,9.6 10.6,6.4 14.5,14.5" fill="#3e79b4"/></svg>`;
    return el("img", { src: `data:image/svg+xml,${encodeURIComponent(svg)}`, width: 16, height: 16, alt: "" });
}

// fill: 0 transparente, 1 el color principal, 2 el secundario (lo nuevo de la capa de abajo).
export async function canvasSizeDialog(width, height, dpi = 96) {
    const dlg = new Dialog(tr("Tamaño del lienzo"), { iconName: "transform-crop-and-resize" });
    const memory = el("span", { textContent: memoryText(width, height) });
    const size = sizeEditor({ w: width, h: height }, dpi, true, (s) => (memory.textContent = memoryText(s.w, s.h)));
    size.setKeepAspect(false);
    // Opciones, como en Paint.NET 5: el ancla en un desplegable y, debajo, la rejilla de casillas
    // (botones de Windows: gris claro, la del ancla en azul) con flechas hacia donde crece el
    // lienzo; y con qué se rellena lo nuevo.
    const names = [tr("Arriba a la izquierda"), tr("Arriba"), tr("Arriba a la derecha"), tr("Izquierda"), tr("Centro"), tr("Derecha"),
                   tr("Abajo a la izquierda"), tr("Abajo"), tr("Abajo a la derecha")];
    const list = select(names.map((n, i) => [i, n]), 4);
    let anchor = [1, 1];
    const cells = [];
    const updateArrows = () => cells.forEach((b, i) => {
        const r = Math.floor(i / 3), c = i % 3, dr = r - anchor[1], dc = c - anchor[0];
        b.classList.toggle("checked", dr === 0 && dc === 0);
        b.replaceChildren();
        if (dr === 0 && dc === 0)
            b.appendChild(anchorPicture());
        else if (Math.abs(dr) <= 1 && Math.abs(dc) <= 1)
            b.appendChild(anchorArrow(dc, dr));
    });
    const setAnchor = (i) => {
        anchor = [i % 3, Math.floor(i / 3)];
        list.value = String(i);
        updateArrows();
    };
    const grid = el("div", { className: "anchor-grid" });
    for (let i = 0; i < 9; ++i) {
        const b = el("button", { className: "anchor-cell", type: "button", title: names[i] });
        b.addEventListener("click", () => setAnchor(i));
        cells.push(b);
        grid.appendChild(b);
    }
    list.addEventListener("change", () => setAnchor(Number(list.value)));
    updateArrows();
    // Se recuerda el último; la primera vez, el de siempre (el color secundario).
    const saved = remember("canvasFill");
    const fill = select([[0, tr("Transparente")], [1, tr("Color principal")], [2, tr("Color secundario")]],
                        Number.isInteger(saved) && saved >= 0 && saved <= 2 ? saved : 2);
    fill.title = tr("Con qué se rellena lo que se añade al lienzo: con un color, solo en la capa de abajo (las demás quedan transparentes)");
    fill.addEventListener("change", () => remember("canvasFill", Number(fill.value)));
    const options = el("div", { className: "canvas-options" }, [
        el("span", { textContent: tr("Ancla:") }), list,
        el("span"), grid,
        el("span", { textContent: tr("Relleno:") }), fill,
    ]);
    dlg.body.appendChild(el("div", { className: "size-dialog" }, [
        el("div", { textContent: tr("Tamaño actual: %1 × %2 píxeles", width, height) }),
        size.element,
        groupBox(tr("Opciones"), [options]),
        el("div", { className: "row" }, [el("span", { textContent: tr("Memoria por capa:") }), memory]),
    ]));
    dlg.addButton(tr("Aceptar"), "ok", { isDefault: true });
    dlg.addButton(tr("Cancelar"), null);
    const r = await dlg.exec();
    return r ? { width: size.value().w, height: size.value().h, anchor, dpi: size.dpi(), fill: Number(fill.value) } : null;
}

// Propiedades de la capa con vista previa al momento (onPreview recibe las propiedades). Como
// en Paint.NET 5: Nombre, Opacidad, Modo de fusión y Visible.
export async function layerPropertiesDialog(props, onPreview) {
    const dlg = new Dialog(tr("Propiedades de la capa"), { iconName: "layer-properties" });
    const name = el("input", { type: "text", value: props.name });
    const visible = checkbox(tr("Visible"), props.visible);
    const alphaLock = checkbox(tr("Bloquear la transparencia"), !!props.alphaLock);
    alphaLock.title = tr("Al pintar, solo cambia el color de lo que ya hay; lo transparente sigue transparente.");
    const blend = select(BlendModes.map((m) => [m, tr(BlendNames[m][0])]), props.blend);
    const opacity = slider(props.opacity, 0, 255, 1);
    const current = () => ({ name: name.value || props.name, visible: visible.input.checked, blend: blend.value, opacity: opacity.value(),
                             alphaLock: alphaLock.input.checked });
    for (const c of [name, visible.input, alphaLock.input, blend, ...opacity.querySelectorAll("input")])
        c.addEventListener("input", () => onPreview(current()));
    dlg.body.appendChild(el("div", { className: "layer-props" }, [
        el("label", { textContent: tr("Nombre") }), name,
        el("label", { textContent: tr("Opacidad") }), opacity,
        el("div", { className: "row" }, [el("label", { textContent: tr("Modo de fusión:") }), blend]),
        visible,
        alphaLock,
    ]));
    dlg.addButton(tr("Aceptar"), "ok", { isDefault: true });
    dlg.addButton(tr("Cancelar"), null);
    const r = await dlg.exec();
    return r ? current() : null;
}

// Imagen > Perfil de colores (ColorProfileDialog de Kaint, como Paint.NET 5): el perfil actual y
// otro de la lista o de un archivo .icc para convertir los colores (los píxeles cambian y la
// imagen se ve igual) o asignarlo (solo cambia cómo se interpretan). Devuelve null o
// { result: "convert" | "assign", profile }.
export async function colorProfileDialog(current) {
    const { NamedProfiles, describe, readIcc, sameProfile, SRGB } = await import("../core/ColorProfiles.js");
    current ||= SRGB;
    const dlg = new Dialog(tr("Perfil de colores"), { iconName: "color-profile" });
    const profiles = [];
    const list = el("select", { style: { minWidth: "220px" } });
    const add = (p, selectIt) => {
        let index = profiles.findIndex((q) => sameProfile(q, p));
        if (index < 0) {
            profiles.push(p);
            list.appendChild(el("option", { value: profiles.length - 1, textContent: describe(p) }));
            index = profiles.length - 1;
        }
        if (selectIt)
            list.value = index;
    };
    // Los mismos perfiles que ofrece Paint.NET.
    NamedProfiles.forEach((p) => add(p, false));
    add(current, true);
    const load = el("button", { className: "tbutton", type: "button", title: tr("Cargar un perfil de color (.icc, .icm)") }, [icon("document-open", 16)]);
    const save = el("button", { className: "tbutton", type: "button", title: tr("Guardar el perfil elegido como archivo .icc") }, [icon("document-save", 16)]);
    load.addEventListener("click", () => {
        const input = el("input", { type: "file", accept: ".icc,.icm" });
        input.addEventListener("change", async () => {
            const f = input.files?.[0];
            const p = f ? readIcc(new Uint8Array(await f.arrayBuffer())) : null;
            if (!p) {
                await message(tr("Perfil de colores"), tr("El archivo no contiene un perfil de color RGB válido."));
                return;
            }
            add(p, true);
            update();
        });
        input.click();
    });
    save.addEventListener("click", () => {
        const p = profiles[Number(list.value)];
        const a = el("a", { href: URL.createObjectURL(new Blob([p.icc], { type: "application/vnd.iccprofile" })), download: `${describe(p)}.icc` });
        a.click();
        setTimeout(() => URL.revokeObjectURL(a.href), 1000);
    });
    dlg.body.appendChild(el("div", { className: "profile-grid" }, [
        el("span", { textContent: tr("Actual:") }), el("b", { textContent: describe(current) }),
        el("span", { textContent: tr("Nuevo:") }), el("span", { className: "row" }, [list, load, save]),
    ]));
    const convert = dlg.addButton(tr("Convertir"), "convert");
    const assign = dlg.addButton(tr("Asignar"), "assign");
    dlg.addButton(tr("Cancelar"), null);
    convert.title = tr("Convierte los colores al perfil nuevo: los píxeles cambian y la imagen se ve igual.");
    assign.title = tr("Asigna el perfil nuevo sin tocar los píxeles: cambia cómo se interpretan sus colores.");
    // Igual que Paint.NET: con el mismo perfil no hay nada que hacer.
    const update = () => (convert.disabled = assign.disabled = sameProfile(profiles[Number(list.value)], current));
    list.addEventListener("change", update);
    update();
    const r = await dlg.exec();
    return r ? { result: r, profile: profiles[Number(list.value)] } : null;
}

// Imagen > Animación (AnimationDialog de Kaint): la duración de cada fotograma de un GIF (cada
// capa visible, la de abajo primero) con una vista previa que se reproduce. Devuelve null o un
// Map índice de capa → nombre nuevo (la duración va en el nombre: "Fotograma 1 (100ms)").
export async function animationDialog(layers, defaultDelay) {
    const dlg = new Dialog(tr("Animación"), { iconName: "media-playback-start" });
    const frames = [];
    const list = el("div", { className: "anim-list" }, [el("div", { className: "anim-head" }, [
        el("span", { textContent: tr("Fotograma") }), el("span", { textContent: tr("Capa") }), el("span", { textContent: tr("Duración (ms)") }),
    ])]);
    const preview = el("canvas", { className: "anim-preview", width: 216, height: 161 });
    let current = 0, timer = 0;
    const showFrame = (i) => {
        if (i < 0 || i >= frames.length)
            return;
        current = i;
        frames.forEach((f, k) => f.row.classList.toggle("current", k === i));
        const layer = frames[i].layer, p = preview.getContext("2d");
        p.clearRect(0, 0, preview.width, preview.height);
        const s = Math.min(preview.width / layer.canvas.width, preview.height / layer.canvas.height);
        const w = layer.canvas.width * s, h = layer.canvas.height * s, x = (preview.width - w) / 2, y = (preview.height - h) / 2;
        p.fillStyle = checkerPattern(p);
        p.fillRect(x, y, w, h);
        p.imageSmoothingQuality = "high";
        p.drawImage(layer.canvas, x, y, w, h);
    };
    layers.forEach((layer, index) => {
        if (!layer.visible)
            return;
        const delay = numberInput(delayFromName(layer.name, defaultDelay), MIN_DELAY, 60000, 10);
        const thumb = thumbnail(layer.canvas, 48, 36);
        const row = el("div", { className: "anim-row" }, [
            el("span", { textContent: String(frames.length + 1) }),
            el("span", { className: "anim-layer" }, [thumb, el("span", { textContent: nameWithDelay(layer.name, 0).replace(/ \(0ms\)$/, "") })]),
            delay,
        ]);
        const frame = frames.length;
        row.addEventListener("pointerdown", () => !timer && showFrame(frame));
        frames.push({ index, layer, delay, row });
        list.appendChild(row);
    });
    const play = el("button", { className: "pushbutton anim-play", type: "button" });
    const setPlay = (on) => {
        clearTimeout(timer);
        timer = 0;
        play.replaceChildren(icon(on ? "media-playback-pause" : "media-playback-start", 16), on ? tr("Pausa") : tr("Reproducir"));
        if (on)
            step();
    };
    const step = () => {
        if (!frames.length)
            return;
        showFrame(current);
        const delay = frames[current].delay.read();
        current = (current + 1) % frames.length;
        timer = setTimeout(step, delay);
    };
    play.addEventListener("click", () => setPlay(!timer));
    // Misma duración para todos.
    const all = numberInput(defaultDelay, MIN_DELAY, 60000, 10);
    const apply = el("button", { className: "pushbutton", type: "button", textContent: tr("Aplicar a todos") });
    apply.addEventListener("click", () => frames.forEach((f) => (f.delay.value = all.read())));
    dlg.body.appendChild(el("div", { className: "anim-dialog" }, [
        el("div", { className: "note", textContent: tr("Al guardar como GIF, cada capa visible es un fotograma (la de abajo es el primero). La duración se guarda en el nombre de la capa.") }),
        el("div", { className: "anim-top" }, [list, el("div", { className: "anim-side" }, [preview, play])]),
        el("div", { className: "row" }, [el("span", { textContent: tr("Duración de todos los fotogramas:") }), all, el("span", { textContent: tr("ms") }), apply]),
    ]));
    dlg.addButton(tr("Aceptar"), "ok", { isDefault: true });
    dlg.addButton(tr("Cancelar"), null);
    setPlay(false);
    showFrame(0);
    const r = await dlg.exec();
    clearTimeout(timer);
    if (!r)
        return null;
    const renamed = new Map();
    for (const f of frames) {
        const name = f.layer.name, updated = nameWithDelay(name, f.delay.read());
        if (updated !== name && delayFromName(name, -1) !== f.delay.read())
            renamed.set(f.index, updated);
    }
    return renamed;
}

// "Guardar como" sin el diálogo de archivos del navegador: el nombre y el tipo (el archivo se
// descarga). Devuelve el nombre con su extensión o null.
export async function saveAsDialog(formats, suggested) {
    const dlg = new Dialog(tr("Guardar como"), { iconName: "document-save-as" });
    const ext = (n) => (n.split(".").pop() || "").toLowerCase();
    const base = (n) => n.replace(/\.[^.]+$/, "");
    const find = (n) => formats.find((f) => f.ext === ext(n) || f.aliases?.includes(ext(n))) || formats.find((f) => f.ext === "png");
    const name = el("input", { type: "text", value: suggested, style: { width: "260px" } });
    const type = select(formats.map((f) => [f.ext, `${tr(f.name)} (*.${f.ext})`]), find(suggested).ext);
    // Al cambiar el tipo cambia la extensión, como en el diálogo de Kaint.
    type.addEventListener("change", () => (name.value = `${base(name.value)}.${type.value}`));
    name.addEventListener("input", () => {
        const f = formats.find((x) => x.ext === ext(name.value) || x.aliases?.includes(ext(name.value)));
        if (f)
            type.value = f.ext;
    });
    dlg.body.appendChild(el("div", { className: "form", style: { minWidth: "360px" } }, [
        el("label", { textContent: tr("Nombre:") }), name, el("label", { textContent: tr("Tipo:") }), type,
    ]));
    dlg.addButton(tr("Guardar"), "ok", { isDefault: true });
    dlg.addButton(tr("Cancelar"), null);
    setTimeout(() => name.setSelectionRange(0, base(name.value).length), 0);
    if ((await dlg.exec()) !== "ok")
        return null;
    const chosen = formats.find((f) => f.ext === type.value);
    const n = name.value.trim() || tr("Sin título");
    return chosen.ext === ext(n) || chosen.aliases?.includes(ext(n)) ? n : `${base(n)}.${chosen.ext}`;
}

// Pide un número entero (QInputDialog::getInt): devuelve el número o null si se cancela.
export async function promptNumber(title, label, value, min, max) {
    const dlg = new Dialog(title);
    const input = numberInput(value, min, max);
    dlg.body.appendChild(el("label", { style: { display: "flex", gap: "8px", alignItems: "center" } }, [plain(label), input]));
    dlg.addButton(tr("Aceptar"), "ok", { isDefault: true });
    dlg.addButton(tr("Cancelar"), null);
    setTimeout(() => input.select(), 0);
    return (await dlg.exec()) === "ok" ? input.read() : null;
}

// Pide un texto (nombre de una paleta...): devuelve el texto o null si se cancela.
export async function promptText(title, label, value = "") {
    const dlg = new Dialog(title, { iconName: "palette" });
    const input = el("input", { type: "text", value, style: { width: "260px" } });
    dlg.body.appendChild(el("label", { style: { display: "flex", gap: "8px", alignItems: "center" } }, [plain(label), input]));
    dlg.addButton(tr("Aceptar"), "ok", { isDefault: true });
    dlg.addButton(tr("Cancelar"), null);
    setTimeout(() => input.select(), 0);
    return (await dlg.exec()) === "ok" ? input.value : null;
}

// --- Configuración -----------------------------------------------------------------------

export async function settingsDialog(app = null, startPage = "interface") {
    const dlg = new Dialog(tr("Configuración"), { iconName: "configure" });
    dlg.fillScreenOnPhone();
    const sections = el("div", { className: "sections" });
    const page = el("div", { className: "page" });
    const check = (text, key, tip = "") => {
        const c = checkbox(text, Settings.get(key) !== false && Settings.get(key) !== undefined ? !!Settings.get(key) : false);
        c.title = tip;
        c.input.addEventListener("change", () => Settings.set(key, c.input.checked));
        return c;
    };
    const heading = (text) => el("h4", { className: "section", textContent: text });
    const note = (text) => el("small", { textContent: text, style: { opacity: 0.75 } });
    const button = (text, tip, run) => {
        const b = el("button", { className: "pushbutton", textContent: plain(text), title: tip || "" });
        b.addEventListener("click", run);
        return b;
    };
    let show = null;
    const pages = [
        ["interface", "settings-interface", tr("Interfaz de usuario"), async () => {
            // Los temas de Kaint y, debajo del personalizado, los propios (Mis temas), como en Kaint.
            const schemeOptions = () => [...themeChoices(tr), ...loadOwnThemes().map((t) => [`own:${t.id}`, t.name])];
            const currentSchemeValue = () => {
                const own = activeOwnTheme();
                return own ? `own:${own.id}` : String(listedScheme(Number(Settings.get("colorScheme")) || 0));
            };
            const scheme = select(schemeOptions(), currentSchemeValue());
            const refillSchemes = () => {
                scheme.replaceChildren(...schemeOptions().map(([v, t]) => el("option", { value: v, textContent: plain(t) })));
                scheme.value = currentSchemeValue();
            };
            scheme.addEventListener("change", async () => {
                if (scheme.value.startsWith("own:")) {
                    const t = loadOwnThemes().find((x) => `own:${x.id}` === scheme.value);
                    if (t) {
                        await applyOwnTheme(t);
                        Settings.set("colorScheme", 5);
                    }
                    refillSchemes();
                    return;
                }
                // Los temas de Windows 7 traen los bordes redondeados (se pueden volver a poner rectos).
                const win7 = (s) => s === 7 || s === 10 || s === 13 || s === 14 || s === 29 || s === 30;
                const before = Number(Settings.get("colorScheme")) || 0;
                let chosen = Number(scheme.value);
                // Con Windows 7 Basic marcado, pasar entre Windows 7 y su oscuro sigue siendo Basic.
                if (before === 13 || before === 14)
                    chosen = chosen === 7 ? 13 : chosen === 10 ? 14 : chosen;
                if (win7(chosen) && !win7(before))
                    Settings.set("windowCorners", 1);
                Settings.set("colorScheme", chosen);
            });
            // Windows 7 Basic: el de Windows 7 (claro u oscuro) con el marco opaco, sin cristal.
            const win7Basic = checkbox(tr("Windows 7 Basic (sin cristal)"), [13, 14].includes(Number(Settings.get("colorScheme"))));
            win7Basic.title = tr("El tema básico de Windows 7: los mismos controles con el marco opaco, sin cristal.");
            win7Basic.style.marginLeft = "20px";
            win7Basic.input.addEventListener("change", () => {
                const now = Number(Settings.get("colorScheme")) || 0;
                const dark = now === 10 || now === 14;
                Settings.set("colorScheme", win7Basic.input.checked ? (dark ? 14 : 13) : (dark ? 10 : 7));
            });
            const cursors = select([[0, "Kaint"], [1, "Paint.NET"]], Settings.get("cursorStyle"));
            cursors.title = tr("Los de Paint.NET, en pixel art: la cruz con el dibujo de la herramienta.");
            cursors.addEventListener("change", () => Settings.set("cursorStyle", Number(cursors.value)));
            const look = select([[0, "Kaint"], [1, "Paint.NET"]], Settings.get("uiStyle"));
            look.title = tr("Como Paint.NET 5: más compacto, con las ventanas sin borde y los botones y menús más juntos.");
            look.addEventListener("change", () => {
                Settings.set("uiStyle", Number(look.value));
                paintNetCompat();
            });
            const customize = button(tr("Personalizar…"), tr("Editar el tema personalizado."), async () => {
                Settings.set("colorScheme", 5);
                refillSchemes();
                const before = JSON.stringify(Settings.get("customTheme") || null);
                await customThemeDialog();
                // Con colores propios, el personalizado deja de ser el tema guardado que se eligió.
                if (JSON.stringify(Settings.get("customTheme") || null) !== before)
                    Settings.set("activeOwnTheme", null);
                refillSchemes();
            });
            const allThemes = button(tr("Todos los temas…"), tr("Los temas de Kaint con una vista previa de cada uno, y tus temas guardados (usar, duplicar, cambiar el nombre, borrar, importar y exportar)."), async () => {
                const chosen = await themeGalleryDialog(Number(Settings.get("colorScheme")) || 0);
                // (Se pudieron guardar, borrar o importar temas propios.)
                refillSchemes();
                if (chosen === null || chosen === undefined)
                    return;
                scheme.value = String(listedScheme(chosen));
                scheme.dispatchEvent(new Event("change"));
                if (chosen === 5)
                    Settings.set("colorScheme", 5);
                refillSchemes();
            });
            const languageOptions = () => [["en", "English"], ["es", "Español"], ["it", "Italiano"], ["pt-BR", "Português (Brasil)"], ["ru", "Русский"],
                                           ...CustomLanguages.list().map((l) => [`custom:${l.id}`, l.name])];
            const language = select(languageOptions(), Settings.get("language"));
            const reload = el("button", { className: "pushbutton", textContent: tr("Recargar"), style: { visibility: "hidden" } });
            reload.addEventListener("click", () => location.reload());
            // «Recargar» solo si el idioma elegido no es el que se cargó (al volver al de antes, se va).
            const loadedLanguage = currentCustomLanguage() ? `custom:${currentCustomLanguage().id}` : currentLanguage();
            const syncReload = () => (reload.style.visibility = language.value !== loadedLanguage ? "visible" : "hidden");
            // Idiomas personalizados: importar, crear, editar, exportar y quitar.
            const chosenCustom = () => (language.value.startsWith("custom:") ? CustomLanguages.find(language.value.slice(7)) : null);
            let syncLanguageButtons = () => {};
            language.addEventListener("change", () => {
                Settings.set("language", language.value);
                syncReload();
                syncLanguageButtons();
            });
            // (También al cambiar con el teclado o la rueda, por si el navegador no avisa con «change».)
            language.addEventListener("input", () => syncLanguageButtons());
            const refreshLanguages = (chosen) => {
                language.replaceChildren(...languageOptions().map(([v, t]) => el("option", { value: v, textContent: t })));
                language.value = chosen ?? Settings.get("language");
                if (language.value !== Settings.get("language"))
                    Settings.set("language", language.value);
                syncReload();
                syncLanguageButtons();
            };
            const languageFile = el("input", { type: "file", accept: ".kaintlang,.json,application/json", hidden: true });
            languageFile.addEventListener("change", async () => {
                const f = languageFile.files?.[0];
                languageFile.value = "";
                if (!f)
                    return;
                try {
                    const lang = CustomLanguages.parse(await f.text());
                    CustomLanguages.save(lang);
                    refreshLanguages(`custom:${lang.id}`);
                } catch (e) {
                    alert(tr("No se pudo importar el idioma: %1", e.message));
                }
            });
            const importLanguage = button(tr("Importar…"), tr("Importar un idioma personalizado (.kaintlang)"), () => languageFile.click());
            const newLanguage = button(tr("Nuevo…"), tr("Crear un idioma personalizado"), async () => {
                const lang = await languageEditorDialog({ id: `lang-${Date.now().toString(36)}`, name: "", code: "", author: "", authorUrl: "", strings: {} });
                if (lang)
                    refreshLanguages(`custom:${lang.id}`);
            });
            const editLanguage = button(tr("Editar…"), tr("Editar el idioma personalizado elegido"), async () => {
                const lang = chosenCustom();
                if (lang && await languageEditorDialog(lang))
                    refreshLanguages(`custom:${lang.id}`);
            });
            const exportLanguage = button(tr("Exportar…"), tr("Guardar el idioma personalizado elegido en un archivo"), () => {
                const lang = chosenCustom();
                if (lang)
                    download(new Blob([CustomLanguages.serialize(lang)], { type: "application/json" }), `${lang.name || lang.id}.kaintlang`);
            });
            const removeLanguage = button(tr("Quitar"), tr("Quitar el idioma personalizado elegido"), () => {
                const lang = chosenCustom();
                if (lang && confirm(tr("¿Quieres quitar el idioma «%1»?", lang.name))) {
                    CustomLanguages.remove(lang.id);
                    refreshLanguages(language.value === `custom:${lang.id}` ? "en" : undefined);
                }
            });
            syncLanguageButtons = () => {
                // Solo con un idioma personalizado elegido (y que exista): con los incluidos, bloqueados.
                const own = language.value.startsWith("custom:") && !!chosenCustom();
                editLanguage.disabled = exportLanguage.disabled = removeLanguage.disabled = !own;
            };
            syncLanguageButtons();
            syncReload();
            const packs = await IconPacks.list();
            const pack = select(packs.map((p) => [p.id, p.name]), IconPacks.activeId());
            pack.addEventListener("change", () => IconPacks.activate(pack.value));
            // Bordes de las ventanas y los diálogos, como en Kaint: rectos o redondeados (solo las
            // esquinas; los botones son los elegidos).
            const panelStyle = select([[0, tr("Rectos")], [1, tr("Redondeados")]], Number(Settings.get("windowCorners")) === 1 ? 1 : 0);
            panelStyle.title = tr("Ventanas con las esquinas algo redondeadas (los temas de Windows 7 las traen por defecto).");
            // Con el estilo de Paint.NET las ventanas no tienen borde: su grosor se ve desactivado.
            // Con el estilo de Paint.NET las ventanas no llevan borde, salvo con los bordes redondeados.
            const paintNetCompat = () => {
                const off = Settings.get("uiStyle") === 1 && Number(Settings.get("windowCorners")) !== 1;
                for (const field of [border]) {
                    field.disabled = off;
                    field.title = off ? tr("Con el estilo de interfaz Paint.NET, las ventanas solo llevan borde con «Bordes: Redondeados».") : "";
                    field.closest("label")?.classList.toggle("disabled", off);
                }
            };
            panelStyle.addEventListener("change", () => Settings.set("windowCorners", Number(panelStyle.value)));
            window.addEventListener("kaint-settings", (e) => {
                if (e.detail?.key !== "windowCorners")
                    return;
                panelStyle.value = String(Settings.get("windowCorners") || 0);
                paintNetCompat();
            });
            // Botones de cerrar de las ventanas y los diálogos (la web no tiene barra de título), como
            // los de la barra de título de Kaint. Con los temas Windows 7, XP y 98, «Windows 10» son los suyos.
            const buttonsStyle = select([[0, tr("Windows 10")], [1, tr("Windows 11")], [2, "macOS"], [3, tr("Windows 7")], [7, tr("Windows 8")], [4, tr("Windows XP")],
                                         [5, tr("Windows 98")], [8, "GNOME"], [9, "CachyOS"]],
                                        Settings.get("titleButtons") || 0);
            buttonsStyle.title = tr("El botón de cerrar de las ventanas y los diálogos. Con los temas Windows 7, 8, XP, 98 y los de Linux, «Windows 10» usa el del tema.");
            buttonsStyle.addEventListener("change", () => Settings.set("titleButtons", Number(buttonsStyle.value)));
            // Con los de Windows 7 (elegidos o, con el tema Windows 7, los predeterminados), la forma de
            // la X de las ventanas.
            const win7Shape = select([[0, tr("Unido al borde de arriba")], [1, tr("Rectángulo")], [2, tr("Cuadrado")]],
                                     Number(Settings.get("win7PanelClose") ?? 1));
            win7Shape.title = tr("La X de las ventanas Herramientas, Historial, Capas y Colores con los temas Windows 7.");
            const syncWin7Shape = () => {
                const style = Number(buttonsStyle.value);
                // (Los temas Windows 7 y Windows 7 oscuro, y el personalizado con su estilo.)
                win7Shape.style.display = style === 3 || (style === 0 && resolveScheme(Number(Settings.get("colorScheme")) || 0).win7) ? "" : "none";
            };
            syncWin7Shape();
            buttonsStyle.addEventListener("change", syncWin7Shape);
            window.addEventListener("kaint-settings", (e) => (e.detail?.key === "colorScheme" || e.detail?.key === "customTheme") && syncWin7Shape());
            win7Shape.addEventListener("change", () => {
                Settings.set("win7PanelClose", Number(win7Shape.value));
                themeWin7Shape.value = win7Shape.value;
            });
            // Como en Kaint: con un tema Windows 7, la forma de la X de las ventanas también junto al
            // tema (sea cual sea el estilo de los botones elegido).
            const themeWin7Shape = select([[0, tr("Unido al borde de arriba")], [1, tr("Rectángulo")], [2, tr("Cuadrado")]],
                                          Number(Settings.get("win7PanelClose") ?? 1));
            themeWin7Shape.title = win7Shape.title;
            themeWin7Shape.addEventListener("change", () => {
                Settings.set("win7PanelClose", Number(themeWin7Shape.value));
                win7Shape.value = themeWin7Shape.value;
                // Con otro estilo de botones elegido, la forma solo se ve con los de Windows 7.
                if (Number(buttonsStyle.value) !== 0 && Number(buttonsStyle.value) !== 3) {
                    buttonsStyle.value = "3";
                    Settings.set("titleButtons", 3);
                    syncWin7Shape();
                }
            });
            const themeWin7Row = el("label", { style: { marginLeft: "20px" } }, [tr("Botón de cerrar de las ventanas:"), themeWin7Shape]);
            // Windows 7: el color de las ventanas, como «Color de ventana» de Windows 7 (sus colores o
            // uno propio). El personalizado lo tiene en Personalizar….
            const glassValue = String(Settings.get("win7Glass") || "").toLowerCase();
            const glassPreset = Win7WindowColors.find(([, hex]) => hex === glassValue);
            const glassChoice = select([["", tr("Predeterminado")], ...Win7WindowColors.map(([name, hex]) => [hex, tr(name)]),
                                        ["custom", tr("Personalizado")]],
                                       !glassValue ? "" : glassPreset ? glassPreset[1] : "custom");
            const glassInput = el("input", { type: "color", value: glassValue || "#7ea7d6" });
            glassInput.hidden = glassChoice.value !== "custom";
            // Cada opción con su color al lado (donde el navegador lo muestra).
            for (const option of glassChoice.options) {
                if (!/^#/.test(option.value))
                    continue;
                option.style.boxShadow = `inset 14px 0 0 ${option.value}`;
                option.style.paddingLeft = "18px";
            }
            glassChoice.addEventListener("change", () => {
                glassInput.hidden = glassChoice.value !== "custom";
                Settings.set("win7Glass", glassChoice.value === "custom" ? glassInput.value : glassChoice.value);
            });
            glassInput.addEventListener("input", () => Settings.set("win7Glass", glassInput.value));
            const themeGlassRow = el("label", { style: { marginLeft: "20px" } }, [tr("Color de las ventanas:"), glassChoice, glassInput]);
            themeGlassRow.title = tr("Como «Color de ventana» de Windows 7: el cristal de los marcos, la franja de los menús y las cabeceras de las ventanas. Solo con los temas Windows 7.");
            // Windows 8: el color de las ventanas (el marco y las cabeceras), como «Color y apariencia»
            // de Windows 8: sus colores, los de la pantalla Inicio o uno propio (el único con negro).
            const win8Value = String(Settings.get("win8Color") || "").toLowerCase();
            const win8Presets = [...Win8WindowColors, ...Win8StartColors];
            const win8Choice = select([["", tr("Predeterminado")], ...win8Presets.map(([name, hex]) => [hex, tr(name)]), ["custom", tr("Personalizado")]],
                                      !win8Value ? "" : win8Presets.some(([, hex]) => hex === win8Value) ? win8Value : "custom");
            const win8Input = el("input", { type: "color", value: win8Value || Win8DefaultColor });
            win8Input.hidden = win8Choice.value !== "custom";
            for (const option of win8Choice.options)
                if (/^#/.test(option.value)) {
                    option.style.boxShadow = `inset 14px 0 0 ${option.value}`;
                    option.style.paddingLeft = "18px";
                }
            win8Choice.addEventListener("change", () => {
                win8Input.hidden = win8Choice.value !== "custom";
                Settings.set("win8Color", win8Choice.value === "custom" ? win8Input.value : win8Choice.value || null);
            });
            win8Input.addEventListener("input", () => Settings.set("win8Color", win8Input.value));
            const themeWin8Row = el("label", { style: { marginLeft: "20px" } }, [tr("Color de las ventanas:"), win8Choice, win8Input]);
            themeWin8Row.title = tr("El marco y la barra de título de las ventanas, como en Windows 8. Solo con los temas Windows 8.");
            // Aero Lite: el tema oculto de Windows 8, como opción de sus temas (como Basic con los de
            // Windows 7). Con un color de las ventanas elegido, lo toma; si no, el celeste de Aero Lite.
            const aeroLite = checkbox(tr("Aero Lite"), !!Settings.get("win8AeroLite"));
            aeroLite.title = tr("El tema Aero Lite de Windows 8: el marco y los botones planos, el título en negro, cerrar en rojo apagado y los menús en gris claro. Solo con los temas Windows 8.");
            aeroLite.style.marginLeft = "20px";
            aeroLite.input.addEventListener("change", () => Settings.set("win8AeroLite", aeroLite.input.checked));
            // macOS «Old» (1.3.2): como Aero Lite con los de Windows 8, una opción de los temas macOS.
            const macOld = checkbox(tr("Old"), !!Settings.get("macOld"));
            macOld.title = tr("El aspecto de OS X Lion a Mavericks: la barra de título y la de herramientas en un degradado gris, los botones de colores con brillo, los botones de Aqua y la barra de estado en degradado. Solo con los temas macOS.");
            macOld.style.marginLeft = "20px";
            macOld.input.addEventListener("change", () => Settings.set("macOld", macOld.input.checked));
            const syncThemeWin7 = () => {
                const id = Number(Settings.get("colorScheme")) || 0;
                win7Basic.style.display = [7, 10, 13, 14].includes(id) ? "" : "none";
                win7Basic.input.checked = id === 13 || id === 14;
                themeWin8Row.style.display = resolveScheme(Number(Settings.get("colorScheme")) || 0).win8 ? "" : "none";
                aeroLite.style.display = id === 11 || id === 12 ? "" : "none";
                macOld.style.display = id === 24 || id === 25 ? "" : "none";
                themeWin7Row.style.display = resolveScheme(Number(Settings.get("colorScheme")) || 0).win7 ? "" : "none";
                // (También el personalizado con base Windows 7 u oscuro; si en Personalizar… tiene un
                // cristal propio, manda ese.) 1.3.1: también con Windows 7 Basic (su marco opaco toma el
                // color, como en Kaint); antes no salía y no se podía cambiar.
                const resolved = resolveScheme(Number(Settings.get("colorScheme")) || 0);
                themeGlassRow.style.display = resolved.win7 ? "" : "none";
            };
            syncThemeWin7();
            window.addEventListener("kaint-settings", (e) => (e.detail?.key === "colorScheme" || e.detail?.key === "customTheme") && syncThemeWin7());
            const buttonsSide = select([[0, tr("A la derecha")], [1, tr("A la izquierda")]], Settings.get("titleButtonsLeft") ? 1 : 0);
            buttonsSide.addEventListener("change", () => Settings.set("titleButtonsLeft", buttonsSide.value === "1"));
            const titleAlign = select([[0, tr("A la izquierda")], [1, tr("En el centro")], [2, tr("A la derecha")]], Number(Settings.get("titleAlignment")) || 0);
            titleAlign.title = tr("Dónde van el icono y el nombre de Kaint en la barra de título.");
            titleAlign.addEventListener("change", () => Settings.set("titleAlignment", Number(titleAlign.value)));
            const border = numberInput(Settings.get("panelBorder"), 1, 12);
            border.style.width = "60px";
            border.title = tr("Grosor del borde de las ventanas Herramientas, Historial, Capas y Colores.");
            border.addEventListener("input", () => Settings.set("panelBorder", border.read()));
            const autosave = numberInput(Settings.get("autosaveMinutes"), 0, 120);
            autosave.style.width = "60px";
            autosave.addEventListener("input", () => Settings.set("autosaveMinutes", autosave.read()));
            // Fuente de la interfaz: la del tema (vacía) o la que se escriba o elija, y su tamaño.
            const fontList = el("datalist", { id: "kaint-ui-fonts" },
                                [...new Set(["Segoe UI", "Noto Sans", "Arial", "Tahoma", "Verdana", "Trebuchet MS", "Georgia", "Times New Roman",
                                             "Courier New", "Comic Sans MS", "DejaVu Sans", "Liberation Sans", "Ubuntu", "Cantarell", "Inter",
                                             ...UserFonts.families()])].map((f) => el("option", { value: f })));
            const uiFont = el("input", { type: "text", value: Settings.get("uiFontFamily") || "", placeholder: tr("La del sistema"),
                                         style: { width: "180px" }, title: tr("Letra de los menús, las ventanas y los diálogos. «La del sistema» usa la del escritorio (o la del tema personalizado).") });
            uiFont.setAttribute("list", "kaint-ui-fonts");
            uiFont.addEventListener("change", () => Settings.set("uiFontFamily", uiFont.value.trim()));
            const uiFontSize = numberInput(Settings.get("uiFontSize") || 0, 0, 24);
            uiFontSize.style.width = "60px";
            uiFontSize.title = tr("Tamaño de la letra en puntos (Automático: el del sistema o del tema).");
            // De 0 (automático) se pasa a 6 y de 6 a 0: menos de 6 puntos no se lee.
            let lastFontSize = Number(Settings.get("uiFontSize")) || 0;
            uiFontSize.addEventListener("input", () => {
                let v = uiFontSize.read();
                if (v > 0 && v < 6) {
                    v = lastFontSize >= 6 ? 0 : 6;
                    uiFontSize.value = v;
                }
                lastFontSize = v;
                Settings.set("uiFontSize", v);
            });
            // Como el color propio de la barra superior de Kaint en Linux (el de énfasis de Windows).
            // El programa: el nombre de la barra de título (y de la pestaña) y su icono (Kaint o los propios).
            const programName = el("input", { type: "text", value: Settings.get("programTitle") || "", placeholder: "Kaint", maxLength: 60,
                                              style: { width: "180px" }, title: tr("El nombre que sale en la barra de título y en la barra de tareas («imagen.png - Kaint»).") });
            programName.addEventListener("input", () => Settings.set("programTitle", programName.value.trim()));
            const programPreview = el("img", { width: 24, height: 24, alt: "", style: { imageRendering: "auto", verticalAlign: "middle" } });
            const programFile = el("input", { type: "file", accept: "image/*,.ico,.svg", hidden: true });
            const syncProgram = () => (programPreview.src = Settings.get("programIcon") || "assets/kaint-32.png");
            syncProgram();
            programFile.addEventListener("change", async () => {
                const f = programFile.files?.[0];
                programFile.value = "";
                if (!f)
                    return;
                try {
                    // Una copia cuadrada de 256 píxeles como mucho, guardada en el navegador.
                    const bitmap = await createImageBitmap(f);
                    const side = Math.min(256, Math.max(bitmap.width, bitmap.height)), scale = side / Math.max(bitmap.width, bitmap.height);
                    const c = el("canvas", { width: side, height: side }), g = c.getContext("2d");
                    g.imageSmoothingQuality = "high";
                    g.drawImage(bitmap, (side - bitmap.width * scale) / 2, (side - bitmap.height * scale) / 2, bitmap.width * scale, bitmap.height * scale);
                    Settings.set("programIcon", c.toDataURL("image/png"));
                    syncProgram();
                } catch {
                    await message(tr("Icono del programa"), tr("No se pudo abrir «%1».", f.name), "dialog-warning");
                }
            });
            const programIconButton = el("button", { className: "pushbutton", type: "button", title: tr("Elegir el icono de las ventanas (una imagen PNG, JPEG, ICO, SVG...)") }, [programPreview]);
            programIconButton.addEventListener("click", () => programFile.click());
            const programReset = button(tr("Restablecer"), tr("El nombre y el icono de Kaint."), () => {
                Settings.set("programIcon", null);
                Settings.set("programTitle", "");
                programName.value = "";
                syncProgram();
            });
            const programRow = el("label", {}, [tr("Programa:"), programIconButton, programName, programReset, programFile]);
            const titleVersion = check(tr("Mostrar la versión junto al nombre en la barra de título"), "titleVersion",
                                       tr("«Kaint v%1». Solo con el nombre de Kaint (no con un nombre propio).", VERSION));
            const fakeTitle = check(tr("Mostrar una barra de título como la de Kaint para el escritorio"), "fakeTitleBar",
                                    tr("Arriba, el icono de Kaint y el título de la imagen, como la barra de título de Kaint, con los botones de la ventana del tema (maximizar pasa a pantalla completa). De fábrica, desactivada en Windows."));
            const stripFull = check(tr("Las miniaturas de las imágenes ocupan toda la altura de la parte de arriba"), "stripFullHeight",
                                    tr("Como en Paint.NET: el recuadro de la imagen actual y el de la que tiene el puntero llegan hasta arriba. Desactivado, solo la altura de la miniatura."));
            // La barra superior: automática (de fábrica), la del tema o un color propio, como en Kaint.
            const titleMode = select([[0, tr("La del tema")], [2, tr("Color propio")]], Number(Settings.get("titleBarMode")) === 2 ? 2 : 0);
            titleMode.title = tr("El color de la fila de los menús y de las cabeceras de las ventanas (los temas Windows 98, XP, 7 y 8 y los de Linux tienen sus propias barras).");
            const titleColor = el("input", { type: "color", value: Settings.get("titleBarColor") || "#000000", disabled: Number(Settings.get("titleBarMode")) !== 2 });
            const applyTitle = () => {
                titleColor.disabled = Number(titleMode.value) !== 2;
                Settings.set("titleBarColor", titleColor.value);
                Settings.set("titleBarMode", Number(titleMode.value));
            };
            titleMode.addEventListener("change", applyTitle);
            titleColor.addEventListener("input", applyTitle);
            const titleOn = el("label", {}, [tr("Barra superior:"), titleMode]);
            // El color de selección de los temas Claro y Oscuro (uno para cada modo, así «Seguir al
            // sistema» usa el que toque), como en Kaint.
            const ownSelection = !!(Settings.get("selectionColorLight") || Settings.get("selectionColorDark"));
            const selectionOn = checkbox(tr("Color de selección propio:"), ownSelection);
            selectionOn.title = tr("El fondo de lo elegido en las ventanas (Herramientas, Colores, Historial, Capas), en la barra superior y en las listas, en lugar del azul. Uno para el tema claro y otro para el oscuro («Seguir al sistema» usa el del modo del escritorio).");
            const lightSelection = el("input", { type: "color", value: Settings.get("selectionColorLight") || "#cce8ff", disabled: !ownSelection,
                                                 title: tr("Con el tema claro") });
            const darkSelection = el("input", { type: "color", value: Settings.get("selectionColorDark") || "#195ba0", disabled: !ownSelection,
                                                title: tr("Con el tema oscuro") });
            const resetSelection = el("button", { className: "pushbutton", textContent: tr("Restablecer"), title: tr("Volver al azul de siempre."),
                                                  disabled: !ownSelection });
            const applySelection = () => {
                const on = selectionOn.input.checked;
                lightSelection.disabled = darkSelection.disabled = resetSelection.disabled = !on;
                Settings.set("selectionColorLight", on ? lightSelection.value : null);
                Settings.set("selectionColorDark", on ? darkSelection.value : null);
            };
            selectionOn.input.addEventListener("change", applySelection);
            lightSelection.addEventListener("input", applySelection);
            darkSelection.addEventListener("input", applySelection);
            resetSelection.addEventListener("click", () => {
                lightSelection.value = "#cce8ff";
                darkSelection.value = "#195ba0";
                selectionOn.input.checked = false;
                applySelection();
            });
            // Solo con los temas Claro, Oscuro y Seguir al sistema.
            const selectionRow = el("div", { className: "row selection-color-row" }, [selectionOn, el("span", { textContent: tr("Claro") }), lightSelection,
                                                                                     el("span", { textContent: tr("Oscuro") }), darkSelection, resetSelection]);
            const syncSelectionRow = () => (selectionRow.hidden = ![0, 1, 2].includes(Number(Settings.get("colorScheme")) || 0));
            syncSelectionRow();
            window.addEventListener("kaint-settings", (e) => e.detail?.key === "colorScheme" && syncSelectionRow());
            queueMicrotask(paintNetCompat);
            // Teléfono (solo se ve en uno): las ventanas escondidas en las esquinas o flotantes, con el
            // tamaño de cada una.
            const phoneSection = () => {
                if (!isPhone())
                    return [];
                const mode = select([["autohide", tr("Ocultarse en las esquinas")], ["windows", tr("Ventanas")]], mobileMode());
                mode.title = tr("Ocultarse en las esquinas: cada ventana se esconde en su esquina con un asa; al tocarla sale y se vuelve a esconder al tocar el lienzo o elegir una herramienta. Ventanas: las flotantes de siempre, con el tamaño que elijas.");
                const sizes = el("div", { className: "phone-sizes" });
                const names = { tools: tr("Herramientas"), history: tr("Historial"), layers: tr("Capas"), colors: tr("Colores") };
                for (const id of ["tools", "history", "layers", "colors"]) {
                    const current = (Settings.get("mobilePanelScale") || {})[id] || 100;
                    const row = slider(current, PanelScaleRange.min, PanelScaleRange.max, 5, (v) => {
                        Settings.set("mobilePanelScale", { ...(Settings.get("mobilePanelScale") || {}), [id]: Math.round(v) });
                    });
                    sizes.appendChild(el("label", { className: "phone-size" }, [el("span", { textContent: names[id] }), row, tr("%")]));
                }
                // Al sacar una ventana de su esquina se esconden las que tape (si no, va delante).
                const hideCovered = check(tr("Al sacar una ventana, esconder las que tape"), "mobileHideCovered",
                                          tr("Con las ventanas en las esquinas: al sacar una, las que estaban abiertas debajo de ella se vuelven a esconder. Sin la casilla, se quedan abiertas y la última que sacaste queda delante, con su asa."));
                const sizeNote = note(tr("Tamaño de cada ventana en el modo Ventanas:"));
                const sync = () => {
                    const windows = mode.value === "windows";
                    sizes.style.display = sizeNote.style.display = windows ? "" : "none";
                    hideCovered.style.display = windows ? "none" : "";
                };
                mode.addEventListener("change", () => {
                    Settings.set("mobilePanels", mode.value);
                    sync();
                });
                sync();
                return [heading(tr("Teléfono")), el("label", {}, [tr("Ventanas en el teléfono:"), mode]), hideCovered, sizeNote, sizes];
            };
            // GIF animados: como capas de una imagen o un fotograma por imagen.
            const gifOpen = select([[0, tr("Preguntar")], [1, tr("Como capas")], [2, tr("Como imágenes")], [3, tr("Como una sola imagen")],
                                    [4, tr("Elegir los fotogramas")]], Settings.get("gifOpenMode") || 0);
            gifOpen.title = tr("Como capas: cada fotograma es una capa de una sola imagen. Como imágenes: cada fotograma se abre como una imagen aparte. Como una sola imagen: solo el primer fotograma. Elegir los fotogramas: cada vez, qué fotogramas abrir y cómo.");
            gifOpen.addEventListener("change", () => Settings.set("gifOpenMode", Number(gifOpen.value)));
            const translucent = check(tr("Ventanas translúcidas"), "translucentPanels",
                                      tr("Las ventanas flotantes se vuelven translúcidas cuando el puntero no está encima."));
            // Debajo, con sangría: solo mientras tapan la imagen (como Paint.NET).
            const overImage = check(tr("Solo mientras tapan la imagen"), "translucentOverImage",
                                    tr("Como en Paint.NET: una ventana se vuelve translúcida mientras el borde de la imagen la cruza o la imagen queda debajo, y vuelve a ser opaca cuando se aparta de la imagen."));
            overImage.style.marginLeft = "20px";
            const syncOverImage = () => {
                overImage.input.disabled = !translucent.input.checked;
                overImage.classList.toggle("disabled", !translucent.input.checked);
            };
            translucent.input.addEventListener("change", syncOverImage);
            syncOverImage();
            return [
                check(tr("Animaciones"), "animations",
                      tr("Menús y ventanas que aparecen con un fundido, capas que se deslizan al reordenarlas y otras transiciones.")),
                translucent,
                overImage,
                check(tr("Desplazamiento más allá del borde de la imagen (overscroll)"), "overscroll",
                      tr("Permite ver un margen alrededor de la imagen; así el zum hacia el cursor funciona también en las esquinas.")),
                check(tr("Desplazamiento automático al dibujar en el borde de la ventana"), "autoScroll"),
                check(tr("Zum y desplazamiento suaves"), "smoothNavigation",
                      tr("Con la rueda del ratón y los botones de zum, el zum y el desplazamiento se animan en lugar de saltar.")),
                check(tr("Arrastre suave"), "smoothDrag",
                      tr("Al soltar la vista tras arrastrarla (con la mano, el botón central, la barra espaciadora o dos dedos), sigue deslizándose y se frena poco a poco.")),
                check(tr("Seleccionar automáticamente la capa visible más cercana tras ocultar una capa"), "autoSelectVisibleLayer"),
                check(tr("Iconos de herramientas con los colores activos"), "coloredToolIcons",
                      tr("El cubo de pintura, el pincel, cambiar color y el degradado muestran el color principal y el secundario.")),
                check(tr("Subrayar las letras de acceso de los menús"), "menuMnemonics",
                      tr("Las letras que abren cada menú y opción con Alt. Desactivado, como en Windows, solo se subrayan al pulsar Alt.")),
                check(tr("Usar el puntero del sistema en los cursores con la herramienta en miniatura"), "systemPointer",
                      tr("La selección, el degradado, la línea, el texto y las formas muestran la flecha (o la I) del tema de cursores del escritorio con su icono al lado. Desactivado, la flecha de Kaint.")),
                check(tr("Al arrastrar una capa, marcar con una línea dónde quedará"), "layerDropLine",
                      tr("Desactivado, la capa se mueve en la lista con el ratón mientras se arrastra.")),
                check(tr("Mostrar el candado (bloquear la transparencia) en los botones de Capas"), "layerLockButton",
                      tr("Desactivado, la opción está en el menú del clic derecho de cada capa y en el menú Capas.")),
                check(tr("Mostrar los botones de ir al principio y al final del historial"), "historyJumpButtons",
                      tr("En la ventana Historial, junto a deshacer y rehacer: vuelven a la imagen original o al último cambio.")),
                check(tr("Mostrar los colores semitransparentes de la paleta en la vista ampliada de Colores"), "paletteTranslucent",
                      tr("Las filas de abajo de la paleta de fábrica, como en Paint.NET. El blanco con que se rellenan las paletas de menos colores no se muestra nunca.")),
                el("label", {}, [tr("Tema:"), scheme, customize, allThemes]),
                win7Basic, themeWin7Row, themeGlassRow, aeroLite, macOld, themeWin8Row,
                el("label", {}, [tr("Estilo de la interfaz:"), look]),
                el("label", {}, [tr("Cursores:"), cursors]),
                el("label", {}, [tr("Idioma:"), language, reload]),
                el("div", { className: "row-buttons" }, [importLanguage, newLanguage, editLanguage, exportLanguage, removeLanguage, languageFile]),
                note(tr("Los cambios de idioma se aplican al recargar la página. En un idioma personalizado, lo que no esté traducido sale en inglés.")),
                el("label", {}, [tr("Fuente de la interfaz:"), uiFont, fontList, uiFontSize, tr("pt")]),
                stripFull,
                el("div", { className: "row" }, [titleOn, titleColor]),
                selectionRow,
                el("label", {}, [tr("Paquete de iconos:"), pack, button(tr("Administrar…"), tr("Añadir o quitar paquetes de iconos."), () => show("iconpacks"))]),
                // Como en Kaint: la barra de título y las ventanas juntas (botones, bordes y su grosor).
                heading(tr("Barra de título y ventanas")),
                programRow,
                titleVersion,
                fakeTitle,
                el("label", {}, [tr("Botones de las ventanas:"), buttonsStyle, win7Shape, buttonsSide]),
                el("label", {}, [tr("Posición del icono y el nombre:"), titleAlign]),
                el("label", {}, [tr("Bordes:"), panelStyle]),
                el("label", {}, [tr("Grosor del borde de las ventanas:"), border, tr("px")]),
                check(tr("Acoplar las ventanas a los bordes y a las demás ventanas al moverlas"), "snapPanels",
                      tr("Al soltar una ventana cerca de un borde del área de trabajo o de otra ventana, se coloca junto a él.")),
                ...phoneSection(),
                check(tr("Usar el selector de archivos nativo del sistema"), "nativeFilePicker",
                      window.showOpenFilePicker ? tr("Abre y guarda con la ventana de archivos del sistema: deja guardar encima del archivo y elegir la carpeta de «Guardar todos». Desactivado, se elige el archivo y lo que se guarda se descarga.")
                          : tr("Este navegador no lo tiene: se elige el archivo y lo que se guarda se descarga.")),
                check(tr("Guardar con el diálogo de Kaint (como el de Windows 10)"), "ownSaveDialog",
                      tr("Al guardar como: los accesos a las carpetas, la barra de dirección con atrás, adelante y subir, «Nueva carpeta», solo los archivos del tipo elegido, el aviso antes de reemplazar y la última carpeta usada. En el teléfono, a pantalla completa.")),
                heading(tr("Al iniciar")),
                check(tr("Volver a abrir las imágenes de la última sesión"), "reopenLast",
                      window.showOpenFilePicker ? "" : tr("Este navegador no deja volver a abrir los archivos: solo funciona en los que tienen acceso a los archivos del sistema.")),
                el("label", {}, [tr("Al abrir un GIF animado:"), gifOpen]),
                heading(tr("Al cerrar")),
                check(tr("Preguntar una sola vez por todas las imágenes sin guardar"), "askOnceOnClose",
                      tr("Como en Paint.NET: «No guardar» descarta todas a la vez. Desactivado, se pregunta imagen por imagen.")),
                // Copias de recuperación por si la página se cierra de golpe.
                heading(tr("Recuperación")),
                el("label", {}, [tr("Guardar una copia de recuperación de las imágenes sin guardar cada:"), autosave, tr("min"), note(tr("(0: nunca)"))]),
            ];
        }],
        ["canvas", "settings-canvas", tr("Lienzo"), () => {
            // Fondo alrededor de la imagen, uno para los temas claros y otro para los oscuros.
            const borderRow = (text, key, fallback) => {
                const c = checkbox(text, !!Settings.get(key));
                const color = el("input", { type: "color", value: Settings.get(key) || fallback });
                color.disabled = !c.input.checked;
                const apply = () => {
                    color.disabled = !c.input.checked;
                    Settings.set(key, c.input.checked ? color.value : null);
                };
                c.input.addEventListener("change", apply);
                color.addEventListener("input", apply);
                return el("div", { className: "row-buttons" }, [c, color]);
            };
            // Brillo del tablero de transparencia de 0,25 a 1, como en Kaint (191 / 255 por defecto).
            const value = Math.max(0.25, Math.min(1, (Settings.get("checkerBrightness") ?? 191) / 255));
            const brightness = slider(Number(value.toFixed(2)), 0.25, 1, 0.01, (v) => Settings.set("checkerBrightness", Math.round(v * 255)));
            const reset = el("button", { className: "tbutton", title: tr("Restablecer") }, [icon("edit-reset", 16)]);
            reset.addEventListener("click", () => {
                brightness.set(0.75);
                Settings.set("checkerBrightness", 191);
            });
            const ruler = select([[0, tr("Según el tema")], [1, tr("Del color de la barra de herramientas")], [2, tr("Oscura")], [3, tr("Como Paint.NET")]],
                                 Settings.get("rulerStyle"));
            ruler.addEventListener("change", () => Settings.set("rulerStyle", Number(ruler.value)));
            return [check(tr("Proyectar una sombra bajo el lienzo"), "dropShadow"),
                    check(tr("Mostrar la barra de desplazamiento horizontal"), "scrollbarH"),
                    check(tr("Mostrar la barra de desplazamiento vertical"), "scrollbarV"),
                    borderRow(tr("Usar un color personalizado para el fondo del lienzo con los temas claros"), "canvasBorderLight", "#cfcfcf"),
                    borderRow(tr("Usar un color personalizado para el fondo del lienzo con los temas oscuros"), "canvasBorderDark", "#303030"),
                    el("label", {}, [tr("Brillo de tablero de ajedrez de transparencia")]),
                    el("div", { className: "row-buttons" }, [brightness, reset]),
                    el("label", {}, [tr("Reglas:"), ruler])];
        }],
        ["tools", "settings-tools", tr("Herramientas"), () => {
            const tools = app ? app.tools.tools : [];
            const start = select([["", tr("La última que se usó")], ...tools.map((t) => [t.id, t.name])], Settings.get("startupTool") ?? "paintbrush");
            start.addEventListener("change", () => Settings.set("startupTool", start.value));
            // Opciones predeterminadas de la barra de herramientas (con ellas empieza cada sesión).
            const defaults = new LocalToolSettings(toolDefaults());
            defaults.addEventListener("tools", () => setToolDefaults(defaults.tools));
            const load = button(tr("Cargar desde barra de htas."), tr("Usa como predeterminadas las opciones que tiene ahora la barra de herramientas."),
                                () => defaults.set(AppState.tools));
            const reset = button(tr("Restablecer"), tr("Vuelve a los valores de fábrica de todas las herramientas."), () => defaults.set(defaultTools()));
            return [
                el("p", { textContent: tr("Puede elegir la herramienta que está activa cuando inicie Kaint, y qué configuración predeterminada se debe aplicar a los elementos de la barra de herramientas.") }),
                el("div", { className: "row-buttons" }, [load, reset]),
                el("label", {}, [tr("Herramienta predeterminada:"), start]),
                heading(tr("Mover y pegar")),
                check(tr("Ocultar el contorno y los tiradores mientras se arrastra"), "hideMoveBox",
                      tr("Con Mover píxeles solo queda el icono de mover; con Mover selección desaparecen los tiradores.")),
                check(tr("Los píxeles pegados o movidos reemplazan a los de debajo, también los transparentes"), "replacePixels",
                      tr("Como en Paint.NET: pegar una imagen con transparencia sobre otra en la misma capa deja ese rectángulo transparente. Desactivado, se mezclan con lo que hay debajo.")),
                (() => {
                    const aa = select([[0, tr("Una ventana que aparece y desaparece con cada clic")], [1, tr("Un menú desplegable")],
                                       [2, tr("Un clic lo activa o desactiva (el menú, en la flecha)")]], Number(Settings.get("antialiasPopup")) || 0);
                    aa.addEventListener("change", () => Settings.set("antialiasPopup", Number(aa.value)));
                    return el("label", { title: tr("También para «Avanzado…» del pincel: con la ventana, sus opciones se quedan abiertas mientras dibujas, hasta que vuelvas a pulsar el botón.") },
                              [tr("Suavizado y «Avanzado…»:"), aa]);
                })(),
                check(tr("Sin selección, Mover píxeles toma solo lo que tiene píxeles"), "moveContentOnly",
                      tr("Desactivado (lo predeterminado), con todo seleccionado o sin selección se mueve la capa entera. Activado, el recuadro se ajusta al dibujo de la capa.")),
                check(tr("Texto editable: volver a editar el texto con la herramienta Texto al terminarlo"), "editableText",
                      tr("Como en GIMP: Kaint recuerda el texto, su fuente, su tamaño, su color y su posición. Si lo cambias como imagen (otra herramienta o un efecto), antes te avisa; al volver a editarlo como texto, se pierde lo hecho como imagen.")),
                heading(tr("Pincel")),
                (() => {
                    // Las opciones avanzadas (AdvancedBrushPanel de Kaint): «Avanzado…» en la barra del
                    // pincel, la goma y el tampón. Para esta sesión y las siguientes.
                    const c = checkbox(tr("Opciones avanzadas del pincel (como Ibis Paint y FireAlpaca)"), !!AppState.tools.advancedBrush);
                    c.title = tr("Punta, flujo, curva de la presión, estabilizador, entrada y salida en punta (líneas de manga), variación al azar y deslizadores de tamaño y opacidad al lado del lienzo.");
                    c.input.addEventListener("change", () => {
                        AppState.updateTools({ advancedBrush: c.input.checked });
                        defaults.updateTools({ advancedBrush: c.input.checked });
                    });
                    return c;
                })(),
                heading(tr("Rueda del ratón")),
                check(tr("Cambiar el valor de los deslizadores con la rueda del ratón"), "wheelChangesValues",
                      tr("Con el puntero encima de un deslizador (Dureza, Espaciado, Tolerancia, los de los efectos...), la rueda sube o baja su valor; con Mayús va de uno en uno y con Ctrl, diez veces más rápido. Desactivado, la rueda desplaza la ventana.")),
                (() => {
                    const step = select([["0", tr("El 1 % del recorrido")], ["1", tr("Una unidad")], ["2", tr("El 5 % del recorrido")],
                                         ["3", tr("El 10 % del recorrido")]], String(Settings.get("wheelStep") ?? 0));
                    step.addEventListener("change", () => Settings.set("wheelStep", Number(step.value)));
                    return el("label", {}, [tr("Cada paso de la rueda:"), step]);
                })(),
                ...(app ? [new ToolOptionsPanel(app, defaults).element] : []),
            ];
        }],
        ["tablet", "settings-tablet", tr("Lápiz y tableta"), () => [
            check(tr("La presión del lápiz de la tableta controla el tamaño del pincel"), "penPressure"),
            check(tr("Usar la Goma con el extremo borrador del lápiz"), "tabletEraser"),
            heading(tr("Pantalla táctil")),
            check(tr("Girar la imagen con dos dedos"), "touchRotate",
                  tr("Con dos dedos se acerca o aleja (pellizcando), se mueve y, al girarlos, la imagen gira (con imán a 0°, 90°, 180° y 270°). Al tocar el ángulo, en la esquina, vuelve derecha.")),
            (() => {
                const current = Settings.get("scrollbars");
                const phone = matchMedia("(pointer: coarse)").matches && Math.min(screen.width, screen.height) <= 600;
                const c = checkbox(tr("Mostrar las barras de desplazamiento"), current === undefined || current === null ? !phone : !!current);
                c.title = tr("En el teléfono están ocultas por defecto: la imagen se mueve con dos dedos.");
                c.input.addEventListener("change", () => Settings.set("scrollbars", c.input.checked));
                return c;
            })(),
            note(tr("Al dar la vuelta al lápiz se activa la herramienta Goma de borrar, y al volver a la punta, la herramienta de antes.")),
            note("PointerEvent" in window ? tr("El navegador admite lápices y tabletas.") : tr("No se detectó ningún lápiz ni tableta de dibujo.")),
        ]],
        ["performance", "settings-performance", tr("Rendimiento"), () => {
            const limit = numberInput(Settings.get("historyLimitMB"), 0, 1024 * 1024, 256);
            limit.style.width = "90px";
            limit.addEventListener("input", () => Settings.set("historyLimitMB", limit.read()));
            return [el("p", { textContent: tr("Kaint dibuja y aplica los efectos con el procesador, repartiendo el trabajo entre %1 hilos.", MAX_WORKERS) }),
                    heading(tr("Historial")),
                    el("label", {}, [tr("Memoria máxima del historial de cada imagen:"), limit, tr("MB"), note(tr("(0: sin límite)"))]),
                    note(tr("Si el historial de una imagen ocupa más, se descartan los pasos más antiguos (y se avisa en la barra de estado)."))];
        }],
        ["plugins", "settings-plugins", tr("Complementos"), () => pluginsPage(() => show("plugins"))],
        ["collab", "collab", tr("Colaboración"), () => collabSettingsPage(app, () => show("collab"))],
        ["updates", "settings-updates", tr("Actualizaciones"), () => {
            // (1.3.2, Updater.js: la versión publicada junto a esta página, la que se cargaría al recargar.)
            const status = el("p", { textContent: "" });
            const now = button(tr("Buscar ahora"), "", async () => {
                status.textContent = tr("Buscando…");
                const { Updater, versionNewer } = await import("../Updater.js");
                const latest = await Updater.check(app, true);
                status.textContent = !latest ? tr("No se pudo comprobar. Inténtalo más tarde.")
                    : versionNewer(latest, VERSION) ? tr("Hay una versión nueva: %1. Recarga la página para usarla.", latest)
                    : tr("Kaint está al día.");
            });
            const auto = checkbox(tr("Buscar actualizaciones automáticamente"), Settings.get("checkUpdates") !== false);
            auto.input.addEventListener("change", () => Settings.set("checkUpdates", auto.input.checked));
            const remind = checkbox(tr("Recordar las versiones nuevas"), Settings.get("updateReminder") !== false);
            remind.input.addEventListener("change", () => Settings.set("updateReminder", remind.input.checked));
            const local = window.KaintAndroid || location.protocol === "file:";
            if (local) {
                auto.input.disabled = true;
                remind.input.disabled = true;
            }
            return [el("p", { textContent: tr("Versión instalada: %1", VERSION) }),
                    el("p", { textContent: local ? tr("Esta copia de Kaint se actualiza con la app o volviendo a descargarla.")
                        : tr("Cuando hay una versión nueva, Kaint la ofrece: al aceptar, guarda las imágenes abiertas en el navegador, carga la versión nueva y las vuelve a abrir.") }),
                    auto, remind,
                    el("div", { className: "row-buttons" }, [now]), status];
        }],
        ["diagnostics", "settings-diagnostics", tr("Diagnósticos"), () => {
            const rows = [
                ["Kaint", `${tr("Versión web de Kaint")} ${VERSION}`], [tr("Navegador"), navigator.userAgent],
                [tr("Plataforma"), navigator.platform || "?"], [tr("Idioma"), navigator.language || "?"],
                [tr("Procesadores lógicos"), String(navigator.hardwareConcurrency || "?")],
                [tr("Memoria"), navigator.deviceMemory ? `${navigator.deviceMemory} GB` : "?"],
                [tr("Pantalla"), `${screen.width} × ${screen.height} · ${window.devicePixelRatio || 1}×`],
                [tr("Lápiz y tableta"), "PointerEvent" in window ? tr("Sí") : tr("No")],
                [tr("Archivos del sistema"), window.showOpenFilePicker ? tr("Sí") : tr("No")],
            ];
            const copy = button(tr("Copiar en el portapapeles"), "", () => navigator.clipboard?.writeText(rows.map((r) => r.join(": ")).join("\n")));
            return [el("div", { className: "diagnostics" }, rows.flatMap(([k, v]) => [el("span", { textContent: k }), el("span", { textContent: v })])),
                    el("div", { className: "row-buttons" }, [copy])];
        }],
        ["iconpacks", "settings-icon-packs", tr("Paquetes de iconos"), () => iconPacksPage(() => show("iconpacks"))],
        ["fonts", "settings-fonts", tr("Fuentes"), () => fontsPage(() => show("fonts"))],
        ["shapes", "shapes", tr("Formas"), () => shapesPage(() => show("shapes"))],
        ["customize", "configure", tr("Personalización"), () => customizePage(app, () => show("customize"))],
        ["keyboard", "settings-keyboard", tr("Atajos de teclado"), () => shortcutsPage(app)],
    ];
    // En el teléfono las secciones van solo con su icono y la elegida se nombra en la cabecera
    // («Configuración - Lienzo»).
    const titleText = dlg.element.querySelector(".title span");
    show = async (id) => {
        const i = Math.max(0, typeof id === "number" ? id : pages.findIndex((p) => p[0] === id));
        [...sections.children].forEach((row, k) => row.classList.toggle("selected", k === i));
        titleText.textContent = isPhone() ? `${plain(tr("Configuración"))} - ${plain(pages[i][2])}` : plain(tr("Configuración"));
        page.replaceChildren(...(await pages[i][3]()));
        page.scrollTop = 0;
    };
    pages.forEach(([id, iconName, name]) => {
        const row = el("div", { className: "row", title: plain(name) }, [icon(iconName, 24), el("span", { className: "name", textContent: name })]);
        row.addEventListener("click", () => show(id));
        sections.appendChild(row);
    });
    // Barras de búsqueda: buscar entre todas las opciones (deja solo las secciones que coinciden).
    let left = sections;
    if ((Settings.get("kaintFeatures") || []).includes("search") && Settings.get("searchSettings") !== false) {
        const find = el("input", { type: "search", className: "settings-search", placeholder: tr("Buscar en la configuración…") });
        const texts = new Map();
        const fold = (t) => t.normalize("NFD").replace(/[\u0300-\u036f]/g, "").toLowerCase();
        const textOf = async (i) => {
            if (!texts.has(i)) {
                let text = plain(pages[i][2]);
                try {
                    const holder = el("div", {}, await pages[i][3]());
                    text += " " + holder.textContent + " " + [...holder.querySelectorAll("[title], [placeholder], option")]
                        .map((n) => `${n.title || ""} ${n.placeholder || ""} ${n.tagName === "OPTION" ? n.textContent : ""}`).join(" ");
                } catch {
                    // (Una página que no se deja leer: solo su nombre.)
                }
                texts.set(i, fold(text));
            }
            return texts.get(i);
        };
        let pass = 0;
        find.addEventListener("input", async () => {
            const words = fold(find.value).split(/\s+/).filter(Boolean), mine = ++pass;
            let first = -1;
            for (let i = 0; i < pages.length; i++) {
                const match = !words.length || words.every((w) => texts.get(i)?.includes(w));
                const text = words.length && !texts.has(i) ? await textOf(i) : null;
                if (mine !== pass)
                    return;
                const ok = text !== null ? words.every((w) => text.includes(w)) : match;
                sections.children[i].style.display = ok ? "" : "none";
                if (ok && first < 0)
                    first = i;
            }
            const current = [...sections.children].findIndex((r) => r.classList.contains("selected"));
            if (first >= 0 && (current < 0 || sections.children[current].style.display === "none"))
                show(first);
        });
        left = el("div", { className: "settings-left" }, [find, sections]);
    }
    dlg.body.appendChild(el("div", { className: "settings" }, [left, page]));
    show(startPage);
    // Reinicio completo (como Kaint): toda la configuración de fábrica; pregunta antes.
    const resetAll = dlg.addButton(tr("Restablecer toda la configuración…"), "reset-all");
    resetAll.title = tr("Borra toda la configuración de Kaint (tema, ventanas, atajos, herramientas...) y lo reinicia como recién instalado.");
    resetAll.classList.add("reset-all");
    dlg.addButton(tr("Cerrar"), "ok", { isDefault: true });
    openSettings = dlg;
    const result = await dlg.exec();
    if (openSettings === dlg)
        openSettings = null;
    if (result === "reset-all") {
        const ok = await confirmDialog(tr("Restablecer toda la configuración"),
                                       tr("Se borrará toda la configuración de Kaint y se reiniciará como recién instalado: el tema, las ventanas, los atajos de teclado, las opciones de las herramientas y todo lo demás.") + "\n\n"
                                       + tr("Las imágenes abiertas se cierran (las copias de recuperación se conservan). Los idiomas personalizados también se conservan."),
                                       tr("Restablecer y reiniciar"), "dialog-warning");
        if (ok) {
            const keep = (key) => key === "kaint.languages" || key.startsWith("kaint.recovery");
            for (const key of Object.keys(localStorage))
                if (key.startsWith("kaint.") && !keep(key))
                    localStorage.removeItem(key);
            location.reload();
        }
    }
    return result;
}

// Personalización (SettingsDialog::createCustomizePage de Kaint): en qué menú sale cada efecto
// (también los de los complementos), qué efectos se ocultan y qué herramientas hay en la ventana
// Herramientas y en qué orden.
function customizePage(app, refresh) {
    const selected = new Set();
    const list = el("div", { className: "list customize-effects" });
    const visibleEffects = Effects.filter((e) => !e.hidden);
    const groups = new Map();
    for (const e of visibleEffects) {
        const loc = Customization.location(e);
        if (!groups.has(loc))
            groups.set(loc, []);
        groups.get(loc).push(e);
    }
    const rank = (l) => (l === "adjustments" ? 0 : l === "effects" ? 1 : 2);
    const order = [...groups.keys()].sort((a, b) => rank(a) - rank(b) || Customization.locationName(a).localeCompare(Customization.locationName(b)));
    const moveButton = el("button", { className: "pushbutton", textContent: `${plain(tr("Mover a"))} ▾`, title: tr("Pasa los efectos elegidos a otro menú o submenú") });
    const resetSelected = el("button", { className: "pushbutton", textContent: tr("Restablecer"), title: tr("Devuelve los efectos elegidos a su sitio de siempre y los muestra") });
    const resetAll = el("button", { className: "pushbutton", textContent: tr("Restablecer todo"), title: tr("Todos los efectos en su sitio de siempre, sin ninguno oculto") });
    const syncButtons = () => {
        moveButton.disabled = !selected.size;
        resetSelected.disabled = ![...selected].some((id) => Customization.isMoved(id) || Customization.isHidden(id));
        resetAll.disabled = !Customization.hasEffectChanges();
    };
    for (const loc of order) {
        list.appendChild(el("div", { className: "group-header", textContent: Customization.locationName(loc) }));
        for (const e of groups.get(loc).sort((a, b) => tr(a.name).localeCompare(tr(b.name)))) {
            const check = el("input", { type: "checkbox", checked: !Customization.isHidden(e.id), title: tr("Quita la casilla para que no salga en los menús") });
            check.addEventListener("change", () => {
                Customization.setHidden([e.id], !check.checked);
                syncButtons();
            });
            const name = tr(e.name) + (Customization.isMoved(e.id) ? tr("  (antes en %1)", Customization.locationName(Customization.defaultLocation(e))) : "");
            const row = el("div", { className: "row", dataset: { id: e.id } },
                           [check, icon(`effect-${e.id}`, 16), el("span", { textContent: name }),
                            el("small", { textContent: e.plugin || "", style: { marginLeft: "auto", opacity: 0.7, paddingRight: "4px" } })]);
            row.addEventListener("click", (ev) => {
                if (ev.target === check)
                    return;
                if (!ev.ctrlKey && !ev.metaKey && !ev.shiftKey)
                    selected.clear();
                selected.has(e.id) ? selected.delete(e.id) : selected.add(e.id);
                for (const r of list.querySelectorAll(".row"))
                    r.classList.toggle("selected", selected.has(r.dataset.id));
                syncButtons();
            });
            list.appendChild(row);
        }
    }
    const chosen = () => visibleEffects.filter((e) => selected.has(e.id));
    moveButton.addEventListener("click", () => {
        const submenus = new Set();
        for (const e of visibleEffects)
            for (const loc of [Customization.defaultLocation(e), Customization.location(e)])
                if (loc.startsWith("effects/"))
                    submenus.add(loc);
        const target = (loc) => ({ text: Customization.locationName(loc), run: () => {
            Customization.setLocation(chosen(), loc);
            refresh();
        } });
        const r = moveButton.getBoundingClientRect();
        popupMenu([target("adjustments"), target("effects"), "-",
                   ...[...submenus].sort((a, b) => Customization.locationName(a).localeCompare(Customization.locationName(b))).map(target), "-",
                   { text: tr("Nuevo submenú de Efectos…"), run: async () => {
                       const name = (await promptText(tr("Nuevo submenú"), tr("Nombre del submenú de Efectos:"), ""))?.trim().replace(/\//g, "");
                       if (!name)
                           return;
                       Customization.setLocation(chosen(), `effects/${Customization.submenuKey(name)}`);
                       refresh();
                   } }], r.left, r.bottom);
    });
    resetSelected.addEventListener("click", () => {
        Customization.resetEffects([...selected]);
        refresh();
    });
    resetAll.addEventListener("click", () => {
        Customization.resetEffects();
        refresh();
    });
    syncButtons();

    // Ventana Herramientas: casilla para mostrarla y su orden.
    const tools = el("div", { className: "list customize-tools" });
    let current = null;
    const toolIds = app.tools.tools.map((t) => t.id);
    const fillTools = () => {
        tools.replaceChildren();
        for (const id of Customization.toolOrder(toolIds)) {
            const tool = app.tools.tools.find((t) => t.id === id);
            const check = el("input", { type: "checkbox", checked: !Customization.isToolHidden(id) });
            check.addEventListener("change", () => Customization.setToolHidden(id, !check.checked));
            const row = el("div", { className: "row" + (id === current ? " selected" : ""), dataset: { id } },
                           [check, icon(tool.icon, 20), el("span", { textContent: tool.name })]);
            row.addEventListener("click", (ev) => {
                if (ev.target === check)
                    return;
                current = id;
                for (const r of tools.children)
                    r.classList.toggle("selected", r.dataset.id === id);
            });
            tools.appendChild(row);
        }
    };
    const moveTool = (delta) => {
        const order = Customization.toolOrder(toolIds), i = order.indexOf(current);
        if (i < 0 || i + delta < 0 || i + delta >= order.length)
            return;
        [order[i], order[i + delta]] = [order[i + delta], order[i]];
        Customization.setToolOrder(order);
        fillTools();
    };
    fillTools();
    const up = el("button", { className: "pushbutton", textContent: tr("Subir") });
    up.addEventListener("click", () => moveTool(-1));
    const down = el("button", { className: "pushbutton", textContent: tr("Bajar") });
    down.addEventListener("click", () => moveTool(+1));
    const resetTools = el("button", { className: "pushbutton", textContent: tr("Restablecer"), title: tr("Todas las herramientas, en el orden de Paint.NET") });
    resetTools.addEventListener("click", () => {
        Customization.resetTools();
        fillTools();
    });
    return [
        el("p", { textContent: tr("Ordena los menús a tu gusto: mueve cualquier efecto (también los de los complementos) a Ajustes, a Efectos o a otro submenú, por ejemplo a Efectos > Desenfoques, u ocúltalo quitando su casilla. Debajo, las herramientas de la ventana Herramientas.") }),
        el("h4", { className: "section", textContent: tr("Menús de efectos") }),
        list, el("div", { className: "row-buttons" }, [moveButton, resetSelected, el("span", { style: { flex: 1 } }), resetAll]),
        el("h4", { className: "section", textContent: tr("Ventana Herramientas") }),
        el("p", { textContent: tr("Quita la casilla de las herramientas que no uses y cambia su orden. Sus atajos de teclado siguen funcionando aunque estén ocultas.") }),
        el("div", { className: "customize-tools-row" }, [tools, el("div", { className: "column-buttons" }, [up, down, el("span", { style: { flex: 1 } }), resetTools])]),
    ];
}

// Formas de Paint.NET (.xaml) para la herramienta Formas (SettingsDialog::createShapesPage).
function shapesPage(refresh) {
    const list = el("div", { className: "list shape-list" });
    const selected = new Set();
    for (const s of CustomShapes.all()) {
        const row = el("div", { className: "row", dataset: { id: s.id } }, [icon(`opt-shape:custom:${s.id}`, 24), el("span", { textContent: s.name }),
                                                                            el("small", { textContent: s.file, style: { opacity: 0.7, marginLeft: "auto" } })]);
        row.addEventListener("click", (e) => {
            if (!e.ctrlKey && !e.shiftKey)
                selected.clear();
            selected.has(s.id) ? selected.delete(s.id) : selected.add(s.id);
            for (const r of list.children)
                r.classList.toggle("selected", selected.has(r.dataset.id));
            remove.disabled = !selected.size;
        });
        list.appendChild(row);
    }
    if (!list.children.length)
        list.appendChild(el("p", { textContent: tr("No hay formas personalizadas."), style: { opacity: 0.7, margin: "6px" } }));
    const status = el("p", { style: { whiteSpace: "pre-line" } });
    const file = el("input", { type: "file", accept: ".xaml", multiple: true, hidden: true });
    file.addEventListener("change", async () => {
        const errors = await CustomShapes.add([...file.files]);
        refresh();
        if (errors.length)
            await message(tr("Añadir formas"), tr("No se pudieron añadir:\n\n%1", errors.join("\n")));
    });
    const add = el("button", { className: "pushbutton", textContent: plain(tr("Añadir formas…")) });
    add.addEventListener("click", () => file.click());
    const remove = el("button", { className: "pushbutton", textContent: tr("Quitar"), disabled: true });
    remove.addEventListener("click", () => {
        CustomShapes.remove([...selected]);
        refresh();
    });
    return [
        el("p", { textContent: tr("Formas de Paint.NET (.xaml) para la herramienta Formas: aparecen en el grupo «Formas personalizadas». Se guardan en este navegador.") }),
        list, el("div", { className: "row-buttons" }, [add, remove, file]), status,
    ];
}

// Tema personalizado: parte de claro, oscuro, Windows 7 (claro u oscuro), XP o Windows 98 (con su
// estilo de botones, menús y ventanas) y cambia los colores que se quiera; además puede llevar una
// imagen, un GIF o un vídeo de fondo detrás de la imagen (como el de Kaint).
// --- Todos los temas (ThemeGalleryDialog de Kaint) ----------------------------------------------
// Los temas de Kaint con una vista previa, y los propios (el personalizado guardado con un nombre),
// que se pueden usar, duplicar, renombrar, borrar, importar y exportar. Se guardan en este navegador.
const OwnThemesKey = "kaint.ownThemes";
function loadOwnThemes() {
    try {
        const list = JSON.parse(localStorage.getItem(OwnThemesKey) || "[]");
        return Array.isArray(list) ? list.filter((t) => t && t.id && t.theme) : [];
    } catch {
        return [];
    }
}
function saveOwnThemes(list) {
    try {
        localStorage.setItem(OwnThemesKey, JSON.stringify(list));
        return true;
    } catch {
        return false;
    }
}

// Miniatura de la ventana de Kaint con los colores 'c' (como ThemeGalleryDialog::preview): una
// ventana de verdad (menús, botones, paneles, listas y controles con su texto) con las variables de
// color del tema, dibujada al doble de tamaño y reducida.
// 1.3.1: con el estilo del tema ('style': win7, basic, xp, win8), como se ve al usarlo (antes la de
// Windows 7 era plana: sin el cristal de los marcos, la X roja ni la franja de arriba de cristal).
function themePreview(c, { radius = 0, mac = false, classic = false, dark = false, style = {} } = {}) {
    const v = (key, fallback) => (c[key] && /^#[0-9a-f]{6}$/i.test(c[key]) ? c[key] : fallback);
    const styles = [style.win7 && "win7", style.win7 && style.basic && "win7basic", style.xp && "xp", style.win8 && "win8"].filter(Boolean);
    const root = el("div", { className: ["theme-sample", classic && "classic", dark && "dark", ...styles].filter(Boolean).join(" ") });
    if (style.glassFrame)
        root.style.setProperty("--glass-frame", style.glassFrame);
    if (style.win8)
        root.style.setProperty("--win8", style.win8);
    const fallback = { window: "#f0f0f0", text: dark ? "#ffffff" : "#000000", border: "#999999", accent: "#0078d7", base: dark ? "#2b2b2b" : "#ffffff",
                       button: dark ? "#3c3c3c" : "#e1e1e1", workspace: "#808080", panelClose: "#c42b1c" };
    for (const [key, cssVar] of ColorRoles) {
        const value = v(key, fallback[key] || null);
        if (value)
            root.style.setProperty(cssVar, value);
    }
    const window = v("window", fallback.window), menu = v("menuBar", window);
    for (const [cssVar, value] of [["--menubar", menu], ["--menubar-text", v("menuBarText", v("text", fallback.text))],
                                   ["--toolbar", v("toolBar", window)], ["--statusbar", v("statusBar", window)], ["--panel", v("panel", window)],
                                   ["--panel-title", v("panelTitle", menu)], ["--panel-title-end", v("panelTitleEnd", v("panelTitle", menu))],
                                   ["--panel-title-text", v("panelTitleText", v("text", fallback.text))],
                                   ["--selection", v("selection", v("accent", fallback.accent))],
                                   ["--selection-border", v("selectionBorder", v("accent", fallback.accent))]])
        root.style.setProperty(cssVar, value);
    root.style.setProperty("--sample-radius", `${Math.min(8, radius) * 2}px`);
    const plain = (text) => text.replace(/&/g, "");
    const caption = mac ? el("span", { className: "ts-dots" }, [el("i"), el("i"), el("i")])
                        : el("span", { className: "ts-caption" }, [el("i", { textContent: "–" }), el("i", { textContent: "□" }), el("i", { className: "close", textContent: "✕" })]);
    const title = el("div", { className: "ts-title" + (mac ? " mac" : "") },
                     mac ? [caption, el("span", { className: "ts-name", textContent: "Kaint" })]
                         : [el("img", { src: "assets/kaint-64.png", alt: "", className: "ts-logo" }), el("span", { className: "ts-name", textContent: "Kaint" }), caption]);
    const menus = el("div", { className: "ts-menus" }, ["&Archivo", "&Edición", "&Ver", "&Imagen", "&Capas"].map((m) => el("span", { textContent: plain(tr(m)) })));
    const tools = el("div", { className: "ts-toolbar" }, ["document-new", "document-open", "document-save", "edit-cut", "edit-copy", "edit-paste", "edit-undo", "edit-redo"]
                     .map((name) => el("span", { className: "ts-tool" }, [icon(name, 16)])));
    const panel = (name, body, cls = "") => {
        body.classList.add("ts-body");
        return el("div", { className: `ts-panel ${cls}` }, [
            el("div", { className: "ts-panel-title" }, [el("span", { textContent: name }), el("i", { textContent: "✕" })]), body]);
    };
    const toolGrid = el("div", { className: "ts-tools" }, ["rectangleselect", "moveselectedpixels", "lassoselect", "zoom", "magicwand", "paintbucket",
                                                         "paintbrush", "eraser", "pencil", "colorpicker"]
                        .map((name, i) => el("span", { className: "ts-tool" + (i === 6 ? " checked" : "") }, [icon(name, 16)])));
    const canvas = el("div", { className: "ts-canvas" });
    canvas.innerHTML = `<svg viewBox="0 0 100 80" preserveAspectRatio="none"><path d="M12 64 C30 6 52 76 88 16" fill="none" stroke="${v("accent", fallback.accent)}" stroke-width="4" stroke-linecap="round"/></svg>`;
    const layers = el("div", { className: "ts-list" }, [tr("Capa %1", 2), tr("Fondo")].map((name, i) =>
        el("div", { className: "ts-row" + (i === 0 ? " selected" : "") }, [el("span", { className: "ts-thumb" }), el("span", { textContent: name })])));
    const controls = el("div", { className: "ts-controls" }, [
        el("label", {}, [el("input", { type: "checkbox", checked: true, tabIndex: -1 }), ` ${tr("Suavizado")}`]),
        el("input", { type: "range", min: 0, max: 100, value: 65, tabIndex: -1 }),
        el("select", { tabIndex: -1 }, [el("option", { textContent: tr("Normal") })]),
        el("div", { className: "ts-buttons" }, [el("button", { type: "button", tabIndex: -1, className: "default", textContent: tr("Aceptar") }),
                                                el("button", { type: "button", tabIndex: -1, textContent: tr("Cancelar") })]),
    ]);
    const work = el("div", { className: "ts-work" }, [panel(tr("Herramientas"), toolGrid, "tools"), canvas,
                                                      el("div", { className: "ts-side" }, [panel(tr("Capas"), layers), panel(tr("Colores"), controls)])]);
    const status = el("div", { className: "ts-status", textContent: "800 × 600" });
    root.append(title, menus, tools, work, status);
    // Solo de muestra: no se puede usar (el clic elige la tarjeta).
    root.inert = true;
    return el("div", { className: "theme-sample-frame" }, [root]);
}

// El estilo del tema resuelto para la miniatura: el de Windows 7 con el cristal de sus marcos del tono
// del color de las ventanas (como applyThemeColors), XP y Windows 8.
function previewStyle(r) {
    const dark = r.base === "dark";
    const glass = r.colors?.glass;
    return { win7: !!r.win7, basic: !!r.basic, xp: !!r.xp, win8: r.win8 ? r.colors?.win8 || Win8DefaultColor : null,
             glassFrame: r.win7 && glass && !r.basic ? glassFrameColor(glass, dark) : null };
}

function schemePreview(id) {
    const r = resolveScheme(id, matchMedia?.("(prefers-color-scheme: dark)")?.matches);
    const base = Presets[r.base] || Presets.dark;
    const design = id === 5 ? readDesign(Settings.get("customTheme")?.design || {}) : null;
    return themePreview({ ...base, ...(r.colors || {}) }, { radius: design ? design.radius : r.win7 ? 6 : r.linux ? 6 : 0, mac: r.linux === "macos",
                                                          classic: r.base === "win98", dark: r.base === "dark", style: previewStyle(r) });
}

function ownThemePreview(theme) {
    const colors = customColors(theme.base, theme.colors || {});
    const b = Presets[(theme.base || "").startsWith("win98") ? "win98" : theme.base?.includes("dark") ? "dark" : "light"];
    const base = CustomBases[theme.base] || {};
    const r = { base: base.base || "dark", colors, win7: !!base.win7, xp: !!base.xp, win8: !!base.win8 };
    if (r.win8)
        r.colors = { ...colors, win8: colors.menuBar || Win8DefaultColor };
    return themePreview({ ...b, ...colors }, { radius: readDesign(theme.design || {}).radius, classic: (theme.base || "").startsWith("win98"),
                                              dark: r.base === "dark", style: previewStyle(r) });
}

// Pasa el tema propio 't' al personalizado (como «Usar»): sus colores, su diseño y su fondo. Lo
// usan Todos los temas y la lista «Tema:» de Configuración (1.3.1: antes los temas propios solo se
// podían elegir desde Todos los temas).
async function applyOwnTheme(t) {
    if (t.media) {
        const blob = await (await fetch(t.media)).blob();
        const image = await storeBackground(new File([blob], t.mediaName || "background.png", { type: blob.type }));
        Settings.set("customTheme", { ...t.theme, image: { ...BackgroundDefaults, ...(t.theme.image || {}), ...image } });
    } else {
        await clearBackground();
        Settings.set("customTheme", { ...t.theme, image: null });
    }
    Settings.set("activeOwnTheme", t.id);
}

// El tema propio que es ahora el personalizado (o null), mientras el personalizado sea el activo.
function activeOwnTheme() {
    const id = Settings.get("activeOwnTheme");
    return Number(Settings.get("colorScheme")) === 5 && id ? loadOwnThemes().find((t) => t.id === id) || null : null;
}

async function themeGalleryDialog(current) {
    const dlg = new Dialog(tr("Todos los temas"), { iconName: "configure" });
    let chosen = null;
    const card = (preview, name, selected) => {
        const b = el("button", { className: "theme-card" + (selected ? " selected" : ""), type: "button" },
                     [preview, el("span", { textContent: name })]);
        return b;
    };
    const grid = (children) => el("div", { className: "theme-gallery" }, children);
    const builtIn = grid(themeChoices(tr).map(([id, name]) => {
        const c = card(schemePreview(id), name, id === listedScheme(current));
        c.addEventListener("click", () => {
            chosen = id;
            dlg.close(id);
        });
        return c;
    }));
    // Los propios.
    let own = loadOwnThemes(), selected = own[0]?.id ?? null;
    const ownGrid = grid([]);
    const empty = el("p", { textContent: tr("Todavía no hay temas propios. Guarda el personalizado con «Guardar el personalizado» o importa uno (.json o .zip de Kaint y Kaint.HTML).") });
    const status = el("small", {});
    const current_ = () => own.find((t) => t.id === selected) || null;
    const persist = () => {
        if (!saveOwnThemes(own))
            status.textContent = tr("No se pudo guardar el tema.");
    };
    const actions = [];
    const action = (text, tip, run, needsSelection = true) => {
        const b = el("button", { className: "pushbutton", textContent: plain(text), title: tip || "" });
        b.addEventListener("click", run);
        if (needsSelection)
            actions.push(b);
        return b;
    };
    const refresh = () => {
        own = loadOwnThemes();
        if (!own.some((t) => t.id === selected))
            selected = own[0]?.id ?? null;
        ownGrid.replaceChildren(...own.map((t) => {
            const c = card(ownThemePreview(t.theme), t.name, t.id === selected);
            c.addEventListener("click", () => {
                selected = t.id;
                refresh();
            });
            c.addEventListener("dblclick", () => useOwn());
            return c;
        }));
        empty.hidden = own.length > 0;
        for (const b of actions)
            b.disabled = !current_();
    };
    const newId = () => `${Date.now().toString(36)}${Math.random().toString(36).slice(2, 8)}`;
    const useOwn = async () => {
        const t = current_();
        if (!t)
            return;
        await applyOwnTheme(t);
        chosen = 5;
        dlg.close(5);
    };
    const asDataUrl = (blob) => new Promise((resolve) => {
        const reader = new FileReader();
        reader.onload = () => resolve(reader.result);
        reader.onerror = () => resolve(null);
        reader.readAsDataURL(blob);
    });
    const use = action(tr("Usar"), tr("Usa el tema como el personalizado."), useOwn);
    const saveCustom = action(tr("Guardar el personalizado…"), tr("Guarda el tema personalizado de ahora con un nombre."), async () => {
        const name = (await promptText(tr("Guardar el personalizado"), tr("Nombre del tema:"), tr("Mi tema")))?.trim();
        if (!name)
            return;
        const theme = Settings.get("customTheme") || { base: "dark", colors: {} };
        const blob = theme.image ? await loadBackgroundFile() : null;
        const entry = { id: newId(), name, theme: { base: theme.base, colors: { ...(theme.colors || {}) }, design: theme.design || null, image: theme.image || null } };
        if (blob) {
            entry.media = await asDataUrl(blob);
            entry.mediaName = theme.image?.name || "background.png";
        }
        own.push(entry);
        selected = entry.id;
        persist();
        refresh();
    }, false);
    const duplicate = action(tr("Duplicar"), "", () => {
        const t = current_();
        if (!t)
            return;
        const copy = { ...structuredClone(t), id: newId(), name: tr("%1 (copia)", t.name) };
        own.push(copy);
        selected = copy.id;
        persist();
        refresh();
    });
    const rename = action(tr("Cambiar el nombre…"), "", async () => {
        const t = current_();
        if (!t)
            return;
        const name = (await promptText(tr("Cambiar el nombre"), tr("Nombre del tema:"), t.name))?.trim();
        if (!name)
            return;
        t.name = name;
        persist();
        refresh();
    });
    const remove = action(tr("Borrar"), "", async () => {
        const t = current_();
        if (!t || !(await confirmDialog(tr("Todos los temas"), tr("¿Borrar el tema «%1»?", t.name), tr("Borrar"))))
            return;
        own = own.filter((x) => x.id !== t.id);
        persist();
        refresh();
    });
    const picker = el("input", { type: "file", accept: ".zip,.json,application/zip,application/json", multiple: true, hidden: true });
    picker.addEventListener("change", async () => {
        const files = [...(picker.files || [])];
        picker.value = "";
        for (const file of files) {
            try {
                const buffer = await file.arrayBuffer();
                const head = new Uint8Array(buffer, 0, Math.min(2, buffer.byteLength));
                let json, media = null, mediaName = "";
                if (head[0] === 0x50 && head[1] === 0x4b) {
                    const entries = await unzip(buffer);
                    const text = entries.get("theme.json");
                    if (!text)
                        throw new Error(tr("No es un tema de Kaint (falta theme.json)."));
                    json = JSON.parse(new TextDecoder().decode(text));
                    mediaName = String(json.workspaceImage || "").split(/[\\/]/).pop();
                    if (mediaName && entries.get(mediaName))
                        media = await asDataUrl(new Blob([entries.get(mediaName)], { type: backgroundType(mediaName) }));
                } else {
                    json = JSON.parse(new TextDecoder().decode(buffer));
                    if (json.workspaceImageData) {
                        mediaName = String(json.workspaceImageName || "fondo.png");
                        media = `data:${backgroundType(mediaName)};base64,${json.workspaceImageData}`;
                    }
                }
                const imported = themeFromJson(json);
                const entry = { id: newId(), name: file.name.replace(/\.[^.]+$/, ""),
                                theme: { base: imported.base, colors: imported.colors, design: imported.design, image: media ? { ...imported.image, name: mediaName } : null } };
                if (media) {
                    entry.media = media;
                    entry.mediaName = mediaName;
                }
                own.push(entry);
                selected = entry.id;
            } catch (e) {
                status.textContent = tr("No se pudo leer el tema de «%1».", file.name) + (e?.message ? ` ${e.message}` : "");
            }
        }
        persist();
        refresh();
    });
    const importButton = action(tr("Importar…"), tr("Agrega un tema de Kaint o de Kaint.HTML (.json, o .zip con su fondo)."), () => picker.click(), false);
    const exportButton = action(tr("Exportar…"), tr("Guarda el tema en un archivo para compartirlo."), async () => {
        const t = current_();
        if (!t)
            return;
        const safe = t.name.replace(/[\\/:*?"<>|]/g, "_") || "kaint-theme";
        if (t.media) {
            const blob = await (await fetch(t.media)).blob();
            const ext = (String(t.mediaName).match(/\.([a-z0-9]+)$/i)?.[1] || "png").toLowerCase();
            const json = themeToJson(t.theme, `background.${ext}`);
            download(zip([{ name: "theme.json", data: new TextEncoder().encode(JSON.stringify(json, null, 2)) },
                          { name: `background.${ext}`, data: new Uint8Array(await blob.arrayBuffer()) }]), `${safe}.zip`);
        } else {
            download(new Blob([JSON.stringify(themeToJson(t.theme), null, 2)], { type: "application/json" }), `${safe}.json`);
        }
    });
    const ownPage = el("div", { className: "theme-own" }, [
        el("div", { className: "theme-own-list" }, [ownGrid, empty]),
        el("div", { className: "theme-own-actions" }, [use, saveCustom, duplicate, rename, remove, importButton, exportButton, picker, status]),
    ]);
    ownPage.hidden = true;
    const tabBuiltIn = el("button", { className: "pushbutton tab selected", textContent: tr("Temas de Kaint") });
    const tabOwn = el("button", { className: "pushbutton tab", textContent: tr("Mis temas") });
    const show = (ownTab) => {
        builtIn.hidden = ownTab;
        ownPage.hidden = !ownTab;
        tabBuiltIn.classList.toggle("selected", !ownTab);
        tabOwn.classList.toggle("selected", ownTab);
    };
    tabBuiltIn.addEventListener("click", () => show(false));
    tabOwn.addEventListener("click", () => show(true));
    refresh();
    dlg.element.classList.add("theme-gallery-dialog");
    dlg.body.append(el("div", { className: "theme-tabs" }, [tabBuiltIn, tabOwn]), builtIn, ownPage);
    dlg.addButton(tr("Cancelar"), null, { isDefault: true });
    const result = await dlg.exec();
    return result ?? chosen;
}

async function customThemeDialog() {
    const dlg = new Dialog(tr("Tema personalizado"), { iconName: "configure" });
    const current = Settings.get("customTheme") || { base: "dark", colors: {} };
    let theme = { base: current.base || "dark", colors: { ...(current.colors || {}) },
                  image: current.image ? { ...BackgroundDefaults, ...current.image } : null, design: readDesign(current.design || {}) };
    const save = () => Settings.set("customTheme", { base: theme.base, colors: { ...theme.colors }, image: theme.image ? { ...theme.image } : null,
                                                     design: { ...theme.design } });
    const base = select([["light", tr("Claro")], ["dark", tr("Oscuro")], ["win7", tr("Windows 7")], ["win7dark", tr("Windows 7 oscuro")],
                         ["win8", tr("Windows 8")], ["win8dark", tr("Windows 8 oscuro")], ["xp", tr("Windows XP")], ["win98", tr("Windows 98")], ["win98alt", tr("Windows 98 ALT")]], theme.base);
    base.title = tr("Los temas de Windows 7 y XP traen su estilo de botones, menús y ventanas: así puedes, por ejemplo, poner una imagen o un vídeo de fondo con el tema de Windows 7.");
    const grid = el("div", { className: "theme-colors" });
    const fill = () => {
        grid.replaceChildren();
        const defaults = baseColors(theme.base), inputs = {};
        // Los que no tienen color propio muestran el que llevan (con Windows 7, algunos siguen al
        // color de las ventanas).
        const showEffective = () => {
            const effective = customColors(theme.base, theme.colors);
            for (const [key, input] of Object.entries(inputs))
                if (!theme.colors[key])
                    input.value = effective[key] || "#000000";
        };
        for (const [key, , label] of ColorRoles) {
            // El cristal, solo con el estilo de Windows 7 (los demás no lo usan).
            if (key === "glass" && !defaults.glass)
                continue;
            const input = el("input", { type: "color", value: theme.colors[key] || defaults[key] });
            inputs[key] = input;
            const name = el("span", { textContent: tr(label), style: { fontWeight: theme.colors[key] ? "600" : "" } });
            input.addEventListener("input", () => {
                theme.colors[key] = input.value;
                name.style.fontWeight = "600";
                save();
                showEffective();
            });
            grid.append(name, input);
        }
        showEffective();
    };
    base.addEventListener("change", () => {
        theme = { base: base.value, colors: {}, image: theme.image, design: theme.design };
        save();
        fill();
    });
    // Diseño (como en Kaint): botones, espaciado, redondeo, opacidad, iconos, fuente y bordes.
    const designSection = () => {
        const d = theme.design;
        const change = (key, value) => {
            theme.design = { ...theme.design, [key]: value };
            save();
        };
        const pick = (key, options) => {
            const s = select(options, d[key]);
            s.addEventListener("change", () => change(key, Number(s.value)));
            return s;
        };
        const number = (key, min, max) => {
            const n = el("input", { type: "number", min, max, value: d[key], style: { width: "64px" } });
            n.addEventListener("change", () => change(key, Math.max(min, Math.min(max, Math.round(Number(n.value) || 0)))));
            return n;
        };
        const font = el("input", { type: "text", value: d.fontFamily, placeholder: tr("La del sistema"), style: { width: "160px" } });
        font.addEventListener("change", () => change("fontFamily", font.value.trim()));
        const flag = (key, text) => {
            const c = checkbox(text, !!d[key]);
            c.input.addEventListener("change", () => change(key, c.input.checked));
            return c;
        };
        return el("div", { className: "theme-design" }, [
            el("h4", { textContent: tr("Diseño") }),
            el("label", {}, [tr("Botones de las barras:"), pick("buttonStyle", [[0, tr("Plano (Paint.NET)")], [1, tr("Con marco")], [2, tr("Redondeados")]])]),
            el("label", {}, [tr("Espaciado:"), pick("density", [[0, tr("Compacto")], [1, tr("Normal")], [2, tr("Amplio")]])]),
            el("label", {}, [tr("Redondeo de las esquinas:"), number("radius", 0, 16), tr("px")]),
            el("label", {}, [tr("Opacidad de las ventanas translúcidas:"), number("panelOpacity", 20, 100), "%"]),
            el("label", {}, [tr("Iconos de las barras:"), number("iconSize", 12, 48), tr("px")]),
            el("label", {}, [tr("Iconos de la ventana Herramientas:"), number("toolIconSize", 12, 48), tr("px")]),
            el("label", {}, [tr("Fuente:"), font, number("fontSize", 0, 32), tr("pt")]),
            flag("classic", tr("Bordes clásicos en relieve (como Windows 98)")),
            flag("pixelFont", tr("Texto sin suavizado (pixelado, como Windows 98)")),
        ]);
    };
    let design = designSection();
    const resetAll = el("button", { className: "pushbutton", textContent: tr("Restablecer todo") });
    resetAll.title = tr("Los colores y el diseño de la base, sin cambios (la imagen de fondo se queda).");
    resetAll.addEventListener("click", () => {
        theme.colors = {};
        theme.design = readDesign({});
        save();
        fill();
        const fresh = designSection();
        design.replaceWith(fresh);
        design = fresh;
    });
    const reset = el("button", { className: "pushbutton", textContent: tr("Restablecer") });
    reset.title = tr("Los colores de la base, sin cambios.");
    reset.addEventListener("click", () => {
        theme.colors = {};
        save();
        fill();
    });
    fill();

    // Fondo del lienzo: imagen, GIF o vídeo, con su colocación y sus retoques.
    const fileName = el("input", { type: "text", readOnly: true, placeholder: tr("Sin imagen"), style: { width: "200px" } });
    const status = el("small", { style: { opacity: 0.75 } });
    const picker = el("input", { type: "file", accept: BackgroundAccept, style: { display: "none" } });
    const choose = el("button", { className: "pushbutton", textContent: tr("Elegir…") });
    const remove = el("button", { className: "pushbutton", textContent: tr("Quitar") });
    const mode = select([[0, tr("Mosaico")], [1, tr("Tamaño original")], [2, tr("Estirada")], [3, tr("Ajustada")], [4, tr("Rellenar")]], 0);
    const anchor = select([[0, tr("Arriba a la izquierda")], [1, tr("Arriba")], [2, tr("Arriba a la derecha")], [3, tr("Izquierda")], [4, tr("Centro")],
                           [5, tr("Derecha")], [6, tr("Abajo a la izquierda")], [7, tr("Abajo")], [8, tr("Abajo a la derecha")],
                           [9, tr("Personalizada")]], 4);
    // La alineación en cada eje, para colocarla en cualquier punto entre esas nueve posiciones.
    const alignX = el("input", { type: "range", min: 0, max: 100, step: 1 });
    alignX.title = tr("0 %: pegada a la izquierda; 50 %: centrada; 100 %: pegada a la derecha.");
    const alignY = el("input", { type: "range", min: 0, max: 100, step: 1 });
    alignY.title = tr("0 %: pegada arriba; 50 %: centrada; 100 %: pegada abajo.");
    const alignXValue = el("span"), alignYValue = el("span");
    const scale = el("input", { type: "number", min: 10, max: 400, step: 10, style: { width: "64px" } });
    scale.title = tr("Tamaño de la imagen en mosaico o a tamaño original.");
    const opacity = el("input", { type: "range", min: 0, max: 100, step: 1 });
    const blur = el("input", { type: "range", min: 0, max: 40, step: 1 });
    blur.title = tr("Desenfoque gaussiano, en píxeles de la pantalla.");
    const grayscale = el("input", { type: "checkbox" });
    const tint = el("input", { type: "color" });
    const tintStrength = el("input", { type: "range", min: 0, max: 100, step: 1 });
    const opacityValue = el("span"), blurValue = el("span"), tintValue = el("span");
    const controls = [mode, anchor, alignX, alignY, scale, opacity, blur, grayscale, tint, tintStrength];
    const syncImage = () => {
        const image = theme.image;
        fileName.value = image?.name || "";
        remove.disabled = !image;
        for (const c of controls)
            c.disabled = !image;
        const v = image || BackgroundDefaults;
        mode.value = String(v.mode);
        const at = backgroundAlignment(v), ownAlignment = Number(v.x) >= 0 || Number(v.y) >= 0;
        anchor.value = String(ownAlignment ? 9 : v.anchor);
        alignX.value = String(at.x);
        alignY.value = String(at.y);
        alignXValue.textContent = `${at.x} %`;
        alignYValue.textContent = `${at.y} %`;
        scale.value = String(v.scale);
        opacity.value = String(v.opacity);
        blur.value = String(v.blur);
        grayscale.checked = !!v.grayscale;
        tint.value = v.tint || "#000000";
        tintStrength.value = String(v.tintStrength);
        opacityValue.textContent = `${v.opacity} %`;
        blurValue.textContent = `${v.blur} px`;
        tintValue.textContent = `${v.tintStrength} %`;
        // Escala: en mosaico y a tamaño original; la posición, salvo estirada.
        scale.disabled = !image || v.mode > 1;
        anchor.disabled = alignX.disabled = alignY.disabled = !image || v.mode === 2;
        status.textContent = image?.video ? tr("Vídeo: se reproduce en bucle y sin sonido.") : "";
    };
    const edit = (key, read) => () => {
        if (!theme.image)
            return;
        theme.image[key] = read();
        save();
        syncImage();
    };
    mode.addEventListener("change", edit("mode", () => Number(mode.value)));
    // En una de las nueve posiciones de siempre es ella (así el tema lo entiende también Kaint de
    // antes); si no, la alineación propia.
    const align = (x, y) => {
        if (x % 50 === 0 && y % 50 === 0)
            Object.assign(theme.image, { anchor: (y / 50) * 3 + x / 50, x: -1, y: -1 });
        else
            Object.assign(theme.image, { x, y });
    };
    const editAlignment = (apply) => () => {
        if (!theme.image)
            return;
        apply(backgroundAlignment(theme.image));
        save();
        syncImage();
    };
    anchor.addEventListener("change", editAlignment((at) => {
        const i = Number(anchor.value);
        // «Personalizada»: donde está, para moverla con los deslizadores.
        Object.assign(theme.image, i < 9 ? { anchor: i, x: -1, y: -1 } : { x: at.x, y: at.y });
    }));
    alignX.addEventListener("input", editAlignment((at) => align(Number(alignX.value), at.y)));
    alignY.addEventListener("input", editAlignment((at) => align(at.x, Number(alignY.value))));
    scale.addEventListener("change", edit("scale", () => Math.max(10, Math.min(400, Number(scale.value) || 100))));
    opacity.addEventListener("input", edit("opacity", () => Number(opacity.value)));
    blur.addEventListener("input", edit("blur", () => Number(blur.value)));
    grayscale.addEventListener("change", edit("grayscale", () => grayscale.checked));
    tint.addEventListener("input", edit("tint", () => {
        if (theme.image && !theme.image.tintStrength)
            theme.image.tintStrength = 30;
        return tint.value;
    }));
    tintStrength.addEventListener("input", edit("tintStrength", () => Number(tintStrength.value)));
    choose.addEventListener("click", () => picker.click());
    picker.addEventListener("change", async () => {
        const file = picker.files?.[0];
        picker.value = "";
        if (!file)
            return;
        try {
            const stored = await storeBackground(file);
            // Los vídeos y las imágenes grandes, rellenando; los mosaicos pequeños, en mosaico.
            const keep = theme.image ? { ...theme.image } : { ...BackgroundDefaults, mode: isVideoFile(file) ? 4 : 0 };
            theme.image = { ...keep, ...stored };
            save();
            syncImage();
        } catch (e) {
            status.textContent = tr("No se pudo guardar el fondo: %1", e?.message || String(e));
        }
    });
    remove.addEventListener("click", async () => {
        theme.image = null;
        save();
        syncImage();
        await clearBackground();
    });
    syncImage();
    const row = (label, ...children) => el("label", { style: { display: "flex", gap: "6px", alignItems: "center" } }, [label, ...children]);
    const background = el("div", { style: { display: "flex", flexDirection: "column", gap: "6px", marginTop: "10px" } }, [
        el("h4", { className: "section", textContent: tr("Fondo del lienzo") }),
        el("div", { style: { display: "flex", gap: "6px", alignItems: "center" } }, [tr("Imagen:"), fileName, choose, remove, picker]),
        status,
        row(tr("Colocación:"), mode),
        row(tr("Posición:"), anchor),
        row(tr("Alineación horizontal (X):"), alignX, alignXValue),
        row(tr("Alineación vertical (Y):"), alignY, alignYValue),
        row(tr("Escala:"), scale, "%"),
        row(tr("Opacidad de la imagen:"), opacity, opacityValue),
        row(tr("Desenfoque:"), blur, blurValue),
        row(grayscale, tr("En escala de grises")),
        row(tr("Tinte:"), tint, tintStrength, tintValue),
    ]);

    // Exportar e importar (el mismo formato que Kaint): con fondo, un .zip con theme.json y el
    // archivo del fondo; sin él, el .json.
    const exportTheme = el("button", { className: "pushbutton", textContent: tr("Exportar…") });
    exportTheme.title = tr("Con fondo propio, un .zip con el tema y el fondo; si no, un .json. Se abre también en Kaint para el escritorio.");
    exportTheme.addEventListener("click", async () => {
        try {
            const blob = theme.image ? await loadBackgroundFile() : null;
            if (blob) {
                const ext = (String(theme.image.name).match(/\.([a-z0-9]+)$/i)?.[1] || "png").toLowerCase();
                const json = themeToJson(theme, `background.${ext}`);
                download(zip([{ name: "theme.json", data: new TextEncoder().encode(JSON.stringify(json, null, 2)) },
                              { name: `background.${ext}`, data: new Uint8Array(await blob.arrayBuffer()) }]), "kaint-theme.zip");
            } else {
                download(new Blob([JSON.stringify(themeToJson(theme), null, 2)], { type: "application/json" }), "kaint-theme.json");
            }
        } catch (e) {
            status.textContent = tr("No se pudo exportar el tema: %1", e?.message || String(e));
        }
    });
    const importPicker = el("input", { type: "file", accept: ".zip,.json,application/zip,application/json", style: { display: "none" } });
    const importTheme = el("button", { className: "pushbutton", textContent: tr("Importar…") });
    importTheme.title = tr("Un tema de Kaint o de Kaint.HTML (.zip con fondo o .json).");
    importTheme.addEventListener("click", () => importPicker.click());
    importPicker.addEventListener("change", async () => {
        const file = importPicker.files?.[0];
        importPicker.value = "";
        if (!file)
            return;
        try {
            const buffer = await file.arrayBuffer();
            const head = new Uint8Array(buffer, 0, Math.min(2, buffer.byteLength));
            let json, media = null;
            if (head[0] === 0x50 && head[1] === 0x4b) {
                const files = await unzip(buffer);
                const text = files.get("theme.json");
                if (!text)
                    throw new Error(tr("No es un tema de Kaint (falta theme.json)."));
                json = JSON.parse(new TextDecoder().decode(text));
                const name = String(json.workspaceImage || "").split(/[\\/]/).pop();
                if (name && files.get(name))
                    media = new File([files.get(name)], name, { type: backgroundType(name) });
            } else {
                json = JSON.parse(new TextDecoder().decode(buffer));
                // Los .json de antes de Kaint llevaban la imagen dentro.
                if (json.workspaceImageData) {
                    const name = String(json.workspaceImageName || "fondo.png");
                    const bytes = Uint8Array.from(atob(json.workspaceImageData), (c) => c.charCodeAt(0));
                    media = new File([bytes], name, { type: backgroundType(name) });
                }
            }
            if (!json || typeof json !== "object")
                throw new Error(tr("No es un tema de Kaint."));
            const imported = themeFromJson(json);
            theme = { base: imported.base, colors: imported.colors, image: null, design: imported.design };
            if (media)
                theme.image = { ...BackgroundDefaults, ...imported.image, ...(await storeBackground(media)) };
            else
                await clearBackground();
            base.value = theme.base;
            save();
            fill();
            const fresh = designSection();
            design.replaceWith(fresh);
            design = fresh;
            syncImage();
        } catch (e) {
            status.textContent = tr("No se pudo leer el tema de «%1».", file.name) + (e?.message ? ` ${e.message}` : "");
        }
    });

    dlg.body.append(el("label", { style: { display: "flex", gap: "6px", alignItems: "center", marginBottom: "8px" } },
                       [tr("Basado en:"), base, reset, resetAll, importTheme, exportTheme, importPicker]),
                    el("small", { style: { display: "block", opacity: 0.75, marginBottom: "6px" },
                                  textContent: tr("Los colores que no cambies siguen al modo elegido (y, con el estilo de Windows 7 o XP, a su tema: Windows 7 claro u oscuro). Los cambiados aparecen en negrita.") }),
                    grid, design, background);
    dlg.addButton(tr("Cerrar"), "ok", { isDefault: true });
    save();
    return dlg.exec();
}

// Lo que pasó al soltar complementos en su página (se rehace al instalarlos y se vuelve a mostrar).
let pluginDropMessage = "";

// Complementos (.paintjs): activar, instalar desde un archivo o desde el catálogo, y quitar.
// Nombre de una función de la sección Kaint.
function featureName(feature) {
    return feature === "search" ? tr("Barras de búsqueda") : feature === "spotify" ? "Spotify Controls" : feature;
}

// Configuración de Barras de búsqueda (la tienen las funciones de Kaint; en la web, solo esta).
export async function featureSettingsDialog(feature) {
    if (feature !== "search")
        return;
    const dlg = new Dialog(tr("Configuración de %1", featureName(feature)), { iconName: "configure" });
    const box = (text, key, on) => {
        const c = checkbox(text, on);
        c.key = key;
        return c;
    };
    const checks = [
        box(tr("En la barra de menús: busca en todos los menús y opciones (también con Ctrl+K)"), "searchMenuBar", Settings.get("searchMenuBar") !== false),
        box(tr("Arriba de los menús Ajustes y Efectos"), "searchEffects", Settings.get("searchEffects") !== false),
        box(tr("Arriba de los demás menús (Archivo, Edición, Ver, Imagen, Capas...)"), "searchMenus", Settings.get("searchMenus") === true),
        box(tr("En Configuración (busca entre todas las opciones)"), "searchSettings", Settings.get("searchSettings") !== false),
    ];
    dlg.body.append(el("p", { textContent: tr("Dónde hay barra de búsqueda:") }), ...checks,
                    el("small", { textContent: tr("Explorar complementos siempre tiene su barra de búsqueda."), style: { opacity: 0.75, display: "block", marginTop: "8px" } }));
    dlg.addButton(tr("Cancelar"), "cancel");
    dlg.addButton(tr("Aceptar"), "ok", { isDefault: true });
    if (await dlg.exec() !== "ok")
        return;
    for (const c of checks)
        Settings.set(c.key, c.input.checked);
}

function pluginsPage(refresh) {
    const list = el("div", { className: "list plugin-list" });
    // Las funciones de Kaint activadas (Barras de búsqueda), con el botoncito de su configuración.
    for (const feature of (Settings.get("kaintFeatures") || []).filter((f) => f === "search")) {
        const configure = el("button", { className: "tbutton feature-configure", title: tr("Configuración de %1", featureName(feature)) }, [icon("configure", 16)]);
        configure.addEventListener("click", () => featureSettingsDialog(feature));
        list.appendChild(el("div", { className: "row feature-row" }, [icon("plugins", 16), el("span", { textContent: featureName(feature) }), configure,
                                                                     el("small", { className: "plugin-state", textContent: tr("Incluido en Kaint") })]));
    }
    let selected = Plugins.records[0]?.id || null;
    const details = el("p", { className: "plugin-details" });
    const sync = () => {
        for (const row of list.querySelectorAll(":scope > .row"))
            row.classList.toggle("selected", row.dataset.id === selected);
        const r = Plugins.records.find((x) => x.id === selected);
        const error = Plugins.errors.find((e) => e.id === selected);
        const off = new Set(r?.disabledEffects || []);
        const effects = r ? pluginEffects(r) : [];
        details.textContent = r ? [r.description, r.craftKind ? `${tr("Tipo")}: ${r.craftKind}` : "", r.version ? `${tr("Versión")}: ${r.version}` : "",
                                   `${tr("Autor")}: ${r.author}`,
                                   tr("%1 efectos · %2 formatos", r.effectCount, r.fileTypeCount),
                                   effects.length ? `${tr("Efectos:")}\n${effects.map((e) => `  ${e.name}${off.has(e.id) ? tr(" (desactivado)") : ""}`).join("\n")}` : "",
                                   error ? `${tr("Problemas:")} ${error.message}` : ""]
            .filter(Boolean).join("\n") : tr("No hay complementos instalados.");
        remove.disabled = !r;
    };
    // Los efectos de un complemento: los del activo o, si está desactivado, los que se guardaron.
    const pluginEffects = (r) => Plugins.active.get(r.id)?.effects.map((e) => ({ id: e.id, name: e.name })) || r.effects || [];
    for (const r of Plugins.records) {
        const enabled = el("input", { type: "checkbox", checked: r.enabled, title: tr("Activado") });
        const effects = pluginEffects(r);
        const off = new Set(r.disabledEffects || []);
        const children = [];
        enabled.addEventListener("change", async () => {
            try {
                await Plugins.setEnabled(r.id, enabled.checked);
                children.forEach((c) => (c.disabled = !enabled.checked));
                sync();
            } catch (e) {
                enabled.checked = !enabled.checked;
                status.textContent = e.message;
            }
        });
        const count = effects.length ? effects.filter((e) => !off.has(e.id)).length : r.effectCount;
        const state = el("small", { className: "plugin-state",
                                    textContent: count === r.effectCount ? tr("%1 efectos", r.effectCount) : tr("%1 de %2 efectos", count, r.effectCount) });
        const toggle = el("button", { className: "tree-toggle", title: tr("Mostrar u ocultar sus efectos"), textContent: "▾",
                                      style: { visibility: effects.length ? "visible" : "hidden" } });
        const row = el("div", { className: "row", dataset: { id: r.id } }, [toggle, enabled, icon("plugins", 16),
                                                                          el("span", { textContent: `${r.name} ${r.version}` }), state]);
        row.addEventListener("click", (e) => {
            if (e.target === enabled || e.target === toggle)
                return;
            selected = r.id;
            sync();
        });
        list.appendChild(row);
        // Cada efecto con su casilla, debajo del complemento (como en Kaint y Paint.NET).
        const group = el("div", { className: "plugin-effects" });
        for (const effect of effects) {
            const check = el("input", { type: "checkbox", checked: !off.has(effect.id), disabled: !r.enabled, title: tr("Activado") });
            children.push(check);
            const label = el("small", { className: "plugin-state", textContent: check.checked ? tr("Activado") : tr("Desactivado") });
            check.addEventListener("change", async () => {
                await Plugins.setEffectEnabled(r.id, effect.id, check.checked);
                label.textContent = check.checked ? tr("Activado") : tr("Desactivado");
                const now = new Set(Plugins.records.find((x) => x.id === r.id)?.disabledEffects || []);
                const on = effects.filter((e) => !now.has(e.id)).length;
                state.textContent = on === effects.length ? tr("%1 efectos", effects.length) : tr("%1 de %2 efectos", on, effects.length);
                sync();
            });
            const effectRow = el("div", { className: "row effect-row", dataset: { id: r.id } },
                                 [check, icon(`effect-${effect.id}`, 16), el("span", { textContent: effect.name }), label]);
            effectRow.addEventListener("click", (e) => {
                if (e.target === check)
                    return;
                selected = r.id;
                sync();
            });
            group.appendChild(effectRow);
        }
        toggle.addEventListener("click", () => {
            const hidden = group.style.display === "none";
            group.style.display = hidden ? "" : "none";
            toggle.textContent = hidden ? "▾" : "▸";
        });
        list.appendChild(group);
    }
    const status = el("p", { className: "plugin-status", style: { minHeight: "1.2em" } });
    const file = el("input", { type: "file", accept: ".paintjs,.wasm,.cube,.3dl,.xmp", hidden: true });
    file.addEventListener("change", async () => {
        const f = file.files?.[0];
        if (!f)
            return;
        try {
            const r = await Plugins.install(f);
            selected = r.id;
            refresh();
        } catch (e) {
            status.textContent = e.message;
        }
    });
    const install = el("button", { className: "pushbutton", textContent: plain(tr("Instalar complemento…")),
                                   title: tr("Instalar un complemento (.paintjs, .wasm, .cube, .3dl o .xmp)") });
    install.addEventListener("click", () => file.click());
    const browse = el("button", { className: "pushbutton", textContent: plain(tr("Explorar complementos…")), title: tr("El catálogo de complementos") });
    browse.addEventListener("click", async () => {
        await pluginCatalogDialog();
        refresh();
    });
    const remove = el("button", { className: "pushbutton", textContent: tr("Quitar"), title: tr("Desinstalar el complemento elegido") });
    remove.addEventListener("click", async () => {
        if (!selected || !confirm(tr("¿Quieres quitar este complemento?")))
            return;
        await Plugins.remove(selected);
        refresh();
    });
    sync();
    const menuIcons = checkbox(tr("Mostrar el icono de complemento junto a sus efectos en los menús"), Settings.get("pluginMenuIcons") !== false);
    menuIcons.title = tr("En Ajustes y Efectos, los efectos que vienen de complementos llevan a la derecha la pieza de puzle de los complementos.");
    menuIcons.input.addEventListener("change", () => Settings.set("pluginMenuIcons", menuIcons.input.checked));
    // Las funciones de PhotoCraft que trae Kaint (desactivadas por defecto).
    const extras = checkbox(tr("Activar las funciones de PhotoCraft"), Settings.get("photocraftExtras") === true);
    extras.title = tr("Más ajustes y efectos (Intensidad, Mapa de degradado, Corrección selectiva, la galería de filtros artísticos, de bosquejo y de textura...) y herramientas, de PhotoCraft. En los menús llevan la pieza de puzle de los complementos.");
    extras.input.addEventListener("change", () => Settings.set("photocraftExtras", extras.input.checked));

    // Arrastrar archivos o carpetas a la página (como en Kaint): se instalan los complementos que se
    // pueden leer; los que no son compatibles o están dañados se dejan (y se dice cuáles).
    status.textContent = pluginDropMessage;
    pluginDropMessage = "";
    const dropHint = el("small", { textContent: tr("También puedes arrastrar aquí archivos o carpetas de complementos para añadirlos."),
                                   style: { opacity: 0.75, display: "block" } });
    const supported = /\.(paintjs|wasm|cube|3dl|xmp)$/i;
    // Los archivos de lo soltado, también dentro de las carpetas (las entradas se piden ya, durante
    // el evento: después el navegador ya no las da).
    const collect = (dt) => {
        const entries = [...(dt?.items || [])].map((i) => i.webkitGetAsEntry?.()).filter(Boolean);
        const loose = [...(dt?.files || [])];
        return (async () => {
            const files = [], skipped = [];
            if (!entries.length) {
                for (const f of loose)
                    supported.test(f.name) ? files.push(f) : skipped.push(f.name);
                return { files, skipped };
            }
            const walk = async (entry, depth) => {
                if (files.length + skipped.length > 2000)
                    return;
                if (entry.isFile) {
                    const f = await new Promise((resolve, reject) => entry.file(resolve, reject)).catch(() => null);
                    if (f && supported.test(f.name))
                        files.push(f);
                    else if (f && depth === 0)
                        skipped.push(f.name);
                } else if (entry.isDirectory && depth < 6) {
                    const reader = entry.createReader();
                    for (;;) {
                        const batch = await new Promise((resolve, reject) => reader.readEntries(resolve, reject)).catch(() => []);
                        if (!batch.length)
                            break;
                        for (const child of batch)
                            await walk(child, depth + 1);
                    }
                }
            };
            for (const entry of entries)
                await walk(entry, 0);
            return { files, skipped };
        })();
    };
    const dropped = async (dt) => {
        const { files, skipped } = await collect(dt);
        status.textContent = tr("Comprobando los complementos…");
        let added = 0, lastId = null;
        const rejected = [...skipped];
        for (const f of files) {
            try {
                const r = await Plugins.install(f);
                added++;
                lastId = r.id;
            } catch {
                rejected.push(f.name);
            }
        }
        const parts = [trn("Añadidos: %n complemento(s).", added)];
        if (rejected.length)
            parts.push(tr("No se leyeron (no son complementos compatibles o están dañados): %1.",
                          rejected.slice(0, 8).join(", ") + (rejected.length > 8 ? trn(" y %n más", rejected.length - 8) : "")));
        if (!files.length && !rejected.length)
            parts.splice(0, 1, tr("No había complementos que añadir."));
        pluginDropMessage = parts.join(" ");
        status.textContent = pluginDropMessage;
        if (added) {
            selected = lastId;
            refresh();
        } else {
            pluginDropMessage = "";
        }
    };
    // (Cuando la página ya está puesta en el diálogo.)
    setTimeout(() => {
        const host = list.closest(".page");
        if (!host)
            return;
        // La página es la misma para todas las secciones: lo soltado solo cuenta con esta a la vista.
        host.kaintPluginDrop = (e) => list.isConnected && dropped(e.dataTransfer);
        if (host.kaintPluginDropBound)
            return;
        host.kaintPluginDropBound = true;
        const wants = (e) => list.isConnected && [...(e.dataTransfer?.types || [])].includes("Files");
        host.addEventListener("dragover", (e) => {
            if (!host.kaintPluginDrop || !wants(e))
                return;
            e.preventDefault();
            e.stopPropagation();
            e.dataTransfer.dropEffect = "copy";
        });
        host.addEventListener("drop", (e) => {
            if (!host.kaintPluginDrop || !wants(e))
                return;
            e.preventDefault();
            e.stopPropagation();
            host.kaintPluginDrop(e);
        });
    }, 0);
    return [
        withFormats(tr("Complementos de efectos y formatos de archivo (%1). Se guardan en este navegador. Los .paintjs tienen el mismo acceso que Kaint: instala solo los que sean de confianza. Aparecen en Efectos > Complementos."), [
            [".paintjs", tr("De paint.js")],
            [".wasm", tr("Filtros de PhotoCraft (sin acceso a nada de fuera)")],
            [".cube", tr("Looks de LightCraft")],
            [".3dl", tr("Looks de LightCraft")],
            [".xmp", tr("Ajustes de LightCraft")],
        ]),
        list, details, el("div", { className: "row-buttons" }, [install, browse, remove, file]), status, dropHint,
        menuIcons, extras,
    ];
}

// Un párrafo con la lista de formatos (%1) resaltada y, al dejar el puntero sobre cada uno, de
// dónde viene (en vez de decirlo en el texto, que ocupaba mucho).
function withFormats(text, formats) {
    const marks = formats.map((_, i) => `\u0001${i}\u0001`);
    const list = tr("%1, %2, %3, %4 y %5", ...marks);
    const p = el("p");
    text.replace("%1", list).split("\u0001").forEach((part, i) => {
        if (i % 2 === 0)
            p.append(part);
        else
            p.append(el("span", { className: "format-tip", textContent: formats[part][0], title: formats[part][1] }));
    });
    return p;
}

// Explorar complementos: una lista limitada de complementos elegidos y probados para Kaint, por
// secciones (como en Kaint): los de paint.js (Kaint.HTML), los filtros de PhotoCraft y los de
// Paint.NET, que solo funcionan en Kaint para el escritorio.
async function pluginCatalogDialog() {
    const dlg = new Dialog(tr("Explorar complementos"), { iconName: "plugins" });
    dlg.body.appendChild(el("p", { textContent: tr("Esta es una lista limitada de complementos elegidos y probados para Kaint. Cada uno es obra de su autor, que sale junto a su nombre. Puedes instalar otros desde Configuración > Complementos > Instalar complemento…"),
                                   style: { maxWidth: "560px" } }));
    // Buscar en todas las secciones a la vez (como en Kaint).
    const search = el("input", { type: "search", className: "catalog-search", placeholder: tr("Buscar complementos (nombre, autor, efecto…)") });
    dlg.body.appendChild(search);
    const bar = el("div", { className: "fx-tabbar", role: "tablist" }), pages = el("div", { className: "fx-pages catalog-pages" });
    const sections = [
        { title: "Kaint", note: tr("Complementos hechos para Kaint: funciones que se activan con un clic y efectos de paint.js que funcionan en Kaint y en Kaint.HTML.") },
        { title: tr("Kaint.HTML"), note: tr("Complementos de paint.js del catálogo de Kaint.HTML. Los .paintjs tienen el mismo acceso que Kaint: instala solo los que sean de confianza.") },
        { title: tr("PhotoCraft"), note: tr("Filtros de PhotoCraft (.wasm) de la tienda ArtCraft. Se ejecutan sin acceso a nada de fuera.") },
        { title: tr("Paint.NET"), note: tr("Complementos de Paint.NET (.dll) que funcionan en Kaint para el escritorio (en Windows; en Linux, macOS y FreeBSD, con OpenD2D o con Wine). En el navegador no se pueden ejecutar: instálalos desde Kaint.") },
    ];
    const lists = sections.map((section, index) => {
        const tab = el("button", { className: "fx-tab", type: "button", role: "tab", textContent: section.title });
        const list = el("div", { className: "list catalog-list" }, [el("p", { textContent: tr("Cargando el catálogo…") })]);
        const page = el("div", { className: "fx-page" }, [el("p", { textContent: section.note, style: { maxWidth: "560px", opacity: 0.85 } }), list]);
        tab.addEventListener("click", () => show(index));
        bar.appendChild(tab);
        pages.appendChild(page);
        return { tab, page, list };
    });
    const show = (index) => lists.forEach((t, i) => {
        t.tab.classList.toggle("current", i === index);
        t.page.style.display = i === index ? "" : "none";
    });
    show(0);
    dlg.body.appendChild(el("div", { className: "fx-tabs" }, [bar, pages]));
    dlg.addButton(tr("Cerrar"), "ok", { isDefault: true });
    const pending = dlg.exec();
    const row = (entry, button) => {
        const credit = el("div", { textContent: [tr("De %1", entry.author), entry.license].filter(Boolean).join(" · ") });
        if (/^https?:\/\//.test(entry.website || "")) {
            credit.append(" · ");
            credit.appendChild(el("a", { href: entry.website, target: "_blank", rel: "noopener noreferrer", textContent: tr("Página web") }));
        }
        const effects = entry.effects?.length > 1 || (entry.effects?.length === 1 && entry.effects[0] !== entry.name)
            ? tr("Efectos: %1", entry.effects.join(", ")) : "";
        const status = el("small");
        const details = [entry.description, effects].filter(Boolean).join(String.fromCharCode(10));
        const info = el("div", {}, [el("b", { textContent: `${entry.name} ${entry.version}` }), credit,
                                    el("div", { textContent: details, style: { opacity: 0.8, whiteSpace: "pre-line" } }),
                                    status]);
        const element = el("div", { className: "catalog-row" }, button ? [info, button] : [info]);
        element.dataset.search = [entry.name, entry.author, entry.description, (entry.effects || []).join(" "), entry.id].join(" ").toLowerCase();
        return { element, status };
    };
    // Solo los que coinciden con la búsqueda; las pestañas dicen cuántos hay en cada sección.
    const applyFilter = () => {
        const words = search.value.toLowerCase().split(/\s+/).filter(Boolean);
        lists.forEach((t, i) => {
            const rows = [...t.list.querySelectorAll(".catalog-row")];
            let visible = 0;
            for (const r of rows) {
                const match = words.every((w) => r.dataset.search.includes(w));
                r.style.display = match ? "" : "none";
                if (match)
                    visible++;
            }
            let none = t.list.querySelector(".catalog-none");
            if (rows.length && !visible) {
                none ??= t.list.appendChild(el("p", { className: "catalog-none", textContent: tr("Ningún complemento coincide con la búsqueda.") }));
            } else {
                none?.remove();
            }
            t.tab.textContent = words.length && rows.length ? `${sections[i].title} (${visible})` : sections[i].title;
        });
    };
    search.addEventListener("input", applyFilter);
    const installButton = (installed) => {
        const b = el("button", { className: "pushbutton", textContent: installed ? tr("Instalado") : tr("Instalar") });
        b.disabled = installed;
        return b;
    };
    // Kaint.HTML (paint.js).
    Plugins.catalog().then((entries) => {
        const list = lists[1].list;
        list.replaceChildren();
        for (const entry of entries.filter((e) => e.author && e.author !== tr("Desconocido"))) {
            const installed = Plugins.records.find((r) => r.id === entry.id);
            const b = installButton(installed?.version === entry.version);
            const r = row(entry, b);
            b.addEventListener("click", async () => {
                b.disabled = true;
                try {
                    await Plugins.installFromCatalog(entry);
                    b.textContent = tr("Instalado");
                } catch (e) {
                    r.status.textContent = e.message;
                    b.disabled = false;
                }
            });
            list.appendChild(r.element);
        }
        if (!list.children.length)
            list.replaceChildren(el("p", { textContent: tr("El catálogo está vacío.") }));
        applyFilter();
    }).catch((e) => lists[1].list.replaceChildren(el("p", { textContent: tr("No se pudo cargar el catálogo: %1", e.message) })));
    // Kaint, PhotoCraft y Paint.NET (el catálogo de Kaint).
    Plugins.kaintCatalog().then(({ kaint, photocraft, paintnet }) => {
        const own = lists[0].list;
        own.replaceChildren();
        for (const entry of kaint) {
            // Barras de búsqueda: también aquí; se activa o se desactiva, con su configuración al lado.
            if (entry.feature === "search") {
                const active = () => (Settings.get("kaintFeatures") || []).includes(entry.feature);
                const b = el("button", { className: "pushbutton", textContent: active() ? tr("Desactivar") : tr("Activar") });
                const configure = el("button", { className: "tbutton", title: tr("Configuración de %1", featureName(entry.feature)) }, [icon("configure", 16)]);
                configure.addEventListener("click", () => featureSettingsDialog(entry.feature));
                const r = row(entry, el("div", { className: "catalog-buttons" }, [b, configure]));
                r.status.textContent = tr("Incluido en Kaint.");
                b.addEventListener("click", () => {
                    const on = !active();
                    const list = (Settings.get("kaintFeatures") || []).filter((id) => id !== entry.feature);
                    Settings.set("kaintFeatures", on ? [...list, entry.feature] : list);
                    b.textContent = on ? tr("Desactivar") : tr("Activar");
                });
                own.appendChild(r.element);
                continue;
            }
            // Las demás funciones de Kaint (Spotify Controls...) son del escritorio.
            if (entry.feature || !entry.files.length || !entry.files[0].path.endsWith(".paintjs")) {
                own.appendChild(row(entry, el("small", { className: "catalog-desktop-only", textContent: tr("Solo en Kaint para el escritorio") })).element);
                continue;
            }
            const b = installButton(Plugins.records.some((r) => r.id === entry.id && r.version === entry.version));
            const r = row(entry, b);
            b.addEventListener("click", async () => {
                b.disabled = true;
                try {
                    await Plugins.installKaintFromCatalog(entry);
                    b.textContent = tr("Instalado");
                } catch (e) {
                    r.status.textContent = e.message;
                    b.disabled = false;
                }
            });
            own.appendChild(r.element);
        }
        if (!kaint.length)
            own.replaceChildren(el("p", { textContent: tr("El catálogo está vacío.") }));
        const craft = lists[2].list;
        craft.replaceChildren();
        for (const entry of photocraft) {
            const file = entry.files[0].path.split("/").pop();
            const b = installButton(Plugins.records.some((r) => r.fileName === file || r.id === entry.id));
            const r = row(entry, b);
            b.addEventListener("click", async () => {
                b.disabled = true;
                try {
                    await Plugins.installCraftFromCatalog(entry);
                    b.textContent = tr("Instalado");
                } catch (e) {
                    r.status.textContent = e.message;
                    b.disabled = false;
                }
            });
            craft.appendChild(r.element);
        }
        if (!photocraft.length)
            craft.replaceChildren(el("p", { textContent: tr("El catálogo está vacío.") }));
        const pdn = lists[3].list;
        pdn.replaceChildren();
        for (const entry of paintnet) {
            if (entry.builtin.length && entry.builtin.every((id) => Effects.some((e) => e.id === id))) {
                // Integrado en Kaint (también aquí): se activa o se desactiva.
                const active = () => entry.builtin.every((id) => (Settings.get("boltBaitEffects") || []).includes(id));
                const b = el("button", { className: "pushbutton", textContent: active() ? tr("Desactivar") : tr("Activar") });
                const r = row(entry, b);
                r.status.textContent = tr("Integrado en Kaint.");
                b.addEventListener("click", () => {
                    const on = !active();
                    const list = (Settings.get("boltBaitEffects") || []).filter((id) => !entry.builtin.includes(id));
                    Settings.set("boltBaitEffects", on ? [...list, ...entry.builtin] : list);
                    b.textContent = on ? tr("Desactivar") : tr("Activar");
                });
                pdn.appendChild(r.element);
                continue;
            }
            const r = row(entry, el("small", { className: "catalog-desktop-only", textContent: tr("Solo en Kaint para el escritorio") }));
            pdn.appendChild(r.element);
        }
        if (!paintnet.length)
            pdn.replaceChildren(el("p", { textContent: tr("El catálogo está vacío.") }));
        applyFilter();
    }).catch((e) => {
        for (const i of [0, 2, 3])
            lists[i].list.replaceChildren(el("p", { textContent: tr("No se pudo cargar el catálogo: %1", e.message) }));
    });
    return pending;
}

// Fuentes para la herramienta Texto, guardadas en el navegador.
function fontsPage(refresh) {
    const list = el("div", { className: "list font-list" });
    let selected = null;
    for (const f of UserFonts.loaded) {
        const row = el("div", { className: "row", dataset: { file: f.file }, style: { fontFamily: `"${f.family}"` } },
                       [el("span", { textContent: `${f.family} (${f.file})` })]);
        row.addEventListener("click", () => {
            selected = f.file;
            for (const r of list.children) r.classList.toggle("selected", r.dataset.file === selected);
        });
        list.appendChild(row);
    }
    if (!UserFonts.loaded.length)
        list.appendChild(el("p", { textContent: tr("Todavía no has añadido ninguna fuente."), style: { margin: "4px" } }));
    const status = el("p", { style: { minHeight: "1.2em" } });
    const file = el("input", { type: "file", accept: ".ttf,.otf,.woff,.woff2", multiple: true, hidden: true });
    file.addEventListener("change", async () => {
        const errors = await UserFonts.add([...file.files]);
        if (errors.length)
            alert(tr("No se pudieron añadir:\n\n%1", errors.join("\n")));
        refresh();
    });
    const add = el("button", { className: "pushbutton", textContent: plain(tr("Añadir fuentes…")) });
    add.addEventListener("click", () => file.click());
    const remove = el("button", { className: "pushbutton", textContent: tr("Quitar") });
    remove.addEventListener("click", async () => {
        if (selected) {
            await UserFonts.remove(selected);
            refresh();
        }
    });
    const clear = el("button", { className: "pushbutton", textContent: tr("Quitar todas") });
    clear.addEventListener("click", async () => {
        if (UserFonts.loaded.length && confirm(tr("¿Quieres quitar todas las fuentes añadidas?"))) {
            await UserFonts.removeAll();
            refresh();
        }
    });
    return [el("p", { textContent: tr("Añade fuentes para la herramienta Texto (.ttf, .otf, .woff). Se guardan en este navegador y solo las usa Kaint.") }),
            list, el("div", { className: "row-buttons" }, [add, remove, clear, file]), status];
}

// Vista previa de un paquete: algunos de sus iconos de los menús y de las herramientas (los de
// Kaint si no los trae).
function packPreview(pack) {
    const files = ["menu_file_new_icon", "menu_file_open_icon", "menu_file_save_icon", "menu_edit_cut_icon", "menu_edit_copy_icon",
                   "menu_edit_paste_icon", "menu_edit_undo_icon", "menu_layers_add_new_layer_icon", "menu_image_crop_icon",
                   "menu_utilities_settings_icon"];
    const strip = el("span", { className: "pack-preview" });
    for (const f of files) {
        const own = pack.id !== DEFAULT_PACK ? pack.urls?.[`icons/${f}`] : null;
        strip.appendChild(el("img", { src: own || `assets/icons/${f}.png`, width: 18, height: 18, alt: "" }));
    }
    for (const tool of ["paintbrush", "zoom"])
        strip.appendChild(icon(tool, 18));
    return strip;
}

// Paquetes de iconos (.zip con asset-pack.json): instalar, usar y quitar.
async function iconPacksPage(refresh) {
    const packs = await IconPacks.list();
    const active = IconPacks.activeId();
    const list = el("div", { className: "list pack-list" });
    let selected = active;
    const details = el("p", { className: "pack-details" });
    const use = el("button", { className: "pushbutton", textContent: tr("Usar"), title: tr("Usar el paquete elegido") });
    const add = el("button", { className: "pushbutton", textContent: plain(tr("Añadir…")), title: tr("Instalar un paquete de iconos (.zip)") });
    const remove = el("button", { className: "pushbutton", textContent: tr("Quitar"), title: tr("Desinstalar el paquete elegido") });
    // Crear un paquete propio o cambiar el elegido.
    const editor = el("button", { className: "pushbutton icon-pack-editor-button", title: tr("Crea tu propio paquete de iconos o cambia el elegido (si no es el de Kaint)") },
                      [icon("paintbrush", 16), el("span", { textContent: tr("Editor") })]);
    editor.addEventListener("click", async () => {
        const saved = await iconPackEditor(selected);
        await refresh();
        if (saved)
            status.textContent = tr("Paquete guardado.");
    });
    const file = el("input", { type: "file", accept: ".zip,application/zip", hidden: true });
    const status = el("p", { className: "pack-status", style: { minHeight: "1.2em" } });
    const sync = () => {
        for (const row of list.querySelectorAll(":scope > .row"))
            row.classList.toggle("selected", row.dataset.id === selected);
        const p = packs.find((x) => x.id === selected);
        details.textContent = p ? [p.description, p.id !== DEFAULT_PACK ? tr("Imágenes: %1", p.images) : ""].filter(Boolean).join(" · ") : "";
        use.disabled = selected === active;
        remove.disabled = selected === DEFAULT_PACK;
    };
    for (const p of packs) {
        const extra = [p.author, p.version].filter(Boolean).join(", ");
        const text = `${p.name}${extra ? ` (${extra})` : ""}${p.id === active ? ` · ${tr("en uso")}` : ""}`;
        const row = el("div", { className: "row pack-row", dataset: { id: p.id }, title: p.description }, [packPreview(p), el("span", { textContent: text })]);
        if (p.id === active)
            row.style.fontWeight = "bold";
        row.addEventListener("click", () => {
            selected = p.id;
            sync();
        });
        row.addEventListener("dblclick", () => use.click());
        list.appendChild(row);
    }
    use.addEventListener("click", async () => {
        await IconPacks.activate(selected);
        refresh();
    });
    remove.addEventListener("click", async () => {
        if (selected === DEFAULT_PACK || !confirm(tr("¿Quieres quitar este paquete de iconos?")))
            return;
        await IconPacks.remove(selected);
        refresh();
    });
    add.addEventListener("click", () => file.click());
    file.addEventListener("change", async () => {
        const f = file.files?.[0];
        if (!f)
            return;
        try {
            const { id, images } = await IconPacks.install(f);
            // Como en paint.js, el paquete instalado pasa a usarse.
            await IconPacks.activate(id);
            await refresh();
            if (!images)
                alert(tr("El paquete no trae ninguna imagen que Kaint pueda usar."));
        } catch (error) {
            status.textContent = error.message;
        }
    });
    sync();
    return [
        el("p", { textContent: tr("Los paquetes de iconos (archivos .zip con asset-pack.json) cambian los iconos de Kaint, también los de las herramientas. Los iconos que no traiga un paquete siguen siendo los de Kaint. Se guardan en este equipo.") }),
        list, details, el("div", { className: "row-buttons" }, [use, add, remove, editor, file]), status,
    ];
}

// Configuración > Paquetes de iconos > Editor (IconPackEditor.cpp de Kaint): crear un paquete de
// iconos propio o cambiar uno instalado. Arriba, sus datos; debajo, todos los iconos que un
// paquete puede cambiar, cada uno con el de Kaint y el del paquete. A cada uno se le pone una
// imagen (un archivo, el portapapeles o arrastrándola), se le quita (vuelve el de Kaint) o se
// descarga el de Kaint para dibujar encima. «Importar imágenes» toma varias a la vez por su nombre
// de archivo. Se guarda como un paquete instalado y se puede exportar el ZIP.
const PACK_MAX_SIDE = 256;

async function packImage(blob) {
    // PNG de 256 px como mucho.
    const bitmap = await createImageBitmap(blob);
    const scale = Math.min(1, PACK_MAX_SIDE / Math.max(bitmap.width, bitmap.height));
    const canvas = el("canvas", { width: Math.max(1, Math.round(bitmap.width * scale)), height: Math.max(1, Math.round(bitmap.height * scale)) });
    const ctx = canvas.getContext("2d");
    ctx.imageSmoothingQuality = "high";
    ctx.drawImage(bitmap, 0, 0, canvas.width, canvas.height);
    bitmap.close?.();
    return new Promise((resolve) => canvas.toBlob(resolve, "image/png"));
}

export async function iconPackEditor(packId = "") {
    const slots = packSlots();
    const installed = (await IconPacks.list()).filter((p) => p.id !== DEFAULT_PACK);
    const dlg = new Dialog(tr("Editor de paquetes de iconos"), { iconName: "paintbrush" });
    const body = el("div", { className: "icon-pack-editor" });
    dlg.body.appendChild(body);

    let loadedId = "", idTouched = false, dirty = false, images = {}, selected = new Set(), urls = [];
    const pack = select([["", tr("Nuevo paquete")], ...installed.map((p) => [p.id, p.name])], "");
    const field = (placeholder = "") => el("input", { type: "text", placeholder });
    const name = field(tr("Mis iconos")), id = field(), author = field(), version = field("1.0"), description = field();
    id.title = tr("Lo distingue de los demás paquetes: letras, números, «.», «_» y «-». Si se instala otro paquete con el mismo identificador, sustituye a este.");
    const grid = el("div", { className: "form-grid" });
    for (const [label, input] of [[tr("Nombre:"), name], [tr("Identificador:"), id], [tr("Autor:"), author], [tr("Versión:"), version], [tr("Descripción:"), description]])
        grid.append(el("label", { textContent: label }), input);
    name.addEventListener("input", () => {
        // El identificador sigue al nombre hasta que se escribe uno.
        if (!idTouched && !loadedId)
            id.value = name.value.trim() ? IconPacks.idFromName(name.value) : "";
        dirty = true;
    });
    id.addEventListener("input", () => {
        idTouched = true;
        dirty = true;
    });
    for (const input of [author, version, description])
        input.addEventListener("input", () => (dirty = true));

    const search = el("input", { type: "search", placeholder: tr("Buscar un icono…") });
    const filter = select([["all", tr("Todos")], ["changed", tr("Cambiados")], ["same", tr("Sin cambiar")]], "all");
    const count = el("span", { className: "count" });
    const list = el("div", { className: "list icon-pack-slots", tabIndex: 0,
                             title: tr("Arrastra imágenes aquí: sobre un icono para cambiarlo, o varias a la vez con el nombre de archivo de cada icono.") });
    const button = (iconName, text, tip) => el("button", { className: "pushbutton", title: tip }, [icon(iconName, 16), el("span", { textContent: text })]);
    const choose = button("document-open", tr("Elegir imagen…"), tr("Cambia el icono elegido por una imagen (PNG, WebP…). Las de más de 256 px se reducen."));
    const paste = button("edit-paste", tr("Pegar"), tr("Usa la imagen del portapapeles para los iconos elegidos."));
    const reset = button("edit-undo", tr("Usar el de Kaint"), tr("Quita la imagen del paquete: vuelve a verse el icono de Kaint."));
    const original = button("document-save-as", tr("Guardar el de Kaint…"), tr("Guarda el icono de Kaint como PNG para dibujar el tuyo encima (en Kaint o en otro programa)."));
    const importButton = button("document-open", tr("Importar imágenes…"), tr("Varias imágenes a la vez: cada una cambia el icono que tiene su mismo nombre de archivo (por ejemplo, menu_file_save_icon.png)."));
    const one = el("input", { type: "file", accept: "image/*", hidden: true });
    const many = el("input", { type: "file", accept: "image/*", multiple: true, hidden: true });
    const use = checkbox(tr("Usar este paquete al guardarlo"), true);
    const status = el("p", { className: "pack-status", style: { minHeight: "1.2em" } });
    body.append(el("div", { className: "row-buttons" }, [el("span", { textContent: tr("Paquete:") }), pack]), grid,
                el("div", { className: "row-buttons" }, [search, filter, count]), list,
                el("div", { className: "row-buttons" }, [choose, paste, reset, original, el("span", { style: { flex: "1" } }), importButton, one, many]),
                use, status);

    const keyOf = (slot) => `${slot.folder}/${slot.file}`;
    const rows = new Map();
    const render = () => {
        for (const url of urls)
            URL.revokeObjectURL(url);
        urls = [];
        const text = search.value.trim().toLowerCase();
        let shown = 0;
        list.replaceChildren();
        for (const slot of slots) {
            const key = keyOf(slot), mine = images[key];
            const label = slot.folder === "icons" ? slot.file : key;
            if (text && !label.toLowerCase().includes(text) && !slot.names.join(" ").toLowerCase().includes(text))
                continue;
            if ((filter.value === "changed" && !mine) || (filter.value === "same" && mine))
                continue;
            ++shown;
            let row = rows.get(key);
            if (!row) {
                row = el("div", { className: "row", dataset: { key } });
                row.addEventListener("click", (e) => {
                    if (!(e.ctrlKey || e.metaKey))
                        selected.clear();
                    selected.has(key) && (e.ctrlKey || e.metaKey) ? selected.delete(key) : selected.add(key);
                    sync();
                });
                row.addEventListener("dblclick", () => {
                    selected = new Set([key]);
                    sync();
                    one.click();
                });
                row.addEventListener("dragover", (e) => e.preventDefault());
                row.addEventListener("drop", async (e) => {
                    e.preventDefault();
                    e.stopPropagation();
                    const files = [...(e.dataTransfer?.files || [])].filter((f) => f.type.startsWith("image/"));
                    if (files.length === 1)
                        await setImage(key, files[0]);
                    else if (files.length)
                        await importFiles(files);
                    render();
                });
                rows.set(key, row);
            }
            const src = originalPackUrl(slot.folder, slot.file);
            const own = mine ? URL.createObjectURL(mine) : "";
            if (own)
                urls.push(own);
            row.replaceChildren(el("img", { src, width: 24, height: 24, alt: "" }),
                                own ? el("img", { src: own, width: 24, height: 24, alt: "" }) : el("span", { className: "none", textContent: "—" }),
                                el("span", { className: "file", textContent: label }), el("small", { textContent: slot.names.join(", ") }));
            row.classList.toggle("changed", !!mine);
            list.appendChild(row);
        }
        count.textContent = tr("%1 de %2 · %3 cambiados", shown, slots.length, Object.keys(images).length);
        sync();
    };
    const sync = () => {
        for (const row of list.children)
            row.classList.toggle("selected", selected.has(row.dataset.key));
        const keys = [...selected];
        choose.disabled = paste.disabled = !keys.length;
        reset.disabled = !keys.some((k) => images[k]);
        original.disabled = keys.length !== 1;
    };
    const setImage = async (key, blob) => {
        try {
            const png = await packImage(blob);
            if (png) {
                images[key] = png;
                dirty = true;
            }
        } catch {
            status.textContent = tr("No se pudo abrir «%1».", blob.name || tr("la imagen"));
        }
    };
    const importFiles = async (files) => {
        const byFile = new Map(slots.map((s) => [s.file, keyOf(s)]));
        const unknown = [];
        let used = 0;
        for (const f of files) {
            const key = byFile.get(f.name.replace(/\.[^.]+$/, ""));
            if (!key) {
                unknown.push(f.name);
                continue;
            }
            await setImage(key, f);
            ++used;
        }
        status.textContent = unknown.length ? tr("Se usaron %1 imágenes. Estas no tienen el nombre de ningún icono (o no se pudieron abrir):\n%2", used, unknown.slice(0, 20).join(", ")) : "";
    };
    const load = async (packIdToLoad) => {
        const p = packIdToLoad ? await IconPacks.get(packIdToLoad) : null;
        loadedId = p ? p.id : "";
        idTouched = false;
        images = p ? { ...p.files } : {};
        name.value = p?.name || "";
        id.value = p?.id || "";
        author.value = p ? p.author : (Settings.get("collabName") || "").trim();
        version.value = p?.version || "";
        description.value = p?.description || "";
        pack.value = loadedId;
        selected.clear();
        dirty = false;
        status.textContent = "";
        render();
    };
    const info = () => {
        const n = name.value.trim();
        let i = id.value.trim();
        if (!i)
            i = IconPacks.idFromName(n);
        return { id: i, name: n || i, author: author.value.trim(), version: version.value.trim(), description: description.value.trim() };
    };

    pack.addEventListener("change", async () => {
        if (dirty && !confirm(tr("El paquete tiene cambios sin guardar. ¿Quieres descartarlos?"))) {
            pack.value = loadedId;
            return;
        }
        await load(pack.value);
    });
    search.addEventListener("input", render);
    filter.addEventListener("change", render);
    choose.addEventListener("click", () => one.click());
    one.addEventListener("change", async () => {
        const f = one.files?.[0];
        one.value = "";
        if (!f)
            return;
        for (const key of selected)
            await setImage(key, f);
        render();
    });
    importButton.addEventListener("click", () => many.click());
    many.addEventListener("change", async () => {
        const files = [...(many.files || [])];
        many.value = "";
        await importFiles(files);
        render();
    });
    paste.addEventListener("click", async () => {
        try {
            for (const item of await navigator.clipboard.read()) {
                const type = item.types.find((t) => t.startsWith("image/"));
                if (type) {
                    const blob = await item.getType(type);
                    for (const key of selected)
                        await setImage(key, blob);
                    render();
                    return;
                }
            }
            status.textContent = tr("El portapapeles no tiene ninguna imagen.");
        } catch {
            status.textContent = tr("El portapapeles no tiene ninguna imagen.");
        }
    });
    reset.addEventListener("click", () => {
        for (const key of selected)
            if (images[key]) {
                delete images[key];
                dirty = true;
            }
        render();
    });
    original.addEventListener("click", async () => {
        const [key] = [...selected];
        const [folder, file] = key.split("/");
        const blob = await (await fetch(originalPackUrl(folder, file, 64))).blob();
        download(blob, `${file}.png`);
    });
    list.addEventListener("dragover", (e) => e.preventDefault());
    list.addEventListener("drop", async (e) => {
        e.preventDefault();
        await importFiles([...(e.dataTransfer?.files || [])].filter((f) => f.type.startsWith("image/")));
        render();
    });

    // Exportar no cierra el diálogo.
    const exportButton = el("button", { className: "pushbutton", textContent: plain(tr("Exportar ZIP…")),
                                        title: tr("Guarda el paquete como un archivo .zip para compartirlo (se instala con Paquetes de iconos > Añadir).") });
    dlg.buttons.appendChild(exportButton);
    exportButton.addEventListener("click", async () => {
        const p = info();
        if (!validId(p.id) || p.id === DEFAULT_PACK) {
            status.textContent = tr("El identificador del paquete no es válido.");
            return;
        }
        download(await IconPacks.zip(p, images), `${p.id}.zip`);
    });
    const saveButton = el("button", { className: "pushbutton default", textContent: tr("Guardar") });
    dlg.buttons.appendChild(saveButton);
    dlg.addButton(tr("Cancelar"), null);
    saveButton.addEventListener("click", async () => {
        const p = info();
        if (!name.value.trim() && !id.value.trim()) {
            status.textContent = tr("Ponle un nombre al paquete.");
            name.focus();
            return;
        }
        if (!validId(p.id) || p.id === DEFAULT_PACK) {
            status.textContent = tr("El identificador del paquete no es válido: usa letras, números, «.», «_» y «-».");
            id.focus();
            return;
        }
        // Otro paquete instalado con ese identificador se sustituye: se pregunta antes.
        const other = p.id !== loadedId && installed.find((x) => x.id === p.id);
        if (other && !confirm(tr("Ya hay un paquete instalado con el identificador «%1» («%2»). ¿Quieres sustituirlo?", p.id, other.name)))
            return;
        try {
            await IconPacks.save(p, images, loadedId);
            if (use.input.checked)
                await IconPacks.activate(p.id);
        } catch (error) {
            status.textContent = error.message || tr("No se pudo guardar el paquete.");
            return;
        }
        dirty = false;
        dlg.close(p.id);
    });
    // Cerrar con cambios sin guardar pregunta antes.
    const close = dlg.close.bind(dlg);
    dlg.close = (value) => {
        if (value === null && dirty && !confirm(tr("El paquete tiene cambios sin guardar. ¿Quieres descartarlos?")))
            return;
        close(value);
    };
    await load(installed.some((p) => p.id === packId) ? packId : "");
    const result = await dlg.exec();
    for (const url of urls)
        URL.revokeObjectURL(url);
    return result || null;
}

// Atajos de teclado editables: pulsa en un atajo y escribe la combinación nueva.
function shortcutsPage(app) {
    const actions = app ? [...app.actions.values()].filter((a) => a.text && a.id) : [];
    const collator = new Intl.Collator();
    const nameOf = (a) => plain(a.text).replace(/(\.\.\.|…)$/, "").trim();
    actions.sort((a, b) => collator.compare(nameOf(a), nameOf(b)));
    const search = el("input", { type: "search", placeholder: tr("Buscar acciones") });
    const table = el("div", { className: "list shortcut-list" });
    const status = el("p", { style: { minHeight: "1.2em" } });
    const rows = [];
    const describe = (keys) => (keys ? shortcutLabel(keys) : tr("Sin atajo"));
    for (const action of actions) {
        const field = el("input", { type: "text", readOnly: true, className: "shortcut-field", value: describe(action.shortcut) });
        const reset = el("button", { className: "tbutton", title: tr("Restablecer") }, [icon("edit-reset", 16)]);
        const clear = el("button", { className: "tbutton", title: tr("Quitar el atajo"), textContent: "×" });
        const row = el("div", { className: "row shortcut-row" }, [icon(action.icon || "configure", 16), el("span", { className: "name", textContent: nameOf(action) }), field, clear, reset]);
        const sync = () => {
            field.value = describe(action.shortcut);
            reset.disabled = action.shortcuts.length === action.defaultShortcuts.length
                && action.shortcuts.every((k, i) => k === action.defaultShortcuts[i]);
        };
        const assign = (keys) => {
            const taken = app.setShortcut(action.id, keys);
            for (const r of rows)
                r.sync();
            status.textContent = taken ? tr("Se quitó el atajo de «%1».", nameOf(taken)) : "";
        };
        field.addEventListener("focus", () => (field.value = tr("Pulsa un atajo…")));
        field.addEventListener("blur", sync);
        field.addEventListener("keydown", (e) => {
            e.preventDefault();
            e.stopPropagation();
            if (["Control", "Shift", "Alt", "Meta"].includes(e.key))
                return;
            if (e.key === "Escape") {
                field.blur();
                return;
            }
            assign(app.comboFromEvent(e));
            field.blur();
        });
        clear.addEventListener("click", () => assign(""));
        reset.addEventListener("click", () => assign(action.defaultShortcut));
        row.sync = sync;
        sync();
        rows.push(row);
        table.appendChild(row);
    }
    search.addEventListener("input", () => {
        const q = search.value.trim().toLowerCase();
        for (const row of rows)
            row.hidden = !!q && !row.textContent.toLowerCase().includes(q) && !row.querySelector("input").value.toLowerCase().includes(q);
    });
    const resetAll = el("button", { className: "pushbutton", textContent: tr("Restablecer todos"), title: tr("Volver a los atajos de fábrica de todas las acciones") });
    resetAll.addEventListener("click", () => {
        app.resetShortcuts();
        for (const row of rows)
            row.sync();
        status.textContent = tr("Se restablecieron todos los atajos.");
    });
    return [
        el("p", { textContent: tr("Haz clic en un atajo y pulsa la combinación de teclas. Con la «x» se queda sin atajo; si otra acción lo usaba, se le quita.") }),
        search, table, el("div", { className: "row-buttons" }, [status, resetAll]),
    ];
}

// Logo de Kaint como el de Acerca de del programa: el icono y "kaint.html" con la letra fina del
// logo de Paint.NET; se aclara desde muy desenfocado al abrirse.
export function kaintLogo() {
    return el("div", { className: "kaint-logo" }, [el("img", { src: "assets/kaint-64.png", alt: "" }), el("span", { textContent: "kaint.html" })]);
}

// Texto con una ola suave en bucle (WaveLabel de Kaint): cada letra sube y baja un poco, desfasada
// de la anterior; la segunda parte es un enlace. Sin animaciones, quieto.
export function waveLabel(text, link, url) {
    const box = el("span", { className: "wave" });
    let i = 0;
    const letter = (ch) => {
        const span = el("span", { textContent: ch });
        span.style.setProperty("--i", i++);
        return span;
    };
    for (const ch of text)
        box.appendChild(letter(ch));
    const a = el("a", { href: url, target: "_blank", rel: "noopener", title: url });
    for (const ch of link)
        a.appendChild(letter(ch));
    box.appendChild(a);
    return box;
}

// Bibliotecas y contribuciones de la versión web (no usa ninguna biblioteca: todo es JavaScript).
const credits = [
    ["Kaint", "SSSerch", "https://github.com/ssserch/Kaint"],
    ["Paint.NET", "dotPDN LLC, Rick Brewster", "https://www.getpaint.net/"],
    ["Paint.NET API", "dotPDN LLC", "https://paintdotnet.github.io/apidocs/"],
    ["Breeze Icons", "KDE", "https://invent.kde.org/frameworks/breeze-icons"],
    ["7.css (MIT)", "Khang Nguyen Duy", "https://khang-nd.github.io/7.css/"],
    ["XP.css (MIT)", "Adam Hammad, Jordan Scales", "https://botoxparty.github.io/XP.css/"],
    ["98.css (MIT)", "Jordan Scales", "https://jdan.github.io/98.css/"],
    // Kaint no usa el sistema de complementos de paint.js: solo admite sus complementos (.paintjs).
    [`paint.js (${tr("soporte de sus complementos")})`, "LabyStudio", "https://github.com/LabyStudio/paintdotjs"],
    // Las funciones y herramientas de PhotoCraft (sus algoritmos) y los decodificadores de assets/codecs.
    ["PhotoCraft (MIT)", "ArtCraft Team", "licenses/PhotoCraft-LICENSE.txt"],
    ["jpegxr (BSD)", "Brion Vibber, Microsoft (jxrlib)", "https://github.com/brion/jpegxr.js"],
    ["magick-wasm (Apache-2.0)", "Dirk Lemstra", "https://github.com/dlemstra/magick-wasm"],
];

// Como el Acerca de de Kaint: el logo, la versión, los derechos, el enlace al repositorio, la firma
// con la ola, la traducción y las contribuciones.
// Quién tradujo el idioma en uso: el de Kaint o, con un idioma personalizado, su autor (con su
// página, si la dio).
function translationCredit() {
    const lang = currentCustomLanguage();
    if (!lang)
        return el("div", { textContent: tr("Traducido al español por SSSerch"), style: { marginTop: "6px" } });
    const who = lang.author || tr("Desconocido");
    const mark = String.fromCharCode(1);
    const [before, after] = tr("Traducción al %1 por %2", lang.name, mark).split(mark);
    const line = el("div", { style: { marginTop: "6px" } });
    line.append(before);
    line.appendChild(lang.authorUrl ? el("a", { href: lang.authorUrl, target: "_blank", rel: "noopener noreferrer", textContent: who })
                                    : document.createTextNode(who));
    line.append(after ?? "");
    return line;
}

// Editor de un idioma personalizado: su nombre, su código, quién lo traduce (y su página) y cada
// texto (con el inglés al lado). Devuelve el idioma guardado o null.
async function languageEditorDialog(lang) {
    const dlg = new Dialog(tr("Editar el idioma"), { iconName: "configure" });
    const field = (value, placeholder) => el("input", { type: "text", value: value || "", placeholder });
    const name = field(lang.name, tr("Por ejemplo: Português"));
    const code = field(lang.code, "pt-BR");
    const author = field(lang.author, tr("Tu nombre o tu usuario"));
    const authorUrl = field(lang.authorUrl, "https://");
    const strings = { ...lang.strings };
    const search = el("input", { type: "search", placeholder: tr("Buscar…") });
    const onlyMissing = checkbox(tr("Solo los que faltan por traducir"), false);
    const count = el("small");
    const list = el("div", { className: "list language-list" });
    const sources = CustomLanguages.sources();
    const updateCount = () => {
        const done = sources.filter(([k]) => strings[k]).length;
        count.textContent = tr("%1 de %2 traducidos (lo que falta sale en inglés).", done, sources.length);
    };
    const render = () => {
        const q = search.value.trim().toLowerCase();
        const shown = sources.filter(([k, v]) => (!onlyMissing.input.checked || !strings[k])
            && (!q || k.toLowerCase().includes(q) || String(Array.isArray(v) ? v[0] : v).toLowerCase().includes(q)
                || String(strings[k] || "").toLowerCase().includes(q))).slice(0, 300);
        list.replaceChildren(...shown.map(([k, v]) => {
            const english = Array.isArray(v) ? v.join(" / ") : v;
            const input = el("textarea", { rows: 1, value: Array.isArray(strings[k]) ? strings[k].join(" / ") : strings[k] || "" });
            input.addEventListener("input", () => {
                if (input.value.trim())
                    strings[k] = input.value;
                else
                    delete strings[k];
                updateCount();
            });
            return el("div", { className: "language-row" }, [el("div", { className: "language-source", textContent: english, title: k }), input]);
        }));
    };
    search.addEventListener("input", render);
    onlyMissing.input.addEventListener("change", render);
    dlg.body.append(
        el("div", { className: "language-fields" }, [
            el("label", {}, [tr("Nombre del idioma:"), name]), el("label", {}, [tr("Código del idioma:"), code]),
            el("label", {}, [tr("Autor de la traducción:"), author]), el("label", {}, [tr("Página del autor:"), authorUrl]),
        ]),
        el("div", { className: "row" }, [search, onlyMissing]), count, list,
        el("small", { textContent: tr("Solo se muestran los primeros 300 que coinciden: busca para llegar a los demás."), style: { opacity: 0.75 } }));
    updateCount();
    render();
    dlg.addButton(tr("Guardar"), "ok", { isDefault: true });
    dlg.addButton(tr("Cancelar"), null);
    if ((await dlg.exec()) !== "ok")
        return null;
    const url = authorUrl.value.trim();
    const saved = { id: lang.id, name: name.value.trim() || tr("Idioma personalizado"), code: code.value.trim(), author: author.value.trim(),
                    authorUrl: /^https?:\/\//.test(url) ? url : "", strings };
    CustomLanguages.save(saved);
    return saved;
}

export async function aboutDialog(version) {
    const dlg = new Dialog(tr("Acerca de Kaint"), { iconName: "help-about" });
    const list = el("div", { className: "credits" }, credits.map(([name, author, url]) =>
        el("div", {}, [`• ${name} – ${author} `, el("a", { href: url, target: "_blank", rel: "noopener", textContent: url })])));
    dlg.body.appendChild(el("div", { className: "about" }, [
        kaintLogo(),
        el("div", { textContent: `Kaint v${version}`, style: { marginTop: "4px" } }),
        el("div", {}, [tr("Copyright © 2026 SSSerch (aka Y2Kerchy) y colaboradores."), el("br"), tr("Software libre con licencia GPL-3.0.")]),
        el("a", { href: REPOSITORY, target: "_blank", rel: "noopener", textContent: REPOSITORY }),
        el("div", {}, [waveLabel("By ", "Y2Kerchy", "https://ssserch.com")]),
        translationCredit(),
        el("div", { textContent: tr("Bibliotecas de software y contribuciones:"), style: { marginTop: "6px" } }),
        list,
        el("small", { textContent: "Paint.NET is a trademark of dotPDN LLC.", style: { opacity: 0.7 } }),
    ]));
    dlg.addButton(tr("Cerrar"), "ok", { isDefault: true });
    return dlg.exec();
}

// Bienvenida de la primera vez (como la de Kaint): el logo, la versión y el autor (con un botón
// discreto para donar) y lo básico de la configuración: tema, estilo de la interfaz, idioma y las
// herramientas extras de PhotoCraft. El
// tema y el estilo se ven al momento; el idioma, al recargar la página.
export async function welcomeDialog() {
    const dlg = new Dialog(tr("Te damos la bienvenida a Kaint"));
    const startLanguage = Settings.get("language");
    const scheme = select(themeChoices(tr),
                          listedScheme(Number(Settings.get("colorScheme")) || 0));
    scheme.addEventListener("change", () => Settings.set("colorScheme", Number(scheme.value)));
    const look = select([[0, "Kaint"], [1, "Paint.NET"]], Settings.get("uiStyle"));
    look.title = tr("Como Paint.NET 5: más compacto, con las ventanas sin borde y los botones y menús más juntos.");
    look.addEventListener("change", () => Settings.set("uiStyle", Number(look.value)));
    const cursors = select([[0, "Kaint"], [1, "Paint.NET"]], Settings.get("cursorStyle"));
    cursors.title = tr("Los de Paint.NET, en pixel art: la cruz con el dibujo de la herramienta.");
    cursors.addEventListener("change", () => Settings.set("cursorStyle", Number(cursors.value)));
    const language = select([["en", "English"], ["es", "Español"], ["it", "Italiano"], ["pt-BR", "Português (Brasil)"], ["ru", "Русский"]],
                            startLanguage);
    // El aviso va en el idioma elegido, no en el actual: es el que entiende quien lo cambia.
    const notes = { en: "The language is applied when the page reloads.", es: "El idioma se aplica al recargar la página.",
                    it: "La lingua viene applicata al ricaricamento della pagina.", "pt-BR": "O idioma é aplicado ao recarregar a página.",
                    ru: "Язык применится после перезагрузки страницы." };
    const note = el("small", { style: { opacity: 0.7, display: "none" } });
    language.addEventListener("change", () => {
        Settings.set("language", language.value);
        note.textContent = notes[language.value];
        note.style.display = language.value !== startLanguage ? "" : "none";
    });
    // Las herramientas y los efectos de PhotoCraft (desactivados por defecto): se eligen ya aquí.
    const extras = checkbox(tr("Activar las herramientas y los efectos extras de PhotoCraft"), Settings.get("photocraftExtras") === true);
    extras.title = tr("Lazo magnético, Selección de objetos, Quitar, Parche, Pincel corrector y Pincel corrector puntual, y más ajustes y efectos (Intensidad, Mapa de degradado, la galería de filtros...). Llevan la pieza de puzle de los complementos.");
    extras.classList.add("extras");
    extras.input.addEventListener("change", () => Settings.set("photocraftExtras", extras.input.checked));
    const donate = el("a", { className: "donate", href: "https://ko-fi.com/opposition", target: "_blank", rel: "noopener",
                             textContent: tr("♥ Donar"), title: tr("Apoyar el desarrollo de Kaint en Ko-fi") });
    dlg.body.appendChild(el("div", { className: "about welcome" }, [
        kaintLogo(),
        el("div", { textContent: `Kaint v${VERSION}`, style: { marginTop: "4px" } }),
        el("div", { className: "author" }, [waveLabel(tr("Por "), "SSSerch", "https://ssserch.com"), donate]),
        el("hr"),
        el("div", { textContent: tr("Elige cómo quieres que se vea Kaint. Todo se puede cambiar más tarde en Configuración.") }),
        el("div", { className: "form" }, [
            el("span", { textContent: tr("Tema:") }), scheme,
            el("span", { textContent: tr("Estilo de la interfaz:") }), look,
            el("span", { textContent: tr("Cursores:") }), cursors,
            el("span", { textContent: tr("Idioma:") }), language,
        ]),
        extras,
        note,
    ]));
    dlg.addButton(tr("Empezar"), "ok", { isDefault: true });
    await dlg.exec();
    Settings.set("welcomed", true);
    if (Settings.get("language") !== startLanguage)
        location.reload();
}
