// The logic behind keeping the board running and saying what's wrong: API backoff
// (api_health), when to reset Wi-Fi or restart (recovery), what the status screen says
// (problems), and the status screen drawn at every display size.
//
// Usage: status_test   (tests/host/run.py builds and runs it)

#include <stdio.h>
#include <string.h>

#include <string>

#include <Arduino.h>

#include "../../src/core/api_health.h"
#include "../../src/core/problems.h"
#include "../../src/core/recovery.h"
#include "../../src/core/status_screen.h"
#include "mt_theme.h"

uint32_t g_millis = 0;
FakeSerial Serial;

static int failures = 0;
static int checks = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    checks++;                                                     \
    if (!(cond)) {                                                \
      printf("  FAIL line %d: %s\n", __LINE__, #cond);            \
      failures++;                                                 \
    }                                                             \
  } while (0)

using problems::Level;
using problems::Wifi;

static bool has(const char* text, const char* part) { return strstr(text, part) != nullptr; }

// ---- api_health ----

static void apiBacksOffAfterFailures() {
  api_health::Tracker t;
  t.record(200, "", 0, 1000);
  CHECK(!t.health().failing() && t.health().ever_ok);

  // One failure: no waiting (a blip). From the second, 5, 10, 20, 40, then 60 s.
  t.record(-1, "connection refused", 0, 2000);
  CHECK(t.health().failing() && t.health().unreachable() && !t.holdOff(2001));
  const uint32_t gaps[] = {5000, 10000, 20000, 40000, 60000, 60000};
  uint32_t now = 3000;
  for (uint32_t gap : gaps) {
    t.record(-1, "connection refused", 0, now);
    CHECK(t.holdOff(now + gap - 1) && !t.holdOff(now + gap));
    now += gap;
  }
  CHECK(t.health().failing_since_ms == 2000);
  CHECK(t.health().retryInS(now - 60000 + 500) == 60);

  // An answer ends it.
  t.record(304, "", 0, now);
  CHECK(!t.health().failing() && !t.holdOff(now));
}

static void apiWaitsAMinuteAfterARefusedToken() {
  api_health::Tracker t;
  t.record(401, "HTTP 401", 0, 0);
  CHECK(t.health().refused() && t.holdOff(59999) && !t.holdOff(60000));
  CHECK(t.health().stale(1));  // a refused token: what's on screen won't be updated
}

static void apiWaitsAsLongAsA429Says() {
  api_health::Tracker t;
  t.record(429, "HTTP 429", 30, 0);
  CHECK(t.holdOff(29999) && !t.holdOff(30000));
  t.record(429, "HTTP 429", 0, 40000);
  CHECK(t.holdOff(49999) && !t.holdOff(50000));  // no Retry-After: 10 s
}

static void itemAnswersAreNotOutages() {
  api_health::Tracker t;
  t.record(404, "HTTP 404", 0, 0);
  t.record(503, "HTTP 503", 0, 0);
  CHECK(!t.health().failing() && !t.holdOff(1));
  t.record(500, "HTTP 500", 0, 0);
  CHECK(t.health().failing() && !t.health().unreachable());
}

static void contentIsStaleAfterFiveMinutesOfFailures() {
  api_health::Tracker t;
  t.record(-1, "timeout", 0, 10000);
  CHECK(!t.health().stale(10000 + 299999));
  CHECK(t.health().stale(10000 + 300000));
}

// ---- recovery ----

static recovery::Inputs wifiDown(uint32_t since, uint32_t now) {
  recovery::Inputs in;
  in.now_ms = now;
  in.wifi_configured = true;
  in.wifi_connected = false;
  in.wifi_down_since_ms = since;
  return in;
}

static void wifiIsResetThenTheBoardRestarts() {
  using recovery::Action;
  recovery::Policy p;
  const uint32_t m = recovery::kMinute;
  CHECK(p.decide(wifiDown(0, 4 * m)).action == Action::kNone);
  CHECK(p.decide(wifiDown(0, 5 * m)).action == Action::kResetWifi);
  CHECK(p.decide(wifiDown(0, 6 * m)).action == Action::kNone);       // not again straight away
  CHECK(p.decide(wifiDown(0, 10 * m)).action == Action::kResetWifi);  // every 5 minutes
  const recovery::Decision last = p.decide(wifiDown(0, 30 * m));
  CHECK(last.action == Action::kRestart && std::string(last.reason) == "no Wi-Fi for 30 minutes");

  // Not set up: nothing to recover.
  recovery::Inputs none = wifiDown(0, 60 * m);
  none.wifi_configured = false;
  CHECK(recovery::Policy().decide(none).action == Action::kNone);
}

