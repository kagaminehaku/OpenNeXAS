// How the weapons grow, and what opens the next ones (arms.h).
#include "arms.h"

#include <algorithm>
#include <vector>

namespace nexas::force {

namespace {

struct Needs {
    int weapon, practice;
};
// What must be had, and how well practised (0x44dd90).
const std::vector<Needs> Opens[Arms::Weapons] = {
    {}, {}, {}, {{2, 25}}, {}, {{0, 100}}, {{4, 25}}, {{23, 50}}, {{7, 50}, {6, 50}}, {{7, 0}, {4, 50}}, {{7, 100}},
    {{10, 50}, {8, 50}}, {{18, 75}}, {{8, 100}}, {{1, 100}, {23, 50}}, {{1, 150}, {46, 100}}, {{15, 100}}, {}, {{21, 75}},
    {{57, 50}}, {{4, 150}}, {{6, 100}}, {{5, 100}}, {}, {{23, 50}, {19, 50}}, {{24, 100}}, {}, {{26, 50}},
    {{2, 100}, {26, 100}}, {{46, 100}, {8, 100}}, {{8, 150}, {17, 50}}, {{1, 150}, {30, 75}, {51, 50}}, {}, {}, {},
    {{32, 50}, {34, 50}}, {{34, 50}}, {{33, 100}}, {{33, 50}}, {{38, 75}}, {{38, 75}}, {{33, 100}, {46, 100}},
    {{38, 50}, {39, 50}, {40, 50}}, {{46, 100}, {38, 100}}, {{16, 100}}, {}, {{45, 25}}, {{35, 50}}, {{47, 100}},
    {{50, 50}, {47, 50}}, {{37, 75}}, {{50, 75}, {52, 75}}, {{50, 50}}, {{52, 100}}, {{52, 150}, {53, 150}, {48, 150}},
    {{26, 25}}, {}, {{56, 25}}, {{34, 150}, {35, 100}, {36, 100}}, {{52, 150}, {51, 150}, {55, 100}},
    {{42, 100}, {49, 100}, {48, 50}}, {{47, 100}, {39, 50}, {35, 50}}, {{3, 50}, {57, 50}},
};

} // namespace

void Arms::start() {
    static constexpr Set First = {0, 3, 12, 69, 99, 168, 6, 78, 51, 96, 102, 135, FirstCrash};
    sets.fill(First);
    set = 0;
    making = -1;
    rows.fill({});
    for (const int n : First) rows[place(n)].state = Had;
}

int Arms::cooler(int heat, int relief) { return std::max(heat / 3, heat - relief); }

int Arms::slot_of(int which) const {
    for (int i = 0; i < Slots; ++i)
        if (place(now()[i]) == which) return i;
    return -1;
}

void Arms::put(int slot, int which) {
    if (slot < 0 || slot >= Slots || !known(which) || rows[which].state != Had || (which >= Weapons) != (slot == Crash)) return;
    if (const int other = slot_of(which); other >= 0) now()[other] = now()[slot];
    now()[slot] = number(which);
}

int Arms::level(int n) const { return known(place(n)) ? std::clamp(rows[place(n)].level, 0, 2) : 0; }

void Arms::begin_fight() {
    for (Row& r : rows) r.uses = 0, r.before = r.points;
}

void Arms::used(int n, int worth, int times, int combo) {
    if (!known(place(n))) return;
    Row& r = rows[place(n)];
    if (n < FirstCrash) r.points += std::max(1, worth / std::max(1, times) * (combo + 9) * 10 / 100);
    r.practice += std::max(1, 10 - r.uses);
    ++r.uses;
}

void Arms::end_fight(const Set& damage, const Set& times, const Set& heat) {
    for (int i = 0; i < Slots; ++i) {
        if (!known(place(now()[i]))) continue;
        Row& r = rows[place(now()[i])];
        if (now()[i] >= FirstCrash) {
            r.level = r.points = r.relief = 0;
            continue;
        }
        r.points += damage[i] / 19;
        r.points = r.before + (r.points - r.before) / 2;
        // Each use takes a little of its heat away; the less is left, the more uses it needs.
        const int full = heat[i], third = full / 3, left = cooler(full, r.relief);
        const int slow = full > third ? std::max(0, (third - left) * 3 / (full - third) + 3) : 0;
        int uses = times[i], less = 0;
        for (; (uses -= 1 + less / 3 + slow) >= 0; ++less) {}
        if (left - less < third) less = left - third;
        r.relief = std::min(MostRelief, r.relief + less);
        while (r.level < 2 && r.points >= Full) ++r.level, r.points -= Full;
    }
    unlock();
}

void Arms::unlock() {
    for (int i = 0; i < Weapons; ++i)
        if (rows[i].state == Locked && std::all_of(Opens[i].begin(), Opens[i].end(), [&](const Needs& n) {
                return rows[n.weapon].state == Had && rows[n.weapon].practice >= n.practice + 25;
            }))
            rows[i].state = Open;
}

bool Arms::made() {
    if (!known(making)) return false;
    rows[making].state = Had;
    making = -1;
    return true;
}

} // namespace nexas::force
