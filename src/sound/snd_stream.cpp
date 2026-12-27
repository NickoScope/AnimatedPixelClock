#include "snd_stream.h"
#if defined(SOUND_ENABLED) || !defined(ARDUINO)
#ifdef __XTENSA__
#pragma GCC optimize("O3")                 // the firmware is built for size; this runs 48000 times a second
#endif
#include <math.h>
#include <string.h>
#include <new>
#include "radio_proto.h"
#include <aac_decoder.h>
#include <micro_mp3/mp3_decoder.h>
#ifndef MICRO_FLAC_DISABLE_OGG
#define MICRO_FLAC_DISABLE_OGG            // as lib/micro_flac is built: the class must look the same here
#endif
#include <micro_flac/flac_decoder.h>

using micro_mp3::Mp3Decoder;
using ns32_aac::AacDecoder;
using micro_flac::FLACDecoder;

bool SndStream::open(ns32_radio::ByteRing *in, SndFormat f, uint32_t rate, uint8_t channels) {
  close();
  buf_ = (uint8_t *)alloc_(IN);
  pcm_ = (int16_t *)alloc_(PCM * 2 * sizeof(int32_t));
  hold_ = (float *)alloc_(HOLD * 2 * sizeof(float));
  taps_ = (float *)alloc_((PHASES + 1) * TAPS * sizeof(float));
  if (!buf_ || !pcm_ || !hold_ || !taps_) { close(); return fail("no memory for the stream"); }
  in_ = in; fmt_ = f; ch_ = channels == 1 ? 1 : 2;
  bad_ = false; why_ = ""; have_ = 0; made_ = 0; kbps_ = 0; rate_ = 0; tapsFor_ = 0; pos_ = 0;
  held_ = TAPS / 2;                          // silence before the first sample: the filter's left half
  memset(hold_, 0, HOLD * 2 * sizeof(float));
  if (f == SND_PCM_LE || f == SND_PCM_BE) { setRate(rate); kbps_ = rate * ch_ * 16 / 1000; }
  return true;
}

void SndStream::close() {
  if (dec_) {
    if (fmt_ == SND_MP3) { ((Mp3Decoder *)dec_)->~Mp3Decoder(); free_(dec_); }
    if (fmt_ == SND_AAC) { ((AacDecoder *)dec_)->~AacDecoder(); free_(dec_); }
    if (fmt_ == SND_FLAC) { ((FLACDecoder *)dec_)->~FLACDecoder(); free_(dec_); }
    dec_ = nullptr;
  }
  if (buf_) free_(buf_);
  if (pcm_) free_(pcm_);
  if (hold_) free_(hold_);
  if (taps_) free_(taps_);
  buf_ = nullptr; pcm_ = nullptr; hold_ = nullptr; taps_ = nullptr; in_ = nullptr;
}

const char *SndStream::codec() const {
  if (fmt_ == SND_AAC && dec_) return ((AacDecoder *)dec_)->profile();
  return fmt_ == SND_MP3 ? "MP3" : fmt_ == SND_AUTO ? "" : fmt_ == SND_WAV ? "WAV" : fmt_ == SND_AAC ? "AAC" : fmt_ == SND_FLAC ? "FLAC" : "PCM";
}

void SndStream::fill() { have_ += in_->read(buf_ + have_, IN - have_); }
void SndStream::eat(size_t n) {
  if (n > have_) n = have_;
  have_ -= n;
  memmove(buf_, buf_ + n, have_);
}

// The filter for this rate: a Blackman-windowed sinc, cut a little under the
// lower of the two Nyquist limits, 64 phases, interpolated between them.
void SndStream::setRate(uint32_t r) {
  if (r < 7000) r = 7000;
  if (r > 200000) r = 200000;
  rate_ = r;
  step_ = ((uint64_t)r << 32) / 48000u;
  if (tapsFor_ == r) return;
  tapsFor_ = r;
  const float pi = 3.14159265f, cut = (r > 48000 ? 48000.f / r : 1.f) * .92f;
  for (int p = 0; p <= PHASES; p++) {
    float sum = 0;
    for (int i = 0; i < TAPS; i++) {
      const float x = i - (TAPS / 2 - 1) - (float)p / PHASES, t = (x + TAPS / 2) / TAPS;
      const float w = t <= 0 || t >= 1 ? 0 : .42f - .5f * cosf(2 * pi * t) + .08f * cosf(4 * pi * t);
      const float a = pi * x * cut;
      taps_[p * TAPS + i] = w * (fabsf(a) < 1e-5f ? 1.f : sinf(a) / a);
      sum += taps_[p * TAPS + i];
    }
    for (int i = 0; i < TAPS; i++) taps_[p * TAPS + i] /= sum;
  }
}

