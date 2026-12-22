// SPDX-License-Identifier: MPL-2.0
#include "screen_rose.hpp"
#include <assert.h>
int main() {
  using compass::screen_point;
  assert(screen_point(100,0).y == -100);
  assert(screen_point(100,90).x == 100);
  assert(screen_point(100,180).y == 100);
  assert(screen_point(100,270).x == -100);
  hud::Point ne = screen_point(100,45);
  assert(ne.x == -ne.y && ne.x >= 70 && ne.x <= 71);
  assert(!compass::screen_heading(-1) && !compass::screen_heading(360));
  for (int i=0;i<360;++i) assert(compass::screen_heading(i));

  compass::Motion m;
  assert(m.position(0) == -1);
  for (int i = 0; i < 360; ++i) {
    const int next = rose::wrap(i + 2);
    m.follow(i, false, 0);
    m.follow(next, true, 10);
    assert(m.position(70) == rose::wrap(i + 1) * 100);
    assert(m.position(130) == next * 100);
    m.follow(i, true, 150);
    assert(m.position(210) == rose::wrap(i + 1) * 100);
    assert(m.position(270) == i * 100);
  }
  m.follow(359, false, 1);
  m.follow(1, true, 10);
  assert(m.position(70) == 0);
  m.follow(15, true, 70);
  assert(m.position(70) == 0);
  assert(m.position(190) == 1500);
  m.follow(200, true, 200);
  assert(m.position(200) == 20000);
  m.follow(-1, true, 300);
  assert(m.position(300) == -1);
  assert(compass::tape_offset(0, 35950) == 50);
  assert(compass::tape_offset(355, 150) == -650);
  // The wide scale is symmetric through north and keeps the original height.
  const int ry = 276, rx = compass::expanded_radius(ry, 1376);
  assert(rx == 550 && compass::expanded_radius(ry, 2000) == 552);
  const hud::Point top = compass::scale_offset(compass::Rotation(0), rx, ry, 0);
  assert(top.x == 0 && top.y == -ry);
  int last_x = 0;
  for (int a = 0; a <= 6500; a += 5) {
    const hud::Point left = compass::scale_offset(compass::Rotation(-a), rx, ry, 0);
    const hud::Point right = compass::scale_offset(compass::Rotation(a), rx, ry, 0);
    assert(left.x == -right.x && left.y == right.y);
    assert(right.x >= last_x && right.y >= -ry && right.y < 0);
    last_x = right.x;
  }
  assert(last_x >= 495 && last_x <= 500);
  compass::Preferences prefs = {};
  prefs.change(0, -1);
  assert(prefs.view == compass::kExpanded);
  prefs.change(0, 1);
  prefs.change(1, -1);
  prefs.change(2, 1);
  assert(prefs.view == compass::kDial && prefs.color == 4 && prefs.motion == 1 && prefs.valid());
  prefs.change(3, -1);
  assert(prefs.pointer == compass::kNeedles - 1);
  for (int i = 0; i < compass::kNeedles; ++i) {
    prefs.change(3, 1);
    assert(prefs.pointer == i && prefs.valid());
    const compass::Needle& shape = compass::needle(i);
    assert(shape.front >= 2 && shape.front <= 12 && shape.back <= 8);
    for (int a = 0; a < 36000; a += 25) {
      const compass::Rotation turn(a), other((a + 18000) % 36000);
      const hud::Point hub = turn.offset({0,0}, 187);
      assert(hub.x == 0 && hub.y == 0);
      for (int j = 0; j < shape.front + shape.back; ++j) {
        const hud::Point v = j < shape.front ? shape.head[j] : shape.tail[j - shape.front];
        const hud::Point p = turn.offset(v, 187), q = other.offset(v, 187);
        assert(p.x == -q.x && p.y == -q.y);
        assert(p.x * p.x + p.y * p.y < 120 * 120);
      }
    }
  }
  prefs.pointer = compass::kNeedles;
  assert(!prefs.valid());
  prefs.pointer = 0;
  prefs.view = 9;
  assert(!prefs.valid());
}
