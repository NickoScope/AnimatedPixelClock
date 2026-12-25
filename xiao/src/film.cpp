// See film.h. The camera's task on core 0 takes the pictures and cleans them, a task on core 1 encodes: together on one
// core they gave 4 pictures a second.
//
// Every picture stands by itself (gop 1): looking for what moved costs this chip more than it saves. Measured on
// frames of a real room, 2026-12-25: 320 x 192 with prediction 163 ms, without 98; 256 x 144 without 61 ms, 2.4 KB.
#include "film.h"
#include <Arduino.h>
#include <esp_camera.h>
#include <esp_heap_caps.h>
#include "esp_h264_enc_single_sw.h"
#include "mov.h"
#include "sound.h"

static void *ps(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

// The middle 320 x 160 of the picture in 128 x 64 RGB565, every second pixel of it counted.
static void shrink(const uint8_t *yuyv, uint16_t *to) {
  for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) {
    const int y0 = 40 + y * 5 / 2, x0 = (x * 5 / 2) & ~1;
    int l = 0, u = 0, v = 0;
    for (int r = 0; r < 2; r++) {
      const uint8_t *p = yuyv + ((y0 + r) * 320 + x0) * 2;
      l += p[0] + p[2]; u += p[1]; v += p[3];
    }
    l /= 4; u = u / 2 - 128; v = v / 2 - 128;
    const int r = constrain(l + (359 * v >> 8), 0, 255), g = constrain(l - ((88 * u + 183 * v) >> 8), 0, 255), b = constrain(l + (454 * u >> 8), 0, 255);
    to[y * 128 + x] = (uint16_t)((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3);
  }
}

// 320 x 180 of the camera's YUYV into 256 x 144 I420: four pixels of every five, each weighed by what it covers.
static void five4(const uint8_t *p, int step, int n, uint8_t *o) {
  for (int i = 0; i < n; i += 4, o += 4, p += 5 * step) {
    const int a = p[0], b = p[step], c = p[2 * step], d = p[3 * step], e = p[4 * step];
    o[0] = (uint8_t)((a * 4 + b) * 205 >> 10); o[1] = (uint8_t)((b * 3 + c * 2) * 205 >> 10);
    o[2] = (uint8_t)((c * 2 + d * 3) * 205 >> 10); o[3] = (uint8_t)((d + e * 4) * 205 >> 10);
  }
}
static void scale(const uint8_t *yuyv, uint8_t *to) {
  static uint8_t row[5][kFilmW], c0[kFilmW / 2], c1[kFilmW / 2];         // internal RAM
  const uint8_t *in = yuyv + 30 * 640;
  uint8_t *y = to;
  for (int j = 0; j < 180; j += 5) {
    for (int k = 0; k < 5; k++) five4(in + (j + k) * 640, 2, kFilmW, row[k]);
    for (int k = 0; k < 4; k++) {
      const int wa = 4 - k, wb = 1 + k;
      for (int i = 0; i < kFilmW; i++) *y++ = (uint8_t)((row[k][i] * wa + row[k + 1][i] * wb) * 205 >> 10);
    }
  }
  for (int plane = 0; plane < 2; plane++)
    for (int j = 0; j < kFilmH / 2; j++) {
      const uint8_t *l = in + (j * 5 / 2) * 640 + 1 + plane * 2;
      five4(l, 4, kFilmW / 2, c0);
      five4(l + 640, 4, kFilmW / 2, c1);
      for (int i = 0; i < kFilmW / 2; i++) *y++ = (uint8_t)((c0[i] + c1[i] + 1) / 2);
    }
}

// The noise out: a pixel that hardly changed moves only a third of the way. A real change passes at once.
static void calm(uint8_t *y, uint8_t *was, bool first) {
  if (first) { memcpy(was, y, kFilmW * kFilmH); return; }
  for (int i = 0; i < kFilmW * kFilmH; i++) {
    const int d = y[i] - was[i];
    if (d > -14 && d < 14) y[i] = (uint8_t)(was[i] + d / 3);
    was[i] = y[i];
  }
}

namespace {
struct Turn { uint8_t *yuv; uint32_t ms; };                  // yuv nullptr: no more
struct Work {
  esp_h264_enc_handle_t enc; Mov *mov; uint8_t *one; size_t room;
  QueueHandle_t todo, idle; SemaphoreHandle_t over;
  volatile bool full, failed; volatile uint32_t us;
};
void encode(void *arg) {
  Work &w = *(Work *)arg;
  for (Turn t; xQueueReceive(w.todo, &t, portMAX_DELAY) == pdTRUE && t.yuv;) {
    esp_h264_enc_in_frame_t in = {};
    esp_h264_enc_out_frame_t o = {};
    in.raw_data.buffer = t.yuv;
    in.raw_data.len = kFilmW * kFilmH * 3 / 2;
    in.pts = t.ms;
    o.raw_data.buffer = w.one;
    o.raw_data.len = w.room;
    const uint32_t u = micros();
    if (esp_h264_enc_process(w.enc, &in, &o) != ESP_H264_ERR_OK) w.failed = true;
    else if (o.length && o.length <= w.room && !w.mov->picture(w.one, o.length, t.ms)) w.full = true;
    w.us = w.us + (micros() - u);
    xQueueSend(w.idle, &t, portMAX_DELAY);
    delay(1);
  }
  xSemaphoreGive(w.over);
  vTaskDelete(nullptr);
}
}  // namespace

const char *filmTake(int seconds, Film &out) {
  const uint32_t length = (uint32_t)seconds * 1000;
  const size_t cap = 400 * 1024 + (size_t)seconds * 110 * 1024, most = (size_t)seconds * 20 + 20, voice = (size_t)seconds * 16000 + 8000, room = 128 * 1024;
  const uint32_t every = max<uint32_t>(90, length / kSmallMost);
  esp_h264_enc_cfg_sw_t cfg = {};
  // Not YUYV: the library would convert into memory it did not align, and its fast conversion writes before the start of it.
  cfg.pic_type = ESP_H264_RAW_FMT_I420;
  cfg.gop = 1;
  cfg.fps = 15;
  cfg.res.width = kFilmW; cfg.res.height = kFilmH;
  cfg.rc.bitrate = 500000; cfg.rc.qp_min = 27; cfg.rc.qp_max = 40;
  esp_h264_enc_handle_t enc = nullptr;
  const char *why = nullptr;
  uint8_t *one = (uint8_t *)ps(room);
  uint8_t *yuv[2], *was = (uint8_t *)ps(kFilmW * kFilmH);
  for (uint8_t *&b : yuv) b = (uint8_t *)heap_caps_aligned_alloc(16, kFilmW * kFilmH * 3 / 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  Work w = {};
  w.todo = xQueueCreate(3, sizeof(Turn)); w.idle = xQueueCreate(3, sizeof(Turn)); w.over = xSemaphoreCreateBinary();
  Mov::Pic *pics = (Mov::Pic *)ps(most * sizeof(Mov::Pic));
  int16_t *pcm = (int16_t *)ps(voice * 2);
  out.mov = (uint8_t *)ps(cap);
  out.small = (uint8_t *)ps((size_t)kSmallMost * 128 * 64 * 2);
  out.smallMs = (uint32_t *)ps(kSmallMost * 4);
  if (!one || !yuv[0] || !yuv[1] || !was || !w.todo || !w.idle || !w.over || !pics || !pcm || !out.mov) why = "no memory for the film";
  else if (esp_h264_enc_sw_new(&cfg, &enc) != ESP_H264_ERR_OK || esp_h264_enc_open(enc) != ESP_H264_ERR_OK) why = "the encoder does not start";
  if (!why) {
    static Mov mov;
    mov.begin(out.mov, cap, pics, most, kFilmW, kFilmH);
    for (const uint32_t t = millis(); millis() - t < 800;) { camera_fb_t *fb = esp_camera_fb_get(); if (fb) esp_camera_fb_return(fb); else delay(5); }   // the exposure settles
    w.enc = enc; w.mov = &mov; w.one = one; w.room = room;
    for (uint8_t *b : yuv) { const Turn t = {b, 0}; xQueueSend(w.idle, &t, 0); }
    const bool runs = xTaskCreatePinnedToCore(encode, "encode", 32 * 1024, &w, 2, nullptr, 1) == pdPASS;
    if (!runs) why = "no memory for the encoder's task";
    bool first = true;
    soundTape(pcm, voice);
    const uint32_t t0 = millis();
    uint32_t smallAt = 0;
    while (!why && millis() - t0 < length && !w.full) {
      Turn t;
      if (xQueueReceive(w.idle, &t, pdMS_TO_TICKS(3000)) != pdTRUE) { why = "the encoder stands still"; break; }
      camera_fb_t *fb = esp_camera_fb_get();
      if (!fb) why = "no picture from the camera";
      if (!fb || fb->len < 320 * 240 * 2) { if (fb) esp_camera_fb_return(fb); xQueueSend(w.idle, &t, 0); continue; }
      t.ms = millis() - t0;
      scale(fb->buf, t.yuv);
      if (out.small && out.smallMs && out.smalls < kSmallMost && t.ms >= smallAt) {
        shrink(fb->buf, (uint16_t *)(out.small + (size_t)out.smalls * 128 * 64 * 2));
        out.smallMs[out.smalls++] = t.ms;
        smallAt = t.ms + every - 20;
      }
      esp_camera_fb_return(fb);
      calm(t.yuv, was, first);
      first = false;
      xQueueSend(w.todo, &t, portMAX_DELAY);
      if (w.failed) why = "the encoder failed";
    }
    if (runs) { const Turn stop = {nullptr, 0}; xQueueSend(w.todo, &stop, portMAX_DELAY); xSemaphoreTake(w.over, portMAX_DELAY); }
    out.encUs = w.us;
    const uint32_t ended = millis() - t0;
    const size_t samples = soundTapeStop();
    out.pics = mov.count();
    out.ms = ended;
    if (!why) {
      soundLoud(pcm, samples);
      out.movN = mov.end(pcm, samples, 16000, ended);
      if (!out.movN) why = "the film did not come out";
    }
  }
  if (enc) { esp_h264_enc_close(enc); esp_h264_enc_del(enc); }
  if (w.todo) vQueueDelete(w.todo);
  if (w.idle) vQueueDelete(w.idle);
  if (w.over) vSemaphoreDelete(w.over);
  heap_caps_free(one); heap_caps_free(yuv[0]); heap_caps_free(yuv[1]); heap_caps_free(was); heap_caps_free(pics); heap_caps_free(pcm);
  if (why) { heap_caps_free(out.mov); out.mov = nullptr; }
  else { uint8_t *fit = (uint8_t *)heap_caps_realloc(out.mov, out.movN, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); if (fit) out.mov = fit; }
  return why;
}
