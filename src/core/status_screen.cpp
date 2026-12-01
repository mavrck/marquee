#include "status_screen.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "../components/shapes.h"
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

// "21:42" or "9:42 PM"; empty until the clock is set.
void clockText(const Footer& f, char* out, size_t size) {
  out[0] = '\0';
  if (!f.clock_set) return;
  const time_t now = time(nullptr);
  tm local;
  localtime_r(&now, &local);
  if (f.clock_24h) snprintf(out, size, "%02d:%02d", local.tm_hour, local.tm_min);
  else snprintf(out, size, "%d:%02d %s", local.tm_hour % 12 ? local.tm_hour % 12 : 12, local.tm_min, local.tm_hour < 12 ? "AM" : "PM");
}

// The logo's blocks, in its colors.
constexpr uint16_t kBlocks[] = {mt::rgb565(0x00, 0x7B, 0xFF), mt::rgb565(0x00, 0xE5, 0x2E),
                                mt::rgb565(0xFF, 0xB9, 0x00), mt::rgb565(0xED, 0x00, 0xF5)};
constexpr int16_t kBlock = 9, kBlockGap = 2, kBlockCount = 4;

// How big block i is (0 to kBlock): they pop in one after another, stay, and go the same way.
int16_t blockSize(int32_t i, uint32_t now_ms) {
  constexpr int32_t kCycle = 2400, kStep = 180, kGrow = 180, kOutAt = 1400;
  const int32_t t = static_cast<int32_t>(now_ms % kCycle) - i * kStep;
  const int32_t in = t <= 0 ? 0 : t >= kGrow ? kGrow : t;
  const int32_t out = t <= kOutAt ? 0 : t >= kOutAt + kGrow ? kGrow : t - kOutAt;
  return static_cast<int16_t>(kBlock * (in - out) / kGrow);
}

// The square logo: a white M over the four blocks, in the proportions of the website's.
constexpr int16_t kLogoW = 42, kLogoH = 47;

void logo(mt::Canvas& c, int16_t x, int16_t y, bool animate = false, uint32_t now_ms = 0) {
  shapes::Shapes s(c, Rect{x, y, kLogoW, kLogoH});
  constexpr int16_t kStem = 9, kM = 33;  // a stem's width, the M's height
  for (int16_t i = 0; i < kLogoW / 2; i++) {  // column by column, each side mirroring the other
    int16_t top = i < kStem ? 0 : (i - kStem + 1) * 13 / 10;
    int16_t bottom = i < kStem ? kM : 17 + (i - kStem) * 13 / 10;
    if (bottom > 29 && i >= kStem) bottom = 29;
    if (i == 0) {  // rounded corners
      top++;
      bottom--;
    }
    if (i == kStem - 1) bottom--;
    s.vline(x + i, y + top, bottom - top, mt::theme::kTextPrimary);
    s.vline(x + kLogoW - 1 - i, y + top, bottom - top, mt::theme::kTextPrimary);
  }
  for (int16_t i = 0; i < kBlockCount; i++) {
    const int16_t size = animate ? blockSize(i, now_ms) : kBlock;
    if (size <= 0) continue;
    const int16_t in = (kBlock - size) / 2;
    s.fillRoundRect(x + i * (kBlock + kBlockGap) + in, y + kLogoH - kBlock + in, size, size,
                    size >= 8 ? 2 : size >= 4 ? 1 : 0, kBlocks[i]);
  }
}

// Where the logo goes: in the first panel, above where a footer goes, or near the top of tall
// displays. The same on every screen that has it, so it stays put from one to the next.
Rect logoAt(const Rect& area) {
  if (area.h >= 128) return Rect{static_cast<int16_t>(area.x + (area.w - kLogoW) / 2), static_cast<int16_t>(area.y + 8), kLogoW, kLogoH};
  return Rect{static_cast<int16_t>(area.x + (64 - kLogoW) / 2), static_cast<int16_t>(area.y + (area.h - kLine - kLogoH) / 2), kLogoW, kLogoH};
}

// The logo with its blocks moving, "Loading", and the stage: beside it, or under it on tall
// displays and one panel (which has no room for the stage).
void loading(mt::Canvas& c, const Rect& area, const char* stage, uint32_t now_ms) {
  const Rect at = logoAt(area);
  logo(c, at.x, at.y, true, now_ms);
  if (area.w >= 128 && area.h < 128) {
    const Rect body = inset(area, 4, 0, 13, 68);
    const mt::Size sizes[] = {{mt::SizeKind::kPx, 24}, {mt::SizeKind::kFill, 1}};
    Rect parts[2];
    split(body, false, 0, sizes, 2, parts);
    wrap(c, parts[0], "Loading", mt::theme::kTextPrimary, Font::kMedium, 1);
    wrap(c, parts[1], stage, mt::theme::kAccent, Font::kTiny, 2);
    return;
  }
  int16_t y = at.y + kLogoH + 4;
  label(c, Rect{area.x, y, area.w, kLine}, "Loading", mt::theme::kTextPrimary, mt::TextLabelAlign::kCenter);
  if (area.h >= 128) {
    label(c, Rect{area.x, static_cast<int16_t>(y + kLine + 6), area.w, kLine}, stage, mt::theme::kAccent,
          mt::TextLabelAlign::kCenter);
  }
}

void emptyPlaylist(mt::Canvas& c, const Rect& area, const problems::Message& m, const Footer& f) {
  const bool tall = area.h >= 128, wide = area.w >= 192;
  const Rect at = logoAt(area);
  Rect body = area;
  if (area.w >= 128) {
    const Rect footer = inset(Rect{area.x, static_cast<int16_t>(area.y + area.h - kLine), area.w, kLine}, 0, 1, 0, 1);
    body = inset(body, 0, 0, kLine, 0);
    char clock[12];
    clockText(f, clock, sizeof clock);
    if (f.wifi_connected) label(c, footer, f.ip, mt::theme::kTextMuted, mt::TextLabelAlign::kLeft);
    label(c, footer, clock, mt::theme::kTextMuted, mt::TextLabelAlign::kRight);
  }
  if (tall) {
    logo(c, at.x, at.y);
    body = inset(body, 8 + kLogoH + 4, 2, 0, 2);
  } else if (wide) {
    logo(c, at.x, at.y);
    body = inset(body, 0, 4, 0, 68);
  } else {
    body = inset(body, 0, 2, 0, 2);
  }
  const char* headline = area.w < 128 ? "Playlist is empty" : m.headline;
  const char* detail = area.w < 128 ? "Add slides in Marquee" : m.detail;
  const mt::Size sizes[] = {{mt::SizeKind::kPercent, 60}, {mt::SizeKind::kFill, 1}};
  Rect parts[2];
  split(body, false, 0, sizes, 2, parts);
  wrap(c, parts[0], headline, mt::theme::kTextPrimary, Font::kSmall, 3);
  wrap(c, parts[1], detail, mt::theme::kAccent, Font::kTiny, 3);
}

}  // namespace

void draw(mt::Canvas& c, const Rect& area, const problems::Message& m, const Footer& f, uint32_t now_ms) {
  c.fillScreen(mt::theme::kBackground);
  if (m.loading) {
    loading(c, area, m.detail, now_ms);
    return;
  }
  if (m.empty_playlist) {
    emptyPlaylist(c, area, m, f);
    return;
  }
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
    char clock[12];
    clockText(f, clock, sizeof clock);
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
