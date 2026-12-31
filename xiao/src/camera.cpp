// The camera: OFF until the panel asks, and OFF again when it stops asking.
//   live    pictures for the panel's screen, 128 x 64, made here: the panel only unpacks them
//   watch   two pictures a second, none sent: how much of the view moves, how light it is
//   photo   one big JPEG
//   film    so many seconds as a QuickTime file, H.264 with sound, and in small for the panel's screen (film.h)
// The work is a task on core 0; loop() carries the results.
#include <Arduino.h>
#include <esp_camera.h>
#include <esp_heap_caps.h>
#include <esp_jpg_decode.h>
#include <img_converters.h>
#include <esp_attr.h>
#include <esp_debug_helpers.h>
#include <esp_system.h>
#include <soc/soc_memory_types.h>
#include "blob.h"
#include "board.h"
#include "cam_watch.h"
#include "film.h"
#include "faces.h"
#include "module.h"

static bool begin();
static void tick(uint32_t now);
static void take(const lnk::Frame &f);
MODULE(camera, lnk::CAN_CAMERA, begin, tick, take);

namespace {
const int SW = 320, SH = 240, W = 128, H = 64, MW = 40, MH = 30;
enum Mode : uint8_t { OFF, WATCH, LIVE };
volatile uint8_t  s_photoSize = 0;                         // 0: 1600 x 1200, 1: 1024 x 768, for the agent, 2: the kept picture of a movement
volatile uint8_t  s_mode = OFF, s_photo = 0;                // s_photo: the id of the photo asked for, 0 none
volatile uint32_t s_orderMs = 0;
volatile bool     s_turn = false;                           // upside down: the order's arg, bit 0
bool     s_turned = false, s_upV = false, s_upH = false;    // as it is now; the two flips of the board the right way up
volatile uint8_t  s_film = 0, s_filmS = 0;
volatile bool     s_filming = false;
uint8_t  s_filmDone = 0;
char     s_filmNote[80] = "";
volatile bool     s_filmSaid = true;
uint8_t  s_photoDone = 0;                                   // the last id taken: orders are repeated
volatile bool     s_on = false, s_measured = false;
volatile float    s_motion = 0, s_light = 0, s_fps = 0, s_motionTop = 0;   // s_motionTop: the most since it was last told
// The watch keeps the JPEG of the picture that moved most in the last six seconds: a photo taken after the panel has
// understood that somebody moves is seconds late, and who walked across the view has left it. 320 x 240, as the watch sees.
uint8_t *s_kept = nullptr, *s_last = nullptr;              // the work task's own
size_t   s_keptN = 0, s_lastN = 0;
float    s_keptMotion = 0;
uint32_t s_keptMs = 0;
const uint32_t kKeptMs = 6000;
const char *volatile s_trouble = nullptr;
Blob s_blob;
RTC_NOINIT_ATTR CamKeep s_keep;
CamWatch s_watch;
TaskHandle_t s_task = nullptr;
volatile bool s_stand = false, s_fine = false;              // stand still on purpose, to try the watch; a good picture has come
void at(const char *what, uint32_t most = 15000) { s_watch.mark(what, most, millis()); }
uint8_t *s_rgb = nullptr, *s_small = nullptr, *s_copy = nullptr;   // PSRAM: the frame, the screen's, a copy of it
uint8_t  s_now[MW * MH], s_was[MW * MH];
bool     s_haveWas = false;
float    s_lo = 0, s_hi = 255;

bool power(bool on, bool raw = false) {
  static bool isRaw = false;
  if (on == s_on && (!on || raw == isRaw)) return true;
  if (s_on) { esp_camera_deinit(); s_on = false; s_haveWas = false; }
  if (!on) return true;
  camera_config_t c = {};
  c.pin_pwdn = c.pin_reset = -1;
  c.pin_xclk = pin::CAM_XCLK; c.pin_sccb_sda = pin::CAM_SDA; c.pin_sccb_scl = pin::CAM_SCL;
  c.pin_d7 = 48; c.pin_d6 = 11; c.pin_d5 = 12; c.pin_d4 = 14; c.pin_d3 = 16; c.pin_d2 = 18; c.pin_d1 = 17; c.pin_d0 = 15;
  c.pin_vsync = 38; c.pin_href = 47; c.pin_pclk = 13;
  c.xclk_freq_hz = 20000000;
  c.ledc_timer = LEDC_TIMER_0; c.ledc_channel = LEDC_CHANNEL_0;
  c.pixel_format = raw ? PIXFORMAT_YUV422 : PIXFORMAT_JPEG;
  c.frame_size = raw ? FRAMESIZE_QVGA : FRAMESIZE_UXGA;     // the buffers are made for the biggest: a photo
  c.jpeg_quality = 10;
  c.fb_count = 2;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;
  if (esp_camera_init(&c) != ESP_OK) { s_trouble = "the camera does not start"; return false; }
  sensor_t *s = esp_camera_sensor_get();
  if (s->id.PID == OV3660_PID) { s->set_vflip(s, 1); s->set_brightness(s, 1); s->set_saturation(s, 0); }
  s_upV = s->status.vflip; s_upH = s->status.hmirror;
  s_turned = false;
  if (!raw) s->set_framesize(s, FRAMESIZE_QVGA);
  isRaw = raw;
  s_on = true;
  s_trouble = nullptr;
  return true;
}

// Both flips together turn the picture half round.
void turn() {
  if (!s_on || s_turned == s_turn) return;
  s_turned = s_turn;
  sensor_t *s = esp_camera_sensor_get();
  s->set_vflip(s, s_upV != s_turned);
  s->set_hmirror(s, s_upH != s_turned);
  s_haveWas = false;
}

struct In { const uint8_t *p; size_t n; };
size_t feed(void *arg, size_t at, uint8_t *to, size_t n) {
  const In *in = (const In *)arg;
  if (at >= in->n) return 0;
  if (n > in->n - at) n = in->n - at;
  if (to) memcpy(to, in->p + at, n);
  return n;
}
bool store(void *, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t *d) {
  if (!d) return true;                                      // the start and the end of the picture
  for (uint16_t r = 0; r < h; r++, d += w * 3)
    if (y + r < SH && x + w <= SW) memcpy(s_rgb + ((y + r) * SW + x) * 3, d, w * 3u);
  return true;
}

// How much of the view differs from half a second ago, the change of the light as a whole taken out.
void measure() {
  uint32_t sum = 0;
  for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) {
    uint32_t l = 0;
    for (int v = 1; v < 8; v += 2) for (int u = 1; u < 8; u += 2) { const uint8_t *p = s_rgb + ((y * 8 + v) * SW + x * 8 + u) * 3; l += p[0] * 3 + p[1] * 6 + p[2]; }
    sum += s_now[y * MW + x] = (uint8_t)(l / 160);
  }
  static uint32_t at = 0;
  static int wasMean = 0;
  const int mean = (int)(sum / (MW * MH));
  if (s_haveWas && millis() - at < 400) return;
  if (s_haveWas) {
    int moved = 0;
    for (int i = 0; i < MW * MH; i++) if (abs((s_now[i] - mean) - (s_was[i] - wasMean)) > 14) moved++;
    s_motion = moved * 100.0f / (MW * MH);
    if (s_motion > s_motionTop) s_motionTop = s_motion;
    if (s_last && (!s_kept || s_motion >= s_keptMotion || millis() - s_keptMs > kKeptMs)) {      // this one moved most: keep it
      heap_caps_free(s_kept);
      s_kept = s_last; s_keptN = s_lastN; s_keptMotion = s_motion; s_keptMs = millis();
      s_last = nullptr;
    }
  }
  memcpy(s_was, s_now, sizeof s_was);
  wasMean = mean;
  at = millis();
  // What the eye calls light: how bright the picture came out against how long and how strongly it was exposed.
  sensor_t *s = esp_camera_sensor_get();
  if (s->id.PID == OV3660_PID) {
    const int e = (s->get_reg(s, 0x3500, 0x0F) << 12) | (s->get_reg(s, 0x3501, 0xFF) << 4) | (s->get_reg(s, 0x3502, 0xFF) >> 4);
    const int g = ((s->get_reg(s, 0x350A, 0x03) << 8) | s->get_reg(s, 0x350B, 0xFF));
    if (e > 0 && g > 0) s_light = mean * 16000.0f / ((float)e * g);
  } else s_light = mean;
  s_haveWas = true;
  s_measured = true;
}

