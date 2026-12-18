// Segunda fila de la barra de herramientas (src/app/ToolOptionsBar.cpp): "Herramienta: [icono]"
// y las opciones que use la herramienta actual. Los iconos son los dibujados por código de Kaint.
import { AppState, defaultTools } from "../AppState.js";
import { BlendModes, BlendNames } from "../core/Raster.js";
import { FillPatterns } from "../core/FillPattern.js";
import { el } from "./Dialogs.js";
import { BrushTextureAccept, preloadBrushTexture, storeBrushTexture } from "../tools/BrushTexture.js";
import { dashIcon, icon, ShapeGroups, shapeName } from "./Icons.js";
import { CustomShapes } from "../core/CustomShapes.js";
import { popupMenu } from "./Menu.js";
import { ZalgoTypes } from "../core/Zalgo.js";
import { tr } from "../i18n.js";
import { Settings } from "../Settings.js";
import { UserFonts } from "../UserFonts.js";
import { wheelEnabled, wheelStep, wheelSteps } from "./Wheel.js";

const brushPresets = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85,
                      90, 95, 100, 125, 150, 175, 200, 225, 250, 275, 300, 325, 350, 375, 400, 425, 450, 475, 500];
const magneticWidths = [1, 2, 3, 5, 8, 10, 15, 20, 25, 30, 40, 50, 64, 80, 100, 128, 160, 200, 256];
const fontSizes = [8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 26, 28, 36, 48, 72, 96, 144, 192, 288];
export const FontFamilies = ["Noto Sans, Segoe UI, sans-serif", "Arial", "Times New Roman", "Courier New", "Georgia", "Verdana", "Trebuchet MS",
               "Comic Sans MS", "Impact", "serif", "sans-serif", "monospace", "cursive"];

let lists = 0;

// Los dibujos de la simetría (la línea del espejo o los radios y los puntos reflejados) y de las
// formas rápidas (un círculo y un cuadrado perfectos).
function drawnIcon(draw) {
    const dpr = window.devicePixelRatio || 1, c = document.createElement("canvas");
    c.width = c.height = Math.round(16 * dpr);
    c.style.width = c.style.height = "16px";
    const g = c.getContext("2d");
    g.scale(dpr, dpr);
    draw(g);
    return c;
}

function symmetryIcon(choice) {
    return drawnIcon((g) => {
        const ink = getComputedStyle(document.documentElement).getPropertyValue("--text").trim() || "#555";
        g.strokeStyle = ink;
        g.lineWidth = 1;
        g.setLineDash([2, 1.5]);
        g.beginPath();
        if (choice === 1 || choice === 3) { g.moveTo(8, 1); g.lineTo(8, 15); }
        if (choice === 2 || choice === 3) { g.moveTo(1, 8); g.lineTo(15, 8); }
        let dots = [[4.5, 5]];
        if (choice === 1) dots.push([11.5, 5]);
        else if (choice === 2) dots.push([4.5, 11]);
        else if (choice === 3) dots.push([11.5, 5], [4.5, 11], [11.5, 11]);
        else if (choice >= 100) {
            const n = choice - 100;
            dots = [];
            for (let i = 0; i < n; ++i) {
                const a = (2 * Math.PI * i) / n - Math.PI / 2;
                g.moveTo(8, 8);
                g.lineTo(8 + Math.cos(a) * 7, 8 + Math.sin(a) * 7);
                dots.push([8 + Math.cos(a) * 4.5, 8 + Math.sin(a) * 4.5]);
            }
        }
        g.stroke();
        g.setLineDash([]);
        g.fillStyle = "#2878dc";
        for (const [x, y] of dots) {
            g.beginPath();
            g.arc(x, y, choice >= 100 ? 1.2 : 1.7, 0, 2 * Math.PI);
            g.fill();
        }
        if (choice === 0) {
            g.strokeStyle = ink;
            g.beginPath();
            g.moveTo(10, 10);
            g.lineTo(14, 14);
            g.stroke();
        }
    });
}

const quickShapeIcon = () => drawnIcon((g) => {
    g.strokeStyle = getComputedStyle(document.documentElement).getPropertyValue("--text").trim() || "#555";
    g.lineWidth = 1.4;
    g.beginPath();
    g.arc(5.5, 6, 4, 0, 2 * Math.PI);
    g.stroke();
    g.strokeRect(8.5, 8.5, 6, 6);
});

function label(text) {
    return el("label", { className: "title", textContent: text });
}

function button(content, tip, onClick) {
    const b = el("button", { className: "tbutton", title: tip }, content);
    b.addEventListener("click", onClick);
    return b;
}

function stepper(plus, onStep, tip) {
    const b = button([icon(`opt-stepper:${plus ? "plus" : "minus"}`, 12)], tip, () => onStep(plus ? 1 : -1));
    // Con el estilo de Paint.NET y un tema oscuro, el cuadrado blanco con el signo oscuro (CSS).
    b.classList.add("stepper");
    b.dataset.sign = plus ? "+" : "−";
    b.style.minWidth = b.style.minHeight = "18px";
    b.style.padding = "1px";
    return b;
}

