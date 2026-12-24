// Actualizaciones de kaint.html (1.3.2), como el aviso de Kaint para escritorio: cada media hora (y
// al volver a la pestaña) se mira la versión publicada en el mismo sitio que la página
// (js/version.js, sin caché), que es la que se cargaría al recargar. Si es más nueva, se ofrece
// actualizar: las imágenes abiertas se guardan en el navegador (IndexedDB, en OpenRaster, con sus
// cambios, su nombre y su orden), se renuevan en la caché del navegador los archivos de la página y
// se vuelve a cargar; al abrirse, la versión nueva las vuelve a abrir solas, como estaban.
// En Kaint.APK (los archivos van dentro de la app) y abierta como archivo local no hay nada que
// actualizar desde aquí.
import { VERSION, REPOSITORY } from "./version.js";
import { Settings } from "./Settings.js";
import { tr } from "./i18n.js";
import { encode, openFile, SaveFormats } from "./core/ImageIO.js";
import { readIcc } from "./core/ColorProfiles.js";

const CHECK_EVERY = 30 * 60 * 1000;
const DB = "kaint-update", STORE = "documents";

// Si 'a' es una versión más nueva que 'b' ("1.3.10" > "1.3.9"; "1.4.0-beta" cuenta como 1.4.0).
export function versionNewer(a, b) {
    const parts = (v) => String(v || "").replace(/^v/i, "").split(/[.-]/).map((x) => parseInt(x, 10) || 0);
    const x = parts(a), y = parts(b);
    for (let i = 0; i < Math.max(x.length, y.length, 3); ++i) {
        const d = (x[i] || 0) - (y[i] || 0);
        if (d)
            return d > 0;
    }
    return false;
}

// La versión que hay publicada junto a esta página (null si no se puede saber).
export async function publishedVersion() {
    try {
        const url = new URL("version.js", import.meta.url);
        url.searchParams.set("t", Date.now().toString(36));
        const r = await fetch(url, { cache: "no-store" });
        if (!r.ok)
            return null;
        const m = /VERSION\s*=\s*"([^"]+)"/.exec(await r.text());
        return m ? m[1] : null;
    } catch {
        return null;
    }
}

function openDb() {
    return new Promise((resolve, reject) => {
        const req = indexedDB.open(DB, 1);
        req.onupgradeneeded = () => req.result.createObjectStore(STORE, { keyPath: "order" });
        req.onsuccess = () => resolve(req.result);
        req.onerror = () => reject(req.error);
    });
}

async function request(mode, fn) {
    const db = await openDb();
    return new Promise((resolve, reject) => {
        const t = db.transaction(STORE, mode);
        const r = fn(t.objectStore(STORE));
        t.oncomplete = () => resolve(r?.result);
        t.onerror = () => reject(t.error);
    });
}

// Los archivos que la página ya cargó (los módulos .js, el .css, los iconos...), otra vez desde el
// servidor: así la caché del navegador no sirve los de la versión vieja al recargar.
async function refreshCachedFiles() {
    const urls = new Set([location.href.split("#")[0]]);
    for (const e of performance.getEntriesByType("resource")) {
        try {
            const u = new URL(e.name);
            if (u.origin === location.origin)
                urls.add(u.href);
        } catch {
            // (Una entrada sin dirección.)
        }
    }
    await Promise.all([...urls].map((u) => fetch(u, { cache: "reload" }).catch(() => null)));
}

