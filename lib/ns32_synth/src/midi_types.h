#pragma once
#include <cstddef>
#include <cstdint>
#include "mem.h"

namespace ns32_synth {

// Приёмник канальных MIDI-сообщений: им может быть движок, запись, MIDI OUT.
struct MidiSink {
  virtual ~MidiSink() {}
  virtual void midi(uint8_t status, uint8_t d1, uint8_t d2) = 0;
};

// Звуковой движок: добавляет n (<=128) кадров в стереобуфер L,R,L,R...
struct SoundEngine : MidiSink {
  virtual void render(float* lr, int n, float* room = nullptr) = 0;      // room: моно, что уходит в реверберацию
  virtual void silence() = 0;           // немедленная тишина и сброс каналов
  virtual int  activeVoices() const = 0;
  virtual void shedVoice() {}           // снять самый тихий голос (защита от перегрузки CPU)
};

struct MidiEvent { uint32_t tick; uint8_t st, d1, d2; uint32_t tempoUs; };  // tempoUs!=0: смена темпа

inline int midiDataLen(uint8_t st) { uint8_t h = st & 0xF0; return (h == 0xC0 || h == 0xD0) ? 1 : 2; }

// Разбор последовательного потока MIDI (UART) с running status.
class MidiStreamParser {
 public:
  void feed(uint8_t b, MidiSink& out) {
    if (b >= 0xF8) return;                       // real-time
    if (b & 0x80) { st_ = b < 0xF0 ? b : 0; have_ = 0; return; }
    if (!st_) return;                            // данные SysEx и т.п.
    d_[have_++] = b;
    if (have_ >= midiDataLen(st_)) { out.midi(st_, d_[0], have_ > 1 ? d_[1] : 0); have_ = 0; }
  }
 private:
  uint8_t st_ = 0, have_ = 0, d_[2] = {0, 0};
};
}  // namespace ns32_synth
