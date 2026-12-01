// The real player (src/player/player.cpp) against stand-ins for the clock, the display and
// the network: each scenario answers the player's requests by hand and checks what it shows.
//
// Usage: player_test <scenario>   (tests/host/run.py runs every scenario in its own process,
//        since the player keeps its state in globals). player_test --list lists them.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <deque>
#include <functional>
#include <map>
#include <random>
#include <string>

#include <esp_heap_caps.h>

#include <Arduino.h>

#include "../../src/core/display.h"
#include "../../src/core/net.h"
#include "../../src/player/fetcher.h"
#include "../../src/player/model.h"
#include "../../src/player/player.h"

uint32_t g_millis = 1000;
FakeSerial Serial;

static int failures = 0;
#define CHECK(cond)                                                   \
  do {                                                                \
    if (!(cond)) {                                                    \
      printf("  FAIL line %d: %s\n", __LINE__, #cond);                \
      failures++;                                                     \
    }                                                                 \
  } while (0)

// ---- Stand-ins ----

namespace display {
GFXcanvas16 g_canvas(256, 64);
uint8_t g_brightness = 70;
int g_presents = 0;
mt::Canvas& canvas() { return g_canvas; }
mt::Rect area() { return mt::Rect{0, 0, 256, 64}; }
void present() { g_presents++; }
void setBrightness(uint8_t value) { g_brightness = value; }
}  // namespace display

namespace net {
bool g_clock = true;
std::string g_tz;
bool clockSet() { return g_clock; }
void setTimeZone(const char* posix) { g_tz = posix; }
}  // namespace net

namespace fetcher {
std::deque<player::Request> sent;
std::deque<player::Result> answers;
void begin() {}
bool request(const player::Request& r) {
  sent.push_back(r);
  return true;
}
bool nextResult(player::Result& out) {
  if (answers.empty()) return false;
  out = answers.front();
  answers.pop_front();
  return true;
}
}  // namespace fetcher

// ---- Helpers ----

using player::Kind;

const mt::Renderer* scroll() { return mt::find_renderer("message.scroll", 1); }
const mt::Renderer* alert() { return mt::find_renderer("alert", 1); }

int64_t now() { return static_cast<int64_t>(time(nullptr)); }

// A playlist of message.scroll items: {id, seconds}.
player::Playlist* playlist(std::initializer_list<std::pair<const char*, uint32_t>> items, const char* name = "Everyday",
                           uint8_t brightness = 70) {
  player::Playlist* p = player::newPlaylist();
  p->has_playlist = true;
  snprintf(p->name, sizeof p->name, "%s", name);
  snprintf(p->screen_name, sizeof p->screen_name, "Office");
  snprintf(p->timezone_posix, sizeof p->timezone_posix, "EST5EDT,M3.2.0,M11.1.0");
  p->brightness = brightness;
  p->max_stale_s = 1800;
  for (const auto& [id, seconds] : items) {
    player::Item& item = p->items[p->count++];
    snprintf(item.id, sizeof item.id, "%s", id);
    snprintf(item.ref, sizeof item.ref, "message.scroll@1");
    snprintf(item.data_path, sizeof item.data_path, "/api/v1/screen/views/%s", id);
    item.duration_ms = seconds * 1000;
    item.renderer = scroll();
    item.settings = player::newSettings(scroll());
  }
  return p;
}

player::View* view(const char* id, const char* text, int64_t data_as_of = now()) {
  player::View* v = player::newView(scroll());
  snprintf(v->item_id, sizeof v->item_id, "%s", id);
  JsonDocument doc;
  doc["title"] = nullptr;
  doc["text"] = text;
  scroll()->parse_content(doc.as<JsonVariantConst>(), v->content);
  v->data_as_of = data_as_of;
  snprintf(v->etag, sizeof v->etag, "\"%s\"", id);
  return v;
}

player::Interruptions* interruptions(std::initializer_list<std::tuple<const char*, int64_t, int64_t, uint32_t, uint32_t>> list) {
  player::Interruptions* out = player::newInterruptions();
  for (const auto& [id, starts, expires, duration_s, repeat_s] : list) {
    player::Interruption& in = out->items[out->count++];
    snprintf(in.id, sizeof in.id, "%s", id);
    in.starts_at = starts;
    in.expires_at = expires;
    in.duration_ms = duration_s * 1000;
    in.repeat_every_s = repeat_s;
    in.renderer = alert();
    in.content = player::newContent(alert());
    in.settings = player::newSettings(alert());
  }
  return out;
}

// Takes the request the player sent for this (asserting it did). Returns its etag.
bool took(Kind kind, const char* item_id = "") {
  for (auto it = fetcher::sent.begin(); it != fetcher::sent.end(); ++it) {
    if (it->kind == kind && strcmp(it->item_id, item_id) == 0) {
      fetcher::sent.erase(it);
      return true;
    }
  }
  return false;
}

void answerPlaylist(player::Playlist* p, int status = 200) {
  player::Result r;
  r.kind = Kind::kPlaylist;
  r.status = status;
  r.playlist = status == 200 ? p : nullptr;
  fetcher::answers.push_back(r);
}

void answerView(const char* id, int status, player::View* v = nullptr) {
  player::Result r;
  r.kind = Kind::kView;
  r.status = status;
  snprintf(r.item_id, sizeof r.item_id, "%s", id);
  r.view = v;
  fetcher::answers.push_back(r);
}

void answerInterruptions(player::Interruptions* list) {
  player::Result r;
  r.kind = Kind::kInterruptions;
  r.status = 200;
  r.interruptions = list;
  fetcher::answers.push_back(r);
}

// Moves the clock on and lets the player run, a tick every 10 ms.
bool run(uint32_t ms) {
  bool drawing = false;
  for (uint32_t t = 0; t <= ms; t += 10) {
    drawing = player::tick();
    g_millis += 10;
  }
  return drawing;
}

std::string showing() { return player::summary().showing; }

// Starts the player with a two-item playlist and both items' data answered.
void startTwoItems() {
  player::begin();
  run(10);
  CHECK(took(Kind::kPlaylist));
  answerPlaylist(playlist({{"itm_a", 10}, {"itm_b", 5}}));
  run(10);
  CHECK(took(Kind::kView, "itm_a"));
  answerView("itm_a", 200, view("itm_a", "first"));
  run(30);
  CHECK(showing() == "itm_a");
  CHECK(took(Kind::kView, "itm_b"));  // prefetched while itm_a shows
  answerView("itm_b", 200, view("itm_b", "second"));
}

// ---- Scenarios ----

std::map<std::string, std::function<void()>> scenarios = {
    {"plays_items_in_order_for_their_durations",
     [] {
       startTwoItems();
       CHECK(player::summary().state == player::State::kPlaying);
       CHECK(std::string(player::summary().text) == "Office: Everyday");
       CHECK(display::g_presents > 0);
       run(9000);
       CHECK(showing() == "itm_a");
       run(1100);
       CHECK(showing() == "itm_b");
       // itm_b is the last item: the playlist (for the next cycle) and itm_a are fetched.
       CHECK(took(Kind::kPlaylist));
       CHECK(took(Kind::kView, "itm_a"));
       answerPlaylist(nullptr, 304);
       answerView("itm_a", 304);
       run(5000);
       CHECK(showing() == "itm_a");
     }},

    {"applies_the_screens_brightness_and_time_zone",
     [] {
       player::begin();
       run(10);
       took(Kind::kPlaylist);
       answerPlaylist(playlist({{"itm_a", 10}}, "Night", 10));
       run(10);
       CHECK(display::g_brightness == 10);
       CHECK(net::g_tz == "EST5EDT,M3.2.0,M11.1.0");
     }},

    {"skips_an_item_whose_data_is_unavailable",
     [] {
       startTwoItems();
       run(10100);  // itm_b shows; itm_a is fetched for the next cycle
       took(Kind::kPlaylist);
       took(Kind::kView, "itm_a");
       answerPlaylist(nullptr, 304);
       answerView("itm_a", 503);
       run(5000);
       // itm_a is skipped; itm_b comes up again (its data fetched first).
       CHECK(took(Kind::kView, "itm_b"));
       CHECK(showing() == "");
       CHECK(player::tick());  // waiting: the last frame stays up
       answerView("itm_b", 200, view("itm_b", "second, again"));
       run(30);
       CHECK(showing() == "itm_b");
     }},

    {"shows_last_good_data_when_a_fetch_fails_unless_too_old",
     [] {
       startTwoItems();
       run(10100);
       took(Kind::kPlaylist);
       took(Kind::kView, "itm_a");
       answerPlaylist(nullptr, 304);
       answerView("itm_a", -1);  // no connection: itm_a's data from a moment ago is fine
       run(5000);
       CHECK(showing() == "itm_a");

       // Next time, itm_b fails and its data is older than max_stale_s (1800 s).
       took(Kind::kView, "itm_b");
       answerView("itm_b", 200, view("itm_b", "old news", now() - 3600));
       run(30);
       run(10000);  // itm_b's showing used that 200 already: it shows, then itm_a again
       took(Kind::kPlaylist);
       took(Kind::kView, "itm_a");
       answerPlaylist(nullptr, 304);
       answerView("itm_a", 304);
       run(5000);
       CHECK(showing() == "itm_a");
       CHECK(took(Kind::kView, "itm_b"));
       answerView("itm_b", -1);
       run(10000);
       CHECK(showing() != "itm_b");  // too old to show
     }},

    {"a_404_fetches_the_playlist_again",
     [] {
       startTwoItems();
       run(10100);
       took(Kind::kPlaylist);
       took(Kind::kView, "itm_a");
       answerView("itm_a", 404);
       answerPlaylist(playlist({{"itm_c", 10}}, "Changed"));
       run(5000);
       // The new playlist (fetched for this cycle) is taken up when the cycle ends.
       CHECK(took(Kind::kView, "itm_c"));
       answerView("itm_c", 200, view("itm_c", "new"));
       run(30);
       CHECK(showing() == "itm_c");
       CHECK(std::string(player::summary().text) == "Office: Changed");
     }},

    {"a_new_playlist_waits_for_the_cycle_to_end",
     [] {
       startTwoItems();
       // A new playlist arrives early (say, a retry): itm_b still plays first.
       answerPlaylist(playlist({{"itm_c", 10}}, "Changed"));
       run(10100);
       CHECK(showing() == "itm_b");
       CHECK(std::string(player::summary().text) == "Office: Everyday");
     }},

    {"an_interruption_cuts_in_then_the_playlist_moves_on",
     [] {
       startTwoItems();
       run(2000);
       CHECK(showing() == "itm_a");
       answerInterruptions(interruptions({{"int_x", now() - 5, now() + 3600, 20, 300}}));
       run(20);
       CHECK(showing() == "int_x");
       run(20000);
       CHECK(showing() == "itm_b");  // the interrupted itm_a is skipped
       run(5100);
       took(Kind::kPlaylist);
       took(Kind::kView, "itm_a");
       answerPlaylist(nullptr, 304);
       answerView("itm_a", 304);
       run(100);
       CHECK(showing() == "itm_a");  // not again until repeat_every_s (300 s) has passed
     }},

    {"interruptions_take_turns_soonest_to_expire_first",
     [] {
       startTwoItems();
       answerInterruptions(interruptions({{"int_late", now() - 5, now() + 3600, 10, 600},
                                          {"int_soon", now() - 5, now() + 120, 10, 600}}));
       run(20);
       CHECK(showing() == "int_soon");
       run(10000);
       CHECK(showing() == "int_late");
     }},

    {"interruptions_wait_for_their_start_and_need_the_clock",
     [] {
       startTwoItems();
       net::g_clock = false;
       answerInterruptions(interruptions({{"int_now", now() - 5, now() + 3600, 10, 600},
                                          {"int_later", now() + 3600, now() + 7200, 10, 600}}));
       run(100);
       CHECK(showing() == "itm_a");  // no clock: no way to tell what's due
       net::g_clock = true;
       run(20);
       CHECK(showing() == "int_now");
       run(10000);
       CHECK(showing() != "int_later");
     }},

    {"an_interruption_shows_without_a_playlist",
     [] {
       player::begin();
       run(10);
       took(Kind::kPlaylist);
       answerPlaylist(nullptr, 500);
       answerInterruptions(interruptions({{"int_x", now() - 5, now() + 3600, 10, 600}}));
       CHECK(run(20));
       CHECK(showing() == "int_x");
       CHECK(!run(10000));  // over: back to the status screen
     }},

    {"nothing_to_show_when_every_item_is_skipped",
     [] {
       player::begin();
       run(10);
       took(Kind::kPlaylist);
       answerPlaylist(playlist({{"itm_a", 10}, {"itm_b", 10}}));
       run(10);
       took(Kind::kView, "itm_a");
       answerView("itm_a", 503);
       run(10);
       took(Kind::kView, "itm_b");
       answerView("itm_b", 503);
       CHECK(!run(20));
       CHECK(player::summary().state == player::State::kNothingToShow);
       CHECK(fetcher::sent.empty());  // no more requests until it tries again
       run(15000);
       CHECK(took(Kind::kView, "itm_a"));  // 15 s later it tries again
       answerView("itm_a", 200, view("itm_a", "back"));
       run(30);
       CHECK(showing() == "itm_a");
     }},

    {"a_screen_without_a_playlist",
     [] {
       player::begin();
       run(10);
       took(Kind::kPlaylist);
       player::Playlist* none = player::newPlaylist();
       snprintf(none->reason, sizeof none->reason, "This screen has no playlist yet.");
       answerPlaylist(none);
       CHECK(!run(20));
       CHECK(player::summary().state == player::State::kNoPlaylist);
       CHECK(display::g_brightness == 70);  // the config's brightness
     }},

    {"a_refused_token_is_reported",
     [] {
       player::begin();
       run(10);
       took(Kind::kPlaylist);
       answerPlaylist(nullptr, 401);
       CHECK(!run(20));
       CHECK(player::summary().state == player::State::kError);
       CHECK(std::string(player::summary().text) == "token refused (401)");
       run(15000);
       CHECK(took(Kind::kPlaylist));  // and it keeps asking
     }},

    {"an_empty_playlist_says_so_and_starts_once_it_has_items",
     [] {
       player::begin();
       run(10);
       took(Kind::kPlaylist);
       answerPlaylist(playlist({}, "Weather Only"));
       CHECK(!run(20));
       CHECK(player::summary().state == player::State::kEmptyPlaylist);
       CHECK(std::string(player::summary().text) == "Weather Only");
       run(15000);
       CHECK(took(Kind::kPlaylist));  // asks every 15 s
       answerPlaylist(playlist({{"itm_a", 10}}));
       run(20);
       CHECK(took(Kind::kView, "itm_a"));  // at once, not at the next check
       answerView("itm_a", 200, view("itm_a", "a"));
       run(30);
       CHECK(showing() == "itm_a");
     }},

    {"buttons_skip_forward_and_back",
     [] {
       startTwoItems();
       run(1000);
       player::skip(1);
       run(10);
       CHECK(showing() == "itm_b");
       player::skip(-1);  // its data was used once, but is still here: no wait
       run(10);
       CHECK(showing() == "itm_a");
       CHECK(took(Kind::kView, "itm_a"));  // fetched again for next time
       answerView("itm_a", 304);
       player::skip(-1);  // back past the first: the last
       run(10);
       CHECK(showing() == "itm_b");
       run(4900);
       CHECK(showing() == "itm_b");  // for its full 5 s
       run(200);
       CHECK(showing() == "itm_a");
     }},

    {"buttons_skip_past_what_cannot_be_shown_in_the_same_direction",
     [] {
       player::begin();
       run(10);
       took(Kind::kPlaylist);
       answerPlaylist(playlist({{"itm_a", 10}, {"itm_b", 10}, {"itm_c", 10}}));
       run(10);
       answerView("itm_a", 200, view("itm_a", "a"));
       run(30);
       CHECK(showing() == "itm_a");
       player::skip(-1);  // to itm_c, not fetched yet
       run(10);
       CHECK(took(Kind::kView, "itm_c"));
       answerView("itm_c", 503);
       answerView("itm_b", 200, view("itm_b", "b"));
       run(30);
       CHECK(showing() == "itm_b");  // on backward, not around to itm_a
     }},

    {"buttons_do_not_show_data_that_is_too_old",
     [] {
       startTwoItems();
       run(20);
       player::skip(1);
       run(10);
       CHECK(showing() == "itm_b");
       // itm_a's data is over max_stale_s old: wait for fresh data.
       fetcher::sent.clear();
       answerView("itm_a", 200, view("itm_a", "old", now() - 3600));
       run(10);
       player::skip(-1);  // uses that answer, as the server just gave it
       run(10);
       CHECK(showing() == "itm_a");
       player::skip(1);
       run(10);
       player::skip(-1);
       run(10);
       CHECK(showing() != "itm_a");  // used once already, and too old to show again unasked
     }},

    {"a_button_ends_an_interruption",
     [] {
       startTwoItems();
       run(20);
       answerInterruptions(interruptions({{"int_x", now() - 5, now() + 3600, 60, 600}}));
       run(20);
       CHECK(showing() == "int_x");
       player::skip(-1);
       run(10);
       CHECK(showing() == "itm_a");  // the item it cut into
       run(1000);
       CHECK(showing() == "itm_a");
     }},

    {"after_a_pause_the_item_starts_over",
     [] {
       startTwoItems();
       run(5000);
       for (int i = 0; i < 60000; i += 10) {  // a minute in setup mode
         player::pausedTick();
         g_millis += 10;
       }
       player::resume();
       run(9900);
       CHECK(showing() == "itm_a");  // its full 10 s again
       run(200);
       CHECK(showing() == "itm_b");
     }},

    {"buttons_do_nothing_without_a_playlist",
     [] {
       player::skip(1);
       player::begin();
       run(10);
       player::skip(-1);
       CHECK(!run(10) && showing().empty());
     }},

    {"asks_again_soon_when_it_was_offline",
     [] {
       player::begin();
       run(10);
       CHECK(took(Kind::kPlaylist));
       player::Result r;
       r.kind = Kind::kPlaylist;
       r.status = -1;
       r.local = true;
       fetcher::answers.push_back(r);
       run(900);
       CHECK(!took(Kind::kPlaylist));
       run(200);
       CHECK(took(Kind::kPlaylist));  // a second later, not 15
       answerPlaylist(nullptr, -1);   // the server itself didn't answer: 15 s
       run(10000);
       CHECK(!took(Kind::kPlaylist));
       run(5000);
       CHECK(took(Kind::kPlaylist));
     }},

    {"soak_hours_of_flaky_answers_without_leaking",
     [] {
       // Six hours on a three-item playlist, the network task answering at random: data,
       // 304s, 503s, no answer, the odd 401 or 500, new playlists, interruptions coming and
       // going, and a half-hour outage in which nothing answers. Every request is
       // answered (as the real network task does). Memory must come back, and it must keep
       // playing.
       std::mt19937 rng(20261129);
       auto pick = [&](int n) { return static_cast<int>(rng() % n); };
       player::begin();
       size_t baseline = 0;
       uint32_t shownTicks = 0, ticks = 0, requests = 0;
       const uint32_t kTick = 250;
       const uint32_t hours = 6;
       for (uint32_t t = 0; t < hours * 3600 * 1000; t += kTick) {
         const bool outage = t >= 2 * 3600 * 1000 && t < 2 * 3600 * 1000 + 1800 * 1000;
         while (!fetcher::sent.empty()) {
           const player::Request r = fetcher::sent.front();
           fetcher::sent.pop_front();
           requests++;
           const int roll = outage ? 100 : pick(100);
           if (r.kind == Kind::kPlaylist) {
             if (roll < 60) answerPlaylist(nullptr, 304);
             else if (roll < 80) answerPlaylist(playlist({{"itm_a", 10}, {"itm_b", 7}, {"itm_c", 5}}, "Everyday"));
             else if (roll < 85) answerPlaylist(playlist({{"itm_a", 10}, {"itm_d", 8}}, "Short"));
             else if (roll < 90) answerPlaylist(nullptr, 401);
             else answerPlaylist(nullptr, -1);
           } else {
             if (roll < 50) answerView(r.item_id, 200, view(r.item_id, "news"));
             else if (roll < 75) answerView(r.item_id, 304);
             else if (roll < 85) answerView(r.item_id, 503);
             else if (roll < 88) answerView(r.item_id, 500);
             else answerView(r.item_id, -1);
           }
         }
         if (!outage && pick(2000) == 0) {
           answerInterruptions(interruptions({{"int_x", now() - 5, now() + 60 + pick(600), 5 + pick(10), 60}}));
         }
         if (pick(400) == 0) player::skip(pick(2) ? 1 : -1);
         if (player::tick()) shownTicks++;
         ticks++;
         g_millis += kTick;
         if (t == 3600 * 1000) baseline = heap_caps_live_count();  // after an hour, all settled
       }
       // Let it wind down: everything answered, then compare.
       run(100);
       const size_t live = heap_caps_live_count();
       printf("  %u requests in %u h; drawing %u%% of the time; %zu blocks live (%zu after the first hour)\n",
              requests, hours, shownTicks * 100 / ticks, live, baseline);
       CHECK(live <= baseline + 8);           // no leak: at most one more playlist's worth of blocks
       CHECK(shownTicks * 100 / ticks >= 60);  // the outage is a twelfth of it
       CHECK(requests / hours < 3600);         // under one request a second on average
       CHECK(player::summary().state == player::State::kPlaying);
     }},
};

int main(int argc, char** argv) {
  if (argc == 2 && strcmp(argv[1], "--list") == 0) {
    for (const auto& [name, _] : scenarios) printf("%s\n", name.c_str());
    return 0;
  }
  if (argc != 2 || !scenarios.count(argv[1])) {
    printf("usage: player_test <scenario> | --list\n");
    return 2;
  }
  Serial.verbose = getenv("VERBOSE") != nullptr;
  scenarios[argv[1]]();
  printf("%s %s\n", failures ? "FAIL" : "ok  ", argv[1]);
  return failures ? 1 : 0;
}
