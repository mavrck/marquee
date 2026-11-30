#include "model.h"

#include <esp_heap_caps.h>
#include <new>
#include <stdlib.h>

namespace player {
namespace {

void* psram(size_t size) {
  void* p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : malloc(size);
}

template <typename T>
T* make() {
  void* p = psram(sizeof(T));
  return p ? new (p) T() : nullptr;
}

template <typename T>
void destroy(T* p) {
  if (!p) return;
  p->~T();
  heap_caps_free(p);
}

// Content and Settings structs are plain data: freeing their memory is enough.
void release(void* p) {
  if (p) heap_caps_free(p);
}

}  // namespace

void* newContent(const mt::Renderer* r) {
  void* content = psram(r->content_size);
  void* scratch = psram(r->settings_size);
  if (content && scratch) r->reset(content, scratch);
  release(scratch);
  return content;
}

void* newSettings(const mt::Renderer* r) {
  void* scratch = psram(r->content_size);
  void* settings = psram(r->settings_size);
  if (scratch && settings) r->reset(scratch, settings);
  release(scratch);
  return settings;
}

Playlist* newPlaylist() { return make<Playlist>(); }

void freePlaylist(Playlist* p) {
  if (!p) return;
  for (uint8_t i = 0; i < p->count; i++) release(p->items[i].settings);
  destroy(p);
}

View* newView(const mt::Renderer* renderer) {
  View* v = make<View>();
  if (!v) return nullptr;
  v->renderer = renderer;
  v->content = newContent(renderer);
  if (!v->content) {
    destroy(v);
    return nullptr;
  }
  return v;
}

void freeView(View* v) {
  if (!v) return;
  release(v->content);
  destroy(v);
}

Interruptions* newInterruptions() { return make<Interruptions>(); }

void freeInterruptions(Interruptions* list) {
  if (!list) return;
  for (uint8_t i = 0; i < list->count; i++) {
    release(list->items[i].content);
    release(list->items[i].settings);
  }
  destroy(list);
}

}  // namespace player
