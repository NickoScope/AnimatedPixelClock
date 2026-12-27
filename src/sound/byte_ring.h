// Кольцо байтов: один пишет, один читает, замков нет. Память даёт владелец (PSRAM).
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace ns32_radio {
class ByteRing {
 public:
  void init(uint8_t *mem, size_t size) { this->mem_ = mem; this->size_ = size; this->clear(); }
  void clear() { this->in_ = 0; this->out_ = 0; }                                             // только когда обе стороны стоят
  size_t size() const { return this->size_; }
  size_t used() const { return this->in_.load(std::memory_order_acquire) - this->out_.load(std::memory_order_acquire); }
  size_t room() const { return this->size_ - this->used(); }
  size_t write(const uint8_t *p, size_t n) {
    const uint32_t in = this->in_.load(std::memory_order_relaxed); const size_t r = this->room(); if (n > r) n = r;
    const size_t at = in % this->size_, a = n < this->size_ - at ? n : this->size_ - at;
    memcpy(this->mem_ + at, p, a); memcpy(this->mem_, p + a, n - a);
    this->in_.store(in + n, std::memory_order_release); return n;
  }
  size_t read(uint8_t *p, size_t n) {
    const uint32_t out = this->out_.load(std::memory_order_relaxed); const size_t u = this->used(); if (n > u) n = u;
    const size_t at = out % this->size_, a = n < this->size_ - at ? n : this->size_ - at;
    memcpy(p, this->mem_ + at, a); memcpy(p + a, this->mem_, n - a);
    this->out_.store(out + n, std::memory_order_release); return n;
  }
 protected:
  uint8_t *mem_{nullptr};
  size_t size_{0};                                                                             // степень двойки: счётчики переполняются без разрыва
  std::atomic<uint32_t> in_{0}, out_{0};
};
}  // namespace ns32_radio
