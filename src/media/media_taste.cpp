// What the owner listens to, and when: a journal the agent reads to guess what "put some music on" means now.
//
// It watches what really plays - the panel's own radio, and the player of the home that MEDIA follows - whoever started it:
// the knob, Alice, the agent, Music Assistant's own app. A minute of listening is a play; what was started from the panel
// and left within a minute is a skip. Kept by the part of the day and by weekday or weekend, with the words the agent was
// asked to search for. It stays on the panel: /media_taste.bin, nothing of it is sent anywhere.
#include "media.h"

#if defined(MEDIAPLAYER_ENABLED)

#include <Arduino.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <string.h>
#include <time.h>
#if defined(SOUND_ENABLED)
#include "../sound/sound.h"
#endif

namespace media {
namespace {
const int kEntries = 48, kAsks = 16;
const char *const kFile = "/media_taste.bin";
const uint32_t kMagic = 0x3130544D;      // "MT01"

struct Entry { char name[64], id[kFavIdLen], kind[10]; uint8_t slot; uint16_t plays, skips; uint32_t seconds, lastDay; };
struct Ask   { uint32_t at; char words[64]; };
struct Book  { uint32_t magic; Entry e[kEntries]; Ask a[kAsks]; };
struct What  { char name[64], id[kFavIdLen], kind[10]; };

Book    *B = nullptr;
bool     s_dirty = false;
uint32_t s_savedMs = 0, s_tickMs = 0;
What     s_now = {}, s_started = {};      // the session watched; what the panel itself started last
char     s_startedPlayer[kPlayerIdLen] = "";
bool     s_explicit = false, s_counted = false;
uint8_t  s_slot = 0, s_quiet = 0;
uint32_t s_sinceMs = 0, s_lastMs = 0;

const char *const kPart[4] = {"ночь", "утро", "день", "вечер"};

bool clockNow(struct tm *lt) {
  const time_t t = time(nullptr);
  if (t < 1700000000) return false;
  localtime_r(&t, lt);
  return true;
}
uint8_t slotOf(const struct tm &lt) {
  const int h = lt.tm_hour, part = h < 6 ? 0 : h < 11 ? 1 : h < 17 ? 2 : h < 23 ? 3 : 0;
  return (uint8_t)(part + ((lt.tm_wday == 0 || lt.tm_wday == 6) ? 4 : 0));
}
long score(const Entry &e) { return (long)(e.seconds / 60) + 10L * e.plays - 15L * e.skips; }

bool book() {
  if (B) return true;
  B = (Book *)heap_caps_calloc(1, sizeof(Book), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!B) return false;
  File f = LittleFS.open(kFile, "r");
  if (f && f.size() == sizeof(Book)) f.read((uint8_t *)B, sizeof(Book));
  if (f) f.close();
  if (B->magic != kMagic) { memset(B, 0, sizeof(Book)); B->magic = kMagic; }
  return true;
}
void save() {
  if (!B || !s_dirty) return;
  File f = LittleFS.open(kFile, "w");
  if (f) { f.write((const uint8_t *)B, sizeof(Book)); f.close(); s_dirty = false; }
  s_savedMs = millis();
}

bool sameThing(const Entry &e, const What &w) {
  if (strcmp(e.kind, w.kind) || strcmp(e.id, w.id)) return false;
  const bool byName = !w.id[0] || !strcmp(w.id, "station");      // a station of the panel and an artist are known by the name
  return !byName || !strcmp(e.name, w.name);
}

Entry *entry(const What &w, uint8_t slot, bool make) {
  Entry *worst = nullptr;
  for (Entry &e : B->e) {
    if (e.name[0] && e.slot == slot && sameThing(e, w)) return &e;
    if (!worst || (worst->name[0] && (!e.name[0] || score(e) < score(*worst)))) worst = &e;
  }
  if (!make) return nullptr;
  memset(worst, 0, sizeof(Entry));
  copyUtf8(worst->name, sizeof(worst->name), w.name);
  copyUtf8(worst->id, sizeof(worst->id), w.id);
  copyUtf8(worst->kind, sizeof(worst->kind), w.kind);
  worst->slot = slot;
  return worst;
}

// What plays now, whoever started it. False: nothing that can be named. fresh: the panel has just started something, and
// the player of the home may still show what was there before.
bool heard(What &w, bool fresh) {
  memset(&w, 0, sizeof(w));
#if defined(SOUND_ENABLED)
  SoundRadio r;
  soundRadio(&r);
  if (r.on && !r.paused && !r.wait) {
    copyUtf8(w.name, sizeof(w.name), r.name); strcpy(w.id, "station"); strcpy(w.kind, "station");
    return w.name[0] != 0;
  }
#endif
  const NowPlaying &n = homeNow();
  if (!n.have || n.st != ST_PLAYING || !bridgeReach() || n.kind == K_TTS) return false;
  if (s_started.name[0] && !strcmp(s_startedPlayer, n.player)) {
    // still what the panel started there, unless the player was plainly moved to another station since
    const bool moved = !fresh && strstr(n.cid, "://radio/") && !strcmp(s_started.kind, "radio") && strcmp(n.cid, s_started.id);
    if (!moved) { w = s_started; return true; }
    s_started.name[0] = 0;
  }
  if (strstr(n.cid, "://radio/")) {
    strcpy(w.kind, "radio"); copyUtf8(w.id, sizeof(w.id), n.cid);
    const Favs &f = homeFavs();
    for (uint8_t i = 0; i < f.n && !w.name[0]; i++) if (!strcmp(f.f[i].id, n.cid)) copyUtf8(w.name, sizeof(w.name), f.f[i].name);
    if (!w.name[0]) copyUtf8(w.name, sizeof(w.name), n.album[0] ? n.album : n.title);
    return w.name[0] != 0;
  }
  if (n.kind == K_RADIO || !n.artist[0]) return false;
  strcpy(w.kind, "artist"); copyUtf8(w.name, sizeof(w.name), n.artist);      // a track of somebody: the taste is the artist
  return true;
}

void endSession() {
  if (s_now.name[0] && !s_counted && s_explicit && s_slot != 255 && book()) {      // asked for, and left at once
    Entry *e = entry(s_now, s_slot, true);
    if (e->skips < 65535) e->skips++;
    s_dirty = true;
  }
  s_now.name[0] = 0; s_explicit = s_counted = false;
  if (s_dirty) save();
}
}  // namespace

void tasteStarted(const char *name, const char *id, const char *kind, const char *player) {
  endSession();
  copyUtf8(s_started.name, sizeof(s_started.name), name);
  copyUtf8(s_started.id, sizeof(s_started.id), id);
  copyUtf8(s_started.kind, sizeof(s_started.kind), kind);
  copyUtf8(s_startedPlayer, sizeof(s_startedPlayer), player);
  s_now = s_started; s_explicit = true; s_counted = false;
  s_sinceMs = s_lastMs = millis(); s_quiet = 0;
  struct tm lt;
  s_slot = clockNow(&lt) ? slotOf(lt) : 255;
}

void tasteAsked(const char *words) {
  struct tm lt;
  if (!*words || !clockNow(&lt) || !book()) return;
  memmove(&B->a[1], &B->a[0], sizeof(Ask) * (kAsks - 1));
  B->a[0].at = (uint32_t)time(nullptr);
  copyUtf8(B->a[0].words, sizeof(B->a[0].words), words);
  s_dirty = true;
}

void tasteTick() {
  const uint32_t ms = millis();
  if (ms - s_tickMs < 20000) return;
  s_tickMs = ms;
  struct tm lt;
  if (!ready() || !clockNow(&lt)) return;
  What w;
  // What was just started takes its time: a station connects, Home Assistant reports the new player and the new station some
  // seconds later. Until then what is heard is the thing before, and that is no skip (it was counted as one, one start in six).
  const bool fresh = s_explicit && !s_counted && ms - s_sinceMs < 45000;
  const bool on = heard(w, fresh);
  const bool same = on && s_now.name[0] && !strcmp(w.kind, s_now.kind) && !strcmp(w.id, s_now.id) && !strcmp(w.name, s_now.name);
  if (same) {
    s_quiet = 0;
    if (s_slot == 255) s_slot = slotOf(lt);
    if (!s_counted && ms - s_sinceMs >= 60000 && book()) {
      Entry *e = entry(s_now, s_slot, true);
      if (e->plays < 65535) e->plays++;
      e->seconds += (ms - s_sinceMs) / 1000;
      e->lastDay = (uint32_t)(time(nullptr) / 86400);
      s_counted = true; s_dirty = true;
    } else if (s_counted && book()) {
      Entry *e = entry(s_now, s_slot, false);
      if (e) { e->seconds += (ms - s_lastMs) / 1000; s_dirty = true; }
    }
    s_lastMs = ms;
  } else if (on && fresh) {                          // not there yet: wait
  } else if (on) {                                   // something else plays: a session of its own
    endSession();
    s_now = w; s_slot = slotOf(lt); s_sinceMs = s_lastMs = ms; s_quiet = 0;
  } else if (s_now.name[0] && ++s_quiet >= 3) {      // silent for a minute: over, and what the panel started there is over too
    endSession();
    s_started.name[0] = 0;
  }
  if (s_dirty && ms - s_savedMs > 900000) save();
}

static void line(String &said, const Entry &e, int n) {
  said += String(" ") + n + ". " + e.name + " [" + e.kind + "], " + e.plays + " раз, ";
  said += e.seconds >= 5400 ? String(e.seconds / 3600) + " ч" : String(e.seconds / 60) + " мин";
  if (e.skips) said += String(", пропущено ") + e.skips;
}

// The best of a slot, in order; other: every slot but that one.
static int best(uint8_t slot, bool other, const Entry *out[], int most) {
  int n = 0;
  bool used[kEntries] = {};
  while (n < most) {
    int pick = -1;
    for (int i = 0; i < kEntries; i++) {
      const Entry &e = B->e[i];
      if (!e.name[0] || used[i] || (other ? e.slot == slot : e.slot != slot) || !(e.plays || e.skips)) continue;      // the skipped ones too: the agent should know
      if (pick < 0 || score(e) > score(B->e[pick])) pick = i;
    }
    if (pick < 0) break;
    used[pick] = true; out[n++] = &B->e[pick];
  }
  return n;
}

bool tasteSummary(String &said) {
  struct tm lt;
  if (!clockNow(&lt) || !book()) { said = "часы не идут: журнал музыки недоступен"; return false; }
  static const char *const kDay[7] = {"воскресенье", "понедельник", "вторник", "среда", "четверг", "пятница", "суббота"};
  const uint8_t slot = slotOf(lt);
  char hm[8];
  snprintf(hm, sizeof(hm), "%02d:%02d", lt.tm_hour, lt.tm_min);
  said = String("Сейчас ") + kDay[lt.tm_wday] + ", " + hm + ", " + kPart[slot & 3] + ((slot & 4) ? " выходного" : " буднего дня") + ". В такое время хозяин слушал:";
  const Entry *e[6];
  int n = best(slot, false, e, 6);
  for (int i = 0; i < n; i++) { line(said, *e[i], i + 1); said += ";"; }
  if (!n) said += " записей пока нет.";
  n = best(slot, true, e, 5);
  if (n) {
    said += " В другое время:";
    for (int i = 0; i < n; i++) { line(said, *e[i], i + 1); said += String(" (") + kPart[e[i]->slot & 3] + ((e[i]->slot & 4) ? ", выходные);" : ", будни);"); }
  }
  if (B->a[0].at) {
    said += " Просили найти:";
    for (int i = 0; i < 6 && B->a[i].at; i++) {
      const time_t t = B->a[i].at;
      struct tm a;
      localtime_r(&t, &a);
      snprintf(hm, sizeof(hm), "%02d:%02d", a.tm_hour, a.tm_min);
      said += String(" «") + B->a[i].words + "» (" + kDay[a.tm_wday] + " " + hm + ");";
    }
  }
  return true;
}

void tasteClear() {
  if (!book()) return;
  memset(B, 0, sizeof(Book));
  B->magic = kMagic;
  s_dirty = true;
  save();
}

int tasteCount() {
  int n = 0;
  if (book()) for (const Entry &e : B->e) n += e.name[0] != 0;
  return n;
}

// What to put on now with no more said: the favourite of this part of the day that can be started as it is.
bool tastePick(char name[64], char id[kFavIdLen], char kind[10]) {
  struct tm lt;
  if (!clockNow(&lt) || !book()) return false;
  const uint8_t slot = slotOf(lt);
  const Entry *pick = nullptr;
  for (int pass = 0; pass < 2 && !pick; pass++)                    // this very slot, then the same hours of the other days
    for (const Entry &e : B->e) {
      if (!e.name[0] || !strcmp(e.kind, "artist") || score(e) < 10) continue;
      if (pass ? (e.slot & 3) != (slot & 3) : e.slot != slot) continue;
      if (!pick || score(e) > score(*pick)) pick = &e;
    }
  if (!pick) return false;
  copyUtf8(name, 64, pick->name); copyUtf8(id, kFavIdLen, pick->id); copyUtf8(kind, 10, pick->kind);
  return true;
}
}  // namespace media

#endif  // MEDIAPLAYER_ENABLED
