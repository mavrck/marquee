// clock.digital@1: the time as digits ("9:42" with AM / PM in the tiny font), ticking
// from the device clock.

#include <stdio.h>
#include <string.h>

#include "../templates/mt_components.h"
#include "clock_time.h"
#include "text.h"

namespace mt {

void draw_clock_digital(Canvas& canvas, const Rect& area, const ClockDigitalProps& p, const Frame& frame) {
  char time_text[16];
  const char* ampm = "";
  struct tm tm;
  if (!clock_time::local(frame.now, p.tz, p.utc_offset_s, tm)) {
    snprintf(time_text, sizeof time_text, "--:--");
  } else {
    if (p.h24) {
      snprintf(time_text, sizeof time_text, "%02d:%02d", tm.tm_hour, tm.tm_min);
    } else {
      snprintf(time_text, sizeof time_text, "%d:%02d", tm.tm_hour % 12 ? tm.tm_hour % 12 : 12, tm.tm_min);
      if (p.ampm) ampm = tm.tm_hour < 12 ? "AM" : "PM";
    }
    if (p.seconds) {
      const size_t n = strlen(time_text);
      snprintf(time_text + n, sizeof time_text - n, ":%02d", tm.tm_sec);
    }
  }
  const size_t tn = strlen(time_text), an = strlen(ampm);
  const Font tiny = static_cast<Font>(0);

  auto gapFor = [](Font role) { return font(role) == nullptr ? 0 : 1; };
  auto widthIn = [&](Font role) {
    return text::width(role, time_text, tn) + (an ? gapFor(role) + text::width(tiny, ampm, an) : 0);
  };
  // The font is the largest the widest time fits in, so it doesn't change with the hour.
  auto widestIn = [&](Font role) {
    return text::width(role, p.seconds ? "00:00:00" : "00:00") +
           (p.ampm && !p.h24 ? gapFor(role) + text::width(tiny, "AM") : 0);
  };
  Font roles[8];
  const uint8_t count = text::candidates(p.font, p.has_min_font, p.min_font, roles);
  Font role = roles[count - 1];
  for (uint8_t i = 0; i < count; i++) {
    if (text::fitsHeight(text::metrics(roles[i]), area.h) && widestIn(roles[i]) <= area.w) {
      role = roles[i];
      break;
    }
  }

  const int32_t total = widthIn(role);
  int32_t x = area.x;
  if (p.align == ClockDigitalAlign::kCenter) x = area.x + text::floorDiv(area.w - total, 2);
  if (p.align == ClockDigitalAlign::kRight) x = area.x + area.w - total;
  const int32_t top = text::lineTop(area, text::metrics(role));
  const Rect clip = intersect(area, frame.clip);
  text::draw(canvas, role, x, top, time_text, tn, p.color, clip);
  if (an) {
    text::draw(canvas, tiny, x + text::width(role, time_text, tn) + gapFor(role), top, ampm, an,
               p.has_ampm_color ? p.ampm_color : p.color, clip);
  }
}

}  // namespace mt
