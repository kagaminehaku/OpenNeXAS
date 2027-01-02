#include "baldr_battle.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace nexas {

namespace {

constexpr int kOne = 1024;
constexpr int kNone = -999;
constexpr int kForce = 10000;
enum Motion { kStand = 0, kWalk = 1, kDash = 2, kSearch = 3, kBoost = 4, kJump = 5, kLand = 6, kStagger = 7, kThrown = 8, kSlammed = 9,
              kDown = 10, kWakeUp = 11, kPose = 12 }; // 0x1250
enum Hot { kNormal = 0, kOverheated = 1, kSpecial = 2, kCooling = 3 }; // 0x12ec
enum Event {
    kTime = 0, kCountdown = 1, kHpPercent = 2, kHpGone = 3, kDowned = 4, kDestroyed = 5, kAllGone = 6, kLeft = 7, kWokeUp = 9, kComboOver = 10,
    kNear = 11, kFar = 12, kWeaponUsed = 13, kComboLength = 14, kThingHp = 17, kBroken = 18, kBrokenBy = 19,
    kBrokenAll = 20, kCounted = 21, kTogether = 100
};
enum Slots { kHpCost = 33, kHeatCost = 38 };

// 0x7871a0, by level: hp, the player's heat, how fast it cools, attack, answers, ?, ?, attacks on one that is busy: percent.
constexpr int kRates[11][8] = {
    {50, 125, 30, 80, 0, 0, 0, 20},      {63, 120, 35, 90, 0, 0, 0, 30},     {75, 115, 40, 95, 0, 0, 0, 40},
    {88, 110, 45, 100, 0, 0, 0, 50},     {100, 100, 50, 100, 0, 0, 0, 60},   {125, 90, 65, 100, 25, 0, 10, 70},
    {150, 80, 80, 105, 50, 0, 25, 80},   {175, 70, 100, 110, 70, 0, 50, 90}, {200, 60, 110, 120, 80, 0, 75, 100},
    {225, 50, 120, 130, 90, 0, 90, 100}, {250, 40, 130, 140, 100, 0, 100, 100}};
enum Rate { kRateHp = 0, kRateHeat = 1, kRateCooling = 2, kRateAttack = 3, kRateAnswers = 4, kRateForce = 5, kRateBusy = 7 };
// The same of Dive2 (0x7632b8) and DiveX (0x85ea40): hp, the player's heat, cooling, attack, answers, the force it starts with, ?, busy.
constexpr int kRatesDive2[11][8] = {
    {50, 125, 30, 50, 0, 0, 0, 20},      {63, 120, 35, 75, 0, 0, 0, 30},      {75, 115, 40, 80, 0, 0, 0, 40},
    {88, 110, 45, 90, 0, 0, 0, 50},      {100, 100, 50, 100, 0, 0, 0, 60},    {110, 90, 65, 100, 15, 15, 10, 70},
    {120, 80, 80, 100, 30, 30, 20, 80},  {130, 70, 90, 100, 45, 40, 40, 90},  {140, 60, 100, 100, 60, 50, 60, 100},
    {150, 50, 110, 100, 70, 60, 70, 100}, {160, 40, 120, 100, 80, 70, 80, 100}};
constexpr int kRatesDiveX[11][8] = {
    {60, 200, 20, 40, 0, 0, 0, 0},       {70, 180, 30, 55, 0, 0, 0, 10},      {80, 150, 40, 70, 0, 0, 0, 20},
    {90, 120, 55, 85, 0, 0, 0, 30},      {100, 100, 70, 100, 0, 0, 0, 40},    {105, 90, 85, 100, 15, 15, 10, 50},
    {110, 80, 100, 100, 30, 30, 20, 60}, {115, 70, 125, 100, 45, 40, 40, 70}, {120, 60, 150, 100, 60, 50, 60, 80},
    {125, 50, 175, 100, 70, 60, 70, 90}, {130, 40, 200, 100, 80, 70, 80, 100}};

int px(int v) { return (v + kOne / 2) >> 10; }

int around(int angle) {
    angle %= 360 * kOne;
    return angle < 0 ? angle + 360 * kOne : angle;
}

int turned(int now, int want, int most) { // × 1024
    int d = around(want) - around(now);
    if (d > 180 * kOne) d -= 360 * kOne;
    if (d < -180 * kOne) d += 360 * kOne;
    return std::abs(d) <= most ? around(want) : around(now + (d > 0 ? most : -most));
}

} // namespace

int BaldrBattle::rate(const Object& o, int which) const {
    const int level = std::clamp(o.level, 0, 10);
    if (format_ == BaldrFormat::Dive1) return which == kRateForce ? 0 : kRates[level][which];
    if (format_ == BaldrFormat::DiveX) return kRatesDiveX[level][which];
    // Dive2 0x4a1cd0: who is with the player gets more the harder it is set.
    if (which == kRateHp && o.side != 1) return std::max(100, kRatesDive2[10 - level][which]);
    return kRatesDive2[level][which];
}

int BaldrBattle::level_of(int side, int level) const {
    const int set = difficulty ? difficulty() : 2;
    if (format_ == BaldrFormat::DiveX) return std::clamp(level <= 10 ? level : set * 2 + level - 16, 0, 10); // 0x6289d0
    return std::clamp(level + (side == 1 ? set * 2 : 4), 0, 10);
}

const BaldrBattle::Object* BaldrBattle::player() const {
    for (const auto& o : objects_)
        if (o->player && !o->gone) return o.get();
    return nullptr;
}
BaldrBattle::Object* BaldrBattle::player() { return const_cast<Object*>(std::as_const(*this).player()); }

void BaldrBattle::arm(Object& o, int level, int hp) { // 0x53ad80, 0x5370e0
    o.level = std::clamp(level, 0, 10);
    o.hp_max = std::max(1, o.mech->numbers[5] * 10 * (format_ == BaldrFormat::DiveX && o.side != 1 ? 100 : rate(o, kRateHp)) / 100);
    o.hp = o.hp_max * std::max(hp, 0) / 100;
    o.heat = 0;
    o.heat_max = 8000;
    const int first = o.mech->numbers[8], each = std::max(1, o.mech->numbers[9]);
    o.boosters_max = o.level < first ? 0 : std::min(4, 1 + (o.level - first) / each);
    o.boosters = o.boosters_max;
    o.force = o.side == 1 && o.mech->numbers[6] >= 0 && o.level >= o.mech->numbers[6] ? kForce * rate(o, kRateForce) / 100 : 0;
    o.guard = o.guard_max = format_ == BaldrFormat::Dive1 ? 0 : o.mech->numbers[20] * 100 + (format_ == BaldrFormat::DiveX ? 200 : 0);
    o.hovers = std::max(0, o.mech->numbers[19]);
    if (!o.player || !gear || !gear->ready() || o.mech_row != 0) return;
    o.hp_max = gear->hp_max();
    o.hp = o.hp_max * std::max(hp, 0) / 100;
    o.boosters = o.boosters_max = gear->boosters();
}

