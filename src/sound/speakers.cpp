// See speakers.h.
#include "speakers.h"
#include "sound.h"
#if defined(SOUND_ENABLED) && defined(AGENT_ENABLED)
#include <LittleFS.h>
#include <atomic>
#include <WebServer.h>
#include <esp_random.h>
#include <mutex>
#include <vector>
#include "../agent/agent.h"
#include "../debug/dbg_log.h"
#include "../web/web.h"

extern WebServer server;

namespace {
const char *const kFile = "/speakers.json";
const uint32_t kGone = 30000, kPairFor = 180000, kKeep = 120000;     // the bridge comes every 5 s; words two minutes old are not said
const int kMost = 24, kTries = 3, kQueue = 6;
struct Speaker { String id, name, kind; bool live = false, joined = false, on = false; };
struct Words { String text, to; bool ask; uint32_t ms; };
std::mutex s_lock;                                  // speakersSay comes from the agent's task
std::vector<Speaker> s_all;
std::vector<Words> s_words;
String s_pairId; char s_code[5] = ""; bool s_told = false; int s_wrong = 0; uint32_t s_pairMs = 0, s_seenMs = 0; bool s_seen = false, s_read = false;
std::atomic<bool> s_panel{false};                   // our own loudspeaker

bool here() { return s_seen && millis() - s_seenMs < kGone; }
Speaker *find(const String &id) { for (auto &x : s_all) if (x.id == id) return &x; return nullptr; }
void unpair() { s_pairId = ""; s_code[0] = 0; s_told = false; s_wrong = 0; }
bool save() {
  JsonDocument d; d["panel"] = s_panel.load(); JsonArray l = d["speakers"].to<JsonArray>();
  for (auto &x : s_all) if (x.joined) { JsonObject o = l.add<JsonObject>(); o["id"] = x.id; o["name"] = x.name; o["kind"] = x.kind; o["on"] = x.on; }
  File f = LittleFS.open("/speakers.tmp", "w");
  if (!f) return false;
  const bool ok = serializeJson(d, f) > 0; f.close();
  return ok && LittleFS.rename("/speakers.tmp", kFile);
}
void read() {
  if (s_read) return;
  s_read = true;
  File f = LittleFS.exists(kFile) ? LittleFS.open(kFile, "r") : File();
  JsonDocument d;
  if (!f || deserializeJson(d, f)) { s_panel = soundOwnVoice(); return; }      // whoever has set a speech service has heard it till now
  s_panel = d["panel"] | false;
  for (JsonObjectConst o : d["speakers"].as<JsonArrayConst>()) if ((int)s_all.size() < kMost) { Speaker x; x.id = o["id"] | ""; x.name = o["name"] | ""; x.kind = o["kind"] | "alice"; x.joined = true; x.on = o["on"] | false; if (x.id.length()) s_all.push_back(x); }
}
void stale() {
  if (s_pairId.length() && millis() - s_pairMs > kPairFor) unpair();
  for (size_t i = s_words.size(); i--;) if (millis() - s_words[i].ms > kKeep) s_words.erase(s_words.begin() + i);
}
void reply(int code, JsonDocument &d) { String s; serializeJson(d, s); server.sendHeader("Cache-Control", "no-store"); server.send(code, "application/json", s); }
void refuse(int code, const char *why) { JsonDocument d; d["success"] = false; d["error"] = why; reply(code, d); }

// The bridge: here are the speakers, what is there to say?
void sync(JsonDocument &in) {
  s_seen = true; s_seenMs = millis();
  for (auto &x : s_all) x.live = false;
  for (JsonObjectConst o : in["list"].as<JsonArrayConst>()) {
    const String id = o["id"] | "";
    if (!id.length() || id.length() > 80) continue;
    Speaker *x = find(id);
    if (!x) { if ((int)s_all.size() >= kMost) continue; s_all.push_back(Speaker()); x = &s_all.back(); x->id = id; }
    x->name = String(o["name"] | "").substring(0, 80); x->kind = String(o["kind"] | "alice").substring(0, 8); x->live = o["on"] | false;
  }
  // The voice it lends: at the address it comes from.
  const JsonObjectConst v = in["voice"];
  if (!v.isNull()) soundLend(String("http://") + (v["host"].is<const char *>() ? String(v["host"].as<const char *>()) : server.client().remoteIP().toString()) + ":" + (v["port"] | 8123) + (v["path"] | "/"), v["key"] | "");
  JsonDocument d; d["success"] = true; d["self"] = soundPlayerName();      // Music Assistant has us among its players: not twice
  JsonArray c = d["chosen"].to<JsonArray>();
  for (auto &x : s_all) if (x.joined && x.on) c.add(x.id);
  if (s_pairId.length() && !s_told) { d["pair"]["id"] = s_pairId; d["pair"]["code"] = s_code; s_told = true; }
  JsonArray w = d["say"].to<JsonArray>();
  for (auto &x : s_words) { JsonObject o = w.add<JsonObject>(); o["text"] = x.text; o["ask"] = x.ask; if (x.to.length()) o["to"].to<JsonArray>().add(x.to); }
  s_words.clear();
  reply(200, d);
}
void handle() {
  if (webOriginForeign() || webHostForeign()) return refuse(403, "refused: this request came from another origin");
  if (server.clientContentLength() > 8192) return refuse(413, "body too large");
  JsonDocument in;
  if (deserializeJson(in, server.arg("plain")) || !in.is<JsonObject>()) return refuse(400, "invalid JSON");
  const String op = in["op"] | "list", id = in["id"] | "";
  std::lock_guard<std::mutex> g(s_lock);
  read(); stale();
  if (op == "sync") { if (agentPinOk(in["pin"] | (const char *)nullptr)) sync(in); return; }      // the code goes to nobody else
  if (id == "panel") {
    if (op == "choose") { s_panel = in["on"] | false; if (!save()) return refuse(500, "не записалось"); }
    else if (op == "test") { String why; if (!soundSay("Проверка. Панель говорит сама.", SOUND_OWNER, why)) return refuse(409, why.c_str()); }
    else return refuse(400, "one of list, pair, code, again, cancel, choose, forget, test, sync");
  }
  Speaker *x = find(id);
  if (id == "panel") {}
  else if (op == "pair") {
    if (!here()) return refuse(409, "мост Home Assistant не на связи");
    if (!x || !x->live) return refuse(404, "эта колонка не на связи");
    unpair(); s_pairId = id; s_pairMs = millis(); snprintf(s_code, sizeof s_code, "%04u", (unsigned)(esp_random() % 10000));
  } else if (op == "code") {
    if (!s_pairId.length()) return refuse(409, "код устарел, начните подключение снова");
    if (String(in["code"] | "") != s_code) {
      if (++s_wrong >= kTries) { unpair(); return refuse(403, "код не подошёл три раза, начните подключение снова"); }
      return refuse(403, "код не подошёл");
    }
    if (Speaker *p = find(s_pairId)) p->joined = p->on = true;
    unpair();
    if (!save()) return refuse(500, "не записалось");
  } else if (op == "again") { if (s_pairId.length()) s_told = false; }
  else if (op == "cancel") unpair();
  else if (op == "choose" || op == "forget" || op == "test") {
    if (!x || !x->joined) return refuse(404, "эта колонка не подключена");
    if (op == "test") {
      if (!here() || !x->live) return refuse(409, "эта колонка не на связи");
      if ((int)s_words.size() < kQueue) s_words.push_back({"Проверка. Панель говорит через эту колонку.", id, false, millis()});
    } else {
      if (op == "choose") x->on = in["on"] | false; else x->joined = x->on = false;
      if (!save()) return refuse(500, "не записалось");
    }
  } else if (op != "list") return refuse(400, "one of list, pair, code, again, cancel, choose, forget, test, sync");
  JsonDocument d; d["success"] = true; d["bridge"] = here(); d["pairing"] = s_pairId;
  JsonArray l = d["speakers"].to<JsonArray>();
  { JsonObject o = l.add<JsonObject>(); o["id"] = "panel"; o["kind"] = "panel"; o["live"] = soundCanSpeak(); o["joined"] = true; o["on"] = s_panel.load(); }
  for (auto &s : s_all) { JsonObject o = l.add<JsonObject>(); o["id"] = s.id; o["kind"] = s.kind; o["name"] = s.name; o["live"] = here() && s.live; o["joined"] = s.joined; o["on"] = s.on; }
  reply(200, d);
}
}  // namespace

