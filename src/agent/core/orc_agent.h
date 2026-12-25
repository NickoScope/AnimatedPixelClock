// orc_agent.h: цикл агента. Одна заявка за раз, исполняется в одной задаче.
#pragma once
#include "orc_mem.h"
#include "orc_types.h"
#include "orc_stream.h"
#include "orc_memory.h"
#include "orc_tools.h"

namespace orc {

struct Config {
    char     api_key[160];
    char     model[48];
    char     host[64];
    char     effort[8];               // "" не отправлять
    uint16_t port;
    uint16_t max_tokens;
    uint8_t  max_calls;               // успешных запросов к Claude на заявку
    uint8_t  max_retries;             // повторов при сбое на заявку
    uint8_t  max_searches;            // веб-поисков на заявку, 0 выключить
    uint32_t deadline_ms;             // на всю заявку
    uint32_t idle_ms;                 // тишина в потоке
    uint32_t connect_ms;
    uint32_t reserve_ms;              // столько оставляем на последний запрос
    Config();
};

class Agent {
public:
    enum { TEXT_MAX = 3900 };         // буфер fx29 на H743 4096 Б
    struct Deps { MemPool &pool; Transport &net; Clock &clock; Cancel &cancel; World &world; Memory &memory; Quota &quota; Sink &sink; };
    Agent(const Deps &d, const Config &c) : d_(d), c_(c), draw_(false), drawn_(false), web_off_(false) {}
    void set_config(const Config &c) { c_ = c; web_off_ = false; }
    Outcome run(const AskRequest &r);
private:
    enum class Step : uint8_t { Ok, Retry, Fatal, NoWeb };
    void build_head(const AskRequest &r, Buf &head);
    void build_user(const AskRequest &r, Buf &msgs);
    Step call(const AskRequest &r, const Buf &head, const Buf &msgs, bool last, MessageBuilder &mb, Outcome &o, int &retry_after);
    Step http_error(int status, const Buf &body, Outcome &o);
    bool run_tools(const AskRequest &r, const Buf &content, Buf &msgs, Outcome &o);
    bool allowed(const AskRequest &r, int i) const;
    bool wait(const AskRequest &r, uint32_t ms);
    bool gone(const AskRequest &r) { return d_.cancel.cancelled(r.id); }
    uint32_t left() { uint32_t e = d_.clock.now_ms() - t0_; return e >= c_.deadline_ms ? 0 : c_.deadline_ms - e; }
    Deps d_; Config c_;
    uint32_t t0_; bool web_, draw_, drawn_, web_off_, web_used_, billed_; uint8_t used_[8];
};

// Приведение текста к виду для векторного экрана. Меняет буфер на месте, возвращает длину.
size_t clean_text(char *s, size_t n, size_t max);
// Только для экрана H743: в его шрифте есть А-Я, а-я, Ё, ё, латиница, цифры и . , : - + / % ? ! ' \\ ^ ~
// Кавычек, скобок и точки с запятой нет. Тире, «ёлочки», é, ° и прочее
// заменяются похожими знаками или убираются, иначе на их месте пустота. Возвращает длину.
size_t screen_text(char *s, size_t n);

}  // namespace orc