// Los controles de las opciones sobre un modelo con 'tools' y 'updateTools': AppState (la barra) o
// las predeterminadas de Configuración > Herramientas (ToolSettingsModel de Kaint).
function kit(model) {
    const set = (changes) => model.updateTools(changes);
    const tools = () => model.tools;

    // Botón con menú de opciones (ChoiceButton de Kaint): choices = [[valor, icono, texto], ...].
    // El icono puede ser un nombre o una función que devuelve el elemento (los guiones, anchos).
    // Con 'grid', el menú es una cuadrícula de iconos de esas columnas (el de formas de Paint.NET).
    // 'popupSetting': el ajuste que dice cómo se elige (el del suavizado: 0 una ventana que aparece y
    // desaparece con cada clic, 1 el menú, 2 un clic en el icono pasa a la siguiente opción y la
    // flecha abre el menú). Sin él, el menú.
    function choice(tip, key, choices, { showText = false, grid = 0, popupSetting = null } = {}) {
        const b = el("button", { className: "tbutton choice", title: tip });
        const real = () => choices.filter((c) => Array.isArray(c));
        const iconOf = (spec) => (typeof spec === "function" ? spec() : spec ? icon(spec, 16) : null);
        const arrow = el("span", { className: "arrow", textContent: "▼" });
        let win = null;
        // Con el dedo, la ventana se cierra al tocar fuera de ella y del botón (como un menú; con el
        // ratón se queda abierta mientras se dibuja). Como en Kaint.App (OutsideCloser).
        const touchOutside = (e) => {
            if (win && e.pointerType !== "mouse" && !win.contains(e.target) && !b.contains(e.target))
                closeWindow();
        };
        const closeWindow = () => {
            win?.remove();
            win = null;
            document.removeEventListener("pointerdown", touchOutside, true);
        };
        const refresh = () => {
            const current = real().find(([v]) => v === tools()[key]) || real()[0];
            b.replaceChildren(...[iconOf(current[1]), showText ? el("span", { textContent: current[2] }) : null, arrow].filter(Boolean));
            win?.querySelectorAll("button[data-index]").forEach((o) => o.classList.toggle("checked", real()[Number(o.dataset.index)]?.[0] === tools()[key]));
        };
        const style = () => (popupSetting ? Number(Settings.get(popupSetting)) || 0 : 1);
        const openMenu = () => {
            const r = b.getBoundingClientRect();
            popupMenu(choices.map((c) => (Array.isArray(c)
                ? { text: c[2], icon: typeof c[1] === "function" ? c[1]() : c[1], checked: tools()[key] === c[0], run: () => set({ [key]: c[0] }) }
                : c)), r.left, r.bottom, { grid });
        };
        const toggleWindow = () => {
            if (win) {
                closeWindow();
                return;
            }
            win = el("div", { className: "choice-window" }, [el("div", { className: "choice-window-title", textContent: tip }),
                ...real().map((c, i) => {
                    const o = el("button", { className: "tbutton", type: "button", "data-index": String(i) }, [iconOf(c[1]), el("span", { textContent: c[2] })]);
                    o.addEventListener("click", () => set({ [key]: c[0] }));
                    return o;
                })]);
            document.body.appendChild(win);
            document.addEventListener("pointerdown", touchOutside, true);
            const r = b.getBoundingClientRect();
            win.style.left = `${Math.max(0, Math.min(r.left, innerWidth - win.offsetWidth - 4))}px`;
            win.style.top = `${r.bottom + win.offsetHeight > innerHeight ? Math.max(0, r.top - win.offsetHeight) : r.bottom}px`;
            refresh();
            // Se va con la barra (otra herramienta, o al cerrar Configuración).
            const watch = setInterval(() => {
                if (!b.isConnected || !b.offsetParent)
                    closeWindow();
                if (!win)
                    clearInterval(watch);
            }, 500);
        };
        b.addEventListener("click", (e) => {
            const s = style();
            if (s === 0)
                toggleWindow();
            else if (s === 2 && !arrow.contains(e.target)) {
                const list = real(), i = list.findIndex(([v]) => v === tools()[key]);
                set({ [key]: list[(i + 1) % list.length][0] });
            } else
                openMenu();
        });
        refresh();
        b.refresh = refresh;
        return b;
    }

    // Conjunto de botones de los que uno está marcado.
    function toggles(key, items) {
        return items.map(([v, iconName, tip]) => {
            const b = button([icon(iconName, 16)], tip, () => set({ [key]: v }));
            b.refresh = () => b.classList.toggle("checked", tools()[key] === v);
            b.refresh();
            return b;
        });
    }

    // Barra con el valor dentro (BarSlider de Kaint), de min a max, con el texto que devuelve format.
    function barSlider(key, min, max, format) {
        const bar = el("div", { className: "barslider" });
        // Con el estilo de Paint.NET el valor va en negro sobre el gris y en blanco sobre lo lleno:
        // una copia del texto dentro de la parte llena, recortada por ella.
        const onFill = el("div", { className: "label on-fill" });
        const fill = el("div", { className: "fill" }, [onFill]);
        const text = el("div", { className: "label" });
        bar.append(fill, text);
        const update = () => {
            const v = tools()[key], f = (v - min) / (max - min);
            fill.style.width = `${f * 100}%`;
            text.textContent = onFill.textContent = format(v);
            onFill.style.width = `${bar.clientWidth || 130}px`;
            text.classList.toggle("inside", f > 0.25);
        };
        const setFrom = (e) => {
            const r = bar.getBoundingClientRect();
            set({ [key]: Math.round(min + Math.min(1, Math.max(0, (e.clientX - r.left) / r.width)) * (max - min)) });
        };
        bar.addEventListener("pointerdown", (e) => {
            bar.setPointerCapture(e.pointerId);
            setFrom(e);
            const move = (ev) => setFrom(ev);
            bar.addEventListener("pointermove", move);
            bar.addEventListener("pointerup", () => bar.removeEventListener("pointermove", move), { once: true });
        });
        bar.addEventListener("wheel", (e) => {
            // Configurable (Configuración > Herramientas): si no, la rueda desplaza la barra.
            if (!wheelEnabled())
                return;
            e.preventDefault();
            const steps = wheelSteps(e);
            if (steps)
                set({ [key]: Math.min(max, Math.max(min, tools()[key] + steps * wheelStep(min, max, e))) });
        }, { passive: false });
        bar.refresh = update;
        update();
        return bar;
    }


    // Campo con lista, como el de Kaint (un QComboBox editable): el número y, al lado, la flecha que
    // abre la lista de tamaños (antes un «datalist», cuya flecha la pintaba el navegador a su
    // manera). Con el estilo de Paint.NET en oscuro, el recuadro de 2 px blanco y la flecha sobre una
    // franja blanca (CSS).
    function editableCombo(key, presets, width = 64) {
        ++lists;
        const input = el("input", { type: "number", min: 1, max: 2000, style: { width: `${width - 18}px` } });
        input.addEventListener("change", () => set({ [key]: Math.max(1, Math.min(2000, Number(input.value) || 1)) }));
        const arrow = el("button", { type: "button", className: "kcombo-arrow", tabIndex: -1, title: tr("Elegir de la lista") });
        const box = el("span", { className: "kcombo" }, [input, arrow]);
        arrow.addEventListener("click", (e) => {
            e.stopPropagation();
            const r = box.getBoundingClientRect();
            const current = Number(tools()[key]);
            popupMenu(presets.map((v) => ({ text: String(v), checked: Number(v) === current, run: () => set({ [key]: Number(v) }) })),
                      r.left, r.bottom, { minWidth: Math.round(r.width), className: "kcombo-list" });
        });
        box.refresh = () => { if (document.activeElement !== input) input.value = tools()[key]; };
        box.refresh();
        return box;
    }

    // Paso al siguiente o anterior valor de la lista de tamaños.
    function stepPreset(key, presets, dir) {
        const v = tools()[key];
        const next = dir > 0 ? presets.find((p) => p > v) : [...presets].reverse().find((p) => p < v);
        set({ [key]: next ?? v });
    }

    return { set, tools, choice, toggles, barSlider, editableCombo, stepPreset, model };
}

