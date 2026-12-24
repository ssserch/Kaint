// Ventana principal (src/app/MainWindow.cpp de Kaint): imágenes abiertas, acciones y menús,
// barras, ventanas flotantes, barra de estado, teclado, portapapeles y archivos.
import { AppState } from "../AppState.js";
import { Document, HistoryHooks, Layer } from "../core/Document.js";
import { Effects, Categories, defaultValues, findEffect } from "../core/Effects.js";
import { Customization } from "../Customization.js";
import { animationFrames, baseName, download, embeddedProfile, encode, flattenedImage, formatFor, openFile, OpenAccept, OpenExtensions, OraHooks, SaveFormats } from "../core/ImageIO.js";
import { defaultSaveOptions, hasOptions as hasSaveOptions } from "../core/Encode.js";
import { Plugins, kaintValues, pluginValues } from "../plugins/Plugins.js";
import { isCraftFile } from "../plugins/Craft.js";
import { BlendModes, cloneCanvas, context, createCanvas, drawBlended, imageSignature, thumbnail } from "../core/Raster.js";
import { scaleImage } from "../core/Resample.js";
import { transformPixels } from "../core/ColorProfiles.js";
import { Selection, SelectionMode } from "../core/Selection.js";
import { Recovery } from "../Recovery.js";
import { Settings } from "../Settings.js";
import { REPOSITORY, VERSION } from "../version.js";
import { currentLanguage, tr, trn } from "../i18n.js";
import { Action, keyCombo, toolButton, updateActions } from "./Actions.js";
import { applySetting as applyAnimations, enabled as animationsEnabled } from "./Animations.js";
import { CanvasView, ZoomPresets } from "./Canvas.js";
import { Layer3DController } from "./Layer3D.js";
import { companionsFrom, isModelFile, ModelExtensions } from "../core/Scene3D.js";
import { forgetCopiedFrames, GifEditor } from "./GifEditor.js";
import { applyThemeColors, applyWindowButtons } from "./Themes.js";
import { applyBackground } from "./Background.js";
import {
    aboutDialog, animationDialog, canvasSizeDialog, checkbox, colorProfileDialog, Dialog, dialogOpen, el, gifFramesDialog, layerPropertiesDialog, message, newImageDialog, promptNumber, promptText,
    resizeDialog, saveAsDialog, settingsDialog, TaskDialog,
} from "./Dialogs.js";
import { delayFromName } from "../core/Codecs.js";
import { computeEffect, effectDialog, effectInput, renderEffect } from "./EffectDialog.js";
import { collabMark, computerMark, crownMark, icon, iconUrl, refreshIcons, setActiveColors, unsavedStar } from "./Icons.js";
import { MenuBar, popupMenu, quickSearchInput } from "./Menu.js";
import { colorsPanel, FloatingPanel, historyPanel, layersPanel, toolsPanel } from "./Panels.js";
import { isPhone, MobilePanels } from "./Mobile.js";
import { ToolOptions } from "./ToolOptions.js";
import { CustomShapes, polygonsToMarkup } from "../core/CustomShapes.js";
import { maskOutline } from "../core/QuickShape.js";
import { BrushSliders } from "./BrushSliders.js";
import { saveConfigDialog } from "./SaveDialog.js";
import { saveAllDialog } from "./SaveAllDialog.js";
import { isArchive, listArchive, writeArchive } from "../core/Archive.js";
import { installRangeWheel } from "./Wheel.js";
import { formatLength, pixelsPerUnit, unitSuffix } from "./Units.js";
import { ToolManager } from "../tools/Tool.js";
import { CollabController } from "../collab/CollabUI.js";
import { EllipseSelectTool, LassoSelectTool, MagicWandTool, RectSelectTool } from "../tools/SelectionTools.js";
import { MoveSelectedTool, MoveSelectionTool } from "../tools/MoveTools.js";
import { ColorPickerTool, PanTool, ZoomTool } from "../tools/ViewTools.js";
import { GradientTool, PaintBucketTool } from "../tools/FillTools.js";
import { BrushTool, CloneStampTool, EraserTool, PencilTool, RecolorTool } from "../tools/PaintTools.js";
import { BlurTool, BurnTool, DodgeTool, HealingBrushTool, MagneticLassoTool, ObjectSelectionTool, PatchTool, RemoveTool, SharpenTool, SpotHealingTool } from "../tools/RetouchTools.js";
import { adoptTexts, noteTextHistory, storeTexts, TextTool } from "../tools/TextTool.js";
import { LineTool, ShapesTool } from "../tools/ShapeTools.js";

// Al guardar un OpenRaster, los textos editables de cada capa (como las capas de texto de GIMP).
OraHooks.beforeSave = storeTexts;
// Texto editable: el paso que convierte un texto en imagen lo dice en el historial.
HistoryHooks.changed = noteTextHistory;

const openUrl = (url) => () => window.open(url, "_blank", "noopener,noreferrer");

// El nombre del programa: «Kaint» o el propio (Configuración > Interfaz de usuario > Programa).
export function programTitle() {
    return String(Settings.get("programTitle") || "").trim().slice(0, 60) || "Kaint";
}

// El nombre en la barra de título: «Kaint v1.2.1» (sin la última cifra si es 0: «Kaint v1.2»), solo
// con el nombre de Kaint y si no se desactivó en Configuración.
function titleProgram() {
    const own = String(Settings.get("programTitle") || "").trim();
    if (own || Settings.get("titleVersion") === false)
        return programTitle();
    const version = VERSION.split(".").length >= 3 && VERSION.endsWith(".0") ? VERSION.slice(0, -2) : VERSION;
    return `Kaint v${version}`;
}

// El icono del programa (el de Kaint o el propio) en la pestaña, en la barra de título simulada y
// al añadir la página a la pantalla de inicio.
function applyProgramIcon() {
    const own = Settings.get("programIcon");
    const icon = /^data:image\//.test(own || "") ? own : null;
    const caption = document.querySelector("#caption-title .caption-icon");
    if (caption)
        caption.src = icon || "assets/kaint-32.png";
    for (const [rel, fallback] of [["icon", "assets/kaint-32.png"], ["apple-touch-icon", "assets/kaint-256.png"]])
        for (const link of document.querySelectorAll(`link[rel="${rel}"]`))
            link.href = icon || (link.sizes?.value === "64x64" ? "assets/kaint-64.png" : fallback);
}

// El título de la página y el de la barra de título simulada (como la de Kaint para el escritorio).
function setWindowTitle(text) {
    document.title = text;
    const caption = document.querySelector("#caption-title .caption-text");
    if (caption)
        caption.textContent = text;
}

// Lo que en el editor de GIF no se usa con el teclado (es del lienzo, que no se ve).
const GifBlockedActions = new Set(["copyMerged", "copySelection", "pasteImage", "growSel", "shrinkSel", "featherSel", "eraseSel", "fillSel", "invertSel",
                                   "selectAll", "deselect", "zoomIn", "zoomOut", "zoomFit", "zoomSel", "actualSize", "crop", "pixelGrid", "rulers"]);

// Las funciones de PhotoCraft (Configuración > Complementos, desactivadas por defecto) y los efectos
// que siguen complementos de BoltBait (cada uno se activa desde Explorar complementos).
function extraVisible(e) {
    if (!e.origin)
        return true;
    if (e.origin === "BoltBait")
        return (Settings.get("boltBaitEffects") || []).includes(e.id);
    return Settings.get("photocraftExtras") === true;
}

// Los iconos de la esquina de arriba a la derecha de Paint.NET 5 (como los de Kaint de escritorio):
// cada figura con un contorno blanco grueso alrededor. SVG de 20 × 20.
function pdnCornerIcon(name) {
    const halo = (shape, w = 2.8) => shape.replace(/^<(\w+)/, `<$1 fill="#fff" stroke="#fff" stroke-width="${w}" stroke-linejoin="round" stroke-linecap="round"`);
    let body = "";
    if (name === "tools") {
        const handle = '<rect x="1.4" y="8.65" width="12.2" height="2.7" rx="1.2"/>';
        const head = '<path d="M11.6 3.8H16.2V13.6H17V16.6H10.8V13.6H11.6Z"/>';
        body = `<defs><linearGradient id="w" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#e8b87c"/><stop offset="1" stop-color="#b97f45"/></linearGradient>
            <linearGradient id="s" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#c9d0d8"/><stop offset="1" stop-color="#747e8a"/></linearGradient></defs>
            <g transform="rotate(-45 10 10)">${halo(handle)}${halo(head)}
            <rect x="1.4" y="8.65" width="12.2" height="2.7" rx="1.2" fill="url(#w)" stroke="#6e4622" stroke-width=".9"/>
            <path d="M11.6 3.8H16.2V13.6H17V16.6H10.8V13.6H11.6Z" fill="url(#s)" stroke="#343b44" stroke-width=".9" stroke-linejoin="miter"/></g>`;
    } else if (name === "history") {
        const ring = "M3.61 13.71A7.6 7.6 0 1 0 5.13 5.13";
        const head = '<path d="M1.53 5.73L6.53 2.93L6.13 8.73Z"/>';
        body = `<path d="${ring}" fill="none" stroke="#fff" stroke-width="5.2"/>${halo('<circle cx="10.5" cy="10.5" r="6.4"/>', 3)}${halo(head, 3)}
            <circle cx="10.5" cy="10.5" r="6.4" fill="#fbfbfb" stroke="#3a4048" stroke-width=".9"/>
            <path d="${ring}" fill="none" stroke="#1e78d2" stroke-width="2.2"/><path d="M1.53 5.73L6.53 2.93L6.13 8.73Z" fill="#1e78d2"/>
            <path d="M10.5 10.5V6.5M10.5 10.5L13.5 12.1" stroke="#2a2f36" stroke-width="1.5" stroke-linecap="round"/>`;
    } else if (name === "layers") {
        const fills = ["#5e9bd8", "#8fbfec", "#d4e9fc"];
        for (let i = 0; i < 3; i++) {
            const y = 4.6 * (2 - i);
            const sheet = `<path d="M10 ${1.8 + y}L18.2 ${5.6 + y}L10 ${9.4 + y}L1.8 ${5.6 + y}Z"/>`;
            body += halo(sheet, 2.6) + sheet.replace("<path", `<path fill="${fills[i]}" stroke="#1f4f86" stroke-width=".9"`);
        }
    } else if (name === "colors") {
        const colors = ["#f24c3d", "#f79a2a", "#f5d32e", "#4cb84f", "#2f8ce0", "#8e5bd4"];
        const at = (deg) => `${(10 + 7.8 * Math.cos((deg * Math.PI) / 180)).toFixed(2)} ${(10 - 7.8 * Math.sin((deg * Math.PI) / 180)).toFixed(2)}`;
        body = halo('<circle cx="10" cy="10" r="7.8"/>', 3);
        colors.forEach((c, i) => {
            const a0 = 90 - 60 * i, a1 = a0 - 60;
            body += `<path d="M10 10L${at(a0)}A7.8 7.8 0 0 1 ${at(a1)}Z" fill="${c}" stroke="#fff" stroke-width=".8"/>`;
        });
        body += '<circle cx="10" cy="10" r="7.8" fill="none" stroke="#3a4048" stroke-width=".9"/><circle cx="10" cy="10" r="2.4" fill="#fff"/>';
    } else if (name === "settings") {
        const pts = [];
        for (let i = 0; i < 8; i++)
            for (const [r, da] of [[6.3, -15], [8.6, -8.5], [8.6, 8.5], [6.3, 15]]) {
                const t = ((i * 45 + da) * Math.PI) / 180;
                pts.push(`${(10 + r * Math.cos(t)).toFixed(2)},${(10 + r * Math.sin(t)).toFixed(2)}`);
            }
        const gear = `<polygon points="${pts.join(" ")}"/>`;
        body = `<defs><linearGradient id="m" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#b4bbc3"/><stop offset="1" stop-color="#6c747e"/></linearGradient></defs>
            ${halo(gear, 2.6)}${gear.replace("<polygon", '<polygon fill="url(#m)" stroke="#343b44" stroke-width=".9" stroke-linejoin="round"')}
            <circle cx="10" cy="10" r="2.9" fill="#fff" stroke="#343b44" stroke-width=".9"/>`;
    } else {
        body = `<defs><linearGradient id="b" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#4a9ce8"/><stop offset="1" stop-color="#1a5fb4"/></linearGradient></defs>
            ${halo('<circle cx="10" cy="10" r="7.8"/>')}<circle cx="10" cy="10" r="7.8" fill="url(#b)" stroke="#144580" stroke-width=".9"/>
            <text x="10" y="14.6" text-anchor="middle" font-family="Segoe UI, Arial, sans-serif" font-weight="700" font-size="13" fill="#fff">?</text>`;
    }
    return `data:image/svg+xml,${encodeURIComponent(`<svg xmlns="http://www.w3.org/2000/svg" width="20" height="20" viewBox="0 0 20 20">${body}</svg>`)}`;
}

// El zum, con hasta dos decimales cuando no es un número entero (66.67 %), como Paint.NET 5.2.
function zoomText(z) {
    const pct = z * 100;
    if (Math.abs(pct - Math.round(pct)) < 0.005)
        return `${Math.round(pct)} %`;
    return `${Number(pct.toFixed(2))} %`;
}

// El selector de archivos del sistema (showOpenFilePicker...), si se eligió en Configuración y el
// navegador lo tiene; si no, el de siempre (elegir archivo y descargar).
function nativePicker(name) {
    return Settings.get("nativeFilePicker") && typeof window[name] === "function";
}


// Si hay barra de búsqueda en 'place' (complemento Barras de búsqueda activado y su configuración).
function searchBar(place) {
    const on = (Settings.get("kaintFeatures") || []).includes("search");
    return on && (place === "searchMenus" ? Settings.get(place) === true : Settings.get(place) !== false);
}

export class App extends EventTarget {
    constructor() {
        super();
        this.docs = [];
        this.doc = null;
        this.lastEffect = null;
        this.effectValues = {};
        this.clipboard = null;
        this.view = new CanvasView(document.getElementById("view"), document.getElementById("workspace"));
        // Archivo > Editor de GIF: la otra vista de cada imagen (como en Kaint, cada una recuerda la suya).
        this.gifDocs = new Set();
        this.gifEditor = new GifEditor(this);
        document.getElementById("workspace").after(this.gifEditor.root);
        this.tools = new ToolManager(this, [
            // Las de PhotoCraft en sus sitios de la ventana Herramientas (solo con ellas activadas).
            RectSelectTool, MoveSelectedTool, LassoSelectTool, MoveSelectionTool, MagneticLassoTool, ObjectSelectionTool,
            EllipseSelectTool, ZoomTool, MagicWandTool, PanTool, PaintBucketTool, GradientTool, BrushTool, EraserTool, PencilTool,
            ColorPickerTool, CloneStampTool, RecolorTool, RemoveTool, PatchTool, HealingBrushTool, SpotHealingTool,
            BlurTool, SharpenTool, DodgeTool, BurnTool, TextTool,
            LineTool, ShapesTool,
        ]);
        this.actions = new Map();
        this.applyTheme();
        this.createActions();
        this.applyShortcuts();
        this.menuBar = new MenuBar(document.getElementById("menubar"));
        this.menuBar.searchFor = (m) => (searchBar(m.className === "effect-menu" ? "searchEffects" : "searchMenus")
            ? { placeholder: tr("Buscar…"), none: tr("Nada coincide con la búsqueda.") } : null);
        this.createMenus();
        this.createToolBar();
        this.createPanels();
        this.createCornerButtons();
        this.createImageList();
        this.createStatusBar();
        // Modo colaborativo (Archivo > Colaboración y Configuración > Colaboración).
        this.collab = new CollabController(this);
        this.toolOptions = new ToolOptions(document.getElementById("tool-options"), this);
        // Capas 3D: su barra (solo con una delante) y el puntero en el lienzo.
        this.layer3d = new Layer3DController(this);
        this.view.layer3d = this.layer3d;
        this.brushSliders = new BrushSliders(this, document.getElementById("workspace"));
        this.tools.addEventListener("changed", () => {
            this.view.tool = this.tools.current;
            this.view.updateCursor();
            this.showHint(this.tools.current.hint());
            this.view.update();
        });
        this.installKeyboard();
        this.installCaptionButtons();
        // La rueda sobre los deslizadores de los diálogos (configurable, como en Kaint).
        installRangeWheel();
        this.installClipboard();
        this.installDrop();
        // El área de trabajo y la página no se desplazan nunca (el lienzo tiene sus barras).
        for (const box of [document.getElementById("workspace"), document.getElementById("app"), document.documentElement])
            box.addEventListener("scroll", () => {
                box.scrollTop = 0;
                box.scrollLeft = 0;
            });
        this.view.addEventListener("zoom", () => this.updateZoomBox());
        this.view.addEventListener("cursor", (e) => this.updateCursorPos(e.detail));
        // Extremo borrador del lápiz: la Goma y, al soltar, la herramienta de antes.
        this.view.addEventListener("pen-eraser", (e) => {
            if (e.detail) {
                this.view.penEraser = this.tools.current.id;
                this.tools.select("eraser");
            } else {
                const back = this.view.penEraser;
                this.view.penEraser = null;
                this.tools.select(back);
            }
        });
        AppState.addEventListener("colors", () => this.updateToolIconColors());
        window.addEventListener("kaint-settings", () => this.applySettings());
        window.addEventListener("kaint-settings", (e) => {
            if (e.detail?.key === "photocraftExtras")
                this.tools.extrasChanged();
        });
        // La miniatura del cursor de Formas sigue a la forma elegida y el contorno de los pinceles,
        // a su tamaño.
        AppState.addEventListener("tools", () => {
            if (this.tools.current?.id === "shapes" || this.tools.current?.brushDiameter)
                this.view.updateCursor();
        });
        window.addEventListener("kaint-cursor", () => this.view.updateCursor());
        window.addEventListener("kaint-iconpack", () => {
            this.view.updateCursor();
            this.refreshHint();
        });
        window.addEventListener("beforeunload", (e) => {
            // (Actualizando: las imágenes ya están guardadas para la versión nueva, Updater.js.)
            if (this.updating)
                return;
            if (this.collab?.active || this.docs.some((d) => d.isModified() && !this.collab?.isGuestDocument(d))) {
                e.preventDefault();
                e.returnValue = "";
            }
        });
        this.applySettings();
        this.tools.select(Settings.get("startupTool") || Settings.get("lastTool") || "paintbrush");
        if (!this.tools.current)
            this.tools.select("paintbrush");
        AppState.currentTool = this.tools.current.id;
        this.tools.addEventListener("changed", () => {
            AppState.currentTool = this.tools.current.id;
            Settings.set("lastTool", this.tools.current.id);
        });
        // Copias de recuperación y archivos de la sesión (estos, después de restoreSession()).
        Recovery.start();
        this.sessionReady = false;
        this.addDocument(new Document(800, 600));
        updateActions();
    }

    // --- Tema y configuración --------------------------------------------------------------

    applyTheme() {
        const root = document.documentElement;
        const key = JSON.stringify([Settings.get("colorScheme"), Settings.get("customTheme"), Settings.get("canvasBorderLight"),
                                    Settings.get("canvasBorderDark"), Settings.get("titleBarColor"), Settings.get("titleBarMode"), Settings.get("win7Glass"), Settings.get("win8Color"), Settings.get("win8AeroLite"), Settings.get("macOld"),
                                    Settings.get("selectionColorLight"), Settings.get("selectionColorDark"),
                                    matchMedia("(prefers-color-scheme: dark)").matches]);
        if (this.themeKey !== key) {
            this.themeKey = key;
            applyThemeColors(root, Settings.get("colorScheme"), matchMedia("(prefers-color-scheme: dark)").matches);
            // La imagen, el GIF o el vídeo de fondo del personalizado (el lienzo se vuelve a dibujar
            // cuando está puesto: alrededor de la imagen queda transparente).
            applyBackground(document.getElementById("workspace"), Settings.get("colorScheme")).then(() => this.view?.update(), () => {});
            refreshIcons();
            this.view?.update();
        }
        if (!this.schemeWatch) {
            this.schemeWatch = matchMedia("(prefers-color-scheme: dark)");
            this.schemeWatch.addEventListener("change", () => this.applyTheme());
        }
    }

