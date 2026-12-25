#pragma once
// I2C on D4 (SDA) and D5 (SCL). A device is one file too: it ends with DEVICE(...), and the bus finds it by itself.
#include <Wire.h>
#include <stdint.h>
#include "module.h"

struct Device {
  const char *name;
  const uint8_t *addrs; uint8_t naddrs;      // where it may be
  bool (*probe)(uint8_t addr);               // is it really that one: many share an address
  uint8_t (*read)(uint8_t addr, lnk::Value *v);   // up to 6 values, 0: it did not answer
  uint32_t everyMs;
  uint8_t  addr = 0, misses = 0;             // 0: not found
  uint32_t at = 0;
  Device  *next;
  Device(const char *n, const uint8_t *a, uint8_t na, bool (*p)(uint8_t), uint8_t (*r)(uint8_t, lnk::Value *), uint32_t ms);
};
#define DEVICE(NAME, ADDRS, PROBE, READ, EVERY_MS) static Device device(#NAME, ADDRS, sizeof(ADDRS), PROBE, READ, EVERY_MS)
