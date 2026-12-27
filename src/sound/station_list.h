// station_list.h — избранные станции (ADD-100 §3.4). Без ESPHome, проверяется на компьютере.
//   Файл: строка «#ns32-radio 1», дальше «адрес TAB название TAB сведения». Порядок строк — порядок станций.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>
#include "radio_proto.h"

namespace ns32_radio {

struct Station { std::string url, name, info; };

class StationList {
 public:
  static constexpr size_t MAX = 64, MAX_URL = 500, MAX_NAME = 80, MAX_INFO = 40, MAX_FILE = 48 * 1024;
  static constexpr const char *HEAD = "#ns32-radio 1";
  // «адрес TAB название TAB сведения» → станция; false: адрес негоден
  static bool parse(const std::string &l, Station &s) {
    const size_t a = l.find('\t'), b = a == std::string::npos ? a : l.find('\t', a + 1);
    s.url = l.substr(0, a); s.name = a == std::string::npos ? "" : cut(l.substr(a + 1, b == std::string::npos ? b : b - a - 1), MAX_NAME); s.info = b == std::string::npos ? "" : cut(l.substr(b + 1), MAX_INFO);
    Url u; if (s.url.size() > MAX_URL || !parse_url(s.url, u)) return false;
    if (s.name.empty()) s.name = u.host;
    return true;
  }
  bool load(const std::string &t) {                          // чужой или пустой файл — пустой список
    this->v_.clear();
    if (t.compare(0, strlen(HEAD), HEAD) != 0) return false;
    for (size_t at = t.find('\n'); at != std::string::npos && at + 1 < t.size() && this->v_.size() < MAX;) {
      const size_t e = t.find('\n', ++at); Station s;
      if (e == std::string::npos) break;                      // строка без конца — недописанная
      if (parse(t.substr(at, e - at), s) && this->find(s.url) < 0) this->v_.push_back(s);
      at = e;
    }
    return true;
  }
  std::string text() const { std::string o = std::string(HEAD) + "\n"; for (size_t i = 0; i < this->v_.size(); i++) o += this->line(i); return o; }
  std::string line(size_t i) const { const Station &s = this->v_[i]; return s.url + "\t" + s.name + "\t" + s.info + "\n"; }
  int find(const std::string &url) const { for (size_t i = 0; i < this->v_.size(); i++) if (this->v_[i].url == url) return i; return -1; }
  bool add(const Station &s) { const int i = this->find(s.url); if (i >= 0) { this->v_[i] = s; return true; } if (this->v_.size() >= MAX) return false; this->v_.push_back(s); return true; }
  bool del(size_t i) { if (i >= this->v_.size()) return false; this->v_.erase(this->v_.begin() + i); return true; }
  bool move(size_t a, size_t b) { if (a >= this->v_.size() || b >= this->v_.size()) return false; Station s = this->v_[a]; this->v_.erase(this->v_.begin() + a); this->v_.insert(this->v_.begin() + b, s); return true; }
  int step(int now, int d) const { const int n = this->v_.size(); return n == 0 ? -1 : now < 0 ? (d > 0 ? 0 : n - 1) : (now + d + n) % n; }
  size_t size() const { return this->v_.size(); }
  const Station &at(size_t i) const { return this->v_[i]; }

 protected:
  static std::string cut(const std::string &in, size_t max) {
    std::string o; for (char c : in) if ((uint8_t) c >= 32 && c != 127) o += c;
    if (o.size() > max) { size_t n = max; while (n && ((uint8_t) o[n] & 0xC0) == 0x80) n--; o.resize(n); }
    return o;
  }
  std::vector<Station> v_;
};

}  // namespace ns32_radio
