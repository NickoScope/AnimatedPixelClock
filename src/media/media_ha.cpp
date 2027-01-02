// Media player: the MQTT side. Topics, ingest, the selection Home Assistant
// follows, commands (volume coalesced), NVS, and what the portal reads.
//
// Everything here runs on the loop task: the bus calls the handler from
// mqttBusLoop(), the page and the web handlers run in loop() too. Nothing is
// shared with another task, so there is no lock and no torn read.

#include "media.h"

#if defined(MEDIAPLAYER_ENABLED)

#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <mutex>
#include <string.h>
#include <time.h>

#include "../sound/sound.h"
#include "../mqtt/mqtt_bus.h"
#include "media_song.h"

namespace media {

// ── memory ──────────────────────────────────────────────────────────────────
// The model is about 8 KB with its spares - a parse lands in a spare and is
// copied over the live one only when it is valid - so it goes to PSRAM, where
// internal SRAM is the scarce heap on this board (src/railboard/railboard.cpp,
// "JSON memory"). The parse's own allocations are capped the same way: past
// the cap deserializeJson() reports NoMemory and the payload is refused. The
// cap is a bound, not a measurement; /api/media reports the peak seen.
static const size_t JSON_CAP = 12288;

class MediaJsonAllocator : public ArduinoJson::Allocator {
 public:
  void *allocate(size_t size) override { return reallocate(nullptr, size); }

  void deallocate(void *ptr) override {
    if (!ptr) return;
    Hdr *h = static_cast<Hdr *>(ptr) - 1;
    used_ -= h->size;
    heap_caps_free(h);
  }

