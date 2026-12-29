// See panel_lua.h.
#include "../sound/sound.h"
#include "panel_lua.h"

#if defined(PANEL_LUA_ENABLED)

#include <Arduino.h>
#include <LittleFS.h>
#include <dirent.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <mutex>
#include <new>
#include <time.h>

#include "../agent/errands.h"
#include "../agent/photo.h"
#include "../audio/audio_mic.h"
#include "../debug/dbg_log.h"
#include "../flightboard/flightboard.h"
#include "../link/lights.h"
#include "../link/link.h"
#include "../link/sense.h"
#include "../lua/lua_fx.h"
#include "../lua/lua_px.h"
#include "../market/market.h"
#include "../net/net_broker.h"
#include "../night/night_clock.h"
#include "../railboard/railboard.h"
#include "../sdfiles/sd_files.h"
#include "../util/psram_json.h"
#include "../util/psram_state.h"
#include "../yachtradar/yachtradar.h"

extern "C" {
#include "../lua/vendor/lua/lauxlib.h"
#include "../lua/vendor/lua/lua.h"
}

extern bool httpForceYachtRadar;                                  // main.cpp: the page YACHTS is up

namespace {
std::mutex s_lock;                                                // held for a pointer or a word, never while Lua may throw

// ---------------------------------------------------------------- the topics
enum Topic : uint8_t { ROOM, YACHTS, TRAINS, FLIGHTS, MARKETS, ERRANDS, PHOTOS, MIC, TOPICS };
const char *const kTopic[TOPICS + 1] = {"room", "yachts", "trains", "flights", "markets", "errands", "photos", "mic", nullptr};
const uint16_t kEveryMs[TOPICS] = {1000, 2000, 2000, 5000, 3000, 5000, 60000, 40};
const uint32_t kStillMs = 3000;                                   // asked for within that: somebody reads it

struct Slot {
  JsonDocument *mail, *mine;                                      // loop()'s newest, not yet taken; the one the screen has
  uint32_t mailMs, mineMs;                                        // when each was true
  uint32_t wantMs, builtMs;
  bool told;                                                      // `mine` is already a table of this Lua state
};
PSRAM_ARRAY(Slot, s_slot, [TOPICS]);
bool s_yachts = false;                                            // the yachts are asked for because of us

bool wanted(uint8_t t) { const uint32_t w = s_slot[t].wantMs; return w && millis() - w < kStillMs; }
JsonDocument *newDoc() { void *p = heap_caps_malloc(sizeof(JsonDocument), MALLOC_CAP_SPIRAM); return p ? new (p) JsonDocument(psramJson()) : nullptr; }
void freeDoc(JsonDocument *d) { if (d) { d->~JsonDocument(); heap_caps_free(d); } }

void put(JsonObject o, const char *k, const char *part, const char *key) { float v; if (linkValue(part, key, v, 60000) && !isnan(v)) o[k] = v; }
void copy(JsonObject to, JsonObjectConst from, std::initializer_list<const char *> keys) { for (const char *k : keys) if (!from[k].isNull()) to[k] = from[k]; }
void clockOf(JsonObject o, const char *k, uint32_t t) {           // the panel's own local time
  if (!t) return;
  const time_t at = (time_t)t; struct tm l; char b[6];
  localtime_r(&at, &l); strftime(b, sizeof b, "%H:%M", &l); o[k] = String(b);
}

// ---- what each module holds, as a screen wants it. false: nothing yet
bool build(uint8_t t, JsonObject o, uint32_t &ageS) {
  switch (t) {
  case ROOM:
    put(o, "temp", "i2c", "temp"); put(o, "humidity", "i2c", "hum"); put(o, "hpa", "i2c", "press"); put(o, "air", "i2c", "air");
    put(o, "light", "camera", "light"); put(o, "motion", "camera", "motion");
    return o.size() > 0;
#if defined(YACHTRADAR_ENABLED)
  case YACHTS: {
    JsonDocument d(psramJson());
    yachtRadarStatusJson(d.to<JsonObject>());
    if (d["age"].isNull()) return false;
    ageS = d["age"];
    copy(o, d.as<JsonObjectConst>(), {"portName", "kind", "count", "heard"});
    JsonArray l = o["list"].to<JsonArray>();
    for (JsonObjectConst v : d["vessels"].as<JsonArrayConst>()) copy(l.add<JsonObject>(), v, {"name", "km", "x", "y", "cog", "sog", "len"});
    return true;
  }
#endif
#if defined(RAILBOARD_ENABLED)
  case TRAINS: {
    JsonDocument d(psramJson());
    railboardStatusJson(d.to<JsonObject>());
    o["station"] = d["station"];
    const time_t now = time(nullptr);
    bool any = false;
    for (const char *side : {"dep", "arr"}) {
      JsonObjectConst b = d[side];
      if (!(b["have"] | false)) continue;
      any = true;
      ageS = b["rx"] | 0;
      JsonArray l = o[side].to<JsonArray>();
      for (JsonObjectConst r : b["rows"].as<JsonArrayConst>()) {
        JsonObject x = l.add<JsonObject>();
        const uint32_t plan = r["t"] | 0u, due = r["x"] | 0u;
        clockOf(x, "time", plan); clockOf(x, "due", due);
        x["min"] = (int)(((int64_t)(due ? due : plan) - now) / 60);
        x["to"] = r["n"]; x["platform"] = r["p"]; x["state"] = r["st"];
      }
    }
    return any;
  }
#endif
#if defined(FLIGHTBOARD_ENABLED)
  case FLIGHTS: {
    JsonDocument d(psramJson());
    flightboardStatusJson(d.to<JsonObject>());
    if (!(d["have"] | false)) return false;
    ageS = d["age"] | 0;
    copy(o, d.as<JsonObjectConst>(), {"name", "dir"});
    JsonArray l = o["list"].to<JsonArray>();
    for (JsonObjectConst r : d["rows"].as<JsonArrayConst>()) {
      JsonObject x = l.add<JsonObject>();
      x["time"] = r["tm"]; x["flight"] = r["fn"]; x["city"] = r["cy"]; x["code"] = r["ct"]; x["state"] = r["w"];
    }
    return true;
  }
#endif
#if defined(MARKET_ENABLED)
  case MARKETS: {                                                 // quotes and indices; the owner's own portfolio is nobody's picture
    const market::Model &m = market::model();
    JsonArray q = o["quotes"].to<JsonArray>();
    for (uint8_t i = 0; m.live.have && i < m.live.n; i++) {
      const market::Quote &v = m.live.q[i];
      JsonObject x = q.add<JsonObject>();
      x["sym"] = (const char *)v.sym; x["last"] = v.last; if (v.hasDay) x["day"] = v.day * 100; x["state"] = market::kExStateKeys[v.state < market::X_COUNT ? v.state : 0];
    }
    JsonArray l = o["indices"].to<JsonArray>();
    for (uint8_t i = 0; i < m.nIdx && i < 4; i++) {
      static const uint8_t kFirst[] = {market::P_1M, market::P_3M, market::P_YTD, market::P_6M, market::P_1Y, market::P_MTD, market::P_WTD, market::P_3Y, market::P_5Y, market::P_10Y, market::P_MAX};
      int w = -1;                                                 // the window the panel has, a month if it can be
      for (const uint8_t k : kFirst) if (w < 0 && m.idx[i].p[k].have) w = k;
      if (w < 0) continue;
      const market::Series &s = m.idx[i].p[w];
      JsonObject x = l.add<JsonObject>();
      x["name"] = (const char *)m.idx[i].name; x["last"] = s.last; x["change"] = s.chg * 100; x["window"] = market::kPresetKeys[w];
      JsonArray p = x["line"].to<JsonArray>();                    // 0..255, evenly over the month
      for (int k = 0; k < market::kPoints; k += 2) p.add(s.pts[k] >> 8);
    }
    const time_t now = time(nullptr);
    if (m.live.have && now > (time_t)m.live.ts) ageS = (uint32_t)(now - m.live.ts);
    return q.size() || l.size();
  }
#endif
  case ERRANDS: errandsNext(o["list"].to<JsonArray>()); return true;
#if defined(AUDIO_MIC_ENABLED)
  case MIC: {
    static audiodsp::Frame *room = nullptr;                       // PSRAM: 800 B
    static uint32_t beats = 0;
    uint8_t far[32];
#if defined(SOUND_ENABLED)
    if (!audioMicChosen()) {                                      // what the panel plays, not the room
      static float was = 0;
      SoundLevels l;
      if (!soundLevels(l)) return false;
      JsonArray b = o["bands"].to<JsonArray>();
      for (const float v : l.band) b.add(v);
      o["bass"] = l.bass; o["mid"] = l.mid; o["treble"] = l.treble; o["beat"] = l.beat > .5f && was <= .5f;
      was = l.beat;
      return true;
    }
#endif
    if (audioRemoteBands(far)) {                                  // the microphone of the Sense: its bands, and from them the rest
      static float mean = 0;
      float s[3] = {0, 0, 0};
      JsonArray b = o["bands"].to<JsonArray>();
      for (int i = 0; i < 32; i++) { const float v = far[i] / 255.f; b.add(v); s[i < 8 ? 0 : i < 24 ? 1 : 2] += v; }
      const float bass = s[0] / 8;
      o["bass"] = bass; o["mid"] = s[1] / 16; o["treble"] = s[2] / 8; o["beat"] = bass > .25f && bass > mean * 1.35f;
      mean += (bass - mean) * .12f;
      return true;
    }
    if (!room) { void *p = heap_caps_malloc(sizeof *room, MALLOC_CAP_SPIRAM); if (p) room = new (p) audiodsp::Frame(); }
    if (!room || !audioSnapshot(*room)) return false;
    const audiodsp::Frame &f = *room;
    o["db"] = f.levelDb; o["bass"] = f.bass; o["mid"] = f.mid; o["treble"] = f.treble; o["bpm"] = f.bpm; o["beat"] = f.beats != beats;
    beats = f.beats;
    JsonArray b = o["bands"].to<JsonArray>();
    for (const float v : f.level) b.add(v);
    return true;
  }
#endif
  default: return false;
  }
}

void post(uint8_t t, JsonDocument *d, uint32_t ms) {
  JsonDocument *old;
  { std::lock_guard<std::mutex> g(s_lock); old = s_slot[t].mail; s_slot[t].mail = d; s_slot[t].mailMs = ms; }
  freeDoc(old);
}

// ---------------------------------------------------------------- the photographs of the card, on the network's own task
const int W = LUA_PX_W, H = LUA_PX_H, kNames = 200;
struct Photos {
  char    (*name)[64];                                            // /photos, the newest last by their names: they begin with the date
  int      n;
  uint8_t *rgb;                                                   // W x H, what `have` is
  volatile int want, have, bad;                                   // 1..n, 0 none
  volatile bool list, listed, busy;
};
PSRAM_OBJECT(Photos, ph);

int byName(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }
void photoList() {
  if (!ph.name) ph.name = (char(*)[64])heap_caps_malloc(kNames * 64, MALLOC_CAP_SPIRAM);
  int n = 0;
  if (ph.name && sdCardIn()) if (DIR *d = opendir((String(sdRoot()) + "/photos").c_str())) {
    while (dirent *e = readdir(d)) {
      const char *x = strrchr(e->d_name, '.');
      if (e->d_type == DT_DIR || !x || (strcasecmp(x, ".jpg") && strcasecmp(x, ".jpeg")) || strlen(e->d_name) > 63) continue;
      if (n == kNames) { memmove(ph.name[0], ph.name[1], (kNames - 1) * 64); n--; }
      strcpy(ph.name[n++], e->d_name);
    }
    closedir(d);
    qsort(ph.name, n, 64, byName);
  }
  { std::lock_guard<std::mutex> g(s_lock); ph.n = n; }
  JsonDocument *d = newDoc();
  if (!d) return;
  (*d)["count"] = n;
  JsonArray l = (*d)["names"].to<JsonArray>();
  for (int i = 0; i < n; i++) l.add((const char *)ph.name[i]);
  post(PHOTOS, d, millis());
}
void photoRead(int i) {
  bool ok = false;
  uint8_t *file = nullptr;
  uint16_t *p = nullptr;
  int w = 0, h = 0;
  if (!ph.rgb) ph.rgb = (uint8_t *)heap_caps_malloc(W * H * 3, MALLOC_CAP_SPIRAM);
  if (FILE *f = ph.rgb && i <= ph.n ? fopen((String(sdRoot()) + "/photos/" + ph.name[i - 1]).c_str(), "rb") : nullptr) {
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    rewind(f);
    if (n > 0 && n < 3000000) file = (uint8_t *)heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
    ok = file && fread(file, 1, n, f) == (size_t)n && photoOpen(file, n, 512, p, w, h);
    fclose(f);
  }
  if (ok) {                                                       // to cover the screen, the middle of it; each point the mean of its square
    const float k = fminf((float)w / W, (float)h / H), x0 = (w - W * k) / 2, y0 = (h - H * k) / 2;
    ph.have = 0;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      const int xa = (int)(x0 + x * k), ya = (int)(y0 + y * k), xb = max(xa + 1, min(w, (int)(x0 + (x + 1) * k))), yb = max(ya + 1, min(h, (int)(y0 + (y + 1) * k)));
      uint32_t r = 0, g = 0, b = 0, c = 0;
      for (int v = ya; v < yb; v++) for (int u = xa; u < xb; u++) { const uint16_t q = p[v * w + u]; r += q >> 11; g += q >> 5 & 63; b += q & 31; c++; }
      uint8_t *o = ph.rgb + (y * W + x) * 3;
      o[0] = r * 255 / (31 * c); o[1] = g * 255 / (63 * c); o[2] = b * 255 / (31 * c);
    }
    ph.have = i;
  } else ph.bad = i;
  heap_caps_free(p); heap_caps_free(file);
}
void photoJob(void *) {
  if (ph.list) { photoList(); ph.list = false; ph.listed = true; }
  const int i = ph.want;
  if (i && ph.listed && i != ph.have && i != ph.bad) photoRead(i);
  ph.busy = false;
}