static void aSilentServerResetsWifiThenRestarts() {
  using recovery::Action;
  recovery::Policy p;
  const uint32_t m = recovery::kMinute;
  recovery::Inputs in;
  in.wifi_configured = in.wifi_connected = true;
  in.server_unreachable = true;
  in.server_unreachable_since_ms = 1000;
  in.now_ms = 1000 + 9 * m;
  CHECK(p.decide(in).action == Action::kNone);
  in.now_ms = 1000 + 10 * m;
  CHECK(p.decide(in).action == Action::kResetWifi);
  in.now_ms = 1000 + 60 * m;
  CHECK(p.decide(in).action == Action::kRestart);

  // It answers again (even with errors): all well.
  recovery::Policy q;
  in.server_unreachable = false;
  CHECK(q.decide(in).action == Action::kNone);
}

static void lowMemoryForAMinuteRestarts() {
  using recovery::Action;
  recovery::Policy p;
  recovery::Inputs in;
  in.free_internal = 8 * 1024;
  in.now_ms = 1000;
  CHECK(p.decide(in).action == Action::kNone);
  in.now_ms = 1000 + 59999;
  CHECK(p.decide(in).action == Action::kNone);
  in.free_internal = 40 * 1024;  // recovered for a moment: the minute starts again
  in.now_ms = 70000;
  CHECK(p.decide(in).action == Action::kNone);
  in.free_internal = 8 * 1024;
  in.now_ms = 80000;
  CHECK(p.decide(in).action == Action::kNone);
  in.now_ms = 140000;
  const recovery::Decision d = p.decide(in);
  CHECK(d.action == Action::kRestart && std::string(d.reason) == "low memory");
}

// ---- problems: what the status screen says ----

static problems::Snapshot connected() {
  problems::Snapshot s;
  s.wifi = Wifi::kConnected;
  s.ssid = "Office-5G";
  s.has_token = true;
  s.has_server = true;
  s.server = "marquee.example.com";
  return s;
}

static void wifiReasonsAreNamed() {
  CHECK(problems::wifiFor(201, false) == Wifi::kNotFound);
  CHECK(problems::wifiFor(201, true) == Wifi::kNotFound);
  CHECK(problems::wifiFor(15, false) == Wifi::kPasswordRefused);
  CHECK(problems::wifiFor(202, false) == Wifi::kPasswordRefused);
  CHECK(problems::wifiFor(15, true) == Wifi::kLost);
  CHECK(problems::wifiFor(200, true) == Wifi::kLost);
  CHECK(problems::wifiFor(205, false) == Wifi::kFailed);
}

static void setupProblemsComeFirst() {
  problems::Snapshot s = connected();
  s.wifi = Wifi::kNotConfigured;
  s.has_token = false;
  problems::Message m = problems::describe(s);
  CHECK(m.level == Level::kError && std::string(m.headline) == "Wi-Fi not set up");
  CHECK(has(m.detail, "secrets.toml"));
  s.wifi = Wifi::kNotFound;
  m = problems::describe(s);
  CHECK(std::string(m.headline) == "No device token");
  s.has_server = false;
  m = problems::describe(s);
  CHECK(std::string(m.headline) == "No server set up" && has(m.detail, "api_url"));
}

static void wifiProblemsSayWhatHappened() {
  problems::Snapshot s = connected();
  s.wifi = Wifi::kJoining;
  problems::Message m = problems::describe(s);
  CHECK(m.level == Level::kBusy && std::string(m.headline) == "Joining Wi-Fi" && has(m.detail, "Office-5G"));

  s.wifi = Wifi::kPasswordRefused;
  s.wifi_retry_in_s = 40;
  m = problems::describe(s);
  CHECK(std::string(m.headline) == "Wi-Fi password refused");
  CHECK(std::string(m.detail) == "Office-5G turned down the password in secrets.toml. Trying again in 40 s.");

  s.wifi = Wifi::kNotFound;
  s.wifi_retry_in_s = 0;
  m = problems::describe(s);
  CHECK(std::string(m.headline) == "Wi-Fi not found" && has(m.detail, "Can't see Office-5G") && has(m.detail, "Trying again."));

  s.wifi = Wifi::kLost;
  CHECK(std::string(problems::describe(s).headline) == "Wi-Fi lost");
  s.wifi = Wifi::kFailed;
  s.wifi_reason = 205;
  CHECK(has(problems::describe(s).detail, "reason 205"));
}

