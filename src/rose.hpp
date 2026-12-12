// SPDX-License-Identifier: MPL-2.0
/* The compass picture as a few filled polygons, heading up: the car points
 * to the top of the picture, a needle points north, ticks mark the other
 * directions, a fixed mark at the top is the car's nose. Pure: host-tested. */
#ifndef COMPASS_ROSE_HPP
#define COMPASS_ROSE_HPP

#include <stddef.h>
#include <stdint.h>

#include "hudterm.hpp"

namespace rose {

/* Where the picture goes: its centre and radius, in the buffer's pixels. */
struct Box {
  int cx, cy, r;
};

struct Shape {
  uint8_t colour; /* the cluster's colour index */
  uint8_t count;
  hud::Point points[4];
};

const size_t kMaxShapes = 12;

/* The picture for `heading` (degrees clockwise from north, any integer), in
 * colour order: the main colour's shapes first. Returns the shape count. */
size_t build(const Box& box, int heading, uint8_t main_colour, uint8_t dim_colour, Shape* out, size_t max);

/* With the ring: the nose, the needle and a mark at north, to go inside and
 * on ring(). Returns the shape count (4). */
size_t build_inside(const Box& box, int heading, uint8_t main_colour, uint8_t dim_colour, Shape* out, size_t max);

const size_t kRingPoints = 73;
/* The ring with a tick every 15 degrees, longer at the eight directions, as
 * one closed line: along the circle, out to each tick's end and back.
 * Returns the point count (kRingPoints), 0 when `max` is less. */
size_t ring(const Box& box, int heading, hud::Point* out, size_t max);

/* sin(degrees) * 16384. */
int sin_q14(int degrees);

/* The eight directions' names. */
int sector(int heading); /* 0 north, 1 north-east ... 7 north-west */
const char* abbreviation(int sector);
const char* name_en(int sector);
const char* name_zh(int sector); /* UTF-8 */

/* A heading into 0..359. */
int wrap(int degrees);
/* The shortest way from `from` to `to`, -180..180. */
int turn(int from, int to);

}  // namespace rose

#endif
