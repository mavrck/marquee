// Text drawing shared by the text components, following "Fitting text" in
// marquee-templates' components.yaml. The previewer (marquee_templates/preview.py) draws
// the same way, and tests/host checks the two agree pixel for pixel.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "../templates/mt_types.h"

namespace text {

struct Metrics {
  int16_t cap;      // height of a capital (H)
  int16_t descent;  // how far glyphs reach below the baseline
};

Metrics metrics(mt::Font role);

// Width in pixels of the first n characters of s.
int32_t width(mt::Font role, const char* s, size_t n);
int32_t width(mt::Font role, const char* s);

// Draws n characters with the capitals' top at cap_top, clipped to clip.
void draw(mt::Canvas& canvas, mt::Font role, int32_t x, int32_t cap_top, const char* s, size_t n,
          uint16_t color, const mt::Rect& clip);

bool fitsHeight(const Metrics& m, int32_t height);

// Where a line's capitals go in area: centered, moved up if needed so the descent stays inside.
int32_t lineTop(const mt::Rect& area, const Metrics& m);

// Fonts to try, from font down to min_font (just font without one). Returns how many.
uint8_t candidates(mt::Font font, bool has_min, mt::Font min_font, mt::Font out[8]);

// Division rounding down (toward minus infinity), as Python's // does.
inline int32_t floorDiv(int32_t a, int32_t b) {
  int32_t q = a / b;
  return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

}  // namespace text
