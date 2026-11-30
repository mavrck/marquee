// The ESP32's heap functions, on a desktop computer: there's no PSRAM, just the heap.
#pragma once

#include <stdlib.h>

#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_INTERNAL 2
#define MALLOC_CAP_8BIT 4

inline void* heap_caps_malloc(size_t size, int) { return malloc(size); }
inline void* heap_caps_calloc(size_t n, size_t size, int) { return calloc(n, size); }
inline void* heap_caps_realloc(void* p, size_t size, int) { return realloc(p, size); }
inline void heap_caps_free(void* p) { free(p); }
