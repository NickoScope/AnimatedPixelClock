#include "transitions.h"
#if defined(TRANSIT_ENABLED)
#include <LittleFS.h>
#include <WebServer.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <esp_task_wdt.h>
#include "../debug/dbg_log.h"
#include "../display/display.h"
#include "../link/lights.h"
#include "../link/link.h"
#include "../link/sense.h"
#include "../lua/lua_effects.h"
#include "../night/night_clock.h"
#include "../panel/panel.h"
#include "../sound/sound.h"
#include "../util/psram_json.h"
#include "../util/psram_state.h"
#include "../web/web.h"
#include "tr_lua.h"
#include "transit_page.h"
#include "transit_score.h"
extern WebServer server;

namespace {
using namespace transit;
const int kMost = 240; const size_t kBytes = 49152;
const char *const kFolder = "/transit", *const kState = "/transit/.state";

struct Item { char name[32], ru[96], en[64]; uint16_t ms; uint32_t bytes; bool plain, agent, off, used, broken; };
struct Pictures { uint8_t a[N * 3], b[2][N * 3]; Score score; Item item[kMost]; };
PSRAM_OBJECT(Pictures, P);
struct {
  uint32_t key, changeMs, startMs, waitMs, newMs, saveMs, runs, frames, us, worstUs;
  uint16_t ms, speed;
  int16_t  n, now, last, forced;
  uint8_t  said, round, b;                            // round: how many times all have been; the plain ones come in every third
  bool     on, sound, light, waiting, running, hand, dirty, scored;
} S = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 100, 0, -1, -1, -1, 0, 1, 0, true, true, true, false, false, false, false, false};

String file(const char *name) { return String(kFolder) + "/" + name + ".lua"; }
bool goodName(const char *n) { const size_t k = strlen(n); if (k < 2 || k > 31) return false; for (; *n; n++) if (!((*n >= 'a' && *n <= 'z') || (*n >= '0' && *n <= '9') || *n == '_')) return false; return true; }
int find(const String &name) { for (int i = 0; i < S.n; i++) if (name.equalsIgnoreCase(P.item[i].name) || (name.length() && (name.equalsIgnoreCase(P.item[i].ru) || name.equalsIgnoreCase(P.item[i].en)))) return i; return -1; }

// What a script says of itself: "-- @ru ..." in its head, and its PERIOD.
void head(const char *t, Item &x) {
  const auto after = [&](const char *key, char *o, size_t cap) {
    const char *p = strstr(t, key); o[0] = 0; if (!p) return;
    p += strlen(key); while (*p == ' ') p++;
    size_t k = 0; while (p[k] && p[k] != '\n' && p[k] != '\r' && k < cap - 1) { o[k] = p[k]; k++; }
    while (k && (o[k - 1] & 0xC0) == 0x80 && k == cap - 1) k--;      // on a letter's border
    o[k] = 0;
  };
  after("-- @ru ", x.ru, sizeof x.ru); if (!x.ru[0]) strlcpy(x.ru, x.name, sizeof x.ru);
  after("-- @en ", x.en, sizeof x.en);
  x.plain = strstr(t, "-- @plain") != nullptr; x.agent = strstr(t, "-- @by agent") != nullptr;
  const char *p = strstr(t, "\nPERIOD"); if (p && (p = strchr(p, '='))) x.ms = (uint16_t)constrain((int)(atof(p + 1) * 1000), 300, 8000); else x.ms = 1500;
}
void scan() {                                                        // names and heads; what is known of them stays
  File d = LittleFS.open(kFolder);
  int n = 0;
  char *t = (char *)heap_caps_malloc(1025, MALLOC_CAP_SPIRAM); Item *was = (Item *)heap_caps_malloc(sizeof P.item, MALLOC_CAP_SPIRAM); const int had = S.n;
  if (t && was) {
    memcpy(was, P.item, sizeof P.item);
    for (File f = d ? d.openNextFile() : File(); f && n < kMost; f = d.openNextFile()) {
      const String s = f.name(); if (!s.endsWith(".lua") || s.length() > 35) continue;
      Item &x = P.item[n]; memset(&x, 0, sizeof x); strlcpy(x.name, s.substring(0, s.length() - 4).c_str(), sizeof x.name);
      if (!goodName(x.name)) continue;
      x.bytes = f.size(); const int k = f.read((uint8_t *)t, 1024); t[k > 0 ? k : 0] = 0; head(t, x);
      for (int i = 0; i < had; i++) if (!strcmp(was[i].name, x.name)) { x.off = was[i].off; x.used = was[i].used; }
      n++; esp_task_wdt_reset();
    }
    S.n = n; S.last = S.now = S.forced = -1;
  }
  heap_caps_free(t); heap_caps_free(was);
}
void save() {
  JsonDocument d(psramJson());
  d["on"] = S.on; d["sound"] = S.sound; d["light"] = S.light; d["speed"] = S.speed; d["round"] = S.round;
  JsonArray off = d["off"].to<JsonArray>(), used = d["used"].to<JsonArray>();
  for (int i = 0; i < S.n; i++) { if (P.item[i].off) off.add(P.item[i].name); if (P.item[i].used) used.add(P.item[i].name); }
  File f = LittleFS.open("/transit/.new", "w");
  const bool ok = f && serializeJson(d, f) > 0;
  f.close();
  if (ok) LittleFS.rename("/transit/.new", kState);
  S.dirty = false; S.saveMs = millis();
}

