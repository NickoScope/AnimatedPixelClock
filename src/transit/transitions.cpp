#include "transitions.h"
#if defined(TRANSIT_ENABLED)
#include <LittleFS.h>
#include <WebServer.h>
#include <esp_random.h>
#include "../debug/dbg_log.h"
#include "../agent/agent.h"
#include "../display/display.h"
#include "../link/lights.h"
#include "../link/link.h"
#include "../link/sense.h"
#include "../night/night_clock.h"
#include "../panel/panel.h"
#include "../sound/sound.h"
#include "../util/psram_json.h"
#include "../util/psram_state.h"
#include "../web/web.h"
#include "transit.h"
#include "transit_book.h"
#include "transit_page.h"
#include "transit_score.h"
extern WebServer server;

namespace {
using namespace transit;
const int kOwn = 30, kAll = kTransitBookN + kOwn;
const char *const kFolder = "/transit", *const kState = "/transit/.state";
static_assert(kTransitBookN + kOwn <= 128, "the marks are 128 bits");

struct Pictures { uint8_t a[N * 3], b[N * 3], out[N * 3]; Room room; Recipe r, trial; Score score; char own[kOwn][32]; };
PSRAM_OBJECT(Pictures, P);
struct {
  uint32_t off[4], used[4];                           // a bit each: the book's by its place, then the own by theirs
  uint32_t key, changeMs, startMs, waitMs, newMs, saveMs;
  uint32_t runs, frames, us, worstUs;
  uint16_t ms, speed;
  int16_t  last, forced;
  uint8_t  owns, said, round;                         // round: how many times all have been; the plain ones come in every third
  bool     on, sound, light, waiting, running, hand, dirty;
} S = {{}, {}, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 100, -1, -1, 0, 0, 1, true, true, true, false, false, false, false};

bool marked(const uint32_t *w, int i) { return w[i >> 5] >> (i & 31) & 1; }
void set(uint32_t *w, int i, bool v) { if (v) w[i >> 5] |= 1u << (i & 31); else w[i >> 5] &= ~(1u << (i & 31)); }
bool plain(int i) { return i < kTransitBookN && strstr(kTransitBook[i], "\"rare\":true"); }
bool open(int i) { return !marked(S.off, i) && !marked(S.used, i) && !(S.round % 3 && plain(i)); }
int  count() { return kTransitBookN + S.owns; }
String file(const char *name) { return String(kFolder) + "/" + name + ".json"; }
bool textOf(int i, String &t) {
  if (i < kTransitBookN) { t = kTransitBook[i]; return true; }
  File f = LittleFS.open(file(P.own[i - kTransitBookN]), "r");
  if (!f) return false;
  t = f.readString();
  return t.length() > 0;
}
const char *load(int i, Recipe &r) {
  String t;
  JsonDocument d(psramJson());
  if (!textOf(i, t) || deserializeJson(d, t)) return "не читается";
  return read(d.as<JsonObjectConst>(), r);
}
int inBook(const String &name) {
  for (int i = 0; i < kTransitBookN; i++) if (!strncasecmp(kTransitBook[i] + 9, name.c_str(), name.length()) && kTransitBook[i][9 + name.length()] == '"') return i;      // {"name":"
  return -1;
}
int find(const String &name) {
  const int b = inBook(name);
  if (b >= 0) return b;
  for (int i = 0; i < S.owns; i++) if (name.equalsIgnoreCase(P.own[i])) return kTransitBookN + i;
  if (name.length() && (uint8_t)name[0] >= 0xC0) for (int i = 0; i < count(); i++) if (!load(i, P.trial) && name.equalsIgnoreCase(P.trial.ru)) return i;      // by its Russian name; P.trial is another afterwards
  return -1;
}
void nameOfOne(int i, char *out) {
  if (i >= kTransitBookN) { strlcpy(out, P.own[i - kTransitBookN], 32); return; }
  const char *p = kTransitBook[i] + 9; int n = 0;
  while (p[n] != '"' && n < 31) { out[n] = p[n]; n++; }
  out[n] = 0;
}

void save() {
  JsonDocument d(psramJson());
  d["on"] = S.on; d["sound"] = S.sound; d["light"] = S.light; d["speed"] = S.speed; d["round"] = S.round;
  JsonArray off = d["off"].to<JsonArray>(), used = d["used"].to<JsonArray>();
  char n[32];
  for (int i = 0; i < count(); i++) { nameOfOne(i, n); if (marked(S.off, i)) off.add(n); if (marked(S.used, i)) used.add(n); }      // by name: a new firmware may have them in another order
  File f = LittleFS.open("/transit/.new", "w");
  const bool ok = f && serializeJson(d, f) > 0;
  f.close();
  if (ok) LittleFS.rename("/transit/.new", kState);
  S.dirty = false; S.saveMs = millis();
}
void owns() {
  S.owns = 0;
  File d = LittleFS.open(kFolder);
  for (File f = d ? d.openNextFile() : File(); f && S.owns < kOwn; f = d.openNextFile()) {
    const String n = f.name(), own = n.substring(0, n.length() - 5);
    if (n.endsWith(".json") && n.length() > 5 && n.length() < 37 && inBook(own) < 0) strlcpy(P.own[S.owns++], own.c_str(), 32);      // a new firmware may bring one of the same name
  }
}

// One that has not been yet, by chance; when all have, all are new again but the last.
int pick() {
  if (S.forced >= 0) { const int i = S.forced; S.forced = -1; return i < count() ? i : -1; }
  for (int again = 0; again < 4; again++) {
    int n = 0;
    for (int i = 0; i < count(); i++) n += open(i);
    if (n) {
      int k = esp_random() % n;
      for (int i = 0; i < count(); i++) if (open(i) && !k--) return i;
    }
    memset(S.used, 0, sizeof S.used); S.round++;
    int free = 0;
    for (int i = 0; i < count(); i++) free += !marked(S.off, i);
    if (free > 1 && S.last >= 0) set(S.used, S.last, true);
  }
  return -1;
}
void blit(const uint8_t *p) { displayWrite(p); }
void stop() { S.running = S.waiting = false; S.said = 255; }

void play(const Sound &s) {
#if defined(SOUND_ENABLED)
  const SndTone t = {(SndWave)(s.wave < 0 ? 0 : s.wave), s.f0, s.f1, s.seconds, s.vol, s.pan};
  soundTouch(s.wave < 0 ? nullptr : &t, s.program, s.key, s.velocity, s.seconds, s.pan);
#endif
}
void start() {
  begin(P.r, P.room, P.a, P.b, esp_random());
  const Look from = look(P.a), to = look(P.b);
  S.said = 255;
  if (S.sound) { score(P.r, P.room, P.b, from, to, esp_random(), P.score); S.said = 0; }
#if defined(XIAO_LINK_ENABLED)
  if (S.light && linkPart("leds") && (senseAuto() & AUTO_EVENTS)) {
    const Glow g = glow(P.r, from, to);
    LightWish w; w.effect = lights::byName(g.effect); w.rgb = (int)g.a; w.rgb2 = (int)g.b; w.bright = g.bright; w.speed = g.speed;
    String said;
    if (w.effect > 0) senseLightFor(w, nullptr, (S.ms + 900) / 1000, said);
  }
#endif
  S.waiting = false; S.running = true; S.startMs = S.newMs = millis(); S.runs++; S.frames = 0; S.us = 0;
}
}  // namespace

