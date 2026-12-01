// The playlist player: what's on screen, for how long, and when interruptions cut in.
// Runs on core 1 (loop()); asks the network task (fetcher) for data and never waits on it.
//
// Follows the device loop in the API's docs/api.md:
//   - The playlist is fetched again when a cycle's last item starts, and taken up when
//     the next cycle begins. Brightness, time zone and clock format come with it.
//   - Each item's data is fetched while the item before it shows. At an item's start:
//     200 or 304 shows it; 503 skips it; 404 fetches the playlist again and skips; other
//     failures show the last good data if it's younger than max_stale_s, else skip.
//     Templates this firmware can't draw are skipped.
//   - Durations are kept exactly; when an item's data hasn't arrived yet, the last frame
//     stays up until it does (or the request times out).
//   - Interruptions cut in when due, skipping the item they interrupted, and repeat every
//     repeat_every_s until they expire; several take turns, soonest to expire first.
#pragma once

#include <stdint.h>

namespace player {

enum class State : uint8_t {
  kLoading,        // waiting for the first playlist
  kNoPlaylist,     // the screen has none (see text)
  kEmptyPlaylist,  // the playlist has no items this firmware can draw (text: its name)
  kNothingToShow,  // every item was skipped
  kError,          // the playlist couldn't be fetched (see text)
  kPlaying,
};

struct Summary {
  State state = State::kLoading;
  char text[128] = "";     // "Office: Everyday", the reason, or the error
  bool clock_24h = true;   // the screen's clock format, once a playlist has said
  char showing[24] = "";   // the item (itm_...) or interruption (int_...) on screen, if any
};

void begin();

// Call every loop(). Draws and returns true while it has something on screen; returns
// false when the status screen should be shown instead.
bool tick();

// Goes to the next item (1) or the one before (-1), for the full duration; ends an
// interruption that's showing. Does nothing while the status screen is up.
void skip(int direction);

// While something else has the display (setup mode), instead of tick(): takes up what's
// fetched without drawing. resume() then shows the current item from its start.
void pausedTick();
void resume();

Summary summary();

// Puts a small mark in the top-right corner of whatever plays, while what's on screen may
// be out of date (Wi-Fi or the API has been failing for a while). See problems.h.
void setWarning(bool on);

}  // namespace player
