#include "baldr_survival.h"

#include "baldr_battle.h"
#include "formats.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace nexas {

namespace {

using Foe = SurvivalStage::Foe;

int cell(const DatTable* t, int row, int column) { return t && row >= 0 && row < t->count() ? t->get_int(row, column) : -1; }

// The stages of Dive1 (0x51efe0, 0x51e580) and Dive2 (0x537fd0, 0x5364b0): five groups of mechs, and each stage buys
// foes from them with a strength that grows by one.
class FirstStages {
public:
    explicit FirstStages(const DatTable* mechs) : mechs_(mechs) { fill(0, 4, 999, 0); }

    std::vector<Foe> next() {
        ++stage_;
        std::vector<Foe> foes;
        if (!special(foes)) buy(foes);
        ++power_;
        return foes;
    }

private:
    struct Group {
        int level = 4, low = 0, high = 0, step = 0;
        std::vector<int> rows;
    };

    void fill(int group, int low, int high, int step) { // 0x535be0
        Group& g = groups_[static_cast<size_t>(group)];
        g.low = low, g.high = high, g.step = step;
        g.rows.clear();
        for (int i = 0; mechs_ && i < mechs_->count(); ++i)
            if (const int power = mechs_->get_int(i, 1); (step == 0 || i % step == 0) && power >= low && power <= high) g.rows.push_back(i);
    }

    bool special(std::vector<Foe>& foes) { // 0x5364b0's table; true: a boss, and nobody else
        const auto boss = [&](int mech) {
            foes.push_back({mech, 4, -1, 0, true});
            return true;
        };
        switch (stage_) {
        case 5: return boss(1);
        case 10: return boss(5);
        case 15: return boss(8);
        case 20: return boss(3);
        case 25: return boss(9);
        case 30: return boss(11);
        case 35: return boss(10);
        case 40: return boss(12);
        case 45: return boss(13);
        case 6: fill(1, 0, 999, 1); return false;
        case 21: fill(2, 0, 31, 2); return false;
        case 31: fill(3, 0, 12, 0); return false;
        case 46: fill(4, 25, 999, 0); return false;
        case 70: fill(3, 25, 999, 1); return false;
        case 100: fill(3, 0, 999, 3); return false;
        default: return false;
        }
    }

    void buy(std::vector<Foe>& foes) {
        int left = power_, percent = 100, bought = 0;
        std::array<bool, 5> used{};
        const int most = static_cast<int>(std::count_if(groups_.begin(), groups_.end(), [](const Group& g) { return !g.rows.empty(); }));
        for (; left > 0 && bought < most && percent >= 0; percent -= 10) {
            struct Offer { size_t group, at; int power; };
            std::vector<Offer> offers;
            for (size_t k = 0; k < groups_.size(); ++k) {
                if (used[k]) continue;
                const auto& rows = groups_[k].rows;
                for (size_t i = 0; i < rows.size(); ++i)
                    if (const int power = mechs_->get_int(rows[i], 1); power * percent / 100 <= left) {
                        offers.push_back({k, i, power});
                        break;
                    }
            }
            std::stable_sort(offers.begin(), offers.end(), [](const Offer& a, const Offer& b) { return a.power > b.power; });
            for (const Offer& offer : offers) {
                const int cost = offer.power * percent / 100;
                if (cost > left) continue;
                Group& g = groups_[offer.group];
                foes.push_back({mechs_->get_int(g.rows[offer.at], 0), g.level, -1,
                                offer.power < 10 && stage_ >= 10 * offer.power ? std::min(stage_ / 10, 3) : 0, false});
                left -= cost;
                used[offer.group] = true;
                ++bought;
                g.rows.erase(g.rows.begin() + static_cast<std::ptrdiff_t>(offer.at));
                if (!g.rows.empty()) continue;
                fill(static_cast<int>(offer.group), g.low, g.high, g.step); // all of them again, and stronger
                g.level = std::min(g.level + 1, 10);
            }
        }
    }

    const DatTable* mechs_;
    std::array<Group, 5> groups_;
    int stage_ = 0, power_ = 5;
};

// The other ones (Dive2 0x5384e0, 0x536fc0; DiveX 0x5fe910, 0x5fd8d0): four kinds of stages, one after another, each
// with groups of its own from three tables of {mech, pilot, mind, how many, power}.
class SecondStages {
public:
    explicit SecondStages(std::array<const DatTable*, 3> tables) : tables_(tables) {
        add(0, 1, 8, 999, 3, 0, 1), add(0, 1, 0, 13, 2, 1, 0);
        add(1, 1, 0, 999, 3, 0, 0), add(1, 2, 0, 999, 3, 0, 0);
        add(2, 0, 18, 30, 5, 0, 0);
        add(3, 0, 0, 20, 2, 0, 1), add(3, 0, 2, 24, 2, 1, 0);
    }

