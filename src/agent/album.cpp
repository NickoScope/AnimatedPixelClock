// The scenes the owner kept. See album.h.
#if defined(AGENT_ENABLED)
#include "album.h"
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <mbedtls/base64.h>
#include <time.h>
#include "../clips/clip_sd.h"

namespace {
const char  *kDir       = "/scenes";
const int    kMostFlash = 40;              // LittleFS is shared with the effects; a card has no limit of ours
const int    kMostRead  = 1000;            // files a listing looks at: loop() waits for it
const size_t kMostBytes = 200 * 1024;      // a photograph is a script of up to 130 KB

fs::FS &store() {
#if defined(CLIPS_SD_ENABLED)
  if (clipSdMounted()) return clipSdFs();
#endif
  return LittleFS;
}
String pathOf(const char *id) { return String(kDir) + "/" + id + ".lua"; }
// One line, so that it stays a comment.
String oneLine(const char *s) {
  String o;
  for (; *s; s++) o += (uint8_t)*s < 0x20 ? ' ' : *s;
  return o;
}
}  // namespace

bool albumOnCard() {
#if defined(CLIPS_SD_ENABLED)
  return clipSdMounted();
#else
  return false;
#endif
}

bool albumIdOk(const char *id) {
  size_t n = 0, dashes = 0;
  for (; id && id[n]; n++) {
    if (id[n] == '-') dashes++;
    else if (id[n] < '0' || id[n] > '9') return false;
  }
  return n >= 3 && n <= 24 && dashes == 1;
}

int albumList(String *ids, int from, int max, int &total) {
  total = 0;
  File dir = store().open(kDir);
  if (!dir || !dir.isDirectory()) return 0;
  // The newest from+max, kept in order as they are met.
  const int keep = from + max;
  String *top = new String[keep];
  int n = 0;
  for (File f = dir.openNextFile(); f && total < kMostRead; f = dir.openNextFile()) {
    String s = f.name();
    s = s.substring(s.lastIndexOf('/') + 1);
    if (!s.endsWith(".lua")) continue;
    s.remove(s.length() - 4);
    if (!albumIdOk(s.c_str())) continue;
    total++;
    int at = n;
    while (at > 0 && top[at - 1] < s) at--;
    if (at >= keep) continue;
    if (n < keep) n++;
    for (int k = n - 1; k > at; k--) top[k] = top[k - 1];
    top[at] = s;
    esp_task_wdt_reset();
  }
  int got = 0;
  for (int k = from; k < n; k++) ids[got++] = top[k];
  delete[] top;
  return got;
}

String albumSave(const char *question, const char *answer, const uint8_t *thumb, const char *lua, size_t len, String &why) {
  fs::FS &fs = store();
  if (!fs.exists(kDir) && !fs.mkdir(kDir)) { why = "не удалось создать папку scenes"; return ""; }
  if (!albumOnCard()) {
    int total; String none[1];
    albumList(none, 0, 1, total);
    if (total >= kMostFlash) { why = "без SD-карты помещается 40 рисунков: удалите лишний"; return ""; }
  }
  char id[24];
  const time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  for (int k = 0;; k++) {                  // two in one second, or a clock that is not set
    snprintf(id, sizeof id, "%04d%02d%02d-%02d%02d%02d%s", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, "");
    if (k) snprintf(id + strlen(id), sizeof id - strlen(id), "%d", k);
    if (!fs.exists(pathOf(id))) break;
    if (k > 9) { why = "часы панели не идут"; return ""; }
  }
  String head = "-- @q " + oneLine(question) + "\n-- @a " + oneLine(answer) + "\n-- @p ";
  if (thumb) {
    const size_t cap = (ALBUM_THUMB + 2) / 3 * 4 + 1;
    unsigned char *b = (unsigned char *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t n = 0;
    if (b && !mbedtls_base64_encode(b, cap, &n, thumb, ALBUM_THUMB)) head += (const char *)b;
    heap_caps_free(b);
  }
  head += "\n";
  const String tmp = String(kDir) + "/save.tmp", path = pathOf(id);
  File f = fs.open(tmp, "w");
  if (!f) { why = "карта не принимает запись"; return ""; }
  const bool ok = f.write((const uint8_t *)head.c_str(), head.length()) == head.length() && f.write((const uint8_t *)lua, len) == len;
  f.close();
  if (!ok || !fs.rename(tmp, path)) { fs.remove(tmp); why = "не хватило места"; return ""; }
  return id;
}

bool albumRead(const char *id, AlbumItem &out) {
  if (!albumIdOk(id)) return false;
  File f = store().open(pathOf(id), "r");
  if (!f || f.isDirectory()) return false;
  out.id = id;
  String *to[] = {&out.question, &out.answer, &out.thumb};
  for (int k = 0; k < 3; k++) {
    String line = f.readStringUntil('\n');
    const char want[] = {'-', '-', ' ', '@', "qap"[k], ' ', 0};
    if (!line.startsWith(want)) break;
    *to[k] = line.substring(6);
  }
  f.close();
  return true;
}

char *albumScript(const char *id, size_t &len) {
  if (!albumIdOk(id)) return nullptr;
  File f = store().open(pathOf(id), "r");
  if (!f || f.isDirectory() || f.size() > kMostBytes) return nullptr;
  const size_t n = f.size();
  char *b = (char *)heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  const bool ok = b && f.read((uint8_t *)b, n) == n;
  f.close();
  if (!ok) { heap_caps_free(b); return nullptr; }
  b[n] = 0;
  char *s = b;                             // past our three lines: the script starts with its PERIOD
  while (!strncmp(s, "-- @", 4)) { char *e = strchr(s, '\n'); if (!e) break; s = e + 1; }
  len = n - (size_t)(s - b);
  memmove(b, s, len + 1);
  return b;
}

bool albumDelete(const char *id) {
  return albumIdOk(id) && store().exists(pathOf(id)) && store().remove(pathOf(id));
}
#endif
