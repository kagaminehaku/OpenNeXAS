// BALDR SKY combat arena formats (Dive1: arena parser 0x42c560, index
// manager 0x565a50 / row parser 0x564ac0 / subparser 0x517ce0): synthetic
// in-memory fixtures only. With a game folder argument the test also runs
// a read-only corpus check over its archives and prints aggregate counts
// only (no entry names, file contents or save data are touched).
#include "baldr_arena.h"
#include "pac_archive.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <utility>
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
    void record16(uint8_t base) {
        for (int i = 0; i < 16; ++i) u8(static_cast<uint8_t>(base + i));
    }
};

// A minimal arena file exercising every section, with section C's zero
// pair in the middle so the effective count stops early.
std::vector<uint8_t> make_arena() {
    Builder b;
    b.cstr("MAPDATA123456789"); // 16-byte header token
    b.u32(2);
    b.u32(3);
    for (int i = 0; i < 6; ++i) { // cells
        b.u32(100 + i);
        b.u32(-i);
        b.u8(static_cast<uint8_t>(i));
        b.u8(static_cast<uint8_t>(10 + i));
    }
    b.u32(1);
    b.record16(0x40); // section B
    b.u32(3); // section C as stored
    b.u32(5); b.u32(6);
    b.u32(0); b.u32(0);
    b.u32(7); b.u32(8);
    b.u32(1); // section D
    b.u32(-1); b.u32(2);
    const int32_t e_counts[3] = {1, 0, 2};
    for (int32_t n : e_counts) {
        b.u32(n);
        for (int32_t i = 0; i < n; ++i) b.record16(static_cast<uint8_t>(0x50 + i));
    }
    for (int i = 0; i < 8; ++i) { // labeled sections
        char text[8];
        std::snprintf(text, sizeof(text), "t%d", i);
        b.cstr(i == 3 ? "" : text);
        for (int32_t v = 0; v < 5; ++v) b.u32(i * 10 + v);
    }
    b.u32(2); // section F, group 0
    b.u32(1); b.u32(2); b.u32(3);
    b.u32(-4); b.u32(5); b.u32(6);
    for (int g = 1; g < 9; ++g) b.u32(0);
    b.cstr("trailer-g");
    b.cstr("");
    return b.data;
}

std::vector<uint8_t> make_index() {
    Builder b;
    b.u32(3); // rows
    b.u32(0); // row 0: flag only
    b.u32(7); // row 1
    b.cstr("one");
    b.cstr("two");
    b.cstr("three");
    b.u32(-9);
    b.u32(1);
    b.record16(0x60);
    b.u32(2); // group 0, empty counted item then 2 values
    b.u32(0);
    b.u32(2); b.u32(4); b.u32(5);
    b.u32(0); // group 1
    b.u32(1); // group 2
    b.u32(1); b.u32(9);
    b.u32(1); // row 2
    b.cstr("");
    b.cstr("");
    b.cstr("");
    b.u32(0);
    b.u32(0);
    b.u32(0);
    b.u32(0);
    b.u32(0);
    return b.data;
}

