// The tool "settings": what the owner can change on the portal and the agent may change for him. The owner's word of
// 2026-12-27. The same setters the portal and the knob use, with their limits. Not here, on purpose: the network, keys, PIN,
// updates, restarts, the factory reset, deleting files.
#include "settings_tool.h"
#if defined(AGENT_ENABLED)
#include <Arduino.h>
#include <SD_MMC.h>
#include "../ambient/ambient.h"
#include "../ambient/anim_store.h"
#include "../clips/clip_sd.h"
#include "../config/config.h"
#include "../config/settings.h"
#include "../control/clock_styles.h"
#include "../display/display.h"
#include "../flightboard/flightboard.h"
#include "../lua/lua_effects.h"
#include "../lua/lua_store.h"
#if defined(MARKET_ENABLED)
#include "../market/market.h"
#include "../market/market_layout.h"
#endif
#include "../night/night_clock.h"
#include "../panel/panel.h"
#include "../sound/sound.h"
#if defined(TRANSIT_ENABLED)
#include "../transit/transitions.h"
#endif
#include "../viz/visualizer.h"
#include "../worldclock/worldclock.h"
extern bool httpForceViz, httpForceClock, httpForceAmbient;

namespace {
const struct { uint8_t id; const char *name; } kViz[] = {{0, "Classic EQ"}, {1, "Neon Mirror"}, {2, "Phosphor Waterfall"}, {3, "Purple LED Stage"},
  {5, "Starfield Overdrive"}, {6, "Oscilloscope"}, {7, "Prism EQ"}, {8, "Neon Mirror+"}, {9, "Spectrogram"}, {10, "Radial Bloom"}, {11, "Beat Particles"},
  {12, "Scope Afterglow"}, {13, "Twin VU"}, {14, "Synthwave Grid"}};                     // the portal's list, held to it by functions_check.py
const char *vizName(int id) { for (const auto &v : kViz) if (v.id == id) return v.name; return "?"; }
const struct { const char *name; uint8_t key; } kPages[] = {{"world", PANEL_KEY_WORLD}, {"flights", PANEL_KEY_FLIGHTS}, {"trains", PANEL_KEY_TRAINS},
  {"yachts", PANEL_KEY_YACHTS}, {"cards", PANEL_KEY_CARDS}, {"lua", PANEL_KEY_LUA}, {"media", PANEL_KEY_MEDIA}, {"market", PANEL_KEY_MARKET}};

}  // namespace
// The knob inside the visualizer: the next style, its name for the toast. The flash is written once the hand rests: main.cpp.
const char *vizTurn(int by) {
  const int n = sizeof kViz / sizeof *kViz;
  int at = 0;
  for (int i = 0; i < n; i++) if (kViz[i].id == settings.vizStyle) at = i;
  at = (at + by % n + n) % n;
  settings.vizStyle = kViz[at].id;
  vizNoteForced();                                    // shown in silence too, while it is being chosen
  return kViz[at].name;
}
namespace {
// Letters without their case, Russian too.
String low(const String &s) {
  String o;
  for (size_t i = 0; i < s.length(); i++) {
    const uint8_t c = s[i], d = i + 1 < s.length() ? s[i + 1] : 0;
    if (c == 0xD0 && d >= 0x90 && d <= 0x9F) { o += (char)0xD0; o += (char)(d + 0x20); i++; }
    else if (c == 0xD0 && d >= 0xA0 && d <= 0xAF) { o += (char)0xD1; o += (char)(d - 0x20); i++; }
    else o += (char)tolower(c);
  }
  return o;
}
bool like(const char *a, const String &b) { return b.length() && low(a) == low(b); }
bool part(const char *a, const String &b) { return b.length() > 1 && low(a).indexOf(low(b)) >= 0; }
int store(const String &name) {
  for (uint8_t i = 0; i < luaStoreCount(); i++) {
    char a[40], b[40];
    if ((luaStoreStem(i, a, sizeof a) && like(a, name)) || (luaStoreName(i, b, sizeof b) && like(b, name))) return i;
  }
  return -1;
}
bool byAgent(const char *src) { const char *p = src ? strstr(src, "-- @by agent\n") : nullptr; return p && p - src < 400; }

void all(String &o) {
  const PanelCarousel &c = panelCarousel();
  o = String("яркость ") + (settings.displayBrightness * 100 + 127) / 255 + " %; экран " + (isDisplayForcedOff() ? "погашен" : "включён") + "; стиль часов: ";
  for (const ClockStyleEntry &e : kClockStyles) if (e.id == settings.clockStyle) o += e.name;
  o += String("; автосмена ") + (c.enabled ? "включена" : "выключена") + ", начинается через " + c.idleS + " с, на экран " + (c.slotS ? String(c.slotS) + " с" : String("у каждого своё"));
#if defined(NIGHT_CLOCK_ENABLED)
  String n; nightWords(n); o += "; " + n;
#endif
#if defined(WORLDCLOCK_ENABLED)
  WcCity w;
  o += "; города мировых часов: ";
  for (int id = 0, k = 0; id < WC_ID_CUSTOM + WC_CUSTOM_MAX; id++) if (worldClockCity((uint8_t)id, &w)) { if (k++) o += ", "; o += w.name; if (id == worldClockHome()) o += " (дом)"; }
#endif
#if defined(FLIGHTBOARD_ENABLED)
  FbAirport a;
  o += "; аэропорты: ";
  for (int id = 0, k = 0; id < 256; id++) if (flightboardAirportById((uint8_t)id, &a)) { if (k++) o += ", "; o += String(a.name) + " " + a.icao; if (id == flightboardAirportId()) o += " (выбран)"; }
#endif
#if defined(RAILBOARD_ENABLED)
  o += String("; станция поездов ") + panelRailStation();
#endif
  o += "; визуализатор: ";
  o += vizName(settings.vizStyle);
  o += "; вне обхода:";
  for (const auto &p : kPages) if (!panelPageEnabled(p.key)) o += String(" ") + p.name;
}
}  // namespace

