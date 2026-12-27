#include "slim.h"
#if defined(SOUND_ENABLED) || !defined(ARDUINO)
#include <math.h>
#include <string.h>

static void put32(std::string &s, uint32_t v) { for (int i = 24; i >= 0; i -= 8) s += (char)(v >> i); }
static void put16(std::string &s, uint32_t v) { s += (char)(v >> 8); s += (char)v; }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

void Slim::send(const char *op, const std::string &body) {
  std::string s(op, 4);
  put32(s, (uint32_t)body.size());
  s += body;
  h_.slimSend((const uint8_t *)s.data(), s.size());
}

void Slim::hello(const uint8_t mac[6], const char *name) {
  in_.clear(); name_ = name; playing_ = paused_ = false; lastStat_ = h_.slimMs();
  std::string b;
  b += (char)12; b += (char)0;                 // a software player; its revision
  b.append((const char *)mac, 6);
  b.append(16, '\0');                          // no UUID
  put16(b, 0); put32(b, 0); put32(b, 0);       // channel list, bytes received
  b += "en";
  b += "Model=squeezelite,ModelName=NickoScope-Matrix,Firmware=1.0,AccuratePlayPoints=1,MaxSampleRate=48000,flc,pcm,mp3,aac";
  send("HELO", b);
}

void Slim::stat(const char *event, uint32_t stamp) {
  uint32_t ms = 0, size = 0, used = 0;
  uint64_t got = 0;
  h_.slimStatus(ms, size, used, got);
  std::string b(event, 4);
  b.append(3, '\0');
  put32(b, size); put32(b, used);
  put32(b, (uint32_t)(got >> 32)); put32(b, (uint32_t)got);
  put16(b, 0xFFFF);                            // signal: wired, or not said
  put32(b, h_.slimMs());
  put32(b, 48000 * 4); put32(b, 0);
  put32(b, ms / 1000); put16(b, 0); put32(b, ms); put32(b, stamp); put16(b, 0);
  send("STAT", b);
  lastStat_ = h_.slimMs();
}

void Slim::tick() { if (playing_ && !paused_ && h_.slimMs() - lastStat_ >= 1000) stat("STMt"); }

void Slim::head(const std::string &text) { send("RESP", text); stat("STMh"); }

void Slim::feed(const uint8_t *p, size_t n) {
  in_.append((const char *)p, n);
  size_t at = 0;
  while (in_.size() - at >= 2) {               // two bytes of length, then four of name and the rest
    const uint8_t *q = (const uint8_t *)in_.data() + at;
    const size_t len = q[0] << 8 | q[1];
    if (in_.size() - at < len + 2) break;
    if (len >= 4) packet(q + 2, len);
    at += len + 2;
  }
  in_.erase(0, at);
}

void Slim::packet(const uint8_t *p, size_t n) {
  const uint8_t *d = p + 4;
  const size_t m = n - 4;
  if (!memcmp(p, "strm", 4)) return strm(d, m);
  if (!memcmp(p, "cont", 4)) return h_.slimGo();
  if (!memcmp(p, "codc", 4) && m >= 5) {
    SndFormat f; uint32_t rate; uint8_t ch;
    if (format(d, f, rate, ch)) h_.slimFormat(f, rate, ch); else failed();
    return;
  }
  if (!memcmp(p, "audg", 4) && m >= 18) {
    const uint32_t g = get32(d + 10);          // 16.16, left
    // back to a loudness: the mixer's 45 dB over 0..100
    const float db = g ? 20 * log10f(g / 65536.f) : -99;
    const int v = !g ? 0 : (int)(100 + db * 100 / 45 + .5f);
    return h_.slimVolume(v < (g ? 1 : 0) ? (g ? 1 : 0) : v > 100 ? 100 : v);
  }
  if (!memcmp(p, "aude", 4) && m >= 1) return h_.slimPower(d[0] != 0);
  if (!memcmp(p, "setd", 4) && m >= 1) {
    if (d[0] == 0 && m == 1) { std::string b(1, '\0'); b += name_; b += '\0'; send("SETD", b); }
    if (d[0] == 0 && m > 1) name_.assign((const char *)d + 1, strnlen((const char *)d + 1, m - 1));
    if (d[0] == 0xFE && m == 1) { std::string b(1, (char)0xFE); b.append(4, '\0'); send("SETD", b); }   // no display
  }
}

bool Slim::format(const uint8_t *p, SndFormat &f, uint32_t &rate, uint8_t &ch) {
  static const char kCode[] = "0123456789:;<";
  static const uint32_t kRate[] = {11025, 22050, 32000, 44100, 48000, 8000, 12000, 16000, 24000, 96000, 88200, 176400, 192000};
  rate = 44100; ch = 2;
  switch (p[0]) {
    case 'm': f = SND_MP3; return true;
    case 'f': f = SND_FLAC; return true;
    case 'a': f = SND_AAC; return true;
    case '?': f = SND_AUTO; return true;
    case 'p': {
      const char *k = p[2] ? strchr(kCode, p[2]) : nullptr;
      if (k) rate = kRate[k - kCode];
      if (p[3] == '1') ch = 1;
      f = p[4] == '0' ? SND_PCM_BE : SND_PCM_LE;
      return p[1] == '1' || p[1] == '?';       // 16 bit only
    }
  }
  return false;
}

void Slim::strm(const uint8_t *p, size_t n) {
  if (n < 24) return;
  const uint32_t gain = get32(p + 14);
  switch (p[0]) {
    case 't': stat("STMt", gain); break;
    case 'q': paused_ = false; playing_ = false; h_.slimStop(); stat("STMf"); break;
    case 'f': playing_ = false; h_.slimStop(); stat("STMf"); break;
    case 'p': if (gain) { h_.slimSkip(0); break; } paused_ = true; h_.slimPause(true); stat("STMp"); break;
    case 'u': paused_ = false; h_.slimPause(false); stat("STMr"); break;
    case 'a': h_.slimSkip(gain); break;
    case 's': {
      SndFormat f = SND_AUTO; uint32_t rate = 44100; uint8_t ch = 2;
      const bool known = format(p + 2, f, rate, ch);
      if (!known) { stat("STMc"); failed(); break; }
      const uint16_t port = p[18] << 8 | p[19];
      const bool hold = p[1] == '2' || p[1] == '3', start = p[1] == '1' || p[1] == '3';
      const std::string req((const char *)p + 24, n - 24);
      stat("STMc");                            // first of all: the server counts on it
      h_.slimFetch(get32(p + 20), port, (p[11] & 0x20) != 0, req, f, rate, ch, (uint32_t)p[7] * 1024, hold, start, playing_);
      break;
    }
  }
}
#endif
