#pragma once
// ============================================================
// module.h - plug and play: a part of the Sense is one file
// ============================================================
// The file ends with MODULE(...): the part is in the list before setup() runs,
// and nothing else names it - not main.cpp, not the wire, not the panel, which
// learns of it from what it says of itself (lnk::MODULE, lnk::VALUES).
//
//   static bool begin()                  false: it is not here; begin() is asked again every 30 s
//   static void tick(uint32_t now)       every turn of loop(), never more than a few milliseconds
//   static void take(const lnk::Frame &) every frame from the panel the wire did not take itself
//   MODULE(name, lnk::CAN_..., begin, tick, take);          nullptr for what it has no use of
//
// Everything here runs in loop() on core 1, and only there may a part send: a part with a task of its own on
// core 0 (sound, camera) leaves its result where its tick() picks it up.
//
// A part that fails says fault("why") and is left alone; the others go on.
#include <stdint.h>
#include "link_proto.h"

struct Module {
  const char *name;
  uint16_t    can;
  bool (*begin)();
  void (*tick)(uint32_t now);
  void (*take)(const lnk::Frame &f);
  uint8_t  id = 0, state = lnk::ABSENT;
  char     note[40] = "";
  bool     changed = true;
  uint32_t triedMs = 0, slowUs = 0;          // slowUs: its longest turn
  Module  *next;

  Module(const char *n, uint16_t c, bool (*b)(), void (*t)(uint32_t), void (*k)(const lnk::Frame &));
  void fault(const char *why);
  void say(const char *what);                // the note the panel shows beside its name
  void values(const lnk::Value *v, uint8_t n);
};
Module *modules();                           // the first; then ->next

#define MODULE(NAME, CAN, BEGIN, TICK, TAKE) static Module self(#NAME, CAN, BEGIN, TICK, TAKE)

inline lnk::Value value(const char *key, float v, const char *unit) {
  lnk::Value x = {};
  strncpy(x.key, key, sizeof x.key - 1);
  strncpy(x.unit, unit, sizeof x.unit - 1);
  x.v = v;
  return x;
}
