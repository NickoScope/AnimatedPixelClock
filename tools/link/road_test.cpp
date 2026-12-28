// Host test of src/net/road.h.
#include <stdio.h>
#include "../../src/net/road.h"
int main() {
  int bad = 0, n = 0;
  const auto is = [&](bool ok, const char *what) { n++; if (!ok) { bad++; printf("FAIL %s\n", what); } };
  Road r; uint32_t t = 0xFFFFFF00u;                              // the clock goes round meanwhile
  is(r.pick(t) == Road::SENSE, "the Sense first");
  r.note(Road::SENSE, 20, t); is(r.pick(t + 1000) == Road::SENSE, "fast: stay");
  r.note(Road::SENSE, 0, t + 2000); is(r.pick(t + 3000) == Road::OWN, "broke: the other");
  r.note(Road::OWN, 0, t + 4000); is(r.pick(t + 5000) == Road::SENSE, "both broke: the Sense again");
  r.note(Road::SENSE, 2, t + 6000); r.note(Road::OWN, 5, t + 7000); is(r.pick(t + 8000) == Road::OWN, "both slow: the faster");
  r.note(Road::OWN, 1, t + 9000); is(r.pick(t + 10000) == Road::SENSE, "and back");
  r.note(Road::OWN, 30, t + 11000); is(r.pick(t + 12000) == Road::OWN, "a good road is kept");
  is(r.pick(t + 6000 + Road::kKept) == Road::SENSE, "ten minutes later the Sense is tried anew");
  printf("road: %d checks, %d wrong\n", n, bad);
  return bad != 0;
}
