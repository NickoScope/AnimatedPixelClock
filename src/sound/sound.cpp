// See sound.h.
#include "sound.h"
#if defined(SOUND_ENABLED)
#include <Arduino.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <algorithm>
#include <atomic>
#include <driver/i2s.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <functional>
#include <lwip/sockets.h>
#include <mml.h>
#include <mutex>
#include <new>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include "es8311.h"
#include "motif.h"
#include "radio_proto.h"
#include "signals.h"
#include "slim.h"
#include "sound_page.h"
#include "speakers.h"
#include "station_list.h"
#include "voice_in.h"
#include "../audio/audio_dsp.h"
#include "../chimes/chimes_score.h"
#include "../audio/audio_mic.h"
#include "../debug/dbg_log.h"
#include "../net/tls_client.h"
#include "../night/night_clock.h"
#include "../sdfiles/sd_files.h"
#include "../util/psram_json.h"
#include "../lua/lua_px.h"
#include "../lua/px_sound_host.h"
#include "../lua/lua_effects.h"
#if defined(XIAO_LINK_ENABLED)
#include "../link/link.h"
#include "../link/pipe.h"
#include "../link/link_proto.h"
#endif
#include "../viz/visualizer.h"
#include "../web/web.h"
#include "../weather/weather.h"
#if defined(AGENT_ENABLED)
#include "../agent/links.h"
#include "../agent/agent.h"
#include "nc_mem.h"
#endif

extern WebServer server;
using ns32_radio::ByteRing;

namespace {
// ------------------------------------------------------------ the board (docs/02 of the knowledge base)
const i2s_port_t kPort = I2S_NUM_0;                 // shared with the microphones' ES7210: one of them at a time
const int kMclk = 12, kBclk = 43, kWs = 38, kDout = 21, kAmp = 11;
const int kDmaBufs = 5, kDmaFrames = 240;           // 4.8 KB of internal RAM, 25 ms: a frame of AAC+ takes 18
const uint32_t kPauseMs = 120000;                   // after that the stream is let go, and Music Assistant starts it anew
const uint32_t kIdleMs = 4000, kAudioStack = 3328, kNetStack = 3328, kTlsStack = 9216;   // used at the most: 1.6, 2.3 KB (twin, 2026-12-27)
const int kVoices = 16;

const uint32_t kTap = 65536;                        // frames of stereo kept: 1.4 s, so a slow card loses nothing of a recording

void *psNew(size_t n) { return heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
void psFree(void *p) { heap_caps_free(p); }
char *psCopy(const char *s) { const size_t n = strlen(s); char *p = (char *)psNew(n + 1); if (p) memcpy(p, s, n); return p; }

// ------------------------------------------------------------ a stream: the net task fills it, the audio task empties it
struct Session {
  ByteRing ring;
  uint8_t *mem = nullptr;
  char *path = nullptr;                                       // a file of the card instead of an address
  char *url = nullptr, *request = nullptr, *head = nullptr;   // request: a ready one (Music Assistant, speech), or made from url
  uint32_t ip = 0; uint16_t port = 0; bool tls = false;
  SndFormat fmt = SND_AUTO; uint32_t rate = 48000; uint8_t channels = 2; uint32_t enough = 24576;
  bool radio = false, slim = false, voice = false;
  char name[64] = "", title[164] = "", why[80] = "";          // under s_lock
  std::atomic<bool> stop{false}, eof{false}, go{true}, live{false};
  std::atomic<bool> keep{false};                              // write the bytes down as they come
  char kept[96] = "";                                         // where; the net task's
  std::atomic<uint32_t> got{0};
  std::atomic<int> refs{1};
  uint32_t id = 0;
};
void drop(Session *s) {
  if (!s || --s->refs) return;
  psFree(s->mem); psFree(s->path); psFree(s->url); psFree(s->request); psFree(s->head);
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
  static std::atomic<uint32_t> ids{0};
  s->id = ++ids;
  return s;
}

// ------------------------------------------------------------ orders for the audio task, and what it reports
enum Op : uint8_t { STREAM, STREAM_NEXT, STREAM_STOP, VOICE, SONG, SONG_STOP, JINGLE, TONE, NOTE, CHIME, QUIET, PAUSE, VOLUME, HUSH, BANK, INSTRUMENT };
struct Cmd { Op op; void *p; size_t n; int a; SndTone t; };
enum Event : uint8_t { EV_HEAD, EV_LINK, EV_STARTED, EV_DECODED, EV_ENDED, EV_STARVED, EV_FAILED, EV_READ, EV_NEXT, EV_DONE };   // the last three: of a file
const int kCmds = 32, kEvents = 32;

struct State {
  Cmd cmd[kCmds]; int cmdIn = 0, cmdOut = 0;
  uint8_t ev[kEvents]; int evIn = 0, evOut = 0;
  int16_t tap[kTap * 2];
  audiodsp::Dsp dsp;
  audiodsp::Frame frame;
  int16_t hop[audiodsp::kHop * 2];
};
State *S = nullptr;
std::mutex s_lock;                                  // orders, events, names; held for a few copies
SndCore *s_core = nullptr;                          // the audio task's while it lives
std::atomic<bool> s_listening{false}, s_fresh{false};       // s_fresh: something was started since the fade began
char *s_backUrl = nullptr; char s_backName[64] = "";  // under s_lock: a station that made room for speech and comes back
std::atomic<int> s_nets{0};                         // net tasks alive
Session *s_start = nullptr;                         // under s_lock: waits for the one before it to be gone
Session *s_now = nullptr, *s_then = nullptr, *s_say = nullptr;   // under s_lock: what is asked for (each a reference)
char s_song[64] = "";                               // under s_lock

std::atomic<bool> s_wanted{false}, s_clock{false}, s_codec{false}, s_ending{false}, s_silenced{false}, s_gone{true};
std::atomic<uint32_t> s_tapAt{0}, s_playedMs{0}, s_gaps{0}, s_load{0}, s_shed{0}, s_lastMs{0};
std::atomic<bool> s_screens{false};      // what plays was started by a screen
std::atomic<bool> s_streaming{false}, s_filling{false}, s_songOn{false}, s_signalOn{false}, s_voiceOn{false}, s_paused{false};
std::atomic<uint32_t> s_songAt{0}, s_songLen{0};
char s_codecName[12] = ""; std::atomic<uint32_t> s_rate{0}, s_kbps{0};
TaskHandle_t s_task = nullptr;
uint32_t s_retryMs = 0, s_stackAudio = 0, s_stackNet = 0, s_costInternal = 0;
bool s_codecMissing = false;

// ------------------------------------------------------------ settings, /sound/config.json; the secrets are never served
struct Config {
  int volume = 40;
  uint8_t look = 0;                                 // of the radio on the screen
  bool screens = false, night = false, ma = true, hourly = false, speak = true, quarters = true;
  int clock = 0;                                    // of chimes::kClocks. speak: once there is a voice
  String maHost, name = "NickoScope-Matrix", sayUrl, sayVoice, sayHeader, saySecret, hearUrl, hearHeader, hearSecret;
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
  if (c.op == STREAM || c.op == SONG) s_fresh = true;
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
  TlsClient *c = nullptr;                          // https; a plain address has the bare socket: WiFiClient keeps 1.4 KB of internal RAM to itself
  int fd = -1;
  uint8_t *buf = nullptr;
  explicit Fetch(Session *to) : s(to) {}
  ~Fetch() { shut(); keepEnd(); }
  void shut() { if (c) { c->stop(); delete c; c = nullptr; } if (fd >= 0) { ::close(fd); fd = -1; } }
  bool say(const char *why) { std::lock_guard<std::mutex> g(s_lock); strlcpy(s->why, why, sizeof s->why); return false; }
  bool open(const ns32_radio::Url &u) {
    shut();
    IPAddress a(s->ip >> 24, s->ip >> 16, s->ip >> 8, s->ip);
    if (u.tls) {
      c = new (std::nothrow) TlsClient(false);      // the station's own
      if (!c) return say("не хватило памяти");
#if defined(AGENT_ENABLED)
      c->setCACertBundle(linksRoots());
#endif
      c->setHandshakeTimeout(15);
      return (s->ip ? c->connect(a, u.port, 8000) : c->connect(u.host.c_str(), u.port, 8000)) ? true : say("станция не отвечает");
    }
    if (!s->ip && !WiFi.hostByName(u.host.c_str(), a)) return say("адрес станции не находится");
    fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return say("не хватило памяти");
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    sockaddr_in to = {};
    to.sin_family = AF_INET; to.sin_port = htons(u.port); to.sin_addr.s_addr = (uint32_t)a;
    if (::connect(fd, (sockaddr *)&to, sizeof to) != 0 && errno != EINPROGRESS) return say("станция не отвечает");
    for (const uint32_t t0 = millis(); !s->stop && millis() - t0 < 8000;) {
      fd_set w; FD_ZERO(&w); FD_SET(fd, &w);
      timeval t = {0, 200000};
      if (::select(fd + 1, nullptr, &w, nullptr, &t) <= 0) continue;
      int e = 0; socklen_t l = sizeof e;
      ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &l);
      return e ? say("станция не отвечает") : true;
    }
    return say("станция не отвечает");
  }
  bool send(const std::string &t) {
    if (c) return c->write((const uint8_t *)t.data(), t.size()) == t.size();
    size_t at = 0;
    for (const uint32_t t0 = millis(); at < t.size() && !s->stop && millis() - t0 < 8000;) {
      const int k = ::send(fd, t.data() + at, t.size() - at, 0);
      if (k > 0) at += k; else if (errno == EAGAIN || errno == EWOULDBLOCK) vTaskDelay(pdMS_TO_TICKS(10)); else return false;
    }
    return at == t.size();
  }
  // up to n bytes; 0: closed; -1: silent for `ms`; -2: told to stop
  int read(uint8_t *p, size_t n, uint32_t ms) {
    const uint32_t t0 = millis();
    for (;;) {
      if (s->stop) return -2;
      if (c) {
        if (c->available() > 0) return c->read(p, n);
        if (!c->connected()) return 0;
      } else {
        const int k = ::recv(fd, p, n, 0);
        if (k >= 0) return k;
        if (errno != EAGAIN && errno != EWOULDBLOCK) return 0;
      }
      if (millis() - t0 > ms) return -1;
      if (c) { vTaskDelay(pdMS_TO_TICKS(8)); continue; }
      fd_set r; FD_ZERO(&r); FD_SET(fd, &r);         // taken the moment it comes: what waits here waits in Wi-Fi's own buffers
      timeval t = {0, 50000};
      ::select(fd + 1, &r, nullptr, nullptr, &t);
    }
  }
  FILE *rec = nullptr, *titles = nullptr;
  uint32_t recFrom = 0;
  void keep(const uint8_t *p, size_t n);
  void keepTitle(const char *t) { if (titles) { const uint32_t sec = (millis() - recFrom) / 1000; fprintf(titles, "%u:%02u  %s\n", (unsigned)(sec / 60), (unsigned)(sec % 60), t); fflush(titles); } }
  void keepEnd() { if (rec) fclose(rec); if (titles) fclose(titles); rec = titles = nullptr; }
  void into(const uint8_t *p, size_t n) {
    while (n && !s->stop) {
      const size_t k = s->ring.write(p, n);
      p += k; n -= k;
      if (n) vTaskDelay(pdMS_TO_TICKS(20));
    }
  }
};

// /records/2026-12-27_0130_name.ext on the card; the folder made. False: no card.
bool recordName(char *to, size_t n, const char *name, const char *ext) {
#if defined(AGENT_ENABLED)
  if (!sdCardIn()) return false;
  mkdir((String(sdRoot()) + "/records").c_str(), 0755);
  char plain[40]; int k = 0;
  for (const char *c = name; *c && k < 38; c++) { const uint8_t u = *c; plain[k++] = u < 0x20 || strchr(" \\/:*?\"<>|.,", u) ? '_' : u; }
  plain[k] = 0;
  plain[nc::utf8_cut(plain, k, 37)] = 0;                          // not half a letter
  struct tm t = {};
  getLocalTime(&t, 0);
  char when[20]; strftime(when, sizeof when, "%Y-%m-%d_%H%M%S", &t);
  snprintf(to, n, "%s/records/%s%s%s.%s", sdRoot(), when, k ? "_" : "", plain, ext);
  return true;
#else
  return false;
#endif
}
// Radio written down as it came: nothing lost, a tenth of a WAV's size, and a list of the titles beside it.
void Fetch::keep(const uint8_t *p, size_t n) {
  if (s->keep && !rec) {
    char name[64]; { std::lock_guard<std::mutex> g(s_lock); strlcpy(name, s->name, sizeof name); }
    if (!recordName(s->kept, sizeof s->kept, name, s->fmt == SND_AAC ? "aac" : "mp3") || !(rec = fopen(s->kept, "wb"))) { s->keep = false; return; }
    setvbuf(rec, nullptr, _IONBF, 0);
    char t[104]; strlcpy(t, s->kept, sizeof t); if (char *d = strrchr(t, '.')) { strcpy(d, ".txt"); titles = fopen(t, "w"); }
    recFrom = millis();
    char now[164]; { std::lock_guard<std::mutex> g(s_lock); strlcpy(now, s->title, sizeof now); }
    if (now[0]) keepTitle(now);
  }
  if (!s->keep && rec) keepEnd();
  if (rec && fwrite(p, 1, n, rec) != n) { s->keep = false; keepEnd(); dbgLogf("[sound] the card is full or gone\n"); }
}

enum Result : uint8_t { END, BROKEN, REFUSED };
bool atHome();                                      // on the stack in RTC memory: no file is touched from there, a write to one hangs the chip

// The rest of the panel comes first. When its internal RAM is nearly out (a handshake, a burst of pages), a station gives its
// connection back, some 8 KB of it, and calls again when there is room; meanwhile the seconds in the ring play on.
// What counts is the part Wi-Fi can take its buffers from. The 8 KB of RTC memory are "internal" too and no use to it: a guard
// that counted them let the panel's Wi-Fi run dry within seconds of the first station (2026-12-27).
size_t dmaRoom() { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT); }
const uint32_t kLow = 5000, kRoom = 5000;           // a station leaves below the first, and comes (back) above the two together
std::atomic<uint32_t> s_low{kLow}, s_gave{0};
bool low(uint32_t more = 0) { return dmaRoom() < s_low + more; }
std::atomic<int> s_asked{0}, s_onLine{0};           // handshakes going on elsewhere; stations with a connection
Result fetchOnce(Fetch &f, ns32_radio::Url u) {
  Session *s = f.s;
  const size_t kBuf = ns32_radio::MAX_HEAD;
  for (int hop = 0; hop < 6; hop++) {
    if (!f.open(u)) return BROKEN;
    if (s->slim) report(EV_LINK);
    const std::string req = s->request ? std::string(s->request) : ns32_radio::request_text(u);
    if (!f.send(req)) { f.say("связь оборвалась"); return BROKEN; }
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
    const auto sound = [&](const uint8_t *p, size_t n) { s->got += n; if ((s->keep || f.rec) && !atHome()) f.keep(p, n); f.into(p, n); };
    const auto meta = [&](const std::string &m) {
      const std::string t = ns32_radio::icy_title(m);
      if (t.size()) { std::lock_guard<std::mutex> g(s_lock); strlcpy(s->title, t.c_str(), sizeof s->title); }
      if (t.size() && f.rec) f.keepTitle(t.c_str());
    };
    icy.feed(f.buf + head, have - head, sound, meta);
    for (;;) {
      if (s->keep && atHome()) return BROKEN;                   // to be written down: goes on in a task that may write
      if (s->radio && (low() || s_asked > 0)) { s_gave++; return BROKEN; }
      const int n = f.read(f.buf, 1460, s->slim ? 60000 : 15000);
      if (n == -2 || (n == 0 && !s->radio)) return END;
      if (n <= 0) { f.say("связь оборвалась"); return s->radio ? BROKEN : END; }
      icy.feed(f.buf, n, sound, meta);
    }
  }
  f.say("слишком много переадресаций");
  return REFUSED;
}

