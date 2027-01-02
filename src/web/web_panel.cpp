// The portal's Panel group: JSON routes.
//
// Every route answers GET with its state and POST with a JSON body that changes
// it, then answers with the new state. A POST is validated whole before any of
// it is applied, and out-of-range input is refused with 400, never clamped.
// CORS and {"success":...} as the other /api handlers. No route reports a broker
// host, a user, a password or a key - only whether one is stored.
//
//   GET  /api/panel         now, carousel, pages, styles, time
//   POST /api/panel         {"show":{"page":i[,"card":"name"]}} | {"style":id}
//                           | {"enable":{"key":"world","on":false}}
//                           | {"carousel":{"enabled":b,"idleS":n,"slotS":n,"allStyles":b,"order":"name"|"made"}}
//   GET  /api/flightboard   airport (id), dir, side, airports [{id, code, iata, name, tz,
//                           kind builtin|custom}], limits, board {times airport|home-assistant,
//                           tz, clock, cue, utcOffset, ...}, direct {key, state, budget,
//                           bounds, usage, lists, last, sample}, tracked [...], mqtt
//   POST /api/flightboard   {"airport":id,"dir":"arr"|"dep"|"alt"} and at most one of
//                           {"add":{"icao":"KJFK","iata":"JFK","name":"NEW YORK",
//                           "tz":"America/New_York"[,"select":true]}} | {"remove":id}
//                           | {"track":"AF7301"} | {"untrack":"AF7301"}
//                           | {"budget":{"floor_min":5..240,"day_cap":0..1000,"month_cap":0..20000}}
//                           400 names the field; 409 a full list, a code already listed,
//                           a flight already tracked; 404 untrack of a flight not tracked.
//                           (src/flightboard/fb_settings.h, aero_direct.h)
//   GET  /api/railboard     station, what is showing, lists, Home Assistant status, config, mqtt
//   POST /api/railboard     {"crs":"GLD"} | {"diag":b} | {"reset":true}
//                           | {"config":{"rows":1..8,"switch_s":3..600,"level":10..100,
//                           "stale_s":30..3600,"due_min":0..15,"clock_seconds":b,
//                           "row_color"|"head_color"|"due_color":"amber"|"yellow"|
//                           "orange"|"white"|"green"|"cyan"}}   (src/railboard/rb_settings.h)
//   GET  /api/worldclock    mask, cities [{id, kind builtin|custom|auto, name, lat, lon, tz}],
//                           home, homeChosen, homeSource chosen|location|ip|zone, homeTime,
//                           homeOffset, pulseMs, limits {custom, name, namePx, advance}, tzdb, utc
//   POST /api/worldclock    one of {"home":id}
//                           | {"add":{"name":"SAN FRANCISCO","lat":37.77,"lon":-122.42,
//                           "tz":"America/Los_Angeles"[,"home":true]}}
//                           | {"remove":id} | {"auto":true}
//                           400 bad input; 409 no free slot, or the name is on the map.
//                           A POST that changes home puts the page on the panel.
//   GET  /api/media         dev, root, selected, bridge, np {player, st, title, artist, album, kind,
//                           vol, muted, pos, dur, ts, age, stale}, players {list}, favs {list}, cmds,
//                           refused, mqtt                                   (MEDIAPLAYER_ENABLED only)
//   POST /api/media         one of {"select":"media_player.x"} | {"cmd":"toggle|play|pause|next|prev"}
//                           | {"vol":0..100} | {"vol_step":-20..20} | {"mute":b} | {"play_fav":"id"}
//                           400 bad input; 409 not in Home Assistant's lists, or no player; 503 MQTT down
//   GET  /api/market        dev, root, bridge, config {every setting by its dotted key}, registry {groups,
//                           rows}, view, model {indices, tickers, portfolio, holdings, live, tape,
//                           status}, nvs, cfgOut, fs, refused, mqtt          (MARKET_ENABLED only)
//   POST /api/market        one of {"config":{"rebal.mode":"bands",...}} (validated whole; an unknown
//                           key is kept for the app) | {"show":"markets|ticker|portfolio|holdings"}
//                           | {"republish":true} | {"reset":"<group>"|"all"}
//                           400 names the field; 503 no memory      (src/market/market_settings.h)
//   GET  /api/knob          settings, defaults, bounds, stats
//   POST /api/knob          {"reverse":b,"lockoutMs":n,"debounceMs":n,"detent":-1..1}
//                           | {"defaults":true}
//   GET  /api/yachtradar    keyPresent, stream, vessels
//   POST /api/yachtradar    {"bySize":b}
//   GET  /api/lua           effects, current            (LUA_EFFECTS_ENABLED only)
//   POST /api/lua           {"show":i} | {"click":true} (px.button)
//   GET  /api/lua/source    ?name=<script> | ?i=<effect index>: an uploaded script's bytes as
//                           stored, text/plain; charset=utf-8; 400 neither or both, 404 none
//                           such or compiled in                 (LUA_STORE_ENABLED only)
//   GET  /api/clips         card {mounted, type, totalKB, freeKB}, reason, maxFrames, maxBytes,
//                           current, playing, clips [{name, bytes, frames, ms}],
//                           stream {state idle|playing|failed, clip, frames, reads, readAvgMs,
//                           readMaxMs, underruns, loops, queued, stackFree}   (CLIPS_SD_ENABLED only)
//   POST /api/clips         one of {"play":"name"} | {"delete":"name"} | {"mount":true}
//                           400 bad input; 404 no such clip; 422 not a valid clip; 503 no card.
//                           Play puts the clip on screen, as /api/anim/play does a flash one.
//   Two routes of the card's gallery are not JSON, and answer as below:
//   POST /api/clips/upload  multipart, ?name=<1-24 of A-z 0-9 _ ->[&bytes=<file size>]; streams
//                           to /clips/upload.tmp, validated and renamed into place when complete.
//                           {"success":true,"name":...} or 400 {"success":false,"error":...}
//   GET  /api/clips/frame   ?name=&i=: header, palette and frame i, application/octet-stream
//
// A route whose module is not built is not registered, so it answers 404.

#include "../night/night_clock.h"
#include "web_panel.h"
#include "upload_route.h"

#if defined(CONTROL_ENCODER_ENABLED)

#include <ArduinoJson.h>
#include <Preferences.h>
#include <WebServer.h>
#include "../config/key_file.h"
#include <esp_heap_caps.h>
#include <string.h>
#include <time.h>

#include "../ambient/ambient.h"
#include "../cards/cards.h"
#include "../config/config.h"
#include "../config/settings.h"
#include "../control/carousel.h"
#include "../control/clock_styles.h"
#include "../control/control.h"
#include "../display/display.h"
#include "../flightboard/aero_direct.h"
#include "../flightboard/fb_mqtt.h"
#include "../flightboard/fb_settings.h"
#include "../flightboard/flightboard.h"
#include "../mqtt/mqtt_bus.h"
#include "../itelex/telex.h"
#include "../panel/panel.h"
#include "../railboard/railboard.h"
#if defined(RAILBOARD_DIRECT_ENABLED)
#include "../railboard/rtt_direct.h"   // rttDirectTokenChanged, for the Keys page
#endif
#include "../market/market.h"
#include "../media/media.h"
#include "../utils/utils.h"
#include "../viz/visualizer.h"
#include "../worldclock/posix_tz.h"
#include "../worldclock/wc_home.h"
#include "../worldclock/worldclock.h"
#include "../yachtradar/yachtradar.h"
#if defined(LUA_EFFECTS_ENABLED)
#include "../lua/lua_effects.h"
#if defined(LUA_STORE_ENABLED)
#include "../lua/lua_store.h"
#endif
#endif
#if defined(CLIPS_SD_ENABLED)
#include <SD_MMC.h>
#include <esp_task_wdt.h>

#include "../ambient/anim_store.h"
#include "../clips/clip_sd.h"
#endif
#if defined(SYNC_EVENTS_ENABLED)
#include "../sync/sync_events.h"
#endif
#include "web.h"
#include "../agent/agent.h"
#include "../debug/sd_journal.h"
#include "../sdfiles/sd_files.h"
#include "../link/link.h"
#include "../link/sense.h"
#include "../transit/transitions.h"
#include "../home/home.h"
#include "../holiday/holiday.h"
#include "../fonts/pxfb_text.h"   // the Cyrillic advances the portal measures names with

extern bool httpForceClock;
extern bool httpForceAmbient;
extern bool httpForceViz;
int getOptimalRefreshRate();

// ---------------------------------------------------------------- plumbing
// Documents for these routes come from PSRAM when there is some: web.cpp's
// allocator, which the config page's /api/portal uses too (web_panel.h).
static ArduinoJson::Allocator &s_alloc = *webJsonAllocator();

// Every request body here is a few dozen bytes.
static const size_t BODY_MAX = 1024;

static void failOom() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(503, "application/json", "{\"success\":false,\"error\":\"out of memory\"}");
}

static void sendDoc(JsonDocument &doc, int code = 200, bool cors = true) {
  if (doc.overflowed()) { failOom(); return; }
  const size_t n = measureJson(doc);
  char *buf = (char *)heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf) buf = (char *)heap_caps_malloc(n + 1, MALLOC_CAP_8BIT);
  if (!buf) { failOom(); return; }
  serializeJson(doc, buf, n + 1);
  sendJsonBytesGuarded(code, buf, n, cors);
  heap_caps_free(buf);
}

static void fail(int code, const char *why) {
  JsonDocument doc(&s_alloc);
  doc["success"] = false;
  doc["error"]   = why;
  sendDoc(doc, code);
}

#define REJECT(code, why) do { fail(code, why); return; } while (0)

static bool isPost() { return server.method() == HTTP_POST; }

static bool readBody(JsonDocument &doc, size_t bodyMax = BODY_MAX, bool wipe = false) {
  // Only a JSON content type. With it, a browser must ask this server first (a
  // CORS preflight, an OPTIONS request) before another site's page may post
  // here, and no route answers OPTIONS. A text/plain body needs no such
  // question and would still arrive in arg("plain") - so it is refused.
  if (!server.header("Content-Type").startsWith("application/json")) {
    fail(415, "Content-Type must be application/json");
    return false;
  }
  if (!server.hasArg("plain")) { fail(400, "missing JSON body"); return false; }
  // WebServer has already read the whole body and kept it as a String argument
  // before this handler runs (arduino-esp32 2.0.17, Parsing.cpp:199-218), and
  // arg() returns a second copy by value (WebServer.h:117). Refusing on
  // Content-Length first saves that second copy for a body over the limit;
  // the first cannot be avoided from here.
  if (server.clientContentLength() > (int)bodyMax) { fail(413, "body too large"); return false; }
  String body = server.arg("plain");
  if (body.length() > bodyMax) { fail(413, "body too large"); return false; }
  const bool ok = !deserializeJson(doc, body) && doc.is<JsonObject>();
  // A body that carried a secret (/api/keys): this copy is wiped before it is
  // freed. WebServer's own copy of the argument is out of reach from here.
  if (wipe && body.length()) memset(const_cast<char *>(body.c_str()), 0, body.length());
  if (!ok) { fail(400, "invalid JSON"); return false; }
  return true;
}

