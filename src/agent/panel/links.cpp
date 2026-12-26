// See links.h.
#include "links.h"
#include "words.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace orc {
bool g_foreign = false;

bool link_name_ok(const char *s) {
    size_t n = 0;
    for (; s && s[n]; n++) {
        const char c = s[n];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    return n >= 1 && n <= 24;
}
bool url_read(const char *s, Url &u) {
    if (!s) return false;
    for (const char *p = s; *p; p++) if ((uint8_t)*p <= 0x20 || (uint8_t)*p >= 0x7F || strchr("\"\\<>^`", *p)) return false;
    if (!strncmp(s, "https://", 8)) { u.tls = true; s += 8; }
    else if (!strncmp(s, "http://", 7)) { u.tls = false; s += 7; }
    else return false;
    u.port = u.tls ? 443 : 80;
    const size_t n = strcspn(s, "/?#");
    size_t h = 0;
    while (h < n && s[h] != ':') { const char c = s[h]; if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-')) return false; h++; }
    if (!h || h >= sizeof u.host) return false;
    memcpy(u.host, s, h); u.host[h] = 0;
    if (h < n) {
        long port = 0;
        if (n - h < 2 || n - h > 6) return false;
        for (size_t i = h + 1; i < n; i++) { if (s[i] < '0' || s[i] > '9') return false; port = port * 10 + s[i] - '0'; }
        if (port < 1 || port > 65535) return false;
        u.port = (uint16_t)port;
    }
    u.path = s + n;
    return true;
}
bool host_home(const char *h) {
    const size_t n = strlen(h);
    if (n > 6 && !strcmp(h + n - 6, ".local")) return true;
    int v[4], k = 0;
    for (const char *p = h; k < 4; k++) {
        if (*p < '0' || *p > '9') return false;
        v[k] = 0;
        for (int i = 0; *p >= '0' && *p <= '9'; p++) { if (++i > 3) return false; v[k] = v[k] * 10 + *p - '0'; }
        if (v[k] > 255 || *p != (k < 3 ? '.' : 0)) return false;
        p++;
    }
    return v[0] == 10 || (v[0] == 192 && v[1] == 168) || (v[0] == 172 && v[1] >= 16 && v[1] < 32);
}
bool url_fill(const char *url, const char *q, Buf &out) {
    for (const char *p = url; *p;) {
        if (strncmp(p, "{q}", 3)) { out.putc(*p++); continue; }
        p += 3;
        for (const char *s = q ? q : ""; *s; s++) {
            const uint8_t c = (uint8_t)*s;
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("-_.~", c)) { out.putc((char)c); continue; }
            const char x[3] = {'%', "0123456789ABCDEF"[c >> 4], "0123456789ABCDEF"[c & 15]};
            out.put(x, 3);
        }
    }
    return !out.bad();
}
Span json_path(Span v, const char *p) {
    while (v.ok() && p && *p) {
        const size_t n = strcspn(p, ".");
        if (!v.n || (v.p[0] != '{' && v.p[0] != '[')) return Span();
        const bool list = v.p[0] == '[';
        char *end;
        const unsigned long want = strtoul(p, &end, 10);
        if (list && end != p + n) return Span();
        JsonIter it(v);
        Span found; unsigned long i = 0;
        while (it.next()) if (list ? i++ == want : it.key.n == n && !memcmp(it.key.p, p, n)) { found = it.val; break; }
        v = found;
        p += n; if (*p == '.') p++;
    }
    return v;
}
bool link_text(Span v, Buf &out, size_t most) {
    if (!v.ok()) return false;
    const size_t at = out.size();
    if (v.n && v.p[0] == '"') { if (!json_str(v, out)) return false; }
    else out.put(v.p, v.n < most + 4 ? v.n : most + 4);
    if (out.size() - at > most) out.truncate(at + utf8_cut(out.c_str() + at, out.size() - at, most));
    return !out.bad();
}
float link_number(const char *s) {
    char t[32]; int n = 0; bool dot = false;
    while (*s && !(*s >= '0' && *s <= '9') && !(*s == '-' && s[1] >= '0' && s[1] <= '9')) s++;
    for (; *s && n < 31; s++) {
        if ((*s >= '0' && *s <= '9') || (*s == '-' && !n)) t[n++] = *s;
        else if ((*s == '.' || *s == ',') && !dot && s[1] >= '0' && s[1] <= '9') { t[n++] = '.'; dot = true; }
        else if ((uint8_t)*s == 0xC2 && (uint8_t)s[1] == 0xA0 && s[2] >= '0' && s[2] <= '9') s++;
        else if (*s == ' ' && !dot && s[1] >= '0' && s[1] <= '9' && s[2] >= '0' && s[2] <= '9' && s[3] >= '0' && s[3] <= '9') continue;
        else break;
    }
    t[n] = 0;
    return n ? strtof(t, nullptr) : NAN;
}
bool link_asked(const char *words, const char *text) {
    const char *w = words, *we = words + strlen(words);
    Word a, b; bool any = false;
    while (next(w, we, a)) {
        any = true;
        const char *t = text, *te = text + strlen(text);
        while (next(t, te, b)) if (same(a, b)) return true;
    }
    return !any;
}
static bool yes(Span v) { return v.ok() && v.n == 4 && !memcmp(v.p, "true", 4); }
int mcp_words(MemPool &pool, Span list, const char *text, bool clock, const char *known, Buf &servers, Buf &tools, Buf &names) {
    int n = 0;
    JsonIter it(list);
    while (list.ok() && list.n && list.p[0] == '[' && n < 4 && it.next()) {
        Buf name(pool), url(pool), words(pool), id(pool);
        const Span m = it.val, use = json_get(m, "tools"), token = json_get(m, "token");
        json_str(json_get(m, "name"), name); json_str(json_get(m, "url"), url); json_str(json_get(m, "words"), words);
        Url u;
        if (yes(json_get(m, "off")) || !link_name_ok(name.c_str()) || !url_read(url.c_str(), u) || !u.tls) continue;
        if (!use.ok() || use.n < 4) continue;                 // no tool of it is allowed
        if (clock && !yes(json_get(m, "clock"))) continue;
        id.put(name.c_str()); id.putc(' ');
        if (!strstr(known, id.c_str()) && !link_asked(words.c_str(), text) && !link_asked(name.c_str(), text)) continue;
        servers.put(n ? "," : "\"mcp_servers\":[");
        servers.put("{\"type\":\"url\",\"url\":"); servers.put_jstr(url.c_str()); servers.put(",\"name\":"); servers.put_jstr(name.c_str());
        if (token.ok() && token.n > 2) { servers.put(",\"authorization_token\":"); servers.put(token.p, token.n); }
        servers.putc('}');
        tools.put(",{\"type\":\"mcp_toolset\",\"mcp_server_name\":"); tools.put_jstr(name.c_str());
        tools.put(",\"default_config\":{\"enabled\":false},\"configs\":{");
        JsonIter t(use);
        for (int k = 0; t.next(); k++) { if (k) tools.putc(','); tools.put(t.val.p, t.val.n); tools.put(":{\"enabled\":true}"); }
        tools.put("}}");
        names.put(id.c_str());
        n++;
    }
    if (n) servers.put("],");
    return servers.bad() || tools.bad() || names.bad() ? 0 : n;
}
bool skill_head(const char *s, size_t n, Buf &name, Buf &about, size_t &body) {
    size_t i = n >= 3 && !memcmp(s, "\xEF\xBB\xBF", 3) ? 3 : 0;
    if (n < i + 4 || memcmp(s + i, "---", 3)) return false;
    bool end = false;
    for (int line = 0; i < n && line < 40 && !end; line++) {
        const char *e = (const char *)memchr(s + i, '\n', n - i);
        const size_t stop = e ? (size_t)(e - s) : n;
        size_t a = i, b = stop;
        while (b > a && (s[b - 1] == '\r' || s[b - 1] == ' ')) b--;
        if (line && b - a == 3 && !memcmp(s + a, "---", 3)) end = true;
        for (int k = 0; k < 2 && line && !end; k++) {
            const char *key = k ? "description:" : "name:"; const size_t kn = strlen(key);
            if (b - a <= kn || memcmp(s + a, key, kn)) continue;
            size_t c = a + kn, d = b;
            while (c < d && s[c] == ' ') c++;
            if (d - c >= 2 && (s[c] == '"' || s[c] == '\'') && s[d - 1] == s[c]) { c++; d--; }
            (k ? about : name).put(s + c, d - c);
        }
        i = stop + 1;
    }
    body = i < n ? i : n;
    return end && link_name_ok(name.c_str()) && about.size() && !name.bad() && !about.bad();
}
}  // namespace orc
