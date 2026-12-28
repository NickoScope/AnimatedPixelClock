// ============================================================
// px_sound.h - snd.*: a script makes sounds, and sees what plays
// ============================================================
//   snd.play(s) -> true or false     a signal by its name ("ding", "message", "done",
//       "win", "coin", ...) or notes: "t140 @12 o5 l16 c e g >c4" (MML)
//   snd.tone(hz, seconds, volume [, hz_to [, wave [, pan]]])
//       wave "sine" (default), "triangle", "square"; hz_to: it slides there
//   snd.noise(seconds, volume [, hz [, hz_to [, pan]]])   hz: how bright, 200 a
//       thud, 2000 surf, 12000 a hiss
//   snd.stop()                       the signals
//   snd.level() -> level, bass, mid, treble, beat   each 0..1, of what plays; beat
//       jumps to 1 on a beat and falls
//   snd.band(i) -> 0..1              one of 32, 1 the lowest
//   snd.vu() -> left, right          in VU, -40..+6: 0 is a loud place of a loud record. As it is now; the
//       needle's weight (some 0.3 s) is the picture's affair
//   snd.scope(r, g, b [, {mode="xy"|"wave", x=, y=, w=, h=, n=, a=}])
//       the sound itself as a beam: "xy" the left channel across and the right
//       up - oscilloscope music draws its pictures so; "wave" both mixed, along
//       time. Slow strokes glow brighter, as on a tube. Follows px.mode.
//
//   snd.radio() -> r                 r.stations, r.now (1.., 0 none), r.on, r.wait,
//       r.paused, r.volume, r.kbps, r.at (seconds), r.buffer 0..1, r.name, r.title
//   snd.station(i) -> name           of the owner's favourites, 1..r.stations
//   snd.tune(i), snd.volume(0..100) -> true or false   i=0 stops. They work while a
//       hand is at the knob inside this screen (px.knob), never by themselves
//   snd.music(notes or a saved piece's name [, loop])   a song, in place of what plays; it stops when the screen is left
//   snd.note(program, key, velocity [, seconds [, pan]])   one live note of the synthesizer, beside whatever plays: program
//       1..128 as @ in MML, 0 a drum; key 60 is middle C; velocity 1..127. Eight at a time
//   snd.file("/music/...") a file or a folder of the card [, shuffle]      snd.say(text)   by the owner's speech service
//   snd.song() -> s                  s.kind "song" "file" "radio" "ma" "", s.on, s.paused, s.at and s.length in seconds, exact
//       enough to draw to the bar; s.name, s.title, s.volume, s.track, s.tracks
//   snd.skip(1 or -1), snd.pause()   with a hand at the knob, as tune
//   snd.look(n)                      keeps r.look, 0..9, which view the owner chose; by the same rule
//
// Whether a script is heard at all is the owner's setting and the hour's; the
// calls never wait and never fail for it. On a computer nothing sounds, and
// level, band and scope see a made-up tune, the same in luasim and fxhost.
// px_draw.h and px_path.h must be included first.
// ============================================================
#ifndef PX_SOUND_H
#define PX_SOUND_H

#include <stdint.h>
#include <string.h>
#include <math.h>

#include "px_sound_host.h"

static const char *const pxs2_waves[] = {"sine", "triangle", "square", NULL};

static int px_snd_play_lua(lua_State *L, const PxSndHost *host) {
  size_t n = 0;
  const char *s = luaL_checklstring(L, 1, &n);
  luaL_argcheck(L, n > 0 && n <= 2000, 1, "a signal or notes, 1 to 2000 characters");
  lua_pushboolean(L, host ? host->play(s) : 1);
  return 1;
}
static float pxs2_num(lua_State *L, int i, lua_Number def, lua_Number lo, lua_Number hi) {
  lua_Number v = luaL_optnumber(L, i, def);
  if (!(v == v)) v = def;
  return (float)(v < lo ? lo : v > hi ? hi : v);
}
static int px_snd_tone_lua(lua_State *L, const PxSndHost *host) {
  luaL_checknumber(L, 1);
  const float f0 = pxs2_num(L, 1, 440, 20, 16000), sec = pxs2_num(L, 2, .2, .01, 10), vol = pxs2_num(L, 3, .5, 0, 1), f1 = pxs2_num(L, 4, f0, 20, 16000);
  const int wave = luaL_checkoption(L, 5, "sine", pxs2_waves);
  lua_pushboolean(L, host ? host->tone(wave, f0, f1, sec, vol, pxs2_num(L, 6, 0, -1, 1)) : 1);
  return 1;
}
static int px_snd_noise_lua(lua_State *L, const PxSndHost *host) {
  const float sec = pxs2_num(L, 1, .3, .01, 10), vol = pxs2_num(L, 2, .5, 0, 1), f0 = pxs2_num(L, 3, 6000, 40, 16000), f1 = pxs2_num(L, 4, f0, 40, 16000);
  lua_pushboolean(L, host ? host->tone(3, f0, f1, sec, vol, pxs2_num(L, 5, 0, -1, 1)) : 1);
  return 1;
}

