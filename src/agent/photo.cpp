// A JPEG made into a scene. See photo.h.
#if defined(AGENT_ENABLED)
#include "photo.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp32s3/rom/tjpgd.h>
#include <mbedtls/base64.h>

namespace {
const int kMostW = 1024, kMostH = 1024;      // of the JPEG: 2.3 MB of PSRAM for the camera's 1024 x 768
const int kW = 128, kH = 64;
const int kLong = 160;                       // the longer side past the screen's, for the slow pan

void *ps(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

struct Job { const uint8_t *in; size_t n, at; uint8_t *rgb; int w, h; };
struct Wide { Job in; uint16_t *p; int w, h; };        // the job first: feed() takes it for one

UINT feed(JDEC *d, BYTE *to, UINT n) {
  Job *j = (Job *)d->device;
  if (n > j->n - j->at) n = (UINT)(j->n - j->at);
  if (to) memcpy(to, j->in + j->at, n);
  j->at += n;
  return n;
}
UINT store(JDEC *d, void *bitmap, JRECT *r) {
  Job *j = (Job *)d->device;
  const uint8_t *p = (const uint8_t *)bitmap;
  const int w = r->right - r->left + 1;
  for (int y = r->top; y <= r->bottom; y++, p += w * 3)
    if (y < j->h && r->left + w <= j->w) memcpy(j->rgb + (y * j->w + r->left) * 3, p, (size_t)w * 3);
  return 1;
}

UINT storeWide(JDEC *d, void *bitmap, JRECT *r) {
  Wide *j = (Wide *)d->device;
  const uint8_t *p = (const uint8_t *)bitmap;
  for (int y = r->top; y <= r->bottom; y++)
    for (int x = r->left; x <= r->right; x++, p += 3)
      if (x < j->w && y < j->h) j->p[y * j->w + x] = (uint16_t)((p[0] & 0xF8) << 8 | (p[1] & 0xFC) << 3 | p[2] >> 3);
  return 1;
}

// Area average: every source pixel counts once, which is what keeps a face a face at this size.
void shrink(const uint8_t *s, int sw, int sh, uint8_t *d, int dw, int dh) {
  for (int y = 0; y < dh; y++) {
    const int y0 = y * sh / dh, y1 = max(y0 + 1, (y + 1) * sh / dh);
    for (int x = 0; x < dw; x++) {
      const int x0 = x * sw / dw, x1 = max(x0 + 1, (x + 1) * sw / dw);
      uint32_t c[3] = {0, 0, 0};
      for (int v = y0; v < y1; v++) for (int u = x0; u < x1; u++) for (int k = 0; k < 3; k++) c[k] += s[(v * sw + u) * 3 + k];
      const uint32_t n = (uint32_t)((y1 - y0) * (x1 - x0));
      for (int k = 0; k < 3; k++) d[(y * dw + x) * 3 + k] = (uint8_t)(c[k] / n);
    }
  }
}
// The darkest and the brightest hundredth to black and white, then half of what differs from the neighbours added.
void crisp(uint8_t *p, int w, int h, uint8_t *copy) {
  uint32_t hist[256] = {0};
  const int n = w * h;
  for (int i = 0; i < n; i++) hist[(p[i * 3] * 3 + p[i * 3 + 1] * 6 + p[i * 3 + 2]) / 10]++;
  int lo = 0, hi = 255;
  for (uint32_t c = 0; lo < 100 && (c += hist[lo]) < (uint32_t)n / 100;) lo++;
  for (uint32_t c = 0; hi > 155 && (c += hist[hi]) < (uint32_t)n / 100;) hi--;
  for (int i = 0; i < n * 3; i++) p[i] = (uint8_t)constrain((p[i] - lo) * 255 / (hi - lo), 0, 255);
  memcpy(copy, p, (size_t)n * 3);
  for (int y = 1; y < h - 1; y++) for (int x = 1; x < w - 1; x++) for (int k = 0; k < 3; k++) {
    const uint8_t *c = copy + (y * w + x) * 3 + k;
    const int near = (c[-3] + c[3] + c[-w * 3] + c[w * 3]) / 4;
    p[(y * w + x) * 3 + k] = (uint8_t)constrain(c[0] + (c[0] - near) / 2, 0, 255);
  }
}

const char kHead[] = "PERIOD=%d FPS=20 local W,H=%d,%d\nlocal CREDIT=\"";
const char kMid[] = "\"\nlocal B=\"";
const char kTail[] = R"LUA("
-- base64 to a sprite: two bytes of size, then RGB
local V={} for i=1,64 do V[("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"):byte(i)]=i-1 end
local T,n={string.char(W,H)},1
local byte,char=string.byte,string.char
for i=1,#B,4 do
 local a,b,c,d=byte(B,i,i+3)
 local v=(V[a]<<18)|(V[b]<<12)|((V[c] or 0)<<6)|(V[d] or 0)
 n=n+1 T[n]=char(v>>16,(v>>8)&255,v&255)
end
local pic=table.concat(T) T=nil B=nil
if #pic>2+W*H*3 then pic=pic:sub(1,2+W*H*3) end
local C,pi=math.cos,math.pi
local wide=px.width(CREDIT)
function draw()
 local t=px.t()
 local k=.5-.5*C(2*pi*t)
 px.clear(0,0,0)
 px.blit(pic,-(W-128)*k,-(H-64)*k)
 if t<.3 and wide>0 then
  local a=t<.26 and 1 or (.3-t)/.04
  px.fade(.62*a,0,0,0,0,56,128,8)
  local x=wide<=124 and 2 or 2-math.floor((wide-122)*math.max(0,math.min(1,(t-.06)/.16)))
  px.text(x,57,CREDIT,math.floor(225*a),math.floor(215*a),math.floor(190*a))
 end
end
)LUA";
}  // namespace