  void *reallocate(void *ptr, size_t size) override {
    Hdr *old = ptr ? static_cast<Hdr *>(ptr) - 1 : nullptr;
    const size_t was = old ? old->size : 0;
    if (used_ - was + size > JSON_CAP) return nullptr;
    Hdr *h = static_cast<Hdr *>(heap_caps_realloc(old, sizeof(Hdr) + size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!h) h = static_cast<Hdr *>(heap_caps_realloc(old, sizeof(Hdr) + size, MALLOC_CAP_8BIT));
    if (!h) return nullptr;
    h->size = size;
    used_   = used_ - was + size;
    if (used_ > peak_) peak_ = used_;
    return h + 1;
  }

  size_t peak() const { return peak_; }

 private:
  union Hdr { size_t size; max_align_t align; };
  size_t used_ = 0;
  size_t peak_ = 0;
};

static MediaJsonAllocator s_alloc;

struct Found {                 // the last answer to a find
  uint32_t id;
  bool     have;
  uint8_t  n;
  char     err[kErrLen];
  struct { char kind[10], name[64], uri[kFavIdLen]; } f[10];
};

struct Model {
  Found      found;
  MixView    mix;              // the playlist made last; n 0 = none
  uint32_t   mixId;            // the question whose answer is a playlist
  uint32_t   mixKeepId;        // the id it is kept under: its own, or of the kept one played again
  bool       mixAgain, mixFresh;   // one of the kept was asked for; Home Assistant had lost it and made it anew
  char       mixName[48];
  char       mixWords[204];
  Sources    src;
  NowPlaying npLoc;            // the panel's own radio, and the lists the page sees
  Players    plAll;
  Favs       fvLoc;
  NowPlaying np, npIn;
  Players    pl, plIn;
  Favs       fv, fvIn;
};
static Model *s_m = nullptr;

// ── topics ──────────────────────────────────────────────────────────────────
static char s_dev[7]      = "";
static char s_root[64]    = "";   // MQTT_BASE/<dev>/media/ - also the handler's prefix, so it lives forever
static char s_sub[64]     = "";
static char s_tCmd[72]    = "";
static char s_tSelect[72] = "";
static bool s_topics      = false;
static bool s_handler     = false;
static bool s_subscribed  = false;

// ── state ───────────────────────────────────────────────────────────────────
static const char *const NVS_NS     = "media";
static const char *const NVS_PLAYER = "player";
static const uint32_t    SETTLE_MS  = 2500;    // as src/panel: a burst of changes is one write

static char     s_sel[kPlayerIdLen]      = "";
static char     s_selSaved[kPlayerIdLen] = "";
static uint32_t s_selDirtyAt = 0;
static bool     s_selToSend  = false;
static uint32_t s_seenConnects = 0;   // mqttBusConnects() when the selection last went out on a connect

static bool     s_bridgeHave   = false;
static bool     s_bridgeOnline = false;
static uint32_t s_rxMs         = 0;
static uint32_t s_trackKey     = 0;
static bool     s_trackKnown   = false;
static uint32_t s_newTrackMs   = 0;
static uint16_t s_refused      = 0;
static char     s_refusal[40]  = "";
static size_t   s_jsonPeak     = 0;

static uint32_t s_cmdSent = 0, s_cmdFailed = 0, s_cmdMs = 0;
static char     s_cmdLast[10] = "";
static bool     s_cmdOk = false;

static int      s_volTarget   = -1;   // absolute, not yet confirmed
static int      s_volSent     = -1;
static int      s_stepPending = 0;    // relative, while the volume is not reported
static uint32_t s_volSentMs   = 0;
static uint32_t s_volTouchMs  = 0;

// ── accessors ───────────────────────────────────────────────────────────────
bool ready() { return s_m != nullptr; }
#if defined(SOUND_ENABLED)
static const char *const kLocalId = "media_player.panel_radio";    // no such entity: it is never sent out
bool hasLocal() { return true; }
bool localId(const char *id) { return !strcmp(id, kLocalId); }
void useLocal() { if (!isLocal()) setSelected(kLocalId); }
bool isLocal() { return localId(s_sel); }
#else
bool hasLocal() { return false; }
bool localId(const char *) { return false; }
void useLocal() {}
bool isLocal() { return false; }
#endif
const NowPlaying &now() { return isLocal() ? s_m->npLoc : s_m->np; }
const Favs &favs() { return isLocal() ? s_m->fvLoc : s_m->fv; }
const Sources &sources() { return s_m->src; }
const NowPlaying &homeNow() { return s_m->np; }
const Favs &homeFavs() { return s_m->fv; }
#if defined(SOUND_ENABLED)
const Players &players() { return s_m->plAll; }
#else
const Players &players() { return s_m->pl; }
#endif
const char *selected() { return s_sel; }
const char *deviceId() { return s_dev; }
bool bridgeOnline() { return s_bridgeOnline; }
bool bridgeReach() { return s_topics && mqttBusConnected(); }
bool haveBridge() { return s_bridgeHave; }
uint32_t newTrackMs() { return s_newTrackMs; }

static bool clockAge(long *age) {
  const time_t t = time(nullptr);
  if (!s_m || !s_m->np.have || t < 1700000000) return false;   // before NTP the clock reads 1970
  *age = (long)((int64_t)t - (int64_t)s_m->np.ts);
  return true;
}

long ageS() {
  long a;
  if (!clockAge(&a)) return -1;
  return a < 0 ? 0 : a;
}

// Stale when Home Assistant's own timestamp is older than MEDIA_STALE_S.
// Without a clock, or with one five minutes behind Home Assistant's, judge by
// when the payload arrived instead - the rail board's rule.
bool stale() {
  if (s_m && isLocal()) return false;
  if (!s_m || !s_m->np.have) return true;
  long a;
  if (!clockAge(&a) || a < -300) return (millis() - s_rxMs) / 1000UL > (uint32_t)MEDIA_STALE_S;
  return a > (long)MEDIA_STALE_S;
}

// The player on screen gets the commands; before Home Assistant has named one,
// the portal's choice.
// The player a command is for. Right after a choice the state on the screen is still the one left: a turn of the knob then went
// to it (2026-12-30). The choice once sent, the app follows the new one, and the command is its.
static const char *target() {
  if (isLocal() || (s_sel[0] && !s_selToSend)) return s_sel;
  if (s_m && s_m->np.have && s_m->np.player[0]) return s_m->np.player;
  return s_sel;
}

// ── ingest ──────────────────────────────────────────────────────────────────
static void refuse(const char *leaf, const char *why, uint16_t len) {
  if (s_refused < 65535) s_refused++;
  snprintf(s_refusal, sizeof(s_refusal), "%.12s: %s", leaf, why);
  Serial.printf("[media] refused %.12s (%s, %u B)\n", leaf, why, (unsigned)len);
}

static void acceptState() {
  NowPlaying &in = s_m->npIn;
  const uint32_t key = trackKey(in);
  // A retained payload delivered again, or Home Assistant's keepalive, has the
  // same key: only a different track is a new one.
  if (s_trackKnown && key != s_trackKey) s_newTrackMs = millis() | 1;
  s_trackKey   = key;
  s_trackKnown = true;
  memcpy(&s_m->np, &in, sizeof(in));
  s_rxMs = millis() | 1;
}

static void onMessage(const char *topic, const uint8_t *payload, uint16_t len) {
  if (!s_m) return;
  const char *leaf = topic + strlen(s_root);
  // Ours, echoed back: the subscription is the whole media/+ level.
  if (!strcmp(leaf, "cmd") || !strcmp(leaf, "select") || !strcmp(leaf, "ask")) return;
  if (!strcmp(leaf, "song")) { songPart(payload, len); return; }
  if (!strcmp(leaf, "found")) {
    JsonDocument doc(&s_alloc);
    if (deserializeJson(doc, (const char *)payload, len) || (doc["v"] | 0) != 1) return;
    Found &o = s_m->found;
    if ((doc["id"] | (uint32_t)0) != o.id || o.have) return;         // an answer to a question that is not waited for
    o.n = 0;
    copyUtf8(o.err, sizeof(o.err), doc["err"] | "");
    for (JsonObjectConst x : doc["list"].as<JsonArrayConst>()) {
      const char *u = x["u"] | "";
      if (o.n >= 10 || !validFavId(u)) continue;
      copyUtf8(o.f[o.n].kind, sizeof(o.f[0].kind), x["t"] | "");
      copyUtf8(o.f[o.n].name, sizeof(o.f[0].name), x["n"] | u);
      copyUtf8(o.f[o.n++].uri, sizeof(o.f[0].uri), u);
    }
    o.have = true;
    if (o.id == s_m->mixId && o.n) {                  // a playlist was made and started: the page shows it
      MixView &m = s_m->mix;
      copyUtf8(m.name, sizeof(m.name), s_m->mixName);
      m.n = o.n; m.total = doc["n"] | (int)o.n;
      for (uint8_t i = 0; i < o.n; i++) copyUtf8(m.t[i], sizeof(m.t[0]), o.f[i].name);
      setLook(LOOK_LIST);
      s_m->mixFresh = doc["fresh"] | false;
      if (!s_m->mixAgain || s_m->mixFresh) mixKeep(s_m->mixKeepId, m.name, s_m->mixWords, m);   // the same one again: nothing new to write
    }
    return;
  }
  if (!strcmp(leaf, "ha")) {
    if (!len) { s_bridgeHave = false; return; }   // a cleared retained topic
    if (len == 6 && !memcmp(payload, "online", 6))       { s_bridgeHave = true; s_bridgeOnline = true; }
    else if (len == 7 && !memcmp(payload, "offline", 7)) { s_bridgeHave = true; s_bridgeOnline = false; }
    else refuse(leaf, "not online or offline", len);
    return;
  }
  const bool isState = !strcmp(leaf, "state"), isPlayers = !strcmp(leaf, "players"), isFavs = !strcmp(leaf, "favs");
  if (!isState && !isPlayers && !isFavs) return;   // a later topic this build does not know
  if (!len) return;                                 // cleared: keep what is shown

  JsonDocument doc(&s_alloc);
  const DeserializationError err = deserializeJson(doc, (const char *)payload, len);
  if (s_alloc.peak() > s_jsonPeak) s_jsonPeak = s_alloc.peak();
  if (err) { refuse(leaf, err.c_str(), len); return; }
  const JsonObjectConst o = doc.as<JsonObjectConst>();
  const char *why;
  if (isState) {
    why = stateFrom(o, &s_m->npIn);
    if (!why) acceptState();
  } else if (isPlayers) {
    why = playersFrom(o, &s_m->plIn);
    if (!why) memcpy(&s_m->pl, &s_m->plIn, sizeof(Players));
  } else {
    why = favsFrom(o, &s_m->fvIn);
    if (!why) memcpy(&s_m->fv, &s_m->fvIn, sizeof(Favs));
  }
  if (why) refuse(leaf, why, len);
}

// The device id needs the MAC, which mqtt_bus reads the same way for its
// client id. Retried from mediaLoop() until it is known.
static void ensureTopics() {
  if (s_topics) return;
  uint8_t mac[6] = {0};
  WiFi.macAddress(mac);
  if (!(mac[3] | mac[4] | mac[5])) return;
  snprintf(s_dev, sizeof(s_dev), "%02x%02x%02x", mac[3], mac[4], mac[5]);
  const int n = snprintf(s_root, sizeof(s_root), MQTT_BASE "/%s/media/", s_dev);
  if (n <= 0 || (size_t)n + 8 >= sizeof(s_root)) { Serial.println("[media] MQTT_BASE too long for the topics"); return; }
  snprintf(s_sub, sizeof(s_sub), "%s+", s_root);
  snprintf(s_tCmd, sizeof(s_tCmd), "%scmd", s_root);
  snprintf(s_tSelect, sizeof(s_tSelect), "%sselect", s_root);
  s_topics     = true;
  s_handler    = mqttBusOnMessage(s_root, onMessage);
  s_subscribed = mqttBusSubscribe(s_sub);
  Serial.printf("[media] topics %s{state,players,favs,ha,select,cmd}%s%s\n", s_root,
                s_handler ? "" : " - MQTT bus is full: handler REFUSED",
                s_subscribed ? "" : " - MQTT bus is full: subscription REFUSED");
}

// ── the panel's own radio ────────────────────────────────────────────────────
#if defined(SOUND_ENABLED)
static int      s_station   = 1;      // the last one heard, which PLAY starts
static uint32_t s_tuneAtMs  = 0;      // it starts once the knob has rested: 0 = nothing waits
static char     s_localId[16] = "";

static void localNote(const char *name, bool ok) {
  copyUtf8(s_cmdLast, sizeof(s_cmdLast), name);
  s_cmdOk = ok; s_cmdMs = millis() | 1;
  if (ok) s_cmdSent++; else s_cmdFailed++;
}

static void localTick(bool atOnce) {
  static uint32_t last = 0;
  if (!s_m || (!atOnce && millis() - last < 300)) return;
  last = millis();
  SoundRadio r;
  soundRadio(&r);
  if (s_tuneAtMs && (int32_t)(millis() - s_tuneAtMs) >= 0) {
    s_tuneAtMs = 0;
    String why;
    const bool ok = soundTune(s_station, why);
    char started[kNameLen];
    if (ok && soundStation(s_station, started, sizeof(started))) tasteStarted(started, "station", "station", kLocalId);
    localNote("tune", ok);
    copyUtf8(s_m->npLoc.err, sizeof(s_m->npLoc.err), ok ? "" : "NO START");
    soundRadio(&r);
  }
  if (!s_tuneAtMs && r.station) s_station = r.station;
  if (s_station > r.stations) s_station = r.stations ? 1 : 0;
  if (!s_station && r.stations) s_station = 1;

  Players &a = s_m->plAll;
  a = s_m->pl;
  if (a.n > kMaxHome) a.n = kMaxHome;
  memmove(&a.p[1], &a.p[0], a.n * sizeof(Player));
  a.n++; a.have = true;
  copyUtf8(a.p[0].id, sizeof(a.p[0].id), kLocalId);
  copyUtf8(a.p[0].name, sizeof(a.p[0].name), "RADIO");
  a.p[0].st = !r.on ? ST_IDLE : r.paused ? ST_PAUSED : ST_PLAYING;

  Favs &f = s_m->fvLoc;
  f.have = true; f.ts = (uint32_t)time(nullptr); f.n = 0;
  f.dropped = r.stations > kMaxFavs ? r.stations - kMaxFavs : 0;
  char name[kNameLen];
  for (int i = 1; i <= r.stations && f.n < kMaxFavs; i++) {
    if (!soundStation(i, name, sizeof(name))) break;
    snprintf(f.f[f.n].id, sizeof(f.f[f.n].id), "station:%d", i);
    copyUtf8(f.f[f.n++].name, sizeof(f.f[0].name), name);
  }
  if (s_station) snprintf(s_localId, sizeof(s_localId), "station:%d", s_station); else s_localId[0] = 0;
  if (!isLocal()) return;
  copyUtf8(a.sel, sizeof(a.sel), kLocalId);

  NowPlaying &n = s_m->npLoc;
  n.have = true; n.ts = f.ts; n.kind = K_RADIO; n.vol = (int8_t)r.volume; n.st = a.p[0].st;
  copyUtf8(n.player, sizeof(n.player), kLocalId);
  copyUtf8(n.name, sizeof(n.name), "RADIO");
  copyUtf8(n.src, sizeof(n.src), "FM");
  if (!soundStation(s_station, name, sizeof(name))) name[0] = 0;
  const char *station = r.on && !s_tuneAtMs ? r.name : name;
  const bool titled = r.on && !s_tuneAtMs && r.title[0];
  if (titled && strcmp(n.title, r.title)) s_newTrackMs = millis() | 1;
  copyUtf8(n.title, sizeof(n.title), titled ? r.title : station);
  copyUtf8(n.artist, sizeof(n.artist), titled ? station : "");
  copyUtf8(n.album, sizeof(n.album), r.on && r.silent ? "NO ANSWER" : (r.on && r.wait) || s_tuneAtMs ? "CONNECTING" : "");
}

static bool localCmd(const char *cmd) {
  SoundRadio r;
  soundRadio(&r);
  const bool plays = r.on && !r.paused;
  if (!strcmp(cmd, "next") || !strcmp(cmd, "prev")) {
    if (!r.stations) return false;
    s_station = (s_station - 1 + (*cmd == 'n' ? 1 : r.stations - 1)) % r.stations + 1;
    s_tuneAtMs = (millis() + 700) | 1;               // several clicks, one station
    localTick(true);
    return true;
  }
  if (!strcmp(cmd, "pause") || (!strcmp(cmd, "toggle") && (plays || s_tuneAtMs))) {      // a live stream has nothing to keep: it stops
    s_tuneAtMs = 0;
    if (r.on) soundStop();
    localNote(cmd, true);
    return true;
  }
  if (plays) return true;
  if (!s_station) return false;
  s_tuneAtMs = millis() | 1;
  localTick(true);
  return true;
}

// The remote's play / stop, by the owner's word of 2027-01-01: it stops the player through which the panel itself
// sounds, whatever is chosen on the MEDIA page (it had gone to a speaker in another room while the panel's radio
// played on). What it stopped it starts again; only a panel that was silent sends the press to the chosen player.
static uint8_t s_own = 0;                              // what the press stopped: 1 a station, 2 a track held
bool panelToggle() {
  SoundRadio r;
  soundRadio(&r);
  if (r.on && !r.paused) { s_own = 1; return localCmd("toggle"); }          // a station: the stream is let go
  if (soundMusic()) { soundPause(true); s_own = 2; return true; }            // a file, a song, a stream of Music Assistant: held
  if (s_own == 2) { s_own = 0; soundPause(false); return true; }
  if (s_own == 1) { s_own = 0; return localCmd("toggle"); }                  // the station it stopped, again
  return sendSimple("toggle");
}

static bool localFav(const char *id) {
  if (strncmp(id, "station:", 8)) return false;
  s_station = atoi(id + 8);
  s_tuneAtMs = millis() | 1;
  localTick(true);
  return true;
}
const char *localStation() { return s_localId; }
#else
static void localTick(bool) {}
static bool localCmd(const char *) { return false; }
bool panelToggle() { return sendSimple("toggle"); }
static bool localFav(const char *) { return false; }
const char *localStation() { return ""; }
#endif

// ── selection ───────────────────────────────────────────────────────────────
static void loadSelection() {
  Preferences p;
  // Read-write: a read-only open of a namespace never written logs an error on
  // every boot (src/panel/panel.cpp, arduino-esp32 2.0.17). isKey() first:
  // getString() logs at error level for a key never written.
  if (!p.begin(NVS_NS, false)) return;
  if (p.isKey(NVS_PLAYER)) {
    char buf[kPlayerIdLen];
    if (p.getString(NVS_PLAYER, buf, sizeof(buf)) && validPlayerId(buf)) {
      copyUtf8(s_sel, sizeof(s_sel), buf);
      copyUtf8(s_selSaved, sizeof(s_selSaved), buf);
      s_selToSend = !isLocal();
    }
  }
  p.end();
}

static void saveSelection() {
  if (!s_selDirtyAt || millis() - s_selDirtyAt < SETTLE_MS) return;
  s_selDirtyAt = 0;
  if (!strcmp(s_sel, s_selSaved)) return;
  Preferences p;
  if (p.begin(NVS_NS, false) && p.putString(NVS_PLAYER, s_sel)) copyUtf8(s_selSaved, sizeof(s_selSaved), s_sel);
  else s_selDirtyAt = millis() | 1;   // try again after another settle
  p.end();
}

bool setSelected(const char *id) {
  if (!validPlayerId(id)) return false;
  if (strcmp(s_sel, id)) {
    copyUtf8(s_sel, sizeof(s_sel), id);
    s_selDirtyAt = millis() | 1;
  }
  s_selToSend = !isLocal();   // the same one again too: Home Assistant may have missed it
  s_volTarget = s_volSent = -1; s_stepPending = 0;      // what was turned for the one before
  localTick(true);
  return true;
}

// Retained, so the app learns the choice after its own restart as well as at
// the moment it changes; sent again on every reconnect, since the broker may
// have lost it.
static void selectionTick() {
  const bool up = mqttBusConnected();
  // Every connect, by the bus's counter: a reconnect inside one mqttBusLoop() is no down-up edge here.
  const uint32_t connects = mqttBusConnects();
  if (connects != s_seenConnects) {
    s_seenConnects = connects;
    if (s_sel[0]) s_selToSend = !isLocal();
  }
  if (!up || !s_selToSend || !s_topics || !s_sel[0]) return;
  char body[96];
  const size_t n = selectPayload(body, sizeof(body), s_sel);
  if (n && mqttBusPublish(s_tSelect, body, true)) s_selToSend = false;
}

// ── commands ────────────────────────────────────────────────────────────────
static bool publishCmd(const char *body, size_t n, const char *name) {
  const bool ok = n && s_topics && mqttBusPublish(s_tCmd, body, false);
  if (ok) s_cmdSent++;
  else    s_cmdFailed++;
  copyUtf8(s_cmdLast, sizeof(s_cmdLast), name);
  s_cmdOk = ok;
  s_cmdMs = millis() | 1;
  return ok;
}

bool sendAsk(uint32_t id, const char *artist, const char *title, uint32_t dur, bool radio) {
  JsonDocument d(&s_alloc);
  d["v"] = 1; d["id"] = id; d["player"] = isLocal() ? "" : (const char *)now().player;
  d["artist"] = artist; d["title"] = title; d["dur"] = dur; d["radio"] = radio; d["w"] = kArtW;
  char body[640], topic[72];
  const size_t n = serializeJson(d, body, sizeof(body));
  snprintf(topic, sizeof(topic), "%sask", s_root);
  return n && n < sizeof(body) - 1 && mqttBusPublish(topic, body, false);
}

bool sendSimple(const char *cmd) {
  if (isLocal()) return localCmd(cmd);
  char b[128];
  return publishCmd(b, cmdSimple(b, sizeof(b), cmd, target()), cmd);
}

bool sendMute(bool muted) {
  if (isLocal()) return false;       // it has a volume, and no mute
  char b[128];
  return publishCmd(b, cmdMute(b, sizeof(b), target(), muted), "mute");
}

bool sendFav(const char *favId) {
  if (isLocal()) return localFav(favId);
  char b[224];
  return publishCmd(b, cmdFav(b, sizeof(b), target(), favId), "play_fav");
}

// The panel itself as Music Assistant has it, among the players of the home: "" when it is not there.
const char *ownPlayer() {
#if defined(SOUND_ENABLED)
  if (!s_m) return "";
  const String name = soundPlayerName();
  for (uint8_t i = 0; i < s_m->pl.n; i++)
    if (name.length() && !strcmp(s_m->pl.p[i].name, name.c_str()) && s_m->pl.p[i].st != ST_UNAVAILABLE) return s_m->pl.p[i].id;
#endif
  return "";
}

// Where Music Assistant's music goes: the Music Assistant player the owner chose in PLAYER; with the radio on, or another kind
// of player there, the panel's own: what is chosen at the panel is heard at the panel (it went to the player of another room,
// 2026-12-30). The choice is sent first, by the same road: the app refuses a command for a player it does not follow.
static bool maPlayer(char to[kPlayerIdLen]) {
  const NowPlaying &h = s_m->np;
  const bool there = !isLocal() && h.have && (!strcmp(h.src, "MA") || !strcmp(h.src, "YA")) && h.st != ST_UNAVAILABLE;   // a speaker of Alice: Music Assistant plays into it too
  copyUtf8(to, kPlayerIdLen, there ? h.player : ownPlayer());
  if (!to[0]) return false;
  if (isLocal()) localCmd("pause");
  if (there) return true;
  setSelected(to);
  char b[128];
  snprintf(b, sizeof(b), "{\"v\":1,\"cmd\":\"select\",\"player\":\"%s\"}", to);
  return mqttBusPublish(s_tCmd, b, false);
}

bool sendSource(const char *id) {
  if (!s_m) return false;
  if (!strncmp(id, "station:", 8)) { useLocal(); return localFav(id); }
  char to[kPlayerIdLen], b[224];
  if (!maPlayer(to) || !publishCmd(b, cmdFav(b, sizeof(b), to, id), "play_fav")) return false;
  for (uint8_t i = 0; i < s_m->src.n; i++) if (!strcmp(s_m->src.s[i].id, id)) tasteStarted(s_m->src.s[i].name, id, "radio", to);
  return true;
}

bool sendUri(const char *uri, const char *kind, const char *name) {
  char to[kPlayerIdLen], b[288];
  for (const char *k = kind; *k; k++) if (*k < 'a' || *k > 'z') return false;      // it goes into the command as it is
  if (!s_m || !*kind || !validFavId(uri) || !maPlayer(to)) return false;
  const int n = snprintf(b, sizeof(b), "{\"v\":1,\"cmd\":\"play_uri\",\"player\":\"%s\",\"id\":\"%s\",\"type\":\"%s\"}", to, uri, kind);
  if (n <= 0 || n >= (int)sizeof(b) || !publishCmd(b, n, "play_uri")) return false;
  tasteStarted(name, uri, kind, to);
  return true;
}

bool sendStation(const char *name) {
  if (!s_m) return false;
  for (uint8_t i = 0; i < s_m->fvLoc.n; i++)
    if (!strcmp(s_m->fvLoc.f[i].name, name)) return sendSource(s_m->fvLoc.f[i].id);
  return false;
}

static std::mutex s_luaLock;       // the copies a Lua screen reads from its own task, and what it asks for
static LuaNow    *s_luaNow = nullptr;   // beside the model, in the outer memory: 404 bytes of the inner one were its (2.41.0)
static char       s_luaCmd[8] = "", s_luaPlay[kFavIdLen] = "";
static int        s_luaVol = -1;

static void sourcesTick() {
  static uint32_t last = 0;
  if (!s_m || millis() - last < 300) return;
  last = millis();
  std::lock_guard<std::mutex> g(s_luaLock);
  Sources &o = s_m->src;
  o.n = 0;
  auto add = [&o](const Favs &f, bool local) {
    for (uint8_t i = 0; i < f.n && o.n < kMaxSources; i++) {
      copyUtf8(o.s[o.n].id, sizeof(o.s[0].id), f.f[i].id);
      copyUtf8(o.s[o.n].name, sizeof(o.s[0].name), f.f[i].name);
      o.s[o.n++].local = local;
    }
  };
  if (hasLocal()) add(s_m->fvLoc, true);
  const NowPlaying &h = s_m->np;
  if (bridgeReach() && s_bridgeOnline && (ownPlayer()[0] || (h.have && (!strcmp(h.src, "MA") || !strcmp(h.src, "YA")) && h.st != ST_UNAVAILABLE))) add(s_m->fv, false);
}

// For a Lua screen: a copy of what plays five times a second, and its commands carried out here, on the loop task.
static void luaTick() {
  static uint32_t last = 0;
  if (!s_m || millis() - last < 200) return;
  last = millis();
  char cmd[8], play[kFavIdLen];
  int vol;
  {
    std::lock_guard<std::mutex> g(s_luaLock);
    const NowPlaying &n = now();
    if (!s_luaNow) return;
    LuaNow &o = *s_luaNow;
    o.have = n.have && n.player[0]; o.st = n.st; o.kind = n.kind; o.look = look(); o.vol = volumeShown();
    o.length = (float)n.dur; o.at = o.have ? songMs() / 1000.f : 0;
    o.lines = songLines(); o.rough = songRough(); o.art = songArt() != nullptr;
    o.line = 0;
    const int32_t t = songMs();
    while (o.line < o.lines && songLineMs(o.line) <= t) o.line++;
    copyUtf8(o.name, sizeof(o.name), isLocal() ? "RADIO" : n.name); copyUtf8(o.src, sizeof(o.src), n.src);
    copyUtf8(o.title, sizeof(o.title), n.title); copyUtf8(o.artist, sizeof(o.artist), n.artist); copyUtf8(o.album, sizeof(o.album), n.album);
    memcpy(cmd, s_luaCmd, sizeof(cmd)); memcpy(play, s_luaPlay, sizeof(play)); vol = s_luaVol;
    s_luaCmd[0] = s_luaPlay[0] = 0; s_luaVol = -1;
  }
  if (cmd[0]) sendSimple(cmd);
  if (vol >= 0) setVolume(vol);
  if (play[0]) sendSource(play);
}
void luaNow(LuaNow *out) { songWanted(); std::lock_guard<std::mutex> g(s_luaLock); if (s_luaNow) *out = *s_luaNow; else memset((void *)out, 0, sizeof(*out)); }
bool luaLine(int i, char *text, size_t cap, float *at) {
  int32_t ms = 0;
  if (!songLineCopy(i - 1, text, cap, &ms)) return false;
  *at = ms / 1000.f;
  return true;
}
bool luaArt(uint16_t *px) { return songArtCopy(px); }
int luaSources() { std::lock_guard<std::mutex> g(s_luaLock); return s_m ? s_m->src.n : 0; }
bool luaSource(int i, char *name, size_t cap, bool *local) {
  std::lock_guard<std::mutex> g(s_luaLock);
  if (!s_m || i < 1 || i > s_m->src.n) return false;
  copyUtf8(name, cap, s_m->src.s[i - 1].name);
  *local = s_m->src.s[i - 1].local;
  return true;
}
bool luaCmd(const char *what) { std::lock_guard<std::mutex> g(s_luaLock); strlcpy(s_luaCmd, what, sizeof(s_luaCmd)); return s_m != nullptr; }
bool luaVolume(int v) { std::lock_guard<std::mutex> g(s_luaLock); s_luaVol = v; return s_m != nullptr; }
bool luaPlay(int i) {
  std::lock_guard<std::mutex> g(s_luaLock);
  if (!s_m || i < 1 || i > s_m->src.n) return false;
  copyUtf8(s_luaPlay, sizeof(s_luaPlay), s_m->src.s[i - 1].id);
  return true;
}

bool sendVolStep(int step) {
  if (isLocal()) { setVolume(volumeShown() + step); return true; }
  char b[128];
  return publishCmd(b, cmdInt(b, sizeof(b), "vol_step", target(), step), "vol_step");
}

void setVolume(int v) {
  s_volTarget   = v < 0 ? 0 : (v > 100 ? 100 : v);
  s_stepPending = 0;
  s_volTouchMs  = millis() | 1;
}

void nudgeVolume(int delta) {
  const int base = volumeShown();
  if (base >= 0) {
    setVolume(base + delta);
    return;
  }
  // No volume reported: an absolute value would be a guess, and a loud one
  // could be. Steps instead, which the app applies to whatever the player has.
  const int s = s_stepPending + delta;
  s_stepPending = s < -20 ? -20 : (s > 20 ? 20 : s);
  s_volTouchMs  = millis() | 1;
}

int volumeShown() {
  if (s_volTarget >= 0) return s_volTarget;
  if (!isLocal() && s_m && s_m->np.have && strcmp(s_m->np.player, s_sel)) return -1;   // the one left: its loudness is not the chosen one's, steps until that is known
  return (s_m && now().have) ? now().vol : -1;
}

// At most one volume command every MEDIA_VOL_SEND_MS, however fast the knob
// turns: the newest value goes, the ones in between never do.
static void volumeTick() {
  const uint32_t ms = millis();
  const bool up  = mqttBusConnected();
#if defined(SOUND_ENABLED)
  if (isLocal()) {
    if (s_volTarget >= 0 && s_volTarget != s_volSent) soundVolume(s_volSent = s_volTarget);
    if (ms - s_volTouchMs > 1500) s_volTarget = s_volSent = -1;
    return;
  }
#endif
  const bool due = !s_volSentMs || ms - s_volSentMs >= (uint32_t)MEDIA_VOL_SEND_MS;
  if (up && due && s_volTarget >= 0 && s_volTarget != s_volSent) {
    char b[128];
    if (publishCmd(b, cmdInt(b, sizeof(b), "vol", target(), s_volTarget), "vol")) s_volSent = s_volTarget;
    s_volSentMs = ms | 1;
  } else if (up && due && s_stepPending) {
    if (sendVolStep(s_stepPending)) s_stepPending = 0;
    s_volSentMs = ms | 1;
  }
  // The value turned to stays on screen for 3 s after the last detent, long
  // enough for Home Assistant to report it back; offline, it is dropped then.
  if (ms - s_volTouchMs > 3000) {
    if (s_volTarget >= 0 && (s_volTarget == s_volSent || !up)) s_volTarget = s_volSent = -1;
    if (s_stepPending && !up) s_stepPending = 0;
  }
  if (s_volTarget < 0 && !s_stepPending && s_volSentMs && ms - s_volSentMs >= (uint32_t)MEDIA_VOL_SEND_MS) s_volSentMs = 0;
}

// ── lifecycle ───────────────────────────────────────────────────────────────
}  // namespace media

void mediaBegin() {
  using namespace media;
  s_m = static_cast<Model *>(heap_caps_calloc(1, sizeof(Model), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!s_m) s_m = static_cast<Model *>(heap_caps_calloc(1, sizeof(Model), MALLOC_CAP_8BIT));
  if (!s_luaNow) s_luaNow = static_cast<LuaNow *>(heap_caps_calloc(1, sizeof(LuaNow), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!s_m) Serial.printf("[media] no memory for the model (%u B): the page says so\n", (unsigned)sizeof(Model));
  loadSelection();
  ensureTopics();
}

void mediaLoop() {
  using namespace media;
  ensureTopics();
  saveSelection();
  selectionTick();
  volumeTick();
  localTick(false);
  sourcesTick();
  songTick();
  tasteTick();
  luaTick();
  pageTick();
}

// ── the portal ──────────────────────────────────────────────────────────────
void mediaStatusJson(JsonObject out) {
  using namespace media;
  const time_t t = time(nullptr);
  const bool synced = t > 1700000000;
  out["ready"]      = ready();
  out["dev"]        = (const char *)s_dev;
  out["root"]       = (const char *)s_root;
  out["handler"]    = s_handler;
  out["subscribed"] = s_subscribed;
  out["selected"]   = (const char *)s_sel;
  out["selSent"]    = !s_selToSend;
  out["selSaved"]   = s_selDirtyAt == 0;
  out["bridge"]     = !s_bridgeHave ? "unknown" : (s_bridgeOnline ? "online" : "offline");
  out["staleS"]     = MEDIA_STALE_S;
  out["synced"]     = synced;
  out["volPending"] = s_volTarget;
  out["look"] = kLookNames[look()];
  out["taste"] = tasteCount();
  mixWeb(out["mixes"].to<JsonArray>());
  if (s_m) {
    const Found &fd = s_m->found;
    JsonObject jf = out["found"].to<JsonObject>();
    jf["id"] = fd.id; jf["have"] = fd.have; jf["err"] = (const char *)fd.err;
    JsonArray l = jf["list"].to<JsonArray>();
    for (uint8_t i = 0; fd.have && i < fd.n; i++) { JsonObject x = l.add<JsonObject>(); x["t"] = (const char *)fd.f[i].kind; x["n"] = (const char *)fd.f[i].name; }
  }
  JsonObject sg = out["song"].to<JsonObject>();
  sg["state"] = songState(); sg["art"] = songArt() != nullptr; sg["lines"] = songLines(); sg["rough"] = songRough(); sg["screenAgoMs"] = songWantedAgoMs();
  out["refused"]    = s_refused;
  out["lastRefusal"] = (const char *)s_refusal;
  out["jsonPeak"]   = (uint32_t)s_jsonPeak;
  JsonObject c = out["cmds"].to<JsonObject>();
  c["sent"]   = s_cmdSent;
  c["failed"] = s_cmdFailed;
  c["last"]   = (const char *)s_cmdLast;
  c["lastOk"] = s_cmdOk;
  if (s_cmdMs) c["agoMs"] = millis() - s_cmdMs;
  if (!s_m) return;

  const NowPlaying &n = now();
  const bool isStale = stale();
  JsonObject np = out["np"].to<JsonObject>();
  np["have"] = n.have;
  if (n.have) {
    np["player"] = (const char *)n.player;
    np["name"]   = (const char *)n.name;
    np["src"]    = (const char *)n.src;
    np["st"]     = kStateKeys[n.st < ST_COUNT ? n.st : ST_UNAVAILABLE];
    np["kind"]   = kKindKeys[n.kind < K_COUNT ? n.kind : K_MUSIC];
    np["title"]  = (const char *)n.title;
    np["artist"] = (const char *)n.artist;
    np["album"]  = (const char *)n.album;
    np["vol"]    = n.vol;
    np["muted"]  = n.muted;
    np["pos"]    = (synced && !isStale) ? positionAt(n, (int64_t)t) : n.pos;
    np["dur"]    = n.dur;
    np["ts"]     = n.ts;
    np["err"]    = (const char *)n.err;
    np["stale"]  = isStale;
    np["rx"]     = (millis() - s_rxMs) / 1000UL;
    if (ageS() >= 0) np["age"] = ageS();
  }

  const Players &pl = players();
  JsonObject jp = out["players"].to<JsonObject>();
  jp["have"] = pl.have;
  jp["sel"]  = (const char *)pl.sel;
  jp["dropped"] = pl.dropped;
  if (pl.have && synced) jp["age"] = (long)((int64_t)t - (int64_t)pl.ts);
  JsonArray lp = jp["list"].to<JsonArray>();
  for (uint8_t i = 0; i < pl.n; i++) {
    JsonObject o = lp.add<JsonObject>();
    o["id"]   = (const char *)pl.p[i].id;
    o["name"] = (const char *)pl.p[i].name;
    o["st"]   = kStateKeys[pl.p[i].st < ST_COUNT ? pl.p[i].st : ST_UNAVAILABLE];
  }

  const Favs &fv = favs();
  JsonObject jf = out["favs"].to<JsonObject>();
  jf["have"] = fv.have;
  jf["dropped"] = fv.dropped;
  if (fv.have && synced) jf["age"] = (long)((int64_t)t - (int64_t)fv.ts);
  JsonArray lf = jf["list"].to<JsonArray>();
  for (uint8_t i = 0; i < fv.n; i++) {
    JsonObject o = lf.add<JsonObject>();
    o["id"]   = (const char *)fv.f[i].id;
    o["name"] = (const char *)fv.f[i].name;
  }
}

int mediaWebPost(JsonObjectConst in, const char **why) {
  using namespace media;
  static const char *const kKeys[] = {"select", "cmd", "vol", "vol_step", "mute", "play_fav", "look", "find", "start", "mix", "name", "again"};
  int present = 0;
  for (JsonPairConst kv : in) {
    bool known = false;
    for (const char *k : kKeys) known = known || !strcmp(kv.key().c_str(), k);
    if (!known) { *why = "unknown key: send one of select, cmd, vol, vol_step, mute, play_fav"; return 400; }
    present++;
  }
  if (!in["name"].isNull() && !in["mix"].isNull()) present--;          // the two go together
  if (present != 1) { *why = "send exactly one of select, cmd, vol, vol_step, mute, play_fav, look, find, start, mix (with name), again"; return 400; }
  if (!s_m) { *why = "the media player has no memory on this panel"; return 503; }

  JsonVariantConst v = in["select"];
  if (!v.isNull()) {
    const char *id = v.is<const char *>() ? v.as<const char *>() : nullptr;
    if (!id || !validPlayerId(id)) { *why = "select must be a media_player entity id of at most 63 characters"; return 400; }
    const Players &pl = players();
    bool listed = !s_m->pl.have || !s_m->pl.n;   // before any list arrives, any valid id: Home Assistant decides
    for (uint8_t i = 0; i < pl.n; i++) listed = listed || !strcmp(pl.p[i].id, id);
    if (!listed) { *why = "that player is not in Home Assistant's list"; return 409; }
    setSelected(id);                   // published from mediaLoop(), now or on connect
    return 200;
  }

  if (!(v = in["find"]).isNull()) {                 // the catalogue of Music Assistant: the answer comes to GET, in "found"
    String said;
    static String why2;
    if (!v.is<const char *>() || !mediaFindAsk(v.as<const char *>(), "radio playlist", said)) { why2 = said.length() ? said : String("find: the words to look for"); *why = why2.c_str(); return 409; }
    return 200;
  }
  if (!(v = in["mix"]).isNull()) {                  // a playlist made on the spot; "name" beside it is what it is called
    String said;
    static String why2;
    if (!v.is<const char *>() || !mediaMixAsk(v.as<const char *>(), in["name"] | "", said)) { why2 = said.length() ? said : String("mix: track searches parted by ;"); *why = why2.c_str(); return 409; }
    return 200;
  }
  if (!(v = in["again"]).isNull()) {                // one of the playlists kept, by its number
    String said;
    static String why2;
    if (!v.is<long>() || !mediaMixAgain((int)v.as<long>(), "", said)) { why2 = said.length() ? said : String("again: the number of a kept playlist"); *why = why2.c_str(); return 409; }
    return 200;
  }
  if (!(v = in["start"]).isNull()) {
    String said;
    static String why2;
    if (!mediaAgent("start", "", v.is<long>() ? (int)v.as<long>() : 0, said)) { why2 = said; *why = why2.c_str(); return 409; }
    return 200;
  }
  if (!(v = in["look"]).isNull()) {
    for (uint8_t i = 0; i < LOOK_COUNT; i++)
      if (v.is<const char *>() && !strcmp(v.as<const char *>(), kLookNames[i])) { setLook(i); return 200; }
    *why = "look must be player, cover, record, tape, words or list"; return 400;
  }

  // Everything else is a command: it has to be able to go now.
  if (!isLocal() && !mqttBusConnected()) { *why = "MQTT is not connected: nothing was sent"; return 503; }
  if (!target()[0]) { *why = "Home Assistant follows no player yet"; return 409; }

  if (!(v = in["cmd"]).isNull()) {
    static const char *const kCmds[] = {"toggle", "play", "pause", "next", "prev"};
    const char *c = v.is<const char *>() ? v.as<const char *>() : nullptr;
    bool ok = false;
    for (const char *k : kCmds) ok = ok || (c && !strcmp(c, k));
    if (!ok) { *why = "cmd must be toggle, play, pause, next or prev"; return 400; }
    if (!sendSimple(c)) { *why = "not sent"; return 503; }
    return 200;
  }
  if (!(v = in["vol"]).isNull()) {
    if (v.is<bool>() || !v.is<long>() || v.as<long>() < 0 || v.as<long>() > 100) { *why = "vol must be a whole number 0 to 100"; return 400; }
    setVolume((int)v.as<long>());      // coalesced with the knob's
    return 200;
  }
  if (!(v = in["vol_step"]).isNull()) {
    if (v.is<bool>() || !v.is<long>() || v.as<long>() < -20 || v.as<long>() > 20 || !v.as<long>()) {
      *why = "vol_step must be a whole number -20 to 20, not 0";
      return 400;
    }
    if (!sendVolStep((int)v.as<long>())) { *why = "not sent"; return 503; }
    return 200;
  }
  if (!(v = in["mute"]).isNull()) {
    if (!v.is<bool>()) { *why = "mute must be true or false"; return 400; }
    if (!sendMute(v.as<bool>())) { *why = "not sent"; return 503; }
    return 200;
  }
  v = in["play_fav"];
  const char *id = v.is<const char *>() ? v.as<const char *>() : nullptr;
  if (!id || !validFavId(id)) { *why = "play_fav must be a favourite's id"; return 400; }
  bool listed = false;
  for (uint8_t i = 0; i < favs().n; i++) listed = listed || !strcmp(favs().f[i].id, id);
  if (!listed) { *why = "not one of the favourites Home Assistant sent"; return 409; }
  if (!sendFav(id)) { *why = "not sent"; return 503; }
  return 200;
}

// ── the agent ───────────────────────────────────────────────────────────────
static bool has(const char *text, const char *part) {      // a part of a name; Latin letters in any case
  if (!*part) return false;
  if (strstr(text, part)) return true;
  const size_t n = strlen(part);
  for (const char *p = text; *p; p++) if (!strncasecmp(p, part, n)) return true;
  return false;
}

uint32_t mediaFindAsk(const char *words, const char *kinds, String &said) {
  using namespace media;
  if (!s_m || !bridgeReach() || !s_bridgeOnline) { said = "Home Assistant не на связи: каталог Music Assistant недоступен"; return 0; }
  if (!*words || strlen(words) > 120) { said = "query: слова поиска, до 120 знаков"; return 0; }
  JsonDocument d(&s_alloc);
  static uint32_t last = 0;
  const uint32_t id = last = (last + 1) | (millis() << 8) | 1;
  d["v"] = 1; d["cmd"] = "find"; d["id"] = id; d["q"] = words;
  JsonArray t = d["types"].to<JsonArray>();
  for (const char *k : {"radio", "playlist", "album", "artist", "track"}) if (strstr(kinds, k)) t.add(k);
  char body[320];
  const size_t n = serializeJson(d, body, sizeof(body));
  s_m->found.id = id; s_m->found.have = false; s_m->found.n = 0;
  tasteAsked(words);
  if (!n || n >= sizeof(body) - 1 || !mqttBusPublish(s_tCmd, body, false)) { said = "вопрос не отправлен"; return 0; }
  return id;
}

static uint32_t mixSend(const char *words, const char *name, uint32_t again, String &said) {
  using namespace media;
  if (!s_m || !bridgeReach() || !s_bridgeOnline) { said = "Home Assistant не на связи: каталог Music Assistant недоступен"; return 0; }
  if (!*words || strlen(words) > 200) { said = "query: несколько поисков треков через точку с запятой, до 200 знаков"; return 0; }
  char to[kPlayerIdLen];
  if (!maPlayer(to)) { said = "плеера Music Assistant на связи нет"; return 0; }
  JsonDocument d(&s_alloc);
  static uint32_t last = 0;
  uint32_t id = last = (last + 1) | (millis() << 8) | 1;
  const time_t now = time(nullptr);
  if (!again && now > 1700000000) id = last = (uint32_t)now | 1;       // kept for long: the time names it, a count from the start would come again
  char nm[48];
  copyUtf8(nm, sizeof(nm), *name ? name : words);
  d["v"] = 1; d["cmd"] = "mix"; d["id"] = id; d["q"] = words; d["name"] = (const char *)nm;
  if (again) d["again"] = again;
  char body[420];
  const size_t n = serializeJson(d, body, sizeof(body));
  s_m->found.id = id; s_m->found.have = false; s_m->found.n = 0;
  s_m->mixId = id; s_m->mixKeepId = again ? again : id;
  s_m->mixAgain = again != 0; s_m->mixFresh = false;
  copyUtf8(s_m->mixName, sizeof(s_m->mixName), nm);
  copyUtf8(s_m->mixWords, sizeof(s_m->mixWords), words);
  if (!again) tasteAsked(words);
  if (!n || n >= sizeof(body) - 1 || !mqttBusPublish(s_tCmd, body, false)) { said = "вопрос не отправлен"; return 0; }
  return id;
}

uint32_t mediaMixAsk(const char *words, const char *name, String &said) { return mixSend(words, name, 0, said); }

uint32_t mediaMixAgain(int n, const char *part, String &said) {
  uint32_t kept = 0;
  char name[48], words[204];
  if (!media::mixKept(n, part, &kept, name, words)) { said = "такого плейлиста среди сохранённых нет: список даёт media, what mixes; новый: what mix с query"; return 0; }
  return mixSend(words, name, kept, said);
}
const media::MixView *media::mixView() { return s_m && s_m->mix.n ? &s_m->mix : nullptr; }

bool mediaFindGot(uint32_t id, String &said, bool &ok) {
  using namespace media;
  if (!s_m) return false;
  const Found &f = s_m->found;
  if (f.id != id || !f.have) return false;
  ok = f.n > 0;
  if (f.err[0]) said = String("Music Assistant не ответил на поиск (") + f.err + ")";
  else if (!f.n) said = "ничего не найдено: другие слова, лучше по-английски, или другой вид (name: radio, playlist, album, artist, track)";
  else if (id == s_m->mixId) {
    said = String("Плейлист «") + s_m->mix.name + (!s_m->mixAgain ? "» составлен, сохранён и включён через Music Assistant: "
           : s_m->mixFresh ? "» составлен заново по тем же поискам (прежний состав в Home Assistant не сохранился) и включён: " : "» включён снова, состав тот же: ") + s_m->mix.total + " треков. Первые:";
    for (uint8_t i = 0; i < f.n && i < 6; i++) said += String(" ") + (i + 1) + ". " + f.f[i].name + ";";
    said += " экран MEDIA показывает его списком (вид list); открой экран: panel show, name MEDIA. Заиграет сам за несколько секунд, на колонке Алисы до полуминуты: next и play не нужны";
  }
  else {
    said = "Найдено:";
    for (uint8_t i = 0; i < f.n; i++) said += String(" ") + (i + 1) + ". [" + f.f[i].kind + "] " + f.f[i].name + ";";
    said += " включить: media, what start, value номер";
  }
  return true;
}

bool mediaAgent(const char *what, const char *name, int value, String &said) {
  using namespace media;
  static const char *const kLooksRu[LOOK_COUNT] = {"обычный", "обложка", "пластинка", "кассета", "слова", "плейлист"};
  static const char *const kStRu[ST_COUNT] = {"нет на связи", "выключен", "молчит", "пауза", "играет"};
  if (!s_m) { said = "плееру не хватило памяти"; return false; }
  localTick(true);
  const Players &pl = players();
  const Sources &sr = sources();
  if (!*what) {
    const NowPlaying &n = now();
    said = "На экране MEDIA: ";
    if (!n.have || !n.player[0]) said += "плеер не выбран";
    else {
      said += String(isLocal() ? "радио панели" : n.name) + ", " + kStRu[n.st < ST_COUNT ? n.st : 0];
      if (n.title[0]) said += String(": ") + (n.artist[0] ? String(n.artist) + " - " : String()) + n.title;
      if (n.vol >= 0) said += String(", громкость ") + n.vol;
      if (n.err[0]) said += String(", последняя команда не выполнена (") + n.err + ")";
    }
    said += String(". Вид: ") + kLookNames[look()] + " (" + kLooksRu[look()] + "); слова песни " + (songLines() ? "есть" : "не найдены") + ", обложка " + (songArt() ? "есть" : "нет");
    said += ". Плееры:";
    for (uint8_t i = 0; i < pl.n; i++) if (pl.p[i].st != ST_UNAVAILABLE) said += String(i ? ", " : " ") + (localId(pl.p[i].id) ? "радио панели" : pl.p[i].name) + " (" + kStRu[pl.p[i].st] + ")";
    if (mixCount()) said += String(". Сохранённых плейлистов: ") + mixCount() + " (what mixes)";
    said += ". Источники:";
    for (uint8_t i = 0; i < sr.n; i++) said += String(i ? ", " : " ") + sr.s[i].name + (sr.s[i].local ? "" : " [MA]");
    if (!bridgeReach() || !s_bridgeOnline) said += ". Home Assistant не на связи: работает только радио панели";
    return true;
  }
  if (!strcmp(what, "mixes")) {
    if (!strcmp(name, "clear")) { mixClear(); said = "сохранённые плейлисты забыты"; return true; }
    return mixList(said);
  }
  if (!strcmp(what, "taste")) {
    if (!strcmp(name, "clear")) { tasteClear(); said = "журнал музыки очищен"; return true; }
    return tasteSummary(said);
  }
  if (!strcmp(what, "auto")) {                       // "put some music on", and nothing more said
    char nm[64], id[kFavIdLen], kind[10];
    if (!tastePick(nm, id, kind)) {
      String all;
      tasteSummary(all);
      said = String("Для этого времени привычной музыки ещё нет: подбери сам по времени суток (find, start). ") + all;
      return false;
    }
    const bool ok = !strcmp(kind, "station") ? sendStation(nm) : sendUri(id, kind, nm);
    said = ok ? String("включаю привычное для этого времени: ") + nm : String("привычное для этого времени: ") + nm + ", но включить не вышло; найди его через find";
    return ok;
  }
  if (!strcmp(what, "look")) {
    for (uint8_t i = 0; i < LOOK_COUNT; i++)
      if (!strcmp(name, kLookNames[i]) || !strcmp(name, kLooksRu[i])) { setLook(i); said = String("вид: ") + kLooksRu[i]; return true; }
    said = "вид: player, cover, record, tape или words";
    return false;
  }
  if (!strcmp(what, "player")) {
    if (has("radio радио панель", name) && hasLocal() && strlen(name) > 3) { useLocal(); said = "выбрано радио панели"; return true; }
    for (uint8_t i = 0; i < pl.n; i++)
      if (!localId(pl.p[i].id) && pl.p[i].st != ST_UNAVAILABLE && has(pl.p[i].name, name)) { setSelected(pl.p[i].id); said = String("выбран плеер ") + pl.p[i].name; return true; }
    said = "такого плеера на связи нет; список даёт media без what";
    return false;
  }
  if (!strcmp(what, "source")) {
    for (uint8_t i = 0; i < sr.n; i++)
      if (has(sr.s[i].name, name)) {
        const String title = sr.s[i].name;                 // the list is made anew by the call below
        const bool ok = sendSource(sr.s[i].id);
        said = ok ? String("включаю ") + title + (isLocal() ? " на радио панели" : " через Music Assistant") : String("не отправлено: Home Assistant не на связи");
        return ok;
      }
    said = "такого источника нет; список даёт media без what";
    return false;
  }
  if (!strcmp(what, "start")) {
    const Found &f = s_m->found;
    if (!f.have || value < 1 || value > f.n) { said = "value: номер из последнего find"; return false; }
    const bool ok = sendUri(f.f[value - 1].uri, f.f[value - 1].kind, f.f[value - 1].name);
    said = ok ? String("включаю ") + f.f[value - 1].name + " через Music Assistant; заиграло ли, скажет media без what через несколько секунд" : String("не отправлено: плеера Music Assistant на связи нет");
    return ok;
  }
  if (!now().have || !now().player[0]) { said = "плеер не выбран: media, what player, name"; return false; }
  if (!strcmp(what, "volume")) {
    if (value < 0 || value > 100) { said = "value: громкость 0-100"; return false; }
    setVolume(value);
    said = String("громкость ") + value;
    return true;
  }
  static const char *const kCmds[] = {"toggle", "play", "pause", "next", "prev"};
  for (const char *k : kCmds)
    if (!strcmp(what, k)) {
      const bool ok = sendSimple(k);
      said = ok ? String(k) + ": отправлено плееру " + (isLocal() ? "радио панели" : now().name) : "не отправлено: нет связи с Home Assistant";
      return ok;
    }
  said = "what: auto, taste, mix, mixes, find, start, player, source, look, toggle, play, pause, next, prev, volume; без what: что играет и списки";
  return false;
}

#endif  // MEDIAPLAYER_ENABLED
