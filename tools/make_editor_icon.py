#!/usr/bin/env python3
"""Downscales docs/design/logos/verteron-mark-1024.png (8-bit RGBA, non-interlaced) to the small raster mark
the editor title bar uses (editor/assets/brand/verteron-mark-64.png). Standard library only; area filter with
premultiplied alpha so the transparent edge does not darken.

Usage: python3 tools/make_editor_icon.py [size]
"""

import os
import struct
import sys
import zlib

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
SOURCE = os.path.join(ROOT, "docs", "design", "logos", "verteron-mark-1024.png")


def read_png_rgba(path):
    data = open(path, "rb").read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", "not a PNG"
    pos = 8
    idat = b""
    width = height = 0
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            width, height, depth, color, _, _, interlace = struct.unpack(">IIBBBBB", body)
            assert depth == 8 and color == 6 and interlace == 0, "expects 8-bit RGBA, non-interlaced"
        elif kind == b"IDAT":
            idat += body
        pos += 12 + length
    raw = zlib.decompress(idat)
    stride = width * 4
    rows = []
    previous = bytearray(stride)
    offset = 0
    for _ in range(height):
        kind = raw[offset]
        line = bytearray(raw[offset + 1:offset + 1 + stride])
        offset += 1 + stride
        for i in range(stride):
            left = line[i - 4] if i >= 4 else 0
            up = previous[i]
            corner = previous[i - 4] if i >= 4 else 0
            if kind == 1:
                line[i] = (line[i] + left) & 255
            elif kind == 2:
                line[i] = (line[i] + up) & 255
            elif kind == 3:
                line[i] = (line[i] + ((left + up) >> 1)) & 255
            elif kind == 4:
                p = left + up - corner
                pa, pb, pc = abs(p - left), abs(p - up), abs(p - corner)
                predictor = left if pa <= pb and pa <= pc else (up if pb <= pc else corner)
                line[i] = (line[i] + predictor) & 255
        rows.append(line)
        previous = line
    return width, height, rows


def write_png_rgba(path, size, pixels):
    raw = bytearray()
    for y in range(size):
        raw.append(0)
        raw += pixels[y * size * 4:(y + 1) * size * 4]

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))


def main():
    size = int(sys.argv[1]) if len(sys.argv) > 1 else 64
    width, height, rows = read_png_rgba(SOURCE)
    block = width // size
    out = bytearray(size * size * 4)
    for oy in range(size):
        for ox in range(size):
            r = g = b = a = 0
            for y in range(oy * block, (oy + 1) * block):
                row = rows[y]
                for x in range(ox * block, (ox + 1) * block):
                    alpha = row[x * 4 + 3]
                    r += row[x * 4] * alpha
                    g += row[x * 4 + 1] * alpha
                    b += row[x * 4 + 2] * alpha
                    a += alpha
            i = (oy * size + ox) * 4
            if a > 0:
                out[i:i + 4] = bytes((r // a, g // a, b // a, a // (block * block)))
    target = os.path.join(ROOT, "editor", "assets", "brand")
    os.makedirs(target, exist_ok=True)
    write_png_rgba(os.path.join(target, "verteron-mark-%d.png" % size), size, out)


if __name__ == "__main__":
    main()
