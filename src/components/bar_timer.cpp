// bar.timer@1: a bar that fills over duration_s from when its item (or sequence step) started.

#include "../templates/mt_components.h"

namespace mt {

void draw_bar_timer(Canvas& canvas, const Rect& area, const BarTimerProps& p, const Frame& frame) {
  const int64_t duration = static_cast<int64_t>(p.duration_s > 1 ? p.duration_s : 1) * 1000;
  const int64_t elapsed = frame.elapsed_ms < duration ? frame.elapsed_ms : duration;
  const int16_t filled = static_cast<int16_t>(area.w * elapsed / duration);
  const Rect done = intersect(Rect{area.x, area.y, filled, area.h}, frame.clip);
  const Rect rest = intersect(Rect{static_cast<int16_t>(area.x + filled), area.y, static_cast<int16_t>(area.w - filled), area.h}, frame.clip);
  canvas.fillRect(done.x, done.y, done.w, done.h, p.color);
  canvas.fillRect(rest.x, rest.y, rest.w, rest.h, p.track_color);
}

}  // namespace mt
