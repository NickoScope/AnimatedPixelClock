// ============================================================
// snd_stream.h - compressed bytes in, stereo 48 kHz out
// ============================================================
// A radio station, a file or Music Assistant's stream, whatever it is packed
// in: MP3 (OpenCORE, lib/micro_mp3), AAC and HE-AAC (PacketVideo, lib/pvaac),
// FLAC (lib/micro_flac: what Music Assistant sends unless told otherwise),
// WAV or bare 16-bit PCM. Always two channels, brought to 48 kHz by a 16-tap
// windowed sinc: the loudspeaker is one, but oscilloscope music is a picture,
// x on the left and y on the right, and only the last step mixes them.
// No ESP and no network here: tools/sound/ runs it on the Mac.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "byte_ring.h"

enum SndFormat : uint8_t { SND_AUTO, SND_MP3, SND_AAC, SND_FLAC, SND_WAV, SND_PCM_LE, SND_PCM_BE };

class SndStream {
 public:
  typedef void *(*Alloc)(size_t);            // PSRAM on the panel; memory comes zeroed
  typedef void (*Free)(void *);
  SndStream(Alloc a, Free f) : alloc_(a), free_(f) {}
  ~SndStream() { close(); }
  SndStream(const SndStream &) = delete;
  SndStream &operator=(const SndStream &) = delete;

  // From now on the bytes come out of in. rate and channels matter for bare PCM only.
  bool open(ns32_radio::ByteRing *in, SndFormat f, uint32_t rate = 48000, uint8_t channels = 2);
  void close();
  // n stereo frames at 48 kHz into out (L R L R); fewer when the bytes ran out. last: no more bytes will come.
  int pull(float *out, int n, bool last);
  bool isOpen() const { return in_ != nullptr; }
  bool bad() const { return bad_; }          // cannot be played: why() says it
  const char *why() const { return why_; }
  uint32_t rate() const { return rate_; }
  uint32_t kbps() const { return kbps_; }
  const char *codec() const;
  uint64_t played() const { return made_; }  // 48 kHz frames given out since open()

 private:
  static const int TAPS = 16, PHASES = 64, IN = 8192, PCM = 4608, HOLD = PCM + 2 * TAPS;   // 4608: the longest FLAC block of a 48 kHz subset stream
  void fill();
  void eat(size_t n);
  bool decode(bool last);                    // one frame more in hold_; false: needs bytes, or the end
  float *room(int &frames);                  // where that many frames go in hold_
  bool put(const int16_t *pcm, int frames, int channels);
  bool detect(bool last);
  bool wavHead(bool last);
  void setRate(uint32_t r);
  bool fail(const char *why) { bad_ = true; why_ = why; return false; }

  Alloc alloc_;
  Free free_;
  ns32_radio::ByteRing *in_ = nullptr;
  uint8_t *buf_ = nullptr;                   // the unread bytes in one piece
  size_t have_ = 0;
  int16_t *pcm_ = nullptr;
  float *hold_ = nullptr, *taps_ = nullptr;  // decoded and not yet resampled; the filter
  int held_ = 0;
  uint64_t pos_ = 0, step_ = 0;              // Q32, in decoded samples
  uint32_t rate_ = 0, kbps_ = 0, tapsFor_ = 0;
  uint64_t made_ = 0;
  uint8_t ch_ = 2;
  SndFormat fmt_ = SND_AUTO;
  void *dec_ = nullptr;                      // Mp3Decoder, AacDecoder or FLACDecoder
  bool bad_ = false;
  const char *why_ = "";
};
