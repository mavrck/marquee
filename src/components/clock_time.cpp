#include "clock_time.h"

#include <ctype.h>
#include <string.h>

// Works the zone out from its POSIX string, rather than switching TZ with setenv() and
// calling localtime_r(): the ESP32's setenv() never frees the old value when the new one
// is longer, so switching between zones every second runs the board out of memory. It
// also leaves the TZ the other task reads alone.

namespace clock_time {
namespace {

int64_t floorDiv(int64_t a, int64_t b) { return a / b - (a % b != 0 && ((a < 0) != (b < 0))); }
bool isLeap(int32_t y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

// Days from 1970-01-01 to January 1 of the year.
int64_t yearStart(int32_t year) {
  const int64_t y = year - 1;
  return y * 365 + floorDiv(y, 4) - floorDiv(y, 100) + floorDiv(y, 400) - 719162;
}

int32_t yearOf(int64_t seconds) {
  const int64_t days = floorDiv(seconds, 86400);
  int32_t y = static_cast<int32_t>(1970 + floorDiv(days, 366));
  while (yearStart(y + 1) <= days) y++;
  while (yearStart(y) > days) y--;
  return y;
}

// A day and time of the year when the clocks change.
struct Rule {
  enum Kind { kMonth, kJulian, kDay } kind = kMonth;
  int32_t month = 0, week = 0, day = 0;
  int32_t time_s = 7200;

  // In seconds from 1970, by the clock's own (local) time.
  int64_t in(int32_t year) const {
    int64_t days = yearStart(year);
    if (kind == kDay) {
      days += day;
    } else if (kind == kJulian) {  // 1 to 365; February 29 is never counted
      days += day - 1 + (isLeap(year) && day >= 60 ? 1 : 0);
    } else {
      static constexpr uint8_t kLength[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
      for (int32_t m = 1; m < month; m++) days += kLength[m - 1] + (m == 2 && isLeap(year));
      const int32_t length = kLength[month - 1] + (month == 2 && isLeap(year));
      const int32_t first = static_cast<int32_t>(((days + 4) % 7 + 7) % 7);  // 1970-01-01 was a Thursday
      int32_t d = (day - first + 7) % 7 + (week - 1) * 7;
      if (d >= length) d -= 7;  // week 5: the last one
      days += d;
    }
    return days * 86400 + time_s;
  }
};

class Parser {
 public:
  explicit Parser(const char* s) : s_(s) {}

  bool done() const { return *s_ == '\0'; }
  bool take(char c) {
    if (*s_ != c) return false;
    s_++;
    return true;
  }

  bool name() {
    if (take('<')) {
      while (*s_ && *s_ != '>') s_++;
      return take('>');
    }
    const char* from = s_;
    while (isalpha(static_cast<unsigned char>(*s_))) s_++;
    return s_ - from >= 3;
  }

  bool number(int32_t& out, int32_t low, int32_t high) {
    if (!isdigit(static_cast<unsigned char>(*s_))) return false;
    out = 0;
    while (isdigit(static_cast<unsigned char>(*s_))) {
      out = out * 10 + (*s_++ - '0');
      if (out > high) return false;
    }
    return out >= low;
  }

  // [+-]hh[:mm[:ss]]
  bool time(int32_t& out) {
    const bool negative = take('-');
    if (!negative) take('+');
    int32_t h = 0, m = 0, s = 0;
    if (!number(h, 0, 167)) return false;
    if (take(':')) {
      if (!number(m, 0, 59)) return false;
      if (take(':') && !number(s, 0, 59)) return false;
    }
    out = h * 3600 + m * 60 + s;
    if (negative) out = -out;
    return true;
  }

  bool rule(Rule& r) {
    if (!take(',')) return false;
    if (take('M')) {
      r.kind = Rule::kMonth;
      if (!number(r.month, 1, 12) || !take('.') || !number(r.week, 1, 5) || !take('.') || !number(r.day, 0, 6)) return false;
    } else if (take('J')) {
      r.kind = Rule::kJulian;
      if (!number(r.day, 1, 365)) return false;
    } else {
      r.kind = Rule::kDay;
      if (!number(r.day, 0, 365)) return false;
    }
    return !take('/') || time(r.time_s);
  }

 private:
  const char* s_;
};

// Seconds east of UTC at now. False if tz isn't a POSIX TZ string.
bool offsetAt(int64_t now, const char* tz, int32_t& offset, bool& dst) {
  Parser p(tz);
  int32_t west = 0;
  dst = false;
  if (!p.name() || !p.time(west)) return false;
  offset = -west;
  if (p.done()) return true;

  if (!p.name()) return false;
  int32_t dst_west = west - 3600;
  Rule start, end;
  start.month = 3, start.week = 2;  // the United States' rules, when the string has none
  end.month = 11, end.week = 1;
  Parser before = p;
  if (!p.done() && !p.take(',')) {
    if (!p.time(dst_west)) return false;
  } else {
    p = before;
  }
  if (!p.done() && (!p.rule(start) || !p.rule(end) || !p.done())) return false;

  const int32_t year = yearOf(now - west);
  const int64_t from = start.in(year) + west, to = end.in(year) + dst_west;
  dst = from < to ? (now >= from && now < to) : !(now >= to && now < from);
  if (dst) offset = -dst_west;
  return true;
}

}  // namespace

bool local(int64_t now, const char* tz, int32_t utc_offset_s, struct tm& out) {
  if (now <= 0) return false;
  int32_t offset = utc_offset_s;
  bool dst = false;
  if (tz && tz[0] && !offsetAt(now, tz, offset, dst)) {
    offset = utc_offset_s;
    dst = false;
  }
  const time_t t = static_cast<time_t>(now + offset);
  gmtime_r(&t, &out);
  out.tm_isdst = dst;
  return true;
}

}  // namespace clock_time
