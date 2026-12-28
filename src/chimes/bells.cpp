#include "bells.h"
#include <math.h>
#include <string.h>
#if defined(__XTENSA__)
#pragma GCC optimize("O3")
#endif

namespace chimes {
namespace {
struct Partial { float ratio, amp, t60; };                             // to the pitch; loudness; seconds to a thousandth
// The Great Bell at Westminster as measured on the BBC's recordings of 1953 and 1969 and by W. Hibbert: hertz, not ratios. Two
// lines are double, because the bell is cracked: hence its slow beat of 0.37 s.
const Partial kBigBen[] = {{200.26f, .34f, 29}, {332.74f, .50f, 14.2f}, {335.44f, .55f, 14.2f}, {494.83f, .24f, 17.3f}, {499.67f, .28f, 17.3f}, {677.6f, .62f, 9.3f},
  {883.34f, .80f, 8.0f}, {1088.2f, .55f, 7.1f}, {1315.5f, .48f, 5.5f}, {1748, .34f, 3.4f}, {2196, .24f, 2.0f}, {2690, .18f, 1.2f}, {3420, .16f, .35f}};
// The four Whitechapel quarter bells beside it, to the nominal; the tierce is flat, .591 where a modern founder makes .600.
const Partial kQuarter[] = {{.262f, .22f, 15}, {.5f, .42f, 8}, {.591f, .60f, 7.5f}, {.752f, .14f, 3}, {1, 1, 4.6f}, {1.497f, .70f, 3.0f}, {2.01f, .46f, 2.0f}, {2.57f, .30f, 1.3f}, {3.16f, .2f, .8f}, {4.6f, .16f, .12f}};
// A tube hung at its node: the modes of a free bar; the ear puts the note an octave under the fourth.
const Partial kTube[] = {{.224f, .03f, 9}, {.617f, .12f, 8}, {1.21f, .30f, 6.5f}, {2, 1, 5.2f}, {2.987f, .78f, 3.6f}, {4.17f, .46f, 2.2f}, {5.55f, .26f, 1.3f}, {7.1f, .14f, .5f}};
// A Russian bell, cast thicker in the lip and never tuned: no third in it, a hum an octave and a bit under, a sharp bright edge.
const Partial kRussian[] = {{.47f, .40f, 13}, {.5f, .20f, 13}, {1, .95f, 7}, {1.013f, .45f, 7}, {1.52f, .50f, 4.5f}, {2.08f, .75f, 3.6f}, {2.71f, .50f, 2.4f}, {3.42f, .36f, 1.6f}, {4.2f, .26f, 1.0f}, {6.1f, .22f, .1f}};
const Partial kShip[] = {{.5f, .22f, 4.5f}, {1, .55f, 3.6f}, {1.19f, .45f, 3.2f}, {1.51f, .16f, 1.8f}, {2, 1, 2.6f}, {2.014f, .5f, 2.6f}, {3.01f, .62f, 1.6f}, {4.17f, .44f, 1.0f}, {5.4f, .3f, .6f}, {8.2f, .3f, .05f}};
// A gong of steel wire round the movement of a watch, and the coil a wooden clock strikes: a bar clamped at one end.
const Partial kGong[] = {{.36f, .05f, 1.6f}, {1, 1, 1.5f}, {1.007f, .35f, 1.5f}, {1.96f, .55f, 1.0f}, {3.24f, .36f, .6f}, {4.84f, .2f, .35f}, {2.6f, .12f, .05f}};
const Partial kCoil[] = {{1, .8f, 2.6f}, {1.72f, .7f, 2.2f}, {2.53f, .6f, 1.6f}, {3.4f, .45f, 1.2f}, {4.37f, .35f, .8f}, {5.9f, .25f, .4f}, {8.1f, .2f, .06f}};
const Partial kVibra[] = {{1, 1, 5.5f}, {4, .22f, 1.6f}, {9.9f, .07f, .35f}, {14, .05f, .04f}};
const Partial kSchool[] = {{.5f, .3f, 4}, {1, 1, 3.6f}, {2, .5f, 2.6f}, {2.4f, .3f, 2}, {3, .22f, 1.6f}, {4.5f, .14f, .6f}};      // the loudspeaker of a school corridor
const Partial kPure[] = {{1, 1, 3.2f}};
const struct { const Partial *p; int n; float gain; } kVoice[] = {{kBigBen, 13, .23f}, {kQuarter, 10, .19f}, {kTube, 8, .20f}, {kRussian, 10, .20f}, {kShip, 10, .19f}, {kGong, 7, .22f}, {kVibra, 4, .34f}, {kSchool, 6, .26f}, {kCoil, 7, .13f}, {kPure, 1, .42f}};
}  // namespace

void Bells::strike(const Strike &s, float rate) {
  if (s.voice >= PIPE) {                                               // it lasts as long as it is blown
    Held *h = &held_[0];
    for (Held &x : held_) if (!x.on) { h = &x; break; }
    *h = {0, s.hz / rate, 0, {s.voice == PIPE ? .85f : 1.f, s.voice == PIPE ? .05f : 0, s.voice == PIPE ? .13f : 0}, 0, (int)(s.len * rate), (int)(rate * (s.voice == PIPE ? .018f : .002f)), true};
    for (float &a : h->amp) a *= s.loud * .42f;
    live_ = 1;
    return;
  }
  const auto &v = kVoice[s.voice];
  for (int i = 0; i < v.n; i++) {
    const float hz = s.voice == BIG_BEN ? v.p[i].ratio : v.p[i].ratio * s.hz;
    if (hz > rate * .42f) continue;
    const uint32_t key = (uint32_t)s.voice << 28 | (uint32_t)i << 20 | ((uint32_t)(s.hz * 8) & 0xFFFFF);
    const float a = v.p[i].amp * v.gain * s.loud * (i > 2 ? .35f + .65f * s.loud : 1);      // struck harder, it is brighter
    Osc *o = nullptr, *least = &osc_[0]; float low = 1e9f;
    for (Osc &x : osc_) {
      if (x.on && x.key == key) { o = &x; break; }
      const float e = x.on ? x.re * x.re + x.im * x.im : -1;
      if (e < low) { low = e; least = &x; }
    }
    if (!o) { o = least; o->re = o->im = 0; o->key = key; o->on = true; }
    const float w = 6.2831853f * hz / rate, d = powf(.001f, 1 / (v.p[i].t60 * rate));
    o->c = d * cosf(w); o->s = d * sinf(w);
    o->re += a;                                                        // the sum is heard on the other axis: from silence, not with a click
  }
  live_ = 1;
}

void Bells::add(float *lr, int n) {
  if (!live_) return;
  int live = 0;
  float one[128] = {};                                                 // one channel, near at hand; n is even and at most 128
  trem_ += 5.2f * n / 48000; if (trem_ >= 1) trem_ -= 1;
  const float fan = .80f + .20f * sinf(6.2831853f * trem_);            // the vibraphone's motor
  for (Osc &o : osc_) {
    if (!o.on) continue;
    float re = o.re, im = o.im; const float c = o.c, s = o.s, g = (o.key >> 28) == VIBRA ? fan : 1;
    for (float *p = one, *end = one + n; p < end; p += 2) {           // two at a time: this is most of the work
      const float x = re * c - im * s, y = re * s + im * c;
      p[0] += y * g;
      re = x * c - y * s; im = x * s + y * c;
      p[1] += im * g;
    }
    o.re = re; o.im = im;
    if (re * re + im * im < 1.6e-7f) o.on = false; else live++;
  }
  for (Held &h : held_) {
    if (!h.on) continue;
    for (int i = 0; i < n; i++) {
      const float want = h.left > 0 ? 1.f : 0.f;
      h.env += (want > h.env ? 1.f : -1.f) / (want > h.env ? h.up : h.up * 1.6f); h.env = h.env < 0 ? 0 : h.env > 1 ? 1 : h.env;
      const float p = 6.2831853f * h.ph, y = h.env * (h.amp[0] * sinf(p) + (h.amp[1] ? h.amp[1] * sinf(2 * p) + h.amp[2] * sinf(3 * p) : 0));
      h.ph += h.step; if (h.ph >= 1) h.ph -= 1;
      one[i] += y; h.left--;
    }
    if (h.left <= 0 && h.env <= 0) h.on = false; else live++;
  }
  for (int i = 0; i < n; i++) { lr[2 * i] += one[i]; lr[2 * i + 1] += one[i]; }
  live_ = live;
}
}  // namespace chimes
