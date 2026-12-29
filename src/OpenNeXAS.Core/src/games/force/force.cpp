// BALDR FORCE's tables, pictures and texts (force.h).
#include "force.h"

#include "text.h"

#include <algorithm>
#include <cstring>

namespace nexas {
namespace {

int32_t le32(const uint8_t* p) { return static_cast<int32_t>(p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24); }

void put32(std::vector<uint8_t>& out, int32_t v) {
    for (int s = 0; s < 32; s += 8) out.push_back(static_cast<uint8_t>(static_cast<uint32_t>(v) >> s));
}

void put_text(std::vector<uint8_t>& out, const std::string& bytes, size_t size) {
    const size_t n = std::min(bytes.size(), size - 1);
    out.insert(out.end(), bytes.begin(), bytes.begin() + n);
    out.insert(out.end(), size - n, 0);
}

std::string cell(const std::vector<uint8_t>& data, size_t at, size_t size) {
    std::string s;
    for (size_t i = at; i < at + size && i < data.size() && data[i] != 0; ++i) s += static_cast<char>(data[i]);
    return s;
}

// DATA: a picture and up to four that lie on it, each with its place.
constexpr size_t VisualRow = 192, VisualFirst = 32, VisualEach = 40;
constexpr int VisualParts = 4;

struct Bitmap {
    std::vector<uint8_t> data;
    int width = 0, height = 0;
    size_t from = 0, stride = 0;
    bool read(std::optional<std::vector<uint8_t>> file) {
        if (!file || file->size() < 54 || (*file)[0] != 'B' || (*file)[1] != 'M') return false;
        data = std::move(*file);
        width = le32(&data[18]), height = le32(&data[22]);
        from = static_cast<uint32_t>(le32(&data[10])), stride = (static_cast<size_t>(std::max(0, width)) * 3 + 3) & ~size_t{3};
        return width > 0 && height > 0 && width <= 4096 && height <= 4096 && (data[28] | data[29] << 8) == 24 &&
               from + stride * height <= data.size();
    }
    uint8_t* at(int x, int y) { return &data[from + stride * (height - 1 - y) + static_cast<size_t>(x) * 3]; }
};

} // namespace

std::vector<uint8_t> force_table(const std::string& name, const std::function<std::optional<std::vector<uint8_t>>(const std::string&)>& read) {
    std::vector<uint8_t> out;
    const auto table = read(name);
    if (!table) return out;
    const std::vector<uint8_t>& t = *table;
    if (name == "VisualInfo.dat") {
        for (size_t at = 0; at + VisualRow <= t.size(); at += VisualRow) {
            int parts = 0;
            for (int i = 0; i < VisualParts; ++i) parts += t[at + VisualFirst + VisualEach * i] != 0;
            for (int i = 0; i < 3; ++i) put32(out, 255);
            put_text(out, parts > 1 ? "visual|" + std::to_string(at / VisualRow) : cell(t, at, 32), 64);
            put_text(out, parts == 1 ? cell(t, at + VisualFirst, 32) : "", 64);
            put32(out, parts == 1 ? le32(&t[at + VisualFirst + 32]) : 0);
            put32(out, parts == 1 ? le32(&t[at + VisualFirst + 36]) : 0);
        }
    } else if (name == "StandInfo.dat") {
        // 256 bytes: the code of the face, its picture, the .ani, what lies on it.
        for (size_t at = 0; at + 256 <= t.size(); at += 256) {
            put32(out, 0);
            put_text(out, "", 64), put_text(out, cell(t, at, 32), 64), put_text(out, cell(t, at + 64, 32), 64);
            put_text(out, cell(t, at + 96, 32), 64);
            put32(out, le32(&t[at + 128])), put32(out, le32(&t[at + 132]));
        }
    } else if (name == "BGMInfo.dat") {
        // 68 bytes: the file, and where it goes on after its end in 1/100 s, -1 = it ends.
        for (size_t at = 0; at + 68 <= t.size(); at += 68) {
            const std::string file = cell(t, at, 64);
            int32_t loop = le32(&t[at + 64]);
            if (loop > 0) {
                const auto wave = read(sjis_to_utf8(file));
                loop = static_cast<int32_t>(loop * static_cast<int64_t>(wave && wave->size() > 28 ? le32(&(*wave)[24]) : 44100) / 100);
            }
            put_text(out, file, 64);
            put_text(out, "", 64);
            put32(out, loop);
            put32(out, 100);
        }
    } else if (name == "SceneInfo.dat") {
        for (int row = 0; row < force::Replays; ++row)
            for (int i = 0; i < 16; ++i) put32(out, i == 0 ? row : -1);
    }
    return out;
}

std::vector<uint8_t> force_visual(int row, const std::function<std::optional<std::vector<uint8_t>>(const std::string&)>& read) {
    const auto table = read("VisualInfo.dat");
    const size_t at = static_cast<size_t>(std::max(0, row)) * VisualRow;
    Bitmap picture;
    if (!table || at + VisualRow > table->size() || !picture.read(read(sjis_to_utf8(cell(*table, at, 32))))) return {};
    for (int i = 0; i < VisualParts; ++i) {
        const size_t from = at + VisualFirst + VisualEach * i;
        Bitmap part;
        if ((*table)[from] == 0 || !part.read(read(sjis_to_utf8(cell(*table, from, 32))))) continue;
        const int left = le32(&(*table)[from + 32]), top = le32(&(*table)[from + 36]);
        for (int y = std::max(0, -top); y < part.height && top + y < picture.height; ++y)
            for (int x = std::max(0, -left); x < part.width && left + x < picture.width; ++x) {
                const uint8_t* s = part.at(x, y);
                if (s[0] | s[1] | s[2]) std::copy(s, s + 3, picture.at(left + x, top + y)); // black is clear
            }
    }
    return std::move(picture.data);
}

int force::option_default(int option) {
    static constexpr int colours[Colours] = {0xa0f0f0, 0xf0cc00, 0x80c8f0, 0x28f080, 0xf07c68, 0xc898f0, 0x10f0f0, 0xf0f0f0, 0xf0f0f0,
                                             0xf0f0f0, 0xf0f0f0, 0xf0f0f0, 0xf0f0f0, 0xf0f0f0, 0xf0f0f0, 0xf0f0f0, 0xf0f0f0};
    if (option >= FirstColour && option < FirstColour + Colours) return colours[option - FirstColour];
    if (option == Difficulty) return 2;
    return option == TextSpeed || option == FadeSpeed || option == HelpChips ? 1 : 0;
}

int force::colour_of(int speaker) {
    if (speaker == 11 || speaker == 12) return 23 - speaker;
    return speaker >= 0 && speaker < Speakers ? speaker : Speakers;
}

const char* force::speaker_file(int speaker) {
    static constexpr const char* files[Speakers] = {"ST_TORU", "ST_MINO", "ST_AYAN", "ST_TUKI", "ST_RYAN", "ST_BACH", "ST_RENN", "ST_REIK",
                                                    "ST_KUWO", "ST_GENH", "ST_YAGI", "ST_GOND", "ST_KAIRA", "ST_YOSU", "ST_AKIR", "ST_YUYA"};
    return speaker >= 0 && speaker < Speakers ? files[speaker] : "";
}

MessageText parse_force_text(const std::string& utf8) {
    static constexpr CharSize sizes[4] = {{14, 13}, {0, 0}, {26, 25}, {34, 33}}; // the four fonts; the second is the usual
    MessageText m;
    m.source = utf8;
    const std::u32string s = utf8_to_utf32(utf8);
    int speed = -1;
    CharSize size;
    bool speeds = false, sized = false;
    auto digit = [&](size_t i) { return i < s.size() && s[i] >= U'0' && s[i] <= U'9'; };
    auto add = [&](char32_t c) {
        m.text += c;
        m.pause.push_back(0);
        m.speed_overrides.push_back(speed);
        m.sizes.push_back(size);
    };
    auto number = [&](size_t& i, int most) {
        int v = 0;
        for (int n = 0; n < most && digit(i); ++n, ++i) v = v * 10 + static_cast<int>(s[i] - U'0');
        return v;
    };
    for (size_t i = 0; i < s.size();) {
        if (s[i] != U'@' || i + 1 >= s.size()) {
            add(s[i++]);
            continue;
        }
        const char32_t code = s[i + 1];
        const int here = static_cast<int>(m.text.size());
        size_t at = i + 2;
        switch (code) {
        case U'n': add(U'\n'); break;
        case U'p': m.holds.push_back({here, -1}); break;
        case U'w':
            if (const int ms = number(at, 5); ms > 0 && !m.voice.empty()) m.holds.push_back({here, ms});
            break;
        case U'v': {
            std::string file;
            for (int n = 0; n < 6 && digit(at); ++n) file += static_cast<char>(s[at++]);
            if (m.voice.empty()) m.voice = file;
            break;
        }
        case U'f': {
            std::string face;
            for (int n = 0; n < 6 && at < s.size() && s[at] < 0x80 && s[at] != U'@'; ++n) face += static_cast<char>(s[at++]);
            m.face_changes.push_back({here, face});
            break;
        }
        case U'm':
            speed = std::clamp(number(at, 1), 0, 4);
            speeds = true;
            break;
        case U'a': number(at, 1); break;
        case U's':
            size = sizes[std::clamp(number(at, 1), 0, 3)];
            sized = true;
            break;
        case U'r': {
            const size_t mid = s.find(U'@', at), end = mid == std::u32string::npos ? mid : s.find(U'@', mid + 1);
            if (end == std::u32string::npos) break;
            for (; at < mid; ++at) add(s[at]);
            if (const int length = static_cast<int>(m.text.size()) - here; length > 0 && end > mid + 1)
                m.rubies.push_back({here, length, s.substr(mid + 1, end - mid - 1)});
            at = end + 1;
            break;
        }
        default: at = i + 1; // a lone @ is not shown
        }
        i = at;
    }
    if (!speeds) m.speed_overrides.clear();
    if (!sized) m.sizes.clear();
    return m;
}

} // namespace nexas
