// SPDX-License-Identifier: MPL-2.0
#include "rose.hpp"

namespace rose {
namespace {

const int16_t kSin[91] = {
    0,     286,   572,   857,   1143,  1428,  1713,  1997,  2280,  2563,  2845,  3126,  3406,
    3686,  3964,  4240,  4516,  4790,  5063,  5334,  5604,  5872,  6138,  6402,  6664,  6924,
    7182,  7438,  7692,  7943,  8192,  8438,  8682,  8923,  9162,  9397,  9630,  9860,  10087,
    10311, 10531, 10749, 10963, 11174, 11381, 11585, 11786, 11982, 12176, 12365, 12551, 12733,
    12911, 13085, 13255, 13421, 13583, 13741, 13894, 14044, 14189, 14330, 14466, 14598, 14726,
    14849, 14968, 15082, 15191, 15296, 15396, 15491, 15582, 15668, 15749, 15826, 15897, 15964,
    16026, 16083, 16135, 16182, 16225, 16262, 16294, 16322, 16344, 16362, 16374, 16382, 16384};

int round_q14(long v) { return static_cast<int>(v >= 0 ? (v + 8192) >> 14 : -((-v + 8192) >> 14)); }

/* The point `radius` (in 1/16 pixel) from the centre at `angle`, clockwise
 * from the top. */
hud::Point at(const Box& box, int radius16, int angle) {
  const long x = static_cast<long>(radius16) * sin_q14(angle);
  const long y = static_cast<long>(radius16) * sin_q14(angle + 90);
  hud::Point p;
  p.x = static_cast<int16_t>(box.cx + round_q14(x / 16));
  p.y = static_cast<int16_t>(box.cy - round_q14(y / 16));
  return p;
}

/* A tick across the ring at `angle`: from `inner` to `outer` (percent of the
 * radius), `half` pixels (in 1/16) to each side. */
void tick(const Box& box, int angle, int inner, int outer, int half16, uint8_t colour, Shape* s) {
  const int r_in = box.r * 16 * inner / 100, r_out = box.r * 16 * outer / 100;
  const hud::Point a = at(box, r_in, angle), b = at(box, r_out, angle);
  const long sx = static_cast<long>(half16) * sin_q14(angle + 90);
  const long sy = static_cast<long>(half16) * sin_q14(angle + 180);
  const int dx = round_q14(sx / 16), dy = -round_q14(sy / 16);
  s->colour = colour;
  s->count = 4;
  s->points[0].x = static_cast<int16_t>(a.x - dx);
  s->points[0].y = static_cast<int16_t>(a.y - dy);
  s->points[1].x = static_cast<int16_t>(b.x - dx);
  s->points[1].y = static_cast<int16_t>(b.y - dy);
  s->points[2].x = static_cast<int16_t>(b.x + dx);
  s->points[2].y = static_cast<int16_t>(b.y + dy);
  s->points[3].x = static_cast<int16_t>(a.x + dx);
  s->points[3].y = static_cast<int16_t>(a.y + dy);
}

/* Half of the needle: a triangle from the hub's sides to its tip. */
void needle(const Box& box, int angle, int tip, uint8_t colour, Shape* s) {
  const int hub = box.r * 16 * 17 / 100;
  s->colour = colour;
  s->count = 3;
  s->points[0] = at(box, box.r * 16 * tip / 100, angle);
  s->points[1] = at(box, hub, angle + 90);
  s->points[2] = at(box, hub, angle - 90);
}

}  // namespace

int wrap(int degrees) {
  degrees %= 360;
  return degrees < 0 ? degrees + 360 : degrees;
}

int turn(int from, int to) {
  int d = wrap(to - from);
  return d > 180 ? d - 360 : d;
}

int sin_q14(int degrees) {
  const int d = wrap(degrees);
  if (d <= 90) return kSin[d];
  if (d <= 180) return kSin[180 - d];
  if (d <= 270) return -kSin[d - 180];
  return -kSin[360 - d];
}

size_t build(const Box& box, int heading, uint8_t main_colour, uint8_t dim_colour, Shape* out, size_t max) {
  if (max < kMaxShapes || box.r < 8) return 0;
  const int north = -wrap(heading); /* where north is on the picture */
  size_t n = 0;
  /* The car's nose: a fixed mark at the top, pointing down at the ring. */
  Shape* nose = &out[n++];
  nose->colour = main_colour;
  nose->count = 3;
  nose->points[0].x = static_cast<int16_t>(box.cx - box.r * 13 / 100 - 1);
  nose->points[0].y = static_cast<int16_t>(box.cy - box.r);
  nose->points[1].x = static_cast<int16_t>(box.cx + box.r * 13 / 100 + 1);
  nose->points[1].y = static_cast<int16_t>(box.cy - box.r);
  nose->points[2].x = static_cast<int16_t>(box.cx);
  nose->points[2].y = static_cast<int16_t>(box.cy - box.r * 84 / 100);
  needle(box, north, 80, main_colour, &out[n++]);
  const int wide = box.r > 40 ? box.r : 40; /* a tick is at least 2 pixels wide */
  for (int quarter = 1; quarter < 4; ++quarter) tick(box, north + 90 * quarter, 62, 80, wide * 16 * 5 / 100, main_colour, &out[n++]);
  needle(box, north + 180, 56, dim_colour, &out[n++]);
  if (box.r >= 40)
    for (int quarter = 0; quarter < 4; ++quarter)
      tick(box, north + 45 + 90 * quarter, 70, 80, wide * 16 * 3 / 100, dim_colour, &out[n++]);
  return n;
}

size_t build_inside(const Box& box, int heading, uint8_t main_colour, uint8_t dim_colour, Shape* out, size_t max) {
  if (max < 4 || box.r < 8) return 0;
  const int north = -wrap(heading);
  size_t n = 0;
  Shape* nose = &out[n++]; /* above the ticks, pointing down at them */
  nose->colour = main_colour;
  nose->count = 3;
  nose->points[0].x = static_cast<int16_t>(box.cx - box.r * 10 / 100 - 1);
  nose->points[0].y = static_cast<int16_t>(box.cy - box.r);
  nose->points[1].x = static_cast<int16_t>(box.cx + box.r * 10 / 100 + 1);
  nose->points[1].y = static_cast<int16_t>(box.cy - box.r);
  nose->points[2].x = static_cast<int16_t>(box.cx);
  nose->points[2].y = static_cast<int16_t>(box.cy - box.r * 88 / 100);
  needle(box, north, 60, main_colour, &out[n++]);
  Shape* mark = &out[n++]; /* north on the ring: a wedge over its tick */
  mark->colour = main_colour;
  mark->count = 3;
  mark->points[0] = at(box, box.r * 16 * 86 / 100, north);
  mark->points[1] = at(box, box.r * 16 * 70 / 100, north + 9);
  mark->points[2] = at(box, box.r * 16 * 70 / 100, north - 9);
  needle(box, north + 180, 44, dim_colour, &out[n++]);
  return n;
}

size_t ring(const Box& box, int heading, hud::Point* out, size_t max) {
  if (max < kRingPoints || box.r < 8) return 0;
  const int north = -wrap(heading);
  const int base = box.r * 16 * 70 / 100;
  size_t n = 0;
  for (int k = 0; k < 24; ++k) {
    const int angle = north + 15 * k;
    const int reach = k % 6 == 0 ? 86 : k % 3 == 0 ? 81 : 76; /* the four, the eight, the rest */
    out[n++] = at(box, base, angle);
    out[n++] = at(box, box.r * 16 * reach / 100, angle);
    out[n++] = at(box, base, angle);
  }
  out[n++] = out[0];
  return n;
}

int sector(int heading) { return (wrap(heading) * 2 + 45) / 90 % 8; }

const char* abbreviation(int s) {
  static const char* const kNames[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  return kNames[s & 7];
}

const char* name_en(int s) {
  static const char* const kNames[8] = {"North", "Northeast", "East", "Southeast", "South", "Southwest", "West", "Northwest"};
  return kNames[s & 7];
}

const char* name_zh(int s) {
  static const char* const kNames[8] = {"\xE5\x8C\x97",             "\xE4\xB8\x9C\xE5\x8C\x97", "\xE4\xB8\x9C",
                                        "\xE4\xB8\x9C\xE5\x8D\x97", "\xE5\x8D\x97",             "\xE8\xA5\xBF\xE5\x8D\x97",
                                        "\xE8\xA5\xBF",             "\xE8\xA5\xBF\xE5\x8C\x97"};
  return kNames[s & 7];
}

}  // namespace rose
