#include "fake.h"
#include <math.h>
long g_fail_at = -1, g_allocs = 0;

S jq(const S &s) { MemPool p(HEAP, 1 << 24); Buf b(p); long k = g_fail_at; g_fail_at = -1; b.put_jstr(s.data(), s.size()); S r(b.c_str(), b.size()); b.release(); g_fail_at = k; return r; }
S sse(const S &t, const S &rest) { return "event: " + t + "\ndata: {\"type\":\"" + t + "\"" + rest + "}\n\n"; }
S http(int code, const S &body, bool chunked, const S &extra, int chunk) {
    S r = "HTTP/1.1 " + std::to_string(code) + " X\r\nDate: x\r\nCF-Ray: " + S(300, 'z') + "\r\n" + extra;
    if (!chunked) return r + "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
    r += "Transfer-Encoding: chunked\r\n\r\n"; char t[16];
    for (size_t i = 0; i < body.size(); i += (size_t)chunk) { S p = body.substr(i, (size_t)chunk); snprintf(t, sizeof t, "%zx\r\n", p.size()); r += t + p + "\r\n"; }
    return r + "0\r\n\r\n";
}
int FNet::read(char *p, size_t cap, uint32_t to) {
    CHECK(is_open);
    Reply &r = script[at];
    if (!parsed) { parsed = true; reqs.push_back(tx); check_request(tx); if (r.on_req) r.on_req(tx); }
    if (on_read) on_read();
    if (r.trickle_ms) c.t += (uint32_t)r.trickle_ms;
    size_t end = r.cut >= 0 ? (size_t)r.cut : r.raw.size();
    if (rd >= end) { if (r.stall) { c.t += to; return 0; } return -1; }
    rnd = rnd * 1103515245u + 12345u;
    size_t k = 1 + (rnd >> 16) % (unsigned)max_frag;
    if ((rnd >> 8) % 7 == 0) { c.t += 5; return 0; }
    if (k > cap) k = cap;
    if (k > end - rd) k = end - rd;
    memcpy(p, r.raw.data() + rd, k); rd += k; c.t += 1;
    return (int)k;
}
void check_request(const S &raw) {
    long keep = g_fail_at; g_fail_at = -1;
    size_t k = raw.find("\r\n\r\n");
    CHECK(k != S::npos);
    S h = raw.substr(0, k), b = raw.substr(k + 4);
    size_t cl = h.find("Content-Length: ");
    CHECK(cl != S::npos && (size_t)atol(h.c_str() + cl + 16) == b.size());
    CHECK(json_valid(b.data(), b.size()));
    for (size_t i = 0; i < b.size();) { size_t l = utf8_len(b.data() + i, b.size() - i); CHECK(l); if (!l) break; i += l; }
    Span o(b.data(), b.size());
    CHECK(!json_get(o, "temperature").ok());
    // роли, пустые блоки, пара tool_use <-> tool_result
    std::vector<S> open_ids; S prev; JsonIter m(json_get(o, "messages")); int n = 0;
    while (m.next()) {
        n++;
        bool user = json_is(json_get(m.val, "role"), "user"); Span c = json_get(m.val, "content");
        if (n == 1) CHECK(user);
        if (user) CHECK(prev != "user");
        CHECK(c.n > 2);
        std::vector<S> got;
        if (c.p[0] == '[') {
            JsonIter it(c);
            while (it.next()) {
                Span t = json_get(it.val, "type");
                if (json_is(t, "tool_result")) { Span i = json_get(it.val, "tool_use_id"); got.push_back(S(i.p, i.n)); }
                if (json_is(t, "tool_use")) { Span i = json_get(it.val, "id"); open_ids.push_back(S(i.p, i.n)); CHECK(json_get(it.val, "input").p[0] == '{'); }
                if (json_is(t, "text")) CHECK(json_get(it.val, "text").n > 2);
                if (json_is(t, "thinking")) CHECK(json_get(it.val, "signature").n > 2);
            }
        }
        if (user) { CHECK(got == open_ids); open_ids.clear(); }
        prev = user ? "user" : "assistant";
    }
    CHECK(n > 0 && open_ids.empty());
    g_fail_at = keep;
}
Rig::Rig(size_t limit, QuotaLimits ql) : pool(HEAP, limit), mem(new Memory(l1, store)), quota(l2, store, clk, ql), q(l3, 100), net(clk) {
    strcpy(cfg.api_key, "sk-ant-test-000000000000000000");
    world.net = &net; world.clk = &clk;
    Agent::Deps d = { pool, net, clk, q, world, *mem, quota, sink, panel_tools() };
    agent = new Agent(d, cfg);
}
Rig::~Rig() { delete agent; delete mem; CHECK(pool.used() == 0 && pool.blocks() == 0); }
Outcome Rig::go(const AskRequest &r) {
    CHECK(q.submit(r)); static AskRequest a; CHECK(q.next(a));
    int e = sink.ends; Outcome o = agent->run(a); q.finish();
    CHECK(sink.ends == e + 1); CHECK(pool.used() == 0); CHECK(!net.is_open);
    return o;
}
Outcome Rig::ask(const char *t, uint32_t s, AskSource src) { static AskRequest r; memset(&r, 0, sizeof r); r.source = src; r.kind = AskKind::Question; r.sinks = SINK_WEB; r.session = s; strcpy(r.text, t); return go(r); }
Outcome Rig::spin(uint8_t topic, bool a) { static AskRequest r; memset(&r, 0, sizeof r); r.source = AskSource::Drum; r.kind = AskKind::Topic; r.topic = topic; r.tone = 1; r.sinks = SINK_SCREEN; r.automatic = a; return go(r); }
