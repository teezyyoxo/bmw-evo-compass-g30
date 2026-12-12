#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Writes src/glyphs.inc: the direction characters 北 东 南 西 and N E S W as
filled polygons the cluster's terminal can draw, from Noto Sans CJK SC (SIL
Open Font License 1.1; legal/NOTICE.txt).

Each character's outline (even-odd) is flattened, simplified for the size it
is drawn at, and every hole is joined to its outline by a slit of zero width,
so that one polygon of at most 99 points is one call to the cluster. Two sets:
small (the ring's letters, about 15 px) and large (the centre, about 28 px).
Coordinates are in 1/256 of the em, x to the right from the glyph's origin and
y down from the top of the em box; each glyph's advance is written beside it.

Needs fontTools and shapely (pip install fonttools shapely). Run from the
repository: tools/make_glyphs.py [--font PATH]
"""

import argparse
from pathlib import Path

from fontTools.pens.basePen import BasePen
from fontTools.ttLib import TTCollection, TTFont
from shapely.geometry import LinearRing, Polygon
from shapely.geometry.polygon import orient

ROOT = Path(__file__).resolve().parents[1]
CHARS = "北东南西NESW"
UNITS = 256  # per em
MAX_POINTS = 99
# Size drawn at (px per em) and the largest error allowed there (px).
SETS = (("small", 16, 0.30), ("large", 30, 0.30))
FONT = "/usr/share/fonts/opentype/noto/NotoSansCJK-Medium.ttc"


class FlattenPen(BasePen):
    def __init__(self, glyphset, steps=12):
        super().__init__(glyphset)
        self.steps, self.contours, self.current = steps, [], []

    def _moveTo(self, p):
        self.current = [p]

    def _lineTo(self, p):
        self.current.append(p)

    def _curveToOne(self, p1, p2, p3):
        p0 = self.current[-1]
        for i in range(1, self.steps + 1):
            t = i / self.steps
            u = 1 - t
            self.current.append((u**3 * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t**3 * p3[0],
                                 u**3 * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t**3 * p3[1]))

    def _qCurveToOne(self, p1, p2):
        p0 = self.current[-1]
        for i in range(1, self.steps + 1):
            t = i / self.steps
            u = 1 - t
            self.current.append((u * u * p0[0] + 2 * u * t * p1[0] + t * t * p2[0],
                                 u * u * p0[1] + 2 * u * t * p1[1] + t * t * p2[1]))

    def _closePath(self):
        if len(self.current) >= 3:
            self.contours.append(self.current)
        self.current = []

    _endPath = _closePath


def sc_font(path):
    if path.endswith(".ttc"):
        for font in TTCollection(path).fonts:
            family = font["name"].getDebugName(1) or ""
            if " SC" in family:
                return font
        raise SystemExit(f"{path}: no SC font in the collection")
    return TTFont(path)


def advance(font, char):
    """The character's advance, in UNITS."""
    name = font.getBestCmap()[ord(char)]
    return round(font["hmtx"][name][0] * UNITS / font["head"].unitsPerEm)


def outline(font, char):
    """The character as polygons with holes, in em units of UNITS, y down."""
    glyphset = font.getGlyphSet()
    name = font.getBestCmap()[ord(char)]
    pen = FlattenPen(glyphset)
    glyphset[name].draw(pen)
    em = font["head"].unitsPerEm
    top = 880 * em / 1000  # the ideographic em box: 880 above the baseline, 120 below
    shape = None
    for contour in pen.contours:
        ring = Polygon([(x * UNITS / em, (top - y) * UNITS / em) for x, y in contour]).buffer(0)
        shape = ring if shape is None else shape.symmetric_difference(ring)
    return [orient(p, 1.0) for p in getattr(shape, "geoms", [shape])]


def keyhole(polygon):
    """One closed ring: each hole joined to the outline at its nearest
    vertex, in and out along the same slit."""
    ring = list(polygon.exterior.coords)[:-1]
    for hole in polygon.interiors:
        points = list(hole.coords)[:-1]
        best = None
        for i, (ax, ay) in enumerate(ring):
            for j, (bx, by) in enumerate(points):
                d = (ax - bx) ** 2 + (ay - by) ** 2
                if best is None or d < best[0]:
                    best = (d, i, j)
        _, i, j = best
        loop = points[j:] + points[:j] + [points[j]]
        ring = ring[: i + 1] + loop + ring[i:]
    return ring


def polygons(font, char, px, error):
    tolerance = error * UNITS / px
    while True:
        out = []
        for part in outline(font, char):
            simple = part.simplify(tolerance, preserve_topology=True)
            if simple.is_empty or simple.area < (0.6 * UNITS / px) ** 2:
                continue
            for piece in getattr(simple, "geoms", [simple]):
                points = [(round(x), round(y)) for x, y in keyhole(orient(piece, 1.0))]
                dedup = [p for k, p in enumerate(points) if p != points[k - 1]]
                out.append(dedup)
        if all(len(p) <= MAX_POINTS for p in out):
            return out
        tolerance *= 1.25


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--font", default=FONT)
    parser.add_argument("--out", default=str(ROOT / "src/glyphs.inc"))
    args = parser.parse_args()
    font = sc_font(args.font)
    lines = [
        "// SPDX-License-Identifier: MPL-2.0 AND OFL-1.1",
        "// Written by tools/make_glyphs.py: 北 东 南 西 N E S W from Noto Sans CJK SC "
        f"({Path(args.font).name}), SIL Open",
        "// Font License 1.1 (legal/NOTICE.txt). Filled polygons, holes joined by slits;",
        f"// x right from the origin, y down from the em's top, {UNITS} units an em.",
        "// Included by src/dial.cpp only.",
        "",
    ]
    table = []
    for name, px, error in SETS:
        for index, char in enumerate(CHARS):
            for k, points in enumerate(polygons(font, char, px, error)):
                label = f"k{name.capitalize()}{index}_{k}"
                flat = ", ".join(f"{x}, {y}" for x, y in points)
                lines.append(f"const int16_t {label}[] = {{{flat}}};")
                table.append((name, index, label, len(points)))
    lines.append("")
    widths = ", ".join(str(advance(font, char)) for char in CHARS)
    lines.append(f"const int16_t kAdvance[{len(CHARS)}] = {{{widths}}};")
    for name, _, _ in SETS:
        entries = [t for t in table if t[0] == name]
        lines.append(f"const GlyphPart k{name.capitalize()}Parts[] = {{")
        for _, index, label, count in entries:
            lines.append(f"    {{{index}, {count}, {label}}},")
        lines.append("};")
    Path(args.out).write_text("\n".join(lines) + "\n")
    for name, _, _ in SETS:
        for index, char in enumerate(CHARS):
            parts = [t for t in table if t[0] == name and t[1] == index]
            print(f"{name} {char}: {len(parts)} polygons, points {[t[3] for t in parts]}")


if __name__ == "__main__":
    main()
