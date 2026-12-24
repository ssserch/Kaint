// «Guardar como» propio de Kaint (1.3.2), como FileSaveDialog de Kaint para escritorio y el diálogo
// de Windows 10: los accesos a la izquierda, la barra de dirección con atrás, adelante y subir,
// «Nueva carpeta», la lista de la carpeta con solo los archivos del tipo elegido, el nombre y el tipo,
// Guardar y Cancelar, el aviso antes de reemplazar y la última carpeta usada. En el teléfono, a
// pantalla completa. Las opciones del formato se eligen después, en «Opciones de guardado».
// Va desactivado de fábrica (Configuración › Interfaz de usuario).
// Dónde puede guardar:
//  · «Descargas»: como siempre (el navegador lo descarga; en Kaint.APK, directamente en Descargas).
//  · En el navegador con acceso a las carpetas (Chrome, Edge): las carpetas que se añaden con
//    «Añadir carpeta…» (el navegador pide permiso), que se recuerdan.
//  · En Kaint.APK: las carpetas a las que Android da acceso (se elige con su selector la primera
//    vez; Android no deja dar acceso a la raíz del almacenamiento ni a Descargas: se guarda en ellas
//    con el acceso directo de «Descargas»).
import { Dialog, el, select, confirmDialog, message } from "./Dialogs.js";
import { icon } from "./Icons.js";
import { isPhone } from "./Mobile.js";
import { Settings } from "../Settings.js";
import { currentLanguage, tr } from "../i18n.js";
import { hasOptions } from "../core/Encode.js";

const DB = "kaint-folders", STORE = "folders";
const extOf = (n) => (/\.([^./\\]+)$/.exec(n)?.[1] || "").toLowerCase();
const baseOf = (n) => n.replace(/\.[^./\\]+$/, "");
const android = () => !!window.KaintAndroid?.listFolder;

// --- Las carpetas recordadas del navegador (sus FileSystemDirectoryHandle, en IndexedDB) -------------

function openDb() {
    return new Promise((resolve, reject) => {
        const req = indexedDB.open(DB, 1);
        req.onupgradeneeded = () => req.result.createObjectStore(STORE, { keyPath: "id" });
        req.onsuccess = () => resolve(req.result);
        req.onerror = () => reject(req.error);
    });
}

async function store(mode, fn) {
    const db = await openDb();
    return new Promise((resolve, reject) => {
        const t = db.transaction(STORE, mode);
        const r = fn(t.objectStore(STORE));
        t.oncomplete = () => resolve(r?.result);
        t.onerror = () => reject(t.error);
    });
}

async function savedFolders() {
    try {
        return (await store("readonly", (s) => s.getAll())) || [];
    } catch {
        return [];
    }
}

async function rememberFolder(handle) {
    // (La misma carpeta añadida otra vez no se repite.)
    for (const f of await savedFolders())
        if (await f.handle.isSameEntry?.(handle))
            return f;
    const entry = { id: `${Date.now().toString(36)}${Math.random().toString(36).slice(2, 6)}`, name: handle.name, handle };
    await store("readwrite", (s) => s.put(entry));
    return entry;
}

async function forgetFolder(id) {
    await store("readwrite", (s) => s.delete(id)).catch(() => {});
}

// --- Kaint.APK: las carpetas de Android (MainActivity: pickFolder, folders, listFolder...) --------

let folderPicked = null;
window.kaintFolderPicked = (uri, name) => {
    const done = folderPicked;
    folderPicked = null;
    done?.(uri ? { uri, name } : null);
};

function pickAndroidFolder(hint = "") {
    return new Promise((resolve) => {
        folderPicked?.(null);
        folderPicked = resolve;
        window.KaintAndroid.pickFolder(hint);
    });
}

function androidFolders() {
    try {
        return JSON.parse(window.KaintAndroid.folders() || "[]");
    } catch {
        return [];
    }
}

const blobToBase64 = (blob) => new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => resolve(String(reader.result).split(",")[1] || "");
    reader.onerror = () => reject(reader.error);
    reader.readAsDataURL(blob);
});

