#include "baldr_battle.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace nexas {

namespace {

constexpr int kOne = 1024;
constexpr int kKeep = -998;  // an argument left as it is
constexpr int kOwn = -999;   // the mech's own speed
enum Motion { kStand = 0, kWalk = 1, kDash = 2, kSearch = 3, kBoost = 4, kJump = 5, kWakeUp = 11, kPose = 12 }; // 0x1250

int px(int v) { return (v + kOne / 2) >> 10; }

int angle_to(double dx, double dy) {
    if (dx == 0 && dy == 0) return 0;
    int a = static_cast<int>(std::lround((std::atan2(dy, dx) * 180 / 3.14159265358979323846 - 90) * kOne));
    return a < 0 ? a + 360 * kOne : a;
}

// The kinds of acted things (0x24 of the queue's object; tables 0x787a98 and 0x787b28).
enum StepKind {
    kRepeat = 0, kGo = 1, kGoBy = 2, kSlide = 3, kSlideBy = 4, kLeap = 5, kFacePoint = 6, kFaceAngle = 7, kFaceObject = 8,
    kFaceWay = 9, kZoom = 10, kFloor = 11, kColour = 12, kFlash = 13, kShade = 14, kSlowness = 15, kWeapon = 16, kAttack = 17,
    kGetUp = 18, kBlown = 19, kAnimation = 20, kAppear = 21, kVanish = 22, kDestroy = 23, kBlink = 24, kKeys = 25, kCool = 26,
    kWait = 27, kWaitStill = 28, kWaitCool = 29, kWaitJump = 30, kWaitDown = 31, kWaitHits = 32, kWaitHurt = 33, kWaitCold = 36,
    kSpring = 100 // DiveX 0x624f50
};

} // namespace

BaldrBattle::BaldrBattle(Files files, BaldrFormat format) : files_(std::move(files)), format_(format) {}
BaldrBattle::~BaldrBattle() = default;

bool BaldrBattle::load_groups() {
    if (groups_) return !waz_files_.empty();
    groups_ = true;
    auto group = [&](const char* name, int strings, int numbers) {
        const auto data = files_.read(name);
        return data ? read_baldr_group(data->data(), data->size(), strings, numbers).value_or(BaldrGroup{}) : BaldrGroup{};
    };
    if (const auto data = files_.read("SeGroup.grp")) sound_files_ = read_baldr_sounds(data->data(), data->size());
    waz_files_ = group("WazaGroup.grp", 3, 1);
    mech_files_ = group("MekaGroup.grp", 2, 0);
    sprite_files_ = group("SpriteGroup.grp", 2, 1);
    if (const auto data = files_.read("MapGroup.grp")) arenas_ = ArenaIndex::parse(data->data(), data->size());
    return !waz_files_.empty();
}

const WazFile* BaldrBattle::attacks(int group) {
    if (group < 0 || group >= static_cast<int>(waz_files_.size()) || !waz_files_[group]) return nullptr;
    auto it = waz_.find(group);
    if (it == waz_.end()) {
        const auto data = files_.read((*waz_files_[group])[2] + ".waz");
        it = waz_.emplace(group, data ? WazFile::parse(data->data(), data->size(), format_) : nullptr).first;
    }
    return it->second.get();
}

const BaldrMech* BaldrBattle::mech(int row) {
    if (row < 0 || row >= static_cast<int>(mech_files_.size()) || !mech_files_[row]) return nullptr;
    auto it = mechs_.find(row);
    if (it == mechs_.end()) {
        const auto data = files_.read((*mech_files_[row])[0] + ".mek");
        it = mechs_.emplace(row, data ? BaldrMech::parse(data->data(), data->size(), format_) : nullptr).first;
    }
    return it->second.get();
}

const BaldrMech* BaldrBattle::mech_file(int row) {
    load_groups();
    return mech(row);
}

const std::string* BaldrBattle::sprite_of(int group) const {
    if (group < 0 || group >= static_cast<int>(sprite_files_.size()) || !sprite_files_[group]) return nullptr;
    return &(*sprite_files_[group])[0];
}

void BaldrBattle::load_arena(int row) {
    arena_.reset();
    tiles_.clear();
    alive_.clear();
    solids_.clear();
    for (const auto& o : objects_)
        if (o->kind == kThing) o->gone = true;
    if (!arenas_ || row < 0 || row >= static_cast<int>(arenas_->rows.size()) || !arenas_->rows[row].flag) return;
    std::string file = arenas_->rows[row].texts[2];
    if (file.size() < 4 || file.compare(file.size() - 4, 4, ".map") != 0) file += ".map";
    if (const auto data = files_.read(file)) arena_ = ArenaFile::parse(data->data(), data->size());
    if (!arena_) return;
    // Tiles that lie side by side in the sheet too are one rectangle.
    const int w = arena_->width, h = arena_->height;
    std::map<std::pair<int, int>, size_t> above; // {x, w}: the rectangle that ends over this row
    for (int y = 0; y < h; ++y) {
        std::map<std::pair<int, int>, size_t> here;
        for (int x = 0; x < w;) {
            const auto& c = arena_->cells[static_cast<size_t>(y) * w + x].values;
            int n = 1;
            while (x + n < w) {
                const auto& d = arena_->cells[static_cast<size_t>(y) * w + x + n].values;
                if (d[1] != c[1] || d[0] != c[0] + n * 16) break;
                ++n;
            }
            auto up = above.find({x, n});
            if (up != above.end() && tiles_[up->second].sx == c[0] && tiles_[up->second].sy + tiles_[up->second].h == c[1]) {
                tiles_[up->second].h += 16;
                here[{x, n}] = up->second;
            } else {
                here[{x, n}] = tiles_.size();
                tiles_.push_back({c[0], c[1], x * 16, y * 16, n * 16, 16});
            }
            x += n;
        }
        above = std::move(here);
    }
    // Some of its pictures are things: a door, a box, a pillar (Dive2 0x57f960).
    int id = 0;
    for (size_t i = 0; i < arena_->sections_f[0].size(); ++i) {
        const auto& v = arena_->sections_f[0][i].values;
        for (const auto& record : arenas_->rows[row].records) {
            int32_t n[4]; // picture, group and attack
            std::memcpy(n, record.bytes.data(), sizeof n);
            if (n[0] != v[0]) continue;
            if (add_thing(id++, n[1], n[2], v[1], v[2], 0)) alive_.insert(i);
            break;
        }
    }
}

