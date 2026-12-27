// Internet radio for the panel: the Sense's own Wi-Fi holds the station, the panel asks for its bytes by the wire and
// plays them. The panel's Wi-Fi has no memory for it (2026-12-27: a station took it off the air), this one has 230 KB.
//
// The panel says RADIO_SET every two seconds; without it the station is let go, and a minute later the Wi-Fi too.
// The home's Wi-Fi comes from the panel (NET) and is kept in RAM only.
// The work is a task on core 0; loop() answers the panel out of the ring.
#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <mutex>
#include <string>
#include "ap_choice.h"
#include "module.h"
#include "panel_wire.h"
#include "../../src/sound/radio_proto.h"

static bool begin();
static void tick(uint32_t now);
static void take(const lnk::Frame &f);
MODULE(radio, lnk::CAN_RADIO | lnk::CAN_FETCH, begin, tick, take);

namespace {
const uint32_t kRing = 524288;                 // half a minute of a good station
uint8_t *s_ring = nullptr;                     // PSRAM; byte n of the station lies at n % kRing
std::atomic<uint32_t> s_to{0}, s_asked{0};     // written so far; the panel has everything before s_asked
std::atomic<uint8_t>  s_id{0}, s_is{lnk::RADIO_CALLING}, s_codec{0};
std::atomic<uint16_t> s_kbps{0};
std::atomic<bool>     s_want{false}, s_busy{false}, s_news{false};
std::mutex s_lock;                             // the texts, the address, the net
std::string s_url, s_text[4];                  // by lnk::RadioText; of a fetch s_url is the request itself
lnk::RadioTo s_fetch = {};                     // port 0: a station
lnk::Net s_net = {};
uint32_t s_setMs = 0, s_idleMs = 0;
std::atomic<uint8_t> s_reason{0};              // why the Wi-Fi let go last (wifi_err_reason_t)

void text(lnk::RadioText k, const std::string &t) {
  { std::lock_guard<std::mutex> g(s_lock); if (s_text[k] == t) return; s_text[k] = t; }
  s_news = true;
}
bool ours(uint8_t id) { return s_want && s_id == id; }

struct Call {                                  // one station's connections
  const uint8_t id;
  WiFiClient *c = nullptr;
  explicit Call(uint8_t i) : id(i) {}
  ~Call() { shut(); }
  void shut() { if (c) { c->stop(); delete c; c = nullptr; } }
  bool open(const ns32_radio::Url &u) {
    shut();
    c = new WiFiClient;
    return c->connect(u.host.c_str(), u.port, 8000);
  }
  // up to n bytes; 0: closed; -1: silent for ms; -2: not wanted any more
  int read(uint8_t *p, size_t n, uint32_t ms) {
    for (const uint32_t t0 = millis();;) {
      if (!ours(id)) return -2;
      if (c->available() > 0) return c->read(p, n);
      if (!c->connected()) return 0;
      if (millis() - t0 > ms) return -1;
      delay(2);
    }
  }
  void keep(const uint8_t *p, size_t n) {
    while (n && ours(id)) {
      const uint32_t to = s_to, room = kRing - 8192 - min<uint32_t>(to - s_asked, kRing - 8192);      // the last pieces may be asked for again
      const uint32_t k = min<uint32_t>(min<uint32_t>(room, n), kRing - to % kRing);
      if (!k) { delay(20); continue; }
      memcpy(s_ring + to % kRing, p, k);
      s_to = to + k;
      p += k; n -= k;
    }
  }
};

enum End { OVER, BROKEN };
End play(Call &f, ns32_radio::Url u, uint8_t *buf) {
  bool tls = false;
  for (int hop = 0; hop < 6; hop++) {
    // No TLS here: with the models of the faces it does not fit (108 KB too many). Nearly every station answers without it too.
    if (u.tls) { tls = true; u.tls = false; if (u.port == 443) u.port = 80; }
    if (!f.open(u)) { text(lnk::RADIO_WHY, tls ? "станция не отвечает без https" : "станция не отвечает"); return BROKEN; }
    const std::string q = ns32_radio::request_text(u);
    if (f.c->write((const uint8_t *)q.data(), q.size()) != q.size()) return BROKEN;
    size_t have = 0, head = 0;
    ns32_radio::Head h;
    while (!(head = ns32_radio::parse_head((const char *)buf, have, h))) {
      if (have >= ns32_radio::MAX_HEAD) { text(lnk::RADIO_WHY, "непонятный ответ"); return OVER; }
      const int n = f.read(buf + have, ns32_radio::MAX_HEAD - have, 15000);
      if (n == -2) return OVER;
      if (n <= 0) { text(lnk::RADIO_WHY, "станция молчит"); return BROKEN; }
      have += n;
    }
    if (h.code >= 300 && h.code < 400 && !h.location.empty()) {
      const std::string to = ns32_radio::join_url(u, h.location);
      if (!ns32_radio::parse_url(to, u)) { text(lnk::RADIO_WHY, "адрес не подходит"); return OVER; }
      continue;
    }
    if (h.code != 200) {
      char w[64];
      snprintf(w, sizeof w, "станция ответила %d", h.code);
      text(lnk::RADIO_WHY, w);
      return h.code >= 500 ? BROKEN : OVER;
    }
    if (ns32_radio::is_playlist(h.type, u.path)) {
      std::string body((const char *)buf + head, have - head), err;
      for (int n; body.size() < 16384 && (n = f.read(buf, ns32_radio::MAX_HEAD, 5000)) > 0;) body.append((const char *)buf, n);
      const std::string one = ns32_radio::playlist_url(body, err);
      const std::string to = one.empty() ? one : ns32_radio::join_url(u, one);
      if (to.empty() || !ns32_radio::parse_url(to, u)) { text(lnk::RADIO_WHY, err.empty() ? "в списке нет адреса" : err); return OVER; }
      continue;
    }
    s_codec = ns32_radio::codec_by_type(h.type);
    s_kbps = h.kbps;
    text(lnk::RADIO_NAME, h.name);
    text(lnk::RADIO_WHY, "");
    s_is = lnk::RADIO_PLAYS;
    s_news = true;
    ns32_radio::IcyDemux icy;
    icy.begin(h.metaint);
    const auto sound = [&](const uint8_t *p, size_t n) { f.keep(p, n); };
    const auto meta = [&](const std::string &m) { const std::string t = ns32_radio::icy_title(m); if (t.size()) text(lnk::RADIO_TITLE, t); };
    icy.feed(buf + head, have - head, sound, meta);
    for (;;) {
      const int n = f.read(buf, 4096, 15000);
      if (n == -2) return OVER;
      if (n <= 0) { text(lnk::RADIO_WHY, "связь оборвалась"); return BROKEN; }
      icy.feed(buf, n, sound, meta);
    }
  }
  text(lnk::RADIO_WHY, tls ? "станция только по https, Sense её не берёт" : "слишком много переадресаций");
  return OVER;
}

// Music Assistant's track: its own request, sent as it is; the answer's head goes to the panel, then the bytes to their end.
void fetch(Call &f, uint8_t *buf) {
  lnk::RadioTo to;
  std::string q;
  { std::lock_guard<std::mutex> g(s_lock); to = s_fetch; q = s_url; }
  f.shut();
  f.c = new WiFiClient;
  if (!f.c->connect(IPAddress(to.ip[0], to.ip[1], to.ip[2], to.ip[3]), to.port, 8000)) { text(lnk::RADIO_WHY, "сервер не отвечает"); return; }
  if (f.c->write((const uint8_t *)q.data(), q.size()) != q.size()) { text(lnk::RADIO_WHY, "связь оборвалась"); return; }
  size_t have = 0, head = 0;
  while (!head) {
    if (have >= ns32_radio::MAX_HEAD) { text(lnk::RADIO_WHY, "непонятный ответ"); return; }
    const int n = f.read(buf + have, ns32_radio::MAX_HEAD - have, 15000);
    if (n <= 0) { if (n != -2) text(lnk::RADIO_WHY, "сервер молчит"); return; }
    const size_t from = have > 3 ? have - 3 : 0;
    have += n;
    for (size_t i = from; i + 4 <= have && !head; i++) if (!memcmp(buf + i, "\r\n\r\n", 4)) head = i + 4;
  }
  text(lnk::RADIO_HEAD, std::string((const char *)buf, min<size_t>(head, 900)));
  s_is = lnk::RADIO_PLAYS;
  s_news = true;
  f.keep(buf + head, have - head);
  for (int n; (n = f.read(buf, 4096, 60000)) > 0;) f.keep(buf, n);       // a paused queue may be silent for long
}

bool online() {
  if (WiFi.status() == WL_CONNECTED) return true;
  lnk::Net n;
  { std::lock_guard<std::mutex> g(s_lock); n = s_net; }
  if (!n.ssid[0]) { text(lnk::RADIO_WHY, "Sense ждёт имя сети"); return false; }
  text(lnk::RADIO_WHY, "Sense входит в Wi-Fi");
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  static bool told = false;
  if (!told) { told = true; WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t i) { s_reason = i.wifi_sta_disconnected.reason; }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED); }
  // A home has several points of one name: the strongest first, but one that has just refused goes behind the others.
  static ApChoice points;
  const int found = WiFi.scanNetworks();
  int best = -1, most = -1000;
  for (int i = 0; i < found; i++) {
    if (WiFi.SSID(i) != n.ssid) continue;
    const int k = points.worth(WiFi.BSSID(i), WiFi.RSSI(i));
    if (k > most) { most = k; best = i; }
  }
  if (best < 0) { WiFi.scanDelete(); text(lnk::RADIO_WHY, "Sense не слышит домашний Wi-Fi"); WiFi.disconnect(true); return false; }
  uint8_t mac[6];
  memcpy(mac, WiFi.BSSID(best), 6);
  const int ch = WiFi.channel(best), db = WiFi.RSSI(best);
  WiFi.scanDelete();
  s_reason = 0;
  WiFi.begin(n.ssid, n.pass, ch, mac);
  for (const uint32_t t0 = millis(); s_want && millis() - t0 < 10000;) {
    if (WiFi.status() == WL_CONNECTED) { points.joined(mac); return true; }
    delay(100);
  }
  if (s_want) {
    points.refused(mac);
    char w[90];
    snprintf(w, sizeof w, "Wi-Fi не пускает: канал %d, %d дБм, код %u", ch, db, (unsigned)s_reason);
    text(lnk::RADIO_WHY, w);
  }
  WiFi.disconnect(true);
  return false;
}

