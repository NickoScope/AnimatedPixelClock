#pragma once
// ============================================================
// key_file.h - the long things, in files instead of NVS
// ============================================================
// NVS is 20 KB for every setting of the firmware, and on the owner's panel it
// was full on 2026-12-25: 504 entries of 504, so a new setting was refused in
// silence. An API key is the longest thing in it - RTT's token may take 2 KB -
// and needs none of what NVS is for. So the keys live in LittleFS, /keys, which
// no route serves. A key still in NVS is read from there, and moved at the start.
#include <stddef.h>
#include <stdint.h>

// The value, "" when there is none. ns and key are what NVS called it.
bool keyFileGet(const char *ns, const char *key, char *out, size_t cap);
bool keyFileHas(const char *ns, const char *key);
bool keyFileSet(const char *ns, const char *key, const char *value);   // nullptr removes it, from both places

// The same for a record of bytes: the market pages' settings, 1.5 KB, which NVS wants room for twice at
// every change. The length, 0 when there is none.
size_t blobFileGet(const char *ns, const char *key, uint8_t *out, size_t cap);
bool   blobFileSet(const char *ns, const char *key, const uint8_t *value, size_t n);

// setup(), once LittleFS is mounted: out of NVS only after the file has been read back the same.
void keyFilesMove();
