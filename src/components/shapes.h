// Lines, circles, rounded rectangles and triangles, clipped to a rectangle. Adafruit GFX's
// algorithms, written out here so the previewer (marquee_templates/preview.py, Shapes) can
// do exactly the same and tests/host can check both light the same pixels.
#pragma once

#include <stdint.h>

#include "../templates/mt_types.h"

namespace shapes {

class Shapes {
 public:
  Shapes(mt::Canvas& canvas, const mt::Rect& clip) : canvas_(canvas), clip_(clip) {}

  void plot(int32_t x, int32_t y, uint16_t color);
  void hline(int32_t x, int32_t y, int32_t w, uint16_t color);
  void vline(int32_t x, int32_t y, int32_t h, uint16_t color);
  void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color);
  void line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t color);
  void circle(int32_t x0, int32_t y0, int32_t r, uint16_t color);
  void fillCircle(int32_t x0, int32_t y0, int32_t r, uint16_t color);
  void fillRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t color);
  void fillTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint16_t color);

 private:
  void fillHelper(int32_t x0, int32_t y0, int32_t r, uint8_t corners, int32_t delta, uint16_t color);

  mt::Canvas& canvas_;
  mt::Rect clip_;
};

}  // namespace shapes
