// What a script of BALDR FORCE does with a map and its machines: scenes acted there, enemies to come, how a fight ends.
#include "fight.h"
#include "screen_size.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace nexas::force {

namespace {

// The doors (0x41d3d0): by the file of the map's things and the animation, the moves 0x92 and 0xa2 name by their number.
struct Move {
    enum Kind : uint8_t { None_, Slide, Even, Put, Shut, Open, IsOpen };
    Kind kind;
    int16_t to; // from its place; of a shutter how much of it is seen
    uint8_t speed;
    const char* sound;
};
struct Door {
    const char* file;
    int animation;
    Move moves[4];
};
constexpr Move::Kind Slide = Move::Slide, Even = Move::Even, Put = Move::Put, Shut = Move::Shut, Open = Move::Open, IsOpen = Move::IsOpen;
constexpr Door Doors[] = {
    {"00_00_ob", 6, {{Slide, -160, 16, "door04"}, {Slide, 0, 16, "door04"}}},
    {"00_00_ob", 7, {{Slide, 160, 16, ""}, {Slide, 0, 16, ""}}},
    {"00_01_ob", 29, {{Slide, -96, 8, "door01b"}, {Slide, 0, 8, "door01b"}}},
    {"00_01_ob", 30, {{Slide, 96, 8, ""}, {Slide, 0, 8, ""}}},
    {"00_02_ob", 0, {{Slide, -96, 8, "door01b"}, {Slide, 0, 8, "door01b"}}},
    {"00_02_ob", 1, {{Slide, 96, 8, ""}, {Slide, 0, 8, ""}}},
    {"01_00_ob", 2, {{Slide, -196, 16, "door04"}, {Slide, 0, 16, "door04"}}},
    {"01_00_ob", 3, {{Slide, 196, 16, ""}, {Slide, 0, 16, ""}}},
    {"01_02_ob", 80, {{Slide, 109, 16, "door01"}, {Slide, 0, 16, "door01"}}},
    {"01_02_ob", 82, {{Shut, 0, 24, "door01_02b"}, {Open, 160, 24, "door01_02b"}}},
    {"02_01_ob", 98, {{Shut, 0, 16, "door01_02b"}, {Open, 176, 16, "door01_02b"}, {IsOpen, 176, 0, ""}}},
    {"02_01_ob", 100, {{Slide, -208, 16, "door04"}, {Slide, 0, 16, "door04"}}},
    {"02_01_ob", 101, {{Slide, 208, 16, ""}, {Slide, 0, 16, ""}}},
    {"04_00_ob", 84, {{Shut, 0, 8, "door01"}, {Open, 112, 8, "door01"}}},
    {"04_00_ob", 85, {{Slide, -64, 4, "door01b"}, {Slide, 0, 4, "door01b"}}},
    {"04_00_ob", 86, {{Slide, 64, 4, ""}, {Slide, 0, 4, ""}}},
    {"13_00_ob", 78, {{Slide, -128, 16, "door09"}, {Slide, 0, 16, "door09"}}},
    {"13_00_ob", 79, {{Slide, 128, 16, ""}, {Slide, 0, 16, ""}}},
    {"06_00_ob", 2, {{Slide, -96, 16, "door02"}, {Slide, 0, 16, "door02"}}},
    {"06_00_ob", 3, {{Slide, 96, 16, ""}, {Slide, 0, 16, ""}}},
    {"06_00_ob", 84, {{Slide, -400, 16, "door10a"}, {Slide, 0, 16, "door10a"}, {Put, -400, 0, ""}, {Put, -200, 0, ""}}},
    {"06_00_ob", 85, {{Slide, 400, 16, ""}, {Slide, 0, 16, ""}, {Put, 400, 0, ""}, {Put, 200, 0, ""}}},
    {"06_01_ob", 4, {{Slide, -400, 16, "door10a"}, {Slide, 0, 16, "door10a"}, {Put, -400, 0, ""}}},
    {"06_01_ob", 5, {{Slide, 400, 16, ""}, {Slide, 0, 16, ""}, {Put, 400, 0, ""}}},
    {"06_02_ob", 3, {{Even, -304, 1, "door03"}, {Even, 0, 1, "door03"}}},
    {"06_02_ob", 4, {{Even, 304, 1, ""}, {Even, 0, 1, ""}}},
    {"06_02_ob", 8, {{Slide, -400, 16, "door10a"}, {Slide, 0, 16, "door10a"}, {Put, -400, 0, ""}}},
    {"06_02_ob", 9, {{Slide, 400, 16, ""}, {Slide, 0, 16, ""}, {Put, 400, 0, ""}}},
    {"03_00_ob", 53, {{Slide, -64, 4, "door01"}, {Slide, 0, 4, "door01"}}},
    {"03_00_ob", 54, {{Slide, 64, 4, ""}, {Slide, 0, 4, ""}}},
    {"05_01_ob", 62, {{Slide, -64, 4, "door01"}, {Slide, 0, 4, "door01"}}},
    {"05_01_ob", 63, {{Slide, 64, 4, ""}, {Slide, 0, 4, ""}}},
    {"05_01_ob", 64, {{Slide, -64, 4, "door01b"}, {Slide, 0, 4, "door01b"}}},
    {"05_01_ob", 65, {{Slide, 64, 4, ""}, {Slide, 0, 4, ""}}},
    {"05_01_ob", 66, {{Slide, -96, 8, "door01_02b"}, {Slide, 0, 8, "door01_02b"}}},
    {"05_01_ob", 67, {{Slide, 96, 8, ""}, {Slide, 0, 8, ""}}},
    {"14_00_ob", 2, {{Slide, -80, 8, "door01_02b"}, {Slide, 0, 8, "door01_02b"}}},
    {"14_00_ob", 3, {{Slide, 80, 8, ""}, {Slide, 0, 8, ""}}},
};

enum Wait { Nothing, Acts, Landed, Zoomed, Looks, Moved, Frames, Attacked };

} // namespace