// A file of the card into the ring, by the same task that would fetch a station.
void playFile(Fetch &f) {
  Session *s = f.s;
  const int in = ::open(s->path, O_RDONLY);             // read(): fread() without a buffer goes a byte at a time, 17 KB/s of any card
  if (in < 0) { f.say("файл не открывается"); return; }
  for (;;) {
    const int n = s->stop ? 0 : (int)::read(in, f.buf, ns32_radio::MAX_HEAD);
    if (n <= 0) break;
    s->got += n;
    f.into(f.buf, n);
  }
  ::close(in);
}

void netTask(void *arg);
void netRun(void *arg);
// Two tasks that never end, their stacks in RTC memory: 7.7 KB that Wi-Fi keeps. A task that ends could not free a stack of its
// own making, so these sleep between their jobs. No RTC memory left, or a second job at once: a task from the heap, as before.
struct Parked {
  StaticTask_t tcb;
  TaskHandle_t h = nullptr;
  void (*run)(void *) = nullptr;
  void *arg = nullptr;
  std::atomic<bool> busy{false}, go{false};
  static void body(void *p) {
    Parked &t = *(Parked *)p;
    for (;;) {
      while (!t.go.exchange(false)) ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      t.run(t.arg);
    }
  }
  void make(const char *name, uint32_t stack, int prio, int core, void (*f)(void *)) {
    uint8_t *p = (uint8_t *)heap_caps_malloc(stack, MALLOC_CAP_RTCRAM);
    if (!p) { dbgLogf("[sound] no RTC memory for %s: %u wanted, %u in one piece, %u in all\n", name, (unsigned)stack, (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_RTCRAM), (unsigned)heap_caps_get_free_size(MALLOC_CAP_RTCRAM)); return; }
    run = f;
    h = xTaskCreateStaticPinnedToCore(body, name, stack, this, prio, (StackType_t *)p, &tcb, core);
  }
  bool start(void *a) {
    if (!h || busy.exchange(true)) return false;
    arg = a; go = true;
    xTaskNotifyGive(h);
    return true;
  }
} s_netHome, s_audioHome;
bool atHome() { return s_netHome.h && xTaskGetCurrentTaskHandle() == s_netHome.h; }
const uint32_t kNetHome = 4096;                     // the two together just fit; 2.3 KB used at the most
bool startFar(Session *s);
bool startNet(Session *s, bool tls, bool now = false) {
#if defined(XIAO_LINK_ENABLED)
  if (startFar(s)) return true;
#endif
  s->refs++;
  // Two at once cost twice the internal RAM: a stopped one leaves within a few
  // ms, so the next waits for that in soundLoop(). Speech and the next track
  // of an album do run beside a stream.
  if (!now && s_nets > 0) {
    std::lock_guard<std::mutex> g(s_lock);
    if (s_start) { s_start->stop = true; drop(s_start); }
    s_start = s;
    return true;
  }
  s_nets++;
  if (!tls && !s->path && !s->keep && s_netHome.start(s)) return true;
  if (xTaskCreatePinnedToCore(netTask, "sndnet", tls ? kTlsStack : s->keep ? 6656 : s->path || s->radio ? kNetStack + 1024 : kNetStack   /* FAT keeps a long name on the stack; written down as it comes: 4.2 KB used */, s, 3, nullptr, 0) == pdPASS) return true;
  s->refs--;
  s_nets--;
  std::lock_guard<std::mutex> g(s_lock);
  strlcpy(s->why, "не хватило памяти", sizeof s->why);
  return false;
}
void netTask(void *arg) { netRun(arg); vTaskDelete(nullptr); }
void netRun(void *arg) {
  Session *s = (Session *)arg;
  {
    Fetch f(s);
    f.buf = (uint8_t *)psNew(ns32_radio::MAX_HEAD);
    ns32_radio::Url u, now;
    if (s->path && f.buf) playFile(f);
    bool mine = f.buf && !s->path && (s->ip ? (u.host = "x", u.port = s->port, u.tls = s->tls, true) : ns32_radio::parse_url(s->url, u));
    const bool tls = u.tls;
    for (int tries = 0; mine && !s->stop; tries++) {
      const uint32_t before = s->got;
      if (s->radio) s_onLine++;
      const Result r = fetchOnce(f, u);
      f.shut();
      if (s->radio) s_onLine--;
      if (r == END || r == REFUSED || s->stop) break;
      if (s->keep && atHome()) { if (startNet(s, false, true)) { mine = false; break; } s->keep = false; }
      if (!s->ip) {
        { std::lock_guard<std::mutex> g(s_lock); ns32_radio::parse_url(s->url, now); }
        if (now.tls && !tls) { if (startNet(s, true, true)) mine = false; break; }   // goes on in a task with a bigger stack
      }
      if (s->got != before) tries = 0;
      if (s->slim || s->voice ? tries >= 1 : !s->live && tries >= 2) break;
      for (const uint32_t t0 = millis(); s->radio && (low(kRoom) || s_asked > 0) && !s->stop && millis() - t0 < 15000;) vTaskDelay(pdMS_TO_TICKS(50));
      for (uint32_t w = ns32_radio::backoff_ms(tries), t0 = millis(); !s->stop && millis() - t0 < w;) vTaskDelay(pdMS_TO_TICKS(50));
    }
    psFree(f.buf);
    if (s->path) { s->eof = true; if (!s->stop) report(EV_READ); }
    if (mine) {
      s->eof = true;
      if (s->slim && !s->stop) report(s->got ? EV_DECODED : EV_FAILED);
    }
    s_stackNet = uxTaskGetStackHighWaterMark(nullptr);
  }
  drop(s);
  if (atHome()) s_netHome.busy = false;       // a job given from here on waits for this one's last line
  s_nets--;
}

#if defined(XIAO_LINK_ENABLED)
// ------------------------------------------------------------ a station by way of the Sense
// Its Wi-Fi holds the station, this side asks for the bytes by the wire, piece after piece, and plays them. The panel's own
// Wi-Fi has no memory to spare for a station. No task and no socket here: loop() does it, some 25 pieces a second.
Session *s_farNext = nullptr;                       // under s_lock: asked for by any task
struct Far {
  Session *s = nullptr;
  Fetch *rec = nullptr;                             // while it is written down
  uint32_t at = 0, next = 0, to = 0, lost = 0, askMs = 0, setMs = 0, goneMs = 0;
  uint8_t id = 0, is = lnk::RADIO_CALLING, out = 0;
  bool known = false;                               // the Sense has spoken of this one
  uint32_t liveMs = 0, atLive = 0; bool far = false;    // since it plays; it cannot keep up
  void why(const char *t) { std::lock_guard<std::mutex> g(s_lock); strlcpy(s->why, t, sizeof s->why); }
  void end() {
    if (rec) { rec->keepEnd(); rec->~Fetch(); psFree(rec); rec = nullptr; }
    if (s) { const lnk::RadioSet off = {id, 0}; linkSay(lnk::RADIO_SET, &off, sizeof off); drop(s); s = nullptr; }
  }
  // Two pieces are asked for ahead: one there and back takes 40 ms, and a good station wants 24 of them a second. Three on the
  // fast wire: four filled the wire's ring to the brim, and a heavy screen lost some (50 broken words in two minutes).
  void ask() {
    if (!known || is == lnk::RADIO_CALLING && !at) return;
    while (out < (linkFast() ? 3 : 2)) {
      if (s->ring.size() - s->ring.used() <= (next - at) + lnk::kPiece + 1) return;
      const lnk::RadioAsk a = {id, next};
      linkSay(lnk::RADIO_ASK, &a, sizeof a);
      next += lnk::kPiece; out++;
      askMs = lnk::moment(millis());
    }
  }
  void anew() { next = at; out = 0; }
  void set() {
    if (!known) {                                   // the home's Wi-Fi, for its RAM only
      lnk::Net n = {};
      if (homeNet(n)) linkSay(lnk::NET, &n, sizeof n);
    }
    const char *text = s->slim ? s->request : s->url;
    const lnk::RadioSet on = {id, (uint8_t)(s->slim ? 2 : 1)};
    const lnk::RadioTo to = {{(uint8_t)(s->ip >> 24), (uint8_t)(s->ip >> 16), (uint8_t)(s->ip >> 8), (uint8_t)s->ip}, s->port};
    const size_t k = strlen(text), h = sizeof on + (s->slim ? sizeof to : 0);
    uint8_t *b = (uint8_t *)psNew(k + h);
    if (!b) return;
    memcpy(b, &on, sizeof on);
    if (s->slim) memcpy(b + sizeof on, &to, sizeof to);
    memcpy(b + h, text, k);
    linkSay(lnk::RADIO_SET, b, k + h);
    psFree(b);
    setMs = lnk::moment(millis());
  }
  void over() {                                     // read to its end, or refused
    const bool whole = at > 0;
    s->eof = true;
    if (s->slim && !s->stop) report(whole ? EV_DECODED : EV_FAILED);
    end();
  }
  void loop() {
    Session *n;
    { std::lock_guard<std::mutex> g(s_lock); n = s_farNext; s_farNext = nullptr; }
    if (n) { end(); s = n; if (!++id) id = 1; at = next = askMs = setMs = goneMs = liveMs = 0; far = false; out = 0; is = lnk::RADIO_CALLING; known = false; }
    if (!s) return;
    if (s->stop) { end(); return; }
    const uint32_t now = millis();
    if (!linkCan(lnk::CAN_RADIO)) {
      if (!goneMs) goneMs = lnk::moment(now);
      if (now - goneMs > 1500) why(linkUp() ? "модуль Sense обновляется, радио пойдёт через него" : "нет модуля Sense, радио играет через него");
      return;
    }
    if (goneMs) { goneMs = 0; if (s->slim && at) { over(); return; } known = false; setMs = 0; }      // a track is not begun in the middle
    if (known && is == lnk::RADIO_OVER && at >= to) { over(); return; }
    // One connection of the Sense brings 5.7 KB a round trip (the window built into its library): a server 200 ms away 20 KB/s and
    // no more. A station that wants more stops every few seconds for ever, so say it.
    if (s->live && !s->slim) {
      if (!liveMs) { liveMs = lnk::moment(now); atLive = s->got; }
      if (!far && s_gaps >= 3 && now - liveMs > 10000) {
        far = true;
        char t[80];
        snprintf(t, sizeof t, "станция далеко: %u КБ/с, нужен поток 128 кбит/с", (unsigned)((s->got - atLive) / (now - liveMs)));
        why(t);
      }
    }
    if (!setMs || now - setMs > (known ? lnk::kOrderMs : 200)) set();
    if (out ? now - askMs > 150 : !askMs || now - askMs > 40) { if (out) lost++; anew(); ask(); }      // lost on the way; or it had no more a moment ago
  }
  void take(const lnk::Frame &f) {
    if (!s || !f.n || f.data[0] != id) return;
    if (f.type == lnk::RADIO_PIECE) {
      lnk::RadioAsk a;
      if (f.n < sizeof a) return;
      memcpy(&a, f.data, sizeof a);
      const size_t n = f.n - sizeof a;
      if (a.at != at) return;
      if (!n || s->ring.size() - s->ring.used() <= n) { anew(); return; }
      const uint8_t *p = f.data + sizeof a;
      s->ring.write(p, n);
      s->got += n; at += n;
      if (s->keep && !rec) { void *m = psNew(sizeof(Fetch)); if (m) rec = new (m) Fetch(s); }
      if (rec) rec->keep(p, n);
      if (n < lnk::kPiece) { anew(); return; }         // that was all it had
      if (out) out--;
      ask();
      return;
    }
    lnk::RadioSay r;
    if (f.n < sizeof r) return;
    memcpy(&r, f.data, sizeof r);
    const size_t n = f.n - sizeof r;
    if (r.text == lnk::RADIO_HEAD) {
      if (n && !s->head) {
        char *h = (char *)psNew(n + 1);
        if (!h) return;
        memcpy(h, f.data + sizeof r, n);
        { std::lock_guard<std::mutex> g(s_lock); s->head = h; }
        report(EV_LINK); report(EV_HEAD);
      }
      known = true; to = r.to; is = r.is;
      return;
    }
    char t[lnk::kMaxSmall];
    if (n >= sizeof t) return;
    memcpy(t, f.data + sizeof r, n); t[n] = 0;
    known = true;
    to = r.to;
    if (r.to < at) { at = 0; anew(); }              // it has started anew
    if (r.from > at) { at = r.from; anew(); }       // or gone on without us
    {
      std::lock_guard<std::mutex> g(s_lock);
      if (r.text == lnk::RADIO_WHY && !far) strlcpy(s->why, t, sizeof s->why);
      if (r.text == lnk::RADIO_NAME && !s->name[0] && n) strlcpy(s->name, t, sizeof s->name);
      if (r.text == lnk::RADIO_TITLE && n && strcmp(s->title, t)) { strlcpy(s->title, t, sizeof s->title); if (rec && rec->rec) rec->keepTitle(t); }
    }
    is = r.is;
    if (is == lnk::RADIO_PLAYS && !s->live && !s->slim) {
      s->fmt = r.codec == ns32_radio::CODEC_AAC ? SND_AAC : r.codec == ns32_radio::CODEC_MP3 ? SND_MP3 : SND_AUTO;
      if (r.kbps) s->enough = r.kbps * 1000 / 8 * 2;              // two seconds: the first ones of a call are its slowest
      if (s->enough > s->ring.size() / 2) s->enough = s->ring.size() / 2;
      s->refs++;
      s->live = true;
      if (!post({STREAM, s, 0, 0, {}})) { drop(s); s->live = false; }
    }
  }
} s_far;
// true: it goes by the Sense, and the session is taken care of.
bool startFar(Session *s) {
#if defined(AGENT_TEST_HOST)
  if (!linkCan(lnk::CAN_RADIO)) return false;       // most tests of the twin have no Sense
#endif
  if (s->slim) { if (s->tls || !linkCan(lnk::CAN_FETCH)) return false; }
  else if (!s->radio || !linkExpected()) return false;   // a panel that never had one calls by itself
  s->refs++;
  std::lock_guard<std::mutex> g(s_lock);
  if (s_farNext) drop(s_farNext);
  s_farNext = s;
  return true;
}
#endif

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
  bool begun = false, starved = false, singing = false;
  uint32_t sinceMs = 0;                             // when the stream was asked for
  void end(Session *&s) { if (s) { s->stop = true; drop(s); s = nullptr; } }
  void stopStream() { s_core->streamStop(); end(now); end(then); begun = false; s_paused = false; }
  bool begin() {
    if (!s_core->stream.open(&now->ring, now->fmt, now->rate, now->channels)) return false;
    begun = false; sinceMs = millis();
    return true;
  }
  void order(Cmd &c) {
    const char *why = "";
    switch (c.op) {
      case STREAM:
        if (((Session *)c.p)->stop) { drop((Session *)c.p); break; }   // something else was asked for meanwhile
        stopStream(); s_core->songStop(); singing = false;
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
      case SONG_STOP: s_core->songStop(); singing = false; break;
      case JINGLE: if (!s_core->jingle((uint8_t *)c.p, c.n, &why)) dbgLogf("[sound] signal: %s\n", why); break;
      case TONE: s_core->tone(c.t); break;
      case NOTE: s_core->note(c.a >> 16, c.a >> 8 & 127, c.a & 127, c.t.seconds, c.t.pan); break;
      case CHIME: { const chimes::Score *x = (const chimes::Score *)c.p; if (!s_core->chime(x->s, x->n, (uint32_t)c.a)) dbgLogf("[sound] no memory for the bells\n"); psFree(c.p); break; }
      case QUIET: s_core->stopSignals(); s_core->voiceStop(); end(say); break;
      case PAUSE: s_core->streamPause(c.a != 0); s_core->songPause(c.a != 0); s_paused = c.a != 0; break;
      case VOLUME: s_core->volume(c.a); break;
      case HUSH: s_core->hush(c.a != 0); break;
      case BANK: if (!s_core->bank((const uint8_t *)c.p, c.n)) dbgLogf("[sound] the recorded instruments do not open\n"); break;
      case INSTRUMENT: psFree((void *)s_core->instrument(c.a, (const uint8_t *)c.p, c.n)); break;
    }
  }
  void watch() {                                    // after each block
    if (now) {
      s_core->streamLast(now->eof);
      if (!begun && !s_core->streamFilling() && s_core->stream.played()) { begun = true; if (now->slim) report(EV_STARTED); }
      if (begun && s_core->streamFilling() != starved) { starved = !starved; if (starved && now->slim) report(EV_STARVED); }
      if (s_core->streamDone()) {
        if (s_core->stream.bad()) { std::lock_guard<std::mutex> g(s_lock); strlcpy(now->why, s_core->stream.why(), sizeof now->why); }
        const bool slim = now->slim, file = now->path != nullptr, bad = s_core->stream.bad();
        if (then) {                                 // straight on
          end(now);
          now = then; then = nullptr;
          begin();
          s_core->streamNext(&now->ring);
          if (now->path) report(EV_NEXT);
        } else { stopStream(); if (slim) report(bad ? EV_FAILED : EV_ENDED); if (file) report(EV_DONE); }
      }
    }
    if (singing && !s_core->songOn()) report(EV_DONE);
    singing = s_core->songOn();
    if (say) { s_core->voiceLast(say->eof); if (!s_core->voiceOn()) end(say); }
  }
};

