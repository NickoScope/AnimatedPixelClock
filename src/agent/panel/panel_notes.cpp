// See panel_notes.h.
#include "panel_notes.h"

namespace orc {
namespace {
// The next letter in lower case, 0 at the end; anything else is a space.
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
// Words by their beginnings: Russian changes the ends.
enum { STEM = 5, STEMS = 24 };
struct Stem { uint32_t c[STEM]; uint8_t n; };
bool word(const char *&s, const char *e, Stem &w) {
    uint32_t c;
    do c = letter(s, e); while (c == ' ');
    if (!c) return false;
    w.n = 0;
    for (; c && c != ' '; c = letter(s, e)) if (w.n < STEM) w.c[w.n++] = c;
    return true;
}
int stems(const char *q, Stem *w) {
    // Words that every question has say nothing.
    static const char *const kEmpty[] = { "что", "как", "это", "где", "кто", "для", "мне", "меня", "мой", "моя", "ты", "про", "или", "есть", "был", "была", "было", "так", "все", "покажи", "скажи", "помни", "the", "and" };
    const char *e = q + strlen(q);
    int n = 0;
    Stem s;
    while (n < STEMS && word(q, e, s)) {
        if (s.n < 3) continue;
        bool empty = false;
        for (const char *k : kEmpty) { Stem t; const char *a = k; if (word(a, k + strlen(k), t) && t.n == s.n && !memcmp(t.c, s.c, t.n * sizeof t.c[0])) empty = true; }
        for (int i = 0; i < n; i++) if (w[i].n == s.n && !memcmp(w[i].c, s.c, s.n * sizeof s.c[0])) empty = true;
        if (!empty) w[n++] = s;
    }
    return n;
}
int score(const char *p, size_t n, const Stem *w, int nw) {
    const char *e = p + n;
    uint32_t hit = 0;
    Stem s;
    while (word(p, e, s)) for (int i = 0; i < nw; i++) {
        const int k = w[i].n < s.n ? w[i].n : s.n, same = k > 4 ? 4 : 3;      // the last letter is an ending more often than not
        if (k >= 3 && !memcmp(w[i].c, s.c, (size_t)same * sizeof s.c[0])) hit |= 1u << i;
    }
    int c = 0;
    for (; hit; hit &= hit - 1) c++;
    return c;
}
struct Pick { uint32_t at, n; int score; };
}  // namespace

bool Notes::grow(size_t to) {
    if (to <= cap_) return true;
    if (to > NOTES_BYTES) return false;
    size_t c = cap_ ? cap_ * 2 : 4096;
    while (c < to) c *= 2;
    char *q = (char *)resize_(p_, c);
    if (!q) return false;
    p_ = q; cap_ = c;
    return true;
}

bool Notes::load(const char *p, size_t n) {
    n_ = 0; count_ = 0; last_ = NOTE_FIRST_ID - 1;
    for (const char *e = p + n; p < e;) {
        const char *nl = (const char *)memchr(p, '\n', (size_t)(e - p));
        const size_t k = (size_t)((nl ? nl : e) - p);
        const int id = k && k < 4096 && json_valid(p, k) ? json_int(json_get(Span(p, k), "id"), 0) : 0;
        if (id >= NOTE_FIRST_ID && id < 65535 && json_get(Span(p, k), "x").ok()) {
            if (!grow(n_ + k + 1)) return false;
            memcpy(p_ + n_, p, k); n_ += k; p_[n_++] = '\n';
            count_++;
            if (id > last_) last_ = (uint16_t)id;
        }
        p += k + 1;
    }
    return true;
}

Notes::Add Notes::add(MemPool &pool, const char *topic, const char *text, const char *date, uint16_t &id, size_t &at) {
    const size_t n = strlen(text);
    if (n < 3 || utf8_chars(text, n) > NOTE_MAX || !*topic || utf8_chars(topic, strlen(topic)) > NOTE_TOPIC_MAX) return Add::Bad;
    Buf l(pool), x(pool);
    x.put(",\"x\":"); x.put_jstr(text); x.put("}\n");
    if (x.bad()) return Add::Memory;
    for (size_t i = 0; i + x.size() <= n_; i++) if (p_[i] == ',' && !memcmp(p_ + i, x.c_str(), x.size())) { return Add::Duplicate; }
    if (last_ >= 65534) return Add::Full;
    l.put("{\"id\":"); l.put_u32(last_ + 1u); l.put(",\"d\":"); l.put_jstr(date); l.put(",\"t\":"); l.put_jstr(topic); l.put(x.c_str(), x.size());
    if (l.bad()) return Add::Memory;
    if (n_ + l.size() > NOTES_BYTES) return Add::Full;
    if (!grow(n_ + l.size())) return Add::Memory;
    at = n_;
    memcpy(p_ + n_, l.c_str(), l.size());
    n_ += l.size();
    count_++;
    id = ++last_;
    return Add::Ok;
}

bool Notes::forget(uint16_t id) {
    for (size_t i = 0; i < n_;) {
        const char *nl = (const char *)memchr(p_ + i, '\n', n_ - i);
        const size_t k = (size_t)(nl - (p_ + i)) + 1;
        if (json_int(json_get(Span(p_ + i, k - 1), "id"), 0) == id) {
            memmove(p_ + i, p_ + i + k, n_ - i - k);
            n_ -= k; count_--;
            return true;
        }
        i += k;
    }
    return false;
}

void Notes::select(MemPool &pool, const char *question, Buf &out, size_t limit) const {
    Stem w[STEMS];
    const int nw = stems(question, w);
    Pick *a = count_ ? (Pick *)pool.allocate((size_t)count_ * sizeof(Pick)) : nullptr;
    int n = 0;
    out.putc('[');
    if (a) {
        for (size_t i = 0; i < n_ && n < count_;) {
            const size_t k = (size_t)((const char *)memchr(p_ + i, '\n', n_ - i) - (p_ + i));
            const Span line(p_ + i, k), t = json_get(line, "t");
            int s = score(p_ + i, k, w, nw) * 1000 + n * 100 / count_;             // words first, then how new
            if (json_is(t, "правила") || json_is(t, "хозяин") || json_is(t, "люди")) s += 500;
            a[n].at = (uint32_t)i; a[n].n = (uint32_t)k; a[n].score = s;
            n++; i += k + 1;
        }
        // The best that fit, then in the order they were written.
        size_t used = 0;
        for (;;) {
            int b = -1;
            for (int i = 0; i < n; i++) if (a[i].score >= 0 && (b < 0 || a[i].score > a[b].score)) b = i;
            if (b < 0) break;
            const bool fits = used + a[b].n + 1 <= limit;
            if (fits) used += a[b].n + 1;
            a[b].score = fits ? -2 : -1;
        }
        bool first = true;
        for (int i = 0; i < n; i++) if (a[i].score == -2) { if (!first) out.putc(','); first = false; out.put(p_ + a[i].at, a[i].n); }
        pool.deallocate(a);
    }
    out.putc(']');
}

int Notes::find(MemPool &pool, const char *text, size_t n, const char *query, Buf &out, size_t limit) {
    Stem w[STEMS];
    const int nw = stems(query, w);
    enum { BEST = 12 };
    Pick best[BEST];
    int nb = 0;
    (void)pool;
    for (size_t i = 0; nw && i < n;) {
        const char *nl = (const char *)memchr(text + i, '\n', n - i);
        const size_t k = nl ? (size_t)(nl - (text + i)) : n - i;
        const int s = score(text + i, k, w, nw);
        if (s) {
            int at = nb < BEST ? nb++ : BEST;
            while (at > 0 && best[at - 1].score <= s) { if (at < BEST) best[at] = best[at - 1]; at--; }     // equal: the later one first
            if (at < BEST) { best[at].at = (uint32_t)i; best[at].n = (uint32_t)k; best[at].score = s; }
        }
        i += k + 1;
    }
    int told = 0;
    for (int i = 0; i < nb; i++) {
        size_t k = best[i].n > 600 ? utf8_cut(text + best[i].at, best[i].n, 600) : best[i].n;
        if (out.size() + k + 1 > limit) continue;
        out.put(text + best[i].at, k); out.putc('\n');
        told++;
    }
    return told;
}
}  // namespace orc
