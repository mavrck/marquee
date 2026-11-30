#include "shapes.h"

namespace shapes {
namespace {

template <typename T>
void swap(T& a, T& b) {
  T t = a;
  a = b;
  b = t;
}

int32_t absolute(int32_t v) { return v < 0 ? -v : v; }

}  // namespace

void Shapes::plot(int32_t x, int32_t y, uint16_t color) {
  if (x >= clip_.x && x < clip_.x + clip_.w && y >= clip_.y && y < clip_.y + clip_.h && x >= 0 && y >= 0 &&
      x < canvas_.width() && y < canvas_.height()) {
    canvas_.drawPixel(static_cast<int16_t>(x), static_cast<int16_t>(y), color);
  }
}

void Shapes::hline(int32_t x, int32_t y, int32_t w, uint16_t color) {
  for (int32_t i = 0; i < w; i++) plot(x + i, y, color);
}

void Shapes::vline(int32_t x, int32_t y, int32_t h, uint16_t color) {
  for (int32_t i = 0; i < h; i++) plot(x, y + i, color);
}

void Shapes::fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color) {
  for (int32_t yy = y; yy < y + h; yy++) hline(x, yy, w, color);
}

void Shapes::line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t color) {
  const bool steep = absolute(y1 - y0) > absolute(x1 - x0);
  if (steep) {
    swap(x0, y0);
    swap(x1, y1);
  }
  if (x0 > x1) {
    swap(x0, x1);
    swap(y0, y1);
  }
  const int32_t dx = x1 - x0, dy = absolute(y1 - y0);
  int32_t err = dx / 2;
  const int32_t ystep = y0 < y1 ? 1 : -1;
  for (; x0 <= x1; x0++) {
    if (steep) plot(y0, x0, color);
    else plot(x0, y0, color);
    err -= dy;
    if (err < 0) {
      y0 += ystep;
      err += dx;
    }
  }
}

void Shapes::circle(int32_t x0, int32_t y0, int32_t r, uint16_t color) {
  int32_t f = 1 - r, ddx = 1, ddy = -2 * r, x = 0, y = r;
  plot(x0, y0 + r, color);
  plot(x0, y0 - r, color);
  plot(x0 + r, y0, color);
  plot(x0 - r, y0, color);
  while (x < y) {
    if (f >= 0) {
      y--;
      ddy += 2;
      f += ddy;
    }
    x++;
    ddx += 2;
    f += ddx;
    plot(x0 + x, y0 + y, color);
    plot(x0 - x, y0 + y, color);
    plot(x0 + x, y0 - y, color);
    plot(x0 - x, y0 - y, color);
    plot(x0 + y, y0 + x, color);
    plot(x0 - y, y0 + x, color);
    plot(x0 + y, y0 - x, color);
    plot(x0 - y, y0 - x, color);
  }
}

void Shapes::fillCircle(int32_t x0, int32_t y0, int32_t r, uint16_t color) {
  vline(x0, y0 - r, 2 * r + 1, color);
  fillHelper(x0, y0, r, 3, 0, color);
}

void Shapes::fillHelper(int32_t x0, int32_t y0, int32_t r, uint8_t corners, int32_t delta, uint16_t color) {
  int32_t f = 1 - r, ddx = 1, ddy = -2 * r, x = 0, y = r;
  int32_t px = x, py = y;
  delta++;
  while (x < y) {
    if (f >= 0) {
      y--;
      ddy += 2;
      f += ddy;
    }
    x++;
    ddx += 2;
    f += ddx;
    if (x < y + 1) {
      if (corners & 1) vline(x0 + x, y0 - y, 2 * y + delta, color);
      if (corners & 2) vline(x0 - x, y0 - y, 2 * y + delta, color);
    }
    if (y != py) {
      if (corners & 1) vline(x0 + py, y0 - px, 2 * px + delta, color);
      if (corners & 2) vline(x0 - py, y0 - px, 2 * px + delta, color);
      py = y;
    }
    px = x;
  }
}

void Shapes::fillRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t color) {
  const int32_t most = (w < h ? w : h) / 2;
  if (r > most) r = most;
  fillRect(x + r, y, w - 2 * r, h, color);
  fillHelper(x + w - r - 1, y + r, r, 1, h - 2 * r - 1, color);
  fillHelper(x + r, y + r, r, 2, h - 2 * r - 1, color);
}

void Shapes::fillTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint16_t color) {
  if (y0 > y1) {
    swap(y0, y1);
    swap(x0, x1);
  }
  if (y1 > y2) {
    swap(y2, y1);
    swap(x2, x1);
  }
  if (y0 > y1) {
    swap(y0, y1);
    swap(x0, x1);
  }
  if (y0 == y2) {
    int32_t a = x0, b = x0;
    if (x1 < a) a = x1;
    else if (x1 > b) b = x1;
    if (x2 < a) a = x2;
    else if (x2 > b) b = x2;
    hline(a, y0, b - a + 1, color);
    return;
  }
  const int32_t dx01 = x1 - x0, dy01 = y1 - y0, dx02 = x2 - x0, dy02 = y2 - y0, dx12 = x2 - x1, dy12 = y2 - y1;
  int32_t sa = 0, sb = 0;
  const int32_t last = y1 == y2 ? y1 : y1 - 1;
  int32_t y = y0;
  for (; y <= last; y++) {
    int32_t a = x0 + sa / dy01, b = x0 + sb / dy02;
    sa += dx01;
    sb += dx02;
    if (a > b) swap(a, b);
    hline(a, y, b - a + 1, color);
  }
  sa = dx12 * (y - y1);
  sb = dx02 * (y - y0);
  for (; y <= y2; y++) {
    int32_t a = x1 + sa / dy12, b = x0 + sb / dy02;
    sa += dx12;
    sb += dx02;
    if (a > b) swap(a, b);
    hline(a, y, b - a + 1, color);
  }
}

}  // namespace shapes
