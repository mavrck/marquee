#include "health.h"

#include <Arduino.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <string.h>

namespace health {
namespace {

constexpr uint32_t kMagic = 0x4D515245;  // "MQRE"

// Survives a software restart (not a power cut): why we restarted.
struct Saved {
  uint32_t magic;
  char why[64];
};
RTC_NOINIT_ATTR Saved saved;

char note[96] = "";

}  // namespace

void begin() {
  const esp_reset_reason_t r = esp_reset_reason();
  const bool ours = saved.magic == kMagic;
  switch (r) {
    case ESP_RST_SW:
      if (ours) snprintf(note, sizeof note, "restarted: %s", saved.why);
      break;
    case ESP_RST_PANIC: snprintf(note, sizeof note, "crashed (panic)"); break;
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: snprintf(note, sizeof note, "crashed (watchdog)"); break;
    case ESP_RST_BROWNOUT: snprintf(note, sizeof note, "restarted: power dipped (brownout)"); break;
    default: break;
  }
  saved.magic = 0;
  Serial.printf("[health] start: reset reason %d%s%s\n", static_cast<int>(r), note[0] ? ", " : "", note);

  esp_task_wdt_config_t config = {};
  config.timeout_ms = kWatchdogMs;
  config.idle_core_mask = 0;  // watch our tasks, not the idle tasks
  config.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&config) != ESP_OK) esp_task_wdt_init(&config);
  watchThisTask();
}

void watchThisTask() { esp_task_wdt_add(nullptr); }

void feed() { esp_task_wdt_reset(); }

void restart(const char* why) {
  saved.magic = kMagic;
  snprintf(saved.why, sizeof saved.why, "%s", why);
  Serial.printf("[health] restarting: %s\n", why);
  Serial.flush();
  delay(200);
  ESP.restart();
  while (true) {
  }
}

const char* startNote() { return note; }

void watchMemory() { heap_caps_monitor_local_minimum_free_size_start(); }

Memory memory() {
  Memory m;
  m.free_internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  m.min_internal = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  m.largest_internal = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  m.free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  m.min_psram = heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM);
  return m;
}

uint32_t uptimeS() { return static_cast<uint32_t>(esp_timer_get_time() / 1000000); }

}  // namespace health
