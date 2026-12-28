// nc_stream.h: ответ сервера. HttpReader снимает HTTP (в том числе chunked),
// SseReader собирает строки любой длины, MessageBuilder собирает блоки Claude.
#pragma once
#include "nc_mem.h"
#include "nc_json.h"

namespace nc {

class HttpReader {
public:
    struct Sink { virtual ~Sink() {} virtual bool on_body(const char *p, size_t n) = 0; };
    HttpReader() { reset(); }
    void reset();
    bool feed(const char *p, size_t n, Sink &out);   // false: неверный ответ или отказ приёмника
    bool have_headers() const { return st_ >= BODY; }
    int  status() const { return code_; }
    bool finished() const { return st_ == DONE; }    // тело получено целиком
    bool until_close() const { return st_ == BODY && !chunked_ && left_ < 0; }
    int  retry_after_s() const { return retry_; }
private:
    enum St { STATUS, HEADERS, BODY, CH_SIZE, CH_DATA, CH_CRLF, CH_TRAILER, DONE };
    bool line(char c);           // true: строка готова в ln_
    St st_; char ln_[256]; size_t ll_; int code_, retry_; long left_; bool chunked_;
};

struct Usage { uint32_t in, out, searches, write, read; };      // in: весь вход, вместе с кэшем

enum class Stop : uint8_t { None, EndTurn, ToolUse, PauseTurn, MaxTokens, Refusal, Other };
enum class StreamErr : uint8_t { None, Protocol, Memory, Overloaded, Server };

class MessageBuilder : public HttpReader::Sink {
public:
    MessageBuilder(MemPool &m, size_t response_limit);
    void begin();                                     // новый ответ
    void drop();                                      // вернуть память
    bool on_body(const char *p, size_t n) override;   // поток SSE
    bool complete() const { return done_ && err_ == StreamErr::None; }
    StreamErr error() const { return err_; }
    Stop stop() const { return stop_; }
    const Usage &usage() const { return use_; }
    // Массив content целиком, готов к возврату в запрос.
    const Buf &content() const { return out_; }
    // Текст после последнего инструмента. text_reset: до него в этом ответе был инструмент.
    const Buf &text() const { return text_; }
    bool text_reset() const { return text_reset_; }
private:
    enum Kind { K_NONE, K_TEXT, K_THINK, K_TOOL, K_WHOLE };
    bool sse_line();
    bool event(Span d);
    bool block_start(Span d);
    bool block_delta(Span d);
    bool block_stop();
    void usage(Span u);
    bool fail(StreamErr e) { if (err_ == StreamErr::None) err_ = e; return false; }
    Buf line_, data_, out_, text_, start_, acc_, sig_, cites_;
    Kind kind_; int idx_; bool started_, done_, text_reset_, cr_, cut_; Stop stop_; Usage use_; StreamErr err_;
};

}  // namespace nc
