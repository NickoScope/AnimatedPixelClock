// The panel's settings of the agent, one place for the computer and the firmware.
// The owner, 2026-12-25: Sonnet by default. It draws well and keeps to one screen; Haiku did neither.
#pragma once
#include "orc_agent.h"

namespace orc {
inline void panel_config(Config &c) {
    strcpy(c.model, "claude-sonnet-5-6");
    c.max_tokens = 8000;            // a scene in Lua is longer than a drawing for the beam
    c.deadline_ms = 120000; c.idle_ms = 30000; c.reserve_ms = 20000;
}
// Measured: about $0.012 a question, $0.03 a scene, $0.04 with a web search. 20 and 5 a day keep
// an ordinary month near $10; the hard limit is the one set on the key in Anthropic's console.
#if defined(AGENT_TEST_HOST)
inline QuotaLimits panel_limits() { QuotaLimits q = { 900, 5, 900 }; return q; }   // the scripted server costs nothing
#else
inline QuotaLimits panel_limits() { QuotaLimits q = { 20, 5, 5 }; return q; }
#endif
}  // namespace orc
