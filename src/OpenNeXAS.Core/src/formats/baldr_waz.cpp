#include "baldr_waz.h"

#include "baldr_reader.h"
#include "text.h"

namespace nexas {

namespace {

// What each slot's events hold (0x786d00).
constexpr int8_t kSlotTypes[kWazSlots] = {11, 2, 2, 2, 2, 2, 12, 13, 8, 3, 3, 5, 6, 2, 7, 9, 3, 3, 3, 3, 2, 2, 2, 0, 0, 0, 0,
                                          0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 14, 14, 0, 15, 16, 0, 17, 18, 19, 20, 21, 22, 0,
                                          0, 0, 0, 0, 2, 23, 24, 25, 26, 27, 28, 0, 0, 0, 31};
constexpr int8_t kEffectParts[45] = {-1, -1, -1, 4, 2, 2, 2, 5, 8, 3, 3, 3, -1, 0, 2, 21, 2, 2, 2, 2, 12, 13, 8, 3, 3, 5, 2, 7, 8, 3, 3,
                                     3, 3, 2, 2, 2, 0, 0, 0, 0, 2, 2, -1, -1, -1};
constexpr int8_t kHitParts[35] = {-1, -1, -1, -1, -1, -1, -1, 29, -1, -1, -1, -1, -1, -1, -1, -1, -1, 4,
                                  30, 30, 30, 30, -1, -1, -1, 2, -1, 23, -1, 27, 21, -1, -1, -1, -1};

class WazReader {
public:
    WazReader(const uint8_t* data, size_t size) : r_{data, size, 0} {}

    bool at_end() const { return r_.at_end(); }
    bool number(int32_t& v) { return r_.i32(v); }
    bool text(std::string& s) {
        std::string raw;
        if (!r_.cstr(4096, raw)) return false;
        s = sjis_to_utf8(raw);
        return true;
    }
    bool count(int32_t& n) { return r_.i32(n) && n >= 0 && static_cast<size_t>(n) <= r_.remaining(); }

    bool block(WazBlock& b) {
        for (int k = 0; k < kWazSlots; ++k) {
            int32_t n = 0;
            if (!count(n)) return false;
            b.slots[k].events.resize(n);
            for (WazEvent& e : b.slots[k].events)
                if (!event(e, kSlotTypes[k])) return false;
            if (!count(n)) return false;
            b.slots[k].loops.resize(n);
            for (WazLoop& l : b.slots[k].loops) {
                int32_t skip = 0;
                if (!r_.i32(l.start) || !r_.i32(l.end) || !r_.i32(l.count) || !r_.i32(skip) || !r_.i32(skip)) return false;
            }
        }
        return true;
    }

private:
    bool numbers(WazEvent& e, int n) {
        for (int i = 0; i < n; ++i) {
            int32_t v = 0;
            if (!r_.i32(v)) return false;
            e.values.push_back(v);
        }
        return true;
    }
    bool shorts(WazEvent& e, int n) {
        for (int i = 0; i < n; ++i) {
            const uint8_t* p = nullptr;
            if (!r_.bytes(2, p)) return false;
            e.values.push_back(static_cast<int16_t>(p[0] | (p[1] << 8)));
        }
        return true;
    }
    bool term(WazEvent& e) {
        WazTerm t;
        for (int32_t& v : t.v)
            if (!r_.i32(v)) return false;
        e.terms.push_back(t);
        return true;
    }
    bool part(WazEvent& e, int type) {
        int32_t there = 0;
        if (!r_.i32(there)) return false;
        e.parts.push_back(there ? std::make_unique<WazEvent>() : nullptr);
        return !there || event(*e.parts.back(), type);
    }
    bool rows(WazEvent& e, int width) {
        int32_t n = 0;
        if (!count(n)) return false;
        for (int i = 0; i < n; ++i) {
            std::vector<int32_t> row(width);
            for (int32_t& v : row)
                if (!r_.i32(v)) return false;
            e.rows.push_back(std::move(row));
        }
        return true;
    }

    bool event(WazEvent& e, int type) {
        e.type = type;
        if (!r_.i32(e.start) || !r_.i32(e.end)) return false;
        switch (type) {
        case 0: case 1: return numbers(e, 4);
        case 2: case 3: return numbers(e, 6);
        case 4: return numbers(e, 2);
        case 5: case 6: case 8: case 9: case 29: return term(e);
        case 7: return term(e) && term(e) && numbers(e, 1);
        case 10: return numbers(e, 8);
        case 11: return numbers(e, 3);
        case 12: return term(e) && numbers(e, 4);
        case 13: return numbers(e, 11);
        case 14:
            if (!shorts(e, 2) || !numbers(e, 22)) return false;
            for (int8_t t : kHitParts)
                if (!part(e, t)) return false;
            return true;
        case 15: return numbers(e, 8) && part(e, 8) && part(e, 8);
        case 16: return numbers(e, 5) && shorts(e, 2) && part(e, 8);
        case 17:
            if (!numbers(e, 10)) return false;
            for (int8_t t : kEffectParts)
                if (!part(e, t)) return false;
            return true;
        case 18: return numbers(e, 3) && shorts(e, 1);
        case 19: return part(e, 0) && part(e, 0);
        case 20: return numbers(e, 14);
        case 21: return rows(e, 4);
        case 22: return numbers(e, 3) && rows(e, 3);
        case 23: return term(e) && numbers(e, 4);
        case 24: return numbers(e, 9);
        case 25: return numbers(e, 4) && part(e, 8);
        case 26: return numbers(e, 10) && part(e, 8);
        case 27: return term(e) && numbers(e, 6);
        case 28: return part(e, 5) && part(e, 8) && part(e, 0) && part(e, 0);
        case 30:
            if (!numbers(e, 11)) return false;
            for (int i = 0; i < 12; ++i)
                if (!part(e, i == 5 ? 8 : -1)) return false;
            return true;
        case 31: {
            int32_t n = 0;
            if (!count(n)) return false;
            for (int i = 0; i <= n; ++i) // the conditions, and what happens
                if (!term(e)) return false;
            return numbers(e, 1);
        }
        default: return false;
        }
    }

