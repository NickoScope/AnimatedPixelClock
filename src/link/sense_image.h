#pragma once
// ============================================================
// sense_image.h - the XIAO's firmware, in a partition of its own
// ============================================================
// The panel keeps it to give to the XIAO by the wire (link.cpp). It used to lie inside the panel's own firmware,
// twice 2 MB of the two programs; now in the partition "sense", and comes by the same /update, in a file that begins
// with it (firmware-full.bin: this image, then the panel's firmware) or is nothing but it (xiao/dist/xiao.img).
#include <stddef.h>
#include <stdint.h>
#if defined(XIAO_LINK_ENABLED)
// What tools/link/xiao_build.py puts before the packed firmware. crc: CRC-32 of the packed bytes.
struct SenseImage { char magic[8]; uint32_t size, packed; uint8_t sha256[32], build[8]; uint32_t crc; uint8_t zero[4]; };
static_assert(sizeof(SenseImage) == 64, "xiao_build.py writes 64 bytes");

const SenseImage *senseImage();                                   // nullptr: none, or a broken one
bool senseImageRead(uint32_t at, uint8_t *to, size_t n);          // of the packed bytes

// An upload, a chunk at a time.
bool        senseUploadIs(const uint8_t *p, size_t n);            // does the file begin with an image; if so it is begun
size_t      senseUploadTake(const uint8_t *p, size_t n);          // how many bytes were the image's; the rest is what follows it
bool        senseUploadGoing();                                   // it has not all come yet
const char *senseUploadError();                                   // nullptr: none
#endif
