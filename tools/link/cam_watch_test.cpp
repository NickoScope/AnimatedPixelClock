// c++ -std=c++11 -Wall -Wextra -fsanitize=address,undefined tools/link/cam_watch_test.cpp -o /tmp/a && /tmp/a
#include <stdio.h>
#include "../../xiao/src/cam_watch.h"
static int n = 0, bad = 0;
#define CHECK(c) do { n++; if (!(c)) { bad++; printf("FAIL %d %s\n", __LINE__, #c); } } while (0)
int main() {
  CamWatch w;
  CHECK(!w.late(0)); CHECK(!w.late(4000000000u));      // no task yet: never late
  w.mark("picture", 15000, 1000);
  CHECK(!w.late(1000)); CHECK(!w.late(16000)); CHECK(w.late(16001) == 15001);
  CHECK(!w.late(999));                                 // the other core's clock was read a moment earlier
  w.mark("film", 150000, 16001); CHECK(!w.late(160000)); CHECK(w.late(166002)); CHECK(!strcmp(w.what(), "film"));
  w.mark("waiting", 15000, 0xFFFFF000u);               // the clock goes round after 49 days
  CHECK(!w.late(0xFFFFFFFFu)); CHECK(!w.late(1000)); CHECK(w.late(20000));
  w.mark("none", 0, 5); CHECK(!w.late(1000000));

  CamKeep k;
  memset(&k, 0xA5, sizeof k); CHECK(!k.good());        // noise after the power
  k.wake(); CHECK(k.good()); CHECK(!k.said[0]); CHECK(k.mayRestart()); CHECK(k.tries == 0);
  strcpy(k.said, "camera: stood"); CHECK(!k.good()); k.tries++; k.seal(); CHECK(k.good());
  k.wake(); CHECK(!strcmp(k.said, "camera: stood")); CHECK(k.tries == 1);          // over a restart
  k.tries = 2; CHECK(k.mayRestart()); k.tries = 3; CHECK(!k.mayRestart());
  k.seal(); k.said[3] ^= 1; k.wake(); CHECK(k.tries == 0 && !k.said[0]);           // one bit wrong: not believed
  memset(k.said, 'x', sizeof k.said); k.seal(); CHECK(strlen(k.said) == sizeof k.said - 1);
  printf("cam_watch: %d checks, %d wrong\n", n, bad);
  return bad != 0;
}
