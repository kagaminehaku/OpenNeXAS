#include "baldr_battle.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace nexas {

namespace {

constexpr int kOne = 1024;
constexpr int kNoLimit = -999;
enum Motion { kStand = 0, kWalk = 1, kDash = 2, kSearch = 3, kBoost = 4, kJump = 5, kWakeUp = 11 };
enum Kind { kMoves = 1, kAttacks = 2 };
// Where a thought's limits are.
enum Limit {
    kNear = 0, kFar = 1, kLow = 2, kHigh = 3, kFacingFrom = 4, kFacingTo = 5, kHpFrom = 6, kHpTo = 7, kHeatFrom = 8, kHeatTo = 9, kRoomFrom = 10,
    kRoomTo = 11, kFrames = 12, kEndFar = 13, kEndNear = 14, kEndLow = 15, kEndHigh = 16, kOwnStates = 19, kTheirStates = 20
};
// What a move says (0x574ac0).
enum Move { kGait = 0, kFrom = 3, kAngle = 4, kLooks = 5, kLookAngle = 6, kUp = 7, kRise = 8, kGravity = 9, kFlags = 10, kAttackChance = 11 };
enum MoveFlag { kFollows = 1, kLookFollows = 2, kAvoidsWalls = 4, kEitherSide = 8, kLookEitherSide = 16, kUneven = 32 };

int px(int v) { return (v + kOne / 2) >> 10; }

int degrees(double dx, double dy) {
    if (dx == 0 && dy == 0) return 0;
    const int a = static_cast<int>(std::lround(std::atan2(dy, dx) * 180 / 3.14159265358979323846 - 90)) % 360;
    return a < 0 ? a + 360 : a;
}

int around(int a) {
    a %= 360;
    return a < 0 ? a + 360 : a;
}

bool within(int v, int from, int to) { return (from == kNoLimit || v >= from) && (to == kNoLimit || v <= to); }

} // namespace

unsigned BaldrBattle::state_of(const Object& o) const { // 0x573950
    static constexpr unsigned kMotions[13] = {1, 2, 4, 16, 8, 1, 32, 64, 128, 256, 512, 1024, 1};
    unsigned s = o.motion >= 0 && o.motion < 13 ? kMotions[o.motion] : 1;
    s |= o.grounded ? 2048 : 4096;
    s |= o.hot == 1 ? 16384 : o.hot == 3 ? 32768 : 8192;
    s |= o.weapon < 0 ? 0x10000 : 0x20000;
    if (o.weapon >= 0 && o.cancel == 1) s |= 0x40000;
    return s;
}

namespace {

// Of each group of states it names one must be there.
bool in_state(unsigned state, unsigned wanted) {
    for (const unsigned group : {0x7ffu, 0x1800u, 0xe000u, 0x70000u})
        if ((wanted & group) && !(state & wanted & group)) return false;
    return true;
}

} // namespace

bool BaldrBattle::sees(const Object& o, const Object& other) const { // no wall between them
    const double dx = px(other.x - o.x), dy = px(other.y - o.y);
    const int n = static_cast<int>(std::hypot(dx, dy)) / 12 + 1;
    for (int i = 1; i < n; ++i)
        if (wall_at(px(o.x) + static_cast<int>(dx * i / n), px(o.y) + static_cast<int>(dy * i / n)) & 4) return false;
    return true;
}

