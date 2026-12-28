// See night_clock.h.
#include "night_clock.h"
#if defined(NIGHT_CLOCK_ENABLED)
#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <WebServer.h>
#include <time.h>
#include "../config/config.h"
#include "../display/display.h"
#include "../weather/weather.h"
#include "../web/web.h"
#include "../web/web_panel.h"
#include "night_layout.h"
#if defined(AGENT_ENABLED)
#include "../agent/agent.h"
#endif
#if defined(XIAO_LINK_ENABLED)
#include "../link/link.h"
#endif

namespace {
struct Night { bool on = true, dark = false; uint16_t from = 23 * 60, to = 7 * 60; uint8_t level = 7; } S;
bool s_loaded = false, s_window = false, s_wasHeld = false;
uint32_t s_awayUntil = 0, s_showUntil = 0, s_editUntil = 0, s_saveMs = 0, s_rampMs = 0, s_tryUntil = 0, s_turnMs = 0;
nightface::Look s_look;
bool s_drawn = false;                            // s_look has been on the screen: a change of it may fade

// How faint. The driver lights a dot for at least one step of its row, so below 2 of 255 its brightness ends, and what is
// left is the number of its eight planes that are lit: kShade are the values whose light is 1, 3, 7 ... 255 of 255 by its
// table (cie_luts.h). Each level is a third to a half more light than the one before.
const uint8_t kShade[9] = {0, 5, 23, 47, 73, 105, 145, 193, 255};
const uint8_t kLevels = 18;
const uint32_t kAway = 120000, kEdit = 10000;    // quiet before the night's clock is back; how long its brightness stays under the knob
const struct { uint8_t panel, shade; } kLevel[kLevels] = {{2, 2}, {2, 3}, {2, 4}, {2, 5}, {2, 6}, {2, 7}, {2, 8}, {5, 8}, {7, 8}, {9, 8}, {13, 8}, {17, 8}, {23, 8}, {31, 8}, {43, 8}, {59, 8}, {81, 8}, {111, 8}};

void load() {
  if (s_loaded) return;
  s_loaded = true;
  Preferences p;
  if (!p.begin("night", true)) return;
  S.on = p.getBool("on", S.on); S.dark = p.getBool("dark", S.dark);
  S.from = p.getUShort("from", S.from) % 1440; S.to = p.getUShort("to", S.to) % 1440;
  S.level = constrain(p.getUChar("level", S.level), 1, kLevels);
  p.end();
}
void save() {
  s_saveMs = 0;
  Preferences p;
  if (!p.begin("night", false)) return;
  p.putBool("on", S.on); p.putBool("dark", S.dark); p.putUShort("from", S.from); p.putUShort("to", S.to); p.putUChar("level", S.level);
  p.end();
}
bool before(uint32_t until) { return until && (int32_t)(until - millis()) > 0; }
uint32_t later(uint32_t ms) { const uint32_t t = millis() + ms; return t ? t : 1; }
bool covered() {
#if defined(AGENT_ENABLED)
  return agentOnScreen();
#else
  return false;
#endif
}
// Going to bed: the first minute glides down from the brightest level to the set one.
int level() {
  const uint32_t t = millis() - s_rampMs;
  return s_rampMs && t < 60000 ? S.level + (int)((kLevels - S.level) * (60000 - t) / 60000) : S.level;
}
int minutes(const char *t) {
  int h, m;
  return t && sscanf(t, "%d:%d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60 ? h * 60 + m : -1;
}
void handle() {
  if (server.method() == HTTP_POST) {
    JsonDocument in(webJsonAllocator());
    if (webOriginForeign()) { server.send(403, "application/json", "{\"success\":false,\"error\":\"another origin\"}"); return; }
    if (deserializeJson(in, server.arg("plain"))) { server.send(400, "application/json", "{\"success\":false,\"error\":\"not JSON\"}"); return; }
    const int from = in["from"].is<const char *>() ? minutes(in["from"]) : S.from, to = in["to"].is<const char *>() ? minutes(in["to"]) : S.to;
    const int lev = in["level"] | (int)S.level;
    if (from < 0 || to < 0 || lev < 1 || lev > kLevels) { server.send(400, "application/json", "{\"success\":false,\"error\":\"from and to are HH:MM, level is 1 to 18\"}"); return; }
    S.from = from; S.to = to; S.level = lev;
    S.on = in["on"] | S.on; S.dark = in["dark"] | S.dark;
    if (in["on"].is<bool>() || in["from"].is<const char *>()) s_awayUntil = 0;
    if (in["try"].is<bool>()) { s_tryUntil = in["try"] ? later(60000) : 0; s_awayUntil = 0; }
    save();
  }
  JsonDocument d(webJsonAllocator());
  char t[6];
  d["success"] = true; d["on"] = S.on; d["dark"] = S.dark; d["level"] = S.level; d["levels"] = kLevels;
  snprintf(t, sizeof t, "%02u:%02u", S.from / 60, S.from % 60); d["from"] = t;
  snprintf(t, sizeof t, "%02u:%02u", S.to / 60, S.to % 60); d["to"] = t;
  d["now"] = nightOnScreen(); d["trying"] = before(s_tryUntil);
  String s; serializeJson(d, s);
  server.send(200, "application/json", s);
}
}  // namespace

void nightLoop() {
  load();
  static uint32_t lookMs = 0;
  if (millis() - lookMs >= 500 || !lookMs) {
    lookMs = millis() | 1;
    const time_t t = time(nullptr);
    struct tm l;
    localtime_r(&t, &l);
    const int m = l.tm_hour * 60 + l.tm_min;
    s_window = S.on && t > 1700000000 && S.from != S.to && (S.from < S.to ? m >= S.from && m < S.to : m >= S.from || m < S.to);
    if (!s_window && !before(s_tryUntil)) s_awayUntil = 0;
    const bool held = nightHolds();
    if (held && !s_wasHeld) { s_rampMs = s_window && !before(s_tryUntil) && millis() > 120000 && m == S.from ? later(0) : 0; s_drawn = false; }
    s_wasHeld = held;
    if (held) {
      weatherNoteShown();                        // keeps the forecast coming
      nightface::Look n = s_look;
      n.hour = l.tm_hour; n.minute = l.tm_min;
      const WeatherData w = getWeather();
      n.out = w.valid && weatherConfigured();
      n.outC = (int)lroundf(w.tempC); n.sky = weatherIconFromCode(w.weatherCode);
      const int rise = minutes(w.sunrise), set = minutes(w.sunset);
      n.moon = rise >= 0 && set >= 0 ? m < rise || m >= set : m < 6 * 60 || m >= 21 * 60;
      float c = 0, h = 0;
#if defined(XIAO_LINK_ENABLED)
      if (linkRoom(c, h)) { n.room = true; n.roomC = (int)lroundf(c); } else n.room = false;      // the panel's own sensor tells of the panel's warmth
#endif
      (void)c; (void)h;
      if (n.hour != s_look.hour || n.minute != s_look.minute) { n.wasHour = s_look.hour; n.wasMinute = s_look.minute; s_turnMs = s_drawn ? later(0) : 0; }
      s_look = n;
    }
  }
  if (s_saveMs && millis() - s_saveMs > 3000) save();
  static bool had = false;
  const bool has = s_window || before(s_tryUntil);
  if (has || had) refreshDisplayBrightnessNow(); // costs nothing while it is the same
  had = has;
}
bool nightAt(int m) { load(); return S.on && S.from != S.to && (S.from < S.to ? m >= S.from && m < S.to : m >= S.from || m < S.to); }
bool nightHolds() { return (s_window || before(s_tryUntil)) && !before(s_awayUntil); }
bool nightOnScreen() { return nightHolds() && !covered(); }
bool nightBrightness(uint8_t &out) {
  if (!s_window && !before(s_tryUntil)) return false;
  if (nightOnScreen()) out = kLevel[level() - 1].panel;
  else out = max(4, settings.displayBrightness / 6);      // the agent's answer, or the panel given back: still a bedroom
  return true;
}
int nightHz() { return s_turnMs && millis() - s_turnMs < 1200 ? 20 : 5; }
void nightRender() {
  const uint32_t now = millis();
  const int on = kLevel[level() - 1].shade;
  auto dot = [](int x, int y, int shade) { display.drawPixelRGB888(x, y, kShade[shade > 8 ? 8 : shade], 0, 0); };
  if (S.dark && !before(s_showUntil) && !before(s_tryUntil)) return;
  nightface::Look l = s_look;
  l.turn = s_turnMs && now - s_turnMs < 1000 ? (now - s_turnMs) / 1000.0f : 1;
  if (before(s_editUntil)) {                     // its brightness is under the knob, in place of the second line
    l.room = l.out = false;
    for (int i = 0; i < kLevels; i++) nightface::box(dot, 11 + i * 6, 53, 3, i < S.level ? 3 : 1, on);
  }
  nightface::draw(dot, l, on);
  s_drawn = true;
}
// Somebody has the panel, a hand or the agent: the night waits for quiet, and two minutes after it takes the screen again.
void nightTouch() { if (s_window || before(s_tryUntil)) { s_awayUntil = later(kAway); s_editUntil = 0; } }
bool nightEvent(CtrlEvent e) {
  if (!nightHolds()) { nightTouch(); return false; }
  const bool turn = e == CTRL_CW || e == CTRL_CCW, edit = before(s_editUntil);
  if (turn && !edit) { nightTouch(); return true; }          // the panel is back; the turn after this one is already a turn of it
  if (turn) {
    S.level = constrain((int)S.level + (e == CTRL_CW ? 1 : -1), 1, (int)kLevels);
    s_rampMs = 0; s_saveMs = later(0);
  }
  s_editUntil = turn || !edit ? later(kEdit) : 0;              // a press goes into the brightness, and out
  s_showUntil = later(kEdit);
  return true;
}
void nightWords(String &out) {
  load();
  char t[64];
  snprintf(t, sizeof t, "%02u:%02u-%02u:%02u", S.from / 60, S.from % 60, S.to / 60, S.to % 60);
  out = String("ночные часы ") + (S.on ? t : "выключены") + ", яркость " + S.level + " из " + kLevels;
}
bool nightSet(int on, const char *from, const char *to, int lev, String &said) {
  load();
  const int a = from[0] ? minutes(from) : S.from, b = to[0] ? minutes(to) : S.to;
  if (a < 0 || b < 0) { said = "from и to: время ЧЧ:ММ"; return false; }
  if (lev != -1 && (lev < 1 || lev > kLevels)) { said = String("ночная яркость от 1 до ") + kLevels; return false; }
  S.from = a; S.to = b;
  if (lev != -1) S.level = lev;
  if (on >= 0) S.on = on;
  if (on >= 0 || from[0]) s_awayUntil = 0;
  save();
  nightWords(said);
  return true;
}
void nightWebBegin() { load(); server.on("/api/night", handle); }
#endif
