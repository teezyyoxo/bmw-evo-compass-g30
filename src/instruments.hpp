// SPDX-License-Identifier: MPL-2.0
#ifndef COMPASS_INSTRUMENTS_HPP
#define COMPASS_INSTRUMENTS_HPP

#include <stdio.h>
#include "nbt/ui/draw.hpp"
#include "nbt/ui/renderer.hpp"
#include "screen_rose.hpp"

namespace compass {
namespace d = nbt::ui::draw;

inline const char* view_name(int view) {
  switch (view) {
    case kTape: return "Horizontal";
    case kRose: return "Airbus ROSE";
    case kArc: return "Airbus ARC";
    case kExpanded: return "Boeing EXPANDED";
    default: return "Dial";
  }
}

// All point storage belongs to the window. LVGL keeps references until redraw.
struct Instruments {
  Preferences prefs;
  lv_point_precise_t scale[230], rings[3][74], symbol[18], marker[9];

  static bool path(lv_obj_t* screen, const lv_point_precise_t* points, unsigned count,
                   unsigned width, uint32_t color) {
    lv_obj_t* line = lv_line_create(screen);
    if (!line) return false;
    lv_obj_set_pos(line, 0, 0);
    lv_obj_set_style_line_color(line, lv_color_hex(color), 0);
    lv_obj_set_style_line_width(line, width, 0);
    lv_obj_set_style_line_rounded(line, true, 0);
    lv_line_set_points(line, points, count);
    return true;
  }

  static bool label(const nbt::ui::DrawContext& w, const char* text, const lv_font_t* font,
                    uint32_t color, int x, int y) {
    const int width = d::text_width(text, font);
    return d::label(w.screen, text, font, color, x - width / 2, y - lv_font_get_line_height(font) / 2,
                    width + d::px(3)) != NULL;
  }

  static bool bar(const nbt::ui::DrawContext& w, int x, int y, int width, int height, uint32_t color) {
    return d::box(w.screen, x - width / 2, y, width, height, color, LV_OPA_COVER, 0) != NULL;
  }

  static lv_point_precise_t polar(int x, int y, int r, int angle) {
    const hud::Point p = screen_point(r, angle);
    return lv_point_precise_t{x + p.x, y + p.y};
  }

  lv_point_precise_t front[12], rear[8];

  int pointer(const nbt::ui::DrawContext& w, int x, int y, int r, int position, bool active) {
    const Rotation turn(position);
    const Needle& shape = needle(prefs.pointer);
    const uint32_t ink = active ? prefs.accent(0x37c2ff) : w.colors.muted;
    for (int half = 0; half < 2; ++half) {
      const int n = half ? shape.back : shape.front;
      if (!n) continue;
      lv_point_precise_t* out = half ? rear : front;
      for (int i = 0; i < n; ++i) {
        const hud::Point pt = turn.offset(half ? shape.tail[i] : shape.head[i], r);
        out[i] = {x + pt.x, y + pt.y};
      }
      if (!path(w.screen, out, n, d::px(half ? 3 : 4), half && active ? 0xb9c9d8 : ink)) return -1;
    }
    // The pin stays put even on the asymmetric silhouettes.
    const int cap = d::px(7), dot = d::px(4);
    return d::box(w.screen, x - cap, y - cap, 2 * cap + 1, 2 * cap + 1, 0x0c1014, LV_OPA_COVER, cap) &&
           d::box(w.screen, x - dot, y - dot, 2 * dot + 1, 2 * dot + 1, ink, LV_OPA_COVER, dot) ? 0 : -1;
  }

  int tape(const nbt::ui::DrawContext& w, int position, bool live) {
    const int x = (w.left + w.right) / 2, y = (w.top + w.bottom) / 2 + d::px(10);
    const int half = (w.right - w.left) / 2 - d::px(12);
    const int shown = ((position + 50) / 100) % 360;
    const uint32_t accent = live ? prefs.accent(0x37c2ff) : w.colors.muted;
    if (!bar(w, x, y, 2 * half, d::px(1), w.colors.muted)) return -1;
    // Only the 120-degree window is visible. Every label travels with its tick.
    for (int a = 0; a < 360; a += 5) {
      const int delta = tape_offset(a, position);
      if (delta < -6000 || delta > 6000) continue;
      const int at = x + half * delta / 6000;
      const bool point = a % 45 == 0, major = a % 15 == 0;
      const uint32_t ink = a == 0 ? 0xff6747 : point ? w.colors.foreground : w.colors.muted;
      if (!bar(w, at, y, d::px(point ? 3 : 1), d::px(point ? 21 : major ? 15 : 8), ink)) return -1;
      if (!major) continue;
      char number[8];
      snprintf(number, sizeof(number), "%03d", a);
      const char* text = point ? rose::abbreviation(a / 45) : number;
      const lv_font_t* font = point ? w.fonts.item : w.fonts.line;
      const int pad = d::text_width(text, font) / 2;
      if (at - pad >= w.left && at + pad <= w.right &&
          !label(w, text, font, ink, at, y + d::px(36))) return -1;
    }
    char heading[8];
    snprintf(heading, sizeof(heading), "%03d", shown);
    const int unit = d::text_width("°", w.fonts.title);
    const int wide = d::text_width(heading, w.fonts.code);
    if (!label(w, heading, w.fonts.code, w.colors.foreground, x - unit / 2, y - d::px(46)) ||
        !label(w, "°", w.fonts.title, w.colors.foreground, x + wide / 2, y - d::px(54))) return -1;
    marker[0] = {x - d::px(9), y - d::px(11)};
    marker[1] = {x, y - d::px(2)};
    marker[2] = {x + d::px(9), y - d::px(11)};
    return path(w.screen, marker, 3, d::px(3), accent) &&
           bar(w, x, y, d::px(2), d::px(23), accent) ? 0 : -1;
  }

