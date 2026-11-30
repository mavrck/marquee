#include "status_screen.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "../generated/config.h"
#include "../templates/mt_components.h"
#include "../version.h"

namespace status_screen {
namespace {

using mt::Font;
using mt::Rect;

constexpr int16_t kLine = 9;  // a line of the built-in font, with a pixel to spare

uint16_t levelColor(problems::Level level) {
  switch (level) {
    case problems::Level::kError: return mt::theme::kStatusDown;
    case problems::Level::kBusy: return mt::theme::kLevelWarning;
    case problems::Level::kInfo: return mt::theme::kLevelInfo;
    case problems::Level::kOk: return mt::theme::kStatusUp;
  }
  return mt::theme::kTextPrimary;
}

void label(mt::Canvas& c, const Rect& r, const char* text, uint16_t color, mt::TextLabelAlign align) {
  mt::TextLabelProps p;
  p.text = text;
  p.color = color;
  p.align = align;
  mt::draw_text_label(c, r, p, mt::Frame());
}

int32_t text_width(const char* s) { return 6 * static_cast<int32_t>(strlen(s)); }  // the built-in font

void wrap(mt::Canvas& c, const Rect& r, const char* text, uint16_t color, Font font, int32_t max_lines) {
  mt::TextWrapProps p;
  p.text = text;
  p.color = color;
  p.font = font;
  p.min_font = Font::kTiny;
  p.max_lines = max_lines;
  mt::draw_text_wrap(c, r, p, mt::Frame());
}

}  // namespace

void draw(mt::Canvas& c, const Rect& area, const problems::Message& m, const Footer& f) {
  c.fillScreen(mt::theme::kBackground);
  const bool wide = area.w >= 128;
  const bool tall = area.h >= 128;

  // Header (tall displays): name and version.
  Rect body = area;
  if (tall) {
    const Rect header{area.x, area.y, area.w, kLine};
    label(c, inset(header, 1, 1, 0, 1), "MARQUEE", mt::theme::kAccent, mt::TextLabelAlign::kLeft);
    char version[24];
    snprintf(version, sizeof version, "v%s", kFirmwareVersion);
    label(c, inset(header, 1, 1, 0, 1), version, mt::theme::kTextMuted, mt::TextLabelAlign::kRight);
    body = inset(body, kLine + 1, 0, 0, 0);
  }

  // Footer (wide displays): the address, signal and time, or why the board just restarted.
  if (wide) {
    const Rect footer = inset(Rect{body.x, static_cast<int16_t>(body.y + body.h - kLine), body.w, kLine}, 0, 1, 0, 1);
    body = inset(body, 0, 0, kLine + 1, 0);
    char clock[12] = "";
    if (f.clock_set) {
      const time_t now = time(nullptr);
      tm local;
      localtime_r(&now, &local);
      strftime(clock, sizeof clock, "%H:%M", &local);
    }
    char left[64];
    if (f.wifi_connected) snprintf(left, sizeof left, "%s  %d dBm  %s", f.ip, f.rssi, clock);
    else snprintf(left, sizeof left, "%s", clock);
    const bool note = f.note && f.note[0];
    const bool both = note && text_width(left) + 6 + text_width(f.note) <= footer.w;
    if (!note || both) label(c, footer, left, mt::theme::kTextMuted, mt::TextLabelAlign::kLeft);
    if (note) label(c, footer, f.note, mt::theme::kLevelWarning, both ? mt::TextLabelAlign::kRight : mt::TextLabelAlign::kLeft);
  }

  // The headline, as large as fits, then what to do about it. One line of the medium font
  // on wide displays; up to three lines on one panel; more room on tall displays.
  const mt::Size headline = tall ? mt::Size{mt::SizeKind::kPercent, 45}
                                 : wide ? mt::Size{mt::SizeKind::kPx, 18} : mt::Size{mt::SizeKind::kPx, 28};
  const mt::Size sizes[] = {headline, {mt::SizeKind::kFill, 1}};
  Rect parts[2];
  split(inset(body, 0, 2, 0, 2), false, 1, sizes, 2, parts);
  wrap(c, parts[0], m.headline, levelColor(m.level), wide ? Font::kMedium : Font::kSmall, wide ? 2 : 3);
  wrap(c, parts[1], m.detail, mt::theme::kTextSecondary, Font::kTiny, 8);
}

}  // namespace status_screen