// One that has not been yet, by chance; when all have, all are new again but the last.
bool open(int i) { const Item &x = P.item[i]; return !x.off && !x.used && !x.broken && !(S.round % 3 && x.plain); }
int pick() {
  if (S.forced >= 0) { const int i = S.forced; S.forced = -1; return i < S.n ? i : -1; }
  for (int again = 0; again < 4; again++) {
    int n = 0;
    for (int i = 0; i < S.n; i++) n += open(i);
    if (n) { int k = esp_random() % n; for (int i = 0; i < S.n; i++) if (open(i) && !k--) return i; }
    S.round++;
    int free = 0;
    for (int i = 0; i < S.n; i++) { P.item[i].used = false; free += !P.item[i].off && !P.item[i].broken; }
    if (!free) return -1;
    if (free > 1 && S.last >= 0) P.item[S.last].used = true;
  }
  return -1;
}
void stop() { if (S.running || S.waiting) luaTransitClose(); S.running = S.waiting = false; S.said = 255; }

void play(const Sound &s) {
#if defined(SOUND_ENABLED)
  const SndTone t = {(SndWave)(s.wave < 0 ? 0 : s.wave), s.f0, s.f1, s.seconds, s.vol, s.pan};
  soundTouch(s.wave < 0 ? nullptr : &t, s.program, s.key, s.velocity, s.seconds, s.pan);
#endif
}
// Sound and light, once the script has drawn its first frame: by then tr.run has cut its pieces.
void accompany() {
  S.scored = true;
  char mood[16]; float climax, seconds; bool silent;
  luaTransitWords(mood, sizeof mood, &climax, &silent, &seconds);
  const TransitStage *g = luaTransitStage();
  Script x = {moodNamed(mood), (float)S.ms, climax, g ? &g->recipe : nullptr, g ? &g->room : nullptr};
  if (x.mood == AUTO) x.mood = g ? moodOf(g->recipe) : MAGIC;
  const Look from = look(P.a), to = look(P.b[S.b]);
  if (S.sound && !silent) { score(x, P.b[S.b], from, to, esp_random(), P.score); S.said = 0; }
#if defined(XIAO_LINK_ENABLED)
  if (S.light && !silent && linkPart("leds") && (senseAuto() & AUTO_EVENTS)) {
    const Glow l = glow(x, from, to);
    LightWish w; w.effect = lights::byName(l.effect); w.rgb = (int)l.a; w.rgb2 = (int)l.b; w.bright = l.bright; w.speed = l.speed;
    String said;
    if (w.effect > 0) senseLightFor(w, nullptr, (S.ms + 900) / 1000, said);
  }
#endif
}
}  // namespace

bool transitRunning() { return S.running || S.waiting; }
char *transitRead(const char *name, size_t &n) {
  n = 0;
  File f = LittleFS.open(file(name), "r");
  if (!f || f.size() > kBytes) return nullptr;
  char *p = (char *)heap_caps_malloc(f.size() + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) return nullptr;
  n = f.read((uint8_t *)p, f.size()); p[n] = 0;
  return p;
}

