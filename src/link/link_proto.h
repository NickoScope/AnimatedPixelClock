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
const uint32_t kBaud      = 921600;         // both begin with it, and come back to it when the other falls silent
const uint32_t kFaster[]  = {3000000, 2000000, 1500000};       // tried in this order (FAST)
const uint32_t kFastLostMs = 2500;         // so long without a good frame at such a speed: back to kBaud
const uint8_t  kProto     = 1;
const size_t   kMaxData   = 1032;           // a piece of firmware and its place; big things are asked for piece by piece
const size_t   kMaxSmall  = 192;            // of every other frame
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
  SHOT   = 8,     // Shot: a picture or a recording is ready to be fetched; said again until it is asked for
  PIECE  = 9,     // Ask, then up to kPiece bytes from there
  SOUND  = 10,    // the visualizer's packet: "FFT1", 32 bands, 128 points of the wave (src/audio/audio_dsp.h)
  RADIO = 11,     // RadioSay, then a text: how the station is; at every change and once a second while it is wanted
  FASTER = 13,    // Fast: the answer to FAST, the last word at the old speed
  PIPE = 14,      // PipeSay, then why it is over: how the connection is, at every change and twice a second
  PIPE_PIECE = 15, // PipeAt, then up to kPiece bytes of the server from there
  RADIO_PIECE = 12,  // RadioAsk, then up to kPiece bytes of the station from there; none: they have not come yet
  // panel -> XIAO
  WELCOME = 16,   // Welcome: the answer to each HELLO
  FW_OFFER = 17,  // FwOffer: there is firmware for you
  FW_DATA  = 18,  // where it goes (4 bytes), then up to kPiece bytes
  ORDER    = 19,  // Order: what a part is to do. A state, not an event: said again every kOrderMs, or the part stops
  ASK      = 20,  // Ask: a piece of a Shot; at == its size: got it all, thank you
  LIGHT    = 21,  // Light: what the LED strip shows, when it changes and every few seconds; kept until the next one
  LIGHT_CODE = 22, // LightCode: a piece of the text of an effect of the owner's own (light_code.h), before the LIGHT that starts it
  RADIO_SET = 24, // RadioSet, then the address of a station. A state like an ORDER: said again every kOrderMs, or it stops
  RADIO_ASK = 25, // RadioAsk: the bytes from there on, please
  FAST = 27,      // Fast: let us speak so fast from the next word on
  NET = 26,       // Net: the home's Wi-Fi, before a RADIO_SET; the XIAO keeps it in RAM only
  PIPE_SET = 28,  // PipeSet, then the server's name: a connection for the panel. A state: said again every kOrderMs, or it is dropped
  PIPE_DATA = 29, // PipeAt, then up to kPiece bytes for the server
  PIPE_ASK = 30,  // PipeAt: the server's bytes from there on, please. Up to three at once
  LIGHT_MUSIC = 31, // 32 bands of what the panel plays, 0..255, some 25 times a second while the strip shows an effect that hears
  TALK_SET = 32,  // TalkSet: a talk between panels (call_media.h): where the microphone goes and its key. A state: said again every kOrderMs, or it stops
  LIGHT_ENV = 23,  // LightEnv: what the strip may follow: the picture on the screen, the hour, the air
};
const uint32_t kOrderMs = 2000, kOrderLostMs = 7000;
inline size_t maxOf(uint8_t type) { return type == FW_DATA || type == PIECE || type == RADIO_PIECE || type == RADIO_SET || type == RADIO || type == PIPE_PIECE || type == PIPE_DATA ? kMaxData : kMaxSmall; }
enum Can : uint16_t { CAN_KNOB = 1, CAN_CAMERA = 2, CAN_MIC = 4, CAN_RADAR = 8, CAN_UPDATE = 16, CAN_LEDS = 32, CAN_RADIO = 64, CAN_FAST = 128, CAN_FETCH = 256, CAN_PIPE = 512, CAN_TALK = 1024 };      // FETCH: a RADIO_SET with on = 2

