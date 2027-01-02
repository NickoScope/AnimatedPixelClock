// Media player: the 128 x 64 page and the knob inside it.
//
// Now playing (docs/17-media-player.md 6): the source tag, the player and the
// state icon with the clock; the artist; the title, scrolling when it is wider
// than the panel; the album dim; the progress, extrapolated from Home
// Assistant's anchor; the volume bar; a hint for the knob.
//
//   [MA] NickoScope32 Audio S3   > 21:39     [TUNE] RADIO FAVOURITES    3/16
//   Quinn XCII                                 80s80s Radio
//   Olive Tree                                > Classic Vinyl HD
//   Olive Tree                                  FUN Radio
//   0:56 ======------------------ 4:01          |   |   |   #   |   |
//   VOL ==========---------- 50                 ====================
//   CLICK: CONTROLS                            STARTS IN 0.8 S
//
// Other screens: OFFLINE (no broker, or the app's will says offline), WAITING
// (connected, nothing from Home Assistant yet), NO PLAYER (it follows none, or
// the one it follows is unavailable), and STALE - the last state, dimmed, the
// progress frozen, a red STALE tag and how long since the last update.
//
// The knob: a click brings a row of controls to the bottom of the page - PREV,
// PLAY or PAUSE, NEXT, the volume, SOURCES, VIZ, PIC, PLAYER, OUT. A turn walks it, a click does what
// is lit. The volume, SOURCES and PLAYER take the turn for themselves until the
// next click: the volume is MEDIA_VOL_STEP percent a detent, coalesced in
// media_ha.cpp; SOURCES is one list of the panel's own stations and of Music
// Assistant's radio favourites (those play on the player of the home), and
// the one under the pointer starts once the knob has rested MEDIA_TUNE_REST_MS;
// PLAYER walks the players of the home that answer now, Alice's speakers too,
// and the click takes the one shown. With no player to command, PLAYER is the
// first thing a click brings. VIZ goes to the visualizers, a turn there changes
// them and a click comes back, as from RADIO (main.cpp). PIC changes the look of
// the page: the plain player, the cover, a record and a microcassette that turn
// while it plays, with the cover for a sticker, the words in large letters, or the
// playlist the agent made last, as a column of its tracks (sound media, what mix);
// where the words are known they run beside the picture (media_song.h).
//
// Text: every string from Home Assistant is transliterated before it is drawn
// (media_model.h), because the fonts are ASCII. tools/media/render.py reads
// every number, colour and word below, so change them only here.

#include "media.h"

#if defined(MEDIAPLAYER_ENABLED)

#include <Arduino.h>
#include <string.h>
#include <time.h>

#include "../display/display.h"
#include "../fonts/picopixel_fb.h"
#include "../mqtt/mqtt_bus.h"
#include "../panel/panel.h"
#include "../fonts/sys_text.h"
#include <math.h>
#include "media_song.h"

using namespace media;

// ── layout ──────────────────────────────────────────────────────────────────
// Two faces, as on the rail board: Picopixel (5 px capitals, drawn from its
// baseline MP_ASCENT below the top of a capital) and the built-in 5x7 font for
// the title and the big words (positioned from the top, 6 px a character).
static const int16_t MP_ASCENT      = 4;
static const int16_t MP_BIG_ADV     = 6;
static const int16_t MP_X_LEFT      = 2;
static const int16_t MP_X_RIGHT     = 126;   // exclusive
static const int16_t MP_X_RIGHT_IN  = 122;   // exclusive, while the "entered" mark sits in the corner
static const int16_t MP_GAP         = 3;
static const int16_t MP_Y_HEAD      = 1;     // tag box on rows 0-6
static const int16_t MP_Y_ARTIST    = 10;
static const int16_t MP_Y_TITLE     = 17;    // big: rows 17-24
static const int16_t MP_Y_ALBUM     = 27;
static const int16_t MP_Y_PROGRESS  = 37;    // bar on rows 38-40
static const int16_t MP_Y_VOLUME    = 46;    // bar on rows 47-49
static const int16_t MP_Y_HINT      = 57;
static const int16_t MP_Y_BAR       = 55;    // the row of controls: rows 55-63
static const int16_t MP_X_VOL_BAR   = 18;
static const int16_t MP_VOL_BAR_W   = 60;
static const int16_t MP_ICON_W      = 5;
static const int16_t MP_Y_BIG       = 20;    // screens
static const int16_t MP_Y_LINE1     = 32;
static const int16_t MP_Y_LINE2     = 40;
static const int16_t MP_X_TUNE_NAME = 10;    // tune view
static const int16_t MP_Y_TUNE_PREV = 11;
static const int16_t MP_Y_TUNE_CUR  = 19;
static const int16_t MP_Y_TUNE_NEXT = 30;
static const int16_t MP_Y_DIAL      = 41;    // ticks on rows 41-43, the pointer on 39-45
static const int16_t MP_Y_WAIT      = 49;
static const int16_t MP_X_DIAL0     = 4;
static const int16_t MP_X_DIAL1     = 123;
// The volume band, rows 16-43: from under the artist, so no row of the title
// (17-24) is left showing above it - the first preview had two.
static const int16_t MP_Y_OV0       = 16;
static const int16_t MP_Y_OV1       = 43;
static const int16_t MP_X_OV0       = 6;
static const int16_t MP_X_OV1       = 122;
static const int16_t MP_Y_OV_BAR    = 31;
static const int16_t MP_SCROLL_HOLD_MS = 1500;
static const int16_t MP_SCROLL_END_MS  = 1000;
static const int16_t MP_SCROLL_PX_S    = 24;
static const int16_t MP_NEW_TRACK_MS   = 3000;   // the title in amber after a change of track
static const int16_t MP_SENT_SHOW_MS   = 3000;
static const int16_t MP_TRACK_STEP_MS  = 350;    // next / previous: one command this often
static const int16_t MP_STALE_LEVEL    = 45;     // percent: the stale screen is the old one, dimmed

// ── colour ──────────────────────────────────────────────────────────────────
static const uint8_t MP_COL_WHITE[3]  = {255, 255, 255};
static const uint8_t MP_COL_ARTIST[3] = {120, 200, 255};
static const uint8_t MP_COL_DIM[3]    = {110, 116, 122};
static const uint8_t MP_COL_AMBER[3]  = {255, 150,   0};
static const uint8_t MP_COL_GREEN[3]  = { 48, 232,  64};
static const uint8_t MP_COL_RED[3]    = {255,  36,  24};
static const uint8_t MP_COL_MUSIC[3]  = {  0, 190, 220};
static const uint8_t MP_COL_RADIO[3]  = {255,  96,   0};
static const uint8_t MP_COL_TTS[3]    = {200,  60, 200};
static const uint8_t MP_COL_TRACK[3]  = { 40,  44,  48};   // the empty part of a bar

