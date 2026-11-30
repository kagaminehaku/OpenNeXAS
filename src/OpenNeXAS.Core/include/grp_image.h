#pragma once

#include <cstdint>
#include <vector>

namespace nexas {

struct GrpImage {
    uint32_t width;
    uint32_t height;
    int bpp;         // 8, 16, 24, or 32
    int version;     // 1, 2, or 3
    std::vector<uint8_t> pixels;    // raw pixel data (BGR order)
    std::vector<uint8_t> palette;   // 256*3 bytes for 8bpp, empty otherwise
};

// Try to decode a GRP image from raw data. Returns nullptr on failure.
struct GrpImage* grp_decode(const uint8_t* data, size_t size);
void grp_free(GrpImage* img);

// Convert GRP pixel data to 32-bit BGRA for display
std::vector<uint8_t> grp_to_bgra(const GrpImage& img);

} // namespace nexas