// s_small, stretched from its darkest to its brightest and sharpened, for the encoder.
void finish() {
  uint16_t hist[256] = {0};
  for (int i = 0; i < W * H; i++) hist[(s_small[i * 3] * 3 + s_small[i * 3 + 1] * 6 + s_small[i * 3 + 2]) / 10]++;
  int lo = 0, hi = 255;
  for (uint32_t c = 0; lo < 90 && (c += hist[lo]) < W * H / 100;) lo++;
  for (uint32_t c = 0; hi > 150 && (c += hist[hi]) < W * H / 100;) hi--;
  s_lo += (lo - s_lo) * 0.2f;                               // slowly, or the picture would pulse
  s_hi += (hi - s_hi) * 0.2f;
  const float k = 255.0f / (s_hi - s_lo);
  uint8_t map[256];
  for (int i = 0; i < 256; i++) map[i] = (uint8_t)constrain((i - s_lo) * k, 0.0f, 255.0f);
  for (int i = 0; i < W * H * 3; i++) s_small[i] = map[s_small[i]];
  memcpy(s_copy, s_small, W * H * 3);
  for (int y = 1; y < H - 1; y++) for (int x = 1; x < W - 1; x++) for (int q = 0; q < 3; q++) {
    const uint8_t *c = s_copy + (y * W + x) * 3 + q;
    const int near = (c[-3] + c[3] + c[-W * 3] + c[W * 3]) / 4;
    s_small[(y * W + x) * 3 + q] = (uint8_t)constrain(c[0] + (c[0] - near) / 3, 0, 255);
  }
  for (int i = 0; i < W * H; i++) { const uint8_t t = s_small[i * 3]; s_small[i * 3] = s_small[i * 3 + 2]; s_small[i * 3 + 2] = t; }   // the encoder takes blue first
}

