#pragma once
// The faces of a photo and a print of each. In the camera's task; half a second to a second and a half.
#include <stddef.h>
#include <stdint.h>
// lnk::FACES, to be freed with heap_caps_free; nullptr: no memory or no picture. ms: how long it took.
uint8_t *facesOf(const uint8_t *jpeg, size_t n, int width, int height, size_t &len, int &found, uint32_t &ms);
