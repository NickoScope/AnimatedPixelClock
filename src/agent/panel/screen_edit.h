// A screen changed in places, not written anew: a screen of 28 KB does not fit into an answer, and the green laser clock
// of 2026-12-27 came out as another, simpler one. The changes go into a copy; the panel tries it before it is kept.
// No Arduino here: tools/claude_agent/test/screen_edit_test.cpp.
#pragma once
#include <stdio.h>
#include <string.h>
#include "orc_json.h"
#include "orc_mem.h"

namespace orc {
enum { SCREEN_EDITS = 24, SCREEN_MOST = 200 * 1024 };

// The comments a screen begins with: how long they are.
inline size_t screen_lead(const char *s, size_t n) {
    size_t at = 0;
    while (at < n) {
        const char *e = (const char *)memchr(s + at, '\n', n - at);
        const size_t end = e ? (size_t)(e - s) + 1 : n;
        size_t k = at;
        while (k < end && (s[k] == ' ' || s[k] == '\t' || s[k] == '\r')) k++;
        if (k < end && s[k] != '\n' && !(k + 1 < end && s[k] == '-' && s[k + 1] == '-' && !(k + 3 < end && s[k + 2] == '[' && s[k + 3] == '['))) break;
        at = end;
    }
    return at;
}
// The comments of a copy: its own head first, then what the old one says of its author, licence and pictures.
inline void screen_head(const char *s, size_t lead, const char *stem, const char *title, const char *from, Buf &out) {
    static const char *const kDrop[] = { "-- @upload-only", "-- @by ", "-- @name.", "-- @about.", "-- @gallery", "-- @from " };
    out.put("-- @upload-only\n-- ");
    for (const char *c = stem; *c; c++) out.putc(*c >= 'a' && *c <= 'z' ? (char)(*c - 32) : *c);
    out.put(" - "); out.put(title); out.put("\n-- @by agent\n-- @from "); out.put(from); out.put("\n-- @name.ru "); out.put(title); out.putc('\n');
    for (size_t at = 0; at < lead;) {
        const char *e = (const char *)memchr(s + at, '\n', lead - at);
        const size_t end = e ? (size_t)(e - s) + 1 : lead;
        bool drop = false;
        for (const char *d : kDrop) drop = drop || (end - at >= strlen(d) && !memcmp(s + at, d, strlen(d)));
        if (!drop) out.put(s + at, end - at);
        at = end;
    }
}
inline const char *screen_find(const char *p, const char *e, const char *what, size_t n) {
    for (; p + n <= e; p++) { p = (const char *)memchr(p, what[0], (size_t)(e - p) - n + 1); if (!p) return nullptr; if (!memcmp(p, what, n)) return p; }
    return nullptr;
}
// edits: [{"find":"...","put":"...","all":true}]. body: the code without its first comments; it is changed in place.
inline bool screen_edit(MemPool &m, Buf &body, Span edits, char *err, size_t cap) {
    if (!edits.ok() || edits.p[0] != '[') { snprintf(err, cap, "нужен массив edits: [{find, put}]"); return false; }
    int k = 0;
    for (JsonIter it(edits); it.next();) {
        if (++k > SCREEN_EDITS) { snprintf(err, cap, "замен не больше %d", (int)SCREEN_EDITS); return false; }
        Buf find(m), put(m), out(m, SCREEN_MOST);
        json_str(json_get(it.val, "find"), find);
        const Span with = json_get(it.val, "put"), a = json_get(it.val, "all");
        if (!find.size() || !with.ok()) { snprintf(err, cap, "замена %d: нужны find и put", k); return false; }
        json_str(with, put);
        const bool all = a.ok() && a.n == 4 && !memcmp(a.p, "true", 4);
        const char *p = body.c_str(), *e = p + body.size();
        int n = 0;
        for (const char *q = p; (q = screen_find(q, e, find.c_str(), find.size())); q += find.size()) n++;
        if (!n) { snprintf(err, cap, "замена %d: такого текста в коде нет. Возьми его дословно из screen_code; ничего не изменено", k); return false; }
        if (n > 1 && !all) { snprintf(err, cap, "замена %d: такой текст встречается %d раз. Возьми длиннее или добавь all true; ничего не изменено", k, n); return false; }
        for (const char *q; (q = screen_find(p, e, find.c_str(), find.size())); p = q + find.size()) { out.put(p, (size_t)(q - p)); out.put(put.c_str(), put.size()); }
        out.put(p, (size_t)(e - p));
        if (find.bad() || put.bad() || out.bad() || !out.size()) { snprintf(err, cap, "замена %d: не хватило памяти или экран стал пустым", k); return false; }
        body.clear();
        if (!body.put(out.c_str(), out.size())) { snprintf(err, cap, "не хватило памяти"); return false; }
    }
    if (!k) { snprintf(err, cap, "edits пуст"); return false; }
    return true;
}
// The lines with one of the words ("rgb|255"), each with its number, a long one cut around the word. What does not fit is counted.
inline void screen_grep(const char *s, size_t n, const char *words, size_t most, Buf &out) {
    int line = 0, left = 0, found = 0;
    for (size_t at = 0; at < n;) {
        const char *e = (const char *)memchr(s + at, '\n', n - at);
        const size_t end = e ? (size_t)(e - s) : n;
        line++;
        const char *hit = nullptr;
        for (const char *w = words; *w && !hit;) { const char *q = strchr(w, '|'); const size_t k = q ? (size_t)(q - w) : strlen(w); if (k) hit = screen_find(s + at, s + end, w, k); if (!q) break; w = q + 1; }
        if (hit) {
            size_t a = at, b = end;
            if (b - a > 320) { a = (size_t)(hit - s) > at + 140 ? (size_t)(hit - s) - 140 : at; b = a + 320 < end ? a + 320 : end; }
            while (a > at && ((unsigned char)s[a] & 0xC0) == 0x80) a--;
            while (b < end && ((unsigned char)s[b] & 0xC0) == 0x80) b--;
            if (out.size() + (b - a) + 24 > most) left++;
            else { out.put_i32(line); out.put(a > at ? ": …" : ": "); out.put(s + a, b - a); out.put(b < end ? "…\n" : "\n"); found++; }
        }
        at = end + 1;
    }
    if (left) { out.put("и ещё строк: "); out.put_i32(left); }
    else if (!found) out.put("таких строк нет");
}
}  // namespace orc