float *SndStream::room(int &frames) {
  // what the resampler is done with goes first
  const int gone = (int)(pos_ >> 32);
  if (gone > 0) {
    held_ -= gone;
    memmove(hold_, hold_ + 2 * gone, held_ * 2 * sizeof(float));
    pos_ &= 0xFFFFFFFFu;
  }
  if (frames > HOLD - held_) frames = HOLD - held_;
  float *h = hold_ + 2 * held_;
  held_ += frames;
  return h;
}
bool SndStream::put(const int16_t *pcm, int frames, int channels) {
  float *h = room(frames);
  if (channels == 2) for (int i = 0; i < 2 * frames; i++) h[i] = pcm[i] * (1.f / 32768);
  else for (int i = 0; i < frames; i++) h[2 * i] = h[2 * i + 1] = pcm[i] * (1.f / 32768);
  return true;
}

bool SndStream::detect(bool last) {
  fill();
  if (have_ < 4 || (have_ < 4096 && !last)) return false;
  if (!memcmp(buf_, "RIFF", 4)) { fmt_ = SND_WAV; return true; }
  if (!memcmp(buf_, "fLaC", 4)) { fmt_ = SND_FLAC; return true; }
  if (!memcmp(buf_, "OggS", 4)) return fail("Ogg is not supported");
  const ns32_radio::Codec c = ns32_radio::codec_by_bytes(buf_, have_);
  if (c == ns32_radio::CODEC_NONE) return fail("neither MP3 nor AAC");
  fmt_ = c == ns32_radio::CODEC_AAC ? SND_AAC : SND_MP3;
  return true;
}

// RIFF: the chunks up to "data"; from there on it is bare PCM.
bool SndStream::wavHead(bool last) {
  fill();
  size_t at = 12;
  uint32_t rate = 0, bits = 0, ch = 0;
  for (;;) {
    if (at + 8 > have_) return last || have_ >= IN ? fail("a WAV without sound") : false;
    const uint8_t *c = buf_ + at;
    const uint32_t len = c[4] | c[5] << 8 | c[6] << 16 | (uint32_t)c[7] << 24;
    if (!memcmp(c, "data", 4)) break;
    if (!memcmp(c, "fmt ", 4) && at + 24 <= have_) {
      const int kind = c[8] | c[9] << 8;
      ch = c[10] | c[11] << 8; rate = c[12] | c[13] << 8 | c[14] << 16 | (uint32_t)c[15] << 24; bits = c[22] | c[23] << 8;
      if (kind != 1 && kind != 0xFFFE) return fail("a WAV that is not PCM");
    }
    if (len > IN) return fail("a WAV with a long header");
    at += 8 + len + (len & 1);
  }
  if (bits != 16 || ch < 1 || ch > 2 || !rate) return fail("only 16-bit WAV, mono or stereo");
  eat(at + 8);
  ch_ = (uint8_t)ch; fmt_ = SND_PCM_LE; setRate(rate); kbps_ = rate * ch * 16 / 1000;
  return true;
}

