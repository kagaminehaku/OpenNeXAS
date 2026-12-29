#include "baldr_battle.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace nexas {

namespace {

constexpr int kOne = 1024;
constexpr int kTurn = 360 * kOne;

int px(int v) { return (v + kOne / 2) >> 10; }

int around(int angle) {
    angle %= kTurn;
    return angle < 0 ? angle + kTurn : angle;
}

int towards(int from, int to) { // the shorter way round
    int d = around(to) - around(from);
    if (d > kTurn / 2) d -= kTurn;
    if (d < -kTurn / 2) d += kTurn;
    return d;
}

double radians(int angle) { return angle / static_cast<double>(kOne) * 3.14159265358979323846 / 180; }

int angle_to(double dx, double dy) { // 0x51db60
    if (dx == 0 && dy == 0) return 0;
    return around(static_cast<int>(std::lround((std::atan2(dy, dx) * 180 / 3.14159265358979323846 - 90) * kOne)));
}

bool is_value(int type) { return type == 0 || type == 1 || type == 2 || type == 3; }

} // namespace

double BaldrBattle::Vector::x() const { return -std::sin(radians(angle)) * speed; } // 0x530520
double BaldrBattle::Vector::y() const { return std::cos(radians(angle)) * speed; }

int BaldrBattle::random(int n) { // MSVC's rand()
    seed_ = seed_ * 214013u + 2531011u;
    return n > 0 ? static_cast<int>((seed_ >> 16) & 0x7fff) % n : 0;
}

void BaldrBattle::want_attack(Object& o, int group, int attack, int block) {
    o.pending = 2, o.pending_a = group, o.pending_b = attack, o.pending_c = block;
}

// 0x528a00: none of the slots does anything any more; what it looks like stays.
void BaldrBattle::clear_attack(Object& o) {
    o.attack_no = o.block = -1;
    o.running = nullptr;
    o.slots.clear();
    o.loops.clear();
    o.tick = 0;
    see_parent(o);
}

bool BaldrBattle::begin_attack(Object& o, int group, int attack, int block) { // 0x52bb90, 0x52a620
    const WazFile* file = attacks(group);
    if (!file || attack < 0 || attack >= static_cast<int>(file->attacks.size()) || !file->attacks[attack].present) return false;
    o.attacks = group;
    o.attack_no = attack;
    o.loops.clear();
    const auto& order = file->attacks[attack].order;
    for (int i = 0; i < static_cast<int>(order.size()); ++i)
        if (order[i][1] > 0) o.loops.push_back({i - 1, order[i][0], order[i][1] - 1});
    return begin_block(o, std::max(block, 0));
}

bool BaldrBattle::begin_block(Object& o, int entry) { // 0x529a90, 0x529260
    const WazFile* file = attacks(o.attacks);
    if (!file || o.attack_no < 0 || o.attack_no >= static_cast<int>(file->attacks.size()) || entry < 0) return false;
    const WazAttack& a = file->attacks[o.attack_no];
    while (entry < static_cast<int>(a.order.size()) && a.order[entry][1] > 0) ++entry;
    if (entry >= static_cast<int>(a.order.size())) return false;
    const int block = a.order[entry][0];
    if (block < 0 || block >= static_cast<int>(a.blocks.size())) return false;
    o.block = entry;
    o.running = &a.blocks[block];
    o.slots.assign(kWazSlots, Slot{});
    for (int k = 0; k < kWazSlots; ++k) {
        const WazSlot& def = o.running->slots[k];
        o.slots[k].started.assign(def.events.size(), 0);
        o.slots[k].values.resize(def.events.size());
        for (const WazLoop& l : def.loops) o.slots[k].loops.push_back(l.count - 1);
    }
    o.tick = 0;
    see_parent(o);
    return true;
}

void BaldrBattle::see_parent(Object& o) { // 0x5292c9: what its parent does as this begins
    if (const Object* p = by_serial(o.parent)) o.parent_before[0] = p->attacks, o.parent_before[1] = p->attack_no, o.parent_before[2] = p->block;
}

int BaldrBattle::next_block(Object& o) { // 0x528720
    int entry = o.block;
    for (auto& l : o.loops)
        if (l[0] == entry && l[2] > 0) {
            --l[2];
            return l[1];
        }
    return entry + 1;
}