void transitBegin() {
  if (!LittleFS.exists(kFolder)) LittleFS.mkdir(kFolder);
  scan();
  File f = LittleFS.open(kState, "r");
  JsonDocument d(psramJson());
  if (f && !deserializeJson(d, f)) {
    S.on = d["on"] | true; S.sound = d["sound"] | true; S.light = d["light"] | true; S.speed = constrain(d["speed"] | 100, 40, 250); S.round = d["round"] | 1;
    for (JsonVariant v : d["off"].as<JsonArray>()) { const int i = find(v | ""); if (i >= 0) P.item[i].off = true; }
    for (JsonVariant v : d["used"].as<JsonArray>()) { const int i = find(v | ""); if (i >= 0) P.item[i].used = true; }
  }
  dbgLogf("[transit] %d scripts\n", S.n);
}

void transitLoop() {
  if (S.running && S.said < P.score.n) {
    const uint32_t at = millis() - S.startMs;
    while (S.said < P.score.n && P.score.s[S.said].ms <= at) play(P.score.s[S.said++]);
  }
  if (S.dirty && !S.running && millis() - S.saveMs > 1800000) save();      // the marks: twice an hour, the flash wears
}

bool transitBefore(uint32_t key, bool may, bool hand) {
  const uint32_t now = millis();
  if (key != S.key) {
    const bool quick = now - S.changeMs < 700;                      // a knob that is still turning wants the pages, not the show
    S.key = key; S.changeMs = now;
    stop();
    if (may && S.on && !quick) {
      const int i = pick(); size_t n = 0;
      char *src = i >= 0 ? transitRead(P.item[i].name, n) : nullptr;
      if (src && !displayRead(P.a, true)) { heap_caps_free(src); src = nullptr; }
      if (src && luaTransitOpen(P.item[i].name, src, n, P.a, esp_random())) {
        S.last = S.now = i; S.hand = hand; S.waiting = true; S.waitMs = now; P.item[i].used = true; S.dirty = true;
      }
    }
  }
  if (!may || !S.on) { stop(); return false; }
  if (S.running && now - S.startMs >= S.ms) {
    dbgLogf("[transit] %s: %u ms, %u frames shown, %u us each here, the longest %u\n", P.item[S.now].name, (unsigned)S.ms, (unsigned)S.frames, (unsigned)(S.us / (S.frames ? S.frames : 1)), (unsigned)S.worstUs);
    stop();
  }
  return S.running && now - S.newMs < 160;                          // the new page moves meanwhile, six pictures a second
}

void transitAfter(bool ready) {
  if (S.waiting) {
    const int st = luaTransitState(); const uint32_t for_ = millis() - S.waitMs;
    if (st < 0) { P.item[S.now].broken = true; stop(); return; }     // not again until the panel starts or the file is changed
    if (for_ > 4000 || (ready && for_ > 2500)) { stop(); return; }
    if (!ready || st != 2) { displayWrite(P.a); return; }             // the old screen stays until the new one has something to show
    displayRead(P.b[S.b = 0], false);
    char mood[16]; float climax, seconds; bool silent;
    luaTransitWords(mood, sizeof mood, &climax, &silent, &seconds);
    S.ms = (uint16_t)constrain(seconds * 1000 * 100 / S.speed * (S.hand ? .75f : 1.f), 250.f, 8000.f);
    luaTransitPlay(P.b[0], S.ms);
    S.waiting = false; S.running = true; S.scored = false; S.said = 255; S.startMs = S.newMs = millis(); S.runs++; S.frames = S.us = S.worstUs = 0;
  }
  if (!S.running) return;
  if (luaTransitState() < 0) { P.item[S.now].broken = true; stop(); return; }
  const uint32_t us = micros(), now = millis();
  if (now - S.newMs >= 160) { S.b ^= 1; displayRead(P.b[S.b], false); luaTransitPlay(P.b[S.b], S.ms); S.newMs = now; }
  const uint8_t *f = luaTransitFrame();
  displayWrite(f ? f : P.a);
  if (f && !S.scored) accompany();
  const uint32_t took = micros() - us;
  S.frames++; S.us += took; if (took > S.worstUs) S.worstUs = took;
}

