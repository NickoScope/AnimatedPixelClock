// The global `sky`, bound by lua_fx.cpp before the chunk runs. The contract is at the head of docs/aviaradar/aviaradar.lua.
// rev() takes the newest list; age() and planes() answer from that same one, so the three always belong together.
#include "sky.h"

#if defined(SKY_ENABLED)

#include <Arduino.h>
#include "sky_model.h"

extern "C" {
#include "../lua/vendor/lua/lauxlib.h"
#include "../lua/vendor/lua/lua.h"
}

namespace {
int l_state(lua_State *L) { skyReader(false); lua_pushinteger(L, skyState()); return 1; }
int l_rev(lua_State *L) { lua_pushinteger(L, (lua_Integer)skyReader(true)->rev); return 1; }
int l_age(lua_State *L) {
  const SkyList *l = skyReader(false);
  lua_pushnumber(L, l->rev ? (lua_Number)(millis() - l->atMs) / 1000 : 0);
  return 1;
}
void str(lua_State *L, const char *k, const char *v) { if (v && *v) { lua_pushstring(L, v); lua_setfield(L, -2, k); } }
void num(lua_State *L, const char *k, lua_Integer v) { lua_pushinteger(L, v); lua_setfield(L, -2, k); }
int l_planes(lua_State *L) {
  const SkyList *l = skyReader(false);
  lua_createtable(L, l->n, 0);
  for (int i = 0; i < l->n; i++) {
    const SkyPlane &p = l->p[i];
    lua_createtable(L, 0, 15);
    str(L, "hex", p.hex); str(L, "call", p.call); str(L, "type", p.type); str(L, "squawk", p.squawk);
    str(L, "kind", skyKindName(p.kind)); str(L, "who", p.who);
    lua_pushnumber(L, (lua_Number)p.lat); lua_setfield(L, -2, "lat");
    lua_pushnumber(L, (lua_Number)p.lon); lua_setfield(L, -2, "lon");
    if (p.track >= 0) num(L, "track", p.track);
    if (p.kmh >= 0) num(L, "kmh", p.kmh);
    if (p.alt != SKY_NO_ALT) num(L, "alt", p.alt);
    num(L, "climb", p.climb);
    if (p.heli) { lua_pushboolean(L, 1); lua_setfield(L, -2, "heli"); }
    if (p.emergency) { lua_pushboolean(L, 1); lua_setfield(L, -2, "emergency"); }
    lua_rawseti(L, -2, i + 1);
  }
  return 1;
}
const luaL_Reg kFuncs[] = {{"state", l_state}, {"rev", l_rev}, {"age", l_age}, {"planes", l_planes}, {nullptr, nullptr}};
}  // namespace

void skyLuaOpen(lua_State *L) {
  luaL_newlib(L, kFuncs);
  lua_setglobal(L, "sky");
}

#endif  // SKY_ENABLED
