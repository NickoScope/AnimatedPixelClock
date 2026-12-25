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
#include <WiFiClientSecure.h>

class TlsClient : public WiFiClientSecure {
public:
  TlsClient() = default;
  TlsClient(const TlsClient &) = delete;
  TlsClient &operator=(const TlsClient &) = delete;
  ~TlsClient() { stop(); }                 // then the base's own stop() finds -1
  void stop() override {
    WiFiClientSecure::stop();
    sslclient->socket = -1;
  }
};
