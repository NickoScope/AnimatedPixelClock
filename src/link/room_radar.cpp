// See room_radar.h.
#include "room_radar.h"
#if defined(XIAO_LINK_ENABLED)
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <time.h>
#include "../debug/dbg_log.h"
#include "../sdfiles/sd_files.h"
#include "link.h"
#include "sense.h"
#include "seen_week.h"
extern "C" {
#include "../lua/vendor/lua/lauxlib.h"
#include "../lua/vendor/lua/lua.h"
}

namespace {
// Two that count the same week, to be compared: the radar, and the camera of the Sense, which sees movement only. A movement
// counts for kHoldS seconds, about as long as the radar itself holds on to somebody.
enum Eye { RADAR, CAMERA, kEyes };
const long kHoldS = 5;
struct Count { const char *file; SeenWeek *week; int seen; bool read; } s_count[kEyes] = {{"/radar/week.bin", nullptr, 0, false}, {"/radar/camera.bin", nullptr, 0, false}};      // week: PSRAM; written by loop(), read by the screens' task: single bytes
float s_motion = 0;
RoomSeen s_now = {false, false, -1, 0};
float s_moveE = 0, s_stillE = 0;
bool s_saw = false;
uint32_t s_sawMs = 0;
int32_t s_day = -1;                               // today, or -1 while there is no time
int s_piece = -1;                                 // the ten minutes that run; Count::seen: their seconds with somebody

int32_t dayNo(const struct tm &l) {               // of the calendar, not of the seconds: an hour more in autumn is no other day
  const int y = l.tm_year + 1900 - (l.tm_mon < 2), m = l.tm_mon < 2 ? l.tm_mon + 10 : l.tm_mon - 2;
  return 365 * y + y / 4 - y / 100 + y / 400 + (153 * m + 2) / 5 + l.tm_mday - 1 - 719468;
}
void readWeek(Count &c) {
  if (c.read || !sdCardIn()) return;
  c.read = true;
  size_t n = 0;
  char *b = sdFileRead(c.file, sizeof(SeenWeek), n);
  if (b && n == sizeof(SeenWeek)) {
    SeenWeek *w = reinterpret_cast<SeenWeek *>(b);
    if (w->whole()) {                             // what was counted before the card was read stays
      for (const SeenWeek::Day &x : c.week->d) if (x.no >= 0) for (int i = 0; i < SeenWeek::kPieces; i++) if (x.p[i] != SeenWeek::kNone && x.p[i] * 5 > w->seconds(x.no, i)) w->put(x.no, i, x.p[i] * 5);
      memcpy(c.week, w, sizeof *w);
      if (s_piece >= 0 && s_day >= 0) c.seen = max(c.seen, c.week->seconds(s_day, s_piece));
    }
  }
  heap_caps_free(b);
}
void writeWeek(const Count &c) {
  if (!c.read || !sdCardIn()) return;             // never over a week that was not read
  if (const char *e = sdFileReplace(c.file, reinterpret_cast<const uint8_t *>(c.week), sizeof *c.week)) dbgLogf("[radar] the week was not written: %s\n", e);
}
const SeenWeek *weekOf(lua_State *L, int arg) { return s_count[luaL_optinteger(L, arg, 0) == 1 ? CAMERA : RADAR].week; }

// ---- Lua: numbers and nothing else, as in src/presence/presence_lua.cpp
int l_now(lua_State *L) {                         // state (0 no radar, 1 nobody, 2 still, 3 moves), metres, seconds since, energies 0..100
  const RoomSeen r = roomRadar();
  const bool here = r.agoS >= 0 && r.agoS < 3;
  lua_pushinteger(L, !r.there ? 0 : !here ? 1 : r.moves ? 3 : 2);
  lua_pushnumber(L, r.m);
  lua_pushinteger(L, r.agoS);
  lua_pushnumber(L, s_moveE);
  lua_pushnumber(L, s_stillE);
  return 5;
}
int l_camera(lua_State *L) {                      // state (0 not watching, 1 quiet, 2 moves), how much of the view moves in %, seconds since
  const long ago = senseMovedS();
  lua_pushinteger(L, !senseWatching() ? 0 : ago >= 0 && ago < kHoldS ? 2 : 1);
  lua_pushnumber(L, s_motion);
  lua_pushinteger(L, ago);
  return 3;
}
int l_piece(lua_State *L) {                       // radar.piece(days back, 0..143[, 1 the camera's]) -> seconds of the 600, or nil
  const lua_Integer d = luaL_checkinteger(L, 1), i = luaL_checkinteger(L, 2);
  const SeenWeek *w = weekOf(L, 3);
  const int s = !w || s_day < 0 || d < 0 || d >= SeenWeek::kDays || i < 0 || i >= SeenWeek::kPieces ? -1 : w->seconds(s_day - (int32_t)d, (int)i);
  if (s < 0) lua_pushnil(L); else lua_pushinteger(L, s);
  return 1;
}
int l_total(lua_State *L) {                       // radar.total(days back[, 1 the camera's]) -> seconds, or nil
  const lua_Integer d = luaL_checkinteger(L, 1);
  const SeenWeek *w = weekOf(L, 2);
  const int s = !w || s_day < 0 || d < 0 || d >= SeenWeek::kDays ? -1 : w->total(s_day - (int32_t)d);
  if (s < 0) lua_pushnil(L); else lua_pushinteger(L, s);
  return 1;
}
int l_weekday(lua_State *L) {                     // 1 Monday .. 7 Sunday, so many days back; nil without a time
  const lua_Integer d = luaL_optinteger(L, 1, 0);
  if (s_day < 0 || d < 0 || d >= SeenWeek::kDays) lua_pushnil(L);
  else lua_pushinteger(L, (s_day - d + 3) % 7 + 1);          // day 0 of 1970 was a Thursday
  return 1;
}
}  // namespace

