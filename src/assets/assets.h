// The logo cache: bitmaps from GET /api/v1/assets/{hash}, kept in PSRAM by hash.
//
// The player asks for a bitmap while drawing (pixels()); one it doesn't have yet is queued
// and drawn as nothing until the network task has downloaded it (nextWanted(), then put()).
// A hash names its bytes, so an entry never changes once it's there. When the cache is
// full, the entry drawn longest ago makes room, but never one drawn in the last minute.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "../templates/mt_types.h"

namespace assets {

constexpr size_t kCapacity = 24;
constexpr uint16_t kMaxSide = 128;   // bigger bitmaps are refused

// The RGB565 pixels of asset (width x height, row by row), or nullptr while it downloads.
const uint16_t* pixels(const mt::Asset& asset);

// For the network task: an asset to download, if one is waiting. Copies its URL path (such
// as /api/v1/assets/<hash>) and hash.
struct Wanted {
  char hash[20];
  char path[100];
  uint16_t width, height;
};
bool nextWanted(Wanted& out);

// Stores downloaded pixels (copied), or records a failure (pixels nullptr), after which the
// asset is asked for again only after a minute.
void put(const char* hash, const uint16_t* pixels, uint16_t width, uint16_t height);

// How many bitmaps are stored (for the status line).
size_t count();

// Empties the cache (for tests).
void clear();

}  // namespace assets
