// nc_queue.h: очередь заявок и доска последних ответов для страницы.
#pragma once
#include "nc_types.h"
#include <string.h>

namespace nc {

class AskQueue : public Cancel {
public:
    enum { SLOTS = 4, NOTES = 8 };
    AskQueue(Lock &l, uint16_t first_id) : l_(l), next_(first_id ? first_id : 1), active_(false), kill_(false), nn_(0)
    { memset(used_, 0, sizeof used_); memset(&act_, 0, sizeof act_); }
    // Возвращает номер или 0: очередь занята либо вопрос пуст.
    uint16_t submit(const AskRequest &r);
    bool cancel(uint16_t id);                      // ждущая или текущая
    uint16_t current() { Guard g(l_); return active_ ? act_.id : 0; }
    bool next(AskRequest &out);                    // из задачи агента; человек, барабан, событие
    void finish();
    bool cancelled(uint16_t id) override;
    // Заявки, снятые из очереди до запуска: их надо закрыть на выходах.
    bool pop_dropped(uint16_t &id, uint8_t &sinks);
private:
    enum Rank { R_EVENT, R_AUTO, R_DRUM, R_HUMAN };
    static Rank rank(const AskRequest &r);
    void drop(int i);
    Lock &l_; uint16_t next_; AskRequest q_[SLOTS]; bool used_[SLOTS];
    AskRequest act_; bool active_, kill_;
    struct Note { uint16_t id; uint8_t sinks; } n_[NOTES]; int nn_;
};

// Последние 8 заявок: страница и HA спрашивают состояние по номеру.
class Board : public Sink {
public:
    enum { ROWS = 8, TEXT = 4096 };              // очередь 4, текущая и несколько готовых: иначе ждущий вопрос терял строку
    struct Row { uint16_t id; State state; bool done; Code code; char tool[24]; uint16_t n; char text[TEXT]; };
    explicit Board(Lock &l) : l_(l), at_(0) { for (int i = 0; i < ROWS; i++) r_[i].id = 0; }
    void waiting(uint16_t id);                     // сразу после submit
    void on_begin(const AskRequest &r) override;
    void on_state(uint16_t id, State s, const char *tool) override;
    void on_text(uint16_t id, const char *t, size_t n) override;
    void on_end(uint16_t id, const Outcome &o, size_t n) override;
    bool get(uint16_t id, Row &out);
private:
    Row *find(uint16_t id);
    Row &make(uint16_t id);
    Lock &l_; Row r_[ROWS]; int at_;
};

}  // namespace nc