// An integer within [lo, hi]. Refuses 1.5, "3", true and anything out of range.
static bool intIn(JsonVariantConst v, long lo, long hi, long *out) {
  if (!v.is<long>()) return false;
  const long x = v.as<long>();
  if (x < lo || x > hi) return false;
  *out = x;
  return true;
}

// A present key must be a boolean; an absent one leaves *out alone.
static bool optBool(JsonVariantConst v, bool *out) {
  if (v.isNull()) return true;
  if (!v.is<bool>()) return false;
  *out = v.as<bool>();
  return true;
}

static const char *const KEY_NAMES[PANEL_KEY_COUNT] = {
  "clock", "world", "flights", "trains", "yachts", "cards", "lua", "media", "market"};

static const char *keyName(uint8_t key) {
  return key < PANEL_KEY_COUNT ? KEY_NAMES[key] : "other";
}
const char *panelPageKeyName(uint8_t page) { return keyName(panelPageKey(page)); }

// Cards follow the fixed pages, so the first card's page is the fixed count.
static uint8_t fixedPageCount() {
  const uint8_t n = panelPageCount();
  uint8_t i = 0;
  while (i < n && panelPageKey(i) != PANEL_KEY_CARDS) i++;
  return i;
}

// The page index of a fixed page, for a module route's "show now"; -1 if absent.
static int pageOf(uint8_t key) {
  const uint8_t n = fixedPageCount();
  for (uint8_t i = 0; i < n; i++)
    if (panelPageKey(i) == key) return i;
  return -1;
}

#if defined(FLIGHTBOARD_ENABLED) || defined(RAILBOARD_ENABLED) || defined(WORLDCLOCK_ENABLED) || \
    defined(YACHTRADAR_ENABLED) || defined(MEDIAPLAYER_ENABLED) || defined(MARKET_ENABLED)
static void pageInfo(JsonDocument &doc, uint8_t key) {
  doc["page"]    = pageOf(key);
  doc["showing"] = panelPageKey(panelCurrentPage()) == key;
}
#endif

static const char *styleName(uint8_t id) {
  for (uint8_t i = 0; i < CLOCK_STYLE_COUNT; i++)
    if (kClockStyles[i].id == id) return kClockStyles[i].name;
  return "?";
}

static bool styleKnown(long id) {
  for (uint8_t i = 0; i < CLOCK_STYLE_COUNT; i++)
    if (kClockStyles[i].id == id) return true;
  return false;
}

#if defined(MQTT_BUS_ENABLED) && (defined(FB_MQTT_ENABLED) || defined(RAILBOARD_ENABLED) || defined(MEDIAPLAYER_ENABLED) || \
                                  defined(MARKET_ENABLED))
static void mqttJson(JsonObject o, const char *status) {
  o["configured"] = mqttBusConfigured();
  o["connected"]  = mqttBusConnected();
  o["status"]     = status;
}
#endif

String panelWebFeatures() {
  String f = "panel";
#if defined(CAROUSEL_ENABLED)
  f += " carousel";
#endif
#if defined(CARDS_ENABLED)
  f += " cards";
#endif
#if defined(FLIGHTBOARD_ENABLED)
  f += " flights";
#endif
#if defined(RAILBOARD_ENABLED)
  f += " trains";
#endif
#if defined(WORLDCLOCK_ENABLED)
  f += " world";
#endif
#if defined(YACHTRADAR_ENABLED)
  f += " yachts";
#endif
#if defined(FLIGHTBOARD_DIRECT_ENABLED) || defined(RAILBOARD_DIRECT_ENABLED) || defined(YACHTRADAR_ENABLED)
  f += " keys";                         // the Keys page (/api/keys)
#endif
#if defined(CLIPS_SD_ENABLED)
  f += " sdclips";
#endif
#if defined(AGENT_ENABLED)
  f += " agent";
#endif
#if defined(LUA_EFFECTS_ENABLED)
  f += " lua";
#endif
#if defined(MQTT_BUS_ENABLED)
  f += " mqtt";
#endif
#if defined(MEDIAPLAYER_ENABLED)
  f += " media";
#endif
#if defined(MARKET_ENABLED)
  f += " market";
#endif
  return f;
}

// ---------------------------------------------------------------- /api/panel
static void buildPanel(JsonDocument &doc) {
  doc["success"] = true;
  const uint8_t n     = panelPageCount();
  const uint8_t fixed = fixedPageCount();
  const uint8_t cur   = panelCurrentPage();

  JsonObject now = doc["now"].to<JsonObject>();
  now["page"]      = cur;
  now["key"]       = keyName(panelPageKey(cur));
  now["name"]      = panelPageName(cur);
#if defined(CARDS_ENABLED)
  if (cur >= fixed && cur < n) now["card"] = cardsName((uint8_t)(cur - fixed));
  now["notify"]    = cardsNotifyActive();
#endif
  now["style"]     = settings.clockStyle;
  now["styleName"] = styleName(settings.clockStyle);
  now["entered"]   = panelEnteredPage();
  now["hz"]        = getOptimalRefreshRate();
  now["off"]       = isDisplayForcedOff() || isDisplayScheduledOff();
  // What the clock page actually shows: the older modes win there, in the order
  // loop() renders them.
  const bool showViz   = httpForceViz && vizShouldDisplay();
  now["mode"] = showViz ? "viz" : (ambientActive() ? "ambient" : "clock");
#if defined(LUA_EFFECTS_ENABLED)
  now["lua"] = luaEffectCurrent();
#endif
  char hm[6] = "--:--";
  const time_t t = time(nullptr);
  if (t > 1700000000) {                      // before NTP the clock reads 1970
    struct tm lt;
    localtime_r(&t, &lt);
    snprintf(hm, sizeof(hm), "%02d:%02d", lt.tm_hour, lt.tm_min);
  }
  now["time"] = hm;
#if defined(SYNC_EVENTS_ENABLED)
  // now.fx {id, open, run, clicks}, now.seq, now.inputSeq; ?input=N adds the
  // inputs after seq N (sync_events.h).
  syncPanelJson(now, doc, server.hasArg("input") ? (int32_t)server.arg("input").toInt() : -1);
#endif

  const PanelCarousel &c = panelCarousel();
  JsonObject car = doc["carousel"].to<JsonObject>();
  car["enabled"]   = c.enabled;
  car["idleS"]     = c.idleS;
  car["slotS"]     = c.slotS;
  car["allStyles"] = c.allStyles;
  car["order"] = c.byName ? "name" : "made";
#if defined(CAROUSEL_ENABLED)
  const uint16_t secs  = panelPageSeconds(cur);
  const uint32_t pageS = carouselPageMs() / 1000UL;
  const uint32_t holdS = (carouselHoldMs() + 999UL) / 1000UL;
  car["running"] = carouselRunning();
  car["holdS"]   = holdS;
  car["pageS"]   = pageS;
  car["secs"]    = secs;
  if (c.enabled && secs) {
    // After a hold the page has already had the idle time, so it moves when
    // the hold ends or when its own time is up, whichever is later.
    long left = (long)secs - (long)pageS;
    if (left < (long)holdS) left = (long)holdS;
    car["nextS"] = left;
  }
#endif

  JsonArray pages = doc["pages"].to<JsonArray>();
  for (uint8_t i = 0; i < n; i++) {
    const uint8_t key = panelPageKey(i);
    JsonObject p = pages.add<JsonObject>();
    p["i"]    = i;
    p["key"]  = keyName(key);
    p["name"] = panelPageName(i);
    p["on"]   = panelPageEnabled(key);
    // An effect has its own switch too: left out of the walk by itself.
    if (key == PANEL_KEY_LUA && panelPageName(i)[0]) p["effectOn"] = panelEffectOn(panelPageName(i));
#if defined(CARDS_ENABLED)
    if (i >= fixed) {
      p["card"]  = cardsName((uint8_t)(i - fixed));
      p["title"] = cardsTitle((uint8_t)(i - fixed));
    }
#endif
  }
  doc["cardsOn"] = panelPageEnabled(PANEL_KEY_CARDS);

  JsonArray styles = doc["styles"].to<JsonArray>();
  for (uint8_t i = 0; i < CLOCK_STYLE_COUNT; i++) {
    JsonObject s = styles.add<JsonObject>();
    s["id"]   = kClockStyles[i].id;
    s["name"] = kClockStyles[i].name;
  }
}

static void handlePanel() {
  if (isPost()) {
    JsonDocument in(&s_alloc);
    if (!readBody(in)) return;

    long showPage = -1;
    JsonVariantConst show = in["show"];
    if (!show.isNull()) {
      if (!intIn(show["page"], 0, (long)panelPageCount() - 1, &showPage)) REJECT(400, "show.page out of range");
      const char *want = show["card"].as<const char *>();
      if (want) {
#if defined(CARDS_ENABLED)
        // Card indexes shift when one expires between reading the list and
        // the click; the name makes sure it is still the card that was meant.
        const uint8_t fixed = fixedPageCount();
        if (showPage < fixed || strcmp(cardsName((uint8_t)(showPage - fixed)), want)) REJECT(409, "that card is gone");
#else
        REJECT(400, "no cards in this build");
#endif
      }
    }

    long styleId = -1;
    if (!in["style"].isNull() && !(intIn(in["style"], 0, 255, &styleId) && styleKnown(styleId)))
      REJECT(400, "unknown clock style");

    int enableKey = -1, enableEffect = -1;
    bool enableOn = true;
    JsonVariantConst en = in["enable"];
    if (!en.isNull() && !en["page"].isNull()) {
      // {"enable":{"page":i,"on":b}}: one Lua effect in or out of the walk.
      long pg;
      if (!intIn(en["page"], 0, (long)panelPageCount() - 1, &pg)) REJECT(400, "enable.page out of range");
      if (panelPageKey((uint8_t)pg) != PANEL_KEY_LUA || !panelPageName((uint8_t)pg)[0])
        REJECT(400, "enable.page is not an effect: switch other pages by key");
      if (!en["on"].is<bool>()) REJECT(400, "enable.on must be true or false");
      const char *want = en["name"];   // optional, as walk.name in /api/lua
      if (want && strcmp(want, panelPageName((uint8_t)pg))) REJECT(409, "enable.name is not that page any more: reload the list");
      enableEffect = (int)pg;
      enableOn = en["on"].as<bool>();
    } else if (!en.isNull()) {
      const char *k = en["key"].as<const char *>();
      for (uint8_t i = 0; k && i < PANEL_KEY_COUNT; i++)
        if (!strcmp(k, KEY_NAMES[i])) enableKey = i;
      if (enableKey < 0) REJECT(400, "enable.key unknown");
#if defined(CARDS_ENABLED)
      const bool built = enableKey == PANEL_KEY_CARDS || pageOf((uint8_t)enableKey) >= 0;
#else
      const bool built = pageOf((uint8_t)enableKey) >= 0;
#endif
      if (!built) REJECT(400, "that page is not in this build");
      if (!en["on"].is<bool>()) REJECT(400, "enable.on must be true or false");
      enableOn = en["on"].as<bool>();
      if (enableKey == PANEL_KEY_CLOCK && !enableOn) REJECT(400, "the clock page cannot be switched off");
    }

    PanelCarousel car = panelCarousel();
    JsonVariantConst jc = in["carousel"];
    const bool haveCar = !jc.isNull();
    if (haveCar) {
#if defined(CAROUSEL_ENABLED)
      long v;
      if (!jc.is<JsonObjectConst>()) REJECT(400, "carousel must be an object");
      if (!optBool(jc["enabled"], &car.enabled)) REJECT(400, "carousel.enabled must be true or false");
      if (!optBool(jc["allStyles"], &car.allStyles)) REJECT(400, "carousel.allStyles must be true or false");
      if (!jc["order"].isNull()) {
        const char *w = jc["order"] | "";
        if (strcmp(w, "name") && strcmp(w, "made")) REJECT(400, "carousel.order must be name or made");
        car.byName = w[0] == 'n';
      }
      if (!jc["idleS"].isNull()) {
        if (!intIn(jc["idleS"], PANEL_IDLE_MIN_S, PANEL_IDLE_MAX_S, &v)) REJECT(400, "carousel.idleS out of range");
        car.idleS = (uint16_t)v;
      }
      if (!jc["slotS"].isNull()) {
        if (!intIn(jc["slotS"], 0, PANEL_SLOT_MAX_S, &v) || (v && v < PANEL_SLOT_MIN_S))
          REJECT(400, "carousel.slotS out of range");
        car.slotS = (uint16_t)v;
      }
#else
      REJECT(400, "no carousel in this build");
#endif
    }

    // Everything checked: apply.
    if (enableKey >= 0) panelSetPageEnabled((uint8_t)enableKey, enableOn);
    if (enableEffect >= 0 && !panelSetEffectOn(panelPageName((uint8_t)enableEffect), enableOn))
      REJECT(409, "too many effects switched off to remember another");
    if (haveCar) panelSetCarousel(car);
#if defined(NIGHT_CLOCK_ENABLED)
    if (styleId >= 0 || showPage >= 0) nightTouch();         // a hand on the page is a hand on the panel
#endif
    if (styleId >= 0 || showPage >= 0) holidayTouch();
    if (styleId >= 0) panelShowStyle((uint8_t)styleId);
    if (showPage >= 0) panelShowPage((uint8_t)showPage);
  }
  JsonDocument doc(&s_alloc);
  buildPanel(doc);
  sendDoc(doc);
}

