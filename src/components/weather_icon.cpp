// weather.icon@1: the weather_arduino icons, drawn in a 64-unit square scaled to fit the
// area, moving with the time since the item started. The previewer (preview.WeatherIcon)
// draws the same, step for step, with the same integer maths.

#include "../templates/mt_components.h"
#include "shapes.h"

namespace mt {
namespace {

enum class Sky : uint8_t { kClear, kPartly, kOvercast, kFog, kRain, kThunder, kSnow };

Sky skyFor(WeatherIconCondition c) {
  switch (c) {
    case WeatherIconCondition::kClear: return Sky::kClear;
    case WeatherIconCondition::kMostlyClear:
    case WeatherIconCondition::kPartlyCloudy: return Sky::kPartly;
    case WeatherIconCondition::kFog: return Sky::kFog;
    case WeatherIconCondition::kDrizzle:
    case WeatherIconCondition::kRain:
    case WeatherIconCondition::kHeavyRain:
    case WeatherIconCondition::kFreezingRain: return Sky::kRain;
    case WeatherIconCondition::kThunderstorm: return Sky::kThunder;
    case WeatherIconCondition::kSnow:
    case WeatherIconCondition::kHeavySnow: return Sky::kSnow;
    default: return Sky::kOvercast;
  }
}

struct Rgb {
  uint8_t r, g, b;
};
constexpr Rgb kRay{255, 150, 0}, kSun{255, 190, 0}, kSunCore{255, 225, 80}, kMoon{255, 240, 190},
    kStar{255, 255, 220}, kWhite{235, 240, 255}, kWhiteShade{140, 150, 175}, kGrey{150, 155, 170},
    kGreyShade{80, 85, 100}, kStorm{95, 95, 115}, kStormShade{50, 50, 65}, kFogLine{170, 175, 185},
    kDrop{90, 170, 255}, kBolt{255, 230, 60}, kFlake{240, 245, 255}, kFlakeDim{120, 130, 150};

uint16_t color(const Rgb& c, int32_t k = 1024) { return rgb565(c.r * k / 1024, c.g * k / 1024, c.b * k / 1024); }

struct Star {
  int8_t x, y, big;
};
constexpr Star kStars[] = {{50, 10, 1}, {8, 12, 0}, {56, 30, 0}, {44, 50, 1}, {12, 52, 0}, {30, 6, 0}, {58, 46, 0}, {4, 36, 0}};

class Icon {
 public:
  Icon(Canvas& canvas, const Rect& area, const Rect& clip, int64_t t)
      : s_(canvas, clip), t_(t) {
    size_ = area.w < area.h ? area.w : area.h;
    ox_ = area.x + (area.w - size_) / 2;
    oy_ = area.y + (area.h - size_) / 2;
  }

  void draw(Sky sky, bool day) {
    const int32_t drift = rdiv(5 * isin(at(24)), 2048);
    const uint16_t white = color(kWhite), whiteShade = color(kWhiteShade);
    const uint16_t grey = color(kGrey), greyShade = color(kGreyShade);
    switch (sky) {
      case Sky::kClear:
        if (day) sun(32, 32, 12);
        else {
          stars();
          moon(30, 32, 15);
        }
        break;
      case Sky::kPartly:
        if (day) sun(24, 22, 9);
        else {
          stars();
          moon(23, 22, 11);
        }
        cloud(34 + drift, 40, white, whiteShade);
        break;
      case Sky::kOvercast:
        cloud(24 - drift, 24, grey, greyShade);
        cloud(36 + drift, 38, white, whiteShade);
        break;
      case Sky::kFog:
        cloud(32 + drift, 22, grey, greyShade);
        for (int32_t i = 0; i < 3; i++) {
          const int32_t y = 40 + i * 6;
          for (int32_t x = 8 - static_cast<int32_t>((t_ * 6 / 1000 + i * 5) % 10); x < 58; x += 10) {
            const int32_t x0 = x > 8 ? x : 8;
            int32_t x1 = x + 7 > 8 ? x + 7 : 8;
            if (x1 > 56) x1 = 56;
            s_.hline(X(x0), Y(y), X(x1) - X(x0), color(kFogLine));
          }
        }
        break;
      case Sky::kRain:
      case Sky::kThunder:
        for (int32_t i = 0; i < 6; i++) {
          const int32_t x = 16 + i * 6;
          const int32_t y = 36 + static_cast<int32_t>((t_ * 30 / 1000 + i * 7) % 22);
          s_.line(X(x), Y(y), X(x - 1), Y(y + 3), color(kDrop));
        }
        if (sky == Sky::kThunder) {
          const int64_t phase = t_ % 3000;
          if (phase < 120 || (phase > 220 && phase < 300)) {
            const uint16_t bolt = color(kBolt);
            s_.fillTriangle(X(34), Y(30), X(26), Y(46), X(33), Y(44), bolt);
            s_.fillTriangle(X(33), Y(42), X(40), Y(42), X(29), Y(60), bolt);
          }
          cloud(32 + drift, 24, color(kStorm), color(kStormShade));
        } else {
          cloud(32 + drift, 24, grey, greyShade);
        }
        break;
      case Sky::kSnow:
        for (int32_t i = 0; i < 7; i++) {
          const int32_t fall = static_cast<int32_t>((t_ * 9 + i * 4700) / 1000 % 24);
          const int32_t x = 13 + i * 6 + rdiv(3 * isin(at(61) + i * 41), 2048);
          const int32_t px = X(x), py = Y(36 + fall);
          s_.plot(px, py, color(kFlake));
          if (i % 2 == 0) {
            s_.plot(px - 1, py, color(kFlakeDim));
            s_.plot(px + 1, py, color(kFlakeDim));
          }
        }
        cloud(32 + drift, 24, white, whiteShade);
        break;
    }
  }

