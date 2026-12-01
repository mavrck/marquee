// How long each color bit should light, so that bit n+1 gives twice the light of bit n.
//
// To refresh faster, the matrix library shows bits 0 to T (its "transition bit") once each
// per row, all for the same time, and repeats only the ones above: bit T+1 is shown 2
// times, T+2 4 times and so on. Left like that, dark colors come out far too bright, and
// some brighter values darker than lower ones. Bits under T need a shorter time: half of
// bit T's for T-1, a quarter for T-2...
//
// A bit lights the panel while the next one's data is being sent, so the time bit n lights
// is set by the output-enable window in buffer n+1. Buffers 1 to T are sent once per row,
// so shortening those shortens exactly bits 0 to T-1.
//
// Plain logic, tested on a desktop computer (tests/host/status_test.cpp).
#pragma once

#include <stdint.h>

namespace bit_weights {

// Pixel clocks that buffer should light for, when a full-length window is `full`.
inline int32_t window(int32_t buffer, int32_t transition_bit, int32_t full) {
  if (buffer < 1 || buffer > transition_bit) return full;
  const int32_t shift = transition_bit - (buffer - 1);
  return (full + (1 << shift) / 2) >> shift;
}

// How many times a frame sends each row: the refresh is clock / (width * rows * passes).
inline int32_t passes(int32_t depth, int32_t transition_bit) {
  return transition_bit + (1 << (depth - transition_bit)) - 1;
}

// The level that keeps white as bright as it would be with no window shortened.
inline uint8_t compensated(uint8_t level, int32_t depth, int32_t transition_bit) {
  // Light, in 1/256ths of a pass: the shortened bits (T-1 down to 0) and the full ones.
  int32_t light = 0;
  for (int32_t bit = 0; bit < transition_bit; bit++) light += 256 >> (transition_bit - bit);
  light += 256 * ((1 << (depth - transition_bit)) - 1);
  const int32_t full = 256 * passes(depth, transition_bit);
  const int32_t out = (level * full + light / 2) / light;
  return out > 255 ? 255 : static_cast<uint8_t>(out);
}

// level at percent, but never off unless level is.
inline uint8_t scaled(uint8_t level, int32_t percent) {
  const int32_t out = (level * percent + 50) / 100;
  return level > 0 && out < 1 ? 1 : static_cast<uint8_t>(out);
}

}  // namespace bit_weights