// ── words ───────────────────────────────────────────────────────────────────
static const char *const MP_W_OFFLINE  = "OFFLINE";
static const char *const MP_W_WAITING  = "WAITING";
static const char *const MP_W_NOPLAYER = "NO PLAYER";
static const char *const MP_W_NOMEM    = "NO MEMORY";
static const char *const MP_W_STALE    = "STALE";
static const char *const MP_W_LIVE     = "LIVE";
static const char *const MP_W_TUNE     = "TUNE";
static const char *const MP_W_MEDIA    = "MEDIA";
static const char *const MP_W_SOURCES  = "SOURCES";
static const char *const MP_W_MINE     = "MY RADIO";
static const char *const MP_W_MA       = "MUSIC ASSISTANT";
static const char *const MP_W_FAVS     = "RADIO FAVOURITES";
static const char *const MP_W_PLAYER   = "PLAYER";
static const char *const MP_W_PLAYERS  = "PLAYERS AT HOME";
static const char *const MP_W_NONE_ON  = "NONE ANSWERS";
static const char *const MP_B_PIC      = "PIC";      // the words in the row of controls
static const char *const MP_B_SRC      = "SOURCES";
static const char *const MP_B_VIZ      = "VIZ";
static const char *const MP_B_PLAYER   = "PLAYER";
static const char *const MP_W_VOLUME   = "VOLUME";
static const char *const MP_W_VOL      = "VOL";
static const char *const MP_W_MUTED    = "MUTED";
static const char *const MP_W_IDLE     = "Nothing playing";
static const char *const MP_W_OFF      = "Player is off";
static const char *const MP_H_BROWSE   = "CLICK: CONTROLS";
static const char *const MP_H_TUNE     = "TURN: STATION  CLICK: DONE";
static const char *const MP_H_PLAYER   = "TURN: PLAYER  CLICK: TAKE";
static const char *const MP_H_VOLUME   = "TURN: VOLUME  CLICK: DONE";
static const char *const MP_H_STARTS   = "STARTS IN";
static const char *const MP_H_SENT     = "SENT";
static const char *const MP_H_NOTSENT  = "NOT SENT";
static const char *const MP_H_NEXT     = "NEXT >>";
static const char *const MP_H_PREV     = "<< PREV";
static const char *const MP_H_NOUPDATE = "NO UPDATE FOR";
static const char *const MP_L_BROKER   = "MQTT BROKER";
static const char *const MP_L_APP      = "HOME ASSISTANT APP";
static const char *const MP_L_APP_OFF  = "SAYS IT IS OFFLINE";
static const char *const MP_L_FOR_HA   = "FOR HOME ASSISTANT";
static const char *const MP_L_NONE     = "HOME ASSISTANT FOLLOWS NONE";
static const char *const MP_L_CHOOSE   = "CLICK: PLAYER, RADIO";
static const char *const MP_L_UNAVAIL  = "UNAVAILABLE";
static const char *const MP_L_DEV      = "DEV";
static const char *const MP_T_PAGES    = "TURN: PAGES";

// ── the knob ────────────────────────────────────────────────────────────────
enum Mode : uint8_t { MODE_NONE = 0, MODE_BAR, MODE_TUNE, MODE_VOLUME, MODE_PLAYER };
enum Control : uint8_t { C_PREV = 0, C_PLAY, C_NEXT, C_VOL, C_SRC, C_VIZ, C_PIC, C_PLAYER, C_OUT, C_COUNT };
static uint8_t  s_bar         = C_PLAY;       // the control that is lit
static uint8_t  s_mode        = MODE_NONE;
static int16_t  s_tuneIdx     = 0;
static char     s_tuneId[kFavIdLen]   = "";   // the favourite under the pointer, by id: the list may change
static char     s_playedId[kFavIdLen] = "";   // the last one sent
static uint32_t s_tuneMovedMs = 0;            // 0 = nothing waiting to start
static uint32_t s_tuneSentMs  = 0;
static bool     s_tuneOk      = false;
static int8_t   s_trackSteps  = 0;            // next (+) / previous (-) still to send
static int8_t   s_trackDir    = 0;
static uint32_t s_trackSentMs = 0;
static uint32_t s_trackShownMs = 0;
static uint32_t s_overlayMs   = 0;
static char     s_pickId[kPlayerIdLen] = "";   // the player under the pointer, by id: the list may change
static bool     s_moving      = false;        // the last frame had something in motion

static int16_t findSrc(const char *id) {
  const Sources &f = sources();
  for (uint8_t i = 0; i < f.n; i++)
    if (!strcmp(f.s[i].id, id)) return i;
  return -1;
}

static void syncTuneIndex() {
  const Sources &f = sources();
  if (!f.n) { s_tuneIdx = 0; return; }
  int16_t i = s_tuneId[0] ? findSrc(s_tuneId) : -1;
  if (i < 0) {
    i = s_tuneIdx < f.n ? s_tuneIdx : 0;
    copyUtf8(s_tuneId, sizeof(s_tuneId), f.s[i].id);
  }
  s_tuneIdx = i;
}

static void commitTune() {
  if (!s_tuneMovedMs) return;
  s_tuneMovedMs = 0;
  if (!ready()) return;
  const int16_t i = findSrc(s_tuneId);
  if (i < 0) return;                 // gone from the list meanwhile
  s_tuneOk = sendSource(s_tuneId);
  s_tuneSentMs = millis() | 1;
  if (s_tuneOk) copyUtf8(s_playedId, sizeof(s_playedId), s_tuneId);
}

// The players a turn can reach: those that answer, and the one followed now.
static uint8_t pickList(uint8_t out[kMaxPlayers]) {
  const Players &l = players();
  uint8_t n = 0;
  for (uint8_t i = 0; i < l.n; i++)
    if (l.p[i].st != ST_UNAVAILABLE && !localId(l.p[i].id)) out[n++] = i;      // the radio has a button of its own
  return n;
}

static int16_t pickIndex(const uint8_t *list, uint8_t n) {
  const Players &l = players();
  for (uint8_t i = 0; i < n; i++)
    if (!strcmp(l.p[list[i]].id, s_pickId)) return i;
  return 0;
}

static void enterPicker() {
  s_mode = MODE_PLAYER;
  copyUtf8(s_pickId, sizeof(s_pickId), isLocal() ? ownPlayer() : media::now().player);      // from the radio: the panel itself first, not whoever heads the list
}

#if defined(HOME_ENABLED) && defined(AGENT_ENABLED)
static const bool kViz = true;       // the page of the visualizers and the way back from it are there (main.cpp)
#else
static const bool kViz = false;
#endif
static bool s_wantViz = false;
bool mediaWantsViz() { const bool w = s_wantViz; s_wantViz = false; return w; }
static bool shown(uint8_t c) { return c == C_SRC ? sources().n > 0 : c == C_VIZ ? kViz : true; }
static bool noPlayer() { return !media::now().player[0] || media::now().st == ST_UNAVAILABLE; }

bool mediaKnobClick(bool entered) {
  if (!ready()) { s_mode = MODE_NONE; return false; }
  if (!entered || s_mode == MODE_NONE) {
    s_bar = !noPlayer() ? C_PLAY : bridgeOnline() ? C_PLAYER : sources().n ? C_SRC : C_PLAYER;
    s_mode = MODE_BAR;
    return true;
  }
  switch (s_mode) {
  case MODE_TUNE:
    commitTune();                    // a click is a decision: no waiting for the rest
    s_mode = MODE_BAR;
    return true;
  case MODE_VOLUME:
    s_mode = MODE_BAR;
    s_overlayMs = 0;
    return true;
  case MODE_PLAYER: {
    uint8_t list[kMaxPlayers];
    const uint8_t n = pickList(list);
    if (!n) { s_mode = MODE_NONE; return false; }
    setSelected(players().p[list[pickIndex(list, n)]].id);
    s_bar = C_PLAY;
    s_mode = MODE_BAR;
    return true;
  }
  default: break;
  }
  if (noPlayer() && s_bar <= C_VOL) return true;       // nobody to tell
  switch (s_bar) {
  case C_PREV:   if (s_trackSteps > -5) s_trackSteps--; return true;
  case C_NEXT:   if (s_trackSteps < 5) s_trackSteps++; return true;
  case C_PLAY:   sendSimple("toggle"); return true;
  case C_VOL:    s_mode = MODE_VOLUME; s_overlayMs = millis() | 1; return true;
  case C_SRC:                                        // every station there is, from the one that plays
    if (!sources().n) return true;
    if (isLocal()) {
      copyUtf8(s_tuneId, sizeof(s_tuneId), localStation());
      copyUtf8(s_playedId, sizeof(s_playedId), media::now().st == ST_PLAYING ? localStation() : "");
    }
    s_tuneMovedMs = 0; s_tuneSentMs = 0;
    s_mode = MODE_TUNE;
    syncTuneIndex();
    return true;
  case C_VIZ:    s_wantViz = true; s_mode = MODE_NONE; return false;
  case C_PIC:    setLook(look() + 1); return true;
  case C_PLAYER: enterPicker(); return true;
  default:       s_mode = MODE_NONE; s_overlayMs = 0; return false;
  }
}

