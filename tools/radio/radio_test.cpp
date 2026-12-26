// The radio's movement on a made-up room: a few paths, a body that moves, sits or is not there, noise and a changing gain.
//   c++ -std=c++11 -fsanitize=address,undefined -Isrc/radio tools/radio/radio_test.cpp -o /tmp/t && /tmp/t
#include "radio_motion.h"
#include <stdio.h>
#include <stdlib.h>
#include <complex>
typedef std::complex<double> C;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { bad++; printf("FAIL %d %s\n", __LINE__, #x); } } while (0)
static double rnd() { double s = 0; for (int i = 0; i < 12; i++) s += rand() / (double)RAND_MAX; return s - 6; }
// Two antennas of the router, each with its own paths; at the second speed the other one is heard differently.
static void packet(int8_t *b, double body, double size, int speed) {      // body: metres of its path; size 0: nobody
  const double paths[][2] = {{4.0, 1}, {6.3, .5}, {9.1, .35}, {12.7, .2}}, gain = 9 * pow(2, rnd() * .2), phase = (speed ? 2.0 : 0) + rnd() * .1;
  for (int bin = 0; bin < 64; bin++) {
    const int sc = bin < 32 ? bin : bin - 64; const double f = 2.412e9 + sc * 312500.0; C h[2] = {0, 0};
    for (int t = 0; t < 2; t++) {
      for (auto &p : paths) h[t] += std::polar(p[1], -2 * M_PI * f * (p[0] * (t ? 1.07 : 1) + t * 15) / 3e8);
      h[t] += std::polar(size, -2 * M_PI * f * (body + t * 15.05) / 3e8);
    }
    const C all = (h[0] + h[1] * std::polar(.8, phase)) * gain + C(rnd(), rnd()) * .5;
    auto cut = [](double v) { return (int8_t)(v > 127 ? 127 : v < -128 ? -128 : lround(v)); };
    b[bin * 2] = cut(all.imag()); b[bin * 2 + 1] = cut(all.real());
  }
}
int main() {
  srand(4); static RadioMotion m; static RadioSomebody who; int8_t b[128]; uint32_t s = 0; double at = 7, sum[5] = {}; int moved[5] = {};
  const int parts[][2] = {{0, 300}, {1, 60}, {2, 300}, {0, 600}, {1, 20}};      // empty, walks, sits (breathes), empty, walks
  for (int p = 0; p < 5; p++) for (int i = 0; i < parts[p][1]; i++, s++) {
    for (int k = 0; k < 20; k++) {
      const double t = s + k / 20.0; const int speed = rand() % 5 == 0;
      if (parts[p][0] == 1) at = 7 + 1.5 * sin(t * .5); else if (parts[p][0] == 2) at = 7.4 + .005 * sin(t * 1.6);
      packet(b, at, parts[p][0] ? .25 : 0, speed); m.packet(b, 128, false, -60, speed);
    }
    const auto r = m.second(); CHECK((r.good || s < 15) && r.packets == 20 && r.rssi == -60);
    CHECK(m.shape(0).packets + m.shape(1).packets == 20 && m.shape(2).packets == 0);
    if (r.good) who.second(r.move, s);
    sum[p] += r.move; moved[p] += who.moving;
  }
  printf("move: empty %.2f, walks %.2f, sits %.2f, empty %.2f, walks %.2f; quiet %.2f line %.2f; seconds of movement %d %d %d %d %d\n", sum[0] / 300, sum[1] / 60, sum[2] / 300, sum[3] / 600, sum[4] / 20, who.quiet, who.line, moved[0], moved[1], moved[2], moved[3], moved[4]);
  // Whoever sits down or leaves is a change too, until the two minutes' mean has taken it in.
  CHECK(moved[0] == 0 && moved[1] > 45 && moved[3] < 300 && moved[4] > 10 && who.here(s, 60));
  CHECK(!m.second().good); m.packet(b, 60, false, 0, 1); for (int8_t &x : b) x = 0; m.packet(b, 128, true, 0, 1); CHECK(!m.second().good);
  puts(bad ? "radio: FAILED" : "radio: ok"); return bad;
}
