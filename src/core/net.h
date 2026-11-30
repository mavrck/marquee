// Wi-Fi, the clock, and HTTPS memory.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "problems.h"

namespace net {

// Starts Wi-Fi and NTP (with the fallback time zone), and moves HTTPS's buffers to PSRAM.
void begin();

// Reconnects Wi-Fi when it drops, waiting longer between tries (10, 20, 40, then every
// 60 s). Call often from the network task.
void maintain();

bool configured();     // Wi-Fi name set in secrets.toml
bool connected();
void localIp(char* out, size_t size);

struct WifiStatus {
  problems::Wifi state = problems::Wifi::kJoining;
  uint8_t reason = 0;           // the last disconnect's wifi_err_reason_t
  uint32_t down_since_ms = 0;   // when it was last connected (or started)
  uint32_t retry_in_s = 0;
  int8_t rssi = 0;              // signal strength while connected, dBm
};
WifiStatus wifiStatus();

// Turns the Wi-Fi radio off and on again, and reconnects (recovery after a long outage).
void resetWifi();

// True once the clock has been set, by NTP or from an HTTP Date header.
bool clockSet();

// Sets the clock from an HTTP Date header ("Sun, 29 Nov 2026 19:38:41 GMT"), if NTP
// hasn't set it yet. The API sends one with every response.
void clockFromHttpDate(const char* date);

// Sets the time zone (a POSIX TZ string, such as the screen's timezone_posix).
void setTimeZone(const char* posix);

}  // namespace net
