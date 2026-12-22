#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace nexas {

// BALDR SKY combat arena files (Dive1 parser 0x42c560, extension dispatch in
// loader 0x566690). Layout below is the file order read there; section
// contents are kept opaque because their meaning is only in the (not yet
// ported) combat code. All counts are i32 in the file and are validated
// against the remaining input before anything is allocated.

struct ArenaCell { // 2 x i32, 2 x u8, in file order
    std::array<int32_t, 2> values{};
    std::array<uint8_t, 2> bytes{};
};

struct ArenaWords8 { // one 8-byte record, as 2 x i32
    std::array<int32_t, 2> values{};
};

struct ArenaRecord16 { // opaque 16-byte record, kept byte for byte
    std::array<uint8_t, 16> bytes{};
};

struct ArenaRecord12 { // one 12-byte record, as 3 x i32
    std::array<int32_t, 3> values{};
};

struct ArenaLabeled { // NUL-terminated string followed by 5 x i32
    std::string text;
    std::array<int32_t, 5> values{};
};

struct ArenaFile {
    std::string header; // 16-byte token (see baldr_arena.cpp)
    int32_t width = 0;
    int32_t height = 0;
    std::vector<ArenaCell> cells; // width * height, row-major file order
    std::vector<ArenaRecord16> section_b;
    // Section C as stored, cut at the first (0, 0) record exactly like the
    // exe (0x42c990..0x42c9e5); section_c_stored keeps the file count.
    std::vector<ArenaWords8> section_c;
    int32_t section_c_stored = 0;
    std::vector<ArenaWords8> section_d;
    std::array<std::vector<ArenaRecord16>, 3> sections_e;
    std::array<ArenaLabeled, 8> labeled;
    std::array<std::vector<ArenaRecord12>, 9> sections_f;
    std::string trailer_g;
    std::string trailer_h;

    // Parses one arena file. Returns nullptr, with nothing partially
    // returned, on any truncation, invalid count or trailing bytes.
    static std::unique_ptr<ArenaFile> parse(const uint8_t* data, size_t size);
};

// Arena index table (Dive1 manager init 0x565a50, row parser 0x564ac0,
// nested-count subparser 0x517ce0). Rows whose flag word is 0 carry no
// further data in the file.

struct ArenaCountedWords { // u32 k followed by k x i32
    int32_t count = 0;
    std::vector<int32_t> values;
};

struct ArenaIndexRow {
    int32_t flag = 0; // 0 = row has no further fields
    std::array<std::string, 3> texts;
    int32_t field = 0;
    std::vector<ArenaRecord16> records;
    std::array<std::vector<ArenaCountedWords>, 3> groups;
};

struct ArenaIndex {
    std::vector<ArenaIndexRow> rows;

    size_t present_count() const; // rows with flag != 0

    // Parses one index table, all-or-nothing like ArenaFile::parse.
    static std::unique_ptr<ArenaIndex> parse(const uint8_t* data, size_t size);
};

} // namespace nexas
