#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Writes src/glyphs.inc: the dial's direction characters 北 东 南 西 and
N E S W, and the centre's digits, degree sign and dash, as filled polygons the
cluster's terminal can draw: 北 东 南 西 from Noto Sans CJK SC Bold, the
rest from Inter Display SemiBold (both SIL Open Font License 1.1;
legal/NOTICE.txt). The cluster draws a dark edge round every filled shape,
which makes them look bolder than the font.

Each character's outline (even-odd) is flattened and simplified for the size
it is drawn at, and every piece with a hole is cut by an upright line through
each hole into pieces without one: the dial's face is black already, so only
the strokes are drawn. No slits and no black holes: the cluster edges a slit
with a dark line, and on the car (F30, 6WB, at night) black spreads about 1.3
pixels past its edge, which ate the thin strokes between 西's holes. Each
piece is a polygon of at most 99 points, one call to the cluster. Two sets:
small (the dial's letters, about 20 px) and large (the centre's degrees, about
30 px). A glyph's index is its place in CHARS.
Coordinates are in 1/256 of the em, x to the right from the glyph's origin and
y down from the top of the em box, the box's middle at the middle of a Chinese
character or of a capital; each glyph's advance is written beside it.

Needs fontTools and shapely (pip install fonttools shapely). Run from the
repository: tools/make_glyphs.py [--cjk PATH] [--latin PATH]
"""

import argparse
from pathlib import Path

from fontTools.pens.basePen import BasePen
from fontTools.ttLib import TTCollection, TTFont
from shapely.geometry import LineString, LinearRing, Polygon
from shapely.ops import split
from shapely.geometry.polygon import orient

ROOT = Path(__file__).resolve().parents[1]
CHARS = "北东南西NESW0123456789°-"
UNITS = 256  # per em
MAX_POINTS = 99
# Size drawn at (px per em) and the largest error allowed there (px).
SETS = (("small", 24, 0.2, "北东南西NESW"), ("large", 30, 0.2, "0123456789°-"))
CJK = "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc"
LATIN = "/usr/share/fonts/opentype/inter/InterDisplay-SemiBold.otf"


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


def is_cjk(char):
    return ord(char) >= 0x3000


def advance(font, char):
    """The character's advance, in UNITS."""
    name = font.getBestCmap()[ord(char)]
    return round(font["hmtx"][name][0] * UNITS / font["head"].unitsPerEm)


def top_of(font, char):
    """Where the em box's top is above the baseline, in font units."""
    em = font["head"].unitsPerEm
    if is_cjk(char):
        return 880 * em / 1000  # the ideographic em box: 880 above the baseline, 120 below
    return font["OS/2"].sCapHeight / 2 + em / 2  # a capital's middle at the box's middle


def outline(font, char):
    """The character as polygons with holes, in em units of UNITS, y down."""
    glyphset = font.getGlyphSet()
    name = font.getBestCmap()[ord(char)]
    pen = FlattenPen(glyphset)
    glyphset[name].draw(pen)
    em = font["head"].unitsPerEm
    top = top_of(font, char)
    shape = None
    for contour in pen.contours:
        ring = Polygon([(x * UNITS / em, (top - y) * UNITS / em) for x, y in contour]).buffer(0)
        shape = ring if shape is None else shape.symmetric_difference(ring)
    return [orient(p, 1.0) for p in getattr(shape, "geoms", [shape])]


def ring_points(coords):
    points = [(round(x), round(y)) for x, y in list(coords)[:-1]]
    return [p for k, p in enumerate(points) if p != points[k - 1]]


def without_holes(piece):
    """`piece` cut by an upright line through each hole's middle: pieces
    with no hole."""
    pieces = [piece]
    for hole in piece.interiors:
        x = Polygon(hole).representative_point().x
        line = LineString([(x, -10 * UNITS), (x, 10 * UNITS)])
        pieces = [q for p in pieces for q in getattr(split(p, line), "geoms", [p])]
    out = []
    for p in pieces:
        out.extend(without_holes(p) if p.interiors else [p])
    return out


def polygons(font, char, px, error):
    tolerance = error * UNITS / px
    while True:
        out = []
        for part in outline(font, char):
            simple = part.simplify(tolerance, preserve_topology=True)
            if simple.is_empty or simple.area < (0.6 * UNITS / px) ** 2:
                continue
            for piece in getattr(simple, "geoms", [simple]):
                for whole in without_holes(orient(piece, 1.0)):
                    points = ring_points(orient(whole, 1.0).exterior.coords)
                    if len(points) >= 3:
                        out.append(points)
        if all(len(p) <= MAX_POINTS for p in out):
            return out
        tolerance *= 1.25


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--cjk", default=CJK)
    parser.add_argument("--latin", default=LATIN)
    parser.add_argument("--out", default=str(ROOT / "src/glyphs.inc"))
    args = parser.parse_args()
    cjk, latin = sc_font(args.cjk), TTFont(args.latin)
    lines = [
        "// SPDX-License-Identifier: MPL-2.0 AND OFL-1.1",
        f"// Written by tools/make_glyphs.py: 北 东 南 西 from Noto Sans CJK SC ({Path(args.cjk).name}),",
        f"// N E S W 0-9 ° - from Inter Display ({Path(args.latin).name}), SIL Open Font License 1.1",
        "// (legal/NOTICE.txt). Filled polygons, holes cut open by upright lines;",
        f"// x right from the origin, y down from the em's top, {UNITS} units an em.",
        "// Included by src/dial.cpp only.",
        "",
    ]
    table = []
    for name, px, error, chars in SETS:
        for char in chars:
            index = CHARS.index(char)
            font = cjk if is_cjk(char) else latin
            for k, points in enumerate(polygons(font, char, px, error)):
                label = f"k{name.capitalize()}{index}_{k}"
                flat = ", ".join(f"{x}, {y}" for x, y in points)
                lines.append(f"const int16_t {label}[] = {{{flat}}};")
                table.append((name, index, label, len(points)))
    lines.append("")
    widths = ", ".join(str(advance(cjk if is_cjk(char) else latin, char)) for char in CHARS)
    lines.append(f"const int16_t kAdvance[{len(CHARS)}] = {{{widths}}};")
    for name, _, _, _ in SETS:
        entries = [t for t in table if t[0] == name]
        lines.append(f"const GlyphPart k{name.capitalize()}Parts[] = {{")
        for _, index, label, count in entries:
            lines.append(f"    {{{index}, {count}, {label}}},")
        lines.append("};")
    Path(args.out).write_text("\n".join(lines) + "\n")
    for name, _, _, chars in SETS:
        for char in chars:
            index = CHARS.index(char)
            parts = [t for t in table if t[0] == name and t[1] == index]
            print(f"{name} {char}: {len(parts)} polygons, points {[t[3] for t in parts]}")


if __name__ == "__main__":
    main()
