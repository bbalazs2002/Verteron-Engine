"""Builds the editor's icon font: a subset of Tabler Icons (outline) with the icons the editor uses.

Writes editor/assets/fonts/VerteronIcons.ttf and editor/core/IconsVerteron.h (ICON_VT_* macros, UTF-8
strings). The ICON_VT_* names are the editor's own; the table below maps them to Tabler icon names, so the
icon set can change without touching the code. Add an icon: add a row, run the script, commit both files.

Usage (fonttools is installed in /opt/fonttools-venv, see /root/MAINTENANCE-LOG.md):
  /opt/fonttools-venv/bin/python -I tools/icons/build_icons.py <tabler-icons-webfont package directory>
The package is the npm tarball of @tabler/icons-webfont (dist/fonts/tabler-icons-outline.ttf and
dist/tabler-icons-outline.css); its LICENSE is copied next to the font.
"""

import json
import pathlib
import re
import shutil
import sys

from fontTools import subset

ICONS = [
    # (ICON_VT_ name, Tabler name, comment)
    ("SELECT", "pointer", "select tool"),
    ("MOVE", "arrows-move", "move tool"),
    ("ROTATE", "rotate-3d", "rotate tool"),
    ("SCALE", "resize", "scale tool"),
    ("AXES", "axis-x", "world / local space"),
    ("SNAP", "magnet", "snapping"),
    ("GRID", "grid-dots", "grid"),
    ("WORLD", "world", "world space"),
    ("VIEW", "eye", "view options"),
    ("FOCUS", "focus-2", "focus the selection"),
    ("PLAY", "player-play", "Play"),
    ("PAUSE", "player-pause", "Pause"),
    ("STOP", "player-stop", "Stop"),
    ("STEP", "player-skip-forward", "single step"),
    ("RELOAD", "refresh", "reload"),
    ("BUILD", "hammer", "build game code"),
    ("NEW", "file-plus", "new"),
    ("OPEN", "folder-open", "open"),
    ("SAVE", "device-floppy", "save"),
    ("UNDO", "arrow-back-up", "undo"),
    ("REDO", "arrow-forward-up", "redo"),
    ("COPY", "copy", "copy"),
    ("DELETE", "trash", "delete"),
    ("ADD", "plus", "add"),
    ("SEARCH", "search", "search"),
    ("SETTINGS", "settings", "settings"),
    ("OUTLINER", "list-tree", "Outliner"),
    ("DETAILS", "adjustments-horizontal", "Details"),
    ("ASSETS", "layout-grid", "Content Browser"),
    ("LOG", "terminal-2", "Output Log"),
    ("MESH", "box", "mesh"),
    ("LIGHT", "bulb", "light"),
    ("CAMERA", "video", "camera"),
    ("PARTICLES", "sparkles", "particles"),
    ("PHYSICS", "atom", "physics"),
    ("AUDIO", "volume", "audio"),
    ("MATERIAL", "palette", "material"),
    ("TEXTURE", "photo", "texture / image"),
    ("SHADER", "file-code", "shader / code file"),
    ("COMPUTE", "cpu", "compute pass"),
    ("LAYERS", "stack-2", "layers"),
    ("BONE", "bone", "skeleton"),
    ("PREFAB", "package", "prefab / package"),
    ("VISIBLE", "eye", "visible"),
    ("HIDDEN", "eye-off", "hidden"),
    ("LOCK", "lock", "locked"),
    ("UNLOCK", "lock-open", "unlocked"),
    ("ERROR", "circle-x", "error"),
    ("WARNING", "alert-triangle", "warning"),
    ("INFO", "info-circle", "information"),
    ("DEBUG", "bug", "debug"),
    ("PROFILER", "gauge", "profiler"),
    ("MAXIMIZE", "arrows-maximize", "maximize a panel"),
    ("RESTORE", "arrows-minimize", "restore a maximized panel"),
    ("FULLSCREEN", "maximize", "full screen"),
    ("FULLSCREEN_EXIT", "minimize", "leave full screen"),
    ("FOLDER", "folder", "folder"),
    ("FOLDER_NEW", "folder-plus", "new folder"),
    ("FILE", "file", "file"),
    ("UPLOAD", "cloud-upload", "upload / import"),
    ("CUT", "scissors", "cut"),
    ("PASTE", "clipboard", "paste"),
    ("RENAME", "pencil", "rename"),
    ("UP", "arrow-up", "parent folder"),
    ("CLOSE", "x", "close"),
    ("CHECK", "check", "done"),
    ("CODE", "code", "code editor"),
    ("CURVE", "route", "curve"),
    ("CUBE", "cube", "shape"),
    ("CHEVRON_RIGHT", "chevron-right", "collapsed"),
    ("CHEVRON_DOWN", "chevron-down", "expanded"),
]


def main() -> None:
    package = pathlib.Path(sys.argv[1])
    root = pathlib.Path(__file__).resolve().parents[2]
    css = (package / "dist" / "tabler-icons-outline.css").read_text(encoding="utf-8")
    codepoints = {m.group(1): int(m.group(2), 16) for m in re.finditer(r'\.ti-([a-z0-9-]+):before\s*\{\s*content:\s*"\\([0-9a-fA-F]+)"', css)}
    source = package / "dist" / "fonts" / "tabler-icons-outline.ttf"
    version = json.loads((package / "package.json").read_text(encoding="utf-8"))["version"]
    missing = [tabler for _, tabler, _ in ICONS if tabler not in codepoints]
    if missing:
        sys.exit(f"not in Tabler: {missing}")
    used = sorted({codepoints[tabler] for _, tabler, _ in ICONS})

    fonts = root / "editor" / "assets" / "fonts"
    target = fonts / "VerteronIcons.ttf"
    options = subset.Options()
    options.layout_features = []
    options.name_IDs = ["*"]
    options.notdef_outline = True
    font = subset.load_font(str(source), options)
    subsetter = subset.Subsetter(options)
    subsetter.populate(unicodes=used)
    subsetter.subset(font)
    subset.save_font(font, str(target), options)
    shutil.copyfile(package / "LICENSE", fonts / "TablerIcons-LICENSE.txt")

    lines = [
        "#pragma once",
        "// Verteron Engine editor icons for Dear ImGui (generated by tools/icons/build_icons.py: do not edit).",
        f"// Font: VerteronIcons.ttf, a subset of Tabler Icons outline ({version}; MIT, see TablerIcons-LICENSE.txt).",
        "// The icon font is merged into the editor's UI fonts, so these strings work in any label.",
        "",
        '#define ICON_VT_FONT_FILE "VerteronIcons.ttf"',
        f"#define ICON_VT_MIN 0x{used[0]:04x}",
        f"#define ICON_VT_MAX 0x{used[-1]:04x}",
        "",
    ]
    for name, tabler, comment in ICONS:
        cp = codepoints[tabler]
        utf8 = "".join(f"\\x{b:02x}" for b in chr(cp).encode("utf-8"))
        lines.append(f'#define ICON_VT_{name:<16}"{utf8}" // U+{cp:04X}  {tabler} ({comment})')
    (root / "editor" / "core" / "IconsVerteron.h").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{len(used)} glyphs, {target.stat().st_size} bytes, Tabler {version}")


if __name__ == "__main__":
    main()
