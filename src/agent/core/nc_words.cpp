#include "nc_words.h"
#include <string.h>

namespace nc {
namespace {
// Следующая буква строчной, 0 в конце; всё прочее это пробел.
uint32_t letter(const char *&s, const char *e) {
    if (s >= e) return 0;
    const unsigned char c = (unsigned char)*s++;
    if (c < 0x80) return c >= 'A' && c <= 'Z' ? c + 32u : (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ? c : ' ';
    if ((c & 0xE0) == 0xC0 && s < e) {
        uint32_t u = (c & 0x1Fu) << 6 | ((unsigned char)*s++ & 0x3Fu);
        if (u >= 0x410 && u <= 0x42F) u += 32;
        if (u == 0x401 || u == 0x451) u = 0x435;
        return u;
    }
    while (s < e && ((unsigned char)*s & 0xC0) == 0x80) s++;
    return ' ';
}
}  // namespace

// Слова по началам: русский меняет концы.
bool next_word(const char *&s, const char *e, Stem &w) {
    uint32_t c;
    do c = letter(s, e); while (c == ' ');
    if (!c) return false;
    w.n = 0;
    for (; c && c != ' '; c = letter(s, e)) if (w.n < STEM) w.c[w.n++] = c;
    return true;
}
bool stem_is(const Stem &a, const char *w) {
    Stem t; const char *e = w + strlen(w);
    return next_word(w, e, t) && t.n == a.n && !memcmp(t.c, a.c, t.n * sizeof t.c[0]);
}
int stems_of(const char *q, Stem *w) {
    // Слова, которые есть в любом вопросе, ни о чём не говорят.
    static const char *const kEmpty[] = { "что", "как", "это", "где", "кто", "для", "мне", "меня", "мой", "моя", "ты", "про", "или", "есть", "был", "была", "было", "так", "все", "покажи", "скажи", "помни", "the", "and" };
    const char *e = q + strlen(q);
    int n = 0;
    Stem s;
    while (n < STEMS && next_word(q, e, s)) {
        if (s.n < 3) continue;
        bool empty = false;
        for (const char *k : kEmpty) if (stem_is(s, k)) empty = true;
        for (int i = 0; i < n; i++) if (w[i].n == s.n && !memcmp(w[i].c, s.c, s.n * sizeof s.c[0])) empty = true;
        if (!empty) w[n++] = s;
    }
    return n;
}
int words_score(const char *p, size_t n, const Stem *w, int nw) {
    const char *e = p + n;
    uint32_t hit = 0;
    Stem s;
    while (next_word(p, e, s)) for (int i = 0; i < nw; i++) {
        const int k = w[i].n < s.n ? w[i].n : s.n, same = k > 4 ? 4 : 3;      // последняя буква чаще окончание
        if (k >= 3 && !memcmp(w[i].c, s.c, (size_t)same * sizeof s.c[0])) hit |= 1u << i;
    }
    int c = 0;
    for (; hit; hit &= hit - 1) c++;
    return c;
}

}  // namespace nc
