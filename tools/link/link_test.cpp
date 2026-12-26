// The wire between the panel and the XIAO, tried on a computer.
//   c++ -std=c++11 -Wall -Wextra -fsanitize=address,undefined -Isrc/link tools/link/link_test.cpp -o /tmp/lt && /tmp/lt
#include "link_proto.h"
#include "../../xiao/src/air_quality.h"
#include "faces_db.h"
#include "lights.h"
#include <stdio.h>
#include <cmath>
#include <stdlib.h>
#include <vector>
#include <string>
using namespace lnk;
static int fails = 0;
#define CHECK(x) do { if (!(x)) { fails++; printf("FAIL %d %s\n", __LINE__, #x); } } while (0)
typedef std::vector<uint8_t> V;
static V frame(uint8_t t, uint8_t s, const void *d, size_t n) { V v(n + 8); CHECK(pack(v.data(), v.size(), t, s, d, n) == n + 8); return v; }
static void add(V &a, const V &b) { a.insert(a.end(), b.begin(), b.end()); }
static std::vector<int> read(Reader &r, const V &v) { std::vector<int> o; Frame f; for (uint8_t b : v) if (r.feed(b, f)) o.push_back(f.seq); while (r.idle(f)) o.push_back(f.seq); return o; }
int main() {
  CHECK(crc16((const uint8_t *)"123456789", 9) == 0x29B1);                      // the check value of CRC-16/CCITT-FALSE
  Knob k = {3, 1, 2, 0};
  { Reader r; Frame f; V v = frame(KNOB, 7, &k, sizeof k); int n = 0;
    for (uint8_t b : v) if (r.feed(b, f)) { n++; CHECK(f.type == KNOB && f.seq == 7 && f.n == sizeof k && !memcmp(f.data, &k, sizeof k)); }
    CHECK(n == 1 && !r.bad && !r.noise); }
  { Reader r; V v; std::string boot = "ESP-ROM:esp32s3-20210327\r\nBuild:Mar 27 2021\r\n"; v.assign(boot.begin(), boot.end()); add(v, frame(HELLO, 1, 0, 0)); CHECK(read(r, v) == std::vector<int>{1}); }
  { Reader r; V v = {0xA7}; add(v, frame(HELLO, 2, 0, 0)); v.push_back(0xA7); v.push_back(0x5C); add(v, frame(HELLO, 3, 0, 0));   // false starts right before true ones
    auto o = read(r, v); CHECK(o.size() == 2 && o[1] == 3); }
  { V v = frame(KNOB, 9, &k, sizeof k), g = frame(KNOB, 10, &k, sizeof k);     // any one broken bit: that frame is lost, never a wrong one, and the next is read
    for (size_t bit = 0; bit < v.size() * 8; bit++) { V w = v; w[bit / 8] ^= (uint8_t)(1 << (bit % 8)); add(w, g); add(w, g); add(w, V(300, 0)); add(w, g); Reader r; auto o = read(r, w); CHECK(!o.empty() && o.back() == 10); for (int s : o) CHECK(s == 10); } }
  { V v = frame(KNOB, 11, &k, sizeof k); for (size_t cut = 1; cut < v.size(); cut++) { V w(v.begin(), v.begin() + (long)cut); for (int i = 0; i < 3; i++) add(w, frame(HELLO, 12, 0, 0)); add(w, V(300, 1)); add(w, frame(HELLO, 13, 0, 0)); Reader r; auto o = read(r, w); CHECK(!o.empty() && o.back() == 13); } }
  { srand(5); Reader r; Frame f; size_t got = 0, sent = 0; for (int i = 0; i < 20000; i++) { V v; for (int n = rand() % 12; n--;) v.push_back((uint8_t)rand()); uint8_t d[kMaxData]; size_t n = (size_t)rand() % 40; for (size_t j = 0; j < n; j++) d[j] = (uint8_t)rand();
      add(v, frame(TEXT, (uint8_t)i, d, n)); sent++; for (uint8_t b : v) if (r.feed(b, f)) { if (f.type == TEXT) got++; } }
    printf("noise between frames: %zu of %zu read\n", got, sent); CHECK(got > sent * 97 / 100); }
  { uint8_t d[kMaxData]; for (size_t i = 0; i < kMaxData; i++) d[i] = (uint8_t)(i % 7 ? 0xA7 : 0x5C); Reader r; V v = frame(FW_DATA, 21, d, kMaxData), w; for (int i = 0; i < 5; i++) add(w, v); CHECK(read(r, w).size() == 5 && !r.bad);
    // a big frame cut short, then quiet: the ones after it are not held up
    Reader q; V x(v.begin(), v.begin() + 500); CHECK(read(q, x).empty()); CHECK(read(q, frame(KNOB, 22, &k, sizeof k)) == std::vector<int>{22}); }
  { V v = frame(KNOB, 30, &k, sizeof k); v[4] = 100; for (int i = 31; i < 40; i++) add(v, frame(KNOB, (uint8_t)i, &k, sizeof k)); Reader r; CHECK(read(r, v).size() == 9); }   // a broken length swallows nothing
  { for (uint32_t t : {0u, 7u, 8u, 0xFFFFFFFFu}) CHECK(moment(t) && (t == 0 || t - moment(t) == 0)); }       // never ahead of the clock
  { AirQuality q; uint32_t t = 0xFFFFF000u; const uint32_t from = t; CHECK(std::isnan(q.next(0, 40, t)));      // over the clock's wrap
    for (; t - from < 299000; t += 3000) CHECK(std::isnan(q.next(100000, 40, t)));
    t += 6000; CHECK(q.next(100000, 40, t) == 100); t += 3000;
    const float half = q.next(50000, 40, t); CHECK(half > 25 && half < 50);                                    // worse air
    t += 3000; CHECK(std::fabs(q.next(100000 * std::exp(-0.2f), 60, t) - 100) < 1);                           // damp, not dirty
    t += 3000; CHECK(q.next(200000, 40, t) == 100); t += 3000; CHECK(q.next(100000, 40, t) < 40);             // a new best
    for (int i = 0; i < 57600 * 3; i++) { t += 3000; q.next(100000, 40, t); } CHECK(q.next(100000, 40, t) > 85); }   // six days later that is the usual air
  { std::vector<FaceRecord> mem(kFaceMost); FacesDb d; d.begin(mem.data()); srand(3);                          // faces: near is near, far is far
    std::vector<std::vector<int8_t>> who(30, std::vector<int8_t>(::kFaceDim)); for (auto &f : who) for (auto &v : f) v = (int8_t)(rand() % 255 - 127);
    auto near = [&](int i) { std::vector<int8_t> f = who[i]; for (auto &v : f) { int x = v + rand() % 81 - 40; v = (int8_t)(x > 127 ? 127 : x < -127 ? -127 : x); } return f; };
    CHECK(!d.who(who[0].data()).name && sizeof(FaceRecord) == 564);
    for (int i = 0; i < 20; i++) for (int k = 0; k < 3; k++) CHECK(d.add(("P" + std::to_string(i)).c_str(), 20261226, near(i).data()));
    for (int i = 0; i < 30; i++) { FaceMatch m = d.who(near(i).data()); if (i < 20) CHECK(m.name && std::string(m.name) == "P" + std::to_string(i) && m.like > kFaceSure); else CHECK(m.like < kFaceLike); }
    for (int k = 0; k < 20; k++) CHECK(d.add("P1", 1, near(1).data())); CHECK(d.count() == 19 * 3 + kFaceOfOne);                   // nine of one at the most
    V file(d.data(), d.data() + d.size()); V broken = file; broken.resize(broken.size() - 100); broken[0] = 'X';
    std::vector<FaceRecord> mem2(kFaceMost); FacesDb e; e.begin(mem2.data()); CHECK(e.load(file.data(), file.size()) == d.count() && e.load(broken.data(), broken.size()) == d.count() - 2);
    CHECK(d.forget("P1") == kFaceOfOne && !d.forget("P1") && !d.add("", 1, who[0].data()) && !d.add(std::string(44, 'a').c_str(), 1, who[0].data())); d.forget("P0");
    CHECK(!d.who(near(1).data()).name || d.who(near(1).data()).like < kFaceLike); }
  { lights::Memory M; lnk::Light L = {lights::SOLID, 255, 255, 255, 0, 0, 255, 100, 50, 15, 0}; uint8_t o[lights::kMost * 3]; float m[32]; for (float &b : m) b = 1;          // the strip
    CHECK(lights::frame(M, L, 0, nullptr, o) <= lights::kMostMa && o[0] == o[44] && o[0] > 100 && o[0] < 255);                                        // full white is held to the limit
    L.count = 144; CHECK(lights::frame(M, L, 0, nullptr, o) <= lights::kMostMa); L.count = 0; lights::frame(M, L, 0, nullptr, o); L.count = 200; lights::frame(M, L, 0, nullptr, o); L.count = 1; CHECK(lights::frame(M, L, 9, nullptr, o) > 0);
    L.count = 15; L.bright = 40; for (int e = 0; e < lights::EFFECTS + 1; e++) { L.effect = (uint8_t)e; long lit = 0; bool moves = false; uint8_t was[45] = {};
      for (uint32_t t = 0; t < 60000; t += 20) { CHECK(lights::frame(M, L, t, lights::hears((uint8_t)e) ? m : nullptr, o) <= lights::kMostMa); for (int i = 0; i < 45; i++) lit += o[i]; moves |= t && memcmp(was, o, 45); memcpy(was, o, 45); if (lights::hears((uint8_t)e)) for (int k = 0; k < 32; k++) m[k] = t % 500 < 100 ? 0.9f : 0.1f; }
      lights::frame(M, L, 4294967000u, nullptr, o);
      CHECK((lit > 0) == (e > 0 && e < lights::EFFECTS && e != lights::OWN) && moves == (e > lights::SOLID && e < lights::EFFECTS && e != lights::OWN && e != lights::AIR)); if (e < lights::EFFECTS) CHECK(lights::byName(lights::name((uint8_t)e)) == e); }
    for (int e = lights::VU; e <= lights::FLOW; e++) { L.effect = (uint8_t)e; long lit = 0; for (uint32_t t = 0; t < 5000; t += 20) { lights::frame(M, L, t, nullptr, o); if (t > 4000) for (int i = 0; i < 45; i++) lit += o[i]; } CHECK(e == lights::FLOW ? lit > 0 : !lit); }   // silence
    for (int n : {1, 2, 3, 7, 144}) for (int e = 1; e < lights::EFFECTS; e++) { L.effect = (uint8_t)e; L.count = (uint8_t)n; for (uint32_t t = 0; t < 9000; t += 20) lights::frame(M, L, t, m, o); }
    { static lightcode::Program P; lnk::LightEnv v = {90, 23, 750, 2, {255, 0, 0, 0, 0, 255}}; L.count = 15; L.bright = 100;       // the picture: red on the left, blue on the right
      L.effect = lights::SCREEN; for (uint32_t t = 0; t < 3000; t += 20) lights::frame(M, L, t, nullptr, o, nullptr, &v); CHECK(o[0] > 200 && o[2] < 10 && o[42] < 10 && o[44] > 200);
      CHECK(P.compile("led: r = pr; g = hour > 12 ? air : 0; b = temp / 100") && P.sees() && !P.hears()); L.effect = lights::OWN;
      for (uint32_t t = 0; t < 3000; t += 20) lights::frame(M, L, t, nullptr, o, &P, &v); CHECK(o[0] > 150 && o[1] > 100 && o[42] < 10 && o[2] > 0 && o[2] < 30); v.n = 99; lights::frame(M, L, 3020, nullptr, o, &P, &v);
      L.effect = lights::AIR; int green = 0, red = 0; for (uint32_t t = 0; t < 20000; t += 100) { v.air = 95; lights::frame(M, L, t, nullptr, o, nullptr, &v); green += o[1] > o[0]; v.air = 10; lights::frame(M, L, t, nullptr, o, nullptr, &v); red += o[0] > o[1]; } CHECK(green == 200 && red == 200); }
    CHECK(lights::byName("disco") < 0 && !strcmp(lights::name(lights::FIREWORKS), "fireworks") && lights::MUSIC == 8 && lights::FIREWORKS == 16); }
  { uint16_t seen = 65534; CHECK(more(1, seen) == 3 && more(1, seen) == 0); }
  { uint8_t d[1 + 6 * sizeof(Value)] = {1}; CHECK(sizeof(Module) <= kMaxSmall && sizeof d <= kMaxSmall && sizeof(Module) == 54 && sizeof(Value) == 18); Reader r; CHECK(read(r, frame(VALUES, 40, d, sizeof d)) == std::vector<int>{40}); }   // the fullest frame of a part passes
  { uint8_t s[8]; CHECK(!pack(s, sizeof s, 1, 1, s, 1) && !pack(s, sizeof s, 1, 1, s, kMaxData + 1)); }
  printf("link_test: %s\n", fails ? "FAILED" : "ok"); return fails != 0;
}
