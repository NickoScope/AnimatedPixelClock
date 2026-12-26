// M5Stack Unit ENV Pro: a BME688 at 0x77 (a bare one may be at 0x76). Temperature, humidity, pressure, gas.
// The unit has its own 3.3 V regulator and 4.7 kOhm pull-ups to 3.3 V (its schematic): 5 V, GND, SDA, SCL, no level shifter.
//
// A measurement takes some 190 ms, the heater's 150 among them, so nobody waits for it: read() takes the one begun
// last time and begins the next.
#include <Arduino.h>
#include "air_quality.h"
#include "bme68x.h"
#include "bus.h"

namespace {
bme68x_dev  s_dev;
uint8_t     s_addr = 0;
AirQuality  s_air;

int8_t get(uint8_t reg, uint8_t *d, uint32_t n, void *) {
  Wire.beginTransmission(s_addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) || Wire.requestFrom(s_addr, (uint8_t)n) != n) return BME68X_E_COM_FAIL;
  for (uint32_t i = 0; i < n; i++) d[i] = (uint8_t)Wire.read();
  return BME68X_OK;
}
int8_t put(uint8_t reg, const uint8_t *d, uint32_t n, void *) {
  Wire.beginTransmission(s_addr);
  Wire.write(reg);
  Wire.write(d, n);
  return Wire.endTransmission() ? BME68X_E_COM_FAIL : BME68X_OK;
}
void rest(uint32_t us, void *) { if (us >= 1000) delay((us + 999) / 1000); else delayMicroseconds(us); }

bool measure() {
  bme68x_conf c = {};
  c.filter = BME68X_FILTER_OFF;
  c.odr = BME68X_ODR_NONE;
  c.os_temp = BME68X_OS_8X; c.os_pres = BME68X_OS_4X; c.os_hum = BME68X_OS_2X;
  bme68x_heatr_conf h = {};
  h.enable = BME68X_ENABLE;
  h.heatr_temp = 320;                        // Bosch's own example for one step
  h.heatr_dur = 150;
  return bme68x_set_conf(&c, &s_dev) == BME68X_OK && bme68x_set_heatr_conf(BME68X_FORCED_MODE, &h, &s_dev) == BME68X_OK &&
         bme68x_set_op_mode(BME68X_FORCED_MODE, &s_dev) == BME68X_OK;
}

bool probe(uint8_t addr) {
  s_addr = addr;
  s_dev = bme68x_dev();
  s_dev.intf = BME68X_I2C_INTF;
  s_dev.read = get; s_dev.write = put; s_dev.delay_us = rest;
  s_dev.amb_temp = 25;
  if (bme68x_init(&s_dev) != BME68X_OK) return false;       // it asks the chip who it is
  s_air = AirQuality();
  return measure();
}

uint8_t read(uint8_t, lnk::Value *v) {
  bme68x_data d = {};
  uint8_t n = 0;
  const int8_t r = bme68x_get_data(BME68X_FORCED_MODE, &d, &n, &s_dev);
  if (r < 0 || !n) { measure(); return 0; }
  const bool hot = (d.status & BME68X_GASM_VALID_MSK) && (d.status & BME68X_HEAT_STAB_MSK);
  s_dev.amb_temp = (int8_t)d.temperature;                    // the heater is set against the room
  v[0] = value("temp", d.temperature, "C");
  v[1] = value("hum", d.humidity, "%");
  v[2] = value("press", d.pressure / 100, "hPa");
  uint8_t k = 3;
  if (hot) {
    v[k++] = value("gas", d.gas_resistance / 1000, "kOhm");
    const float a = s_air.next(d.gas_resistance, d.humidity, millis());
    if (a == a) v[k++] = value("air", a, "%");
  }
  measure();
  return k;
}
const uint8_t kAt[] = {0x77, 0x76};
}  // namespace

DEVICE(bme688, kAt, probe, read, 3000);
