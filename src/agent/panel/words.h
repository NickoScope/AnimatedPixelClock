// Words of a request in small letters, and lists of words to know them by. For quick.cpp and tasks_words.cpp.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace orc {
namespace {
enum { WORDS = 16, LETTERS = 24, NOTE_WORDS = 80 };
struct Word { uint16_t c[LETTERS]; uint8_t n; bool digit; };

// The next word in small letters, ё as е; false: there is none.
inline bool next(const char *&p, const char *end, Word &w) {
    w.n = 0; w.digit = false;
    while (p < end) {
        const uint8_t a = (uint8_t)*p;
        uint32_t c = a; int k = 1;
        if (a >= 0xF0) k = 4; else if (a >= 0xE0) k = 3; else if (a >= 0xC0) k = 2;
        if (p + k > end) { p = end; break; }
        if (k == 2) c = (uint32_t)(a & 0x1F) << 6 | ((uint8_t)p[1] & 0x3F); else if (k > 2) c = ' ';
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c >= 0x410 && c <= 0x42F) c += 32;
        if (c == 0x401 || c == 0x451) c = 0x435;
        const bool digit = c >= '0' && c <= '9';
        if (!digit && !(c >= 'a' && c <= 'z') && !(c >= 0x430 && c <= 0x44F)) { p += k; if (w.n) return true; continue; }
        p += k;
        if (digit) w.digit = true;
        if (w.n < LETTERS) w.c[w.n++] = (uint16_t)c;
    }
    return w.n > 0;
}
// Is it one of these? "погод*" is a beginning.
inline bool in(const Word &w, const char *list) {
    const char *p = list, *end = list + strlen(list);
    while (p < end) {
        const char *q = p;
        while (q < end && *q != ' ') q++;
        const bool open = q > p && q[-1] == '*';
        const char *a = p;
        Word x;
        if (next(a, open ? q - 1 : q, x) && (open ? w.n >= x.n : w.n == x.n) && !memcmp(w.c, x.c, x.n * sizeof x.c[0])) return true;
        p = q + (q < end);
    }
    return false;
}
// The same word in another case: ключи, ключами.
inline bool same(const Word &a, const Word &b) {
    const int lo = a.n < b.n ? a.n : b.n, hi = a.n < b.n ? b.n : a.n;
    int k = 0;
    while (k < lo && a.c[k] == b.c[k]) k++;
    if (a.digit || b.digit) return k == hi;
    return hi - lo <= 3 && k >= (lo - 2 > 3 ? lo - 2 : 3);
}
}  // namespace
}  // namespace orc