bool settingsAct(const String &op, const String &name, int value, int on, const String &from, const String &to, String &said) {
  if (op == "get") { all(said); return true; }
  if (op == "brightness") {
    if (value < 1 || value > 100) { said = "яркость от 1 до 100"; return false; }
    setDisplayBrightnessPercent((uint8_t)value);
    said = String("яркость ") + value + " %";
    return true;
  }
  if (op == "screen") {
    if (on < 0) { said = "нужно on: true или false"; return false; }
    setDisplayForcedOff(!on);
    said = on ? "экран включён" : "экран погашен; зажечь: settings screen, on true, или выключить и включить питание";
    return true;
  }
  if (op == "clock") {
    for (int pass = 0; pass < 2; pass++) for (const ClockStyleEntry &e : kClockStyles)
      if (pass ? part(e.name, name) : like(e.name, name)) { if (!panelShowStyle(e.id)) { said = "экран сейчас занят"; return false; } said = String("часы ") + e.name + " на экране"; return true; }
    said = "такого стиля нет, есть:";
    for (const ClockStyleEntry &e : kClockStyles) said += String(" ") + e.name + ";";
    return false;
  }
  if (op == "carousel") {
    PanelCarousel c = panelCarousel();
    if (on >= 0) c.enabled = on;
    if (value >= 0) c.slotS = (uint16_t)min(value, 65535);
    if (name == "abc" || name == "made") c.byName = name == "abc";
    else if (name.length()) { said = "порядок экранов, name: abc (по алфавиту) или made (по мере создания)"; return false; }
    if (!panelSetCarousel(c)) { said = "время на экран: 0 (у каждого своё) или от 5 до 3600 секунд"; return false; }
    said = String("автосмена ") + (c.enabled ? "включена" : "выключена") + (c.slotS ? ", " + String(c.slotS) + " с на экран" : String(", у каждого экрана своё время")) + (c.byName ? ", экраны по алфавиту" : ", экраны по мере создания");
    return true;
  }
  if (op == "walk") {                                         // in or out of what the knob and the carousel visit; show works still
    if (on < 0) { said = "нужно on: true или false"; return false; }
    for (const auto &p : kPages) if (like(p.name, name)) { panelSetPageEnabled(p.key, on); said = on ? "в обходе" : "убран из обхода"; return true; }
    for (uint8_t i = 0; i < luaEffectCount(); i++) { char n[40]; luaEffectName(i, n, sizeof n); if (like(n, name)) { if (!panelSetEffectOn(n, on)) { said = "список исключений полон"; return false; } said = on ? "в обходе" : "убран из обхода"; return true; } }
    said = "такого экрана нет: имена в panel screens, группы: world flights trains yachts cards lua media market";
    return false;
  }
#if defined(NIGHT_CLOCK_ENABLED)
  if (op == "night") return nightSet(on, from.c_str(), to.c_str(), value, said);
#endif
#if defined(WORLDCLOCK_ENABLED)
  if (op == "city") {
    WcCity w;
    for (int pass = 0; pass < 2; pass++) for (int id = 0; id < WC_ID_CUSTOM + WC_CUSTOM_MAX; id++)
      if (worldClockCity((uint8_t)id, &w) && (pass ? part(w.name, name) : like(w.name, name))) { const char *e = panelSetWorldHome((uint8_t)id); said = e ? String(e) : String("дом: ") + w.name; return !e; }
    said = "такого города в списке нет: новый добавляют на портале, World clock";
    return false;
  }
#endif
#if defined(FLIGHTBOARD_ENABLED)
  if (op == "airport") {
    FbAirport a;
    for (int pass = 0; pass < 2; pass++) for (int id = 0; id < 256; id++)
      if (flightboardAirportById((uint8_t)id, &a) && (like(a.icao, name) || like(a.iata, name) || (pass ? part(a.name, name) : like(a.name, name)))) {
        const FbDirMode d = from == "departures" ? FB_DIR_DEP : from == "arrivals" ? FB_DIR_ARR : FB_DIR_ALT;
        if (!panelSetFlightboard((uint8_t)id, d)) { said = "табло не приняло"; return false; }
        said = String("табло: ") + a.name + ", " + a.icao;
        return true;
      }
    said = "такого аэропорта в списке нет: новый добавляют на портале, Now showing";
    return false;
  }
#endif
#if defined(RAILBOARD_ENABLED)
  if (op == "station") {
    String c = name; c.toUpperCase();
    if (!panelSetRailStation(c.c_str())) { said = "нужен код станции из трёх латинских букв, например GLD"; return false; }
    said = "станция поездов " + c;
    return true;
  }
#endif
#if defined(MARKET_ENABLED)
  if (op == "market") {                                       // the span of time all four pages show
    if (!market::ready()) { said = "биржа сейчас не работает"; return false; }
    String list;
    const uint16_t mask = market::presetsAvailable(market::model());
    for (int i = 0; i < market::kPresets; i++) if (mask & (1u << i)) {
      list += String(" ") + market::kPresetKeys[i];
      if (like(market::kPresetKeys[i], name)) { market::noteWindow((uint8_t)i); said = String("окно биржи ") + market::kPresetKeys[i]; return true; }
    }
    said = "такого окна нет, есть:" + list;
    return false;
  }
#endif
  if (op == "visualizer") {
    int k = -1;
    for (int pass = 0; pass < 2 && k < 0; pass++) for (const auto &v : kViz) if (k < 0 && (pass ? part(v.name, name) : like(v.name, name))) k = v.id;
    if (name.length() && k < 0) { said = "такого вида нет, есть:"; for (const auto &v : kViz) said += String(" ") + v.name + ";"; return false; }
    if (k >= 0 && k != settings.vizStyle) { settings.vizStyle = normalizeVizStyle(k); saveSettings(); }
    if (on) { panelShowPage(0); httpForceViz = true; httpForceClock = httpForceAmbient = false; vizNoteForced(); } else httpForceViz = false;
    said = on ? String("визуализатор ") + vizName(settings.vizStyle) : String("визуализатор выключен");
    return true;
  }
#if defined(CLIPS_SD_ENABLED)
  if (op == "clip") {                                         // a film from the card; without a name: which there are; on false: off
    if (on == 0) { httpForceAmbient = false; said = "клип остановлен"; return true; }
    if (!clipSdMounted()) { said = "нет SD-карты"; return false; }
    File d = SD_MMC.open(CLIP_SD_DIR);
    String found, list;
    for (String p = d ? d.getNextFileName() : String(); p.length(); p = d.getNextFileName()) {
      if (!p.endsWith(".pca")) continue;
      const String n = p.substring(p.lastIndexOf('/') + 1, p.length() - 4);
      list += (list.length() ? ", " : "") + n;
      if (like(n.c_str(), name) || (!found.length() && part(n.c_str(), name))) found = n;
    }
    if (d) d.close();
    if (!found.length()) { said = list.length() ? "клипы на карте: " + list : String("клипов на карте нет"); return !name.length(); }
    File f = SD_MMC.open(clipSdPath(found.c_str()), FILE_READ);
    const bool good = animValidatePcaMax(f, nullptr, CLIP_SD_MAX_FRAMES);
    if (f) f.close();
    if (!good) { said = "клип испорчен"; return false; }
    snprintf(settings.ambientCustomFile, sizeof settings.ambientCustomFile, CLIP_SD_REF "%s", found.c_str());
    ambientCustomInvalidate();
    panelShowPage(0);
    httpForceAmbient = true; httpForceClock = httpForceViz = false;
    said = "играет клип " + found;
    return true;
  }
#endif
#if defined(SOUND_ENABLED)
  if (op == "drop_station") { String why; const bool ok = soundForget(name.c_str(), why); said = ok ? "убрана из избранного: " + why : why; return ok; }
#endif
  if (op == "screen_code") {
    const int i = store(name);
    if (i < 0) { said = "такого загруженного экрана нет"; return false; }
    size_t n = 0; char *p = luaStoreRead((uint8_t)i, &n);
    if (!p) { said = "не читается"; return false; }
    // In parts: an answer to the model holds 6 KB. A part ends with a line.
    const size_t most = 5600;
    size_t at = 0;
    int part = 1, parts = 1;
    const auto next = [&](size_t a) { size_t e = min(a + most, n); if (e < n) { size_t k = e; while (k > a && p[k - 1] != '\n') k--; if (k > a) e = k; } return e; };
    for (size_t a = next(0); a < n; a = next(a)) parts++;
    const int want = value < 1 ? 1 : value;
    if (want > parts) { luaStoreRelease(p); said = String("в нём частей ") + parts; return false; }
    while (part < want) { at = next(at); part++; }
    const size_t e = next(at);
    said = String(byAgent(p) ? "твой экран" : "чужой экран: меняй копию под другим именем") + ", часть " + want + " из " + parts + "\n";
    said.concat(p + at, e - at);
    luaStoreRelease(p);
    return true;
  }
  if (op == "screen_delete") {
    const int i = store(name);
    if (i < 0) { said = "такого загруженного экрана нет"; return false; }
    size_t n = 0; char *p = luaStoreRead((uint8_t)i, &n);
    const bool mine = byAgent(p);
    luaStoreRelease(p);
    if (!mine) { said = "его рисовал не ты: удалить может только хозяин на портале, Effects & clips"; return false; }
    char stem[40];
    if (!luaStoreStem((uint8_t)i, stem, sizeof stem)) { said = "не удалился"; return false; }
    luaEffectStop();                                         // off the screen before the list moves, as the portal does
    panelShowPage(0);
    if (luaStoreDelete(stem) != LUA_STORE_OK) { said = "он сейчас занят, попробуй ещё раз"; return false; }
    panelEffectsPrune();
    said = String("экран ") + stem + " удалён";
    return true;
  }
#if defined(TRANSIT_ENABLED)
  if (op == "transit") return transitAct(to, name, value, on, from, said);
#endif
  said = "такого действия нет";
  return false;
}
#endif