bool BaldrBattle::change(Object& o) { // 0x52c2c0
    for (int guard = 0; o.pending != 0 && guard < 16; ++guard) {
        const int kind = o.pending, a = o.pending_a, b = o.pending_b, c = o.pending_c;
        o.pending = 0;
        bool done = true;
        switch (kind) {
        case 1: done = begin_block(o, a); break;
        case 2:
            if (a < 0 && a != -998 && b < 0 && b != -998) {
                clear_attack(o);
                break;
            }
            done = begin_attack(o, a < 0 ? o.attacks : a, b < 0 ? o.attack_no : b, c);
            break;
        case 3: { // a motion's: of this mech or of another
            if (b < 0) {
                clear_attack(o);
                break;
            }
            const BaldrMech* m = a < 0 ? o.mech : mech(a);
            done = m && begin_attack(o, m->attacks(), b, 0);
            break;
        }
        case 5: return false;
        default: break;
        }
        if (done) continue;
        if (o.kind != 0) return false; // it has nothing left to do
        clear_attack(o);
        if (fighting_ && o.weapon >= 0) {
            weapon_over(o);
            set_motion(o, o.key_way >= 0 ? 2 : 0);
            continue;
        }
        if (counts_) weapon_over(o);
        o.weapon = -1;
        if (o.motion == 1) set_motion(o, 1); // the other foot (0x547b20)
        else if (o.motion >= 2 && o.motion <= 4 && o.motion_step < (fighting_ ? 2 : 4)) set_motion(o, o.motion, 1);
        else if (o.motion >= 2 && o.motion <= 4 && o.motion_step < 4) set_motion(o, o.motion, 2); // 0x543890, 0x544830, 0x545660
        else set_motion(o, 0); // 0x5472d0
    }
    return true;
}

// 0x528ac0: a frame is over after `ticks` steps; then every slot goes on, back to its loop's start when it has one.
void BaldrBattle::next_frame(Object& o) {
    if (o.tick == 0) o.ticks = o.tick = std::max(1, frame_ticks_);
    ++o.age;
    if (--o.tick > 0) return;
    if (o.queue_at >= 0 && o.queue_at < static_cast<int>(o.queue.size())) ++o.queue[o.queue_at].count;
    if (!o.running) return;
    for (int k = 0; k < kWazSlots; ++k) {
        Slot& s = o.slots[k];
        const WazSlot& def = o.running->slots[k];
        bool back = false;
        for (size_t i = 0; i < def.loops.size() && !back; ++i) {
            if (def.loops[i].end != s.frame) continue;
            if (def.loops[i].count >= 0 && s.loops[i] <= 0) {
                s.loops[i] = def.loops[i].count - 1;
                continue;
            }
            if (def.loops[i].count >= 0) --s.loops[i];
            s.frame = def.loops[i].start;
            back = true;
            for (size_t e = 0; e < def.events.size(); ++e)
                if (def.events[e].start >= def.loops[i].start || def.events[e].end <= def.loops[i].end) s.started[e] = 0;
        }
        if (!back) ++s.frame;
    }
}

// 0x550470: the slot's event of this frame. `value` is where its numbers are; they are made when it starts.
const WazEvent* BaldrBattle::event_of(Object& o, int slot, Value*& value) {
    value = nullptr;
    if (!o.running) return nullptr;
    Slot& s = o.slots[slot];
    const auto& events = o.running->slots[slot].events;
    for (size_t i = 0; i < events.size(); ++i) {
        const WazEvent& e = events[i];
        if (s.frame < e.start || s.frame > e.end) continue;
        value = &s.values[i];
        if (!s.started[i]) {
            s.started[i] = 1;
            *value = Value{};
            value->now[3] = 1; // it starts now
        } else {
            value->now[3] = 0;
        }
        return &e;
    }
    return nullptr;
}

// A slot whose events are a number that goes from one to another (0x506460 .. 0x5065c0); `now` is what it was.
std::optional<double> BaldrBattle::number(Object& o, int slot, double now) {
    Value* v = nullptr;
    const WazEvent* e = event_of(o, slot, v);
    if (!e || !is_value(e->type)) return std::nullopt;
    const bool spread = e->type >= 2; // with a random part on each side
    const auto& n = e->values;
    const int to = spread ? 3 : 2;
    if (v->now[3] != 0) {
        v->from[0] = n[1] + (n[0] == 1 ? now : 0);
        if (spread && n[2] > 0) v->from[0] += random(n[2]);
        v->to[0] = n[to + 1] + (n[to] == 1 ? now : n[to] == 2 ? v->from[0] : 0);
        if (spread && n[5] > 0) v->to[0] += random(n[5]);
    }
    const int length = (e->end - e->start + 1) * o.ticks - 1;
    int at = (o.slots[slot].frame - e->start) * o.ticks;
    if (o.tick > 0) at += o.ticks - o.tick;
    v->now[0] = at < length && e->end > e->start ? v->from[0] + (v->to[0] - v->from[0]) * at / length : v->to[0];
    return v->now[0];
}