void audioTask(void *) {
  static Audio A;                                   // one task at a time; 24 bytes
  int16_t *speaker = (int16_t *)heap_caps_malloc(SndCore::BLOCK * 4, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  const bool up = speaker && i2sOpen();
  if (up) {
    s_clock = true;
    size_t w;
    memset(speaker, 0, SndCore::BLOCK * 4);
    for (const uint32_t t0 = millis(); !s_codec && millis() - t0 < 1500;) i2s_write(kPort, speaker, SndCore::BLOCK * 4, &w, portMAX_DELAY);
    float load = 0;
    uint32_t block = 0, pausedAt = millis();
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
      s_core->render(speaker, S->tap + (at % kTap) * 2, SndCore::BLOCK);
      s_tapAt = at + SndCore::BLOCK;
      A.watch();
      const float us = (float)(esp_timer_get_time() - t0);
      load += (us / (1e6f * SndCore::BLOCK / SndCore::RATE) - load) * .05f;
      if (load > .7f && !(block & 15) && s_core->voices() > 4) { s_core->shed(); s_shed++; }
      if (!(block++ & 15)) {
        s_load = (uint32_t)(load * 1000);
        s_streaming = s_core->streamOn(); s_filling = s_core->streamFilling(); s_songOn = s_core->songOn();
        s_signalOn = s_core->jingleOn() || s_core->chimeOn(); s_voiceOn = s_core->voiceOn(); s_gaps = s_core->gaps();
        s_playedMs = (uint32_t)(s_core->stream.played() / 48); s_songAt = (uint32_t)(s_core->songAt() * 1000); s_songLen = (uint32_t)(s_core->songLength() * 1000);
        s_rate = s_core->stream.rate(); s_kbps = s_core->stream.kbps(); strlcpy(s_codecName, s_core->stream.codec(), sizeof s_codecName);
      }
      if (!s_core->silent()) s_lastMs = millis();
      if (A.now && !A.begun && millis() - A.sinceMs < 20000) s_lastMs = millis();      // it has not come yet: do not leave before it does
      if (!s_paused || !A.now || !A.now->slim) pausedAt = millis();
      else if (millis() - pausedAt < kPauseMs) s_lastMs = millis();                      // Music Assistant's pause: the stream is kept for its "on"
      if (millis() - s_lastMs > kIdleMs) { std::lock_guard<std::mutex> g(s_lock); if (S->cmdIn == S->cmdOut) { s_wanted = false; break; } }
      i2s_write(kPort, speaker, SndCore::BLOCK * 4, &w, portMAX_DELAY);
    }
    // the amplifier goes first, then the clocks: no thump
    s_ending = true;
    memset(speaker, 0, SndCore::BLOCK * 4);
    for (const uint32_t t0 = millis(); !s_silenced && millis() - t0 < 1500;) i2s_write(kPort, speaker, SndCore::BLOCK * 4, &w, portMAX_DELAY);
    // A paused track of Music Assistant stays as it is, the decoder and what has come: the task and the amplifier go, and "on"
    // an hour later goes on from the same place. It was let go here, and "on" was then answered by silence (2026-12-30).
    if (!(s_paused && A.now && A.now->slim && !A.now->stop)) A.stopStream();
    s_clock = false;
    // The driver frees its DMA channel and then its interrupt. One that was on its way found the channel gone and took the
    // panel down (gdma_default_tx_isr, 2026-12-27): stopped first, and the last buffer's interrupt let through.
    i2s_stop(kPort);
    vTaskDelay(pdMS_TO_TICKS(30));
    i2s_driver_uninstall(kPort);
  } else {
    dbgLogf("[sound] I2S did not start\n");
    s_wanted = false;
  }
  heap_caps_free(speaker);
  s_streaming = s_filling = s_songOn = s_signalOn = s_voiceOn = false;
  s_load = 0;
  s_stackAudio = uxTaskGetStackHighWaterMark(nullptr);
  const bool home = xTaskGetCurrentTaskHandle() == s_audioHome.h;
  if (home) s_audioHome.busy = false;
  s_gone = true;
  if (!home) vTaskDelete(nullptr);
}

// ------------------------------------------------------------ what is asked for
// The queue: files of a folder, in PSRAM, as they will be played. Under s_lock.
struct Queue { char *name[500]; int n = 0, at = -1; bool shuffle = false, ahead = false; }   // ahead: `at` is the one prepared, the one before it still plays
 *Q = nullptr;
void queueClear() { if (Q) { for (int i = 0; i < Q->n; i++) psFree(Q->name[i]); Q->n = 0; Q->at = -1; Q->ahead = false; } }

bool isAudio(const char *n) {
  const char *e = strrchr(n, '.');
  if (!e || n[0] == '.') return false;
  for (const char *k : {".mp3", ".flac", ".wav", ".aac", ".mid", ".mml"}) if (!strcasecmp(e, k)) return true;
  return false;
}
// "/music/a/b.mp3": inside the folders that hold sound, and nowhere else on the card.
bool cardPath(const char *p) {
  if (strlen(p) > 200 || strstr(p, "..") || strchr(p, '\\')) return false;
  for (const char *k : {"/music", "/records", "/sounds"}) { const size_t n = strlen(k); if (!strncmp(p, k, n) && (!p[n] || p[n] == '/')) return true; }
  return false;
}

// A recording of the mix: 16-bit stereo WAV from the tap, by a task that lives as long as it.
struct Recorder { std::atomic<bool> on{false}, stop{false}; char path[96]; std::atomic<uint32_t> seconds{0}; uint32_t stack = 0; } R;
void wavHead(FILE *f, uint32_t bytes) {
  uint8_t h[44]; const uint32_t r = 48000, b = 192000, all = bytes + 36, sz = 16;
  memcpy(h, "RIFF", 4); memcpy(h + 4, &all, 4); memcpy(h + 8, "WAVEfmt ", 8); memcpy(h + 16, &sz, 4);
  const uint16_t k[2] = {1, 2}, a[2] = {4, 16};
  memcpy(h + 20, k, 4); memcpy(h + 24, &r, 4); memcpy(h + 28, &b, 4); memcpy(h + 32, a, 4); memcpy(h + 36, "data", 4); memcpy(h + 40, &bytes, 4);
  fseek(f, 0, SEEK_SET); fwrite(h, 1, 44, f); fseek(f, 0, SEEK_END);
}
void recordTask(void *) {
  FILE *f = fopen(R.path, "wb");
  uint32_t bytes = 0, at = s_tapAt, marked = 0;
  bool ok = f != nullptr;
  if (ok) { setvbuf(f, nullptr, _IONBF, 0); wavHead(f, 0); }
  while (ok) {
    const uint32_t have = s_tapAt - at;
    if (have > kTap - 2048) { at = s_tapAt - 4096; continue; }        // the card stood still for over a second: a gap, not noise
    if (have >= 1024) {
      const uint32_t i = at % kTap, n = kTap - i < 1024 ? kTap - i : 1024;
      ok = fwrite(S->tap + i * 2, 4, n, f) == n;
      at += n; bytes += n * 4;
      R.seconds = bytes / 192000;
      if (bytes - marked > 1920000) { marked = bytes; wavHead(f, bytes); fflush(f); fsync(fileno(f)); }   // every ten seconds: power may go
      if (bytes > 3800000000u) break;                                 // FAT32 ends a file at 4 GB
      continue;
    }
    if (R.stop || s_gone) break;
    vTaskDelay(pdMS_TO_TICKS(20));
  }
  if (f) { wavHead(f, bytes); fclose(f); }
  if (!ok) dbgLogf("[sound] the recording ended: the card is full or gone\n");
  R.stack = uxTaskGetStackHighWaterMark(nullptr);
  R.on = false;
  vTaskDelete(nullptr);
}

// Whoever has put a session where others can let go of it holds it himself until he is done with it.
struct Hold { Session *s; explicit Hold(Session *x) : s(x) { s->refs++; } ~Hold() { drop(s); } Hold(const Hold &) = delete; };
void letGo(Session *&s) { if (s) { s->stop = true; drop(s); s = nullptr; } }   // under s_lock
// A song that waits for its instruments from the card. Under s_lock.
struct Waiting { uint8_t *mid = nullptr; size_t n = 0; bool loop = false; uint8_t want[12]; int wants = 0; } s_wait;
void forgetAll() { letGo(s_now); letGo(s_then); s_song[0] = 0; psFree(s_wait.mid); s_wait = Waiting(); }

uint8_t *readFile(const char *path, size_t max, size_t &n) {
  File f = LittleFS.open(path, "r");
  if (!f || f.isDirectory() || f.size() > max) return nullptr;
  n = f.size();
  uint8_t *p = (uint8_t *)psNew(n + 1);
  if (p && f.read(p, n) != (int)n) { psFree(p); p = nullptr; }
  return p;
}
// ------------------------------------------------------------ recorded instruments
// The panel's own set lies in the flash, /sound/synth.bank: read into PSRAM once, a piece at a turn of loop(). Without it the
// synthesizer reckons every timbre as before. The card holds as many more as one likes, a file an instrument, named by its
// General MIDI number: /sounds/instruments/066.bank. Before a song starts, those it plays are fetched, and they stay for the next one.
const char *kBank = "/sound/synth.bank", *kCardBanks = "/sounds/instruments";
struct Instruments {
  static const int kMany = 12;                        // as many as the engine has places for
  static const size_t kHop = 4096, kPiece = 16384, kCardMost = 4608u << 10, kLeave = 1536u << 10;      // of PSRAM: for the card's, and what others keep
  uint8_t *p = nullptr; size_t n = 0, at = 0; uint32_t crc = 0; int program = 0;     // being read; 0: the panel's own
  File flash; int card = -1; uint8_t *hop = nullptr;      // the card reads into PSRAM a sector at a time, into inner memory eight
  bool own = false, tried = false;
  struct Kept { int program; size_t n; uint32_t used; } kept[kMany] = {};
  uint32_t turn = 0, began = 0, spent = 0;

