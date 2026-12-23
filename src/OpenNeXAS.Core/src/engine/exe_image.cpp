#include "exe_image.h"

#include <filesystem>
#include <fstream>
#include <iterator>

namespace nexas {

static uint32_t u16(const std::vector<uint8_t>& d, size_t at) { return at + 2 <= d.size() ? d[at] | d[at + 1] << 8 : 0u; }
static uint32_t u32(const std::vector<uint8_t>& d, size_t at) { return u16(d, at) | u16(d, at + 2) << 16; }

ExeImage::ExeImage(const std::string& path) {
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    file_.assign(std::istreambuf_iterator<char>(in), {});
    const size_t pe = u32(file_, 0x3c);
    if (u32(file_, pe) != 0x4550) return; // "PE"
    built_ = u32(file_, pe + 8);
    const uint32_t base = u32(file_, pe + 52);
    const size_t table = pe + 24 + u16(file_, pe + 20);
    for (uint32_t i = 0; i < u16(file_, pe + 6); ++i) {
        const size_t s = table + 40 * i;
        sections_.push_back({base + u32(file_, s + 12), u32(file_, s + 16), u32(file_, s + 20)});
    }
}

const uint8_t* ExeImage::at(uint32_t address) const {
    for (const Section& s : sections_)
        if (address >= s.address && address - s.address < s.size) {
            const size_t offset = size_t{s.offset} + (address - s.address);
            return offset < file_.size() ? &file_[offset] : nullptr;
        }
    return nullptr;
}

std::string ExeImage::string_at(uint32_t address) const {
    std::string s;
    for (const uint8_t* p = at(address); p && *p; p = at(++address)) s += static_cast<char>(*p);
    return s;
}

} // namespace nexas