// The middle of the view, 2 : 1, every pixel of it counted.
void screen() {
  const int top = (SH - SW / 2) / 2;
  for (int y = 0; y < H; y++) {
    const int y0 = top + y * 5 / 2, y1 = top + (y * 5 + 6) / 2;
    for (int x = 0; x < W; x++) {
      const int x0 = x * 5 / 2, x1 = (x * 5 + 6) / 2;
      uint32_t c[3] = {0, 0, 0};
      for (int v = y0; v < y1; v++) for (int u = x0; u < x1; u++) { const uint8_t *p = s_rgb + (v * SW + u) * 3; c[0] += p[0]; c[1] += p[1]; c[2] += p[2]; }
      const uint32_t n = (uint32_t)((y1 - y0) * (x1 - x0));
      uint8_t *d = s_small + (y * W + x) * 3;
      for (int k = 0; k < 3; k++) d[k] = (uint8_t)(c[k] / n);
    }
  }
  finish();
}

bool waitBlob(uint32_t ms) { for (const uint32_t t = millis(); s_blob.busy(); delay(10)) if (millis() - t > ms) return false; return true; }

void photo(uint8_t id) {
  at("photo: the start", 40000);
  if (s_photoSize == 2) {                                   // the picture the watch kept, if it is young; else a small photo now
    if (s_kept && millis() - s_keptMs <= kKeptMs + 2000) {
      for (int k = 0; k < 200 && s_blob.busy(); k++) delay(10);
      uint8_t *p = s_kept; const size_t n = s_keptN;
      s_kept = nullptr; s_keptN = 0; s_keptMotion = 0;
      if (!s_blob.offer(lnk::PHOTO, id, p, n, SW, SH, 15000)) heap_caps_free(p);
      return;
    }
    s_photoSize = 1;
  }
  if (!power(true)) return;
  turn();
  sensor_t *s = esp_camera_sensor_get();
  const bool small = s_photoSize == 1;
  s->set_framesize(s, small ? FRAMESIZE_XGA : FRAMESIZE_UXGA);
  const uint32_t t0 = millis();
  camera_fb_t *fb = nullptr;
  // The exposure settles, on the panel's flash too, and the frames of the old size run out.
  for (;;) {
    at("photo: a picture");
    fb = esp_camera_fb_get();
    if (fb && fb->width == (small ? 1024u : 1600u) && millis() - t0 > 900) break;
    if (fb) esp_camera_fb_return(fb);
    if (millis() - t0 > 4000) { fb = nullptr; break; }
  }
  uint8_t *faces = nullptr;                                 // a copy to look for faces in while the photo travels
  size_t fn = 0;
  int fw = 0, fh = 0;
  if (!fb) s_trouble = "the photo did not come out";
  else {
    uint8_t *p = (uint8_t *)heap_caps_malloc(fb->len, MALLOC_CAP_SPIRAM);
    if (p) {
      memcpy(p, fb->buf, fb->len);
      if ((faces = (uint8_t *)heap_caps_malloc(fb->len, MALLOC_CAP_SPIRAM))) { memcpy(faces, fb->buf, fn = fb->len); fw = fb->width; fh = fb->height; }
      for (int k = 0; k < 200 && s_blob.busy(); k++) delay(10);         // a live picture is leaving
      if (!s_blob.offer(lnk::PHOTO, id, p, fb->len, fb->width, fb->height, 15000)) heap_caps_free(p);
    }
    esp_camera_fb_return(fb);
  }
  at("photo: the size back");
  s->set_framesize(s, FRAMESIZE_QVGA);
  if (faces) {
    at("faces", 120000);
    size_t len = 0;
    int found = 0;
    uint32_t ms = 0;
    uint8_t *f = facesOf(faces, fn, fw, fh, len, found, ms);
    heap_caps_free(faces);
    snprintf(s_filmNote, sizeof s_filmNote, "faces: %d in %u ms", found, (unsigned)ms);
    s_filmSaid = false;
    if (f && (!waitBlob(20000) || !s_blob.offer(lnk::FACES, id, f, len, 0, 0, 8000))) heap_caps_free(f);
  }
}


