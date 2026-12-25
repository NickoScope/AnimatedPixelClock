#include "orc_mem.h"
#include <stdio.h>
#include <strings.h>

namespace orc {

static const size_t HDR = 8;   // размер блока хранится перед ним, выравнивание 8

void *MemPool::allocate(size_t n) {
    if (n > limit_ || used_ + n > limit_) return nullptr;
    char *b = (char *)h_.alloc(n + HDR);
    if (!b) return nullptr;
    *(size_t *)b = n;
    used_ += n; count_++;
    if (used_ > peak_) peak_ = used_;
    return b + HDR;
}
void MemPool::deallocate(void *p) {
    if (!p) return;
    char *b = (char *)p - HDR;
    used_ -= *(size_t *)b; count_--;
    h_.release(b);
}
void *MemPool::reallocate(void *p, size_t n) {
    if (!p) return allocate(n);
    char *b = (char *)p - HDR;
    size_t old = *(size_t *)b;
    if (n > old && (n - old > limit_ || used_ + (n - old) > limit_)) return nullptr;
    char *q = (char *)h_.resize(b, n + HDR);
    if (!q) return nullptr;
    *(size_t *)q = n;
    used_ = used_ - old + n;
    if (used_ > peak_) peak_ = used_;
    return q + HDR;
}

bool Buf::grow(size_t need) {
    if (need + 1 <= cap_) return true;
    size_t c = !cap_ ? 128 : cap_ < 32768 ? cap_ + cap_ / 2 : cap_ + 16384;
    if (c < need + 1) c = need + 1;
    char *q = (char *)m_.reallocate(p_, c);
    if (!q && c > need + 1) { c = need + 1; q = (char *)m_.reallocate(p_, c); }
    if (!q) return false;
    p_ = q; cap_ = c;
    return true;
}
bool Buf::put(const char *s, size_t n) {
    if (bad_) return false;
    if (n > lim_ || n_ + n > lim_ || !grow(n_ + n)) { bad_ = true; return false; }
    if (n) memcpy(p_ + n_, s, n);
    n_ += n; p_[n_] = 0;
    return true;
}
bool Buf::put_u32(uint32_t v) { char t[12]; int k = snprintf(t, sizeof t, "%lu", (unsigned long)v); return put(t, (size_t)k); }
bool Buf::put_i32(int32_t v) { char t[13]; int k = snprintf(t, sizeof t, "%ld", (long)v); return put(t, (size_t)k); }
void Buf::release() { m_.deallocate(p_); p_ = nullptr; n_ = cap_ = 0; bad_ = false; }

bool Buf::put_jstr(const char *s, size_t n) {
    putc('"');
    size_t i = 0, from = 0;
    while (i < n) {
        unsigned char c = (unsigned char)s[i];
        size_t l = c < 0x80 ? 1 : utf8_len(s + i, n - i);
        if (l > 1 || (l == 1 && c >= 0x20 && c != '"' && c != '\\')) { i += l; continue; }
        put(s + from, i - from);
        if (l == 0) put("?", 1);
        else if (c == '"') put("\\\"", 2);
        else if (c == '\\') put("\\\\", 2);
        else if (c == '\n') put("\\n", 2);
        else { char t[8]; int k = snprintf(t, sizeof t, "\\u%04x", c); put(t, (size_t)k); }
        from = ++i;
    }
    put(s + from, n - from);
    return putc('"');
}

size_t utf8_len(const char *s, size_t n) {
    if (!n) return 0;
    const unsigned char *u = (const unsigned char *)s;
    if (u[0] < 0x80) return 1;
    size_t l; uint32_t cp;
    if (u[0] >= 0xC2 && u[0] <= 0xDF) { l = 2; cp = u[0] & 0x1F; }
    else if ((u[0] & 0xF0) == 0xE0) { l = 3; cp = u[0] & 0x0F; }
    else if (u[0] >= 0xF0 && u[0] <= 0xF4) { l = 4; cp = u[0] & 0x07; }
    else return 0;
    if (n < l) return 0;
    for (size_t i = 1; i < l; i++) { if ((u[i] & 0xC0) != 0x80) return 0; cp = (cp << 6) | (u[i] & 0x3F); }
    if (l == 3 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) return 0;
    if (l == 4 && (cp < 0x10000 || cp > 0x10FFFF)) return 0;
    return l;
}
size_t utf8_cut(const char *s, size_t n, size_t max) {
    if (n <= max) return n;
    size_t k = max;
    while (k > 0 && ((unsigned char)s[k] & 0xC0) == 0x80) k--;
    return k;
}
bool has_ci(const char *s, const char *w) {
    size_t n = strlen(w);
    for (; *s; s++) if (!strncasecmp(s, w, n)) return true;
    return false;
}
size_t utf8_chars(const char *s, size_t n) {
    size_t c = 0;
    for (size_t i = 0; i < n; i++) if (((unsigned char)s[i] & 0xC0) != 0x80) c++;
    return c;
}

}  // namespace orc
