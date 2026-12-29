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
    TextEncoding text;
    auto decoded = [&] {
        for (auto& row : table->rows_)
            for (auto& cell : row)
                if (auto* s = std::get_if<std::string>(&cell)) *s = text.decode(*s);
        return std::move(table);
    };
    while (pos < size) {
        std::vector<Cell> row(columns);
        for (int c = 0; c < columns; ++c) {
            if (types[c] == 1) {
                const void* nul = memchr(data + pos, 0, size - pos);
                if (!nul) return decoded();
                size_t len = static_cast<const uint8_t*>(nul) - (data + pos);
                row[c] = std::string(reinterpret_cast<const char*>(data + pos), len);
                text.add(std::get<std::string>(row[c]));
                pos += len + 1;
            } else {
                if (pos + 4 > size) return decoded();
                row[c] = read_i32(data + pos);
                pos += 4;
            }
        }
        table->rows_.push_back(std::move(row));
    }
    return decoded();
}

void DatTable::set_int(int row, int col, int32_t value) {
    if (auto* cell = std::get_if<int32_t>(&rows_.at(static_cast<size_t>(row)).at(static_cast<size_t>(col)))) *cell = value;
}

std::unique_ptr<DatTable> DatTable::with_columns(const std::vector<int>& from) const {
    auto table = std::unique_ptr<DatTable>(new DatTable());
    table->columns_ = static_cast<int>(from.size());
    auto has = [this](int c) { return c >= 0 && c < columns_; };
    for (int c : from) table->types_.push_back(has(c) ? types_[c] : c == NoString ? 1 : 2);
    for (const auto& row : rows_) {
        std::vector<Cell> cells;
        cells.reserve(from.size());
        for (int c : from) cells.push_back(has(c) ? row[c] : c == NoString ? Cell(std::string()) : Cell(int32_t{0}));
        table->rows_.push_back(std::move(cells));
    }
    return table;
}

std::unique_ptr<DatTable> DatTable::with_rows(const std::vector<int>& from) const {
    auto table = std::unique_ptr<DatTable>(new DatTable());
    table->columns_ = columns_;
    table->types_ = types_;
    table->rows_.reserve(from.size());
    std::vector<Cell> empty;
    for (int type : types_) empty.push_back(type == 1 ? Cell(std::string()) : Cell(int32_t{-1}));
    for (int r : from) table->rows_.push_back(r < 0 ? empty : rows_.at(static_cast<size_t>(r)));
    return table;
}