bool transitRunning() { return S.running || S.waiting; }

void transitBegin() {
  if (!LittleFS.exists(kFolder)) LittleFS.mkdir(kFolder);
  owns();
  File f = LittleFS.open(kState, "r");
  JsonDocument d(psramJson());
  if (f && !deserializeJson(d, f)) {
    S.on = d["on"] | true; S.sound = d["sound"] | true; S.light = d["light"] | true; S.speed = constrain(d["speed"] | 100, 40, 250); S.round = d["round"] | 1;
    for (JsonVariant v : d["off"].as<JsonArray>()) { const int i = find(v | ""); if (i >= 0) set(S.off, i, true); }
    for (JsonVariant v : d["used"].as<JsonArray>()) { const int i = find(v | ""); if (i >= 0) set(S.used, i, true); }
  }
}

void transitLoop() {
  if (S.running && S.said < P.score.n) {
    const uint32_t at = (millis() - S.startMs) * P.r.ms / S.ms;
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
      const int i = pick();
      if (i >= 0 && !load(i, P.r)) {
        S.last = i; S.hand = hand;
        S.ms = (uint16_t)constrain(P.r.ms * 100 / S.speed * (hand ? 3 : 4) / 4, 250, 6000);
        S.waiting = displayRead(P.a, true); S.waitMs = now;
        set(S.used, i, true); S.dirty = true;
      }
    }
  }
  if (!may || !S.on) { stop(); return false; }
  if (S.running && now - S.startMs >= S.ms) {
    S.running = false;
    dbgLogf("[transit] %s: %u ms, %u frames of %u us, the longest %u\n", P.r.name, (unsigned)S.ms, (unsigned)S.frames, (unsigned)(S.us / (S.frames ? S.frames : 1)), (unsigned)S.worstUs);
    S.worstUs = 0;
  }
  return S.running && now - S.newMs < 160;                          // the new page moves meanwhile, six pictures a second
}

