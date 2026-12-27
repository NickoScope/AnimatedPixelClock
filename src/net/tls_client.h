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
// A handshake takes some 12 KB of the memory Wi-Fi needs too. A radio station
// that is playing hangs up for its length and lives on what it has stored.
#include <WiFiClientSecure.h>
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
  int connect(const char *host, uint16_t port) override { const Room r(ask_); return WiFiClientSecure::connect(host, port); }
  int connect(const char *host, uint16_t port, int32_t ms) override { const Room r(ask_); return WiFiClientSecure::connect(host, port, ms); }
  TlsClient(const TlsClient &) = delete;
  TlsClient &operator=(const TlsClient &) = delete;
  ~TlsClient() { stop(); }                 // then the base's own stop() finds -1
  void stop() override {
    WiFiClientSecure::stop();
    sslclient->socket = -1;
  }

private:
  struct Room {                            // one connect() of the base may call another: they nest
    const bool on;
    explicit Room(bool ask) : on(ask) { if (on) soundRoomAsk(); }
    ~Room() { if (on) soundRoomDone(); }
    Room(const Room &) = delete;
  };
  const bool ask_;
};