bool BaldrBattle::has(BaldrGear::Plug plug, const Object& o) const {
    return !o.player || !gear || !gear->ready() || gear->row(plug) < 0 || gear->on(plug);
}

int BaldrBattle::force_max(const Object& o) const {
    return o.player && gear && gear->ready() ? gear->force_gauges() * kForce : kForce;
}

int BaldrBattle::enemies_left() const {
    int n = 0;
    for (const auto& o : objects_)
        if (o->kind == 0 && o->side == 1 && !o->gone && !o->left && (o->hp > 0 || (o->immortal && !o->seen_down))) ++n;
    return n;
}

std::optional<int> BaldrBattle::fight(uint32_t id, const std::vector<int>& args) {
    auto I = [&](size_t i) { return i < args.size() ? args[i] : 0; };
    switch (id) {
    case 0x20f: // 0x585f40 (slot, weapon)
        if (I(0) >= 0 && I(0) < static_cast<int>(hand_.size())) hand_[I(0)] = I(1);
        own_hand_ = true;
        return 0;
    case 0x210:
        hand_.fill(-1);
        own_hand_ = true;
        return 0;
    case 0x1ea: case 0x1ed: return 0;
    case 0x1b5: return talk.empty() ? 0 : 1; // 0x481500
    case 0x1e2: // the fight itself: step() until it is over
        if (opened_) begin_fight();
        return 0;
    case 0x1d3: countdown_ = I(0); return 0; // Dive2 0x41c698: frames, shown while there are any
    case 0x1d4: countdown_ = -1; return 0;
    case 0x1d5: return countdown_;
    default: break;
    }
    if (!started_) return std::nullopt;
    switch (id) {
    case 0x1e5: opened_ = true; return 0; // a scene may still be acted before the fight (Dive2's 06：空編12)
    case 0x226: case 0x22b: return 0;
    case 0x228: // 0x585330: it can be beaten but not destroyed
        if (Object* o = find(I(0))) o->immortal = I(1) != 0;
        return 0;
    case 0x229: // Dive2 0x5a28f0
        if (Object* o = find(I(0))) o->still_wanted = I(1) == 1;
        return 0;
    case 0x27d: // 0x587f10
        if (format_ == BaldrFormat::DiveX) { // 0x5eb7a0
            waves_.push_back({I(1), I(0), I(2) == 2 ? 1 : 0, I(3), I(4), I(5), I(7), -1, I(6)});
            waves_.back().hurries = I(9) != 0;
        } else {
            waves_.push_back({I(0), I(1), I(2), I(3), I(4), I(5), I(6), I(7)});
        }
        return 0;
    case 0xa9d: // 0x5eb830: somebody who is there already
        waves_.push_back({I(1), I(0), 1, -1, 0, 100, I(4), I(2), I(3), I(2)});
        waves_.back().hurries = I(5) != 0;
        return 0;
    case 0x27e:
        waves_.clear();
        wave_clock_ = 0;
        return 0;
    case 0x27f:
        goals_.push_back({I(0), I(1), I(2), I(3), I(4), I(5)});
        if (I(2) == kAllGone) happened(kAllGone, kNone); // 0x51ffdf: it may be so already
        if (const Object* o = I(2) == kHpPercent ? find(I(3)) : nullptr; o && o->hp_max > 0) happened(kHpPercent, o->id, o->hp * 100 / o->hp_max);
        return 0;
    case 0x281: // Dive2 0x51f6b0: no longer asked for
        for (Goal& g : goals_)
            if (g.result == I(0) && !g.done) g.event = kNone, g.done = true, g.result = kNone;
        return 0;
    case 0x283: { // Dive2 0x520040: several goals together
        Goal g{I(0), I(1), kTogether, kNone, kNone, I(2)};
        for (int i = 3; i < 9; ++i)
            if (I(i) >= 0) g.all.push_back(I(i));
        goals_.push_back(std::move(g));
        return 0;
    }
    case 0x280:
        goals_.clear();
        goal_ = goal_end_ = ending_ = -1;
        return 0;
    case 0x284: {
        const int at = !fighting_ && goal_end_ >= 0 ? goal_end_ : goal_;
        return at >= 0 && at < static_cast<int>(goals_.size()) ? goals_[at].result : -1;
    }
    case 0x285:
        for (const Goal& g : goals_)
            if (g.result == I(0) && g.done) return 1;
        return 0;
    default: return std::nullopt;
    }
}

void BaldrBattle::begin_fight() { // 0x51a850, 0x51ab90
    fighting_ = true;
    opened_ = false;
    intro_ = kIntro;
    fight_clock_ = counted_ = broken_ = 0;
    slow_from_ = slow_to_ = 0; // 0x514070
    slow_time_ = slow_at_ = 1;
    ramp_ = ramp_at_ = 0;
    let_keys_go();
    std::fill(std::begin(key_age_), std::end(key_age_), 99);
    for (const auto& p : objects_) {
        Object& o = *p;
        if (o.kind != 0 || !o.mech) continue;
        o.queue.clear();
        o.queue_at = -1;
        o.key_way = -1;
        o.held = o.pressed = 0;
        o.move.speed = 0;
        o.goes = Pointer{};
        o.faces = Pointer{};
        o.faces.angle = o.angle;
        o.boosters = o.boosters_max;
        o.heat = o.spent = o.armour = o.hot = o.combo = o.combo_time = o.dying_in = 0;
        o.used = 0;
        o.cancel = 1;
        o.hidden = false;
        o.look = Look::Plain;
        o.move_mind = o.attack_mind = Object::Thinking{};
        if (o.motion != kStand) set_motion(o, kStand);
    }
    if (gear && gear->ready() && !own_hand_) hand_ = gear->hand;
    combo_damage_ = combo_kills_ = 0;
    slot_kills_.fill(0), slot_place_.fill(0);
    record_.hand = hand_;
    if (const Object* o = player()) {
        camera_.object = o->serial;
        camera_.dx = camera_.dy = INT32_MAX;
    }
}

