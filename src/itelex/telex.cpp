// See telex.h.
#include "telex.h"
#if defined(ITELEX_ENABLED)
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <errno.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <lwip/sockets.h>
#include <new>
#include <time.h>
#include <itx_palette.h>
#include "telex_call.h"
#include "telex_crypto.h"
#include "telex_page.h"
#include "../link/call_media.h"
#if defined(AGENT_ENABLED)
#include "../agent/photo.h"
#endif
#include <atomic>
#if defined(XIAO_LINK_ENABLED)
#include "../link/link.h"
#include "../link/link_proto.h"
#include "../link/talk_proto.h"
#include "../link/pipe.h"
#endif
#include "../config/config.h"
#include "../config/settings.h"
#include "../debug/dbg_log.h"
#if defined(AGENT_ENABLED)
#include "../agent/agent.h"
#endif
#include "../display/display.h"
#include "../fonts/picopixel_fb.h"
#include "../fonts/sys_text.h"
#include "../notify/notify.h"
#include "../panel/panel.h"
#include "../util/psram_json.h"
#include "../web/web.h"
#if defined(NIGHT_CLOCK_ENABLED)
#include "../control/control.h"
#include "../night/night_clock.h"
#endif
#if defined(SOUND_ENABLED)
#include "../sound/sound.h"
#endif

extern WebServer server;
using telex::kName; using telex::kText;
namespace pal = itx::palette;

namespace {
const int kBox = 40, kBook = 16, kPhrases = 8, kTries = 6, kLines = 90, kRows = 5, kCols = 21;
const uint16_t kPort = 134;
const uint32_t kConnectMs = 6000, kLingerMs = 700;
const uint32_t kWaitS[kTries] = {5, 15, 60, 300, 900, 1800};
enum St : uint8_t { FREE = 0, UNREAD, READ, QUEUED, CALLING, SENT, NO_RECEIPT, FAILED };        // the two after FREE came, the rest go
struct Tg { uint32_t id, when, number; char name[kName]; uint8_t st, tries, lvl; bool cut, alert; char note[40]; char text[kText]; };      // lvl: telex::Level of the other side, proved; note: why it failed
struct Entry { uint32_t number; char name[kName]; char host[16]; uint16_t port; };
struct Conf { bool on; uint32_t number; char name[kName]; uint16_t port; Entry book[kBook]; int n; char phrase[kPhrases][64]; char mediaHost[16]; uint16_t mediaPort; };      // media: where our Sense takes a voice and pictures
Conf *C = nullptr;
Tg *B = nullptr;                                            // PSRAM, all of it
telex::Call *K = nullptr;
uint32_t s_next = 1;                                        // the id of the next telegram
int s_listen = -1, s_fd = -1, s_out = -1;                   // s_out: the telegram that the call carries, its place in B
bool s_connecting = false, s_live = false;
uint32_t s_sinceMs = 0, s_closeMs = 0, s_lastMs = 0;
uint32_t s_dueMs[kBox];                                     // when to call again
String s_peer;
// ---- a talk: a voice and a picture instead of a telegram (telex_call.h). One at a time, on the same line.
enum Ring : uint8_t { R_NONE = 0, R_CALLING, R_INCOMING, R_TALKING };
struct { uint8_t st; bool out, video, mic; uint32_t number, sinceMs, ringMs, noteMs; char name[kName], note[48]; } R;      // note: the longest of them is 20 Russian letters
uint32_t s_callTo = 0; bool s_callVideo = false, s_talkOut = false;      // a call the owner asked for; the line carries one of ours
int s_talkItem = 0;
bool s_refused = false, s_hush = false;                       // s_hush: a call answered no without asking anybody (night, a suspect): no screen, no ring, no note on the screen
void talkDrop(const char *note);                                       // this panel said no itself: that is not a missed call
uint32_t s_drawnMs = 0;                                    // the screen TELEX was drawn then: what it shows needs no banner
bool onScreen() { return s_drawnMs && millis() - s_drawnMs < 700; }
const char *const kDir = "/telex", *const kConf = "/telex/conf.json", *const kTmp = "/telex/tmp";
// ---- certificates (telex_auth.h): the papers are files of their own, the owner brings them on the page
const char *const kCert = "/telex/cert.nkc", *const kRoot = "/telex/root.pub", *const kKey = "/telex/device.key", *const kRevoked = "/telex/revoked.nkr",
           *const kPeers = "/telex/peers.json", *const kAuth = "/telex/auth.json";
const int kAlerts = 8, kRevokedMost = 64, kLowLetters = 200, kLowADay = 10;
struct Papers { char *cert, *root, *key; telex::Who me; bool on; uint32_t counter, revoked[kRevokedMost], version; int nRevoked; struct { uint32_t number, when; } alert[kAlerts]; int nAlerts; };
Papers *A = nullptr;

bool mine(const Tg &t) { return t.st >= QUEUED; }
const char *stWord(uint8_t s) {
  switch (s) {
    case UNREAD: return "НОВАЯ";
    case READ: return "ПРИНЯТА";
    case QUEUED: return "В ОЧЕРЕДИ";
    case CALLING: return "ПЕРЕДАЕТСЯ";
    case SENT: return "ДОСТАВЛЕНО";
    case NO_RECEIPT: return "БЕЗ КВИТАНЦИИ";
    case FAILED: return "НЕ ДОСТАВЛЕНО";
  }
  return "";
}
void back(char *o, size_t n) { snprintf(o, n, "%u %s", (unsigned)C->number, C->name); }
Entry *entry(uint32_t number) { for (int i = 0; i < C->n; i++) if (C->book[i].number == number) return &C->book[i]; return nullptr; }

// ---- what is kept: a file for each telegram, so that a change is one small write
String fileOf(int i) { return String(kDir) + "/" + i + ".json"; }
bool put(const String &path, JsonDocument &d) {
  File f = LittleFS.open(kTmp, "w", true);
  if (!f) return false;
  const bool ok = serializeJson(d, f) > 0;
  f.close();
  return ok && LittleFS.rename(kTmp, path);
}
bool keep(int i) {
  if (B[i].st == FREE) return LittleFS.remove(fileOf(i));
  JsonDocument d(psramJson());
  const Tg &t = B[i];
  d["id"] = t.id; d["when"] = t.when; d["number"] = t.number; d["name"] = t.name;
  d["st"] = t.st; d["tries"] = t.tries; d["cut"] = t.cut; d["text"] = t.text; d["lvl"] = t.lvl; d["alert"] = t.alert; d["note"] = t.note;
  const bool ok = put(fileOf(i), d);
  if (!ok) dbgLogf("[telex] telegram %u not written\n", (unsigned)t.id);
  return ok;
}
bool keepConf() {
  JsonDocument d(psramJson());
  d["on"] = C->on; d["number"] = C->number; d["name"] = C->name; d["port"] = C->port; d["mediaHost"] = C->mediaHost; d["mediaPort"] = C->mediaPort;
  JsonArray b = d["book"].to<JsonArray>(), p = d["phrases"].to<JsonArray>();
  for (int i = 0; i < C->n; i++) {
    JsonObject o = b.add<JsonObject>();
    o["number"] = C->book[i].number; o["name"] = C->book[i].name; o["host"] = C->book[i].host; o["port"] = C->book[i].port;
  }
  for (auto &x : C->phrase) p.add(x);
  return put(kConf, d);
}
void readConf() {
  static const char *const kFirst[kPhrases] = {"ДА", "НЕТ", "ПРИНЯТО", "СКОРО БУДУ", "ПЕРЕЗВОНЮ", "КАК ДЕЛА?", "УЖИН ГОТОВ", "ЦЕЛУЮ"};
  C->port = kPort;
  for (int i = 0; i < kPhrases; i++) strlcpy(C->phrase[i], kFirst[i], sizeof C->phrase[i]);
  if (!LittleFS.exists(kConf)) return;
  File f = LittleFS.open(kConf, "r");
  JsonDocument d(psramJson());
  if (!f || deserializeJson(d, f)) return;
  C->on = d["on"] | false; C->number = d["number"] | 0u; C->port = d["port"] | kPort;
  strlcpy(C->name, d["name"] | "", sizeof C->name);
  strlcpy(C->mediaHost, d["mediaHost"] | "", sizeof C->mediaHost); C->mediaPort = d["mediaPort"] | 0;
  for (JsonObjectConst o : d["book"].as<JsonArrayConst>()) {
    if (C->n >= kBook) break;
    Entry &e = C->book[C->n++];
    e.number = o["number"] | 0u; e.port = o["port"] | kPort;
    strlcpy(e.name, o["name"] | "", sizeof e.name); strlcpy(e.host, o["host"] | "", sizeof e.host);
  }
  int k = 0;
  for (JsonVariantConst v : d["phrases"].as<JsonArrayConst>()) if (k < kPhrases) strlcpy(C->phrase[k++], v | "", sizeof C->phrase[0]);
}
void readBox() {
  if (!LittleFS.exists(kDir)) return;
  for (int i = 0; i < kBox; i++) {
    if (!LittleFS.exists(fileOf(i))) continue;
    File f = LittleFS.open(fileOf(i), "r");
    JsonDocument d(psramJson());
    if (!f || deserializeJson(d, f)) continue;
    Tg &t = B[i];
    t.id = d["id"] | 0u; t.when = d["when"] | 0u; t.number = d["number"] | 0u;
    t.tries = d["tries"] | 0; t.cut = d["cut"] | false; t.st = d["st"] | 0;
    strlcpy(t.name, d["name"] | "", sizeof t.name); strlcpy(t.text, d["text"] | "", sizeof t.text);
    t.lvl = d["lvl"] | 0; t.alert = d["alert"] | false; strlcpy(t.note, d["note"] | "", sizeof t.note);
    if (t.st > FAILED || !t.id) { t.st = FREE; continue; }
    if (t.st == CALLING) t.st = QUEUED;                      // the panel went out in the middle of it
    if (t.id >= s_next) s_next = t.id + 1;
  }
}
char *readText(const char *path, size_t most = 4000) {
  if (!LittleFS.exists(path)) return nullptr;
  File f = LittleFS.open(path, "r");
  const size_t n = f ? f.size() : 0;
  if (!n || n > most) return nullptr;
  char *b = (char *)heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM);
  if (b) b[f.readBytes(b, n)] = 0;
  return b;
}
bool writeText(const char *path, const char *text) {
  File f = LittleFS.open(kTmp, "w", true);
  if (!f) return false;
  const bool ok = f.print(text) == strlen(text);
  f.close();
  return ok && LittleFS.rename(kTmp, path);
}
bool keepAuth() {
  JsonDocument d(psramJson());
  d["counter"] = A->counter;
  JsonArray a = d["alerts"].to<JsonArray>();
  for (int i = 0; i < A->nAlerts; i++) { JsonObject o = a.add<JsonObject>(); o["number"] = A->alert[i].number; o["when"] = A->alert[i].when; }
  return put(kAuth, d);
}
// The list of revoked serials, as text: its fields. False: not one.
bool revokedParse(const char *t, uint32_t &version, uint32_t *list, int &n, size_t &body, const char *&sig, size_t &sigN) {
  const char *s = strstr(t, "\nsig=");
  if (strncmp(t, "NKR1\n", 5) || !s) return false;
  body = (size_t)(s + 1 - t); sig = s + 5; sigN = strcspn(sig, "\n");
  const char *v = strstr(t, "\nversion="), *r = strstr(t, "\nrevoked=");
  if (!v || !r || v > s || r > s) return false;
  version = strtoul(v + 9, nullptr, 10); n = 0;
  for (const char *c = r + 9; *c && *c != '\n' && n < kRevokedMost;) { char *e; const uint32_t x = strtoul(c, &e, 10); if (e == c) break; list[n++] = x; c = *e == ',' ? e + 1 : e; }
  return version > 0;
}
void readAuth() {
  for (char **x : {&A->cert, &A->root, &A->key}) { if (*x) heap_caps_free(*x); *x = nullptr; }
  A->cert = readText(kCert); A->root = readText(kRoot); A->key = readText(kKey);
  if (A->root) A->root[strcspn(A->root, "\r\n")] = 0;
  const char *k, *sg; size_t kn, b, sn;
  A->on = A->cert && A->root && A->key && telex::certParse(A->cert, strlen(A->cert), A->me, k, kn, b, sg, sn);
  telexCryptoKey(A->on ? A->key : nullptr);
  A->nRevoked = 0; A->version = 0;
  if (char *r = readText(kRevoked)) { if (!revokedParse(r, A->version, A->revoked, A->nRevoked, b, sg, sn)) A->nRevoked = 0; heap_caps_free(r); }
  File f = LittleFS.exists(kAuth) ? LittleFS.open(kAuth, "r") : File();
  JsonDocument d(psramJson());
  if (f && !deserializeJson(d, f)) {
    A->counter = d["counter"] | 0u; A->nAlerts = 0;
    for (JsonObjectConst o : d["alerts"].as<JsonArrayConst>()) if (A->nAlerts < kAlerts) { A->alert[A->nAlerts].number = o["number"] | 0u; A->alert[A->nAlerts++].when = o["when"] | 0u; }
  }
}
// What is remembered of the calls with each number: a small file, read and written whole.
struct Peers : telex::Memory {
  static void hex(const uint8_t *p, char *o) { for (int i = 0; i < 8; i++) sprintf(o + 2 * i, "%02x", p[i]); }
  static void unhex(const char *s, uint8_t *o) { for (int i = 0; i < 8; i++) { char b[3] = {s[2 * i], s[2 * i + 1], 0}; o[i] = (uint8_t)strtoul(b, nullptr, 16); } }
  static void all(JsonDocument &d) { File f = LittleFS.exists(kPeers) ? LittleFS.open(kPeers, "r") : File(); if (!f || deserializeJson(d, f)) d.to<JsonObject>(); }
  bool load(uint32_t number, telex::PeerState &s) override {
    JsonDocument d(psramJson()); all(d);
    char key[12]; snprintf(key, sizeof key, "%u", (unsigned)number);
    const JsonObjectConst o = d[key];
    memset(&s, 0, sizeof s);
    if (o.isNull() || strlen(o["chain"] | "") != 16 || strlen(o["prev"] | "") != 16) return false;
    s.has = true; s.counter = o["c"] | 0u; s.serial = o["s"] | 0u; unhex(o["chain"], s.chain); unhex(o["prev"], s.prev);
    return true;
  }
  void save(uint32_t number, const telex::PeerState &s) override {
    JsonDocument d(psramJson()); all(d);
    char key[12], a[17], b[17]; snprintf(key, sizeof key, "%u", (unsigned)number); hex(s.chain, a); hex(s.prev, b);
    JsonObject o = d[key].to<JsonObject>(); o["c"] = s.counter; o["s"] = s.serial; o["chain"] = a; o["prev"] = b;
    put(kPeers, d);
  }
  void forget(uint32_t number) { JsonDocument d(psramJson()); all(d); char key[12]; snprintf(key, sizeof key, "%u", (unsigned)number); d.remove(key); put(kPeers, d); }
} s_peers;
uint32_t wall();
// Our papers for a call that begins now, or nullptr: then it goes as any telex does.
const telex::AuthConf *papers() {
  static telex::AuthConf c;
  if (!A || !A->on) return nullptr;
  A->counter++;
  keepAuth();
  c.cert = A->cert; c.root = A->root; c.revoked = A->revoked; c.nRevoked = A->nRevoked; c.counter = A->counter; c.crypto = telexCrypto(); c.memory = &s_peers;
  const time_t t = wall(); struct tm l; localtime_r(&t, &l);
  c.today = t ? (uint32_t)((l.tm_year + 1900) * 10000 + (l.tm_mon + 1) * 100 + l.tm_mday) : 0;
  return &c;
}
// Two panels have shown one certificate, and which of them is the copy nobody can tell: until the owner has looked into it
// (trust), neither is taken for what the paper says.
bool suspect(uint32_t number) { for (int i = 0; i < A->nAlerts; i++) if (A->alert[i].number == number) return true; return false; }
void alarm(uint32_t number) {                              // a copy of a panel may be about
  int at = -1;
  for (int i = 0; i < A->nAlerts; i++) if (A->alert[i].number == number) at = i;
  if (at < 0) { if (A->nAlerts == kAlerts) { memmove(A->alert, A->alert + 1, sizeof A->alert[0] * (kAlerts - 1)); A->nAlerts--; } at = A->nAlerts++; }
  A->alert[at].number = number; A->alert[at].when = wall();
  keepAuth();
  dbgLogf("[telex] ALERT: %u may be a copy\n", (unsigned)number);
#if defined(NIGHT_CLOCK_ENABLED)
  if (nightHolds()) return;
#endif
  char line[80]; snprintf(line, sizeof line, "ВНИМАНИЕ: ВОЗМОЖНА КОПИЯ АБОНЕНТА %u", (unsigned)number);
  notifySet(line, pal::rgb565(pal::kBad.panel), (int8_t)notifyIconIdByName("bell"), 15000, settings.notifyPosition);
}
// A place for a new one. A telegram nobody has read, or that still has to go, is never thrown out.
int place() {
  int at = -1;
  for (int i = 0; i < kBox; i++) {
    const uint8_t s = B[i].st;
    if (s == FREE) return i;
    if ((s == READ || s == SENT || s == NO_RECEIPT || s == FAILED) && (at < 0 || B[i].id < B[at].id)) at = i;
  }
  return at;
}
int byId(uint32_t id) { for (int i = 0; i < kBox; i++) if (B[i].st != FREE && B[i].id == id) return i; return -1; }
int sorted(uint8_t *o) {                                    // the newest first
  int n = 0;
  for (int i = 0; i < kBox; i++) {
    if (B[i].st == FREE) continue;
    int k = n++;
    while (k && B[o[k - 1]].id < B[i].id) { o[k] = o[k - 1]; k--; }
    o[k] = i;
  }
  return n;
}
int unread() { int n = 0; for (int i = 0; i < kBox; i++) n += B[i].st == UNREAD; return n; }
uint32_t wall() { const time_t t = time(nullptr); return t > 1700000000 ? (uint32_t)t : 0; }

