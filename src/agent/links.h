#pragma once
// ============================================================
// links.h - what the owner connects to the agent: sources, connectors, skills
// ============================================================
// A source is an address that answers with JSON (or text): free, asked by the panel itself, for Claude (action "api"), for an
// errand and for an "if". A connector is an MCP server: Anthropic's side talks to it, the panel names it in the request, only
// when the question is about it and only with the tools the owner ticked (panel/mcp_send.h). A skill is a text of the owner's,
// /skills/<name>/SKILL.md on the card, that Claude reads when it needs it.
// The secrets are in /agent/links.json, which no route serves, and Claude never sees them.
// /links is the page, /api/links behind the agent's PIN. Of loop(), but for linksApi and linksMcp.
#include <ArduinoJson.h>
#include <stdint.h>
#include "nc_mem.h"
#if defined(AGENT_ENABLED)
void linksBegin();
const uint8_t *linksRoots();                                                   // the certificate authorities, for whoever else speaks TLS
void linksLoop();
void linksWebBegin();
void linksForget();                                                           // everything connected, with its secrets
void linksBrief(JsonObject o);                                                // for the surroundings of a question
bool linksSkill(const char *name, String &out);                               // its text
bool linksGuide(const char *query, String &out);                              // a chapter of PANEL.md, by its number or words
bool linksGuideNew(String &out);                                              // the whole of it, once after every change
bool linksKnown(const char *source);
void linksNames(JsonArray to);                                                // the sources that need no query

// On the broker's task, inside a conversation.
bool linksApi(const char *name, const char *query, nc::Buf &out, uint32_t ms);
int  linksMcp(const char *text, uint32_t session, bool clock, char *&servers, char *&tools);     // PSRAM, the caller's to free
void linksMcpEnd(bool ok, const char *detail);
// Panel Studio on Home Assistant (tools/ha/panel_studio): a picture or a screen drawn there by a browser engine. path:
// "/screen", "/festive" or "/photos"; body: its JSON, nullptr for a GET. The answer, or why not, is in out.
bool linksStudio(const char *path, const char *body, nc::Buf &out, uint32_t ms);

// For the errands.
float linksNumber(const char *source);                                        // the last one, asked for every five minutes while somebody wants it; NAN
bool  linksAsk(const char *source, uint16_t task, const char *text, const char *name);     // errandsApi() is told when it is there
void  errandsApi(uint16_t task, const char *name, const char *text, const char *value, bool ok);
#endif