bool BaldrBattle::add_thing(int id, int group, int attack, int x, int y, int z) { // Dive2 0x57f7d0
    Object o;
    o.id = id;
    o.kind = kThing;
    o.side = -1;
    o.hp = 0, o.hp_max = 0; // its attack says how much
    o.stops.fill(1);
    if (!begin_attack(o, group, attack, 0)) return false;
    Object& t = make(std::move(o));
    put(t, x, y, z);
    run_block(t);
    run_costs(t);
    pick_frame(t);
    return true;
}

BaldrBattle::Object* BaldrBattle::find(int id) {
    for (const auto& o : objects_)
        if (o->id == id && !o->gone && id >= 0 && o->kind != kThing) return o.get();
    return nullptr;
}

BaldrBattle::Object* BaldrBattle::thing(int id) {
    for (const auto& o : objects_)
        if (o->id == id && !o->gone && o->kind == kThing) return o.get();
    return nullptr;
}

void BaldrBattle::see_things() {
    solids_.clear();
    for (const auto& o : objects_) {
        if (o->kind != kThing || o->gone) continue;
        if (const auto box = box_of(*o, 0)) solids_.push_back({*box, o->like_mech});
        if (const auto tall = box_of(*o, 4); tall && !solids_.empty()) solids_.back().box.high = px(o->z) + px(o->y) - tall->top;
    }
}

const BaldrBattle::Object* BaldrBattle::by_serial(int serial) const {
    for (const auto& o : objects_)
        if (o->serial == serial && !o->gone) return o.get();
    return nullptr;
}

BaldrBattle::Object& BaldrBattle::make(Object o) {
    o.serial = ++serial_;
    objects_.push_back(std::make_unique<Object>(std::move(o)));
    return *objects_.back();
}

void BaldrBattle::put(Object& o, int x, int y, int z) { // 0x527c30, px
    o.x = x * kOne, o.y = y * kOne, o.z = std::max(z, o.floor) * kOne;
}

int BaldrBattle::own_speed(const Object& o, int motion) const { // 0x536fb0
    if (!o.mech) return 0;
    if (motion < 0) motion = o.motion;
    const auto& n = o.mech->numbers;
    switch (motion) {
    case kWalk: return n[15] * o.now(kWalks) / 100;
    case kDash: case kJump: case 6: return n[16] * o.now(kDashes) / 100;
    case kSearch: return n[17] * o.now(kSearches) / 100;
    case kBoost: return n[18] * o.now(kBoosts) / 100;
    default: return 0;
    }
}

// What its last attack made of it is over (0x525e80 .. 0x525f90).
void BaldrBattle::reset_attack(Object& o) {
    for (int i = 0; i < 9; ++i)
        if (i != 3) o.rates[i] = 100;
    o.inertia = o.counter = o.damage_rate = o.depth = 0;
    o.shadow = o.zoom_x = o.zoom_y = 256;
    o.invincible = false;
    o.vector_speed = o.vector_add = o.want_add = 0;
    o.turn = o.turn_kept = 100 * kOne;
    o.vector_turn = o.vector_turn_kept = 3600 * kOne;
    o.floor = 0;
    o.armour_seen = 0;
}

void BaldrBattle::start_weapon(Object& o, int weapon, int variant) { // 0x538a10
    if (!o.mech || weapon < 0 || weapon >= static_cast<int>(o.mech->weapons.size()) || !o.mech->weapons[weapon].present) return;
    const auto& n = o.mech->weapons[weapon].numbers;
    if (o.weapon >= 0) o.motion = kStand;
    reset_attack(o);
    o.gravity = std::max(o.gravity, 51200);
    o.weapon = weapon;
    o.arms = &o.mech->weapons[weapon];
    o.guard_wait = 150;
    o.pending = 3, o.pending_a = n[0], o.pending_b = n[1] + variant, o.pending_c = 0;
}

// 0x536f70 and what the motions do when they start (CMotion*: 0x5476d0, 0x547c60, 0x543410, 0x547170 ...).
void BaldrBattle::set_motion(Object& o, int motion, int phase) {
    if (!o.mech) return;
    o.motion = motion;
    o.motion_frames = 0;
    o.motion_step = motion == 7 && random(2) ? 2 + random(2) : 0;
    reset_attack(o);
    if (!o.running || motion != kPose) o.weapon = -1;
    o.stops = {2, 3, 0, 0, 3, 3, 0, 0, 3};
    if (motion >= 7 && motion <= 10) o.stops = {1, 1, 0, 0, 1, 1, 0, 0, 1};
    o.vector_speed = 0;
    if (!fighting_ && (motion == kStand || motion == 6) && // a leap ends where it comes down
        (o.queue_at < 0 || (o.queue[o.queue_at].kind != kGo && o.queue[o.queue_at].kind != kGoBy)))
        o.move.speed = 0;
    o.gravity = std::max(o.gravity, 51200);
    if (motion == 10) o.rise = 0;
    if (motion != 7 && motion != 8 && std::abs(o.knock.slow) < kOne / 2) o.knock.slow = 102; // 0x539ea6, 0x545730, 0x5469db: it slides to a stop
    int entry = -1;
    switch (motion) {
    case kStand: entry = 0; break;
    case kWalk:
        entry = 2 + o.walk_side;
        o.walk_side ^= 1;
        break;
    case kDash: case kSearch: case kBoost: { // 0x543130, 0x544d30, 0x543d80: those it has of the three
        const int first = motion == kDash ? 4 : motion == kSearch ? 7 : 10;
        o.motion_step = phase * 2 + 1;
        entry = first + phase;
        if (o.mech->motions[entry][1] < 0) --o.motion_step; // no attack of its own: pictures (step_motion)
        break;
    }
    case kWakeUp: entry = o.from_front ? 23 : 22; break;
    case kPose: clear_attack(o); return;
    default: break;
    }
    if (entry < 0 || o.mech->motions[entry][1] < 0) {
        clear_attack(o);
        return;
    }
    o.pending = 3, o.pending_a = o.mech->motions[entry][0], o.pending_b = o.mech->motions[entry][1], o.pending_c = 0;
}