// ---------------------------------------------------------------- /api/sync/listen
#if defined(SYNC_EVENTS_ENABLED)
// POST {"port":N} subscribes the sender's address to the sync datagrams for
// 60 s (renew with the same request); {"port":N,"stop":true} leaves. The
// address is the TCP peer's, never one named in the body, so nobody can point
// the panel's datagrams at a third machine. sync_events.h has the format.
static void handleSyncListen() {
  if (!isPost()) REJECT(405, "POST {\"port\":N}");
  if (webOriginForeign() || webHostForeign()) REJECT(403, "refused: this request came from another origin");
  JsonDocument in(&s_alloc);
  if (!readBody(in)) return;
  long port = 0;
  if (!intIn(in["port"], 1024, 65535, &port)) REJECT(400, "port must be 1024..65535");
  const bool stop = in["stop"].is<bool>() && in["stop"].as<bool>();
  if (!syncListen(server.client().remoteIP(), (uint16_t)port, stop)) REJECT(409, "two listeners already: try again once one lapses");
  JsonDocument doc(&s_alloc);
  doc["success"] = true;
  doc["ttl"] = stop ? 0 : 60;
  doc["seq"] = syncSeq();
  sendDoc(doc);
}
#endif

// ---------------------------------------------------------------- /api/flightboard
#if defined(FLIGHTBOARD_ENABLED)
// A string of at most max bytes, or refused. An absent key gives def.
static bool fbStr(JsonVariantConst v, size_t max, const char **out, const char *def = nullptr) {
  if (v.isNull() && def) { *out = def; return true; }
  if (!v.is<const char *>()) return false;
  const char *s = v.as<const char *>();
  if (!s || strlen(s) > max) return false;
  *out = s;
  return true;
}

static void handleFlightboard() {
  if (isPost()) {
    JsonDocument in(&s_alloc);
    if (!readBody(in)) return;
    // Every key known; at most one change besides the selection.
    int actions = 0;
    for (JsonPairConst kv : in.as<JsonObjectConst>()) {
      const char *k = kv.key().c_str();
      if (!strcmp(k, "airport") || !strcmp(k, "dir")) continue;
      if (strcmp(k, "add") && strcmp(k, "remove") && strcmp(k, "track") && strcmp(k, "untrack") && strcmp(k, "budget")) {
        char why[64];
        snprintf(why, sizeof(why), "%.24s is not a field of /api/flightboard", k);
        REJECT(400, why);
      }
      actions++;
    }
    if (actions > 1) REJECT(400, "send at most one of add, remove, track, untrack, budget");

    long apt = flightboardAirportId();
    uint8_t mode = flightboardDirMode();
    FbAirport known;
    if (!in["airport"].isNull() && (!intIn(in["airport"], 0, 255, &apt) || !flightboardAirportById((uint8_t)apt, &known)))
      REJECT(400, "airport: no airport with that id");
    JsonVariantConst d = in["dir"];
    if (!d.isNull()) {
      const char *s = d.as<const char *>();
      if (!s || (strcmp(s, "arr") && strcmp(s, "dep") && strcmp(s, "alt"))) REJECT(400, "dir must be arr, dep or alt");
      mode = !strcmp(s, "arr") ? FB_DIR_ARR : !strcmp(s, "dep") ? FB_DIR_DEP : FB_DIR_ALT;
    }

#if defined(FLIGHTBOARD_DIRECT_ENABLED)
    JsonVariantConst jAdd = in["add"], jRemove = in["remove"], jTrack = in["track"], jUntrack = in["untrack"],
                     jBudget = in["budget"];
    if (!jAdd.isNull()) {
      if (!jAdd.is<JsonObjectConst>()) REJECT(400, "add must be an object");
      for (JsonPairConst kv : jAdd.as<JsonObjectConst>()) {
        const char *k = kv.key().c_str();
        if (strcmp(k, "icao") && strcmp(k, "iata") && strcmp(k, "name") && strcmp(k, "tz") && strcmp(k, "select"))
          REJECT(400, "add takes icao, iata, name, tz and select only");
      }
      const char *icao, *iata, *name, *tz;
      // Refused rather than folded: the portal already writes these in capitals.
      if (!fbStr(jAdd["icao"], 4, &icao)) REJECT(400, "add.icao must be 4 capitals or digits, starting with a letter");
      if (!fbStr(jAdd["iata"], 3, &iata, "")) REJECT(400, "add.iata must be 3 capitals, or empty");
      if (!fbStr(jAdd["name"], FB_APT_NAME_MAX, &name)) REJECT(400, "add.name must be 1 to 12 bytes (a Cyrillic letter is 2)");
      if (!fbStr(jAdd["tz"], FB_APT_TZ_MAX, &tz, "")) REJECT(400, "add.tz must be an IANA zone name such as Europe/Paris");
      bool select = false;
      if (!optBool(jAdd["select"], &select)) REJECT(400, "add.select must be true or false");
      FbAirport a;
      memset(&a, 0, sizeof(a));
      strncpy(a.icao, icao, sizeof(a.icao) - 1);
      strncpy(a.iata, iata, sizeof(a.iata) - 1);
      strncpy(a.name, name, sizeof(a.name) - 1);
      strncpy(a.tz, tz, sizeof(a.tz) - 1);
      if (const char *why = flightboardAirportCheck(a)) REJECT(400, why);
      uint8_t id;
      if (const char *why = panelAddFlightAirport(a, &id)) REJECT(409, why);
      if (select) apt = id;
    } else if (!jRemove.isNull()) {
      long id;
      if (!intIn(jRemove, FB_APT_CUSTOM, FB_APT_CUSTOM + FB_APT_CUSTOM_MAX - 1, &id) ||
          !flightboardCustomUsed((uint8_t)(id - FB_APT_CUSTOM)))
        REJECT(400, "remove: only a custom airport can be deleted");
      panelRemoveFlightAirport((uint8_t)id);
      if (apt == id) apt = flightboardAirportId();          // the selection went with it
    } else if (!jTrack.isNull()) {
      const char *ident;
      if (!fbStr(jTrack, 16, &ident)) REJECT(400, "track must be a flight ident such as AF7301");
      bool full = false;
      if (const char *why = aeroTrackAdd(ident, &full)) REJECT(full ? 409 : 400, why);
    } else if (!jUntrack.isNull()) {
      const char *ident;
      char id[FB_IDENT_LEN];
      if (!fbStr(jUntrack, 16, &ident) || !aero::normaliseIdent(ident, id, sizeof(id)))
        REJECT(400, "untrack must be a flight ident such as AF7301");
      if (!aeroTrackRemove(id)) REJECT(404, "untrack: that flight is not tracked");
    } else if (!jBudget.isNull()) {
      if (!jBudget.is<JsonObjectConst>()) REJECT(400, "budget must be an object");
      fbs::Budget b = aeroDirectBudget();
      char err[96];
      if (fbs::apply(jBudget.as<JsonObjectConst>(), b, err, sizeof(err))) REJECT(400, err);
      aeroDirectSetBudget(b);                                // in force now, in NVS "fbcfg" 2.5 s later
    }
#else
    if (actions) REJECT(400, "custom airports, tracking and the budget need the direct AeroAPI build");
#endif
    // Tells the MQTT transport itself when the selection really changed.
    if (!panelSetFlightboard((uint8_t)apt, mode)) REJECT(400, "airport: no airport with that id");
  }
  JsonDocument doc(&s_alloc);
  doc["success"] = true;
  pageInfo(doc, PANEL_KEY_FLIGHTS);
  doc["airport"] = flightboardAirportId();
  doc["dir"]     = flightboardModeKey();
  doc["side"]    = flightboardShowingDepartures() ? "dep" : "arr";
  doc["altS"]    = FB_ALT_SECONDS;
  JsonArray airports = doc["airports"].to<JsonArray>();
  auto listAirport = [&airports](uint8_t id) {
    FbAirport a;
    if (!flightboardAirportById(id, &a)) return;
    JsonObject o = airports.add<JsonObject>();
    o["id"]   = id;
    o["code"] = (const char *)a.icao;
    o["iata"] = (const char *)a.iata;
    o["name"] = (const char *)a.name;
    o["tz"]   = (const char *)a.tz;
    o["kind"] = flightboardAirportBuiltin(id) ? "builtin" : "custom";
  };
  for (uint8_t i = 0; i < flightboardBuiltinCount(); i++) listAirport(i);
  for (uint8_t i = 0; i < FB_APT_CUSTOM_MAX; i++) listAirport((uint8_t)(FB_APT_CUSTOM + i));
  JsonObject lim = doc["limits"].to<JsonObject>();
  lim["custom"] = FB_APT_CUSTOM_MAX;
  lim["name"]   = FB_APT_NAME_MAX;
  lim["namePx"] = FB_APT_NAME_PX;
  lim["track"]  = FB_TRACK_MAX;
  // The header font's advance for ' ' to '~', so the portal measures a name
  // the way flightboardAirportCheck will.
  JsonArray adv = lim["advance"].to<JsonArray>();
  for (char ch = ' '; ch <= '~'; ch++) {
    const char one[2] = {ch, 0};
    adv.add(flightboardNameWidth(one));
  }
  // And for U+0400..U+045F, the Cyrillic of the system font.
  JsonArray advCyr = lim["advanceCyr"].to<JsonArray>();
  for (uint32_t cp = 0x0400; cp <= 0x045F; cp++) advCyr.add(pxfbGlyph(cp, false).g->xAdvance);
  flightboardStatusJson(doc["board"].to<JsonObject>());
#if defined(FLIGHTBOARD_DIRECT_ENABLED)
  aeroDirectStatusJson(doc["direct"].to<JsonObject>());
  JsonArray tracked = doc["tracked"].to<JsonArray>();
  aeroDirectTracksJson(tracked);
  for (uint8_t i = 0; i < tracked.size(); i++) {
    char word[16], hm[6];
    flightboardTrackLine(i, word, sizeof(word), hm, sizeof(hm));
    tracked[i]["w"]  = word;                                 // as the pinned row prints it
    tracked[i]["tm"] = hm;
    flightboardTrackTimesJson(i, tracked[i]);                // each end's zone and local HH:MM
  }
#else
  doc["direct"]["built"] = false;
#endif
#if defined(FB_MQTT_ENABLED)
  mqttJson(doc["mqtt"].to<JsonObject>(), fbMqttStatus());
#endif
  sendDoc(doc);
}
#endif

