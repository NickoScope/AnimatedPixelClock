#pragma once
// ============================================================
// night_clock.h - a clock one can sleep beside
// ============================================================
// Between two times of the day the screen is thin red figures on black, as faint as the owner set it, over whatever
// page is up: night_layout.h. The case's light is off meanwhile. A turn of the knob is its brightness, a press gives
// the panel back, dimmed, until five minutes after the last touch. "dark": the screen is black and a touch shows the
// time for ten seconds: whoever watches the clock falls asleep later. /api/night, the card in the portal.
#include <stdint.h>
#if defined(NIGHT_CLOCK_ENABLED)
#include "../control/control.h"
void nightLoop();
bool nightHolds();                               // it is night and nobody has asked for the panel
bool nightOnScreen();                            // and nothing lies over it
bool nightBrightness(uint8_t &out);              // the panel's brightness, if the night has a say in it
bool nightAt(int minute);                        // will it be night at that minute of the day
int  nightHz();
void nightRender();
bool nightEvent(CtrlEvent e);                    // true: it was the night's
void nightWebBegin();
#include <Arduino.h>
// The agent's: on -1, level -1, "" leave a thing as it is. false: said is why not.
bool nightSet(int on, const char *from, const char *to, int level, String &said);
void nightWords(String &out);
#endif
