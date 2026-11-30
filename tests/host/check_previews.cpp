// Draws each marquee-templates preview with the firmware's own components, and checks every
// pixel matches what the previewer drew. The previews are what people look at to see a
// layout; this keeps them true to the panels.
//
// Usage: check_previews <preview.json>...   (tests/host/run.py builds and runs it)

#include <stdio.h>
#include <stdlib.h>

#include <fstream>
#include <sstream>
#include <string>

#include <vector>

#include <Arduino.h>

#include "../../src/assets/assets.h"
#include "mt_renderers.h"

// The Arduino stand-ins (stubs/Arduino.h): the logo cache reads the clock.
uint32_t g_millis = 0;
FakeSerial Serial;

namespace {

std::vector<uint8_t> base64(const char* s) {
  std::vector<uint8_t> out;
  uint32_t bits = 0;
  int count = 0;
  for (; *s; s++) {
    const char c = *s;
    int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52
          : c == '+' ? 62 : c == '/' ? 63 : -1;
    if (v < 0) continue;
    bits = (bits << 6) | v;
    if ((count += 6) >= 8) {
      count -= 8;
      out.push_back(static_cast<uint8_t>(bits >> count));
    }
  }
  return out;
}

uint16_t hex565(const char* hex) {
  uint16_t out = 0;
  mt::parse_hex_color(hex, out);
  return out;
}

bool check(const char* path) {
  std::ifstream file(path);
  std::stringstream text;
  text << file.rdbuf();
  JsonDocument doc;
  if (DeserializationError e = deserializeJson(doc, text.str())) {
    printf("FAIL %s: can't read it (%s)\n", path, e.c_str());
    return false;
  }

  const std::string ref = doc["template"] | "";
  const size_t at = ref.find('@');
  const mt::Renderer* r = mt::find_renderer(ref.substr(0, at).c_str(), atoi(ref.substr(at + 1).c_str()));
  if (r == nullptr) {
    printf("FAIL %s: the firmware has no renderer for %s\n", path, ref.c_str());
    return false;
  }

  const int w = doc["size"][0], h = doc["size"][1];
  void* content = malloc(r->content_size);
  void* settings = malloc(r->settings_size);
  r->reset(content, settings);
  r->parse_content(doc["content"], content);
  r->parse_settings(doc["settings"], settings);

  // The logos, as if the network task had downloaded them.
  assets::clear();
  for (JsonPairConst a : doc["assets"].as<JsonObjectConst>()) {
    const std::vector<uint8_t> bytes = base64(a.value()["rgb565le"] | "");
    std::vector<uint16_t> pixels(bytes.size() / 2);
    for (size_t i = 0; i < pixels.size(); i++) pixels[i] = bytes[2 * i] | (bytes[2 * i + 1] << 8);
    assets::put(a.key().c_str(), pixels.data(), a.value()["width"] | 0, a.value()["height"] | 0);
  }

  GFXcanvas16 canvas(w, h);
  mt::Frame frame;
  frame.elapsed_ms = doc["elapsed_ms"] | 0;
  frame.now = doc["now"] | (int64_t)0;
  frame.screen_tz = doc["screen"]["timezone_posix"] | "UTC0";
  frame.clock_24h = doc["screen"]["clock_24h"] | false;
  r->draw(canvas, mt::Rect{0, 0, (int16_t)w, (int16_t)h}, content, settings, frame);
  free(content);
  free(settings);

  int wrong = 0;
  for (int y = 0; y < h; y++) {
    const char* row = doc["rows"][y] | "";
    for (int x = 0; x < w; x++) {
      const char letter[2] = {row[x], 0};
      const bool want_lit = row[x] != '.';
      const uint16_t want = want_lit ? hex565(doc["colors"][letter] | "#000000") : 0;
      const bool got_lit = canvas.lit(x, y);
      const uint16_t got = canvas.getBuffer()[y * w + x];
      if (want_lit != got_lit || (want_lit && want != got)) {
        if (wrong < 5) {
          printf("  %s at %d,%d: preview %s, firmware %s\n", path, x, y,
                 want_lit ? "lit" : "off", got_lit ? "lit" : "off");
        }
        wrong++;
      }
    }
  }
  if (wrong) {
    printf("FAIL %s: %d pixels differ\n", path, wrong);
    return false;
  }
  printf("ok   %s\n", path);
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  int failed = 0;
  for (int i = 1; i < argc; i++) failed += check(argv[i]) ? 0 : 1;
  printf("%d of %d previews match the firmware's components\n", argc - 1 - failed, argc - 1);
  return failed ? 1 : 0;
}