namespace {
// Checked, tried between two pictures on the panel itself, and only then kept: as a screen is.
bool keep(const String &name, const String &text, String &said) {
  if (!goodName(name.c_str())) { said = "имя: от 2 до 31 знака, только a-z, 0-9 и _"; return false; }
  if (text.length() < 20 || text.length() > kBytes) { said = "скрипт пуст или длиннее 48 КБ"; return false; }
  int i = find(name); if (i >= 0 && name != P.item[i].name) i = -1;
  if (i < 0 && S.n >= kMost) { said = "на панели уже 240 смен, удалите лишние"; return false; }
  stop();
  char err[200] = ""; uint16_t ms = 0;
  if (!displayRead(P.a, true)) memset(P.a, 60, sizeof P.a);
  for (int k = 0; k < N * 3; k++) P.b[0][k] = P.a[(k * 7 + 300) % (N * 3)];      // any other picture will do
  if (!luaTransitTryStart(text.c_str(), text.length(), P.a, P.b[0], err, sizeof err)) { said = String("не принято: ") + err; return false; }
  int r; while (!(r = luaTransitTryEnd(err, sizeof err, &ms))) { esp_task_wdt_reset(); vTaskDelay(pdMS_TO_TICKS(10)); }
  if (r < 0) { said = String("не принято: ") + err; return false; }
  File f = LittleFS.open("/transit/.part", "w");
  const bool ok = f && f.print(text) == text.length();
  f.close();
  if (!ok || !LittleFS.rename("/transit/.part", file(name.c_str()))) { LittleFS.remove("/transit/.part"); said = "не записалось: нет места"; return false; }
  if (i < 0) { i = S.n++; memset(&P.item[i], 0, sizeof(Item)); strlcpy(P.item[i].name, name.c_str(), sizeof P.item[i].name); }
  Item &x = P.item[i]; x.bytes = text.length(); x.broken = x.used = false; head(text.c_str(), x);
  said = String("смена ") + name + " («" + x.ru + "») на панели, кадр рисуется за " + ms + " мс" + (ms > 60 ? ", это медленно: будет идти рывками" : "");
  return true;
}
}  // namespace

bool transitAct(const String &op, const String &name, int value, int on, const String &text, String &said) {
  if (op == "make") { if (!keep(name, text, said)) return false; S.forced = (int16_t)find(name); save(); said += "; сыграет при ближайшей смене экрана"; return true; }
  if (op == "again") { for (int i = 0; i < S.n; i++) P.item[i].used = false; save(); said = "все смены снова новые"; return true; }
  if (op == "sound" && on >= 0) { S.sound = on; save(); said = on ? "смены звучат" : "смены без звука"; return true; }
  if (op == "light" && on >= 0) { S.light = on; save(); said = on ? "лента светит вместе со сменами" : "лента на смены не отвечает"; return true; }
  if (op == "speed") { if (value < 40 || value > 250) { said = "value от 40 до 250, 100 обычная"; return false; } S.speed = value; save(); said = String("скорость смен ") + value + " %"; return true; }
  const int i = name.length() ? find(name) : -1;
  if (name.length() && i < 0) { said = "такой смены на панели нет"; return false; }
  if (i >= 0) {
    Item &x = P.item[i];
    if (op == "show") { S.forced = (int16_t)i; x.broken = false; said = String("смена ") + x.name + " сыграет при ближайшей смене экрана"; return true; }
    if (op == "code") { size_t n; char *p = transitRead(x.name, n); if (!p) { said = "не читается"; return false; } said = p; heap_caps_free(p); return true; }
    if (op == "delete") {
      stop();
      if (!LittleFS.remove(file(x.name))) { said = "не удалилась"; return false; }
      said = String("смена ") + x.name + " удалена с панели; в галерее на GitHub она остаётся";
      for (int k = i; k + 1 < S.n; k++) P.item[k] = P.item[k + 1];
      S.n--; S.last = S.now = S.forced = -1; save();
      return true;
    }
    if (on >= 0) { x.off = !on; save(); said = String("смена ") + x.name + (on ? " снова в игре" : " выключена"); return true; }
  }
  if (!name.length() && on >= 0) { S.on = on; stop(); save(); said = on ? "смены экранов включены" : "экраны меняются сразу, без смен"; return true; }
  int off = 0, used = 0;
  for (int k = 0; k < S.n; k++) { off += P.item[k].off; used += P.item[k].used; }
  said = String("смены ") + (S.on ? "включены" : "выключены") + ", скорость " + S.speed + " %, звук " + (S.sound ? "есть" : "нет") + ", лента " + (S.light ? "есть" : "нет") + "; на панели " + S.n + ", выключено " + off + ", в этом круге показано " + used + ":";
  for (int k = 0; k < S.n; k++) { said += String(k ? ", " : " ") + P.item[k].name; if (P.item[k].off) said += " (выключена)"; if (P.item[k].agent) said += " (твоя)"; if (P.item[k].broken) said += " (с ошибкой)"; }
  return true;
}

