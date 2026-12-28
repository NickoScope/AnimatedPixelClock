// Встроенный синтезатор: 16 каналов GM, не требует файлов сэмплов.
// Щипок = струна: линия задержки, что гасит себя сама (Карплюс и Стронг, 1983; Яффе и Смит).
// Остальное: голос = 2 осциллятора (или FM) + резонансный ФНЧ + 2 огибающие + вибрато.
#pragma once
#include "midi_types.h"
#include "samples.h"

namespace ns32_synth {

struct Patch;

class GmEngine : public SoundEngine {
 public:
  bool begin(float sampleRate, int voices);     // память выделяется один раз здесь
  ~GmEngine();
  void midi(uint8_t st, uint8_t d1, uint8_t d2) override;
  void render(float* lr, int n, float* room = nullptr) override;
  void silence() override;
  // Банк записей (samples.h). Память остаётся у хозяина и живёт дольше движка; без банка всё считается, как раньше.
  bool bank(const uint8_t* p, size_t n) { SampleBank b; if (!b.open(p, n)) return false; bank_ = b; return true; }
  // Инструмент с карты вместо программы prog (0..127); p = nullptr убирает. Возвращает прежнюю память: её больше никто не читает.
  bool ownRecording(int prog) const;            // этот инструмент записан в самом наборе: с карты он не нужен
  const uint8_t* instrument(int prog, const uint8_t* p, size_t n);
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
    float rate;                                 // своё вибрато у каждого голоса, Гц: группа не качается вся разом
    const Sample* smp; const int8_t* pcm; float frac;                             // запись: какая, где лежит, доля отсчёта (место в at)
    int at; float lp, dly;                      // струна: куда пишем, её фильтр, длина сейчас
    float rel, own, open;                       // у записи: отпускание, своё вибрато, яркость
    float slide, slideK, drift;                 // скольжение от прошлой ноты и своя малая расстройка, центы
    float panL, panR, out;                      // out: текущая громкость (для кражи)
    float nTone, nNoise, nLP, nHP, toneK, noiseK, sweep, sweepK;  // ударные
  };
  struct Channel {
    uint8_t prog, vol, expr, pan, mod, rpnL, rpnM, porta, room, last; bool sus, glide;      // last: прошлая клавиша, 255 нет
    float bright;                               // во сколько раз выше срез фильтра
    float bend, range, panL, panR;
  };
  Voice* alloc();
  void noteOn(int ch, int key, int vel);
  void noteOff(int ch, int key);
  void resetCh(Channel& c);
  void drumOn(Voice& v, int key, float vel);
  void renderVoice(Voice& v, float* lr, int n, float* room);
  void sampled(Voice& v, const Sample& s, int vel);
  void pluck(Voice& v, int vel, float bright);
  static const int CHUNK = 64;                  // громкость, высота и фильтр пересчитываются раз в 1,3 мс
  static const int STRING = 1280;               // 38 Гц
  float* str_ = nullptr;                        // PSRAM: по струне на голос
  SampleBank bank_;
  static const int EXTRA = 12;
  struct { int prog; SampleBank b; } extra_[EXTRA] = {};
  Voice* v_ = nullptr; int nv_ = 0, active_ = 0;
  Channel ch_[16];
  float sr_ = 44100, isr_ = 1.f / 44100;
  uint32_t clock_ = 0, rng_ = 0x12345678;
};
}  // namespace ns32_synth
