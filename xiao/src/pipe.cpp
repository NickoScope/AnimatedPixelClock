// A way out for the panel when its own Wi-Fi has none: one connection to a server, its bytes as they are, both ways.
// What goes through is closed by the panel's own TLS: neither a key nor a word of it can be read here.
//
// The panel says PIPE_SET every two seconds; without it the connection is dropped. It sends its bytes with their place
// (PIPE_DATA) and asks for the other side's by theirs (PIPE_ASK), so a lost frame costs a moment and nothing more.
#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <mutex>
#include "home.h"
#include "module.h"
#include "panel_wire.h"

static bool begin();
static void tick(uint32_t now);
static void take(const lnk::Frame &f);
MODULE(pipe, lnk::CAN_PIPE, begin, tick, take);

namespace {
const uint32_t kIn = 65536, kOut = 16384;      // from the server; to it. PSRAM, byte n lies at n % size
uint8_t *s_in = nullptr, *s_out = nullptr;
std::atomic<uint32_t> s_to{0}, s_gave{0};      // come from the server; before s_gave the panel has everything, and it is let go
std::atomic<uint32_t> s_took{0}, s_sent{0};    // come from the panel; gone to the server
std::atomic<uint8_t>  s_id{0}, s_is{lnk::PIPE_CALLING};
std::atomic<bool>     s_want{false}, s_busy{false}, s_news{false};
std::atomic<uint32_t> s_spare{0};              // the least of its stack that was ever left
std::mutex s_lock;                             // s_host, s_why
std::string s_host, s_why;
uint16_t s_port = 0;
uint32_t s_setMs = 0;

bool ours(uint8_t id) { return s_want && s_id == id; }
void over(uint8_t id, const char *why) {
  if (!ours(id)) return;
  { std::lock_guard<std::mutex> g(s_lock); s_why = why; }
  s_is = lnk::PIPE_OVER;
  s_news = true;
}

void carry(uint8_t id) {
  const HomeHold hold;
  std::string host, why;
  { std::lock_guard<std::mutex> g(s_lock); host = s_host; }
  const uint16_t port = s_port;
  if (!homeOnline([id] { return ours(id); }, why)) { over(id, why.c_str()); return; }
  WiFiClient c;
  if (!c.connect(host.c_str(), port, 10000)) { over(id, "сервер не отвечает"); return; }
  c.setNoDelay(true);
  if (!ours(id)) return;
  s_is = lnk::PIPE_OPEN;
  s_news = true;
  while (ours(id)) {
    bool moved = false;
    const uint32_t sent = s_sent, have = s_took - sent;
    if (have) {
      const uint32_t k = min<uint32_t>(min<uint32_t>(have, kOut - sent % kOut), 1436);
      const size_t n = c.write(s_out + sent % kOut, k);
      if (!n) { over(id, "связь оборвалась"); return; }
      s_sent = sent + n;
      moved = true;
    }
    const uint32_t to = s_to, room = kIn - (to - s_gave);
    const int there = c.available();
    if (there > 0 && room) {
      const int n = c.read(s_in + to % kIn, min<uint32_t>(min<uint32_t>(room, there), kIn - to % kIn));
      if (n > 0) { s_to = to + n; s_news = true; moved = true; }
    } else if (!there && !c.connected()) { over(id, ""); return; }
    if (!moved) delay(3);
  }
}

void work(void *) {
  while (s_want) {
    const uint8_t id = s_id;
    carry(id);
    s_spare = uxTaskGetStackHighWaterMark(nullptr);
    while (ours(id)) delay(20);                // over: until it is let go
  }
  s_busy = false;
  vTaskDelete(nullptr);
}
}  // namespace

