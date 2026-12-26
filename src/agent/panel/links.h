// What the owner has given the agent to work with: sources (a public or their own HTTP API), MCP connectors, skills.
// The part without a network or a panel in it: names, addresses, the value in an answer, the words of a request.
// tools/claude_agent/test/links_test.cpp. The rest is src/agent/links.cpp.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "orc_json.h"
#include "orc_mem.h"

namespace orc {
struct Url { bool tls; char host[80]; uint16_t port; const char *path; };       // path points into what was read, "" for none

bool link_name_ok(const char *s);                         // a-z A-Z 0-9 _ -, 1 to 24
bool url_read(const char *s, Url &u);                     // http or https, no user@, nothing that is not printable
bool host_home(const char *host);                         // the owner's own network: http goes nowhere else
bool url_fill(const char *url, const char *q, Buf &out);  // {q} of the address becomes q, escaped
Span json_path(Span root, const char *path);              // "rates.RUB", "0.name", "" is all of it
bool link_text(Span v, Buf &out, size_t most);            // a string as text, anything else as it is written
float link_number(const char *s);                         // "1 234,5 руб" is 1234.5; NAN: no number
bool link_asked(const char *words, const char *text);     // is one of the words (commas between them) in the text? "" is yes

// The connectors for one question, of "mcp":[{name,url,token,tools:["..."],about,words,clock,off}]. Both stay empty if none is wanted.
// known: the names of those that this conversation has already used, with a space after each.
int mcp_words(MemPool &pool, Span list, const char *text, bool clock, const char *known, Buf &servers, Buf &tools, Buf &names);

// The head of a SKILL.md: --- name: ... description: ... ---. body: where the text begins.
bool skill_head(const char *s, size_t n, Buf &name, Buf &about, size_t &body);

extern bool g_foreign;                                    // this question has read words of strangers: see panel_tools.cpp
}  // namespace orc
