// Just enough of Adafruit_GFX.h to run the components on a desktop computer: a 16-bit
// canvas that records pixels. The fonts (gfxfont.h, Fonts/, glcdfont.c) come from the real
// Adafruit GFX library.
#pragma once

#include <stdint.h>
#include <string.h>

#ifndef PROGMEM
#define PROGMEM
#endif

#include "gfxfont.h"

class GFXcanvas16 {
 public:
  GFXcanvas16(uint16_t w, uint16_t h) : w_(w), h_(h), buffer_(new uint16_t[w * h]) { fillScreen(0); }
  ~GFXcanvas16() { delete[] buffer_; }

  int16_t width() const { return w_; }
  int16_t height() const { return h_; }
  uint16_t* getBuffer() { return buffer_; }

  void drawPixel(int16_t x, int16_t y, uint16_t color) {
    if (x >= 0 && y >= 0 && x < w_ && y < h_) {
      buffer_[y * w_ + x] = color;
      lit_[y * w_ + x] = true;
    }
  }
  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
    for (int16_t yy = y; yy < y + h; yy++)
      for (int16_t xx = x; xx < x + w; xx++) drawPixel(xx, yy, color);
  }
  void fillScreen(uint16_t color) {
    for (int i = 0; i < w_ * h_; i++) buffer_[i] = color;
    memset(lit_, 0, sizeof lit_);
  }
  // Whether anything was drawn at x, y (black is a color too).
  bool lit(int16_t x, int16_t y) const { return lit_[y * w_ + x]; }

 private:
  uint16_t w_, h_;
  uint16_t* buffer_;
  bool lit_[256 * 256];
};