static bool begin() {
  if (!s_in) s_in = (uint8_t *)heap_caps_malloc(kIn, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!s_out) s_out = (uint8_t *)heap_caps_malloc(kOut, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return s_in && s_out;
}

static void take(const lnk::Frame &f) {
  if (f.type == lnk::PIPE_SET && f.n >= sizeof(lnk::PipeSet)) {
    lnk::PipeSet s;
    memcpy(&s, f.data, sizeof s);
    s_setMs = lnk::moment(millis());
    if (!s.on) { if (s_id == s.id) s_want = false; return; }
    if (s_want && s_id == s.id) return;
    s_want = false;
    if (s_busy) return;                        // the next one, 0.2 s later, finds the old connection gone
    { std::lock_guard<std::mutex> g(s_lock); s_host.assign((const char *)f.data + sizeof s, f.n - sizeof s); s_why.clear(); }
    s_port = s.port;
    s_to = 0; s_gave = 0; s_took = 0; s_sent = 0;
    s_is = lnk::PIPE_CALLING;
    s_id = s.id;
    s_want = true;
    s_news = true;
    return;
  }
  if ((f.type != lnk::PIPE_DATA && f.type != lnk::PIPE_ASK) || f.n < sizeof(lnk::PipeAt)) return;
  lnk::PipeAt a;
  memcpy(&a, f.data, sizeof a);
  if (!ours(a.id)) return;
  if (f.type == lnk::PIPE_DATA) {
    const uint32_t took = s_took, n = f.n - sizeof a;
    s_news = true;                             // one it has already is told of again: the answer was lost
    if (a.at != took || kOut - (took - s_sent) < n) return;
    const uint32_t k = min<uint32_t>(n, kOut - took % kOut);
    memcpy(s_out + took % kOut, f.data + sizeof a, k);
    memcpy(s_out, f.data + sizeof a + k, n - k);
    s_took = took + n;
    return;
  }
  static uint8_t out[lnk::kMaxData];
  const uint32_t to = s_to;
  if (a.at > to || to - a.at > kIn || a.at < s_gave) return;
  // The panel asks for up to three pieces at once, and any of them may be lost and asked for again: what lies less than four
  // pieces back is kept.
  if (a.at > s_gave + 4 * lnk::kPiece) s_gave = a.at - 4 * lnk::kPiece;
  const uint32_t n = min<uint32_t>(to - a.at, lnk::kPiece), k = min<uint32_t>(n, kIn - a.at % kIn);
  if (!n) return;
  memcpy(out, &a, sizeof a);
  memcpy(out + sizeof a, s_in + a.at % kIn, k);
  memcpy(out + sizeof a + k, s_in, n - k);
  wireSend(lnk::PIPE_PIECE, out, sizeof a + n);
}

static void tick(uint32_t now) {
  static uint32_t saidMs = 0;
  static uint8_t was = 9;
  static uint32_t spare = 0;
  if (s_spare != spare) { spare = s_spare; const lnk::Value v[] = {value("stack", (float)spare, "B")}; self.values(v, 1); }
  if (s_want && now - s_setMs > lnk::kOrderLostMs) s_want = false;
  if (s_want && !s_busy) {
    s_busy = true;
    if (xTaskCreatePinnedToCore(work, "pipe", 8192, nullptr, 2, nullptr, 0) != pdPASS) { s_busy = false; self.fault("no memory for a connection"); return; }
  }
  if (s_want && ((s_news && now - saidMs >= 5) || now - saidMs >= 500)) {
    s_news = false;
    saidMs = now;
    uint8_t b[lnk::kMaxSmall];
    const lnk::PipeSay r = {s_id, s_is, s_took, s_to};
    size_t n;
    memcpy(b, &r, sizeof r);
    { std::lock_guard<std::mutex> g(s_lock); n = min<size_t>(s_why.size(), 120); memcpy(b + sizeof r, s_why.data(), n); }
    wireSend(lnk::PIPE, b, sizeof r + n);
  }
  const uint8_t is = !s_want ? 3 : (uint8_t)s_is;
  if (is != was) { was = is; self.say(is == 3 ? "free" : is == lnk::PIPE_OPEN ? "carrying" : is == lnk::PIPE_OVER ? "over" : "calling"); }
}
