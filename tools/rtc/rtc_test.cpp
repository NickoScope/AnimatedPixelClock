// The clock chip's registers against the C library, and its rate on made-up crystals.
//   c++ -std=c++11 -fsanitize=address,undefined -Isrc/rtc tools/rtc/rtc_test.cpp -o /tmp/t && /tmp/t
#include "rtc_chip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <initializer_list>
using namespace rtcchip;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { bad++; printf("FAIL %d %s\n", __LINE__, #x); } } while (0)
int main() {
  uint8_t r[7];
  for (uint32_t t = 1767225600u; t < 4102444800u; t += 43201 + rand() % 40000) {        // 2026 to 2099
    encode(t, r); time_t c = (time_t)t; struct tm g; gmtime_r(&c, &g);
    if (decode(r) != t || unbcd(r[0]) != g.tm_sec || unbcd(r[1]) != g.tm_min || unbcd(r[2]) != g.tm_hour || unbcd(r[3]) != g.tm_mday || r[4] != g.tm_wday || unbcd(r[5]) != g.tm_mon + 1 || unbcd(r[6]) != g.tm_year - 100) { bad++; printf("FAIL at %u\n", t); break; }
  }
  encode(1798318800u, r); CHECK(decode(r) == 1798318800u);
  uint8_t x[7]; memcpy(x, r, 7); x[0] |= 0x80; CHECK(!decode(x));                       // it has stood
  const uint8_t reset[7] = {0x80, 0, 0, 1, 6, 1, 0}, zero[7] = {0, 0, 0, 1, 6, 1, 0}; CHECK(!decode(reset) && !decode(zero));
  const uint8_t ff[7] = {0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, feb[7] = {0, 0, 0, 0x29, 0, 2, 0x27}, apr[7] = {0, 0, 0, 0x31, 0, 0x04, 0x27}; CHECK(!decode(ff) && !decode(feb));
  (void)apr;
  for (int i = 0; i < 200000; i++) { for (uint8_t &b : x) b = (uint8_t)rand(); const uint32_t t = decode(x); if (t) { uint8_t y[7]; encode(t, y); if (decode(y) != t) { bad++; puts("FAIL round"); break; } } }
  // A crystal off by so much, compared once an hour with a network good to 30 ms.
  for (float ppm : {-180.f, -40.f, -7.f, -1.f, 0.f, 1.f, 12.f, 95.f, 250.f}) {
    Rate q; uint32_t now = 1800000000u; q.setAt = now; double ahead = 0; int changes = 0;
    for (int h = 0; h < 24 * 14; h++) { now += 3600; ahead += 3600 * (ppm - q.step * kPpmPerStep) / 1e6; const float seen = (float)ahead + (rand() % 61 - 30) / 1000.f; if (q.judge(now, seen)) { changes++; ahead = 0; q.setAt = now; } }
    const float left = ppm - q.step * kPpmPerStep; if (fabsf(left) > 3.7f || changes > 3) { bad++; printf("FAIL ppm %.0f: left %.2f after %d changes\n", ppm, left, changes); }
  }
  { Rate q; uint32_t now = 1800000000u; q.setAt = now; CHECK(!q.judge(now + 3600, 5)); CHECK(!q.judge(now - 10, 5)); CHECK(!q.judge(now + 90000, 3600)); CHECK(q.step == 0);
    CHECK(q.judge(now + 86400, 86400 * 40e-6f) && q.step == 9); q.setAt = now + 86400; CHECK(q.judge(now + 2 * 86400, 86400 * 80e-6f) && q.step == 0); }      // the wrong way: taken back
  puts(bad ? "rtc: FAILED" : "rtc: ok"); return bad;
}
