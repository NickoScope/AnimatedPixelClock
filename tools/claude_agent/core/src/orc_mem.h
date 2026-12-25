// orc_mem.h: память агента. Все большие данные берутся из одного пула с пределом.
// На MAIN raw_* = heap_caps_malloc/realloc/free(MALLOC_CAP_SPIRAM), на ПК malloc.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace orc {

struct RawHeap {
    void *(*alloc)(size_t);
    void *(*resize)(void *, size_t);
    void  (*release)(void *);
};

// Используется только из задачи агента, поэтому замка внутри нет.
class MemPool {
public:
    MemPool(const RawHeap &h, size_t limit) : h_(h), limit_(limit), used_(0), peak_(0), count_(0) {}
    void *allocate(size_t n);
    void deallocate(void *p);
    void *reallocate(void *p, size_t n);
    size_t used() const { return used_; }
    size_t peak() const { return peak_; }
    size_t blocks() const { return count_; }
    size_t limit() const { return limit_; }
    void reset_peak() { peak_ = used_; }
private:
    RawHeap h_;
    size_t limit_, used_, peak_, count_;
};

// Растущий буфер. После нехватки памяти bad() остаётся true до clear(),
// поэтому проверять можно один раз в конце сборки.
class Buf {
public:
    explicit Buf(MemPool &m, size_t cap_limit = (size_t)-1)
        : m_(m), p_(nullptr), n_(0), cap_(0), lim_(cap_limit), bad_(false) {}
    ~Buf() { release(); }
    bool put(const char *s, size_t n);
    bool put(const char *s) { return put(s, strlen(s)); }
    bool putc(char c) { return put(&c, 1); }
    bool put_u32(uint32_t v);
    bool put_i32(int32_t v);
    // Строка JSON в кавычках. Неверный UTF-8 заменяется на '?': иначе сервер отвергнет весь запрос.
    bool put_jstr(const char *s, size_t n);
    bool put_jstr(const char *s) { return put_jstr(s, strlen(s)); }
    void truncate(size_t n) { if (n < n_) { n_ = n; p_[n] = 0; } }
    void clear() { n_ = 0; bad_ = false; if (p_) p_[0] = 0; }
    void release();
    void mark_bad() { bad_ = true; }
    const char *c_str() const { return p_ ? p_ : ""; }
    char *data() { return p_; }
    size_t size() const { return n_; }
    bool bad() const { return bad_; }
private:
    Buf(const Buf &); Buf &operator=(const Buf &);
    bool grow(size_t need);
    MemPool &m_; char *p_; size_t n_, cap_, lim_; bool bad_;
};

// Длина верной последовательности UTF-8 в s (1..4) или 0.
size_t utf8_len(const char *s, size_t n);
// Наибольшая длина <= max, не разрезающая букву.
size_t utf8_cut(const char *s, size_t n, size_t max);
// Поиск без учёта регистра латиницы (strcasestr в newlib для ESP32 нет).
bool has_ci(const char *s, const char *w);
size_t utf8_chars(const char *s, size_t n);

}  // namespace orc
