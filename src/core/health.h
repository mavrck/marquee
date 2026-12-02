// Keeping the board running: a watchdog for the two tasks, restarts that remember why,
// and memory figures for the status line.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace health {

constexpr uint32_t kWatchdogMs = 90000;  // longer than any request can take (see api.cpp)

// Notes why the board started, and puts the calling task (loop's) under the watchdog.
void begin();

// Puts the calling task under the watchdog too. Each watched task must call feed() at
// least every kWatchdogMs, or the board restarts.
void watchThisTask();
void feed();

// Restarts the board, remembering why for the next start.
[[noreturn]] void restart(const char* why);

// Why the board last started: "" after power on or an upload, else such as "restarted:
// no Wi-Fi for 30 minutes" or "crashed (watchdog)".
const char* startNote();

// Starts the memory low-water marks over, at the start of setup(). The ESP32 core leaves
// the PSRAM one at 0 before any sketch runs (seen with core 3.3.13, even in an empty
// sketch), so without this min_psram never says anything.
void watchMemory();

struct Memory {
  uint32_t free_internal = 0;
  uint32_t min_internal = 0;       // the least it has been since watchMemory()
  uint32_t largest_internal = 0;   // the largest block that could be allocated
  uint32_t free_psram = 0;
  uint32_t min_psram = 0;          // the least it has been since watchMemory()
};
Memory memory();

uint32_t uptimeS();

}  // namespace health
