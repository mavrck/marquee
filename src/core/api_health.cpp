#include "api_health.h"

#include <string.h>

namespace api_health {

bool isFailure(int status) {
  if (status < 0) return true;
  if (status == 200 || status == 304 || status == 404 || status == 503) return false;
  return status == 401 || status == 403 || status == 429 || status >= 500;
}

uint32_t Health::retryInS(uint32_t now) const {
  if (!holding || static_cast<int32_t>(retry_at_ms - now) <= 0) return 0;
  return (retry_at_ms - now + 999) / 1000;
}

bool Health::stale(uint32_t now) const {
  return refused() || (failing() && now - failing_since_ms >= kStaleAfterMs);
}

void Tracker::record(int status, const char* error, uint32_t retry_after_s, uint32_t now) {
  h_.last_status = status;
  strncpy(h_.last_error, error ? error : "", sizeof h_.last_error - 1);
  h_.last_error[sizeof h_.last_error - 1] = '\0';
  if (!isFailure(status)) {
    h_.failures_in_a_row = 0;
    h_.ever_ok = true;
    h_.last_ok_ms = now;
    h_.holding = false;
    return;
  }
  if (h_.failures_in_a_row == 0) h_.failing_since_ms = now;
  if (h_.failures_in_a_row < 0xFFFF) h_.failures_in_a_row++;

  uint32_t wait = 0;
  if (status == 401 || status == 403) {
    wait = kRefusedWaitMs;
  } else if (status == 429) {
    wait = (retry_after_s ? retry_after_s : 10) * 1000;
  } else if (h_.failures_in_a_row >= 2) {
    const uint16_t doublings = h_.failures_in_a_row - 2;
    wait = doublings >= 4 ? kMaxGapMs : kFirstGapMs << doublings;
    if (wait > kMaxGapMs) wait = kMaxGapMs;
  }
  h_.holding = wait > 0;
  h_.retry_at_ms = now + wait;
}

bool Tracker::holdOff(uint32_t now) const {
  return h_.holding && static_cast<int32_t>(h_.retry_at_ms - now) > 0;
}

}  // namespace api_health
