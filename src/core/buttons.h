// The board's UP and DOWN buttons (to ground, no external pull-ups): a tap on either, or
// holding both. A tap counts when the button is let go, so that pressing both isn't a tap.
#pragma once

#include <stdint.h>

namespace buttons {

constexpr uint32_t kSettleMs = 12;       // a reading must last this long to count
constexpr uint32_t kHoldBothMs = 5000;

enum class Event : uint8_t { kNone, kUp, kDown, kHeldBoth };

class Debounced {
 public:
  // Returns whether it's down.
  bool update(bool reading, uint32_t now_ms) {
    if (reading != reading_) {
      reading_ = reading;
      since_ms_ = now_ms;
    }
    if (now_ms - since_ms_ >= kSettleMs) down_ = reading_;
    return down_;
  }

 private:
  bool reading_ = false, down_ = false;
  uint32_t since_ms_ = 0;
};

// Plain logic, tested on a desktop computer (tests/host/status_test.cpp).
class Gestures {
 public:
  Event update(bool up_reading, bool down_reading, uint32_t now_ms) {
    const bool up = up_.update(up_reading, now_ms), down = down_.update(down_reading, now_ms);
    Event event = Event::kNone;
    if (up && down && !both_) {
      both_ = true;
      timing_ = true;
      both_since_ms_ = now_ms;
    }
    if (both_) {  // no taps until both have been let go
      if (!up || !down) timing_ = false;
      if (timing_ && now_ms - both_since_ms_ >= kHoldBothMs) {
        timing_ = false;
        event = Event::kHeldBoth;
      }
      if (!up && !down) both_ = false;
    } else if (was_up_ && !up) {
      event = Event::kUp;
    } else if (was_down_ && !down) {
      event = Event::kDown;
    }
    was_up_ = up;
    was_down_ = down;
    return event;
  }

 private:
  Debounced up_, down_;
  bool was_up_ = false, was_down_ = false, both_ = false, timing_ = false;
  uint32_t both_since_ms_ = 0;
};

void begin();

// Call every loop().
Event poll();

}  // namespace buttons
