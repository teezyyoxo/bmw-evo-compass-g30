// SPDX-License-Identifier: MPL-2.0
/* The compass as a dial (the look of the 221 x 158 artwork): a ring with a
 * tick every 15 degrees that turns with the car, the four directions 北 东 南 西
 * (or N E S W) on it, upright, a fixed pointer above it for the car's nose, and the
 * direction the car faces in large characters in the middle. Pure:
 * host-tested. */
#ifndef COMPASS_DIAL_HPP
#define COMPASS_DIAL_HPP

#include <stddef.h>
#include <stdint.h>

#include "hudterm.hpp"

namespace dial {

/* Where the dial goes: the centre and the scale against the artwork (256: as
 * drawn for 221 x 158, ring radius 56). */
struct Box {
  int cx, cy, scale;
};

/* The box for a picture buffer, `percent` of the largest that fits. */
Box fit(int width, int height, int percent);

struct Poly {
  uint8_t colour; /* fill colour index; lines are the cluster's own grey */
  bool line;      /* a line through the points, else filled */
  uint8_t count;
  hud::Point points[hud::kMaxPoints];
};

const size_t kMaxPolys = 16;

/* The dial for `heading` (degrees clockwise from north), the name in the
 * middle for `name_heading` (its eight-way sector), in Chinese (北 东北) or
 * English (N NE): the line first, then the filled shapes, in `main_colour`
 * except the ring's east, south and west (`dim_colour`; the same index for one
 * colour, as the artwork). Returns the count. */
size_t build(const Box& box, int heading, int name_heading, bool chinese, uint8_t main_colour, uint8_t dim_colour,
             Poly* out, size_t max);

}  // namespace dial

#endif