// ---------------------------------------------------------------- a screen's own memory
const int kKeys = 24, kKeyLen = 24, kTextLen = 200;
struct Memory { char name[40], oldName[40]; JsonDocument *d, *old; volatile bool ask, there; bool dirty, file; uint32_t dirtyMs; };
PSRAM_OBJECT(Memory, mem);
String keepFile(const char *n) { return String("/lua_keep/") + n + ".json"; }
void keepWrite(const String &n, const String &s) {
  LittleFS.mkdir("/lua_keep");
  const String to = keepFile(n.c_str()), part = to + ".part";
  File f = LittleFS.open(part, "w");
  const bool ok = f && f.print(s) == s.length();
  if (f) f.close();
  if (!ok || !LittleFS.rename(part, to)) dbgLogf("[panel] the memory of %s was not written\n", n.c_str());
}
void keepLoop(uint32_t now) {
  String n, s;
  if (mem.old) {                                                  // of the screen before, which left before it was written
    JsonDocument *d;
    { std::lock_guard<std::mutex> g(s_lock); d = mem.old; mem.old = nullptr; n = mem.oldName; }
    serializeJson(*d, s);
    freeDoc(d);
    keepWrite(n, s);
  }
  if (mem.ask) {
    { std::lock_guard<std::mutex> g(s_lock); n = mem.name; }
    JsonDocument *d = newDoc();
    if (d) {
      File f = mem.file && LittleFS.exists(keepFile(n.c_str())) ? LittleFS.open(keepFile(n.c_str()), "r") : File();
      if (!f || deserializeJson(*d, f) || !d->is<JsonObject>()) d->to<JsonObject>();
    }
    std::lock_guard<std::mutex> g(s_lock);
    freeDoc(mem.d);
    mem.d = d; mem.ask = false; mem.there = true;
  }
  if (mem.dirty && now - mem.dirtyMs > 5000) {
    s = "";
    { std::lock_guard<std::mutex> g(s_lock);
      mem.dirty = false;
      if (!mem.file || !mem.d) return;
      n = mem.name; serializeJson(*mem.d, s); }
    keepWrite(n, s);
  }
}