void BaldrBattle::end_fight() {
    fighting_ = false;
    ending_ = -1;
    intro_ = 0;
    waves_.clear();
    camera_.object = -1;
    let_keys_go();
    talk.clear();
    std::vector<int> line{0x1e2, goal_end_};
    for (const auto& p : objects_) {
        Object& o = *p;
        if (o.kind != 0) {
            if (o.owner >= 0) o.gone = true;
            continue;
        }
        if (o.hp <= 0 && !o.immortal) {
            o.gone = true;
            continue;
        }
        o.hp = std::max(o.hp, 1);
        if (survival_ && o.player && gear) {
            const int more = (gear->on(BaldrGear::Plug::Repair) ? 500 : 0) + (gear->on(BaldrGear::Plug::SurvivalRepair) ? 500 : 0);
            survivor_hp_ = std::min(o.hp + more, std::max(o.hp, o.hp_max)), survivor_force_ = o.force;
        }
        if (o.side == 0 && gear && gear->ready()) o.hp = std::min(o.hp + gear->repair(), std::max(o.hp, o.hp_max));
        o.seen_down = false;
        o.key_way = -1;
        o.held = o.pressed = 0;
        o.target = -1;
        o.move.speed = 0;
        o.faces = Pointer{};
        o.faces.angle = o.angle;
        o.hot = o.combo = o.dying_in = 0;
        o.used = 0;
        o.cancel = 1;
        o.stun = o.stop = 0;
        if (o.z > o.floor * kOne) o.z = o.floor * kOne;
        set_motion(o, kStand);
        line.insert(line.end(), {o.id, o.mech_row, o.player ? -1 : o.side == 0 ? -2 : -3, px(o.x), px(o.y), px(o.z), o.angle / kOne, o.hp, o.hp_max,
                                 o.level, (o.immortal ? 1 : 0) | (o.still_wanted ? 2 : 0)});
    }
    sweep();
    commands_.push_back(std::move(line));
}

void BaldrBattle::restore_fight(const std::vector<int>& line) {
    fighting_ = false;
    ending_ = -1;
    intro_ = 0;
    waves_.clear();
    camera_ = Camera{};
    goal_ = goal_end_ = line.size() > 1 ? line[1] : -1;
    constexpr size_t kEach = 11;
    std::set<int> left;
    for (size_t at = 2; at + kEach <= line.size(); at += kEach) {
        const int* v = &line[at];
        left.insert(v[0]);
        if (!find(v[0])) create(v[0], v[2] == -3 ? 1 : 0, v[1], 0, 100, v[2] == -1);
        Object* o = find(v[0]);
        if (!o) continue;
        put(*o, v[3], v[4], v[5]);
        o->angle = o->want = o->faces.angle = v[6] * kOne;
        o->faces.mode = Aim::Angle;
        o->hp = v[7], o->hp_max = std::max(1, v[8]);
        o->level = v[9];
        o->immortal = (v[10] & 1) != 0, o->still_wanted = (v[10] & 2) != 0;
        set_motion(*o, kStand);
    }
    for (const auto& o : objects_)
        if (o->kind != kThing && (o->kind != 0 || !left.count(o->id))) o->gone = true;
    sweep();
}

void BaldrBattle::win() {
    if (!fighting_) return;
    if (goals_.empty()) goals_.push_back({0, 0, kAllGone, kNone, kNone, 0});
    if (goal_end_ < 0) goal_ = goal_end_ = 0;
    const Goal& g = goals_[goal_end_];
    goals_[goal_end_].done = true;
    for (const auto& o : objects_)
        if (o->kind == 0 && !o->player && !o->immortal && (g.event == kAllGone ? o->side == 1 : g.event == kDestroyed && o->id == g.a)) o->gone = true;
    end_fight();
}

void BaldrBattle::lose() {
    if (!fighting_) return;
    int at = -1;
    for (size_t i = 0; i < goals_.size() && at < 0; ++i)
        if (const Object* o = goals_[i].event == kDestroyed ? find(goals_[i].a) : nullptr; o && o->player) at = static_cast<int>(i);
    if (at < 0) at = static_cast<int>(goals_.size()), goals_.push_back({50, 0, kDestroyed, 0, kNone, 0});
    goals_[static_cast<size_t>(at)].done = true;
    goal_ = goal_end_ = at;
    if (Object* o = player()) o->hp = 0, o->immortal = false;
    end_fight();
}

void BaldrBattle::happened(int event, int a, int b) { // 0x5085b0, 0x7873e8
    if (!fighting_) return;
    for (size_t i = 0; i < goals_.size(); ++i) {
        Goal& g = goals_[i];
        if (g.done || g.event != event) continue;
        bool holds = false;
        switch (event) {
        case kTime: holds = a >= g.a; break;
        case kHpPercent: case kThingHp: case kNear: holds = a == g.a && b <= g.b; break;
        case kFar: holds = a == g.a && b >= g.b; break;
        case kAllGone: holds = enemies_left() == 0 && waves_.empty(); break;
        case kLeft: holds = a <= g.a; break;
        case kWeaponUsed: case kBrokenBy: holds = a == g.a && (g.b == kNone || b == g.b); break;
        case kComboLength: holds = a == g.a && b >= g.b; break;
        default: holds = a == g.a; break;
        }
        if (!holds) continue;
        g.done = true;
        const int at = static_cast<int>(i);
        if (goal_ < 0 || g.priority > goals_[goal_].priority) goal_ = at;
        if (g.linked < 0 || (goal_end_ >= 0 && g.priority <= goals_[goal_end_].priority)) continue;
        goal_end_ = at; // 0x51a760
        ending_ = g.linked > 0 ? g.linked : event == kDestroyed && g.a == 0 ? 100 : event == kAllGone ? 200 : 0;
    }
    for (size_t i = 0; i < goals_.size(); ++i) { // Dive2 0x51f5e0
        Goal& g = goals_[i];
        if (g.done || g.event != kTogether) continue;
        if (!std::all_of(g.all.begin(), g.all.end(), [&](int id) {
                return std::any_of(goals_.begin(), goals_.end(), [&](const Goal& o) { return o.result == id && o.done; });
            }))
            continue;
        g.done = true;
        goal_ = static_cast<int>(i);
        if (g.linked >= 0) goal_end_ = goal_, ending_ = g.linked;
    }
}

