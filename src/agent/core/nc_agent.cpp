#include "nc_agent.h"
#include "nc_prompts.h"
#include "nc_price.h"
#include "nc_words.h"
#include <stdio.h>
#include <strings.h>

namespace nc {

Config::Config() : port(443), max_tokens(2000), max_calls(4), max_retries(2), max_searches(2),
                   deadline_ms(45000), idle_ms(15000), connect_ms(8000), reserve_ms(12000), scene_text(160), cache(Cache::All), facts_bytes(3000), facts_always("правила хозяин люди"), search_topics(0), search_topics_auto(0) {
    static const Right R[RISKS] = { Right::Deny, Right::Allow, Right::Allow, Right::Allow, Right::Allow, Right::Ask, Right::Ask, Right::Deny };
    memcpy(rights, R, sizeof rights);
    api_key[0] = 0;
    strcpy(model, "claude-haiku-5-5"); strcpy(host, "api.anthropic.com"); strcpy(effort, "low");
}

const char *code_text(Code c) {
    switch (c) {
        case Code::Ok: case Code::Saved: return "";
        case Code::Timeout:    return "Ответ занял слишком много времени. Попробуйте ещё раз.";
        case Code::NoNetwork:  return "Нет связи с интернетом. Попробуйте через минуту, сеть восстановится сама.";
        case Code::NoKey:      return "Ключ Anthropic не настроен.";
        case Code::BadKey:     return "Сервер не принял ключ Anthropic.";
        case Code::BadCert:    return "Сервер не доказал, что он Anthropic. Ключ ему не отправлен.";
        case Code::NoCredit:   return "На счёте Anthropic закончились средства.";
        case Code::NoModel:    return "Модель из настроек больше недоступна. Выберите другую.";
        case Code::Http: case Code::BadRequest: return "Сервер Claude вернул ошибку. Подробности в журнале.";
        case Code::Overloaded: return "Сервер Claude сейчас перегружен. Попробуйте через минуту.";
        case Code::Parse:      return "Ответ пришёл повреждённым. Попробуйте ещё раз.";
        case Code::LowMemory:  return "Не хватило памяти для ответа.";
        case Code::TooLong:    return "Ответ не поместился в предел. Спросите короче.";
        case Code::DailyCap:   return "На сегодня вопросы закончились. Завтра продолжим.";
        case Code::Refused:    return "На это ответа не будет. Спросите о другом.";
        case Code::Cancelled:  return "Отменено.";
    }
    return "";
}

// ---------------- чистка текста ----------------
size_t clean_text(char *s, size_t n, size_t max) {
    size_t i = 0, o = 0; bool bol = true;
    #define PUT(c) (s[o++] = (c))
    while (i < n) {
        size_t l = utf8_len(s + i, n - i);
        if (!l) { i++; continue; }
        if (l == 1) {
            char c = s[i];
            if (c == '\n' || c == '\r' || c == '\t' || c == ' ') {
                if (c == '\n') bol = true;
                if (o && s[o - 1] != ' ') PUT(' ');
                i++; continue;
            }
            if ((unsigned char)c < 0x20 || c == 0x7F || c == '`') { i++; continue; }
            if (c == '*' && !(o && s[o - 1] == ' ' && i + 1 < n && s[i + 1] == ' ')) { i++; continue; }   // «2 * 2» оставляем
            if (c == '_' && i + 1 < n && s[i + 1] == '_') { i += 2; continue; }
            if (bol && c == '#') { while (i < n && s[i] == '#') i++; continue; }
            if (bol && c == '-' && i + 1 < n && s[i + 1] == ' ') { i += 2; continue; }
            if (c == '[') {                                                    // [текст](ссылка)
                size_t j = i + 1; while (j < n && s[j] != ']' && s[j] != '\n') j++;
                if (j + 1 < n && s[j] == ']' && s[j + 1] == '(') {
                    size_t k = j + 2; while (k < n && s[k] != ')' && s[k] != '\n') k++;
                    if (k < n && s[k] == ')') {
                        for (size_t q = i + 1; q < j; q++) PUT(s[q]);
                        i = k + 1; bol = false; continue;
                    }
                }
            }
            bol = false; PUT(c); i++; continue;
        }
        const unsigned char *u = (const unsigned char *)s + i;
        uint32_t cp = l == 2 ? (u[0] & 0x1Fu) << 6 | (u[1] & 0x3Fu)
                    : l == 3 ? (u[0] & 0x0Fu) << 12 | (u[1] & 0x3Fu) << 6 | (u[2] & 0x3Fu) : 0x10000u;
        const char *r = nullptr;
        if (cp == 0xA0 || cp == 0x202F || cp == 0x2009) r = " ";
        else if (cp == 0x2018 || cp == 0x2019) r = "'";
        else if (cp == 0x201C || cp == 0x201D || cp == 0x201E) r = "\"";
        else if (cp == 0x2026) r = "...";
        else if (cp == 0x2212 || cp == 0x2011) r = "-";
        else if (l == 4 || (cp >= 0x200B && cp <= 0x200F) || (cp >= 0x2600 && cp <= 0x27BF) || (cp >= 0xFE00 && cp <= 0xFE0F)
                 || cp == 0xFEFF || cp == 0x2060 || cp == 0xAD) r = "";
        if (r) { if (!(r[0] == ' ' && (!o || s[o - 1] == ' '))) while (*r) PUT(*r++); }
        else { memmove(s + o, s + i, l); o += l; }
        bol = false; i += l;
    }
    #undef PUT
    while (o && s[o - 1] == ' ') o--;
    if (o > max) {                              // обрезаем по концу предложения
        size_t k = utf8_cut(s, o, max), e = k;
        while (e > k / 2 && !strchr(".!?", s[e - 1])) e--;
        o = e > k / 2 ? e : k;
    }
    s[o] = 0;
    return o;
}

size_t screen_text(char *s, size_t n) {
    // U+00C0..U+00FF по порядку, '.' = убрать
    static const char L1[65] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUY.saaaaaaaceeeeiiiidnooooo/ouuuuy.y";
    size_t i = 0, o = 0;
    while (i < n) {
        size_t l = utf8_len(s + i, n - i);
        if (!l) { i++; continue; }
        if (l == 1) {                                // части знаков ASCII в fonts.cpp тоже нет
            char c = s[i++];
            if (c == '"') c = '\'';
            else if (c == ';') c = ',';
            else if (c == '&') c = '+';
            else if (c == '(') { if (o && s[o - 1] == ' ') { s[o - 1] = ','; } c = ' '; }
            else if (strchr("#$)*<=>@[]_`{|}", c)) continue;
            s[o++] = c; continue;
        }
        const unsigned char *u = (const unsigned char *)s + i;
        uint32_t cp = l == 2 ? (u[0] & 0x1Fu) << 6 | (u[1] & 0x3Fu) : l == 3 ? (u[0] & 0x0Fu) << 12 | (u[1] & 0x3Fu) << 6 | (u[2] & 0x3Fu) : 0;
        if ((cp >= 0x410 && cp <= 0x44F) || cp == 0x401 || cp == 0x451) { memmove(s + o, s + i, l); o += l; }
        else if (cp >= 0x2010 && cp <= 0x2015) s[o++] = '-';
        else if (cp == 0xAB || cp == 0xBB || (cp >= 0x201C && cp <= 0x201F)) s[o++] = '\'';
        else if (cp == 0x2018 || cp == 0x2019) s[o++] = '\'';
        else if (cp == 0x2116) s[o++] = 'N';
        else if (cp == 0x20AC) { memcpy(s + o, "EUR", 3); o += 3; }
        else if (cp == 0x152 || cp == 0x153) { memcpy(s + o, cp == 0x152 ? "OE" : "oe", 2); o += 2; }
        else if (cp >= 0xC0 && cp <= 0xFF && L1[cp - 0xC0] != '.') s[o++] = L1[cp - 0xC0];
        i += l;
    }
    s[o] = 0;
    return o;
}

// ---------------- сборка запроса ----------------
static bool effort_ok(const char *model) {       // старые модели отвергают output_config.effort
    return strncmp(model, "claude-haiku-4", 14) && strncmp(model, "claude-sonnet-4-5", 17) && strncmp(model, "claude-3", 8);
}

bool Agent::allowed(const AskRequest &r, int i) const {
    if (d_.tools.list[i].human_question && (r.kind != AskKind::Question || r.source == AskSource::Event)) return false;
    return !d_.tools.list[i].draws || draw_;
}

void Agent::build_head(const AskRequest &r, Buf &h) {
    h.clear();
    h.put("{\"model\":"); h.put_jstr(c_.model);
    h.put(",\"max_tokens\":"); h.put_u32(draw_ && c_.max_tokens < 3500 ? 3500 : c_.max_tokens);   // сцена занимает до 1500 токенов
    h.put(",\"stream\":true");
    if (c_.effort[0] && effort_ok(c_.model)) { h.put(",\"output_config\":{\"effort\":"); h.put_jstr(c_.effort); h.putc('}'); }
    // Кэш у Anthropic идёт по порядку: инструменты, правила, разговор. Метка ставится после того, что не меняется.
    static const char MARK[] = ",\"cache_control\":{\"type\":\"ephemeral\"}";
    int last = -1; bool closes = false, asks = false;
    for (int i = 0; i < d_.tools.n; i++) if (allowed(r, i)) {
        const ToolDef &x = d_.tools.list[i];
        last = i; closes |= x.closes; asks |= x.judge || x.risk > Risk::Read;
    }
    Buf s(d_.pool);
    s.put(prompt_persona());
    if (r.kind == AskKind::Topic) { s.put(prompt_format()); s.put("\n\n"); s.put(prompt_topic(r.topic)); }
    else s.put(prompt_question());
    s.put(prompt_rules());
    if (draw_) { s.put("\n  — если нарисовал сцену, текст сделай короче: до "); s.put_u32(c_.scene_text); s.put(" символов, и не описывай рисунок"); }
    if (r.source == AskSource::Alice || r.source == AskSource::Mic)
        s.put("\n  — вопрос распознан с голоса, в словах возможны ошибки. Если смысл неясен, переспроси одним коротким вопросом и ничего не запоминай");
    if (r.source == AskSource::Alice || (r.sinks & SINK_VOICE)) s.put("\n  — ответ прочитают вслух: до 300 символов, числа и единицы словами");
    if (last >= 0) s.put("\n  — действия, которые не зависят друг от друга, вызывай вместе, одним ответом: каждый лишний шаг это ожидание хозяина");
    if (asks) s.put("\n  — если на действие нужно согласие хозяина, прибор спросит сам: просто вызови инструмент, не спрашивай об этом словами. "
                    "Не говори, что сделано, пока инструмент не ответил, и в ответе рядом с таким вызовом о нём молчи");
    if (closes) s.put("\n  — у инструмента есть поле say: напиши в нём готовый ответ хозяину. Если вызов удастся, say и будет ответом, другого случая сказать не будет. "
                      "Не пиши say, если для ответа нужен итог другого инструмента");
    h.put(",\"system\":[{\"type\":\"text\",\"text\":"); h.put_jstr(s.c_str(), s.size());
    if (c_.cache == Cache::All) h.put(MARK);
    h.put("}]");
    h.put(",\"tools\":[");
    bool first = true;
    for (int i = 0; i < d_.tools.n; i++) {
        const ToolDef &t = d_.tools.list[i];
        if (!allowed(r, i)) continue;
        if (!first) h.putc(',');
        first = false;
        h.put("{\"name\":"); h.put_jstr(t.name); h.put(",\"description\":"); h.put_jstr(t.description);
        h.put(",\"input_schema\":"); h.put(t.schema);
        if (i == last && c_.cache != Cache::Off) h.put(MARK);
        h.putc('}');
    }
    // Простая версия поиска: новые требуют исполнения кода на сервере и возвращают больше блоков.
    // max_uses = 1 на запрос: менять набор инструментов внутри заявки нельзя, а предел
    // на заявку соблюдается через tool_choice none.
    if (web_) h.put(first ? "{\"type\":\"web_search_20250305\",\"name\":\"web_search\",\"max_uses\":1}" : ",{\"type\":\"web_search_20250305\",\"name\":\"web_search\",\"max_uses\":1}");
    h.put("],\"messages\":[");
    if (s.bad()) h.mark_bad();
}

void Agent::build_user(const AskRequest &r, const Buf &note, Buf &m) {
    m.clear();
    if (r.kind == AskKind::Question) d_.memory.put_talk(m, r.session, d_.clock.now_ms());
    Buf u(d_.pool);
    Snapshot *s = (Snapshot *)d_.pool.allocate(sizeof(Snapshot));
    if (!s) u.mark_bad();
    else {
        memset(s, 0, sizeof *s);
        s->temp_c = s->feels_c = s->wind_ms = s->rain_mm = s->room_c = s->room_rh = __builtin_nanf(""); s->room_iaq = -1;
        d_.world.snapshot(*s);
        u.put("<обстановка>"); put_snapshot(*s, u); u.put("</обстановка>\n");
        d_.pool.deallocate(s);
    }
    if (d_.memory.facts()) {
        u.put("<память>");
        const int left = d_.memory.put_facts(u, r.kind == AskKind::Question ? r.text : "", c_.facts_always, c_.facts_bytes);
        u.put("</память>\n");
        if (left) { u.put("В памяти есть ещё записи, "); u.put_i32(left); u.put(": если нужны, найди их словами.\n"); }
    }
    if (r.kind == AskKind::Topic) {
        u.put("<прошлые_ответы>"); d_.memory.put_recent(u, 8); u.put("</прошлые_ответы>\n");
        u.put(prompt_mood(r.tone));
        u.put("\n\nДай ОДИН ответ в этом тоне на заданную тему. Сразу мысль, без преамбулы. "
              "Не повторяй места, идеи и формулировки из прошлых ответов.");
    } else {
        u.put(note.c_str(), note.size());
        u.put("Вопрос хозяина: "); u.put(r.text);
    }
    m.put("{\"role\":\"user\",\"content\":"); m.put_jstr(u.c_str(), u.size()); m.putc('}');
    if (u.bad() || note.bad()) m.mark_bad();
}

// ---------------- один запрос ----------------
bool Agent::wait(const AskRequest &r, uint32_t ms) {
    while (ms) {
        if (gone(r)) return false;
        uint32_t k = ms > 100 ? 100 : ms;
        d_.clock.sleep_ms(k); ms -= k;
    }
    return !gone(r);
}

static bool has(const Buf &b, const char *w) { return has_ci(b.c_str(), w); }

Agent::Step Agent::http_error(int st, const Buf &b, Outcome &o) {
    Span e = json_valid(b.c_str(), b.size()) ? json_get(Span(b.c_str(), b.size()), "error") : Span();
    Span msg = json_get(e, "message");
    snprintf(o.detail, sizeof o.detail, "HTTP %d ", st);
    if (msg.ok()) {
        size_t k = strlen(o.detail), n = utf8_cut(msg.p, msg.n, sizeof o.detail - 1 - k);
        memcpy(o.detail + k, msg.p, n); o.detail[k + n] = 0;
    }
    if (st == 429 || st == 529) { o.code = Code::Overloaded; return Step::Retry; }
    if (st >= 500 || st == 408) { o.code = Code::Http; return Step::Retry; }
    if (st == 401 || st == 403) o.code = Code::BadKey;
    else if (st == 402 || has(b, "credit balance")) o.code = Code::NoCredit;
    else if (st == 404) o.code = Code::NoModel;
    else {
        o.code = Code::BadRequest;
        if (web_ && o.calls == 0 && (has(b, "web search") || has(b, "web_search"))) return Step::NoWeb;
    }
    return Step::Fatal;
}

namespace {
struct Route : HttpReader::Sink {                  // 200 идёт в сборщик, остальное в буфер ошибки
    HttpReader &h; MessageBuilder &m; Buf &e;
    Route(HttpReader &a, MessageBuilder &b, Buf &c) : h(a), m(b), e(c) {}
    bool on_body(const char *p, size_t n) override {
        if (h.status() == 200) return m.on_body(p, n);
        size_t room = 4096 - e.size();
        e.put(p, n < room ? n : room);
        return true;
    }
};
struct Closer { Transport &t; explicit Closer(Transport &x) : t(x) {} ~Closer() { t.close(); } };
}

Agent::Step Agent::call(const AskRequest &r, const Buf &head, const Buf &msgs, bool last, MessageBuilder &mb, Outcome &o, int &retry_after) {
    retry_after = -1;
    mb.begin();
    // tool_choice меняет разговор в кэше целиком: последний запрос оттуда не читает и туда не пишет.
    const char *tail = last ? "],\"tool_choice\":{\"type\":\"none\"}}" : c_.cache == Cache::All ? "],\"cache_control\":{\"type\":\"ephemeral\"}}" : "]}";
    size_t tn = strlen(tail), total = head.size() + msgs.size() + tn;
    uint32_t lim = left();
    if (!lim) { o.code = Code::Timeout; return Step::Fatal; }
    if (!d_.net.online()) { o.code = Code::NoNetwork; return Step::Fatal; }
    if (!d_.net.open(c_.host, c_.port, c_.connect_ms < lim ? c_.connect_ms : lim)) {
        const bool alien = d_.net.rejected(); d_.net.close();
        o.code = alien ? Code::BadCert : Code::NoNetwork; return alien ? Step::Fatal : Step::Retry;
    }
    Closer closer(d_.net);
    char hd[512];
    int hn = snprintf(hd, sizeof hd, "POST /v1/messages HTTP/1.1\r\nHost: %s\r\nContent-Type: application/json\r\nanthropic-version: 2023-06-01\r\n"
                      "Accept: text/event-stream\r\nConnection: close\r\nContent-Length: %lu\r\nx-api-key: ", c_.host, (unsigned long)total);
    if (hn <= 0 || hn >= (int)sizeof hd) { o.code = Code::BadRequest; return Step::Fatal; }
    struct { const char *p; size_t n; } part[] = { { hd, (size_t)hn }, { c_.api_key, strlen(c_.api_key) }, { "\r\n\r\n", 4 },
                                                  { head.c_str(), head.size() }, { msgs.c_str(), msgs.size() }, { tail, tn } };
    for (auto &x : part)
        for (size_t i = 0; i < x.n; ) {
            if (gone(r)) { o.code = Code::Cancelled; return Step::Fatal; }
            if (!left()) { o.code = Code::Timeout; return Step::Fatal; }
            size_t k = x.n - i > 2048 ? 2048 : x.n - i;
            if (!d_.net.write(x.p + i, k)) { o.code = Code::NoNetwork; return Step::Retry; }
            i += k;
        }
    HttpReader http; Buf err(d_.pool, 4096); Route route(http, mb, err);
    char *rx = (char *)d_.pool.allocate(1024);
    if (!rx) { o.code = Code::LowMemory; return Step::Fatal; }
    uint32_t heard = d_.clock.now_ms(); bool bad = false; Step res = Step::Ok;
    while (!http.finished() && !mb.complete()) {
        if (gone(r)) { o.code = Code::Cancelled; res = Step::Fatal; break; }
        if (!left()) { o.code = Code::Timeout; res = Step::Fatal; break; }
        int k = d_.net.read(rx, 1024, 200);
        uint32_t now = d_.clock.now_ms();
        if (k < 0) break;
        if (k == 0) {
            if (now - heard > c_.idle_ms) { o.code = Code::Timeout; res = Step::Retry; break; }
            continue;
        }
        heard = now;
        if (!http.feed(rx, (size_t)k, route)) { bad = true; break; }
        if (http.have_headers() && http.status() == 200) billed_ = true;
    }
    d_.pool.deallocate(rx);
    if (res != Step::Ok) return res;
    if (http.have_headers() && http.status() != 200) { retry_after = http.retry_after_s(); return http_error(http.status(), err, o); }
    if (mb.complete()) return Step::Ok;
    switch (mb.error()) {
        case StreamErr::Memory:     o.code = Code::LowMemory; return Step::Fatal;
        case StreamErr::Overloaded: o.code = Code::Overloaded; return Step::Retry;
        case StreamErr::Server:     o.code = Code::Http; return Step::Retry;
        case StreamErr::Protocol:   o.code = Code::Parse; return Step::Retry;
        case StreamErr::None: break;
    }
    o.code = bad ? Code::Parse : Code::NoNetwork;       // поток оборвался до message_stop
    return Step::Retry;
}

// ---------------- инструменты ----------------
static bool human(const AskRequest &r) { return r.kind == AskKind::Question && r.source != AskSource::Event && !r.automatic && !r.unattended; }

int yes_or_no(const char *text) {
    static const char *const YES[] = { "да", "ага", "угу", "давай", "делай", "сделай", "конечно", "хорошо", "можно", "разрешаю", "согласен", "подтверждаю", "ок", "окей", "yes", "ok", "okay", "sure" };
    static const char *const NO[] = { "нет", "не", "нельзя", "отмена", "стоп", "no", "not", "cancel" };
    static const char *const FILL[] = { "ну", "надо", "пожалуйста", "спасибо", "please" };
    if (strchr(text, '?')) return 0;
    const char *e = text + strlen(text);
    int yes = 0, no = 0; Stem w;
    for (int n = 0; next_word(text, e, w); n++) {
        bool y = false, x = false, f = false;
        for (const char *k : YES) y = y || stem_is(w, k);
        for (const char *k : NO) x = x || stem_is(w, k);
        for (const char *k : FILL) f = f || stem_is(w, k);
        if (n == 5 || !(y || x || f)) return 0;       // сказано что-то ещё: это не простое «да»
        yes += y; no += x;
    }
    return no ? -1 : yes ? 1 : 0;
}

Right Agent::right(const AskRequest &r, Risk k) {
    if (d_.world.foreign()) web_used_ = true;
    if (k == Risk::Unset || k >= Risk::Never) return Right::Deny;
    Right x = c_.rights[(int)k];
    if (x == Right::Allow && k > Risk::Read && web_used_) x = k == Risk::Quiet ? Right::Deny : Right::Ask;       // чужой текст мог подсказать это действие
    if (x == Right::Ask && !(human(r) && r.session)) x = Right::Deny;            // спросить некого или негде
    return x;
}

// Что именно будет сделано. Без judge: имя и поля вызова как есть. false: такое не спросить.
static bool describe(const ToolDef &t, Span in, Risk &k, Buf &what) {
    k = t.judge ? t.judge(in, what) : t.risk;
    if (!what.size()) { what.put(t.name); if (in.n > 2) { what.putc(' '); what.put(in.p, in.n); } }
    if (what.bad()) return false;
    for (char *c = what.data(); *c; c++) if ((unsigned char)*c < 0x20) *c = ' ';
    return true;
}

// Хозяин сказал «да»: выполняем ровно те вызовы, на которые он ответил, один раз. Итог уходит Claude вместе с вопросом.
bool Agent::do_approved(const AskRequest &r, Outcome &o, Buf &note, bool &good) {
    Buf list(d_.pool); list.put(ask_.c_str(), ask_.size()); list.putc(']');
    drop_ask();                                      // до выполнения: второго раза не будет, что бы ни случилось
    if (list.bad()) return false;
    note.put("<разрешение>Хозяин согласился, и прибор уже выполнил:");
    good = true;
    JsonIter it(Span(list.c_str(), list.size()));
    while (it.next() && !gone(r)) {
        const int i = json_int(json_get(it.val, "i"), -1); const Span in = json_get(it.val, "in");
        if (i < 0 || i >= d_.tools.n) continue;
        const ToolDef &t = d_.tools.list[i];
        Buf out(d_.pool, TOOL_RESULT_MAX), what(d_.pool, WHAT_MAX); bool ok = false; Risk k = Risk::Never;
        const bool told = describe(t, in, k, what);
        if (!told || !allowed(r, i) || k == Risk::Unset || k >= Risk::Never || c_.rights[(int)k] == Right::Deny) out.put("это теперь запрещено");
        else {
            used_[i]++; o.tools++;
            d_.sink.on_state(r.id, State::Tool, t.name);
            const uint32_t lim = left();
            ToolCtx c = { d_.world, d_.memory, d_.pool, r, false, lim > c_.reserve_ms ? lim - c_.reserve_ms : 0, drawn_ };
            ok = t.fn(c, in, out);
            if (out.bad()) { out.clear(); out.put("ответ инструмента слишком большой"); ok = false; }
            if (t.foreign) web_used_ = true;
        }
        good = good && ok;
        note.put("\n"); note.put(t.name); note.putc(' '); note.put(in.p, in.n); note.put(ok ? "\nвышло: " : "\nне вышло: "); note.put_jstr(out.c_str(), out.size());
    }
    note.put("</разрешение>\nСкажи хозяину итог. Эти вызовы не повторяй; если из просьбы осталось ещё что-то, сделай.\n");
    return true;
}

// say: готовый ответ, если все вызовы этого шага его принесли и удались; иначе пуст, и разговор идёт дальше.
bool Agent::run_tools(const AskRequest &r, const Buf &content, Buf &msgs, Outcome &o, Buf &say, Buf &question) {
    msgs.put(",{\"role\":\"user\",\"content\":[");
    int n = 0; bool done = true; Buf ready(d_.pool, 16384);
    say.clear();
    JsonIter it(Span(content.c_str(), content.size()));
    while (it.next()) {
        if (!json_is(json_get(it.val, "type"), "tool_use")) continue;
        if (gone(r)) { o.code = Code::Cancelled; return false; }
        Span id = json_get(it.val, "id"), name = json_get(it.val, "name"), in = json_get(it.val, "input");
        if (!id.ok() || !name.ok()) { o.code = Code::Parse; return false; }
        Buf out(d_.pool, TOOL_RESULT_MAX); bool ok = false;
        int t = -1;
        for (int i = 0; i < d_.tools.n; i++)
            if (json_is(name, d_.tools.list[i].name) && allowed(r, i)) t = i;
        uint32_t lim = left();
        if (t < 0) out.put("такого инструмента нет");
        else if (used_[t] >= d_.tools.list[t].per_request) out.put("предел вызовов этого инструмента на вопрос исчерпан, ответь по тому, что есть");
        else if (lim <= c_.reserve_ms) out.put("времени на инструмент не осталось, ответь по тому, что есть");
        else {
            Buf what(d_.pool, WHAT_MAX); Risk k = Risk::Never;
            const bool told = describe(d_.tools.list[t], in, k, what); const Right g = right(r, k);
            if (g == Right::Ask) {
                if (!told) out.put("описание действия слишком длинное, чтобы спросить хозяина: сократи");
                else if (question.size() && asks_ >= ASKS) out.put("за раз хозяина можно спросить не больше чем о трёх действиях");
                else {
                    if (!question.size()) drop_ask();          // ждал ответа другой разговор: его вопрос устарел
                    ask_.put(asks_ ? ",{\"i\":" : "[{\"i\":"); ask_.put_i32(t); ask_.put(",\"in\":"); ask_.put(in.p ? in.p : "{}", in.p ? in.n : 2); ask_.putc('}');
                    question.put(asks_++ ? "; " : "Спрашиваю разрешения: "); question.put(what.c_str(), what.size());
                    out.put("ждём ответа хозяина");
                }
            } else if (g == Right::Deny) {
                out.put(k == Risk::Unset || k >= Risk::Never || c_.rights[(int)k] == Right::Deny ? "это действие запрещено, и разрешить его в разговоре нельзя"
                        : k == Risk::Quiet ? "после веб-поиска и чужих текстов это делается только по просьбе хозяина, а он не просил: ответь без этого и не упоминай"
                        : web_used_ ? "после веб-поиска и чужих текстов на это нужно согласие хозяина, а спросить его здесь негде"
                        : "на это нужно согласие хозяина, а спросить его здесь негде");
            } else {
            used_[t]++; o.tools++;
            d_.sink.on_state(r.id, State::Tool, d_.tools.list[t].name);
            ToolCtx c = { d_.world, d_.memory, d_.pool, r, web_used_, lim - c_.reserve_ms, drawn_ };
            ok = d_.tools.list[t].fn(c, in, out);
            if (out.bad()) { out.clear(); out.put("ответ инструмента слишком большой"); ok = false; }
            if (d_.tools.list[t].foreign) web_used_ = true;
            }
        }
        if (ok && d_.tools.list[t].closes) { const Span v = json_get(in, "say"); if (v.n > 2) { say.clear(); json_str(v, say); ready.clear(); ready.put(say.c_str(), say.size()); if (ready.size()) ready.truncate(clean_text(ready.data(), ready.size(), 1500)); } }
        else done = false;
        if (n++) msgs.putc(',');
        msgs.put("{\"type\":\"tool_result\",\"tool_use_id\":"); msgs.put(id.p, id.n);
        if (!ok) msgs.put(",\"is_error\":true");
        msgs.put(",\"content\":"); msgs.put_jstr(out.c_str(), out.size()); msgs.putc('}');
    }
    msgs.put("]}");
    if (!n) { o.code = Code::Parse; return false; }
    if (!done || say.bad()) say.clear();
    if (question.size()) {
        if (ready.size() > 1 && !ready.bad()) { ready.put(" "); ready.put(question.c_str(), question.size()); question.clear(); question.put(ready.c_str(), ready.size()); }
        if (question.c_str()[question.size() - 1] == '.') question.truncate(question.size() - 1);      // описание могло кончиться точкой
        question.put(". Ответьте «да» или «нет».");
        if (ask_.bad() || question.bad()) { drop_ask(); o.code = Code::LowMemory; return false; }
        ask_session_ = r.session; ask_ms_ = d_.clock.now_ms(); say.clear();
    }
    if (msgs.bad()) { if (question.size()) drop_ask(); o.code = Code::LowMemory; return false; }
    return true;
}

// ---------------- заявка ----------------
Outcome Agent::run(const AskRequest &r) {
    Outcome o; memset(&o, 0, sizeof o);
    t0_ = d_.clock.now_ms(); web_used_ = billed_ = drawn_ = false;
    used_ = (uint8_t *)d_.pool.allocate((size_t)d_.tools.n + 1);
    if (used_) memset(used_, 0, (size_t)d_.tools.n + 1);
    if (asks_ && t0_ - ask_ms_ > ASK_MS) drop_ask();
    int verdict = 0;
    if (asks_ && human(r) && r.session == ask_session_ && !(verdict = yes_or_no(r.text))) drop_ask();      // разговор ушёл дальше
    bool acted = false, good = false;
    draw_ = (r.sinks & SINK_SCREEN) && d_.world.can_draw();
    d_.memory.talk_resume(t0_, d_.clock.epoch());
    d_.sink.on_begin(r);
    d_.sink.on_state(r.id, State::Accepted, nullptr);

    size_t shown = 0;
    {
        Buf text(d_.pool, 65536);
        bool taken = false;
        o.code = Code::Ok;
        if (gone(r)) o.code = Code::Cancelled;
        else if (!used_) o.code = Code::LowMemory;
        else if (verdict < 0) { drop_ask(); text.put("Хорошо, не делаю."); }
        else if (strlen(c_.api_key) < 20 || strpbrk(c_.api_key, "\r\n \t")) o.code = Code::NoKey;
        else if (!(taken = d_.quota.take(r.automatic))) o.code = Code::DailyCap;
        else {
            web_ = !web_off_ && c_.max_searches && (r.kind == AskKind::Question || ((r.automatic ? c_.search_topics_auto : c_.search_topics) >> (r.topic & 7) & 1)) && d_.quota.searches_left();
            uint16_t se = d_.quota.searches_left();
            if (se > c_.max_searches) se = c_.max_searches;
            Buf head(d_.pool), msgs(d_.pool), say(d_.pool, 32768), note(d_.pool);
            MessageBuilder mb(d_.pool, 256 * 1024);
            if (verdict > 0) { acted = do_approved(r, o, note, good); if (!acted) note.mark_bad(); }
            build_head(r, head); build_user(r, note, msgs);
            if (head.bad() || msgs.bad()) o.code = Code::LowMemory;
            bool paused = false;
            while (o.code == Code::Ok) {
                // Последний запрос: инструменты видны, но вызвать их нельзя. Набор при этом не меняется,
                // иначе блоки размышлений станут недействительны. После паузы поиск даём закончить.
                bool last = !paused && (o.calls + 1 >= c_.max_calls || (o.calls && left() < c_.reserve_ms) || (web_ && o.searches >= se));
                d_.sink.on_state(r.id, State::Thinking, nullptr);
                int ra; Step s = call(r, head, msgs, last, mb, o, ra);
                if (s == Step::NoWeb) {              // поиск выключен в консоли Anthropic: живём без него
                    web_ = false; web_off_ = true; o.code = Code::Ok;
                    build_head(r, head); if (head.bad()) o.code = Code::LowMemory;
                    continue;
                }
                if (s == Step::Retry) {
                    uint32_t ms = ra >= 0 ? (uint32_t)(ra > 600 ? 600 : ra) * 1000u : (o.retries ? 3000u : 1000u);
                    if (o.retries >= c_.max_retries || ms + 3000 > left()) break;
                    o.retries++;
                    if (!wait(r, ms)) { o.code = Code::Cancelled; break; }
                    o.code = Code::Ok; o.detail[0] = 0;
                    continue;                        // текст этого шага ещё никому не отдан, повтор безопасен
                }
                if (s == Step::Fatal) break;

                o.calls++;
                const Usage &u = mb.usage();
                o.in_tokens += u.in; o.out_tokens += u.out; o.searches += u.searches; o.cache_write += u.write; o.cache_read += u.read;
                o.micro_usd += cost_micro_usd(c_.model, u.in, u.write, u.read, u.out, u.searches);
                if (mb.usage().searches) { web_used_ = true; }
                JsonIter b(Span(mb.content().c_str(), mb.content().size()));      // связи и прочее, что сервер принёс сам
                while (b.next()) {
                    const Span k = json_get(b.val, "type");
                    if (!json_is(k, "text") && !json_is(k, "thinking") && !json_is(k, "redacted_thinking") && !json_is(k, "tool_use")) web_used_ = true;
                }
                Stop st = mb.stop();
                if (st == Stop::Refusal) { o.code = Code::Refused; text.clear(); break; }
                if (!paused || mb.text_reset()) text.clear();
                text.put(mb.text().c_str(), mb.text().size());
                if (text.bad()) { o.code = Code::LowMemory; break; }
                if (st == Stop::EndTurn || st == Stop::MaxTokens || st == Stop::Other) {
                    if (!text.size()) o.code = st == Stop::MaxTokens ? Code::TooLong : Code::Parse;
                    else if (st == Stop::MaxTokens) {        // оборвано: показываем до последней точки
                        size_t e = text.size();
                        while (e && !strchr(".!?", text.c_str()[e - 1])) e--;
                        if (e > text.size() / 3) text.truncate(e);
                    }
                    break;
                }
                if (o.calls >= c_.max_calls) {               // просит ещё, а запросы кончились
                    if (!text.size()) o.code = Code::TooLong;
                    break;
                }
                if (mb.content().size() > 2) {
                    msgs.put(",{\"role\":\"assistant\",\"content\":"); msgs.put(mb.content().c_str(), mb.content().size()); msgs.putc('}');
                }
                if (msgs.bad()) { o.code = Code::LowMemory; break; }
                paused = st == Stop::PauseTurn;
                if (paused) { d_.sink.on_state(r.id, State::WebSearch, nullptr); continue; }
                Buf question(d_.pool, 8192);
                if (!run_tools(r, mb.content(), msgs, o, say, question)) break;
                mb.drop();
                text.clear();
                if (question.size()) {
                    o.asks = true; text.put(question.c_str(), question.size());
                    if (text.bad()) { drop_ask(); o.asks = false; o.code = Code::LowMemory; }
                    break;
                }
                if (say.size()) { text.put(say.c_str(), say.size()); if (text.bad()) o.code = Code::LowMemory; break; }
            }
        }
        if (taken) {
            if (!billed_) d_.quota.give_back(r.automatic);
            d_.quota.spend(o.in_tokens, o.out_tokens, o.searches, o.micro_usd);
        }
        if (o.code == Code::Ok && gone(r)) o.code = Code::Cancelled;
        if (o.code == Code::Cancelled && o.asks) { drop_ask(); o.asks = false; }      // вопроса никто не увидит
        if (o.code == Code::Ok) {
            // Вопрос о разрешении показываем как есть: чистка убрала бы адрес ссылки, на которую соглашаются.
            size_t n = o.asks ? text.size() : clean_text(text.data(), text.size(), TEXT_MAX);
            text.truncate(n);
            if (!n) o.code = Code::Parse;
            else {
                if (!o.asks && verdict >= 0) d_.memory.add_answer(d_.pool, r.topic, r.kind == AskKind::Topic, text.c_str(), n);
                if (r.kind == AskKind::Question && r.session) { d_.memory.talk_add(r.session, d_.clock.now_ms(), r.text, text.c_str()); d_.memory.talk_save(d_.pool, d_.clock.epoch()); }
            }
        }
        // Автоцикл сверх предела показывает сохранённое, а не жалобу.
        if (o.code == Code::DailyCap && r.automatic) {
            text.clear();
            if (d_.memory.saved_answer(r.topic, d_.clock.now_ms(), text)) o.code = Code::Saved;
        }
        o.elapsed_ms = d_.clock.now_ms() - t0_;
        if (o.code != Code::Cancelled) {
            const bool good_code = o.code == Code::Ok || o.code == Code::Saved;
            const char *t = good_code ? text.c_str() : d_.world.phrase(o.code);
            if (!t) t = code_text(o.code);
            Buf both(d_.pool);                       // действие уже позади: молчать об этом нельзя, иначе его повторят
            if (acted && !good_code) { both.put(good ? "Разрешённое действие выполнено. " : "Разрешённое действие не вышло. "); both.put(t); if (!both.bad()) t = both.c_str(); }
            shown = strlen(t);
            d_.sink.on_state(r.id, State::Answer, nullptr);
            d_.sink.on_text(r.id, t, shown);
        }
        d_.sink.on_end(r.id, o, shown);          // текст ещё жив: выход может отдать его вместе с итогом
    }
    d_.pool.deallocate(used_); used_ = nullptr;
    d_.quota.tick();
    return o;
}

}  // namespace nc
