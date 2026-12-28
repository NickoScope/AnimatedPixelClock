#pragma once
// The global `tr` of a script that turns one screen into the next. Such a script is written as a screen is, draw() with px.*, and
// has the two pictures besides. px.t() goes from 0 to 1 once; PERIOD is how long that takes, in seconds.
//
//   tr.old([a]), tr.new([a])            the whole picture on the canvas, a its opacity
//   tr.get("old" or "new", x, y)        -> r, g, b
//   tr.card("old" or "new", {x=,y=,w=,h=,turn=,lean=,round=,shine=,light=,a=,flip=,sx=,sy=,sw=,sh=})   a part of it, anywhere
//   tr.disc(x, y, radius, r, g, b[, a])   a round spot between the points
//   tr.field(code[, {name=number}])     a formula for every point at once (shader.h)
//   tr.run{kind=...}                    what is quicker done here: pieces, mask, warp, morph, fold, cube, mosaic (transit.h)
//   tr.blur(q)                          out of focus, q points
//   tr.noise(x, y), tr.rnd(n)           0..1; the same all through one change, another in the next
//
// MOOD = "fire" and CLIMAX = 0.4 say how the panel is to sound and glow (transit_score.h); SILENT = true: the script does it itself.
// Host-portable: tools/luasim/fxhost gives the pictures with --old and --new.
#include <stddef.h>
#include <stdint.h>
#include "shader.h"
#include "transit.h"

struct lua_State;
struct LuaPxCanvas;
struct TransitStage {                                 // 180 KB, PSRAM; one script at a time
  const uint8_t *a, *b;                               // the two pictures, set by whoever shows them
  uint32_t seed;
  // what follows is the binding's own
  uint8_t cloud[transit::N];
  bool clouded, begun;
  const void *table;
  transit::Recipe recipe;
  transit::Room room;
  struct Prog { uint32_t sum; int givens; char given[transit::Shader::GIVEN][12]; transit::Shader s; } prog[5];
  int progs;
  transit::Shader::Row rows[transit::Shader::REGS];
};
void transitStageReset(TransitStage *s, uint32_t seed);       // before a script is opened
void transitLuaOpen(lua_State *L, LuaPxCanvas *canvas);       // nothing, unless canvas->transit is set
