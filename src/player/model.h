// What the player works with: the playlist, each item's content and the interruptions,
// already parsed into the generated template structs. The network task builds them; the
// player takes them over. They live in PSRAM.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "../templates/mt_renderers.h"

namespace player {

constexpr size_t kMaxItems = 32;
constexpr size_t kMaxInterruptions = 8;
constexpr size_t kIdSize = 24;

struct Item {
  char id[kIdSize] = "";          // itm_...
  char ref[48] = "";              // template@version
  uint32_t duration_ms = 0;
  const mt::Renderer* renderer = nullptr;  // nullptr: this firmware can't draw it
  void* settings = nullptr;       // the renderer's Settings struct
  char data_path[96] = "";        // links.data
};

struct Playlist {
  bool has_playlist = false;      // false: the screen has no playlist (data: null)
  char reason[64] = "";           // meta.reason when it hasn't
  char name[48] = "";
  uint32_t max_stale_s = 1800;
  char screen_name[48] = "";
  uint8_t brightness = 0;
  bool clock_24h = false;
  char timezone_posix[64] = "";
  Item items[kMaxItems];
  uint8_t count = 0;
};

struct View {                     // content for one playlist item
  char item_id[kIdSize] = "";
  const mt::Renderer* renderer = nullptr;
  void* content = nullptr;        // the renderer's Content struct
  int64_t data_as_of = 0;         // Unix seconds
  bool stale = false;             // the server's status: "stale"
  char etag[48] = "";
};

struct Interruption {
  char id[kIdSize] = "";          // int_...
  uint32_t duration_ms = 0;
  uint32_t repeat_every_s = 0;
  int64_t starts_at = 0;
  int64_t expires_at = 0;
  const mt::Renderer* renderer = nullptr;
  void* content = nullptr;
  void* settings = nullptr;
};

struct Interruptions {
  Interruption items[kMaxInterruptions];
  uint8_t count = 0;
};

// Allocated in PSRAM; free with the matching free*(), which also frees what they own.
Playlist* newPlaylist();
void freePlaylist(Playlist* p);
View* newView(const mt::Renderer* renderer);
void freeView(View* v);
Interruptions* newInterruptions();
void freeInterruptions(Interruptions* list);

// A renderer's Content or Settings, constructed with its defaults.
void* newContent(const mt::Renderer* r);
void* newSettings(const mt::Renderer* r);

// ---- Messages between the player and the network task ----

enum class Kind : uint8_t { kPlaylist, kView, kInterruptions };

struct Request {
  Kind kind = Kind::kPlaylist;
  char item_id[kIdSize] = "";
  char path[96] = "";
  char etag[48] = "";
};

struct Result {
  Kind kind = Kind::kPlaylist;
  int status = 0;                 // HTTP status; negative: no answer (see error)
  char error[64] = "";
  bool local = false;             // answered without asking the server (offline, or holding off)
  char item_id[kIdSize] = "";
  char etag[48] = "";
  Playlist* playlist = nullptr;   // with status 200: the player takes these over
  View* view = nullptr;
  Interruptions* interruptions = nullptr;
};

}  // namespace player
