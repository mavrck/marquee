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

#include "mt_renderers.h"

namespace {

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

  GFXcanvas16 canvas(w, h);
  mt::Frame frame;
  frame.elapsed_ms = doc["elapsed_ms"] | 0;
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