// A made-up tune for the computer: a beat twice a second at 20 frames, a rose for the beam.
static unsigned pxs2_clock;
static int pxs2_levels(const PxSndHost *host, float o[5], float band[32]) {
  if (host) return host->levels(o, band);
  const unsigned t = pxs2_clock++ / 2;
  const float beat = (float)(10 - t % 10) / 10;
  o[1] = beat; o[2] = .5f; o[3] = (float)(t % 5) / 5; o[4] = beat; o[0] = (o[1] + o[2] + o[3]) / 3;
  for (int i = 0; i < 32; i++) band[i] = (float)((i * 7 + t * 3) % 16) / 16 * (i < 8 ? beat : .7f);
  return 1;
}
static int px_snd_level_lua(lua_State *L, const PxSndHost *host) {
  float o[5] = {0, 0, 0, 0, 0}, band[32];
  if (!pxs2_levels(host, o, band)) memset(o, 0, sizeof o);
  for (int i = 0; i < 5; i++) lua_pushnumber(L, (lua_Number)o[i]);
  return 5;
}
static int px_snd_band_lua(lua_State *L, const PxSndHost *host) {
  const lua_Integer i = luaL_checkinteger(L, 1);
  luaL_argcheck(L, i >= 1 && i <= 32, 1, "a band is 1 to 32");
  float o[5], band[32];
  const int on = pxs2_levels(host, o, band);
  if (!host) pxs2_clock--;                                    // looking at 32 of them is one look
  lua_pushnumber(L, on ? (lua_Number)band[i - 1] : 0);
  return 1;
}

