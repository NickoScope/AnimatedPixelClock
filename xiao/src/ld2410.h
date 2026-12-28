#pragma once
// ============================================================
// ld2410.h - what the HLK-LD2410 (also B and C) says of itself on its wire
// ============================================================
// Hi-Link's own paper: "LD2410C serial communication protocol", V1.09, 2025-06-09, chapter 2.3. 256000 baud, 8N1, about ten
// reports a second, little endian:
//
//   F4 F3 F2 F1 | length, 2 | type | AA | state, moving cm 2, energy, still cm 2, energy, distance cm 2 | ... | 55 00 | F8 F7 F6 F5
//
// Type 2 is the plain report, 13 bytes; type 1, the engineer's, has the energy of each gate after the same beginning. There is no
// checksum: the head, the length, AA, 55 00 and the tail all have to be right. No Arduino here: tools/link/ld2410_test.cpp.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

struct Ld2410 {
  enum : uint8_t { MOVING = 1, STILL = 2 };
  struct Report { uint8_t state, moveE, stillE; uint16_t moveCm, stillCm, cm; };
  Report last = {};
  uint32_t good = 0, bad = 0;

  // One byte in; true: `last` is new. States 4 to 6 are its measuring of an empty room, not people: no report.
  bool feed(uint8_t b) {
    if (n_ < 4) {
      static const uint8_t kHead[] = {0xF4, 0xF3, 0xF2, 0xF1};
      if (b != kHead[n_]) n_ = 0;
      if (b == kHead[n_]) b_[n_++] = b;
      return false;
    }
    b_[n_++] = b;
    if (n_ < 6) return false;
    const size_t len = b_[4] | b_[5] << 8;
    if (len < 13 || len + 10 > sizeof b_) { bad++; n_ = 0; return false; }
    if (n_ < len + 10) return false;
    n_ = 0;
    const uint8_t *d = b_ + 6;
    static const uint8_t kTail[] = {0xF8, 0xF7, 0xF6, 0xF5};
    if ((d[0] != 1 && d[0] != 2) || d[1] != 0xAA || d[len - 2] != 0x55 || d[len - 1] != 0 || memcmp(d + len, kTail, 4)) { bad++; return false; }
    good++;
    if (d[2] > 3) return false;
    last.state = d[2];
    last.moveCm = (uint16_t)(d[3] | d[4] << 8); last.moveE = d[5];
    last.stillCm = (uint16_t)(d[6] | d[7] << 8); last.stillE = d[8];
    last.cm = (uint16_t)(d[9] | d[10] << 8);
    return true;
  }
  // How far, in cm; 0: nobody. The paper's own examples have 0 for the distance with somebody there: then the target's.
  static uint16_t far(const Report &r) {
    if (!(r.state & 3)) return 0;
    if (r.cm) return r.cm;
    return r.state & MOVING ? r.moveCm : r.stillCm;
  }

private:
  uint8_t b_[80];
  size_t n_ = 0;
};
