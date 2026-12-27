#include "radio_proto.h"
#include <cstdlib>
#include <cctype>
#include <cstring>

namespace ns32_radio {

static std::string lower(std::string s) { for (char &c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
static std::string trim(const std::string &s) { const size_t a = s.find_first_not_of(" \t\r\n"); return a == std::string::npos ? "" : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1); }

bool parse_url(const std::string &in, Url &u) {
  const std::string s = trim(in);
  u = Url{};
  if (s.size() > 1000) return false;
  for (char c : s) if ((uint8_t) c <= 32 || c == 127) return false;                    // пробел или перевод строки подделали бы заголовок запроса
  const std::string low = lower(s.substr(0, 8));
  size_t i;
  if (low.compare(0, 7, "http://") == 0) i = 7;
  else if (low == "https://") { i = 8; u.tls = true; }
  else return false;
  const size_t e = s.find_first_of("/?#", i);
  std::string auth = s.substr(i, e == std::string::npos ? std::string::npos : e - i);
  u.path = e == std::string::npos ? "/" : s.substr(e, s.find('#', e) == std::string::npos ? std::string::npos : s.find('#', e) - e);
  if (u.path.empty() || u.path[0] != '/') u.path = "/" + u.path;
  if (auth.empty() || auth.find('@') != std::string::npos) return false;
  const size_t c = auth.rfind(':');
  u.port = u.tls ? 443 : 80;
  if (c != std::string::npos) {
    char *end; const long p = strtol(auth.c_str() + c + 1, &end, 10);
    if (*end || p < 1 || p > 65535 || auth.size() == c + 1) return false;
    u.port = p; auth.resize(c);
  }
  for (char x : auth) if (!((x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z') || (x >= '0' && x <= '9') || x == '.' || x == '-' || x == '_')) return false;
  u.host = auth;
  return !u.host.empty() && u.host.size() < 128;
}
std::string request_text(const Url &u) {
  const bool plain = u.port == (u.tls ? 443 : 80);
  return "GET " + u.path + " HTTP/1.0\r\nHost: " + u.host + (plain ? "" : ":" + std::to_string(u.port)) + "\r\nUser-Agent: NickoScope-Matrix\r\nAccept: */*\r\nIcy-MetaData: 1\r\nConnection: close\r\n\r\n";
}

size_t parse_head(const char *p, size_t n, Head &h) {
  size_t end = 0;
  for (size_t i = 0; i + 1 < n && !end; i++) if (p[i] == '\n' && (p[i + 1] == '\n' || (p[i + 1] == '\r' && i + 2 < n && p[i + 2] == '\n'))) end = i + (p[i + 1] == '\n' ? 2 : 3);
  if (!end) return 0;
  h = Head{};
  size_t at = 0; bool first = true;
  while (at < end) {
    const char *e = static_cast<const char *>(memchr(p + at, '\n', end - at));
    const std::string l = trim(std::string(p + at, (e ? e - p : end) - at));
    at = (e ? e - p : end) + 1;
    if (first) { first = false; const size_t s = l.find(' '); if ((l.compare(0, 5, "HTTP/") == 0 || l.compare(0, 4, "ICY ") == 0) && s != std::string::npos) h.code = atoi(l.c_str() + s + 1); continue; }
    const size_t c = l.find(':'); if (c == std::string::npos) continue;
    const std::string k = lower(l.substr(0, c)), v = trim(l.substr(c + 1));
    if (k == "content-type") h.type = lower(v.substr(0, v.find(';')));
    else if (k == "location") h.location = v;
    else if (k == "icy-name") h.name = v.substr(0, 120);
    else if (k == "icy-br") h.kbps = strtoul(v.c_str(), nullptr, 10);
    else if (k == "icy-metaint") h.metaint = strtoul(v.c_str(), nullptr, 10);
  }
  h.type = trim(h.type);
  return end;
}
Codec codec_by_type(const std::string &t) {
  if (t.find("aac") != std::string::npos) return CODEC_AAC;                                    // audio/aac, aacp, x-aac, x-hx-aac-adts
  if (t == "audio/mpeg" || t == "audio/mp3" || t == "audio/x-mpeg" || t == "audio/mpeg3") return CODEC_MP3;
  return CODEC_NONE;
}
Codec codec_by_bytes(const uint8_t *p, size_t n) {
  if (n >= 3 && !memcmp(p, "ID3", 3)) return CODEC_MP3;
  for (size_t i = 0; i + 7 <= n; i++) {
    if (p[i] != 0xFF) continue;
    if ((p[i + 1] & 0xF6) == 0xF0 && (p[i + 2] >> 2 & 15) < 13) {                              // ADTS: проверяем и следующий заголовок
      const size_t len = (size_t(p[i + 3] & 3) << 11) | (size_t(p[i + 4]) << 3) | (p[i + 5] >> 5);
      if (len > 7 && i + len + 1 < n && p[i + len] == 0xFF && (p[i + len + 1] & 0xF6) == 0xF0) return CODEC_AAC;
    }
    if ((p[i + 1] & 0xE6) == 0xE2 && (p[i + 2] >> 4) != 15 && (p[i + 2] >> 4) != 0 && (p[i + 2] >> 2 & 3) != 3) return CODEC_MP3;   // Layer III
  }
  return CODEC_NONE;
}

std::string join_url(const Url &b, const std::string &in) {
  const std::string to = trim(in);
  if (to.empty()) return "";
  if (lower(to.substr(0, 7)) == "http://" || lower(to.substr(0, 8)) == "https://") return to;
  const std::string scheme = b.tls ? "https:" : "http:";
  if (to.compare(0, 2, "//") == 0) return scheme + to;
  const std::string root = scheme + "//" + b.host + (b.port == (b.tls ? 443 : 80) ? "" : ":" + std::to_string(b.port));
  if (to[0] == '/') return root + to;
  const std::string dir = b.path.substr(0, b.path.find('?'));
  return root + dir.substr(0, dir.rfind('/') + 1) + to;
}
bool is_playlist(const std::string &t, const std::string &path) {
  if (t.find("scpls") != std::string::npos || t.find("mpegurl") != std::string::npos || t == "application/pls+xml") return true;
  if (t.compare(0, 6, "audio/") == 0) return false;
  std::string p = lower(path.substr(0, path.find('?')));
  auto ends = [&](const char *e) { const size_t n = strlen(e); return p.size() >= n && p.compare(p.size() - n, n, e) == 0; };
  return ends(".pls") || ends(".m3u") || ends(".m3u8");
}
std::string playlist_url(const std::string &body, std::string &err) {
  if (body.find("#EXT-X-") != std::string::npos) { err = "HLS is not supported"; return ""; }
  size_t at = 0;
  while (at < body.size()) {
    size_t e = body.find_first_of("\r\n", at); if (e == std::string::npos) e = body.size();
    std::string l = trim(body.substr(at, e - at)); at = e + 1;
    if (l.compare(0, 3, "\xEF\xBB\xBF") == 0) l = l.substr(3);
    const std::string low = lower(l.substr(0, 8));
    if (low.compare(0, 4, "file") == 0) { const size_t q = l.find('='); if (q != std::string::npos) l = trim(l.substr(q + 1)); }
    else if (l.empty() || l[0] == '#' || l[0] == '[') continue;
    else { const size_t q = l.find('='); size_t k = 0; while (k < q && k < l.size() && isalnum((uint8_t) l[k])) k++; if (q != std::string::npos && k == q) continue; }   // Title1=, Version= и подобные
    if (!l.empty()) return l;
  }
  err = "empty playlist";
  return "";
}
static bool utf8_ok(const std::string &s) {
  for (size_t i = 0; i < s.size();) {
    const uint8_t c = s[i]; const int n = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 && c > 0xC1 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 && c < 0xF5 ? 3 : -1;
    if (n < 0 || i + n >= s.size() + (n == 0)) return false;
    for (int k = 1; k <= n; k++) if (((uint8_t) s[i + k] & 0xC0) != 0x80) return false;
    i += n + 1;
  }
  return true;
}
static void put_utf8(std::string &o, uint32_t c) { if (c < 0x80) o += (char) c; else if (c < 0x800) { o += (char) (0xC0 | c >> 6); o += (char) (0x80 | (c & 63)); } else { o += (char) (0xE0 | c >> 12); o += (char) (0x80 | (c >> 6 & 63)); o += (char) (0x80 | (c & 63)); } }
std::string icy_title(const std::string &m) {
  size_t a = m.find("StreamTitle='"); if (a == std::string::npos) return "";
  a += 13; size_t e = m.find("';", a); if (e == std::string::npos) e = m.find('\0', a); if (e == std::string::npos) e = m.size();
  std::string s = trim(m.substr(a, e - a));
  if (!utf8_ok(s)) {                                                                            // старые станции: русские шлют CP1251, остальные Latin-1
    size_t high = 0, letters = 0; for (uint8_t c : s) { high += c >= 0xC0; letters += c >= 0xC0 || (c | 32) - 'a' < 26u; }
    const bool rus = high * 2 > letters; std::string o;
    for (uint8_t c : s) put_utf8(o, c < 0x80 ? c : rus ? (c >= 0xC0 ? c + 0x350 : c == 0xA8 ? 0x401 : c == 0xB8 ? 0x451 : c == 0xAB || c == 0xBB ? c : c == 0x96 || c == 0x97 ? 0x2014 : '?') : c < 0xA0 ? '?' : c);
    s = o;
  }
  std::string o; for (char c : s) if ((uint8_t) c >= 32 && c != 127) o += c;
  if (o.size() > 160) { size_t n = 160; while (n && ((uint8_t) o[n] & 0xC0) == 0x80) n--; o.resize(n); }
  return o;
}
uint32_t backoff_ms(int n) { static const uint8_t S[] = {1, 2, 4, 8, 15, 30}; return S[n < 0 ? 0 : n > 5 ? 5 : n] * 1000u; }

}  // namespace ns32_radio
