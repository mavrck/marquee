// text.wrap@1: word-wrapped text, centered vertically, in the largest font that fits in
// max_lines (from the top when none does).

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

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }

size_t splitWords(const char* s, Word* words) {
  size_t n = 0;
  for (size_t i = 0; s[i] && n < kMaxWords;) {
    while (s[i] && isSpace(s[i])) i++;
    if (!s[i]) break;
    const size_t start = i;
    while (s[i] && !isSpace(s[i])) i++;
    words[n++] = {static_cast<uint16_t>(start), static_cast<uint16_t>(i - start)};
  }
  return n;
}

// Greedy wrap: add words to the line while it fits; a word too wide on its own still gets
// a line (and the font then doesn't fit).
size_t wrap(Font role, const char* s, const Word* words, size_t word_count, int32_t max_width, Line* lines) {
  const int32_t space = text::width(role, " ", 1);
  size_t n = 0;
  bool open = false;
  Line current{};
  for (size_t i = 0; i < word_count; i++) {
    const int32_t w = text::width(role, s + words[i].start, words[i].len);
    if (open && current.width + space + w > max_width) {
      if (n < kMaxLines) lines[n++] = current;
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
  if (open && n < kMaxLines) lines[n++] = current;
  return n;
}

}  // namespace

void draw_text_wrap(Canvas& canvas, const Rect& area, const TextWrapProps& p, const Frame& frame) {
  const char* s = p.text ? p.text : "";
  static Word words[kMaxWords];
  static Line lines[kMaxLines];
  const size_t word_count = splitWords(s, words);

  Font roles[8];
  const uint8_t count = text::candidates(p.font, true, p.min_font, roles);
  Font role = roles[0];
  size_t line_count = 0;
  int32_t height = 0;
  bool fits = false;
  for (uint8_t r = 0; r < count; r++) {
    role = roles[r];
    const text::Metrics m = text::metrics(role);
    line_count = wrap(role, s, words, word_count, area.w, lines);
    height = static_cast<int32_t>(line_count) * (m.cap + m.descent) + (static_cast<int32_t>(line_count) - 1) * kLineGap;
    bool widths_fit = true;
    for (size_t i = 0; i < line_count; i++) widths_fit = widths_fit && lines[i].width <= area.w;
    fits = static_cast<int32_t>(line_count) <= p.max_lines && height <= area.h && widths_fit;
    if (fits) break;
  }

  const text::Metrics m = text::metrics(role);
  const int32_t pitch = m.cap + m.descent + kLineGap;
  // Centered; when even the smallest font doesn't fit, from the top, so the end is cut.
  const int32_t top = fits ? area.y + text::floorDiv(area.h - height, 2) : area.y;
  const Rect clip = intersect(area, frame.clip);
  const int32_t space = text::width(role, " ", 1);
  for (size_t i = 0; i < line_count; i++) {
    int32_t x = p.align == TextWrapAlign::kCenter ? area.x + text::floorDiv(area.w - lines[i].width, 2) : area.x;
    const int32_t cap_top = top + static_cast<int32_t>(i) * pitch;
    for (uint16_t k = lines[i].first; k <= lines[i].last; k++) {
      text::draw(canvas, role, x, cap_top, s + words[k].start, words[k].len, p.color, clip);
      x += text::width(role, s + words[k].start, words[k].len) + space;
    }
  }
}

}  // namespace mt