void test_arena_synthetic() {
    std::vector<uint8_t> data = make_arena();
    auto file = ArenaFile::parse(data.data(), data.size());
    check(file != nullptr, "arena parses");
    if (!file) return;
    check(file->header == "MAPDATA123456789", "arena header bytes kept");
    check(file->width == 2 && file->height == 3, "arena dimensions");
    check(file->cells.size() == 6, "arena cell count");
    check(file->cells[2].values[0] == 102 && file->cells[2].values[1] == -2 &&
              file->cells[2].bytes[0] == 2 && file->cells[2].bytes[1] == 12,
          "arena cell fields");
    check(file->section_b.size() == 1 && file->section_b[0].bytes[15] == 0x4f, "section B bytes");
    check(file->section_c_stored == 3 && file->section_c.size() == 1 &&
              file->section_c[0].values[0] == 5 && file->section_c[0].values[1] == 6,
          "section C truncation");
    check(file->section_d.size() == 1 && file->section_d[0].values[0] == -1, "section D");
    check(file->sections_e[0].size() == 1 && file->sections_e[1].empty() &&
              file->sections_e[2].size() == 2,
          "section E groups");
    check(file->labeled[0].text == "t0" && file->labeled[3].text.empty() &&
              file->labeled[7].values[4] == 74,
          "labeled sections");
    check(file->sections_f[0].size() == 2 && file->sections_f[0][1].values[0] == -4 &&
              file->sections_f[8].empty(),
          "section F groups");
    check(file->trailer_g == "trailer-g" && file->trailer_h.empty(), "trailers");

    auto rejects = [&](std::vector<uint8_t> mutated, const char* what) {
        check(ArenaFile::parse(mutated.data(), mutated.size()) == nullptr, what);
    };
    rejects({}, "empty arena rejected");
    check(ArenaFile::parse(nullptr, 0) == nullptr, "null arena rejected");

    std::vector<uint8_t> bad = data;
    bad[0] = 'X';
    rejects(bad, "bad magic rejected");

    {
        Builder b2;
        b2.cstr("MAPDATA12345678"); // 15 bytes
        bad.assign(b2.data.begin(), b2.data.end());
        bad.insert(bad.end(), data.begin() + 17, data.end());
        rejects(bad, "15-byte header rejected");
    }

    bad = data;
    bad.pop_back();
    rejects(bad, "truncated arena rejected");

    bad = data;
    bad.push_back(0);
    rejects(bad, "trailing byte rejected");

    bad = data;
    bad[17] = 0xff; bad[18] = 0xff; bad[19] = 0xff; bad[20] = 0x7f; // width = INT_MAX
    rejects(bad, "huge width rejected");

    bad = data;
    bad[17] = 0xff; bad[18] = 0xff; bad[19] = 0xff; bad[20] = 0xff; // width = -1
    rejects(bad, "negative width rejected");

    // Section B count at offset 17 + 8 + 6*10 = 85: make it negative / huge.
    bad = data;
    bad[85] = 0xff; bad[86] = 0xff; bad[87] = 0xff; bad[88] = 0xff;
    rejects(bad, "negative count rejected");
    bad = data;
    bad[85] = 0x40; bad[86] = 0x42; bad[87] = 0x0f; bad[88] = 0x00; // 1,000,000
    rejects(bad, "oversized count rejected");
}

