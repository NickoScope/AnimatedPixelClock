// The radar on D8: is somebody in the room, sitting still too. An HLK-LD2410, its own settings, nothing is sent to it:
// its reach and its sensitivity are set with Hi-Link's app over its Bluetooth. Its RX may be on D9 already, for later.
// It is found by what it says, and it says it ten times a second. Unplugged it is "not here", and it is looked for again.
#include <Arduino.h>
#include <driver/uart.h>
#include "board.h"
#include "ld2410.h"
#include "module.h"

static bool begin();
static void tick(uint32_t now);
MODULE(radar, lnk::CAN_RADAR, begin, tick, nullptr);

static const uart_port_t PORT = UART_NUM_2;
static Ld2410 s_radar;
static uint32_t s_goodMs = 0;
static bool s_here = false, s_moves = false, s_new = false;    // since the last word to the panel

static void listen(uint32_t now) {
  uint8_t b[128];
  for (int turn = 0, n; turn < 8 && (n = uart_read_bytes(PORT, b, sizeof b, 0)) > 0; turn++)
    for (int i = 0; i < n; i++) if (s_radar.feed(b[i])) {
      s_goodMs = now;
      s_new = true;
      s_here |= s_radar.last.state != 0;
      s_moves |= (s_radar.last.state & Ld2410::MOVING) != 0;
    }
}

// Asked every 30 s until it is here: what came meanwhile lies in the buffer, so nobody waits.
static bool begin() {
  static bool open = false;
  if (!open) {
    static const uint8_t PINS[] = {pin::RADAR_RX, pin::RADAR_TX};
    if (!pin::take("radar", PINS, 2)) return false;
    uart_config_t c = {};
    c.baud_rate = 256000;
    c.data_bits = UART_DATA_8_BITS;
    c.parity = UART_PARITY_DISABLE;
    c.stop_bits = UART_STOP_BITS_1;
    c.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    c.source_clk = UART_SCLK_APB;
    if (uart_driver_install(PORT, 1024, 0, 0, nullptr, 0) != ESP_OK || uart_param_config(PORT, &c) != ESP_OK ||
        uart_set_pin(PORT, UART_PIN_NO_CHANGE, pin::RADAR_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK) return false;
    gpio_set_pull_mode((gpio_num_t)pin::RADAR_RX, GPIO_PULLUP_ONLY);     // nothing on the pin is silence, not noise
    open = true;
  }
  s_new = false;
  listen(millis());
  uart_flush_input(PORT);                    // full, it took no more: what follows does not fit what was
  return s_new;
}

static void tick(uint32_t now) {
  listen(now);
  if (now - s_goodMs > 5000) {               // unplugged: not a fault, the panel must not believe the last word
    self.state = lnk::ABSENT;
    self.triedMs = now;
    self.say("silent");
    self.changed = true;
    return;
  }
  self.say("LD2410");
  static uint32_t at = 0;
  if (!s_new || now - at < 1000) return;
  at = now;
  const Ld2410::Report &r = s_radar.last;
  const lnk::Value v[] = {value("here", s_here, ""), value("moves", s_moves, ""), value("dist", Ld2410::far(r) / 100.0f, "m"),
                          value("moveE", r.moveE, "%"), value("stillE", r.stillE, "%")};
  self.values(v, 5);
  s_new = s_here = s_moves = false;
}
