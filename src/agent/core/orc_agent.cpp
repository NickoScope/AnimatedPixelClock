#include "orc_agent.h"
#include "orc_prompts.h"
#include <stdio.h>
#include <strings.h>

namespace orc {

Config::Config() : port(443), max_tokens(2000), max_calls(4), max_retries(2), max_searches(2),
                   deadline_ms(45000), idle_ms(15000), connect_ms(8000), reserve_ms(12000) {
    api_key[0] = 0;
    strcpy(model, "claude-haiku-5-5"); strcpy(host, "api.anthropic.com"); strcpy(effort, "low");
}

const char *code_text(Code c) {
    switch (c) {
        case Code::Ok: case Code::Saved: return "";
        case Code::Timeout:    return "Оракул думал слишком долго. Попробуй ещё раз.";
        case Code::NoNetwork:  return "Нет связи с интернетом. Попробуй через минуту, сеть восстановится сама.";
        case Code::NoKey:      return "Ключ Anthropic не настроен. Впиши его в веб-интерфейсе.";
        case Code::BadKey:     return "Сервер не принял ключ Anthropic. Проверь его в веб-интерфейсе.";
        case Code::NoCredit:   return "На счёте Anthropic закончились средства.";
        case Code::NoModel:    return "Модель из настроек больше недоступна. Выбери другую в веб-интерфейсе.";
        case Code::Http: case Code::BadRequest: return "Сервер Claude вернул ошибку. Подробности в журнале.";
        case Code::Overloaded: return "Сервер Claude сейчас перегружен. Попробуй через минуту.";
        case Code::Parse:      return "Ответ пришёл повреждённым. Попробуй ещё раз.";
        case Code::LowMemory:  return "Не хватило памяти для ответа.";
        case Code::TooLong:    return "Ответ не поместился в предел. Спроси короче.";
        case Code::DailyCap:   return "На сегодня вопросы закончились. Завтра продолжим.";
        case Code::Refused:    return "На это Оракул отвечать не станет. Спроси о другом.";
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
    if (TOOLS[i].human_question && (r.kind != AskKind::Question || r.source == AskSource::Event)) return false;
    return !TOOLS[i].draws || draw_;
}

void Agent::build_head(const AskRequest &r, Buf &h) {
    h.clear();
    h.put("{\"model\":"); h.put_jstr(c_.model);
    h.put(",\"max_tokens\":"); h.put_u32(draw_ && c_.max_tokens < 3500 ? 3500 : c_.max_tokens);   // сцена занимает до 1500 токенов
    h.put(",\"stream\":true");
    if (c_.effort[0] && effort_ok(c_.model)) { h.put(",\"output_config\":{\"effort\":"); h.put_jstr(c_.effort); h.putc('}'); }
    Buf s(d_.pool);
    s.put(prompt_persona());
    if (r.kind == AskKind::Topic) { s.put(prompt_format()); s.put("\n\n"); s.put(prompt_topic(r.topic)); }
    else s.put(prompt_question());
    s.put(prompt_rules());
    if (draw_) s.put("\n  — если нарисовал сцену, текст сделай короче: до 160 символов, и не описывай рисунок");
    if (r.source == AskSource::Alice || r.source == AskSource::Mic)
        s.put("\n  — вопрос распознан с голоса, в словах возможны ошибки. Если смысл неясен, переспроси одним коротким вопросом и ничего не запоминай");
    if (r.source == AskSource::Alice || (r.sinks & SINK_VOICE)) s.put("\n  — ответ прочитают вслух: до 300 символов, числа и единицы словами");
    h.put(",\"system\":"); h.put_jstr(s.c_str(), s.size());
    h.put(",\"tools\":[");
    bool first = true;
    for (int i = 0; i < TOOLS_N; i++) {
        const ToolDef &t = TOOLS[i];
        if (!allowed(r, i)) continue;
        if (!first) h.putc(',');
        first = false;
        h.put("{\"name\":"); h.put_jstr(t.name); h.put(",\"description\":"); h.put_jstr(t.description);
        h.put(",\"input_schema\":"); h.put(t.schema); h.putc('}');
    }
    // Простая версия поиска: новые требуют исполнения кода на сервере и возвращают больше блоков.
    // max_uses = 1 на запрос: менять набор инструментов внутри заявки нельзя, а предел
    // на заявку соблюдается через tool_choice none.
    if (web_) h.put(",{\"type\":\"web_search_20250305\",\"name\":\"web_search\",\"max_uses\":1}");
    h.put("],\"messages\":[");
    if (s.bad()) h.mark_bad();
}

void Agent::build_user(const AskRequest &r, Buf &m) {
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
    if (d_.memory.facts()) { u.put("<память>"); d_.memory.put_facts(u); u.put("</память>\n"); }
    if (r.kind == AskKind::Topic) {
        u.put("<прошлые_ответы>"); d_.memory.put_recent(u, 8); u.put("</прошлые_ответы>\n");
        u.put(prompt_mood(r.tone));
        u.put("\n\nДай ОДИН ответ в этом тоне на заданную тему. Сразу мысль, без преамбулы. "
              "Не повторяй места, идеи и формулировки из прошлых ответов.");
    } else {
        u.put("Вопрос хозяина: "); u.put(r.text);
    }
    m.put("{\"role\":\"user\",\"content\":"); m.put_jstr(u.c_str(), u.size()); m.putc('}');
    if (u.bad()) m.mark_bad();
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
    const char *tail = last ? "],\"tool_choice\":{\"type\":\"none\"}}" : "]}";
    size_t tn = strlen(tail), total = head.size() + msgs.size() + tn;
    uint32_t lim = left();
    if (!lim) { o.code = Code::Timeout; return Step::Fatal; }
    if (!d_.net.online()) { o.code = Code::NoNetwork; return Step::Fatal; }
    if (!d_.net.open(c_.host, c_.port, c_.connect_ms < lim ? c_.connect_ms : lim)) { d_.net.close(); o.code = Code::NoNetwork; return Step::Retry; }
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
bool Agent::run_tools(const AskRequest &r, const Buf &content, Buf &msgs, Outcome &o) {
    msgs.put(",{\"role\":\"user\",\"content\":[");
    int n = 0;
    JsonIter it(Span(content.c_str(), content.size()));
    while (it.next()) {
        if (!json_is(json_get(it.val, "type"), "tool_use")) continue;
        if (gone(r)) { o.code = Code::Cancelled; return false; }
        Span id = json_get(it.val, "id"), name = json_get(it.val, "name"), in = json_get(it.val, "input");
        if (!id.ok() || !name.ok()) { o.code = Code::Parse; return false; }
        Buf out(d_.pool, TOOL_RESULT_MAX); bool ok = false;
        int t = -1;
        for (int i = 0; i < TOOLS_N; i++)
            if (json_is(name, TOOLS[i].name) && allowed(r, i)) t = i;
        uint32_t lim = left();
        if (t < 0) out.put("такого инструмента нет");
        else if (used_[t] >= TOOLS[t].per_request) out.put("предел вызовов этого инструмента на вопрос исчерпан, ответь по тому, что есть");
        else if (lim <= c_.reserve_ms) out.put("времени на инструмент не осталось, ответь по тому, что есть");
        else {
            used_[t]++; o.tools++;
            d_.sink.on_state(r.id, State::Tool, TOOLS[t].name);
            ToolCtx c = { d_.world, d_.memory, d_.pool, r, web_used_, lim - c_.reserve_ms, drawn_ };
            ok = TOOLS[t].fn(c, in, out);
            if (out.bad()) { out.clear(); out.put("ответ инструмента слишком большой"); ok = false; }
        }
        if (n++) msgs.putc(',');
        msgs.put("{\"type\":\"tool_result\",\"tool_use_id\":"); msgs.put(id.p, id.n);
        if (!ok) msgs.put(",\"is_error\":true");
        msgs.put(",\"content\":"); msgs.put_jstr(out.c_str(), out.size()); msgs.putc('}');
    }
    msgs.put("]}");
    if (!n) { o.code = Code::Parse; return false; }
    if (msgs.bad()) { o.code = Code::LowMemory; return false; }
    return true;
}

// ---------------- заявка ----------------
Outcome Agent::run(const AskRequest &r) {
    Outcome o; memset(&o, 0, sizeof o);
    t0_ = d_.clock.now_ms(); memset(used_, 0, sizeof used_); web_used_ = billed_ = drawn_ = false;
    draw_ = (r.sinks & SINK_SCREEN) && d_.world.can_draw();
    d_.sink.on_begin(r);
    d_.sink.on_state(r.id, State::Accepted, nullptr);

    size_t shown = 0;
    {
        Buf text(d_.pool, 65536);
        bool taken = false;
        o.code = Code::Ok;
        if (gone(r)) o.code = Code::Cancelled;
        else if (strlen(c_.api_key) < 20 || strpbrk(c_.api_key, "\r\n \t")) o.code = Code::NoKey;
        else if (!(taken = d_.quota.take(r.automatic))) o.code = Code::DailyCap;
        else {
            web_ = !web_off_ && c_.max_searches && (r.kind == AskKind::Question || r.topic == 5 /* МИР */) && d_.quota.searches_left();
            uint16_t se = d_.quota.searches_left();
            if (se > c_.max_searches) se = c_.max_searches;
            Buf head(d_.pool), msgs(d_.pool);
            MessageBuilder mb(d_.pool, 256 * 1024);
            build_head(r, head); build_user(r, msgs);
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
                o.in_tokens += mb.usage().in; o.out_tokens += mb.usage().out; o.searches += mb.usage().searches;
                if (mb.usage().searches) { web_used_ = true; }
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
                if (!run_tools(r, mb.content(), msgs, o)) break;
                mb.drop();
                text.clear();
            }
        }
        if (taken) {
            if (!billed_) d_.quota.give_back(r.automatic);
            d_.quota.spend(o.in_tokens, o.out_tokens, o.searches);
        }
        if (o.code == Code::Ok && gone(r)) o.code = Code::Cancelled;
        if (o.code == Code::Ok) {
            size_t n = clean_text(text.data(), text.size(), TEXT_MAX);
            text.truncate(n);
            if (!n) o.code = Code::Parse;
            else {
                d_.memory.add_answer(d_.pool, r.topic, r.kind == AskKind::Topic, text.c_str(), n);
                if (r.kind == AskKind::Question) d_.memory.talk_add(r.session, d_.clock.now_ms(), r.text, text.c_str());
            }
        }
        // Автоцикл сверх предела показывает сохранённое, а не жалобу.
        if (o.code == Code::DailyCap && r.automatic) {
            text.clear();
            if (d_.memory.saved_answer(r.topic, d_.clock.now_ms(), text)) o.code = Code::Saved;
        }
        o.elapsed_ms = d_.clock.now_ms() - t0_;
        if (o.code != Code::Cancelled) {
            bool good = o.code == Code::Ok || o.code == Code::Saved;
            const char *t = good ? text.c_str() : code_text(o.code);
            shown = strlen(t);
            d_.sink.on_state(r.id, State::Answer, nullptr);
            d_.sink.on_text(r.id, t, shown);
        }
        d_.sink.on_end(r.id, o, shown);          // текст ещё жив: выход может отдать его вместе с итогом
    }
    d_.quota.tick();
    return o;
}

}  // namespace orc
