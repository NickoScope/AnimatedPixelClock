// bank_build.cpp wavDir out.bank: cuts the CC0 recordings (mono 44.1 kHz float WAV) into the synthesizer's bank.
// Sources: VSCO 2 CE and Virtuosity Drums (Versilian Studios), Spanish classical guitar (FreePats). All CC0 1.0.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "../../lib/ns32_synth/src/samples.h"
using namespace ns32_synth; typedef std::vector<float> F;
static std::string dir; static std::vector<Sample> all; static std::vector<int16_t> pcm; static const double SR = 44100;
static F load(const std::string& n) {
  FILE* f = fopen((dir + "/" + n + ".wav").c_str(), "rb"); if (!f) { fprintf(stderr, "нет %s\n", n.c_str()); exit(1); }
  char h[12]; fread(h, 1, 12, f); char id[4]; uint32_t s; F x;
  while (fread(id, 1, 4, f) == 4 && fread(&s, 4, 1, f) == 1) { if (!memcmp(id, "data", 4)) { x.resize(s / 4); x.resize(fread(x.data(), 4, x.size(), f)); break; } fseek(f, s + (s & 1), SEEK_CUR); }
  fclose(f); return x;
}
static double rms(const F& x, size_t a, size_t n) { double s = 0; size_t c = 0; for (size_t i = a; i < a + n && i < x.size(); i++, c++) s += x[i] * x[i]; return c ? sqrt(s / c) : 0; }
static double peak(const F& x) { double p = 0; for (float v : x) p = std::max(p, (double)fabs(v)); return p; }
static F resample(const F& x, double to) {
  const double r = to / SR, fc = std::min(1., r) * .94; const int w = (int)(24 / fc); F y((size_t)(x.size() * r));
  for (size_t i = 0; i < y.size(); i++) { const double c = i / r; const long k = (long)c; double s = 0;
    for (long j = std::max(0L, k - w); j <= k + w && j < (long)x.size(); j++) { const double d = c - j, a = M_PI * d * fc, u = d / (w + 1); s += x[j] * (fabs(d) < 1e-9 ? fc : fc * sin(a) / a) * (.5 + .5 * cos(M_PI * u)); }
    y[i] = (float)s; }
  return y;
}
static double corr(const F& x, size_t a, size_t b, size_t n, int step = 1) { double s = 0, p = 1e-12, q = 1e-12; for (size_t i = 0; i < n; i += step) { const double u = x[a + i], v = x[b + i]; s += u * v; p += u * u; q += v * v; } return s / sqrt(p * q); }
// Pitch near the written note; the octave in a file's name is not to be trusted, so the caller gives the real one.
static double sure = 0;                                    // how like itself the note was, a period on
static double pitch(const F& x, size_t at, double want) {
  double best = -2, hz = want; const size_t n = (size_t)(SR * .12);
  auto at_ = [&](double lag) { const long l = (long)lag; const double t = lag - l; return corr(x, at, at + l, n) * (1 - t) + corr(x, at, at + l + 1, n) * t; };
  for (double c = -90; c <= 90; c += 2) { const double f = want * pow(2, c / 1200), v = at_(4 * SR / f); if (v > best) best = v, hz = f; }
  sure = best; return hz;
}
static int put(Sample s, const F& x, size_t loop, double gain) {
  while (pcm.size() % 32) pcm.push_back(0);
  s.off = (uint32_t)pcm.size(); s.len = (uint32_t)x.size(); s.loop = (uint32_t)loop;
  double p = 0; for (float v : x) p = std::max(p, fabs(v) * gain); const double k = p > .98 ? .98 / p : 1;
  for (float v : x) pcm.push_back((int16_t)lrint(v * gain * k * 32767));
  s.level /= (float)k; all.push_back(s); return (int)all.size() - 1;
}
static void fadeIn(F& x, int n) { for (int i = 0; i < n && i < (int)x.size(); i++) x[i] *= (float)i / n; }
static void fadeOut(F& x, int n) { for (int i = 0; i < n && i < (int)x.size(); i++) x[x.size() - 1 - i] *= (float)i / n; }