  void close() { if (flash) flash.close(); if (card >= 0) ::close(card); card = -1; heap_caps_free(hop); hop = nullptr; }
  void fail(const char *why) { dbgLogf("[sound] instrument %d: %s\n", program, why); close(); psFree(p); p = nullptr; }
  void open(int prog) {
    program = prog; n = at = crc = 0; began = millis(); spent = 0;
    if (!prog) {
      tried = true;
      flash = LittleFS.open(kBank, "r");
      if (!flash || flash.isDirectory()) { close(); return; }
      n = flash.size();
    } else {
#if defined(AGENT_ENABLED)
      char path[80]; struct stat st;
      snprintf(path, sizeof path, "%s%s/%03d.bank", sdRoot(), kCardBanks, prog);
      if (!sdCardIn() || stat(path, &st) != 0 || (card = ::open(path, O_RDONLY)) < 0) return;
      hop = (uint8_t *)heap_caps_malloc(kHop, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
      n = st.st_size;
      size_t all = n; for (const Kept &k : kept) all += k.n;
      for (;;) {                                      // room: the one unused the longest goes
        Kept *old = nullptr; int busy = 0;
        for (Kept &k : kept) if (k.program) { busy++; if (k.used != turn && (!old || k.used < old->used)) old = &k; }
        if (all <= kCardMost && busy < kMany) break;
        if (!old || !post({INSTRUMENT, nullptr, 0, old->program - 1, {}})) { fail("no room beside the others"); return; }
        all -= old->n; *old = Kept();
      }
#else
      return;
#endif
    }
    if (n < 100 || n > 5u << 20) { fail("a strange size"); return; }
    if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < n + kLeave || !(p = (uint8_t *)psNew(n))) fail("no memory");
  }
  void read() {
    const size_t k = n - at < kPiece ? n - at : kPiece;
    size_t got = 0;
    if (card < 0) got = flash.read(p + at, k);
    else for (int m; got < k; got += m) {              // read(), not fread(): without a buffer that one goes a byte at a time, 17 KB/s
      const size_t want = k - got < kHop ? k - got : kHop;
      if ((m = ::read(card, hop ? hop : p + at + got, want)) <= 0) break;
      if (hop) memcpy(p + at + got, hop, m);
    }
    if (got != k) { fail("does not read"); return; }
    const size_t head = sizeof(ns32_synth::BankHead), from = at < head ? head : at;
    crc = ns32_synth::SampleBank::crc(crc, p + from, at + k - from);
    if ((at += k) < n) return;
    close();
    ns32_synth::BankHead h; memcpy(&h, p, sizeof h);
    ns32_synth::SampleBank b;
    if (h.crc != crc || !b.open(p, n)) { fail("damaged"); return; }
    if (!program) { if (!post({BANK, p, n, 0, {}})) { fail("busy"); tried = false; return; } own = true; dbgLogf("[sound] recorded instruments: %u in %u KB\n", (unsigned)h.count, (unsigned)(n >> 10)); }
    else {
      if (!post({INSTRUMENT, p, n, program - 1, {}})) { fail("busy"); return; }
      for (Kept &x : kept) if (!x.program) { x = {program, n, turn}; break; }
      dbgLogf("[sound] instrument %d from the card: %u KB in %u ms, %u of them reading\n", program, (unsigned)(n >> 10), (unsigned)(millis() - began), (unsigned)spent);
    }
    p = nullptr;                                      // the audio task's now
  }
  void loop() {
    int want = 0; bool waits;
    { std::lock_guard<std::mutex> g(s_lock); waits = s_wait.mid; }
    if (!p) {
      if (!tried && (waits || millis() > 12000)) open(0);
      else if (waits) {
        { std::lock_guard<std::mutex> g(s_lock); if (s_wait.wants) want = s_wait.want[--s_wait.wants]; }
        if (want) for (const Kept &x : kept) if (x.program == want) want = -1;      // it came meanwhile, for a song that was stopped
        if (want > 0) open(want);
        else if (want < 0) return;
        else {
          std::unique_lock<std::mutex> g(s_lock);
          Waiting w = s_wait; s_wait = Waiting(); g.unlock();
          if (w.mid && !post({SONG, w.mid, w.n, w.loop, {}})) psFree(w.mid);
        }
      }
    }
    const uint32_t t0 = millis();
    do { if (p) read(); } while (p && waits && millis() - t0 < 40);      // a song waits: the picture may slow down for a moment
    spent += millis() - t0;
  }
  // Which of the song's instruments lie on the card and are not here yet.
  int missing(const uint8_t *mid, size_t len, uint8_t *want) {
    int k = 0;
#if defined(AGENT_ENABLED)
    if (!sdCardIn()) return 0;
    uint8_t there[17] = {};
    const String dir = String(sdRoot()) + kCardBanks;
    DIR *d = opendir(dir.c_str());
    if (!d) return 0;
    while (dirent *e = readdir(d)) { const int g = atoi(e->d_name); const char *x = strrchr(e->d_name, '.'); if (g >= 1 && g <= 128 && x && !strcasecmp(x, ".bank")) there[g >> 3] |= 1 << (g & 7); }
    closedir(d);
    struct Look : ns32_synth::MidiSink {
      uint8_t prog[16] = {}, seen[17] = {};
      void midi(uint8_t st, uint8_t a, uint8_t b) override { const int c = st & 15; if ((st & 0xF0) == 0xC0) prog[c] = a & 127; else if ((st & 0xF0) == 0x90 && b && c != 9) { const int g = prog[c] + 1; seen[g >> 3] |= 1 << (g & 7); } }
    } look;
    ns32_synth::SmfPlayer song;
    if (!song.load(mid, len, SndCore::RATE, false)) return 0;
    for (int i = 0; i < 60000 && !song.finished(); i++) { song.fire(look); song.advance(song.framesToNext(1 << 26)); }
    turn++;
    for (int g = 1; g <= 128; g++) if ((look.seen[g >> 3] & there[g >> 3] & 1 << (g & 7)) && !(own && s_core->ownRecording(g - 1))) {
      bool have = false; for (Kept &x : kept) if (x.program == g) { x.used = turn; have = true; }
      if (!have && k < kMany) want[k++] = g;
    }
#endif
    return k;
  }
} s_instr;
// The song now, or as soon as its instruments are here. It takes the memory if it says true.
bool postSong(uint8_t *mid, size_t n, bool loop) {
  uint8_t want[Instruments::kMany]; const int k = s_instr.missing(mid, n, want);
  if (!k) return post({SONG, mid, n, loop, {}});
  std::lock_guard<std::mutex> g(s_lock);
  psFree(s_wait.mid);
  s_wait.mid = mid; s_wait.n = n; s_wait.loop = loop; s_wait.wants = k; memcpy(s_wait.want, want, sizeof want);
  return true;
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
    bool mine;
    { std::lock_guard<std::mutex> g(s_lock); mine = s_now && s_now->slim; if (mine) { letGo(s_now); letGo(s_then); } }
    if (mine && s_paused) post({STREAM_STOP, nullptr, 0, 0, {}});      // a paused one would wait for an "on" that cannot come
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
    pausedStart = !autostart; toldReady = false;
    const Hold mine(s);
    { std::lock_guard<std::mutex> g(s_lock);
      if (next && s_now && s_now->slim) { letGo(s_then); s_then = s; } else { forgetAll(); s_now = s; next = false; } }
    isNext = next;
    startNet(s, tls, next);
    if (!hold) slimGo();
  }
  bool pausedStart = false, isNext = false, toldReady = false;
  // A track that must not begin by itself waits for the server's word, and the server for ours that enough has come: STMl. Music
  // Assistant begins every track so since 2.11.3 (28 December 2026); without it the panel stayed silent.
  void readyLoop() {
    if (!pausedStart || toldReady) return;
    { std::lock_guard<std::mutex> g(s_lock); Session *s = latest(); if (!s || !s->live || !(s->ring.used() >= s->enough || (s->eof && s->got))) return; }
    toldReady = true;
    slim.ready();
  }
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
    readyLoop();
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
      default: break;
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
    for (int i = 0; i < audiodsp::kHop; i++) { const int16_t *p = S->tap + ((s_tapSeen + i) % kTap) * 2; S->hop[2 * i] = p[0]; S->hop[2 * i + 1] = p[1]; }
    s_tapSeen += audiodsp::kHop;
    audiodsp::Frame &f = S->frame;
    if (!S->dsp.processHop(S->hop, f)) continue;
    audioOwnFrame(f, f.packets != s_packets);
    s_packets = f.packets;
    std::lock_guard<std::mutex> g(s_lock);
    s_levels.bass = f.bass; s_levels.mid = f.mid; s_levels.treble = f.treble;
    s_levels.level = (f.bass + f.mid + f.treble) / 3;
    s_levels.beat = f.beats != s_beats ? 1 : s_levels.beat * .9f;
    s_beats = f.beats;
    memcpy(s_levels.band, f.level, sizeof s_levels.band);
  }
}

// ------------------------------------------------------------ settings on LittleFS
int clockOf(const char *id) { for (int i = 0; i < chimes::kClocksN; i++) if (!strcmp(chimes::kClocks[i].id, id)) return i; return -1; }
void loadConfig() {
  size_t n = 0;
  uint8_t *t = readFile(kConfig, 8192, n);
  if (t) {
    JsonDocument d(psramJson());
    if (!deserializeJson(d, (const char *)t, n)) {
      C.volume = constrain(d["volume"] | C.volume, 0, 100);
      C.look = constrain(d["look"] | 0, 0, 9);
      C.screens = d["screens"] | C.screens; C.night = d["night"] | C.night; C.ma = d["ma"] | C.ma; C.hourly = d["hourly"] | C.hourly; C.quarters = d["quarters"] | true; C.clock = clockOf(d["clock"] | ""); if (C.clock < 0) C.clock = 0; C.speak = d["speak"] | C.speak;
      C.maHost = d["maHost"] | ""; C.name = d["name"] | C.name.c_str();
      C.sayUrl = d["sayUrl"] | ""; C.sayVoice = d["sayVoice"] | ""; C.sayHeader = d["sayHeader"] | ""; C.saySecret = d["saySecret"] | "";
      C.hearUrl = d["hearUrl"] | ""; C.hearHeader = d["hearHeader"] | ""; C.hearSecret = d["hearSecret"] | "";
    }
    psFree(t);
  }
  s_volume = C.volume;
  t = readFile(kStations, ns32_radio::StationList::MAX_FILE, n);
  if (t) { s_stations.load(std::string((const char *)t, n)); psFree(t); }
}
void saveConfig() {
  JsonDocument d(psramJson());
  d["volume"] = C.volume; d["look"] = C.look; d["screens"] = C.screens; d["night"] = C.night; d["ma"] = C.ma; d["hourly"] = C.hourly; d["quarters"] = C.quarters; d["clock"] = chimes::kClocks[C.clock].id; d["speak"] = C.speak; d["maHost"] = C.maHost; d["name"] = C.name;
  d["sayUrl"] = C.sayUrl; d["sayVoice"] = C.sayVoice; d["sayHeader"] = C.sayHeader; d["saySecret"] = C.saySecret;
  d["hearUrl"] = C.hearUrl; d["hearHeader"] = C.hearHeader; d["hearSecret"] = C.hearSecret;
  String s; serializeJson(d, s);
  if (!writeFile(kConfig, (const uint8_t *)s.c_str(), s.length())) dbgLogf("[sound] settings not saved\n");
}
bool saveStations() { std::string t; { std::lock_guard<std::mutex> g(s_lock); t = s_stations.text(); } return writeFile(kStations, (const uint8_t *)t.data(), t.size()); }

// "нов" in "Радио НОВА": letters compared without case, Latin and Russian
unsigned low(const char *&p) {
  unsigned c = (uint8_t)*p++;
  if (c >= 0xC0 && (*p & 0xC0) == 0x80) { c = (c & 0x1F) << 6 | (*p++ & 0x3F); if (c >= 0x410 && c <= 0x42F) c += 32; if (c == 0x401 || c == 0x451) c = 0x435; return c; }
  return c >= 'A' && c <= 'Z' ? c + 32 : c == '_' ? ' ' : c;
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
  if (!allowed(by, why)) return false; s_screens = by == SOUND_SCREEN;
  ns32_radio::Url u;
  if (!ns32_radio::parse_url(url, u)) { why = "адрес не подходит"; return false; }
  Session *s = newSession(262144);
  if (!s) { why = "не хватило памяти"; return false; }
  s->url = psCopy(url); s->radio = true;
  if (name) strlcpy(s->name, name, sizeof s->name);
  const Hold mine(s);
  if (s_ma) s_ma->yield();
  { std::lock_guard<std::mutex> g(s_lock); forgetAll(); s_now = s; }
  post({STREAM_STOP, nullptr, 0, 0, {}}); post({SONG_STOP, nullptr, 0, 0, {}});
  if (!startNet(s, u.tls)) { why = "не хватило памяти"; return false; }
  return true;
}

bool soundSong(const char *file, bool loop, SoundBy by, String &why) {
  if (!allowed(by, why)) return false; s_screens = by == SOUND_SCREEN;
  if (!fileName(file)) { why = "нет такой песни"; return false; }
  size_t n = 0;
  uint8_t *p = readFile((String(kMusic) + "/" + file).c_str(), 524288, n);
  if (!p) { why = "нет такой песни"; return false; }
  if (String(file).endsWith(".mml")) { uint8_t *m = notesToMid((const char *)p, n, why); psFree(p); if (!m) return false; p = m; }
  if (s_ma) s_ma->yield();
  { std::lock_guard<std::mutex> g(s_lock); forgetAll(); strlcpy(s_song, file, sizeof s_song); }
  if (postSong(p, n, loop)) return true;
  psFree(p); why = "панель занята";
  return false;
}

