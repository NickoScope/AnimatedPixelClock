#pragma once
// road.h - which of the two ways out a connection takes: the Sense's Wi-Fi or the panel's own (tls_client.h).
//
// 28 December 2026: the air at the Sense went from 22 KB/s to 2 and back within minutes, 8 questions of 15 were lost, and every
// repeat went by the same road. So a request of some size is timed. The Sense stays the first choice, for it costs the panel no
// memory; when it is slow the other road is tried, and the faster one is kept. What was measured is forgotten in ten minutes, or in an hour while the panel's own road is good and the
// Sense's was not: on the panel they were 226 KB/s and 3.
// No Arduino here: tools/link/road_test.cpp.
#include <stdint.h>

struct Road {
  enum Way : uint8_t { SENSE, OWN };
  static constexpr float kFair = 6;                          // KB/s: a question of 57 KB in ten seconds
  static const uint32_t kKept = 600000, kLong = 3600000;
  static const int32_t  kQuiet = 25000;                      // ms without a word: this road is taken for broken
  // since may be a moment ahead of now: a mark is made with |1. 2.34.0 took that for 49 days of silence, and left the good road.
  static bool quiet(uint32_t now, uint32_t since) { return (int32_t)(now - since) > kQuiet; }
  float    kbs[2] = {0, 0};
  uint32_t at[2] = {0, 0};
  bool     seen[2] = {false, false};
  bool known(Way w, uint32_t now) const { return seen[w] && now - at[w] < (seen[SENSE] && seen[OWN] && kbs[SENSE] < kFair && kbs[OWN] >= kFair ? kLong : kKept); }
  Way pick(uint32_t now) const {
    if (!known(SENSE, now) || kbs[SENSE] >= kFair) return SENSE;
    if (!known(OWN, now)) return OWN;
    return kbs[OWN] > kbs[SENSE] ? OWN : SENSE;
  }
  void note(Way w, float k, uint32_t now) { kbs[w] = k; at[w] = now; seen[w] = true; }      // 0: it broke
};
inline Road &road() { static Road r; return r; }