// ---------------------------------------------------------------- the strip
struct Wish { int effect, rgb, rgb2, bright, speed; };
struct Light { Wish w; uint32_t saidMs, litMs; bool fresh, may; };
PSRAM_OBJECT(Light, li);
void lightLoop(uint32_t now) {
  li.may = linkPart("leds") && (senseAuto() & AUTO_EVENTS) && !nightHolds();
  if (!li.saidMs || now - li.saidMs > 1500 || !li.may || (!li.fresh && now - li.litMs < 1500)) return;
  LightWish w;
  { std::lock_guard<std::mutex> g(s_lock); w.effect = li.w.effect; w.rgb = li.w.rgb; w.rgb2 = li.w.rgb2; w.bright = li.w.bright; w.speed = li.w.speed; li.fresh = false; }
  li.litMs = now;
  String said;
  senseLightFor(w, nullptr, 3, said);                             // said again while the screen says it; then the owner's own light comes back
}

// ================================================================ Lua, on the effect's task
int s_cache = LUA_NOREF;                                          // {topic = table} of this state
LuaPxCanvas *s_canvas = nullptr;
bool s_waited = false;                                            // for the memory, in this showing

void pushJson(lua_State *L, JsonVariantConst v, int deep) {
  if (v.is<JsonObjectConst>() && deep < 5) {
    luaL_checkstack(L, 3, nullptr);
    lua_createtable(L, 0, (int)v.size());
    for (JsonPairConst p : v.as<JsonObjectConst>()) { pushJson(L, p.value(), deep + 1); lua_setfield(L, -2, p.key().c_str()); }
  } else if (v.is<JsonArrayConst>() && deep < 5) {
    luaL_checkstack(L, 3, nullptr);
    lua_createtable(L, (int)v.size(), 0);
    int i = 0;
    for (JsonVariantConst x : v.as<JsonArrayConst>()) { pushJson(L, x, deep + 1); lua_rawseti(L, -2, ++i); }
  } else if (v.is<bool>()) lua_pushboolean(L, v.as<bool>());
  else if (v.is<int>()) lua_pushinteger(L, v.as<int>());
  else if (v.is<float>()) lua_pushnumber(L, (lua_Number)v.as<float>());
  else if (v.is<const char *>()) lua_pushstring(L, v.as<const char *>());
  else lua_pushnil(L);
}