export const Updater = {
    busy: false,
    offeredThisSession: null,

    // Busca solo, si se quiere (Configuración > Actualizaciones).
    start(app) {
        if (window.KaintAndroid || location.protocol === "file:")
            return;
        let last = 0;
        const check = () => {
            if (Settings.get("checkUpdates") === false || document.hidden)
                return;
            last = Date.now();
            this.check(app, false);
        };
        setTimeout(check, 15000);
        setInterval(check, CHECK_EVERY);
        document.addEventListener("visibilitychange", () => {
            if (!document.hidden && Date.now() - last > CHECK_EVERY)
                check();
        });
    },

    // 'interactive': desde «Buscar ahora» (avisa también si está al día o no se pudo comprobar).
    async check(app, interactive) {
        if (this.busy)
            return null;
        const latest = await publishedVersion();
        if (!latest || !versionNewer(latest, VERSION))
            return latest;
        // Con «No volver a recordar», la búsqueda automática ya no avisa; «Buscar ahora» sí. Y la
        // automática avisa una vez por versión y sesión.
        if (!interactive && (Settings.get("updateReminder") === false || this.offeredThisSession === latest))
            return latest;
        this.offeredThisSession = latest;
        await this.offer(app, latest);
        return latest;
    },

    async offer(app, latest) {
        const { Dialog, el, checkbox } = await import("./ui/Dialogs.js");
        const { icon } = await import("./ui/Icons.js");
        const dlg = new Dialog(tr("Actualizaciones"), { iconName: "settings-updates" });
        dlg.body.classList.add("update-dialog");
        const text = el("div", { className: "update-text" }, [
            el("p", { textContent: tr("Hay una versión nueva de Kaint: %1 (tienes la %2).", latest, VERSION) }),
            el("p", { className: "note", textContent: tr("Las imágenes abiertas se vuelven a abrir como están, con sus cambios sin guardar, al cargar la versión nueva.") }),
        ]);
        dlg.body.appendChild(el("div", { className: "update-row" }, [icon("settings-updates", 32), text]));
        const never = checkbox(tr("No volver a recordar"), Settings.get("updateReminder") === false);
        never.title = tr("Se puede volver a activar en Configuración > Actualizaciones.");
        dlg.body.appendChild(never);
        const update = el("button", { className: "pushbutton update-now", textContent: tr("Actualizar ahora") });
        update.title = tr("Guarda las imágenes abiertas en el navegador, carga la versión nueva y las vuelve a abrir.");
        const see = el("button", { className: "pushbutton", textContent: tr("Ver la versión nueva") });
        const close = el("button", { className: "pushbutton", textContent: tr("Cerrar") });
        update.addEventListener("click", () => dlg.close("update"));
        see.addEventListener("click", () => dlg.close("see"));
        close.addEventListener("click", () => dlg.close(null));
        dlg.buttons.append(update, see, close);
        dlg.defaultValue = "update";
        setTimeout(() => update.focus(), 0);
        const choice = await dlg.exec();
        const neverOn = !!never.input?.checked;
        Settings.set("updateReminder", !neverOn);
        if (choice === "see")
            window.open(`${REPOSITORY}/releases/tag/v${latest}`, "_blank", "noopener");
        else if (choice === "update")
            await this.apply(app);
    },

    // Guarda las imágenes, renueva los archivos y recarga la página.
    async apply(app) {
        if (this.busy)
            return;
        this.busy = true;
        app?.showMessage?.(tr("Actualizando Kaint…"), 60000);
        try {
            app?.tools?.finishCurrent?.();
            const ora = SaveFormats.find((f) => f.ext === "ora");
            const docs = app?.docs || [];
            await request("readwrite", (s) => s.clear());
            for (let i = 0; i < docs.length; ++i) {
                const doc = docs[i];
                // (Las imágenes de otro en una sesión de colaboración no se guardan: son suyas.)
                if (app?.collab?.isGuestDocument?.(doc))
                    continue;
                const data = await (await encode(doc, ora)).arrayBuffer();
                await request("readwrite", (s) => s.put({ order: i, data, docName: doc.name, fileName: doc.fileName, dpi: doc.dpi,
                                                          icc: doc.colorProfile?.icc || null, modified: doc.isModified(),
                                                          current: doc === app?.doc, time: Date.now() }));
            }
            await refreshCachedFiles();
        } catch (e) {
            this.busy = false;
            const { message } = await import("./ui/Dialogs.js");
            await message(tr("Actualizaciones"), tr("No se pudo preparar la actualización (%1). Guarda tus imágenes y recarga la página.", e?.message || e));
            return;
        }
        // (Sin la pregunta de «cambios sin guardar» al salir: están guardadas para la versión nueva.)
        if (app)
            app.updating = true;
        location.reload();
    },

    // Al abrir la página: las imágenes guardadas antes de actualizar, otra vez abiertas (y borradas
    // del navegador). Devuelve cuántas se abrieron.
    async restore(app) {
        let entries = [];
        try {
            // (Sin crear la base de datos si nunca se actualizó desde aquí.)
            if (indexedDB.databases && !(await indexedDB.databases()).some((d) => d.name === DB))
                return 0;
            entries = (await request("readonly", (s) => s.getAll())) || [];
        } catch {
            return 0;
        }
        if (!entries.length)
            return 0;
        const blank = app.doc;
        let current = null, opened = 0;
        for (const e of entries.sort((a, b) => a.order - b.order)) {
            try {
                const doc = await openFile(new File([e.data], "actualizacion.ora"));
                doc.name = e.docName || "";
                doc.fileName = e.fileName || "";
                doc.dpi = e.dpi || 96;
                doc.colorProfile = e.icc ? readIcc(e.icc) : null;
                // Con cambios sin guardar, sigue con la estrella; si no, como recién guardada.
                doc.cleanIndex = e.modified ? -1 : doc.history.index;
                app.addDocument(doc);
                if (e.current)
                    current = doc;
                ++opened;
            } catch {
                // Copia dañada: se pierde solo esa.
            }
        }
        try {
            await request("readwrite", (s) => s.clear());
        } catch {
            // Sin IndexedDB.
        }
        if (opened && blank && app.docs.includes(blank) && !blank.isModified() && blank.history.index === 0 && !blank.fileName)
            await app.closeDocument(blank, false);
        if (current)
            app.setCurrent(current);
        app.showMessage?.(tr("Kaint se actualizó a la versión %1.", VERSION), 8000);
        return opened;
    },
};
