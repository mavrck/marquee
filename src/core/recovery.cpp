#include "recovery.h"

namespace recovery {

Decision Policy::decide(const Inputs& in) {
  Decision d;
  const uint32_t now = in.now_ms;

  // Memory first: running out fails in ways nothing else here can fix.
  if (in.free_internal < kLowMemoryBytes) {
    if (!low_) {
      low_ = true;
      low_since_ms_ = now;
    } else if (now - low_since_ms_ >= kLowMemoryMs) {
      d.action = Action::kRestart;
      d.reason = "low memory";
      return d;
    }
  } else {
    low_ = false;
  }

  uint32_t down = 0, reset_every = 0, restart_after = 0;
  const char* reset_reason = "";
  const char* restart_reason = "";
  if (in.wifi_configured && !in.wifi_connected) {
    down = now - in.wifi_down_since_ms;
    reset_every = kWifiResetMs;
    restart_after = kWifiRestartMs;
    reset_reason = "no Wi-Fi for 5 minutes";
    restart_reason = "no Wi-Fi for 30 minutes";
  } else if (in.wifi_connected && in.server_unreachable) {
    down = now - in.server_unreachable_since_ms;
    reset_every = kServerResetMs;
    restart_after = kServerRestartMs;
    reset_reason = "no answer from the server for 10 minutes";
    restart_reason = "no answer from the server for an hour";
  } else {
    reset_ = false;  // all well: the next outage starts afresh
    return d;
  }

  if (down >= restart_after) {
    d.action = Action::kRestart;
    d.reason = restart_reason;
  } else if (down >= reset_every && (!reset_ || now - reset_ms_ >= reset_every)) {
    reset_ = true;
    reset_ms_ = now;
    d.action = Action::kResetWifi;
    d.reason = reset_reason;
  }
  return d;
}

}  // namespace recovery
