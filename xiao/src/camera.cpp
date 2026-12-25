// The camera. For now it only says which one is on the board: the two that Seeed ships differ, and the picture's
// settings hang on it. Its chip answers on its own two-wire bus, and only while it gets a clock.
#include <Arduino.h>
#include <Wire.h>
#include "board.h"
#include "module.h"

static int reg(uint8_t addr, uint16_t r, bool wide) {
  Wire1.beginTransmission(addr);
  if (wide) Wire1.write((uint8_t)(r >> 8));
  Wire1.write((uint8_t)r);
  if (Wire1.endTransmission() || Wire1.requestFrom(addr, (uint8_t)1) != 1) return -1;
  return Wire1.read();
}

static bool begin();
MODULE(camera, 0, begin, nullptr, nullptr);

static bool begin() {
  static const uint8_t PINS[] = {pin::CAM_XCLK, pin::CAM_SDA, pin::CAM_SCL};
  if (!pin::take("camera", PINS, 3)) return false;
  const int channel = 0;
  ledcSetup(channel, 10000000, 2);
  ledcAttachPin(pin::CAM_XCLK, channel);
  ledcWrite(channel, 2);
  delay(20);
  Wire1.setTimeOut(20);
  Wire1.begin(pin::CAM_SDA, pin::CAM_SCL, 100000);
  char name[24] = "";
  int hi = reg(0x3C, 0x300A, true), lo = reg(0x3C, 0x300B, true);            // OV3660, OV5640
  if (hi >= 0 && lo >= 0) snprintf(name, sizeof name, "OV%02x%02x", hi, lo);
  else {
    Wire1.beginTransmission(0x30);                                           // OV2640: its ID is in the second bank
    Wire1.write(0xFF);
    Wire1.write(0x01);
    if (!Wire1.endTransmission() && (hi = reg(0x30, 0x0A, false)) >= 0 && (lo = reg(0x30, 0x0B, false)) >= 0)
      snprintf(name, sizeof name, hi == 0x26 ? "OV2640 (%02x%02x)" : "unknown %02x%02x", hi, lo);
  }
  Wire1.end();
  ledcWrite(channel, 0);
  ledcDetachPin(pin::CAM_XCLK);
  self.say(name[0] ? name : "no camera answers");
  return name[0] != 0;
}