void film(uint8_t id, int seconds) {
  Film f;
  at("film", 120000u + (uint32_t)seconds * 5000u);
  const char *why = power(true, true) ? nullptr : "the camera does not start";
  s_filming = true;
  if (!why) { turn(); why = filmTake(seconds, f); }
  at("film: the end");
  power(false);
  s_filming = false;
  at("film: on its way", 400000);
  snprintf(s_filmNote, sizeof s_filmNote, why ? "film: %s" : "film: %s%u pictures in %u ms, encoder %u ms each, %u B", why ? why : "", (unsigned)f.pics,
           (unsigned)f.ms, f.pics ? (unsigned)(f.encUs / f.pics / 1000) : 0, (unsigned)f.movN);
  s_filmSaid = false;
  if (!why && (!waitBlob(3000) || !s_blob.offer(lnk::VIDEO, id, f.mov, f.movN, kFilmW, kFilmH, 20000))) { heap_caps_free(f.mov); why = "busy"; }
  if (!why && f.small && f.smalls > 1) {
    // Pictures for the panel while the file travels.
    const size_t cap = 8 + (size_t)f.smalls * (8 + 6000);
    uint8_t *c = (uint8_t *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
    size_t at = 8 + (size_t)f.smalls * 8;
    int n = 0;
    for (; c && n < f.smalls; n++) {
      const uint16_t *p = (const uint16_t *)(f.small + (size_t)n * W * H * 2);
      for (int i = 0; i < W * H; i++) { s_small[i * 3] = (uint8_t)(p[i] >> 8 & 0xF8); s_small[i * 3 + 1] = (uint8_t)(p[i] >> 3 & 0xFC); s_small[i * 3 + 2] = (uint8_t)(p[i] << 3); }
      finish();
      uint8_t *out = nullptr;
      size_t len = 0;
      if (!fmt2jpg(s_small, W * H * 3, W, H, PIXFORMAT_RGB888, 90, &out, &len)) break;
      if (at + len > cap) { free(out); break; }
      const uint32_t h[2] = {(uint32_t)len, f.smallMs[n]};
      memcpy(c + 8 + n * 8, h, 8);
      memcpy(c + at, out, len);
      at += len;
      free(out);
    }
    if (c && n == f.smalls) {
      const uint16_t h[2] = {(uint16_t)n, 0};
      memcpy(c, "SCL1", 4);
      memcpy(c + 4, h, 4);
      waitBlob(300000);
      if (s_blob.offer(lnk::CLIP, id, c, at, W, H, 20000)) c = nullptr;
    }
    heap_caps_free(c);
  }
  heap_caps_free(f.small); heap_caps_free(f.smallMs);
}

void work(void *) {
  uint32_t idle = millis(), frames = 0, fpsAt = millis();
  uint8_t liveId = 0;
  for (;;) {
    if (s_stand) { at("a trial"); for (;;) delay(1000); }
    if (s_film) { film(s_film, s_filmS); s_film = 0; idle = millis(); continue; }
    if (s_photo) { const uint8_t id = s_photo; photo(id); s_photo = 0; idle = millis(); continue; }
    const uint8_t mode = millis() - s_orderMs > lnk::kOrderLostMs ? (uint8_t)OFF : (uint8_t)s_mode;
    if (mode == OFF) {
      at("waiting");
      if (s_on && millis() - idle > 3000) power(false);
      s_fps = 0;
      delay(50);
      continue;
    }
    idle = millis();
    at("the start", 40000);
    if (!power(true)) { delay(3000); continue; }
    at("a picture");
    turn();
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) { s_trouble = "no picture from the camera"; delay(500); continue; }
    s_trouble = nullptr;
    at("unpacking");
    In in = {fb->buf, fb->len};
    const bool ok = fb->width == SW && esp_jpg_decode(fb->len, JPG_SCALE_NONE, feed, store, &in) == ESP_OK;
    heap_caps_free(s_last); s_last = nullptr;
    if (ok && mode == WATCH && (s_last = (uint8_t *)heap_caps_malloc(fb->len, MALLOC_CAP_SPIRAM))) memcpy(s_last, fb->buf, s_lastN = fb->len);
    esp_camera_fb_return(fb);
    if (!ok) { delay(5); continue; }
    s_fine = true;
    measure();
    if (mode == LIVE) {
      screen();
      uint8_t *out = nullptr;
      size_t n = 0;
      if (fmt2jpg(s_small, W * H * 3, W, H, PIXFORMAT_RGB888, 94, &out, &n)) {
        if (!++liveId) liveId = 1;
        for (int k = 0; k < 300 && s_blob.busy(); k++) delay(2);          // made while the one before travels
        if (!s_blob.offer(lnk::LIVE, liveId, out, n, W, H, 1500)) free(out);
        frames++;
      }
      if (millis() - fpsAt > 2000) { s_fps = frames * 1000.0f / (millis() - fpsAt); frames = 0; fpsAt = millis(); }
    } else delay(450);
  }
}

