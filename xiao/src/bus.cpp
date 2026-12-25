// The I2C bus: finds what is plugged in, every 10 s, and reads what it knows. See bus.h.
#include "bus.h"
#include <Arduino.h>
#include "board.h"
#include "panel_wire.h"

static Device *s_first = nullptr;
Device::Device(const char *n, const uint8_t *a, uint8_t na, bool (*p)(uint8_t), uint8_t (*r)(uint8_t, lnk::Value *), uint32_t ms)
    : name(n), addrs(a), naddrs(na), probe(p), read(r), everyMs(ms), next(s_first) { s_first = this; }

static bool begin();
static void tick(uint32_t now);
MODULE(i2c, 0, begin, tick, nullptr);

static bool begin() {
  static const uint8_t PINS[] = {pin::SDA, pin::SCL};
  if (!pin::take("i2c", PINS, 2)) return false;
  // With nothing on it the lines hang on the chip's own weak pull-ups, enough to tell an empty bus from a short.
  pinMode(pin::SDA, INPUT_PULLUP);
  pinMode(pin::SCL, INPUT_PULLUP);
  delay(2);
  if (!digitalRead(pin::SDA) || !digitalRead(pin::SCL)) { self.say("a line is held at 0 V: check the wiring"); return false; }
  Wire.setTimeOut(20);
  return Wire.begin(pin::SDA, pin::SCL, 100000);
}

static bool there(uint8_t a) { Wire.beginTransmission(a); return Wire.endTransmission() == 0; }

// One address a turn: a scan of the whole bus would hold the loop.
static void tick(uint32_t now) {
  static uint8_t a = 0;
  static uint32_t restMs = 0;
  static char seen[40] = "";
  static bool any = false;
  if (a) {
    if (there(a)) {
      any = true;
      const char *who = nullptr;
      for (Device *d = s_first; d; d = d->next)
        for (uint8_t i = 0; i < d->naddrs && !who; i++)
          if (d->addrs[i] == a && (d->addr == a || (!d->addr && d->probe(a)))) { d->addr = a; d->misses = 0; who = d->name; }
      char one[20];
      snprintf(one, sizeof one, "%s%02x %s", seen[0] ? ", " : "", a, who ? who : "?");
      if (strlen(seen) + strlen(one) < sizeof seen) strcat(seen, one);
    }
    if (++a > 0x77) { a = 0; restMs = now; self.say(any ? seen : "nothing on the bus"); }
  } else if (now - restMs >= 10000 || !restMs) { a = 0x08; seen[0] = 0; any = false; }

  for (Device *d = s_first; d; d = d->next) {
    if (!d->addr || now - d->at < d->everyMs) continue;
    d->at = now;
    lnk::Value v[6];
    const uint8_t n = d->read(d->addr, v);
    if (n) { d->misses = 0; self.values(v, n); }
    else if (++d->misses >= 3) d->addr = 0;          // unplugged: the scan will find it again
    return;                                          // one a turn
  }
}
