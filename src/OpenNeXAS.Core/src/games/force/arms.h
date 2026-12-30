// BALDR FORCE's weapons: which the player has, how good they have become, and the thirteen the machine carries (0x7c9ff0).
#pragma once

#include <array>

namespace nexas::force {

struct Arms {
    static constexpr int Weapons = 63, Crashes = 21, All = Weapons + Crashes; // a crash is what the full gauge gives
    static constexpr int FirstCrash = 192; // the rows of the .waz: three for a weapon, one for each level; one for a crash
    static constexpr int FirstItem = 29;   // of ItemInfo.dat: the crashes that are found
    static constexpr int Slots = 13, Crash = 12, Sets = 10;
    static constexpr int Full = 10000, MostRelief = 130;

    enum State { Locked = 1, Open = 2, Had = 5 }; // Open: it can be made
    struct Row {
        int state = Locked, level = 0;
        int uses = 0;     // in this fight
        int practice = 0; // what opens others
        int points = 0, before = 0; // of Full; before this fight
        int relief = 0;   // heat it takes less
    };
    using Set = std::array<int, Slots>; // rows of the .waz: near, far, with the search dash, with the dash (A, B, C each), the crash

    Arms() { start(); }
    void start(); // 0x4a7ff0

    static int place(int number) { return number >= FirstCrash ? Weapons + number - FirstCrash : number / 3; }
    static int number(int place) { return place >= Weapons ? FirstCrash + place - Weapons : place * 3; }
    static bool known(int place) { return place >= 0 && place < All; }
    static int cooler(int heat, int relief); // what is left of its heat, a third at least

    Set& now() { return sets[set]; }
    const Set& now() const { return sets[set]; }
    int slot_of(int place) const; // -1: not carried
    void put(int slot, int place); // one carried elsewhere changes places
    int level(int number) const;   // 0-2, by a weapon's first row

    void begin_fight();
    void used(int number, int worth, int times, int combo);              // 0x418360
    void end_fight(const Set& damage, const Set& times, const Set& heat); // 0x44d8f0
    bool made(); // 0x46515c: what was being made is there

    std::array<Set, Sets> sets{};
    int set = 0;
    std::array<Row, All> rows{};
    int making = -1; // a place

private:
    void unlock(); // 0x44dd90
};

} // namespace nexas::force
