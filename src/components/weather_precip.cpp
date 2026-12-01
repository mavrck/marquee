// weather.precip@1: a raindrop and the chance of rain ("80%").

#include <stdio.h>
#include <string.h>

#include "../templates/mt_components.h"
#include "shapes.h"
#include "text.h"

namespace mt {
namespace {

constexpr int32_t kDropW = 5, kGap = 2;
constexpr uint8_t kDropRows[] = {1, 1, 3, 3, 5, 5, 3};  // widths, top to bottom
constexpr int32_t kDropH = sizeof kDropRows;

}  // namespace

void draw_weather_precip(Canvas& canvas, const Rect& area, const WeatherPrecipProps& p, const Frame& frame) {
  char percent[16];
  snprintf(percent, sizeof percent, "%ld%%", static_cast<long>(p.chance));
  const text::Metrics m = text::metrics(p.font);
  const int32_t total = kDropW + kGap + text::width(p.font, percent);
  int32_t x = area.x;
  if (p.align == WeatherPrecipAlign::kCenter) x = area.x + text::floorDiv(area.w - total, 2);
  if (p.align == WeatherPrecipAlign::kRight) x = area.x + area.w - total;
  const int32_t top = text::lineTop(area, m);
  const Rect clip = intersect(area, frame.clip);

  shapes::Shapes s(canvas, clip);
  const int32_t dropTop = top + text::floorDiv(m.cap - kDropH, 2);
  for (int32_t i = 0; i < kDropH; i++) {
    s.hline(x + (kDropW - kDropRows[i]) / 2, dropTop + i, kDropRows[i], p.drop_color);
  }
  text::draw(canvas, p.font, x + kDropW + kGap, top, percent, strlen(percent), p.color, clip);
}

}  // namespace mt