// ---- The map ----

void Fight::place_props() {
    props_.clear();
    if (!map_ || !thing_file_) return;
    std::vector<std::pair<int, int>> doors; // the number in the file, the place in props_
    for (const auto& t : map_->things) {
        Prop p;
        p.sprite.file = &*thing_file_;
        p.sprite.x = p.home = t.x, p.sprite.y = t.y;
        p.sprite.play(t.animation, true, true);
        for (size_t i = 0; i < std::size(Doors); ++i)
            if (map_->things_file == Doors[i].file && Doors[i].animation == t.animation) p.now = static_cast<int>(i) + 1;
        if (p.now) doors.push_back({t.number, static_cast<int>(props_.size())});
        props_.push_back(std::move(p));
    }
    std::sort(doors.begin(), doors.end());
    for (size_t i = 0; i < doors.size(); ++i) props_[doors[i].second].door = static_cast<int>(i);
}

Fight::Prop* Fight::prop(int number) {
    for (auto& p : props_)
        if (p.door == number && number >= 0) return &p;
    return nullptr;
}

void Fight::move_prop(Prop& p, int how) {
    if (how < 0 || how >= 4 || !p.now) return;
    const Move& m = Doors[p.now - 1].moves[how];
    p.kind = m.kind, p.to = m.to, p.speed = m.speed;
    p.moving = m.kind == Slide || m.kind == Even || m.kind == Shut || m.kind == Open;
    if (m.sound && *m.sound && files_.sound && !replaying_) files_.sound("Se/" + std::string(m.sound) + ".wav", 1000, false);
    if (m.kind == Put) p.sprite.x = p.home + m.to;
    if (m.kind == IsOpen) p.seen = m.to;
}

void Fight::step_props() {
    for (auto& p : props_) {
        advance(p.sprite);
        if (!p.moving) continue;
        const bool shutter = p.kind == Shut || p.kind == Open;
        if (shutter && p.seen == None) {
            const auto* f = p.sprite.now();
            p.seen = f && !f->pieces.empty() ? f->pieces[0].to.bottom - f->pieces[0].to.top : 0;
        }
        int& at = shutter ? p.seen : p.sprite.x;
        const int to = shutter ? p.to : p.home + p.to;
        at += at < to ? std::min(p.speed, to - at) : -std::min(p.speed, at - to);
        if (p.kind != Even && p.speed > 4) p.speed -= 2;
        if (at != to) continue;
        p.moving = false;
        const char* sound = Doors[p.now - 1].moves[0].sound;
        if (sound && *sound && files_.hush && !replaying_) files_.hush(1000);
    }
}