    std::vector<Foe> next() {
        static constexpr int kKinds[5] = {0, 1, 2, 0, 3};
        const int kind = kKinds[stage_++ % 5];
        std::vector<Foe> foes;
        int left = power_[kind];
        for (int pass = 0; pass < 2 && (pass == 0 || foes.size() < groups_[kind].size()); ++pass) {
            choose(kind, pass, left, foes);
            for (size_t i = 0; i < groups_[kind].size(); ++i) // those it adds are looked at too
                if (groups_[kind][i].rows.empty()) renew(kind, i);
        }
        for (size_t n = foes.size(); n > 0 && recent_.size() > 10; --n) recent_.erase(recent_.begin());
        ++power_[kind];
        return foes;
    }

private:
    struct Group {
        int table = 0, low = 0, high = 0, level = 0, first = 0, step = 0, age = 0;
        std::vector<int> rows;
    };

    void fill(Group& g) const {
        g.rows.clear();
        const DatTable* t = tables_[static_cast<size_t>(g.table)];
        for (int i = g.first; t && i < t->count(); ++i)
            if (const int power = t->get_int(i, 4); (g.step == 0 || i % (g.step + 1) == 0) && power >= g.low && power <= g.high) g.rows.push_back(i);
    }
    void add(int kind, int table, int low, int high, int level, int first, int step) {
        Group g{table, low, high, level, first, step, 0, {}};
        fill(g);
        groups_[kind].push_back(std::move(g));
    }
    void renew(int kind, size_t at) {
        const int n = renewed_[kind]++;
        if (kind == 0 && n == 0) add(0, 0, 0, 20, 2, 0, 0);
        if (kind == 0 && n == 3) add(0, 1, 0, 999, 2, 3, 3);
        if (kind == 1 && n == 0) add(1, 1, 0, 999, 2, 3, 3);
        if (kind == 1 && n == 2) add(1, 0, 0, 25, 2, 0, 0);
        if (kind == 1 && n == 4) add(1, 2, 0, 999, 2, 3, 3);
        if (kind == 2 && n == 2) add(2, 0, 0, 20, 3, 0, 1);
        if (kind == 2 && n == 5) add(2, 1, 10, 999, 2, 3, 3);
        if (kind == 3 && n == 2) add(3, 0, 15, 22, 2, 0, 3);
        if (kind == 3 && n == 7) add(3, 0, 17, 22, 2, 0, 1);
        Group& g = groups_[kind][at];
        g.high = std::min(g.high + (kind == 2 ? 15 : 2), 999);
        fill(g);
        ++g.age;
    }
    void choose(int kind, int pass, int& left, std::vector<Foe>& foes) {
        struct Offer { size_t group; int row, power; };
        std::vector<Offer> offers;
        auto& groups = groups_[kind];
        for (size_t k = 0; k < groups.size(); ++k) {
            Group& g = groups[k];
            const DatTable* t = tables_[static_cast<size_t>(g.table)];
            for (size_t i = 0; i < g.rows.size();) {
                const int power = t->get_int(g.rows[i], 4);
                if (power <= left && std::find(recent_.begin(), recent_.end(), t->get_int(g.rows[i], 0)) == recent_.end()) {
                    offers.push_back({k, g.rows[i], power});
                    break;
                }
                if (pass == 0) g.rows.erase(g.rows.begin() + static_cast<std::ptrdiff_t>(i));
                else ++i;
            }
        }
        if (kind >= 2) std::stable_sort(offers.begin(), offers.end(), [](const Offer& a, const Offer& b) { return a.power > b.power; });
        for (const Offer& offer : offers) {
            Group& g = groups[offer.group];
            const DatTable* t = tables_[static_cast<size_t>(g.table)];
            const int level = std::min(10, g.level + g.age / (kind == 3 ? 3 : 2)), cost = offer.power + level;
            if (cost > left) continue;
            const int mech = t->get_int(offer.row, 0);
            foes.push_back({mech, level, t->get_int(offer.row, 2), std::max(t->get_int(offer.row, 3) - 1, 0), false});
            recent_.push_back(mech);
            left -= cost;
            g.rows.erase(std::find(g.rows.begin(), g.rows.end(), offer.row));
            if (foes.size() >= groups.size()) break;
        }
    }