const BaldrBattle::Object* BaldrBattle::object_of(const Object& o, int which) const { // 0x57be40, the rows OBJECTPOS of Term.grp
    auto nearest = [&](int side, bool same_mech, bool other_mech) {
        const Object* best = nullptr;
        double far = 1e18;
        for (const auto& p : objects_) {
            if (p->kind != 0 || p->gone || p->hp <= 0 || p->side != side || p.get() == &o || p->serial == o.owner) continue;
            if ((same_mech && p->mech != o.mech) || (other_mech && p->mech == o.mech)) continue;
            const double d = std::hypot(p->x - o.x, p->y - o.y);
            if (d < far) far = d, best = p.get();
        }
        return best;
    };
    switch (which) {
    case kWhomSelf: return &o;
    case kWhomTarget: {
        if (const Object* t = by_serial(o.target)) return t;
        return nullptr;
    }
    case kWhomParent: return by_serial(o.parent);
    case kWhomMech: return o.kind == 0 ? &o : by_serial(o.owner);
    case kWhomFriend: return nearest(o.side, false, false);
    case kWhomFriendSame: return nearest(o.side, true, false);
    case kWhomFriendOther: return nearest(o.side, false, true);
    case kWhomEnemy: return nearest(o.side == 1 ? 0 : 1, false, false);
    case kWhomLastHit: return by_serial(o.last_hit);
    case kWhomAttacker: return by_serial(o.attacker);
    case kWhomParentTarget: {
        const Object* p = by_serial(o.parent);
        return p ? by_serial(p->target) : nullptr;
    }
    case kWhomLastShot: return by_serial(o.last_shot);
    case kWhomKeptTo: return by_serial(o.vector_place);
    default: return nullptr;
    }
}

std::optional<int> BaldrBattle::angle_of(const Object& o, const WazTerm& t) { // 0x57c790
    switch (t.kind()) {
    case 1: case 2: {
        const Object* a = nullptr;
        const Object* b = nullptr;
        int from[3], to[3];
        if (!place_of(o, t, false, from, &a) || !a) {
            WazTerm one = t;
            one.v[1] = 1;
            if (!place_of(o, one, false, from, &a) || !a) return std::nullopt;
        }
        if (!place_of(o, t, true, to, &b) || !b || a == b) return a->angle;
        return angle_to(to[0] - from[0], to[1] - from[1]);
    }
    case 3: { // one that somebody has (0x57c350)
        const Object* a = object_of(o, t.v[8]);
        if (!a) return std::nullopt;
        int add = 0;
        if (format_ != BaldrFormat::Dive1) { // and so much more: the other way round when it looks to the other side
            add = (a->flip_x ? -t.v[6] : t.v[6]) * kOne;
            if (t.v[7] > 0) add += (random(t.v[7]) - t.v[7] / 2) * kOne;
        }
        if (t.v[2] == 3) return (format_ == BaldrFormat::Dive1 ? a->faces.angle : a->angle) + add;
        if (t.v[2] == 1 || t.v[2] == 2) return (a->going_x == 0 && a->going_y == 0 ? a->want : angle_to(a->going_x, a->going_y)) + add;
        if (t.v[2] == 4 && a->key_way >= 0) return a->key_way * kOne + add;
        return a->angle + add;
    }
    case 4: return t.v[6] * kOne;
    default: return std::nullopt;
    }
}