bool soundNotes(const char *text, bool loop, SoundBy by, String &why) {
  if (!allowed(by, why)) return false; s_screens = by == SOUND_SCREEN;
  size_t n = 0;
  uint8_t *p = notesToMid(text, n, why);
  if (!p) return false;
  if (s_ma) s_ma->yield();
  { std::lock_guard<std::mutex> g(s_lock); forgetAll(); strlcpy(s_song, "мелодия", sizeof s_song); }
  if (postSong(p, n, loop)) return true;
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

// The page's own few notes, coloured by the sky and the hour (motif.h).
static char s_page[32] = ""; static uint32_t s_pageMs = 0;
void soundScreen(const char *page) {
  if (!C.screens || !page) return;
  strlcpy(s_page, page, sizeof s_page); s_pageMs = millis();
}
static void screenLoop() {
  if (!s_page[0] || millis() - s_pageMs < 450) return;          // a knob still turning passes pages in silence
  struct tm t;
  const int hour = getLocalTime(&t, 0) ? t.tm_hour : 12;
  MotifSky sky = MOTIF_CLOUD;
  const WeatherData w = getWeather();
  if (w.valid) switch (weatherIconFromCode(w.weatherCode)) {
    case WICON_SUN: case WICON_PARTCLOUD: sky = MOTIF_SUN; break;
    case WICON_RAIN: sky = MOTIF_RAIN; break;
    case WICON_STORM: sky = MOTIF_STORM; break;
    case WICON_SNOW: sky = MOTIF_SNOW; break;
    default: break;
  }
  char notes[400]; String why;
  motifNotes(s_page, hour, sky, notes, sizeof notes);
  s_page[0] = 0;
  if (!soundSignal(notes, SOUND_SCREEN, why)) dbgLogf("[sound] signature: %s\n", why.c_str());
}

bool soundTone(const SndTone &t) {
  String why;
  static std::atomic<uint32_t> from{0}, many{0};     // a script in a hurry: 30 a second at the most
  if (!allowed(SOUND_SCREEN, why)) return false;
  if (millis() - from > 1000) { from = millis(); many = 0; }
  if (++many > 30) return false;
  return post({TONE, nullptr, 0, 0, t});
}

static bool strikeAt(int clock, int h, int m, uint32_t delayMs, SoundBy by, String &why) {
  if (!allowed(by, why)) return false;
  chimes::Score *x = (chimes::Score *)psNew(sizeof(chimes::Score));
  if (!x) { why = "нет памяти"; return false; }
  if (!chimes::compose(clock, h, m, *x)) { psFree(x); why = "в это время эти часы молчат, как и настоящие"; return false; }
  if (post({CHIME, x, 0, (int)delayMs, {}})) return true;
  psFree(x); why = "панель занята";
  return false;
}
bool soundClock(const char *id, int hours, int quarters, int hour, int minute, String &said) {
  int i = id && id[0] ? clockOf(id) : C.clock;
  if (i < 0) { said = "таких часов нет. Есть:"; for (const auto &k : chimes::kClocks) said += String(" ") + k.id + " (" + k.ru + ")"; return false; }
  if (minute >= 0) {
    struct tm t; if (hour < 0) hour = getLocalTime(&t, 0) ? t.tm_hour : 12;
    if (!strikeAt(i, hour % 24, minute % 60, 0, SOUND_OWNER, said)) return false;
    said = String("бьют часы «") + chimes::kClocks[i].ru + "»";
    return true;
  }
  C.clock = i; if (hours >= 0) C.hourly = hours; if (quarters >= 0) C.quarters = quarters;
  s_saveConfig = true; s_saveMs = millis();
  said = String("часы с боем «") + chimes::kClocks[i].ru + "»: " + (C.hourly ? C.quarters ? "бьют часы и четверти" : "бьют только часы" : "выключены") + ". " + chimes::kClocks[i].what;
  return true;
}
// Struck so that the original's own moment, Big Ben's first blow or the sixth pip, falls on the hour: asked for a second and a half
// ahead, since the amplifier wakes in that time, and counted in samples from there.
static void clockLoop() {
  static uint32_t nextMs = 0; static time_t done = 0;
  if (!C.hourly || (int32_t)(millis() - nextMs) < 0) return;
  nextMs = millis() + 100;
  timeval v; gettimeofday(&v, nullptr);
  if (v.tv_sec < 1700000000) return;
  const time_t at = v.tv_sec / 900 * 900 + 900;                       // the quarters of an hour are the same in every zone we live in
  static time_t leadOf = 0; static uint32_t lead = 0; static bool strikes = false;
  struct tm t; localtime_r(&at, &t);
  if (leadOf != at) {
    leadOf = at; strikes = false;
    chimes::Score *x = (chimes::Score *)psNew(sizeof(chimes::Score));
    if (x) { strikes = (C.quarters || !t.tm_min) && chimes::compose(C.clock, t.tm_hour, t.tm_min, *x); lead = x->lead; psFree(x); }
  }
  if (!strikes || done == at) return;
  const int64_t left = ((int64_t)at - v.tv_sec) * 1000 - v.tv_usec / 1000 - lead;
  if (left > 1500) return;
  done = at;
  if (left < -2000) return;                                           // the clock was set, or the panel was busy: a late hour is worse than none
  String why;
  if (!strikeAt(C.clock, t.tm_hour, t.tm_min, left > 0 ? (uint32_t)left : 0, SOUND_TIMER, why)) dbgLogf("[sound] the clock: %s\n", why.c_str());
  else dbgLogf("[sound] %s strikes %02d:%02d, begins %u ms before, in %d ms\n", chimes::kClocks[C.clock].id, t.tm_hour, t.tm_min, (unsigned)lead, (int)left);
}

bool soundTouch(const SndTone *t, int program, int key, int velocity, float seconds, float pan) {
  if (!S || s_codecMissing || s_streaming || s_songOn || s_voiceOn || (s_paused && !s_gone) || audioI2sBusy()) return false;
#if defined(NIGHT_CLOCK_ENABLED)
  if (nightHolds()) return false;
#endif
  { std::lock_guard<std::mutex> g(s_lock); if (s_now || s_say) return false; }
  if (s_gone && !s_wanted && heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA) < 11 * 1024) return false;      // its task and driver take most of that; a busy network needs it more
  if (t) return post({TONE, nullptr, 0, 0, *t});
  return post({NOTE, nullptr, 0, program << 16 | key << 8 | velocity, {SND_SINE, 0, 0, seconds, 0, pan}});
}

// The station gives its connection up for a while; soundLoop() calls it again.
static void stepAside() {
  { std::lock_guard<std::mutex> g(s_lock);
    if (!(s_now && s_now->radio && s_now->url)) return;
    psFree(s_backUrl); s_backUrl = psCopy(s_now->url); strlcpy(s_backName, s_now->name, sizeof s_backName); letGo(s_now); }
  post({STREAM_STOP, nullptr, 0, 0, {}});
}

static Session *s_talk = nullptr;                    // under s_lock: the voice of a talk, a reference of its own
bool soundTalkOpen(String &why) {
  if (!allowed(SOUND_OWNER, why)) return false;
  soundTalkClose();
  Session *s = newSession(32768);                    // a second of it
  if (!s) { why = "не хватило памяти"; return false; }
  s->voice = true; s->fmt = SND_PCM_LE; s->rate = 16000; s->channels = 1; s->live = true;
  s->refs += 2;                                      // the audio task's, and the talk's own; the first is s_say's
  { std::lock_guard<std::mutex> g(s_lock); letGo(s_say); s_say = s; s_talk = s; }
  if (post({VOICE, s, 0, 0, {}})) return true;
  { std::lock_guard<std::mutex> g(s_lock); s_talk = nullptr; if (s_say == s) letGo(s_say); }      // or a voice that never ends would hold the speech's place
  drop(s); drop(s);                                  // the two nobody took
  why = "звук занят";
  return false;
}
void soundTalkPut(const int16_t *pcm, size_t samples) {
  std::lock_guard<std::mutex> g(s_lock);
  if (s_talk && !s_talk->stop) s_talk->ring.write((const uint8_t *)pcm, samples * 2);      // full: the oldest words are being said still, these are lost
}
void soundTalkClose() {
  Session *s;
  { std::lock_guard<std::mutex> g(s_lock); s = s_talk; s_talk = nullptr; }
  if (!s) return;
  s->eof = true;                                     // what is in the ring is said to its end; soundLoop lets it go
  drop(s);
}

static String s_lentUrl, s_lentKey;                  // Home Assistant's voice, under s_lock: speakers.h
bool soundSay(const char *text, SoundBy by, String &why) {
  if (!allowed(by, why)) return false;
  String at = C.sayUrl, header = C.sayHeader, key = C.saySecret;
  if (!at.length()) { std::lock_guard<std::mutex> g(s_lock); at = s_lentUrl; header = "X-Key"; key = s_lentKey; }
  if (!at.length()) { why = "служба озвучки не настроена: адрес на странице /sound"; return false; }
  ns32_radio::Url u;
  if (!ns32_radio::parse_url(at.c_str(), u)) { why = "адрес озвучки не подходит"; return false; }
  JsonDocument d(psramJson());
  d["model"] = "tts-1"; d["input"] = text; d["response_format"] = "wav";
  if (C.sayVoice.length()) d["voice"] = C.sayVoice;
  String body; serializeJson(d, body);
  String r = String("POST ") + u.path.c_str() + " HTTP/1.0\r\nHost: " + u.host.c_str() + "\r\nContent-Type: application/json\r\nContent-Length: " + body.length() + "\r\nConnection: close\r\n";
  if (header.length() && key.length()) r += header + ": " + key + "\r\n";
  r += "\r\n" + body;
  Session *s = newSession(262144);
  if (!s) { why = "не хватило памяти"; return false; }
  s->voice = true; s->url = psCopy(at.c_str()); s->request = psCopy(r.c_str());
  // A second connection takes about 8 KB of internal RAM. Where that is not to be had, the station waits outside.
  if (s_onLine > 0 && dmaRoom() < 13000) {
    stepAside();
  }
  const Hold mine(s);
  { std::lock_guard<std::mutex> g(s_lock); letGo(s_say); s_say = s; }
  if (startNet(s, u.tls, s_nets < 2)) return true;
  why = "не хватило памяти";
  return false;
}

#if defined(AGENT_ENABLED)
static int searchCard(const String &rel, const char *query, int depth, int left, const std::function<void(const String &)> &each);
#endif
bool soundFind(const char *what, SoundBy by, String &why) {
  std::string url, name;
  { std::lock_guard<std::mutex> g(s_lock);
    for (size_t i = 0; i < s_stations.size() && url.empty(); i++) if (has(s_stations.at(i).name.c_str(), what)) { url = s_stations.at(i).url; name = s_stations.at(i).name; } }
  if (url.size()) return soundUrl(url.c_str(), name.c_str(), by, why);
  File d = LittleFS.open(kMusic);
  String found;
  while (File f = d ? d.openNextFile() : File()) { String n = f.name(), plain = n; plain.replace("_", " "); if (!n.endsWith(".part") && (has(n.c_str(), what) || has(plain.c_str(), what))) { found = n; break; } }
  if (found.length()) return soundSong(found.c_str(), false, by, why);
#if defined(AGENT_ENABLED)
  if (sdCardIn()) {
    searchCard("/music", what, 0, 1, [&](const String &f) { found = f; });
    if (found.endsWith("/")) { found.remove(found.length() - 1); return soundFolder(found.c_str(), false, by, why); }
    if (found.length()) return soundFile(found.c_str(), by, why);
  }
#endif
  why = "нет такой станции или песни";
  return false;
}

// One file; the queue is left as it is. next: straight after the running one.
// listed: a name just read from its folder. It is not looked at here, on loop()'s task: the card may be busy for seconds (3.1 s,
// twin). A file that will not open ends at once, and the one after it follows.
static bool playPath(const char *rel, bool next, bool listed, String &why) {
#if defined(AGENT_ENABLED)
  if (!sdCardIn()) { why = "нет SD-карты"; return false; }
  const String full = String(sdRoot()) + rel;
  const char *base = strrchr(rel, '/') + 1, *ext = strrchr(base, '.');
  struct stat st;
  const bool notes = ext && (!strcasecmp(ext, ".mid") || !strcasecmp(ext, ".mml"));
  if (!ext || !isAudio(base) || ((notes || !listed) && stat(full.c_str(), &st) != 0)) { why = "нет такого файла"; return false; }
  if (notes) {
    if (next) return false;                            // the synthesizer waits for the stream to end
    size_t n = st.st_size;
    uint8_t *p = n && n <= 524288 ? (uint8_t *)psNew(n + 1) : nullptr;
    FILE *f = p ? fopen(full.c_str(), "rb") : nullptr;
    const bool ok = f && fread(p, 1, n, f) == n;
    if (f) fclose(f);
    if (!ok) { psFree(p); why = "файл не читается"; return false; }
    if (!strcasecmp(ext, ".mml")) { uint8_t *m = notesToMid((const char *)p, n, why); psFree(p); if (!m) return false; p = m; }
    { std::lock_guard<std::mutex> g(s_lock); forgetAll(); strlcpy(s_song, base, sizeof s_song); }
    if (!postSong(p, n, false)) { psFree(p); return false; }
    return true;
  }
  Session *s = newSession(262144);
  if (!s) { why = "не хватило памяти"; return false; }
  s->path = psCopy(full.c_str());
  s->enough = 32768;
  strlcpy(s->name, base, sizeof s->name);
  if (char *d = strrchr(s->name, '.')) *d = 0;
  s->live = true; s->refs++;                           // the order's own
  const Hold mine(s);
  { std::lock_guard<std::mutex> g(s_lock); if (next) { letGo(s_then); s_then = s; } else { forgetAll(); s_now = s; } }
  if (!post({next ? STREAM_NEXT : STREAM, s, 0, 0, {}})) { drop(s); std::lock_guard<std::mutex> g(s_lock); if (s_now == s) letGo(s_now); if (s_then == s) letGo(s_then); why = "панель занята"; return false; }
  if (!startNet(s, false)) { why = "не хватило памяти"; return false; }
  return true;
#else
  why = "нет SD-карты";
  return false;
#endif
}
static bool queueStep(int by, bool next, String &why) {
  for (int tries = 0; tries < 20; tries++) {           // a file that is not there any more is stepped over
    char rel[204];
    { std::lock_guard<std::mutex> g(s_lock);
      if (!Q || !Q->n) return false;
      const int to = Q->at - (Q->ahead ? 1 : 0) + by;
      if (to < 0 || to >= Q->n) return false;
      Q->at = to; Q->ahead = next;
      strlcpy(rel, Q->name[Q->at], sizeof rel); }
    if (playPath(rel, next, true, why)) return true;
    if (next) { std::lock_guard<std::mutex> g(s_lock); Q->at -= by; Q->ahead = false; return false; }
  }
  return false;
}

