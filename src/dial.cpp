// SPDX-License-Identifier: MPL-2.0
#include "dial.hpp"

#include "rose.hpp"

namespace dial {
namespace {

struct GlyphPart {
  uint8_t glyph; /* its place in make_glyphs.py's CHARS */
  uint8_t count;
  const int16_t* points; /* x, y pairs; 256 to the em, y down */
};

#include "glyphs.inc"

/* Glyphs by their place in CHARS. */
const int8_t kZhNorth = 0, kEnNorth = 4, kDigit0 = 8, kDash = 19; /* 18: the degree sign, unused */

/* The artwork, in pixels at scale 256 (the largest that fits a 158 pixel
 * high picture). A solid ring, and over it the black face, whose edge dips
 * in every 30 degrees so that the ring shows through as a tick (a wedge at
 * the four directions). No lines: the cluster draws a bead at every point of
 * a line. */
/* On the car (F30, 6WB) black spreads about 1.3 pixels past its edge: the
 * face is drawn that much smaller, its ticks that much wider and longer. */
const int kRing = 77, kFace = 72;
const int kTick = 62, kTickMajor = 59, kTickHalf = 640; /* a tick's half width: 2.5 pixels at 256 */
const int kTickMajorSpread = 6;                         /* degrees either side of a wedge's point */
const int kDiscStep = 5, kFaceStep = 6;                 /* degrees between a circle's points */
const int kLetterRadius = 48, kLetterEmZh = 24, kLetterEmEn = 24, kDegreesEm = 30;
/* The chevron lies across the ring, its tip on the ring's edge. */
const int kChevronTip = kRing, kChevronBase = 61, kChevronNotch = 67, kChevronSpread = 11; /* degrees */
const uint8_t kBlack = 9;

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

/* As polar(), then `side` 1/256 artwork pixels to the right, across the
 * radius (for a tick of even width). */
hud::Point polar_side(const Box& box, int r, int angle, int side) {
  const long rr = static_cast<long>(r) * box.scale, ss = static_cast<long>(side) * box.scale / 256;
  const long s = rose::sin_q14(angle), c = rose::sin_q14(angle + 90);
  const long x = (rr * s + ss * c) / 16384, y = (rr * c - ss * s) / 16384;
  hud::Point p;
  p.x = static_cast<int16_t>(box.cx + (x >= 0 ? (x + 128) >> 8 : -((-x + 128) >> 8)));
  p.y = static_cast<int16_t>(box.cy - (y >= 0 ? (y + 128) >> 8 : -((-y + 128) >> 8)));
  return p;
}

/* A filled circle of radius `r`, a point every `step` degrees. */
void disc(const Box& box, int r, int step, uint8_t colour, Poly& p) {
  p.colour = colour;
  p.line = false;
  p.count = 0;
  for (int a = 0; a < 360; a += step) p.points[p.count++] = polar(box, r, a);
}

/* The face: a circle whose edge goes in to a tick every 30 degrees from
 * `north`, a triangle at the four directions and a narrow notch between. */
void face(const Box& box, int north, uint8_t colour, Poly& p) {
  p.colour = colour;
  p.line = false;
  p.count = 0;
  for (int k = 0; k < 360 / kFaceStep; ++k) {
    const int offset = k * kFaceStep, angle = north + offset;
    if (offset % 90 == 0) {
      p.points[p.count++] = polar(box, kFace, angle - kTickMajorSpread);
      p.points[p.count++] = polar(box, kTickMajor, angle);
      p.points[p.count++] = polar(box, kFace, angle + kTickMajorSpread);
    } else if (offset % 30 == 0) {
      p.points[p.count++] = polar_side(box, kFace + 1, angle, -kTickHalf);
      p.points[p.count++] = polar_side(box, kTick, angle, -kTickHalf);
      p.points[p.count++] = polar_side(box, kTick, angle, kTickHalf);
      p.points[p.count++] = polar_side(box, kFace + 1, angle, kTickHalf);
    } else {
      p.points[p.count++] = polar(box, kFace, angle);
    }
  }
}

/* Glyph `glyph_index` from `parts`, its origin at x, its em box's middle at
 * y, `em` pixels. */
size_t glyph(const GlyphPart* parts, size_t part_count, int glyph_index, int x, int y, int em, uint8_t colour,
             Poly* out, size_t max) {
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

/* A word of `count` glyphs centred on (cx, cy): its advances' width. */
size_t word(const GlyphPart* parts, size_t part_count, const int8_t* glyphs, size_t count, int cx, int cy, int em,
            uint8_t colour, Poly* out, size_t max) {
  int width = 0;
  for (size_t i = 0; i < count; ++i) width += kAdvance[glyphs[i]] * em / 256;
  int x = cx - width / 2;
  size_t n = 0;
  for (size_t i = 0; i < count; ++i) {
    n += glyph(parts, part_count, glyphs[i], x, cy, em, colour, out + n, max - n);
    x += kAdvance[glyphs[i]] * em / 256;
  }
  return n;
}

const size_t kSmall = sizeof(kSmallParts) / sizeof(kSmallParts[0]);
const size_t kLarge = sizeof(kLargeParts) / sizeof(kLargeParts[0]);

}  // namespace

Box fit(int width, int height, int percent) {
  Box box;
  const int half = (width < height ? width : height) / 2 - 2; /* the rim fits, with a pixel to spare */
  box.scale = half * 256 / kRing * percent / 100;
  box.cx = width / 2;
  box.cy = height / 2;
  return box;
}

size_t build(const Box& box, int heading, const Look& look, Poly* out, size_t max) {
  if (max < kMaxPolys || box.scale < 64) return 0;
  heading = rose::wrap(heading);
  const int north = look.north_up ? 0 : -heading; /* where north is on the picture */
  const int nose = look.north_up ? heading : 0;   /* where the chevron points */
  size_t n = 0;

  /* The ring, the face over it. */
  disc(box, kRing, kDiscStep, look.main, out[n++]);
  face(box, north, kBlack, out[n++]);

  const int8_t base = look.chinese ? kZhNorth : kEnNorth;
  const int letter_em = scaled(box, look.chinese ? kLetterEmZh : kLetterEmEn);
  const bool letters = box.scale >= 160; /* below that they would be a few pixels */
  int8_t text[3]; /* no degree sign: its thin ring would vanish under the cluster's dark edge */
  if (look.have_heading) {
    text[0] = static_cast<int8_t>(kDigit0 + heading / 100);
    text[1] = static_cast<int8_t>(kDigit0 + heading / 10 % 10);
    text[2] = static_cast<int8_t>(kDigit0 + heading % 10);
  } else {
    text[0] = text[1] = text[2] = kDash;
  }
  const int degrees_em = scaled(box, kDegreesEm);

  /* The accent colour: north and the chevron. */
  if (letters) {
    const hud::Point at = polar(box, kLetterRadius, north);
    n += word(kSmallParts, kSmall, &base, 1, at.x, at.y, letter_em, look.accent, out + n, max - n);
  }
  if (look.have_heading) {
    Poly& chevron = out[n++];
    chevron.colour = look.accent;
    chevron.line = false;
    chevron.count = 4;
    chevron.points[0] = polar(box, kChevronTip, nose);
    chevron.points[1] = polar(box, kChevronBase, nose + kChevronSpread);
    chevron.points[2] = polar(box, kChevronNotch, nose);
    chevron.points[3] = polar(box, kChevronBase, nose - kChevronSpread);
  }
  /* The main colour: east, south, west and the degrees. */
  if (letters) {
    for (int d = 1; d < 4; ++d) {
      const hud::Point at = polar(box, kLetterRadius, north + 90 * d);
      const int8_t one = static_cast<int8_t>(base + d);
      n += word(kSmallParts, kSmall, &one, 1, at.x, at.y, letter_em, look.main, out + n, max - n);
    }
  }
  n += word(kLargeParts, kLarge, text, 3, box.cx, box.cy, degrees_em, look.main, out + n, max - n);
  return n;
}

}  // namespace dial