int l_get(lua_State *L) {
  const int t = luaL_checkoption(L, 1, nullptr, kTopic);
  Slot &s = s_slot[t];
  const uint32_t now = millis();
  s.wantMs = now ? now : 1;
  JsonDocument *old = nullptr;
  if (s.mail) {
    std::lock_guard<std::mutex> g(s_lock);
    old = s.mine; s.mine = s.mail; s.mineMs = s.mailMs; s.mail = nullptr; s.told = false;
  }
  freeDoc(old);
  if (!s.mine) return 0;
  lua_rawgeti(L, LUA_REGISTRYINDEX, s_cache);
  if (!s.told) {                                                  // once for each new one; between them the screen gets the same table
    LuaFx::charge(L, 200 + (uint32_t)measureJson(*s.mine) / 4);
    pushJson(L, s.mine->as<JsonVariantConst>(), 0);
    lua_setfield(L, -2, kTopic[t]);
    s.told = true;
  }
  lua_getfield(L, -1, kTopic[t]);
  lua_pushnumber(L, (lua_Number)(now - s.mineMs) / 1000);
  return 2;
}

int l_keep(lua_State *L) {
  size_t kn = 0, vn = 0;
  const char *k = luaL_checklstring(L, 1, &kn);
  luaL_argcheck(L, kn > 0 && kn <= kKeyLen, 1, "a name of 1 to 24 letters");
  const bool set = lua_gettop(L) >= 2;
  const int type = set ? lua_type(L, 2) : LUA_TNIL;
  luaL_argcheck(L, !set || type == LUA_TNIL || type == LUA_TBOOLEAN || type == LUA_TNUMBER || type == LUA_TSTRING, 2, "a number, a string, true, false or nil");
  const char *text = type == LUA_TSTRING ? lua_tolstring(L, 2, &vn) : nullptr;
  luaL_argcheck(L, vn <= kTextLen, 2, "a string of 200 bytes at the most");
  if (!mem.there && !s_waited) { s_waited = true; for (int i = 0; i < 80 && !mem.there; i++) vTaskDelay(pdMS_TO_TICKS(10)); }     // loop() reads the file: once
  static char out[kTextLen + 1];                                  // this task's only
  enum { NIL, BOOL, INT, NUM, TEXT, FULL } what = NIL;
  int whole = 0;
  float num = 0;
  {
    std::lock_guard<std::mutex> g(s_lock);
    if (mem.there && mem.d) {
      JsonObject o = mem.d->as<JsonObject>();
      if (set) {
        if (type != LUA_TNIL && o[k].isNull() && o.size() >= (size_t)kKeys) what = FULL;
        else {
          bool same = false;
          if (type == LUA_TNIL) { same = o[k].isNull(); o.remove(k); }
          else if (type == LUA_TBOOLEAN) { const bool v = lua_toboolean(L, 2); same = o[k].is<bool>() && o[k].as<bool>() == v; o[String(k)] = v; }
          else if (text) { same = o[k].is<const char *>() && !strcmp(o[k].as<const char *>(), text); if (!same) o[String(k)] = String(text); }
          else if (lua_isinteger(L, 2)) { const int v = (int)lua_tointeger(L, 2); same = o[k].is<int>() && o[k].as<int>() == v; o[String(k)] = v; }
          else { const float v = (float)lua_tonumber(L, 2); same = !o[k].is<int>() && o[k].is<float>() && o[k].as<float>() == v; o[String(k)] = v; }
          if (!same && !mem.dirty) { mem.dirty = true; mem.dirtyMs = millis(); }
        }
      }
      if (what != FULL) {
        JsonVariantConst v = o[k];
        if (v.is<bool>()) { what = BOOL; whole = v.as<bool>(); }
        else if (v.is<int>()) { what = INT; whole = v.as<int>(); }
        else if (v.is<float>()) { what = NUM; num = v.as<float>(); }
        else if (v.is<const char *>()) { what = TEXT; strlcpy(out, v.as<const char *>(), sizeof out); }
      }
    }
  }
  if (what == FULL) return luaL_error(L, "panel.keep: 24 names at the most");
  if (what == BOOL) lua_pushboolean(L, whole);
  else if (what == INT) lua_pushinteger(L, whole);
  else if (what == NUM) lua_pushnumber(L, (lua_Number)num);
  else if (what == TEXT) lua_pushstring(L, out);
  else lua_pushnil(L);
  return 1;
}

