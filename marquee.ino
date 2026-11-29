// Marquee: shows what the Marquee API says to, on chained 64 x 64 HUB75 panels.
// Board: Adafruit Matrix Portal S3 (Arduino core esp32 3.3.x)
// Libraries: ESP32 HUB75 LED MATRIX PANEL DMA Display, Adafruit GFX Library, ArduinoJson 7
//
// Settings are in marquee.config.toml, Wi-Fi and the device token in secrets.toml.
// Build and upload with ./build.sh (see README.md).
//
// Two tasks:
//   - core 1 (loop): draws. Never waits on the network.
//   - core 0 (networkTask): Wi-Fi, the clock and API requests. Hands results to the
//     drawing side under a lock.
//
// So far this is the skeleton: it shows a status screen (Wi-Fi, time, whether the API
// knows this device). The playlist player comes next.

#include "src/core/api.h"
#include "src/core/display.h"
#include "src/core/net.h"
#include "src/core/status_screen.h"
#include "src/generated/config.h"
#include "src/version.h"

namespace {

constexpr uint32_t kCheckEveryMs = 60000;   // ask the API who this device is
constexpr uint32_t kRetryAfterErrorMs = 15000;
constexpr uint32_t kRedrawMs = 250;
constexpr uint32_t kSerialStatusMs = 30000;

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
status_screen::State shared;  // written by the network task, read by loop(), under lock

void publish(const status_screen::State& s) {
  taskENTER_CRITICAL(&lock);
  shared = s;
  taskEXIT_CRITICAL(&lock);
}

status_screen::State snapshot() {
  taskENTER_CRITICAL(&lock);
  status_screen::State s = shared;
  taskEXIT_CRITICAL(&lock);
  return s;
}

// Asks the API for this device's screen: proves Wi-Fi, HTTPS and the token work.
void checkApi(status_screen::State& s) {
  JsonDocument doc = api::newDocument();
  api::Result r = api::get("/api/v1/screen", doc);
  if (r.ok()) {
    s.api = status_screen::Api::kOk;
    snprintf(s.screen_name, sizeof s.screen_name, "%s (%dx%d)",
             doc["data"]["attributes"]["name"] | "?", doc["data"]["attributes"]["width_px"] | 0,
             doc["data"]["attributes"]["height_px"] | 0);
    Serial.printf("[api] screen %s\n", s.screen_name);
  } else {
    s.api = status_screen::Api::kError;
    if (r.status == 401) {
      snprintf(s.api_error, sizeof s.api_error, "token refused (401)");
    } else {
      snprintf(s.api_error, sizeof s.api_error, "%s", r.error);
    }
    Serial.printf("[api] /api/v1/screen failed: %s\n", r.error);
  }
}

void networkTask(void*) {
  status_screen::State s;
  uint32_t lastCheck = 0;
  bool checkedOnce = false;
  for (;;) {
    net::maintain();
    s.wifi_configured = net::configured();
    s.wifi_connected = net::connected();
    if (s.wifi_connected) net::localIp(s.ip, sizeof s.ip);
    s.clock_set = net::clockSet();

    if (!api::hasToken()) {
      s.api = status_screen::Api::kNoToken;
    } else if (!s.wifi_connected) {
      s.api = status_screen::Api::kWaiting;
      checkedOnce = false;
    } else {
      const uint32_t wait = s.api == status_screen::Api::kOk ? kCheckEveryMs : kRetryAfterErrorMs;
      if (!checkedOnce || millis() - lastCheck > wait) {
        if (!checkedOnce) {
          s.api = status_screen::Api::kChecking;
          publish(s);
        }
        checkApi(s);
        lastCheck = millis();
        checkedOnce = true;
      }
    }
    publish(s);
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.printf("\nMarquee %s, %dx%d, API %s\n", kFirmwareVersion, cfg::kWidth, cfg::kHeight, cfg::kApiBaseUrl);

  if (!display::begin()) {
    Serial.println("Display init failed (not enough memory?)");
    while (true) delay(1000);
  }
  status_screen::draw(display::canvas(), snapshot());
  display::present();

  net::begin();
  // HTTPS needs a generous stack. Core 0, so drawing on core 1 is never held up.
  xTaskCreatePinnedToCore(networkTask, "network", 16384, nullptr, 1, nullptr, 0);

  Serial.printf("Free: %lu internal, %lu PSRAM\n", (unsigned long)ESP.getFreeHeap(),
                (unsigned long)ESP.getFreePsram());
}

void loop() {
  static uint32_t lastDraw = 0, lastSerial = 0;
  const uint32_t now = millis();

  if (now - lastDraw >= kRedrawMs) {
    lastDraw = now;
    status_screen::draw(display::canvas(), snapshot());
    display::present();
  }

  if (now - lastSerial >= kSerialStatusMs) {
    lastSerial = now;
    status_screen::State s = snapshot();
    Serial.printf("[status] Wi-Fi %s | clock %s | API %d | free %lu internal (largest %lu), %lu PSRAM\n",
                  s.wifi_connected ? "up" : "down", s.clock_set ? "set" : "not set", (int)s.api,
                  (unsigned long)ESP.getFreeHeap(),
                  (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                  (unsigned long)ESP.getFreePsram());
  }

  delay(5);
}
