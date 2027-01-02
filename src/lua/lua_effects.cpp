// ============================================================
// lua_effects.cpp - the Lua effects on the panel: a task, a canvas, a blit
// ============================================================
// Threading (the reasoning is in src/lua/README.md):
//
//   core 0, task "luafx"  owns the LuaFx and the canvas. Opens the selected
//                         effect, calls draw() at up to the effect's FPS,
//                         copies each finished canvas into a spare buffer and
//                         swaps it into "ready" under a spinlock.
//   core 1, loop()        luaEffectsSelect() says which effect is wanted;
//                         luaEffectsRender() swaps "ready" into "front" under
//                         the same spinlock and blits front to the panel.
//
// Four PSRAM buffers of 128x64x3: work (px draws here, and it persists between
// frames as luasim's does), spare and ready (task side), front (render side).
// The spinlock only ever guards pointer swaps and a short error string.
//
// Every selection gets a new number, and frames and errors carry the number
// they were made under. Leaving a page and coming straight back is therefore
// a fresh start - a failed effect is retried - and a frame or an error from an
// earlier visit can never be shown for the current one.
//
// The task's stack is internal RAM, not PSRAM: arduino-esp32 2.0.17 builds
// FreeRTOS without CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY, and its
// xTaskCreateStaticPinnedToCore asserts that a stack passes the same
// internal-memory check as a TCB (checked in the shipped libfreertos.a).
// ============================================================

// The script table is compiled only where this is defined, and the generated
// header is #pragma once, so it has to come before the first include.
#define LUA_EFFECTS_TABLE

#if defined(TRANSIT_ENABLED)
#include <new>
#include "../transit/tr_lua.h"
#endif
#include "lua_effects_page.h"

#if defined(LUA_EFFECTS_ENABLED)

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <sys/time.h>
#include <math.h>
#include <string.h>
#include <time.h>
#include <atomic>
#include <new>

#include "../control/clock_style.h"   // ctrlToast
#include "../display/display.h"
#include "../fonts/picopixel_fb.h"
#include "lua_fx.h"
#include "lua_px.h"
#include "px_dither.h"
#include "../debug/dbg_log.h"
#include "../config/config.h"             // settings.weather*
#include "../weather/weather.h"           // px.weather
#if defined(WORLDCLOCK_ENABLED)
#include "../worldclock/worldclock.h"     // px.city
#endif
#if defined(LUA_STORE_ENABLED)
#include "lua_store.h"
#include "../holiday/holiday.h"
#endif

static void fillWorld(LuaPxCanvas &c);   // px.weather, px.city: below, by luaEffectsRender