// A condition, by its way through Term.grp (0x580fa0; what each asks: 0x57dac0 .. 0x57e9e0).
bool BaldrBattle::holds(const Object& self, const WazTerm& t) {
    auto compare = [&](int at, double value, double whole) {
        const double a = t.v[6], b = t.v[7], percent = whole != 0 ? value * 100 / whole : 0;
        switch (t.v[at]) {
        case 0: return value == a;
        case 1: return value != a;
        case 2: return value <= a;
        case 3: return value >= a;
        case 4: return value < a;
        case 5: return value > a;
        case 6: return value >= a && value <= b;
        case 7: return value < a || value > b;
        case 8: return percent == a;
        case 9: return percent != a;
        case 10: return percent <= a;
        case 11: return percent >= a;
        case 12: return percent < a;
        case 13: return percent > a;
        case 14: return percent >= a && percent <= b;
        case 15: return percent < a || percent > b;
        default: return false;
        }
    };
    auto ask = [&]() -> bool {
        if (t.kind() == 0) return true;
        if (t.kind() == 1) return t.v[2] == 0 && random(10000) < t.v[6];
        if (t.kind() != 2) return false;
        const Object* p = object_of(self, t.v[8]);
        const int row = t.v[3];
        if (!p) return t.v[2] == 1 && row == 0;
        const Object& o = *p;
        auto over = [&] { // nothing left to hit (0x57ea66)
            if (o.hp <= 0) return true;
            Value* v = nullptr;
            for (int k = 0; k < 2; ++k)
                if (event_of(const_cast<Object&>(o), kWazHitMelee + k, v)) {
                    if (o.hits_left[k] == 0) return true;
                }
            return false;
        };
        switch (t.v[2]) {
        case 0:
            switch (row) {
            case 0: return compare(4, o.counter, 0);
            case 1: return compare(4, o.age, 0);
            case 3: case 4: return compare(4, o.hits_made, 0);
            case 5: return over();
            case 6: return over() || (o.touched & (4 | 16)) != 0;
            default: return false;
            }
        case 1:
            switch (row) {
            case 1: return o.kind == 0 && o.motion == 0;
            case 2: return o.kind == 0 && o.motion == 1;
            case 3: return o.kind == 0 && o.motion == 2;
            case 4: return o.kind == 0 && o.motion == 3;
            case 5: return o.kind == 0 && o.motion == 4;
            case 7: return o.kind == 0 && o.motion == 7;
            case 8: return o.kind == 0 && o.motion == 8;
            case 9: return o.kind == 0 && o.motion == 10;
            case 10: return o.kind == 0 && helpless(o);
            case 11: return o.kind == 0 && o.motion == 11;
            case 12: return o.kind == 0 && o.weapon >= 0;
            case 13: return o.kind == 0 && o.attacks == t.v[6] && o.attack_no == t.v[7];
            case 15: return o.kind == 0 && o.player; // DiveX's: the player's, one with them, one against
            case 16: return o.kind == 0 && o.side == 0 && !o.player;
            case 17: return o.kind == 0 && o.side == 1;
            default: return false;
            }
        case 3: {
            const Object* q = object_of(self, t.v[10]);
            switch (row) {
            case 0: return compare(4, px(o.going_x), 0);
            case 1: return compare(4, px(o.going_y), 0);
            case 2: return compare(4, px(o.going_z), 0);
            case 3: return compare(4, px(o.z), 0);
            case 4: return q && compare(4, px(o.z - q->z), 0);
            case 5: return compare(4, px(o.rise), 0);
            case 6: return q && compare(4, std::hypot(px(o.x - q->x), px(o.y - q->y)), 0);
            case 7: return q && compare(4, std::hypot(px(o.x - q->x), px(o.y - q->y)) + std::abs(px(o.z - q->z)), 0);
            case 8: return q && compare(4, std::abs(towards(o.angle, angle_to(q->x - o.x, q->y - o.y))) / kOne, 0);
            case 9: return q && compare(4, std::abs(towards(o.vector_angle, angle_to(q->x - o.x, q->y - o.y))) / kOne, 0);
            case 10: return compare(4, o.zoom_x * o.base_x / 100, 0);
            case 11: case 12:
                if (format_ == BaldrFormat::DiveX) return compare(4, (row == 11 ? o.zoom_x : o.zoom_y) * 100 / 256, 0);
                if (row == 12) return false;
                [[fallthrough]];
            case 13: return compare(4, px(static_cast<int>(std::hypot(o.going_x, o.going_y))), 0);
            default: return false;
            }
        }
        case 4: { // the keys of the mech (0x57e300)
            const Object* m = o.kind == 0 ? &o : by_serial(o.owner);
            if (!m) return false;
            const unsigned fire = 1u << std::clamp(m->weapon_button, 0, 2);
            switch (row) {
            case 0: return (m->pressed & fire) != 0;
            case 1: return (m->held & fire) != 0;
            case 2: case 3: return (m->held & fire) == 0;
            case 4: case 5: return m->key_way >= 0;
            case 6: case 7: return m->key_way < 0;
            case 8: return (m->pressed & 8) != 0;
            case 9: return (m->held & 8) != 0;
            case 10: case 11: return (m->held & 8) == 0;
            default: return false;
            }
        }
        case 5: {
            const Object* m = o.kind == 0 ? &o : by_serial(o.owner);
            if (row == 0) return compare(4, o.hp, o.hp_max);
            if (!m) return false;
            if (row == 1) return compare(4, m->heat, m->heat_max);
            if (row == 2) return compare(4, m->heat_max * (m->hot == 2 ? 3 : 1) - m->heat, m->heat_max);
            if (row == 3) return compare(4, (m->heat - m->spent) / 100, (m->heat + 99) / 100);
            if (row == 5) return &o != m && m->hot == 3; // Dive2 0x59598f
            return false;
        }
        case 6: {
            if (row == 0 || row == 1) {
                Value* v = nullptr;
                const WazEvent* e = event_of(const_cast<Object&>(o), kWazHitMelee + row, v);
                return !e || compare(4, o.hits_left[row] < 0 ? 9999 : o.hits_left[row], e->values[5]);
            }
            if (row == 5) return o.struck;
            if (row == 6) return o.guarded;
            return row == 2 ? o.last_hit >= 0 : row == 3 || row == 4 ? o.last_hit >= 0 && o.weapon >= 0 : false;
        }
        case 7: {
            unsigned walls = 0;
            for (int i = 0; i < 4; ++i)
                if (t.v[6] >> i & 1) walls |= 2u << i;
            switch (row) {
            case 0: case 8: return o.touched != 0;
            case 1: case 9: return (o.touched & 1) != 0;
            case 5: case 13: return (o.touched & 32) != 0;
            case 6: case 7: case 14: case 15: return (o.touched & walls) != 0;
            case 16: return o.grounded;
            case 17: return o.grounded && o.z <= 0;
            case 18: return o.grounded && o.z > 0;
            default: return false;
            }
        }
        case 8: { // what it, or what threw it, does has changed (0x57e790)
            if (row <= 4) {
                const int now[3] = {o.attacks, o.attack_no, o.block};
                for (int i = 0; i < (row >= 4 ? 3 : row + 1); ++i)
                    if (now[std::min(i, 2)] != o.before[std::min(i, 2)]) return true;
                return false;
            }
            const Object* q = by_serial(o.parent);
            if (!q) return true;
            const int now[3] = {q->attacks, q->attack_no, q->block};
            const int n = row == 5 ? 1 : row == 6 ? 2 : 3;
            for (int i = 0; i < n; ++i)
                if (now[i] != o.parent_before[i]) return true;
            return false;
        }
        default: return false;
        }
    };
    const bool yes = ask();
    return t.v[12] ? !yes : yes;
}

