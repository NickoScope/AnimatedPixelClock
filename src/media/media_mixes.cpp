// The playlists the agent made, kept: what each was called, the searches it came from and the first of its tracks.
//
// The agent reads them ("what did I make for the owner before") and plays one again by its number or its name. The tracks
// themselves, by their addresses in Music Assistant, are kept whole by the app in Home Assistant under the same id, so the
// same playlist plays again; here is what can be said and shown. Should the app have lost it, it makes the playlist anew
// from the searches kept here. /media_mixes.bin on the panel, the newest first; the ninth pushes the oldest out.
#include "media.h"

#if defined(MEDIAPLAYER_ENABLED)

#include <Arduino.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <string.h>
#include <time.h>

namespace media {
namespace {
const int kMixes = 8;
const char *const kFile = "/media_mixes.bin";
const uint32_t kMagic = 0x3130584D;      // "MX01"

struct Mix  { uint32_t id, at; char name[48], words[204]; uint16_t total; uint8_t n; char t[10][64]; };
struct Book { uint32_t magic; Mix m[kMixes]; };

Book *B = nullptr;

bool book() {
  if (B) return true;
  B = (Book *)heap_caps_calloc(1, sizeof(Book), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!B) return false;
  File f = LittleFS.open(kFile, "r");
  if (f && f.size() == sizeof(Book)) f.read((uint8_t *)B, sizeof(Book));
  if (f) f.close();
  if (B->magic != kMagic) { memset(B, 0, sizeof(Book)); B->magic = kMagic; }
  for (Mix &m : B->m) {                  // a file cut short or spoilt must not run past its fields
    m.name[sizeof(m.name) - 1] = m.words[sizeof(m.words) - 1] = 0;
    if (m.n > 10) m.n = 10;
    for (auto &t : m.t) t[sizeof(t) - 1] = 0;
  }
  return true;
}
void save() {
  File f = LittleFS.open(kFile, "w");
  if (f) { f.write((const uint8_t *)B, sizeof(Book)); f.close(); }
}
}  // namespace

void mixKeep(uint32_t id, const char *name, const char *words, const MixView &v) {
  if (!id || !v.n || !book()) return;
  int at = kMixes - 1;                   // its old place, or the oldest one
  for (int i = 0; i < kMixes; i++) if (B->m[i].id == id || (B->m[i].id && !strcmp(B->m[i].name, name))) { at = i; break; }   // made again under the same name: the new one takes its place
  memmove(&B->m[1], &B->m[0], sizeof(Mix) * at);      // in its place: a Mix is too large for the stack of the loop
  Mix &m = B->m[0];
  memset(&m, 0, sizeof(Mix));
  m.id = id;
  const time_t now = time(nullptr);
  m.at = now > 1700000000 ? (uint32_t)now : 0;
  copyUtf8(m.name, sizeof(m.name), name);
  copyUtf8(m.words, sizeof(m.words), words);
  m.total = v.total; m.n = v.n > 10 ? 10 : v.n;
  for (uint8_t i = 0; i < m.n; i++) copyUtf8(m.t[i], sizeof(m.t[0]), v.t[i]);
  save();
}

int mixCount() {
  int n = 0;
  if (book()) for (const Mix &m : B->m) n += m.id != 0;
  return n;
}

bool mixKept(int n, const char *part, uint32_t *id, char name[48], char words[204]) {
  if (!book()) return false;
  const Mix *hit = nullptr;
  if (n >= 1 && n <= kMixes && B->m[n - 1].id) hit = &B->m[n - 1];
  for (int i = 0; !hit && part && *part && i < kMixes; i++) {
    const Mix &m = B->m[i];
    if (!m.id) continue;
    if (strstr(m.name, part)) hit = &m;
    const size_t len = strlen(part);
    for (const char *p = m.name; !hit && *p; p++) if (!strncasecmp(p, part, len)) hit = &m;
  }
  if (!hit) return false;
  *id = hit->id;
  copyUtf8(name, 48, hit->name);
  copyUtf8(words, 204, hit->words);
  return true;
}

bool mixList(String &said) {
  if (!book() || !mixCount()) { said = "Сохранённых плейлистов пока нет: собери первый (what mix, name, query)"; return true; }
  said = "Плейлисты, собранные раньше (новые первыми):";
  for (int i = 0; i < kMixes; i++) {
    const Mix &m = B->m[i];
    if (!m.id) continue;
    said += String(" ") + (i + 1) + ". «" + m.name + "», " + m.total + " треков";
    if (m.at) {
      const time_t t = m.at;
      struct tm lt;
      localtime_r(&t, &lt);
      char when[24];
      snprintf(when, sizeof(when), ", %02d.%02d %02d:%02d", lt.tm_mday, lt.tm_mon + 1, lt.tm_hour, lt.tm_min);
      said += when;
    }
    said += String(", поиски: ") + m.words + "; начало:";
    for (uint8_t k = 0; k < m.n && k < 5; k++) said += String(k ? " | " : " ") + m.t[k];
    said += ".";
  }
  said += " Включить тот же снова: what mix, value номер (или name часть названия), без query. Забыть все: what mixes, name clear";
  return true;
}

void mixClear() {
  if (!book()) return;
  memset(B, 0, sizeof(Book));
  B->magic = kMagic;
  save();
}

void mixWeb(JsonArray out) {
  if (!book()) return;
  for (const Mix &m : B->m) {
    if (!m.id) continue;
    JsonObject x = out.add<JsonObject>();
    x["name"] = (const char *)m.name; x["n"] = m.total; x["at"] = m.at; x["q"] = (const char *)m.words;
    JsonArray t = x["first"].to<JsonArray>();
    for (uint8_t k = 0; k < m.n; k++) t.add((const char *)m.t[k]);
  }
}
}  // namespace media

#endif  // MEDIAPLAYER_ENABLED