// A made-up radio for the computer: eight stations, tuned as the script asks.
static int pxs2_tuned = 2, pxs2_vol = 45, pxs2_look = 0;
static const char *const pxs2_names[] = {"FIP Jazz", "NPO Klassiek", "Наше Радио", "Радио JAZZ", "FIP", "France Musique", "Chillout Lounge", "Шансон"};
static int px_snd_radio_lua(lua_State *L, const PxSndHost *host) {
  PxSndRadio *r = (PxSndRadio *)lua_newuserdatauv(L, sizeof(PxSndRadio), 0);   // not on the task's stack
  memset(r, 0, sizeof *r);
  if (host) host->radio(r);
  else {
    r->look = pxs2_look; r->stations = 8; r->now = pxs2_tuned; r->on = pxs2_tuned > 0; r->volume = pxs2_vol; r->kbps = 192; r->at = (int)(pxs2_clock / 40); r->buffer = r->on ? .8f : 0;
    if (r->on) { strcpy(r->name, pxs2_names[pxs2_tuned - 1]); strcpy(r->title, "Бетховен - Соната 14, Лунная"); }
  }
  lua_createtable(L, 0, 12);
#define PXS2_I(k) lua_pushinteger(L, r->k); lua_setfield(L, -2, #k)
#define PXS2_B(k) lua_pushboolean(L, r->k); lua_setfield(L, -2, #k)
  PXS2_I(look); PXS2_I(stations); PXS2_I(now); PXS2_I(volume); PXS2_I(kbps); PXS2_I(at); PXS2_B(on); PXS2_B(wait); PXS2_B(paused);
#undef PXS2_I
#undef PXS2_B
  lua_pushnumber(L, (lua_Number)r->buffer); lua_setfield(L, -2, "buffer");
  lua_pushstring(L, r->name); lua_setfield(L, -2, "name");
  lua_pushstring(L, r->title); lua_setfield(L, -2, "title");
  return 1;
}
static int pxs2_playing = 0;                              // the computer's made-up song: 32 seconds, over and over
static int px_snd_song_lua(lua_State *L, const PxSndHost *host) {
  PxSndSong *s = (PxSndSong *)lua_newuserdatauv(L, sizeof(PxSndSong), 0);
  memset(s, 0, sizeof *s);
  if (host) host->song(s);
  else { s->on = pxs2_playing; s->volume = pxs2_vol; s->length = 32; s->at = (float)(pxs2_clock % 640) / 20; if (s->on) { strcpy(s->kind, "song"); strcpy(s->name, "demo"); } }
  lua_createtable(L, 0, 10);
#define PXS2_B(k) lua_pushboolean(L, s->k); lua_setfield(L, -2, #k)
#define PXS2_I(k) lua_pushinteger(L, s->k); lua_setfield(L, -2, #k)
#define PXS2_N(k) lua_pushnumber(L, (lua_Number)s->k); lua_setfield(L, -2, #k)
#define PXS2_S(k) lua_pushstring(L, s->k); lua_setfield(L, -2, #k)
  PXS2_B(on); PXS2_B(paused); PXS2_I(volume); PXS2_I(track); PXS2_I(tracks); PXS2_N(at); PXS2_N(length); PXS2_S(kind); PXS2_S(name); PXS2_S(title);
#undef PXS2_B
#undef PXS2_I
#undef PXS2_N
#undef PXS2_S
  return 1;
}
static int px_snd_music_lua(lua_State *L, const PxSndHost *host) {
  size_t n = 0;
  const char *s = luaL_checklstring(L, 1, &n);
  luaL_argcheck(L, n > 0 && n <= 8000, 1, "notes or the name of a piece, 1 to 8000 characters");
  if (!host) pxs2_playing = 1;
  lua_pushboolean(L, host ? host->music(s, lua_toboolean(L, 2)) : 1);
  return 1;
}
static int px_snd_file_lua(lua_State *L, const PxSndHost *host) {
  size_t n = 0;
  const char *s = luaL_checklstring(L, 1, &n);
  luaL_argcheck(L, n > 1 && n < 200 && *s == '/', 1, "a path on the card: \"/music/a.mp3\"");
  lua_pushboolean(L, host ? host->file(s, lua_toboolean(L, 2)) : 1);
  return 1;
}
static int px_snd_say_lua(lua_State *L, const PxSndHost *host) {
  size_t n = 0;
  const char *s = luaL_checklstring(L, 1, &n);
  luaL_argcheck(L, n > 0 && n <= 400, 1, "1 to 400 bytes to say");
  lua_pushboolean(L, host ? host->say(s) : 1);
  return 1;
}
static int px_snd_note_lua(lua_State *L, const PxSndHost *host) {
  const int p = (int)pxs2_num(L, 1, 1, 0, 128), k = (int)pxs2_num(L, 2, 60, 0, 127), v = (int)pxs2_num(L, 3, 90, 1, 127);
  luaL_checknumber(L, 2);
  lua_pushboolean(L, host ? host->note(p, k, v, pxs2_num(L, 4, .4f, .02f, 10), pxs2_num(L, 5, 0, -1, 1)) : 1);
  return 1;
}
static int px_snd_skip_lua(lua_State *L, const PxSndHost *host) {
  lua_pushboolean(L, host ? host->step(luaL_optinteger(L, 1, 1) < 0 ? -1 : 1) : 1);
  return 1;
}
static int px_snd_pause_lua(lua_State *L, const PxSndHost *host) { lua_pushboolean(L, host ? host->step(0) : 1); return 1; }
static int px_snd_look_lua(lua_State *L, const PxSndHost *host) {
  const int n = (int)pxs2_num(L, 1, 0, 0, 9);
  if (!host) pxs2_look = n;
  lua_pushboolean(L, host ? host->look(n) : 1);
  return 1;
}
static int px_snd_vu_lua(lua_State *L, const PxSndHost *host) {
  const int n = 1024;
  float v[2] = {-40, -40};
  if (host) {
    int16_t *lr = (int16_t *)pxv_buf(L, 0, (size_t)n * 4);
    if (host->tap(lr, n)) for (int c = 0; c < 2; c++) {
      float s = 0;
      for (int i = c; i < 2 * n; i += 2) s += (float)lr[i] * lr[i];
      v[c] = 10 * log10f(s / n / (32768.f * 32768.f) + 1e-9f) + 15;          // 0 VU at -15 dB of full scale
      v[c] = v[c] < -40 ? -40 : v[c] > 6 ? 6 : v[c];
    }
  } else if (pxs2_tuned) {
    const float t = (float)pxs2_clock++ * .11f;
    v[0] = -6 + 5 * sinf(t) + 3 * sinf(t * 2.7f); v[1] = -6 + 5 * sinf(t + .5f) + 3 * sinf(t * 2.3f + 1);
  }
  lua_pushnumber(L, v[0]); lua_pushnumber(L, v[1]);
  return 2;
}
static int px_snd_station_lua(lua_State *L, const PxSndHost *host) {
  const lua_Integer i = luaL_checkinteger(L, 1);
  char name[64] = "";
  if (host ? !host->station(i > 0 && i < 1000 ? (int)i : 0, name, sizeof name) : i < 1 || i > 8) return 0;
  lua_pushstring(L, host ? name : pxs2_names[i - 1]);
  return 1;
}
static int px_snd_tune_lua(lua_State *L, const PxSndHost *host) {
  const lua_Integer i = luaL_checkinteger(L, 1);
  luaL_argcheck(L, i >= 0 && i < 1000, 1, "0, or the number of a station");
  if (!host && i <= 8) pxs2_tuned = (int)i;
  lua_pushboolean(L, host ? host->tune((int)i) : i <= 8);
  return 1;
}
static int px_snd_volume_lua(lua_State *L, const PxSndHost *host) {
  const int v = (int)pxs2_num(L, 1, 40, 0, 100);
  if (!host) pxs2_vol = v;
  lua_pushboolean(L, host ? host->volume(v) : 1);
  return 1;
}

