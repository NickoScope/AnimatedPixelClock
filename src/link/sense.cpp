// The camera and the microphone of the Sense. See sense.h.
#include "sense.h"
#include "room_radar.h"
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
#include "../sound/sound.h"
#include "../util/psram_json.h"
#include "../web/web.h"
#include "link.h"
#include "sense_page.h"
#include "faces_db.h"
#include "lights.h"
#include "../night/night_clock.h"
#include "../agent/errands.h"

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
struct { bool on = false; lnk::Shot s; uint8_t *p = nullptr; uint32_t at = 0, askMs = 0, startMs = 0, gotMs = 0; } rx;
uint8_t *s_live = nullptr, *s_rgb = nullptr;
uint16_t *s_pic = nullptr;
uint32_t s_picMs = 0, s_pics = 0, s_lost = 0;

// ---- a photo or a recording: asked for by a person, kept until the next one
enum Step : uint8_t { NONE, ASKED, COMING, READY, FAILED };
struct Taken { const char *what; uint8_t kind, step = NONE, id = 0; uint16_t arg = 0; bool flash = false; uint8_t *p = nullptr; uint32_t n = 0, askMs = 0, sinceMs = 0; char name[40] = ""; };
Taken s_photo, s_rec, s_film, s_faces, s_clip;           // the clip comes after the film, with its id: the same in small
uint8_t  s_id = 0;
uint32_t s_flashMs = 0;
Taken *takenOf(uint8_t kind) {
  switch (kind) {
  case lnk::PHOTO: return &s_photo;
  case lnk::RECORDING: return &s_rec;
  case lnk::VIDEO: return &s_film;
  case lnk::CLIP: return &s_clip;
  case lnk::FACES: return &s_faces;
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

// The watch's own settings (/sense): how easily it says "somebody moves", whether that is heard, whether it is photographed.
// Seven bytes; a shorter file of an older build is read as it is, the rest stays as it is here.
//   sens      1..10, 5 is the 3% of the view it always was; 10 takes 0.4%, 1 wants 10%
//   beep      a quiet neutral note at a new movement, on any screen; silent at night
//   guard     a warning at any movement, on any screen and at night, again every 10 s while it lasts
//   ...Vol    0..100, under the panel's own volume
//   shot      a photograph while something moves, `every` seconds apart (5..120), onto the card: /Room-Motion. It leaves the panel nowhere.
struct Move { uint8_t sens = 5, beep = 0, beepVol = 40, guard = 0, guardVol = 80, shot = 0, every = 10; };
const char *kMoveDir = "/Room-Motion/";
bool s_shotWant = false, s_shotOurs = false, s_shotSave = false;      // a movement asks; the photo on its way is that one; it has come
uint32_t s_shotMs = 0, s_shots = 0;
const char *s_shotWhy = "";
const char *kMove = "/agent/sensemove";
const float kMovePct[10] = {10, 8, 6, 4.5f, 3, 2.2f, 1.6f, 1.1f, 0.7f, 0.4f};
Move s_mv;
bool s_mvRead = false;
bool moveOk(const Move &m) { return m.sens >= 1 && m.sens <= 10 && m.beep <= 1 && m.beepVol <= 100 && m.guard <= 1 && m.guardVol <= 100 && m.shot <= 1 && m.every >= 5 && m.every <= 120; }
const Move &mv() {
  if (!s_mvRead) {
    s_mvRead = true;
    File f = LittleFS.exists(kMove) ? LittleFS.open(kMove, "r") : File();
    Move m;
    if (f && f.read((uint8_t *)&m, sizeof m) >= 5 && moveOk(m)) s_mv = m;
  }
  return s_mv;
}
bool mvSet(const Move &m) {
  File f = LittleFS.open(kMove, "w");
  if (!f || f.write((const uint8_t *)&m, sizeof m) != sizeof m) return false;
  s_mv = m; s_mvRead = true;
  return true;
}
// fresh: the first movement after ten quiet seconds.
void moveHeard(uint32_t now, bool fresh) {
  static uint32_t at = 0;
  const Move &m = mv();
  char notes[48];
  String why;
  if (m.guard) {
    if (!m.guardVol || (!fresh && now - at < 10000)) return;
    at = now;
    snprintf(notes, sizeof notes, "t160 @81 o5 l16 v%d [a r a r]3", max(1, m.guardVol * 127 / 100));
    soundSignal(notes, SOUND_OWNER, why);              // the owner switched the guard on himself: heard at night too
  } else if (m.beep && m.beepVol && fresh) {
    snprintf(notes, sizeof notes, "t140 @13 o6 l16 v%d e", max(1, m.beepVol * 127 / 100));
    soundSignal(notes, SOUND_TIMER, why);
  }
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
  rx.s = s; rx.at = 0; rx.startMs = rx.gotMs = millis(); rx.on = true;
  ask();
}

bool unpack(const uint8_t *jpeg, size_t n) {
  if (!s_rgb) { s_rgb = (uint8_t *)ps(W * H * 3); s_pic = (uint16_t *)ps(W * H * 2); }
  if (!s_rgb || !s_pic || !photoUnpack(jpeg, n, s_rgb, W, H)) return false;
  for (int i = 0; i < W * H; i++) s_pic[i] = (uint16_t)((s_rgb[i * 3] & 0xF8) << 8 | (s_rgb[i * 3 + 1] & 0xFC) << 3 | s_rgb[i * 3 + 2] >> 3);
  return true;
}

// ---- whose faces
FacesDb  s_db;
bool     s_dbIn = false;
uint32_t s_dbMs = 0;
struct Seen { lnk::Face f; char name[44]; float like; };
Seen    *s_seen = nullptr;                      // of the last photo, from left to right; PSRAM
int      s_seenN = 0;
const char *kFacesFile = "/agent/faces.bin";
enum Learn : uint8_t { L_IDLE, L_SHOOT, L_WAIT, L_DONE, L_FAILED };
struct { uint8_t step = L_IDLE, got = 0, shots = 0; uint32_t ms = 0; char name[44] = ""; const char *why = ""; } s_learn;

bool facesReady() {
  static FaceRecord *mem = nullptr;
  if (!mem) { mem = (FaceRecord *)ps(kFaceMost * sizeof(FaceRecord)); s_seen = (Seen *)ps(lnk::kFacesMost * sizeof(Seen)); s_db.begin(mem); }
  return mem && s_seen;
}
void facesLoop() {                               // the base is read when the card is there
  if (s_dbIn == sdCardIn() || (s_dbMs && millis() - s_dbMs < 5000) || !facesReady()) return;
  s_dbMs = lnk::moment(millis());
  if (!(s_dbIn = sdCardIn())) return;
  size_t n = 0;
  char *p = sdFileRead(kFacesFile, kFaceMost * sizeof(FaceRecord), n);
  s_db.load((const uint8_t *)p, n);
  heap_caps_free(p);
  dbgLogf("[sense] %d prints of faces on the card\n", s_db.count());
}
void facesSeen() {
  s_seenN = 0;
  lnk::FacesHead h;
  if (!facesReady() || s_faces.n < sizeof h) return;
  memcpy(&h, s_faces.p, sizeof h);
  if (memcmp(h.magic, "FAC1", 4) || h.dim != lnk::kFaceDim || h.n > lnk::kFacesMost || s_faces.n < sizeof h + h.n * sizeof(lnk::Face)) return;
  for (int i = 0; i < h.n; i++) {
    Seen x;
    memcpy(&x.f, s_faces.p + sizeof h + i * sizeof(lnk::Face), sizeof x.f);
    const FaceMatch m = s_db.who(x.f.print);
    x.like = m.like;
    snprintf(x.name, sizeof x.name, "%s", m.name && m.like >= kFaceLike ? m.name : "");
    int at = s_seenN++;
    for (; at > 0 && s_seen[at - 1].f.box[0] > x.f.box[0]; at--) s_seen[at] = s_seen[at - 1];
    s_seen[at] = x;
    // The names are personal: the log has only how sure it was.
    dbgLogf("[sense] a face %d%% of the width, score %u, nearest %.2f%s\n", (x.f.box[2] - x.f.box[0]) / 10, x.f.score, m.like, m.like >= kFaceSure ? ", known" : m.like >= kFaceLike ? ", perhaps" : "");
  }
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
    if (t.kind == lnk::PHOTO && s_shotOurs) { s_shotOurs = false; s_shotSave = true; }      // a movement's own: no signal, senseLoop() keeps it
    else if (t.kind == lnk::PHOTO && s_learn.step != L_WAIT) senseSignal(SIGNAL_PHOTO);
    rx.p = nullptr;
    struct tm now;
    char when[24];
    if (getLocalTime(&now, 0)) strftime(when, sizeof when, "%Y-%m-%d_%H%M%S", &now);
    else snprintf(when, sizeof when, "%lu", (unsigned long)millis());
    snprintf(t.name, sizeof t.name, "%s.%s", when, t.kind == lnk::PHOTO ? "jpg" : t.kind == lnk::VIDEO ? "mov" : t.kind == lnk::CLIP ? "scl" : t.kind == lnk::FACES ? "fac" : "wav");
    dbgLogf("[sense] %s: %u B in %u ms\n", t.what, (unsigned)t.n, (unsigned)(millis() - rx.startMs));
  }
  const bool faces = rx.s.kind == lnk::FACES;
  rx.on = false;
  rx.p = nullptr;
  if (faces) facesSeen();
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
  if (kind == lnk::FACES) t.id = --s_id;                         // its photo's
  if (kind == lnk::CLIP) { t.id = --s_id; s_playMs = 0; }        // its film's
  if (flash) s_flashMs = lnk::moment(millis());
}

void see(Taken &t, const char *part, uint32_t patience) {
  const uint32_t now = millis();
  if (t.step == ASKED) {
    if (!linkPart(part)) return fail(t, "the Sense is not there");
    if (now - t.sinceMs > patience) return fail(t, "nothing came");
    if (t.kind == lnk::FACES) { if (s_photo.step == FAILED) fail(t, "no photo"); return; }
    if (t.kind == lnk::CLIP) { if (s_film.step == FAILED) fail(t, "no film"); return; }
    if (t.flash && now - t.sinceMs < 150) return;                   // the screen is white first
    if (!t.askMs || now - t.askMs > 1500) { t.askMs = lnk::moment(now); order(part, t.what, t.arg, t.id); }
  } else if (t.step == COMING && (!rx.on || rx.s.kind != t.kind || now - rx.gotMs > 6000 || now - t.sinceMs > 180000)) fail(t, "it broke off");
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

void photoStart(uint16_t size, bool flash) {
  want(s_photo, "photo", lnk::PHOTO, (uint16_t)(((cfg() & 4) ? 1 : 0) | size << 1), flash);
  want(s_faces, "faces", lnk::FACES, 0, false);
}
bool photoBusy() { return s_photo.step == ASKED || s_photo.step == COMING; }

// ---- learning a face: three photos in a row, a print of the biggest face in each
void learnEnd(bool ok, const char *why) { senseSignal(ok ? SIGNAL_FACE : SIGNAL_ERROR); s_learn.step = ok ? L_DONE : L_FAILED; s_learn.why = why; s_learn.ms = millis(); }
void learnLoop() {
  const uint32_t now = millis();
  if (s_learn.step == L_SHOOT) {
    if (photoBusy() || filmBusy()) { if (now - s_learn.ms > 20000) learnEnd(false, "камера занята"); return; }
    if (!linkPart("camera")) return learnEnd(false, "камера не на связи");
    photoStart(1, false);
    s_learn.shots++;
    s_learn.step = L_WAIT;
    s_learn.ms = now;
  } else if (s_learn.step == L_WAIT && (s_faces.step == READY || s_faces.step == FAILED)) {
    int best = -1;
    for (int i = 0; s_faces.step == READY && i < s_seenN; i++)
      if (best < 0 || s_seen[i].f.box[2] - s_seen[i].f.box[0] > s_seen[best].f.box[2] - s_seen[best].f.box[0]) best = i;
    // A small face is a poor print, and every later answer would lean on it.
    if (best >= 0 && s_seen[best].f.box[2] - s_seen[best].f.box[0] >= 70) {
      const FaceMatch other = s_db.who(s_seen[best].f.print);       // one face, one name: else either could be answered
      if (other.name && other.like >= kFaceSure && strcmp(other.name, s_learn.name)) {
        static char why[220];
        snprintf(why, sizeof why, "это лицо уже записано под именем %s: сначала его нужно забыть", other.name);
        if (s_learn.got) s_dbIn = false;                            // nothing of this went to the card: read it again
        return learnEnd(false, why);
      }
      struct tm t;
      const uint32_t day = getLocalTime(&t, 0) ? (uint32_t)((t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday) : 0;
      if (s_db.add(s_learn.name, day, s_seen[best].f.print)) s_learn.got++;
    }
    if (s_learn.got < 3 && s_learn.shots < 6) { s_learn.step = L_SHOOT; s_learn.ms = now; return; }
    if (!s_learn.got) return learnEnd(false, "лица не видно: нужно подойти ближе, больше света и смотреть в камеру");
    const char *e = sdFileReplace(kFacesFile, s_db.data(), s_db.size());
    dbgLogf("[sense] a face was learnt from %d of %d photos, %d prints in all%s%s\n", s_learn.got, s_learn.shots, s_db.count(), e ? ", NOT SAVED: " : "", e ? e : "");
    learnEnd(!e, e ? e : "");
  }
}

// ---- the LED strip
const char *kLightFile = "/sense_light";
lnk::Light s_light = {};
bool     s_lightIn = false;
uint32_t s_lightMs = 0, s_lightSave = 0;        // said last; to be written then, for a slider moves many times

void lightRead() {
  if (s_lightIn) return;
  s_lightIn = true;
  File f = LittleFS.exists(kLightFile) ? LittleFS.open(kLightFile, "r") : File();
  if (f && f.read((uint8_t *)&s_light, sizeof s_light) == sizeof s_light && s_light.effect < lights::EFFECTS && s_light.count >= 1 && s_light.count <= lights::kMost) {
    // Black, of an older page; or the first "warm white", which the strip shows pink (2026-12-26).
    if (max(s_light.r, max(s_light.g, s_light.b)) < 8 || (s_light.r == 255 && s_light.g == 170 && s_light.b == 90)) { s_light.r = 255; s_light.g = 200; s_light.b = 127; }
    return;
  }
  s_light = {lights::OFF, 255, 200, 127, 60, 80, 255, 35, 50, 15, 0};       // warm, and blue beside it
}
// ---- effects of the owner's own
const char *kOwnDir = "/lights", *kOwnNow = "/sense_own";
const int kOwnMost = 24;
String s_ownName, s_ownCode;
bool   s_ownHears = false, s_ownSees = false, s_micFor = false, s_musicFor = false;      // what the strip shows now listens: to the microphone, or to what the panel plays
lightcode::Program *program() {                 // PSRAM, 4 KB; for loop()
  static lightcode::Program *p = nullptr;
  if (!p) { void *m = ps(sizeof(lightcode::Program)); if (m) p = new (m) lightcode::Program(); }
  return p;
}
String ownFile(const String &name) { return String(kOwnDir) + "/" + name + ".fx"; }
String ownClean(const char *name) {
  String n = name ? name : "";
  n.trim();
  for (size_t i = 0; i < n.length(); i++) if ((uint8_t)n[i] < 0x20 || strchr("/\\\"'<>&:*?|.", n[i])) n[i] = ' ';
  n.trim();
  return n.length() >= 2 && n.length() <= 44 ? n : String();
}
// The name as it is kept, whatever the capitals of the one asked for; Russian ones too. "": none is like it.
String ownFold(String s) {
  s.toLowerCase();
  for (size_t i = 0; i + 1 < s.length(); i++) {
    const uint8_t a = s[i], b = s[i + 1];
    if (a == 0xD0 && b >= 0x90 && b <= 0x9F) s[i + 1] = b + 0x20;
    else if (a == 0xD0 && b >= 0xA0 && b <= 0xAF) { s[i] = 0xD1; s[i + 1] = b - 0x20; }
    else if (a == 0xD0 && b == 0x81) { s[i + 1] = 0xB5; }
    else if (a == 0xD1 && b == 0x91) { s[i] = 0xD0; s[i + 1] = 0xB5; }
    if (a >= 0xC0) i++;
  }
  return s;
}
String ownFind(const char *name) {
  const String want = ownClean(name);
  if (!want.length() || LittleFS.exists(ownFile(want))) return want;
  String names;
  senseLightNames(names);
  for (int at = 0, e; (e = names.indexOf('\n', at)) >= 0; at = e + 1) if (ownFold(names.substring(at, e)) == ownFold(want)) return names.substring(at, e);
  return want;
}
bool ownLoad(const String &name) {
  File f = name.length() && LittleFS.exists(ownFile(name)) ? LittleFS.open(ownFile(name), "r") : File();
  if (!f) return false;
  const String code = f.readString();
  lightcode::Program *p = program();
  if (!p || !p->compile(code.c_str())) return false;
  s_ownName = name; s_ownCode = code; s_ownHears = p->hears(); s_ownSees = p->sees();
  return true;
}
void ownSay(const String &code) {               // the text in pieces, before the LIGHT that starts it
  const uint16_t sum = lnk::crc16((const uint8_t *)code.c_str(), code.length());
  lnk::LightCode c;
  const size_t piece = sizeof c.text, all = code.length();
  c.sum = sum; c.parts = (uint8_t)((all + piece - 1) / piece);
  for (c.part = 0; c.part < c.parts; c.part++) {
    const size_t at = c.part * piece, n = min(piece, all - at);
    memcpy(c.text, code.c_str() + at, n);
    linkSay(lnk::LIGHT_CODE, &c, sizeof c - piece + n);
  }
}

// ---- light over the owner's own
struct Over { bool on = false, hears = false, sees = false; lnk::Light l = {}; String code; uint32_t until = 0; };
Over s_event, s_while, s_glow;
LightMood s_mood = MOOD_NONE;
uint32_t s_moodMs = 0;
bool s_moodOff = false;                          // the light itself was asked for: this answer does not paint over it
int  s_auto = -1;
int  s_follow = -1, s_gain = 100;                // with the panel's brightness: 0 by hand, 1 with it; the correction, percent
const char *kFollowFile = "/sense_follow";
const char *kAutoFile = "/sense_auto";

// The clock one sleeps beside is on: no light in the case, whatever asked for it.
bool nightHere() {
#if defined(NIGHT_CLOCK_ENABLED)
  return nightHolds() && !errandsRinging();      // but an alarm is there to be seen
#else
  return false;
#endif
}
// What the strip is to show at this moment; code: of the owner's language, if that is it.
lnk::Light lightNow(const String *&code, bool &hears, bool &sees) {
  const uint32_t now = millis();
  for (Over *o : {&s_event, &s_while}) if (o->on && (int32_t)(now - o->until) > 0) o->on = false;
  lnk::Light l = s_light;
  const Over *o = nullptr;
  code = &s_ownCode; hears = s_ownHears; sees = s_ownSees;
  const int autos = senseAuto(), night = nightHere() ? 0 : autos & AUTO_NIGHT ? displayNightPercent() : 100;
  if (s_event.on) o = &s_event;
  else if (s_while.on) o = &s_while;
  else if (s_mood == MOOD_THINK && (autos & AUTO_THINK)) { l.effect = lights::THINK; l.speed = 50; }
  else if (s_mood == MOOD_ANSWER && (autos & AUTO_ANSWER) && !s_moodOff && now - s_moodMs < 120000) { if (s_glow.on) o = &s_glow; else l.effect = lights::SCREEN; }
  if (o) {
    const uint8_t count = l.count, order = l.order;
    l = o->l; l.count = count; l.order = order;
    code = &o->code; hears = o->hears; sees = o->sees;
  }
  if (l.effect != lights::OWN) { hears = lights::hears(l.effect); sees = l.effect == lights::SCREEN; }
  // With the panel: its brightness of this moment has the schedule and the night in it already, so they are not counted twice.
  if (senseFollow()) {
    const int panel = displayBrightPercent();
    if (!night || !panel) l.effect = lights::OFF;
    else l.bright = constrain(panel * s_gain / 100, 1, 100);
  }
  else if (!night) l.effect = lights::OFF;
  else if (night < 100) l.bright = max(3, l.bright * night / 100);
  return l;
}
// The colours of whatever is on the screen, a column each.
void envSay(bool sees) {
  lnk::LightEnv e = {255, 127, 0xFFFF, 0, {}};
  float v, h;
  struct tm t;
  if (linkValue("i2c", "air", v, 60000)) e.air = (uint8_t)constrain(v, 0.0f, 100.0f);
  if (linkRoom(v, h)) e.temp = (int8_t)constrain(v, -40.0f, 100.0f);
  if (getLocalTime(&t, 0)) e.minute = (uint16_t)(t.tm_hour * 60 + t.tm_min);
  if (sees) displayColumns(e.rgb, e.n = 24);
  linkSay(lnk::LIGHT_ENV, &e, 5 + e.n * 3);
}
bool wishInto(lnk::Light &l, const LightWish &w);
void signalLight(uint32_t rgb, uint32_t ms) {
  s_event.on = true; s_event.code = ""; s_event.until = millis() + ms;
  s_event.l = {lights::BREATHE, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, 0, 0, 0, (uint8_t)max<int>(s_light.bright, 40), 100, 15, 0};
}
void lightLoop();
}  // namespace
void senseMusic(const uint8_t *bands) { if (s_musicFor && linkPart("leds")) linkSay(lnk::LIGHT_MUSIC, bands, 32); }
namespace {
void lightLoop() {
  lightRead();
  static bool first = true;
  if (first) {
    first = false;
    File f = LittleFS.exists(kOwnNow) ? LittleFS.open(kOwnNow, "r") : File();
    if (!ownLoad(f ? f.readString() : String()) && s_light.effect == lights::OWN) s_light.effect = lights::OFF;
  }
  const uint32_t now = millis();
  static lnk::Light sent = {};
  static uint32_t envMs = 0;
  if (!linkPart("leds")) s_lightMs = 0;
  else {
    const String *code;
    bool sees;
    bool hears;
    lnk::Light l = lightNow(code, hears, sees);
    const bool byMic = audioMicChosen();
    if (!byMic) l.order |= lnk::kNoMic;
    s_micFor = hears && byMic; s_musicFor = hears && !byMic;
#if defined(SOUND_ENABLED)
    if (s_musicFor) { SoundLevels keepOn; soundLevels(keepOn); }        // asking keeps the analysis on: audioOwnFrame, then senseMusic
#endif
    if (!s_lightMs || now - s_lightMs > 5000 || memcmp(&l, &sent, sizeof l)) {
      if (l.effect == lights::OWN) ownSay(*code);
      if (l.effect != sent.effect) envMs = 0;
      sent = l;
      s_lightMs = lnk::moment(now);
      linkSay(lnk::LIGHT, &l, sizeof l);
    }
    if ((l.effect == lights::OWN || l.effect == lights::SCREEN || l.effect == lights::AIR) && (!envMs || now - envMs > (sees ? 80u : 3000u))) { envMs = lnk::moment(now); envSay(sees); }
  }
  if (s_lightSave && (int32_t)(now - s_lightSave) > 0) {
    s_lightSave = 0;
    File f = LittleFS.open(kLightFile, "w");
    if (!f || f.write((const uint8_t *)&s_light, sizeof s_light) != sizeof s_light) dbgLogf("[sense] the strip's settings were not written\n");
  }
}
void lightJson(JsonObject o) {
  lightRead();
  char c[8];
  o["effect"] = lights::name(s_light.effect);
  o["own"] = s_ownName;
  o["auto"] = senseAuto();
  o["follow"] = senseFollow() > 0; o["gain"] = senseFollowGain(); o["panel"] = displayBrightPercent(); o["now"] = senseLightNow();
  String names; senseLightNames(names);
  JsonArray l = o["mine"].to<JsonArray>();
  for (int at = 0, e; (e = names.indexOf('\n', at)) >= 0; at = e + 1) l.add(names.substring(at, e));
  snprintf(c, sizeof c, "#%02X%02X%02X", s_light.r, s_light.g, s_light.b); o["color"] = String(c);
  snprintf(c, sizeof c, "#%02X%02X%02X", s_light.r2, s_light.g2, s_light.b2); o["color2"] = String(c);
  o["bright"] = s_light.bright; o["speed"] = s_light.speed; o["count"] = s_light.count; o["order"] = s_light.order & 1 ? "RGB" : "GRB"; o["flip"] = (s_light.order & 2) != 0;
}

// The colours, the pace and the kind that were asked for, into what is there.
bool wishInto(lnk::Light &l, const LightWish &w) {
  // A colour here has no brightness of its own, that is `bright`: a picker's dark blue is blue, and black is no colour.
  auto pure = [](int rgb, uint8_t &r, uint8_t &g, uint8_t &b) {
    const int c[] = {rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255}, most = max(c[0], max(c[1], c[2]));
    if (rgb < 0 || most < 8) return;
    r = c[0] * 255 / most; g = c[1] * 255 / most; b = c[2] * 255 / most;
  };
  pure(w.rgb, l.r, l.g, l.b);
  pure(w.rgb2, l.r2, l.g2, l.b2);
  if (w.bright >= 0) l.bright = constrain(w.bright, 1, 100);
  if (w.speed >= 0) l.speed = constrain(w.speed, 1, 100);
  if (w.count > 0) l.count = constrain(w.count, 1, lights::kMost);
  if (w.order >= 0) l.order = (l.order & 2) | (w.order ? 1 : 0);
  if (w.flip >= 0) l.order = (l.order & 1) | (w.flip ? 2 : 0);
  // The rainbow and the fire have colours of their own: asked for another, the strip goes to that one.
  if (w.effect >= 0) l.effect = w.effect;
  else if (w.rgb >= 0 && (l.effect == lights::OFF || l.effect == lights::RAINBOW || l.effect == lights::FIRE || l.effect > lights::MUSIC)) l.effect = lights::SOLID;
  else if (w.bright >= 0 && l.effect == lights::OFF) l.effect = lights::SOLID;
  return true;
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
  if (senseWatching()) o["movedAgoS"] = senseMovedS();
  { const Move &m = mv(); JsonObject j = o["move"].to<JsonObject>();
    j["sens"] = m.sens; j["pct"] = kMovePct[m.sens - 1]; j["beep"] = m.beep != 0; j["beepVol"] = m.beepVol; j["guard"] = m.guard != 0; j["guardVol"] = m.guardVol; j["shot"] = m.shot != 0; j["every"] = m.every; j["shots"] = s_shots; if (s_shotWhy[0]) j["shotWhy"] = s_shotWhy; }
  const RoomSeen r = roomRadar();
  if (r.there) { o["seenAgoS"] = r.agoS; o["seenM"] = r.m; }
  o["pictures"] = s_pics;
  o["lost"] = s_lost;
  lightJson(o["light"].to<JsonObject>());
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
  if (in["move"].is<JsonObject>()) {
    JsonObjectConst j = in["move"];
    Move m = mv();
    if (j["sens"].is<int>()) m.sens = (uint8_t)constrain(j["sens"].as<int>(), 1, 10);
    if (j["beep"].is<bool>()) m.beep = j["beep"].as<bool>();
    if (j["beepVol"].is<int>()) m.beepVol = (uint8_t)constrain(j["beepVol"].as<int>(), 0, 100);
    if (j["guard"].is<bool>()) m.guard = j["guard"].as<bool>();
    if (j["guardVol"].is<int>()) m.guardVol = (uint8_t)constrain(j["guardVol"].as<int>(), 0, 100);
    if (j["shot"].is<bool>()) m.shot = j["shot"].as<bool>();
    if (j["every"].is<int>()) m.every = (uint8_t)constrain(j["every"].as<int>(), 5, 120);
    if (memcmp(&m, &mv(), sizeof m) && !mvSet(m)) return refuse(500, "настройка не записалась");
    if (j["try"].is<const char *>()) {              // hear it now, as it would sound
      const bool g = !strcmp(j["try"].as<const char *>(), "guard");
      char notes[48]; String why;
      snprintf(notes, sizeof notes, g ? "t160 @81 o5 l16 v%d [a r a r]3" : "t140 @13 o6 l16 v%d e", max(1, (g ? m.guardVol : m.beepVol) * 127 / 100));
      if (!soundSignal(notes, SOUND_OWNER, why)) return refuse(409, why.c_str());
    }
  }
  if (in["light"].is<JsonObject>()) {
    JsonObjectConst l = in["light"];
    LightWish w;
    if (l["effect"].is<const char *>() && (w.effect = lights::byName(l["effect"])) < 0) return refuse(400, "такого эффекта нет");
    if (l["color"].is<const char *>()) w.rgb = senseColor(l["color"]);
    if (l["color2"].is<const char *>()) w.rgb2 = senseColor(l["color2"]);
    w.bright = l["bright"] | -1; w.speed = l["speed"] | -1; w.count = l["count"] | -1;
    if (l["order"].is<const char *>()) w.order = l["order"] == "RGB";
    if (l["flip"].is<bool>()) w.flip = l["flip"].as<bool>();
    String said;
    if (l["auto"].is<int>()) senseAuto(l["auto"]);
    else if (l["follow"].is<bool>() || l["gain"].is<int>()) {
      const int gain = l["gain"] | senseFollowGain();
      if (gain < 10 || gain > 300) return refuse(400, "поправка от 10 до 300 процентов");
      const bool on = l["follow"].is<bool>() ? l["follow"].as<bool>() : senseFollow() > 0;
      senseFollow(gain); if (!on) senseFollow(0);
    }
    else if (l["play"].is<const char *>()) { if (!senseLightPlay(l["play"], said)) return refuse(404, said.c_str()); }
    else if (l["drop"].is<const char *>()) { if (!senseLightForget(l["drop"])) return refuse(404, "такого эффекта нет"); }
    else if (!senseLight(w, said)) return refuse(409, said.c_str());
  }
  if (in["photo"] | false) {
    if (!linkPart("camera")) return refuse(503, "камера не на связи");
    if (s_photo.step == ASKED || s_photo.step == COMING) return refuse(409, "снимок уже делается");
    photoStart(0, in["flash"] | false);
  }
  if (in["stand"] | false) order("camera", "stand");      // its task stands still on purpose: does the watch see it (cam_watch.h)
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
  if (in["face"].is<const char *>()) {
    const char *why = "";
    if (!senseLearn(in["face"], why)) return refuse(409, why);
  }
  if (in["forgetFace"].is<const char *>()) {
    const int k = senseForgetFace(in["forgetFace"]);
    if (k <= 0) return refuse(k ? 503 : 404, k ? "карта отказала" : "такого имени нет");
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
  if (in["faces"] | false) {                      // the names, for the PIN only
    d["card"] = s_dbIn;
    static const char *const kLearn[] = {"", "work", "work", "done", "failed"};
    d["learn"] = kLearn[s_learn.step]; d["got"] = s_learn.got; d["shots"] = s_learn.shots; d["why"] = s_learn.why; d["who"] = s_learn.name;
    JsonObject o = d["names"].to<JsonObject>();
    for (int i = 0; i < s_db.count(); i++) { const char *n = s_db.at(i).name; o[n] = (o[n] | 0) + 1; }
    if (s_faces.step == READY) { String w; senseFacesWords(w); d["last"] = w; }
  }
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
    rx.gotMs = millis();
    ask();                                        // the next one; at the end, the thanks
    if (rx.at >= rx.s.size) whole();
  }
}

// Somebody moves: over 3% of the view (the sensitivity of /sense moves that) changed in two looks of four seconds, so that one flicker is nobody. The Sense counts, twice
// a second, and says it once; no picture leaves it. In the dark the camera sees nobody.
bool s_watched = false, s_moved = false;
uint32_t s_movedMs = 0;
void roomLook(uint32_t now) {
  static uint32_t at = 0, firstMs = 0;
  static bool first = false;
  if (now - at < 1000) return;
  at = now;
  float m;
  s_watched = (cfg() & 2) && linkPart("camera");
  if (!s_watched) { s_moved = first = false; return; }
  if (!linkValue("camera", "motion", m, 999) || m <= kMovePct[mv().sens - 1]) return;      // younger than a turn: none is counted twice
  if (mv().shot) s_shotWant = true;          // the first look already: who walks across is gone before a second one; senseLoop() keeps them `every` seconds apart
  if (first && now - firstMs <= 4000) {
    const bool fresh = !s_moved || now - s_movedMs > 10000;
    s_moved = true; s_movedMs = now;
    moveHeard(now, fresh);
  }
  first = true; firstMs = now;
}
bool senseWatching() { return s_watched; }
bool senseGuard() { return mv().guard && s_watched; }
long senseMovedS() { return s_moved ? (long)((millis() - s_movedMs) / 1000) : -1; }

void senseLoop() {
  const uint32_t now = millis();
  roomLook(now);
  roomRadarLoop(now);
  const bool cam = linkPart("camera"), mic = linkPart("sound");
  if (cam) keep(s_cam, "camera", s_page && !s_playMs ? "live" : (cfg() & 2) ? "watch" : "off", (cfg() & 4) ? 1 : 0);
  else s_cam = Said();
  const bool forMic = audioRemote(mic);
  if (mic) keep(s_mic, "sound", (s_viz && forMic) || (s_micFor && linkPart("leds")) || (s_hearFor && now - s_hearMs < s_hearFor) ? "listen" : "off");
  else s_mic = Said();
  if (rx.on) {
    if (rx.s.kind == lnk::LIVE && (!cam || now - rx.startMs > 3000)) { stopRx(); s_lost++; }
    else if (now - rx.askMs > 200) ask();             // lost: again; patience counts from the last piece that came (see())
  }
  see(s_photo, "camera", 15000);
  see(s_rec, "sound", (s_rec.arg & 0xFF) * 1000u + 10000);
  see(s_film, "camera", (s_film.arg >> 1) * 1000u + 15000);
  see(s_clip, "camera", 300000);
  see(s_faces, "camera", 25000);
  facesLoop();
  learnLoop();
  lightLoop();
  // A movement's photograph: asked when the camera is free and `every` seconds after the one before; kept when it has come.
  if (s_shotWant) {
    s_shotWant = false;
    if (cam && !photoBusy() && !filmBusy() && s_learn.step != L_SHOOT && s_learn.step != L_WAIT && (!s_shotMs || now - s_shotMs >= mv().every * 1000u)) {
      s_shotMs = now ? now : 1;
      s_shotOurs = true;
      // Size 2 (the Sense from 0.14): the picture its watch kept, the one that moved most in the last seconds. A photo taken now
      // comes three to five seconds after the movement began, and who walked across the view is out of it.
      want(s_photo, "photo", lnk::PHOTO, (uint16_t)(((cfg() & 4) ? 1 : 0) | (linkSenseFrom(0, 14) ? 2 : 1) << 1), false);
    }
  }
  if (s_shotOurs && s_photo.step == FAILED) s_shotOurs = false;
  if (s_shotSave) {
    s_shotSave = false;
    if (s_photo.step == READY) {
      const char *e = sdFileWrite((String(kMoveDir) + s_photo.name).c_str(), s_photo.p, s_photo.n);
      s_shotWhy = e ? e : "";
      if (!e) s_shots++;
      dbgLogf("[sense] movement's photo %s: %s\n", s_photo.name, e ? e : "kept");
    }
  }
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

bool senseSay(int most, const char *&why) {
  if (!linkPart("sound")) { why = "микрофон не на связи"; return false; }
  if (s_rec.step == ASKED || s_rec.step == COMING) { why = "запись уже идёт"; return false; }
  if (filmBusy()) { why = "сейчас пишется видео"; return false; }
  want(s_rec, "rec", lnk::RECORDING, (uint16_t)(constrain(most, 2, 20) | 0x100), false);
  return true;
}
int  senseSayStep() { const uint8_t s = s_rec.step; return s == READY ? 1 : s == ASKED || s == COMING ? 0 : -1; }
bool senseSayTake(uint8_t *&p, uint32_t &n) {
  if (s_rec.step != READY || !s_rec.p) return false;
  p = s_rec.p; n = s_rec.n;
  s_rec.p = nullptr; s_rec.n = 0; s_rec.step = 0;      // a question is not a recording to keep
  return true;
}
bool sensePhoto(bool flash, const char *&why) {
  if (!linkPart("camera")) { why = "камера не на связи"; return false; }
  if (s_photo.step == ASKED || s_photo.step == COMING) { why = "снимок уже делается"; return false; }
  if (filmBusy()) { why = "камера сейчас пишет видео"; return false; }
  photoStart(1, flash);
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
void senseLightNames(String &out) {
  File d = LittleFS.exists(kOwnDir) ? LittleFS.open(kOwnDir) : File();
  for (File f = d ? d.openNextFile() : File(); f; f = d.openNextFile()) {
    String n = f.name();
    n = n.substring(n.lastIndexOf('/') + 1);
    if (n.endsWith(".fx")) out += n.substring(0, n.length() - 3) + "\n";
  }
}
bool ownStart(const String &name, String &said) {
  if (!ownLoad(name)) { said = "эффекта с таким именем нет"; return false; }
  File f = LittleFS.open(kOwnNow, "w");
  if (f) f.print(name);
  s_lightMs = 0;
  LightWish w;
  w.effect = lights::OWN;
  return senseLight(w, said);
}
bool senseLightPlay(const char *name, String &said) {
  if (!linkPart("leds")) { said = "модуль Sense с лентой не на связи"; return false; }
  return ownStart(ownFind(name), said);
}
bool senseLightForget(const char *name) {
  const String n = ownFind(name);
  if (!n.length() || !LittleFS.remove(ownFile(n))) return false;
  if (n == s_ownName) { s_ownName = s_ownCode = ""; LittleFS.remove(kOwnNow); if (s_light.effect == lights::OWN) { LightWish w; w.effect = lights::OFF; String s; senseLight(w, s); } }
  return true;
}
bool senseLightMake(const char *name, const char *code, String &said) {
  if (!linkPart("leds")) { said = "модуль Sense с лентой не на связи"; return false; }
  lightRead();
  const String n = ownFind(name);                // the same name in other letters is the same effect
  if (!n.length()) { said = "нужно name: короткое имя по-русски, до 20 букв"; return false; }
  lightcode::Program *p = program();
  if (!p) { said = "нет памяти"; return false; }
  if (!p->compile(code)) { said = String("ошибка: ") + p->error(); return false; }
  // Six seconds of it, in silence and then to made-up music: what it gives is told to whoever wrote it.
  struct Try { lights::Memory m; uint8_t out[lights::kMost * 3], was[lights::kMost * 3]; };
  static Try *room = nullptr;
  if (!room) { void *q = ps(sizeof(Try)); if (q) room = new (q) Try(); }
  if (!room) { said = "нет памяти"; return false; }
  lights::Memory &m = room->m;
  uint8_t *out = room->out, *was = room->was;
  lnk::Light l = s_light;
  l.effect = lights::OWN; l.bright = 100; l.speed = 50;
  m = lights::Memory();
  float bands[32];
  uint32_t lit[2] = {}, moved[2] = {}, frames = 0;
  for (uint32_t t = 0; t < 6000; t += 40, frames++) {
    const int loud = t >= 3000;
    for (int i = 0; i < 32; i++) bands[i] = i < 6 ? (t % 480 < 120 ? 0.9f : 0.2f) : 0.3f + 0.3f * sinf(t / 300.0f + i);
    lights::frame(m, l, t, loud ? bands : nullptr, out, p);
    for (int i = 0; i < l.count * 3; i++) { lit[loud] += out[i]; moved[loud] += t % 3000 && abs(out[i] - was[i]) > 2; }
    memcpy(was, out, sizeof room->was);
  }
  const bool hears = p->hears();
  if (!lit[0] && !lit[1]) { said = "ошибка: за шесть секунд не зажёгся ни один светодиод"; return false; }
  String names; senseLightNames(names);
  int count = 0;
  for (size_t i = 0; i < names.length(); i++) count += names[i] == '\n';
  if (count >= kOwnMost && !LittleFS.exists(ownFile(n))) { said = String("своих эффектов уже ") + count + ": сначала забудь ненужный (light_forget)"; return false; }
  if (!LittleFS.exists(kOwnDir)) LittleFS.mkdir(kOwnDir);
  File f = LittleFS.open(ownFile(n), "w");
  const size_t want = strlen(code);
  if (!f || f.write((const uint8_t *)code, want) != want) { f.close(); LittleFS.remove(ownFile(n)); said = "не записалось: нет места"; return false; }
  f.close();
  if (!ownStart(n, said)) return false;
  const uint32_t full = frames / 2 * l.count * 3;
  said += String(". Сохранён. Проба: в тишине свет ") + lit[0] * 100 / full / 255 + "%, меняется " + (moved[0] ? "да" : "нет");
  if (hears) said += String("; под музыку свет ") + lit[1] * 100 / full / 255 + "%, меняется " + (moved[1] ? "да" : "нет");
  dbgLogf("[sense] an effect of the owner's own: %u B, %s\n", (unsigned)want, hears ? "to the music" : "no music");
  return true;
}
int senseLightBright() { lightRead(); return s_light.bright; }
int senseAuto(int set) {
  if (s_auto < 0) { File f = LittleFS.exists(kAutoFile) ? LittleFS.open(kAutoFile, "r") : File(); s_auto = f ? f.read() - 'A' : AUTO_ALL; if (s_auto < 0 || s_auto > AUTO_ALL) s_auto = AUTO_ALL; }
  if (set >= 0 && set <= AUTO_ALL && set != s_auto) { s_auto = set; File f = LittleFS.open(kAutoFile, "w"); if (f) f.write((uint8_t)('A' + set)); }
  return s_auto;
}
int senseFollowGain() { senseFollow(); return s_gain; }
int senseFollow(int gain) {
  if (s_follow < 0) {
    uint8_t b[3] = {};
    File f = LittleFS.exists(kFollowFile) ? LittleFS.open(kFollowFile, "r") : File();
    s_follow = 0;
    if (f && f.read(b, 3) == 3 && (b[1] | b[2] << 8) >= 10 && (b[1] | b[2] << 8) <= 300) { s_follow = b[0] == 1; s_gain = b[1] | b[2] << 8; }
  }
  if (gain >= 0) {
    const int on = gain > 0, g = on ? constrain(gain, 10, 300) : s_gain;
    if (on != s_follow || g != s_gain) {
      s_follow = on; s_gain = g;
      const uint8_t b[3] = {(uint8_t)on, (uint8_t)g, (uint8_t)(g >> 8)};
      File f = LittleFS.open(kFollowFile, "w");
      if (!f || f.write(b, 3) != 3) dbgLogf("[sense] the strip's way with the panel was not written\n");
    }
  }
  return s_follow ? s_gain : 0;
}
int senseLightNow() { lightRead(); const String *c; bool h, s; const lnk::Light l = lightNow(c, h, s); return l.effect == lights::OFF ? 0 : l.bright; }
void senseMood(LightMood m) { if (m != s_mood) s_moodMs = millis(); s_mood = m; }
void senseGlowClear() { s_glow.on = s_moodOff = false; }
static bool overOf(Over &o, const LightWish &w, const char *code, String &said) {
  lightRead();
  o.on = false;
  o.l = s_light; o.code = ""; o.hears = o.sees = false;
  if (o.l.effect == lights::OFF || o.l.effect == lights::OWN) o.l.effect = lights::SOLID;
  wishInto(o.l, w);
  if (code && code[0]) {
    lightcode::Program *p = program();
    if (!p || !p->compile(code)) { said = String("ошибка: ") + (p ? p->error() : "нет памяти"); return false; }
    o.l.effect = lights::OWN; o.l.speed = 50; o.code = code; o.hears = p->hears(); o.sees = p->sees();
  }
  return o.on = true;
}
bool senseGlow(const LightWish &w, const char *code, String &said) { said = "свет корпуса к ответу готов"; return overOf(s_glow, w, code, said); }
bool senseLightFor(const LightWish &w, const char *name, int seconds, String &said) {
  if (!linkPart("leds")) { said = "модуль Sense с лентой не на связи"; return false; }
  String code;
  if (name && name[0]) {
    const String n = ownFind(name);
    File f = n.length() && LittleFS.exists(ownFile(n)) ? LittleFS.open(ownFile(n), "r") : File();
    if (!f) { said = "эффекта с таким именем нет"; return false; }
    code = f.readString();
  }
  seconds = constrain(seconds, 1, 3600);
  if (!overOf(s_while, w, code.c_str(), said)) return false;
  s_while.until = millis() + seconds * 1000u;
  said = String("лента: на ") + seconds + " с, потом вернётся прежний свет";
  return true;
}
void senseSignal(LightSignal k) {
  if (!(senseAuto() & AUTO_EVENTS)) return;
  static const uint32_t kRgb[] = {0xFF1000, 0xFFFFFF, 0x20FF40, 0x30A0FF};
  signalLight(kRgb[k], k == SIGNAL_ERROR || k == SIGNAL_FACE ? 4000 : 2000);     // a breath is two seconds
}
int senseColor(const char *h) {
  if (!h) return -1;
  if (*h == '#') h++;
  if (strlen(h) != 6 || strspn(h, "0123456789abcdefABCDEF") != 6) return -1;
  return (int)strtol(h, nullptr, 16);
}
bool senseLight(const LightWish &w, String &said) {
  if (!linkPart("leds")) { said = "модуль Sense с лентой не на связи"; return false; }
  lightRead();
  lnk::Light l = s_light;
  if (w.effect == lights::OWN && !s_ownCode.length()) { said = "своего эффекта ещё нет"; return false; }
  wishInto(l, w);
  s_moodOff = true;
  s_while.on = false;
  if (memcmp(&l, &s_light, sizeof l)) { s_light = l; s_lightMs = 0; s_lightSave = lnk::moment(millis() + 3000); }
  char c[8];
  snprintf(c, sizeof c, "#%02X%02X%02X", l.r, l.g, l.b);
  static const char *const kRu[] = {"выключена", "ровный свет", "дыхание", "радуга", "волна из двух цветов", "комета", "огонь", "мерцание", "под музыку",
                                    "столбик громкости", "столбик от центра", "вспышки на удары", "цветомузыка", "телевизор", "камин", "матрица", "фейерверк", "проверка цветов", "свой эффект", "окружающий свет, по цветам экрана", "туман хрустального шара", "по чистоте воздуха"};
  said = String("лента: ") + kRu[l.effect];
  if (l.effect == lights::OWN) said += " «" + s_ownName + "»";
  if (l.effect != lights::OFF) {
    if (l.effect != lights::RAINBOW && l.effect != lights::FIRE && l.effect <= lights::MUSIC) said += String(", цвет ") + c;
    if (senseFollow()) said += String(", яркость идёт за панелью с поправкой ") + s_gain + "%, сейчас " + senseLightNow() + "%";
    else said += String(", яркость ") + l.bright + "%";
  }
  return true;
}
int senseFacesStep() { const uint8_t s = s_faces.step; return s == READY ? 1 : s == ASKED || s == COMING ? 0 : -1; }
void senseFacesWords(String &out) {
  if (s_faces.step != READY) { out = "Лица на этом снимке Sense не разобрал."; return; }
  if (!s_seenN) { out = "Лиц на снимке Sense не нашёл."; return; }
  out = "Sense нашёл лиц: " + String(s_seenN) + ". Слева направо: ";
  for (int i = 0; i < s_seenN; i++) {
    const Seen &x = s_seen[i];
    if (i) out += "; ";
    if (!x.name[0]) out += "незнакомое лицо";
    else out += String(x.like >= kFaceSure ? "это " : "возможно, это ") + x.name + (x.like >= kFaceSure ? "" : ", уверенности нет");
    const int mid = (x.f.box[0] + x.f.box[2]) / 2;
    out += mid < 333 ? " (слева)" : mid > 667 ? " (справа)" : " (посередине)";
  }
  out += ". Имена завёл сам хозяин панели.";
}
bool senseLearn(const char *name, const char *&why) {
  String n = name ? name : "";
  n.trim();
  for (size_t i = 0; i < n.length(); i++) if ((uint8_t)n[i] < 0x20 || n[i] == '"' || n[i] == '\\' || n[i] == '@') n[i] = ' ';
  if (n.length() < 2 || n.length() >= sizeof s_learn.name) { why = "имя от 2 до 20 букв"; return false; }
  if (!s_dbIn) { why = "нет SD-карты: базу лиц хранить негде"; return false; }
  if (!linkPart("camera")) { why = "камера не на связи"; return false; }
  if (s_learn.step == L_SHOOT || s_learn.step == L_WAIT) { why = "уже запоминаю другое лицо"; return false; }
  strcpy(s_learn.name, n.c_str());
  s_learn.got = s_learn.shots = 0; s_learn.why = "";
  s_learn.step = L_SHOOT; s_learn.ms = millis();
  return true;
}
int senseLearnStep(String &how) {
  if (s_learn.step == L_SHOOT || s_learn.step == L_WAIT) return 0;
  if (s_learn.step == L_DONE) { how = String("лицо запомнено под именем ") + s_learn.name + ", удачных снимков " + s_learn.got; return 1; }
  how = s_learn.why;
  return -1;
}
int senseForgetFace(const char *name) {
  const int k = s_dbIn ? s_db.forget(name) : 0;
  return k && sdFileReplace(kFacesFile, s_db.data(), s_db.size()) ? -1 : k;
}
void senseFaceNames(String &out) {
  for (int i = 0; i < s_db.count(); i++) {
    bool told = false;
    int of = 0;
    for (int j = 0; j < s_db.count(); j++) if (!strcmp(s_db.at(i).name, s_db.at(j).name)) { of++; told |= j < i; }
    if (!told) out += String(out.length() ? ", " : "") + s_db.at(i).name + " (" + of + ")";
  }
}
void senseHear(uint32_t ms) { s_hearMs = millis(); s_hearFor = ms; }

void senseWebBegin() {
  s_photo.what = "photo"; s_photo.kind = lnk::PHOTO;
  s_rec.what = "rec"; s_rec.kind = lnk::RECORDING;
  s_film.what = "film"; s_film.kind = lnk::VIDEO;
  s_clip.what = "clip"; s_clip.kind = lnk::CLIP;
  s_faces.what = "faces"; s_faces.kind = lnk::FACES;
  server.on("/sense", HTTP_GET, []() { webSendPage(kSensePage); });
  server.on("/api/sense", HTTP_GET, handleGet);
  server.on("/api/sense", HTTP_POST, handlePost);
  server.on("/api/sense/shot", HTTP_GET, handleShot);
}
#endif
