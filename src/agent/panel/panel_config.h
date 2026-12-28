// The panel's settings of the agent, one place for the computer and the firmware.
// The owner, 2026-12-25: Sonnet by default. It draws well and keeps to one screen; Haiku did neither.
#pragma once
#include "nc_agent.h"

namespace nc {
ToolSet panel_tools();
inline void panel_config(Config &c) {
    strcpy(c.model, "claude-sonnet-5-6");
    strcpy(c.effort, "medium");     // against low, on the same questions: fuller scenes for 2 s and a fifth of a cent more
    c.max_tokens = 12000;           // a scene of 14000 characters
    c.max_calls = 8;                // live data, up to three tries at a scene, the answer; a screen changed in places took all of six (2026-12-27)
    c.deadline_ms = 170000; c.idle_ms = 30000; c.reserve_ms = 20000;
}
// 2026-12-27, the exam: 15 cents a question at the most, 65 thousand tokens in, those from the cache counted in full.
// Measured 2026-12-25 with the whole SDK in the request: $0.03-0.045 a question with its scene, about $0.085 with
// a web search. Every day to the limits is about $25 a month; the hard limit is the one set on the key in Anthropic's console.
#if defined(AGENT_TEST_HOST)
inline QuotaLimits panel_limits() { QuotaLimits q = { 900, 5, 900, 0 }; return q; }   // the scripted server costs nothing
#else
inline QuotaLimits panel_limits() { QuotaLimits q = { 20, 5, 5, 0 }; return q; }
#endif
}  // namespace nc
