#pragma once
// ============================================================
// rtc_chip.h - the PCF85063A: its time registers, and its rate
// ============================================================
// NXP PCF85063A, Rev. 7.3 (docs/49 of the knowledge base). The chip keeps UTC, 24 hours. No Arduino:
// tools/rtc/rtc_test.cpp.
#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace rtcchip {
const uint8_t kAddress = 0x51;
const uint8_t kControl1 = 0x00, kControl2 = 0x01, kOffset = 0x02, kSeconds = 0x04;
const uint8_t kStop = 0x20;                      // Control_1: the counters stand, the divider is at 0
const uint8_t kReset = 0x58;                     // Control_1: everything to its defaults; NXP wants it after a loss of power (7.2.1.3)
const uint8_t kLoad12 = 0x01;                    // Control_1: a crystal of 12.5 pF, as Waveshare's own driver sets for its boards
const uint8_t kNoClkout = 0x07;                  // Control_2: CLKOUT off, no alarm and no timer: it lives longest on a battery
const uint8_t kStopped = 0x80;                   // Seconds, OS: the oscillator has stood, the time is not to be trusted
// After STOP is let go the first second is a half one: 0.507813 to 0.507935 s (Table 6).
const double kFirstSecond = 0.507874;
const float  kPpmPerStep = 4.34f;                // Offset, MODE 0; positive makes a fast clock slower (Figure 11)

inline uint8_t bcd(int v) { return (uint8_t)(v / 10 << 4 | v % 10); }
inline int unbcd(uint8_t b) { const int h = b >> 4, l = b & 15; return h > 9 || l > 9 ? -1 : h * 10 + l; }
// Days since 1970-01-01 of a date of this century.
inline int32_t days(int y, int m, int d) {
  static const uint16_t before[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
  const int n = y - 2000;
  return 10957 + n * 365 + (n + 3) / 4 + before[m - 1] + (m > 2 && n % 4 == 0) + d - 1;
}
// The seven time registers from Seconds on. 0: they hold no time that can be: stopped, or out of range.
inline uint32_t decode(const uint8_t *r) {
  if (r[0] & kStopped) return 0;
  const int s = unbcd(r[0] & 0x7F), mi = unbcd(r[1] & 0x7F), h = unbcd(r[2] & 0x3F), d = unbcd(r[3] & 0x3F), mo = unbcd(r[5] & 0x1F), y = unbcd(r[6]);
  static const uint8_t in[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (s < 0 || s > 59 || mi < 0 || mi > 59 || h < 0 || h > 23 || mo < 1 || mo > 12 || d < 1 || d > in[mo - 1] || y < 26) return 0;      // before 2026 nobody set it
  if (mo == 2 && d == 29 && y % 4) return 0;
  return (uint32_t)days(2000 + y, mo, d) * 86400u + (uint32_t)(h * 3600 + mi * 60 + s);
}
inline void encode(uint32_t t, uint8_t *r) {
  const int32_t day = (int32_t)(t / 86400);
  const uint32_t s = t % 86400;
  int y = 2000, m = 1;
  while (days(y + 1, 1, 1) <= day) y++;
  while (m < 12 && days(y, m + 1, 1) <= day) m++;
  r[0] = bcd((int)(s % 60)); r[1] = bcd((int)(s / 60 % 60)); r[2] = bcd((int)(s / 3600));
  r[3] = bcd(day - days(y, m, 1) + 1); r[4] = (uint8_t)((day + 4) % 7); r[5] = bcd(m); r[6] = bcd(y - 2000);
}

// How fast it goes, and what to write into Offset. Every comparison with the network's time gives how far the chip is
// ahead, in seconds; the time since it was set makes a rate of it. The network's time is good to some 30 ms, so a rate
// is believed after a day: 0.35 ppm.
struct Rate {
  uint32_t setAt = 0;                            // the Unix time the chip was last set exactly; 0 never
  int8_t   step = 0;                             // what is in Offset
  float    was = 0;                              // the rate before the last change of it
  static const uint32_t kEnough = 86400;
  float ppm(uint32_t now, float ahead) const { return setAt && now > setAt ? ahead / (float)(now - setAt) * 1e6f : 0; }
  // Whether Offset is to change. A change that made it worse is taken back for good: then the chip is not what it seems.
  bool judge(uint32_t now, float ahead) {
    if (!setAt || now - setAt < kEnough || now < setAt) return false;
    const float r = ppm(now, ahead);
    if (fabsf(r) > 400) return false;            // no crystal is that wrong: somebody else set the chip
    if (step && fabsf(was) > 0.1f && fabsf(r) > fabsf(was) * 1.5f && fabsf(r) > 2 * kPpmPerStep) { step = 0; was = 0; return true; }
    if (fabsf(r) < 0.75f * kPpmPerStep) return false;      // not half: at the edge it would go to and fro every day
    const int by = (int)lroundf(r / kPpmPerStep);
    int to = step + by;
    to = to > 63 ? 63 : to < -64 ? -64 : to;
    if (to == step) return false;
    was = r; step = (int8_t)to;
    return true;
  }
};
}  // namespace rtcchip
