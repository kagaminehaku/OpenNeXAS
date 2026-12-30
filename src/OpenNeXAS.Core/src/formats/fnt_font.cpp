// .fnt: "FNT\0", then either the cell's width and height or, in the newer ones, "DATA VER-", 4 bytes, the font's name,
// width and height and 13 bytes; the size of the glyph table, its packed size, the table (zlib), the pixels as they are.
// A glyph of the table is x, y, width, height (int16), in the newer ones its advance and 2 bytes, and where its pixels
// start (uint32); a pixel is brightness and alpha. The glyphs stand in the order of Shift-JIS: 0x20-0x7e, 0xa0-0xdf, then
// 189 for each first byte 0x81-0x9f, 0xe0-0xef (the second from 0x40 on, 0x7f too).
// BALDR SKY's (2009) are older: "FNT" and a byte, 1, the number of glyphs, then for each glyph its top, width, height and
// where its pixels start (int32, 0: it has none), nothing packed. The one-byte letters have a row of 189 too.
#include "fnt_font.h"

#include <zlib.h>

#include <algorithm>
#include <cstring>

#include "text.h"

namespace nexas {
namespace {

constexpr int kKana = 95, kDouble = 159, kRow = 189;

uint32_t u32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }
int i16(const uint8_t* p) { return static_cast<int16_t>(p[0] | p[1] << 8); }

const std::unordered_map<char32_t, int>& glyph_numbers() {
    static const std::unordered_map<char32_t, int> numbers = [] {
        std::unordered_map<char32_t, int> m;
        auto put = [&](const std::string& code, int number) {
            const std::u32string c = utf8_to_utf32(sjis_to_utf8(code));
            if (c.size() == 1 && c[0] != 0xfffd) m.emplace(c[0], number);
        };
        for (int c = 0x20; c < 0x7f; ++c) put(std::string(1, static_cast<char>(c)), c - 0x20);
        for (int c = 0xa1; c < 0xe0; ++c) put(std::string(1, static_cast<char>(c)), c - 0xa0 + kKana);
        for (int row = 0; row < 47; ++row) {
            const char lead = static_cast<char>(row < 31 ? 0x81 + row : 0xe0 + row - 31);
            for (int t = 0x40; t < 0xfd; ++t)
                if (t != 0x7f) put({lead, static_cast<char>(t)}, kDouble + kRow * row + t - 0x40);
        }
        return m;
    }();
    return numbers;
}

void put_be(std::vector<uint8_t>& out, uint32_t v) {
    for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<uint8_t>(v >> s));
}

void put_chunk(std::vector<uint8_t>& out, const char* name, const std::vector<uint8_t>& body) {
    put_be(out, static_cast<uint32_t>(body.size()));
    const size_t from = out.size();
    out.insert(out.end(), name, name + 4);
    out.insert(out.end(), body.begin(), body.end());
    put_be(out, static_cast<uint32_t>(crc32(0, out.data() + from, static_cast<uInt>(out.size() - from))));
}

std::vector<uint8_t> png(const std::vector<uint8_t>& rgba, int w, int h) {
    std::vector<uint8_t> raw;
    raw.reserve(static_cast<size_t>(w * 4 + 1) * h);
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), rgba.begin() + static_cast<size_t>(y) * w * 4, rgba.begin() + static_cast<size_t>(y + 1) * w * 4);
    }
    uLongf size = compressBound(static_cast<uLong>(raw.size()));
    std::vector<uint8_t> packed(size);
    compress2(packed.data(), &size, raw.data(), static_cast<uLong>(raw.size()), 1);
    packed.resize(size);
    std::vector<uint8_t> out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'}, head;
    put_be(head, static_cast<uint32_t>(w));
    put_be(head, static_cast<uint32_t>(h));
    head.insert(head.end(), {8, 6, 0, 0, 0});
    put_chunk(out, "IHDR", head);
    put_chunk(out, "IDAT", packed);
    put_chunk(out, "IEND", {});
    return out;
}

} // namespace

// Dive1 0x6d2ef0: the glyphs of a font of BALDR SKY.
bool FntFont::read_plain() {
    const size_t count = u32(&data_[8]);
    if (u32(&data_[4]) != 1 || count == 0 || count > 1 << 16 || data_.size() < 12 + count * 16) return false;
    for (size_t i = 0; i < count; ++i) {
        const uint8_t* r = &data_[12 + i * 16];
        Glyph g{0, static_cast<int>(u32(r)), static_cast<int>(u32(r + 4)), static_cast<int>(u32(r + 8)), 0, u32(r + 12)};
        if (g.w < 0 || g.h < 0 || g.w > 1024 || g.h > 1024 || g.y < -1024 || g.y > 1024) return false;
        g.advance = g.w;
        if (g.pixels == 0 || g.pixels + static_cast<size_t>(g.w) * g.h * 2 > data_.size()) g.w = g.h = 0;
        glyphs_.push_back(g);
    }
    return plain_ = true;
}

