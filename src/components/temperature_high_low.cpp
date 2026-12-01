// temperature.high_low@1: a day's high and low on one line, with degree marks when they fit.

#include <stdio.h>
#include <string.h>

#include "../templates/mt_components.h"
#include "degree_mark.h"
#include "shapes.h"
#include "text.h"

namespace mt {

void draw_temperature_high_low(Canvas& canvas, const Rect& area, const TemperatureHighLowProps& p, const Frame& frame) {
  char high[16] = "--", low[16] = "--";
  if (p.has_high) snprintf(high, sizeof high, "%ld", static_cast<long>(p.high));
  if (p.has_low) snprintf(low, sizeof low, "%ld", static_cast<long>(p.low));
  const text::Metrics m = text::metrics(p.font);
  const int32_t mark = degree_mark::width(m);
  const int32_t plain = text::width(p.font, high) + p.gap + text::width(p.font, low);
  const int32_t marked = plain + (p.has_high ? mark : 0) + (p.has_low ? mark : 0);
  const bool marks = marked <= area.w;
  const int32_t total = marks ? marked : plain;

  int32_t x = area.x;
  if (p.align == TemperatureHighLowAlign::kCenter) x = area.x + text::floorDiv(area.w - total, 2);
  if (p.align == TemperatureHighLowAlign::kRight) x = area.x + area.w - total;
  const int32_t top = text::lineTop(area, m);
  const Rect clip = intersect(area, frame.clip);
  shapes::Shapes s(canvas, clip);

  auto part = [&](const char* number, bool has, uint16_t color) {
    text::draw(canvas, p.font, x, top, number, strlen(number), color, clip);
    x += text::width(p.font, number);
    if (marks && has) {
      degree_mark::draw(s, m, x, top, color);
      x += mark;
    }
    x += p.gap;
  };
  const bool scaled = p.has_high && p.colored;
  part(high, p.has_high, scaled ? temperature_color(p.high, p.unit == TemperatureHighLowUnit::kC) : p.color);
  part(low, p.has_low, p.low_color);
}

}  // namespace mt
