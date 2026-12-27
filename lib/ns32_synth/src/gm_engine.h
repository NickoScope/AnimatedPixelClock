// Встроенный синтезатор: 16 каналов GM, не требует файлов сэмплов.
// Голос = 2 осциллятора (или FM) + резонансный ФНЧ + 2 огибающие + вибрато.
#pragma once
#include "midi_types.h"

namespace ns32_synth {

struct Patch;

class GmEngine : public SoundEngine {
 public:
  bool begin(float sampleRate, int voices);     // память выделяется один раз здесь
  ~GmEngine();
  void midi(uint8_t st, uint8_t d1, uint8_t d2) override;
  void render(float* lr, int n) override;
  void silence() override;
  int  activeVoices() const override { return active_; }
  void shedVoice() override;
 private:
  enum Stage : uint8_t { OFF, ATTACK, DECAY, RELEASE, KILL };
  struct Voice {
    Stage stage; uint8_t ch, key; bool held, drum;
    const Patch* p; uint32_t age;
    float ph1, ph2, base, inc1, inc2;           // фазы 0..1, частота в Гц
    float env, gain, relK;                      // громкость
    float fenv, fmenv, cut, ic1, ic2;           // фильтр
    float lfo, t;                               // вибрато, время от начала
    float panL, panR, out;                      // out: текущая громкость (для кражи)
    float nTone, nNoise, nLP, nHP, toneK, noiseK, sweep, sweepK;  // ударные
  };
  struct Channel {
    uint8_t prog, vol, expr, pan, mod, rpnL, rpnM; bool sus;
    float bend, range, panL, panR;
  };
  Voice* alloc();
  void noteOn(int ch, int key, int vel);
  void noteOff(int ch, int key);
  void resetCh(Channel& c);
  void drumOn(Voice& v, int key, float vel);
  void renderVoice(Voice& v, float* lr, int n);
  Voice* v_ = nullptr; int nv_ = 0, active_ = 0;
  Channel ch_[16];
  float sr_ = 44100, isr_ = 1.f / 44100;
  uint32_t clock_ = 0, rng_ = 0x12345678;
};
}  // namespace ns32_synth