 private:
  int32_t X(int32_t v) const { return ox_ + floor_div(v * size_, 64); }
  int32_t Y(int32_t v) const { return oy_ + floor_div(v * size_, 64); }
  int32_t R(int32_t v) const {
    const int32_t r = floor_div(v * size_, 64);
    return r > 1 ? r : 1;
  }
  // An angle that turns `units` 1/256ths of a turn a second (only its low 8 bits matter).
  int32_t at(int32_t units) const { return static_cast<int32_t>(t_ * units / 1000); }

  void circle(int32_t cx, int32_t cy, int32_t r, uint16_t c) { s_.fillCircle(X(cx), Y(cy), R(r), c); }

  void roundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t c) {
    const int32_t x0 = X(x), y0 = Y(y);
    const int32_t pw = X(x + w) - x0, ph = Y(y + h) - y0;
    s_.fillRoundRect(x0, y0, pw > 1 ? pw : 1, ph > 1 ? ph : 1, R(r), c);
  }

  void sun(int32_t cx, int32_t cy, int32_t r) {
    const int32_t spin = at(14);
    for (int32_t i = 0; i < 12; i++) {
      const int32_t a = spin + i * 64 / 3;
      const int32_t length = r + 6 + rdiv(2 * isin(at(81) + i * 41), 1024);
      s_.line(X(cx + rdiv((r + 3) * icos(a), 1024)), Y(cy + rdiv((r + 3) * isin(a), 1024)),
              X(cx + rdiv(length * icos(a), 1024)), Y(cy + rdiv(length * isin(a), 1024)), color(kRay));
    }
    circle(cx, cy, r, color(kSun));
    circle(cx - r / 4, cy - r / 4, r * 2 / 3, color(kSunCore));
  }

  void moon(int32_t cx, int32_t cy, int32_t r) {
    circle(cx, cy, r, color(kMoon));
    circle(cx + r / 2 + 1, cy - r / 3, r - 1, 0);  // bite out a crescent
  }

  void stars() {
    for (int32_t i = 0; i < 8; i++) {
      const Star& star = kStars[i];
      const int32_t k = 358 + 666 * (1024 + isin(at(53 + 15 * i) + i * 86)) / 2048;
      const int32_t px = X(star.x), py = Y(star.y);
      s_.plot(px, py, color(kStar, k));
      if (star.big) {
        const uint16_t dim = color(kStar, k * 4 / 10);
        s_.plot(px - 1, py, dim);
        s_.plot(px + 1, py, dim);
        s_.plot(px, py - 1, dim);
        s_.plot(px, py + 1, dim);
      }
    }
  }

  void cloud(int32_t cx, int32_t cy, uint16_t body, uint16_t shade) {
    roundRect(cx - 16, cy + 1, 34, 10, 5, shade);
    circle(cx - 8, cy + 3, 7, shade);
    circle(cx + 2, cy - 2, 10, shade);
    circle(cx + 11, cy + 3, 7, shade);
    roundRect(cx - 16, cy, 32, 9, 4, body);
    circle(cx - 8, cy + 2, 6, body);
    circle(cx + 1, cy - 3, 9, body);
    circle(cx + 10, cy + 2, 6, body);
  }

  shapes::Shapes s_;
  int64_t t_;
  int32_t size_, ox_, oy_;
};

}  // namespace

void draw_weather_icon(Canvas& canvas, const Rect& area, const WeatherIconProps& p, const Frame& frame) {
  Icon(canvas, area, intersect(area, frame.clip), p.animate ? frame.elapsed_ms : 0).draw(skyFor(p.condition), p.is_day);
}

}  // namespace mt
