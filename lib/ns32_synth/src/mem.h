// Память модуля. На узле AUDIO включён CONFIG_SPIRAM_USE_CAPS_ALLOC: обычный malloc
// НИКОГДА не отдаёт PSRAM. Всё крупное обязано просить её явно, иначе съест внутреннюю RAM.
#pragma once
#include <cstdlib>
#include <cstring>
#include <vector>
#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

namespace ns32_synth {

inline void *psram_calloc(size_t n) {
#ifdef ESP_PLATFORM
  return heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
  return calloc(1, n);
#endif
}
inline void *internal_calloc(size_t n) {
#ifdef ESP_PLATFORM
  return heap_caps_calloc(1, n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#else
  return calloc(1, n);
#endif
}
inline void mem_free(void *p) { free(p); }  // в IDF free() одинаков для обеих памятей
inline size_t psram_largest() {
#ifdef ESP_PLATFORM
  return heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
#else
  return 8u << 20;
#endif
}

// std::vector в PSRAM. Исключений в прошивке нет, нехватка памяти = abort(),
// поэтому перед разбором текста проверяется psram_largest().
template<typename T> struct PsAlloc {
  using value_type = T;
  PsAlloc() = default;
  template<typename U> PsAlloc(const PsAlloc<U> &) {}
  T *allocate(size_t n) {
    T *p = static_cast<T *>(psram_calloc(n * sizeof(T)));
    if (p == nullptr) abort();
    return p;
  }
  void deallocate(T *p, size_t) { mem_free(p); }
  template<typename U> bool operator==(const PsAlloc<U> &) const { return true; }
  template<typename U> bool operator!=(const PsAlloc<U> &) const { return false; }
};
template<typename T> using PsVec = std::vector<T, PsAlloc<T>>;

}  // namespace ns32_synth
