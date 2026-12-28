/*
 * A clip on the panel instead of the clock: between set hours, or when asked
 * for (/api/mode/ambient, the remote, the agent). An uploaded .pca or a film
 * from the card, one frame per call at 30 Hz: a full redraw and flip at 60 Hz
 * beats against the DMA scan as rolling dim bands.
 *
 * The drawn screensavers (Space Invaders, Pac-Man chase, Starfield) were taken
 * out at the owner's word, 2026-12-28: the carousel does their work.
 */

#ifndef AMBIENT_H
#define AMBIENT_H

#include <Arduino.h>

// True while a clip should replace the clock. Never without a clip chosen.
bool ambientActive();

// Render one frame of it (plus the optional corner clock).
void displayAmbient();

void ambientCustomFrame();

// Drop the custom player's cached file/buffers (after upload/delete/save).
void ambientCustomInvalidate();

// True while the custom player has an animation loaded and not failed.
bool ambientCustomPlaying();

// Why the last open/playback attempt failed (0 = ok; see ambient_custom.cpp).
uint8_t ambientCustomFailReason();

// Prefetch the next animation frame from flash. Call from loop() every pass
// (cheap no-op when idle) - keeps filesystem reads out of the render tick,
// whose delayed buffer flips otherwise beat against the DMA scan.
void ambientCustomPrefetch();

#endif // AMBIENT_H