static const char *const pxs2_modes[] = {"xy", "wave", NULL};
static int px_snd_scope_lua(lua_State *L, unsigned char *fb, int w, int h, int add, const PxSndHost *host, PxdCharge charge) {
  static const char who[] = "snd.scope";
  const int r = pxd_colour(L, 1), g = pxd_colour(L, 2), b = pxd_colour(L, 3);
  const int t = pxo_table(L, 4);
  int mode = 0;
  if (t) {
    lua_pushliteral(L, "mode");
    lua_rawget(L, t);
    if (!lua_isnil(L, -1)) {
      const char *s = lua_tostring(L, -1);
      for (mode = 0; s && pxs2_modes[mode] && strcmp(pxs2_modes[mode], s) != 0; mode++) {}
      if (!s || !pxs2_modes[mode]) return luaL_error(L, "snd.scope: mode is \"xy\" or \"wave\"");
    }
    lua_pop(L, 1);
  }
  const int32_t cx = pxd_q8(pxo_num(L, who, t, "x", (lua_Number)w / 2, -1000, 1000)), cy = pxd_q8(pxo_num(L, who, t, "y", (lua_Number)h / 2, -1000, 1000));
  const int32_t sw = pxd_q8(pxo_num(L, who, t, "w", mode ? (lua_Number)w : (lua_Number)h, 1, 512)), sh = pxd_q8(pxo_num(L, who, t, "h", (lua_Number)h, 1, 512));
  const int a = pxr_q8(pxo_num(L, who, t, "a", 1, 0, 1));
  const int n = (int)pxo_num(L, who, t, "n", mode ? 512 : 1600, 16, 2400);
  if (charge) charge(L, (unsigned long)n * 6);
  int16_t *lr = (int16_t *)pxv_buf(L, 0, (size_t)n * 4);
  if (host) { if (!host->tap(lr, n)) { lua_pushboolean(L, 0); return 1; } }
  else for (int i = 0; i < n; i++) {
    const unsigned ph = (unsigned)(i * 65536 / n), m = (unsigned)pxl_cosq((ph * 5 + pxs2_clock * 700) & 0xFFFF);
    lr[2 * i] = (int16_t)((pxl_cosq(ph) * (int)(int32_t)m >> 15) * 3 / 4); lr[2 * i + 1] = (int16_t)((pxl_cosq((ph - 16384u) & 0xFFFF) * (int)(int32_t)m >> 15) * 3 / 4);
  }
  int32_t px = 0, py = 0;
  for (int i = 0; i < n; i++) {
    int32_t x, y;
    if (mode) {                                            // a point a column's quarter, not a point a sample
      x = cx - sw / 2 + (int32_t)((int64_t)sw * i / (n - 1));
      y = cy - (int32_t)((int64_t)(lr[2 * i] + lr[2 * i + 1]) * sh >> 17);
    } else {
      x = cx + (int32_t)((int64_t)lr[2 * i] * sw >> 16);
      y = cy - (int32_t)((int64_t)lr[2 * i + 1] * sh >> 16);
    }
    if (i) {
      const int32_t dx = x > px ? x - px : px - x, dy = y > py ? y - py : py - y, d = dx > dy ? dx : dy;   // Q8 px
      const int k = mode ? a : (int)((int64_t)a * 90 / (d + 90));                                      // the faster, the fainter
      if (d < 64) pxd_dot(fb, w, h, x - 128, y - 128, r, g, b, k / 2, add);
      else if (k > 2) pxd_aline(fb, w, h, px - 128, py - 128, x - 128, y - 128, r, g, b, k, add);
    }
    px = x; py = y;
  }
  lua_pushboolean(L, 1);
  return 1;
}
#endif
