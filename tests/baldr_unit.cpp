// BALDR SKY combat unit metadata, sections 0 and 1 (Dive1 loader 0x5674f0,
// ctor 0x56ad00, string reader 0x6b7b10, int reader 0x6b7970; section-1
// loader 0x5696b0, 28 stride-8 elements at unit+0x40 via 0x56c040/0x53f740):
// synthetic in-memory fixtures. With a game folder argument the test also
// runs a read-only corpus check over its archives and prints aggregate counts
// only (no entry names, file contents or save data are touched).
#include "baldr_unit.h"
#include "pac_archive.h"

#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

using namespace nexas;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

struct Builder {
    std::vector<uint8_t> data;
    void u32(int32_t v) {
        uint32_t u = static_cast<uint32_t>(v);
        data.push_back(u & 0xff);
        data.push_back((u >> 8) & 0xff);
        data.push_back((u >> 16) & 0xff);
        data.push_back((u >> 24) & 0xff);
    }
    void u8(uint8_t v) { data.push_back(v); }
    void bytes(const uint8_t* p, size_t n) { data.insert(data.end(), p, p + n); }
    void cstr(const char* s) { data.insert(data.end(), s, s + std::strlen(s) + 1); }
};

int32_t read_u32(const std::vector<uint8_t>& v, size_t off) {
    uint32_t u = static_cast<uint32_t>(v[off]) |
                 (static_cast<uint32_t>(v[off + 1]) << 8) |
                 (static_cast<uint32_t>(v[off + 2]) << 16) |
                 (static_cast<uint32_t>(v[off + 3]) << 24);
    return static_cast<int32_t>(u);
}

void write_u32(std::vector<uint8_t>& v, size_t off, int32_t value) {
    uint32_t u = static_cast<uint32_t>(value);
    for (size_t i = 0; i < 4; ++i) v[off + i] = static_cast<uint8_t>(u >> (8 * i));
}

// Section 0 payload: 5 NUL-terminated strings, 20 i32, then `trailing`
// opaque bytes that the exe loader does not read.
std::vector<uint8_t> make_section0(size_t trailing) {
    Builder b;
    b.cstr("alpha");
    b.cstr("beta");
    b.cstr("gamma");
    b.cstr("delta");
    b.cstr("");
    for (int32_t i = 0; i < 20; ++i) b.u32(i == 6 ? -999 : 40 + i);
    for (size_t i = 0; i < trailing; ++i) b.u8(static_cast<uint8_t>(0xa0 + i));
    return b.data;
}

// Section 1 payload: 28 raw 8-byte records with distinct values in file
// order, followed by `padding` opaque bytes. The exe reads only the 28
// records; padding up to header[2] is allowed and kept opaque.
std::vector<uint8_t> make_section1(size_t padding) {
    Builder b;
    for (int32_t i = 0; i < static_cast<int32_t>(BaldrUnitFile::kSection1RecordCount); ++i) {
        b.u32(1000 + i * 7);
        b.u32(-100 - i * 3);
    }
    for (size_t i = 0; i < padding; ++i) b.u8(static_cast<uint8_t>(0xc0 + i));
    return b.data;
}

// Whole file: 6-word header (H0 = section0 start, H1 = section1 start,
// H2 = section2 start / end of section1's bounded region; H3..H5 are
// deliberately arbitrary because the reader does not validate unread later
// offsets), optional gap before section 0, section 0, section 1 (fixed
// 224-byte payload plus optional padding), then optional opaque bytes after
// section 1.
std::vector<uint8_t> make_unit(size_t gap, size_t trailing, size_t after,
                               size_t padding = 0) {
    std::vector<uint8_t> sec0 = make_section0(trailing);
    std::vector<uint8_t> sec1 = make_section1(padding);
    Builder b;
    int32_t start = static_cast<int32_t>(24 + gap);
    int32_t start1 = start + static_cast<int32_t>(sec0.size());
    int32_t start2 = start1 + static_cast<int32_t>(sec1.size());
    b.u32(start);
    b.u32(start1);
    b.u32(start2);
    b.u32(-7);
    b.u32(123);
    b.u32(0);
    for (size_t i = 0; i < gap; ++i) b.u8(static_cast<uint8_t>(0x50 + i));
    b.bytes(sec0.data(), sec0.size());
    b.bytes(sec1.data(), sec1.size());
    for (size_t i = 0; i < after; ++i) b.u8(0xee);
    return b.data;
}

