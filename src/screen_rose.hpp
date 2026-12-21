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
}  // namespace compass
#endif
