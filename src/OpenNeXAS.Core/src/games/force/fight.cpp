// The fights on the net of BALDR FORCE EXE: a thirtieth of a second of them, what lives in them, their files and their sounds.
#include "fight.h"

#include <algorithm>
#include <cstring>

namespace nexas::force {

namespace {

// 0x4c8ed8: the sounds by their number; those without a name are never asked for.
constexpr const char* Sounds[] = {
    "Menu_Open", "Menu_Close", "Menu_Sel", "Factory", "Warning", "Beep", "Stage", "force_max", "DeadBom", "",
    "System01", "System02", "System03", "System04", "System05", "System06", "System07", "System08", "System09", "",
    "", "", "", "", "", "", "", "", "", "",
    "Hit01", "Hit02", "Hit03", "Hit04", "Hit05", "Hit06", "Hit07", "Hit08", "Hit09", "",
    "Landing", "Down", "Sp", "Sousai1", "Sousai2", "bom01", "bom02", "bom03", "bom04", "bom05",
    "bom06", "bom07", "bom08", "bom09", "", "", "", "", "", "",
    "", "kiru01", "kiru02", "kiru03", "kiru04", "kiru05", "ninja2", "syuriken", "Down02", "Down03",
    "Down04", "field01", "field02", "field03", "field04", "field05", "field06", "field07", "field08", "",
    "", "elec01", "elec02", "elec03", "elec04", "elec05", "elec06", "elec07", "", "",
    "", "tama01", "tama02", "tama03", "tama04", "tama05", "pistol", "tama06", "tama07", "tama08",
    "", "vulcan01", "vulcan02", "vulcan03", "vulcan04", "vulcan05", "vulcanG01", "vulcanG02", "vulcanG03", "vulcanG04",
    "", "beam01", "beam02", "beam03", "beam04", "", "", "", "", "",
    "musi", "dash01", "dash02", "dash03", "dash04", "drill1", "drill2", "", "", "",
    "", "attack01", "attack02", "attack03", "attack04", "attack05", "attack06", "attack07", "attack08", "pikiiin",
    "", "se01", "se02", "grass", "water1", "water2", "kin1", "kin2", "kin3", "",
    "kati", "biyon1", "biyon2", "fall1", "fall2", "muti1", "muti2", "Catapira", "muti3", "muti4",
    "muti5", "fire1", "fire2", "fire3", "fire4", "", "", "", "", "",
    "", "meka01", "meka02", "meka03", "meka04", "meka05", "meka06", "meka07", "gatya", "renSp",
    "gatya2",
};

constexpr int Defeat = 5, Victory = -1; // no end of the script's own: nobody is left

} // namespace

Fight::Fight(Files files) : files_(std::move(files)) {
    static constexpr int First[13] = {0, 3, 12, 69, 99, 168, 6, 78, 51, 96, 102, 135, 192}; // 0x4a7ff0
    std::copy(std::begin(First), std::end(First), loadout.weapons.begin());
}

Fight::~Fight() = default;

// ---- Files ----

Fight::Unit& Fight::unit(int character) {
    const auto it = units_.find(character);
    if (it != units_.end()) return it->second;
    Unit& u = units_[character];
    const std::string name = machine_info(character).file;
    if (const auto d = files_.read("Bmp/Meka/" + name + ".spr")) u.sprite = SpriteFile::read(*d);
    if (auto d = files_.read("Dat/Waza/" + name + ".waz")) u.attacks = AttackFile::read(std::move(*d));
    if (auto d = files_.read("Dat/Cpu/" + name + ".cpu")) u.mind = MindFile::read(std::move(*d));
    if (const auto d = files_.read("Dat/BatVoice/" + name + ".dat"))
        for (size_t at = 0; at + 32 <= d->size() && at < 12 * 4 * 32; at += 32) {
            const char* text = reinterpret_cast<const char*>(d->data() + at);
            u.voices.emplace_back(text, strnlen(text, 32));
        }
    return u;
}

const SpriteFile* Fight::effects() {
    if (!effect_file_) {
        if (const auto d = files_.read("Bmp/Effect/Effect.spr")) effect_file_ = SpriteFile::read(*d);
        if (auto d = files_.read("Dat/Waza/Tama.dat")) shots_file_ = AttackFile::read(std::move(*d));
        if (!effect_file_) effect_file_.emplace();
    }
    return &*effect_file_;
}

// ---- Sounds ----

void Fight::sound(int number, bool loop) {
    if (number == 39) number = 34 + random(5); // 0x417d00
    else if (number == 110) number = 106 + random(4);
    else if (number == 149) number = 146 + random(3);
    if (number < 0 || number >= static_cast<int>(std::size(Sounds)) || !*Sounds[number] || replaying_ || !files_.sound) return;
    files_.sound("Se/" + std::string(Sounds[number]) + ".wav", number, loop);
}

void Fight::hush(int number) {
    if (files_.hush && !replaying_) files_.hush(number);
}

void Fight::voice(Thing& m, int row, int which) {
    static constexpr int Rank[12] = {2, 4, 4, 7, 6, 8, 5, 9, 9, 9, 5, 5};
    if (!fighting_ || replaying_ || !files_.sound || row < 0 || row >= 12) return;
    const auto it = units_.find(m.character);
    if (it == units_.end() || it->second.voices.size() < 48) return;
    const auto& all = it->second.voices;
    if (which < 0) {
        std::vector<int> there;
        for (int i = 0; i < 4; ++i)
            if (!all[row * 4 + i].empty()) there.push_back(i);
        if (there.empty()) return;
        which = there[random(static_cast<int>(there.size()))];
    }
    if (which > 3 || all[row * 4 + which].empty()) return;
    if (Rank[row] < voice_rank_ && frame_ < voice_until_) return; // it does not cut in
    voice_rank_ = Rank[row];
    voice_until_ = frame_ + 45;
    files_.sound("Se/Voice/" + all[row * 4 + which], -1, false);
}

// ---- What lives there ----

Thing& Fight::add(Kind kind) {
    things_.push_back(std::make_unique<Thing>());
    Thing& t = *things_.back();
    t.kind = kind;
    t.id = ++next_id_;
    return t;
}

void Fight::remove(Thing& t) {
    if (!t.alive) return;
    t.alive = false;
    if (!t.is_machine()) return;
    hush(122);
    forget(t);
    for (auto& m : machines_)
        if (m == &t) m = nullptr;
}

void Fight::sweep() {
    if (std::none_of(things_.begin(), things_.end(), [](const auto& p) { return !p->alive; })) return;
    const auto drop = [](Thing*& p) {
        if (p && !p->alive) p = nullptr;
    };
    for (const auto& p : things_) {
        Thing& t = *p;
        if (!t.alive) { // 0x44a8f0: the ends of a row of shots
            if (good(t.next)) t.next->previous = t.previous;
            if (good(t.previous)) t.previous->next = t.next;
            if (good(t.owner)) {
                if (t.owner->first == &t) t.owner->first = t.next;
                if (t.owner->last == &t) t.owner->last = t.previous == t.owner ? nullptr : t.previous;
            }
        }
    }
    for (const auto& p : things_) {
        Thing& t = *p;
        if (!t.alive) continue;
        for (Thing** q : {&t.owner, &t.previous, &t.next, &t.first, &t.last, &t.touched, &t.smoke, &t.smoke2, &t.machine.cpu.target}) drop(*q);
        for (auto& target : t.targets) drop(target.who);
        drop(t.shot_box.who);
    }
    for (auto& m : machines_) drop(m);
    drop(look_.owner), drop(look_.first), drop(look_.second);
    things_.erase(std::remove_if(things_.begin(), things_.end(), [](const auto& p) { return !p->alive; }), things_.end());
}

bool Fight::advance(Sprite& s, const std::array<int, 128>* times) {
    if (!s.runs || !s.file || --s.left >= 0) return false;
    const auto& shows = s.file->animations[s.animation];
    if (shows.empty()) {
        s.runs = false;
        return true;
    }
    bool over = false;
    if (++s.step >= static_cast<int>(shows.size())) {
        over = true;
        if (s.loops) s.step = 0;
        else s.step = static_cast<int>(shows.size()) - 1, s.runs = false;
    }
    s.frame = shows[s.step].frame;
    s.left = times && s.step < static_cast<int>(times->size()) ? (*times)[s.step] : shows[s.step].time;
    return over;
}

void Fight::step_blink(Thing& t) {
    if (t.is_machine() && (t.machine.posture == ComeIn || t.machine.posture == Leave)) return;
    if (t.blink >= 0 || look_.hold > 0) {
        if (t.blink < 0 && !t.blink_frame) return;
        if (look_.hold > 0 || ++t.blink_frame <= 3) return;
    }
    if (t.blink < 0 && !t.blink_frame) return;
    blink(t, -1);
    t.blink_frame = 0;
}

// ---- A thirtieth of a second ----

void Fight::step() {
    if (!entered_) return;
    ++frame_;
    const bool frozen = look_.hold > 0; // a hit holds everything for a moment
    bool slowly = true;
    if (frozen) slowly = --look_.hold > 0 ? (++look_.held & 3) == 0 : (look_.held = 0, false);
    if (!frozen) {
        measure();
        const auto moves = [&](const Thing& t) { return t.alive && (!held_ || t.alone); };
        for (size_t i = 0; i < things_.size(); ++i) {
            Thing& t = *things_[i];
            if (!moves(t) || t.kind == Kind::Effect) continue;
            if (t.is_machine()) {
                think(t);
                if (t.alive) step_posture(t);
                if (t.alive) heal(t);
                if (t.alive) look(t);
            } else if (!t.moved && step_attack(t)) {
                t.alive = false;
            }
        }
        move_all();
        hit_all();
        step_coming();
        step_sources();
        if (fighting_ && !held_) step_fight();
    }
    for (size_t i = 0; i < things_.size(); ++i) {
        Thing& t = *things_[i];
        if (!t.alive) continue;
        if (t.kind == Kind::Effect) {
            step_effect(t);
            if (slowly && advance(t.sprite) && !t.sprite.loops) t.effect.over = true;
            if (t.effect.over) t.alive = false;
            continue;
        }
        if ((frozen || held_) && !t.alone) continue;
        if (advance(t.sprite, t.attack ? &t.times : nullptr)) t.shown_over = true;
        t.sprite.x = t.x, t.sprite.y = t.y, t.sprite.z = t.z;
    }
    for (const auto& t : things_)
        if (t->alive && t->kind != Kind::Effect) step_blink(*t);
    step_props();
    step_look();
    sweep();
    for (size_t i = keys_past_.size() - 1; i > 0; --i) keys_past_[i] = keys_past_[i - 1];
    keys_past_[0] = keys_;
    keys_new_ = 0;
    if (wait_ && (wait_over() || ++waited_ > 3000)) wait_ = 0, waited_ = 0;
}

void Fight::finish() {
    for (int i = 0; wait_ && !fighting_ && i < 4000; ++i) step();
    wait_ = waited_ = 0;
}

// ---- What the script and the player ask for ----

std::optional<int> Fight::command(int id, const std::vector<int>& args, const std::string& text) {
    if (id < 0x84 || id > 0xd0 || id == 0x88 || id == 0xa6) return std::nullopt;
    if (id == 0x84) log_.clear();
    if (id != 0x89 && id != 0x96 && id != 0xb2 && id != 0xb3 && id != 0xd0 && !replaying_) {
        std::vector<int> line{id};
        line.insert(line.end(), args.begin(), args.end());
        log_.push_back({std::move(line), text});
    }
    const int result = apply(id, args, text);
    if (id == 0x85) log_.clear();
    return result;
}

void Fight::replay(const std::vector<std::pair<std::vector<int>, std::string>>& log) {
    clear();
    log_ = log;
    replaying_ = true;
    for (const auto& [line, text] : log) {
        if (line.empty()) continue;
        if (line[0] == Fought) {
            result_ = line.size() > 1 ? line[1] : Victory;
            if (result_ == Victory) { // nobody was left
                coming_.clear();
                coming_left_ = 0;
                for (Thing* m : machines_)
                    if (m && m->team == 1) remove(*m);
                sweep();
            }
            if (fighting_) end_fight();
            continue;
        }
        if (fighting_) result_ = Victory, end_fight();
        apply(line[0], {line.begin() + 1, line.end()}, text);
        finish();
    }
    replaying_ = false;
}

void Fight::clear() {
    things_.clear();
    machines_ = {};
    props_.clear();
    sources_ = {};
    map_.reset();
    thing_file_.reset();
    look_ = {};
    coming_.clear();
    coming_left_ = coming_clock_ = 0;
    ends_ = {};
    result_ = ended_ = -1;
    end_wait_ = held_ = killed_ = clock_ = 0;
    fighting_ = entered_ = false;
    wait_ = waited_ = 0;
    keys_past_ = {};
    if (files_.hush && !replaying_) files_.hush(-1);
}

void Fight::key(unsigned which, bool down) {
    if (down) keys_ |= which, keys_new_ |= which;
    else keys_ &= ~which;
    seed_ += static_cast<uint32_t>(frame_) * 7919u + which;
}

void Fight::win() {
    if (!fighting_) return;
    result_ = Victory;
    end_fight();
}

void Fight::lose() {
    if (!fighting_) return;
    result_ = Defeat;
    for (int i = 0; i < 8; ++i)
        if (ends_[i].on && ends_[i].kind == 4 && ends_[i].a == 0) result_ = i;
    end_fight();
}

} // namespace nexas::force
