#pragma once
// ============================================================
// call_media.h - a voice and a small picture between two Sense modules, by UDP. No Arduino, no allocation
// ============================================================
// For a call between panels (NickoScope-Telex docs/PANEL-LINK.md, stages 5 and 6). The call itself is agreed on the telex line,
// between subscribers that have proved themselves; then the two Sense modules send each other packets of this kind:
//
//   'N' 'K'  type  flags  session(4)  seq(2)  ms(4)  payload        all numbers low byte first
//   seq counts the packets of its type: the voice has a count of its own, the picture another.
//
//   VOICE   20 ms of the microphone, 16 kHz mono, IMA ADPCM: the coder's state (3 bytes, 1 spare), then 160 bytes.
//           Each packet stands alone: a lost one costs 20 ms and nothing after it.
//   VIDEO   a piece of a JPEG of 128 x 64: frame(2) piece(1) pieces(1), then up to kPiece bytes. A frame that has not
//           come whole when a newer one begins is dropped: a late picture is worth nothing.
//   ALIVE   nothing, twice a second, so that each side knows the other is there; flags say who talks.
//
// One talks at a time, by the button (flags TALK): the loudspeaker is silent while the own microphone is open, so
// there is no echo to cancel. The voice is played 60 ms late, which puts packets that overtook each other back in order.
// Enciphered: the payload of every packet is sealed (AES-256-GCM, flag SEALED, 16 bytes of tag behind it) with the key of this
// one talk, which the two panels reckon while they prove themselves (src/itelex/telex_auth.h) and hand to their Sense. The head
// stays readable and is signed with the rest. A packet that does not open is dropped, and so is an open one in a sealed talk.
// The cipher itself is the board's (mbedTLS there, OpenSSL in the tests): this file only says what goes into it.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace nkcall {
const int kRate = 16000, kFrame = 320, kVoiceBytes = 4 + kFrame / 2;       // samples of 20 ms; of a voice payload
const size_t kHead = 14, kPiece = 1100, kMostJpeg = 12000, kTag = 16, kMostPacket = kHead + 4 + kPiece + kTag;
const int kLate = 3;                                                        // frames of 20 ms the voice is held back
enum Type : uint8_t { VOICE = 1, VIDEO = 2, ALIVE = 3 };
enum Flag : uint8_t { TALK = 1, SEALED = 2 };

