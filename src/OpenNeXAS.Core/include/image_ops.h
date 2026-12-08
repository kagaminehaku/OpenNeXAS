#pragma once

#include "scene.h"

#include <cstdint>
#include <vector>

namespace nexas {

// Pixel size from a PNG, BMP or GRP header; false when the format is not recognised.
bool image_size(const uint8_t* data, size_t size, int& width, int& height);

// Uncompressed 24-bit BMP with pure black (0,0,0) as the transparent colour (background
// patches) → premultiplied BGRA, top row first. Empty when the data is not such a BMP.
std::vector<uint8_t> decode_keyed_bmp(const uint8_t* data, size_t size, int& width, int& height);

// The exe's draw modes (0x517040 and the ps.1.0 shaders in まじこい.exe) applied in place to
// premultiplied BGRA pixels; flips mirror the whole image.
//   darken  vertex colour (a,a,a), a = v1 %            → rgb × v1 %
//   whiten  "sub r1, c0, t0 / mul r0, c1, r1 / add r0, t0, r0" → rgb + (1 − rgb) × v1 %
//   grey    "dp3 r0.rgb, t0, (0.299, 0.587, 0.114)"
//   tinted grey  grey × colour;  multiply  rgb × colour;  add  rgb + colour
// Applies a raw w*h 8-bit grayscale .fil mask (or 8/24-bit grayscale BMP mask) as the alpha
// channel of premultiplied BGRA pixels.
void apply_mask(uint8_t* bgra, int width, int height, int stride, const uint8_t* mask, size_t mask_size);

void apply_effect(uint8_t* bgra, int width, int height, int stride, const ImageEffect& effect);

} // namespace nexas