void BaldrBattle::step_waves() { // 0x511f60, 0x511ce0
    if (format_ == BaldrFormat::DiveX) { // 0x5eb3f0: one after another, each when no more than so many are left
        while (!waves_.empty()) {
            const int here = enemies_left();
            Wave& first = waves_.front();
            if (here > first.most) return;
            if (first.delay > 0 && !(first.hurries && here == 0)) {
                --first.delay;
                return;
            }
            const Wave w = first;
            waves_.erase(waves_.begin());
            come(w);
        }
        return;
    }
    if (waves_.empty()) return;
    if (enemies_left() == 0) { // nobody to wait for (0x512080)
        int next = INT32_MAX;
        for (const Wave& w : waves_) next = std::min(next, w.delay);
        wave_clock_ = std::max(wave_clock_, next);
    } else {
        ++wave_clock_;
    }
    for (size_t i = 0; i < waves_.size();) {
        const Wave w = waves_[i];
        if (wave_clock_ < w.delay || enemies_left() >= w.most) {
            ++i;
            continue;
        }
        waves_.erase(waves_.begin() + static_cast<std::ptrdiff_t>(i));
        come(w);
    }
}

void BaldrBattle::come(const Wave& w) {
    int x = width() / 2, y = height() / 2;
    if (!arena_->section_c.empty()) {
        const int n = static_cast<int>(arena_->section_c.size()), any = random(n);
        const auto& at = arena_->section_c[static_cast<size_t>(w.place >= 0 && w.place < n ? w.place : any)].values;
        x = at[0], y = at[1];
    }
    if (Object* o = w.there >= 0 ? find(w.there) : nullptr) {
        put(*o, x, y, std::max(w.z, 0));
        o->hidden = false;
        return;
    }
    const size_t before = objects_.size();
    int id = w.id;
    if (id < 0) id = 1000 + ++wave_ids_;
    create(id, w.side == 0 ? 0 : 1, w.mech, w.level, w.hp, false);
    if (objects_.size() == before) return;
    Object& o = *objects_.back();
    put(o, x, y, std::max(w.z, 0));
    if (w.mind >= 0) o.mind = w.mind;
    o.angle = o.want = o.faces.angle = random(360) * kOne;
    o.look = Look::Appear;
    o.look_frames = 30, o.look_at = 0;
}

void BaldrBattle::step_fight() {
    for (int& age : key_age_) ++age;
    if (intro_ > 0) {
        --intro_;
        return;
    }
    ++fight_clock_;
    ++record_.frames;
    if (countdown_ > 0) happened(kCountdown, --countdown_);
    happened(kTime, fight_clock_);
    step_waves();
    for (size_t i = 0; i < objects_.size(); ++i) {
        Object& o = *objects_[i];
        if (o.kind == 0 && !o.gone && o.dying_in > 0 && --o.dying_in == 0) explode(o);
    }
    happened(kAllGone);
    if (ending_ >= 0 && ending_-- == 0) end_fight();
}

void BaldrBattle::explode(Object& o) { // 0x53c960: attack 102 of the effects
    // Dive X: preserve the actor until control() observes its actual Down motion.
    // Both terminal goals and callbacks can wait for Down. Do not resolve any
    // goal here, or change the timing of a requested Destroyed event.
    if (format_ == BaldrFormat::DiveX && fighting_ && o.hp <= 0 && !o.seen_down && goal_end_ < 0) {
        bool pending = false;
        for (const Goal& g : goals_) {
            if (g.done || g.a != o.id) continue;
            if (g.event == kDestroyed) { pending = false; break; }
            if (g.event == kDowned) pending = true;
        }
        if (pending) {
            o.dying_in = 1;
            return;
        }
    }
    for (size_t row = 0; row < waz_files_.size(); ++row)
        if (waz_files_[row] && (*waz_files_[row])[2] == "Effect") {
            throw_attack({static_cast<int>(row), 102, px(o.x), px(o.y), px(o.z), 0, 0, 100, 0, 0});
            break;
        }
    const int id = o.id;
    o.gone = true;
    happened(kDestroyed, id);
    happened(kLeft, enemies_left() + static_cast<int>(waves_.size()));
}

void BaldrBattle::key(unsigned which, bool down) {
    if (!down) {
        keys_ &= ~which;
        return;
    }
    if (keys_ & which) return;
    keys_ |= which;
    keys_new_ |= which;
    for (int i = 0; i < 3; ++i)
        if (which == 1u << i) key_age_[i] = 0;
}

void BaldrBattle::read_keys(Object& o) {
    o.held = keys_ & 15;
    o.pressed = keys_new_ & 15;
    keys_new_ = 0;
    const int dx = ((keys_ & kKeyRight) != 0) - ((keys_ & kKeyLeft) != 0), dy = ((keys_ & kKeyDown) != 0) - ((keys_ & kKeyUp) != 0);
    static constexpr int kWays[3][3] = {{135, 180, 225}, {90, -1, 270}, {45, 0, 315}}; // by dy, dx
    o.key_way = kWays[dy + 1][dx + 1];
}