void BaldrBattle::aim(Object& o, Pointer& p) { // 0x534fd0
    const Object* there = nullptr;
    switch (p.mode) {
    case Aim::Point: p.angle = angle_to(p.x - px(o.x), p.y - px(o.y)); break;
    case Aim::Object: case Aim::ObjectOnce:
        there = by_serial(p.object);
        if (!there) return;
        p.x = px(there->x), p.y = px(there->y);
        p.angle = angle_to(p.x - px(o.x), p.y - px(o.y));
        break;
    case Aim::Moving:
        if (o.move.speed == 0) return;
        p.angle = o.move.angle;
        break;
    case Aim::Own: p.angle = o.angle; break;
    default: break;
    }
    if (p.mode == Aim::Point || there) p.distance = static_cast<int>(std::lround(std::hypot(p.x - px(o.x), p.y - px(o.y))));
}

int BaldrBattle::start_step(Object& o, int index) { // 0x529910, 0x787a98
    if (index < 0 || index >= static_cast<int>(o.queue.size())) return -1;
    o.queue_at = index;
    Step& s = o.queue[index];
    s.count = 0;
    s.frames = 0;
    auto arg = [&](size_t i, int none = 0) { return i < s.args.size() ? s.args[i] : none; };
    auto turn = [&](int speed, int unit) {
        if (speed != kKeep) o.turn = o.turn_kept = speed < 0 ? -kOne : speed * unit * kOne;
    };
    switch (s.kind) {
    case kRepeat: { // {entry, times left, times}
        while (s.args.size() < 3) s.args.push_back(arg(1));
        if (s.args[1] == 0) {
            s.args[1] = s.args[2];
            return 1;
        }
        if (s.args[1] > 0) --s.args[1];
        o.queue_at = s.args[0] - 1;
        return 1;
    }
    case kGo: case kGoBy: { // {x, y, motion, speed, face where it goes}
        const int x = px(o.x), y = px(o.y);
        const bool by = s.kind == kGoBy;
        o.goes.mode = Aim::Point;
        o.goes.x = arg(0) == kKeep ? x : by ? x + arg(0) : arg(0);
        o.goes.y = arg(1) == kKeep ? y : by ? y + arg(1) : arg(1);
        if (arg(4) == 1) o.faces.mode = Aim::Moving;
        static constexpr int kMotions[6] = {kStand, kWalk, kDash, kSearch, kBoost, kPose}; // 0x1250
        if (arg(2) >= 0 && arg(2) < 6 && o.motion != kMotions[arg(2)]) set_motion(o, kMotions[arg(2)]);
        const int speed = arg(3) == kOwn ? own_speed(o, -1) : arg(3);
        o.move.speed = speed * kOne;
        o.move.slow = 0;
        s.from[0] = speed;
        return 0;
    }
    case kSlide: case kSlideBy: { // {frames, x, y, z}
        const int now[3] = {px(o.x), px(o.y), px(o.z)};
        for (int i = 0; i < 3; ++i) {
            const int to = arg(i + 1);
            s.from[i] = now[i];
            s.to[i] = to == kKeep ? now[i] : s.kind == kSlideBy ? now[i] + to : to;
        }
        s.frames = arg(0);
        if (s.frames > 0) return 0;
        put(o, s.to[0], s.to[1], s.to[2]);
        return 1;
    }
    case kLeap: // {how high, gravity, angle, speed}
        o.motion = kJump;
        o.vector_speed = 0;
        clear_attack(o);
        if (arg(0) != kKeep) o.rise = arg(0) * kOne;
        o.gravity = 51200;
        o.rates[3] = o.rates[4] = 100;
        if (arg(1) != kKeep) o.rates[3] = arg(1) == kOwn ? 50 : arg(1);
        if (arg(3) != 0) {
            o.goes.mode = Aim::Angle;
            o.goes.angle = arg(2) * kOne;
            o.move.speed = (arg(3) == kOwn ? own_speed(o, kDash) : arg(3)) * kOne;
            o.move.slow = 0;
        }
        return 1;
    case kFacePoint: // {frames, x, y, turn}
        o.faces.mode = Aim::Point, o.faces.x = arg(1), o.faces.y = arg(2);
        turn(arg(3), 1);
        s.frames = arg(0);
        return s.frames <= 0 ? 1 : 0;
    case kFaceAngle: // {frames, angle, turn}
        o.faces.mode = Aim::Angle, o.faces.angle = arg(1) * kOne;
        turn(arg(2), 10);
        s.frames = arg(0);
        return s.frames <= 0 ? 1 : 0;
    case kFaceObject: // {frames, whom, turn}
        if (const Object* there = find(arg(1))) o.faces.mode = Aim::Object, o.faces.object = there->serial;
        else return 1;
        turn(arg(2), 10);
        s.frames = arg(0);
        return s.frames <= 0 ? 1 : 0;
    case kFaceWay: // {frames, turn}
        o.faces.mode = Aim::Moving;
        turn(arg(1), 10);
        s.frames = arg(0);
        return s.frames <= 0 ? 1 : 0;
    case kZoom: // {frames, from, to}
        s.frames = arg(0);
        s.from[0] = arg(1) == kKeep ? o.base_x : arg(1);
        s.to[0] = arg(2) == kKeep ? o.base_x : arg(2);
        if (s.frames > 0) return 0;
        o.base_x = o.base_y = s.to[0];
        return 1;
    case kFloor: o.floor = arg(0); return 1;
    case kShade: o.shadow = arg(0); return 1;
    case kWeapon:
        start_weapon(o, arg(0), arg(1));
        if (counts_ && o.weapon == arg(0)) {
            begin_costs(o, o.weapon);
            if (arg(2, kKeep) >= 0) o.heat_add = arg(2) * 100; // Dive2 0x5548df
        }
        return 0;
    case kSpring: // {up: tenths, gravity}
        if (arg(0) != kKeep) o.rise = arg(0) * kOne / 10;
        if (arg(1) != kKeep) o.gravity = arg(1) == kOwn ? 51200 : arg(1) * kOne;
        return 1;
    case kAttack:
        want_attack(o, arg(0), arg(1), arg(2));
        return 0;
    case kGetUp: set_motion(o, kWakeUp); return 1;
    case kBlown: // {stop, stun, speed, slow, up: tenths, gravity %} (0x53ff70)
        o.stop = arg(0);
        o.stun = arg(1);
        o.knock.angle = (o.faces.angle + 180 * kOne) % (360 * kOne);
        o.knock.speed = arg(2) * kOne / 10, o.knock.slow = arg(3) * kOne / 10;
        o.hurt = 1;
        if (arg(4) != 0) {
            o.rise = arg(4) * kOne / 10;
            o.gravity = 51200, o.rates[3] = arg(5), o.rates[4] = 100;
            o.hurt = 2;
        }
        return 1;
    case kWaitHits:
        s.from[0] = o.hits_made + std::max(1, arg(0));
        return 0;
    case kWaitDown:
        s.frames = arg(0);
        return 0;
    case kAnimation: // {frames, animation, step}
        s.frames = arg(0);
        if (arg(1) != kKeep) o.anim = arg(1);
        o.anim_step = arg(2);
        set_motion(o, kPose);
        return s.frames <= 0 ? 1 : 0;
    case kAppear: case kVanish: // {frames}
        o.look = s.kind == kAppear ? Look::Appear : Look::Vanish;
        o.look_frames = std::max(1, arg(0));
        o.look_at = o.look_phase = 0;
        return 1;
    case kDestroy: o.gone = true; return 1;
    case kBlink:
        s.frames = arg(0);
        o.hidden = true;
        return s.frames <= 0 ? 1 : 0;
    case kKeys: // {frames, keys}: the buttons are held, 0x100 the first
        s.frames = arg(0);
        return 0;
    case kWaitCold: return 0;
    case kWait: case kWaitStill:
        s.frames = arg(0);
        return 0;
    default: return 1;
    }
}