// ---------------------------------------------------------------- /api/railboard
#if defined(RAILBOARD_ENABLED)
static void handleRailboard() {
  if (isPost()) {
    JsonDocument in(&s_alloc);
    if (!readBody(in)) return;
    JsonVariantConst diag = in["diag"];
    if (!diag.isNull() && !diag.is<bool>()) REJECT(400, "diag must be true or false");

    // Exactly three capitals, as the panel stores it and as the MQTT topic
    // carries it. Lower case is refused rather than folded: the portal folds
    // it as you type, so anything else reaching here is not the portal.
    char crs[4] = "";
    JsonVariantConst jcrs = in["crs"];
    if (!jcrs.isNull()) {
      const char *s = jcrs.as<const char *>();
      if (!s || !railboardValidStation(s)) REJECT(400, "crs must be three capital letters A-Z");
      memcpy(crs, s, sizeof(crs));
    }

    // Settings, checked against the ones in force by rb_settings.h: an object
    // with any subset of the keys, every key known, every value in range, or
    // a 400 that names the field and nothing changes. Refused, never clamped.
    rbs::Settings next = railboardSettings();
    // The stations the knob turns through. All or nothing: a list half applied
    // is worse than one refused, because the knob would then walk through a
    // mixture of what you asked for and what was there before.
    JsonVariantConst fav = in["favourites"];
    bool haveFav = false;
    const char *favArr[RB_FAV_MAX];
    uint8_t favN = 0;
    if (!fav.isNull()) {
      if (!fav.is<JsonArrayConst>()) REJECT(400, "favourites must be an array of three-letter codes");
      for (JsonVariantConst v : fav.as<JsonArrayConst>()) {
        if (favN >= RB_FAV_MAX) REJECT(400, "favourites takes at most eight stations");
        const char *c = v.as<const char *>();
        if (!c || !railboardValidStation(c)) REJECT(400, "each favourite must be three capital letters A-Z");
        favArr[favN++] = c;
      }
      haveFav = true;
    }

    if (haveFav && !railboardSetFavourites(favArr, favN)) REJECT(400, "favourites refused");

    const bool haveCfg = !in["config"].isNull();
    if (haveCfg) {
      JsonVariantConst cfg = in["config"];
      if (!cfg.is<JsonObjectConst>()) REJECT(400, "config must be an object");
      char err[96];
      if (rbs::apply(cfg.as<JsonObjectConst>(), next, err, sizeof(err))) REJECT(400, err);
    }
    bool reset = false;
    if (!optBool(in["reset"], &reset)) REJECT(400, "reset must be true or false");
    if (reset && haveCfg) REJECT(400, "send config or reset, not both");

    // Kept across reboots by src/panel, which also tells the rail board.
    if (crs[0] && !panelSetRailStation(crs)) REJECT(500, "station refused");
    if (reset)   railboardResetSettings();       // back to Home Assistant's config, else the build's
    if (haveCfg) railboardSetSettings(next);     // in force now, in NVS "rbcfg" 2.5 s later
    if (!diag.isNull()) railboardSetDiag(diag.as<bool>());
  }
  JsonDocument doc(&s_alloc);
  doc["success"] = true;
  pageInfo(doc, PANEL_KEY_TRAINS);
  railboardStatusJson(doc.as<JsonObject>());
  mqttJson(doc["mqtt"].to<JsonObject>(), mqttBusStatus());
  sendDoc(doc);
}
#endif

// ---------------------------------------------------------------- /api/worldclock
#if defined(WORLDCLOCK_ENABLED)
// A string of at most max bytes; anything else is refused.
static bool strIn(JsonVariantConst v, size_t max, const char **out) {
  if (!v.is<const char *>()) return false;
  const char *s = v.as<const char *>();
  if (!s || strlen(s) > max) return false;
  *out = s;
  return true;
}

static void handleWorldclock() {
  if (isPost()) {
    JsonDocument in(&s_alloc);
    if (!readBody(in)) return;
    JsonVariantConst jHome = in["home"], jAdd = in["add"], jRemove = in["remove"], jAuto = in["auto"];
    if ((int)!jHome.isNull() + !jAdd.isNull() + !jRemove.isNull() + !jAuto.isNull() != 1)
      REJECT(400, "send exactly one of home, add, remove, auto");
    const uint8_t beforeId = worldClockHome();
    WcCity before, after;
    worldClockCity(beforeId, &before);

    if (!jHome.isNull()) {
      long id;
      WcCity c;
      if (!intIn(jHome, 0, 255, &id) || !worldClockCity((uint8_t)id, &c)) REJECT(400, "home: no city with that id");
      if (const char *why = panelSetWorldHome((uint8_t)id)) REJECT(409, why);
    } else if (!jAdd.isNull()) {
      if (!jAdd.is<JsonObjectConst>()) REJECT(400, "add must be an object");
      WcCity c;
      memset(&c, 0, sizeof(c));
      const char *name, *tz;
      // Refused rather than folded: the portal already writes the name in the
      // panel's capitals, so anything else reaching here is not the portal.
      if (!strIn(jAdd["name"], WC_NAME_MAX, &name)) REJECT(400, "add.name must be text of at most 20 bytes (a Cyrillic letter is 2)");
      // is<float>() holds for any JSON number, integers included (ArduinoJson
      // 7.4.3, Converter<float>::checkJson tests the number bit), and for no string.
      if (!jAdd["lat"].is<float>() || !jAdd["lon"].is<float>()) REJECT(400, "add.lat and add.lon must be numbers");
      if (!strIn(jAdd["tz"], WC_IANA_MAX, &tz)) REJECT(400, "add.tz must be an IANA zone name");
      const char *posix = tzdbPosix(tz);
      if (!posix) REJECT(400, "add.tz is not a zone this panel knows");
      bool makeHome = false;
      if (!optBool(jAdd["home"], &makeHome)) REJECT(400, "add.home must be true or false");
      strncpy(c.name, name, sizeof(c.name) - 1);
      strncpy(c.iana, tz, sizeof(c.iana) - 1);
      strncpy(c.posix, posix, sizeof(c.posix) - 1);
      c.lat = jAdd["lat"].as<float>();
      c.lon = jAdd["lon"].as<float>();
      if (const char *why = worldClockCheck(c)) REJECT(400, why);
      uint8_t id;
      if (const char *why = panelAddWorldCity(c, &id)) REJECT(409, why);
      if (makeHome) panelSetWorldHome(id);          // cannot fail: the city was just added
    } else if (!jRemove.isNull()) {
      long id;
      if (!intIn(jRemove, WC_ID_CUSTOM, WC_ID_CUSTOM + WC_CUSTOM_MAX - 1, &id) ||
          !worldClockSlotUsed((uint8_t)(id - WC_ID_CUSTOM)))
        REJECT(400, "remove: only a custom city can be deleted");
      panelRemoveWorldCity((uint8_t)id);
    } else {
      if (!jAuto.is<bool>() || !jAuto.as<bool>()) REJECT(400, "auto must be true");
      panelForgetWorldHome();
    }

    // The owner asked that a new home show on the panel, name pulsing: so it
    // is put on screen, held like a knob turn, whichever page was up.
    worldClockCity(worldClockHome(), &after);
    if (worldClockHome() != beforeId || strcmp(after.name, before.name)) {
      const int page = pageOf(PANEL_KEY_WORLD);
      if (page >= 0) panelShowPage((uint8_t)page);
    }
  }
  JsonDocument doc(&s_alloc);
  doc["success"] = true;
  pageInfo(doc, PANEL_KEY_WORLD);
  worldClockMapJson(doc.as<JsonObject>());
  const time_t t = time(nullptr);
  const bool synced = t > 1700000000;
  doc["utc"] = synced ? (uint32_t)t : 0;   // 0: no NTP yet, the page is all night
  doc["homeChosen"] = worldClockHomeChosen();
  doc["homeSource"] = wcHomeSource();
  if (synced) {
    // The panel's own reading, so the portal shows the time the page draws.
    const int32_t off = worldClockHomeOffset((int64_t)t);
    const int64_t local = (int64_t)t + off;
    char hm[6];
    snprintf(hm, sizeof(hm), "%02d:%02d", (int)((local / 3600) % 24), (int)((local / 60) % 60));
    doc["homeTime"]   = hm;
    doc["homeOffset"] = off;
  }
  doc["pulseMs"] = worldClockPulseLeftMs();
  JsonObject lim = doc["limits"].to<JsonObject>();
  lim["custom"] = WC_CUSTOM_MAX;
  lim["name"]   = WC_NAME_MAX;
  lim["namePx"] = WC_NAME_PX;
  // The page font's advance for ' ' to '~': the portal measures a name the way
  // worldClockCheck will, rather than guessing at a font it does not have.
  JsonArray adv = lim["advance"].to<JsonArray>();
  for (char ch = ' '; ch <= '~'; ch++) {
    const char one[2] = {ch, 0};
    adv.add(worldClockNameWidth(one));
  }
  // And for U+0400..U+045F, the Cyrillic of the system font.
  JsonArray advCyr = lim["advanceCyr"].to<JsonArray>();
  for (uint32_t cp = 0x0400; cp <= 0x045F; cp++) advCyr.add(pxfbGlyph(cp, false).g->xAdvance);
  doc["tzdb"] = tzdbVersion();
  sendDoc(doc);
}
#endif

// ---------------------------------------------------------------- /api/media
#if defined(MEDIAPLAYER_ENABLED)
// Validation lives with the lists it checks against (media_ha.cpp): a player
// must be one Home Assistant listed, a favourite one it sent.
static void handleMedia() {
  if (isPost()) {
    JsonDocument in(&s_alloc);
    if (!readBody(in)) return;
    const char *why = "refused";
    const int code = mediaWebPost(in.as<JsonObjectConst>(), &why);
    if (code != 200) REJECT(code, why);
  }
  JsonDocument doc(&s_alloc);
  doc["success"] = true;
  pageInfo(doc, PANEL_KEY_MEDIA);
  mediaStatusJson(doc.as<JsonObject>());
  mqttJson(doc["mqtt"].to<JsonObject>(), mqttBusStatus());
  sendDoc(doc);
}
#endif

