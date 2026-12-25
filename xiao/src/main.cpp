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
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include <mbedtls/sha256.h>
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
// The panel's wire; and the same protocol over the module's own USB-C, once a good frame has come from there:
// so a computer can play the panel (tools/link/bridge.py) before anything is soldered.
static lnk::Reader reader, usbReader;
static uint32_t s_usbMs = 0;
static bool usb() { return s_usbMs && millis() - s_usbMs < lnk::kLostMs; }
static uint8_t  s_seq = 0;
static uint32_t s_welcomeMs = 0, s_helloUs = 0;
static uint8_t  s_helloSeq = 0;
static uint16_t s_rtt = 0;
static bool     s_up = false;

static void send(uint8_t type, const void *data, size_t n) {
  uint8_t f[lnk::kMaxData + 8];
  const size_t len = lnk::pack(f, sizeof f, type, s_seq++, data, n);
  if (!len) return;
  if (usb()) { Serial.write(f, len); Serial.flush(); }
  else uart_write_bytes(PORT, f, len);
}
static void say(const char *text) { if (!usb()) Serial.println(text); }
static void tell(const char *text) { send(lnk::TEXT, text, strlen(text)); say(text); }

static void hello() {
  lnk::Hello h = {};
  h.proto = lnk::kProto;
  h.can = lnk::CAN_KNOB | lnk::CAN_UPDATE;
  h.upS = millis() / 1000;
  h.rttUs = s_rtt;
  h.bad = (uint16_t)reader.bad;
  strncpy(h.fw, XIAO_FW, sizeof h.fw - 1);
  memcpy(h.build, esp_ota_get_app_description()->app_elf_sha256, sizeof h.build);
  s_helloSeq = s_seq;
  s_helloUs = micros();
  send(lnk::HELLO, &h, sizeof h);
}
static void knob() {
  const lnk::Knob k = {s_cw, s_ccw, s_press, s_hold};
  send(lnk::KNOB, &k, sizeof k);
}

// ---- its own firmware, from the panel. link_proto.h says how it goes.
extern "C" bool verifyRollbackLater() { return true; }      // the core would call a new firmware good at once; loop() decides

static struct {
  bool on = false;
  uint32_t size = 0, at = 0, askMs = 0, gotMs = 0;
  uint8_t sha[32];
  esp_ota_handle_t h = 0;
  const esp_partition_t *to = nullptr;
  mbedtls_sha256_context ctx;
} fw;

static void fwAsk() { const lnk::FwAsk a = {fw.at}; fw.askMs = millis(); send(lnk::FW_ASK, &a, sizeof a); }
static void fwEnd(bool ok, const char *why) {
  lnk::FwEnd e = {};
  e.ok = ok;
  strncpy(e.why, why, sizeof e.why - 1);
  for (int k = 0; k < 3; k++) { send(lnk::FW_END, &e, sizeof e); delay(30); }
  if (fw.on) mbedtls_sha256_free(&fw.ctx);
  if (!ok && fw.h) esp_ota_abort(fw.h);
  fw.h = 0;
  fw.on = false;
  say(ok ? "firmware: installed" : why);
}
static void fwOffer(const lnk::FwOffer &o) {
  if (fw.on && fw.size == o.size && !memcmp(fw.sha, o.sha256, 32)) { fwAsk(); return; }     // the same offer again
  if (fw.on) fwEnd(false, "another firmware was offered");
  fw.to = esp_ota_get_next_update_partition(nullptr);
  if (!fw.to || o.size > fw.to->size) { fwEnd(false, "no room for it"); return; }
  if (esp_ota_begin(fw.to, OTA_WITH_SEQUENTIAL_WRITES, &fw.h) != ESP_OK) { fw.h = 0; fwEnd(false, "the flash refused"); return; }
  fw.size = o.size; fw.at = 0; fw.gotMs = millis();
  memcpy(fw.sha, o.sha256, 32);
  mbedtls_sha256_init(&fw.ctx);
  mbedtls_sha256_starts_ret(&fw.ctx, 0);
  fw.on = true;
  say("firmware: coming");
  fwAsk();
}
static void fwData(const lnk::Frame &f) {
  uint32_t at;
  if (!fw.on || f.n <= 4) return;
  memcpy(&at, f.data, 4);
  const uint32_t n = f.n - 4u;
  if (at != fw.at || n > fw.size - fw.at) return;           // an answer to an earlier asking
  if (esp_ota_write(fw.h, f.data + 4, n) != ESP_OK) { fwEnd(false, "the flash refused"); return; }
  mbedtls_sha256_update_ret(&fw.ctx, f.data + 4, n);
  fw.at += n;
  fw.gotMs = millis();
  if (fw.at < fw.size) { fwAsk(); return; }
  uint8_t sum[32];
  mbedtls_sha256_finish_ret(&fw.ctx, sum);
  if (memcmp(sum, fw.sha, 32)) { fwEnd(false, "it came damaged"); return; }
  const esp_err_t e = esp_ota_end(fw.h);
  fw.h = 0;
  if (e != ESP_OK || esp_ota_set_boot_partition(fw.to) != ESP_OK) { fwEnd(false, "it is not a firmware"); return; }
  fwEnd(true, "");
  delay(100);
  ESP.restart();
}
static void fwLoop(bool answered) {
  if (fw.on && millis() - fw.askMs > 400) fwAsk();
  if (fw.on && millis() - fw.gotMs > 20000) fwEnd(false, "the panel went silent");
  // A new firmware has a minute to be answered by the panel: one that cannot use the wire could never be replaced by it.
  static bool asked = false, trial = false;
  if (!asked) {
    asked = true;
    esp_ota_img_states_t st;
    trial = esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY;
  }
  if (!trial) return;
  if (answered) { trial = false; esp_ota_mark_app_valid_cancel_rollback(); tell("the new firmware stays"); }
  else if (millis() > 60000) { say("the panel does not answer: back to the firmware before"); esp_ota_mark_app_invalid_rollback_and_reboot(); }
}

