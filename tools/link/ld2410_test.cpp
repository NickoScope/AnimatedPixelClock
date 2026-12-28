// c++ -std=c++11 -Wall -Wextra -fsanitize=address,undefined tools/link/ld2410_test.cpp -o /tmp/t && /tmp/t
// The two reports are the examples of Hi-Link's own paper (LD2410C serial protocol V1.09, 2.3.2).
#include <stdio.h>
#include <stdlib.h>
#include <vector>
#include "../../xiao/src/ld2410.h"
typedef std::vector<uint8_t> B;
static int all = 0, bad = 0;
static void is(bool ok, const char *what) { all++; if (!ok) { bad++; printf("FAIL %s\n", what); } }
static int feed(Ld2410 &r, const B &b) { int n = 0; for (uint8_t x : b) n += r.feed(x); return n; }
static B say(uint8_t state, uint16_t move, uint16_t still, uint16_t cm) {
  return B{0xF4,0xF3,0xF2,0xF1,0x0D,0,2,0xAA,state,(uint8_t)move,(uint8_t)(move>>8),50,(uint8_t)still,(uint8_t)(still>>8),60,(uint8_t)cm,(uint8_t)(cm>>8),0x55,0,0xF8,0xF7,0xF6,0xF5};
}
int main() {
  const B plain{0xF4,0xF3,0xF2,0xF1,0x0D,0x00,0x02,0xAA,0x02,0x51,0x00,0x00,0x00,0x00,0x3B,0x00,0x00,0x55,0x00,0xF8,0xF7,0xF6,0xF5};
  const B engineer{0xF4,0xF3,0xF2,0xF1,0x23,0x00,0x01,0xAA,0x03,0x1E,0x00,0x3C,0x00,0x00,0x39,0x00,0x00,0x08,0x08,0x3C,0x22,0x05,0x03,0x03,0x04,0x03,0x06,0x05,
                   0x00,0x00,0x39,0x10,0x13,0x06,0x06,0x08,0x04,0x60,0x01,0x55,0x00,0xF8,0xF7,0xF6,0xF5};
  { Ld2410 r; is(feed(r, plain) == 1, "the plain example"); is(r.last.state == 2 && r.last.moveCm == 0x51 && r.last.stillE == 0x3B, "its numbers"); }
  { Ld2410 r; is(feed(r, engineer) == 1, "the engineer's example"); is(r.last.state == 3 && r.last.moveCm == 30 && r.last.moveE == 60 && r.last.stillE == 57, "its numbers");
    is(Ld2410::far(r.last) == 30, "no distance of its own: the target's"); }
  { Ld2410 r; feed(r, say(2, 0, 210, 230)); is(Ld2410::far(r.last) == 230, "its own distance first"); feed(r, say(0, 300, 300, 300)); is(!Ld2410::far(r.last), "nobody is nowhere"); }
  { Ld2410 r; is(feed(r, say(5, 0, 0, 0)) == 0 && r.good == 1, "measuring the empty room is not a report"); }
  { Ld2410 r; B b(plain.begin() + 9, plain.end()); b.insert(b.end(), plain.begin(), plain.end()); is(feed(r, b) == 1, "from the middle of one"); }
  { Ld2410 r; B b{0xF4, 0xF4, 0xF3, 0xF4}; b.insert(b.end(), plain.begin(), plain.end()); is(feed(r, b) == 1, "a head begun twice"); }
  for (size_t cut = 1; cut < plain.size(); cut++) {               // a hole: the next but one is whole again at the latest
    Ld2410 r; B b(plain.begin(), plain.begin() + cut); for (int k = 0; k < 3; k++) b.insert(b.end(), plain.begin(), plain.end());
    is(feed(r, b) >= 2, "after a cut one");
  }
  for (size_t at : {6u, 7u, 17u, 18u, 19u, 22u}) { Ld2410 r; B b = plain; b[at] ^= 0x11; is(feed(r, b) == 0, "a spoiled frame byte"); }
  { Ld2410 r; B b{0xF4,0xF3,0xF2,0xF1,0xFF,0xFF}; b.insert(b.end(), plain.begin(), plain.end()); is(feed(r, b) == 1 && r.bad == 1, "a length that cannot be"); }
  { Ld2410 r; srand(1); int n = 0; for (int i = 0; i < 2000000; i++) n += r.feed((uint8_t)rand()); is(n == 0, "noise says nothing"); }
  printf("ld2410: %d checks, %d wrong\n", all, bad);
  return bad != 0;
}
