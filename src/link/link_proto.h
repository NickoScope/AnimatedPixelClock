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
// Firmware for the XIAO comes over the same wire. The panel offers it (FW_OFFER);
// the XIAO asks for each piece by its place (FW_ASK) and asks again if none comes,
// so a lost frame costs a moment. It starts the new firmware only if the whole has
// the SHA-256 it was offered with, and keeps it only if the panel then answers it
// within a minute: else the one before comes back.
//
// Counts, not events: a KNOB frame carries how many clicks there have been
// since the XIAO started, so a lost frame loses nothing.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace lnk {
const uint32_t kBaud      = 921600;
const uint8_t  kProto     = 1;
const size_t   kMaxData   = 1032;           // a piece of firmware and its place; big things are asked for piece by piece
const size_t   kMaxSmall  = 128;            // of every other frame
const size_t   kPiece     = 1024;
const uint32_t kHelloMs   = 1000;
const uint32_t kLostMs    = 5000;           // this long without a HELLO: the other side is gone

enum Type : uint8_t {
  // XIAO -> panel
  HELLO = 1,      // Hello
  KNOB  = 2,      // Knob
  TEXT  = 3,      // a line for the panel's log
  FW_ASK = 4,     // FwAsk: the next piece, please
  FW_END = 5,     // FwEnd: written and checked, or why not
  MODULE = 6,     // Module: one of its parts, when it changes and every 10 s
  VALUES = 7,     // the module's number, then up to 6 Value: they carry their own names and units
  // panel -> XIAO
  WELCOME = 16,   // Welcome: the answer to each HELLO
  FW_OFFER = 17,  // FwOffer: there is firmware for you
  FW_DATA  = 18,  // where it goes (4 bytes), then up to kPiece bytes
};
enum Can : uint16_t { CAN_KNOB = 1, CAN_CAMERA = 2, CAN_MIC = 4, CAN_RADAR = 8, CAN_UPDATE = 16 };

#pragma pack(push, 1)
struct Hello   { uint8_t proto; uint16_t can; uint32_t upS; uint16_t rttUs; uint16_t bad; char fw[16]; uint8_t build[8]; };   // build: the first bytes of its ELF's SHA-256
struct Knob    { uint16_t cw, ccw, press, hold; };
struct Welcome { uint8_t proto; uint8_t helloSeq; uint32_t upS; };
// A part describes itself, so the panel needs no change for a new one.
enum State : uint8_t { ABSENT = 0, WORKING = 1, FAULT = 2 };
struct Module  { uint8_t id, state; char name[12]; char note[40]; };
struct Value   { char key[8]; float v; char unit[6]; };
struct FwOffer { uint32_t size; uint8_t sha256[32]; };
struct FwAsk   { uint32_t at; };
struct FwEnd   { uint8_t ok; char why[40]; };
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
  if (n > (type == FW_DATA ? kMaxData : kMaxSmall) || cap < n + 8) return 0;
  out[0] = 0xA7; out[1] = 0x5C; out[2] = type; out[3] = seq;
  out[4] = (uint8_t)n; out[5] = (uint8_t)(n >> 8);
  if (n) memcpy(out + 6, data, n);
  const uint16_t c = crc16(out + 2, n + 4);
  out[6 + n] = (uint8_t)c; out[7 + n] = (uint8_t)(c >> 8);
  return n + 8;
}

struct Frame { uint8_t type, seq; uint16_t n; const uint8_t *data; };

// Bytes in, frames out. A frame's data is good until the next call. When the line has been quiet for
// kQuietMs, call idle() until it says false: a false start, or a length broken on the way, would otherwise
// hold what came after it.
const uint32_t kQuietMs = 20;
class Reader {
public:
  uint32_t good = 0, bad = 0, noise = 0;    // frames, frames with a wrong CRC or length, bytes outside any frame

  bool feed(uint8_t b, Frame &f) {
    done();
    if (at_ < sizeof buf_) buf_[at_++] = b;
    return scan(f);
  }
  bool idle(Frame &f) {
    done();
    while (at_) {
      if (scan(f)) return true;
      if (at_) skip(1);                      // whatever was awaited is not coming
    }
    return false;
  }

private:
  void skip(size_t k) { noise += k; cut(k); }
  void cut(size_t k) { memmove(buf_, buf_ + k, at_ - k); at_ -= k; }
  void done() { if (used_) { cut(used_); used_ = 0; } }
  bool scan(Frame &f) {
    for (;;) {
      size_t i = 0;
      while (i < at_ && !(buf_[i] == 0xA7 && (i + 1 == at_ || buf_[i + 1] == 0x5C))) i++;
      if (i) skip(i);
      if (at_ < 6) return false;
      const size_t n = (size_t)(buf_[4] | buf_[5] << 8);
      if (n > (buf_[2] == FW_DATA ? kMaxData : kMaxSmall)) { bad++; skip(1); continue; }
      if (at_ < n + 8) return false;
      if ((buf_[6 + n] | buf_[7 + n] << 8) != crc16(buf_ + 2, n + 4)) { bad++; skip(1); continue; }
      good++;
      f.type = buf_[2]; f.seq = buf_[3]; f.n = (uint16_t)n; f.data = buf_ + 6;
      used_ = n + 8;
      return true;
    }
  }
  uint8_t buf_[kMaxData + 8];
  size_t  at_ = 0, used_ = 0;
};

// How many clicks more than last time, over the counter's wrap; a restarted XIAO begins again from 0.
inline uint16_t more(uint16_t now, uint16_t &seen) { const uint16_t d = (uint16_t)(now - seen); seen = now; return d; }
}  // namespace lnk
