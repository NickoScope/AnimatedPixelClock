#pragma once
// ============================================================
// seen_week.h - a week of "somebody was here", ten minutes a piece
// ============================================================
// A day is its number since 1970 in local time, a piece is 0..143. In each lies for how many of its 600 seconds the radar saw
// somebody, in fives (0..120), or kNone: nobody looked. The struct goes to the card as it is. No Arduino: tools/link/seen_week_test.cpp.
#include <stdint.h>
#include <string.h>

struct SeenWeek {
  static const int kDays = 7, kPieces = 144;
  static const uint8_t kNone = 255;
  static const uint32_t kMagic = 0x314E4553;         // "SEN1"
  struct Day { int32_t no; uint8_t p[kPieces]; };
  uint32_t magic;
  Day d[kDays];

  void clear() { magic = kMagic; for (Day &x : d) { x.no = -1; memset(x.p, kNone, sizeof x.p); } }
  bool whole() const {                                // what came from the card
    if (magic != kMagic) return false;
    for (const Day &x : d) for (uint8_t v : x.p) if (v > 120 && v != kNone) return false;
    return true;
  }
  const Day *day(int32_t no) const { for (const Day &x : d) if (no >= 0 && x.no == no) return &x; return nullptr; }
  void put(int32_t no, int piece, int seconds) {
    if (no < 0 || piece < 0 || piece >= kPieces) return;
    Day *to = const_cast<Day *>(day(no));
    if (!to) {                                        // the oldest gives its place, or one that a wrong clock put into the future
      to = &d[0];
      for (Day &x : d) if (x.no > no + 1 ? to->no <= no + 1 : (to->no <= no + 1 && x.no < to->no)) to = &x;
      to->no = -1;
      memset(to->p, kNone, sizeof to->p);
      to->no = no;
    }
    to->p[piece] = (uint8_t)((seconds < 0 ? 0 : seconds > 600 ? 600 : seconds) / 5);
  }
  int seconds(int32_t no, int piece) const {          // -1: nobody looked
    const Day *x = day(no);
    return !x || piece < 0 || piece >= kPieces || x->p[piece] == kNone ? -1 : x->p[piece] * 5;
  }
  int total(int32_t no) const {                       // seconds of the day; -1: nobody looked at all
    int sum = -1;
    for (int i = 0; i < kPieces; i++) { const int s = seconds(no, i); if (s >= 0) sum = (sum < 0 ? 0 : sum) + s; }
    return sum;
  }
};
