// The rules of src/holiday/holiday_rule.h, on a desk: c++ -std=c++17 holiday_host_test.cpp && ./a.out
#include <cstdio>
#include <cstdlib>
#include "../../src/holiday/holiday_rule.h"
static int bad = 0, n = 0;
#define CHECK(x) do { n++; if (!(x)) { bad++; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
static time_t at(int y, int mo, int d, int h, int mi) { struct tm t = {}; t.tm_year = y - 1900; t.tm_mon = mo - 1; t.tm_mday = d; t.tm_hour = h; t.tm_min = mi; t.tm_isdst = -1; return mktime(&t); }
int main() {
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1); tzset();
  using namespace holiday;
  Day d;
  const char *a = "-- @upload-only\n-- @holiday 01-02 11:15\n-- words\n";
  CHECK(parse(a, strlen(a), d) && d.month == 1 && d.day == 2 && d.hour == 11 && d.minute == 15);
  CHECK(!parse("-- @holiday 13-02 11:15\n", 24, d));
  CHECK(!parse("-- @holiday 01-32 11:15\n", 24, d));
  CHECK(!parse("-- @holiday 01-02 24:15\n", 24, d));
  CHECK(!parse("-- @holiday 1-2 11:15   \n", 24, d));
  CHECK(!parse("-- @holiday 01-02 11:1", 22, d));          // cut short
  CHECK(!parse("-- nothing here\n", 16, d));
  CHECK(parse("-- @holiday 12-31 00:00", 23, d) && d.month == 12 && d.day == 31);
  Day o; o.month = 1; o.day = 2; o.hour = 11; o.minute = 15;
  CHECK(due(o, at(2027, 1, 1, 11, 14)) == kNone);          // a minute too early
  CHECK(due(o, at(2027, 1, 1, 11, 15)) == 86400);
  CHECK(due(o, at(2027, 1, 2, 11, 14)) == 60);
  CHECK(due(o, at(2027, 1, 2, 11, 15)) == 0);
  CHECK(due(o, at(2027, 1, 2, 23, 59)) == -(12 * 3600 + 44 * 60));
  CHECK(due(o, at(2027, 1, 3, 0, 0)) == kNone);
  CHECK(due(o, at(2027, 6, 1, 12, 0)) == kNone);
  CHECK(due(o, at(2028, 1, 1, 12, 0)) == 23 * 3600 + 15 * 60);
  Day ny; ny.month = 1; ny.day = 1; ny.hour = 0; ny.minute = 0;      // the window opens in the year before
  CHECK(due(ny, at(2027, 12, 31, 0, 0)) == 86400);
  CHECK(due(ny, at(2027, 12, 30, 23, 59)) == kNone);
  CHECK(due(ny, at(2028, 1, 1, 15, 0)) == -15 * 3600);
  Day s; s.month = 3; s.day = 28; s.hour = 12; s.minute = 0;          // the clocks go forward that night in 2027
  CHECK(due(s, at(2027, 3, 27, 13, 0)) != kNone && due(s, at(2027, 3, 28, 12, 0)) == 0);
  CHECK(better(10, kNone) && !better(kNone, 10) && !better(kNone, kNone));
  CHECK(better(10, 20) && !better(20, 10));                 // the nearer one to come
  CHECK(better(-10, 500) && !better(500, -10));             // a celebration going on before a countdown
  CHECK(better(0, 500) && !better(500, 0));                 // the moment itself
  CHECK(better(-10, -500) && !better(-500, -10));           // of the passed, the later
  printf("%d checks, %d failed\n", n, bad);
  return bad ? 1 : 0;
}
