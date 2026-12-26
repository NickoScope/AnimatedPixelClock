// The camera and the microphone of the Sense. See sense.h.
#include "sense.h"
#if defined(XIAO_LINK_ENABLED)
#include <Arduino.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <time.h>
#include "../agent/agent.h"
#include "../agent/photo.h"
#include "../agent/photo_view.h"
#include "../audio/audio_mic.h"
#include "../debug/dbg_log.h"
#include "../display/display.h"
#include "../network/network.h"
#include "../panel/panel.h"
#include "../sdfiles/sd_files.h"
#include "../util/psram_json.h"
#include "../web/web.h"
#include "link.h"
#include "sense_page.h"

extern WebServer server;

namespace {
const int    W = 128, H = 64;
const size_t kMostLive = 32 * 1024, kMostShot = 4608 * 1024;
const char  *kConfig = "/agent/sense";            // one digit: 1 the page CAMERA, 2 movement and light, 4 the camera is upside down
void *ps(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

int      s_cfg = -1;
bool     s_page = false, s_viz = false;
bool     s_liveAsked = false;                  // by the agent: the page is there though it is not in the walk
uint32_t s_hearMs = 0, s_hearFor = 0, s_showBy = 0;

// ---- what is being fetched. One piece asked for at a time: the wire's buffer here holds one.
struct { bool on = false; lnk::Shot s; uint8_t *p = nullptr; uint32_t at = 0, askMs = 0, startMs = 0; } rx;
uint8_t *s_live = nullptr, *s_rgb = nullptr;
uint16_t *s_pic = nullptr;
uint32_t s_picMs = 0, s_pics = 0, s_lost = 0;

// ---- a photo or a recording: asked for by a person, kept until the next one
enum Step : uint8_t { NONE, ASKED, COMING, READY, FAILED };
struct Taken { const char *what; uint8_t kind, step = NONE, id = 0; uint16_t arg = 0; bool flash = false; uint8_t *p = nullptr; uint32_t n = 0, askMs = 0, sinceMs = 0; char name[40] = ""; };
Taken s_photo, s_rec, s_film, s_clip;           // the clip comes after the film, with its id: the same in small
uint8_t  s_id = 0;
uint32_t s_flashMs = 0;
Taken *takenOf(uint8_t kind) {
  switch (kind) {
  case lnk::PHOTO: return &s_photo;
  case lnk::RECORDING: return &s_rec;
  case lnk::VIDEO: return &s_film;
  case lnk::CLIP: return &s_clip;
  default: return nullptr;
  }
}
uint32_t s_playMs = 0;                          // the clip is on the page CAMERA since then, 0: it is not
int      s_playAt = -1;                         // the picture of it that s_pic holds

// The clip's own table, checked once: every picture lies inside it.
int clipCount() {
  static uint8_t id = 0; static int n = 0;
  if (s_clip.step != READY) return 0;
  if (id == s_clip.id) return n;
  id = s_clip.id; n = 0;
  const uint8_t *p = s_clip.p;
  uint16_t c;
  if (s_clip.n < 16 || memcmp(p, "SCL1", 4)) return 0;
  memcpy(&c, p + 4, 2);
  uint32_t at = 8 + c * 8u;
  if (at > s_clip.n) return 0;
  for (int i = 0; i < c; i++) { uint32_t len; memcpy(&len, p + 8 + i * 8, 4); if (len > s_clip.n - at) return 0; at += len; }
  return n = c;
}
bool unpack(const uint8_t *jpeg, size_t n);
void clipDraw() {
  const int n = clipCount();
  uint32_t last, h[2], at = 8 + n * 8u;
  memcpy(&last, s_clip.p + 8 + (n - 1) * 8 + 4, 4);
  const uint32_t t = (millis() - s_playMs) % (last + 400);
  int i = -1;
  uint32_t where = at, len = 0;
  for (int k = 0; k < n; k++) {
    memcpy(h, s_clip.p + 8 + k * 8, 8);
    if (k && h[1] > t) break;
    i = k; where = at; len = h[0];
    at += h[0];
  }
  if (i != s_playAt && unpack(s_clip.p + where, len)) s_playAt = i;
}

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
  s.ms = lnk::moment(millis());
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
  if (t.kind == lnk::CLIP) s_showBy = 0;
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

bool unpack(const uint8_t *jpeg, size_t n) {
  if (!s_rgb) { s_rgb = (uint8_t *)ps(W * H * 3); s_pic = (uint16_t *)ps(W * H * 2); }
  if (!s_rgb || !s_pic || !photoUnpack(jpeg, n, s_rgb, W, H)) return false;
  for (int i = 0; i < W * H; i++) s_pic[i] = (uint16_t)((s_rgb[i * 3] & 0xF8) << 8 | (s_rgb[i * 3 + 1] & 0xFC) << 3 | s_rgb[i * 3 + 2] >> 3);
  return true;
}

void whole() {
  if (rx.s.kind == lnk::LIVE) {
    if (unpack(s_live, rx.s.size)) {
      s_picMs = lnk::moment(millis());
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
    snprintf(t.name, sizeof t.name, "%s.%s", when, t.kind == lnk::PHOTO ? "jpg" : t.kind == lnk::VIDEO ? "mov" : t.kind == lnk::CLIP ? "scl" : "wav");
    dbgLogf("[sense] %s: %u B in %u ms\n", t.what, (unsigned)t.n, (unsigned)(millis() - rx.startMs));
  }
  rx.on = false;
  rx.p = nullptr;
}

void want(Taken &t, const char *what, uint8_t kind, uint16_t arg, bool flash) {
  t.what = what; t.kind = kind; t.arg = arg; t.flash = flash;
  static bool first = true;                       // the Sense may remember the numbers from before this start
  if (first) { first = false; s_id = (uint8_t)(esp_random() % 250); }
  if (!++s_id || s_id == 255) s_id = 1;
  t.id = s_id;
  t.step = ASKED;
  t.sinceMs = millis();
  t.askMs = 0;
  t.name[0] = 0;
  heap_caps_free(t.p);
  t.p = nullptr;
  if (kind == lnk::CLIP) { t.id = --s_id; s_playMs = 0; }        // its film's
  if (flash) s_flashMs = lnk::moment(millis());
}

void see(Taken &t, const char *part, uint32_t patience) {
  const uint32_t now = millis();
  if (t.step == ASKED) {
    if (!linkPart(part)) return fail(t, "the Sense is not there");
    if (now - t.sinceMs > patience) return fail(t, "nothing came");
    if (t.kind == lnk::CLIP) { if (s_film.step == FAILED) fail(t, "no film"); return; }
    if (t.flash && now - t.sinceMs < 150) return;                   // the screen is white first
    if (!t.askMs || now - t.askMs > 1500) { t.askMs = lnk::moment(now); order(part, t.what, t.arg, t.id); }
  } else if (t.step == COMING && (!rx.on || rx.s.kind != t.kind || now - rx.askMs > 6000 || now - t.sinceMs > 180000)) fail(t, "it broke off");
}

bool showNamed(const char *name) {
  for (int i = 0; i < panelPageCount(); i++) if (!strcmp(panelPageName((uint8_t)i), name)) return panelShowPage((uint8_t)i);
  return false;
}
bool showCamera() { return showNamed("CAMERA"); }
bool playClip() {
  if (clipCount() < 1) return false;
  s_playMs = lnk::moment(millis());               // first: the page is there for it
  s_playAt = -1;
  if (showCamera()) return true;
  s_playMs = 0;
  return false;
}
bool filmBusy() { return s_film.step == ASKED || s_film.step == COMING || s_clip.step == ASKED || s_clip.step == COMING; }
void filmStart(int sec) {
  want(s_film, "film", lnk::VIDEO, (uint16_t)(sec << 1 | ((cfg() & 4) ? 1 : 0)), false);
  want(s_clip, "clip", lnk::CLIP, 0, false);
  s_showBy = 0;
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
  tell(o["film"].to<JsonObject>(), s_film);
  tell(o["clip"].to<JsonObject>(), s_clip);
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
  if (in["film"].is<int>()) {
    if (!linkPart("camera")) return refuse(503, "камера не на связи");
    if (filmBusy()) return refuse(409, "видео уже пишется");
    filmStart(constrain(in["film"].as<int>(), 1, 30));
  }
  if (in["view"] | false) {
    if (s_photo.step != READY) return refuse(409, "показывать нечего");
    if (!photoViewKeep(s_photo.p, s_photo.n)) return refuse(500, "снимок не открылся");
    photoViewOpen(true);
    if (!showNamed("PHOTO")) return refuse(409, "экран не переключился");
  }
  if (in["play"].is<bool>()) {
    if (!in["play"].as<bool>()) s_playMs = 0;
    else {
      if (clipCount() < 1) return refuse(409, "показывать нечего");
      if (!playClip()) return refuse(409, "экран не переключился");
    }
  }
  if (in["keep"].is<const char *>()) {
    Taken &t = in["keep"] == "rec" ? s_rec : in["keep"] == "film" ? s_film : s_photo;
    if (t.step != READY) return refuse(409, "сохранять нечего");
    const char *e = sdFileWrite((String(t.kind == lnk::PHOTO ? "/photos/" : t.kind == lnk::VIDEO ? "/video/" : "/sounds/") + t.name).c_str(), t.p, t.n);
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
  const String what = server.arg("what");
  const Taken &t = what == "rec" ? s_rec : what == "film" ? s_film : s_photo;
  if (t.step != READY) return refuse(404, "ещё не готово");
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(t.n);
  server.send(200, t.kind == lnk::PHOTO ? "image/jpeg" : t.kind == lnk::VIDEO ? "video/quicktime" : "audio/wav", "");
  for (uint32_t at = 0; at < t.n && server.client().connected(); at += 16384) {      // a film is a megabyte: loop() waits, the watchdog must not
    server.sendContent_P((PGM_P)t.p + at, min<uint32_t>(16384, t.n - at));
    esp_task_wdt_reset();
  }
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
  if (cam) keep(s_cam, "camera", s_page && !s_playMs ? "live" : (cfg() & 2) ? "watch" : "off", (cfg() & 4) ? 1 : 0);
  else s_cam = Said();
  const bool forMic = audioRemote(mic);
  if (mic) keep(s_mic, "sound", (s_viz && forMic) || (s_hearFor && now - s_hearMs < s_hearFor) ? "listen" : "off");
  else s_mic = Said();
  if (rx.on) {
    if (rx.s.kind == lnk::LIVE && (!cam || now - rx.startMs > 3000)) { stopRx(); s_lost++; }
    else if (now - rx.askMs > 200 && now - rx.askMs < 6000) { const uint32_t was = rx.askMs; ask(); rx.askMs = was + 200; }   // lost: again, and the clock of patience runs on
  }
  see(s_photo, "camera", 15000);
  see(s_rec, "sound", s_rec.arg * 1000u + 10000);
  see(s_film, "camera", (s_film.arg >> 1) * 1000u + 15000);
  see(s_clip, "camera", 300000);
  if (s_flashMs && now - s_flashMs > 5000) s_flashMs = 0;
  if (s_showBy && s_clip.step == READY && !agentAnswering()) { s_showBy = 0; agentDismiss(); playClip(); }      // the agent's film, when its answer is off the screen
  else if (s_showBy && (int32_t)(now - s_showBy) > 0) s_showBy = 0;
}

void senseWants(bool cameraPage, bool visualizer) {
  if (cameraPage && !s_page) s_picMs = 0;         // not the picture of last time
  static bool seen = false;                       // the page has been on the screen: leaving it ends what was asked for
  if (!s_playMs && !s_liveAsked) seen = false;
  else if (cameraPage) seen = true;
  else if (seen && !agentOnScreen()) { s_playMs = 0; s_liveAsked = false; }
  s_page = cameraPage;
  s_viz = visualizer;
}
bool senseScreenOn() { return s_playMs || s_liveAsked || ((cfg() & 1) && linkPart("camera")); }   // or a clip is being shown
bool senseFlash() { return s_flashMs != 0; }

void senseRender() {
  if (s_playMs && clipCount() > 0) { clipDraw(); if (s_playAt >= 0) display.drawRGBBitmap(0, 0, s_pic, W, H); return; }
  if (s_picMs && millis() - s_picMs < 4000) { display.drawRGBBitmap(0, 0, s_pic, W, H); return; }
  display.setTextSize(1);
  display.setTextColor(DISPLAY_WHITE);
  const char *t = linkPart("camera") ? "CAMERA..." : "NO CAMERA";
  display.setCursor((W - (int)strlen(t) * 6) / 2, 28);
  display.print(t);
}

bool sensePhoto(bool flash, const char *&why) {
  if (!linkPart("camera")) { why = "камера не на связи"; return false; }
  if (s_photo.step == ASKED || s_photo.step == COMING) { why = "снимок уже делается"; return false; }
  if (filmBusy()) { why = "камера сейчас пишет видео"; return false; }
  want(s_photo, "photo", lnk::PHOTO, (uint16_t)(((cfg() & 4) ? 1 : 0) | 1 << 1), flash);
  return true;
}
int  sensePhotoStep() { const uint8_t s = s_photo.step; return s == READY ? 1 : s == ASKED || s == COMING ? 0 : -1; }
bool sensePhotoCopy(uint8_t *&p, uint32_t &n) {
  if (s_photo.step != READY || !(p = (uint8_t *)ps(s_photo.n))) return false;
  memcpy(p, s_photo.p, n = s_photo.n);
  return true;
}
bool senseFilm(int seconds, const char *&why) {
  if (!linkPart("camera")) { why = "камера не на связи"; return false; }
  if (filmBusy()) { why = "видео уже пишется"; return false; }
  filmStart(constrain(seconds, 3, 30));
  s_showBy = lnk::moment(millis() + 240000);
  return true;
}
bool senseLive(const char *&why) {
  if (!linkPart("camera")) { why = "камера не на связи"; return false; }
  s_playMs = 0;
  s_liveAsked = true;
  if (showCamera()) return true;
  s_liveAsked = false;
  why = "экран не переключился";
  return false;
}
void senseHear(uint32_t ms) { s_hearMs = millis(); s_hearFor = ms; }

void senseWebBegin() {
  s_photo.what = "photo"; s_photo.kind = lnk::PHOTO;
  s_rec.what = "rec"; s_rec.kind = lnk::RECORDING;
  s_film.what = "film"; s_film.kind = lnk::VIDEO;
  s_clip.what = "clip"; s_clip.kind = lnk::CLIP;
  server.on("/sense", HTTP_GET, []() { server.send_P(200, "text/html; charset=utf-8", kSensePage); });
  server.on("/api/sense", HTTP_GET, handleGet);
  server.on("/api/sense", HTTP_POST, handlePost);
  server.on("/api/sense/shot", HTTP_GET, handleShot);
}
#endif