const char *mediaKnobHint() { return MP_T_PAGES; }

void mediaKnob(int8_t d) {
  if (!ready() || !d) return;
  const uint32_t ms = millis();
  switch (s_mode) {
  case MODE_VOLUME:
    nudgeVolume(d * MEDIA_VOL_STEP);
    s_overlayMs = ms | 1;
    return;
  case MODE_PLAYER: {
    uint8_t list[kMaxPlayers];
    const uint8_t n = pickList(list);
    if (!n) return;
    const int16_t i = (int16_t)((pickIndex(list, n) + (d > 0 ? 1 : n - 1)) % n);
    copyUtf8(s_pickId, sizeof(s_pickId), players().p[list[i]].id);
    return;
  }
  case MODE_TUNE: {
    const Sources &f = sources();
    if (!f.n) { s_mode = MODE_BAR; return; }
    syncTuneIndex();
    s_tuneIdx = (int16_t)((s_tuneIdx + (d > 0 ? 1 : f.n - 1)) % f.n);
    copyUtf8(s_tuneId, sizeof(s_tuneId), f.s[s_tuneIdx].id);
    s_tuneMovedMs = ms | 1;
    return;
  }
  default:
    s_mode = MODE_BAR;
    do s_bar = (uint8_t)((s_bar + (d > 0 ? 1 : C_COUNT - 1)) % C_COUNT);
    while (!shown(s_bar));
    return;
  }
}

void media::pageTick() {
  const uint32_t ms = millis();
  // Left by a click, the 30 s timeout, the carousel or the portal: the mode
  // goes with it, and a station still waiting to start starts now.
  const bool here = panelEnteredPage() && panelPageKey(panelCurrentPage()) == PANEL_KEY_MEDIA;
  if (s_mode != MODE_NONE && !here) {
    if (s_mode == MODE_TUNE) commitTune();
    s_mode = MODE_NONE;
    s_overlayMs = 0;
  }
  if (s_tuneMovedMs && ms - s_tuneMovedMs >= (uint32_t)MEDIA_TUNE_REST_MS) commitTune();
  if (s_trackSteps && (!s_trackSentMs || ms - s_trackSentMs >= (uint32_t)MP_TRACK_STEP_MS)) {
    const bool fwd = s_trackSteps > 0;
    sendSimple(fwd ? "next" : "prev");
    s_trackDir = fwd ? 1 : -1;
    s_trackSteps = (int8_t)(s_trackSteps + (fwd ? -1 : 1));
    s_trackSentMs = s_trackShownMs = ms | 1;
  }
}

static bool overlayOn(uint32_t ms) { return s_overlayMs && ms - s_overlayMs < (uint32_t)MEDIA_OVERLAY_MS; }

uint8_t mediaRefreshHz() {
  if (s_mode != MODE_NONE || s_moving || s_tuneMovedMs || s_trackSteps || overlayOn(millis())) return 20;
  return 5;   // the clock and the progress: whole seconds
}

// ── drawing ─────────────────────────────────────────────────────────────────
static uint8_t s_level = 100;

static uint16_t col(const uint8_t c[3]) {
  return display.color565((uint8_t)(c[0] * s_level / 100), (uint8_t)(c[1] * s_level / 100),
                          (uint8_t)(c[2] * s_level / 100));
}

static int16_t textW(const char *s) {
  if (!s || !*s) return 0;
  int16_t bx, by;
  uint16_t bw, bh;
  display.getTextBounds(s, 0, 0, &bx, &by, &bw, &bh);
  return (int16_t)bw;
}

static int16_t bigW(const char *s) {
  const int n = sysTextLetters(s);            // letters, not bytes
  return n ? (int16_t)(n * MP_BIG_ADV - 1) : 0;
}

static void put(int16_t x, int16_t top, const char *s, uint16_t c) {
  display.setTextColor(c);
  display.setCursor(x, top + MP_ASCENT);
  display.print(s);
}

static void putRight(int16_t right, int16_t top, const char *s, uint16_t c) { put(right - textW(s), top, s, c); }
static void putCentre(int16_t top, const char *s, uint16_t c) { put((128 - textW(s)) / 2, top, s, c); }

static void putBig(int16_t x, int16_t top, const char *s, uint16_t c) {
  display.setFont(NULL);
  display.setTextColor(c);
  display.setCursor(x, top);
  display.print(s);
  display.setFont(&PicopixelFB);
}

// Both fonts have Latin and Cyrillic; what they have not (curly quotes, a long dash, other scripts) is put in ASCII.
static void words(const char *in, char *out, size_t cap) {
  size_t n = 0;
  for (const unsigned char *p = (const unsigned char *)in; *p;) {
    const unsigned char *from = p;
    const uint32_t cp = utf8Next(&p);
    char one[8], ascii[12];
    const size_t len = p - from < 7 ? p - from : 7;
    memcpy(one, from, len); one[len] = 0;
    const char *put = one;
    if (cp >= 0x7F && sysClassicGlyph(cp) == kClassicMissing) { translit(one, ascii, sizeof(ascii)); put = ascii; }
    const size_t k = strlen(put);
    if (n + k >= cap) break;
    memcpy(out + n, put, k); n += k;
  }
  out[n] = 0;
}

// Cut at the right until it fits: a name cut short still reads, a title scrolls.
static void fitCut(char *s, int16_t room) {
  size_t n = strlen(s);
  while (n && textW(s) > room) n = utf8DropLast(s, n);   // a letter at a time, never half of one
  while (n && s[n - 1] == ' ') s[--n] = '\0';
}

static uint32_t textKey(const char *s) {
  uint32_t h = 2166136261u;
  for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
  return h;
}

// Hold at the start, glide to the end, hold, jump back. Restarts whenever the
// text changes - which is how a new track starts its title from the left.
static uint32_t s_scrollKey = 0;
static uint32_t s_scrollAt  = 0;

static int16_t marquee(const char *text, int16_t w, int16_t room, uint32_t ms) {
  if (w <= room) return 0;
  const uint32_t key = textKey(text);
  if (key != s_scrollKey) { s_scrollKey = key; s_scrollAt = ms; }
  s_moving = true;
  const uint32_t travel = (uint32_t)(w - room);
  const uint32_t moveMs = travel * 1000UL / MP_SCROLL_PX_S;
  const uint32_t cycle  = MP_SCROLL_HOLD_MS + moveMs + MP_SCROLL_END_MS;
  const uint32_t t      = (ms - s_scrollAt) % cycle;
  if (t < (uint32_t)MP_SCROLL_HOLD_MS) return 0;
  if (t < MP_SCROLL_HOLD_MS + moveMs) return (int16_t)((t - MP_SCROLL_HOLD_MS) * MP_SCROLL_PX_S / 1000UL);
  return (int16_t)travel;
}

