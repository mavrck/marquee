// The ESP32's heap functions, on a desktop computer: there's no PSRAM, just the heap. Live
// allocations are counted, so a test can check memory comes back (the soak test).
#pragma once

#include <stdlib.h>

#include <unordered_set>

#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_INTERNAL 2
#define MALLOC_CAP_8BIT 4

inline std::unordered_set<void*>& heap_caps_live() {
  static std::unordered_set<void*> live;
  return live;
}
inline void* heap_caps_track(void* p) {
  if (p) heap_caps_live().insert(p);
  return p;
}
inline void* heap_caps_malloc(size_t size, int) { return heap_caps_track(malloc(size)); }
inline void* heap_caps_calloc(size_t n, size_t size, int) { return heap_caps_track(calloc(n, size)); }
inline void* heap_caps_realloc(void* p, size_t size, int) {
  if (p) heap_caps_live().erase(p);
  return heap_caps_track(realloc(p, size));
}
inline void heap_caps_free(void* p) {
  if (p) heap_caps_live().erase(p);
  free(p);
}
inline size_t heap_caps_live_count() { return heap_caps_live().size(); }
