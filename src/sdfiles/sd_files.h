#pragma once
#include <stddef.h>
#include <stdint.h>
// ============================================================
// sd_files.h - the SD card in a browser: /sd
// ============================================================
// Look through the card, open, download, upload, make folders, rename, delete,
// take the card out safely. Everything but the page itself wants the agent's
// PIN: the journal on the card holds what was asked and answered.
//
//   GET  /sd                              the page
//   POST /api/sd        {"pin","op",...}  list {path, from} | mkdir {path} | rename {path, to}
//                                         | delete {path} (a folder in portions: "more" says call again)
//                                         | eject | mount
//   GET  /api/sd/file?path&from           up to 32 KB from there; X-Size is the whole. PIN in X-Agent-Pin
//   POST /api/sd/file?path&from&last      one piece of an upload (multipart), the same header
//
// Files go in pieces so that the screen goes on moving: every piece is one turn
// of loop(). For loop() only.
#if defined(AGENT_ENABLED)
// A whole file onto the card, its folder made if there is none ("/photos/x.jpg"). nullptr: done; else why not, in Russian.
const char *sdFileWrite(const char *path, const uint8_t *p, size_t n);
void sdFilesWebBegin();
#endif