bool BaldrBattle::may(const Object& o, const BaldrMech::Thought& t, bool answer) { // 0x573d50
    const Object* target = by_serial(o.target);
    if (!target) return false;
    if (t.kind == kAttacks) {
        const int weapon = t.what[0];
        if (o.cancel != 1 || weapon < 0 || weapon >= static_cast<int>(o.mech->weapons.size()) || !o.mech->weapons[weapon].present) return false;
        const auto& n = o.mech->weapons[weapon].numbers;
        if (o.weapon >= 0 && (o.weapon == weapon || o.mech->weapons[o.weapon].numbers[2] > n[2])) return false;
        if ((n[7] == 1 || n[7] == 2) ? o.force < 10000 : o.hot == 1 || o.hot == 3) return false;
    } else {
        const int gait = t.what[kGait];
        if ((o.motion == kSearch || o.motion == kBoost) && gait <= 2) return false;
        if (o.motion == kDash && gait == 0) return false;
        if (gait == 3 || gait == 4) {
            if (o.boosters <= 0 || (o.weapon >= 0 && (o.cancel != 1 || (o.side == 1 && o.level < 6)))) return false;
        }
        if (!o.grounded && o.hovers <= 0 && gait == 1) return false; // Dive2 0x58c3ff: one that hovers walks in the air
    }
    if (t.chance[1] > o.level) return false;
    int chance = answer ? t.chance[3] * rate(o, 4) / 100 : t.chance[2];
    if (t.kind == kAttacks) {
        if (o.move_mind.now && !answer) chance = chance * o.move_mind.now->what[kAttackChance] / 100;
        const Object* me = player();
        if (!me || me->target != o.serial) chance = t.chance[4] * chance / 100 * (o.side == 1 ? rate(o, 7) : 100) / 100;
    }
    if (random(10000) >= chance) return false;
    if (t.when.v[2] >= 0 && !holds(o, t.when)) return false;
    const auto& l = t.limits;
    const int heat = o.hot == 3 ? 0 : o.heat * 100 / std::max(1, o.heat_max);
    if (!within(o.hp * 100 / o.hp_max, l[kHpFrom], l[kHpTo]) || !within(heat, l[kHeatFrom], l[kHeatTo]) || !within(100 - heat, l[kRoomFrom], l[kRoomTo]))
        return false;
    const int dx = px(target->x - o.x), dy = px(target->y - o.y);
    if (!within(static_cast<int>(std::hypot(dx, dy)), l[kNear], l[kFar])) return false;
    if (!within(px(target->z - o.z), l[kLow], l[kHigh])) return false;
    int facing = std::abs(around(px(o.angle)) - degrees(dx, dy));
    if (facing > 180) facing = 360 - facing;
    if (!within(facing, l[kFacingFrom], l[kFacingTo])) return false;
    if (!in_state(state_of(o), static_cast<unsigned>(l[kOwnStates])) || !in_state(state_of(*target), static_cast<unsigned>(l[kTheirStates]))) return false;
    if ((t.sees & 1) && !sees(o, *target)) return false;
    if ((t.sees & 2) && sees(o, *target)) return false;
    return true;
}

const BaldrMech::Thought* BaldrBattle::pick(const Object& o, int kind, bool answer) { // 0x5727a0
    if (!o.mech || o.mech->minds.empty()) return nullptr;
    std::vector<const BaldrMech::Thought*> best;
    const size_t mind = o.mind >= 0 && o.mind < static_cast<int>(o.mech->minds.size()) ? static_cast<size_t>(o.mind) : 0;
    for (const auto& t : o.mech->minds[mind].thoughts) {
        if (t.kind != kind || (answer && !(t.answers & 1)) || (!best.empty() && t.chance[0] > best[0]->chance[0])) continue;
        if (!may(o, t, answer)) continue;
        if (!best.empty() && t.chance[0] < best[0]->chance[0]) best.clear();
        best.push_back(&t);
    }
    return best.empty() ? nullptr : best[static_cast<size_t>(random(static_cast<int>(best.size())))];
}

bool BaldrBattle::over(const Object& o, const Object::Thinking& m) const { // 0x5753e0
    const BaldrMech::Thought& t = *m.now;
    const auto& l = t.limits;
    if (l[kFrames] >= 0 && m.frames >= l[kFrames]) return true;
    if (state_of(o) & static_cast<unsigned>(t.ends[0])) return true;
    const Object* target = by_serial(o.target);
    if (!target) return true;
    if (state_of(*target) & static_cast<unsigned>(t.ends[1])) return true;
    const int d = static_cast<int>(std::hypot(px(target->x - o.x), px(target->y - o.y)));
    if ((l[kEndFar] != kNoLimit && d > l[kEndFar]) || (l[kEndNear] != kNoLimit && d < l[kEndNear])) return true;
    const int up = px(target->z - o.z);
    if ((l[kEndLow] != kNoLimit && up > l[kEndLow]) || (l[kEndHigh] != kNoLimit && up < l[kEndHigh])) return true;
    if ((t.ends_sees & 1) && sees(o, *target)) return true;
    return (t.ends_sees & 2) && !sees(o, *target);
}

