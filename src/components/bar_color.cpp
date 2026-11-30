// bar.color@1: a solid block of color.

#include "../templates/mt_components.h"

namespace mt {

void draw_bar_color(Canvas& canvas, const Rect& area, const BarColorProps& p, const Frame& frame) {
  const Rect r = intersect(area, frame.clip);
  canvas.fillRect(r.x, r.y, r.w, r.h, p.color);
}

}  // namespace mt
