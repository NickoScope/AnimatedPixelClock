#include "aac_decoder.h"
#include "ns32_aac_config.h"
#include "pvmp4audiodecoder_api.h"
#include <cstring>

namespace ns32_aac {

static constexpr size_t PAD = 64;                        // декодер читает словами и может заглянуть за конец кадра
using Ext = tPVMP4AudioDecoderExternal;
static size_t up16(size_t n) { return (n + 15) & ~size_t(15); }

size_t AacDecoder::memory() { return up16(PVMP4AudioDecoderGetMemRequirements()) + up16(sizeof(Ext)) + MAX_FRAME + PAD; }
void AacDecoder::end() {
  if (this->mem_ != nullptr) this->free_(this->mem_);
  this->mem_ = this->ext_ = nullptr; this->buf_ = nullptr; this->locked_ = false; this->header_ = 0;
}
bool AacDecoder::begin_(uint8_t object, uint8_t rate_index, uint8_t channels) {
  if (this->mem_ == nullptr && (this->mem_ = this->alloc_(memory())) == nullptr) return false;
  memset(this->mem_, 0, memory());
  this->ext_ = static_cast<uint8_t *>(this->mem_) + up16(PVMP4AudioDecoderGetMemRequirements());
  this->buf_ = static_cast<uint8_t *>(this->ext_) + up16(sizeof(Ext));
  auto *e = static_cast<Ext *>(this->ext_);
  e->outputFormat = OUTPUTFORMAT_16PCM_INTERLEAVED; e->aacPlusEnabled = 1; e->desiredChannels = 2;
  if (PVMP4AudioDecoderInitLibrary(e, this->mem_) != MP4AUDEC_SUCCESS) return false;
  uint8_t asc[2 + PAD] = {static_cast<uint8_t>(object << 3 | rate_index >> 1), static_cast<uint8_t>(rate_index << 7 | channels << 3)};
  e->pInputBuffer = asc; e->inputBufferCurrentLength = 2; e->inputBufferMaxLength = 0; e->inputBufferUsedLength = 0; e->remainderBits = 0;
  if (PVMP4AudioDecoderConfig(e, this->mem_) != MP4AUDEC_SUCCESS) return false;
  this->count_ = 0; this->factor_ = 2; this->profile_ = "AAC"; this->rate_ = 0;
  return true;
}

// Заголовок ADTS: 7 байт или 9 с CRC. Возвращает длину кадра, 0 = это не заголовок.
static size_t header(const uint8_t *p, size_t &head) {
  if (p[0] != 0xFF || (p[1] & 0xF6) != 0xF0 || (p[2] >> 2 & 15) > 12) return 0;
  head = p[1] & 1 ? 7 : 9;
  const size_t len = (size_t(p[3] & 3) << 11) | (size_t(p[4]) << 3) | (p[5] >> 5);
  return len > head && len - head <= AacDecoder::MAX_FRAME ? len : 0;
}
static uint32_t key(const uint8_t *p) { return uint32_t(p[1]) << 16 | uint32_t(p[2] & 0xFD) << 8 | (p[3] & 0xC0); }   // то, что не меняется от кадра к кадру

AacDecoder::Result AacDecoder::decode(const uint8_t *in, size_t n, size_t &used, int16_t *out, size_t &frames) {
  used = 0; frames = 0;
  size_t at = 0, head = 0, len = 0, h2;
  for (;; at++) {
    if (at + 7 > n) { used = at; if (at) this->locked_ = false; return at ? SKIPPED : MORE; }
    if ((len = header(in + at, head)) == 0) continue;
    if (this->locked_ && at == 0 && key(in) == this->header_) break;
    if (at + len + 7 > n) { used = at; return at ? SKIPPED : MORE; }     // поток ещё не пойман: заголовку верим, если следом такой же
    if (header(in + at + len, h2) != 0 && key(in + at) == key(in + at + len)) break;
  }
  if (at) { used = at; this->locked_ = false; return SKIPPED; }
  if (n < len) return MORE;
  const uint8_t object = (in[2] >> 6) + 1, index = in[2] >> 2 & 15, channels = (in[2] & 1) << 2 | in[3] >> 6;
  used = len;
  if ((object != 2 && object != 4) || channels > 2) return UNSUPPORTED;  // Main, SSR и 5.1 радиостанции не используют
  if (this->mem_ == nullptr || key(in) != this->header_) {
    if (!this->begin_(object, index, channels)) { const bool memory = this->mem_ == nullptr; this->end(); return memory ? NO_MEMORY : UNSUPPORTED; }
    this->header_ = key(in);
  }
  this->locked_ = true;
  auto *e = static_cast<Ext *>(this->ext_);
  const size_t body = len - head;
  memcpy(this->buf_, in + head, body); memset(this->buf_ + body, 0, PAD);
#ifdef NS32_AAC_TEST_SPLIT                                // проверка на компьютере: чтение дальше запаса видно сразу
  struct Exact { uint8_t *p; ~Exact() { delete[] p; } } exact{new uint8_t[body + PAD]};
  memcpy(exact.p, this->buf_, body + PAD); this->buf_ = exact.p;
#endif
  e->pInputBuffer = this->buf_; e->inputBufferCurrentLength = static_cast<Int>(body); e->inputBufferMaxLength = 0; e->inputBufferUsedLength = 0; e->remainderBits = 0;
  e->pOutputBuffer = out; e->pOutputBuffer_plus = out + 2048; e->repositionFlag = false;
  const Int err = PVMP4AudioDecodeFrame(e, this->mem_);
#ifdef NS32_AAC_TEST_SPLIT
  this->buf_ = static_cast<uint8_t *>(this->ext_) + up16(sizeof(Ext));
#endif
  if (err != MP4AUDEC_SUCCESS || e->frameLength <= 0 || e->frameLength > 1024) { this->errors_++; return SKIPPED; }
  if (this->count_ < 3) {                                // AAC+ объявляет себя только внутри первых кадров
    this->count_++;
    if (this->count_ == 1) this->factor_ = e->aacPlusUpsamplingFactor;
    const int x = e->extendedAudioObjectType;
    if (this->count_ == 2 && (x == 2 || x == 4 || this->factor_ == 1)) e->aacPlusEnabled = 0;
    this->profile_ = x == 29 ? "AAC+ v2" : x == 5 ? "AAC+" : "AAC";
  }
  this->rate_ = e->samplingRate;
  frames = size_t(e->frameLength) * (this->factor_ == 2 ? 2 : 1);
  return PCM;
}

}  // namespace ns32_aac
