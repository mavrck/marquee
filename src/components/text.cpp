#include "text.h"

#include <string.h>

// The Adafruit GFX built-in 5 x 7 font: `font`, 5 column bytes per character, bit 0 at
// the top. Adafruit_GFX.cpp keeps its copy private, so include our own.
#include <glcdfont.c>

#include "../templates/mt_theme.h"

namespace text {
namespace {

constexpr int16_t kBuiltinAdvance = 6;
constexpr Metrics kBuiltin = {7, 1};

const GFXglyph* glyph(const GFXfont* f, char ch) {
  uint8_t c = static_cast<uint8_t>(ch);
  if (c < f->first || c > f->last) c = '?';
  return &f->glyph[c - f->first];
}

inline void plot(mt::Canvas& canvas, int32_t x, int32_t y, uint16_t color, const mt::Rect& clip) {
  if (x >= clip.x && x < clip.x + clip.w && y >= clip.y && y < clip.y + clip.h) {
    canvas.drawPixel(x, y, color);
  }
}

}  // namespace

Metrics metrics(mt::Font role) {
  static Metrics cache[8];
  static bool known[8] = {};
  const uint8_t i = static_cast<uint8_t>(role) & 7;
  if (known[i]) return cache[i];

  const GFXfont* f = mt::font(role);
  Metrics m = kBuiltin;
  if (f != nullptr) {
    m.cap = glyph(f, 'H')->height;
    m.descent = 0;
    for (uint16_t c = f->first; c <= f->last; c++) {
      const GFXglyph& g = f->glyph[c - f->first];
      const int16_t below = g.yOffset + g.height;
      if (below > m.descent) m.descent = below;
    }
  }
  cache[i] = m;
  known[i] = true;
  return m;
}

int32_t width(mt::Font role, const char* s, size_t n) {
  const GFXfont* f = mt::font(role);
  if (f == nullptr) return static_cast<int32_t>(n) * kBuiltinAdvance;
  int32_t w = 0;
  for (size_t i = 0; i < n; i++) w += glyph(f, s[i])->xAdvance;
  return w;
}

int32_t width(mt::Font role, const char* s) { return width(role, s, strlen(s)); }

void draw(mt::Canvas& canvas, mt::Font role, int32_t x, int32_t cap_top, const char* s, size_t n,
          uint16_t color, const mt::Rect& clip) {
  const GFXfont* f = mt::font(role);
  if (f == nullptr) {
    for (size_t i = 0; i < n; i++, x += kBuiltinAdvance) {
      if (x >= clip.x + clip.w) break;
      if (x + kBuiltinAdvance <= clip.x) continue;
      const uint8_t c = static_cast<uint8_t>(s[i]);
      for (int col = 0; col < 5; col++) {
        const uint8_t bits = ::font[c * 5 + col];
        for (int row = 0; row < 8; row++) {
          if (bits & (1 << row)) plot(canvas, x + col, cap_top + row, color, clip);
        }
      }
    }
    return;
  }

  const int32_t baseline = cap_top + metrics(role).cap;
  for (size_t i = 0; i < n; i++) {
    const GFXglyph* g = glyph(f, s[i]);
    if (x + g->xOffset >= clip.x + clip.w) break;  // this glyph and the rest start past the edge
    if (x + g->xOffset + g->width > clip.x) {
      const uint8_t* bitmap = f->bitmap + g->bitmapOffset;
      uint8_t bits = 0;
      uint16_t bit = 0;
      for (int yy = 0; yy < g->height; yy++) {
        for (int xx = 0; xx < g->width; xx++, bit++) {
          if ((bit & 7) == 0) bits = bitmap[bit >> 3];
          if (bits & 0x80) plot(canvas, x + g->xOffset + xx, baseline + g->yOffset + yy, color, clip);
          bits <<= 1;
        }
      }
    }
    x += g->xAdvance;
  }
}

bool fitsHeight(const Metrics& m, int32_t height) { return m.cap + m.descent <= height; }

int32_t lineTop(const mt::Rect& area, const Metrics& m) {
  int32_t top = area.y + floorDiv(area.h - m.cap, 2);
  const int32_t lowest = area.y + area.h - m.cap - m.descent;
  if (top > lowest) top = lowest;
  if (top < area.y) top = area.y;
  return top;
}

uint8_t candidates(mt::Font font, bool has_min, mt::Font min_font, mt::Font out[8]) {
  const int hi = static_cast<int>(font);
  const int lo = static_cast<int>(min_font);
  if (!has_min || lo >= hi) {
    out[0] = font;
    return 1;
  }
  uint8_t n = 0;
  for (int r = hi; r >= lo && n < 8; r--) out[n++] = static_cast<mt::Font>(r);
  return n;
}

}  // namespace text
