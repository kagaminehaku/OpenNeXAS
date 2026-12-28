#include "baldr_battle.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace nexas {

namespace {

constexpr int kOne = 1024;
constexpr int kNone = -999;
constexpr int kForce = 10000;
enum Motion { kStand = 0, kWalk = 1, kDash = 2, kSearch = 3, kBoost = 4, kJump = 5, kLand = 6, kStagger = 7, kThrown = 8, kSlammed = 9,
              kDown = 10, kWakeUp = 11, kPose = 12 }; // 0x1250
enum Hot { kNormal = 0, kOverheated = 1, kSpecial = 2, kCooling = 3 }; // 0x12ec
enum Event {
    kTime = 0, kHpPercent = 2, kHpGone = 3, kDowned = 4, kDestroyed = 5, kAllGone = 6, kLeft = 7, kWokeUp = 9, kComboOver = 10,
    kWeaponUsed = 13, kComboLength = 14, kStruck = 18, kStruckBy = 19
};
enum Slots { kHpCost = 33, kHeatCost = 38 };

// 0x7871a0, by level: hp, the player's heat, how fast it cools, attack, answers, ?, ?, attacks on one that is busy: percent.
constexpr int kRates[11][8] = {
    {50, 125, 30, 80, 0, 0, 0, 20},      {63, 120, 35, 90, 0, 0, 0, 30},     {75, 115, 40, 95, 0, 0, 0, 40},
    {88, 110, 45, 100, 0, 0, 0, 50},     {100, 100, 50, 100, 0, 0, 0, 60},   {125, 90, 65, 100, 25, 0, 10, 70},
    {150, 80, 80, 105, 50, 0, 25, 80},   {175, 70, 100, 110, 70, 0, 50, 90}, {200, 60, 110, 120, 80, 0, 75, 100},
    {225, 50, 120, 130, 90, 0, 90, 100}, {250, 40, 130, 140, 100, 0, 100, 100}};
enum Rate { kRateHp = 0, kRateHeat = 1, kRateCooling = 2, kRateAttack = 3 };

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

int BaldrBattle::rate(const Object& o, int which) const { return kRates[std::clamp(o.level, 0, 10)][which]; }

const BaldrBattle::Object* BaldrBattle::player() const {
    for (const auto& o : objects_)
        if (o->player && !o->gone) return o.get();
    return nullptr;
}
BaldrBattle::Object* BaldrBattle::player() { return const_cast<Object*>(std::as_const(*this).player()); }

void BaldrBattle::arm(Object& o, int level, int hp) { // 0x53ad80, 0x5370e0
    o.level = std::clamp(level, 0, 10);
    o.hp_max = std::max(1, o.mech->numbers[5] * 10 * rate(o, kRateHp) / 100);
    o.hp = o.hp_max * std::clamp(hp, 0, 100) / 100;
    o.heat = 0;
    o.heat_max = 8000;
    const int first = o.mech->numbers[8], each = std::max(1, o.mech->numbers[9]);
    o.boosters_max = o.level < first ? 0 : std::min(4, 1 + (o.level - first) / each);
    o.boosters = o.boosters_max;
}

int BaldrBattle::enemies_left() const {
    int n = 0;
    for (const auto& o : objects_)
        if (o->kind == 0 && o->side == 1 && !o->gone && o->hp > 0 && !o->immortal) ++n;
    return n;
}

std::optional<int> BaldrBattle::fight(uint32_t id, const std::vector<int>& args) {
    auto I = [&](size_t i) { return i < args.size() ? args[i] : 0; };
    switch (id) {
    case 0x20f: // 0x585f40 (slot, weapon)
        if (I(0) >= 0 && I(0) < static_cast<int>(hand_.size())) hand_[I(0)] = I(1);
        return 0;
    case 0x210: hand_.fill(-1); return 0;
    case 0x1ea: case 0x1ed: return 0;
    case 0x1b5: return talk.empty() ? 0 : 1; // 0x481500
    case 0x1e2: return 0; // the fight itself: step() until it is over
    default: break;
    }
    if (!started_) return std::nullopt;
    switch (id) {
    case 0x1e5: begin_fight(); return 0;
    case 0x226: case 0x22b: return 0;
    case 0x228: // 0x585330: it can be beaten but not destroyed
        if (Object* o = find(I(0))) o->immortal = I(1) != 0;
        return 0;
    case 0x27d: // 0x587f10
        waves_.push_back({I(0), I(1), I(2), I(3), I(4), I(5), I(6), I(7)});
        return 0;
    case 0x27e:
        waves_.clear();
        wave_clock_ = 0;
        return 0;
    case 0x27f: goals_.push_back({I(0), I(1), I(2), I(3), I(4), I(5)}); return 0;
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
    intro_ = kIntro;
    fight_clock_ = 0;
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
        o.heat = o.hot = o.combo = o.combo_time = o.force = o.dying_in = 0;
        o.used = 0;
        o.cancel = 1;
        o.hidden = false;
        o.look = Look::Plain;
        o.move_mind = o.attack_mind = Object::Thinking{};
        if (o.motion != kStand) set_motion(o, kStand);
    }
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
        if (o.hp <= 0) {
            o.gone = true;
            continue;
        }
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
                                 o.level, o.immortal ? 1 : 0});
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
        if (!find(v[0])) act(0x211, {v[0], v[1], v[2], v[3], v[4], v[5], v[6], 100, 100});
        Object* o = find(v[0]);
        if (!o) continue;
        put(*o, v[3], v[4], v[5]);
        o->angle = o->want = o->faces.angle = v[6] * kOne;
        o->faces.mode = Aim::Angle;
        o->hp = v[7], o->hp_max = std::max(1, v[8]);
        o->level = v[9];
        o->immortal = v[10] != 0;
        set_motion(*o, kStand);
    }
    for (const auto& o : objects_)
        if (o->kind != 0 || !left.count(o->id)) o->gone = true;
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

