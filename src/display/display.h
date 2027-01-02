/*
 * AnimatedPixelClock - Display Module
 *
 * Display initialization and global display object (HUB75 RGB matrix).
 */

#ifndef DISPLAY_H
#define DISPLAY_H

#include <Adafruit_GFX.h>
#include "../config/user_config.h"

#include "matrix_display.h"
#if defined(FX3D_ENABLED)
#include "../fx3d/fx3d_display.h"   // the same panel with a place for 3D: src/fx3d
extern Fx3dDisplay display;
#else
extern MatrixDisplay display;
#endif
#ifndef DISPLAY_WHITE
  #define DISPLAY_WHITE 0xFFFF
#endif
#ifndef DISPLAY_BLACK
  #define DISPLAY_BLACK 0x0000
#endif

// ---- User-editable sprite colors ----
// Returns the configured RGB565 color for a ColorSlot. Macro expands at call
// sites where `settings` (config.h) is in scope. Slot enum + defaults live in
// config/color_slots.h.
#define SPRITE_COLOR(slot) (settings.spriteColors[(slot)])

// Time-digit + colon color for the active clock style (per-style, replaces the
// old single global COL_DIGITS). Defined in clocks/clock_common.cpp.
uint16_t digitColor();

// Initialize display - returns true on success
bool initDisplay();
void applyDisplayBrightness();
// What is on the screen now, whoever drew it, as so many columns (24 at most) of r, g, b for the light of the case: the
// bright parts count most, purer than they are, dim when the screen is mostly black. Under a millisecond.
void displayColumns(uint8_t *rgb, int columns);
// All of it, r g b by points: shown true what stands on the panel, false what is being drawn. A colour comes back as whoever drew it
// wrote it, to the panel's own fineness. false: this driver's depth is not known here.
bool displayRead(uint8_t *rgb, bool shown);
void displayWrite(const uint8_t *rgb);         // a whole picture into the one being drawn, ten times quicker than by points
int displayBrightPercent();          // what the panel is lit at this moment, 0..100, whoever set it: the owner, the schedule, the night
int displayNightPercent();           // of the usual brightness: 100 by day, less while dimmed on schedule, 0 while the panel is dark
void refreshDisplayBrightnessNow();
void checkScheduledBrightness();

// True while the scheduled power-off window is currently active (panel dark).
bool isDisplayScheduledOff();

// Runtime display control (HTTP API) - not persisted to flash
void setDisplayForcedOff(bool off);
bool isDisplayForcedOff();
void setDisplayBrightnessPercent(uint8_t percent);

#endif // DISPLAY_H
