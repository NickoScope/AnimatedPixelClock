// The transitions on the Mac. transit_host check                 every recipe of the book is read and drawn whole, nothing out of bounds
//                       transit_host strip a.raw b.raw out.raw [name|recipe.json] [frames]   frames of one, or six of each
//                       transit_host time a.raw b.raw            how long a frame takes
#include "../../src/transit/transit.h"
#include "../../src/transit/transit_book.h"
#include "../../src/transit/transit_score.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>
using namespace transit;
static std::vector<uint8_t> file(const char *f) { std::ifstream i(f, std::ios::binary); std::stringstream s; s << i.rdbuf(); const std::string x = s.str(); return {x.begin(), x.end()}; }
static bool get(const std::string &j, Recipe &r) { JsonDocument d; if (deserializeJson(d, j)) { printf("not JSON: %.60s\n", j.c_str()); return false; } const char *e = read(d.as<JsonObjectConst>(), r); if (e) printf("%s: %s\n", r.name, e); return !e; }
int main(int n, char **v) {
  static Room m;
  static uint8_t guard[N * 3 + 64];
  uint8_t *out = guard + 32;
  const std::string cmd = n > 1 ? v[1] : "check";
  std::vector<uint8_t> a(N * 3), b(N * 3);
  if (cmd == "check") {
    int bad = 0; std::set<std::string> names, rus;
    for (int i = 0; i < N * 3; i++) { a[i] = (uint8_t)(i * 7); b[i] = (uint8_t)(255 - i * 5); }
    for (const char *j : kTransitBook) {
      Recipe r;
      if (!get(j, r)) { bad++; continue; }
      if (!names.insert(r.name).second || !rus.insert(r.ru).second) { bad++; printf("%s: twice\n", r.name); }
      memset(guard, 0xA5, sizeof guard);
      begin(r, m, a.data(), b.data(), 77);
      draw(r, m, a.data(), b.data(), 0, out); if (memcmp(out, a.data(), N * 3)) { bad++; printf("%s: does not begin with the old picture\n", r.name); }
      long same = 0, moved = 0;
      std::vector<uint8_t> last(a);
      for (int k = 1; k < 40; k++) { draw(r, m, a.data(), b.data(), k / 40.f, out); same = 0; for (int i = 0; i < N * 3; i++) { same += out[i] == b[i]; moved += out[i] != last[i]; } memcpy(last.data(), out, N * 3); }
      if (same < N * 3 / 2 && r.kind != MORPH && r.kind != WARP && r.kind != CUBE && r.kind != SCENE) printf("%s: at the end only %ld%% is the new picture\n", r.name, same * 100 / (N * 3));
      const Look la = look(a.data()), lb = look(b.data());
      Score sc; score(r, m, b.data(), la, lb, 9, sc);
      int together = 0;
      for (int i = 0; i < sc.n; i++) { if (sc.s[i].ms > r.ms || (sc.s[i].wave < 0 && (sc.s[i].key < 24 || sc.s[i].velocity > 100)) || (sc.s[i].wave >= 0 && !(sc.s[i].vol > 0 && sc.s[i].vol <= .5f))) { bad++; printf("%s: sound %d is wrong\n", r.name, i); } int k = 0; for (int j = i; j < sc.n && sc.s[j].ms < sc.s[i].ms + 1000; j++) k++; if (k > together) together = k; }
      if (sc.n < 5 || sc.n >= 40) { bad++; printf("%s: %d sounds\n", r.name, sc.n); }
      if (n > 2) printf("%-18s %-8s %2d sounds, %2d in a second; strip %s %06X %06X\n", r.name, nameOf(r.mood), sc.n, together, glow(r, la, lb).effect, glow(r, la, lb).a, glow(r, la, lb).b);
      if (moved < N) { bad++; printf("%s: hardly anything moves\n", r.name); }
      draw(r, m, a.data(), b.data(), 1, out); if (memcmp(out, b.data(), N * 3)) { bad++; printf("%s: does not end with the new picture\n", r.name); }
      for (int i = 0; i < 32; i++) if (guard[i] != 0xA5 || guard[32 + N * 3 + i] != 0xA5) { bad++; printf("%s: wrote out of the picture\n", r.name); break; }
    }
    // what the agent may write wrongly is told, not swallowed
    const char *const W_[] = {R"({"name":"x"})", R"({"name":"aa","kind":"fire"})", R"({"name":"aa","kind":"pieces","cut":"grid"})", R"({"name":"aa","kind":"mask","edge":["red"]})", R"({"name":"aa","kind":"mask","order":"zigzag"})", R"({"name":"aa","kind":"mask","via":"white"})"};
    for (const char *j : W_) { JsonDocument d; deserializeJson(d, j); Recipe r; if (!read(d.as<JsonObjectConst>(), r)) { bad++; printf("taken though wrong: %s\n", j); } }
    // whatever numbers: no crash
    srand(5);
    for (int k = 0; k < 400; k++) {
      static const char *const K[] = {"pieces", "mask", "warp", "morph", "fold", "cube", "mosaic", "scene"}, *const C[] = {"dust", "grid", "brick", "tri", "hex", "jigsaw", "shard", "columns", "rows", "rings", "sectors"}, *const O[] = {"random", "corner", "spiral", "noise", "heart", "clock", "dark", "blinds"};
      JsonDocument d; d["name"] = "any"; d["kind"] = K[rand() % 8]; d["cut"] = C[rand() % 11]; d["order"] = O[rand() % 8]; { static const char *const Q[] = {"cloud", "storm", "wave", "campfire", "snow", "balloon", "runs", "butterfly", "smoke", "wand", "curtain", "twister", "vhold", "testcard", "film_run", "film_speed", "film_melt", "film_tear", "focus", "meteor", "hyper", "ufo", "jaws", "salute", "kaleido", "munch", "dragon"}; d["scene"] = Q[rand() % 27]; } d["fade"] = true;
      for (const char *f : {"dx", "dy", "gravity", "burst", "jitter", "spin", "swirl", "scale", "lift", "size", "ox", "oy", "spread", "zoom", "wave", "glitch", "split", "pixel", "angle", "arc", "lens", "noise", "soft", "count"}) if (rand() % 3 == 0) d[f] = (rand() % 2001 - 1000) / (rand() % 2 ? 1.f : 500.f);
      if (rand() % 4 == 0) d["tornado"] = true; if (rand() % 4 == 0) d["flip"] = true; if (rand() % 4 == 0) d["squash"] = true;
      Recipe r; if (read(d.as<JsonObjectConst>(), r)) continue;
      begin(r, m, a.data(), b.data(), k); for (float t : {.01f, .3f, .5f, .77f, .99f}) draw(r, m, a.data(), b.data(), t, out);
    }
    printf("transit: %d recipes, %s\n", kTransitBookN, bad ? "FAILED" : "ok");
    return bad != 0;
  }
  a = file(v[2]); b = file(v[3]);
  if (cmd == "time") { for (const char *j : kTransitBook) { Recipe r; get(j, r); begin(r, m, a.data(), b.data(), 3); const auto t0 = std::chrono::steady_clock::now(); for (int k = 1; k < 60; k++) draw(r, m, a.data(), b.data(), k / 60.f, out); printf("%6.0f us %s\n", std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 59, r.name); } return 0; }
  std::ofstream o(v[4], std::ios::binary);
  const char *which = n > 5 ? v[5] : nullptr; const int frames = n > 6 ? atoi(v[6]) : 6;
  for (int i = 0; i < kTransitBookN; i++) {
    Recipe r; std::string j = kTransitBook[i];
    if (which && strstr(which, ".json")) { const auto f = file(which); j.assign(f.begin(), f.end()); if (i) break; }
    if (!get(j, r) || (which && !strstr(which, ".json") && strcmp(which, r.name))) continue;
    begin(r, m, a.data(), b.data(), 11 + i);
    for (int k = 0; k < frames; k++) { draw(r, m, a.data(), b.data(), (k + 1.f) / (frames + 1), out); o.write((char *)out, N * 3); }
  }
}
