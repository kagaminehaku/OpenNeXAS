#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nexas {

// A game's program file, read by the addresses its own code uses. Nothing here runs it.
class ExeImage {
public:
    ExeImage() = default;
    explicit ExeImage(const std::string& path);

    // The byte at an address, up to the end of its section; null outside the file.
    const uint8_t* at(uint32_t address) const;
    // The NUL-terminated string at an address, "" when there is none.
    std::string string_at(uint32_t address) const;
    // The build time in the header; 0 when the file is not a program.
    uint32_t built() const { return built_; }

private:
    struct Section {
        uint32_t address, size, offset;
    };
    std::vector<uint8_t> file_;
    std::vector<Section> sections_;
    uint32_t built_ = 0;
};

} // namespace nexas
