// The logic behind keeping the board running and saying what's wrong: API backoff
// (api_health), when to reset Wi-Fi or restart (recovery), what the status screen says
// (problems), and the status screen drawn at every display size.
//
// Usage: status_test   (tests/host/run.py builds and runs it)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include <Arduino.h>

#include "../../src/core/api_health.h"
#include "../../src/core/bit_weights.h"
#include "../../src/core/buttons.h"
#include "../../src/core/problems.h"
#include "../../src/core/recovery.h"
#include "../../src/core/setup_screen.h"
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
  s.player.state = player::State::kEmptyPlaylist;
  snprintf(s.player.text, sizeof s.player.text, "Everyday");
  m = problems::describe(s);
  CHECK(m.level == Level::kInfo && m.empty_playlist);
  CHECK(std::string(m.headline) == "This playlist is currently empty.");
  CHECK(std::string(m.detail) == "Add one or more slides in Marquee.");
  s.starting = true;
  CHECK(!problems::describe(s).loading);
  s.starting = false;
  s.player.state = player::State::kNothingToShow;
  snprintf(s.player.text, sizeof s.player.text, "Everyday: nothing to show");
  CHECK(std::string(problems::describe(s).headline) == "Nothing to show");
}

static void startingUpShowsLoadingNotProblems() {
  problems::Snapshot s = connected();
  s.starting = true;
  for (Wifi w : {Wifi::kJoining, Wifi::kNotFound, Wifi::kPasswordRefused, Wifi::kLost, Wifi::kFailed}) {
    s.wifi = w;
    const problems::Message m = problems::describe(s);
    CHECK(m.loading && m.level == Level::kBusy && std::string(m.detail) == "Connecting to Wi-Fi");
  }
  s.wifi = Wifi::kConnected;
  api_health::Tracker t;
  t.record(-1, "connection refused", 0, 0);
  s.api = t.health();
  s.player.state = player::State::kError;
  CHECK(problems::describe(s).loading);  // the server hasn't answered yet
  s.api = api_health::Health();
  CHECK(problems::describe(s).loading);  // the request made before Wi-Fi was up
  CHECK(std::string(problems::describe(s).detail) == "Connecting to server");
  t.record(200, "", 0, 100);
  s.api = t.health();
  s.player.state = player::State::kLoading;
  CHECK(problems::describe(s).loading && std::string(problems::describe(s).detail) == "Loading playlist");
  s.player.state = player::State::kPlaying;  // it has the playlist, not yet the first slide's data
  CHECK(problems::describe(s).loading && std::string(problems::describe(s).detail) == "Loading slides");

  // Once started, the same states are said plainly.
  s.starting = false;
  s.wifi = Wifi::kNotFound;
  CHECK(!problems::describe(s).loading && std::string(problems::describe(s).headline) == "Wi-Fi not found");

  // What waiting won't fix, and real answers, show at once.
  s = connected();
  s.starting = true;
  s.player.state = player::State::kNoPlaylist;
  CHECK(!problems::describe(s).loading);
  s.player.state = player::State::kNothingToShow;
  CHECK(!problems::describe(s).loading);
  s.player.state = player::State::kError;
  api_health::Tracker u;
  u.record(401, "HTTP 401", 0, 0);
  s.api = u.health();
  CHECK(std::string(problems::describe(s).headline) == "Token refused");
  s.has_token = false;
  CHECK(std::string(problems::describe(s).headline) == "No device token");
  s.wifi = Wifi::kNotConfigured;
  CHECK(std::string(problems::describe(s).headline) == "Wi-Fi not set up");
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

// ---- bit_weights ----

// How long each bit lights the panel in a frame, following the order the library sends
// buffers in: 0 to 7, then, for each i above the transition bit, i to 7, 2^(i-T-1) times.
// A bit lights while the buffer after its own is sent.
static void colorBitsDoubleInLight() {
  const int32_t kDepth = 8, kFull = 10240;
  for (int32_t t = 0; t < kDepth; t++) {
    std::vector<int32_t> sent;
    for (int32_t b = 0; b < kDepth; b++) sent.push_back(b);
    for (int32_t i = t + 1; i < kDepth; i++)
      for (int32_t n = 0; n < (1 << (i - t - 1)); n++)
        for (int32_t b = i; b < kDepth; b++) sent.push_back(b);
    CHECK(static_cast<int32_t>(sent.size()) == bit_weights::passes(kDepth, t));
    std::vector<int32_t> light(kDepth, 0);
    for (size_t n = 0; n < sent.size(); n++) {
      const int32_t shown = sent[n], during = sent[(n + 1) % sent.size()];
      light[shown] += bit_weights::window(during, t, kFull);
    }
    int32_t total = 0;
    for (int32_t b = 0; b < kDepth; b++) {
      total += light[b];
      if (b > 0) CHECK(light[b] >= 2 * light[b - 1] - 4 && light[b] <= 2 * light[b - 1] + 4);
    }
    // Compensated, white is as bright as with no window shortened.
    const double kept = static_cast<double>(total) / (kFull * sent.size());
    if (t <= 5) {
      const double white = bit_weights::compensated(70, kDepth, t) * kept;
      CHECK(white > 69 && white < 71);
    }
  }
  CHECK(bit_weights::scaled(70, 80) == 56 && bit_weights::scaled(0, 80) == 0 && bit_weights::scaled(1, 10) == 1);
  CHECK(bit_weights::compensated(255, 8, 5) == 255 && bit_weights::compensated(0, 8, 5) == 0);
}

// ---- buttons ----

using buttons::Event;

// Runs to `until`, with each button's reading given by the time; counts the events.
struct Presses {
  buttons::Gestures g;
  uint32_t t = 0;
  int up = 0, down = 0, both = 0;
  template <typename U, typename D>
  void run(uint32_t until, U u, D d) {
    for (; t < until; t++) {
      const Event e = g.update(u(t), d(t), t);
      up += e == Event::kUp;
      down += e == Event::kDown;
      both += e == Event::kHeldBoth;
    }
  }
};

static void aTapCountsOnceHoweverItBounces() {
  Presses p;
  auto no = [](uint32_t) { return false; };
  // Down at 100 ms with 6 ms of bounce, held to 400, up with bounce, then a 3 ms glitch.
  auto bouncy = [](uint32_t t) {
    if ((t >= 100 && t < 106) || (t >= 400 && t < 406)) return t % 2 == 1;
    return (t >= 100 && t < 400) || (t >= 700 && t < 703);
  };
  p.run(390, bouncy, no);
  CHECK(p.up == 0);  // counts when it's let go
  p.run(1000, bouncy, no);
  CHECK(p.up == 1 && p.down == 0 && p.both == 0);
  p.run(1300, no, [](uint32_t t) { return t >= 1050 && t < 1100; });
  CHECK(p.up == 1 && p.down == 1);
}

static void holdingBothForFiveSecondsIsSetupAndNotATap() {
  Presses p;
  auto up = [](uint32_t t) { return t >= 1000 && t < 8000; };
  auto down = [](uint32_t t) { return t >= 1150 && t < 8300; };  // a little later, let go later
  p.run(6100, up, down);
  CHECK(p.both == 0);
  p.run(9000, up, down);
  CHECK(p.both == 1 && p.up == 0 && p.down == 0);

  // Let go too soon: neither.
  Presses q;
  auto brief = [](uint32_t t) { return t >= 1000 && t < 4000; };
  q.run(9000, brief, brief);
  CHECK(q.both == 0 && q.up == 0 && q.down == 0);

  // One let go for a moment: the five seconds don't count from the start.
  Presses r;
  r.run(9000, [](uint32_t t) { return t >= 1000 && t < 8000; },
        [](uint32_t t) { return (t >= 1000 && t < 4000) || (t >= 4200 && t < 8000); });
  CHECK(r.both == 0 && r.up == 0 && r.down == 0);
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

// With SCREENS_DIR set, saves what was drawn there to look at (PPM).
static void dump(GFXcanvas16& canvas, const char* name, int w, int h) {
  const char* dir = getenv("SCREENS_DIR");
  if (!dir) return;
  const std::string path = std::string(dir) + "/" + name + "-" + std::to_string(w) + "x" + std::to_string(h) + ".ppm";
  FILE* out = fopen(path.c_str(), "wb");
  if (!out) return;
  fprintf(out, "P6 %d %d 255\n", w, h);
  for (int i = 0; i < w * h; i++) {
    const uint16_t v = canvas.getBuffer()[i];
    const uint8_t rgb[] = {uint8_t((v >> 11) * 255 / 31), uint8_t((v >> 5 & 63) * 255 / 63), uint8_t((v & 31) * 255 / 31)};
    fwrite(rgb, 1, 3, out);
  }
  fclose(out);
}

static void theEmptyPlaylistScreenFitsEveryDisplay() {
  const int sizes[][2] = {{64, 64}, {128, 64}, {192, 64}, {256, 64}, {128, 128}};
  problems::Snapshot s = connected();
  s.player.state = player::State::kEmptyPlaylist;
  const problems::Message m = problems::describe(s);
  status_screen::Footer f;
  f.wifi_connected = f.clock_set = true;
  f.clock_24h = false;
  snprintf(f.ip, sizeof f.ip, "192.168.1.20");
  for (const auto& size : sizes) {
    GFXcanvas16 canvas(size[0], size[1]);
    status_screen::draw(canvas, mt::Rect{0, 0, (int16_t)size[0], (int16_t)size[1]}, m, f);
    CHECK(count(canvas, mt::theme::kTextPrimary) >= 40 && count(canvas, mt::theme::kAccent) >= 40);
    CHECK((count(canvas, mt::theme::kTextMuted) > 0) == (size[0] >= 128));
    const bool logo = size[0] >= 192 || size[1] >= 128;
    CHECK((count(canvas, mt::rgb565(0xED, 0, 0xF5)) > 60) == logo);
    dump(canvas, "empty", size[0], size[1]);
  }
}

static void theLoadingScreenFitsEveryDisplayAndMoves() {
  const int sizes[][2] = {{64, 64}, {128, 64}, {192, 64}, {256, 64}, {128, 128}};
  problems::Snapshot s = connected();
  s.starting = true;
  s.wifi = Wifi::kJoining;
  const problems::Message m = problems::describe(s);
  for (const auto& size : sizes) {
    const mt::Rect area{0, 0, (int16_t)size[0], (int16_t)size[1]};
    GFXcanvas16 a(size[0], size[1]), b(size[0], size[1]);
    status_screen::draw(a, area, m, status_screen::Footer(), 0);
    status_screen::draw(b, area, m, status_screen::Footer(), 1200);
    // Going to the empty-playlist screen, the logo stays where it is.
    if (size[0] >= 192 || size[1] >= 128) {
      problems::Snapshot e = connected();
      e.player.state = player::State::kEmptyPlaylist;
      GFXcanvas16 empty(size[0], size[1]);
      status_screen::draw(empty, area, problems::describe(e), status_screen::Footer());
      bool same = true;
      const int x0 = size[1] >= 128 ? (size[0] - 42) / 2 : 11, y0 = size[1] >= 128 ? 8 : 4;
      for (int y = y0; y < y0 + 47; y++)
        for (int x = x0; x < x0 + 42; x++) same &= empty.getBuffer()[y * size[0] + x] == b.getBuffer()[y * size[0] + x];
      CHECK(same);
    }
    dump(b, "loading", size[0], size[1]);
    CHECK(count(a, mt::theme::kTextPrimary) >= 600);                                  // the M, and "Loading"
    CHECK((count(a, mt::theme::kAccent) >= 60) == (size[0] >= 128));                    // the stage
    // The logo's four blocks: none yet, then all at full size.
    for (uint16_t color : {mt::rgb565(0, 0x7B, 0xFF), mt::rgb565(0, 0xE5, 0x2E), mt::rgb565(0xFF, 0xB9, 0), mt::rgb565(0xED, 0, 0xF5)}) {
      CHECK(count(a, color) == 0 && count(b, color) >= 70);
    }
  }
}

static void theSetupScreenFitsEveryDisplay() {
  CHECK(setup_screen::signalBars(-40) == 5 && setup_screen::signalBars(-60) == 4 && setup_screen::signalBars(-70) == 3);
  CHECK(setup_screen::signalBars(-78) == 2 && setup_screen::signalBars(-90) == 1);
  setup_screen::Info i;
  i.version = "0.1.0";
  i.ssid = "Office-5G";
  i.wifi_connected = true;
  i.rssi = -61;
  i.ip = "192.168.1.20";
  i.server = "marquee.example.com";
  i.server_state = setup_screen::Server::kOk;
  i.playing = "Office: Everyday";
  i.uptime_s = 11520;
  i.free_internal = 53 * 1024;
  i.now_ms = 2500;
  const int sizes[][2] = {{64, 64}, {128, 64}, {192, 64}, {256, 64}, {128, 128}};
  for (const auto& size : sizes) {
    const mt::Rect area{0, 0, (int16_t)size[0], (int16_t)size[1]};
    GFXcanvas16 good(size[0], size[1]), bad(size[0], size[1]);
    i.wifi_connected = true;
    i.server_state = setup_screen::Server::kOk;
    setup_screen::draw(good, area, i);
    dump(good, "setup", size[0], size[1]);
    CHECK(count(good, mt::theme::kStatusUp) >= 40 && count(good, mt::theme::kTextPrimary) >= 40);
    CHECK(count(good, mt::theme::kStatusDown) == 0);

    i.wifi_connected = false;
    i.wifi_problem = "Wi-Fi not found";
    i.server_state = setup_screen::Server::kFailing;
    i.server_error = "connection refused";
    setup_screen::draw(bad, area, i);
    dump(bad, "setup-bad", size[0], size[1]);
    CHECK(count(bad, mt::theme::kStatusUp) == 0 && count(bad, mt::theme::kStatusDown) >= 40);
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
  startingUpShowsLoadingNotProblems();
  theWarningMarkWaitsForALongOutage();
  hostNames();
  theStatusScreenFitsEveryDisplay();
  theLoadingScreenFitsEveryDisplayAndMoves();
  theEmptyPlaylistScreenFitsEveryDisplay();
  colorBitsDoubleInLight();
  aTapCountsOnceHoweverItBounces();
  holdingBothForFiveSecondsIsSetupAndNotATap();
  theSetupScreenFitsEveryDisplay();
  printf("%d of %d status and recovery checks passed\n", checks - failures, checks);
  return failures ? 1 : 0;
}
