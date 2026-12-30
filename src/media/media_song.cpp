// The song on the MEDIA page. See media_song.h.
#include "media.h"

#if defined(MEDIAPLAYER_ENABLED)

#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <mutex>
#include <string.h>
#include <sys/time.h>
#include "media_song.h"

namespace media {
const char *const kLookNames[LOOK_COUNT] = {"player", "cover", "record", "tape", "words", "list"};

static const int kText = 9000, kLines = 400;
struct Song {
  uint16_t art[kArtW * kArtW];
  char     text[kText + 1];
  uint16_t at[kLines];
  int32_t  ms[kLines];
};
static Song    *s_song = nullptr;
static uint32_t s_id = 0, s_key = 0, s_keyMs = 0, s_startMs = 0, s_askMs = 0, s_shownMs = 0, s_lookMs = 0;
static uint8_t  s_asks = 0, s_look = 255, s_lookSaved = 255;
static uint16_t s_artGot = 0, s_textGot = 0;
static int      s_lines = 0;
static bool     s_art = false, s_rough = false, s_done = false;

static std::mutex s_songLock;      // what a Lua screen copies from its own task: the words and the cover

static uint32_t hash(uint32_t h, const char *s) { for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u; return (h ^ 31) * 16777619u; }

uint8_t look() {
  if (s_look == 255) {
    Preferences p;
    s_look = LOOK_COVER;
    if (p.begin("media", false)) { if (p.isKey("look")) s_look = p.getUChar("look", LOOK_COVER); p.end(); }
    if (s_look >= LOOK_COUNT) s_look = LOOK_COVER;
    s_lookSaved = s_look;
  }
  return s_look;
}
void setLook(uint8_t n) { look(); s_look = n % LOOK_COUNT; s_lookMs = millis() | 1; }
void songShown() { s_shownMs = millis() | 1; }
static volatile uint32_t s_wantMs = 0;
void songWanted() { s_wantMs = millis() | 1; }
long songWantedAgoMs() { const uint32_t w = s_wantMs; return w ? (long)(millis() - w) : -1; }        // a Lua screen reads the song: any task

const uint16_t *songArt() { return s_song && s_art ? s_song->art : nullptr; }
int songLines() { return s_lines; }
const char *songLine(int i) { return s_song && i >= 0 && i < s_lines ? s_song->text + s_song->at[i] : ""; }
int32_t songLineMs(int i) { return s_song && i >= 0 && i < s_lines ? s_song->ms[i] : 0; }
bool songRough() { return s_rough || (now().kind == K_RADIO); }
const char *songState() { return s_done ? (s_art || s_lines ? "got" : "none") : s_asks ? "asked" : "idle"; }

int32_t songMs() {
  const NowPlaying &n = now();
  if (n.kind == K_RADIO || !n.dur) return (int32_t)(millis() - s_startMs);
  int64_t ms = (int64_t)n.pos * 1000;
  if (n.st == ST_PLAYING && n.posAt) {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    // the anchor comes in whole seconds, cut: half of one is what is lost on the average
    const int64_t on = (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000 - (int64_t)n.posAt * 1000 - 500;
    if (tv.tv_sec > 1700000000 && on > 0) ms += on;
  }
  return (int32_t)(ms > (int64_t)n.dur * 1000 ? (int64_t)n.dur * 1000 : ms);
}

// s_id too: an answer about the song before, coming late, must not be taken for this one (it gave the next track the cover
// and the words of the last, for its whole length).
static void forget() { std::lock_guard<std::mutex> g(s_songLock); s_id = 0; s_art = false; s_lines = 0; s_artGot = s_textGot = 0; s_rough = s_done = false; s_asks = 0; }

void songTick() {
  const uint32_t t = millis();
  if (s_lookMs && t - s_lookMs > 3000) {
    s_lookMs = 0;
    Preferences p;
    if (s_look != s_lookSaved && p.begin("media", false)) { p.putUChar("look", s_look); p.end(); s_lookSaved = s_look; }
  }
  if (!ready()) return;
  const NowPlaying &n = now();
  const uint32_t key = n.have && n.title[0] ? hash(hash(hash(2166136261u, n.player), n.artist), n.title) : 0;
  if (key != s_key) {
    s_key = key; s_keyMs = t; s_startMs = t;
    forget();
  }
  // A radio that is not titled yet shows the station's name in the title's place: nothing to look for.
  if (!key || n.st == ST_OFF || n.st == ST_UNAVAILABLE || n.kind == K_TTS || (isLocal() && !n.artist[0])) return;
  const uint32_t want = s_wantMs;
  const bool page = look() != LOOK_PLAYER && s_shownMs && t - s_shownMs <= 1500, screen = want && t - want <= 1500;
  if ((!page && !screen) || t - s_keyMs < 700) return;
  if (s_done || s_asks >= 2 || (s_asks && t - s_askMs < 25000) || !bridgeReach()) return;
  if (!s_song) s_song = (Song *)heap_caps_calloc(1, sizeof(Song), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!s_song) return;
  s_id = key ^ (t | 1);
  s_artGot = s_textGot = 0;
  // the radio of the panel puts the station where the artist belongs
  if (sendAsk(s_id, isLocal() ? "" : n.artist, n.title, n.dur, n.kind == K_RADIO)) s_asks++;
  s_askMs = t;
}

static void takeWords(uint16_t total) {
  char *p = s_song->text, *end = p + total;
  *end = 0;
  s_lines = 0;
  while (p < end && s_lines < kLines) {
    char *tab = strchr(p, '\t'), *nl = strchr(p, '\n');
    if (!tab || !nl || tab > nl) break;
    *nl = 0;
    s_song->ms[s_lines] = (int32_t)atol(p) * 100;
    s_song->at[s_lines++] = (uint16_t)(tab + 1 - s_song->text);
    p = nl + 1;
  }
}

bool songLineCopy(int i, char *text, size_t cap, int32_t *ms) {
  std::lock_guard<std::mutex> g(s_songLock);
  if (!s_song || i < 0 || i >= s_lines) return false;
  strlcpy(text, s_song->text + s_song->at[i], cap);
  *ms = s_song->ms[i];
  return true;
}
bool songArtCopy(uint16_t *px) {
  std::lock_guard<std::mutex> g(s_songLock);
  if (!s_song || !s_art) return false;
  memcpy(px, s_song->art, sizeof(s_song->art));
  return true;
}

void songPart(const uint8_t *p, uint16_t n) {
  if (n < 12 || p[0] != 'M' || p[1] != '1' || !s_song) return;
  uint32_t id; uint16_t total, at;
  memcpy(&id, p + 4, 4); memcpy(&total, p + 8, 2); memcpy(&at, p + 10, 2);
  if (id != s_id || s_done || !s_asks) return;            // about a song that is over, or nothing was asked
  std::lock_guard<std::mutex> g(s_songLock);
  const uint16_t len = n - 12;
  if (p[2] == 'N') { s_done = true; return; }
  if ((uint32_t)at + len > total) return;
  if (p[2] == 'A') {
    if (total != sizeof(s_song->art) || at != s_artGot) return;       // the parts come in order over one connection
    memcpy((uint8_t *)s_song->art + at, p + 12, len);
    s_artGot += len;
    if (s_artGot == total) s_art = true;
  } else if (p[2] == 'L') {
    if (total > kText || at != s_textGot) return;
    if (!at) s_lines = 0;
    memcpy(s_song->text + at, p + 12, len);
    s_textGot += len;
    if (s_textGot == total) { s_rough = p[3] & 1; takeWords(total); }
  }
}
}  // namespace media

#endif  // MEDIAPLAYER_ENABLED