// A line in the big font from `left` to MP_X_RIGHT; the margins are cleared
// again after a scrolled line, so it never runs into the panel's edge columns.
static void drawBigLine(int16_t top, int16_t left, const char *text, uint16_t c, uint32_t ms) {
  const int16_t off = marquee(text, bigW(text), MP_X_RIGHT - left, ms);
  putBig(left - off, top, text, c);
  if (off) {
    display.fillRect(0, top, left, 8, 0);
    display.fillRect(MP_X_RIGHT, top, 128 - MP_X_RIGHT, 8, 0);
  }
}

// A filled tag with black text; returns the first column after it.
static int16_t drawTag(int16_t x, const char *text, uint16_t bg) {
  const int16_t w = textW(text) + 4;
  display.fillRect(x, MP_Y_HEAD - 1, w, 7, bg);
  put(x + 2, MP_Y_HEAD, text, 0);
  return x + w;
}

static void drawStateIcon(int16_t x, int16_t top, uint8_t st) {
  switch (st) {
  case ST_PLAYING: {
    const uint16_t c = col(MP_COL_GREEN);
    for (int16_t i = 0; i < 3; i++) display.drawFastVLine(x + 1 + i, top + i, 5 - 2 * i, c);
    break;
  }
  case ST_PAUSED: {
    const uint16_t c = col(MP_COL_AMBER);
    display.fillRect(x, top, 2, 5, c);
    display.fillRect(x + 3, top, 2, 5, c);
    break;
  }
  case ST_IDLE: display.drawRect(x, top, 5, 5, col(MP_COL_DIM)); break;
  case ST_OFF:  display.drawCircle(x + 2, top + 2, 2, col(MP_COL_DIM)); break;
  default: {
    const uint16_t c = col(MP_COL_RED);
    display.drawLine(x, top, x + 4, top + 4, c);
    display.drawLine(x, top + 4, x + 4, top, c);
    break;
  }
  }
}

// The right end of the header: the clock and the state icon, or STALE.
// Returns its left edge. st >= ST_COUNT draws the clock alone.
static int16_t drawHeadRight(time_t t, bool synced, uint8_t st, bool isStale) {
  const int16_t right = panelEnteredPage() ? MP_X_RIGHT_IN : MP_X_RIGHT;
  if (isStale) {
    const int16_t w = textW(MP_W_STALE) + 4;
    drawTag(right - w, MP_W_STALE, display.color565(MP_COL_RED[0], MP_COL_RED[1], MP_COL_RED[2]));   // full level
    return right - w;
  }
  char clk[6] = "--:--";
  if (synced) {
    struct tm lt;
    localtime_r(&t, &lt);
    snprintf(clk, sizeof(clk), "%02d:%02d", lt.tm_hour, lt.tm_min);
  }
  const int16_t cx = right - textW(clk);
  put(cx, MP_Y_HEAD, clk, col(MP_COL_DIM));
  if (st >= ST_COUNT) return cx;
  const int16_t ix = cx - MP_GAP - MP_ICON_W;
  drawStateIcon(ix, MP_Y_HEAD, st);
  return ix;
}

static void drawProgress(const NowPlaying &n, time_t t, bool synced, bool isStale) {
  const int16_t top = MP_Y_PROGRESS;
  if (n.kind == K_RADIO || !n.dur) {
    if (n.st != ST_PLAYING || (isLocal() && n.album[0])) return;   // CONNECTING, NO ANSWER: not live yet; a stream that is not playing has nothing to count
    const uint16_t red = col(MP_COL_RED);
    display.fillRect(MP_X_LEFT, top + 1, 3, 3, red);
    put(MP_X_LEFT + 5, top, MP_W_LIVE, red);
    return;
  }
  const uint32_t pos = (synced && !isStale) ? positionAt(n, (int64_t)t) : n.pos;
  char el[12], tot[12];
  formatClock(el, sizeof(el), pos);
  formatClock(tot, sizeof(tot), n.dur);
  put(MP_X_LEFT, top, el, col(MP_COL_DIM));
  putRight(MP_X_RIGHT, top, tot, col(MP_COL_DIM));
  const int16_t x0 = MP_X_LEFT + textW(el) + MP_GAP;
  const int16_t x1 = MP_X_RIGHT - textW(tot) - MP_GAP;
  if (x1 <= x0) return;
  display.fillRect(x0, top + 1, x1 - x0, 3, col(MP_COL_TRACK));
  const int16_t done = (int16_t)((uint64_t)(x1 - x0) * pos / n.dur);
  if (done > 0) display.fillRect(x0, top + 1, done, 3, col(n.st == ST_PLAYING ? MP_COL_GREEN : MP_COL_AMBER));
}

static void drawVolumeRow(const NowPlaying &n) {
  const int16_t top = MP_Y_VOLUME;
  const bool active = s_mode == MODE_VOLUME;
  put(MP_X_LEFT, top, MP_W_VOL, col(active ? MP_COL_AMBER : MP_COL_DIM));
  const int v = volumeShown();
  display.fillRect(MP_X_VOL_BAR, top + 1, MP_VOL_BAR_W, 3, col(MP_COL_TRACK));
  if (v > 0)
    display.fillRect(MP_X_VOL_BAR, top + 1, (int16_t)(MP_VOL_BAR_W * v / 100), 3,
                     col(n.muted ? MP_COL_DIM : (active ? MP_COL_AMBER : MP_COL_ARTIST)));
  char val[8];
  if (n.muted)    snprintf(val, sizeof(val), "%s", MP_W_MUTED);
  else if (v < 0) snprintf(val, sizeof(val), "--");
  else            snprintf(val, sizeof(val), "%d", v);
  const int16_t tx = MP_X_VOL_BAR + MP_VOL_BAR_W + MP_GAP;
  put(tx, top, val, col(n.muted ? MP_COL_RED : (active ? MP_COL_AMBER : MP_COL_DIM)));
  // The last command's failure, when there is room for it.
  if (n.err[0] && MP_X_RIGHT - textW(n.err) >= tx + textW(val) + MP_GAP) putRight(MP_X_RIGHT, top, n.err, col(MP_COL_RED));
}

// The row of controls on the bottom rows: the lit one is a filled box.
static void drawBar() {
  static const int16_t kX[C_COUNT] = {0, 9, 18, 27, 36, 66, 79, 92, 119};
  static const int16_t kW[C_COUNT] = {9, 9, 9, 9, 30, 13, 13, 27, 9};
  const bool playing = media::now().st == ST_PLAYING;
  display.fillRect(0, MP_Y_BAR, 128, 64 - MP_Y_BAR, 0);
  for (uint8_t i = 0; i < C_COUNT; i++) {
    if (!shown(i)) continue;
    const bool lit = i == s_bar;
    const uint16_t c = lit ? 0 : col(i == C_PLAY ? MP_COL_WHITE : i == C_SRC && isLocal() ? MP_COL_RADIO : MP_COL_DIM);
    if (lit) display.fillRect(kX[i], MP_Y_BAR, kW[i], 9, col(MP_COL_AMBER));
    const int16_t x = kX[i] + 2, y = MP_Y_BAR + 2;
    switch (i) {
    case C_PREV: display.drawFastVLine(x, y, 5, c); display.fillTriangle(x + 4, y, x + 4, y + 4, x + 2, y + 2, c); break;
    case C_NEXT: display.drawFastVLine(x + 4, y, 5, c); display.fillTriangle(x, y, x, y + 4, x + 2, y + 2, c); break;
    case C_OUT:                                    // a cross
      display.drawLine(x, y, x + 4, y + 4, c); display.drawLine(x, y + 4, x + 4, y, c);
      break;
    case C_VOL:                                    // a loudspeaker
      display.fillRect(x, y + 1, 2, 3, c); display.drawFastVLine(x + 2, y, 5, c);
      display.drawPixel(x + 4, y + 1, c); display.drawPixel(x + 5, y + 2, c); display.drawPixel(x + 4, y + 3, c);
      break;
    case C_PLAY:
      if (playing) { display.fillRect(x, y, 2, 5, c); display.fillRect(x + 3, y, 2, 5, c); }
      else         display.fillTriangle(x + 1, y, x + 1, y + 4, x + 3, y + 2, c);
      break;
    default: {
      const char *w = i == C_PIC ? MP_B_PIC : i == C_SRC ? MP_B_SRC : i == C_VIZ ? MP_B_VIZ : MP_B_PLAYER;
      put(kX[i] + (kW[i] - textW(w)) / 2, y, w, c);
    }
    }
  }
}

