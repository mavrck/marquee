// Wi-Fi, the clock, and HTTPS memory.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <time.h>

namespace net {

// Starts Wi-Fi and NTP (with the fallback time zone), and moves HTTPS's buffers to PSRAM.
void begin();

// Reconnects Wi-Fi when it drops. Call often from the network task.
void maintain();

bool configured();     // Wi-Fi name set in secrets.toml
bool connected();
void localIp(char* out, size_t size);

// True once the clock has been set, by NTP or from an HTTP Date header.
bool clockSet();

// Sets the clock from an HTTP Date header ("Sun, 29 Nov 2026 19:38:41 GMT"), if NTP
// hasn't set it yet. The API sends one with every response.
void clockFromHttpDate(const char* date);

// Sets the time zone (a POSIX TZ string, such as the screen's timezone_posix).
void setTimeZone(const char* posix);

}  // namespace net
