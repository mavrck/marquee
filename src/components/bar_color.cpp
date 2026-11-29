// bar.color@1: a solid block of color.

#include "../templates/mt_components.h"

namespace mt {

void draw_bar_color(Canvas& canvas, const Rect& area, const BarColorProps& p, const Frame&) {
  canvas.fillRect(area.x, area.y, area.w, area.h, p.color);
}

}  // namespace mt
