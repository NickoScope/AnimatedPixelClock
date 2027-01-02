#include "tap.h"

#if defined(TAP_ENABLED)

#include <Arduino.h>
#include <atomic>
#include <Preferences.h>
#include <driver/i2c.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "../board/board_i2c.h"
#include "../ir/ir.h"
#include "../panel/panel.h"
#include "../sound/sound.h"
#include "tap_model.h"

// The chip, by its datasheet (QMI8658C, QST, rev 0.6; datasheet-lens 5518afa3ec3a):
//   WHO_AM_I 0x00 reads 0x05 (p. 26)          CTRL1 0x02: bit 6 address auto increment (p. 27)
//   CTRL2 0x03: aFS<6:4> 001 = +-4 g, aODR<3:0> 0100 = 500 Hz (p. 27)
//   CTRL7 0x08: bit 0 aEN, the accelerometer alone (p. 30)       AX_L 0x35, six bytes to AZ_H (p. 23)
// +-4 g in 16 bits: 8192 counts a g.
//
// Read through the IDF's driver and not through Wire: Wire keeps what it read in one buffer for all tasks
// (src/board/board_i2c.h, "not covered" 1), and this task reads 200 times a second. The IDF's own lock keeps its
// transactions whole among Wire's. The bus runs at 100 kHz: one reading is 0.8 ms of it, a sixth of its time.
namespace {

const char *kNs = "tap";
const i2c_port_t kPort = I2C_NUM_0;
uint8_t s_addr = 0;
bool    s_chip = false, s_swap = false;
bool    s_on = false;
uint8_t s_sens = 3;
const float kThr[5] = {2600, 1700, 1100, 700, 420};     // sensitivity 1..5: the least jump, in counts between two samples

tap::Pattern s_slot[tap::kSlots];
uint8_t s_fn[tap::kSlots];
uint8_t s_page[tap::kSlots];
char    s_pageName[tap::kSlots][25];
uint32_t s_hits[tap::kSlots];

QueueHandle_t s_q = nullptr;             // knocks, by their time in ms: the task writes, loop() reads
volatile float s_floor = 0, s_peak = 0, s_k = 0, s_shake = 0, s_own = 0;
volatile uint32_t s_reads = 0, s_fails = 0, s_knocks = 0;
volatile bool s_listen = false;
std::atomic<bool> s_taskOn{false};         // its stack is 3 KB of the radio's memory: the task lives only while it listens
uint32_t s_startMs = 0;

tap::Collector s_col;
tap::Learner   s_learner;
int      s_learn = -1;
uint32_t s_learnUntil = 0;
char     s_say[96] = "";
tap::Pattern s_last;                     // the last rhythm heard
int      s_lastSlot = -1;
uint32_t s_lastAt = 0;

bool rd(uint8_t reg, uint8_t *buf, size_t n) {
  return i2c_master_write_read_device(kPort, s_addr, &reg, 1, buf, n, pdMS_TO_TICKS(20)) == ESP_OK;
}
bool wr(uint8_t reg, uint8_t v) {
  const uint8_t b[2] = {reg, v};
  return i2c_master_write_to_device(kPort, s_addr, b, 2, pdMS_TO_TICKS(20)) == ESP_OK;
}

bool chipBegin() {
  if (!boardI2cReady() || !boardI2cLinesHigh()) return false;
  for (uint8_t a : {(uint8_t)0x6B, (uint8_t)0x6A}) {
    s_addr = a;
    uint8_t who = 0;
    if (rd(0x00, &who, 1) && who == 0x05) {
      if (!wr(0x02, 0x40) || !wr(0x03, 0x14) || !wr(0x06, 0x00) || !wr(0x08, 0x01)) return false;
      delay(30);
      uint8_t b[6];
      if (!rd(0x35, b, 6)) return false;
      auto mag = [&](bool swap) {
        float s = 0;
        for (int i = 0; i < 3; i++) { const int16_t v = swap ? (int16_t)(b[2 * i] << 8 | b[2 * i + 1]) : (int16_t)(b[2 * i + 1] << 8 | b[2 * i]); s += (float)v * v; }
        return sqrtf(s) / 8192.0f;
      };
      const float le = mag(false), be = mag(true);               // at rest the three axes make one g: which byte order gives it
      s_swap = fabsf(be - 1.0f) < fabsf(le - 1.0f) && fabsf(be - 1.0f) < 0.3f;
      Serial.printf("[tap] QMI8658 at 0x%02X, %.2f g at rest\n", a, s_swap ? be : le);
      return true;
    }
  }
  return false;
}

// The panel's own sound at this moment: the largest sample of the last 5 ms. The reference the detector takes out.
float ownSound() {
#if !defined(SOUND_ENABLED)
  return 0;                          // a build without the loudspeaker has nothing of its own to take out
#else
  static int16_t lr[2 * 256];
  if (!soundTap(lr, 256)) return 0;
  int m = 0;
  for (int i = 0; i < 512; i += 4) { const int v = lr[i] < 0 ? -lr[i] : lr[i]; if (v > m) m = v; }
  return (float)m;
#endif
}

void task(void *) {
  tap::Detector det;
  TickType_t wake = xTaskGetTickCount();
  uint16_t failsInRow = 0;
  bool was = false;
  for (;;) {
    if (!s_listen) break;
    if (!was) { det.reset(); was = true; }
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(5));
    uint8_t b[6];
    if (!rd(0x35, b, 6)) {
      s_fails = s_fails + 1;
      if (++failsInRow > 20) { failsInRow = 0; vTaskDelay(pdMS_TO_TICKS(2000)); wake = xTaskGetTickCount(); det.reset(); }
      continue;
    }
    failsInRow = 0;
    s_reads = s_reads + 1;
    int16_t v[3];
    for (int i = 0; i < 3; i++) v[i] = s_swap ? (int16_t)(b[2 * i] << 8 | b[2 * i + 1]) : (int16_t)(b[2 * i + 1] << 8 | b[2 * i]);
    const uint32_t now = millis();
    if (det.feed(now, v[0], v[1], v[2], kThr[s_sens - 1], ownSound())) {
      s_knocks = s_knocks + 1;
      xQueueSend(s_q, &now, 0);
    }
    s_floor = det.floor();
    s_k = det.coupling();
    s_shake = det.shake();
    s_own = det.ref();
    const float p = det.takePeak();
    if (p > s_peak) s_peak = p;
  }
  s_taskOn = false;
  vTaskDelete(nullptr);
}

