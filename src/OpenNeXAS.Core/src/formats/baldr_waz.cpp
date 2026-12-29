#include "baldr_waz.h"

#include "baldr_reader.h"
#include "text.h"

#include <algorithm>
#include <iterator>

namespace nexas {

namespace {

// What each slot's events hold (0x786d00).
constexpr int8_t kSlotTypes[kWazSlots] = {11, 2, 2, 2, 2, 2, 12, 13, 8, 3, 3, 5, 6, 2, 7, 9, 3, 3, 3, 3, 2, 2, 2, 0, 0, 0, 0,
                                          0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 14, 14, 0, 15, 16, 0, 17, 18, 19, 20, 21, 22, 0,
                                          0, 0, 0, 0, 2, 23, 24, 25, 26, 27, 28, 0, 0, 0, 31, 32, 0, 0, 34, 33};
// Stretches of the slots as the file has them: {first, last, what makes them Dive1's}.
struct SlotStretch {
    int first, last, shift;
};
constexpr SlotStretch kDive1Slots[] = {{0, 66, 0}};
constexpr SlotStretch kDive2Slots[] = {{0, 19, 0}, {20, 20, 47}, {21, 63, -1}, {64, 64, 4}, {65, 68, -2}};
constexpr SlotStretch kDiveXSlots[] = {{0, 19, 0}, {20, 20, 47}, {21, 36, -1}, {37, 37, 32}, {38, 43, -2}, {44, 44, 26}, {45, 63, -3},
                                       {64, 64, 7}, {65, 66, -4}, {67, 67, 1}, {68, 71, -5}};
constexpr int8_t kEffectParts[45] = {-1, -1, -1, 4, 2, 2, 2, 5, 8, 3, 3, 3, -1, 0, 2, 21, 2, 2, 2, 2, 12, 13, 8, 3, 3, 5, 2, 7, 8, 3, 3,
                                     3, 3, 2, 2, 2, 0, 0, 0, 0, 2, 2, -1, -1, -1};
constexpr int8_t kHitParts[35] = {-1, -1, -1, -1, -1, -1, -1, 29, -1, -1, -1, -1, -1, -1, -1, -1, -1, 4,
                                  30, 30, 30, 30, -1, -1, -1, 2, -1, 23, -1, 27, 21, -1, -1, -1, -1};

// Whom the rows of Term.grp name, as BaldrWhom: one list for places, another for conditions and what belongs to somebody
// (0x57be40 and 0x57bbc0; Dive2 and DiveX have the same two).
int whom_of(BaldrFormat format, bool place, int row) {
    static constexpr int8_t kDive1Places[] = {8, 9, 11, 12, 13, 14, 15, 16, 17, 18, 20, 21}; // from 7 on
    static constexpr int8_t kDive1Objects[] = {9, 22, 12, 17, 18};
    static constexpr int8_t kDive2Objects[] = {7, 9, 10, 22, 12, 17, 18, 19};
    if (row < 7) return row;
    const auto at = [&](const auto& list) { return row - 7 < static_cast<int>(std::size(list)) ? list[row - 7] : -1; };
    if (format == BaldrFormat::Dive1) return place ? at(kDive1Places) : at(kDive1Objects);
    return place ? row : at(kDive2Objects);
}

enum class TermOf { Place, Angle, Object, Action };

bool read_term(BaldrReader& r, BaldrFormat format, TermOf of, WazTerm& t) {
    if (format != BaldrFormat::DiveX) {
        for (int32_t& v : t.v)
            if (!r.i32(v)) return false;
    } else { // four lists as long as they have to be: the way through Term.grp, the numbers, the two objects
        static constexpr int kAt[5] = {1, 6, 8, 10, 12};
        t.v = {0, -1, -1, -1, -1, -1};
        if (!r.i32(t.v[0])) return false;
        for (int list = 0; list < 4; ++list) {
            int32_t n = 0;
            if (!r.i32(n) || n < 0 || n > 16) return false;
            for (int i = 0; i < n; ++i) {
                int32_t v = 0;
                if (!r.i32(v)) return false;
                if (kAt[list] + i < kAt[list + 1]) t.v[kAt[list] + i] = v;
            }
        }
        if (!r.i32(t.v[12])) return false;
    }
    if (of == TermOf::Action) return true;
    const bool place = of == TermOf::Place || (of == TermOf::Angle && t.kind() != 3);
    t.v[8] = whom_of(format, place, t.v[8]);
    t.v[10] = whom_of(format, place, t.v[10]);
    return true;
}

class WazReader {
public:
    WazReader(const uint8_t* data, size_t size, BaldrFormat format) : r_{data, size, 0}, format_(format) {}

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
        const auto stretches = [&](const auto& all) {
            for (const SlotStretch& s : all)
                for (int k = s.first; k <= s.last; ++k)
                    if (!slot(b.slots[k + s.shift], kSlotTypes[k + s.shift])) return false;
            return true;
        };
        return format_ == BaldrFormat::Dive1 ? stretches(kDive1Slots) : format_ == BaldrFormat::Dive2 ? stretches(kDive2Slots) : stretches(kDiveXSlots);
    }

private:
    bool slot(WazSlot& s, int type) {
        int32_t n = 0;
        if (!count(n)) return false;
        s.events.resize(n);
        for (WazEvent& e : s.events)
            if (!event(e, type)) return false;
        if (!count(n)) return false;
        s.loops.resize(n);
        for (WazLoop& l : s.loops) {
            int32_t skip = 0;
            if (!r_.i32(l.start) || !r_.i32(l.end) || !r_.i32(l.count) || !r_.i32(skip) || !r_.i32(skip)) return false;
        }
        return true;
    }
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
    bool bytes(int n) { // not used
        const uint8_t* p = nullptr;
        return r_.bytes(static_cast<size_t>(n), p);
    }
    bool term(WazEvent& e, TermOf of = TermOf::Place) {
        WazTerm t;
        if (!read_term(r_, format_, of, t)) return false;
        e.terms.push_back(t);
        return true;
    }
    static void to_the_end(std::vector<int32_t>& v, int at, int n = 1) { std::rotate(v.begin() + at, v.begin() + at + n, v.end()); }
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
        case 5: case 6: return term(e);
        case 8: case 9: return term(e, TermOf::Angle);
        case 29: return term(e, TermOf::Object);
        case 7: return term(e) && term(e) && numbers(e, 1);
        case 10: return numbers(e, 8);
        case 11: return numbers(e, 3);
        case 12: return term(e) && numbers(e, 4);
        case 13: return numbers(e, 11);
        case 14: {
            const bool x = format_ == BaldrFormat::DiveX;
            if (!shorts(e, 2) || !numbers(e, x ? 23 : 22)) return false;
            if (x) to_the_end(e.values, 17);
            if (!x) {
                for (int8_t t : kHitParts)
                    if (!part(e, t)) return false;
                return true;
            }
            // As Dive1 has them, which has none for the attacker's stop (35) nor for a status (36).
            static constexpr int8_t kRows[33] = {0,  1,  2,  3,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15, 16, 17,
                                                 18, 19, 20, 21, 22, 35, 23, 24, 25, 26, 27, 30, 31, 33, 34, 36};
            std::vector<std::unique_ptr<WazEvent>> rows(37);
            for (int8_t row : kRows) {
                if (!part(e, row == 36 ? 34 : row == 35 ? -1 : kHitParts[row])) return false;
                rows[row] = std::move(e.parts.back());
            }
            e.parts = std::move(rows);
            return true;
        }
        case 15: return numbers(e, 8) && part(e, 8) && part(e, 8);
        case 16: return numbers(e, 5) && shorts(e, 2) && part(e, 8);
        case 17:
            if (!numbers(e, format_ == BaldrFormat::Dive1 ? 10 : 11)) return false;
            if (format_ != BaldrFormat::Dive1) to_the_end(e.values, 3);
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
        case 28:
            if (format_ == BaldrFormat::DiveX && !shorts(e, 1)) return false;
            return part(e, 5) && part(e, 8) && part(e, 0) && part(e, 0) && (format_ != BaldrFormat::DiveX || part(e, -1));
        case 30: { // values: Dive1's 11, then 11 what is added or limited, 12 and 13; parts: 5 the way, 12 how fast, 13 how far up
            if (format_ == BaldrFormat::Dive1) {
                if (!numbers(e, 11)) return false;
                for (int i = 0; i < 12; ++i)
                    if (!part(e, i == 5 ? 8 : -1)) return false;
                e.parts.resize(14);
                return true;
            }
            const bool x = format_ == BaldrFormat::DiveX;
            if (!numbers(e, 1) || !shorts(e, 1) || !numbers(e, x ? 12 : 10)) return false;
            to_the_end(e.values, 1);
            if (x) to_the_end(e.values, 4, 2);
            const int way = x ? 8 : 6, speed = way + 1, rise = way + 4;
            for (int i = 0; i < (x ? 17 : 15); ++i)
                if (!part(e, i == way ? 8 : i == speed || i == rise ? 29 : -1)) return false;
            std::vector<std::unique_ptr<WazEvent>> rows(14);
            rows[5] = std::move(e.parts[way]), rows[12] = std::move(e.parts[speed]), rows[13] = std::move(e.parts[rise]);
            e.parts = std::move(rows);
            return true;
        }
        case 31: {
            int32_t n = 0;
            if (!count(n)) return false;
            for (int i = 0; i <= n; ++i) // the conditions, and what happens
                if (!term(e, i < n ? TermOf::Object : TermOf::Action)) return false;
            return numbers(e, 1);
        }
        case 32: return numbers(e, 1) && part(e, -1) && part(e, 3) && part(e, 2);
        case 33: return numbers(e, 12) && part(e, 8);
        case 34:
            // values: 15 numbers, then whom, again, how it ends, how long, how, the delay, how often, its rank, what it shuts out,
            // and a bit for each number that is there.
            {
                const uint8_t *there = nullptr, *skip = nullptr;
                if (!r_.bytes(15, there) || !numbers(e, 15) || !r_.bytes(1, skip) || !numbers(e, 9)) return false;
                int32_t bits = 0;
                for (int i = 0; i < 15; ++i) bits |= (there[i] != 0) << i;
                e.values.push_back(bits);
            }
            for (int i = 0; i < 25; ++i)
                if (!part(e, i == 24 ? 4 : -1)) return false;
            return true;
        default: return false;
        }
    }

    BaldrReader r_;
    BaldrFormat format_;
};

} // namespace

