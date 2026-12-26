#pragma once
// ============================================================
// faces_db.h - whose face it is: prints of faces under names
// ============================================================
// The Sense finds the faces of a photo and makes a print of each, 512 numbers;
// it keeps none. Here they are compared with those the owner gave names to.
// The file is these records one after another, /agent/faces.bin on the card.
// No Arduino here: tools/link/link_test.cpp tries it.
#include <math.h>
#include <stdint.h>
#include <string.h>

const int   kFaceDim = 512, kFaceMost = 240, kFaceOfOne = 9;
const float kFaceSure = 0.55f, kFaceLike = 0.45f;      // the library's own threshold is the first; the second is ours

struct FaceRecord {
  char     magic[4];                                   // "FCE1"
  char     name[44];
  uint32_t day;                                        // 20261226
  int8_t   print[kFaceDim];
};
struct FaceMatch { const char *name; float like; };    // nullptr: nobody is near

class FacesDb {
public:
  // mem: room for kFaceMost records.
  void begin(FaceRecord *mem) { r_ = mem; }
  int  load(const uint8_t *p, size_t n) {
    n_ = 0;
    for (; r_ && n >= sizeof(FaceRecord) && n_ < kFaceMost; p += sizeof(FaceRecord), n -= sizeof(FaceRecord)) {
      memcpy(&r_[n_], p, sizeof(FaceRecord));
      r_[n_].name[sizeof r_[n_].name - 1] = 0;
      if (!memcmp(r_[n_].magic, "FCE1", 4) && r_[n_].name[0]) n_++;
    }
    return n_;
  }
  const uint8_t *data() const { return (const uint8_t *)r_; }
  size_t size() const { return (size_t)n_ * sizeof(FaceRecord); }
  int count() const { return n_; }
  const FaceRecord &at(int i) const { return r_[i]; }

  // One more print of that person; the oldest of nine makes room.
  bool add(const char *name, uint32_t day, const int8_t *print) {
    if (!r_ || !name[0] || strlen(name) >= sizeof r_[0].name) return false;
    int of = 0, first = -1;
    for (int i = 0; i < n_; i++) if (!strcmp(r_[i].name, name)) { of++; if (first < 0) first = i; }
    if (of >= kFaceOfOne) drop(first);
    if (n_ >= kFaceMost) return false;
    FaceRecord &x = r_[n_++];
    memset(&x, 0, sizeof x);
    memcpy(x.magic, "FCE1", 4);
    strcpy(x.name, name);
    x.day = day;
    memcpy(x.print, print, kFaceDim);
    return true;
  }
  int forget(const char *name) {
    int k = 0;
    for (int i = n_ - 1; i >= 0; i--) if (!strcmp(r_[i].name, name)) { drop(i); k++; }
    return k;
  }
  FaceMatch who(const int8_t *print) const {
    FaceMatch m = {nullptr, 0};
    for (int i = 0; i < n_; i++) { const float s = like(r_[i].print, print); if (s > m.like) { m.like = s; m.name = r_[i].name; } }
    return m;
  }
  static float like(const int8_t *a, const int8_t *b) {
    int32_t ab = 0, aa = 0, bb = 0;
    for (int i = 0; i < kFaceDim; i++) { ab += a[i] * b[i]; aa += a[i] * a[i]; bb += b[i] * b[i]; }
    return aa && bb ? (float)ab / sqrtf((float)aa * (float)bb) : 0;
  }

private:
  void drop(int i) { memmove(&r_[i], &r_[i + 1], (size_t)(n_ - i - 1) * sizeof(FaceRecord)); n_--; }
  FaceRecord *r_ = nullptr;
  int n_ = 0;
};
