#pragma once
// Media player, phase 1: a "now playing" page for a Home Assistant or Music
// Assistant player, and a remote for it. No audio on the panel.
//
// Home Assistant (an AppDaemon app, tools/media/appdaemon/) follows one player
// and publishes compact retained payloads; the panel draws them and sends
// commands back. Everything lives under one device's prefix:
//
//   MQTT_BASE/<dev>/media/state     retained, HA -> panel: the followed player
//   MQTT_BASE/<dev>/media/players   retained, HA -> panel: up to 8 players
//   MQTT_BASE/<dev>/media/favs      retained, HA -> panel: up to 16 MA radio favourites
//   MQTT_BASE/<dev>/media/ha        retained, HA -> panel: online | offline (the app's will)
//   MQTT_BASE/<dev>/media/select    retained, panel -> HA: the player chosen in the portal
//   MQTT_BASE/<dev>/media/cmd       not retained, panel -> HA: transport, volume, favourites
//
// <dev> is the last three bytes of the Wi-Fi station MAC in lower-case hex -
// the six digits of the broker client id apc-XXYYZZ - so it survives a rename
// and differs between two panels. The portal's Media page shows it.
//
// Page, knob and screens: media_page.cpp. Payloads, NVS, routes and the Home
// Assistant install: src/media/README.md. Design: docs/17-media-player.md in
// the knowledge base (phase 1 only).

#include <stdint.h>
#include <ArduinoJson.h>

// Outside the enabled block, so each fires when the flag it needs is missing.
#if defined(MEDIAPLAYER_RADIO_ENABLED)
#error "MEDIAPLAYER_RADIO_ENABLED is phase 2 (local radio) and is not built: docs/17-media-player.md"
#endif

#if defined(MEDIAPLAYER_ENABLED)

#if !defined(MQTT_BUS_ENABLED)
#error "MEDIAPLAYER_ENABLED needs MQTT_BUS_ENABLED: state and commands travel over src/mqtt/mqtt_bus"
#endif
#if !defined(CONTROL_ENCODER_ENABLED)
#error "MEDIAPLAYER_ENABLED needs CONTROL_ENCODER_ENABLED: the page is reached and driven with the knob"
#endif

#include "media_model.h"

// Build-time values. None is a standard; each is a design choice named here.
#ifndef MEDIA_STALE_S
#define MEDIA_STALE_S      150    // the app's keepalive is 60 s: two and a half of them missed
#endif
#ifndef MEDIA_TUNE_REST_MS
#define MEDIA_TUNE_REST_MS 1200   // a favourite starts once the knob rests this long (docs/17 3.5)
#endif
#ifndef MEDIA_VOL_STEP
#define MEDIA_VOL_STEP     2      // percent per detent (docs/17 3.5)
#endif
#ifndef MEDIA_VOL_SEND_MS
#define MEDIA_VOL_SEND_MS  250    // at most one volume command this often while the knob turns
#endif
#ifndef MEDIA_OVERLAY_MS
#define MEDIA_OVERLAY_MS   1600   // the volume band stays this long after a change (docs/17 6)
#endif

struct lua_State;
struct LuaPxCanvas;
void    mediaLuaOpen(lua_State *L, LuaPxCanvas *canvas);   // binds the global `media` of a Lua screen (media_lua.cpp)
void    mediaBegin();       // setup(), after mqttBusBegin(): NVS, handler, subscription
void    mediaLoop();        // loop(): selection out, coalesced volume, the tune timer, NVS
void    mediaRender();      // one frame; the caller has cleared the screen
uint8_t mediaRefreshHz();   // what the page needs now: more while something moves

// The knob inside the page (docs/17 3.5). A click opens a row of controls (media_page.cpp);
// mediaKnobClick() takes whether the page is entered now and returns whether
// it stays entered. Rotation acts in the current mode.
bool        mediaKnobClick(bool entered);
bool        mediaWantsViz();        // the click just made asked for the visualizers; said once
const char *mediaKnobHint();        // the toast on leaving; inside, the page itself says what a turn does
void        mediaKnob(int8_t delta);

// ---- the web portal (src/web/web_panel.cpp, /api/media)
void mediaStatusJson(JsonObject out);
// One of {"select":id} {"cmd":"toggle|play|pause|next|prev"} {"vol":0..100}
// {"vol_step":-20..20} {"mute":bool} {"play_fav":id}. Validated whole first.
// Returns an HTTP status; on anything but 200 *why says what was wrong.
int  mediaWebPost(JsonObjectConst in, const char **why);

