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

class PacedServer : public WebServer {
public:
  using WebServer::WebServer;

protected:
  size_t _currentClientWrite(const char *b, size_t l) override { return paced(b, l); }
  size_t _currentClientWrite_P(PGM_P b, size_t l) override { return paced(b, l); }

private:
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