void key(char *k, char kind, uint8_t slot) { k[0] = kind; k[1] = (char)('0' + slot); k[2] = 0; }

void save(uint8_t i) {
  Preferences p;
  if (!p.begin(kNs, false)) return;
  char k[4];
  key(k, 'r', i); p.putBytes(k, &s_slot[i], sizeof(tap::Pattern));
  key(k, 'f', i); p.putUChar(k, s_fn[i]);
  key(k, 'a', i); p.putUChar(k, s_page[i]);
  key(k, 'n', i); p.putString(k, s_pageName[i]);
  p.end();
}

void say(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(s_say, sizeof s_say, fmt, ap);
  va_end(ap);
  Serial.printf("[tap] %s\n", s_say);
}

void describe(const tap::Pattern &p, char *out, size_t n) {
  int at = snprintf(out, n, "%u", (unsigned)p.n);
  for (uint8_t g = 0; g + 1 < p.n && at < (int)n - 8; g++) at += snprintf(out + at, n - at, "%s%u", g ? " " : ": ", (unsigned)p.gap[g]);
}

void fire(uint8_t i) {
  s_hits[i]++;
  uint8_t page = s_page[i];
  if (s_fn[i] == ir::kFnPage && s_pageName[i][0]) {                // the page by its name: numbers move
    const uint8_t count = panelPageCount();
    for (uint8_t pg = 0; pg < count; pg++) { const char *nm = panelPageName(pg); if (nm && !strcmp(nm, s_pageName[i])) { page = pg; break; } }
  }
  irSimulateFn(s_fn[i], page, 0);
}

}  // namespace

