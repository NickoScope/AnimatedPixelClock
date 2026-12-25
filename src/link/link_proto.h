#pragma once
// ============================================================
// link_proto.h - what the panel and the XIAO say to each other
// ============================================================
// Shared, word for word, by the panel (src/link/link.cpp) and the XIAO
// (xiao/src/main.cpp), and tried on a computer by tools/link/link_test.cpp.
// No Arduino here, no allocation.
//
//   A7 5C  type  seq  len(2, low first)  payload  crc(2, low first)
//
// The CRC (CCITT, 0x1021, from 0xFFFF) covers type to payload. A reader that
// loses its place looks for the next A7 5C: the XIAO's boot loader prints on
// this very wire at every start, and the knob's contacts are noise on it while
// the knob is still there.
//
// Counts, not events: a KNOB frame carries how many clicks there have been
// since the XIAO started, so a lost frame loses nothing.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace lnk {
const uint32_t kBaud      = 921600;
const uint8_t  kProto     = 1;
const size_t   kMaxData   = 256;            // more when the camera comes, asked for piece by piece
const uint32_t kHelloMs   = 1000;
const uint32_t kLostMs    = 5000;           // this long without a HELLO: the other side is gone

enum Type : uint8_t {
  // XIAO -> panel
  HELLO = 1,      // Hello
  KNOB  = 2,      // Knob
  TEXT  = 3,      // a line for the panel's log
  // panel -> XIAO
  WELCOME = 16,   // Welcome: the answer to each HELLO
};
enum Can : uint16_t { CAN_KNOB = 1, CAN_CAMERA = 2, CAN_MIC = 4, CAN_RADAR = 8 };

#pragma pack(push, 1)
struct Hello   { uint8_t proto; uint16_t can; uint32_t upS; uint16_t rttUs; uint16_t bad; char fw[16]; };
struct Knob    { uint16_t cw, ccw, press, hold; };
struct Welcome { uint8_t proto; uint8_t helloSeq; uint32_t upS; };
#pragma pack(pop)

inline uint16_t crc16(const uint8_t *p, size_t n, uint16_t c = 0xFFFF) {
  while (n--) {
    c ^= (uint16_t)(*p++ << 8);
    for (int k = 0; k < 8; k++) c = (uint16_t)(c & 0x8000 ? (c << 1) ^ 0x1021 : c << 1);
  }
  return c;
}

// Writes a whole frame to out (n + 8 bytes); 0 if it does not fit.
inline size_t pack(uint8_t *out, size_t cap, uint8_t type, uint8_t seq, const void *data, size_t n) {
  if (n > kMaxData || cap < n + 8) return 0;
  out[0] = 0xA7; out[1] = 0x5C; out[2] = type; out[3] = seq;
  out[4] = (uint8_t)n; out[5] = (uint8_t)(n >> 8);
  if (n) memcpy(out + 6, data, n);
  const uint16_t c = crc16(out + 2, n + 4);
  out[6 + n] = (uint8_t)c; out[7 + n] = (uint8_t)(c >> 8);
  return n + 8;
}

struct Frame { uint8_t type, seq; uint16_t n; const uint8_t *data; };

// Bytes in, frames out. A frame's data is good until the next feed().
class Reader {
public:
  uint32_t good = 0, bad = 0, noise = 0;    // frames, frames with a wrong CRC or length, bytes outside any frame

  bool feed(uint8_t b, Frame &f) {
    if (done_) { at_ = 0; done_ = false; }
    buf_[at_++] = b;
    for (;;) {
      if (at_ == 1 && buf_[0] != 0xA7) { noise++; at_ = 0; return false; }
      if (at_ == 2 && buf_[1] != 0x5C) { drop(1, false); if (!at_) return false; continue; }
      if (at_ < 6) return false;
      const size_t n = (size_t)(buf_[4] | buf_[5] << 8);
      if (n > kMaxData) { bad++; if (!rescan()) return false; continue; }
      if (at_ < n + 8) return false;
      const uint16_t c = (uint16_t)(buf_[6 + n] | buf_[7 + n] << 8);
      if (c != crc16(buf_ + 2, n + 4)) { bad++; if (!rescan()) return false; continue; }
      good++;
      f.type = buf_[2]; f.seq = buf_[3]; f.n = (uint16_t)n; f.data = buf_ + 6;
      done_ = true;
      return true;
    }
  }

private:
  void drop(size_t k, bool) { noise += k; memmove(buf_, buf_ + k, at_ - k); at_ -= k; if (at_ == 1 && buf_[0] != 0xA7) { noise++; at_ = 0; } }
  // The start was false: what is held may have the true one inside it. true if it may.
  bool rescan() {
    for (size_t i = 1; i < at_; i++)
      if (buf_[i] == 0xA7 && (i + 1 == at_ || buf_[i + 1] == 0x5C)) { noise += i; memmove(buf_, buf_ + i, at_ - i); at_ -= i; return at_ >= 2; }
    noise += at_; at_ = 0;
    return false;
  }
  uint8_t buf_[kMaxData + 8];
  size_t  at_ = 0;
  bool    done_ = false;
};

// How many clicks more than last time, over the counter's wrap; a restarted XIAO begins again from 0.
inline uint16_t more(uint16_t now, uint16_t &seen) { const uint16_t d = (uint16_t)(now - seen); seen = now; return d; }
}  // namespace lnk
