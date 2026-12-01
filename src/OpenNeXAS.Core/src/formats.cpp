#include "formats.h"
#include "text.h"

#include <cstring>

namespace nexas {

static int32_t read_i32(const uint8_t* p) {
    return static_cast<int32_t>(p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24));
}

// --- DatTable ---

std::unique_ptr<DatTable> DatTable::parse(const uint8_t* data, size_t size) {
    if (size < 4) return nullptr;
    int columns = read_i32(data);
    if (columns <= 0 || 4 + static_cast<size_t>(columns) * 4 > size) return nullptr;

    std::vector<int> types(columns);
    for (int c = 0; c < columns; ++c) {
        types[c] = read_i32(data + 4 + c * 4);
        if (types[c] != 1 && types[c] != 2) return nullptr;
    }

    auto table = std::unique_ptr<DatTable>(new DatTable());
    table->columns_ = columns;
    table->types_ = types;
    size_t pos = 4 + static_cast<size_t>(columns) * 4;
    while (pos < size) {
        std::vector<Cell> row(columns);
        for (int c = 0; c < columns; ++c) {
            if (types[c] == 1) {
                const void* nul = memchr(data + pos, 0, size - pos);
                if (!nul) return table;
                size_t len = static_cast<const uint8_t*>(nul) - (data + pos);
                row[c] = sjis_to_utf8(std::string_view(reinterpret_cast<const char*>(data + pos), len));
                pos += len + 1;
            } else {
                if (pos + 4 > size) return table;
                row[c] = read_i32(data + pos);
                pos += 4;
            }
        }
        table->rows_.push_back(std::move(row));
    }
    return table;
}

int32_t DatTable::get_int(int row, int col) const {
    if (row < 0 || row >= count() || col < 0 || col >= columns_) return 0;
    auto* v = std::get_if<int32_t>(&rows_[row][col]);
    return v ? *v : 0;
}

const std::string& DatTable::get_str(int row, int col) const {
    static const std::string empty;
    if (row < 0 || row >= count() || col < 0 || col >= columns_) return empty;
    auto* v = std::get_if<std::string>(&rows_[row][col]);
    return v ? *v : empty;
}

// --- SpmFile ---

int SpmAnimation::total_frames() const {
    int total = 0;
    for (const auto& s : steps) total += s.duration + 1;
    return total;
}

int SpmAnimation::frame_at(int64_t ticks, bool loop) const {
    int total = total_frames();
    if (total <= 0) return -1;
    int64_t t = ticks < 0 ? 0 : ticks;
    t = loop ? t % total : std::min<int64_t>(t, total - 1);
    for (const auto& s : steps) {
        t -= s.duration + 1;
        if (t < 0) return s.frame;
    }
    return steps.back().frame;
}

std::unique_ptr<SpmFile> SpmFile::parse(const uint8_t* data, size_t size) {
    static const char magic[] = "SPM VER-2.00";
    if (size < 17 || memcmp(data, magic, sizeof(magic) - 1) != 0) return nullptr;

    size_t pos = 13;
    bool overrun = false;
    auto I = [&]() -> int32_t {
        if (pos + 4 > size) { overrun = true; return 0; }
        int32_t v = read_i32(data + pos);
        pos += 4;
        return v;
    };

    auto spm = std::make_unique<SpmFile>();
    int frame_count = I();
    if (overrun || frame_count < 0 || frame_count > 100000) return nullptr;
    spm->frames.reserve(frame_count);
    for (int f = 0; f < frame_count; ++f) {
        int part_count = I();
        if (part_count < 0 || part_count > 10000) return nullptr;
        I(); I(); // size
        SpmFrame frame{};
        frame.left = I(); frame.top = I(); frame.right = I(); frame.bottom = I();
        pos += 12;
        // Count of extra blocks before the parts (e.g. a hit rectangle in the MCSD-*.spm
        // character-select icons); 0 in ordinary sprites.
        int extra = I();
        if (overrun || extra < 0 || extra > 1000) return nullptr;
        if (extra > 0) {
            // The extra block's size varies (6-7 ints seen); the first part follows it, and its
            // destination rectangle is the frame rectangle.
            size_t found = 0;
            bool ok = false;
            for (size_t p = pos + 4; p + 16 <= size && p < pos + 4 * 64; p += 4) {
                if (read_i32(data + p) == frame.left && read_i32(data + p + 4) == frame.top &&
                    read_i32(data + p + 8) == frame.right && read_i32(data + p + 12) == frame.bottom) {
                    found = p - 4;
                    ok = true;
                    break;
                }
            }
            if (!ok) return nullptr;
            pos = found;
        }
        frame.parts.resize(part_count);
        for (auto& part : frame.parts) {
            part.image = I();
            part.dest_left = I(); part.dest_top = I(); part.dest_right = I(); part.dest_bottom = I();
            I(); I(); // size
            part.src_left = I(); part.src_top = I(); part.src_right = I(); part.src_bottom = I();
            pos += 12;
        }
        if (overrun) return nullptr;
        spm->frames.push_back(std::move(frame));
    }

    int image_count = I();
    if (overrun || image_count < 0 || image_count > 10000) return nullptr;
    for (int i = 0; i < image_count; ++i) {
        if (pos >= size) return nullptr;
        const void* nul = memchr(data + pos, 0, size - pos);
        if (!nul) return nullptr;
        size_t len = static_cast<const uint8_t*>(nul) - (data + pos);
        spm->images.push_back(sjis_to_utf8(std::string_view(reinterpret_cast<const char*>(data + pos), len)));
        pos += len + 1;
    }

    // The animation table; a sprite without one (or a damaged one) keeps none.
    if (pos + 8 <= size) {
        I(); // version
        int count = I();
        std::vector<SpmAnimation> anims;
        bool ok = count >= 0 && count <= 100000;
        for (int a = 0; ok && a < count; ++a) {
            const void* nul = pos < size ? memchr(data + pos, 0, size - pos) : nullptr;
            if (!nul) { ok = false; break; }
            size_t len = static_cast<const uint8_t*>(nul) - (data + pos);
            SpmAnimation anim;
            anim.name = sjis_to_utf8(std::string_view(reinterpret_cast<const char*>(data + pos), len));
            pos += len + 1;
            int steps = I();
            I(); I();
            if (overrun || steps < 0 || steps > 100000) { ok = false; break; }
            anim.steps.resize(steps);
            for (auto& s : anim.steps) { s.duration = I(); s.frame = I(); }
            if (overrun) { ok = false; break; }
            anims.push_back(std::move(anim));
        }
        if (ok) spm->animations = std::move(anims);
    }
    return spm;
}

} // namespace nexas