void BaldrBattle::run_changes(Object& o) { // slot 66: 0x55c3c0, 0x57d0b0, 0x57cb60
    if (!o.running || o.tick != 0) return;
    const int frame = o.slots[kWazChange].frame;
    const WazEvent* found = nullptr; // the first of this frame's whose conditions hold
    for (const WazEvent& e : o.running->slots[kWazChange].events) {
        if (frame < e.start || frame > e.end || e.type != 31 || e.terms.empty()) continue;
        const size_t n = e.terms.size() - 1;
        const bool any = !e.values.empty() && e.values[0] == 1;
        bool go = !any;
        for (size_t i = 0; i < n; ++i) {
            const bool yes = holds(o, e.terms[i]);
            if (any && yes) go = true;
            if (!any && !yes) go = false;
        }
        if (!go) continue;
        found = &e;
        break;
    }
    if (!found) return;
    const WazTerm& t = found->terms.back();
    o.pending_b = o.pending_c = 0;
    switch (t.kind()) {
    case 0:
        o.pending = 1;
        o.pending_a = t.v[2] == 0 ? next_block(o) : t.v[2] == 1 ? t.v[6] : -1;
        break;
    case 1: o.pending = 2, o.pending_a = t.v[6], o.pending_b = t.v[7]; break;
    case 2: o.pending = 3, o.pending_a = t.v[6], o.pending_b = t.v[7]; break;
    case 3: o.pending = 4, o.pending_a = t.v[6]; break;
    case 4: o.pending = 5; break;
    default: break;
    }
}