// ---- IMA ADPCM, 4 bits a sample
struct Adpcm { int16_t last = 0; int8_t index = 0; };
inline const int16_t *adpcmSteps() {
  static const int16_t s[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
                                253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
                                3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
  return s;
}
inline int16_t adpcmStep(Adpcm &a, uint8_t code) {
  static const int8_t move[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
  const int step = adpcmSteps()[a.index];
  int d = step >> 3;
  if (code & 4) d += step;
  if (code & 2) d += step >> 1;
  if (code & 1) d += step >> 2;
  int v = a.last + (code & 8 ? -d : d);
  a.last = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
  int i = a.index + move[code & 7];
  a.index = (int8_t)(i < 0 ? 0 : i > 88 ? 88 : i);
  return a.last;
}
inline uint8_t adpcmCode(Adpcm &a, int16_t sample) {
  const int step = adpcmSteps()[a.index];
  int diff = sample - a.last;
  uint8_t code = 0;
  if (diff < 0) { code = 8; diff = -diff; }
  if (diff >= step) { code |= 4; diff -= step; }
  if (diff >= step >> 1) { code |= 2; diff -= step >> 1; }
  if (diff >= step >> 2) code |= 1;
  adpcmStep(a, code);
  return code;
}
// kFrame samples into kVoiceBytes, and back. The state before the frame travels with it.
inline void voicePack(Adpcm &a, const int16_t *pcm, uint8_t *out) {
  out[0] = (uint8_t)a.last; out[1] = (uint8_t)(a.last >> 8); out[2] = (uint8_t)a.index; out[3] = 0;
  for (int i = 0; i < kFrame; i += 2) { const uint8_t lo = adpcmCode(a, pcm[i]); out[4 + i / 2] = (uint8_t)(lo | adpcmCode(a, pcm[i + 1]) << 4); }
}
inline void voiceUnpack(const uint8_t *in, int16_t *pcm) {
  Adpcm a; a.last = (int16_t)(in[0] | in[1] << 8); a.index = (int8_t)(in[2] > 88 ? 88 : in[2]);
  for (int i = 0; i < kFrame; i += 2) { pcm[i] = adpcmStep(a, in[4 + i / 2] & 15); pcm[i + 1] = adpcmStep(a, in[4 + i / 2] >> 4); }
}

// ---- a packet
struct Head { uint8_t type, flags; uint32_t session; uint16_t seq; uint32_t ms; };
inline size_t headPut(uint8_t *p, const Head &h) {
  p[0] = 'N'; p[1] = 'K'; p[2] = h.type; p[3] = h.flags;
  for (int i = 0; i < 4; i++) { p[4 + i] = (uint8_t)(h.session >> 8 * i); p[10 + i] = (uint8_t)(h.ms >> 8 * i); }
  p[8] = (uint8_t)h.seq; p[9] = (uint8_t)(h.seq >> 8);
  return kHead;
}
inline bool headGet(const uint8_t *p, size_t n, Head &h) {
  if (n < kHead || p[0] != 'N' || p[1] != 'K') return false;
  h.type = p[2]; h.flags = p[3]; h.session = 0; h.ms = 0;
  for (int i = 0; i < 4; i++) { h.session |= (uint32_t)p[4 + i] << 8 * i; h.ms |= (uint32_t)p[10 + i] << 8 * i; }
  h.seq = (uint16_t)(p[8] | p[9] << 8);
  return true;
}

// ---- the seal
// AES-256-GCM. seal true: data becomes the ciphertext and tag is written; false: the reverse, and false back if the tag does not fit.
typedef bool (*Cipher)(void *ctx, bool seal, const uint8_t key[32], const uint8_t nonce[12], const uint8_t *aad, size_t aadN, uint8_t *data, size_t n, uint8_t tag[kTag]);
// No two packets of a talk may have the same: who sends (the one who called, or the other), the type, its count and its time.
// The count of a type turns over after 65536 packets, 22 minutes of voice; the time, in ms since the talk began, does not.
inline void nonceOf(const uint8_t *packet, bool fromCaller, uint8_t nonce[12]) {
  nonce[0] = fromCaller ? 1 : 2; nonce[1] = packet[2];
  memcpy(nonce + 2, packet + 8, 6); memcpy(nonce + 8, packet + 4, 4);       // seq, ms; session
}
// packet: head and payload, n bytes, with room for kTag more. Returns the new length; 0: not sealed.
inline size_t seal(Cipher f, void *ctx, const uint8_t key[32], bool fromCaller, uint8_t *packet, size_t n) {
  if (n < kHead || n + kTag > kMostPacket) return 0;
  uint8_t nonce[12]; packet[3] |= SEALED; nonceOf(packet, fromCaller, nonce);
  return f(ctx, true, key, nonce, packet, kHead, packet + kHead, n - kHead, packet + n) ? n + kTag : 0;
}
// What came, n bytes. Returns the length of head and payload, opened in place; 0: not ours, not sealed, or changed on the way.
inline size_t unseal(Cipher f, void *ctx, const uint8_t key[32], bool fromCaller, uint8_t *packet, size_t n) {
  if (n < kHead + kTag || n > kMostPacket || packet[0] != 'N' || packet[1] != 'K' || !(packet[3] & SEALED)) return 0;
  uint8_t nonce[12]; nonceOf(packet, fromCaller, nonce);
  return f(ctx, false, key, nonce, packet, kHead, packet + kHead, n - kHead - kTag, packet + n - kTag) ? n - kTag : 0;
}

// ---- nothing said twice. The seal says a packet is of this talk; this says it is not an old one sent again.
// Every sender gives all it sends in one run one random number (session) and a time that only grows (ms). A packet older
// than the newest by more than kOld is dropped; a sender that began anew (a Sense restarted) has a new number, and its old
// one is never taken again.
class Fresh {
 public:
  void reset() { have_ = false; nDead_ = 0; at_ = 0; memset(seen_, 0xFF, sizeof seen_); }
  // What the head of a packet says. False: it has been here, or is too old to tell.
  bool ok(uint32_t session, uint32_t ms, uint8_t type, uint16_t seq) {
    for (int i = 0; i < nDead_; i++) if (dead_[i] == session) return false;
    if (!have_ || session != session_) {
      if (have_) {                                   // it began anew: the run before is over for good
        if (nDead_ < kDead) dead_[nDead_++] = session_; else { memmove(dead_, dead_ + 1, sizeof dead_ - sizeof dead_[0]); dead_[kDead - 1] = session_; }
      }
      have_ = true; session_ = session; newest_ = ms; memset(seen_, 0xFF, sizeof seen_); at_ = 0;
    }
    if (ms + kOld < newest_) return false;
    // Within kOld a packet may come late, but not twice: the last ones are remembered by type, count and time.
    const uint64_t key = (uint64_t)type << 48 | (uint64_t)seq << 32 | ms;
    for (int i = 0; i < kSeen; i++) if (seen_[i] == key) return false;
    seen_[at_] = key; at_ = (at_ + 1) % kSeen;
    if (ms > newest_) newest_ = ms;
    return true;
  }
 private:
  static const uint32_t kOld = 500;                  // ms: more than packets overtake each other by, less than a pause in speech
  static const int kDead = 4, kSeen = 96;            // of 500 ms: 25 of voice, up to 60 pieces of pictures, one "I am here"
  bool have_ = false; uint32_t session_ = 0, newest_ = 0, dead_[kDead]; int nDead_ = 0, at_ = 0;
  uint64_t seen_[kSeen];
};

// ---- the voice that comes: held back kLate frames, put in order, a gap filled with a fading copy of the last
class VoiceIn {
 public:
  void reset() { memset(have_, 0, sizeof have_); started_ = false; lost_ = late_ = played_ = 0; quiet_ = 0; }
  // A packet's payload. False: too late, or one that has been there.
  bool put(uint16_t seq, const uint8_t *payload) {
    if (!started_) { next_ = seq; started_ = true; wait_ = kLate; }
    const int16_t ahead = (int16_t)(seq - next_);
    if (ahead < 0) { late_++; return false; }
    if (ahead >= kSlots) {                           // a long silence, or the other side began anew: begin with it
      memset(have_, 0, sizeof have_); next_ = seq; wait_ = kLate;
    }
    const int at = seq % kSlots;
    if (have_[at]) return false;
    memcpy(slot_[at], payload, kVoiceBytes); have_[at] = true;
    return true;
  }
  // Every 20 ms: the samples to play. False: nothing to say (silence is not written).
  bool take(int16_t *pcm) {
    if (!started_) return false;
    if (wait_ > 0) { wait_--; return false; }
    const int at = next_ % kSlots;
    next_++;
    if (have_[at]) { have_[at] = false; voiceUnpack(slot_[at], last_); memcpy(pcm, last_, sizeof last_); quiet_ = 0; played_++; return true; }
    bool more = false;                               // is anything still to come, or has he stopped talking
    for (int i = 0; i < kSlots; i++) more = more || have_[i];
    if (!more) { if (++quiet_ > kLate) started_ = false; return false; }
    lost_++; quiet_++;
    if (quiet_ > 3) return false;                    // 60 ms of a copy at the most
    for (int i = 0; i < kFrame; i++) pcm[i] = last_[i] = (int16_t)(last_[i] / 2);
    return true;
  }
  uint32_t lost() const { return lost_; }
  uint32_t late() const { return late_; }
  uint32_t played() const { return played_; }
 private:
  static const int kSlots = 16;
  uint8_t slot_[kSlots][kVoiceBytes]; bool have_[kSlots] = {};
  int16_t last_[kFrame] = {};
  uint16_t next_ = 0; int wait_ = 0, quiet_ = 0; bool started_ = false;
  uint32_t lost_ = 0, late_ = 0, played_ = 0;
};

// ---- a picture that comes in pieces
class VideoIn {
 public:
  // A VIDEO payload of n bytes. True: a whole picture stands in jpeg(), size() bytes, until the next put.
  bool put(const uint8_t *p, size_t n) {
    if (n < 5) return false;
    const uint16_t frame = (uint16_t)(p[0] | p[1] << 8);
    const uint8_t piece = p[2], pieces = p[3];
    n -= 4; p += 4;
    if (!pieces || pieces > kMostJpeg / kPiece || piece >= pieces || n > kPiece) return false;
    if (!on_ || frame != frame_) {
      if (on_ && (int16_t)(frame - frame_) < 0) return false;      // of a picture older than the one being gathered
      if (on_ && got_ != full_) dropped_++;
      on_ = true; frame_ = frame; got_ = 0; full_ = (uint16_t)((1u << pieces) - 1); size_ = 0; pieces_ = pieces;
    }
    if (pieces != pieces_ || got_ & 1u << piece) return false;
    if (piece + 1 < pieces && n != kPiece) return false;            // only the last one is short
    memcpy(buf_ + piece * kPiece, p, n);
    if (piece + 1 == pieces) size_ = piece * kPiece + n;
    got_ |= (uint16_t)(1u << piece);
    if (got_ != full_) return false;
    shown_++;
    return true;
  }
  const uint8_t *jpeg() const { return buf_; }
  size_t size() const { return size_; }
  uint32_t shown() const { return shown_; }
  uint32_t dropped() const { return dropped_; }
 private:
  uint8_t buf_[kMostJpeg]; size_t size_ = 0;
  uint16_t frame_ = 0, got_ = 0, full_ = 0; uint8_t pieces_ = 0; bool on_ = false;
  uint32_t shown_ = 0, dropped_ = 0;
};
// A JPEG cut into VIDEO payloads. piece: 0, 1, ...; returns the payload's length, 0 when there are no more.
inline size_t videoPiece(const uint8_t *jpeg, size_t n, uint16_t frame, int piece, uint8_t *out) {
  const int pieces = (int)((n + kPiece - 1) / kPiece);
  if (!n || n > kMostJpeg || piece >= pieces) return 0;
  const size_t at = (size_t)piece * kPiece, len = n - at < kPiece ? n - at : kPiece;
  out[0] = (uint8_t)frame; out[1] = (uint8_t)(frame >> 8); out[2] = (uint8_t)piece; out[3] = (uint8_t)pieces;
  memcpy(out + 4, jpeg + at, len);
  return 4 + len;
}
}  // namespace nkcall
