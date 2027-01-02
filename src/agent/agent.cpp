#include "agent.h"
#if defined(AGENT_ENABLED)

#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include "../net/tls_client.h"
#include <atomic>
#include <esp_heap_caps.h>
#include <functional>
#include <new>
#include <time.h>

#include "../config/config.h"
#include "../debug/dbg_log.h"
#include "../lua/lua_effects.h"
#include "../lua/lua_store.h"
#include "../net/net_broker.h"
#include "../network/network.h"
#include "../weather/weather.h"
#include "../web/web.h"
#include "../web/web_panel.h"
#include "../worldclock/worldclock.h"
#include "../yachtradar/yachtradar.h"
#include "agent_page.h"
#include "album.h"
#include "quick.h"
#include "../link/lights.h"
#include "errands.h"
#include "../control/control.h"
#include "../debug/sd_journal.h"
#include "agent_roots.h"
#include "live_data.h"
#include "nc_agent.h"
#include "nc_queue.h"
#include "panel_config.h"
#include "panel_card.h"
#include "panel_notes.h"
#include "../sdfiles/sd_files.h"
#include "panel_photo.h"
#include "screen_edit.h"
#if defined(TRANSIT_ENABLED)
#include "../transit/transitions.h"
#endif
#include "photo.h"
#include "photo_view.h"
#include "../night/night_clock.h"
#include "devices.h"
#include "settings_tool.h"
#include "panel_book.h"
#include "links.h"
#include "../sound/sound.h"
#if defined(MEDIAPLAYER_ENABLED)
#include "../media/media.h"
#endif
#include "../sound/speakers.h"
#include "../itelex/telex.h"
#include "../sound/voice_in.h"
#include "mcp_send.h"
#include "panel/links.h"
#include "image_send.h"
#include "../climate/climate.h"
#include "../link/link.h"
#include "../link/sense.h"
#include "../panel/panel.h"
#include "../viz/visualizer.h"
#include "panel/qr.h"
#include "../clips/clip_sd.h"
#include "panel_lua.h"

extern WebServer server;
extern bool httpForceViz, httpForceClock, httpForceAmbient;

using namespace nc;

