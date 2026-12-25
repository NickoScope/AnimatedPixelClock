// The camera and the microphone of the Sense. See sense.h.
#include "sense.h"
#if defined(XIAO_LINK_ENABLED)
#include <Arduino.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <esp_heap_caps.h>
#include <time.h>
#include "../agent/agent.h"
#include "../agent/photo.h"
#include "../audio/audio_mic.h"
#include "../debug/dbg_log.h"
#include "../display/display.h"
#include "../network/network.h"
#include "../sdfiles/sd_files.h"
#include "../util/psram_json.h"
#include "../web/web.h"
#include "link.h"
#include "sense_page.h"

extern WebServer server;

namespace {
const int    W = 128, H = 64;
const size_t kMostLive = 32 * 1024, kMostShot = 1536 * 1024;
const char  *kConfig = "/agent/sense";            // one digit: 1 the page CAMERA, 2 movement and light, 4 the camera is upside down
void *ps(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

int      s_cfg = -1;
bool     s_page = false, s_viz = false;

// ---- what is being fetched. One piece asked for at a time: the wire's buffer here holds one.
struct { bool on = false; lnk::Shot s; uint8_t *p = nullptr; uint32_t at = 0, askMs = 0, startMs = 0; } rx;
uint8_t *s_live = nullptr, *s_rgb = nullptr;
uint16_t *s_pic = nullptr;
uint32_t s_picMs = 0, s_pics = 0, s_lost = 0;

// ---- a photo or a recording: asked for by a person, kept until the next one
enum Step : uint8_t { NONE, ASKED, COMING, READY, FAILED };
struct Taken { const char *what; uint8_t kind, step = NONE, id = 0; uint16_t arg = 0; bool flash = false; uint8_t *p = nullptr; uint32_t n = 0, askMs = 0, sinceMs = 0; char name[40] = ""; };
Taken s_photo, s_rec;
uint8_t  s_id = 0;
uint32_t s_flashMs = 0;
Taken *takenOf(uint8_t kind) { return kind == lnk::PHOTO ? &s_photo : kind == lnk::RECORDING ? &s_rec : nullptr; }

int cfg() {
  if (s_cfg < 0) {
    File f = LittleFS.exists(kConfig) ? LittleFS.open(kConfig, "r") : File();
    s_cfg = f ? f.read() - '0' : 0;
    if (s_cfg < 0 || s_cfg > 7) s_cfg = 0;
  }
  return s_cfg;
}
bool cfgSet(int v) {
  File f = LittleFS.open(kConfig, "w");
  if (!f || f.write((uint8_t)('0' + v)) != 1) return false;
  s_cfg = v;
  return true;
}

void order(const char *part, const char *what, uint16_t arg = 0, uint8_t id = 0) {
  lnk::Order o = {};
  strncpy(o.part, part, sizeof o.part - 1);
  strncpy(o.what, what, sizeof o.what - 1);
  o.arg = arg;
  o.id = id;
  linkSay(lnk::ORDER, &o, sizeof o);
}
// The state a part should be in: said when it changes and again and again, "off" three times and no more.
struct Said { const char *what = "off"; uint32_t ms = 0; uint8_t offs = 3; uint16_t arg = 0; } s_cam, s_mic;
void keep(Said &s, const char *part, const char *what, uint16_t arg = 0) {
  const bool off = !strcmp(what, "off");
  if (strcmp(s.what, what) || s.arg != arg) { s.what = what; s.arg = arg; s.offs = 0; s.ms = 0; }
  if (s.ms && millis() - s.ms < lnk::kOrderMs) return;
  if (off && s.offs >= 3) return;
  if (off) s.offs++;
  s.ms = millis() | 1;
  order(part, what, arg);
}

void ask() {
  const lnk::Ask a = {rx.s.kind, rx.s.id, rx.at};
  rx.askMs = millis();
  linkSay(lnk::ASK, &a, sizeof a);
}
void stopRx() {
  if (rx.on && rx.s.kind != lnk::LIVE) heap_caps_free(rx.p);
  rx.on = false;
  rx.p = nullptr;
}
void fail(Taken &t, const char *why) {
  dbgLogf("[sense] %s: %s\n", t.what, why);
  t.step = FAILED;
  s_flashMs = 0;
  if (rx.on && rx.s.kind == t.kind) stopRx();
}

void begin(const lnk::Shot &s) {
  if (rx.on && rx.s.kind == s.kind && rx.s.id == s.id) return;
  if (s.kind == lnk::LIVE) {
    if (rx.on || !s_page || s.size > kMostLive) return;             // it is said again, or given up there
    if (!s_live) s_live = (uint8_t *)ps(kMostLive);
    rx.p = s_live;
  } else {
    Taken *t = takenOf(s.kind);
    if (!t || t->step != ASKED || s.id != t->id || s.size > kMostShot || !s.size) return;
    if (rx.on && rx.s.kind != lnk::LIVE) return;                    // one after the other
    stopRx();
    s_flashMs = 0;                                                  // it has been taken
    rx.p = (uint8_t *)ps(s.size);
    if (!rx.p) return fail(*t, "no memory");
    t->step = COMING;
    t->sinceMs = millis();
    t->n = s.size;
  }
  if (!rx.p) return;
  rx.s = s; rx.at = 0; rx.startMs = millis(); rx.on = true;
  ask();
}

void whole() {
  if (rx.s.kind == lnk::LIVE) {
    if (!s_rgb) { s_rgb = (uint8_t *)ps(W * H * 3); s_pic = (uint16_t *)ps(W * H * 2); }
    if (s_rgb && s_pic && photoUnpack(s_live, rx.s.size, s_rgb, W, H)) {
      for (int i = 0; i < W * H; i++) s_pic[i] = (uint16_t)((s_rgb[i * 3] & 0xF8) << 8 | (s_rgb[i * 3 + 1] & 0xFC) << 3 | s_rgb[i * 3 + 2] >> 3);
      s_picMs = millis() | 1;
      s_pics++;
    }
  } else {
    Taken &t = *takenOf(rx.s.kind);
    heap_caps_free(t.p);
    t.p = rx.p; t.n = rx.s.size; t.step = READY;
    rx.p = nullptr;
    struct tm now;
    char when[24];
    if (getLocalTime(&now, 0)) strftime(when, sizeof when, "%Y-%m-%d_%H%M%S", &now);
    else snprintf(when, sizeof when, "%lu", (unsigned long)millis());
    snprintf(t.name, sizeof t.name, "%s.%s", when, t.kind == lnk::PHOTO ? "jpg" : "wav");
    dbgLogf("[sense] %s: %u B in %u ms\n", t.what, (unsigned)t.n, (unsigned)(millis() - rx.startMs));
  }
  rx.on = false;
  rx.p = nullptr;
}

void want(Taken &t, const char *what, uint8_t kind, uint16_t arg, bool flash) {
  t.what = what; t.kind = kind; t.arg = arg; t.flash = flash;
  if (!++s_id) s_id = 1;
  t.id = s_id;
  t.step = ASKED;
  t.sinceMs = millis();
  t.askMs = 0;
  t.name[0] = 0;
  heap_caps_free(t.p);
  t.p = nullptr;
  if (flash) s_flashMs = millis() | 1;
}

void see(Taken &t, const char *part, uint32_t patience) {
  const uint32_t now = millis();
  if (t.step == ASKED) {
    if (!linkPart(part)) return fail(t, "the Sense is not there");
    if (now - t.sinceMs > patience) return fail(t, "nothing came");
    if (t.flash && now - t.sinceMs < 150) return;                   // the screen is white first
    if (!t.askMs || now - t.askMs > 1500) { t.askMs = now | 1; order(part, t.what, t.arg, t.id); }
  } else if (t.step == COMING && (!rx.on || rx.s.kind != t.kind || now - rx.askMs > 6000 || now - t.sinceMs > 60000)) fail(t, "it broke off");
}

// ---- the browser
void say(int code, JsonDocument &d) {
  String out;
  serializeJson(d, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", out);
}
void refuse(int code, const char *why) { JsonDocument d(psramJson()); d["success"] = false; d["error"] = why; say(code, d); }

void tell(JsonObject o, const Taken &t) {
  static const char *const kStep[] = {"none", "asked", "coming", "ready", "failed"};
  o["step"] = kStep[t.step];
  o["id"] = t.id;
  if (t.step == COMING) { o["at"] = rx.at; o["of"] = t.n; }
  if (t.step == READY) { o["size"] = t.n; o["name"] = t.name; }
}
void handleGet() {
  JsonDocument d(psramJson());
  JsonObject o = d.to<JsonObject>();
  linkSenseJson(o);
  o["screen"] = (cfg() & 1) != 0;
  o["watch"] = (cfg() & 2) != 0;
  o["turn"] = (cfg() & 4) != 0;
  o["pictures"] = s_pics;
  o["lost"] = s_lost;
  tell(o["photo"].to<JsonObject>(), s_photo);
  tell(o["rec"].to<JsonObject>(), s_rec);
  say(200, d);
}
void handlePost() {
  netMarkHttp();
  if (webOriginForeign() || webHostForeign()) return refuse(403, "refused: this request came from another origin");
  if (!server.header("Content-Type").startsWith("application/json")) return refuse(415, "Content-Type must be application/json");
  JsonDocument in(psramJson());
  if (server.clientContentLength() > 1024 || deserializeJson(in, server.arg("plain")) || !in.is<JsonObject>()) return refuse(400, "invalid JSON");
  if (!agentPinOk(in["pin"] | (const char *)nullptr)) return;
  if (in["screen"].is<bool>() || in["watch"].is<bool>() || in["turn"].is<bool>()) {
    int v = cfg();
    if (in["screen"].is<bool>()) v = in["screen"].as<bool>() ? v | 1 : v & ~1;
    if (in["watch"].is<bool>()) v = in["watch"].as<bool>() ? v | 2 : v & ~2;
    if (in["turn"].is<bool>()) v = in["turn"].as<bool>() ? v | 4 : v & ~4;
    if (v != cfg() && !cfgSet(v)) return refuse(500, "настройка не записалась");
  }
  if (in["photo"] | false) {
    if (!linkPart("camera")) return refuse(503, "камера не на связи");
    if (s_photo.step == ASKED || s_photo.step == COMING) return refuse(409, "снимок уже делается");
    want(s_photo, "photo", lnk::PHOTO, (cfg() & 4) ? 1 : 0, in["flash"] | false);
  }
  if (in["rec"].is<int>()) {
    if (!linkPart("sound")) return refuse(503, "микрофон не на связи");
    if (s_rec.step == ASKED || s_rec.step == COMING) return refuse(409, "запись уже идёт");
    want(s_rec, "rec", lnk::RECORDING, (uint16_t)constrain(in["rec"].as<int>(), 1, 20), false);
  }
  if (in["keep"].is<const char *>()) {
    Taken &t = in["keep"] == "rec" ? s_rec : s_photo;
    if (t.step != READY) return refuse(409, "сохранять нечего");
    const char *e = sdFileWrite((String(t.kind == lnk::PHOTO ? "/photos/" : "/sounds/") + t.name).c_str(), t.p, t.n);
    if (e) return refuse(503, e);
  }
  JsonDocument d(psramJson());
  d["success"] = true;
  say(200, d);
}
void handleShot() {
  netMarkHttp();
  if (webHostForeign()) return refuse(403, "wrong host");
  if (!agentPinOk(server.header("X-Agent-Pin").c_str())) return;
  const Taken &t = server.arg("what") == "rec" ? s_rec : s_photo;
  if (t.step != READY) return refuse(404, "ещё не готово");
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, t.kind == lnk::PHOTO ? "image/jpeg" : "audio/wav", (PGM_P)t.p, t.n);
}
}  // namespace

void senseTake(const lnk::Frame &f) {
  if (f.type == lnk::SOUND) {
    if (f.n == 164) audioRemotePacket(f.data, f.n);
  } else if (f.type == lnk::SHOT && f.n >= sizeof(lnk::Shot)) {
    lnk::Shot s;
    memcpy(&s, f.data, sizeof s);
    begin(s);
  } else if (f.type == lnk::PIECE && f.n > sizeof(lnk::Ask)) {
    lnk::Ask a;
    memcpy(&a, f.data, sizeof a);
    const uint32_t n = f.n - sizeof a;
    if (!rx.on || a.kind != rx.s.kind || a.id != rx.s.id || a.at != rx.at || n > rx.s.size - rx.at) return;
    memcpy(rx.p + rx.at, f.data + sizeof a, n);
    rx.at += n;
    ask();                                        // the next one; at the end, the thanks
    if (rx.at >= rx.s.size) whole();
  }
}

void senseLoop() {
  const uint32_t now = millis();
  const bool cam = linkPart("camera"), mic = linkPart("sound");
  if (cam) keep(s_cam, "camera", s_page ? "live" : (cfg() & 2) ? "watch" : "off", (cfg() & 4) ? 1 : 0);
  else s_cam = Said();
  const bool forMic = audioRemote(mic);
  if (mic) keep(s_mic, "sound", s_viz && forMic ? "listen" : "off");
  else s_mic = Said();
  if (rx.on) {
    if (rx.s.kind == lnk::LIVE && (!cam || now - rx.startMs > 3000)) { stopRx(); s_lost++; }
    else if (now - rx.askMs > 200 && now - rx.askMs < 6000) { const uint32_t was = rx.askMs; ask(); rx.askMs = was + 200; }   // lost: again, and the clock of patience runs on
  }
  see(s_photo, "camera", 15000);
  see(s_rec, "sound", s_rec.arg * 1000u + 10000);
  if (s_flashMs && now - s_flashMs > 5000) s_flashMs = 0;
}

void senseWants(bool cameraPage, bool visualizer) {
  if (cameraPage && !s_page) s_picMs = 0;         // not the picture of last time
  s_page = cameraPage;
  s_viz = visualizer;
}
bool senseScreenOn() { return (cfg() & 1) && linkPart("camera"); }
bool senseFlash() { return s_flashMs != 0; }

void senseRender() {
  if (s_picMs && millis() - s_picMs < 4000) { display.drawRGBBitmap(0, 0, s_pic, W, H); return; }
  display.setTextSize(1);
  display.setTextColor(DISPLAY_WHITE);
  const char *t = linkPart("camera") ? "CAMERA..." : "NO CAMERA";
  display.setCursor((W - (int)strlen(t) * 6) / 2, 28);
  display.print(t);
}

void senseWebBegin() {
  s_photo.what = "photo"; s_photo.kind = lnk::PHOTO;
  s_rec.what = "rec"; s_rec.kind = lnk::RECORDING;
  server.on("/sense", HTTP_GET, []() { server.send_P(200, "text/html; charset=utf-8", kSensePage); });
  server.on("/api/sense", HTTP_GET, handleGet);
  server.on("/api/sense", HTTP_POST, handlePost);
  server.on("/api/sense/shot", HTTP_GET, handleShot);
}
#endif
