#include "buttons.h"

#include <Arduino.h>

#include "../generated/config.h"

namespace buttons {
namespace {
Gestures gestures;
}

void begin() {
  pinMode(cfg::kButtonUp, INPUT_PULLUP);
  pinMode(cfg::kButtonDown, INPUT_PULLUP);
}

Event poll() {
  return gestures.update(digitalRead(cfg::kButtonUp) == LOW, digitalRead(cfg::kButtonDown) == LOW, millis());
}

}  // namespace buttons