  // Heading-up compass geometry only. No invented routes, distances or avionics data.
  int nav(const nbt::ui::DrawContext& w, int view, int position, bool live) {
    const int heading = ((position + 50) / 100) % 360;
    const bool full = view == kRose, expanded = view == kExpanded;
    const int x = (w.left + w.right) / 2;
    const int y = full ? (w.top + w.bottom) / 2 : w.bottom - d::px(20);
    const int r = y - w.top - d::px(expanded ? 38 : 22);
    const int span = full ? 180 : expanded ? 65 : 75;
    if (r < d::px(43)) return 0;
    const uint32_t ink = w.colors.foreground;
    const uint32_t mark = !live ? w.colors.muted : prefs.accent(expanded ? ink : 0xffda18);
    const uint32_t value = !live ? w.colors.muted : prefs.accent(expanded ? 0xe975ff : 0x45f58b);

    const int rx = expanded ? expanded_radius(r, w.right - w.left) : r;
    const auto guide = [=](int radius, int angle) {
      if (!expanded) return polar(x, y, radius, angle);
      const hud::Point p = scale_offset(Rotation(angle * 100), rounded(rx * radius, r), radius, 0);
      return lv_point_precise_t{x + p.x, y + p.y};
    };
    // One continuous white scale, with the long ticks labelled in tens of degrees.
    unsigned count = 0;
    scale[count++] = guide(r, -span);
    for (int offset = -span; offset <= span; ++offset) {
      const int a = rose::wrap(heading + offset);
      if (a % 5) continue;
      const bool long_tick = a % 10 == 0;
      const Rotation turn(tape_offset(a, position));
      const auto tick = [x, y, rx, r, &turn](int inset) {
        const hud::Point p = scale_offset(turn, rx, r, inset);
        return lv_point_precise_t{x + p.x, y + p.y};
      };
      const lv_point_precise_t edge = tick(0);
      scale[count++] = edge;
      scale[count++] = tick(d::px(long_tick ? 7 : 3));
      scale[count++] = edge;
      if (a % (full ? 30 : 10) || (!full && (offset < -span + 4 || offset > span - 4))) continue;
      const lv_point_precise_t p = tick(-d::px(expanded ? 14 : 11));
      char text[16];
      snprintf(text, sizeof(text), "%02d", a ? a / 10 : 36);
      if (!label(w, text, w.fonts.line, ink, p.x, p.y)) return -1;
    }
    scale[count++] = guide(r, span);
    if (!path(w.screen, scale, count, d::px(1), ink)) return -1;

    const int inside = full ? 1 : 3;
    for (int i = 0; i < inside; ++i) {
      const int radius = r * (i + 1) / (inside + 1);
      int n = 0;
      for (int a = -span; a <= span; a += 5) rings[i][n++] = guide(radius, a);
      if (expanded) {
        if (!path(w.screen, rings[i], n, 1, 0x8294ac)) return -1;
      } else {
        for (int j = 0; j + 1 < n; j += 2)
          if (!path(w.screen, rings[i] + j, 2, 1, 0x859fb8)) return -1;
      }
    }
    const int top = y - r;
    if (expanded) {
      // Hollow aircraft reference and a broken heading line.
      symbol[0] = {x, y - d::px(14)};
      symbol[1] = {x + d::px(10), y + d::px(10)};
      symbol[2] = {x - d::px(10), y + d::px(10)};
      symbol[3] = symbol[0];
      if (!path(w.screen, symbol, 4, d::px(2), mark)) return -1;
      for (int i = top + d::px(8); i < y - d::px(22); i += d::px(11))
        if (!bar(w, x, i, d::px(1), d::px(6), mark)) return -1;
      marker[0] = {x - d::px(5), top + d::px(5)};
      marker[1] = {x, top - d::px(1)};
      marker[2] = {x + d::px(5), top + d::px(5)};
      if (!path(w.screen, marker, 3, d::px(2), mark)) return -1;
    } else {
      if (!bar(w, x, top - d::px(2), d::px(2), d::px(13), mark) ||
          !bar(w, x, y - d::px(16), d::px(3), d::px(32), mark) ||
          !bar(w, x, y - d::px(4), d::px(30), d::px(3), mark) ||
          !bar(w, x, y + d::px(10), d::px(12), d::px(3), mark)) return -1;
    }
    char bearing[12];
    snprintf(bearing, sizeof(bearing), "%03d°", heading);
    const int col = (w.right - w.left) / (expanded ? 13 : 6);
    const int side = (w.top + w.bottom) / 2 - (expanded ? d::px(16) : 0);
    if (!label(w, "HDG", w.fonts.line, w.colors.muted, w.left + col, side - d::px(16)) ||
        !label(w, bearing, w.fonts.title, value, w.left + col, side + d::px(8)) ||
        !label(w, rose::abbreviation(rose::sector(heading)), w.fonts.title, value, w.right - col, side + d::px(8)) ||
        !label(w, rose::name_en(rose::sector(heading)), w.fonts.line, w.colors.muted,
               w.right - col, side - d::px(16))) return -1;
    return 0;
  }
};
}  // namespace compass
#endif
