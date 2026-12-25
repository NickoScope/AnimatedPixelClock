// The XIAO ESP32S3 Sense behind the panel. First job: the knob, whose two pins on the panel's header are the
// wire now. The camera, the microphone and a radar come later, over the same wire (../src/link/link_proto.h).
//
//   D6 (GPIO43)  to the panel's IO45        D0, D1 (GPIO1, 2)  the knob's A and B
//   D7 (GPIO44)  to the panel's IO46        D3 (GPIO4)         its switch
//   GND          to GND                     the knob's common and the switch's other leg to GND
//   5V           from the panel's supply through a Schottky diode
//
// D2 is GPIO3, a strapping pin: left alone. The yellow LED: a short blink a second while the panel answers,
// fast blinking while it does not.
#include <Arduino.h>
#include <driver/uart.h>
#include <esp_timer.h>
#include "link_proto.h"

static const int PIN_A = 1, PIN_B = 2, PIN_SW = 4, PIN_LED = LED_BUILTIN;   // the LED is lit by LOW
static const uart_port_t PORT = UART_NUM_1;

// ---- the knob: the panel's own decoder (src/control/control.cpp), at 1 kHz
static volatile uint16_t s_cw = 0, s_ccw = 0, s_press = 0, s_hold = 0;

static void sampleTick(void *) {
  static const int8_t TAB[16] = {0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0};
  static int shown = 3, cand = 3, run = 0, last = 15, dir = 0, prev = 3;
  static bool half = false;                            // a knob that also rests with both contacts closed
  static uint32_t since = 0, stepMs = 0, swSince = 0, downAt = 0;
  static bool swRaw = false, down = false, held = false;
  const uint32_t now = millis();

  const int raw = digitalRead(PIN_B) << 1 | digitalRead(PIN_A);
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

  const bool p = digitalRead(PIN_SW) == LOW;
  if (p != swRaw) { swRaw = p; swSince = now; }
  if (now - swSince >= 20 && p != down) {
    down = p;
    if (down) { downAt = now; held = false; }
    else if (!held && now - downAt < 500) s_press = s_press + 1;
  }
  if (down && !held && now - downAt >= 1000) { held = true; s_hold = s_hold + 1; }
}

// ---- the wire
static lnk::Reader reader;
static uint8_t  s_seq = 0;
static uint32_t s_welcomeMs = 0, s_helloUs = 0;
static uint8_t  s_helloSeq = 0;
static uint16_t s_rtt = 0;
static bool     s_up = false;

static void send(uint8_t type, const void *data, size_t n) {
  uint8_t f[lnk::kMaxData + 8];
  const size_t len = lnk::pack(f, sizeof f, type, s_seq++, data, n);
  if (len) uart_write_bytes(PORT, f, len);
}
static void tell(const char *text) { send(lnk::TEXT, text, strlen(text)); Serial.println(text); }

static void hello() {
  lnk::Hello h = {};
  h.proto = lnk::kProto;
  h.can = lnk::CAN_KNOB;
  h.upS = millis() / 1000;
  h.rttUs = s_rtt;
  h.bad = (uint16_t)reader.bad;
  strncpy(h.fw, XIAO_FW, sizeof h.fw - 1);
  s_helloSeq = s_seq;
  s_helloUs = micros();
  send(lnk::HELLO, &h, sizeof h);
}
static void knob() {
  const lnk::Knob k = {s_cw, s_ccw, s_press, s_hold};
  send(lnk::KNOB, &k, sizeof k);
}

void setup() {
  Serial.begin(115200);                                // its own USB-C, for a person
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, HIGH);
  pinMode(PIN_A, INPUT_PULLUP);
  pinMode(PIN_B, INPUT_PULLUP);
  pinMode(PIN_SW, INPUT_PULLUP);

  uart_config_t c = {};
  c.baud_rate = (int)lnk::kBaud;
  c.data_bits = UART_DATA_8_BITS;
  c.parity = UART_PARITY_DISABLE;
  c.stop_bits = UART_STOP_BITS_1;
  c.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  c.source_clk = UART_SCLK_APB;
  uart_driver_install(PORT, 2048, 0, 0, nullptr, 0);
  uart_param_config(PORT, &c);
  uart_set_pin(PORT, 43, 44, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);

  esp_timer_create_args_t a = {};
  a.callback = sampleTick;
  a.name = "knob";
  a.skip_unhandled_events = true;
  esp_timer_handle_t t;
  if (esp_timer_create(&a, &t) == ESP_OK) esp_timer_start_periodic(t, 1000);
}

void loop() {
  const uint32_t now = millis();
  uint8_t b[128];
  int n;
  lnk::Frame f;
  while ((n = uart_read_bytes(PORT, b, sizeof b, 0)) > 0)
    for (int i = 0; i < n; i++) {
      if (!reader.feed(b[i], f) || f.type != lnk::WELCOME || f.n < sizeof(lnk::Welcome)) continue;
      lnk::Welcome w;
      memcpy(&w, f.data, sizeof w);
      if (w.proto != lnk::kProto) continue;
      if (w.helloSeq == s_helloSeq) { const uint32_t us = micros() - s_helloUs; s_rtt = (uint16_t)(us > 65535 ? 65535 : us); }
      s_welcomeMs = now;
      if (!s_up) { s_up = true; Serial.println("the panel answers"); }
    }
  if (s_up && now - s_welcomeMs > lnk::kLostMs) { s_up = false; Serial.println("the panel is silent"); }

  static uint32_t helloAt = 0, knobAt = 0;
  if (now - helloAt >= lnk::kHelloMs) {
    helloAt = now;
    hello();
    static bool said = false;
    if (s_up && !said) { said = true; tell("the knob is on D0, D1 and D3"); }
  }
  // At once when it turns, and every quarter of a second besides: the counts mend a lost frame.
  static uint32_t sum = 0;
  const uint32_t s = (uint32_t)s_cw + s_ccw + s_press + s_hold;
  if (s != sum || now - knobAt >= 250) {
    if (s != sum) Serial.printf("knob: right %u left %u click %u hold %u\n", s_cw, s_ccw, s_press, s_hold);
    sum = s;
    knobAt = now;
    knob();
  }
  digitalWrite(PIN_LED, (s_up ? now % 1000 < 40 : now % 200 < 100) ? LOW : HIGH);
  delay(1);
}