// ---------------------------------------------------------------- /api/market
#if defined(MARKET_ENABLED)
// The settings are validated whole by market_settings.h and unknown keys inside
// "config" are kept for the app; "show" puts one of the four pages on screen.
// A config with sixteen positions and every row runs to a few KB, so the body
// limit is wider here.
static void handleMarket() {
  if (webHostForeign()) REJECT(403, "refused: this request names another host");   // DNS rebinding: the portfolio is private
  if (isPost()) {
    JsonDocument in(&s_alloc);
    if (!readBody(in, 8192)) return;
    char err[160] = "refused";
    int sub = -1;
    const int code = marketWebPost(in.as<JsonObjectConst>(), err, sizeof(err), &sub);
    if (code != 200) REJECT(code, err);
    if (sub >= 0) {
      const int first = pageOf(PANEL_KEY_MARKET);
      if (first < 0 || !panelShowPage((uint8_t)(first + sub))) REJECT(409, "the market pages are not in this build's page list");
    }
  }
  JsonDocument doc(&s_alloc);
  doc["success"] = true;
  pageInfo(doc, PANEL_KEY_MARKET);
  marketWebJson(doc.as<JsonObject>());
  mqttJson(doc["mqtt"].to<JsonObject>(), mqttBusStatus());
  // The owner's portfolio - weights, entry dates, holdings, contributions: no
  // CORS header, so no other site's page can read it (2026-09-30 audit).
  sendDoc(doc, 200, false);
}
#endif

// ---------------------------------------------------------------- /api/knob
static const char *eventName(uint8_t e) {
  switch (e) {
  case CTRL_CW:    return "cw";
  case CTRL_CCW:   return "ccw";
  case CTRL_PRESS: return "click";
  case CTRL_LONG:  return "long";
  default:         return "";
  }
}

static void knobJson(JsonObject o, const PanelKnob &k) {
  o["reverse"]    = k.reverse;
  o["lockoutMs"]  = k.lockoutMs;
  o["debounceMs"] = k.debounceMs;
  o["detent"]     = k.detent;
}

static void handleKnob() {
  if (isPost()) {
    JsonDocument in(&s_alloc);
    if (!readBody(in)) return;
    PanelKnob k = panelKnob();
    bool defaults = false;
    if (!optBool(in["defaults"], &defaults)) REJECT(400, "defaults must be true or false");
    if (defaults) k = panelKnobDefaults();
    long v;
    if (!optBool(in["reverse"], &k.reverse)) REJECT(400, "reverse must be true or false");
    if (!in["lockoutMs"].isNull()) {
      if (!intIn(in["lockoutMs"], 0, PANEL_LOCKOUT_MAX_MS, &v)) REJECT(400, "lockoutMs out of range");
      k.lockoutMs = (uint16_t)v;
    }
    if (!in["debounceMs"].isNull()) {
      if (!intIn(in["debounceMs"], PANEL_DEBOUNCE_MIN_MS, PANEL_DEBOUNCE_MAX_MS, &v)) REJECT(400, "debounceMs out of range");
      k.debounceMs = (uint16_t)v;
    }
    if (!in["detent"].isNull()) {
      if (!intIn(in["detent"], -1, 1, &v)) REJECT(400, "detent must be -1, 0 or 1");
      k.detent = (int8_t)v;
    }
    if (!panelSetKnob(k)) REJECT(400, "knob settings out of range");
  }
  JsonDocument doc(&s_alloc);
  doc["success"] = true;
  knobJson(doc.as<JsonObject>(), panelKnob());
  knobJson(doc["defaults"].to<JsonObject>(), panelKnobDefaults());
  JsonObject b = doc["bounds"].to<JsonObject>();
  b["lockoutMax"]  = PANEL_LOCKOUT_MAX_MS;
  b["debounceMin"] = PANEL_DEBOUNCE_MIN_MS;
  b["debounceMax"] = PANEL_DEBOUNCE_MAX_MS;
  CtrlStats st;
  controlStats(&st);
  JsonObject s = doc["stats"].to<JsonObject>();
  s["cw"]     = st.cw;
  s["ccw"]    = st.ccw;
  s["click"]  = st.press;
  s["long"]   = st.longPress;
  s["last"]   = eventName(st.last);
  if (st.lastMs) s["agoMs"] = millis() - st.lastMs;
  s["detent"] = st.detent;
  s["timer"]  = st.timer;
  s["held"]   = controlHeld();
  sendDoc(doc);
}

// ---------------------------------------------------------------- /api/yachtradar
#if defined(YACHTRADAR_ENABLED)
static void handleYachtradar() {
  if (isPost()) {
    JsonDocument in(&s_alloc);
    if (!readBody(in)) return;
    JsonVariantConst by = in["bySize"], at = in["port"], of = in["kind"];
    if (by.isNull() && at.isNull() && of.isNull()) REJECT(400, "bySize, port or kind");
    if (!by.isNull() && !by.is<bool>()) REJECT(400, "bySize must be true or false");
    const int port = at.isNull() ? -1 : yachtRadarPortNamed(at | "");
    if (!at.isNull() && port < 0) REJECT(400, "there is no such port");
    const int kind = of.isNull() ? -1 : yachtRadarKindNamed(of | "");
    if (!of.isNull() && kind < 0) REJECT(400, "there is no such kind");
    if (!by.isNull()) yachtRadarSetSortBySize(by.as<bool>());
    if (port >= 0) yachtRadarPort((uint8_t)port);
    if (kind >= 0) yachtRadarKind((uint8_t)kind);
  }
  JsonDocument doc(&s_alloc);
  doc["success"] = true;
  pageInfo(doc, PANEL_KEY_YACHTS);
  yachtRadarStatusJson(doc.as<JsonObject>());
  sendDoc(doc);
}
#endif

// Nothing on this panel is authenticated, and that has been an acceptable trade
// while the worst an unauthenticated caller could do was change a setting.
// Uploading a script is not that: it is code. The panel cannot grow a password
// here without growing one everywhere, but it can refuse the one case that lets
// a stranger reach it - a page in the owner's own browser POSTing to the
// panel's address. multipart/form-data is CORS-safelisted, so such a request
// needs no preflight and would otherwise go straight through.
//
// A browser always sends Origin on a cross-origin POST; curl, the agent tools
// and anything else server-side send none. So: no Origin is allowed, an Origin
// naming this panel is allowed, anything else is refused. This stops the
// drive-by, not a caller already on the network - that one is the standing
// posture, written down rather than fixed here.
// The same door guards the Keys page (/api/keys): a key written there is a
// service account's credential.
//
// Stricter since the Keys page (2026-09-30 gate audit): the Origin has to be
// exactly http://<Host>, not merely end with it (http://110.0.0.5 ends with
// 10.0.0.5), and the Host a browser used has to be one this panel answers to
// by itself - an IP address or an mDNS .local name. A page whose own domain
// was pointed at the panel's address (DNS rebinding) sends matching Host and
// Origin, both its own domain; that domain is neither.
// The check itself lives in web.cpp (webOriginForeign), shared with POST /reset.
static bool __attribute__((unused)) originIsForeign() { return webOriginForeign(); }

// ---------------------------------------------------------------- /api/keys
// The services' keys, entered on the portal's Keys page instead of only by
// flashing env:provision (bringup/provision.cpp): the owner's word, 2026-09-30.
// Each goes where that image puts it, into the namespace its module reads:
//
//   aero  NVS aero/key            FlightAware AeroAPI (src/flightboard/aero_direct.cpp)
//   rtt   NVS rb/token, rb/kind   Realtime Trains     (src/railboard/rtt_direct.cpp)
//   ais   NVS yr/ais              aisstream.io        (src/yachtradar/yachtradar.cpp)
//
// Write-only. GET says only whether each key is stored, never its value or its
// length, and nothing here logs one. POST {"id", "value"} stores a key (and for
// rtt "kind": "auto" | "refresh" | "access"), POST {"id", "clear": true}
// removes it. The module is told at once and takes the new key between
// fetches, so neither a reboot nor the provisioning image is needed.
//
// A value is 1 to its module's limit of printable ASCII, no space, no quote and
// no backslash: the AIS key goes into a JSON string (yachtradar.cpp
// subscribe()) and the others into an HTTP header, and a key needs none of
// those characters. A request from another site's page is refused
// (originIsForeign) - the rest of the network is the standing posture of this
// unauthenticated portal (see above).
#if defined(FLIGHTBOARD_DIRECT_ENABLED) || defined(RAILBOARD_DIRECT_ENABLED) || defined(YACHTRADAR_ENABLED)
#define PANEL_KEYS_ENABLED 1

struct KeySpec {
  const char *id, *ns, *key;
  size_t      maxLen;                  // characters, the module's buffer less its NUL
};
static const KeySpec kKeys[] = {
#if defined(FLIGHTBOARD_DIRECT_ENABLED)
  {"aero", "aero", "key", 255},        // aero_direct.cpp kKeyMax = 256
#endif
#if defined(RAILBOARD_DIRECT_ENABLED)
  {"rtt", "rb", "token", 2047},        // rtt_direct.cpp kTokenMax = 2048
#endif
#if defined(AGENT_ENABLED)
  {"claude", "agent", "key", 159},     // nc_agent.h Config::api_key; entered on /agent
#endif
#if defined(YACHTRADAR_ENABLED)
  {"ais", "yr", "ais", 128},           // a String there; 128 is our room, Pelyr's keys are 53
#endif
};
// The body: the longest key, the JSON around it and some room.
static const size_t KEYS_BODY_MAX = 2048 + 256;

static const KeySpec *keySpec(const char *id) {
  if (!id) return nullptr;
  for (const KeySpec &k : kKeys)
    if (!strcmp(k.id, id)) return &k;
  return nullptr;
}

static bool keyValid(const char *v, size_t maxLen) {
  const size_t n = v ? strlen(v) : 0;
  if (n < 1 || n > maxLen) return false;
  for (size_t i = 0; i < n; i++) {
    const unsigned char c = (unsigned char)v[i];
    if (c < 0x21 || c > 0x7E || c == '"' || c == '\\') return false;
  }
  return true;
}

static bool keyStored(const KeySpec &k) {
#if defined(AGENT_ENABLED)
  if (!strcmp(k.id, "claude")) return agentKeyStored();
#endif
  return keyFileHas(k.ns, k.key);
}

static void keyTell(const KeySpec &k) {
#if defined(FLIGHTBOARD_DIRECT_ENABLED)
  if (!strcmp(k.id, "aero")) aeroDirectKeyChanged();
#endif
#if defined(RAILBOARD_DIRECT_ENABLED)
  if (!strcmp(k.id, "rtt")) rttDirectTokenChanged();
#endif
#if defined(YACHTRADAR_ENABLED)
  if (!strcmp(k.id, "ais")) yachtRadarKeyChanged();
#endif
}

