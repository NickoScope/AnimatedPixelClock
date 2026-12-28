#pragma once
// AviaRadar's data: the aircraft within 80 km of Cannes, straight from adsb.fi by the network broker. README.md here.
#include <ArduinoJson.h>
#include <stdint.h>

#if defined(SKY_ENABLED)
#if !defined(NET_BROKER_ENABLED)
#error "SKY_ENABLED needs NET_BROKER_ENABLED: adsb.fi is asked by the broker and by nobody else (src/net/net_broker.h)"
#endif
#if !defined(LUA_EFFECTS_ENABLED)
#error "SKY_ENABLED needs LUA_EFFECTS_ENABLED: the screen is a Lua effect (docs/aviaradar)"
#endif

void skyLoop();                          // loop(), every pass: asks only while a script reads `sky`, and 3 s after
void skyInfoJson(JsonObject out);        // /api/info's "sky"

struct lua_State;
void skyLuaOpen(lua_State *L);           // binds the global `sky`

// For sky_lua.cpp, the effect's task only. skyReader() takes the newest list, which stays still until it is called again.
struct SkyList;
const SkyList *skyReader(bool newest);
uint8_t skyState();
#endif
