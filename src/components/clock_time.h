// The wall clock in another time zone, for the clock components.
#pragma once

#include <stdint.h>
#include <time.h>

namespace clock_time {

// now (Unix seconds) as local time in tz, a POSIX TZ string such as EST5EDT,M3.2.0,M11.1.0;
// without a valid one, as UTC plus utc_offset_s. False until the clock is set (now <= 0).
// Allocates nothing and leaves TZ alone.
bool local(int64_t now, const char* tz, int32_t utc_offset_s, struct tm& out);

}  // namespace clock_time