// Un «archivo» de Android que se escribe como los del navegador (createWritable), así App.writeFile
// y «Guardar» después lo tratan igual. 'docId': el del archivo ya existente (se reemplaza).
function androidHandle(tree, parentId, name, mime, docId = "") {
    return {
        name, kind: "file", android: true,
        sibling: (other) => androidHandle(tree, parentId, other, other.endsWith(".ora") ? "image/openraster" : mime),
        async createWritable() {
            const parts = [];
            return {
                write: async (data) => parts.push(data),
                close: async () => {
                    const base64 = await blobToBase64(new Blob(parts, { type: mime }));
                    const id = window.KaintAndroid.writeFile(tree, parentId, name, mime, base64, docId);
                    if (!id)
                        throw new Error(tr("Android no dejó escribir en esta carpeta."));
                    docId = id;
                },
            };
        },
    };
}

// Un archivo de una carpeta del navegador que se crea al escribirlo (si se cancela en «Opciones de
// guardado», no queda un archivo vacío). 'real': el FileSystemFileHandle, ya creado (el que se
// recuerda para «Guardar» y la sesión). 'sibling': otro de la misma carpeta (al guardar como .ora).
function lazyFsHandle(dir, name) {
    return {
        name, kind: "file", real: null,
        async createWritable() {
            this.real = await dir.getFileHandle(name, { create: true });
            return this.real.createWritable();
        },
        sibling: (other) => lazyFsHandle(dir, other),
    };
}

// «Descargas» en Kaint.APK: directamente en la carpeta Descargas del teléfono (sin el selector).
function downloadsHandle(name, mime) {
    if (!window.KaintAndroid?.saveToDownloads)
        return null;
    return {
        name, kind: "file", android: true,
        async createWritable() {
            const parts = [];
            return {
                write: async (data) => parts.push(data),
                close: async () => {
                    const base64 = await blobToBase64(new Blob(parts, { type: mime }));
                    if (!window.KaintAndroid.saveToDownloads(name, mime, base64))
                        throw new Error(tr("Android no dejó escribir en esta carpeta."));
                },
            };
        },
    };
}

// --- El diálogo ------------------------------------------------------------------------------

