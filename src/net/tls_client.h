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
// Use TlsClient wherever a WiFiClientSecure would do.
//
// It has two ways out. With the panel's own Wi-Fi down, or when that does not reach the server, it goes by the Sense's
// (src/link/pipe.h): the same TLS, the same check of the server's certificate, other air.
//
// A handshake takes some 12 KB of the memory Wi-Fi needs too. A radio station
// that is playing hangs up for its length and lives on what it has stored.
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
  explicit TlsClient(bool askForRoom = true) : ask_(askForRoom) {}
  int connect(IPAddress ip, uint16_t port) override { const Room r(ask_); return WiFiClientSecure::connect(ip, port); }
  int connect(IPAddress ip, uint16_t port, int32_t ms) override { const Room r(ask_); return WiFiClientSecure::connect(ip, port, ms); }
  // The base's connect() with a time calls the one without, which is virtual: calling the former from here goes round for ever.
  int connect(const char *host, uint16_t port) override { return connect(host, port, _timeout > 0 ? _timeout : 10000); }
  int connect(const char *host, uint16_t port, int32_t ms) override {
    if (senseFirst_ && pipeCan() && bySense(host, port, ms)) return 1;
    if (netLinkGood() || !pipeCan() || senseFirst_) {
      { const Room r(ask_); _timeout = ms; if (WiFiClientSecure::connect(host, port)) return 1; }
      if (!pipeCan() || senseFirst_) return 0;
    }
    return bySense(host, port, ms);
  }
  bool piped() const { return piped_; }
  // For what is big: 80 KB of a question by the panel's Wi-Fi took the memory its radio needs, and the link with it.
  void senseFirst() { senseFirst_ = true; }
  TlsClient(const TlsClient &) = delete;
  TlsClient &operator=(const TlsClient &) = delete;
  ~TlsClient() { stop(); }                 // then the base's own stop() finds -1
  void stop() override {
    WiFiClientSecure::stop();
    sslclient->socket = -1;
    if (piped_) { piped_ = false; pipeClose(); }
  }

private:
  struct Room {                            // one connect() of the base may call another: they nest
    const bool on;
    explicit Room(bool ask) : on(ask) { if (on) soundRoomAsk(); }
    ~Room() { if (on) soundRoomDone(); }
    Room(const Room &) = delete;
  };
  const bool ask_;
  bool piped_ = false, senseFirst_ = false;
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
