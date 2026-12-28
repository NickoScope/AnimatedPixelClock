/*
 * AnimatedPixelClock - a clip instead of the clock: its hours and the corner clock.
 * The player is ambient_custom.cpp.
 */

#include "ambient.h"

#include "../clocks/clocks.h"
#include "../config/config.h"
#include "../display/display.h"

extern bool httpForceAmbient;  // defined in main.cpp

bool ambientActive() {
  if (!settings.ambientCustomFile[0]) return false;   // no clip is chosen: the clock
  if (httpForceAmbient) return true;
  if (!settings.ambientEnabled) return false;

  struct tm timeinfo;
  // Non-blocking: a timeout here would stall every loop iteration while NTP
  // is still syncing.
  if (!peekLocalTime(&timeinfo)) return false;

  int h = timeinfo.tm_hour;
  int s = settings.ambientStartHour;
  int e = settings.ambientEndHour;
  if (s == e) return false;  // empty window
  // Wraps midnight the same way scheduled dimming does.
  return (s < e) ? (h >= s && h < e) : (h >= s || h < e);
}

// Small HH:MM in the top-right corner, on a black backing so it stays
// readable over the clip.
static void drawAmbientClock() {
  struct tm timeinfo;
  if (!peekLocalTime(&timeinfo)) return;

  int displayHour, displayMin;
  bool isPM;
  formatTimeForDisplay(timeinfo.tm_hour, timeinfo.tm_min, displayHour,
                       displayMin, isPM);
  char timeStr[6];
  sprintf(timeStr, "%02d%c%02d", displayHour, shouldShowColon() ? ':' : ' ',
          displayMin);

  display.fillRect(SCREEN_WIDTH - 34, 0, 34, 10, DISPLAY_BLACK);
  display.setTextSize(1);
  display.setTextColor(DISPLAY_WHITE);
  display.setCursor(SCREEN_WIDTH - 31, 1);
  display.print(timeStr);
}

void displayAmbient() {
  ambientCustomFrame();
  if (settings.ambientShowClock) {
    drawAmbientClock();
  }
}
