// The mind of the computer in BALDR FORCE's fights, by the rows of a machine's .cpu: how it moves, what it answers an attack with,
// and its rows of attacks. A row says when it may be taken, how likely it is, and how much more so with each level.
#include "fight.h"

#include <algorithm>
#include <cstdlib>

namespace nexas::force {

const MindFile* Fight::mind_of(const Thing& m) const {
    const auto it = units_.find(m.character);
    return it != units_.end() && it->second.mind ? &*it->second.mind : nullptr;
}

void Fight::clear_mind(Thing& m) { m.machine.cpu = {}; }

int Fight::choose(const std::vector<std::pair<int, int>>& chances) {
    std::vector<std::pair<int, int>> left;
    for (const auto& c : chances)
        if (c.second > random(1000)) left.push_back(c);
    if (left.empty()) return -1;
    while (left.size() > 1 && std::count_if(left.begin(), left.end(), [](const auto& c) { return c.second >= 1000; }) > 1)
        for (auto& c : left) c.second >>= 1;
    for (int tries = 0; left.size() > 1 && tries < 200; ++tries) {
        int one = -1, many = 0;
        for (const auto& c : left)
            if (c.second > random(1000)) one = c.first, ++many;
        if (many == 1) return one;
    }
    return left[random(static_cast<int>(left.size()))].first;
}

// Each bit is a state in which it may not be.
bool Fight::state_free(Thing& m, int mask, bool now) {
    const auto& c = m.machine;
    const bool ground = m.z == 0, well = !m.stun;
    const auto stands = [&](int kind) {
        switch (kind) {
        case 0: return c.posture == Stand;
        case 1: return c.posture == Walk;
        case 2: return c.posture == Dash || c.posture == Brake;
        default: return c.posture == Search;
        }
    };
    for (int i = 0; i < 26; ++i) {
        if (!(mask >> i & 1)) continue;
        if (!now && i < 8 && c.cpu.left <= 0 && (mask & 255) == 255) continue;
        bool is = false;
        switch (i) {
        case 0: case 1: case 2: case 3: is = ground && well && stands(i); break;
        case 4: case 5: case 6: case 7: is = !ground && well && stands(i - 4); break;
        case 8: is = ground && !well; break;
        case 9: is = !ground && !well; break;
        case 10: is = c.posture == Down; break;
        case 11: is = c.posture == Rise; break;
        case 16: is = c.heat == 0; break;
        case 17: is = m.attack != nullptr; break;
        case 18: is = m.attack && m.attack_kind == 1; break;
        case 19: is = c.combo && c.heat && c.heat < FullHeat; break;
        case 20: is = c.heat == FullHeat; break;
        case 21: is = !c.combo && c.heat; break;
        case 24: is = !sees(m); break;
        case 25: is = sees(m); break;
        default: break;
        }
        if (is) return false;
    }
    return true;
}

bool Fight::fits(Thing& m, const Row& when, int rank, bool now) {
    if (when.s8(0) > rank || m.machine.level < when.s8(1) || m.machine.bars >= when.s32(4)) return false;
    const Target& t = m.targets[1];
    const int64_t dx = t.x - m.x, dy = t.y - m.y, far = dx * dx + dy * dy;
    const int64_t least = when.s32(8), most = when.s32(0xc);
    if (least * least > far || most * most < far) return false;
    if (good(t.who)) {
        const int middle = (m.tall >> 1) + m.z;
        if (when.s32(0x10) + middle > t.who->tall + t.z || when.s32(0x14) + middle < t.z - m.deep) return false;
    }
    return state_free(m, when.s32(0x18), now) && (!good(t.who) || state_free(*t.who, when.s32(0x1c), now));
}

// ---- How it moves ----

int Fight::choose_move(Thing& m) {
    const auto& all = mind_of(m)->moves;
    const auto& cpu = m.machine.cpu;
    const int rank = cpu.state == 2 && cpu.move >= 0 ? all[cpu.move].s8(0x38) : 999;
    std::vector<std::pair<int, int>> chances;
    for (int i = 0; i < static_cast<int>(all.size()); ++i)
        if (i != cpu.move && fits(m, all[i].at(0x38), rank, false))
            chances.push_back({i, (m.machine.level - all[i].s8(0x39)) * all[i].s16(0x5a) + all[i].s16(0x58)});
    return choose(chances);
}

void Fight::aim_move(Thing& m, const Row& move, bool turn) {
    auto& cpu = m.machine.cpu;
    int x = m.x + cpu.dx, y = m.y + cpu.dy, z = m.z + cpu.dz;
    if (!move.u8(3)) { // it strolls about
        x = m.x + 100 * cosine(cpu.angle) / 65536;
        y = m.y + 100 * sine(cpu.angle) / 65536;
        cpu.angle = around(cpu.angle + cpu.turn);
        cpu.turn += 2 - random(5);
        if (std::abs(cpu.turn) >= 8) cpu.turn = 0;
    } else if (good(cpu.target)) {
        x = cpu.target->x, y = cpu.target->y, z = cpu.target->z;
    }
    if (turn && move.u8(8) == 1) { // to its side
        const double c = cosine(cpu.side) / 65536.0, s = sine(cpu.side) / 65536.0, dx = x - m.x, dy = y - m.y;
        x = m.x + static_cast<int>(dx * c - dy * s);
        y = m.y + static_cast<int>(dx * s + dy * c);
    }
    cpu.dx = x - m.x;
    cpu.dy = y - m.y;
    cpu.dz = z - m.z;
}

void Fight::head_move(Thing& m, const Row& move) {
    auto& cpu = m.machine.cpu;
    auto& turn = m.vectors[0].turn;
    const int x = m.x + cpu.dx, y = m.y + cpu.dy;
    if (move.u8(0x28) != 1 || clear_line(m.x, m.y, x, y, 0)) {
        turn.to = angle(m.x, m.y, x, y) * 256;
        return;
    }
    if (clear_way(m, 0, m.look_ahead) < 0) {
        if (m.look_ahead < 300) m.look_ahead += 20;
        return;
    }
    const auto open = [&](int way) {
        return clear_line(m.x, m.y, m.x + static_cast<int>(static_cast<int64_t>(cosine(way)) * m.look_ahead >> 16),
                          m.y + static_cast<int>(static_cast<int64_t>(sine(way)) * m.look_ahead >> 16), 0);
    };
    for (int by = 15; by <= 180; by += 15) {
        const int one = around(m.heading - by), other = around(m.heading + by);
        if (open(one)) turn.to = one * 256;
        else if (open(other)) turn.to = other * 256;
        else continue;
        break;
    }
    m.look_ahead = std::max(0, m.look_ahead - 100);
    if (!m.look_ahead) turn.now = turn.to;
}

void Fight::begin_move(Thing& m, int number) {
    const Row move = mind_of(m)->moves[number];
    auto& c = m.machine;
    auto& cpu = c.cpu;
    cpu.move = number;
    cpu.left = move.s16(0x32);
    if (!move.u8(3)) {
        cpu.target = nullptr;
        cpu.angle = random(360);
        cpu.turn = 16 - random(33);
    } else {
        cpu.target = m.targets[1].who;
    }
    if (move.u8(8) == 1) cpu.side = move.u8(0) & 8 && random(2) ? -move.s32(0xc) : move.s32(0xc);
    aim_move(m, move, true);
    c.walk_speed = move.s16(0x14);
    head_move(m, move);
    if (move.u8(0x1c) == 1) { // 0x454b80: up into the air
        const int high = move.s32(0x20) + (move.u8(1) & 32 ? cpu.dz : 0);
        if (high >= 16 && high <= move.s32(0x24)) {
            m.lift = (high - m.z) * 16;
            if (m.z <= 0)
                for (int i = 0; i < 10; ++i) effect(&m, 2, m.x - random(17) + 8, m.y - random(17) + 8, 0);
            usual_or_air(m, 26, true, false);
        }
    } else if (move.u8(0x1c) == 2) {
        show(m, false, 48, true, true);
    }
    if (move.u8(2) < 4) {
        static constexpr int Postures[] = {Stand, Walk, Dash, Search};
        posture(m, Postures[move.u8(2)]);
    }
    m.vectors[0].turn.step = 0;
    cpu.state = 2;
}

void Fight::end_move(Thing& m) {
    auto& cpu = m.machine.cpu;
    if (cpu.state != 2 || cpu.move < 0) return;
    const Row move = mind_of(m)->moves[cpu.move];
    posture(m, !(move.u8(0) & 1) && (move.u8(2) == 2 || move.u8(2) == 3) ? Brake : Stand);
    cpu.move = -1;
    cpu.state = 0;
}

void Fight::step_move(Thing& m) {
    auto& cpu = m.machine.cpu;
    const auto& all = mind_of(m)->moves;
    if (!cpu.free) {
        if (m.attack) return;
        cpu.free = true;
    }
    const auto wait = [&](int number) {
        cpu.move = number;
        cpu.left = all[number].s16(0x30);
        cpu.state = 1;
    };
    if (cpu.state == 0) {
        cpu.left = 0;
        if (const int next = choose_move(m); next >= 0) wait(next);
        else return;
    }
    if (cpu.state == 1) {
        if (--cpu.left < 0) begin_move(m, cpu.move);
        return;
    }
    const int next = choose_move(m);
    if (next < 0 && --cpu.left >= 0 && state_free(m, all[cpu.move].s32(0x5c), false)) return;
    end_move(m);
    if (next >= 0) wait(next);
}

void Fight::go_move(Thing& m) {
    auto& cpu = m.machine.cpu;
    if (cpu.state != 2 || cpu.move < 0) return;
    const Row move = mind_of(m)->moves[cpu.move];
    auto& v = m.vectors[0];
    if (move.u8(0) & 2) aim_move(m, move, move.u8(0) & 4);
    if (move.u8(0x10) == 1) { // slower while it turns
        int d = (v.turn.now - v.turn.goal()) >> 8;
        if (d > 180) d -= 360;
        else if (d < -180) d += 360;
        d = std::abs(d);
        v.turn.step = move.s32(0x18) * d + 1;
        v.speed.offset = -d * (v.speed.to / 180);
        const int by = v.speed.step ? std::abs(v.speed.step) : 256;
        v.speed.step = v.speed.now >= v.speed.goal() ? -by : by;
    }
    head_move(m, move);
    if (move.u8(0x1c) != 2) return;
    if (const auto* b = m.now(); b && !(b->row.u8(0) & 8)) return; // 0x454ca0: it keeps its height
    if (move.u8(1) & 32) m.lift = 128;
    else if (m.z > 0 || move.s32(0x20) >= 16) m.lift = std::clamp((move.s32(0x20) - m.z) * 8, -1024, 1024);
}

// ---- Its attacks ----

int Fight::choose_combo(Thing& m) {
    const auto* mind = mind_of(m);
    const auto& cpu = m.machine.cpu;
    const int rank = cpu.combo >= 0 ? mind->combos[cpu.combo].steps[cpu.step].s8(0xc) : 999;
    std::vector<std::pair<int, int>> chances;
    for (int i = 0; i < static_cast<int>(mind->combos.size()); ++i) {
        if (i == cpu.combo || mind->combos[i].steps.empty()) continue;
        const Row s = mind->combos[i].steps[0];
        const int number = s.s16(2);
        if (!m.attacks || number < 0 || number >= static_cast<int>(m.attacks->attacks.size())) continue;
        if (m.attacks->attacks[number].row.s8(0x28) == 1 && (m.machine.gauge < FullGauge || m.machine.crash)) continue;
        if (fits(m, s.at(0xc), rank, true)) chances.push_back({i, (m.machine.level - s.s8(0xd)) * s.s16(0x2e) + s.s16(0x2c)});
    }
    return choose(chances);
}

void Fight::begin_combo(Thing& m, int combo, int step) {
    auto& cpu = m.machine.cpu;
    const Row s = mind_of(m)->combos[combo].steps[step];
    cpu.combo = combo;
    cpu.step = step;
    cpu.wait = s.s16(6);
    if (s.u8(0) & 1) {
        end_move(m);
        cpu.free = false;
        cpu.state = 0;
    } else {
        cpu.free = true;
    }
    start_attack(m, s.s16(2));
}

void Fight::step_combo(Thing& m) {
    const auto* mind = mind_of(m);
    auto& cpu = m.machine.cpu;
    if (cpu.stage == 2) {
        if (!m.attack) cpu.stage = 0;
        return;
    }
    if (cpu.stage == 0) {
        if (cpu.state != 2 || cpu.move < 0 || mind->moves[cpu.move].s16(0x34) <= random(1000)) return;
        const int next = choose_combo(m);
        if (next < 0) return;
        begin_combo(m, next, 0);
        cpu.stage = 1;
    }
    if (cpu.combo < 0) return;
    const Row s = mind->combos[cpu.combo].steps[cpu.step];
    const int counts = s.s16(4); // 1 only while the enemy, 2 only while it is on the ground
    if (!(counts == 1 && m.targets[1].z) && !(counts == 2 && m.z)) --cpu.wait;
    if (cpu.wait >= 0 || !m.machine.cancel) return;
    if (s.s16(0xa) > random(1000))
        if (const int next = choose_combo(m); next >= 0) {
            begin_combo(m, next, 0);
            return;
        }
    const auto& steps = mind->combos[cpu.combo].steps;
    if (cpu.step + 1 < static_cast<int>(steps.size()) && fits(m, steps[cpu.step + 1].at(0xc), 999, true)) {
        begin_combo(m, cpu.combo, cpu.step + 1);
        return;
    }
    cpu.combo = cpu.step = -1;
    cpu.stage = 2;
}

// ---- What it answers an attack with ----

void Fight::react(Thing& by) {
    Thing* m = by.targets[1].who;
    if (!good(m) || !m->is_machine() || !m->computer() || !by.attack || m->index < 0) return;
    const MindFile* mind = mind_of(*m);
    if (!mind) return;
    int far = by.distance[m->index];
    if (by.machine.posture == Search) far -= far >> 2;
    const int near = far <= 10000 ? 1 : far > 62500 ? 4 : 2;
    const int above = by.z - m->z, high = above < -64 ? 1 : above >= 64 ? 4 : 2;
    const Row a = by.attack->row;
    if (!(a.u8(0x3c) & near) || !(a.u8(0x3d) & high)) return;
    const int kinds = a.s8(0x29) ? 0x38 : 7, by_near = near == 1 ? 7 : near == 2 ? 0x38 : 0x1c0, by_high = high == 1 ? 0x124 : high == 2 ? 0x49 : 0x52;
    std::vector<std::pair<int, int>> chances;
    for (int i = 0; i < static_cast<int>(mind->guards.size()); ++i) {
        const Row g = mind->guards[i];
        const int when = g.u8(0x10) | g.u8(0x11) << 8;
        if (g.u8(0xe) & kinds && when & by_near && when & by_high)
            chances.push_back({i, (m->machine.level - g.s8(5)) * g.s16(8) + g.s16(6)});
    }
    const int next = choose(chances);
    if (next < 0) return;
    auto& cpu = m->machine.cpu;
    cpu.guard = next;
    cpu.guard_stage = 1;
    cpu.guard_wait = mind->guards[next].s16(0xc) * m->machine.level + mind->guards[next].s16(0xa);
}

void Fight::step_guard(Thing& m) {
    auto& c = m.machine;
    auto& cpu = c.cpu;
    const MindFile* mind = mind_of(m);
    if (cpu.guard_stage == 2) {
        cpu.guard = -1;
        cpu.guard_stage = 0;
        return;
    }
    if (cpu.guard_stage != 1 || --cpu.guard_wait >= 0) return;
    cpu.guard_stage = 2;
    const Row g = mind->guards[cpu.guard];
    const int number = g.s16(2);
    if (c.level < g.s8(5)) return;
    if (g.u8(0) == 1) {
        if (number < 0 || number >= static_cast<int>(mind->moves.size())) return;
        if (cpu.state == 2 && cpu.move >= 0 && g.s8(4) > mind->moves[cpu.move].s8(0x38)) return;
        if (!state_free(m, g.s32(0x14), false)) return;
        begin_move(m, number);
    } else if (g.u8(0) == 2) {
        if (!c.cancel || !m.attacks || number < 0 || number >= static_cast<int>(m.attacks->attacks.size())) return;
        if (m.attacks->attacks[number].row.s8(0x28) == 1 && c.gauge < FullGauge) return;
        if (cpu.combo >= 0 && g.s8(4) > mind->combos[cpu.combo].steps[cpu.step].s8(0xc)) return;
        if (!state_free(m, g.s32(0x14), true)) return;
        start_attack(m, number);
        cpu.stage = 2;
        cpu.combo = cpu.step = -1;
    } else {
        return;
    }
    if (random(100) < 30) voice(m, g.u8(0), -1);
}

void Fight::think_computer(Thing& m) {
    const auto& c = m.machine;
    if (m.stun || c.posture == Down || c.posture == Rise || !mind_of(m)) return;
    step_guard(m);
    step_move(m);
    go_move(m);
    if (m.attacks && !m.attacks->attacks.empty() && good(m.targets[1].who)) step_combo(m);
}

} // namespace nexas::force
