// See board_rtc.h.
#include "board_rtc.h"
#if defined(RTC_CHIP_ENABLED)
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <esp_sntp.h>
#include <sys/time.h>
#include "../board/board_i2c.h"
#include "../debug/dbg_log.h"
#include "rtc_chip.h"

using namespace rtcchip;
namespace {
enum class Do : uint8_t { Nothing, Compare, Write, Release };
Do       s_do = Do::Nothing;
bool     s_there = false, s_valid = false, s_gave = false;      // the chip answers; it held a time; the panel took it
volatile bool s_synced = false;                  // from the SNTP task
bool     s_seen = false;
uint8_t  s_control1 = 0, s_was = 0xFF, s_fails = 0;
uint32_t s_since = 0, s_target = 0, s_comparedAt = 0;
float    s_ahead = 0, s_ppm = 0;
Rate     s_rate;

bool put(uint8_t reg, const uint8_t *p, size_t n) {
  if (!boardI2cLinesHigh()) return false;
  Wire.beginTransmission(kAddress);
  Wire.write(reg);
  Wire.write(p, n);
  return Wire.endTransmission(true) == 0;
}
bool put(uint8_t reg, uint8_t v) { return put(reg, &v, 1); }
bool get(uint8_t reg, uint8_t *p, size_t n) {
  if (!boardI2cLinesHigh()) return false;
  Wire.beginTransmission(kAddress);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) { Wire.requestFrom((uint16_t)kAddress, (size_t)1, true); return false; }      // the read lets Wire's mutex go
  if (Wire.requestFrom((uint16_t)kAddress, n, true) != n) return false;
  for (size_t i = 0; i < n; i++) p[i] = (uint8_t)Wire.read();
  return true;
}
double nowS() { timeval t; gettimeofday(&t, nullptr); return (double)t.tv_sec + t.tv_usec / 1e6; }
void go(Do d) { s_do = d; s_since = millis(); s_was = 0xFF; }
void failed(const char *what) {
  put(kControl1, s_control1);                    // never leave it standing
  go(Do::Nothing);
  if (++s_fails >= 5) { s_there = false; dbgLogf("[rtc] %s, five times: left alone until the next start\n", what); }
  else dbgLogf("[rtc] %s\n", what);
}
void keep() {
  Preferences p;
  if (!p.begin("rtc", false)) return;
  p.putUInt("set", s_rate.setAt); p.putChar("step", s_rate.step); p.putFloat("was", s_rate.was);
  p.end();
}
// The chip's second has just turned over: how far is it ahead of the network's time?
void compared(uint32_t chip) {
  const double now = nowS();
  s_ahead = (float)((double)chip - now);
  s_comparedAt = (uint32_t)now;
  if (now - s_rate.setAt > 3600) s_ppm = s_rate.ppm((uint32_t)now, s_ahead);
  const bool rate = s_rate.judge((uint32_t)now, s_ahead);
  const bool day = s_rate.setAt && now - s_rate.setAt >= Rate::kEnough;
  if (rate) {
    if (!put(kOffset, (uint8_t)(s_rate.step & 0x7F))) { failed("its rate would not be written"); return; }
    dbgLogf("[rtc] %+.1f ppm over %u h: correction %+d\n", s_ppm, (unsigned)((now - s_rate.setAt) / 3600), s_rate.step);
  }
  // In its first day it is left to run, wrong as it may be: the rate is read off that.
  if (!s_rate.setAt || rate || fabsf(s_ahead) > 60 || (day && fabsf(s_ahead) > 0.5f)) go(Do::Write);
  else { go(Do::Nothing); s_fails = 0; }
}
}  // namespace