int colour(lua_State *L, const char *r, const char *g, const char *b) {
  int c[3], n = 0;
  for (const char *k : {r, g, b}) {
    lua_getfield(L, 1, k);
    const lua_Number v = lua_tonumber(L, -1);
    if (!lua_isnil(L, -1)) c[n] = v < 0 ? 0 : v > 255 ? 255 : (int)v; else c[n] = -1;
    n++; lua_pop(L, 1);
  }
  return c[0] < 0 && c[1] < 0 && c[2] < 0 ? -1 : max(c[0], 0) << 16 | max(c[1], 0) << 8 | max(c[2], 0);
}
int percent(lua_State *L, const char *k) {
  lua_getfield(L, 1, k);
  const int v = lua_isnil(L, -1) ? -1 : (int)lua_tonumber(L, -1);
  lua_pop(L, 1);
  return v < 0 ? -1 : v > 100 ? 100 : v;
}
int l_light(lua_State *L) {
  luaL_checktype(L, 1, LUA_TTABLE);
  Wish w = {lights::byName("solid"), colour(L, "r", "g", "b"), colour(L, "r2", "g2", "b2"), percent(L, "bright"), percent(L, "speed")};
  lua_getfield(L, 1, "effect");
  if (const char *e = lua_tostring(L, -1)) {
    w.effect = lights::byName(e);
    if (w.effect < 0 || w.effect == lights::OWN) return luaL_error(L, "panel.light: there is no effect \"%s\"", e);
  }
  lua_pop(L, 1);
  {
    std::lock_guard<std::mutex> g(s_lock);
    if (memcmp(&w, &li.w, sizeof w)) { li.w = w; li.fresh = true; }
    li.saidMs = millis() | 1;
  }
  lua_pushboolean(L, li.may);
  return 1;
}

