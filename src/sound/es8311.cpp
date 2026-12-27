#include "es8311.h"
#if defined(SOUND_ENABLED)
#include <Arduino.h>
#include <Wire.h>
#include "../board/board_i2c.h"

namespace {
const uint8_t kAddr = 0x18;
bool put(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(kAddr);
  Wire.write(reg); Wire.write(v);
  return Wire.endTransmission() == 0;
}
bool get(uint8_t reg, uint8_t &v) {
  Wire.beginTransmission(kAddr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(kAddr, (uint8_t)1) != 1) return false;
  v = Wire.read();
  return true;
}
bool bits(uint8_t reg, uint8_t keep, uint8_t set) { uint8_t v; return get(reg, v) && put(reg, (v & keep) | set); }
}  // namespace

bool es8311::there() {
  if (!boardI2cLinesHigh()) return false;
  uint8_t a = 0, b = 0;
  return get(0xFD, a) && get(0xFE, b) && a == 0x83 && b == 0x11;   // the chip's own name
}

bool es8311::begin() {
  if (!there()) return false;
  if (!put(0x00, 0x1F)) return false;            // reset
  delay(20);
  bool ok = put(0x00, 0x00) && put(0x00, 0x80);  // out of it, slave, state machine on
  ok = ok && put(0x01, 0x3F);                    // all clocks, MCLK from its pin
  ok = ok && bits(0x06, 0xDF, 0);                // SCLK as it is
  // 12.288 MHz for 48 kHz: no division, no multiplication, OSR 16
  ok = ok && bits(0x02, 0x07, 0) && put(0x03, 0x10) && put(0x04, 0x10) && put(0x05, 0x00);
  ok = ok && bits(0x06, 0xE0, 0x03) && bits(0x07, 0xC0, 0x00) && put(0x08, 0xFF);
  ok = ok && bits(0x00, 0xBF, 0) && put(0x09, 0x0C) && put(0x0A, 0x0C);   // I2S, 16 bit; the DAC takes the left slot
  ok = ok && bits(0x31, 0x9F, 0x60);             // muted until there is something to say
  ok = ok && put(0x0D, 0x01) && put(0x0E, 0x02) && put(0x12, 0x00) && put(0x13, 0x10) && put(0x1C, 0x6A) && put(0x37, 0x08);
  return ok && put(0x32, 0xBF);                  // 0 dB: the volume is the mixer's
}
void es8311::mute(bool on) { bits(0x31, 0x9F, on ? 0x60 : 0); }
void es8311::end() {
  mute(true);
  put(0x12, 0x02); put(0x0E, 0xFF); put(0x0D, 0xFA); put(0x01, 0x00);   // DAC, ADC, analog, clocks: Espressif's suspend
}
#endif
