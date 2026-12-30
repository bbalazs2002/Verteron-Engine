#!/usr/bin/env python3
"""Turns the VERTERON lettering of the logo (docs/design/logos/verteron-logo-dark.svg, the first stroked
group: the custom geometric letters) into vector data the editor draws with ImDrawList
(editor/core/VerteronWordmark.h), so the top bar shows the brand's own letters at any interface scale.

Strokes become polylines (curves and arcs flattened), filled shapes polygons. Coordinates are normalized
to the letter height (1.0 = the cap height including the stroke). Standard library only.

Usage: python3 -I tools/brand/make_wordmark.py
"""

import math
import os
import re

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
SOURCE = os.path.join(ROOT, "docs", "design", "logos", "verteron-logo-dark.svg")
TARGET = os.path.join(ROOT, "editor", "core", "VerteronWordmark.h")

TOP, BOTTOM = -9.5, 109.5  # glyph box in the letters' own units (the stroke is 19 wide)
CURVE_STEPS = 8
ARC_STEP_DEGREES = 12.0


def tokens(d):
    return re.findall(r"[MLHVQAZmlhvqaz]|-?\d*\.?\d+(?:e-?\d+)?", d)


def arc_points(x1, y1, rx, ry, phi, large, sweep, x2, y2):
    """SVG arc from (x1, y1) to (x2, y2), endpoint to centre parameterization (SVG 1.1 F.6.5)."""
    phi = math.radians(phi)
    cos_p, sin_p = math.cos(phi), math.sin(phi)
    dx, dy = (x1 - x2) / 2.0, (y1 - y2) / 2.0
    xp, yp = cos_p * dx + sin_p * dy, -sin_p * dx + cos_p * dy
    scale = (xp * xp) / (rx * rx) + (yp * yp) / (ry * ry)
    if scale > 1.0:
        rx, ry = rx * math.sqrt(scale), ry * math.sqrt(scale)
    num = rx * rx * ry * ry - rx * rx * yp * yp - ry * ry * xp * xp
    den = rx * rx * yp * yp + ry * ry * xp * xp
    coef = math.sqrt(max(num / den, 0.0)) * (-1.0 if large == sweep else 1.0)
    cxp, cyp = coef * rx * yp / ry, -coef * ry * xp / rx
    cx = cos_p * cxp - sin_p * cyp + (x1 + x2) / 2.0
    cy = sin_p * cxp + cos_p * cyp + (y1 + y2) / 2.0

    def angle(ux, uy, vx, vy):
        a = math.atan2(ux * vy - uy * vx, ux * vx + uy * vy)
        return a

    t1 = angle(1, 0, (xp - cxp) / rx, (yp - cyp) / ry)
    dt = angle((xp - cxp) / rx, (yp - cyp) / ry, (-xp - cxp) / rx, (-yp - cyp) / ry)
    if not sweep and dt > 0:
        dt -= 2 * math.pi
    elif sweep and dt < 0:
        dt += 2 * math.pi
    steps = max(2, int(math.ceil(abs(math.degrees(dt)) / ARC_STEP_DEGREES)))
    out = []
    for i in range(1, steps + 1):
        t = t1 + dt * i / steps
        x, y = rx * math.cos(t), ry * math.sin(t)
        out.append((cos_p * x - sin_p * y + cx, sin_p * x + cos_p * y + cy))
    return out


def subpaths(d):
    """Flattened subpaths of a path: [(points, closed)]."""
    t = tokens(d)
    i = 0
    result = []
    points = []
    x = y = 0.0
    command = None

    def num():
        nonlocal i
        i += 1
        return float(t[i - 1])

    while i < len(t):
        if re.fullmatch(r"[A-Za-z]", t[i]):
            command = t[i]
            i += 1
        assert command is not None and command.isupper(), f"only absolute commands: {command}"
        if command == "M":
            if len(points) > 1:
                result.append((points, False))
            x, y = num(), num()
            points = [(x, y)]
            command = "L"
        elif command == "L":
            x, y = num(), num()
            points.append((x, y))
        elif command == "H":
            x = num()
            points.append((x, y))
        elif command == "V":
            y = num()
            points.append((x, y))
        elif command == "Q":
            qx, qy, ex, ey = num(), num(), num(), num()
            for s in range(1, CURVE_STEPS + 1):
                u = s / CURVE_STEPS
                points.append(((1 - u) ** 2 * x + 2 * (1 - u) * u * qx + u * u * ex,
                               (1 - u) ** 2 * y + 2 * (1 - u) * u * qy + u * u * ey))
            x, y = ex, ey
        elif command == "A":
            rx, ry, phi, large, sweep, ex, ey = num(), num(), num(), num(), num(), num(), num()
            points.extend(arc_points(x, y, rx, ry, phi, int(large), int(sweep), ex, ey))
            x, y = ex, ey
        elif command == "Z":
            if len(points) > 1 and math.dist(points[0], points[-1]) < 1e-6:
                points.pop()
            result.append((points, True))
            points = []
            command = None
    if len(points) > 1:
        result.append((points, False))
    return result


