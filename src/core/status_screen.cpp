#include "status_screen.h"

#include <stdio.h>
#include <time.h>

#include "../generated/config.h"
#include "../generated/secrets.h"
#include "../templates/mt_theme.h"
#include "../version.h"

namespace status_screen {
namespace {

constexpr int kLine = 10;  // the built-in font is 8 px tall; 2 px between lines

void line(mt::Canvas& c, int row, const char* label, const char* value, uint16_t color) {
  const int y = 3 + row * kLine;
  c.setCursor(2, y);
  c.setTextColor(mt::theme::kTextMuted);
  c.print(label);
  c.setTextColor(color);
  c.print(value);
}

}  // namespace

void draw(mt::Canvas& c, const State& s) {
  c.fillScreen(mt::theme::kBackground);
  c.setFont(mt::font(mt::Font::kTiny));
  c.setTextSize(1);
  c.setTextWrap(false);

  char text[96];
  snprintf(text, sizeof text, "MARQUEE %s", kFirmwareVersion);
  line(c, 0, "", text, mt::theme::kAccent);

  if (!s.wifi_configured) {
    line(c, 1, "Wi-Fi ", "not set up (secrets.toml)", mt::theme::kStatusDown);
  } else if (!s.wifi_connected) {
    snprintf(text, sizeof text, "joining %s...", secrets::kWifiSsid);
    line(c, 1, "Wi-Fi ", text, mt::theme::kTextPrimary);
  } else {
    line(c, 1, "Wi-Fi ", s.ip, mt::theme::kStatusUp);
  }

  if (s.clock_set) {
    time_t now = time(nullptr);
    tm local;
    localtime_r(&now, &local);
    strftime(text, sizeof text, "%H:%M:%S", &local);
    line(c, 2, "Time  ", text, mt::theme::kTextPrimary);
  } else {
    line(c, 2, "Time  ", "waiting", mt::theme::kTextMuted);
  }

  switch (s.api) {
    case Api::kNoToken:
      line(c, 3, "API   ", "no token (secrets.toml)", mt::theme::kStatusDown);
      break;
    case Api::kWaiting:
      line(c, 3, "API   ", "waiting for Wi-Fi", mt::theme::kTextMuted);
      break;
    case Api::kChecking:
      line(c, 3, "API   ", "connecting...", mt::theme::kTextPrimary);
      break;
    case Api::kOk:
      line(c, 3, "API   ", s.screen_name, mt::theme::kStatusUp);
      break;
    case Api::kError:
      line(c, 3, "API   ", s.api_error, mt::theme::kStatusDown);
      break;
  }

  snprintf(text, sizeof text, "%dx%d  templates %s", cfg::kWidth, cfg::kHeight, cfg::kTemplatesVersion);
  line(c, 5, "", text, mt::theme::kTextMuted);
}

}  // namespace status_screen
