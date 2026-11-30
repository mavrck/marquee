// Just enough of Arduino.h to run the player on a desktop computer: a clock the test
// moves by hand, and a Serial that prints only when asked.
#pragma once

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

extern uint32_t g_millis;
inline uint32_t millis() { return g_millis; }
inline void delay(uint32_t) {}

struct FakeSerial {
  bool verbose = false;
  void printf(const char* format, ...) {
    if (!verbose) return;
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
  }
  void println(const char* text) {
    if (verbose) puts(text);
  }
};
extern FakeSerial Serial;
