// radio_proto — адреса и заголовки радиостанций (ADD-100). Без ESPHome и сети, проверяется на компьютере.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace ns32_radio {

struct Url { bool tls = false; std::string host, path; uint16_t port = 0; };
bool parse_url(const std::string &s, Url &u);                       // только http и https, без имени и пароля в адресе
std::string request_text(const Url &u);                             // HTTP/1.0: ответ без «chunked»

enum Codec : uint8_t { CODEC_NONE, CODEC_AAC, CODEC_MP3 };
// Заголовок ответа. Старые серверы Shoutcast отвечают «ICY 200 OK», поэтому разбор свой.
struct Head { int code = 0; std::string type, location, name; uint32_t metaint = 0, kbps = 0; };
size_t parse_head(const char *p, size_t n, Head &h);                // 0 = ещё не весь; иначе длина заголовка вместе с пустой строкой
Codec codec_by_type(const std::string &type);
Codec codec_by_bytes(const uint8_t *p, size_t n);                   // по первым байтам звука, если тип не назван
static constexpr size_t MAX_HEAD = 8192;

// ---- v1.1.1: списки, перенаправления, названия песен ----
std::string join_url(const Url &base, const std::string &to);       // адрес из заголовка Location или из списка
bool is_playlist(const std::string &type, const std::string &path);
std::string playlist_url(const std::string &body, std::string &err);   // первый адрес из .pls или .m3u; HLS не поддерживается
std::string icy_title(const std::string &meta);                     // StreamTitle, всегда в UTF-8
uint32_t backoff_ms(int tries);                                     // 1, 2, 4, 8, 15, 30, 30… с

// Названия песен вставлены прямо в звук: каждые metaint байт — длина и текст. Разделяет поток по любым кускам.
class IcyDemux {
 public:
  void begin(uint32_t metaint) { this->every_ = metaint; this->left_ = metaint; this->need_ = 0; this->meta_.clear(); this->head_ = false; }
  template<typename Audio, typename Meta> void feed(const uint8_t *p, size_t n, Audio audio, Meta meta) {
    if (this->every_ == 0) { audio(p, n); return; }
    while (n) {
      if (this->need_) { const size_t k = n < this->need_ ? n : this->need_; this->meta_.append(reinterpret_cast<const char *>(p), k); p += k; n -= k; this->need_ -= k; if (!this->need_) { meta(this->meta_); this->meta_.clear(); this->left_ = this->every_; } continue; }
      if (this->left_ == 0) { this->need_ = size_t(*p) * 16; p++; n--; if (!this->need_) this->left_ = this->every_; continue; }
      const size_t k = n < this->left_ ? n : this->left_; audio(p, k); p += k; n -= k; this->left_ -= k;
    }
  }
 protected:
  uint32_t every_{0}, left_{0};
  size_t need_{0};
  std::string meta_;
  bool head_{false};
};

}  // namespace ns32_radio