bool soundFile(const char *path, SoundBy by, String &why) {
  if (!allowed(by, why)) return false; s_screens = by == SOUND_SCREEN;
  if (!cardPath(path)) { why = "только папки music, records и sounds"; return false; }
  if (s_ma) s_ma->yield();
  { std::lock_guard<std::mutex> g(s_lock); queueClear(); }
  return playPath(path, false, false, why);
}

bool soundFolder(const char *path, bool shuffle, SoundBy by, String &why) {
  if (!allowed(by, why)) return false; s_screens = by == SOUND_SCREEN;
  if (!cardPath(path)) { why = "только папки music, records и sounds"; return false; }
#if defined(AGENT_ENABLED)
  if (!sdCardIn()) { why = "нет SD-карты"; return false; }
  if (!Q) { void *p = psNew(sizeof(Queue)); if (!p) { why = "не хватило памяти"; return false; } Q = new (p) Queue; }
  // this folder and the ones in it, two deep; read aside, then put in place
  char **found = (char **)psNew(500 * sizeof(char *));
  if (!found) { why = "не хватило памяти"; return false; }
  int n = 0;
  String dirs[24]; int nd = 1;
  dirs[0] = path;
  for (int k = 0; k < nd; k++) {
    DIR *d = opendir((String(sdRoot()) + dirs[k]).c_str());
    while (dirent *e = d ? readdir(d) : nullptr) {
      if (e->d_name[0] == '.') continue;
      const String rel = dirs[k] + "/" + e->d_name;
      if (e->d_type == DT_DIR) { if (nd < 24 && std::count(rel.begin(), rel.end(), '/') <= std::count(path, path + strlen(path), '/') + 2) dirs[nd++] = rel; }
      else if (isAudio(e->d_name) && n < 500 && rel.length() < 200) found[n++] = psCopy(rel.c_str());
    }
    if (d) closedir(d);
  }
  std::sort(found, found + n, [](const char *a, const char *b) { return strcasecmp(a, b) < 0; });
  if (shuffle) for (int i = n - 1; i > 0; i--) std::swap(found[i], found[esp_random() % (i + 1)]);
  { std::lock_guard<std::mutex> g(s_lock); queueClear(); memcpy(Q->name, found, n * sizeof(char *)); Q->n = n; Q->shuffle = shuffle; }
  psFree(found);
  if (!n) { why = "в папке нет музыки"; return false; }
  if (s_ma) s_ma->yield();
  return queueStep(1, false, why);
#else
  why = "нет SD-карты";
  return false;
#endif
}
bool soundSkip(int by) { String why; return queueStep(by, false, why); }

bool soundRecord(bool on, bool mix, String &why) {
  if (!on) {
    R.stop = true;
    std::lock_guard<std::mutex> g(s_lock);
    if (s_now) s_now->keep = false;
    return true;
  }
#if defined(AGENT_ENABLED)
  if (!S || !sdCardIn()) { why = "нет SD-карты"; return false; }
  if (!(s_streaming || s_songOn || s_signalOn || s_voiceOn)) { why = "сейчас ничего не звучит"; return false; }
  char name[64] = "";
  { std::lock_guard<std::mutex> g(s_lock);
    if (s_now && s_now->radio && !mix && (s_now->fmt == SND_MP3 || s_now->fmt == SND_AAC)) { s_now->keep = true; return true; }
    strlcpy(name, s_now ? s_now->name : s_song, sizeof name); }
  if (R.on) return true;
  if (!recordName(R.path, sizeof R.path, name, "wav")) { why = "нет SD-карты"; return false; }
  R.stop = false; R.seconds = 0; R.on = true;
  if (xTaskCreatePinnedToCore(recordTask, "sndrec", 4096, nullptr, 2, nullptr, 0) == pdPASS) return true;
  R.on = false; why = "не хватило памяти";
  return false;
#else
  why = "нет SD-карты";
  return false;
#endif
}

void soundStop() {
  if (s_ma) s_ma->yield();
  { std::lock_guard<std::mutex> g(s_lock); forgetAll(); letGo(s_say); queueClear(); psFree(s_backUrl); s_backUrl = nullptr; }
  if (s_gone) return;
  post({STREAM_STOP, nullptr, 0, 0, {}}); post({SONG_STOP, nullptr, 0, 0, {}}); post({QUIET, nullptr, 0, 0, {}});
}
void soundQuiet() { { std::lock_guard<std::mutex> g(s_lock); letGo(s_say); } if (!s_gone) post({QUIET, nullptr, 0, 0, {}}); }
void soundPause(bool on) { if (!s_gone || s_paused) post({PAUSE, nullptr, 0, on, {}}); }   // a paused track outlives the task
struct Fade { uint32_t from = 0, ms = 0; bool out = false; } s_fade;      // loop() only
uint32_t s_wakeId = 0, s_wakeMs = 0;                                                    // a station the schedule started must be heard by then
static void fade(bool out, uint32_t ms) { s_fresh = false; s_fade.from = millis(); s_fade.ms = ms; s_fade.out = out; if (!out && !s_gone) post({VOLUME, nullptr, 0, 0, {}}); }
static void fadeLoop() {
  if (s_wakeMs) {
    std::lock_guard<std::mutex> g(s_lock);
    if ((s_streaming && !s_filling) || !s_now || s_now->id != s_wakeId) s_wakeMs = 0;       // it is heard, or something else was asked for
  }
  if (s_fade.ms && s_fade.out && s_fresh) { s_fade.ms = 0; if (!s_gone) post({VOLUME, nullptr, 0, s_volume, {}}); }
  if (s_wakeMs && (int32_t)(millis() - s_wakeMs) > 0) {
    String why; s_wakeMs = 0; s_fade.ms = 0;
    dbgLogf("[sound] the station did not come: the signal instead\n");
    soundStop(); post({VOLUME, nullptr, 0, s_volume, {}}); soundSignal("morning", SOUND_OWNER, why);
  }
  if (!s_fade.ms) return;
  if (!s_fade.out && s_wakeMs) { s_fade.from = millis(); return; }        // it rises from the first sound, not from the asking
  static uint32_t last = 0;
  if (millis() - last < 100) return;
  last = millis();
  const uint32_t t = millis() - s_fade.from;
  if (t >= s_fade.ms) { s_fade.ms = 0; if (s_fade.out) soundStop(); if (!s_gone) post({VOLUME, nullptr, 0, s_volume, {}}); return; }
  const int v = s_volume, k = (int)(v * (s_fade.out ? s_fade.ms - t : t) / s_fade.ms);
  if (!s_gone) post({VOLUME, nullptr, 0, k, {}});
}
bool soundTask(const char *what, String &said) {
  String why; bool ok;
  if (!strcmp(what, "stop")) { if (!s_gone) fade(true, 12000); said = "затихает"; return true; }
  if (!strncmp(what, "volume ", 7)) { soundVolume(atoi(what + 7)); said = String("громкость ") + s_volume; return true; }
  if (!strcmp(what, "record") || !strcmp(what, "record stop")) { ok = soundRecord(!what[6], false, why); said = ok ? what[6] ? "запись окончена" : "запись идёт" : "запись: " + why; return ok; }
  if (what[0] == '/') { const char *dot = strrchr(what, '.'); ok = dot && !strchr(dot, '/') ? soundFile(what, SOUND_OWNER, why) : soundFolder(what, false, SOUND_OWNER, why); }
  else ok = soundFind(what, SOUND_OWNER, why);
  if (ok) {
    s_wakeMs = 0;
    { std::lock_guard<std::mutex> g(s_lock); if (s_now && s_now->radio) { s_wakeId = s_now->id; s_wakeMs = (millis() + 30000) | 1; } }
    fade(false, 20000);
  } else ok = soundSignal(what, SOUND_OWNER, why);
  said = ok ? String("играет ") + what : "не заиграло: " + why;
  return ok;
}
void soundVolume(int v) {
  v = constrain(v, 0, 100);
  s_fade.ms = 0;
  s_volume = v; C.volume = v; s_saveMs = millis(); s_saveConfig = true;
  if (!s_gone) post({VOLUME, nullptr, 0, v, {}});
}
void soundLook(int n) { C.look = constrain(n, 0, 5); s_saveConfig = true; s_saveMs = millis(); }
int soundVolumeNow() { return s_volume; }

bool soundSave(const char *name, const char *notes, String &why) {
  const String f = String(name) + ".mml";
  if (!fileName(f.c_str())) { why = "имя латиницей, цифры, - и _"; return false; }
  size_t n = 0;
  uint8_t *p = notesToMid(notes, n, why);
  if (!p) return false;
  psFree(p);
#if defined(AGENT_ENABLED)
  if (sdCardIn()) {
    mkdir((String(sdRoot()) + "/music").c_str(), 0755); mkdir((String(sdRoot()) + "/music/synth").c_str(), 0755);
    const String rel = "/music/synth/" + f, full = String(sdRoot()) + rel;
    FILE *o = fopen((full + ".part").c_str(), "wb");
    bool ok = o && fwrite(notes, 1, strlen(notes), o) == strlen(notes);
    if (o) ok = fclose(o) == 0 && ok;
    if (ok) { remove(full.c_str()); ok = rename((full + ".part").c_str(), full.c_str()) == 0; }
    if (ok) { why = rel; return true; }
  }
#endif
  if (!writeFile((String(kMusic) + "/" + f).c_str(), (const uint8_t *)notes, strlen(notes))) { why = "не записалось"; return false; }
  why = "в памяти панели, " + f;
  return true;
}
bool soundRead(const char *name, String &notes) {
  String f = strrchr(name, '/') ? strrchr(name, '/') + 1 : name;
  if (!f.endsWith(".mml")) f += ".mml";
  if (!fileName(f.c_str())) return false;
  size_t n = 0;
  uint8_t *p = nullptr;
#if defined(AGENT_ENABLED)
  if (sdCardIn()) if (FILE *o = fopen((String(sdRoot()) + "/music/synth/" + f).c_str(), "rb")) {
    p = (uint8_t *)psNew(12001);
    if (p) n = fread(p, 1, 12000, o);
    fclose(o);
  }
#endif
  if (!p) p = readFile((String(kMusic) + "/" + f).c_str(), 12000, n);
  if (!p) return false;
  notes = (const char *)p;
  psFree(p);
  return true;
}
bool soundReport(const char *notes, String &said, String &why) {
  size_t n = 0;
  uint8_t *m = notesToMid(notes, n, why);
  if (!m) return false;
  uint32_t end[16] = {}, many[16] = {}, tick = 0, most = 0;
  uint8_t run = 0;
  for (size_t i = 22; i + 2 < n;) {                  // one track, ours: header 14, track head 8
    uint32_t d = 0;
    while (i < n && m[i] & 128) d = d << 7 | (m[i++] & 127);
    d = d << 7 | m[i++];
    tick += d;
    uint8_t st = m[i];
    if (st & 128) { i++; if (st < 0xF0) run = st; } else st = run;
    if (st == 0xFF) { i++; const uint8_t l = m[i++]; i += l; continue; }
    const uint8_t k = st & 0xF0;
    if (k == 0x80 || k == 0x90) { end[st & 15] = tick; if (k == 0x90) many[st & 15]++; }
    i += k == 0xC0 || k == 0xD0 ? 1 : 2;
  }
  psFree(m);
  for (const uint32_t e : end) most = e > most ? e : most;
  bool even = true;
  said = "партии в долях:";
  for (int c = 0; c < 16; c++) if (many[c]) {
    const uint32_t beats = (end[c] + 479) / 480;     // up to the beat its last note ends in
    said += String(" #") + (c + 1) + " " + beats + (many[c] ? String(" (нот ") + many[c] + ")" : String());
    if (most > end[c] + 960) even = false;
  }
  if (!even) said += ". Партии кончаются врозь: проверь, так ли задумано";
  return true;
}
bool soundKeep(const char *url, const char *name, String &why) {
  ns32_radio::Station st;
  bool ok = ns32_radio::StationList::parse(std::string(url) + "\t" + name + "\t", st);
  if (ok) { std::lock_guard<std::mutex> g(s_lock); ok = s_stations.add(st); }
  if (ok) ok = saveStations();
  if (!ok) why = "станция не подходит или список полон";
  return ok;
}
// Somebody speaks to the panel: a song goes quiet, a station leaves altogether. It would be in the recording, and the
// recording, the recogniser and the spoken answer need the internal RAM it holds (7 KB were left with all of them at once).
void soundHush(bool on) {
  s_listening = on;
  if (on) stepAside();
  if (!s_gone) post({HUSH, nullptr, 0, on, {}});
}
bool soundHearing(String &u, String &h, String &s) { u = C.hearUrl; h = C.hearHeader; s = C.hearSecret; return u.length() > 0; }
bool soundOwnVoice() { return C.sayUrl.length() > 0; }
bool soundCanSpeak() { std::lock_guard<std::mutex> g(s_lock); return C.sayUrl.length() || s_lentUrl.length(); }
void soundLend(const String &url, const String &key) { std::lock_guard<std::mutex> g(s_lock); if (key.indexOf('\n') < 0 && key.indexOf('\r') < 0) { s_lentUrl = url; s_lentKey = key; } }
String soundPlayerName() { return C.name; }
#if defined(AGENT_ENABLED)
bool soundHasVoice() { return speakersPanel() && soundCanSpeak(); }
#else
bool soundHasVoice() { return soundOwnVoice(); }
#endif
void soundAnswer(const char *text) {
  if (!C.speak || !soundHasVoice() || !text[0] || !strcmp(text, ".")) return;
  String why;
  if (!soundSay(text, SOUND_OWNER, why)) dbgLogf("[sound] the answer was not said: %s\n", why.c_str());
}

