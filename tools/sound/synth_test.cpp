// Host test of lib/ns32_synth and the synthesizer's part of src/sound/snd_core.cpp: tools/sound/synth_test.sh.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <effects.h>
#include <gm_engine.h>
#include <mml.h>
#include "../../src/sound/snd_core.h"
using namespace ns32_synth;
static int n = 0, bad = 0;
#define IS(x) do { n++; if (!(x)) { bad++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

struct Ev { uint32_t t; int st, a, b; };
static std::vector<Ev> read(const char *text, std::string *err = nullptr) {
  std::string e; auto m = textToSmf(text, e); if (err) *err = e;
  std::vector<Ev> v; uint32_t t = 0; int run = 0;
  for (size_t i = 22; i + 2 < m.size();) {
    uint32_t d = 0; while (m[i] & 128) d = d << 7 | (m[i++] & 127); d = d << 7 | m[i++]; t += d;
    int st = m[i]; if (st & 128) { i++; if (st < 0xF0) run = st; } else st = run;
    if (st == 0xFF) { i++; const int l = m[i++]; i += l; continue; }
    const int two = midiDataLen(st) == 2; v.push_back({t, st, m[i], two ? m[i + 1] : 0}); i += 1 + two;
  }
  return v;
}
static uint32_t sum(const char *text) { std::string e; auto m = textToSmf(text, e); uint32_t h = 2166136261u; for (uint8_t b : m) h = (h ^ b) * 16777619u; return m.empty() ? 0 : h; }
static uint32_t endOf(const std::vector<Ev> &v) { uint32_t e = 0; for (auto &x : v) if ((x.st & 0xE0) == 0x80) e = x.t > e ? x.t : e; return e; }
static bool wrong(const char *t) { std::string e; read(t, &e); return !e.empty(); }

// How strong is f in x: Goertzel
static double tone(const std::vector<float> &x, double f) { double a = 0, b = 0; for (size_t i = 0; i < x.size(); i++) { a += x[i] * cos(6.283185307 * f * i / 48000); b += x[i] * sin(6.283185307 * f * i / 48000); } return 2 * sqrt(a * a + b * b) / x.size(); }
static double power(const std::vector<float> &x) { double s = 0; for (float v : x) s += v * v; return sqrt(s / x.size()); }
struct Play {                                   // the engine alone
  GmEngine e; std::vector<float> out, room;
  Play() { e.begin(48000, 16); }
  void go(double s) { for (int i = 0; i < (int)(s * 375); i++) { float b[256] = {}, r[128] = {}; e.render(b, 128, r); for (int k = 0; k < 128; k++) { out.push_back(b[2 * k] + b[2 * k + 1]); room.push_back(r[k]); } } }
  std::vector<float> cut(double from, double to) { return std::vector<float>(out.begin() + (long)(from * 48000), out.begin() + (long)(to * 48000)); }
};
static void *za(size_t k) { return calloc(1, k); }
static std::vector<float> speaker(const char *text, double s, int vol = 80) {      // the whole way to the loudspeaker
  static std::vector<SndCore *> keep; SndCore *c = new SndCore(za, free); keep.push_back(c); c->begin(16); c->volume(vol);
  std::string e; auto m = textToSmf(text, e); uint8_t *p = (uint8_t *)psram_calloc(m.size()); memcpy(p, m.data(), m.size()); const char *why = ""; if (!c->song(p, m.size(), false, &why)) printf("%s\n", why);
  std::vector<float> o; int16_t sp[256], tp[256]; for (int i = 0; i < (int)(s * 375); i++) { c->render(sp, tp, 128); for (int k = 0; k < 128; k++) o.push_back(sp[2 * k] / 32768.f); } return o;
}