// What the slots say this step (0x52a7f0, 0x526d80, 0x52ae90).
void BaldrBattle::run_block(Object& o) {
    auto whole = [&](int slot, int& field) {
        if (auto v = number(o, slot, field)) field = static_cast<int>(*v);
    };
    auto fixed = [&](int slot, int& field) {
        if (auto v = number(o, slot, field / static_cast<double>(kOne))) field = static_cast<int>(*v * kOne);
    };
    if (auto v = number(o, kWazZoom, o.zoom_x)) o.zoom_x = o.zoom_y = static_cast<int>(*v);
    whole(kWazZoomX, o.zoom_x);
    whole(kWazZoomY, o.zoom_y);
    whole(kWazZoomYSlow, o.zoom_y_slow);
    if (auto v = number(o, kWazZoomBase, o.base_x)) o.base_x = o.base_y = static_cast<int>(*v);

    Value* v = nullptr;
    if (const WazEvent* e = event_of(o, kWazAttribute, v)) {
        const auto& n = e->values; // the blit, {how, alpha, r, g, b} from and to
        if (v->now[3] != 0) {
            const int now[4] = {o.value, static_cast<int>(o.color >> 16 & 255), static_cast<int>(o.color >> 8 & 255),
                                static_cast<int>(o.color & 255)};
            for (int i = 0; i < 4; ++i) {
                v->from[i] = n[2 + i] + (n[1] == 1 ? now[i] : 0);
                v->to[i] = n[7 + i] + (n[6] == 1 ? now[i] : 0);
            }
            v->now[3] = 0;
        }
        const int length = (e->end - e->start + 1) * o.ticks - 1;
        const int at = (o.slots[kWazAttribute].frame - e->start) * o.ticks + (o.tick > 0 ? o.ticks - o.tick : 0);
        int now[4];
        for (int i = 0; i < 4; ++i)
            now[i] = static_cast<int>(at < length && e->end > e->start ? v->from[i] + (v->to[i] - v->from[i]) * at / length : v->to[i]);
        o.blit = n[0] > 0 && n[0] < 31 ? 1 << (n[0] - 1) : 0;
        o.value = now[0];
        o.color = static_cast<uint32_t>((now[1] & 255) << 16 | (now[2] & 255) << 8 | (now[3] & 255));
    }
    if (const WazEvent* e = event_of(o, kWazDirection, v))
        if (!e->terms.empty())
            if (auto a = angle_of(o, e->terms[0])) o.want = *a;
    if (auto a = number(o, kWazDirectionAdd, o.want_add / static_cast<double>(kOne)))
        o.want_add = *a == -1 ? (random(2) ? 90 : -90) * kOne : static_cast<int>(*a * kOne);
    if (auto t = number(o, kWazTurn, o.turn / static_cast<double>(kOne))) o.turn = o.turn_kept = static_cast<int>(*t * kOne);
    else o.turn = o.turn_kept;
    if (o.ticks > 1 && o.turn >= 0) o.turn /= o.ticks;
    if (const WazEvent* e = event_of(o, kWazSprite, v)) {
        o.sprite_group = e->values[0];
        if (e->values[1] >= 0) o.anim = e->values[1];
        if (e->values[2] >= 0) o.anim_step = e->values[2];
        o.sprite = o.sprite_group >= 0 ? sprite_of(o.sprite_group) : o.mech ? sprite_of(o.mech->sprite()) : nullptr;
    }

    if (const WazEvent* e = event_of(o, kWazVectorDirection, v))
        if (!e->terms.empty())
            if (auto a = angle_of(o, e->terms[0])) o.vector_want = *a;
    fixed(kWazVectorAdd, o.vector_add);
    if (auto t = number(o, kWazVectorTurn, o.vector_turn / static_cast<double>(kOne)))
        o.vector_turn = o.vector_turn_kept = static_cast<int>(*t * kOne);
    else o.vector_turn = o.vector_turn_kept;
    if (o.ticks > 1 && o.vector_turn >= 0) o.vector_turn /= o.ticks;
    whole(kWazCounter, o.counter);
    if (o.kind != 0 || o.weapon >= 0) o.invincible = event_of(o, kWazInvincible, v) != nullptr;
    if (const WazEvent* e = event_of(o, kWazTouch, v))
        for (int i = 0; i < 14; ++i) o.stops[i] = e->values[i];
    if (auto s = number(o, kWazSpeed, o.vector_speed / static_cast<double>(kOne))) {
        o.vector_speed = static_cast<int>(*s * kOne);
        const Object* m = o.kind == 0 ? &o : by_serial(o.owner);
        if (m && o.kind <= 1) o.vector_speed = static_cast<int>(static_cast<int64_t>(o.vector_speed) * m->now(o.kind == 0 ? kAttackMoves : kShotsMove) / 100);
    }
    if (const WazEvent* e = event_of(o, kWazHitDirection, v)) o.hit_way = e->values[1];
    if (auto r = number(o, kWazRise, o.rise / static_cast<double>(kOne))) o.rise = static_cast<int>(*r * kOne);
    if (auto g = number(o, kWazGravityAdd, o.gravity / kOne)) o.gravity = static_cast<int>(*g) * kOne;
    run_height(o);
    whole(kWazFloor, o.floor);
    whole(kWazInertia, o.inertia);
    for (int i = 0; i < 9; ++i) whole(kWazMoveRate + i, o.rates[i]);
    whole(kWazShadow, o.shadow);
    whole(kWazDepth, o.depth);
}

