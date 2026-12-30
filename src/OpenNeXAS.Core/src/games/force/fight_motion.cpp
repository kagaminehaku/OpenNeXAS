// How things move on the net of BALDR FORCE: their six vectors, their weight, and what stands in their way.
#include "fight.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace nexas::force {

namespace {

constexpr int Turn = 360 << 8;

int sign(int v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }

bool meet(const SpriteFile::Box& a, const SpriteFile::Box& b) {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

// 0x449070: how an attack slows or hastens it.
int scaled(int value, int kind) {
    switch (kind) {
    case 1: return value - value / 10;
    case 2: return value - (value >> 2);
    case 3: return value >> 1;
    case 4: return value >> 2;
    case 5: return value >> 3;
    case 6: return value * 2;
    case 7: return value + (value >> 1);
    case 8: return value + (value >> 2);
    case 9: return 0;
    default: return value;
    }
}

} // namespace

int around(int degrees) {
    degrees %= 360;
    return degrees < 0 ? degrees + 360 : degrees;
}

int sine(int degrees) { // the program's table (0x40d350)
    static const auto table = [] {
        std::array<int, 360> t{};
        for (int i = 0; i < 360; ++i) t[i] = static_cast<int>(65536.0 * std::sin(i * 3.14159265358979323846 / 180.0));
        t[90] = 65535;
        t[270] = -65535;
        return t;
    }();
    return table[around(degrees)];
}
int cosine(int degrees) { return sine(degrees + 90); }

int angle(int x, int y, int to_x, int to_y) {
    if (x == to_x && y == to_y) return 0;
    return around(static_cast<int>(std::atan2(static_cast<double>(to_y - y), static_cast<double>(to_x - x)) * 180.0 / 3.14159265358979323846));
}

int eighth(int degrees, int each) { return each <= 0 ? 0 : around(degrees + (each >> 1) - 90) / each; }

const SpriteFile::Frame* Sprite::now() const {
    const int n = frame + turn;
    return file && n >= 0 && n < static_cast<int>(file->frames.size()) ? &file->frames[n] : nullptr;
}

void Sprite::play(int which, bool loop, bool again) {
    if (!file || which < 0 || which >= SpriteFile::Animations) return;
    runs = true;
    animation = which;
    loops = loop;
    const auto& shows = file->animations[which];
    if (!again || shows.empty()) return;
    step = 0;
    frame = shows[0].frame;
    left = shows[0].time + 1;
}

void Sprite::hold(int which, int at) {
    if (!file || which < 0 || which >= SpriteFile::Animations) return;
    const auto& shows = file->animations[which];
    if (at < 0 || at >= static_cast<int>(shows.size())) return;
    frame = shows[at].frame;
    runs = false;
}

bool Sprite::box(int which, SpriteFile::Box& out) const { // 0x414a30
    const auto* f = now();
    if (!f || which < 0 || which >= SpriteFile::Boxes) return false;
    auto b = f->boxes[which];
    if (blit & 1) b = {-b.right, b.top, -b.left, b.bottom};
    if (blit & 2) b = {b.left, -b.bottom, b.right, -b.top};
    if (width != 256) b.left = b.left * width >> 8, b.right = b.right * width >> 8;
    if (height != 256) b.top = b.top * height >> 8, b.bottom = b.bottom * height >> 8;
    out = b;
    return true;
}

void Fight::place(Thing& t, int x, int y, int z) {
    t.x = t.last_x = x;
    t.y = t.last_y = y;
    t.z = t.last_z = z;
    t.fx = static_cast<int64_t>(x) * 65536;
    t.fy = static_cast<int64_t>(y) * 65536;
    t.fz = static_cast<int64_t>(z) * 65536;
    t.sprite.x = x, t.sprite.y = y, t.sprite.z = z;
}

void Fight::face(Thing& t, int degrees) {
    auto& look = t.vectors[0].look;
    if (!look.on) look.on = 2;
    look.to = look.now = degrees * 256;
    t.facing = degrees;
}

void Fight::head(Thing& t, int vector, int degrees) {
    auto& turn = t.vectors[vector].turn;
    if (!turn.on) turn.on = 2;
    turn.to = degrees * 256;
    t.heading = degrees;
}

void Fight::push(Thing& t, int vector, int from, int to, int by) {
    auto& speed = t.vectors[vector].speed;
    speed.on = 1;
    speed.now = from * 256;
    speed.to = to * 256;
    speed.step = speed.now >= speed.goal() ? -std::abs(by) : std::abs(by);
    t.speed = from;
}

void Fight::rest(Thing& t) { // 0x420c00
    auto& w = t.vectors[1];
    w.on = true;
    w.left = 0;
    w.turn.on = w.speed.on = w.look.on = 0;
    w.rise.on = 1;
    w.rise.set(-128);
}

void Fight::first_sizes(Thing& t) {
    const int turn = t.sprite.turn;
    t.sprite.turn = 0;
    const bool m = t.is_machine();
    t.body = t.feet = {};
    t.sprite.box(m ? 0 : 2, t.body);
    t.sprite.box(m ? 13 : 2, t.feet);
    SpriteFile::Box high;
    if (t.sprite.box(4, high)) {
        t.tall = std::abs(high.top);
        t.deep = std::abs(high.bottom);
    }
    t.sprite.turn = turn;
}

void Fight::step_track(Thing& t, Vector& v, int which) {
    Track& k = which == 0 ? v.turn : which == 1 ? v.speed : which == 2 ? v.rise : v.look;
    if (!k.on) return;
    const int goal = k.goal();
    if (which == 1 || which == 2) {
        if (!k.step) {
            k.now = goal;
        } else if (k.now != goal) {
            const int was = k.now;
            k.now += k.step;
            if ((was <= goal && k.now >= goal) || (was >= goal && k.now <= goal)) k.now = goal;
        }
    } else {
        if (!k.step) {
            k.now = goal;
        } else if (k.now != goal) {
            if (k.on == 2) {
                const int d = (goal - k.now) >> 8;
                k.step = (d > 0 && d < 180) || d <= -180 ? std::abs(k.step) : -std::abs(k.step);
            }
            const int was = k.now, next = k.now + k.step;
            k.now = next;
            for (int g = goal - Turn, i = 0; i < 3; ++i, g += Turn)
                if ((was <= g && next >= g) || (was >= g && next <= g)) {
                    k.now = g;
                    break;
                }
            while (k.now < 0) k.now += Turn;
            while (k.now >= Turn) k.now -= Turn;
        }
        if (which == 0 && t.kind == Kind::Shot) limit_shot_turn(t, v);
    }
    if (k.on == 3 && k.now == k.goal()) v.on = false;
}

// A beam that swings along with what shoots it keeps within its width of the aim (0x448b30).
void Fight::limit_shot_turn(Thing& t, Vector& v) {
    if (!t.follow) return;
    const Thing* to = good(t.targets[1].who) && t.targets[1].who->follow > 0 ? t.targets[1].who
                    : good(t.targets[0].who) && t.targets[0].who->follow > 0 ? t.targets[0].who : nullptr;
    if (!to) return;
    const int wide = t.shot.wide;
    if (!wide) {
        v.turn.now = to->heading * 256;
        return;
    }
    const int now = v.turn.now >> 8;
    for (int i = -1; i < 2; ++i)
        if (now > to->heading + 360 * i - wide && now < to->heading + 360 * i + wide) return;
    const int d = now - to->heading;
    const int way = (d > 0 && d < 180) || d <= -180 ? wide : -wide;
    v.turn.now = around(to->heading + way) * 256;
}

void Fight::step_vectors(Thing& t) {
    for (auto& v : t.vectors)
        if (v.on)
            for (int k = 0; k < 4; ++k) step_track(t, v, k);
}

void Fight::sum_vectors(Thing& t) {
    constexpr int Unset = -99999;
    int speed = Unset, turn = Unset, rise = Unset, look = Unset;
    int slower[6]{};
    if (const auto* b = t.is_machine() ? t.now() : nullptr) {
        slower[0] = b->row.s8(0x32);
        slower[2] = b->row.s8(0x33);
    }
    for (int i = 0; i < 6; ++i) {
        auto& v = t.vectors[i];
        if (!v.on) continue;
        if (v.left > 0 && --v.left == 0) v.on = false; // this frame still counts
        if (v.speed.on) {
            const int s = scaled(v.speed.now, slower[i]);
            const int a = v.turn.on ? v.turn.now >> 8 : t.heading;
            if (speed == Unset || speed == 0 || turn == Unset) {
                speed = s;
                if (v.turn.on) turn = a;
            } else if (s) {
                const double x = cosine(turn) / 65536.0 * speed + cosine(a) / 65536.0 * s;
                const double y = sine(turn) / 65536.0 * speed + sine(a) / 65536.0 * s;
                speed = static_cast<int>(std::sqrt(x * x + y * y));
                turn = angle(0, 0, static_cast<int>(x), static_cast<int>(y));
            }
        } else if (v.turn.on && turn == Unset) {
            turn = v.turn.now >> 8;
        }
        if (v.look.on) look = look == Unset ? v.look.now >> 8 : (look + (v.look.now >> 8)) >> 1;
        if (v.rise.on) rise = rise == Unset ? v.rise.now : (rise + v.rise.now) >> 1;
    }
    t.last_speed = t.speed;
    t.speed = speed == Unset ? 0 : speed >> 8;
    if (turn != Unset) t.heading = around(turn);
    if (look != Unset) t.facing = around(look);
    if (rise != Unset) t.rise = rise;
}

void Fight::fall(Thing& t) {
    if (!t.sprite.shown) return;
    if (t.z <= 0 && t.lift <= 0) {
        t.lift = 0;
        return;
    }
    const int was = t.z;
    const auto* b = t.now();
    const int flags = b ? b->row.u8(0x68) : 0;
    t.lift += t.rise;
    int by = (t.lift >> 8) * (t.lift >> 8);
    if (t.lift < 0) by = -by;
    if (!b || !(flags & 16)) by = std::clamp(by, -48, 48);
    t.fz += static_cast<int64_t>(by) * 65536;
    t.z = static_cast<int>(t.fz >> 16);
    if (t.z < t.floor) {
        t.z = t.floor;
        t.fz = static_cast<int64_t>(t.z) * 65536;
    }
    if (t.z <= 0) {
        t.z = 0;
        t.fz = 0;
        t.thrown = 0;
        if (b && flags & 1 && by < 0) {
            t.lift = std::abs(t.lift);
            t.thrown = 100;
        }
        if (!t.is_machine() && b && flags & 1) dust(t, t.x, t.y, -1);
    } else if (was <= 0 && t.is_machine()) {
        dust(t, t.x, t.y, 1);
    }
    t.sprite.z = t.z;
}

SpriteFile::Box Fight::body_at(const Thing& t, int x, int y) const {
    auto b = t.feet;
    if (!t.is_machine()) t.sprite.box(2, b);
    return {b.left + x, b.top + y, b.right + x, b.bottom + y};
}

void Fight::what_stops(const Thing& t, std::array<uint8_t, 7>& out) const {
    out = t.meets;
    const bool acts = t.is_machine() && !fighting_ && !show_.on; // nothing is in its way
    if (t.is_machine() && !t.machine.attacking) {
        if (t.stun) {
            out.fill(1);
            return;
        }
        if (acts) out[0] = out[1] = 0;
    } else if (const auto* b = t.now()) {
        for (int i = 0; i < 7; ++i) out[i] = static_cast<uint8_t>(b->row.u8(1 + i));
    }
    if (acts) out[4] = out[5] = out[6] = 0;
}

std::vector<Fight::Obstacle> Fight::obstacles(Thing& t, const SpriteFile::Box& around) {
    std::vector<Obstacle> all;
    std::array<uint8_t, 7> what;
    what_stops(t, what);
    const auto add = [&](int kind, const SpriteFile::Box& box, Thing* who) {
        if (meet(around, box)) all.push_back({kind, what[kind], box, who});
    };
    for (const auto& p : things_) {
        Thing& o = *p;
        if (&o == &t || !o.alive || o.kind == Kind::Effect) continue;
        const int foe = o.team != t.team;
        if (o.is_machine()) {
            if (!t.is_machine() && o.machine.posture == Rise) continue;
            if (!what[foe] || (!o.machine.attacking && !o.meets[foe])) continue;
        } else {
            const auto* b = o.now();
            if (!what[2 + foe] || !b || !b->row.u8(3 + foe)) continue;
        }
        const int tall = o.is_machine() && o.machine.posture == Down ? o.tall >> 3 : o.tall;
        if (t.z - t.deep > o.z + tall || t.z + t.tall < o.z - o.deep) continue;
        add((o.is_machine() ? 0 : 2) + foe, body_at(o, o.x, o.y), &o);
    }
    if (what[6]) {
        const int half = (t.feet.right - t.feet.left) / 2, high = t.feet.bottom - t.feet.top;
        constexpr int Far = 1 << 20;
        add(6, {-Far, -Far, area_.left + half, Far}, nullptr);
        add(6, {area_.right - half, -Far, Far, Far}, nullptr);
        add(6, {-Far, -Far, Far, area_.top + high}, nullptr);
        add(6, {-Far, area_.bottom, Far, Far}, nullptr);
    }
    if (what[5] && map_) {
        const int bits = t.is_machine() ? MapFile::Ground : t.z > 0 ? MapFile::Air : MapFile::Ground | MapFile::Shots;
        const int c0 = std::max(0, around.left >> 4), c1 = std::min(map_->columns - 1, (around.right - 1) >> 4);
        const int r0 = std::max(0, around.top >> 4), r1 = std::min(map_->rows - 1, (around.bottom - 1) >> 4);
        for (int r = r0; r <= r1; ++r)
            for (int c = c0; c <= c1; ++c) {
                if (!(map_->wall(c, r) & bits)) continue;
                int end = c;
                while (end < c1 && map_->wall(end + 1, r) & bits) ++end;
                add(5, {c * 16, r * 16, (end + 1) * 16, (r + 1) * 16}, nullptr);
                c = end;
            }
    }
    return all;
}

// The way to the first thing it meets; what lets it slide turns it along itself (0x444890, with boxes that are swept).
void Fight::slide(Thing& t, int from_x, int from_y, bool again) {
    const int dx = t.x - from_x, dy = t.y - from_y;
    if (!dx && !dy) return;
    const auto from = body_at(t, from_x, from_y);
    const SpriteFile::Box path{from.left + std::min(dx, 0), from.top + std::min(dy, 0), from.right + std::max(dx, 0), from.bottom + std::max(dy, 0)};
    if (from.empty()) return;
    double first = 2;
    int axis = 0;
    const Obstacle* stop = nullptr;
    const auto all = obstacles(t, path);
    std::vector<Obstacle> touched;
    for (const auto& o : all) {
        if (meet(from, o.box)) { // already in it: only the way out is free
            if (o.kind < 4) touched.push_back(o);
            continue;
        }
        double in_x = -1, out_x = 2, in_y = -1, out_y = 2;
        if (dx > 0) in_x = double(o.box.left - from.right) / dx, out_x = double(o.box.right - from.left) / dx;
        else if (dx < 0) in_x = double(o.box.right - from.left) / dx, out_x = double(o.box.left - from.right) / dx;
        else if (from.left >= o.box.right || from.right <= o.box.left) continue;
        if (dy > 0) in_y = double(o.box.top - from.bottom) / dy, out_y = double(o.box.bottom - from.top) / dy;
        else if (dy < 0) in_y = double(o.box.bottom - from.top) / dy, out_y = double(o.box.top - from.bottom) / dy;
        else if (from.top >= o.box.bottom || from.bottom <= o.box.top) continue;
        const double in = std::max(in_x, in_y), out = std::min(out_x, out_y);
        if (in < 0 || in > 1 || in >= out) continue;
        touched.push_back(o);
        if (in < first) {
            first = in;
            axis = in_x >= in_y ? 1 : 2;
            stop = &o;
        }
    }
    push_others(t, touched);
    if (!stop) {
        if (dx) t.side_x = sign(dx);
        if (dy) t.side_y = sign(dy);
        return;
    }
    t.touches |= 1 << stop->kind;
    int x = from_x, y = from_y;
    if (axis == 1) {
        x = dx > 0 ? from_x + stop->box.left - from.right : from_x + stop->box.right - from.left;
        y = from_y + static_cast<int>(dy * first);
    } else {
        y = dy > 0 ? from_y + stop->box.top - from.bottom : from_y + stop->box.bottom - from.top;
        x = from_x + static_cast<int>(dx * first);
    }
    const auto put = [&](int px, int py) {
        t.x = px, t.y = py;
        t.fx = static_cast<int64_t>(px) * 65536;
        t.fy = static_cast<int64_t>(py) * 65536;
    };
    put(x, y);
    if (stop->x_kind != 2) return;
    if (again) {
        if (axis == 1) t.side_y = -t.side_y;
        else t.side_x = -t.side_x;
        return;
    }
    // What is left of the way goes along it; straight against it, round its nearer corner by the side it went last.
    int go_x = 0, go_y = 0;
    if (axis == 1) {
        go_y = dy - (y - from_y);
        if (!dy) {
            const int clear = t.side_y > 0 ? stop->box.bottom - from.top : from.bottom - stop->box.top;
            go_y = t.side_y * std::min(std::max(clear, 0), std::abs(dx));
        }
    } else {
        go_x = dx - (x - from_x);
        if (!dx) {
            const int clear = t.side_x > 0 ? stop->box.right - from.left : from.right - stop->box.left;
            go_x = t.side_x * std::min(std::max(clear, 0), std::abs(dy));
        }
    }
    if (!go_x && !go_y) return;
    put(x + go_x, y + go_y);
    slide(t, x, y, true);
}

void Fight::push_others(Thing& t, const std::vector<Obstacle>& touched) {
    if (!t.is_machine()) return;
    for (const auto& o : touched) {
        if (o.kind > 1 || !o.who || !o.who->is_machine()) continue;
        Thing& w = *o.who;
        auto& v = w.vectors[4];
        v.on = true;
        v.left = 1;
        const int far = t.index >= 0 && t.index < 32 ? std::max(0, w.distance[t.index]) : 0;
        const int by = std::max(4, 16 - far / 10);
        v.speed.on = 1;
        v.speed.set(by * 256);
        v.turn.on = 2;
        const int way = far ? angle(t.x, t.y, w.x, w.y) : random(360);
        v.turn.set(way * 256);
    }
}

void Fight::stands_on_wall(Thing& t, const SpriteFile::Box& box, int layer) {
    t.touches &= ~32;
    if (!map_) return;
    for (int r = box.top >> 4; r <= (box.bottom - 1) >> 4; ++r)
        for (int c = box.left >> 4; c <= (box.right - 1) >> 4; ++c)
            if (map_->wall(c, r) >> layer & 1) {
                t.touches |= 32;
                return;
            }
}

void Fight::move_free(Thing& t) { // 0x444580
    if (t.touches & 10) { // it has hit something
        const auto* b = t.now();
        if (b && b->row.u8(0x96) & 1) fall(t);
        return;
    }
    fall(t);
    if (!t.speed) return;
    const int x = t.x, y = t.y;
    t.fx += static_cast<int64_t>(cosine(t.heading)) * t.speed;
    t.fy += static_cast<int64_t>(sine(t.heading)) * t.speed;
    t.x = static_cast<int>(t.fx >> 16);
    t.y = static_cast<int>(t.fy >> 16);
    slide(t, x, y, false);
    t.sprite.x = t.x;
    t.sprite.y = t.y;
}

void Fight::move_machine(Thing& t) {
    move_free(t);
    if (!t.speed) { // others still press against it
        const auto box = body_at(t, t.x, t.y);
        push_others(t, obstacles(t, box));
    }
    if (t.attack) {
        t.facing = around(t.vectors[3].look.now >> 8);
        t.sprite.turn = eighth(t.facing);
    }
    t.moved = true;
}

bool Fight::move_with_owner(Thing& t) {
    const auto* b = t.now();
    if (!b) return true;
    find(t, b->row.at(0x158), t.targets[0]);
    Thing* to = t.targets[0].who;
    if (!good(to)) return true;
    if (!to->moved) return false;
    to_box(t.targets[0], b->row.at(0x158), t.targets[0].box);
    const Target& at = t.targets[0];
    t.fx = static_cast<int64_t>(at.x) * 65536;
    t.fy = static_cast<int64_t>(at.y) * 65536;
    t.x = at.x;
    t.y = at.y;
    t.z = at.z + (b->row.u8(0x68) & 8 ? t.floor : 0);
    t.fz = static_cast<int64_t>(t.z) * 65536;
    if (b->row.u8(0x39) & 4) { // set off by its spread
        const int way = angle(at.box_x, at.box_y, at.x, at.y);
        t.fx += static_cast<int64_t>(cosine(way)) * t.spread_place;
        t.fy += static_cast<int64_t>(sine(way)) * t.spread_place;
        t.x = static_cast<int>(t.fx >> 16);
        t.y = static_cast<int>(t.fy >> 16);
    }
    t.sprite.x = t.x, t.sprite.y = t.y, t.sprite.z = t.z;
    const auto box = body_at(t, t.x, t.y);
    if (box.empty()) return true;
    for (const auto& o : obstacles(t, box))
        if (o.kind == 4 || o.kind == 6) t.touches |= 1 << o.kind;
    stands_on_wall(t, box, t.is_machine() ? 0 : t.z > 0 ? 1 : 2);
    return true;
}

bool Fight::leaves(Thing& t) {
    const auto* b = t.now();
    if (!b) return true;
    const int next = b->row.u8(0x10);
    if (next == NoBlock || !(t.touches & 0x70)) return true;
    t.asked = next;
    if (next >= static_cast<int>(t.attack->blocks.size())) {
        end_thing(t);
        if (!t.is_machine()) t.alive = false;
        return false;
    }
    return true;
}

void Fight::move_all() {
    std::vector<Thing*> go;
    for (const auto& p : things_) {
        if (!p->alive || p->kind == Kind::Effect || (held_ && !p->alone)) continue;
        if (!p->moved) go.push_back(p.get()); // born this frame, or stopped by a hit
    }
    for (Thing* t : go) {
        step_vectors(*t);
        sum_vectors(*t);
        t->touches &= ~0x70;
    }
    auto left = go;
    for (int pass = 0; !left.empty() && pass < 64; ++pass) {
        std::vector<Thing*> later;
        bool any = false;
        for (Thing* p : left) {
            Thing& t = *p;
            if (!t.alive) continue;
            const int x = t.x, y = t.y, z = t.z;
            if (t.is_machine()) {
                t.last_x = x, t.last_y = y, t.last_z = z;
                move_machine(t);
            } else {
                const auto* b = t.now();
                const bool tied = t.follow != 0 || (b && b->row.u8(0x38) == 5);
                if (tied && !move_with_owner(t)) {
                    if (t.targets[0].who == &t || !any || pass < 63) later.push_back(p);
                    continue;
                }
                t.last_x = x, t.last_y = y, t.last_z = z;
                if (!tied) move_free(t);
                // which way its picture turns (0x446c30)
                if (const Row* s = t.now_step(); s && s->u8(10)) {
                    if (b->row.u8(0x50) == 2) {
                        if (x != t.x || y - z != t.y - t.z) t.sprite.turn = eighth(angle(x, y - z, t.x, t.y - t.z), s->u8(10));
                    } else if (t.follow == 0) {
                        t.sprite.turn = eighth(t.facing, s->u8(10));
                    } else {
                        t.sprite.turn = eighth(t.heading, s->u8(10));
                    }
                }
                t.moved = true;
            }
            any = true;
            leaves(t);
        }
        if (!any) break;
        left.swap(later);
    }
    for (const auto& p : things_) p->moved = false;
    for (Thing* p : go) {
        Thing& t = *p;
        if (!t.alive) continue;
        const int far_x = std::abs(t.x - t.last_x), far_y = std::abs(t.y - t.last_y);
        const auto* b = t.now();
        const int least = b ? b->row.u8(8) : 128;
        if (t.is_machine()) {
            if (far_x > 8 || far_y > 8 || t.z > 0 || t.machine.way == 1 || (t.attack && least != 128 && (far_x > least || far_y > least)))
                steps_dust(t);
        } else if (least != 128 && (far_x > least || far_y > least)) {
            dust(t, t.last_x, t.last_y, -1);
        }
    }
}

void Fight::measure() {
    for (Thing* m : machines_)
        if (m) m->distance.fill(None);
    for (int i = 0; i < 32; ++i)
        for (int k = i + 1; k < 32; ++k) {
            Thing *a = machines_[i], *b = machines_[k];
            if (!a || !b) continue;
            const int64_t dx = a->x - b->x, dy = a->y - b->y;
            a->distance[k] = b->distance[i] = static_cast<int>(std::min<int64_t>(dx * dx + dy * dy, 0x7fffffff));
        }
    for (int i = 0; i < 32; ++i) {
        Thing* m = machines_[i];
        if (!m) continue;
        m->nearest = -1;
        int best = 0x7fffffff;
        for (int k = 0; k < 32; ++k)
            if (k != i && machines_[k] && machines_[k]->team != m->team && m->distance[k] >= 0 && m->distance[k] < best) {
                best = m->distance[k];
                m->nearest = k;
            }
    }
}

bool Fight::clear_line(int x, int y, int x2, int y2, int layer) const {
    const auto in = [&](int px, int py) { return px >= area_.left && px < area_.right && py >= area_.top && py < area_.bottom; };
    if (!map_ || !in(x, y) || !in(x2, y2)) return false;
    int c = x >> 4, r = y >> 4;
    const int c2 = x2 >> 4, r2 = y2 >> 4;
    const int dc = std::abs(c2 - c), dr = std::abs(r2 - r), sc = c < c2 ? 1 : -1, sr = r < r2 ? 1 : -1;
    int e = (dc > dr ? dc : dr) >> 1;
    for (int i = 0, n = std::max(dc, dr); i <= n; ++i) {
        if (map_->wall(c, r) >> layer & 1) return false;
        if (dc > dr) {
            c += sc;
            if ((e -= dr) < 0) r += sr, e += dc;
        } else {
            r += sr;
            if ((e -= dc) < 0) c += sc, e += dr;
        }
    }
    return true;
}

// How far its feet can go along a vector: -1 the whole way, else the pixels until a wall (0x420e10).
int Fight::clear_way(const Thing& t, int vector, int far) const {
    if (!map_) return -1;
    const int way = t.vectors[vector].turn.now >> 8;
    const auto box = body_at(t, t.x, t.y);
    for (int go = MapFile::Cell; go < far + MapFile::Cell; go += MapFile::Cell) {
        const int d = std::min(go, far);
        const int x = d * cosine(way) / 65536, y = d * sine(way) / 65536;
        for (int r = (box.top + y) >> 4; r <= (box.bottom - 1 + y) >> 4; ++r)
            for (int c = (box.left + x) >> 4; c <= (box.right - 1 + x) >> 4; ++c)
                if (c < 0 || r < 0 || c >= map_->columns || r >= map_->rows || map_->wall(c, r) & MapFile::Ground) return d - MapFile::Cell;
    }
    return -1;
}

bool Fight::sees(Thing& t) {
    if (t.sight < 0) t.sight = clear_line(t.x, t.y, t.targets[1].x, t.targets[1].y, 0) ? 1 : 0;
    return t.sight != 0;
}

} // namespace nexas::force