bool Fight::load_map(const std::string& name, int area) {
    map_.reset();
    thing_file_.reset();
    props_.clear();
    map_name_ = name;
    const auto data = files_.read("Bmp/Map/" + name + ".map");
    if (data) map_ = MapFile::read(*data);
    if (!map_) return false;
    entered_ = true;
    if (const auto things = files_.read("Bmp/Map/" + map_->things_file + ".spr")) thing_file_ = SpriteFile::read(*things);
    place_props();
    const auto& a = map_->areas[area >= 0 && area < 8 ? area : 0];
    area_ = a.left < a.right && a.top < a.bottom ? a : MapFile::Area{0, 0, map_->width, map_->height};
    look_ = {};
    look_.x = (area_.left + area_.right) / 2, look_.y = (area_.top + area_.bottom) / 2;
    put_look(look_.x, look_.y);
    return true;
}

// ---- What is acted ----

void Fight::act(int slot, const Act& a) {
    if (Thing* m = machine(slot); m && m->machine.acts.size() < 24) m->machine.acts.push_back(a);
}

void Fight::begin_acts() {
    for (size_t i = 0; i < machines_.size(); ++i) {
        Thing* m = machines_[i];
        if (!m || m->machine.acts.empty()) continue;
        m->machine.acting = true;
        if (!begin_act(*m, 0)) acts_over(*m);
    }
}

bool Fight::begin_act(Thing& m, int which) {
    auto& c = m.machine;
    if (which < 0 || which >= static_cast<int>(c.acts.size())) return false;
    c.act_stage = which;
    Act& a = c.acts[which];
    switch (a.kind) {
    case Act::Go: {
        c.walk_speed = a.d;
        static constexpr int Postures[] = {Stand, Walk, Dash, Search};
        const int speed = c.walk_speed;
        if (a.c >= 0 && a.c < 4) posture(m, Postures[a.c]);
        c.walk_speed = speed;
        head(m, 0, angle(m.x, m.y, a.a, a.b));
        m.vectors[0].turn.now = m.vectors[0].turn.to;
        if (!m.vectors[0].speed.offset) m.vectors[0].speed.to = speed * 256;
        break;
    }
    case Act::Look:
        if (m.stun) break;
        m.sprite.turn = a.a & 7;
        face(m, around((a.a + 2) * 45));
        break;
    case Act::Attack:
        start_attack(m, a.a);
        if (!a.b) return begin_act(m, which + 1);
        break;
    case Act::Show:
        show(m, true, a.a, true, a.b != 0);
        m.shown_over = false;
        break;
    case Act::Hide: m.sprite.shown = false; break;
    case Act::Die:
        c.dies_in = 1;
        return begin_act(m, which + 1);
    case Act::ComeIn: posture(m, ComeIn); break;
    case Act::Leave: posture(m, Leave); break;
    case Act::LeaveSlowly: posture(m, LeaveSlowly); break;
    default: break;
    }
    return true;
}

void Fight::step_acts(Thing& m) {
    auto& c = m.machine;
    if (c.act_stage >= static_cast<int>(c.acts.size())) {
        acts_over(m);
        return;
    }
    Act& a = c.acts[c.act_stage];
    const bool up = !c.height && m.z > 0;
    bool over = false;
    switch (a.kind) {
    case Act::Go: {
        if (!m.attack) face(m, m.heading);
        if (up) return;
        const int64_t dx = a.a - m.x, dy = a.b - m.y, near = std::abs(m.speed) + 1;
        if (dx * dx + dy * dy > near * near) {
            head(m, 0, angle(m.x, m.y, a.a, a.b));
            m.vectors[0].turn.now = m.vectors[0].turn.to;
            return;
        }
        place(m, a.a, a.b, m.z);
        push(m, 0, 0, 0, 0);
        posture(m, Stand);
        over = true;
        break;
    }
    case Act::Look: over = --a.b <= 0; break;
    case Act::Attack:
        if (up) return;
        over = !c.attacking || --a.b <= 0;
        break;
    case Act::Show:
        if (a.c == 999) {
            over = m.shown_over;
        } else {
            if (m.shown_over && !m.sprite.loops) m.sprite.runs = false;
            over = --a.c <= 0;
        }
        if (over) m.sprite.runs = true;
        break;
    case Act::Hide:
        over = --a.a <= 0;
        if (over) m.sprite.shown = true;
        break;
    case Act::Die: return;
    case Act::ComeIn: over = c.posture != ComeIn; break;
    case Act::Leave: over = c.posture != Leave; break;
    case Act::LeaveSlowly: over = c.posture != LeaveSlowly; break;
    default: over = true; break;
    }
    if (over && !begin_act(m, c.act_stage + 1)) acts_over(m);
}

