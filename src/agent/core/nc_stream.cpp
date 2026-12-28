#include "nc_stream.h"
#include <stdlib.h>
#include <strings.h>

namespace nc {

// ---------------- HTTP ----------------
void HttpReader::reset() { st_ = STATUS; ll_ = 0; code_ = 0; retry_ = -1; left_ = -1; chunked_ = false; }

bool HttpReader::line(char c) {
    if (c == '\n') { if (ll_ && ln_[ll_ - 1] == '\r') ll_--; ln_[ll_] = 0; ll_ = 0; return true; }
    if (ll_ < sizeof(ln_) - 1) ln_[ll_++] = c;        // хвост длинного заголовка нам не нужен
    return false;
}

bool HttpReader::feed(const char *p, size_t n, Sink &out) {
    size_t i = 0;
    while (i < n) {
        switch (st_) {
            case STATUS:
                if (!line(p[i++])) break;
                if (strncmp(ln_, "HTTP/1.", 7) || strlen(ln_) < 12) return false;
                code_ = atoi(ln_ + 9);
                if (code_ < 100 || code_ > 599) return false;
                st_ = HEADERS;
                break;
            case HEADERS: {
                if (!line(p[i++])) break;
                if (!ln_[0]) {
                    if (code_ < 200) { st_ = STATUS; break; }      // 100 Continue
                    st_ = chunked_ ? CH_SIZE : (left_ == 0 ? DONE : BODY);
                    break;
                }
                char *c = strchr(ln_, ':');
                if (!c) break;
                *c++ = 0;
                while (*c == ' ' || *c == '\t') c++;
                if (!strcasecmp(ln_, "content-length")) left_ = atol(c);
                else if (!strcasecmp(ln_, "transfer-encoding")) chunked_ = has_ci(c, "chunked");
                else if (!strcasecmp(ln_, "retry-after") && *c >= '0' && *c <= '9') retry_ = atoi(c);
                break;
            }
            case BODY: {
                size_t k = n - i;
                if (left_ >= 0 && k > (size_t)left_) k = (size_t)left_;
                if (!out.on_body(p + i, k)) return false;
                i += k;
                if (left_ >= 0 && (left_ -= (long)k) == 0) st_ = DONE;
                break;
            }
            case CH_SIZE: {
                if (!line(p[i++])) break;
                char *e; unsigned long v = strtoul(ln_, &e, 16);
                if (e == ln_ || ln_[0] == '-' || v > 0x4000000UL) return false;
                left_ = (long)v;
                st_ = v ? CH_DATA : CH_TRAILER;
                break;
            }
            case CH_DATA: {
                size_t k = n - i;
                if (k > (size_t)left_) k = (size_t)left_;
                if (!out.on_body(p + i, k)) return false;
                i += k;
                if ((left_ -= (long)k) == 0) st_ = CH_CRLF;
                break;
            }
            case CH_CRLF:
                if (!line(p[i++])) break;
                if (ln_[0]) return false;
                st_ = CH_SIZE;
                break;
            case CH_TRAILER:
                if (line(p[i++]) && !ln_[0]) st_ = DONE;
                break;
            case DONE: return true;                               // лишнее после тела
        }
    }
    return true;
}

// ---------------- SSE + блоки ----------------
MessageBuilder::MessageBuilder(MemPool &m, size_t lim)
    : line_(m, lim), data_(m, lim), out_(m, lim), text_(m, 32768), start_(m, 16384),
      acc_(m, lim), sig_(m, lim), cites_(m, lim), kind_(K_NONE), idx_(-1), started_(false), done_(false), text_reset_(false), cr_(false),
      cut_(false), stop_(Stop::None), err_(StreamErr::None) { memset(&use_, 0, sizeof use_); }

void MessageBuilder::begin() {
    line_.clear(); data_.clear(); out_.clear(); text_.clear(); start_.clear(); acc_.clear(); sig_.clear(); cites_.clear();
    kind_ = K_NONE; idx_ = -1; started_ = done_ = text_reset_ = cr_ = cut_ = false;
    err_ = StreamErr::None; out_.putc('[');
    if (out_.bad()) err_ = StreamErr::Memory;
    stop_ = Stop::None; memset(&use_, 0, sizeof use_);
}
void MessageBuilder::drop() {
    line_.release(); data_.release(); out_.release(); text_.release(); start_.release(); acc_.release(); sig_.release(); cites_.release();
}

bool MessageBuilder::on_body(const char *p, size_t n) {
    if (err_ != StreamErr::None) return false;
    size_t from = 0;
    for (size_t i = 0; i < n; i++) {
        if (cr_ && p[i] == '\n') { cr_ = false; from = i + 1; continue; }     // пара CR LF
        cr_ = false;
        if (p[i] != '\n' && p[i] != '\r') continue;
        cr_ = p[i] == '\r';
        if (!line_.put(p + from, i - from)) return fail(StreamErr::Memory);
        from = i + 1;
        if (!sse_line()) return false;
        line_.clear();
    }
    if (from < n && !line_.put(p + from, n - from)) return fail(StreamErr::Memory);
    return true;
}

bool MessageBuilder::sse_line() {
    const char *s = line_.c_str(); size_t n = line_.size();
    if (n == 0) {                                      // конец события
        if (!data_.size()) return true;
        bool ok = event(Span(data_.c_str(), data_.size()));
        data_.clear();
        return ok;
    }
    if (n >= 5 && !memcmp(s, "data:", 5)) {            // имя события повторено в поле type
        s += 5; n -= 5;
        if (n && *s == ' ') { s++; n--; }
        if (!data_.size() && json_valid(s, n)) return event(Span(s, n));   // обычный случай: без второй копии
        if (data_.size()) data_.putc('\n');
        if (!data_.put(s, n)) return fail(StreamErr::Memory);
    }
    return true;
}

void MessageBuilder::usage(Span u) {
    if (!u.ok()) return;
    int a = json_int(json_get(u, "input_tokens"), -1);
    if (a >= 0) {
        use_.write = (uint32_t)json_int(json_get(u, "cache_creation_input_tokens"), 0);
        use_.read = (uint32_t)json_int(json_get(u, "cache_read_input_tokens"), 0);
        use_.in = (uint32_t)a + use_.write + use_.read;
    }
    int o = json_int(json_get(u, "output_tokens"), -1);
    if (o >= 0) use_.out = (uint32_t)o;
    int w = json_int(json_get(json_get(u, "server_tool_use"), "web_search_requests"), -1);
    if (w >= 0) use_.searches = (uint32_t)w;
}

bool MessageBuilder::event(Span d) {
    if (done_) return true;
    if (!json_valid(d.p, d.n)) return fail(StreamErr::Protocol);
    Span t = json_get(d, "type");
    if (json_is(t, "ping")) return true;
    if (json_is(t, "message_start")) {
        if (started_) return fail(StreamErr::Protocol);
        started_ = true;
        usage(json_get(json_get(d, "message"), "usage"));
        return true;
    }
    if (json_is(t, "error")) {
        Span et = json_get(json_get(d, "error"), "type");
        return fail(json_is(et, "overloaded_error") || json_is(et, "rate_limit_error")
                    ? StreamErr::Overloaded : StreamErr::Server);
    }
    bool start = json_is(t, "content_block_start"), delta = json_is(t, "content_block_delta"),
         end = json_is(t, "content_block_stop"), md = json_is(t, "message_delta"), ms = json_is(t, "message_stop");
    if (!start && !delta && !end && !md && !ms) return true;       // новые события пропускаем
    if (!started_) return fail(StreamErr::Protocol);
    if (start) return block_start(d);
    if (delta || end) {
        if (kind_ == K_NONE || json_int(json_get(d, "index"), -2) != idx_) return fail(StreamErr::Protocol);
        return delta ? block_delta(d) : block_stop();
    }
    if (md) {
        Span r = json_get(json_get(d, "delta"), "stop_reason");
        if (json_is(r, "end_turn") || json_is(r, "stop_sequence")) stop_ = Stop::EndTurn;
        else if (json_is(r, "tool_use")) stop_ = Stop::ToolUse;
        else if (json_is(r, "pause_turn")) stop_ = Stop::PauseTurn;
        else if (json_is(r, "max_tokens") || json_is(r, "model_context_window_exceeded")) stop_ = Stop::MaxTokens;
        else if (json_is(r, "refusal")) stop_ = Stop::Refusal;
        else if (r.ok() && r.n && r.p[0] == '"') stop_ = Stop::Other;
        usage(json_get(d, "usage"));
        return true;
    }
    // message_stop. Открытый блок допустим только у обрезанного ответа.
    if (stop_ == Stop::None || (kind_ != K_NONE && stop_ != Stop::MaxTokens && stop_ != Stop::Refusal))
        return fail(StreamErr::Protocol);
    if (kind_ != K_NONE && !block_stop()) return false;
    if (cut_ && stop_ != Stop::MaxTokens && stop_ != Stop::Refusal) return fail(StreamErr::Protocol);
    if (!out_.putc(']')) return fail(StreamErr::Memory);
    done_ = true;
    return true;
}

bool MessageBuilder::block_start(Span d) {
    if (kind_ != K_NONE) return fail(StreamErr::Protocol);
    idx_ = json_int(json_get(d, "index"), -1);
    Span b = json_get(d, "content_block"), t = json_get(b, "type");
    if (idx_ < 0 || !t.ok()) return fail(StreamErr::Protocol);
    acc_.clear(); sig_.clear(); cites_.clear(); start_.clear();
    if (json_is(t, "text")) kind_ = K_TEXT;
    else if (json_is(t, "thinking")) kind_ = K_THINK;
    else if (json_is(t, "tool_use") || json_is(t, "server_tool_use")) kind_ = K_TOOL;
    else kind_ = K_WHOLE;                              // результат поиска, redacted_thinking, новые виды
    if (kind_ != K_TEXT && kind_ != K_THINK && !json_is(t, "redacted_thinking")) {
        text_.clear(); text_reset_ = true;             // текст до инструмента был рассуждением
    }
    if (kind_ == K_WHOLE) {                            // байт в байт, без второй копии
        if (out_.size() > 1) out_.putc(',');
        if (!out_.put(b.p, b.n)) return fail(StreamErr::Memory);
        return true;
    }
    if (!start_.put(b.p, b.n)) return fail(StreamErr::Memory);
    return true;
}

bool MessageBuilder::block_delta(Span d) {
    Span dl = json_get(d, "delta"), t = json_get(dl, "type");
    const char *key; Buf *to;
    if (json_is(t, "text_delta") && kind_ == K_TEXT) { key = "text"; to = &acc_; }
    else if (json_is(t, "input_json_delta") && kind_ == K_TOOL) { key = "partial_json"; to = &acc_; }
    else if (json_is(t, "thinking_delta") && kind_ == K_THINK) { key = "thinking"; to = &acc_; }
    else if (json_is(t, "signature_delta") && kind_ == K_THINK) { key = "signature"; to = &sig_; }
    else if (json_is(t, "citations_delta") && kind_ == K_TEXT) {
        Span c = json_get(dl, "citation");
        if (!c.ok()) return true;
        if (cites_.size()) cites_.putc(',');
        return cites_.put(c.p, c.n) ? true : fail(StreamErr::Memory);
    } else return fail(StreamErr::Protocol);           // неизвестная дельта: блок не вернуть без искажения
    Span v = json_get(dl, key);
    if (!v.ok()) return fail(StreamErr::Protocol);
    if (v.p[0] != '"') return fail(StreamErr::Protocol);
    return json_str(v, *to) ? true : fail(StreamErr::Memory);
}

bool MessageBuilder::block_stop() {
    Kind k = kind_; kind_ = K_NONE;
    if (k == K_WHOLE) return true;
    if (k == K_TEXT) {
        if (!acc_.size()) return true;                 // пустой текстовый блок сервер назад не принимает
        if (!text_.put(acc_.c_str(), acc_.size())) return fail(StreamErr::Memory);
    }
    if (k == K_THINK && !sig_.size() && json_get(Span(start_.c_str(), start_.size()), "signature").n <= 2) cut_ = true;   // размышление без подписи вернуть нельзя
    if (out_.size() > 1) out_.putc(',');
    out_.putc('{');
    bool first = true, cites_done = false;
    JsonIter it(Span(start_.c_str(), start_.size()));
    while (it.next()) {
        #define KEY(x) (it.key.n == sizeof(x) - 1 && !memcmp(it.key.p, x, sizeof(x) - 1))
        if (!first) out_.putc(',');
        first = false;
        out_.putc('"'); out_.put(it.key.p, it.key.n); out_.put("\":", 2);
        if (k == K_TEXT && KEY("text")) out_.put_jstr(acc_.c_str(), acc_.size());
        else if (k == K_TEXT && KEY("citations") && cites_.size()) {
            out_.putc('['); out_.put(cites_.c_str(), cites_.size()); out_.putc(']'); cites_done = true;
        }
        else if (k == K_THINK && KEY("thinking") && acc_.size()) out_.put_jstr(acc_.c_str(), acc_.size());
        else if (k == K_THINK && KEY("signature") && sig_.size()) out_.put_jstr(sig_.c_str(), sig_.size());
        else if (k == K_TOOL && KEY("input") && acc_.size()) {
            const char *s = acc_.c_str();
            if (s[0] == '{' && json_valid(s, acc_.size())) out_.put(s, acc_.size());
            else { out_.put("{}", 2); cut_ = true; }      // причина обрыва придёт позже, в message_delta
        }
        else out_.put(it.val.p, it.val.n);
        #undef KEY
    }
    if (k == K_TEXT && cites_.size() && !cites_done) {
        out_.put(",\"citations\":["); out_.put(cites_.c_str(), cites_.size()); out_.putc(']');
    }
    return out_.putc('}') ? true : fail(StreamErr::Memory);
}

}  // namespace nc
