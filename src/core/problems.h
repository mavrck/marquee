// What the status screen says: the one thing most worth knowing, as a headline and a line
// on what to do about it. Configuration problems first, then Wi-Fi, then the API, then the
// player's own state.
//
// Plain logic, no ESP32 calls: tested on a desktop computer (tests/host/status_test.cpp).
#pragma once

#include <stdint.h>

#include "../player/player.h"
#include "api_health.h"

namespace problems {

enum class Level : uint8_t {
  kOk,     // playing
  kInfo,   // nothing wrong with the device: no playlist, nothing to show
  kBusy,   // working on it: joining Wi-Fi, loading
  kError,  // something to fix, or wait out
};

enum class Wifi : uint8_t {
  kNotConfigured,
  kJoining,          // no answer yet from the first attempt
  kConnected,
  kNotFound,         // the network isn't in range (or the name is wrong)
  kPasswordRefused,  // the network turned the password down
  kLost,             // it was connected, then dropped
  kFailed,           // some other reason (see wifi_reason)
};

// The ESP32's disconnect reason (wifi_err_reason_t) as one of the above.
Wifi wifiFor(uint8_t reason, bool was_connected);

// How long after a start connecting and loading show as a loading screen, not as problems.
constexpr uint32_t kStartingS = 30;

struct Snapshot {
  uint32_t now_ms = 0;
  bool starting = false;          // the board started less than kStartingS ago
  Wifi wifi = Wifi::kJoining;
  uint8_t wifi_reason = 0;
  uint32_t wifi_retry_in_s = 0;
  const char* ssid = "";
  bool has_token = false;
  bool has_server = false;        // api_url set in secrets.toml
  const char* server = "";        // the API's host name
  api_health::Health api;
  player::Summary player;
};

struct Message {
  Level level = Level::kBusy;
  bool loading = false;           // show the loading screen, with detail as its stage
  bool empty_playlist = false;    // show the empty-playlist screen (the logo beside the message)
  char headline[48] = "";
  char detail[160] = "";
};

// While starting, only what waiting won't fix (missing settings, a refused token) or a real
// answer (no playlist, nothing to show); otherwise loading.
Message describe(const Snapshot& s);

// Whether to put a small warning mark over content that's still playing: Wi-Fi or the
// API has been failing long enough that what's on screen may be out of date.
bool contentMayBeStale(const Snapshot& s, uint32_t wifi_down_ms);

// "https://marquee.example.com/api" -> "marquee.example.com"
void hostOf(const char* url, char* out, unsigned size);

}  // namespace problems