static void take(const lnk::Frame &f) {
  if (f.type == lnk::WELCOME && f.n >= sizeof(lnk::Welcome)) {
    lnk::Welcome w;
    memcpy(&w, f.data, sizeof w);
    if (w.proto != lnk::kProto) return;
    if (w.helloSeq == s_helloSeq && s_helloUs) { const uint32_t us = micros() - s_helloUs; s_rtt = (uint16_t)(us > 65535 ? 65535 : us); }
    s_welcomeMs = millis();
    if (!s_up) { s_up = true; say("the panel answers"); }
  } else if (f.type == lnk::FW_OFFER && f.n >= sizeof(lnk::FwOffer)) {
    lnk::FwOffer o;
    memcpy(&o, f.data, sizeof o);
    fwOffer(o);
  } else if (f.type == lnk::FW_DATA) fwData(f);
}

void setup() {
  Serial.setRxBufferSize(4096);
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
  uart_driver_install(PORT, 4096, 0, 0, nullptr, 0);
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
  static uint8_t b[512];
  static uint32_t byteMs = 0, usbByteMs = 0;
  int n;
  lnk::Frame f;
  while ((n = uart_read_bytes(PORT, b, sizeof b, 0)) > 0)
    for (int i = 0; i < n; i++) { if (reader.feed(b[i], f)) take(f); byteMs = millis(); }
  while (Serial.available() > 0) { usbByteMs = millis(); if (usbReader.feed((uint8_t)Serial.read(), f)) { s_usbMs = millis() | 1; take(f); } }
  if (millis() - byteMs > lnk::kQuietMs) while (reader.idle(f)) take(f);
  if (millis() - usbByteMs > lnk::kQuietMs) while (usbReader.idle(f)) { s_usbMs = millis() | 1; take(f); }
  if (s_up && millis() - s_welcomeMs > (fw.on ? 20000 : lnk::kLostMs)) { s_up = false; say("the panel is silent"); }
  fwLoop(s_up);

  static uint32_t helloAt = 0, knobAt = 0;
  if (!fw.on && now - helloAt >= lnk::kHelloMs || now - helloAt >= 3000) {
    helloAt = now;
    hello();
    static bool said = false;
    if (s_up && !said) { said = true; tell("the knob is on D0, D1 and D3"); }
  }
  // At once when it turns, and every quarter of a second besides: the counts mend a lost frame.
  static uint32_t sum = 0;
  const uint32_t s = (uint32_t)s_cw + s_ccw + s_press + s_hold;
  if (s != sum || (!fw.on && now - knobAt >= 250)) {
    if (s != sum && !usb()) Serial.printf("knob: right %u left %u click %u hold %u\n", s_cw, s_ccw, s_press, s_hold);
    sum = s;
    knobAt = now;
    knob();
  }
  digitalWrite(PIN_LED, (s_up ? now % 1000 < 40 : now % 200 < 100) ? LOW : HIGH);
  if (!fw.on) delay(1);
}
