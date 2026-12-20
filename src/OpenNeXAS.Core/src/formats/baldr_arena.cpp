#include "baldr_arena.h"
#include "baldr_reader.h"

#include <cstring>
#include <limits>
#include <utility>

namespace nexas {
namespace {

constexpr size_t kMaxString = 256; // observed <= 26; the exe reads into fixed buffers
constexpr char kHeaderMagic[8] = "MAPDATA"; // strncmp(..., 7) at 0x42c60f against 0x6ee21c

bool mul_ok(size_t a, size_t b, size_t& out) {
    if (a != 0 && b > std::numeric_limits<size_t>::max() / a) return false;
    out = a * b;
    return true;
}

// Practical parsed-data budget for the index only. A zero-flag row costs
// 4 bytes in the file but a full row object in memory, and an empty
// counted item likewise, so counts alone do not bound memory. The shipped
// index (353 rows, 203 present, 176,876 bytes on disk) parses to well
// under 1 MiB by this accounting; 16 MiB leaves generous headroom for
// larger tables while capping amplification (e.g. at most ~budget /
// sizeof(row) empty rows are ever retained).
constexpr size_t kIndexMemoryBudget = 16 * 1024 * 1024;

struct Budget {
    size_t limit = 0;
    size_t used = 0;
    bool charge(size_t n) {
        if (n > limit - used) return false;
        used += n;
        return true;
    }
    bool charge_mul(size_t a, size_t b) {
        size_t n = 0;
        return mul_ok(a, b, n) && charge(n);
    }
};

bool read_words8(BaldrReader& r, std::vector<ArenaWords8>& out) {
    size_t n = 0;
    if (!r.count(8, n)) return false;
    out.resize(n);
    for (size_t i = 0; i < n; ++i)
        for (int32_t& v : out[i].values)
            if (!r.i32(v)) return false;
    return true;
}

bool read_records16(BaldrReader& r, std::vector<ArenaRecord16>& out, Budget* budget = nullptr) {
    size_t n = 0;
    if (!r.count(16, n)) return false;
    if (budget && !budget->charge_mul(n, sizeof(ArenaRecord16))) return false;
    out.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* p = nullptr;
        if (!r.bytes(16, p)) return false;
        std::memcpy(out[i].bytes.data(), p, 16);
    }
    return true;
}

} // namespace

std::unique_ptr<ArenaFile> ArenaFile::parse(const uint8_t* data, size_t size) {
    if (!data) return nullptr;
    BaldrReader r{data, size, 0};
    auto file = std::make_unique<ArenaFile>();

    // Header token: read as a string (0x6b7bc0 at 0x42c5fe), first seven
    // bytes checked at 0x42c60f; every shipped file has a 16-byte token.
    if (!r.cstr(kMaxString, file->header) || file->header.size() != 16 ||
        std::memcmp(file->header.data(), kHeaderMagic, 7) != 0)
        return nullptr;
    if (!r.i32(file->width) || !r.i32(file->height) || file->width < 0 || file->height < 0)
        return nullptr;

    // Cell grid (0x42c6fe): w*h records of i32, i32, u8, u8.
    size_t cells = 0;
    if (!mul_ok(static_cast<size_t>(file->width), static_cast<size_t>(file->height), cells) ||
        cells > r.remaining() / 10)
        return nullptr;
    file->cells.resize(cells);
    for (size_t i = 0; i < cells; ++i) {
        ArenaCell& c = file->cells[i];
        if (!r.i32(c.values[0]) || !r.i32(c.values[1])) return nullptr;
        const uint8_t* p = nullptr;
        if (!r.bytes(2, p)) return nullptr;
        c.bytes = {p[0], p[1]};
    }

    if (!read_records16(r, file->section_b)) return nullptr; // 0x42c79c

    // Section C (0x42c91c): all stored records are consumed, then the
    // effective count stops at the first (0, 0) record.
    {
        std::vector<ArenaWords8> stored;
        if (!read_words8(r, stored)) return nullptr;
        file->section_c_stored = static_cast<int32_t>(stored.size());
        size_t effective = stored.size();
        for (size_t i = 0; i < stored.size(); ++i) {
            if (stored[i].values[0] == 0 && stored[i].values[1] == 0) {
                effective = i;
                break;
            }
        }
        stored.resize(effective);
        file->section_c = std::move(stored);
    }

    if (!read_words8(r, file->section_d)) return nullptr; // 0x42ca03

    for (auto& group : file->sections_e) // 3 groups, 0x42ca85
        if (!read_records16(r, group)) return nullptr;

    for (auto& entry : file->labeled) { // 8 entries, 0x42cb13
        if (!r.cstr(kMaxString, entry.text)) return nullptr;
        for (int32_t& v : entry.values)
            if (!r.i32(v)) return nullptr;
    }

    for (auto& group : file->sections_f) { // 9 groups, 0x42cb92; 12-byte records
        size_t n = 0;
        if (!r.count(12, n)) return nullptr;
        group.resize(n);
        for (size_t i = 0; i < n; ++i)
            for (int32_t& v : group[i].values)
                if (!r.i32(v)) return nullptr;
    }

    if (!r.cstr(kMaxString, file->trailer_g)) return nullptr; // 0x42ccf5
    if (!r.cstr(kMaxString, file->trailer_h)) return nullptr; // 0x42cf17
    if (!r.at_end()) return nullptr;
    return file;
}