bool BaldrBattle::step_done(Object& o, Step& s) { // 0x53e370, 0x787b28
    switch (s.kind) {
    case kGo: case kGoBy:
        if (o.goes.distance > s.from[0]) return s.from[0] <= 0; // it never gets there
        put(o, o.goes.x, o.goes.y, px(o.z));
        o.move.speed = 0;
        if (const auto next = o.queue_at + 1; o.motion != kPose &&
            (next >= static_cast<int>(o.queue.size()) || (o.queue[next].kind != kGo && o.queue[next].kind != kGoBy)))
            o.next_motion = kStand;
        return true;
    case kSlide: case kSlideBy: {
        const int n = std::min(s.count, s.frames);
        put(o, s.from[0] + (s.to[0] - s.from[0]) * n / s.frames, s.from[1] + (s.to[1] - s.from[1]) * n / s.frames,
            s.from[2] + (s.to[2] - s.from[2]) * n / s.frames);
        return s.count >= s.frames;
    }
    case kZoom:
        o.base_x = o.base_y = s.from[0] + (s.to[0] - s.from[0]) * std::min(s.count, s.frames) / s.frames;
        return s.count >= s.frames;
    case kBlink:
        if (s.count < s.frames) return false;
        o.hidden = false;
        return true;
    case kWaitStill: // it stands and nothing of it goes on (0x536c20)
        return (o.motion == kStand || o.motion == kPose) && o.pending == 0 && s.count >= s.frames;
    case kWaitDown: // it lies, or nothing will bring it down
        return s.count >= s.frames && ((o.motion == 10 && o.motion_step == 11) || (s.count > 60 && !helpless(o)));
    case kKeys: { // Dive1 0x540310
        const bool over = s.count >= s.frames;
        o.held = o.pressed = over || s.args.size() < 2 ? 0 : static_cast<unsigned>(s.args[1]) >> 8 & 15;
        return over;
    }
    case kWaitCold: // Dive1 0x540620: its heat has come down to so many hundreds
        return (o.heat + 99) / 100 <= (s.args.empty() ? 0 : s.args[0]);
    case kWaitHits: return o.hits_made >= s.from[0] || (!o.running && s.count > 60) || s.count > 600;
    default: return s.count >= s.frames;
    }
}

void BaldrBattle::run_queue(Object& o) { // 0x52a080
    aim(o, o.goes);
    o.move.angle = o.goes.angle;
    aim(o, o.faces);
    o.want = o.faces.angle;
    o.want_add = 0;
    if (o.queue_at < 0) return;
    if (!step_done(o, o.queue[o.queue_at])) return;
    for (int guard = 0; guard < 1000; ++guard) {
        const int r = start_step(o, o.queue_at + 1);
        if (r == 0) {
            aim(o, o.goes);
            o.move.angle = o.goes.angle;
            aim(o, o.faces);
            o.want = o.faces.angle;
            return;
        }
        if (r < 0) break;
    }
    o.queue.clear();
    o.queue_at = -1;
}

void BaldrBattle::step_look(Object& o) { // 0x5325f0, 0x532830
    if (o.look != Look::Appear && o.look != Look::Vanish) return;
    const int phases = o.look == Look::Appear ? o.look_frames / 5 + o.look_frames : o.look_frames / 2 + o.look_frames;
    if (++o.look_at < phases) return;
    if (o.look == Look::Vanish) {
        o.hidden = o.left = true;
        happened(6, kKeep); // are they all?
    } else {
        o.left = false;
    }
    o.look = Look::Plain;
}

