#pragma once
// ============================================================
// transitions.h - how one screen turns into the next, on the panel
// ============================================================
// Every transition is a Lua file, /transit/<name>.lua on LittleFS, put there and taken away over the air as the screens are; none
// is compiled in. GitHub keeps them all: gallery/transitions. A script knows nothing of screens, it has two pictures (tr_lua.h).
//
// loop() asks around each frame. When the screen has changed, the picture that stands on the panel is kept, the new page draws its
// first one unseen, and a script goes from one to the other, with its sound and the strip's light (transit_score.h). By chance,
// but none twice until all have been. /transit is the page. loop() only. README.md here.
#include <Arduino.h>
#include <ArduinoJson.h>
#if defined(TRANSIT_ENABLED)
void transitBegin();
void transitLoop();                                   // its sounds, when they are due; what is to be written
// key: which screen this is; may: false while nothing may come between (night, an alarm, an answer); hand: somebody turned to it.
// true: the page need not draw this time.
bool transitBefore(uint32_t key, bool may, bool hand);
void transitAfter(bool ready);                        // the page has drawn. ready: its first picture is there
bool transitRunning();
// The agent's and the page's. op: "" switch or list; show, code, delete, make, sound, light, speed, again
bool transitAct(const String &op, const String &name, int value, int on, const String &text, String &said);
char *transitRead(const char *name, size_t &n);       // the script, in PSRAM, heap_caps_free it; nullptr: no such
void transitWebBegin();                               // /transit, /api/transit
void transitInfo(JsonObject o);                       // /api/info
#endif
