// SPDX-License-Identifier: MPL-2.0
#include "dial.hpp"

#include "rose.hpp"

namespace dial {
namespace {

struct GlyphPart {
  uint8_t glyph; /* 0 北, 1 东, 2 南, 3 西 */
  uint8_t count;
  const int16_t* points; /* x, y pairs; 256 to the em, y down */
};

#include "glyphs.inc"

const int kRing = 55, kTickMajor = 66, kTickMid = 64, kTickMinor = 60; /* artwork pixels */
const int kLetterRadius = 43, kLetterEm = 16, kNameEm = 30, kNameEm2 = 26; /* one, two characters */

int scaled(const Box& box, int artwork) { return (artwork * box.scale + 128) >> 8; }

/* `r` artwork pixels from the centre at `angle` clockwise from the top. */
hud::Point polar(const Box& box, int r, int angle) {
  const long rr = static_cast<long>(r) * box.scale; /* in 1/256 pixel */
  const long x = rr * rose::sin_q14(angle) / 16384, y = rr * rose::sin_q14(angle + 90) / 16384;
  hud::Point p;
  p.x = static_cast<int16_t>(box.cx + (x >= 0 ? (x + 128) >> 8 : -((-x + 128) >> 8)));
  p.y = static_cast<int16_t>(box.cy - (y >= 0 ? (y + 128) >> 8 : -((-y + 128) >> 8)));
  return p;
}

/* Glyph `glyph_index` from `parts`, its origin at x, its em box's middle at
 * y, `em` pixels. */
size_t glyph(const GlyphPart* parts, size_t part_count, int glyph_index, int x, int y, int em, uint8_t colour, Poly* out,
             size_t max) {
  size_t n = 0;
  for (size_t i = 0; i < part_count && n < max; ++i) {
    if (parts[i].glyph != glyph_index) continue;
    Poly& p = out[n++];
    p.colour = colour;
    p.line = false;
    p.count = parts[i].count;
    for (size_t k = 0; k < parts[i].count; ++k) {
      const int gx = parts[i].points[2 * k], gy = parts[i].points[2 * k + 1] - 128;
      p.points[k].x = static_cast<int16_t>(x + (gx * em + 128) / 256);
      p.points[k].y = static_cast<int16_t>(y + (gy * em + (gy >= 0 ? 128 : -128)) / 256);
    }
  }
  return n;
}

/* A word of up to two glyphs centred on (cx, cy): its advances' width. */
size_t word(const GlyphPart* parts, size_t part_count, const int8_t* glyphs, int cx, int cy, int em, uint8_t colour,
            Poly* out, size_t max) {
  int width = 0;
  for (int i = 0; i < 2 && glyphs[i] >= 0; ++i) width += kAdvance[glyphs[i]] * em / 256;
  int x = cx - width / 2;
  size_t n = 0;
  for (int i = 0; i < 2 && glyphs[i] >= 0; ++i) {
    n += glyph(parts, part_count, glyphs[i], x, cy, em, colour, out + n, max - n);
    x += kAdvance[glyphs[i]] * em / 256;
  }
  return n;
}

}  // namespace

Box fit(int width, int height, int percent) {
  Box box;
  int scale = width * 256 / 221;
  if (height * 256 / 158 < scale) scale = height * 256 / 158;
  box.scale = scale * percent / 100;
  box.cx = width / 2;
  box.cy = height * 81 / 158 + (scale - box.scale) * 4 / 256; /* a smaller dial sits a little lower: clear of the top */
  return box;
}

size_t build(const Box& box, int heading, int name_heading, bool chinese, uint8_t main_colour, uint8_t dim_colour,
             Poly* out, size_t max) {
  if (max < kMaxPolys || box.scale < 64) return 0;
  const int north = -rose::wrap(heading);
  size_t n = 0;

  /* The ring and its ticks: one line, around the circle and out to each
   * tick's end and back. */
  Poly& ring = out[n++];
  ring.colour = main_colour;
  ring.line = true;
  ring.count = 0;
  for (int k = 0; k < 32; ++k) { /* every 11.25 degrees: 97 points */
    const int angle = north + (k * 45 + 2) / 4;
    const int reach = k % 8 == 0 ? kTickMajor : k % 4 == 0 ? kTickMid : kTickMinor;
    ring.points[ring.count++] = polar(box, kRing, angle);
    ring.points[ring.count++] = polar(box, reach, angle);
    ring.points[ring.count++] = polar(box, kRing, angle);
  }
  ring.points[ring.count++] = ring.points[0];

  /* The directions on the ring, upright: glyphs 0-3 Chinese, 4-7 Latin (a
   * capital is smaller than a character: a larger em). */
  const int base = chinese ? 0 : 4;
  const bool letters = box.scale >= 160; /* below that they would be a few pixels */
  const int letter_em = scaled(box, chinese ? kLetterEm : kLetterEm * 5 / 4);
  const size_t small = sizeof(kSmallParts) / sizeof(kSmallParts[0]);
  if (letters) {
    for (int d = 0; d < 4; ++d) {
      const hud::Point at = polar(box, kLetterRadius, north + 90 * d);
      const int8_t one[2] = {static_cast<int8_t>(base + d), -1};
      n += word(kSmallParts, small, one, at.x, at.y, letter_em, d == 0 ? main_colour : dim_colour, out + n, max - n);
    }
  }

  /* The car's nose: a fixed pointer above the ring. */
  Poly& nose = out[n++];
  nose.colour = main_colour;
  nose.line = false;
  nose.count = 3;
  nose.points[0].x = static_cast<int16_t>(box.cx - scaled(box, 7));
  nose.points[0].y = static_cast<int16_t>(box.cy - scaled(box, 79));
  nose.points[1].x = static_cast<int16_t>(box.cx + scaled(box, 7));
  nose.points[1].y = nose.points[0].y;
  nose.points[2].x = static_cast<int16_t>(box.cx);
  nose.points[2].y = static_cast<int16_t>(box.cy - scaled(box, 71));

  /* The direction the car faces, in the middle: one or two glyphs (东北 is
   * east then north in Chinese, NE north then east). */
  static const int8_t kZh[8][2] = {{0, -1}, {1, 0}, {1, -1}, {1, 2}, {2, -1}, {3, 2}, {3, -1}, {3, 0}};
  static const int8_t kEn[8][2] = {{4, -1}, {4, 5}, {5, -1}, {6, 5}, {6, -1}, {6, 7}, {7, -1}, {4, 7}};
  const int8_t* name = (chinese ? kZh : kEn)[rose::sector(name_heading)];
  const bool two = name[1] >= 0;
  const int em = chinese ? scaled(box, letters ? (two ? kNameEm2 : kNameEm) : (two ? 36 : 40))
                         : scaled(box, letters ? (two ? 34 : 40) : (two ? 44 : 50));
  n += word(kLargeParts, sizeof(kLargeParts) / sizeof(kLargeParts[0]), name, box.cx, box.cy, em, main_colour, out + n,
            max - n);
  return n;
}

}  // namespace dial
