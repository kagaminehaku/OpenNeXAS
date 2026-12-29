// The attacks of BALDR FORCE's fights: their blocks and steps (.waz), and what they shoot (Tama.dat).
#include "fight.h"

#include <algorithm>
#include <cstdlib>

namespace nexas::force {

namespace {

constexpr int Go = -99; // nothing ends it

int64_t far2(int x, int y, int x2, int y2) {
    const int64_t dx = x - x2, dy = y - y2;
    return dx * dx + dy * dy;
}

// 0x4a7dc0: towards a bound, by a step; `sum` keeps it × 256 where it is given so.
void towards(bool shifted, int& out, int& sum, int to, int step) {
    sum += step;
    out = shifted ? sum >> 8 : sum;
    if (step > 0 ? out > to : out < to) out = to;
}

// How a step's picture is drawn (0x443608).
constexpr int Blits[] = {0, 1, 2, 4, 8, 0x400, 0x800, 0x10, 0x1000, 0x2000, 0x20, 0x40, 0x80, 0x100, 0x200};

} // namespace

// ---- Whom it goes at ----

bool Fight::find(Thing& t, const Row& how, Target& out, bool, const Thing*) {
    Thing* now = &t;
    const auto follow = [&](Thing* first, int more, auto next) -> Thing* {
        Thing* p = first;
        for (int n = 0; p && p->alive && n < more; ++n) {
            Thing* q = next(p);
            if (!q) break;
            p = q;
        }
        return p;
    };
    for (int i = 0; i < 2; ++i) {
        const int more = how.s32(4 + i * 4);
        switch (how.u8(1 + i)) {
        case 0: if (!i) now = out.who; break;
        case 1: now = &t; break;
        case 2: now = follow(now->owner, more, [](Thing* p) { return p->owner; }); break;
        case 3: now = follow(now->targets[0].who, more, [](Thing* p) { return p->targets[0].who; }); break;
        case 4: now = follow(now->targets[1].who, more, [](Thing* p) { return p->targets[1].who; }); break;
        case 5: now = follow(now->targets[2].who, more, [](Thing* p) { return p->targets[2].who; }); break;
        case 6: now = follow(now->previous, more, [](Thing* p) { return p->previous; }); break;
        case 7: now = follow(now->next, more, [](Thing* p) { return p->next; }); break;
        case 8: now = follow(now->first, more, [](Thing* p) { return p->first; }); break;
        case 9:
            if (now->last) now = follow(now->last, more, [](Thing* p) { return p->last; });
            if (now == &t) now = good(now->previous) ? now->previous : machine(now->index);
            break;
        case 10: now = machine(now->index); break;
        case 11: // where it was, from here
            out.x = out.dx + now->x, out.y = out.dy + now->y, out.z = out.dz + now->z;
            return true;
        case 13: now = follow(now->touched, more, [](Thing* p) { return p->touched; }); break;
        case 14: out.x = now->targets[3].x, out.y = now->targets[3].y, out.z = now->targets[3].z; return true;
        case 15: return false;
        default: break;
        }
        if (!now) break;
        if (!now->alive) break;
    }
    if (!good(now)) {
        out.who = nullptr;
        return true;
    }
    out.who = now;
    out.x = now->x, out.y = now->y, out.z = now->z;
    out.dx = now->x - t.x, out.dy = now->y - t.y, out.dz = now->z - t.z;
    return true;
}

void Fight::pick_box(const Row& how, Target& target) {
    const int mask = how.u8(2) | how.u8(3) << 8;
    target.box = -1;
    if (!mask) return;
    if (how.u8(0) == 1) {
        target.box = how.s8(2) - 1;
        return;
    }
    if (how.u8(0) != 2) return;
    int& at = target.next_box;
    const auto has = [&](int n) { return n >= 0 && n < 16 && mask >> n & 1; };
    int way = 1;
    if (how.u8(1) == 2) { // any of them
        do at = random(16);
        while (!has(at));
    } else if (how.u8(1) == 1) { // there and back
        for (int i = 0; !has(at) && i < 64; ++i) {
            at += target.way;
            if (at <= 0 || at >= 15) target.way = -target.way;
            at = std::clamp(at, 0, 15);
        }
        way = target.way;
    } else {
        for (int i = 0; !has(at) && i < 64; ++i) at = at >= 15 ? 0 : at + 1;
    }
    target.box = at;
    at += way;
}

bool Fight::to_box(Target& target, const Row& how, int box) {
    if (!good(target.who)) return false;
    if (how.u8(0) & 2) return true;
    if (box < 0) {
        pick_box(how.at(0xc), target);
        box = target.box;
    }
    SpriteFile::Box b;
    if (box < 0 || !target.who->sprite.box(box, b)) {
        target.box_x = target.box_y = target.box_z = 0;
        return true;
    }
    const int x = ((b.right - b.left) >> 1) + b.left, z = b.bottom - b.top; // a box is as high as it is above its foot
    target.box_x = x;
    target.box_y = b.bottom;
    target.box_z = z;
    target.x += x, target.y += b.bottom, target.z += z;
    target.dx += x, target.dy += b.bottom, target.dz += z;
    return true;
}

void Fight::place_at_target(Thing& t, const Row& block) {
    const Target& at = t.targets[0];
    t.x = at.x;
    t.y = at.y;
    t.fx = static_cast<int64_t>(t.x) * 65536;
    t.fy = static_cast<int64_t>(t.y) * 65536;
    if (!(block.u8(0x158) & 1)) {
        t.z = at.z;
        t.fz = static_cast<int64_t>(t.z) * 65536;
    }
    t.sprite.x = t.x, t.sprite.y = t.y, t.sprite.z = t.z;
}

// ---- Its way ----

void Fight::set_heading(Thing& t, int vector) {
    const Row how = t.now()->row.at(0x38);
    auto& turn = t.vectors[vector].turn;
    turn.on = how.u8(1) & 1 ? 2 : 1;
    if (given(how.s16(2))) turn.from = turn.now = between(how.s16(2), how.s16(4)) * 256;
    switch (how.u8(0)) {
    case 1: turn.to = t.heading * 256; break;
    case 2: turn.to = angle(t.x, t.y, t.targets[1].x, t.targets[1].y) * 256; break;
    case 5: turn.to = turn.now; break;
    default: break;
    }
    if (given(how.s16(6)))
        turn.offset = (how.u8(1) & 16 ? (random(2) ? how.s16(8) : how.s16(6)) : between(how.s16(6), how.s16(8))) * 256;
    if (how.s32(0xc) != -NoTurn) {
        const int by = between(how.s32(0xc), how.s32(0x10));
        turn.step = turn.from >= turn.goal() ? -by : by;
    }
}

void Fight::set_facing(Thing& t, int vector) {
    const Row how = t.now()->row.at(0x50);
    if (t.follow == 1) {
        if (given(how.s16(2))) t.shot.wide = between(how.s16(2), how.s16(4));
        return;
    }
    if (t.follow == 2) {
        auto& s = t.shot;
        if (given(how.s16(2))) s.wide = between(how.s16(2), how.s16(4));
        if (given(how.s16(6))) s.low = how.s16(6);
        if (given(how.s16(8))) s.high = how.s16(8);
        if (how.s32(0xc) != -NoTurn) {
            s.step_from = how.s32(0xc);
            s.step_to = how.s32(0x10);
            s.step = how.u8(1) & 1 ? (random(2) ? s.step_to : s.step_from) : between(s.step_from, s.step_to);
        }
        s.turn = 0;
        s.way = 1;
        return;
    }
    if (t.follow) return;
    auto& look = t.vectors[vector].look;
    look.on = how.u8(1) & 1 ? 2 : 1;
    if (given(how.s16(2))) look.from = look.now = between(how.s16(2), how.s16(4)) * 256;
    if (how.u8(0) == 0) look.to = t.facing * 256;
    else if (how.u8(0) == 1) look.to = angle(t.x, t.y, t.targets[1].x, t.targets[1].y) * 256;
    if (given(how.s16(6))) look.offset = between(how.s16(6), how.s16(8)) * 256;
    if (how.s32(0xc) != -NoTurn) look.step = between(how.s32(0xc), how.s32(0x10));
}

void Fight::set_speed(Thing& t, int vector) {
    const Row how = t.now()->row.at(0x26);
    auto& speed = t.vectors[vector].speed;
    speed.on = 1;
    if (given(how.s16(0))) speed.from = speed.now = between(how.s16(0), how.s16(2)) * 256;
    if (given(how.s16(4))) {
        speed.offset = 0;
        speed.to = between(how.s16(4), how.s16(6)) * 256;
    }
    if (given(how.s16(8))) {
        const int by = between(how.s16(8), how.s16(0xa));
        speed.step = speed.now >= speed.to ? -by : by;
    }
}

void Fight::set_height(Thing& t, int vector) {
    const Row how = t.now()->row.at(0x68);
    auto& rise = t.vectors[vector].rise;
    if (!(how.u8(0) & 4)) t.lift = between(how.s8(1), how.s8(2)) * 256;
    rise.on = 1;
    if (given(how.s16(4))) {
        rise.from = rise.now = between(how.s16(4), how.s16(6));
        rise.to = between(how.s16(8), how.s16(0xa));
        rise.offset = 0;
        const int by = between(how.s16(0xc), how.s16(0xe));
        rise.step = rise.from >= rise.to ? -by : by;
    }
    if (given(how.s16(0x10))) {
        t.floor = between(how.s16(0x10), how.s16(0x12));
        if (!(how.u8(0) & 2)) t.floor += t.z;
    }
}

void Fight::home(Thing& t) {
    const auto* b = t.now();
    if (!b || !(b->row.u8(0x39) & 2)) return;
    auto& turn = t.vectors[3].turn;
    switch (b->row.u8(0x38)) {
    case 1: turn.to = t.heading * 256; break;
    case 2: turn.to = angle(t.x, t.y, t.targets[1].x, t.targets[1].y) * 256; break;
    case 6: turn.to = angle(t.x, t.y, t.targets[2].x, t.targets[2].y) * 256; break;
    case 3:
    case 4: { // round the walls
        if (sees(t)) {
            turn.to = angle(t.x, t.y, t.targets[1].x, t.targets[1].y) * 256;
            break;
        }
        const int ahead = t.look_ahead;
        if (clear_way(t, 3, ahead) < 0) {
            if (t.look_ahead < 300) t.look_ahead += 20;
            break;
        }
        const auto open = [&](int way) {
            return clear_line(t.x, t.y, t.x + static_cast<int>(static_cast<int64_t>(cosine(way)) * ahead >> 16),
                              t.y + static_cast<int>(static_cast<int64_t>(sine(way)) * ahead >> 16), 0);
        };
        for (int by = 15; by <= 180; by += 15) {
            const int one = around(t.heading - by), other = around(t.heading + by);
            if (open(one)) turn.to = one * 256;
            else if (open(other)) turn.to = other * 256;
            else continue;
            break;
        }
        t.look_ahead = std::max(0, t.look_ahead - 100);
        if (!t.look_ahead) turn.now = turn.to;
        break;
    }
    default: break;
    }
}

void Fight::home_slower(Thing& t) {
    const auto* b = t.now();
    if (!b || !(b->row.u8(0x39) & 8)) return;
    auto& v = t.vectors[3];
    int d = (v.turn.now - v.turn.goal()) >> 8;
    if (d > 180) d -= 360;
    else if (d < -180) d += 360;
    const int by = std::abs(v.speed.step);
    if (std::abs(d) > 45) {
        v.speed.offset -= by;
        if (v.speed.offset + v.speed.to < 0) v.speed.offset = -v.speed.to;
    } else if (v.speed.offset) {
        v.speed.offset = std::min(0, v.speed.offset + by);
    }
    v.speed.step = v.speed.now >= v.speed.goal() ? -by : by;
}

void Fight::face_target(Thing& t) {
    const auto* b = t.now();
    if (!b || !(b->row.u8(0x51) & 2)) return;
    auto& look = t.vectors[3].look;
    if (b->row.u8(0x50) == 0) look.to = t.facing * 256;
    else if (b->row.u8(0x50) == 1) look.to = angle(t.x, t.y, t.targets[1].x, t.targets[1].y) * 256;
}

void Fight::swing(Thing& t) {
    auto& s = t.shot;
    auto& turn = t.vectors[3].turn;
    const auto* b = t.now();
    if (b && b->row.u8(0x51) & 4) s.step = between(s.step_from, s.step_to);
    if (t.previous && t.previous->follow == 2) {
        s.way = t.previous->shot.way;
        s.turn = s.step * s.way + t.previous->shot.turn;
        turn.to = t.previous->vectors[3].turn.to;
    } else {
        s.turn += s.step * s.way;
    }
    if (std::abs(s.high - s.low) >= 360) {
        s.turn = around(s.turn);
    } else if (s.way > 0 ? s.turn >= s.high : s.turn <= s.low) {
        s.turn = s.way > 0 ? s.high : s.low;
        s.way = -s.way;
    }
    turn.offset = s.turn * 256;
}

void Fight::set_size(Thing& t) {
    const Row how = t.now_step()->at(0x20);
    if (given(how.s16(2))) t.size = between(how.s16(2), how.s16(4));
    if (given(how.s16(6))) t.size_to = between(how.s16(6), how.s16(8));
    if (given(how.s16(0xa))) {
        const int by = between(how.s16(0xa), how.s16(0xc));
        t.size_step = t.size >= t.size_to ? -by : by;
    }
}

void Fight::step_size(Thing& t) {
    t.size += t.size_step;
    if (t.size_step > 0 ? t.size > t.size_to : t.size < t.size_to) t.size = t.size_to;
    t.sprite.width = t.sprite.height = t.size;
}

// ---- Its blocks ----

bool Fight::start_attack(Thing& m, int number) {
    if (!m.attacks || number < 0 || number >= static_cast<int>(m.attacks->attacks.size())) return false;
    if (m.attack) stop_attack(m);
    auto& c = m.machine;
    m.attack = &m.attacks->attacks[number];
    m.attack_number = number;
    const Row a = m.attack->row;
    m.attack_kind = a.s8(0x28);
    m.block_left = a.s16(0x2e);
    m.hits_taken = 0;
    m.follow = 0;
    m.block = -1;
    m.order = 0;
    m.shown_over = false;
    m.hit_wait = m.stopped = 0;
    m.breaker = c.breaker;
    m.repeats.fill(0);
    m.sounds.fill(-1);
    m.landing = -1;
    m.start_heat = m.attack_kind == 1 ? 0 : c.heat >> 1;
    for (auto& t : m.targets) t.box = 0, t.next_box = 0, t.way = 1;
    m.targets[2] = m.targets[3] = m.targets[1];
    push(m, 3, 0, 0, 0);
    c.attacking = true;
    c.combo_end = 0;
    if (!c.combo) {
        c.combo_hits = c.combo_less = 0;
        c.combo_damage = 0;
        c.protected_for = 0;
        if (c.mind != Mind::Computer) {
            c.damage.fill(0);
            c.hits.fill(0);
        }
    }
    if (m.attack_kind == 1) c.crash = true;
    if (a.s16(0x2a)) {
        c.combo = true;
        heat(m, heat_of(m, number));
        ++c.combo_count;
        if (c.mind != Mind::Computer && m.attack_kind != 1) gauge(m, a.s16(0x2a));
    }
    if (c.mind == Mind::Player && good(m.targets[1].who)) follow(3, &m, m.targets[1].who, None);
    if (!enter_block(m, 0)) {
        end_thing(m);
        return false;
    }
    react(m);
    return true;
}

void Fight::stop_attack(Thing& m) {
    auto& c = m.machine;
    if (!c.attacking) return;
    if (const auto* b = m.now(); b && b->row.u8(0) & 32 && held_ > 0) --held_;
    m.alone = false;
    c.attacking = false;
    c.cancel = true;
    chain_ends(m);
    m.attack = nullptr;
    m.attack_number = -1;
    m.stopped = 0;
    m.floor = 0;
    m.block = -1;
    auto& mine = m.vectors[3];
    mine.on = false;
    auto& look = m.vectors[0].look;
    look.on = 2;
    look.now = mine.look.now;
    look.to = mine.look.to;
    look.offset = mine.look.offset;
    m.sprite.blit = m.sprite.value = m.sprite.value2 = 0;
    m.sprite.width = m.sprite.height = m.size = m.size_to = 256;
    m.sprite.clipped = false;
    m.under = 1;
    if (m.smoke) m.smoke->effect.over = true, m.smoke = nullptr;
    if (m.smoke2) m.smoke2->effect.over = true, m.smoke2 = nullptr;
    m.smoked = false;
    usual_or_air(m, m.usual, m.usual_again, m.usual_loops);
    if (good(m.targets[1].who) && c.mind == Mind::Player) follow(3, &m, m.targets[1].who, None);
    hush_sounds(m);
    // As it stands otherwise.
    static constexpr std::array<uint8_t, 7> Standing{2, 2, 0, 1, 2, 2, 2}, Going{1, 1, 0, 1, 2, 2, 2};
    m.meets = c.posture == Dash || c.posture == Brake || c.posture == Search ? Going : Standing;
}

void Fight::end_thing(Thing& t) {
    if (t.is_machine()) {
        stop_attack(t);
    } else {
        chain_ends(t);
        hush_sounds(t);
    }
}

void Fight::hush_sounds(Thing& t) {
    for (auto& s : t.sounds)
        if (s >= 0) hush(s), s = -1;
}

void Fight::attack_sound(Thing& t, const Row& step) {
    const int number = step.s16(0x16);
    if (!step.s8(0x18)) {
        sound(number);
        return;
    }
    for (auto& s : t.sounds)
        if (s < 0) {
            sound(number, true);
            s = number;
            return;
        }
}

int Fight::next_order(Thing& t) {
    const Row b = t.now()->row;
    if (b.u8(0xd) != NoBlock && b.u8(0xa2) - t.hits < b.s16(0x1a)) return b.u8(0xd);
    if (b.u8(0xe) != NoBlock && b.u8(0xa3) - t.shot_hits < b.s16(0x1c)) return b.u8(0xe);
    if (b.u8(0xc) != NoBlock) return b.u8(0xc);
    for (int i = 0; i < 4; ++i) { // its repeats
        const Row r = t.attack->row.at(0x5e + i * 3);
        if (r.u8(0) != t.order || !r.u8(2)) continue;
        if (++t.repeats[i] < r.u8(2)) return r.u8(1);
        t.repeats[i] = 0;
    }
    return (t.order + 1) & 255;
}

int Fight::step_times(Thing& t) {
    const Row s = *t.now_step();
    const int time = between(s.s16(0), s.s16(2));
    const auto* shows = t.sprite.file && t.sprite.animation >= 0 && t.sprite.animation < SpriteFile::Animations
                            ? &t.sprite.file->animations[t.sprite.animation] : nullptr;
    const int n = shows ? std::min<int>(static_cast<int>(shows->size()), static_cast<int>(t.times.size())) : 0;
    t.times.fill(0);
    const auto raw = [&] { for (int i = 0; i < n; ++i) t.times[i] = (*shows)[i].time; };
    switch (s.u8(9)) {
    case 0: {
        if (n <= 1 || s.s16(4) < 0) {
            t.times[0] = time;
            break;
        }
        int all = 0;
        for (int i = 0; i < n; ++i) all += (*shows)[i].time + 1;
        for (int i = 0; i < n; ++i) t.times[i] = ((*shows)[i].time + 1) * time / std::max(1, all);
        break;
    }
    case 1:
        raw();
        if (time != 100)
            for (int i = 0; i < n; ++i) t.times[i] = (t.times[i] + 1) * time / 100;
        break;
    case 2:
        raw();
        t.loops = time;
        t.sprite.loops = true;
        break;
    case 3:
        if (t.z <= 0) return next_order(t);
        raw();
        t.sprite.loops = true;
        break;
    case 4:
        raw();
        t.sprite.loops = true;
        break;
    default: break;
    }
    t.sprite.left = t.times[0];
    return Go;
}

int Fight::start_step(Thing& t, int step) {
    t.step = step;
    t.shown_over = false;
    const auto* b = t.now();
    if (!b) return Go;
    const Row* s = t.now_step();
    if (!s || s->s16(0) < 0) return next_order(t);
    if (const int shown = s->s16(4); shown >= 0) {
        int a = shown;
        if (t.is_machine() && (t.machine.way == 1 || t.z > 0) && s->s16(6) >= 0) a = s->s16(6);
        t.animation = a;
        t.sprite.play(a, false, true);
    } else {
        t.sprite.runs = true;
        t.sprite.loops = false;
    }
    if (const int r = step_times(t); r >= 0) return r;
    const int how = s->u8(0x12) | s->u8(0x13) << 8;
    t.sprite.blit = how < static_cast<int>(std::size(Blits)) ? Blits[how] : 0;
    t.sprite.value = s->s16(0x14);
    t.step_blit = t.sprite.blit;
    t.step_value = t.sprite.value;
    if (!s->u8(0xa)) t.sprite.turn = 0;
    const int flags = s->u8(8);
    t.under = flags & 1 ? 1 : flags & 16 ? 2 : 0;
    t.sprite.clipped = flags & 2;
    set_size(t);
    t.sprite.width = t.sprite.height = t.size;
    if (s->s16(0x16) >= 0) attack_sound(t, *s);
    if (const int off = s->s16(0x1a); off >= 0) {
        hush(off);
        for (auto& n : t.sounds)
            if (n == off) n = -1;
    }
    if (random(100) < s->s8(0x1e) && s->s8(0x1c) >= 0) voice(t, s->s8(0x1c), s->s8(0x1d));
    if (flags & 4) {
        const Row how3 = b->row.at(0x178);
        find(t, how3, t.targets[3]);
        to_box(t.targets[3], how3, -1);
    }
    if (flags & 8) shots_begin(t);
    return Go;
}

bool Fight::enter_block(Thing& t, int order) {
    for (int guard = 0; guard < 64; ++guard) {
        if (!t.attack) return false;
        if (const auto* was = t.now(); was && was->row.u8(0) & 32) held_ = std::max(0, held_ - 1);
        if (order == -1) order = t.order + 1;
        if (order < 0 || order >= 32) {
            const auto* was = t.now();
            order = was ? was->row.s8(0xb) : -1;
            if (order < 0 || order >= 32) return false;
        }
        t.order = order;
        t.asked = NoBlock;
        t.block = t.attack->row.s8(0x3e + order);
        const auto* b = t.now();
        if (!b) {
            t.block = -1;
            return false;
        }
        const Row row = b->row;
        for (int i = 0; i < 3; ++i) {
            find(t, row.at(0x158 + i * 16), t.targets[i]);
            to_box(t.targets[i], row.at(0x158 + i * 16), -1);
        }
        if (row.u8(0x159)) place_at_target(t, row);
        if (const int r = start_step(t, 0); r != Go) {
            order = r;
            continue;
        }
        if (row.u8(0xa) != NoBlock && t.z > 0) {
            order = row.u8(0xa);
            continue;
        }
        t.hits = row.u8(0xa2);
        t.shot_hits = row.u8(0xa3);
        t.look_ahead = 300;
        t.hit_wait = 0;
        if (t.is_machine()) {
            auto& c = t.machine;
            c.cancel = row.u8(0) & 64;
            if (row.u8(0) & 32) { // 0x443ff0: everything else stands still
                steady();
                voice(t, 3, -1);
                c.gauge = 0;
                t.alone = true;
                ++held_;
            } else {
                t.alone = false;
            }
            if (c.mind != Mind::Computer) {
                Thing* e = t.targets[1].who;
                if (const int see = row.s8(0x8e); see == 1 && good(e)) follow(3, &t, e, None);
                else if (see == 3) follow(2, &t, nullptr, None);
                else if (see == 4 && good(e)) follow(2, e, nullptr, None);
            }
        }
        if (row.u8(0x80)) zoom(row.s16(0x82), row.s16(0x86), row.s16(0x8a), 32);
        if (row.u8(0x144) == 1) shake(t.x, t.y - t.z, row.s8(0x145), row.s8(0x146));
        t.vectors[0].rise.on = 0;
        t.vectors[3].on = true;
        t.vectors[3].left = 0;
        set_speed(t, 3);
        set_height(t, 3);
        set_heading(t, 3);
        set_facing(t, 3);
        const auto stop = [](Thing*& e) {
            if (e) e->effect.over = true;
            e = nullptr;
        };
        if (row.u8(0) & 2) {
            if (t.now_step()->s16(4) == 36) {
                if (!t.smoked) t.smoked = true, t.smoke2 = effect(&t, 33, t.x, t.y, t.z);
            } else if (!t.smoke) {
                t.smoke = effect(&t, 3, t.x, t.y, t.z);
                t.smoke2 = effect(&t, 4, t.x, t.y, t.z);
            }
        } else {
            stop(t.smoke);
            stop(t.smoke2);
            t.smoked = false;
        }
        return true;
    }
    return false;
}

int Fight::step_done(Thing& t) {
    const Row* s = t.now_step();
    if (!s) return Go;
    switch (s->u8(9)) {
    case 0:
    case 1: return t.shown_over ? t.step + 1 : Go;
    case 2:
        if (--t.loops < 0) return t.step + 1;
        t.sprite.loops = true;
        return Go;
    case 3:
        if (t.z <= 0) return t.step + 1;
        t.sprite.loops = true;
        return Go;
    case 4:
        if (t.shots_left <= 0) return t.step + 1;
        t.sprite.loops = true;
        return Go;
    default: return Go;
    }
}

int Fight::leave_block(Thing& t) {
    const Row b = t.now()->row;
    if (t.block_left > 0 && --t.block_left == 0) return b.u8(0x19);
    if (b.u8(0xf) != NoBlock && t.last_z > 0 && t.z <= 0) return b.u8(0xf);
    if (b.u8(0x11) != NoBlock && b.u8(0xa2) - t.hits >= b.s16(0x1e)) return b.u8(0x11);
    if (b.u8(0x12) != NoBlock && b.u8(0xa3) - t.shot_hits >= b.s16(0x20)) return b.u8(0x12);
    const int64_t far = far2(t.x, t.y, t.targets[1].x, t.targets[1].y);
    if (b.u8(0x13) != NoBlock && far < static_cast<int64_t>(b.s16(0x22)) * b.s16(0x22)) return b.u8(0x13);
    if (b.u8(0x14) != NoBlock && far > static_cast<int64_t>(b.s16(0x24)) * b.s16(0x24)) return b.u8(0x14);
    const Thing* first = t.targets[0].who;
    if (b.u8(0x15) != NoBlock && (!good(first) || !first->attack)) return b.u8(0x15);
    if (b.u8(0x16) != NoBlock && good(first) && first->step != t.shot.from_step) return b.u8(0x16);
    if (b.u8(0x17) != NoBlock && good(first) && first->block != t.shot.from_block) return b.u8(0x17);
    if (b.u8(0x18) != NoBlock) {
        const Thing* m = machine(t.index);
        if (!m || m->attack_number != t.shot.from_attack) return b.u8(0x18);
    }
    if (t.asked != NoBlock) return t.asked;
    const int next = step_done(t);
    return next == Go ? Go : start_step(t, next);
}

// 0x444030: a step of its attack; true when it is over.
bool Fight::step_attack(Thing& t) {
    if (!t.now()) {
        end_thing(t);
        return true;
    }
    if (t.stopped > 0) {
        if (!--t.stopped) t.sprite.runs = true;
        t.moved = true;
        return false;
    }
    Row row = t.now()->row;
    for (int i = 0; i < 3; ++i) {
        find(t, row.at(0x158 + i * 16), t.targets[i]);
        to_box(t.targets[i], row.at(0x158 + i * 16), -1);
    }
    if (row.u8(0x159)) place_at_target(t, row);
    if (const Row* s = t.now_step(); t.is_machine() && s && s->s16(6) >= 0) { // another one in the air
        const int want = t.machine.way == 1 || t.z > 0 ? s->s16(6) : s->s16(4);
        if (want >= 0 && t.animation != want) {
            const int at = t.sprite.step, left = t.sprite.left;
            const bool loops = t.sprite.loops, runs = t.sprite.runs;
            t.animation = want;
            t.sprite.play(want, loops, true);
            t.sprite.runs = runs;
            const auto& shows = t.sprite.file->animations[want];
            if (at < static_cast<int>(shows.size())) {
                t.sprite.step = at;
                t.sprite.frame = shows[at].frame;
            }
            t.sprite.left = left;
        }
    }
    if (const int next = leave_block(t); next != Go && !enter_block(t, next)) {
        end_thing(t);
        return true;
    }
    home(t);
    if (t.follow == 2) swing(t);
    home_slower(t);
    if (!t.follow) face_target(t);
    step_size(t);
    row = t.now()->row;
    if (row.u8(0x144) == 2 && t.last_z > 0 && t.z <= 0) shake(t.x, t.y - t.z, row.s8(0x145), row.s8(0x146));
    if (!t.is_machine()) {
        SpriteFile::Box high;
        if (t.sprite.box(4, high)) {
            t.tall = std::abs(high.top);
            t.deep = std::abs(high.bottom);
        }
    }
    shots_step(t);
    after_image(t);
    return false;
}

void Fight::after_image(Thing& t) {
    const Row how = t.now()->row.at(0x148);
    const int kind = how.u8(0);
    if (kind != 1 && kind != 2) return;
    Thing* e = effect(&t, kind - 1, t.x, t.y - 32, t.z - 32);
    if (!e) return;
    e->sprite.value = how.s16(2);
    e->sprite.value2 = how.s16(4);
    const int by = std::abs(how.s16(0xa));
    e->effect.a = how.u8(6);
    e->effect.b = kind == 1 ? by : how.u8(7);
    e->effect.c = how.u8(8);
    e->effect.d = by;
}

// ---- What it shoots ----

void Fight::chain_ends(Thing& t) {
    if (!t.follow) return;
    for (Thing* p = t.next; good(p); p = p->next) p->asked = 99;
}

void Fight::beam_hit(Thing& t, bool goes_on) {
    if (!t.follow) return;
    if (good(t.owner)) {
        const Row b = t.now()->row;
        if (b.u8(0x96) & 16)
            for (Thing* p = t.owner->first; good(p); p = p->next) p->hit_wait = b.u8(0xa1);
        if (const auto* o = t.owner->now()) {
            if (goes_on) return;
            if (!(o->row.u8(0xf7) & 8)) t.owner->shots_left = 0;
            chain_ends(t);
            return;
        }
    }
    if (!goes_on) chain_ends(t);
}

void Fight::shots_begin(Thing& t) {
    const Row p = t.now()->row.at(0xf0);
    if (!p.u8(2)) t.shots_left = p.s16(0xe);
    else t.shots_left = p.u8(7) & 8 ? 0 : p.s16(0x10);
    t.shots_each = p.s16(0x10);
    t.shot_wait = 0;
    t.spread = p.s16(0x1c);
    t.spread_random = p.s16(0x24);
    t.spread_place = p.s16(0x2c);
    t.spread_height = p.s16(0x34);
    t.next_each = p.s16(0x10) * 256;
    t.next_wait = p.s16(0x16) * 256;
    t.next_spread = p.s16(0x1c) * 256;
    t.next_random = p.s16(0x24) * 256;
    t.next_place = p.s16(0x2c);
    t.next_height = p.s16(0x34);
    t.spread_low = p.s16(0x1c);
    t.spread_high = p.s16(0x1e);
    t.spread_step = p.s32(0x20);
}

void Fight::shots_change(Thing& t, bool born) {
    const Row p = t.now()->row.at(0xf0);
    const int flags = p.u8(7);
    if ((flags & 1) == born) {
        t.next_spread += t.spread_step;
        t.spread = t.next_spread >> 8;
        if (t.spread_step > 0 ? t.spread >= t.spread_high : t.spread <= t.spread_high) {
            t.spread = t.spread_high;
            t.next_spread = t.spread * 256;
            if (flags & 4) {
                std::swap(t.spread_low, t.spread_high);
                t.spread_step = -t.spread_step;
            }
        }
    }
    if ((flags >> 1 & 1) == born) towards(true, t.spread_random, t.next_random, p.s16(0x26), p.s32(0x28));
    if ((flags >> 5 & 1) == born) towards(false, t.spread_place, t.next_place, p.s16(0x2e), p.s32(0x30));
    if ((flags >> 6 & 1) == born) towards(false, t.spread_height, t.next_height, p.s16(0x36), p.s32(0x38));
}

void Fight::shots_step(Thing& t) {
    const Row b = t.now()->row, p = b.at(0xf0);
    const Row* s = t.now_step();
    if (p.s16(0) < 0 || !s || !(s->u8(8) & 0xf8)) return;
    const bool chained = p.u8(2) != 0;
    if (!chained && t.shots_left <= 0) return;
    if (--t.shot_wait > 0) return;
    towards(true, t.shot_wait, t.next_wait, p.s16(0x18), p.s16(0x1a));
    const bool may = !(p.u8(6) & 1) || sees(t);
    if (!chained) {
        if (may) {
            for (int i = 0; i < t.shots_each; ++i) shoot(t, i);
            if (!(p.u8(6) & 2) || random(2)) sound(p.s16(4));
        }
    } else if (may) {
        if (p.u8(7) & 8) {
            if (!t.shots_left) {
                for (int i = 0; i < p.s16(0xe); ++i) shoot(t, i);
            } else {
                Thing* e = t.last;
                for (int i = 0; i < t.shots_each && good(e); ++i) {
                    if (!e->follow) continue;
                    e->asked = 99;
                    e = e->previous;
                }
            }
        } else {
            int more = p.s16(0xe);
            for (Thing* e = t.first; good(e) && more > 0; e = e->next) --more;
            more = std::min({more, t.shots_each, t.shots_left});
            for (int i = 0; i < more; ++i) shoot(t, i);
        }
    }
    if (b.u8(0x144) == 3) shake(t.x, t.y - t.z, b.s8(0x145), b.s8(0x146));
    t.shots_left += chained ? 1 : -1;
    if (!chained && t.shots_left <= 0) return;
    towards(true, t.shots_each, t.next_each, p.s16(0x12), p.s16(0x14));
    shots_change(t, false);
}

void Fight::shot_point(Thing& t, bool, int how, int& x, int& y) {
    const Target& a = t.targets[1];
    if (how == 1 || how > 3) {
        x = a.x, y = a.y;
    } else if (how == 3 && good(t.previous)) {
        x = t.previous->targets[1].dx + t.previous->x;
        y = t.previous->targets[1].dy + t.previous->y;
    } else {
        x = t.x + a.dx, y = t.y + a.dy;
    }
}

void Fight::place_shot(Thing& shot, Thing& by, int) {
    const Row how = by.now()->row.at(0xf0 + 60);
    auto& at = shot.targets[0];
    const int box = by.shot_box.box, next = by.shot_box.next_box, way = by.shot_box.way;
    at.box = box, at.next_box = next, at.way = way;
    find(shot, how, at, true, &by);
    to_box(at, how, -1);
    by.shot_box.box = at.box, by.shot_box.next_box = at.next_box, by.shot_box.way = at.way;
    if (by.spread_place || by.next_place) {
        for (int* v : {&at.x, &at.y}) {
            const int r = between(by.spread_place, by.next_place);
            *v += r - (2 * r + 1 > 0 ? random(2 * r + 1) : 0);
        }
    }
    if (by.spread_height || by.next_height) at.z = std::max(0, at.z + between(by.spread_height, by.next_height));
    place(shot, at.x, at.y, at.z);
}

void Fight::turn_shot(Thing& shot, Thing& by) {
    const Row p = by.now()->row.at(0xf0);
    int x, y;
    shot_point(shot, true, p.u8(0xc), x, y);
    const Thing& from = far2(by.x, by.y, shot.x, shot.y) < far2(by.x, by.y, x, y) ? shot : by;
    int way = angle(from.x, from.y, x, y);
    int off = by.spread;
    if (p.u8(7) & 16) { // the other way when it is seen from the other side
        const auto* f = by.sprite.now();
        if (f && f->blit & 1) off = -off;
    }
    way += off;
    if (by.spread_random) way += by.spread_random - random(2 * by.spread_random + 1);
    shot.heading = around(way);
    shot.vectors[3].turn.set(shot.heading * 256);
}

void Fight::look_shot(Thing& shot, Thing& by) {
    const Row p = by.now()->row.at(0xf0);
    int x, y;
    shot_point(shot, true, p.u8(0xc), x, y);
    switch (p.u8(0xd)) {
    case 0: shot.facing = shot.heading; break;
    case 1: shot.facing = angle(shot.x, shot.y, x, y); break;
    case 2: shot.facing = angle(shot.x, shot.y, shot.targets[1].x, shot.targets[1].y); break;
    default: break;
    }
    shot.vectors[3].look.from = shot.vectors[3].look.now = shot.facing * 256;
}

Thing* Fight::shoot(Thing& by, int which) {
    const Row b = by.now()->row, p = b.at(0xf0);
    const int number = p.s16(0);
    if (!shots_file_ || number < 0 || number >= static_cast<int>(shots_file_->attacks.size()) || things_.size() > 1500) return nullptr;
    Thing& s = add(Kind::Shot);
    s.owner = &by;
    s.previous = good(by.last) ? by.last : &by;
    if (good(by.last)) by.last->next = &s;
    if (!good(by.first)) by.first = &s;
    s.sprite.file = effects();
    s.sprite.order = 128;
    const Thing* m = machine(by.index);
    s.shot.from_attack = m ? m->attack_number : None;
    s.shot.from_block = by.block;
    s.shot.from_step = by.step;
    s.team = by.team;
    s.index = by.index;
    s.character = by.character;
    s.follow = p.u8(2);
    s.slot = by.slot;
    s.attack_kind = by.attack_kind;
    s.attacks = &*shots_file_;
    s.attack = &shots_file_->attacks[number];
    s.attack_number = number;
    s.block_left = s.attack->row.s16(0x2e);
    s.start_heat = m ? m->start_heat : 0;
    s.alone = by.alone;
    rest(s);
    s.targets[1] = p.u8(0xc) == 0 ? by.targets[2] : by.targets[3];
    s.targets[2] = by.targets[2];
    s.targets[3] = by.targets[3];
    for (auto& t : s.targets) t.box = 0, t.next_box = 0, t.way = 1;
    place_shot(s, by, which);
    turn_shot(s, by);
    if (s.follow) s.facing = s.heading;
    else look_shot(s, by);
    shots_change(by, true);
    if (!enter_block(s, 0)) {
        s.alive = false;
        by.last = good(s.previous) && s.previous != &by ? s.previous : nullptr;
        if (by.first == &s) by.first = nullptr;
        return nullptr;
    }
    first_sizes(s);
    const Row own = s.now()->row;
    if (!s.follow && own.u8(0x38) != 5 && own.u8(0x50) != 2) s.moved = true;
    by.last = &s;
    if (by.is_machine() && by.attack && by.attack->row.s8(0x29) == 1) by.machine.cancel = true;
    sum_vectors(s);
    if (const Row* st = s.now_step(); st && st->u8(0xa)) s.sprite.turn = eighth(s.follow ? s.heading : s.facing, st->u8(0xa));
    if (p.s16(0x4c) >= 0) spark(s, p.at(0x4c), s.x, s.y, s.z);
    return &s;
}

} // namespace nexas::force
