// ============================================================
// paced_server.cpp - the web server, sending no faster than Wi-Fi has memory for
// ============================================================
// A page handed to the socket whole takes up to 12 KB of the memory Wi-Fi sends and receives with: four segments copied,
// four more in the radio's own buffers. While music plays there are 10 to 14 KB of it, and every answer cost Wi-Fi some four
// refused buffers (counted on the panel, 2026-12-27). Here a segment goes only when there is room for it.
//
// The other files know `server` as the WebServer it is; its two write calls are virtual, and WebServer.cpp calls them so.
// This class adds no data. Do not include web.h here: it names the base.
#include <Arduino.h>
#include <WebServer.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <lwip/sockets.h>
#include "../util/psram_state.h"
#include "whole_request.h"

static PSRAM_ARRAY(char, s_seen, [2048]);

// The library waits for the next piece of an upload as long as the connection lives, and one whose other side has gone
// without a word lives for ever. So: no piece for 20 s, and it is closed from outside; the library then gives up by itself.
static volatile int      s_longFd = -1;                      // the socket of the request being read, -1 none
static volatile uint32_t s_aliveMs = 0;
void webAlive() { s_aliveMs = millis(); esp_task_wdt_reset(); }

// The library's _parseForm looks for the lines of a form for ever, whether there is a connection or not. All its lines come
// through Stream::readStringUntil, which the linker hands to us (-Wl,--wrap, platformio.ini). When nothing has come for long,
// or the connection is gone, we give it the end of the form: a nameless field and the last boundary, in turns, and it is out
// in a few lines. The handler then finds what it does when a form had no file, or a whole one.
static WiFiClient *s_formOf = nullptr;                       // the client being read, for as long as it is
static char        s_boundary[80] = "";
static bool        s_turn = false;
#if defined(FORM_END_ENABLED)
extern "C" String __real__ZN6Stream15readStringUntilEc(Stream *self, char end);
extern "C" String __wrap__ZN6Stream15readStringUntilEc(Stream *self, char end) {
  if (!s_formOf || self != static_cast<Stream *>(s_formOf)) return __real__ZN6Stream15readStringUntilEc(self, end);
  if (s_boundary[0] && !s_formOf->available() && (!s_formOf->connected() || millis() - s_aliveMs > 8000)) {
    if (end != '\r') return String();
    s_turn = !s_turn;
    return s_turn ? String("Content-Disposition: form-data; name=\"\"") : String(s_boundary) + "--";
  }
  String l = __real__ZN6Stream15readStringUntilEc(self, end);
  if (l.length()) s_aliveMs = millis();
  if (!s_boundary[0] && end == '\r' && l.startsWith("--") && l.length() < sizeof s_boundary - 1) strcpy(s_boundary, l.c_str());
  return l;
}
#endif

static void guard(void *) {
  const int fd = s_longFd;
  if (fd >= 0 && millis() - s_aliveMs > 20000) { s_longFd = -1; shutdown(fd, SHUT_RDWR); }
}

class PacedServer : public WebServer {
public:
  using WebServer::WebServer;

  // As the library's own, but a request is read only when it is here (whole_request.h): loop() does not wait for it.
  void handleClient() override {
    if (_currentStatus == HC_NONE) {
      WiFiClient c = _server.available();
      if (!c) { if (_nullDelay) delay(1); return; }
      _currentClient = c; _currentStatus = HC_WAIT_READ; _statusChange = millis();
    }
    bool slow = false;
    if (_currentStatus == HC_WAIT_READ) {
      const int fd = _currentClient.fd();
      int n = fd < 0 ? -1 : (int)recv(fd, s_seen, sizeof s_seen, MSG_PEEK | MSG_DONTWAIT), there = 0;
      if (n > 0 && ioctl(fd, FIONREAD, &there) < 0) there = n;
      const WrVerdict v = n > 0 ? wholeRequest(s_seen, (size_t)n, sizeof s_seen, (size_t)(there > n ? there : n)) : n == 0 || fd < 0 ? WR_REFUSE : WR_WAIT;      // 0: closed there
      if (v == WR_REFUSE || (v == WR_WAIT && millis() - _statusChange > wrPatienceMs(n > 0, _server.hasClient()))) {
        _currentClient.stop(); _currentClient = WiFiClient(); _currentStatus = HC_NONE;
        return;
      }
      if (v == WR_WAIT) { if (_nullDelay) delay(1); return; }
      slow = v == WR_READ_LONG;
    }
    webAlive();
    static esp_timer_handle_t timer = nullptr;
    if (slow) {
      esp_task_wdt_init(kLongS, true);                     // a wait of its 5000 ticks takes up to three times that on a busy panel
      if (!timer) { esp_timer_create_args_t a = {}; a.callback = guard; a.name = "web_guard"; if (esp_timer_create(&a, &timer) != ESP_OK) timer = nullptr; }
      s_longFd = _currentClient.fd();
      s_formOf = &_currentClient; s_boundary[0] = 0; s_turn = false;
      if (timer) esp_timer_start_periodic(timer, 1000000);
    }
    WebServer::handleClient();
    if (slow) {
      s_longFd = -1; s_formOf = nullptr;
      if (timer) esp_timer_stop(timer);
      esp_task_wdt_reset(); esp_task_wdt_init(kLoopS, true);
    }
  }

protected:
  size_t _currentClientWrite(const char *b, size_t l) override { return paced(b, l); }
  size_t _currentClientWrite_P(PGM_P b, size_t l) override { return paced(b, l); }

private:
  static const uint32_t kLoopS = 15, kLongS = 45;          // the first as main.cpp sets it
  size_t paced(const char *b, size_t l) {
    size_t at = 0;
    while (at < l) {
      const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT;
      for (const uint32_t t0 = millis(); heap_caps_get_free_size(caps) < 8000 && millis() - t0 < 100;) delay(2);
      const size_t n = min(l - at, (size_t)1436), k = _currentClient.write((const uint8_t *)b + at, n);
      at += k;
      if (k != n) break;                             // the other side is gone
      esp_task_wdt_reset();
    }
    return at;
  }
};
static_assert(sizeof(PacedServer) == sizeof(WebServer), "the others see a WebServer");
PacedServer server(80);

// main.cpp sees a WebServer object, so the compiler would call the base's handleClient there and never this one.
void webServe() { server.handleClient(); }
