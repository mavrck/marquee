// Marquee: shows what the Marquee API says to, on chained 64 x 64 HUB75 panels.
// Board: Adafruit Matrix Portal S3 (Arduino core esp32 3.3.x)
// Libraries: ESP32 HUB75 LED MATRIX PANEL DMA Display, Adafruit GFX Library, ArduinoJson 7
//
// Settings are in marquee.config.toml, Wi-Fi and the device token in secrets.toml.
// Build and upload with ./build.sh (see README.md).
//
// Two tasks:
//   - core 1 (loop): the player decides what's on screen and draws it; never waits on
//     the network. When it has nothing to show, the status screen is shown instead.
//   - core 0 (networkTask): Wi-Fi, the clock, and every API request (src/player/fetcher).

#include "src/core/api.h"
#include "src/core/display.h"
#include "src/core/net.h"
#include "src/core/status_screen.h"
#include "src/generated/config.h"
#include "src/player/fetcher.h"
#include "src/player/player.h"
#include "src/version.h"

namespace {

constexpr uint32_t kStatusRedrawMs = 250;
constexpr uint32_t kSerialStatusMs = 30000;

// Wi-Fi and clock state, written by the network task and read by loop(), under lock.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
status_screen::State shared;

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

void networkTask(void*) {
  status_screen::State s;
  for (;;) {
    net::maintain();
    s.wifi_configured = net::configured();
    s.wifi_connected = net::connected();
    if (s.wifi_connected) net::localIp(s.ip, sizeof s.ip);
    s.clock_set = net::clockSet();
    publish(s);
    if (s.wifi_connected && api::hasToken()) fetcher::service();
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

// The status screen, with the player's view of the API.
status_screen::State statusState() {
  status_screen::State s = snapshot();
  if (!api::hasToken()) {
    s.api = status_screen::Api::kNoToken;
  } else if (!s.wifi_connected) {
    s.api = status_screen::Api::kWaiting;
  } else {
    const player::Summary p = player::summary();
    snprintf(s.api_text, sizeof s.api_text, "%s", p.text);
    switch (p.state) {
      case player::State::kLoading: s.api = status_screen::Api::kBusy; break;
      case player::State::kError: s.api = status_screen::Api::kError; break;
      default: s.api = status_screen::Api::kInfo; break;
    }
  }
  return s;
}

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.printf("\nMarquee %s, %dx%d, API %s, templates %s\n", kFirmwareVersion, cfg::kWidth, cfg::kHeight,
                cfg::kApiBaseUrl, cfg::kTemplatesVersion);

  if (!display::begin()) {
    Serial.println("Display init failed (not enough memory?)");
    while (true) delay(1000);
  }
  status_screen::draw(display::canvas(), statusState());
  display::present();

  net::begin();
  player::begin();
  // HTTPS needs a generous stack. Core 0, so drawing on core 1 is never held up.
  xTaskCreatePinnedToCore(networkTask, "network", 16384, nullptr, 1, nullptr, 0);

  Serial.printf("Free: %lu internal, %lu PSRAM\n", (unsigned long)ESP.getFreeHeap(),
                (unsigned long)ESP.getFreePsram());
}

void loop() {
  static uint32_t lastStatus = 0, lastSerial = 0;
  const uint32_t now = millis();

  if (!player::tick() && now - lastStatus >= kStatusRedrawMs) {
    lastStatus = now;
    status_screen::draw(display::canvas(), statusState());
    display::present();
  }

  if (now - lastSerial >= kSerialStatusMs) {
    lastSerial = now;
    const status_screen::State s = statusState();
    const player::Summary p = player::summary();
    Serial.printf("[status] Wi-Fi %s | clock %s | %s | showing %s | free %lu internal (largest %lu), %lu PSRAM\n",
                  s.wifi_connected ? "up" : "down", s.clock_set ? "set" : "not set", p.text,
                  p.showing[0] ? p.showing : "-",
                  (unsigned long)ESP.getFreeHeap(),
                  (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                  (unsigned long)ESP.getFreePsram());
  }

  delay(1);
}
