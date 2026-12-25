// The list of parts, and the pins they hold. See module.h, board.h.
#include "module.h"
#include <Arduino.h>
#include "board.h"
#include "panel_wire.h"

static Module *s_first = nullptr;            // set before any constructor runs: it is a constant

Module::Module(const char *n, uint16_t c, bool (*b)(), void (*t)(uint32_t), void (*k)(const lnk::Frame &))
    : name(n), can(c), begin(b), tick(t), take(k), next(nullptr) {
  // By name, so that the numbers do not hang on the order the linker chose.
  Module **at = &s_first;
  while (*at && strcmp((*at)->name, n) < 0) at = &(*at)->next;
  next = *at;
  *at = this;
}
Module *modules() { return s_first; }

void Module::say(const char *what) {
  if (!strncmp(note, what, sizeof note - 1)) return;
  strncpy(note, what, sizeof note - 1);
  changed = true;
}
void Module::fault(const char *why) {
  if (state != lnk::FAULT) { state = lnk::FAULT; changed = true; }
  say(why);
}
void Module::values(const lnk::Value *v, uint8_t n) {
  uint8_t d[1 + 6 * sizeof(lnk::Value)];
  if (n > 6) n = 6;
  d[0] = id;
  memcpy(d + 1, v, n * sizeof(lnk::Value));
  wireSend(lnk::VALUES, d, 1 + n * sizeof(lnk::Value));
}

bool pin::take(const char *who, const uint8_t *pins, uint8_t n) {
  static const char *held[49] = {};
  for (uint8_t i = 0; i < n; i++)
    if (pins[i] < 49 && held[pins[i]] && strcmp(held[pins[i]], who)) {
      char line[80];
      snprintf(line, sizeof line, "%s wants GPIO%u, %s has it", who, pins[i], held[pins[i]]);
      wireTell(line);
      return false;
    }
  for (uint8_t i = 0; i < n; i++) if (pins[i] < 49) held[pins[i]] = who;
  return true;
}
