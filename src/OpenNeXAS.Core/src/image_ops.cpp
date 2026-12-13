#include "image_ops.h"
#include "grp_image.h"

#include <algorithm>
#include <cstring>

namespace nexas {

static uint32_t be32(const uint8_t* p) { return (p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
static int32_t le32(const uint8_t* p) {
    return static_cast<int32_t>(p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24));
}
static int16_t le16(const uint8_t* p) { return static_cast<int16_t>(p[0] | (p[1] << 8)); }

bool image_size(const uint8_t* data, size_t size, int& width, int& height) {
    static const uint8_t png[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    if (size >= 24 && memcmp(data, png, 8) == 0) {
        width = static_cast<int>(be32(data + 16));
        height = static_cast<int>(be32(data + 20));
        return true;
    }
    if (size >= 26 && data[0] == 'B' && data[1] == 'M') {
        width = le32(data + 18);
        height = std::abs(le32(data + 22));
        return true;
    }
    if (GrpImage* grp = grp_decode(data, size)) {
        width = static_cast<int>(grp->width);
        height = static_cast<int>(grp->height);
        grp_free(grp);
        return true;
    }
    return false;
}

std::vector<uint8_t> decode_keyed_bmp(const uint8_t* data, size_t size, int& width, int& height) {
    if (size < 54 || data[0] != 'B' || data[1] != 'M') return {};
    int offset = le32(data + 10);
    width = le32(data + 18);
    int h = le32(data + 22);
    if (le16(data + 28) != 24 || le32(data + 30) != 0 || width <= 0 || h == 0) return {};

    bool bottom_up = h > 0;
    height = std::abs(h);
    size_t src_stride = (static_cast<size_t>(width) * 3 + 3) & ~static_cast<size_t>(3);
    if (offset < 0 || offset + src_stride * height > size) return {};

    std::vector<uint8_t> out(static_cast<size_t>(width) * height * 4);
    for (int y = 0; y < height; ++y) {
        const uint8_t* src = data + offset + (bottom_up ? height - 1 - y : y) * src_stride;
        uint8_t* dst = out.data() + static_cast<size_t>(y) * width * 4;
        for (int x = 0; x < width; ++x, src += 3, dst += 4) {
            bool clear = (src[0] | src[1] | src[2]) == 0;
            dst[0] = src[0];
            dst[1] = src[1];
            dst[2] = src[2];
            dst[3] = clear ? 0 : 255;
        }
    }
    return out;
}

static void recolour_row(uint8_t* row, int width, const ImageEffect& effect) {
    int kind = effect.kind();
    if (kind == 0) return;
    double k = std::clamp(effect.v1, 0, 255) / 100.0;
    int cr, cg, cb;
    switch (kind) {
    case 3: cr = 0xff; cg = 0xf0; cb = 0xc8; break;
    case 5: cr = 0xff; cg = 0; cb = 0; break;
    case 6: cr = 0; cg = 0xff; cb = 0; break;
    case 7: cr = 0; cg = 0; cb = 0xff; break;
    default: cr = effect.v1 & 0xff; cg = effect.v2 & 0xff; cb = effect.v3 & 0xff; break;
    }

    for (int x = 0; x < width; ++x, row += 4) {
        int b = row[0], g = row[1], r = row[2], a = row[3];
        if (a == 0) continue;
        switch (kind) {
        case 1: // darken
            r = static_cast<int>(r * k); g = static_cast<int>(g * k); b = static_cast<int>(b * k);
            break;
        case 2: // whiten (premultiplied: white for this pixel is its alpha)
            r += static_cast<int>((a - r) * k); g += static_cast<int>((a - g) * k); b += static_cast<int>((a - b) * k);
            break;
        case 3: case 5: case 6: case 7: case 8: { // grey × colour
            int grey = static_cast<int>(0.299 * r + 0.587 * g + 0.114 * b);
            r = grey * cr / 255; g = grey * cg / 255; b = grey * cb / 255;
            break;
        }
        case 4: // grey: blit flag 2, pixel shader dp3 with (0.299, 0.587, 0.114) (0x632d18)
            r = g = b = static_cast<int>(0.299 * r + 0.587 * g + 0.114 * b);
            break;
        case 9: // multiply: blit flag 0x400, the colour as the vertices' diffuse (0x517b17)
            r = r * cr / 255; g = g * cg / 255; b = b * cb / 255;
            break;
        case 10: // add: blit flag 0x800, the colour as the vertices' specular (0x517bd7); scaled by
                 // alpha, as the pixels are premultiplied
            r += cr * a / 255; g += cg * a / 255; b += cb * a / 255;
            break;
        case 11: // negative: blit flag 0x8000, a white quad over it with INVDESTCOLOR / ZERO (0x517c58)
            r = a - r; g = a - g; b = a - b;
            break;
        default:
            break;
        }
        row[0] = static_cast<uint8_t>(std::clamp(b, 0, a));
        row[1] = static_cast<uint8_t>(std::clamp(g, 0, a));
        row[2] = static_cast<uint8_t>(std::clamp(r, 0, a));
    }
}

void apply_mask(uint8_t* bgra, int width, int height, int stride, const uint8_t* mask, size_t mask_size) {
    if (!bgra || !mask || width <= 0 || height <= 0) return;
    const size_t pixels = static_cast<size_t>(width) * height;
    if (mask_size == pixels) {
        // Parfait stand .fil masks are edge-only anti-aliasing masks (no 255 bytes, sparse <25%
        // non-zero): source RGB is already premultiplied against black on edge pixels, non-black
        // pixels with fil == 0 are opaque body, and black (0,0,0) pixels with fil == 0 are clear.
        // Full-alpha .fil masks (Aozora stands, Parfait UI *-msk.fil) cover every opaque pixel.
        bool has_255 = std::memchr(mask, 255, pixels) != nullptr;
        size_t non_zero = 0;
        if (!has_255) {
            for (size_t i = 0; i < pixels; ++i)
                if (mask[i] != 0) ++non_zero;
        }
        if (!has_255 && non_zero * 4 < pixels) {
            for (int y = 0; y < height; ++y) {
                uint8_t* row = bgra + static_cast<size_t>(y) * stride;
                const uint8_t* mrow = mask + static_cast<size_t>(y) * width;
                for (int x = 0; x < width; ++x, row += 4) {
                    uint8_t f = mrow[x];
                    if (f > 0) {
                        row[0] = std::min(row[0], f);
                        row[1] = std::min(row[1], f);
                        row[2] = std::min(row[2], f);
                        row[3] = f;
                    } else if ((row[0] | row[1] | row[2]) == 0) {
                        row[3] = 0;
                    }
                }
            }
            return;
        }
        for (int y = 0; y < height; ++y) {
            uint8_t* row = bgra + static_cast<size_t>(y) * stride;
            const uint8_t* mrow = mask + static_cast<size_t>(y) * width;
            for (int x = 0; x < width; ++x, row += 4) {
                int a = mrow[x];
                row[0] = static_cast<uint8_t>(row[0] * a / 255);
                row[1] = static_cast<uint8_t>(row[1] * a / 255);
                row[2] = static_cast<uint8_t>(row[2] * a / 255);
                row[3] = static_cast<uint8_t>(row[3] * a / 255);
            }
        }
        return;
    }
    // 8-bit or 24-bit grayscale BMP mask (*-msk.bmp)
    if (mask_size >= 54 && mask[0] == 'B' && mask[1] == 'M') {
        int off = le32(mask + 10);
        int dib = le32(mask + 14);
        int mw = le32(mask + 18);
        int mh = le32(mask + 22);
        int bpp = le16(mask + 28);
        if (mw != width || std::abs(mh) != height || le32(mask + 30) != 0 || off < 0) return;
        bool bottom_up = mh > 0;
        if (bpp == 8) {
            size_t mstride = (static_cast<size_t>(width) + 3) & ~static_cast<size_t>(3);
            if (static_cast<size_t>(off) + mstride * height > mask_size) return;
            size_t pal_off = 14 + static_cast<size_t>(dib);
            bool has_pal = pal_off + 256 * 4 <= static_cast<size_t>(off);
            for (int y = 0; y < height; ++y) {
                uint8_t* row = bgra + static_cast<size_t>(y) * stride;
                const uint8_t* mrow = mask + off + (bottom_up ? height - 1 - y : y) * mstride;
                for (int x = 0; x < width; ++x, row += 4) {
                    int idx = mrow[x];
                    int a = has_pal ? mask[pal_off + idx * 4] : idx;
                    row[0] = static_cast<uint8_t>(row[0] * a / 255);
                    row[1] = static_cast<uint8_t>(row[1] * a / 255);
                    row[2] = static_cast<uint8_t>(row[2] * a / 255);
                    row[3] = static_cast<uint8_t>(row[3] * a / 255);
                }
            }
        } else if (bpp == 24) {
            size_t mstride = (static_cast<size_t>(width) * 3 + 3) & ~static_cast<size_t>(3);
            if (static_cast<size_t>(off) + mstride * height > mask_size) return;
            for (int y = 0; y < height; ++y) {
                uint8_t* row = bgra + static_cast<size_t>(y) * stride;
                const uint8_t* mrow = mask + off + (bottom_up ? height - 1 - y : y) * mstride;
                for (int x = 0; x < width; ++x, row += 4) {
                    int a = mrow[x * 3];
                    row[0] = static_cast<uint8_t>(row[0] * a / 255);
                    row[1] = static_cast<uint8_t>(row[1] * a / 255);
                    row[2] = static_cast<uint8_t>(row[2] * a / 255);
                    row[3] = static_cast<uint8_t>(row[3] * a / 255);
                }
            }
        }
    }
}

void apply_effect(uint8_t* bgra, int width, int height, int stride, const ImageEffect& effect) {
    if (!bgra || width <= 0 || height <= 0) return;
    int kind = effect.kind();
    if (kind == ImageEffect::ParfaitBlur) {
        // Parfait CVisual_LoadAndBlend_0042a720 case 10: 5 passes of 3x3 blur (0x437560).
        std::vector<uint8_t> tmp(static_cast<size_t>(height) * stride);
        for (int pass = 0; pass < 5; ++pass) {
            for (int y = 0; y < height; ++y) {
                uint8_t* dst = tmp.data() + static_cast<size_t>(y) * stride;
                int y0 = std::max(0, y - 1), y1 = std::min(height - 1, y + 1);
                for (int x = 0; x < width; ++x) {
                    int x0 = std::max(0, x - 1), x1 = std::min(width - 1, x + 1);
                    int sb = 0, sg = 0, sr = 0, sa = 0, cnt = 0;
                    for (int sy = y0; sy <= y1; ++sy) {
                        const uint8_t* srow = bgra + static_cast<size_t>(sy) * stride;
                        for (int sx = x0; sx <= x1; ++sx) {
                            const uint8_t* p = srow + sx * 4;
                            sb += p[0], sg += p[1], sr += p[2], sa += p[3], ++cnt;
                        }
                    }
                    dst[x * 4 + 0] = static_cast<uint8_t>(sb / cnt);
                    dst[x * 4 + 1] = static_cast<uint8_t>(sg / cnt);
                    dst[x * 4 + 2] = static_cast<uint8_t>(sr / cnt);
                    dst[x * 4 + 3] = static_cast<uint8_t>(sa / cnt);
                }
            }
            std::memcpy(bgra, tmp.data(), tmp.size());
        }
    } else if (kind == ImageEffect::ParfaitDusk) {
        // Parfait CVisual_LoadAndBlend_0042a720 case 0xb: grey x colourised dusk vignette:
        // y 100..499 tinted (0xc8,0xc0,0xc0); y 36..99 & 500..563 fade over 64 rows; outside = black.
        for (int y = 0; y < height; ++y) {
            uint8_t* row = bgra + static_cast<size_t>(y) * stride;
            int cr = 0, cg = 0, cb = 0;
            if (y >= 100 && y < 500) {
                cr = 0xc8, cg = 0xc0, cb = 0xc0;
            } else if (y >= 36 && y < 100) {
                int k = 99 - y;
                cr = 0xc8 - (200 * k) / 64;
                cg = cb = 0xc0 - (192 * k) / 64;
            } else if (y >= 500 && y < 564) {
                int k = y - 500;
                cr = 0xc8 - (200 * k) / 64;
                cg = cb = 0xc0 - (192 * k) / 64;
            }
            for (int x = 0; x < width; ++x, row += 4) {
                int b = row[0], g = row[1], r = row[2], a = row[3];
                if (a == 0) continue;
                int grey = static_cast<int>(0.299 * r + 0.587 * g + 0.114 * b);
                row[0] = static_cast<uint8_t>(std::clamp(grey * cb / 255, 0, a));
                row[1] = static_cast<uint8_t>(std::clamp(grey * cg / 255, 0, a));
                row[2] = static_cast<uint8_t>(std::clamp(grey * cr / 255, 0, a));
            }
        }
    }
    for (int y = 0; y < height; ++y) {
        uint8_t* row = bgra + static_cast<size_t>(y) * stride;
        if (kind != ImageEffect::ParfaitBlur && kind != ImageEffect::ParfaitDusk && kind != ImageEffect::AozoraZoom)
            recolour_row(row, width, effect);
        if (effect.flip_x()) {
            auto* px = reinterpret_cast<uint32_t*>(row);
            std::reverse(px, px + width);
        }
    }
    if (effect.flip_y()) {
        std::vector<uint8_t> tmp(static_cast<size_t>(width) * 4);
        for (int y = 0; y < height / 2; ++y) {
            uint8_t* a = bgra + static_cast<size_t>(y) * stride;
            uint8_t* b = bgra + static_cast<size_t>(height - 1 - y) * stride;
            memcpy(tmp.data(), a, tmp.size());
            memcpy(a, b, tmp.size());
            memcpy(b, tmp.data(), tmp.size());
        }
    }
}

} // namespace nexas
