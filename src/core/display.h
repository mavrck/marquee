// The panels, and a full-screen canvas in PSRAM to draw into.
//
// Everything is drawn into the canvas, then present() copies it to the panels in one go.
// A single panel buffer (no double buffering) leaves internal RAM for Wi-Fi and HTTPS,
// as in the Wi-Fi prototypes.
#pragma once

#include <stdint.h>

#include "../templates/mt_types.h"

namespace display {

// Starts the panels. False if there wasn't enough memory.
bool begin();

// Where to draw: cfg::kWidth x cfg::kHeight.
mt::Canvas& canvas();

// The canvas's full area.
mt::Rect area();

// Copies the canvas to the panels.
void present();

// 0-255; 0 turns the panels off.
void setBrightness(uint8_t value);
uint8_t brightness();

// The panels' real refresh rate, timed over 10 frames (the library's own figure is too
// high). 0 if it couldn't be measured.
float measureRefreshHz();

// The highest color bit shown only once a frame (see bit_weights.h).
int colorTransitionBit();

}  // namespace display
