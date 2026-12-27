// Реверберация (4 гребёнки + 2 фазовых звена на канал) и мягкий ограничитель.
#pragma once

namespace ns32_synth {
class Effects {
 public:
  bool begin(float sampleRate);
  ~Effects();
  void process(float* lr, int n);
  void setReverb(float amount) { wet_ = amount; }     // 0..1
 private:
  struct Line { float* b; int len, i; float lp; };
  Line c_[2][4], a_[2][2]; float* mem_ = nullptr; float wet_ = .25f;
};
}  // namespace ns32_synth
