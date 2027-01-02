// The XIAO on the wire. See link.h.
#include "link.h"
#if defined(XIAO_LINK_ENABLED)
#include <Arduino.h>
#include <Preferences.h>
#include <driver/gpio.h>
#include <driver/uart.h>
#include <esp_heap_caps.h>
#include <esp32s3/rom/miniz.h>
#include "../control/control.h"
#include "../debug/dbg_log.h"
#include "../debug/sd_journal.h"
#include "link_proto.h"
#include "pipe.h"
#include "sense_image.h"
#include "sense.h"
#include "../sound/sound.h"

#if !defined(BOARD_WAVESHARE_RGB_MATRIX) || !defined(CONTROL_ENCODER_ENABLED)
#error "XIAO_LINK_ENABLED is the header U8 of the Waveshare ESP32-S3-RGB-Matrix, and its knob's module"
#endif

namespace {
const uart_port_t kPort = UART_NUM_1;
const int kRx = 45, kTx = 46;
const int kRing = 4608;                       // three pieces of music and what else is on its way while loop() is busy elsewhere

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

// Whether the header's pins are the Sense's or a knob's. Kept over a restart: the Sense starts with the panel and
// what it prints on IO45 was read as turns of a knob until its second HELLO (three of them, seen 2026-12-26).
const uint32_t kKnobBackMs = 15000;             // this long without a byte, and a knob may be there again
bool     s_knobOff = false;
uint32_t s_knobMs = 0;
void senseKept(bool there) {
  Preferences p;
  if (!p.begin("link", false)) return;
  if (p.getBool("sense", false) != there) p.putBool("sense", there);
  p.end();
}
void knobOff(bool off) { s_knobOff = off; s_knobMs = millis(); controlHeaderKnob(!off); }

void drive(bool on) {
  if (on) uart_set_pin(kPort, kTx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
  else {
    gpio_reset_pin((gpio_num_t)kTx);           // off the UART, an input again
    pinMode(kTx, INPUT_PULLDOWN);              // as controlBegin() has it
  }
}

void say(uint8_t type, const void *data, size_t n) {
  if (n > lnk::kMaxSmall) {                    // an address of a station: seldom, 5 ms at the most
    uint8_t *b = static_cast<uint8_t *>(heap_caps_malloc(n + 8, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    const size_t len = b ? lnk::pack(b, n + 8, type, s_seq++, data, n) : 0;
    if (len) put(b, len);
    heap_caps_free(b);
    return;
  }
  uint8_t f[lnk::kMaxSmall + 8];
  const size_t len = lnk::pack(f, sizeof f, type, s_seq++, data, n);
  if (len) put(f, len);    // most are under the 128 bytes of the hardware's own queue and do not wait; the longest waits 1 ms
  else dbgLogf("[link] a message of type %u does not fit: %u B\n", type, (unsigned)n);
}

// ---- its firmware is kept here (sense_image.h) and comes with the panel's: the owner updates the panel and nothing
// else. A XIAO with another build is given this one, twice at most in a run of the panel: one that came back to its
// old firmware had a reason.
uint8_t  s_fwTries = 0;
uint32_t s_fwOverMs = 0;                       // when the last one ended
// Unpacked as it goes, a piece at a time: the XIAO asks in order, and at times for the last piece again.
struct Unpack {
  tinfl_decompressor d;
  uint8_t window[TINFL_LZ_DICT_SIZE], last[lnk::kPiece], packed[4096];
  size_t packedAt, packedN;                    // which of the packed bytes are in packed[]
  size_t in, left, from, have, at;             // read of the packed; left of it; what of the window is not taken yet; where in the firmware
  uint32_t lastAt; size_t lastN;
};
Unpack *s_un = nullptr;                        // PSRAM
bool     s_fw = false;
uint8_t *s_piece = nullptr;
uint32_t s_fwSize = 0, s_fwAt = 0, s_fwMs = 0, s_fwFromMs = 0;
uint8_t  s_fwSha[32];
bool     s_fwSend = false, s_fwOffered = false;
char     s_fwNote[64] = "";

void unpackFrom0() {
  tinfl_init(&s_un->d);
  s_un->in = s_un->from = s_un->have = s_un->at = 0;
  s_un->left = senseImage() ? senseImage()->packed : 0;
  s_un->packedAt = s_un->packedN = 0;
  s_un->lastN = 0;
}
// n bytes of the firmware from `at` on into to. false: the image is broken.
bool unpack(uint32_t at, uint8_t *to, size_t n) {
  Unpack &u = *s_un;
  if (u.lastN == n && u.lastAt == at) { memcpy(to, u.last, n); return true; }
  if (at < u.at) unpackFrom0();
  size_t skip = at - u.at, got = 0;
  while (got < n) {
    if (!u.have) {
      if (u.in >= u.packedAt + u.packedN && u.left) {
        u.packedAt = u.in;
        u.packedN = min(u.left, sizeof u.packed);
        if (!senseImageRead(u.packedAt, u.packed, u.packedN)) return false;
      }
      size_t in = u.packedAt + u.packedN - u.in, out = TINFL_LZ_DICT_SIZE - u.from;
      const tinfl_status r = tinfl_decompress(&u.d, u.packed + (u.in - u.packedAt), &in, u.window, u.window + u.from, &out, u.left > in ? TINFL_FLAG_HAS_MORE_INPUT : 0);
      u.in += in; u.left -= in;
      if (r < 0 || (!out && (!in || r != TINFL_STATUS_NEEDS_MORE_INPUT))) return false;
      u.have = out;
    }
    const size_t k = min(u.have, skip ? skip : n - got);
    if (skip) skip -= k; else { memcpy(to + got, u.window + u.from, k); got += k; }
    u.from = (u.from + k) & (TINFL_LZ_DICT_SIZE - 1);
    u.have -= k; u.at += k;
  }
  u.lastAt = at; u.lastN = n;
  memcpy(u.last, to, n);
  return true;
}

void fwOver(bool ok, const char *note) {
  snprintf(s_fwNote, sizeof s_fwNote, "%s", note);
  dbgLogf("[link] XIAO firmware, %u B: %s after %u s\n", (unsigned)s_fwSize, note, (unsigned)((millis() - s_fwFromMs) / 1000));
  s_fwOverMs = lnk::moment(millis());
  heap_caps_free(s_piece); heap_caps_free(s_un);
  s_piece = nullptr; s_un = nullptr;
  s_fw = false;
  s_fwSend = s_fwOffered = false;
  (void)ok;
}

void fwStart() {
  if (!(s_hello.can & lnk::CAN_UPDATE) || s_fwTries >= 2 || !senseImage()) return;
  const SenseImage &x = *senseImage();
  if (s_fwOverMs && millis() - s_fwOverMs < 15000) return;      // it is restarting: its HELLO is still the old one's
  if (!memcmp(x.build, s_hello.build, sizeof s_hello.build)) return;
  s_piece = static_cast<uint8_t *>(heap_caps_malloc(2 * lnk::kMaxData + 8, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  s_un = static_cast<Unpack *>(heap_caps_malloc(sizeof(Unpack), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!s_piece || !s_un) { heap_caps_free(s_piece); heap_caps_free(s_un); s_piece = nullptr; s_un = nullptr; return; }
  unpackFrom0();
  s_fwTries++;
  s_fwSize = x.size;
  memcpy(s_fwSha, x.sha256, 32);
  s_fw = true;
  s_fwAt = 0;
  s_fwSend = s_fwOffered = false;
  s_fwMs = s_fwFromMs = millis();
  snprintf(s_fwNote, sizeof s_fwNote, "going over");
  dbgLogf("[link] the XIAO has another build: giving it the one kept here, %u B, try %u\n", (unsigned)s_fwSize, s_fwTries);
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
  if (!unpack(s_fwAt, d + 4, n)) { fwOver(false, "the image inside is broken"); return; }
  const size_t len = lnk::pack(s_piece, lnk::kMaxData + 8, lnk::FW_DATA, s_seq++, d, n + 4);
  put(s_piece, len);       // waits for the hardware's queue: 10 ms
}

// ---- a higher speed: asked for once the Sense has settled, one step lower after every one that failed. The answer comes at the
// old speed, then both change; no good word for kFastLostMs and each goes back to kBaud by itself.
uint32_t s_baud = lnk::kBaud, s_fastMs = 0, s_badWas = 0, s_badMs = 0;
uint8_t  s_fastTry = 0;
bool     s_held = false;                        // ten good seconds at this speed
void speed(uint32_t b) {
  uart_wait_tx_done(kPort, pdMS_TO_TICKS(100));
  uart_set_baudrate(kPort, b);
  uart_flush_input(kPort);
  dbgLogf("[link] %u baud\n", (unsigned)b);
  s_baud = b;
  s_helloMs = s_badMs = millis();
  s_badWas = s_reader->bad;
  s_held = false;
}
// held: this speed has worked, and loop() was away (an upload, a flash write): the same one is tried again.
void slower(bool held) { if (s_baud == lnk::kBaud) return; speed(lnk::kBaud); if (!held) s_fastTry++; s_fastMs = millis(); }
void fastLoop() {
  const uint8_t steps = sizeof lnk::kFaster / sizeof lnk::kFaster[0];
  const uint32_t now = millis();
  if (s_baud != lnk::kBaud) {
    if (now - s_helloMs > lnk::kFastLostMs) { slower(s_held); return; }  // a HELLO comes every second
    if (now - s_badMs > 10000) {                                         // more than a broken word a second: this wire is not for it
      if (s_reader->bad - s_badWas > 10) { slower(false); return; }
      s_held = true;
      s_badWas = s_reader->bad; s_badMs = now;
    }
  } else if (s_up && !s_fw && (s_hello.can & lnk::CAN_FAST) && s_fastTry < steps && now - s_upMs > 8000 && now - s_fastMs > 5000) {
    s_fastMs = now;
    const lnk::Fast f = {lnk::kFaster[s_fastTry]};
    say(lnk::FAST, &f, sizeof f);
  }
}

// ---- the parts of the Sense: each says what it is, the panel knows none of them by name
const uint8_t kParts = 16, kKeys = 12;
struct Part { lnk::Module m; uint32_t ms; uint8_t n; lnk::Value v[kKeys]; uint32_t vMs[kKeys]; };
Part *s_parts = nullptr;                       // PSRAM, by number
void plain(char *s, size_t n) { s[n - 1] = 0; for (; *s; s++) if (*s < 0x20 || *s > 0x7E) *s = '?'; }

void takeModule(const lnk::Frame &f) {
  lnk::Module m;
  if (!s_up || !s_parts || f.n < sizeof m) return;
  memcpy(&m, f.data, sizeof m);
  if (!m.id || m.id > kParts) return;
  plain(m.name, sizeof m.name);
  plain(m.note, sizeof m.note);
  Part &p = s_parts[m.id - 1];
  if (strcmp(p.m.name, m.name)) memset(&p, 0, sizeof p);       // another firmware counts them otherwise
  if (!p.ms || p.m.state != m.state) {
    static const char *const kState[] = {"not here", "working", "FAULT"};
    dbgLogf("[link] part %s: %s%s%s\n", m.name, m.state < 3 ? kState[m.state] : "?", m.note[0] ? ", " : "", m.note);
  }
  p.m = m;
  p.ms = lnk::moment(millis());
}

void takeValues(const lnk::Frame &f) {
  if (!s_up || !s_parts || f.n < 1 || !f.data[0] || f.data[0] > kParts) return;
  Part &p = s_parts[f.data[0] - 1];
  if (!p.ms) return;                                           // it has not said what it is yet
  for (size_t at = 1; at + sizeof(lnk::Value) <= f.n; at += sizeof(lnk::Value)) {
    lnk::Value v;
    memcpy(&v, f.data + at, sizeof v);
    plain(v.key, sizeof v.key);
    plain(v.unit, sizeof v.unit);
    uint8_t i = 0;
    while (i < p.n && strcmp(p.v[i].key, v.key)) i++;
    if (i == kKeys) continue;
    if (i == p.n) p.n++;
    p.v[i] = v;
    p.vMs[i] = millis();
  }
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
      knobOff(true);
      senseKept(true);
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
  case lnk::MODULE: takeModule(f); break;
  case lnk::VALUES: takeValues(f); break;
  case lnk::SHOT: case lnk::PIECE: case lnk::SOUND: if (s_up) senseTake(f); break;
#if defined(SOUND_ENABLED)
  case lnk::RADIO: case lnk::RADIO_PIECE: if (s_up) soundFarTake(f); break;
#endif
  case lnk::PIPE: case lnk::PIPE_PIECE: if (s_up) pipeTake(f); break;
  case lnk::FASTER: { lnk::Fast a; if (s_up && f.n >= sizeof a) { memcpy(&a, f.data, sizeof a); if (a.baud != s_baud) speed(a.baud); } break; }
  case lnk::TEXT: {
    char line[121];
    const size_t n = f.n < sizeof line - 1 ? f.n : sizeof line - 1;
    for (size_t i = 0; i < n; i++) line[i] = f.data[i] < 0x20 ? ' ' : (char)f.data[i];
    line[n] = 0;
    if (!s_up) break;
    dbgLogf("[xiao] %s\n", line);
#if defined(SD_JOURNAL_ENABLED)
    if (!strncmp(line, "camera:", 7) || !strncmp(line, "started,", 8)) sdJournalNote((String("[xiao] ") + line).c_str());   // on the card with the log off too
#endif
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
  {
    Preferences p;
    if (p.begin("link", true)) { if (p.getBool("sense", false)) { knobOff(true); dbgLogf("[link] a XIAO was here last time: no knob on the header\n"); } p.end(); }
  }
  void *p = heap_caps_malloc(sizeof(lnk::Reader), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) return;
  s_reader = new (p) lnk::Reader();
  s_parts = static_cast<Part *>(heap_caps_calloc(kParts, sizeof(Part), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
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
    for (int k = 0; k < 40; k++) {
      const int n = uart_read_bytes(kPort, b, sizeof b, 0);
      if (n <= 0) break;
      feed(b, (size_t)n);
      s_byteMs = millis();
    }
  }
  if (millis() - s_byteMs > lnk::kQuietMs) { lnk::Frame f; while (s_reader->idle(f)) take(f); }
  fwLoop();
  fastLoop();
  senseLoop();
  pipeLoop();
  if (s_hellos && millis() - s_helloMs > (s_fw ? 15000 : lnk::kLostMs)) {      // it may be erasing its flash
    s_hellos = 0;
    if (s_up) {
      s_up = false;
      if (s_parts) memset(s_parts, 0, kParts * sizeof(Part));
      s_downs++;
      drive(false);
      s_knobMs = millis();
      dbgLogf("[link] the XIAO is silent: IO%d let go\n", kTx);
    }
  }
  if (s_knobOff && !s_up && millis() - s_byteMs > kKnobBackMs && millis() - s_knobMs > kKnobBackMs) {
    knobOff(false);
    senseKept(false);
    dbgLogf("[link] no XIAO: the header's knob is read\n");
  }
}

bool linkUp() { return s_up; }
bool linkCan(uint16_t what) { return s_up && !s_fw && (s_hello.can & what); }
bool linkExpected() { return s_knobOff; }
bool linkFast() { return s_baud != lnk::kBaud; }
void linkSay(uint8_t type, const void *data, size_t n) { if (s_up && !s_fw) say(type, data, n); }
bool linkSenseFrom(int major, int minor) {
  int a = 0, b = 0;
  return s_up && sscanf(s_hello.fw, "%d.%d", &a, &b) == 2 && (a > major || (a == major && b >= minor));
}
bool linkPart(const char *name) {
  for (uint8_t i = 0; s_up && !s_fw && s_parts && i < kParts; i++)
    if (s_parts[i].ms && s_parts[i].m.state == lnk::WORKING && !strcmp(s_parts[i].m.name, name)) return true;
  return false;
}

void linkInfoJson(JsonObject o) {
  o["up"] = s_up;
  if (!s_reader) return;
  o["baud"] = s_baud;
  o["frames"] = s_reader->good; o["bad"] = s_reader->bad; o["noise"] = s_reader->noise; o["downs"] = s_downs;
  if (s_fwNote[0]) o["update"] = (const char *)s_fwNote;
  if (s_fw) { o["updateAt"] = s_fwAt; o["updateOf"] = s_fwSize; }
  if (!s_up) return;
  // The module keeps no version of its own to follow (the owner, 2027-01-02): it is a part of this firmware, known by
  // the fingerprint of its build. "same": the module runs the very build kept inside this firmware; when it does not,
  // fwStart() above gives it that build. "fw" is the label the build carries, not counted up any more.
  { char b[17]; for (int i = 0; i < 8; i++) snprintf(b + 2 * i, 3, "%02x", s_hello.build[i]); o["build"] = b; }
  if (!strcmp(s_hello.fw, "twin")) o["virtual"] = true;      // the twin's model of the module: it has no build to compare
  else o["same"] = senseImage() && !memcmp(senseImage()->build, s_hello.build, sizeof s_hello.build);
  o["fw"] = (const char *)s_hello.fw; o["can"] = s_hello.can; o["xiaoUpS"] = s_hello.upS; o["rttUs"] = s_hello.rttUs;
  o["pipes"] = pipeCount();
  o["badThere"] = s_hello.bad; o["upS"] = (millis() - s_upMs) / 1000; o["clicks"] = s_clicks;
}

bool linkValue(const char *part, const char *key, float &v, uint32_t mostAgeMs) {
  for (uint8_t i = 0; s_up && s_parts && i < kParts; i++) {
    const Part &p = s_parts[i];
    if (!p.ms || strcmp(p.m.name, part)) continue;
    for (uint8_t k = 0; k < p.n; k++) if (!strcmp(p.v[k].key, key) && millis() - p.vMs[k] <= mostAgeMs) { v = p.v[k].v; return true; }
  }
  return false;
}

bool linkRoom(float &tempC, float &humidity) { return linkValue("i2c", "temp", tempC, 30000) && linkValue("i2c", "hum", humidity, 30000); }

void linkSenseJson(JsonObject o) {
  o["up"] = s_up;
  JsonArray a = o["parts"].to<JsonArray>();
  for (uint8_t i = 0; s_up && s_parts && i < kParts; i++) {
    const Part &p = s_parts[i];
    if (!p.ms) continue;
    JsonObject m = a.add<JsonObject>();
    m["name"] = p.m.name; m["state"] = p.m.state; m["note"] = p.m.note;
    JsonArray vs = m["values"].to<JsonArray>();
    for (uint8_t k = 0; k < p.n; k++) {
      if (millis() - p.vMs[k] > 60000) continue;               // its sensor was unplugged
      JsonObject v = vs.add<JsonObject>();
      v["key"] = p.v[k].key; v["unit"] = p.v[k].unit;
      if (p.v[k].v == p.v[k].v) v["v"] = p.v[k].v;             // not a NaN
    }
  }
}

#if defined(AGENT_TEST_HOST)
void linkTestFeed(const uint8_t *p, size_t n) { if (s_reader) { feed(p, n); s_byteMs = millis(); } }
size_t linkTestTake(const uint8_t **p) { const size_t n = s_outN; *p = s_out; s_outN = 0; return n; }
#endif
#endif
