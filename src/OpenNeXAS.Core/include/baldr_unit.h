#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace nexas {

// One opaque 8-byte record of unit data section 1, kept as two i32 words in
// file order. The exe loads the section as 28 raw 8-byte elements (0x5696b0
// resizes the vector at unit+0x40 to 0x1c elements via 0x56c040, gets each
// stride-8 element via 0x53f740 and reads 8 bytes with 0x6b7970) and no
// meaning is assigned to either word here.
struct BaldrUnitPair {
    std::array<int32_t, 2> values{};
};

// BALDR SKY combat unit metadata file, section 0 and section 1. The six i32
// header words are the section offsets: 0x569470 resizes the offset table to
// 6 and reads header[0..5] sequentially into it (0x6b7c40 -> 0x6b7970), and
// each section loader seeks to its entry via 0x56b320/0x6b7380. File order:
//
// - header[0]..header[1]: section 0 (loader 0x5674f0, record ctor 0x56ad00,
//   string reader 0x6b7b10, int reader 0x6b7970): 5 NUL-terminated strings,
//   then 20 i32 values in file order, then any remaining section-0 bytes kept
//   opaque. The exe reads exactly those strings and integers and nothing more
//   in this loader.
// - header[1]..header[2]: section 1 (loader 0x5696b0): exactly 28 records of
//   8 bytes (224 bytes) in file order, then any padding up to header[2] kept
//   opaque. The exe reads the fixed 224 bytes from header[1] without
//   consulting header[2], so a strict reader requires the fixed payload to
//   fit inside both header[2] and the file. Padding after the fixed payload
//   is allowed.
// - header[2].. onwards: later sections are not interpreted; header[3..5]
//   are preserved but not validated here.
struct BaldrUnitFile {
    static constexpr size_t kSection1RecordCount = 0x1c; // 28 elements at 0x5697a5
    static constexpr size_t kSection1RecordBytes = 8;    // stride 8 at 0x53f740, read size 8 at 0x5697b0
    static constexpr size_t kSection1Bytes = kSection1RecordCount * kSection1RecordBytes; // 224

    std::array<int32_t, 6> header{}; // file words, kept as stored
    std::vector<uint8_t> pre_section; // bytes between header and section 0, opaque
    std::array<std::string, 5> texts; // raw bytes, file order (not converted)
    std::array<int32_t, 20> values{}; // file order; meanings not yet traced
    std::vector<uint8_t> trailing; // section-0 bytes after the 20 values, opaque
    std::array<BaldrUnitPair, kSection1RecordCount> section1{}; // raw 8-byte records, file order
    std::vector<uint8_t> section1_padding; // section-1 bytes between the fixed payload and header[2]

    // Parses sections 0 and 1 of one unit metadata file. Returns nullptr, with
    // nothing partially returned, on any truncation or invalid offset,
    // including a section-1 payload that does not fit before header[2] or the
    // end of the input.
    static std::unique_ptr<BaldrUnitFile> parse(const uint8_t* data, size_t size);
};

} // namespace nexas
