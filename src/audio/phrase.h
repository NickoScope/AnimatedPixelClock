#pragma once
// phrase.h - when somebody has finished speaking. Fed with 16 kHz mono; blocks of an eighth of a second.
// The room's own noise is learnt as it goes, so a fan is not speech and a whisper beside a quiet wall is.
// Runs on the Sense (xiao/src/sound.cpp) while it records, on the panel to throw silence away before a
// recogniser invents words for it, and on this computer (tools/sound/phrase_test.cpp).
#include <math.h>
#include <stdint.h>
struct Phrase {
  enum { BLOCK = 2000, START = 2, END = 10, NOBODY = 48 };   // speech after 1/4 s, over after 1 1/4 s of quiet, nobody in 6 s
  float sum = 0, floor = 0, dc = 0;
  int n = 0, blocks = 0, loud = 0, run = 0, quiet = 0;
  bool begun = false;
  // true: the recording may stop here
  bool feed(int16_t s) {
    dc += (s - dc) * .002f;
    sum += (s - dc) * (s - dc);
    if (++n < BLOCK) return false;
    const float rms = sqrtf(sum / n);
    sum = 0; n = 0; blocks++;
    if (blocks == 1) floor = rms < 400 ? rms : 400;
    const bool on = rms > 120 && rms > floor * 2.6f;
    if (!on) floor += (rms - floor) * (rms < floor ? .5f : .08f);
    if (on) { loud++; run++; quiet = 0; if (run >= START) begun = true; } else { run = 0; quiet++; }
    return begun ? quiet >= END : blocks >= NOBODY;
  }
  bool spoken() const { return begun && loud >= 4; }
};
