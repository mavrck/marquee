// What the display shows when it has nothing else to: Wi-Fi, the clock and the API.
#pragma once

#include <stdint.h>

#include "../templates/mt_types.h"

namespace status_screen {

enum class Api : uint8_t { kNoToken, kWaiting, kChecking, kOk, kError };

struct State {
  bool wifi_configured = false;
  bool wifi_connected = false;
  char ip[16] = "";
  bool clock_set = false;
  Api api = Api::kWaiting;
  char screen_name[32] = "";   // when the API answered
  char api_error[64] = "";     // when it didn't
};

void draw(mt::Canvas& canvas, const State& state);

}  // namespace status_screen