namespace {

// 12 KB: the effects are compiled in, not uploaded, so the parser never sees a
// hostile nesting depth. On the panel (2026-09-14) the six effects left at
// least 11 612 B of the previous 16 KB free across every 30 s report - at most
// 4.8 KB used, football and snooker included - so 12 KB keeps over 7 KB spare
// and gives 4 KB back to the internal heap, which is this board's scarce one.
// The task logs its high-water mark; a new effect that eats into the margin
// shows there. The bench ran nslua on 32 KB; scripts arriving at run time would
// need that back, and the internal heap would have to be measured for it.
// 8 KB since 2026-12-27: with uploads, their trials and the biggest scripts it had used 4.0 KB at the most, twin and panel.
const uint32_t    kStackBytes = 8 * 1024;
const BaseType_t  kCore       = 0;      // Wi-Fi's core; loop() and the DMA refresh stay on 1
const UBaseType_t kPriority   = 1;      // as the bench's task and loopTask
const uint32_t    kIdleMs     = 1500;   // no render for this long: nobody is looking, stop drawing
const uint32_t    kReportMs   = 30000;  // serial report period while an effect runs
const uint8_t     kOverrunsAllowed = 3; // draws past the time budget in a row before the effect stops

// A selection as one word, so the task can never read a new number with an
// old index: (sequence << 8) | (index + 1). Index 0 in the low byte is "none".
inline uint32_t selWord(uint32_t seq, int16_t index) { return (seq << 8) | (uint32_t)(index + 1); }
inline int16_t  selIndex(uint32_t word)              { return (int16_t)(word & 0xFF) - 1; }

TaskHandle_t s_task = nullptr;
uint8_t     *s_work = nullptr, *s_spare = nullptr, *s_ready = nullptr, *s_front = nullptr;
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

// Guarded by s_mux.
bool     s_fresh     = false;  // ready holds a frame render has not taken yet
uint32_t s_readyWord = 0;      // the selection that drew ready
uint32_t s_errorWord = 0;      // the selection that failed; 0 = none
char     s_error[96] = {0};

// Written by one side, read by the other; single words, so no lock.
volatile uint32_t s_wantWord   = 0;     // loop -> task
volatile uint32_t s_demandMs   = 0;     // render -> task
volatile uint8_t  s_fps        = LUA_FX_DEFAULT_FPS;   // task -> render
volatile uint16_t s_frameGapMs = 0;     // task -> render: last frame-to-frame time

// loop() only.
int16_t  s_selected    = -1;
uint32_t s_seq         = 0;
int16_t  s_showRequest = -1;
uint32_t s_frontWord   = 0;
bool     s_keepFront   = false;   // one script in memory follows another: the last frame stays till the next comes

// One reading of the clock for px.t() and px.now() together, so a clock script
// never sees the minute turn in one a frame before the phase wraps in the other.
void fillClock(LuaPxClock &c, double period) {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  const time_t t = tv.tv_sec;
  struct tm lt, ut;
  localtime_r(&t, &lt);
  gmtime_r(&t, &ut);
  // Aligned to the epoch, so with the default 60 s the phase is the second hand:
  // tetris_clock and snake_clock finish assembling the next time as it arrives.
  double phase = (fmod((double)tv.tv_sec, period) + tv.tv_usec / 1e6) / period;
  if (phase >= 1.0) phase -= 1.0;
  // lua_Number is a float here: anything closer to 1 than this rounds up to 1.0.
  if (phase > 0.99999994) phase = 0.99999994;
  c.phase = phase;
  c.hour = lt.tm_hour;
  c.min  = lt.tm_min;
  c.sec  = lt.tm_sec;
  c.yday = lt.tm_yday;
  c.year = lt.tm_year + 1900;
  int days = lt.tm_yday - ut.tm_yday;
  if (lt.tm_year != ut.tm_year) days = lt.tm_year > ut.tm_year ? 1 : -1;
  c.utcMinutes = days * 1440 + (lt.tm_hour - ut.tm_hour) * 60 + (lt.tm_min - ut.tm_min);
}

bool luaEffectsHasError(uint32_t word) {
  portENTER_CRITICAL(&s_mux);
  const bool has = (s_errorWord == word) && s_error[0];
  portEXIT_CRITICAL(&s_mux);
  return has;
}

void publishError(uint32_t word, const char *msg) {
  // The first line only: the traceback goes to serial, not onto 128 pixels.
  char line[sizeof(s_error)];
  size_t n = 0;
  while (msg[n] && msg[n] != '\n' && n < sizeof(line) - 1) { line[n] = msg[n]; n++; }
  line[n] = 0;
  portENTER_CRITICAL(&s_mux);
  memcpy(s_error, line, n + 1);
  s_errorWord = word;
  portEXIT_CRITICAL(&s_mux);
}

LuaFx       s_fx;       // task only
LuaPxCanvas s_canvas;   // task only
// Clicks for px.button: counted on loop() (luaEffectsClick), read by the task
// into s_canvas before each draw.
std::atomic<uint32_t> s_clicks{0};
// The clicks an effect starts from, taken when it is chosen (luaEffectsSelect,
// luaEffectsReload) rather than when its task gets round to opening it: a click
// in between was counted into the effect's starting point and never seen - the
// simulation session measured 0 of 4 clicks sent right after a page change
// arriving, 4 of 4 from 50 ms on. And how many times an effect has been chosen,
// so the twin's sync can tell a reopening from a click (/api/panel now.fx).
std::atomic<uint32_t> s_clicksBase{0};
std::atomic<uint32_t> s_run{0};
// The knob inside a page (px.knob): stop << 16 | turns; what the running script asks for, told by the task.
std::atomic<uint32_t> s_knob{0}, s_knobMs{0};
std::atomic<uint8_t>  s_knobStops{0};

// An effect is either compiled into the image or uploaded to LittleFS, and
// everything here addresses the two as one list: the built-in ones first, in
// the order the generator put them, then whatever was uploaded.
void effectId(int16_t i, char *out, size_t cap) {
  if (cap == 0) return;
  out[0] = '\0';
  if (i < 0 || i == LUA_FX_RAM) { strncpy(out, i < 0 ? "?" : "answer", cap - 1); out[cap - 1] = '\0'; return; }
  if (i < (int16_t)LUA_EFFECT_COUNT) {
    strncpy(out, kLuaEffectScripts[i].id, cap - 1);
    out[cap - 1] = '\0';
    return;
  }
#if defined(LUA_STORE_ENABLED)
  if (!luaStoreStem((uint8_t)(i - LUA_EFFECT_COUNT), out, cap)) {
    strncpy(out, "?", cap - 1);
    out[cap - 1] = '\0';
  }
#else
  strncpy(out, "?", cap - 1);
  out[cap - 1] = '\0';
#endif
}

#if defined(LUA_STORE_ENABLED)
// The source of an uploaded script, held in PSRAM while its effect is open and
// released when it closes. Only the task touches it.
char *s_userSrc = nullptr;
// The script shown from memory (LUA_FX_RAM). loop() replaces it, the task copies
// it when it opens; the mutex keeps the text alive for the length of the copy.
char             *s_ramSrc = nullptr;
size_t            s_ramLen = 0;
SemaphoreHandle_t s_ramMx  = nullptr;

char             *s_input = nullptr;       // INPUT of the script in memory; under s_ramMx
std::atomic<uint32_t> s_inputSeq{0};

char *ramCopy(size_t *len) {
  if (!s_ramMx) return nullptr;
  xSemaphoreTake(s_ramMx, portMAX_DELAY);
  char *c = s_ramSrc ? (char *)heap_caps_malloc(s_ramLen + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : nullptr;
  if (c) { memcpy(c, s_ramSrc, s_ramLen + 1); *len = s_ramLen; }
  xSemaphoreGive(s_ramMx);
  return c;
}

void releaseUser() {
  if (s_userSrc) { luaStoreRelease(s_userSrc); s_userSrc = nullptr; }
}
#endif

// ── the trial run of an upload (luaStoreSetTrial) ─────────────────────────
// loop() asks, the effect task runs it - the only task that may touch s_fx -
// and loop() waits. The task takes its own copy of the text, so a loop() that
// gives up waiting can free its buffer while the task is still compiling.
const uint8_t  kTrialFrames  = 4;
const uint8_t  kSweepFrames  = 8;      // luaEffectsTry: spread over the whole PERIOD
const uint8_t  kTrialOverMax = 1;      // frames over the budget a trial forgives (Wi-Fi shares the core)
const uint32_t kTrialWaitMs  = 15000;  // load deadline 3 s + 4 frames x 0.5 s, with room
#if defined(TRANSIT_ENABLED)
// ── the script between two screens ──
struct Between {
  LuaFx fx; LuaPxCanvas canvas; TransitStage stage;
  uint8_t pic[3][LUA_PX_BYTES];          // drawn into, ready, shown
  uint8_t work, ready, shown; bool fresh, any;     // under s_mux
  char name[32]; char err[160]; char mood[16];
  char *src; size_t len; const uint8_t *a; uint32_t seed;
  const uint8_t *volatile b; volatile uint32_t startMs, ms;
  volatile uint32_t asked;               // loop: a new one, or 0 none; the task answers with done
  volatile uint32_t done; volatile int8_t state;
  float climax, seconds; bool silent;
};
Between *s_tr = nullptr;                  // PSRAM, 260 KB
const LuaFxLimits kBetweenLimits = {20000000u, 2000000u, 1500u, 300u, 2u * 1024u * 1024u};
// true: a transition is being drawn, and the screen under it has to stand back.
bool betweenStep() {
  Between *t = s_tr;
  if (!t) return false;
  const uint32_t asked = t->asked;
  if (asked != t->done) {
    t->fx.close();
    portENTER_CRITICAL(&s_mux); t->fresh = t->any = false; portEXIT_CRITICAL(&s_mux);
    char *src = nullptr; size_t len = 0;
    portENTER_CRITICAL(&s_mux); src = t->src; len = t->len; t->src = nullptr; portEXIT_CRITICAL(&s_mux);
    int8_t state = 0;
    if (src) {
      transitStageReset(&t->stage, t->seed);
      t->stage.a = t->a; t->stage.b = t->a;
      t->canvas = LuaPxCanvas(); t->canvas.rgb = t->pic[t->work]; t->canvas.transit = &t->stage;
      memcpy(t->canvas.rgb, t->a, LUA_PX_BYTES);
      fillClock(t->canvas.clock, 60.0); t->canvas.clock.phase = 0;
      const int64_t t0 = esp_timer_get_time();
      if (t->fx.open(t->name, src, len, &t->canvas, kBetweenLimits)) {
        state = 2; double n = 0;
        if (!t->fx.globalWord("MOOD", t->mood, sizeof t->mood)) t->mood[0] = 0;
        t->climax = t->fx.globalNumber("CLIMAX", &n) ? (float)n : -1;
        t->silent = t->fx.globalNumber("SILENT", &n) && n;
        t->seconds = (float)t->fx.periodSeconds();
      } else { state = -1; snprintf(t->err, sizeof t->err, "%s", t->fx.error()); dbgLogf("[transit] %s: %s\n", t->name, t->err); }
      heap_caps_free(src);
      if (state == 2 && esp_timer_get_time() - t0 > 150000) dbgLogf("[transit] %s opened in %u ms\n", t->name, (unsigned)((esp_timer_get_time() - t0) / 1000));
    }
    if (t->asked == asked) t->state = state;
    t->done = asked;
  }
  if (t->state != 2 || !t->ms) return false;
  const float at = (float)(millis() - t->startMs) / t->ms;
  if (at >= 1) return false;
  t->stage.b = t->b;
  t->canvas.clock.phase = at < .001f ? .001f : at;
  static uint8_t late = 0;                 // one frame Wi-Fi stole the time of is passed over, as a screen's is
  if (!t->fx.draw()) {
    if (strstr(t->fx.error(), "over the time budget") && ++late < 4) return true;
    late = 0; snprintf(t->err, sizeof t->err, "%s", t->fx.error()); dbgLogf("[transit] %s: %s\n", t->name, t->err); t->fx.close(); t->state = -1; return false;
  }
  late = 0;
  portENTER_CRITICAL(&s_mux);
  const uint8_t w = t->work; t->work = t->ready; t->ready = w; t->fresh = t->any = true;
  portEXIT_CRITICAL(&s_mux);
  memcpy(t->pic[t->work], t->pic[w], LUA_PX_BYTES);          // a script draws over what it drew, as a screen does
  t->canvas.rgb = t->pic[t->work];
  return true;
}
#endif

struct Trial {
#if defined(TRANSIT_ENABLED)
  const uint8_t *a = nullptr, *b = nullptr;     // a script between two screens is tried between these
#endif
  char    *src = nullptr;
  size_t   len = 0;
  bool     ok = false;
  bool     abandoned = false;
  uint32_t openMs = 0;
  uint16_t ms[kSweepFrames] = {};
  bool     sweep = false;               // frames all along the PERIOD, not four in a row
  uint16_t lit = 0;                     // the most pixels lit in a frame
  uint8_t  n = 0;
  char     err[160] = "";
};
Trial             s_trial;
volatile uint8_t  s_trialState = 0;   // 0 idle, 1 asked, 2 running, 3 done
char              s_trialReport[96] = "";

void runTrial() {
  s_trialState = 2;
  if (s_fx.isOpen()) s_fx.close();
#if defined(LUA_STORE_ENABLED)
  releaseUser();
#endif
  Trial &t = s_trial;
  memset(s_work, 0, LUA_PX_BYTES);
  fillClock(s_canvas.clock, 60.0);
  s_canvas.clicks = s_clicks.load(std::memory_order_relaxed);
  fillWorld(s_canvas);
  int64_t t0 = esp_timer_get_time();
#if defined(TRANSIT_ENABLED)
  if (t.a && s_tr) {                       // the stage is the one the real thing uses: whatever ran there is over
    s_tr->fx.close(); s_tr->state = 0;
    transitStageReset(&s_tr->stage, 7); s_tr->stage.a = t.a; s_tr->stage.b = t.b;
    s_canvas.transit = &s_tr->stage; memcpy(s_work, t.a, LUA_PX_BYTES);
  }
#endif
  bool ok = s_fx.open("upload", t.src, t.len, &s_canvas, kLuaFxPanelLimits);
  t.openMs = (uint32_t)((esp_timer_get_time() - t0) / 1000);
  heap_caps_free(t.src);   // compiled into the state; the text is finished with
  t.src = nullptr;
  if (!ok) {
    snprintf(t.err, sizeof(t.err), "it does not load on the panel: %s", s_fx.error());
  } else {
    uint8_t over = 0;
    const uint8_t frames = t.sweep ? kSweepFrames : kTrialFrames;
    for (uint8_t k = 0; k < frames && ok; k++) {
      fillClock(s_canvas.clock, s_fx.periodSeconds());
      if (t.sweep) s_canvas.clock.phase = (float)(s_canvas.transit ? k + .5f : k) / (float)frames;
      s_canvas.clicks = s_clicks.load(std::memory_order_relaxed);
      fillWorld(s_canvas);
      t0 = esp_timer_get_time();
      const bool drew = s_fx.draw();
      const uint32_t ms = (uint32_t)((esp_timer_get_time() - t0) / 1000);
      t.ms[t.n++] = (uint16_t)(ms > 65535 ? 65535 : ms);
      uint16_t lit = 0;
      for (size_t p = 0; p < LUA_PX_BYTES; p += 3) lit += (s_work[p] | s_work[p + 1] | s_work[p + 2]) != 0;
      if (lit > t.lit) t.lit = lit;
      if (!drew) {
        if (strstr(s_fx.error(), "over the time budget")) { over++; }
        else {
          snprintf(t.err, sizeof(t.err), "frame %u fails on the panel: %s", (unsigned)k + 1, s_fx.error());
          ok = false;
        }
      }
      vTaskDelay(1);   // IDLE0 and Wi-Fi get their tick between frames
    }
    if (ok && over > kTrialOverMax) {
      snprintf(t.err, sizeof(t.err),
               "too slow for the panel: %u of %u frames over the %u ms a frame may take "
               "(%u %u %u %u ms). Draw less per frame", (unsigned)over, (unsigned)frames,
               (unsigned)kLuaFxPanelLimits.drawMs, t.ms[0], t.ms[1], t.ms[2], t.ms[3]);
      ok = false;
    }
    s_fx.close();
  }
#if defined(TRANSIT_ENABLED)
  s_canvas.transit = nullptr;
  s_canvas.rgb = s_work;
#endif
  t.ok = ok;
  dbgLogf("[luafx] trial of an upload: %s, load %u ms, frames %u %u %u %u ms%s%s\n",
          ok ? "passed" : "REFUSED", (unsigned)t.openMs, t.ms[0], t.ms[1], t.ms[2], t.ms[3],
          ok ? "" : ": ", ok ? "" : t.err);
  s_trialState = t.abandoned ? 0 : 3;
}

// ── a film: a script's whole PERIOD drawn ahead, for a screen that must not stutter ──
// The agent's crystal ball turns while the same core verifies certificates and
// tries scenes: drawn live it stopped, or did not open at all within its 3 s.
// Recorded, a frame is a copy the render makes on the other core. The frames are
// drawn in this task's spare time after the start, 24 KB of PSRAM each.
struct Film {
  const char *src = nullptr; size_t len = 0;   // flash
  uint8_t   **frame = nullptr;
  uint16_t    n = 0;
  uint8_t     fps = 0;
  int         at = 0;                           // the next frame; it starts below 0, for what has to settle first
  bool        given_up = false;
};
Film              s_film;
LuaFx            *s_filmFx = nullptr;           // effect task only; in PSRAM
LuaPxCanvas       s_filmCanvas;
volatile bool     s_filmAsked = false, s_filmDone = false, s_filmOn = false;
uint32_t          s_filmFromMs = 0;             // loop() only, these too:
uint32_t          s_filmShown = 0, s_filmLastMs = 0, s_filmGapMs = 0, s_filmSaved = 0;
TaskHandle_t      s_filmTask = nullptr;

std::atomic<bool> s_drawing{false};              // loop() is between its first pixel and its flip

void filmDraw() {
  const uint32_t now = millis();
  if (s_filmShown && now - s_filmLastMs > s_filmGapMs) s_filmGapMs = now - s_filmLastMs;
  s_filmShown++;
  s_filmLastMs = now;
  luaPxBlit(s_film.frame[(now - s_filmFromMs) * s_film.fps / 1000 % s_film.n], display);
}

// loop() draws the film, with the toasts and corners over it. But a request it answers while
// the TLS handshake is on can hold it for a second, and the ball would stop: then this draws. It
// is above loop() on the same core, so loop() stands still while it does, and it never cuts into
// a frame of loop()'s: s_drawing. The next frame of loop()'s is whole again.
void filmStandIn(void *) {
  for (;;) {
    if (!s_filmOn) { ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000)); continue; }
    if (s_selected == LUA_FX_RAM && s_filmShown && !s_drawing.load() && millis() - s_filmLastMs >= 70 && !isDisplayForcedOff()) {
      filmDraw();
      display.display();
      s_filmSaved++;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// One frame, if it is time. true while there is more to draw.
bool filmStep(uint32_t gapMs) {
  static uint32_t last = 0;
  Film &f = s_film;
  if (!s_filmAsked || s_filmDone || f.given_up) return false;
  if (millis() - last < gapMs) return true;
  if (!s_filmFx) {
    void *p = heap_caps_malloc(sizeof(LuaFx), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) { f.given_up = true; return false; }
    s_filmFx = new (p) LuaFx();
  }
  if (!s_filmFx->isOpen()) {
    if (!s_filmCanvas.rgb) s_filmCanvas.rgb = (uint8_t *)heap_caps_malloc(LUA_PX_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!f.frame) f.frame = (uint8_t **)heap_caps_calloc(f.n, sizeof(uint8_t *), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_filmCanvas.rgb || !f.frame) { f.given_up = true; return false; }
    memset(s_filmCanvas.rgb, 0, LUA_PX_BYTES);
    fillClock(s_filmCanvas.clock, 60.0);
    if (!s_filmFx->open("film", f.src, f.len, &s_filmCanvas, kLuaFxPanelLimits)) {
      dbgLogf("[luafx] film: %s\n", s_filmFx->error());
      static uint8_t tries = 0;
      if (++tries >= 5) f.given_up = true;
      last = millis() + 5000;                    // the core was busy: later
      return true;
    }
    f.at = -(int)f.n / 4;
  }
  s_filmCanvas.clock.phase = (double)((f.at + f.n) % f.n) / f.n;
  if (!s_filmFx->draw()) { last = millis(); return true; }   // over its time: the same frame again
  if (f.at >= 0) {
    if (!f.frame[f.at]) f.frame[f.at] = (uint8_t *)heap_caps_malloc(LUA_PX_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!f.frame[f.at]) { s_filmFx->close(); f.given_up = true; return false; }
    memcpy(f.frame[f.at], s_filmCanvas.rgb, LUA_PX_BYTES);
  }
  last = millis();
  if (++f.at < f.n) return true;
  s_filmFx->close();
  heap_caps_free(s_filmCanvas.rgb);
  s_filmCanvas.rgb = nullptr;
  s_filmDone = true;
  dbgLogf("[luafx] film: %u frames ready %u s after the start, psram free %u\n", (unsigned)f.n, (unsigned)(millis() / 1000),
          (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
  return false;
}

void effectTask(void *) {
  s_canvas.rgb = s_work;
  char       id[LUA_EFFECT_NAME_CAP] = "?";
  uint32_t   runningWord = 0;
  uint32_t   inputSeen = 0;             // the s_inputSeq this script has been given
  uint32_t   openedMs = 0;              // LUA_FX_RAM only: its px.t() starts at 0 when it opens
  int16_t    running = -1;
  bool       failed = false;
  TickType_t lastWake = xTaskGetTickCount();
  // Serial report while an effect runs: the numbers to read off the panel.
  uint32_t reportAt = 0, frames = 0, drawMaxUs = 0, instrMax = 0, lastPublishMs = 0;
  uint8_t  overruns = 0;
  uint64_t drawSumUs = 0;
  uint32_t drawLastMs = 0;

  for (;;) {
    if (s_trialState == 1) {
      runTrial();
      runningWord = 0;          // whatever was on screen opens again, from its start
      running = -1;
      lastWake = xTaskGetTickCount();
      continue;
    }
#if defined(TRANSIT_ENABLED)
    {
      static uint32_t underMs = 0, underTook = 0;
      if (betweenStep()) {
        // The screen under it moves on meanwhile, if its frames are light; and it opens first of all, or there is nothing to turn into.
        const bool stand = s_wantWord == runningWord && (running < 0 || failed || underTook > 40 || millis() - underMs < 170);
        if (stand) { vTaskDelay(1); lastWake = xTaskGetTickCount(); continue; }
        underMs = millis();
      }
      if (lastPublishMs && !failed) underTook = drawLastMs;
    }
#endif
    const bool filming = filmStep(running >= 0 && !failed ? 400 : 0);
    const uint32_t asked = s_wantWord;
    const uint32_t want = s_filmOn && selIndex(asked) == LUA_FX_RAM ? 0 : asked;   // a film needs nobody to draw it
    if (want != runningWord) {
      if (s_fx.isOpen()) {
        s_fx.close();
        dbgLogf("[luafx] closed %s, heap back to %u B, psram free %u\n",
                      id, (unsigned)s_fx.heapBytes(),
                      (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
      }
#if defined(LUA_STORE_ENABLED)
      releaseUser();
#endif
      runningWord = want;
      running = selIndex(want);
      failed = false;
      overruns = 0;
      if (running >= 0) {
        effectId(running, id, sizeof(id));
        const char *src = nullptr;
        size_t      srcLen = 0;
        if (running < (int16_t)LUA_EFFECT_COUNT) {
          src = kLuaEffectScripts[running].src;
          srcLen = kLuaEffectScripts[running].len;
        }
#if defined(LUA_STORE_ENABLED)
        else {
          // Read it now rather than at boot: a slot may be empty, the file may
          // have been replaced since, and 24 KB of PSRAM is not worth holding
          // for an effect nobody is looking at.
          s_userSrc = running == LUA_FX_RAM ? ramCopy(&srcLen)
                                            : luaStoreRead((uint8_t)(running - LUA_EFFECT_COUNT), &srcLen);
          src = s_userSrc;
          // Checked again on the way out of storage, not only on the way in.
          // luaStoreFinish validates an upload, but a file can reach /lua
          // without passing through it - a filesystem image, a firmware rolled
          // back to a build with a different limit - and the parser must never
          // see one that has not been measured.
          if (src) {
            // static, not a local: this frame is the bottom of the deepest
            // stack in the firmware, and 160 bytes of it is 160 bytes the Lua
            // parser does not get. Only this task runs here.
            static char why[160];
            if (!luaStoreValidate(src, srcLen, why, sizeof(why))) {
              dbgLogf("[luafx] %s refused: %s\n", id, why);
              publishError(runningWord, why);
              releaseUser();
              src = nullptr;
            }
          }
        }
#endif
        memset(s_work, 0, LUA_PX_BYTES);      // luasim starts every run on black
        fillClock(s_canvas.clock, 60.0);      // for a script that reads px.now() at load
        s_canvas.clicks = s_clicksBase.load(std::memory_order_acquire);   // from when it was chosen
        s_canvas.knobStops = 0; s_canvas.knob = s_knob.load();
        fillWorld(s_canvas);
        const int64_t t0 = esp_timer_get_time();
        const bool ok = src && s_fx.open(id, src, srcLen, &s_canvas, kLuaFxPanelLimits);
        if (!src) {
          dbgLogf("[luafx] %s: nothing to run in that slot\n", id);
          // Whatever is in s_fx.error() belongs to the previous effect: open()
          // was short-circuited and never cleared it. Say what is actually
          // wrong instead, and leave a refusal message already published alone.
          if (!luaEffectsHasError(runningWord)) publishError(runningWord, "nothing in that slot");
        }
        dbgLogf("[luafx] open %s: %s in %.1f ms, ~%u instr, heap %u B, fps cap %u, period %.0f s, "
                      "stack free %u B\n", id, ok ? "ok" : "FAILED",
                      (esp_timer_get_time() - t0) / 1000.0, (unsigned)s_fx.lastInstructions(),
                      (unsigned)s_fx.heapBytes(), s_fx.fps(), s_fx.periodSeconds(),
                      (unsigned)uxTaskGetStackHighWaterMark(nullptr));
        if (!ok) {
          if (src) {                       // open() ran, so the message is its own
            dbgLogf("[luafx] %s\n", s_fx.error());
            publishError(runningWord, s_fx.error());
          }
          failed = true;
#if defined(LUA_STORE_ENABLED)
          releaseUser();   // nothing will run: give the PSRAM back now
#endif
        } else {
          s_fps = s_fx.fps();
          openedMs = millis();
          inputSeen = 0;
#if defined(LUA_STORE_ENABLED)
          // The chunk is compiled and the state owns it; the text is finished
          // with. Up to 24 KB of PSRAM back for as long as the effect runs.
          releaseUser();
#endif
        }
        s_frameGapMs = 0;
        reportAt = millis() + kReportMs;
        frames = drawMaxUs = instrMax = 0;
        drawSumUs = 0;
        lastPublishMs = 0;
      }
      lastWake = xTaskGetTickCount();
    }

    if (running < 0 || failed || (millis() - s_demandMs) > kIdleMs) {
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(filming ? 10 : 100));   // luaEffectsSelect() wakes us early
      lastWake = xTaskGetTickCount();
      continue;
    }

    fillClock(s_canvas.clock, s_fx.periodSeconds());
    if (running == LUA_FX_RAM) {          // a story told once has a beginning; pages stay on the wall clock
      const uint32_t turn = (uint32_t)(s_fx.periodSeconds() * 1000);
      if (turn) s_canvas.clock.phase = (double)((millis() - openedMs) % turn) / turn;
    }
    s_canvas.clicks = s_clicks.load(std::memory_order_relaxed);
    s_knobStops = s_canvas.knobStops; s_canvas.knob = s_knob.load();
    fillWorld(s_canvas);
    if (running == LUA_FX_RAM && inputSeen != s_inputSeq.load(std::memory_order_acquire)) {
      inputSeen = s_inputSeq.load(std::memory_order_acquire);
      xSemaphoreTake(s_ramMx, portMAX_DELAY);
      if (s_input) s_fx.setGlobal("INPUT", s_input);
      xSemaphoreGive(s_ramMx);
    }
    const int64_t t0 = esp_timer_get_time();
    if (!s_fx.draw()) {
      // One frame past its time budget is dropped, not fatal: WiFi shares this
      // core and can stretch a frame that normally fits (room_radar draws in
      // ~380 ms of its 500). Only kOverrunsAllowed in a row stop the effect.
      // The state survives a failed draw: it runs under lua_pcall.
      if (strstr(s_fx.error(), "over the time budget") && ++overruns < kOverrunsAllowed) {
        dbgLogf("[luafx] %s: frame dropped (%u in a row), %s\n",
                      id, (unsigned)overruns, s_fx.error());
        vTaskDelay(1);
        lastWake = xTaskGetTickCount();
        continue;
      }
      dbgLogf("[luafx] %s stopped: %s\n", id, s_fx.error());
      publishError(runningWord, s_fx.error());
      s_fx.close();
      failed = true;
      continue;
    }
    overruns = 0;
    const uint32_t us = (uint32_t)(esp_timer_get_time() - t0);
    drawLastMs = us / 1000;
    if (s_fx.dither()) pxdi_copy(s_spare, s_work, LUA_PX_W, LUA_PX_H);
    else memcpy(s_spare, s_work, LUA_PX_BYTES);
    portENTER_CRITICAL(&s_mux);
    uint8_t *swap = s_ready;
    s_ready = s_spare;
    s_spare = swap;
    s_readyWord = runningWord;
    s_fresh = true;
    portEXIT_CRITICAL(&s_mux);

    const uint32_t nowMs = millis();
    if (lastPublishMs) {
      const uint32_t gap = nowMs - lastPublishMs;
      s_frameGapMs = (uint16_t)(gap > 65535 ? 65535 : gap);
    }
    lastPublishMs = nowMs;
    frames++;
    drawSumUs += us;
    if (us > drawMaxUs) drawMaxUs = us;
    if (s_fx.lastInstructions() > instrMax) instrMax = s_fx.lastInstructions();
    if (nowMs >= reportAt) {
      dbgLogf("[luafx] %s: %u frames in %u s (%.1f fps), draw avg %.1f max %.1f ms, "
                    "~%u instr max, heap %u B peak %u B, stack free %u B, psram free %u, "
                    "internal free %u min %u\n",
                    id, (unsigned)frames, (unsigned)(kReportMs / 1000),
                    frames * 1000.0 / kReportMs, frames ? drawSumUs / 1000.0 / frames : 0.0,
                    drawMaxUs / 1000.0, (unsigned)instrMax, (unsigned)s_fx.heapBytes(),
                    (unsigned)s_fx.heapPeak(), (unsigned)uxTaskGetStackHighWaterMark(nullptr),
                    (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                    (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                    (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
      reportAt = nowMs + kReportMs;
      frames = drawMaxUs = instrMax = 0;
      drawSumUs = 0;
    }

    // One frame per 1/FPS, and never without a tick of sleep: IDLE0 is watched
    // by the task watchdog, and Wi-Fi shares this core.
    const TickType_t period = pdMS_TO_TICKS(1000 / s_fx.fps());
#if defined(TRANSIT_ENABLED)
    if (s_tr && s_tr->state == 2 && s_tr->ms) { vTaskDelay(1); lastWake = xTaskGetTickCount(); continue; }     // no rest while one is drawn
#endif
    if (xTaskGetTickCount() - lastWake >= period) {
      vTaskDelay(1);
      lastWake = xTaskGetTickCount();
    } else {
      vTaskDelayUntil(&lastWake, period);
    }
  }
}

void messageLine(int16_t y, const char *text, uint16_t colour) {
  display.setCursor(2, y);
  display.setTextColor(colour);
  display.print(text);
}

// Title, effect name, and the error wrapped over up to four lines, in Picopixel.
void drawMessage(const char *title, const char *name, const char *detail) {
  display.fillScreen(0);
  display.setFont(&PicopixelFB);
  display.setTextWrap(false);
  display.setTextSize(1);   // sticky global state; the clocks leave it at 3 or 4
  messageLine(8, title, display.color565(255, 160, 0));
  messageLine(17, name, display.color565(255, 255, 255));
  char line[31];            // Picopixel averages about 4 px: 30 characters to a line
  int16_t y = 28;
  for (const char *p = detail; *p && y <= 52; y += 8) {
    size_t n = strnlen(p, 30);
    if (n == 30 && p[n]) {  // break at the last space, if there is one
      size_t sp = n;
      while (sp > 0 && p[sp] != ' ') sp--;
      if (sp > 0) n = sp;
    }
    while (n && p[n] && ((unsigned char)p[n] & 0xC0) == 0x80) n--;   // never half a letter
    memcpy(line, p, n);
    line[n] = 0;
    messageLine(y, line, display.color565(160, 170, 180));
    p += n;
    while (*p == ' ') p++;
  }
  display.setFont(NULL);
}

}  // namespace

// ---------------------------------------------------------------- public four
// The count is the compiled-in scripts plus whatever has been uploaded. It
// changes while the panel is running - an upload or a delete moves it - so
// nothing may cache it. The PAGE enum reserves LUA_USER_MAX slots whether or
// not they hold anything; ctrlPageVisitable() hides the empty ones.
uint8_t luaEffectCount() {
#if defined(LUA_STORE_ENABLED)
  return (uint8_t)(LUA_EFFECT_COUNT + luaStoreCount());
#else
  return LUA_EFFECT_COUNT;
#endif
}

uint8_t luaEffectSlots() {
#if defined(LUA_STORE_ENABLED)
  return (uint8_t)(LUA_EFFECT_COUNT + LUA_USER_MAX);
#else
  return LUA_EFFECT_COUNT;
#endif
}

void luaEffectName(uint8_t i, char *out, size_t cap) {
  if (!out || cap == 0) return;
  out[0] = '\0';
  if (i < LUA_EFFECT_COUNT) {
    strncpy(out, kLuaEffectScripts[i].name, cap - 1);
    out[cap - 1] = '\0';
    return;
  }
#if defined(LUA_STORE_ENABLED)
  luaStoreName((uint8_t)(i - LUA_EFFECT_COUNT), out, cap);
#endif
}

bool luaEffectUploaded(uint8_t i) {
#if defined(LUA_STORE_ENABLED)
  return i >= LUA_EFFECT_COUNT && i < luaEffectCount();
#else
  (void)i;
  return false;
#endif
}

void luaEffectShow(uint8_t i) {
  if (i < luaEffectCount()) s_showRequest = i;
}

int16_t luaEffectCurrent() { return s_selected == LUA_FX_RAM ? -1 : s_selected; }
bool luaEffectRamFailed() { return s_selected == LUA_FX_RAM && luaEffectsHasError(s_wantWord); }
bool luaEffectOnScreen() { return s_selected >= 0; }
bool luaEffectsTrying() { return s_trialState == 2; }

void luaEffectStop() { luaEffectsSelect(-1); }

// Reopen whatever is showing, even though the index has not changed.
//
// luaEffectsSelect returns early when the index is the same, which is right for
// a knob and wrong for an upload: replacing the file behind the effect that is
// on screen left the previously compiled chunk running, so a new script looked
// like the old one until you left the page and came back. The effect task keys
// its reload off the whole word, sequence AND index, so bumping the sequence is
// all it takes - the task sees `want != runningWord`, closes, and reads the
// file again.
//
// This is also the delete case. Removing a script renumbers the slots after it,
// so the index on screen can silently come to mean a different file.
void luaEffectsReload() {
  holidayRescan();
  if (s_selected < 0) return;
  s_keepFront = s_selected == LUA_FX_RAM && (s_keepFront || s_frontWord == s_wantWord);
  s_clicksBase.store(s_clicks.load(std::memory_order_relaxed), std::memory_order_release);
  s_run.fetch_add(1, std::memory_order_relaxed);
  s_seq = (s_seq + 1) & 0x00FFFFFF;
  if (s_seq == 0) s_seq = 1;
  s_wantWord = selWord(s_seq, s_selected);
  if (s_task) xTaskNotifyGive(s_task);
}

void luaEffectsClick() { s_clicks.fetch_add(1, std::memory_order_relaxed); }

uint8_t luaEffectsKnobStops() { return s_knobStops; }
bool luaEffectsKnobClick(bool entered) {
  const uint32_t w = s_knob, now = entered ? w >> 16 & 0xFF : 0, next = now >= s_knobStops ? 0 : now + 1;
  s_knob = next << 16 | (w & 0xFFFF);
  s_knobMs = millis() | 1;
  return next != 0;
}
void luaEffectsKnobTurn(int d) { const uint32_t w = s_knob; s_knob = (w & 0xFF0000) | ((w + d) & 0xFFFF); s_knobMs = millis() | 1; }
void luaEffectsKnobOut() { if (s_knob >> 16) s_knob = s_knob & 0xFFFF; }
bool luaEffectsKnobHeld() { const uint32_t t = s_knobMs; return t && millis() - t < 5000; }

void luaEffectsFx(int16_t *id, uint32_t *run, uint32_t *clicks, bool *open) {
  *id = luaEffectCurrent();
  *run = s_run.load(std::memory_order_relaxed);
  *clicks = s_clicks.load(std::memory_order_relaxed) - s_clicksBase.load(std::memory_order_relaxed);
  portENTER_CRITICAL(&s_mux);
  *open = s_selected >= 0 && s_frontWord == s_wantWord;   // its first frame has come
  portEXIT_CRITICAL(&s_mux);
}

uint32_t luaEffectsStackFreeMin() {
  // uxTaskGetStackHighWaterMark is in words on some ports and bytes on Xtensa;
  // ESP-IDF's FreeRTOS returns bytes here, which is what the boot line already
  // prints and what kStackBytes is measured in.
  return s_task ? (uint32_t)uxTaskGetStackHighWaterMark(s_task) : 0;
}

// ---------------------------------------------------------------- the trial
static uint32_t s_trialFromMs = 0;
static bool trialStart(const char *src, size_t len, char *err, size_t errlen, bool sweep, const uint8_t *a = nullptr, const uint8_t *b = nullptr) {
  if (s_trialState != 0) { snprintf(err, errlen, "another upload is being tried: send it again"); return false; }
  char *copy = (char *)heap_caps_malloc(len + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!copy) { snprintf(err, errlen, "no PSRAM to try it"); return false; }
  memcpy(copy, src, len);
  copy[len] = '\0';
  s_trial = Trial();
  s_trial.src = copy;
  s_trial.len = len;
  s_trial.sweep = sweep;
#if defined(TRANSIT_ENABLED)
  s_trial.a = a; s_trial.b = b;
#endif
  s_trialState = 1;
  s_trialFromMs = millis();
  xTaskNotifyGive(s_task);
  return true;
}
// 0 still running, 1 passed, -1 failed with the reason in err.
static int trialEnd(char *err, size_t errlen) {
  if (s_trialState != 3) {
    if (millis() - s_trialFromMs <= kTrialWaitMs) return 0;
    s_trial.abandoned = true;               // the task frees its copy and goes idle
    snprintf(err, errlen, "the trial run did not finish in %u s", (unsigned)(kTrialWaitMs / 1000));
    return -1;
  }
  s_trialState = 0;
  snprintf(s_trialReport, sizeof(s_trialReport), "loaded in %u ms, 4 frames %u %u %u %u ms (the budget is %u)",
           (unsigned)s_trial.openMs, s_trial.ms[0], s_trial.ms[1], s_trial.ms[2], s_trial.ms[3],
           (unsigned)kLuaFxPanelLimits.drawMs);
  if (s_trial.ok) return 1;
  snprintf(err, errlen, "%s", s_trial.err);
  return -1;
}
static bool runTrialOf(const char *src, size_t len, char *err, size_t errlen, bool sweep) {
  if (!s_task) return true;                 // no effect task: nothing to try it on
  if (!trialStart(src, len, err, errlen, sweep)) return false;
  for (;;) {
    const int r = trialEnd(err, errlen);
    if (r) return r > 0;
    esp_task_wdt_reset();                   // loop() waits here: a few seconds at most
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

#if defined(TRANSIT_ENABLED)
bool luaTransitOpen(const char *name, char *src, size_t len, const uint8_t *a, uint32_t seed) {
  if (!s_tr || !s_task) { heap_caps_free(src); return false; }
  Between &t = *s_tr;
  portENTER_CRITICAL(&s_mux); char *was = t.src; t.src = src; t.len = len; portEXIT_CRITICAL(&s_mux);
  heap_caps_free(was);
  snprintf(t.name, sizeof t.name, "%s", name); t.a = a; t.b = a; t.seed = seed; t.ms = 0; t.state = 1;
  t.asked = t.asked + 1;
  xTaskNotifyGive(s_task);
  return true;
}
int luaTransitState() { return !s_tr ? 0 : s_tr->asked != s_tr->done ? 1 : s_tr->state; }
const char *luaTransitError() { return s_tr ? s_tr->err : ""; }
void luaTransitPlay(const uint8_t *b, uint32_t ms) { if (!s_tr) return; s_tr->b = b; if (!s_tr->ms) { s_tr->startMs = millis(); s_tr->ms = ms; } xTaskNotifyGive(s_task); }
const uint8_t *luaTransitFrame() {
  Between *t = s_tr; if (!t || !t->any) return nullptr;
  portENTER_CRITICAL(&s_mux); if (t->fresh) { const uint8_t s = t->shown; t->shown = t->ready; t->ready = s; t->fresh = false; } portEXIT_CRITICAL(&s_mux);
  return t->pic[t->shown];
}
void luaTransitClose() { if (!s_tr || (!s_tr->ms && !s_tr->state && s_tr->asked == s_tr->done)) return; s_tr->ms = 0; s_tr->state = 0; s_tr->asked = s_tr->asked + 1; if (s_task) xTaskNotifyGive(s_task); }
const TransitStage *luaTransitStage() { return s_tr && s_tr->stage.begun ? &s_tr->stage : nullptr; }
void luaTransitWords(char *mood, size_t cap, float *climax, bool *silent, float *seconds) { snprintf(mood, cap, "%s", s_tr->mood); *climax = s_tr->climax; *silent = s_tr->silent; *seconds = s_tr->seconds; }
bool luaTransitTryStart(const char *src, size_t len, const uint8_t *a, const uint8_t *b, char *err, size_t errlen) {
  if (!luaStoreValidate(src, len, err, errlen)) return false;
  if (!s_task || !s_tr) { snprintf(err, errlen, "the effects are not running"); return false; }
  s_tr->ms = 0;
  if (!trialStart(src, len, err, errlen, true, a, b)) return false;
  return true;
}
int luaTransitTryEnd(char *err, size_t errlen, uint16_t *ms) {
  const int r = trialEnd(err, errlen);
  if (!r) return 0;
  uint32_t sum = 0; for (uint8_t k = 0; k < s_trial.n; k++) sum += s_trial.ms[k];
  *ms = s_trial.n ? (uint16_t)(sum / s_trial.n) : 0;
  if (r > 0 && *ms > 150) { snprintf(err, errlen, "too slow: a frame takes %u ms, a change needs under 150 and looks smooth under 50", (unsigned)*ms); return -1; }
  return r;
}
#endif

static bool luaEffectsTrial(const char *src, size_t len, char *err, size_t errlen) { return runTrialOf(src, len, err, errlen, false); }

const char *luaEffectsTrialReport() { return s_trialReport; }

bool luaEffectsTryStart(const char *src, size_t len, char *err, size_t errlen) {
#if defined(LUA_STORE_ENABLED)
  if (!luaStoreValidate(src, len, err, errlen)) return false;
#endif
  if (!s_task) { snprintf(err, errlen, "the effects are not running"); return false; }
  return trialStart(src, len, err, errlen, true);
}
int luaEffectsTryEnd(char *err, size_t errlen, uint16_t *lit, uint16_t *ms) {
  const int r = trialEnd(err, errlen);
  if (!r) return 0;
  *lit = s_trial.lit; *ms = 0;
  uint16_t top = 0;                         // the slowest but one: Wi-Fi may take a frame's time once
  for (uint8_t k = 0; k < s_trial.n; k++) {
    if (s_trial.ms[k] > top) { *ms = top; top = s_trial.ms[k]; }
    else if (s_trial.ms[k] > *ms) *ms = s_trial.ms[k];
  }
  return r;
}

void luaEffectsFilmMake(const char *src, size_t len, uint16_t frames, uint8_t fps) {
  if (s_filmAsked || !s_task) return;
  s_film.src = src; s_film.len = len; s_film.n = frames; s_film.fps = fps;
  s_filmAsked = true;
  if (xTaskCreatePinnedToCore(filmStandIn, "film", 2560, nullptr, 2, &s_filmTask, 1) != pdPASS) s_filmTask = nullptr;   // loop()'s core
}
void luaEffectsDrawing(bool on) { s_drawing.store(on); }
bool luaEffectsFilm(bool on) {
  if (on) {
    if (!s_filmDone) return false;
    if (!s_filmOn) { s_filmFromMs = millis(); s_filmShown = s_filmGapMs = s_filmSaved = 0; }
    s_filmOn = true;
    if (s_filmTask) xTaskNotifyGive(s_filmTask);
    return true;
  }
  if (!s_filmOn) return true;
  if (s_front) {                              // its last frame holds the screen until the next script's first
    memcpy(s_front, s_film.frame[(millis() - s_filmFromMs) * s_film.fps / 1000 % s_film.n], LUA_PX_BYTES);
    s_frontWord = s_wantWord;
  }
  s_filmOn = false;
  dbgLogf("[luafx] film: %u frames in %u ms, the longest pause %u ms, %u drawn by the stand-in\n", (unsigned)s_filmShown,
          (unsigned)(millis() - s_filmFromMs), (unsigned)s_filmGapMs, (unsigned)s_filmSaved);
  return true;
}

#if defined(LUA_STORE_ENABLED)
bool luaEffectsSetRam(const char *src, size_t len) {
  if (!s_ramMx) s_ramMx = xSemaphoreCreateMutex();
  char *c = s_ramMx ? (char *)heap_caps_malloc(len + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : nullptr;
  if (!c) return false;
  memcpy(c, src, len);
  c[len] = '\0';
  xSemaphoreTake(s_ramMx, portMAX_DELAY);
  char *old = s_ramSrc;
  s_ramSrc = c;
  s_ramLen = len;
  xSemaphoreGive(s_ramMx);
  heap_caps_free(old);
  if (s_selected == LUA_FX_RAM) luaEffectsReload();
  return true;
}
// The picture on screen, every second LED averaged with its neighbours, RGB565. loop() only, as the render is.
bool luaEffectsThumb(uint8_t *out) {
  if (s_selected < 0 || s_frontWord != s_wantWord || !s_front) return false;
  for (int y = 0; y < LUA_PX_H; y += 2)
    for (int x = 0; x < LUA_PX_W; x += 2) {
      int c[3];
      for (int k = 0; k < 3; k++) {
        const uint8_t *p = s_front + (y * LUA_PX_W + x) * 3 + k, *q = p + LUA_PX_W * 3;
        c[k] = (p[0] + p[3] + q[0] + q[3]) / 4;
      }
      const uint16_t v = (uint16_t)((c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3);
      *out++ = (uint8_t)v; *out++ = (uint8_t)(v >> 8);
    }
  return true;
}

// INPUT, a global of the script in memory, changed without opening it again: what somebody is typing.
bool luaEffectsSetInput(const char *text) {
  if (!s_ramMx) s_ramMx = xSemaphoreCreateMutex();
  const size_t n = strlen(text) + 1;
  char *c = s_ramMx ? (char *)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : nullptr;
  if (!c) return false;
  memcpy(c, text, n);
  xSemaphoreTake(s_ramMx, portMAX_DELAY);
  char *old = s_input;
  s_input = c;
  xSemaphoreGive(s_ramMx);
  heap_caps_free(old);
  s_inputSeq.fetch_add(1, std::memory_order_release);
  return true;
}
#endif

// ---------------------------------------------------------------- page hooks
void luaEffectsBegin() {
#if defined(LUA_STORE_ENABLED)
  luaStoreInit();     // before the task, so the first list is already right
  luaStoreSetTrial(luaEffectsTrial);
#endif
  if (s_task) return;
  const size_t internalBefore = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  uint8_t **bufs[] = {&s_work, &s_spare, &s_ready, &s_front};
  for (uint8_t **b : bufs) {
    *b = static_cast<uint8_t *>(heap_caps_calloc(1, LUA_PX_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!*b) {
      dbgLogf("[luafx] no PSRAM for the frame buffers - effects unavailable");
      for (uint8_t **f : bufs) { heap_caps_free(*f); *f = nullptr; }
      return;
    }
  }
#if defined(TRANSIT_ENABLED)
  if (void *p = heap_caps_calloc(1, sizeof(Between), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) { s_tr = static_cast<Between *>(p); new (&s_tr->fx) LuaFx(); s_tr->ready = 1; s_tr->shown = 2; }
#endif
  if (xTaskCreatePinnedToCore(effectTask, "luafx", kStackBytes, nullptr, kPriority, &s_task, kCore) != pdPASS) {
    s_task = nullptr;
    dbgLogf("[luafx] task create failed (%u B stack, internal largest block %u) - effects unavailable\n",
                  (unsigned)kStackBytes, (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    for (uint8_t **f : bufs) { heap_caps_free(*f); *f = nullptr; }
    return;
  }
  dbgLogf("[luafx] %u effects, task on core %d with %u B stack (internal free %u -> %u), "
                "4 x %u B frame buffers in PSRAM\n", (unsigned)LUA_EFFECT_COUNT, (int)kCore,
                (unsigned)kStackBytes, (unsigned)internalBefore,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)LUA_PX_BYTES);
}

int16_t luaEffectsTakeShowRequest() {
  const int16_t r = s_showRequest;
  s_showRequest = -1;
  return r;
}

void luaEffectsSelect(int16_t index) {
  if (index != LUA_FX_RAM && index >= (int16_t)luaEffectCount()) index = -1;
  if (index == s_selected) return;
  s_keepFront = false;
  s_selected = index;
  s_knobStops = 0; luaEffectsKnobOut();
  if (index >= 0) {
    s_clicksBase.store(s_clicks.load(std::memory_order_relaxed), std::memory_order_release);
    s_run.fetch_add(1, std::memory_order_relaxed);
  }
  s_seq = (s_seq + 1) & 0x00FFFFFF;
  if (s_seq == 0) s_seq = 1;               // word 0 means "never selected"
  s_wantWord = selWord(s_seq, index);
  if (s_task) xTaskNotifyGive(s_task);
  if (index >= 0 && index != LUA_FX_RAM) {
    // ctrlToast keeps the pointer until the banner goes (clock_style.h), so the
    // text has to outlive this call. This buffer is written only here, and
    // luaEffectsSelect runs on the loop task alone.
    static char toast[LUA_EFFECT_NAME_CAP];
    luaEffectName((uint8_t)index, toast, sizeof(toast));
    ctrlToast(toast);           // every way in: knob, carousel, web
  }
}

// px.weather and px.city: taken on the loop task, where the world clock's
// home and the settings change, every 2 s while an effect is shown, and copied
// by the effect task under s_mux before each draw.
static decltype(LuaPxCanvas::weather) s_worldWeather = {};
static char     s_worldCity[33] = "";
static uint32_t s_worldAtMs = 0;

// Set by the effect task when a script asked for the weather; the loop task
// passes it on, since the weather module's clock is the loop's own.
static std::atomic<bool> s_weatherWanted{false};

static void worldSnapshot() {
  if (s_weatherWanted.exchange(false)) weatherNoteShown();
  if (s_worldAtMs && millis() - s_worldAtMs < 2000) return;
  s_worldAtMs = millis() | 1;
  decltype(LuaPxCanvas::weather) w = {};
  if (settings.weatherEnabled && weatherConfigured()) {
    const WeatherData d = getWeather();
    if (d.valid) {
      w.valid = true;
      w.tempC = d.tempC; w.minC = d.tempMinC; w.maxC = d.tempMaxC; w.windKmh = d.windKmh;
      w.humidity = d.humidity; w.code = d.weatherCode;
    }
    w.fahrenheit = false;
  }
  char city[33] = "";
#if defined(WORLDCLOCK_ENABLED)
  WcCity c;
  if (worldClockCity(worldClockHome(), &c)) { strncpy(city, c.name, sizeof(city) - 1); city[sizeof(city) - 1] = 0; }
#endif
  portENTER_CRITICAL(&s_mux);
  s_worldWeather = w;
  memcpy(s_worldCity, city, sizeof(city));
  portEXIT_CRITICAL(&s_mux);
}

static void fillWorld(LuaPxCanvas &c) {
  if (c.weatherAsked) { s_weatherWanted.store(true); c.weatherAsked = false; }
  portENTER_CRITICAL(&s_mux);
  c.weather = s_worldWeather;
  memcpy(c.city, s_worldCity, sizeof(c.city));
  portEXIT_CRITICAL(&s_mux);
}

void luaEffectsRender() {
  s_demandMs = millis();
  worldSnapshot();
  const int16_t sel = s_selected;
  if (sel < 0) return;
  if (!s_task) {
    // sel reaches LUA_EFFECT_COUNT + luaStoreCount() - 1 once scripts can be
    // uploaded, and kLuaEffectScripts holds only the compiled-in ones. Indexing
    // it here read past the array and printed whatever followed.
    char nm[LUA_EFFECT_NAME_CAP];
    luaEffectName((uint8_t)sel, nm, sizeof(nm));
    drawMessage("LUA EFFECTS UNAVAILABLE", nm, "NO PSRAM OR NO TASK - SEE SERIAL");
    return;
  }
  if (s_filmOn && sel == LUA_FX_RAM) {
    filmDraw();
    return;
  }
  const uint32_t want = selWord(s_seq, sel);
  char err[sizeof(s_error)];
  bool failed = false;
  portENTER_CRITICAL(&s_mux);
  if (s_fresh) {
    uint8_t *swap = s_front;
    s_front = s_ready;
    s_ready = swap;
    s_frontWord = s_readyWord;
    s_fresh = false;
  }
  if (s_errorWord == want) {
    memcpy(err, s_error, sizeof(err));
    failed = true;
  }
  portEXIT_CRITICAL(&s_mux);

  if (failed) {
    char nm[LUA_EFFECT_NAME_CAP];
    luaEffectName((uint8_t)sel, nm, sizeof(nm));   // same out-of-bounds read as above
    drawMessage("LUA ERROR", nm, err);
  } else if (s_frontWord == want || (s_keepFront && sel == LUA_FX_RAM)) {
    luaPxBlit(s_front, display);
  } else {
    display.fillScreen(0);                  // still loading: the banner names it meanwhile
  }
}

int luaEffectsRefreshHz() {
  if (s_filmOn && s_selected == LUA_FX_RAM) return s_film.fps;
  int hz = s_fps ? s_fps : LUA_FX_DEFAULT_FPS;
  const uint16_t gap = s_frameGapMs;
  if (gap) {
    const int achieved = 1000 / gap + 1;
    if (achieved < hz) hz = achieved;
  }
  return hz < 2 ? 2 : hz;
}

#endif  // LUA_EFFECTS_ENABLED
