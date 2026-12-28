#pragma once
// road.h - which of the two ways out a connection takes: the Sense's Wi-Fi or the panel's own (tls_client.h).
//
// 28 December 2026: the air at the Sense went from 22 KB/s to 2 and back within minutes, 8 questions of 15 were lost, and every
// repeat went by the same road. So a request of some size is timed. The Sense stays the first choice, for it costs the panel no
// memory; when it is slow the other road is tried, and the faster one is kept. What was measured is forgotten in ten minutes.
// No Arduino here: tools/link/road_test.cpp.
#include <stdint.h>

struct Road {
  enum Way : uint8_t { SENSE, OWN };
  static constexpr float kFair = 6;                          // KB/s: a question of 57 KB in ten seconds
  static const uint32_t kKept = 600000;
  float    kbs[2] = {0, 0};
  uint32_t at[2] = {0, 0};
  bool     seen[2] = {false, false};
  bool known(Way w, uint32_t now) const { return seen[w] && now - at[w] < kKept; }
  Way pick(uint32_t now) const {
    if (!known(SENSE, now) || kbs[SENSE] >= kFair) return SENSE;
    if (!known(OWN, now)) return OWN;
    return kbs[OWN] > kbs[SENSE] ? OWN : SENSE;
  }
  void note(Way w, float k, uint32_t now) { kbs[w] = k; at[w] = now; seen[w] = true; }      // 0: it broke
};
inline Road &road() { static Road r; return r; }
