#include "display.h"

#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <soc/gdma_struct.h>  // the DMA engine's end-of-frame flag

#include "../generated/config.h"
#include "bit_weights.h"

// The matrix library keeps its buffers and transition bit private, and has no way to set
// each bit's light time. Explicit instantiations may name private members.
namespace {
template <typename Tag, typename Tag::Type kMember>
struct Expose {
  friend typename Tag::Type memberOf(Tag) { return kMember; }
};
struct Buffers {
  using Type = frameStruct (MatrixPanel_I2S_DMA::*)[2];
  friend Type memberOf(Buffers);
};
struct TransitionBit {
  using Type = int MatrixPanel_I2S_DMA::*;
  friend Type memberOf(TransitionBit);
};
template struct Expose<Buffers, &MatrixPanel_I2S_DMA::frame_buffer>;
template struct Expose<TransitionBit, &MatrixPanel_I2S_DMA::lsbMsbTransitionBit>;
}  // namespace

namespace display {
namespace {

MatrixPanel_I2S_DMA* panels = nullptr;
mt::Canvas* frame = nullptr;
uint8_t level = cfg::kBrightness;

int32_t transitionBit() { return panels->*memberOf(TransitionBit()); }
int32_t depth() { return panels->getCfg().getPixelColorDepthBits(); }

// Sets the brightness, then shortens the low bits' light time (see bit_weights.h). White
// stays as bright as the library would make it, times the configured scale.
void applyBrightness(uint8_t value) {
  const int32_t t = transitionBit();
  const uint8_t scaled = bit_weights::scaled(value, cfg::kBrightnessScale);
  const uint8_t raw = bit_weights::compensated(scaled, depth(), t);
  panels->setBrightness8(raw);
  if (value == 0) return;
  const int32_t blank = panels->getCfg().latch_blanking;
  for (const auto& row : (panels->*memberOf(Buffers()))[0].rowBits) {
    const int32_t width = row->width;
    const int32_t full = (width - 2 * blank) * raw / 255;
    for (int32_t buffer = 1; buffer <= t; buffer++) {
      const int32_t lit = bit_weights::window(buffer, t, full);
      const int32_t from = (width - lit) / 2;  // centered, as the library does
      ESP32_I2S_DMA_STORAGE_TYPE* data = row->getDataPtr(buffer);
      for (int32_t x = 0; x < width; x++) {
        if (x >= from && x < from + lit) data[x] &= BITMASK_OE_CLEAR;
        else data[x] |= BIT_OE;
      }
    }
  }
}

}  // namespace

bool begin() {
  HUB75_I2S_CFG::i2s_pins pins = MARQUEE_HUB75_PINS;
  HUB75_I2S_CFG config(cfg::kPanelWidth, cfg::kPanelHeight, cfg::kPanelsX, pins);
  config.min_refresh_rate = cfg::kMinRefreshHz;
  config.double_buff = false;  // leaves internal RAM for Wi-Fi and HTTPS
  panels = new MatrixPanel_I2S_DMA(config);
  if (!panels->begin()) return false;
  panels->clearScreen();
  applyBrightness(level);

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
  applyBrightness(value);
  if (value == 0) panels->clearScreen();
}

uint8_t brightness() { return level; }

float measureRefreshHz() {
  constexpr int kLcdCamPeripheral = 5;  // SOC_GDMA_TRIG_PERIPH_LCD0
  int channel = -1;
  for (int ch = 0; ch < 5; ch++) {
    if (GDMA.channel[ch].out.peri_sel.sel == kLcdCamPeripheral) channel = ch;
  }
  if (channel < 0) return 0;
  auto& out = GDMA.channel[channel].out;
  constexpr int kFrames = 10;
  uint32_t first = 0;
  const uint32_t began = millis();
  out.int_clr.out_eof = 1;
  for (int n = 0; n <= kFrames;) {
    if (millis() - began > 600) return 0;
    if (!out.int_raw.out_eof) continue;
    out.int_clr.out_eof = 1;
    if (n++ == 0) first = micros();
  }
  return kFrames * 1e6f / (micros() - first);
}

int colorTransitionBit() { return transitionBit(); }

}  // namespace display
