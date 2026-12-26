// The owner's MCP connectors, put into a request and taken out of its answer as they pass.
// No Arduino here: tools/claude_agent/test/links_test.cpp tries it.
//
// The core (oracle_core, not to be changed) knows neither "mcp_servers" nor the blocks "mcp_tool_use". Its reader refuses
// a stream of input for a kind it does not know, but it does know "server_tool_use", which is the same thing for it:
// something the server did, to be sent back as it came. So on the way in "mcp_tool_use" becomes "server_tool_use","mcp":1
// and on the way out it becomes itself again. Inside a JSON string the quotation marks are escaped, so no text can be
// taken for either.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

namespace orc {
#define MCP_BETA "mcp-client-2025-11-20"

// Finds up to two words in a stream, wherever it is cut, and puts others in their place.
class Swap {
public:
    struct Pair { const char *from, *to; };
    typedef bool (*Out)(void *, const char *, size_t);
    void begin(const Pair *w, int n) { w_ = w; n_ = n; k_ = 0; for (int &h : hits) h = 0; }
    bool put(char c, Out out, void *ctx) {
        h_[k_++] = c;
        while (k_) {
            bool may = false;
            for (int i = 0; i < n_; i++) {
                const size_t l = strlen(w_[i].from);
                if (k_ > l || memcmp(h_, w_[i].from, k_)) continue;
                if (k_ < l) { may = true; continue; }
                k_ = 0; hits[i]++;
                return out(ctx, w_[i].to, strlen(w_[i].to));
            }
            if (may) return true;
            if (!out(ctx, h_, 1)) return false;
            memmove(h_, h_ + 1, --k_);
        }
        return true;
    }
    bool flush(Out out, void *ctx) { const size_t k = k_; k_ = 0; return !k || out(ctx, h_, k); }
    int hits[2] = {0, 0};
private:
    const Pair *w_ = nullptr; int n_ = 0; size_t k_ = 0; char h_[40];
};

// The request. servers: "mcp_servers":[...],   tools: ,{"type":"mcp_toolset",...}   nullptr: nothing is changed.
class McpSend {
public:
    typedef Swap::Out Out;
    McpSend(Out out, void *ctx) : out_(out), ctx_(ctx) {}
    void begin(const char *servers, const char *tools) {
        servers_ = servers; tools_ = tools; at_ = HEAD; n_ = 0;
        first_ = true;
        pair_[0] = {"\"server_tool_use\",\"mcp\":1", "\"mcp_tool_use\"           "};    // as long as it was: the length is told already
        pair_[1] = {"],\"messages\":[", nullptr};
        swap_.begin(pair_, 1);
    }
    bool write(const char *p, size_t n) {
        if (!servers_ || !tools_) return out_(ctx_, p, n);
        if (at_ == HEAD) {                                    // the core writes its headers first, in one piece
            static const char kLen[] = "Content-Length: ", kKey[] = "x-api-key: ";
            char *const h = h_, *const t = t_;                // not on the stack: the connection is written from the deepest place there is
            if (n >= sizeof h_) return false;
            memcpy(h, p, n); h[n] = 0;
            char *len = strstr(h, kLen), *key = strstr(h, kKey), *end;
            if (!len || !key || key < len) return false;
            const unsigned long was = strtoul(len + sizeof kLen - 1, &end, 10);
            *len = 0; *key = 0;
            const int k = snprintf(t, sizeof t_, "%s%s%lu%santhropic-beta: " MCP_BETA "\r\n%s", h, kLen, (unsigned long)(was + strlen(servers_) + strlen(tools_)), end, kKey);
            at_ = KEY;
            return k > 0 && k < (int)sizeof t_ && out_(ctx_, t, (size_t)k);
        }
        if (at_ == KEY) {                                     // the key, then an empty line of its own
            if (n == 4 && !memcmp(p, "\r\n\r\n", 4)) at_ = BODY;
            return out_(ctx_, p, n);
        }
        for (size_t i = 0; i < n; i++) if (!take(p[i])) return false;
        return flush();
    }
    // The end of the body is the end of the last write, and no word of ours is unfinished there: it ends in }.
private:
    static bool store(void *me, const char *p, size_t n) { McpSend &m = *static_cast<McpSend *>(me); for (size_t i = 0; i < n; i++) if (!m.one(p[i])) return false; return true; }
    bool one(char c) { b_[n_++] = c; return n_ < sizeof b_ || flush(); }
    bool flush() { const size_t k = n_; n_ = 0; return !k || out_(ctx_, b_, k); }
    bool take(char c) {
        if (first_) { first_ = false; tail_ = 0; return c == '{' && one(c) && store(this, servers_, strlen(servers_)); }
        if (tail_ >= 0) {                                     // before the messages: the end of the tools, once
            static const char kEnd[] = "],\"messages\":[";
            if (c == kEnd[tail_]) {
                if (++tail_ < (int)sizeof kEnd - 1) return true;
                tail_ = -1;
                return store(this, tools_, strlen(tools_)) && store(this, kEnd, sizeof kEnd - 1);
            }
            const int k = tail_; tail_ = 0;
            if (k && !store(this, kEnd, (size_t)k)) return false;
            if (c == ']') { tail_ = 1; return true; }
            return one(c);
        }
        return swap_.put(c, store, this);
    }
    enum { HEAD, KEY, BODY } at_ = HEAD;
    Out out_; void *ctx_;
    const char *servers_ = nullptr, *tools_ = nullptr;
    Swap::Pair pair_[2]; Swap swap_;
    bool first_ = true; int tail_ = 0;
    char b_[512], h_[560], t_[640]; size_t n_ = 0;
};

// The answer. The words get longer, so its chunks are taken off here and the header that promises them goes too.
class McpRecv {
public:
    void begin() {
        static const Swap::Pair W[] = {{"\"mcp_tool_use\"", "\"server_tool_use\",\"mcp\":1"}, {"\"mcp_tool_result\"", "\"mcp_tool_result\""}};
        swap_.begin(W, 2); at_ = LINE; ln_ = 0; left_ = 0; chunked_ = false; n_ = r_ = 0; bad = false;
    }
    enum { TAKES = 512 };                                     // bytes at a time, and only when empty()
    bool empty() const { return r_ == n_; }
    bool done() const { return at_ == END; }
    void feed(const char *p, size_t n) {
        n_ = r_ = 0;
        for (size_t i = 0; i < n && !bad; i++) take(p[i]);
    }
    void finish() { if (empty()) n_ = r_ = 0; swap_.flush(store, this); }
    size_t read(char *p, size_t cap) { size_t k = n_ - r_; if (k > cap) k = cap; memcpy(p, b_ + r_, k); r_ += k; return k; }
    bool used() const { return swap_.hits[0] || swap_.hits[1]; }        // something of a connector's is in it
    bool bad = false;
private:
    static bool store(void *me, const char *p, size_t n) { McpRecv &m = *static_cast<McpRecv *>(me); if (m.n_ + n > sizeof m.b_) { m.bad = true; return false; } memcpy(m.b_ + m.n_, p, n); m.n_ += n; return true; }
    void take(char c) {
        switch (at_) {
        case LINE:
            if (ln_ < sizeof l_) l_[ln_] = c;
            ln_++;
            if (c != '\n') { if (ln_ == sizeof l_) { store(this, l_, ln_); at_ = LONG; } return; }
            if (ln_ <= 2) { store(this, l_, ln_); ln_ = 0; at_ = chunked_ ? SIZE : BODY; return; }
            if (ln_ > 18 && !strncasecmp(l_, "transfer-encoding:", 18)) chunked_ = true; else store(this, l_, ln_);
            ln_ = 0;
            return;
        case LONG: store(this, &c, 1); if (c == '\n') { at_ = LINE; ln_ = 0; } return;
        case BODY: swap_.put(c, store, this); return;
        case SIZE:
            if (c != '\n') { if (ln_ < 15) l_[ln_++] = c; return; }
            l_[ln_] = 0; ln_ = 0;
            { char *e; left_ = strtoul(l_, &e, 16); if (e == l_ || left_ > 0x4000000UL) { bad = true; return; } }
            at_ = left_ ? DATA : END;
            if (at_ == END) swap_.flush(store, this);
            return;
        case DATA: swap_.put(c, store, this); if (!--left_) at_ = CRLF; return;
        case CRLF: if (c == '\n') at_ = SIZE; return;
        case END: return;
        }
    }
    enum { LINE, LONG, BODY, SIZE, DATA, CRLF, END } at_ = LINE;
    Swap swap_;
    char l_[200]; size_t ln_ = 0; unsigned long left_ = 0; bool chunked_ = false;
    char b_[1600]; size_t n_ = 0, r_ = 0;
};
}  // namespace orc
