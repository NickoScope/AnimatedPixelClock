#include "orc_queue.h"
#include "orc_mem.h"

namespace orc {

AskQueue::Rank AskQueue::rank(const AskRequest &r) {
    if (r.source == AskSource::Event) return R_EVENT;
    if (r.source == AskSource::Drum) return r.automatic ? R_AUTO : R_DRUM;
    return R_HUMAN;
}
void AskQueue::drop(int i) {
    used_[i] = false;
    if (nn_ == NOTES) { memmove(&n_[0], &n_[1], sizeof(Note) * (NOTES - 1)); nn_--; }
    n_[nn_].id = q_[i].id; n_[nn_++].sinks = q_[i].sinks;
}
uint16_t AskQueue::submit(const AskRequest &r) {
    if (r.kind == AskKind::Question && !memchr(r.text, 0, sizeof r.text)) return 0;
    if (r.kind == AskKind::Question) {
        const char *p = r.text;
        while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') p++;
        if (!*p) return 0;
    }
    Guard g(l_);
    Rank k = rank(r);
    if (k == R_AUTO) {                              // автоцикл никого не теснит
        if (active_) return 0;
        for (int i = 0; i < SLOTS; i++) if (used_[i]) return 0;
    }
    if (k >= R_DRUM) {
        // Барабан один: новое вращение и вопрос человека снимают прежнее.
        for (int i = 0; i < SLOTS; i++) if (used_[i] && rank(q_[i]) < R_HUMAN && (rank(q_[i]) != R_EVENT)) drop(i);
    }
    int s = -1;
    for (int i = 0; i < SLOTS; i++) if (!used_[i]) { s = i; break; }
    if (s < 0 && k >= R_DRUM)
        for (int i = 0; i < SLOTS; i++) if (rank(q_[i]) == R_EVENT) { drop(i); s = i; break; }
    if (s < 0) return 0;
    if (k >= R_DRUM && active_ && rank(act_) < R_HUMAN) kill_ = true;
    q_[s] = r; q_[s].id = next_; used_[s] = true;
    uint16_t id = next_;
    if (++next_ == 0) next_ = 1;
    return id;
}
bool AskQueue::cancel(uint16_t id) {
    Guard g(l_);
    if (active_ && act_.id == id) { kill_ = true; return true; }
    for (int i = 0; i < SLOTS; i++) if (used_[i] && q_[i].id == id) { drop(i); return true; }
    return false;
}
bool AskQueue::next(AskRequest &out) {
    Guard g(l_);
    int b = -1;
    for (int i = 0; i < SLOTS; i++) {
        if (!used_[i]) continue;
        if (b < 0 || rank(q_[i]) > rank(q_[b]) ||
            (rank(q_[i]) == rank(q_[b]) && (int16_t)(q_[i].id - q_[b].id) < 0)) b = i;
    }
    if (b < 0) return false;
    out = act_ = q_[b]; used_[b] = false; active_ = true; kill_ = false;
    return true;
}
void AskQueue::finish() { Guard g(l_); active_ = kill_ = false; }
bool AskQueue::cancelled(uint16_t id) { Guard g(l_); return !active_ || act_.id != id || kill_; }
bool AskQueue::pop_dropped(uint16_t &id, uint8_t &sinks) {
    Guard g(l_);
    if (!nn_) return false;
    id = n_[0].id; sinks = n_[0].sinks;
    memmove(&n_[0], &n_[1], sizeof(Note) * (size_t)(--nn_));
    return true;
}

Board::Row *Board::find(uint16_t id) { for (int i = 0; i < ROWS; i++) if (id && r_[i].id == id) return &r_[i]; return nullptr; }
Board::Row &Board::make(uint16_t id) {
    Row *e = find(id);
    if (e) return *e;
    // Сначала вытесняем законченные, чтобы не потерять ждущий вопрос.
    int v = -1;
    for (int k = 0; k < ROWS; k++) { int i = (at_ + k) % ROWS; if (!r_[i].id || r_[i].done) { v = i; break; } }
    if (v < 0) v = at_;
    at_ = (v + 1) % ROWS;
    Row &r = r_[v];
    r.id = id; r.state = State::Accepted; r.done = false; r.code = Code::Ok; r.tool[0] = 0; r.n = 0; r.text[0] = 0;
    return r;
}
void Board::waiting(uint16_t id) { Guard g(l_); make(id); }
void Board::on_begin(const AskRequest &q) { Guard g(l_); make(q.id); }
void Board::on_state(uint16_t id, State s, const char *tool) {
    Guard g(l_); Row *r = find(id); if (!r) return;
    r->state = s; strncpy(r->tool, tool ? tool : "", sizeof r->tool - 1); r->tool[sizeof r->tool - 1] = 0;
}
void Board::on_text(uint16_t id, const char *t, size_t n) {
    Guard g(l_); Row *r = find(id); if (!r) return;
    n = utf8_cut(t, n, TEXT - 1); memcpy(r->text, t, n); r->text[n] = 0; r->n = (uint16_t)n;
}
void Board::on_end(uint16_t id, const Outcome &o, size_t) { Guard g(l_); Row &r = make(id); r.done = true; r.code = o.code; }
bool Board::get(uint16_t id, Row &out) { Guard g(l_); Row *r = find(id); if (!r) return false; out = *r; return true; }

}  // namespace orc