void rtcBegin() {
  sntp_set_time_sync_notification_cb([](struct timeval *) { s_synced = true; });
  boardI2cBegin();
  uint8_t r[11];                                 // Control_1 to Years
  if (!boardI2cReady() || !get(kControl1, r, sizeof r)) { dbgLogf("[rtc] no PCF85063A on the bus\n"); return; }
  s_there = true;
  {
    Preferences p;
    if (p.begin("rtc", true)) { s_rate.setAt = p.getUInt("set", 0); s_rate.step = p.getChar("step", 0); s_rate.was = p.getFloat("was", 0); p.end(); }
  }
  s_control1 = kLoad12;                          // 24 hours, running
  const uint32_t t = r[kControl1] & kStop ? 0 : decode(r + kSeconds);
  s_valid = t != 0;
  if (!s_valid) {                                // it has stood: the reset may have left anything in its registers
    put(kControl1, kReset);
    memset(r, 0, kSeconds);
    s_rate.setAt = 0;                            // the crystal is the same, and so is its correction
  } else if (r[kControl1] != s_control1 || r[kOffset] != (uint8_t)(s_rate.step & 0x7F)) s_rate = Rate();      // somebody else kept it
  if (r[kControl1] != s_control1) put(kControl1, s_control1);
  if (r[kControl2] != kNoClkout) put(kControl2, kNoClkout);
  if (r[kOffset] != (uint8_t)(s_rate.step & 0x7F)) put(kOffset, (uint8_t)(s_rate.step & 0x7F));
  if (s_valid && time(nullptr) < 1700000000) {   // after a restart the processor still has its own
    const timeval v = {(time_t)t, 500000};
    settimeofday(&v, nullptr);
    s_gave = true;
  }
  dbgLogf("[rtc] PCF85063A: %s%s, correction %+d\n", s_valid ? "it has the time" : "it has stood and has no time", s_gave ? ", the panel took it" : "", s_rate.step);
}

void rtcLoop() {
  if (s_synced) { s_synced = false; s_seen = true; if (s_there && s_do == Do::Nothing) go(Do::Compare); }
  if (!s_there || s_do == Do::Nothing) return;
  if (millis() - s_since > 4000) { failed(s_do == Do::Compare ? "its seconds do not turn" : "it could not be set"); return; }
  switch (s_do) {
  case Do::Compare: {                            // every pass of loop() until the second turns: 12 ms, 1 ms of the bus
    uint8_t r[7];
    if (!get(kSeconds, r, sizeof r)) { failed("it does not answer"); return; }
    const uint32_t t = decode(r);
    if (!t) { s_valid = false; go(Do::Write); return; }
    if (s_was != 0xFF && r[0] != s_was) compared(t); else s_was = r[0];
    break;
  }
  case Do::Write: {                              // early in a second: stopped, set to it
    const double now = nowS(), part = now - floor(now);
    if (part > 0.35) return;
    uint8_t r[7];
    s_target = (uint32_t)now;
    encode(s_target, r);
    if (!put(kControl1, s_control1 | kStop) || !put(kSeconds, r, sizeof r)) { failed("it could not be set"); return; }
    go(Do::Release);
    break;
  }
  case Do::Release: {                            // and let go so that its next second begins with the world's
    const double wait = s_target + 1 - kFirstSecond - nowS();
    if (wait > 0.016) return;
    if (wait < -0.1) { go(Do::Write); return; }  // a long pass of loop(): again
    if (wait > 0) delayMicroseconds((uint32_t)(wait * 1e6));
    if (!put(kControl1, s_control1)) { failed("it could not be started"); return; }
    uint8_t sec;
    if (!get(kSeconds, &sec, 1) || sec & kStopped) { s_valid = false; failed("its oscillator does not run"); return; }      // the flag comes back while it stands
    s_rate.setAt = s_target; s_valid = true; s_ahead = 0; s_fails = 0;
    keep();
    dbgLogf("[rtc] set by the network's time\n");
    go(Do::Nothing);
    break;
  }
  default: break;
  }
}
bool rtcNetworkSeen() { return s_seen; }
void rtcInfoJson(JsonObject o) {
  o["chip"] = "PCF85063A"; o["there"] = s_there;
  if (!s_there) return;
  o["valid"] = s_valid; o["gaveTime"] = s_gave; o["networkSeen"] = s_seen;
  if (s_rate.setAt) o["setAt"] = s_rate.setAt;
  if (s_comparedAt) { o["comparedAt"] = s_comparedAt; o["aheadMs"] = (int)lroundf(s_ahead * 1000); }
  if (s_ppm) o["ppm"] = s_ppm;
  o["correction"] = s_rate.step;
}
#endif