void tapBegin() {
  for (uint8_t i = 0; i < tap::kSlots; i++) { s_fn[i] = ir::kFnNone; s_page[i] = 0; s_pageName[i][0] = 0; s_hits[i] = 0; }
  Preferences p;
  if (p.begin(kNs, true)) {
    s_on = p.getBool("on", false);
    s_sens = p.getUChar("sens", 3);
    if (s_sens < 1 || s_sens > 5) s_sens = 3;
    char k[4];
    for (uint8_t i = 0; i < tap::kSlots; i++) {
      key(k, 'r', i);
      if (p.isKey(k) && p.getBytesLength(k) == sizeof(tap::Pattern)) p.getBytes(k, &s_slot[i], sizeof(tap::Pattern));
      if (s_slot[i].n > tap::kMaxTaps) s_slot[i] = tap::Pattern();
      key(k, 'f', i); s_fn[i] = p.getUChar(k, ir::kFnNone);
      if (s_fn[i] >= ir::kFnCount) s_fn[i] = ir::kFnNone;
      key(k, 'a', i); s_page[i] = p.getUChar(k, 0);
      key(k, 'n', i); if (p.isKey(k)) p.getString(k, s_pageName[i], sizeof s_pageName[i]);
    }
    p.end();
  }
  s_chip = chipBegin();
  if (!s_chip) { Serial.println("[tap] no QMI8658 answers: knocks are off"); return; }
  s_q = xQueueCreate(16, sizeof(uint32_t));
  s_listen = s_on;      // tapLoop() starts the task
}

void tapLoop() {
  if (!s_chip) return;
  const uint32_t now = millis();
  if (s_learn >= 0 && (int32_t)(now - s_learnUntil) > 0) { s_learn = -1; s_learner.start(); say("teaching stopped: no knocks for 20 seconds"); }
  s_listen = s_on || s_learn >= 0;
  if (s_listen && !s_taskOn.load() && (!s_startMs || now - s_startMs > 3000)) {
    s_startMs = now | 1;
    s_taskOn = true;
    if (xTaskCreatePinnedToCore(task, "tap", 3072, nullptr, 2, nullptr, 0) != pdPASS) { s_taskOn = false; Serial.println("[tap] no memory for the task"); }
  }
  uint32_t at;
  while (xQueueReceive(s_q, &at, 0) == pdTRUE) { s_col.hit(at); if (s_learn >= 0) s_learnUntil = now + 20000; }
  tap::Pattern p;
  const uint32_t end = s_learn >= 0 ? tap::kGapMax + 100u : tap::endPause(s_slot);
  if (!s_col.take(now, end, &p)) return;
  s_last = p; s_lastAt = now ? now : 1; s_lastSlot = -1;
  if (s_learn >= 0) {
    tap::Pattern others[tap::kSlots], out;
    for (uint8_t i = 0; i < tap::kSlots; i++) others[i] = i == s_learn ? tap::Pattern() : s_slot[i];
    int like = -1;
    switch (s_learner.add(p, others, tap::kSlots, &out, &like)) {
      case tap::kLearnMore: say("heard %u of %u: knock the same again", (unsigned)s_learner.got(), (unsigned)tap::kRepeats); break;
      case tap::kLearnDiffers: say("that was another rhythm: knock as the first time (%u of %u)", (unsigned)s_learner.got(), (unsigned)tap::kRepeats); break;
      case tap::kLearnBad: say("too many knocks: eight at most"); break;
      case tap::kLearnTaken: say("too close to command %d: teach another rhythm", like + 1); break;
      case tap::kLearnDone: {
        const uint8_t i = (uint8_t)s_learn;
        s_slot[i] = out; save(i); s_learn = -1;
        char d[48]; describe(out, d, sizeof d);
        say("command %u taught: %s", (unsigned)(i + 1), d);
        break;
      }
    }
    return;
  }
  const int m = tap::match(p, s_slot);
  s_lastSlot = m;
  if (m >= 0 && s_on) fire((uint8_t)m);
}