// Files of the card whose name, or whose folder's name, has the words; four folders deep.
#if defined(AGENT_ENABLED)
static int searchCard(const String &rel, const char *query, int depth, int left, const std::function<void(const String &)> &each) {
  DIR *d = opendir((String(sdRoot()) + rel).c_str());
  while (dirent *e = d && left > 0 ? readdir(d) : nullptr) {
    if (e->d_name[0] == '.') continue;
    const String at = rel + "/" + e->d_name;
    String plain = e->d_name; plain.replace("_", " ");
    if (e->d_type == DT_DIR) {
      if (has(plain.c_str(), query)) { each(at + "/"); left--; }
      else if (depth < 4) left = searchCard(at, query, depth + 1, left, each);
    } else if (isAudio(e->d_name) && has(plain.c_str(), query)) { each(at); left--; }
  }
  if (d) closedir(d);
  return left;
}
#endif
bool soundForget(const char *name, String &why) {
  int at = -1, n = 0;
  { std::lock_guard<std::mutex> g(s_lock);
    for (size_t i = 0; i < s_stations.size(); i++) if (name[0] && has(s_stations.at(i).name.c_str(), name)) { at = i; n++; }
    if (n == 1) { why = s_stations.at(at).name.c_str(); s_stations.del(at); } }
  if (n != 1) { why = n ? "под это название подходит несколько станций: назови точнее" : "такой станции в избранном нет"; return false; }
  return saveStations();
}
void soundLibrary(const char *path, const char *query, String &out) {
  const bool all = !query[0];
  { std::lock_guard<std::mutex> g(s_lock);
    String t;
    for (size_t i = 0; i < s_stations.size(); i++) if (all || has(s_stations.at(i).name.c_str(), query)) t += (t.length() ? "; " : "") + String(s_stations.at(i).name.c_str());
    if (t.length()) out += "станции: " + t + "\n"; }
  String t;
  File d = LittleFS.open(kMusic);
  while (File f = d ? d.openNextFile() : File()) if (isAudio(f.name()) && (all || has(f.name(), query))) t += (t.length() ? "; " : "") + String(f.name());
  if (t.length()) out += "песни в памяти панели: " + t + "\n";
#if defined(AGENT_ENABLED)
  if (!sdCardIn()) out += "SD-карты нет";
  else if (all) {
    if (!cardPath(path)) path = "/music";
    t = "";
    int n = 0;
    DIR *h = opendir((String(sdRoot()) + path).c_str());
    while (dirent *e = h ? readdir(h) : nullptr) if (e->d_name[0] != '.' && (e->d_type == DT_DIR || isAudio(e->d_name)) && ++n <= 80) t += (t.length() ? "; " : "") + String(e->d_name) + (e->d_type == DT_DIR ? "/" : "");
    if (h) closedir(h);
    out += String("на карте в ") + path + ": " + (t.length() ? t : String("пусто")) + (n > 80 ? "; и ещё " + String(n - 80) : String());
  } else { t = ""; searchCard("/music", query, 0, 40, [&](const String &f) { t += (t.length() ? "; " : "") + f; }); searchCard("/records", query, 0, 10, [&](const String &f) { t += (t.length() ? "; " : "") + f; }); out += t.length() ? "на карте: " + t : String("на карте такого нет"); }
#endif
}

bool soundMusic() { return (s_streaming || s_songOn) && !s_paused && !s_screens; }
bool soundHoldsI2s() { return !s_gone || s_wanted; }

bool soundTap(int16_t *lr, int n) {
  if (!S || s_gone || !(s_streaming || s_songOn || s_signalOn || s_voiceOn)) return false;
  if (n > 4096) n = 4096;
  const uint32_t from = s_tapAt - n;
  for (int i = 0; i < n; i++) { const int16_t *p = S->tap + ((from + i) % kTap) * 2; lr[2 * i] = p[0]; lr[2 * i + 1] = p[1]; }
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
  if (s_now) { o = s_now->slim ? "играет Music Assistant" : s_now->path ? String("играет файл ") + s_now->name : String(s_now->eof && !s_streaming ? "не играет станция " : "играет станция ") + s_now->name; if (s_now->title[0]) o += String(", ") + s_now->title; if (s_now->why[0]) o += String(" (") + s_now->why + ")"; }
  else if (s_songOn) o = String("играет песня ") + s_song;
  else o = "молчит";
  if (s_paused) o += ", пауза";
  o += String("; громкость ") + s_volume;
}

void soundJson(JsonObject o) {
  std::lock_guard<std::mutex> g(s_lock);
  o["volume"] = (int)s_volume; o["paused"] = (bool)s_paused;
  o["kind"] = s_now ? s_now->slim ? "ma" : s_now->path ? "file" : "radio" : s_songOn ? "song" : "";
  if (s_now) {
    o["name"] = s_now->name; o["title"] = s_now->title; o["why"] = s_now->why; o["wait"] = !s_streaming || s_filling;
    o["codec"] = s_codecName; o["rate"] = (uint32_t)s_rate; o["kbps"] = (uint32_t)s_kbps; o["at"] = s_playedMs / 1000; o["buffer"] = s_now->ring.used();
  } else if (s_songOn) { o["name"] = s_song; o["at"] = s_songAt / 1000; o["length"] = s_songLen / 1000; }
  if (Q && Q->n) { o["track"] = Q->at + (Q->ahead ? 0 : 1); o["tracks"] = Q->n; }
  o["rec"] = R.on || (s_now && s_now->keep); if (R.on) o["recSeconds"] = (uint32_t)R.seconds;
  o["signal"] = (bool)s_signalOn; o["speech"] = (bool)s_voiceOn;
#if defined(XIAO_LINK_ENABLED)
  o["via"] = s_now && s_far.s == s_now ? "sense" : "";
  if (s_far.s) { o["ahead"] = (int32_t)(s_far.to - s_far.at); o["lost"] = s_far.lost; }       // what the Sense has for us; pieces asked for again
#endif
  o["on"] = !s_gone; o["codecMissing"] = s_codecMissing; o["load"] = s_load / 10.0f; o["gaps"] = (uint32_t)s_gaps; o["shed"] = (uint32_t)s_shed; o["gave"] = (uint32_t)s_gave;
  o["recorded"] = s_instr.own; { JsonArray k = o["fromCard"].to<JsonArray>(); for (const auto &x : s_instr.kept) if (x.program) k.add(x.program); }
  o["stackAudio"] = s_stackAudio; o["stackNet"] = s_stackNet; o["internalCost"] = s_costInternal;
  JsonObject m = o["ma"].to<JsonObject>();
  m["on"] = C.ma; m["up"] = s_ma && s_ma->up; m["host"] = s_ma ? s_ma->host : ""; m["set"] = C.maHost; m["name"] = C.name;
  o["screens"] = C.screens; o["night"] = C.night; o["hourly"] = C.hourly; o["quarters"] = C.quarters; o["clock"] = chimes::kClocks[C.clock].id; o["speak"] = C.speak;
  o["sayUrl"] = C.sayUrl; o["sayVoice"] = C.sayVoice; o["sayHeader"] = C.sayHeader; o["sayKey"] = C.saySecret.length() > 0;
  o["hearUrl"] = C.hearUrl; o["hearHeader"] = C.hearHeader; o["hearKey"] = C.hearSecret.length() > 0;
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
  JsonArray cl = o["clocks"].to<JsonArray>();
  for (const auto &k : chimes::kClocks) { JsonObject x = cl.add<JsonObject>(); x["id"] = k.id; x["ru"] = k.ru; x["what"] = k.what; }
}

void soundRadio(SoundRadio *r) {
  *r = {};
  std::lock_guard<std::mutex> g(s_lock);
  r->stations = (int)s_stations.size(); r->volume = s_volume; r->paused = s_paused;
  if (!s_now || !s_now->radio) return;
  r->on = true; r->wait = !s_streaming || s_filling; r->silent = r->wait && s_now->why[0];      // silent: it was asked and does not answer
  strlcpy(r->name, s_now->name, sizeof r->name); strlcpy(r->title, s_now->title, sizeof r->title);
  for (size_t i = 0; i < s_stations.size() && !r->station; i++) if (s_stations.at(i).name.compare(0, sizeof s_now->name - 1, s_now->name) == 0) r->station = (int)i + 1;
}
bool soundStation(int i, char *name, int n) {
  std::lock_guard<std::mutex> g(s_lock);
  if (i < 1 || i > (int)s_stations.size()) return false;
  strlcpy(name, s_stations.at(i - 1).name.c_str(), n);
  return true;
}
bool soundTune(int i, String &why) {
  std::string url, name;
  { std::lock_guard<std::mutex> g(s_lock); if (i < 1 || i > (int)s_stations.size()) return false; url = s_stations.at(i - 1).url; name = s_stations.at(i - 1).name; }
  return soundUrl(url.c_str(), name.c_str(), SOUND_OWNER, why);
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
// The radio for a picture of it. It may be tuned only with a hand at the knob: a script from the gallery starts nothing by itself.
static void luaRadio(PxSndRadio *r) {
  std::lock_guard<std::mutex> g(s_lock);
  r->look = C.look; r->stations = (int)s_stations.size(); r->volume = s_volume; r->paused = s_paused;
  if (!s_now || !s_now->radio) return;
  r->on = 1; r->wait = !s_streaming || s_filling; r->kbps = s_kbps; r->at = s_playedMs / 1000;
  r->buffer = (float)s_now->ring.used() / s_now->ring.size();
  strlcpy(r->name, s_now->name, sizeof r->name); strlcpy(r->title, s_now->title, sizeof r->title);
  r->title[nc::utf8_cut(r->title, strlen(r->title), sizeof r->title - 1)] = 0;
  for (size_t i = 0; i < s_stations.size() && !r->now; i++) if (s_stations.at(i).name.compare(0, sizeof r->name - 1, r->name) == 0) r->now = (int)i + 1;
}
static int luaStation(int i, char *name, int n) {
  std::lock_guard<std::mutex> g(s_lock);
  if (i < 1 || i > (int)s_stations.size()) return 0;
  strlcpy(name, s_stations.at(i - 1).name.c_str(), n);
  return 1;
}
static int luaTune(int i) {
#if defined(LUA_EFFECTS_ENABLED)
  if (!luaEffectsKnobHeld()) return 0;
  if (!i) { soundStop(); return 1; }
  std::string url, name;
  { std::lock_guard<std::mutex> g(s_lock); if (i > (int)s_stations.size()) return 0; url = s_stations.at(i - 1).url; name = s_stations.at(i - 1).name; }
  String why;
  return soundUrl(url.c_str(), name.c_str(), SOUND_OWNER, why);
#else
  return 0;
#endif
}
static int luaVolume(int v) {
#if defined(LUA_EFFECTS_ENABLED)
  if (luaEffectsKnobHeld()) { soundVolume(v); return 1; }
#endif
  return 0;
}
static int luaLook(int n) {
#if defined(LUA_EFFECTS_ENABLED)
  if (luaEffectsKnobHeld()) { C.look = (uint8_t)n; s_saveConfig = true; s_saveMs = millis(); return 1; }
#endif
  return 0;
}
static void luaSong(PxSndSong *o) {
  std::lock_guard<std::mutex> g(s_lock);
  o->volume = s_volume; o->paused = s_paused;
  if (Q && Q->n) { o->track = Q->at + (Q->ahead ? 0 : 1); o->tracks = Q->n; }
  if (s_now) {
    o->on = 1; o->at = s_playedMs / 1000.f;
    strlcpy(o->kind, s_now->slim ? "ma" : s_now->path ? "file" : "radio", sizeof o->kind);
    strlcpy(o->name, s_now->name, sizeof o->name); strlcpy(o->title, s_now->title, sizeof o->title);
    o->title[nc::utf8_cut(o->title, strlen(o->title), sizeof o->title - 1)] = 0;
  } else if (s_songOn) {
    o->on = 1; o->at = s_songAt / 1000.f; o->length = s_songLen / 1000.f;
    strcpy(o->kind, "song"); strlcpy(o->name, s_song, sizeof o->name);
  }
}
// What reads the card or asks the network is done by soundLoop(), one at a time: a picture does not wait for it.
struct LuaWish { char what[404]; volatile uint8_t kind; bool flag; };      // kind 0: none; 1 a saved piece, 2 a file or a folder, 3 speech
static PSRAM_OBJECT(LuaWish, s_wish);
static uint32_t s_luaRun = 0;                         // the showing of a screen whose music plays, 0 none
static bool luaTrying() {
#if defined(LUA_EFFECTS_ENABLED)
  return luaEffectsTrying();
#else
  return false;
#endif
}
static uint32_t luaRun() {
#if defined(LUA_EFFECTS_ENABLED)
  int16_t id; uint32_t run = 0, clicks; bool open = false;
  luaEffectsFx(&id, &run, &clicks, &open);
  return luaEffectOnScreen() ? run + 1 : 0;         // counted from its choice: its load may already ask for music
#else
  return 0;
#endif
}
static int luaAsk(uint8_t kind, const char *what, bool flag) {
  if (luaTrying()) return 1;
  String why;
  if (!allowed(SOUND_SCREEN, why) || s_wish.kind) return 0;
  strlcpy(s_wish.what, what, sizeof s_wish.what);
  s_wish.what[nc::utf8_cut(s_wish.what, strlen(s_wish.what), sizeof s_wish.what - 1)] = 0;
  s_wish.flag = flag;
  s_wish.kind = kind;
  return 1;
}
static int luaMusic(const char *s, int loop) {
  if (luaTrying()) return 1;
  if (fileName(s) && strlen(s) >= 3) return luaAsk(1, s, loop);              // "1_orkestr"; notes of a word are too short to matter
  String why;
  if (!soundNotes(s, loop, SOUND_SCREEN, why)) return 0;
  s_luaRun = luaRun();
  return 1;
}
static int luaFile(const char *p, int shuffle) { return luaAsk(2, p, shuffle); }
static int luaSay(const char *s) { return luaAsk(3, s, false); }
static int luaNote(int program, int key, int velocity, float seconds, float pan) {
  if (luaTrying()) return 1;
  static uint32_t from = 0, many = 0;                  // the effect's task alone
  String why;
  if (!allowed(SOUND_SCREEN, why)) return 0;
  if (millis() - from > 1000) { from = millis(); many = 0; }
  if (++many > 40) return 0;
  return post({NOTE, nullptr, 0, program << 16 | key << 8 | velocity, {SND_SINE, 0, 0, seconds, 0, pan}});
}
static int luaStep(int by) {
#if defined(LUA_EFFECTS_ENABLED)
  if (!luaEffectsKnobHeld()) return 0;
  if (by) return soundSkip(by);
  soundPause(!s_paused);
  return 1;
#else
  return 0;
#endif
}
static void luaWishLoop() {                              // soundLoop()
  if (s_luaRun && s_luaRun != luaRun()) { s_luaRun = 0; soundStop(); }       // the screen is left: its music goes with it
  if (!s_wish.kind) return;
  String why;
  bool ok = false;
  const uint8_t k = s_wish.kind;
  if (k == 3) ok = soundSay(s_wish.what, SOUND_SCREEN, why);
  else if (k == 2) {
    const char *dot = strrchr(s_wish.what, '.');
    ok = dot && !strchr(dot, '/') ? soundFile(s_wish.what, SOUND_SCREEN, why) : soundFolder(s_wish.what, s_wish.flag, SOUND_SCREEN, why);
  } else {
    String notes;
    if (soundRead(s_wish.what, notes)) ok = soundNotes(notes.c_str(), s_wish.flag, SOUND_SCREEN, why);
    else if (!(ok = soundSong(s_wish.what, s_wish.flag, SOUND_SCREEN, why))) why = String("no such piece: ") + s_wish.what;
  }
  if (ok && k != 3) s_luaRun = luaRun();
  if (!ok) dbgLogf("[sound] a screen asked, and: %s\n", why.c_str());
  s_wish.kind = 0;
}
static const PxSndHost kLuaHost = {luaPlay, luaTone, luaStop, luaLevels, luaTap, luaRadio, luaStation, luaTune, luaVolume, luaLook,
                                   luaSong, luaMusic, luaFile, luaSay, luaNote, luaStep};

// ============================================================ setup and loop
#if defined(XIAO_LINK_ENABLED)
void soundFarTake(const lnk::Frame &f) { if (S) s_far.take(f); }
bool soundFarBusy() { return S && s_far.s; }
#else
void soundFarTake(const lnk::Frame &) {}
bool soundFarBusy() { return false; }
#endif
void soundRoomAsk() {
  s_asked++;
  for (const uint32_t t0 = millis(); s_onLine > 0 && millis() - t0 < 400;) vTaskDelay(pdMS_TO_TICKS(10));
}
void soundRoomDone() { s_asked--; }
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
  dbgLogf("[sound] RTC memory: %u in one piece of %u\n", (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_RTCRAM), (unsigned)heap_caps_get_free_size(MALLOC_CAP_RTCRAM));
  s_netHome.make("sndnet", kNetHome, 3, 0, netRun);          // the bigger first
  s_audioHome.make("sound", kAudioStack, 4, 1, audioTask);
  s_ma->tryMs = millis() + 8000;
}
__attribute__((constructor)) static void behindLua() { luaSndHost = &kLuaHost; }

