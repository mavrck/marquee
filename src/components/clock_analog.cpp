// clock.analog@1: a round face with a tick at each hour, and hour and minute hands.

#include "../templates/mt_components.h"
#include "clock_time.h"
#include "shapes.h"

namespace mt {

void draw_clock_analog(Canvas& canvas, const Rect& area, const ClockAnalogProps& p, const Frame& frame) {
  shapes::Shapes s(canvas, intersect(area, frame.clip));
  const int32_t r = ((area.w < area.h ? area.w : area.h) - 1) / 2;
  const int32_t cx = area.x + (area.w - 1) / 2, cy = area.y + (area.h - 1) / 2;
  s.fillCircle(cx, cy, r, p.face_color);
  for (int32_t i = 0; i < 12; i++) {
    const int32_t a = i * 64 / 3;
    const int32_t inner = i % 3 == 0 ? r - 3 : r - 2;
    s.line(cx + rdiv(inner * isin(a), 1024), cy - rdiv(inner * icos(a), 1024), cx + rdiv((r - 1) * isin(a), 1024),
           cy - rdiv((r - 1) * icos(a), 1024), p.tick_color);
  }
  struct tm tm;
  if (!clock_time::local(frame.now, p.tz, p.utc_offset_s, tm)) return;

  auto hand = [&](int32_t length, int32_t a, uint16_t color) {
    s.line(cx, cy, cx + rdiv(length * isin(a), 1024), cy - rdiv(length * icos(a), 1024), color);
  };
  hand(r * 5 / 10, ((tm.tm_hour % 12) * 60 + tm.tm_min) * 256 / 720, p.hand_color);
  hand(r * 8 / 10, (tm.tm_min * 60 + tm.tm_sec) * 256 / 3600, p.hand_color);
  if (p.second_hand) hand(r * 9 / 10, tm.tm_sec * 256 / 60, p.second_color);
  s.plot(cx, cy, p.hand_color);
}

}  // namespace mt
