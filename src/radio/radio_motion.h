#pragma once
// ============================================================
// radio_motion.h - somebody moves: read off the radio signal
// ============================================================
// Every packet from the router comes with the channel's shape: how loud each of 52 subcarriers arrived (CSI). The
// room makes that shape, walls, furniture and people; when a body moves, it changes. The router changes it too: at
// another speed its antennas send another way, and the shape is half another (measured 2026-12-26: MCS 3 and 4 are
// two groups, 52% apart, 7% wide, with not five packets in three thousand on the wrong side). So a packet is
// compared with those of its own speed only. `move`: how far a second's packets lie from the last two minutes' mean,
// in hundredths of the mean loudness; a still room has its noise there, always as much. `drift`: how far that mean
// went from the last ten minutes': a body that sat down elsewhere, a door. No Arduino: tools/radio/radio_test.cpp.
#include <math.h>
#include <stdint.h>
#include <string.h>

class RadioMotion {
public:
  static const int kBins = 52, kSpeeds = 6;
  struct Second { float move = 0, drift = 0; int packets = 0, rssi = 0; bool good = false; };
  // A second's mean shape at one speed, for the card: whoever finds a better rule can try it on the days there are.
  struct Shape { uint32_t time; uint8_t speed, packets; int8_t rssi; uint8_t version; uint16_t spread; uint8_t bin[kBins], pad[2]; };      // bin: 50 is the mean loudness

  // buf: esp_wifi's, the legacy training field first: 64 pairs (imaginary, real), subcarriers 0..31, -32..-1.
  void packet(const int8_t *buf, int len, bool firstBad, int rssi, uint8_t speed) {
    if (len < 128) return;
    float a[kBins], p[kBins], sum = 0;
    for (int k = 0; k < kBins; k++) {
      const int bin = k < 26 ? 38 + k : k - 25;       // -26..-1, then 1..26
      const int re = buf[bin * 2 + 1], im = buf[bin * 2];
      a[k] = (float)(re * re + im * im);
    }
    if (firstBad) a[26] = a[27];
    for (int k = 0; k < kBins; k++) {                 // a room's shape is smooth, the noise is not: the mean of nine neighbours
      float t = 0; int m = 0;
      for (int i = k - 4; i <= k + 4; i++) if (i >= 0 && i < kBins) { t += a[i]; m++; }
      p[k] = t / m;
      sum += p[k];
    }
    if (sum < kBins) return;                          // nothing but noise
    n_++; rssi_ += rssi;
    Speed *v = nullptr;
    for (Speed &t : speeds_) if (t.seen && t.speed == speed) v = &t;
    if (!v) {                                         // a new one in the place of the longest unheard
      v = &speeds_[0];
      for (Speed &t : speeds_) if (t.at < v->at) v = &t;
      *v = Speed();
      v->speed = speed;
    }
    v->at = clock_; v->seen++; v->n++;
    float off = 0;
    for (int k = 0; k < kBins; k++) {
      p[k] *= kBins / sum;
      if (v->seen == 1) v->mean[k] = p[k];
      const float d = p[k] - v->mean[k];
      off += d * d; v->sum[k] += p[k];
    }
    v->off += off / kBins;
    if (v->seen > kLearn) { off_ += off / kBins; known_++; }
  }
  Second second() {
    Second r;
    r.packets = n_; r.rssi = n_ ? (int)lroundf((float)rssi_ / n_) : 0;
    r.good = known_ >= 8;
    if (r.good) r.move = 100 * sqrtf(off_ / known_);
    clock_++;
    const Speed *most = nullptr;
    for (Speed &v : speeds_) {
      shape_[&v - speeds_].packets = 0;
      if (!v.n) continue;
      Shape &o = shape_[&v - speeds_];
      o.speed = v.speed; o.packets = (uint8_t)(v.n > 255 ? 255 : v.n); o.rssi = (int8_t)r.rssi; o.version = 1;
      const float spread = 10000 * sqrtf(v.off / v.n);
      o.spread = (uint16_t)(spread > 65535 ? 65535 : spread);
      // By packets, not by seconds: a speed that is rare learns slower. The first ones weigh as much as each other.
      const float w = (float)v.n / (v.seen < 2400 ? v.seen : 2400), w10 = w / 5;
      float s = 0;
      for (int k = 0; k < kBins; k++) {
        const float m = v.sum[k] / v.n;
        o.bin[k] = (uint8_t)(m > 5.1f ? 255 : m * 50 + 0.5f);
        v.mean[k] += w * (m - v.mean[k]);
        if (v.seen <= kLearn) v.slow[k] = v.mean[k];
        v.slow[k] += w10 * (v.mean[k] - v.slow[k]);
        s += (v.mean[k] - v.slow[k]) * (v.mean[k] - v.slow[k]);
        v.sum[k] = 0;
      }
      v.drift = 100 * sqrtf(s / kBins);
      if (!most || v.n > most->n) { most = &v; r.drift = v.drift; }
    }
    for (Speed &v : speeds_) { v.n = 0; v.off = 0; }
    n_ = rssi_ = known_ = 0; off_ = 0;
    return r;
  }
  const Shape &shape(int i) const { return shape_[i]; }      // of the second just over; packets 0: none

private:
  static const uint32_t kLearn = 200;                 // packets before a speed's mean is worth comparing with
  struct Speed { float mean[kBins], slow[kBins], sum[kBins], off = 0, drift = 0; uint32_t seen = 0, at = 0; int n = 0; uint8_t speed = 0;
    Speed() { memset(mean, 0, sizeof mean); memset(slow, 0, sizeof slow); memset(sum, 0, sizeof sum); } };
  Speed speeds_[kSpeeds];
  Shape shape_[kSpeeds] = {};
  float off_ = 0;
  int n_ = 0, rssi_ = 0, known_ = 0;
  uint32_t clock_ = 1;
};
static_assert(sizeof(RadioMotion::Shape) == 64, "a line of /presence/<date>.shp");

