// What to do when things have been wrong for a long time: reset Wi-Fi, or as a last
// resort restart the board. Problems that fix themselves (a router reboot, the server
// waking up) are left alone; these only act on outages long enough to suggest something
// on the device is stuck.
//
//   - No Wi-Fi for 5 minutes: reset the Wi-Fi radio (again every 5 minutes); for 30
//     minutes: restart.
//   - Wi-Fi, but no answer from the server for 10 minutes: reset Wi-Fi (again every 10
//     minutes); for an hour: restart. (Server errors are answers: they don't count.)
//   - Internal memory under 12 KB free for a minute: restart before something fails.
//
// Plain logic, no ESP32 calls: tested on a desktop computer (tests/host/status_test.cpp).
#pragma once

#include <stdint.h>

namespace recovery {

constexpr uint32_t kMinute = 60000;
constexpr uint32_t kWifiResetMs = 5 * kMinute;
constexpr uint32_t kWifiRestartMs = 30 * kMinute;
constexpr uint32_t kServerResetMs = 10 * kMinute;
constexpr uint32_t kServerRestartMs = 60 * kMinute;
constexpr uint32_t kLowMemoryBytes = 12 * 1024;
constexpr uint32_t kLowMemoryMs = kMinute;

struct Inputs {
  uint32_t now_ms = 0;
  bool wifi_configured = false;
  bool wifi_connected = false;
  uint32_t wifi_down_since_ms = 0;      // when Wi-Fi was last up (or the board started)
  bool server_unreachable = false;      // the latest requests got no answer at all
  uint32_t server_unreachable_since_ms = 0;
  uint32_t free_internal = 0xFFFFFFFF;  // bytes
};

enum class Action : uint8_t { kNone, kResetWifi, kRestart };

struct Decision {
  Action action = Action::kNone;
  const char* reason = "";
};

class Policy {
 public:
  Decision decide(const Inputs& in);

 private:
  bool reset_ = false;          // a Wi-Fi reset has been done during this outage
  uint32_t reset_ms_ = 0;
  bool low_ = false;
  uint32_t low_since_ms_ = 0;
};

}  // namespace recovery