static void handleKeys() {
  if (isPost()) {
    if (originIsForeign()) REJECT(403, "refused: this request came from another origin");
    JsonDocument in(&s_alloc);
    if (!readBody(in, KEYS_BODY_MAX, true)) return;
    const KeySpec *k = keySpec(in["id"] | (const char *)nullptr);
    if (!k) REJECT(400, "id must be one of the keys this panel has");
    const bool clear = in["clear"].is<bool>() && in["clear"].as<bool>();
    const char *value = in["value"] | (const char *)nullptr;
    if (clear == (value != nullptr)) REJECT(400, "send value to store a key, or clear:true to remove it");
    const char *kind = in["kind"] | (const char *)nullptr;
    if (kind && strcmp(k->id, "rtt")) REJECT(400, "kind is only for the rtt token");
    if (kind && strcmp(kind, "auto") && strcmp(kind, "refresh") && strcmp(kind, "access"))
      REJECT(400, "kind must be auto, refresh or access");
    if (!clear && !keyValid(value, k->maxLen))
      REJECT(400, "a key is printable ASCII without spaces, quotes or backslashes, and not too long");
    bool ok = true;
#if defined(AGENT_ENABLED)
    if (!strcmp(k->id, "claude")) {
      ok = agentKeySave(clear ? nullptr : value);
      if (value) memset(const_cast<char *>(value), 0, strlen(value));
    } else
#endif
    {
    ok = keyFileSet(k->ns, k->key, clear ? nullptr : value);
    Preferences p;
    if (!strcmp(k->id, "rtt") && p.begin(k->ns, false)) {   // which of RTT's two tokens it is: short, still in NVS
      if (clear || (kind && !strcmp(kind, "auto"))) { if (p.isKey("kind")) ok &= p.remove("kind"); }
      else if (ok && kind) ok = p.putString("kind", kind) == strlen(kind);
      p.end();
    }
    if (value) {
      // The document's copy of the key, now that it is stored. The request's
      // own copies inside WebServer are out of reach from here.
      memset(const_cast<char *>(value), 0, strlen(value));
    }
    }
    keyTell(*k);                        // even after a failure: what is stored now is what counts
    if (!ok) REJECT(500, "the settings store refused the write");
  }
  JsonDocument doc(&s_alloc);
  doc["success"] = true;
  JsonArray list = doc["keys"].to<JsonArray>();
  for (const KeySpec &k : kKeys) {
    JsonObject o = list.add<JsonObject>();
    o["id"] = k.id;
    o["stored"] = keyStored(k);
    o["maxLen"] = (uint32_t)k.maxLen;
    if (!strcmp(k.id, "rtt")) {
      // Not secret: which of RTT's two tokens the owner said it is.
      char kindBuf[12] = "";
      Preferences p;
      if (p.begin(k.ns, false)) {
        if (p.isKey("kind")) p.getString("kind", kindBuf, sizeof(kindBuf));
        p.end();
      }
      o["kind"] = kindBuf[0] ? kindBuf : "auto";
    }
  }
  sendDoc(doc);
}
#endif

// ---------------------------------------------------------------- /api/lua
#if defined(LUA_EFFECTS_ENABLED)
static void handleLua() {
  if (isPost()) {
    JsonDocument in(&s_alloc);
    if (!readBody(in)) return;
    // One of show or delete, never both: a caller that means to remove an
    // effect and show another should say so in two calls, in the order it wants.
    const bool hasShow = !in["show"].isNull();
    const bool hasDel  = !in["delete"].isNull();
    if (hasShow && hasDel) REJECT(400, "send show or delete, not both");
    // {"walk":{"i":n,"on":b}}: effect n in or out of the knob's walk and the
    // carousel, by itself (panelSetEffectOn). Show still shows it.
    // Checked here, applied after show is checked too: a request refused is a
    // request that changed nothing.
    long wi = -1;
    char walkName[LUA_EFFECT_NAME_CAP] = "";
    if (!in["walk"].isNull()) {
      if (!intIn(in["walk"]["i"], 0, (long)luaEffectCount() - 1, &wi)) REJECT(400, "walk.i out of range");
      if (!in["walk"]["on"].is<bool>()) REJECT(400, "walk.on must be true or false");
      luaEffectName((uint8_t)wi, walkName, sizeof(walkName));
      // Optional: the name the caller saw at i. An upload or delete in between
      // renumbers the list, and a click must not switch the neighbour.
      const char *want = in["walk"]["name"];
      if (want && strcmp(want, walkName)) REJECT(409, "walk.name is not effect i any more: reload the list");
    }
    long showI = -1;
    if (hasShow && !intIn(in["show"], 0, (long)luaEffectCount() - 1, &showI)) REJECT(400, "show out of range");
    if (wi >= 0 && !panelSetEffectOn(walkName, in["walk"]["on"].as<bool>()))
      REJECT(409, "too many effects switched off to remember another");
#if defined(LUA_STORE_ENABLED)
    if (hasDel) {
      if (originIsForeign()) REJECT(403, "refused: this request came from another origin");
      const char *stem = in["delete"];
      if (!stem || !*stem) REJECT(400, "delete wants the uploaded script's name");
      // Off the page BEFORE the list moves: rescan() renumbers everything above
      // the one removed, and the effect task could otherwise open by an index
      // that has just come to mean a different script.
      luaEffectStop();
      panelShowPage(0);   // the clock, which is always page 0 and always there
      // Removing a file makes LittleFS look for free blocks through the whole filesystem, as an upload does: seconds on
      // the panel, more than the loop's 15 s on the twin (2026-12-30). So the watchdog gets the time an upload gets.
      esp_task_wdt_init(45, true);
      const int rc = luaStoreDelete(stem);
      esp_task_wdt_reset(); esp_task_wdt_init(15, true);   // back to what main.cpp sets
      if (rc == LUA_STORE_ABSENT) REJECT(404, "no uploaded script by that name");
      if (rc != LUA_STORE_OK) REJECT(409, "the script is in use and could not be removed");
      panelEffectsPrune();   // a script uploaded again by the same name starts switched on
      holidayRescan();
    }
#else
    if (hasDel) REJECT(400, "this build stores no uploaded scripts");
#endif
    if (showI >= 0) { holidayTouch(); luaEffectShow((uint8_t)showI); }
    // {"click":true}: the effect's button (px.button), as the knob's click or
    // the remote's OK on its page. For the portal and for Home Assistant.
    if (in["click"].is<bool>() && in["click"].as<bool>()) {
      luaEffectsClick();
#if defined(CAROUSEL_ENABLED)
      carouselNote();          // as the knob's click does: somebody is here
#endif
#if defined(SYNC_EVENTS_ENABLED)
      syncInput(SYNC_IN_PRESS, syncHttpBy());
#endif
    }
  }
  JsonDocument doc(&s_alloc);
  doc["success"] = true;
  doc["current"] = luaEffectCurrent();
  // The number the whole uploaded-script case rests on: what the effect task
  // has left of its 12 KB at its worst moment so far. A reading, not a claim.
  doc["stackFreeMin"] = luaEffectsStackFreeMin();
  JsonArray list = doc["effects"].to<JsonArray>();
  for (uint8_t i = 0; i < luaEffectCount(); i++) {
    // char[] rather than const char*: ArduinoJson stores a const char* by
    // pointer and copies a char*, and this name is in a table an upload can
    // rewrite before the document is serialised.
    char name[LUA_EFFECT_NAME_CAP];
    luaEffectName(i, name, sizeof(name));
    list.add(name);
  }
  // Beside each effect: whether the knob and the carousel visit it.
  JsonArray walk = doc["inWalk"].to<JsonArray>();
  for (uint8_t i = 0; i < luaEffectCount(); i++) {
    char name[LUA_EFFECT_NAME_CAP];
    luaEffectName(i, name, sizeof(name));
    walk.add(panelEffectOn(name));
  }
#if defined(LUA_STORE_ENABLED)
  // What an uploading tool needs to know before it spends the upload.
  JsonObject up = doc["uploaded"].to<JsonObject>();
  up["count"] = luaStoreCount();
  up["slots"] = LUA_USER_MAX;
  up["builtIn"] = (uint8_t)(luaEffectCount() - luaStoreCount());
  up["maxBytes"] = (uint32_t)luaStoreRoomBytesRecent();   // what fits: free room, not a fixed cap; measured within ten minutes
  up["ceiling"] = LUA_USER_SRC_MAX;
  up["maxDepth"] = LUA_USER_DEPTH_MAX;
  up["fsFree"] = (uint32_t)luaStoreFreeBytesRecent();
  JsonArray mine = up["scripts"].to<JsonArray>();
  for (uint8_t i = 0; i < luaStoreCount(); i++) {
    JsonObject o = mine.add<JsonObject>();
    char stem[LUA_STORE_NAME_CAP];
    luaStoreStem(i, stem, sizeof(stem));
    o["i"] = (uint8_t)(luaEffectCount() - luaStoreCount() + i);
    o["name"] = stem;
    o["bytes"] = luaStoreBytes(i);
  }
#endif
  sendDoc(doc);
}
#endif

// ------------------------------------------------------- /api/lua/upload
#if defined(LUA_STORE_ENABLED)
// Chunked like the animation upload, and for the same reason: LittleFS writes
// are slow, loop() stays inside handleClient for the whole transfer, and the
// task watchdog has to be fed per chunk or the board reboots mid-upload.
static const char *s_luaUpErr = nullptr;
// The one buffer every upload message is written into: the handler runs on
// loop()'s task only, and one upload's messages never overlap.
static char s_luaUpMsg[160];
static String      s_luaUpName;
// A POST with no file part never reaches the chunk handler at all, and without
// this the done handler would answer success with the name and index left over
// from the previous upload.
static bool        s_luaUpSeen = false;

