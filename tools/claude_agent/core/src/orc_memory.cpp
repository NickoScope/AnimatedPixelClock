#include "orc_memory.h"
#include "orc_json.h"
#include <stdio.h>

namespace orc {

static const char *F_FACTS = "oracle_facts.json", *F_ANS = "oracle_answers.json", *F_QUOTA = "oracle_quota.json";

static void copy_utf8(char *dst, size_t cap, const char *s, size_t n) {
    n = utf8_cut(s, n, cap - 1);
    memcpy(dst, s, n); dst[n] = 0;
}

void Memory::wipe() { nf_ = na_ = nt_ = 0; next_ = 1; tsess_ = tlast_ = 0; }

void Memory::load(MemPool &m) {
    Guard g(l_);
    wipe();
    const size_t CAP = 32768;
    char *b = (char *)m.allocate(CAP);
    if (!b) return;
    int n = s_.load(F_FACTS, b, CAP);
    if (n > 0 && json_valid(b, (size_t)n)) {
        JsonIter it(json_get(Span(b, (size_t)n), "facts"));
        while (it.next() && nf_ < FACTS) {
            int id = json_int(json_get(it.val, "id"), 0);
            Buf t(m);
            if (id <= 0 || id > 65535 || !json_str(json_get(it.val, "text"), t) || !t.size()) continue;
            f_[nf_].id = (uint16_t)id; copy_utf8(f_[nf_].t, FACT_BYTES, t.c_str(), t.size()); nf_++;
            if (id >= next_) next_ = (uint16_t)(id + 1);
        }
        if (!next_) next_ = 1;
    }
    n = s_.load(F_ANS, b, CAP);
    if (n > 0 && json_valid(b, (size_t)n)) {
        JsonIter it(json_get(Span(b, (size_t)n), "answers"));
        while (it.next() && na_ < RECENT) {
            Buf t(m);
            if (!json_str(json_get(it.val, "text"), t) || !t.size()) continue;
            Ans &x = a_[na_++];
            Span dr = json_get(it.val, "drum");
            x.topic = (uint8_t)(json_int(json_get(it.val, "topic"), 0) & 7); x.drum = dr.ok() && dr.p[0] == 't';
            copy_utf8(x.t, sizeof x.t, t.c_str(), t.size()); x.n = (uint16_t)strlen(x.t);
        }
    }
    m.deallocate(b);
}

bool Memory::save_facts(MemPool &m) {
    Buf b(m);
    b.put("{\"v\":1,\"facts\":[");
    for (int i = 0; i < nf_; i++) {
        if (i) b.putc(',');
        b.put("{\"id\":"); b.put_u32(f_[i].id); b.put(",\"text\":"); b.put_jstr(f_[i].t); b.putc('}');
    }
    b.put("]}");
    return !b.bad() && s_.save(F_FACTS, b.c_str(), b.size());
}
bool Memory::save_answers(MemPool &m) {
    Buf b(m);
    b.put("{\"v\":1,\"answers\":[");
    for (int i = 0; i < na_; i++) {
        if (i) b.putc(',');
        b.put("{\"topic\":"); b.put_u32(a_[i].topic); b.put(a_[i].drum ? ",\"drum\":true,\"text\":" : ",\"drum\":false,\"text\":");
        b.put_jstr(a_[i].t, a_[i].n); b.putc('}');
    }
    b.put("]}");
    return !b.bad() && s_.save(F_ANS, b.c_str(), b.size());
}

Memory::Add Memory::add_fact(MemPool &m, const char *text, uint16_t &id) {
    while (*text == ' ' || *text == '\n') text++;
    size_t n = strlen(text);
    while (n && (text[n - 1] == ' ' || text[n - 1] == '\n')) n--;
    if (!n || n >= FACT_BYTES || utf8_chars(text, n) > FACT_CHARS) return Add::Bad;
    Guard g(l_);
    for (int i = 0; i < nf_; i++)
        if (strlen(f_[i].t) == n && !memcmp(f_[i].t, text, n)) { id = f_[i].id; return Add::Duplicate; }
    if (nf_ >= FACTS) return Add::Full;
    f_[nf_].id = id = next_;
    memcpy(f_[nf_].t, text, n); f_[nf_].t[n] = 0;
    nf_++;
    if (!save_facts(m)) { nf_--; return Add::StoreFail; }
    if (++next_ == 0) next_ = 1;
    return Add::Ok;
}
bool Memory::forget(MemPool &m, uint16_t id) {
    Guard g(l_);
    for (int i = 0; i < nf_; i++) if (f_[i].id == id) {
        Fact old = f_[i];
        memmove(&f_[i], &f_[i + 1], sizeof(Fact) * (size_t)(nf_ - i - 1)); nf_--;
        if (save_facts(m)) return true;
        memmove(&f_[i + 1], &f_[i], sizeof(Fact) * (size_t)(nf_ - i)); f_[i] = old; nf_++;
        return false;
    }
    return false;
}
int Memory::facts() { Guard g(l_); return nf_; }

void Memory::add_answer(MemPool &m, uint8_t topic, bool drum, const char *text, size_t n) {
    Guard g(l_);
    if (na_ == RECENT) { memmove(&a_[0], &a_[1], sizeof(Ans) * (RECENT - 1)); na_--; }
    Ans &a = a_[na_++];
    a.topic = topic; a.drum = drum;
    copy_utf8(a.t, sizeof a.t, text, n); a.n = (uint16_t)strlen(a.t);
    save_answers(m);
}
bool Memory::saved_answer(uint8_t topic, uint32_t seed, Buf &out) {
    Guard g(l_);
    int same = 0, any = 0;
    for (int i = 0; i < na_; i++) if (a_[i].drum) { any++; if (a_[i].topic == topic) same++; }
    int total = same ? same : any;
    if (!total) return false;
    int k = (int)(seed % (uint32_t)total);
    for (int i = 0; i < na_; i++)
        if (a_[i].drum && (!same || a_[i].topic == topic) && k-- == 0) return out.put(a_[i].t, a_[i].n);
    return false;
}

void Memory::talk_add(uint32_t session, uint32_t now, const char *q, const char *a) {
    if (!session) return;
    Guard g(l_);
    if (session != tsess_ || now - tlast_ > TALK_MS) { nt_ = 0; tsess_ = session; }
    while (nt_ + 2 > TURNS) { memmove(&t_[0], &t_[2], sizeof(Turn) * (size_t)(nt_ - 2)); nt_ -= 2; }
    t_[nt_].user = true;  copy_utf8(t_[nt_++].t, TURN_BYTES, q, strlen(q));
    t_[nt_].user = false; copy_utf8(t_[nt_++].t, TURN_BYTES, a, strlen(a));
    tlast_ = now;
}
void Memory::talk_clear() { Guard g(l_); nt_ = 0; tsess_ = 0; }

void Memory::put_facts(Buf &o) {
    Guard g(l_);
    o.putc('[');
    for (int i = 0; i < nf_; i++) {
        if (i) o.putc(',');
        o.put("{\"id\":"); o.put_u32(f_[i].id); o.put(",\"text\":"); o.put_jstr(f_[i].t); o.putc('}');
    }
    o.putc(']');
}
void Memory::put_recent(Buf &o, int max_items) {
    Guard g(l_);
    o.putc('[');
    int from = na_ > max_items ? na_ - max_items : 0;
    for (int i = from; i < na_; i++) {
        if (i > from) o.putc(',');
        o.put_jstr(a_[i].t, utf8_cut(a_[i].t, a_[i].n, 160));
    }
    o.putc(']');
}
void Memory::put_talk(Buf &o, uint32_t session, uint32_t now) {
    Guard g(l_);
    if (!session || session != tsess_ || now - tlast_ > TALK_MS) return;
    for (int i = 0; i < nt_; i++) {
        o.put(t_[i].user ? "{\"role\":\"user\",\"content\":" : "{\"role\":\"assistant\",\"content\":");
        o.put_jstr(t_[i].t); o.put("},");
    }
}

// ---------------- пределы ----------------
void Quota::load() {
    Guard g(l_);
    char b[256]; int n = s_.load(F_QUOTA, b, sizeof b);
    if (n <= 0 || !json_valid(b, (size_t)n)) return;
    Span o(b, (size_t)n);
    #define G(f, k) q_.f = (decltype(q_.f))json_int(json_get(o, k), 0)
    G(day, "day"); G(asks, "asks"); G(automatic, "auto"); G(searches, "searches"); G(in_tokens, "in"); G(out_tokens, "out");
    #undef G
}
void Quota::roll() {
    uint32_t d = c_.local_day();
    if (!d || d == q_.day) return;                  // без времени счётчики не обнуляем
    // Первые сутки после включения без времени: уже сделанные заявки остаются в счёте.
    if (q_.day) { memset(&q_, 0, sizeof q_); }
    q_.day = d; dirty_ = true;
}
bool Quota::take(bool automatic) {
    Guard g(l_); roll();
    if (q_.asks >= lim_.asks || (automatic && q_.automatic >= lim_.automatic)) return false;
    q_.asks++; if (automatic) q_.automatic++;
    dirty_ = true;
    return true;
}
void Quota::give_back(bool automatic) {
    Guard g(l_);
    if (q_.asks) q_.asks--;
    if (automatic && q_.automatic) q_.automatic--;
    dirty_ = true;
}
uint16_t Quota::searches_left() { Guard g(l_); roll(); return q_.searches >= lim_.searches ? 0 : (uint16_t)(lim_.searches - q_.searches); }
void Quota::spend(uint32_t in, uint32_t out, uint32_t se) {
    Guard g(l_);
    q_.in_tokens += in; q_.out_tokens += out; q_.searches = (uint16_t)(q_.searches + se);
    dirty_ = true;
}
void Quota::tick(bool force) {
    Guard g(l_);
    uint32_t now = c_.now_ms();
    if (!dirty_ || (!force && now - saved_ms_ < 10u * 60 * 1000)) return;
    char b[200];
    int n = snprintf(b, sizeof b, "{\"day\":%lu,\"asks\":%u,\"auto\":%u,\"searches\":%u,\"in\":%lu,\"out\":%lu}",
                     (unsigned long)q_.day, q_.asks, q_.automatic, q_.searches, (unsigned long)q_.in_tokens, (unsigned long)q_.out_tokens);
    saved_ms_ = now;
    if (s_.save(F_QUOTA, b, (size_t)n)) dirty_ = false;
}

}  // namespace orc