static void drawHint(uint32_t ms, bool isStale) {
  const int16_t top = MP_Y_HINT;
  if (isStale) {
    char t[32];
    const long a = ageS();
    if (a < 0)         snprintf(t, sizeof(t), "%s A WHILE", MP_H_NOUPDATE);
    else if (a < 120)  snprintf(t, sizeof(t), "%s %ld S", MP_H_NOUPDATE, a);
    else if (a < 7200) snprintf(t, sizeof(t), "%s %ld MIN", MP_H_NOUPDATE, a / 60);
    else               snprintf(t, sizeof(t), "%s %ld H", MP_H_NOUPDATE, a / 3600);
    put(MP_X_LEFT, top, t, display.color565(MP_COL_RED[0], MP_COL_RED[1], MP_COL_RED[2]));   // full level
    return;
  }
  if (s_mode != MODE_BAR && (s_trackSteps || (s_trackShownMs && ms - s_trackShownMs < 1200))) {
    put(MP_X_LEFT, top, s_trackDir > 0 ? MP_H_NEXT : MP_H_PREV, col(MP_COL_AMBER));
    return;
  }
  if (s_mode == MODE_BAR) { drawBar(); return; }
  const char *h = s_mode == MODE_VOLUME ? MP_H_VOLUME : MP_H_BROWSE;
  put(MP_X_LEFT, top, h, col(s_mode != MODE_NONE ? MP_COL_AMBER : MP_COL_DIM));
}

static void drawNowPlaying(time_t t, bool synced, uint32_t ms) {
  const NowPlaying &n = media::now();
  const bool isStale = media::stale();
  s_level = isStale ? MP_STALE_LEVEL : 100;
  char buf[kTitleLen];

  const uint8_t *tag = n.kind == K_RADIO ? MP_COL_RADIO : (n.kind == K_TTS ? MP_COL_TTS : MP_COL_MUSIC);
  const int16_t x = drawTag(0, n.src, col(tag)) + MP_GAP;
  const int16_t right = drawHeadRight(t, synced, n.st, isStale) - MP_GAP;
  words(n.name, buf, sizeof(buf));
  fitCut(buf, right - x);
  put(x, MP_Y_HEAD, buf, col(MP_COL_DIM));

  words(n.artist, buf, sizeof(buf));
  fitCut(buf, MP_X_RIGHT - MP_X_LEFT);
  put(MP_X_LEFT, MP_Y_ARTIST, buf, col(MP_COL_ARTIST));

  words(n.title, buf, sizeof(buf));
  if (buf[0]) {
    const bool fresh = newTrackMs() && ms - newTrackMs() < (uint32_t)MP_NEW_TRACK_MS;
    drawBigLine(MP_Y_TITLE, MP_X_LEFT, buf, col(fresh ? MP_COL_AMBER : MP_COL_WHITE), ms);
  } else {
    putBig(MP_X_LEFT, MP_Y_TITLE, n.st == ST_OFF ? MP_W_OFF : MP_W_IDLE, col(MP_COL_DIM));
  }

  words(n.album, buf, sizeof(buf));
  fitCut(buf, MP_X_RIGHT - MP_X_LEFT);
  put(MP_X_LEFT, MP_Y_ALBUM, buf, col(MP_COL_DIM));

  drawProgress(n, t, synced, isStale);
  drawVolumeRow(n);
  drawHint(ms, isStale);
}

// ── the looks with a picture ─────────────────────────────────────────────────
static const int16_t MP_Y_PIC  = 8;      // 46 x 46 from the left edge: rows 8-53
static const int16_t MP_X_SIDE = 50;     // what stands beside it
static const float   MP_TURN   = 3.49f;  // radians a second: 33 1/3 turns a minute
static float s_angle = 0;

static uint16_t rgb(int r, int g, int b) { return display.color565(r * s_level / 100, g * s_level / 100, b * s_level / 100); }
static uint16_t artAt(const uint16_t *art, int x, int y) {
  x = x < 0 ? 0 : x >= kArtW ? kArtW - 1 : x; y = y < 0 ? 0 : y >= kArtW ? kArtW - 1 : y;
  const uint16_t c = art[y * kArtW + x];
  return s_level >= 100 ? c : rgb((c >> 11) << 3, (c >> 5 & 63) << 2, (c & 31) << 3);
}

static void drawRecord(const uint16_t *art) {
  const float cs = cosf(s_angle), sn = sinf(s_angle);
  for (int y = 0; y < kArtW; y++)
    for (int x = 0; x < kArtW; x++) {
      const float dx = x - 22.5f, dy = y - 22.5f, r = sqrtf(dx * dx + dy * dy);
      if (r > 22.9f) continue;
      const float u = dx * cs + dy * sn, v = dy * cs - dx * sn;      // turned back: a point of the record itself
      uint16_t c;
      if (r < 1.2f) c = 0;
      else if (r < 10.5f) {
        if (art) c = artAt(art, (int)(22.5f + u * 2.15f), (int)(22.5f + v * 2.15f));
        else     c = r > 9.4f ? rgb(120, 60, 0) : fabsf(v) < 1.f && u > 3 ? rgb(40, 20, 0) : rgb(255, 140, 0);
      } else if (r > 22.f) c = rgb(60, 62, 68);
      else {
        // two lights that stand still, and a groove or two that go round with the record
        float g = ((int)(r * 1.3f) & 1) ? 22 : 34;
        const float a = (dx * .82f - dy * .57f) / r, l = a * a * a * a;
        g += 95 * l * l;
        if (u > 0 && fabsf(v) < .8f) g += 60;
        if (u < 0 && fabsf(v - u * .5f) < .8f) g += 35;
        c = rgb((int)g, (int)g, (int)(g * 1.08f));
      }
      display.drawPixel(x, MP_Y_PIC + y, c);
    }
}

static void drawReel(int16_t cx, int16_t cy, float tape, float a) {
  for (int y = -7; y <= 7; y++)
    for (int x = -7; x <= 7; x++) {
      const float r = sqrtf(x * x + y * y);
      if (r > tape + .3f) continue;
      uint16_t c = rgb(70, 38, 20);
      if (r < 3.6f) {
        const float t = atan2f(y, x) + a, k = cosf(t * 3);
        c = r < .8f ? 0 : (r < 2.9f && k > .35f) ? 0 : rgb(235, 235, 225);        // a hub with three teeth
      }
      display.drawPixel(cx + x, cy + y, c);
    }
}