// Slot 67 of Dive2 and DiveX (Dive2 0x545612): it comes to the height of its target, or of what threw it.
void BaldrBattle::run_height(Object& o) {
    Value* v = nullptr;
    const WazEvent* e = event_of(o, kWazHeight, v);
    if (!e || e->type != 32) return;
    const Object* to = by_serial(e->values[0] == 1 ? o.parent : o.target);
    if (!to) return;
    const auto part = [&](size_t k, int none) { return k < e->parts.size() && e->parts[k] ? e->parts[k]->values[1] : none; };
    const auto middle = [&](const Object& p) {
        const auto body = p.kind == 0 ? body_of(p) : std::nullopt;
        return body ? (body->low + body->high) / 2 : px(p.z);
    };
    const int up = middle(*to) + part(2, 0) - middle(o);
    const int far = static_cast<int>(std::hypot(px(to->x - o.x), px(to->y - o.y)));
    int rise = up * kOne;
    if (far > 0 && o.vector_speed != 0) rise = static_cast<int>(static_cast<int64_t>(o.vector_speed) * up / far);
    if (e->parts.size() > 1 && e->parts[1]) {
        const int most = part(1, 0) * kOne / 100;
        rise = std::clamp(rise, o.rise - most, o.rise + most);
    }
    const int limit = std::abs(up) * kOne;
    o.rise = std::clamp(rise, -limit, limit);
}

// 0x526130, 0x5262e0: it turns, and what moves it turns; 0x519730: and it goes there.
void BaldrBattle::move(Object& o) {
    auto turned = [](int now, int want, int speed) {
        const int d = towards(now, want);
        const int step = speed < 0 ? kTurn : speed / 10;
        return step >= std::abs(d) ? around(want) : around(now + (d > 0 ? step : -step));
    };
    o.angle = turned(o.angle, o.want + o.want_add, o.turn);
    o.vector_angle = turned(o.vector_angle, o.vector_want + o.vector_add, o.vector_turn);
    o.attack.angle = o.vector_angle;
    o.attack.speed = o.vector_speed;
    auto part = [](const Vector& v, int rate) { return std::pair<double, double>{v.x() * rate / 100, v.y() * rate / 100}; };
    double dx = 0, dy = 0;
    if (o.hovers > 0 && o.weapon < 0 && !helpless(o)) { // Dive2 0x557d8f
        const int high = o.hovers * o.base_x / 100, z = px(o.z);
        if (z < high) o.rise = kOne, o.rates[3] = -100;
        else if (z > high + 10) o.rates[3] = 100;
        else o.rise = 0;
    }
    const std::pair<const Vector*, int> all[] = {
        {&o.attack, o.rates[1]}, {&o.move, o.rates[0]}, {&o.search, o.rates[6]}, {&o.knock, o.rates[2]}, {&o.push, o.rates[8]}};
    for (const auto& [v, rate] : all) {
        const auto [x, y] = part(*v, rate);
        dx += x, dy += y;
    }
    o.push.speed = 0;
    const double dz = o.rise * o.rates[4] / 100.0;
    o.going_x = static_cast<int>(dx), o.going_y = static_cast<int>(dy), o.going_z = static_cast<int>(dz);
    const int from_x = o.x, from_y = o.y;
    const int n = std::max(1, o.ticks);
    const int floor = o.floor * kOne;
    o.x += static_cast<int>(dx / n);
    o.y += static_cast<int>(dy / n);
    o.z = std::max(floor, o.z + static_cast<int>(dz / n));
    walls(o, from_x, from_y);
    place_by_event(o);
    o.grounded = o.z <= std::max(floor, 0) && o.rise <= 0;
    if (o.z > floor) { // 0x519220
        int pull = o.gravity / 200;
        if (o.rates[3] != 100) pull = (o.rates[3] > 0 ? o.rates[3] : 0) * pull / 100;
        o.rise -= pull / n;
    } else if (o.rise < 0) {
        o.rise = 0;
    }
    for (Vector* v : {&o.search, &o.knock}) { // 0x51a060
        const int less = v->slow / n;
        if (v->speed > 0) v->speed = std::max(0, v->speed - less);
        else if (v->speed < 0) v->speed = std::min(0, v->speed + less);
    }
}

