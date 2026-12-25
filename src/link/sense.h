#pragma once
// ============================================================
// sense.h - the camera and the microphone of the XIAO Sense, on the panel
// ============================================================
// Both are off until something here wants them, and the Sense switches them off
// by itself when the orders stop coming (lnk::kOrderMs):
//
//   camera  live     while the page CAMERA is on the screen; the page is in the walk
//                    only when switched on in /sense, and the carousel passes it
//           watch    "movement and light", switched on in /sense: numbers, no pictures
//           photo    one at a time, by the button in /sense
//           film     so many seconds, H.264 with sound; then the same in small, which the page CAMERA plays
//   sound   listen   while the visualizer shows a microphone, instead of the panel's own
//           rec      by the button in /sense
//
// What can be seen or heard is asked for with the agent's PIN; the picture on
// the panel's own screen is what anyone in the room, or on /api/screen, can see.
// For loop() only. The buffers are PSRAM.
#include <stddef.h>
#include <stdint.h>
#include "link_proto.h"

#if defined(XIAO_LINK_ENABLED)
#if !defined(AGENT_ENABLED)
#error "XIAO_LINK_ENABLED needs AGENT_ENABLED: the camera is behind its PIN"
#endif
void senseTake(const lnk::Frame &f);              // from link.cpp: SHOT, PIECE, SOUND
void senseLoop();
void senseWants(bool cameraPage, bool visualizer);
bool senseScreenOn();                             // the page CAMERA is in the walk
void senseRender();
bool senseFlash();                                // the whole screen white, now
void senseWebBegin();                             // /sense, /api/sense
#endif
