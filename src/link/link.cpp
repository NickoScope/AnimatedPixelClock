// The XIAO on the wire. See link.h.
#include "link.h"
#if defined(XIAO_LINK_ENABLED)
#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/uart.h>
#include <esp_heap_caps.h>
#include <mbedtls/sha256.h>
#include "../control/control.h"
#include "../debug/dbg_log.h"
#include "link_proto.h"

#if !defined(BOARD_WAVESHARE_RGB_MATRIX) || !defined(CONTROL_ENCODER_ENABLED)
#error "XIAO_LINK_ENABLED is the header U8 of the Waveshare ESP32-S3-RGB-Matrix, and its knob's module"
#endif

namespace {
const uart_port_t kPort = UART_NUM_1;
const int kRx = 45, kTx = 46;
const int kRing = 1024;

lnk::Reader *s_reader = nullptr;               // PSRAM
bool     s_ready = false, s_up = false, s_counted = false;
uint8_t  s_hellos = 0, s_seq = 0;
uint32_t s_byteMs = 0, s_helloMs = 0, s_upMs = 0, s_downs = 0, s_clicks = 0;
lnk::Hello s_hello = {};
uint16_t s_cw = 0, s_ccw = 0, s_press = 0, s_hold = 0;

#if defined(AGENT_TEST_HOST)
uint8_t *s_out = nullptr; size_t s_outN = 0;   // a twin has no second UART: linkTestTake() carries it
void put(const uint8_t *p, size_t n) {
  if (!s_out) s_out = (uint8_t *)heap_caps_malloc(8192, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (s_out && s_outN + n <= 8192) { memcpy(s_out + s_outN, p, n); s_outN += n; }
}
#else
void put(const uint8_t *p, size_t n) { uart_write_bytes(kPort, p, n); }
#endif

void drive(bool on) {
  if (on) uart_set_pin(kPort, kTx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
  else {
    gpio_reset_pin((gpio_num_t)kTx);           // off the UART, an input again
    pinMode(kTx, INPUT_PULLDOWN);              // as controlBegin() has it
  }
}

void say(uint8_t type, const void *data, size_t n) {
  uint8_t f[40];
  const size_t len = lnk::pack(f, sizeof f, type, s_seq++, data, n);
  if (len) put(f, len);    // under the 128 bytes of the hardware's own queue: does not wait
}

// ---- its firmware is part of this one (xiao/dist, embedded by platformio.ini): the owner updates the panel
// and nothing else. A XIAO with another build is given this one, twice at most in a run of the panel: one
// that came back to its old firmware had a reason.
extern const uint8_t kXiaoStart[] asm("_binary_xiao_dist_xiao_bin_start");
extern const uint8_t kXiaoEnd[] asm("_binary_xiao_dist_xiao_bin_end");
uint8_t  s_fwTries = 0;
uint32_t s_fwOverMs = 0;                       // when the last one ended
const uint8_t *s_fw = nullptr;                 // in flash, inside this firmware
uint8_t *s_piece = nullptr;
uint32_t s_fwSize = 0, s_fwAt = 0, s_fwMs = 0, s_fwFromMs = 0;
uint8_t  s_fwSha[32];
bool     s_fwSend = false, s_fwOffered = false;
char     s_fwNote[64] = "";

void fwOver(bool ok, const char *note) {
  snprintf(s_fwNote, sizeof s_fwNote, "%s", note);
  dbgLogf("[link] XIAO firmware, %u B: %s after %u s\n", (unsigned)s_fwSize, note, (unsigned)((millis() - s_fwFromMs) / 1000));
  s_fwOverMs = millis() | 1;
  heap_caps_free(s_piece);
  s_fw = s_piece = nullptr;
  s_fwSend = s_fwOffered = false;
  (void)ok;
}

void fwStart() {
  const size_t n = (size_t)(kXiaoEnd - kXiaoStart);
  if (!(s_hello.can & lnk::CAN_UPDATE) || n < 65536 || s_fwTries >= 2) return;
  if (s_fwOverMs && millis() - s_fwOverMs < 15000) return;      // it is restarting: its HELLO is still the old one's
  // esp_app_desc_t stands at 32 of an image, its ELF's SHA-256 at 144 of that.
  if (memcmp(kXiaoStart + 32, "\x32\x54\xCD\xAB", 4) || !memcmp(kXiaoStart + 32 + 144, s_hello.build, sizeof s_hello.build)) return;
  s_piece = static_cast<uint8_t *>(heap_caps_malloc(2 * lnk::kMaxData + 8, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!s_piece) return;
  s_fwTries++;
  s_fwSize = (uint32_t)n;
  mbedtls_sha256_ret(kXiaoStart, n, s_fwSha, 0);
  s_fw = kXiaoStart;
  s_fwAt = 0;
  s_fwSend = s_fwOffered = false;
  s_fwMs = s_fwFromMs = millis();
  snprintf(s_fwNote, sizeof s_fwNote, "going over");
  dbgLogf("[link] the XIAO has another build: giving it the one in this firmware, %u B, try %u\n", (unsigned)n, s_fwTries);
}

void fwLoop() {
  if (!s_fw) {
    static uint32_t looked = 0;
    if (s_up && millis() - s_upMs > 5000 && millis() - looked > 5000) { looked = millis(); fwStart(); }
    return;
  }
  const uint32_t now = millis();
  if (!s_up) { if (now - s_fwMs > 15000) fwOver(false, "the XIAO is gone"); return; }
  if (!s_fwOffered || (s_fwAt == 0 && !s_fwSend && now - s_fwMs > 3000)) {      // and again if nobody asked
    if (s_fwOffered && now - s_fwFromMs > 15000) { fwOver(false, "the XIAO does not ask for it"); return; }
    lnk::FwOffer o;
    o.size = s_fwSize;
    memcpy(o.sha256, s_fwSha, 32);
    uint8_t f[sizeof o + 8];
    const size_t len = lnk::pack(f, sizeof f, lnk::FW_OFFER, s_seq++, &o, sizeof o);
    put(f, len);
    s_fwOffered = true;
    s_fwMs = now;
    return;
  }
  if (now - s_fwMs > 20000) { fwOver(false, "the XIAO went silent half way"); return; }
  if (!s_fwSend) return;
  s_fwSend = false;
  const uint32_t n = s_fwSize - s_fwAt < lnk::kPiece ? s_fwSize - s_fwAt : lnk::kPiece;
  uint8_t *d = s_piece + lnk::kMaxData + 8;    // the payload is put together beside the frame
  memcpy(d, &s_fwAt, 4);
  memcpy(d + 4, s_fw + s_fwAt, n);
  const size_t len = lnk::pack(s_piece, lnk::kMaxData + 8, lnk::FW_DATA, s_seq++, d, n + 4);
  put(s_piece, len);       // waits for the hardware's queue: 10 ms
}

void take(const lnk::Frame &f) {
  switch (f.type) {
  case lnk::HELLO: {
    if (f.n < sizeof(lnk::Hello)) return;
    lnk::Hello h;
    memcpy(&h, f.data, sizeof h);
    h.fw[sizeof h.fw - 1] = 0;
    if (h.proto != lnk::kProto) {
      if (s_hello.proto != h.proto) dbgLogf("[link] a XIAO speaks protocol %u, this panel %u: not used\n", h.proto, lnk::kProto);
      s_hello.proto = h.proto;
      return;
    }
    if (h.upS < s_hello.upS) s_counted = false;            // it restarted: its counts began again
    s_hello = h;
    s_helloMs = millis();
    if (s_hellos < 255) s_hellos++;
    if (!s_up && s_hellos >= 2) {
      s_up = true;
      s_upMs = millis();
      s_counted = false;
      controlHeaderKnob(false);
      drive(true);
      dbgLogf("[link] XIAO on the wire: firmware %s, can %04x, up %u s\n", h.fw, h.can, (unsigned)h.upS);
    }
    if (s_up) {
      const lnk::Welcome w = {lnk::kProto, f.seq, millis() / 1000};
      say(lnk::WELCOME, &w, sizeof w);
    }
    break;
  }
  case lnk::KNOB: {
    if (!s_up || f.n < sizeof(lnk::Knob)) return;
    lnk::Knob k;
    memcpy(&k, f.data, sizeof k);
    if (!s_counted) { s_cw = k.cw; s_ccw = k.ccw; s_press = k.press; s_hold = k.hold; s_counted = true; return; }
    const uint16_t cw = lnk::more(k.cw, s_cw), ccw = lnk::more(k.ccw, s_ccw), press = lnk::more(k.press, s_press), hold = lnk::more(k.hold, s_hold);
    if (cw > 100 || ccw > 100 || press > 20 || hold > 20) return;        // it restarted before its HELLO said so
    s_clicks += cw + ccw + press + hold;
    controlRemoteKnob((int)cw - (int)ccw, (uint8_t)press, (uint8_t)hold);
    break;
  }
  case lnk::FW_ASK: {
    if (!s_up || !s_fw || f.n < sizeof(lnk::FwAsk)) return;
    lnk::FwAsk a;
    memcpy(&a, f.data, sizeof a);
    if (a.at >= s_fwSize) return;
    s_fwAt = a.at;
    s_fwMs = millis();
    s_fwSend = true;                           // from linkLoop(): one piece a turn
    break;
  }
  case lnk::FW_END: {
    if (!s_fw || f.n < sizeof(lnk::FwEnd)) return;
    lnk::FwEnd e;
    memcpy(&e, f.data, sizeof e);
    e.why[sizeof e.why - 1] = 0;
    fwOver(e.ok, e.ok ? "installed, restarting" : e.why);
    break;
  }
  case lnk::TEXT: {
    char line[121];
    const size_t n = f.n < sizeof line - 1 ? f.n : sizeof line - 1;
    for (size_t i = 0; i < n; i++) line[i] = f.data[i] < 0x20 ? ' ' : (char)f.data[i];
    line[n] = 0;
    if (s_up) dbgLogf("[xiao] %s\n", line);
    break;
  }
  default: break;                              // a newer XIAO may say more
  }
}

void feed(const uint8_t *p, size_t n) {
  lnk::Frame f;
  for (size_t i = 0; i < n; i++) if (s_reader->feed(p[i], f)) take(f);
}
}  // namespace

void linkBegin() {
  void *p = heap_caps_malloc(sizeof(lnk::Reader), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) return;
  s_reader = new (p) lnk::Reader();
  uart_config_t c = {};
  c.baud_rate = (int)lnk::kBaud;
  c.data_bits = UART_DATA_8_BITS;
  c.parity = UART_PARITY_DISABLE;
  c.stop_bits = UART_STOP_BITS_1;
  c.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  c.source_clk = UART_SCLK_APB;
  const size_t before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  s_ready = uart_driver_install(kPort, kRing, 0, 0, nullptr, 0) == ESP_OK && uart_param_config(kPort, &c) == ESP_OK &&
            uart_set_pin(kPort, UART_PIN_NO_CHANGE, kRx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) == ESP_OK;
  gpio_set_pull_mode((gpio_num_t)kRx, GPIO_PULLDOWN_ONLY);   // uart_set_pin pulls it up; the knob's side of it is a pull-down
  dbgLogf("[link] listening on IO%d at %u, %u B of internal RAM%s\n", kRx, (unsigned)lnk::kBaud,
          (unsigned)(before - heap_caps_get_free_size(MALLOC_CAP_INTERNAL)), s_ready ? "" : ": FAILED");
}

void linkLoop() {
  if (!s_reader) return;
  if (s_ready) {
    uint8_t b[128];
    for (int k = 0; k < 8; k++) {
      const int n = uart_read_bytes(kPort, b, sizeof b, 0);
      if (n <= 0) break;
      feed(b, (size_t)n);
      s_byteMs = millis();
    }
  }
  if (millis() - s_byteMs > lnk::kQuietMs) { lnk::Frame f; while (s_reader->idle(f)) take(f); }
  fwLoop();
  if (s_hellos && millis() - s_helloMs > (s_fw ? 15000 : lnk::kLostMs)) {      // it may be erasing its flash
    s_hellos = 0;
    if (s_up) {
      s_up = false;
      s_downs++;
      drive(false);
      controlHeaderKnob(true);
      dbgLogf("[link] the XIAO is silent: IO%d let go, the header's knob is read again\n", kTx);
    }
  }
}

bool linkUp() { return s_up; }

void linkInfoJson(JsonObject o) {
  o["up"] = s_up;
  if (!s_reader) return;
  o["frames"] = s_reader->good; o["bad"] = s_reader->bad; o["noise"] = s_reader->noise; o["downs"] = s_downs;
  if (s_fwNote[0]) o["update"] = (const char *)s_fwNote;
  if (s_fw) { o["updateAt"] = s_fwAt; o["updateOf"] = s_fwSize; }
  if (!s_up) return;
  o["fw"] = (const char *)s_hello.fw; o["can"] = s_hello.can; o["xiaoUpS"] = s_hello.upS; o["rttUs"] = s_hello.rttUs;
  o["badThere"] = s_hello.bad; o["upS"] = (millis() - s_upMs) / 1000; o["clicks"] = s_clicks;
}

#if defined(AGENT_TEST_HOST)
void linkTestFeed(const uint8_t *p, size_t n) { if (s_reader) { feed(p, n); s_byteMs = millis(); } }
size_t linkTestTake(const uint8_t **p) { const size_t n = s_outN; *p = s_out; s_outN = 0; return n; }
#endif
#endif