void test_index_synthetic() {
    std::vector<uint8_t> data = make_index();
    auto index = ArenaIndex::parse(data.data(), data.size());
    check(index != nullptr, "index parses");
    if (!index) return;
    check(index->rows.size() == 3 && index->present_count() == 2, "index rows");
    check(index->rows[0].flag == 0 && index->rows[0].texts[0].empty(), "empty row stays empty");
    check(index->rows[1].texts[2] == "three" && index->rows[1].field == -9, "row texts/field");
    check(index->rows[1].records.size() == 1 && index->rows[1].records[0].bytes[0] == 0x60,
          "row records");
    check(index->rows[1].groups[0].size() == 2 && index->rows[1].groups[0][0].count == 0 &&
              index->rows[1].groups[0][1].values.size() == 2 &&
              index->rows[1].groups[0][1].values[1] == 5,
          "row groups");
    check(index->rows[2].flag == 1 && index->rows[2].groups[2].empty(), "last row");

    auto rejects = [&](std::vector<uint8_t> mutated, const char* what) {
        check(ArenaIndex::parse(mutated.data(), mutated.size()) == nullptr, what);
    };
    rejects({}, "empty index rejected");
    std::vector<uint8_t> bad = data;
    bad.pop_back();
    rejects(bad, "truncated index rejected");
    bad = data;
    bad.push_back(0);
    rejects(bad, "trailing index byte rejected");
    bad = data;
    bad[0] = 0xff; bad[1] = 0xff; bad[2] = 0xff; bad[3] = 0xff; // row count -1
    rejects(bad, "negative row count rejected");
    bad = data;
    bad[0] = 0x40; bad[1] = 0x42; bad[2] = 0x0f; bad[3] = 0x00; // 1,000,000 rows
    rejects(bad, "oversized row count rejected");

    // Memory-budget guards: enough bytes on disk to pass the remaining-size
    // checks, but the parsed objects would exceed the documented budget
    // (zero-flag rows and empty counted items amplify the most).
    {
        Builder zeros;
        zeros.u32(1000000);
        for (int i = 0; i < 1000000; ++i) zeros.u32(0);
        rejects(zeros.data, "zero-row budget rejected");
    }
    {
        Builder items;
        items.u32(1);
        items.u32(1); // present row
        items.cstr("");
        items.cstr("");
        items.cstr("");
        items.u32(0);
        items.u32(0); // no records
        items.u32(1000000); // group 0 item count
        for (int i = 0; i < 1000000; ++i) items.u32(0); // each item: count word 0
        rejects(items.data, "empty-group budget rejected");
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

// Calls fn(path) for each regular file directly in dir, error_code-guarded
// so a bad entry never throws out of the corpus check.
template <typename F>
void for_each_regular_file(const std::filesystem::path& dir, F& fn) {
    std::error_code ec;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code fec;
        if (!it->is_regular_file(fec)) continue;
        fn(it->path());
    }
}

// Read-only corpus check: aggregate counts only. Archives are mounted in
// engine order (engine.cpp mount_pac/mount_dive1): top-level *.pac files
// in the game root first, then the Dive1 subdirectory's visual/voice
// archives appended under the same stems, with the root copy of an entry
// name winning within an archive. Only the root and that one intended
// subdirectory are read (no recursive crawl, no save directories).
int corpus(const char* folder) {
    try {
    std::error_code ec;
    std::filesystem::path root(folder);
    if (!std::filesystem::is_directory(root, ec)) {
        std::printf("corpus folder missing\n");
        return 1;
    }
    std::map<std::string, std::vector<std::string>> mounts; // stem -> paths, root first
    {
        std::vector<std::pair<std::string, std::string>> root_pacs;
        auto collect_root = [&](const std::filesystem::path& p) {
            std::string path = p.string();
            if (ends_with(path, ".pac"))
                root_pacs.emplace_back(lower(p.stem().string()), path);
        };
        for_each_regular_file(root, collect_root);
        std::sort(root_pacs.begin(), root_pacs.end());
        for (const auto& [stem, path] : root_pacs) mounts[stem].push_back(path);
    }
    {
        std::filesystem::path dive1;
        for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code fec;
            if (it->is_directory(fec) && lower(it->path().filename().string()) == "dive1") {
                dive1 = it->path();
                break;
            }
        }
        if (!dive1.empty()) {
            auto collect_overlay = [&](const std::filesystem::path& p) {
                std::string stem = lower(p.stem().string());
                if (ends_with(p.string(), ".pac") && (stem == "visual" || stem == "voice"))
                    mounts[stem].push_back(p.string());
            };
            for_each_regular_file(dive1, collect_overlay);
        }
    }
    size_t arena_ok = 0, arena_fail = 0;
    size_t index_candidates = 0, index_hits = 0;
    bool index_found = false;
    std::set<std::string> arena_bases;
    std::vector<std::string> candidate_bases;
    for (const auto& [stem, paths] : mounts) {
        (void)stem;
        std::set<std::string> seen_in_archive; // root copy wins, as in the engine
        for (const std::string& path : paths) {
            std::unique_ptr<PacArchive> arc;
            try {
                arc = PacArchive::open(path);
            } catch (...) {
                continue;
            }
            if (!arc) continue;
            for (const PacEntry& e : arc->entries()) {
                bool is_arena = ends_with(e.name, ".map");
                bool is_index_kind = ends_with(e.name, ".dat") || ends_with(e.name, ".grp");
                if (!is_arena && !is_index_kind) continue;
                if (!seen_in_archive.insert(lower(e.name)).second) continue;
                std::vector<uint8_t> bytes;
                try {
                    bytes = arc->read_entry(e);
                } catch (...) {
                    if (is_arena) ++arena_fail;
                    continue;
                }
                if (bytes.empty()) {
                    if (is_arena) ++arena_fail;
                    continue;
                }
                try {
                    if (is_arena) {
                        if (ArenaFile::parse(bytes.data(), bytes.size())) {
                            ++arena_ok;
                            std::string base = lower(e.name);
                            base.resize(base.size() - 4);
                            arena_bases.insert(base);
                        } else {
                            ++arena_fail;
                        }
                    } else if (!index_found) {
                        auto index = ArenaIndex::parse(bytes.data(), bytes.size());
                        if (index) {
                            ++index_candidates;
                            if (index->rows.size() == 353 && index->present_count() == 203) {
                                index_found = true;
                                for (const ArenaIndexRow& row : index->rows)
                                    if (row.flag != 0)
                                        candidate_bases.push_back(lower(row.texts[2]));
                            }
                        }
                    }
                } catch (...) {
                    if (is_arena) ++arena_fail;
                }
            }
        }
    }
    for (const std::string& base : candidate_bases)
        if (arena_bases.count(base)) ++index_hits;
    std::printf("corpus arena ok=%zu fail=%zu distinct_bases=%zu index_candidates=%zu index_found=%d basename_hits=%zu\n",
                arena_ok, arena_fail, arena_bases.size(), index_candidates, index_found ? 1 : 0, index_hits);
    if (arena_ok != 203 || arena_fail != 0) return 1;
    if (!index_found || index_hits != 203) return 1;
    return 0;
    } catch (...) {
        std::printf("corpus error\n");
        return 1;
    }
}

} // namespace

int main(int argc, char** argv) {
    test_arena_synthetic();
    test_index_synthetic();
    if (failures != 0) {
        std::printf("synthetic failures=%d\n", failures);
        return 1;
    }
    std::printf("synthetic ok\n");
    if (argc > 1) return corpus(argv[1]);
    return 0;
}
