// ns32_aac — AAC, AAC+ и AAC+ v2 из потока ADTS (ADD-100). Без ESPHome и FreeRTOS, проверяется на компьютере.
// Внутри декодер PacketVideo из Android (Apache 2.0, см. NOTICE).
#pragma once
#include <cstddef>
#include <cstdint>

namespace ns32_aac {

class AacDecoder {
 public:
  static constexpr size_t MAX_FRAME = 2048;              // байт сжатого кадра: стандарт даёт до 1536 на два канала
  static constexpr size_t MIN_INPUT = 2 * MAX_FRAME + 32;  // столько подряд байт достаточно, чтобы поймать начало потока
  static constexpr size_t MAX_OUT = 2048;                // отсчётов на канал за вызов, всегда стерео
  enum Result : uint8_t { MORE, PCM, SKIPPED, UNSUPPORTED, NO_MEMORY };
  using Alloc = void *(*)(size_t);
  using Free = void (*)(void *);
  AacDecoder(Alloc a, Free f) : alloc_(a), free_(f) {}
  ~AacDecoder() { this->end(); }
  AacDecoder(const AacDecoder &) = delete;
  void end();
  // in/n — начало непрочитанного. used — сколько байт больше не нужны. PCM: в out лежит frames стереоотсчётов.
  // MORE — мало данных; SKIPPED — пропущен мусор или битый кадр, можно продолжать.
  Result decode(const uint8_t *in, size_t n, size_t &used, int16_t *out, size_t &frames);
  uint32_t rate() const { return this->rate_; }          // частота на выходе, с учётом AAC+
  const char *profile() const { return this->profile_; } // "AAC", "AAC+", "AAC+ v2"
  uint32_t errors() const { return this->errors_; }
  static size_t memory();                                // байт на один декодер

 protected:
  bool begin_(uint8_t object, uint8_t rate_index, uint8_t channels);
  Alloc alloc_;
  Free free_;
  void *mem_{nullptr}, *ext_{nullptr};
  uint8_t *buf_{nullptr};
  uint32_t rate_{0}, errors_{0}, header_{0};
  uint8_t count_{0};
  bool locked_{false};
  int factor_{2};
  const char *profile_{"AAC"};
};

}  // namespace ns32_aac
