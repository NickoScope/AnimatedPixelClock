#pragma once
// What each clock strikes at a quarter past, half past, a quarter to, and on the hour: the order of the originals.
// README.md says where each comes from. Plain C++: tools/chimes.
#include "bells.h"
#include <math.h>

namespace chimes {
struct About { const char *id, *ru, *what; };
static const About kClocks[] = {
  {"westminster", "Биг-Бен, Вестминстер", "Каждая четверть своя, час бьёт Большой колокол; первый удар ровно в :00"},
  {"kremlin", "Кремлёвские куранты", "Перебор колоколов 1, 2, 3 и 4 раза, затем часы"},
  {"mayak", "Радио «Маяк»", "В :00 и :30 позывные на вибрафоне и шесть сигналов, шестой ровно в срок"},
  {"ship", "Корабельная рында", "Склянки каждые полчаса, парами, с учётом собачьих вахт"},
  {"repeater", "Минутный репетир", "Часы низко, четверти двойным, минуты высоко"},
  {"cuckoo", "Часы с кукушкой", "Кукует столько, сколько часов, с гонгом; в половину один раз"},
  {"whittington", "Уиттингтон", "Восемь колоколов, четыре четверти"},
  {"michael", "Сент-Майкл", "Восемь колоколов из Чарльстона"},
  {"trinity", "Тринити, Нью-Йорк", "Шесть колоколов, 1910"},
  {"canterbury", "Кентербери", "Шесть колоколов, 1913"},
  {"winchester", "Винчестер", "Шесть колоколов собора"},
  {"school", "Японская школа", "Кин-кон-кан-кон, каждый час"},
  {"bbc", "Сигналы BBC", "Пять коротких и длинный, ровно в :00"},
  {"nhk", "Сигнал NHK, Япония", "Три по 440 Гц и 880 Гц ровно в :00"},
};
static const int kClocksN = sizeof kClocks / sizeof kClocks[0];
struct Score { Strike s[96]; int n; uint32_t lead; };                  // lead: how long before the moment it begins

struct Maker {
  Score &o; float t;
  void hit(Voice v, float hz, float loud = 1, float len = 0) { if (o.n < 96) o.s[o.n++] = {(uint32_t)(t * 1000 + .5f), v, hz, loud, len}; }
};
inline float midi(int k) { return 440 * powf(2, (k - 69) / 12.f); }
// h 0..23, m 0..59. false: this clock is silent then, as the original is.
inline bool compose(int clock, int h, int m, Score &o) {
  o.n = 0; o.lead = 0;
  Maker p = {o, 0};
  const int q = m / 15, h12 = (h + 11) % 12 + 1; const bool on = m % 15 == 0, hour = m == 0;
  if (clock < 0 || clock >= kClocksN) return false;
  if (clock != 4 && !on) return false;                                 // only the repeater tells any minute
  // Tunes of the towers and the tall clocks: phrases of the bells' numbers, 1 the lowest
  const auto phrases = [&](const char *const *sets, const int *keys, Voice v, float beat, int per, bool last, float hz = 0) {
    static const char *const kOrder[4] = {"2345", "1", "23", "451"};   // which of the five, by the quarter
    for (const char *k = kOrder[q]; *k; k++) {
      const char *n = sets[*k - '1'];
      for (int i = 0; i < per; i++) { const int b = n[i] - '1'; p.hit(v, hz ? hz * keys[b] / 100 : midi(keys[b]), .72f); p.t += beat; }
      if (last) p.t += beat;                                           // the last one of a phrase is held twice as long
      else p.t += beat * .5f;
    }
  };
  switch (clock) {
  case 0: {                                                            // hertz of the four bells' nominals, 1969
    static const char *const P[5] = {"4321", "2431", "2342", "4231", "1342"}; static const int K[4] = {50514, 67899, 77097, 86975};
    static const float beat = .98f;
    phrases(P, K, QUARTER_BELL, beat, 4, true, 1);
    if (hour) { o.lead = (uint32_t)((p.t + 1.4f) * 1000 + .5f); p.t += 1.4f; for (int i = 0; i < h12; i++) { p.hit(BIG_BEN, 165, 1); p.t += 4.115f; } }
    return true;
  }
  case 1: {                                                            // nine quarter bells one after another downwards; the pitches by the weights
    static const float K[9] = {1244, 1109, 1047, 932, 831, 740, 698, 622, 554};
    for (int r = 0; r < (hour ? 4 : q); r++) { for (int i = 0; i < 9; i++) { p.hit(RUSSIAN, K[i], .62f + .03f * i); p.t += .36f; } p.t += .55f; }
    if (hour) { p.t += 1.6f; for (int i = 0; i < h12; i++) { p.hit(RUSSIAN, 311, 1.15f); p.t += 3.1f; } }
    return true;
  }
  case 2: {                                                            // D F A F  G2 F E  A2 G2 D4 | F A c c  d2 c B  A4, a crotchet 70
    if (m % 30) return false;
    static const struct { uint8_t k, l; } A[] = {{62, 1}, {65, 1}, {69, 1}, {65, 1}, {67, 2}, {65, 1}, {64, 1}, {69, 2}, {67, 2}, {62, 4}}, B[] = {{65, 1}, {69, 1}, {72, 1}, {72, 1}, {74, 2}, {72, 1}, {70, 1}, {69, 4}};
    const int n = hour ? 10 : 8;
    for (int i = 0; i < n; i++) { const auto &x = hour ? A[i] : B[i]; p.hit(VIBRA, midi(x.k + 12), .8f); p.t += x.l * .4286f; }
    p.t += .8f;
    for (int i = 0; i < 5; i++) { p.hit(SINE, 1000, .55f, .1f); p.t += 1; }
    o.lead = (uint32_t)(p.t * 1000 + .5f);
    p.hit(SINE, 1000, .55f, (100 + 20 * h) / 1000.f);                  // the sixth says the hour by its length
    return true;
  }
  case 3: {
    if (m % 30) return false;
    int n = ((h * 60 + m) / 30) % 8; if (!n) n = 8;
    const int at = h * 60 + m; if (at > 18 * 60 && at < 20 * 60) n -= 4;      // the second dog watch counts anew
    for (int i = 0; i < n; i++) { p.hit(SHIP, 1175, i & 1 ? .85f : 1); p.t += i & 1 ? 1.25f : .42f; }
    return true;
  }
  case 4: {
    for (int i = 0; i < h12; i++) { p.hit(GONG, 1568, .9f); p.t += .52f; }
    p.t += .45f;
    for (int i = 0; i < q; i++) { p.hit(GONG, 2093, .85f); p.t += .20f; p.hit(GONG, 1568, .85f); p.t += .56f; }
    if (q) p.t += .40f;
    for (int i = 0; i < m % 15; i++) { p.hit(GONG, 2093, .8f); p.t += .42f; }
    return true;
  }
  case 5: {
    if (m % 30) return false;
    for (int i = 0; i < (hour ? h12 : 1); i++) { p.hit(PIPE, 698.5f, .8f, .20f); p.t += .36f; p.hit(PIPE, 587.3f, .85f, .34f); p.t += .42f; p.hit(COIL, 311, .8f); p.t += .78f; }
    return true;
  }
  case 6: case 7: {
    static const int K6[8] = {62, 64, 66, 67, 69, 71, 73, 74}, K7[8] = {65, 67, 69, 70, 72, 74, 76, 77};
    static const char *const P6[5] = {"87654321", "82736451", "86427531", "87436521", "24685231"}, *const P7[5] = {"87654321", "82347561", "54362781", "78342561", "57384261"};
    phrases(clock == 6 ? P6 : P7, clock == 6 ? K6 : K7, TUBE, .40f, 8, false);
    if (hour) { p.t += 1; for (int i = 0; i < h12; i++) { const int k = clock == 6 ? 50 : 53; p.hit(TUBE, midi(k), 1); p.hit(TUBE, midi(k + 7), .5f); p.t += 2.1f; } }
    return true;
  }
  case 8: case 9: case 10: {
    static const int K8[6] = {62, 67, 69, 71, 72, 74}, K9[6] = {62, 64, 66, 67, 69, 71}, K10[6] = {60, 62, 64, 65, 67, 69};
    static const char *const P8[5] = {"654321", "354231", "645321", "543263", "615432"}, *const P10[5] = {"642135", "124653", "642531", "236512", "624351"};
    if (clock == 9) {                                                  // Canterbury keeps no common five: written out
      static const char *const Q[4] = {"316425462513316425465321", "642531", "246315462513", "164235462513642351"};
      int i = 0; for (const char *n = Q[q]; *n; n++) { p.hit(TUBE, midi(K9[*n - '1']), .72f); p.t += .46f; if (++i % 6 == 0) p.t += .46f; }
    } else phrases(clock == 8 ? P8 : P10, clock == 8 ? K8 : K10, TUBE, .46f, 6, true);
    if (hour) { p.t += 1; for (int i = 0; i < h12; i++) { const int k = clock == 10 ? 48 : 50; p.hit(TUBE, midi(k), 1); p.hit(TUBE, midi(k + 7), .5f); p.t += 2.1f; } }
    return true;
  }
  case 11: {
    if (!hour) return false;
    static const char *const P[4] = {"2431", "2342", "4231", "1342"}; static const int K[4] = {60, 65, 67, 69};
    for (const char *n : P) { for (int i = 0; i < 4; i++) { p.hit(SCHOOL, midi(K[n[i] - '1']), .8f); p.t += .72f; } p.t += .72f; }
    return true;
  }
  case 12:
    if (!hour) return false;
    for (int i = 0; i < 5; i++) { p.hit(SINE, 1000, .55f, .1f); p.t += 1; }
    o.lead = 5000; p.hit(SINE, 1000, .55f, .5f);
    return true;
  default:
    if (!hour) return false;
    for (int i = 0; i < 3; i++) { p.hit(SINE, 440, .6f, .1f); p.t += 1; }
    o.lead = 3000; p.hit(PURE, 880, 1);
    return true;
  }
}
}  // namespace chimes
