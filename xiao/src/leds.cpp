// The LED strip on D10: WS2812B and its like, 5 V, one data wire. The panel says what it is to show (lnk::LIGHT),
// src/link/lights.h works out the frames, 50 a second. Nothing answers on this wire: whether a strip is there, the
// module cannot know.
//
// The bits go out through SPI with DMA, four of its bits for one of the strip's at 3.2 MHz: 0 is 1000 (0.31 us high),
// 1 is 1100 (0.63 us). No interrupt has to be in time, whatever the camera and the face models do.
#include <Arduino.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include "board.h"
#include "lights.h"
#include "module.h"
#include "sound.h"

static bool begin();
static void tick(uint32_t now);
static void take(const lnk::Frame &f);
MODULE(leds, lnk::CAN_LEDS, begin, tick, take);

namespace {
const int kLead = 8, kReset = 120;                           // bytes of silence before a frame, for the line may rest high, and after it: 300 us
spi_device_handle_t s_spi = nullptr;
uint8_t *s_dma = nullptr;
lnk::Light s_light = {};
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
volatile int s_ma = 0;
bool s_said = false;

void show(const uint8_t *rgb, int n, bool asRgb) {
  static const uint8_t PAIR[] = {0x88, 0x8C, 0xC8, 0xCC};     // two bits of the strip
  memset(s_dma, 0, kLead);
  uint8_t *d = s_dma + kLead;
  for (int i = 0; i < n; i++, rgb += 3) {
    const uint8_t c[] = {rgb[asRgb ? 0 : 1], rgb[asRgb ? 1 : 0], rgb[2]};
    for (uint8_t v : c) for (int k = 6; k >= 0; k -= 2) *d++ = PAIR[v >> k & 3];
  }
  memset(d, 0, kReset);
  spi_transaction_t t = {};
  t.length = (d - s_dma + kReset) * 8;
  t.tx_buffer = s_dma;
  spi_device_transmit(s_spi, &t);                            // this task sleeps until it is out
}
void work(void *) {
  static uint8_t rgb[lights::kMost * 3];
  static lights::Memory memory;
  int shown = 0;                                             // LEDs lit last time: a shorter strip leaves none burning
  uint32_t t0 = millis();
  uint8_t was = 0;
  // Three seconds of red, green and blue at every start, before the panel has said a word: whether the wire and the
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
    portEXIT_CRITICAL(&s_mux);
    if (L.effect != was) { was = L.effect; t0 = millis(); }
    if (L.effect == lights::OFF && !shown) { s_ma = 0; continue; }
    float bands[32];
    const bool music = lights::hears(L.effect) && soundBands(bands);
    memset(rgb, 0, sizeof rgb);
    s_ma = lights::frame(memory, L, millis() - t0, music ? bands : nullptr, rgb);
    const int n = constrain((int)L.count, 1, lights::kMost);
    show(rgb, max(n, shown), L.order == 1);
    shown = L.effect == lights::OFF ? 0 : n;
  }
}
}  // namespace

static bool begin() {
  static const uint8_t PINS[] = {pin::LEDS};
  if (!pin::take("leds", PINS, 1)) return false;
  spi_bus_config_t b = {};
  b.mosi_io_num = pin::LEDS; b.miso_io_num = b.sclk_io_num = b.quadwp_io_num = b.quadhd_io_num = -1;
  b.data4_io_num = b.data5_io_num = b.data6_io_num = b.data7_io_num = -1;
  b.max_transfer_sz = kLead + lights::kMost * 12 + kReset;
  spi_device_interface_config_t c = {};
  c.clock_speed_hz = 3200000; c.spics_io_num = -1; c.queue_size = 1;
  s_dma = (uint8_t *)heap_caps_calloc(1, b.max_transfer_sz, MALLOC_CAP_DMA);
  if (!s_dma || spi_bus_initialize(SPI2_HOST, &b, SPI_DMA_CH_AUTO) != ESP_OK || spi_bus_add_device(SPI2_HOST, &c, &s_spi) != ESP_OK) { self.fault("SPI"); return false; }
  s_light.count = 15;
  if (xTaskCreatePinnedToCore(work, "leds", 4096, nullptr, 2, nullptr, 1) != pdPASS) { self.fault("no memory"); return false; }
  self.say("off");
  return true;
}
static void take(const lnk::Frame &f) {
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
  const lnk::Value v = value("current", ma, "mA");
  self.values(&v, 1);
}
