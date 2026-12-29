// The effects of BALDR FORCE's fights (0x4267a0): what flashes, bursts, smokes and splashes, by the animations of Effect.spr.
#include "fight.h"

#include <algorithm>
#include <cstdlib>

namespace nexas::force {

namespace {

constexpr int Most = 400;    // things at once; sparks of sparks stop there
constexpr int Px = 256;
constexpr int Endless = 999;

struct Kindly { // what most of them are: an animation, now and then with a ring of others
    int animation, size, ring, others, each; // each: degrees between the others
};
const Kindly* simple(int number) {
    static constexpr Kindly rows[] = {
        /* 9*/ {137, 384, 0, 0, 0}, {57, 256, 0, 0, 0}, {58, 256, 31, 1, 0}, {59, 256, 32, 4, 0}, {60, 256, 32, 8, 0}, {107, 256, 0, 0, 0},
        {108, 256, 0, 0, 0}, {128, 256, 0, 0, 0}, {61, 256, 0, 0, 0}, {115, 256, 0, 0, 0}, {131, 256, 0, 0, 0}, {132, 256, 32, 1, 0}};
    static constexpr Kindly burst{52, 384, 28, 32, 0}, clash{134, 256, 0, 0, 0}, great{53, 384, 35, 30, 12}, small{53, 224, 28, 16, 0},
        last[] = {{41, 256, 0, 0, 0}, {174, 256, 0, 0, 0}, {194, 256, 0, 0, 0}, {195, 256, 0, 0, 0}, {196, 256, 0, 0, 0}};
    if (number >= 9 && number <= 20) return &rows[number - 9];
    if (number == 24) return &burst;
    if (number == 27) return &clash;
    if (number == 36) return &great;
    if (number == 37) return &small;
    if (number >= 38 && number <= 42) return &last[number - 38];
    return nullptr;
}

} // namespace

bool Fight::world_box(const Thing& t, int which, int& x, int& y) const {
    SpriteFile::Box b;
    if (!t.sprite.box(which, b) || b.empty()) return false;
    x = t.x + (b.left + b.right) / 2;
    y = t.y - t.z + (b.top + b.bottom) / 2;
    return true;
}

Thing* Fight::effect(Thing* of, int number, int x, int y, int z) {
    const SpriteFile* file = effects();
    if (!file || number < 0 || number > 42 || things_.size() >= Most) return nullptr;
    Thing& t = add(Kind::Effect);
    t.owner = of;
    t.under = 0;
    t.alone = of && of->alone;
    t.sprite.file = file;
    place(t, x, y, z);
    auto& s = t.sprite;
    auto& e = t.effect;
    e.number = number;
    const int way = of ? of->heading : 90, speed = of ? std::abs(of->speed) / Px : 0;
    const auto show = [&](int animation, bool loops = false) { s.play(animation, loops, true); };
    const auto go = [&](int from, int to, int step, int degrees) {
        e.speed = from, e.speed_to = to, e.speed_step = step, e.way = around(degrees);
    };
    const auto size = [&](int value) { s.width = s.height = value; };
    if (const Kindly* k = simple(number)) {
        show(k->animation);
        size(k->size);
        for (int i = 0; i < k->others; ++i)
            if (Thing* o = effect(of, k->ring, x, y, z); o && k->each) o->effect.way = i * k->each;
        return &t;
    }
    switch (number) {
    case 0: case 1: // what it was a moment ago
        if (of) {
            s = of->sprite;
            s.runs = false;
        }
        if (number == 0) {
            s.blit |= of && of->sprite.blit & 8 ? 0x80 : 0x40;
            s.value = 30;
            e.a = e.b = 6;
        } else {
            s.blit |= 0x20000;
            s.value = 0x1010, s.value2 = 32;
            e.d = 4;
        }
        break;
    case 2: case 8:
        show(number == 2 ? 92 : 93);
        s.blit |= number == 2 ? 4 : 8;
        go(-2048, 0, number == 2 ? 512 : 256, way - random(91) + 45);
        if (number == 8 && random(2)) sound(144);
        break;
    case 3: show(141), size(384); break;
    case 4: case 33: // smoke behind something that flies: this one goes with it and leaves the rest
        s.shown = false;
        e.a = x, e.b = y - z;
        if (int bx, by; of && world_box(*of, number == 4 ? 8 : 15, bx, by)) e.a = bx, e.b = by;
        break;
    case 5:
        show(129);
        s.turn = eighth(way, 15);
        break;
    case 6: case 7: // splinters and drops, that fall
        show(number == 6 ? 104 + random(3) : 101 + random(3));
        s.runs = false;
        t.under = 1;
        e.a = number == 6 ? random(6) + 1 : (random(3) + 1) << 8;
        if (number == 6) go(-std::min(speed, 16) * Px, 0, Px, way - random(181) + 90);
        else go(-std::min(speed, 8) * Px, random(3) * Px, 128, way - random(91) + 45);
        if (number == 7 && !random(3)) sound(143);
        break;
    case 21: case 22: { // lightning, one from another
        show(number == 21 ? 87 : 171, true);
        const Thing* from = of && of->kind == Kind::Effect ? of : nullptr;
        s.turn = from ? around((from->sprite.turn + (random(2) ? 2 - random(5) : 0)) * 15) / 15 : random(24);
        e.time = from ? 1 : 0; // it ends with the one it comes from
        break;
    }
    case 23: show(111, true); break;
    case 25: // sparks
        show(66);
        size(128 + random(129));
        s.turn = random(24);
        go((16 + random(24)) * Px, 0, -(1 + random(5)) * Px, s.turn * 15 + 90);
        break;
    case 26:
        s.play(65, false, true);
        if (!file->animations[65].empty()) s.hold(65, random(static_cast<int>(file->animations[65].size())));
        s.blit |= 4;
        size(192);
        e.time = 2;
        break;
    case 28:
        show(62 + random(3), true);
        go((16 + random(32)) * Px, 0, -Px, random(360));
        break;
    case 29: case 30:
        show(number == 29 ? 114 : 138, true);
        size(128 + random(128));
        e.size_step = -16;
        if (number == 29) go((8 + random(16)) * Px, 0, -Px, random(360));
        else go((64 + random(64)) * Px, 64 * Px, -(8 + random(32)) * Px, 90);
        break;
    case 31: case 32:
        show(number == 31 ? 181 : 182);
        size(128 + random(128));
        go((12 + random(number == 31 ? 16 : 24)) * Px, 0, -2 * Px, random(360));
        s.turn = eighth(e.way, 15);
        break;
    case 34: case 35:
        show(96);
        if (number == 35) size(384);
        if (number == 34) go((4 + random(4)) * Px, 0, -Px, way - random(91) + 45);
        else go((16 + random(16)) * Px, random(3) * Px, -Px, way - random(91) + 45);
        break;
    default: break;
    }
    return &t;
}

// 0x426f50: those a script lets go on by themselves.
void Fight::step_sources() {
    for (auto& s : sources_) {
        if (s.number < 0 || --s.wait >= 0) continue;
        s.wait = s.every >= 0 ? s.every : random(1 - s.every);
        if (const Thing* m = s.of >= 0 ? machine(s.of) : nullptr) s.x = m->x, s.y = m->y, s.z = m->z + 48;
        const auto near = [&](int at) { return s.wide > 0 ? at + s.wide - random(s.wide * 2 + 1) : at; };
        const int x = near(s.x), y = near(s.y);
        effect(nullptr, s.number, x, y, s.z);
        if (s.times != Endless && --s.times <= 0) s.number = -1;
    }
}

void Fight::step_effect(Thing& t) {
    auto& e = t.effect;
    auto& s = t.sprite;
    if (e.over) return;
    const auto moves = [&] {
        if (!e.speed && !e.speed_step) return;
        t.fx += static_cast<int64_t>(cosine(e.way)) * e.speed / Px;
        t.fy += static_cast<int64_t>(sine(e.way)) * e.speed / Px;
        t.x = static_cast<int>(t.fx >> 16), t.y = static_cast<int>(t.fy >> 16);
        if (e.speed != e.speed_to) {
            const bool up = e.speed < e.speed_to;
            e.speed += up ? std::abs(e.speed_step) : -std::abs(e.speed_step);
            if (up ? e.speed > e.speed_to : e.speed < e.speed_to) e.speed = e.speed_to;
        }
    };
    const auto towards = [](int value, int to, int by) { return value > to ? std::max(to, value - by) : std::min(to, value + by); };
    switch (e.number) {
    case 0:
        if (look_.hold > 0) return;
        s.value -= std::max(1, e.b);
        if (s.value <= e.a) e.over = true;
        return;
    case 1: {
        if (look_.hold > 0) return;
        const int by = std::max(1, e.d);
        const int r = towards(s.value & 255, e.a, by), g = towards(s.value >> 8 & 255, e.b, by), b = towards(s.value2 & 255, e.c, by);
        s.value = r | g << 8, s.value2 = b;
        if (r == e.a && g == e.b && b == e.c) e.over = true;
        return;
    }
    case 4: case 33: {
        if (e.stage) { // one of the rest
            if (look_.hold > 0) return;
            s.value -= s.value > 15 ? 1 : 2;
            if (s.value <= 2) e.over = true;
            return;
        }
        const auto* b = good(t.owner) ? t.owner->now() : nullptr;
        if (!b || !(b->row.u8(0) & 2)) {
            e.over = true;
            return;
        }
        int x, y;
        if (!world_box(*t.owner, e.number == 4 ? 8 : 15, x, y)) x = t.owner->x, y = t.owner->y - t.owner->z;
        const int far = e.number == 4 ? 1024 : 256, dx = x - e.a, dy = y - e.b;
        if (dx * dx + dy * dy < far || things_.size() >= Most) return;
        Thing& p = add(Kind::Effect);
        p.under = 0;
        p.sprite.file = s.file;
        p.effect.number = e.number;
        p.effect.stage = 1;
        place(p, x, y + t.owner->z, t.owner->z);
        p.sprite.play(37, true, true);
        p.sprite.turn = eighth(angle(e.a, e.b, x, y), 9);
        p.sprite.blit |= 0x80;
        p.sprite.value = 16 + random(15);
        e.a = x, e.b = y;
        return;
    }
    case 6: case 7: { // it flies up, falls, and lies there
        if (s.runs) break;
        if (e.number == 6) t.z += e.a >= 0 ? e.a * e.a : -e.a * e.a, --e.a;
        else t.z += (e.a >= 0 ? 1 : -1) * (e.a >> 8) * (e.a >> 8), e.a -= 128;
        const int x = t.x, y = t.y;
        moves();
        if (map_ && e.number == 6 && map_->wall(t.x / MapFile::Cell, t.y / MapFile::Cell) & MapFile::Ground) {
            t.x = x, t.y = y;
            t.fx = static_cast<int64_t>(x) * 65536, t.fy = static_cast<int64_t>(y) * 65536;
            e.way = around(e.way + 180);
        }
        if (t.z <= 0) t.z = 0, s.runs = true, e.speed = e.speed_to = e.speed_step = 0;
        t.fz = static_cast<int64_t>(t.z) * 65536;
        break;
    }
    case 21: case 22: {
        SpriteFile::Box end{};
        if (e.time) {
            if (!good(t.owner)) {
                e.over = true;
                return;
            }
            t.owner->sprite.box(8, end);
            place(t, t.owner->x + end.left, t.owner->y + end.top, t.z);
        }
        end = {};
        s.box(8, end);
        effect(&t, e.number, t.x + end.left, t.y + end.top, t.z);
        if (!random(3) || ++e.stage > 7) e.over = true;
        else if (!random(10)) sound(81);
        break;
    }
    case 23: {
        const auto* b = good(t.owner) ? t.owner->now() : nullptr;
        if (!b || !(b->row.u8(0) & 2)) {
            e.over = true;
            return;
        }
        int x, y;
        if (world_box(*t.owner, 15, x, y)) place(t, x, y + t.owner->z, t.owner->z);
        break;
    }
    case 26:
        if (--e.time <= 0) e.over = true;
        break;
    case 28: case 31: case 32:
        moves();
        if (!e.speed) e.over = true;
        break;
    case 29: case 30:
        moves();
        s.width = s.height = std::max(0, s.width + e.size_step);
        if (!s.width || (e.number == 29 && !e.speed)) e.over = true;
        break;
    default: moves(); break;
    }
    s.x = t.x, s.y = t.y, s.z = t.z;
}

void Fight::dust(Thing& of, int x, int y, int how) {
    if (!map_ || x < 0 || y < 0 || x >= map_->width || y >= map_->height) return;
    if (map_->wall(x / MapFile::Cell, y / MapFile::Cell) == 2) return;
    const bool heavy = how < 0 ? std::abs(of.lift) > 1000 && of.z <= 0 : how != 0;
    const auto many = [&](int number, int count) {
        for (int i = 0; i < count; ++i) effect(&of, number, x - random(33) + 16, y - random(33) + 16, 0);
    };
    const auto splash = [&](int first) {
        effect(&of, first, x, y - 32, -32);
    };
    switch (map_->floor_at(x, y)) {
    case 0:
        if (heavy) splash(3), splash(27);
        else if (!random(4)) effect(&of, 2, x, y, 0);
        break;
    case 1:
        if (heavy) {
            splash(3), many(6, 4), splash(27);
            break;
        }
        if (!random(4)) effect(&of, 2, x, y, 0);
        if (!random(4)) many(6, 1);
        break;
    case 2:
        if (heavy) {
            splash(3), many(7, 8), many(6, 4), splash(27);
            break;
        }
        if (!random(2)) many(7, 1);
        if (!random(5)) many(6, 1);
        break;
    case 4:
        if (heavy) sound(145), effect(&of, 9, x, y + 32, 32);
        else if (!random(3)) effect(&of, 8, x, y, 0);
        break;
    default: break;
    }
}

void Fight::steps_dust(Thing& of) {
    if (!of.is_machine() && !of.sprite.shown) return;
    if (of.z > 0) {
        dust(of, of.x, of.y, -1);
        return;
    }
    for (int foot = 14; foot <= 15; ++foot) {
        SpriteFile::Box b;
        if (of.sprite.box(foot, b) && !b.empty()) dust(of, of.x + b.left - random(18) + 8, of.y + b.top - random(18) + 8, -1);
    }
}

void Fight::spark(Thing& of, const Row& how, int x, int y, int z) {
    const int number = how.s16(0);
    if (number < 0) return;
    if (SpriteFile::Box b; how.s8(4) >= 0 && of.sprite.box(how.s8(4), b)) x += b.left, y += b.bottom, z += b.bottom - b.top;
    const int v = how.u8(3); // 0x44ecc0: how many, or how seldom
    const int count = v < 64 ? 64 - v : v < 96 ? (random(97 - v) ? 1 : 0) : (random(v - 93) ? 0 : 1);
    for (int i = 0; i < count; ++i) effect(&of, number, x, y, z);
}

} // namespace nexas::force