// 0x247 → 0x588a10: an attack's own picture and way, where the script wants it.
void BaldrBattle::throw_attack(const std::vector<int>& args) {
    auto I = [&](size_t i) { return i < args.size() ? args[i] : 0; };
    Object o;
    o.kind = I(0) == 6 ? 3 : I(0) == 0 ? 2 : 1;
    o.side = 2; // against everybody
    o.hp = o.hp_max = 100;
    o.shadow = 0;
    o.angle = o.want = o.vector_angle = o.vector_want = I(5) * kOne;
    o.faces.angle = o.angle;
    o.vector_speed = I(6) * kOne;
    o.rise = I(8) * kOne;
    o.gravity = I(9) * kOne;
    o.base_x = o.base_y = I(7);
    Object& made = make(std::move(o));
    put(made, I(2), I(3), I(4));
    if (!begin_attack(made, I(0), I(1), 0)) {
        made.gone = true;
        return;
    }
    run_block(made);
    pick_frame(made);
}

std::optional<int> BaldrBattle::command(uint32_t id, const std::vector<int>& args) {
    if (id == kSurvival) {
        if (!started_) return std::nullopt;
        set_survival(args);
        commands_.push_back({static_cast<int>(id)});
        commands_.back().insert(commands_.back().end(), args.begin(), args.end());
        return 0;
    }
    if ((id < 0x1b3 || id > 0x285) && (format_ != BaldrFormat::DiveX || id < 0x9f4 || id > 0xa9d)) return std::nullopt;
    if (id == 0x1e0) commands_.clear();
    if (id == 0x1e0 || id == 0x1e2 || id == 0x1e5) held_ = false;
    auto result = fight(id, args);
    if (!result) result = act(id, args);
    if (!result || !started_) return result;
    const bool asks = (id < 0x1e0 && id != 0x1d3 && id != 0x1d4) || id == 0x1e2 || id == 0x1e7 || id == 0x284 || id == 0x285 || id == 0x22e || id == 0x22f || (id >= 0x230 && id <= 0x232);
    if (!asks) {
        std::vector<int> line{static_cast<int>(id)};
        line.insert(line.end(), args.begin(), args.end());
        commands_.push_back(std::move(line));
    }
    return result;
}

// A story can still ask for a mech's heat (0x22f) after combat. Replaying
// the scene restores position and HP but does not simulate the attacks.
std::vector<BaldrBattle::Heat> BaldrBattle::residual_heat() const {
    std::vector<Heat> heat;
    if (!fighting_)
        for (const auto& o : objects_)
            if (o->kind == 0 && !o->gone && o->id >= 0)
                heat.push_back({o->id, o->mech_row, o->heat, o->heat_max});
    return heat;
}

void BaldrBattle::restore_heat(Heat heat) {
    if (fighting_ || heat.value < 0) return;
    Object* o = find(heat.id);
    if (!o || o->kind != 0 || o->mech_row != heat.mech || o->heat_max != heat.limit) return;
    if (heat.value <= 3LL * o->heat_max) o->heat = heat.value;
}

void BaldrBattle::replay(const std::vector<std::vector<int>>& commands) {
    commands_.clear();
    objects_.clear();
    arena_.reset();
    tiles_.clear();
    alive_.clear();
    solids_.clear();
    camera_ = Camera{};
    started_ = fighting_ = opened_ = counts_ = held_ = false;
    for (const auto& line : commands) {
        if (line.empty()) continue;
        if (line[0] == 0x1e2) { // a fight that is over: who is left, and where
            restore_fight(line);
            commands_.push_back(line);
            continue;
        }
        command(static_cast<uint32_t>(line[0]), {line.begin() + 1, line.end()});
        if (line[0] == 0x275) finish_acting();
    }
}

void BaldrBattle::create(int id, int side, int row, int level, int hp, bool player) { // 0x586080
    const BaldrMech* m = mech(row);
    if (!m || find(id)) return;
    Object o;
    o.id = id;
    o.mech = m;
    o.mech_row = row;
    o.player = player;
    o.side = side;
    o.gravity = 51200;
    o.sprite = sprite_of(m->sprite());
    Object& made = make(std::move(o));
    arm(made, level_of(side, level), hp);
    set_motion(made, kStand);
    change(made);
    run_block(made);
    pick_frame(made);
}

void BaldrBattle::take_control(Object& o, bool player) {
    if (player)
        for (const auto& p : objects_) p->player = false;
    o.player = player;
    o.move_mind = o.attack_mind = Object::Thinking{};
}

