// text.relative_time@1: how long ago something happened ("12m ago"), from the device clock.

#include <stdio.h>
#include <string.h>

#include "../templates/mt_components.h"
#include "text.h"

namespace mt {

void draw_text_relative_time(Canvas& canvas, const Rect& area, const TextRelativeTimeProps& p, const Frame& frame) {
  if (!p.has_at || frame.now <= 0) return;
  const int64_t ago = frame.now - p.at;
  char s[24];
  if (ago < 60) snprintf(s, sizeof s, "just now");
  else if (ago < 3600) snprintf(s, sizeof s, "%lldm ago", static_cast<long long>(ago / 60));
  else if (ago < 86400) snprintf(s, sizeof s, "%lldh ago", static_cast<long long>(ago / 3600));
  else snprintf(s, sizeof s, "%lldd ago", static_cast<long long>(ago / 86400));

  const size_t n = strlen(s);
  const int32_t w = text::width(p.font, s, n);
  int32_t x = area.x;
  if (p.align == TextRelativeTimeAlign::kCenter) x = area.x + text::floorDiv(area.w - w, 2);
  if (p.align == TextRelativeTimeAlign::kRight) x = area.x + area.w - w;
  text::draw(canvas, p.font, x, text::lineTop(area, text::metrics(p.font)), s, n, p.color, intersect(area, frame.clip));
}

}  // namespace mt