void Fight::acts_over(Thing& m) {
    auto& c = m.machine;
    if (c.posture < ComeIn) posture(m, Stand);
    c.acts.clear();
    c.act_stage = 0;
    c.acting = false;
}

// ---- A fight ----

void Fight::begin_fight() {
    look_.owner = machine(0);
    follow(3, machine(0), nullptr, 80);
    look_.second = nullptr;
    look_.speed = 16, look_.speed_to = 32, look_.speed_step = 2;
    look_.quake_loss = 1024;
    for (Thing* m : machines_)
        if (m) m->machine.acts.clear(), m->machine.acting = false;
    clock_ = 0;
    result_ = ended_ = -1;
    end_wait_ = 0;
    fighting_ = machine(0) != nullptr;
    arms.begin_fight();
    if (replaying_) return;
    for (const Thing* m : machines_) // their gauges are there (0x44e9d0)
        if (good(m)) records[m->character].met = records[m->character].known = true;
    for (const Thing* m : machines_)
        if (good(m) && good(machine(0)) && m->team != machine(0)->team) ++records[m->character].fights;
}

void Fight::start_records() {
    records = {};
    for (const int i : {0, 2, 3}) records[i].met = records[i].known = true;
    for (const int i : {0, 2, 1, 6, 7, 8, 9, 70, 71, 72}) records[i].pilot = true;
}

void Fight::step_fight() {
    ++clock_;
    ends(0, clock_, true);
    if (end_wait_ <= 0 || --end_wait_ > 0) return;
    const Thing* player = machine(0);
    for (const Thing* m : machines_)
        if (player && m && m->team == player->team && m->machine.healing > 0) {
            end_wait_ = 1;
            return;
        }
    result_ = ended_;
    end_fight();
}

int Fight::ends(int kind, int who, bool settle) {
    Thing* player = machine(0);
    if (!fighting_) return 0;
    if (practice_) return 1; // nobody dies there
    if (ended_ >= 0) return -1;
    int found = -1, wait = 1;
    for (int i = 0; i < 8; ++i) {
        const End& e = ends_[i];
        if (!e.on || e.kind != kind) continue;
        const bool gone = !player || player->machine.bars < 0;
        switch (kind) {
        case 0:
            if (gone) return -1;
            if (who >= e.a) found = i;
            break;
        case 1: {
            if (who && gone) return -1;
            const Thing* m = machine(who);
            if (!m || e.a != who) break;
            const auto& c = m->machine;
            if (c.bars * BarLife + c.life <= (c.all_bars + 1) * BarLife * e.b / 100) found = i;
            break;
        }
        default:
            if (who && gone) return -1;
            if (e.a == who) found = i, wait = who == 0 ? 15 : 1;
            break;
        }
    }
    if (found < 0) return 0;
    if (settle) ended_ = found, end_wait_ = wait;
    return 1;
}

void Fight::end_fight() {
    fighting_ = false;
    if (const Thing* m = machine(0); !replaying_ && m && m->character == 0) {
        Arms::Set heat{};
        for (int i = 0; i < Arms::Slots; ++i) heat[i] = attack_heat(arms.now()[i]);
        arms.end_fight(m->machine.damage, m->machine.times, heat);
    }
    if (!replaying_) log_.push_back({{Fought, result_}, ""});
    zoom(256, 256, 0, 0);
    steady();
    for (const auto& t : things_)
        if (!t->is_machine()) t->alive = false;
    held_ = 0;
    for (Thing* m : machines_)
        if (m && m->alive) reset(*m, false);
    let_keys_go();
}

int Fight::enemies() const {
    return static_cast<int>(std::count_if(machines_.begin(), machines_.end(), [](const Thing* m) { return m && m->alive && m->team == 1; }));
}