static const double TARGET = .13;                          // one loudness for every held note
static double tuned(const F& x, size_t at, int key, double tune) { const double f = 440 * pow(2, (key - 69) / 12.), hz = at + SR * .4 < x.size() ? pitch(x, at, f) : f; return at + SR * .4 < x.size() && sure > .8 ? hz : f * pow(2, -tune / 1200); }
static bool held(const char* file, uint8_t set, int key, int lo, int hi, int rate, double startDb, double maxSec, double tune = 0) {
  F x = load(file); if (x.size() < SR * .5) return false; const size_t b = (size_t)(SR * .01); double top = 0; for (size_t i = 0; i + b < x.size(); i += b) top = std::max(top, rms(x, i, b * 4));
  size_t on = 0; while (on + b < x.size() && rms(x, on, b) < top * pow(10, startDb / 20)) on += b / 2;
  on = on > 300 ? on - 300 : 0; x.erase(x.begin(), x.begin() + on);
  size_t end = 0; for (size_t i = 0; i + b < x.size(); i += b) if (rms(x, i, b * 6) > top * .32) end = i;      // the bow leaves the string
  end = std::min(end, (size_t)(maxSec * SR));
  const size_t X = (size_t)(SR * .11); size_t bestA = 0, bestB = 0; double best = -9;
  // the loop: two places alike in waveform and in loudness, as far apart as the note allows
  for (size_t a = (size_t)(SR * .30); a < end * .5; a += (size_t)(SR * .035)) {
    const double ra = rms(x, a, X); const double period = SR / (440 * pow(2, (key - 69) / 12.));
    for (size_t e = a + (size_t)(SR * .55); e + X < end; e += (size_t)std::max(8., period / 9)) {
      const double c = corr(x, a, e, X, 5), d = fabs(20 * log10(rms(x, e, X) / ra)), v = c - .06 * d + .10 * std::min(1.6, (e - a) / SR);
      if (v > best) best = v, bestA = a, bestB = e;
    }
  }
  if (!bestB) return false;
  { size_t e0 = bestB; double c0 = -2; for (long d = -40; d <= 40; d++) { const double c = corr(x, bestA, e0 + d, X); if (c > c0) c0 = c, bestB = e0 + d; } best = c0; }
  // the end melts into what stood before the loop's start; the power holds whatever the likeness
  F y(x.begin(), x.begin() + bestB + X); const double r = std::max(0., best);
  for (size_t i = 0; i < X; i++) { const double t = (double)i / X, u = 1 - t, g = 1 / sqrt(u * u + t * t + 2 * r * u * t); y[bestB + i] = (float)((x[bestB + i] * u + x[bestA + i] * t) * g); }
  const size_t loopA = bestA + X, loopB = bestB + X;       // [loopA, loopB) repeats
  y.resize(loopB); fadeIn(y, 220);
  const double hz = tuned(x, bestA, key, tune), g = TARGET / rms(y, loopA, loopB - loopA);
  F z = resample(y, rate); Sample s = {}; s.set = set; s.key = key; s.lo = lo; s.hi = hi; s.vhi = 127; s.hz = (float)hz; s.rate = rate; s.level = 1;
  // a whole number of samples in the loop after the change of rate: the pitch of the loop moves by less than a cent
  const size_t la = (size_t)lrint(loopA * rate / SR), lb = std::min(z.size(), la + (size_t)lrint((loopB - loopA) * rate / SR)); z.resize(lb);
  put(s, z, la, g);
  printf("%-34s нота %3d  %+5.0f ц  атака %.2f с  петля %.2f с  сходство %.2f  %4zu КБ\n", file, key, 1200 * log2(hz / (440 * pow(2, (key - 69) / 12.))), loopA / SR, (loopB - loopA) / SR, best, z.size() / 512);
  return true;
}
static void plucked(const char* file, int key, int lo, int hi, int rate, double sec) {
  F x = load(file); const double p = peak(x); size_t on = 0; while (on < x.size() && fabs(x[on]) < p * .02) on++; on = on > 60 ? on - 60 : 0;
  x.erase(x.begin(), x.begin() + on); if (x.size() > sec * SR) x.resize((size_t)(sec * SR)); fadeIn(x, 40); fadeOut(x, (int)(SR * .35));
  { const double k = 1 - exp(-2 * M_PI * 900 / SR); double l = 0; for (float& u : x) { l += k * (u - l); u = (float)(l + 2.6 * (u - l)); } }   // recorded close and dark: +8 dB over 900 Hz
  const double hz = pitch(x, (size_t)(SR * .12), 440 * pow(2, (key - 69) / 12.)), g = .17 / rms(x, 0, (size_t)(SR * .35));
  F z = resample(x, rate); Sample s = {}; s.set = SET_GUITAR; s.key = key; s.lo = lo; s.hi = hi; s.vhi = 127; s.hz = (float)hz; s.rate = rate; s.level = 1; put(s, z, z.size(), g);
  printf("%-34s нота %3d  %+5.0f ц  %.2f с  %4zu КБ\n", file, key, 1200 * log2(hz / (440 * pow(2, (key - 69) / 12.))), x.size() / SR, z.size() / 512);
}
// Any instrument that dies away by itself: no body of its own, no brightening.
static void fades(const char* file, int key, int lo, int hi, int rate, double sec, double tune) {
  F x = load(file); const double p = peak(x); size_t on = 0; while (on < x.size() && fabs(x[on]) < p * .015) on++; on = on > 60 ? on - 60 : 0;
  x.erase(x.begin(), x.begin() + on); const bool cut = x.size() > sec * SR; if (cut) x.resize((size_t)(sec * SR)); size_t n = x.size(); while (n > SR * .2 && fabs(x[n - 1]) < p * .0012) n--; x.resize(n); fadeIn(x, 30); fadeOut(x, (int)(n * (cut ? .35 : .1)));
  const double hz = tuned(x, (size_t)(SR * .08), key, tune), g = std::min(.17 / rms(x, 0, (size_t)(SR * .30)), 1.6 / p);
  F z = resample(x, rate); Sample s = {}; s.set = SET_CARD; s.key = key; s.lo = lo; s.hi = hi; s.vhi = 127; s.hz = (float)hz; s.rate = rate; s.level = 1; put(s, z, z.size(), g);
  printf("%-34s нота %3d  %+5.0f ц  %.2f с  сходство %.2f  %4zu КБ\n", file, key, 1200 * log2(hz / (440 * pow(2, (key - 69) / 12.))), n / SR, sure, z.size() / 1024);
}
static int hit(F x, const char* name, int lo, int hi, int vlo, int vhi, int root, int rate, double sec, double level) {
  const double p = peak(x); size_t on = 0; while (on < x.size() && fabs(x[on]) < p * .03) on++; on = on > 40 ? on - 40 : 0;
  x.erase(x.begin(), x.begin() + on); if (x.size() > sec * SR) x.resize((size_t)(sec * SR)); fadeIn(x, 24); fadeOut(x, (int)(SR * sec * .3));
  F z = resample(x, rate); Sample s = {}; s.set = SET_DRUMS; s.key = root; s.lo = lo; s.hi = hi; s.vlo = vlo; s.vhi = vhi; s.hz = 1; s.rate = rate; s.level = (float)level;
  printf("%-34s клавиши %d-%d  сила %d-%d  %.2f с  %4zu КБ\n", name, lo, hi, vlo, vhi, x.size() / SR, z.size() / 512);
  return put(s, z, z.size(), .95 / p);
}
static F mix(const char* a, double ga, const char* b, double gb) { F x = load(a), y = load(b); const double p = peak(x), q = peak(y); if (y.size() > x.size()) x.resize(y.size()); for (size_t i = 0; i < x.size(); i++) x[i] = x[i] / p * ga + (i < y.size() ? y[i] / q * gb : 0); return x; }