void BaldrBattle::start_move(Object& o, const BaldrMech::Thought& t) { // 0x574ac0
    auto& m = o.move_mind;
    m.now = &t;
    m.frames = 0;
    const int flags = t.what[kFlags];
    m.sign = (flags & kEitherSide) && random(2) ? -1 : 1;
    m.look_sign = (flags & kLookEitherSide) && random(2) ? -1 : 1;
    m.way = random(360);
    m.look = (flags & kUneven) ? random(61) - 30 : 0;
    o.gait = t.what[kGait] == 1 ? 1 : 2;
    run_move(o);
    if (t.what[kGait] == 3) dash(o, kBoost);
    else if (t.what[kGait] == 4) dash(o, kSearch);
    if (t.what[kUp] == 2 && o.grounded && o.weapon < 0) {
        const int speed = own_speed(o, kDash) * kOne;
        set_motion(o, kJump);
        o.rise = std::max(0, t.what[kRise]) * kOne;
        o.gravity = 51200;
        o.rates[3] = t.what[kGravity] == kNoLimit ? 100 : t.what[kGravity];
        if (o.key_way >= 0) o.move.angle = o.key_way * kOne, o.move.speed = speed;
        o.grounded = false;
    }
}

void BaldrBattle::run_move(Object& o) { // 0x574c70
    auto& m = o.move_mind;
    const auto& w = m.now->what;
    const Object* target = by_serial(o.target);
    if (!target) return;
    const int to = degrees(px(target->x - o.x), px(target->y - o.y));
    if (w[kGait] == 0) {
        o.key_way = -1;
    } else if (m.frames == 0 || (w[kFlags] & kFollows)) {
        const int from = w[kFrom] == 1 ? m.way : to;
        o.key_way = around(from + w[kAngle] * m.sign + m.look);
        if (w[kFlags] & kAvoidsWalls) { // the nearest way that is free
            const double far = 48;
            for (int i = 0; i < 9; ++i) {
                const int a = around(o.key_way + (i + 1) / 2 * 45 * (i % 2 ? m.sign : -m.sign));
                const double r = a * 3.14159265358979323846 / 180;
                unsigned what = 0;
                if (!blocked(o, px(o.x) + static_cast<int>(-std::sin(r) * far), px(o.y) + static_cast<int>(std::cos(r) * far), what)) {
                    o.key_way = a;
                    break;
                }
            }
        }
    }
    o.held = w[kGait] == 3 || w[kGait] == 4 ? 8 : 0;
    if (w[kUp] == 3 && w[kRise] != kNoLimit) o.rise = std::clamp(w[kRise] - px(o.z), -6, 6) * kOne;
    if (w[kUp] == 4) o.rise = std::clamp(px(target->z - o.z), -6, 6) * kOne;
    if (m.frames != 0 && !(w[kFlags] & kLookFollows) && w[kLooks] != 1) return;
    o.faces.mode = Aim::Angle;
    o.faces.angle = around((w[kLooks] == 1 ? to : o.key_way >= 0 ? o.key_way : to) + w[kLookAngle] * m.look_sign) * kOne;
}

void BaldrBattle::think(Object& o) { // 0x5725e0
    o.pressed = 0;
    const Object* target = by_serial(o.target);
    if (!target || helpless(o)) {
        o.key_way = -1;
        o.held = 0;
        o.move_mind.now = o.attack_mind.now = nullptr;
        o.faces.mode = Aim::Own;
        return;
    }
    // The target has just begun an attack: some answer it.
    const bool answers = target->weapon >= 0 && target->heat_wait == 3 && target->target == o.serial;
    auto& m = o.move_mind;
    if (m.now) {
        ++m.frames;
        if (over(o, m)) m.now = nullptr;
    }
    const BaldrMech::Thought* t = answers ? pick(o, kMoves, true) : nullptr;
    if (!t && !m.now) t = pick(o, kMoves, false);
    if (t) {
        start_move(o, *t);
    } else if (m.now) {
        run_move(o);
    } else {
        o.key_way = -1;
        o.held = 0;
        o.faces.mode = Aim::Object, o.faces.object = target->serial;
    }
    if (o.motion == kWakeUp) return;
    t = answers ? pick(o, kAttacks, true) : nullptr;
    if (!t) t = pick(o, kAttacks, false);
    if (t) fire(o, t->what[0], -1);
}

} // namespace nexas