void transitInfo(JsonObject o) {
  o["on"] = S.on; o["runs"] = S.runs; o["all"] = S.n; o["last"] = S.last >= 0 ? P.item[S.last].name : "";
  o["frames"] = S.frames; o["ms"] = S.ms; o["frameUs"] = S.frames ? S.us / S.frames : 0;
  int bad = 0; for (int i = 0; i < S.n; i++) bad += P.item[i].broken;
  o["broken"] = bad; if (bad) o["error"] = luaTransitError();
}

namespace {
void refuse(int code, const char *why) { JsonDocument d; d["success"] = false; d["error"] = why; String s; serializeJson(d, s); server.send(code, "application/json", s); }
void list(const char *said = nullptr) {
  JsonDocument d(psramJson());
  d["success"] = true; if (said) d["said"] = said;
  d["on"] = S.on; d["sound"] = S.sound; d["light"] = S.light; d["speed"] = S.speed; d["most"] = kMost;
  JsonArray a = d["list"].to<JsonArray>();
  for (int i = 0; i < S.n; i++) {
    const Item &x = P.item[i]; JsonObject o = a.add<JsonObject>();
    o["name"] = x.name; o["ru"] = x.ru; if (x.en[0]) o["en"] = x.en;
    o["ms"] = x.ms; o["bytes"] = x.bytes;
    if (x.plain) o["plain"] = true;
    if (x.agent) o["agent"] = true;
    if (x.off) o["off"] = true;
    if (x.used) o["used"] = true;
    if (x.broken) o["broken"] = true;
  }
  String s; serializeJson(d, s);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", s);
}
void post() {
  if (webOriginForeign() || webHostForeign()) return refuse(403, "refused: this request came from another origin");
  if (!server.header("Content-Type").startsWith("application/json")) return refuse(415, "Content-Type must be application/json");
  JsonDocument in(psramJson());
  if (server.clientContentLength() > 120000 || deserializeJson(in, server.arg("plain")) || !in.is<JsonObject>()) return refuse(400, "invalid JSON");
  const String op = in["op"] | "", name = in["name"] | "", text = in["text"] | ""; String said;
  if (op == "put") { if (!keep(name, text, said)) return refuse(400, said.c_str()); save(); return list(said.c_str()); }      // kept, not shown: for many in a row
  if (op.length() || name.length() || in["on"].is<bool>()) {
    if (!transitAct(op, name, in["value"] | -1, in["on"].is<bool>() ? in["on"].as<bool>() : -1, text, said)) return refuse(400, said.c_str());
    if (op == "show" || op == "make") panelNext();
  }
  list(said.c_str());
}
void source() {                                                      // as /api/lua/source: the file as it is
  if (webHostForeign()) return refuse(403, "wrong host");
  const int i = find(server.arg("name")); if (i < 0) return refuse(404, "no such transition");
  File f = LittleFS.open(file(P.item[i].name), "r"); if (!f) return refuse(404, "no such file");
  server.sendHeader("Cache-Control", "no-store");
  server.streamFile(f, "text/plain; charset=utf-8");
}
}  // namespace
void transitWebBegin() {
  server.on("/transit", HTTP_GET, []() { webSendPage(kTransitPage); });
  server.on("/api/transit", HTTP_GET, []() { if (webHostForeign()) return refuse(403, "wrong host"); list(); });
  server.on("/api/transit", HTTP_POST, post);
  server.on("/api/transit/source", HTTP_GET, source);
}
#endif
