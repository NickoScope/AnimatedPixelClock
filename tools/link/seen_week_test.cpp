// c++ -std=c++11 -Wall -Wextra -fsanitize=address,undefined tools/link/seen_week_test.cpp -o /tmp/t && /tmp/t
#include <stdio.h>
#include "../../src/link/seen_week.h"
static int all = 0, bad = 0;
static void is(bool ok, const char *what) { all++; if (!ok) { bad++; printf("FAIL %s\n", what); } }
int main() {
  SeenWeek w; w.clear();
  is(w.whole() && w.total(20000) == -1 && w.seconds(20000, 0) == -1, "empty: nobody looked");
  w.put(20000, 0, 0); is(w.total(20000) == 0 && w.seconds(20000, 0) == 0, "nobody was here is not nobody looked");
  w.put(20000, 143, 605); w.put(20000, 60, 123); is(w.total(20000) == 720 && w.seconds(20000, 60) == 120, "in fives, 600 at most");
  w.put(20000, 144, 5); w.put(20000, -1, 5); w.put(-1, 0, 5); is(w.total(20000) == 720, "outside a day");
  for (int d = 20001; d < 20010; d++) w.put(d, 10, 300);
  is(w.total(20002) == -1 && w.total(20003) == 300 && w.total(20009) == 300, "seven days, the oldest goes");
  int n = 0; for (auto &x : w.d) n += x.no >= 20003; is(n == 7, "each once");
  w.clear(); for (int d = 0; d < 6; d++) w.put(20000 + d, 1, 60);
  w.put(29000, 1, 60); w.put(20006, 1, 60); is(w.day(20000) && w.day(20005) && w.day(20006) && !w.day(29000), "a day of a wrong clock goes first");
  w.d[2].p[3] = 121; is(!w.whole(), "a spoiled byte"); w.clear(); w.magic++; is(!w.whole(), "another file");
  printf("seen_week: %d checks, %d wrong\n", all, bad);
  return bad != 0;
}