static void drawTape(const uint16_t *art, float done) {
  const int16_t y0 = 14, h = 34;
  display.fillRoundRect(0, y0, 46, h, 2, rgb(92, 96, 108));
  display.drawRoundRect(0, y0, 46, h, 2, rgb(150, 154, 166));
  for (int y = 0; y < h - 9; y++)                      // the sticker
    for (int x = 0; x < 42; x++) {
      const uint16_t c = art ? artAt(art, x + 2, y + 10) : (y / 3) % 2 && y < 6 ? rgb(255, 230, 180) : rgb(255, 140, 0);
      display.drawPixel(x + 2, y0 + 2 + y, c);
    }
  display.fillRoundRect(6, y0 + 8, 34, 16, 2, 0);      // the window
  display.drawRoundRect(5, y0 + 7, 36, 18, 2, rgb(40, 42, 48));
  drawReel(14, y0 + 16, 7.f - 2.6f * done, s_angle);
  drawReel(31, y0 + 16, 4.4f + 2.6f * done, s_angle);
  for (int16_t x : {9, 16, 29, 36}) display.fillRect(x, y0 + h - 5, 2, 2, 0);      // where the capstan goes in
}

// One row of a line that fits the room: broken at a space, a longer word anywhere. Returns where the next begins.
static const char *row(const char *p, int16_t room, bool big, char *out, size_t cap) {
  while (*p == ' ') p++;
  size_t n = 0, space = 0;
  const char *q = p, *atSpace = nullptr;
  out[0] = 0;
  while (*q) {
    const unsigned char *u = (const unsigned char *)q;
    utf8Next(&u);
    const size_t k = (const char *)u - q;
    if (n + k + 1 >= cap) break;
    if (*q == ' ') { space = n; atSpace = q; }
    memcpy(out + n, q, k); out[n + k] = 0;
    if ((big ? bigW(out) : textW(out)) > room) {
      out[n] = 0;
      if (atSpace) { out[space] = 0; return atSpace + 1; }
      return n ? q : q + k;
    }
    n += k; q += k;
  }
  return q;
}
static int16_t rowsOf(const char *s, int16_t room, bool big) {
  char b[72];
  int16_t n = 0;
  do { s = row(s, room, big, b, sizeof(b)); n++; } while (*s && n < 8);
  return n;
}

// The words, going up with the music. Whatever passes over the edges is covered by the caller.
static void drawWords(int16_t x, int16_t room, int16_t y0, int16_t y1, int16_t yNow, bool big) {
  const int n = songLines();
  const int32_t t = songMs();
  const int16_t rh = big ? 9 : 7, gap = big ? 3 : 2;
  int now = -1;
  while (now + 1 < n && songLineMs(now + 1) <= t) now++;
  char line[208], b[72];
  auto high = [&](int i) -> int16_t { words(songLine(i), line, sizeof(line)); return (int16_t)(rowsOf(line, room, big) * rh + gap); };
  float slide = 0;
  if (now >= 0) {
    const float k = (t - songLineMs(now)) / 350.f;
    if (k < 1) slide = (1 - k) * (1 - k) * (now ? high(now - 1) : 8);
  }
  auto paint = [&](int i, int16_t y) {
    words(songLine(i), line, sizeof(line));
    const uint16_t c = i == now ? col(MP_COL_WHITE) : i < now ? rgb(52, 56, 62) : col(MP_COL_DIM);
    const char *p = line;
    int k = 0;
    do {
      p = row(p, room, big, b, sizeof(b));
      if (y > y0 - rh && y <= y1) { if (big) putBig(x, y, b, c); else put(x, y, b, c); }
      y += rh;
    } while (*p && ++k < 8);
  };
  int16_t y = yNow + (int16_t)slide;
  for (int i = now < 0 ? 0 : now; i < n && y <= y1; i++) { paint(i, y); y += high(i); }
  y = yNow + (int16_t)slide;
  for (int i = now - 1; i >= 0 && y > y0; i--) { y -= high(i); paint(i, y); }
  if (media::now().st == ST_PLAYING) s_moving = true;
}

// The playlist the agent made: its name on a warm plate, the tracks in a column, each of its own hue; the one that plays is
// white, with three small bars that dance beside it, and those gone by are dim. The column follows the one that plays.
static void drawList(const media::MixView &m, time_t t, bool synced, uint32_t ms) {
  const NowPlaying &n = media::now();
  const bool plays = n.st == ST_PLAYING;
  s_level = 100;
  char buf[96], title[kTitleLen];
  words(n.title, title, sizeof(title));
  int cur = -1;
  for (int i = 0; i < m.n && cur < 0 && title[0]; i++) { words(m.t[i], buf, sizeof(buf)); if (strcasestr(buf, title)) cur = i; }
  static int shown = -1;
  static uint32_t movedMs = 0;
  if (cur != shown) { shown = cur; movedMs = ms; }

  display.fillRect(0, 0, 128, 7, 0);
  int16_t x = drawTag(0, "MIX", col(MP_COL_AMBER)) + MP_GAP;
  const int16_t right = drawHeadRight(t, synced, n.st, false) - MP_GAP;
  char count[8];
  snprintf(count, sizeof(count), "%u", (unsigned)m.total);
  const int16_t cw = textW(count);
  words(m.name, buf, sizeof(buf));
  fitCut(buf, right - x - cw - MP_GAP);
  put(x, MP_Y_HEAD, buf, rgb(255, 210, 120));
  put(x + textW(buf) + MP_GAP, MP_Y_HEAD, count, col(MP_COL_DIM));

  const int rows = s_mode != MODE_NONE ? 5 : 6, rh = 8, top = 9;
  int first = cur < 0 ? 0 : cur - 1;
  if (first > m.n - rows) first = m.n - rows;
  if (first < 0) first = 0;
  const float k = (ms - movedMs) / 300.f;                     // the column slides up to the new one
  const int16_t slide = cur > 0 && k < 1 ? (int16_t)((1 - k) * (1 - k) * rh) : 0;
  for (int r = 0; r < rows + 1 && first + r < m.n; r++) {
    const int i = first + r;
    const int16_t y = top + r * rh + slide;
    if (y + 7 > (s_mode != MODE_NONE ? MP_Y_BAR : 58)) break;
    words(m.t[i], buf, sizeof(buf));
    fitCut(buf, MP_X_RIGHT - 9);
    uint16_t c;
    if (i == cur) c = col(MP_COL_WHITE);
    else if (cur >= 0 && i < cur) c = rgb(52, 56, 62);
    else {                                                    // a slow rainbow down the column: amber, rose, violet, blue, teal
      static const uint8_t hue[5][3] = {{255, 170, 60}, {255, 110, 130}, {190, 120, 255}, {110, 170, 255}, {80, 210, 190}};
      const uint8_t *h = hue[i % 5];
      c = rgb(h[0] * 3 / 4, h[1] * 3 / 4, h[2] * 3 / 4);
    }
    put(9, y, buf, c);
    if (i == cur) {
      for (int b = 0; b < 3; b++) {
        const int hgt = plays ? 2 + (int)(2.5f + 2.5f * sinf(ms / (90.f + 37 * b) + b * 2.1f)) : 3;
        display.fillRect(1 + b * 2, y + 6 - hgt, 1, hgt, plays ? col(MP_COL_GREEN) : col(MP_COL_AMBER));
      }
    } else display.fillRect(3, y + 3, 1, 1, c);
  }
  if (plays || slide) s_moving = true;
  if (s_mode != MODE_NONE) { display.fillRect(0, MP_Y_BAR, 128, 64 - MP_Y_BAR, 0); drawHint(ms, false); return; }
  if (n.kind == K_RADIO || !n.dur) return;
  const int16_t done = (int16_t)(124LL * songMs() / 1000 / n.dur);
  display.fillRect(2, 59, 124, 2, col(MP_COL_TRACK));
  if (done > 0) display.fillRect(2, 59, done > 124 ? 124 : done, 2, col(plays ? MP_COL_GREEN : MP_COL_AMBER));
}