void transitAfter(bool ready) {
  if (S.waiting) {
    if (!ready) {
      if (millis() - S.waitMs > 4000) { stop(); return; }
      blit(P.a);                                                    // the old screen stays until the new one has something to show
      return;
    }
    displayRead(P.b, false);
    start();
  }
  if (!S.running) return;
  const uint32_t us = micros(), now = millis();
  if (now - S.newMs >= 160) { displayRead(P.b, false); S.newMs = now; }
  draw(P.r, P.room, P.a, P.b, (float)(now - S.startMs) / S.ms, P.out);
  blit(P.out);
  const uint32_t took = micros() - us;
  S.frames++; S.us += took; if (took > S.worstUs) S.worstUs = took;
}

bool transitAct(const String &op, const String &name, int value, int on, const String &text, String &said) {
  const int i = name.length() ? find(name) : -1;
  if (op == "make") {
    JsonDocument d(psramJson());
    if (deserializeJson(d, text) || !d.is<JsonObject>()) { said = "рецепт не читается как JSON"; return false; }
    if (const char *e = read(d.as<JsonObjectConst>(), P.trial)) { said = e; return false; }
    char n[32]; strlcpy(n, P.trial.name, sizeof n);
    for (const char *p = n; *p; p++) if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_')) { said = "name: только a-z, 0-9 и _"; return false; }
    int k = find(n);
    if (k >= 0 && k < kTransitBookN) { said = "такое имя у встроенной смены, возьми другое"; return false; }
    if (k < 0 && S.owns >= kOwn) { said = "своих смен уже 30, удали лишнюю"; return false; }
    String whole; serializeJson(d, whole);
    if (whole.length() > 1500) { said = "рецепт длиннее 1500 знаков"; return false; }
    File f = LittleFS.open(file(n), "w");
    const bool ok = f && f.print(whole) == whole.length();
    f.close();
    if (!ok) { LittleFS.remove(file(n)); said = "не записалось"; return false; }
    if (k < 0) { k = kTransitBookN + S.owns; strlcpy(P.own[S.owns++], n, 32); set(S.off, k, false); }
    set(S.used, k, false); S.forced = (int16_t)k; save();
    said = String("смена ") + n + " («" + P.trial.ru + "», " + P.trial.ms + " мс, звук и свет: " + nameOf(P.trial.mood) + ") сохранена и сыграет при ближайшей смене экрана";
    return true;
  }
  if (op == "again") { memset(S.used, 0, sizeof S.used); save(); said = "все смены снова новые"; return true; }
  if (op == "sound" && on >= 0) { S.sound = on; save(); said = on ? "смены звучат" : "смены без звука"; return true; }
  if (op == "light" && on >= 0) { S.light = on; save(); said = on ? "лента светит вместе со сменами" : "лента на смены не отвечает"; return true; }
  if (op == "speed") { if (value < 40 || value > 250) { said = "value от 40 до 250, 100 обычная"; return false; } S.speed = value; save(); said = String("скорость смен ") + value + " %"; return true; }
  if (name.length() && i < 0) { said = "такой смены нет"; return false; }
  if (i >= 0) {
    char n[32]; nameOfOne(i, n);
    if (op == "show") { S.forced = (int16_t)i; said = String("смена ") + n + " сыграет при ближайшей смене экрана"; return true; }
    if (op == "code") return textOf(i, said);
    if (op == "delete") {
      if (i < kTransitBookN) { said = "она встроенная: её можно только выключить, on false"; return false; }
      LittleFS.remove(file(n));
      const int last = count() - 1;                                 // the last one takes its place
      if (i != last) { strlcpy(P.own[i - kTransitBookN], P.own[last - kTransitBookN], 32); set(S.off, i, marked(S.off, last)); set(S.used, i, marked(S.used, last)); }
      set(S.off, last, false); set(S.used, last, false); S.owns--; S.last = S.forced = -1; save();
      said = String("смена ") + n + " удалена";
      return true;
    }
    if (on >= 0) { set(S.off, i, !on); save(); said = String("смена ") + n + (on ? " снова в игре" : " выключена"); return true; }
  }
  if (!name.length() && on >= 0) { S.on = on; stop(); save(); said = on ? "смены экранов включены" : "экраны меняются сразу, без смен"; return true; }
  int off = 0, used = 0;
  for (int k = 0; k < count(); k++) { off += marked(S.off, k); used += marked(S.used, k); }
  said = String("смены ") + (S.on ? "включены" : "выключены") + ", скорость " + S.speed + " %, звук " + (S.sound ? "есть" : "нет") + ", лента " + (S.light ? "есть" : "нет") + "; всего " + count() + ", своих " + S.owns + ", выключено " + off + ", уже показано " + used + ":";
  for (int k = 0; k < count(); k++) { char n[32]; nameOfOne(k, n); said += String(k ? ", " : " ") + n; if (marked(S.off, k)) said += " (выключена)"; if (k >= kTransitBookN) said += " (своя)"; }
  return true;
}

