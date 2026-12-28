// nc_memory.h: факты о хозяине, последние ответы, разговор, суточные пределы.
#pragma once
#include "nc_mem.h"
#include "nc_types.h"

namespace nc {

// Объект большой (около 120 КБ): держать в PSRAM. Страница читает его из другой задачи, поэтому замок внутри.
class Memory {
public:
    enum { FACTS = 160, FACT_BYTES = 401, FACT_CHARS = 200, KEY_BYTES = 49, RECENT = 20, RECENT_BYTES = 900,
           TURNS = 16, FULL_TURNS = 6, OLD_TURN = 300, TURN_BYTES = 1601, TALK_MS = 60 * 60 * 1000 };
    enum class Add : uint8_t { Ok, Duplicate, Replaced, Full, Bad, StoreFail };

    Memory(Lock &l, Store &s) : l_(l), s_(s) { wipe(); }
    // false: не хватило памяти. Тогда факты не меняются, чтобы не записать пустое поверх целого.
    bool load(MemPool &m);
    Add  add_fact(MemPool &m, const char *text, uint16_t &id) { return set_fact(m, "", text, id); }
    // Ключ это о чём запись: «хозяин.кофе», «правила.рисунки». Новая запись с тем же ключом заменяет старую, поэтому двух
    // противоречащих записей об одном не бывает. Без ключа запись просто добавляется.
    Add  set_fact(MemPool &m, const char *key, const char *text, uint16_t &id);
    bool forget(MemPool &m, uint16_t id);
    int  facts();
    void add_answer(MemPool &m, uint8_t topic, bool drum, const char *text, size_t n);
    // Сохранённый ответ барабана: сначала по теме, иначе любой.
    bool saved_answer(uint8_t topic, uint32_t seed, Buf &out);
    void talk_add(uint32_t session, uint32_t now, const char *q, const char *a);
    void talk_clear();
    // Разговор переживает перезапуск. epoch: секунды с 1970 года, 0 пока время неизвестно.
    bool talk_save(MemPool &m, uint32_t epoch);
    void talk_resume(uint32_t now, uint32_t epoch);          // прочитанное при загрузке: продолжить или забыть
    // Для запроса к Claude
    // JSON-массив {"id","key","text"}, не больше limit байт. Входят записи с ключами из always (слова через пробел), затем те,
    // у которых общие слова с вопросом, затем новые. Возвращает, сколько не вошло.
    int  put_facts(Buf &out, const char *question, const char *always, size_t limit);
    int  find_facts(Buf &out, const char *query, size_t limit);      // подходящие к словам, лучшие первыми; сколько
    void put_history(Buf &out);                    // JSON-массив {"topic","drum","text"}, новые первыми
    void put_recent(Buf &out, int max_items);      // JSON-массив начал последних ответов
    void put_talk(Buf &out, uint32_t session, uint32_t now);   // элементы messages с запятой в конце
private:
    struct Fact { uint16_t id; char k[KEY_BYTES], t[FACT_BYTES]; };
    struct Ans { uint8_t topic, drum; uint16_t n; char t[RECENT_BYTES + 1]; };
    struct Turn { bool user; char t[TURN_BYTES]; };
    void wipe();
    bool save_facts(MemPool &m);
    bool save_answers(MemPool &m);
    void put_fact(Buf &o, int i);
    int  pick(const char *q, const char *always, int16_t *rank);
    Lock &l_; Store &s_;
    Fact f_[FACTS]; int nf_; uint16_t next_;
    Ans a_[RECENT]; int na_;                       // a_[0] самый старый
    Turn t_[TURNS]; int nt_; uint32_t tsess_, tlast_, tsaved_;      // tsaved_: когда записан прочитанный разговор
    bool half_;                                    // файл фактов есть, но не прочитан
};

struct QuotaLimits { uint16_t asks, automatic, searches; uint32_t micro_usd; };      // micro_usd в сутки, 0: без предела
struct QuotaState { uint32_t day; uint16_t asks, automatic, searches; uint32_t in_tokens, out_tokens, micro_usd; };

class Quota {
public:
    Quota(Lock &l, Store &s, Clock &c, const QuotaLimits &lim) : l_(l), s_(s), c_(c), lim_(lim), dirty_(false), saved_ms_(0)
    { memset(&q_, 0, sizeof q_); }
    void load();
    bool take(bool automatic);                     // занять заявку
    void give_back(bool automatic);                // сервер так и не ответил
    uint16_t searches_left();
    void spend(uint32_t in, uint32_t out, uint32_t searches, uint32_t micro_usd);
    void tick(bool force = false);                 // запись не чаще раза в 10 минут
    QuotaState state() { Guard g(l_); roll(); return q_; }
    void set_limits(const QuotaLimits &l) { Guard g(l_); lim_ = l; }
private:
    void roll();
    Lock &l_; Store &s_; Clock &c_; QuotaLimits lim_; QuotaState q_; bool dirty_; uint32_t saved_ms_;
};

}  // namespace nc
