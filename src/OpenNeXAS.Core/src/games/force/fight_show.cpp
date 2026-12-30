// What a weapon looks like, shown before a fight (0x42ee40-0x42f360): the player's machine uses it on one that only stands there.
#include "fight.h"

#include <algorithm>
#include <cstdlib>

namespace nexas::force {

namespace {

constexpr int Other = 14, ShowMap = 0; // the machine it is shown on; the area of the map
constexpr int Pause = 20, Longest = 450;

} // namespace

std::string Fight::attack_name(int number) {
    const Unit& u = unit(0);
    return u.attacks && number >= 0 && number < static_cast<int>(u.attacks->attacks.size()) ? u.attacks->attacks[number].name : "";
}

int Fight::attack_heat(int number) {
    const Unit& u = unit(0);
    return u.attacks && number >= 0 && number < static_cast<int>(u.attacks->attacks.size()) ? u.attacks->attacks[number].row.s16(0x2a) : 0;
}

void Fight::open_show() {
    clear();
    if (!load_map("09_01_00", ShowMap)) return;
    const auto [x, y] = map_->gates[0];
    add_machine(0, 0, 0, 0, static_cast<int>(Mind::Player), x - 200, y, 0);
    add_machine(1, 1, Other, 0, static_cast<int>(Mind::Computer), x + 200, y, 0);
    show_.on = machine(0) && machine(1);
    stand_show();
}

void Fight::show_weapon(int number) {
    if (!show_.on) return;
    show_.number = number;
    stand_show();
}

void Fight::put_show(int top) {
    if (!show_.on) return;
    show_.top = look_.down = top;
    look_.high = ShowHigh;
    put_look(look_.x, look_.y);
}

void Fight::stand_show() {
    Thing *m = machine(0), *e = machine(1);
    if (!show_.on || !m || !e) return;
    for (const auto& t : things_)
        if (!t->is_machine()) t->alive = false;
    held_ = 0;
    zoom(256, 256, 0, 0);
    steady();
    const Row* row = m->attacks && show_.number >= 0 && show_.number < static_cast<int>(m->attacks->attacks.size()) ? &m->attacks->attacks[show_.number].row : nullptr;
    const auto [x, y] = map_->gates[0];
    const int far = row ? row->s32(0x34) : 200;
    for (Thing* t : {m, e}) reset(*t, true);
    place(*m, x - far, y, 0);
    place(*e, x + far, y, 0);
    apply(0xaa, {0, 0}, "");
    apply(0xaa, {1, 180}, "");
    apply(0xab, {0, 6}, "");
    apply(0xab, {1, 2}, "");
    apply(0xae, {0, 1}, "");
    apply(0xae, {1, 0}, "");
    e->machine.bars = e->machine.all_bars = 7;
    follow(1, nullptr, nullptr, 320);
    look_.x = look_.to_x = x, look_.y = look_.to_y = y;
    put_show(show_.top);
    show_.wait = Pause;
    show_.time = 0;
}

void Fight::open_practice() {
    clear();
    if (!load_map("09_01_00", ShowMap)) return;
    const auto [x, y] = map_->gates[0];
    Thing* m = add_machine(0, 0, 0, 0, static_cast<int>(Mind::Player), x - 200, y, 0);
    Thing* e = add_machine(1, 1, Other, 0, static_cast<int>(Mind::Computer), x + 200, y, 0);
    if (!m || !e) return;
    apply(0xaa, {0, 270}, "");
    apply(0xaa, {1, 90}, "");
    apply(0xab, {0, 6}, "");
    apply(0xab, {1, 2}, "");
    e->machine.bars = e->machine.all_bars = 7;
    begin_fight();
    practice_ = true;
    follow(3, m, e, 80);
    int to_x, to_y;
    look_at(to_x, to_y);
    put_look(to_x, to_y);
    refill();
}

// 0x41ae50: when the player's machine has cooled everything is as at first.
void Fight::refill() {
    machine(0)->machine.gauge = FullGauge;
    for (Thing* e : machines_)
        if (e && e->team != machine(0)->team) e->machine.life = BarLife, e->machine.bars = e->machine.all_bars;
}

void Fight::step_show() {
    Thing *m = machine(0), *e = machine(1);
    if (!m || !e || show_.number < 0) return;
    if (show_.wait > 0) {
        if (--show_.wait > 0) return;
        const int up = m->attacks && show_.number < static_cast<int>(m->attacks->attacks.size()) ? m->attacks->attacks[show_.number].row.s32(0x38) : 0;
        if (up > 0) { // one for what flies
            apply(0xad, {1, up, 0}, "");
        } else if (up < 0) {
            apply(0xad, {1, -up, -32}, "");
            apply(0xac, {1, 12, 128}, "");
            apply(0xaa, {1, 90}, "");
        }
        m->machine.heat = 0;
        start_attack(*m, show_.number);
        return;
    }
    const bool shots = std::any_of(things_.begin(), things_.end(), [](const auto& t) { return t->alive && t->kind == Kind::Shot; });
    if (++show_.time < Longest && (m->machine.attacking || e->stun || shots)) return;
    stand_show();
}

} // namespace nexas::force