static void handleLuaUploadChunk() {
  HTTPUpload &upload = server.upload();  webAlive();
  esp_task_wdt_reset();
  char err[160];
  if (upload.status == UPLOAD_FILE_START) {
    s_luaUpErr = nullptr;
    s_luaUpSeen = true;
    if (originIsForeign()) {
      s_luaUpErr = "refused: this request came from another origin";
      return;
    }
    // The name comes from the query string. A multipart field cannot be read
    // here: WebServer merges _postArgs into _currentArgs only after the whole
    // form is parsed (Parsing.cpp), which is long after UPLOAD_FILE_START.
    s_luaUpName = server.arg("name");
    if (!s_luaUpName.length()) {
      s_luaUpName = upload.filename;
      const int dot = s_luaUpName.lastIndexOf('.');
      if (dot > 0) s_luaUpName.remove(dot);
    }
    // Effects are told apart by the name the banner shows ("my_fx" is MY FX),
    // and the carousel switch is kept by that name. A new script that would
    // read the same as another effect is refused; the same stem replaces.
    char shown[LUA_EFFECT_NAME_CAP], other[LUA_EFFECT_NAME_CAP];
    bool replacing = false;
    for (uint8_t j = 0; j < luaStoreCount() && !replacing; j++)
      replacing = luaStoreStem(j, other, sizeof(other)) && s_luaUpName == other;
    size_t k = 0;
    for (; k < s_luaUpName.length() && k + 1 < sizeof(shown); k++) {
      const char c = s_luaUpName[k];
      shown[k] = c == '_' ? ' ' : (char)toupper((unsigned char)c);
    }
    shown[k] = '\0';
    for (uint8_t j = 0; j < luaEffectCount() && !replacing; j++) {
      luaEffectName(j, other, sizeof(other));
      if (!strcmp(other, shown)) {
        snprintf(s_luaUpMsg, sizeof(s_luaUpMsg), "an effect called %s is already on the panel: pick another name", shown);
        s_luaUpErr = s_luaUpMsg;
        return;
      }
    }
    if (!luaStoreBegin(s_luaUpName.c_str(), err, sizeof(err))) {
      snprintf(s_luaUpMsg, sizeof(s_luaUpMsg), "%s", err);
      s_luaUpErr = s_luaUpMsg;
    }
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (s_luaUpErr) return;
    if (!luaStoreWrite(upload.buf, upload.currentSize)) {
      if (luaStoreUploadTooBig())
        snprintf(s_luaUpMsg, sizeof(s_luaUpMsg), "the script does not fit: over the %u B the filesystem had room for",
                 (unsigned)luaStoreUploadRoom());
      else
        snprintf(s_luaUpMsg, sizeof(s_luaUpMsg), "the filesystem would not take the write");
      s_luaUpErr = s_luaUpMsg;
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (s_luaUpErr) { luaStoreAbort(); return; }
    holidayRescan();
    if (!luaStoreFinish(err, sizeof(err))) {
      snprintf(s_luaUpMsg, sizeof(s_luaUpMsg), "%s", err);
      s_luaUpErr = s_luaUpMsg;
    } else if (luaEffectCurrent() >= (int16_t)(luaEffectCount() - luaStoreCount())) {
      // An uploaded script is on screen, and the file under one of them has
      // just changed. Reopen it: without this, replacing the script that is
      // showing left the chunk compiled from the OLD file running, so a new
      // version looked identical until you left the page and came back. It was
      // reported from the sofa, which is the only place it is visible.
      //
      // Reloading whichever uploaded effect is showing, rather than only the
      // one replaced, is deliberate and cheap: an upload can add a slot and
      // renumber the ones above it, so the index on screen may already mean a
      // different file. The reopen is one file read.
      luaEffectsReload();
    }
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    luaStoreAbort();
    // s_luaUpSeen stays true: the chunk handler did run, and the done handler
    // should say the transfer was cut short rather than that no file arrived.
    // Every START clears both, so nothing leaks into the next request.
    s_luaUpErr = "the upload was cut short";
  }
}

static void handleLuaUploadDone() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  JsonDocument doc(&s_alloc);
  if (!s_luaUpSeen) {
    doc["success"] = false;
    doc["error"] = "the request carried no file: send the script as a multipart part";
    String out;
    serializeJson(doc, out);
    server.send(400, "application/json", out);
    return;
  }
  s_luaUpSeen = false;
  if (s_luaUpErr) {
    doc["success"] = false;
    doc["error"] = s_luaUpErr;
    String out;
    serializeJson(doc, out);
    server.send(strncmp(s_luaUpErr, "refused", 7) == 0 ? 403 : 400, "application/json", out);
    return;
  }
  doc["success"] = true;
  doc["name"] = s_luaUpName;
  // The index it landed on, so a caller can show it without a second round trip.
  int idx = -1;
  for (uint8_t i = 0; i < luaStoreCount(); i++) {
    char stem[LUA_STORE_NAME_CAP];
    luaStoreStem(i, stem, sizeof(stem));
    if (s_luaUpName == stem) idx = (int)(luaEffectCount() - luaStoreCount() + i);
  }
  doc["index"] = idx;
  doc["trial"] = luaEffectsTrialReport();   // what it cost on this panel's processor
  doc["note"] = "no reboot and no flash: select it with POST /api/lua {\"show\": index}";
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}
#endif

// ------------------------------------------------------- /api/lua/source
#if defined(LUA_STORE_ENABLED)
// GET /api/lua/source?name=<script> | ?i=<effect>: an uploaded script's bytes as
// they sit on LittleFS - what was uploaded, unchanged - for the twin's sync,
// which mirrors the effects between a panel and its twin. `name` is the script's
// stem as GET /api/lua lists it (uploaded.scripts[].name) and as {"delete": ...}
// takes it; `i` is its index in GET /api/lua's effects, as {"show": i} takes it.
// Streamed from the file a piece at a time (sendStreamGuarded), never read whole
// into memory: a script may be LUA_USER_SRC_MAX. 400 for neither or both, or an
// i that is not a number; 404 for no uploaded script by that name or at that
// index - a compiled-in effect has no file, it travels with the firmware; 500
// when the file will not open.
//
// Access-Control-Allow-Origin: *, as GET /api/lua has, on the script and on the
// JSON refusals alike (fail() sends through sendJsonBytesGuarded): the virtual
// twin's panel page is served from elsewhere and reads the @name/@about lines
// of a script's header from here for its "This screen" block. A page from any
// site can read an uploaded script the same way - the scripts are the effects
// on the panel, which /api/lua already lists to any page, and nothing else is
// reachable: only a file in the store's own list, never a path. The route is
// cheap: the file is sent a piece at a time, no copy of it held.
static bool readLuaFile(void *ctx, uint32_t, uint8_t *buf, size_t len) {
  return ((File *)ctx)->read(buf, len) == len;
}

static void handleLuaSource() {
  if (webBusyRefuse()) return;           // 2026-12-27: thirty scripts in a row took the radio's memory
  const bool byName = server.hasArg("name"), byIndex = server.hasArg("i");
  if (byName == byIndex) REJECT(400, "send name=<script> or i=<effect index>, one of them");
  const uint8_t count = luaStoreCount();
  const uint8_t builtIn = (uint8_t)(luaEffectCount() - count);
  int slot = -1;
  char stem[LUA_STORE_NAME_CAP];
  if (byIndex) {
    // Digits only: toInt() would read "3x" as 3 and "" as 0.
    const String a = server.arg("i");
    char *end = nullptr;
    const long i = strtol(a.c_str(), &end, 10);
    if (!a.length() || a.length() > 3 || *end || !isdigit((unsigned char)a[0])) REJECT(400, "i must be an effect index");
    // Compiled-in effects come first in the list, uploaded ones after them
    // (handleLua: uploaded.scripts[].i).
    if (i < builtIn) REJECT(404, "that effect is compiled into the firmware: it has no file");
    if (i - builtIn >= count) REJECT(404, "no effect at that index");
    slot = (int)(i - builtIn);
  } else {
    const String want = server.arg("name");
    for (uint8_t j = 0; j < count && slot < 0; j++)
      if (luaStoreStem(j, stem, sizeof(stem)) && want == stem) slot = j;
    if (slot < 0) REJECT(404, "no uploaded script by that name");
  }
  if (!luaStoreStem((uint8_t)slot, stem, sizeof(stem))) REJECT(404, "no uploaded script by that name");
  File f = luaStoreOpen((uint8_t)slot);
  if (!f) REJECT(500, "the script's file would not open");
  // The stem is 1-24 of [A-Za-z0-9_] (lua_store.cpp validStem), so it goes
  // into a header and a quoted filename as it is.
  char disp[48];
  snprintf(disp, sizeof(disp), "inline; filename=\"%s.lua\"", stem);
  server.sendHeader("Content-Disposition", disp);
  server.sendHeader("X-Lua-Name", stem);
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Access-Control-Allow-Origin", "*");
  sendStreamGuarded(200, "text/plain; charset=utf-8", (uint32_t)f.size(), readLuaFile, &f, 0);
  f.close();
}
#endif

// ---------------------------------------------------------------- /api/clips
#if defined(CLIPS_SD_ENABLED)
static void listClips(JsonArray out) {
  File dir = SD_MMC.open(CLIP_SD_DIR);
  if (!dir) return;
  // getNextFileName opens nothing, so the listing holds one file at a time.
  for (String p = dir.getNextFileName(); p.length(); p = dir.getNextFileName()) {
    if (!p.endsWith(".pca")) continue;
    const String name = p.substring(p.lastIndexOf('/') + 1, p.length() - 4);
    if (!animValidName(name.c_str())) continue;
    File f = SD_MMC.open(String(CLIP_SD_DIR "/") + name + ".pca", FILE_READ);
    PcaHeader hdr;
    const bool ok = animValidatePcaMax(f, &hdr, CLIP_SD_MAX_FRAMES);
    const uint32_t bytes = f ? (uint32_t)f.size() : 0;
    if (f) f.close();
    if (!ok) continue;
    JsonObject o = out.add<JsonObject>();
    o["name"] = name;
    o["bytes"] = bytes;
    o["frames"] = hdr.frameCount;
    o["ms"] = hdr.defaultFrameMs;
  }
  dir.close();
}

static const char *clipName(JsonVariantConst v) {
  return v.is<const char *>() && animValidName(v.as<const char *>()) ? v.as<const char *>() : nullptr;
}

static void handleClips() {
  if (isPost()) {
    JsonDocument in(&s_alloc);
    if (!readBody(in)) return;
    bool mount = false;
    if (!optBool(in["mount"], &mount)) REJECT(400, "mount must be a boolean");
    const bool hasPlay = !in["play"].isNull(), hasDelete = !in["delete"].isNull();
    if (hasPlay + hasDelete + mount != 1) REJECT(400, "one of play, delete or mount");
    if (mount) {
      if (!clipSdMount()) REJECT(503, clipSdReason());
    } else {
      const char *name = clipName(hasPlay ? in["play"] : in["delete"]);
      if (!name) REJECT(400, "name must be 1-24 of A-z 0-9 _ -");
      if (!clipSdMounted()) REJECT(503, clipSdReason());
      const String path = clipSdPath(name);
      if (!SD_MMC.exists(path)) REJECT(404, "no such clip on the card");
      if (hasPlay) {
        File f = SD_MMC.open(path, FILE_READ);
        const bool ok = animValidatePcaMax(f, nullptr, CLIP_SD_MAX_FRAMES);
        if (f) f.close();
        if (!ok) REJECT(422, "not a valid clip");
        snprintf(settings.ambientCustomFile, sizeof(settings.ambientCustomFile), CLIP_SD_REF "%s", name);
        ambientCustomInvalidate();
        httpForceAmbient = true;
        httpForceClock = false;
        httpForceViz = false;
      } else {
        ambientCustomInvalidate();  // the reader may hold this very file open
        const bool gone = SD_MMC.remove(path);
        clipSdRefresh();
        if (!gone) REJECT(500, "the card did not delete the clip");
      }
    }
  }
  JsonDocument doc(&s_alloc);
  doc["success"] = true;
  const bool mounted = clipSdMounted();
  JsonObject card = doc["card"].to<JsonObject>();
  card["mounted"] = mounted;
  card["type"] = clipSdCardType();
  card["totalKB"] = (uint32_t)(clipSdTotalBytes() >> 10);
  card["freeKB"] = (uint32_t)(clipSdFreeBytes() >> 10);
  doc["reason"] = clipSdReason();
  const uint64_t room = clipSdFreeBytes() > CLIP_SD_FREE_MARGIN ? clipSdFreeBytes() - CLIP_SD_FREE_MARGIN : 0;
  doc["maxFrames"] = mounted ? CLIP_SD_MAX_FRAMES : 0;
  doc["maxBytes"] = (uint32_t)(room < CLIP_SD_MAX_BYTES ? room : CLIP_SD_MAX_BYTES);
  doc["current"] = settings.ambientCustomFile;
  doc["playing"] = ambientCustomPlaying();
  const ClipSdStats s = clipSdStats();
  static const char *const STATES[] = {"idle", "playing", "failed"};
  JsonObject st = doc["stream"].to<JsonObject>();
  st["state"] = STATES[s.state];
  st["clip"] = s.clip;
  st["frames"] = s.frames;
  st["reads"] = s.reads;
  st["readAvgMs"] = s.readUsAvg / 1000.0f;
  st["readMaxMs"] = s.readUsMax / 1000.0f;
  st["underruns"] = s.underruns;
  st["loops"] = s.loops;
  st["queued"] = s.queued;
  st["stackFree"] = s.stackFree;
  JsonArray clips = doc["clips"].to<JsonArray>();
  if (mounted) listClips(clips);
  sendDoc(doc);
}

