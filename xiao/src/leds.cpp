// The LED strip on D10: WS2812B and its like, 5 V, one data wire. The panel says what it is to show (lnk::LIGHT),
// src/link/lights.h works out the frames, 50 a second. Nothing answers on this wire: whether a strip is there, the
// module cannot know.
//
// The signal is the one the owner's Atom VoiceS3R gives the same strip, where 120 LEDs of it run on 3.3 V with no level
// shifter: the RMT transmitter, 0 is 0.4 us high and 1.0 low, 1 is 1.0 high and 0.4 low, green first, and the line low
// between frames. (Before 0.8.1 it went through SPI, whose line rests high: its fall was one bit too many, so the first
// LED was always green and the other colours wrong.)
#include <Arduino.h>
#include <utility>
#include <driver/rmt.h>
#include <esp_heap_caps.h>
#include "board.h"
#include "lights.h"
#include "module.h"
#include "panel_wire.h"
#include "sound.h"

static bool begin();
static void tick(uint32_t now);
static void take(const lnk::Frame &f);
MODULE(leds, lnk::CAN_LEDS, begin, tick, take);

namespace {
const rmt_channel_t kChannel = RMT_CHANNEL_0;
lnk::Light s_light = {};
lnk::LightEnv s_env = {255, 127, 0xFFFF, 0, {}};
uint8_t s_bands[32] = {};                      // of what the panel plays: LIGHT_MUSIC
volatile uint32_t s_bandsMs = 0;
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
volatile int s_ma = 0;
volatile uint32_t s_spare = 0;                 // the least of its stack that was ever left
bool s_said = false;
// The owner's own effect: compiled in loop() into the spare one, and swapped in between two frames.
lightcode::Program *s_code[2] = {};
volatile uint8_t s_codeNow = 0, s_codeUsed = 0;
uint16_t s_sum = 0;
char s_text[lightcode::kSource + 1];

// In the transmitter's interrupt, as its memory empties: a byte becomes eight symbols. A tick is 25 ns.
void IRAM_ATTR symbols(const void *from, rmt_item32_t *to, size_t bytes, size_t wanted, size_t *taken, size_t *made) {
  const uint8_t *b = (const uint8_t *)from;
  size_t n = 0, k = 0;
  for (; n < bytes && k + 8 <= wanted; n++)
    for (int bit = 7; bit >= 0; bit--, k++) {
      const bool one = b[n] >> bit & 1;
      to[k].duration0 = one ? 40 : 16; to[k].level0 = 1;
      to[k].duration1 = one ? 16 : 40; to[k].level1 = 0;
    }
  *taken = n; *made = k;
}
void show(const uint8_t *rgb, int n, bool asRgb) {
  static uint8_t wire[lights::kMost * 3];
  rmt_wait_tx_done(kChannel, pdMS_TO_TICKS(20));              // the frame before is out; the 20 ms between frames are the strip's reset
  for (int i = 0; i < n * 3; i += 3) { wire[i] = rgb[i + (asRgb ? 0 : 1)]; wire[i + 1] = rgb[i + (asRgb ? 1 : 0)]; wire[i + 2] = rgb[i + 2]; }
  rmt_write_sample(kChannel, wire, n * 3, false);
}
// What the strip dances to: the panel's own sound, and the microphone only where the panel allows it.
bool musicBands(const lnk::Light &l, float *to) {
  if (s_bandsMs && millis() - s_bandsMs < 300) {
    portENTER_CRITICAL(&s_mux);
    for (int i = 0; i < 32; i++) to[i] = s_bands[i] / 255.0f;
    portEXIT_CRITICAL(&s_mux);
    return true;
  }
  return !(l.order & lnk::kNoMic) && soundBands(to);
}
void work(void *) {
  static uint8_t rgb[lights::kMost * 3];
  static lights::Memory memory;
  int shown = 0;                                             // LEDs lit last time: a shorter strip leaves none burning
  uint32_t t0 = millis();
  uint8_t was = 0;
  // Red, green and blue, a second each, at every start, before the panel has said a word: whether the wire and the
  // power are right shows without a page and a PIN, and the order of the colours with it.
  for (int i = 0; i < 60; i++) {
    memset(rgb, 0, sizeof rgb);
    for (int k = 0; k < 15; k++) rgb[k * 3 + i / 20] = 60;
    show(rgb, 15, false);
    vTaskDelay(pdMS_TO_TICKS(50));
  }
  shown = 15;
  for (TickType_t at = xTaskGetTickCount();;) {
    vTaskDelayUntil(&at, pdMS_TO_TICKS(20));
    portENTER_CRITICAL(&s_mux);
    const lnk::Light L = s_light;
    const lnk::LightEnv env = s_env;
    portEXIT_CRITICAL(&s_mux);
    static uint8_t code = 0;
    if (code != s_codeNow) { code = s_codeNow; memory = lights::Memory(); }      // a new program begins at its beginning
    s_codeUsed = code;
    if (L.effect != was) { was = L.effect; t0 = millis(); }
    if (L.effect == lights::OFF && !shown) { s_ma = 0; continue; }
    float bands[32];
    const bool music = (lights::hears(L.effect) || L.effect == lights::OWN) && musicBands(L, bands);
    memset(rgb, 0, sizeof rgb);
    s_ma = lights::frame(memory, L, millis() - t0, music ? bands : nullptr, rgb, s_code[code], &env);
    const int n = constrain((int)L.count, 1, lights::kMost);
    if (L.order & 2)                                         // the wire comes in on the right: everything is meant from left to right
      for (int i = 0, j = n - 1; i < j; i++, j--) for (int k = 0; k < 3; k++) std::swap(rgb[i * 3 + k], rgb[j * 3 + k]);
    show(rgb, max(n, shown), L.order & 1);
    shown = L.effect == lights::OFF ? 0 : n;
    s_spare = uxTaskGetStackHighWaterMark(nullptr);
  }
}
}  // namespace