// Is it movement? The quiet of this place is read off the last hour: the level one second in five stays under, and how
// far below it the calmest go. Movement is only ever above, so it does not spoil either. Three seconds of the last
// five over the line are a movement; somebody is here for `hold` after the last.
class RadioSomebody {
public:
  float quiet = 0, line = 0;
  bool moving = false;
  void second(float move, uint32_t s) {
    const uint8_t b = bin(move);
    if (n_ == kHour) count_[past_[at0_]]--; else n_++;
    past_[at0_] = b; count_[b]++;
    at0_ = (at0_ + 1) % kHour;
    const float low = level(0.05f);
    quiet = level(0.2f);
    line = quiet + fmaxf(quiet * 0.25f, 5 * (quiet - low));
    if (line > low * 1.9f) line = low * 1.9f;         // an hour, or a start, full of movement: the calmest seconds are the ones to go by
    last_ = (uint8_t)(last_ << 1 | (move > line));
    int k = 0;
    for (int i = 0; i < 5; i++) k += last_ >> i & 1;
    moving = n_ >= 60 && k >= 3;                      // the first minute only learns
    if (moving) { at_ = s; ever_ = true; }
  }
  bool here(uint32_t s, uint32_t hold) const { return ever_ && s - at_ < hold; }
  uint32_t ago(uint32_t s) const { return ever_ ? s - at_ : 0xFFFFFFFF; }
private:
  static const int kHour = 3600;
  static uint8_t bin(float v) { const float b = 32 * log2f(fmaxf(v, 0.5f) * 2); return b > 255 ? 255 : (uint8_t)b; }      // 2% apart
  float level(float part) const {
    int left = (int)(part * n_), b = 0;
    while (b < 255 && (left -= count_[b]) >= 0) b++;
    return 0.5f * exp2f((b + 0.5f) / 32);
  }
  uint8_t past_[kHour] = {};
  uint16_t count_[256] = {};
  int n_ = 0, at0_ = 0;
  uint32_t at_ = 0;
  uint8_t last_ = 0;
  bool ever_ = false;
};
