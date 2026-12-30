// A machine on the net of BALDR FORCE: how it stands, walks, dashes and falls, what its player asks for, its heat and its end.
#include "fight.h"

#include <algorithm>
#include <cstdlib>

namespace nexas::force {

namespace {

constexpr int KeyWay[16] = {-1, 270, 90, -1, 180, 225, 135, 180, 0, 315, 45, 0, -1, 270, 90, -1}; // by up 1, down 2, left 4, right 8

} // namespace

// ---- What it shows ----

void Fight::show(Thing& m, bool force, int animation, bool again, bool loop) {
    if (!force && m.machine.attacking) return;
    m.animation = animation;
    m.sprite.play(animation, loop, again);
}

void Fight::remember(Thing& m, int animation, bool again, bool loop) {
    m.usual = animation;
    m.usual_again = again;
    m.usual_loops = loop;
}

void Fight::usual_show(Thing& m, int animation, bool again, bool loop) {
    remember(m, animation, again, loop);
    if (m.machine.attacking || m.stun || m.landing >= 0) return;
    show(m, false, animation, again, loop);
}

void Fight::usual_or_air(Thing& m, int animation, bool again, bool loop) {
    if (m.z <= 0) {
        usual_show(m, animation, again, loop);
        return;
    }
    remember(m, animation, again, loop);
    if (m.machine.attacking || m.stun || m.landing >= 0) return;
    show(m, false, m.z < m.last_z ? 27 : 26, again, loop);
}

// Which side of its way it looks to: 0 along it, 1 and 2 across, 3 back.
int Fight::quarter(const Thing& m) const {
    const int look = around((m.sprite.turn + 2) * 45), way = m.heading;
    const int d = std::abs(look - way);
    if (d <= 45 || d > 315) return 0;
    if (d <= 135) return look > way ? 2 : 1;
    if (d <= 225) return 3;
    return look <= way ? 2 : 1;
}

// ---- Its postures ----

void Fight::meets(Thing& m, std::array<uint8_t, 7> what) {
    if (!m.attack) m.meets = what;
}

void Fight::posture(Thing& m, int which) {
    auto& c = m.machine;
    if (c.posture == which) return;
    if (c.posture >= 0) hush(122);
    if (c.mind != Mind::Computer) c.walk_speed = which == Dash || which == Search ? 32 : which == Walk ? 16 : 0;
    c.posture = which;
    begin_posture(m);
}

void Fight::begin_posture(Thing& m) {
    auto& c = m.machine;
    auto& v = m.vectors[0];
    const auto walk = [&] {
        v.on = true;
        v.speed.on = 1;
        v.turn.on = 2;
        v.look.on = 2;
        v.look.step = 7680;
        v.rise.on = 0;
    };
    const auto still = [&] {
        v.on = false;
        v.speed.set(0);
        v.turn.on = v.look.on = v.rise.on = 0;
    };
    switch (c.posture) {
    case Stand: // 0x419170
        c.way = 0;
        meets(m, {2, 2, 0, 1, 2, 2, 2});
        v.on = true;
        v.speed.set(0);
        v.turn.on = 0;
        v.look.on = 2;
        v.look.step = 7680;
        v.rise.on = 0;
        m.vectors[5].on = false;
        usual_or_air(m, 6, true, true);
        break;
    case Walk: // 0x419640
        m.count = 0;
        c.way = 0;
        meets(m, {2, 2, 0, 1, 2, 2, 2});
        walk();
        v.speed.to = c.walk_speed * 256;
        v.speed.offset = 0;
        v.speed.step = 0;
        v.turn.now = v.turn.to;
        v.turn.step = 0;
        usual_or_air(m, 7, true, false);
        break;
    case Dash: { // 0x4198f0
        m.count = c.mind == Mind::Player || c.mind == Mind::Computer ? 5 : 0;
        c.way = 1;
        meets(m, {1, 1, 0, 1, 2, 2, 2});
        walk();
        v.turn.now = v.turn.to;
        v.turn.step = 3840;
        const bool air = m.z > 0;
        if (air) {
            v.speed.to = c.walk_speed * 256;
            v.speed.offset = v.speed.step = 0;
        } else {
            v.speed.go(c.walk_speed * 512, c.walk_speed * 256, 0, 512);
        }
        if (!c.attacking && air) {
            m.lift = 0;
            v.rise.on = 1;
            v.rise.set(112);
            m.count2 = 20;
        }
        const int base = air ? 11 + 24 : 11;
        const int q = quarter(m);
        usual_show(m, base + q * 3 + (m.count <= 0 ? 1 : 0), true, true);
        sound(c.sound_dash);
        break;
    }
    case Brake: { // 0x419b70
        c.way = 0;
        meets(m, {1, 1, 0, 1, 2, 2, 2});
        v.on = true;
        v.speed.on = 1;
        v.speed.to = 0;
        v.speed.offset = 0;
        v.speed.step = -2048;
        v.turn.on = 2;
        v.turn.step = 0;
        v.look.on = 2;
        v.look.step = 7680;
        v.rise.on = 0;
        usual_show(m, (m.z > 0 ? 37 : 13) + quarter(m) * 3, true, true);
        sound(c.sound_brake);
        break;
    }
    case Search: { // 0x419cd0: at the enemy
        c.way = 2;
        meets(m, {1, 1, 0, 1, 2, 2, 2});
        auto& s = m.vectors[5];
        s.on = true;
        s.left = 0;
        s.speed.on = 1;
        s.turn.on = 2;
        s.look.on = 0;
        const int fast = c.walk_speed * 256;
        if (c.mind == Mind::Computer) {
            s.speed.go(fast, fast, 0, 1024);
            m.count = -1;
        } else {
            if (m.z <= 0) {
                const Thing* e = m.targets[1].who;
                s.turn.set(good(e) ? angle(m.x, m.y, e->x, e->y) * 256 : v.look.to);
                s.speed.go(fast, fast, 0, 1024);
            } else {
                s.speed.to = 0;
                s.speed.offset = 0;
                s.speed.step = -4096;
            }
            if (!c.attacking && m.z > 0) {
                s.rise.on = 1;
                s.rise.set(-1024);
            } else {
                s.rise.on = 0;
                usual_or_air(m, 24, true, true);
            }
            m.count = 6;
        }
        v.speed.set(0);
        sound(c.sound_search);
        break;
    }
    case Jump: // 0x419f60
        meets(m, {2, 2, 0, 1, 2, 2, 2});
        walk();
        m.lift = 1536;
        if (m.z <= 0)
            for (int i = 0; i < 8; ++i) effect(&m, 2, m.x, m.y, 0);
        usual_or_air(m, 26, true, false);
        break;
    case Down: // 0x41a010
        c.way = 3;
        m.count = 0;
        m.stun = m.stun_less = 0;
        m.lift = 0;
        meets(m, {1, 1, 0, 1, 1, 1, 1});
        still();
        m.vectors[2].speed.step *= 4;
        usual_or_air(m, 4, true, false);
        if (c.bars < 0 && m.team == 1) hurry_coming();
        break;
    case Rise: // 0x41a100
        c.way = 3;
        meets(m, {1, 1, 0, 1, 1, 1, 1});
        still();
        m.vectors[2].on = false;
        usual_or_air(m, 5, true, false);
        if (c.mind == Mind::Computer) clear_mind(m);
        if (random(3)) voice(m, 6, -1);
        c.combo_less = 0;
        break;
    case ComeIn: // 0x41a1d0
        c.way = 4;
        meets(m, {0, 0, 0, 0, 0, 0, 0});
        v.on = true;
        m.animation = 2;
        m.sprite.play(2, false, true);
        m.sprite.runs = false;
        m.sprite.blit = 128;
        m.sprite.value = 0;
        m.sprite.width = 64;
        m.sprite.height = 512;
        m.count2 = 0;
        m.count = 1;
        break;
    case Leave: // 0x41a470
    case LeaveSlowly:
        c.way = 4;
        meets(m, {0, 0, 0, 0, 0, 0, 0});
        still();
        m.animation = 2;
        m.sprite.play(2, false, true);
        m.sprite.runs = false;
        m.sprite.blit = 128;
        m.sprite.value = 32;
        m.count = 0;
        break;
    default: break;
    }
}

void Fight::step_posture(Thing& m) {
    auto& c = m.machine;
    auto& v = m.vectors[0];
    const auto falls = [&] {
        if (m.animation == 26 && m.z < m.last_z) {
            usual_show(m, 27, true, true);
        }
    };
    switch (c.posture) {
    case Stand: // 0x419210
        if (!land_or_hurt(m)) return;
        if (m.z <= 0) {
            heat(m, -8);
            return;
        }
        if (m.animation == 6) show(m, false, 26, true, false);
        if (m.animation == 26 && m.z < m.last_z) show(m, false, 27, true, true);
        heat(m, -4);
        return;
    case Walk: // 0x419700
        if (!land_or_hurt(m)) return;
        if (m.z > 0) {
            falls();
            v.speed.to = c.walk_speed * 256;
            heat(m, -4);
            return;
        }
        if (!c.walk_kind) {
            if (!m.sprite.runs) {
                if (++m.count > 3) m.count = 0;
                usual_show(m, m.count + 7, true, false);
                if (m.count == 1 || m.count == 3) {
                    steps_dust(m);
                    shake(m.x, m.y, 0, 4);
                    sound(c.sound_walk);
                }
            }
            v.speed.to = m.count == 1 || m.count == 3 ? 0 : c.walk_speed * 256;
        } else if (!m.sprite.runs) {
            if (++m.count > 3) m.count = 0;
            usual_show(m, m.count + 7, true, false);
            steps_dust(m);
            shake(m.x, m.y, 0, 2);
            sound(c.sound_walk);
        }
        heat(m, -6);
        return;
    case Dash: { // 0x419a60
        --m.count;
        --m.count2;
        if (!land_or_hurt(m)) return;
        int base = 11;
        if (m.z <= 0) {
            heat(m, -2);
        } else {
            if (m.attack) v.rise.on = 0;
            else if (!m.count) v.rise.on = 1;
            if (m.count2 > 0) {
                base = 35;
            } else {
                v.rise.on = 0;
                base = 35;
                heat(m, 0);
            }
        }
        const int want = base + quarter(m) * 3 + (m.count <= 0 ? 1 : 0);
        if (m.animation != want) usual_show(m, want, true, true);
        if (m.count <= 0 && c.mind != Mind::Computer) sound(c.sound_run, true);
        return;
    }
    case Brake: { // 0x419c30
        if (!land_or_hurt(m)) return;
        if (m.z > 0) falls();
        heat(m, -4);
        const int want = (m.z > 0 ? 37 : 13) + quarter(m) * 3;
        if (m.animation != want) usual_show(m, want, true, true);
        return;
    }
    case Search: { // 0x419e60
        if (m.count > 0) --m.count;
        if (!land_or_hurt(m)) return;
        auto& s = m.vectors[5];
        if (m.z <= 0) {
            if (const auto* b = m.now()) {
                s.speed.to = 0;
                s.speed.offset = 0;
                s.speed.step = (b->row.s8(0x34) * 256) * (s.speed.step <= 0 ? -1 : 1);
            } else if (!m.count) {
                usual_show(m, 25, true, false);
                s.speed.to = 0;
                s.speed.offset = 0;
            }
        } else {
            falls();
        }
        heat(m, -4);
        effect(&m, 0, m.x, m.y - 1, m.z - 1);
        return;
    }
    case Down:
    case Rise: heat(m, -20); return;
    case ComeIn: // 0x41a2e0
        switch (m.count) {
        case 0:
            if (!random(4) || ++m.count2 > 12) m.count = 1;
            break;
        case 1:
            m.sprite.shown = true;
            sound(77);
            m.count = 2;
            break;
        case 2:
            m.sprite.width += 48;
            m.sprite.height -= 64;
            m.sprite.value += 8;
            if (m.sprite.width < 256) break;
            m.sprite.width = m.sprite.height = 256;
            sound(85);
            m.sprite.blit = 512;
            m.sprite.value = 61;
            for (int i = 0; i < 8; ++i) effect(&m, 21, m.x, m.y + 32, m.z + 32);
            shake(m.x, m.y - m.z, 0, 8);
            m.count = 3;
            break;
        case 3:
            m.sprite.value -= 6;
            if (m.sprite.value > 31) break;
            m.sprite.blit = 0;
            m.sprite.value = 0;
            usual_or_air(m, 6, true, true);
            m.count = 4;
            break;
        default:
            if (m.z <= 0) posture(m, Stand);
        }
        return;
    case Leave: // 0x41a540
    case LeaveSlowly:
        if (!m.count) {
            sound(77);
            shake(m.x, m.y - m.z, 1, 8);
            m.count = 1;
            return;
        }
        effect(&m, 21, m.x, m.y + 32, m.z + 32);
        m.sprite.width = std::max(0, m.sprite.width - 48);
        m.sprite.height += 64;
        m.sprite.value -= 8;
        if (m.sprite.value > 0) return;
        sound(85);
        posture(m, Stand);
        m.sprite.shown = false;
        m.sprite.blit = m.sprite.value = 0;
        m.sprite.width = m.sprite.height = 256;
        return;
    default: return;
    }
}

int Fight::land_or_hurt(Thing& m) {
    const int r = show_hurt(m);
    return r == 1 ? show_landing(m) : r;
}

int Fight::show_landing(Thing& m) {
    if (m.landing < 0) return 1;
    if (m.sprite.runs) return 0;
    if (m.animation <= 31) {
        if (m.animation < m.landing + 28) {
            show(m, false, m.animation + 1, true, false);
            m.sprite.left = m.animation >= m.landing + 28 ? m.landing_time * 2 : 0;
        } else {
            show(m, false, m.landing == 0 ? 34 : m.landing == 1 ? 33 : 32, true, false);
        }
        return 0;
    }
    if (m.animation != 34) {
        show(m, false, m.animation + 1, true, false);
        m.sprite.left = m.landing_time;
        return 0;
    }
    m.landing = -1;
    usual_or_air(m, m.usual, m.usual_again, m.usual_loops);
    return 2;
}

int Fight::show_hurt(Thing& m) {
    auto& v = m.vectors[0];
    if (!m.stun) {
        v.on = true;
        if (!m.attack) m.meets[4] = m.meets[5] = m.meets[6] = 2;
        return 1;
    }
    v.on = false;
    if (--m.down < 0) {
        m.down = 0;
        int f = m.stun_frame;
        if (f <= 0) f = 0;
        else if (f < 3) f = --m.stun_frame;
        else f = ++m.stun_frame > 7 ? 0 : m.stun_frame;
        if (f > 0) {
            m.sprite.hold(2, f);
            return 0;
        }
        m.stun = 0;
        usual_or_air(m, m.usual, m.usual_again, m.usual_loops);
        return 2;
    }
    if (m.z <= 0) {
        show(m, false, 1, true, false);
        heat(m, -6);
        return 0;
    }
    m.sprite.runs = false;
    const int up = m.z - m.last_z;
    const int f = up > 16 ? 0 : up > 4 ? 1 : std::min(4, (std::abs(up) >> 4) + 2);
    if (m.stun_frame < f) m.sprite.hold(2, ++m.stun_frame);
    heat(m, 1);
    return 0;
}

bool Fight::land(Thing& m) {
    if (m.last_z <= 0 || m.z > 0 || m.lift > 0) return false;
    m.vectors[1].on = true;
    m.vectors[2].rise.on = 0;
    const int by = std::abs(m.lift);
    sound(m.stun ? m.machine.sound_land : by >= 1500 ? 41 : 40);
    shake(m.x, m.y, 0, 2 * (by >> 10) + 4);
    dust(m, m.x, m.y, -1);
    if (m.stun) {
        posture(m, Down);
        return true;
    }
    m.machine.combo_less = 0;
    if (m.machine.attacking) m.lift = 0;
    else landing_show(m);
    return true;
}

void Fight::landing_show(Thing& m) {
    auto& look = m.vectors[0].look;
    look.on = 2;
    look.go(m.facing * 256, m.facing * 256, 0, 2560);
    m.landing_time = std::abs(m.lift) >> 10;
    m.landing = std::min(3, m.landing_time);
    m.lift = 0;
    show(m, false, 28, true, false);
    m.sprite.left = m.landing > 0 ? 0 : m.landing_time;
}

// ---- What its player asks for ----

bool Fight::flow(Thing& m, int degrees) {
    land(m);
    auto& c = m.machine;
    switch (c.posture) {
    case Stand:
        if (degrees >= 0) posture(m, Walk);
        break;
    case Walk:
        if (degrees < 0) posture(m, Stand);
        break;
    case Dash:
        if (degrees < 0) posture(m, Brake);
        break;
    case Brake:
        if (m.vectors[0].speed.now <= 0) posture(m, Stand);
        break;
    case Search:
        if (!(keys_ & DashKey)) posture(m, Stand);
        else if (m.z <= 0 && !m.attack && !m.vectors[5].speed.now) posture(m, Brake);
        break;
    case Down:
        if (m.speed != m.last_speed || ++m.count < 20) break;
        if (c.bars < 0 && !ends(3, m.index, true)) {
            die(m, false);
            return false;
        }
        posture(m, Rise);
        break;
    case Rise:
        if (m.sprite.runs) break;
        m.vectors[0].on = true;
        posture(m, Stand);
        m.down = m.thrown = 0;
        follow(3, &m, m.targets[1].who, None);
        c.protected_for = 32;
        break;
    default: break;
    }
    return true;
}

void Fight::pick_enemy(Thing& m) {
    if (m.machine.crash || m.nearest < 0) return;
    Thing* e = machine(m.nearest);
    if (m.targets[1].who != e && &m == machine(0)) follow(3, &m, e, None);
    m.targets[1].who = m.targets[2].who = e;
}

void Fight::aim(Thing& m) {
    auto& look = m.vectors[0].look;
    const Thing* e = m.targets[1].who;
    if (look.on && good(e)) look.to = angle(m.x, m.y, e->x, e->y) * 256;
    for (auto& t : m.targets)
        if (good(t.who)) {
            t.x = t.who->x, t.y = t.who->y, t.z = t.who->z;
            t.dx = t.x - m.x, t.dy = t.y - m.y, t.dz = t.z - m.z;
        }
}

int Fight::first_row(const Thing& m, int number) const { // where its three levels begin
    const auto it = units_.find(m.character);
    if (it == units_.end() || !it->second.attacks || number < 0) return number;
    const auto& all = it->second.attacks->attacks;
    if (number >= static_cast<int>(all.size())) return number;
    return all[number].row.s8(0x28) == 1 ? number : number - number % 3;
}

int Fight::weapon_number(const Thing& m, int slot) const {
    if (slot < 0 || slot > 12) return -1;
    const int n = arms.now()[slot];
    if (n < 0) return -1;
    if (m.machine.weapon_level >= 0) return n + m.machine.weapon_level;
    return n + arms.level(n);
}

// 0x4180d0: which of its weapons, by the button and how it stands. 1 done, 0 nothing, -1 refused.
int Fight::attack_keys(Thing& m, bool queue) {
    auto& c = m.machine;
    if (!good(m.targets[1].who) || m.stun || c.way == 3 || m.alone) return 0;
    if (!(keys_new_ & 0x70)) return 0;
    const unsigned keys = keys_new_ | keys_past_[0] | keys_past_[1];
    int slot = -1;
    if ((keys & 0x70) == 0x70) {
        if (c.crash) return -1;
        if (c.gauge < FullGauge) return -1;
        slot = 12;
    } else {
        if (queue && c.queued >= 0) return -1;
        if (c.combo && !c.cancel && c.heat >= FullHeat) return -1;
        if (c.combo && !c.cancel) return -1;
        const Thing* e = m.targets[1].who;
        const int64_t dx = e->x - m.x, dy = e->y - m.y;
        int row = dx * dx + dy * dy > 10000 ? 1 : 0;
        if (c.posture == Search && !m.attack) row = 2;
        else if (c.posture == Dash) row = 3;
        const int button = keys & AttackA ? 0 : keys & AttackB ? 1 : 2;
        slot = row * 3 + button;
        if (c.used[slot]) { // each once in a combo: the next stance's then
            while (row < 4 && c.used[row * 3 + button]) ++row;
            if (row > 3) return -1;
            slot = row * 3 + button;
        }
    }
    const int number = weapon_number(m, slot);
    if (number < 0) return -1;
    used_attack(m, slot, number);
    c.last_slot = slot;
    if (queue && slot != 12) {
        c.queued = slot;
        return 1;
    }
    start_attack(m, number);
    m.slot = slot;
    c.queued = -1;
    return 1;
}

bool Fight::dash_keys(Thing& m) {
    auto& c = m.machine;
    if (m.stun || c.way == 3) return false;
    if (m.attack && m.attack->row.s8(0x28) == 1) return false;
    if (c.combo && !c.cancel) return false;
    if (keys_new_ & DashKey && c.posture != Search) {
        posture(m, Search);
        if (c.attacking) stop_attack(m);
        return true;
    }
    const unsigned now = keys_ & 15;
    if (!now || keys_past_[0] & 15) return false;
    for (int i = 1; i < 7; ++i) {
        const unsigned k = keys_past_[i] & 15;
        if (k == now) {
            posture(m, Dash);
            return true;
        }
        if (k) return false;
    }
    return false;
}

void Fight::used_attack(Thing& m, int slot, int number) {
    auto& c = m.machine;
    c.used[slot] = true;
    ++c.times[slot];
    if (&m == machine(0) && m.character == 0 && m.attacks && number >= 0 && number < static_cast<int>(m.attacks->attacks.size()))
        arms.used(arms.now()[slot], m.attacks->attacks[number].row.s16(0x30), c.times[slot], c.combo_count);
}

void Fight::end_combo(Thing& m) {
    auto& c = m.machine;
    if (!c.combo || !c.heat) return;
    const Thing* e = m.targets[1].who;
    if (!c.combo_end) {
        if (good(e) && (m.attack || e->stun || e->machine.posture == Down)) return;
        c.combo_end = 10;
        return;
    }
    if (--c.combo_end <= 0 || (good(e) && e->machine.posture == Down)) combo_over(m);
}

void Fight::combo_over(Thing& m) {
    auto& c = m.machine;
    c.combo = false;
    c.combo_end = 0;
    c.crash = false;
    if (c.mind != Mind::Computer) c.used.fill(false);
}

void Fight::think_player(Thing& m) { // 0x418820
    auto& c = m.machine;
    if (dying(m)) return;
    pick_enemy(m);
    if (c.attacking) step_attack(m);
    else aim(m);
    if (!m.alive) return;
    const int way = KeyWay[keys_ & 15];
    if (way >= 0) m.vectors[0].turn.to = way * 256;
    dash_keys(m);
    if (!flow(m, way)) return;
    end_combo(m);
    if (c.protected_for > 0) --c.protected_for;
    if (c.queued < 0) {
        if (attack_keys(m, false) < 0) sound(5);
        return;
    }
    const int slot = c.queued;
    start_attack(m, weapon_number(m, slot));
    m.slot = slot;
    c.queued = -1;
}

void Fight::think(Thing& m) {
    auto& c = m.machine;
    if (c.acting || show_.on || (practice_ && m.index != 0)) {
        if (c.protected_for > 0) --c.protected_for;
        if (dying(m)) return;
        if (c.acting) step_acts(m);
        if (!m.alive) return;
        if (c.attacking) step_attack(m);
        else aim(m);
        land(m);
        if (c.posture == Rise && !m.sprite.runs) {
            m.vectors[0].on = true;
            posture(m, Stand);
            m.down = m.thrown = 0;
        } else if (c.posture == Down && m.speed == m.last_speed && ++m.count >= 20) {
            posture(m, Rise);
        }
        return;
    }
    if (!fighting_) return;
    if (c.mind == Mind::Player) {
        think_player(m);
        return;
    }
    if (dying(m)) return; // 0x418e40
    pick_enemy(m);
    if (c.attacking) step_attack(m);
    else aim(m);
    if (!m.alive) return;
    land(m);
    if (c.posture == Brake) {
        if (m.vectors[0].speed.now <= 0) posture(m, Stand);
    } else if (c.posture == Down || c.posture == Rise) {
        if (!flow(m, -1)) return;
    }
    end_combo(m);
    if (c.protected_for > 0) --c.protected_for;
    think_computer(m);
}

void Fight::look(Thing& m) { // 0x41a6a0
    if (!m.machine.attacking && !m.stun) m.sprite.turn = eighth(around(m.facing));
}

// ---- Its heat, its gauge, its end ----

int Fight::heat_of(const Thing& m, int number) const {
    const auto it = units_.find(m.character);
    if (it == units_.end() || !it->second.attacks || number < 0 || number >= static_cast<int>(it->second.attacks->attacks.size())) return 0;
    const Row a = it->second.attacks->attacks[number].row;
    const int full = a.s16(0x2a);
    int h = a.s8(0x29) == 0 ? full * m.machine.heating / 100 : a.s8(0x29) == 1 ? full * m.machine.heating_special / 100 : 0;
    if (m.machine.mind != Mind::Computer)
        if (const int place = Arms::place(number); Arms::known(place)) h = Arms::cooler(h, arms.rows[place].relief);
    return std::min(h, FullHeat);
}

int Fight::heat(Thing& m, int more) { // 0x41ae50: 1 it has cooled, 2 it is full
    auto& c = m.machine;
    if (c.combo && more < 0) return -1;
    c.heat += more;
    if (c.heat <= 0) {
        c.heat = 0;
        c.combo_count = 0;
        m.stun_less = 0;
        if (practice_ && m.index == 0) refill();
        return 1;
    }
    if (c.heat >= FullHeat) {
        c.heat = FullHeat;
        return 2;
    }
    return 0;
}

bool Fight::gauge(Thing& m, int more) {
    auto& c = m.machine;
    const bool was = c.gauge >= FullGauge;
    c.gauge = std::min(FullGauge, c.gauge + more);
    if (was || c.gauge < FullGauge) return false;
    if (&m == machine(0)) sound(7);
    return true;
}

bool Fight::dying(Thing& m) {
    if (!m.machine.dies_in || --m.machine.dies_in > 0) return false;
    if (m.team == 1) hurry_coming();
    die(m, true);
    return true;
}

// 0x41b2f0: what the force crash fells bursts after a while: 2 a small one, 1 another.
int Fight::stepped_on(Thing& by, Thing& m) {
    const auto* b = by.now();
    if (by.attack_kind != 1 || !b) return 0;
    const Row how = b->row.at(m.is_machine() ? 0xc6 : 0xd4);
    const auto later = [&](int in) {
        if (in > 0 && ends(3, m.index, false) != 1) m.machine.dies_in = in;
    };
    if (machine_info(m.character).size == 1) {
        later(how.s8(0xb) + 2);
        return 2;
    }
    const int in = b->row.s16(0xa6);
    if (!in) return 0;
    later(in);
    return 1;
}

void Fight::die(Thing& m, bool quiet) { // 0x41af70
    const auto& info = machine_info(m.character);
    if (info.small) {
        effect(&m, 37, m.x, m.y, m.z);
        sound(46);
    } else {
        effect(&m, quiet ? 36 : 24, m.x, m.y, m.z);
        sound(49);
    }
    Thing* player = machine(0);
    if (player) {
        if (quiet && info.size != 1) {
            shake(m.x, m.y - m.z, 0, 64);
            zoom(512, 460, 8, 16);
            sound(47);
        } else {
            shake(m.x, m.y - m.z, 1, 64);
            zoom(384, 256, 4, 4);
        }
        if (&m == player) {
            shake(m.x, m.y - m.z, 8, 64);
            follow(1, nullptr, nullptr, None);
            look_.to_x = m.x;
            look_.to_y = m.y - m.z;
            zoom(512, 460, 1, 8);
        } else if (m.team != player->team) {
            award(m, (info.worth << 4) * ((quiet ? 40 : 15) + (m.team ? 0 : 30)) / 100);
        }
    }
    if (m.index >= 0 && m.index < 32 && m.team == 1) ++killed_;
    const int index = m.index;
    remove(m);
    ends(4, index, true);
    if (player && player != &m && enemies_left()) return;
    if (player && m.team != player->team) award(m, 1200);
    end_wait_ = 40;
}

void Fight::forget(Thing& m) { // nobody looks at it any more
    for (Thing* o : machines_)
        if (o && o != &m && o->targets[1].who == &m)
            for (auto& t : o->targets) t = {};
}

// ---- How it begins ----

void Fight::set_up(Thing& m, bool all) { // 0x41b580
    auto& c = m.machine;
    const auto& info = machine_info(m.character);
    const auto it = units_.find(m.character);
    const MindFile* mind = it != units_.end() && it->second.mind ? &*it->second.mind : nullptr;
    if (c.mind != Mind::Computer && c.mind != Mind::Follows && c.mind != Mind::Follows2) mind = nullptr;
    if (!mind) {
        if (all) {
            c.life = BarLife;
            c.bars = c.all_bars = 2;
        }
        c.defence = 0;
        c.breaker = 300;
        c.power = c.power_special = 10;
        c.heating = c.heating_special = 100;
        c.walk_kind = 0;
        c.sound_walk = 40, c.sound_dash = 121, c.sound_run = 122, c.sound_brake = 123, c.sound_search = 124, c.sound_land = 41;
    } else {
        const Row h = mind->head;
        clear_mind(m);
        if (all) {
            c.all_bars = m.character == 0 ? 2 : std::clamp(h.s16(0) + h.s16(2) * c.level, 0, 7);
            c.life = BarLife;
            c.bars = c.all_bars;
        }
        if (info.small) c.life /= 2;
        c.defence = h.s16(0x8) + h.s16(0xa) * c.level;
        c.breaker = h.s16(0x4) + h.s16(0x6) * c.level;
        c.power = std::min(20, h.s16(0xc) + h.s16(0xe) * c.level);
        c.heating = std::max(0, h.s16(0x10) - h.s16(0x12) * c.level);
        c.power_special = std::min(20, h.s16(0x14) + h.s16(0x16) * c.level);
        c.heating_special = std::max(0, h.s16(0x18) - h.s16(0x1a) * c.level);
        c.walk_kind = h.s8(0x20);
        c.sound_walk = h.s16(0x22), c.sound_dash = h.s16(0x24), c.sound_run = h.s16(0x26);
        c.sound_brake = h.s16(0x28), c.sound_search = h.s16(0x2a), c.sound_land = h.s16(0x2c);
    }
    c.heat = 0;
    c.combo_count = 0;
    c.last_slot = c.queued = -1;
}

void Fight::reset(Thing& m, bool all) { // 0x41b8a0
    stop_attack(m);
    m.z = m.last_z = 0;
    m.fz = 0;
    m.sprite.z = 0;
    m.animation = 6;
    remember(m, 6, true, true);
    m.sprite.play(6, true, true);
    m.lift = m.floor = m.down = m.thrown = m.stun = m.stun_less = m.stun_frame = 0;
    m.landing = -1;
    m.touches = 0;
    m.hits = m.shot_hits = m.hit_wait = m.breaker = m.stopped = 0;
    m.side_x = m.side_y = 1;
    m.sight = -1;
    if (m.blink >= 0 || m.blink_frame) blink(m, -1);
    m.blink_frame = 0;
    m.alone = false;
    for (auto& t : m.targets) t = {};
    for (auto& v : m.vectors) v = {};
    rest(m);
    auto& c = m.machine;
    c.attacking = c.combo = c.crash = false;
    c.cancel = true;
    c.weapon_level = -1;
    c.way = c.combo_end = c.protected_for = 0;
    c.used.fill(false);
    c.hits.fill(0);
    c.damage.fill(0);
    c.times.fill(0);
    c.combo_hits = c.combo_damage = c.combo_less = c.dies_in = 0;
    c.acts.clear();
    c.acting = false;
    set_up(m, all);
    c.posture = -1;
    posture(m, Stand);
}

Thing* Fight::add_machine(int team, int slot, int character, int level, int mind, int x, int y, int z) {
    if (slot < 0 || slot >= 32 || character < 0 || character >= Machines) return nullptr;
    if (machines_[slot]) return nullptr;
    Unit& u = unit(character);
    if (!u.sprite) return nullptr;
    Thing& m = add(Kind::Machine);
    machines_[slot] = &m;
    m.index = slot;
    m.team = team;
    m.character = character;
    m.sprite.file = &*u.sprite;
    m.sprite.play(6, true, true);
    m.attacks = u.attacks ? &*u.attacks : nullptr;
    auto& c = m.machine;
    c.mind = mind >= 0 && mind <= 4 ? static_cast<Mind>(mind) : Mind::Computer;
    c.level = level >= 0 ? level : std::max(0, (difficulty ? difficulty() : 1) - level - 1);
    c.height = machine_info(character).flies;
    rest(m);
    set_up(m, true);
    place(m, x, y, z);
    first_sizes(m);
    face(m, 90);
    m.vectors[0].turn.set(90 * 256);
    m.sprite.turn = eighth(90);
    posture(m, Stand);
    if (z > 0) show(m, false, 26, true, false);
    return &m;
}

} // namespace nexas::force
