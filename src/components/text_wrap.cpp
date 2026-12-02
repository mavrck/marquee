// text.wrap@1: word-wrapped text, centered vertically, in the largest font that fits in
// max_lines (from the top when none does).
// text.scroll_up@1: the same wrapping; text that doesn't fit scrolls up, then stops at its end.

#include <string.h>

#include "../templates/mt_components.h"
#include "text.h"

namespace mt {
namespace {

constexpr int32_t kLineGap = 2;
constexpr size_t kMaxWords = 256;
constexpr size_t kMaxLines = 128;

struct Word {
  uint16_t start, len;
};
struct Line {
  uint16_t first, last;  // words first..last, joined by single spaces
  int32_t width;
};

// Shared by both components (drawing happens on one task only).
Word words[kMaxWords];
Line lines[kMaxLines];

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }

size_t splitWords(const char* s, Word* out) {
  size_t n = 0;
  for (size_t i = 0; s[i] && n < kMaxWords;) {
    while (s[i] && isSpace(s[i])) i++;
    if (!s[i]) break;
    const size_t start = i;
    while (s[i] && !isSpace(s[i])) i++;
    out[n++] = {static_cast<uint16_t>(start), static_cast<uint16_t>(i - start)};
  }
  return n;
}

// Greedy wrap: add words to the line while it fits; a word too wide on its own still gets
// a line (and the font then doesn't fit).
size_t wrap(Font role, const char* s, const Word* ws, size_t word_count, int32_t max_width, Line* out) {
  const int32_t space = text::width(role, " ", 1);
  size_t n = 0;
  bool open = false;
  Line current{};
  for (size_t i = 0; i < word_count; i++) {
    const int32_t w = text::width(role, s + ws[i].start, ws[i].len);
    if (open && current.width + space + w > max_width) {
      if (n < kMaxLines) out[n++] = current;
      open = false;
    }
    if (!open) {
      current = {static_cast<uint16_t>(i), static_cast<uint16_t>(i), w};
      open = true;
    } else {
      current.last = static_cast<uint16_t>(i);
      current.width += space + w;
    }
  }
  if (open && n < kMaxLines) out[n++] = current;
  return n;
}

struct Fitted {
  Font role;
  size_t line_count;
  int32_t height;
  bool fits;
};

// Wraps s in each font from font to min_font until one fits (in max_lines, unless limit_lines is false).
Fitted fit(const char* s, size_t word_count, int32_t w, int32_t h, Font font, Font min_font, bool limit_lines,
           int32_t max_lines) {
  Font roles[8];
  const uint8_t count = text::candidates(font, true, min_font, roles);
  Fitted f{roles[0], 0, 0, false};
  for (uint8_t r = 0; r < count; r++) {
    f.role = roles[r];
    const text::Metrics m = text::metrics(f.role);
    f.line_count = wrap(f.role, s, words, word_count, w, lines);
    const int32_t n = static_cast<int32_t>(f.line_count);
    f.height = n * (m.cap + m.descent) + (n - 1) * kLineGap;
    bool widths_fit = true;
    for (size_t i = 0; i < f.line_count; i++) widths_fit = widths_fit && lines[i].width <= w;
    f.fits = (!limit_lines || n <= max_lines) && f.height <= h && widths_fit;
    if (f.fits) break;
  }
  return f;
}

void drawLines(Canvas& canvas, const Rect& area, const Frame& frame, const char* s, const Fitted& f, int32_t top,
               bool center, uint16_t color) {
  const text::Metrics m = text::metrics(f.role);
  const int32_t pitch = m.cap + m.descent + kLineGap;
  const Rect clip = intersect(area, frame.clip);
  const int32_t space = text::width(f.role, " ", 1);
  for (size_t i = 0; i < f.line_count; i++) {
    int32_t x = center ? area.x + text::floorDiv(area.w - lines[i].width, 2) : area.x;
    const int32_t cap_top = top + static_cast<int32_t>(i) * pitch;
    for (uint16_t k = lines[i].first; k <= lines[i].last; k++) {
      text::draw(canvas, f.role, x, cap_top, s + words[k].start, words[k].len, color, clip);
      x += text::width(f.role, s + words[k].start, words[k].len) + space;
    }
  }
}

}  // namespace

void draw_text_wrap(Canvas& canvas, const Rect& area, const TextWrapProps& p, const Frame& frame) {
  const char* s = p.text ? p.text : "";
  const Fitted f = fit(s, splitWords(s, words), area.w, area.h, p.font, p.min_font, true, p.max_lines);
  // Centered; when even the smallest font doesn't fit, from the top, so the end is cut.
  const int32_t top = f.fits ? area.y + text::floorDiv(area.h - f.height, 2) : area.y;
  drawLines(canvas, area, frame, s, f, top, p.align == TextWrapAlign::kCenter, p.color);
}

void draw_text_scroll_up(Canvas& canvas, const Rect& area, const TextScrollUpProps& p, const Frame& frame) {
  const char* s = p.text ? p.text : "";
  const Fitted f = fit(s, splitWords(s, words), area.w, area.h, p.font, p.min_font, false, 0);
  int32_t top;
  if (f.fits) {
    top = area.y + text::floorDiv(area.h - f.height, 2);
  } else {
    // From the top: wait, then move up until the last line reaches the bottom.
    const int64_t waited = static_cast<int64_t>(frame.elapsed_ms) - p.hold_ms;
    const int64_t moved = waited > 0 ? waited * p.speed_px_s / 1000 : 0;
    const int32_t most = f.height > area.h ? f.height - area.h : 0;
    top = area.y - static_cast<int32_t>(moved < most ? moved : most);
  }
  drawLines(canvas, area, frame, s, f, top, p.align == TextScrollUpAlign::kCenter, p.color);
}

}  // namespace mt
