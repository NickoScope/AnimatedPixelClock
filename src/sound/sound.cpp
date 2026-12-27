// See sound.h.
#include "sound.h"
#if defined(SOUND_ENABLED)
#include <Arduino.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <atomic>
#include <driver/i2s.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <lwip/sockets.h>
#include <mml.h>
#include <mutex>
#include <new>
#include "es8311.h"
#include "radio_proto.h"
#include "signals.h"
#include "slim.h"
#include "sound_page.h"
#include "station_list.h"
#include "../audio/audio_dsp.h"
#include "../audio/audio_mic.h"
#include "../debug/dbg_log.h"
#include "../net/tls_client.h"
#include "../night/night_clock.h"
#include "../util/psram_json.h"
#include "../lua/lua_px.h"
#include "../lua/px_sound_host.h"
#include "../viz/visualizer.h"
#include "../web/web.h"
#if defined(AGENT_ENABLED)
#include "../agent/links.h"
#endif

extern WebServer server;
using ns32_radio::ByteRing;

namespace {
// ------------------------------------------------------------ the board (docs/02 of the knowledge base)
const i2s_port_t kPort = I2S_NUM_0;                 // shared with the microphones' ES7210: one of them at a time
const int kMclk = 12, kBclk = 43, kWs = 38, kDout = 21, kAmp = 11;
const int kDmaBufs = 6, kDmaFrames = 256;           // 6 KB of internal RAM, 32 ms
const uint32_t kIdleMs = 4000, kAudioStack = 7168, kNetStack = 5120, kTlsStack = 9216;
const int kVoices = 16;

void *psNew(size_t n) { return heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
void psFree(void *p) { heap_caps_free(p); }
char *psCopy(const char *s) { const size_t n = strlen(s); char *p = (char *)psNew(n + 1); if (p) memcpy(p, s, n); return p; }

// ------------------------------------------------------------ a stream: the net task fills it, the audio task empties it
struct Session {
  ByteRing ring;
  uint8_t *mem = nullptr;
  char *url = nullptr, *request = nullptr, *head = nullptr;   // request: a ready one (Music Assistant, speech), or made from url
  uint32_t ip = 0; uint16_t port = 0; bool tls = false;
  SndFormat fmt = SND_AUTO; uint32_t rate = 48000; uint8_t channels = 2; uint32_t enough = 24576;
  bool radio = false, slim = false, voice = false;
  char name[64] = "", title[164] = "", why[80] = "";          // under s_lock
  std::atomic<bool> stop{false}, eof{false}, go{true}, live{false};
  std::atomic<uint32_t> got{0};
  std::atomic<int> refs{1};
};
void drop(Session *s) {
  if (!s || --s->refs) return;
  psFree(s->mem); psFree(s->url); psFree(s->request); psFree(s->head);
  s->~Session();
  psFree(s);
}
Session *newSession(size_t bytes) {
  void *p = psNew(sizeof(Session));
  if (!p) return nullptr;
  Session *s = new (p) Session;
  s->mem = (uint8_t *)psNew(bytes);
  if (!s->mem) { drop(s); return nullptr; }
  s->ring.init(s->mem, bytes);
  return s;
}

// ------------------------------------------------------------ orders for the audio task, and what it reports
enum Op : uint8_t { STREAM, STREAM_NEXT, STREAM_STOP, VOICE, SONG, SONG_STOP, JINGLE, TONE, QUIET, PAUSE, VOLUME };
struct Cmd { Op op; void *p; size_t n; int a; SndTone t; };
enum Event : uint8_t { EV_HEAD, EV_LINK, EV_STARTED, EV_DECODED, EV_ENDED, EV_STARVED, EV_FAILED };
const int kCmds = 32, kEvents = 32;

struct State {
  Cmd cmd[kCmds]; int cmdIn = 0, cmdOut = 0;
  uint8_t ev[kEvents]; int evIn = 0, evOut = 0;
  int16_t tap[8192 * 2];
  audiodsp::Dsp dsp;
  audiodsp::Frame frame;
  int16_t hop[audiodsp::kHop * 2];
};
State *S = nullptr;
std::mutex s_lock;                                  // orders, events, names; held for a few copies
SndCore *s_core = nullptr;                          // the audio task's while it lives
Session *s_now = nullptr, *s_then = nullptr, *s_say = nullptr;   // under s_lock: what is asked for (each a reference)
char s_song[64] = "";                               // under s_lock

std::atomic<bool> s_wanted{false}, s_clock{false}, s_codec{false}, s_ending{false}, s_silenced{false}, s_gone{true};
std::atomic<uint32_t> s_tapAt{0}, s_playedMs{0}, s_gaps{0}, s_load{0}, s_shed{0}, s_lastMs{0};
std::atomic<bool> s_streaming{false}, s_filling{false}, s_songOn{false}, s_signalOn{false}, s_voiceOn{false}, s_paused{false};
std::atomic<uint32_t> s_songAt{0}, s_songLen{0};
char s_codecName[12] = ""; std::atomic<uint32_t> s_rate{0}, s_kbps{0};
TaskHandle_t s_task = nullptr;
uint32_t s_retryMs = 0, s_stackAudio = 0, s_stackNet = 0, s_costInternal = 0;
bool s_codecMissing = false;

// ------------------------------------------------------------ settings, /sound/config.json; the secrets are never served
struct Config {
  int volume = 40;
  bool screens = false, night = false, ma = true, hourly = false;
  String maHost, name = "NickoScope-Matrix", sayUrl, sayVoice, sayHeader, saySecret;
} C;
std::atomic<int> s_volume{40};
const char *kDir = "/sound", *kConfig = "/sound/config.json", *kStations = "/sound/stations.tsv", *kMusic = "/music";
ns32_radio::StationList s_stations;                 // under s_lock
bool s_saveConfig = false; uint32_t s_saveMs = 0;

bool post(const Cmd &c) {
  if (!S) return false;
  std::lock_guard<std::mutex> g(s_lock);
  if ((S->cmdIn + 1) % kCmds == S->cmdOut) return false;
  S->cmd[S->cmdIn] = c;
  S->cmdIn = (S->cmdIn + 1) % kCmds;
  s_wanted = true;
  return true;
}
void report(Event e) {
  std::lock_guard<std::mutex> g(s_lock);
  if ((S->evIn + 1) % kEvents == S->evOut) return;
  S->ev[S->evIn] = e;
  S->evIn = (S->evIn + 1) % kEvents;
}

bool allowed(SoundBy by, String &why) {
  if (!S) { why = "звука нет"; return false; }
  if (s_codecMissing) { why = "звуковая микросхема не отвечает"; return false; }
  if (by == SOUND_SCREEN && !C.screens) { why = "звуки экранов выключены"; return false; }
#if defined(NIGHT_CLOCK_ENABLED)
  if (by != SOUND_OWNER && !C.night && nightHolds()) { why = "ночью тихо"; return false; }
#endif
  return true;
}

// ------------------------------------------------------------ the net task
struct Fetch {
  Session *s;
  WiFiClient *c = nullptr;
  uint8_t *buf = nullptr;
  explicit Fetch(Session *to) : s(to) {}
  ~Fetch() { shut(); }
  void shut() { if (c) { c->stop(); delete c; c = nullptr; } }
  bool say(const char *why) { std::lock_guard<std::mutex> g(s_lock); strlcpy(s->why, why, sizeof s->why); return false; }
  bool open(const ns32_radio::Url &u) {
    shut();
    if (u.tls) {
      TlsClient *t = new (std::nothrow) TlsClient;
#if defined(AGENT_ENABLED)
      if (t) { t->setCACertBundle(linksRoots()); t->setHandshakeTimeout(15); }
#endif
      c = t;
    } else c = new (std::nothrow) WiFiClient;
    if (!c) return say("не хватило памяти");
    const int ok = s->ip ? c->connect(IPAddress(s->ip >> 24, s->ip >> 16, s->ip >> 8, s->ip), u.port, 8000) : c->connect(u.host.c_str(), u.port, 8000);
    return ok ? true : say("станция не отвечает");
  }
  // up to n bytes; 0: closed; -1: silent for `ms`; -2: told to stop
  int read(uint8_t *p, size_t n, uint32_t ms) {
    const uint32_t t0 = millis();
    for (;;) {
      if (s->stop) return -2;
      const int have = c->available();
      if (have > 0) return c->read(p, n);
      if (!c->connected()) return 0;
      if (millis() - t0 > ms) return -1;
      vTaskDelay(pdMS_TO_TICKS(8));
    }
  }
  void into(const uint8_t *p, size_t n) {
    while (n && !s->stop) {
      const size_t k = s->ring.write(p, n);
      p += k; n -= k;
      if (n) vTaskDelay(pdMS_TO_TICKS(20));
    }
  }
};

enum Result : uint8_t { END, BROKEN, REFUSED };
Result fetchOnce(Fetch &f, ns32_radio::Url u) {
  Session *s = f.s;
  const size_t kBuf = ns32_radio::MAX_HEAD;
  for (int hop = 0; hop < 6; hop++) {
    if (!f.open(u)) return BROKEN;
    if (s->slim) report(EV_LINK);
    const std::string req = s->request ? std::string(s->request) : ns32_radio::request_text(u);
    if (f.c->write((const uint8_t *)req.data(), req.size()) != req.size()) { f.say("связь оборвалась"); return BROKEN; }
    size_t have = 0, head = 0;
    ns32_radio::Head h;
    const uint32_t patience = s->voice ? 60000 : 15000;   // a speech service may have to wake up first
    while (!(head = ns32_radio::parse_head((const char *)f.buf, have, h))) {
      if (have >= kBuf) { f.say("непонятный ответ"); return REFUSED; }
      const int n = f.read(f.buf + have, kBuf - have, patience);
      if (n == -2) return END;
      if (n <= 0) { f.say("станция не отвечает"); return BROKEN; }
      have += n;
    }
    if (s->slim) {
      char *t = (char *)psNew(head + 1);
      if (t) memcpy(t, f.buf, head);
      { std::lock_guard<std::mutex> g(s_lock); psFree(s->head); s->head = t; }
      report(EV_HEAD);
      const uint32_t t0 = millis();
      while (!s->go && !s->stop && millis() - t0 < 10000) vTaskDelay(pdMS_TO_TICKS(5));
      if (s->stop) return END;
    }
    if (h.code >= 300 && h.code < 400 && h.location.size() && !s->slim) {
      const std::string to = ns32_radio::join_url(u, h.location);
      const bool was = u.tls;
      if (!ns32_radio::parse_url(to, u)) { f.say("станция переехала непонятно куда"); return REFUSED; }
      if (u.tls && !was) {                          // this task's stack was made for a plain connection
        std::lock_guard<std::mutex> g(s_lock);
        psFree(s->url); s->url = psCopy(to.c_str());
        return BROKEN;
      }
      continue;
    }
    if (h.code >= 400 || h.code < 200) { char w[48]; snprintf(w, sizeof w, "ответ сервера %d", h.code); f.say(w); return h.code >= 500 ? BROKEN : REFUSED; }
    if (!s->slim && !s->voice && ns32_radio::is_playlist(h.type, u.path)) {
      std::string body((const char *)f.buf + head, have - head), err;
      while (body.size() < 16384) { const int n = f.read(f.buf, kBuf, 5000); if (n <= 0) break; body.append((const char *)f.buf, n); }
      const std::string to = ns32_radio::join_url(u, ns32_radio::playlist_url(body, err));
      if (to.empty() || !ns32_radio::parse_url(to, u)) { f.say(err.find("HLS") != std::string::npos ? "HLS не поддерживается" : "пустой список станции"); return REFUSED; }
      if (u.tls) { std::lock_guard<std::mutex> g(s_lock); psFree(s->url); s->url = psCopy(to.c_str()); return BROKEN; }
      continue;
    }
    const ns32_radio::Codec k = ns32_radio::codec_by_type(h.type);
    if (!s->slim && !s->live) {
      s->fmt = k == ns32_radio::CODEC_AAC ? SND_AAC : k == ns32_radio::CODEC_MP3 ? SND_MP3 : SND_AUTO;
      if (h.kbps) s->enough = h.kbps * 1000 / 8 * 3 / 2;        // a second and a half
      if (s->enough > s->ring.size() / 2) s->enough = s->ring.size() / 2;
      std::lock_guard<std::mutex> g(s_lock);
      if (!s->name[0] && h.name.size()) strlcpy(s->name, h.name.c_str(), sizeof s->name);
    }
    if (!s->live && !s->slim) {                                 // the sound begins: the audio task may have it
      s->refs++;
      s->live = true;
      if (!post({s->voice ? VOICE : STREAM, s, 0, 0, {}})) { drop(s); return REFUSED; }
    }
    ns32_radio::IcyDemux icy;
    icy.begin(s->slim ? 0 : h.metaint);
    const auto sound = [&](const uint8_t *p, size_t n) { s->got += n; f.into(p, n); };
    const auto meta = [&](const std::string &m) {
      const std::string t = ns32_radio::icy_title(m);
      if (t.size()) { std::lock_guard<std::mutex> g(s_lock); strlcpy(s->title, t.c_str(), sizeof s->title); }
    };
    icy.feed(f.buf + head, have - head, sound, meta);
    for (;;) {
      const int n = f.read(f.buf, 1460, s->slim ? 60000 : 15000);
      if (n == -2 || (n == 0 && !s->radio)) return END;
      if (n <= 0) { f.say("связь оборвалась"); return s->radio ? BROKEN : END; }
      icy.feed(f.buf, n, sound, meta);
    }
  }
  f.say("слишком много переадресаций");
  return REFUSED;
}

void netTask(void *arg);
bool startNet(Session *s, bool tls) {
  s->refs++;
  if (xTaskCreatePinnedToCore(netTask, "sndnet", tls ? kTlsStack : kNetStack, s, 3, nullptr, 0) == pdPASS) return true;
  s->refs--;
  std::lock_guard<std::mutex> g(s_lock);
  strlcpy(s->why, "не хватило памяти", sizeof s->why);
  return false;
}
void netTask(void *arg) {
  Session *s = (Session *)arg;
  {
    Fetch f(s);
    f.buf = (uint8_t *)psNew(ns32_radio::MAX_HEAD);
    ns32_radio::Url u, now;
    bool mine = f.buf && (s->ip ? (u.host = "x", u.port = s->port, u.tls = s->tls, true) : ns32_radio::parse_url(s->url, u));
    const bool tls = u.tls;
    for (int tries = 0; mine && !s->stop; tries++) {
      const uint32_t before = s->got;
      const Result r = fetchOnce(f, u);
      f.shut();
      if (r == END || r == REFUSED || s->stop) break;
      if (!s->ip) {
        { std::lock_guard<std::mutex> g(s_lock); ns32_radio::parse_url(s->url, now); }
        if (now.tls && !tls) { if (startNet(s, true)) mine = false; break; }   // goes on in a task with a bigger stack
      }
      if (s->got != before) tries = 0;
      if (s->slim || s->voice ? tries >= 1 : !s->live && tries >= 2) break;
      for (uint32_t w = ns32_radio::backoff_ms(tries), t0 = millis(); !s->stop && millis() - t0 < w;) vTaskDelay(pdMS_TO_TICKS(50));
    }
    psFree(f.buf);
    if (mine) {
      s->eof = true;
      if (s->slim && !s->stop) report(s->got ? EV_DECODED : EV_FAILED);
    }
    s_stackNet = uxTaskGetStackHighWaterMark(nullptr);
  }
  drop(s);
  vTaskDelete(nullptr);
}

// ------------------------------------------------------------ the audio task
bool i2sOpen() {
  i2s_config_t c = {};
  c.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
  c.sample_rate = SndCore::RATE;
  c.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  c.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  c.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  c.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  c.dma_buf_count = kDmaBufs;
  c.dma_buf_len = kDmaFrames;
  c.tx_desc_auto_clear = true;                      // late: silence, not the last 32 ms over and over
  c.mclk_multiple = I2S_MCLK_MULTIPLE_256;
  if (i2s_driver_install(kPort, &c, 0, nullptr) != ESP_OK) return false;
  i2s_pin_config_t p = {};
  p.mck_io_num = kMclk; p.bck_io_num = kBclk; p.ws_io_num = kWs; p.data_out_num = kDout; p.data_in_num = I2S_PIN_NO_CHANGE;
  if (i2s_set_pin(kPort, &p) != ESP_OK) { i2s_driver_uninstall(kPort); return false; }
  return true;
}

struct Audio {                                      // what only the task touches
  Session *now = nullptr, *then = nullptr, *say = nullptr;
  bool begun = false, starved = false;
  void end(Session *&s) { if (s) { s->stop = true; drop(s); s = nullptr; } }
  void stopStream() { s_core->streamStop(); end(now); end(then); begun = false; s_paused = false; }
  bool begin() {
    if (!s_core->stream.open(&now->ring, now->fmt, now->rate, now->channels)) return false;
    begun = false;
    return true;
  }
  void order(Cmd &c) {
    const char *why = "";
    switch (c.op) {
      case STREAM:
        if (((Session *)c.p)->stop) { drop((Session *)c.p); break; }   // something else was asked for meanwhile
        stopStream(); s_core->songStop();
        now = (Session *)c.p;
        begin();
        s_core->streamStart(&now->ring, now->enough);
        s_core->streamPause(c.a != 0); s_paused = c.a != 0;
        break;
      case STREAM_NEXT: end(then); if (now) then = (Session *)c.p; else { c.op = STREAM; order(c); } break;
      case STREAM_STOP: stopStream(); break;
      case VOICE:
        s_core->voiceStop(); end(say);
        say = (Session *)c.p;
        s_core->voice.open(&say->ring, say->fmt, say->rate, say->channels);
        s_core->voiceStart(&say->ring);
        break;
      case SONG: stopStream(); if (!s_core->song((uint8_t *)c.p, c.n, c.a != 0, &why)) dbgLogf("[sound] song: %s\n", why); break;
      case SONG_STOP: s_core->songStop(); break;
      case JINGLE: if (!s_core->jingle((uint8_t *)c.p, c.n, &why)) dbgLogf("[sound] signal: %s\n", why); break;
      case TONE: s_core->tone(c.t); break;
      case QUIET: s_core->stopSignals(); s_core->voiceStop(); end(say); break;
      case PAUSE: s_core->streamPause(c.a != 0); s_core->songPause(c.a != 0); s_paused = c.a != 0; break;
      case VOLUME: s_core->volume(c.a); break;
    }
  }
  void watch() {                                    // after each block
    if (now) {
      s_core->streamLast(now->eof);
      if (!begun && !s_core->streamFilling() && s_core->stream.played()) { begun = true; if (now->slim) report(EV_STARTED); }
      if (begun && s_core->streamFilling() != starved) { starved = !starved; if (starved && now->slim) report(EV_STARVED); }
      if (s_core->streamDone()) {
        if (s_core->stream.bad()) { std::lock_guard<std::mutex> g(s_lock); strlcpy(now->why, s_core->stream.why(), sizeof now->why); }
        const bool slim = now->slim, bad = s_core->stream.bad();
        if (then) {                                 // straight on
          end(now);
          now = then; then = nullptr;
          begin();
          s_core->streamNext(&now->ring);
        } else { stopStream(); if (slim) report(bad ? EV_FAILED : EV_ENDED); }
      }
    }
    if (say) { s_core->voiceLast(say->eof); if (!s_core->voiceOn()) end(say); }
  }
};

void audioTask(void *) {
  static Audio A;                                   // one task at a time; 20 bytes
  int16_t *speaker = (int16_t *)heap_caps_malloc(SndCore::BLOCK * 4, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  const bool up = speaker && i2sOpen();
  if (up) {
    s_clock = true;
    size_t w;
    memset(speaker, 0, SndCore::BLOCK * 4);
    for (const uint32_t t0 = millis(); !s_codec && millis() - t0 < 1500;) i2s_write(kPort, speaker, SndCore::BLOCK * 4, &w, portMAX_DELAY);
    float load = 0;
    uint32_t block = 0;
    s_core->volume(s_volume);
    for (;;) {
      Cmd c;
      for (;;) {
        { std::lock_guard<std::mutex> g(s_lock);
          if (S->cmdOut == S->cmdIn) break;
          c = S->cmd[S->cmdOut]; S->cmdOut = (S->cmdOut + 1) % kCmds; }
        A.order(c);
        s_lastMs = millis();
      }
      const int64_t t0 = esp_timer_get_time();
      const uint32_t at = s_tapAt;
      s_core->render(speaker, S->tap + (at % 8192) * 2, SndCore::BLOCK);
      s_tapAt = at + SndCore::BLOCK;
      A.watch();
      const float us = (float)(esp_timer_get_time() - t0);
      load += (us / (1e6f * SndCore::BLOCK / SndCore::RATE) - load) * .05f;
      if (load > .7f && !(block & 15) && s_core->voices() > 4) { s_core->shed(); s_shed++; }
      if (!(block++ & 15)) {
        s_load = (uint32_t)(load * 1000);
        s_streaming = s_core->streamOn(); s_filling = s_core->streamFilling(); s_songOn = s_core->songOn();
        s_signalOn = s_core->jingleOn(); s_voiceOn = s_core->voiceOn(); s_gaps = s_core->gaps();
        s_playedMs = (uint32_t)(s_core->stream.played() / 48); s_songAt = (uint32_t)(s_core->songAt() * 1000); s_songLen = (uint32_t)(s_core->songLength() * 1000);
        s_rate = s_core->stream.rate(); s_kbps = s_core->stream.kbps(); strlcpy(s_codecName, s_core->stream.codec(), sizeof s_codecName);
      }
      if (!s_core->silent()) s_lastMs = millis();
      if (millis() - s_lastMs > kIdleMs) { std::lock_guard<std::mutex> g(s_lock); if (S->cmdIn == S->cmdOut) { s_wanted = false; break; } }
      i2s_write(kPort, speaker, SndCore::BLOCK * 4, &w, portMAX_DELAY);
    }
    // the amplifier goes first, then the clocks: no thump
    s_ending = true;
    memset(speaker, 0, SndCore::BLOCK * 4);
    for (const uint32_t t0 = millis(); !s_silenced && millis() - t0 < 1500;) i2s_write(kPort, speaker, SndCore::BLOCK * 4, &w, portMAX_DELAY);
    A.stopStream();
    s_clock = false;
    i2s_driver_uninstall(kPort);
  } else {
    dbgLogf("[sound] I2S did not start\n");
    s_wanted = false;
  }
  heap_caps_free(speaker);
  s_streaming = s_filling = s_songOn = s_signalOn = s_voiceOn = false;
  s_load = 0;
  s_stackAudio = uxTaskGetStackHighWaterMark(nullptr);
  s_gone = true;
  vTaskDelete(nullptr);
}

// ------------------------------------------------------------ what is asked for
void letGo(Session *&s) { if (s) { s->stop = true; drop(s); s = nullptr; } }   // under s_lock
void forgetAll() { letGo(s_now); letGo(s_then); s_song[0] = 0; }

uint8_t *readFile(const char *path, size_t max, size_t &n) {
  File f = LittleFS.open(path, "r");
  if (!f || f.isDirectory() || f.size() > max) return nullptr;
  n = f.size();
  uint8_t *p = (uint8_t *)psNew(n + 1);
  if (p && f.read(p, n) != (int)n) { psFree(p); p = nullptr; }
  return p;
}
bool writeFile(const char *path, const uint8_t *p, size_t n) {
  const String tmp = String(path) + ".part";
  File f = LittleFS.open(tmp, "w");
  if (!f) return false;
  const bool ok = f.write(p, n) == n;
  f.close();
  if (!ok) { LittleFS.remove(tmp); return false; }
  return LittleFS.rename(tmp, path);
}
// notes -> MIDI in PSRAM
uint8_t *notesToMid(const char *text, size_t &n, String &why) {
  if (strlen(text) > 12000) { why = "ноты длиннее 12000 знаков"; return nullptr; }
  std::string err;
  const ns32_synth::PsVec<uint8_t> m = ns32_synth::textToSmf(text, err);
  if (m.empty()) { why = String("ноты не разобраны: ") + (err.size() ? err.c_str() : "пусто"); return nullptr; }
  uint8_t *p = (uint8_t *)psNew(m.size());
  if (p) { memcpy(p, m.data(), m.size()); n = m.size(); } else why = "не хватило памяти";
  return p;
}
bool fileName(const char *s) { if (!*s || strlen(s) > 48 || *s == '.') return false; for (; *s; s++) if (!isalnum((uint8_t)*s) && !strchr("._-", *s)) return false; return true; }

// ------------------------------------------------------------ Music Assistant: a SlimProto player, on the loop task
struct Ma : SlimHost {
  Slim slim{*this};
  int fd = -1, udp = -1;
  bool up = false, on = true;
  uint32_t tryMs = 0, sinceMs = 0, rxMs = 0;
  char host[40] = "";
  void close(const char *why) {
    if (fd >= 0) { ::close(fd); if (up) dbgLogf("[sound] Music Assistant: %s\n", why); }
    fd = -1; up = false; tryMs = millis() + 5000;
    std::lock_guard<std::mutex> g(s_lock);
    if (s_now && s_now->slim) { letGo(s_now); letGo(s_then); }
  }
  void slimSend(const uint8_t *p, size_t n) override {
    if (fd >= 0 && ::send(fd, p, n, MSG_DONTWAIT) != (int)n && errno != EAGAIN) close("связь оборвалась");
  }
  uint32_t slimMs() override { return millis(); }
  void slimFetch(uint32_t ip, uint16_t port, bool tls, const std::string &req, SndFormat f, uint32_t rate, uint8_t ch, uint32_t enough, bool hold, bool autostart, bool next) override {
    Session *s = newSession(262144);
    if (!s) { slim.failed(); return; }
    s->slim = true; s->request = psCopy(req.c_str()); s->port = port; s->tls = tls; s->fmt = f; s->rate = rate; s->channels = ch; s->go = !hold;
    s->enough = enough > 65536 ? 65536 : enough < 8192 ? 8192 : enough;
    if (!ip) { const IPAddress a = ipOf(host); ip = (uint32_t)a[0] << 24 | a[1] << 16 | a[2] << 8 | a[3]; }   // 0: the server itself
    s->ip = ip;
    strlcpy(s->name, "Music Assistant", sizeof s->name);
    pausedStart = !autostart;
    { std::lock_guard<std::mutex> g(s_lock);
      if (next && s_now && s_now->slim) { letGo(s_then); s_then = s; } else { forgetAll(); s_now = s; next = false; } }
    isNext = next;
    startNet(s, tls);
    if (!hold) slimGo();
  }
  bool pausedStart = false, isNext = false;
  static IPAddress ipOf(const char *h) { IPAddress a; if (!a.fromString(h)) WiFi.hostByName(h, a); return a; }
  Session *latest() { return s_then && s_then->slim ? s_then : s_now && s_now->slim ? s_now : nullptr; }
  void slimFormat(SndFormat f, uint32_t rate, uint8_t ch) override { std::lock_guard<std::mutex> g(s_lock); if (Session *s = latest()) { s->fmt = f; s->rate = rate; s->channels = ch; } }
  void slimGo() override {
    Session *s;
    { std::lock_guard<std::mutex> g(s_lock); s = latest(); if (!s || s->live) return; s->live = true; s->refs++; }
    if (!post({isNext ? STREAM_NEXT : STREAM, s, 0, pausedStart, {}})) drop(s);
    s->go = true;
  }
  void slimStop() override { bool mine; { std::lock_guard<std::mutex> g(s_lock); mine = s_now && s_now->slim; if (mine) { letGo(s_now); letGo(s_then); } } if (mine) post({STREAM_STOP, nullptr, 0, 0, {}}); }
  void slimPause(bool p) override { if (mine()) post({PAUSE, nullptr, 0, p, {}}); }
  void slimSkip(uint32_t) override {}                // only for groups in step
  void slimVolume(int v) override { if (firstVolume) { firstVolume = false; return; } s_volume = v; C.volume = v; s_saveConfig = true; s_saveMs = millis(); post({VOLUME, nullptr, 0, v, {}}); }
  bool firstVolume = true;                          // the server's memory of it, sent at once: the panel keeps its own
  void slimPower(bool p) override { on = p; }
  void slimStatus(uint32_t &ms, uint32_t &size, uint32_t &used, uint64_t &got) override {
    std::lock_guard<std::mutex> g(s_lock);
    ms = slim.playing() ? (s_playedMs > 32 ? s_playedMs - 32 : 0) : 0; size = 262144; used = 0; got = 0;
    if (Session *s = latest()) { size = s->ring.size(); used = s->ring.used(); got = s->got; }
  }
  bool mine() { std::lock_guard<std::mutex> g(s_lock); return s_now && s_now->slim; }

  void find() {                                     // "who is a server here": the answer's sender is it
    if (udp < 0) {
      udp = ::socket(AF_INET, SOCK_DGRAM, 0);
      if (udp < 0) return;
      const int yes = 1;
      ::setsockopt(udp, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes);
    }
    static const char q[] = "eIPAD\0NAME\0JSON";    // each name and a zero length; the last zero is the string's own
    sockaddr_in to = {};
    to.sin_family = AF_INET; to.sin_port = htons(3483); to.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    ::sendto(udp, q, sizeof q, MSG_DONTWAIT, (sockaddr *)&to, sizeof to);
  }
  void begin() {
    fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return;
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    const IPAddress a = ipOf(host);
    sockaddr_in to = {};
    to.sin_family = AF_INET; to.sin_port = htons(3483); to.sin_addr.s_addr = (uint32_t)a;
    if (::connect(fd, (sockaddr *)&to, sizeof to) != 0 && errno != EINPROGRESS) { close("не соединяется"); return; }
    sinceMs = millis();
  }
  void loop() {
    if (!C.ma || WiFi.status() != WL_CONNECTED) { if (fd >= 0) close("выключено"); return; }
    if (udp >= 0) {
      char b[64]; sockaddr_in from; socklen_t l = sizeof from;
      const int n = ::recvfrom(udp, b, sizeof b, MSG_DONTWAIT, (sockaddr *)&from, &l);
      if (n > 0 && b[0] == 'E' && fd < 0) { strlcpy(host, IPAddress(from.sin_addr.s_addr).toString().c_str(), sizeof host); ::close(udp); udp = -1; begin(); return; }
    }
    if (fd < 0) {
      if ((int32_t)(millis() - tryMs) < 0) return;
      tryMs = millis() + 15000;
      if (C.maHost.length()) { strlcpy(host, C.maHost.c_str(), sizeof host); begin(); } else find();
      return;
    }
    if (!up) {
      fd_set w; FD_ZERO(&w); FD_SET(fd, &w);
      timeval none = {0, 0};
      if (::select(fd + 1, nullptr, &w, nullptr, &none) > 0) {
        int e = 0; socklen_t l = sizeof e;
        ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &l);
        if (e) { close("не отвечает"); return; }
        up = true; rxMs = millis(); firstVolume = true;
        uint8_t mac[6]; WiFi.macAddress(mac);
        slim.hello(mac, C.name.c_str());
        dbgLogf("[sound] Music Assistant at %s\n", host);
      } else if (millis() - sinceMs > 5000) close("не отвечает");
      return;
    }
    uint8_t b[512];
    for (int i = 0; i < 4 && fd >= 0; i++) {
      const int n = ::recv(fd, b, sizeof b, MSG_DONTWAIT);
      if (n == 0) { close("сервер закрыл связь"); return; }
      if (n < 0) { if (errno != EAGAIN && errno != EWOULDBLOCK) close("связь оборвалась"); break; }
      rxMs = millis();
      slim.feed(b, n);
    }
    if (fd >= 0 && millis() - rxMs > 35000) { close("сервер молчит"); return; }
    slim.tick();
  }
  void event(Event e) {
    if (!up) return;
    switch (e) {
      case EV_LINK: slim.connected(); break;
      case EV_HEAD: { std::string h; { std::lock_guard<std::mutex> g(s_lock); if (Session *s = latest()) if (s->head) h = s->head; } if (h.size()) slim.head(h); break; }
      case EV_STARTED: { std::lock_guard<std::mutex> g(s_lock); if (s_then && s_then->live) { drop(s_now); s_now = s_then; s_then = nullptr; } } slim.started(); break;
      case EV_DECODED: slim.decoded(); break;
      case EV_ENDED: { std::lock_guard<std::mutex> g(s_lock); if (s_now && s_now->slim && !s_then) letGo(s_now); } slim.ended(); break;
      case EV_STARVED: slim.starved(); break;
      case EV_FAILED: slim.failed(); break;
    }
  }
  // The panel itself was told to play something else: Music Assistant's queue is paused as by a button.
  void yield() { if (up && slim.playing()) { static const uint8_t b[] = {'B', 'U', 'T', 'N', 0, 0, 0, 8, 0, 0, 0, 0, 0, 2, 0, 0x17}; slimSend(b, sizeof b); } }
} *s_ma = nullptr;

// ------------------------------------------------------------ analysis of what plays, for the visualizer and for pictures
std::atomic<uint32_t> s_levelsMs{0};
uint32_t s_tapSeen = 0, s_packets = 0, s_beats = 0;
SoundLevels s_levels = {};                          // under s_lock
void analyse() {
  const bool sounding = s_streaming || s_songOn || s_signalOn || s_voiceOn;
  const uint32_t at = s_tapAt;
  if (!sounding || (!vizShouldDisplay() && millis() - s_levelsMs > 1500)) { s_tapSeen = at; return; }
  if (at - s_tapSeen > 6000) s_tapSeen = at - audiodsp::kHop;
  for (int k = 0; k < 2 && at - s_tapSeen >= (uint32_t)audiodsp::kHop; k++) {
    for (int i = 0; i < audiodsp::kHop; i++) { const int16_t *p = S->tap + ((s_tapSeen + i) % 8192) * 2; S->hop[2 * i] = p[0]; S->hop[2 * i + 1] = p[1]; }
    s_tapSeen += audiodsp::kHop;
    audiodsp::Frame &f = S->frame;
    if (!S->dsp.processHop(S->hop, f)) continue;
    if (f.packets != s_packets) { s_packets = f.packets; vizIngestMic(f.packet, audiodsp::kPacketLen); }
    std::lock_guard<std::mutex> g(s_lock);
    s_levels.bass = f.bass; s_levels.mid = f.mid; s_levels.treble = f.treble;
    s_levels.level = (f.bass + f.mid + f.treble) / 3;
    s_levels.beat = f.beats != s_beats ? 1 : s_levels.beat * .9f;
    s_beats = f.beats;
    memcpy(s_levels.band, f.level, sizeof s_levels.band);
  }
}

// ------------------------------------------------------------ settings on LittleFS
void loadConfig() {
  size_t n = 0;
  uint8_t *t = readFile(kConfig, 8192, n);
  if (t) {
    JsonDocument d(psramJson());
    if (!deserializeJson(d, (const char *)t, n)) {
      C.volume = constrain(d["volume"] | C.volume, 0, 100);
      C.screens = d["screens"] | C.screens; C.night = d["night"] | C.night; C.ma = d["ma"] | C.ma; C.hourly = d["hourly"] | C.hourly;
      C.maHost = d["maHost"] | ""; C.name = d["name"] | C.name.c_str();
      C.sayUrl = d["sayUrl"] | ""; C.sayVoice = d["sayVoice"] | ""; C.sayHeader = d["sayHeader"] | ""; C.saySecret = d["saySecret"] | "";
    }
    psFree(t);
  }
  s_volume = C.volume;
  t = readFile(kStations, ns32_radio::StationList::MAX_FILE, n);
  if (t) { s_stations.load(std::string((const char *)t, n)); psFree(t); }
}
void saveConfig() {
  JsonDocument d(psramJson());
  d["volume"] = C.volume; d["screens"] = C.screens; d["night"] = C.night; d["ma"] = C.ma; d["hourly"] = C.hourly; d["maHost"] = C.maHost; d["name"] = C.name;
  d["sayUrl"] = C.sayUrl; d["sayVoice"] = C.sayVoice; d["sayHeader"] = C.sayHeader; d["saySecret"] = C.saySecret;
  String s; serializeJson(d, s);
  if (!writeFile(kConfig, (const uint8_t *)s.c_str(), s.length())) dbgLogf("[sound] settings not saved\n");
}
bool saveStations() { std::string t; { std::lock_guard<std::mutex> g(s_lock); t = s_stations.text(); } return writeFile(kStations, (const uint8_t *)t.data(), t.size()); }

// "нов" in "Радио НОВА": letters compared without case, Latin and Russian
unsigned low(const char *&p) {
  unsigned c = (uint8_t)*p++;
  if (c >= 0xC0 && (*p & 0xC0) == 0x80) { c = (c & 0x1F) << 6 | (*p++ & 0x3F); if (c >= 0x410 && c <= 0x42F) c += 32; if (c == 0x401 || c == 0x451) c = 0x435; return c; }
  return c >= 'A' && c <= 'Z' ? c + 32 : c;
}
bool has(const char *text, const char *part) {
  if (!*part) return false;
  for (const char *t = text; *t;) {
    const char *a = t, *b = part;
    while (*b && *a) { const char *a0 = a, *b0 = b; if (low(a) != low(b)) { a = a0; b = b0; break; } }
    if (!*b) return true;
    low(t);
  }
  return false;
}
}  // namespace

// ============================================================ the interface
bool soundUrl(const char *url, const char *name, SoundBy by, String &why) {
  if (!allowed(by, why)) return false;
  ns32_radio::Url u;
  if (!ns32_radio::parse_url(url, u)) { why = "адрес не подходит"; return false; }
  Session *s = newSession(262144);
  if (!s) { why = "не хватило памяти"; return false; }
  s->url = psCopy(url); s->radio = true;
  if (name) strlcpy(s->name, name, sizeof s->name);
  if (s_ma) s_ma->yield();
  { std::lock_guard<std::mutex> g(s_lock); forgetAll(); s_now = s; }
  post({STREAM_STOP, nullptr, 0, 0, {}}); post({SONG_STOP, nullptr, 0, 0, {}});
  if (!startNet(s, u.tls)) { why = "не хватило памяти"; return false; }
  return true;
}

bool soundSong(const char *file, bool loop, SoundBy by, String &why) {
  if (!allowed(by, why)) return false;
  if (!fileName(file)) { why = "нет такой песни"; return false; }
  size_t n = 0;
  uint8_t *p = readFile((String(kMusic) + "/" + file).c_str(), 524288, n);
  if (!p) { why = "нет такой песни"; return false; }
  if (String(file).endsWith(".mml")) { uint8_t *m = notesToMid((const char *)p, n, why); psFree(p); if (!m) return false; p = m; }
  if (s_ma) s_ma->yield();
  { std::lock_guard<std::mutex> g(s_lock); forgetAll(); strlcpy(s_song, file, sizeof s_song); }
  if (post({SONG, p, n, loop, {}})) return true;
  psFree(p); why = "панель занята";
  return false;
}

bool soundNotes(const char *text, bool loop, SoundBy by, String &why) {
  if (!allowed(by, why)) return false;
  size_t n = 0;
  uint8_t *p = notesToMid(text, n, why);
  if (!p) return false;
  if (s_ma) s_ma->yield();
  { std::lock_guard<std::mutex> g(s_lock); forgetAll(); strlcpy(s_song, "мелодия", sizeof s_song); }
  if (post({SONG, p, n, loop, {}})) return true;
  psFree(p); why = "панель занята";
  return false;
}

bool soundSignal(const char *what, SoundBy by, String &why) {
  if (!allowed(by, why)) return false;
  for (const SoundSignal &k : kSignals) if (!strcmp(k.name, what)) { what = k.notes; break; }
  size_t n = 0;
  uint8_t *p = notesToMid(what, n, why);
  if (!p) return false;
  if (post({JINGLE, p, n, 0, {}})) return true;
  psFree(p); why = "панель занята";
  return false;
}

bool soundTone(const SndTone &t) {
  String why;
  static std::atomic<uint32_t> from{0}, many{0};     // a script in a hurry: 30 a second at the most
  if (!allowed(SOUND_SCREEN, why)) return false;
  if (millis() - from > 1000) { from = millis(); many = 0; }
  if (++many > 30) return false;
  return post({TONE, nullptr, 0, 0, t});
}

bool soundSay(const char *text, SoundBy by, String &why) {
  if (!allowed(by, why)) return false;
  if (!C.sayUrl.length()) { why = "служба озвучки не настроена: адрес на странице /sound"; return false; }
  ns32_radio::Url u;
  if (!ns32_radio::parse_url(C.sayUrl.c_str(), u)) { why = "адрес озвучки не подходит"; return false; }
  JsonDocument d(psramJson());
  d["model"] = "tts-1"; d["input"] = text; d["response_format"] = "wav";
  if (C.sayVoice.length()) d["voice"] = C.sayVoice;
  String body; serializeJson(d, body);
  String r = String("POST ") + u.path.c_str() + " HTTP/1.0\r\nHost: " + u.host.c_str() + "\r\nContent-Type: application/json\r\nContent-Length: " + body.length() + "\r\nConnection: close\r\n";
  if (C.sayHeader.length() && C.saySecret.length()) r += C.sayHeader + ": " + C.saySecret + "\r\n";
  r += "\r\n" + body;
  Session *s = newSession(262144);
  if (!s) { why = "не хватило памяти"; return false; }
  s->voice = true; s->url = psCopy(C.sayUrl.c_str()); s->request = psCopy(r.c_str());
  { std::lock_guard<std::mutex> g(s_lock); letGo(s_say); s_say = s; }
  if (startNet(s, u.tls)) return true;
  why = "не хватило памяти";
  return false;
}

bool soundFind(const char *what, SoundBy by, String &why) {
  std::string url, name;
  { std::lock_guard<std::mutex> g(s_lock);
    for (size_t i = 0; i < s_stations.size() && url.empty(); i++) if (has(s_stations.at(i).name.c_str(), what)) { url = s_stations.at(i).url; name = s_stations.at(i).name; } }
  if (url.size()) return soundUrl(url.c_str(), name.c_str(), by, why);
  File d = LittleFS.open(kMusic);
  String found;
  while (File f = d ? d.openNextFile() : File()) { String n = f.name(), plain = n; plain.replace("_", " "); if (!n.endsWith(".part") && (has(n.c_str(), what) || has(plain.c_str(), what))) { found = n; break; } }
  if (found.length()) return soundSong(found.c_str(), false, by, why);
  why = "нет такой станции или песни";
  return false;
}

void soundStop() {
  if (s_ma) s_ma->yield();
  { std::lock_guard<std::mutex> g(s_lock); forgetAll(); letGo(s_say); }
  if (s_gone) return;
  post({STREAM_STOP, nullptr, 0, 0, {}}); post({SONG_STOP, nullptr, 0, 0, {}}); post({QUIET, nullptr, 0, 0, {}});
}
void soundQuiet() { { std::lock_guard<std::mutex> g(s_lock); letGo(s_say); } if (!s_gone) post({QUIET, nullptr, 0, 0, {}}); }
void soundPause(bool on) { if (!s_gone) post({PAUSE, nullptr, 0, on, {}}); }
void soundVolume(int v) {
  v = constrain(v, 0, 100);
  s_volume = v; C.volume = v; s_saveMs = millis(); s_saveConfig = true;
  if (!s_gone) post({VOLUME, nullptr, 0, v, {}});
}
int soundVolumeNow() { return s_volume; }

bool soundSave(const char *name, const char *notes, String &why) {
  const String f = String(name) + ".mml";
  if (!fileName(f.c_str())) { why = "имя латиницей, цифры, - и _"; return false; }
  size_t n = 0;
  uint8_t *p = notesToMid(notes, n, why);
  if (!p) return false;
  psFree(p);
  if (!writeFile((String(kMusic) + "/" + f).c_str(), (const uint8_t *)notes, strlen(notes))) { why = "не записалось"; return false; }
  return true;
}

bool soundHoldsI2s() { return !s_gone || s_wanted; }

bool soundTap(int16_t *lr, int n) {
  if (!S || s_gone || !(s_streaming || s_songOn || s_signalOn || s_voiceOn)) return false;
  if (n > 4096) n = 4096;
  const uint32_t from = s_tapAt - n;
  for (int i = 0; i < n; i++) { const int16_t *p = S->tap + ((from + i) % 8192) * 2; lr[2 * i] = p[0]; lr[2 * i + 1] = p[1]; }
  return true;
}
bool soundLevels(SoundLevels &out) {
  s_levelsMs = millis();
  if (!S || s_gone) return false;
  std::lock_guard<std::mutex> g(s_lock);
  out = s_levels;
  return s_streaming || s_songOn || s_signalOn || s_voiceOn;
}

void soundBrief(String &o) {
  std::lock_guard<std::mutex> g(s_lock);
  if (s_now) { o = s_now->slim ? "играет Music Assistant" : String(s_now->eof && !s_streaming ? "не играет станция " : "играет станция ") + s_now->name; if (s_now->title[0]) o += String(", ") + s_now->title; if (s_now->why[0] && !s_streaming) o += String(" (") + s_now->why + ")"; }
  else if (s_songOn) o = String("играет песня ") + s_song;
  else o = "молчит";
  if (s_paused) o += ", пауза";
  o += String("; громкость ") + s_volume;
}

void soundJson(JsonObject o) {
  std::lock_guard<std::mutex> g(s_lock);
  o["volume"] = (int)s_volume; o["paused"] = (bool)s_paused;
  o["kind"] = s_now ? s_now->slim ? "ma" : "radio" : s_songOn ? "song" : "";
  if (s_now) {
    o["name"] = s_now->name; o["title"] = s_now->title; o["why"] = s_now->why; o["wait"] = !s_streaming || s_filling;
    o["codec"] = s_codecName; o["rate"] = (uint32_t)s_rate; o["kbps"] = (uint32_t)s_kbps; o["at"] = s_playedMs / 1000; o["buffer"] = s_now->ring.used();
  } else if (s_songOn) { o["name"] = s_song; o["at"] = s_songAt / 1000; o["length"] = s_songLen / 1000; }
  o["signal"] = (bool)s_signalOn; o["speech"] = (bool)s_voiceOn;
  o["on"] = !s_gone; o["codecMissing"] = s_codecMissing; o["load"] = s_load / 10.0f; o["gaps"] = (uint32_t)s_gaps; o["shed"] = (uint32_t)s_shed;
  o["stackAudio"] = s_stackAudio; o["stackNet"] = s_stackNet; o["internalCost"] = s_costInternal;
  JsonObject m = o["ma"].to<JsonObject>();
  m["on"] = C.ma; m["up"] = s_ma && s_ma->up; m["host"] = s_ma ? s_ma->host : ""; m["set"] = C.maHost; m["name"] = C.name;
  o["screens"] = C.screens; o["night"] = C.night; o["hourly"] = C.hourly;
  o["sayUrl"] = C.sayUrl; o["sayVoice"] = C.sayVoice; o["sayHeader"] = C.sayHeader; o["sayKey"] = C.saySecret.length() > 0;
}
void soundNames(JsonObject o) {
  JsonArray st = o["stations"].to<JsonArray>();
  { std::lock_guard<std::mutex> g(s_lock);
    for (size_t i = 0; i < s_stations.size(); i++) { JsonObject x = st.add<JsonObject>(); x["url"] = s_stations.at(i).url; x["name"] = s_stations.at(i).name; x["info"] = s_stations.at(i).info; } }
  JsonArray so = o["songs"].to<JsonArray>();
  File d = LittleFS.open(kMusic);
  while (File f = d ? d.openNextFile() : File()) if (!String(f.name()).endsWith(".part")) { JsonObject x = so.add<JsonObject>(); x["file"] = String(f.name()); x["bytes"] = f.size(); }
  JsonArray si = o["signals"].to<JsonArray>();
  for (const SoundSignal &k : kSignals) { JsonObject x = si.add<JsonObject>(); x["name"] = k.name; x["title"] = k.title; x["notes"] = k.notes; }
}

// ============================================================ behind snd.* of a script
static int luaPlay(const char *s) { String why; return soundSignal(s, SOUND_SCREEN, why); }
static int luaTone(int w, float a, float b, float sec, float v, float pan) { return soundTone({(SndWave)w, a, b, sec, v, pan}); }
static void luaStop() { soundQuiet(); }
static int luaLevels(float o[5], float band[32]) {
  SoundLevels l;
  if (!soundLevels(l)) return 0;
  o[0] = l.level; o[1] = l.bass; o[2] = l.mid; o[3] = l.treble; o[4] = l.beat;
  memcpy(band, l.band, sizeof l.band);
  return 1;
}
static int luaTap(int16_t *lr, int n) { return soundTap(lr, n); }
static const PxSndHost kLuaHost = {luaPlay, luaTone, luaStop, luaLevels, luaTap};

// ============================================================ setup and loop
void soundBegin() {
  pinMode(kAmp, OUTPUT);
  digitalWrite(kAmp, LOW);                           // quiet from the first moment, whatever follows
  S = (State *)psNew(sizeof(State));
  void *c = psNew(sizeof(SndCore)), *m = psNew(sizeof(Ma));
  if (!S || !c || !m) { S = nullptr; return; }
  new (&S->dsp) audiodsp::Dsp;
  new (&S->frame) audiodsp::Frame;
  s_core = new (c) SndCore(psNew, psFree);
  s_ma = new (m) Ma;
  if (!s_core->begin(kVoices) || !S->dsp.begin(psNew)) { S = nullptr; dbgLogf("[sound] no memory\n"); return; }
  if (!LittleFS.exists(kDir)) LittleFS.mkdir(kDir);
  if (!LittleFS.exists(kMusic)) LittleFS.mkdir(kMusic);
  loadConfig();
  s_ma->tryMs = millis() + 8000;
}
__attribute__((constructor)) static void behindLua() { luaSndHost = &kLuaHost; }

void soundLoop() {
  if (!S) return;
  // the task, and the codec round it
  if (s_task && s_gone) { s_task = nullptr; s_clock = false; }
  if (!s_task && s_wanted && !s_codecMissing && (int32_t)(millis() - s_retryMs) >= 0 && !audioI2sBusy()) {
    s_gone = false; s_codec = false; s_ending = false; s_silenced = false; s_lastMs = millis();
    const size_t before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    if (xTaskCreatePinnedToCore(audioTask, "sound", kAudioStack, nullptr, 4, &s_task, 1) != pdPASS) {
      s_task = nullptr; s_gone = true; s_retryMs = millis() + 3000;
      dbgLogf("[sound] no memory for the task\n");
    } else s_costInternal = before - heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  }
  if (s_task && s_clock && !s_codec && !s_ending) {
    if (es8311::begin()) { es8311::mute(false); digitalWrite(kAmp, HIGH); }
    else { s_codecMissing = true; dbgLogf("[sound] no ES8311 answers at 0x18\n"); }
    s_codec = true;                                  // without it the task plays on for the pictures, and nobody hears
  }
  if (s_ending && !s_silenced) { digitalWrite(kAmp, LOW); es8311::end(); s_silenced = true; }
  s_ma->loop();
  for (int i = 0; i < 8; i++) {
    uint8_t e;
    { std::lock_guard<std::mutex> g(s_lock); if (S->evOut == S->evIn) break; e = S->ev[S->evOut]; S->evOut = (S->evOut + 1) % kEvents; }
    s_ma->event((Event)e);
  }
  { std::lock_guard<std::mutex> g(s_lock); if (s_say && s_say->eof && !s_voiceOn) letGo(s_say); }
  analyse();
  if (s_saveConfig && millis() - s_saveMs > 3000) { s_saveConfig = false; saveConfig(); }
  if (C.hourly) {                                    // the hour struck, as many times as it is
    static int last = -1;
    struct tm t;
    if (getLocalTime(&t, 0) && t.tm_hour != last) {
      const bool first = last < 0;
      last = t.tm_hour;
      if (!first && t.tm_min == 0) { String n = "t60 @15 o4 l2 v100 [c]" + String((t.tm_hour + 11) % 12 + 1), why; soundSignal(n.c_str(), SOUND_TIMER, why); }
    }
  }
}

// ============================================================ the page
static void answer(bool ok, const String &why = "") {
  JsonDocument d(psramJson());
  d["success"] = ok;
  if (!ok) d["error"] = why;
  soundJson(d["state"].to<JsonObject>());
  String s; serializeJson(d, s);
  server.send(ok ? 200 : 400, "application/json", s);
}
static void handle() {
  if (webOriginForeign()) { server.send(403, "application/json", "{\"success\":false,\"error\":\"foreign\"}"); return; }
  JsonDocument d(psramJson());
  if (!S || deserializeJson(d, server.arg("plain"))) { server.send(400, "application/json", "{\"success\":false,\"error\":\"bad request\"}"); return; }
  const char *op = d["op"] | "";
  String why;
  bool ok = true;
  if (!strcmp(op, "url")) ok = soundUrl(d["url"] | "", d["name"] | (const char *)nullptr, SOUND_OWNER, why);
  else if (!strcmp(op, "song")) ok = soundSong(d["file"] | "", d["loop"] | false, SOUND_OWNER, why);
  else if (!strcmp(op, "notes")) ok = soundNotes(d["text"] | "", d["loop"] | false, SOUND_OWNER, why);
  else if (!strcmp(op, "signal")) ok = soundSignal(d["name"] | "", SOUND_OWNER, why);
  else if (!strcmp(op, "say")) ok = soundSay(d["text"] | "", SOUND_OWNER, why);
  else if (!strcmp(op, "stop")) soundStop();
  else if (!strcmp(op, "pause")) soundPause(d["on"] | true);
  else if (!strcmp(op, "volume")) soundVolume(d["value"] | 40);
  else if (!strcmp(op, "save")) ok = soundSave(d["name"] | "", d["text"] | "", why);
  else if (!strcmp(op, "erase")) { const char *f = d["file"] | ""; ok = fileName(f) && LittleFS.remove(String(kMusic) + "/" + f); why = "нет такой песни"; }
  else if (!strcmp(op, "keep")) {                    // a station among the favourites, or out of them
    ns32_radio::Station st;
    ok = ns32_radio::StationList::parse(std::string(d["url"] | "") + "\t" + (d["name"] | "") + "\t" + (d["info"] | ""), st);
    if (ok) { std::lock_guard<std::mutex> g(s_lock); if (d["out"] | false) { const int i = s_stations.find(st.url); ok = i >= 0 && s_stations.del(i); } else ok = s_stations.add(st); }
    why = "станция не подходит или список полон";
    if (ok) ok = saveStations();
  }
  else if (!strcmp(op, "set")) {
    if (d["screens"].is<bool>()) C.screens = d["screens"];
    if (d["night"].is<bool>()) C.night = d["night"];
    if (d["hourly"].is<bool>()) C.hourly = d["hourly"];
    if (d["ma"].is<bool>()) C.ma = d["ma"];
    if (d["maHost"].is<const char *>()) { C.maHost = d["maHost"].as<const char *>(); s_ma->close("новый адрес"); s_ma->tryMs = millis(); }
    if (d["name"].is<const char *>() && strlen(d["name"])) C.name = d["name"].as<const char *>();
    if (d["sayUrl"].is<const char *>()) {
      const String u = d["sayUrl"].as<const char *>();
      if (u != C.sayUrl) C.saySecret = "";           // a key belongs to its address
      C.sayUrl = u;
    }
    if (d["sayVoice"].is<const char *>()) C.sayVoice = d["sayVoice"].as<const char *>();
    if (d["sayHeader"].is<const char *>()) C.sayHeader = d["sayHeader"].as<const char *>();
    if (d["saySecret"].is<const char *>() && strlen(d["saySecret"])) C.saySecret = d["saySecret"].as<const char *>();
    if (C.sayHeader.indexOf('\n') >= 0 || C.sayHeader.indexOf('\r') >= 0 || C.saySecret.indexOf('\n') >= 0 || C.saySecret.indexOf('\r') >= 0) { C.sayHeader = C.saySecret = ""; ok = false; why = "в ключе перевод строки"; }
    s_saveConfig = true; s_saveMs = millis();
  }
  else if (!strcmp(op, "names")) { JsonDocument n(psramJson()); n["success"] = true; soundNames(n.as<JsonObject>()); String s; serializeJson(n, s); server.send(200, "application/json", s); return; }
  else { ok = false; why = "bad op"; }
  answer(ok, why);
}
// A song from the browser: a file of a form, straight to the flash.
static File s_up; static String s_upName, s_upWhy; static size_t s_upSize = 0;
static void upload() {
  HTTPUpload &u = server.upload();
  const String part = String(kMusic) + "/.part";
  if (u.status == UPLOAD_FILE_START) {
    s_upWhy = ""; s_upSize = 0; s_upName = u.filename;
    if (webOriginForeign()) s_upWhy = "foreign";
    else if (!fileName(s_upName.c_str()) || !(s_upName.endsWith(".mid") || s_upName.endsWith(".mml"))) s_upWhy = "нужен файл .mid или .mml, имя латиницей";
    else if (!(s_up = LittleFS.open(part, "w"))) s_upWhy = "не записывается";
  } else if (u.status == UPLOAD_FILE_WRITE && !s_upWhy.length()) {
    s_upSize += u.currentSize;
    if (s_upSize > 524288) s_upWhy = "больше 512 КБ";
    else if (s_up.write(u.buf, u.currentSize) != u.currentSize) s_upWhy = "не хватило места";
  } else if (u.status == UPLOAD_FILE_END || u.status == UPLOAD_FILE_ABORTED) {
    if (s_up) s_up.close();
    if (u.status == UPLOAD_FILE_ABORTED) s_upWhy = "прервано";
    if (!s_upWhy.length() && s_upName.endsWith(".mid")) {
      size_t n = 0; uint8_t *p = readFile(part.c_str(), 524288, n);
      ns32_synth::SmfPlayer t;
      if (!p || !t.load(p, n, 48000, true)) s_upWhy = "это не MIDI";
    }
    if (s_upWhy.length()) LittleFS.remove(part); else if (!LittleFS.rename(part, String(kMusic) + "/" + s_upName)) s_upWhy = "не записалось";
  }
}
void soundWebBegin() {
  server.on("/sound", HTTP_GET, []() { server.send_P(200, "text/html; charset=utf-8", kSoundPage); });
  server.on("/api/sound", HTTP_GET, []() { if (S) answer(true); else server.send(503, "application/json", "{\"success\":false,\"error\":\"no sound\"}"); });
  server.on("/api/sound", HTTP_POST, handle);
  server.on("/api/sound/upload", HTTP_POST, []() { answer(!s_upWhy.length(), s_upWhy); }, upload);
}
#endif
