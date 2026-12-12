// Menús: la barra de menús y los menús emergentes (también los contextuales y los de los botones
// con opciones). Una entrada es una acción, "-" (separador), { section } (título de sección) o
// { text, icon, shortcut, checked, enabled, run, submenu, badge }. 'badge' es un icono a la derecha,
// donde va la flecha de los submenús (la pieza de puzle de los efectos de complementos). Aparecen
// con el fundido de paint.js (kaint.css).
import { icon } from "./Icons.js";
import { mnemonicHtml, plain } from "../i18n.js";

let openMenus = [];

// Como en Windows, pulsar Alt subraya las letras de acceso (kaint.css); un clic o cerrar los
// menús lo quita.
function altShortcuts(on) {
    document.documentElement.classList.toggle("alt-held", on);
}

document.addEventListener("keydown", (e) => {
    if (e.key === "Alt")
        altShortcuts(true);
}, true);
document.addEventListener("keyup", (e) => {
    if (e.key === "Alt" && !openMenus.length)
        altShortcuts(false);
}, true);
document.addEventListener("pointerdown", () => altShortcuts(false), true);
window.addEventListener("blur", () => altShortcuts(false));

export function closeMenus() {
    for (const m of openMenus)
        m.remove();
    openMenus = [];
    altShortcuts(false);
    document.querySelectorAll(".menubar.active").forEach((bar) => {
        bar.classList.remove("active");
        bar.querySelectorAll(".open").forEach((t) => t.classList.remove("open"));
    });
}

function normalize(entry) {
    if (entry === "-" || !entry)
        return entry;
    if (entry.isAction) {
        return {
            text: entry.text, icon: entry.icon, shortcut: entry.shortcutText(), checked: entry.checked?.(),
            enabled: entry.isEnabled(), run: () => entry.trigger(),
        };
    }
    return { enabled: true, ...entry, checked: typeof entry.checked === "function" ? entry.checked() : entry.checked };
}