int l_photo(lua_State *L) {
  const lua_Integer i = luaL_checkinteger(L, 1);
  const lua_Number a = luaL_optnumber(L, 2, 1);
  s_slot[PHOTOS].wantMs = millis() | 1;
  if (i < 1 || (ph.listed && i > ph.n)) { lua_pushboolean(L, 0); return 1; }
  ph.want = (int)i;
  if (ph.have != (int)i) { lua_pushboolean(L, 0); return 1; }
  LuaFx::charge(L, 3000);
  const int q = a <= 0 ? 0 : a >= 1 ? 256 : (int)(a * 256);
  uint8_t *c = s_canvas->rgb;
  for (int k = 0; k < W * H * 3; k++) c[k] = (uint8_t)(c[k] + ((ph.rgb[k] - c[k]) * q >> 8));
  lua_pushboolean(L, 1);
  return 1;
}

const luaL_Reg kFuncs[] = {{"get", l_get}, {"keep", l_keep}, {"light", l_light}, {"photo", l_photo}, {nullptr, nullptr}};
}  // namespace

void panelLuaOpen(lua_State *L, const char *screen, LuaPxCanvas *canvas) {
  s_canvas = canvas;
  s_waited = false;
  for (int t = 0; t < TOPICS; t++) s_slot[t].told = false;
  if (*screen == '=') screen++;
  if (strcmp(screen, mem.name)) {                                 // another screen's memory: loop() writes the old and reads the new
    JsonDocument *gone = nullptr;
    std::unique_lock<std::mutex> g(s_lock);
    if (mem.dirty && mem.file && mem.d) { gone = mem.old; mem.old = mem.d; strlcpy(mem.oldName, mem.name, sizeof mem.oldName); mem.d = nullptr; }
    mem.dirty = false;
    strlcpy(mem.name, screen, sizeof mem.name);
    mem.file = strcmp(screen, "upload") && strcmp(screen, "answer");      // a trial and an answer's picture leave nothing behind
    // A trial runs while loop() waits for its end: its memory is made here, empty.
    if (!mem.file) { JsonDocument *was = mem.d; mem.d = newDoc(); if (mem.d) mem.d->to<JsonObject>(); mem.there = true; mem.ask = false; g.unlock(); freeDoc(was); }
    else { mem.there = false; mem.ask = true; g.unlock(); }
    freeDoc(gone);
  }
  lua_newtable(L);
  s_cache = luaL_ref(L, LUA_REGISTRYINDEX);
  luaL_newlib(L, kFuncs);
  lua_setglobal(L, "panel");
}

