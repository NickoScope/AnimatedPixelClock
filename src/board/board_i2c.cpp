// The board's shared I2C bus: see board_i2c.h.

#include "../util/psram_state.h"
#include "board_i2c.h"

#if defined(BOARD_WAVESHARE_RGB_MATRIX)

#include <Arduino.h>
#include <Wire.h>
#include <driver/gpio.h>

static bool s_begun = false;
static bool s_ready = false;

void boardI2cBegin() {
  if (s_begun) return;
  s_begun = true;
  s_ready = Wire.begin(BOARD_I2C_SDA, BOARD_I2C_SCL, BOARD_I2C_HZ);
  if (s_ready) {
    Wire.setTimeOut(BOARD_I2C_TIMEOUT_MS);
  } else {
    Serial.println("[board] Wire.begin failed on SDA 47 / SCL 48: no I2C");
  }
}

bool boardI2cReady() { return s_ready; }

bool boardI2cLinesHigh() {
  return gpio_get_level((gpio_num_t)BOARD_I2C_SDA) == 1 && gpio_get_level((gpio_num_t)BOARD_I2C_SCL) == 1;
}

const char *boardI2cWho() {
  static PSRAM_ARRAY(char, said, [320]);
  if (said[0]) return said;
  if (!s_ready || !boardI2cLinesHigh()) return "шина занята или не начата";       // not kept: asked again next time
  static const struct { uint8_t at; const char *who; } known[] = {
    {0x18, "ES8311 (динамик)"}, {0x40, "ES7210 (микрофоны)"}, {0x51, "PCF85063 (часы)"}, {0x6A, "QMI8658 (наклон, прошивкой не используется)"},
    {0x6B, "QMI8658 (наклон, прошивкой не используется)"}, {0x70, "SHTC3 (климат, греется от панели)"}};
  size_t n = 0;
  for (uint8_t a = 0x08; a < 0x78; a++) {
    const uint32_t t0 = millis();
    Wire.beginTransmission(a);
    const bool there = Wire.endTransmission() == 0;
    if (millis() - t0 > 500) break;                       // a line is held: a second for every address would stop the panel
    if (!there) continue;
    const char *who = "неизвестная";
    for (const auto &k : known) if (k.at == a) who = k.who;
    const int k = snprintf(said + n, sizeof said - n, "%s0x%02X %s", n ? ", " : "", a, who);
    if (k < 0 || n + k >= sizeof said) { said[n] = 0; break; }
    n += k;
  }
  if (!n) strlcpy(said, "никто не ответил", sizeof said);
  Serial.printf("[board] I2C: %s\n", said);
  return said;
}

#endif  // BOARD_WAVESHARE_RGB_MATRIX