// «Avanzado…» del pincel, la goma y el tampón (AdvancedBrushPanel de Kaint): la punta, el desenfoque,
// la textura, la presión, el estabilizador, la entrada y la salida en punta, la variación al azar y
// los deslizadores al lado del lienzo, en un panel que se abre bajo el botón.
function openAdvancedBrush(kitObj, anchor) {
    const old = document.querySelector(".brush-advanced");
    old?.close?.();
    if (old?.anchor === anchor)
        return;
    const { set, tools, barSlider, model } = kitObj, controls = [], rows = [];
    const section = (text) => rows.push(el("div", { className: "section", textContent: text }));
    const slider = (text, key, min, max, unit, tip = "") => {
        const bar = barSlider(key, min, max, (v) => `${v}${unit}`);
        controls.push(bar);
        rows.push(el("label", { className: "row", title: tip }, [el("span", { textContent: text }), bar]));
    };
    const check = (text, key, tip = "") => {
        const input = el("input", { type: "checkbox" });
        input.addEventListener("change", () => set({ [key]: input.checked }));
        const row = el("label", { className: "check", title: tip }, [input, el("span", { textContent: text })]);
        row.refresh = () => { input.checked = !!tools()[key]; };
        controls.push(row);
        rows.push(row);
    };
    section(tr("Punta"));
    const shape = el("select", {}, [el("option", { value: 0, textContent: tr("Redonda") }), el("option", { value: 1, textContent: tr("Cuadrada") })]);
    shape.addEventListener("change", () => set({ tipShape: Number(shape.value) }));
    shape.refresh = () => { shape.value = tools().tipShape || 0; };
    controls.push(shape);
    rows.push(el("label", { className: "row" }, [el("span", { textContent: tr("Forma:") }), shape]));
    slider(tr("Ángulo:"), "tipAngle", -180, 180, "°", tr("El giro de la punta"));
    slider(tr("Redondez:"), "tipRoundness", 5, 100, "%", tr("100 %: la punta entera; menos, aplastada (como una pluma o un rotulador de punta biselada)"));
    slider(tr("Flujo:"), "flow", 1, 100, "%", tr("La opacidad de cada toque: con menos, el color se acumula al repasar"));
    slider(tr("Desenfoque:"), "brushBlur", 0, 100, "%", tr("El borde de cada toque más difuminado (como el desenfoque del pincel de ibis Paint y FireAlpaca)"));
    // Textura (como el papel de PhotoCraft y FireAlpaca): una imagen cuyo brillo marca dónde pinta el
    // trazo. Se guarda una copia en el navegador (BrushTexture.js).
    section(tr("Textura"));
    const textureName = el("span", { className: "name" });
    // El selector va fuera del panel (en el documento): el panel es un menú que se cierra al perder
    // el foco, y con el selector dentro no llegaba a abrirse o su elección se perdía (en el móvil y
    // en algunos navegadores).
    document.getElementById("brush-texture-picker")?.remove();
    const picker = el("input", { type: "file", accept: BrushTextureAccept, hidden: true, id: "brush-texture-picker" });
    document.body.appendChild(picker);
    const chooseTexture = el("button", { className: "pushbutton", type: "button", textContent: tr("Elegir…"),
                                         title: tr("Una imagen (papel, lienzo, ruido...): donde es oscura, el pincel pinta menos") });
    const clearTexture = el("button", { className: "pushbutton", type: "button", textContent: tr("Quitar") });
    chooseTexture.addEventListener("click", () => picker.click());
    picker.addEventListener("change", async () => {
        const file = picker.files?.[0];
        picker.value = "";
        const name = file ? await storeBrushTexture(file) : null;
        if (name)
            set({ brushTexture: name });
    });
    clearTexture.addEventListener("click", () => set({ brushTexture: "" }));
    const textureRow = el("div", { className: "texture-row" }, [textureName, chooseTexture, clearTexture]);
    textureRow.refresh = () => {
        const name = tools().brushTexture || "";
        textureName.textContent = name || tr("Ninguna");
        textureName.title = name;
        clearTexture.disabled = !name;
        if (name)
            preloadBrushTexture(name);
    };
    controls.push(textureRow);
    rows.push(el("div", { className: "row" }, [el("span", { textContent: tr("Imagen:") }), textureRow]));
    slider(tr("Escala:"), "textureScale", 10, 400, "%", tr("El tamaño de la textura"));
    slider(tr("Profundidad:"), "textureDepth", 0, 100, "%", tr("Cuánto se nota la textura"));
    section(tr("Presión"));
    slider(tr("Curva:"), "pressureCurve", 20, 400, "%", tr("100 %: lineal; menos, responde antes (trazos gruesos con poca fuerza); más, hace falta más fuerza"));
    slider(tr("Tamaño mínimo:"), "minSize", 1, 100, "%", tr("El tamaño con la presión más leve"));
    check(tr("La presión también cambia la opacidad"), "pressureOpacity");
    check(tr("Simular la presión con la velocidad (ratón o dedo)"), "speedPressure",
          tr("Sin lápiz con presión: cuanto más rápido, más fino el trazo, como una pluma de tinta"));
    section(tr("Trazo"));
    slider(tr("Corrección:"), "stabilizer", 0, 20, "", tr("Estabilizador (como la corrección de FireAlpaca): el trazo sigue al puntero con retraso y sale más suave. Útil para líneas de manga y para dibujar con el dedo"));
    slider(tr("Entrada:"), "taperIn", 0, 400, " px", tr("El trazo empieza en punta a lo largo de estos píxeles (líneas de manga)"));
    slider(tr("Salida:"), "taperOut", 0, 400, " px", tr("El trazo acaba en punta a lo largo de estos píxeles (se ve al soltar)"));
    section(tr("Variación al azar"));
    slider(tr("Tamaño:"), "sizeJitter", 0, 100, "%");
    slider(tr("Opacidad:"), "opacityJitter", 0, 100, "%");
    slider(tr("Ángulo:"), "angleJitter", 0, 100, "%");
    slider(tr("Dispersión:"), "scatter", 0, 300, "%", tr("Cuánto se separa cada toque del trazo"));
    section(tr("Lienzo"));
    check(tr("Deslizadores de tamaño y opacidad al lado del lienzo"), "sideSliders",
          tr("Como en Ibis Paint: dos barras verticales en el borde izquierdo, cómodas con el dedo o el lápiz"));
    const reset = el("button", { className: "pushbutton", type: "button", textContent: tr("Restablecer") });
    reset.addEventListener("click", () => {
        const d = defaultTools();
        set(Object.fromEntries(["tipShape", "tipAngle", "tipRoundness", "flow", "sizeJitter", "opacityJitter", "angleJitter", "scatter", "pressureCurve",
                                "minSize", "pressureOpacity", "speedPressure", "stabilizer", "taperIn", "taperOut", "brushBlur", "brushTexture",
                                "textureScale", "textureDepth"].map((k) => [k, d[k]])));
    });
    rows.push(el("div", { className: "buttons" }, [reset]));

    const panel = el("div", { className: "popup-menu brush-advanced" }, rows);
    panel.anchor = anchor;
    const refresh = () => controls.forEach((c) => c.refresh?.());
    // Como el botón de suavizado (Configuración > Herramientas, igual que en Kaint): con la ventana
    // (0, lo de fábrica) se queda abierto mientras se dibuja, hasta volver a pulsar el botón; con el
    // menú (1 y 2), se cierra al tocar fuera.
    const stays = (Number(Settings.get("antialiasPopup")) || 0) === 0;
    // (Con el dedo se cierra al tocar fuera también con la ventana: como la del suavizado.)
    const outside = (e) => {
        if ((!stays || e.pointerType !== "mouse") && !panel.contains(e.target) && !anchor.contains(e.target))
            close();
    };
    // Se va con la barra (otra herramienta).
    const watch = setInterval(() => {
        if (!anchor.isConnected || !anchor.offsetParent)
            close();
    }, 500);
    const key = (e) => {
        if (e.key === "Escape")
            close();
    };
    function close() {
        clearInterval(watch);
        panel.remove();
        model.removeEventListener("tools", refresh);
        document.removeEventListener("pointerdown", outside, true);
        document.removeEventListener("keydown", key, true);
        anchor.classList.remove("checked");
    }
    panel.close = close;
    model.addEventListener("tools", refresh);
    document.addEventListener("pointerdown", outside, true);
    document.addEventListener("keydown", key, true);
    document.body.append(panel);
    refresh();
    anchor.classList.add("checked");
    const r = anchor.getBoundingClientRect(), w = panel.offsetWidth;
    panel.style.left = `${Math.max(8, Math.min(r.left, innerWidth - w - 8))}px`;
    panel.style.top = `${r.bottom + 2}px`;
    panel.style.maxHeight = `${Math.max(160, innerHeight - r.bottom - 10)}px`;
}

