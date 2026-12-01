#include "net.h"

#include <WiFi.h>
#include <esp_heap_caps.h>
#include <mbedtls/platform.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>

#include "../generated/config.h"
#include "../generated/secrets.h"

namespace net {
namespace {

constexpr time_t kSaneTime = 1700000000;  // after 2023: the clock has been set
uint32_t lastAttempt = 0;
uint8_t attempts = 0;            // since Wi-Fi was last up

// Set by the Wi-Fi event handler (another task), read by the network task.
volatile bool up = false;
volatile bool everUp = false;    // since the last reset: was this drop from a connection?
volatile uint8_t lastReason = 0;
volatile uint32_t downSince = 0;

uint32_t retryGapMs() {
  const uint8_t n = attempts > 0 ? attempts - 1 : 0;
  return n >= 3 ? 60000 : 10000u << n;  // 10, 20, 40, then 60 s
}

void onWifiEvent(arduino_event_id_t event, arduino_event_info_t info) {
  if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
    up = true;
    everUp = true;
    lastReason = 0;
    attempts = 0;
  } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    lastReason = info.wifi_sta_disconnected.reason;
    if (up) {
      up = false;
      downSince = millis();
      Serial.printf("[net] Wi-Fi dropped (reason %u)\n", lastReason);
    }
  }
}

// HTTPS (mbedTLS) wants about 40 KB of buffers, more than internal RAM has free in one
// piece once the panels and Wi-Fi are running. Put them in PSRAM instead.
void* tlsCalloc(size_t n, size_t size) {
  void* p = heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}
void tlsFree(void* p) { heap_caps_free(p); }

void connect() {
  WiFi.disconnect();
  WiFi.begin(secrets::kWifiSsid, secrets::kWifiPassword);
  lastAttempt = millis();
  if (attempts < 255) attempts++;
}

// Days from a civil date (Howard Hinnant's algorithm).
long daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const long era = (y >= 0 ? y : y - 399) / 400;
  const long yoe = y - era * 400;
  const long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

}  // namespace

void begin() {
  mbedtls_platform_set_calloc_free(tlsCalloc, tlsFree);
  WiFi.onEvent(onWifiEvent);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);  // maintain() reconnects, with growing gaps
  downSince = millis();
  if (configured()) connect();
  configTzTime(cfg::kFallbackTz, cfg::kNtp1, cfg::kNtp2, cfg::kNtp3);
}

void maintain() {
  if (configured() && !connected() && millis() - lastAttempt > retryGapMs()) {
    Serial.printf("[net] Wi-Fi reconnecting (try %u)\n", attempts + 1);
    connect();
  }
}

WifiStatus wifiStatus() {
  WifiStatus s;
  s.reason = lastReason;
  s.down_since_ms = downSince;
  if (!configured()) {
    s.state = problems::Wifi::kNotConfigured;
  } else if (connected()) {
    s.state = problems::Wifi::kConnected;
    s.rssi = static_cast<int8_t>(WiFi.RSSI());
  } else if (s.reason == 0) {
    s.state = problems::Wifi::kJoining;
  } else {
    s.state = problems::wifiFor(s.reason, everUp);
    const uint32_t since = millis() - lastAttempt;
    const uint32_t gap = retryGapMs();
    s.retry_in_s = since < gap ? (gap - since + 999) / 1000 : 0;
  }
  return s;
}

void resetWifi() {
  Serial.println("[net] resetting Wi-Fi");
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  delay(500);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  attempts = 0;
  if (configured()) connect();
}

bool configured() { return secrets::kWifiSsid[0] != '\0'; }

bool connected() { return WiFi.status() == WL_CONNECTED; }

void localIp(char* out, size_t size) { snprintf(out, size, "%s", WiFi.localIP().toString().c_str()); }

bool clockSet() { return time(nullptr) > kSaneTime; }

void clockFromHttpDate(const char* date) {
  if (date == nullptr || clockSet()) return;
  int d, y, h, mi, s;
  char mon[4];
  const char* comma = strchr(date, ',');
  if (sscanf(comma ? comma + 1 : date, " %d %3s %d %d:%d:%d", &d, mon, &y, &h, &mi, &s) != 6) return;
  static const char* kMonths = "JanFebMarAprMayJunJulAugSepOctNovDec";
  const char* found = strstr(kMonths, mon);
  if (found == nullptr) return;
  const int m = (found - kMonths) / 3 + 1;
  timeval tv = {(time_t)(daysFromCivil(y, m, d) * 86400L + h * 3600L + mi * 60L + s), 0};
  settimeofday(&tv, nullptr);
  Serial.printf("[net] clock set from the API's Date header: %s\n", date);
}

void setTimeZone(const char* posix) {
  if (posix == nullptr || posix[0] == '\0') return;
  const char* current = getenv("TZ");
  if (current && strcmp(current, posix) == 0) return;  // setenv() leaks the old value
  setenv("TZ", posix, 1);
  tzset();
}

}  // namespace net
