// BALDR SKY combat unit metadata, section 0 only (Dive1 loader 0x5674f0,
// ctor 0x56ad00, string reader 0x6b7b10, int reader 0x6b7970): synthetic
// in-memory fixtures. With a game folder argument the test also runs a
// read-only corpus check over its archives and prints aggregate counts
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

// Whole file: 6-word header (H0 = section0 start, H1 = its end; H2..H5 are
// preserved but not interpreted here), optional gap before section 0, then
// section 0, then optional opaque bytes belonging to later sections.
std::vector<uint8_t> make_unit(size_t gap, size_t trailing, size_t after) {
    std::vector<uint8_t> sec = make_section0(trailing);
    Builder b;
    int32_t start = static_cast<int32_t>(24 + gap);
    b.u32(start);
    b.u32(start + static_cast<int32_t>(sec.size()));
    b.u32(9999);
    b.u32(-7);
    b.u32(123);
    b.u32(0);
    for (size_t i = 0; i < gap; ++i) b.u8(static_cast<uint8_t>(0x50 + i));
    b.bytes(sec.data(), sec.size());
    for (size_t i = 0; i < after; ++i) b.u8(0xee);
    return b.data;
}

void test_synthetic() {
    std::vector<uint8_t> data = make_unit(0, 8, 17);
    auto file = BaldrUnitFile::parse(data.data(), data.size());
    check(file != nullptr, "unit section0 parses");
    if (!file) return;
    check(file->header[0] == 24 && file->header[2] == 9999 && file->header[3] == -7 &&
              file->header[4] == 123 && file->header[5] == 0,
          "header words preserved");
    check(file->pre_section.empty(), "no gap bytes");
    check(file->texts[0] == "alpha" && file->texts[1] == "beta" && file->texts[2] == "gamma" &&
              file->texts[3] == "delta" && file->texts[4].empty(),
          "section0 texts in file order");
    check(file->values[0] == 40 && file->values[6] == -999 && file->values[19] == 59,
          "section0 values in file order");
    check(file->trailing.size() == 8 && file->trailing[0] == 0xa0 && file->trailing[7] == 0xa7,
          "section0 trailing bytes preserved opaque");

    // A gap before section 0 and an empty trailing region are both kept.
    std::vector<uint8_t> gapped = make_unit(3, 0, 0);
    auto g = BaldrUnitFile::parse(gapped.data(), gapped.size());
    check(g != nullptr && g->pre_section.size() == 3 && g->pre_section[2] == 0x52 &&
              g->trailing.empty() && g->texts[0] == "alpha",
          "gap preserved, empty trailing ok");

    auto rejects = [&](std::vector<uint8_t> mutated, const char* what) {
        check(BaldrUnitFile::parse(mutated.data(), mutated.size()) == nullptr, what);
    };
    rejects({}, "empty input rejected");
    check(BaldrUnitFile::parse(nullptr, 0) == nullptr, "null input rejected");
    check(BaldrUnitFile::parse(data.data(), 0) == nullptr, "zero size rejected");

    // Every proper prefix of a file ending exactly at section 0 must fail.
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
        v[0] = 23; v[1] = 0; v[2] = 0; v[3] = 0; // H0 inside header
        rejects(v, "section start inside header rejected");
    }
    {
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        v[0] = 0x00; v[1] = 0x01; v[2] = 0; v[3] = 0; // H0 = 256 > H1
        rejects(v, "section start past section end rejected");
    }
    {
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        v[4] = 0xff; v[5] = 0xff; v[6] = 0xff; v[7] = 0x7f; // H1 = INT32_MAX > size
        rejects(v, "section end past input rejected");
    }
    {
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        v[4] = 0xff; v[5] = 0xff; v[6] = 0xff; v[7] = 0xff; // H1 = -1
        rejects(v, "negative section end rejected");
    }
    {
        // Section end inside the first string: no NUL before the bound.
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        v[4] = 28; v[5] = 0; v[6] = 0; v[7] = 0;
        rejects(v, "string crossing section end rejected");
    }
    {
        // Section end one byte short of the 20th integer.
        std::vector<uint8_t> v = make_unit(0, 0, 0);
        int32_t end = static_cast<int32_t>(v.size()) - 1;
        v[4] = static_cast<uint8_t>(end);
        v[5] = static_cast<uint8_t>(end >> 8);
        v[6] = static_cast<uint8_t>(end >> 16);
        v[7] = static_cast<uint8_t>(end >> 24);
        rejects(v, "truncated integer rejected");
    }
    {
        // No NUL anywhere in section 0.
        std::vector<uint8_t> v = make_unit(0, 8, 0);
        for (size_t i = 24; i < v.size(); ++i)
            if (v[i] == 0) v[i] = 'A';
        rejects(v, "unterminated strings rejected");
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
        }
    }
    } catch (...) {
        std::printf("corpus filesystem error\n");
        return 1;
    }
    std::printf("corpus mek seen=%zu ok=%zu fail=%zu trailing8=%zu\n", seen, ok, fail, trailing8);
    if (seen != 88 || ok != 88 || fail != 0 || trailing8 != 88) return 1;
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
