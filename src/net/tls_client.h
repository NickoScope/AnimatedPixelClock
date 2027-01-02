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
// It has two ways out. The Sense's Wi-Fi first (src/link/pipe.h), the panel's own if that fails, is slow (road.h) or there is no Sense: the
// same TLS, the same check of the server's certificate, other air. Why the Sense first, seen on the panel on 2026-12-27: a
// rail board of London, a question of 80 KB, each took the memory the panel's radio needs, and the link went with it.
#include <WiFiClientSecure.h>
#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <mbedtls/net_sockets.h>
#include "../debug/dbg_log.h"
#include "../link/pipe.h"
#include "road.h"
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
  // The context, 3 KB of it, in PSRAM: the library's constructor has taken it from the internal memory.
  explicit TlsClient(bool askForRoom = true) : ask_(askForRoom) {
    if (void *p = heap_caps_malloc(sizeof(sslclient_context), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) {
      memcpy(p, sslclient, sizeof(sslclient_context));
      delete sslclient;                      // the library's destructor deletes this one: free() takes both kinds
      sslclient = static_cast<sslclient_context *>(p);
    }
    clean();
  }
  int connect(IPAddress ip, uint16_t port) override { const Room r(ask_); return WiFiClientSecure::connect(ip, port); }
  int connect(IPAddress ip, uint16_t port, int32_t ms) override { const Room r(ask_); return WiFiClientSecure::connect(ip, port, ms); }
  // The base's connect() with a time calls the one without, which is virtual: calling the former from here goes round for ever.
  int connect(const char *host, uint16_t port) override { return connect(host, port, _timeout > 0 ? _timeout : 10000); }
  int connect(const char *host, uint16_t port, int32_t ms) override {
    const bool sense = pipeCan() && xTaskGetCurrentTaskHandle() != loopTaskHandle;      // loop() is what carries the pipe
    const bool first = sense && road().pick(millis()) == Road::SENSE;
    if (first && bySense(host, port, ms)) return 1;
    {
      const Room r(ask_);
      _timeout = ms;
      if (WiFiClientSecure::connect(host, port)) {
        // Only now is the Sense's road to blame: a server that answers nobody is not its fault, and ten minutes of the
        // panel's own Wi-Fi cost it the internal memory of every request (2 January 2027).
        if (first) road().note(Road::SENSE, 0, millis());
        return 1;
      }
    }
    if (!sense || first) return 0;
    road().note(Road::OWN, 0, millis());
    return bySense(host, port, ms);
  }
  bool piped() const { return piped_; }
  TlsClient(const TlsClient &) = delete;
  TlsClient &operator=(const TlsClient &) = delete;
  ~TlsClient() { stop(); }                 // then the base's own stop() finds -1
  void stop() override {
    WiFiClientSecure::stop();
    sslclient->socket = -1;
    if (piped_) { piped_ = false; _connected = false; _peek = -1; pipeClose(); }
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
  // What start_ssl_client() of the library does, but the bytes go to the pipe and there is no socket.
  bool begin(const char *host) {
    sslclient_context &c = *sslclient;
    clean();
    c.socket_timeout = max<int>(_timeout, 25000);      // a slow air is no broken one: 8 s gave up what was still going
    mbedtls_ssl_init(&c.ssl_ctx);
    mbedtls_ssl_config_init(&c.ssl_conf);
    mbedtls_entropy_init(&c.entropy_ctx);
    mbedtls_ctr_drbg_init(&c.drbg_ctx);
    int e = mbedtls_ctr_drbg_seed(&c.drbg_ctx, mbedtls_entropy_func, &c.entropy_ctx, (const unsigned char *)"panel", 5);
    if (!e) e = mbedtls_ssl_config_defaults(&c.ssl_conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (e) return false;
    if (_use_insecure) mbedtls_ssl_conf_authmode(&c.ssl_conf, MBEDTLS_SSL_VERIFY_NONE);
    else if (_CA_cert) {
      mbedtls_x509_crt_init(&c.ca_cert);
      mbedtls_ssl_conf_ca_chain(&c.ssl_conf, &c.ca_cert, nullptr);       // stop() frees it by this
      mbedtls_ssl_conf_authmode(&c.ssl_conf, MBEDTLS_SSL_VERIFY_REQUIRED);
      if (mbedtls_x509_crt_parse(&c.ca_cert, (const unsigned char *)_CA_cert, strlen(_CA_cert) + 1) < 0) return false;
    } else if (!_use_ca_bundle || arduino_esp_crt_bundle_attach(&c.ssl_conf) < 0) return false;      // nothing to check the server by
    mbedtls_ssl_conf_rng(&c.ssl_conf, mbedtls_ctr_drbg_random, &c.drbg_ctx);
    if (mbedtls_ssl_set_hostname(&c.ssl_ctx, host) || mbedtls_ssl_setup(&c.ssl_ctx, &c.ssl_conf)) return false;
    mbedtls_ssl_set_bio(&c.ssl_ctx, nullptr, give, take, nullptr);
    for (const uint32_t t0 = millis(); (e = mbedtls_ssl_handshake(&c.ssl_ctx)) != 0; vTaskDelay(2)) {
      if (e != MBEDTLS_ERR_SSL_WANT_READ && e != MBEDTLS_ERR_SSL_WANT_WRITE) { _lastError = e; return false; }
      if (millis() - t0 > c.handshake_timeout) return false;
    }
    return _use_insecure || !mbedtls_ssl_get_verify_result(&c.ssl_ctx);
  }
  static int give(void *, const unsigned char *p, size_t n) { const int k = pipeSend(p, n); return k > 0 ? k : k ? MBEDTLS_ERR_NET_CONN_RESET : MBEDTLS_ERR_SSL_WANT_WRITE; }
  static int take(void *, unsigned char *p, size_t n) { const int k = pipeRecv(p, n); return k > 0 ? k : k ? 0 : MBEDTLS_ERR_SSL_WANT_READ; }
  int bySense(const char *host, uint16_t port, int32_t ms) {
    const uint32_t t0 = millis();
    if (!pipeOpen(host, port, ms < 5000 ? 5000 : ms)) {
      dbgLogf("[road] %s: the Sense did not open it in %u ms: %s\n", host, (unsigned)(millis() - t0), pipeWhy()[0] ? pipeWhy() : "no reason given");
      return 0;
    }
    const uint32_t openMs = millis() - t0;
    piped_ = true;
    _timeout = ms;
    _lastError = 0;
    if (begin(host)) { _connected = true; return 1; }
    dbgLogf("[road] %s: opened by the Sense in %u ms, no TLS after %u ms more: error -0x%04x%s\n", host, (unsigned)openMs,
            (unsigned)(millis() - t0 - openMs), (unsigned)(_lastError < 0 ? -_lastError : _lastError), _lastError ? "" : " (time, or the certificate)");
    stop();
    return 0;
  }
};