std::unique_ptr<DatTable> DatTable::parse_fixed(const uint8_t* data, size_t size, size_t record_size,
                                                const std::vector<FixedField>& fields) {
    if (!data || record_size == 0 || fields.empty()) return nullptr;
    auto table = std::unique_ptr<DatTable>(new DatTable());
    table->columns_ = static_cast<int>(fields.size());
    table->types_.reserve(fields.size());
    for (const auto& f : fields) table->types_.push_back(f.kind == FixedKind::SjisFixed ? 1 : 2);

    size_t count = size / record_size;
    table->rows_.reserve(count);
    auto text_of = [&](size_t r, const FixedField& f) {
        const size_t avail = f.offset < record_size ? std::min(f.size, record_size - f.offset) : 0;
        const char* p = reinterpret_cast<const char*>(data + r * record_size + f.offset);
        return std::string_view(p, strnlen(p, avail));
    };
    TextEncoding text(false); // Fossette's Chinese translation
    for (size_t r = 0; r < count; ++r)
        for (const auto& f : fields)
            if (f.kind == FixedKind::SjisFixed) text.add(text_of(r, f));
    for (size_t r = 0; r < count; ++r) {
        const uint8_t* rec = data + r * record_size;
        std::vector<Cell> row;
        row.reserve(fields.size());
        for (const auto& f : fields) {
            if (f.kind == FixedKind::ConstInt) {
                row.emplace_back(f.const_value);
            } else if (f.kind == FixedKind::Int32) {
                int32_t v = (f.offset + 4 <= record_size) ? read_i32(rec + f.offset) : 0;
                row.emplace_back(v);
            } else {
                row.emplace_back(text.decode(text_of(r, f)));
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

static std::unique_ptr<SpmFile> parse_ani(const uint8_t* data, size_t size) {
    // "ANI\0", i32 version (100 or 200), char image[32], i32 num_frames, i32 num_anims,
    // num_frames × (sx, sy, sw, sh, ox, oy, flag), then num_anims × (count, count × (frame, duration)).
    if (size < 48) return nullptr;
    const char* img = reinterpret_cast<const char*>(data + 8);
    int num_frames = read_i32(data + 40);
    int num_anims = read_i32(data + 44);
    if (num_frames < 0 || num_frames > 100000 || num_anims < 0 || num_anims > 100000) return nullptr;
    size_t pos = 48;
    if (pos + static_cast<size_t>(num_frames) * 28 > size) return nullptr;

    auto spm = std::make_unique<SpmFile>();
    spm->is_ani = true;
    spm->images.push_back(sjis_to_utf8(std::string_view(img, strnlen(img, 32))));
    spm->frames.reserve(num_frames);
    for (int f = 0; f < num_frames; ++f) {
        int sx = read_i32(data + pos + 0), sy = read_i32(data + pos + 4);
        int sw = read_i32(data + pos + 8), sh = read_i32(data + pos + 12);
        int ox = read_i32(data + pos + 16), oy = read_i32(data + pos + 20);
        pos += 28;
        SpmFrame frame{};
        frame.left = -ox;
        frame.top = -oy;
        frame.right = sw - ox;
        frame.bottom = sh - oy;
        SpmPart part{};
        part.image = 0;
        part.src_left = sx;
        part.src_top = sy;
        part.src_right = sx + sw;
        part.src_bottom = sy + sh;
        part.dest_left = -ox;
        part.dest_top = -oy;
        part.dest_right = sw - ox;
        part.dest_bottom = sh - oy;
        frame.parts.push_back(part);
        spm->frames.push_back(std::move(frame));
    }
    spm->animations.reserve(num_anims);
    for (int a = 0; a < num_anims; ++a) {
        if (pos + 4 > size) break;
        int count = read_i32(data + pos);
        pos += 4;
        if (count < 0 || count > 100000 || pos + static_cast<size_t>(count) * 8 > size) break;
        SpmAnimation anim;
        anim.steps.reserve(count);
        // Aozora FUN_004332d0: ANI step durations are 1-based frame counts and 0-duration steps occupy 0 frames.
        std::vector<SpmAnimation::Step> all_steps;
        all_steps.reserve(count);
        for (int s = 0; s < count; ++s) {
            int frame_idx = read_i32(data + pos);
            int dur = read_i32(data + pos + 4);
            pos += 8;
            if (dur > 0) anim.steps.push_back({dur - 1, frame_idx});
            all_steps.push_back({std::max(0, dur - 1), frame_idx});
        }
        if (anim.steps.empty()) anim.steps = std::move(all_steps);
        spm->animations.push_back(std::move(anim));
    }
    return spm;
}

static void read_animations(SpmFile& spm, const uint8_t* data, size_t size, size_t pos) {
    if (pos + 8 > size) return;
    bool overrun = false;
    auto I = [&]() -> int32_t {
        if (pos + 4 > size) { overrun = true; return 0; }
        int32_t v = read_i32(data + pos);
        pos += 4;
        return v;
    };
    const int pages = I(); // frames a step holds (a stand's mouths); the first is the one shown
    int count = I();
    std::vector<SpmAnimation> anims;
    bool ok = count >= 0 && count <= 100000 && pages >= 1 && pages <= 256;
    for (int a = 0; ok && a < count; ++a) {
        const void* nul = pos < size ? memchr(data + pos, 0, size - pos) : nullptr;
        if (!nul) { ok = false; break; }
        size_t len = static_cast<const uint8_t*>(nul) - (data + pos);
        SpmAnimation anim;
        anim.name = sjis_to_utf8(std::string_view(reinterpret_cast<const char*>(data + pos), len));
        pos += len + 1;
        int steps = I();
        anim.directions = I();
        anim.mirror = I();
        if (overrun || steps < 0 || steps > 100000) { ok = false; break; }
        anim.steps.resize(steps);
        for (auto& s : anim.steps) {
            s.duration = I();
            s.frame = I();
            for (int p = 1; p < pages; ++p) I();
        }
        if (overrun) { ok = false; break; }
        anims.push_back(std::move(anim));
    }
    if (ok) spm.animations = std::move(anims);
}

void SpmFile::read_spc(const uint8_t* data, size_t size) {
    static const char magic[] = "SPC VER-1.0";
    if (version_1 && size > 13 && memcmp(data, magic, sizeof(magic) - 1) == 0) read_animations(*this, data, size, 13);
}

std::unique_ptr<SpmFile> SpmFile::parse(const uint8_t* data, size_t size) {
    if (size >= 48 && memcmp(data, "ANI\0", 4) == 0) return parse_ani(data, size);
    static const char magic[] = "SPM VER-2.0", magic_1[] = "SPM VER-1.00";
    if (size < 17) return nullptr;
    const bool version_1 = memcmp(data, magic_1, sizeof(magic_1)) == 0; // laid out as 2.00, without the animation table
    if (!version_1 && memcmp(data, magic, sizeof(magic) - 1) != 0) return nullptr;
    // 2.02 (DATA: 23 sprites of Parfait Remake's System.pac) has one more byte after the hit mask and after a
    // part's flags, 0 in all of them.
    if (data[11] != '0' && data[11] != '2') return nullptr;
    const size_t extra = data[11] == '2' ? 1 : 0;

    size_t pos = 13;
    bool overrun = false;
    auto I = [&]() -> int32_t {
        if (pos + 4 > size) { overrun = true; return 0; }
        int32_t v = read_i32(data + pos);
        pos += 4;
        return v;
    };

    auto spm = std::make_unique<SpmFile>();
    spm->version_1 = version_1;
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
        // 32-bit bitmask of present collision/hit boxes before the parts (Baldr Sky Dive1
        // CAnime::LoadSpm 0x6b65f1..0x6b667e: 32 slots × 0x1c = 0x380 bytes, each set bit is a
        // 7-int record: type, left, top, right, bottom, z0, z1). Bit 0 is the UI click hitbox
        // (e.g. TitleMenu3.spm buttons and MCSD-*.spm character-select icons).
        uint32_t hit_mask = static_cast<uint32_t>(I());
        pos += extra;
        if (overrun) return nullptr;
        for (int bit = 0; bit < 32; ++bit) {
            if (!(hit_mask & (1u << bit))) continue;
            if (pos + 28 <= size)
                frame.boxes.push_back({bit, read_i32(data + pos), read_i32(data + pos + 4), read_i32(data + pos + 8),
                                       read_i32(data + pos + 12), read_i32(data + pos + 16), read_i32(data + pos + 20),
                                       read_i32(data + pos + 24)});
            int htype = I();
            int hl = I(), ht = I(), hr = I(), hb = I();
            I(); I(); // z0, z1
            (void)htype;
            if (bit == 0) {
                frame.has_hit = true;
                frame.hit_left = hl;
                frame.hit_top = ht;
                frame.hit_right = hr;
                frame.hit_bottom = hb;
            }
        }
        if (overrun) return nullptr;
        frame.parts.resize(part_count);
        for (auto& part : frame.parts) {
            part.image = I();
            part.dest_left = I(); part.dest_top = I(); part.dest_right = I(); part.dest_bottom = I();
            I(); I(); // size
            part.src_left = I(); part.src_top = I(); part.src_right = I(); part.src_bottom = I();
            part.flag = I();
            pos += extra;
            part.alpha = I();
            if (version_1 && part.alpha == 0) part.alpha = 256; // not set in the .bmp ones
            I();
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
    if (!spm->version_1) read_animations(*spm, data, size, pos);
    else // Without its .spc a frame's number stands for an animation of that frame alone.
        for (int f = 0; f < frame_count; ++f) spm->animations.push_back({"", {{0, f}}});
    return spm;
}

} // namespace nexas
