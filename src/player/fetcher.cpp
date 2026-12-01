#include "fetcher.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <string.h>

#include "../assets/assets.h"
#include "../core/api.h"
#include "../generated/config.h"

namespace fetcher {
namespace {

using namespace player;

QueueHandle_t requests = nullptr;
QueueHandle_t results = nullptr;
uint32_t lastPoll = 0;
bool polledOnce = false;
char interruptionsEtag[48] = "";

void copy(char* out, size_t size, const char* in) { mt::copy_text(out, size, in ? in : ""); }

const mt::Renderer* rendererFor(JsonVariantConst attributes) {
  return mt::find_renderer(attributes["template"] | "", attributes["template_version"] | 0);
}

Playlist* parsePlaylist(JsonDocument& doc) {
  Playlist* p = newPlaylist();
  if (!p) return nullptr;
  JsonVariantConst data = doc["data"];
  if (data.isNull()) {
    p->has_playlist = false;
    copy(p->reason, sizeof p->reason, doc["meta"]["reason"] | "no playlist");
    return p;
  }
  p->has_playlist = true;
  copy(p->name, sizeof p->name, data["attributes"]["name"]);
  p->max_stale_s = data["attributes"]["max_stale_s"] | 1800;

  JsonArrayConst included = doc["included"];
  for (JsonVariantConst inc : included) {
    if (strcmp(inc["type"] | "", "screens") != 0) continue;
    JsonVariantConst a = inc["attributes"];
    copy(p->screen_name, sizeof p->screen_name, a["name"]);
    p->brightness = a["brightness"] | cfg::kBrightness;
    p->clock_24h = a["clock_24h"] | false;
    copy(p->timezone_posix, sizeof p->timezone_posix, a["timezone_posix"]);
  }

  // Items in display order, each looked up in included.
  for (JsonVariantConst ref : data["relationships"]["items"]["data"].as<JsonArrayConst>()) {
    if (p->count >= kMaxItems) break;
    const char* id = ref["id"] | "";
    for (JsonVariantConst inc : included) {
      if (strcmp(inc["type"] | "", "playlist_items") != 0 || strcmp(inc["id"] | "", id) != 0) continue;
      JsonVariantConst a = inc["attributes"];
      Item& item = p->items[p->count++];
      copy(item.id, sizeof item.id, id);
      snprintf(item.ref, sizeof item.ref, "%s@%d", a["template"] | "?", a["template_version"] | 0);
      item.duration_ms = (a["duration_s"] | 0) * 1000UL;
      copy(item.data_path, sizeof item.data_path, inc["links"]["data"]);
      item.renderer = rendererFor(a);
      if (item.renderer) {
        item.settings = newSettings(item.renderer);
        if (item.settings) item.renderer->parse_settings(a["settings"], item.settings);
        else item.renderer = nullptr;
      }
      break;
    }
  }
  return p;
}

View* parseView(JsonDocument& doc, const char* item_id, char* error, size_t error_size) {
  JsonVariantConst a = doc["data"]["attributes"];
  const mt::Renderer* r = rendererFor(a);
  if (!r) {
    snprintf(error, error_size, "no renderer for %s@%d", a["template"] | "?", a["template_version"] | 0);
    return nullptr;
  }
  View* v = newView(r);
  if (!v) {
    snprintf(error, error_size, "out of memory");
    return nullptr;
  }
  copy(v->item_id, sizeof v->item_id, item_id);
  r->parse_content(a["content"], v->content);
  v->data_as_of = a["data_as_of"] | (int64_t)0;
  v->stale = strcmp(a["status"] | "ok", "stale") == 0;
  return v;
}

Interruptions* parseInterruptions(JsonDocument& doc) {
  Interruptions* list = newInterruptions();
  if (!list) return nullptr;
  for (JsonVariantConst item : doc["data"].as<JsonArrayConst>()) {
    if (list->count >= kMaxInterruptions) break;
    JsonVariantConst a = item["attributes"];
    const mt::Renderer* r = rendererFor(a);
    if (!r) continue;
    Interruption& in = list->items[list->count];
    in.content = newContent(r);
    in.settings = newSettings(r);
    if (!in.content || !in.settings) {
      heap_caps_free(in.content);
      heap_caps_free(in.settings);
      in.content = in.settings = nullptr;
      continue;
    }
    copy(in.id, sizeof in.id, item["id"]);
    in.renderer = r;
    in.duration_ms = (a["duration_s"] | 0) * 1000UL;
    in.repeat_every_s = a["repeat_every_s"] | 0;
    in.starts_at = a["starts_at"] | (int64_t)0;
    in.expires_at = a["expires_at"] | (int64_t)0;
    r->parse_content(a["content"], in.content);
    list->count++;
  }
  return list;
}

void post(Result& r) {
  if (xQueueSend(results, &r, pdMS_TO_TICKS(1000)) != pdTRUE) {
    // The player isn't keeping up: drop it (and what it owns).
    freePlaylist(r.playlist);
    freeView(r.view);
    freeInterruptions(r.interruptions);
  }
}

// How the API has been answering: written here, read by the other core too.
api_health::Tracker tracker;
portMUX_TYPE trackerLock = portMUX_INITIALIZER_UNLOCKED;

void record(const api::Result& r) {
  taskENTER_CRITICAL(&trackerLock);
  tracker.record(r.status, r.error, r.retry_after_s, millis());
  taskEXIT_CRITICAL(&trackerLock);
}

bool holdingOff() {
  taskENTER_CRITICAL(&trackerLock);
  const bool hold = tracker.holdOff(millis());
  taskEXIT_CRITICAL(&trackerLock);
  return hold;
}

// Answers a request without asking the server.
void answerLocally(const Request& req, int status, const char* error) {
  Result out;
  out.kind = req.kind;
  out.status = status;
  out.local = true;
  copy(out.error, sizeof out.error, error);
  copy(out.item_id, sizeof out.item_id, req.item_id);
  post(out);
}

void handle(const Request& req) {
  JsonDocument doc = api::newDocument();
  Result out;
  out.kind = req.kind;
  copy(out.item_id, sizeof out.item_id, req.item_id);

  const char* path = req.kind == Kind::kPlaylist ? "/api/v1/screen/playlist" : req.path;
  api::Result r = api::get(path, doc, req.etag);
  out.status = r.status;
  copy(out.error, sizeof out.error, r.error);
  copy(out.etag, sizeof out.etag, r.etag);

  if (r.ok()) {
    if (req.kind == Kind::kPlaylist) {
      out.playlist = parsePlaylist(doc);
      if (!out.playlist) {
        out.status = -3;
        copy(out.error, sizeof out.error, "out of memory");
      }
    } else {
      out.view = parseView(doc, req.item_id, out.error, sizeof out.error);
      if (!out.view) out.status = -3;
      else copy(out.view->etag, sizeof out.view->etag, r.etag);
    }
  }
  Serial.printf("[api] %s -> %d %s\n", path, out.status, out.error);
  record(r);
  post(out);
}

void pollInterruptions() {
  JsonDocument doc = api::newDocument();
  api::Result r = api::get("/api/v1/screen/interruptions", doc, interruptionsEtag);
  if (r.ok()) {
    Result out;
    out.kind = Kind::kInterruptions;
    out.status = 200;
    out.interruptions = parseInterruptions(doc);
    if (out.interruptions) {
      copy(interruptionsEtag, sizeof interruptionsEtag, r.etag);
      Serial.printf("[api] interruptions: %u\n", out.interruptions->count);
      post(out);
    }
  } else if (!r.not_modified()) {
    Serial.printf("[api] interruptions failed: %s\n", r.error);
  }
  record(r);
}

// Downloads one logo the player is waiting for, if there is one.
void fetchAsset() {
  assets::Wanted want;
  if (!assets::nextWanted(want)) return;
  const size_t size = static_cast<size_t>(want.width) * want.height * 2;
  uint8_t* buffer = static_cast<uint8_t*>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!buffer) {
    assets::put(want.hash, nullptr, 0, 0);
    return;
  }
  api::Result r = api::getBytes(want.path, buffer, size);
  if (r.ok()) {
    // rgb565le: the ESP32's own byte order, so the bytes are the pixels.
    assets::put(want.hash, reinterpret_cast<const uint16_t*>(buffer), want.width, want.height);
  } else {
    assets::put(want.hash, nullptr, 0, 0);
  }
  Serial.printf("[api] %s -> %d %s\n", want.path, r.status, r.error);
  heap_caps_free(buffer);
  record(r);
}

}  // namespace

void begin() {
  requests = xQueueCreate(8, sizeof(Request));
  results = xQueueCreate(8, sizeof(Result));
}

bool request(const Request& r) { return xQueueSend(requests, &r, 0) == pdTRUE; }

bool nextResult(Result& out) { return xQueueReceive(results, &out, 0) == pdTRUE; }

void service(bool online, const char* offline_error) {
  Request req;
  const bool waiting = xQueueReceive(requests, &req, 0) == pdTRUE;

  if (!online) {
    if (waiting) answerLocally(req, -1, offline_error);
    return;
  }
  if (holdingOff()) {
    if (waiting) {
      const api_health::Health h = health();
      answerLocally(req, h.last_status, h.last_error);
    }
    return;
  }

  if (waiting) handle(req);
  else fetchAsset();

  if (!holdingOff() && (!polledOnce || millis() - lastPoll >= cfg::kInterruptionsPollMs)) {
    lastPoll = millis();
    polledOnce = true;
    pollInterruptions();
  }
}

api_health::Health health() {
  taskENTER_CRITICAL(&trackerLock);
  const api_health::Health h = tracker.health();
  taskEXIT_CRITICAL(&trackerLock);
  return h;
}

}  // namespace fetcher
