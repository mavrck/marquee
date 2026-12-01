#include "setup_screen.h"

#include <stdio.h>

#include "../templates/mt_components.h"

namespace setup_screen {
namespace {

using mt::Rect;

constexpr int16_t kLine = 9;
constexpr uint8_t kBars = 5;

void label(mt::Canvas& c, const Rect& r, const char* text, uint16_t color,
           mt::TextLabelAlign align = mt::TextLabelAlign::kLeft) {
  mt::TextLabelProps p;
  p.text = text;
  p.color = color;
  p.align = align;
  mt::draw_text_label(c, r, p, mt::Frame());
}

// Scrolls if it's too long.
void value(mt::Canvas& c, const Rect& r, const char* text, uint16_t color, uint32_t now_ms) {
  mt::TextScrollProps p;
  p.text = text;
  p.color = color;
  p.font = mt::Font::kTiny;
  p.mode = mt::TextScrollMode::kOverflow;
  p.align = mt::TextScrollAlign::kLeft;
  mt::Frame frame;
  frame.elapsed_ms = now_ms;
  mt::draw_text_scroll(c, r, p, frame);
}

uint16_t signalColor(uint8_t bars) {
  if (bars >= 4) return mt::theme::kStatusUp;
  if (bars == 3) return mt::theme::kLevelWarning;
  return mt::theme::kStatusDown;
}

// Five bars, the lit ones in the signal's color, its name and dBm underneath.
void meter(mt::Canvas& c, const Rect& r, const Info& i, uint8_t bars) {
  const int16_t width = r.w >= 56 ? 8 : 5, gap = r.w >= 56 ? 3 : 2;
  const int16_t total = kBars * width + (kBars - 1) * gap, tallest = 36;
  const int16_t x = r.x + (r.w - total) / 2, bottom = r.y + 2 + tallest;
  for (uint8_t b = 0; b < kBars; b++) {
    const int16_t h = tallest * (b + 1) / kBars;
    c.fillRect(x + b * (width + gap), bottom - h, width, h, b < bars ? signalColor(bars) : mt::theme::kTrack);
  }
  char dbm[16] = "";
  if (i.wifi_connected) snprintf(dbm, sizeof dbm, "%d dBm", i.rssi);
  const Rect name{r.x, static_cast<int16_t>(bottom + 4), r.w, kLine};
  label(c, name, signalName(bars), bars ? signalColor(bars) : mt::theme::kTextMuted, mt::TextLabelAlign::kCenter);
  label(c, Rect{r.x, static_cast<int16_t>(name.y + kLine), r.w, kLine}, dbm, mt::theme::kTextMuted, mt::TextLabelAlign::kCenter);
}

}  // namespace

uint8_t signalBars(int8_t rssi) {
  if (rssi >= -55) return 5;
  if (rssi >= -65) return 4;
  if (rssi >= -72) return 3;
  if (rssi >= -80) return 2;
  return 1;
}

const char* signalName(uint8_t bars) {
  static const char* kNames[] = {"No signal", "Poor", "Weak", "Fair", "Good", "Excellent"};
  return kNames[bars <= kBars ? bars : kBars];
}

void draw(mt::Canvas& c, const Rect& area, const Info& i) {
  c.fillScreen(mt::theme::kBackground);
  const bool names = area.w >= 256, side = area.w >= 128;
  const uint8_t bars = i.wifi_connected ? signalBars(i.rssi) : 0;
  Rect body = area;
  if (side) {
    const int16_t w = area.w >= 192 ? 64 : 54;
    body.w -= w;
    meter(c, Rect{static_cast<int16_t>(area.x + body.w), area.y, w, area.h}, i, bars);
  }

  int16_t y = body.y;
  auto row = [&](const char* name, const char* text, uint16_t color) {
    const int16_t x = body.x + 1 + (names ? 54 : 0);
    if (names) label(c, Rect{static_cast<int16_t>(body.x + 1), y, 54, kLine}, name, mt::theme::kTextMuted);
    value(c, Rect{x, y, static_cast<int16_t>(body.x + body.w - x - 2), kLine}, text, color, i.now_ms);
    y += kLine;
  };

  label(c, Rect{static_cast<int16_t>(body.x + 1), y, body.w, kLine}, "SETUP", mt::theme::kAccent);
  char text[96];
  snprintf(text, sizeof text, "v%s", i.version);
  if (side) label(c, Rect{body.x, y, static_cast<int16_t>(body.w - 3), kLine}, text, mt::theme::kTextMuted, mt::TextLabelAlign::kRight);
  y += kLine;

  row("Wi-Fi", i.ssid[0] ? i.ssid : "not set up", mt::theme::kTextPrimary);
  if (i.wifi_connected) row("IP", i.ip, mt::theme::kTextPrimary);
  else row("IP", i.wifi_problem, mt::theme::kStatusDown);
  if (!side) {
    if (i.wifi_connected) snprintf(text, sizeof text, "%s %d", signalName(bars), i.rssi);
    else snprintf(text, sizeof text, "%s", signalName(bars));
    row("", text, signalColor(bars));
  }
  if (i.server_state == Server::kFailing) snprintf(text, sizeof text, "%s: %s", i.server, i.server_error);
  else snprintf(text, sizeof text, "%s", i.server[0] ? i.server : "not set up");
  row("Server", text, i.server_state == Server::kOk ? mt::theme::kStatusUp
                      : i.server_state == Server::kFailing || !i.server[0] ? mt::theme::kStatusDown
                                                                           : mt::theme::kLevelWarning);
  row("Playing", i.playing, mt::theme::kTextPrimary);
  snprintf(text, sizeof text, "Up %luh%02lum, %lu KB free", static_cast<unsigned long>(i.uptime_s / 3600),
           static_cast<unsigned long>(i.uptime_s / 60 % 60), static_cast<unsigned long>(i.free_internal / 1024));
  if (side) row("Status", text, mt::theme::kTextPrimary);
  row("Exit", names ? "Tap UP or DOWN" : body.w >= 128 ? "Tap UP or DOWN: exit" : "Tap: exit", mt::theme::kAccent);
}

}  // namespace setup_screen
