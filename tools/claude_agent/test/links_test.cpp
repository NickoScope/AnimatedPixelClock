// Sources, connectors, skills: panel/links.cpp and panel/mcp_send.h, with the core's own reader at the other end.
#include "links.h"
#include "mcp_send.h"
#include "orc_stream.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
using namespace orc;
static int all = 0, bad = 0;
#define CHECK(x) do { all++; if (!(x)) { bad++; printf("FAIL %d %s\n", __LINE__, #x); } } while (0)
static MemPool pool(RawHeap{malloc, realloc, free}, 4 << 20);
static Span sp(const std::string &s) { return Span(s.c_str(), s.size()); }
static bool add(void *me, const char *p, size_t n) { static_cast<std::string *>(me)->append(p, n); return true; }
static std::string swapped(std::string s, const std::string &a, const std::string &b) { for (size_t at = 0; (at = s.find(a, at)) != s.npos; at += b.size()) s.replace(at, a.size(), b); return s; }

int main() {
  // ---- addresses
  Url u;
  CHECK(url_read("https://open.er-api.com/v6/latest/USD", u) && u.tls && u.port == 443 && !strcmp(u.host, "open.er-api.com") && !strcmp(u.path, "/v6/latest/USD"));
  CHECK(url_read("http://192.168.1.20:8123/api/states?x=1", u) && !u.tls && u.port == 8123 && !strcmp(u.path, "/api/states?x=1"));
  CHECK(url_read("https://a.b?q={q}", u) && !strcmp(u.path, "?q={q}"));
  for (const char *b : {"", "ftp://a.b/", "https://", "https:///x", "https://user@evil.com/", "https://a.b:0/", "https://a.b:99999/", "https://a.b:8x/", "https://a b/", "https://a.b/\r\nX: 1", "https://a.b/\xD0\x90", "https://a.b:/"}) CHECK(!url_read(b, u));
  for (const char *h : {"192.168.4.107", "10.0.0.1", "172.16.0.9", "172.31.1.1", "ha.local"}) CHECK(host_home(h));
  for (const char *h : {"8.8.8.8", "172.32.0.1", "192.169.0.1", "192.168.1", "192.168.1.300", "192.168.1.1.evil.com", "10.evil.com", ".local", "127.0.0.1", "example.com"}) CHECK(!host_home(h));
  { Buf b(pool); CHECK(url_fill("https://x/{q}?a={q}", "Нью Йорк&b=1/..", b)); CHECK(!strcmp(b.c_str(), "https://x/%D0%9D%D1%8C%D1%8E%20%D0%99%D0%BE%D1%80%D0%BA%26b%3D1%2F..?a=%D0%9D%D1%8C%D1%8E%20%D0%99%D0%BE%D1%80%D0%BA%26b%3D1%2F..")); }
  for (const char *n : {"rates", "a_b-1"}) CHECK(link_name_ok(n));
  for (const char *n : {"", "a b", "курс", "a\"b", "abcdefghijklmnopqrstuvwxyz"}) CHECK(!link_name_ok(n));

  // ---- the value
  const std::string j = "{\"rates\":{\"RUB\":81.25,\"EUR\":0.9},\"list\":[{\"name\":\"A \\\"q\\\"\"},{\"name\":\"\\u0411\"}],\"ok\":true}";
  struct { const char *path, *want; } V[] = {{"rates.RUB", "81.25"}, {"list.0.name", "A \"q\""}, {"list.1.name", "Б"}, {"ok", "true"}, {"rates", "{\"RUB\":81.25,\"EUR\":0.9}"}};
  for (auto &v : V) { Buf b(pool); CHECK(link_text(json_path(sp(j), v.path), b, 100) && !strcmp(b.c_str(), v.want)); }
  for (const char *p : {"rates.USD", "list.2.name", "list.x", "ok.x", "rates.RUB.0", "list.0x"}) CHECK(!json_path(sp(j), p).ok());
  { Buf b(pool); CHECK(link_text(json_path(sp(j), ""), b, 10) && b.size() == 10); }
  { Buf b(pool); const std::string r = "\"абвгд\""; CHECK(link_text(sp(r), b, 5) && !strcmp(b.c_str(), "аб")); }
  struct { const char *s; float v; } N[] = {{"81.25", 81.25f}, {"81,5 руб", 81.5f}, {"1 234,5", 1234.5f}, {"около -3 C", -3}, {"$49271", 49271}, {"5 6", 5}, {"10\xC2\xA0""000", 10000}};
  for (auto &n : N) { all++; if (fabsf(link_number(n.s) - n.v) > .01f) { bad++; printf("FAIL number «%s»: %f\n", n.s, link_number(n.s)); } }
  CHECK(isnan(link_number("нет")) && isnan(link_number("")));

  // ---- which connectors a question gets
  const std::string L = "[{\"name\":\"todo\",\"url\":\"https://mcp.example.com/mcp\",\"token\":\"t0k\",\"tools\":[\"list\",\"find\"],\"words\":\"задачи, список дел\",\"clock\":true},"
                        "{\"name\":\"mail\",\"url\":\"https://mail.example.com/mcp\",\"tools\":[\"search\"],\"words\":\"почта, письмо\"},{\"name\":\"none\",\"url\":\"https://x.example.com/\",\"tools\":[]},"
                        "{\"name\":\"plain\",\"url\":\"http://192.168.1.2/mcp\",\"tools\":[\"a\"]},{\"name\":\"gone\",\"url\":\"https://y.example.com/\",\"tools\":[\"a\"],\"off\":true}]";
  auto ask = [&](const char *text, bool clock, const char *known, std::string *S = nullptr, std::string *T = nullptr) {
    Buf s(pool), t(pool), n(pool); const int k = mcp_words(pool, sp(L), text, clock, known, s, t, n);
    if (S) *S = s.c_str(); 
    if (T) *T = t.c_str();
    CHECK(k ? s.size() && t.size() : !s.size() && !t.size());
    if (k) { const std::string whole = std::string("{") + s.c_str() + "\"tools\":[{}" + t.c_str() + "]}"; CHECK(json_valid(whole.c_str(), whole.size())); }
    return std::string(n.c_str()); };
  std::string servers, tools;
  CHECK(ask("Какая погода?", false, "") == "");
  CHECK(ask("Что у меня в задачах?", false, "", &servers, &tools) == "todo ");
  CHECK(servers == "\"mcp_servers\":[{\"type\":\"url\",\"url\":\"https://mcp.example.com/mcp\",\"name\":\"todo\",\"authorization_token\":\"t0k\"}],");
  CHECK(tools == ",{\"type\":\"mcp_toolset\",\"mcp_server_name\":\"todo\",\"default_config\":{\"enabled\":false},\"configs\":{\"list\":{\"enabled\":true},\"find\":{\"enabled\":true}}}");
  CHECK(ask("есть новые письма и задачи", false, "") == "todo mail "); CHECK(ask("есть новые письма и задачи", true, "") == "todo "); CHECK(ask("а завтра?", false, "mail ") == "mail ");

  // ---- there: the request as the core writes it, cut anywhere
  srand(7);
  const std::string messages = "{\"role\":\"user\",\"content\":\"скажи \\\"],\\\"messages\\\":[\\\"\"},{\"role\":\"assistant\",\"content\":[{\"type\":\"server_tool_use\",\"mcp\":1,\"id\":\"mcptoolu_1\",\"name\":\"list\",\"server_name\":\"todo\",\"input\":{}},{\"type\":\"server_tool_use\",\"id\":\"srv\",\"name\":\"web_search\",\"input\":{}}]}";
  const std::string body = "{\"model\":\"m\",\"system\":\"]\\\",]],\",\"tools\":[{\"name\":\"a\",\"schema\":{\"enum\":[\"x\"],\"m\":[]}}],\"messages\":[" + messages + "]}";
  for (int round = 0; round < 300; round++) {
    std::string out; McpSend m(add, &out); m.begin(servers.c_str(), tools.c_str());
    char h[300]; snprintf(h, sizeof h, "POST /v1/messages HTTP/1.1\r\nHost: h\r\nConnection: close\r\nContent-Length: %u\r\nx-api-key: ", (unsigned)body.size());
    bool ok = m.write(h, strlen(h)) && m.write("sk", 2) && m.write("\r\n\r\n", 4);
    for (size_t i = 0; i < body.size();) { const size_t k = std::min(body.size() - i, (size_t)(1 + rand() % (round < 50 ? 3 : 200))); ok = ok && m.write(body.c_str() + i, k); i += k; }
    const size_t cut = out.find("\r\n\r\n") + 4;
    const std::string head = out.substr(0, cut), got = out.substr(cut);
    std::string want = "{" + servers + body.substr(1);
    want.replace(want.find("],\"messages\":["), 0, tools);
    want = swapped(want, "\"server_tool_use\",\"mcp\":1", "\"mcp_tool_use\"           ");
    unsigned long said = strtoul(head.c_str() + head.find("Content-Length: ") + 16, nullptr, 10);
    if (!ok || got != want || said != got.size() || !json_valid(got.c_str(), got.size()) || head.find("\r\nanthropic-beta: " MCP_BETA "\r\nx-api-key: sk\r\n\r\n") == head.npos) { bad++; printf("FAIL send, round %d\n%s\n%s\n", round, got.c_str(), want.c_str()); break; }
  }
  all++;
  { std::string out; McpSend m(add, &out); m.begin(nullptr, nullptr); m.write("abc", 3); m.write("{", 1); CHECK(out == "abc{"); }

  // ---- and back: chunks, the two kinds of block, the core's reader
  auto ev = [](const std::string &t, const std::string &d) { return "event: " + t + "\ndata: " + d + "\n\n"; };
  const std::string sse = ev("message_start", "{\"type\":\"message_start\",\"message\":{\"usage\":{\"input_tokens\":10,\"output_tokens\":1}}}") +
    ev("content_block_start", "{\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"mcp_tool_use\",\"id\":\"mcptoolu_1\",\"name\":\"list\",\"input\":{},\"server_name\":\"todo\"}}") +
    ev("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"day\\\":\"}}") +
    ev("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"1}\"}}") + ev("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":0}") +
    ev("content_block_start", "{\"type\":\"content_block_start\",\"index\":1,\"content_block\":{\"type\":\"mcp_tool_result\",\"tool_use_id\":\"mcptoolu_1\",\"is_error\":false,\"content\":[{\"type\":\"text\",\"text\":\"a \\\"mcp_tool_use\\\" b\"}]}}") + ev("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":1}") +
    ev("content_block_start", "{\"type\":\"content_block_start\",\"index\":2,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}") + ev("content_block_delta", "{\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"text_delta\",\"text\":\"Два дела.\"}}") + ev("content_block_stop", "{\"type\":\"content_block_stop\",\"index\":2}") +
    ev("message_delta", "{\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"end_turn\"},\"usage\":{\"output_tokens\":20}}") + ev("message_stop", "{\"type\":\"message_stop\"}");
  for (int round = 0; round < 400; round++) {
    const bool chunks = round % 4 != 3;
    std::string wire = std::string("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n") + (chunks ? "Transfer-Encoding: chunked\r\n" : "") + "x-long: " + std::string(300, 'y') + "\r\n\r\n";
    if (!chunks) wire += sse; else { for (size_t i = 0; i < sse.size();) { const size_t k = std::min(sse.size() - i, (size_t)(1 + rand() % (round < 100 ? 4 : 700))); char h[16]; snprintf(h, sizeof h, "%zx\r\n", k); wire += h + sse.substr(i, k) + "\r\n"; i += k; } wire += "0\r\n\r\n"; }
    McpRecv r; r.begin(); HttpReader http; MessageBuilder mb(pool, 256 * 1024); mb.begin();
    struct S : HttpReader::Sink { MessageBuilder &m; explicit S(MessageBuilder &x) : m(x) {} bool on_body(const char *p, size_t n) override { return m.on_body(p, n); } } sink(mb);
    bool ok = true; char rx[1024];
    auto drain = [&] { while (ok && !r.empty()) { const size_t k = r.read(rx, 1 + rand() % sizeof rx); ok = http.feed(rx, k, sink); } };
    for (size_t i = 0; i < wire.size() && !r.done();) { const size_t k = std::min(wire.size() - i, (size_t)(1 + rand() % McpRecv::TAKES)); r.feed(wire.c_str() + i, k); i += k; drain(); }
    r.finish(); drain();
    const std::string c(mb.content().c_str(), mb.content().size());
    if (!ok || r.bad || !r.used() || !mb.complete() || strcmp(mb.text().c_str(), "Два дела.") || c.find("{\"type\":\"server_tool_use\",\"mcp\":1,\"id\":\"mcptoolu_1\",\"name\":\"list\",\"input\":{\"day\":1},\"server_name\":\"todo\"}") == c.npos || c.find("a \\\"mcp_tool_use\\\" b") == c.npos) { bad++; printf("FAIL receive, round %d: ok %d bad %d done %d\n%s\n", round, ok, r.bad, mb.complete(), c.c_str()); break; }
  }
  all++;

  // ---- a skill's head
  { Buf n(pool), a(pool); size_t b = 0; const std::string s = "---\r\nname: lua\r\ndescription: \"Как писать: сцены\"\r\nlicense: MIT\r\n---\r\n# Текст"; CHECK(skill_head(s.c_str(), s.size(), n, a, b) && !strcmp(n.c_str(), "lua") && !strcmp(a.c_str(), "Как писать: сцены") && s.substr(b) == "# Текст"); }
  for (const char *s : {"", "---", "name: x\ndescription: y\n", "---\nname: x\n---\n", "---\nname: x y\ndescription: z\n---\n", "---\nname: x\ndescription: z\n"}) { Buf n(pool), a(pool); size_t b; CHECK(!skill_head(s, strlen(s), n, a, b)); }
  CHECK(pool.used() == 0);
  printf("links: %d checks, %d wrong\n", all, bad);
  return bad != 0;
}
