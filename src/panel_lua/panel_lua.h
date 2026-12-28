#pragma once
// The global `panel` of a screen: what the panel knows and has besides drawing (px) and sound (snd). README.md here.
//
//   panel.get(topic) -> table, seconds since, or nil      room yachts trains flights markets errands photos mic
//   panel.keep(key[, value]) -> value                     a screen's own memory, over restarts
//   panel.light{effect=, r=, g=, b=, r2=, g2=, b2=, bright=, speed=} -> true, or false when it may not
//   panel.photo(n[, a]) -> true once it is on the canvas
//
// A screen asks and never waits: what a module holds is copied by loop(), only while somebody asks, and handed over whole.
// Nothing here sends a request that costs money, opens the network to a script, or removes anything.
#include <ArduinoJson.h>
#if defined(PANEL_LUA_ENABLED)
#if !defined(XIAO_LINK_ENABLED) || !defined(AGENT_ENABLED) || !defined(LUA_EFFECTS_ENABLED) || !defined(NET_BROKER_ENABLED)
#error "PANEL_LUA_ENABLED needs the agent's build: XIAO_LINK_ENABLED, AGENT_ENABLED, LUA_EFFECTS_ENABLED, NET_BROKER_ENABLED"
#endif
struct lua_State;
struct LuaPxCanvas;
void panelLuaOpen(lua_State *L, const char *screen, LuaPxCanvas *canvas);      // before the chunk runs; screen: its name in the store
void panelLuaLoop();                     // loop(), every pass
bool panelLuaHears();                    // a screen reads "mic": the microphones are wanted
void panelLuaJson(JsonObject o);         // /api/info
#endif
