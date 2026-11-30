// text.scroll@1: text scrolling right to left, starting again once its end has passed the
// left edge. In overflow mode, text that fits stays still.
//
// The position comes from the time since the item started (frame.elapsed_ms), so the
// component keeps no state and the previews can show exactly where text is at a moment.
// Drawn every frame in time with the panel refresh, it moves at most a pixel or so a
// frame, which keeps the halves of the panel either side of row 32 in step.

#include <string.h>

#include "../templates/mt_components.h"
#include "text.h"

namespace mt {

void draw_text_scroll(Canvas& canvas, const Rect& area, const TextScrollProps& p, const Frame& frame) {
  const char* s = p.text ? p.text : "";
  const size_t n = strlen(s);
  const Rect clip = intersect(area, frame.clip);

  Font roles[8];
  const uint8_t count = text::candidates(p.font, p.has_min_font, p.min_font, roles);
  Font tall[8];
  uint8_t tall_count = 0;
  for (uint8_t i = 0; i < count; i++) {
    if (text::fitsHeight(text::metrics(roles[i]), area.h)) tall[tall_count++] = roles[i];
  }
  if (tall_count == 0) tall[tall_count++] = roles[count - 1];

  if (p.mode == TextScrollMode::kOverflow) {
    for (uint8_t i = 0; i < tall_count; i++) {
      const int32_t w = text::width(tall[i], s, n);
      if (w <= area.w) {
        const int32_t x = p.align == TextScrollAlign::kCenter ? area.x + text::floorDiv(area.w - w, 2) : area.x;
        text::draw(canvas, tall[i], x, text::lineTop(area, text::metrics(tall[i])), s, n, p.color, clip);
        return;
      }
    }
  }

  const Font role = tall[0];
  const int64_t offset = static_cast<int64_t>(frame.elapsed_ms) * p.speed_px_s / 1000;
  const int64_t cycle = area.w + text::width(role, s, n);
  const int32_t x = area.x + area.w - static_cast<int32_t>(cycle > 0 ? offset % cycle : 0);
  text::draw(canvas, role, x, text::lineTop(area, text::metrics(role)), s, n, p.color, clip);
}

}  // namespace mt
