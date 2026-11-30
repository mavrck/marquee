// How the API has been answering, and when to hold off asking again.
//
// The network task records every request's outcome. After a failure it holds off: a
// refused token (401 / 403) is tried again after a minute, 429 waits as long as the server
// says, and a server that doesn't answer (or answers 5xx) gets growing gaps, from 5 s up to
// a minute, from the second failure in a row. Requests made while holding off are answered
// at once with the last failure, so the player shows its last good data without waiting.
//
// Plain logic, no ESP32 calls: tested on a desktop computer (tests/host/status_test.cpp).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace api_health {

constexpr uint32_t kRefusedWaitMs = 60000;
constexpr uint32_t kFirstGapMs = 5000;
constexpr uint32_t kMaxGapMs = 60000;
constexpr uint32_t kStaleAfterMs = 5 * 60000;   // failing this long: the data on screen is getting old

struct Health {
  int last_status = 0;            // the latest request's HTTP status; negative: no answer; 0: none yet
  char last_error[64] = "";
  uint16_t failures_in_a_row = 0;
  uint32_t failing_since_ms = 0;  // when this run of failures began (when failures_in_a_row > 0)
  bool ever_ok = false;
  uint32_t last_ok_ms = 0;
  bool holding = false;           // no requests before retry_at_ms
  uint32_t retry_at_ms = 0;

  bool failing() const { return failures_in_a_row > 0; }
  bool refused() const { return failing() && (last_status == 401 || last_status == 403); }
  bool unreachable() const { return failing() && last_status < 0; }
  // Seconds until the next request, rounded up; 0 when not holding off.
  uint32_t retryInS(uint32_t now) const;
  // Whether what's on screen may be out of date: the token is refused, or requests have
  // failed for kStaleAfterMs.
  bool stale(uint32_t now) const;
};

// Whether an answer counts as the API working. 404 and 503 are answers about one item
// (gone, or its data unavailable), so they do.
bool isFailure(int status);

class Tracker {
 public:
  void record(int status, const char* error, uint32_t retry_after_s, uint32_t now);
  // Whether to hold off making a request now.
  bool holdOff(uint32_t now) const;
  const Health& health() const { return h_; }

 private:
  Health h_;
};

}  // namespace api_health
