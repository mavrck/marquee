// clock_time::local against this computer's own time zone rules, and that it leaves TZ
// alone (the ESP32's setenv() leaks, so switching TZ every second ran the board out of
// memory).
//
// Usage: clock_test   (tests/host/run.py builds and runs it)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vector>

#include "../../src/components/clock_time.h"

static int failures = 0;
#define CHECK(cond)                                    \
  do {                                                 \
    if (!(cond)) {                                     \
      printf("  FAIL line %d: %s\n", __LINE__, #cond); \
      failures++;                                      \
    }                                                  \
  } while (0)

int main() {
  const char* zones[] = {
      "UTC0", "EST5EDT,M3.2.0,M11.1.0", "PST8PDT,M3.2.0,M11.1.0", "GMT0BST,M3.5.0/1,M10.5.0",
      "CET-1CEST,M3.5.0,M10.5.0/3", "JST-9", "<+04>-4", "IST-5:30", "<+0545>-5:45", "NST3:30NDT,M3.2.0,M11.1.0",
      "AEST-10AEDT,M10.1.0,M4.1.0/3", "<+1030>-10:30<+11>-11,M10.1.0,M4.1.0", "NZST-12NZDT,M9.5.0,M4.1.0/3",
      "<-04>4<-03>,M9.1.6/24,M4.1.6/24", "IST-2IDT,M3.4.4/26,M10.5.0",
      "AAA5BBB,J60,J300", "AAA5BBB,59,299/3", "<-11>11", "<+14>-14",
  };
  long compared = 0;
  for (const char* zone : zones) {
    // Every 6 hours 7 minutes from 2024 to 2032, and each second around every change found.
    std::vector<int64_t> times;
    int64_t last = 0;
    long lastOff = 0;
    setenv("TZ", zone, 1);
    tzset();
    auto offset = [](int64_t at) {
      const time_t t = static_cast<time_t>(at);
      struct tm tm;
      localtime_r(&t, &tm);
      return tm.tm_gmtoff;
    };
    for (int64_t at = 1704067200; at < 1956528000; at += 22020) {
      times.push_back(at);
      const long off = offset(at);
      if (last && off != lastOff) {
        int64_t a = last, b = at;
        while (b - a > 1) (offset((a + b) / 2) == lastOff ? a : b) = (a + b) / 2;
        for (int64_t s = b - 3; s < b + 3; s++) times.push_back(s);
      }
      last = at;
      lastOff = off;
    }
    int wrong = 0;
    for (int64_t at : times) {
      const time_t t = static_cast<time_t>(at);
      struct tm expected, got;
      localtime_r(&t, &expected);
      compared++;
      if (!clock_time::local(at, zone, 0, got) || got.tm_year != expected.tm_year || got.tm_yday != expected.tm_yday ||
          got.tm_hour != expected.tm_hour || got.tm_min != expected.tm_min || got.tm_sec != expected.tm_sec ||
          got.tm_wday != expected.tm_wday) {
        if (!wrong++) printf("  FAIL %s at %lld\n", zone, static_cast<long long>(at));
      }
    }
    failures += wrong > 0;
  }

  struct tm tm;
  CHECK(!clock_time::local(0, "UTC0", 0, tm));
  CHECK(clock_time::local(1795833725, nullptr, 3600, tm) && tm.tm_hour == 3 && tm.tm_min == 42);
  for (const char* bad : {"", "E", "EST", "EST5EDT,nonsense", "EST5EDT,M13.1.0,M11.1.0", "America/New_York"}) {
    CHECK(clock_time::local(1795833725, bad, -18000, tm) && tm.tm_hour == 21);  // falls back to the offset
  }
  // Greenland's negative hour, which macOS doesn't accept: 2024-03-31 01:00 UTC.
  const char* nuuk = "<-02>2<-01>,M3.5.0/-1,M10.5.0/0";
  CHECK(clock_time::local(1711846799, nuuk, 0, tm) && tm.tm_hour == 22 && tm.tm_min == 59 && !tm.tm_isdst);
  CHECK(clock_time::local(1711846800, nuuk, 0, tm) && tm.tm_hour == 0 && tm.tm_min == 0 && tm.tm_isdst);
  setenv("TZ", "JST-9", 1);
  const char* before = getenv("TZ");
  CHECK(clock_time::local(1795833725, "EST5EDT,M3.2.0,M11.1.0", 0, tm) && tm.tm_hour == 21);
  CHECK(getenv("TZ") == before && strcmp(before, "JST-9") == 0);

  printf("%s clock_time: %ld times compared, %d failed\n", failures ? "FAIL" : "ok  ", compared, failures);
  return failures ? 1 : 0;
}
