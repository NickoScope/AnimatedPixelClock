#pragma once
// ============================================================
// photo_view.h - a photograph under the knob: a click, then turns zoom it
// ============================================================
// The last photograph the panel was given - the camera's, or one the agent
// found - is kept in its own size, up to 1024 pixels wide, so that coming
// closer shows more of it and not bigger squares. The page PHOTO exists while
// it is looked at.
#include <stddef.h>
#include <stdint.h>

#if defined(AGENT_ENABLED)
bool photoViewKeep(const uint8_t *jpeg, size_t n);   // any task, half a second for a big one; replaces the last
bool photoViewReady();
// loop() only from here.
void photoViewOpen(bool open);                       // the page PHOTO is there, the whole width in view
bool photoViewIsOpen();
void photoViewZoom(int steps);                       // > 0 closer
void photoViewRender();
#endif
