#pragma once
// A festive screen names its day in its first lines: "-- @holiday 01-02 11:15", month-day and the hour of the moment,
// every year. It has the panel from a day before that moment to the end of that day. Plain rules, tried on a desk:
// tools/holiday/check_holiday.py.
#include <stdint.h>
#include <string.h>
#include <time.h>

namespace holiday {
struct Day { uint8_t month = 0, day = 0, hour = 0, minute = 0; };
constexpr long kBefore = 24L * 3600, kNone = 0x7fffffffL;

inline bool parse(const char *t, size_t len, Day &d) {
  static const char kTag[] = "@holiday ";
  const size_t tag = sizeof kTag - 1;
  for (size_t i = 0; i + tag + 11 <= len; i++) {
    if (memcmp(t + i, kTag, tag)) continue;
    const char *p = t + i + tag;
    auto two = [p](int k) { return p[k] >= '0' && p[k] <= '9' && p[k + 1] >= '0' && p[k + 1] <= '9' ? (p[k] - '0') * 10 + (p[k + 1] - '0') : -1; };
    const int mo = two(0), da = two(3), h = two(6), mi = two(9);
    if (p[2] != '-' || p[5] != ' ' || p[8] != ':' || mo < 1 || mo > 12 || da < 1 || da > 31 || h < 0 || h > 23 || mi < 0 || mi > 59) return false;
    d.month = (uint8_t)mo; d.day = (uint8_t)da; d.hour = (uint8_t)h; d.minute = (uint8_t)mi;
    return true;
  }
  return false;
}
// Seconds from now to its moment while it has the panel (below zero after the moment); kNone: it is not its time.
inline long due(const Day &d, time_t now) {
  struct tm l;
  localtime_r(&now, &l);
  for (int y = l.tm_year; y <= l.tm_year + 1; y++) {
    struct tm m = {};
    m.tm_year = y; m.tm_mon = d.month - 1; m.tm_mday = d.day; m.tm_hour = d.hour; m.tm_min = d.minute; m.tm_isdst = -1;
    const time_t at = mktime(&m);
    struct tm e = {};
    e.tm_year = y; e.tm_mon = d.month - 1; e.tm_mday = d.day + 1; e.tm_isdst = -1;
    const time_t end = mktime(&e);
    if (now >= at - kBefore && now < end) return (long)(at - now);
  }
  return kNone;
}
// Of two: is a the one to show? The one whose moment has come, its day still going: a celebration is not cut short by
// tomorrow's countdown. Of two such, the one that began last; of two still to come, the nearest.
inline bool better(long a, long b) {
  if (a == kNone) return false;
  if (b == kNone) return true;
  if ((a > 0) != (b > 0)) return a <= 0;
  return a > 0 ? a < b : a > b;
}
}  // namespace holiday
