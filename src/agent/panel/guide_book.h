#pragma once
// ============================================================
// guide_book.h - PANEL.md by chapters
// ============================================================
// One file, read three ways. The core (from "# Часть А" to "# Часть Б") stands in every request. Chapters 11.1-11.4 are the
// drawing tool's own description. Any chapter of part B ("## 10.15 Радио") is opened by its number or by words of it: an answer
// of a tool holds 6 KB (orc_tools.h), so no chapter may be longer; guide_check.py holds the file to that.
// No Arduino here: tools/claude_agent/test/guide_book_test.cpp.
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

namespace guide {
const size_t kChapterMax = 5900, kCoreMax = 14000, kDrawMax = 20000;
struct Part { const char *p; size_t n; };
inline const char *line(const char *t, const char *head) {              // the line that begins with head
  const size_t k = strlen(head);
  for (const char *a = t; a && *a; a = strchr(a, '\n'), a = a ? a + 1 : a) if (!strncmp(a, head, k)) return a;
  return nullptr;
}
inline Part core(const char *t) {
  const char *a = line(t, "# Часть А");
  if (!a) return {t, 0};
  const char *b = line(a, "# Часть Б");
  return {a, b ? (size_t)(b - a) : strlen(a)};
}
inline Part draw(const char *t) {
  const char *a = line(t, "## 11.1 ");
  if (!a) return {t, 0};
  const char *b = line(a, "## 11.5 ");
  return {a, b ? (size_t)(b - a) : 0};
}
inline std::string low(const char *p, size_t n) {                        // no case, ё is е
  std::string o;
  for (size_t i = 0; i < n; i++) {
    const unsigned char c = p[i], d = i + 1 < n ? p[i + 1] : 0;
    if (c == 0xD0 && d >= 0x90 && d <= 0x9F) { o += (char)0xD0; o += (char)(d + 0x20); i++; }
    else if (c == 0xD0 && d >= 0xA0 && d <= 0xAF) { o += (char)0xD1; o += (char)(d - 0x20); i++; }
    else if ((c == 0xD0 && d == 0x81) || (c == 0xD1 && d == 0x91)) { o += "\xD0\xB5"; i++; }
    else o += c >= 'A' && c <= 'Z' ? (char)(c + 32) : (char)c;
  }
  return o;
}
struct Chapter { Part head, all; };                                       // head without its "## "
inline std::vector<Chapter> chapters(const char *t) {                     // of part B, or of all if there is no such mark
  std::vector<Chapter> o;
  const char *b = line(t, "# Часть Б");
  for (const char *a = line(b ? b : t, "## "); a;) {
    const char *e = strchr(a, '\n'); if (!e) e = a + strlen(a);
    const char *z = *e ? line(e + 1, "## ") : nullptr;
    o.push_back({{a + 3, (size_t)(e - a - 3)}, {a, z ? (size_t)(z - a) : strlen(a)}});
    a = z;
  }
  return o;
}
inline std::string find(const char *t, const char *query) {
  const std::vector<Chapter> c = chapters(t);
  const std::string q = low(query, strlen(query));
  const auto names = [&](const std::string &by) {                         // the headings, all or those of one section
    std::string s;
    for (const Chapter &x : c) { const std::string h(x.head.p, x.head.n); if (h.compare(0, by.size(), by) == 0 && s.size() + h.size() < kChapterMax - 200) s += h + "\n"; }
    return s;
  };
  size_t i = 0;
  while (i < q.size() && q[i] == ' ') i++;
  if (!q.compare(i, 8, "глав") || !q.compare(i, 8, "разд")) {              // "глава 13"
    const size_t d = q.find_first_of("0123456789", i);
    if (d != std::string::npos) i = d;
  }
  if (i == q.size()) return "Главы, открой нужную по номеру:\n" + names("");
  int best = -1, most = 0;
  std::vector<int> worth(c.size());
  if (q[i] >= '0' && q[i] <= '9') {
    size_t e = i;
    while (e < q.size() && ((q[e] >= '0' && q[e] <= '9') || q[e] == '.')) e++;
    while (e > i && q[e - 1] == '.') e--;
    const std::string num = q.substr(i, e - i);
    for (size_t k = 0; k < c.size(); k++) {
      const std::string h(c[k].head.p, c[k].head.n);
      if (h.compare(0, num.size(), num) == 0 && (h.size() == num.size() || h[num.size()] == ' ' || (h[num.size()] == '.' && h[num.size() + 1] == ' '))) best = (int)k;
    }
    if (best < 0) { const std::string s = names(num + "."); return s.empty() ? "Такой главы нет. Есть:\n" + names("") : "В этом разделе:\n" + s; }
  } else {
    // A word by its beginning: Russian endings change. In the heading it is worth far more than in the text.
    std::vector<std::string> words;
    for (size_t a = i; a < q.size();) {
      size_t e = a;
      while (e < q.size() && ((unsigned char)q[e] >= 0x80 || (q[e] >= 'a' && q[e] <= 'z') || (q[e] >= '0' && q[e] <= '9'))) e++;
      if (e - a >= 3) {
        size_t n = 0;
        for (size_t k = a; k < e; k++) n += ((unsigned char)q[k] & 0xC0) != 0x80;
        const size_t keep = n <= 3 ? n : n - 1 < 5 ? n - 1 : 5;              // лицо, лица: лиц
        size_t k = a;
        for (size_t m = 0; k < e && m < keep; m++) { k++; while (k < e && ((unsigned char)q[k] & 0xC0) == 0x80) k++; }
        if (n >= 3) words.push_back(q.substr(a, k - a));
      }
      a = e > a ? e : a + 1;
    }
    for (size_t k = 0; k < c.size(); k++) {
      const std::string h = low(c[k].head.p, c[k].head.n), b = low(c[k].all.p, c[k].all.n);
      for (const std::string &w : words) {
        if (h.find(w) != std::string::npos) worth[k] += 100;
        int n = 0;
        for (size_t at = b.find(w); at != std::string::npos && n < 9; at = b.find(w, at + 1)) n++;
        worth[k] += n ? 10 + n : 0;
      }
      if (worth[k] > most) { most = worth[k]; best = (int)k; }
    }
    if (best < 0) return "Об этом в руководстве ничего нет. Главы:\n" + names("");
  }
  std::string s(c[best].all.p, c[best].all.n);
  if (s.compare(0, 6, "## 11.") == 0 && s[6] >= '1' && s[6] <= '4' && s[7] == ' ') return "Главы 11.1-11.4 уже перед тобой целиком: это описание инструмента draw_scene.";
  if (s.size() > kChapterMax) { size_t n = kChapterMax; while (n && ((unsigned char)s[n] & 0xC0) == 0x80) n--; s.resize(n); }
  std::string more;
  for (int turn = 0; turn < 3; turn++) {                                  // where else it is spoken of
    int k = -1, w = 10;
    for (size_t j = 0; j < c.size(); j++) if ((int)j != best && worth[j] > w) { w = worth[j]; k = (int)j; }
    if (k < 0) break;
    worth[k] = 0;
    more += (more.empty() ? "" : "; ") + std::string(c[k].head.p, c[k].head.n);
  }
  if (!more.empty() && s.size() + more.size() < kChapterMax + 150) s += "\nЕщё об этом: " + more;
  return s;
}
}  // namespace guide
