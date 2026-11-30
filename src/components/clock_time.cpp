#include "clock_time.h"

#include <stdlib.h>
#include <string.h>

namespace clock_time {

bool local(int64_t now, const char* tz, int32_t utc_offset_s, struct tm& out) {
  if (now <= 0) return false;
  if (tz == nullptr || tz[0] == '\0') {
    const time_t t = static_cast<time_t>(now + utc_offset_s);
    gmtime_r(&t, &out);
    return true;
  }
  // localtime_r() follows TZ, which the rest of the firmware sets to the screen's zone:
  // switch to this one, and back.
  char saved[80] = "";
  const char* current = getenv("TZ");
  const bool had = current != nullptr;
  if (had) strncpy(saved, current, sizeof saved - 1);
  setenv("TZ", tz, 1);
  tzset();
  const time_t t = static_cast<time_t>(now);
  localtime_r(&t, &out);
  if (had) setenv("TZ", saved, 1);
  else unsetenv("TZ");
  tzset();
  return true;
}

}  // namespace clock_time
