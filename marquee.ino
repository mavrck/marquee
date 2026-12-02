// Marquee: shows what the Marquee API says to, on chained 64 x 64 HUB75 panels.
// Board: Adafruit Matrix Portal S3 (Arduino core esp32 3.3.x)
// Libraries: ESP32 HUB75 LED MATRIX PANEL DMA Display, Adafruit GFX Library, ArduinoJson 7
//
// Settings are in marquee.config.toml, Wi-Fi and the device token in secrets.toml.
// Build and upload with ./build.sh (see README.md).
//
// Two tasks, both under a watchdog (src/core/health):
//   - core 1 (loop): the player decides what's on screen and draws it; never waits on
//     the network. When it has nothing to show, the status screen says why.
//   - core 0 (networkTask): Wi-Fi, the clock, every API request (src/player/fetcher), and
//     recovery from long outages (src/core/recovery).

#include "src/assets/assets.h"
#include "src/core/api.h"
#include "src/core/buttons.h"
#include "src/core/display.h"
#include "src/core/health.h"
#include "src/core/net.h"
#include "src/core/problems.h"
#include "src/core/recovery.h"
#include "src/core/setup_screen.h"
#include "src/core/status_screen.h"
#include "src/generated/config.h"
#include "src/generated/secrets.h"
#include "src/player/fetcher.h"
#include "src/player/player.h"
#include "src/version.h"

