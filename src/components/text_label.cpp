// text.label@1: one line of text, clipped to its area, in the largest font that fits.

#include <ctype.h>
#include <string.h>

#include "../templates/mt_components.h"
#include "text.h"

namespace mt {

void draw_text_label(Canvas& canvas, const Rect& area, const TextLabelProps& p, const Frame& frame) {
  const char* s = p.text ? p.text : "";
  char upper[256];
  if (p.upper) {
    size_t i = 0;
    for (; s[i] && i < sizeof upper - 1; i++) upper[i] = static_cast<char>(toupper(static_cast<uint8_t>(s[i])));
    upper[i] = '\0';
    s = upper;
  }
  const size_t n = strlen(s);

  Font roles[8];
  const uint8_t count = text::candidates(p.font, p.has_min_font, p.min_font, roles);
  Font role = roles[count - 1];
  for (uint8_t i = 0; i < count; i++) {
    if (text::fitsHeight(text::metrics(roles[i]), area.h) && text::width(roles[i], s, n) <= area.w) {
      role = roles[i];
      break;
    }
  }

  const int32_t w = text::width(role, s, n);
  int32_t x = area.x;
  if (p.align == TextLabelAlign::kCenter) x = area.x + text::floorDiv(area.w - w, 2);
  if (p.align == TextLabelAlign::kRight) x = area.x + area.w - w;
  text::draw(canvas, role, x, text::lineTop(area, text::metrics(role)), s, n, p.color, intersect(area, frame.clip));
}

}  // namespace mt
