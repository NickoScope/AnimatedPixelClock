// Чтение и запись Standard MIDI File (форматы 0/1, PPQ и SMPTE).
#pragma once
#include "midi_types.h"

namespace ns32_synth {

class SmfPlayer {
 public:
  ~SmfPlayer();
  // take=true: забирает буфер (освободит mem_free) даже при ошибке;
  // take=false: данные живут во flash прошивки, копия не делается.
  bool load(const uint8_t* data, size_t len, float sampleRate, bool take);
  void rewind();
  void seek(float seconds, MidiSink& out);       // состояние каналов восстанавливается
  // Отдать все события, время которых наступило.
  void fire(MidiSink& out);
  // Сколько кадров можно рендерить до следующего события (1..maxN).
  int  framesToNext(int maxN) const;
  void advance(int frames) { pos_ += frames * speed_; }
  void setSpeed(float s) { speed_ = s < 0.1f ? 0.1f : s > 4 ? 4 : s; }
  bool finished() const { return done_; }
  float position() const { return (float)(pos_ / sr_); }
  float duration() const { return dur_; }
  const char* error() const { return err_; }
 private:
  struct Track { const uint8_t *start, *p, *end; uint32_t tick; uint8_t run; bool done; };
  static uint32_t vlq(const uint8_t*& p, const uint8_t* end);
  Track* nextTrack();
  void step(Track& t, MidiSink* out);
  void setTempo(uint32_t us);
  uint8_t* data_ = nullptr;     // только если буфер наш
  std::vector<Track> tr_;
  Track* cur_ = nullptr;
  float sr_ = 44100, dur_ = 0; double speed_ = 1;
  uint16_t div_ = 480;
  uint32_t tick_ = 0;
  double spt_ = 1, nextAt_ = 0, tickAt_ = 0, pos_ = 0;
  bool done_ = true;
  const char* err_ = "";
};

// События (по возрастанию tick) -> файл .mid формата 0.
PsVec<uint8_t> smfWrite(const PsVec<MidiEvent>& ev, uint16_t ppq);
}  // namespace ns32_synth