// POST /api/clips/upload streams to a temp file on the card with the size cap
// enforced per chunk, validates the finished file, then renames it into place:
// the flash store's upload (web.cpp), with the card's limits.
static File clipUpFile;
static uint32_t clipUpWritten = 0;
static uint32_t clipUpCap = 0;
static String clipUpName;
static const char *clipUpError = "no file in the request";

static void clipUploadAbort(const char *why) {
  if (clipUpFile) clipUpFile.close();
  if (SD_MMC.exists(CLIP_SD_TMP)) SD_MMC.remove(CLIP_SD_TMP);
  clipSdRefresh();
  if (!clipUpError) clipUpError = why;
}

static void handleClipUploadChunk() {
  HTTPUpload &up = server.upload();  webAlive();
  esp_task_wdt_reset();  // a long upload keeps loop() here; same reason as web.cpp's
  if (up.status == UPLOAD_FILE_START) {
    clipUpError = nullptr;
    clipUpWritten = 0;
    if (originIsForeign()) { clipUpError = "refused: this request came from another origin"; return; }
    clipUpName = server.arg("name");
    if (!clipSdMounted()) { clipUpError = clipSdReason(); return; }
    if (!animValidName(clipUpName.c_str())) { clipUpError = "bad name (use 1-24 of A-z 0-9 _ -)"; return; }
    const uint64_t freeB = clipSdFreeBytes();
    const uint64_t room = freeB > CLIP_SD_FREE_MARGIN ? freeB - CLIP_SD_FREE_MARGIN : 0;
    clipUpCap = (uint32_t)(room < CLIP_SD_MAX_BYTES ? room : CLIP_SD_MAX_BYTES);
    if (server.hasArg("bytes")) {  // told the size: refuse before writing a byte
      const long want = server.arg("bytes").toInt();
      if (want <= 0 || (unsigned long)want > CLIP_SD_MAX_BYTES) { clipUpError = "longer than a card clip may be"; return; }
      if ((uint32_t)want > clipUpCap) { clipUpError = "not enough free space on the card"; return; }
      clipUpCap = (uint32_t)want;
    }
    if (clipUpCap < PCA_HEADER_BYTES + PCA_FRAME_BYTES) { clipUpError = "not enough free space on the card"; return; }
    ambientCustomInvalidate();  // lets go of a card clip the reader holds
    clipUpFile = SD_MMC.open(CLIP_SD_TMP, FILE_WRITE);
    if (!clipUpFile) clipUpError = "cannot open a temp file on the card";
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (clipUpError) return;
    if (clipUpWritten + up.currentSize > clipUpCap) { clipUploadAbort("file too large"); return; }
    if (clipUpFile.write(up.buf, up.currentSize) != up.currentSize) { clipUploadAbort("write failed (card full?)"); return; }
    clipUpWritten += up.currentSize;
  } else if (up.status == UPLOAD_FILE_END) {
    if (clipUpError) return;
    clipUpFile.close();
    File f = SD_MMC.open(CLIP_SD_TMP, FILE_READ);
    const bool ok = animValidatePcaMax(f, nullptr, CLIP_SD_MAX_FRAMES);
    if (f) f.close();
    if (!ok) { clipUploadAbort("not a valid .pca clip"); return; }
    const String target = clipSdPath(clipUpName.c_str());
    // Whether FAT's rename replaces an existing file is not verified here, so
    // the old clip goes first; if the rename then fails, it is gone.
    if (SD_MMC.exists(target)) SD_MMC.remove(target);
    if (!SD_MMC.rename(CLIP_SD_TMP, target)) clipUploadAbort("rename failed");
    clipSdRefresh();
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    clipUploadAbort("upload aborted");
  }
}

static void handleClipUploadDone() {
  JsonDocument doc(&s_alloc);
  doc["success"] = clipUpError == nullptr;
  if (clipUpError) doc["error"] = clipUpError;
  else doc["name"] = clipUpName;
  sendDoc(doc, clipUpError ? (strncmp(clipUpError, "refused", 7) == 0 ? 403 : 400) : 200);
  clipUpError = "no file in the request";  // until the next upload starts
}

static void handleClipFrame() {
  const String name = server.arg("name");
  const long i = server.arg("i").toInt();
  if (!clipSdMounted()) REJECT(503, clipSdReason());
  if (!animValidName(name.c_str())) REJECT(400, "name must be 1-24 of A-z 0-9 _ -");
  File f = SD_MMC.open(clipSdPath(name.c_str()), FILE_READ);
  PcaHeader hdr;
  const bool ok = animValidatePcaMax(f, &hdr, CLIP_SD_MAX_FRAMES);
  const size_t head = ok ? PCA_HEADER_BYTES + (size_t)hdr.paletteLen * 2 : 0;
  // PSRAM for the 4 KB, per request, like the documents here.
  uint8_t *buf = ok ? (uint8_t *)heap_caps_malloc(head + PCA_FRAME_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : nullptr;
  const bool read = buf && i >= 0 && i < hdr.frameCount && f.seek(0) && f.read(buf, head) == head &&
                    f.seek(head + (uint32_t)hdr.frameCount * 2 + (uint32_t)i * PCA_FRAME_BYTES) &&
                    f.read(buf + head, PCA_FRAME_BYTES) == PCA_FRAME_BYTES;
  if (f) f.close();
  if (!ok) REJECT(404, "no such clip on the card");
  if (!buf) { failOom(); return; }
  if (read) {
    server.sendHeader("Cache-Control", "no-store");
    server.send_P(200, "application/octet-stream", (PGM_P)buf, head + PCA_FRAME_BYTES);
  }
  heap_caps_free(buf);
  if (!read) REJECT(400, "i out of range, or the card did not read");
}
#endif

// Every panel route goes through the queue's door. One place, so a route
// added later cannot quietly slip past it - which is how the settings write
// and all of these were outside it until 2026-09-20.
static WebServer::THandlerFunction gated(WebServer::THandlerFunction fn) {
  return [fn]() { if (webBusyRefuse()) return; fn(); };
}

static void route(const char *uri, WebServer::THandlerFunction fn) {
  const WebServer::THandlerFunction g = gated(fn);
  server.on(uri, HTTP_GET, g);
  server.on(uri, HTTP_POST, g);
}

// A route that only reads: GET alone, through the same door. A POST to it
// finds no handler and answers 404, as for any route that is not there.
// Unused in a build without the Lua store, its one caller so far.
__attribute__((unused)) static void routeGet(const char *uri, WebServer::THandlerFunction fn) {
  server.on(uri, HTTP_GET, gated(fn));
}

void panelWebBegin() {
  // readBody() needs Content-Type. setupWebServer() collects it: WebServer keeps
  // one list of request headers, and a call here would replace the page's.
  route("/api/panel", handlePanel);
  route("/api/knob", handleKnob);
#if defined(FLIGHTBOARD_ENABLED)
  route("/api/flightboard", handleFlightboard);
#endif
#if defined(RAILBOARD_ENABLED)
  route("/api/railboard", handleRailboard);
#endif
#if defined(WORLDCLOCK_ENABLED)
  route("/api/worldclock", handleWorldclock);
#endif
#if defined(YACHTRADAR_ENABLED)
  route("/api/yachtradar", handleYachtradar);
#endif
#if defined(PANEL_KEYS_ENABLED)
  route("/api/keys", handleKeys);
#endif
#if defined(SYNC_EVENTS_ENABLED)
  route("/api/sync/listen", handleSyncListen);
#endif
#if defined(LUA_EFFECTS_ENABLED)
  route("/api/lua", handleLua);
#if defined(LUA_STORE_ENABLED)
  // Not route(), like the other upload routes: webBusyRefuse() would reject a
  // transfer that is already in flight. serverOnUpload, not server.on: a body
  // that is not a multipart file must not reach the chunk handler (upload_route.h).
  serverOnUpload(server, "/api/lua/upload", handleLuaUploadDone, handleLuaUploadChunk);
  // Through the door, unlike the upload: a script can be half a megabyte, a
  // large response like the portal's own, and refusing it costs nothing yet.
  routeGet("/api/lua/source", handleLuaSource);
#endif
#endif
#if defined(ITELEX_ENABLED)
  telexWebBegin();                     // /telex, /api/telex
#endif
#if defined(AGENT_ENABLED)
  agentWebBegin();                     // /agent, /api/agent
#if defined(TRANSIT_ENABLED)
  transitWebBegin();                   // /transit, /api/transit
#if defined(HOME_ENABLED)
  homeWebBegin();                      // /home, /api/home
#endif
#endif
  sdJournalWebBegin();                 // /api/journal
  sdFilesWebBegin();                   // /sd, /api/sd
#if defined(XIAO_LINK_ENABLED)
  senseWebBegin();                     // /sense, /api/sense
#endif
#if defined(AGENT_TEST_HOST) && defined(XIAO_LINK_ENABLED)
  server.on("/api/link/test", HTTP_ANY, []() {          // the test build only: hex=a75c... in, what the panel says out
    const String h = server.arg("hex");
    for (size_t i = 0; i + 1 < h.length(); i += 2) { const uint8_t b = (uint8_t)strtoul(h.substring(i, i + 2).c_str(), nullptr, 16); linkTestFeed(&b, 1); }
    const uint8_t *p;
    const size_t n = linkTestTake(&p);
    String o;
    char x[3];
    for (size_t i = 0; i < n; i++) { snprintf(x, sizeof x, "%02x", p[i]); o += x; }
    server.send(200, "text/plain", o);
  });
#endif
#endif
#if defined(MEDIAPLAYER_ENABLED)
  route("/api/media", handleMedia);
#endif
#if defined(MARKET_ENABLED)
  route("/api/market", handleMarket);
#endif
#if defined(CLIPS_SD_ENABLED)
  route("/api/clips", handleClips);
  serverOnUpload(server, "/api/clips/upload", handleClipUploadDone, handleClipUploadChunk);
  server.on("/api/clips/frame", HTTP_GET, handleClipFrame);
#endif
}

#endif  // CONTROL_ENCODER_ENABLED
