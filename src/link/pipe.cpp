#if defined(XIAO_LINK_ENABLED)
#include "pipe.h"

#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <esp_wifi.h>
#include <lwip/sockets.h>

#include "../debug/dbg_log.h"
#include "link.h"
#include "../sound/sound.h"

namespace {
const uint32_t kIn = 32768, kOut = 16384;                // from the server; to it. Byte n lies at n % size
enum Step : uint8_t { FREE, ASKED, CALLING, OPEN, FAILED, LEAVE };
struct Pipe {
  uint8_t in[kIn], out[kOut];
  char host[100], why[124];
  uint16_t port, local;
  uint8_t id, asked;
  bool late;                                             // the last piece asked for has not come in time
  bool known, over, shut;                                // the Sense has spoken of it; the server is done; and our end was told so
  int listener, sock;
  uint32_t made, took, sent;                             // of ours: written, had by the Sense, sent to it
  uint32_t to, at, gave, next;                           // of the server's: the Sense has, come here, given to the local end, asked for
  uint32_t setMs, sentMs, askMs;
};
Pipe *P = nullptr;                                       // PSRAM; loop()'s, but for host, port and why while FREE or FAILED
std::atomic<uint8_t> s_step{FREE};
SemaphoreHandle_t s_one = nullptr;                       // who has the pipe
std::atomic<uint32_t> s_count{0};
lnk::Net s_net = {};

uint32_t least(uint32_t a, uint32_t b) { return a < b ? a : b; }
bool listenLocal() {
  if (P->listener >= 0) return true;
  const int l = socket(AF_INET, SOCK_STREAM, 0);
  if (l < 0) return false;
  struct sockaddr_in a = {};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);            // this board only: nobody on the network can come in by it
  socklen_t n = sizeof a;
  if (bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 1) || getsockname(l, (struct sockaddr *)&a, &n)) { close(l); return false; }
  fcntl(l, F_SETFL, fcntl(l, F_GETFL, 0) | O_NONBLOCK);
  P->listener = l;
  P->local = ntohs(a.sin_port);
  return true;
}
void say(bool on) {
  uint8_t b[sizeof(lnk::PipeSet) + sizeof P->host];
  const lnk::PipeSet s = {P->id, on, P->port};
  const size_t k = on ? strlen(P->host) : 0;
  memcpy(b, &s, sizeof s);
  memcpy(b + sizeof s, P->host, k);
  linkSay(lnk::PIPE_SET, b, sizeof s + k);
  P->setMs = lnk::moment(millis());
}
void fail(const char *why) { strlcpy(P->why, why, sizeof P->why); say(false); s_step = FAILED; }
void hang() { if (P->sock >= 0) close(P->sock); P->sock = -1; }

// The server's bytes: one piece on its way beside the radio's three, or the wire's ring overflows; three without a station.
void askMore(uint32_t now) {
  // Lost on the way, or late: one piece is asked for again, and one at a time until it has come. All three again would fill
  // the wire with answers to questions already answered.
  if (P->asked && now - P->askMs > 200) { P->asked = 0; P->next = P->at; P->late = true; }
  const uint8_t most = P->late || soundFarBusy() ? 1 : linkFast() ? 3 : 2;
  // More than one only where whole pieces are waiting: the end of what has come grows while it is asked for.
  while (P->asked < most && (int32_t)(P->to - P->next) >= (int32_t)(P->asked ? lnk::kPiece : 1) && kIn - (P->next - P->gave) >= lnk::kPiece) {
    const lnk::PipeAt a = {P->id, P->next};
    linkSay(lnk::PIPE_ASK, &a, sizeof a);
    P->next += least(lnk::kPiece, P->to - P->next);
    P->asked++;
    P->askMs = now;
  }
}

void carry(uint32_t now) {
  if (P->sock < 0) {
    P->sock = accept(P->listener, nullptr, nullptr);
    if (P->sock < 0) return;
    int yes = 1;
    setsockopt(P->sock, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
  }
  // From the local end to the Sense: two pieces on their way, again from the last one it had if nothing is heard.
  while (kOut - (P->made - P->took)) {
    const uint32_t at = P->made % kOut;
    const int n = recv(P->sock, P->out + at, least(kOut - (P->made - P->took), kOut - at), MSG_DONTWAIT);
    if (n <= 0) break;                                   // a close is seen by pipeClose()
    P->made += n;
  }
  if (P->sent != P->took && now - P->sentMs > 300) P->sent = P->took;
  for (int k = 0; k < 2 && P->sent != P->made && P->sent - P->took < 3 * lnk::kPiece; k++) {
    uint8_t b[sizeof(lnk::PipeAt)];
    static uint8_t *f = nullptr;
    if (!f) f = (uint8_t *)heap_caps_malloc(lnk::kMaxData, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!f) return;
    const lnk::PipeAt a = {P->id, P->sent};
    const uint32_t n = least(P->made - P->sent, lnk::kPiece), one = least(n, kOut - P->sent % kOut);
    memcpy(b, &a, sizeof a); memcpy(f, b, sizeof b);
    memcpy(f + sizeof a, P->out + P->sent % kOut, one);
    memcpy(f + sizeof a + one, P->out, n - one);
    linkSay(lnk::PIPE_DATA, f, sizeof a + n);
    P->sent += n;
    P->sentMs = now;
  }
  askMore(now);
  while (P->gave != P->at) {
    const uint32_t at = P->gave % kIn;
    const int n = send(P->sock, P->in + at, least(P->at - P->gave, kIn - at), MSG_DONTWAIT);
    if (n <= 0) break;
    P->gave += n;
  }
  if (P->over && P->gave == P->to && !P->shut) { P->shut = true; shutdown(P->sock, SHUT_WR); }
}
}  // namespace

