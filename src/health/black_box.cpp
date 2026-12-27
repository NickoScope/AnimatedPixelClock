#include "black_box.h"
#include "../util/psram_state.h"

#include <esp_freertos_hooks.h>
#include <esp_heap_caps.h>
#include <esp_system.h>

namespace {
const uint32_t kMagic = 0xB1ACB0C5;
struct Core { uint32_t ticks, at, pc[4]; char task[16]; };
struct Box { uint32_t magic; Core core[2]; char loop[20]; uint32_t loopMs; char note[200]; };
RTC_NOINIT_ATTR Box s_box;
PSRAM_ARRAY(char, s_said, [330]);              // read by loop() only; the box itself stays in RTC memory

// The first word of a task's control block is where its registers lie since the interrupt began; the second of those is its PC.
void IRAM_ATTR note(int c) {
  Core &k = s_box.core[c];
  TaskHandle_t t = xTaskGetCurrentTaskHandle();
  if (!t) return;
  const uint32_t *frame = *reinterpret_cast<uint32_t *const *>(t);
  const uint32_t a = reinterpret_cast<uint32_t>(frame);
  k.at = (k.at + 1) & 3;
  k.pc[k.at] = a >= 0x3FC88000 && a < 0x3FD00000 && !(a & 3) ? frame[1] : 0;
  const char *n = pcTaskGetName(t);
  for (int i = 0; i < 15; i++) k.task[i] = n[i];
  k.task[15] = 0;
  k.ticks++;
}
void IRAM_ATTR tick0() { note(0); }
void IRAM_ATTR tick1() { note(1); }
}  // namespace

void blackBoxBegin() {
  const esp_reset_reason_t r = esp_reset_reason();
  s_box.note[sizeof s_box.note - 1] = 0;
  if (s_box.magic == kMagic && s_box.note[0]) strlcpy(s_said, s_box.note, sizeof s_said);
  else if (s_box.magic == kMagic && (r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT)) {
    int n = 0;
    for (int c = 0; c < 2; c++) {
      Core &k = s_box.core[c];
      k.task[15] = 0;
      for (char *p = k.task; *p; p++) if (*p < 0x20 || *p > 0x7E) *p = '?';
      n += snprintf(s_said + n, sizeof s_said - n, "core %d: %u ticks, last in %s at", c, (unsigned)k.ticks, k.task);
      for (int i = 0; i < 4; i++) n += snprintf(s_said + n, sizeof s_said - n, " %08x", (unsigned)k.pc[(k.at - i) & 3]);
      n += snprintf(s_said + n, sizeof s_said - n, "; ");
    }
    s_box.loop[sizeof s_box.loop - 1] = 0;
    for (char *p = s_box.loop; *p; p++) if (*p < 0x20 || *p > 0x7E) *p = '?';
    snprintf(s_said + n, sizeof s_said - n, "loop() after %s at %u ms", s_box.loop, (unsigned)s_box.loopMs);
  }
  memset(&s_box, 0, sizeof s_box);
  s_box.magic = kMagic;
  esp_register_freertos_tick_hook_for_cpu(tick0, 0);
  esp_register_freertos_tick_hook_for_cpu(tick1, 1);
}
void blackBoxLoop(const char *tag) {
  strncpy(s_box.loop, tag, sizeof s_box.loop - 1);
  s_box.loopMs = millis();
}
void blackBoxHeap(const char *page, const char *doing) {
  static char shown[4][20] = {}, busy[24] = "";
  static uint32_t wholeMs = 0, dueMs = 5000, slowUs = 0;
  static uint8_t at = 0;
  const uint32_t now = millis();
  if (strncmp(shown[at], page, sizeof shown[0] - 1)) {
    at = (at + 1) & 3;
    strlcpy(shown[at], page, sizeof shown[0]);
    if ((int32_t)(dueMs - now) > 1000) dueMs = now + 1000;
  }
  if (doing[0]) strlcpy(busy, doing, sizeof busy);
  if ((int32_t)(now - dueMs) < 0) return;
  // The words first: where the list is badly spoiled the look itself crashes on it, and they are all that is left.
  snprintf(s_box.note, sizeof s_box.note, "the heap was whole at %u ms, spoiled at %u; pages %s, %s, %s, %s; %s; restarted by itself",
           (unsigned)wholeMs, (unsigned)now, shown[(at + 1) & 3], shown[(at + 2) & 3], shown[(at + 3) & 3], shown[at], busy[0] ? busy : "agent idle");
  const uint32_t t = micros();
  const bool whole = heap_caps_check_integrity(MALLOC_CAP_INTERNAL, false) && heap_caps_check_integrity(MALLOC_CAP_SPIRAM, false);
  const uint32_t us = micros() - t;
  if (us > slowUs) { slowUs = us; Serial.printf("[heap] looked through in %u us\n", (unsigned)us); }
  if (whole) { s_box.note[0] = 0; wholeMs = now; dueMs = now + 5000; busy[0] = 0; return; }
  Serial.println(s_box.note);
  esp_restart();
}
const char *blackBoxSaid() { return s_said; }
