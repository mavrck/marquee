// status.dot@1: a filled dot for up, down or unknown.

#include "../templates/mt_components.h"
#include "shapes.h"

namespace mt {

void draw_status_dot(Canvas& canvas, const Rect& area, const StatusDotProps& p, const Frame& frame) {
  const uint16_t color = p.status == StatusDotStatus::kUp     ? p.up_color
                         : p.status == StatusDotStatus::kDown ? p.down_color
                                                              : p.unknown_color;
  const int32_t r = ((area.w < area.h ? area.w : area.h) - 1) / 2;
  shapes::Shapes(canvas, intersect(area, frame.clip))
      .fillCircle(area.x + (area.w - 1) / 2, area.y + (area.h - 1) / 2, r, color);
}

}  // namespace mt