bool photoUnpack(const uint8_t *jpeg, size_t n, uint8_t *rgb, int w, int h) {
  static uint8_t *pool = (uint8_t *)ps(4096);
  JDEC jd;
  Job j = {jpeg, n, 0, rgb, w, h};
  return pool && jd_prepare(&jd, feed, pool, 4096, &j) == JDR_OK && (int)jd.width == w && (int)jd.height == h && jd_decomp(&jd, store, 0) == JDR_OK;
}

bool photoOpen(const uint8_t *jpeg, size_t n, int most, uint16_t *&p, int &w, int &h) {
  uint8_t *pool = (uint8_t *)ps(4096);
  JDEC jd;
  Wide j = {{jpeg, n, 0, nullptr, 0, 0}, nullptr, 0, 0};
  bool ok = false;
  if (pool && jd_prepare(&jd, feed, pool, 4096, &j) == JDR_OK && jd.width >= 32 && jd.height >= 32) {
    int by = 0;
    while (by < 3 && (int)(jd.width >> by) > most) by++;
    j.w = (int)(jd.width >> by); j.h = (int)(jd.height >> by);
    if (j.w <= most && j.h <= 2 * most && (j.p = (uint16_t *)ps((size_t)j.w * j.h * 2))) {
      memset(j.p, 0, (size_t)j.w * j.h * 2);
      ok = jd_decomp(&jd, storeWide, (BYTE)by) == JDR_OK;
    }
  }
  heap_caps_free(pool);
  if (!ok) { heap_caps_free(j.p); return false; }
  p = j.p; w = j.w; h = j.h;
  return true;
}

char *photoScript(const uint8_t *jpeg, size_t n, const char *credit, size_t &len, const char *&why) {
  uint8_t *pool = (uint8_t *)ps(4096), *full = nullptr, *pic = nullptr, *copy = nullptr;
  char *out = nullptr;
  JDEC jd;
  Job j = {jpeg, n, 0, nullptr, 0, 0};
  do {
    why = "не хватило памяти";
    if (!pool) break;
    JRESULT r = jd_prepare(&jd, feed, pool, 4096, &j);
    if (r != JDR_OK) { why = r == JDR_FMT3 ? "такой вид JPEG панель не читает" : "файл не читается"; break; }
    if (jd.width < 16 || jd.height < 16 || jd.width > (UINT)kMostW || jd.height > (UINT)kMostH) { why = "неподходящий размер"; break; }
    j.w = (int)jd.width; j.h = (int)jd.height;
    j.rgb = full = (uint8_t *)ps((size_t)j.w * j.h * 3);
    if (!full) break;
    r = jd_decomp(&jd, store, 0);
    if (r != JDR_OK) { why = "файл не читается"; break; }
    // Cover the screen; what sticks out is cut to a pan's length, the middle kept.
    int w = kW, h = (int)lroundf((float)j.h * kW / j.w);
    if (h < kH) { h = kH; w = (int)lroundf((float)j.w * kH / j.h); }
    int sw = j.w, sh = j.h, x0 = 0, y0 = 0;
    if (w > kW + kLong / 2) { sw = (int)((float)sw * (kW + kLong / 2) / w); x0 = (j.w - sw) / 2; w = kW + kLong / 2; }
    if (h > kLong) { sh = (int)((float)sh * kLong / h); y0 = (j.h - sh) / 3; h = kLong; }     // a portrait's face is above the middle
    if (x0 || y0 || sw != j.w || sh != j.h)
      for (int y = 0; y < sh; y++) memmove(full + y * sw * 3, full + ((y + y0) * j.w + x0) * 3, (size_t)sw * 3);
    pic = (uint8_t *)ps((size_t)w * h * 3);
    copy = (uint8_t *)ps((size_t)w * h * 3);
    if (!pic || !copy) break;
    shrink(full, sw, sh, pic, w, h);
    crisp(pic, w, h, copy);
    const size_t raw = (size_t)w * h * 3, b64 = (raw + 2) / 3 * 4 + 1;
    const size_t cap = sizeof kHead + 40 + strlen(credit) + sizeof kMid + b64 + sizeof kTail;
    out = (char *)ps(cap);
    if (!out) break;
    size_t o = (size_t)snprintf(out, cap, kHead, w == kW && h == kH ? 10 : 14, w, h);
    for (const char *c = credit; *c; c++) if (*c != '"' && *c != '\\' && (uint8_t)*c >= 0x20) out[o++] = *c;
    memcpy(out + o, kMid, sizeof kMid - 1); o += sizeof kMid - 1;
    size_t wrote = 0;
    mbedtls_base64_encode((unsigned char *)out + o, b64, &wrote, pic, raw);
    o += wrote;
    memcpy(out + o, kTail, sizeof kTail); o += sizeof kTail - 1;
    len = o;
    why = "";
  } while (false);
  heap_caps_free(pool); heap_caps_free(full); heap_caps_free(pic); heap_caps_free(copy);
  return out;
}
#endif