void soundLoop() {
  if (!S) return;
  luaWishLoop();
  // the task, and the codec round it
  if (s_task && s_gone) { s_task = nullptr; s_clock = false; }
  if (!s_task && s_wanted && !s_codecMissing && (int32_t)(millis() - s_retryMs) >= 0 && !audioI2sBusy()) {
    s_gone = false; s_codec = false; s_ending = false; s_silenced = false; s_lastMs = millis();
    const size_t before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    if (s_audioHome.start(nullptr)) { s_task = s_audioHome.h; s_costInternal = 0; }
    else if (xTaskCreatePinnedToCore(audioTask, "sound", kAudioStack, nullptr, 4, &s_task, 1) != pdPASS) {
      s_task = nullptr; s_gone = true; s_retryMs = millis() + 3000;
      dbgLogf("[sound] no memory for the task\n");
    } else s_costInternal = before - heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  }
  if (s_task && s_clock && !s_codec && !s_ending) {
    static uint8_t silent = 0;                       // one bad turn on a shared bus is not a missing codec: ten are
    if (es8311::begin()) { es8311::mute(false); digitalWrite(kAmp, HIGH); silent = 0; s_codec = true; }
    else if (++silent >= 10) { s_codecMissing = s_codec = true; dbgLogf("[sound] no ES8311 answers at 0x18\n"); }
  }
#if defined(XIAO_LINK_ENABLED)
  s_far.loop();
#endif
  if (s_nets == 0) {
    Session *s;
    { std::lock_guard<std::mutex> g(s_lock); s = s_start; s_start = nullptr; }
    if (s) {
      ns32_radio::Url u;
      const bool tls = s->ip || s->path ? s->tls : ns32_radio::parse_url(s->url, u) && u.tls;
      if (!s->stop) startNet(s, tls, true);
      drop(s);
    }
  }
  s_instr.loop();
  if (s_ending && !s_silenced) { digitalWrite(kAmp, LOW); es8311::end(); s_silenced = true; }
  s_ma->loop();
  for (int i = 0; i < 8; i++) {
    uint8_t e;
    { std::lock_guard<std::mutex> g(s_lock); if (S->evOut == S->evIn) break; e = S->ev[S->evOut]; S->evOut = (S->evOut + 1) % kEvents; }
    if (e == EV_READ) { String why; queueStep(1, true, why); }                       // the next file, before this one is out
    else if (e == EV_NEXT) { std::lock_guard<std::mutex> g(s_lock); if (Q) Q->ahead = false; if (s_then) { drop(s_now); s_now = s_then; s_then = nullptr; } }
    else if (e == EV_DONE) {
      bool more;
      { std::lock_guard<std::mutex> g(s_lock); more = Q && Q->at + 1 < Q->n; if (!more) { letGo(s_now); s_song[0] = 0; } }
      if (more) { String why; queueStep(1, false, why); }
    } else s_ma->event((Event)e);
  }
  { std::lock_guard<std::mutex> g(s_lock); if (s_say && s_say->eof && !s_voiceOn) letGo(s_say); }
  static uint32_t busyMs = 0;
  bool busy = s_listening || s_voiceOn;
#if defined(AGENT_ENABLED)
  busy = busy || agentThinking();
#endif
  if (busy) busyMs = millis();
  if (s_backUrl && millis() - busyMs > 1500) {
    char *url = nullptr, name[64] = "";
    { std::lock_guard<std::mutex> g(s_lock); if (!s_say) { url = s_backUrl; s_backUrl = nullptr; strlcpy(name, s_backName, sizeof name); if (s_now || s_songOn) { psFree(url); url = nullptr; } } }
    if (url) { String why; soundUrl(url, name, SOUND_OWNER, why); psFree(url); }
  }
  analyse();
#if defined(VOICE_IN_ENABLED)
  voiceInLoop();
#endif
  if (s_saveConfig && millis() - s_saveMs > 3000) { s_saveConfig = false; saveConfig(); }
  screenLoop();
  fadeLoop();
  clockLoop();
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
// A folder of the card: folders first, then what can be played. The sizes, and no other part of the card.
static void listCard(const char *path) {
  JsonDocument d(psramJson());
#if defined(AGENT_ENABLED)
  if (!cardPath(path) || !sdCardIn()) { server.send(400, "application/json", "{\"success\":false,\"error\":\"нет SD-карты или такой папки\"}"); return; }
  if (!strcmp(path, "/music") || !strcmp(path, "/records")) mkdir((String(sdRoot()) + path).c_str(), 0755);
  d["success"] = true; d["path"] = path;
  JsonArray dirs = d["dirs"].to<JsonArray>(), files = d["files"].to<JsonArray>();
  const String base = String(sdRoot()) + path;
  DIR *h = opendir(base.c_str());
  int n = 0;
  while (dirent *e = h ? readdir(h) : nullptr) {
    if (e->d_name[0] == '.' || n >= 300) continue;
    if (e->d_type == DT_DIR) { dirs.add(String(e->d_name)); n++; }
    else if (isAudio(e->d_name)) { struct stat st; JsonObject o = files.add<JsonObject>(); o["name"] = String(e->d_name); o["bytes"] = stat((base + "/" + e->d_name).c_str(), &st) == 0 ? (uint32_t)st.st_size : 0; n++; }
  }
  if (h) closedir(h);
#endif
  String s; serializeJson(d, s);
  server.send(200, "application/json", s);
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
  else if (!strcmp(op, "file")) ok = soundFile(d["path"] | "", SOUND_OWNER, why);
  else if (!strcmp(op, "folder")) ok = soundFolder(d["path"] | "/music", d["shuffle"] | false, SOUND_OWNER, why);
  else if (!strcmp(op, "skip")) { ok = soundSkip((d["by"] | 1) < 0 ? -1 : 1); why = "дальше ничего нет"; }
  else if (!strcmp(op, "record")) ok = soundRecord(d["on"] | true, d["mix"] | false, why);
  else if (!strcmp(op, "dir")) { listCard(d["path"] | "/music"); return; }
  else if (!strcmp(op, "stop")) soundStop();
  else if (!strcmp(op, "quiet")) soundQuiet();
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
#if defined(AGENT_TEST_HOST)
  else if (!strcmp(op, "low")) { s_low = d["value"] | (int)kLow; ok = true; }          // the twin's tests: pretend there is less
  else if (!strcmp(op, "tls")) {                      // one handshake with a computer of the test
    const uint32_t t0 = millis(); TlsClient t; t.setInsecure(); ok = t.connect(d["host"] | "", (uint16_t)(d["port"] | 443), 8000); why = String("нет связи, ") + (millis() - t0) + " мс";
  }
  else if (!strcmp(op, "hoard")) {                    // and really leave less: down to `value` bytes for Wi-Fi, 0 gives it back
    static void *held[24]; static int n = 0;
    while (n) heap_caps_free(held[--n]);
    for (const size_t left = d["value"] | 0; left && n < 24 && dmaRoom() > left + 1100;) if (!(held[n] = heap_caps_malloc(1024, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT))) break; else n++;
  }
#endif
  else if (!strcmp(op, "set")) {
    if (d["screens"].is<bool>()) C.screens = d["screens"];
    if (d["night"].is<bool>()) C.night = d["night"];
    if (d["hourly"].is<bool>()) C.hourly = d["hourly"];
    if (d["quarters"].is<bool>()) C.quarters = d["quarters"];
    if (d["clock"].is<const char *>()) { const int i = clockOf(d["clock"]); if (i >= 0) C.clock = i; }
    if (d["speak"].is<bool>()) C.speak = d["speak"];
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
    if (d["hearUrl"].is<const char *>()) { const String u = d["hearUrl"].as<const char *>(); if (u != C.hearUrl) C.hearSecret = ""; C.hearUrl = u; }
    if (d["hearHeader"].is<const char *>()) C.hearHeader = d["hearHeader"].as<const char *>();
    if (d["hearSecret"].is<const char *>() && strlen(d["hearSecret"])) C.hearSecret = d["hearSecret"].as<const char *>();
    for (String *x : {&C.hearHeader, &C.hearSecret}) if (x->indexOf('\n') >= 0 || x->indexOf('\r') >= 0) *x = "";
    if (C.sayHeader.indexOf('\n') >= 0 || C.sayHeader.indexOf('\r') >= 0 || C.saySecret.indexOf('\n') >= 0 || C.saySecret.indexOf('\r') >= 0) { C.sayHeader = C.saySecret = ""; ok = false; why = "в ключе перевод строки"; }
    s_saveConfig = true; s_saveMs = millis();
  }
  else if (!strcmp(op, "clock")) ok = soundClock(d["clock"] | "", -1, -1, d["h"] | -1, d["m"] | -1, why);
  else if (!strcmp(op, "names")) { JsonDocument n(psramJson()); n["success"] = true; soundNames(n.as<JsonObject>()); String s; serializeJson(n, s); server.send(200, "application/json", s); return; }
  else { ok = false; why = "bad op"; }
  answer(ok, why);
}
// A song from the browser: a file of a form, straight to the flash.
static File s_up; static String s_upName, s_upWhy; static size_t s_upSize = 0;
static void upload() {
  HTTPUpload &u = server.upload();  webAlive();
  const String part = String(kMusic) + "/.part";
  if (u.status == UPLOAD_FILE_START) {
    s_upWhy = ""; s_upSize = 0; s_upName = u.filename;
    if (webOriginForeign()) s_upWhy = "foreign";
    else if (s_upName != "synth.bank" && (!fileName(s_upName.c_str()) || !(s_upName.endsWith(".mid") || s_upName.endsWith(".mml")))) s_upWhy = "нужен файл .mid или .mml, имя латиницей";
    else if (!(s_up = LittleFS.open(part, "w"))) s_upWhy = "не записывается";
  } else if (u.status == UPLOAD_FILE_WRITE && !s_upWhy.length()) {
    s_upSize += u.currentSize;
    if (s_upSize > (s_upName == "synth.bank" ? 5u << 20 : 524288u)) s_upWhy = "файл слишком велик";
    else if (s_up.write(u.buf, u.currentSize) != u.currentSize) s_upWhy = "не хватило места";
  } else if (u.status == UPLOAD_FILE_END || u.status == UPLOAD_FILE_ABORTED) {
    if (s_up) s_up.close();
    if (u.status == UPLOAD_FILE_ABORTED) s_upWhy = "прервано";
    if (!s_upWhy.length() && s_upName.endsWith(".mid")) {
      size_t n = 0; uint8_t *p = readFile(part.c_str(), 524288, n);
      ns32_synth::SmfPlayer t;
      if (!p || !t.load(p, n, 48000, true)) s_upWhy = "это не MIDI";
    }
    if (s_upWhy.length()) LittleFS.remove(part); else if (!LittleFS.rename(part, s_upName == "synth.bank" ? String(kBank) : String(kMusic) + "/" + s_upName)) s_upWhy = "не записалось";
    else if (s_upName == "synth.bank" && !s_instr.own) s_instr.tried = false;        // read at once; a newer one after the next start
  }
}
void soundWebBegin() {
  server.on("/sound", HTTP_GET, []() { webSendPage(kSoundPage); });
  server.on("/api/sound", HTTP_GET, []() { if (S) answer(true); else server.send(503, "application/json", "{\"success\":false,\"error\":\"no sound\"}"); });
  server.on("/api/sound", HTTP_POST, handle);
  server.on("/api/sound/upload", HTTP_POST, []() { answer(!s_upWhy.length(), s_upWhy); }, upload);
}
#endif
