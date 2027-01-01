// See links.h.
#include "panel/skill_mechanics.h"
#include "../network/network.h"
#include "links.h"
#include "guide_merge.h"
#include "panel_book.h"
#include "guide_book.h"
#if defined(AGENT_ENABLED)
#include <Arduino.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <atomic>
#include <esp_heap_caps.h>
#include <math.h>
#include <memory>
#include <mutex>
#include "agent.h"
#include "links_page.h"
#include "nc_stream.h"
#include "panel/links.h"
#include "panel_lua.h"
#include "roots_bundle.h"
#include "../debug/dbg_log.h"
#include "../mqtt/mqtt_bus.h"
#include "../net/net_broker.h"
#include "../net/tls_client.h"
#include "../sdfiles/sd_files.h"
#include "../web/web.h"
#include "../web/web_panel.h"

using namespace nc;
extern WebServer server;

namespace {
const char *kFile = "/agent/links.json";
}
static bool studioAuto(String &base);
static bool studioSet(bool &on, String &own);
namespace {
const size_t kAnswer = 48 * 1024, kTold = 3000, kSkillMax = 6000;      // an answer of a tool holds 6144 B, a longer one is thrown away whole
const uint32_t kPoll = 300000, kStale = 1200000;
void *psNew(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
void *psGrow(void *p, size_t n) { return heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
struct Pool : MemPool { Pool() : MemPool(RawHeap{psNew, psGrow, heap_caps_free}, 192 * 1024) {} };
char *copy(const char *s, size_t n) { char *p = (char *)psNew(n + 1); if (p) { memcpy(p, s, n); p[n] = 0; } return p; }

// {"apis":[{name,url,path,unit,about,header,secret}],"mcp":[{name,url,token,tools,about,words,clock,off}]}
// The text itself, PSRAM. loop() writes it, the broker's task reads it.
std::mutex s_lock;
char *s_text = nullptr;
Span rows(const char *key) { return s_text ? json_get(Span(s_text, strlen(s_text)), key) : Span(); }
Span row(const char *key, const char *name) {
  const Span l = rows(key);
  if (!l.ok()) return Span();
  JsonIter it(l);
  while (it.next()) if (json_is(json_get(it.val, "name"), name)) return it.val;
  return Span();
}

struct Skill { char name[25], about[220]; };
// The guide (panel/PANEL.md) lies whole in the panel's memory: the agent reads this file and the owner edits it. A new
// firmware puts what is new in it among the owner's lines (guide_merge.h); .sum remembers which lines were the firmware's.
const char *const kGuide = "/agent/PANEL.md", *const kGuideSum = "/agent/PANEL.sum";
const size_t kGuideMax = 100000;
std::atomic<bool> s_guideNew{true};                        // the next question takes it anew
String guideText() {
  File o = LittleFS.exists(kGuide) ? LittleFS.open(kGuide, "r") : File();
  const size_t n = o ? o.size() : 0;                         // by blocks: readString() takes a byte at a time
  char *b = n && n <= kGuideMax ? (char *)psNew(n + 1) : nullptr;
  String t;
  size_t at = 0;
  for (int k = 1; b && at < n && k > 0; at += k) if ((k = (int)o.read((uint8_t *)b + at, min(n - at, (size_t)8192))) <= 0) break;
  if (b && at == n) { b[n] = 0; t = b; }
  heap_caps_free(b);
  return t.length() ? t : String(kSkillGuide);
}
bool put(const char *path, const void *p, size_t n) {
  LittleFS.mkdir("/agent");
  File o = LittleFS.open("/agent/guide.tmp", "w");
  const bool ok = o && o.write((const uint8_t *)p, n) == n;
  if (o) o.close();
  return ok && LittleFS.rename("/agent/guide.tmp", path);
}
bool guideWrite(const std::string &t) { const bool ok = put(kGuide, t.data(), t.size()); s_guideNew.store(true); return ok; }
void guideBegin() {
  const std::vector<uint32_t> now = guide_sums(kSkillGuide);
  std::vector<uint32_t> was;
  if (File o = LittleFS.exists(kGuideSum) ? LittleFS.open(kGuideSum, "r") : File()) { was.resize(o.size() / 4); o.read((uint8_t *)was.data(), was.size() * 4); }
  const bool there = LittleFS.exists(kGuide);
  if (there && was == now) return;
  const std::string t = guide_merge(there ? std::string(guideText().c_str()) : std::string(), kSkillGuide, was);
  if (guideWrite(t) && put(kGuideSum, now.data(), now.size() * 4)) dbgLogf("[links] the agent's guide: %u B%s\n", (unsigned)t.size(), there ? ", this firmware's news put in" : "");
}
const int kSkills = 16;
const char *const kOurs[] = {kSkillGuide, kSkillMechanics};                 // built in, first in the list
const int kNOurs = sizeof kOurs / sizeof kOurs[0];
Skill *s_skills = nullptr; int s_nskills = 0; bool s_scanned = false;

struct Value { char name[25]; float v; uint32_t atMs, triedMs, wantedMs; };
Value s_values[8] = {};
struct Asked { char name[25]; uint16_t task; char title[64]; char *text; } s_asked[4] = {};
char s_known[120] = ""; uint32_t s_knownSession = 0;       // the connectors this conversation has used; the broker's task
char s_mcpNote[160] = "";                                  // how the last question with one went; under s_lock

// ------------------------------------------------------------ one request, on the broker's task
struct Answer { int status = 0; char session[80] = ""; char moved[120] = ""; };
bool request(const char *method, const char *url, const String &headers, const char *body, Buf &out, Answer &a, String &why, uint32_t ms) {
  Url u;
  if (!url_read(url, u)) { why = "адрес не подходит"; return false; }
  if (!u.tls && !host_home(u.host)) { why = "без https можно только в домашней сети"; return false; }
  if (!netWayOut()) { why = "нет Wi-Fi"; return false; }
  const uint32_t t0 = millis();
  std::unique_ptr<WiFiClient> c;
  bool there = false;
  for (int i = 0; i < 2 && !there && millis() - t0 < 4000; i++) {      // refused at once: once more. A slow one had its chance: a chain of big keys takes seconds here
    if (u.tls) {
      TlsClient *t = new (std::nothrow) TlsClient;
      c.reset(t);
      if (t) { t->setCACertBundle(kRootsBundle); t->setHandshakeTimeout(15); }
    } else c.reset(new (std::nothrow) WiFiClient);
    there = c && c->connect(u.host, u.port, 5000);
  }
  const uint32_t up = millis() - t0;
  if (!there) { why = String("нет связи с ") + u.host; return false; }
  String q = String(method) + " " + (u.path[0] == '/' ? "" : "/") + u.path + " HTTP/1.1\r\nHost: " + u.host + (u.port == (u.tls ? 443 : 80) ? String() : ":" + String(u.port)) +
             "\r\nConnection: close\r\nUser-Agent: led-matrix-panel/1.0\r\nAccept: application/json, text/event-stream\r\n" + headers;
  if (body) q += String("Content-Type: application/json\r\nContent-Length: ") + strlen(body) + "\r\n";
  q += "\r\n";
  if (body) q += body;
  bool ok = c->write((const uint8_t *)q.c_str(), q.length()) == q.length();
  struct Sink : HttpReader::Sink { Buf &b; bool full = false; explicit Sink(Buf &x) : b(x) {} bool on_body(const char *p, size_t n) override { if (b.size() + n > kAnswer) { full = true; return false; } return b.put(p, n); } } sink(out);
  std::unique_ptr<HttpReader> reader(new HttpReader);               // off the stack: a tool calls this from deep inside
  HttpReader &http = *reader;
  char *rx = (char *)psNew(1024 + 256), *line = rx + 1024; size_t ln = 0; bool head = true;
  while (rx && ok && !http.finished()) {
    if (millis() - t0 > ms) { why = "не успел ответить"; ok = false; break; }
    const int have = c->available();
    if (!have) { if (!c->connected()) break; vTaskDelay(pdMS_TO_TICKS(5)); continue; }
    const int k = c->read((uint8_t *)rx, min(have, 1024));
    if (k <= 0) break;
    for (int i = 0; head && i < k; i++) {                        // two headers the reader does not keep
      if (rx[i] != '\n') { if (ln < 255) line[ln++] = rx[i]; continue; }
      while (ln && line[ln - 1] == '\r') ln--;
      line[ln] = 0;
      if (!ln) head = false;
      if (!strncasecmp(line, "mcp-session-id: ", 16)) strlcpy(a.session, line + 16, sizeof a.session);
      if (!strncasecmp(line, "location: ", 10)) strlcpy(a.moved, line + 10, sizeof a.moved);
      ln = 0;
    }
    ok = http.feed(rx, (size_t)k, sink);
  }
  heap_caps_free(rx);
  c->stop();
  a.status = http.have_headers() ? http.status() : 0;
  dbgLogf("[links] %s: HTTP %d, %u B, connected in %u ms, all in %u ms\n", u.host, a.status, (unsigned)out.size(), (unsigned)up, (unsigned)(millis() - t0));
  if (sink.full) { why = "ответ больше 48 КБ: нужен адрес, который отдаёт меньше"; return false; }
  if (!ok || !rx || out.bad()) { if (!why.length()) why = "ответ не разобран"; return false; }
  if (!http.have_headers() || !(http.finished() || http.until_close())) { why = "связь оборвалась"; return false; }
  if (a.status >= 300 && a.status < 400) { why = String("адрес переехал: ") + a.moved; return false; }
  if (a.status == 401 || a.status == 403) { why = "сервер не пустил: проверьте ключ"; return false; }
  if (a.status < 200 || a.status > 299) { why = String("сервер ответил ") + a.status; return false; }
  return true;
}

// What a source says: the value of its path, up to kTold bytes. s: a copy of its line.
bool fetch(Span s, const char *query, Buf &out, String &why, uint32_t ms) {
  Pool pool;
  Buf url(pool), to(pool), path(pool), header(pool), secret(pool), raw(pool);
  json_str(json_get(s, "url"), url); json_str(json_get(s, "path"), path); json_str(json_get(s, "header"), header); json_str(json_get(s, "secret"), secret);
  if (strstr(url.c_str(), "{q}") && !query[0]) { why = "этому источнику нужен запрос: что искать"; return false; }
  if (!url_fill(url.c_str(), query, to)) { why = "не хватило памяти"; return false; }
  String h;
  if (header.size() && secret.size()) h = String(header.c_str()) + ": " + secret.c_str() + "\r\n";
  Answer a;
  if (!request("GET", to.c_str(), h, nullptr, raw, a, why, ms)) return false;
  if (!json_valid(raw.c_str(), raw.size())) {
    if (path.size()) { why = "в ответе не JSON"; return false; }
    out.put(raw.c_str(), utf8_cut(raw.c_str(), raw.size(), kTold));
    return true;
  }
  if (!link_text(json_path(Span(raw.c_str(), raw.size()), path.c_str()), out, kTold)) { why = String("в ответе нет поля ") + path.c_str(); return false; }
  return true;
}

// The names of a connector's tools: three steps of MCP over HTTP, the answers plain or as one event.
Span told(Buf &b) {
  if (json_valid(b.c_str(), b.size())) return Span(b.c_str(), b.size());
  for (char *p = b.data(); p && (p = strstr(p, "data:"));) {
    p += 5; while (*p == ' ') p++;
    const size_t n = strcspn(p, "\r\n");
    if (json_valid(p, n) && (json_get(Span(p, n), "result").ok() || json_get(Span(p, n), "error").ok())) return Span(p, n);
    p += n;
  }
  return Span();
}
bool toolNames(Span s, Buf &out, String &why, uint32_t ms) {
  Pool pool;
  Buf url(pool), token(pool), b(pool);
  json_str(json_get(s, "url"), url); json_str(json_get(s, "token"), token);
  String h = "MCP-Protocol-Version: 2025-06-18\r\n";
  if (token.size()) h += String("Authorization: Bearer ") + token.c_str() + "\r\n";
  Answer a;
  if (!request("POST", url.c_str(), h, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-06-18\",\"capabilities\":{},\"clientInfo\":{\"name\":\"led-matrix-panel\",\"version\":\"1.0\"}}}", b, a, why, ms)) return false;
  if (!json_get(told(b), "result").ok()) { why = "это не сервер MCP"; return false; }
  if (a.session[0]) h += String("Mcp-Session-Id: ") + a.session + "\r\n";
  b.clear();
  if (!request("POST", url.c_str(), h, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}", b, a, why, ms)) return false;
  b.clear();
  if (!request("POST", url.c_str(), h, "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}", b, a, why, ms)) return false;
  const Span l = json_get(json_get(told(b), "result"), "tools");
  if (!l.ok() || !l.n || l.p[0] != '[') { why = "сервер не назвал инструменты"; return false; }
  out.putc('[');
  JsonIter it(l);
  for (int n = 0; n < 60 && it.next();) {
    const Span name = json_get(it.val, "name"), ro = json_get(json_get(it.val, "annotations"), "readOnlyHint");
    if (!name.ok()) continue;
    Buf d(pool);
    link_text(json_get(it.val, "description"), d, 160);
    if (n++) out.putc(',');
    out.put("{\"name\":"); out.put(name.p, name.n); out.put(",\"about\":"); out.put_jstr(d.c_str()); out.put(ro.ok() && ro.n == 4 ? ",\"reads\":true}" : "}");
  }
  out.putc(']');
  return !out.bad();
}

// ------------------------------------------------------------ the job: one at a time, from loop() to the broker's task and back
enum : uint8_t { IDLE, ASKED, DONE };
enum Why : uint8_t { POLL, ERRAND, TRY, TOOLS };
struct Job {
  std::atomic<uint8_t> state{IDLE};
  Why why = POLL; int slot = 0;
  char *line = nullptr; char query[200] = "";
  bool ok = false; char *text = nullptr; char err[160] = "";
} s_job;
char *s_page = nullptr; bool s_pageOk = false, s_pageWaits = false;      // what the page asked for
void work(void *) {
  Pool pool;
  Buf out(pool); String why;
  const Span s(s_job.line, strlen(s_job.line));
  s_job.ok = s_job.why == TOOLS ? toolNames(s, out, why, 30000) : fetch(s, s_job.query, out, why, 30000);
  s_job.text = s_job.ok ? copy(out.c_str(), out.size()) : nullptr;
  if (!s_job.text) s_job.ok = false;
  strlcpy(s_job.err, why.c_str(), sizeof s_job.err);
  s_job.state.store(DONE);
}
bool start(Why why, int slot, const char *key, const char *name, const char *query) {
  if (s_job.state.load() != IDLE) return false;
  { std::lock_guard<std::mutex> g(s_lock); const Span s = row(key, name); if (!s.ok()) return false; s_job.line = copy(s.p, s.n); }
  if (!s_job.line) return false;
  s_job.why = why; s_job.slot = slot; strlcpy(s_job.query, query, sizeof s_job.query);
  s_job.state.store(ASKED);
  if (nbRunLong(work, nullptr)) return true;
  heap_caps_free(s_job.line); s_job.line = nullptr; s_job.state.store(IDLE);
  return false;                                                  // the broker is busy: at the next turn of loop()
}
Value *value(const char *name, bool make) {
  Value *old = nullptr;
  for (Value &v : s_values) { if (!strcmp(v.name, name)) return &v; if (!old || (int32_t)(v.wantedMs - old->wantedMs) < 0) old = &v; }
  if (!make) return nullptr;
  *old = {}; strlcpy(old->name, name, sizeof old->name); old->v = NAN;
  return old;
}
void finish() {
  const uint32_t now = millis() | 1;
  if (s_job.why == TRY || s_job.why == TOOLS) {
    heap_caps_free(s_page);
    s_page = s_job.ok ? s_job.text : copy(s_job.err, strlen(s_job.err));
    if (s_job.ok) s_job.text = nullptr;
    s_pageOk = s_job.ok; s_pageWaits = false;
  } else if (s_job.why == POLL) {
    Value &v = s_values[s_job.slot];
    v.triedMs = now;
    const float x = s_job.ok ? link_number(s_job.text) : NAN;
    if (!isnan(x)) { v.v = x; v.atMs = now; } else dbgLogf("[links] %s: %s\n", v.name, s_job.ok ? "no number in it" : s_job.err);
  } else {
    Asked &a = s_asked[s_job.slot];
    errandsApi(a.task, a.title, a.text ? a.text : "{}", s_job.ok ? s_job.text : s_job.err, s_job.ok);
    if (s_job.ok) if (Value *v = value(a.name, false)) { const float x = link_number(s_job.text); if (!isnan(x)) { v->v = x; v->atMs = now; } }
    heap_caps_free(a.text); a = {};
  }
  heap_caps_free(s_job.line); heap_caps_free(s_job.text);
  s_job.line = s_job.text = nullptr;
  s_job.state.store(IDLE);
}

// ------------------------------------------------------------ skills
void skillsRead() {
  if (!s_skills && !(s_skills = (Skill *)psNew(sizeof(Skill) * kSkills))) return;
  s_nskills = 0;
  Pool pool;
  auto take = [&](const char *s, size_t n, const char *folder) {
    Buf name(pool), about(pool); size_t body;
    if (s_nskills >= kSkills || !skill_head(s, n, name, about, body) || (folder && strcmp(folder, name.c_str()))) return;
    for (int i = 0; i < s_nskills; i++) if (!strcmp(s_skills[i].name, name.c_str())) return;
    Skill &k = s_skills[s_nskills++];
    strlcpy(k.name, name.c_str(), sizeof k.name);
    const size_t c = utf8_cut(about.c_str(), about.size(), sizeof k.about - 1);
    memcpy(k.about, about.c_str(), c); k.about[c] = 0;
  };
  for (const char *t : kOurs) take(t, strlen(t), nullptr);
  sdFolders("/skills", 40, [&](const char *folder) {
    size_t n = 0; char *b = sdFileRead((String("/skills/") + folder + "/SKILL.md").c_str(), 64 * 1024, n);
    if (b) take(b, n, folder);
    heap_caps_free(b);
  });
}

// ------------------------------------------------------------ the page
bool save(JsonDocument &d) {
  const size_t n = measureJson(d);
  char *p = (char *)psNew(n + 1);
  if (!p) return false;
  serializeJson(d, p, n + 1);
  LittleFS.mkdir("/agent");
  File o = LittleFS.open("/agent/links.tmp", "w");
  const bool ok = o && o.write((const uint8_t *)p, n) == n;
  if (o) o.close();
  if (!ok || !LittleFS.rename("/agent/links.tmp", kFile)) { heap_caps_free(p); return false; }
  std::lock_guard<std::mutex> g(s_lock);
  heap_caps_free(s_text); s_text = p;
  return true;
}
// Not by a String: one that grows past 64 KB writes over its own beginning (WString.cpp keeps its length in 16 bits), and the guide is longer.
void reply(int code, JsonDocument &d) {
  const size_t n = measureJson(d);
  char *b = (char *)psNew(n + 1);
  server.sendHeader("Cache-Control", "no-store");
  if (b) { serializeJson(d, b, n + 1); server.send_P(code, "application/json", b, n); }
  else server.send(503, "application/json", "{\"success\":false,\"error\":\"не хватило памяти\"}");
  heap_caps_free(b);
}
void refuse(int code, const char *why) { JsonDocument d(webJsonAllocator()); d["success"] = false; d["error"] = why; reply(code, d); }
bool plain(const char *s, size_t most) { size_t n = 0; for (; s && s[n]; n++) if ((uint8_t)s[n] < 0x20 || s[n] == 0x7F) return false; return n <= most; }
// nullptr, or what is wrong with the owner's entry; o: where it goes, with its old secret in it.
const char *entry(JsonObjectConst in, JsonObject o, bool mcp) {
  const char *url = in["url"] | "";
  Url u;
  if (!link_name_ok(in["name"] | "")) return "имя: латинские буквы, цифры, - и _, до 24";
  if (strlen(url) > 400 || !url_read(url, u)) return "адрес должен начинаться с https:// и быть без пробелов и русских букв";
  if (!u.tls && (mcp || !host_home(u.host))) return mcp ? "коннектору нужен адрес https:// из интернета: к нему обращается сервер Anthropic" : "без https можно только в домашней сети";
  const char *secret = in[mcp ? "token" : "secret"] | (const char *)nullptr;
  if (secret && !plain(secret, 1500)) return "в ключе есть перенос строки или он слишком длинный";
  for (const char *k : {"about", "words", "unit", "path", "header"}) if (!plain(in[k] | "", 200)) return "слишком длинно: до 200 байт в поле";
  const bool moved = strcmp(o["url"] | "", url) != 0;
  for (const char *k : {"name", "url", "about"}) o[k] = String(in[k] | "");
  if (moved) o.remove(mcp ? "token" : "secret");              // an old key never goes to a new address by itself
  if (secret && secret[0]) o[mcp ? "token" : "secret"] = String(secret);
  if (in["noSecret"] | false) o.remove(mcp ? "token" : "secret");
  if (mcp) {
    o["words"] = String(in["words"] | ""); o["clock"] = in["clock"] | false; o["off"] = in["off"] | false;
    JsonArray t = o["tools"].to<JsonArray>();
    for (JsonVariantConst v : in["tools"].as<JsonArrayConst>()) { const char *n = v | ""; if (n[0] && strlen(n) < 129 && plain(n, 128) && t.size() < 40) t.add(String(n)); }
  } else {
    for (const char *k : {"path", "unit", "header"}) o[k] = String(in[k] | "");
    const char *h = o["header"] | "";
    for (; *h; h++) if (!isalnum((unsigned char)*h) && *h != '-') return "заголовок: латинские буквы и дефис, например Authorization";
    if (o["secret"].is<const char *>() && !(o["header"] | "")[0]) o["header"] = "Authorization";
  }
  return nullptr;
}
void handle() {
  if (webOriginForeign() || webHostForeign()) return refuse(403, "refused: this request came from another origin");
  if (!server.header("Content-Type").startsWith("application/json")) return refuse(415, "Content-Type must be application/json");
  if (server.clientContentLength() > 220000) return refuse(413, "body too large");
  JsonDocument in(webJsonAllocator()), d(webJsonAllocator()), all(webJsonAllocator());
  if (deserializeJson(in, server.arg("plain")) || !in.is<JsonObject>()) return refuse(400, "invalid JSON");
  if (!agentPinOk(in["pin"] | (const char *)nullptr)) return;
  if (s_text) deserializeJson(all, (const char *)s_text);         // only loop() writes it, and this is loop()
  const String op = in["op"] | "list", name = in["name"] | "";
  d["success"] = true;
  if (op == "api" || op == "mcp") {
    const bool mcp = op == "mcp";
    JsonObjectConst e = in["entry"];
    JsonArray l = all[mcp ? "mcp" : "apis"].is<JsonArray>() ? all[mcp ? "mcp" : "apis"].as<JsonArray>() : all[mcp ? "mcp" : "apis"].to<JsonArray>();
    JsonObject o;
    for (JsonObject x : l) if (!strcmp(x["name"] | "", e["name"] | "")) o = x;
    if (o.isNull()) { if (l.size() >= (mcp ? 8 : 20)) return refuse(400, mcp ? "коннекторов уже 8" : "источников уже 20"); o = l.add<JsonObject>(); }
    if (const char *why = entry(e, o, mcp)) return refuse(400, why);
    if (!save(all)) return refuse(500, "не записалось");
    if (!mcp) if (Value *v = value(e["name"] | "", false)) *v = {};
  } else if (op == "remove") {
    const String kind = in["kind"] | "";
    if (kind == "skill") {
      if (!link_name_ok(name.c_str())) return refuse(400, "такого навыка нет");
      if (const char *e = sdFileRemove(("/skills/" + name + "/SKILL.md").c_str())) return refuse(400, e);
      skillsRead();
    } else {
      JsonArray l = all[kind == "mcp" ? "mcp" : "apis"];
      bool gone = false;
      for (size_t i = 0; i < l.size(); i++) if (name == (l[i]["name"] | "")) { l.remove(i); gone = true; break; }
      if (!gone) return refuse(404, "такого нет");
      if (!save(all)) return refuse(500, "не записалось");
    }
  } else if (op == "try" || op == "tools") {
    if (s_pageWaits) return refuse(409, "прошлая проверка ещё идёт");
    if (!start(op == "try" ? TRY : TOOLS, 0, op == "try" ? "apis" : "mcp", name.c_str(), in["query"] | "")) return refuse(503, "сеть занята, попробуйте ещё раз");
    s_pageWaits = true; d["wait"] = true;
    return reply(200, d);
  } else if (op == "got") {
    if (s_pageWaits) { d["wait"] = true; return reply(200, d); }
    if (!s_page) return refuse(404, "ничего не проверялось");
    if (!s_pageOk) return refuse(400, s_page);
    d["text"] = (const char *)s_page;
    return reply(200, d);
  } else if (op == "skill") {
    const char *text = in["text"] | "";
    const size_t n = strlen(text);
    Pool pool; Buf a(pool), b(pool); size_t body;
    if (n > kSkillMax) return refuse(400, "навык длиннее 6000 байт: столько помещается в один ответ инструмента");
    if (!skill_head(text, n, a, b, body)) return refuse(400, "навык начинается так: ---, name: имя латиницей, description: когда он нужен, ---, а дальше текст");
    if (const char *e = sdFileReplace((String("/skills/") + a.c_str() + "/SKILL.md").c_str(), (const uint8_t *)text, n)) return refuse(400, e);
    skillsRead();
  } else if (op == "read") {
    String s;
    if (!linksSkill(name.c_str(), s)) return refuse(404, "такого навыка нет");
    d["text"] = s;
    return reply(200, d);
  } else if (op == "guide") {                                // the agent's one guide, whole; an empty text: the firmware's again
    const char *text = in["text"] | "";
    if (strlen(text) > kGuideMax) return refuse(400, "руководство длиннее 100000 байт");
    if (!guideWrite(text[0] ? std::string(text) : std::string(kSkillGuide))) return refuse(500, "не записалось");
  } else if (op == "studio") {                               // the drawing service: on or off, and where it is
    const String url = in["url"] | "";
    if (url.length() && (!url.startsWith("http://") || url.length() > 80 || url.endsWith("/"))) return refuse(400, "адрес студии: http://адрес:порт, без косой черты в конце");
    all["studio"]["on"] = in["on"] | true; all["studio"]["url"] = url;
    if (!save(all)) return refuse(500, "не записалось");
  } else if (op == "studio_try") {
    Pool pool; Buf out(pool);
    const bool ok = linksStudio("/health", nullptr, out, 5000);
    d["ok"] = ok; d["text"] = String(out.c_str());
    return reply(200, d);
  } else if (op != "list") return refuse(400, "one of list, api, mcp, skill, guide, read, remove, try, tools, got, studio, studio_try");
  for (const char *k : {"apis", "mcp"}) {
    JsonArray l = d[k].to<JsonArray>();
    for (JsonObjectConst x : all[k].as<JsonArrayConst>()) {
      JsonObject o = l.add<JsonObject>();
      o.set(x);
      o["hasSecret"] = x["secret"].is<const char *>() || x["token"].is<const char *>();
      o.remove("secret"); o.remove("token");
    }
  }
  JsonArray l = d["skills"].to<JsonArray>();
  for (int i = 0; i < s_nskills; i++) { JsonObject o = l.add<JsonObject>(); o["name"] = s_skills[i].name; o["about"] = s_skills[i].about; o["own"] = i >= kNOurs; }
  { std::lock_guard<std::mutex> g(s_lock); d["mcpNote"] = String(s_mcpNote); }
  d["card"] = sdCardIn();
  { bool on; String own, base; studioSet(on, own); d["studio"]["on"] = on; d["studio"]["url"] = own; d["studio"]["auto"] = studioAuto(base) ? base : String(""); }
  d["guide"] = guideText();
  reply(200, d);
}
}  // namespace

const uint8_t *linksRoots() { return kRootsBundle; }
void linksBegin() {}
void linksLoop() {
  static bool loaded = false;
  if (!loaded) {
    loaded = true;
    File o = LittleFS.exists(kFile) ? LittleFS.open(kFile, "r") : File();
    if (o) {
      const size_t n = o.size(); char *b = (char *)psNew(n + 1);
      if (b && o.read((uint8_t *)b, n) == n && json_valid(b, n)) { b[n] = 0; std::lock_guard<std::mutex> g(s_lock); s_text = b; b = nullptr; } else dbgLogf("[links] %s is not readable\n", kFile);
      heap_caps_free(b); o.close();
    }
    guideBegin();
    skillsRead();
  }
  const uint32_t now = millis();
  if (!s_scanned && now > 15000 && sdCardIn()) {
    s_scanned = true;
    for (const char *f : {"/skills", "/climate", "/backup", "/agent"}) sdFolderMake(f);      // so the owner sees where things go
    skillsRead();
  }
  const uint8_t st = s_job.state.load();
  if (st == DONE) return finish();
  static uint32_t turnMs = 0;
  if (st != IDLE || now - turnMs < 1000 || !netWayOut()) return;
  turnMs = now;
  for (int i = 0; i < 4; i++) if (s_asked[i].name[0]) { start(ERRAND, i, "apis", s_asked[i].name, ""); return; }
  for (int i = 0; i < 8; i++) { const Value &v = s_values[i]; if (v.name[0] && now - v.wantedMs < 60000 && (!v.triedMs || now - v.triedMs > kPoll)) { start(POLL, i, "apis", v.name, ""); return; } }
}
bool linksKnown(const char *source) { std::lock_guard<std::mutex> g(s_lock); return row("apis", source).ok(); }
void linksNames(JsonArray to) {
  Pool pool;
  std::lock_guard<std::mutex> g(s_lock);
  const Span l = rows("apis");
  if (!l.ok()) return;
  JsonIter it(l);
  while (it.next()) { Buf n(pool), u(pool); json_str(json_get(it.val, "name"), n); json_str(json_get(it.val, "url"), u); if (!strstr(u.c_str(), "{q}")) to.add(String(n.c_str())); }
}
float linksNumber(const char *source) {
  if (!linksKnown(source)) return NAN;
  Value *v = value(source, true);
  v->wantedMs = millis();
  return v->atMs && millis() - v->atMs < kStale ? v->v : NAN;
}
bool linksAsk(const char *source, uint16_t task, const char *text, const char *title) {
  if (!linksKnown(source)) return false;
  for (Asked &a : s_asked) if (!a.name[0]) { a.text = copy(text, strlen(text)); a.task = task; strlcpy(a.title, title, sizeof a.title); strlcpy(a.name, source, sizeof a.name); return true; }
  return false;
}
void linksForget() {
  LittleFS.remove(kFile);
  std::lock_guard<std::mutex> g(s_lock);
  heap_caps_free(s_text); s_text = nullptr;
}
void linksBrief(JsonObject o) {
  Pool pool;
  std::lock_guard<std::mutex> g(s_lock);
  for (const char *k : {"apis", "mcp"}) {
    const Span l = rows(k);
    if (!l.ok()) continue;
    String s;
    JsonIter it(l);
    while (it.next() && s.length() < 900) {
      Buf n(pool), a(pool), u(pool), url(pool);
      const Span off = json_get(it.val, "off");
      if (off.ok() && off.n == 4) continue;
      json_str(json_get(it.val, "name"), n); json_str(json_get(it.val, "about"), a); json_str(json_get(it.val, "unit"), u); json_str(json_get(it.val, "url"), url);
      if (s.length()) s += "; ";
      s += n.c_str();
      if (a.size()) s += String(": ") + a.c_str();
      if (u.size()) s += String(", ") + u.c_str();
      if (strstr(url.c_str(), "{q}")) s += " (нужен query)";
    }
    if (s.length()) o[k[0] == 'a' ? "источники" : "коннекторы"] = s;
  }
  String s;
  for (int i = 0; i < s_nskills && s.length() < 1200; i++) { if (s.length()) s += "; "; s += String(s_skills[i].name) + ": " + s_skills[i].about; }
  if (s.length()) o["навыки"] = s;
}
bool linksSkill(const char *name, String &out) {
  if (!link_name_ok(name)) return false;
  for (int i = 0; i < kNOurs && i < s_nskills; i++) if (!strcmp(name, s_skills[i].name)) {
    out = kOurs[i] == kSkillGuide ? guideText() : String(kOurs[i]);
    return true;
  }
  size_t n = 0; char *b = sdFileRead((String("/skills/") + name + "/SKILL.md").c_str(), 64 * 1024, n);
  if (!b) return false;
  b[utf8_cut(b, n, kSkillMax)] = 0;
  out = b;
  heap_caps_free(b);
  return true;
}
bool linksGuide(const char *query, String &out) { const String t = guideText(); out = guide::find(t.c_str(), query).c_str(); return out.length() > 0; }
bool linksGuideNew(String &out) { if (!s_guideNew.exchange(false)) return false; out = guideText(); return true; }
bool linksApi(const char *name, const char *query, Buf &out, uint32_t ms) {
  char *line;
  { std::lock_guard<std::mutex> g(s_lock); const Span s = row("apis", name); line = s.ok() ? copy(s.p, s.n) : nullptr; }
  if (!line) { out.put("такого источника нет: имена в поле «источники»"); return false; }
  String why;
  const bool ok = fetch(Span(line, strlen(line)), query, out, why, min(ms, (uint32_t)25000));
  heap_caps_free(line);
  if (!ok) { out.clear(); out.put(why.c_str()); }
  return ok;
}
// Where the studio is: the owner's address of the page "Связи агента", else port 8765 of Home Assistant (the MQTT broker's host).
static bool studioAuto(String &base) {
  char ip[40] = "";
#if defined(MQTT_BUS_ENABLED)
  if (!mqttBusBrokerIp(ip, sizeof ip)) return false;
  base = String("http://") + ip + ":8765";
  return true;
#else
  return false;
#endif
}
static bool studioSet(bool &on, String &own) {
  std::lock_guard<std::mutex> g(s_lock);
  JsonDocument all(webJsonAllocator());
  on = true; own = "";
  if (!s_text || deserializeJson(all, (const char *)s_text)) return false;
  on = all["studio"]["on"] | true; own = all["studio"]["url"] | "";
  return true;
}
bool linksStudio(const char *path, const char *body, Buf &out, uint32_t ms) {
  bool on; String own, base;
  studioSet(on, own);
  if (!on) { out.put("студия выключена хозяином: рисуй обычным способом, сам"); return false; }
  if (own.length()) base = own;
  else if (!studioAuto(base)) { out.put("студия живёт на Home Assistant, а связи с ним сейчас нет: рисуй обычным способом, сам"); return false; }
  const String url = base + path;
  Answer a;
  String why;
  const bool ok = request(body ? "POST" : "GET", url.c_str(), String("X-From-Panel: 1\r\n"), body, out, a, why, min(ms, (uint32_t)60000));
  if (!ok) { out.clear(); out.put((String("студия не ответила: ") + why + ". Рисуй обычным способом, сам").c_str()); return false; }
  return a.status == 200;
}
int linksMcp(const char *text, uint32_t session, bool clock, char *&servers, char *&tools) {
  Pool pool;
  Buf s(pool), t(pool), n(pool);
  servers = tools = nullptr;
  if (session != s_knownSession || !session) { s_known[0] = 0; s_knownSession = session; }
  int k;
  { std::lock_guard<std::mutex> g(s_lock); k = mcp_words(pool, rows("mcp"), text, clock, s_known, s, t, n); }
  if (!k) return 0;
  servers = copy(s.c_str(), s.size()); tools = copy(t.c_str(), t.size());
  if (!servers || !tools) { heap_caps_free(servers); heap_caps_free(tools); servers = tools = nullptr; return 0; }
  strlcpy(s_known, n.c_str(), sizeof s_known);
  dbgLogf("[links] connectors: %s\n", s_known);
  return k;
}
void linksMcpEnd(bool ok, const char *detail) {
  std::lock_guard<std::mutex> g(s_lock);
  snprintf(s_mcpNote, sizeof s_mcpNote, "%s%s", ok ? "ответ получен" : "не вышло: ", ok ? "" : detail);
  s_mcpNote[utf8_cut(s_mcpNote, strlen(s_mcpNote), sizeof s_mcpNote - 1)] = 0;
}
void linksWebBegin() {
  server.on("/api/links", HTTP_POST, handle);
  server.on("/links", HTTP_GET, []() { webSendPage(kLinksPage); });
}
#endif
