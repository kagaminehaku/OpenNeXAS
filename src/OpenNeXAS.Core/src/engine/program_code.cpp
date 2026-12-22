#include "program_code.h"
#include "text.h"

#include <zlib.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace nexas {

static uint32_t u16(const std::vector<uint8_t>& d, size_t at) { return at + 2 <= d.size() ? d[at] | d[at + 1] << 8 : 0u; }
static uint32_t u32(const std::vector<uint8_t>& d, size_t at) { return u16(d, at) | u16(d, at + 2) << 16; }

ProgramCode::ProgramCode(const std::string& path, const GameProfile& profile) {
    // EXE: the lists the two engines keep. A-4 (0x4c8420) has 3 functions; A-5 (0x4c9290) 10, of which 6..9 are filled in
    // while it starts (0x4959b1, 0x4959d0, 0x4728ea, 0x47290f).
    if (profile.engine_builtins == 449) functions_ = {0x498440, 0x498570, 0x498590};
    else functions_ = {0x480600, 0x480880, 0x480b60, 0x498ff0, 0x4991a0, 0x4991d0, 0x495afd, 0x495b51, 0x472ac0, 0x472b85};

    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    file_.assign(std::istreambuf_iterator<char>(in), {});
    const size_t pe = u32(file_, 0x3c);
    if (u32(file_, pe) != 0x4550) return; // "PE"
    const uint32_t base = u32(file_, pe + 52);
    const size_t table = pe + 24 + u16(file_, pe + 20);
    for (uint32_t i = 0; i < u16(file_, pe + 6); ++i) {
        const size_t s = table + 40 * i;
        sections_.push_back({base + u32(file_, s + 12), u32(file_, s + 16), u32(file_, s + 20)});
    }
}

const uint8_t* ProgramCode::at(uint32_t address) const {
    for (const Section& s : sections_)
        if (address >= s.address && address - s.address < s.size) {
            const size_t offset = size_t{s.offset} + (address - s.address);
            return offset < file_.size() ? &file_[offset] : nullptr;
        }
    return nullptr;
}

uint32_t ProgramCode::address(int n) const {
    return n >= 0 && n < static_cast<int>(functions_.size()) ? functions_[n] : 0;
}

int ProgramCode::byte(int n, int offset) const {
    const uint8_t* p = at(address(n) + static_cast<uint32_t>(offset));
    return p ? *p : 0;
}

uint32_t ProgramCode::crc(int first, int last, int start, int max_size) const {
    const uint32_t from = address(first) + static_cast<uint32_t>(start), end = address(last);
    if (end < from) return 0;
    uint32_t size = end - from;
    if (max_size >= 0) size = std::min(size, static_cast<uint32_t>(max_size));
    size = std::max(size, 1u); // EXE A-5 0x4ca27d
    const uint8_t* p = at(from);
    if (!p || !at(from + size - 1)) return 0;
    return static_cast<uint32_t>(::crc32(0, p, size));
}

} // namespace nexas