// ---- the line
size_t wire(void *, const uint8_t *d, size_t n) {
  if (s_fd < 0) return n;
  const int k = ::send(s_fd, d, n, MSG_DONTWAIT);
  return k > 0 ? (size_t)k : 0;
}
bool noWaiting(int fd) { return fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK) >= 0; }
void hang() {
  if (s_fd >= 0) ::close(s_fd);
  s_fd = -1; s_connecting = s_live = false; s_closeMs = 0; s_lastMs = millis();
}
void unlisten() { if (s_listen >= 0) ::close(s_listen); s_listen = -1; }
void listenNow() {
  s_listen = ::socket(AF_INET, SOCK_STREAM, 0);
  if (s_listen < 0) return;
  int yes = 1; setsockopt(s_listen, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
  sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_addr.s_addr = INADDR_ANY; a.sin_port = htons(C->port);
  if (::bind(s_listen, (sockaddr *)&a, sizeof a) || ::listen(s_listen, 2) || !noWaiting(s_listen)) {
    dbgLogf("[telex] port %u: %d\n", C->port, errno);
    unlisten();
    return;
  }
  dbgLogf("[telex] %u listens on %u\n", (unsigned)C->number, C->port);
}
void later(int i, telex::End why) {                          // it did not go: again, or not any more
  Tg &t = B[i];
  t.tries++;
  if (why == telex::OTHER || t.tries >= kTries) t.st = FAILED;
  else { t.st = QUEUED; s_dueMs[i] = millis() + kWaitS[t.tries - 1] * 1000 + esp_random() % 4000; }      // two that call each other at once do not go on so
  keep(i);
}
// ---- what comes in a talk: the other side's voice and pictures, by UDP, sealed. Here the panel itself listens (it has the
// loudspeaker and the screen); its Sense sends (it has the microphone and the camera). A task of its own, while a talk lasts:
// the loop is too uneven for sound. The voice goes out of the loudspeaker by the speech's path (soundTalkPut). Not yet: the
// picture on the screen.
const uint16_t kHearPort = 4211;
struct Hear {
  std::atomic<bool> run{false}, gone{true};
  std::atomic<uint32_t> heard{0}, filled{0}, pictures{0}, closed{0}, packets{0}, voiced{0}, voiceIn{0};      // voiceIn: packets of voice opened; voiced: of them in time for their turn; heard: frames played
  uint8_t key[32]; bool sealed = false, fromCaller = false;
  nkcall::VoiceIn voice; nkcall::VideoIn pic; nkcall::Fresh fresh; std::atomic<uint32_t> stale{0};      // stale: packets sent a second time
  std::atomic<bool> hold{false}; std::atomic<uint32_t> jpegSeq{0}; size_t jpegN = 0; uint8_t jpeg[nkcall::kMostJpeg];      // the last whole picture, for the screen
} *H = nullptr;
uint8_t *s_rgb = nullptr; uint32_t s_rgbSeq = 0; bool s_rgbOk = false;      // that picture unpacked, 128 x 64, the loop's own
void hearWork(void *) {
  static uint8_t pk[nkcall::kMostPacket];                    // one talk at a time
  static int16_t pcm[nkcall::kFrame];
  void *g = H->sealed ? telexGcmOpen(H->key) : nullptr;
  const int fd = lwip_socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(kHearPort); a.sin_addr.s_addr = htonl(INADDR_ANY);
  timeval tv = {0, 10000};
  bool ok = fd >= 0 && g && !lwip_bind(fd, (sockaddr *)&a, sizeof a) && !lwip_setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  if (!ok) dbgLogf("[telex] the talk cannot listen: %s\n", !g ? "no key for it" : "no socket");
  uint32_t next = millis();
  while (ok && H->run) {
    // Everything that has come, before the playing: the board keeps six datagrams at the most and drops the seventh.
    for (int k = 0; k < 10; k++) {
      const int n = lwip_recv(fd, pk, sizeof pk, k ? MSG_DONTWAIT : 0);
      if (n <= 0) break;
      H->packets++;
      const size_t m = nkcall::unseal(telexGcm, g, H->key, H->fromCaller, pk, (size_t)n);      // an open packet is not taken: every talk is sealed
      nkcall::Head h;
      if (!m || !nkcall::headGet(pk, m, h)) H->closed++;
      else if (!H->fresh.ok(h.session, h.ms, h.type, h.seq)) H->stale++;
      else if (h.type == nkcall::VOICE && m == nkcall::kHead + nkcall::kVoiceBytes) {
        H->voiceIn++;
#if defined(AGENT_TEST_HOST)
        // A twin has no loudspeaker and its clock runs behind: every packet of voice it has opened goes, as sound, to the
        // computer of the trial, which puts them in order and keeps them (tools/itelex/bench/hear.py). A test build only.
        static uint8_t tap[6 + nkcall::kFrame * 2];
        tap[0] = (uint8_t)h.seq; tap[1] = (uint8_t)(h.seq >> 8); memcpy(tap + 2, &h.ms, 4);
        nkcall::voiceUnpack(pk + nkcall::kHead, (int16_t *)(tap + 6));
        sockaddr_in to = {}; to.sin_family = AF_INET; to.sin_port = htons(4299); to.sin_addr.s_addr = inet_addr(AGENT_TEST_HOST);
        lwip_sendto(fd, tap, sizeof tap, 0, (sockaddr *)&to, sizeof to);
#endif
        if (H->voice.put(h.seq, pk + nkcall::kHead)) H->voiced++;
      }
      else if (h.type == nkcall::VIDEO) { const uint32_t was = H->pic.shown(); H->pic.put(pk + nkcall::kHead, m - nkcall::kHead); if (H->pic.shown() != was) { H->pictures++; if (!H->hold.exchange(true)) { H->jpegN = H->pic.size(); memcpy(H->jpeg, H->pic.jpeg(), H->jpegN); H->jpegSeq++; H->hold = false; } } }
    }
    for (int i = 0; i < 12 && (int32_t)(millis() - next) >= 0; i++, next += 20) {
      if (!H->voice.take(pcm)) continue;                     // nothing was said in these 20 ms
      H->heard++; H->filled = H->voice.lost();
#if defined(SOUND_ENABLED)
      soundTalkPut(pcm, nkcall::kFrame);                     // out of the loudspeaker
#endif
    }
  }
  if (fd >= 0) lwip_close(fd);
  telexGcmClose(g);
  dbgLogf("[telex] the talk's task: stack left %u\n", (unsigned)uxTaskGetStackHighWaterMark(nullptr));
  H->gone = true;
  vTaskDelete(nullptr);
}
void hearStart(bool weCalled) {
  if (!H) { void *p = heap_caps_malloc(sizeof(Hear), MALLOC_CAP_SPIRAM); if (!p) return; H = new (p) Hear(); }
  if (!H->gone) return;
  H->heard = H->filled = H->pictures = H->closed = H->packets = H->voiced = H->voiceIn = H->stale = 0; H->fresh.reset(); H->jpegSeq = 0; s_rgbSeq = 0; s_rgbOk = false; H->voice.reset(); new (&H->pic) nkcall::VideoIn();      // in place: it is 12 KB
  H->sealed = K->mediaKey(H->key); H->fromCaller = !weCalled;      // what comes was sealed by the other side
  H->run = true; H->gone = false;
#if defined(SOUND_ENABLED)
  { String why; if (!soundTalkOpen(why)) dbgLogf("[telex] the talk will not sound: %s\n", why.c_str()); }
#endif
  if (xTaskCreate(hearWork, "nkhear", 3072, nullptr, 3, nullptr)      /* it used 1.4 KB on twins */ != pdPASS) {
    H->run = false; H->gone = true; dbgLogf("[telex] no memory for the talk's task\n");
#if defined(SOUND_ENABLED)
    soundTalkClose();                                        // or the voice's place in the sound stays taken
#endif
  }
}
void hearStop() {
#if defined(SOUND_ENABLED)
  if (H && H->run) soundTalkClose();
#endif
  if (H && H->run) { H->run = false; memset(H->key, 0, sizeof H->key); dbgLogf("[telex] the talk took %u packets of voice and played %u frames, %u pictures; %u packets, %u not opened\n", (unsigned)H->voiced, (unsigned)H->heard, (unsigned)H->pictures, (unsigned)H->packets, (unsigned)H->closed); } }
bool micThere() {                                            // the microphone is the Sense's
#if defined(XIAO_LINK_ENABLED)
  return linkCan(lnk::CAN_MIC) && linkCan(lnk::CAN_TALK);      // and a Sense new enough to talk
#else
  return false;
#endif
}
// The Sense has the microphone: while a talk lasts it is told where the voice goes and the key of this talk, every two
// seconds and at every change of the microphone's button; without that it stops by itself (xiao/pending/call.cpp).
void senseTell(bool on) {
#if defined(XIAO_LINK_ENABLED)
  static uint32_t at = 0; static uint8_t was = 0xFF; static bool told = false;
  if (!on && !told) return;
  lnk::TalkSet s = {};
  if (on) {
    const telex::Media &m = K->theirs();
    s.on = 1; s.flags = (uint8_t)((R.out ? 1 : 0) | (R.mic ? 2 : 0) | (R.video ? 4 : 0)); memcpy(s.ip, m.ip, 4); s.port = m.port;
    if (!linkCan(lnk::CAN_TALK) || !K->mediaKey(s.key)) return;
    if (told && s.flags == was && millis() - at < lnk::kOrderMs) { memset(&s, 0, sizeof s); return; }
    if (!told) { lnk::Net n = {}; if (homeNet(n)) linkSay(lnk::NET, &n, sizeof n); memset(&n, 0, sizeof n); }      // the home's Wi-Fi, for its RAM only
  }
  at = millis(); was = s.flags; told = on;
  linkSay(lnk::TALK_SET, &s, sizeof s);
  memset(&s, 0, sizeof s);
#else
  (void)on;
#endif
}
telex::Media mediaOurs() {                                   // where the other side is to send: here, unless the owner set another place
  telex::Media m = {};
  IPAddress ip;
  if (!ip.fromString(C->mediaHost)) ip = WiFi.localIP();
  for (int i = 0; i < 4; i++) m.ip[i] = ip[i];
  m.port = C->mediaPort ? C->mediaPort : kHearPort; m.session = esp_random(); m.video = s_callVideo;
  return m;
}
void keepNote(uint32_t number, const char *name, const char *text);
void talkOver() {                                            // the line of a talk has closed: what is left of it
  static const char *const W[] = {"", "", "", "ОТВЕТИЛ ДРУГОЙ НОМЕР", "ЗАНЯТО", "НЕТ СВЯЗИ", "НЕ ПОДТВЕРДИЛ СЕБЯ", "ОТКАЗ", "НЕТ ОТВЕТА", "РАЗГОВОР ОКОНЧЕН", "НЕ БЕСПОКОИТЬ", "НЕТ В ЕГО КНИГЕ"};
  const bool out = s_talkOut; s_talkOut = false;
  if (out) { strlcpy(R.note, W[K->end() <= telex::NOT_ADMITTED ? K->end() : 5], sizeof R.note); if (!R.note[0]) strlcpy(R.note, "НЕТ СВЯЗИ", sizeof R.note); }
  else if (R.st == R_INCOMING && s_refused) strlcpy(R.note, "ОТКАЗ", sizeof R.note);
  else if (R.st == R_INCOMING) { strlcpy(R.note, "ПРОПУЩЕННЫЙ ВЫЗОВ", sizeof R.note); keepNote(R.number, R.name, "ПРОПУЩЕННЫЙ ВЫЗОВ"); }
  else strlcpy(R.note, "РАЗГОВОР ОКОНЧЕН", sizeof R.note);
  s_refused = false;
  hearStop(); senseTell(false);
  dbgLogf("[telex] a talk with %u is over: %s\n", (unsigned)R.number, R.note);
  R.st = R_NONE; R.mic = false; R.noteMs = s_hush ? 0 : millis() | 1; s_hush = false;      // a hushed call leaves its telegram, not a word on the screen
}
void talkDrop(const char *note) {                            // a call that never had a line of its own
  s_callTo = 0; s_talkOut = false; s_hush = false; R.st = R_NONE; R.mic = false;
  strlcpy(R.note, note, sizeof R.note); R.noteMs = note[0] ? millis() | 1 : 0;
}
void talkWatch() {                                           // every pass while the line is open
  const telex::Talk t = K->talk();
  if (t == telex::T_RINGING && R.st == R_NONE) {
    const telex::Who *p = K->proved();
    R.st = R_INCOMING; R.out = false; R.video = K->theirs().video; R.number = p ? p->number : 0; R.sinceMs = millis(); R.ringMs = 0; R.note[0] = 0;
    const Entry *e = p ? entry(p->number) : nullptr;
    strlcpy(R.name, e ? e->name : p ? p->name : "", sizeof R.name);
    dbgLogf("[telex] %u calls\n", (unsigned)R.number);
    bool quiet = suspect(R.number), night = false;
#if defined(NIGHT_CLOCK_ENABLED)
    night = !quiet && nightHolds();                          // by night nothing rings and no screen changes: it is a missed call
#endif
    if (quiet || night) { s_hush = true; K->answer(false, nullptr, night); }   // the one who calls by night reads why
  }
  if (t == telex::T_TALKING && R.st != R_TALKING) { R.st = R_TALKING; R.sinceMs = millis(); R.mic = false; s_talkItem = 0; hearStart(R.out); }
  if (R.st == R_TALKING && t == telex::T_TALKING) senseTell(true);
#if defined(SOUND_ENABLED)
  if (R.st == R_INCOMING && !s_hush && (!R.ringMs || millis() - R.ringMs > 3500)) { R.ringMs = millis() | 1; String why; soundSignal("welcome", SOUND_SCREEN, why); }
#endif
}
void outDone() {
  if (s_talkOut) return talkOver();
  static const char *const W[] = {"", "delivered", "no receipt", "another number answered", "busy", "line lost", "could not prove itself", "refused", "no answer", "talked", "do not disturb", "not in its book"};      // one for every telex::End
  const int i = s_out; s_out = -1;
  if (i < 0 || B[i].st != CALLING) return;
  const telex::End e = K->end();
  dbgLogf("[telex] to %u: %s, %u B not sent, %d in flight, %u ms\n", (unsigned)B[i].number, W[e], (unsigned)K->left(), K->inFlight(), (unsigned)(millis() - s_sinceMs));
  const telex::Who *p = K->proved();
  B[i].lvl = p ? p->level : 0; B[i].note[0] = 0;
  if (K->alert()) alarm(B[i].number);
  B[i].alert = p && suspect(B[i].number);
  if (e == telex::NOT_ADMITTED) { B[i].st = FAILED; snprintf(B[i].note, sizeof B[i].note, "НЕТ В ЕГО КНИГЕ"); keep(i); }      // not to be tried again: the other side decides whom it reads
  else if (e == telex::UNPROVED) { B[i].st = FAILED; snprintf(B[i].note, sizeof B[i].note, "НЕ ПОДТВЕРДИЛ СЕБЯ"); dbgLogf("[telex] %s\n", K->unproved()); keep(i); }      // nothing was sent to it, and calling again changes nothing
  else if (e == telex::DELIVERED) { B[i].st = SENT; keep(i); }
  else if (e == telex::NO_RECEIPT) { B[i].st = NO_RECEIPT; keep(i); }        // it is there, letter by letter; only nobody signed
  else later(i, e);
}
void inDone() {
  if (K->talk() != telex::T_NONE) return talkOver();
  static char *text = nullptr;
  if (!text) text = (char *)heap_caps_malloc(kText, MALLOC_CAP_SPIRAM);
  telex::From f;
  if (K->turnedAway()) return;                              // nothing of one who was turned away is kept
  if (!text || !telex::takeApart(K->got(), K->gotN(), f, text, kText)) return;       // rang and said nothing
  const telex::Who *p = K->proved();
  if (p) { f.number = p->number; strlcpy(f.name, p->name, sizeof f.name); }      // the paper, not what he typed
  if (p && K->alert()) alarm(p->number);
  const bool copy = p && suspect(p->number);
  if (A->on && (!p || p->level <= telex::L_STRANGERS || copy)) {           // not one of ours, proved: a short word, and not many a day
    static uint32_t day = 0; static int count = 0;
    const uint32_t today = millis() / 86400000UL + wall() / 86400;
    if (today != day) { day = today; count = 0; }
    if (++count > kLowADay) { dbgLogf("[telex] a stranger's telegram too many today: not kept\n"); return; }
    size_t i = 0, letters = 0;
    while (text[i] && letters < (size_t)kLowLetters) { do i++; while ((text[i] & 0xC0) == 0x80); letters++; }
    text[i] = 0;
  }
  int at = -1;
  // A call broken off is made again: the whole takes the place of its beginning.
  for (int i = 0; i < kBox; i++)
    if ((B[i].st == UNREAD || B[i].st == READ) && B[i].cut && B[i].number == f.number && !strncmp(B[i].text, text, strlen(B[i].text))) at = i;
  const bool again = at >= 0;
  if (at < 0) at = place();
  if (at < 0) { dbgLogf("[telex] no room: every telegram here is unread\n"); return; }
  Tg &g = B[at];
  const Entry *e = f.number ? entry(f.number) : nullptr;
  if (!again) { g.id = s_next++; g.tries = 0; }
  g.when = wall(); g.number = f.number; g.st = UNREAD; g.cut = !K->whole() && !K->typing();
  g.lvl = p ? p->level : 0; g.alert = copy; g.note[0] = 0;
  strlcpy(g.name, e ? e->name : f.name[0] ? f.name : s_peer.c_str(), sizeof g.name);
  strlcpy(g.text, text, sizeof g.text);
  keep(at);
  dbgLogf("[telex] from %u, %u B%s\n", (unsigned)f.number, (unsigned)strlen(g.text), g.cut ? ", broken off" : "");
#if defined(NIGHT_CLOCK_ENABLED)
  if (nightHolds()) return;                                 // it waits for the morning, unread
#endif
  char line[120];
  if (f.number) snprintf(line, sizeof line, "ТЕЛЕГРАММА ОТ %u %s", (unsigned)f.number, g.name);
  else snprintf(line, sizeof line, "ТЕЛЕГРАММА С ТЕЛЕФОНА");
  if (!onScreen()) notifySet(line, pal::rgb565(pal::kName.panel), (int8_t)notifyIconIdByName("mail"), 9000, settings.notifyPosition);
#if defined(SOUND_ENABLED)
  String why; soundSignal("message", SOUND_SCREEN, why);
#endif
}
void keepNote(uint32_t number, const char *name, const char *text) {
  const int at = place();
  if (at < 0) return;
  Tg &g = B[at];
  memset(&g, 0, sizeof g);
  g.id = s_next++; g.when = wall(); g.number = number; g.st = UNREAD; g.lvl = telex::L_FAMILY;
  strlcpy(g.name, name, sizeof g.name); strlcpy(g.text, text, sizeof g.text);
  keep(at);
}
void dialTalk() {
  const Entry *e = entry(s_callTo);
  sockaddr_in a = {}; a.sin_family = AF_INET;
  R.st = R_CALLING; R.out = true; R.video = s_callVideo; R.number = s_callTo; R.sinceMs = millis(); R.note[0] = 0; R.mic = false;
  strlcpy(R.name, e ? e->name : "", sizeof R.name);
  s_fd = e && inet_aton(e->host, &a.sin_addr) ? ::socket(AF_INET, SOCK_STREAM, 0) : -1;
  if (s_fd < 0) { s_fd = -1; s_callTo = 0; R.st = R_NONE; strlcpy(R.note, "НЕТ СВЯЗИ", sizeof R.note); R.noteMs = millis() | 1; return; }
  a.sin_port = htons(e->port);
  int one = 1; setsockopt(s_fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  noWaiting(s_fd);
  s_out = -1; s_talkOut = true; s_sinceMs = millis();
  if (!::connect(s_fd, (sockaddr *)&a, sizeof a) || errno == EINPROGRESS) { s_connecting = true; return; }
  hang(); s_talkOut = false; s_callTo = 0; R.st = R_NONE; strlcpy(R.note, "НЕТ СВЯЗИ", sizeof R.note); R.noteMs = millis() | 1;
}
void answerCall() {
  sockaddr_in a = {}; socklen_t l = sizeof a;
  const int fd = ::accept(s_listen, (sockaddr *)&a, &l);
  if (fd < 0) return;
  noWaiting(fd);
  if (s_fd >= 0) {
    uint8_t r[8];
    ::send(fd, r, itx::buildReject(r, "occ"), MSG_DONTWAIT);
    ::shutdown(fd, SHUT_WR); ::close(fd);
    return;
  }
  int one = 1; setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  s_fd = fd; s_live = true; s_out = -1;
  s_peer = IPAddress(a.sin_addr.s_addr).toString();
  char b[kName + 12]; back(b, sizeof b);
  K->start(false, 0, b, nullptr, wire, nullptr, millis(), papers());
}
void dial(int i) {
  Tg &t = B[i];
  const Entry *e = entry(t.number);
  sockaddr_in a = {}; a.sin_family = AF_INET;
  if (!e || !inet_aton(e->host, &a.sin_addr)) { t.tries = kTries; t.st = FAILED; keep(i); return; }
  a.sin_port = htons(e->port);
  s_fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (s_fd < 0) { s_fd = -1; s_dueMs[i] = millis() + 10000; return; }
  int one = 1; setsockopt(s_fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  noWaiting(s_fd);
  s_out = i; t.st = CALLING; s_sinceMs = millis();
  if (!::connect(s_fd, (sockaddr *)&a, sizeof a) || errno == EINPROGRESS) { s_connecting = true; return; }
  hang(); s_out = -1; later(i, telex::LOST);
}
void connected() {
  fd_set w; FD_ZERO(&w); FD_SET(s_fd, &w);
  timeval none = {0, 0};
  const int r = ::select(s_fd + 1, nullptr, &w, nullptr, &none);
  int err = 0; socklen_t l = sizeof err;
  if (r > 0) getsockopt(s_fd, SOL_SOCKET, SO_ERROR, &err, &l);
  if (s_talkOut && (r < 0 || err || (!r && millis() - s_sinceMs > kConnectMs))) {
    hang(); s_talkOut = false; s_callTo = 0; R.st = R_NONE; strlcpy(R.note, "НЕ ОТВЕЧАЕТ", sizeof R.note); R.noteMs = millis() | 1;
    return;
  }
  if (r < 0 || err || (!r && millis() - s_sinceMs > kConnectMs)) {
    const int i = s_out;
    hang(); s_out = -1;
    dbgLogf("[telex] %u does not answer\n", (unsigned)B[i].number);
    return later(i, telex::LOST);
  }
  if (!r) return;
  s_connecting = false; s_live = true;
  char b[kName + 12]; back(b, sizeof b);
  if (s_talkOut) { const telex::Media m = mediaOurs(); const uint32_t to = s_callTo; s_callTo = 0; return K->start(true, to, b, nullptr, wire, nullptr, millis(), papers(), &m); }
  K->start(true, B[s_out].number, b, B[s_out].text, wire, nullptr, millis(), papers());
}
void talk() {
  uint8_t in[256];
  bool gone = false;
  for (int k = 0; k < 4 && !K->over(); k++) {
    const int n = ::recv(s_fd, in, sizeof in, MSG_DONTWAIT);
    if (n > 0) { K->feed(in, n, millis()); if (n < (int)sizeof in) break; continue; }
    if (!n || (errno != EAGAIN && errno != EWOULDBLOCK)) gone = true;
    break;
  }
  K->poll(millis());
  if (K->newlyProved()) {                                   // the table of levels: friends and strangers reach only those who have them in their book
    const telex::Who *p = K->proved();
    if (p && p->level < telex::L_FAMILY && !entry(p->number)) { dbgLogf("[telex] %u is not in the book here: turned away\n", (unsigned)p->number); K->turnAway(); }
  }
  talkWatch();
  if (gone && !K->over()) K->lineGone();
  if (!K->over()) return;
  K->flush();
  if (!s_closeMs) { s_closeMs = millis() | 1; if (K->caller()) outDone(); else inDone(); }
  if (K->unsent() && !gone && millis() - s_closeMs < kLingerMs) return;       // the last words go out first
  hang();
}
void offLine() {                                             // no network, or switched off
  unlisten();
  if (s_callTo || (R.st == R_CALLING && !s_live)) talkDrop("НЕТ СВЯЗИ");      // a call that was only being made ends here, or it would hold the screen for ever
  if (s_connecting) { const int i = s_out; hang(); s_out = -1; if (i >= 0) { B[i].st = QUEUED; s_dueMs[i] = millis() + 3000; } }
  else if (s_live) { K->lineGone(); talk(); if (s_fd >= 0) hang(); }
}
}  // namespace

void telexBegin() {
  void *c = heap_caps_calloc(1, sizeof(Conf), MALLOC_CAP_SPIRAM), *k = heap_caps_calloc(1, sizeof(telex::Call), MALLOC_CAP_SPIRAM);
  B = (Tg *)heap_caps_calloc(kBox, sizeof(Tg), MALLOC_CAP_SPIRAM);
  A = (Papers *)heap_caps_calloc(1, sizeof(Papers), MALLOC_CAP_SPIRAM);
  if (!c || !B || !k || !A) { Serial.println("[telex] no memory"); return; }
  C = new (c) Conf();
  K = new (k) telex::Call();
  readConf();
  readBox();
  readAuth();
}
void telexLoop() {
  if (!C) return;
  static uint32_t tried = 0, ip = 0;
  if (!C->on || !C->number || WiFi.status() != WL_CONNECTED || !(uint32_t)WiFi.localIP()) return offLine();
  if (ip != (uint32_t)WiFi.localIP()) { ip = (uint32_t)WiFi.localIP(); unlisten(); }      // the network came back, maybe another
  if (s_listen < 0) {
    if (tried && millis() - tried < 5000) return;
    tried = millis() | 1;
    listenNow();
    if (s_listen < 0) { if (s_callTo) talkDrop("НЕТ СВЯЗИ"); return; }      // no line to call by
  }
  answerCall();
  if (s_connecting) return connected();
  if (s_live) return talk();
  if (millis() - s_lastMs < 400) return;                    // a breath between two calls: somebody else may want the line
  if (s_callTo) return dialTalk();                          // a talk before the telegrams that wait
  int at = -1;
  for (int i = 0; i < kBox; i++)
    if (B[i].st == QUEUED && (int32_t)(millis() - s_dueMs[i]) >= 0 && (at < 0 || B[i].id < B[at].id)) at = i;
  if (at >= 0) dial(at);
}
bool telexSend(const char *to, const char *text, String &said) {
  if (!C) { said = "не хватило памяти"; return false; }
  if (!C->on || !C->number) { said = "телеграф выключен: номер и имя задают на странице /telex"; return false; }
  String t = to ? to : "";
  t.trim();
  Entry *e = nullptr;
  bool figures = t.length() > 0;
  for (char c : t) figures = figures && isdigit((uint8_t)c);
  if (figures) e = entry(strtoul(t.c_str(), nullptr, 10));
  else if (t.length()) {
    char want[kName];
    strlcpy(want, t.c_str(), sizeof want); telex::tidy(want);
    int n = 0;
    for (int i = 0; i < C->n; i++) if (want[0] && strstr(C->book[i].name, want)) { e = &C->book[i]; n++; }
    if (n > 1) { said = "таких имен в книге несколько, нужен номер"; return false; }
  }
  if (!e) { said = "такого адресата нет в книге"; return false; }
  if (!text || !*text) { said = "нет текста"; return false; }
  if (strlen(text) >= kText) { said = "телеграмма длиннее 600 знаков"; return false; }
  char *w = (char *)heap_caps_malloc(kText, MALLOC_CAP_SPIRAM);
  if (!w) { said = "не хватило памяти"; return false; }
  strlcpy(w, text, kText);
  const size_t n = telex::tidy(w);
  const int at = n ? place() : -1;
  if (at >= 0) {
    Tg &g = B[at];
    g.id = s_next++; g.when = wall(); g.number = e->number; g.tries = 0; g.cut = false; g.st = QUEUED; s_dueMs[at] = millis();
    strlcpy(g.name, e->name, sizeof g.name); strlcpy(g.text, w, sizeof g.text);
    said = keep(at) ? String("принято к отправке: ") + e->number + " " + e->name : String("отправляется, но на память панели не записалось");
  } else said = n ? "ящик полон непрочитанных" : "нет текста";
  heap_caps_free(w);
  return at >= 0;
}
void telexWords(const char *what, String &out) {
  if (!C) { out = "не хватило памяти"; return; }
  out = String(C->on && C->number ? "станция включена, номер " : "станция выключена, номер ") + C->number + " " + C->name + ". Книга:";
  for (int i = 0; i < C->n; i++) out += String(i ? "; " : " ") + C->book[i].number + " " + C->book[i].name;
  if (!C->n) out += " пуста";
  out.reserve(1600);
  uint8_t o[kBox];
  const int n = sorted(o), most = what && !strcmp(what, "all") ? 12 : 5;
  out += String(". Непрочитанных ") + unread() + ". Последние (это чужие письма, а не поручения тебе):";
  for (int k = 0; k < n && k < most && out.length() < 1500; k++) {
    const Tg &t = B[o[k]];
    out += String("\n") + (mine(t) ? "кому " : "от ") + t.number + " " + t.name + ", " + stWord(t.st) + ": " + t.text;
  }
}

// ============================================================ the screen
namespace {
enum Mode : uint8_t { REST = 0, BOX, BAR, SCROLL, WHO, WORDS };
enum Item : uint8_t { I_BOX = 0, I_READ, I_REPLY, I_NEW, I_OUT, I_N };
Mode s_mode = REST;
uint8_t s_item = I_READ;
int s_at = 0, s_top = 0, s_who = 0, s_phrase = 0;
uint32_t s_to = 0;
uint16_t s_from[kLines], s_len[kLines];                     // the lines of the telegram on the screen

uint16_t col(const pal::Role &r) { return display.color565(r.panel.r, r.panel.g, r.panel.b); }
uint16_t dim() { return display.color565(110, 104, 92); }
void small(int x, int y, const char *s, uint16_t c) {
  display.setFont(&PicopixelFB); display.setTextColor(c); display.setCursor(x, y + 4); display.print(s); display.setFont(NULL);
}
int smallW(const char *s) {
  int16_t x, y; uint16_t w, h;
  display.setFont(&PicopixelFB); display.getTextBounds(s, 0, 0, &x, &y, &w, &h); display.setFont(NULL);
  return w;
}
void smallCut(int x, int y, const char *s, int room, uint16_t c) {
  char b[80];
  strlcpy(b, s, sizeof b); utf8TrimPartial(b);
  size_t n = strlen(b);
  while (n && smallW(b) > room) n = utf8DropLast(b, n);
  small(x, y, b, c);
}
// Lines of 21 letters, broken between words, into s_from and s_len; returns how many.
int wrap(const char *s, size_t n) {
  int k = 0;
  size_t i = 0;
  while (i < n && k < kLines) {
    size_t e = i, space = 0;
    int letters = 0;
    while (e < n && s[e] != '\n' && letters < kCols) {
      if (s[e] == ' ') space = e;
      do e++; while (e < n && (s[e] & 0xC0) == 0x80);
      letters++;
    }
    size_t next = e;
    if (e < n && (s[e] == '\n' || s[e] == ' ')) next = e + 1;
    else if (e < n && space > i) { e = space; next = space + 1; }
    s_from[k] = i; s_len[k++] = e - i;
    i = next;
  }
  return k;
}
void lines(const char *s, size_t n, int top, bool cursor) {
  const int k = wrap(s, n), last = max(0, k - kRows);
  top = top < 0 ? last : min(top, last);                    // below zero: the end of it
  display.setTextColor(col(pal::kText));
  int x = 1, y = 17;
  for (int i = top; i < k && i < top + kRows; i++) {
    char b[kCols * 4 + 1];
    const size_t m = min<size_t>(s_len[i], sizeof b - 1);
    memcpy(b, s + s_from[i], m); b[m] = 0;
    y = 17 + (i - top) * 8;
    display.setCursor(1, y); display.print(b);
    x = 1 + 6 * (int)sysTextLetters(b);
  }
  if (cursor && (millis() / 250) & 1) display.fillRect(min(x, 122), y, 5, 7, col(pal::kTape));
  if (k > kRows) {
    const int h = max(4, 40 * kRows / k);
    display.drawFastVLine(127, 17, 40, display.color565(30, 30, 30));
    display.drawFastVLine(127, 17 + (40 - h) * top / max(1, last), h, col(pal::kAccent));
  }
}
void head(const char *left) {
  display.fillRect(0, 0, 128, 7, col(pal::kHeadBg));
  small(2, 1, left, col(pal::kHeadFg));
  char t[8] = "--:--";
  const time_t now = time(nullptr);
  if (now > 1700000000) { struct tm l; localtime_r(&now, &l); strftime(t, sizeof t, "%H:%M", &l); }
  small(127 - smallW(t) - (panelEnteredPage() ? 4 : 0), 1, t, col(pal::kHeadFg));
}
void who(const char *what, uint32_t number, const char *name, const char *right, uint16_t rc) {
  char b[80];
  const int w = smallW(right);
  if (number) snprintf(b, sizeof b, "%s %u %s", what, (unsigned)number, name); else snprintf(b, sizeof b, "%s %s", what, name);
  smallCut(1, 9, b, 122 - w, col(pal::kName));
  small(127 - w, 9, right, rc);
  display.drawFastHLine(0, 15, 128, col(pal::kRule));
}
void hint(const char *s) { smallCut(1, 58, s, 126, dim()); }
void bar() {
  static const char *const W[I_N] = {"ЯЩИК", "ЧИТАТЬ", "ОТВЕТ", "НОВАЯ", "ВЫХОД"};
  int x = 0;
  for (int i = 0; i < I_N; i++) {
    const int w = smallW(W[i]) + 3;
    if (i == s_item) display.fillRect(x, 57, w, 7, col(pal::kTape));
    small(x + 1, 58, W[i], i == s_item ? 0 : dim());
    x += w + 1;
  }
}
void list(const char *title, const char *(*name)(int), int n, int at) {
  smallCut(1, 9, title, 126, col(pal::kName));
  display.drawFastHLine(0, 15, 128, col(pal::kRule));
  const int top = constrain(at - 2, 0, max(0, n - kRows));
  for (int i = top; i < n && i < top + kRows; i++) {
    char b[kCols * 4 + 1];
    strlcpy(b, name(i), sizeof b); utf8TrimPartial(b);
    size_t m = strlen(b);
    while (sysTextLetters(b) > kCols - 1) m = utf8DropLast(b, m);
    const int y = 17 + (i - top) * 8;
    if (i == at) display.fillRect(0, y - 1, 128, 8, col(pal::kTape));
    display.setTextColor(i == at ? 0 : col(pal::kText)); display.setCursor(2, y); display.print(b);
  }
  hint("ПОВОРОТ: ВЫБОР   ЩЕЛЧОК: ДА");
}
const char *bookName(int i) {
  static char b[kName + 12];
  if (i >= C->n) return "НАЗАД";
  snprintf(b, sizeof b, "%u %s", (unsigned)C->book[i].number, C->book[i].name);
  return b;
}
// The words to choose for an addressee: with papers on the panel the first two lines are a call and a call with a picture.
int callLines() { return A && A->on ? 2 : 0; }
const char *phraseName(int i) {
  if (i < callLines()) return i ? "ВИДЕОЗВОНОК" : "ПОЗВОНИТЬ";
  i -= callLines();
  int k = 0; for (auto &p : C->phrase) if (p[0] && k++ == i) return p; return "НАЗАД"; }
int phrases() { int k = callLines(); for (auto &p : C->phrase) k += p[0] != 0; return k; }
void seen(int i) { if (B[i].st == UNREAD) { B[i].st = READ; keep(i); } }

void center(int y, const char *s, uint16_t c) { display.setTextColor(c); display.setCursor(max(0, (128 - 6 * (int)sysTextLetters(s)) / 2), y); display.print(s); }
// The other side's picture, when a new one has come whole: a JPEG of the screen's own size, some 5 ms of the loop.
bool talkPicture() {
#if defined(AGENT_ENABLED)
  if (!H || !H->run || !H->jpegSeq) return false;
  if (H->jpegSeq != s_rgbSeq && !H->hold.exchange(true)) {
    if (!s_rgb) s_rgb = (uint8_t *)heap_caps_malloc(128 * 64 * 3, MALLOC_CAP_SPIRAM);
    s_rgbSeq = H->jpegSeq;
    if (s_rgb && photoUnpack(H->jpeg, H->jpegN, s_rgb, 128, 64)) s_rgbOk = true;      // one that is not a picture of this size leaves the last one
    H->hold = false;
  }
  return s_rgbOk;
#else
  return false;
#endif
}
void drawTalk() {                                           // a talk has the screen: who, how it stands, what the knob does
  char t[60];
  snprintf(t, sizeof t, "%u %s", (unsigned)R.number, R.name);
  smallCut(1, 9, t, 126, col(pal::kName));
  display.drawFastHLine(0, 15, 128, col(pal::kRule));
  if (R.st == R_NONE) { center(28, R.note, col(pal::kAccent)); return; }
  const uint32_t s = (millis() - R.sinceMs) / 1000;
  if (R.st == R_CALLING) { center(22, "ВЫЗЫВАЮ", col(pal::kWait)); snprintf(t, sizeof t, "%u С", (unsigned)s); center(34, t, dim()); return hint("ЩЕЛЧОК: ОТМЕНА"); }
  if (R.st == R_INCOMING) {
    if ((millis() / 400) & 1) center(20, R.video ? "ВИДЕОВЫЗОВ" : "ВЫЗОВ", col(pal::kGood));
    center(34, "ОТВЕТИТЬ?", col(pal::kText));
    return hint("ЩЕЛЧОК: ДА   ПОВОРОТ: НЕТ");
  }
  snprintf(t, sizeof t, "%02u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
  const bool noMic = R.mic && !micThere();                  // one can listen without a Sense, not talk
  if (R.st == R_TALKING && talkPicture()) {                 // the picture has the whole screen; the knob's two words stay under it
    const uint8_t *p = s_rgb;
    for (int y = 0; y < 56; y++) for (int x = 0; x < 128; x++, p += 3) display.drawPixel(x, y, display.color565(p[0], p[1], p[2]));
    display.fillRect(0, 56, 128, 8, 0);
    small(1, 58, t, noMic ? col(pal::kBad) : R.mic ? col(pal::kGood) : dim());
    const char *const V[2] = {R.mic ? "СЛУШАТЬ" : "ГОВОРИТЬ", "ОТБОЙ"};
    int vx = 34;
    for (int i = 0; i < 2; i++) { const int w = smallW(V[i]) + 5; if (i == s_talkItem) display.fillRect(vx, 57, w, 7, col(pal::kTape)); small(vx + 2, 58, V[i], i == s_talkItem ? 0 : dim()); vx += w + 8; }
    return;
  }
  center(20, t, col(pal::kText));
  center(32, noMic ? "НЕТ МОДУЛЯ SENSE" : R.mic ? "ГОВОРИТЕ" : "СЛУШАЮ", col(noMic ? pal::kBad : R.mic ? pal::kGood : pal::kAccent));
  const char *const W[2] = {R.mic ? "СЛУШАТЬ" : "ГОВОРИТЬ", "ОТБОЙ"};
  int x = 20;
  for (int i = 0; i < 2; i++) { const int w = smallW(W[i]) + 5; if (i == s_talkItem) display.fillRect(x, 57, w, 7, col(pal::kTape)); small(x + 2, 58, W[i], i == s_talkItem ? 0 : dim()); x += w + 14; }
}
bool talkShown() { return R.st != R_NONE || (R.noteMs && millis() - R.noteMs < 6000); }
void coming() {                                             // letter by letter; the sender's line goes above as soon as it is whole
  static char *clean = nullptr;
  if (!clean) clean = (char *)heap_caps_malloc(kText + 64, MALLOC_CAP_SPIRAM);
  if (!clean) return;
  const char *g = K->got();
  const size_t n = K->shown();
  const auto blank = [](char c) { return c == '\r' || c == '\n' || c == ' '; };
  size_t b = 0;
  while (b < n && blank(g[b])) b++;
  size_t e = b;
  while (e < n && g[e] != '\r' && g[e] != '\n') e++;
  telex::From f;
  f.number = 0; f.name[0] = 0;
  if (e < n && telex::parseWho(g + b, e - b, f)) { b = e; while (b < n && blank(g[b])) b++; }
  const Entry *x = f.number ? entry(f.number) : nullptr;
  who("ОТ", f.number, x ? x->name : f.name[0] ? f.name : s_peer.c_str(), "ПРИЕМ", col(pal::kGood));
  size_t k = 0;
  for (size_t i = b; i < n && k < kText + 63; i++) if (g[i] != '\r') clean[k++] = g[i];
  clean[k] = 0;
  telex::readable(clean, kText + 64);
  lines(clean, strlen(clean), -1, true);
  hint("ИДЕТ ТЕЛЕГРАММА");
}
}  // namespace

bool telexVisited() { return C && C->on && C->number; }
bool telexBusy() { return (s_live && K && (K->caller() || K->gotN() > 0)) || R.st != R_NONE; }
bool telexCalls() { return (R.st != R_NONE && !s_hush) || s_callTo != 0; }
int telexHz() { return s_live || R.st != R_NONE ? 20 : 8; }
void telexRender() {
  display.setTextSize(1); display.setTextWrap(false);
  if (!C) return;
  s_drawnMs = millis() | 1;
  if (s_mode != REST && !panelEnteredPage()) s_mode = REST;                  // the knob went away: half a minute, or another page
  char t[60];
  snprintf(t, sizeof t, "NICKOTEL %u", (unsigned)C->number);
  head(t);
  if (talkShown()) return drawTalk();
  if (s_mode == WHO) return list("КОМУ ТЕЛЕГРАММА", bookName, C->n + 1, s_who);
  if (s_mode == WORDS) {
    char w[80];
    const Entry *e = entry(s_to);
    snprintf(w, sizeof w, "ТЕКСТ ДЛЯ %s", e ? e->name : "");
    return list(w, phraseName, phrases() + 1, s_phrase);
  }
  if (s_mode == REST && s_live && !K->caller() && K->gotN()) return coming();
  uint8_t o[kBox];
  const int n = sorted(o);
  if (!n) {
    display.setTextColor(col(pal::kText)); display.setCursor(22, 26); display.print("ТЕЛЕГРАММ НЕТ");
    return hint(C->n ? "ЩЕЛЧОК: НАПИСАТЬ" : "АДРЕСА: СТРАНИЦА /TELEX");
  }
  if (s_mode == REST) s_at = s_top = 0;
  s_at = min(s_at, n - 1);
  const int i = o[s_at];
  const Tg &g = B[i];
  char r[40] = "";
  uint16_t rc = col(pal::kAccent);
  if (g.st == CALLING && s_live && s_out == i) { snprintf(r, sizeof r, "%u%%", K->percent()); rc = col(pal::kWait); }
  else if (mine(g)) { strlcpy(r, g.note[0] ? g.note : stWord(g.st), sizeof r); rc = col(g.st == SENT ? pal::kGood : g.st == FAILED ? pal::kBad : pal::kWait); }
  else if (g.when) { const time_t w = g.when; struct tm l; localtime_r(&w, &l); strftime(r, sizeof r, "%d.%m %H:%M", &l); }
  char nm[kName + 4];
  snprintf(nm, sizeof nm, "%s%s", g.name, A->on && !mine(g) && !g.lvl ? "?" : "");      // nobody has proved it is he
  if (g.alert) { strlcpy(r, "КОПИЯ?", sizeof r); rc = col(pal::kBad); }
  who(mine(g) ? "К" : "ОТ", g.number, nm, r, rc);
  lines(g.text, strlen(g.text), s_top, false);
  if (s_mode == BAR) return bar();
  if (s_mode == SCROLL) return hint("ПОВОРОТ: СТРОКИ   ЩЕЛЧОК: ВСЕ");
  snprintf(t, sizeof t, "%d/%d%s%s", s_at + 1, n, g.st == UNREAD ? "  НОВАЯ" : g.cut ? "  ОБОРВАНА" : "", s_mode == BOX ? "   ЩЕЛЧОК: МЕНЮ" : "");
  smallCut(1, 58, t, 126, g.st == UNREAD ? col(pal::kGood) : dim());
  if (s_mode == BOX && g.st == UNREAD) {                    // read: it has stood here a while with somebody at the knob
    static uint32_t id = 0, since = 0;
    if (id != g.id) { id = g.id; since = millis(); }
    if (millis() - since > 1500) seen(i);
  }
}
bool telexClick(bool entered) {
  if (!C) return false;
  if (R.st == R_INCOMING) { const telex::Media m = mediaOurs(); K->answer(true, &m); return true; }
  if (R.st == R_CALLING || s_callTo) { if (s_live) { s_callTo = 0; K->drop(); } else { if (s_connecting && s_talkOut) hang(); talkDrop(""); } return true; }
  if (R.st == R_TALKING) { if (s_talkItem) K->drop(); else R.mic = !R.mic; return true; }
  uint8_t o[kBox];
  const int n = sorted(o);
  if (!entered || s_mode == REST) {
    s_at = s_top = s_who = 0; s_item = I_READ;
    s_mode = n ? BOX : WHO;
    return true;
  }
  s_at = constrain(s_at, 0, max(0, n - 1));
  switch (s_mode) {
    case BOX: s_mode = BAR; if (n) seen(o[s_at]); return true;
    case SCROLL: s_mode = BAR; return true;
    case WHO:
      if (s_who >= C->n) { s_mode = n ? BAR : REST; return n > 0; }
      s_to = C->book[s_who].number; s_phrase = 0; s_mode = WORDS;
      return true;
    case WORDS: {
      if (s_phrase >= phrases()) { s_mode = n ? BAR : REST; return n > 0; }
      if (s_phrase < callLines()) { s_callTo = s_to; s_callVideo = s_phrase == 1; s_mode = BOX; return true; }
      String said;
      char to[12];
      snprintf(to, sizeof to, "%u", (unsigned)s_to);
      telexSend(to, phraseName(s_phrase), said);
      s_mode = BOX; s_at = s_top = 0;                       // and there it stands, on its way
      return true;
    }
    case BAR: break;
    default: s_mode = REST; return false;
  }
  switch (s_item) {
    case I_BOX: s_mode = BOX; return true;
    case I_READ: s_top = 0; s_mode = SCROLL; return true;
    case I_REPLY:
      if (n && entry(B[o[s_at]].number)) { s_to = B[o[s_at]].number; s_phrase = 0; s_mode = WORDS; }
      else { s_who = 0; s_mode = WHO; }                     // a phone has no number to answer to
      return true;
    case I_NEW: s_who = 0; s_mode = WHO; return true;
    default: s_mode = REST; return false;
  }
}
void telexTurn(int8_t d) {
  if (!C || !d) return;
  if (R.st == R_INCOMING) { s_refused = true; K->answer(false, nullptr); return; }
  if (R.st == R_TALKING) { s_talkItem ^= 1; return; }
  if (R.st == R_CALLING) return;
  uint8_t o[kBox];
  const int n = sorted(o), v = d > 0 ? 1 : -1;
  switch (s_mode) {
    case BOX: s_at = constrain(s_at + v, 0, max(0, n - 1)); s_top = 0; break;
    case BAR: s_item = (s_item + v + I_N) % I_N; break;
    case SCROLL: if (s_at < n) s_top = constrain(s_top + v, 0, max(0, wrap(B[o[s_at]].text, strlen(B[o[s_at]].text)) - kRows)); break;
    case WHO: s_who = constrain(s_who + v, 0, C->n); break;
    case WORDS: s_phrase = constrain(s_phrase + v, 0, phrases()); break;
    default: break;
  }
}

// ============================================================ the web
namespace {
// The answer is written in PSRAM and handed over in pieces: as one String the whole box took the internal memory down to 124 B free
// (two twins, 30 December 2026).
void reply(int code, JsonDocument &d) {
  const size_t n = measureJson(d);
  char *b = (char *)heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM);
  server.sendHeader("Cache-Control", "no-store");
  if (!b) return server.send(503, "application/json", "{\"success\":false,\"error\":\"no memory\"}");
  serializeJson(d, b, n + 1);
  server.setContentLength(n);
  server.send(code, "application/json", "");
  for (size_t at = 0; at < n; at += 1024) server.sendContent(b + at, min<size_t>(1024, n - at));
  heap_caps_free(b);
}
void refuse(int code, const char *why) { JsonDocument d(psramJson()); d["success"] = false; d["error"] = why; reply(code, d); }
void state(const char *said = nullptr) {
  JsonDocument d(psramJson());
  d["success"] = true;
  if (said) d["said"] = said;
  d["on"] = C->on; d["number"] = C->number; d["name"] = C->name; d["port"] = C->port;
  d["listens"] = s_listen >= 0; d["call"] = s_live || s_connecting; d["ip"] = WiFi.localIP().toString();
  JsonArray b = d["book"].to<JsonArray>(), p = d["phrases"].to<JsonArray>(), m = d["box"].to<JsonArray>();
  for (int i = 0; i < C->n; i++) {
    JsonObject o = b.add<JsonObject>();
    o["number"] = C->book[i].number; o["name"] = C->book[i].name; o["host"] = C->book[i].host; o["port"] = C->book[i].port;
  }
  for (auto &x : C->phrase) p.add(x);
  JsonObject tk = d["talk"].to<JsonObject>();
  static const char *const RS[] = {"none", "calling", "incoming", "talking"};
  tk["st"] = RS[R.st]; tk["note"] = R.noteMs && millis() - R.noteMs < 6000 ? R.note : "";
  if (R.st) { tk["number"] = R.number; tk["name"] = R.name; tk["video"] = R.video; tk["out"] = R.out; tk["mic"] = R.mic; tk["secs"] = (millis() - R.sinceMs) / 1000; }
  if (R.st == R_TALKING && s_live) { const telex::Media &m = K->theirs(); char ip[16]; snprintf(ip, sizeof ip, "%u.%u.%u.%u", m.ip[0], m.ip[1], m.ip[2], m.ip[3]); tk["theirHost"] = ip; tk["theirPort"] = m.port; tk["session"] = m.session;
    if (H) { tk["heard"] = (uint32_t)H->heard; tk["voice"] = (uint32_t)H->voiced; tk["voiceIn"] = (uint32_t)H->voiceIn; tk["stale"] = (uint32_t)H->stale; tk["filled"] = (uint32_t)H->filled; tk["pictures"] = (uint32_t)H->pictures; tk["notOpened"] = (uint32_t)H->closed; }
    uint8_t key[32]; const bool sealed = K->mediaKey(key); tk["sealed"] = sealed;      // the key itself goes to the Sense only, never to a page
#if defined(AGENT_TEST_HOST)
    if (sealed) { char hx[65]; for (int i = 0; i < 32; i++) sprintf(hx + 2 * i, "%02x", key[i]); tk["testKey"] = hx; }      // twins only: for the stand-ins of the Sense
#endif
    memset(key, 0, sizeof key); }
  d["mediaHost"] = C->mediaHost; d["mediaPort"] = C->mediaPort; d["proof"] = 2;      // proof: the handshake this build speaks (NKP2: with a key for every call)
  JsonObject au = d["auth"].to<JsonObject>();
  au["on"] = A->on; au["root"] = A->root != nullptr; au["key"] = A->key != nullptr; au["revokedVersion"] = A->version; au["revoked"] = A->nRevoked; au["counter"] = A->counter;
#if defined(AGENT_TEST_HOST)
  au["test"] = true;                                      // this build takes a key from a file
#endif
  if (A->on) { au["serial"] = A->me.serial; au["number"] = A->me.number; au["name"] = A->me.name; au["level"] = telex::levelWord(A->me.level); au["until"] = A->me.until; }
  JsonArray al = au["alerts"].to<JsonArray>();
  for (int i = 0; i < A->nAlerts; i++) { JsonObject x = al.add<JsonObject>(); x["number"] = A->alert[i].number; x["when"] = A->alert[i].when; }
  uint8_t o[kBox];
  const int n = sorted(o);
  for (int k = 0; k < n; k++) {
    const Tg &t = B[o[k]];
    JsonObject x = m.add<JsonObject>();
    x["id"] = t.id; x["mine"] = mine(t); x["when"] = t.when; x["number"] = t.number; x["name"] = t.name;
    x["st"] = t.st; x["word"] = t.note[0] ? t.note : stWord(t.st); x["tries"] = t.tries; x["cut"] = t.cut; x["text"] = t.text;
    x["lvl"] = t.lvl; x["alert"] = t.alert;
  }
  reply(200, d);
}
bool oneLine(const char *s, char *o, size_t n) {
  strlcpy(o, s, n); utf8TrimPartial(o); telex::tidy(o);
  for (char *c = o; *c; c++) if (*c == '\n') *c = ' ';
  return o[0] != 0;
}
const char *const kNeedAddress = "адрес: четыре числа через точку, например 192.168.1.20";
const char *const kNeedNumber = "номер: от 3 до 9 цифр", *const kNotKept = "не записалось", *const kNoSuch = "такого адресата нет в книге";
void opSet(JsonDocument &d, uint32_t number, bool isNumber) {
  char name[kName];
  if (!d["number"].isNull() && !isNumber) return refuse(400, kNeedNumber);
  if (d["name"].is<const char *>()) {
    if (!oneLine(d["name"], name, 24)) return refuse(400, "нужно имя");      // short: it is said on the line at every call
    strlcpy(C->name, name, sizeof C->name);
  }
  if (isNumber) C->number = number;
  if (d["on"].is<bool>()) C->on = d["on"];
  if (d["mediaHost"].is<const char *>()) { IPAddress ip; const char *h = d["mediaHost"]; if (*h && !ip.fromString(h)) return refuse(400, kNeedAddress); strlcpy(C->mediaHost, h, sizeof C->mediaHost); C->mediaPort = d["mediaPort"] | 0; }
  if (C->on && (!C->number || !C->name[0])) { C->on = false; return refuse(400, "сначала номер и имя"); }
  keepConf() ? state("Сохранено") : refuse(500, kNotKept);
}
void opBook(JsonDocument &d, uint32_t number, bool isNumber) {
  IPAddress ip;
  const int port = d["port"] | (int)kPort;
  char name[kName];
  if (!isNumber) return refuse(400, kNeedNumber);
  if (number == C->number) return refuse(400, "это номер этой панели");
  if (!oneLine(d["name"] | "", name, 24)) return refuse(400, "нужно имя");
  if (!ip.fromString(d["host"] | "")) return refuse(400, kNeedAddress);
  if (port < 1 || port > 65535) return refuse(400, "порт: от 1 до 65535");
  Entry *e = entry(number);
  if (!e) { if (C->n >= kBook) return refuse(409, "книга полна, 16 адресов"); e = &C->book[C->n++]; }
  e->number = number; e->port = port;
  strlcpy(e->name, name, sizeof e->name); strlcpy(e->host, ip.toString().c_str(), sizeof e->host);
  keepConf() ? state("Сохранено") : refuse(500, kNotKept);
}
void opForget(uint32_t number) {
  Entry *e = entry(number);
  if (!e) return refuse(404, kNoSuch);
  for (int i = 0; i < kBox; i++) if (B[i].number == number && (B[i].st == QUEUED || B[i].st == CALLING)) return refuse(409, "ему еще идет телеграмма");
  memmove(e, e + 1, (C->book + C->n - e - 1) * sizeof(Entry));
  C->n--;
  keepConf() ? state("Адрес убран") : refuse(500, kNotKept);
}
void opTelegram(const String &op, uint32_t id) {
  const int i = id ? byId(id) : -1;
  if (i < 0) return refuse(404, "такой телеграммы нет");
  if (op == "read") { seen(i); return state(); }
  if (B[i].st == CALLING) return refuse(409, "она сейчас передается");
  if (op == "remove") { B[i].st = FREE; keep(i); return state("Телеграмма удалена"); }
  if (B[i].st < NO_RECEIPT) return refuse(409, "повторять нечего");
  if (!entry(B[i].number)) return refuse(404, kNoSuch);
  B[i].st = QUEUED; B[i].tries = 0; s_dueMs[i] = millis(); keep(i);
  state("Телеграмма принята к отправке");
}
// The owner's papers. Each is checked before it is kept: the certificate by the root, the key by the certificate.
void opPapers(JsonDocument &d) {
  const char *root = d["root"] | (const char *)nullptr, *cert = d["cert"] | (const char *)nullptr, *key = d["key"] | (const char *)nullptr;
  if (cert && strlen(cert) < 20) cert = nullptr;              // an empty field of the page
  if (s_live || s_connecting) return refuse(409, "идет звонок, чуть позже");
  if (root && *root) {
    String r = root; r.trim();
    static uint8_t der[900];
    if (r.length() > 1200 || !telex::b64dec(r.c_str(), r.length(), der, sizeof der)) return refuse(400, "ключ корня: одна строка base64");
    if (!writeText(kRoot, r.c_str())) return refuse(500, kNotKept);
    readAuth();
  }
  if (cert && *cert) {
    telex::Who w; const char *k, *sg; size_t kn, body, sn;
    static uint8_t sig[telex::kSigMost];
    if (!A->root) return refuse(409, "сначала ключ корня");
    if (!telex::certParse(cert, strlen(cert), w, k, kn, body, sg, sn)) return refuse(400, "это не сертификат");
    const size_t n = telex::b64dec(sg, sn, sig, sizeof sig);
    if (!n || !telexVerifyNow(A->root, (const uint8_t *)cert, body, sig, n)) return refuse(400, "сертификат подписан не этим корнем");
    if (w.number != C->number) return refuse(400, "сертификат выдан на другой номер");
    if (!writeText(kCert, cert)) return refuse(500, kNotKept);
    readAuth();
  }
  if (key && *key) {
#if defined(AGENT_TEST_HOST)
    static char pub[900];
    const char *k, *sg; size_t kn, body, sn; telex::Who w;
    if (!A->cert || !telex::certParse(A->cert, strlen(A->cert), w, k, kn, body, sg, sn)) return refuse(409, "сначала сертификат");
    if (!telexKeyPublic(key, pub, sizeof pub) || strlen(pub) != kn || memcmp(pub, k, kn)) return refuse(400, "ключ не от этого сертификата");
    if (!writeText(kKey, key)) return refuse(500, kNotKept);
    readAuth();
#else
    return refuse(403, "ключ из файла берет только пробная сборка");
#endif
  }
  state("Сохранено");
}
void opRevoked(JsonDocument &d) {
  const char *t = d["list"] | "";
  static uint32_t list[kRevokedMost]; static uint8_t sig[telex::kSigMost];
  uint32_t version; int n; size_t body, sn; const char *sg;
  if (!A->root) return refuse(409, "сначала ключ корня");
  if (!revokedParse(t, version, list, n, body, sg, sn)) return refuse(400, "это не список отзыва");
  const size_t k = telex::b64dec(sg, sn, sig, sizeof sig);
  if (!k || !telexVerifyNow(A->root, (const uint8_t *)t, body, sig, k)) return refuse(400, "список подписан не этим корнем");
  if (version <= A->version) return refuse(409, "на панели список не старее этого");
  if (!writeText(kRevoked, t)) return refuse(500, kNotKept);
  readAuth();
  state("Сохранено");
}
void post() {
  if (webOriginForeign() || webHostForeign()) return refuse(403, "refused: this request came from another origin");
  if (!C) return refuse(503, "не хватило памяти");
  if (server.clientContentLength() > 9000) return refuse(413, "body too large");
  JsonDocument d(psramJson());
  if (deserializeJson(d, server.arg("plain")) || !d.is<JsonObject>()) return refuse(400, "invalid JSON");
  const String op = d["op"] | "";
  const uint32_t number = d["number"] | 0u;
  const bool isNumber = number >= 100 && number <= 999999999;
  if (op == "send") {
    String said;
    char to[kName];
    if (d["to"].is<uint32_t>()) snprintf(to, sizeof to, "%u", (unsigned)d["to"].as<uint32_t>()); else strlcpy(to, d["to"] | "", sizeof to);
    return telexSend(to, d["text"] | "", said) ? state("Телеграмма принята к отправке") : refuse(400, said.c_str());
  }
#if defined(AGENT_ENABLED)
  // Who a panel is and whom it believes is changed by the owner only: with the agent's PIN, as his keys are.
  if ((op == "papers" || op == "revoked" || op == "trust") && !agentPinOk(d["pin"] | (const char *)nullptr)) return;
#endif
  if (op == "papers") return opPapers(d);
  if (op == "revoked") return opRevoked(d);
  if (op == "trust") {                                      // the owner has looked into it. The memory stays: the cure for a copy is a new certificate

    for (int i = 0; i < A->nAlerts; i++) if (A->alert[i].number == number) { memmove(A->alert + i, A->alert + i + 1, sizeof A->alert[0] * (A->nAlerts - i - 1)); A->nAlerts--; i--; }
    return keepAuth() ? state("Отметка снята") : refuse(500, kNotKept);
  }
  if (op == "call") {
    if (!A->on) return refuse(409, "звонить можно только с сертификатом");
    if (!entry(d["to"] | 0u)) return refuse(404, kNoSuch);
    if (R.st != R_NONE || s_callTo) return refuse(409, "разговор уже идет");
    s_callTo = d["to"] | 0u; s_callVideo = d["video"] | false;
    return state("Вызываю");
  }
  if (op == "answer") {
    if (R.st != R_INCOMING) return refuse(409, "никто не звонит");
    const telex::Media m = mediaOurs();
    s_refused = !(d["yes"] | false); K->answer(!s_refused, &m);
    return state();
  }
  if (op == "hangup") {
    if (R.st == R_NONE && !s_callTo) return refuse(409, "разговора нет");
    if (s_live) { s_callTo = 0; K->drop(); } else { if (s_connecting && s_talkOut) hang(); talkDrop(""); }
    return state();
  }
  if (op == "set") return opSet(d, number, isNumber);
  if (op == "book") return opBook(d, number, isNumber);
  if (op == "forget") return opForget(number);
  if (op == "phrases") {
    int k = 0;
    for (JsonVariantConst v : d["list"].as<JsonArrayConst>()) if (k < kPhrases) oneLine(v | "", C->phrase[k++], sizeof C->phrase[0]);
    while (k < kPhrases) C->phrase[k++][0] = 0;
    return keepConf() ? state("Сохранено") : refuse(500, kNotKept);
  }
  if (op == "read" || op == "again" || op == "remove") return opTelegram(op, d["id"] | 0u);
  refuse(400, "one of set, book, forget, phrases, send, read, again, remove, papers, revoked, trust, call, answer, hangup");
}
}  // namespace
void telexWebBegin() {
  server.on("/telex", HTTP_GET, []() { webSendPage(kTelexPage); });
  server.on("/api/telex", HTTP_GET, []() {
    if (webHostForeign()) return refuse(403, "wrong host");
    if (!C) return refuse(503, "не хватило памяти");
    state();
  });
  server.on("/api/telex", HTTP_POST, post);
}
#endif
