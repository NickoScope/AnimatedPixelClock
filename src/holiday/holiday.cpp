// Festive screens: see holiday.h.
#include "holiday.h"
#if defined(LUA_STORE_ENABLED)
#include <Arduino.h>
#include <ArduinoJson.h>
#include <WebServer.h>
#include "holiday_rule.h"
#include "holiday_page.h"
#include "../lua/lua_effects.h"
#include "../lua/lua_store.h"
#include "../debug/dbg_log.h"
#include "../web/web.h"
#include "../web/web_panel.h"

namespace {
constexpr uint32_t kAway = 10UL * 60 * 1000;
holiday::Day s_day[LUA_USER_MAX];
bool     s_has[LUA_USER_MAX];
uint8_t  s_count = 0;
bool     s_scanned = false;
holiday::Day s_newDay[LUA_USER_MAX];       // being read; s_day and s_has stay whole until all of them are
bool     s_newHas[LUA_USER_MAX];
int      s_at = -1;                // the next screen to read, or -1: not reading
uint8_t  s_newCount = 0;
uint32_t s_readMs = 0;
constexpr uint32_t kReadEvery = 250;
int      s_fx = -1;                // the effect whose time it is, or -1
long     s_left = holiday::kNone;
uint32_t s_awayUntil = 0, s_lookMs = 0;

// To open a file of the store takes LittleFS over 0.1 s on the panel, and 38 of them five seconds, in which loop() stood:
// the picture froze and the wire to the Sense lost its speed (2 January 2027). So one screen a turn, a quarter of a
// second apart. True when all are read.
bool readOne() {
  if (s_at < 0 || s_newCount != luaStoreCount()) { s_at = 0; s_newCount = luaStoreCount(); }
  if (s_at < s_newCount) {
    const uint8_t i = (uint8_t)s_at++;
    s_newHas[i] = false;
    File f = luaStoreOpen(i);
    char head[400];
    const int n = f ? f.read((uint8_t *)head, sizeof head) : 0;
    if (n > 0) s_newHas[i] = holiday::parse(head, (size_t)n, s_newDay[i]);
  }
  if (s_at < s_newCount) return false;
  for (uint8_t i = 0; i < LUA_USER_MAX; i++) { s_has[i] = i < s_newCount && s_newHas[i]; if (s_has[i]) s_day[i] = s_newDay[i]; }
  s_count = s_newCount;
  s_at = -1;
  return s_scanned = true;
}
bool fresh() { return s_scanned && s_count == luaStoreCount(); }
int base() { return (int)luaEffectCount() - (int)luaStoreCount(); }
void look() {
  const time_t now = time(nullptr);
  int best = -1;
  long left = holiday::kNone;
  if (now > 1700000000) for (uint8_t i = 0; i < s_count; i++) {
    if (!s_has[i]) continue;
    const long d = holiday::due(s_day[i], now);
    if (holiday::better(d, left)) { left = d; best = i; }
  }
  const int fx = best < 0 ? -1 : base() + best;
  if (fx != s_fx) { dbgLogf("[holiday] %s\n", fx < 0 ? "none is due" : "a festive screen has the panel"); s_awayUntil = 0; }
  s_fx = fx; s_left = left;
}
bool away() { return s_awayUntil && (int32_t)(millis() - s_awayUntil) < 0; }

void handleList() {
  while (!fresh()) readOne();      // the page asks: it waits for the whole list
  look();
  JsonDocument d(webJsonAllocator());
  d["success"] = true;
  d["slots"] = LUA_USER_MAX; d["used"] = luaStoreCount();
  d["room"] = luaStoreUploadRoom();
  const time_t now = time(nullptr);
  JsonArray a = d["list"].to<JsonArray>();
  for (uint8_t i = 0; i < s_count; i++) {
    if (!s_has[i]) continue;
    JsonObject o = a.add<JsonObject>();
    char stem[40] = "", name[LUA_STORE_NAME_CAP] = "";
    luaStoreStem(i, stem, sizeof stem); luaStoreName(i, name, sizeof name);
    o["i"] = base() + i; o["stem"] = stem; o["name"] = name;
    o["month"] = s_day[i].month; o["day"] = s_day[i].day; o["hour"] = s_day[i].hour; o["minute"] = s_day[i].minute;
    const long left = now > 1700000000 ? holiday::due(s_day[i], now) : holiday::kNone;
    o["due"] = left != holiday::kNone;
    if (left != holiday::kNone) o["left"] = left;
  }
  d["now"] = s_fx; d["away"] = away();
  String s; serializeJson(d, s);
  server.send(200, "application/json", s);
}
}  // namespace

void holidayRescan() { s_scanned = false; s_at = -1; s_lookMs = 0; }
void holidayTouch() { if (s_fx >= 0) s_awayUntil = (millis() + kAway) | 1; }
bool holidayHolds() { return s_fx >= 0 && luaEffectCurrent() == s_fx; }
int holidayLoop(bool busy) {
  const uint32_t now = millis();
  if (!fresh()) {
    if (now - s_readMs < kReadEvery) return -1;
    const bool whole = readOne();
    s_readMs = millis();
    if (!whole) return -1;
    s_lookMs = 0;
  }
  if (s_lookMs && now - s_lookMs < 1000) return -1;
  s_lookMs = now | 1;
  look();
  if (s_fx < 0 || busy || away() || luaEffectsTrying() || luaEffectCurrent() == s_fx) return -1;
  return s_fx;
}
void holidayWebBegin() {
  server.on("/holidays", HTTP_GET, []() { webSendPage(kHolidayPage); });
  server.on("/api/holidays", HTTP_GET, handleList);
}
#endif
