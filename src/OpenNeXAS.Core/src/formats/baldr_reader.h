#pragma once

#include <cstdint>
#include <cstring>
#include <limits>
#include <string>

namespace nexas {

// Small bounded sequential reader shared by the BALDR combat format
// parsers (baldr_arena.cpp, baldr_unit.cpp). Every read is checked
// against the input extent before anything is copied or allocated, so a
// truncated or malformed file fails cleanly instead of overrunning.
struct BaldrReader {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;

    size_t remaining() const { return size - pos; }

    bool bytes(size_t count, const uint8_t*& out) {
        if (count > remaining()) return false;
        out = data + pos;
        pos += count;
        return true;
    }

    bool i32(int32_t& out) {
        const uint8_t* p = nullptr;
        if (!bytes(4, p)) return false;
        uint32_t v = p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24);
        out = static_cast<int32_t>(v);
        return true;
    }

    // A non-negative i32 count whose element bytes fit in what is left.
    // Checked before any allocation is sized by the count.
    bool count(size_t elem_size, size_t& out_count) {
        int32_t n = 0;
        if (!i32(n) || n < 0) return false;
        size_t need = 0;
        if (elem_size != 0 && static_cast<size_t>(n) > std::numeric_limits<size_t>::max() / elem_size)
            return false;
        need = static_cast<size_t>(n) * elem_size;
        if (need > remaining()) return false;
        out_count = static_cast<size_t>(n);
        return true;
    }

    // NUL-terminated string of at most max_len bytes, bounded by the
    // reader's end. Pass SIZE_MAX for no limit beyond the extent.
    bool cstr(size_t max_len, std::string& out) {
        size_t limit = remaining();
        if (max_len < limit) limit = max_len + 1;
        const uint8_t* base = data + pos;
        const uint8_t* nul = static_cast<const uint8_t*>(std::memchr(base, 0, limit));
        if (!nul) return false;
        out.assign(reinterpret_cast<const char*>(base), static_cast<size_t>(nul - base));
        pos += static_cast<size_t>(nul - base) + 1;
        return true;
    }

    bool at_end() const { return pos == size; }
};

} // namespace nexas
