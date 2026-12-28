// Банк коротких записей настоящих инструментов (CC0): один файл, целиком в PSRAM, движок его только читает.
// Собирает tools/sound/bank_build.cpp. Звук: блоки по 32 отсчёта, байт сдвига и 32 байта; каждая запись начинается с нового блока.
#pragma once
#include <cstdint>
#include <cstring>

namespace ns32_synth {

enum SampleSet : uint8_t { SET_NONE, SET_VIOLIN, SET_STRINGS, SET_TRUMPET, SET_GUITAR, SET_DRUMS, SET_CARD, SET_PIANO, SET_BASS, SET_EBASS, SET_SAX };      // SET_CARD: файл одного инструмента
struct Sample {
  uint8_t set, key, lo, hi, vlo, vhi, vib, rel;   // key: нота записи; lo..hi, vlo..vhi: какие ноты и силы она играет; для SET_CARD: вибрато (центы) и отпускание (10 мс)
  float hz;                                        // высота записи; у ударных 1
  uint32_t rate, off, len, loop;                   // off: в отсчётах от начала звука, кратно 32; loop: начало петли, len = без петли
  float level;
};
struct BankHead { char magic[4]; uint32_t count, samples, crc; };

class SampleBank {
 public:
  static uint32_t crc(uint32_t c, const uint8_t* p, size_t n) { while (n--) c = c * 31 + *p++; return c; }
  bool open(const uint8_t* p, size_t n) {
    BankHead h; if (n < sizeof h) return false; memcpy(&h, p, sizeof h);
    if (memcmp(h.magic, "NSB2", 4) || h.count > 400 || h.samples % 32 || sizeof h + h.count * sizeof(Sample) + (uint64_t)h.samples / 32 * 33 != n) return false;
    const Sample* s = (const Sample*)(p + sizeof h);
    for (uint32_t i = 0; i < h.count; i++) if ((uint64_t)s[i].off + s[i].len > h.samples || s[i].off % 32 || !s[i].len || s[i].loop > s[i].len || !(s[i].hz > 0) || !s[i].rate) return false;
    s_ = s; n_ = (int)h.count; pcm_ = (const int8_t*)(s + h.count); return true;
  }
  // Из подходящих по ноте и силе: одна наугад, чтобы повторы не звучали пулемётом.
  const Sample* find(uint8_t set, int key, int vel, uint32_t dice) const {
    const Sample* m[8]; int c = 0;
    for (int i = 0; i < n_ && c < 8; i++) { const Sample& s = s_[i]; if (s.set == set && key >= s.lo && key <= s.hi && vel >= s.vlo && vel <= s.vhi) m[c++] = &s; }
    return c ? m[(dice >> 7) % c] : nullptr;
  }
  const int8_t* pcm(const Sample& s) const { return pcm_ + s.off / 32 * 33; }
  // count отсчётов с места at (может быть -1): за концом петля или тишина.
  static void read(const Sample& s, const int8_t* d, int at, float* o, int count) {
    const int len = (int)s.len, back = len - (int)s.loop;
    if (at < 0) { *o++ = 0; at++; count--; }
    while (count > 0) {
      if (at >= len) { if (!back) { while (count--) *o++ = 0; return; } at -= back; continue; }
      const int8_t* b = d + (at >> 5) * 33; const int from = at & 31; int k = 32 - from; if (k > len - at) k = len - at; if (k > count) k = count;
      const float g = (float)(1 << b[0]) * 3.0517578e-5f; const int8_t* q = b + 1 + from;
      for (int i = 0; i < k; i++) o[i] = q[i] * g;
      o += k; at += k; count -= k;
    }
  }
  const uint8_t* data() const { return s_ ? (const uint8_t*)s_ - sizeof(BankHead) : nullptr; }
  explicit operator bool() const { return n_ > 0; }
 private:
  const Sample* s_ = nullptr; const int8_t* pcm_ = nullptr; int n_ = 0;
};
}  // namespace ns32_synth
