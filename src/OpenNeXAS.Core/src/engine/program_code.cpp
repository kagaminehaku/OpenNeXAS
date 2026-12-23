#include "program_code.h"

#include <zlib.h>

#include <algorithm>

namespace nexas {

ProgramCode::ProgramCode(const std::string& path, const GameProfile& profile) : exe_(path) {
    // EXE: the lists the two engines keep. A-4 (0x4c8420) has 3 functions; A-5 (0x4c9290) 10, of which 6..9 are filled in
    // while it starts (0x4959b1, 0x4959d0, 0x4728ea, 0x47290f).
    if (profile.engine_builtins == 449) functions_ = {0x498440, 0x498570, 0x498590};
    else functions_ = {0x480600, 0x480880, 0x480b60, 0x498ff0, 0x4991a0, 0x4991d0, 0x495afd, 0x495b51, 0x472ac0, 0x472b85};
}

uint32_t ProgramCode::address(int n) const {
    return n >= 0 && n < static_cast<int>(functions_.size()) ? functions_[n] : 0;
}

int ProgramCode::byte(int n, int offset) const {
    const uint8_t* p = exe_.at(address(n) + static_cast<uint32_t>(offset));
    return p ? *p : 0;
}

uint32_t ProgramCode::crc(int first, int last, int start, int max_size) const {
    const uint32_t from = address(first) + static_cast<uint32_t>(start), end = address(last);
    if (end < from) return 0;
    uint32_t size = end - from;
    if (max_size >= 0) size = std::min(size, static_cast<uint32_t>(max_size));
    size = std::max(size, 1u); // EXE A-5 0x4ca27d
    const uint8_t* p = exe_.at(from);
    if (!p || !exe_.at(from + size - 1)) return 0;
    return static_cast<uint32_t>(::crc32(0, p, size));
}

} // namespace nexas