static void drawSong(time_t t, bool synced, uint32_t ms) {
  const media::MixView *mix = media::mixView();
  const uint8_t lk = look() == LOOK_LIST && !mix ? LOOK_RECORD : look();     // no playlist was made: the record
  const NowPlaying &n = media::now();
  if (lk == LOOK_PLAYER || media::stale() || n.st == ST_OFF) { drawNowPlaying(t, synced, ms); return; }
  if (lk == LOOK_LIST) { drawList(*mix, t, synced, ms); return; }
  static uint32_t last = 0;
  const float dt = ms - last < 200 ? (ms - last) / 1000.f : 0;
  last = ms;
  const bool plays = n.st == ST_PLAYING && !(isLocal() && n.album[0]);
  if (plays) s_angle = fmodf(s_angle + dt * MP_TURN, 6.2831853f);
  s_level = 100;
  const bool wide = lk == LOOK_WORDS, said = songLines() > 0;
  const int16_t left = wide ? MP_X_LEFT : MP_X_SIDE;
  char buf[kTitleLen];

  if (said) {
    drawWords(left, 127 - left, wide ? 8 : 18, 54, wide ? 21 : 27, wide);
    display.fillRect(left - 1, 0, 129 - left, wide ? 8 : 18, 0);
    display.fillRect(0, MP_Y_BAR, 128, 64 - MP_Y_BAR, 0);
  }
  if (!wide || !said) {                      // the name of the song, over the words or in their place
    const bool fresh = newTrackMs() && ms - newTrackMs() < (uint32_t)MP_NEW_TRACK_MS;
    words(n.title, buf, sizeof(buf));
    if (!buf[0]) strlcpy(buf, MP_W_IDLE, sizeof(buf));
    drawBigLine(said ? 9 : 19, left, buf, col(fresh ? MP_COL_AMBER : MP_COL_WHITE), ms);
    if (!said) {
      words(n.artist, buf, sizeof(buf)); fitCut(buf, MP_X_RIGHT - left); put(left, 11, buf, col(MP_COL_ARTIST));
      words(n.album, buf, sizeof(buf));  fitCut(buf, MP_X_RIGHT - left); put(left, 31, buf, col(MP_COL_DIM));
      if (n.err[0]) put(left, 40, n.err, col(MP_COL_RED));
    }
  }
  if (!wide) {
    display.fillRect(0, MP_Y_PIC, MP_X_SIDE - 1, kArtW + 1, 0);
    const uint16_t *art = songArt();
    if (lk == LOOK_COVER && art)
      for (int y = 0; y < kArtW; y++) for (int x = 0; x < kArtW; x++) display.drawPixel(x, MP_Y_PIC + y, artAt(art, x, y));
    else {
      if (lk == LOOK_TAPE) drawTape(art, n.dur ? fminf(1.f, songMs() / 1000.f / n.dur) : .4f);
      else drawRecord(art);
      if (plays) s_moving = true;
    }
  }

  const uint8_t *tag = n.kind == K_RADIO ? MP_COL_RADIO : (n.kind == K_TTS ? MP_COL_TTS : MP_COL_MUSIC);
  display.fillRect(0, 0, 128, 7, 0);
  const int16_t x = drawTag(0, n.src, col(tag)) + MP_GAP;
  const int16_t right = drawHeadRight(t, synced, n.st, false) - MP_GAP;
  words(n.kind == K_RADIO && n.artist[0] && isLocal() ? n.artist : n.name, buf, sizeof(buf));
  fitCut(buf, right - x);
  put(x, MP_Y_HEAD, buf, col(MP_COL_DIM));

  if (s_mode != MODE_NONE) { drawHint(ms, false); return; }
  if (n.kind == K_RADIO || !n.dur) return;
  const int16_t done = (int16_t)(124LL * songMs() / 1000 / n.dur);        // how far it is, along the bottom
  display.fillRect(2, 59, 124, 2, col(MP_COL_TRACK));
  if (done > 0) display.fillRect(2, 59, done > 124 ? 124 : done, 2, col(n.st == ST_PLAYING ? MP_COL_GREEN : MP_COL_AMBER));
}

static int16_t dialX(int16_t k, int16_t n) {
  if (n < 2) return (MP_X_DIAL0 + MP_X_DIAL1) / 2;
  return (int16_t)(MP_X_DIAL0 + (int32_t)k * (MP_X_DIAL1 - MP_X_DIAL0) / (n - 1));
}

static void drawTune(uint32_t ms) {
  const Sources &f = sources();
  s_level = 100;
  syncTuneIndex();
  const int16_t n = f.n, i = s_tuneIdx;
  char buf[kNameLen];

  const int16_t x = drawTag(0, MP_W_SOURCES, col(MP_COL_RADIO)) + MP_GAP;
  char count[8];
  snprintf(count, sizeof(count), "%d/%d", i + 1, n);
  putRight(panelEnteredPage() ? MP_X_RIGHT_IN : MP_X_RIGHT, MP_Y_HEAD, count, col(MP_COL_DIM));
  put(x, MP_Y_HEAD, f.s[i].local ? MP_W_MINE : MP_W_MA, col(MP_COL_DIM));

  if (n > 1) {
    words(f.s[(i + n - 1) % n].name, buf, sizeof(buf));
    fitCut(buf, MP_X_RIGHT - MP_X_TUNE_NAME);
    put(MP_X_TUNE_NAME, MP_Y_TUNE_PREV, buf, col(MP_COL_DIM));
  }
  words(f.s[i].name, buf, sizeof(buf));
  drawBigLine(MP_Y_TUNE_CUR, MP_X_TUNE_NAME, buf, col(MP_COL_AMBER), ms);
  putBig(MP_X_LEFT, MP_Y_TUNE_CUR, ">", col(MP_COL_AMBER));
  if (n > 2) {
    words(f.s[(i + 1) % n].name, buf, sizeof(buf));
    fitCut(buf, MP_X_RIGHT - MP_X_TUNE_NAME);
    put(MP_X_TUNE_NAME, MP_Y_TUNE_NEXT, buf, col(MP_COL_DIM));
  }

  // The dial: a tick per favourite, green for the last one sent, the pointer amber.
  const int16_t played = s_playedId[0] ? findSrc(s_playedId) : -1;
  for (int16_t k = 0; k < n; k++)
    display.drawFastVLine(dialX(k, n), MP_Y_DIAL, 3, col(k == played ? MP_COL_GREEN : MP_COL_DIM));
  display.drawFastVLine(dialX(i, n), MP_Y_DIAL - 2, 7, col(MP_COL_AMBER));

  if (s_tuneMovedMs) {
    const uint32_t gone = ms - s_tuneMovedMs;
    const uint32_t left = gone >= (uint32_t)MEDIA_TUNE_REST_MS ? 0 : MEDIA_TUNE_REST_MS - gone;
    const int16_t w = (int16_t)((MP_X_DIAL1 - MP_X_DIAL0 + 1) * left / MEDIA_TUNE_REST_MS);
    if (w > 0) display.fillRect(MP_X_DIAL0, MP_Y_WAIT, w, 2, col(MP_COL_AMBER));
    char t[24];
    snprintf(t, sizeof(t), "%s %lu.%lu S", MP_H_STARTS, (unsigned long)(left / 1000), (unsigned long)(left / 100 % 10));
    put(MP_X_LEFT, MP_Y_HINT, t, col(MP_COL_AMBER));
    s_moving = true;
  } else if (s_tuneSentMs && ms - s_tuneSentMs < (uint32_t)MP_SENT_SHOW_MS) {
    put(MP_X_LEFT, MP_Y_HINT, s_tuneOk ? MP_H_SENT : MP_H_NOTSENT, col(s_tuneOk ? MP_COL_GREEN : MP_COL_RED));
  } else {
    put(MP_X_LEFT, MP_Y_HINT, MP_H_TUNE, col(MP_COL_DIM));
  }
}