bool pipeCan() { return linkCan(lnk::CAN_PIPE); }
uint32_t pipeCount() { return s_count; }
const char *pipeWhy() { return P ? P->why : ""; }
bool homeNet(lnk::Net &n) {
  if (!s_net.ssid[0]) return false;
  n = s_net;
  return true;
}

uint16_t pipeOpen(const char *host, uint16_t port, uint32_t ms) {
  if (!s_one || !P || !pipeCan() || strlen(host) >= sizeof P->host) return 0;
  const uint32_t t0 = millis();
  if (xSemaphoreTake(s_one, pdMS_TO_TICKS(ms)) != pdTRUE) return 0;
  strlcpy(P->host, host, sizeof P->host);
  P->port = port;
  P->why[0] = 0;
  s_step = ASKED;
  while (millis() - t0 < ms && (s_step == ASKED || s_step == CALLING)) vTaskDelay(pdMS_TO_TICKS(10));
  if (s_step == OPEN) { s_count++; return P->local; }
  if (s_step != FAILED) strlcpy(P->why, "Sense не ответил вовремя", sizeof P->why);
  pipeClose();
  return 0;
}
void pipeClose() {
  s_step = LEAVE;
  for (int i = 0; i < 100 && s_step != FREE; i++) vTaskDelay(pdMS_TO_TICKS(10));       // loop() lets go of the socket
  xSemaphoreGive(s_one);
}

void pipeLoop() {
  const uint32_t now = millis();
  static uint32_t netMs = 0;
  if (!P) {
    P = (Pipe *)heap_caps_calloc(1, sizeof(Pipe), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!P) return;
    P->listener = P->sock = -1;
    s_one = xSemaphoreCreateMutex();
  }
  // The home's Wi-Fi is told to the Sense at once and every half a minute: it stays on the network, ready.
  if (!netMs || now - netMs > (s_net.ssid[0] ? 30000 : 3000)) {
    netMs = lnk::moment(now);
    if (WiFi.status() == WL_CONNECTED) {
      strlcpy(s_net.ssid, WiFi.SSID().c_str(), sizeof s_net.ssid);
      strlcpy(s_net.pass, WiFi.psk().c_str(), sizeof s_net.pass);
    } else if (!s_net.ssid[0]) {                         // off it since the start: what the radio has stored
      wifi_config_t c;
      if (esp_wifi_get_config(WIFI_IF_STA, &c) == ESP_OK) {
        memcpy(s_net.ssid, c.sta.ssid, 32); memcpy(s_net.pass, c.sta.password, 64);
      }
    }
    if (s_net.ssid[0] && pipeCan()) linkSay(lnk::NET, &s_net, sizeof s_net); else netMs = lnk::moment(now - 27000);
  }
  switch ((Step)s_step.load()) {
    case FREE: case FAILED: return;
    case LEAVE: hang(); if (pipeCan()) say(false); s_step = FREE; return;
    case ASKED:
      hang();
      if (!listenLocal()) { fail("нет памяти на соединение"); return; }
      for (int s; (s = accept(P->listener, nullptr, nullptr)) >= 0;) close(s);        // one left from before
      if (!++P->id) P->id = 1;
      P->known = P->over = P->shut = P->late = false;
      P->asked = 0;
      P->made = P->took = P->sent = P->to = P->at = P->gave = P->next = 0;
      say(true);
      s_step = CALLING;
      return;
    case CALLING: if (now - P->setMs > (P->known ? lnk::kOrderMs : 250)) say(true); if (!pipeCan()) fail("нет модуля Sense"); return;
    case OPEN:
      if (!pipeCan()) { hang(); s_step = FAILED; return; }
      if (now - P->setMs > lnk::kOrderMs) say(true);
      carry(now);
      return;
  }
}

void pipeTake(const lnk::Frame &f) {
  const uint8_t step = s_step;
  if (!P || (step != CALLING && step != OPEN) || !f.n || f.data[0] != P->id) return;
  if (f.type == lnk::PIPE_PIECE) {
    lnk::PipeAt a;
    if (f.n <= sizeof a) return;
    memcpy(&a, f.data, sizeof a);
    if (P->asked) P->asked--;
    const uint32_t whole = f.n - sizeof a, had = P->at - a.at;                    // its beginning may have come already
    if (had < whole && kIn - (P->at - P->gave) >= whole - had) {
      const uint8_t *from = f.data + sizeof a + had;
      const uint32_t n = whole - had, at = P->at % kIn, one = least(n, kIn - at);
      memcpy(P->in + at, from, one);
      memcpy(P->in, from + one, n - one);
      P->at += n;
      P->late = false;
    }
    if ((int32_t)(P->at - P->to) > 0) P->to = P->at;
    if ((int32_t)(P->next - P->at) < 0 || (!P->asked && P->next != P->at)) P->next = P->at;       // it gave more, or less, than was asked
    askMore(millis());                                   // at once, not at the next turn of loop()
    return;
  }
  lnk::PipeSay r;
  if (f.n < sizeof r) return;
  memcpy(&r, f.data, sizeof r);
  P->known = true;
  if (r.took - P->took <= P->made - P->took) { P->took = r.took; if ((int32_t)(P->sent - P->took) < 0) P->sent = P->took; }
  if ((int32_t)(r.to - P->to) > 0) P->to = r.to;
  if (r.is == lnk::PIPE_OVER) {
    if (step == CALLING) { char t[124]; const size_t n = least(f.n - sizeof r, sizeof t - 1); memcpy(t, f.data + sizeof r, n); t[n] = 0; fail(t[0] ? t : "соединение закрыто"); return; }
    P->over = true;
  } else if (r.is == lnk::PIPE_OPEN && step == CALLING) s_step = OPEN;
}
#endif