bool tapSet(int on, int sens) {
  if (sens > 5 || sens == 0) return false;
  Preferences p;
  if (!p.begin(kNs, false)) return false;
  if (on >= 0) { s_on = on != 0; p.putBool("on", s_on); }
  if (sens > 0) { s_sens = (uint8_t)sens; p.putUChar("sens", s_sens); }
  p.end();
  return true;
}
bool tapLearn(uint8_t slot) {
  if (slot >= tap::kSlots || !s_chip) return false;
  s_learn = slot; s_learner.start(); s_col.reset(); s_learnUntil = millis() + 20000;
  say("command %u: knock its rhythm, %u times, with a pause between", (unsigned)(slot + 1), (unsigned)tap::kRepeats);
  return true;
}
void tapCancel() { if (s_learn >= 0) { s_learn = -1; s_learner.start(); say("teaching stopped"); } }
bool tapClear(int slot) {
  if (slot >= (int)tap::kSlots) return false;
  for (uint8_t i = 0; i < tap::kSlots; i++) if (slot < 0 || slot == i) { s_slot[i] = tap::Pattern(); save(i); }
  return true;
}
bool tapSetFn(uint8_t slot, uint8_t fn, uint8_t page) {
  if (slot >= tap::kSlots || fn >= ir::kFnCount) return false;
  s_fn[slot] = fn; s_page[slot] = fn == ir::kFnPage ? page : 0;
  const char *nm = fn == ir::kFnPage && page < panelPageCount() ? panelPageName(page) : "";
  strlcpy(s_pageName[slot], nm ? nm : "", sizeof s_pageName[slot]);
  save(slot);
  return true;
}
bool tapRun(uint8_t slot) {
  if (slot >= tap::kSlots) return false;
  fire(slot);
  return true;
}

void tapJson(JsonObject out) {
  out["chip"] = s_chip;
  out["on"] = s_on;
  out["sens"] = s_sens;
  out["floor"] = (int)s_floor;
  out["peak"] = (int)s_peak; s_peak = 0;                  // the largest jump since last asked: what a knock reaches
  out["need"] = (int)kThr[s_sens - 1];
  out["music"] = serialized(String(s_k, 3));     // how much of the panel's own sound reaches the chip
  out["shake"] = (int)s_shake;                    // the case trembles this much now, music and all
  out["own"] = (int)s_own;                        // the panel's own sound now, 0..32767
  out["listening"] = (bool)s_listen;
  out["reads"] = s_reads; out["fails"] = s_fails; out["knocks"] = s_knocks;
  if (s_learn >= 0) { out["learning"] = s_learn + 1; out["heard"] = s_learner.got(); out["of"] = tap::kRepeats; }
  out["say"] = (const char *)s_say;
  if (s_lastAt) {
    char d[48]; describe(s_last, d, sizeof d);
    out["last"] = d;
    out["lastAgeMs"] = millis() - s_lastAt;
    if (s_lastSlot >= 0) out["lastCmd"] = s_lastSlot + 1;
  }
  JsonArray arr = out["commands"].to<JsonArray>();
  for (uint8_t i = 0; i < tap::kSlots; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["n"] = i + 1;
    o["taught"] = s_slot[i].n > 0;
    if (s_slot[i].n) { char d[48]; describe(s_slot[i], d, sizeof d); o["rhythm"] = d; o["taps"] = s_slot[i].n; JsonArray g = o["gaps"].to<JsonArray>(); for (uint8_t k = 0; k + 1 < s_slot[i].n; k++) g.add(s_slot[i].gap[k]); }
    o["fn"] = ir::fnInfo(s_fn[i]).name;
    if (s_fn[i] == ir::kFnPage) { o["page"] = s_page[i]; o["pageName"] = (const char *)s_pageName[i]; }
    o["hits"] = s_hits[i];
  }
  JsonArray fns = out["functions"].to<JsonArray>();
  for (uint8_t f = 0; f < ir::kFnCount; f++) {
    if (!irActionBuilt(f) || f == ir::kFnLong) continue;
    JsonObject o = fns.add<JsonObject>();
    o["name"] = ir::fnInfo(f).name; o["label"] = ir::fnInfo(f).label; o["group"] = ir::fnInfo(f).group;
  }
}

#endif  // TAP_ENABLED