int main(int c, char** v) {
  if (c < 3) return 2; dir = v[1];
  struct N { const char* n; int k; };
  auto run = [](const char* pre, const char* post, std::vector<N> l, uint8_t set, int lo, int hi, int rate, double db, double sec) {
    for (size_t i = 0; i < l.size(); i++) held((std::string(pre) + l[i].n + post).c_str(), set, l[i].k, i ? (l[i - 1].k + l[i].k) / 2 + 1 : lo, i + 1 < l.size() ? (l[i].k + l[i + 1].k) / 2 : hi, rate, db, sec); };
  // a third word: one instrument for the card, /sounds/instruments/NNN.bank
  if (c > 3 && !strcmp(v[3], "cello")) { run("susvib_", "_v3_1", {{"C1", 36}, {"G1", 43}, {"D2", 50}, {"A2", 57}, {"E3", 64}, {"B3", 71}}, SET_CARD, 0, 127, 32000, -16, 2.6); for (Sample& s : all) s.rel = 14; }
  else if (c > 3 && !strcmp(v[3], "list")) {       // H|P file key lo hi rate seconds release vibrato tune, a line a note
    char m, f[200]; int k, lo, hi, rate, rel, vib; double sec, tune;
    while (scanf(" %c %199s %d %d %d %d %lf %d %d %lf", &m, f, &k, &lo, &hi, &rate, &sec, &rel, &vib, &tune) == 10) {
      const size_t was = all.size();
      if (m != 'H' || !held(f, SET_CARD, k, lo, hi, rate, -20, sec, tune)) fades(f, k, lo, hi, rate, sec, tune);
      for (size_t i = was; i < all.size(); i++) { all[i].rel = rel; all[i].vib = vib; }
    }
  }
  else if (c > 3 && !strcmp(v[3], "tenor")) {      // VCSL, CC0; the middle C of its names is C3
    run("BrettTenor_NV_Main_", "_vl3_rr1", {{"G#1", 44}, {"C2", 48}, {"E2", 52}, {"G#2", 56}, {"A#2", 58}, {"D3", 62}, {"E3", 64}, {"G#3", 68}, {"C4", 72}, {"E4", 76}, {"G#4", 80}, {"C5", 84}, {"E5", 88}}, SET_CARD, 0, 127, 28000, -20, 2.4);
    for (Sample& s : all) { s.rel = 8; s.vib = 11; }
  }
  else {
  // What nearly every piece stands on; the solo violin and the rest lie on the card.
  { static const struct { const char* f; int k, lo, hi, rate; double sec; uint8_t set; } own[] = {
      {"g001_30", 30, 0, 34, 20000, 2.4, SET_PIANO}, {"g001_38", 38, 35, 42, 20000, 2.4, SET_PIANO}, {"g001_46", 46, 43, 50, 20000, 2.4, SET_PIANO}, {"g001_54", 54, 51, 58, 24000, 2.2, SET_PIANO},
      {"g001_62", 62, 59, 66, 24000, 2.2, SET_PIANO}, {"g001_70", 70, 67, 74, 24000, 2.0, SET_PIANO}, {"g001_78", 78, 75, 82, 24000, 1.6, SET_PIANO}, {"g001_86", 86, 83, 127, 28000, 1.2, SET_PIANO},
      {"g033_27", 27, 0, 30, 16000, 1.8, SET_BASS}, {"g033_33", 33, 31, 36, 16000, 1.8, SET_BASS}, {"g033_39", 39, 37, 42, 16000, 1.8, SET_BASS}, {"g033_45", 45, 43, 48, 16000, 1.8, SET_BASS}, {"g033_51", 51, 49, 127, 20000, 1.6, SET_BASS},
      {"g034_28", 28, 0, 29, 16000, 2.0, SET_EBASS}, {"g034_31", 31, 30, 32, 16000, 2.0, SET_EBASS}, {"g034_34", 34, 33, 35, 16000, 2.0, SET_EBASS}, {"g034_37", 37, 36, 127, 24000, 2.0, SET_EBASS}};
    for (auto& q : own) { const size_t was = all.size(); fades(q.f, q.k, q.lo, q.hi, q.rate, q.sec, 0); all[was].set = q.set; } }
  run("BrettTenor_NV_Main_", "_vl3_rr1", {{"G#1", 44}, {"C2", 48}, {"E2", 52}, {"G#2", 56}, {"D3", 62}, {"G#3", 68}, {"C4", 72}, {"E4", 76}, {"G#4", 80}, {"E5", 88}}, SET_SAX, 0, 127, 24000, -20, 1.7);
  run("susvib_", "_v3_1", {{"C1", 36}, {"G1", 43}, {"D2", 50}}, SET_STRINGS, 0, 53, 22050, -16, 2.0);
  run("VlnEns_susVib_", "_v2", {{"G2", 55}, {"B2", 59}, {"D3", 62}, {"F#3", 66}, {"A3", 69}, {"C4", 72}, {"E4", 76}, {"G4", 79}, {"B4", 83}, {"D5", 86}}, SET_STRINGS, 54, 127, 24000, -16, 2.0);
  run("Sum_SHTrumpet_sus_", "_v3_rr1", {{"F2", 53}, {"A2", 57}, {"C3", 60}, {"D#3", 63}, {"G3", 67}, {"A#3", 70}, {"D4", 74}, {"F4", 77}, {"A4", 81}, {"C5", 84}}, SET_TRUMPET, 0, 127, 26000, -22, 1.8);
  { extern std::vector<std::pair<std::string, int>> guitar(); auto l = guitar();
    for (size_t i = 0; i < l.size(); i++) plucked(("gtr_" + l[i].first).c_str(), l[i].second, i ? (l[i - 1].second + l[i].second) / 2 + 1 : 0, i + 1 < l.size() ? (l[i].second + l[i + 1].second) / 2 : 127, 22050, l[i].second < 52 ? 2.4 : l[i].second < 64 ? 2.0 : 1.4); }
  extern void drums(); drums();
  }
  // 32 samples share one shift; what rounding leaves goes into the next sample, so the hiss moves up where the music hides it
  while (pcm.size() % 32) pcm.push_back(0);
  std::vector<int8_t> z; double err = 0, sig = 0;
  for (size_t b = 0; b < pcm.size(); b += 32) {
    int top = 0; for (int i = 0; i < 32; i++) top = std::max(top, abs((int)pcm[b + i])); int k = 0; while (k < 8 && (top + (1 << k)) >> k > 127) k++;
    z.push_back(k); double left = 0;
    for (int i = 0; i < 32; i++) { const double w = pcm[b + i] + left * .6; int q = (int)lrint(w / (1 << k)); q = std::max(-127, std::min(127, q)); left = w - q * (1 << k); z.push_back(q); const double e = pcm[b + i] - q * (1 << k); err += e * e; sig += (double)pcm[b + i] * pcm[b + i]; }
  }
  printf("шум сжатия %.0f дБ под музыкой\n", 10 * log10(sig / err));
  BankHead h; memcpy(h.magic, "NSB2", 4); h.count = all.size(); h.samples = pcm.size(); h.crc = 0; h.crc = SampleBank::crc(SampleBank::crc(0, (const uint8_t*)all.data(), all.size() * sizeof(Sample)), (const uint8_t*)z.data(), z.size());
  FILE* f = fopen(v[2], "wb"); fwrite(&h, sizeof h, 1, f); fwrite(all.data(), sizeof(Sample), all.size(), f); fwrite(z.data(), 1, z.size(), f); fclose(f);
  printf("записей %zu, %.2f МБ\n", all.size(), (z.size() * 1. + all.size() * sizeof(Sample)) / 1048576);
}
std::vector<std::pair<std::string, int>> guitar() {
  return {{"E2", 40}, {"G2", 43}, {"A2", 45}, {"C3", 48}, {"D3", 50}, {"F3", 53}, {"G#3", 56}, {"B3", 59}, {"D4", 62}, {"F4", 65}, {"A4", 69}, {"C5", 72}, {"D#5", 75}, {"F#5", 78}, {"A5", 81}};
}
void drums() {
  for (int r = 1; r <= 2; r++) { char a[60], b[60];
    snprintf(a, 60, "kickmic_kick_snon_vl4_rr%d", r); snprintf(b, 60, "mid_kick_snon_vl4_rr%d", r); hit(mix(a, 1, b, .45), a, 35, 36, 80, 127, 36, 32000, .6, 1.35);
    snprintf(a, 60, "kickmic_kick_snon_vl2_rr%d", r); snprintf(b, 60, "mid_kick_snon_vl2_rr%d", r); if (r == 1) hit(mix(a, 1, b, .45), a, 35, 36, 0, 79, 36, 32000, .5, 1.3);
    snprintf(a, 60, "oh_hh_closed_vl4_rr%d", r); hit(load(a), a, 42, 42, 80, 127, 42, 44100, .30, .24); snprintf(a, 60, "oh_hh_closed_vl2_rr%d", r); hit(load(a), a, 42, 42, 0, 79, 42, 44100, .25, .22); }
  hit(load("mid_snare_center_vl36"), "snare 36", 38, 38, 105, 127, 38, 40000, .55, 1.05); hit(load("mid_snare_center_vl28"), "snare 28", 38, 38, 70, 104, 38, 40000, .5, 1.); hit(load("mid_snare_center_vl18"), "snare 18", 38, 38, 0, 69, 38, 40000, .45, .95);
  hit(load("mid_snare_rimshot_vl8"), "rimshot", 40, 40, 0, 127, 40, 40000, .5, 1.); hit(load("mid_snare_crossstick_vl8"), "cross stick", 37, 37, 0, 127, 37, 32000, .25, .7);
  hit(load("mid_htom_center_vl14"), "high tom", 47, 50, 0, 127, 48, 28000, .9, .85); hit(load("mid_ltom_center_vl14"), "low tom", 41, 45, 0, 127, 43, 24000, 1.1, 1.15);
  hit(load("oh_hh_pedal_vl3_rr1"), "hat pedal", 44, 44, 0, 127, 44, 40000, .25, .22); hit(load("oh_hh_open_vl4_rr1"), "hat open", 46, 46, 0, 127, 46, 40000, 1.1, .5);
  hit(load("oh_crash_crash_vl3_rr1"), "crash 1", 49, 49, 0, 127, 49, 40000, 2.4, .7); hit(load("oh_crash_crash_vl2_rr2"), "crash 2", 57, 57, 0, 127, 57, 36000, 2.0, .7); hit(load("oh_crash_sizzle_vl3_rr1"), "sizzle", 52, 52, 0, 127, 52, 32000, 1.6, .6); hit(load("oh_hh_splash_rr1"), "splash", 55, 55, 0, 127, 55, 36000, .9, .5);
  hit(load("oh_ride_ride_vl3_rr1"), "ride", 51, 51, 0, 127, 51, 36000, 1.9, .36); { Sample s = all.back(); s.lo = s.hi = 59; all.push_back(s); } hit(load("oh_ride_bell_vl3_rr1"), "ride bell", 53, 53, 0, 127, 53, 32000, 1.6, .5);
  static const struct { const char* f; int k; double s, l; } p[] = {{"Tamb1_Shake_rr1_Close", 54, .4, .5}, {"Cowbell1_Normal_v2_rr1_Close", 56, .45, .55}, {"BongoH_Hit1_v2_rr1_Close", 60, .4, .7}, {"BongoL_Hit1_v2_rr1_Close", 61, .5, .75}, {"Agogo_High_v2_rr1_Close", 67, .6, .5}, {"Agogo_Low_v2_rr1_Close", 68, .6, .5}, {"Cabasa1_Rub_v2_rr1_Close", 69, .3, .4}, {"LShaker_Shake1D_rr1_Close", 70, .25, .4}, {"Claves1_Hit_v2_rr1_Close", 75, .2, .55}, {"Triangle1_HitM_v1_rr1_Close", 80, .3, .3}, {"Triangle1_Hit_v2_rr1_Close", 81, 1.8, .3}};
  for (auto& q : p) hit(load(q.f), q.f, q.k, q.k, 0, 127, q.k, 32000, q.s, q.l);
}
