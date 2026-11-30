#include "assets.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <string.h>

#include <mutex>

namespace assets {
namespace {

enum class State : uint8_t { kEmpty, kWanted, kLoading, kReady, kFailed };

struct Entry {
  State state = State::kEmpty;
  char hash[20] = "";
  char path[100] = "";
  uint16_t width = 0, height = 0;
  uint16_t* pixels = nullptr;
  uint32_t used_ms = 0;     // last drawn
  uint32_t failed_ms = 0;
};

Entry entries[kCapacity];
std::mutex lock;
constexpr uint32_t kKeepMs = 60000;      // drawn this recently: not evicted
constexpr uint32_t kRetryMs = 60000;     // after a failed download

Entry* find(const char* hash) {
  for (Entry& e : entries) {
    if (e.state != State::kEmpty && strcmp(e.hash, hash) == 0) return &e;
  }
  return nullptr;
}

// An empty entry, or the least recently drawn one that may go. nullptr if none may.
Entry* room(uint32_t now) {
  Entry* best = nullptr;
  for (Entry& e : entries) {
    if (e.state == State::kEmpty) return &e;
    if (e.state == State::kLoading) continue;
    if (now - e.used_ms < kKeepMs && e.state == State::kReady) continue;
    if (!best || e.used_ms < best->used_ms) best = &e;
  }
  return best;
}

void reset(Entry& e) {
  heap_caps_free(e.pixels);
  e = Entry();
}

}  // namespace

const uint16_t* pixels(const mt::Asset& asset) {
  if (asset.width == 0 || asset.height == 0 || asset.width > kMaxSide || asset.height > kMaxSide) return nullptr;
  std::lock_guard<std::mutex> guard(lock);
  const uint32_t now = millis();
  Entry* e = find(asset.hash);
  if (e) {
    e->used_ms = now;
    if (e->state == State::kReady && e->width == asset.width && e->height == asset.height) return e->pixels;
    if (e->state == State::kFailed && now - e->failed_ms >= kRetryMs) e->state = State::kWanted;
    return nullptr;
  }
  e = room(now);
  if (!e) return nullptr;
  reset(*e);
  e->state = State::kWanted;
  mt::copy_text(e->hash, sizeof e->hash, asset.hash);
  mt::copy_text(e->path, sizeof e->path, asset.url);
  e->width = static_cast<uint16_t>(asset.width);
  e->height = static_cast<uint16_t>(asset.height);
  e->used_ms = now;
  return nullptr;
}

bool nextWanted(Wanted& out) {
  std::lock_guard<std::mutex> guard(lock);
  for (Entry& e : entries) {
    if (e.state != State::kWanted) continue;
    e.state = State::kLoading;
    mt::copy_text(out.hash, sizeof out.hash, e.hash);
    mt::copy_text(out.path, sizeof out.path, e.path);
    out.width = e.width;
    out.height = e.height;
    return true;
  }
  return false;
}

void put(const char* hash, const uint16_t* pixels, uint16_t width, uint16_t height) {
  uint16_t* copy = nullptr;
  const size_t bytes = static_cast<size_t>(width) * height * 2;
  if (pixels && width && height && width <= kMaxSide && height <= kMaxSide) {
    copy = static_cast<uint16_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (copy) memcpy(copy, pixels, bytes);
  }
  std::lock_guard<std::mutex> guard(lock);
  Entry* e = find(hash);
  if (!e) {
    e = room(millis());
    if (!e) {
      heap_caps_free(copy);
      return;
    }
    reset(*e);
    mt::copy_text(e->hash, sizeof e->hash, hash);
  }
  heap_caps_free(e->pixels);
  e->pixels = copy;
  e->width = width;
  e->height = height;
  if (copy) {
    e->state = State::kReady;
  } else {
    e->state = State::kFailed;
    e->failed_ms = millis();
  }
}

size_t count() {
  std::lock_guard<std::mutex> guard(lock);
  size_t n = 0;
  for (const Entry& e : entries) n += e.state == State::kReady;
  return n;
}

void clear() {
  std::lock_guard<std::mutex> guard(lock);
  for (Entry& e : entries) reset(e);
}

}  // namespace assets