export class ToolOptions {
    constructor(element, app, model = AppState) {
        this.element = element;
        this.app = app;
        this.model = model;
        this.kit = kit(model);
        this.controls = [];
        // Al encender o apagar el pincel avanzado aparece o se va su botón.
        model.addEventListener("tools", () => {
            if (!!model.tools.advancedBrush !== this.advancedShown && this.app.tools.current?.options.includes("advanced"))
                this.rebuild();
            else
                this.refresh();
        });
        if (model !== AppState) {
            this.rebuild();
            return;
        }
        // En el teléfono la barra va plegada tras un botón con el icono de la herramienta y una
        // flecha, al final de la barra principal (en su hueco: así no ocupa otra línea); al pulsarlo
        // se despliega debajo, en las líneas que hagan falta (kaint.css).
        if (element.id === "tool-options") {
            this.toggle = el("button", { className: "tbutton tool-options-toggle", type: "button", title: tr("Opciones de la herramienta") });
            this.toggle.addEventListener("click", () => {
                this.expanded = !this.expanded;
                this.element.classList.toggle("expanded", this.expanded);
                this.updateToggle();
            });
            document.getElementById("main-toolbar")?.append(el("span", { className: "sep tool-options-sep" }), this.toggle);
        }
        app.tools.addEventListener("changed", () => this.rebuild());
        window.addEventListener("kaint-fonts", () => this.rebuild());
        window.addEventListener("kaint-shapes", () => this.rebuild());
        // La rueda desplaza la barra cuando no cabe.
        element.addEventListener("wheel", (e) => {
            if (element.scrollWidth > element.clientWidth && (!e.target.closest(".barslider") || !wheelEnabled())) {
                element.scrollLeft += e.deltaY || e.deltaX;
                e.preventDefault();
            }
        }, { passive: false });
        this.rebuild();
    }

    refresh() {
        for (const c of this.controls)
            c.refresh?.();
    }

    group(...children) {
        const flat = children.flat().filter(Boolean);
        this.controls.push(...flat);
        this.element.appendChild(el("span", { className: "sep" }));
        this.element.appendChild(el("span", { className: "group" }, flat));
    }

    rebuild() {
        const tool = this.app.tools.current;
        this.element.replaceChildren();
        this.controls = [];
        this.advancedShown = !!this.model.tools.advancedBrush;
        if (!tool)
            return;
        this.updateToggle();
        // Herramienta: [icono ▾]
        const pick = button([icon(tool.icon, 16), el("span", { className: "arrow", textContent: "▼" })], tool.name, () => {
            const r = pick.getBoundingClientRect();
            popupMenu(this.app.tools.shown.map((t) => ({ text: t.name, icon: t.icon, shortcut: t.letter, checked: t === tool,
                                                         run: () => this.app.tools.select(t.id) })), r.left, r.bottom);
        });
        this.element.append(label(tr("Herramienta:")), pick);
        for (const option of tool.options)
            this.addOption(option, tool);
    }

    updateToggle() {
        const tool = this.app.tools.current;
        if (this.toggle && tool)
            this.toggle.replaceChildren(icon(tool.icon, 16), el("span", { className: "arrow", textContent: this.expanded ? "▾" : "▸" }));
        this.toggle?.classList.toggle("checked", !!this.expanded);
    }

