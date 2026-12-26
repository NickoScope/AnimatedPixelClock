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
#include <Arduino.h>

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
// For the agent (src/agent), whose questions are behind the same PIN. false: why says so, in Russian.
bool sensePhoto(bool flash, const char *&why);    // 1024 x 768
int  sensePhotoStep();                            // 0 on its way, 1 there, -1 it failed; any task
bool sensePhotoCopy(uint8_t *&p, uint32_t &n);    // free() it
bool senseFilm(int seconds, const char *&why);    // and shows it when it is there
bool senseLive(const char *&why);                 // the page CAMERA, until it is left
void senseHear(uint32_t ms);                      // the microphone listens that long
// Faces: the Sense finds them in every photo, the names are here (faces_db.h, /agent/faces.bin on the card).
int  senseFacesStep();                            // of the last photo: 0 looked for, 1 done, -1 it failed; any task
void senseFacesWords(String &out);                // who is in it, in Russian, for the agent; loop() only
bool senseLearn(const char *name, const char *&why);   // three photos in a row, the biggest face in each
int  senseLearnStep(String &how);                 // 0 at work, 1 learnt, -1 not
int  senseForgetFace(const char *name);           // how many prints of that person went; -1: the card refused
void senseFaceNames(String &out);                 // "Анна (3), Николай (6)"
// The LED strip (lights.h). What it shows is kept here, in /sense_light on LittleFS, and said again after a restart.
struct LightWish { int effect = -1, rgb = -1, rgb2 = -1, bright = -1, speed = -1, count = -1, order = -1; };      // -1: as it is
bool senseLight(const LightWish &w, String &said);     // false: said is why not. Any colour or brightness lights it
int  senseLightBright();                               // 0..100
int  senseColor(const char *hex);                      // "#FF8800"; -1: not a colour
void senseWebBegin();                             // /sense, /api/sense
#endif