int main() {
  // ---- what was written before sounds the same notes: the sums are of the library before 2.35
  IS(sum("t120 #1 @12 o5 l8 v90 c e g >c< g e c4 #2 @33 o2 l4 c g c g") == 996906114u);
  IS(sum("t84 #1 @5 o4 v64 [l8 d a >d f< a >d< a f c g >c e< g >c< g e]4 #10 l8 v72 [{kh} h {sh} h]4 #3 k-2 q40 {ceg}2. n60,4&8 p20 z90") == 4016477745u);
  IS(sum("Tune:d=4,o=5,b=125:8e6,8d6,2f#,c.") == 691886014u);
  // ---- ramps
  auto v = read("X40>120:1 c1"); int last = -1, many = 0; bool up = true; for (auto &x : v) if (x.st == 0xB0 && x.a == 11) { up = up && x.b > last; last = x.b; many++; }
  IS(up && many == 33 && last == 120);
  v = read("M50 c4 M0 d4"); IS(v[0].st == 0xB0 && v[0].a == 1 && v[0].b == 50);
  v = read("X100>100:1 c1"); many = 0; for (auto &x : v) many += x.a == 11 && x.st == 0xB0; IS(many == 1);
  for (const char *t : {"X", "X200 c", "X40>50 c", "X40>50: c", "X40>50:0 c", "H101 c", "W80 c", "W40 c", "S2 c", "Z c", "M10>200:1 c"}) IS(wrong(t));
  IS(!wrong("X40>110:2. c M0>60:4&8 d R90 B30>90:1 S1 S0 G20 H20 W60 !e"));
  // ---- alive, and yet the same every time and as long as written
  const char *alive = "H60 l8 v80 [c d e f]8", *still = "l8 v80 [c d e f]8";
  IS(sum(alive) == sum(alive) && sum(alive) != sum(still));
  auto a = read(alive), s = read(still); IS(a.size() == s.size() && endOf(a) <= 16 * 480 && (endOf(a) + 479) / 480 == (endOf(s) + 479) / 480);
  std::map<int, int> strengths; int far = 0, k = 0; for (auto &x : a) if (x.st == 0x90) { strengths[x.b]++; far = std::max(far, abs((int)x.t - 240 * k++)); } IS(strengths.size() > 5 && far > 0 && far <= 9);
  std::map<int, int> on; bool hung = false; for (auto &x : read("H100 W75 q100 l16 [c c c {ceg} d]20")) { if (x.st == 0x90) on[x.a]++; if (x.st == 0x80) on[x.a]--; } for (auto &x : on) hung = hung || x.second; IS(!hung);
  // ---- swing: the second eighth of a beat comes later, the beat does not; nothing between
  v = read("W66 l8 c d e f"); std::vector<uint32_t> at; for (auto &x : v) if (x.st == 0x90) at.push_back(x.t); IS(at.size() == 4 && at[0] == 0 && at[1] == 240 + 76 && at[2] == 480 && at[3] == 720 + 76);
  v = read("v80 !c d"); IS(v[0].b == 102); { int second = 0; for (auto &x : v) if (x.st == 0x90 && x.a == 62) second = x.b; IS(second == 80); } v = read("v120 !c"); IS(v[0].b == 127);
  // ---- the voice
  { Play p; p.e.midi(0xC0, 73, 0); p.e.midi(0xB0, 65, 127); p.e.midi(0xB0, 5, 40); p.e.midi(0x90, 57, 100); p.go(.3); p.e.midi(0x80, 57, 0); p.e.midi(0x90, 69, 100); p.go(.9);
    auto e = p.cut(.33, .37), l = p.cut(.9, 1.1); IS(tone(e, 440) < tone(l, 440) * .5 && tone(l, 440) > .02); }                  // from A3 up to A4, and it arrives
  { Play p; p.e.midi(0xC0, 73, 0); p.e.midi(0x90, 57, 100); p.go(.3); p.e.midi(0x80, 57, 0); p.e.midi(0x90, 69, 100); p.go(.5); auto e = p.cut(.40, .44); IS(tone(e, 440) > .02); }      // without G there is no slide
  { Play d, b; for (Play *p : {&d, &b}) { p->e.midi(0xC0, 48, 0); p->e.midi(0xB0, 74, p == &d ? 20 : 110); p->e.midi(0x90, 57, 100); p->go(1); } IS(tone(b.cut(.5, 1), 220 * 13) > 3 * tone(d.cut(.5, 1), 220 * 13)); }
  { Play p; p.e.midi(0xB0, 91, 0); p.e.midi(0x90, 60, 100); p.go(.2); IS(power(p.room) == 0 && power(p.out) > .01); }
  { Play lo, hi; lo.e.midi(0x90, 40, 100); hi.e.midi(0x90, 60, 100); lo.go(.3); hi.go(.3); IS(power(lo.room) / power(lo.out) < .5 * power(hi.room) / power(hi.out)); }
  { Play p; p.e.midi(0xB0, 64, 127); p.e.midi(0x90, 60, 100); p.go(.1); p.e.midi(0x80, 60, 0); p.go(.6); const double held = power(p.cut(.5, .7)); p.e.midi(0xB0, 64, 0); p.go(.5); IS(held > .003 && power(p.cut(1.1, 1.19)) < held * .2); }
  { Play p; for (int i = 0; i < 3; i++) { p.e.midi(0x90, 60, 100); p.go(.5); p.e.midi(0x80, 60, 0); p.go(.5); } double w = 0; auto x = p.cut(0, .4), y = p.cut(1, 1.4); for (size_t i = 0; i < x.size(); i++) w = std::max(w, (double)fabsf(x[i] - y[i])); IS(w > 1e-4); }      // twice the same note is not twice the same sound
  // ---- the string: in tune to six cents over five octaves, it rings, a soft pluck is darker, it stops when let go
  for (int prog : {25, 26, 34, 106}) for (int key = 33; key <= 88; key += 5) {
    Play p; p.e.midi(0xC0, prog - 1, 0); p.e.midi(0x90, key, 100); p.go(.6); const auto x = p.cut(.1, .5); const double f = 440 * pow(2, (key - 69) / 12.); double best = 0, at = 0;
    for (double c = -40; c <= 40; c += 1) { const double v = tone(x, f * pow(2, c / 1200)); if (v > best) best = v, at = c; }
    if (getenv("SHOW") || fabs(at) > 6) printf("@%d key %d: %+.0f cents, %.3f\n", prog, key, at, best); IS(fabs(at) <= 6);
  }
  { Play p; p.e.midi(0xC0, 25, 0); p.e.midi(0x90, 45, 100); p.go(1.5); IS(power(p.cut(1.2, 1.4)) > .1 * power(p.cut(.05, .25))); p.e.midi(0x80, 45, 0); p.go(.6); IS(power(p.cut(1.95, 2.05)) < .03 * power(p.cut(.05, .25)) && p.e.activeVoices() == 0); }
  { Play s, l; s.e.midi(0xC0, 24, 0); l.e.midi(0xC0, 24, 0); s.e.midi(0x90, 45, 30); l.e.midi(0x90, 45, 120); s.go(.4); l.go(.4); const auto a = s.cut(.02, .3), b = l.cut(.02, .3); IS(tone(b, 1100) / tone(b, 110) > 1.3 * tone(a, 1100) / tone(a, 110)); }
  // ---- recordings: a bank of one looped sine, 200 Hz at 32 kHz
  { using namespace ns32_synth;
    auto make = [](uint8_t set, uint32_t loop) { std::vector<uint8_t> b(sizeof(BankHead) + sizeof(Sample) + 1600 / 32 * 33); BankHead h; memcpy(h.magic, "NSB2", 4); h.count = 1; h.samples = 1600; h.crc = 0; memcpy(b.data(), &h, sizeof h);
      Sample s = {}; s.set = set; s.key = 55; s.hi = 127; s.vhi = 127; s.hz = 200; s.rate = 32000; s.len = 1600; s.loop = loop; s.level = 1; s.rel = 10; memcpy(b.data() + sizeof h, &s, sizeof s);
      for (int i = 0; i < 1600; i++) { uint8_t *k = b.data() + sizeof h + sizeof s + i / 32 * 33; k[0] = 7; k[1 + i % 32] = (uint8_t)(int8_t)lrint(100 * sin(2 * M_PI * 200 * i / 32000)); } return b; };
    std::vector<uint8_t> b = make(SET_VIOLIN, 160), c = make(SET_CARD, 160), d = make(SET_CARD, 1600), x = b; Play p;
    x[0] = 'X'; IS(!p.e.bank(x.data(), x.size())); IS(!p.e.bank(b.data(), b.size() - 1)); x = b; Sample s; memcpy(&s, &x[sizeof(BankHead)], sizeof s); s.len = 5000; memcpy(&x[sizeof(BankHead)], &s, sizeof s); IS(!p.e.bank(x.data(), x.size()));
    IS(p.e.bank(b.data(), b.size())); p.e.midi(0xC0, 40, 0);
    for (int key : {45, 57, 69, 74}) { Play q; q.e.bank(b.data(), b.size()); q.e.midi(0xC0, 40, 0); q.e.midi(0x90, key, 110); q.go(1.2); const double f = 440 * pow(2, (key - 69) / 12.); const auto y = q.cut(.2, 1.2); double b2 = 0; for (int c2 = -6; c2 <= 6; c2++) b2 = std::max(b2, tone(y, f * pow(2, c2 / 1200.)));      // the drift of a live player is 3 cents
      IS(b2 > 5 * tone(y, f * 1.03) && b2 > 5 * tone(y, f * .97)); q.e.midi(0x80, key, 0); q.go(.5); IS(q.e.activeVoices() == 0); }
    { std::vector<uint8_t> r = make(SET_DRUMS, 160); Play q; q.e.bank(r.data(), r.size()); for (int i = 0; i < 12; i++) { q.e.midi(0x99, 51, 90); q.go(.05); } IS(q.e.activeVoices() <= 2); q.e.midi(0x99, 49, 90); q.go(.05); IS(q.e.activeVoices() == 3); }      // one cymbal, however often it is struck
    // from the card: takes the place of its program alone, and gives the old memory back when it goes
    IS(p.e.instrument(73, c.data(), c.size()) == nullptr); IS(p.e.instrument(73, d.data(), d.size()) == c.data()); p.e.midi(0xC0, 73, 0); p.e.midi(0x90, 69, 100); p.go(.3); IS(p.e.activeVoices() == 0);      // no loop: it ends by itself
    p.e.midi(0x90, 69, 100); IS(p.e.instrument(73, nullptr, 0) == d.data()); IS(p.e.activeVoices() <= 1); p.go(.1); IS(p.e.instrument(73, nullptr, 0) == nullptr); IS(p.e.instrument(73, x.data(), 40) == x.data());
  }
  // ---- the loudspeaker
  { auto x = speaker("t60 @33 o1 v110 b1", 2); const double f = 61.735;  if (getenv("SHOW")) for (int h = 1; h < 8; h++) printf("%d: %.4f\n", h, tone(x, h * f)); IS(tone(x, 3 * f) + tone(x, 4 * f) + tone(x, 2 * f) > .8 * tone(x, f)); double top = 0; for (float z : x) { IS(z == z); top = std::max(top, (double)fabsf(z)); } IS(top < .99 && top > .05); }
  { auto x = speaker("t200 l16 v127 #1 @49 [{ceg>c<}]32 #2 @62 [{ceg>c<}]32 #3 @34 o2 [c]32 #10 [{ksc}]32", 3, 100); double top = 0; for (float z : x) top = std::max(top, (double)fabsf(z)); IS(top <= .99); }
  { auto q = speaker("v30 @49 {ceg}1", 2), l = speaker("v120 @49 {ceg}1", 2); const double d = 20 * log10(power(l) / power(q)); if (getenv("SHOW")) printf("%.1f dB\n", d); IS(d > 14 && d < 23.5); }      // 24 dB as written: loud and soft stay, a little nearer
  { auto x = speaker("@12 c16", 7); std::vector<float> t(x.end() - 48000, x.end()); IS(power(t) < 2e-4); }                                                       // it ends
  printf("synth: %d checks, %d wrong\n", n, bad);
  return bad != 0;
}
