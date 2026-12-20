// SPDX-License-Identifier: MPL-2.0
/* The compass as a dial: a solid ring round a black face, a tick every 30
 * degrees (a wedge at the four directions), 北 东 南 西 or N E S W inside,
 * upright, a chevron across the ring for the car's nose, and the heading in
 * degrees in the middle. Filled shapes only.
 *
 * North up: the ring stays put, north at the top, and the chevron goes round
 * it to the heading. Heading up: the chevron stays at the top, and the ring
 * turns under it. Pure: host-tested. */
#ifndef COMPASS_DIAL_HPP
#define COMPASS_DIAL_HPP

#include <stddef.h>
#include <stdint.h>

#include "hudterm.hpp"

namespace dial {

/* Where the dial goes: the centre and the scale (256: the ring's radius is
 * 77 pixels, the chevron's tip on it). */
struct Box {
  int cx, cy, scale;
};

/* The box for a picture buffer, `percent` of the largest that fits. */
Box fit(int width, int height, int percent);

struct Look {
  bool north_up;     /* the ring fixed and the chevron turning, else the reverse */
  bool chinese;      /* 北 东 南 西, else N E S W */
  bool have_heading; /* false: no chevron, "---" in the middle */
  uint8_t main;      /* fill colour index: the ring, the letters, the degrees */
  uint8_t accent;    /* fill colour index: north and the chevron */
};

struct Poly {
  uint8_t colour; /* fill colour index */
  bool line;      /* a line through the points, else filled (the dial draws no lines) */
  uint8_t count;
  hud::Point points[hud::kMaxPoints];
};

const size_t kMaxPolys = 40;

/* The dial for `heading` (degrees clockwise from north), in the order to draw
 * it: the ring and the face, then the accent colour's shapes, then the main
 * colour's. Returns the count,
 * 0 when `max` is less than kMaxPolys or the box is too small. */
size_t build(const Box& box, int heading, const Look& look, Poly* out, size_t max);

}  // namespace dial

#endif
