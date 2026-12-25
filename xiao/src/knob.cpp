// The knob on D0, D1 and its switch on D3, the commons to GND.
#include <Arduino.h>
#include <esp_timer.h>
#include "board.h"
#include "module.h"
#include "panel_wire.h"

// ---- the knob: the panel's own decoder (src/control/control.cpp), at 1 kHz
static volatile uint16_t s_cw = 0, s_ccw = 0, s_press = 0, s_hold = 0;

static void sampleTick(void *) {
  static const int8_t TAB[16] = {0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0};
  static int shown = 3, cand = 3, run = 0, last = 15, dir = 0, prev = 3;
  static bool half = false;                            // a knob that also rests with both contacts closed
  static uint32_t since = 0, stepMs = 0, swSince = 0, downAt = 0;
  static bool swRaw = false, down = false, held = false;
  const uint32_t now = millis();

  const int raw = digitalRead(pin::KNOB_B) << 1 | digitalRead(pin::KNOB_A);
  if (raw == shown) { cand = raw; run = 0; }
  else if (raw != cand) { cand = raw; run = 1; }
  else if (++run >= 2) { shown = raw; run = 0; }       // the pair must hold two samples
  if (shown != prev) {
    since = now;
    last = (last << 2 | shown) & 15;
    dir += TAB[last];
    prev = shown;
  }
  if (!half && shown == 0 && now - since > 250) half = true;
  if ((shown == 3 || (half && shown == 0)) && dir) {
    if (now - stepMs >= 10) {
      if (dir > 0) s_cw = s_cw + 1; else s_ccw = s_ccw + 1;
      stepMs = now;
    }
    dir = 0;
  }

  const bool p = digitalRead(pin::KNOB_SW) == LOW;
  if (p != swRaw) { swRaw = p; swSince = now; }
  if (now - swSince >= 20 && p != down) {
    down = p;
    if (down) { downAt = now; held = false; }
    else if (!held && now - downAt < 500) s_press = s_press + 1;
  }
  if (down && !held && now - downAt >= 1000) { held = true; s_hold = s_hold + 1; }
}

static bool begin() {
  static const uint8_t PINS[] = {pin::KNOB_A, pin::KNOB_B, pin::KNOB_SW};
  if (!pin::take("knob", PINS, 3)) return false;
  for (uint8_t p : PINS) pinMode(p, INPUT_PULLUP);
  esp_timer_create_args_t a = {};
  a.callback = sampleTick;
  a.name = "knob";
  a.skip_unhandled_events = true;
  esp_timer_handle_t t;
  return esp_timer_create(&a, &t) == ESP_OK && esp_timer_start_periodic(t, 1000) == ESP_OK;
}

// At once when it turns, and every quarter of a second besides: the counts mend a lost frame.
static void tick(uint32_t now) {
  static uint32_t at = 0, sum = 0;
  const uint32_t s = (uint32_t)s_cw + s_ccw + s_press + s_hold;
  if (s == sum && (wireBusy() || now - at < 250)) return;
  sum = s;
  at = now;
  const lnk::Knob k = {s_cw, s_ccw, s_press, s_hold};
  wireSend(lnk::KNOB, &k, sizeof k);
}

MODULE(knob, lnk::CAN_KNOB, begin, tick, nullptr);
