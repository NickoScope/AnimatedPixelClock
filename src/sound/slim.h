// ============================================================
// slim.h - SlimProto, the player's side: how Music Assistant sees the panel
// ============================================================
// Music Assistant's "Squeezelite" provider runs a SlimProto server (TCP 3483).
// A player says HELO, is told what to fetch (strm), fetches it over HTTP
// itself and reports how far it got (STAT). Written from the protocol as the
// server speaks it (music-assistant/aioslimproto, Apache-2.0); nothing of
// squeezelite (GPL) is here.
//
// Bytes in, calls out: no sockets and no clock of its own, so tools/sound/
// slim_host.cpp runs the same code against a real aioslimproto server.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>
#include "snd_stream.h"

struct SlimHost {                              // what the panel does for it
  virtual ~SlimHost() {}
  virtual void slimSend(const uint8_t *p, size_t n) = 0;
  virtual uint32_t slimMs() = 0;
  // fetch: the server's own request text goes to ip:port as it is. hold: keep the sound back until slimGo().
  // next: play it after the running one, without a gap.
  virtual void slimFetch(uint32_t ip, uint16_t port, bool tls, const std::string &request, SndFormat f, uint32_t rate, uint8_t channels,
                         uint32_t enoughBytes, bool hold, bool autostart, bool next) = 0;
  virtual void slimFormat(SndFormat f, uint32_t rate, uint8_t channels) = 0;   // codc: known only after the answer's head
  virtual void slimGo() = 0;                                                    // cont
  virtual void slimStop() = 0;
  virtual void slimPause(bool on) = 0;
  virtual void slimSkip(uint32_t ms) = 0;
  virtual void slimVolume(int percent) = 0;                                     // 0..100, evenly loud
  virtual void slimPower(bool on) = 0;
  virtual void slimStatus(uint32_t &playedMs, uint32_t &ringSize, uint32_t &ringUsed, uint64_t &received) = 0;
};

class Slim {
 public:
  explicit Slim(SlimHost &h) : h_(h) {}
  void hello(const uint8_t mac[6], const char *name);          // the connection stands
  void feed(const uint8_t *p, size_t n);                       // bytes from the server
  void tick();                                                 // now and then: the running position
  // what the panel tells it
  void head(const std::string &text);                          // the HTTP answer's head
  void connected() { stat("STMe"); }
  void started() { playing_ = true; stat("STMs"); }            // the first sample of a track is heard
  void decoded() { stat("STMd"); }                             // everything read: the next one may come
  void ended() { playing_ = false; stat("STMu"); }             // and played
  void starved() { stat("STMo"); }
  void ready() { stat("STMl"); }
  void failed() { stat("STMn"); }
  bool playing() const { return playing_; }

 private:
  void packet(const uint8_t *p, size_t n);
  void strm(const uint8_t *p, size_t n);
  void stat(const char *event, uint32_t stamp = 0);
  void send(const char *op, const std::string &body);
  static bool format(const uint8_t *p, SndFormat &f, uint32_t &rate, uint8_t &channels);
  SlimHost &h_;
  std::string in_, name_;
  bool playing_ = false, paused_ = false;
  uint32_t lastStat_ = 0;
};
