// c++ -std=c++11 -Wall -Wextra -fsanitize=address,undefined tools/link/ap_choice_test.cpp -o /tmp/a && /tmp/a
#include <stdio.h>
#include "../../xiao/src/ap_choice.h"
static int n = 0, bad = 0;
#define CHECK(c) do { n++; if (!(c)) { bad++; printf("FAIL %d %s\n", __LINE__, #c); } } while (0)
int main() {
  uint8_t A[6] = {1}, B[6] = {2}, C[6] = {3};
  ApChoice p;
  const auto best = [&]() { const int a = p.worth(A, -56), b = p.worth(B, -67), c = p.worth(C, -82); return a >= b && a >= c ? 'A' : b >= c ? 'B' : 'C'; };
  CHECK(best() == 'A');                              // the strongest
  p.refused(A); CHECK(best() == 'B');                // it refuses: the next
  p.refused(B); CHECK(best() == 'A');                // both refuse: the strongest again, in turn
  p.refused(A); CHECK(best() == 'B' || best() == 'C');
  p.joined(A); CHECK(best() == 'A');                 // it has let in: as good as new
  for (int i = 0; i < 50; i++) p.refused(A);
  CHECK(p.worth(A, -56) == -56 - 60);                // no farther than that: a lone point is tried for ever
  for (uint8_t i = 10; i < 40; i++) { uint8_t m[6] = {i}; p.refused(m); CHECK(p.worth(m, -50) == -65); }   // many neighbours: the oldest is forgotten
  CHECK(p.worth(A, -56) == -56);
  p.joined(C); CHECK(p.worth(C, -82) == -82);
  printf("ap_choice: %d checks, %d wrong\n", n, bad);
  return bad != 0;
}