    std::array<const DatTable*, 3> tables_;
    std::array<std::vector<Group>, 4> groups_;
    std::array<int, 4> power_{20, 20, 32, 38}, renewed_{};
    std::vector<int> recent_; // the mechs of the last stages
    int stage_ = 0;
};

// Some tunes have others that go with them, for the stages after the first of a block (0x5395a4's table).
int tune(BaldrFormat format, int row, int at) {
    static constexpr int kFour[5] = {0, 1, 2, 2, 3}, kThree[5] = {0, 1, 1, 1, 2};
    if (row == 15 || row == 44) return row - (format == BaldrFormat::DiveX ? at > 0 : at == 4);
    if (row == 32) return row + kFour[at];
    if (row == 49 || row == 52 || (row == 71 && format == BaldrFormat::DiveX)) return row + kThree[at];
    return row;
}

} // namespace

SurvivalStage survival_stage(BaldrFormat format, bool second, int stage, const BaldrGear::Tables& tables) {
    SurvivalStage result;
    stage = std::clamp(stage, 1, 9999);
    const int block = (stage - 1) / 5;
    const auto around = [&](const DatTable* t, int column) { return t && t->count() > 0 ? cell(t, block % t->count(), column) : -1; };
    if (format == BaldrFormat::DiveX || second) {
        const char* const other = format == BaldrFormat::DiveX ? "" : "2";
        const auto maps = tables(std::string("SurvivalMap") + other + ".dat"), music = tables(std::string("SurvivalBgm") + other + ".dat");
        const auto main = tables("SurvivalMekaMain.dat"), many = tables("SurvivalMekaZako.dat"), rare = tables("SurvivalMekaRare.dat");
        result.map = around(maps.get(), 0), result.bgm = tune(format, around(music.get(), 0), (stage - 1) % 5);
        SecondStages stages({main.get(), many.get(), rare.get()});
        for (int i = 0; i < stage; ++i) result.foes = stages.next();
        return result;
    }
    const auto places = tables("Survival.dat"), mechs = tables("SurvivalMeka.dat");
    result.map = around(places.get(), 0), result.bgm = tune(format, around(places.get(), 1), (stage - 1) % 5);
    FirstStages stages(mechs.get());
    for (int i = 0; i < stage; ++i) result.foes = stages.next();
    return result;
}

std::vector<int> BaldrBattle::survival_line(const SurvivalStage& stage) const {
    std::vector<int> line{stage.map, survivor_hp_, survivor_force_};
    for (const Foe& foe : stage.foes) line.insert(line.end(), {foe.mech, foe.level, foe.mind, foe.more, foe.boss ? 1 : 0});
    return line;
}

// 0x538bd0: a stage as one command, for a save and another try to make it again.
void BaldrBattle::set_survival(const std::vector<int>& args) {
    if (args.size() < 3) return;
    objects_.clear();
    commands_.assign(1, {0x1e0});
    goals_.clear();
    waves_.clear();
    wave_clock_ = 0;
    goal_ = goal_end_ = ending_ = -1;
    load_arena(args[0]);
    if (!arena_) return;
    int x = width() / 2, y = height() / 2;
    if (!arena_->section_d.empty()) x = arena_->section_d[0].values[0], y = arena_->section_d[0].values[1];
    const auto stand = [&](Object& o, int at, int angle) {
        put(o, at, y, 500);
        o.angle = o.want = o.faces.angle = angle * 1024;
        pick_frame(o);
    };
    create(0, 0, 0, format_ == BaldrFormat::DiveX ? 16 : 0, 100, true);
    if (Object* o = find(0)) {
        stand(*o, x - 50, 270);
        if (args[1] > 0) o->hp = std::min(args[1], o->hp_max);
        if (args[2] >= 0) o->force = args[2];
    }
    survival_ = true;
    int id = 1;
    for (size_t at = 3; at + 5 <= args.size(); at += 5, ++id) {
        const int row = args[at], level = args[at + 1], mind = args[at + 2], more = args[at + 3];
        const size_t before = objects_.size();
        create(id, 1, row, level, 100, false);
        if (objects_.size() > before) {
            Object& o = *objects_.back();
            stand(o, x + 50, 90);
            if (mind >= 0) o.mind = mind;
            if (!args[at + 4]) o.hp = o.hp_max = std::max(1, o.hp_max / 2);
            if (row == 0) o.bonus[kHitsNear] = o.bonus[kHitsFar] = 50;
        }
        for (int k = 1; k <= more; ++k) {
            Wave w{(format_ == BaldrFormat::Dive1 ? 200 : 20) * k, 15, 1, row, level, format_ == BaldrFormat::Dive1 ? 100 : 33, 100, -1};
            w.mind = mind;
            if (format_ == BaldrFormat::DiveX) std::swap(w.delay, w.most); // 0x5ff26e: one every 15 frames
            waves_.push_back(w);
        }
    }
    constexpr int kNone = -999;
    goals_.push_back({0, 8, 6, kNone, kNone, 70}); // nobody is left
    goals_.push_back({50, 0, 5, 0, kNone, 70});    // the player is destroyed
    opened_ = true;
}

} // namespace nexas
