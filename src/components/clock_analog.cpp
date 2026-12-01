// clock.analog@1: a round face with a rim, a tick at each hour, and thick hour and minute
// hands in their own colors.

#include "../templates/mt_components.h"
#include "clock_time.h"
#include "shapes.h"

namespace mt {

void draw_clock_analog(Canvas& canvas, const Rect& area, const ClockAnalogProps& p, const Frame& frame) {
  shapes::Shapes s(canvas, intersect(area, frame.clip));
  const int32_t r = ((area.w < area.h ? area.w : area.h) - 1) / 2;
  const int32_t cx = area.x + (area.w - 1) / 2, cy = area.y + (area.h - 1) / 2;
  s.fillCircle(cx, cy, r, p.face_color);
  s.circle(cx, cy, r, p.rim_color);
  for (int32_t i = 0; i < 12; i++) {
    const int32_t a = i * 64 / 3;
    const int32_t inner = i % 3 == 0 ? r - 3 : r - 2;
    s.line(cx + rdiv(inner * isin(a), 1024), cy - rdiv(inner * icos(a), 1024), cx + rdiv((r - 1) * isin(a), 1024),
           cy - rdiv((r - 1) * icos(a), 1024), p.tick_color);
  }
  struct tm tm;
  if (!clock_time::local(frame.now, p.tz, p.utc_offset_s, tm)) return;

  // Thicker: the line again, a pixel to each side of it (across the way it mostly runs).
  auto hand = [&](int32_t length, int32_t a, uint16_t color, int32_t before, int32_t after) {
    const int32_t dx = rdiv(length * isin(a), 1024), dy = -rdiv(length * icos(a), 1024);
    const bool steep = (dy < 0 ? -dy : dy) > (dx < 0 ? -dx : dx);
    for (int32_t i = -before; i <= after; i++) {
      const int32_t x = cx + (steep ? i : 0), y = cy + (steep ? 0 : i);
      s.line(x, y, x + dx, y + dy, color);
    }
  };
  const int32_t big = r >= 16 ? 1 : 0;
  hand(r * 8 / 10, (tm.tm_min * 60 + tm.tm_sec) * 256 / 3600, p.minute_color, 0, big);
  hand(r * 5 / 10, ((tm.tm_hour % 12) * 60 + tm.tm_min) * 256 / 720, p.hour_color, big, 1);
  if (p.second_hand) hand(r * 9 / 10, tm.tm_sec * 256 / 60, p.second_color, 0, 0);
  s.fillCircle(cx, cy, 1 + big, p.hour_color);
}

}  // namespace mt