#pragma pack(push, 1)
struct Hello   { uint8_t proto; uint16_t can; uint32_t upS; uint16_t rttUs; uint16_t bad; char fw[16]; uint8_t build[8]; };   // build: the first bytes of its ELF's SHA-256
struct Knob    { uint16_t cw, ccw, press, hold; };
struct Welcome { uint8_t proto; uint8_t helloSeq; uint32_t upS; };
// A part describes itself, so the panel needs no change for a new one.
enum State : uint8_t { ABSENT = 0, WORKING = 1, FAULT = 2 };
struct Module  { uint8_t id, state; char name[12]; char note[40]; };
struct Value   { char key[8]; float v; char unit[6]; };
enum What : uint8_t { LIVE = 1, PHOTO = 2, RECORDING = 3, VIDEO = 4, CLIP = 5, FACES = 6 };
// A CLIP is the film for the panel's own screen: "SCL1", u16 pictures, u16 0, then of each its size and its time in ms
// (u32 both), then the pictures, JPEG 128 x 64. A VIDEO is a QuickTime file.
struct Order   { char part[12]; char what[12]; uint16_t arg; uint8_t id; };     // id: of a photo or a recording, its Shot carries it
struct Shot    { uint8_t kind, id; uint32_t size; uint16_t w, h; };
struct Ask     { uint8_t kind, id; uint32_t at; };
// The station's sound as it came, without the titles put in between. id: of the session, a new one with every station.
enum RadioIs : uint8_t { RADIO_CALLING = 0, RADIO_PLAYS = 1, RADIO_OVER = 2 };          // over: refused, or the address is no good
enum RadioText : uint8_t { RADIO_WHY = 0, RADIO_NAME = 1, RADIO_TITLE = 2, RADIO_HEAD = 3 };      // HEAD: of the HTTP answer, for a fetch
// on: 0 let it go; 1 a station, its address follows; 2 a fetch: RadioTo, then the request as it is to be sent. A fetch has
// an end and is not called again.
struct RadioSet { uint8_t id, on; };
struct RadioTo  { uint8_t ip[4]; uint16_t port; };
enum PipeIs : uint8_t { PIPE_CALLING = 0, PIPE_OPEN = 1, PIPE_OVER = 2 };
struct PipeSet { uint8_t id, on; uint16_t port; };
struct PipeAt  { uint8_t id; uint32_t at; };
struct PipeSay { uint8_t id, is; uint32_t took, to; };         // of the panel's bytes it has so many, of the server's so many have come
struct Fast     { uint32_t baud; };
struct RadioAsk { uint8_t id; uint32_t at; };
struct RadioSay { uint8_t id, is, codec, text; uint16_t kbps; uint32_t from, to; };      // the bytes it has: from..to; codec: ns32_radio::Codec
struct Net      { char ssid[33], pass[65]; };
// flags: 1 this side called (it seals as the caller), 2 the microphone is open, 4 pictures too. key: of this one talk; kept in RAM while it lasts.
// The owner's rule: a microphone and a camera open by a click of the knob on that panel and by nothing else. Flag 2 is set by that
// click alone (telex.cpp, R.mic), and the camera may send only while 2 is set: 4 without 2 sends nothing.
struct TalkSet  { uint8_t on, flags; uint8_t ip[4]; uint16_t port; uint8_t key[32]; };
struct FwOffer { uint32_t size; uint8_t sha256[32]; };
struct FwAsk   { uint32_t at; };
struct FwEnd   { uint8_t ok; char why[40]; };
// effect: lights.h; bright, speed 0..100; count: LEDs on the strip; order: 0 green first (WS2812B), 1 red first; 2 added: LED 0 is on the right.
struct Light   { uint8_t effect, r, g, b, r2, g2, b2, bright, speed, count, order; };
const uint8_t kNoMic = 4;       // in Light.order: the strip hears LIGHT_MUSIC only, not the microphone
struct LightEnv { uint8_t air; int8_t temp; uint16_t minute; uint8_t n; uint8_t rgb[72]; };      // air 0..100, 255 unknown; temp 127 unknown; minute of the day; n columns of the screen
struct LightCode { uint16_t sum; uint8_t part, parts; char text[180]; };                  // sum: of the whole text, crc16; the last piece is shorter
// FACES follows a PHOTO with its id, a moment later: the faces in it, the surest first, none as well.
const int kFacesMost = 4, kFaceDim = 512;
struct FacesHead { char magic[4]; uint8_t n, zero; uint16_t dim; };                       // "FAC1"
struct Face      { int16_t box[4]; uint8_t score, zero; int8_t print[kFaceDim]; };        // box: left, top, right, bottom, thousandths of the photo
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
  if (n > maxOf(type) || cap < n + 8) return 0;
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
      if (n > maxOf(buf_[2])) { bad++; skip(1); continue; }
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

// A moment to be kept where 0 means "never". Not `ms | 1`: that is a millisecond ahead half of the time, and the time
// since then a very big number. The Sense answered into the wrong wire every second time because of it.
inline uint32_t moment(uint32_t ms) { return ms ? ms : 1; }

// How many clicks more than last time, over the counter's wrap; a restarted XIAO begins again from 0.
inline uint16_t more(uint16_t now, uint16_t &seen) { const uint16_t d = (uint16_t)(now - seen); seen = now; return d; }
}  // namespace lnk
