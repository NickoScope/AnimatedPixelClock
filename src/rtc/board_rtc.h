#pragma once
// ============================================================
// board_rtc.h - the board's own clock, the PCF85063A
// ============================================================
// It goes on while the panel is off, if there is a battery on J4 (SH1.0, pin 1 plus; the board does not charge it:
// D5 and R2 are not fitted). At the start the panel takes its time from it, before there is any network; when the
// network's time comes, the chip is compared with it, set, and once a day its rate corrected. It keeps UTC.
// For setup() and loop() only: the I2C bus wants one reader (board_i2c.h).
#include <ArduinoJson.h>
#if defined(RTC_CHIP_ENABLED)
void rtcBegin();                                 // after boardI2cBegin()
void rtcLoop();
bool rtcNetworkSeen();                           // the network's time has come since the start
void rtcInfoJson(JsonObject o);
#endif