// 'formats': los de App.saveFormats(); 'suggested': el nombre propuesto. Devuelve
// { name, handle } (handle null: se descarga) o null si se cancela.
export async function fileSaveDialog(formats, suggested, title = tr("Guardar como")) {
    const phone = isPhone();
    const dlg = new Dialog(title, { iconName: "document-save-as" });
    dlg.element.classList.add("file-save-dialog");
    dlg.element.classList.toggle("phone-full", phone);
    dlg.fillScreenOnPhone();
    const formatFor = (n) => formats.find((f) => f.ext === extOf(n) || f.aliases?.includes(extOf(n)));

    // La barra de dirección y la de órdenes.
    const tool = (iconName, tip) => {
        const b = el("button", { className: "tbutton", title: tip, type: "button" });
        b.appendChild(icon(iconName, phone ? 24 : 16));
        return b;
    };
    const back = tool("go-previous", tr("Atrás (Alt+Izquierda)"));
    const forward = tool("go-next", tr("Adelante (Alt+Derecha)"));
    const up = tool("go-up", tr("Subir un nivel (Alt+Arriba)"));
    const address = el("div", { className: "fsd-address" });
    const newFolderButton = el("button", { className: "pushbutton flat", type: "button", title: tr("Crea una carpeta aquí y deja escribir su nombre.") },
                               [icon("folder-new", 16), el("span", { textContent: tr("Nueva carpeta") })]);
    const places = el("div", { className: "fsd-places", role: "listbox" });
    const list = el("div", { className: "fsd-list", tabIndex: 0 });
    const status = el("div", { className: "fsd-status" });
    const name = el("input", { type: "text", value: suggested, className: "fsd-name" });
    const type = select(formats.map((f) => [f.ext, `${tr(f.name)} (*.${[f.ext, ...(f.aliases || [])].join(" *.")})`]),
                        (formatFor(suggested) || formats.find((f) => f.ext === "png") || formats[0]).ext);
    const note = el("div", { className: "fsd-note" });
    dlg.body.append(
        el("div", { className: "fsd-bar" }, [back, forward, up, address]),
        el("div", { className: "fsd-commands" }, [newFolderButton]),
        el("div", { className: "fsd-main" }, [places, el("div", { className: "fsd-right" }, [list, status])]),
        el("div", { className: "form fsd-form" }, [el("label", { textContent: tr("Nombre:") }), name, el("label", { textContent: tr("Tipo:") }), type,
                                                   el("span"), note]));
    const save = dlg.addButton(tr("Guardar"), "ok", { isDefault: true });
    dlg.addButton(tr("Cancelar"), null);

    // Dónde se está: el sitio (descargas, una carpeta del navegador o de Android) y las carpetas de
    // dentro por las que se entró.
    let here = null, entries = [], history = [], at = -1, loading = 0;
    const chosenFormat = () => formats.find((f) => f.ext === type.value);
    const matches = (n) => {
        const f = chosenFormat(), e = extOf(n);
        return !!f && (e === f.ext || !!f.aliases?.includes(e));
    };

    const showNote = () => {
        const f = chosenFormat();
        const parts = [];
        if (here?.kind === "downloads")
            parts.push(android() ? tr("Se guarda en la carpeta Descargas del teléfono.") : tr("El navegador lo guarda en su carpeta de descargas."));
        if (f && !f.plugin && hasOptions(f.ext))
            parts.push(tr("Al guardar se eligen sus opciones (como la calidad o la profundidad de color)."));
        note.textContent = parts.join(" ");
    };

    const locale = currentLanguage();
    const sizeText = (b) => b == null ? "" : b < 1024 ? tr("%1 bytes", b) : `${(b / 1024 / (b >= 1048576 ? 1024 : 1)).toLocaleString(locale, { maximumFractionDigits: 1 })} ${b >= 1048576 ? "MiB" : "KiB"}`;
    const dateText = (t) => t ? new Date(t).toLocaleString(locale, { dateStyle: "short", timeStyle: "short" }) : "";

    const renderList = () => {
        list.replaceChildren();
        const head = el("div", { className: "fsd-row fsd-head" }, [el("span", { textContent: tr("Nombre") }), el("span", { textContent: tr("Fecha de modificación") }),
                                                                    el("span", { textContent: tr("Tipo") }), el("span", { textContent: tr("Tamaño") })]);
        list.appendChild(head);
        const shown = entries.filter((e) => e.dir || matches(e.name))
            .sort((a, b) => (b.dir - a.dir) || a.name.localeCompare(b.name, locale, { numeric: true, sensitivity: "base" }));
        for (const e of shown) {
            const row = el("div", { className: "fsd-row", tabIndex: -1 }, [
                el("span", { className: "fsd-file" }, [icon(e.dir ? "folder" : "image-x-generic", phone ? 24 : 16), el("span", { textContent: e.name })]),
                el("span", { textContent: dateText(e.modified) }),
                el("span", { textContent: e.dir ? tr("Carpeta de archivos") : extOf(e.name) ? tr("Archivo %1", extOf(e.name).toUpperCase()) : tr("Archivo") }),
                el("span", { textContent: e.dir ? "" : sizeText(e.size) }),
            ]);
            row.addEventListener("click", () => {
                list.querySelectorAll(".selected").forEach((r) => r.classList.remove("selected"));
                row.classList.add("selected");
                if (!e.dir)
                    name.value = e.name;
                // En el teléfono, un toque entra en la carpeta.
                if (e.dir && phone)
                    enter(e);
            });
            row.addEventListener("dblclick", () => (e.dir ? enter(e) : (name.value = e.name, dlg.accept("ok"))));
            list.appendChild(row);
        }
        if (!shown.length && !status.textContent)
            list.appendChild(el("div", { className: "fsd-empty", textContent: here?.kind === "downloads" ? "" : tr("No hay archivos de este tipo en esta carpeta.") }));
    };

    const placeOf = (loc) => loc?.kind === "downloads" ? "downloads" : loc?.kind === "fs" ? `fs:${loc.id}` : loc?.kind === "android" ? `android:${loc.tree}` : "";
    const updateBar = () => {
        back.disabled = at <= 0;
        forward.disabled = at >= history.length - 1;
        up.disabled = !here?.stack?.length;
        newFolderButton.disabled = !here || here.kind === "downloads" || !!status.dataset.blocked;
        address.textContent = !here ? "" : [here.label, ...(here.stack || []).map((s) => s.name)].join(" › ");
        for (const p of places.children)
            p.classList.toggle("selected", p.dataset.place === placeOf(here));
        save.disabled = !name.value.trim() || !here;
        showNote();
    };

    // El directorio de un sitio del navegador (el de dentro, si se entró en carpetas).
    const fsDir = (loc) => loc.stack.length ? loc.stack[loc.stack.length - 1].handle : loc.handle;
    const androidDir = (loc) => loc.stack.length ? loc.stack[loc.stack.length - 1].id : "";

    const load = async () => {
        const ticket = ++loading;
        entries = [];
        status.textContent = "";
        delete status.dataset.blocked;
        renderList();
        if (!here)
            return updateBar();
        if (here.kind === "fs") {
            // El permiso de escribir en la carpeta (el navegador lo vuelve a pedir en cada sesión).
            let permission = await here.handle.queryPermission?.({ mode: "readwrite" }) ?? "granted";
            if (permission !== "granted") {
                status.dataset.blocked = "1";
                status.replaceChildren(el("span", { textContent: tr("Kaint necesita permiso para guardar en «%1».", here.handle.name) }),
                                       el("button", { className: "pushbutton", type: "button", textContent: tr("Permitir"),
                                                      onclick: async () => {
                                                          permission = await here.handle.requestPermission({ mode: "readwrite" }).catch(() => "denied");
                                                          if (permission === "granted")
                                                              load();
                                                      } }));
                return updateBar();
            }
            const out = [];
            try {
                for await (const [n, h] of fsDir(here).entries()) {
                    if (out.length >= 3000)
                        break;
                    out.push({ name: n, dir: h.kind === "directory", handle: h });
                }
                await Promise.all(out.filter((e) => !e.dir && matches(e.name)).map(async (e) => {
                    const f = await e.handle.getFile().catch(() => null);
                    e.size = f?.size;
                    e.modified = f?.lastModified;
                }));
            } catch (err) {
                status.textContent = tr("No se pudo leer la carpeta (%1).", err?.message || err);
            }
            if (ticket !== loading)
                return;
            entries = out;
        } else if (here.kind === "android") {
            try {
                entries = JSON.parse(window.KaintAndroid.listFolder(here.tree, androidDir(here)) || "[]");
            } catch (err) {
                status.textContent = tr("No se pudo leer la carpeta (%1).", err?.message || err);
            }
        }
        renderList();
        updateBar();
    };

    const go = (loc, record = true) => {
        here = loc;
        if (record) {
            history = history.slice(0, at + 1);
            history.push({ ...loc, stack: [...(loc.stack || [])] });
            at = history.length - 1;
        }
        return load();
    };
    const enter = (e) => {
        if (!here || here.kind === "downloads")
            return;
        go({ ...here, stack: [...here.stack, here.kind === "fs" ? { name: e.name, handle: e.handle } : { name: e.name, id: e.id }] });
    };
    back.addEventListener("click", () => at > 0 && go({ ...history[--at] }, false));
    forward.addEventListener("click", () => at < history.length - 1 && go({ ...history[++at] }, false));
    up.addEventListener("click", () => here?.stack?.length && go({ ...here, stack: here.stack.slice(0, -1) }));

    // Los accesos.
    const placeButton = (iconName, label, key, onClick, onForget = null) => {
        const b = el("div", { className: "fsd-place", role: "option", tabIndex: 0, title: label }, [icon(iconName, phone ? 24 : 16), el("span", { textContent: label })]);
        b.dataset.place = key;
        b.addEventListener("click", onClick);
        b.addEventListener("keydown", (e) => e.key === "Enter" && onClick());
        if (onForget) {
            const x = el("button", { className: "fsd-forget", type: "button", title: tr("Quitar de la lista (la carpeta no se borra)"), textContent: "×" });
            x.addEventListener("click", (e) => {
                e.stopPropagation();
                onForget();
            });
            b.appendChild(x);
        }
        places.appendChild(b);
        return b;
    };
    const downloads = { kind: "downloads", label: tr("Descargas"), stack: [] };
    const fillPlaces = async () => {
        places.replaceChildren();
        placeButton("folder-download", tr("Descargas"), "downloads", () => go(downloads));
        if (android()) {
            // Las carpetas con acceso; las de siempre del teléfono, para dar acceso empezando por ellas.
            const granted = androidFolders();
            for (const f of granted)
                placeButton("folder", f.name, `android:${f.uri}`, () => go({ kind: "android", tree: f.uri, label: f.name, stack: [] }),
                            () => {
                                window.KaintAndroid.forgetFolder?.(f.uri);
                                if (here?.tree === f.uri)
                                    go(downloads);
                                fillPlaces();
                            });
            for (const [hint, label, iconName] of [["Pictures", tr("Imágenes"), "folder-pictures"], ["DCIM", tr("DCIM (cámara)"), "folder-pictures"],
                                                   ["Documents", tr("Documentos"), "folder-documents"]]) {
                if (granted.some((f) => decodeURIComponent(f.uri).endsWith(`primary:${hint}`)))
                    continue;
                placeButton(iconName, label, `hint:${hint}`, () => addAndroidFolder(hint));
            }
            placeButton("folder-new", tr("Añadir carpeta…"), "add", () => addAndroidFolder(""));
        } else if (window.showDirectoryPicker) {
            for (const f of await savedFolders())
                placeButton("folder", f.name, `fs:${f.id}`, () => go({ kind: "fs", id: f.id, handle: f.handle, label: f.name, stack: [] }),
                            async () => {
                                await forgetFolder(f.id);
                                if (here?.id === f.id)
                                    go(downloads);
                                fillPlaces();
                            });
            placeButton("folder-new", tr("Añadir carpeta…"), "add", async () => {
                try {
                    const handle = await window.showDirectoryPicker({ id: "kaint-save", mode: "readwrite" });
                    const f = await rememberFolder(handle);
                    await fillPlaces();
                    go({ kind: "fs", id: f.id, handle: f.handle, label: f.name, stack: [] });
                } catch (e) {
                    if (e?.name !== "AbortError")
                        message(tr("Guardar como"), tr("No se pudo abrir la carpeta (%1).", e?.message || e));
                }
            });
        }
        updateBar();
    };
    const addAndroidFolder = async (hint) => {
        const f = await pickAndroidFolder(hint);
        if (!f)
            return;
        await fillPlaces();
        go({ kind: "android", tree: f.uri, label: f.name, stack: [] });
    };

    newFolderButton.addEventListener("click", async () => {
        if (!here || here.kind === "downloads")
            return;
        const base = tr("Nueva carpeta");
        let n = base;
        for (let i = 2; entries.some((e) => e.name.toLowerCase() === n.toLowerCase()); ++i)
            n = `${base} (${i})`;
        // El nombre, escrito en la lista (como en el Explorador): Intro lo crea, Esc no.
        const input = el("input", { type: "text", value: n, className: "fsd-rename" });
        const row = el("div", { className: "fsd-row selected" }, [el("span", { className: "fsd-file" }, [icon("folder", 16), input])]);
        list.insertBefore(row, list.children[1] || null);
        input.focus();
        input.select();
        let done = false;
        const finish = async (ok) => {
            if (done)
                return;
            done = true;
            const wanted = input.value.trim().replace(/[\\/:*?"<>|]/g, "");
            row.remove();
            if (!ok || !wanted)
                return;
            try {
                if (here.kind === "fs") {
                    await fsDir(here).getDirectoryHandle(wanted, { create: true });
                } else if (!window.KaintAndroid.makeFolder(here.tree, androidDir(here), wanted)) {
                    throw new Error(tr("Android no dejó escribir en esta carpeta."));
                }
            } catch (e) {
                message(tr("Nueva carpeta"), tr("No se pudo crear la carpeta (%1).", e?.message || e));
            }
            load();
        };
        input.addEventListener("keydown", (e) => {
            e.stopPropagation();
            if (e.key === "Enter") {
                e.preventDefault();
                finish(true);
            } else if (e.key === "Escape") {
                e.preventDefault();
                finish(false);
            }
        });
        input.addEventListener("blur", () => finish(true));
    });

    // Con otro tipo, la extensión del nombre pasa a la suya y la lista muestra los de ese tipo.
    type.addEventListener("change", () => {
        const n = name.value;
        if (formatFor(n) || !extOf(n))
            name.value = `${baseOf(n)}.${type.value}`;
        renderList();
        updateBar();
    });
    name.addEventListener("input", () => {
        const f = formatFor(name.value);
        if (f && f.ext !== type.value) {
            type.value = f.ext;
            renderList();
        }
        updateBar();
    });
    dlg.body.addEventListener("keydown", (e) => {
        if (e.altKey && ["ArrowLeft", "ArrowRight", "ArrowUp"].includes(e.key)) {
            e.preventDefault();
            ({ ArrowLeft: back, ArrowRight: forward, ArrowUp: up })[e.key].click();
        } else if (e.key === "Backspace" && e.target === list) {
            up.click();
        }
    });

    // Al aceptar: el nombre con la extensión del tipo, y el aviso si ya existe.
    let result = null;
    dlg.validate = (value) => {
        if (value !== "ok")
            return true;
        if (!here)
            return false;
        let n = name.value.trim().replace(/[\\/:*?"<>|]/g, "_");
        if (!n)
            return false;
        // El nombre de una carpeta de aquí: se entra en ella.
        const folder = entries.find((e) => e.dir && e.name === n);
        if (folder) {
            enter(folder);
            name.value = suggested;
            return false;
        }
        const f = chosenFormat();
        if (!matches(n))
            n = formatFor(n) ? `${baseOf(n)}.${f.ext}` : `${n}.${f.ext}`;
        const existing = entries.find((e) => !e.dir && e.name.toLowerCase() === n.toLowerCase());
        (async () => {
            if (existing && !(await confirmDialog(tr("Confirmar Guardar como"), tr("«%1» ya existe.\n¿Quieres reemplazarlo?", n), tr("Sí"), "dialog-warning")))
                return;
            let handle = null;
            try {
                if (here.kind === "fs")
                    handle = lazyFsHandle(fsDir(here), existing?.name || n);
                else if (here.kind === "android")
                    handle = androidHandle(here.tree, androidDir(here), existing?.name || n, f.mime || "application/octet-stream", existing?.id || "");
                else if (here.kind === "downloads" && android())
                    handle = downloadsHandle(n, f.mime || "application/octet-stream");
            } catch (e) {
                await message(tr("Guardar como"), tr("No se pudo guardar «%1»:\n%2", n, String(e?.message || e)));
                return;
            }
            // La última carpeta usada (las de Android y del navegador, por su ruta de nombres).
            Settings.set("saveDialogLast", here.kind === "downloads" ? { kind: "downloads" }
                : here.kind === "fs" ? { kind: "fs", id: here.id, path: here.stack.map((s) => s.name) }
                : { kind: "android", tree: here.tree, label: here.label, path: here.stack.map((s) => ({ id: s.id, name: s.name })) });
            result = { name: n, handle };
            dlg.close("ok");
        })();
        return false;
    };

    // Dónde empieza: en la última carpeta usada (si sigue ahí) o en Descargas.
    await fillPlaces();
    const last = Settings.get("saveDialogLast");
    let start = downloads;
    try {
        if (last?.kind === "fs") {
            const f = (await savedFolders()).find((x) => x.id === last.id);
            if (f) {
                start = { kind: "fs", id: f.id, handle: f.handle, label: f.name, stack: [] };
                if ((await f.handle.queryPermission?.({ mode: "readwrite" })) === "granted") {
                    let dir = f.handle;
                    for (const n of last.path || []) {
                        dir = await dir.getDirectoryHandle(n);
                        start.stack.push({ name: n, handle: dir });
                    }
                }
            }
        } else if (last?.kind === "android" && android() && androidFolders().some((f) => f.uri === last.tree)) {
            start = { kind: "android", tree: last.tree, label: last.label || "", stack: [...(last.path || [])] };
        }
    } catch {
        // (La carpeta de dentro ya no existe: la de arriba.)
        start = { ...start, stack: [] };
    }
    go(start);
    setTimeout(() => {
        name.focus();
        name.setSelectionRange(0, baseOf(name.value).length);
    }, 0);
    const answer = await dlg.exec();
    return answer === "ok" ? result : null;
}
