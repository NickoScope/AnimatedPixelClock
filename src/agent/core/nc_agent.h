// nc_agent.h: цикл агента. Одна заявка за раз, исполняется в одной задаче.
#pragma once
#include "nc_mem.h"
#include "nc_types.h"
#include "nc_stream.h"
#include "nc_memory.h"
#include "nc_tools.h"

namespace nc {

enum class Cache : uint8_t { Off, Tools, All };       // All: ещё и правила, и растущий разговор внутри вопроса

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
    uint16_t scene_text;              // знаков в ответе, к которому есть рисунок
    Cache    cache;
    uint16_t facts_bytes;             // столько памяти о хозяине идёт с вопросом, остальное находит поиск
    const char *facts_always;         // о чём записи нужны всегда: слова через пробел
    Right    rights[RISKS];           // по Risk. По умолчанию: своё и дом можно, наружу и деньги спросить
    uint8_t  search_topics;           // темы барабана, которым нужен веб-поиск, по биту на тему
    uint8_t  search_topics_auto;      // и те же для автосмены
    Config();
};

class Agent {
public:
    enum { ASK_MS = 10 * 60 * 1000, ASKS = 3, WHAT_MAX = 700 };      // сколько ждём «да», сколько действий и байт на одно в вопросе
    enum { TEXT_MAX = 3900 };         // буфер fx29 на H743 4096 Б
    struct Deps { MemPool &pool; Transport &net; Clock &clock; Cancel &cancel; World &world; Memory &memory; Quota &quota; Sink &sink; ToolSet tools; };
    Agent(const Deps &d, const Config &c) : d_(d), c_(c), draw_(false), drawn_(false), web_off_(false), used_(nullptr), ask_(d.pool, 24576), asks_(0), ask_session_(0), ask_ms_(0) {}
    void set_config(const Config &c) { c_ = c; web_off_ = false; }
    Outcome run(const AskRequest &r);
    // Забыть вопрос о разрешении, который ждёт «да»: разговор ушёл дальше мимо агента. Из той же задачи, что run().
    void drop_ask() { ask_.release(); asks_ = 0; }
private:
    enum class Step : uint8_t { Ok, Retry, Fatal, NoWeb };
    void build_head(const AskRequest &r, Buf &head);
    void build_user(const AskRequest &r, const Buf &note, Buf &msgs);
    Step call(const AskRequest &r, const Buf &head, const Buf &msgs, bool last, MessageBuilder &mb, Outcome &o, int &retry_after);
    Step http_error(int status, const Buf &body, Outcome &o);
    bool run_tools(const AskRequest &r, const Buf &content, Buf &msgs, Outcome &o, Buf &say, Buf &question);
    bool allowed(const AskRequest &r, int i) const;
    Right right(const AskRequest &r, Risk k);
    bool do_approved(const AskRequest &r, Outcome &o, Buf &note, bool &good);
    bool wait(const AskRequest &r, uint32_t ms);
    bool gone(const AskRequest &r) { return d_.cancel.cancelled(r.id); }
    uint32_t left() { uint32_t e = d_.clock.now_ms() - t0_; return e >= c_.deadline_ms ? 0 : c_.deadline_ms - e; }
    Deps d_; Config c_;
    uint32_t t0_; bool web_, draw_, drawn_, web_off_, web_used_, billed_; uint8_t *used_;
    Buf ask_; int asks_; uint32_t ask_session_, ask_ms_;      // вызовы, которые ждут «да», как есть
};

// Ответ хозяина на вопрос прибора: 1 да, -1 нет, 0 что-то другое. Судит код, а не модель.
int yes_or_no(const char *text);

// Приведение текста к виду для векторного экрана. Меняет буфер на месте, возвращает длину.
size_t clean_text(char *s, size_t n, size_t max);
// Только для экрана H743: в его шрифте есть А-Я, а-я, Ё, ё, латиница, цифры и . , : - + / % ? ! ' \\ ^ ~
// Кавычек, скобок и точки с запятой нет. Тире, «ёлочки», é, ° и прочее
// заменяются похожими знаками или убираются, иначе на их месте пустота. Возвращает длину.
size_t screen_text(char *s, size_t n);

}  // namespace nc