// Where the task stands: the places in the code it was called from, the innermost first. For xtensa-esp32s3-elf-addr2line
// with the .elf of this very firmware. The first word of a task's control block is where its registers lie (xtensa_context.h).
int places(char *to, size_t room) {
  vTaskSuspend(s_task);
  delay(20);                                                // it has left its core, its registers are in memory
  const uint32_t *r = *reinterpret_cast<uint32_t *const *>(s_task);
  if (!esp_stack_ptr_is_sane(reinterpret_cast<uint32_t>(r))) return 0;
  esp_backtrace_frame_t f = {};
  f.pc = r[1];
  if (r[0]) { f.next_pc = r[3]; f.sp = r[4]; }              // it was interrupted
  else      { f.next_pc = r[4]; f.sp = r[5]; }              // it waits for something
  int n = 0;
  for (int k = 0; k < 7 && n < (int)room - 10; k++) {
    n += snprintf(to + n, room - n, " %08x", (unsigned)esp_cpu_process_stack_pc(f.pc));
    if (!f.next_pc || !esp_stack_ptr_is_sane(f.sp) || !esp_backtrace_get_next_frame(&f)) break;
  }
  return n;
}

// Of the time before this start. From begin() too: the camera may not be found again.
void tellPast() {
  if (!s_keep.said[0] || !wireUp()) return;
  wireTell(s_keep.said);
  s_keep.said[0] = 0;
  s_keep.seal();
}