void BaldrBattle::pick_frame(Object& o) { // 0x527db0, 0x6d5530
    static constexpr int kDirections[8] = {1, 2, 4, 8, 16, 24, 40, 1};
    o.frame = -1;
    o.flip_x = o.flip_y = false;
    if (!o.sprite) return;
    const SpmFile* spm = files_.sprite(*o.sprite);
    if (!spm || o.anim < 0 || o.anim >= static_cast<int>(spm->animations.size())) return;
    const SpmAnimation& a = spm->animations[o.anim];
    if (o.anim_step < 0 || o.anim_step >= static_cast<int>(a.steps.size())) return;
    const int first = a.steps[o.anim_step].frame;
    if (a.directions < 0 || a.directions >= 7) {
        o.frame = first;
        return;
    }
    const int n = kDirections[a.directions];
    const int each = (3600 / n + 5) / 10;
    int deg = ((o.angle + kOne / 2) / kOne) % 360;
    if (each < 180) deg = (deg + each / 2) % 360;
    int i = deg / each;
    if (a.mirror == 1) {
        const int half = n / 2;
        if (a.directions == 1) {
            o.flip_x = i != 0;
            i = 0;
        } else if (i > half) {
            i = n - i, o.flip_x = true;
        }
    } else if (a.mirror == 2) {
        const int quarter = std::max(1, n / 4);
        const int at = i > 0 ? (i - 1) / quarter : 0;
        if (at == 1) i = 2 * quarter - i, o.flip_y = true;
        else if (at == 2) i -= 2 * quarter, o.flip_x = o.flip_y = true;
        else if (at == 3) i = (n - i) % n, o.flip_x = true;
    }
    if (first + i < static_cast<int>(spm->frames.size())) o.frame = first + i;
}

void BaldrBattle::step_speed() { // 0x513cc0
    if (slow_at_ < slow_time_) ++slow_at_;
    const double slow = slow_from_ + (slow_to_ - slow_from_) * slow_at_ / std::max(1, slow_time_);
    const int ticks = static_cast<int>(slow) / 100 + 1;
    if (ramp_at_ < ramp_) frame_ticks_ = std::max(1, ticks * ramp_at_++ / ramp_);
    else ramp_ = ramp_at_ = 0, frame_ticks_ = ticks;
}

void BaldrBattle::step_object(Object& o) {
    if (o.stop > 0) { // it stands still under a blow
        --o.stop;
        return;
    }
    if (o.kind == 0) {
        hurt_motion(o);
        if (o.tick == 0) {
            if (o.stun > 0) --o.stun;
            if (o.flash > 0) --o.flash;
            if (o.rates[3] < 100) ++o.rates[3];
            else if (o.rates[3] > 100) --o.rates[3];
            if (o.guard_wait > 0 && !helpless(o)) --o.guard_wait; // Dive2 0x55287c
            else if (o.guard < o.guard_max && !helpless(o)) ++o.guard;
        }
        if (!helpless(o)) o.weaker.clear();
        if (fighting_) {
            control(o);
        } else {
            if (counts_ && o.tick == 0) step_combo(o);
            if (o.dying_in > 0 && --o.dying_in == 0) explode(o);
            run_queue(o);
        }
    }
    o.before[0] = o.attacks, o.before[1] = o.attack_no, o.before[2] = o.block;
    if (o.next_motion >= 0) {
        set_motion(o, o.next_motion);
        o.next_motion = -1;
    }
    if (o.pending != 0) {
        if (!change(o)) o.gone = true;
    } else {
        next_frame(o);
    }
    if (o.gone) return;
    for (int blocks = 0; blocks < 16; ++blocks) { // a block that begins now is on its first frame at once (0x52bc10, 0x52c690)
        run_block(o);
        if (fighting_ || counts_ || o.kind == kThing) run_costs(o);
        if (blocks == 0) step_motion(o);
        move(o);
        pick_frame(o);
        run_throws(o);
        run_hits(o);
        run_sounds(o);
        run_changes(o);
        if (o.tick == 0) o.struck = o.guarded = false;
        if (o.pending == 0) break;
        if (!change(o)) {
            o.gone = true;
            return;
        }
    }
    if (o.kind == kThing && o.tick == 0 && o.flash > 0) --o.flash;
    if (o.kind != 0 && o.kind != kThing && o.age > 60 * 60) o.gone = true;
    step_look(o);
    pick_frame(o);
}

} // namespace nexas
