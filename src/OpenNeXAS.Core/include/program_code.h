#pragma once

#include "profile.h"

#include <cstdint>
#include <string>
#include <vector>

namespace nexas {

// The code of a single edition's engine (main.bin), for the builtins that read it (Majikoi A 0x00b..0x00d): the scripts of
// A-4 and A-5 compare the CRC-32 of a few of its functions with their own numbers.
class ProgramCode {
public:
    ProgramCode() = default;
    ProgramCode(const std::string& path, const GameProfile& profile);

    // Where function n of the engine's list starts; 0 when there is no such function.
    uint32_t address(int n) const;
    // The byte at address(n) + offset; 0 outside the file.
    int byte(int n, int offset) const;
    // CRC-32 from address(first) + start up to address(last), of no more than max_size bytes when it is not negative.
    uint32_t crc(int first, int last, int start, int max_size) const;

private:
    struct Section {
        uint32_t address, size, offset;
    };
    const uint8_t* at(uint32_t address) const;

    std::vector<uint8_t> file_;
    std::vector<Section> sections_;
    std::vector<uint32_t> functions_;
};

} // namespace nexas
