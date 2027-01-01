// c++ -std=c++17 -I src tools/tap/tap_host_test.cpp -o /tmp/tap_test && /tmp/tap_test
#include <cstdio>
#include <cstdlib>
#include "tap/tap_model.h"
using namespace tap;
static int bad = 0, all = 0;
#define OK(c) do { all++; if (!(c)) { bad++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static unsigned rnd = 12345;
static int jit(int ms, int pct) { rnd = rnd * 1103515245u + 12345u; int j = (int)((rnd >> 8) % (2 * pct + 1)) - pct; return ms + ms * j / 100; }
// knock a rhythm into a detector sample by sample, as the chip gives it: 200 samples a second, a noise of +-noise
static bool knock(const int *gaps, int n, Pattern *out, int noise, int pct, float thr, uint32_t end) {
  Detector d; Collector c; uint32_t t = 1000; int next = 0, at = 1500;
  int times[10]; times[0] = at; for (int i = 1; i < n; i++) times[i] = times[i - 1] + jit(gaps[i - 1], pct);
  for (int ms = 0; ms < times[n - 1] + 2500; ms += 5) {
    rnd = rnd * 1103515245u + 12345u; int16_t z = (int16_t)(8192 + (int)((rnd >> 8) % (2 * noise + 1)) - noise);
    int16_t x = 0;
    if (next < n && ms >= times[next]) { x = 3000; next++; }          // the knock, then the case rings for 30 ms
    else if (next && ms - times[next - 1] < 30) x = (int16_t)((ms / 5 % 2) ? 700 : -700);
    if (d.feed(t + ms, x, 0, z, thr)) c.hit(t + ms);
    if (c.take(t + ms, end, out)) return true;
  }
  return false;
}
int main() {
  const int one[1] = {0}, fast2[] = {200}, slow2[] = {650}, fast3[] = {200, 200}, ffs[] = {200, 650}, sff[] = {650, 200}, slow3[] = {650, 650};
  struct { const int *g; int n; } cmd[6] = {{one, 1}, {fast2, 2}, {slow2, 2}, {fast3, 3}, {ffs, 3}, {sff, 3}};
  Pattern slots[6];
  for (int s = 0; s < 6; s++) {                                   // teach six
    Learner L; L.start(); Pattern p, out; int like = -1; LearnSay say = kLearnMore;
    for (int r = 0; r < 3; r++) { OK(knock(cmd[s].g, cmd[s].n, &p, 40, 12, 600, 1400)); OK(p.n == cmd[s].n); say = L.add(p, slots, 6, &out, &like); }
    OK(say == kLearnDone);
    if (say == kLearnDone) slots[s] = out;
  }
  const uint32_t end = endPause(slots);
  OK(end >= 900 && end <= 1400);
  int right = 0, wrong = 0, none = 0;
  for (int k = 0; k < 600; k++) {                                 // knock them again, 15 % off in every pause, noisy
    const int s = k % 6; Pattern p;
    if (!knock(cmd[s].g, cmd[s].n, &p, 60, 15, 600, end)) { none++; continue; }
    const int m = match(p, slots);
    if (m == s) right++; else if (m < 0) none++; else wrong++;
  }
  printf("600 knocked: %d right, %d not known, %d taken for another\n", right, none, wrong);
  OK(right >= 594); OK(wrong == 0);
  { Pattern p; OK(knock(slow3, 3, &p, 40, 5, 600, end)); OK(match(p, slots) < 0); }        // never taught
  { Learner L; L.start(); Pattern p, out; int like = -1; LearnSay say = kLearnMore; Pattern five[5]; for (int i = 0; i < 5; i++) five[i] = slots[i];
    for (int r = 0; r < 3; r++) { knock(fast2, 2, &p, 40, 5, 600, 1400); say = L.add(p, five, 5, &out, &like); }
    OK(say == kLearnTaken && like == 1); }                                                   // the same as command 2
  { Learner L; L.start(); Pattern a, b, out; knock(fast2, 2, &a, 40, 5, 600, 1400); knock(slow2, 2, &b, 40, 5, 600, 1400);
    OK(L.add(a, slots, 0, &out, nullptr) == kLearnMore); OK(L.add(b, slots, 0, &out, nullptr) == kLearnDiffers); OK(L.got() == 1); }
  { Detector d; int hits = 0, found = 0; float env = 0;            // music whose loudness jumps: bass hits every 400 ms
    for (int ms = 0; ms < 60000; ms += 5) { rnd = rnd * 1103515245u + 12345u;
      const float ref = (ms % 400 < 60) ? 9000.f : 1500.f;                                  // what the panel plays
      const int shake = (int)(ref * 0.22f);                                                 // comes through to the chip
      int16_t x = (int16_t)(((ms / 5) % 2 ? shake : -shake) / 2 + (int)((rnd >> 8) % 61) - 30);
      const bool knockNow = ms >= 30000 && ms % 3000 == 1000;                               // ten real knocks in the second half
      if (knockNow) x += 5000;                                                              // a knock has to be stronger than the beat
      (void)env;
      if (d.feed(1000 + ms, x, 0, 8192, 600, ref)) { if (ms >= 30000 && ms % 3000 >= 1000 && ms % 3000 < 1040) found++; else if (ms > 5000) hits++; } }
    printf("60 s of music with bass hits: %d false after 5 s of listening, %d of 10 knocks found, coupling %.2f\n", hits, found, d.coupling());
    OK(hits == 0); OK(found >= 9); }
  { Detector d; int hits = 0; for (int ms = 0; ms < 20000; ms += 5) { rnd = rnd * 1103515245u + 12345u;      // shaking with no reference
      if (d.feed(1000 + ms, (int16_t)((int)((rnd >> 8) % 801) - 400), 0, 8192, 600)) hits++; }
    printf("20 s of shaking without a knock: %d false\n", hits); OK(hits <= 1); }
  { const int nine[] = {150, 150, 150, 150, 150, 150, 150, 150}; Pattern p; OK(knock(nine, 9, &p, 40, 0, 600, 1400)); OK(p.n == 0); }
  printf("%d checks, %d failed\n", all, bad);
  return bad ? 1 : 0;
}