    applySettings() {
        if (this.quickSearch)
            this.quickSearch.hidden = !searchBar("searchMenuBar");
        applyProgramIcon();
        setWindowTitle(this.doc ? `${this.doc.isModified() ? "*" : ""}${this.doc.displayName()} - ${titleProgram()}` : titleProgram());
        this.applyTheme();
        applyAnimations();
        document.getElementById("workspace").classList.toggle("translucent", !!Settings.get("translucentPanels"));
        applyWindowButtons(document.documentElement);
        Object.values(this.panels || {}).forEach((p) => p.updateOverImage());
        // Ventanas como las de paint.js (Windows 10) o compactas, con el borde elegido.
        const root = document.documentElement;
        root.classList.toggle("win10", Settings.get("panelStyle") === 0);
        // Bordes redondeados de las ventanas y los diálogos (Configuración > Bordes).
        root.classList.toggle("rounded-windows", Number(Settings.get("windowCorners")) === 1);
        // Aspecto de Paint.NET: más compacto, ventanas sin borde... (solo lo visual).
        root.classList.toggle("pdn", Settings.get("uiStyle") === 1);
        // La barra de título simulada y la tira de imágenes a toda la altura de la fila de arriba
        // (con la imagen actual en el azul de Paint.NET encima de la franja).
        root.classList.toggle("fake-title", Settings.get("fakeTitleBar") !== false);
        root.classList.toggle("strip-full", Settings.get("stripFullHeight") !== false);
        // Letras de acceso de los menús: siempre subrayadas o solo con Alt.
        root.classList.toggle("mnemonics", !!Settings.get("menuMnemonics"));
        root.classList.toggle("no-history-jumps", Settings.get("historyJumpButtons") === false);
        root.style.setProperty("--window-border", `${Math.max(1, Math.min(12, Number(Settings.get("panelBorder")) || 1))}px`);
        // Fuente de la interfaz elegida en Configuración (si no, la del tema) y su tamaño en puntos.
        const family = String(Settings.get("uiFontFamily") || "").replace(/["\\]/g, "").trim();
        if (family)
            root.style.setProperty("--ui-font", `"${family}"`);
        else
            root.style.removeProperty("--ui-font");
        // (Menos de 6 puntos no se lee: el del sistema o del tema.)
        const stored = Math.max(0, Math.min(24, Number(Settings.get("uiFontSize")) || 0)), points = stored < 6 ? 0 : stored;
        if (points)
            root.style.setProperty("--ui-font-size", `${Math.round((points * 96) / 72)}px`);
        else
            root.style.removeProperty("--ui-font-size");
        this.updateToolIconColors();
        this.view.update();
        updateActions();
        // Copias de recuperación cada tantos minutos y límite de memoria del historial.
        const minutes = Math.max(0, Math.min(120, Number(Settings.get("autosaveMinutes")) || 0));
        if (this.autosaveMinutes !== minutes) {
            this.autosaveMinutes = minutes;
            clearInterval(this.autosaveTimer);
            this.autosaveTimer = minutes > 0 ? setInterval(() => this.autosave(), minutes * 60 * 1000) : null;
        }
        this.checkHistoryMemory();
        if (this.reopenLast !== !!Settings.get("reopenLast")) {
            this.reopenLast = !!Settings.get("reopenLast");
            this.rememberSession();
        }
    }

    updateToolIconColors() {
        const on = Settings.get("coloredToolIcons");
        setActiveColors(on ? AppState.primary : null, on ? AppState.secondary : null);
        // Los cursores del pincel, el cubo... llevan los colores activos.
        this.view?.updateCursor();
    }

    // --- Documentos ------------------------------------------------------------------------

    addDocument(doc) {
        // (Los textos editables que traiga el archivo: se vuelven a poder editar.)
        adoptTexts(doc);
        this.docs.push(doc);
        const forward = (type) => doc.addEventListener(type, (e) => {
            if (doc === this.doc)
                this.dispatchEvent(new CustomEvent(type, { detail: e.detail }));
            if (type === "pixels" || type === "modified")
                this.updateTab(doc);
            if (type === "history" && doc === this.doc) {
                this.syncToolWithHistory();
                clearTimeout(this.historyTimer);
                this.historyTimer = setTimeout(() => this.checkHistoryMemory(), 500);
            }
            if (type === "history" || type === "selection" || type === "active" || type === "layers" || type === "size")
                updateActions();
            if (type === "selection" || type === "size")
                this.updateStatus();
        });
        ["history", "layers", "pixels", "active", "selection", "size", "modified"].forEach(forward);
        this.setCurrent(doc);
        this.rebuildTabs();
        this.rememberSession();
    }

    // 'force': aunque sea la misma (al cerrar la última imagen, el lienzo tiene que quedar vacío).
    setCurrent(doc, force = false) {
        if (doc === this.doc && !force)
            return;
        this.tools.finishCurrent();
        this.doc = doc;
        // Al pasar a una imagen de dentro de un grupo contraído (desde la lista, Ctrl+Tab...), el grupo
        // se expande para verla. (Al contraerlo estando en ella, no: se sigue en ella sin más.)
        const g = doc?.group, i = doc ? this.docs.indexOf(doc) : -1;
        if (g?.collapsed && i > 0 && this.docs[i - 1]?.group === g)
            g.collapsed = false;
        this.view.setDocument(doc);
        this.dispatchEvent(new Event("document"));
        this.rebuildTabs();
        this.updateStatus();
        updateActions();
        setWindowTitle(doc ? `${doc.isModified() ? "*" : ""}${doc.displayName()} - ${titleProgram()}` : titleProgram());
        this.updateCentralView();
    }

    // La imagen actual se ve en el editor de GIF (no en el lienzo).
    inGifEditor() {
        return !!this.doc && this.gifDocs.has(this.doc);
    }

    // Archivo > Editor de GIF: la imagen actual pasa de una vista a otra ('on' la fuerza).
    toggleGifEditor(on = null) {
        if (!this.doc)
            return;
        this.tools.finishCurrent();
        const gif = on ?? !this.gifDocs.has(this.doc);
        if (gif)
            this.gifDocs.add(this.doc);
        else
            this.gifDocs.delete(this.doc);
        this.updateCentralView();
        updateActions();
    }

    updateCentralView() {
        if (!this.gifEditor)
            return;
        const gif = !!this.doc && this.gifDocs.has(this.doc);
        this.gifEditor.setOpenDocuments(this.docs);
        this.gifEditor.setDocument(gif ? this.doc : null);
        document.getElementById("workspace").hidden = gif;
        document.documentElement.classList.toggle("gif-editing", gif);
        this.gifEditor.show(gif);
        if (!gif)
            this.view.resized();
    }

    async closeDocument(doc, ask = true) {
        if (!doc)
            return true;
        this.tools.finishCurrent();
        // La imagen de una sesión colaborativa: cerrarla es salir de ella (el invitado no la guarda).
        const guest = this.collab?.isGuestDocument(doc);
        if (guest && !(await this.collab.leave(ask)))
            return false;
        if (ask && !guest && doc.isModified()) {
            const dlg = new TaskDialog(tr("Cambios no guardados"), "dialog-warning",
                                       tr("«%1» tiene cambios sin guardar.\n¿Qué quiere hacer?", doc.displayName()),
                                       thumbnail(doc.flattened(), 96, 96));
            const save = dlg.addChoice("document-save", tr("Guardar"), tr("Guardar la imagen y, a continuación, cerrarla."), true);
            const discard = dlg.addChoice("edit-delete", tr("No guardar"), tr("Descartar los cambios no guardados."));
            dlg.addChoice("dialog-cancel", tr("Cancelar"), tr("Volver a Kaint."));
            const answer = await dlg.exec();
            if (answer === save) {
                if (!(await this.save(doc)))
                    return false;
            } else if (answer !== discard) {
                return false;
            }
        }
        if (!guest && this.collab?.isSessionDocument(doc) && !(await this.collab.leave(ask)))
            return false;
        const i = this.docs.indexOf(doc);
        if (i < 0)
            return true;
        this.gifDocs.delete(doc);
        this.docs.splice(i, 1);
        if (doc === this.doc) {
            // (Antes se ponía this.doc = null y setCurrent(null) no hacía nada: al cerrar la última,
            // o con «Cerrar todas», el lienzo seguía mostrando la imagen cerrada.)
            this.setCurrent(this.docs[Math.min(i, this.docs.length - 1)] || null, true);
        }
        if (doc.tab) {
            doc.tab.remove();
            doc.tab = null;
        }
        this.rebuildTabs();
        this.rememberSession();
        return true;
    }

    // --- Sesión, recuperación e historial ---------------------------------------------------

    // Los archivos abiertos, para volver a abrirlos la próxima vez (como session/files en Kaint).
    rememberSession() {
        if (this.sessionReady)
            Recovery.rememberSession(Settings.get("reopenLast") ? this.docs : []);
    }

    // "Volver a abrir las imágenes de la última sesión" (MainWindow::restoreSessionOrNew): solo los
    // archivos que el navegador deja volver a abrir; si pide permiso, se pregunta antes.
    async restoreSession() {
        try {
            if (!Settings.get("reopenLast") || !window.showOpenFilePicker)
                return;
            const handles = await Recovery.lastSession();
            if (!handles.length)
                return;
            const blank = this.doc, granted = new Set(), pending = [];
            for (const h of handles) {
                try {
                    if ((await h.queryPermission({ mode: "read" })) === "granted")
                        granted.add(h);
                    else
                        pending.push(h);
                } catch {
                    // El archivo ya no está.
                }
            }
            if (pending.length) {
                const dlg = new TaskDialog(tr("Volver a abrir las imágenes"), "document-open",
                                           tr("El navegador pide permiso para volver a abrir las imágenes de la última sesión:\n%1",
                                              pending.map((h) => `• ${h.name}`).join("\n")));
                const reopen = dlg.addChoice("document-open", tr("Volver a abrir"), tr("Pide permiso al navegador para abrirlas."), true);
                dlg.addChoice("dialog-cancel", tr("Ahora no"), tr("Empezar con una imagen nueva."));
                if ((await dlg.exec()) === reopen) {
                    for (const h of pending) {
                        try {
                            if ((await h.requestPermission({ mode: "read" })) === "granted")
                                granted.add(h);
                        } catch {
                            // Sin permiso.
                        }
                    }
                }
            }
            const before = this.docs.length;
            for (const h of handles.filter((x) => granted.has(x))) {
                try {
                    await this.openFile(await h.getFile(), h);
                } catch {
                    // El archivo ya no está.
                }
            }
            if (this.docs.length > before && blank && this.docs.includes(blank) && !blank.isModified() && blank.history.index === 0)
                await this.closeDocument(blank, false);
        } finally {
            this.sessionReady = true;
            this.rememberSession();
        }
    }

    // Kaint se cerró de golpe: se ofrecen las copias de recuperación (MainWindow::offerRecovery).
    async offerRecovery() {
        const entries = await Recovery.orphaned();
        if (!entries.length)
            return;
        const dlg = new TaskDialog(tr("Recuperar imágenes"), "edit-undo",
                                   tr("Kaint no se cerró correctamente. Se pueden recuperar estas imágenes con cambios sin guardar:\n%1",
                                      entries.map((e) => `• ${e.name}`).join("\n")));
        const recover = dlg.addChoice("document-open", tr("Recuperar"), tr("Abre las imágenes tal como estaban en la última copia de recuperación."), true);
        dlg.addChoice("edit-delete", tr("Descartar"), tr("Borra las copias de recuperación."));
        if ((await dlg.exec()) === recover) {
            const blank = this.doc;
            for (const e of entries) {
                try {
                    this.addDocument(await Recovery.restore(e));
                } catch {
                    // Copia dañada.
                }
            }
            if (this.docs.length > 1 && blank && !blank.isModified() && blank.history.index === 0 && !blank.fileName)
                await this.closeDocument(blank, false);
        }
        await Recovery.discard(entries);
        this.autosave();
    }

    autosave() {
        return Recovery.save(this.docs);
    }

    // Si el historial de la imagen ocupa más de lo permitido, se descartan los pasos más antiguos
    // (MainWindow::checkHistoryMemory).
    checkHistoryMemory() {
        const mb = Math.max(0, Number(Settings.get("historyLimitMB")) || 0);
        if (!this.doc || mb <= 0)
            return;
        const dropped = this.doc.trimHistory(mb * 1024 * 1024);
        if (dropped > 0)
            this.showMessage(trn("El historial superaba %1 MB: se descartaron los %n pasos más antiguos.", dropped, mb), 8000);
    }

    // Un aviso en la barra de estado durante 'ms' milisegundos (QStatusBar::showMessage).
    showMessage(text, ms = 5000) {
        clearTimeout(this.messageTimer);
        this.statusMessage = text;
        this.refreshHint();
        this.messageTimer = setTimeout(() => {
            this.statusMessage = null;
            this.refreshHint();
        }, ms);
    }

    // Guarda todas las imágenes con cambios (las que no tienen archivo preguntan dónde).
    async saveAll() {
        for (const doc of [...this.docs])
            if (doc.isModified() && !(await this.save(doc)))
                return;
    }

    // "Guardar todos": nombre, formato y orden de todas las imágenes abiertas en un diálogo. Con el
    // acceso a archivos del navegador se elige la carpeta; si no, se descargan.
    async saveAllAs() {
        if (!this.docs.length)
            return;
        this.tools.finishCurrent();
        const formats = [...new Set(this.saveFormats().map((f) => f.ext))];
        const entries = this.docs.map((d) => {
            const format = d.fileName ? this.formatOf(d.fileName) : null;
            return {
                name: d.fileName ? baseName(d.fileName) : d.displayName(),
                ext: format ? format.ext : d.layers.length > 1 ? "ora" : "png",
                image: thumbnail(d.flattened(), 56, 56),
                saved: !!d.fileName && !d.isModified(),
            };
        });
        const chosen = await saveAllDialog(entries, formats);
        if (!chosen)
            return;
        // Todas en un ZIP o un tar.gz (una copia: las imágenes no cambian de archivo).
        if (chosen.archive) {
            const files = [], errors = [];
            document.body.classList.add("busy");
            try {
                for (const { index, name } of chosen) {
                    const doc = this.docs[index];
                    if (!doc)
                        continue;
                    const format = this.formatOf(name);
                    const options = this.saveOptions?.[format.ext] ? structuredClone(this.saveOptions[format.ext]) : defaultSaveOptions();
                    if (format.animation && !this.saveOptions?.[format.ext])
                        options.loops = doc.gifLoops ?? 0;
                    try {
                        files.push({ name, data: new Uint8Array(await (await encode(doc, format, options)).arrayBuffer()) });
                    } catch (e) {
                        errors.push(tr("«%1»: %2", name, String(e?.message || e)));
                    }
                }
                if (files.length)
                    download(await writeArchive(chosen.archive.kind, files), chosen.archive.name);
            } finally {
                document.body.classList.remove("busy");
            }
            if (errors.length)
                await message(tr("No se pudo guardar"), tr("No se pudieron guardar:\n\n%1", errors.join("\n")), "dialog-warning");
            return;
        }
        let dir = null;
        if (nativePicker("showDirectoryPicker")) {
            try {
                dir = await window.showDirectoryPicker({ id: "kaint-save-all", mode: "readwrite" });
            } catch (e) {
                if (e.name === "AbortError")
                    return;
            }
        }
        const docs = [...this.docs], errors = [];
        document.body.classList.add("busy");
        try {
            for (const { index, name } of chosen) {
                const doc = docs[index];
                if (!doc || !this.docs.includes(doc))
                    continue;
                const format = this.formatOf(name);
                const options = this.saveOptions?.[format.ext] ? structuredClone(this.saveOptions[format.ext]) : defaultSaveOptions();
                if (format.animation && !this.saveOptions?.[format.ext])
                    options.loops = doc.gifLoops ?? 0;
                try {
                    // Los formatos sin capas guardan la imagen acoplada (sin tocar sus capas).
                    const blob = await encode(doc, format, options);
                    let handle = null;
                    if (dir) {
                        handle = await dir.getFileHandle(name, { create: true });
                        const writable = await handle.createWritable();
                        await writable.write(blob);
                        await writable.close();
                    } else {
                        download(blob, name);
                    }
                    doc.fileHandle = handle;
                    doc.fileName = name;
                    doc.markSaved();
                    this.updateTab(doc, true);
                } catch (e) {
                    errors.push(tr("«%1»: %2", name, String(e?.message || e)));
                }
            }
        } finally {
            document.body.classList.remove("busy");
        }
        this.rebuildTabs();
        this.rememberSession();
        updateActions();
        if (errors.length)
            await message(tr("No se pudo guardar"), tr("No se pudieron guardar:\n\n%1", errors.join("\n")), "dialog-warning");
    }

    async closeAll() {
        for (const doc of [...this.docs])
            if (!(await this.closeDocument(doc)))
                return;
    }

    // Flecha al final de la tira (como en Kaint y Paint.NET): una franja de la altura de las
    // miniaturas que se queda pulsada mientras se ve, debajo, la lista de todas las imágenes con su
    // miniatura y su nombre, con la actual resaltada.
    createImageList() {
        const button = document.getElementById("image-list");
        button.title = tr("Imágenes abiertas");
        // Tres puntos y, debajo, la flecha celeste (como Kaint de escritorio), centrados.
        button.innerHTML = `<svg width="12" height="14" viewBox="0 0 12 14" aria-hidden="true">
            <circle cx="2.5" cy="3" r="1.1" fill="currentColor"/><circle cx="6" cy="3" r="1.1" fill="currentColor"/>
            <circle cx="9.5" cy="3" r="1.1" fill="currentColor"/>
            <polyline points="2,7 6,11 10,7" fill="none" stroke="#5cc8ff" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"/></svg>`;
        let popup = null;
        const close = () => {
            popup?.remove();
            popup = null;
            button.classList.remove("down");
            document.removeEventListener("pointerdown", outside, true);
            document.removeEventListener("keydown", keys, true);
        };
        const outside = (e) => {
            if (!popup?.contains(e.target) && !button.contains(e.target))
                close();
        };
        const choose = (doc) => {
            close();
            this.setCurrent(doc);
        };
        const keys = (e) => {
            const rows = [...popup.querySelectorAll(".row")];
            let i = rows.findIndex((r) => r.classList.contains("selected"));
            if (e.key === "Escape") {
                close();
            } else if (e.key === "ArrowDown" || e.key === "ArrowUp") {
                rows[i]?.classList.remove("selected");
                i = Math.max(0, Math.min(rows.length - 1, i + (e.key === "ArrowDown" ? 1 : -1)));
                rows[i].classList.add("selected");
                rows[i].scrollIntoView({ block: "nearest" });
            } else if (e.key === "Enter" && i >= 0) {
                choose(this.docs[i]);
            } else {
                return;
            }
            e.preventDefault();
            e.stopPropagation();
        };
        button.addEventListener("click", () => {
            if (popup) {
                close();
                return;
            }
            // En el teléfono, las imágenes abiertas en un menú (Capas ya va en la fila de los menús),
            // con el sol de los cambios sin guardar a la derecha de cada una.
            if (isPhone()) {
                const r = button.getBoundingClientRect();
                const images = this.docs.map((doc) => ({
                    text: (doc.isModified() ? "*" : "") + doc.displayName(), icon: thumbnail(doc.flattened(), 24, 18), checked: doc === this.doc,
                    badge: doc.isModified() ? el("span", { className: "unsaved-badge", title: tr("Cambios no guardados") }, [unsavedStar(14)]) : undefined,
                    run: () => this.setCurrent(doc),
                }));
                popupMenu([{ section: tr("Imágenes abiertas") }, ...images], Math.max(0, r.right - 240), r.bottom + 1, { minWidth: 220 });
                return;
            }
            popup = el("div", { className: "image-list-popup" });
            for (const doc of this.docs) {
                // Como en la tira: el sol de los cambios sin guardar arriba a la izquierda de la miniatura.
                const thumb = el("span", { className: "thumb" }, [thumbnail(doc.flattened(), 64, 48, true, true)]);
                if (doc.isModified())
                    thumb.appendChild(el("span", { className: "unsaved", title: tr("Cambios no guardados") }, [unsavedStar(12)]));
                const row = el("div", { className: "row" + (doc === this.doc ? " selected" : "") },
                               [thumb,
                                el("span", { className: "name", textContent: (doc.isModified() ? "*" : "") + doc.displayName() })]);
                row.addEventListener("click", () => choose(doc));
                row.addEventListener("pointerenter", () => {
                    popup.querySelectorAll(".row").forEach((r) => r.classList.toggle("selected", r === row));
                });
                popup.appendChild(row);
            }
            document.body.appendChild(popup);
            // Debajo de la flecha, sin salirse de la ventana.
            const r = button.getBoundingClientRect(), w = popup.offsetWidth;
            popup.style.left = `${Math.max(0, Math.min(r.left, window.innerWidth - w - 2))}px`;
            popup.style.top = `${r.bottom + 1}px`;
            popup.querySelector(".selected")?.scrollIntoView({ block: "nearest" });
            button.classList.add("down");
            document.addEventListener("pointerdown", outside, true);
            document.addEventListener("keydown", keys, true);
        });
    }

    // La tira con una pestaña por imagen. Las que ya estaban se reutilizan (con su miniatura): antes se
    // rehacían todas, con su miniatura (acoplar cada imagen), en cada cambio de imagen, y con muchas
    // imágenes abiertas cambiar de una a otra iba lento (y no se podía arrastrar una pestaña).
    rebuildTabs() {
        const strip = document.getElementById("image-strip");
        this.setupStrip(strip);
        const fresh = [];
        for (const doc of this.docs) {
            if (!doc.tab) {
                doc.tab = this.makeTab(strip, doc);
                fresh.push(doc);
            }
            doc.tab.classList.toggle("current", doc === this.doc);
        }
        const tabs = this.docs.map((d) => d.tab);
        if (tabs.length !== strip.children.length || tabs.some((t, i) => strip.children[i] !== t))
            strip.replaceChildren(...tabs);
        for (const doc of fresh)
            this.updateTab(doc, true);
        this.decorateGroups();
        strip.updateArrows();
        // La imagen actual, a la vista.
        this.doc?.tab?.scrollIntoView?.({ block: "nearest", inline: "nearest" });
        setWindowTitle(this.doc ? `${this.doc.isModified() ? "*" : ""}${this.doc.displayName()} - ${titleProgram()}` : titleProgram());
    }

    makeTab(strip, doc) {
        const tab = el("div", { className: "image-tab", title: doc.displayName() });
        const close = el("div", { className: "close", title: tr("Cerrar") });
        close.addEventListener("pointerdown", (e) => e.stopPropagation());
        close.addEventListener("click", () => this.closeDocument(doc));
        tab.addEventListener("pointerdown", (e) => {
            if (e.button === 1) {
                e.preventDefault();
                this.closeDocument(doc);
            } else if (e.button === 0) {
                // Ctrl+clic (o Mayús+clic): desde la imagen actual hasta esta, para agruparlas con el «+».
                if ((e.ctrlKey || e.metaKey || e.shiftKey) && this.doc && doc !== this.doc) {
                    e.preventDefault();
                    this.stripRange = [this.doc, doc];
                    this.decorateGroups();
                    return;
                }
                this.stripRange = null;
                this.setCurrent(doc);
                this.decorateGroups();
                // Las de un grupo contraído no se arrastran (se separarían de las suyas, ocultas).
                if (!doc.group?.collapsed)
                    this.startTabDrag(strip, tab, doc, e);
            }
        });
        tab.addEventListener("contextmenu", (e) => {
            e.preventDefault();
            popupMenu([...this.groupMenu(doc), this.actions.get("save"), this.actions.get("saveAs"), "-", this.actions.get("close"),
                       this.actions.get("closeAll")], e.clientX, e.clientY);
        });
        tab.append(close);
        return tab;
    }

    // --- Grupos de imágenes: Ctrl+clic elige desde la imagen actual hasta otra; el «+» las agrupa. Un
    // grupo lleva un nombre y el color de su borde, y se contrae a su primera imagen (un clic en su
    // nombre) para ahorrar sitio en la tira.
    groupRange() {
        const [a, b] = this.stripRange || [];
        const i = this.docs.indexOf(a), j = this.docs.indexOf(b);
        if (i < 0 || j < 0 || i === j)
            return;
        const colors = ["#e74c3c", "#f39c12", "#27ae60", "#2980b9", "#8e44ad", "#e91e63", "#16a085", "#7f8c8d"];
        this.groupCount = (this.groupCount || 0) + 1;
        const group = { name: tr("Grupo %1", this.groupCount), color: colors[(this.groupCount - 1) % colors.length], collapsed: false };
        for (let k = Math.min(i, j); k <= Math.max(i, j); k++)
            this.docs[k].group = group;
        this.stripRange = null;
        this.decorateGroups();
    }

    groupMenu(doc) {
        const range = this.stripRange && this.stripRange.includes(doc) ? [{ text: tr("Agrupar las imágenes elegidas"), icon: "list-add",
                                                                             run: () => this.groupRange() }, "-"] : [];
        const g = doc.group;
        if (!g)
            return range;
        const refresh = () => this.decorateGroups();
        return [...range,
            { text: g.collapsed ? tr("Expandir el grupo") : tr("Contraer el grupo"), run: () => { g.collapsed = !g.collapsed; refresh(); } },
            { text: tr("Cambiar el nombre del grupo…"), run: async () => {
                const name = await promptText(tr("Grupo de imágenes"), tr("Nombre del grupo:"), g.name);
                if (name?.trim()) {
                    g.name = name.trim();
                    refresh();
                }
            } },
            { text: tr("Color del borde del grupo…"), run: () => {
                const input = el("input", { type: "color", value: g.color, style: { position: "fixed", left: "-100px", top: "0" } });
                document.body.append(input);
                input.addEventListener("input", () => { g.color = input.value; refresh(); });
                input.addEventListener("change", () => input.remove());
                input.click();
            } },
            { text: tr("Quitar del grupo"), run: () => { doc.group = null; refresh(); } },
            { text: tr("Desagrupar"), run: () => { for (const d of this.docs) if (d.group === g) d.group = null; refresh(); } },
            "-"];
    }

    // Las clases y marcas de los grupos y de la selección de varias en las pestañas.
    decorateGroups() {
        const docs = this.docs;
        const count = new Map();
        for (const d of docs)
            if (d.group)
                count.set(d.group, (count.get(d.group) || 0) + 1);
        for (const d of docs)
            if (d.group && count.get(d.group) < 2)
                d.group = null;
        let range = null;
        if (this.stripRange) {
            const i = docs.indexOf(this.stripRange[0]), j = docs.indexOf(this.stripRange[1]);
            if (i >= 0 && j >= 0 && i !== j)
                range = [Math.min(i, j), Math.max(i, j)];
            else
                this.stripRange = null;
        }
        const hidden = (i) => !!docs[i].group?.collapsed && docs[i - 1]?.group === docs[i].group;
        let plusAt = -1;
        if (range) {
            const shown = [];
            for (let i = range[0]; i <= range[1]; i++)
                if (!hidden(i))
                    shown.push(i);
            plusAt = shown[Math.floor(shown.length / 2)] ?? -1;
        }
        docs.forEach((d, i) => {
            const t = d.tab;
            if (!t)
                return;
            const g = d.group;
            const prev = !!g && docs[i - 1]?.group === g, next = !!g && docs[i + 1]?.group === g;
            t.classList.toggle("grouped", !!g);
            t.classList.toggle("group-first", !!g && !prev);
            t.classList.toggle("group-last", !!g && (!next || g.collapsed));
            t.classList.toggle("group-hidden", hidden(i));
            t.classList.toggle("group-collapsed", !!g?.collapsed);
            t.classList.toggle("in-range", !!range && i >= range[0] && i <= range[1]);
            if (g)
                t.style.setProperty("--group-color", g.color);
            else
                t.style.removeProperty("--group-color");
            t.querySelector(":scope > .group-chip")?.remove();
            t.querySelector(":scope > .group-plus")?.remove();
            if (g && !prev) {
                const members = count.get(g) || 0;
                const chip = el("div", { className: "group-chip", textContent: g.collapsed ? `${g.name} (${members})` : g.name,
                                         title: g.collapsed ? tr("Expandir el grupo") : tr("Contraer el grupo") });
                chip.addEventListener("pointerdown", (e) => {
                    e.stopPropagation();
                    e.preventDefault();
                    // (Contraído con la imagen actual dentro, se sigue en ella: solo deja de verse elegida.)
                    g.collapsed = !g.collapsed;
                    this.decorateGroups();
                });
                t.append(chip);
            }
            if (i === plusAt) {
                const plus = el("div", { className: "group-plus", textContent: "+", title: tr("Agrupar las imágenes elegidas") });
                plus.addEventListener("pointerdown", (e) => {
                    e.stopPropagation();
                    e.preventDefault();
                    this.groupRange();
                });
                t.append(plus);
            }
        });
        document.getElementById("image-strip")?.updateArrows?.();
    }

    // Tamaño máximo de las miniaturas. A lo alto de toda la fila, como en Kaint de escritorio y
    // paint.rs: el recuadro es el mismo para todas y la miniatura va abajo, algo más ancha que alta.
    thumbBox() {
        const strip = document.getElementById("image-strip");
        if (!document.documentElement.classList.contains("strip-full") || !strip?.clientHeight)
            return { w: 64, h: 48 };
        const h = Math.max(48, strip.clientHeight - 10);
        return { w: Math.max(64, Math.round(h * 26 / 25)), h };
    }

    // La tira: la rueda la desplaza (suave, como arrastrándola) en vez de cambiar de imagen, una
    // flecha en cada borde indica hacia dónde quedan más imágenes (como en Paint.NET: encima de las
    // miniaturas, que se desvanecen en ese borde; un clic lleva una imagen hacia ese lado) y, al
    // cambiar de alto, las miniaturas se rehacen con el tamaño nuevo.
    setupStrip(strip) {
        if (strip.arrows)
            return;
        const row = strip.parentElement;
        if (getComputedStyle(row).position === "static")
            row.style.position = "relative";
        const arrow = (side) => {
            const a = el("div", { className: `strip-arrow ${side}` });
            const pts = side === "left" ? ["7,1 3,6 7,11", "11,1 7,6 11,11"] : ["3,1 7,6 3,11", "7,1 11,6 7,11"];
            a.innerHTML = `<svg width="14" height="12" viewBox="0 0 14 12">${pts.map((p) => `<polyline points="${p}" fill="none"
                stroke="rgba(0,0,0,.6)" stroke-width="3.2" stroke-linecap="round" stroke-linejoin="round"/>`).join("")}
                ${pts.map((p) => `<polyline points="${p}" fill="none" stroke="#fff" stroke-width="1.5" stroke-linecap="round"
                stroke-linejoin="round"/>`).join("")}</svg>`;
            a.addEventListener("pointerdown", (e) => {
                e.stopPropagation();
                e.preventDefault();
                this.scrollStripOneImage(strip, side === "right");
            });
            row.appendChild(a);
            return a;
        };
        strip.arrows = [arrow("left"), arrow("right")];
        strip.updateArrows = () => {
            const max = strip.scrollWidth - strip.clientWidth;
            const left = strip.scrollLeft > 1, right = strip.scrollLeft < max - 1;
            strip.arrows[0].classList.toggle("shown", left);
            strip.arrows[1].classList.toggle("shown", right);
            strip.classList.toggle("fade-left", left);
            strip.classList.toggle("fade-right", right);
            // Encima de la tira (son hermanas suyas: así no se desvanecen con ella).
            for (const [i, a] of strip.arrows.entries()) {
                a.style.top = `${strip.offsetTop}px`;
                a.style.height = `${strip.offsetHeight}px`;
                a.style.left = `${strip.offsetLeft + (i ? strip.clientWidth - 16 : 0)}px`;
            }
        };
        strip.addEventListener("scroll", strip.updateArrows, { passive: true });
        let target = null;
        strip.addEventListener("wheel", (e) => {
            const delta = Math.abs(e.deltaY) > Math.abs(e.deltaX) ? e.deltaY : e.deltaX;
            if (!delta || strip.scrollWidth <= strip.clientWidth)
                return;
            e.preventDefault();
            // La rueda (por líneas o pasos grandes): 180 px por paso, animado; el touchpad, tal cual.
            const px = e.deltaMode === 1 ? delta * 60 : delta;
            if (Math.abs(px) < 50) {
                target = null;
                strip.scrollLeft += px;
                return;
            }
            const max = strip.scrollWidth - strip.clientWidth;
            const from = target ?? strip.scrollLeft;
            target = Math.max(0, Math.min(max, from + Math.sign(px) * 180));
            strip.scrollTo({ left: target, behavior: "smooth" });
            clearTimeout(strip.wheelTimer);
            strip.wheelTimer = setTimeout(() => { target = null; }, 300);
        }, { passive: false });
        let height = strip.clientHeight;
        new ResizeObserver(() => {
            strip.updateArrows();
            if (strip.clientHeight === height)
                return;
            height = strip.clientHeight;
            strip.style.setProperty("--thumb-w", `${this.thumbBox().w}px`);
            for (const doc of this.docs)
                this.updateTab(doc, true);
        }).observe(strip);
        strip.style.setProperty("--thumb-w", `${this.thumbBox().w}px`);
    }

    // Una imagen hacia ese lado: la siguiente que no se ve entera queda junto a la flecha (o en el
    // borde, si es la primera o la última).
    scrollStripOneImage(strip, right) {
        const tabs = [...strip.querySelectorAll(".image-tab")];
        const box = strip.getBoundingClientRect();
        const arrowW = 16;
        let target = null;
        if (!right) {
            for (let i = tabs.length - 1; i >= 0; i--) {
                const r = tabs[i].getBoundingClientRect();
                if (r.left - box.left < arrowW - 0.5) {
                    target = i === 0 ? 0 : strip.scrollLeft + (r.left - box.left) - arrowW;
                    break;
                }
            }
        } else {
            for (let i = 0; i < tabs.length; i++) {
                const r = tabs[i].getBoundingClientRect();
                if (r.right - box.left > strip.clientWidth - arrowW + 0.5) {
                    target = strip.scrollLeft + (r.right - box.left) - (i === tabs.length - 1 ? strip.clientWidth : strip.clientWidth - arrowW);
                    break;
                }
            }
        }
        if (target === null)
            return;
        const max = strip.scrollWidth - strip.clientWidth;
        strip.scrollTo({ left: Math.max(0, Math.min(max, target)), behavior: animationsEnabled() ? "smooth" : "auto" });
    }

    // Arrastrar una miniatura (como en Paint.NET): va con el puntero y las demás se apartan con una
    // animación para dejarle sitio; al soltarla, la imagen pasa a ese lugar.
    startTabDrag(strip, tab, doc, down) {
        const startX = down.clientX;
        // Solo las que se ven (las de un grupo contraído, salvo la primera, están ocultas).
        const tabs = () => [...strip.querySelectorAll(".image-tab:not(.group-hidden)")];
        let dragging = false, from = -1, to = -1, slot = 0, grabOffset = 0, autoScroll = 0, lastX = startX;
        const place = () => {
            const list = tabs();
            const box = strip.getBoundingClientRect();
            const scrolled = strip.scrollLeft;
            // Sigue al puntero, pero como en Paint.NET no pasa de la primera ni de la última imagen ni se
            // sale de la tira (antes seguía de largo, cortada por el borde o encima de lo de al lado).
            const lo = Math.max(list[0].slotLeft, scrolled);
            const hi = Math.max(lo, Math.min(list[list.length - 1].slotLeft, scrolled + strip.clientWidth - tab.offsetWidth));
            const left = Math.min(hi, Math.max(lo, lastX - box.left + scrolled - grabOffset));
            // Dónde estaría la miniatura: el sitio cuyo centro queda más cerca del suyo.
            const center = left + tab.offsetWidth / 2;
            let best = from, bestD = Infinity;
            list.forEach((t, i) => {
                const c = t.slotLeft + t.offsetWidth / 2;
                const d = Math.abs(c - center);
                if (d < bestD) {
                    bestD = d;
                    best = i;
                }
            });
            to = best;
            list.forEach((t, i) => {
                if (t === tab)
                    return;
                let dx = 0;
                if (from < to && i > from && i <= to)
                    dx = -slot;
                else if (from > to && i >= to && i < from)
                    dx = slot;
                t.style.transform = dx ? `translateX(${dx}px)` : "";
            });
            tab.style.transform = `translateX(${left - tab.slotLeft}px)`;
        };
        const move = (e) => {
            lastX = e.clientX;
            if (!dragging) {
                if (Math.abs(e.clientX - startX) < 5)
                    return;
                dragging = true;
                const list = tabs();
                from = list.indexOf(tab);
                if (from < 0 || list.length < 2) {
                    finish();
                    return;
                }
                const box = strip.getBoundingClientRect();
                list.forEach((t) => (t.slotLeft = t.getBoundingClientRect().left - box.left + strip.scrollLeft));
                slot = list.length > 1 ? list[1].slotLeft - list[0].slotLeft : tab.offsetWidth;
                grabOffset = startX - box.left + strip.scrollLeft - tab.slotLeft;
                strip.classList.add("dragging");
                tab.classList.add("dragged");
                autoScroll = setInterval(() => {
                    // Con el puntero en un borde, la tira se desplaza sola.
                    const b = strip.getBoundingClientRect();
                    if (lastX < b.left + 32)
                        strip.scrollLeft -= 10;
                    else if (lastX > b.right - 32)
                        strip.scrollLeft += 10;
                    else
                        return;
                    place();
                }, 16);
            }
            place();
        };
        const finish = () => {
            window.removeEventListener("pointermove", move);
            window.removeEventListener("pointerup", finish);
            window.removeEventListener("pointercancel", finish);
            clearInterval(autoScroll);
            if (!dragging)
                return;
            const list = tabs();
            // Desde donde se ve cada una (FLIP): las demás ya están en su sitio nuevo; la arrastrada va
            // de donde se soltó al suyo.
            const before = new Map(list.map((t) => [t, t.getBoundingClientRect().left]));
            strip.classList.remove("dragging");
            list.forEach((t) => {
                t.style.transition = "none";
                t.style.transform = "";
            });
            if (to >= 0 && to !== from) {
                // De la lista de las que se ven a la de imágenes: delante de la del sitio o, hacia la
                // derecha, detrás (y detrás de todo su grupo si está contraído).
                const target = this.docs.find((d) => d.tab === list[to]);
                this.docs.splice(this.docs.indexOf(doc), 1);
                let at = this.docs.indexOf(target);
                if (to > from) {
                    while (target.group?.collapsed && this.docs[at + 1]?.group === target.group)
                        at++;
                    at++;
                }
                this.docs.splice(at, 0, doc);
                // Entre dos del mismo grupo, entra en él; lejos del suyo, lo deja.
                const left = this.docs[at - 1]?.group, right = this.docs[at + 1]?.group;
                if (left && left === right)
                    doc.group = left;
                else if (doc.group && doc.group !== left && doc.group !== right)
                    doc.group = null;
                strip.replaceChildren(...this.docs.map((d) => d.tab).filter(Boolean));
                this.decorateGroups();
                this.rememberSession();
            }
            for (const t of list) {
                const dx = before.get(t) - t.getBoundingClientRect().left;
                if (Math.abs(dx) < 0.5)
                    continue;
                t.style.transform = `translateX(${dx}px)`;
            }
            requestAnimationFrame(() => {
                for (const t of list) {
                    t.style.transition = "";
                    t.style.transform = "";
                }
                tab.classList.remove("dragged");
            });
        };
        window.addEventListener("pointermove", move);
        window.addEventListener("pointerup", finish);
        window.addEventListener("pointercancel", finish);
    }

    updateTab(doc, now = false) {
        const tab = doc.tab;
        if (!tab)
            return;
        const paint = () => {
            tab.querySelector(":scope > canvas")?.remove();
            tab.querySelector(".unsaved")?.remove();
            tab.querySelector(".collab-marks")?.remove();
            const box = this.thumbBox();
            tab.insertBefore(thumbnail(doc.flattened(), box.w, box.h, true, true), tab.firstChild);
            // Sesión colaborativa: pestaña amarilla, las personas en lugar de la estrella, la corona
            // (la imagen del anfitrión guardada o no) y, en los invitados, el equipo (su copia propia).
            const collab = this.collab?.tabState(doc) || { collab: false };
            tab.classList.toggle("collab", collab.collab);
            if (collab.collab) {
                const marks = [el("span", { title: tr("Imagen de la sesión colaborativa") }, [collabMark(12)]),
                               el("span", { title: collab.hostSaved ? tr("El anfitrión guardó la imagen.") : tr("El anfitrión tiene cambios sin guardar.") },
                                  [crownMark(collab.hostSaved ? 2 : 1, 12)])];
                if (collab.guest) {
                    const state = collab.copy === "current" ? 2 : collab.copy === "behind" ? 1 : 0;
                    const tips = [tr("Todavía no exportaste una copia a tu equipo."), tr("Tu copia exportada no está al día con la imagen del anfitrión."),
                                  tr("Tu copia exportada está al día con la imagen del anfitrión.")];
                    marks.push(el("span", { title: tips[state] }, [computerMark(state, 12)]));
                }
                tab.appendChild(el("div", { className: "collab-marks" }, marks));
            } else if (doc.isModified()) {
                tab.appendChild(el("div", { className: "unsaved", title: tr("Cambios no guardados") }, [unsavedStar(12)]));
            }
            tab.title = doc.displayName();
            if (doc === this.doc)
                setWindowTitle(`${doc.isModified() ? "*" : ""}${doc.displayName()} - ${titleProgram()}`);
        };
        clearTimeout(doc.tabTimer);
        now ? paint() : (doc.tabTimer = setTimeout(paint, 400));
    }

    // --- Acciones --------------------------------------------------------------------------

    // Atajos que eligió el usuario (Configuración > Atajos de teclado), sobre los de fábrica.
    applyShortcuts() {
        const saved = Settings.get("shortcuts") || {};
        for (const [id, keys] of Object.entries(saved)) {
            const a = this.actions.get(id);
            if (a)
                a.shortcuts = keys ? [keys] : [];
        }
    }

    // Cambia el atajo de una acción (vacío: ninguno); si otra lo usaba, se le quita y la devuelve.
    setShortcut(id, keys) {
        const action = this.actions.get(id);
        if (!action)
            return null;
        let taken = null;
        const saved = { ...(Settings.get("shortcuts") || {}) };
        const remember = (a) => {
            const same = a.shortcuts.length === a.defaultShortcuts.length && a.shortcuts.every((k, i) => k === a.defaultShortcuts[i]);
            if (same)
                delete saved[a.id];
            else
                saved[a.id] = a.shortcut;
        };
        if (keys)
            for (const other of this.actions.values())
                if (other !== action && other.shortcuts.includes(keys)) {
                    other.shortcuts = other.shortcuts.filter((k) => k !== keys);
                    remember(other);
                    taken = other;
                }
        action.shortcuts = keys ? (keys === action.defaultShortcut ? [...action.defaultShortcuts] : [keys]) : [];
        remember(action);
        Settings.set("shortcuts", saved);
        updateActions();
        return taken;
    }

    resetShortcuts() {
        for (const a of this.actions.values())
            a.shortcuts = [...a.defaultShortcuts];
        Settings.set("shortcuts", {});
        updateActions();
    }

    comboFromEvent(e) {
        return keyCombo(e);
    }

    action(id, text, iconName, shortcut, run, enabled = null, checked = null) {
        const a = new Action({ id, text, icon: iconName, shortcut, run, enabled, checked });
        this.actions.set(id, a);
        return a;
    }

    actionButton(id) {
        const a = this.actions.get(id);
        return toolButton(a, a.icon, 16);
    }

    // Antes de cualquier orden se aplica lo que la herramienta esté editando.
    command(fn) {
        return (...args) => {
            this.tools.finishCurrent();
            return fn(...args);
        };
    }

    createActions() {
        const has = () => !!this.doc;
        // En el editor de GIF no hay selección (el lienzo no se ve).
        const sel = () => !!this.doc && !this.inGifEditor() && !this.doc.selection.isEmpty();
        const c = (fn) => this.command(fn);
        const A = (...args) => this.action(...args);
        // Archivo
        A("new", tr("&Nuevo..."), "document-new", "Ctrl+N", c(() => this.newImage()));
        A("open", tr("&Abrir..."), "document-open", "Ctrl+O", c(() => this.open()));
        A("save", tr("&Guardar"), "document-save", "Ctrl+S", c(() => this.save(this.doc)), has);
        A("saveAs", tr("Guardar &como..."), "document-save-as", "Ctrl+Shift+S", c(() => this.save(this.doc, true)), has);
        A("saveAll", tr("Guardar &todo"), "document-save-all", "Ctrl+Alt+S", c(() => this.saveAll()), has);
        A("saveAllAs", tr("Guardar to&dos..."), "document-save-all", null, c(() => this.saveAllAs()), has);
        A("print", tr("&Imprimir..."), "document-print", "Ctrl+P", c(() => this.print()), has);
        // Editor de GIF: la imagen actual como una animación en una línea de tiempo (cada capa, un
        // fotograma), con una interfaz de editor de vídeo; se vuelve con la misma opción.
        A("gifEditor", tr("Editor de &GIF"), "media-playback-start", null, c(() => this.toggleGifEditor()), has,
          () => !!this.doc && this.gifDocs.has(this.doc));
        A("close", tr("&Cerrar"), "document-close", "Ctrl+W", () => this.closeDocument(this.doc), has);
        const collabActive = () => !!this.collab?.active;
        // Colaboración: por P2P (la predeterminada) o en la red local, cada una con su configuración.
        const collabSettingsAt = (section) => {
            this.collab.revealSection = section;
            settingsDialog(this, "collab");
        };
        A("collabHost", tr("&Hospedar la imagen actual"), "collab", null, c(() => this.collab.hostCurrent("p2p")), () => has() && !collabActive());
        A("collabJoin", tr("&Unirse con un código..."), "collab", null, () => this.collab.joinDialog("p2p"), () => !collabActive());
        A("collabSettingsP2P", tr("&Configuración P2P..."), "configure", null, () => collabSettingsAt("p2p"));
        A("collabHostLan", tr("&Hospedar la imagen actual..."), "collab", null, c(() => this.collab.hostCurrent("lan")), () => has() && !collabActive());
        A("collabJoinLan", tr("&Unirse a una sesión..."), "collab", null, () => this.collab.joinDialog("lan"), () => !collabActive());
        A("collabSettingsLan", tr("C&onfiguración LAN..."), "configure", null, () => collabSettingsAt("lan"));
        A("collabWindow", tr("&Ventana de la sesión..."), "collab", null, () => this.collab.sessionDialog(), collabActive);
        A("collabChat", tr("C&hat de la sesión..."), "collab", null, () => this.collab.toggleChat(), () => !!this.collab?.chatAvailable());
        A("collabHistory", tr("&Historial de la sesión..."), "collab", null, () => this.collab.historyDialog(), collabActive);
        A("collabLeave", tr("&Salir de la sesión"), "application-exit", null, () => this.collab.leave(true), collabActive);
        A("collabSettings", tr("&Configuración de colaboración..."), "configure", null, () => settingsDialog(this, "collab"));
        A("closeAll", tr("Cerrar t&odas"), "document-close", "Ctrl+Shift+W", () => this.closeAll(), has);
        // Edición
        A("undo", tr("&Deshacer"), "edit-undo", "Ctrl+Z", () => this.undo(),
          () => this.doc?.history.canUndo() || this.tools.current?.isBusy() || !!this.tools.current?.hasPendingStep?.());
        A("redo", tr("&Rehacer"), "edit-redo", "Ctrl+Y", () => this.redo(), () => this.doc?.history.canRedo());
        // En el editor de GIF, copiar, cortar y pegar son de fotogramas.
        A("cut", tr("Cor&tar"), "edit-cut", "Ctrl+X", c(() => (this.inGifEditor() ? this.gifEditor.cutFrames() : this.cut())),
          () => this.inGifEditor() || sel());
        A("copy", tr("&Copiar"), "edit-copy", "Ctrl+C", c(() => (this.inGifEditor() ? this.gifEditor.copyFrames() : this.copy(false))), has);
        A("copyMerged", tr("Copiar ac&oplado"), "edit-copy-merged", "Ctrl+Shift+C", c(() => this.copy(true)), has);
        A("paste", tr("&Pegar"), "edit-paste", "Ctrl+V", c(() => (this.inGifEditor() ? this.gifEditor.pasteFrames() : this.pasteFromClipboard("layer"))));
        A("pasteLayer", tr("Pegar en capa &nueva"), "edit-paste-new-layer", "Ctrl+Shift+V",
          c(() => (this.inGifEditor() ? this.gifEditor.pasteFrames() : this.pasteFromClipboard("newLayer"))), has);
        A("pasteImage", tr("Pegar en una &imagen nueva"), "edit-paste-new-image", "Ctrl+Alt+V", c(() => this.pasteFromClipboard("newImage")));
        A("copySelection", tr("Copiar &selección"), "edit-copy-selection", "Ctrl+Alt+Shift+C", c(() => this.copySelection()), sel);
        for (const [mode, text, key] of [[SelectionMode.Replace, tr("&Reemplazar"), "Ctrl+Alt+Shift+V"], [SelectionMode.Union, tr("&Sumar (unión)")],
                                         [SelectionMode.Exclude, tr("&Excluir")], [SelectionMode.Intersect, tr("&Intersecar")],
                                         [SelectionMode.Xor, tr("In&vertir («xor»)")]])
            A(`pasteSelection-${mode}`, text, `selection-${mode}`, key || null, c(() => this.pasteSelection(mode)), has);
        A("growSel", tr("A&mpliar la selección..."), "zoom-in", null, c(() => this.reshapeSelection("grow")), sel);
        A("shrinkSel", tr("&Reducir la selección..."), "zoom-out", null, c(() => this.reshapeSelection("shrink")), sel);
        A("featherSel", tr("&Difuminar la selección..."), "effect-gaussianblur", null, c(() => this.reshapeSelection("feather")), sel);
        // Crear formas propias: se dibuja la figura (con el lazo, o con el pincel y la varita mágica) y
        // su contorno queda en Formas personalizadas.
        A("selectionShape", tr("Guardar la selección como &forma..."), "shapes", null, c(() => this.saveSelectionAsShape()), sel);
        A("eraseSel", tr("&Borrar la selección"), "edit-erase-selection", "Del", c(() => this.eraseSelection()), sel);
        A("fillSel", tr("&Rellenar la selección"), "edit-fill-selection", "Backspace", c(() => this.fillSelection()), sel);
        A("invertSel", tr("&Invertir la selección"), "edit-select-invert", "Ctrl+I", c(() => this.invertSelection()), has);
        A("selectAll", tr("Seleccionar &todo"), "edit-select-all", "Ctrl+A", c(() => this.selectAll()), has);
        A("deselect", tr("&Anular la selección"), "edit-select-none", "Ctrl+D", c(() => this.deselect()), sel);
        // Ver
        A("zoomIn", tr("&Acercar"), "zoom-in", ["Ctrl++", "Ctrl+=", "Ctrl+Shift+="], () => this.view.zoomIn(), has);
        A("zoomOut", tr("A&lejar"), "zoom-out", ["Ctrl+-", "Ctrl+Shift+-"], () => this.view.zoomOut(), has);
        A("zoomFit", tr("&Zum a ventana"), "zoom-fit-best", "Ctrl+B", () => this.view.toggleZoomToWindow(), has);
        A("zoomSel", tr("Zum a &selección"), "zoom-select", "Ctrl+Shift+B", () => this.view.zoomToRect(this.doc.selection.bounds()), sel);
        A("actualSize", tr("&Tamaño real"), "zoom-original", "Ctrl+0", () => this.view.setZoom(1), has);
        // Girar la vista (solo se ve girada, como con dos dedos en el teléfono); también con Alt + rueda.
        const turn = (deg) => this.view.setRotation(Math.round(((this.view.rotation * 180) / Math.PI + deg) / 15) * 15 * (Math.PI / 180));
        A("rotateViewLeft", tr("Girar la vista a la iz&quierda"), "object-rotate-left", "Ctrl+Alt+ArrowLeft", () => turn(-15), has);
        A("rotateViewRight", tr("Girar la vista a la de&recha"), "object-rotate-right", "Ctrl+Alt+ArrowRight", () => turn(15), has);
        A("rotateViewReset", tr("Vista sin &girar"), "image-rotate-180", "Ctrl+Alt+ArrowUp", () => this.view.setRotation(0), () => has() && !!this.view.rotation);
        // Con la vista girada, la imagen suavizada o con sus píxeles nítidos (de fábrica). Se recuerda.
        A("smoothRotation", tr("Suavizar la vista &girada"), "transform-rotate", null, () => {
            Settings.set("smoothRotation", Settings.get("smoothRotation") !== true);
            this.view.update();
            updateActions();
        }, has, () => Settings.get("smoothRotation") === true);
        A("pixelGrid", tr("Cuadrícula de &píxeles"), "view-grid", "Ctrl+'", () => {
            this.view.pixelGrid = !this.view.pixelGrid;
            this.view.update();
            updateActions();
        }, has, () => this.view.pixelGrid);
        A("rulers", tr("&Reglas"), "measure", "Ctrl+Alt+R", () => {
            this.view.setRulersVisible(!this.view.rulersVisible);
            updateActions();
        }, null, () => this.view.rulersVisible);
        // Unidades de medida de las reglas y de la barra de estado.
        [tr("&Píxeles"), tr("P&ulgadas"), tr("&Centímetros")].forEach((text, u) =>
            A(`unit${u}`, text, null, null, () => this.setUnit(u), null, () => (Settings.get("unit") ?? 0) === u));
        A("fullscreen", tr("&Pantalla completa"), null, "F11", () => {
            document.fullscreenElement ? document.exitFullscreen() : document.documentElement.requestFullscreen?.();
        }, null, () => !!document.fullscreenElement);
        // Imagen
        A("crop", tr("&Recortar según la selección"), "transform-crop", "Ctrl+Shift+X", c(() => this.cropToSelection()), sel);
        A("resize", tr("Cambiar el &tamaño..."), "transform-scale", "Ctrl+R", c(() => this.resizeImage()), has);
        A("canvasSize", tr("Tamaño del &lienzo..."), "transform-crop-and-resize", "Ctrl+Shift+R", c(() => this.canvasSize()), has);
        A("reduceColors", tr("Reducir &colores..."), "effect-quantize", null, c(() => this.reduceColors()), has);
        A("flipH", tr("Voltear &horizontalmente"), "object-flip-horizontal", null, c(() => this.transformImage("flipH")), has);
        A("flipV", tr("Voltear &verticalmente"), "object-flip-vertical", null, c(() => this.transformImage("flipV")), has);
        A("rotCW", tr("Girar 90° en sentido &horario"), "object-rotate-right", "Ctrl+H", c(() => this.transformImage("cw")), has);
        A("rotCCW", tr("Girar 90° en sentido &antihorario"), "object-rotate-left", "Ctrl+G", c(() => this.transformImage("ccw")), has);
        A("rot180", tr("Girar &180°"), "image-rotate-180", "Ctrl+J", c(() => this.transformImage("180")), has);
        A("colorProfile", tr("&Perfil de colores..."), "color-profile", null, c(() => this.colorProfile()), has);
        A("animation", tr("A&nimación..."), "media-playback-start", null, c(() => this.editAnimation()), has);
        A("flatten", tr("&Acoplar"), "image-flatten", "Ctrl+Shift+F", c(() => this.flatten()), () => this.doc?.layers.length > 1);
        // Capas
        const many = () => this.doc?.layers.length > 1;
        const notTop = () => this.doc && this.doc.active < this.doc.layers.length - 1;
        const notBottom = () => this.doc && this.doc.active > 0;
        A("addLayer", tr("Agregar &nueva capa"), "layer-new", "Ctrl+Shift+N", c(() => this.addLayer()), has);
        A("deleteLayer", tr("&Eliminar la capa"), "layer-delete", "Ctrl+Shift+Del", c(() => this.deleteLayer()), many);
        A("duplicateLayer", tr("&Duplicar la capa"), "layer-duplicate", "Ctrl+Shift+D", c(() => this.duplicateLayer()), has);
        A("mergeDown", tr("&Combinar capa con la inferior"), "layer-merge-down", "Ctrl+M", c(() => this.mergeDown()), notBottom);
        A("toggleLayer", tr("Alternar &visibilidad de capa"), "layer-visible-on", "Ctrl+,", c(() => this.toggleLayerVisibility(this.doc.active)), has);
        // Alpha-Lock (como Ibis Paint, FireAlpaca o Krita): pintar solo cambia el color de lo que ya hay.
        A("alphaLock", tr("&Bloquear la transparencia"), "object-locked", null, c(() => this.toggleAlphaLock()), has,
          () => !!this.doc?.layers[this.doc.active]?.alphaLock);
        A("importLayer", tr("&Importar desde archivo..."), "layer-import", null, c(() => this.importLayer()), has);
        A("flipLayerH", tr("Voltear &horizontalmente"), "layer-flip-horizontal", null, c(() => this.transformLayer("flipH")), has);
        A("flipLayerV", tr("Voltear &verticalmente"), "layer-flip-vertical", null, c(() => this.transformLayer("flipV")), has);
        A("rotateLayer180", tr("Girar &180°"), "layer-rotate-180", null, c(() => this.transformLayer("180")), has);
        A("rotateZoom", tr("&Giro y zum..."), "layer-rotate-zoom", "Ctrl+Shift+Z", c(() => this.runEffect(findEffect("rotatezoom"), false)), has);
        A("layerTop", tr("Ir a capa &superior"), "layer-go-top", "Ctrl+Alt+PgUp", () => this.doc.setActiveIndex(this.doc.layers.length - 1), notTop);
        A("layerAbove", tr("Ir a capa de &encima"), "layer-go-up", "Alt+PgUp", () => this.doc.setActiveIndex(this.doc.active + 1), notTop);
        A("layerBelow", tr("Ir a capa de de&bajo"), "layer-go-down", "Alt+PgDown", () => this.doc.setActiveIndex(this.doc.active - 1), notBottom);
        A("layerBottom", tr("Ir a capa in&ferior"), "layer-go-bottom", "Ctrl+Alt+PgDown", () => this.doc.setActiveIndex(0), notBottom);
        A("layerToTop", tr("Enviar capa al &principio"), "layer-top", null, c(() => this.moveLayerTo(this.doc.active, this.doc.layers.length - 1)), notTop);
        A("layerUp", tr("&Subir capa"), "layer-raise", null, c(() => this.moveLayerTo(this.doc.active, this.doc.active + 1)), notTop);
        A("layerDown", tr("&Bajar capa"), "layer-lower", null, c(() => this.moveLayerTo(this.doc.active, this.doc.active - 1)), notBottom);
        A("layerToBottom", tr("Enviar capa al &final"), "layer-bottom", null, c(() => this.moveLayerTo(this.doc.active, 0)), notBottom);
        A("layerProps", tr("&Propiedades de la capa..."), "layer-properties", "F4", c(() => this.layerProperties()), has);
        // Efectos
        A("repeatEffect", tr("Repetir el último efecto"), null, "Ctrl+F", c(() => this.runEffect(this.lastEffect, true)),
          () => !!this.doc && !!this.lastEffect);
        // Ventanas, configuración y ayuda
        A("resetPanels", tr("&Restablecer la posición de las ventanas"), null, null, () => Object.values(this.panels).forEach((p) => p.reset()));
        A("translucent", tr("Ventanas &translúcidas"), null, null, () => Settings.set("translucentPanels", !Settings.get("translucentPanels")),
          null, () => Settings.get("translucentPanels"));
        A("settings", tr("&Configuración..."), "configure", "Alt+X", () => settingsDialog(this));
        // Kaint.APK: vuelve a la pantalla de bienvenida (las imágenes abiertas siguen ahí y pasan a
        // las recientes).
        A("backToMenu", tr("Volver al menú"), "application-exit", null, async () => {
            const { rememberOpen, showWelcome } = await import("./Welcome.js");
            await rememberOpen(this);
            await showWelcome(this);
        });
        A("docs", tr("&Documentación"), "help-docs", "F1", openUrl("https://www.getpaint.net/doc/latest/index.html"));
        A("website", tr("Sitio web de &Kaint"), "help-website", null, openUrl(REPOSITORY));
        A("donate", tr("&Donar"), "face-smile", null, openUrl("https://ko-fi.com/opposition"));
        A("forum", tr("&Foro"), "help-forum", null, openUrl("https://forums.getpaint.net/"));
        A("tutorials", tr("&Tutoriales"), "help-tutorials", null, openUrl("https://forums.getpaint.net/forum/20-publishing-only/"));
        A("pluginsSite", tr("&Complementos"), "plugins", null, openUrl("https://www.getpaint.net/redirect/plugins_hm.html"));
        A("feedback", tr("&Enviar comentarios o informe de errores..."), "help-feedback", null, openUrl(`${REPOSITORY}/issues`));
        A("about", tr("&Acerca de"), "help-about", null, () => aboutDialog(VERSION));
    }

    createMenus() {
        const a = (id) => this.actions.get(id);
        // Los de los complementos, con la pieza de puzle a la derecha (se quita en Configuración >
        // Complementos).
        const effectEntry = (e) => ({
            text: tr(e.name) + (e.params.length || e.configure ? "..." : ""), icon: `effect-${e.id}`, shortcut: e.shortcut || "",
            enabled: !!this.doc, run: this.command(() => this.runEffect(e, false)),
            badge: (e.pluginId || e.origin) && Settings.get("pluginMenuIcons") !== false ? "settings-plugins" : undefined,
        });
        const menuEffects = () => Effects.filter((e) => !e.hidden && extraVisible(e) && !Customization.isHidden(e.id));
        const sorted = (list) => [...list].sort((x, y) => tr(x.name).localeCompare(tr(y.name)));
        this.menuBar.setMenus([
            // En el teléfono no se ve: lo mismo está en el botón de guardar con flecha (createToolBar).
            { id: "file", title: tr("&Archivo"), entries: () => this.fileEntries() },
            { title: tr("&Edición"), entries: () => [a("undo"), a("redo"), "-", a("cut"), a("copy"), a("copyMerged"), a("paste"), a("pasteLayer"),
                                                      a("pasteImage"), "-", a("copySelection"),
                                                      { text: tr("Pegar s&elección"), icon: "edit-paste-selection", enabled: !!this.doc,
                                                        submenu: () => Object.values(SelectionMode).map((m) => a(`pasteSelection-${m}`)) },
                                                      "-", a("eraseSel"), a("fillSel"), a("invertSel"), a("selectAll"), a("deselect"), "-",
                                                      a("growSel"), a("shrinkSel"), a("featherSel"), a("selectionShape")] },
            { title: tr("&Ver"), entries: () => [a("zoomIn"), a("zoomOut"), a("zoomFit"), a("zoomSel"), a("actualSize"), "-", a("rotateViewLeft"), a("rotateViewRight"),
                                                  a("rotateViewReset"), a("smoothRotation"), "-", a("pixelGrid"), a("rulers"), "-", a("unit0"), a("unit1"), a("unit2"), "-", a("fullscreen")] },
            { title: tr("&Imagen"), entries: () => [a("crop"), a("resize"), a("canvasSize"), a("reduceColors"), "-", a("flipH"), a("flipV"), "-", a("rotCW"), a("rotCCW"),
                                                     a("rot180"), "-", a("colorProfile"), a("animation"), "-", a("flatten")] },
            { id: "layers", title: tr("&Capas"), entries: () => [a("addLayer"), a("deleteLayer"), a("duplicateLayer"), a("mergeDown"), a("toggleLayer"), a("alphaLock"), "-",
                                                    a("importLayer"), "-", a("flipLayerH"), a("flipLayerV"), a("rotateLayer180"), a("rotateZoom"), "-", a("layerTop"),
                                                    a("layerAbove"), a("layerBelow"), a("layerBottom"), "-", a("layerToTop"), a("layerUp"),
                                                    a("layerDown"), a("layerToBottom"), "-", a("layerProps")] },
            // Configuración > Personalización: efectos ocultos y movidos a otro menú o submenú.
            { title: tr("A&justes"), className: "effect-menu", entries: () => sorted(menuEffects().filter((e) => Customization.placement(e).adjustment)).map(effectEntry) },
            { title: tr("Efe&ctos"), className: "effect-menu", entries: () => {
                // Como en Kaint: "Repetir" solo después de usar un efecto y "Complementos..." solo con
                // algún complemento activado.
                const out = [];
                if (this.lastEffect)
                    out.push({ text: tr("Repetir «%1»", tr(this.lastEffect.name)), icon: `effect-${this.lastEffect.id}`, shortcut: "Ctrl+F",
                               enabled: !!this.doc, run: this.command(() => this.runEffect(this.lastEffect, true)) });
                if (Plugins.anyEffects())
                    out.push({ text: tr("&Complementos..."), icon: "plugins", run: () => settingsDialog(this, "plugins") });
                if (out.length)
                    out.push("-");
                const visible = menuEffects();
                const cats = new Map();
                for (const e of visible) {
                    const place = Customization.placement(e);
                    if (!place.adjustment && place.submenu && !cats.has(place.submenu))
                        cats.set(place.submenu, [Customization.submenuName(place.submenu), null]);
                }
                // El icono de los submenús de los complementos.
                for (const e of Effects)
                    if (e.categoryIcon && cats.has(e.categoryName) && !cats.get(e.categoryName)[1])
                        cats.get(e.categoryName)[1] = e.categoryIcon;
                for (const [key, [name, catIcon]] of [...cats].sort((x, y) => x[1][0].localeCompare(y[1][0]))) {
                    const list = visible.filter((e) => Customization.placement(e).submenu === key && !Customization.placement(e).adjustment);
                    out.push({ text: name, icon: catIcon ? el("img", { src: catIcon, width: 16, height: 16, alt: "" }) : undefined,
                               submenu: () => sorted(list).map(effectEntry) });
                }
                const root = visible.filter((e) => { const p = Customization.placement(e); return !p.adjustment && !p.submenu; });
                if (root.length)
                    out.push("-", ...sorted(root).map(effectEntry));
                return out;
            } },
        ]);
    }

    // El menú Archivo (también el del botón de guardar con flecha del teléfono).
    fileEntries() {
        const a = (id) => this.actions.get(id);
        const collab = { text: tr("C&olaboración"), icon: "collab",
                         submenu: () => [{ text: tr("&P2P (por Internet)"), icon: "collab", submenu: () => [a("collabHost"), a("collabJoin"), "-", a("collabSettingsP2P")] },
                                         { text: tr("&Red local (LAN)"), icon: "collab", submenu: () => [a("collabHostLan"), a("collabJoinLan"), "-", a("collabSettingsLan")] },
                                         "-", a("collabWindow"), a("collabChat"), a("collabHistory"), a("collabLeave"), "-", a("collabSettings")] };
        return [a("new"), a("open"), "-", a("save"), a("saveAs"), a("saveAll"), a("saveAllAs"), "-", a("gifEditor"), "-", a("print"), "-", collab, "-",
                a("close"), a("closeAll")];
    }

    createToolBar() {
        // La barra principal lleva los mismos iconos que los menús, salvo de Cortar a Anular la
        // selección, que son como los de Paint.NET 4 (como en Kaint).
        const bar = document.getElementById("main-toolbar");
        const groups = [["new", "open", "save"], ["print"], ["cut", "copy", "paste"], ["crop", "deselect"], ["undo", "redo"], ["pixelGrid", "rulers"]];
        const barIcons = { cut: "toolbar-cut", copy: "toolbar-copy", paste: "toolbar-paste", crop: "toolbar-crop", deselect: "toolbar-deselect" };
        // En el teléfono, Nuevo, Abrir, Guardar e Imprimir van juntos en un botón con menú (como el de
        // guardar con flecha), para que la barra quepa. Es el menú Archivo entero: así ese menú no
        // ocupa sitio en la fila de los menús.
        const file = el("button", { className: "tbutton phone-file", type: "button", title: tr("Archivo") },
                        [icon("document-save", 16), el("span", { className: "arrow", textContent: "▾" })]);
        file.addEventListener("click", () => {
            const r = file.getBoundingClientRect();
            popupMenu(this.fileEntries(), r.left, r.bottom + 1);
        });
        bar.appendChild(file);
        groups.forEach((group, i) => {
            if (i)
                bar.appendChild(el("span", { className: "sep" + (i === 1 ? " desktop-only" : "") }));
            for (const id of group) {
                const b = toolButton(this.actions.get(id), barIcons[id] || this.actions.get(id).icon, 16);
                b.dataset.action = id;
                bar.appendChild(b);
                // Guardar lleva una flecha con las opciones de guardado (Guardar como, Guardar todos...).
                if (id === "save") {
                    const arrow = el("button", { className: "tbutton menu-arrow desktop-only", type: "button", title: tr("Opciones de guardado") },
                                     [el("span", { className: "arrow", textContent: "▾" })]);
                    arrow.addEventListener("click", () => {
                        const r = b.getBoundingClientRect();
                        popupMenu([this.actions.get("save"), this.actions.get("saveAs"), "-", this.actions.get("saveAll"), this.actions.get("saveAllAs")],
                                  r.left, r.bottom + 1);
                    });
                    // En Kaint.APK y las pantallas táctiles (sin el modo teléfono, que ya tiene el suyo):
                    // un solo botón, sin flecha (no hacía falta: guardar ya pregunta todo lo necesario).
                    // Manteniendo el dedo encima, las demás opciones de guardado.
                    const merged = el("button", { className: "tbutton touch-save", type: "button", title: tr("Guardar") },
                                      [icon("document-save", 16)]);
                    let holdTimer = 0, held = false;
                    const saveOptions = () => {
                        const r = merged.getBoundingClientRect();
                        popupMenu([this.actions.get("save"), this.actions.get("saveAs"), "-", this.actions.get("saveAll"), this.actions.get("saveAllAs")],
                                  r.left, r.bottom + 1);
                    };
                    merged.addEventListener("pointerdown", () => {
                        held = false;
                        clearTimeout(holdTimer);
                        holdTimer = setTimeout(() => {
                            held = true;
                            saveOptions();
                        }, 550);
                    });
                    for (const type of ["pointerup", "pointercancel", "pointerleave"])
                        merged.addEventListener(type, () => clearTimeout(holdTimer));
                    merged.addEventListener("contextmenu", (e) => e.preventDefault());
                    merged.addEventListener("click", () => {
                        if (held) {
                            held = false;
                            return;
                        }
                        this.actions.get("save").trigger();
                    });
                    const sync = () => {
                        arrow.disabled = !this.actions.get("save").isEnabled();
                        merged.disabled = arrow.disabled;
                    };
                    window.addEventListener("kaint-update", sync);
                    sync();
                    bar.appendChild(arrow);
                    bar.appendChild(merged);
                }
                // En el teléfono, junto a Anular la selección, la papelera: borra la selección como
                // Supr, que el teléfono no tiene (ocupa el sitio de Reglas, que ahí no se ve).
                if (id === "deselect") {
                    const erase = toolButton(this.actions.get("eraseSel"), "edit-delete", 16);
                    erase.classList.add("phone-erase");
                    erase.dataset.action = "eraseSel";
                    bar.appendChild(erase);
                }
            }
        });
    }

    createPanels() {
        const ws = document.getElementById("workspace");
        // En el teléfono, con las ventanas en las esquinas, sacan o esconden la ventana.
        const panelAction = (id, text, iconName, key) => this.action(id, text, iconName, key, () => {
            if (this.mobile?.active) {
                this.mobile.toggle(id);
                return;
            }
            const p = this.panels[id];
            p.setVisible(!p.visible, true);
            updateActions();
        }, null, () => (this.mobile?.active ? this.mobile.isOpen(id) : this.panels[id]?.visible));
        panelAction("tools", tr("Herramientas"), "window-tools", "F5");
        panelAction("history", tr("Historial"), "window-history", "F6");
        panelAction("layers", tr("Capas"), "window-layers", "F7");
        panelAction("colors", tr("Colores"), "window-colors", "F8");
        const closed = () => updateActions();
        this.panels = {
            tools: new FloatingPanel(ws, "tools", tr("Herramientas"), toolsPanel(this), { corner: "tl", onClose: closed }),
            history: new FloatingPanel(ws, "history", tr("Historial"), historyPanel(this), { corner: "tr", size: { w: 210, h: 240 }, onClose: closed }),
            layers: new FloatingPanel(ws, "layers", tr("Capas"), layersPanel(this, ["addLayer", "deleteLayer", "duplicateLayer", "mergeDown",
                                                                                         "layerUp", "layerDown", "alphaLock", "layerProps"]),
                                      { corner: "br", size: { w: 230, h: 260 }, onClose: closed }),
            colors: new FloatingPanel(ws, "colors", tr("Colores"), colorsPanel(this), { corner: "bl", onClose: closed }),
        };
        new ResizeObserver(() => Object.values(this.panels).forEach((p) => p.reposition())).observe(ws);
        // Translucidez solo sobre la imagen: las ventanas miran si la tapan cada vez que se mueve.
        this.view.onImageRect = (rect) => {
            FloatingPanel.imageRect = rect;
            Object.values(this.panels).forEach((p) => p.updateOverImage());
        };
        this.view.addEventListener("rulers", () => Object.values(this.panels).forEach((p) => p.reposition()));
        // Teléfono: las ventanas escondidas en las esquinas o con el tamaño elegido.
        this.mobile = new MobilePanels(this, ws);
    }

    updateActionStates() {
        updateActions();
    }

    createCornerButtons() {
        const box = document.getElementById("corner-buttons");
        // Barras de búsqueda (sección Kaint de Explorar complementos): busca en todos los menús.
        this.quickSearch = quickSearchInput(this.menuBar, tr("Buscar en los menús (Ctrl+K)"), tr("Nada coincide con la búsqueda."));
        this.quickSearch.hidden = !searchBar("searchMenuBar");
        box.appendChild(this.quickSearch);
        // Con el aspecto de Paint.NET, sus iconos (el martillo, el reloj, las hojas, la rueda, el
        // engranaje y la ayuda, con el contorno blanco grueso); con el de Kaint, los de siempre (CSS).
        const pdn = (b, name) => {
            b.classList.add("pdn-icon-button");
            b.append(el("img", { className: "pdn-corner", src: pdnCornerIcon(name), alt: "", draggable: false }));
            return b;
        };
        for (const id of ["tools", "history", "layers", "colors"]) {
            const b = this.actionButton(id);
            b.dataset.action = id;
            box.appendChild(pdn(b, id));
        }
        box.appendChild(el("span", { className: "gap" }));
        box.appendChild(pdn(this.actionButton("settings"), "settings"));
        // Ayuda, como la de paint.js: documentación y web; donar, foro, tutoriales, complementos y
        // comentarios; acerca de.
        const help = pdn(el("button", { className: "tbutton", title: tr("Ayuda") }, [icon("help-contents", 16)]), "help");
        help.addEventListener("click", () => {
            const r = help.getBoundingClientRect();
            const a = (id) => this.actions.get(id);
            popupMenu([a("docs"), a("website"), "-", a("donate"), a("forum"), a("tutorials"), a("pluginsSite"), a("feedback"), "-", a("about")],
                      r.right - 260, r.bottom, { minWidth: 260 });
        });
        box.appendChild(help);
        // En el teléfono, la rueda con flecha despliega todo lo de la esquina: las ventanas,
        // Configuración y la Ayuda (los demás botones no caben).
        const more = el("button", { className: "tbutton phone-more", type: "button", title: tr("Configuración") },
                        [icon("configure", 16), el("span", { className: "arrow", textContent: "▾" })]);
        more.addEventListener("click", () => {
            const r = more.getBoundingClientRect(), a = (id) => this.actions.get(id);
            // (En Kaint.APK, también volver a la pantalla de bienvenida.)
            const menu = window.KaintAndroid ? [a("backToMenu"), "-"] : [];
            popupMenu([...menu, a("tools"), a("history"), a("layers"), a("colors"), "-", a("settings"), "-", { section: tr("Ayuda") },
                       a("docs"), a("website"), "-", a("donate"), a("forum"), a("tutorials"), a("pluginsSite"), a("feedback"), "-", a("about")],
                      Math.max(0, r.right - 250), r.bottom + 1, { minWidth: 250 });
        });
        box.prepend(more);
    }

    createStatusBar() {
        const bar = document.getElementById("status-bar");
        // Delante de la ayuda, como en paint.js, el icono de la herramienta (o el de la selección).
        this.hintIcon = el("span", { className: "hint-icon" });
        this.hintLabel = el("span", { className: "hint" });
        this.selLabel = el("span");
        this.posLabel = el("span");
        const item = (iconName, label, tip, cls = "") => el("span", { className: `item ${cls}`, title: tip }, [icon(iconName, 16), label]);
        this.zoomBox = el("input", { className: "zoom-box", type: "text", list: "zoom-presets" });
        const presets = el("datalist", { id: "zoom-presets" }, [el("option", { value: tr("Ventana") }),
                           ...[...ZoomPresets].reverse().map((z) => el("option", { value: `${Math.round(z * 100)} %` }))]);
        this.zoomBox.addEventListener("change", () => {
            const v = this.zoomBox.value.trim();
            if (v === tr("Ventana")) this.view.zoomToWindow();
            else if (parseFloat(v) > 0) this.view.setZoom(parseFloat(v) / 100);
            this.updateZoomBox();
        });
        this.zoomSlider = el("input", { type: "range", className: "zoom-slider", min: 0, max: 1000, step: 1, title: tr("Zum") });
        this.zoomSlider.addEventListener("input", () => {
            const t = Number(this.zoomSlider.value) / 1000;
            this.view.setZoom(Math.exp(Math.log(0.01) + t * (Math.log(64) - Math.log(0.01))));
        });
        // Avance de la vista previa de un efecto (como la barra de Kaint): solo mientras calcula.
        this.effectProgress = el("progress", { className: "effect-progress", max: 1, value: 0 });
        this.effectProgress.hidden = true;
        // En el editor de GIF solo su icono y su nombre (lo demás es del lienzo; ver la hoja de estilo).
        const gifStatus = el("span", { className: "gif-status" }, [icon("media-playback-start", 16), tr("Editor de GIF")]);
        bar.append(gifStatus, this.hintIcon, this.hintLabel, this.effectProgress, item("status-selection", this.selLabel, tr("Tamaño de la selección")),
                   item("status-cursor", this.posLabel, tr("Posición del cursor"), "cursor-position"), this.createUnitButton(),
                   this.zoomBox, presets, this.zoomFitButton = this.actionButton("zoomFit"), this.actionButton("zoomOut"), this.zoomSlider,
                   this.actionButton("zoomIn"));
    }

    // Unidades: botón compacto («px», «in», «cm») con menú, como en Kaint.
    createUnitButton() {
        this.unitButton = el("button", { className: "tbutton unit-button", type: "button", title: tr("Unidades de medida") });
        this.unitButton.addEventListener("click", () => {
            const r = this.unitButton.getBoundingClientRect(), a = (id) => this.actions.get(id);
            popupMenu([a("unit0"), a("unit1"), a("unit2")], r.left, r.top, { above: true });
        });
        // La unidad en la esquina de las reglas (con el estilo de Paint.NET): el mismo menú.
        document.querySelector(".ruler-corner")?.addEventListener("click", (e) => {
            const r = e.currentTarget.getBoundingClientRect(), a = (id) => this.actions.get(id);
            popupMenu([a("unit0"), a("unit1"), a("unit2")], r.left, r.bottom);
        });
        this.unitButton.textContent = unitSuffix(this.unit());
        return this.unitButton;
    }

    unit() {
        return Settings.get("unit") ?? 0;
    }

    setUnit(u) {
        Settings.set("unit", u);
        if (this.unitButton)
            this.unitButton.textContent = unitSuffix(u);
        this.view.renderRulers();
        this.updateStatus();
        updateActions();
    }

    // Fracción calculada de la vista previa (null la oculta).
    setEffectProgress(fraction) {
        if (!this.effectProgress)
            return;
        this.effectProgress.hidden = fraction === null;
        if (fraction !== null)
            this.effectProgress.value = fraction;
    }

    showHint(text) {
        this.toolHint = text;
        this.refreshHint();
    }

    // Con una herramienta de selección en reposo y algo seleccionado, como Paint.NET: posición,
    // rectángulo delimitador y área de la selección.
    refreshHint() {
        if (!this.hintLabel)
            return;
        const tool = this.tools.current, doc = this.doc;
        let iconName = tool?.icon, text = this.toolHint || "";
        if (this.statusMessage) {
            iconName = null;
            text = this.statusMessage;
        } else if (this.layer3d?.routes(tool)) {
            // Capa 3D: lo que hace el puntero con ella (girar, mover o cambiar el tamaño del modelo).
            const mode = this.layer3d.modeButton();
            iconName = mode?.dataset.icon || iconName;
            text = mode?.title || text;
        } else if (doc && tool?.highlightSelection && !tool.isBusy() && !doc.selection.isEmpty() && text === tool.hint()) {
            const u = this.unit(), ppu = pixelsPerUnit(u, doc.dpi), b = doc.selection.bounds();
            const len = (n) => `${formatLength(n, u, doc.dpi)} ${unitSuffix(u)}`;
            const area = doc.selection.area() / (ppu * ppu);
            const squares = u === 1 ? tr("pulgadas cuadradas") : u === 2 ? tr("centímetros cuadrados") : tr("píxeles cuadrados");
            text = tr("Esquina superior izquierda de la selección: %1, %2. Tamaño del rectángulo delimitador: %3 × %4. Área: %5 %6",
                      len(b.x), len(b.y), len(b.w), len(b.h),
                      area.toLocaleString(currentLanguage(), { minimumFractionDigits: u ? 2 : 0, maximumFractionDigits: u ? 2 : 0 }), squares);
            iconName = "status-selection";
        }
        if (this.hintIcon.dataset.name !== iconName) {
            this.hintIcon.dataset.name = iconName || "";
            this.hintIcon.replaceChildren(...(iconName ? [icon(iconName, 16)] : []));
        }
        this.hintLabel.textContent = text;
    }

    updateStatus() {
        if (!this.selLabel)
            return;
        this.refreshHint();
        const doc = this.doc;
        if (!doc) {
            this.selLabel.textContent = "";
            return;
        }
        const u = this.unit(), len = (n) => formatLength(n, u, doc.dpi), b = doc.selection.bounds();
        const r = b || { x: 0, y: 0, w: doc.width, h: doc.height };
        this.selLabel.textContent = `${len(r.w)} × ${len(r.h)}`;
        this.selLabel.parentElement.title = b
            ? tr("Tamaño de la selección: %1 × %2 %3 · esquina superior izquierda: %4, %5", len(b.w), len(b.h), unitSuffix(u), len(b.x), len(b.y))
            : tr("Tamaño de la imagen: %1 × %2 %3 (no hay selección)", len(doc.width), len(doc.height), unitSuffix(u));
    }

    updateCursorPos(e) {
        // Como en Paint.NET, al salir del lienzo se queda la última posición.
        if (!this.doc) {
            this.posLabel.textContent = "";
            return;
        }
        if (!e)
            return;
        const u = this.unit(), dpi = this.doc.dpi;
        this.posLabel.textContent = `${formatLength(Math.floor(e.x), u, dpi)}, ${formatLength(Math.floor(e.y), u, dpi)}`;
    }

    updateZoomBox() {
        if (document.activeElement !== this.zoomBox)
            this.zoomBox.value = zoomText(this.view.zoom);
        // Como en Paint.NET: con la imagen como la deja «Zum a ventana», la imagen enmarcada.
        const atWindow = this.view.atWindowZoom();
        if (this.zoomFitButton && this.zoomFitButton.atWindow !== atWindow) {
            this.zoomFitButton.atWindow = atWindow;
            this.zoomFitButton.replaceChildren(icon(atWindow ? "zoom-original" : "zoom-fit-best", 16));
        }
        const t = (Math.log(this.view.zoom) - Math.log(0.01)) / (Math.log(64) - Math.log(0.01));
        this.zoomSlider.value = String(Math.round(t * 1000));
        updateActions();
    }

    // --- Teclado ---------------------------------------------------------------------------

    installKeyboard() {
        document.addEventListener("keydown", (e) => {
            if (dialogOpen())
                return;
            const target = e.target;
            const typing = target.matches?.("input, select, textarea") && target.id !== "view";
            if (typing)
                return;
            // En el editor de GIF, las teclas del lienzo (herramientas, selección, zum) no hacen nada:
            // antes editaban el lienzo oculto y, al volver, quedaba una capa o un pegado de más.
            if (this.inGifEditor()) {
                const combo = keyCombo(e);
                const action = combo && [...this.actions.values()].find((a) => a.shortcuts.includes(combo));
                if (action && !GifBlockedActions.has(action.id)) {
                    e.preventDefault();
                    action.trigger();
                    updateActions();
                }
                return;
            }
            const tool = this.tools.current;
            if (!this.view.spaceDown && this.view.nudgePointer(e)) {
                e.preventDefault();
                return;
            }
            if (e.key === " " && !tool?.wantsKeyboard()) {
                if (!this.view.spaceDown) {
                    this.view.spaceDown = true;
                    this.view.updateCursor();
                }
                e.preventDefault();
                return;
            }
            if (tool?.onKeyDown(e)) {
                e.preventDefault();
                return;
            }
            const combo = keyCombo(e);
            if (!combo)
                return;
            for (const a of this.actions.values())
                if (a.shortcuts.includes(combo)) {
                    e.preventDefault();
                    a.trigger();
                    updateActions();
                    return;
                }
            // Atajos de los ajustes y efectos (Ctrl+Mayús+I, Ctrl+L...).
            const effect = Effects.find((fx) => fx.shortcut === combo && !fx.hidden && extraVisible(fx));
            if (effect && this.doc) {
                e.preventDefault();
                this.command(() => this.runEffect(effect, false))();
                return;
            }
            // Alt + letra: el menú con esa tecla de acceso.
            if (e.altKey && !e.ctrlKey && e.key.length === 1 && this.menuBar.openByMnemonic(e.key)) {
                e.preventDefault();
                return;
            }
            if (!e.ctrlKey && !e.altKey && !e.metaKey && e.key.length === 1) {
                const k = e.key.toLowerCase();
                if (k === "x") AppState.swapColors();
                else if (k === "c") AppState.setSecondaryActive(!AppState.secondaryActive);
                else if (k === "[" || k === "]") {
                    const s = AppState.tools.brushSize;
                    AppState.updateTools({ brushSize: Math.max(1, Math.min(2000, k === "]" ? Math.ceil(s * 1.1 + 0.5) : Math.floor(s / 1.1))) });
                } else if (!this.tools.selectByLetter(k)) return;
                e.preventDefault();
            }
        });
        document.addEventListener("keyup", (e) => {
            if (e.key === " " && this.view.spaceDown) {
                this.view.spaceDown = false;
                this.view.updateCursor();
            }
        });
    }

    // Los botones de la ventana en la barra de título simulada (como los de Kaint para el
    // escritorio, con el estilo del tema): maximizar pasa a pantalla completa y cerrar solo sale en
    // la aplicación instalada (una pestaña del navegador no se puede cerrar desde la página).
    installCaptionButtons() {
        // La ventana sin el foco (como la barra de título inactiva de Windows: con Aero Lite, el marco
        // pasa al gris azulado).
        const focus = () => document.documentElement.classList.toggle("window-inactive", !document.hasFocus());
        window.addEventListener("focus", focus);
        window.addEventListener("blur", focus);
        focus();
        const max = el("button", { className: "caption-button max", type: "button", title: tr("Pantalla completa") });
        max.addEventListener("click", () => {
            if (document.fullscreenElement)
                document.exitFullscreen?.();
            else
                document.documentElement.requestFullscreen?.().catch(() => {});
        });
        const close = el("button", { className: "caption-button close", type: "button", title: tr("Cerrar") });
        close.addEventListener("click", () => window.close());
        const standalone = () => matchMedia("(display-mode: standalone)").matches || matchMedia("(display-mode: window-controls-overlay)").matches;
        const sync = () => {
            max.classList.toggle("restore", !!document.fullscreenElement);
            max.title = document.fullscreenElement ? tr("Salir de la pantalla completa") : tr("Pantalla completa");
            max.hidden = !document.documentElement.requestFullscreen;
            close.hidden = !standalone();
        };
        document.addEventListener("fullscreenchange", sync);
        sync();
        document.getElementById("top-row").append(el("div", { className: "caption-buttons" }, [max, close]));
    }

    // Guarda el contorno de la selección como una forma personalizada (para dibujarla con Formas).
    async saveSelectionAsShape() {
        const sel = this.doc?.selection;
        if (!sel || sel.isEmpty())
            return;
        const name = (await promptText(tr("Guardar como forma"), tr("Nombre de la forma:"), tr("Mi forma")))?.trim();
        if (!name)
            return;
        const polygons = sel.rect
            ? [[{ x: sel.rect.x, y: sel.rect.y }, { x: sel.rect.x + sel.rect.w, y: sel.rect.y }, { x: sel.rect.x + sel.rect.w, y: sel.rect.y + sel.rect.h },
                { x: sel.rect.x, y: sel.rect.y + sel.rect.h }]]
            : maskOutline(sel.mask, sel.width, sel.height);
        if (!polygons.length)
            return;
        try {
            CustomShapes.addMarkup(name, polygonsToMarkup(polygons));
            this.showHint(tr("Forma «%1» guardada: está en la herramienta Formas, entre las personalizadas.", name));
        } catch (e) {
            await message(tr("Guardar como forma"), String(e?.message || e), "dialog-warning");
        }
    }

    // --- Historial ---------------------------------------------------------------------------

    undo() {
        const tool = this.tools.current;
        if (tool?.isBusy()) {
            tool.cancel();
            updateActions();
            return;
        }
        this.prepareHistoryJump();
        this.doc?.undo();
    }

    redo() {
        this.prepareHistoryJump();
        this.doc?.redo();
    }

    jumpHistory(index) {
        if (!this.doc)
            return;
        this.prepareHistoryJump();
        this.doc.goTo(Math.min(index, this.doc.history.steps.length - 1));
    }

    // Antes de moverse por el historial: las herramientas con pasos editables registran lo
    // pendiente (el historial decide después si se retoma); las demás aplican lo que tengan.
    prepareHistoryJump() {
        const tool = this.tools.current;
        if (tool?.recordsSteps)
            tool.beforeHistoryJump();
        else
            tool?.finish();
    }

    // Como en Kaint: al llegar a un paso que su herramienta puede retomar (formas, degradado...),
    // se activa esa herramienta para seguir editándolo.
    syncToolWithHistory() {
        const doc = this.doc;
        // Lo que llega de la sesión colaborativa no cambia de herramienta ni retoma pasos.
        if (this.syncingHistory || !doc || this.collab?.applyingRemote)
            return;
        this.syncingHistory = true;
        try {
            const top = doc.history.steps[doc.history.index];
            this.tools.current?.historyChanged?.();
            if (top?.tool && top.base && this.tools.current?.id !== top.tool) {
                this.tools.select(top.tool);
                this.tools.current?.historyChanged?.();
            }
        } finally {
            this.syncingHistory = false;
        }
    }

    // --- Archivo ---------------------------------------------------------------------------

    async newImage() {
        // Como Kaint y Paint.NET: con una imagen en el portapapeles, su tamaño (la del sistema si el
        // navegador deja verla; si no, lo último que se copió o pegó en Kaint).
        const peek = await this.peekClipboardImage();
        const clip = peek ? { w: peek.width, h: peek.height } : this.lastClipboardSize || (this.clipboard ? { w: this.clipboard.width, h: this.clipboard.height } : null);
        const size = clip || (this.doc ? { w: this.doc.width, h: this.doc.height } : { w: 800, h: 600 });
        const r = await newImageDialog(size.w, size.h, this.doc?.dpi ?? 96);
        if (!r)
            return;
        const s = AppState.secondary;
        const bg = r.background === "white" ? "#ffffff" : r.background === "secondary" ? `rgba(${s.r},${s.g},${s.b},${s.a / 255})` : null;
        this.addDocument(new Document(r.width, r.height, { background: bg, dpi: r.dpi }));
    }

    pickFiles(multiple = true) {
        return new Promise((resolve) => {
            const input = el("input", { type: "file", accept: [OpenAccept, ...ModelExtensions, ...Plugins.openExtensions()].join(","), multiple });
            input.addEventListener("change", () => resolve([...input.files]));
            input.click();
        });
    }

    async open() {
        if (nativePicker("showOpenFilePicker")) {
            try {
                const archives = [".zip", ".tar", ".gz", ".tgz"];
                const handles = await window.showOpenFilePicker({ multiple: true, types: [{ description: tr("Todos los tipos de imagen (%1)", [...OpenExtensions, ...archives, ...ModelExtensions].map((e) => `*${e}`).join(" ")),
                                                                                           accept: { "image/*": OpenExtensions, "application/zip": [".zip"], "application/x-tar": [".tar"], "application/gzip": [".gz", ".tgz"],
                                                                                                     "application/octet-stream": ModelExtensions } }] });
                const files = [];
                for (const h of handles)
                    files.push(await h.getFile());
                await this.openMany(files, handles);
                return;
            } catch (e) {
                if (e.name === "AbortError")
                    return;
            }
        }
        await this.openMany(await this.pickFiles());
    }

    // Varios archivos a la vez. Con un modelo 3D entre ellos, los demás (su .mtl, sus texturas, el
    // .bin de un .gltf...) son lo que lo acompaña y no se abren aparte.
    async openMany(files, handles = []) {
        const models = files.filter((f) => isModelFile(f.name) && !/\.mtl$/i.test(f.name));
        if (models.length) {
            const companion = companionsFrom(files);
            for (const f of models)
                await this.layer3d.openModel(f, companion);
            return;
        }
        for (let i = 0; i < files.length; ++i)
            await this.openFile(files[i], handles[i] || null);
    }

    // Un ZIP, tar o tar.gz: antes de descomprimir nada se eligen las imágenes (solo las de formatos
    // que Kaint abre) y se abren las elegidas.
    async openArchive(file) {
        let entries;
        try {
            entries = await listArchive(file);
        } catch {
            await message(tr("Abrir"), tr("No se pudo abrir «%1».", file.name));
            return;
        }
        const readable = new Set([...OpenExtensions, ...Plugins.openExtensions()].map((e) => e.toLowerCase()));
        const images = entries.filter((e) => readable.has(`.${e.name.split(".").pop().toLowerCase()}`) && !isArchive(e.name));
        if (!images.length) {
            await message(tr("Abrir «%1»", file.name), tr("«%1» no tiene imágenes que Kaint pueda abrir.", file.name));
            return;
        }
        const dlg = new Dialog(tr("Abrir «%1»", file.name), { iconName: "document-open" });
        dlg.body.append(el("p", { textContent: trn("Elige las imágenes que quieres abrir (%n compatible(s)):", images.length) }));
        const size = (n) => n >= 1048576 ? `${(n / 1048576).toFixed(1)} MB` : `${Math.max(1, Math.round(n / 1024))} KB`;
        const boxes = images.map((e) => checkbox(`${e.name}  (${size(e.size)})`, true));
        const list = el("div", { className: "archive-list" }, boxes);
        const ok = dlg.addButton(tr("Abrir"), "ok", { isDefault: true });
        dlg.addButton(tr("Cancelar"), null);
        const sync = () => (ok.disabled = !boxes.some((b) => b.input.checked));
        boxes.forEach((b) => b.input.addEventListener("change", sync));
        const all = el("button", { type: "button", textContent: tr("Todas"), onclick: () => { boxes.forEach((b) => (b.input.checked = true)); sync(); } });
        const none = el("button", { type: "button", textContent: tr("Ninguna"), onclick: () => { boxes.forEach((b) => (b.input.checked = false)); sync(); } });
        const others = entries.length - images.length;
        dlg.body.append(list, el("div", { className: "archive-pick" }, [all, none, others ? el("span", { className: "note", textContent: trn("(%n archivo(s) de otros tipos no se abren)", others) }) : ""]));
        if ((await dlg.exec()) !== "ok")
            return;
        const chosen = images.filter((_, i) => boxes[i].input.checked);
        for (const entry of chosen) {
            try {
                const data = await entry.read();
                await this.openFile(new File([data], entry.name.split("/").pop(), { type: "" }));
            } catch {
                await message(tr("Abrir"), tr("No se pudo abrir «%1».", entry.name));
            }
        }
    }

    async openFile(file, handle = null) {
        if (/\.paintjs$/i.test(file.name) || isCraftFile(file.name)) {
            await this.installPlugin(file);
            return;
        }
        if (isArchive(file.name)) {
            await this.openArchive(file);
            return;
        }
        if (isModelFile(file.name)) {
            await this.layer3d.openModel(file, companionsFrom([file]));
            return;
        }
        let doc;
        try {
            // Photoshop lo abre Kaint (con sus capas) aunque haya un complemento que también lo haga.
            const type = /\.ps[db]$/i.test(file.name) ? null : Plugins.fileTypeFor(file.name);
            doc = type ? await this.decodeWithPlugin(type, file) : await openFile(file);
        } catch (e) {
            // Los errores propios (Photoshop en CMYK, HEIC en un navegador que no lo abre...) explican qué pasó.
            const why = e instanceof Error && e.name === "Error" && e.message ? `\n${e.message}` : "";
            await message(tr("Abrir"), tr("No se pudo abrir «%1».", file.name) + why);
            return;
        }
        // Convertido al abrirlo (un PSD con grupos, de 16 bits...): una imagen nueva, con el aviso.
        if (doc.importWarning) {
            doc.markSaved();
            this.addDocument(doc);
            await message(tr("Abrir «%1»", file.name), doc.importWarning);
            return;
        }
        // GIF animado: como capas (un fotograma por capa, como hasta ahora), cada fotograma como
        // una imagen aparte, solo el primero como una imagen normal o los fotogramas que se elijan.
        if (/\.gif$/i.test(file.name) && doc.layers.length > 1) {
            let mode = Settings.get("gifOpenMode") || 0;
            if (mode === 0) {
                const ask = new TaskDialog(tr("Abrir un GIF animado"), "document-open",
                                           tr("«%1» tiene %2 fotogramas. ¿Cómo quieres abrirlo?", file.name, doc.layers.length));
                const remember = checkbox(tr("Recordar mi elección (se cambia en Configuración > Interfaz de usuario)"), false);
                ask.task.appendChild(remember);
                const layers = ask.addChoice("window-layers", tr("Como capas"),
                                             tr("Una sola imagen con un fotograma en cada capa, una encima de otra. Se vuelve a guardar como GIF animado."), true);
                const images = ask.addChoice("image-list-menu", tr("Como imágenes"),
                                             tr("Cada fotograma se abre como una imagen aparte. Al guardar como GIF se pueden elegir las imágenes que forman la animación."));
                const single = ask.addChoice("document-new", tr("Como una sola imagen"),
                                             tr("Solo el primer fotograma, como una imagen normal (sin animación)."));
                const pick = ask.addChoice("edit-select-all", tr("Elegir los fotogramas…"),
                                           tr("Elige qué fotogramas abrir y si se abren como capas o como imágenes."));
                const choice = await ask.exec();
                mode = { [layers]: 1, [images]: 2, [single]: 3, [pick]: 4 }[choice] || 0;
                if (!mode)
                    return;
                if (remember.input.checked)
                    Settings.set("gifOpenMode", mode);
            }
            // Fotogramas elegidos (todos si no se elige).
            let frames = doc.layers.map((_, i) => i);
            let asImages = mode === 2;
            if (mode === 3) {
                frames = [0];
            } else if (mode === 4) {
                const picked = await gifFramesDialog(doc, file.name);
                if (!picked)
                    return;
                frames = picked.frames;
                asImages = picked.asImages;
            }
            // Uno solo (el primero o el único elegido): una imagen normal.
            if (frames.length === 1)
                asImages = true;
            if (asImages) {
                // Cada fotograma, una imagen sin archivo ("animación (3)"); el nombre de su capa
                // conserva la duración, para volver a guardarlas como GIF eligiendo las imágenes.
                const base = baseName(file.name);
                let first = null;
                frames.forEach((i) => {
                    const layer = doc.layers[i];
                    const d = new Document(doc.width, doc.height, { name: frames.length === 1 ? base : tr("%1 (%2)", base, i + 1), background: null,
                                                                    historyName: tr("Abrir imagen"), historyIcon: "document-open", dpi: doc.dpi });
                    d.layers[0].name = layer.name;
                    d.layers[0].ctx.drawImage(layer.canvas, 0, 0);
                    d.gifLoops = doc.gifLoops;
                    d.markSaved();
                    this.addDocument(d);
                    first ??= d;
                });
                if (first)
                    this.setCurrent(first);
                return;
            }
            if (frames.length < doc.layers.length) {
                // Solo los fotogramas elegidos, como capas, y sin archivo: guardar no pisa el GIF con
                // menos fotogramas.
                doc.layers = frames.map((i) => doc.layers[i]);
                doc.active = doc.layers.length - 1;
                doc.name = baseName(file.name);
                doc.fileName = "";
                doc.markSaved();
                this.addDocument(doc);
                return;
            }
        }
        doc.fileHandle = handle;
        doc.markSaved();
        this.addDocument(doc);
    }

    // Archivo de un formato de complemento: una capa o varias, en RGBA.
    async decodeWithPlugin(type, file) {
        const r = await type.decode({ bytes: new Uint8Array(await file.arrayBuffer()), fileName: file.name });
        const w = Number(r.width), h = Number(r.height);
        if (!(w > 0 && h > 0 && w <= 32768 && h <= 32768))
            throw new Error(file.name);
        const doc = new Document(w, h, { name: baseName(file.name), background: null, historyName: tr("Abrir imagen"), historyIcon: "document-open" });
        const layers = r.layers || [{ name: tr("Fondo"), visible: true, opacity: 255, blendMode: "normal", data: r.data }];
        doc.layers = layers.slice(0, 64).map((l, i) => {
            const layer = new Layer(w, h, l.name || (i ? tr("Capa %1", i + 1) : tr("Fondo")));
            layer.ctx.putImageData(new ImageData(new Uint8ClampedArray(l.data), w, h), 0, 0);
            layer.visible = l.visible !== false;
            layer.opacity = Math.max(0, Math.min(255, Number(l.opacity ?? 255)));
            // Los nombres de paint.js ("colorBurn") en los de Kaint ("colorburn").
            const blend = String(l.blendMode || "normal").toLowerCase().replace(/[-_ ]/g, "");
            layer.blend = BlendModes.includes(blend) ? blend : "normal";
            return layer;
        });
        doc.active = Math.min(Number(r.activeLayer ?? doc.layers.length - 1), doc.layers.length - 1);
        doc.fileName = file.name;
        return doc;
    }

    async installPlugin(file) {
        try {
            const record = await Plugins.install(file);
            await message(tr("Complementos"), tr("Se instaló «%1».", record.name), "plugins");
        } catch (e) {
            await message(tr("Complementos"), e.message, "dialog-warning");
        }
    }

    // Ventana para el diálogo propio de un complemento (paintDotJs.dialogs.create).
    createPluginDialog(options) {
        const dlg = new Dialog(String(options.title || ""), { iconName: null });
        if (options.icon) {
            const img = el("img", { src: String(options.icon), width: 16, height: 16, alt: "" });
            dlg.element.querySelector(".title").prepend(img);
        }
        const form = el("form", { className: String(options.className || "") });
        form.addEventListener("submit", (e) => e.preventDefault());
        const content = el("div", { className: String(options.contentClassName || "") });
        form.appendChild(content);
        dlg.body.appendChild(form);
        dlg.buttons.remove();
        dlg.exec();
        return Object.freeze({ backdrop: dlg.backdrop, dialog: form, content, closeButton: dlg.element.querySelector(".title .close"),
                               destroy: () => dlg.close(null) });
    }

    // Valores de un efecto con su diálogo (el de Kaint o el propio del complemento); null si se cancela.
    async configureEffect(effect, preview = null) {
        if (effect.configure) {
            const doc = this.doc, layer = doc.activeLayer, sel = doc.selection;
            const source = layer.ctx.getImageData(0, 0, doc.width, doc.height).data;
            const canvas = cloneCanvas(layer.canvas);
            const values = this.effectValues[effect.id] || pluginValues(effect.params, defaultValues(effect));
            const show = async (v) => {
                if (preview)
                    return preview(v);
                if (v === null) {
                    doc.setPreview(null);
                    return;
                }
                const { rect, data } = renderEffect(doc, effect, v);
                context(canvas).putImageData(data, rect.x, rect.y);
                doc.setPreview({ layer, canvas }, rect);
            };
            try {
                return await effect.configure({
                    title: effect.dialogTitle || effect.name, icon: iconUrl(`effect-${effect.id}`), source: new Uint8ClampedArray(source),
                    width: doc.width, height: doc.height, selection: sel.mask ? new Uint8Array(sel.mask) : null,
                    selectionBounds: sel.bounds() ? { x: sel.bounds().x, y: sel.bounds().y, width: sel.bounds().w, height: sel.bounds().h }
                        : { x: 0, y: 0, width: doc.width, height: doc.height },
                    values: structuredClone(values), preview: show, showOriginal: () => show(null),
                });
            } finally {
                doc.setPreview(null);
            }
        }
        const chosen = await effectDialog(this, effect, this.effectValues[effect.id]);
        this.doc?.setPreview(null);
        if (!chosen)
            return null;
        return effect.pluginId ? pluginValues(effect.params, chosen.values) : chosen.values;
    }

    // Guarda como Kaint (MainWindow::save, saveAs y writeFile): en el archivo abierto si el
    // navegador deja escribir en él; si no, "Guardar como" con el diálogo del navegador (o el
    // nombre y el tipo, y se descarga).
    // 'ext': ese formato ya elegido (Exportar GIF del editor de GIF).
    async save(doc, saveAs = false, ext = null) {
        if (!doc)
            return false;
        this.tools.finishCurrent();
        if (!saveAs && doc.fileHandle && this.formatOf(doc.fileHandle.name))
            return this.writeFile(doc, doc.fileHandle.name, doc.fileHandle);
        // Sugerencia: el mismo nombre; si su formato no se puede escribir (o es nueva y tiene
        // capas), OpenRaster.
        let name = doc.fileName || `${tr("Sin título")}.${doc.layers.length > 1 ? "ora" : "png"}`;
        if (ext)
            name = `${baseName(name)}.${ext}`;
        if (!this.formatOf(name))
            name = `${baseName(name)}.ora`;
        // El «Guardar como» de Kaint (1.3.2, Configuración › Interfaz de usuario).
        if (Settings.get("ownSaveDialog")) {
            const { fileSaveDialog } = await import("./FileSaveDialog.js");
            const r = await fileSaveDialog(this.saveFormats(), name);
            return r ? this.writeFile(doc, r.name, r.handle) : false;
        }
        if (nativePicker("showSaveFilePicker") && !window.KaintAndroid?.saveFile) {
            const formats = this.saveFormats(), chosen = this.formatOf(name);
            try {
                const handle = await window.showSaveFilePicker({
                    suggestedName: name,
                    types: [chosen, ...formats.filter((f) => f !== chosen)].map((f) => ({
                        description: tr(f.name), accept: { [f.mime]: [`.${f.ext}`, ...(f.aliases || []).map((x) => `.${x}`)] },
                    })),
                });
                return this.writeFile(doc, handle.name, handle);
            } catch (e) {
                if (e.name === "AbortError")
                    return false;
            }
        }
        const r = await saveAsDialog(this.saveFormats(), name);
        return r ? this.writeFile(doc, r, null) : false;
    }

    saveFormats() {
        return SaveFormats;
    }

    formatOf(name) {
        return formatFor(name);
    }

    async writeFile(doc, name, handle) {
        let format = this.formatOf(name);
        if (!format.layered && !format.animation && doc.layers.length > 1) {
            // Como Paint.NET: el formato no admite capas, así que primero se acopla la imagen.
            const ask = new TaskDialog(tr("Guardar"), "document-save",
                                       tr("Para guardar en este formato de archivo primero tiene que acoplar la imagen, lo que la reducirá a una única capa."));
            const flattenChoice = ask.addChoice("image-flatten", tr("Acoplar"),
                                                tr("Se acoplará la imagen y, a continuación, se guardará. El acoplamiento queda en el historial, pero el archivo tendrá una sola capa."),
                                                true);
            const oraName = `${baseName(name)}.ora`;
            const oraChoice = ask.addChoice("document-save-as", tr("No acoplar (guardar como .ora)"), tr("Se guarda con todas sus capas en «%1».", oraName));
            ask.addChoice("dialog-cancel", tr("Cancelar"), tr("Cancelar la acción de guardado."));
            const choice = await ask.exec();
            if (choice === oraChoice) {
                name = oraName;
                format = this.formatOf(name);
                // (Del «Guardar como» de Kaint: el .ora, en la misma carpeta.)
                if (handle?.sibling) {
                    handle = handle.sibling(oraName);
                } else if (handle && nativePicker("showSaveFilePicker") && !window.KaintAndroid?.saveFile) {
                    try {
                        handle = await window.showSaveFilePicker({ suggestedName: oraName, types: [{ description: tr(format.name), accept: { [format.mime]: [".ora"] } }] });
                        name = handle.name;
                    } catch {
                        return false;
                    }
                } else {
                    handle = null;
                }
            } else if (choice === flattenChoice) {
                this.flatten(doc);
            } else {
                return false;
            }
        }
        // Las opciones de cada formato se recuerdan; el GIF abierto conserva sus repeticiones.
        let options = this.saveOptions?.[format.ext] ? structuredClone(this.saveOptions[format.ext]) : defaultSaveOptions();
        if (format.animation && !this.saveOptions?.[format.ext])
            options.loops = doc.gifLoops ?? 0;
        // El orden de la paleta de Reducir colores (si no se eligió otro al guardar).
        if (!options.paletteOrder?.length && doc.paletteOrder?.length)
            options.paletteOrder = [...doc.paletteOrder];
        let edited = null;
        if (!format.plugin && hasSaveOptions(format.ext)) {
            // GIF: los fotogramas son las capas o, con varias imágenes abiertas, las que se elijan.
            const sources = format.animation && this.docs.length > 1
                ? this.docs.map((d) => ({ name: d.displayName(), image: flattenedImage(d),
                                          delay: d.layers.length === 1 ? delayFromName(d.layers[0].name, 0) : 0 }))
                : [];
            let frames = format.animation && doc.layers.length > 1 ? animationFrames(doc, 0, true) : [];
            if (!frames.length && sources.length)
                frames = [{ ...flattenedImage(doc), delay: 0 }];
            const r = await saveConfigDialog(format, flattenedImage(doc), options, frames, { dpi: doc.dpi, icc: embeddedProfile(doc), sources });
            if (!r)
                return false;
            options = r.options;
            edited = r.frames;
            this.saveOptions = { ...(this.saveOptions || {}), [format.ext]: options };
        }
        document.body.classList.add("busy");
        try {
            const blob = await encode(doc, format, options, edited);
            if (handle) {
                const writable = await handle.createWritable();
                await writable.write(blob);
                await writable.close();
            } else {
                download(blob, name);
            }
        } catch (e) {
            await message(tr("No se pudo guardar"), tr("No se pudo guardar «%1»:\n%2", name, String(e?.message || e)), "dialog-warning");
            return false;
        } finally {
            document.body.classList.remove("busy");
        }
        // Invitado de una sesión colaborativa: solo una copia (la imagen la guarda el anfitrión).
        if (this.collab?.isGuestDocument(doc)) {
            this.showMessage(tr("Copia exportada como «%1». La imagen de la sesión la guarda el anfitrión.", name));
            this.collab.markExported(doc);
            return true;
        }
        // (Del «Guardar como» de Kaint: el archivo ya creado, el que se puede recordar.)
        doc.fileHandle = handle?.real || handle;
        doc.fileName = name;
        doc.markSaved();
        // Kaint.APK: también en las imágenes recientes de la bienvenida.
        if (window.KaintAndroid)
            import("./Welcome.js").then(({ Recents }) => Recents.remember(doc));
        // (La pestaña, sin la estrella de los cambios y con el nombre nuevo, al momento.)
        this.updateTab(doc, true);
        this.rebuildTabs();
        this.rememberSession();
        return true;
    }

    print() {
        const url = this.doc.flattened().toDataURL("image/png");
        const frame = el("iframe", { style: { position: "fixed", width: "0", height: "0", border: "0" } });
        document.body.appendChild(frame);
        frame.contentDocument.write(`<img src="${url}" style="max-width:100%" onload="window.print()">`);
        frame.contentDocument.close();
        setTimeout(() => frame.remove(), 60000);
    }

    // --- Portapapeles ------------------------------------------------------------------------

    installClipboard() {
        // Ctrl+V llega como evento "paste" (sin pedir permiso): se usa la imagen que traiga.
        document.addEventListener("paste", async (e) => {
            if (dialogOpen() || e.target.matches?.("input, textarea"))
                return;
            const item = [...(e.clipboardData?.items || [])].find((i) => i.type.startsWith("image/"));
            if (this.inGifEditor()) {
                // Ctrl+V en el editor de GIF: fotogramas (los copiados en él o la imagen que traiga).
                e.preventDefault();
                this.gifEditor.pasteFrames(item ? await createImageBitmap(item.getAsFile()) : null);
                return;
            }
            if (!item)
                return;
            e.preventDefault();
            const bitmap = await createImageBitmap(item.getAsFile());
            this.lastClipboardSize = { w: bitmap.width, h: bitmap.height };
            this.paste(bitmap, this.pendingPasteMode || "layer");
            this.pendingPasteMode = null;
        });
    }

    selectedPixels(merged) {
        const doc = this.doc, sel = doc.selection;
        const b = sel.bounds() || { x: 0, y: 0, w: doc.width, h: doc.height };
        const source = merged ? doc.flattened() : doc.activeLayer.canvas;
        const out = createCanvas(b.w, b.h), ctx = context(out);
        ctx.drawImage(source, -b.x, -b.y);
        if (!sel.isEmpty()) {
            ctx.globalCompositeOperation = "destination-in";
            ctx.drawImage(sel.clipCanvas(AppState.selectionAntialias()), -b.x, -b.y);
        }
        return out;
    }

    async copy(merged) {
        const canvas = this.selectedPixels(merged);
        this.clipboard = canvas;
        forgetCopiedFrames();
        // Como Kaint: se recuerda dónde estaba lo copiado (para pegarlo en el mismo sitio) y una
        // firma de la imagen (para saber si lo que se pega es esta copia).
        const sel = this.doc.selection;
        const b = sel.isEmpty() ? null : sel.bounds();
        this.copyOrigin = b ? { x: b.x, y: b.y } : { x: 0, y: 0 };
        this.copySignature = imageSignature(canvas);
        // La forma de lo copiado (varita mágica, lazo...), como Kaint y Paint.NET: al pegar, la
        // selección vuelve a tenerla y no es el rectángulo con lo transparente de alrededor.
        this.copyShape = b && !sel.rect ? sel.remapped(canvas.width, canvas.height, -b.x, -b.y) : null;
        this.lastClipboardSize = { w: canvas.width, h: canvas.height };
        try {
            const blob = await new Promise((r) => canvas.toBlob(r, "image/png"));
            await navigator.clipboard.write([new ClipboardItem({ "image/png": blob })]);
        } catch {
            // Sin acceso al portapapeles del sistema: queda el de Kaint.
        }
    }

    async cut() {
        await this.copy(false);
        this.eraseSelection(tr("Cortar"), "edit-cut");
    }

    // Pegar desde el menú: el portapapeles del sistema si el navegador lo deja leer; si no, el
    // de Kaint.
    async pasteFromClipboard(mode) {
        try {
            for (const item of await navigator.clipboard.read()) {
                const type = item.types.find((t) => t.startsWith("image/"));
                if (type) {
                    this.paste(await createImageBitmap(await item.getType(type)), mode);
                    return;
                }
            }
        } catch {
            // Sin permiso: se usa la copia interna.
        }
        if (this.clipboard)
            this.paste(this.clipboard, mode);
        else
            await message(tr("Pegar"), tr("No se pudo leer el portapapeles. Pega con Ctrl+V."), "dialog-warning");
    }

    async paste(image, mode) {
        if (mode === "newImage" || !this.doc) {
            const doc = new Document(image.width, image.height, { background: null, historyName: tr("Pegar en una imagen nueva"), historyIcon: "edit-paste" });
            doc.layers[0].ctx.drawImage(image, 0, 0);
            this.addDocument(doc);
            return;
        }
        const doc = this.doc;
        if (image.width > doc.width || image.height > doc.height) {
            const dlg = new TaskDialog(tr("Pegar"), "edit-paste", tr("La imagen que está pegando es más grande que el tamaño del lienzo. ¿Qué desea hacer?"));
            const expand = dlg.addChoice("transform-crop-and-resize", tr("Ampliar lienzo"), tr("Expande automáticamente el lienzo para que la imagen quepa."), true);
            const keep = dlg.addChoice("transform-crop", tr("Mantener el tamaño del lienzo"),
                                       tr("No expande el lienzo. Tendrá que mover la imagen para asegurarse de que la parte que desea se encuentra en los límites del lienzo."));
            dlg.addChoice("dialog-cancel", tr("Cancelar"), tr("Cancela la acción de pegado."));
            const answer = await dlg.exec();
            if (answer === expand)
                this.resizeCanvas(Math.max(doc.width, image.width), Math.max(doc.height, image.height), [0, 0], tr("Ampliar lienzo"));
            else if (answer !== keep)
                return;
        }
        if (mode === "newLayer")
            this.addLayer();
        const { x, y } = this.pastePosition(image);
        // La forma de lo copiado en Kaint; si viene de fuera con transparencia alrededor, la de lo
        // que tiene píxeles, mezclado con lo de debajo (si no, lo transparente dejaba un hueco).
        const ours = !!this.copySignature && imageSignature(image) === this.copySignature;
        let shape = null, blend = false;
        if (ours && this.copyShape?.width === image.width && this.copyShape?.height === image.height)
            shape = this.copyShape.remapped(doc.width, doc.height, x, y);
        else if (!ours) {
            shape = this.shapeFromAlpha(image, x, y);
            blend = !!shape;
        }
        this.tools.select("moveselectedpixels");
        this.tools.current.startFloating(image, x, y, tr("Pegar"), shape, blend);
    }

    // Lo que tiene píxeles de una imagen pegada en (x, y), si alrededor es transparente; null si es
    // opaca entera.
    shapeFromAlpha(image, x, y) {
        const doc = this.doc, c = createCanvas(image.width, image.height), g = context(c);
        g.drawImage(image, 0, 0);
        const data = g.getImageData(0, 0, c.width, c.height).data;
        const mask = new Uint8Array(doc.width * doc.height);
        let clear = false, any = false;
        for (let yy = 0; yy < c.height; ++yy) {
            const ty = y + yy;
            for (let xx = 0; xx < c.width; ++xx) {
                const has = data[(yy * c.width + xx) * 4 + 3] !== 0;
                any ||= has;
                clear ||= !has;
                const tx = x + xx;
                if (has && tx >= 0 && ty >= 0 && tx < doc.width && ty < doc.height)
                    mask[ty * doc.width + tx] = 255;
            }
        }
        return clear && any ? Selection.fromMask(doc.width, doc.height, mask) : null;
    }

    // Como MainWindow::pastePosition de Kaint: donde se copió, si lo que se pega es esa copia y ese
    // sitio se ve entero; si no, el sitio visible más cercano (o la esquina de lo visible para lo que
    // viene de fuera), con Mover píxeles.
    pastePosition(image) {
        const doc = this.doc, v = this.view.viewSize();
        const a = this.view.viewToImage(0, 0), b = this.view.viewToImage(v.w, v.h);
        const vis = { x: Math.max(0, Math.ceil(a.x)), y: Math.max(0, Math.ceil(a.y)) };
        vis.w = Math.max(0, Math.min(doc.width, Math.floor(b.x)) - vis.x);
        vis.h = Math.max(0, Math.min(doc.height, Math.floor(b.y)) - vis.y);
        const ours = this.copySignature && this.copyOrigin && imageSignature(image) === this.copySignature;
        let x = ours ? this.copyOrigin.x : vis.x, y = ours ? this.copyOrigin.y : vis.y;
        const fit = (p, size, lo, length) => (size >= length ? lo : Math.max(lo, Math.min(lo + length - size, p)));
        if (vis.w > 0 && vis.h > 0 && !(x >= vis.x && y >= vis.y && x + image.width <= vis.x + vis.w && y + image.height <= vis.y + vis.h)) {
            x = fit(x, image.width, vis.x, vis.w);
            y = fit(y, image.height, vis.y, vis.h);
        }
        return { x: Math.max(0, Math.min(doc.width - image.width, x)), y: Math.max(0, Math.min(doc.height - image.height, y)) };
    }

    // La imagen del portapapeles del sistema, si el navegador ya deja leerlo sin preguntar.
    async peekClipboardImage() {
        try {
            const permission = await navigator.permissions?.query({ name: "clipboard-read" });
            if (permission?.state !== "granted")
                return null;
            for (const item of await navigator.clipboard.read()) {
                const type = item.types.find((t) => t.startsWith("image/"));
                if (type)
                    return await createImageBitmap(await item.getType(type));
            }
        } catch {
            // Sin acceso: se usa lo último que se copió o pegó en Kaint.
        }
        return null;
    }

    // --- Selección ---------------------------------------------------------------------------

    eraseSelection(name = tr("Borrar la selección"), iconName = "edit-erase-selection") {
        const doc = this.doc, layer = doc.activeLayer, sel = doc.selection;
        const r = sel.bounds() || doc.rect;
        const before = layer.ctx.getImageData(r.x, r.y, r.w, r.h);
        const selBefore = doc.selection;
        layer.ctx.save();
        layer.ctx.globalCompositeOperation = "destination-out";
        layer.ctx.drawImage(sel.clipCanvas(AppState.selectionAntialias()), 0, 0);
        layer.ctx.restore();
        const after = layer.ctx.getImageData(r.x, r.y, r.w, r.h);
        // Alpha-Lock: borrar no cambia el alfa, así que con la transparencia bloqueada no borra nada
        // (antes borraba igual).
        if (layer.alphaLock)
            after.data.set(before.data);
        const none = Selection.none(doc.width, doc.height);
        const apply = (data, s) => {
            layer.ctx.putImageData(data, r.x, r.y);
            doc.setSelection(s);
            doc.pixelsChanged(layer, r);
        };
        apply(after, none);
        doc.push({ name, icon: iconName, bytes: before.data.length + after.data.length, undo: () => apply(before, selBefore), redo: () => apply(after, none) });
    }

    fillSelection() {
        const doc = this.doc, layer = doc.activeLayer, sel = doc.selection, r = sel.bounds();
        const before = layer.ctx.getImageData(r.x, r.y, r.w, r.h);
        const fill = createCanvas(doc.width, doc.height), f = context(fill), c = AppState.primary;
        f.fillStyle = `rgba(${c.r},${c.g},${c.b},${c.a / 255})`;
        f.fillRect(r.x, r.y, r.w, r.h);
        f.globalCompositeOperation = "destination-in";
        f.drawImage(sel.clipCanvas(AppState.selectionAntialias()), 0, 0);
        layer.ctx.drawImage(fill, 0, 0);
        doc.pixelsChanged(layer, r);
        doc.pushPixels(layer, r, before, tr("Rellenar la selección"), "edit-fill-selection");
    }

    // Copiar y pegar la forma de la selección (como texto JSON, el formato de Paint.NET).
    async copySelection() {
        const json = this.doc.selection.toJson();
        this.selectionClipboard = json;
        try {
            await navigator.clipboard.writeText(json);
        } catch {
            // Sin acceso al portapapeles del sistema: queda la copia de Kaint.
        }
    }

    async pasteSelection(mode) {
        const doc = this.doc;
        let text = null;
        try {
            text = await navigator.clipboard.readText();
        } catch {
            // Sin permiso: la copia de Kaint.
        }
        const pasted = (text && Selection.fromJson(text, doc.width, doc.height))
            || (this.selectionClipboard && Selection.fromJson(this.selectionClipboard, doc.width, doc.height));
        if (!pasted) {
            await message(tr("Pegar selección"), tr("El portapapeles no contiene una selección (copiada con «Copiar la selección»)."), "edit-paste-selection");
            return;
        }
        const before = doc.selection;
        doc.setSelection(mode === SelectionMode.Replace ? pasted : before.combined(pasted, mode));
        doc.pushSelection(before, tr("Pegar selección"), "edit-paste");
    }

    // Ampliar, reducir o difuminar el borde de la selección tantos píxeles.
    async reshapeSelection(kind) {
        const doc = this.doc;
        if (doc.selection.isEmpty())
            return;
        const text = kind === "grow" ? tr("Ampliar la selección") : kind === "shrink" ? tr("Reducir la selección") : tr("Difuminar la selección");
        const radius = await promptNumber(text, tr("Radio (píxeles):"), 4, 1, 1000);
        if (radius === null)
            return;
        const before = doc.selection;
        doc.setSelection(kind === "grow" ? before.grown(radius) : kind === "shrink" ? before.grown(-radius) : before.feathered(radius));
        doc.pushSelection(before, text, "edit-select");
    }

    invertSelection() {
        const before = this.doc.selection;
        this.doc.setSelection(before.inverted());
        this.doc.pushSelection(before, tr("Invertir la selección"), "edit-select-invert");
    }

    selectAll() {
        const doc = this.doc, before = doc.selection;
        doc.setSelection(Selection.rect(doc.width, doc.height, 0, 0, doc.width, doc.height));
        doc.pushSelection(before, tr("Seleccionar todo"), "edit-select-all");
    }

    deselect() {
        const doc = this.doc, before = doc.selection;
        doc.setSelection(Selection.none(doc.width, doc.height));
        doc.pushSelection(before, tr("Anular la selección"), "edit-select-none");
    }

    // --- Imagen ------------------------------------------------------------------------------

    cropToSelection() {
        const doc = this.doc, b = doc.selection.bounds(), before = doc.snapshot();
        for (const layer of doc.layers) {
            const c = createCanvas(b.w, b.h), ctx = context(c);
            ctx.drawImage(layer.canvas, -b.x, -b.y);
            if (!doc.selection.rect) {
                ctx.globalCompositeOperation = "destination-in";
                ctx.drawImage(doc.selection.clipCanvas(AppState.selectionAntialias()), -b.x, -b.y);
            }
            layer.replaceCanvas(c);
        }
        doc.width = b.w;
        doc.height = b.h;
        doc.selection = Selection.none(b.w, b.h);
        doc.emit("size");
        doc.emit("selection");
        doc.layersChanged();
        doc.pushSnapshot(before, tr("Recortar según la selección"), "transform-crop");
        this.view.zoomToWindow();
    }

    async resizeImage() {
        const doc = this.doc, r = await resizeDialog(doc.width, doc.height, doc.dpi);
        if (!r || (r.width === doc.width && r.height === doc.height && Math.abs(r.dpi - doc.dpi) < 1e-9))
            return;
        const before = doc.snapshot();
        // Con el mismo tamaño solo cambia la resolución (como Kaint).
        if (r.width !== doc.width || r.height !== doc.height) {
            document.body.classList.add("busy");
            await new Promise((resolve) => setTimeout(resolve, 0));
            for (const layer of doc.layers) {
                const c = createCanvas(r.width, r.height);
                context(c).putImageData(scaleImage(layer.ctx.getImageData(0, 0, doc.width, doc.height), r.width, r.height, r.method, r.gamma), 0, 0);
                layer.replaceCanvas(c);
            }
            document.body.classList.remove("busy");
        }
        doc.dpi = r.dpi;
        doc.width = r.width;
        doc.height = r.height;
        doc.selection = Selection.none(r.width, r.height);
        doc.emit("size");
        doc.emit("selection");
        doc.layersChanged();
        doc.pushSnapshot(before, tr("Cambiar el tamaño"), "transform-scale");
        this.view.zoomToWindow();
    }

    async canvasSize() {
        const doc = this.doc, r = await canvasSizeDialog(doc.width, doc.height, doc.dpi);
        if (r && (r.width !== doc.width || r.height !== doc.height || Math.abs(r.dpi - doc.dpi) > 1e-9))
            // En el editor de GIF cada capa es un fotograma: lo nuevo, transparente en todos.
            this.resizeCanvas(r.width, r.height, r.anchor, tr("Tamaño del lienzo"), r.dpi,
                              r.fill === 0 || this.inGifEditor() ? null : r.fill === 1 ? AppState.primary : AppState.secondary);
    }

    // El lienzo de otro tamaño; anchor [0..2, 0..2] dice dónde queda la imagen. Lo nuevo de la capa
    // de abajo, con 'background' (null: transparente; sin darlo, el color secundario, como en
    // Paint.NET); las demás capas, transparentes.
    resizeCanvas(width, height, anchor, name, dpi = this.doc.dpi, background = AppState.secondary) {
        const doc = this.doc, before = doc.snapshot();
        const offset = (n, old, a) => (a === 0 ? 0 : a === 2 ? n - old : Math.trunc((n - old) / 2));
        const dx = offset(width, doc.width, anchor[0]), dy = offset(height, doc.height, anchor[1]);
        doc.dpi = dpi;
        doc.layers.forEach((layer, i) => {
            const c = createCanvas(width, height), ctx = context(c);
            if (i === 0 && background) {
                const s = background;
                ctx.fillStyle = `rgba(${s.r},${s.g},${s.b},${s.a / 255})`;
                ctx.fillRect(0, 0, width, height);
                ctx.clearRect(dx, dy, doc.width, doc.height);
            }
            ctx.drawImage(layer.canvas, dx, dy);
            layer.replaceCanvas(c);
        });
        doc.selection = doc.selection.remapped(width, height, dx, dy);
        doc.width = width;
        doc.height = height;
        doc.emit("size");
        doc.emit("selection");
        doc.layersChanged();
        doc.pushSnapshot(before, name, "transform-crop-and-resize");
        this.view.zoomToWindow();
    }

    // Voltear o girar todas las capas (y la selección).
    transformImage(kind) {
        const doc = this.doc, before = doc.snapshot();
        const swap = kind === "cw" || kind === "ccw";
        const w = doc.width, h = doc.height, nw = swap ? h : w, nh = swap ? w : h;
        const m = matrixFor(kind, w, h);
        for (const layer of doc.layers) {
            const c = createCanvas(nw, nh), ctx = context(c);
            ctx.setTransform(m);
            ctx.drawImage(layer.canvas, 0, 0);
            layer.replaceCanvas(c);
        }
        doc.selection = doc.selection.isEmpty() ? Selection.none(nw, nh) : transformSelection(doc.selection, m, nw, nh);
        doc.width = nw;
        doc.height = nh;
        if (swap)
            doc.emit("size");
        doc.emit("selection");
        doc.layersChanged();
        const names = { flipH: ["Voltear horizontalmente", "object-flip-horizontal"], flipV: ["Voltear verticalmente", "object-flip-vertical"],
                        cw: ["Girar 90° en sentido horario", "object-rotate-right"], ccw: ["Girar 90° en sentido antihorario", "object-rotate-left"],
                        180: ["Girar 180°", "image-rotate-180"] };
        doc.pushSnapshot(before, tr(names[kind][0]), names[kind][1]);
        if (swap)
            this.view.zoomToWindow();
    }

    transformLayer(kind) {
        const doc = this.doc, layer = doc.activeLayer;
        const before = layer.ctx.getImageData(0, 0, doc.width, doc.height);
        const copy = cloneCanvas(layer.canvas);
        layer.ctx.save();
        layer.ctx.clearRect(0, 0, doc.width, doc.height);
        layer.ctx.setTransform(matrixFor(kind, doc.width, doc.height));
        layer.ctx.drawImage(copy, 0, 0);
        layer.ctx.restore();
        doc.pixelsChanged(layer, null);
        const names = { flipH: ["Voltear horizontalmente", "layer-flip-horizontal"], flipV: ["Voltear verticalmente", "layer-flip-vertical"],
                        180: ["Girar 180°", "layer-rotate-180"] };
        doc.pushPixels(layer, doc.rect, before, tr(names[kind][0]), names[kind][1]);
    }

    // Imagen > Reducir colores (ReduceColors.js): la capa activa con 2 a 256 colores.
    async reduceColors() {
        const doc = this.doc, layer = doc?.activeLayer;
        if (!layer)
            return;
        const { reduceColorsDialog } = await import("./ReduceColors.js");
        const result = await reduceColorsDialog(doc, layer);
        if (!result || this.doc !== doc || !doc.layers.includes(layer))
            return;
        const before = layer.ctx.getImageData(0, 0, doc.width, doc.height);
        layer.ctx.putImageData(result, 0, 0);
        doc.pixelsChanged(layer, null);
        doc.pushPixels(layer, doc.rect, before, tr("Reducir colores"), "effect-quantize");
    }

    // Imagen > Perfil de colores: convertir los colores a otro perfil o asignarlo.
    async colorProfile() {
        const doc = this.doc, r = await colorProfileDialog(doc.colorProfile);
        if (!r)
            return;
        const before = doc.snapshot();
        if (r.result === "convert") {
            document.body.classList.add("busy");
            await new Promise((resolve) => setTimeout(resolve, 0));
            for (const layer of doc.layers) {
                const data = layer.ctx.getImageData(0, 0, doc.width, doc.height);
                transformPixels(data.data, doc.colorProfile, r.profile);
                layer.ctx.putImageData(data, 0, 0);
            }
            document.body.classList.remove("busy");
        }
        doc.colorProfile = r.profile;
        doc.emit("size");
        doc.layersChanged();
        doc.pushSnapshot(before, r.result === "convert" ? tr("Convertir perfil de colores") : tr("Asignar perfil de colores"), "color-profile");
    }

    // Duración de los fotogramas de un GIF (en el nombre de cada capa).
    async editAnimation() {
        const doc = this.doc;
        const renamed = await animationDialog(doc.layers, this.saveOptions?.gif?.frameDelay ?? 100);
        if (!renamed?.size)
            return;
        const before = doc.layerState();
        for (const [index, name] of renamed)
            doc.layers[index].name = name;
        doc.layersChanged();
        doc.pushLayers(before, tr("Duración de los fotogramas"), "media-playback-start");
    }

    flatten(doc = this.doc) {
        const before = doc.snapshot(), flat = doc.flattened();
        const layer = doc.layers[0];
        layer.ctx.clearRect(0, 0, doc.width, doc.height);
        layer.ctx.drawImage(flat, 0, 0);
        layer.setProps({ visible: true, opacity: 255, blend: "normal" });
        doc.layers = [layer];
        doc.active = 0;
        doc.layersChanged();
        doc.emit("active");
        doc.pushSnapshot(before, tr("Acoplar"), "image-flatten");
    }

    // --- Capas -------------------------------------------------------------------------------

    addLayer() {
        const doc = this.doc, before = doc.layerState();
        let n = doc.layers.length + 1;
        while (doc.layers.some((l) => l.name === tr("Capa %1", n)))
            ++n;
        doc.layers.splice(doc.active + 1, 0, new Layer(doc.width, doc.height, tr("Capa %1", n)));
        doc.active++;
        doc.layersChanged();
        doc.emit("active");
        doc.pushLayers(before, tr("Agregar nueva capa"), "layer-new");
    }

    deleteLayer() {
        const doc = this.doc, before = doc.layerState();
        doc.layers.splice(doc.active, 1);
        doc.active = Math.max(0, doc.active - 1);
        doc.layersChanged();
        doc.emit("active");
        doc.pushLayers(before, tr("Eliminar la capa"), "layer-delete");
    }

    duplicateLayer() {
        const doc = this.doc, before = doc.layerState(), layer = doc.activeLayer;
        doc.layers.splice(doc.active + 1, 0, layer.duplicate(tr("%1 copia", layer.name)));
        doc.active++;
        doc.layersChanged();
        doc.emit("active");
        doc.pushLayers(before, tr("Duplicar la capa"), "layer-duplicate");
    }

    mergeDown() {
        const doc = this.doc, before = doc.snapshot();
        const top = doc.layers[doc.active], below = doc.layers[doc.active - 1];
        if (top.visible) {
            const merged = cloneCanvas(below.canvas);
            drawBlended(context(merged), top.canvas, top.blend, top.opacity);
            below.replaceCanvas(merged);
        }
        doc.layers.splice(doc.active, 1);
        doc.active--;
        doc.layersChanged();
        doc.emit("active");
        doc.pushSnapshot(before, tr("Combinar capa con la inferior"), "layer-merge-down");
    }

    moveLayerTo(from, to) {
        const doc = this.doc;
        to = Math.max(0, Math.min(doc.layers.length - 1, to));
        if (from === to)
            return;
        const before = doc.layerState();
        const [layer] = doc.layers.splice(from, 1);
        doc.layers.splice(to, 0, layer);
        doc.active = to;
        doc.layersChanged();
        doc.emit("active");
        doc.pushLayers(before, to > from ? tr("Subir capa") : tr("Bajar capa"), to > from ? "layer-raise" : "layer-lower");
    }

    // Ctrl+clic en la casilla: solo esa capa visible (o todas otra vez).
    toggleAlphaLock() {
        const doc = this.doc, layer = doc?.layers[doc.active];
        if (!layer)
            return;
        const before = doc.layerState();
        layer.alphaLock = !layer.alphaLock;
        doc.layersChanged();
        doc.pushLayers(before, layer.alphaLock ? tr("Bloquear la transparencia") : tr("Desbloquear la transparencia"), "object-locked");
        this.updateActions?.();
    }

    toggleLayerVisibility(index, solo = false) {
        const doc = this.doc, before = doc.layerState(), layer = doc.layers[index];
        if (solo) {
            const others = doc.layers.filter((l) => l !== layer);
            const isolate = others.some((l) => l.visible) || !layer.visible;
            doc.layers.forEach((l) => (l.visible = l === layer || !isolate));
        } else {
            layer.visible = !layer.visible;
            // Como en Kaint (Configuración): al ocultar la capa activa, se elige la visible más cercana.
            if (!layer.visible && index === doc.active && Settings.get("autoSelectVisibleLayer")) {
                for (let d = 1; d < doc.layers.length; ++d) {
                    const near = [index - d, index + d].find((i) => i >= 0 && i < doc.layers.length && doc.layers[i].visible);
                    if (near !== undefined) {
                        doc.setActiveIndex(near);
                        break;
                    }
                }
            }
        }
        doc.layersChanged();
        doc.pushLayers(before, solo ? tr("Visibilidad de las capas") : tr("Visibilidad de la capa"), "layer-visible-on");
    }

    async layerProperties() {
        const doc = this.doc, layer = doc.activeLayer, old = layer.props();
        const result = await layerPropertiesDialog(old, (p) => {
            layer.setProps(p);
            doc.layersChanged();
        });
        layer.setProps(old);
        if (!result) {
            doc.layersChanged();
            return;
        }
        const before = doc.layerState();
        layer.setProps(result);
        doc.layersChanged();
        doc.pushLayers(before, tr("Propiedades de la capa"), "layer-properties");
    }

    async importLayer() {
        // (Varios a la vez: un modelo 3D con su .mtl y sus texturas.)
        const files = await this.pickFiles(true);
        const models = files.filter((f) => isModelFile(f.name) && !/\.mtl$/i.test(f.name));
        if (models.length) {
            const companion = companionsFrom(files);
            for (const f of models)
                await this.layer3d.importModel(f, companion);
        } else if (files[0]) {
            await this.importLayerFile(files[0]);
        }
    }

    // La imagen de un archivo como capa nueva sobre la activa (Importar desde archivo, soltar como
    // capa); los de varias capas, acoplados.
    async importLayerFile(file) {
        if (isModelFile(file.name)) {
            await this.layer3d.importModel(file, companionsFrom([file]));
            return;
        }
        try {
            const imported = await openFile(file);
            this.paste(imported.flattened(), "newLayer");
            this.doc.activeLayer.name = baseName(file.name);
        } catch {
            await message(tr("Importar desde archivo"), tr("No se pudo abrir «%1».", file.name));
        }
    }

    // --- Efectos -------------------------------------------------------------------------------

    async runEffect(effect, repeat) {
        const doc = this.doc;
        if (!effect || !doc)
            return;
        // Las capas 3D no se cambian como imagen (sus píxeles son el modelo dibujado).
        if (doc.activeLayer?.scene3d) {
            await message(tr("Capa 3D"), tr("Los efectos y ajustes no se aplican a una capa 3D. Para usarlos, conviértela antes con «Renderizar como imagen» (en la barra 3D de arriba)."),
                          "dialog-information");
            return;
        }
        let values = this.effectValues[effect.id], result = null, input = null;
        if (!repeat && effect.configure) {
            values = await this.configureEffect(effect);
            if (!values)
                return;
        } else if (!repeat && effect.params.length) {
            const chosen = await effectDialog(this, effect, values);
            if (!chosen)
                return;
            ({ values, result, input } = chosen);
        }
        values = values || {};
        const full = effect.configure ? values : { ...defaultValues(effect), ...values };
        // Como Kaint: si la vista previa ya está calculada con estos valores se usa tal cual; si
        // no, se calcula con una ventana de progreso (si tarda más de medio segundo).
        try {
            result ||= await this.computeWithProgress(effect, full, input || effectInput(doc));
        } catch (e) {
            doc.setPreview(null);
            message(tr(effect.name), tr("El efecto no se pudo aplicar:\n%1", String(e?.message || e)), "dialog-warning");
            return;
        }
        if (!result) {
            doc.setPreview(null);
            return;
        }
        const { rect, data } = result;
        const layer = doc.activeLayer;
        const before = layer.ctx.getImageData(rect.x, rect.y, rect.w, rect.h);
        layer.ctx.putImageData(data, rect.x, rect.y);
        doc.setPreview(null);
        doc.pixelsChanged(layer, rect);
        doc.pushPixels(layer, rect, before, tr(effect.name), `effect-${effect.id}`);
        this.effectValues[effect.id] = full;
        if (!effect.hidden)
            this.lastEffect = effect;
        updateActions();
    }

    // Calcula un efecto en segundo plano; si tarda más de medio segundo aparece la ventana de
    // progreso con Cancelar (applyEffectWithProgress de Kaint). null si se cancela.
    async computeWithProgress(effect, values, input) {
        let dlg = null, bar = null;
        const job = computeEffect(input, effect, values, (f) => bar && (bar.value = f));
        document.body.classList.add("busy");
        const timer = setTimeout(() => {
            document.body.classList.remove("busy");
            dlg = new Dialog(tr(effect.name), { iconName: `effect-${effect.id}` });
            bar = el("progress", { max: 1, value: 0 });
            dlg.body.append(el("div", { className: "progress-text", textContent: tr("Aplicando «%1»…", tr(effect.name)) }), bar);
            dlg.addButton(tr("Cancelar"), null, { isDefault: true });
            dlg.exec().then((v) => v === null && job.cancel());
        }, 500);
        try {
            return await job.promise;
        } finally {
            clearTimeout(timer);
            document.body.classList.remove("busy");
            dlg?.close("done");
        }
    }

    // --- Soltar archivos -----------------------------------------------------------------------

    installDrop() {
        const app = document.getElementById("app");
        const hint = document.querySelector(".drop-hint");
        hint.textContent = tr("Arrastra aquí una imagen o ábrela desde Archivo.");
        let depth = 0;
        app.addEventListener("dragenter", (e) => {
            if (![...(e.dataTransfer?.types || [])].includes("Files"))
                return;
            depth++;
            app.classList.add("dragging-file");
        });
        app.addEventListener("dragleave", () => {
            if (--depth <= 0) {
                depth = 0;
                app.classList.remove("dragging-file");
            }
        });
        app.addEventListener("dragover", (e) => e.preventDefault());
        app.addEventListener("drop", async (e) => {
            e.preventDefault();
            depth = 0;
            app.classList.remove("dragging-file");
            const files = [...e.dataTransfer.files];
            // Los complementos se instalan; las imágenes, con una abierta, como en Paint.NET: ¿se
            // abren o se agregan como capas?
            const plugins = files.filter((f) => /\.paintjs$/i.test(f.name) || isCraftFile(f.name) || isArchive(f.name));
            const images = files.filter((f) => !plugins.includes(f));
            for (const file of plugins)
                await this.openFile(file);
            if (images.length && this.doc) {
                const several = images.length > 1;
                const ask = new TaskDialog(tr("Arrastrar y soltar"), null,
                                           several ? tr("¿Qué quiere hacer con los archivos?") : tr("¿Qué quiere hacer con el archivo?"));
                const open = ask.addChoice("document-open", several ? tr("Abrir los archivos") : tr("Abrir el archivo"),
                                           several ? tr("Abre las imágenes.") : tr("Abre la imagen."), true);
                const layer = ask.addChoice("layer-import", several ? tr("Agregar capas") : tr("Agregar capa"),
                                            several ? tr("Carga las imágenes y las agrega como capas nuevas en la imagen actual.")
                                                    : tr("Carga la imagen y la agrega como una nueva capa en la imagen actual."));
                ask.addChoice("dialog-cancel", tr("Cancelar"), "");
                const choice = await ask.exec();
                if (choice === layer) {
                    // Con un modelo 3D, los demás archivos son lo que lo acompaña.
                    const models = images.filter((f) => isModelFile(f.name) && !/\.mtl$/i.test(f.name));
                    if (models.length) {
                        const companion = companionsFrom(images);
                        for (const file of models)
                            await this.layer3d.importModel(file, companion);
                        return;
                    }
                    for (const file of images)
                        await this.importLayerFile(file);
                    return;
                }
                if (choice !== open)
                    return;
            }
            await this.openMany(images);
        });
    }
}

// Matriz de voltear o girar una imagen de w × h.
function matrixFor(kind, w, h) {
    switch (kind) {
    case "flipH": return new DOMMatrix([-1, 0, 0, 1, w, 0]);
    case "flipV": return new DOMMatrix([1, 0, 0, -1, 0, h]);
    case "cw": return new DOMMatrix([0, 1, -1, 0, h, 0]);
    case "ccw": return new DOMMatrix([0, -1, 1, 0, 0, w]);
    default: return new DOMMatrix([-1, 0, 0, -1, w, h]);
    }
}

function transformSelection(sel, m, nw, nh) {
    const canvas = createCanvas(nw, nh), ctx = context(canvas);
    ctx.setTransform(m);
    ctx.drawImage(sel.maskCanvas(), 0, 0);
    return Selection.fromAlpha(canvas, true);
}