// ---- the agent (src/agent/agent.cpp, tool sound, action media); on the loop task
// what: "" all of it in words; "player", "source", "look" with a part of a name; toggle play pause next prev; "volume" with value.
bool mediaAgent(const char *what, const char *name, int value, String &said);
// Music Assistant's whole catalogue, by words. Ask: the number of the question, 0 with said the reason. Got: true once the answer
// has come, said the list by numbers and ok whether anything was found. what "start", value n then plays the n-th of it.
uint32_t mediaFindAsk(const char *words, const char *kinds, String &said);
bool     mediaFindGot(uint32_t id, String &said, bool &ok);
// A playlist made on the spot: words are several searches for tracks parted by ";", name what the playlist is called. Home Assistant
// gathers the tracks, starts them as one queue on the chosen player and answers as to a find: mediaFindGot with the same number.
uint32_t mediaMixAsk(const char *words, const char *name, String &said);
// One of the playlists made before, again: by its number in the list (1 the newest) or by a part of its name. The same tracks,
// kept by Home Assistant; the answer comes as to mediaMixAsk.
uint32_t mediaMixAgain(int n, const char *part, String &said);
namespace media {
struct MixView { char name[48]; uint8_t n; uint16_t total; char t[10][64]; };   // the playlist made last, as the page shows it
const MixView *mixView();          // nullptr: none was made since the start
}

// ---- for a Lua screen, which draws in a task of its own (media_lua.cpp): copies, and commands left for the loop task
namespace media {
struct LuaNow {
  bool have, rough, art;
  uint8_t st, kind, look;
  int vol, lines, line;
  float at, length;
  char name[kNameLen], src[kSrcLen], title[kTitleLen], artist[kArtistLen], album[kAlbumLen];
};
void luaNow(LuaNow *out);
bool luaLine(int i, char *text, size_t cap, float *at);     // 1..
bool luaArt(uint16_t *px);                                  // 46 x 46, RGB565
int  luaSources();
bool luaSource(int i, char *name, size_t cap, bool *local); // 1..
bool luaCmd(const char *what);
bool luaVolume(int v);
bool luaPlay(int i);
}  // namespace media

// ---- shared by media_ha.cpp and media_page.cpp
namespace media {
bool  ready();                      // the model has its memory; false: every accessor below is off limits
// The panel's own radio is a player for the portal's list; on the page its stations are in SOURCES: its state, its stations in place of the favourites and
// its commands never leave the panel, so it needs neither the broker nor Home Assistant.
// What can be listened to, in one list: the panel's own stations, then Music Assistant's radio favourites when the player
// Home Assistant follows is one of Music Assistant's.
static const uint8_t kMaxSources = 32;
struct Source  { char id[kFavIdLen]; char name[kNameLen]; bool local; };
struct Sources { uint8_t n; Source s[kMaxSources]; };
const Sources &sources();
bool  sendSource(const char *id);   // a station: the panel's radio takes over; a favourite: the player of the home gets it
const char *ownPlayer();            // the panel itself as Music Assistant has it, among the players of the home; "" = not there
bool  isLocal();                    // it is the one on the screen
const NowPlaying &homeNow();        // the player Home Assistant follows, whatever the page shows
const Favs &homeFavs();
bool  sendUri(const char *uri, const char *kind, const char *name);   // anything of Music Assistant's, on its player (sendSource's rule)
bool  sendStation(const char *name);                                  // the panel's own station of that name
// media_taste.cpp: what the owner listens to and when
void  tasteStarted(const char *name, const char *id, const char *kind, const char *player);
void  tasteAsked(const char *words);
void  tasteTick();
bool  tasteSummary(String &said);
bool  tastePick(char name[64], char id[kFavIdLen], char kind[10]);
void  tasteClear();
int   tasteCount();
// media_mixes.cpp: the playlists made, kept on the panel
void  mixKeep(uint32_t id, const char *name, const char *words, const MixView &v);
int   mixCount();
bool  mixKept(int n, const char *part, uint32_t *id, char name[48], char words[204]);
bool  mixList(String &said);
void  mixClear();
void  mixWeb(JsonArray out);
bool  hasLocal();
bool  localId(const char *id);
void  useLocal();                   // the button RADIO of the page
const char *localStation();         // the id of the station that plays or would, as favs() has it; "" = none
const NowPlaying &now();
const Players    &players();
const Favs       &favs();
bool  stale();                      // no state, or Home Assistant's ts older than MEDIA_STALE_S
long  ageS();                       // seconds since that ts, -1 without a clock or a state
const char *selected();             // the portal's choice, "" = none yet
const char *deviceId();             // six hex digits, "" before the MAC is known
bool  bridgeOnline();               // the app's retained "ha" topic says online
bool  bridgeReach();                // the broker is there: a question can go
bool  haveBridge();                 // it has said anything at all
uint32_t newTrackMs();              // millis() the track key last changed, 0 = never
// Commands for the player on screen (the one Home Assistant follows, else the
// portal's choice). False: not connected, no player, or not valid.
bool  sendSimple(const char *cmd);  // toggle play pause next prev
bool  panelToggle();                // the remote's play / stop: what sounds on the panel itself first
bool  sendMute(bool muted);
bool  sendFav(const char *favId);
bool  sendVolStep(int step);        // -20..20, once
// The knob's volume: absolute when the volume is known, a relative step when
// it is not, coalesced to one command every MEDIA_VOL_SEND_MS either way.
void  nudgeVolume(int delta);
void  setVolume(int target);        // absolute 0..100, coalesced the same way
int   volumeShown();                // the pending target while there is one, else the reported volume
bool  setSelected(const char *playerId);   // validated; NVS "media"/"player" once it settles
void  pageTick();                   // media_page.cpp: the knob's timers; called by mediaLoop()
}  // namespace media

#endif  // MEDIAPLAYER_ENABLED