void work(void *) {
  uint8_t *buf = (uint8_t *)heap_caps_malloc(ns32_radio::MAX_HEAD, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  while (buf && s_want) {
    const uint8_t id = s_id;
    ns32_radio::Url u;
    bool one;
    { std::lock_guard<std::mutex> g(s_lock); one = s_fetch.port; if (one || !ns32_radio::parse_url(s_url, u)) u.host.clear(); }
    if (one) {
      Call f(id);
      if (online()) fetch(f, buf);
      f.shut();
      if (ours(id)) { s_is = lnk::RADIO_OVER; s_news = true; }
    } else if (u.host.empty()) { text(lnk::RADIO_WHY, "адрес не подходит"); s_is = lnk::RADIO_OVER; s_news = true; }
    else {
      Call f(id);
      for (int tries = 0; ours(id); tries++) {
        const uint32_t before = s_to;
        const End e = online() ? play(f, u, buf) : BROKEN;
        f.shut();
        if (!ours(id)) break;
        if (e == OVER) { s_is = lnk::RADIO_OVER; s_news = true; break; }
        if (s_to != before) tries = 0;
        const uint32_t w = ns32_radio::backoff_ms(tries);
        for (const uint32_t t0 = millis(); ours(id) && millis() - t0 < w;) delay(50);
      }
    }
    while (ours(id)) delay(50);                // over: until another is wanted
  }
  heap_caps_free(buf);
  s_busy = false;
  vTaskDelete(nullptr);
}

void say(uint8_t k) {
  static uint8_t f[lnk::kMaxData];              // loop()'s alone
  const size_t most = k == lnk::RADIO_HEAD ? sizeof f : lnk::kMaxSmall;
  lnk::RadioSay r = {s_id, s_is, s_codec, k, s_kbps, 0, s_to};
  r.from = r.to > kRing ? r.to - kRing : 0;
  std::string t;
  { std::lock_guard<std::mutex> g(s_lock); t = s_text[k]; }
  size_t n = min(t.size(), most - sizeof r);
  while (n < t.size() && n && ((uint8_t)t[n] & 0xC0) == 0x80) n--;       // not half a letter
  memcpy(f, &r, sizeof r);
  memcpy(f + sizeof r, t.data(), n);
  wireSend(lnk::RADIO, f, sizeof r + n);
}
}  // namespace