bool SndStream::decode(bool last) {
  if (bad_) return false;
  if (fmt_ == SND_AUTO && !detect(last)) return false;
  if (fmt_ == SND_WAV && !wavHead(last)) return false;
  fill();
  if (fmt_ == SND_PCM_LE || fmt_ == SND_PCM_BE) {
    const int size = 2 * ch_;
    int n = (int)(have_ / size);
    if (n > 1024) n = 1024;
    if (!n) return false;
    if (fmt_ == SND_PCM_LE) memcpy(pcm_, buf_, n * size);
    else for (int i = 0; i < n * ch_; i++) pcm_[i] = (int16_t)(buf_[2 * i] << 8 | buf_[2 * i + 1]);
    eat(n * size);
    return put(pcm_, n, ch_);
  }
  if (!dec_) {
    void *m = alloc_(fmt_ == SND_MP3 ? sizeof(Mp3Decoder) : fmt_ == SND_FLAC ? sizeof(FLACDecoder) : sizeof(AacDecoder));
    if (!m) return fail("no memory for the decoder");
    if (fmt_ == SND_MP3) dec_ = new (m) Mp3Decoder();
    else if (fmt_ == SND_FLAC) dec_ = new (m) FLACDecoder();
    else dec_ = new (m) AacDecoder(alloc_, free_);
  }
  for (int tries = 0; tries < 64; tries++) {  // rubbish between frames is stepped over, a little at a time
    if (!have_) return false;
    if (fmt_ == SND_MP3) {
      Mp3Decoder *d = (Mp3Decoder *)dec_;
      size_t used = 0, made = 0;
      const micro_mp3::Mp3Result r = d->decode(buf_, have_, (uint8_t *)pcm_, micro_mp3::MP3_MIN_OUTPUT_BUFFER_BYTES, used, made);
      eat(used);
      if (r == micro_mp3::MP3_ALLOCATION_FAILED) return fail("no memory for the decoder");
      if (made) {
        kbps_ = d->get_bitrate();
        if (d->get_sample_rate() != rate_) setRate(d->get_sample_rate());
        return put(pcm_, (int)made, d->get_channels());
      }
      if (r == micro_mp3::MP3_NEED_MORE_DATA && !used) return false;
      if (r == micro_mp3::MP3_NEED_MORE_DATA) fill();
    } else if (fmt_ == SND_FLAC) {
      FLACDecoder *d = (FLACDecoder *)dec_;
      size_t used = 0, made = 0;
      const micro_flac::FLACDecoderResult r = d->decode(buf_, have_, (int32_t *)pcm_, PCM * 2, used, made);
      eat(used);
      const micro_flac::FLACStreamInfo &si = d->get_stream_info();
      if (r == micro_flac::FLAC_DECODER_HEADER_READY) {
        if (si.num_channels() > 2) return fail("FLAC with more than two channels");
        if (si.max_block_size() > PCM) return fail("FLAC with blocks too long");
        setRate(si.sample_rate());
        kbps_ = si.sample_rate() * si.num_channels() * si.bits_per_sample() / 1000;
        fill();
        continue;
      }
      if (made) {
        int n = (int)(made / si.num_channels());   // it counts the samples of all channels
        const int32_t *s = (const int32_t *)pcm_;
        float *h = room(n);
        if (si.num_channels() == 2) for (int i = 0; i < 2 * n; i++) h[i] = s[i] * (1.f / 2147483648.f);
        else for (int i = 0; i < n; i++) h[2 * i] = h[2 * i + 1] = s[i] * (1.f / 2147483648.f);
        return true;
      }
      if (r == micro_flac::FLAC_DECODER_ERROR_MEMORY_ALLOCATION) return fail("no memory for the decoder");
      if (r == micro_flac::FLAC_DECODER_END_OF_STREAM) return false;
      if (r < 0 && !si.is_valid()) return fail("a FLAC that does not begin as one");
      if (r < 0 && !used) eat(1);
      if (r == micro_flac::FLAC_DECODER_NEED_MORE_DATA && !used) return false;
      fill();
    } else {
      AacDecoder *d = (AacDecoder *)dec_;
      if (have_ < AacDecoder::MIN_INPUT && !last) return false;
      size_t used = 0, made = 0;
      const AacDecoder::Result r = d->decode(buf_, have_, used, pcm_, made);
      eat(used);
      if (r == AacDecoder::NO_MEMORY) return fail("no memory for the decoder");
      if (r == AacDecoder::UNSUPPORTED) return fail("this kind of AAC is not supported");
      if (r == AacDecoder::PCM && made) {
        if (d->rate() != rate_) setRate(d->rate());
        return put(pcm_, (int)made, 2);
      }
      if (r == AacDecoder::MORE && !used) return false;
      fill();
    }
  }
  return true;                               // still looking: the caller comes back
}

int SndStream::pull(float *out, int n, bool last) {
  if (!in_ || bad_) return 0;
  int k = 0, idle = 0;
  while (k < n) {
    while (k < n && rate_ && (int)(pos_ >> 32) + TAPS <= held_) {
      const float *h = hold_ + 2 * (pos_ >> 32);
      if (rate_ == 48000 && !(uint32_t)pos_) { out[2 * k] = h[TAPS - 2]; out[2 * k + 1] = h[TAPS - 1]; k++; }
      else {
        const uint32_t f = (uint32_t)pos_;
        const float *a = taps_ + (f >> 26) * TAPS, *b = a + TAPS;
        const float m = (f & 0x3FFFFFF) * (1.f / 67108864.f);
        float l = 0, r = 0;
        for (int i = 0; i < TAPS; i++) { const float c = a[i] + (b[i] - a[i]) * m; l += h[2 * i] * c; r += h[2 * i + 1] * c; }
        out[2 * k] = l; out[2 * k + 1] = r; k++;
      }
      pos_ += step_;
    }
    if (k >= n) break;
    const int before = held_;
    if (!decode(last)) break;
    if (held_ == before && ++idle > 4) break;
  }
  made_ += k;
  return k;
}
#endif