    addOption(option, tool) {
        const { set, tools, choice, toggles, barSlider, editableCombo, stepPreset } = this.kit;
        switch (option) {
        case "brushSize":
            this.group(label(tr("Tamaño de pincel:")), stepper(false, (d) => stepPreset("brushSize", brushPresets, d), tr("Reducir")),
                       editableCombo("brushSize", brushPresets), stepper(true, (d) => stepPreset("brushSize", brushPresets, d), tr("Aumentar")));
            break;
        case "hardness":
            this.group(label(tr("Dureza:")), stepper(false, () => set({ hardness: Math.max(0, tools().hardness - 1) }), tr("Reducir")),
                       barSlider("hardness", 0, 100, (v) => `${v}%`),
                       stepper(true, () => set({ hardness: Math.min(100, tools().hardness + 1) }), tr("Aumentar")));
            break;
        case "spacing":
            this.group(label(tr("Espaciado:")), stepper(false, () => set({ spacing: Math.max(1, tools().spacing - 1) }), tr("Reducir")),
                       barSlider("spacing", 1, 100, (v) => `${v}%`),
                       stepper(true, () => set({ spacing: Math.min(100, tools().spacing + 1) }), tr("Aumentar")));
            break;
        case "smoothing":
            this.group(choice(tr("Trayectoria"), "smoothing", [[false, "opt-smoothing:0", tr("Trayectoria no suavizada")],
                                                                [true, "opt-smoothing:1", tr("Trayectoria suavizada")]]));
            break;
        case "pressure": {
            const b = button([icon("opt-pressure", 16)], tr("La presión del lápiz de la tableta controla el tamaño del pincel"),
                             () => set({ pressure: !tools().pressure }));
            b.refresh = () => {
                b.classList.toggle("checked", tools().pressure !== false);
                b.replaceChildren(icon(tools().pressure !== false ? "opt-pressure:1" : "opt-pressure:0", 16));
            };
            b.refresh();
            this.group(b);
            break;
        }
        case "tolerance":
            this.group(label(tr("Tolerancia:")), barSlider("tolerance", 0, 100, (v) => `${v}%`));
            break;
        case "symmetry": {
            // Simetría (como Ibis Paint) y formas rápidas (como QuickShape de Procreate).
            const current = () => (tools().symmetry === 4 ? 100 + (tools().symmetryCount || 6) : tools().symmetry || 0);
            const items = [[0, tr("Sin simetría")], [1, tr("Espejo a izquierda y derecha")], [2, tr("Espejo arriba y abajo")], [3, tr("Espejo en cuatro")],
                           ...[4, 6, 8, 12].map((n) => [100 + n, tr("Radial de %1", n)])];
            const sym = el("button", { className: "tbutton choice", title: tr("Simetría") });
            sym.refresh = () => sym.replaceChildren(symmetryIcon(current()), el("span", { className: "arrow", textContent: "▼" }));
            sym.addEventListener("click", () => {
                const r = sym.getBoundingClientRect();
                popupMenu(items.map(([v, text]) => ({ text, icon: symmetryIcon(v), checked: current() === v, run: () => {
                    set(v >= 100 ? { symmetry: 4, symmetryCount: v - 100 } : { symmetry: v });
                    this.app.view?.update();
                } })), r.left, r.bottom);
            });
            sym.refresh();
            const quick = button([quickShapeIcon()], tr("Formas rápidas: al acabar un trazo, deja el puntero quieto un momento y la línea, el círculo, la elipse, el rectángulo o el polígono que dibujaste se vuelve perfecto"),
                                 () => set({ quickShape: !tools().quickShape }));
            quick.refresh = () => quick.classList.toggle("checked", !!tools().quickShape);
            quick.refresh();
            this.group(sym, quick);
            break;
        }
        case "advanced": {
            // Solo con el pincel avanzado encendido (Configuración > Herramientas).
            if (!this.model.tools.advancedBrush)
                break;
            const b = button([icon("configure", 16), el("span", { textContent: tr("Avanzado…") })],
                             tr("Opciones avanzadas del pincel: punta, presión, estabilizador, entrada y salida y variación al azar"),
                             () => openAdvancedBrush(this.kit, b));
            this.group(b);
            break;
        }
        case "fill":
            this.group(label(tr("Relleno:")), choice(tr("Relleno"), "fill", FillPatterns.map(([name], i) => [i, `opt-fill:${i}`, tr(name)]),
                                                     { showText: true }));
            break;
        case "tolAlpha":
            this.group(choice(tr("Modo alfa de la tolerancia"), "toleranceStraight", [[false, "opt-tolalpha:0", tr("Premultiplicado")],
                                                                                    [true, "opt-tolalpha:1", tr("Directo")]]));
            break;
        case "accumulate":
            this.group(choice(tr("Acumulación del relleno"), "fillAccumulate", [[true, "opt-accumulate:1", tr("Acumular rellenos")],
                                                                              [false, "opt-accumulate:0", tr("No acumular rellenos")]]));
            break;
        case "cornerRadius": {
            // Solo con el rectángulo redondeado y su bocadillo (ToolOptionsEditor::groupApplies).
            const input = el("input", { type: "number", min: 0, max: 1000, title: tr("Radio de las esquinas del rectángulo redondeado"),
                                        style: { width: "52px" } });
            input.addEventListener("change", () => set({ cornerRadius: Math.max(0, Math.min(1000, Math.round(Number(input.value) || 0))) }));
            const step = (d) => set({ cornerRadius: Math.max(0, Math.min(1000, tools().cornerRadius + d)) });
            const box = el("span", { className: "group" }, [label(tr("Radio:")), stepper(false, step, tr("Reducir")), input,
                                                            stepper(true, step, tr("Aumentar"))]);
            box.refresh = () => {
                box.style.display = this.model === AppState && !["roundedrect", "roundedrectcallout"].includes(tools().shape) ? "none" : "";
                if (document.activeElement !== input)
                    input.value = tools().cornerRadius;
            };
            box.refresh();
            this.group(box);
            break;
        }
        case "interpolation":
            this.group(label(tr("Muestreo:")), choice(tr("Muestreo"), "moveInterpolation", [
                ["nearest", null, tr("Vecino más próximo")], ["nearestaa", null, tr("Vecino más próximo (suavizado)")], ["bilinear", null, tr("Bilineal")], ["multisample", null, tr("Multimuestra bilineal")],
                ["anisotropic", null, tr("Anisotrópico")], ["bicubic", null, tr("Bicúbico")]], { showText: true }));
            break;
        case "gamma":
            this.group(choice(tr("Gamma"), "moveGamma", [[true, "opt-gamma:1", tr("Gamma corregido")], [false, "opt-gamma:0", tr("Ignorar gama")]]));
            break;
        case "moveQuality":
            this.group(choice(tr("Calidad de selección"), "moveSelectionAntialias", [
                [false, "opt-selquality:0", tr("Calidad de selección pixelada")],
                [true, "opt-selquality:1", tr("Calidad de selección con antidentado")]]));
            break;
        case "antialias":
            this.group(choice(tr("Suavizado"), "antialias", [[true, "opt-aa:1", tr("Suavizado activado")],
                                                             [false, "opt-aa:0", tr("Suavizado desactivado")]], { popupSetting: "antialiasPopup" }));
            break;
        case "blend":
            this.group(choice(tr("Modo de fusión"), "blend", [...BlendModes.map((m) => [m, "opt-blend", tr(BlendNames[m][1])]),
                                                             ["overwrite", "opt-blend", tr("Sobrescribir")]], { showText: true }));
            break;
        case "flood":
            this.group(label(tr("Modo de saturación")), choice(tr("Modo de saturación"), "floodGlobal",
                                                              [[false, "opt-flood:0", tr("Contiguo")], [true, "opt-flood:1", tr("Global")]]));
            break;
        case "sampling":
            this.group(label(tr("Toma de muestras:")), choice(tr("Toma de muestras"), "sampleImage",
                                                               [[false, null, tr("Capa")], [true, null, tr("Imagen")]], { showText: true }));
            break;
        case "selectionMode":
            this.group(toggles("selectionMode", [
                ["replace", "opt-selmode:replace", tr("Modo de selección: %1", tr("Reemplazar"))],
                ["union", "opt-selmode:union", tr("Modo de selección: %1", tr("Sumar (unión) · Ctrl + clic izquierdo"))],
                ["exclude", "opt-selmode:exclude", tr("Modo de selección: %1", tr("Excluir · Alt + clic izquierdo"))],
                ["intersect", "opt-selmode:intersect", tr("Modo de selección: %1", tr("Intersecar · Alt + clic derecho"))],
                ["xor", "opt-selmode:xor", tr("Modo de selección: %1", tr("Invertir («xor») · Ctrl + clic derecho"))]]));
            break;
        case "afterSelect":
            this.group(label(tr("Después de seleccionar:")), choice(tr("Después de seleccionar"), "afterSelect", [
                ["none", "rectangleselect", tr("No cambiar de herramienta")],
                ["moveselection", "moveselection", tr("Cambiar a Mover selección")],
                ["moveselectedpixels", "moveselectedpixels", tr("Cambiar a Mover píxeles")]], { showText: true }));
            break;
        // Las herramientas de PhotoCraft.
        case "magnetic":
            // La anchura, un número que se escribe o se elige, con − y + (como el tamaño del pincel).
            this.group(label(tr("Anchura:")), stepper(false, (d) => stepPreset("magneticWidth", magneticWidths, d), tr("Reducir")),
                       editableCombo("magneticWidth", magneticWidths), stepper(true, (d) => stepPreset("magneticWidth", magneticWidths, d), tr("Aumentar")),
                       label(tr("Contraste:")), barSlider("magneticContrast", 1, 100, (v) => `${v}%`),
                       label(tr("Frecuencia:")), barSlider("magneticFrequency", 0, 100, (v) => `${v}`));
            break;
        case "objectFinder": {
            const subject = button([el("span", { textContent: tr("Seleccionar sujeto") })], tr("Selecciona el objeto principal de la imagen"),
                                   () => this.app.tools.find("objectselection")?.selectSubject());
            this.group(choice(tr("Buscador de objetos"), "objectFinder", [
                [true, "objectselection", tr("Buscador de objetos activado")],
                [false, "toolbar-deselect", tr("Buscador de objetos desactivado")]]), subject);
            break;
        }
        case "retouchSampling":
            this.group(label(tr("Toma de muestras:")), choice(tr("Toma de muestras"), "retouchSampleImage",
                                                               [[false, null, tr("Capa")], [true, null, tr("Imagen")]], { showText: true }));
            break;
        case "removeEach":
            this.group(choice(tr("Quitar después de cada trazo"), "removeEachStroke", [
                [true, "remove", tr("Quitar después de cada trazo")], [false, null, tr("Reunir trazos hasta pulsar Intro")]], { showText: true }));
            break;
        case "patch": {
            const source = choice(tr("Origen o destino"), "patchDestination", [[false, null, tr("Origen")], [true, null, tr("Destino")]],
                                  { showText: true });
            const structure = barSlider("patchStructure", 1, 7, (v) => `${v}`), color = barSlider("patchColor", 0, 10, (v) => `${v}`);
            const ca = el("span", { className: "group" }, [label(tr("Estructura:")), structure, label(tr("Color:")), color]);
            // Origen o destino en el modo normal; estructura y color según el contenido.
            ca.refresh = () => {
                const contentAware = tools().patchMode === "contentAware";
                source.style.display = contentAware ? "none" : "";
                ca.style.display = contentAware ? "" : "none";
                structure.refresh?.();
                color.refresh?.();
            };
            ca.refresh();
            this.group(label(tr("Parche:")), choice(tr("Parche"), "patchMode", [["normal", "patch", tr("Normal")],
                                                                              ["contentAware", "patch", tr("Según el contenido")]],
                                                   { showText: true }), source, ca);
            break;
        }
        case "healAligned":
            this.group(choice(tr("Alineado"), "healAligned", [[true, null, tr("Alineado")], [false, null, tr("Sin alinear")]], { showText: true }));
            break;
        case "spotType":
            this.group(label(tr("Tipo:")), choice(tr("Tipo"), "spotType", [
                ["contentAware", "spothealing", tr("Según el contenido")], ["createTexture", "spothealing", tr("Crear textura")],
                ["proximityMatch", "spothealing", tr("Coincidencia por proximidad")]], { showText: true }));
            break;
        case "toneRange":
            this.group(label(tr("Rango:")), choice(tr("Rango"), "toneRange", [
                ["shadows", "burntool", tr("Sombras")], ["midtones", "dodgetool", tr("Medios tonos")],
                ["highlights", "dodgetool", tr("Iluminaciones")]], { showText: true }));
            break;
        case "exposure":
            this.group(label(tr("Exposición:")), stepper(false, () => set({ exposure: Math.max(1, tools().exposure - 1) }), tr("Reducir")),
                       barSlider("exposure", 1, 100, (v) => `${v}%`),
                       stepper(true, () => set({ exposure: Math.min(100, tools().exposure + 1) }), tr("Aumentar")));
            break;
        case "protectTones":
            this.group(choice(tr("Proteger tonos"), "protectTones", [[true, null, tr("Proteger tonos")], [false, null, tr("Sin proteger tonos")]],
                              { showText: true }));
            break;
        case "retouchStrength":
            this.group(label(tr("Intensidad:")), stepper(false, () => set({ retouchStrength: Math.max(1, tools().retouchStrength - 1) }), tr("Reducir")),
                       barSlider("retouchStrength", 1, 100, (v) => `${v}%`),
                       stepper(true, () => set({ retouchStrength: Math.min(100, tools().retouchStrength + 1) }), tr("Aumentar")));
            break;
        case "protectDetail":
            this.group(choice(tr("Proteger detalles"), "protectDetail", [[true, null, tr("Proteger detalles")], [false, null, tr("Sin proteger detalles")]],
                              { showText: true }));
            break;
        case "selectionQuality":
            this.group(choice(tr("Calidad de selección"), "selectionAntialias", [
                [false, "opt-selquality:0", tr("Calidad de selección pixelada")],
                [true, "opt-selquality:1", tr("Calidad de selección con antidentado")]]));
            break;
        case "rectMode": {
            const w = el("input", { type: "number", min: 1, style: { width: "52px" } });
            const h = el("input", { type: "number", min: 1, style: { width: "52px" } });
            w.addEventListener("change", () => set({ fixedWidth: Math.max(1, Number(w.value) || 1) }));
            h.addEventListener("change", () => set({ fixedHeight: Math.max(1, Number(h.value) || 1) }));
            const sizes = el("span", { className: "group" }, [label(tr("Ancho:")), w, label(tr("Alto:")), h]);
            sizes.refresh = () => {
                sizes.style.display = tools().rectMode === "normal" ? "none" : "";
                w.value = tools().fixedWidth;
                h.value = tools().fixedHeight;
            };
            this.group(choice(tr("Modo de selección rectangular"), "rectMode", [["normal", "opt-rectmode:normal", tr("Cualquier tamaño")],
                                                       ["fixedratio", "opt-rectmode:ratio", tr("Proporción")],
                                                       ["fixedsize", "opt-rectmode:size", tr("Tamaño fijo")]]), sizes);
            sizes.refresh();
            break;
        }
        case "gradient":
            this.group(toggles("gradient", [
                ["linear", "opt-gradient:linear", tr("Lineal")], ["reflected", "opt-gradient:reflected", tr("Lineal (reflejado)")],
                ["diamond", "opt-gradient:diamond", tr("Rombo")], ["radial", "opt-gradient:radial", tr("Radial")],
                ["conical", "opt-gradient:conical", tr("Cónico")],
                ["spiralcw", "opt-gradient:spiralcw", tr("Espiral (en el sentido de las agujas del reloj)")],
                ["spiralccw", "opt-gradient:spiralccw", tr("Espiral (en sentido contrario a las agujas del reloj)")]]));
            this.group(choice(tr("Modo"), "gradientTransparency", [[false, null, tr("Modo de color")],
                                                                   [true, null, tr("Modo de transparencia")]], { showText: true }));
            this.group(choice(tr("Repetición"), "gradientRepeat", [["none", null, tr("Sin repetición")],
                                                                   ["wrapped", null, tr("Repetir envuelto")],
                                                                   ["reflected", null, tr("Repetición reflejada")]], { showText: true }));
            break;
        case "shape":
            // Por secciones, como en Kaint, y al final las personalizadas (.xaml).
            this.group(choice(tr("Forma (A / Mayús+A)"), "shape", [
                ...ShapeGroups.flatMap(([group, ids]) => [{ section: tr(group) }, ...ids.map((id) => [id, `opt-shape:${id}`, tr(shapeName(id))])]),
                ...(CustomShapes.all().length ? [{ section: tr("Formas personalizadas") }] : []),
                ...CustomShapes.all().map((c) => [`custom:${c.id}`, `opt-shape:custom:${c.id}`, c.name])], { grid: 8, showText: true }));
            break;
        case "shapeStyle":
            this.group(choice(tr("Tipo de dibujo"), "shapeStyle", [
                ["outline", "opt-style:outline", tr("Dibujar el contorno de la forma")],
                ["fill", "opt-style:fill", tr("Dibujar forma rellena")],
                ["both", "opt-style:both", tr("Dibuja una forma rellena con contorno")]]));
            break;
        case "dash":
            this.group(label(tr("Estilo:")), choice(tr("Estilo de guion ( . )"), "dash", [
                ["solid", () => dashIcon("solid"), tr("Sólido")], ["dash", () => dashIcon("dash"), tr("Guiones")],
                ["dot", () => dashIcon("dot"), tr("Punteado")], ["dashdot", () => dashIcon("dashdot"), tr("Guion, punto")],
                ["dashdotdot", () => dashIcon("dashdotdot"), tr("Guion, punto, punto")]]));
            break;
        case "caps": {
            const caps = (end) => [["flat", `opt-cap:flat:${end}`, tr("Línea")], ["round", `opt-cap:round:${end}`, tr("Redondeado")],
                                   ["arrow", `opt-cap:arrow:${end}`, tr("Flecha")], ["filled", `opt-cap:filled:${end}`, tr("Flecha rellena")]];
            this.group(choice(tr("Inicio de la línea ( , )"), "startCap", caps("start")), choice(tr("Final de la línea ( / )"), "endCap", caps("end")));
            break;
        }
        case "curve":
            this.group(toggles("curveType", [["straight", "opt-curve:straight", tr("Directo")], ["spline", "opt-curve:spline", tr("Curva segmentaria")],
                                             ["bezier", "opt-curve:bezier", tr("Bézier")]]));
            break;
        case "text": {
            // Las fuentes del navegador y las que se añadieron en Configuración > Fuentes.
            const family = el("select", { style: { width: "150px" } },
                              [...FontFamilies, ...UserFonts.families().map((f) => `"${f}"`)].map((f) => el("option", { value: f, textContent: f.split(",")[0].replace(/"/g, "") })));
            family.addEventListener("change", () => set({ fontFamily: family.value }));
            family.refresh = () => { family.value = tools().fontFamily; };
            // N, K, S y abc con su estilo, como los botones de Paint.NET en español (textToggle de Kaint).
            const style = [["bold", tr("N"), tr("Negrita"), { fontWeight: "bold" }], ["italic", tr("K"), tr("Cursiva"), { fontStyle: "italic" }],
                           ["underline", tr("S"), tr("Subrayado"), { textDecoration: "underline" }],
                           ["strikeout", tr("abc"), tr("Tachado"), { textDecoration: "line-through" }]].map(([key, t, tip, css]) => {
                const b = button([el("span", { textContent: t, style: css })], tip, () => set({ [key]: !tools()[key] }));
                b.refresh = () => b.classList.toggle("checked", !!tools()[key]);
                return b;
            });
            // Zalgo, junto a Subrayado: el botón lo activa y la flecha elige el tipo (elegir uno también
            // lo activa).
            const zalgoButton = button([el("span", { textContent: "Z\u0334\u0359" })], tr("Zalgo: marcas apiladas encima y debajo de cada letra (la flecha elige el tipo)"),
                                       () => set({ zalgo: !tools().zalgo }));
            zalgoButton.refresh = () => zalgoButton.classList.toggle("checked", !!tools().zalgo);
            const zalgoArrow = el("button", { className: "tbutton choice zalgo-type", title: tr("Tipo de zalgo") }, [el("span", { className: "arrow", textContent: "▼" })]);
            zalgoArrow.addEventListener("click", () => {
                const r = zalgoArrow.getBoundingClientRect();
                popupMenu(ZalgoTypes.map((name, i) => ({ text: tr(name), checked: (tools().zalgoType ?? 1) === i, run: () => set({ zalgoType: i, zalgo: true }) })),
                          r.left, r.bottom);
            });
            style.splice(3, 0, zalgoButton, zalgoArrow);
            const metric = choice(tr("Unidad del tamaño de letra"), "fontMetric", [["points", "opt-fontmetric:points", tr("Puntos (PPP de imagen)")],
                                                                                    ["fixed96", "opt-fontmetric:fixed96", tr("Fijo (96 PPP)")]]);
            const rendering = choice(tr("Modo de representación del texto"), "textRendering", [["smooth", null, tr("Suave")],
                ["sharpModern", null, tr("Nítido (moderno)")], ["sharpClassic", null, tr("Nítido (clásico)")]], { showText: true });
            this.group(label(tr("Tipo de letra:")), family, stepper(false, (d) => stepPreset("fontSize", fontSizes, d), tr("Reducir")),
                       editableCombo("fontSize", fontSizes, 56), stepper(true, (d) => stepPreset("fontSize", fontSizes, d), tr("Aumentar")), metric);
            this.group(...style, rendering);
            this.group(toggles("textAlign", [["left", "opt-align:left", tr("Alinear a la izquierda")],
                                             ["center", "opt-align:center", tr("Centrar")], ["right", "opt-align:right", tr("Alinear a la derecha")]]));
            break;
        }
        case "picker":
            this.group(label(tr("Toma de muestras:")),
                       choice(tr("Tamaño de la muestra"), "pickerSize", [1, 3, 5, 11, 31, 51].map((n) => [n, `opt-sample:${n}`, n === 1 ? tr("Píxel") : tr("%1 × %1 píxeles", n)]), { showText: true }),
                       choice(tr("Toma de muestras"), "pickerSampleImage", [[false, null, tr("Capa")], [true, null, tr("Imagen")]], { showText: true }));
            this.group(label(tr("Después de pulsar:")), choice(tr("Después de pulsar"), "pickerAfter", [
                ["stay", null, tr("No cambiar de herramienta")], ["previous", null, tr("Cambiar a la herramienta anterior")],
                ["pencil", null, tr("Cambiar a la herramienta Lápiz")]], { showText: true }));
            break;
        case "recolor":
            this.group(label(tr("Muestreo:")), choice(tr("Muestreo"), "recolorSampling", [
                ["once", "opt-recolor:once", tr("Muestreo: una vez")], ["secondary", "opt-recolor:secondary", tr("Muestreo: Color secundario")]]));
            break;
        case "finish": {
            const b = button([el("span", { textContent: "✓" }), el("span", { textContent: tr("Acabado") })],
                             tr("Aplicar lo que se está editando (Intro)"), () => this.app.tools.current?.finish());
            this.group(b);
            break;
        }
        }
        void tool;
    }
}

// Las secciones de Configuración > Herramientas de Paint.NET 5 (ToolOptionsEditor::sectionNames de
// Kaint) con las opciones de cada una.
const sections = () => [
    [tr("Pincel y relleno"), ["brushSize", "hardness", "spacing", "fill"]],
    [tr("Forma y estilo"), ["shape", "shapeStyle", "cornerRadius", "curve", "dash", "caps"]],
    [tr("Selección"), ["selectionMode", "rectMode", "afterSelect"]],
    [tr("Mover píxeles"), ["interpolation", "gamma"]],
    [tr("Texto"), ["text"]],
    [tr("Degradado"), ["gradient"]],
    [tr("Varita mágica, cubo de pintura y volver a colorear"), ["flood", "tolerance", "tolAlpha", "recolor"]],
    [tr("Selector de color"), ["picker"]],
    [tr("Muestreo"), ["sampling"]],
    [tr("Opciones"), ["smoothing", "pressure", "antialias", "accumulate", "blend", "selectionQuality", "moveQuality"]],
];

// Todas las opciones, por secciones (ToolOptionsPanel de Kaint): las predeterminadas de
// Configuración > Herramientas.
export class ToolOptionsPanel extends ToolOptions {
    constructor(app, model) {
        super(el("div", { className: "tool-options-panel" }), app, model);
    }

    rebuild() {
        this.element.replaceChildren();
        this.controls = [];
        // (Sin esto, cada cambio rehacía todo el panel, y la ventana del suavizado se cerraba nada
        // más elegir una opción: su botón ya no estaba.)
        this.advancedShown = !!this.model.tools.advancedBrush;
        const used = new Set(this.app.tools.tools.flatMap((t) => t.options));
        for (const [name, options] of sections()) {
            const shown = options.filter((o) => used.has(o));
            if (!shown.length)
                continue;
            this.target = el("div", { className: "flow" });
            this.element.append(el("h4", { className: "section", textContent: name }), this.target);
            for (const option of shown)
                this.addOption(option, null);
        }
    }

    group(...children) {
        const flat = children.flat().filter(Boolean);
        this.controls.push(...flat);
        this.target.appendChild(el("span", { className: "group" }, flat));
    }
}