std::optional<int> BaldrBattle::act(uint32_t id, const std::vector<int>& args) {
    auto I = [&](size_t i) { return i < args.size() ? args[i] : 0; };
    auto whole_turn = [](int speed) { return speed < 0 ? -kOne : speed * 10 * kOne; };
    if (id == 0x1e0) { // 0x585d20: a battle begins
        objects_.clear();
        arena_.reset();
        tiles_.clear();
        camera_ = Camera{};
        slow_from_ = slow_to_ = 0;
        slow_time_ = slow_at_ = 1;
        ramp_ = ramp_at_ = 0;
        frame_ticks_ = 1;
        fighting_ = false;
        goals_.clear();
        waves_.clear();
        goal_ = goal_end_ = ending_ = -1;
        intro_ = 0;
        own_hand_ = false;
        survival_ = false;
        survivor_hp_ = survivor_force_ = -1;
        record_ = Record{};
        started_ = load_groups();
        return 0;
    }
    if (!started_) return std::nullopt;
    if (id == 0x1e3) { // 0x586740: the fight is over; who is left stands still, for the scene to go on
        camera_ = Camera{};
        for (const auto& p : objects_) {
            Object& o = *p;
            if (o.kind != 0) continue;
            o.queue.clear();
            o.queue_at = -1;
            o.move.speed = 0;
            o.goes = o.faces = Pointer{};
            o.faces.angle = o.want = o.angle;
            if (o.motion != kStand) set_motion(o, kStand);
        }
        return 0;
    }
    if (id == 0x1f3) { // 0x585ee0 (row of MapGroup.grp)
        load_arena(I(0));
        return 0;
    }
    if (id == 0x1eb) { // 0x585e10 (time, slow from, to, how long it comes up to it)
        const double now = slow_from_ + (slow_to_ - slow_from_) * slow_at_ / std::max(1, slow_time_);
        slow_from_ = I(1) == kKeep ? now : I(1);
        slow_to_ = I(2);
        slow_time_ = std::max(1, I(0));
        slow_at_ = I(0) <= 0 ? slow_time_ : 0;
        if (I(3) != kKeep) ramp_ = I(3), ramp_at_ = 0;
        return 0;
    }
    if (id == 0x1fc) return !thing(I(0)) && add_thing(I(0), I(1), I(2), I(3), I(4), I(5)) ? 1 : 0; // Dive2 0x59d3e0
    if (id == 0x1fd || (id >= 0x1fe && id <= 0x203)) { // things of the arena (Dive2 0x59eea0 .. 0x59e460, 0x59c340 .. 0x59c390)
        if (id == 0x1ff || id == 0x1fe) { // Dive2's 0x1ff takes them away, the other only forgets them
            for (const auto& o : objects_)
                if (o->kind == kThing && o->named && (o->id == I(0) || I(0) == -999)) o->named = false, o->gone = o->gone || id == 0x1ff;
            sweep();
            return 1;
        }
        Object* o = thing(I(0));
        if (!o) return 0;
        switch (id) {
        case 0x1fd: o->named = true; return 1;
        case 0x200: // who aims at it, and how much; DiveX counts the sides from 1
            if (const int side = I(1) - (format_ == BaldrFormat::DiveX ? 1 : 0); side == 0 || side == 1) o->wanted[side] = true;
            return 0;
        case 0x201: o->safe = I(1) == 0; return 0;
        case 0x202: o->like_mech = I(1) != 0; return 0;
        default: return o->hp_max > 0 ? o->hp * 100 / o->hp_max : 0;
        }
    }
    if (id == 0x1f5) { // 0x586ea0: the camera goes with somebody
        const Object* o = find(I(0));
        camera_.object = o ? o->serial : -1;
        camera_.dx = camera_.dy = INT32_MAX; // from where it is now
        return 0;
    }
    if ((id == 0x211 && format_ == BaldrFormat::DiveX) || id == 0xa12) { // DiveX 0x672310 (id, 1 with the player 2 against, mech, level, x, y, z, angle)
        const size_t before = objects_.size();
        create(I(0), I(1) == 2 ? 1 : 0, std::max(I(2), 0), I(3), 100, false);
        if (objects_.size() == before) return 0;
        Object& o = *objects_.back();
        if (id == 0xa12) o.hidden = true; // until it is put somewhere
        else put(o, I(4), I(5), I(6)), o.angle = o.want = o.faces.angle = I(7) * kOne, pick_frame(o);
        return 1;
    }
    if (id == 0x211) { // 0x587680 (id, mech, -1 the player -2 with them -3 against, x, y, z, angle, level, hp %)
        const size_t before = objects_.size();
        create(I(0), I(2) == -3 ? 1 : 0, I(1), I(7), I(8), I(2) == -1);
        if (objects_.size() == before) return 0;
        Object& o = *objects_.back();
        put(o, I(3), I(4), I(5));
        o.angle = o.want = o.faces.angle = I(6) * kOne;
        pick_frame(o);
        return 1;
    }
    if (id == 0x212 || id == 0xa13) { // 0x587780 (id, or -1 the player, -2 theirs, -3 the others, -999 everybody); DiveX: -3 theirs, -4 the others
        const int theirs = id == 0xa13 ? -3 : -2;
        for (const auto& o : objects_)
            if (o->kind != kThing && (o->id == I(0) || I(0) == -999 || (o->kind == 0 && ((I(0) == -1 && o->player) || (I(0) == theirs && o->side == 0 && !o->player) ||
                                                                   (I(0) == theirs - 1 && o->side == 1)))))
                o->gone = true;
        sweep();
        return 1;
    }
    if (id == 0x213) return find(I(0)) ? 1 : 0; // Dive2 0x59dbe0
    // Files read or let go before their time; what a script waits for of the introductions of a fight (0x5a0040 .. 0x5a01e0).
    if (id == 0x9f4 || id == 0xa1d || id == 0xa1e || (id >= 0x276 && id <= 0x278)) return 0;
    if (id == 0x233 || id == 0x234) { // 0x586d60: everybody starts what they are to do; 0x586e20: one of them
        for (const auto& o : objects_)
            if (!o->queue.empty() && o->queue_at < 0 && (id == 0x233 || o->id == I(0))) {
                o->queue_at = -1;
                int r = 0;
                for (int at = 0; (r = start_step(*o, o->queue_at + 1)) > 0 && at < 1000; ++at) {}
                if (r < 0) o->queue.clear(), o->queue_at = -1;
            }
        return 0;
    }
    if (id == 0x247) {
        throw_attack(args);
        return 0;
    }
    if (id == 0x248) { // what was thrown goes
        for (const auto& o : objects_)
            if (o->kind != 0 && o->kind != kThing) o->gone = true;
        sweep();
        return 0;
    }
    if (id == 0x275) return 0;

    const bool of_object = (id >= 0xa14 && id <= 0xa59) || (id >= 0x214 && id <= 0x232) || (id >= 0x235 && id <= 0x244) || (id >= 0x260 && id <= 0x274);
    if (!of_object) return std::nullopt;
    Object* o = find(I(0));
    if (!o) return 0;
    const std::vector<int> rest(args.begin() + 1, args.end());
    auto queue = [&](int kind) {
        o->queue.push_back({kind, rest, 0, 0, {}, {}});
        return 0;
    };
    switch (id) {
    case 0x214: put(*o, I(1), I(2), I(3)); return 0; // 0x584fb0
    case 0x215: // 0x584fc0 (angle, turn: -1 at once)
        o->faces.mode = Aim::Angle, o->faces.angle = o->want = I(1) * kOne;
        if (I(2) == -1) o->angle = o->want;
        if (I(2) != kKeep) o->turn = o->turn_kept = whole_turn(I(2));
        pick_frame(*o);
        return 0;
    case 0x216:
        o->faces.mode = Aim::Point, o->faces.x = I(1), o->faces.y = I(2);
        if (I(3) != kKeep) o->turn = o->turn_kept = whole_turn(I(3));
        return 0;
    case 0x217: // 0x585080
        if (const Object* there = find(I(1))) o->faces.mode = Aim::Object, o->faces.object = there->serial;
        if (I(2) != kKeep) o->turn = o->turn_kept = whole_turn(I(2));
        return 0;
    case 0x218:
        o->faces.mode = Aim::Moving;
        if (I(1) != kKeep) o->turn = o->turn_kept = whole_turn(I(1));
        return 0;
    case 0x21a: o->base_x = o->base_y = I(1); return 0;
    case 0x21b: // 0x58af90 (animation, step)
        if (I(1) != kKeep) o->anim = I(1);
        o->anim_step = I(2);
        set_motion(*o, kPose);
        pick_frame(*o);
        return 0;
    case 0x21c: // 0x585250: its strength in tens, whatever the most is
        o->hp = I(1) * 10;
        return 0;
    case 0x21d: // Dive2 0x5a26c0: the most of it; DiveX 0x6749c0: what it has
        if (format_ == BaldrFormat::DiveX) {
            o->hp = I(1) * 10;
            return 0;
        }
        o->hp_max = std::max(1, I(1) * 10);
        if (const int hard = difficulty ? difficulty() : 2; o->side != 1 && hard >= 3) o->hp_max += (hard - 2) * 1000;
        o->hp = std::min(o->hp, o->hp_max);
        return 0;
    case 0xa37: o->hp = I(1) * 10; return 0;
    case 0x21e: case 0xa38: // 0x585280: so much more
        o->hp = std::min(o->hp + I(1), std::max(o->hp_max, o->hp));
        return 0;
    case 0x21f: o->force = I(1) * 100; return 0; // 0x58afd0
    case 0x220: // 0x58b000: which of its minds
        o->mind = I(1);
        o->move_mind = o->attack_mind = Object::Thinking{};
        return 0;
    case 0x221: { // Dive2 0x5a27d0: its level
        const int force = o->force;
        arm(*o, level_of(o->side, I(1)), 100);
        o->force = std::max(force, o->force);
        return 0;
    }
    case 0x22c: case 0x22d: { // Dive2 0x5a2870 (which, percent), DiveX 0x674ad0 (which + 3, how much more)
        const bool x = format_ == BaldrFormat::DiveX;
        const int which = I(1) - (x ? 3 : 0);
        if (which < 0 || which >= kBonuses) return 0;
        int& now = o->bonus[which];
        if (id == 0x22d) now += I(2);
        else now = I(2) + (x && which != kDesperate ? 100 : 0);
        now = std::max(now, 0);
        return 0;
    }
    case 0x219: // 0x585120 (angle, speed, slow: tenths, up: tenths, gravity %): it is pushed
        o->search.angle = I(1) * kOne, o->search.speed = I(2) * kOne / 10, o->search.slow = I(3) * kOne / 10;
        if (I(4) != 0) o->rise = I(4) * kOne / 10, o->gravity = 51200, o->rates[3] = I(5), o->rates[4] = 100;
        return 0;
    case 0xa14: // DiveX 0x671690 (x, y, z, angle)
        put(*o, I(1), I(2), I(3));
        o->angle = o->want = o->faces.angle = I(4) * kOne;
        o->hidden = false;
        pick_frame(*o);
        return 0;
    case 0xa15: take_control(*o, I(1) >= 0); return 0; // DiveX 0x629120
    case 0xa59: return queue(kSpring);
    case 0x223: o->hidden = I(1) == 0; return 0; // 0x585290
    case 0x224: // 0x5852b0 (percent, ?)
        o->look = I(1) > 0 ? Look::Faint : Look::Plain;
        o->look_frames = I(1);
        return 0;
    case 0x22e: return o->hp_max > 0 ? static_cast<int>(static_cast<int64_t>(o->hp) * 100 / o->hp_max) : 0;
    case 0x22f: return o->heat * 100 / std::max(1, o->heat_max); // 0x586b60
    case 0x230: return px(o->x);
    case 0x231: return px(o->y);
    case 0x232: return px(o->z);
    case 0x235: return queue(kRepeat);
    case 0x236: return queue(kGo);
    case 0x237: return queue(kGoBy);
    case 0x238: return queue(kSlide);
    case 0x239: return queue(kSlideBy);
    case 0x23a: return queue(kLeap);
    case 0x23b: return queue(kFaceAngle);
    case 0x23c: return queue(kFacePoint);
    case 0x23d: return queue(kFaceObject);
    case 0x23e: return queue(kFaceWay);
    case 0x23f: return queue(kZoom);
    case 0x240: return queue(kFloor);
    case 0x241: return queue(kColour);
    case 0x242: return queue(kFlash);
    case 0x243: return queue(kShade);
    case 0x244: return queue(kSlowness);
    case 0x260: return queue(kWeapon);
    case 0x261: { // Dive2 0x59c6d0: without a variant
        o->queue.push_back({kWeapon, {I(1), 0}, 0, 0, {}, {}});
        return 0;
    }
    case 0x262: return queue(kAttack);
    case 0x263: return queue(kGetUp);
    case 0x264: return queue(kBlown);
    case 0x265: return queue(kAnimation);
    case 0x266: return queue(kAppear);
    case 0x267: return queue(kVanish);
    case 0x268: return queue(kDestroy);
    case 0x269: return queue(kBlink);
    case 0x26a: return queue(kKeys);
    case 0x26b: return queue(kCool);
    case 0x26c: return queue(kWait);
    case 0x26d: return queue(kWaitStill);
    case 0x26e: return queue(kWaitCool);
    case 0x26f: return queue(kWaitJump);
    case 0x270: return queue(kWaitDown);
    case 0x271: return queue(kWaitHits);
    case 0x272: return queue(kWaitHurt);
    case 0x274: return queue(kWaitCold); // Dive2 0x59c900
    default: return 0;
    }
}