void check_section1(const BaldrUnitFile& file, const char* what) {
    check(file.section1.size() == BaldrUnitFile::kSection1RecordCount, what);
    for (int32_t i = 0; i < static_cast<int32_t>(file.section1.size()); ++i) {
        if (file.section1[i].values[0] != 1000 + i * 7 ||
            file.section1[i].values[1] != -100 - i * 3) {
            check(false, what);
            return;
        }
    }
}

void test_synthetic() {
    std::vector<uint8_t> data = make_unit(0, 8, 17);
    auto file = BaldrUnitFile::parse(data.data(), data.size());
    check(file != nullptr, "unit sections 0 and 1 parse");
    if (!file) return;
    check(file->header[0] == 24 && file->header[1] == 136 && file->header[2] == 360 &&
              file->header[3] == -7 && file->header[4] == 123 && file->header[5] == 0,
          "header words preserved; unread later offsets unrestricted");
    check(file->pre_section.empty(), "no gap bytes");
    check(file->texts[0] == "alpha" && file->texts[1] == "beta" && file->texts[2] == "gamma" &&
              file->texts[3] == "delta" && file->texts[4].empty(),
          "section0 texts in file order");
    check(file->values[0] == 40 && file->values[6] == -999 && file->values[19] == 59,
          "section0 values in file order");
    check(file->trailing.size() == 8 && file->trailing[0] == 0xa0 && file->trailing[7] == 0xa7,
          "section0 trailing bytes preserved opaque");
    check(file->section1_padding.empty(), "no section1 padding");
    check_section1(*file, "section1 records in file order");

    // A gap before section 0, section-1 padding, and bytes after header[2]
    // are all kept or ignored without disturbing section1.
    std::vector<uint8_t> gapped = make_unit(3, 0, 9, 5);
    auto g = BaldrUnitFile::parse(gapped.data(), gapped.size());
    check(g != nullptr && g->pre_section.size() == 3 && g->pre_section[2] == 0x52 &&
              g->trailing.empty() && g->texts[0] == "alpha",
          "gap preserved, empty trailing ok");
    check(g != nullptr && g->section1_padding.size() == 5 &&
              g->section1_padding[0] == 0xc0 && g->section1_padding[4] == 0xc4,
          "section1 padding before header[2] preserved opaque");
    check(g != nullptr && g->header[2] == static_cast<int32_t>(gapped.size()) - 9,
          "header[2] bounds section1 before opaque later bytes");
    if (g) check_section1(*g, "section1 records unaffected by gap and padding");

    // Padding alone (no bytes after section1).
    std::vector<uint8_t> padded = make_unit(0, 0, 0, 7);
    auto p = BaldrUnitFile::parse(padded.data(), padded.size());
    check(p != nullptr && p->section1_padding.size() == 7 &&
              p->section1_padding[6] == 0xc6,
          "section1 payload bounded by header[2] with padding accepted");
    if (p) check_section1(*p, "section1 records with padding");

    auto rejects = [&](std::vector<uint8_t> mutated, const char* what) {
        check(BaldrUnitFile::parse(mutated.data(), mutated.size()) == nullptr, what);
    };
    rejects({}, "empty input rejected");
    check(BaldrUnitFile::parse(nullptr, 0) == nullptr, "null input rejected");
    check(BaldrUnitFile::parse(data.data(), 0) == nullptr, "zero size rejected");

    // Every proper prefix of a file ending exactly at header[2] must fail.
    std::vector<uint8_t> exact = make_unit(0, 8, 0);
    bool prefix_ok = true;
    for (size_t n = 0; n < exact.size(); ++n)
        if (BaldrUnitFile::parse(exact.data(), n) != nullptr) prefix_ok = false;
    check(prefix_ok, "every truncation rejected");
    check(BaldrUnitFile::parse(exact.data(), exact.size()) != nullptr, "exact-length file parses");

    std::vector<uint8_t> bad = data;
    bad[0] = 0xff; bad[1] = 0xff; bad[2] = 0xff; bad[3] = 0xff; // H0 = -1
    rejects(bad, "negative section start rejected");
    {
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        write_u32(v, 0, 23); // H0 inside header
        rejects(v, "section start inside header rejected");
    }
    {
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        write_u32(v, 0, read_u32(v, 4) + 1); // H0 > H1
        rejects(v, "section start past section end rejected");
    }
    {
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        write_u32(v, 4, 0x7fffffff); // H1 > size
        rejects(v, "section end past input rejected");
    }
    {
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        write_u32(v, 4, -1); // H1 negative
        rejects(v, "negative section end rejected");
    }
    {
        // Section end inside the first string: no NUL before the bound.
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        write_u32(v, 4, 28);
        rejects(v, "string crossing section end rejected");
    }
    {
        // Section end one byte short of the 20th integer.
        std::vector<uint8_t> v = make_unit(0, 0, 0);
        write_u32(v, 4, read_u32(v, 4) - 1);
        rejects(v, "truncated integer rejected");
    }
    {
        // No NUL anywhere in section 0.
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        int32_t h0 = read_u32(v, 0), h1 = read_u32(v, 4);
        for (int32_t i = h0; i < h1; ++i)
            if (v[static_cast<size_t>(i)] == 0) v[static_cast<size_t>(i)] = 'A';
        rejects(v, "unterminated strings rejected");
    }

    // Section 1 bounds: fixed 224-byte payload must fit inside both header[2]
    // and the file. Overlap or truncation fails; later offsets stay unread.
    {
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        int32_t h1 = read_u32(v, 4);
        write_u32(v, 8, h1 + 223); // header[2] leaves one byte too few
        rejects(v, "section1 payload overlapping header[2] rejected");
    }
    {
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        int32_t h1 = read_u32(v, 4);
        write_u32(v, 8, h1); // header[2] == header[1]
        rejects(v, "section1 zero-length bounded region rejected");
    }
    {
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        v.resize(v.size() - 1); // file ends one byte before fixed payload
        rejects(v, "section1 truncated file rejected");
    }
    {
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        write_u32(v, 8, static_cast<int32_t>(v.size()) + 1); // header[2] > size
        rejects(v, "section1 header[2] past input rejected");
    }
    {
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        int32_t h1 = read_u32(v, 4);
        write_u32(v, 8, h1 - 1); // header[2] before header[1]
        rejects(v, "section1 header[2] before header[1] rejected");
    }
    {
        // Later offsets are not constrained by the reader.
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        write_u32(v, 12, -123456);
        write_u32(v, 16, 0x7fffffff);
        write_u32(v, 20, -1);
        auto later = BaldrUnitFile::parse(v.data(), v.size());
        check(later != nullptr && later->header[3] == -123456 &&
                  later->header[4] == 0x7fffffff && later->header[5] == -1,
              "unread later header offsets preserved without restriction");
    }
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool ends_with(const std::string& s, const char* suffix) {
    std::string low = lower(s);
    size_t n = std::strlen(suffix);
    return low.size() >= n && low.compare(low.size() - n, n, suffix) == 0;
}

// Read-only corpus check: aggregate counts only, entry names never printed.
int corpus(const char* folder) {
    std::error_code ec;
    if (!std::filesystem::is_directory(folder, ec)) {
        std::printf("corpus folder missing\n");
        return 1;
    }
    size_t seen = 0, ok = 0, fail = 0, trailing8 = 0;
    size_t section1_records = 0, section1_padding = 0;
    try {
    for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
        std::error_code fec;
        if (ec || !entry.is_regular_file(fec) || fec) continue;
        std::string path = entry.path().string();
        if (!ends_with(path, ".pac")) continue;
        std::unique_ptr<PacArchive> arc;
        try {
            arc = PacArchive::open(path);
        } catch (...) {
            continue;
        }
        if (!arc) continue;
        for (const PacEntry& e : arc->entries()) {
            if (!ends_with(e.name, ".mek")) continue;
            ++seen;
            std::vector<uint8_t> bytes;
            try {
                bytes = arc->read_entry(e);
            } catch (...) {
                ++fail;
                continue;
            }
            auto file = BaldrUnitFile::parse(bytes.data(), bytes.size());
            if (!file) {
                ++fail;
                continue;
            }
            ++ok;
            if (file->trailing.size() == 8) ++trailing8;
            section1_records += file->section1.size();
            section1_padding += file->section1_padding.size();
        }
    }
    } catch (...) {
        std::printf("corpus filesystem error\n");
        return 1;
    }
    std::printf("corpus mek seen=%zu ok=%zu fail=%zu trailing8=%zu section1_records=%zu section1_padding=%zu\n",
                seen, ok, fail, trailing8, section1_records, section1_padding);
    if (seen != 88 || ok != 88 || fail != 0 || trailing8 != 88 ||
        section1_records != 88 * BaldrUnitFile::kSection1RecordCount ||
        section1_padding != 0) return 1;
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    test_synthetic();
    if (failures != 0) {
        std::printf("synthetic failures=%d\n", failures);
        return 1;
    }
    std::printf("synthetic ok\n");
    if (argc > 1) return corpus(argv[1]);
    return 0;
}