static bool begin() {
  static const uint8_t PINS[] = {pin::LEDS};
  if (!pin::take("leds", PINS, 1)) return false;
  rmt_config_t c = {};
  c.rmt_mode = RMT_MODE_TX; c.channel = kChannel; c.gpio_num = (gpio_num_t)pin::LEDS;
  c.clk_div = 2;                                             // of 80 MHz
  c.mem_block_num = 4;                                       // 192 symbols: 130 us may pass before the interrupt has to come
  c.tx_config.idle_output_en = true; c.tx_config.idle_level = RMT_IDLE_LEVEL_LOW;
  if (rmt_config(&c) != ESP_OK || rmt_driver_install(kChannel, 0, 0) != ESP_OK || rmt_translator_init(kChannel, symbols) != ESP_OK) { self.fault("RMT"); return false; }
  s_light.count = 15;
  // work() and lights::frame() take 5136 B between them. With 6144 an interrupt in a sine under THINK went over the end: on
  // 28 December 2026 the Sense fell five times in ten minutes, each time while Claude was thinking.
  if (xTaskCreatePinnedToCore(work, "leds", 10240, nullptr, 2, nullptr, 1) != pdPASS) { self.fault("no memory"); return false; }
  self.say("off");
  return true;
}
static void takeCode(const lnk::Frame &f) {
  static uint16_t sum = 0;
  static uint8_t next = 0;
  static size_t len = 0;
  lnk::LightCode c;
  const size_t head = sizeof c - sizeof c.text;
  if (f.n <= head || f.n > sizeof c) return;
  memcpy(&c, f.data, f.n);
  const size_t n = f.n - head;
  if (c.part == 0) { sum = c.sum; next = 0; len = 0; }
  if (c.sum != sum || c.part != next || len + n > (size_t)lightcode::kSource) return;       // a piece was lost: it is said again
  memcpy(s_text + len, c.text, n);
  len += n;
  if (++next < c.parts) return;
  next = 255;
  s_text[len] = 0;
  if (sum == s_sum || lnk::crc16((const uint8_t *)s_text, len) != sum || s_codeUsed != s_codeNow) return;
  const uint8_t spare = !s_codeNow;
  if (!s_code[spare]) s_code[spare] = new lightcode::Program();
  if (!s_code[spare]->compile(s_text)) { wireTell(s_code[spare]->error()); return; }
  s_sum = sum;
  s_codeNow = spare;
}
static void take(const lnk::Frame &f) {
  if (f.type == lnk::LIGHT_CODE) return takeCode(f);
  if (f.type == lnk::LIGHT_MUSIC && f.n == 32) {
    portENTER_CRITICAL(&s_mux);
    memcpy(s_bands, f.data, 32);
    portEXIT_CRITICAL(&s_mux);
    s_bandsMs = millis() | 1;
    return;
  }
  if (f.type == lnk::LIGHT_ENV && f.n >= 5 && f.n <= sizeof(lnk::LightEnv)) {
    lnk::LightEnv e = {};
    memcpy(&e, f.data, f.n);
    e.n = min<int>(e.n, (f.n - 5) / 3);
    portENTER_CRITICAL(&s_mux);
    s_env = e;
    portEXIT_CRITICAL(&s_mux);
    return;
  }
  if (f.type != lnk::LIGHT || f.n < sizeof(lnk::Light)) return;
  lnk::Light l;
  memcpy(&l, f.data, sizeof l);
  if (l.effect >= lights::EFFECTS) l.effect = lights::OFF;
  if (s_said && !memcmp(&l, &s_light, sizeof l)) return;      // said again, as it is every few seconds
  s_said = true;
  portENTER_CRITICAL(&s_mux);
  s_light = l;
  portEXIT_CRITICAL(&s_mux);
  char t[40];
  if (l.effect == lights::OFF) snprintf(t, sizeof t, "off, %u LEDs", l.count);
  else snprintf(t, sizeof t, "%s #%02X%02X%02X %u%%, %u LEDs", lights::name(l.effect), l.r, l.g, l.b, l.bright, l.count);
  self.say(t);
}
static void tick(uint32_t now) {
  static uint32_t at = 0;
  static bool dark = false;
  const int ma = s_ma;
  if (now - at < 5000 || (!ma && dark)) return;
  at = now; dark = !ma;
  const lnk::Value v[] = {value("current", ma, "mA"), value("stack", (float)s_spare, "B")};
  self.values(v, 2);
}