bool speakersPanel() { { std::lock_guard<std::mutex> g(s_lock); read(); } return s_panel.load(); }
bool speakersSay(const char *text, const char *what, bool ask, String &said) {
  if (!text || !text[0]) {                            // the places, for the agent to choose from
    std::lock_guard<std::mutex> g(s_lock);
    read();
    said = String("динамик панели (") + (s_panel ? "включён" : "выключен") + (soundCanSpeak() ? "" : ", голоса нет") + ")";
    for (auto &x : s_all) if (x.joined) said += "; " + x.name + " (" + (x.kind == "alice" ? "Алиса" : "плеер") + (x.on ? ", включена" : ", выключена") + (here() && x.live ? "" : ", не на связи") + ")";
    if (!here()) said += ". Мост Home Assistant не на связи";
    return true;
  }
  String want = what ? what : "", names, to, why; want.trim();
  const bool byName = want.length() > 0, ours = byName && String("динамик панели").indexOf(want) >= 0;
  bool alice = false, panel;
  { std::lock_guard<std::mutex> g(s_lock);
    read(); stale();
    panel = byName ? ours : s_panel.load();
    if (here() && !ours) for (auto &x : s_all) if (x.joined && x.live) {
      if (byName ? x.name.indexOf(want) < 0 : !x.on) continue;
      if (byName) to = x.id;
      if (names.length()) names += ", ";
      names += x.name; alice |= x.kind == "alice";
      if (byName) break;
    }
    if (names.length()) {
      if ((int)s_words.size() >= kQueue) { said = "очередь полна"; return false; }
      s_words.push_back({String(text).substring(0, 1000), to, ask, millis()});
    }
  }
  if (panel && soundSay(text, SOUND_OWNER, why)) { if (names.length()) names += ", "; names += "динамик панели"; }
  if (!names.length()) {
    said = panel ? why : byName ? "такой колонки среди подключённых нет или она не на связи" : "ни одна подключённая колонка не включена или не на связи: хозяин выбирает их на странице /sound";
    return false;
  }
  said = "говорит: " + names;
  if (ask && !alice) said += ". Микрофон есть только у колонок с Алисой: ответа голосом не будет";
  dbgLogf("[speakers] to say, %u bytes\n", (unsigned)strlen(text));
  return true;
}
void speakersWebBegin() { server.on("/api/speakers", HTTP_POST, handle); }
#endif