// Abre un menú en (x, y) de la pantalla; 'level' es la profundidad (submenús).
// Con 'grid', las opciones van en una cuadrícula de iconos de esas columnas con un título por
// sección (el menú de formas de Paint.NET); su nombre sale al dejar el puntero encima.
// 'beside' es la opción de la que sale un submenú: va a su derecha y, si ahí no cabe, a su
// izquierda (como en Qt; antes se corría hacia dentro y tapaba el menú del que salía).
export function popupMenu(entries, x, y, { level = 0, onClose, minWidth, above = false, grid = 0, beside = null, className = "" } = {}) {
    const x0 = x, y0 = y;
    while (openMenus.length > level)
        openMenus.pop().remove();
    const menu = document.createElement("div");
    menu.className = "popup-menu" + (grid ? " grid-menu" : "") + (className ? ` ${className}` : "");
    if (minWidth)
        menu.style.minWidth = `${minWidth}px`;
    const items = [];
    let submenuTimer = 0;
    let cells = null;
    for (const raw of entries) {
        const entry = normalize(raw);
        if (!entry)
            continue;
        if (grid) {
            if (entry === "-")
                continue;
            if (entry.section !== undefined) {
                menu.appendChild(Object.assign(document.createElement("div"), { className: "grid-heading", textContent: plain(entry.section) }));
                cells = null;
                continue;
            }
            if (!cells) {
                cells = Object.assign(document.createElement("div"), { className: "grid" });
                cells.style.gridTemplateColumns = `repeat(${grid}, 30px)`;
                menu.appendChild(cells);
            }
            const cell = document.createElement("div");
            cell.className = "item cell" + (entry.checked ? " checked" : "");
            cell.title = plain(entry.text);
            if (entry.icon)
                cell.appendChild(typeof entry.icon === "string" ? icon(entry.icon, 24) : entry.icon);
            cell.addEventListener("pointerenter", () => {
                items.forEach((i) => i.classList.remove("active"));
                cell.classList.add("active");
            });
            cell.addEventListener("click", (e) => {
                e.stopPropagation();
                closeMenus();
                onClose?.();
                entry.run?.();
            });
            cell.entry = entry;
            items.push(cell);
            cells.appendChild(cell);
            continue;
        }
        // Barra de búsqueda (complemento Barras de búsqueda): al escribir, el menú se vuelve a abrir
        // con solo lo que coincide, también lo de sus submenús. (Solo los objetos: en "-" el
        // separador, 'search' es la función de las cadenas y salía una barra en cada separador.)
        if (typeof entry === "object" && entry.search === true) {
            const input = Object.assign(document.createElement("input"), { type: "search", placeholder: entry.placeholder || "", value: entry.value || "" });
            menu.appendChild(Object.assign(document.createElement("div"), { className: "menu-search" })).appendChild(input);
            menu.searchInput = input;
            input.addEventListener("input", () => {
                const query = input.value;
                const found = query.trim() ? searchEntries(entry.source, query) : entry.source;
                const shown = query.trim() && !found.length ? [{ text: entry.none || "—", enabled: false }] : found;
                const again = popupMenu([{ ...entry, value: query }, ...shown], x0, y0,
                                        { level, onClose, minWidth: Math.max(minWidth || 0, menu.offsetWidth), above, beside, className });
                again.searchInput.focus({ preventScroll: true });
                again.searchInput.setSelectionRange(query.length, query.length);
            });
            continue;
        }
        if (entry === "-") {
            if (menu.lastChild && !menu.lastChild.classList.contains("separator"))
                menu.appendChild(Object.assign(document.createElement("div"), { className: "separator" }));
            continue;
        }
        // Título de sección (como las de ChoiceButton::addSection de Kaint).
        if (entry.section !== undefined) {
            menu.appendChild(Object.assign(document.createElement("div"), { className: "section", textContent: plain(entry.section) }));
            continue;
        }
        const item = document.createElement("div");
        item.className = "item" + (entry.enabled === false ? " disabled" : "");
        // Icono, texto, atajo y flecha de submenú
        const iconBox = document.createElement("span");
        iconBox.className = "check";
        if (entry.icon)
            iconBox.appendChild(typeof entry.icon === "string" ? icon(entry.icon, 16) : entry.icon);
        else if (entry.checked)
            iconBox.textContent = "✓";
        if (entry.icon && entry.checked)
            item.style.background = "var(--selection)";
        item.appendChild(iconBox);
        const text = document.createElement("span");
        text.innerHTML = mnemonicHtml(entry.text);
        item.appendChild(text);
        const shortcut = document.createElement("span");
        shortcut.className = "shortcut";
        shortcut.textContent = entry.shortcut || "";
        item.appendChild(shortcut);
        const arrow = document.createElement("span");
        if (entry.submenu)
            arrow.className = "sub";
        else if (entry.badge)
            arrow.append(typeof entry.badge === "string" ? icon(entry.badge, 16) : entry.badge);
        item.appendChild(arrow);
        item.addEventListener("pointerenter", () => {
            items.forEach((i) => i.classList.remove("active"));
            item.classList.add("active");
            clearTimeout(submenuTimer);
            if (entry.submenu && entry.enabled !== false) {
                submenuTimer = setTimeout(() => {
                    const r = item.getBoundingClientRect();
                    popupMenu(entry.submenu(), r.right - 2, r.top - 4, { level: level + 1, beside: r, className });
                }, 120);
            } else {
                submenuTimer = setTimeout(() => {
                    while (openMenus.length > level + 1)
                        openMenus.pop().remove();
                }, 120);
            }
        });
        item.addEventListener("click", (e) => {
            e.stopPropagation();
            if (entry.enabled === false || entry.submenu)
                return;
            closeMenus();
            onClose?.();
            entry.run?.();
        });
        item.mnemonic = (entry.text.match(/&(.)/) || [])[1]?.toLowerCase();
        item.entry = entry;
        items.push(item);
        menu.appendChild(item);
    }
    document.body.appendChild(menu);
    // Dentro de la ventana
    const r = menu.getBoundingClientRect();
    if (beside && x + r.width > window.innerWidth - 2) {
        // Un submenú que no cabe a la derecha: a la izquierda o, si tampoco, del lado con más sitio.
        const left = beside.left + 2 - r.width;
        x = left >= 0 || beside.left > window.innerWidth - beside.right ? left : x;
    }
    menu.style.left = `${Math.max(0, Math.min(x, window.innerWidth - r.width - 2))}px`;
    // 'above': el menú sube desde y (botones de la barra de estado).
    menu.style.top = `${Math.max(0, Math.min(above ? y - r.height : y, window.innerHeight - r.height - 2))}px`;
    menu.items = items;
    menu.onCloseCallback = onClose;
    openMenus.push(menu);
    // (En pantallas táctiles no: sacaría el teclado cada vez que se abre el menú.)
    if (menu.searchInput && !matchMedia("(pointer: coarse)").matches)
        menu.searchInput.focus({ preventScroll: true });
    return menu;
}

