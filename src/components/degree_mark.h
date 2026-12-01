// The degree mark after a temperature: a small diamond in a small font, otherwise a ring.
// See temperature's note in marquee-templates' components.yaml for its geometry.
#pragma once

#include "shapes.h"
#include "text.h"

namespace degree_mark {

inline int32_t width(const text::Metrics& m) {
  if (m.cap < 9) return 3;
  return 2 * (m.cap >= 20 ? 3 : 2) + 2;
}

// x: right after the number; top: the capitals' top.
inline void draw(shapes::Shapes& s, const text::Metrics& m, int32_t x, int32_t top, uint16_t color) {
  if (m.cap < 9) {
    s.plot(x + 1, top, color);
    s.plot(x, top + 1, color);
    s.plot(x + 2, top + 1, color);
    s.plot(x + 1, top + 2, color);
  } else {
    const int32_t r = m.cap >= 20 ? 3 : 2;
    s.circle(x + r + 1, top + r + 1, r, color);
    if (r == 3) s.circle(x + r + 1, top + r + 1, r - 1, color);
  }
}

}  // namespace degree_mark
