// fake.h: имитация сервера Claude, сети, времени и хранилища.
#pragma once
#include "nc_agent.h"
#include "nc_queue.h"
#include "panel_config.h"
#include "links.h"
#include <math.h>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include <stdio.h>
#include <stdlib.h>
using namespace nc;
typedef std::string S;

extern int g_checks, g_fail;
#define CHECK(x) do { g_checks++; if (!(x)) { g_fail++; printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); } } while (0)

// ---- куча с отказом на заданном вызове ----
extern long g_fail_at, g_allocs;
inline void *h_alloc(size_t n) { return (g_fail_at >= 0 && g_allocs++ >= g_fail_at) ? nullptr : malloc(n); }
inline void *h_resize(void *p, size_t n) { return (g_fail_at >= 0 && g_allocs++ >= g_fail_at) ? nullptr : realloc(p, n); }
inline void  h_free(void *p) { free(p); }
static const RawHeap HEAP = { h_alloc, h_resize, h_free };

struct FClock : Clock {
    uint32_t t = 1000, day = 20260;
    std::function<void()> hook;
    uint32_t now_ms() override { return t; }
    void sleep_ms(uint32_t ms) override { t += ms; if (hook) hook(); }
    uint32_t local_day() override { return day; }
};
struct FStore : Store {
    std::map<S, S> f; bool broken = false; int saves = 0;
    int load(const char *n, char *p, size_t cap) override { auto i = f.find(n); if (i == f.end() || i->second.size() > cap) return -1; memcpy(p, i->second.data(), i->second.size()); return (int)i->second.size(); }
    bool save(const char *n, const char *p, size_t k) override { if (broken) return false; saves++; f[n] = S(p, k); return true; }
};
struct NoLock : Lock { int d = 0; void lock() override { d++; CHECK(d == 1); } void unlock() override { d--; } };

// ---- ответ сервера ----
S jq(const S &s);
S sse(const S &type, const S &rest);                         // событие
struct Msg {                                                 // конструктор ответа
    S out; int i = 0; int step;                              // step: на сколько байт резать дельты
    explicit Msg(int step_ = 7, int in = 1000) : step(step_) {
        out = sse("message_start", ",\"message\":{\"id\":\"msg_1\",\"type\":\"message\",\"role\":\"assistant\",\"content\":[],\"usage\":{\"input_tokens\":" + std::to_string(in) + ",\"output_tokens\":1}}");
        out += "event: ping\ndata: {\"type\": \"ping\"}\n\n";
    }
    Msg &open(const S &block) { out += sse("content_block_start", ",\"index\":" + std::to_string(i) + ",\"content_block\":" + block); return *this; }
    Msg &delta(const S &d) { out += sse("content_block_delta", ",\"index\":" + std::to_string(i) + ",\"delta\":" + d); return *this; }
    Msg &close() { out += sse("content_block_stop", ",\"index\":" + std::to_string(i++)); return *this; }
    Msg &parts(const S &type, const S &key, const S &v) {
        for (size_t p = 0; p < v.size();) { size_t k = utf8_cut(v.data() + p, v.size() - p, (size_t)step); if (!k) k = utf8_len(v.data() + p, v.size() - p); delta("{\"type\":\"" + type + "\",\"" + key + "\":" + jq(v.substr(p, k)) + "}"); p += k; }
        return *this;
    }
    Msg &text(const S &t) { open("{\"type\":\"text\",\"text\":\"\"}"); parts("text_delta", "text", t); return close(); }
    Msg &think(const S &sig) { open("{\"type\":\"thinking\",\"thinking\":\"\",\"signature\":\"\"}"); delta("{\"type\":\"thinking_delta\",\"thinking\":\"\"}"); delta("{\"type\":\"signature_delta\",\"signature\":" + jq(sig) + "}"); return close(); }
    Msg &tool(const S &id, const S &name, const S &input) { open("{\"type\":\"tool_use\",\"id\":\"" + id + "\",\"name\":\"" + name + "\",\"input\":{}}"); delta("{\"type\":\"input_json_delta\",\"partial_json\":\"\"}"); parts("input_json_delta", "partial_json", input); return close(); }
    Msg &search(const S &id, const S &q, size_t bytes) {
        open("{\"type\":\"server_tool_use\",\"id\":\"" + id + "\",\"name\":\"web_search\",\"input\":{}}"); parts("input_json_delta", "partial_json", "{\"query\":" + jq(q) + "}"); close();
        S big; while (big.size() < bytes) big += "Eq9+/A"; big.resize(bytes);
        open("{\"type\":\"web_search_tool_result\",\"tool_use_id\":\"" + id + "\",\"content\":[{\"type\":\"web_search_result\",\"title\":\"Новость \\u2014 \\\"тест\\\"\",\"url\":\"https://example.com\",\"encrypted_content\":\"" + big + "\",\"page_age\":null}]}");
        searches++; return close();
    }
    int searches = 0;
    S end(const S &stop, int outtok = 50) {
        S u = "{\"output_tokens\":" + std::to_string(outtok);
        if (searches) u += ",\"server_tool_use\":{\"web_search_requests\":" + std::to_string(searches) + "}";
        return out + sse("message_delta", ",\"delta\":{\"stop_reason\":\"" + stop + "\",\"stop_sequence\":null},\"usage\":" + u + "}") + sse("message_stop", "");
    }
};
S http(int code, const S &body, bool chunked = true, const S &extra = "", int chunk = 37);

