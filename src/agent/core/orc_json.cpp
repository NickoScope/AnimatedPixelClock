#include "orc_json.h"
#include "orc_mem.h"
#include <string.h>

namespace orc {

static const char *ws(const char *p, const char *e) {
    while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
    return p;
}
static bool hexd(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
static bool dig(char c) { return c >= '0' && c <= '9'; }

static const char *v_str(const char *p, const char *e) {     // p на открывающей кавычке
    for (p++; p < e; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '"') return p + 1;
        if (c < 0x20) return nullptr;
        if (c >= 0x80) {                             // битый UTF-8 сервер назад не примет
            size_t l = utf8_len(p, (size_t)(e - p));
            if (!l) return nullptr;
            p += l - 1; continue;
        }
        if (c == '\\') {
            if (++p >= e) return nullptr;
            if (*p == 'u') {
                for (int i = 0; i < 4; i++) if (++p >= e || !hexd(*p)) return nullptr;
            } else if (!strchr("\"\\/bfnrt", *p) || !*p) return nullptr;
        }
    }
    return nullptr;
}
static const char *v_num(const char *p, const char *e) {
    if (p < e && *p == '-') p++;
    if (p >= e || !dig(*p)) return nullptr;
    if (*p == '0') p++; else while (p < e && dig(*p)) p++;
    if (p < e && *p == '.') { if (++p >= e || !dig(*p)) return nullptr; while (p < e && dig(*p)) p++; }
    if (p < e && (*p == 'e' || *p == 'E')) {
        if (++p < e && (*p == '+' || *p == '-')) p++;
        if (p >= e || !dig(*p)) return nullptr;
        while (p < e && dig(*p)) p++;
    }
    return p;
}
static const char *v_lit(const char *p, const char *e, const char *w) {
    size_t n = strlen(w);
    return ((size_t)(e - p) >= n && !memcmp(p, w, n)) ? p + n : nullptr;
}
static const char *v_val(const char *p, const char *e, int depth) {
    p = ws(p, e);
    if (p >= e || depth > 32) return nullptr;
    switch (*p) {
        case '"': return v_str(p, e);
        case 't': return v_lit(p, e, "true");
        case 'f': return v_lit(p, e, "false");
        case 'n': return v_lit(p, e, "null");
        case '{': case '[': {
            bool obj = *p == '{'; char close = obj ? '}' : ']';
            p = ws(p + 1, e);
            if (p < e && *p == close) return p + 1;
            for (;;) {
                if (obj) {
                    p = ws(p, e);
                    if (p >= e || *p != '"' || !(p = v_str(p, e))) return nullptr;
                    p = ws(p, e);
                    if (p >= e || *p++ != ':') return nullptr;
                }
                if (!(p = v_val(p, e, depth + 1))) return nullptr;
                p = ws(p, e);
                if (p >= e) return nullptr;
                if (*p == close) return p + 1;
                if (*p++ != ',') return nullptr;
            }
        }
        default: return v_num(p, e);
    }
}
bool json_valid(const char *s, size_t n) {
    const char *e = s + n, *p = v_val(s, e, 0);
    return p && ws(p, e) == e;
}

JsonIter::JsonIter(Span v) : p_(v.p), e_(v.p + v.n), obj_(false) {
    if (!v.p) { p_ = e_ = nullptr; return; }
    p_ = ws(p_, e_);
    if (p_ < e_ && (*p_ == '{' || *p_ == '[')) { obj_ = *p_ == '{'; p_++; }
    else p_ = e_;
}
bool JsonIter::next() {
    p_ = ws(p_, e_);
    if (p_ < e_ && *p_ == ',') p_ = ws(p_ + 1, e_);
    if (p_ >= e_ || *p_ == '}' || *p_ == ']') { p_ = e_; return false; }
    key = Span();
    if (obj_) {
        const char *q = v_str(p_, e_);
        if (!q) { p_ = e_; return false; }
        key = Span(p_ + 1, (size_t)(q - p_ - 2));
        p_ = ws(q, e_);
        if (p_ >= e_ || *p_ != ':') { p_ = e_; return false; }
        p_ = ws(p_ + 1, e_);
    }
    const char *q = v_val(p_, e_, 0);
    if (!q) { p_ = e_; return false; }
    val = Span(p_, (size_t)(q - p_));
    p_ = q;
    return true;
}
Span json_get(Span obj, const char *key) {
    size_t n = strlen(key);
    JsonIter it(obj);
    while (it.next()) if (it.key.n == n && !memcmp(it.key.p, key, n)) return it.val;
    return Span();
}
bool json_is(Span v, const char *str) {
    size_t n = strlen(str);
    return v.p && v.n == n + 2 && v.p[0] == '"' && !memcmp(v.p + 1, str, n);
}
static uint32_t hex4(const char *p) {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) { char c = p[i]; v = v << 4 | (uint32_t)(c <= '9' ? c - '0' : (c | 32) - 'a' + 10); }
    return v;
}
bool json_str(Span v, Buf &out) {                    // вход проверен json_valid
    if (!v.p || v.n < 2 || v.p[0] != '"') return false;
    const char *p = v.p + 1, *e = v.p + v.n - 1, *from = p;
    while (p < e) {
        if (*p != '\\') { p++; continue; }
        out.put(from, (size_t)(p - from));
        char c = p[1]; p += 2;
        if (c == 'u') {
            uint32_t cp = hex4(p); p += 4;
            if (cp >= 0xD800 && cp < 0xDC00 && e - p >= 6 && p[0] == '\\' && p[1] == 'u') {
                uint32_t lo = hex4(p + 2);
                if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); p += 6; }
            }
            if (!cp || (cp >= 0xD800 && cp < 0xE000)) cp = '?';       // ноль и половина пары
            char t[4]; size_t n;
            if (cp < 0x80) { t[0] = (char)cp; n = 1; }
            else if (cp < 0x800) { t[0] = (char)(0xC0 | cp >> 6); t[1] = (char)(0x80 | (cp & 63)); n = 2; }
            else if (cp < 0x10000) { t[0] = (char)(0xE0 | cp >> 12); t[1] = (char)(0x80 | (cp >> 6 & 63)); t[2] = (char)(0x80 | (cp & 63)); n = 3; }
            else { t[0] = (char)(0xF0 | cp >> 18); t[1] = (char)(0x80 | (cp >> 12 & 63)); t[2] = (char)(0x80 | (cp >> 6 & 63)); t[3] = (char)(0x80 | (cp & 63)); n = 4; }
            out.put(t, n);
        } else out.putc(c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' ? '\b' : c == 'f' ? '\f' : c);
        from = p;
    }
    return out.put(from, (size_t)(e - from));
}
int json_int(Span v, int def) {
    if (!v.p || !v.n) return def;
    size_t i = 0; bool neg = v.p[0] == '-'; if (neg) i++;
    if (i >= v.n || !dig(v.p[i])) return def;
    long r = 0;
    for (; i < v.n && dig(v.p[i]) && r < 100000000L; i++) r = r * 10 + (v.p[i] - '0');
    return (int)(neg ? -r : r);
}

}  // namespace orc