// The driver cannot be asked to let go of a camera it stands in, so the whole Sense starts anew: 15 s without the radio.
void look(uint32_t now) {
  if (s_fine) { s_fine = false; if (s_keep.tries) { s_keep.tries = 0; s_keep.seal(); } }
  const uint32_t ms = s_watch.late(now);
  if (!ms) return;
  int n = snprintf(s_keep.said, sizeof s_keep.said, "camera: stood %u s at %s,", (unsigned)(ms / 1000), s_watch.what());
  if (n > 0 && n < (int)sizeof s_keep.said - 10) places(s_keep.said + n, sizeof s_keep.said - n);
  if (!s_keep.mayRestart()) {
    wireTell(s_keep.said);
    s_keep.said[0] = 0; s_keep.seal();
    self.fault("it stands still, 3 restarts did not help");
    return;
  }
  s_keep.tries++;
  s_keep.seal();                                            // said after the restart, when the panel hears it for certain
  esp_restart();
}
}  // namespace

static bool begin() {
  s_keep.wake();
  tellPast();
  static const uint8_t PINS[] = {pin::CAM_XCLK, pin::CAM_SDA, pin::CAM_SCL, 48, 11, 12, 14, 16, 18, 17, 15, 38, 47, 13};
  if (!pin::take("camera", PINS, sizeof PINS)) return false;
  // The first word to it after a start is often not answered (2026-12-27), the next one is.
  bool there = false;
  // Asked again every 30 s by main.cpp, once then: each try holds loop(), and with it the wire, the radio and the pipe.
  static bool again = false;
  for (int i = 0; i < (again ? 1 : 3) && !there; i++) { if (i) delay(200); there = power(true); }
  again = true;
  if (!there) { self.say(s_trouble); return false; }
  char name[24];
  const uint16_t id = esp_camera_sensor_get()->id.PID;
  snprintf(name, sizeof name, id == OV2640_PID ? "OV2640" : "OV%04x", id);
  power(false);
  self.say(name);
  if (!s_rgb) {
    s_rgb = (uint8_t *)heap_caps_malloc(SW * SH * 3, MALLOC_CAP_SPIRAM);
    s_small = (uint8_t *)heap_caps_malloc(W * H * 3, MALLOC_CAP_SPIRAM);
    s_copy = (uint8_t *)heap_caps_malloc(W * H * 3, MALLOC_CAP_SPIRAM);
  }
  if (!s_rgb || !s_small || !s_copy) { self.fault("no memory"); return false; }
  return xTaskCreatePinnedToCore(work, "camera", 32 * 1024, nullptr, 2, &s_task, 0) == pdPASS;
}

static void take(const lnk::Frame &f) {
  s_blob.take(f);
  lnk::Order o;
  if (!orderFor("camera", f, o)) return;
  if (!strcmp(o.what, "stand")) { s_stand = true; return; }
  s_turn = o.arg & 1;
  if (!strcmp(o.what, "film")) {                            // arg: the seconds above bit 0
    if (o.id && o.id != s_filmDone && !s_film) { s_filmDone = o.id; s_filmS = (uint8_t)constrain(o.arg >> 1, 1, 30); s_film = o.id; }
    return;
  }
  if (!strcmp(o.what, "photo")) {
    if (o.id && o.id != s_photoDone && !s_photo) { s_photoDone = o.id; s_photoSize = (uint8_t)(o.arg >> 1 & 3); s_photo = o.id; }
    return;
  }
  s_mode = !strcmp(o.what, "live") ? LIVE : !strcmp(o.what, "watch") ? WATCH : OFF;
  s_orderMs = millis();
}

static void tick(uint32_t now) {
  if (!wireUp()) { s_orderMs = now - lnk::kOrderLostMs - 1; s_photoDone = s_filmDone = 0; }   // no panel, no camera
  if (s_task) look(now);
  s_blob.tick(now);
  static uint32_t at = 0;
  if (s_measured && now - at >= 1000) {
    at = now;
    s_measured = false;
    const float top = s_motionTop > s_motion ? (float)s_motionTop : (float)s_motion;       // a short movement between two tellings is told too
    s_motionTop = 0;
    const lnk::Value v[] = {value("motion", top, "%"), value("light", s_light, ""), value("fps", s_fps, "")};
    self.values(v, 3);
  }
  if (!s_filmSaid) { s_filmSaid = true; wireTell(s_filmNote); }
  tellPast();
  static const char *was = nullptr;
  const char *t = s_trouble;
  if (t != was) { was = t; if (t) wireTell(t); }
}
