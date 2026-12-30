// call_media.h on this computer: the coder, a line that loses and shuffles packets, a picture in pieces.
#include "call_media.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <vector>
using namespace nkcall;
static int bad = 0, all = 0;
#define CHECK(c) do { all++; if (!(c)) { bad++; printf("FAIL %d: %s\n", __LINE__, #c); } } while (0)
// A voice that is not one: three tones that swell and fade like syllables, and a little noise.
static void speech(std::vector<int16_t> &v, int seconds) {
  srand(7);
  for (int i = 0; i < seconds * kRate; i++) {
    const double t = (double)i / kRate, env = 0.5 + 0.5 * sin(2 * M_PI * 3.1 * t);
    const double s = env * (0.5 * sin(2 * M_PI * 180 * t) + 0.3 * sin(2 * M_PI * 720 * t + 1) + 0.15 * sin(2 * M_PI * 2400 * t)) + 0.01 * (rand() % 200 - 100) / 100.0;
    v.push_back((int16_t)(s * 12000));
  }
}
static double snr(const int16_t *a, const int16_t *b, size_t n) { double s = 0, e = 0; for (size_t i = 0; i < n; i++) { s += (double)a[i] * a[i]; e += (double)(a[i] - b[i]) * (a[i] - b[i]); } return 10 * log10(s / (e + 1)); }
struct Sent { uint32_t at; std::vector<uint8_t> p; };
int main() {
  std::vector<int16_t> in; speech(in, 6);
  const int frames = (int)in.size() / kFrame;
  { // the coder alone
    Adpcm a; std::vector<int16_t> out(in.size()); uint8_t b[kVoiceBytes];
    for (int f = 0; f < frames; f++) { voicePack(a, &in[f * kFrame], b); voiceUnpack(b, &out[f * kFrame]); }
    const double q = snr(in.data(), out.data(), in.size()); printf("coder: %.1f dB, %d bit/s\n", q, kVoiceBytes * 8 * 50); CHECK(q > 20); }
  for (int trial = 0; trial < 3; trial++) { // a line: so many of a hundred lost, each late by up to so many ms
    const int lose = trial == 0 ? 0 : trial == 1 ? 5 : 15, jitter = trial == 0 ? 0 : trial == 1 ? 40 : 55;
    srand(trial + 1);
    std::vector<Sent> line; Adpcm a; uint8_t pk[kMostPacket];
    for (int f = 0; f < frames; f++) {
      Head h = {VOICE, TALK, 77, (uint16_t)(65530 + f), (uint32_t)f * 20};      // the number turns over on the way
      const size_t n = headPut(pk, h); voicePack(a, &in[f * kFrame], pk + n);
      if (rand() % 100 < lose) continue;
      line.push_back({(uint32_t)f * 20 + (jitter ? rand() % jitter : 0), std::vector<uint8_t>(pk, pk + n + kVoiceBytes)});
    }
    VoiceIn v; v.reset(); std::vector<int16_t> out((size_t)(frames + 20) * kFrame, 0); int first = -1, spoken = 0;
    for (int tick = 0; tick < frames + 20; tick++) {
      for (auto &s : line) if (s.at >= (uint32_t)tick * 20 && s.at < (uint32_t)(tick + 1) * 20) { Head h; CHECK(headGet(s.p.data(), s.p.size(), h) && h.session == 77); v.put(h.seq, s.p.data() + kHead); }
      if (v.take(&out[(size_t)tick * kFrame])) { if (first < 0) first = tick; spoken++; }
    }
    const double q = first < 0 ? -99 : snr(in.data(), &out[(size_t)first * kFrame], (size_t)(frames - 5) * kFrame);
    printf("line, %2d%% lost, up to %2d ms late: heard after %d ms, %d of %d frames, %u filled, %u too late, %.1f dB\n", lose, jitter, first * 20, spoken, frames, v.lost(), v.late(), q);
    CHECK(first >= 0 && first <= kLate + 1); CHECK(spoken > frames * (100 - lose - 8) / 100);
    if (!lose) { CHECK(q > 20); CHECK(v.lost() == 0); }
    if (lose == 5) CHECK(v.late() < 12);
  }
  { // he stops talking and begins again later: no stale sound, no long wait
    VoiceIn v; v.reset(); Adpcm a; uint8_t b[kVoiceBytes]; int16_t o[kFrame]; int heard = 0, after = 0;
    for (int f = 0; f < 30; f++) { voicePack(a, &in[f * kFrame], b); v.put((uint16_t)f, b); heard += v.take(o); }
    for (int f = 0; f < 50; f++) after += v.take(o);                                   // two seconds of nothing
    CHECK(heard >= 25 && after <= kLate + 3);
    int again = 0; for (int f = 0; f < 30; f++) { voicePack(a, &in[f * kFrame], b); v.put((uint16_t)(5000 + f), b); again += v.take(o); }
    CHECK(again >= 25); }
  { // a picture of 3700 bytes in four pieces; one piece of the second is lost; the third comes shuffled
    std::vector<uint8_t> j(3700); VideoIn v; uint8_t p[4 + kPiece]; size_t n; int whole = 0;
    for (int f = 0; f < 3; f++) {
      for (size_t i = 0; i < j.size(); i++) j[i] = (uint8_t)(i * 7 + f);
      const int order[4] = {f == 2 ? 3 : 0, 1, 2, f == 2 ? 0 : 3};
      for (int k = 0; k < 4; k++) { n = videoPiece(j.data(), j.size(), (uint16_t)(65535 + f), order[k], p); CHECK(n > 4); if (f == 1 && order[k] == 2) continue; if (v.put(p, n)) { whole++; CHECK(v.size() == j.size() && !memcmp(v.jpeg(), j.data(), j.size())); } }
    }
    CHECK(whole == 2 && v.dropped() == 1); CHECK(videoPiece(j.data(), j.size(), 1, 4, p) == 0);
    uint8_t junk[40] = {1, 0, 9, 4}; CHECK(!v.put(junk, sizeof junk)); junk[3] = 200; CHECK(!v.put(junk, sizeof junk)); }
  { uint8_t x[20] = "XX"; Head h; CHECK(!headGet(x, sizeof x, h)); CHECK(!headGet((const uint8_t *)"NK", 2, h)); }
  printf("call media: %d of %d\n", all - bad, all); return bad != 0;
}
