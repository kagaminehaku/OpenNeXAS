#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace nexas {

// BALDR SKY combat unit metadata file, section 0 only (Dive1 loader
// 0x5674f0, record ctor 0x56ad00, string reader 0x6b7b10, int reader
// 0x6b7970). File order: a 6-word i32 header; opaque bytes up to the
// section-0 offset held in header word 0; section 0 proper, bounded by
// header word 1 -- 5 NUL-terminated strings, then 20 i32 values in file
// order, then any remaining section-0 bytes kept opaque. The exe reads
// exactly those strings and integers and nothing more here, so no meaning
// is assigned to the individual values, to header words 2..5, or to any
// later section: bytes past header word 1 are not interpreted at all.
struct BaldrUnitFile {
    std::array<int32_t, 6> header{}; // file words, kept as stored
    std::vector<uint8_t> pre_section; // bytes between header and section 0, opaque
    std::array<std::string, 5> texts; // raw bytes, file order (not converted)
    std::array<int32_t, 20> values{}; // file order; meanings not yet traced
    std::vector<uint8_t> trailing; // section-0 bytes after the 20 values, opaque

    // Parses section 0 of one unit metadata file. Returns nullptr, with
    // nothing partially returned, on any truncation or invalid offset.
    static std::unique_ptr<BaldrUnitFile> parse(const uint8_t* data, size_t size);
};

} // namespace nexas
