#include "baldr_gear.h"

#include "formats.h"

#include <algorithm>
#include <utility>

namespace nexas {

namespace {

using Plug = BaldrGear::Plug;

struct PlugIds {
    Plug plug;
    int dive2, divex; // rows of PlugIn.dat; Dive1 has the first 213 of Dive2's
};
constexpr PlugIds kPlugs[] = {
    {Plug::Search, 1, 1}, {Plug::SearchTwice, 264, 2}, {Plug::Boost, 2, 3}, {Plug::SearchCancel, 3, 4}, {Plug::ExCancel, 5, 5},
    {Plug::ForceAB, 6, 6}, {Plug::ForceBC, 7, 7}, {Plug::ForceGauge, 267, 8}, {Plug::ForceExCancel, 265, 9}, {Plug::SuperCancel, 266, 10},
    {Plug::Initializer, 8, 11}, {Plug::Booster1, 9, 12}, {Plug::Booster2, 10, 13}, {Plug::Booster3, 11, 14}, {Plug::Booster4, 12, 15},
    {Plug::HitLock, 270, 16}, {Plug::DownEscape, 13, 17}, {Plug::FastFall, 14, 18}, {Plug::HeatBack, 16, 19},
    {Plug::Hp1, 18, 20}, {Plug::Hp2, 19, 21}, {Plug::Hp3, 20, 22}, {Plug::Hp4, 21, 23}, {Plug::Hp5, 22, 24},
    {Plug::Repair, 23, 25}, {Plug::Repair2, 268, 26}, {Plug::Repair3, 269, 27}, {Plug::CrashRepair, 24, 28}, {Plug::ForceRepair, 25, 29},
    {Plug::Charger1, 26, 31}, {Plug::Charger2, 27, 32}, {Plug::Charger3, 28, 33}, {Plug::Overkill, 29, 36},
    {Plug::GoodPartner, 30, 37}, {Plug::BadPartner, 31, 38}, {Plug::OwnTargets, 271, 39}, {Plug::Growth, 32, 40},
    {Plug::Faster, 256, 42}, {Plug::Faster12, 257, 43}, {Plug::Faster15, 258, 44}, {Plug::Faster20, 259, 45}, {Plug::Skip, 260, 46},
    {Plug::OwnGauges, 34, 51}, {Plug::OwnHp, 35, 52}, {Plug::OwnBars, 36, 53}, {Plug::OwnHeat, 37, 54}, {Plug::OwnForce, 38, 55},
    {Plug::OwnBoost, 39, 56}, {Plug::OwnArmour, 40, 57}, {Plug::OwnName, 41, 58}, {Plug::OwnPoints, 42, 59},
    {Plug::FoeGauges, 43, 60}, {Plug::FoeHp, 44, 61}, {Plug::FoeBars, 45, 62}, {Plug::FoeHeat, 46, 63}, {Plug::FoeForce, 47, 64},
    {Plug::FoeBoost, 48, 65}, {Plug::FoeArmour, 49, 66}, {Plug::FoeName, 50, 67},
    {Plug::Equipment, 132, 154}, {Plug::Sets, 133, 155}, {Plug::Develop, 134, -1}, {Plug::Tutorial, 150, 164}, {Plug::Help, 151, 165},
    {Plug::SurvivalNew, 261, -1}, {Plug::SurvivalGrowth, 262, 40}, {Plug::SurvivalPoints, 263, -1}, {Plug::SurvivalRepair, 277, 41},
    {Plug::Start26, 273, -1}, {Plug::Start51, 274, -1}, {Plug::Start76, 275, -1}, {Plug::Start101, 276, -1}};

constexpr int kSets = 20;

} // namespace

BaldrGear::BaldrGear(BaldrFormat format, const Tables& tables, std::function<const BaldrMech*(int)> mech) : format_(format) {
    if (const auto t = tables("PlugIn.dat"))
        for (int r = 0; r < t->count(); ++r) {
            PlugRow p;
            p.kind = t->get_int(r, 0);
            const bool x = format_ == BaldrFormat::DiveX; // its columns 3 to 6 are those of BALDR QUEST
            p.exists = t->get_int(r, 1) >= 0;
            p.owned = t->get_int(r, 1) > 0;
            p.on = t->get_int(r, 2) > 0;
            p.cost = x ? 0 : std::max(0, t->get_int(r, 3));
            int text = 0;
            for (int c = 0; c < t->columns(); ++c)
                if (t->is_string(c)) (text++ == 0 ? p.name : p.text) = t->get_str(r, c);
            plug_rows.push_back(std::move(p));
        }
    if (const auto t = tables("PlugInList.dat"))
        for (int r = 0; r < t->count(); ++r) plug_order.push_back(t->get_int(r, 0));
    else
        for (size_t i = 0; i < plug_rows.size(); ++i) plug_order.push_back(static_cast<int>(i));
    if (format_ == BaldrFormat::DiveX) {
        if (const auto t = tables("WeaponEquip.dat")) // 0x451c60: by mech
            for (int c = 0; t->count() > 0 && c < 14 && c < t->columns(); ++c) first_hand_[c] = t->get_int(0, c);
    } else if (const auto t = tables("Weapon.dat")) {
        for (int r = 0; r < t->count(); ++r) {
            Recipe one;
            one.weapon = t->get_int(r, 0), one.cost = t->get_int(r, 1);
            for (int c = 2; c + 1 < t->columns(); c += 2)
                if (t->get_int(r, c) >= 0) one.needs.push_back({t->get_int(r, c), t->get_int(r, c + 1)});
            recipes.push_back(std::move(one));
        }
    }
    if (const auto t = tables("HelpMenu.dat"))
        for (int r = 0; r < t->count(); ++r) help_names.push_back(t->get_str(r, 0));
    if (const auto t = tables("Tutorial.dat"))
        for (int r = 0; r < t->count(); ++r) tutorial_names.push_back({t->get_str(r, 1), t->get_str(r, 2)});
    if (!plug_rows.empty()) mech_ = mech(0);
    if (mech_) reset();
}

int BaldrGear::row(Plug plug) const {
    for (const PlugIds& p : kPlugs)
        if (p.plug == plug) {
            const int r = format_ == BaldrFormat::DiveX ? p.divex : p.dive2;
            return r < static_cast<int>(plug_rows.size()) && r >= 0 && plug_rows[r].exists ? r : -1;
        }
    return -1;
}

bool BaldrGear::on(Plug plug) const { return (flags(row(plug)) & kOn) != 0; }

bool BaldrGear::shows(int dive2) const {
    int r = dive2 + (format_ == BaldrFormat::DiveX ? 17 : 0);
    if (r >= static_cast<int>(plug_rows.size())) return true;
    if (!(flags(r) & kOn)) return false;
    if (plug_rows[r].kind != 3) return true;
    while (r > 0 && plug_rows[r].kind == 3) --r;
    return (flags(r) & kOn) != 0;
}

void BaldrGear::reset(int difficulty) { // Dive1 0x424320, DiveX 0x452860
    plugs.clear();
    for (const PlugRow& p : plug_rows)
        plugs.push_back(!p.exists ? kMissing | kOff : (p.owned ? kOwned : kMissing) | (p.on ? kOn : kOff) | (p.cost > 0 ? kLocked : kFree));
    weapons.assign(mech_ ? mech_->weapons.size() : 0, Weapon{});
    for (size_t i = 0; i < weapons.size(); ++i) {
        const auto& w = mech_->weapons[i];
        weapons[i].heat = w.numbers[3];
        if (format_ == BaldrFormat::DiveX && w.present) weapons[i].state = weapons[i].variant = difficulty == 0 ? 2 : 0;
    }
    for (const Recipe& r : recipes)
        if (r.cost == 0 && r.weapon >= 0 && r.weapon < static_cast<int>(weapons.size())) weapons[r.weapon].state = 0;
    hand = first_hand_;
    sets.clear();
    for (int i = 0; i < kSets; ++i) {
        static constexpr const char* kDigits[] = {"０", "１", "２", "３", "４", "５", "６", "７", "８", "９"};
        sets.push_back({std::string("装備セット") + kDigits[(i + 1) / 10] + kDigits[(i + 1) % 10], hand});
    }
    set = 0;
    points = spent = 0;
    help.assign(help_names.size(), 0);
    tutorials.assign(tutorial_names.size(), 0);
}

bool BaldrGear::get_plug(int row, bool turn_on) { // 0x4bab30
    if (row < 0 || row >= static_cast<int>(plugs.size()) || (plugs[row] & kOwned)) return false;
    plugs[row] = (plugs[row] & ~kMissing) | kOwned | kNew;
    if (turn_on && usable(row)) turn(row, true);
    return true;
}

bool BaldrGear::unlock(int row) { // 0x4ef190
    if (row < 0 || row >= static_cast<int>(plugs.size()) || !(plugs[row] & kLocked) || !(plugs[row] & kOwned)) return false;
    const int cost = plug_rows[row].cost;
    if (points < cost) return false;
    points -= cost, spent += cost;
    plugs[row] = (plugs[row] & ~kLocked) | kFree;
    return true;
}

void BaldrGear::turn(int row, bool now) {
    if (row < 0 || row >= static_cast<int>(plugs.size())) return;
    plugs[row] = (plugs[row] & ~(kOn | kOff | kNew)) | (now ? kOn : kOff);
    if (!now || plug_rows[row].kind != 3) return;
    int first = row;
    while (first > 0 && plug_rows[first].kind == 3) --first;
    if (plug_rows[first].kind != 2) return; // of a group only one is on
    for (int i = first + 1; i < static_cast<int>(plugs.size()) && plug_rows[i].kind == 3; ++i)
        if (i != row && (plugs[i] & kOn)) plugs[i] = (plugs[i] & ~kOn) | kOff;
}

int BaldrGear::hp_max() const { // 0x51caa0
    if (!on(Plug::Hp1)) return 1000;
    int hp = 1200;
    for (Plug p : {Plug::Hp2, Plug::Hp3, Plug::Hp4, Plug::Hp5}) hp += on(p) ? 200 : 0;
    return hp;
}

int BaldrGear::boosters() const { // 0x5566a0
    if (!on(Plug::Booster1)) return 0;
    return 1 + on(Plug::Booster2) + on(Plug::Booster3) + on(Plug::Booster4);
}

int BaldrGear::force_gauges() const { return (on(Plug::ForceAB) || on(Plug::ForceBC) ? 1 : 0) + on(Plug::ForceGauge); } // 0x5566f0

int BaldrGear::force_gain() const { // 0x551340
    if (!on(Plug::Charger1)) return 100;
    return !on(Plug::Charger2) ? 115 : !on(Plug::Charger3) ? 130 : 145;
}

int BaldrGear::repair() const { // 0x530cb0
    if (!on(Plug::Repair)) return 0;
    return 500 + (on(Plug::Repair2) ? 250 : 0) + (on(Plug::Repair3) ? 250 : 0);
}

int BaldrGear::experience(int weapon) const {
    const int n = mech_->weapons[weapon].numbers[5];
    return weapons[weapon].state == 1 ? n * 2 : n;
}

const BaldrGear::Recipe* BaldrGear::recipe(int weapon) const {
    for (const Recipe& r : recipes)
        if (r.weapon == weapon) return &r;
    return nullptr;
}

std::vector<int> BaldrGear::offers() {
    std::vector<int> found;
    for (const Recipe& r : recipes) {
        if (r.weapon < 0 || r.weapon >= static_cast<int>(weapons.size()) || weapons[r.weapon].state != kUnknown) continue;
        const bool free = r.weapon == 126 || r.weapon == 129 || r.weapon == 136;
        if (free && format_ == BaldrFormat::Dive2) {
            weapons[r.weapon].state = 0;
        } else {
            if (r.needs.empty() || r.cost < 0) continue;
            if (!std::all_of(r.needs.begin(), r.needs.end(), [&](const std::array<int, 2>& n) {
                    return n[0] < static_cast<int>(weapons.size()) && weapons[n[0]].use >= n[1];
                }))
                continue;
            weapons[r.weapon].state = kOffered;
        }
        found.push_back(r.weapon);
    }
    return found;
}

bool BaldrGear::develop(int weapon) { // 0x4d55f0
    const Recipe* r = recipe(weapon);
    if (!r || weapons[weapon].state != kOffered || points < r->cost) return false;
    points -= r->cost, spent += r->cost;
    weapons[weapon].state = 0;
    return true;
}

bool BaldrGear::can_remove(int slot) const {
    if (slot >= 12) return true;
    for (int i = 0; i < 12; ++i)
        if (i != slot && hand[i] >= 0) return true;
    return false;
}

bool BaldrGear::equip(int slot, int weapon) { // 0x479fa0
    if (slot < 0 || slot >= 14) return false;
    if (weapon < 0) {
        if (!can_remove(slot)) return false;
        hand[slot] = -1;
        sets[set].hand = hand;
        return true;
    }
    if (weapon >= static_cast<int>(weapons.size()) || weapons[weapon].state < 0) return false;
    if ((mech_->weapons[weapon].numbers[7] != 0) != (slot >= 12)) return false;
    for (int& other : hand)
        if (&other != &hand[slot] && other == weapon) other = hand[slot]; // they change places
    hand[slot] = weapon;
    sets[set].hand = hand;
    return true;
}

void BaldrGear::use_set(int row) {
    if (row < 0 || row >= static_cast<int>(sets.size())) return;
    set = row;
    hand = sets[row].hand;
}

std::vector<BaldrGear::Grown> BaldrGear::grow(const std::array<Used, 14>& used, const std::array<int, 14>& hand_then, bool grows) {
    std::vector<Grown> all;
    for (int slot = 0; slot < 14; ++slot) {
        const int weapon = hand_then[slot];
        if (weapon < 0 || weapon >= static_cast<int>(weapons.size())) continue;
        Weapon& w = weapons[weapon];
        const auto& n = mech_->weapons[weapon].numbers;
        const Used& u = used[slot];
        Grown g;
        g.weapon = weapon, g.used = u;
        g.before = g.after = w.exp, g.level = g.new_level = std::max(w.state, 0);
        if (grows && slot < 12 && w.state >= 0) {
            int left = u.uses, exp = u.damage_exp / 10; // 0x53d190
            for (int each = 10; left > 0 && each > 0; --each, --left) exp += each;
            exp += left;
            if (u.kills > 0) exp = (u.kills + 4) * exp * 25 / 100;
            if (u.most > 1) exp = (u.most + 10) * exp * 10 / 100;
            g.exp = exp;
            int add = 0;
            for (int c = u.uses, d = 1; c > 0 && d < 10; c -= 10, ++d) add += std::min(c, 10) / d;
            w.use += add * 5;
            w.heat_exp += u.heat_exp;
            for (;;) {
                const int spent_heat = n[3] - w.heat + g.cooler;
                const int need = (80 - n[3]) / 3 + 3 * (spent_heat + 10);
                if (need <= 0 || w.heat_exp < need || w.heat - g.cooler <= n[4]) break;
                w.heat_exp -= need;
                ++g.cooler;
            }
            w.heat -= g.cooler;
            w.exp += exp; // 0x4cfd90
            while (w.state < 2 && w.exp >= experience(weapon)) {
                w.exp -= experience(weapon);
                w.variant = ++w.state;
            }
            if (w.state >= 2) w.exp = n[5] * 2;
            g.after = w.exp, g.new_level = w.state;
        }
        all.push_back(g);
    }
    return all;
}

std::vector<std::vector<int>> BaldrGear::lines() const {
    std::vector<std::vector<int>> all;
    all.push_back({points, spent, set});
    all.push_back(plugs);
    all.emplace_back(hand.begin(), hand.end());
    all.push_back(help);
    all.push_back(tutorials);
    std::vector<int> w;
    for (const Weapon& one : weapons) w.insert(w.end(), {one.state, one.variant, one.exp, one.heat, one.heat_exp, one.use});
    all.push_back(std::move(w));
    for (const Set& s : sets) all.emplace_back(s.hand.begin(), s.hand.end());
    return all;
}

void BaldrGear::restore(const std::vector<std::vector<int>>& all, const std::vector<std::string>& names, int difficulty) {
    reset(difficulty);
    if (all.size() < 6) { // a game saved before there was any of this: enough to go on with
        for (Plug p : {Plug::Search, Plug::Boost, Plug::SearchCancel, Plug::ForceAB, Plug::Booster1, Plug::Booster2, Plug::Hp1, Plug::Hp2,
                       Plug::Growth, Plug::Equipment, Plug::Develop, Plug::OwnForce, Plug::OwnBoost, Plug::FoeForce, Plug::FoeBoost})
            if (const int r = row(p); r >= 0) plugs[r] = kOwned | kOn | kFree;
        return;
    }
    const auto copy = [](const std::vector<int>& from, auto& to) {
        for (size_t i = 0; i < from.size() && i < to.size(); ++i) to[i] = from[i];
    };
    if (all[0].size() >= 2) points = all[0][0], spent = all[0][1];
    if (all[0].size() >= 3) set = std::clamp(all[0][2], 0, static_cast<int>(sets.size()) - 1);
    copy(all[1], plugs);
    copy(all[2], hand);
    copy(all[3], help);
    copy(all[4], tutorials);
    for (size_t i = 0; i < weapons.size() && i * 6 + 5 < all[5].size(); ++i) {
        const int* v = &all[5][i * 6];
        weapons[i] = {v[0], v[1], v[2], v[3], v[4], v[5]};
    }
    for (size_t i = 0; i < sets.size() && 6 + i < all.size(); ++i) copy(all[6 + i], sets[i].hand);
    for (size_t i = 0; i < sets.size() && i < names.size(); ++i) sets[i].name = names[i];
    for (int& w : hand)
        if (w >= static_cast<int>(weapons.size())) w = -1;
}

} // namespace nexas
