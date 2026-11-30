// temperature@1: a temperature with a degree mark, colored from the theme's scale, after
// an optional label ("H69°"). See its note in components.yaml for the mark's geometry.

#include <stdio.h>
#include <string.h>

#include "../templates/mt_components.h"
#include "shapes.h"
#include "text.h"

namespace mt {
namespace {

int32_t degreeWidth(const text::Metrics& m) {
  if (m.cap < 9) return 3;
  return 2 * (m.cap >= 20 ? 3 : 2) + 2;
}

}  // namespace

void draw_temperature(Canvas& canvas, const Rect& area, const TemperatureProps& p, const Frame& frame) {
  char number[16];
  if (p.has_value) snprintf(number, sizeof number, "%ld", static_cast<long>(p.value));
  else snprintf(number, sizeof number, "--");
  const char* label = p.label ? p.label : "";
  const size_t ln = strlen(label), nn = strlen(number);

  auto widthIn = [&](Font role) {
    return (ln ? text::width(role, label, ln) + p.gap : 0) + text::width(role, number, nn) +
           (p.has_value ? degreeWidth(text::metrics(role)) : 0);
  };
  Font roles[8];
  const uint8_t count = text::candidates(p.font, p.has_min_font, p.min_font, roles);
  Font role = roles[count - 1];
  for (uint8_t i = 0; i < count; i++) {
    if (text::fitsHeight(text::metrics(roles[i]), area.h) && widthIn(roles[i]) <= area.w) {
      role = roles[i];
      break;
    }
  }

  const text::Metrics m = text::metrics(role);
  const int32_t total = widthIn(role);
  int32_t x = area.x;
  if (p.align == TemperatureAlign::kCenter) x = area.x + text::floorDiv(area.w - total, 2);
  if (p.align == TemperatureAlign::kRight) x = area.x + area.w - total;
  const int32_t top = text::lineTop(area, m);
  const Rect clip = intersect(area, frame.clip);

  if (ln) {
    text::draw(canvas, role, x, top, label, ln, p.label_color, clip);
    x += text::width(role, label, ln) + p.gap;
  }
  const uint16_t color =
      p.has_value && p.colored ? temperature_color(p.value, p.unit == TemperatureUnit::kC) : p.color;
  text::draw(canvas, role, x, top, number, nn, color, clip);
  if (!p.has_value) return;

  x += text::width(role, number, nn);
  shapes::Shapes s(canvas, clip);
  if (m.cap < 9) {
    s.plot(x + 1, top, color);
    s.plot(x, top + 1, color);
    s.plot(x + 2, top + 1, color);
    s.plot(x + 1, top + 2, color);
  } else {
    const int32_t r = m.cap >= 20 ? 3 : 2;
    s.circle(x + r + 1, top + r + 1, r, color);
    if (r == 3) s.circle(x + r + 1, top + r + 1, r - 1, color);
  }
}

}  // namespace mt
