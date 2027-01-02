// `media` for a Lua screen: the player of the MEDIA page, the words of its song, its cover, and its remote.
//
//   media.now() -> m            m.on, m.state "playing" "paused" "idle" "off" "none", m.kind "music" "radio" "tts", m.player,
//                               m.src "MA" "YA" "HA" "FM", m.title, m.artist, m.album, m.volume (-1 unknown), m.at and m.length
//                               in seconds (length 0: a stream), m.lines of words, m.line the one sung now (0 none yet),
//                               m.rough (the times are a guess), m.art (there is a cover), m.look
//   media.line(i) -> text, seconds        a line of the words, 1..m.lines; nil past them
//   media.art(x, y [, size]) -> true      the cover, 46 x 46 or to size 8..64, its top left at x, y; false: none
//   media.sources() -> n                  the panel's stations and Music Assistant's favourites
//   media.source(i) -> name, mine         mine: a station of the panel; nil past them
//   media.cmd("toggle"|"play"|"pause"|"next"|"prev"), media.volume(0..100), media.play(i a source) -> true or false
//                               they work while a hand is at the knob inside this screen (px.knob), never by themselves
//
// A screen draws in a task of its own: everything here reads a copy made on the loop task (media_ha.cpp, media_song.cpp),
// and a command is left for the loop task to carry out.
#include "media.h"

#if defined(MEDIAPLAYER_ENABLED) && defined(LUA_EFFECTS_ENABLED)

#include <Arduino.h>
#include <string.h>

extern "C" {
#include "../lua/vendor/lua/lauxlib.h"
#include "../lua/vendor/lua/lua.h"
}
#include "../lua/lua_effects.h"
#include "../lua/lua_fx.h"
#include "../lua/lua_px.h"
#include "media_song.h"

using namespace media;