// The players of the home, one under the other; the one taken now has a green dot.
static void drawPlayers(uint32_t ms) {
  s_level = 100;
  uint8_t list[kMaxPlayers];
  const uint8_t n = pickList(list);
  const int16_t x = drawTag(0, MP_W_PLAYER, col(MP_COL_MUSIC)) + MP_GAP;
  put(x, MP_Y_HEAD, MP_W_PLAYERS, col(MP_COL_DIM));
  if (!n) { putBig((128 - bigW(MP_W_NONE_ON)) / 2, MP_Y_BIG, MP_W_NONE_ON, col(MP_COL_WHITE)); return; }
  const int16_t i = pickIndex(list, n);
  char buf[kNameLen];
  snprintf(buf, sizeof(buf), "%d/%d", i + 1, n);
  putRight(panelEnteredPage() ? MP_X_RIGHT_IN : MP_X_RIGHT, MP_Y_HEAD, buf, col(MP_COL_DIM));
  const Players &l = players();
  const int16_t tops[3] = {MP_Y_TUNE_PREV, MP_Y_TUNE_CUR, MP_Y_TUNE_NEXT};
  for (int8_t k = -1; k <= 1; k++) {
    if ((k < 0 && n < 2) || (k > 0 && n < 3)) continue;
    const Player &p = l.p[list[(i + k + n) % n]];
    const int16_t top = tops[k + 1];
    words(p.name, buf, sizeof(buf));
    if (k) { fitCut(buf, MP_X_RIGHT - 6 - MP_X_TUNE_NAME); put(MP_X_TUNE_NAME, top, buf, col(MP_COL_DIM)); }
    else   { drawBigLine(top, MP_X_TUNE_NAME, buf, col(MP_COL_AMBER), ms); putBig(MP_X_LEFT, top, ">", col(MP_COL_AMBER)); }
    if (!strcmp(p.id, media::now().player)) {        // over the end of a long name, on black
      display.fillRect(MP_X_RIGHT - 5, top, 128 - MP_X_RIGHT + 5, k ? 5 : 8, 0);
      display.fillRect(MP_X_RIGHT - 3, top + (k ? 1 : 2), 3, 3, col(MP_COL_GREEN));
    }
  }
  const uint8_t st = l.p[list[i]].st;
  putCentre(MP_Y_DIAL + 2, st == ST_PLAYING ? "PLAYS NOW" : st == ST_PAUSED ? "PAUSED" : st == ST_OFF ? "OFF" : "QUIET", col(st == ST_PLAYING ? MP_COL_GREEN : MP_COL_DIM));
  put(MP_X_LEFT, MP_Y_HINT, MP_H_PLAYER, col(MP_COL_DIM));
}

static void drawScreen(const char *big, const char *line1, const char *line2, time_t t, bool synced) {
  s_level = 100;
  drawTag(0, MP_W_MEDIA, col(MP_COL_DIM));
  drawHeadRight(t, synced, ST_COUNT, false);
  putBig((128 - bigW(big)) / 2, MP_Y_BIG, big, col(MP_COL_WHITE));
  char buf[kNameLen + 16];
  const char *lines[2] = {line1, line2};
  const int16_t tops[2] = {MP_Y_LINE1, MP_Y_LINE2};
  for (uint8_t k = 0; k < 2; k++) {
    if (!lines[k] || !*lines[k]) continue;
    words(lines[k], buf, sizeof(buf));
    fitCut(buf, MP_X_RIGHT - MP_X_LEFT);
    putCentre(tops[k], buf, col(MP_COL_DIM));
  }
  if (s_mode == MODE_BAR) { drawBar(); return; }
  if (deviceId()[0]) {
    snprintf(buf, sizeof(buf), "%s %s", MP_L_DEV, deviceId());
    put(MP_X_LEFT, MP_Y_HINT, buf, col(MP_COL_DIM));
  }
}

static void drawVolumeOverlay() {
  s_level = 100;
  const int v = volumeShown();
  const bool muted = media::now().muted;
  const uint16_t amber = col(MP_COL_AMBER);
  display.fillRect(0, MP_Y_OV0, 128, MP_Y_OV1 - MP_Y_OV0 + 1, 0);
  display.drawFastHLine(0, MP_Y_OV0, 128, amber);
  display.drawFastHLine(0, MP_Y_OV1, 128, amber);
  put(MP_X_OV0, MP_Y_OV0 + 4, MP_W_VOLUME, amber);
  if (muted) put(MP_X_OV0 + textW(MP_W_VOLUME) + 6, MP_Y_OV0 + 4, MP_W_MUTED, col(MP_COL_RED));
  char t[6];
  if (v < 0) snprintf(t, sizeof(t), "--");
  else       snprintf(t, sizeof(t), "%d", v);
  putBig(MP_X_OV1 - bigW(t), MP_Y_OV0 + 3, t, amber);
  const int16_t w = MP_X_OV1 - MP_X_OV0;
  display.fillRect(MP_X_OV0, MP_Y_OV_BAR, w, 6, col(MP_COL_TRACK));
  if (v > 0) display.fillRect(MP_X_OV0, MP_Y_OV_BAR, (int16_t)(w * v / 100), 6, muted ? col(MP_COL_DIM) : amber);
}

void mediaRender() {
  const time_t   t      = time(nullptr);
  const bool     synced = t > 1700000000;   // before NTP the clock reads 1970
  const uint32_t ms     = millis();
  s_moving = false;
  songShown();
  display.setFont(&PicopixelFB);
  display.setTextSize(1);
  display.setTextWrap(false);

  if (!ready())                                drawScreen(MP_W_NOMEM, "", "", t, synced);
  else if (s_mode == MODE_PLAYER)              drawPlayers(ms);      // the radio is there without the broker too
  else if (s_mode == MODE_TUNE && sources().n) drawTune(ms);
  else if (isLocal())                          drawSong(t, synced, ms);
  else if (!mqttBusConnected())                drawScreen(MP_W_OFFLINE, mqttBusStatus(), MP_L_BROKER, t, synced);
  else if (haveBridge() && !bridgeOnline())    drawScreen(MP_W_OFFLINE, MP_L_APP, MP_L_APP_OFF, t, synced);
  else if (!media::now().have)                 drawScreen(MP_W_WAITING, MP_L_FOR_HA, "", t, synced);
  else if (!media::now().player[0])            drawScreen(MP_W_NOPLAYER, MP_L_NONE, MP_L_CHOOSE, t, synced);
  else if (media::now().st == ST_UNAVAILABLE)  drawScreen(MP_W_NOPLAYER, media::now().name, MP_L_UNAVAIL, t, synced);
  else                                         drawSong(t, synced, ms);

  if (ready() && (isLocal() || mqttBusConnected()) && media::now().have && overlayOn(ms)) drawVolumeOverlay();
  s_level = 100;
  display.setFont(NULL);   // other pages draw with the built-in font and would inherit this one
}

#endif  // MEDIAPLAYER_ENABLED