std::unique_ptr<WazFile> WazFile::parse(const uint8_t* data, size_t size, BaldrFormat format) {
    WazReader r(data, size, format);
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

std::unique_ptr<BaldrMech> BaldrMech::parse(const uint8_t* data, size_t size, BaldrFormat format) {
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
    TextEncoding encoding; // a translation's names are in its own code
    auto shown = [&](std::string& s) {
        if (!r.cstr(65536, s)) return false;
        encoding.add(s);
        return true;
    };
    r.pos = at[0];
    for (std::string& s : m->texts)
        if (!shown(s)) return nullptr;
    for (size_t i = 0; i < (format == BaldrFormat::Dive1 ? 20u : 22u); ++i)
        if (!r.i32(m->numbers[i])) return nullptr;
    if (format != BaldrFormat::Dive1) std::rotate(m->numbers.begin() + 10, m->numbers.begin() + 12, m->numbers.end());
    if (r.pos != static_cast<size_t>(at[1])) return nullptr; // another game's that was left there
    for (auto& motion : m->motions) motion = {-1, -1};
    // DiveX has only these.
    static constexpr int8_t kDiveXMotions[14] = {0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 22, 23};
    for (int i = 0; i < (format == BaldrFormat::DiveX ? 14 : 28); ++i) {
        auto& motion = m->motions[format == BaldrFormat::DiveX ? kDiveXMotions[i] : i];
        if (!r.i32(motion[0]) || !r.i32(motion[1])) return nullptr;
    }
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
            if (!shown(s)) return nullptr;
        for (int32_t& v : w.numbers)
            if (!r.i32(v)) return nullptr;
    }
    for (std::string& s : m->texts) s = encoding.decode(s);
    for (Weapon& w : m->weapons)
        for (std::string& s : w.texts) s = encoding.decode(s);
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
            if (!read_term(r, format, TermOf::Object, t.when)) return nullptr;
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
