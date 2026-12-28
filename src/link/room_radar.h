#pragma once
// ============================================================
// room_radar.h - is somebody in the room: the LD2410 on the Sense, and its week
// ============================================================
// The Sense says once a second what the radar sees (xiao/src/radar.cpp). Here it is remembered: when somebody was last seen, and
// for how long in each ten minutes of the last seven days (seen_week.h), on the card in /radar/week.bin, written every ten
// minutes. The Sense's camera, when it watches (/sense), counts beside it in /radar/camera.bin: movement only, so less. Lua reads it as `radar` (the screen RADAR, tools/luasim/scripts/radar.lua), the agent in its devices.
#if defined(XIAO_LINK_ENABLED)
struct lua_State;
struct RoomSeen { bool there, moves; long agoS; float m; };
void roomRadarLoop(unsigned long now);            // loop()
RoomSeen roomRadar();                             // there: a radar answers; agoS: since it saw somebody, -1 never yet; m: how far then
long roomRadarToday(bool camera = false);         // seconds somebody was here since midnight, -1: nobody looked; camera: by its movement
void roomRadarLuaOpen(lua_State *L);
#endif