// What it does this frame: the player's keys, or the computer's thoughts (0x53bcd0).
void BaldrBattle::control(Object& o) {
    if (o.tick == 0) {
        step_combo(o);
        if (o.hover > 0 && --o.hover == 0 && o.weapon < 0) o.rates[3] = 100;
        const int now = o.hp * 100 / o.hp_max;
        happened(kHpPercent, o.id, now);
        if (const Object* me = player(); me && me != &o) { // Dive2 0x51f0b0
            const int away = px(static_cast<int>(std::hypot(o.x - me->x, o.y - me->y)));
            happened(kNear, o.id, away);
            happened(kFar, o.id, away);
        }
        const bool down = o.motion == kDown && o.hp <= 0; // for good (0x545a93)
        if (down && !o.seen_down) happened(kDowned, o.id);
        o.seen_down = down;
    }
    if (intro_ > 0 || o.hp <= 0) {
        o.key_way = -1;
        o.held = o.pressed = 0;
        if (o.weapon < 0 && o.motion <= kPose) o.move.speed = 0;
        return;
    }
    const bool busy = o.weapon >= 0 && by_serial(o.target);
    if (!busy) { // 0x509600: the nearest
        const Object* best = nullptr;
        double far = 1e18;
        for (const auto& p : objects_) {
            if (p->kind == kThing ? !p->wanted[o.side] || p->hp <= 0 : p->kind != 0 || p->side == o.side) continue;
            if (o.side == 0 && !o.player && p->kind == 0 && gear && gear->on(BaldrGear::Plug::OwnTargets)) // somebody else than the player's
                if (const Object* me = player(); me && me->target == p->serial && enemies_left() > 1) continue;
            if (p->hp <= 0 && !(p->immortal && (p->still_wanted || !p->seen_down))) continue; // Dive2 0x560d30
            if (p->gone || p->hidden) continue;
            const double d = std::hypot(p->x - o.x, p->y - o.y);
            if (d < far) far = d, best = p.get();
        }
        o.target = best ? best->serial : -1;
    }
    if (o.player) {
        read_keys(o);
        if (by_serial(o.target)) o.faces.mode = Aim::Object, o.faces.object = o.target;
        else if (o.key_way >= 0) o.faces.mode = Aim::Angle, o.faces.angle = o.key_way * kOne;
        else o.faces.mode = Aim::Own;
    } else {
        think(o);
    }
    aim(o, o.faces);
    o.want = o.faces.angle;
    o.want_add = 0;
    if (o.player && gear && gear->on(BaldrGear::Plug::DownEscape) && o.motion == kDown && o.motion_step > 0 && (o.pressed & 8) && o.boosters > 0) {
        --o.boosters; // 0x560c82
        o.stun = o.hurt = 0;
        set_motion(o, kWakeUp);
        return;
    }
    if (helpless(o)) return;

    if (o.player) {
        if (o.pressed & 8) {
            if (o.weapon >= 0 && dash_cancel(o, o.key_way >= 0 ? kBoost : kSearch)) return;
            if (o.key_way >= 0) dash(o, kBoost);
            else if (o.motion != kSearch || o.weapon >= 0) dash(o, kSearch);
        }
        pick_weapon(o);
    }
    steer(o);
}

void BaldrBattle::dash(Object& o, int motion) { // 0x539700, 0x543f90, 0x545160
    if (o.boosters <= 0 || o.motion == kWakeUp) return;
    if (o.weapon >= 0 && (motion == kBoost || o.cancel != 1)) return;
    if (!has(motion == kBoost ? BaldrGear::Plug::Boost : BaldrGear::Plug::Search, o)) return;
    if (o.weapon >= 0 && !has(BaldrGear::Plug::SearchCancel, o)) return;
    if (o.weapon >= 0) weapon_over(o);
    --o.boosters;
    set_motion(o, motion);
    o.next_motion = -1;
    if (motion == kBoost && o.key_way >= 0) o.move.angle = o.key_way * kOne;
    else o.move.angle = o.faces.angle;
    o.angle = o.want = o.move.angle;
    o.move.speed = 0;
    o.search.speed = 0;
    if (o.hot != kCooling) o.combo_time = motion == kBoost ? 50 : 100;
    if (!o.grounded) o.rise = 0, o.rates[3] = 0, o.hover = 40;
}

// An attack that has hit ends at once for a booster, a force crash for two (0x5510c0, 0x556e00). True: the button is used up.
bool BaldrBattle::dash_cancel(Object& o, int motion) {
    if (!gear || !gear->ready() || !o.arms) return false;
    const bool crash = o.arms->numbers[7] == 1;
    if (!crash && motion == kSearch && o.cancel == 1 && gear->on(BaldrGear::Plug::Search) && gear->on(BaldrGear::Plug::SearchCancel)) return false;
    const int cost = crash ? 2 : 1;
    if (!gear->on(crash ? BaldrGear::Plug::ForceExCancel : BaldrGear::Plug::ExCancel) || !o.landed || o.boosters < cost) return true;
    o.boosters -= cost;
    weapon_over(o);
    set_motion(o, kStand);
    o.combo_time = std::max(o.combo_time, 50);
    if (!o.grounded) o.rise = 0, o.rates[3] = 0, o.hover = 50;
    for (size_t row = 0; row < waz_files_.size(); ++row)
        if (waz_files_[row] && (*waz_files_[row])[2] == "Effect") {
            throw_attack({static_cast<int>(row), 63, px(o.x), px(o.y), px(o.z), 0, 0, 100, 0, 0});
            break;
        }
    return true;
}

void BaldrBattle::steer(Object& o) { // 0x542ff0, 0x544b70, 0x543b90
    const bool key = o.key_way >= 0;
    const int way = o.key_way * kOne;
    const int state = o.motion_step / 2; // starts, goes on, stops
    if (o.weapon >= 0) { // as fast as the attack lets it
        o.motion = key ? (o.gait == 1 && !o.player ? kWalk : kDash) : kStand;
        o.move.speed = key ? own_speed(o, o.motion) * kOne : 0;
        if (key) o.move.angle = turned(o.move.angle, way, 15 * kOne);
        return;
    }
    switch (o.motion) {
    case kStand: case kPose: case kWalk: {
        const int want = !key ? kStand : o.gait == 1 && !o.player ? kWalk : kDash;
        if (key && o.motion != kWalk) o.move.angle = way;
        if (o.motion != want) set_motion(o, want);
        if (want != kStand) o.move.angle = turned(o.move.angle, way, 15 * kOne);
        o.move.speed = own_speed(o, want) * kOne;
        break;
    }
    case kDash:
        if (state < 2 && !key) set_motion(o, kDash, 2);
        else if (state == 2 && key) set_motion(o, kDash);
        if (key) o.move.angle = turned(o.move.angle, way, (o.grounded ? 15 : 5) * kOne);
        o.move.speed = own_speed(o, kDash) * kOne / (o.motion_step / 2 == 2 ? 2 : 1);
        break;
    case kSearch:
        if (o.player && state < 2 && !o.grounded && !(o.held & 8) && gear && gear->on(BaldrGear::Plug::FastFall)) { // 0x5600f0
            set_motion(o, kJump);
            o.move.speed = 0;
            o.hover = 0, o.rates[3] = 100, o.rise = -24 * kOne;
            break;
        }
        if (state == 1) {
            if (o.hot != kCooling) o.combo_time = 50;
            if (!(o.held & 8)) {
                set_motion(o, kSearch, 2);
                o.search.angle = o.move.angle, o.search.speed = own_speed(o, kSearch) * kOne, o.search.slow = 512;
            }
        }
        o.want = o.move.angle;
        o.move.speed = o.motion == kSearch && o.motion_step / 2 == 1 ? own_speed(o, kSearch) * kOne : 0;
        break;
    case kBoost:
        if (state == 0 && !key && o.player) { // let go at once: the other dash (0x5442bd)
            ++o.boosters;
            dash(o, kSearch);
            return;
        }
        if (state == 1 && o.motion_frames > 10 && !(key && (o.held & 8))) {
            set_motion(o, kBoost, 2);
            o.search.angle = o.move.angle, o.search.speed = own_speed(o, kBoost) * kOne, o.search.slow = kOne;
        }
        if (o.motion_step / 2 == 1) {
            if (key) o.move.angle = way;
            const int own = own_speed(o, kBoost);
            o.move.speed = (o.motion_frames < 5 ? own * 2 - o.motion_frames * own / 5 : own) * kOne;
        } else {
            o.move.speed = 0;
        }
        o.want = o.move.angle;
        break;
    case kLand: case kWakeUp: o.move.speed = 0; break;
    default: break;
    }
}

