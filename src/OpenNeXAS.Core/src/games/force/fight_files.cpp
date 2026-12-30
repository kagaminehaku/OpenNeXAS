#include "fight_files.h"
#include "fnt_font.h"
#include "platinum.h"
#include "text.h"

#include <algorithm>
#include <cstring>

namespace nexas::force {
namespace {

// 0x40dbe0: its size, how many flags, the flags, the size of the rest, the rest. A set flag is two bytes: how far back << 5 | count - 1.
std::optional<Bytes> unpack(const Bytes& data, size_t at) {
    if (at + 8 > data.size()) return std::nullopt;
    const Row head(data.data() + at);
    const size_t size = static_cast<uint32_t>(head.s32(0)), count = static_cast<uint32_t>(head.s32(4)), flags = at + 8;
    size_t from = flags + (count + 7) / 8 + 4;
    if (size > 64u << 20 || from > data.size()) return std::nullopt;
    Bytes out;
    out.reserve(size);
    for (size_t i = 0; i < count; ++i) {
        const bool copy = data[flags + (i >> 3)] >> (i & 7) & 1;
        if (from + (copy ? 2 : 1) > data.size()) return std::nullopt;
        if (!copy) {
            out.push_back(data[from++]);
            continue;
        }
        const int pair = data[from] | data[from + 1] << 8;
        from += 2;
        const size_t back = static_cast<size_t>(pair >> 5) + 1;
        if (back > out.size()) return std::nullopt;
        for (int k = 0; k <= (pair & 31); ++k) out.push_back(out[out.size() - back]);
    }
    if (out.size() != size) return std::nullopt;
    return out;
}

// Reads on through some bytes; past their end it gives nothing and is no longer good.
struct Reader {
    const Bytes& data;
    size_t at = 0;
    bool good = true;

