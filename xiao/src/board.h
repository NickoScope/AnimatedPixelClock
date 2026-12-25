#pragma once
// The pins of the XIAO ESP32S3 Sense, all in one place, and who has them. xiao/README.md has the wiring.
#include <stdint.h>

namespace pin {
enum : uint8_t {
  KNOB_A = 1, KNOB_B = 2, KNOB_SW = 4,       // D0, D1, D3
  IR_OUT = 3,                                // D2: a strapping pin, an output only
  SDA = 5, SCL = 6,                          // D4, D5
  WIRE_TX = 43, WIRE_RX = 44,                // D6, D7: the panel
  RADAR_RX = 7, RADAR_TX = 8,                // D8, D9: the microSD's, no card in the XIAO
  LEDS = 9,                                  // D10
  MIC_CLK = 42, MIC_DATA = 41,               // on the camera board
  CAM_XCLK = 10, CAM_SDA = 40, CAM_SCL = 39, // on the camera board
  LED = 21,                                  // the yellow one, lit by LOW
};
// A module asks for its pins before it touches them; false: another has one, by name in the log.
bool take(const char *who, const uint8_t *pins, uint8_t n);
}  // namespace pin