const fold = (s) => s.normalize("NFD").replace(/[\u0300-\u036f]/g, "").toLowerCase();

// Las opciones de 'entries' (y de sus submenús) que contienen todas las palabras de 'query', con
// su ruta («Imagen › Girar 90°») por nombre.
export function searchEntries(entries, query, prefix = "") {
    const words = fold(query).split(/\s+/).filter(Boolean), out = [];
    const walk = (list, path) => {
        for (const raw of list) {
            const entry = normalize(raw);
            if (!entry || entry === "-" || entry.section !== undefined || entry.search || !entry.text || out.length >= 60)
                continue;
            const name = plain(entry.text), full = path ? `${path} › ${name}` : name;
            if (entry.submenu) {
                if (entry.enabled !== false)
                    walk(entry.submenu(), full);
            } else if (words.length && words.every((w) => fold(full).includes(w))) {
                out.push({ ...entry, text: full.replace(/&/g, "") });
            }
        }
    };
    walk(entries, prefix);
    return out;
}

// El menú con su barra de búsqueda arriba.
export function withSearch(entries, placeholder, none) {
    return [{ search: true, source: entries, placeholder, none }, "-", ...entries];
}

// Barra de búsqueda de la barra de menús: busca en todos los menús; Intro o un clic ejecuta.
// Ctrl+K la enfoca.
export function quickSearchInput(menuBar, placeholder, none) {
    const box = document.createElement("div");
    box.className = "quick-search";
    const input = Object.assign(document.createElement("input"), { type: "search", placeholder });
    box.appendChild(input);
    const show = () => {
        const query = input.value;
        if (!query.trim()) {
            closeMenus();
            return;
        }
        const found = [];
        for (const m of menuBar.menus)
            found.push(...searchEntries(m.entries(), query, plain(m.title)));
        const r = input.getBoundingClientRect();
        const menu = popupMenu(found.length ? found.slice(0, 40) : [{ text: none, enabled: false }], r.left, r.bottom, { minWidth: r.width });
        menu.classList.add("quick-search-results");
        menu.items[0]?.classList.add("active");
    };
    input.addEventListener("input", show);
    input.addEventListener("focus", () => input.value.trim() && show());
    document.addEventListener("keydown", (e) => {
        if ((e.ctrlKey || e.metaKey) && !e.shiftKey && !e.altKey && e.key.toLowerCase() === "k" && box.isConnected && !box.hidden) {
            e.preventDefault();
            input.focus();
            input.select();
        }
    });
    return box;
}

