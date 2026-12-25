// The long things, in files. See key_file.h.
#include "key_file.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>

#if defined(LUA_STORE_ENABLED)      // the builds whose LittleFS is there and large
#define KEY_FILES 1
#include <LittleFS.h>
#endif
#include "../debug/dbg_log.h"

namespace {
const size_t kMost = 8192;         // the market settings: up to 6 KB

bool nvsGet(const char *ns, const char *key, char *out, size_t cap) {
  out[0] = 0;
  Preferences p;
  if (!p.begin(ns, true)) return false;
  if (p.isKey(key)) p.getString(key, out, cap);
  p.end();
  return out[0] != 0;
}
bool nvsHas(const char *ns, const char *key) {
  Preferences p;
  if (!p.begin(ns, true)) return false;
  const bool have = p.isKey(key);
  p.end();
  return have;
}
bool nvsRemove(const char *ns, const char *key) {
  if (!nvsHas(ns, key)) return true;
  Preferences p;
  if (!p.begin(ns, false)) return false;
  const bool ok = p.remove(key);
  p.end();
  return ok;
}

#if defined(KEY_FILES)
String pathOf(const char *ns, const char *key) { return String("/keys/") + ns + "." + key; }

size_t fileRead(const char *ns, const char *key, uint8_t *out, size_t cap) {
  const String path = pathOf(ns, key);
  if (!LittleFS.exists(path)) return 0;
  File f = LittleFS.open(path, "r");
  if (!f) return 0;
  const size_t n = f.size();
  const bool ok = n && n <= cap && f.read(out, n) == n;
  f.close();
  return ok ? n : 0;
}
bool fileWrite(const char *ns, const char *key, const uint8_t *value, size_t n) {
  const String path = pathOf(ns, key), tmp = path + ".tmp";
  if (!LittleFS.exists("/keys")) LittleFS.mkdir("/keys");
  File f = LittleFS.open(tmp, "w");
  if (!f) return false;
  const bool ok = f.write(value, n) == n;
  f.close();
  if (!ok || !LittleFS.rename(tmp, path)) { LittleFS.remove(tmp); return false; }
  uint8_t *back = (uint8_t *)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  const bool same = back && fileRead(ns, key, back, n) == n && !memcmp(back, value, n);
  if (back) memset(back, 0, n);
  heap_caps_free(back);
  return same;
}
bool fileGet(const char *ns, const char *key, char *out, size_t cap) {
  const size_t n = fileRead(ns, key, (uint8_t *)out, cap - 1);
  out[n] = 0;
  return n > 0;
}
bool filePut(const char *ns, const char *key, const char *value) { return fileWrite(ns, key, (const uint8_t *)value, strlen(value)); }
#endif
}  // namespace

bool keyFileGet(const char *ns, const char *key, char *out, size_t cap) {
#if defined(KEY_FILES)
  if (fileGet(ns, key, out, cap)) return true;
#endif
  return nvsGet(ns, key, out, cap);
}

bool keyFileHas(const char *ns, const char *key) {
#if defined(KEY_FILES)
  if (LittleFS.exists(pathOf(ns, key))) return true;
#endif
  return nvsHas(ns, key);
}

bool keyFileSet(const char *ns, const char *key, const char *value) {
#if defined(KEY_FILES)
  if (value) return filePut(ns, key, value) && nvsRemove(ns, key);
  const String path = pathOf(ns, key);
  const bool gone = !LittleFS.exists(path) || LittleFS.remove(path);
  return nvsRemove(ns, key) && gone;
#else
  if (!value) return nvsRemove(ns, key);
  Preferences p;
  if (!p.begin(ns, false)) return false;
  const bool ok = p.putString(key, value) == strlen(value);
  p.end();
  return ok;
#endif
}

size_t blobFileGet(const char *ns, const char *key, uint8_t *out, size_t cap) {
#if defined(KEY_FILES)
  if (const size_t n = fileRead(ns, key, out, cap)) return n;
#endif
  Preferences p;
  if (!p.begin(ns, true)) return 0;
  size_t n = p.isKey(key) ? p.getBytesLength(key) : 0;
  if (n && (n > cap || p.getBytes(key, out, n) != n)) n = 0;
  p.end();
  return n;
}

bool blobFileSet(const char *ns, const char *key, const uint8_t *value, size_t n) {
#if defined(KEY_FILES)
  return fileWrite(ns, key, value, n) && nvsRemove(ns, key);
#else
  Preferences p;
  if (!p.begin(ns, false)) return false;
  const bool ok = p.putBytes(key, value, n) == n;
  p.end();
  return ok;
#endif
}

void keyFilesMove() {
#if defined(KEY_FILES)
  static const char *const KEYS[][2] = {{"rb", "token"}, {"aero", "key"}, {"yr", "ais"}};
  char *v = (char *)heap_caps_malloc(kMost, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!v) return;
  for (const auto &k : KEYS) {
    if (!nvsGet(k[0], k[1], v, kMost)) continue;
    const size_t n = strlen(v);
    // A file that is there already is the newer one: an older build may have left its copy in NVS.
    const bool have = LittleFS.exists(pathOf(k[0], k[1]));
    const bool ok = have || filePut(k[0], k[1], v);
    const bool freed = ok && nvsRemove(k[0], k[1]);
    dbgLogf("[keys] %s.%s, %u characters: %s\n", k[0], k[1], (unsigned)n, freed ? "moved out of NVS" : "stays in NVS, the move failed");
  }
  if (nvsHas("market", "cfg")) {
    const bool have = LittleFS.exists(pathOf("market", "cfg"));
    const size_t n = have ? 1 : blobFileGet("market", "cfg", (uint8_t *)v, kMost);     // no file yet: this reads NVS
    const bool ok = n && (have || fileWrite("market", "cfg", (const uint8_t *)v, n)) && nvsRemove("market", "cfg");
    dbgLogf("[keys] market.cfg: %s\n", ok ? "moved out of NVS" : "stays in NVS, the move failed");
  }
  memset(v, 0, kMost);
  heap_caps_free(v);
#endif
}
