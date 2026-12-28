// render.cpp - the panel's sound on this computer: src/sound's mixer into a WAV file.
//   render out.wav seconds [--tap] [--vol N] [--stream file] [--mid file] [--notes "text"] [--jingle "text"@sec] [--tone w,f0,f1,s,v,pan@sec]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <time.h>
#include "../../src/sound/snd_core.h"
#include <mml.h>
static void *za(size_t n) { return calloc(1, n); }
static std::vector<uint8_t> slurp(const char *p) { std::vector<uint8_t> v; FILE *f = fopen(p, "rb"); if (!f) { perror(p); exit(1); } uint8_t b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f))) v.insert(v.end(), b, b + n); fclose(f); return v; }
static uint8_t *own(const uint8_t *p, size_t n) { uint8_t *m = (uint8_t *)ns32_synth::psram_calloc(n ? n : 1); memcpy(m, p, n); return m; }
int main(int c, char **v) {
  if (c < 3) return 2;
  const double secs = atof(v[2]); bool tapOut = false; int vol = 80; std::vector<uint8_t> in; bool stream = false; const char *why = "";
  static SndCore core(za, free); core.begin(16);
  struct Ev { double at; int kind; std::string s; SndTone t; }; std::vector<Ev> evs;
  SndFormat fmt = SND_AUTO; unsigned rate = 48000, ch = 2;
  for (int i = 3; i < c; i++) {
    std::string a = v[i];
    if (a == "--tap") { tapOut = true; continue; }
    std::string x = i + 1 < c ? v[++i] : "";
    double at = 0; const size_t q = x.rfind('@'); if ((a == "--jingle" || a == "--tone") && q != std::string::npos) { at = atof(x.c_str() + q + 1); x.resize(q); }
    if (a == "--bank") { static std::vector<uint8_t> k = slurp(x.c_str()); if (!core.bank(k.data(), k.size())) { fprintf(stderr, "bank?\n"); return 1; } }
    if (a == "--card") { static std::vector<uint8_t> k; const size_t e = x.find(':'); k = slurp(x.c_str() + e + 1); if (core.instrument(atoi(x.c_str()) - 1, k.data(), k.size())) { fprintf(stderr, "card?\n"); return 1; } }      // 67:file
    if (a == "--vol") vol = atoi(x.c_str());
    if (a == "--pcm") { sscanf(x.c_str(), "%u,%u", &rate, &ch); fmt = SND_PCM_LE; }
    if (a == "--stream") { in = slurp(x.c_str()); stream = true; }
    if (a == "--mid") { auto m = slurp(x.c_str()); if (!core.song(own(m.data(), m.size()), m.size(), false, &why)) { fprintf(stderr, "song: %s\n", why); return 1; } }
    if (a == "--notes" || a == "--jingle") { std::string e; auto m = ns32_synth::textToSmf(x.c_str(), e); if (m.empty()) { fprintf(stderr, "notes: %s\n", e.c_str()); return 1; }
      std::string b((const char *)m.data(), m.size()); evs.push_back({at, a == "--jingle" ? 1 : 0, b, {}}); }
    if (a == "--tone") { SndTone t = {}; int w; sscanf(x.c_str(), "%d,%f,%f,%f,%f,%f", &w, &t.f0, &t.f1, &t.seconds, &t.vol, &t.pan); t.wave = (SndWave)w; evs.push_back({at, 2, "", t}); }
  }
  core.volume(vol);
  static uint8_t mem[262144]; ns32_radio::ByteRing ring; ring.init(mem, sizeof mem); size_t fed = 0;
  if (stream) { core.stream.open(&ring, fmt, rate, ch); core.streamStart(&ring, 16384); }
  std::vector<int16_t> out; int16_t sp[256], tp[256]; const long total = (long)(secs * 48000); double peak = 0; clock_t t0 = clock();
  for (long at = 0; at < total; at += 128) {
    for (auto &e : evs) if (e.at >= 0 && e.at * 48000 <= at) { const uint8_t *b = (const uint8_t *)e.s.data(); bool ok = true;
      if (e.kind == 0) ok = core.song(own(b, e.s.size()), e.s.size(), false, &why); if (e.kind == 1) ok = core.jingle(own(b, e.s.size()), e.s.size(), &why); if (e.kind == 2) core.tone(e.t); if (!ok) { fprintf(stderr, "%s\n", why); return 1; } e.at = -1; }
    if (stream) { fed += ring.write(in.data() + fed, in.size() - fed); core.streamLast(fed == in.size()); }
    core.render(sp, tp, 128); const int16_t *o = tapOut ? tp : sp; out.insert(out.end(), o, o + 256); for (int i = 0; i < 256; i++) peak = std::max(peak, (double)abs(o[i]));
  }
  fprintf(stderr, "render: %.1f s in %.0f ms, peak %.1f %%, gaps %u, %s %u Hz %u kbit/s, stream %s%s, voices %d\n", secs, (clock() - t0) * 1000.0 / CLOCKS_PER_SEC, peak / 327.68, core.gaps(), core.stream.codec(), core.stream.rate(), core.stream.kbps(), core.streamDone() ? "done" : core.streamOn() ? "on" : "off", core.stream.bad() ? core.stream.why() : "", core.voices());
  FILE *f = fopen(v[1], "wb"); uint32_t n = out.size() * 2, r = 48000, br = 192000, k = 36 + n, s16 = 16; uint16_t one = 1, two = 2, al = 4, bi = 16;
  fwrite("RIFF", 1, 4, f); fwrite(&k, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&s16, 4, 1, f); fwrite(&one, 2, 1, f); fwrite(&two, 2, 1, f); fwrite(&r, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&al, 2, 1, f); fwrite(&bi, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&n, 4, 1, f); fwrite(out.data(), 1, n, f); fclose(f);
}