static bool begin() {
  s_ring = (uint8_t *)heap_caps_malloc(kRing, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return s_ring != nullptr;
}

static void take(const lnk::Frame &f) {
  if (f.type == lnk::NET && f.n >= sizeof(lnk::Net)) {
    std::lock_guard<std::mutex> g(s_lock);
    memcpy(&s_net, f.data, sizeof s_net);
    s_net.ssid[sizeof s_net.ssid - 1] = s_net.pass[sizeof s_net.pass - 1] = 0;
  } else if (f.type == lnk::RADIO_SET && f.n >= sizeof(lnk::RadioSet)) {
    lnk::RadioSet s;
    memcpy(&s, f.data, sizeof s);
    s_setMs = lnk::moment(millis());
    if (!s.on) { s_want = false; return; }
    if (s_want && s_id == s.id) return;
    // Another station. The task leaves the old one within a few ms and must be out of the ring before it is begun anew.
    s_want = false;
    if (s_busy) return;                        // the next RADIO_SET, 0.2 s later, finds it gone
    { std::lock_guard<std::mutex> g(s_lock); {
      const size_t skip = s.on == 2 ? sizeof s_fetch : 0;
      if (f.n < sizeof s + skip) return;
      s_fetch = {};
      if (skip) memcpy(&s_fetch, f.data + sizeof s, skip);
      s_url.assign((const char *)f.data + sizeof s + skip, f.n - sizeof s - skip);
    } for (std::string &t : s_text) t.clear(); }
    s_is = lnk::RADIO_CALLING; s_codec = 0; s_kbps = 0;
    s_to = 0; s_asked = 0;
    s_id = s.id;
    s_want = true;
    s_news = true;
  } else if (f.type == lnk::RADIO_ASK && f.n >= sizeof(lnk::RadioAsk)) {
    static uint8_t out[lnk::kMaxData];
    lnk::RadioAsk a;
    memcpy(&a, f.data, sizeof a);
    if (!ours(a.id)) return;
    const uint32_t to = s_to;
    if (a.at > to || to - a.at > kRing) return;                          // RADIO says what there is
    s_asked = a.at;
    const uint32_t n = min<uint32_t>(to - a.at, lnk::kPiece), k = min<uint32_t>(n, kRing - a.at % kRing);
    memcpy(out, &a, sizeof a);
    memcpy(out + sizeof a, s_ring + a.at % kRing, k);
    memcpy(out + sizeof a + k, s_ring, n - k);
    wireSend(lnk::RADIO_PIECE, out, sizeof a + n);
  }
}

static void tick(uint32_t now) {
  static uint32_t saidMs = 0;
  static uint8_t turn = 0, was = 9;
  if (s_want && now - s_setMs > lnk::kOrderLostMs) s_want = false;       // the panel is gone, or has forgotten
  if (s_want && !s_busy) {
    s_busy = true;
    if (xTaskCreatePinnedToCore(work, "radio", 12288, nullptr, 2, nullptr, 0) != pdPASS) { s_busy = false; self.fault("no memory for the station"); return; }
  }
  if (s_want || s_busy) s_idleMs = now;
  else if (WiFi.getMode() != WIFI_OFF && now - s_idleMs > 60000) { WiFi.disconnect(true); WiFi.mode(WIFI_OFF); }
  if (s_want && s_news.exchange(false)) { if (s_fetch.port) { say(lnk::RADIO_HEAD); say(lnk::RADIO_WHY); } else for (uint8_t k = 0; k < 3; k++) say(k); saidMs = now; }
  else if (s_want && now - saidMs >= 1000) { saidMs = now; turn = (turn + 1) % 3; say(s_fetch.port ? turn ? lnk::RADIO_WHY : lnk::RADIO_HEAD : turn); }
  static uint32_t valMs = 0, valTo = 0;
  if (s_want && now - valMs >= 5000) {                                   // how well it hears the home, and how fast the station comes
    const uint32_t to = s_to;
    const lnk::Value v[] = {value("wifi", (float)WiFi.RSSI(), "dBm"), value("chan", (float)WiFi.channel(), ""),
                            value("in", to >= valTo && valMs ? (to - valTo) / (float)(now - valMs) : 0, "KB/s"), value("ahead", (to - s_asked) / 1024.0f, "KB")};
    self.values(v, 4);
    valMs = now; valTo = to;
  }
  const uint8_t is = !s_want ? 3 : (uint8_t)s_is;
  if (is != was) { was = is; self.say(is == 3 ? "off" : is == lnk::RADIO_PLAYS ? "a station" : is == lnk::RADIO_OVER ? "over" : "calling"); }
}
