#pragma once
// How good the air is against the best this sensor has met, 0..100. No Arduino here: tools/link/link_test.cpp tries it.
//
// The BME688 gives the resistance of a hot layer: gases from people, cooking, paint and alcohol lower it. The number
// alone means little - it differs from sensor to sensor and grows for days - so it is told as a share of the cleanest
// air of late. It is not CO2 and not an official index.
#include <math.h>
#include <stdint.h>

class AirQuality {
public:
  // ohm: the resistance; hum: %, damp air lowers the resistance by itself; ms: the clock. NAN while it warms up.
  float next(float ohm, float hum, uint32_t ms) {
    if (!(ohm > 0)) return NAN;
    if (!began_) { began_ = true; from_ = last_ = ms; best_ = 0; }
    const float x = logf(ohm) + 0.01f * (hum - 40);          // about 1% of resistance a percent of humidity: our estimate, near room conditions
    const float s = (ms - last_) / 1000.0f;
    last_ = ms;
    if (ms - from_ < kWarmMs) return NAN;
    if (best_ == 0 || x > best_) best_ = x;
    else best_ -= (best_ - x) * s / 172800.0f;                // two days: what was clean once need not be so for ever
    const float share = expf((x - best_) * 1.5f) * 100;
    return share > 100 ? 100 : share;
  }
  static const uint32_t kWarmMs = 300000;                     // five minutes

private:
  bool began_ = false;
  uint32_t from_ = 0, last_ = 0;
  float best_ = 0;
};