int BaldrBattle::stance(const Object& o) const { // 0x539a00: the row of the equipment
    if ((o.held & 8) && o.motion != kBoost) return 1;
    if (o.key_way >= 0) return 3;
    const Object* t = by_serial(o.target);
    return t && std::hypot(px(t->x - o.x), px(t->y - o.y)) < 150 ? 0 : 2;
}

int BaldrBattle::slot_for(const Object& o, int button) const { // 0x5376b0
    bool any = false;
    for (int row = stance(o); row < 4; ++row) {
        const int slot = row * 3 + button;
        if (hand_[slot] < 0 || hand_[slot] >= static_cast<int>(o.mech->weapons.size()) || !o.mech->weapons[hand_[slot]].present) continue;
        any = true;
        if (!(o.used & 1u << slot)) return slot;
    }
    return any ? -2 : -1;
}

void BaldrBattle::pick_weapon(Object& o) { // 0x539a00
    if (o.motion == kWakeUp || o.cancel != 1) return;
    // Two attack buttons within three frames: a force crash (0x537790, 0x512770).
    const bool pair[2] = {key_age_[0] < 3 && key_age_[1] < 3 && has(BaldrGear::Plug::ForceAB, o),
                          key_age_[1] < 3 && key_age_[2] < 3 && has(BaldrGear::Plug::ForceBC, o)};
    for (int i = 0; i < 2; ++i)
        if (pair[i] && o.force >= kForce && hand_[12 + i] >= 0 && !(o.used & 1u << (12 + i))) {
            fire(o, hand_[12 + i], 12 + i);
            return;
        }
    if (o.hot == kOverheated || o.hot == kCooling) return;
    for (int button = 0; button < 3; ++button) {
        if (!(o.pressed & 1u << button)) continue;
        if (const int slot = slot_for(o, button); slot >= 0) {
            fire(o, hand_[slot], slot);
            return;
        }
    }
}

void BaldrBattle::fire(Object& o, int weapon, int slot) { // 0x538a10
    if (!o.mech || weapon < 0 || weapon >= static_cast<int>(o.mech->weapons.size()) || !o.mech->weapons[weapon].present) return;
    const auto& n = o.mech->weapons[weapon].numbers;
    if (o.motion == kSearch || o.motion == kBoost) { // it slides on (0x543cb0)
        o.search.angle = o.move.angle, o.search.slow = 204;
        o.search.speed = own_speed(o, o.motion) * kOne;
        o.move.speed = 0;
    }
    if (o.motion >= kSearch) o.motion = kStand;
    const int motion = o.motion;
    const bool mine = o.player && gear && gear->ready() && o.mech == gear->mech();
    start_weapon(o, weapon, mine ? std::clamp(gear->weapons[weapon].variant, 0, 2) : 0);
    o.motion = motion;
    o.next_motion = -1;
    begin_costs(o, weapon);
    o.weapon_button = slot < 0 ? 0 : slot >= 12 ? slot - 12 : slot % 3;
    o.slot = slot;
    if (slot >= 0) o.used |= 1u << slot;
    o.cancel = 0;
    if (o.player && slot >= 0) { // 0x53e530
        ++record_.used[slot].uses;
        slot_place_[slot] = 1 + static_cast<int>(std::count_if(slot_place_.begin(), slot_place_.end(), [](int p) { return p > 0; }));
    }
    happened(kWeaponUsed, o.id, weapon);
}

void BaldrBattle::gain_force(Object& o, int more) { // 0x536dc0
    const int first = o.mech->numbers[6];
    if (!(o.player && gear && gear->ready()) && (first < 0 || o.level < first)) return;
    if (o.player && gear && gear->ready()) more = more * gear->force_gain() / 100;
    o.force = std::min(o.force + more * (o.side == 1 ? 3 : 1), force_max(o));
}

void BaldrBattle::begin_costs(Object& o, int weapon) {
    const auto& n = o.mech->weapons[weapon].numbers;
    const bool mine = o.player && gear && gear->ready() && o.mech == gear->mech();
    o.armour = 0;
    o.landed = false;
    o.heat_seen = o.hp_seen = 0;
    o.combo_time = std::max(o.combo_time, 20);
    o.heat_add = (mine ? gear->weapons[weapon].heat : n[3]) * 100 * (o.side == 1 ? 100 : rate(o, kRateHeat)) / 100;
    o.heat_wait = 3;
    gain_force(o, (n[2] + 1) * 100); // 0x538e05, Dive2 0x5548e5
    if (n[7] == 1 || n[7] == 2) {
        o.force = std::max(0, o.force - kForce);
        o.hot = kSpecial;
    }
}

void BaldrBattle::weapon_over(Object& o) { // 0x5383c0
    if (o.weapon < 0) return;
    o.weapon = -1;
    o.slot = -1;
    o.cancel = 1;
    o.armour = 0;
    if (o.hot != kCooling) o.combo_time = 30;
    if (!o.grounded && o.rise > 0) o.rise = 0;
}

void BaldrBattle::end_combo(Object& o) { // 0x537940
    if (o.combo > 0) happened(kComboOver, o.id);
    if (o.player) { // 0x53d5f0
        const int length = static_cast<int>(std::count_if(slot_place_.begin(), slot_place_.end(), [](int p) { return p > 0; }));
        for (size_t i = 0; i < slot_place_.size(); ++i) {
            if (slot_place_[i] > 0) record_.used[i].heat_exp += length + slot_place_[i];
            record_.used[i].most = std::max(record_.used[i].most, slot_kills_[i]);
        }
        slot_place_.fill(0), slot_kills_.fill(0);
        combo_damage_ = combo_kills_ = 0;
    }
    o.used = 0;
    o.combo = 0;
    o.hot = kCooling;
}