def triangulate(points):
    """Ear clipping of a simple polygon (either winding): triangles as index triples. Strict tests, so
    nearly collinear vertices on a curved edge do not block every ear."""
    area = sum(points[i][0] * points[(i + 1) % len(points)][1] - points[(i + 1) % len(points)][0] * points[i][1]
               for i in range(len(points)))
    sign = 1.0 if area > 0 else -1.0
    left = list(range(len(points)))
    triangles = []

    def cross(a, b, c):
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])

    def inside(p, a, b, c):
        return sign * cross(a, b, p) > 1e-9 and sign * cross(b, c, p) > 1e-9 and sign * cross(c, a, p) > 1e-9

    while len(left) > 3:
        for k in range(len(left)):
            i0, i1, i2 = left[k - 1], left[k], left[(k + 1) % len(left)]
            a, b, c = points[i0], points[i1], points[i2]
            turn = sign * cross(a, b, c)
            if turn < -1e-9:
                continue  # reflex
            if abs(turn) <= 1e-9:
                left.pop(k)  # collinear: no triangle, drop the vertex
                break
            if any(inside(points[j], a, b, c) for j in left if j not in (i0, i1, i2)):
                continue
            triangles.append((i0, i1, i2))
            left.pop(k)
            break
        else:
            raise SystemExit("triangulation failed")
    triangles.append(tuple(left))
    return triangles


def main():
    svg = open(SOURCE, encoding="utf-8").read()
    group = re.search(r'<g fill="none" stroke="#f1f5f9" stroke-width="([\d.]+)"[^>]*>(.*?)</g>', svg, re.S)
    stroke_width = float(group.group(1))
    shapes = []  # (fill, closed, points in SVG units)
    scale_of_letters = None
    for element in re.finditer(r"<path ([^>]*)/>", group.group(2)):
        attrs = element.group(1)
        tx, ty, k = map(float, re.search(r"translate\(([-\d.]+) ([-\d.]+)\) scale\(([\d.]+)\)", attrs).groups())
        scale_of_letters = k
        d = re.search(r'd="([^"]+)"', attrs).group(1)
        fill = 'stroke="none"' in attrs
        for points, closed in subpaths(d):
            shapes.append((fill, closed or fill, [(tx + k * px, ty + k * py) for px, py in points]))

    height = (BOTTOM - TOP) * scale_of_letters
    top = 362.0 + TOP * scale_of_letters
    half = stroke_width * scale_of_letters / 2.0
    left = min(px - (0 if fill else half) for fill, _, pts in shapes for px, _ in pts)
    right = max(px + (0 if fill else half) for fill, _, pts in shapes for px, _ in pts)

    lines = [
        "#pragma once",
        "// The VERTERON lettering of the logo as vector data (generated by tools/brand/make_wordmark.py from",
        "// docs/design/logos/verteron-logo-dark.svg: do not edit). Units: the letter height is 1.",
        "",
        '#include "core/Base.h"',
        "",
        "namespace vt::editor::wordmark {",
        "",
        "struct Shape {",
        "    bool fill;      // a filled polygon (its outline, and triangles in kTriangles); otherwise a polyline",
        "    bool closed;    // the polyline closes",
        "    u16 first;      // index of the first point in kPoints",
        "    u16 count;",
        "    u16 triangles;  // fills: index of the first triangle in kTriangles (indices relative to `first`)",
        "    u16 triangleCount;",
        "};",
        "",
        f"inline constexpr f32 kWidth = {((right - left) / height):.5f}f;  // width / height",
        f"inline constexpr f32 kStroke = {(stroke_width * scale_of_letters / height):.5f}f; // stroke width / height",
        "",
        "inline constexpr f32 kPoints[][2] = {",
    ]
    table = []
    triangles = []
    first = 0
    for fill, closed, points in shapes:
        row = ", ".join(f"{{{(px - left) / height:.4f}f, {(py - top) / height:.4f}f}}" for px, py in points)
        lines.append(f"    {row},")
        tris = triangulate(points) if fill else []
        table.append(f"    {{{'true' if fill else 'false'}, {'true' if closed else 'false'}, {first}, {len(points)}, "
                     f"{len(triangles)}, {len(tris)}}},")
        triangles.extend(tris)
        first += len(points)
    lines += ["};", "", "inline constexpr u8 kTriangles[][3] = {"]
    lines += [f"    {{{a}, {b}, {c}}}," for a, b, c in triangles]
    lines += ["};", "", "inline constexpr Shape kShapes[] = {"] + table + ["};", "", "} // namespace vt::editor::wordmark", ""]
    open(TARGET, "w", encoding="utf-8").write("\n".join(lines))
    print(f"{len(shapes)} shapes, {first} points, width {(right - left) / height:.3f}")


if __name__ == "__main__":
    main()