namespace {

const size_t   kPoolLimit   = 1200 * 1024;     // PSRAM; the core's own figure, peak measured 32 KB without a search
const size_t   kBodyLimit   = 96 * 1024;       // an answer of OpenSky or Open-Meteo
const uint32_t kSceneMs     = 16000;           // the scene plays at least this long, always in whole turns
const size_t   kPhotoLimit  = 200 * 1024;      // ten finds with their descriptions, or one thumbnail
const uint16_t kSlowMs      = 60;              // a frame; 20 a second need 50, and past this motion is seen to stutter
const uint8_t  kSlowTries   = 2;               // times Claude is asked for a lighter scene; then the slow one is shown
const uint32_t kViewMs      = 30000;           // the page reports every 9 s while it is open
const uint32_t kErrorMs     = 20000;           // "the network is down" need not wait for anybody
const uint32_t kTryWaitMs   = 25000;           // loop() may be in a web request when a scene arrives
const uint8_t  kPinTries    = 5;
const uint32_t kPinLockMs   = 60000;
#if defined(NET_TX_STATIC)
const size_t   kSendRoom    = 4096;            // Wi-Fi has its buffers for sending already
#else
const size_t   kSendRoom    = 10300;           // DMA-capable RAM left free while a request goes out
#endif

void *psAlloc(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
void *psResize(void *p, size_t n) { return heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
void  psFree(void *p) { heap_caps_free(p); }
void *psResizeOrFree(void *p, size_t n) { if (n) return psResize(p, n); psFree(p); return nullptr; }

struct RtosLock : Lock {
  SemaphoreHandle_t h;
  RtosLock() : h(xSemaphoreCreateMutex()) {}
  void lock() override { xSemaphoreTake(h, portMAX_DELAY); }
  void unlock() override { xSemaphoreGive(h); }
};

struct PanelClock : Clock {
  uint32_t now_ms() override { return millis(); }
  void sleep_ms(uint32_t ms) override { vTaskDelay(pdMS_TO_TICKS(ms ? ms : 1)); }
  uint32_t local_day() override {
    const time_t t = time(nullptr);
    if (t < 1600000000) return 0;              // no NTP yet
    struct tm l;
    localtime_r(&t, &l);
    return (uint32_t)(l.tm_year * 366 + l.tm_yday + 1);
  }
  uint32_t epoch() override { const time_t t = time(nullptr); return t < 1600000000 ? 0 : (uint32_t)t; }      // a talk outlives a restart
};

struct FlashStore : Store {
  static void path(char *d, size_t cap, const char *name, const char *end) { snprintf(d, cap, "/agent/%s%s", name, end); }
  int load(const char *name, char *p, size_t cap) override {
    char f[48];
    path(f, sizeof f, name, "");
    if (!LittleFS.exists(f)) return -1;        // open() would log an error
    File o = LittleFS.open(f, "r");
    if (!o) return -1;
    const size_t n = o.size();
    const int r = n <= cap && o.read((uint8_t *)p, n) == n ? (int)n : -1;
    o.close();
    return r;
  }
  bool save(const char *name, const char *p, size_t n) override {
    char f[48], t[48];
    path(f, sizeof f, name, "");
    path(t, sizeof t, name, ".tmp");
    LittleFS.mkdir("/agent");
    File o = LittleFS.open(t, "w");
    if (!o) return false;
    const bool ok = o.write((const uint8_t *)p, n) == n;
    o.close();
    return ok && LittleFS.rename(t, f);        // LittleFS replaces the target in one step
  }
};

// The PIN and the key are files in /agent, beside the facts. They began in NVS, but its 20 KB hold every
// setting of the firmware, and on the owner's panel (2026-12-25) not one namespace more fitted in.
// No route serves this folder, and neither ever leaves the panel but to Anthropic.
bool secretGet(const char *name, char *d, size_t cap) {
  FlashStore f;
  const int n = LittleFS.exists(String("/agent/") + name) ? f.load(name, d, cap - 1) : -1;
  d[n > 0 ? n : 0] = 0;
  return n > 0;
}
bool secretSet(const char *name, const char *v) {      // nullptr removes it
  FlashStore f;
  if (v) return f.save(name, v, strlen(v));
  Preferences p;                                       // or the copy an older build left comes back
  if (p.begin("agent", true)) {
    const bool old = p.isKey(name);
    p.end();
    if (old && p.begin("agent", false)) { p.remove(name); p.end(); }
  }
  const String path = String("/agent/") + name;
  return !LittleFS.exists(path) || LittleFS.remove(path);
}
void secretsFromNvs() {                                // once a boot: what an older build stored
  char v[160];
  for (const char *name : {"pin", "key"}) {
    if (secretGet(name, v, sizeof v)) continue;
    Preferences p;
    if (!p.begin("agent", true)) break;
    v[0] = 0;
    if (p.isKey(name)) p.getString(name, v, sizeof v);
    p.end();
    if (v[0]) secretSet(name, v);
  }
  memset(v, 0, sizeof v);
}

#if defined(AGENT_TEST_HOST)
struct PlainPipe : WiFiClient {              // the stand-in for Claude speaks no TLS
  bool open = true;
  size_t write(const uint8_t *p, size_t n) override { size_t at = 0; for (const uint32_t t0 = millis(); at < n && millis() - t0 < 15000;) { const int k = pipeSend(p + at, n - at); if (k < 0) { open = false; break; } if (k) at += k; else vTaskDelay(2); } return at; }
  int available() override { return ready() ? (int)(have - used) : 0; }
  int read(uint8_t *p, size_t n) override { if (!ready()) return -1; const size_t k = n < have - used ? n : have - used; memcpy(p, b + used, k); used += k; return (int)k; }
  uint8_t connected() override { ready(); return open || used < have; }
  void stop() override { open = false; }
  uint8_t b[512]; size_t have = 0, used = 0;
  bool ready() { if (used < have) return true; const int k = pipeRecv(b, sizeof b); used = 0; have = k > 0 ? k : 0; if (k < 0) open = false; return k > 0; }
};
#endif

// One connection at a time, on the broker's task.
struct Tls : Transport {
  WiFiClient *c = nullptr;
  // The camera's pictures of this question. They go to Anthropic only, in the request that names them.
  Image pics[PANEL_IMAGES]; int npics = 0;
  ImageSend with{[](void *me, const char *p, size_t n) { return static_cast<Tls *>(me)->raw(p, n); }, this};
  // The owner's connectors, if the question is about one (links.h).
  McpSend mcp{[](void *me, const char *p, size_t n) { return static_cast<Tls *>(me)->with.write(p, n); }, this};
  McpRecv back; char *servers = nullptr, *tools = nullptr; bool talks = false, over = false;
#if defined(AGENT_TEST_HOST)
  bool testPiped = false;
#endif
  bool fresh = false;                          // nothing has been written on this connection yet
  // How fast this road takes a question (road.h). Only Claude's requests are big enough to say.
  bool timed = false, bySense = false; uint32_t sentMs = 0, sentB = 0, heardMs = 0;
  void went(float kbs) { if (timed && kbs <= 0) dbgLogf("[agent] the road by %s broke: %u B sent, %u ms\n", bySense ? "the Sense" : "its own Wi-Fi", (unsigned)sentB, (unsigned)(millis() - sentMs)); if (timed) road().note(bySense ? Road::SENSE : Road::OWN, kbs, millis()); timed = false; }
  void sent() {                                  // the request is out: the answer is being waited for
    if (!timed || heardMs) return;
    heardMs = millis() | 1;
    const uint32_t ring = bySense ? 16384 : 5744, ms = max<uint32_t>(millis() - sentMs, 1), b = sentB > ring ? sentB - ring : 0;      // these still wait here
    const float k = b * 1000.0f / 1024 / ms;
    dbgLogf("[agent] %u B sent in %u ms by %s, %.1f KB/s\n", (unsigned)sentB, (unsigned)ms, bySense ? "the Sense" : "its own Wi-Fi", k);
    if (b > 15000) { went(k); timed = true; }
  }
  void forget() { while (npics) { npics--; heap_caps_free(const_cast<uint8_t *>(pics[npics].p)); heap_caps_free(const_cast<char *>(pics[npics].words)); } psFree(servers); psFree(tools); servers = tools = nullptr; }
  bool online() override { return netWayOut(); }
  bool open(const char *host, uint16_t port, uint32_t ms) override {
    close();
    fresh = true;
#if defined(AGENT_TEST_HOST)
    if (!strcmp(host, "api.anthropic.com")) {
      c = new (std::nothrow) WiFiClient;
      bySense = c && pipeCan() && road().pick(millis()) == Road::SENSE && pipeOpen(AGENT_TEST_HOST, AGENT_TEST_PORT, ms);
      if (bySense) { delete c; c = new (std::nothrow) PlainPipe; testPiped = true; return c != nullptr; }
      return c && c->connect(AGENT_TEST_HOST, AGENT_TEST_PORT, (int32_t)ms);
    }
#endif
    TlsClient *t = new (std::nothrow) TlsClient;
    c = t;
    if (!t) return false;
    t->setCACert(kAgentRootsPem);
    t->setHandshakeTimeout(ms / 1000 ? ms / 1000 : 1);
    if (t->connect(host, port, (int32_t)ms)) { if (t->piped()) dbgLogf("[agent] %s: by the Sense\n", host); bySense = t->piped(); return true; }
    char why[80] = "";
    t->lastError(why, sizeof why);
    dbgLogf("[agent] %s: no connection: %s\n", host, why);
    return false;
  }
  bool write(const char *p, size_t n) override {
    if (fresh) {
      fresh = false;
      const bool claude = n > 18 && !memcmp(p, "POST /v1/messages ", 18);
      with.begin(pics, claude ? npics : 0);
      talks = claude && servers && tools; over = false;
      timed = claude; sentMs = millis(); sentB = 0; heardMs = 0;
      mcp.begin(talks ? servers : nullptr, tools);
      if (talks) back.begin();
    }
    return mcp.write(p, n);
  }
  // A request of 80 KB and a photograph in it: Wi-Fi keeps what it has not sent yet in internal RAM, 1.6 KB a packet,
  // and took all but 4 KB of it (the panel, 2026-12-26: 26 allocations refused, the portal's among them). So a
  // kilobyte at a time, and the next when the last ones have gone.
  bool raw(const char *p, size_t n) {
    while (n) {
      for (int i = 0; i < 100 && heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT) < kSendRoom; i++) vTaskDelay(pdMS_TO_TICKS(5));
      const size_t k = c ? c->write((const uint8_t *)p, n < 1024 ? n : 1024) : 0;
      if (!k) { went(0); return false; }
      p += k; n -= k; sentB += k;
    }
    return true;
  }
  int read(char *p, size_t cap, uint32_t ms) override {
    if (!talks) return take(p, cap, ms);
    for (;;) {
      if (!back.empty()) return (int)back.read(p, cap);
      if (over || back.done() || back.bad) return -1;
      const int k = take(in, sizeof in, ms);
      if (!k) return 0;
      if (k > 0) back.feed(in, (size_t)k); else { over = true; back.finish(); }
      if (back.used()) g_foreign = true;       // before the panel's own tools of this answer are run
    }
  }
  char in[McpRecv::TAKES];
  int take(char *p, size_t cap, uint32_t ms) {
    const uint32_t t0 = millis();
    sent();
    for (;;) {
      if (!c) return -1;
      const int a = c->available();
      if (a > 0) { heardMs = millis() | 1; return c->read((uint8_t *)p, (size_t)a < cap ? (size_t)a : cap); }
      if (!c->connected()) { went(0); return -1; }              // the core stops by itself when it has heard the end
      if (timed && Road::quiet(millis(), heardMs)) went(0);          // silence
      if (millis() - t0 >= ms) return 0;
      vTaskDelay(pdMS_TO_TICKS(5));
    }
  }
  void close() override {
    if (c) { c->stop(); delete c; c = nullptr; }
#if defined(AGENT_TEST_HOST)
    if (testPiped) { testPiped = false; pipeClose(); }
#endif
  }
};

// What loop() knows, copied when a question is asked.
struct Around {
  Snapshot snap;
  float    lat, lon;                           // 0,0: the panel has no location
  Ship     ships[8];
  int      nships;                             // -1: the radar has nothing
  uint32_t shipAge;                            // s, when copied
  char     devices[6400];                      // what is plugged in, JSON
  char     notes[6200];                        // what the agent wrote down and this question needs, JSON
  uint32_t atMs;
};

// A scene on its way to loop(), which owns the effects.
enum : uint8_t { TRY_IDLE, TRY_ASKED, TRY_RUNNING, TRY_DONE };

struct Found { String title, about, artist, license, url; };

// A drawing of the agent's becomes a screen of the panel (/lua, like any effect). loop() only.
// lua: the drawing, or nullptr: only the wish for the gallery, on a screen made here before.
// The gallery is on GitHub and public, and the panel has no key for it: "-- @gallery wish" is what
// tools/agent/agent_screens.py looks for on the Mac, where the owner says yes to each.
bool drawnScreen(const char *stem, const char *title, const char *about, bool gallery, const char *lua, size_t n, String &said);
bool storeScreen(const char *stem, const String &head, const char *body, size_t n, String &err);
int  screenAt(const char *name);
bool screenMine(const char *src);
bool screenStem(const char *stem);

struct PanelWorld : World, Card, Photos, Device {
  std::atomic<uint8_t> cardState{TRY_IDLE}; const char *cardPath = nullptr; Buf *cardOut = nullptr; bool cardOk = false;
  Tls &net; MemPool &pool; Lock &lock; Around around;
  std::atomic<uint8_t> tryState{TRY_IDLE};
  const char *lua = nullptr; size_t luaLen = 0; char luaErr[200]; uint16_t lit = 0, luaMs = 0; bool luaOk = false;
  uint16_t slowId = 0; uint8_t slow = 0;      // the question whose scenes were too slow, and how many
  char *scene = nullptr; size_t sceneLen = 0;  // the accepted one, for loop(); under lock

  PanelWorld(Tls &n, MemPool &p, Lock &l) : net(n), pool(p), lock(l) { memset(&around, 0, sizeof around); around.nships = -1; }

  void snapshot(Snapshot &s) override { Guard g(lock); s = around.snap; }

  // A small GET with the core's own HTTP reader. The body, or false.
  bool get(const char *host, const char *path, Buf &out, uint32_t ms, bool json = true) {
    struct S : HttpReader::Sink { Buf &b; explicit S(Buf &x) : b(x) {} bool on_body(const char *p, size_t n) override { return b.put(p, n); } } sink(out);
    const uint32_t t0 = millis();
    if (ms > 12000) ms = 12000;
    auto put = [this](const char *t) { return net.write(t, strlen(t)); };
    bool ok = net.online() && net.open(host, 443, ms) && put("GET ") && put(path) && put(" HTTP/1.1\r\nHost: ") && put(host) &&
              put("\r\nConnection: close\r\nUser-Agent: led-matrix-panel/1.0\r\nAccept: ") && put(json ? "application/json" : "image/jpeg") && put("\r\n\r\n");
    HttpReader http;
    char *rx = ok ? (char *)pool.allocate(1024) : nullptr;
    ok = rx != nullptr;
    while (ok && !http.finished()) {
      const uint32_t gone = millis() - t0;
      const int k = gone < ms ? net.read(rx, 1024, 200) : -2;
      if (k == -1) break;                      // closed: complete if the server sent no length
      ok = k >= 0 && (!k || http.feed(rx, (size_t)k, sink));
    }
    pool.deallocate(rx);
    net.close();
    ok = ok && http.have_headers() && http.status() == 200 && (http.finished() || http.until_close()) && !out.bad() &&
         (!json || json_valid(out.c_str(), out.size()));
    if (!ok) dbgLogf("[agent] %s: HTTP %d, %u B in %u ms\n", host, http.have_headers() ? http.status() : 0,
                     (unsigned)out.size(), (unsigned)(millis() - t0));
    return ok;
  }
  bool place(float &lat, float &lon) { Guard g(lock); lat = around.lat; lon = around.lon; return lat != 0 || lon != 0; }

  int aircraft(Aircraft *a, int cap, uint32_t &age, uint32_t ms) override {
    float lat, lon; char p[112];
    if (!place(lat, lon)) return -1;
    sky_path(p, sizeof p, lat, lon);
    Buf b(pool, kBodyLimit);
    return get(LIVE_SKY_HOST, p, b, ms) ? read_aircraft(Span(b.c_str(), b.size()), lat, lon, (uint32_t)time(nullptr), a, cap, age) : -1;
  }
  int air(Air &a, uint32_t &age, uint32_t ms) override {
    float lat, lon; char p[176];
    if (!place(lat, lon)) return -1;
    air_path(p, sizeof p, lat, lon);
    Buf b(pool, kBodyLimit);
    return get(LIVE_AIR_HOST, p, b, ms) ? read_air(Span(b.c_str(), b.size()), (uint32_t)time(nullptr), a, age) : -1;
  }
  int ships(Ship *s, int cap, uint32_t &age, uint32_t) override {
    Guard g(lock);
    if (around.nships < 0) return -1;
    const int n = around.nships < cap ? around.nships : cap;
    memcpy(s, around.ships, (size_t)n * sizeof(Ship));
    age = around.shipAge + (millis() - around.atMs) / 1000;
    return n;
  }

  bool can_draw() override { return true; }
  int draw(uint16_t id, const char *src, size_t n, uint32_t, char *err, size_t cap, uint32_t) override {
    lua = src; luaLen = n; luaErr[0] = 0; lit = 0; luaOk = false;
    tryState.store(TRY_ASKED, std::memory_order_release);
    const uint32_t t0 = millis();
    while (tryState.load(std::memory_order_acquire) != TRY_DONE) {
      uint8_t asked = TRY_ASKED;
      if (millis() - t0 > kTryWaitMs && tryState.compare_exchange_strong(asked, TRY_IDLE)) {
        snprintf(err, cap, "панель занята");
        return -1;                             // loop() never took it, so src is ours alone again
      }
      vTaskDelay(pdMS_TO_TICKS(20));
    }
    tryState.store(TRY_IDLE, std::memory_order_relaxed);
    if (!luaOk) { snprintf(err, cap, "%s", luaErr); return -1; }
    if (lit) {
      char *copy = (char *)psAlloc(n + 1);
      if (!copy) { snprintf(err, cap, "нет памяти для сцены"); return -1; }
      memcpy(copy, src, n + 1);
      Guard g(lock);
      psFree(scene);
      scene = copy; sceneLen = n;              // a slow one too: it is shown if nothing better comes
    }
    if (id != slowId) { slowId = id; slow = 0; }
    if (lit && luaMs > kSlowMs && slow < kSlowTries) {
      slow++;
      snprintf(err, cap, "slow: %u ms a frame on the panel, aim for 45. Keep the picture as rich but move per-pixel work "
               "to load (px.save, px.grab, layers), use fewer field terms and loop calls", (unsigned)luaMs);
      return -1;
    }
    return lit;
  }
  // loop(): the other half of draw(). A turn asks, later turns look: the screen goes on meanwhile.
  void tryScene() {
    uint8_t asked = TRY_ASKED;
    if (tryState.compare_exchange_strong(asked, TRY_RUNNING)) {
      if (!luaEffectsTryStart(lua, luaLen, luaErr, sizeof luaErr)) tryState.store(TRY_DONE, std::memory_order_release);
      return;
    }
    if (tryState.load() != TRY_RUNNING) return;
    const int r = luaEffectsTryEnd(luaErr, sizeof luaErr, &lit, &luaMs);
    if (!r) return;
    luaOk = r > 0;
    tryState.store(TRY_DONE, std::memory_order_release);
  }
  // ---- photographs of open libraries: no key, a licence with each, small copies made by them.
  Found    found[6]; int nfound = 0; String foundFor;

  static String plain(const char *html, size_t most) {       // their fields are pieces of HTML
    String o;
    bool tag = false;
    for (const char *c = html ? html : ""; *c; c++) {
      if (*c == '<') tag = true;
      else if (*c == '>') tag = false;
      else if (!tag) { const char k = (uint8_t)*c < 0x20 ? ' ' : *c; if (k != ' ' || (o.length() && !o.endsWith(" "))) o += k; }
      if (o.length() > most) break;
    }
    o.replace("&amp;", "&"); o.replace("&quot;", "'"); o.replace("&#039;", "'"); o.replace("&nbsp;", " ");
    o.remove(utf8_cut(o.c_str(), o.length(), most));
    o.trim();
    return o;
  }
  static void escape(String &p, const char *q) {
    char h[4];
    for (; *q; q++) {
      if (isalnum((uint8_t)*q)) p += *q;
      else { snprintf(h, sizeof h, "%%%02X", (uint8_t)*q); p += h; }
    }
  }
  // Openverse: the open library of Creative Commons, over Wikimedia and Flickr; nothing for adults only.
  bool searchOpenverse(const char *query, uint32_t ms) {
    String p = "/v1/images/?page_size=12&extension=jpg&mature=false&source=wikimedia,flickr&license=by,by-sa,cc0,pdm,by-nc,by-nc-sa&q=";
    escape(p, query);
    Buf b(pool, kPhotoLimit);
    if (!get("api.openverse.org", p.c_str(), b, ms)) return false;
    JsonDocument d(webJsonAllocator());
    if (deserializeJson(d, b.c_str(), b.size()) || !d["results"].is<JsonArray>()) return false;
    for (JsonObjectConst r : d["results"].as<JsonArrayConst>()) {
      if (nfound >= 6) break;
      String u = r["url"] | "";
      const int slash = u.lastIndexOf('/');
      if (u.startsWith("https://upload.wikimedia.org/wikipedia/commons/")) {      // their own thumbnail, 330 wide
        const String name = u.substring(slash + 1);
        u.replace("/commons/", "/commons/thumb/");
        u += "/330px-" + name;
      } else if (u.startsWith("https://live.staticflickr.com/") && u.endsWith(".jpg")) {   // _n is 320 along the longer side
        u.remove(u.length() - 4);
        if (u.length() > 2 && u[u.length() - 2] == '_') u.remove(u.length() - 2);
        u += "_n.jpg";
      } else continue;
      Found &f = found[nfound++];
      f.title = plain(r["title"] | "", 90);
      f.about = "";
      for (JsonObjectConst t : r["tags"].as<JsonArrayConst>()) if (f.about.length() < 100 && strcmp(t["name"] | "", "")) f.about += String(f.about.length() ? ", " : "") + (t["name"] | "");
      f.artist = plain(r["creator"] | "", 40);
      String l = r["license"] | "";
      l.toUpperCase();
      f.license = l == "CC0" || l == "PDM" ? (l == "PDM" ? String("public domain") : l) : "CC " + l + " " + (r["license_version"] | "");
      f.url = u;
    }
    return true;
  }
  bool searchCommons(const char *query, uint32_t ms) {
    String p = "/w/api.php?action=query&format=json&formatversion=2&generator=search&gsrnamespace=6&gsrlimit=10&prop=imageinfo"
               "&iiprop=url%7Cmime%7Cextmetadata&iiurlwidth=330&iiextmetadatalanguage=en"
               "&iiextmetadatafilter=LicenseShortName%7CArtist%7CImageDescription&gsrsearch=filetype%3Abitmap%20";
    escape(p, query);
    Buf b(pool, kPhotoLimit);
    if (!get("commons.wikimedia.org", p.c_str(), b, ms)) return false;
    JsonDocument d(webJsonAllocator());
    if (deserializeJson(d, b.c_str(), b.size())) return false;
    if (d["error"].is<JsonObject>()) return false;            // "search is too busy", every other time
    for (int want = 1; want <= 10 && nfound < 6; want++)        // their order is in "index", not in the list
      for (JsonObjectConst pg : d["query"]["pages"].as<JsonArrayConst>()) {
        if ((pg["index"] | 0) != want) continue;
        JsonObjectConst i = pg["imageinfo"][0], m = i["extmetadata"];
        if (strcmp(i["mime"] | "", "image/jpeg") || !i["thumburl"].is<const char *>()) continue;
        Found &f = found[nfound++];
        f.title = plain(pg["title"] | "", 90); f.title.replace("File:", ""); f.title.replace(".jpg", ""); f.title.replace(".JPG", "");
        f.about = plain(m["ImageDescription"]["value"] | "", 140);
        f.artist = plain(m["Artist"]["value"] | "", 40);
        f.license = plain(m["LicenseShortName"]["value"] | "", 24);
        f.url = i["thumburl"].as<const char *>();
      }
    return true;
  }
  bool search(const char *query, uint32_t ms) {
    const uint32_t t0 = millis();
    nfound = 0; foundFor = "";
    bool ok = searchOpenverse(query, ms);
    for (int k = 0; k < 3 && !nfound && millis() - t0 < ms; k++) {
      if (k) vTaskDelay(pdMS_TO_TICKS(700));
      if (searchCommons(query, ms - (millis() - t0))) { ok = true; break; }
    }
    if (ok) foundFor = query;
    return ok;
  }
  bool show(const char *query, int pick, Buf &out, uint32_t ms) override {
    const uint32_t t0 = millis();
    if (foundFor != query && !search(query, ms)) { out.put("библиотека фотографий не ответила: нарисуй через draw_scene"); return false; }
    if (!nfound) { out.put("ничего не нашлось: попробуй другие слова"); return false; }
    if (pick < 1 || pick > nfound) pick = 1;
    const char *why = "";
    for (int k = 0; k < 3 && k < nfound && millis() - t0 < ms; k++) {
      const int at = (pick - 1 + k) % nfound;
      const Found &f = found[at];
      const char *host = f.url.c_str() + 8, *path = strchr(host, '/');              // after https://
      if (!f.url.startsWith("https://") || !path) continue;
      Buf jpeg(pool, kPhotoLimit);
      if (!get(String(host).substring(0, path - host).c_str(), path, jpeg, ms - (millis() - t0), false)) { why = "снимок не загрузился"; continue; }
      size_t n = 0;
      const String credit = String("Фото: ") + (f.artist.length() ? f.artist : String("автор не указан")) + ", " + f.license;
      char *s = photoScript((const uint8_t *)jpeg.c_str(), jpeg.size(), credit.c_str(), n, why);
      dbgLogf("[agent] photo %u B, %s %s, %u ms\n", (unsigned)jpeg.size(), s ? "shown" : "refused:", why, (unsigned)(millis() - t0));
      if (!s) continue;
      { Guard g(lock); psFree(scene); scene = s; sceneLen = n; }
      pictured.store(photoViewKeep((const uint8_t *)jpeg.c_str(), jpeg.size()));
      out.put("фото на экране, номер "); out.put_i32(at + 1); out.put(": "); out.put(f.title.c_str());
      if (f.about.length()) { out.put(". Описание: "); out.put(f.about.c_str()); }
      out.put(". Другие находки:");
      for (int j = 0; j < nfound; j++) if (j != at) { out.put("\n"); out.put_i32(j + 1); out.put(". "); out.put(found[j].title.c_str()); }
      return true;
    }
    out.put("не получилось показать: "); out.put(why);
    return false;
  }

  // ---- the panel's own devices. Whatever touches them runs in loop(): job() waits for its turn.
  std::atomic<uint8_t> jobState{TRY_IDLE}; std::function<void()> work;
  std::atomic<bool> pictured{false};           // a photograph is this answer's picture, and photo_view.h has it
  std::atomic<bool> yields{false};             // the screen shows the outcome itself, the answer steps aside
  bool job(std::function<void()> f) {
    work = std::move(f);
    jobState.store(TRY_ASKED, std::memory_order_release);
    const uint32_t t0 = millis();
    while (jobState.load(std::memory_order_acquire) != TRY_DONE) {
      uint8_t asked = TRY_ASKED;
      if (millis() - t0 > kTryWaitMs && jobState.compare_exchange_strong(asked, TRY_IDLE)) return false;
      vTaskDelay(pdMS_TO_TICKS(10));
    }
    jobState.store(TRY_IDLE, std::memory_order_relaxed);
    return true;
  }
  void tryJob() {
    uint8_t asked = TRY_ASKED;
    if (!jobState.compare_exchange_strong(asked, TRY_RUNNING)) return;
    work();
    jobState.store(TRY_DONE, std::memory_order_release);
  }
  bool keepDrawn(const char *name, const char *title, const char *about, bool gallery, String &said);   // below, it needs the last answer
#if defined(XIAO_LINK_ENABLED)
  // effect, colours and pace out of a tool's words; false: out has what is wrong.
  bool wishOf(Span in, LightWish &w, Buf &out) {
    Buf effect(pool), c1(pool), c2(pool);
    json_str(json_get(in, "effect"), effect); json_str(json_get(in, "color"), c1); json_str(json_get(in, "color2"), c2);
    if (effect.size()) w.effect = lights::byName(effect.c_str());
    if (effect.size() && (w.effect < 0 || w.effect == lights::OWN)) { out.put("такого эффекта нет"); return false; }
    if (c1.size()) w.rgb = senseColor(c1.c_str());
    if (c2.size()) w.rgb2 = senseColor(c2.c_str());
    if ((c1.size() && w.rgb < 0) || (c2.size() && w.rgb2 < 0)) { out.put("цвет нужен как #RRGGBB"); return false; }
    w.bright = json_int(json_get(in, "brightness"), -1); w.speed = json_int(json_get(in, "speed"), -1);
    return true;
  }
  void glow(Span in, Buf &out) override {
    LightWish w;
    Buf code(pool);
    json_str(json_get(in, "code"), code);
    if (code.bad() || !wishOf(in, w, out)) return;
    String said = "свет корпуса не задан";
    job([&] { senseGlow(w, code.c_str(), said); });
    out.put(said.c_str());
  }
#endif
  bool act(const char *a, Span in, Buf &out, uint32_t ms, int &image, bool &onScreen) override {
    const char *why = "панель занята";
    bool ok = false;
#if defined(XIAO_LINK_ENABLED)
    if (!strcmp(a, "look")) {
      if (net.npics >= PANEL_IMAGES) { out.put("на один вопрос хватит двух снимков"); return false; }
      const Span f = json_get(in, "flash");
      const bool flash = f.ok() && f.n == 4 && !memcmp(f.p, "true", 4);
      job([&] { ok = sensePhoto(flash, why); });
      const uint32_t t0 = millis(), most = ms < 20000 ? ms : 20000;
      while (ok && !sensePhotoStep() && millis() - t0 < most) vTaskDelay(pdMS_TO_TICKS(50));
      uint8_t *p = nullptr; uint32_t n = 0;
      if (ok) { ok = false; why = "снимок не получился"; if (sensePhotoStep() > 0) job([&] { ok = sensePhotoCopy(p, n); }); }
      if (!ok) { out.put(why); return false; }
      dbgLogf("[agent] looked: %u B in %u ms\n", (unsigned)n, (unsigned)(millis() - t0));
      size_t len = 0;
      char *s = photoScript(p, n, "", len, why);
      if (s) { Guard g(lock); psFree(scene); scene = s; sceneLen = len; onScreen = true; }
      if (s && photoViewKeep(p, n)) pictured.store(true);
      image = net.npics;
      // Who is in it, if the Sense knows; it looks while the photo travels.
      const uint32_t t1 = millis();
      while (!senseFacesStep() && millis() - t1 < 9000) vTaskDelay(pdMS_TO_TICKS(50));
      String w;
      job([&] { senseFacesWords(w); });
      char *words = (char *)psAlloc(w.length() + 1);
      if (words) { strcpy(words, w.c_str()); for (char *c = words; *c; c++) if (*c == '"' || *c == '\\' || (uint8_t)*c < 0x20) *c = ' '; }
      net.pics[net.npics++] = {p, n, words};
      return true;
    }
    if (!strcmp(a, "learn_face") || !strcmp(a, "forget_face") || !strcmp(a, "faces")) {
      Buf name(pool);
      json_str(json_get(in, "name"), name);
      String how;
      if (a[0] == 'f' && a[1] == 'a') { ok = job([&] { senseFaceNames(how); }); out.put(ok ? how.length() ? how.c_str() : "база лиц пуста" : why); return ok; }
      if (a[0] == 'f') {
        int k = 0;
        ok = job([&] { k = senseForgetFace(name.c_str()); }) && k > 0;
        out.put(ok ? "лицо забыто" : k ? "карта отказала" : "такого имени в базе нет");
        return ok;
      }
      job([&] { ok = senseLearn(name.c_str(), why); });
      int step = 0;
      for (const uint32_t t1 = millis(); ok && !step && millis() - t1 < 60000;) { vTaskDelay(pdMS_TO_TICKS(200)); job([&] { step = senseLearnStep(how); }); }
      if (ok) { ok = step > 0; why = how.length() ? how.c_str() : "не успел"; }
      out.put(why);
      return ok;
    }
    if (!strcmp(a, "light")) {
      LightWish w;
      if (!wishOf(in, w, out)) return false;
      const int seconds = json_int(json_get(in, "seconds"), 0);
      const Span au = json_get(in, "auto"), fo = json_get(in, "follow");
      const bool sets = w.effect >= 0 || w.rgb >= 0 || w.rgb2 >= 0 || w.bright >= 0 || w.speed >= 0;
      String said = why;
      job([&] {
        ok = true;
        if (au.ok()) { senseAuto(au.n == 4 ? AUTO_ALL : AUTO_NIGHT); said = au.n == 4 ? "свет корпуса сам: включён" : "свет корпуса сам: выключен"; }
        if (fo.ok()) { const int g = json_int(fo, 0); senseFollow(g <= 0 ? 0 : constrain(g, 10, 300)); if (!sets) said = g <= 0 ? String("яркость ленты: вручную, ") + senseLightBright() + "%" : String("яркость ленты идёт за панелью, поправка ") + senseFollowGain() + "%, сейчас " + senseLightNow() + "%"; }
        if (sets || !(au.ok() || fo.ok())) ok = seconds > 0 ? senseLightFor(w, nullptr, seconds, said) : senseLight(w, said);
      });
      out.put(said.c_str());
      return ok;
    }
    if (!strcmp(a, "light_make") || !strcmp(a, "light_play") || !strcmp(a, "light_forget")) {
      Buf name(pool), code(pool);
      json_str(json_get(in, "name"), name); json_str(json_get(in, "code"), code);
      if (code.bad() || name.bad()) { out.put("не хватило памяти"); return false; }
      String said = why;
      job([&] {
        if (a[6] == 'm') ok = senseLightMake(name.c_str(), code.c_str(), said);
        else if (a[6] == 'p') { const int sec = json_int(json_get(in, "seconds"), 0); ok = sec > 0 ? senseLightFor(LightWish(), name.c_str(), sec, said) : senseLightPlay(name.c_str(), said); }
        else { ok = senseLightForget(name.c_str()); said = ok ? "эффект забыт" : "эффекта с таким именем нет"; }
      });
      out.put(said.c_str());
      return ok;
    }
    if (!strcmp(a, "live")) {
      job([&] { ok = senseLive(why); });
      if (ok) { out.put("живая картинка камеры уже на экране"); yields.store(onScreen = true); }
    } else if (!strcmp(a, "film")) {
      const int sec = constrain(json_int(json_get(in, "seconds"), 10), 3, 30);
      job([&] { ok = senseFilm(sec, why); });
      if (ok) { out.put("съёмка началась, секунд: "); out.put_i32(sec); out.put(". Ролик появится на экране сам, примерно через "); out.put_i32(sec * 3); out.put(" с"); yields.store(onScreen = true); }
    } else if (!strcmp(a, "hear")) {
      float db = 0, bpm = 0;
      job([&] { ok = linkPart("sound"); if (ok) senseHear(6000); else why = "микрофон не на связи"; });
      if (ok) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        ok = false; why = "микрофон не ответил";
        job([&] { ok = linkValue("sound", "level", db, 3000); linkValue("sound", "bpm", bpm, 3000); });
      }
      if (ok) {
        char t[200];
        snprintf(t, sizeof t, "громкость %.0f дБ от предела микрофона: около -60 тихая комната, -45 разговор, -30 громко (шкала примерная)%s", db, "");
        out.put(t);
        if (bpm > 0) { snprintf(t, sizeof t, ". Темп %.0f ударов в минуту", bpm); out.put(t); }
      }
    } else
#endif
    if (!strcmp(a, "tasks") || !strcmp(a, "task_add") || !strcmp(a, "task_remove")) {
      String said = why;
      job([&] { ok = errandsAct(a, in, said); });
      out.put(said.c_str());
      return ok;
    }
    if (!strcmp(a, "api")) {                   // on this task: the conversation's own connection is closed while a tool works
      Buf name(pool), q(pool);
      json_str(json_get(in, "name"), name); json_str(json_get(in, "query"), q);
      if (name.bad() || q.bad() || q.size() > 199) { out.put("запрос слишком длинный"); return false; }
      ok = linksApi(name.c_str(), q.c_str(), out, ms);
      if (ok) g_foreign = true;
      return ok;
    }
    if (!strcmp(a, "picture") || !strcmp(a, "clip")) {         // the GX10 draws or films; the studio answers at once and brings the result itself
      Buf body(pool);
      if (!body.put(in.p, in.n) || body.bad()) { out.put("описание слишком длинное"); return false; }
      return linksStudio(a[0] == 'p' ? "/picture" : "/clip", body.c_str(), out, 30000);
    }
    if (!strcmp(a, "studio") || !strcmp(a, "festive")) {      // on this task too: the studio draws, and uploads the screen to this panel while we wait
      Buf body(pool);
      if (!body.put(in.p, in.n) || body.bad()) { out.put("сцена слишком длинная"); return false; }
      return linksStudio(a[0] == 's' ? "/screen" : "/festive", body.c_str(), out, 60000);
    }
    if (!strcmp(a, "skill")) {
      Buf name(pool);
      json_str(json_get(in, "name"), name);
      String text;
      Buf query(pool);
      json_str(json_get(in, "query"), query);
      if (!job([&] { ok = !strcmp(name.c_str(), "panel_guide") ? linksGuide(query.c_str(), text) : linksSkill(name.c_str(), text); })) { out.put(why); return false; }
      out.put(ok ? text.c_str() : "такого навыка нет: имена в поле «навыки»");
      return ok;
    }
    if (!strcmp(a, "keep_screen")) {
      Buf name(pool), title(pool), about(pool);
      json_str(json_get(in, "name"), name); json_str(json_get(in, "title"), title); json_str(json_get(in, "about"), about);
      const Span g = json_get(in, "gallery");
      const bool gallery = g.ok() && g.n == 4 && !memcmp(g.p, "true", 4);
      String said = why;
      // The scene of this very question if there is one, else the one before.
      job([&] { ok = keepDrawn(name.c_str(), title.c_str(), about.c_str(), gallery, said); });
      out.put(said.c_str());
      return ok;
    }
    if (!strcmp(a, "sensors")) {
      String s;
      ok = job([&] { JsonDocument d(webJsonAllocator()); devicesJson(d.to<JsonObject>(), true); serializeJson(d, s); });
      if (ok) out.put(s.c_str());
    } else if (!strcmp(a, "visualizer")) {
      ok = job([&] { panelShowPage(0); httpForceViz = true; httpForceClock = httpForceAmbient = false; vizNoteForced(); });
      if (ok) { out.put("визуализатор уже на экране"); yields.store(onScreen = true); }
    } else if (!strcmp(a, "screens") || !strcmp(a, "show")) {
      Buf name(pool);
      json_str(json_get(in, "name"), name);
      String all;
      const bool show = a[1] == 'h';
      const auto one = [](const char *x, const char *y) { for (; *x && *y; x++, y++) if (tolower((uint8_t)(*x == '_' ? ' ' : *x)) != tolower((uint8_t)(*y == '_' ? ' ' : *y))) return false; return !*x && !*y; };      // laser_green is LASER GREEN in the list
#if defined(YACHTRADAR_ENABLED)
      if (show && !strncasecmp(name.c_str(), "yachts ", 7)) {      // YACHTS and one of its ports
        // "YACHTS MONACO", "YACHTS mega", "YACHTS MONACO mega"
        const char *rest = name.c_str() + 7, *cut = strrchr(rest, ' ');
        int port = yachtRadarPortNamed(rest), kind = port < 0 ? yachtRadarKindNamed(rest) : -1;
        if (port < 0 && kind < 0 && cut) { kind = yachtRadarKindNamed(cut + 1); port = yachtRadarPortNamed(String(rest).substring(0, cut - rest).c_str()); if (port < 0 || kind < 0) port = kind = -1; }
        if (port < 0 && kind < 0) { out.put("после YACHTS бывает порт: MONACO, VILLEFRANCHE, NICE, ANTIBES, CANNES, ST TROPEZ; и вид судов: all, yachts, super, mega, sail, passenger, cargo, military, police, rescue, work, fishing, moving"); return false; }
        job([&] { if (port >= 0) yachtRadarPort((uint8_t)port); if (kind >= 0) yachtRadarKind((uint8_t)kind); });
        name.truncate(6);
      }
#endif
      ok = job([&] {
        for (int i = 0; i < panelPageCount(); i++) {
          const char *n = panelPageName((uint8_t)i);
          if (!n || !n[0]) continue;
          if (show && one(n, name.c_str())) { ok = true; if (panelShowPage((uint8_t)i)) all = "@"; return; }
          if (all.length()) all += ", ";
          all += n;
        }
      });
      if (ok && show && all != "@") { out.put("такого экрана нет, есть: "); out.put(all.c_str()); return false; }
#if defined(NIGHT_CLOCK_ENABLED)
      bool night = false;
      if (ok && show) job([&] { night = nightHolds(); });
      if (night) { out.put("страница выбрана, но её не видно: ночь, поверх стоят ночные часы. Появится утром или когда хозяин тронет ручку"); return true; }
#endif
      if (ok && show) { out.put("экран переключён"); yields.store(onScreen = true); }
      else if (ok) out.put(all.c_str());
    } else why = "такого действия у этой панели нет";
    if (!ok) out.put(why);
    return ok;
  }

  // A screen read by its words, or changed in places (screen_edit.h). Reading and keeping are loop()'s, the rest is done here.
  bool screenWork(bool edit, const char *name, const char *words, const char *to, Span in, Buf &out) {
    char *src = nullptr, stem[40] = "", err[300] = "";
    size_t n = 0;
    if (!job([&] { const int i = screenAt(name); if (i >= 0 && luaStoreStem((uint8_t)i, stem, sizeof stem)) src = luaStoreRead((uint8_t)i, &n); })) { out.put("панель занята"); return false; }
    if (!src) { out.put("такого загруженного экрана нет: имена в panel screens"); return false; }
    const bool mine = screenMine(src);
    bool ok = false;
    if (!edit) { screen_grep(src, n, words, 5600, out); ok = true; }
    else {
      const bool same = !to[0] || !strcasecmp(to, stem);
      const size_t lead = screen_lead(src, n);
      Buf title(pool), clean(pool), body(pool, SCREEN_MOST), head(pool);
      json_str(json_get(in, "title"), title);
      for (const char *c = title.c_str(); *c && clean.size() < 110; c++) clean.putc((uint8_t)*c < 0x20 ? ' ' : *c);
      if (title.size() > clean.size()) { size_t k = clean.size(); while (k && ((uint8_t)clean.c_str()[k - 1] & 0xC0) == 0x80) k--; clean.truncate(k ? k - 1 : 0); }      // the last letter may be cut
      if (same && !mine) snprintf(err, sizeof err, "этот экран рисовал не ты: назови копию в поле to");
      else if (!same && !screenStem(to)) snprintf(err, sizeof err, "to: латинские буквы, цифры и _, от 2 до 24 знаков");
      else if (body.put(src + lead, n - lead) && screen_edit(pool, body, json_get(in, "edits"), err, sizeof err)) {
        if (same) head.put(src, lead); else screen_head(src, lead, to, clean.size() ? clean.c_str() : to, stem, head);
        String why = "панель занята";
        if (head.bad() || body.bad()) why = "не хватило памяти";
        else job([&] {
          const int at = screenAt(same ? stem : to);
          if (!same && at >= 0) { size_t k = 0; char *old = luaStoreRead((uint8_t)at, &k); const bool own = screenMine(old); luaStoreRelease(old); if (!own) { why = "экран с именем to уже есть, и рисовал его не ты: нужно другое имя"; return; } }
          ok = storeScreen(same ? stem : to, String(head.c_str()), body.c_str(), body.size(), why);
        });
        if (!ok) snprintf(err, sizeof err, "не сохранено: %s", why.c_str());
      } else if (!err[0]) snprintf(err, sizeof err, "не хватило памяти");
      if (ok) { out.put("экран "); out.put(same ? stem : to); out.put(same ? " изменён" : " сделан копией, прежний цел"); out.put(". Показать его: panel show"); }
      else out.put(err);
    }
    luaStoreRelease(src);
    return ok;
  }
#if defined(TRANSIT_ENABLED)
  // A transition changed in places, as a screen is.
  bool transitWork(const char *name, Span in, Buf &out) {
    char *src = nullptr; size_t n = 0; char err[300] = "";
    if (!job([&] { src = transitRead(name, n); })) { out.put("панель занята"); return false; }
    if (!src) { out.put("такой смены на панели нет"); return false; }
    Buf body(pool, SCREEN_MOST); bool ok = false; String said = "панель занята";
    if (!body.put(src, n) || !screen_edit(pool, body, json_get(in, "edits"), err, sizeof err)) out.put(err[0] ? err : "не хватило памяти");
    else { job([&] { ok = transitAct("make", name, -1, -1, String(body.c_str()), said); }); out.put(said.c_str()); }
    heap_caps_free(src);
    return ok;
  }
#endif
  bool settings(Span in, Buf &out) override {
    Buf op(pool), name(pool), from(pool), to(pool);
    json_str(json_get(in, "action"), op); json_str(json_get(in, "name"), name); json_str(json_get(in, "from"), from); json_str(json_get(in, "to"), to);
    const Span v = json_get(in, "on");
    const int on = !v.ok() ? -1 : v.n == 4 && !memcmp(v.p, "true", 4) ? 1 : 0;
    String said = "панель занята";
    bool ok = false;
    if (!strcmp(op.c_str(), "screen_edit") || (!strcmp(op.c_str(), "screen_code") && from.size())) return screenWork(op.c_str()[7] == 'e', name.c_str(), from.c_str(), to.c_str(), in, out);
#if defined(TRANSIT_ENABLED)
    if (!strcmp(op.c_str(), "transit") && !strcmp(to.c_str(), "edit")) return transitWork(name.c_str(), in, out);
#endif
    job([&] { ok = settingsAct(op.c_str(), name.c_str(), json_int(json_get(in, "value"), -1), on, from.c_str(), to.c_str(), said); });
    if (ok && !strcmp(to.c_str(), "code") && said.length() > 5600) {             // an answer to the model holds 6 KB
      const int most = 5600, len = said.length(), parts = (len + most - 1) / most, k = constrain(json_int(json_get(in, "value"), 1), 1, parts);
      said = String("часть ") + k + " из " + parts + ", другая: value\n" + said.substring((k - 1) * most, min(k * most, len));
    }
    if (ok && (!strcmp(op.c_str(), "clock") || !strcmp(op.c_str(), "clip") || (!strcmp(op.c_str(), "visualizer") && on))) yields.store(true);
    out.put(said.c_str());
    return ok;
  }
#if defined(ITELEX_ENABLED)
  bool telex(Span in, Buf &out) override {
    Buf a(pool), to(pool), text(pool);
    json_str(json_get(in, "action"), a); json_str(json_get(in, "to"), to); json_str(json_get(in, "text"), text);
    const Span v = json_get(in, "all");
    const bool all = v.ok() && v.n == 4 && !memcmp(v.p, "true", 4), send = !strcmp(a.c_str(), "send");
    String said = "панель занята";
    bool ok = false;
    if (send) job([&] { ok = telexSend(to.c_str(), text.c_str(), said); });
    else job([&] { telexWords(all ? "all" : "", said); ok = true; });
    out.put(said.c_str());
    if (ok && !send) g_foreign = true;              // what others have written has been read
    return ok;
  }
#endif
#if defined(SOUND_ENABLED)
  bool sound(Span in, Buf &out) override {
    Buf a(pool), what(pool), more(pool);
    json_str(json_get(in, "action"), a);
    const auto yes = [&](const char *k) { const Span v = json_get(in, k); return v.ok() && v.n == 4 && !memcmp(v.p, "true", 4); };
    const auto take = [&](const char *k) { json_str(json_get(in, k), what); };
    String why, said;
    bool ok = true;
    const char *op = a.c_str();
    if (!strcmp(op, "play")) {
      take("what"); if (!what.size()) take("url"); if (!what.size()) take("path"); if (!what.size()) take("name");
      const char *w = what.c_str();
      if (!strncmp(w, "http", 4)) { json_str(json_get(in, "name"), more); ok = soundUrl(w, more.size() ? more.c_str() : nullptr, SOUND_OWNER, why); }
      else if (w[0] == '/') ok = strrchr(w, '.') > strrchr(w, '/') ? soundFile(w, SOUND_OWNER, why) : soundFolder(w, yes("shuffle"), SOUND_OWNER, why);
      else ok = soundFind(w, SOUND_OWNER, why);
      if (ok) { vTaskDelay(pdMS_TO_TICKS(3500)); soundBrief(said); }                 // long enough to say whether the station answered
    } else if (!strcmp(op, "library")) {
      take("path"); json_str(json_get(in, "query"), more);
      soundLibrary(what.size() ? what.c_str() : "/music", more.c_str(), said);
    } else if (!strcmp(op, "stop")) soundStop();
    else if (!strcmp(op, "pause")) soundPause(true);
    else if (!strcmp(op, "resume")) soundPause(false);
    else if (!strcmp(op, "next") || !strcmp(op, "prev")) { ok = soundSkip(op[0] == 'n' ? 1 : -1); why = "дальше ничего нет"; }
    else if (!strcmp(op, "volume")) { soundVolume(json_int(json_get(in, "value"), soundVolumeNow())); said = String("громкость ") + soundVolumeNow(); }
    else if (!strcmp(op, "look")) { const int n = json_int(json_get(in, "value"), 0); soundLook(n); said = String("вид радио ") + constrain(n, 0, 5); }
    else if (!strcmp(op, "keep_station")) { take("url"); json_str(json_get(in, "what"), more); ok = soundKeep(what.c_str(), more.c_str(), why); }
    else if (!strcmp(op, "compose")) {
      take("notes"); json_str(json_get(in, "save"), more);
      if (what.bad()) { out.put("не хватило памяти"); return false; }
      ok = soundReport(what.c_str(), said, why) && soundNotes(what.c_str(), yes("loop"), SOUND_OWNER, why);
      if (ok && more.size()) { String at; ok = soundSave(more.c_str(), what.c_str(), at); if (ok) said += ". Сохранено: " + at; else why = at; }
    } else if (!strcmp(op, "read")) { take("name"); if (!what.size()) take("what"); ok = soundRead(what.c_str(), said); why = "такой мелодии нет, посмотри library";
      const int most = 5600, len = said.length(), parts = (len + most - 1) / most, k = constrain(json_int(json_get(in, "value"), 1), 1, max(parts, 1));      // an answer holds 6 KB
      if (ok && parts > 1) said = String("часть ") + k + " из " + parts + ": " + said.substring((k - 1) * most, min(k * most, len)); }
    else if (!strcmp(op, "signal")) { take("what"); if (!what.size()) take("notes"); ok = soundSignal(what.c_str(), SOUND_OWNER, why); }
    else if (!strcmp(op, "say")) { take("text"); ok = soundSay(what.c_str(), SOUND_OWNER, why); }
#if defined(MEDIAPLAYER_ENABLED)
    else if (!strcmp(op, "media")) {                   // the remote of the MEDIA page: the players of the home, the sources, the look
      take("what"); json_str(json_get(in, "name"), more);
      const int v = json_int(json_get(in, "value"), -1);
      const bool mix = !strcmp(what.c_str(), "mix");   // a playlist made on the spot: several searches, one queue
      if (mix || !strcmp(what.c_str(), "find")) {      // the answer comes from Home Assistant: waited for here, not on the loop
        Buf q(pool);
        json_str(json_get(in, "query"), q);
        uint32_t id = 0;
        bool done = false;
        job([&] { id = mix ? (q.size() ? mediaMixAsk(q.c_str(), more.c_str(), said) : mediaMixAgain(v, more.c_str(), said)) : mediaFindAsk(q.c_str(), more.size() ? more.c_str() : "radio playlist", said); });
        ok = id != 0;
        const int most = mix ? 130 : 60;               // six searches and a start take longer than one
        for (int i = 0; ok && !done && i < most; i++) { vTaskDelay(pdMS_TO_TICKS(300)); job([&] { done = mediaFindGot(id, said, ok); }); }
        if (id && !done) { ok = false; said = mix ? "Music Assistant не ответил за 39 секунд" : "Music Assistant не ответил за 18 секунд"; }
      } else job([&] { ok = mediaAgent(what.c_str(), more.c_str(), v, said); });
      why = said;
    }
#endif
    else if (!strcmp(op, "announce")) { take("text"); json_str(json_get(in, "what"), more); ok = speakersSay(what.c_str(), more.c_str(), yes("on"), said); why = said; }
    else if (!strcmp(op, "clock")) {
      take("what"); const Span on = json_get(in, "on"), qs = json_get(in, "loop");
      const int hm = json_int(json_get(in, "value"), -1);
      ok = soundClock(what.c_str(), on.ok() ? yes("on") : -1, qs.ok() ? yes("loop") : -1, hm < 0 ? -1 : hm / 100, hm < 0 ? -1 : hm % 100, said); why = said;
    }
    else if (!strcmp(op, "record")) { ok = soundRecord(!json_get(in, "on").ok() || yes("on"), false, why); said = yes("on") ? "запись идёт" : "запись закончена"; }
    else { ok = false; why = "такого действия нет"; }
    out.put(ok ? said.length() ? said.c_str() : "сделано" : why.c_str());
    return ok;
  }
#endif

  // ---- the long memory: /agent/notes.jsonl on the card, a copy of it here. The copy is touched under the lock.
  Notes notes{psResizeOrFree}; bool notesIn = false; uint32_t notesTriedMs = 0;
  static constexpr const char *kNotes = "/agent/notes.jsonl";
  void notesLoop() {                           // loop(): once the card is there
    if (notesIn == sdCardIn() || (notesTriedMs && millis() - notesTriedMs < 5000)) return;
    notesTriedMs = millis() | 1;
    if (!sdCardIn()) { notesIn = false; return; }
    size_t n;
    char *p = sdFileRead(kNotes, NOTES_BYTES, n);
    Guard g(lock);
    notesIn = notes.load(p ? p : "", n);
    psFree(p);
    dbgLogf("[agent] memory on the card: %d notes, %u B\n", notes.count(), (unsigned)notes.size());
  }
  bool foreign() override { return g_foreign; }      // a source or a connector has been read
  const char *phrase(Code c) override {
    switch (c) {
      case Code::NoKey:   return "Ключ Anthropic не настроен. Впишите его на странице агента.";
      case Code::BadKey:  return "Сервер не принял ключ Anthropic. Проверьте его на странице агента.";
      case Code::NoModel: return "Модель из настроек больше недоступна.";
      default:            return nullptr;
    }
  }
  void brief(Buf &out) override { Guard g(lock); out.put(around.devices[0] ? around.devices : "{}"); }
  struct NotesBrief : Notebook {
    PanelWorld &w; explicit NotesBrief(PanelWorld &x) : w(x) {}
    void brief(Buf &o) override { Guard g(w.lock); o.put(w.around.notes[0] ? w.around.notes : "[]"); }
    bool save(const char *t, const char *x, Buf &o, uint32_t ms) override { return w.noteSave(t, x, o, ms); }
    bool forget(int id, Buf &o, uint32_t ms) override { return w.noteForget(id, o, ms); }
    bool find(const char *q, Buf &o, uint32_t ms) override { return w.noteFind(q, o, ms); }
    bool ready() override { return w.notesIn; }
  } notebook{*this};
  bool noteSave(const char *topic, const char *text, Buf &out, uint32_t) {
    char date[12] = "?";
    const time_t t = time(nullptr);
    if (t > 1600000000) { struct tm l; localtime_r(&t, &l); strftime(date, sizeof date, "%Y-%m-%d", &l); }
    uint16_t id = 0; size_t at = 0;
    Notes::Add r;
    { Guard g(lock); r = notes.add(pool, topic, text, date, id, at); }
    switch (r) {
      case Notes::Add::Duplicate: out.put("это уже записано"); return true;
      case Notes::Add::Full:      out.put("память полна: забудь лишнее"); return false;
      case Notes::Add::Bad:       out.put("запись пуста или длиннее 400 знаков"); return false;
      case Notes::Add::Memory:    out.put("не хватило памяти"); return false;
      case Notes::Add::Ok: break;
    }
    const char *e = "панель занята";
    job([&] { Guard g(lock); e = sdFileAppend(kNotes, (const uint8_t *)notes.data() + at, notes.size() - at); });
    if (e) { Guard g(lock); notes.forget(id); out.put("не записалось: "); out.put(e); return false; }
    out.put("записано на карту, id "); out.put_u32(id);
    return true;
  }
  const char *noteDrop(int id) {               // loop()
    Guard g(lock);
    if (!notes.forget((uint16_t)id)) return "записи с таким номером нет";
    return sdFileReplace(kNotes, (const uint8_t *)notes.data(), notes.size());
  }
  bool noteForget(int id, Buf &out, uint32_t) {
    const char *e = "панель занята";
    job([&] { e = noteDrop(id); });
    out.put(e ? e : "забыто");
    return !e;
  }
  // The notes first, then what was said: the private journal of the last ten days.
  bool noteFind(const char *q, Buf &out, uint32_t ms) {
    const uint32_t t0 = millis();
    Buf a(pool);
    int n;
    { Guard g(lock); n = Notes::find(pool, notes.data(), notes.size(), q, a, 2800); }
    if (n) { out.put("ЗАПИСИ:\n"); out.put(a.c_str(), a.size()); }
    int said = 0;
    const time_t now = time(nullptr);
    for (int d = 0; d < 10 && said < 10 && now > 1600000000 && millis() - t0 < ms / 2; d++) {
      const time_t t = now - d * 86400;
      struct tm l;
      localtime_r(&t, &l);
      char path[48];
      strftime(path, sizeof path, "/journal/%Y-%m-%d-agent.log", &l);
      char *p = nullptr; size_t k = 0;
      job([&] { p = sdFileRead(path, 96 * 1024, k); });
      if (!p) continue;
      Buf b(pool);
      const int m = Notes::find(pool, p, k, q, b, 1200);
      psFree(p);
      if (m && out.size() + b.size() < 5400) {
        if (!said) out.put("ПРОШЛЫЕ РАЗГОВОРЫ (Q вопрос хозяина, A твой ответ):\n");
        strftime(path, sizeof path, "%Y-%m-%d\n", &l);
        out.put(path); out.put(b.c_str(), b.size());
        said += m;
      }
    }
    if (!n && !said) out.put("ничего не нашлось");
    return true;
  }

  // The card, by the same road: loop() is where the portal works on it too.
  bool list(Buf &out, uint32_t ms) override { return card(nullptr, out, ms); }
  bool make(const char *path, Buf &out, uint32_t ms) override { return card(path, out, ms); }
  bool card(const char *path, Buf &out, uint32_t) {
    cardPath = path; cardOut = &out; cardOk = false;
    cardState.store(TRY_ASKED, std::memory_order_release);
    const uint32_t t0 = millis();
    while (cardState.load(std::memory_order_acquire) != TRY_DONE) {
      uint8_t asked = TRY_ASKED;
      if (millis() - t0 > kTryWaitMs && cardState.compare_exchange_strong(asked, TRY_IDLE)) { out.put("панель занята"); return false; }
      vTaskDelay(pdMS_TO_TICKS(20));
    }
    cardState.store(TRY_IDLE, std::memory_order_relaxed);
    return cardOk;
  }
  void tryCard() {
    uint8_t asked = TRY_ASKED;
    if (!cardState.compare_exchange_strong(asked, TRY_RUNNING)) return;
    String s;
#if defined(CLIPS_SD_ENABLED)
    cardOk = cardPath ? clipSdMakeFolder(cardPath, s) : clipSdList(s);
#else
    s = "в этой прошивке нет SD-карты";
#endif
    cardOut->put(s.c_str());
    cardState.store(TRY_DONE, std::memory_order_release);
  }
  char *takeScene(size_t &n) { Guard g(lock); char *s = scene; n = sceneLen; scene = nullptr; return s; }
};

bool S_mcp = false;                            // this question has a connector; the broker's task
// The page's board, and a note for loop() about what the screen should do.
struct PanelSink : Sink {
  Board &board;
  std::atomic<uint16_t> working{0}, finished{0};    // ids of questions meant for the screen
  std::atomic<bool> busy{false};                    // the broker has a conversation, for the screen or not
  explicit PanelSink(Board &b) : board(b) {}
  bool screen = false;
  void on_begin(const AskRequest &r) override { g_asked = r.text; g_done[0] = 0; screen = r.sinks & SINK_SCREEN; board.on_begin(r); if (screen) working.store(r.id); }
  void on_state(uint16_t id, State s, const char *t) override { board.on_state(id, s, t); }
  void on_text(uint16_t id, const char *t, size_t n) override { board.on_text(id, t, n); }
  void on_end(uint16_t id, const Outcome &was, size_t n) override {
    g_asked = "";                                    // no question, no camera
    Outcome o = was;
    // The green clock of 2026-12-27 was made and kept, and the owner read "the answer came damaged".
    if (g_done[0] && o.code != Code::Ok && o.code != Code::Saved && o.code != Code::Cancelled) {
      char t[520];
      n = (size_t)snprintf(t, sizeof t, "Сделано: %s. Рассказать подробнее не вышло.", g_done);
      board.on_text(id, t, n);
      o.code = Code::Ok;
    }
    board.on_end(id, o, n);
    errandsPaidDone(id, o.micro_usd / 1e6f, o.code == Code::Ok);
    if (S_mcp) linksMcpEnd(o.code == Code::Ok, o.detail);
    working.store(0);
    if (screen && o.code != Code::Cancelled) finished.store(id);
    dbgLogf("[agent] question %u: code %u, %u calls, %u tools, %u searches, %u (cache +%u, %u read) + %u tokens, $%.4f, %u ms %s\n", (unsigned)id,
            (unsigned)was.code, (unsigned)o.calls, (unsigned)o.tools, (unsigned)o.searches, (unsigned)o.in_tokens,
            (unsigned)o.cache_write, (unsigned)o.cache_read, (unsigned)o.out_tokens, o.micro_usd / 1e6, (unsigned)o.elapsed_ms, o.detail);
  }
};

struct Service {
  RtosLock memL, boardL, quotaL, queueL, worldL;
  PanelClock clock; FlashStore store; Tls net;
  MemPool pool; Memory memory; Quota quota; AskQueue queue; Board board;
  PanelWorld world; PanelSink sink; Config cfg; Agent agent;
  Service()
    : pool(RawHeap{psAlloc, psResize, psFree}, kPoolLimit), memory(memL, store), quota(quotaL, store, clock, panel_limits()),
      queue(queueL, (uint16_t)esp_random()), board(boardL), world(net, pool, worldL), sink(board),
      agent(Agent::Deps{pool, net, clock, queue, world, memory, quota, sink, panel_tools()}, cfg) {}
};
Service *S = nullptr;                          // about 130 KB, in PSRAM
std::atomic<bool> s_loaded{false};

// ------------------------------------------------------------ the settings
void readConfig() {                            // on the broker's task, before a conversation
  panel_config(S->cfg);
#if defined(AGENT_TEST_HOST)
  strcpy(S->cfg.api_key, "sk-ant-test-000000000000000000");
#else
  secretGet("key", S->cfg.api_key, sizeof S->cfg.api_key);
#endif
  S->agent.set_config(S->cfg);
}

std::atomic<bool> s_forgetAsk{false};         // the panel has answered by itself: an old "yes or no?" is over
std::atomic<bool> s_again{false};               // there may be another question in the queue

void conversation(void *) {                    // on the broker's task
  struct Busy { ~Busy() { S->sink.busy.store(false); } } busy;
  readConfig();
  AskRequest *r = (AskRequest *)psAlloc(sizeof(AskRequest));
  // One question a job: the trains and the weather get their turn between two.
  if (r && S->queue.next(*r)) { S->world.yields.store(false); S->world.pictured.store(false);
    g_foreign = false;
    if (s_forgetAsk.exchange(false)) S->agent.drop_ask();
    S_mcp = r->kind == AskKind::Question && linksMcp(r->text, r->session, !strncmp(r->text, kByClock, strlen(kByClock)), S->net.servers, S->net.tools) > 0;
    { String g; bool fresh = false; S->world.job([&] { fresh = linksGuideNew(g); }); if (fresh) panel_book(g.c_str()); }
    S->agent.run(*r); S->net.forget(); S_mcp = false; S->queue.finish(); s_again.store(true); }
  psFree(r);
  memset(S->cfg.api_key, 0, sizeof S->cfg.api_key);
  S->agent.set_config(S->cfg);                 // the key does not stay in memory
  S->quota.tick(true);
  dbgLogf("[agent] pool peak %u B, internal free %u min %u, stack free %u B\n", (unsigned)S->pool.peak(),
          (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
          (unsigned)uxTaskGetStackHighWaterMark(nullptr));
}
bool s_wantRun = false;                        // loop(): questions wait for the broker

// ------------------------------------------------------------ asking
void lookAround(Around &a) {
  memset(&a, 0, sizeof a);
  Snapshot &s = a.snap;
  s.temp_c = s.feels_c = s.wind_ms = s.rain_mm = s.room_c = s.room_rh = NAN;
  s.room_iaq = -1;
  const time_t t = time(nullptr);
  if (t > 1600000000) {
    struct tm l;
    localtime_r(&t, &l);
    s.year = l.tm_year + 1900; s.month = l.tm_mon + 1; s.day = l.tm_mday;
    s.hour = l.tm_hour; s.minute = l.tm_min; s.weekday = l.tm_wday;
  }
#if defined(CLIMATE_ENABLED)
  const ClimateReading in = climateGet();
  if (in.state == ClimateState::Ok) { s.room_c = in.tempC; s.room_rh = in.humidity; }
#endif
#if defined(XIAO_LINK_ENABLED)
  float roomC, roomRh;                               // a sensor away from the panel's own warmth, if there is one
  if (linkRoom(roomC, roomRh)) { s.room_c = roomC; s.room_rh = roomRh; }
#endif
  {
    JsonDocument d(webJsonAllocator());
    devicesJson(d.to<JsonObject>(), false);
    if (measureJson(d) < sizeof a.devices) serializeJson(d, a.devices, sizeof a.devices);
  }
  if (weatherConfigured()) { a.lat = settings.weatherLat; a.lon = settings.weatherLon; }
  weatherNoteShown();                          // keeps the forecast coming while questions are asked
  const WeatherData w = getWeather();
  if (w.valid) { s.temp_c = w.tempC; s.wind_ms = w.windKmh / 3.6f; strncpy(s.sky, sky_text(w.weatherCode), sizeof s.sky - 1); }
#if defined(WORLDCLOCK_ENABLED)
  // The nearest of the world clock's cities names the place, if one is near.
  float best = 40;                             // km, our choice: the same town or the next one
  for (int id = 0; (a.lat != 0 || a.lon != 0) && id < 256; id++) {
    WcCity c;
    if (!worldClockCity((uint8_t)id, &c)) continue;
    const float dy = (c.lat - a.lat) * 111.2f, dx = (c.lon - a.lon) * 111.2f * cosf(a.lat * (float)M_PI / 180), d = sqrtf(dx * dx + dy * dy);
    if (d < best) { best = d; strncpy(s.place, c.name, sizeof s.place - 1); s.place[sizeof s.place - 1] = 0; }
  }
#endif
  a.nships = -1;
#if defined(YACHTRADAR_ENABLED)
  if (yachtRadarHasData()) {
    JsonDocument d(webJsonAllocator());
    yachtRadarStatusJson(d.to<JsonObject>());
    if (!d["age"].isNull()) {
      a.shipAge = d["age"].as<uint32_t>();
      a.nships = 0;
      for (JsonObjectConst v : d["vessels"].as<JsonArrayConst>()) {
        if (a.nships >= 8) break;
        Ship &x = a.ships[a.nships++];
        strncpy(x.name, v["name"] | "", sizeof x.name - 1);
        x.dist_km = v["km"] | NAN; x.speed_kn = v["sog"] | NAN; x.length_m = v["len"] | NAN; x.bearing_deg = NAN;
      }
    }
  }
#endif
  a.atMs = millis();
}

// The questions on their way, for the album: the board keeps only answers.
struct Asked { uint16_t id = 0; String text; } s_asked[4];   // the queue's length
uint8_t s_askedAt = 0;

// The panel's own answer, at once and with no Claude (quick.h). Asked the same again within three minutes, the
// owner wants more than that, and the question goes the usual way. loop().
// known: only what it knows, and nothing done: Claude is at work, and may be busy with the same errands and lights.
size_t quickText(const char *text, const Around &a, char *out, size_t cap, bool known = false) {
  static String last;
  static uint32_t lastMs = 0;
  if (!known) {
    String said;
    if (errandsPhrase(text, said)) { strncpy(out, said.c_str(), cap - 1); out[cap - 1] = 0; out[utf8_cut(out, strlen(out), cap - 1)] = 0; return strlen(out); }
  }
#if defined(XIAO_LINK_ENABLED)
  if (!known && linkPart("leds")) {              // "make the strip red": done here and now
    QuickLight l;
    if (quick_light(text, l)) {
      LightWish w;
      w.effect = l.effect ? lights::byName(l.effect) : -1; w.rgb = l.rgb; w.bright = l.bright;
      String said;
      if (l.step && senseFollow()) senseFollow(constrain(senseFollowGain() + l.step, 10, 300));      // with the panel: "brighter" is a bigger correction
      else if (l.step) w.bright = constrain(senseLightBright() + l.step, 5, 100);
      if (l.on) w.bright = w.bright < 0 ? senseLightBright() : w.bright;
      senseLight(w, said);
      said = "Готово, " + said + ".";
      strncpy(out, said.c_str(), cap - 1); out[cap - 1] = 0;
      return strlen(out);
    }
    String names, said;
    char name[64];
    senseLightNames(names);
    if (quick_light_own(text, names.c_str(), name, sizeof name) && senseLightPlay(name, said)) {
      said = "Готово, " + said + ".";
      strncpy(out, said.c_str(), cap - 1); out[cap - 1] = 0;
      return strlen(out);
    }
  }
#endif
  if (last == text && millis() - lastMs < 180000) { last = ""; return 0; }
  QuickNow n;
  const Snapshot &s = a.snap;
  n.year = s.year; n.month = s.month; n.day = s.day; n.hour = s.hour; n.minute = s.minute; n.weekday = s.weekday;
  n.out_c = s.temp_c;
#if defined(XIAO_LINK_ENABLED)
  // Only the sensor in the room: the one on the board is in the panel's own warmth, and Claude says so.
  if (linkRoom(n.room_c, n.room_rh)) {
    if (!linkValue("i2c", "press", n.room_hpa, 60000)) n.room_hpa = NAN;
    if (!linkValue("i2c", "air", n.room_air, 60000)) n.room_air = NAN;
  } else n.room_c = n.room_rh = NAN;
#endif
  Guard g(S->worldL);
  const size_t k = quick_answer(text, n, S->world.notesIn ? S->world.notes.data() : nullptr, S->world.notes.size(), out, cap);
  if (k) { last = text; lastMs = millis(); }
  return k;
}
uint16_t s_elsewhere = 0;                        // this question's answer is read aloud elsewhere
uint16_t ask(const char *text, bool screen, uint32_t session, bool byClock = false) {
  AskRequest *r = (AskRequest *)heap_caps_calloc(1, sizeof(AskRequest), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  Around *a = (Around *)psAlloc(sizeof(Around));
  uint16_t id = 0;
  if (r && a) {
    lookAround(*a);
    if (S->world.notesIn) {
      MemPool pool(RawHeap{psAlloc, psResize, psFree}, 128 * 1024);
      Buf b(pool);
      { Guard g(S->worldL); S->world.notes.select(pool, text, b, sizeof a->notes - 64); }
      if (!b.bad() && b.size() < sizeof a->notes) memcpy(a->notes, b.c_str(), b.size() + 1);
    }
    { Guard g(S->worldL); S->world.around = *a; }
    r->source = AskSource::Web; r->kind = AskKind::Question; r->session = session; r->created_ms = millis();
    r->unattended = byClock;
    r->sinks = SINK_WEB | (screen ? SINK_SCREEN : 0);
    const size_t n = utf8_cut(text, strlen(text), sizeof r->text - 1);
    memcpy(r->text, text, n);
    const bool waiting = s_wantRun || s_again.load();
    if (!byClock && (waiting || S->sink.busy.load())) {            // the hour is not worth a queue, nor Claude's price: to the page only
      char *own = (char *)psAlloc(1600);
      if (own && quickText(r->text, *a, own, 1600, true)) {
        static uint16_t mine = 0;
        r->id = id = 0x7000 + mine++ % 0x1000;                     // not the queue's: those run on from where they are
        S->board.waiting(id);
        S->board.on_text(id, own, strlen(own));
        Outcome o;
        memset(&o, 0, sizeof o);
        o.code = Code::Ok;
        S->board.on_end(id, o, strlen(own));
        S->memory.talk_add(session, millis(), r->text, own); s_forgetAsk.store(true);
        sdJournalPrivate((String("Q ") + id + ": " + r->text).c_str());
      }
      psFree(own);
      if (id) { psFree(a); psFree(r); return id; }
    }
#if defined(XIAO_LINK_ENABLED)
    if (!waiting && !S->sink.busy.load()) senseGlowClear();        // the light was the last answer's
#endif
    id = S->queue.submit(*r);
    if (id) {
      S->board.waiting(id); s_wantRun = true;
#if defined(CONTROL_ENCODER_ENABLED)
      if (!byClock) ctrlTouches(true);
#endif
      Asked &q = s_asked[s_askedAt++ % 4];
      q.id = id; q.text = r->text;
      sdJournalPrivate((String("Q ") + id + ": " + r->text).c_str());
      // Nobody else in the queue and Claude is not at work: the panel may know it itself.
      char *own = !byClock && !S->sink.busy.load() && !waiting ? (char *)psAlloc(1600) : nullptr;
      const size_t k = own ? quickText(r->text, *a, own, 1600) : 0;
      if (k && S->queue.next(*r)) {
        if (screen) { size_t none; psFree(S->world.takeScene(none)); S->world.pictured.store(false); S->world.yields.store(false); }
        S->sink.on_begin(*r);
        S->sink.on_text(id, own, k);
        S->memory.talk_add(session, millis(), r->text, own); s_forgetAsk.store(true);        // so that the next question can lean on it
        Outcome o;
        memset(&o, 0, sizeof o);
        o.code = Code::Ok;
        S->sink.on_end(id, o, k);
        S->queue.finish();
        s_wantRun = false;
      }
      psFree(own);
    }
  }
  psFree(a); psFree(r);
  return id;
}

// ------------------------------------------------------------ the screen
enum Stage : uint8_t { OFF, LISTEN, THINKING, SCENE, CARD };
Stage    s_stage = OFF;
uint32_t s_stageMs = 0, s_stageFor = 0;        // since when, for how long; 0 until the answer
uint16_t s_dismissed = 0;                      // the question whose answer nobody wants on the screen
char    *s_card = nullptr; size_t s_cardLen = 0;
uint32_t s_cardMs = 0;

bool     s_home = false;                       // the script in memory is the AGENT page
String   s_homeHost;                           // the address in it
String   s_askedAs = "127.0.0.1:8080";         // the Host of the last request for the agent's page
char     s_view[1100] = "";                    // what the agent's page shows: its state letter and the text
uint32_t s_viewMs = 0;                         // when it was last heard of

void stage(Stage s, uint32_t ms) { if (s != THINKING) luaEffectsFilm(false); if (s != OFF) s_home = false; s_stage = s; s_stageMs = millis(); s_stageFor = ms; }

// card.lua with the answer in it, as a Lua string.
bool buildCard(const char *text) {
  psFree(s_card); s_card = nullptr;
  const char *mark = strstr(kCardLua, "@TEXT@");
  const size_t n = strlen(text), head = (size_t)(mark - kCardLua);
  char *d = (char *)psAlloc(sizeof(kCardLua) + 2 * n + 4);
  if (!d) return false;
  size_t o = head;
  memcpy(d, kCardLua, head);
  d[o++] = '"';
  for (size_t i = 0; i < n; i++) {
    const char c = text[i];
    if (c == '"' || c == '\\') d[o++] = '\\';
    d[o++] = (unsigned char)c < 0x20 ? ' ' : c;
  }
  d[o++] = '"';
  strcpy(d + o, mark + 6);
  s_card = d; s_cardLen = o + strlen(mark + 6);
  return true;
}

// The answer stays until somebody turns to another screen (the owner's wish, 2026-12-25): the scene in
// whole turns, the text with every page twice, and round again. A picture alone, or a text alone, just stays.
char    *s_scene = nullptr; size_t s_sceneLen = 0;
uint32_t s_sceneMs = 0;

// The film of the ball if it is ready (see agentLoop), or the ball drawn live.
bool showBall() { return luaEffectsFilm(true) || luaEffectsSetRam(kThinkingLua, sizeof(kThinkingLua) - 1); }
// Every other script for the screen goes through here: the film ends.
bool toScreen(const char *lua, size_t n) { luaEffectsFilm(false); return luaEffectsSetRam(lua, n); }

// The last scene Claude drew, kept until the next one so that it can be saved.
struct Last {
  char *lua = nullptr; size_t len = 0;
  String question, answer;
  uint8_t *thumb = nullptr;                    // PSRAM, ALBUM_THUMB
  bool pictured = false, saved = false;
} s_last;

void keepLast(uint16_t id, const char *scene, size_t n, const char *answer) {
  if (!scene) return;                          // words alone: the drawing before them can still be kept
  psFree(s_last.lua);
  s_last.lua = nullptr;
  if (!(s_last.lua = (char *)psAlloc(n + 1))) return;
  memcpy(s_last.lua, scene, n);
  s_last.lua[n] = 0;
  s_last.len = n;
  s_last.answer = answer;
  s_last.question = "";
  for (const Asked &a : s_asked) if (a.id == id) s_last.question = a.text;
  s_last.pictured = s_last.saved = false;
}
void picture() {
  if (!s_last.thumb) s_last.thumb = (uint8_t *)psAlloc(ALBUM_THUMB);
  static uint32_t tried = 0;
  if (millis() - tried < 1000 || !s_last.thumb) return;
  tried = millis();
  if (!luaEffectsThumb(s_last.thumb)) return;
  for (size_t i = 0; i < ALBUM_THUMB && !s_last.pictured; i++) s_last.pictured = s_last.thumb[i] != 0;     // all black: not drawn yet
}

bool s_photoAnswer = false;                    // a click on it opens the photograph for the knob
bool PanelWorld::keepDrawn(const char *name, const char *title, const char *about, bool gallery, String &said) {
  char *copy = nullptr;
  size_t n = 0;
  {
    Guard g(lock);
    const char *from = scene ? scene : s_last.lua;
    n = scene ? sceneLen : from ? s_last.len : 0;
    if (from && (copy = (char *)psAlloc(n + 1))) { memcpy(copy, from, n); copy[n] = 0; }
  }
  const bool ok = drawnScreen(name, title, about, gallery, copy, n, said);
  psFree(copy);
  return ok;
}
// One line of a comment out of any text.
String oneLine(const char *t, size_t most) {
  String o;
  for (const char *c = t ? t : ""; *c; c++) { const char x = (uint8_t)*c < 0x20 ? ' ' : *c; if (x != ' ' || (o.length() && !o.endsWith(" "))) o += x; }
  o.trim();
  return o.substring(0, utf8_cut(o.c_str(), o.length(), most));
}
bool drawnFresh(const char *lua) { return lua && !strncmp(lua, "PERIOD=", 7) && strstr(lua, "local px=(function(P)"); }
bool screenStem(const char *stem) {
  const size_t len = strlen(stem);
  bool good = len >= 2 && len <= 24;
  for (const char *c = stem; *c; c++) good &= isalnum((uint8_t)*c) || *c == '_';
  return good;
}
bool screenMine(const char *src) { const char *by = src ? strstr(src, "-- @by agent\n") : nullptr; return by && by - src <= 400; }
int screenAt(const char *name) {
  for (uint8_t i = 0; i < luaStoreCount(); i++) { char a[40], b[40]; if ((luaStoreStem(i, a, sizeof a) && !strcasecmp(a, name)) || (luaStoreName(i, b, sizeof b) && !strcasecmp(b, name))) return i; }
  return -1;
}
// loop(). The store tries the script before the old one is touched.
bool storeScreen(const char *stem, const String &head, const char *body, size_t n, String &why) {
  char err[160] = "";
  bool ok = luaStoreBegin(stem, err, sizeof err);
  if (ok) {
    ok = luaStoreWrite((const uint8_t *)head.c_str(), head.length()) && luaStoreWrite((const uint8_t *)body, n);
    if (!ok) { snprintf(err, sizeof err, "нет места"); luaStoreAbort(); }
    else ok = luaStoreFinish(err, sizeof err);
  }
  if (ok && luaEffectCurrent() >= (int16_t)(luaEffectCount() - luaStoreCount())) luaEffectsReload();     // as the portal's upload does: the list has moved
  dbgLogf("[agent] the screen %s, %u B: %s\n", stem, (unsigned)(head.length() + n), ok ? "kept" : err);
  why = err;
  return ok;
}
bool drawnScreen(const char *stem, const char *title, const char *about, bool gallery, const char *lua, size_t n, String &said) {
  static const char kBy[] = "-- @by agent\n", kWish[] = "-- @gallery wish\n";
  if (!screenStem(stem)) { said = "имя экрана: латинские буквы, цифры и _, от 2 до 24 знаков"; return false; }
  int at = -1;
  for (uint8_t i = 0; i < luaStoreCount(); i++) { char s[32]; if (luaStoreStem(i, s, sizeof s) && !strcasecmp(s, stem)) at = i; }
  char *old = nullptr;
  size_t oldN = 0;
  if (at >= 0) {
    old = luaStoreRead((uint8_t)at, &oldN);
    const char *by = old ? strstr(old, kBy) : nullptr;
    if (!by || by - old > 400) { luaStoreRelease(old); said = "экран с таким именем уже есть, и рисовал его не агент: нужно другое имя"; return false; }
  }
  // Only what draw_scene made: it begins so (panel_tools.cpp). A photograph is not a drawing, and may have people in it.
  const bool drawn = drawnFresh(lua);
  String head;
  if (!drawn && !(gallery && old)) {
    luaStoreRelease(old);
    said = lua ? "это не рисунок, а фотография: экраном становится только рисунок draw_scene" : "рисунка ещё не было: сначала нужен draw_scene";
    return false;
  }
  const char *body = lua;
  if (gallery && old && !(title && title[0])) {        // the wish alone: the screen stays as it is
    // A copy of somebody's screen may have people in it, and the gallery is open to all.
    if (strstr(old, "\n-- @from ")) { luaStoreRelease(old); said = "это переделка другого экрана: в открытую галерею её отправит только сам хозяин"; return false; }
    if (strstr(old, kWish)) { luaStoreRelease(old); said = "экран уже отложен для галереи"; return true; }
    char *q = strstr(old, kBy) + sizeof kBy - 1;
    head = String(old).substring(0, q - old) + kWish;
    body = q; n = oldN - (q - old);
  } else {
    if (!drawn) { luaStoreRelease(old); said = "сначала нужен рисунок draw_scene"; return false; }
    const String t = oneLine(title && title[0] ? title : stem, 60), w = oneLine(about, 300);
    String up = stem;
    up.toUpperCase();
    head = String("-- @upload-only\n-- ") + up + " - " + t + "\n" + kBy + (gallery ? kWish : "") + "-- @name.ru " + t + "\n";
    if (w.length()) head += "-- @about.ru " + w + "\n";
  }
  if (at < 0 && luaStoreCount() >= LUA_USER_MAX) { said = String("все места для экранов заняты (") + LUA_USER_MAX + "): удалите лишний на портале, Effects & clips"; return false; }
  String err;
  const bool ok = storeScreen(stem, head, body, n, err);
  luaStoreRelease(old);
  said = ok ? String("экран ") + stem + " установлен на панель" + (gallery ? " и отложен для галереи: на GitHub его отправят с компьютера, когда хозяин подтвердит" : "") : String("не получилось: ") + err;
  return ok;
}

bool s_fromAlbum = false;                      // what is on the screen came out of the album

void dropAnswer() {
  s_fromAlbum = s_photoAnswer = false;
  psFree(s_scene); s_scene = nullptr;
  psFree(s_card); s_card = nullptr;
}
bool showScene() {
  if (!s_scene || !toScreen(s_scene, s_sceneLen)) return false;
  stage(SCENE, s_card ? s_sceneMs : 0);
  return true;
}
bool showCard() {
  if (!s_card || !toScreen(s_card, s_cardLen)) return false;
  stage(CARD, s_cardMs);
  return true;
}

// Takes scene over (or nullptr). text "." or "" is no text.
void present(char *scene, size_t n, const char *text, bool ok, bool yields = false) {
  dropAnswer();
  if (scene) {
    int period = 8;
    sscanf(scene, "PERIOD=%d", &period);       // t_draw puts it first
    if (period < 1) period = 8;
    const uint32_t turn = (uint32_t)period * 1000;
    s_sceneMs = (kSceneMs + turn - 1) / turn * turn;
    s_scene = scene; s_sceneLen = n;
  }
  if (text[0] && strcmp(text, ".") && buildCard(text)) {   // ".": the picture is the whole answer (PANEL.md 11.1)
    const uint32_t pages = (utf8_chars(text, strlen(text)) + 107) / 108;     // about 18 letters a line, 6 lines
    s_cardMs = !s_scene ? (ok ? 0 : kErrorMs) : pages < 2 ? 12000 : pages * 12000;   // 6 s a page, twice
    if (yields && !s_scene) s_cardMs = 4000 + pages * 4000;            // then what was asked for
  }
  if (!showScene() && !showCard()) { dropAnswer(); stage(OFF, 0); }
}

void showAnswer(uint16_t id) {
  size_t n = 0;
  char *scene = S->world.takeScene(n);
  Board::Row *row = (Board::Row *)psAlloc(sizeof(Board::Row));
  const bool have = row && S->board.get(id, *row) && row->n;
  if (have) {                                  // for the card only: personal
    String line = String("A ") + id + " code " + (int)row->code + (scene ? " with a scene: " : ": ") + row->text;
    sdJournalPrivate(line.c_str());
  }
  keepLast(id, scene, n, have ? row->text : "");
#if defined(SOUND_ENABLED)
  if (have && id != s_dismissed && row->code == Code::Ok && id != s_elsewhere) soundAnswer(row->text);      // aloud, if the owner wants it so
#endif
#if defined(XIAO_LINK_ENABLED)
  if (have && row->code != Code::Ok) senseSignal(SIGNAL_ERROR);
#endif
  if (have && id != s_dismissed) {
    const bool photo = scene && S->world.pictured.load();
    present(scene, n, row->text, row->code == Code::Ok, S->world.yields.load());
    s_photoAnswer = photo;
  }
  else { psFree(scene); dropAnswer(); stage(OFF, 0); }
  psFree(row);
}

// The page is open in a browser, or its text has changed: the panel shows the same.
void listen(const char *view, bool fresh) {
  s_viewMs = millis();
  if (!fresh || S->sink.working.load() || s_stage == THINKING) return;
  strncpy(s_view, view, sizeof s_view - 1);
  s_view[utf8_cut(s_view, strlen(s_view), sizeof s_view - 1)] = 0;
  if (!luaEffectsSetInput(s_view) || s_stage == LISTEN) return;
  dropAnswer();
  if (toScreen(kListenLua, sizeof(kListenLua) - 1)) stage(LISTEN, 0);
}

void screenLoop() {
  if (s_stage == LISTEN && millis() - s_viewMs > kViewMs) stage(OFF, 0);   // the browser is gone
  const uint16_t done = S->sink.finished.exchange(0);
  if (done) showAnswer(done);
  const uint16_t now = S->sink.working.load();
  if (now && s_stage != THINKING && now != s_dismissed && showBall()) stage(THINKING, 0);
  if (!now && !done && s_stage == THINKING && !S->sink.finished.load()) stage(OFF, 0);   // cancelled
  if (s_stage == THINKING && millis() - s_stageMs > 1000 && luaEffectRamFailed()) {  // the handshake can starve its load
    if (showBall()) stage(THINKING, 0);
  }
  if (s_stage == SCENE && s_last.lua && !s_last.pictured && !s_fromAlbum && millis() - s_stageMs > 4000) picture();
  if (s_stage == SCENE && millis() - s_stageMs > 1000 && luaEffectRamFailed()) {   // it passed the trial and broke later
    psFree(s_scene); s_scene = nullptr;
    s_cardMs = 0;                                // the text stays alone
    if (!showCard()) { dropAnswer(); stage(OFF, 0); }
  }
#if defined(NIGHT_CLOCK_ENABLED)
  // A card and its picture take turns until somebody touches the knob. By night nobody does: two minutes, and the clock is back.
  static uint32_t answerMs = 0;
  if (s_stage != SCENE && s_stage != CARD) answerMs = 0;
  else if (!answerMs) answerMs = millis() | 1;
  else if (nightHolds() && !errandsRinging() && millis() - answerMs > 120000) { dropAnswer(); stage(OFF, 0); answerMs = 0; }
#endif
  if (s_stageFor && millis() - s_stageMs >= s_stageFor) {
    if (!(s_stage == SCENE ? showCard() : showScene())) { dropAnswer(); stage(OFF, 0); }
  }
#if defined(XIAO_LINK_ENABLED)
  senseMood(s_stage == THINKING ? MOOD_THINK : s_stage == SCENE || s_stage == CARD ? MOOD_ANSWER : MOOD_NONE);
#endif
}

// ------------------------------------------------------------ the page
uint8_t  s_wrongPins = 0;
uint32_t s_lockedMs = 0;

void reply(int code, JsonDocument &d) {
  String out;
  serializeJson(d, out);
  server.sendHeader("Cache-Control", "no-store");
  sendJsonBytesGuarded(code, out.c_str(), out.length(), false);   // by pieces, minding the radio's memory
}
void refuse(int code, const char *why) { JsonDocument d(webJsonAllocator()); d["success"] = false; d["error"] = why; reply(code, d); }

bool pinWellFormed(const char *p) {
  const size_t n = p ? strlen(p) : 0;
  if (n < 4 || n > 12) return false;
  for (size_t i = 0; i < n; i++) if (p[i] < '0' || p[i] > '9') return false;
  return true;
}
char s_pin[16] = "";                           // read once: a file on every request cost 120 ms of the screen
bool s_pinRead = false;
bool pinStored(char *d, size_t cap) {
  if (!s_pinRead) { secretGet("pin", s_pin, sizeof s_pin); s_pinRead = true; }
  strncpy(d, s_pin, cap - 1);
  d[cap - 1] = 0;
  return d[0] != 0;
}
// 0 right, else the HTTP code of the refusal, already sent.
int pinCheck(const char *given) {
  char want[16];
  if (!pinStored(want, sizeof want)) { refuse(409, "pin not set"); return 409; }
  if (s_wrongPins >= kPinTries) {
    if (millis() - s_lockedMs < kPinLockMs) { refuse(429, "too many wrong PINs, wait a minute"); return 429; }
    s_wrongPins = 0;
  }
  const size_t n = strlen(want);
  uint8_t diff = !given || strlen(given) != n;
  for (size_t i = 0; !diff && i < n; i++) diff |= (uint8_t)(given[i] ^ want[i]);
  if (!diff) { s_wrongPins = 0; return 0; }
  if (++s_wrongPins >= kPinTries) s_lockedMs = millis();
  refuse(403, "wrong PIN");
  return 403;
}
bool keyStored() {
#if defined(AGENT_TEST_HOST)
  return true;
#else
  return LittleFS.exists("/agent/key");
#endif
}

void handleGet() {                             // nothing personal: no PIN is asked
  netMarkHttp();
  char pin[16];
  JsonDocument d(webJsonAllocator());
  d["success"] = true; d["key"] = keyStored(); d["pin"] = pinStored(pin, sizeof pin);
  d["model"] = S->cfg.model; d["loaded"] = s_loaded.load();
  const QuotaState q = S->quota.state(); const QuotaLimits l = panel_limits();
  d["asks"] = q.asks; d["asksMax"] = l.asks; d["searches"] = q.searches; d["searchesMax"] = l.searches;
  d["tokensIn"] = q.in_tokens; d["tokensOut"] = q.out_tokens; d["usd"] = q.micro_usd / 1e6;
  d["poolPeak"] = S->pool.peak(); d["onScreen"] = agentOnScreen();
  d["canSave"] = s_last.lua && !s_last.saved;
  d["canScreen"] = s_last.lua && !strncmp(s_last.lua, "PERIOD=", 7);
  reply(200, d);
}

void handlePost() {
  netMarkHttp();
  if (webOriginForeign() || webHostForeign()) return refuse(403, "refused: this request came from another origin");
  if (!server.header("Content-Type").startsWith("application/json")) return refuse(415, "Content-Type must be application/json");
  if (server.clientContentLength() > 4096) return refuse(413, "body too large");
  JsonDocument in(webJsonAllocator());
  if (deserializeJson(in, server.arg("plain")) || !in.is<JsonObject>()) return refuse(400, "invalid JSON");
  const char *pin = in["pin"] | (const char *)nullptr;

  if (!in["setPin"].isNull()) {
    const char *fresh = in["setPin"] | (const char *)nullptr;
    if (!pinWellFormed(fresh)) return refuse(400, "a PIN is 4 to 12 digits");
    char old[16];
    if (pinStored(old, sizeof old) && pinCheck(pin)) return;
    s_pinRead = false;
    if (!secretSet("pin", fresh)) return refuse(500, "the settings store refused the write");
    JsonDocument d(webJsonAllocator()); d["success"] = true; return reply(200, d);
  }
  if (in["bye"] | false) {                     // the page was closed; nothing personal, no PIN
    if (s_stage == LISTEN) stage(OFF, 0);
    JsonDocument d(webJsonAllocator()); d["success"] = true; return reply(200, d);
  }
  const char *view = in["view"] | "";
  if ((in["here"] | false) && (view[0] == 'p' || view[0] == 'k')) {   // a PIN or a key is being typed: only how long it is
    char v[24] = "";
    const int n = in["dots"] | 0;
    v[0] = view[0];
    for (int i = 1; i <= n && i <= 20; i++) { v[i] = '*'; v[i + 1] = 0; }
    listen(v, in["fresh"] | false);
    JsonDocument d(webJsonAllocator()); d["success"] = true; return reply(200, d);
  }
  if (pinCheck(pin)) return;

  JsonDocument d(webJsonAllocator());
  d["success"] = true;
  if (in["here"] | false) {
    String v = "q";
    for (const char *c = in["text"] | ""; *c; c++) v += (uint8_t)*c < 0x20 ? ' ' : *c;
    listen(v.c_str(), in["fresh"] | false);
#if defined(VOICE_IN_ENABLED)
  } else if (in["listen"].is<bool>()) {
    String why;
    if (!in["listen"].as<bool>()) voiceInStop(); else if (!voiceInStart(why)) return refuse(409, why.c_str());
    voiceInJson(d["heard"].to<JsonObject>());
  } else if (in["heard"] | false) {
    voiceInJson(d["heard"].to<JsonObject>());
#endif
  } else if (in["ask"].is<const char *>()) {
    const char *q = in["ask"];
    if (strlen(q) > sizeof(AskRequest::text) - 1) return refuse(400, "the question is too long");
    const uint16_t id = ask(q, in["screen"] | true, in["session"] | 1u);
    if (!id) return refuse(503, "the queue is full or the question is empty");
    if (!(in["aloud"] | true)) s_elsewhere = id;            // a speaker with Alice has asked it and reads the answer itself
    d["id"] = id;
  } else if (in["state"].is<int>()) {
    Board::Row *row = (Board::Row *)psAlloc(sizeof(Board::Row));
    if (!row) return refuse(503, "out of memory");
    if (!S->board.get((uint16_t)in["state"].as<int>(), *row)) { psFree(row); return refuse(404, "no such question"); }
    static const char *const N[] = {"", "accepted", "thinking", "tool", "search", "answer"};
    d["state"] = N[(uint8_t)row->state < 6 ? (uint8_t)row->state : 0]; d["tool"] = (const char *)row->tool;
    d["done"] = row->done; d["code"] = (uint8_t)row->code;
    if (row->done) d["text"] = String(row->text);
    psFree(row);
  } else if (in["cancel"].is<int>()) {
    d["cancelled"] = S->queue.cancel((uint16_t)in["cancel"].as<int>());
  } else if (in["resetLimit"] | false) {        // the day's counters, for the PIN typed once more
    if (pinCheck(in["confirm"] | (const char *)nullptr)) return;
    const QuotaState q = S->quota.state();
    char b[200];
    // What Quota::tick writes, with nothing asked yet; the tokens stay, they were paid for.
    const int n = snprintf(b, sizeof b, "{\"day\":%lu,\"asks\":0,\"auto\":0,\"searches\":0,\"in\":%lu,\"out\":%lu,\"usd\":%lu}",
                           (unsigned long)q.day, (unsigned long)q.in_tokens, (unsigned long)q.out_tokens, (unsigned long)q.micro_usd);
    if (!S->store.save("oracle_quota.json", b, (size_t)n)) return refuse(500, "the settings store refused the write");
    S->quota.load();
    dbgLogf("[agent] the day's limit was reset: %u questions, %u searches before\n", q.asks, q.searches);
  } else if (in["save"] | false) {
    if (!s_last.lua) return refuse(409, "сохранять нечего: рисунка ещё не было");
    if (!s_last.saved) {
      if (!s_last.pictured && s_stage == SCENE && !s_fromAlbum) picture();
      String why;
      const String id = albumSave(s_last.question.c_str(), s_last.answer.c_str(), s_last.pictured ? s_last.thumb : nullptr, s_last.lua, s_last.len, why);
      if (!id.length()) return refuse(500, why.c_str());
      s_last.saved = true;
    }
    d["card"] = albumOnCard();
  } else if (in["screen"].is<const char *>()) {  // the last drawing, or one of the album
    String said;
    size_t n = 0;
    char *lua = nullptr;
    if (in["from"].is<const char *>()) {
      AlbumItem it;
      lua = albumRead(in["from"], it) ? albumScript(in["from"], n) : nullptr;
      if (!lua) return refuse(404, "такого рисунка нет");
    }
    const bool ok = drawnScreen(in["screen"], in["title"] | "", in["about"] | "", in["gallery"] | false, lua ? lua : s_last.lua, lua ? n : s_last.len, said);
    psFree(lua);
    if (!ok) return refuse(409, said.c_str());
    d["said"] = said;
  } else if (in["album"].is<int>()) {            // eight from this one on, newest first, without their pictures
    String ids[8];
    int total = 0;
    const int from = constrain(in["album"].as<int>(), 0, 1000);
    const int n = albumList(ids, from, 8, total);
    JsonArray list = d["items"].to<JsonArray>();
    for (int k = 0; k < n; k++) {
      AlbumItem it;
      if (!albumRead(ids[k].c_str(), it)) continue;
      JsonObject o = list.add<JsonObject>();
      o["id"] = it.id; o["q"] = it.question; o["pic"] = it.thumb.length() > 0;
    }
    d["total"] = total; d["card"] = albumOnCard();
  } else if (in["pic"].is<const char *>()) {
    if (webBusyRefuse()) return;                 // the page asks again
    AlbumItem it;
    if (!albumRead(in["pic"], it)) return refuse(404, "такого рисунка нет");
    d["rgb"] = it.thumb;
  } else if (in["show"].is<const char *>()) {
    AlbumItem it;
    size_t n = 0;
    if (S->sink.working.load()) return refuse(503, "агент сейчас думает, подождите ответа");
    char *lua = albumRead(in["show"], it) ? albumScript(in["show"], n) : nullptr;
    if (!lua) return refuse(404, "такого рисунка нет");
#if defined(XIAO_LINK_ENABLED)
    senseGlowClear();
#endif
    present(lua, n, it.answer.c_str(), true);
    s_fromAlbum = true;
  } else if (in["remove"].is<const char *>()) {
    if (!albumDelete(in["remove"])) return refuse(404, "такого рисунка нет");
  } else if (in["dismiss"] | false) {
    agentDismiss();
  } else if (in["memory"] | false) {
    if (!s_loaded.load()) d["facts"].to<JsonArray>();
    else {
      MemPool pool(RawHeap{psAlloc, psResize, psFree}, 256 * 1024);
      Buf b(pool);
      S->memory.put_facts(b, "", "", 120000);      // all of them
      JsonDocument f(webJsonAllocator());
      if (!deserializeJson(f, b.c_str())) d["facts"] = f; else d["facts"].to<JsonArray>();
      // and what is on the card, the newest first, a hundred at the most
      d["notes"] = S->world.notesIn ? S->world.notes.count() : -1;
      Guard g(S->worldL);
      const char *p = S->world.notes.data();
      int left = 100;
      for (const char *e = p + S->world.notes.size(); S->world.notesIn && e > p && left--;) {
        const char *l = e - 1;
        while (l > p && l[-1] != '\n') l--;
        JsonDocument n(webJsonAllocator());
        if (!deserializeJson(n, l, (size_t)(e - 1 - l))) {
          JsonObject o = d["facts"].add<JsonObject>();
          o["id"] = n["id"];
          o["text"] = String(n["t"] | "") + ": " + (n["x"] | "");
        }
        e = l;
      }
    }
  } else if (in["forget"].is<int>()) {
    MemPool pool(RawHeap{psAlloc, psResize, psFree}, 32 * 1024);
    if (in["forget"].as<int>() >= NOTE_FIRST_ID) d["forgot"] = S->world.notesIn && !S->world.noteDrop(in["forget"].as<int>());
    else d["forgot"] = s_loaded.load() && S->memory.forget(pool, (uint16_t)in["forget"].as<int>());
  } else return refuse(400, "one of ask, state, cancel, here, resetLimit, save, album, pic, show, remove, dismiss, memory, forget, setPin");
  reply(200, d);
}

}  // namespace

// ------------------------------------------------------------ public
void agentBegin() {
  if (S) return;
  void *p = psAlloc(sizeof(Service));
  if (!p) { Serial.println("[agent] no PSRAM: the agent is off"); return; }
  S = new (p) Service();
  panel_config(S->cfg);
  g_card = &S->world;
  g_photos = &S->world;
  g_device = &S->world;
  g_notebook = &S->world.notebook;
  errandsBegin();
  dbgLogf("[agent] ready, %u B in PSRAM\n", (unsigned)sizeof(Service));
}

void agentLoop() {
  if (!S) return;
  if (!s_loaded.load()) {                      // the first pass: no conversation can be running yet
    secretsFromNvs();
    S->memory.load(S->pool);
    S->quota.load();
    s_loaded.store(true);
    luaEffectsFilmMake(kThinkingLua, sizeof(kThinkingLua) - 1, 160, 20);   // its PERIOD is 8 s: 3.9 MB of 15 free
  }
  if (s_again.exchange(false)) s_wantRun = true;
#if defined(CLIMATE_ENABLED)
  climateNoteShown();                          // the board's sensor is read while somebody may ask: every ten seconds
#endif
  if (s_wantRun && !S->sink.busy.load()) {
    S->sink.busy.store(true);                    // from here, not from its first line: it may wait for the broker
    if (nbRunLong(conversation, nullptr)) s_wantRun = false; else S->sink.busy.store(false);
  }
  S->world.tryScene();
  S->world.tryCard();
  S->world.tryJob();
  S->world.notesLoop();
  uint16_t id; uint8_t sinks;
  while (S->queue.pop_dropped(id, sinks)) { Outcome o; memset(&o, 0, sizeof o); o.code = Code::Cancelled; S->board.on_end(id, o, 0); }
  screenLoop();
  linksLoop();
  errandsLoop();
}


void agentHeard(const char *now, const char *why) {
  if (!S) return;
  if (why) dbgLogf("[agent] not heard: %s\n", why);
  const String v = String("q") + (why ? why : now);
  if (v.length() == 1) { if (s_stage == LISTEN) stage(OFF, 0); return; }
  listen(v.c_str(), true);
}
uint16_t agentAskAloud(const char *text) { return S ? ask(text, true, 77) : 0; }      // a conversation of its own, so that "and tomorrow?" is understood
bool agentPinOk(const char *given) { return S && !pinCheck(given); }
bool agentKeySave(const char *v) { return secretSet("key", v); }
bool agentKeyStored() { return keyStored(); }
void agentForget() {
  s_pinRead = false;
  secretSet("pin", nullptr); secretSet("key", nullptr);
  linksForget();
  for (const char *n : {"oracle_facts.json", "oracle_answers.json", "oracle_quota.json", "oracle_talk.json"}) LittleFS.remove(String("/agent/") + n);
}

// The AGENT page: home.lua with this panel's address in it, as text and as two codes.
template <class V> void codeText(const char *url, String &out) {
  uint8_t m[V::N][V::N];
  if (!qr_make<V>(url, m)) return;
  for (int y = 0; y < V::N; y++) for (int x = 0; x < V::N; x++) out += m[y][x] ? '1' : '0';
}
void agentHome(bool on) {
  if (!on || !S || s_stage != OFF) return;
  const IPAddress ip = WiFi.localIP();
  // A virtual twin lives behind its computer's address translation (10.0.2.x): what opens it is the
  // address the portal was last asked by.
  const bool twin = ip[0] == 10 && ip[1] == 0 && ip[2] == 2;
  const String host = twin ? s_askedAs : ip.toString();
  if (s_home && host == s_homeHost) return;
  const String url = "HTTP://" + host + "/A";    // capitals and a short path: a smaller code
  String lua, big, safe;
  codeText<Qr1L>(url.c_str(), big);
  codeText<Qr2Q>(url.c_str(), safe);
  if (!lua.reserve(sizeof(kHomeLua) + 1200)) return;
  lua = kHomeLua;
  lua.replace("@QR1@", big); lua.replace("@QR2@", safe); lua.replace("@HOST@", host);
  if (toScreen(lua.c_str(), lua.length())) { s_home = true; s_homeHost = host; }
}

// ---- for the errands (errands.h)
void *agentAlloc(size_t n) { return psAlloc(n); }
bool agentFree() { return S && !S->sink.working.load() && !S->sink.finished.load() && (s_stage == OFF || s_stage == LISTEN || (s_stage != THINKING && millis() - s_stageMs > 60000)); }
bool agentShow(char *lua, size_t n, uint32_t ms) {
  dropAnswer();
  s_scene = lua; s_sceneLen = n; s_sceneMs = ms;
  if (!showScene()) { dropAnswer(); stage(OFF, 0); return false; }
  s_stageFor = ms;
  s_fromAlbum = true;                            // no picture of it is taken for the album
  return true;
}
uint16_t agentAskFor(const char *text) { return S ? ask(text, true, esp_random() | 1, true) : 0; }

bool agentOnScreen() { return s_stage != OFF; }
bool agentThinking() { return S && S->sink.working.load() != 0; }
bool agentAnswering() { return s_stage == THINKING || s_stage == SCENE || s_stage == CARD; }
bool agentPhotoOnScreen() { return s_photoAnswer && (s_stage == SCENE || s_stage == CARD) && photoViewReady(); }
void agentDismiss() {
  if (S) s_dismissed = S->sink.working.load();
  dropAnswer();
  stage(OFF, 0);
}

void agentWebBegin() {
  if (!S) return;
  // Not behind webBusyRefuse(): the conversation itself holds the network lock,
  // and the page asks how it goes. The answers here are a few hundred bytes.
  server.on("/api/agent", HTTP_GET, handleGet);
  server.on("/api/agent", HTTP_POST, handlePost);
#if defined(AGENT_TEST_HOST)
  server.on("/api/test/away", HTTP_POST, []() { extern bool netTestAway; netTestAway = server.arg("on") != "0"; server.send(200, "text/plain", String(pipeCount()) + " " + pipeCan() + " " + pipeWhy()); });
  // A server that does not answer, with the client's memory as the heap may give it: dirty. how=old is the library's own client.
  server.on("/api/test/silent", HTTP_POST, []() {
    const bool old = server.arg("how") == "old";
    bool whole = true;
    for (int i = 0; i < 5 && whole; i++) {
      void *p[6];
      for (void *&x : p) { x = malloc(sizeof(sslclient_context)); if (x) memset(x, 0xA5, sizeof(sslclient_context)); }
      for (void *x : p) free(x);
      WiFiClientSecure *c = old ? new WiFiClientSecure : new TlsClient(false);
      c->setInsecure();
      c->connect(IPAddress(10, 0, 2, 99), 443, 150);
      delete c;
      whole = heap_caps_check_integrity_all(true);
    }
    server.send(200, "text/plain", whole ? "whole" : "SPOILED");
  });
  server.on("/api/test/hang", HTTP_POST, []() {       // as the panel did: the core stands with its interrupts off
    if (server.arg("how") == "panic") abort();
    if (server.arg("how") == "spoil") { char *p = (char *)heap_caps_malloc(100, MALLOC_CAP_SPIRAM); memset(p, 7, 140); server.send(200, "text/plain", "spoiled"); return; }
    static portMUX_TYPE m = portMUX_INITIALIZER_UNLOCKED;
    portENTER_CRITICAL(&m);
    for (;;) {}
  });
  server.on("/api/test/deaf", HTTP_POST, []() { extern void netTestDeafen(bool); extern uint32_t netTestAnswers; netTestDeafen(server.arg("on") != "0"); server.send(200, "text/plain", String(netTestAnswers)); });
#endif
  auto page = []() { if (!webHostForeign() && server.hostHeader().length() < 22) s_askedAs = server.hostHeader(); webSendPage(kAgentPage); };
  server.on("/agent", HTTP_GET, page);
  errandsWebBegin();
  linksWebBegin();
#if defined(SOUND_ENABLED)
  soundWebBegin();
  speakersWebBegin();
#endif
  server.on("/A", HTTP_GET, page);             // as the QR code spells it
}

#endif  // AGENT_ENABLED
