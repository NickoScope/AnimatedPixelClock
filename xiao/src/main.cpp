// The XIAO ESP32S3 Sense behind the panel: it senses and counts, the panel shows (docs/46).
// Every part is a file that puts itself into the list (module.h). This one only walks the list.
#include <Arduino.h>
#include <esp_core_dump.h>
#include <esp_system.h>
#include "board.h"
#include "module.h"
#include "panel_wire.h"

static void start(Module *m, uint32_t now) {
  m->triedMs = now;
  m->state = lnk::WORKING;                   // begin() may say fault() instead
  const bool here = !m->begin || m->begin();
  if (!here && m->state == lnk::WORKING) m->state = lnk::ABSENT;
  m->changed = true;
}

static void tellOf(Module *m) {
  lnk::Module d = {};
  d.id = m->id;
  d.state = m->state;
  strncpy(d.name, m->name, sizeof d.name - 1);
  strncpy(d.note, m->note, sizeof d.note - 1);
  wireSend(lnk::MODULE, &d, sizeof d);
  m->changed = false;
}

// Where the last fall was. The chip keeps it in its flash by itself (the partition coredump); of which firmware the addresses are,
// say the first letters of its SHA-256. For xtensa-esp32s3-elf-addr2line -pfiaC -e sense-VERSION.elf ADDRESSES.
static void tellFall() {
  esp_core_dump_summary_t *s = (esp_core_dump_summary_t *)calloc(1, sizeof *s);
  if (s && esp_core_dump_image_check() == ESP_OK && esp_core_dump_get_summary(s) == ESP_OK) {
    char t[lnk::kMaxSmall];
    int n = snprintf(t, sizeof t, "fell in %.15s, cause %u, of %.8s:%08x", s->exc_task, (unsigned)s->ex_info.exc_cause, (const char *)s->app_elf_sha256, (unsigned)s->exc_pc);
    for (uint32_t i = 0; i < s->exc_bt_info.depth && i < 11 && n < (int)sizeof t - 12; i++) n += snprintf(t + n, sizeof t - n, " %08x", (unsigned)s->exc_bt_info.bt[i]);
    wireTell(t);
  }
  free(s);
}

void setup() {
  Serial.setRxBufferSize(4096);
  Serial.begin(115200);                      // its own USB-C, for a person or tools/link/bridge.py
  pinMode(pin::LED, OUTPUT);
  digitalWrite(pin::LED, HIGH);
  wireBegin();
  uint8_t id = 1;
  for (Module *m = modules(); m; m = m->next) { m->id = id++; start(m, millis()); }
}

void loop() {
  wireLoop();
  const uint32_t now = millis();
  static bool was = false;
  static uint32_t allAt = 0;
  const bool up = wireUp();
  static bool told = false;                  // why it started, for the panel's journal: on 2026-12-27 it did so by itself, and nobody knew why
  if (up && !told) { told = true; char t[48]; snprintf(t, sizeof t, "started, reset reason %d", (int)esp_reset_reason()); wireTell(t); tellFall(); }
  if (!wireBusy()) {
    const bool all = up && (!was || now - allAt >= 10000);       // everything when the panel is met, and every 10 s
    if (all) allAt = now;
    for (Module *m = modules(); m; m = m->next) {
      if (m->state == lnk::ABSENT && now - m->triedMs >= 30000) start(m, now);
      if (m->state == lnk::WORKING && m->tick) {
        const uint32_t t = micros();
        m->tick(now);
        const uint32_t us = micros() - t;
        if (us > m->slowUs) m->slowUs = us;
      }
      if (all || (up && m->changed)) tellOf(m);
    }
  }
  was = up;
  // The yellow light: a short blink a second while the panel answers, fast blinking while it does not.
  digitalWrite(pin::LED, (up ? now % 1000 < 40 : now % 200 < 100) ? LOW : HIGH);
  if (!wireBusy()) delay(1);
}