void transitInfo(JsonObject o) {
  o["on"] = S.on; o["runs"] = S.runs; o["all"] = count(); o["own"] = S.owns;
  char n[32] = ""; if (S.last >= 0) nameOfOne(S.last, n);
  o["last"] = n; o["frames"] = S.frames; o["frameUs"] = S.frames ? S.us / S.frames : 0;
}

namespace {
void refuse(int code, const char *why) { JsonDocument d; d["success"] = false; d["error"] = why; String s; serializeJson(d, s); server.send(code, "application/json", s); }
void list() {
  JsonDocument d(psramJson());
  d["success"] = true; d["on"] = S.on; d["sound"] = S.sound; d["light"] = S.light; d["speed"] = S.speed; d["most"] = kOwn;
  JsonArray a = d["list"].to<JsonArray>();
  for (int i = 0; i < count(); i++) {
    if (load(i, P.trial)) continue;
    JsonObject o = a.add<JsonObject>();
    char n[32]; nameOfOne(i, n);
    o["name"] = n; o["ru"] = P.trial.ru; o["mood"] = nameOf(P.trial.mood); o["ms"] = P.trial.ms; o["kind"] = (int)P.trial.kind;
    if (P.trial.rare) o["rare"] = true;
    if (marked(S.off, i)) o["off"] = true;
    if (marked(S.used, i)) o["used"] = true;
    if (i >= kTransitBookN) o["own"] = true;
  }
  String s; serializeJson(d, s);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", s);
}
void post() {
  if (webOriginForeign() || webHostForeign()) return refuse(403, "refused: this request came from another origin");
  if (!server.header("Content-Type").startsWith("application/json")) return refuse(415, "Content-Type must be application/json");
  JsonDocument in(psramJson());
  if (server.clientContentLength() > 4096 || deserializeJson(in, server.arg("plain")) || !in.is<JsonObject>()) return refuse(400, "invalid JSON");
#if defined(AGENT_ENABLED)
  if (!agentPinOk(in["pin"] | (const char *)nullptr)) return;
#endif
  const String op = in["op"] | "", name = in["name"] | "";
  if (op.length() || name.length() || in["on"].is<bool>()) {
    String text = in["text"] | "", said;
    if (!transitAct(op, name, in["value"] | -1, in["on"].is<bool>() ? in["on"].as<bool>() : -1, text, said)) return refuse(400, said.c_str());
    if (op == "code") { JsonDocument d; d["success"] = true; d["text"] = said; String s; serializeJson(d, s); server.send(200, "application/json", s); return; }
    if (op == "show" || op == "make") panelNext();
  }
  list();
}
}  // namespace
void transitWebBegin() {
  server.on("/transit", HTTP_GET, []() { webSendPage(kTransitPage); });
  server.on("/api/transit", HTTP_GET, []() { if (webHostForeign()) return refuse(403, "wrong host"); list(); });
  server.on("/api/transit", HTTP_POST, post);
#if defined(AGENT_TEST_HOST)
  server.on("/api/transit/time", HTTP_GET, []() {                   // the test build only: how long a frame of each takes, from ?from= on, for 6 s
    String o; const uint32_t t0 = millis();
    for (int i = server.arg("from").toInt(); i < count() && millis() - t0 < 6000; i++) {
      if (load(i, P.r)) continue;
      const uint32_t u = micros(); begin(P.r, P.room, P.a, P.b, 5); const uint32_t b = micros() - u; uint32_t sum = 0, most = 0;
      for (int k = 1; k < 6; k++) { const uint32_t v = micros(); draw(P.r, P.room, P.a, P.b, k / 6.f, P.out); const uint32_t d = micros() - v; sum += d; if (d > most) most = d; }
      o += String(i) + " " + P.r.name + " " + b / 1000 + " " + sum / 5000 + " " + most / 1000 + "\n";
    }
    const uint32_t v = micros(); blit(P.out); o += String("blit ") + (micros() - v) / 1000; const uint32_t w = micros(); displayRead(P.b, false); o += String(" read ") + (micros() - w) / 1000 + "\n";
    server.send(200, "text/plain", o);
  });
#endif
}
#endif