static void apiProblemsComeBeforeThePlayer() {
  problems::Snapshot s = connected();
  s.player.state = player::State::kNothingToShow;
  api_health::Tracker t;
  t.record(401, "HTTP 401", 0, 0);
  s.api = t.health();
  problems::Message m = problems::describe(s);
  CHECK(m.level == Level::kError && std::string(m.headline) == "Token refused" && has(m.detail, "new one"));

  api_health::Tracker u;
  u.record(-1, "connection refused", 0, 0);
  u.record(-1, "connection refused", 0, 0);
  s.api = u.health();
  s.now_ms = 1000;
  m = problems::describe(s);
  CHECK(std::string(m.headline) == "Can't reach the server");
  CHECK(std::string(m.detail) == "marquee.example.com: connection refused. Trying again in 4 s.");

  t.record(429, "HTTP 429", 20, 0);
  s.api = t.health();
  CHECK(problems::describe(s).level == Level::kBusy);
  t.record(502, "HTTP 502", 0, 0);
  s.api = t.health();
  CHECK(has(problems::describe(s).detail, "answered HTTP 502"));
}

static void thePlayersStateWhenAllIsWell() {
  problems::Snapshot s = connected();
  s.player.state = player::State::kLoading;
  CHECK(std::string(problems::describe(s).headline) == "Loading playlist");
  s.player.state = player::State::kNoPlaylist;
  snprintf(s.player.text, sizeof s.player.text, "no playlist: This screen has no playlist yet.");
  problems::Message m = problems::describe(s);
  CHECK(m.level == Level::kInfo && std::string(m.detail) == "This screen has no playlist yet.");
  s.player.state = player::State::kNothingToShow;
  snprintf(s.player.text, sizeof s.player.text, "Everyday: nothing to show");
  CHECK(std::string(problems::describe(s).headline) == "Nothing to show");
}

static void theWarningMarkWaitsForALongOutage() {
  problems::Snapshot s = connected();
  CHECK(!problems::contentMayBeStale(s, 0));
  s.wifi = Wifi::kLost;
  CHECK(!problems::contentMayBeStale(s, 299999));
  CHECK(problems::contentMayBeStale(s, 300000));
  s.wifi = Wifi::kConnected;
  api_health::Tracker t;
  t.record(401, "HTTP 401", 0, 0);
  s.api = t.health();
  CHECK(problems::contentMayBeStale(s, 0));
}

static void hostNames() {
  char host[64];
  problems::hostOf("https://marquee-production-douhty.laravel.cloud", host, sizeof host);
  CHECK(std::string(host) == "marquee-production-douhty.laravel.cloud");
  problems::hostOf("http://192.168.1.5:8080/api", host, sizeof host);
  CHECK(std::string(host) == "192.168.1.5");
}

// ---- The status screen ----

// How many pixels of a color are lit, and whether anything is lit outside the area.
static int count(GFXcanvas16& c, uint16_t color) {
  int n = 0;
  for (int y = 0; y < c.height(); y++)
    for (int x = 0; x < c.width(); x++) n += c.lit(x, y) && c.getBuffer()[y * c.width() + x] == color;
  return n;
}

static void theStatusScreenFitsEveryDisplay() {
  const int sizes[][2] = {{64, 64}, {128, 64}, {192, 64}, {256, 64}, {128, 128}};
  problems::Snapshot s = connected();
  s.wifi = Wifi::kPasswordRefused;
  s.wifi_retry_in_s = 40;
  const problems::Message m = problems::describe(s);
  status_screen::Footer f;
  f.note = "restarted: no Wi-Fi for 30 minutes";
  for (const auto& size : sizes) {
    GFXcanvas16 canvas(size[0], size[1]);
    status_screen::draw(canvas, mt::Rect{0, 0, (int16_t)size[0], (int16_t)size[1]}, m, f);
    const int headline = count(canvas, mt::theme::kStatusDown);
    const int detail = count(canvas, mt::theme::kTextSecondary);
    if (headline < 40 || detail < 40) printf("  at %d x %d: headline %d px, detail %d px\n", size[0], size[1], headline, detail);
    CHECK(headline >= 40 && detail >= 40);
    // The restart note shows on wide displays, in the footer.
    CHECK((count(canvas, mt::theme::kLevelWarning) > 0) == (size[0] >= 128));
  }
}

int main() {
  apiBacksOffAfterFailures();
  apiWaitsAMinuteAfterARefusedToken();
  apiWaitsAsLongAsA429Says();
  itemAnswersAreNotOutages();
  contentIsStaleAfterFiveMinutesOfFailures();
  wifiIsResetThenTheBoardRestarts();
  aSilentServerResetsWifiThenRestarts();
  lowMemoryForAMinuteRestarts();
  wifiReasonsAreNamed();
  setupProblemsComeFirst();
  wifiProblemsSayWhatHappened();
  apiProblemsComeBeforeThePlayer();
  thePlayersStateWhenAllIsWell();
  theWarningMarkWaitsForALongOutage();
  hostNames();
  theStatusScreenFitsEveryDisplay();
  printf("%d of %d status and recovery checks passed\n", checks - failures, checks);
  return failures ? 1 : 0;
}