// Teclado dentro de los menús abiertos: flechas, Intro, Esc y teclas de acceso.
document.addEventListener("keydown", (e) => {
    if (!openMenus.length)
        return;
    const menu = openMenus[openMenus.length - 1];
    // Escribiendo en una barra de búsqueda: las letras son para ella.
    const inSearch = !!e.target?.closest?.(".menu-search, .quick-search");
    const items = menu.items.filter((i) => !i.classList.contains("disabled"));
    const current = items.findIndex((i) => i.classList.contains("active"));
    const select = (i) => {
        menu.items.forEach((it) => it.classList.remove("active"));
        items[(i + items.length) % items.length]?.classList.add("active");
    };
    if (e.key === "Escape") {
        openMenus.pop().remove();
        if (!openMenus.length)
            closeMenus();
    } else if (e.key === "ArrowDown") {
        select(current + 1);
    } else if (e.key === "ArrowUp") {
        select(current < 0 ? -1 : current - 1);
    } else if (e.key === "ArrowRight" && current >= 0 && items[current].entry.submenu) {
        const r = items[current].getBoundingClientRect();
        const sub = popupMenu(items[current].entry.submenu(), r.right - 2, r.top - 4, { level: openMenus.length, beside: r, className: menu.classList.contains("effect-menu") ? "effect-menu" : "" });
        sub.items[0]?.classList.add("active");
    } else if (e.key === "ArrowLeft" && openMenus.length > 1) {
        openMenus.pop().remove();
    } else if (e.key === "Enter" && current >= 0) {
        items[current].click();
    } else if (e.key === "Enter" && inSearch) {
        items[0]?.click();
    } else if (inSearch && e.key !== "Escape") {
        return;
    } else if (e.key.length === 1 && !e.ctrlKey && !e.metaKey) {
        const match = items.find((i) => i.mnemonic === e.key.toLowerCase());
        if (match) {
            match.classList.add("active");
            match.entry.submenu ? match.dispatchEvent(new Event("pointerenter")) : match.click();
        }
    } else {
        return;
    }
    e.preventDefault();
    e.stopPropagation();
}, true);

document.addEventListener("pointerdown", (e) => {
    if (openMenus.length && !e.target.closest(".popup-menu") && !e.target.closest(".menubar") && !e.target.closest(".quick-search"))
        closeMenus();
}, true);

window.addEventListener("blur", () => closeMenus());

export class MenuBar {
    constructor(element) {
        this.element = element;
        this.menus = [];
    }

    // menus: [{ title, entries: () => [...] }]
    setMenus(menus) {
        this.menus = menus;
        this.element.innerHTML = "";
        for (const m of menus) {
            const title = document.createElement("div");
            title.className = "menu-title";
            if (m.id)
                title.dataset.menu = m.id;
            title.innerHTML = mnemonicHtml(m.title);
            title.title = "";
            title.addEventListener("pointerdown", (e) => {
                e.preventDefault();
                if (title.classList.contains("open")) {
                    closeMenus();
                    return;
                }
                this.open(title, m);
            });
            title.addEventListener("pointerenter", () => {
                if (this.element.classList.contains("active") && !title.classList.contains("open"))
                    this.open(title, m);
            });
            m.element = title;
            this.element.appendChild(title);
        }
    }

    open(title, m) {
        closeMenus();
        this.element.classList.add("active");
        title.classList.add("open");
        const r = title.getBoundingClientRect();
        let entries = m.entries();
        // Barras de búsqueda: con la suya arriba, si su configuración lo dice.
        const search = this.searchFor?.(m);
        if (search)
            entries = withSearch(entries, search.placeholder, search.none);
        popupMenu(entries, r.left, r.bottom, { level: 0, className: m.className || "" });
    }

    // Alt + letra abre el menú con esa tecla de acceso.
    openByMnemonic(key) {
        const m = this.menus.find((menu) => (menu.title.match(/&(.)/) || [])[1]?.toLowerCase() === key.toLowerCase());
        if (!m)
            return false;
        this.open(m.element, m);
        openMenus[0]?.items[0]?.classList.add("active");
        return true;
    }

    titleOf(text) {
        return plain(text);
    }
}
