// Реверберация (4 гребёнки + 2 фазовых звена на канал) и мягкий ограничитель.
#pragma once

namespace ns32_synth {
class Effects {
 public:
  bool begin(float sampleRate);
  ~Effects();
  void process(float* lr, int n, const float* room = nullptr);      // room: что в неё входит; nullptr: всё
  void setReverb(float amount) { wet_ = amount; }     // 0..1
 private:
  struct Line { float* b; int len, i; float lp; };
  Line c_[2][4], a_[2][2]; float* mem_ = nullptr; float wet_ = .25f; float* pre_ = nullptr; int preN_ = 0, preI_ = 0; float hp_ = 0, hk_ = 0, half_ = 0, was_[2] = {0, 0}, now_[2] = {0, 0}; bool odd_ = false;
};
}  // namespace ns32_synth
