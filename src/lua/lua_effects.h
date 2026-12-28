#pragma once
// ============================================================
// lua_effects.h - the Lua effects, as pages the panel can show
// ============================================================
// The scripts in tools/luasim/scripts/ are embedded at build time
// (tools/luasim/gen_effects.py). Each one is a browse item of its own: the
// knob walks the clock styles, then each effect, then the other pages, and
// the carousel does the same. See src/lua/README.md.
//
// For the web UI. These four are all it needs, and all of them are safe to
// call from loop() - which is where WebServer handlers run. Only envs built
// with LUA_EFFECTS_ENABLED (and +<lua/> in build_src_filter) define them, so
// guard any call with #if defined(LUA_EFFECTS_ENABLED).
// ============================================================

#include <stddef.h>
#include <stdint.h>

#if defined(LUA_EFFECTS_ENABLED) && !defined(NSLUA_ENABLED)
#error "LUA_EFFECTS_ENABLED needs NSLUA_ENABLED: the effects run on the nslua runtime"
#endif
#if defined(LUA_EFFECTS_ENABLED) && !defined(CONTROL_ENCODER_ENABLED)
#error "LUA_EFFECTS_ENABLED needs CONTROL_ENCODER_ENABLED: each effect is one of the knob's pages"
#endif

uint8_t     luaEffectCount();             // compiled-in plus uploaded; changes at run time
uint8_t     luaEffectSlots();             // how many pages are reserved, empty ones included
bool        luaEffectUploaded(uint8_t i); // true when this one came over the air
// The name, copied into the caller's buffer. Not a pointer: an uploaded
// script's name lives in a table that an upload or a delete rewrites, and
// ctrlToast holds what it is given until the banner goes.
void        luaEffectName(uint8_t i, char *out, size_t cap);
#define LUA_EFFECT_NAME_CAP 25
void        luaEffectShow(uint8_t i);     // make it the page on screen now
int16_t     luaEffectCurrent();           // -1 when none is showing
// Step off whatever is running. Deleting an uploaded script moves every index
// above it, so the selection has to be dropped rather than left pointing at a
// slot that now holds something else.
void        luaEffectStop();
// Reopen what is on screen without changing which one it is: after an upload
// replaces the running script, or after a delete renumbers the slots.
void        luaEffectsReload();

// The effect task's stack high-water mark, in bytes still free at its worst.
// Exposed because this firmware's whole case for running uploaded scripts is an
// arithmetic about that number, and an arithmetic nobody can read off the
// running panel is a claim rather than a fact. 0 when the task is not up.
uint32_t    luaEffectsStackFreeMin();
// A click for the effect on screen (px.button): the knob's click and the
// remote's OK on an effect page, and POST /api/lua {"click":true}. loop() only.
void        luaEffectsClick();
// The knob inside the effect on screen, for a script that asks for it with px.knob(). loop() only, but the last.
uint8_t     luaEffectsKnobStops();                  // 0: it does not ask
bool        luaEffectsKnobClick(bool entered);      // one stop further; false: out again
void        luaEffectsKnobTurn(int d);
void        luaEffectsKnobOut();                    // left alone, or left
bool        luaEffectsKnobHeld();                   // any task: a hand turned or clicked it inside within 5 s
// The effect on screen for the twin's sync: its index (-1 none), how many times
// an effect has been chosen since boot, the clicks since it was chosen, and
// whether its first frame has arrived.
void        luaEffectsFx(int16_t *id, uint32_t *run, uint32_t *clicks, bool *open);
const char *luaEffectsTrialReport();   // the last upload's trial run, "" before one

// A script that is shown from memory: never stored, no page, no slot. The agent
// draws its answers this way (src/agent). loop() only.
//   luaEffectsTryStart, luaEffectsTryEnd
//                    the checks and the trial run an upload gets, without making loop()
//                    wait: ask End every turn, 0 is not yet, 1 passed, -1 refused (err).
//                    `lit` is the most pixels lit in a frame, `ms` its slowest frame but
//                    one, of eight along the PERIOD.
//   luaEffectsFilmMake, luaEffectsFilm
//                    one script (in flash) recorded ahead, one PERIOD of it; with the film
//                    on LUA_FX_RAM shows it. false: not recorded yet, draw it live.
//   luaEffectsSetRam what luaEffectsSelect(LUA_FX_RAM) shows; replaces it while on screen
#define LUA_FX_RAM 253
bool        luaEffectsTryStart(const char *src, size_t len, char *err, size_t errlen);
int         luaEffectsTryEnd(char *err, size_t errlen, uint16_t *lit, uint16_t *ms);
void        luaEffectsFilmMake(const char *src, size_t len, uint16_t frames, uint8_t fps);
bool        luaEffectsFilm(bool on);
void        luaEffectsDrawing(bool on);             // loop() around each frame, up to its flip
bool        luaEffectsSetRam(const char *src, size_t len);
bool        luaEffectsSetInput(const char *text);   // its global INPUT, while it runs
bool        luaEffectsThumb(uint8_t *out);          // 64 x 32 x RGB565 of what is on screen
bool        luaEffectRamFailed();         // the one from memory has stopped with an error
bool        luaEffectsTrying();           // an upload has its trial now: nobody sees it, nobody should hear it
bool        luaEffectOnScreen();          // a page's effect or the one from memory