bool panelLuaHears() { return wanted(MIC); }

void panelLuaLoop() {
  const uint32_t now = millis();
  keepLoop(now);
  lightLoop(now);
#if defined(YACHTRADAR_ENABLED)
  if (wanted(YACHTS) != s_yachts) {                               // Pelyr is asked while a screen reads them, as while the page is up
    s_yachts = !s_yachts;
    if (s_yachts) yachtRadarBegin(); else if (!httpForceYachtRadar) yachtRadarStop();
  }
#endif
  if (!ph.busy && wanted(PHOTOS)) {
    if (!ph.listed || now - s_slot[PHOTOS].builtMs > kEveryMs[PHOTOS]) { ph.list = true; s_slot[PHOTOS].builtMs = now; ph.bad = 0; }
    if (ph.list || (ph.want && ph.want != ph.have && ph.want != ph.bad)) { ph.busy = true; if (!nbRunLong(photoJob, nullptr)) ph.busy = false; }
  }
  for (uint8_t t = 0; t < TOPICS; t++) {                          // one a turn: the picture does not wait
    if (t == PHOTOS || !wanted(t) || (s_slot[t].builtMs && now - s_slot[t].builtMs < kEveryMs[t])) continue;
    s_slot[t].builtMs = now | 1;
    JsonDocument *d = newDoc();
    uint32_t age = 0;
    if (d && build(t, d->to<JsonObject>(), age) && !d->overflowed()) post(t, d, now - age * 1000);
    else freeDoc(d);
    break;
  }
}

void panelLuaJson(JsonObject o) {
  JsonArray a = o["reads"].to<JsonArray>();
  for (int t = 0; t < TOPICS; t++) if (wanted(t)) a.add(kTopic[t]);
  o["photos"] = ph.n; o["photo"] = (int)ph.have; o["memory"] = mem.name;
}

#endif  // PANEL_LUA_ENABLED
