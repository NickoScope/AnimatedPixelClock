#include "nc_memory.h"
#include "nc_json.h"
#include "nc_words.h"
#include <stdio.h>

namespace nc {

static const char *F_FACTS = "oracle_facts.json", *F_ANS = "oracle_answers.json", *F_QUOTA = "oracle_quota.json", *F_TALK = "oracle_talk.json";

static void copy_utf8(char *dst, size_t cap, const char *s, size_t n) {
    n = utf8_cut(s, n, cap - 1);
    memcpy(dst, s, n); dst[n] = 0;
}

void Memory::wipe() { nf_ = na_ = nt_ = 0; next_ = 1; tsess_ = tlast_ = tsaved_ = 0; half_ = false; }

bool Memory::load(MemPool &m) {
    Guard g(l_);
    wipe();
    const size_t CAP = 128 * 1024;                  // 160 записей по 200 знаков, с кавычками и ключами
    char *b = (char *)m.allocate(CAP);
    if (!b) { half_ = true; return false; }
    int n = s_.load(F_FACTS, b, CAP);
    if (n > 0 && json_valid(b, (size_t)n)) {
        JsonIter it(json_get(Span(b, (size_t)n), "facts"));
        while (it.next() && nf_ < FACTS) {
            int id = json_int(json_get(it.val, "id"), 0);
            Buf t(m);
            if (id <= 0 || id > 65535 || !json_str(json_get(it.val, "text"), t) || !t.size()) continue;
            Buf k(m); json_str(json_get(it.val, "key"), k);
            f_[nf_].id = (uint16_t)id; copy_utf8(f_[nf_].k, KEY_BYTES, k.c_str(), k.size()); copy_utf8(f_[nf_].t, FACT_BYTES, t.c_str(), t.size()); nf_++;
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
    n = s_.load(F_TALK, b, CAP);
    if (n > 0 && json_valid(b, (size_t)n)) {
        Span o(b, (size_t)n);
        tsaved_ = (uint32_t)json_int(json_get(o, "hi"), 0) << 16 | (uint32_t)(json_int(json_get(o, "lo"), 0) & 0xFFFF);
        tsess_ = (uint32_t)json_int(json_get(o, "shi"), 0) << 16 | (uint32_t)(json_int(json_get(o, "slo"), 0) & 0xFFFF);
        JsonIter it(json_get(o, "turns"));
        while (it.next() && nt_ < TURNS) {
            Buf t(m); Span u = json_get(it.val, "user");
            if (!json_str(json_get(it.val, "text"), t) || !t.size()) break;
            t_[nt_].user = u.ok() && u.p[0] == 't'; copy_utf8(t_[nt_].t, TURN_BYTES, t.c_str(), t.size()); nt_++;
        }
        bool even = nt_ % 2 == 0;                    // вопрос, ответ, вопрос, ответ: иначе сервер разговор не примет
        for (int i = 0; i < nt_; i++) even = even && t_[i].user == (i % 2 == 0);
        if (!even || !tsaved_) { nt_ = 0; tsaved_ = 0; }
    }
    m.deallocate(b);
    return true;
}

bool Memory::save_facts(MemPool &m) {
    Buf b(m);
    b.put("{\"v\":1,\"facts\":[");
    for (int i = 0; i < nf_; i++) {
        if (i) b.putc(',');
        b.put("{\"id\":"); b.put_u32(f_[i].id); if (f_[i].k[0]) { b.put(",\"key\":"); b.put_jstr(f_[i].k); } b.put(",\"text\":"); b.put_jstr(f_[i].t); b.putc('}');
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

static void trim(const char *&s, size_t &n) {
    while (*s == ' ' || *s == '\n') s++;
    n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\n')) n--;
}
Memory::Add Memory::set_fact(MemPool &m, const char *key, const char *text, uint16_t &id) {
    size_t n, kn;
    trim(text, n); trim(key, kn);
    if (!n || n >= FACT_BYTES || utf8_chars(text, n) > FACT_CHARS || kn >= KEY_BYTES) return Add::Bad;
    Guard g(l_);
    if (half_) return Add::StoreFail;
    int at = -1;
    for (int i = 0; i < nf_; i++) {
        const bool same = strlen(f_[i].t) == n && !memcmp(f_[i].t, text, n), mine = kn && strlen(f_[i].k) == kn && !memcmp(f_[i].k, key, kn);
        if (same && (mine || !kn)) { id = f_[i].id; return Add::Duplicate; }
        if (mine) at = i;
    }
    if (at >= 0) {                                   // новое об этом же: в конец, как самое свежее, под прежним номером
        Fact old = f_[at];
        memmove(&f_[at], &f_[at + 1], sizeof(Fact) * (size_t)(nf_ - at - 1));
        Fact &x = f_[nf_ - 1]; x = old; memcpy(x.t, text, n); x.t[n] = 0; id = x.id;
        if (save_facts(m)) return Add::Replaced;
        memmove(&f_[at + 1], &f_[at], sizeof(Fact) * (size_t)(nf_ - at - 1)); f_[at] = old;
        return Add::StoreFail;
    }
    if (nf_ >= FACTS) return Add::Full;
    f_[nf_].id = id = next_;
    memcpy(f_[nf_].t, text, n); f_[nf_].t[n] = 0; memcpy(f_[nf_].k, key, kn); f_[nf_].k[kn] = 0;
    nf_++;
    if (!save_facts(m)) { nf_--; return Add::StoreFail; }
    if (++next_ == 0) next_ = 1;
    return Add::Ok;
}
bool Memory::forget(MemPool &m, uint16_t id) {
    Guard g(l_);
    if (half_) return false;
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
    if (session != tsess_ || tsaved_ || now - tlast_ > TALK_MS) { nt_ = 0; tsess_ = session; tsaved_ = 0; }
    while (nt_ + 2 > TURNS) { memmove(&t_[0], &t_[2], sizeof(Turn) * (size_t)(nt_ - 2)); nt_ -= 2; }
    t_[nt_].user = true;  copy_utf8(t_[nt_++].t, TURN_BYTES, q, strlen(q));
    t_[nt_].user = false; copy_utf8(t_[nt_++].t, TURN_BYTES, a, strlen(a));
    tlast_ = now;
}
void Memory::talk_clear() { Guard g(l_); nt_ = 0; tsess_ = tsaved_ = 0; s_.save(F_TALK, "{}", 2); }
bool Memory::talk_save(MemPool &m, uint32_t epoch) {
    Guard g(l_);
    if (!epoch || !nt_ || tsaved_) return false;
    Buf b(m);                                        // большие числа половинами: json_int читает до 9 знаков
    b.put("{\"v\":1,\"hi\":"); b.put_u32(epoch >> 16); b.put(",\"lo\":"); b.put_u32(epoch & 0xFFFF);
    b.put(",\"shi\":"); b.put_u32(tsess_ >> 16); b.put(",\"slo\":"); b.put_u32(tsess_ & 0xFFFF); b.put(",\"turns\":[");
    for (int i = 0; i < nt_; i++) {
        if (i) b.putc(',');
        b.put(t_[i].user ? "{\"user\":true,\"text\":" : "{\"user\":false,\"text\":"); b.put_jstr(t_[i].t); b.putc('}');
    }
    b.put("]}");
    return !b.bad() && s_.save(F_TALK, b.c_str(), b.size());
}
void Memory::talk_resume(uint32_t now, uint32_t epoch) {
    Guard g(l_);
    if (!tsaved_ || !epoch) return;
    const uint32_t age = epoch - tsaved_;            // часы ушли назад: число огромное, разговор забыт
    if (age <= TALK_MS / 1000) tlast_ = now - age * 1000u; else nt_ = 0;
    tsaved_ = 0;
}

void Memory::put_fact(Buf &o, int i) {
    o.put("{\"id\":"); o.put_u32(f_[i].id);
    if (f_[i].k[0]) { o.put(",\"key\":"); o.put_jstr(f_[i].k); }
    o.put(",\"text\":"); o.put_jstr(f_[i].t); o.putc('}');
}
// Чем больше rank, тем нужнее запись. Возвращает, сколько записей подошло по словам.
int Memory::pick(const char *q, const char *always, int16_t *rank) {
    Stem w[STEMS], a[STEMS]; const int nw = stems_of(q, w), na = stems_of(always, a); int hits = 0;
    for (int i = 0; i < nf_; i++) {
        const int s = 2 * words_score(f_[i].k, strlen(f_[i].k), w, nw) + words_score(f_[i].t, strlen(f_[i].t), w, nw);
        hits += s > 0;
        rank[i] = (int16_t)(s * 200 + (na && f_[i].k[0] && words_score(f_[i].k, strlen(f_[i].k), a, na) ? 10000 : 0) + i);      // i: новые позже
    }
    return hits;
}
int Memory::put_facts(Buf &o, const char *q, const char *always, size_t limit) {
    Guard g(l_);
    int16_t rank[FACTS]; bool in[FACTS]; size_t used = 2; int left = nf_;
    memset(in, 0, sizeof in); pick(q, always, rank);
    for (int k = 0; k < nf_; k++) {                  // лучшие, пока влезают
        int b = -1;
        for (int i = 0; i < nf_; i++) if (rank[i] >= 0 && (b < 0 || rank[i] > rank[b])) b = i;
        const size_t n = strlen(f_[b].t) + strlen(f_[b].k) + 36;
        if (used + n <= limit) { in[b] = true; used += n; left--; }
        rank[b] = -1;
    }
    o.putc('['); bool first = true;                  // а порядок прежний: старые впереди
    for (int i = 0; i < nf_; i++) if (in[i]) { if (!first) o.putc(','); first = false; put_fact(o, i); }
    o.putc(']');
    return left;
}
int Memory::find_facts(Buf &o, const char *q, size_t limit) {
    Guard g(l_);
    int16_t rank[FACTS]; int told = 0; size_t from = o.size();
    pick(q, "", rank);
    o.putc('[');
    for (int k = 0; k < nf_; k++) {
        int b = -1;
        for (int i = 0; i < nf_; i++) if (rank[i] >= 200 && (b < 0 || rank[i] > rank[b])) b = i;
        if (b < 0) break;
        rank[b] = -1;
        if (o.size() - from + strlen(f_[b].t) + strlen(f_[b].k) + 38 > limit) continue;
        if (told++) o.putc(',');
        put_fact(o, b);
    }
    o.putc(']');
    return told;
}

void Memory::put_history(Buf &o) {
    Guard g(l_);
    o.putc('[');
    for (int i = na_ - 1; i >= 0; i--) {
        if (i < na_ - 1) o.putc(',');
        o.put("{\"topic\":"); o.put_u32(a_[i].topic); o.put(a_[i].drum ? ",\"drum\":true,\"text\":" : ",\"drum\":false,\"text\":"); o.put_jstr(a_[i].t, a_[i].n); o.putc('}');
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
    if (!session || session != tsess_ || tsaved_ || now - tlast_ > TALK_MS) return;
    for (int i = 0; i < nt_; i++) {
        o.put(t_[i].user ? "{\"role\":\"user\",\"content\":" : "{\"role\":\"assistant\",\"content\":");
        const size_t n = strlen(t_[i].t);            // последние три пары целиком, прежние коротко
        o.put_jstr(t_[i].t, i >= nt_ - FULL_TURNS ? n : utf8_cut(t_[i].t, n, OLD_TURN)); o.put("},");
    }
}

// ---------------- пределы ----------------
void Quota::load() {
    Guard g(l_);
    char b[256]; int n = s_.load(F_QUOTA, b, sizeof b);
    if (n <= 0 || !json_valid(b, (size_t)n)) return;
    Span o(b, (size_t)n);
    #define G(f, k) q_.f = (decltype(q_.f))json_int(json_get(o, k), 0)
    G(day, "day"); G(asks, "asks"); G(automatic, "auto"); G(searches, "searches"); G(in_tokens, "in"); G(out_tokens, "out"); G(micro_usd, "usd");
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
    if ((lim_.micro_usd && q_.micro_usd >= lim_.micro_usd) || q_.asks >= lim_.asks || (automatic && q_.automatic >= lim_.automatic)) return false;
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
void Quota::spend(uint32_t in, uint32_t out, uint32_t se, uint32_t micro_usd) {
    Guard g(l_);
    q_.micro_usd += micro_usd; q_.in_tokens += in; q_.out_tokens += out; q_.searches = (uint16_t)(q_.searches + se);
    dirty_ = true;
}
void Quota::tick(bool force) {
    Guard g(l_);
    uint32_t now = c_.now_ms();
    if (!dirty_ || (!force && now - saved_ms_ < 10u * 60 * 1000)) return;
    char b[200];
    int n = snprintf(b, sizeof b, "{\"day\":%lu,\"asks\":%u,\"auto\":%u,\"searches\":%u,\"in\":%lu,\"out\":%lu,\"usd\":%lu}",
                     (unsigned long)q_.day, q_.asks, q_.automatic, q_.searches, (unsigned long)q_.in_tokens, (unsigned long)q_.out_tokens, (unsigned long)q_.micro_usd);
    saved_ms_ = now;
    if (s_.save(F_QUOTA, b, (size_t)n)) dirty_ = false;
}

}  // namespace nc
