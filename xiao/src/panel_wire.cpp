// The wire to the panel. See panel_wire.h and ../src/link/link_proto.h.
#include "panel_wire.h"
#include <Arduino.h>
#include <driver/uart.h>
#include <esp_ota_ops.h>
#include <hal/usb_serial_jtag_ll.h>
#include <mbedtls/sha256.h>
#include "board.h"
#include "link_proto.h"
#include "module.h"

static const uart_port_t PORT = UART_NUM_1;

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

// Straight into the port's 64 bytes: the core's Serial.write() lost one piece in five on the way. The next 64 go in
// when the computer has taken these: "there is room" is still true for a moment after they were handed over.
static void usbWrite(const uint8_t *p, size_t n) {
  usb_serial_jtag_ll_disable_intr_mask(USB_SERIAL_JTAG_INTR_SERIAL_IN_EMPTY);          // the core's own sender rests
  for (const uint32_t t = millis(); !usb_serial_jtag_ll_txfifo_writable();) if (millis() - t > 80) return;   // nobody reads there
  while (n) {
    usb_serial_jtag_ll_clr_intsts_mask(USB_SERIAL_JTAG_INTR_SERIAL_IN_EMPTY);
    const uint32_t k = usb_serial_jtag_ll_write_txfifo(p, n < 64 ? n : 64);
    usb_serial_jtag_ll_txfifo_flush();
    for (const uint32_t t = millis(); !USB_SERIAL_JTAG.int_raw.serial_in_empty_int_raw;) if (millis() - t > 80) return;
    p += k;
    n -= k;
  }
}
void wireSend(uint8_t type, const void *data, size_t n) {
  uint8_t f[lnk::kMaxData + 8];
  const size_t len = lnk::pack(f, sizeof f, type, s_seq++, data, n);
  if (!len) return;
  if (usb()) usbWrite(f, len);
  else uart_write_bytes(PORT, f, len);
}
static void say(const char *text) { if (!usb()) Serial.println(text); }
void wireTell(const char *text) { wireSend(lnk::TEXT, text, strlen(text)); say(text); }

static void hello() {
  lnk::Hello h = {};
  h.proto = lnk::kProto;
  h.can = lnk::CAN_UPDATE | lnk::CAN_FAST;
  for (Module *m = modules(); m; m = m->next) if (m->state == lnk::WORKING) h.can |= m->can;
  h.upS = millis() / 1000;
  h.rttUs = s_rtt;
  h.bad = (uint16_t)reader.bad;
  strncpy(h.fw, XIAO_FW, sizeof h.fw - 1);
  memcpy(h.build, esp_ota_get_app_description()->app_elf_sha256, sizeof h.build);
  s_helloSeq = s_seq;
  s_helloUs = micros();
  wireSend(lnk::HELLO, &h, sizeof h);
}
bool wireUp() { return s_up; }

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

static void fwAsk() { const lnk::FwAsk a = {fw.at}; fw.askMs = millis(); wireSend(lnk::FW_ASK, &a, sizeof a); }
static void fwEnd(bool ok, const char *why) {
  lnk::FwEnd e = {};
  e.ok = ok;
  strncpy(e.why, why, sizeof e.why - 1);
  for (int k = 0; k < 3; k++) { wireSend(lnk::FW_END, &e, sizeof e); delay(30); }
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
  if (answered) { trial = false; esp_ota_mark_app_valid_cancel_rollback(); wireTell("the new firmware stays"); }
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
  else for (Module *m = modules(); m; m = m->next) if (m->take && m->state == lnk::WORKING) m->take(f);
}

bool wireBusy() { return fw.on; }

// The panel asks for a higher speed (FAST); this side answers at the old one and changes. No good word for a while: back.
static uint32_t s_baud = lnk::kBaud, s_goodMs = 0;
static void speed(uint32_t b) {
  uart_wait_tx_done(PORT, pdMS_TO_TICKS(100));
  uart_set_baudrate(PORT, b);
  uart_flush_input(PORT);
  s_baud = b;
  s_goodMs = millis();
}
static void faster(const lnk::Frame &f) {
  lnk::Fast a;
  memcpy(&a, f.data, sizeof a);
  bool known = a.baud == lnk::kBaud;
  for (const uint32_t b : lnk::kFaster) known = known || b == a.baud;
  if (!known || a.baud == s_baud) return;
  wireSend(lnk::FASTER, &a, sizeof a);
  speed(a.baud);
}

void wireBegin() {
  static const uint8_t PINS[] = {pin::WIRE_TX, pin::WIRE_RX};
  pin::take("wire", PINS, 2);
  uart_config_t c = {};
  c.baud_rate = (int)lnk::kBaud;
  c.data_bits = UART_DATA_8_BITS;
  c.parity = UART_PARITY_DISABLE;
  c.stop_bits = UART_STOP_BITS_1;
  c.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  c.source_clk = UART_SCLK_APB;
  uart_driver_install(PORT, 4096, 0, 0, nullptr, 0);
  uart_param_config(PORT, &c);
  uart_set_pin(PORT, pin::WIRE_TX, pin::WIRE_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
}

void wireLoop() {
  const uint32_t now = millis();
  static uint8_t b[512];
  static uint32_t byteMs = 0, usbByteMs = 0;
  int n;
  lnk::Frame f;
  while ((n = uart_read_bytes(PORT, b, sizeof b, 0)) > 0)
    for (int i = 0; i < n; i++) { if (reader.feed(b[i], f)) { s_goodMs = millis(); if (f.type == lnk::FAST && f.n >= sizeof(lnk::Fast)) { faster(f); break; } take(f); } byteMs = millis(); }
  while (Serial.available() > 0) { usbByteMs = millis(); if (usbReader.feed((uint8_t)Serial.read(), f)) { s_usbMs = lnk::moment(millis()); take(f); } }
  if (s_baud != lnk::kBaud && millis() - s_goodMs > lnk::kFastLostMs) speed(lnk::kBaud);
  if (millis() - byteMs > lnk::kQuietMs) while (reader.idle(f)) take(f);
  if (millis() - usbByteMs > lnk::kQuietMs) while (usbReader.idle(f)) { s_usbMs = lnk::moment(millis()); take(f); }
  if (s_up && millis() - s_welcomeMs > (fw.on ? 20000 : lnk::kLostMs)) { s_up = false; say("the panel is silent"); }
  fwLoop(s_up);
  static uint32_t helloAt = 0;
  if (now - helloAt >= (fw.on ? 3000 : lnk::kHelloMs)) { helloAt = now; hello(); }
}
