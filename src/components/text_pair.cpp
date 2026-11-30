// text.pair@1: a muted label and its value on one line ("Wind E 4mph").

#include <string.h>

#include "../templates/mt_components.h"
#include "text.h"

namespace mt {

void draw_text_pair(Canvas& canvas, const Rect& area, const TextPairProps& p, const Frame& frame) {
  const char* label = p.label ? p.label : "";
  const char* value = p.value ? p.value : "";
  const int32_t lw = text::width(p.font, label);
  const int32_t total = lw + p.gap + text::width(p.font, value);
  int32_t x = area.x;
  if (p.align == TextPairAlign::kCenter) x = area.x + text::floorDiv(area.w - total, 2);
  if (p.align == TextPairAlign::kRight) x = area.x + area.w - total;
  const int32_t top = text::lineTop(area, text::metrics(p.font));
  const Rect clip = intersect(area, frame.clip);
  text::draw(canvas, p.font, x, top, label, strlen(label), p.label_color, clip);
  text::draw(canvas, p.font, x + lw + p.gap, top, value, strlen(value), p.color, clip);
}

}  // namespace mt
