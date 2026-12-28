// The Sense itself: how warm the chip is, how much memory is left, which part holds the turn longest.
#include <Arduino.h>
#include <WiFi.h>
#include "module.h"

static void tick(uint32_t now);
MODULE(sense, 0, nullptr, tick, nullptr);

static void tick(uint32_t now) {
  static uint32_t at = 0;
  if (at && now - at < 10000) return;
  at = now;
  const lnk::Value v[] = {value("chip", temperatureRead(), "C"), value("ram", ESP.getFreeHeap() / 1024.0f, "KB"),
                          value("psram", ESP.getFreePsram() / 1024.0f, "KB"), value("up", now / 1000.0f, "s"),
                          value("wifi", (float)WiFi.RSSI(), "dBm"), value("chan", (float)WiFi.channel(), "")};
  self.values(v, WiFi.status() == WL_CONNECTED ? 6 : 4);
  Module *slow = modules();
  for (Module *m = modules(); m; m = m->next) if (m->slowUs > slow->slowUs) slow = m;
  char n[40];
  snprintf(n, sizeof n, "slowest: %s, %u ms", slow->name, (unsigned)(slow->slowUs / 1000));
  self.say(n);
}
