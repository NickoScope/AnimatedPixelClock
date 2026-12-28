#include "home.h"
#if defined(HOME_ENABLED)
#include <ArduinoJson.h>
#include <Preferences.h>
#include <WebServer.h>
#include <math.h>
#include "home_page.h"
#include "../cards/cards.h"
#include "../climate/climate.h"
#include "../config/config.h"
#include "../config/settings.h"
#include "../link/link.h"
#include "../media/media.h"
#include "../mqtt/mqtt_bus.h"
#include "../sound/sound.h"
#include "../viz/visualizer.h"
#include "../web/web.h"

extern WebServer server;

namespace {
enum Walk : uint8_t { NEVER, WITH_MUSIC, ALWAYS };
uint8_t  s_walk = WITH_MUSIC;              // when the visualizer stands among the screens
bool     s_auto = false;                   // and comes by itself when music begins
bool     s_music = false, s_raw = false;   // music, as it stands for some seconds; as it is now
uint32_t s_rawMs = 0;
bool     s_ours = false;                   // it is on the screen because music brought it
const uint32_t kSettleMs = 4000;           // a pause between two songs is no end of the music

// The panel's own loudspeaker, or the player Home Assistant follows, when a microphone of the Sense can hear it.
bool musicNow() {
  if (soundMusic()) return true;
#if defined(MEDIAPLAYER_ENABLED)
  if (linkPart("sound") && media::ready() && !media::stale() && media::now().st == media::ST_PLAYING) return true;
#endif
  return false;
}
void save() {
  Preferences p;
  if (!p.begin("home", false)) return;
  p.putUChar("vizWalk", s_walk); p.putBool("vizAuto", s_auto); p.end();
}
void refuse(int code, const char *why) { JsonDocument d; d["success"] = false; d["error"] = why; String s; serializeJson(d, s); server.send(code, "application/json", s); }
void put(JsonObject o, const char *k, const char *key) { float v; if (linkValue("i2c", key, v, 60000) && !isnan(v)) o[k] = roundf(v * 10) / 10; }

void state(const char *said = nullptr) {
  JsonDocument d;
  d["success"] = true; if (said) d["said"] = said;
  JsonObject v = d["viz"].to<JsonObject>();
  v["walk"] = s_walk; v["auto"] = s_auto; v["style"] = settings.vizStyle; v["music"] = s_music;
  JsonObject n = d["notify"].to<JsonObject>();
  n["on"] = settings.notifyEnabled; n["top"] = settings.notifyPosition == 1;
  JsonObject b = d["bus"].to<JsonObject>();
  b["set"] = mqttBusConfigured(); b["up"] = mqttBusConnected(); b["base"] = MQTT_BASE;
  JsonArray c = d["cards"].to<JsonArray>();
  for (uint8_t i = 0; i < cardsCount(); i++) { JsonObject o = c.add<JsonObject>(); o["name"] = cardsName(i); o["title"] = cardsTitle(i); }
  JsonObject r = d["climate"].to<JsonObject>();
  r["on"] = settings.climateEnabled && settings.climateHa;
  float t, h; const bool room = linkRoom(t, h); r["there"] = room;
  if (room) { put(r, "t", "temp"); put(r, "rh", "hum"); put(r, "hpa", "press"); put(r, "air", "air"); }
  JsonObject s = d["bright"].to<JsonObject>();
  s["now"] = settings.displayBrightness ? max(1, (settings.displayBrightness * 100 + 127) / 255) : 0;
  s["dims"] = settings.enableScheduledDimming; s["dimFrom"] = settings.dimStartHour; s["dimTo"] = settings.dimEndHour;
  String out; serializeJson(d, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", out);
}

void post() {
  if (webOriginForeign() || webHostForeign()) return refuse(403, "refused: this request came from another origin");
  if (!server.header("Content-Type").startsWith("application/json")) return refuse(415, "Content-Type must be application/json");
  JsonDocument in;
  if (server.clientContentLength() > 2048 || deserializeJson(in, server.arg("plain")) || !in.is<JsonObject>()) return refuse(400, "invalid JSON");
  bool kept = false, own = false;
  if (in["walk"].is<int>()) { const int w = in["walk"]; if (w < NEVER || w > ALWAYS) return refuse(400, "walk is 0, 1 or 2"); s_walk = (uint8_t)w; own = true; }
  if (in["auto"].is<bool>()) { s_auto = in["auto"]; own = true; }
  if (in["style"].is<int>()) { settings.vizStyle = normalizeVizStyle(in["style"].as<int>()); kept = true; }
  if (in["notify"].is<bool>()) { settings.notifyEnabled = in["notify"]; kept = true; }
  if (in["top"].is<bool>()) { settings.notifyPosition = in["top"].as<bool>() ? 1 : 0; kept = true; }
  if (in["climate"].is<bool>()) { settings.climateHa = in["climate"]; if (settings.climateHa) settings.climateEnabled = true; kept = true; climateSettingsChanged(); }
  if (in["card"].is<bool>()) {                    // a card for a minute, by the same road Home Assistant's come
    if (!mqttBusConnected()) return refuse(503, "нет связи с брокером MQTT");
    if (!mqttBusPublish(MQTT_BASE "/card/proba", in["card"].as<bool>() ? "{\"title\":\"ПРОБА\",\"text\":\"Карточка дошла\",\"color\":\"#FFC87F\",\"lifetime\":60}" : "", false)) return refuse(503, "не отправилось");
    if (own) save();
    if (kept) saveSettings();
    return state("Карточка отправлена, она стоит среди экранов минуту.");
  }
  if (own) save();
  if (kept) saveSettings();
  if (!own && !kept) return refuse(400, "нечего менять");
  state("Сохранено");
}
}  // namespace

void homeBegin() {
  Preferences p;
  if (!p.begin("home", true)) return;
  s_walk = min<uint8_t>(p.getUChar("vizWalk", WITH_MUSIC), ALWAYS); s_auto = p.getBool("vizAuto", false); p.end();
}
bool homeVizVisited() { return s_walk == ALWAYS || (s_walk == WITH_MUSIC && s_music); }
bool homeVizHolds() { return s_ours; }
int homeVizTurn(bool onViz, bool busy) {
  static uint32_t looked = 0;
  if (millis() - looked < 250) return 0;
  looked = millis();
  const bool now = musicNow();
  if (now != s_raw) { s_raw = now; s_rawMs = millis(); }
  if (s_ours && !onViz) s_ours = false;            // somebody turned away: not again until music begins anew
  if (s_raw == s_music || millis() - s_rawMs < kSettleMs) return 0;
  s_music = s_raw;
  if (s_music && s_auto && !onViz && !busy) { s_ours = true; return +1; }
  if (!s_music && s_ours) { s_ours = false; return -1; }
  return 0;
}
void homeWebBegin() {
  server.on("/home", HTTP_GET, []() { webSendPage(kHomePage); });
  server.on("/api/home", HTTP_GET, []() { if (webHostForeign()) return refuse(403, "wrong host"); state(); });
  server.on("/api/home", HTTP_POST, post);
}
#endif