namespace {
LuaPxCanvas *canvasOf(lua_State *L) { return static_cast<LuaPxCanvas *>(lua_touserdata(L, lua_upvalueindex(1))); }

int l_now(lua_State *L) {
  LuaFx::charge(L, 80);
  LuaNow *m = (LuaNow *)lua_newuserdatauv(L, sizeof(LuaNow), 0);      // not on the task's stack
  luaNow(m);
  static const char *const kSt[] = {"none", "off", "idle", "paused", "playing"};
  static const char *const kKind[] = {"music", "radio", "tts"};
  lua_createtable(L, 0, 16);
  lua_pushboolean(L, m->have); lua_setfield(L, -2, "on");
  lua_pushstring(L, kSt[m->have && m->st < 5 ? m->st : 0]); lua_setfield(L, -2, "state");
  lua_pushstring(L, kKind[m->kind < 3 ? m->kind : 0]); lua_setfield(L, -2, "kind");
  lua_pushstring(L, m->name); lua_setfield(L, -2, "player");
  lua_pushstring(L, m->src); lua_setfield(L, -2, "src");
  lua_pushstring(L, m->title); lua_setfield(L, -2, "title");
  lua_pushstring(L, m->artist); lua_setfield(L, -2, "artist");
  lua_pushstring(L, m->album); lua_setfield(L, -2, "album");
  lua_pushinteger(L, m->vol); lua_setfield(L, -2, "volume");
  lua_pushnumber(L, (lua_Number)m->at); lua_setfield(L, -2, "at");
  lua_pushnumber(L, (lua_Number)m->length); lua_setfield(L, -2, "length");
  lua_pushinteger(L, m->lines); lua_setfield(L, -2, "lines");
  lua_pushinteger(L, m->line); lua_setfield(L, -2, "line");
  lua_pushboolean(L, m->rough); lua_setfield(L, -2, "rough");
  lua_pushboolean(L, m->art); lua_setfield(L, -2, "art");
  lua_pushstring(L, kLookNames[m->look < LOOK_COUNT ? m->look : 0]); lua_setfield(L, -2, "look");
  return 1;
}

int l_line(lua_State *L) {
  LuaFx::charge(L, 40);
  const lua_Integer i = luaL_checkinteger(L, 1);
  char *text = (char *)lua_newuserdatauv(L, 208, 0);
  float at = 0;
  if (i < 1 || i > 400 || !luaLine((int)i, text, 208, &at)) { lua_pushnil(L); return 1; }
  lua_pushstring(L, text);
  lua_pushnumber(L, (lua_Number)at);
  return 2;
}

int l_art(lua_State *L) {
  const int x0 = (int)luaL_checkinteger(L, 1), y0 = (int)luaL_checkinteger(L, 2);
  const lua_Integer size = luaL_optinteger(L, 3, kArtW);
  luaL_argcheck(L, size >= 8 && size <= 64, 3, "the size is 8 to 64");
  LuaFx::charge(L, 40 + (uint32_t)(size * size) / 2);
  uint16_t *px = (uint16_t *)lua_newuserdatauv(L, sizeof(uint16_t) * kArtW * kArtW, 0);
  uint8_t *fb = canvasOf(L)->rgb;
  if (!fb || !luaArt(px)) { lua_pushboolean(L, 0); return 1; }
  for (int y = 0; y < size; y++) {
    const int ty = y0 + y, sy = y * kArtW / (int)size;
    if (ty < 0 || ty >= LUA_PX_H) continue;
    for (int x = 0; x < size; x++) {
      const int tx = x0 + x;
      if (tx < 0 || tx >= LUA_PX_W) continue;
      const uint16_t c = px[sy * kArtW + x * kArtW / (int)size];
      uint8_t *p = fb + (ty * LUA_PX_W + tx) * 3;
      p[0] = (uint8_t)((c >> 11) << 3); p[1] = (uint8_t)((c >> 5 & 63) << 2); p[2] = (uint8_t)((c & 31) << 3);
    }
  }
  lua_pushboolean(L, 1);
  return 1;
}

int l_sources(lua_State *L) { LuaFx::charge(L, 20); lua_pushinteger(L, luaSources()); return 1; }

int l_source(lua_State *L) {
  LuaFx::charge(L, 40);
  const lua_Integer i = luaL_checkinteger(L, 1);
  char name[kNameLen];
  bool local = false;
  if (i < 1 || i > kMaxSources || !luaSource((int)i, name, sizeof(name), &local)) { lua_pushnil(L); return 1; }
  lua_pushstring(L, name);
  lua_pushboolean(L, local);
  return 2;
}

// The remote: only with a hand at the knob inside this screen, as snd.tune. A script from the gallery starts nothing by itself.
int l_cmd(lua_State *L) {
  static const char *const kCmds[] = {"toggle", "play", "pause", "next", "prev", nullptr};
  const int k = luaL_checkoption(L, 1, nullptr, kCmds);
  LuaFx::charge(L, 500);
  lua_pushboolean(L, luaEffectsKnobHeld() && luaCmd(kCmds[k]));
  return 1;
}
int l_volume(lua_State *L) {
  const lua_Integer v = luaL_checkinteger(L, 1);
  LuaFx::charge(L, 50);
  lua_pushboolean(L, v >= 0 && v <= 100 && luaEffectsKnobHeld() && luaVolume((int)v));
  return 1;
}
int l_play(lua_State *L) {
  const lua_Integer i = luaL_checkinteger(L, 1);
  LuaFx::charge(L, 500);
  lua_pushboolean(L, i >= 1 && i <= kMaxSources && luaEffectsKnobHeld() && luaPlay((int)i));
  return 1;
}
}  // namespace

void mediaLuaOpen(lua_State *L, LuaPxCanvas *canvas) {
  static const luaL_Reg kFuncs[] = {{"now", l_now}, {"line", l_line}, {"art", l_art}, {"sources", l_sources}, {"source", l_source},
                                    {"cmd", l_cmd}, {"volume", l_volume}, {"play", l_play}, {nullptr, nullptr}};
  luaL_newlibtable(L, kFuncs);
  lua_pushlightuserdata(L, canvas);
  luaL_setfuncs(L, kFuncs, 1);
  lua_setglobal(L, "media");
}

#endif