void BaldrBattle::step_combo(Object& o) { // 0x524420, 0x5375b0
    step_states(o);
    if (o.heat_wait > 0 && --o.heat_wait == 0) o.heat = std::min(o.heat + o.heat_add, o.heat_max * (o.hot == kSpecial ? 3 : 1));
    if (o.hot == kNormal && o.heat >= o.heat_max) o.hot = kOverheated;
    if (o.weapon >= 0) {
        o.combo_time = std::max(o.combo_time, 20);
        return;
    }
    if (o.hot != kCooling) {
        if (o.combo_time > 0 && --o.combo_time == 0) end_combo(o);
        return;
    }
    int less = 0;
    switch (o.motion) {
    case kStand: case kPose: less = 400; break;
    case kWalk: case kJump: case kLand: case kDown: less = 200; break;
    case kDash: case kSearch: less = 100; break;
    case kBoost: less = 50; break;
    case kWakeUp: less = 900; break;
    default: break; // 0 while it is thrown about
    }
    if (o.side == 1 && less > 0) less = std::max(1, less * rate(o, kRateCooling) / 100 - (o.mech->numbers[2] & 4 ? 25 : 0));
    less = less * o.now(kCools) / 100;
    o.heat = std::max(0, o.heat - less);
    o.spent = std::min(o.spent, o.heat);
    if (o.heat > 0) return;
    o.hot = kNormal;
    o.combo_time = 0;
    if (!o.grounded && o.hovers <= 0) return; // Dive2 0x552190: cooled in the air, the boosters wait for the ground
    if (o.motion != kSearch && o.motion != kBoost) o.boosters = o.boosters_max;
    else o.combo_time = 50;
}

// What an attack costs who made it, and when the next may follow (0x526d80: slots 33, 38, 44).
void BaldrBattle::run_costs(Object& o) {
    auto cost = [&](int slot, int& seen) {
        const auto v = number(o, slot, 0);
        const int now = v ? static_cast<int>(*v) : 0, more = v ? now - seen : 0;
        seen = now;
        return more;
    };
    if (o.kind == kThing) { // what it stands
        o.hp += cost(kHpCost, o.hp_seen);
        o.hp_max = std::max(o.hp_max, o.hp);
        return;
    }
    Object* mech = o.kind == 0 ? &o : by_serial(o.owner);
    if (!mech || mech->kind != 0) return;
    if (const int more = cost(kHeatCost, o.heat_seen)) mech->heat = std::clamp(mech->heat + more, 0, mech->heat_max * (mech->hot == kSpecial ? 3 : 1));
    if (const int more = cost(kHpCost, o.hp_seen); more && o.hp > 0) o.hp = o.kind == 0 ? std::clamp(o.hp + more, 1, o.hp_max) : o.hp + more;
    run_charge(o, *mech);
    Value* state = nullptr;
    if (const WazEvent* e = event_of(o, kWazStatus, state); e && state->now[3] != 0 && e->values[kStateWhom] & 1) change_state(*mech, *e); // CWorkStatus 0x64b7d0
    if (o.kind == 0 && o.weapon >= 0) // 0x536ec0
        if (const auto v = number(o, kWazArmour, 0)) {
            const int now = static_cast<int>(*v) * 100;
            o.armour = std::max(0, o.armour + now - o.armour_seen);
            o.armour_seen = now;
        }
    if (o.kind != 0 || o.weapon < 0) return;
    if (const auto v = number(o, kWazCancel, o.cancel)) {
        if (*v == 2) o.cancel = o.landed ? 1 : 0;
        else if (*v != 3) o.cancel = static_cast<int>(*v);
    }
}

// DiveX 0x641480, 0x620ed0: the numbers an event has; the same change again starts over (1), is not taken (2) or comes on top (3).
void BaldrBattle::change_state(Object& o, const WazEvent& e) {
    const auto& n = e.values;
    if (n.size() <= kStateThere || n[kStateAgain] == 0) return;
    for (int i = 3; i < 15; ++i) { // the first three, the strength, the boosters and the force gauges, no attack changes
        if (!(n[kStateThere] >> i & 1)) continue;
        const Object::State s{i - 3, n[i], n[kStateHow], n[kStateFrames]};
        const auto same = std::find_if(o.states.begin(), o.states.end(), [&](const Object::State& one) {
            return one.which == s.which && one.value == s.value && one.adds == s.adds;
        });
        if (same == o.states.end() || n[kStateAgain] == 3) o.states.push_back(s);
        else if (n[kStateAgain] == 1) *same = s;
    }
}

void BaldrBattle::step_states(Object& o) { // DiveX 0x620930
    if (o.states.empty()) return;
    o.states.erase(std::remove_if(o.states.begin(), o.states.end(), [](Object::State& s) { return --s.left < 0; }), o.states.end());
    o.other.fill(0);
    for (auto s = o.states.rbegin(); s != o.states.rend(); ++s) // the first one of a kind is the one that counts
        o.other[s->which] = s->adds == 1 ? s->value : s->value - 100;
}

// Slot 47 (0x52aebb): a charge uses up the heat its weapon has made, and the blow gets stronger by it.
void BaldrBattle::run_charge(Object& o, Object& mech) {
    Value* v = nullptr;
    const WazEvent* e = event_of(o, kWazCharge, v);
    if (!e || e->parts.size() < 2 || !e->parts[0] || !e->parts[1]) return;
    const int length = e->end - e->start, at = o.slots[kWazCharge].frame - e->start;
    const auto now = [&](int k, double was) {
        const auto& n = e->parts[k]->values;
        const int to = e->parts[k]->type >= 2 ? 3 : 2;
        if (v->now[3] != 0) {
            v->from[k] = n[1] + (n[0] == 1 ? was : 0);
            v->to[k] = n[to + 1] + (n[to] == 1 ? was : n[to] == 2 ? v->from[k] : 0);
        }
        return static_cast<int>(at < length ? v->from[k] + (v->to[k] - v->from[k]) * at / length : v->to[k]);
    };
    const int more = now(0, 0);
    if (o.tick == 0 && mech.spent + more <= mech.heat) mech.spent = std::max(0, mech.spent + more); // 0x536d80
    o.damage_rate = now(1, o.damage_rate);
}

