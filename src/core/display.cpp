#include "display.h"

#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>

#include "../generated/config.h"

namespace display {
namespace {

MatrixPanel_I2S_DMA* panels = nullptr;
mt::Canvas* frame = nullptr;
uint8_t level = cfg::kBrightness;

}  // namespace

bool begin() {
  HUB75_I2S_CFG::i2s_pins pins = MARQUEE_HUB75_PINS;
  HUB75_I2S_CFG config(cfg::kPanelWidth, cfg::kPanelHeight, cfg::kPanelsX, pins);
  config.double_buff = false;  // leaves internal RAM for Wi-Fi and HTTPS
  panels = new MatrixPanel_I2S_DMA(config);
  if (!panels->begin()) return false;
  panels->setBrightness8(level);
  panels->clearScreen();

  // 256 x 64 x 2 bytes = 32 KB; large allocations like this land in PSRAM.
  frame = new mt::Canvas(cfg::kWidth, cfg::kHeight);
  return frame->getBuffer() != nullptr;
}

mt::Canvas& canvas() { return *frame; }

mt::Rect area() { return mt::Rect{0, 0, (int16_t)cfg::kWidth, (int16_t)cfg::kHeight}; }

void present() {
  if (level == 0) return;  // panels off: nothing to show
  panels->drawRGBBitmap(0, 0, frame->getBuffer(), cfg::kWidth, cfg::kHeight);
}

void setBrightness(uint8_t value) {
  if (value == level) return;
  level = value;
  panels->setBrightness8(value);
  if (value == 0) panels->clearScreen();
}

uint8_t brightness() { return level; }

}  // namespace display
