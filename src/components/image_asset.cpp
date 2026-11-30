// image.asset@1: a bitmap from the logo cache, centered and clipped; black pixels stay
// off. Nothing is drawn until the network task has downloaded it.

#include "../assets/assets.h"
#include "../templates/mt_components.h"

namespace mt {

void draw_image_asset(Canvas& canvas, const Rect& area, const ImageAssetProps& p, const Frame& frame) {
  if (p.asset == nullptr) return;
  const uint16_t* px = assets::pixels(*p.asset);
  if (px == nullptr) return;
  const int32_t w = p.asset->width, h = p.asset->height;
  const int32_t x0 = area.x + floor_div(area.w - w, 2), y0 = area.y + floor_div(area.h - h, 2);
  const Rect clip = intersect(intersect(area, frame.clip), Rect{0, 0, canvas.width(), canvas.height()});
  for (int32_t y = 0; y < h; y++) {
    const int32_t cy = y0 + y;
    if (cy < clip.y || cy >= clip.y + clip.h) continue;
    for (int32_t x = 0; x < w; x++) {
      const int32_t cx = x0 + x;
      const uint16_t v = px[y * w + x];
      if (v && cx >= clip.x && cx < clip.x + clip.w) canvas.drawPixel(cx, cy, v);
    }
  }
}

}  // namespace mt
