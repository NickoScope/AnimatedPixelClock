#pragma once
// Bells, tubes, gongs, a cuckoo and time signals, out of nothing: each is the sum of its own partials, each partial dying at its
// own pace, as the metal does it (chimes_score.h says when they are struck). Struck again, a bell goes on from where it was.
// Owned by the audio task. No ESP here: tools/chimes renders all of it on the Mac.
#include <stdint.h>

namespace chimes {
enum Voice : uint8_t { BIG_BEN, QUARTER_BELL, TUBE, RUSSIAN, SHIP, GONG, VIBRA, SCHOOL, COIL, PURE, PIPE, SINE, VOICES };
struct Strike { uint32_t at; Voice voice; float hz, loud, len; };      // ms from the beginning; hz: as the ear names it; len: s, for PIPE and SINE

class Bells {
 public:
  static const int OSC = 112, HELD = 6;
  void strike(const Strike &s, float rate);
  void add(float *lr, int n);                                         // over what is there
  bool sounding() const { return live_ > 0; }
  void stop() { for (Osc &o : osc_) o.on = false; for (Held &h : held_) h.on = false; live_ = 0; }
  void fade() { for (Osc &o : osc_) { o.c *= .9996f; o.s *= .9996f; } for (Held &h : held_) if (h.left > 400) h.left = 400; }

 private:
  struct Osc { float re, im, c, s; uint32_t key; bool on; };
  struct Held { float ph, step, vib, amp[3], env; int left, up; bool on; };
  Osc osc_[OSC] = {};
  Held held_[HELD] = {};
  int live_ = 0;
  float trem_ = 0;
};
}  // namespace chimes