int Fight::enemies_left() const {
    return enemies() + static_cast<int>(std::count_if(coming_.begin(), coming_.end(), [](const Coming& c) { return c.state == 1 && c.team == 1; }));
}

void Fight::award(const Thing& fallen, int amount) {
    for (Thing* m : machines_)
        if (m && m->alive && m->team != fallen.team && m->machine.bars >= 0) m->machine.healing += amount;
}

void Fight::heal(Thing& m) {
    auto& c = m.machine;
    if (c.healing <= 0) return;
    const int by = std::min(std::clamp(c.healing >> 3, 16, 128), c.healing);
    c.healing -= by;
    c.life += by;
    if (c.life < BarLife) return;
    if (c.bars < c.all_bars) c.life -= BarLife, ++c.bars;
    else c.life = BarLife;
}

void Fight::step_coming() {
    if (!coming_left_ || !good(machine(0)) || (!fighting_ && entered_ && machine(0)->machine.acting)) return;
    int there = enemies();
    for (auto& c : coming_) {
        if (c.state != 1 || there >= c.most || coming_clock_ < c.when) continue;
        if (!come(c)) return;
        ++there;
    }
    ++coming_clock_;
}

bool Fight::come(Coming& c) {
    int slot = 1;
    while (slot < 32 && machines_[slot]) ++slot;
    if (slot >= 32) return false;
    const int gate = free_gate();
    const auto at = map_ ? map_->gates[gate] : std::pair{0, 0};
    c.state = 2;
    --coming_left_;
    Thing* m = add_machine(c.team, slot, c.character, c.level, 4, at.first, at.second, 0);
    if (m) {
        auto& u = m->machine;
        if (c.bars >= 0) u.bars = u.all_bars = c.bars;
        else if (c.bars <= -2) u.bars = u.all_bars = std::max(0, u.all_bars + c.bars + 1);
        m->targets[1].who = m->targets[2].who = m;
        posture(*m, ComeIn);
        if (!replaying_) {
            auto& r = records[m->character];
            r.met = r.known = true;
            if (m->team != machine(0)->team) ++r.fights;
        }
    }
    if (coming_again_ == 1 && coming_left_ <= 0) {
        coming_clock_ = 0;
        for (auto& all : coming_)
            if (all.state == 2) all.state = 1, ++coming_left_;
    }
    return true;
}

// Nobody is left to fight: the next ones come at once.
void Fight::hurry_coming() {
    const Thing* player = machine(0);
    if (!good(player) || player->machine.bars < 0 || !coming_left_) return;
    for (const Thing* m : machines_)
        if (m && m != player && m->team != player->team && m->machine.bars >= 0) return;
    int next = 999999;
    for (const auto& c : coming_)
        if (c.state == 1) next = std::min(next, c.when);
    coming_clock_ = next;
}

int Fight::free_gate() {
    if (!map_) return 0;
    std::array<int, 16> order;
    for (int i = 0; i < 16; ++i) order[i] = i;
    for (int i = 15; i > 0; --i) std::swap(order[i], order[random(i + 1)]);
    for (const int i : order) {
        const auto [x, y] = map_->gates[i];
        if (x <= 0) continue;
        if (x >= look_.left - 1 && x <= look_.left + ScreenSize::width + 1 && y >= look_.top - 1 && y <= look_.top + ScreenSize::height + 1) continue;
        return i;
    }
    for (const int i : order)
        if (map_->gates[i].first > 0) return i;
    return 0;
}

// ---- The builtins ----

bool Fight::waiting() const { return fighting_ || wait_ != Nothing; }

bool Fight::wait_over() {
    switch (wait_) {
    case Acts: return std::none_of(machines_.begin(), machines_.end(), [](const Thing* m) { return m && m->machine.acting; });
    case Landed: {
        const Thing* m = machine(wait_a_);
        return !m || m->z <= 0;
    }
    case Zoomed: return wait_a_ ? look_.zoom_x >= wait_b_ || look_.zoom_step_x >= 0 : look_.zoom_x <= wait_b_ || look_.zoom_step_x <= 0;
    case Looks: return look_.there;
    case Moved: {
        const Prop* p = prop(wait_a_);
        return !p || !p->moving;
    }
    case Frames: return wait_a_-- <= 0;
    case Attacked: {
        const Thing* m = machine(wait_a_);
        return !m || !m->machine.attacking;
    }
    default: return true;
    }
}

