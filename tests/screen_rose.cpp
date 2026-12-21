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
}
