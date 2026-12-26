// See faces.h. The models are Espressif's (esp-dl, in the Arduino core): MSR01 and MNP01 find a face and its five
// points, FaceRecognition112V1S8 turns it upright and makes 512 numbers of it. Nothing is kept here: whose face it
// is, the panel knows (src/link/faces_db.h).
#include "faces.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_jpg_decode.h>
#include "face_recognition_112_v1_s8.hpp"
#include "human_face_detect_mnp01.hpp"
#include "human_face_detect_msr01.hpp"
#include "link_proto.h"

namespace {
struct Pic { const uint8_t *jpeg; size_t n; uint8_t *p; int w, h; };
size_t feed(void *arg, size_t at, uint8_t *to, size_t n) {
  const Pic *j = (const Pic *)arg;
  if (at >= j->n) return 0;
  if (n > j->n - at) n = j->n - at;
  if (to) memcpy(to, j->jpeg + at, n);
  return n;
}
bool store(void *arg, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t *d) {
  Pic *j = (Pic *)arg;
  if (!d) return true;
  for (int r = 0; r < h; r++) for (int c = 0; c < w; c++, d += 3) {
    if (x + c >= j->w || y + r >= j->h) continue;
    uint8_t *q = j->p + ((y + r) * j->w + x + c) * 3;
    q[0] = d[2]; q[1] = d[1]; q[2] = d[0];                      // the models were taught on blue first
  }
  return true;
}
}  // namespace

uint8_t *facesOf(const uint8_t *jpeg, size_t n, int width, int height, size_t &len, int &found, uint32_t &ms) {
  const uint32_t t0 = millis();
  const int by = width > 1024 ? 4 : 2;
  Pic pic = {jpeg, n, nullptr, width / by, height / by};
  pic.p = (uint8_t *)heap_caps_aligned_calloc(16, 1, (size_t)pic.w * pic.h * 3, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  uint8_t *out = nullptr;
  found = 0;
  if (pic.p && esp_jpg_decode(n, by == 4 ? JPG_SCALE_4X : JPG_SCALE_2X, feed, store, &pic) == ESP_OK) {
    // A dark room: the picture is lit up first, or no face is found in it.
    uint32_t sum = 0;
    const size_t bytes = (size_t)pic.w * pic.h * 3;
    for (size_t i = 0; i < bytes; i += 16) sum += pic.p[i];
    const uint32_t mean = max<uint32_t>(sum / (bytes / 16), 1);
    if (mean < 80) {
      const uint32_t up = min<uint32_t>(110 * 256 / mean, 1024);
      for (size_t i = 0; i < bytes; i++) pic.p[i] = (uint8_t)min<uint32_t>(pic.p[i] * up >> 8, 255);
    }
    // The rough look is at the picture made smaller, twice: at 0.3 it sees the near faces, at 0.5 the far ones. At 0.2,
    // as Espressif's example has it for a face in front of the lens, it found none of this camera's wide view.
    HumanFaceDetectMSR01 near(0.1F, 0.5F, 10, 0.3F), far(0.1F, 0.5F, 10, 0.5F);
    HumanFaceDetectMNP01 fine(0.5F, 0.3F, lnk::kFacesMost);
    std::list<dl::detect::result_t> maybe = near.infer(pic.p, {pic.h, pic.w, 3});
    std::list<dl::detect::result_t> &more = far.infer(pic.p, {pic.h, pic.w, 3});
    maybe.insert(maybe.end(), more.begin(), more.end());
    std::list<dl::detect::result_t> &faces = fine.infer(pic.p, {pic.h, pic.w, 3}, maybe);
    out = (uint8_t *)heap_caps_calloc(1, sizeof(lnk::FacesHead) + lnk::kFacesMost * sizeof(lnk::Face), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (out) {
      static FaceRecognition112V1S8 *who = nullptr;             // a megabyte of weights in flash, its tables made once
      lnk::Face *f = (lnk::Face *)(out + sizeof(lnk::FacesHead));
      dl::Tensor<uint8_t> t;
      t.set_element(pic.p).set_shape({pic.h, pic.w, 3}).set_auto_free(false);
      for (dl::detect::result_t &r : faces) {
        if (found >= lnk::kFacesMost || r.box.size() < 4 || r.keypoint.size() < 10) continue;
        if (!who) who = new FaceRecognition112V1S8();
        lnk::Face &x = f[found];
        for (int k = 0; k < 4; k++) x.box[k] = (int16_t)constrain(r.box[k] * 1000 / (k & 1 ? pic.h : pic.w), 0, 1000);
        x.score = (uint8_t)constrain(r.score * 100, 0.0f, 100.0f);
        std::vector<int> points = r.keypoint;
        who->recognize(t, points);
        dl::Tensor<float> &e = who->get_face_emb(-1);
        if (!e.element || e.get_size() < lnk::kFaceDim) continue;
        float most = 0;
        for (int i = 0; i < lnk::kFaceDim; i++) most = max(most, fabsf(e.element[i]));
        if (most <= 0) continue;
        for (int i = 0; i < lnk::kFaceDim; i++) x.print[i] = (int8_t)lroundf(e.element[i] * 127 / most);
        found++;
      }
      lnk::FacesHead h = {{'F', 'A', 'C', '1'}, (uint8_t)found, 0, lnk::kFaceDim};
      memcpy(out, &h, sizeof h);
      len = sizeof h + found * sizeof(lnk::Face);
    }
  }
  heap_caps_free(pic.p);
  ms = millis() - t0;
  return out;
}
