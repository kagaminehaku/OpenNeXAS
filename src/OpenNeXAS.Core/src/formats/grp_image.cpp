#include "grp_image.h"
#include <cstring>

namespace nexas {

static uint16_t read_u16(const uint8_t* p) {
    return p[0] | (p[1] << 8);
}

static uint32_t read_u32(const uint8_t* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24);
}

static int32_t read_i32(const uint8_t* p) {
    return (int32_t)read_u32(p);
}

// LsbBitStream for GRP v2/v3 decompression
class LsbBitStream {
public:
    LsbBitStream(const uint8_t* data, size_t size)
        : data_(data), size_(size), pos_(0), bits_(0), cached_(0) {}

    int get_bit() {
        if (cached_ == 0) {
            if (pos_ >= size_) return -1;
            bits_ = data_[pos_++];
            cached_ = 8;
        }
        int bit = bits_ & 1;
        bits_ >>= 1;
        --cached_;
        return bit;
    }

private:
    const uint8_t* data_;
    size_t size_;
    size_t pos_;
    uint32_t bits_;
    int cached_;
};

GrpImage* grp_decode(const uint8_t* data, size_t size) {
    if (size < 0x11) return nullptr;

    // Check "GR" signature
    if (data[0] != 'G' || data[1] != 'R') return nullptr;

    int version = data[2] - '0';
    if (version < 1 || version > 3) return nullptr;

    int bpp = read_u16(data + 3);
    uint32_t width = read_u32(data + 5);
    uint32_t height = read_u32(data + 9);

    if (width == 0 || height == 0 || width > 16384 || height > 16384) return nullptr;
    if (bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) return nullptr;

    int unpacked_size;
    if (version > 1) {
        if (size < 0x11) return nullptr;
        unpacked_size = read_i32(data + 0xD);
    } else {
        unpacked_size = (int)width * (int)height * bpp / 8 + (bpp == 8 ? 0x300 : 0);
    }

    if (unpacked_size <= 0) return nullptr;

    auto img = new GrpImage();
    img->width = width;
    img->height = height;
    img->bpp = bpp;
    img->version = version;
    img->pixels.resize(unpacked_size);

    if (version < 2) {
        // Version 1: raw data after 0xD header
        size_t data_offset = 0xD;
        size_t copy_size = std::min(size - data_offset, (size_t)unpacked_size);
        std::memcpy(img->pixels.data(), data + data_offset, copy_size);
    } else {
        // Version 2/3: LZ-like compression with bit control stream
        size_t pos = 0x11;
        if (pos + 4 > size) { delete img; return nullptr; }

        int32_t ctl_bits = read_i32(data + pos); pos += 4;
        int32_t ctl_length = (ctl_bits + 7) / 8;

        if (pos + ctl_length > size) { delete img; return nullptr; }

        const uint8_t* ctl_bytes = data + pos;
        pos += ctl_length;
        pos += 4; // skip u32

        LsbBitStream bits(ctl_bytes, ctl_length);

        int count_bits = version > 2 ? 3 : 5;
        int count_mask = ~(-1 << count_bits);

        size_t dst = 0;
        auto& output = img->pixels;

        while (dst < (size_t)unpacked_size) {
            int bit = bits.get_bit();
            if (bit < 0) break;

            if (bit == 0) {
                if (pos >= size) break;
                output[dst++] = data[pos++];
            } else {
                if (pos + 1 >= size) break;
                uint16_t v = read_u16(data + pos); pos += 2;
                int count = (v & count_mask) + 1;
                int offset = (v >> count_bits) + 1;

                for (int j = 0; j < count && dst < (size_t)unpacked_size; ++j) {
                    size_t src_pos = dst - offset;
                    if (src_pos < (size_t)unpacked_size) {
                        output[dst] = output[src_pos];
                    }
                    ++dst;
                }
            }
        }
    }

    // Extract palette for 8bpp images
    if (bpp == 8 && unpacked_size >= 0x300) {
        img->palette.resize(0x300);
        std::memcpy(img->palette.data(),
                     img->pixels.data() + unpacked_size - 0x300, 0x300);
    }

    return img;
}

void grp_free(GrpImage* img) {
    delete img;
}

std::vector<uint8_t> grp_to_bgra(const GrpImage& img) {
    uint32_t pixel_count = img.width * img.height;
    std::vector<uint8_t> bgra(pixel_count * 4);

    switch (img.bpp) {
        case 32: {
            // Already BGR32, just copy with alpha=0xFF
            for (uint32_t i = 0; i < pixel_count && i * 4 + 3 < img.pixels.size(); ++i) {
                bgra[i * 4 + 0] = img.pixels[i * 4 + 0]; // B
                bgra[i * 4 + 1] = img.pixels[i * 4 + 1]; // G
                bgra[i * 4 + 2] = img.pixels[i * 4 + 2]; // R
                bgra[i * 4 + 3] = img.pixels[i * 4 + 3]; // A (or padding)
            }
            break;
        }
        case 24: {
            for (uint32_t i = 0; i < pixel_count && i * 3 + 2 < img.pixels.size(); ++i) {
                bgra[i * 4 + 0] = img.pixels[i * 3 + 0]; // B
                bgra[i * 4 + 1] = img.pixels[i * 3 + 1]; // G
                bgra[i * 4 + 2] = img.pixels[i * 3 + 2]; // R
                bgra[i * 4 + 3] = 0xFF;
            }
            break;
        }
        case 16: {
            // BGR555 or BGR565
            for (uint32_t i = 0; i < pixel_count && i * 2 + 1 < img.pixels.size(); ++i) {
                uint16_t pixel = read_u16(&img.pixels[i * 2]);
                if (img.version == 2) {
                    // BGR565
                    bgra[i * 4 + 0] = (uint8_t)((pixel & 0x001F) << 3);         // B
                    bgra[i * 4 + 1] = (uint8_t)(((pixel & 0x07E0) >> 5) << 2);  // G
                    bgra[i * 4 + 2] = (uint8_t)(((pixel & 0xF800) >> 11) << 3); // R
                } else {
                    // BGR555
                    bgra[i * 4 + 0] = (uint8_t)((pixel & 0x001F) << 3);         // B
                    bgra[i * 4 + 1] = (uint8_t)(((pixel & 0x03E0) >> 5) << 3);  // G
                    bgra[i * 4 + 2] = (uint8_t)(((pixel & 0x7C00) >> 10) << 3); // R
                }
                bgra[i * 4 + 3] = 0xFF;
            }
            break;
        }
        case 8: {
            if (img.palette.size() < 0x300) break;
            for (uint32_t i = 0; i < pixel_count && i < img.pixels.size(); ++i) {
                uint8_t idx = img.pixels[i];
                bgra[i * 4 + 0] = img.palette[idx * 3 + 2]; // B (palette is RGB)
                bgra[i * 4 + 1] = img.palette[idx * 3 + 1]; // G
                bgra[i * 4 + 2] = img.palette[idx * 3 + 0]; // R
                bgra[i * 4 + 3] = 0xFF;
            }
            break;
        }
    }
    return bgra;
}

} // namespace nexas
