#pragma once
// ============================================================
// tls_client.h - WiFiClientSecure that does not close somebody else's file
// ============================================================
// arduino-esp32 2.0.17: WiFiClientSecure::stop() ends in stop_ssl_socket(),
// which zeroes the whole context - the socket number too, so it reads 0, not
// -1. The next stop() - the destructor's, HTTPClient's, the one after a failed
// connect - sees a socket "0" and close(0)s it. Descriptor 0 is whatever file
// the firmware has open at that moment: another task reading an effect or a
// PIN from LittleFS then dies in an assert (lfs_file_read, lfs_file_close).
// Seen on the owner's panel on 2026-12-25, and in half a minute on a twin that
// was typed at while it talked to a server.
//
// The library's constructor also leaves the random generator, the entropy and the certificates as the heap gave them, and stop()
// frees them after a connect() that failed before they were begun. With no threads in this mbedtls that does no harm (tried on
// a twin with dirty memory, 2026-12-27); they are zeroed here all the same.
//
// Use TlsClient wherever a WiFiClientSecure would do.
//
// It has two ways out. The Sense's Wi-Fi first (src/link/pipe.h), the panel's own if that fails or there is no Sense: the
// same TLS, the same check of the server's certificate, other air. Why the Sense first, seen on the panel on 2026-12-27: a
// rail board of London, a question of 80 KB, each took the memory the panel's radio needs, and the link went with it.
#include <WiFiClientSecure.h>
#include "../link/pipe.h"
#include "../network/network.h"
extern TaskHandle_t loopTaskHandle;        // Arduino's
#if defined(SOUND_ENABLED)
void soundRoomAsk();                       // src/sound: returns once a station has let go, 0.4 s at the most
void soundRoomDone();
#else
inline void soundRoomAsk() {}
inline void soundRoomDone() {}
#endif

class TlsClient : public WiFiClientSecure {
public:
  explicit TlsClient(bool askForRoom = true) : ask_(askForRoom) { clean(); }
  int connect(IPAddress ip, uint16_t port) override { const Room r(ask_); return WiFiClientSecure::connect(ip, port); }
  int connect(IPAddress ip, uint16_t port, int32_t ms) override { const Room r(ask_); return WiFiClientSecure::connect(ip, port, ms); }
  // The base's connect() with a time calls the one without, which is virtual: calling the former from here goes round for ever.
  int connect(const char *host, uint16_t port) override { return connect(host, port, _timeout > 0 ? _timeout : 10000); }
  int connect(const char *host, uint16_t port, int32_t ms) override {
    if (pipeCan() && bySense(host, port, ms)) return 1;
    const Room r(ask_);
    _timeout = ms;
    return WiFiClientSecure::connect(host, port);
  }
  bool piped() const { return piped_; }
  TlsClient(const TlsClient &) = delete;
  TlsClient &operator=(const TlsClient &) = delete;
  ~TlsClient() { stop(); }                 // then the base's own stop() finds -1
  void stop() override {
    WiFiClientSecure::stop();
    sslclient->socket = -1;
    if (piped_) { piped_ = false; pipeClose(); }
  }

private:
  void clean() {
    const unsigned long wait = sslclient->handshake_timeout;
    memset(sslclient, 0, sizeof *sslclient);
    sslclient->socket = -1;
    sslclient->handshake_timeout = wait;
  }
  struct Room {                            // one connect() of the base may call another: they nest
    const bool on;
    explicit Room(bool ask) : on(ask) { if (on) soundRoomAsk(); }
    ~Room() { if (on) soundRoomDone(); }
    Room(const Room &) = delete;
  };
  const bool ask_;
  bool piped_ = false;
  int bySense(const char *host, uint16_t port, int32_t ms) {
    if (xTaskGetCurrentTaskHandle() == loopTaskHandle) return 0;       // loop() is what carries it
    const uint16_t local = pipeOpen(host, port, ms < 5000 ? 5000 : ms);
    if (!local) return 0;
    piped_ = true;
    _timeout = ms;
    if (WiFiClientSecure::connect(IPAddress(127, 0, 0, 1), local, host, _CA_cert, _cert, _private_key)) return 1;
    stop();
    return 0;
  }
};
