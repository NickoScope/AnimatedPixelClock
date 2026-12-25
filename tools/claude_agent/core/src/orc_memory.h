// orc_memory.h: факты о хозяине, последние ответы, разговор, суточные пределы.
#pragma once
#include "orc_mem.h"
#include "orc_types.h"

namespace orc {

// Объект большой (около 40 КБ): держать в PSRAM. Страница читает его из другой задачи, поэтому замок внутри.
class Memory {
public:
    enum { FACTS = 30, FACT_BYTES = 241, FACT_CHARS = 120, RECENT = 20, RECENT_BYTES = 900,
           TURNS = 6, TURN_BYTES = 1601, TALK_MS = 15 * 60 * 1000 };
    enum class Add : uint8_t { Ok, Duplicate, Full, Bad, StoreFail };

    Memory(Lock &l, Store &s) : l_(l), s_(s) { wipe(); }
    void load(MemPool &m);
    Add  add_fact(MemPool &m, const char *text, uint16_t &id);
    bool forget(MemPool &m, uint16_t id);
    int  facts();
    void add_answer(MemPool &m, uint8_t topic, bool drum, const char *text, size_t n);
    // Сохранённый ответ барабана: сначала по теме, иначе любой.
    bool saved_answer(uint8_t topic, uint32_t seed, Buf &out);
    void talk_add(uint32_t session, uint32_t now, const char *q, const char *a);
    void talk_clear();
    // Для запроса к Claude
    void put_facts(Buf &out);                      // JSON-массив {"id","text"}
    void put_recent(Buf &out, int max_items);      // JSON-массив начал последних ответов
    void put_talk(Buf &out, uint32_t session, uint32_t now);   // элементы messages с запятой в конце
private:
    struct Fact { uint16_t id; char t[FACT_BYTES]; };
    struct Ans { uint8_t topic, drum; uint16_t n; char t[RECENT_BYTES + 1]; };
    struct Turn { bool user; char t[TURN_BYTES]; };
    void wipe();
    bool save_facts(MemPool &m);
    bool save_answers(MemPool &m);
    Lock &l_; Store &s_;
    Fact f_[FACTS]; int nf_; uint16_t next_;
    Ans a_[RECENT]; int na_;                       // a_[0] самый старый
    Turn t_[TURNS]; int nt_; uint32_t tsess_, tlast_;
};

struct QuotaLimits { uint16_t asks, automatic, searches; };
struct QuotaState { uint32_t day; uint16_t asks, automatic, searches; uint32_t in_tokens, out_tokens; };

class Quota {
public:
    Quota(Lock &l, Store &s, Clock &c, const QuotaLimits &lim) : l_(l), s_(s), c_(c), lim_(lim), dirty_(false), saved_ms_(0)
    { memset(&q_, 0, sizeof q_); }
    void load();
    bool take(bool automatic);                     // занять заявку
    void give_back(bool automatic);                // сервер так и не ответил
    uint16_t searches_left();
    void spend(uint32_t in, uint32_t out, uint32_t searches);
    void tick(bool force = false);                 // запись не чаще раза в 10 минут
    QuotaState state() { Guard g(l_); roll(); return q_; }
    void set_limits(const QuotaLimits &l) { Guard g(l_); lim_ = l; }
private:
    void roll();
    Lock &l_; Store &s_; Clock &c_; QuotaLimits lim_; QuotaState q_; bool dirty_; uint32_t saved_ms_;
};

}  // namespace orc