std::unique_ptr<FntFont> FntFont::parse(std::vector<uint8_t> data) {
    if (data.size() < 20 || std::memcmp(data.data(), "FNT", 3) != 0) return nullptr;
    auto font = std::make_unique<FntFont>();
    font->data_ = std::move(data);
    if (font->read_plain()) return font;
    data = std::move(font->data_);
    if (data[3] != 0) return nullptr;
    size_t at = 4;
    const bool named = std::memcmp(data.data() + 4, "DATA VER-", 9) == 0;
    if (named) {
        at = 17;
        while (at < data.size() && data[at] != 0) ++at;
        ++at;
    }
    if (at + 29 > data.size()) return nullptr;
    font->width_ = static_cast<int>(u32(&data[at]));
    font->height_ = static_cast<int>(u32(&data[at + 4]));
    at += named ? 21 : 8;
    const size_t record = named ? 16 : 12, table_size = u32(&data[at]), packed = u32(&data[at + 4]);
    at += 8;
    if (table_size > 1 << 24 || packed > data.size() - at) return nullptr;
    std::vector<uint8_t> table(table_size);
    uLongf size = static_cast<uLongf>(table_size);
    if (uncompress(table.data(), &size, &data[at], static_cast<uLong>(packed)) != Z_OK) return nullptr;
    at += packed;
    for (size_t p = 0; p + record <= size; p += record) {
        const uint8_t* r = &table[p];
        const int number = static_cast<int>(font->glyphs_.size());
        Glyph g{i16(r), i16(r + 2), i16(r + 4), i16(r + 6), 0, at + u32(r + record - 4)};
        g.advance = named ? i16(r + 8) : number < kDouble ? font->width_ / 2 : font->width_;
        if (g.w < 0 || g.h < 0 || g.pixels + static_cast<size_t>(g.w) * g.h * 2 > data.size()) g.w = g.h = 0;
        font->glyphs_.push_back(g);
    }
    font->data_ = std::move(data);
    return font;
}

// Dive1 0x6d1f80 (the size) and 0x6d2760 (the letters): the box begins at the highest letter.
std::vector<FntFont::Placed> FntFont::place_plain(const std::string& text, int gap, Box& box) const {
    std::vector<Placed> placed;
    int x = 0, top = 100, bottom = -100;
    for (char32_t c : utf8_to_utf32(text)) {
        const auto it = glyph_numbers().find(c);
        if (it == glyph_numbers().end()) continue;
        // The one-byte letters have no gap between 0x7e and 0xa0 in the other fonts' count.
        const int number = it->second < kKana ? it->second : it->second < kDouble ? it->second + 1 : it->second + kRow - kDouble;
        if (number >= static_cast<int>(glyphs_.size())) continue;
        const Glyph& g = glyphs_[number];
        if (g.h > 0) {
            placed.push_back({&g, x + (c == U'、' || c == U'。' ? 0 : gap / 2), g.y});
            top = std::min(top, g.y), bottom = std::max(bottom, g.y + g.h);
        }
        x += g.advance + gap;
    }
    for (Placed& p : placed) p.y -= top;
    box = {0, 0, std::max(1, x - std::max(0, gap)), std::max(1, bottom - top)};
    return placed;
}

std::vector<FntFont::Placed> FntFont::place(const std::string& text, int gap, Box& box) const {
    if (plain_) return place_plain(text, gap, box);
    std::vector<Placed> placed;
    int x = 0, y = 0, right = 1, bottom = 1, left = 0, top = 0;
    for (char32_t c : utf8_to_utf32(text)) {
        if (c == '\n') {
            x = 0, y += height_;
            continue;
        }
        auto it = glyph_numbers().find(c);
        if (it == glyph_numbers().end() || it->second >= static_cast<int>(glyphs_.size())) {
            x += c < 0x80 ? width_ / 2 : width_;
            continue;
        }
        const Glyph& g = glyphs_[it->second];
        placed.push_back({&g, x + g.x, y + g.y});
        left = std::min(left, x + g.x), top = std::min(top, y + g.y);
        right = std::max(right, x + g.x + g.w), bottom = std::max(bottom, y + g.y + g.h);
        x += g.advance;
    }
    box = {left, top, right - left, bottom - top};
    return placed;
}

FntFont::Box FntFont::box(const std::string& text, int gap) const {
    Box b;
    place(text, gap, b);
    return b;
}

std::vector<uint8_t> rgba_png(const std::vector<uint8_t>& rgba, int w, int h) { return png(rgba, w, h); }

std::vector<uint8_t> FntFont::draw(const std::string& text, uint32_t rgb, int gap) const {
    Box box;
    const std::vector<Placed> placed = place(text, gap, box);
    const int w = box.width, h = box.height;
    std::vector<uint8_t> out(static_cast<size_t>(w) * h * 4);
    const int colour[3] = {static_cast<int>(rgb >> 16 & 0xff), static_cast<int>(rgb >> 8 & 0xff), static_cast<int>(rgb & 0xff)};
    for (const Placed& p : placed)
        for (int gy = 0; gy < p.glyph->h; ++gy)
            for (int gx = 0; gx < p.glyph->w; ++gx) {
                const uint8_t* s = &data_[p.glyph->pixels + (static_cast<size_t>(gy) * p.glyph->w + gx) * 2];
                if (s[1] == 0 || p.x - box.left + gx >= w) continue;
                uint8_t* d = &out[(static_cast<size_t>(p.y - box.top + gy) * w + p.x - box.left + gx) * 4];
                // Over what the glyph before it left there: the edges of two glyphs meet.
                const int a = s[1] + d[3] * (255 - s[1]) / 255;
                for (int i = 0; i < 3; ++i)
                    d[i] = static_cast<uint8_t>((colour[i] * s[0] / 255 * s[1] + d[i] * d[3] / 255 * (255 - s[1])) / a);
                d[3] = static_cast<uint8_t>(a);
            }
    return png(out, w, h);
}

} // namespace nexas
