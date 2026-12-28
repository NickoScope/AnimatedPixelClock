// The clocks on the Mac. chimes_host check                       the orders of striking, against the sources
//                       chimes_host wav out.wav id hour minute    as the panel mixes it, one channel, 48 kHz
#include "../../src/chimes/bells.h"
#include "../../src/chimes/chimes_score.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
using namespace chimes;
static Score sc;
static int id(const char *s) { for (int i = 0; i < kClocksN; i++) if (!strcmp(kClocks[i].id, s)) return i; return -1; }
static int count(const char *s, int h, int m, Voice v) { if (!compose(id(s), h, m, sc)) return -1; int n = 0; for (int i = 0; i < sc.n; i++) n += sc.s[i].voice == v; return n; }
static std::vector<float> render(int &voices) {
  static Bells b; b.stop(); std::vector<float> o; int k = 0; float x[256]; const uint32_t end = sc.s[sc.n - 1].at + 9000;
  const auto t0 = std::chrono::steady_clock::now();
  for (uint32_t f = 0; f < end * 48; f += 128) { while (k < sc.n && sc.s[k].at * 48 <= f) b.strike(sc.s[k++], 48000); memset(x, 0, sizeof x); b.add(x, 128); for (int i = 0; i < 128; i++) o.push_back(x[2 * i]); }
  voices = (int)(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 1e6 / (end / 1000.0));
  return o;
}
int main(int n, char **v) {
  if (n > 5 && !strcmp(v[1], "wav")) {
    if (!compose(id(v[3]), atoi(v[4]), atoi(v[5]), sc)) { printf("silent then\n"); return 1; }
    int us; const auto o = render(us); float top = 0; for (float x : o) top = fmaxf(top, fabsf(x));
    std::vector<int16_t> s; for (float x : o) s.push_back((int16_t)(fmaxf(-1, fminf(1, x)) * 32000));
    FILE *f = fopen(v[2], "wb"); uint32_t d = s.size() * 2, r = 48000, br = 96000, k = 36 + d, z = 16; uint16_t one = 1, al = 2, bi = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&k, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&z, 4, 1, f); fwrite(&one, 2, 1, f); fwrite(&one, 2, 1, f); fwrite(&r, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&al, 2, 1, f); fwrite(&bi, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&d, 4, 1, f); fwrite(s.data(), 2, s.size(), f); fclose(f);
    printf("%s %s:%s: %d strikes, %.1f s, begins %.2f s before, peak %.2f, %d us a second\n", v[3], v[4], v[5], sc.n, o.size() / 48000.0, sc.lead / 1000.0, top, us);
    return 0;
  }
  int bad = 0, done = 0;
  const auto is = [&](const char *what, long a, long b) { done++; if (a != b) { bad++; printf("%s: %ld, not %ld\n", what, a, b); } };
  for (int q = 1; q < 4; q++) { is("Westminster's quarters", count("westminster", 9, q * 15, QUARTER_BELL), 4 * q); is("the Kremlin's", count("kremlin", 9, q * 15, RUSSIAN), 9 * q); is("Whittington", count("whittington", 9, q * 15, TUBE), 8 * q); is("Canterbury", count("canterbury", 9, q * 15, TUBE), 6 * q); }
  is("Westminster at 15", count("westminster", 15, 0, BIG_BEN), 3); is("and its sixteen", count("westminster", 15, 0, QUARTER_BELL), 16); is("midnight is twelve", count("westminster", 0, 0, BIG_BEN), 12);
  compose(id("westminster"), 15, 0, sc); for (int i = 0; i < sc.n; i++) if (sc.s[i].voice == BIG_BEN) { is("Big Ben's first blow is the hour", sc.s[i].at, sc.lead); break; }
  is("the Kremlin at noon", count("kremlin", 12, 0, RUSSIAN), 48);
  is("Mayak is silent at a quarter", count("mayak", 9, 15, SINE), -1); is("Mayak's six", count("mayak", 9, 30, SINE), 6);
  compose(id("mayak"), 12, 0, sc); is("the sixth at noon, ms", lroundf(sc.s[sc.n - 1].len * 1000), 340); is("the sixth is the hour", sc.s[sc.n - 1].at, sc.lead);      // 340: ru.wikipedia
  static const struct { int h, m, n; } B[] = {{0, 30, 1}, {1, 0, 2}, {4, 0, 8}, {8, 0, 8}, {12, 0, 8}, {12, 30, 1}, {15, 30, 7}, {16, 0, 8}, {17, 30, 3}, {18, 0, 4}, {18, 30, 1}, {19, 0, 2}, {19, 30, 3}, {20, 0, 8}, {20, 30, 1}, {0, 0, 8}};
  for (const auto &x : B) { char w[40]; snprintf(w, sizeof w, "bells at %d:%02d", x.h, x.m); is(w, count("ship", x.h, x.m, SHIP), x.n); }
  is("the repeater at 12:59", count("repeater", 12, 59, GONG), 12 + 6 + 14); is("and at 2:49", count("repeater", 2, 49, GONG), 2 + 6 + 4);       // Patek Philippe's page; Wikipedia's example
  is("the cuckoo at five", count("cuckoo", 17, 0, PIPE), 10); is("at half past", count("cuckoo", 17, 30, PIPE), 2); is("at a quarter", count("cuckoo", 17, 15, PIPE), -1);
  is("BBC", count("bbc", 9, 0, SINE), 6); is("NHK", count("nhk", 9, 0, SINE), 3);
  int most = 0; float top = 0; const char *who = "";
  for (int c = 0; c < kClocksN; c++) for (int m = 0; m < 60; m += 15) if (compose(c, 12, m, sc)) {
    for (int i = 1; i < sc.n; i++) if (sc.s[i].at < sc.s[i - 1].at) { bad++; printf("%s: out of order\n", kClocks[c].id); break; }
    if (sc.n >= 96) { bad++; printf("%s: too many\n", kClocks[c].id); }
    int us; const auto o = render(us); if (us > most) most = us; for (float x : o) { if (!(x == x)) { bad++; printf("%s: not a number\n", kClocks[c].id); break; } if (fabsf(x) > top) { top = fabsf(x); who = kClocks[c].id; } }
  }
  if (top > 1.6f) { bad++; printf("%s peaks at %.2f\n", who, top); }
  printf("chimes: %d clocks, %d checks, %d wrong; the loudest %s %.2f; %d us of a second here\n", kClocksN, done, bad, who, top, most);
  return bad != 0;
}
