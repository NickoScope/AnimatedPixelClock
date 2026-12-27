#pragma once
#include <stddef.h>
#include <stdint.h>
#include <functional>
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
// The same path over an old file, by way of a temporary one: a lost power leaves the old or the new.
const char *sdFileReplace(const char *path, const uint8_t *p, size_t n);
const char *sdFileAppend(const char *path, const uint8_t *p, size_t n);
// The last most bytes of a file, PSRAM, free() it; nullptr if there is none.
char *sdFileRead(const char *path, size_t most, size_t &n);
const char *sdFileRemove(const char *path);                                   // and its folder, if that is empty then
void sdFolders(const char *path, int most, const std::function<void(const char *)> &each);
void sdFolderMake(const char *path);                                          // if it is not there
bool sdCardIn();
const char *sdRoot();                                                         // "/sdcard", for fopen(); FatFs here is reentrant: any task may
void sdFilesWebBegin();
#endif