void BaldrBattle::happened(int event, int a, int b) { // 0x5085b0, 0x7873e8
    if (!fighting_) return;
    for (size_t i = 0; i < goals_.size(); ++i) {
        Goal& g = goals_[i];
        if (g.done || g.event != event) continue;
        bool holds = false;
        switch (event) {
        case kTime: holds = a >= g.a; break;
        case kHpPercent: holds = a == g.a && b <= g.b; break;
        case kAllGone: holds = enemies_left() == 0 && waves_.empty(); break;
        case kLeft: holds = a <= g.a; break;
        case kWeaponUsed: case kStruckBy: holds = a == g.a && (g.b == kNone || b == g.b); break;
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
}

void BaldrBattle::step_waves() { // 0x511f60, 0x511ce0
    if (waves_.empty()) return;
    int here = enemies_left();
    if (here == 0) { // nobody to wait for (0x512080)
        int next = INT32_MAX;
        for (const Wave& w : waves_) next = std::min(next, w.delay);
        wave_clock_ = std::max(wave_clock_, next);
    } else {
        ++wave_clock_;
    }
    for (size_t i = 0; i < waves_.size();) {
        const Wave w = waves_[i];
        if (wave_clock_ < w.delay || here >= w.most) {
            ++i;
            continue;
        }
        waves_.erase(waves_.begin() + static_cast<std::ptrdiff_t>(i));
        int x = width() / 2, y = height() / 2;
        if (!arena_->section_c.empty()) {
            const auto& at = arena_->section_c[static_cast<size_t>(random(static_cast<int>(arena_->section_c.size())))].values;
            x = at[0], y = at[1];
        }
        const size_t before = objects_.size();
        int id = w.id;
        if (id < 0) id = 1000 + ++wave_ids_;
        act(0x211, {id, w.mech, w.side == 0 ? -2 : -3, x, y, std::max(w.z, 0), random(360), 100, 100});
        if (objects_.size() == before) continue;
        Object& o = *objects_.back();
        arm(o, w.level + (w.side == 0 ? 4 : (difficulty ? difficulty() : 2) * 2), w.hp);
        o.look = Look::Appear;
        o.look_frames = 30, o.look_at = 0;
        if (w.side != 0) ++here;
    }
}

void BaldrBattle::step_fight() {
    for (int& age : key_age_) ++age;
    if (intro_ > 0) {
        --intro_;
        return;
    }
    ++fight_clock_;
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
        if (o.motion == kDown && !o.seen_down) happened(kDowned, o.id);
        o.seen_down = o.motion == kDown;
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
            if (p->kind != 0 || p->gone || p->hp <= 0 || p->side == o.side || p->hidden) continue;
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
    if (helpless(o)) return;

    if (o.player) {
        if (o.pressed & 8) {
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
    const bool pair[2] = {key_age_[0] < 3 && key_age_[1] < 3, key_age_[1] < 3 && key_age_[2] < 3};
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
    start_weapon(o, weapon, 0);
    o.motion = motion;
    o.next_motion = -1;
    o.weapon_button = slot < 0 ? 0 : slot >= 12 ? slot - 12 : slot % 3;
    o.slot = slot;
    if (slot >= 0) o.used |= 1u << slot;
    o.cancel = 0;
    o.landed = false;
    o.heat_seen = o.hp_seen = 0;
    o.combo_time = std::max(o.combo_time, 20);
    o.heat_add = n[3] * 100 * (o.side == 1 ? 100 : rate(o, kRateHeat)) / 100;
    o.heat_wait = 3;
    if (n[7] == 1 || n[7] == 2) {
        o.force = std::max(0, o.force - kForce);
        o.hot = kSpecial;
    }
    happened(kWeaponUsed, o.id, weapon);
}

void BaldrBattle::weapon_over(Object& o) { // 0x5383c0
    if (o.weapon < 0) return;
    o.weapon = -1;
    o.slot = -1;
    o.cancel = 1;
    if (o.hot != kCooling) o.combo_time = 30;
    if (!o.grounded && o.rise > 0) o.rise = 0;
}

void BaldrBattle::end_combo(Object& o) { // 0x537940
    if (o.combo > 0) happened(kComboOver, o.id);
    o.used = 0;
    o.combo = 0;
    o.hot = kCooling;
}

void BaldrBattle::step_combo(Object& o) { // 0x524420, 0x5375b0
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
    o.heat = std::max(0, o.heat - less);
    if (o.heat > 0 || !o.grounded) return;
    o.hot = kNormal;
    o.combo_time = 0;
    if (o.motion != kSearch && o.motion != kBoost) o.boosters = o.boosters_max;
    else o.combo_time = 50;
}

// What an attack costs who made it, and when the next may follow (0x526d80: slots 33, 38, 44).
void BaldrBattle::run_costs(Object& o) {
    Object* mech = o.kind == 0 ? &o : by_serial(o.owner);
    if (!mech || mech->kind != 0) return;
    auto cost = [&](int slot, int& seen) {
        const auto v = number(o, slot, 0);
        const int now = v ? static_cast<int>(*v) : 0, more = v ? now - seen : 0;
        seen = now;
        return more;
    };
    if (const int more = cost(kHeatCost, o.heat_seen)) mech->heat = std::clamp(mech->heat + more, 0, mech->heat_max * (mech->hot == kSpecial ? 3 : 1));
    if (const int more = cost(kHpCost, o.hp_seen); more && mech->hp > 0) mech->hp = std::clamp(mech->hp + more, 1, mech->hp_max);
    if (o.kind != 0 || o.weapon < 0) return;
    if (const auto v = number(o, kWazCancel, o.cancel)) {
        if (*v == 2) o.cancel = o.landed ? 1 : 0;
        else if (*v != 3) o.cancel = static_cast<int>(*v);
    }
}

void BaldrBattle::after_hit(Object& by, Object& whom, int damage, bool real) { // 0x53cd10
    Object* m = by.kind == 0 ? &by : by_serial(by.owner);
    if (m && m->kind != 0) m = nullptr;
    if (m) {
        m->landed = true;
        ++m->combo;
        m->combo_time = std::max(m->combo_time, m->hot == kCooling ? 0 : 100);
        happened(kComboLength, m->id, m->combo);
        happened(kStruckBy, whom.id, m->id);
    }
    happened(kStruck, whom.id);
    if (!real) return;
    auto gain = [&](Object& o, int more) { // 0x536dc0
        const int first = o.mech->numbers[6];
        if (first < 0 || o.level < first) return;
        o.force = std::min(o.force + more * (o.side == 1 ? 3 : 1), kForce);
    };
    gain(whom, damage / 3);
    if (m) gain(*m, damage / 2 * std::min(m->combo, 10));
    whom.hp = std::max(0, whom.hp - damage);
    if (whom.hp > 0) return;
    if (whom.immortal) {
        whom.hp = 1;
        happened(kHpGone, whom.id);
    } else if (whom.dying_in == 0) {
        whom.dying_in = whom.mech->numbers[2] & 4 ? 30 : 1;
    }
}

std::vector<BaldrBattle::Fighter> BaldrBattle::fighters() const {
    std::vector<Fighter> all;
    const Object* me = player();
    for (const auto& p : objects_) {
        const Object& o = *p;
        if (o.kind != 0 || !o.mech || o.gone || o.hidden) continue;
        const auto body = body_of(o);
        const double middle = body ? (body->low + body->high) / 2.0 : px(o.z) + 40.0;
        all.push_back({o.mech, static_cast<double>(px(o.x)), px(o.y) - middle, o.hp, o.hp_max, o.heat, o.heat_max, o.boosters, o.boosters_max, o.force,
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
