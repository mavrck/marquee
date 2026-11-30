// What the display shows when it has nothing else to: Wi-Fi, the clock and the API.
#pragma once

#include <stdint.h>

#include "../templates/mt_types.h"

namespace status_screen {

enum class Api : uint8_t {
  kNoToken,   // no device token in secrets.toml
  kWaiting,   // for Wi-Fi
  kBusy,      // loading (see api_text)
  kInfo,      // fine, or nothing wrong with the device: no playlist, nothing to show
  kError,     // see api_text
};

struct State {
  bool wifi_configured = false;
  bool wifi_connected = false;
  char ip[16] = "";
  bool clock_set = false;
  Api api = Api::kWaiting;
  char api_text[128] = "";
};

void draw(mt::Canvas& canvas, const State& state);

}  // namespace status_screen
