#pragma once
// ap_choice.h - which of a home's access points to join: the strongest, but one that has refused goes behind the others.
// No Arduino here: tools/link/ap_choice_test.cpp.
#include <stdint.h>
#include <string.h>

struct ApChoice {
  static const int kPenalty = 15, kMost = 4, kKept = 6;        // dB a refusal, refusals that count, points remembered
  struct One { uint8_t mac[6]; uint8_t n; } bad[kKept] = {};
  uint8_t turn = 0;
  One *find(const uint8_t *m) { for (One &x : bad) if (x.n && !memcmp(x.mac, m, 6)) return &x; return nullptr; }
  int worth(const uint8_t *m, int dbm) { const One *x = find(m); return dbm - (x ? kPenalty * x->n : 0); }
  void refused(const uint8_t *m) {
    if (One *x = find(m)) { if (x->n < kMost) x->n++; return; }
    memcpy(bad[turn].mac, m, 6); bad[turn].n = 1; turn = (turn + 1) % kKept;
  }
  void joined(const uint8_t *m) { if (One *x = find(m)) x->n = 0; }
};