void BaldrBattle::after_hit(Object& by, Object& whom, int damage, bool real) { // 0x53cd10
    Object* m = by.kind == 0 ? &by : by_serial(by.owner);
    if (m && m->kind != 0) m = nullptr;
    if (m) {
        m->landed = true;
        ++m->combo;
        m->combo_time = std::max(m->combo_time, m->hot == kCooling ? 0 : 100);
        happened(kComboLength, m->id, m->combo);
    }
    if (whom.kind == kThing) {
        if (real) hit_thing(by, whom, damage);
        return;
    }
    if (!real) return;
    gain_force(whom, damage / 3);
    if (m) gain_force(*m, damage / 2 * std::min(m->combo, 10));
    if (m && m->player) { // 0x53d6f0
        combo_damage_ += damage;
        record_.damage += damage;
        record_.most_damage = std::max(record_.most_damage, combo_damage_);
        record_.combo = std::max(record_.combo, m->combo);
        if (const int slot = slot_of(by); slot >= 0) {
            auto& u = record_.used[slot];
            ++u.hits, u.damage += damage;
            if (damage > 0) u.damage_exp += std::max(1, (slot_place_[slot] + 1) * damage * 25 / 100);
        }
    }
    if (whom.player) record_.taken += damage;
    const bool stood = whom.hp > 0;
    whom.hp = std::max(0, whom.hp - damage);
    if (stood && whom.hp == 0 && whom.side == 1) note_kill(by, whom);
    // Dive2 0x5591d8: the bombs SILPHA plants, for the one stage that counts it.
    if (m && m->mech_row == 66 && by.arms && !m->mech->weapons.empty() && by.arms - m->mech->weapons.data() == 5)
        happened(kCounted, ++counted_);
    if (whom.hp > 0) return;
    happened(kHpGone, whom.id);
    if (whom.immortal || whom.dying_in != 0) return; // it stays where it falls
    const bool stays = whom.side == 1 && gear && gear->on(BaldrGear::Plug::Overkill);
    whom.dying_in = whom.mech->numbers[2] & 4 ? 30 : stays ? 90 : 1;
}

int BaldrBattle::slot_of(const Object& by) const {
    const Object* m = by.kind == 0 ? &by : by_serial(by.owner);
    if (!m || !m->player || !by.arms || m->mech->weapons.empty()) return -1;
    const auto weapon = by.arms - m->mech->weapons.data();
    for (size_t i = 0; i < hand_.size(); ++i)
        if (hand_[i] == weapon) return static_cast<int>(i);
    return -1;
}

// What it leaves behind (0x557010, 0x552910): points, and strength for those who fight it.
void BaldrBattle::note_kill(const Object& by, const Object& whom) {
    const Object* me = player();
    if (!me) return;
    const Object* m = by.kind == 0 ? &by : by_serial(by.owner);
    ++record_.destroyed[whom.mech_row];
    if (m && m->player) {
        ++combo_kills_;
        if (const int slot = slot_of(by); slot >= 0) ++record_.used[slot].kills, ++slot_kills_[slot];
    }
    if (!gear || !gear->ready()) return;
    const bool crash = by.arms && by.arms->numbers[7] == 1;
    int worth = whom.mech->numbers[4] * (whom.level + 10) * 10 / 100;
    worth = worth * (100 + me->combo + me->combo / 10 * 15) / 100;
    worth = worth * (crash ? 125 : 100) / 100 * ((std::max(combo_kills_, 1) + 3) * 25) / 100;
    worth = std::max(worth, 1);
    record_.points += worth;
    if (!survival_ || gear->on(BaldrGear::Plug::SurvivalPoints)) gear->points += worth;
    if (gear->on(BaldrGear::Plug::CrashRepair))
        heal_side((whom.mech->numbers[3] + 1) * 3 * (crash && gear->on(BaldrGear::Plug::ForceRepair) ? 2 : 1));
}

void BaldrBattle::heal_side(int hp) {
    for (const auto& o : objects_)
        if (o->kind == 0 && o->side == 0 && !o->gone && o->hp > 0) o->hp = std::min(o->hp + hp, std::max(o->hp, o->hp_max));
}

void BaldrBattle::hit_thing(Object& by, Object& whom, int damage) { // Dive2 0x550af0
    if (damage <= 0) return;
    const bool stood = whom.hp > 0;
    whom.hp -= damage;
    if (stood && whom.hp <= 0) { // 0x5501a0
        const Object* m = by.kind == 0 ? &by : by_serial(by.owner);
        happened(kBroken, whom.id);
        happened(kBrokenBy, whom.id, m ? m->id : -1);
        happened(kBrokenAll, ++broken_);
    }
    happened(kThingHp, whom.id, whom.hp_max > 0 ? whom.hp * 100 / whom.hp_max : 0);
}

bool BaldrBattle::aims_at(double& x, double& y) const {
    const Object* me = player();
    const Object* o = me ? by_serial(me->target) : nullptr;
    if (!o || o->kind != kThing) return false;
    const auto tall = box_of(*o, 4);
    x = px(o->x), y = tall ? (tall->top + tall->bottom) / 2.0 : px(o->y - o->z) - 24.0;
    return true;
}

std::vector<BaldrBattle::Fighter> BaldrBattle::fighters() const {
    std::vector<Fighter> all;
    const Object* me = player();
    for (const auto& p : objects_) {
        const Object& o = *p;
        if (o.kind != 0 || !o.mech || o.gone || o.hidden) continue;
        const auto body = body_of(o);
        const double middle = body ? (body->low + body->high) / 2.0 : px(o.z) + 40.0;
        all.push_back({o.mech, static_cast<double>(px(o.x)), px(o.y) - middle, o.hp, o.hp_max, o.heat, o.heat_max, o.boosters, o.boosters_max, o.force, force_max(o), o.guard, o.guard_max,
                       o.player, o.side == 1, me && me->target == o.serial, o.hot == kOverheated, o.hot == kCooling});
    }
    return all;
}

std::array<BaldrBattle::Hand, 3> BaldrBattle::hand() const {
    std::array<Hand, 3> all{};
    const Object* me = player();
    if (!me || !me->mech) return all;
    for (int button = 0; button < 3; ++button) {
        int slot = slot_for(*me, button);
        all[button].used = slot == -2;
        if (slot == -2)
            for (int row = stance(*me); row < 4 && slot < 0; ++row)
                if (const int w = hand_[row * 3 + button]; w >= 0 && w < static_cast<int>(me->mech->weapons.size()) && me->mech->weapons[w].present)
                    slot = row * 3 + button;
        if (slot >= 0) all[button].weapon = &me->mech->weapons[hand_[slot]];
    }
    return all;
}

bool BaldrBattle::lost() const {
    if (fighting_ || goal_end_ < 0) return false;
    return !player();
}

int BaldrBattle::combo() const {
    const Object* me = player();
    return me ? me->combo : 0;
}

} // namespace nexas