int Fight::apply(int id, const std::vector<int>& a, const std::string& text) {
    const auto I = [&](size_t i) { return i < a.size() ? a[i] : 0; };
    Thing* m = machine(I(0));
    const auto wait = [&](int kind, int x = 0, int y = 0) {
        wait_ = kind, wait_a_ = x, wait_b_ = y;
        return 0;
    };
    switch (id) {
    case 0x84:
        clear();
        entered_ = true;
        break;
    case 0x85: clear(); break;
    case 0x87: begin_fight(); break;
    case 0x89: return difficulty ? difficulty() : 1;
    case 0x8a: // the story tells who is in it (0x44aac0)
        if (I(0) >= 0 && I(0) < Machines) records[I(0)].known = records[I(0)].pilot = true;
        break;
    case 0x8e: effect(nullptr, I(0), I(1), I(2), I(3)); break;
    case 0x8f:
        if (I(0) >= 0 && I(0) < static_cast<int>(sources_.size()) && sources_[I(0)].number < 0) sources_[I(0)] = {I(1), I(2), I(3), I(3)};
        break;
    case 0x90:
        if (I(0) < 0) sources_ = {};
        else if (I(0) < static_cast<int>(sources_.size())) sources_[I(0)] = {};
        break;
    case 0x91: case 0x92: case 0x93:
        if (I(0) >= 0 && I(0) < static_cast<int>(sources_.size())) {
            auto& s = sources_[I(0)];
            if (id == 0x91) s.of = -1, s.x = I(1), s.y = I(2), s.z = I(3);
            if (id == 0x92) s.of = I(1);
            if (id == 0x93) s.wide = I(1);
        }
        break;
    case 0x94: clock_ = 0; break;
    case 0x96: case 0xb3: return killed_;
    case 0x98:
        load_map(text, I(1));
        break;
    case 0x99:
        map_.reset();
        props_.clear();
        thing_file_.reset();
        break;
    case 0x9a: {
        int x = I(0), y = I(1);
        if (x == None || x == -1) look_at(x, y);
        put_look(x, y);
        break;
    }
    case 0x9b: zoom(I(0), I(1), I(2), I(3)); break;
    case 0x9c:
        look_.hold = std::max(look_.hold, I(0) > 0 ? I(0) + 1 : 0);
        look_.quake = std::max(2, I(1) >> 1) > look_.quake ? std::max(2, I(1) >> 1) : look_.quake + (std::max(2, I(1) >> 1) >> 2);
        look_.quake_loss = std::max(1, I(2));
        break;
    case 0x9d:
        if (I(0) != None) look_.speed = I(0);
        if (I(1) != None) look_.speed_to = I(1);
        if (I(2) != None) look_.speed_step = look_.speed < look_.speed_to ? std::abs(I(2)) : -std::abs(I(2));
        break;
    case 0x9e: look_.limit_x = look_.limit_y = I(0); break;
    case 0x9f: {
        Thing* second = machine(I(1));
        if (m) follow(second ? 3 : 2, m, second, I(2) >= 0 ? I(2) : None);
        break;
    }
    case 0xa0:
        follow(1, nullptr, nullptr);
        look_.to_x = I(0), look_.to_y = I(1);
        break;
    case 0xa1: look_.follows = 0; break;
    case 0xa2:
        if (Prop* p = prop(I(0))) move_prop(*p, I(1));
        break;
    case 0xa3:
        if (Prop* p = prop(I(0))) p->moving = false;
        break;
    case 0xa4:
        if (I(0) < 0 || I(0) >= Machines) break;
        unit(I(0));
        if (!replaying_) records[I(0)].met = true;
        break;
    case 0xa7: add_machine(I(0), I(1), I(2), I(3), I(4), I(5), I(6), I(7)); break;
    case 0xa8:
        for (int i = 0; i < 32; ++i) {
            Thing* t = machines_[i];
            if (!t || (I(0) >= 0 && i != I(0)) || (I(0) == -2 && t->team != 1)) continue;
            remove(*t);
        }
        break;
    case 0xa9:
        if (!m) break;
        place(*m, I(1), I(2), I(3));
        if (I(3) > 0) show(*m, false, 26, true, true);
        break;
    case 0xaa:
        if (!m) break;
        if (!m->vectors[0].turn.on) m->vectors[0].turn.on = 2;
        m->heading = I(1) + 90 > 359 ? I(1) - 270 : I(1) + 90;
        m->vectors[0].turn.now = m->vectors[0].turn.to = m->heading * 256;
        break;
    case 0xab:
        if (!m) break;
        m->sprite.turn = I(1) & 7;
        face(*m, around((I(1) + 2) * 45));
        break;
    case 0xac:
        if (m) push(*m, 0, I(1), 0, I(2));
        break;
    case 0xad:
        if (!m) break;
        m->lift = I(1) * 256;
        m->vectors[0].on = true;
        m->vectors[0].rise.on = 1;
        m->vectors[0].rise.set(I(2));
        break;
    case 0xae:
        if (!m) break;
        for (auto& t : m->targets) t = {};
        if (Thing* e = machine(I(1)))
            for (auto& t : m->targets) {
                t.who = e;
                t.x = e->x, t.y = e->y, t.z = e->z;
                t.dx = e->x - m->x, t.dy = e->y - m->y, t.dz = e->z - m->z;
            }
        break;
    case 0xaf: look_.owner = m; break;
    case 0xb0:
        if (m) m->machine.weapon_level = I(1) >= 0 && I(1) <= 2 ? I(1) : m->machine.weapon_level >= 2 ? -1 : m->machine.weapon_level + 1;
        break;
    case 0xb1:
        for (int i = 0; i < 32; ++i)
            if (machines_[i] && (I(0) < 0 || i == I(0))) reset(*machines_[i], I(1) != 0);
        break;
    case 0xb2:
        if (!m) return -1;
        return (m->machine.bars * BarLife + m->machine.life) * 100 / ((m->machine.all_bars + 1) * BarLife);
    case 0xb6:
        if (m) m->sprite.shown = I(1) != 0;
        break;
    case 0xb8:
        if (m) m->machine.height = I(1) >= 0 ? I(1) : machine_info(m->character).flies;
        break;
    case 0xb9:
        if (m) m->machine.healing += (I(1) * 130 / 100) << 4;
        break;
    case 0xba: act(I(0), {Act::Go, I(1), I(2), I(3), I(4)}); break;
    case 0xbb: act(I(0), {Act::Look, I(1), I(2)}); break;
    case 0xbc: act(I(0), {Act::Attack, I(1), I(2)}); break;
    case 0xbd: act(I(0), {Act::Show, I(1), I(2), I(3)}); break;
    case 0xbe: act(I(0), {Act::Die}); break;
    case 0xbf: act(I(0), {Act::ComeIn}); break;
    case 0xc0: act(I(0), {Act::Leave}); break;
    case 0xc1: act(I(0), {Act::LeaveSlowly}); break;
    case 0xc2: begin_acts(); break;
    case 0xc3: return wait(Acts);
    case 0xc4: return wait(Landed, I(0));
    case 0xc5: {
        const int seen = 256 - ((I(0) - 256) >> 1);
        return wait(Zoomed, seen >= look_.zoom_x, seen);
    }
    case 0xc6: return wait(Looks);
    case 0xc7: return wait(Moved, I(0));
    case 0xc8: return wait(Frames, I(0) + I(1) + 1);
    case 0xc9: return wait(Attacked, I(0));
    case 0xca:
        coming_.clear();
        coming_again_ = I(0);
        coming_left_ = coming_clock_ = 0;
        break;
    case 0xcb:
        coming_.clear();
        coming_left_ = 0;
        break;
    case 0xcc: hurry_coming(); break;
    case 0xcd:
        if (coming_.size() >= 64) break;
        coming_.push_back({1, I(0), I(1), I(2), I(3), I(4), I(5), I(6)});
        ++coming_left_;
        break;
    case 0xce:
        ends_ = {};
        result_ = ended_ = -1;
        break;
    case 0xcf:
        if (I(0) >= 0 && I(0) < 8) ends_[I(0)] = {true, I(1), I(2), I(3)};
        break;
    case 0xd0: return result_;
    default: break;
    }
    return 0;
}

} // namespace nexas::force