    Row take(size_t n) {
        if (!good || at + n > data.size()) {
            good = false;
            return {};
        }
        const Row row(data.data() + at);
        at += n;
        return row;
    }
    int count() {
        const Row row = take(2);
        return row ? row.s16(0) & 0xffff : 0;
    }
    std::string text(size_t n) {
        std::string s;
        if (const Row row = take(n))
            for (size_t i = 0; i < n && row.u8(static_cast<int>(i)); ++i) s += static_cast<char>(row.u8(static_cast<int>(i)));
        return s;
    }
    std::string line() {
        std::string s;
        while (const Row row = take(1)) {
            if (!row.u8(0)) break;
            s += static_cast<char>(row.u8(0));
        }
        return s;
    }
};

SpriteFile::Box box_at(const Row& row, int at) { return {row.s32(at), row.s32(at + 4), row.s32(at + 8), row.s32(at + 12)}; }

} // namespace

std::optional<SpriteFile> SpriteFile::read(const Bytes& data) {
    if (data.size() < 3 || data[0] != 'S' || data[1] != 'P' || data[2] != 'R') return std::nullopt;
    const auto plain = unpack(data, 3);
    if (!plain) return std::nullopt;
    Reader in{*plain};
    SpriteFile f;
    for (int i = in.count(); i > 0 && in.good; --i) f.pictures.push_back(in.line());
    for (int i = in.count(); i > 0 && in.good; --i) {
        Frame frame;
        const Row head = in.take(10);
        if (!head) break;
        frame.blit = head.s16(8);
        for (int k = head.s16(0); k > 0; --k) {
            const Row p = in.take(40);
            if (!p) break;
            frame.pieces.push_back({p.s16(0) & 0xffff, box_at(p, 4), box_at(p, 20), p.s16(36)});
        }
        if (const Row boxes = in.take(Boxes * 16))
            for (int k = 0; k < Boxes; ++k) frame.boxes[k] = box_at(boxes, k * 16);
        f.frames.push_back(std::move(frame));
    }
    for (auto& animation : f.animations)
        for (int i = in.count(); i > 0 && in.good; --i)
            if (const Row show = in.take(8)) animation.push_back({show.s16(0), show.s16(2)});
    if (!in.good) return std::nullopt;
    return f;
}

std::optional<AttackFile> AttackFile::read(Bytes data) {
    AttackFile f;
    f.data = std::move(data);
    Reader in{f.data};
    for (int i = in.count(); i > 0; --i) {
        Attack attack;
        attack.row = in.take(108);
        if (!attack.row) return std::nullopt;
        for (int k = 0; k < 40 && attack.row.u8(k); ++k) attack.name += static_cast<char>(attack.row.u8(k));
        for (int b = attack.row.s8(0x6a); b > 0; --b) {
            Block block;
            block.row = in.take(396);
            if (!block.row) return std::nullopt;
            for (int k = block.row.s8(0x188); k > 0; --k) block.steps.push_back(in.take(StepSize));
            attack.blocks.push_back(std::move(block));
        }
        f.attacks.push_back(std::move(attack));
    }
    if (!in.good) return std::nullopt;
    return f;
}

std::optional<MindFile> MindFile::read(Bytes data) {
    MindFile f;
    f.data = std::move(data);
    Reader in{f.data};
    f.head = in.take(50);
    for (int i = in.count(); i > 0; --i) f.moves.push_back(in.take(96));
    for (int i = in.count(); i > 0; --i) {
        const Row head = in.take(4);
        if (!head) return std::nullopt;
        Combo combo{head.u8(0), {}};
        for (int k = in.count(); k > 0; --k) combo.steps.push_back(in.take(48));
        f.combos.push_back(std::move(combo));
    }
    for (int i = in.count(); i > 0; --i) f.guards.push_back(in.take(24));
    if (!in.good) return std::nullopt;
    return f;
}

std::optional<MapFile> MapFile::read(const Bytes& data) {
    Reader in{data};
    if (in.text(9) != "MapVer01") return std::nullopt;
    MapFile f;
    const auto stem = [](std::string s) { // "Bmp\\Map\\00_00_f.bmp"
        s.erase(0, s.rfind('\\') + 1);
        return s.substr(0, s.find('.'));
    };
    f.ground = stem(in.text(260));
    f.things_file = stem(in.text(260));
    const Row size = in.take(8), areas = in.take(256), gates = in.take(256);
    in.take(8 * 260);
    const Row parts = in.take(20);
    if (!parts) return std::nullopt;
    f.width = size.s32(0), f.height = size.s32(4);
    if (f.width <= 0 || f.height <= 0 || f.width > 1 << 15 || f.height > 1 << 15) return std::nullopt;
    f.columns = f.width / Cell, f.rows = f.height / Cell;
    for (int i = 0; i < 8; ++i) f.areas[i] = {areas.s32(i * 16), areas.s32(i * 16 + 4), areas.s32(i * 16 + 8), areas.s32(i * 16 + 12)};
    for (int i = 0; i < 16; ++i) f.gates[i] = {gates.s32(i * 8), gates.s32(i * 8 + 4)};
    const size_t cells = static_cast<size_t>(f.columns) * f.rows;
    const auto part = [&](int i) { return static_cast<size_t>(static_cast<uint32_t>(parts.s32(i * 4))); };

    // 0x4207f0: a number written twice is followed by how often it comes.
    in.at = part(0);
    while (f.tiles.size() < cells) {
        const int tile = in.count();
        if (!in.good || tile == 0xffff) break;
        size_t times = 1;
        if (in.at + 4 <= data.size() && (data[in.at] | data[in.at + 1] << 8) == tile) {
            in.at += 2;
            times = static_cast<size_t>(in.count());
        }
        f.tiles.insert(f.tiles.end(), std::min(times, cells - f.tiles.size()), static_cast<uint16_t>(tile));
    }
    const auto layer = [&](int i) { // 0x420910, 0x420990
        std::vector<uint8_t> out;
        for (size_t at = part(i); at + 4 <= data.size() && data[at] != 0xff && out.size() < cells;) {
            const uint8_t value = data[at];
            if (data[at + 1] != value) {
                out.push_back(value), ++at;
                continue;
            }
            out.insert(out.end(), std::min<size_t>(data[at + 2] | data[at + 3] << 8, cells - out.size()), value);
            at += 4;
        }
        out.resize(cells);
        return out;
    };
    f.tiles.resize(cells);
    f.walls = layer(2);
    f.floor = layer(3);

    in.at = part(1);
    in.good = true;
    if (const Row count = in.take(4))
        for (int i = 0; i < count.s32(0) && in.good; ++i)
            if (const Row thing = in.take(10)) f.things.push_back({thing.s16(0), thing.s32(2), thing.s32(6), i});
    std::stable_sort(f.things.begin(), f.things.end(), [](const Thing& a, const Thing& b) { return a.y < b.y; });
    return f;
}

std::optional<NetFont> NetFont::read(const Bytes& data) {
    if (data.size() < 7 || std::memcmp(data.data(), "FNT", 3) != 0) return std::nullopt;
    NetFont f;
    f.width = data[3] | data[4] << 8, f.height = data[5] | data[6] << 8;
    if (f.width <= 0 || f.width > 64 || f.height <= 0 || f.height > 64) return std::nullopt;
    auto plain = unpack(data, 7);
    if (!plain) return std::nullopt;
    f.glyphs = std::move(*plain);
    return f;
}

// 0x4155d0: the place of a letter of two bytes among them.
static int net_letter(int code) {
    static constexpr int ranges[][3] = {{33088, 33277, 33088}, {33359, 33522, 33170}, {33600, 33687, 33248}, {34624, 34717, 34185},
                                        {34975, 39027, 34443}, {39071, 40957, 34487}, {57408, 60067, 50938}, {33727, 33751, 24598}};
    for (const auto& [from, to, less] : ranges)
        if (code >= from && code < to) return code - less;
    return 96;
}

std::vector<uint8_t> NetFont::draw(const std::string& text, uint32_t top, uint32_t bottom, uint32_t edge) const {
    const int half = width / 2, w = platinum_text_bytes(text) * half + 2, h = height + 2;
    const size_t thin = (half + 7) / 8, wide = (width + 7) / 8;
    std::vector<uint8_t> on(static_cast<size_t>(w) * h), out(static_cast<size_t>(w) * h * 4);
    int x = 1;
    for (const char32_t c : utf8_to_utf32(text)) {
        const int code = sjis_code(c);
        const bool two = code >= 256;
        const int cells = platinum_text_bytes(utf32_to_utf8(std::u32string(1, c))) * half;
        if (code >= 32) {
            const size_t row = two ? wide : thin, from = two ? 160 * thin * height + net_letter(code) * wide * height : (code < 128 ? code - 32 : code - 64) * thin * height;
            for (int gy = 0; gy < height && from + row * (gy + 1) <= glyphs.size(); ++gy)
                for (int gx = 0; gx < cells; ++gx)
                    if (glyphs[from + row * gy + gx / 8] >> (gx % 8) & 1) on[static_cast<size_t>(gy + 1) * w + x + gx] = 1;
        }
        x += cells;
    }
    const auto put = [&](size_t at, uint32_t rgb) {
        for (int i = 0; i < 3; ++i) out[at * 4 + i] = static_cast<uint8_t>(rgb >> (16 - 8 * i));
        out[at * 4 + 3] = 255;
    };
    for (int y = 0; y < h; ++y)
        for (int i = 0; i < w; ++i) {
            const size_t at = static_cast<size_t>(y) * w + i;
            if (on[at]) {
                uint32_t rgb = 0;
                for (int shift = 0; shift < 24; shift += 8) {
                    const int a = top >> shift & 255, b = bottom >> shift & 255;
                    rgb |= static_cast<uint32_t>(a + (b - a) * (y - 1) / std::max(1, height - 1)) << shift;
                }
                put(at, rgb);
                continue;
            }
            bool near = false;
            for (int dy = std::max(0, y - 1); dy <= std::min(h - 1, y + 1); ++dy)
                for (int dx = std::max(0, i - 1); dx <= std::min(w - 1, i + 1); ++dx) near |= on[static_cast<size_t>(dy) * w + dx] != 0;
            if (near) put(at, edge);
        }
    return rgba_png(out, w, h);
}

const MachineInfo& machine_info(int character) {
    static constexpr MachineInfo table[Machines] = {
        {"tooru", 0, 999, 0, false}, {"akira", 0, 200, 0, false}, {"yuuya", 0, 200, 0, false}, {"bachelor", 0, 400, 0, false},
        {"zako_s_a01", 0, 150, 0, false}, {"zako_s_a02", 0, 150, 0, false}, {"yousuke", 0, 200, 0, false},
        {"kaira", 0, 200, 0, false}, {"ayane", 0, 200, 0, false}, {"yagisawa_mogi", 0, 200, 0, false},
        {"zako_s_t06", 1, 20, 0, false}, {"zako_s_t11", 0, 30, 0, false}, {"zako_s_t12", 0, 30, 0, false},
        {"zako_s_t34", 1, 30, 0, false}, {"zako_s_t22", 0, 40, 0, false}, {"zako_s_t09", 0, 40, 0, false},
        {"zako_s_t18", 0, 60, 0, false}, {"zako_s_t07", 0, 60, 0, false}, {"zako_s_t19", 0, 80, 0, false},
        {"zako_s_t08", 0, 80, 0, false}, {"zako_s_t16", 0, 80, 0, false}, {"zako_s_t13", 0, 80, 0, false},
        {"zako_s_t25", 0, 80, 0, false}, {"zako_s_t26", 1, 100, 0, false}, {"zako_s_t01", 0, 100, 0, false},
        {"zako_s_t30", 0, 100, 0, false}, {"zako_s_t10", 0, 150, 0, false}, {"zako_s_t17", 0, 150, 0, false},
        {"zako_s_t27", 1, 150, 0, false}, {"zako_s_t14", 0, 150, 0, false}, {"zako_w46", 1, 150, 0, false},
        {"zako_s_t24", 0, 150, 0, false}, {"zako_s_t20", 0, 200, 0, false}, {"zako_s_t23", 0, 200, 0, false},
        {"zako_s_t21", 0, 250, 0, false}, {"zako_s_t28", 1, 300, 0, false}, {"zako_s_t15", 0, 300, 0, false},
        {"genha", 0, 400, 0, false}, {"zako_s_v01", 0, 150, 0, false}, {"zako_s_v02", 0, 150, 0, false},
        {"zako_s_v03", 0, 150, 0, false}, {"zako_s_v04", 0, 150, 80, false}, {"zako_s_v05", 0, 200, 0, false},
        {"zako_s_v06", 0, 200, 0, false}, {"zako_s_v07", 0, 200, 0, false}, {"zako_s_v08", 0, 200, 80, false},
        {"tukina", 0, 75, 0, false}, {"tukina_a", 0, 200, 0, false}, {"tukina_b", 0, 300, 0, false},
        {"zako_w02", 1, 10, 64, true}, {"zako_w03", 1, 12, 64, true}, {"zako_w04", 1, 14, 64, true}, {"zako_w05", 1, 16, 0, true},
        {"zako_w31", 1, 20, 64, true}, {"zako_w32", 1, 25, 0, true}, {"zako_w37", 1, 25, 64, true}, {"zako_w38", 1, 25, 64, true},
        {"zako_w39", 1, 60, 0, true}, {"zako_w33", 1, 80, 0, true}, {"zako_w40", 1, 5, 0, true}, {"zako_w29", 1, 50, 0, true},
        {"zako_w47", 1, 80, 80, true}, {"zako_w48", 1, 100, 80, true}, {"zako_w41", 1, 10, 0, true}, {"zako_w42", 1, 7, 0, true},
        {"zako_w43", 1, 5, 0, true}, {"zako_w44", 1, 125, 64, true}, {"zako_w45", 1, 100, 64, true}, {"quwon", 0, 400, 0, false},
        {"ayane_boss", 0, 450, 0, false}, {"tukina_boss", 0, 500, 0, false}, {"yagisawa", 0, 550, 0, false},
        {"bachelor_boss", 0, 600, 0, false}, {"leviathan", 2, 800, 80, false}, {"leviathan2", 2, 999, 80, false},
        {"neko01", 2, 400, 0, false}, {"neko02", 2, 600, 0, false}, {"neko03", 2, 500, 0, false}, {"neko04", 2, 500, 0, false},
        {"neko05", 2, 800, 0, false},
    };
    return table[character >= 0 && character < Machines ? character : 0];
}

} // namespace nexas::force