// ---- сеть: сценарий ответов, случайная нарезка ----
struct Reply {
    S raw; long cut = -1; bool stall = false, refuse = false; int trickle_ms = 0;
    std::function<void(const S &)> on_req;
    Reply() {}
    Reply(const S &r) : raw(r) {}
};
struct FNet : Transport {
    FClock &c; std::vector<Reply> script; size_t at = 0; std::vector<S> reqs; S tx; size_t rd = 0; bool is_open = false, up = true, parsed = false; int opens = 0; unsigned rnd = 1; int max_frag = 200;
    std::function<void()> on_read;
    explicit FNet(FClock &k) : c(k) {}
    bool online() override { return up; }
    bool open(const char *, uint16_t, uint32_t) override { CHECK(!is_open); opens++; c.t += 300; if (at >= script.size()) { printf("  (сценарий кончился)\n"); g_fail++; return false; } if (script[at].refuse) { at++; return false; } is_open = true; parsed = false; tx.clear(); rd = 0; return true; }
    bool write(const char *p, size_t n) override { CHECK(is_open); tx.append(p, n); return true; }
    int read(char *p, size_t cap, uint32_t to) override;
    void close() override { if (is_open) at++; is_open = false; }
    S body(size_t i) const { size_t k = reqs[i].find("\r\n\r\n"); return reqs[i].substr(k + 4); }
};
struct FWorld : World {
    int planes = 2, calls = 0; FNet *net = nullptr; FClock *clk = nullptr; uint32_t cost = 0; uint32_t last_budget = 0; uint32_t ship_age = 30;
    void snapshot(Snapshot &s) override { s.year = 2026; s.month = 12; s.day = 24; s.hour = 14; s.minute = 5; s.weekday = 4; strcpy(s.place, "Канны"); s.temp_c = 13; strcpy(s.sky, "ясно"); s.room_iaq = 40; s.playing = true; strcpy(s.track, "So \"What\"\n"); strcpy(s.artist, "Miles Davis"); }
    int aircraft(Aircraft *a, int cap, uint32_t &age, uint32_t b) override { calls++; last_budget = b; if (net) CHECK(!net->is_open); if (clk) clk->t += cost; age = 4; for (int i = 0; i < planes && i < cap; i++) { memset(&a[i], 0, sizeof a[i]); strcpy(a[i].callsign, i ? "EZY42" : "AFR1234"); strcpy(a[i].country, "France"); a[i].dist_km = 12.4f; a[i].bearing_deg = 350; a[i].alt_m = 9800; a[i].speed_kmh = NAN; a[i].track_deg = 200; } return planes; }
    int ships(Ship *, int, uint32_t &age, uint32_t) override { age = ship_age; return 0; }
    int air(Air &, uint32_t &, uint32_t) override { return -1; }
    bool drawer = false; int draws = 0; S lua;
    bool foreign() override { return g_foreign; }
    bool can_draw() override { return drawer; }
    int draw(uint16_t, const char *l, size_t n, uint32_t, char *e, size_t cap, uint32_t) override { draws++; lua.assign(l, n); if (lua.find("oops") != S::npos) { snprintf(e, cap, "oracle:2: attempt to call a nil value (method 'oops')"); return -1; } return lua.find("BIG") != S::npos ? 12288 : 700; }
};
struct FSink : Sink {
    S log, text; Outcome end; int ends = 0, begins = 0;
    void on_begin(const AskRequest &) override { begins++; log.clear(); text.clear(); }
    void on_state(uint16_t, State s, const char *t) override { log += "?+~TWA"[(int)s]; if (t) log += S("(") + t + ")"; }
    void on_text(uint16_t, const char *t, size_t n) override { text.assign(t, n); }
    void on_end(uint16_t, const Outcome &o, size_t n) override { ends++; end = o; CHECK(n == text.size()); }
};
struct Rig {
    FClock clk; FStore store; NoLock l1, l2, l3; MemPool pool; Memory *mem; Quota quota; AskQueue q; FNet net; FWorld world; FSink sink; Config cfg; Agent *agent;
    explicit Rig(size_t limit = 1200 * 1024, QuotaLimits ql = QuotaLimits{60, 10, 10, 0});
    ~Rig();
    Outcome ask(const char *text, uint32_t session = 0, AskSource src = AskSource::Web);
    Outcome spin(uint8_t topic, bool automatic = false);
    Outcome go(const AskRequest &r);
};
void check_request(const S &raw);                 // то, на что настоящий сервер ответил бы 400
