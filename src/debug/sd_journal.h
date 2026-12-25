#pragma once
// ============================================================
// sd_journal.h - every log line, kept on the SD card
// ============================================================
// The remote log (dbg_log.h) lives in PSRAM and dies with a restart, which is
// when it is wanted most. This copies it to the card, one file a day:
//   /journal/2026-12-25.log         the log, a time before each line (when it
//                                   was written out: within 5 s of the event),
//                                   a line at every start with the reason and
//                                   the crash, the state of memory once a minute
//   /journal/2026-12-25-agent.log   what was asked of the agent and answered.
//                                   Personal: no route serves it, only the card.
// The card's own task writes (clip_sd.cpp), so loop() never waits for the card.
// The last seconds before a crash are lost. Nothing is ever deleted; writing
// stops when the card has under 200 MB left.
#include <stdint.h>

#if defined(AGENT_ENABLED)
#define SD_JOURNAL_ENABLED

// From any task. A line of its own; kept in PSRAM until the next write.
void sdJournalNote(const char *line);
void sdJournalPrivate(const char *line);

// The card's task: root is where the card is mounted ("/sdcard").
void sdJournalWrite(const char *root, uint64_t freeBytes);

// GET /api/journal                          the days there are, and their sizes
// GET /api/journal?day=2026-12-25&from=N    16 KB from N; a negative N counts from the end
void sdJournalWebBegin();
#endif