namespace {

constexpr uint32_t kStatusRedrawMs = 250;
constexpr uint32_t kLoadingRedrawMs = 33;  // the loading screen moves
constexpr uint32_t kSetupRedrawMs = 50;
constexpr uint32_t kSerialStatusMs = 30000;
constexpr uint32_t kRecoveryCheckMs = 1000;

TaskHandle_t networkTaskHandle = nullptr;
char server[96] = "";
float refreshHz = 0;  // the panels', measured at the start

// What the network task knows about Wi-Fi and the clock, read by loop(), under lock.
struct NetState {
  net::WifiStatus wifi;
  char ip[16] = "";
  bool clock_set = false;
};
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
NetState shared;

void publish(const NetState& s) {
  taskENTER_CRITICAL(&lock);
  shared = s;
  taskEXIT_CRITICAL(&lock);
}

NetState netState() {
  taskENTER_CRITICAL(&lock);
  NetState s = shared;
  taskEXIT_CRITICAL(&lock);
  return s;
}

void networkTask(void*) {
  health::watchThisTask();
  recovery::Policy policy;
  uint32_t lastCheck = 0;
  for (;;) {
    health::feed();
    net::maintain();

    NetState s;
    s.wifi = net::wifiStatus();
    const bool connected = s.wifi.state == problems::Wifi::kConnected;
    if (connected) net::localIp(s.ip, sizeof s.ip);
    s.clock_set = net::clockSet();
    publish(s);

    const char* offline = !api::hasServer() ? "no server" : !api::hasToken() ? "no device token" : "no Wi-Fi";
    fetcher::service(connected && api::hasServer() && api::hasToken(), offline);

    if (millis() - lastCheck >= kRecoveryCheckMs) {
      lastCheck = millis();
      const api_health::Health api = fetcher::health();
      recovery::Inputs in;
      in.now_ms = millis();
      in.wifi_configured = net::configured();
      in.wifi_connected = connected;
      in.wifi_down_since_ms = s.wifi.down_since_ms;
      in.server_unreachable = api.unreachable();
      in.server_unreachable_since_ms = api.failing_since_ms;
      in.free_internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
      const recovery::Decision d = policy.decide(in);
      if (d.action == recovery::Action::kResetWifi) {
        Serial.printf("[recovery] %s: resetting Wi-Fi\n", d.reason);
        net::resetWifi();
      } else if (d.action == recovery::Action::kRestart) {
        health::restart(d.reason);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

problems::Snapshot snapshot(const NetState& n) {
  problems::Snapshot s;
  s.now_ms = millis();
  s.starting = health::uptimeS() < problems::kStartingS;
  s.wifi = n.wifi.state;
  s.wifi_reason = n.wifi.reason;
  s.wifi_retry_in_s = n.wifi.retry_in_s;
  s.ssid = secrets::kWifiSsid;
  s.has_token = api::hasToken();
  s.has_server = api::hasServer();
  s.server = server;
  s.api = fetcher::health();
  s.player = player::summary();
  return s;
}

void drawStatus(const NetState& n, const problems::Snapshot& snap) {
  status_screen::Footer f;
  f.wifi_connected = n.wifi.state == problems::Wifi::kConnected;
  snprintf(f.ip, sizeof f.ip, "%s", n.ip);
  f.rssi = n.wifi.rssi;
  f.clock_set = n.clock_set;
  f.clock_24h = snap.player.clock_24h;
  f.note = health::uptimeS() < 600 ? health::startNote() : "";  // for the first 10 minutes
  status_screen::draw(display::canvas(), display::area(), problems::describe(snap), f, snap.now_ms);
  display::present();
}

// ---- Setup mode: hold both buttons to enter, tap either to leave ----

bool inSetup = false;
uint8_t brightnessBefore = 0;

void enterSetup() {
  inSetup = true;
  brightnessBefore = display::brightness();
  if (brightnessBefore == 0) display::setBrightness(cfg::kBrightness);  // the schedule has the panels off
  Serial.println("[setup] on");
}

void leaveSetup() {
  inSetup = false;
  if (brightnessBefore == 0) display::setBrightness(0);
  player::resume();
  Serial.println("[setup] off");
}

void drawSetup(const NetState& n, const problems::Snapshot& snap) {
  setup_screen::Info i;
  const problems::Message m = problems::describe(snap);
  i.version = kFirmwareVersion;
  i.ssid = secrets::kWifiSsid;
  i.wifi_connected = n.wifi.state == problems::Wifi::kConnected;
  i.wifi_problem = m.headline;
  i.rssi = n.wifi.rssi;
  i.ip = n.ip;
  i.server = server;
  i.server_state = snap.api.failing() ? setup_screen::Server::kFailing
                   : snap.api.ever_ok ? setup_screen::Server::kOk
                                      : setup_screen::Server::kWaiting;
  char error[80];
  if (snap.api.last_status > 0) snprintf(error, sizeof error, "HTTP %d", snap.api.last_status);
  else snprintf(error, sizeof error, "%s", snap.api.last_error);
  i.server_error = error;
  i.playing = snap.player.text;
  i.uptime_s = health::uptimeS();
  i.free_internal = health::memory().free_internal;
  i.now_ms = snap.now_ms;
  setup_screen::draw(display::canvas(), display::area(), i);
  display::present();
}

void printStatus(const NetState& n, const problems::Snapshot& snap) {
  const health::Memory m = health::memory();
  const uint32_t up = health::uptimeS();
  const problems::Message msg = problems::describe(snap);
  char wifi[32];
  if (n.wifi.state == problems::Wifi::kConnected) snprintf(wifi, sizeof wifi, "up %d dBm", n.wifi.rssi);
  else snprintf(wifi, sizeof wifi, "down (reason %u)", n.wifi.reason);
  char api[48];
  if (snap.api.failing()) snprintf(api, sizeof api, "failing x%u, last %d", snap.api.failures_in_a_row, snap.api.last_status);
  else snprintf(api, sizeof api, "%s", snap.api.ever_ok ? "ok" : "not yet");
  Serial.printf(
      "[status] up %luh%02lum | Wi-Fi %s | clock %s | API %s | %s: %s | showing %s | logos %u | "
      "internal %lu free, min %lu, largest %lu | PSRAM %lu free, min %lu | stack left: loop %u, network %u | refresh %.1f Hz\n",
      (unsigned long)(up / 3600), (unsigned long)(up / 60 % 60), wifi, n.clock_set ? "set" : "not set", api,
      msg.headline, msg.detail, snap.player.showing[0] ? snap.player.showing : "-",
      (unsigned)assets::count(), (unsigned long)m.free_internal, (unsigned long)m.min_internal,
      (unsigned long)m.largest_internal, (unsigned long)m.free_psram, (unsigned long)m.min_psram,
      (unsigned)uxTaskGetStackHighWaterMark(nullptr), (unsigned)uxTaskGetStackHighWaterMark(networkTaskHandle),
      refreshHz);
}

}  // namespace

void setup() {
  health::watchMemory();  // first, so every allocation of ours counts
  Serial.begin(115200);
  Serial.printf("\nMarquee %s, %dx%d, API %s, templates %s\n", kFirmwareVersion, cfg::kWidth, cfg::kHeight,
                api::hasServer() ? secrets::kApiBaseUrl : "(none)", cfg::kTemplatesVersion);
  problems::hostOf(secrets::kApiBaseUrl, server, sizeof server);

  if (!display::begin()) {
    Serial.println("Display init failed (not enough memory?)");
    while (true) delay(1000);
  }
  health::begin();  // after the display: starting the panels can take a while
  drawStatus(netState(), snapshot(netState()));
  refreshHz = display::measureRefreshHz();
  Serial.printf("[display] refresh %.1f Hz, transition bit %d, panel clock %.1f MHz\n", refreshHz,
                display::colorTransitionBit(), 160.0 / cfg::kLcdDiv);

  net::begin();
  player::begin();
  buttons::begin();
  // HTTPS needs a generous stack. Core 0, so drawing on core 1 is never held up.
  xTaskCreatePinnedToCore(networkTask, "network", 16384, nullptr, 1, &networkTaskHandle, 0);

  Serial.printf("Free: %lu internal, %lu PSRAM\n", (unsigned long)ESP.getFreeHeap(),
                (unsigned long)ESP.getFreePsram());
}

void loop() {
  static uint32_t lastStatus = 0, lastSerial = 0;
  const uint32_t now = millis();
  health::feed();

  const NetState n = netState();
  const problems::Snapshot snap = snapshot(n);
  player::setWarning(problems::contentMayBeStale(snap, now - n.wifi.down_since_ms));

  const buttons::Event event = buttons::poll();
  if (inSetup) {
    if (event == buttons::Event::kUp || event == buttons::Event::kDown) leaveSetup();
  } else if (event == buttons::Event::kHeldBoth) {
    enterSetup();
  } else if (event != buttons::Event::kNone) {
    const bool up = event == buttons::Event::kUp;
    Serial.printf("[buttons] %s\n", up ? "UP: next" : "DOWN: previous");
    player::skip(up ? 1 : -1);
  }

  const uint32_t redrawMs = inSetup ? kSetupRedrawMs : snap.starting ? kLoadingRedrawMs : kStatusRedrawMs;
  if (inSetup) {
    player::pausedTick();
    if (now - lastStatus >= redrawMs) {
      lastStatus = now;
      drawSetup(n, snap);
    }
  } else if (!player::tick() && now - lastStatus >= redrawMs) {
    lastStatus = now;
    drawStatus(n, snap);
  }

  if (now - lastSerial >= kSerialStatusMs) {
    lastSerial = now;
    printStatus(n, snap);
  }

  delay(1);
}