void roomRadarLuaOpen(lua_State *L) {
  static const luaL_Reg kFuncs[] = {{"now", l_now}, {"camera", l_camera}, {"piece", l_piece}, {"total", l_total}, {"weekday", l_weekday}, {nullptr, nullptr}};
  luaL_newlib(L, kFuncs);
  lua_setglobal(L, "radar");
}

RoomSeen roomRadar() { RoomSeen r = s_now; r.agoS = s_saw ? (long)((millis() - s_sawMs) / 1000) : -1; return r; }
long roomRadarToday(bool camera) { const SeenWeek *w = s_count[camera ? CAMERA : RADAR].week; return w && s_day >= 0 ? w->total(s_day) : -1; }

void roomRadarLoop(unsigned long ms) {
  static uint32_t at = 0;
  const uint32_t now = (uint32_t)ms;
  if (now - at < 1000) return;
  const int passed = now - at > 5000 ? 1 : (int)((now - at + 500) / 1000);
  at = now;
  for (Count &c : s_count) if (!c.week) {
    c.week = static_cast<SeenWeek *>(heap_caps_malloc(sizeof(SeenWeek), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!c.week) return;
    c.week->clear();
  }
  float here = 0, v = 0;
  s_now.there = linkPart("radar") && linkValue("radar", "here", here, 3000);
  if (!s_now.there) { s_saw = s_now.moves = false; s_moveE = s_stillE = 0; }        // what it saw before it was silent says nothing of now
  else {
    if (here > 0) { s_saw = true; s_sawMs = now; if (linkValue("radar", "dist", v, 3000)) s_now.m = v; }
    s_now.moves = linkValue("radar", "moves", v, 3000) && v > 0;
    s_moveE = linkValue("radar", "moveE", v, 3000) ? v : 0;
    s_stillE = linkValue("radar", "stillE", v, 3000) ? v : 0;
  }
  s_motion = senseWatching() && linkValue("camera", "motion", v, 3000) ? v : 0;
  const time_t t = time(nullptr);
  if (t < 1700000000) return;
  if (now > 40000) for (Count &c : s_count) readWeek(c);      // the start has enough to do
  struct tm l;
  localtime_r(&t, &l);
  const int32_t day = dayNo(l);
  const int piece = (l.tm_hour * 60 + l.tm_min) / 10;
  if (day != s_day || piece != s_piece) {
    if (s_piece >= 0) for (const Count &c : s_count) writeWeek(c);
    s_day = day; s_piece = piece;
    for (Count &c : s_count) c.seen = max(0, c.week->seconds(day, piece));      // a restart in the middle of it, or the hour that comes twice
  }
  const long moved = senseMovedS();
  const bool looks[kEyes] = {s_now.there, senseWatching()}, sees[kEyes] = {here > 0, moved >= 0 && moved < kHoldS};
  for (int i = 0; i < kEyes; i++) if (looks[i]) {
    if (sees[i]) s_count[i].seen += passed;
    s_count[i].week->put(s_day, s_piece, s_count[i].seen);
  }
}
#endif