bool BaldrBattle::acting() const {
    for (const auto& o : objects_)
        if (o->queue_at >= 0 && !o->gone) return true;
    return false;
}

void BaldrBattle::sweep() { // those that are gone
    for (auto& o : objects_)
        if (o->gone) stop_sound(*o);
    objects_.erase(std::remove_if(objects_.begin(), objects_.end(), [](const auto& o) { return o->gone; }), objects_.end());
}

void BaldrBattle::finish_acting() {
    held_ = false;
    for (int i = 0; i < 20000 && acting(); ++i) step();
}

void BaldrBattle::step() {
    if (!started_ || held_) return;
    ++clock_;
    step_speed();
    see_things();
    if (fighting_) step_fight();
    for (size_t i = 0; i < objects_.size(); ++i) step_object(*objects_[i]);
    for (auto& o : born_) { // what they threw
        run_block(*o);
        pick_frame(*o);
        objects_.push_back(std::move(o));
    }
    born_.clear();
    sweep();
    if (const Object* o = by_serial(camera_.object)) { // 0x429af0: at most 8 px a step nearer
        const int x = px(o->x), y = px(o->y - o->z);
        if (camera_.dx == INT32_MAX) camera_.dx = (camera_.x + 400 - x) * kOne, camera_.dy = (camera_.y + 300 - y) * kOne;
        const double far = std::hypot(camera_.dx, camera_.dy);
        if (far <= 2 * kOne) camera_.dx = camera_.dy = 0;
        else {
            const double go = std::min(far, 8.0 * kOne) / far;
            camera_.dx -= static_cast<int>(camera_.dx * go), camera_.dy -= static_cast<int>(camera_.dy * go);
        }
        camera_.x = x + px(camera_.dx) - 400, camera_.y = y + px(camera_.dy) - 300;
    } else {
        camera_.object = -1;
    }
}