size_t ArenaIndex::present_count() const {
    size_t n = 0;
    for (const ArenaIndexRow& row : rows)
        if (row.flag != 0) ++n;
    return n;
}

std::unique_ptr<ArenaIndex> ArenaIndex::parse(const uint8_t* data, size_t size) {
    if (!data) return nullptr;
    BaldrReader r{data, size, 0};
    auto index = std::make_unique<ArenaIndex>();
    Budget budget{kIndexMemoryBudget, 0};

    int32_t row_count = 0;
    if (!r.i32(row_count) || row_count < 0 ||
        static_cast<size_t>(row_count) > r.remaining() / 4)
        return nullptr;
    if (!budget.charge_mul(static_cast<size_t>(row_count), sizeof(ArenaIndexRow)))
        return nullptr;
    index->rows.resize(static_cast<size_t>(row_count));

    for (ArenaIndexRow& row : index->rows) {
        if (!r.i32(row.flag)) return nullptr;
        if (row.flag == 0) continue; // 0x564ad6: no further fields
        for (std::string& text : row.texts) { // 0x6b7b10, byte at a time
            if (!r.cstr(kMaxString, text)) return nullptr;
            if (!budget.charge(text.size() + 1)) return nullptr;
        }
        if (!r.i32(row.field)) return nullptr;
        if (!read_records16(r, row.records, &budget)) return nullptr;
        for (auto& group : row.groups) { // 0x517ce0: 3 counted groups
            size_t n = 0;
            if (!r.count(4, n)) return nullptr; // each item starts with its count word
            if (!budget.charge_mul(n, sizeof(ArenaCountedWords))) return nullptr;
            group.resize(n);
            for (size_t i = 0; i < n; ++i) {
                ArenaCountedWords& item = group[i];
                if (!r.i32(item.count) || item.count < 0) return nullptr;
                // The count word itself is part of the item's bytes, so the
                // payload bound is checked against what remains now.
                if (static_cast<size_t>(item.count) > r.remaining() / 4) return nullptr;
                if (!budget.charge_mul(static_cast<size_t>(item.count), sizeof(int32_t)))
                    return nullptr;
                item.values.resize(static_cast<size_t>(item.count));
                for (int32_t& v : item.values)
                    if (!r.i32(v)) return nullptr;
            }
        }
    }
    if (!r.at_end()) return nullptr;
    return index;
}

} // namespace nexas
