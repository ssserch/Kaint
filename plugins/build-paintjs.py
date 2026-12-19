#!/usr/bin/env python3
"""Empaqueta los complementos de paint.js de plugins/*/src/ en .paintjs (ZIP con plugin.json y
plugin.js) y pone su SHA-256 y su tamaño en plugins/catalog.json y en la copia de Kaint.HTML.

    python3 plugins/build-paintjs.py                  # todos los de PACKAGES
    python3 plugins/build-paintjs.py kaint-looks      # solo ese
    python3 plugins/build-paintjs.py --flare PHOTOC/crates/algo/src/lens_flare_data.rs
        # vuelve a sacar plugins/photocraft/src/photocraft-render/lens-flare-data.json de las
        # tablas de Lens Flare de PhotoCraft (MIT OR Apache-2.0) antes de empaquetar

El ZIP sale siempre igual (fecha fija, UTF-8 y finales LF dentro, en cualquier sistema), así que
el SHA-256 solo cambia si cambia el código.
"""
import hashlib
import json
import re
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent
CATALOGS = [ROOT / "catalog.json", ROOT.parent / "KaintHTML" / "assets" / "plugins" / "catalog.json"]
# carpeta de las fuentes -> paquete (relativos a plugins/)
PACKAGES = {
    "kaint-looks": ("kaint/src/kaint-looks", "kaint/kaint-looks.paintjs"),
    "photocraft-render": ("photocraft/src/photocraft-render", "photocraft/photocraft-render.paintjs"),
}
FLARE_MARK = "/*@FLARE_DATA@*/ null"
FLARE_JSON = ROOT / "photocraft" / "src" / "photocraft-render" / "lens-flare-data.json"


def flare_tables(rust: Path) -> dict:
    """Las tablas de lens_flare_data.rs de PhotoCraft como {objetivo: [{b, r, s, y}, ...]}."""
    src = rust.read_text(encoding="utf-8")
    num = r"(-?[\d.]+(?:e-?\d+)?)"

    def n(x):
        v = float("%.5g" % float(x))
        return int(v) if v.is_integer() else v

    consts = {}
    for m in re.finditer(r"const (\w+): &\[(Radial|Streak|Ray)\] =\s*&\[(.*?)\];\n", src, re.S):
        name, kind, body = m.groups()
        items = []
        if kind == "Radial":
            for r in re.finditer(r"Radial \{\s*t: %s,\s*perp: %s,\s*knots: &\[(.*?)\],?\s*\}" % (num, num), body, re.S):
                knots = [n(v) for k in re.finditer(r"\(%s, \[%s, %s, %s\]\)" % ((num,) * 4), r.group(3)) for v in k.groups()]
                items.append([n(r.group(1)), n(r.group(2)), knots])
        elif kind == "Streak":
            pat = r"Streak \{ t: %s, perp: %s, angle: %s, half: %s, taper: %s, width: %s, rgb: \[%s, %s, %s\] \}" % ((num,) * 9)
            items = [[n(v) for v in r.groups()] for r in re.finditer(pat, body)]
        else:
            pat = r"Ray \{ angle: %s, r0: %s, r1: %s, fade: %s, rgb: \[%s, %s, %s\] \}" % ((num,) * 7)
            items = [[n(v) for v in r.groups()] for r in re.finditer(pat, body)]
        consts[name] = items
    names = {"ZOOM": "zoom", "PRIME35": "prime35", "PRIME105": "prime105", "MOVIE_PRIME": "moviePrime"}
    out = {}
    for m in re.finditer(r"pub\(super\) const (\w+): &\[Level\] = &\[(.*?)\];", src, re.S):
        levels = []
        for lv in re.finditer(r"Level \{ brightness: %s, radial: (\w+), streaks: (\w+), rays: (\w+) \}" % num, m.group(2)):
            b, r, s, y = lv.groups()
            levels.append({"b": n(b), "r": consts[r], "s": consts[s], "y": consts[y]})
        out[names[m.group(1)]] = levels
    # Que no se pierda nada al leerlas.
    read = sum(len(i[2]) // 4 for k, v in consts.items() if k.endswith("RADIAL") for i in v)
    knots = len(re.findall(r"\(%s, \[%s, %s, %s\]\)" % ((num,) * 4), src))
    if read != knots or sorted(out) != sorted(names.values()):
        sys.exit(f"lens_flare_data.rs: se leyeron {read} de {knots} nodos; ¿cambió el formato?")
    return out


def read_lf(path: Path) -> str:
    """El texto en UTF-8 con finales LF, aunque el checkout (Windows, core.autocrlf) tenga CRLF."""
    return path.read_bytes().decode("utf-8").replace("\r\n", "\n")


def write_keeping_eol(path: Path, text: str) -> None:
    """Escribe en UTF-8 con los finales de línea que ya tenía el archivo (LF o CRLF)."""
    if path.exists() and b"\r\n" in path.read_bytes():
        text = text.replace("\n", "\r\n")
    path.write_bytes(text.encode("utf-8"))


def build(name: str) -> tuple:
    src_dir, out = PACKAGES[name]
    src = ROOT / src_dir
    manifest_text = read_lf(src / "plugin.json")
    manifest = json.loads(manifest_text)
    code = read_lf(src / "plugin.js")
    if FLARE_MARK in code:
        code = code.replace(FLARE_MARK, read_lf(FLARE_JSON).strip())
    target = ROOT / out
    target.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(target, "w") as z:
        for file_name, data in (("plugin.json", manifest_text.encode()), ("plugin.js", code.encode())):
            info = zipfile.ZipInfo(file_name, date_time=(2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            info.create_system = 3  # "hecho en Unix" también en Windows, para que el ZIP no cambie
            z.writestr(info, data, compresslevel=9)
    data = target.read_bytes()
    return manifest, out, hashlib.sha256(data).hexdigest(), len(data)


def update_catalogs(manifest: dict, path: str, sha: str, size: int) -> None:
    for catalog in CATALOGS:
        if not catalog.exists():
            continue
        data = json.loads(read_lf(catalog))
        found = False
        for section in ("kaint", "photocraft", "paintnet"):
            for entry in data.get(section, []):
                if entry.get("id") == manifest["id"]:
                    entry["version"] = manifest["version"]
                    entry["files"] = [{"path": path, "sha256": sha, "size": size}]
                    found = True
        if not found:
            print(f"  (falta {manifest['id']} en {catalog.relative_to(ROOT.parent)}: añádelo a mano)")
            continue
        write_keeping_eol(catalog, json.dumps(data, indent=2, ensure_ascii=False) + "\n")


def main(args: list) -> None:
    if args[:1] == ["--flare"]:
        write_keeping_eol(FLARE_JSON, json.dumps(flare_tables(Path(args[1])), separators=(",", ":")))
        args = args[2:]
    for name in args or list(PACKAGES):
        manifest, path, sha, size = build(name)
        update_catalogs(manifest, path, sha, size)
        print(f"{path}: {size} bytes, sha256 {sha}")


if __name__ == "__main__":
    main(sys.argv[1:])
