// SPDX-License-Identifier: MPL-2.0
#ifndef COMPASS_SCREEN_ROSE_HPP
#define COMPASS_SCREEN_ROSE_HPP
#include "rose.hpp"

namespace compass {
// Independent of cluster discovery. In this view N is fixed and the
// chevron points to the reported heading, clockwise from true screen up.
inline hud::Point screen_point(int radius, int angle) {
  const hud::Point p = {static_cast<int16_t>(radius * rose::sin_q14(angle) / 16384),
                        static_cast<int16_t>(-radius * rose::sin_q14(angle + 90) / 16384)};
  return p;
}
inline bool screen_heading(int heading) { return heading >= 0 && heading < 360; }
enum View { kDial, kTape, kRose, kArc, kExpanded, kViews };
inline int advance(int view, int step) { return (view + step + kViews) % kViews; }

// Positions are hundredths of a degree. Cross north by the short route.
inline int tape_offset(int angle, int position) {
  return (angle * 100 - position + 54000) % 36000 - 18000;
}

struct Motion {
  int start, goal;
  uint64_t at;
  Motion() : start(-1), goal(-1), at(0) {}
  int position(uint64_t now) const {
    if (goal < 0) return -1;
    const uint64_t elapsed = now - at;
    if (elapsed >= 120 || start == goal * 100) return goal * 100;
    return (36000 + start + tape_offset(goal, start) * static_cast<int>(elapsed) / 120) % 36000;
  }
  void follow(int heading, bool smooth, uint64_t now) {
    const int prev = position(now);
    if (!screen_heading(heading)) {
      goal = start = -1;
      return;
    }
    const int change = tape_offset(heading, prev);
    if (!smooth || prev < 0 || change < -9000 || change > 9000) {
      start = heading * 100;
    } else if (heading == goal) {
      return;
    } else {
      start = prev;
    }
    at = now;
    goal = heading;
  }
};

// Define both halves around a permanent (0,0) spindle. Local +y points down.
// Coordinates are percentages of the full dial radius, inside the 70% ring.
struct Needle {
  const char* name;
  int front, back;
  hud::Point head[12], tail[8];
};
enum { kNeedles = 8 };
inline const Needle& needle(int id) {
  static const Needle shapes[kNeedles] = {
    {"Dart", 5, 0, {{0,-53},{24,47},{0,24},{-24,47},{0,-53}}, {}},
    {"Diamond", 3, 3, {{-14,0},{0,-60},{14,0}}, {{-14,0},{0,60},{14,0}}},
    {"Arrow", 5, 2, {{0,0},{0,-60},{-17,-33},{0,-60},{17,-33}}, {{0,0},{0,60}}},
    {"Twin V", 3, 3, {{-23,-18},{0,-48},{23,-18}}, {{-23,42},{0,12},{23,42}}},
    {"Blade", 4, 4, {{0,0},{-9,-19},{0,-60},{9,-19}}, {{0,0},{9,19},{0,60},{-9,19}}},
    {"Glider", 11, 0, {{0,-56},{0,48},{-12,55},{0,48},{12,55},{0,48},
                       {0,-21},{-39,5},{0,-21},{39,5},{0,-21}}, {}},
    {"Spear", 5, 2, {{0,0},{-12,-26},{0,-60},{12,-26},{0,0}}, {{0,0},{0,60}}},
    {"Vector", 7, 3, {{0,-57},{22,-23},{7,-28},{0,0},{-7,-28},{-22,-23},{0,-57}},
                     {{-11,53},{0,0},{11,53}}}
  };
  return shapes[id];
}

inline int fine_sin(int angle) {
  const int a = (angle + 36000) % 36000;
  const int lo = rose::sin_q14(a / 100), hi = rose::sin_q14(a / 100 + 1);
  // Divide once after weighting both samples so mirrored angles round alike.
  const int fraction = a % 100;
  return (lo * (100 - fraction) + hi * fraction) / 100;
}
inline int rounded(int value, int scale) {
  return (value + (value < 0 ? -scale / 2 : scale / 2)) / scale;
}
struct Rotation {
  int s, c;
  explicit Rotation(int position) : s(fine_sin(position)), c(fine_sin(position + 9000)) {}
  hud::Point offset(const hud::Point& p, int radius) const {
    const hud::Point v = {
      static_cast<int16_t>(rounded((p.x * c - p.y * s) * radius, 1638400)),
      static_cast<int16_t>(rounded((p.y * c + p.x * s) * radius, 1638400))
    };
    return v;
  }
};

// Boeing EXPANDED uses the wide panel, keeping the side readouts clear.
// Widen only the scale coordinates. Symbols, text and tick lengths stay unscaled.
inline int expanded_radius(int radius, int width) {
  const int limit = width * 2 / 5;
  return 2 * radius < limit ? 2 * radius : limit;
}
inline hud::Point scale_offset(const Rotation& turn, int rx, int ry, int inset) {
  return hud::Point{static_cast<int16_t>(rounded((rx - inset) * turn.s, 16384)),
                    static_cast<int16_t>(-rounded((ry - inset) * turn.c, 16384))};
}

struct Preferences {
  int view, color, motion, pointer;
  void change(size_t row, int step) {
    if (row == 0) view = advance(view, step);
    if (row == 1) color = (color + step + 5) % 5;
    if (row == 2) motion = !motion;
    if (row == 3) pointer = (pointer + step + kNeedles) % kNeedles;
  }
  bool valid() const {
    return pointer >= 0 && pointer < kNeedles &&
           view >= 0 && view < kViews && color >= 0 && color < 5 && (motion == 0 || motion == 1);
  }
  bool differs(const Preferences& old) const {
    return pointer != old.pointer || view != old.view || color != old.color || motion != old.motion;
  }
  uint32_t accent(uint32_t standard) const {
    static const uint32_t choices[] = {0, 0x37c2ff, 0xffa13c, 0x57efa0, 0xea90ff};
    return color ? choices[color] : standard;
  }
  const char* palette() const {
    static const char* const colors[] = {"Original", "Ice blue", "Amber", "Emerald", "Violet"};
    return colors[color];
  }
};
}  // namespace compass
#endif