bool BaldrBattle::camera(int& x, int& y) const {
    if (camera_.object < 0 || camera_.dx == INT32_MAX) return false;
    x = camera_.x, y = camera_.y;
    return true;
}

std::vector<BaldrBattle::Sprite> BaldrBattle::sprites() const {
    struct Row { double depth; std::vector<Sprite> parts; };
    std::vector<Row> rows;
    if (arena_) {
        static const std::string none;
        const SpmFile* spm = arena_->trailer_h.empty() ? nullptr : files_.sprite(arena_->trailer_h);
        for (size_t i = 0; i < arena_->sections_f[0].size(); ++i) {
            const auto& v = arena_->sections_f[0][i].values; // animation, x, y
            if (alive_.count(i) || !spm || v[0] < 0 || v[0] >= static_cast<int>(spm->animations.size())) continue;
            const int frame = spm->animations[v[0]].frame_at(clock_, true);
            if (frame < 0) continue;
            rows.push_back({static_cast<double>(v[2]),
                            {{&arena_->trailer_h, frame, static_cast<double>(v[1]), static_cast<double>(v[2]), 1, 1, false, false, 0, 0, 1, 0xFFFFFF, false}}});
        }
    }
    for (const auto& p : objects_) {
        const Object& o = *p;
        if (o.hidden || o.gone || !o.sprite || o.frame < 0) continue;
        const double x = px(o.x), y = px(o.y), z = px(o.z);
        const double zx = o.zoom_x / 256.0 * o.base_x / 100.0, zy = o.zoom_y / 256.0 * o.base_y / 100.0 * o.zoom_y_slow / 100.0;
        if (zx <= 0 || zy <= 0) continue;
        Row row{y + o.depth, {}};
        Sprite s{o.sprite, o.frame, x, y - z, zx, zy, o.flip_x, o.flip_y, 0, o.blit, o.value / 256.0, o.color, false};
        // It comes out of the light and goes back into it (0x5325f0, 0x532830).
        double light = 0, body = 1;
        if (o.look == Look::Appear) {
            const int first = o.look_frames / 5;
            if (o.look_at < first) body = 0, light = (20 + 235.0 * o.look_at / std::max(1, first)) / 255;
            else light = 1 - static_cast<double>(o.look_at - first) / o.look_frames;
        } else if (o.look == Look::Vanish) {
            const int first = o.look_frames / 2;
            if (o.look_at < first) light = static_cast<double>(o.look_at) / std::max(1, first);
            else body = 0, light = 1 - static_cast<double>(o.look_at - first) / o.look_frames;
        } else if (o.look == Look::Faint) {
            body = (100 - o.look_frames) / 100.0;
            s.blit = 0x80, s.value = body;
        }
        const double height = o.shadow - z; // 0x527370
        if (o.shadow > 0 && height > 0 && body > 0)
            row.parts.push_back({o.sprite, o.frame, x, y, zx, zy * 2 / 3, o.flip_x, o.flip_y, 0, 0x20000, std::min(height, 64.0) / 256 * body, 0, true});
        if (body > 0) row.parts.push_back(s);
        if (light > 0) {
            s.blit = 0x2000, s.value = 1;
            const auto c = static_cast<uint32_t>(std::clamp(light, 0.0, 1.0) * 255);
            s.color = (c / 2) << 16 | (c / 2) << 8 | c;
            row.parts.push_back(s);
        }
        rows.push_back(std::move(row));
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.depth < b.depth; });
    std::vector<Sprite> all;
    for (auto& r : rows) all.insert(all.end(), r.parts.begin(), r.parts.end());
    return all;
}

} // namespace nexas
