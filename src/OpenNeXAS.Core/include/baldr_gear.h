#pragma once

#include "baldr_waz.h"

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace nexas {

class DatTable;

// What the player of BALDR SKY has got so far: the weapons and how far each has come, the plug-ins, the equipment, the
// points. It is kept with a saved game. Addresses are Dive2's (2009-11-10) where nothing else is said.
class BaldrGear {
public:
    // The plug-ins that do something here; their rows of PlugIn.dat differ (row()).
    enum class Plug {
        Search, SearchTwice, Boost, SearchCancel, ExCancel, ForceAB, ForceBC, ForceGauge, ForceExCancel, SuperCancel, Initializer,
        Booster1, Booster2, Booster3, Booster4, HitLock, DownEscape, FastFall, HeatBack, Hp1, Hp2, Hp3, Hp4, Hp5, Repair, Repair2,
        Repair3, CrashRepair, ForceRepair, Charger1, Charger2, Charger3, Overkill, GoodPartner, BadPartner, OwnTargets, Growth,
        Faster, Faster12, Faster15, Faster20, Skip, OwnGauges, OwnHp, OwnBars, OwnHeat, OwnForce, OwnBoost, OwnArmour, OwnName,
        OwnPoints, FoeGauges, FoeHp, FoeBars, FoeHeat, FoeForce, FoeBoost, FoeArmour, FoeName, Equipment, Sets, Develop, Tutorial,
        Help, SurvivalNew, SurvivalGrowth, SurvivalPoints, SurvivalRepair, Start26, Start51, Start76, Start101, Count
    };
    enum Flag { kMissing = 1, kOwned = 2, kOn = 4, kOff = 8, kLocked = 16, kFree = 32, kNew = 64 }; // of a plug-in
    enum State { kUnknown = -2, kOffered = -1 }; // of a weapon; else its level, 0 to 2

    struct Weapon {
        int state = kUnknown;
        int variant = 0;  // the attack chosen, up to its level
        int exp = 0;
        int heat = 0;     // what it costs now
        int heat_exp = 0;
        int use = 0;      // for what can be developed from it
    };
    struct Set {
        std::string name;
        std::array<int, 14> hand{};
    };
    struct PlugRow { // PlugIn.dat
        int kind = 0; // 0 a heading, 1 on or off, 2 one of those that follow, 3 one that belongs to the last 1 or 2
        bool owned = false, on = false, exists = true;
        int cost = 0;
        std::string name, text;
    };
    struct Recipe { // Weapon.dat
        int weapon = -1, cost = -1;
        std::vector<std::array<int, 2>> needs; // {weapon, how much it was used}
    };
    using Tables = std::function<std::unique_ptr<DatTable>(const std::string&)>;

    BaldrGear(BaldrFormat format, const Tables& tables, std::function<const BaldrMech*(int)> mech);

    void reset(int difficulty = 2); // a new game
    bool ready() const { return mech_ != nullptr && !weapons.empty(); }
    const BaldrMech* mech() const { return mech_; }
    BaldrFormat format() const { return format_; }

    int row(Plug plug) const; // -1: this game has none
    bool on(Plug plug) const;
    // Whether something of the battle's screen is shown, by its row in Dive1 and Dive2 (34 .. 125): with what it belongs to.
    bool shows(int dive2) const;
    int flags(int row) const { return row >= 0 && row < static_cast<int>(plugs.size()) ? plugs[row] : kMissing; }
    bool get_plug(int row, bool on); // true: it is new
    bool unlock(int row);            // pays for it
    void turn(int row, bool on);
    bool usable(int row) const { return (flags(row) & (kOwned | kLocked)) == kOwned; }

    int hp_max() const;
    int boosters() const;
    int force_gauges() const;
    int force_gain() const; // percent
    int repair() const;     // after a fight

    int experience(int weapon) const; // for its next level (0x51b3f0)
    // What the setup menu does when it opens (0x45fce0): the weapons that can be developed now.
    std::vector<int> offers();
    const Recipe* recipe(int weapon) const;
    bool develop(int weapon);
    bool can_remove(int slot) const; // the last normal weapon stays (0x479dd0)
    bool equip(int slot, int weapon);

    // How a fight went, by slot of the equipment (0x5325d0).
    struct Used {
        int uses = 0, hits = 0, damage = 0, damage_exp = 0, kills = 0, most = 0, heat_exp = 0;
    };
    struct Grown {
        int weapon = -1;
        Used used;
        int exp = 0, before = 0, after = 0, level = 0, new_level = 0, cooler = 0;
    };
    std::vector<Grown> grow(const std::array<Used, 14>& used, const std::array<int, 14>& hand, bool grows);

    std::vector<int> plugs; // flags, by row of PlugIn.dat
    std::vector<Weapon> weapons;
    std::array<int, 14> hand{}; // near, dashing, far, moving (three each); the two force crashes
    std::vector<Set> sets;
    int set = 0; // the one it wears: what changes there changes the set
    void use_set(int row);
    int points = 0, spent = 0;
    std::vector<int> help, tutorials; // which pages there are: 0 not yet, 1 new, 2 read

    std::vector<PlugRow> plug_rows;
    std::vector<int> plug_order; // PlugInList.dat
    std::vector<Recipe> recipes;
    std::vector<std::string> help_names;
    std::vector<std::array<std::string, 2>> tutorial_names;

    // For a save: numbers in lines, the names of the sets apart.
    std::vector<std::vector<int>> lines() const;
    void restore(const std::vector<std::vector<int>>& lines, const std::vector<std::string>& names, int difficulty);

private:
    BaldrFormat format_;
    const BaldrMech* mech_ = nullptr;
    std::array<int, 14> first_hand_{0, 3, 7, -1, -1, -1, -1, -1, -1, 36, 43, 60, -1, -1}; // Dive1 0x424320
};

} // namespace nexas
