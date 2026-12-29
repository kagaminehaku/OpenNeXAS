// What hits what in the fights of BALDR FORCE, and what comes of it.
#include "fight.h"

#include <algorithm>
#include <cstdlib>

namespace nexas::force {

namespace {

constexpr int Endless = 255, Never = 254; // how often a block hits

bool meet(const SpriteFile::Box& a, const SpriteFile::Box& b) {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}
SpriteFile::Box moved(SpriteFile::Box b, int x, int y) { return {b.left + x, b.top + y, b.right + x, b.bottom + y}; }

} // namespace

void Fight::hit_all() {
    std::vector<Thing*> all;
    for (const auto& p : things_)
        if (p->alive && p->kind != Kind::Effect && (p->is_machine() || p->now())) all.push_back(p.get());
    for (Thing* t : all) t->touches &= 0xf0;
    struct Count {
        int machines = 0, shots = 0, result = 0;
    };
    std::vector<Count> counts(all.size());
    const auto one = [&](size_t a, size_t b, int& x, int& y, int& z) {
        if (!all[a]->alive || !all[b]->alive || !touch(*all[a], *all[b], x, y, z)) return false;
        counts[b].result |= hit(*all[a], *all[b], x, y, z);
        ++(all[b]->is_machine() ? counts[a].machines : counts[a].shots);
        return true;
    };
    for (size_t i = 0; i < all.size(); ++i) {
        for (size_t k = i + 1; k < all.size(); ++k) {
            if (all[i]->team == all[k]->team || (!all[i]->attack && !all[k]->attack)) continue;
            int x = 0, y = 0, z = 0, x2 = 0, y2 = 0, z2 = 0;
            const bool there = one(i, k, x, y, z), back = one(k, i, x2, y2, z2);
            if (there && back) clash(*all[i], *all[k], (x + x2) >> 1, (y + y2) >> 1, (z + z2) >> 1);
        }
        Thing& t = *all[i];
        if (!t.alive) continue;
        const auto* b = t.now();
        const auto& c = counts[i];
        const int had = t.hits;
        if (t.hits != Endless) t.hits -= c.machines;
        if (t.shot_hits != Endless) t.shot_hits -= c.shots;
        if (b && !(b->row.u8(0x96) & 64) && had && !t.hits) t.breaker = 0;
        if (b && (c.machines || c.shots)) t.hit_wait = b->row.u8(0xa1);
        else if (t.hit_wait > 0) --t.hit_wait;
        if (c.result & 4 && t.is_machine()) end_thing(t);
    }
}

// 0x442780: by one of its attack's boxes, and by how high both are.
bool Fight::touch(Thing& by, Thing& what, int& x, int& y, int& z) {
    const auto* b = by.now();
    if (!b) return false;
    const auto* other = what.now();
    const int count = what.is_machine() ? 0xa2 : 0xa3;
    if (b->row.u8(count) == Never || (other && other->row.u8(count) == Never)) return false;
    if ((what.is_machine() ? by.hits : by.shot_hits) <= 0) return false;
    int tall = what.tall;
    if (what.is_machine()) {
        if (what.machine.posture == Rise) return false;
        if (what.machine.posture == Down) tall >>= 3;
    }
    const Row* s = by.now_step();
    if (!s) return false;
    if (s->u8(8) & 32) { // everywhere
        x = what.x, y = what.y, z = what.z;
        return true;
    }
    const int boxes = s->s32(0xc);
    if (!boxes) return false;
    const int top = what.z + tall, bottom = what.z - what.deep;
    SpriteFile::Box target = what.body;
    if (!what.is_machine() && !what.sprite.box(2, target)) return false;
    target = moved(target, what.x, what.y);
    SpriteFile::Box mine;
    int high = by.z + by.tall, low = by.z - by.deep;
    bool met = false;
    if (!by.is_machine()) {
        if (high < bottom || low > top) return false;
        if (!by.sprite.box(2, mine) || mine.empty()) return false;
        mine = moved(mine, by.x, by.y);
        met = meet(mine, target);
    } else {
        static constexpr int Which[] = {2, 11, 16, 17, 18, 4, 12, 19, 20, 1, 10}, Band[] = {0, 0, 0, 0, 0, 1, 1, 2, 3, 4, 4};
        const int quarter = (by.tall - by.deep) >> 2;
        for (int i = 0; i < 11 && !met; ++i) {
            if (!(boxes >> Which[i] & 1) || !by.sprite.box(Which[i], mine) || mine.empty()) continue;
            switch (Band[i]) {
            case 0: high = by.z + (by.tall >> 1) + quarter, low = by.z + (by.tall >> 1) - quarter; break;
            case 1: high = by.z + by.tall + quarter, low = by.z + by.tall - quarter; break;
            case 2: high = by.z + quarter * 3 + by.tall, low = by.z + by.tall; break;
            case 3: high = by.z + quarter * 6 + by.tall, low = by.z + quarter * 3 + by.tall; break;
            default: high = by.z + quarter, low = by.z - quarter; break;
            }
            if (bottom > high || top < low) continue;
            mine = moved(mine, by.x, by.y);
            mine.left -= 2, mine.right += 2;
            met = meet(mine, target);
        }
    }
    if (!met) return false;
    if (by.hit_wait > 0) {
        mark(by, what);
        return false;
    }
    x = (std::max(mine.left, target.left) + std::min(mine.right, target.right)) >> 1;
    y = ((std::max(mine.top, target.top) + std::min(mine.bottom, target.bottom)) >> 1) + 16;
    high = std::min(high, top);
    low = std::max(low, bottom);
    z = ((high - low) >> 1) + low;
    return true;
}

int Fight::hit(Thing& by, Thing& what, int x, int y, int z) {
    const Row b = by.now()->row, h = b.at(0x96);
    int result = 0, kind = 0;
    Thing* m = machine(by.index);
    if (h.u8(0) & 32) { // it only pushes
        if (what.is_machine() && h.u8(1)) blink(what, h.u8(1));
    } else {
        int amount = damage(by, what);
        take_breaker(by, what, amount);
        if (what.breaker <= 0) {
            if (what.is_machine()) blink(what, h.u8(1));
        } else {
            if (what.is_machine()) {
                blink(what, 5);
                sound(149);
                for (int i = random(3) + 1; i > 0; --i) effect(&what, 25, x, y, z);
            }
            if (const auto* mine = what.now(); mine && mine->row.u8(0) & 4) { // it stops for a moment
                what.stopped = b.u8(0xa1) + random(2) + (by.is_machine() ? 1 : 0);
                what.sprite.runs = what.stopped <= 0;
            }
            amount >>= 3;
            kind = 3;
            result = 1;
        }
        ++what.hits_taken;
        if (what.is_machine()) {
            const int out = take_life(by, what, amount);
            if (out) {
                if (out == 1) hurt(by, what);
                stepped_on(by, what);
                look_.quake_loss = out == 1 ? 2048 : 1536;
                sound(33);
                kind = out;
                result = 4;
            }
            if (m) {
                auto& c = m->machine;
                ++c.combo_hits;
                c.combo_damage += amount;
                if (c.mind != Mind::Computer) {
                    ++c.hits[std::clamp(by.slot, 0, 12)];
                    c.damage[std::clamp(by.slot, 0, 12)] += amount;
                } else if (by.slot == m->slot || (by.attack && by.attack->row.s8(0x29))) {
                    c.cancel = true;
                }
            }
            if (h.u8(0) & 2) sound(39);
        }
    }
    result |= what.is_machine() ? throw_back(by, what) : shot_back(by, what);
    if (b.s16(0xa8) > 0) sound(b.s16(0xa8));
    spark(by, b.at(what.is_machine() ? 0xac : 0xb2), x - random(17) + 8, y - random(17) + 8, z);
    const bool seen = look_.owner && (look_.owner == &by || look_.owner == &what);
    if (what.is_machine()) { // the picture shakes (0x441b00)
        const int power = h.s16(4);
        int strong, least, times;
        switch (kind) {
        case 0: strong = power >> 4, least = 0, times = 1; break;
        case 1: strong = power >> 2, least = 3, times = 2; break;
        case 2: strong = power >> 3, least = 0, times = 1; break;
        default:
            if (by.is_machine()) strong = power >> 3 & ~1, least = 1, times = 2;
            else strong = power >> 5, least = 0, times = 1;
        }
        const int how = std::max(h.s8(0xa) * times, least);
        strong = seen ? std::max(strong, 8) : std::max(strong, 0) >> 1;
        shake(x, y - z, how, (h.s16(0xe) + 1) * strong);
        if (seen && h.u8(0x22)) zoom(h.s16(0x24), h.s16(0x28), h.s16(0x2c), 8);
        if (seen && b.u8(0x8e) == 2) { // and shows the place
            follow(1, nullptr, nullptr);
            look_.to_x = x, look_.to_y = y - z;
            look_.speed = 64, look_.speed_to = 32, look_.speed_step = -2;
        }
    }
    by.touched = &what;
    mark(by, what);
    beam_hit(by, !b.u8(what.is_machine() ? 2 : 4));
    ends(1, what.index, true);
    return result;
}

int Fight::damage(Thing& by, Thing& what) {
    const Row h = by.now()->row.at(0x96);
    Thing *m = machine(by.index), *v = machine(what.index);
    int power = 10, less = 0;
    if (m) {
        power = by.attack && by.attack->row.s8(0x29) ? m->machine.power_special : m->machine.power;
        if (by.team == 0) {
            const int hard = difficulty ? difficulty() : 1;
            power += hard == -1 ? 5 : hard == 0 ? 3 : hard == 1 ? 2 : 0;
        }
    }
    if (v) {
        auto& c = v->machine;
        less = c.combo_less * power / 10;
        if (what.is_machine()) c.combo_less += by.team ? h.s16(8) : h.s16(8) * 3 >> 2;
    }
    int d = std::max(h.s16(4) * power / 10 - less, h.s16(6));
    if (by.start_heat) d += by.start_heat * d / FullHeat;
    if (v) {
        const auto& c = v->machine;
        d += c.heat * d / FullHeat;
        d = (100 - c.defence) * d / 100;
        if (c.protected_for > 0) d >>= 4;
    }
    if (m) {
        if (m->machine.mind != Mind::Computer) {
            if (v) d = (100 - v->machine.resist[std::clamp(by.slot, 0, 12)]) * d / 100;
        } else if (const Thing* player = machine(0); player && v && player->team == v->team) {
            d >>= 1;
        }
    }
    return std::max(d, 1);
}

void Fight::take_breaker(Thing& by, Thing& what, int amount) {
    const Row* s = what.now_step();
    if (!s) {
        what.breaker = -1;
        return;
    }
    const int how = s->s8(0x10);
    if (how > 0) {
        what.breaker -= amount / how;
    } else if (how < 0 && how > -99) { // it holds whatever comes
        const int64_t more = static_cast<int64_t>(-how) * amount * amount * (by.now()->row.u8(0x96) & 8 ? 2 : 1);
        what.breaker = static_cast<int>(std::min<int64_t>(30000, what.breaker + more));
    } else {
        what.breaker = how ? -2 : -1;
    }
}

int Fight::take_life(Thing& by, Thing& what, int amount) {
    if (Thing* m = machine(by.index); m && !m->machine.crash) gauge(*m, m->computer() ? amount * 4 : amount * 2);
    auto& c = what.machine;
    if (c.bars < 0) return 2;
    c.life -= amount;
    while (c.life <= 0 && c.bars >= 0) {
        if (--c.bars < 0) c.life = 0;
        else c.life += BarLife;
    }
    gauge(what, what.computer() ? amount : amount * 2);
    return c.bars < 0 ? 1 : 0;
}

void Fight::hurt(Thing& by, Thing& what) {
    const Row how = by.now()->row.at(0xc6);
    what.hurt = how;
    what.stun = 1;
    what.down = 127;
    what.stun_frame = 0;
    what.landing = -1;
    what.lift = what.z > 0 || how.s8(0xc) > 0 ? how.s8(0xc) * 256 : 768;
    what.thrown = std::max(what.thrown, 100);
    what.vectors[0].look.on = 0;
    voice(what, 9, -1);
    show(what, true, 2, true, false);
    if (what.team == 0) ended_ = -1;
    ends(2, what.index, true);
}

void Fight::throw_up(Thing& what, int lift, int how) {
    what.lift = lift;
    what.thrown = 100;
    if (how == 4) show(what, true, 2, true, false);
    else if (!what.attack) show(what, true, 26, true, false);
}

void Fight::throw_way(Thing& by, Thing& what, int how) {
    const Row b = by.now()->row, r = b.at(what.is_machine() ? 0xc6 : 0xd4);
    int way = None;
    const auto from = [&](const Thing& t) { way = angle(t.x, t.y, what.x, what.y); };
    switch (r.u8(1)) {
    case 1: from(by); break;
    case 2: way = by.heading; break;
    case 3: if (good(by.owner)) from(*by.owner); break;
    case 4: if (const Thing* m = machine(by.index)) from(*m); break;
    default: break;
    }
    auto& v = what.vectors[2];
    v.on = true;
    v.left = 0;
    v.speed.on = 3;
    v.speed.go((r.s16(6) + (r.u8(0) & 1 ? by.speed : 0)) * 256, r.s16(8) * 256, 0, r.s16(0xa));
    if (way != None) {
        v.turn.on = 2;
        v.turn.set(way * 256);
    }
    v.look.on = v.rise.on = 0;
    if (how != 4) return;
    what.hurt = r;
    what.stun = 1;
    if (what.is_machine()) {
        what.landing = -1;
        if (what.machine.bars < 0) return;
        if (what.z <= 0) {
            what.down = r.s8(3);
            what.stun_frame = 0;
            return;
        }
    }
    const int time = r.s8(3), least = b.u8(0xa1);
    int left = time - what.stun_less;
    if (time > least && left < least) left = least;
    if (what.is_machine()) left += what.machine.heat * left / FullHeat;
    left = std::max(left, 0);
    what.stun_less += what.is_machine() && !what.computer() ? time >> 2 : time >> 3;
    what.down += left;
    what.stun_frame = 0;
    what.landing = -1;
}

int Fight::throw_back(Thing& by, Thing& what) {
    const Row b = by.now()->row, r = b.at(0xc6);
    auto& c = what.machine;
    if (what.breaker <= 0 && c.bars >= 0) {
        if (b.u8(0x96) & 4 || b.s16(0x9a) >= 600) voice(what, 5, -1);
        else if (random(100) < b.s8(0xaa)) voice(what, 4, -1);
    }
    if (!what.attack) what.meets[4] = what.meets[5] = what.meets[6] = 1;
    if (!r.u8(1) && c.bars >= 0) return 2;
    int how = 2;
    if (what.breaker <= 0 && !c.protected_for && r.s8(3) > 0) how = 4;
    else if (what.down > 0 || c.bars < 0) how = 4;
    throw_way(by, what, how);
    if (what.breaker > 0) return how;
    what.floor = 0;
    what.thrown += r.s8(2);
    const auto stays_down = [&] {
        what.down = 0;
        what.stun = 0;
        show(what, true, 50, true, false);
        what.count = 0;
    };
    if (c.bars < 0) {
        if (c.posture != Down) {
            what.down = 127;
            posture(what, Stand);
            const int up = r.s8(0xc);
            throw_up(what, (what.z > 0 ? up : std::max(up, 2)) * 256, 4);
        } else if (r.s8(0xd) > 1) {
            what.down = 127;
            posture(what, Stand);
            throw_up(what, r.s8(0xd) * 256, how);
        } else {
            stays_down();
        }
        return how;
    }
    if (c.posture == Down) {
        what.count = 0;
        if (r.s8(0xd) > 0) {
            posture(what, Stand);
            throw_up(what, r.s8(0xd) * 256, how);
        } else {
            stays_down();
        }
        return how;
    }
    if (what.thrown < 100 && what.last_z <= 0 && what.z <= 0) {
        if (how == 4) show(what, true, 0, true, false);
        return how;
    }
    if (what.z > 0 || r.s8(0xc) > 0) throw_up(what, r.s8(0xc) * 256, how);
    if (what.last_z > 0 && !what.z) {
        what.z = 1;
        what.fz = 1 << 16;
    }
    return how;
}

int Fight::shot_back(Thing& by, Thing& what) {
    const Row r = by.now()->row.at(0xd4);
    if (!r.u8(1)) return 2;
    const int how = what.breaker <= 0 && r.s8(3) > 0 ? 4 : 2;
    throw_way(by, what, how);
    what.thrown += r.s8(2);
    if (what.thrown >= 100) {
        what.thrown = 100;
        what.lift = r.s8(0xc) * 256;
        what.vectors[0].look.on = 0;
    }
    return how;
}

void Fight::mark(Thing& by, const Thing& what) {
    const Row b = by.now()->row;
    if (what.is_machine() && b.u8(2) == 1) by.touches |= 2;
    if (!what.is_machine() && b.u8(4) == 1) by.touches |= 8;
}

void Fight::clash(Thing& a, Thing& b, int x, int y, int z) {
    effect(&a, 26, x, y, z);
    for (int i = 0; i < 5; ++i) effect(&a, 29, x, y, z);
    for (Thing* t : {&a, &b})
        if (t->is_machine() && t->blink != 5) blink(*t, 5);
    sound(a.is_machine() || b.is_machine() ? 43 : 44);
}

void Fight::blink(Thing& t, int how) {
    if (how == t.blink) how = -1;
    t.blink = how;
    auto& s = t.sprite;
    const auto add = [&](int value, int value2) { s.blit = 0x10000, s.value = value, s.value2 = value2; };
    switch (how) {
    case -1:
        s.blit = t.step_blit;
        s.value = t.step_value;
        break;
    case 0: add(random(16) + 15, 0); break;
    case 1: add(random(16) + 2575, 0); break;
    case 2: add(0, 30); break;
    case 3: add(2570, random(16) + 15); break;
    case 4: add(random(16) + 2575, random(16) + 15); break;
    case 5: s.blit = 0x200, s.value = random(8) + 48; break;
    default: break;
    }
}

} // namespace nexas::force
