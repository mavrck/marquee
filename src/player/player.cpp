#include "player.h"

#include <Arduino.h>
#include <string.h>
#include <time.h>

#include "../core/display.h"
#include "../core/net.h"
#include "../generated/config.h"
#include "../templates/mt_theme.h"
#include "fetcher.h"
#include "model.h"

namespace player {
namespace {

constexpr uint32_t kRetryPlaylistMs = 15000;   // no playlist yet, or the last fetch failed
constexpr uint32_t kRetryLocalMs = 1000;       // ...without asking the server (offline): costs nothing
constexpr uint32_t kRecheckNoPlaylistMs = 60000;
constexpr uint32_t kRetryNothingMs = 15000;    // every item was skipped
constexpr uint32_t kAnimateMs = 16;            // about 60 frames a second for moving content
const uint32_t kWaitForDataMs = cfg::kApiTimeoutMs + 5000;

// ---- What's been fetched ----

struct Entry {               // the latest data for one playlist item
  char item_id[kIdSize] = "";
  View* view = nullptr;      // last good data
  bool awaiting = false;     // a request is out
  bool answered = false;     // an answer arrived that no showing has used yet
  int status = 0;            // that answer's HTTP status
  uint32_t requested_ms = 0;
};
Entry cache[kMaxItems];

Playlist* playlist = nullptr;     // the one playing
Playlist* incoming = nullptr;     // fetched, taken up when the next cycle begins
char playlistEtag[48] = "";
char incomingEtag[48] = "";
bool playlistAwaiting = false;
uint32_t playlistRequestedMs = 0;
int playlistStatus = 0;
bool playlistLocal = false;       // that answer came without asking the server
char playlistError[64] = "";

Interruptions* interruptions = nullptr;
Interruptions* retiredInterruptions = nullptr;  // replaced while one of them was on screen
struct Shown {
  char id[kIdSize] = "";
  int64_t last_start = 0;
};
Shown shown[16];

// ---- What's on screen ----

enum class Mode : uint8_t { kIdle, kItem, kWaiting, kInterruption, kNothing };
Mode mode = Mode::kIdle;
int index = -1;                   // the playlist item showing, or being waited for
uint32_t startMs = 0;             // when it (or the interruption) started
uint32_t waitSinceMs = 0;
View* showing = nullptr;
View* retired = nullptr;          // replaced while on screen; freed when its showing ends
const Interruption* showingInterruption = nullptr;
int step = 1;                     // which way to go on if the item being waited for can't be shown
int resumeAfter = -1;             // the item an interruption cut into
uint8_t skippedInARow = 0;
uint32_t nothingSinceMs = 0;
bool drawn = false;               // the current item's first frame is up
bool everDrew = false;
bool warning = false;             // draw the may-be-out-of-date mark
uint32_t lastDrawMs = 0;
int64_t lastDrawSecond = -1;

void copy(char* out, size_t size, const char* in) { mt::copy_text(out, size, in ? in : ""); }

int64_t unixNow() { return net::clockSet() ? static_cast<int64_t>(time(nullptr)) : 0; }

Entry* entryFor(const char* id, bool create) {
  Entry* empty = nullptr;
  for (Entry& e : cache) {
    if (e.item_id[0] && strcmp(e.item_id, id) == 0) return &e;
    if (!empty && !e.item_id[0]) empty = &e;
  }
  if (!create || !empty) return nullptr;
  copy(empty->item_id, sizeof empty->item_id, id);
  return empty;
}

void dropView(View* v) {
  if (!v) return;
  if (v == showing) {
    freeView(retired);
    retired = v;
  } else {
    freeView(v);
  }
}

// ---- Requests ----

void requestPlaylist() {
  if (playlistAwaiting) return;
  Request r;
  r.kind = Kind::kPlaylist;
  if (playlist) copy(r.etag, sizeof r.etag, playlistEtag);
  if (fetcher::request(r)) {
    playlistAwaiting = true;
    playlistRequestedMs = millis();
  }
}

void requestView(const Item& item) {
  if (!item.renderer) return;
  Entry* e = entryFor(item.id, true);
  if (!e || e->awaiting) return;
  Request r;
  r.kind = Kind::kView;
  copy(r.item_id, sizeof r.item_id, item.id);
  copy(r.path, sizeof r.path, item.data_path);
  if (e->view) copy(r.etag, sizeof r.etag, e->view->etag);
  if (fetcher::request(r)) {
    e->awaiting = true;
    e->answered = false;
    e->requested_ms = millis();
  }
}

// ---- Taking up what was fetched ----

void applyScreen() {
  const bool has = playlist && playlist->has_playlist;
  display::setBrightness(has ? playlist->brightness : cfg::kBrightness);
  net::setTimeZone(has && playlist->timezone_posix[0] ? playlist->timezone_posix : cfg::kFallbackTz);
}

void adoptIncoming() {
  if (!incoming) return;
  freePlaylist(playlist);
  playlist = incoming;
  incoming = nullptr;
  copy(playlistEtag, sizeof playlistEtag, incomingEtag);
  applyScreen();

  // Forget data for items no longer in the playlist.
  for (Entry& e : cache) {
    if (!e.item_id[0]) continue;
    bool kept = false;
    for (uint8_t i = 0; i < playlist->count && !kept; i++) kept = strcmp(playlist->items[i].id, e.item_id) == 0;
    if (!kept && !e.awaiting) {
      dropView(e.view);
      e = Entry();
    }
  }
  Serial.printf("[player] playlist %s: %u items\n", playlist->has_playlist ? playlist->name : "(none)",
                playlist->count);
}

void takeResults() {
  Result r;
  while (fetcher::nextResult(r)) {
    switch (r.kind) {
      case Kind::kPlaylist:
        playlistAwaiting = false;
        playlistStatus = r.status;
        playlistLocal = r.local;
        copy(playlistError, sizeof playlistError, r.error);
        if (r.status == 200 && r.playlist) {
          freePlaylist(incoming);
          incoming = r.playlist;
          copy(incomingEtag, sizeof incomingEtag, r.etag);
        }
        break;

      case Kind::kView: {
        Entry* e = entryFor(r.item_id, false);
        if (!e) {
          freeView(r.view);  // its item has left the playlist
          break;
        }
        e->awaiting = false;
        e->answered = true;
        e->status = r.status;
        if (r.status == 200 && r.view) {
          dropView(e->view);
          e->view = r.view;
        }
        break;
      }

      case Kind::kInterruptions:
        if (showingInterruption && interruptions) {
          freeInterruptions(retiredInterruptions);
          retiredInterruptions = interruptions;  // keep it until the one on screen ends
        } else {
          freeInterruptions(interruptions);
        }
        interruptions = r.interruptions;
        break;
    }
  }
}

// ---- Playlist items ----

enum class Outcome : uint8_t { kStarted, kWait, kSkip };

void prefetchAfter(int j) {
  if (j + 1 < playlist->count) {
    requestView(playlist->items[j + 1]);
  } else {
    requestPlaylist();                        // for the next cycle
    if (playlist->count) requestView(playlist->items[0]);
  }
}

// With cached_ok (a button was pressed), recent data already here shows at once, and fresh
// data is fetched for its next showing.
Outcome tryStart(int j, bool cached_ok = false) {
  const Item& item = playlist->items[j];
  if (!item.renderer || item.duration_ms == 0) return Outcome::kSkip;
  Entry* e = entryFor(item.id, true);
  if (!e) return Outcome::kSkip;

  const int64_t age = e->view && unixNow() ? unixNow() - e->view->data_as_of : 0;
  const bool cached = cached_ok && !e->answered && e->view && e->status != 503 && e->status != 404 &&
                      age <= static_cast<int64_t>(playlist->max_stale_s);
  int status;
  if (cached) {
    status = 304;
    requestView(item);
  } else if (e->awaiting) {
    if (millis() - e->requested_ms < kWaitForDataMs) return Outcome::kWait;
    status = -1;  // no answer in time; it may still come, for a later showing
  } else if (!e->answered) {
    requestView(item);
    return Outcome::kWait;
  } else {
    status = e->status;
    e->answered = false;  // this showing uses it
  }

  bool use = false;
  if (status == 200 || status == 304) {
    use = e->view != nullptr;
  } else if (status == 404) {
    requestPlaylist();  // the item has left the screen's playlist
  } else if (status != 503 && e->view) {
    const int64_t now = unixNow();
    use = now == 0 || now - e->view->data_as_of <= static_cast<int64_t>(playlist->max_stale_s);
  }
  if (!use || e->view->renderer != item.renderer) {
    Serial.printf("[player] skipping %s (%s): %d\n", item.id, item.ref, status);
    return Outcome::kSkip;
  }

  mode = Mode::kItem;
  index = j;
  startMs = millis();
  showing = e->view;
  drawn = false;
  skippedInARow = 0;
  prefetchAfter(j);
  return Outcome::kStarted;
}

void endShowing() {
  showing = nullptr;
  freeView(retired);
  retired = nullptr;
}

// Moves on from item `from` (1: to the next, -1: to the one before), taking up a new
// playlist when a cycle ends, and skipping what can't be shown.
void move(int from, int direction, bool cached_ok = false) {
  endShowing();
  step = direction;
  if (!playlist || !playlist->has_playlist || playlist->count == 0) {
    mode = playlist ? Mode::kNothing : Mode::kIdle;
    nothingSinceMs = millis();
    return;
  }
  int j = from + direction;
  for (uint8_t tries = 0; tries <= playlist->count; tries++) {
    if (skippedInARow >= playlist->count) break;  // every item skipped once
    if (j >= playlist->count) {
      adoptIncoming();
      j = 0;
      if (!playlist->has_playlist || playlist->count == 0) break;
    } else if (j < 0) {
      j = playlist->count - 1;
    }
    const Outcome o = tryStart(j, cached_ok);
    if (o == Outcome::kStarted) return;
    if (o == Outcome::kWait) {
      mode = Mode::kWaiting;
      index = j;
      waitSinceMs = millis();
      return;
    }
    skippedInARow++;
    j += direction;
  }
  mode = Mode::kNothing;
  nothingSinceMs = millis();
  skippedInARow = 0;
  Serial.println("[player] nothing to show");
}

void startNext(int after) { move(after, 1); }  // -1: the first

// ---- Interruptions ----

int64_t lastShown(const char* id) {
  for (const Shown& s : shown) {
    if (strcmp(s.id, id) == 0) return s.last_start;
  }
  return 0;
}

void markShown(const char* id, int64_t when) {
  Shown* slot = &shown[0];
  for (Shown& s : shown) {
    if (strcmp(s.id, id) == 0) {
      slot = &s;
      break;
    }
    if (s.last_start < slot->last_start) slot = &s;
  }
  copy(slot->id, sizeof slot->id, id);
  slot->last_start = when;
}

const Interruption* due() {
  const int64_t now = unixNow();
  if (!interruptions || now == 0) return nullptr;  // times need the clock
  const Interruption* best = nullptr;
  for (uint8_t i = 0; i < interruptions->count; i++) {
    const Interruption& in = interruptions->items[i];
    if (in.duration_ms == 0 || now < in.starts_at || now >= in.expires_at) continue;
    const int64_t last = lastShown(in.id);
    if (last != 0 && now - last < static_cast<int64_t>(in.repeat_every_s)) continue;
    if (!best || in.expires_at < best->expires_at) best = &in;
  }
  return best;
}

void startInterruption(const Interruption* in) {
  showingInterruption = in;
  mode = Mode::kInterruption;
  startMs = millis();
  drawn = false;
  markShown(in->id, unixNow());
  Serial.printf("[player] interruption %s\n", in->id);
}

void endInterruption() {
  showingInterruption = nullptr;
  freeInterruptions(retiredInterruptions);
  retiredInterruptions = nullptr;
  if (const Interruption* next = due()) {
    startInterruption(next);
    return;
  }
  startNext(resumeAfter);  // the interrupted item is skipped
}

// ---- Drawing ----

void draw(const mt::Renderer* r, const void* content, const void* settings) {
  const uint32_t now = millis();
  const int64_t second = unixNow();
  const bool due_now = !drawn ||
                       ((r->redraw.animates || r->redraw.frame_synced) && now - lastDrawMs >= kAnimateMs) ||
                       (r->redraw.ticks && second != lastDrawSecond);
  if (!due_now) return;

  mt::Frame frame;
  frame.now_ms = now;
  frame.elapsed_ms = now - startMs;
  frame.now = second;
  frame.screen_tz = playlist && playlist->timezone_posix[0] ? playlist->timezone_posix : cfg::kFallbackTz;
  frame.clock_24h = playlist && playlist->clock_24h;

  mt::Canvas& canvas = display::canvas();
  canvas.fillScreen(mt::theme::kBackground);
  r->draw(canvas, display::area(), content, settings, frame);
  if (warning) {
    // A 3 x 3 dot, 1 px in from the top-right corner, on a black ring so it shows on anything.
    const mt::Rect a = display::area();
    canvas.fillRect(a.x + a.w - 5, a.y, 5, 5, 0);
    canvas.fillRect(a.x + a.w - 4, a.y + 1, 3, 3, mt::theme::kStatusDown);
  }
  display::present();
  drawn = everDrew = true;
  lastDrawMs = now;
  lastDrawSecond = second;
}

}  // namespace

void begin() { fetcher::begin(); }

bool tick() {
  takeResults();
  const uint32_t now = millis();

  // No playlist yet: ask, and start as soon as one arrives.
  if (!playlist) {
    if (incoming) {
      adoptIncoming();
      startNext(-1);
    } else if (!playlistAwaiting && (playlistRequestedMs == 0 || now - playlistRequestedMs >= (playlistLocal ? kRetryLocalMs : kRetryPlaylistMs))) {
      requestPlaylist();
    }
  }

  // Interruptions cut in, whatever is showing.
  if (mode != Mode::kInterruption) {
    if (const Interruption* in = due()) {
      resumeAfter = (mode == Mode::kItem || mode == Mode::kWaiting) ? index : -1;
      endShowing();
      startInterruption(in);
    }
  }

  switch (mode) {
    case Mode::kIdle:
      return false;

    case Mode::kNothing: {
      const bool none = playlist && !playlist->has_playlist;
      if (incoming && playlist && playlist->count == 0) {  // it has items now: start at once
        adoptIncoming();
        startNext(-1);
        return false;
      }
      if (now - nothingSinceMs >= (none ? kRecheckNoPlaylistMs : kRetryNothingMs)) {
        requestPlaylist();
        adoptIncoming();
        startNext(-1);
      }
      return false;
    }

    case Mode::kWaiting: {
      const Outcome o = tryStart(index);
      if (o == Outcome::kSkip) {
        skippedInARow++;
        move(index, step);
      }
      return everDrew && mode != Mode::kNothing;  // the last frame stays up meanwhile
    }

    case Mode::kItem: {
      const Item& item = playlist->items[index];
      if (now - startMs >= item.duration_ms) {
        startNext(index);
        return tick();
      }
      draw(showing->renderer, showing->content, item.settings);
      return true;
    }

    case Mode::kInterruption: {
      const Interruption* in = showingInterruption;
      if (now - startMs >= in->duration_ms) {
        endInterruption();
        return tick();
      }
      draw(in->renderer, in->content, in->settings);
      return true;
    }
  }
  return false;
}

void skip(int direction) {
  if (mode == Mode::kIdle || mode == Mode::kNothing) return;
  skippedInARow = 0;
  if (mode == Mode::kInterruption) {
    showingInterruption = nullptr;
    freeInterruptions(retiredInterruptions);
    retiredInterruptions = nullptr;
    // Forward: what would have followed. Back: the item it cut into.
    if (direction > 0 || resumeAfter < 0) move(resumeAfter, 1, true);
    else move(resumeAfter + 1, -1, true);
    return;
  }
  move(index, direction, true);
}

void pausedTick() { takeResults(); }

void resume() {
  startMs = millis();
  drawn = false;
}

void setWarning(bool on) {
  if (on != warning) drawn = false;  // redraw now, even content that doesn't move
  warning = on;
}

Summary summary() {
  Summary s;
  if (playlist && playlist->has_playlist) s.clock_24h = playlist->clock_24h;
  if (mode == Mode::kItem && playlist) copy(s.showing, sizeof s.showing, playlist->items[index].id);
  if (mode == Mode::kInterruption && showingInterruption) copy(s.showing, sizeof s.showing, showingInterruption->id);
  if (playlist && !playlist->has_playlist) {
    s.state = State::kNoPlaylist;
    snprintf(s.text, sizeof s.text, "no playlist: %s", playlist->reason);
  } else if (mode == Mode::kNothing && playlist && playlist->count == 0) {
    s.state = State::kEmptyPlaylist;
    snprintf(s.text, sizeof s.text, "%s", playlist->name);
  } else if (mode == Mode::kNothing) {
    s.state = State::kNothingToShow;
    snprintf(s.text, sizeof s.text, "%s: nothing to show", playlist ? playlist->name : "?");
  } else if (playlist) {
    s.state = State::kPlaying;
    snprintf(s.text, sizeof s.text, "%s: %s", playlist->screen_name, playlist->name);
  } else if (playlistStatus != 0 && playlistStatus != 200) {
    s.state = State::kError;
    if (playlistStatus == 401) snprintf(s.text, sizeof s.text, "token refused (401)");
    else snprintf(s.text, sizeof s.text, "%s", playlistError);
  } else {
    s.state = State::kLoading;
    snprintf(s.text, sizeof s.text, "loading playlist...");
  }
  return s;
}

}  // namespace player