    BaldrReader r_;
};

} // namespace

std::unique_ptr<WazFile> WazFile::parse(const uint8_t* data, size_t size) {
    WazReader r(data, size);
    auto file = std::make_unique<WazFile>();
    while (!r.at_end()) {
        int32_t there = 0, n = 0;
        if (!r.number(there)) return nullptr;
        file->attacks.emplace_back();
        if (!there) continue;
        WazAttack& a = file->attacks.back();
        a.present = true;
        if (!r.text(a.name) || !r.text(a.id) || !r.count(n)) return nullptr;
        a.blocks.resize(n);
        for (WazBlock& b : a.blocks)
            if (!r.block(b)) return nullptr;
        if (!r.count(n)) return nullptr;
        a.order.resize(n);
        for (auto& o : a.order)
            if (!r.number(o[0]) || !r.number(o[1])) return nullptr;
    }
    return file;
}

std::unique_ptr<BaldrMech> BaldrMech::parse(const uint8_t* data, size_t size) {
    BaldrReader r{data, size, 0};
    auto m = std::make_unique<BaldrMech>();
    int32_t at[6];
    for (int32_t& v : at)
        if (!r.i32(v) || v < 0 || static_cast<size_t>(v) > size) return nullptr;
    auto text = [&](std::string& s) {
        std::string raw;
        if (!r.cstr(65536, raw)) return false;
        s = sjis_to_utf8(raw);
        return true;
    };
    r.pos = at[0];
    for (std::string& s : m->texts)
        if (!text(s)) return nullptr;
    for (int32_t& v : m->numbers)
        if (!r.i32(v)) return nullptr;
    r.pos = at[1];
    for (auto& motion : m->motions)
        if (!r.i32(motion[0]) || !r.i32(motion[1])) return nullptr;
    r.pos = at[2];
    size_t n = 0;
    if (!r.count(4, n)) return nullptr;
    m->weapons.resize(n);
    for (Weapon& w : m->weapons) {
        int32_t there = 0;
        if (!r.i32(there)) return nullptr;
        if (!there) continue;
        w.present = true;
        for (std::string& s : w.texts)
            if (!text(s)) return nullptr;
        for (int32_t& v : w.numbers)
            if (!r.i32(v)) return nullptr;
    }
    auto small = [&](int& v) {
        const uint8_t* p = nullptr;
        if (!r.bytes(2, p)) return false;
        v = static_cast<int16_t>(p[0] | (p[1] << 8));
        return true;
    };
    r.pos = at[3];
    if (!r.count(4, n)) return nullptr;
    m->minds.resize(n);
    for (Mind& mind : m->minds) {
        std::string other;
        if (!text(mind.name) || !text(other) || !r.count(4, n)) return nullptr;
        mind.thoughts.resize(n);
        for (Thought& t : mind.thoughts) {
            int kind = 0;
            if (!small(kind)) return nullptr;
            for (int32_t& v : t.when.v)
                if (!r.i32(v)) return nullptr;
            if (!small(t.kind)) return nullptr;
            for (int32_t& v : t.chance)
                if (!r.i32(v)) return nullptr;
            for (int32_t& v : t.limits)
                if (!r.i32(v)) return nullptr;
            if (!small(t.sees) || !r.i32(t.ends[0]) || !r.i32(t.ends[1]) || !small(t.ends_sees) || !small(t.answers)) return nullptr;
            for (int i = 0; i < (kind == 1 ? 12 : 1); ++i)
                if (!r.i32(t.what[i])) return nullptr;
        }
    }
    return m;
}

std::optional<BaldrGroup> read_baldr_group(const uint8_t* data, size_t size, int strings, int numbers) {
    BaldrReader r{data, size, 0};
    size_t n = 0;
    if (!r.count(4, n)) return std::nullopt;
    BaldrGroup group(n);
    for (auto& row : group) {
        int32_t v = 0;
        if (!r.i32(v)) return std::nullopt;
        if (!v) continue;
        row.emplace(strings);
        for (std::string& s : *row) {
            std::string raw;
            if (!r.cstr(4096, raw)) return std::nullopt;
            s = sjis_to_utf8(raw);
        }
        for (int i = 0; i < numbers; ++i)
            if (!r.i32(v)) return std::nullopt;
    }
    return r.at_end() ? std::optional(std::move(group)) : std::nullopt;
}

std::vector<std::vector<std::string>> read_baldr_sounds(const uint8_t* data, size_t size) {
    BaldrReader r{data, size, 0};
    std::vector<std::vector<std::string>> groups;
    auto text = [&](std::string& out) {
        std::string raw;
        if (!r.cstr(4096, raw)) return false;
        out = sjis_to_utf8(raw);
        return true;
    };
    size_t n = 0;
    if (!r.count(4, n)) return {};
    groups.resize(n);
    for (auto& group : groups) {
        int32_t there = 0;
        std::string name, code;
        if (!r.i32(there)) return {};
        if (!there) continue;
        size_t k = 0;
        if (!text(name) || !text(code) || !r.count(4, k)) return {};
        group.resize(k);
        for (std::string& file : group) {
            if (!r.i32(there)) return {};
            if (there && (!text(name) || !text(code) || !text(file))) return {};
        }
    }
    return groups;
}

} // namespace nexas
