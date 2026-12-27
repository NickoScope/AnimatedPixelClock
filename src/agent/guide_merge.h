#pragma once
// ============================================================
// guide_merge.h - one guide for the agent, the owner's and the firmware's at once
// ============================================================
// PANEL.md lies whole in the panel's memory and the owner edits it. A new firmware brings its own text of it. Line by line:
//   a line the firmware wrote and no longer has       goes
//   a line that is new in the firmware                comes, after the line it follows there
//   a line the owner wrote or changed                 stays as it is
//   a line of the firmware's the owner has removed    stays away
// `was` are the sums of the lines the last firmware brought. No Arduino here: tools/claude_agent/test/guide_merge_test.cpp.
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

inline std::vector<std::string> guide_lines(const std::string &t) {
  std::vector<std::string> o;
  for (size_t a = 0; a < t.size();) {
    size_t b = t.find('\n', a);
    if (b == std::string::npos) b = t.size();
    size_t e = b;
    while (e > a && (t[e - 1] == ' ' || t[e - 1] == '\r' || t[e - 1] == '\t')) e--;
    o.push_back(t.substr(a, e - a));
    a = b + 1;
  }
  return o;
}
inline uint32_t guide_sum(const char *p, size_t n) {        // 0: an empty line, it is only the layout
  while (n && (p[n - 1] == ' ' || p[n - 1] == '\r' || p[n - 1] == '\t')) n--;
  if (!n) return 0;
  uint32_t h = 2166136261u;
  while (n--) h = (h ^ (unsigned char)*p++) * 16777619u;
  return h ? h : 1;
}
inline uint32_t guide_sum(const std::string &l) { return guide_sum(l.data(), l.size()); }
inline std::vector<uint32_t> guide_sums(const char *t) {     // at every start: no line is copied
  std::vector<uint32_t> o;
  for (const char *e; *t; t = *e ? e + 1 : e) {
    for (e = t; *e && *e != '\n';) e++;
    if (const uint32_t s = guide_sum(t, (size_t)(e - t))) o.push_back(s);
  }
  return o;
}
inline std::vector<uint32_t> guide_sums(const std::string &t) { return guide_sums(t.c_str()); }
inline std::string guide_merge(const std::string &own, const std::string &made, const std::vector<uint32_t> &was) {
  if (own.empty()) return made;
  { std::vector<uint32_t> a = guide_sums(own), b = was; std::sort(a.begin(), a.end()); std::sort(b.begin(), b.end()); if (a == b) return made; }   // the owner has not touched it
  const auto has = [](const std::vector<uint32_t> &v, uint32_t s) { return std::find(v.begin(), v.end(), s) != v.end(); };
  const auto head = [](const std::string &l) { return l.compare(0, 3, "## ") == 0; };
  const std::vector<uint32_t> now = guide_sums(made);
  std::vector<std::string> o;
  for (const std::string &l : guide_lines(own)) { const uint32_t s = guide_sum(l); if (!s || !has(was, s) || has(now, s)) o.push_back(l); }
  const auto find = [&](const std::string &l) { for (size_t i = 0; i < o.size(); i++) if (o[i] == l) return (int)i; return -1; };
  const std::vector<std::string> m = guide_lines(made);
  for (size_t i = 0; i < m.size(); i++) {
    const uint32_t s = guide_sum(m[i]);
    if (!s || has(was, s) || find(m[i]) >= 0) continue;
    int at = -1;
    if (head(m[i])) {                                        // a new chapter: before the one that follows it there, or last
      for (size_t k = i + 1; k < m.size() && at < 0; k++) if (head(m[k])) at = find(m[k]);
      if (at < 0) { at = (int)o.size(); if (at && !o.back().empty()) { o.push_back(""); at++; } o.push_back(m[i]); }
      else { o.insert(o.begin() + at, ""); o.insert(o.begin() + at, m[i]); }
      continue;
    }
    for (int k = (int)i - 1; k >= 0 && at < 0; k--) if (guide_sum(m[k])) { at = find(m[k]); if (head(m[k])) break; }
    if (at < 0) o.push_back(m[i]); else o.insert(o.begin() + at + 1, m[i]);
  }
  std::string t;
  bool blank = true;
  for (const std::string &l : o) { if (l.empty() && blank) continue; blank = l.empty(); t += l; t += '\n'; }
  while (t.size() > 1 && t[t.size() - 2] == '\n') t.pop_back();
  return t;
}
