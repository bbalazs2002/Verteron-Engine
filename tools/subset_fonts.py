#!/usr/bin/env python3
"""Regenerates the editor's embedded font subsets (editor/assets/fonts) from the full font files.

Usage: python3 tools/subset_fonts.py <Inter-Regular.ttf> <Inter-SemiBold.ttf> <JetBrainsMono-Regular.ttf>

Needs fontTools (pip install fonttools). The subsets cover Latin, Latin Extended-A (Hungarian and the
other Central European languages), punctuation, arrows, the math minus, geometric shapes and check/cross
marks: everything the editor UI uses, at about a tenth of the full size. Hinting is dropped (ImGui
rasterizes without it); kerning and ligatures are kept.
"""
import pathlib
import subprocess
import sys

UNICODES = ",".join([
    "U+0020-007E", "U+00A0-00FF", "U+0100-017F", "U+2010-2027", "U+2030-203A", "U+2190-2195",
    "U+2212", "U+2022", "U+2026", "U+25A0-25FF", "U+2713", "U+2715", "U+00D7",
])
OUTPUT = pathlib.Path(__file__).resolve().parent.parent / "editor" / "assets" / "fonts"
NAMES = ["Inter-Regular.ttf", "Inter-SemiBold.ttf", "JetBrainsMono-Regular.ttf"]


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    OUTPUT.mkdir(parents=True, exist_ok=True)
    for source, name in zip(sys.argv[1:], NAMES):
        target = OUTPUT / name
        subprocess.run([sys.executable, "-m", "fontTools.subset", source, f"--unicodes={UNICODES}",
                        "--no-hinting", "--layout-features=kern,liga,calt", f"--output-file={target}"],
                       check=True)
        print(f"{target.name}: {target.stat().st_size // 1024} KB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
