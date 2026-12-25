#pragma once
// A QuickTime file in memory: H.264 pictures as they come, then the sound, then the index. No Arduino here.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

class Mov {
public:
  struct Pic { uint32_t size, ms; bool key; };
  // buf holds everything; pics is the index, most of them at the most.
  void begin(uint8_t *buf, size_t cap, Pic *pics, size_t most, uint16_t w, uint16_t h) {
    p_ = buf; cap_ = cap; pics_ = pics; most_ = most; w_ = w; h_ = h; n_ = 0; spsN_ = ppsN_ = 0;
    at_ = 0;
    static const uint8_t kFtyp[] = {0, 0, 0, 20, 'f', 't', 'y', 'p', 'q', 't', ' ', ' ', 0, 0, 2, 0, 'q', 't', ' ', ' '};
    raw(kFtyp, sizeof kFtyp);
    mdat_ = at_;
    u32(0); raw("mdat", 4);
    first_ = at_;
  }
  size_t used() const { return at_; }
  size_t count() const { return n_; }
  // One encoded picture, with 00 00 01 start codes. Kept with lengths instead; SPS and PPS go to the index.
  bool picture(const uint8_t *s, size_t n, uint32_t ms) {
    if (n_ >= most_ || at_ + n + 64 > cap_ - 8192 - most_ * 12) return false;
    const size_t from = at_;
    bool key = false;
    size_t i = start(s, n, 0);
    while (i < n) {
      const size_t next = start(s, n, i);
      size_t end = next < n ? next - 3 : n;
      while (end > i && !s[end - 1]) end--;                  // the zeros before the next start code
      const uint8_t type = s[i] & 31;
      const size_t len = end - i;
      if (type == 7 && len <= sizeof sps_) { memcpy(sps_, s + i, len); spsN_ = len; }
      else if (type == 8 && len <= sizeof pps_) { memcpy(pps_, s + i, len); ppsN_ = len; }
      else if (len && (type == 1 || type == 5)) { key |= type == 5; u32((uint32_t)len); raw(s + i, len); }
      i = next;
    }
    if (at_ == from) return true;
    pics_[n_++] = {(uint32_t)(at_ - from), ms, key};
    return true;
  }
  // 16-bit little-endian mono, or none. The size of the whole file, 0 if it did not fit.
  size_t end(const int16_t *pcm, size_t samples, uint32_t rate, uint32_t lastMs) {
    if (!n_ || !spsN_ || !ppsN_) return 0;
    const size_t sound = at_;
    if (at_ + samples * 2 + 8192 + n_ * 12 > cap_) samples = 0;
    raw(pcm, samples * 2);
    put32(mdat_, (uint32_t)(at_ - mdat_));
    const uint32_t videoMs = lastMs - pics_[0].ms, soundMs = (uint32_t)((uint64_t)samples * 1000 / rate), all = videoMs > soundMs ? videoMs : soundMs;
    const size_t moov = box("moov");
      const size_t mvhd = box("mvhd"); u32(0); u32(0); u32(0); u32(1000); u32(all); u32(0x10000); u16(0x100); zero(10); matrix(); zero(24); u32(3); close(mvhd);
      track(1, videoMs, true);
        const size_t v = box("stbl");
          size_t b = box("stsd"); u32(0); u32(1);
            size_t c = box("avc1"); zero(6); u16(1); zero(16); u16(w_); u16(h_); u32(0x480000); u32(0x480000); u32(0); u16(1); zero(32); u16(24); u16(0xFFFF);
              const size_t a = box("avcC"); u8(1); u8(sps_[1]); u8(sps_[2]); u8(sps_[3]); u8(0xFF); u8(0xE1); u16((uint16_t)spsN_); raw(sps_, spsN_); u8(1); u16((uint16_t)ppsN_); raw(pps_, ppsN_); close(a);
            close(c); close(b);
          b = box("stts"); u32(0); u32((uint32_t)n_); for (size_t i = 0; i < n_; i++) { u32(1); u32((i + 1 < n_ ? pics_[i + 1].ms : lastMs) - pics_[i].ms); } close(b);
          uint32_t keys = 0; for (size_t i = 0; i < n_; i++) keys += pics_[i].key;
          b = box("stss"); u32(0); u32(keys); for (size_t i = 0; i < n_; i++) if (pics_[i].key) u32((uint32_t)i + 1); close(b);
          chunk((uint32_t)n_, (uint32_t)first_);
          b = box("stsz"); u32(0); u32(0); u32((uint32_t)n_); for (size_t i = 0; i < n_; i++) u32(pics_[i].size); close(b);
        close(v);
      untrack();
      if (samples) {
        track(2, soundMs, false, rate, (uint32_t)samples);
          const size_t t = box("stbl");
            b = box("stsd"); u32(0); u32(1); c = box("sowt"); zero(6); u16(1); zero(8); u16(1); u16(16); u32(0); u32(rate << 16); close(c); close(b);
            b = box("stts"); u32(0); u32(1); u32((uint32_t)samples); u32(1); close(b);
            chunk((uint32_t)samples, (uint32_t)sound);
            b = box("stsz"); u32(0); u32(2); u32((uint32_t)samples); close(b);
          close(t);
        untrack();
      }
    close(moov);
    return at_;
  }

private:
  // Where the unit after the next start code begins; n if there is none.
  static size_t start(const uint8_t *s, size_t n, size_t i) {
    for (; i + 3 <= n; i++) if (!s[i] && !s[i + 1] && s[i + 2] == 1) return i + 3;
    return n;
  }
  void u8(uint8_t v) { p_[at_++] = v; }
  void u16(uint16_t v) { u8((uint8_t)(v >> 8)); u8((uint8_t)v); }
  void u32(uint32_t v) { u16((uint16_t)(v >> 16)); u16((uint16_t)v); }
  void put32(size_t at, uint32_t v) { const size_t k = at_; at_ = at; u32(v); at_ = k; }
  void raw(const void *s, size_t n) { if (n) memcpy(p_ + at_, s, n); at_ += n; }
  void zero(size_t n) { memset(p_ + at_, 0, n); at_ += n; }
  size_t box(const char *t) { const size_t k = at_; u32(0); raw(t, 4); return k; }
  void close(size_t k) { put32(k, (uint32_t)(at_ - k)); }
  void matrix() { u32(0x10000); zero(12); u32(0x10000); zero(12); u32(0x40000000); }
  void chunk(uint32_t samples, uint32_t at) {                 // everything of a track lies in one piece
    size_t b = box("stsc"); u32(0); u32(1); u32(1); u32(samples); u32(1); close(b);
    b = box("stco"); u32(0); u32(1); u32(at); close(b);
  }
  void track(uint32_t id, uint32_t ms, bool video, uint32_t scale = 1000, uint32_t len = 0) {
    trak_ = box("trak");
    size_t b = box("tkhd"); u32(15); u32(0); u32(0); u32(id); u32(0); u32(ms); zero(8); u16(0); u16(0); u16(video ? 0 : 0x100); u16(0); matrix();
    u32(video ? (uint32_t)w_ << 16 : 0); u32(video ? (uint32_t)h_ << 16 : 0); close(b);
    mdia_ = box("mdia");
    b = box("mdhd"); u32(0); u32(0); u32(0); u32(scale); u32(video ? ms : len); u16(0x55C4); u16(0); close(b);
    b = box("hdlr"); u32(0); raw("mhlr", 4); raw(video ? "vide" : "soun", 4); zero(12); u8(0); close(b);
    minf_ = box("minf");
    if (video) { b = box("vmhd"); u32(1); zero(8); close(b); } else { b = box("smhd"); u32(0); u32(0); close(b); }
    b = box("hdlr"); u32(0); raw("dhlr", 4); raw("alis", 4); zero(12); u8(0); close(b);
    b = box("dinf"); size_t c = box("dref"); u32(0); u32(1); const size_t d = box("alis"); u32(1); close(d); close(c); close(b);
  }
  void untrack() { close(minf_); close(mdia_); close(trak_); }

  uint8_t *p_ = nullptr; Pic *pics_ = nullptr;
  size_t cap_ = 0, most_ = 0, n_ = 0, at_ = 0, mdat_ = 0, first_ = 0, trak_ = 0, mdia_ = 0, minf_ = 0, spsN_ = 0, ppsN_ = 0;
  uint16_t w_ = 0, h_ = 0;
  uint8_t sps_[64], pps_[32];
};
