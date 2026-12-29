#include "baldr_battle.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace nexas {

namespace {

constexpr int kOne = 1024;
constexpr int kNone = -999;

int px(int v) { return (v + kOne / 2) >> 10; }

double radians(int angle) { return angle / static_cast<double>(kOne) * 3.14159265358979323846 / 180; }

// Where CEventHit's numbers are in the file (0x5550f0), as the exe's offsets.
enum HitNumber {
    kHitSides = 0, kHitWhat = 1, kHitAgain = 2, kHitSlow = 4, kHitTimes = 5, kHitEvery = 6, kHitWeaker = 7, kHitLeast = 10,
    kHitArmour = 12, kHitPercent = 13, kHitOwnStop = 14, kHitFlash = 22
};
constexpr int kKnockAdds = 11; // Dive2 and DiveX: 1 and 2 with the attacker's own speed and rise, 4 and 8 what follows is the most
enum KnockPart { kKnockWay = 5, kKnockHowFast = 12, kKnockHowHigh = 13 };
enum WeaponNumber { kWeaponFar = 8 };
enum HitPart { kHitDamage = 7, kHitEffect = 17, kHitGround = 18, kHitAir = 19, kHitFromAir = 20, kHitDown = 21, kHitSound = 30 };
enum KnockNumber { // 0x555e30
    kKnockKind = 0, kKnockStop = 1, kKnockStun = 2, kKnockStunMore = 3, kKnockDown = 4, kKnockSpeed = 5, kKnockSlow = 6,
    kKnockRise = 7, kKnockGravity = 8, kKnockBounce = 9, kKnockBounces = 10
};
enum ThrowPart {
    kThrowAttack = 3, kThrowCount = 4, kThrowEvery = 6, kThrowPlace = 7, kThrowAngle = 8, kThrowAngleAdd = 9, kThrowFar = 10,
    kThrowHigh = 11, kThrowSpread = 13, kThrowTurned = 14, kThrowZoom = 16, kThrowZoomX = 17, kThrowZoomY = 18, kThrowZoomSlow = 19,
    kThrowLook = 21, kThrowDirection = 22, kThrowDirectionAdd = 23, kThrowTurn = 24, kThrowKeeps = 25, kThrowVector = 28,
    kThrowVectorAdd = 29, kThrowVectorTurn = 30, kThrowSpeed = 31, kThrowRise = 32, kThrowGravity = 33, kThrowFloor = 34,
    kThrowInertia = 35, kThrowCounter = 36, kThrowDamage = 37, kThrowShadow = 38, kThrowDepth = 39, kThrowHp = 40
};

bool overlap(int a0, int a1, int b0, int b1) { return a0 < b1 && b0 < a1; }

} // namespace

BaldrBattle::Object* BaldrBattle::by_serial(int serial) {
    for (const auto& o : objects_)
        if (o->serial == serial && !o->gone) return o.get();
    return nullptr;
}

bool BaldrBattle::helpless(const Object& o) const { // 0x536bb0
    return o.hp <= 0 || (o.motion >= 7 && o.motion <= 10) || o.stun > 0 || o.hurt != 0;
}

// A box of the picture it shows, as it is drawn (0x527880).
std::optional<BaldrBattle::Box> BaldrBattle::box_of(const Object& o, int number, int frame) const {
    if (frame < 0) frame = o.frame;
    if (!o.sprite || frame < 0) return std::nullopt;
    const SpmFile* spm = files_.sprite(*o.sprite);
    if (!spm || frame >= static_cast<int>(spm->frames.size())) return std::nullopt;
    for (const SpmBox& b : spm->frames[frame].boxes) {
        if (b.number != number || b.left == b.right || b.top == b.bottom) continue;
        const double zx = o.zoom_x / 256.0 * o.base_x / 100, zy = o.zoom_y / 256.0 * o.base_y / 100;
        int l = static_cast<int>(b.left * zx), r = static_cast<int>(b.right * zx);
        int t = static_cast<int>(b.top * zy), e = static_cast<int>(b.bottom * zy);
        if (o.flip_x) std::tie(l, r) = std::pair{-r, -l};
        if (o.flip_y) std::tie(t, e) = std::pair{-e, -t};
        const int x = px(o.x), y = px(o.y), z = px(o.z);
        const int low = static_cast<int>(b.low * zy), tall = static_cast<int>(b.tall * zy);
        return Box{x + l, y + t, x + r, y + e, z + low, z + (number == 13 ? tall : low + tall)};
    }
    return std::nullopt;
}

// A mech's body, whatever it shows: box 13 of the first picture it has (0x537da0).
std::optional<BaldrBattle::Box> BaldrBattle::body_of(const Object& o) const {
    if (o.kind != 0 || !o.mech) return box_of(o, 0);
    const std::string* name = sprite_of(o.mech->sprite());
    const SpmFile* spm = name ? files_.sprite(*name) : nullptr;
    if (!spm || spm->animations.empty() || spm->animations[0].steps.empty()) return std::nullopt;
    Object base;
    base.x = o.x, base.y = o.y, base.z = o.z;
    base.base_x = o.base_x, base.base_y = o.base_y;
    base.sprite = name;
    auto body = box_of(base, 13, spm->animations[0].steps[0].frame);
    if (body && o.motion == 10 && o.motion_step != 0) body->high = body->low + (body->high - body->low) / 6;
    return body;
}

// One of a picture's places: 1 to 4 where shots leave, 5 to 8 the feet, 9 the link; 10 to 18 the same on the ground (0x57ba40).
void BaldrBattle::point_of(const Object& o, int point, int out[3]) const {
    static constexpr int kBoxes[10] = {-1, 14, 15, 16, 17, 18, 19, 20, 21, 5};
    out[0] = o.x, out[1] = o.y, out[2] = o.z;
    if (point < 1 || point > 18) return;
    const bool ground = point > 9;
    const auto b = box_of(o, kBoxes[ground ? point - 9 : point]);
    if (!b) return;
    const int x = o.flip_x ? b->right : b->left;
    out[0] += (x - px(o.x)) * kOne;
    out[1] += ((ground ? b->top : b->bottom) - px(o.y)) * kOne;
    if (!ground) out[2] += (b->bottom - b->top) * kOne;
}

bool BaldrBattle::place_of(const Object& o, const WazTerm& t, bool second, int out[3], const Object** whom) const { // 0x57c520
    if (whom) *whom = nullptr;
    const int kind = second ? 1 : t.kind();
    if (kind == 2) {
        out[0] = t.v[6] * kOne, out[1] = t.v[7] * kOne, out[2] = 0;
        return true;
    }
    if (kind == 0) return false;
    const Object* there = object_of(o, second ? t.v[10] : t.v[8]);
    if (!there) return false;
    point_of(*there, second ? t.v[11] : t.v[9], out);
    if (whom) *whom = there;
    return true;
}

// Slot 11: it is where somebody is (0x5610b0, 0x52ee00).
void BaldrBattle::place_by_event(Object& o) {
    Value* v = nullptr;
    const WazEvent* e = event_of(o, kWazPosition, v);
    if (!e || e->terms.empty()) return;
    int at[3];
    const WazTerm& t = e->terms[0];
    if (t.kind() == 0) {
        const Object* there = by_serial(o.vector_place);
        if (!there) return;
        point_of(*there, o.place_point, at);
    } else if (!place_of(o, t, false, at)) {
        return;
    }
    o.x = at[0], o.y = at[1], o.z = std::max(at[2], o.floor * kOne);
}

// {group, number, chance in 100, goes on}: the first whose chance comes (0x561d80).
std::string BaldrBattle::sound_of(const WazEvent& e, bool& goes_on) {
    int roll = random(100);
    for (const auto& row : e.rows) {
        if (row.size() < 4) continue;
        if (row[2] <= roll) {
            roll -= row[2];
            continue;
        }
        goes_on = row[3] != 0;
        const size_t g = static_cast<size_t>(row[0]), i = static_cast<size_t>(row[1]);
        return row[0] >= 0 && row[1] >= 0 && g < sound_files_.size() && i < sound_files_[g].size() ? sound_files_[g][i] : std::string();
    }
    return {};
}

void BaldrBattle::stop_sound(Object& o) {
    if (o.sound >= 0) sounds.push_back({{}, o.sound});
    o.sound = -1;
}

// Slot 49: one of a single frame is heard once; another for as long as it is.
void BaldrBattle::run_sounds(Object& o) {
    Value* v = nullptr;
    const WazEvent* e = event_of(o, kWazSound, v);
    if (!e) stop_sound(o);
    if (!e || e->type != 21 || v->now[3] == 0) return;
    bool goes_on = false;
    const std::string name = sound_of(*e, goes_on);
    if (name.empty()) return;
    goes_on = goes_on && e->start != e->end;
    stop_sound(o);
    if (goes_on) o.sound = 800 + o.serial % 100;
    sounds.push_back({name, o.sound});
}

// Slot 45: the shots and the effects (0x55cc00), once a frame.
void BaldrBattle::run_throws(Object& o) {
    Value* v = nullptr;
    const WazEvent* e = event_of(o, kWazEffect, v);
    if (!e || e->type != 17 || o.tick != 0) return;
    if (v->now[1] > 0) {
        v->now[1] -= 1;
        return;
    }
    if (e->values[2] & 1 && o.z > 0) return; // only on the ground
    auto part = [&](int k, double none) {
        const WazEvent* p = e->parts[k].get();
        if (!p) return none;
        const auto& n = p->values;
        double value = p->type >= 2 ? n[1] : n[p->type == 0 || p->type == 1 ? 1 : 0];
        if (p->type >= 2 && n[2] > 0) value += random(n[2]);
        return value;
    };
    const int count = static_cast<int>(part(kThrowCount, 1));
    v->now[1] = part(kThrowEvery, 0);
    const int turn = static_cast<int>(v->now[2]);
    v->now[2] += 1;
    if (e->values[1] == 2 || e->values[1] == 3) return; // the links of a beam: with it
    if (objects_.size() + born_.size() > 600) return;
    const int spread = static_cast<int>(part(kThrowSpread, 0));
    for (int i = 0; i < count; ++i) {
        int add = 0;
        if (count > 1) add = spread == 360 ? -180 + 360 * i / count : -spread / 2 + spread * i / (count - 1);
        if (e->values[7] > 1) add += e->values[8] + (e->values[9] - e->values[8]) * (turn % e->values[7]) / (e->values[7] - 1);
        throw_one(o, *e, add);
    }
}

void BaldrBattle::throw_one(Object& o, const WazEvent& e, int add) {
    const WazEvent* what = e.parts[kThrowAttack].get();
    if (!what) return;
    auto number = [&](int k, double none) { // {from, what is added at random}
        const WazEvent* p = e.parts[k].get();
        if (!p) return none;
        const auto& n = p->values;
        double value = n[1];
        if (p->type >= 2 && n[2] > 0) value += random(n[2]);
        return value;
    };
    auto direction = [&](int k) -> std::optional<int> {
        const WazEvent* p = e.parts[k].get();
        return p && !p->terms.empty() ? angle_of(o, p->terms[0]) : std::nullopt;
    };
    int at[3] = {o.x, o.y, o.z};
    if (const WazEvent* p = e.parts[kThrowPlace].get(); p && !p->terms.empty()) place_of(o, p->terms[0], false, at);
    double way = direction(kThrowAngle).value_or(0) + number(kThrowAngleAdd, 0) * kOne;
    if (const WazEvent* p = e.parts[kThrowAngleAdd].get(); p && p->values[2] > 0) way -= p->values[2] / 2 * kOne;
    const double far = number(kThrowFar, 0) * kOne, a = radians(static_cast<int>(way));
    at[0] += static_cast<int>(-std::sin(a) * far);
    at[1] += static_cast<int>(std::cos(a) * far);
    at[2] += static_cast<int>(number(kThrowHigh, 0) * kOne);

    auto made = std::make_unique<Object>();
    Object& s = *made;
    s.serial = ++serial_;
    s.kind = e.values[1] == 1 ? 3 : e.values[0] == 1 ? 1 : 2;
    s.side = o.side;
    s.parent = o.serial;
    s.owner = o.kind == 0 ? o.serial : o.owner;
    s.target = o.target;
    s.arms = o.arms;
    s.shadow = static_cast<int>(number(kThrowShadow, 0));
    s.x = at[0], s.y = at[1], s.z = std::max(at[2], 0);
    double turned = number(kThrowTurned, 0) + add;
    if (const WazEvent* p = e.parts[kThrowTurned].get(); p && p->type >= 2 && p->values[2] > 0) turned -= p->values[2] / 2;
    double look = number(kThrowDirectionAdd, 0), vector_look = number(kThrowVectorAdd, 0);
    if (const Object* mech = by_serial(s.owner); (e.values[2] & 16) && mech && mech->flip_x)
        turned = -turned, look = -look, vector_look = -vector_look;
    const int vector = direction(kThrowVector).value_or(0);
    s.vector_want = vector + static_cast<int>(turned * kOne);
    s.vector_add = static_cast<int>(vector_look * kOne);
    s.want = direction(kThrowDirection).value_or(s.vector_want + s.vector_add);
    s.want_add = static_cast<int>(look * kOne);
    s.angle = s.want + s.want_add;
    s.vector_angle = s.vector_want + s.vector_add;
    s.turn = s.turn_kept = static_cast<int>(number(kThrowTurn, -1) * kOne);
    s.vector_turn = s.vector_turn_kept = static_cast<int>(number(kThrowVectorTurn, -1) * kOne);
    s.vector_speed = static_cast<int>(number(kThrowSpeed, 0) * kOne);
    s.rise = static_cast<int>(number(kThrowRise, 0) * kOne);
    s.gravity = static_cast<int>(number(kThrowGravity, 0)) * kOne;
    s.floor = static_cast<int>(number(kThrowFloor, 0));
    s.inertia = static_cast<int>(number(kThrowInertia, 0));
    s.counter = static_cast<int>(number(kThrowCounter, 0));
    s.damage_rate = static_cast<int>(number(kThrowDamage, 0));
    s.depth = static_cast<int>(number(kThrowDepth, 0));
    s.hp = s.hp_max = static_cast<int>(number(kThrowHp, 100));
    s.zoom_x = s.zoom_y = static_cast<int>(number(kThrowZoom, 256));
    if (e.parts[kThrowZoomX]) s.zoom_x = static_cast<int>(number(kThrowZoomX, 256));
    if (e.parts[kThrowZoomY]) s.zoom_y = static_cast<int>(number(kThrowZoomY, 256));
    s.zoom_y_slow = static_cast<int>(number(kThrowZoomSlow, 100));
    s.base_x = o.base_x, s.base_y = o.base_y;
    s.grounded = s.z <= 0 && s.rise <= 0;
    if (const WazEvent* p = e.parts[kThrowLook].get(); p && p->type == 13) {
        s.blit = p->values[0] > 0 && p->values[0] < 31 ? 1 << (p->values[0] - 1) : 0;
        s.value = p->values[2];
    }
    if (const WazEvent* p = e.parts[kThrowKeeps].get(); p && !p->terms.empty()) {
        const Object* there = nullptr;
        int place[3];
        if (place_of(o, p->terms[0], false, place, &there) && there)
            s.vector_place = there->serial, s.place_point = p->terms[0].v[9];
    }
    if (!begin_attack(s, what->values[0], what->values[1], 0)) return;
    o.last_shot = s.serial;
    born_.push_back(std::move(made));
}

// Slots 39 and 40: whom its boxes touch (0x55fe50, 0x5602c0), once a frame.
void BaldrBattle::run_hits(Object& o) {
    if (o.tick != 0) return;
    for (auto& [serial, h] : o.hits)
        if (h.wait > 0) --h.wait;
    for (int k = 0; k < 2; ++k) {
        Value* v = nullptr;
        const WazEvent* e = event_of(o, kWazHitMelee + k, v);
        if (!e || e->type != 14) continue;
        const auto& n = e->values;
        if (v->now[3] != 0) { // it starts (0x55e8f0)
            o.hits_left[k] = n[kHitTimes];
            if (n[kHitAgain]) o.hits.clear();
        }
        if (o.hits_left[k] == 0) continue;
        std::vector<Box> boxes;
        const auto height = o.kind == 0 ? std::nullopt : box_of(o, 4);
        for (int b = 0; b < (o.kind == 0 ? 10 : 4); ++b)
            if (auto box = box_of(o, b)) {
                if (o.kind != 0) { // as high as box 4 is, on both sides of where it flies
                    const int z = px(o.z), up = height ? -(height->top - px(o.y)) : 16, down = height ? height->bottom - px(o.y) : 16;
                    box->low = z - std::abs(down), box->high = z + std::abs(up);
                } else if (const auto body = body_of(o)) { // 0x55e5b0: as high as its kind says
                    const int z = px(o.z), tall = body->high - z, h = (body->high - body->low) / 4;
                    const SpmFrame& frame = files_.sprite(*o.sprite)->frames[o.frame];
                    int kind = 0;
                    for (const SpmBox& s : frame.boxes)
                        if (s.number == b) kind = s.kind;
                    switch (kind) {
                    case 0: box->low = box->high = 0; break;
                    case 1: box->low = z - h, box->high = z + h; break;
                    case 2: box->low = z + tall / 2 - h, box->high = z + tall / 2 + h; break;
                    case 3: box->low = z + tall - h, box->high = z + tall + h; break;
                    case 4: box->low = z - h, box->high = z + tall / 2 + h; break;
                    case 5: box->low = z + tall / 2 - h, box->high = z + tall + h; break;
                    case 6: box->low = z - h, box->high = z + tall + h; break;
                    default: break;
                    }
                }
                boxes.push_back(*box);
            }
        if (boxes.empty()) continue;
        bool made = false;
        for (size_t i = 0; i < objects_.size() && !(o.gone || o.hits_left[k] == 0); ++i) {
            Object& t = *objects_[i];
            if (&t == &o || t.gone || t.invincible || t.serial == o.owner) continue;
            if (t.kind == kThing) { // Dive2 0x57be50
                if (k != 0 || t.safe || !(n[kHitWhat] & 4)) continue;
            } else {
                if (k == 0 ? t.kind != 0 : (t.kind != 1 && t.kind != 3)) continue;
                if (t.side != o.side ? !(n[kHitSides] & 1) : !(n[kHitSides] & 2)) continue;
                if (!(n[kHitWhat] & (k == 0 ? 1 : 2))) continue;
            }
            const auto seen = o.hits.find(t.serial);
            if (seen != o.hits.end() && ((n[kHitTimes] > 0 && seen->second.count >= n[kHitTimes]) || seen->second.wait > 0)) continue;
            int at[3] = {};
            bool touch = false;
            const auto tall = t.kind == kThing ? box_of(t, 4) : std::nullopt;
            const bool own = t.kind == 0 && (box_of(t, 10) || box_of(t, 11) || box_of(t, 12)); // or else its body
            for (int b = t.kind == 0 ? 10 : 0; b <= (t.kind == 0 ? 13 : 3) && !touch; ++b) {
                if (b == 13 && own) continue;
                auto box = b == 13 ? body_of(t) : box_of(t, b);
                if (!box) continue;
                if (t.kind == kThing) box->low = px(t.z), box->high = px(t.z) + (tall ? px(t.y) - tall->top : 64);
                else if (t.kind != 0) box->low = px(t.z) - 16, box->high = px(t.z) + 16;
                for (const Box& mine : boxes) {
                    if (!overlap(mine.left, mine.right, box->left, box->right) || !overlap(mine.top, mine.bottom, box->top, box->bottom) ||
                        mine.low > box->high || mine.high < box->low)
                        continue;
                    at[0] = (std::max(mine.left, box->left) + std::min(mine.right, box->right)) / 2;
                    at[1] = std::min(mine.bottom, box->bottom);
                    at[2] = (std::max(mine.low, box->low) + std::min(mine.high, box->high)) / 2;
                    touch = true;
                    break;
                }
            }
            if (!touch) continue;
            auto& h = o.hits[t.serial];
            ++h.count;
            h.wait = n[kHitEvery];
            o.last_hit = t.serial;
            ++o.hits_made;
            if (Object* mech = by_serial(o.owner)) ++mech->hits_made;
            made = true;
            hit(o, *e, t, at);
        }
        if (made && o.hits_left[k] > 0) --o.hits_left[k];
        if (made) o.stop = std::max(o.stop, n[kHitOwnStop]);
    }
}

void BaldrBattle::hit(Object& by, const WazEvent& e, Object& whom, const int at[3]) { // 0x53cd10
    const auto& n = e.values;
    int damage = 0;
    if (const WazEvent* p = e.parts[kHitDamage].get(); p && !p->terms.empty()) { // 0x5555d0
        const WazTerm& t = p->terms[0];
        damage = t.v[6];
        if (t.kind() == 1) damage = by.hp * t.v[6] / 100;
        if (t.kind() == 2) damage = whom.hp * t.v[6] / 100;
        int left = 100;
        const int from = by.owner >= 0 ? by.owner : by.serial;
        for (const auto& [serial, percent] : whom.weaker)
            if (serial == from) left -= percent;
        damage = damage * (by.damage_rate + n[kHitPercent]) / 100 * std::max(left, 0) / 100;
        damage = std::max(damage, n[kHitLeast]);
        whom.weaker[from] += n[kHitWeaker];
    }
    whom.attacker = by.serial;
    whom.struck = true;
    bool held = false;
    if (whom.kind != 0 && whom.kind != kThing) { // 0x542a50: a shot
        whom.hp -= damage;
    } else if (fighting_ || counts_) { // Dive2 0x5580ca
        const Object* mech = by.kind == 0 ? &by : by_serial(by.owner);
        if (mech && mech->side == 1) damage = damage * rate(*mech, 3) / 100;
        if (mech && mech->side == 0 && !mech->player && gear) { // 0x557f10
            if (gear->on(BaldrGear::Plug::GoodPartner)) damage = damage * 150 / 100;
            if (gear->on(BaldrGear::Plug::BadPartner)) damage /= 4;
        }
        if (by.arms && damage > 0) { // Dive2 0x55818c
            const bool far = by.arms->numbers[kWeaponFar] != 0;
            if (mech) damage = damage * mech->now(far ? kHitsFar : kHitsNear) / 100;
            damage = damage * whom.now(far ? kHurtFar : kHurtNear) / 100;
        }
        damage = damage * (100 + whom.heat / 160) / 100;
        if (const int left = whom.hp * 100 / std::max(1, whom.hp_max); left < 50 && whom.now(kDesperate) != 0)
            damage += damage * ((50 - left) * 2 * whom.now(kDesperate) / 100) / 100;
        if (damage > 0 && whom.guard + whom.armour > 0) {
            damage = guard_against(whom, e, damage);
            held = whom.guarded;
        }
        if (damage <= 0 && n[kHitLeast] > 0) damage = 1;
        after_hit(by, whom, damage, intro_ == 0);
        if (const WazEvent* p = e.parts.size() > kHitState ? e.parts[kHitState].get() : nullptr; p && !held && whom.kind == 0 && intro_ == 0) { // 0x648330
            if (p->values[kStateWhom] & 1 && mech) change_state(const_cast<Object&>(*mech), *p);
            if (p->values[kStateWhom] & 2) change_state(whom, *p);
        }
    }
    if (whom.kind == kThing) {
        whom.flash = n[kHitFlash];
    } else if (whom.kind == 0) {
        whom.flash = n[kHitFlash];
        int diff = std::abs(px(whom.angle) - px(by.angle) - by.hit_way) % 360;
        if (diff > 180) diff = 360 - diff;
        const bool high = at[2] - px(whom.z) - 16 > 24;
        whom.from_front = diff <= 90 ? high : !high;
    }
    if (whom.kind == 0 && (!held || whom.hp <= 0)) knock(whom, by, e, whom.hp <= 0);
    bool goes_on = false;
    if (const WazEvent* p = e.parts[kHitSound].get()) sounds.push_back({sound_of(*p, goes_on)});
    if (const WazEvent* p = e.parts[kHitEffect].get(); p && p->values.size() >= 2) { // 0x55fca0
        auto made = std::make_unique<Object>();
        Object& s = *made;
        s.serial = ++serial_;
        s.kind = 2;
        s.shadow = 0;
        s.parent = by.serial, s.owner = by.owner;
        s.x = at[0] * kOne, s.y = at[1] * kOne, s.z = std::max(at[2], 0) * kOne;
        const double dx = whom.x - by.x, dy = whom.y - by.y;
        int a = dx == 0 && dy == 0 ? by.angle : static_cast<int>((std::atan2(dy, dx) * 180 / 3.14159265358979323846 - 90) * kOne);
        s.angle = s.want = s.vector_angle = s.vector_want = a;
        s.depth = 2;
        if (begin_attack(s, p->values[0], p->values[1], 0)) born_.push_back(std::move(made));
    }
}

// Dive2 0x55838a: while there is enough of it, a tenth goes through and nobody is thrown.
int BaldrBattle::guard_against(Object& o, const WazEvent& e, int damage) {
    int cost = std::max(1, damage * e.values[kHitArmour] / 100); // 0x53d1dc
    const int had = o.armour + o.guard;
    for (int* pool : {&o.armour, &o.guard}) {
        const int now = std::min(*pool, cost);
        *pool -= now;
        cost -= now;
    }
    if (cost == 0) {
        o.guarded = true;
        return damage / 10;
    }
    return std::max(0, damage - had);
}

constexpr int kBounceStun = 9999; // while it bounces (0x545d86)

void BaldrBattle::knock(Object& o, const Object& by, const WazEvent& e, bool dead) { // 0x5384b0
    const bool ground = o.grounded && o.motion != 8;
    const Object* mech = by.kind == 0 ? &by : by_serial(by.owner);
    const int which = !ground || o.bounces > 0 ? kHitAir : lies(o) ? kHitDown : mech && !mech->grounded ? kHitFromAir : kHitGround;
    const WazEvent* k = e.parts[which].get();
    if (k && k->type == 30 && k->values[kKnockKind] != 5) {
        const auto& n = k->values;
        int way = by.angle;
        // How fast and how high may depend on where the two are (Dive2 0x552db0).
        const int adds = n.size() > kKnockAdds ? n[kKnockAdds] : 0;
        const auto how = [&](int part) {
            const WazEvent* p = k->parts[part].get();
            if (!p || p->terms.empty()) return 0;
            const WazTerm& t = p->terms[0];
            if (t.kind() == 0) return t.v[6] * kOne;
            if (t.kind() != 1) return 0;
            const auto who = [&](int whom) { return whom == kWhomLastHit ? &o : object_of(by, whom); };
            const Object* a = who(t.v[8]);
            const Object* b = who(t.v[10]);
            if (!a || !b) return 0;
            const double far = std::hypot(px(a->x - b->x), px(a->y - b->y)), up = px(a->z - b->z);
            return static_cast<int>((t.v[2] == 0 ? far : t.v[2] == 1 ? std::hypot(far, up) : t.v[2] == 5 || t.v[2] == 6 ? up : 0) * kOne);
        };
        if (const WazEvent* p = k->parts[kKnockWay].get(); p && !p->terms.empty())
            if (auto a = angle_of(by, p->terms[0])) way = *a;
        o.stop = std::max(o.stop, n[kKnockStop]);
        if (o.stun > kBounceStun / 2) o.stun = 0;
        o.stun = std::max(o.stun, n[helpless(o) ? kKnockStunMore : kKnockStun]);
        if (o.stun > 0) {
            for (Vector* v : {&o.attack, &o.move, &o.search, &o.push}) v->speed = 0;
            o.vector_speed = 0;
            o.inertia = 0;
        }
        if (n[kKnockSpeed] != kNone) {
            const int most = n[kKnockSpeed] * kOne, own = how(kKnockHowFast);
            o.knock.angle = way;
            o.knock.speed = adds & 4 ? std::clamp(own, -most, most) : own + most;
            if (adds & 1) o.knock.speed += by.vector_speed;
        }
        if (n[kKnockSlow] != kNone) o.knock.slow = n[kKnockSlow] * kOne / 100;
        if (o.stun > 0 || o.attack_no < 0) {
            if (n[kKnockRise] != kNone) {
                const int own = how(kKnockHowHigh), most = std::abs(n[kKnockRise]) * kOne;
                o.rise = adds & 8 ? std::clamp(own, -most, most) : own + n[kKnockRise] * kOne / 10;
                if (adds & 2) o.rise += by.rise;
            }
            o.gravity = 51200;
            if (n[kKnockGravity] != kNone) o.rates[3] = n[kKnockGravity];
            o.rates[4] = 100;
        }
        if (o.stun > 0) {
            o.landed_stun = n[kKnockDown];
            if (n[kKnockBounce] != kNone) o.bounces = n[kKnockBounce], o.bounce = n[kKnockBounces];
            if (ground && o.rise <= 0) o.hurt = o.bounces > 0 ? 2 : lies(o) || o.rise != 0 ? 3 : 1;
            else o.hurt = o.z != 0 || o.rise > 0 ? 2 : 1;
            return;
        }
    }
    if (!dead) return;
    if (ground && o.rise <= 0) o.hurt = lies(o) || o.rise != 0 ? 3 : 1;
    else o.hurt = 2, o.rates[3] = 100;
}

void BaldrBattle::hurt_motion(Object& o) {
    if (o.hurt == 0) return;
    if (fighting_) weapon_over(o);
    set_motion(o, o.hurt == 1 ? 7 : o.hurt == 2 ? 8 : 10);
    o.hurt = 0;
}

// A dash without attacks of its own: it starts, goes on and stops in pictures, by which way it goes from where it looks
// (0x542dc0, 0x543780, 0x5441e0, 0x545390).
void BaldrBattle::step_dash(Object& o) {
    const int frames = o.motion_frames;
    if (o.tick == 0) ++o.motion_frames;
    if (o.running || o.pending != 0) return;
    const int state = o.motion_step / 2;
    if (frames % 10 == 0) {
        const int way = ((px(o.move.angle) % 360) + 360) % 360, look = ((px(o.angle) % 360) + 360) % 360, d = std::abs(way - look);
        if (d < 46 || d > 314) o.dash_way = 0;
        else if (d <= 135) o.dash_way = way > look ? 2 : 1;
        else if (d <= 225) o.dash_way = 3;
        else o.dash_way = way > look ? 1 : 2;
    }
    o.anim = (o.grounded ? 5 : 17) + state + o.dash_way * 3;
    const SpmFile* spm = o.sprite ? files_.sprite(*o.sprite) : nullptr;
    const int steps = spm && o.anim < static_cast<int>(spm->animations.size()) ? static_cast<int>(spm->animations[o.anim].steps.size()) : 0;
    if (steps == 0) o.anim = 0, o.anim_step = 0;
    else o.anim_step = std::min(frames / 3, steps - 1);
    if (state == 0 && frames > (o.motion == 4 ? 8 : 10)) set_motion(o, o.motion, 1);
    else if (state == 2 && frames > (o.motion == 2 ? 10 : 20)) o.next_motion = 0;
}

// The motions that are no attack but pictures of the mech in turn (their V11: 0x546f80, 0x546360, 0x5457b0, 0x546780).
void BaldrBattle::step_motion(Object& o) {
    if (o.kind != 0) return;
    if (o.motion >= 2 && o.motion <= 4 && o.weapon < 0) {
        step_dash(o);
        return;
    }
    if (o.motion < 5 || o.motion > 10 || o.running) return;
    const int frames = o.motion_frames;
    if (o.tick == 0) ++o.motion_frames;
    auto show = [&](int anim, int step) { o.anim = anim, o.anim_step = step; };
    switch (o.motion) {
    case 5: // up it goes
        show(34, std::min(frames / 3, 3));
        if (frames > 8 && o.grounded) set_motion(o, 6);
        break;
    case 6:
        show(34, std::min(4 + frames / 2, 6));
        if (frames > 6) o.next_motion = 0;
        break;
    case 7: { // it staggers
        const bool back = o.knock.speed > 3072 || frames < 2 || o.stun < 5;
        switch (o.motion_step) {
        case 0: show(back ? 35 : 36, 0); break;
        case 2: show(37, back ? 0 : 1); break;
        default: show(38, back ? 0 : 1); break;
        }
        if (o.stun > 0) break;
        if (o.hp > 0) o.next_motion = 0;
        else if (o.knock.speed < 2048) set_motion(o, 10);
        break;
    }
    case 8: { // it is thrown
        if (o.tick == 0 && o.side == 1 && fighting_ && gear && gear->on(BaldrGear::Plug::HeatBack)) // 0x5527a2
            o.heat = std::min(o.heat + 12, o.heat_max * 3);
        const int up = o.rise;
        int step = 4;
        if (frames < 10 || up > 4096) step = 0;
        else if (frames < 16 || up > 0) step = o.from_front ? 7 : 1;
        else if (frames < 20 || up > -2048) step = o.from_front ? 6 : 2;
        else if (frames < 24 || up > -4096) step = o.from_front ? 5 : 3;
        show(39, step);
        if (o.grounded && frames > 1) set_motion(o, 10);
        break;
    }
    case 10: // it lies
        if (o.motion_step == 0) {
            show(o.from_front ? 45 : 40, 0);
            if (frames < 5) break;
            if (o.bounces > 0) {
                o.knock.speed = o.bounce * kOne, o.knock.slow = 51;
                o.rise = o.bounces * kOne;
                o.gravity = 25600, o.rates[3] = 100;
                o.stun = kBounceStun, o.bounces = 0;
                o.hurt = 2;
                break;
            }
            o.stun = fighting_ || counts_ ? std::max(o.stun > kBounceStun / 2 ? 0 : o.stun, o.landed_stun) : 0; // the bounce's own is over
            o.motion_step = 1;
        }
        show((o.from_front ? 44 : 41) + (o.knock.speed > 0 ? 1 : 0), 0);
        if (o.motion_step == 1 && o.stun <= 0 && o.knock.speed <= 0) o.motion_step = 11; // it lies still
        if (o.motion_step == 11 && (fighting_ || counts_) && o.hp > 0) o.next_motion = 11; // in the training too (Dive1 0x545db6)
        break;
    default: break;
    }
}

unsigned BaldrBattle::wall_at(int x, int y) const { // 2: for mechs, 4: for shots, 8: a hole
    if (!arena_ || x < 0 || y < 0) return 0;
    const int cx = x / 16, cy = y / 16;
    if (cx >= arena_->width || cy >= arena_->height) return 0;
    return static_cast<unsigned>(arena_->cells[static_cast<size_t>(cy) * arena_->width + cx].bytes[1] & 7) << 1;
}

bool BaldrBattle::blocked(const Object& o, int x, int y, unsigned& what) const {
    const auto body = body_of(o);
    int l = -12, t = -8, r = 12, b = 8;
    if (body) l = body->left - px(o.x), r = body->right - px(o.x), t = body->top - px(o.y), b = body->bottom - px(o.y);
    unsigned all = 0;
    for (int cy = (y + t) >> 4; cy <= (y + b - 1) >> 4; ++cy)
        for (int cx = (x + l) >> 4; cx <= (x + r - 1) >> 4; ++cx) all |= wall_at(cx * 16, cy * 16);
    if (!arena_->section_b.empty()) {
        const auto& e = arena_->section_b[0].bytes;
        auto at = [&](int i) { return static_cast<int32_t>(e[i] | e[i + 1] << 8 | e[i + 2] << 16 | static_cast<uint32_t>(e[i + 3]) << 24); };
        if (x + l < at(0) || y + t < at(4) || x + r > at(8) || y + b > at(12)) all |= 16;
    }
    what = 0;
    bool stops = false;
    const int low = px(o.z), high = body ? body->high : low + 16;
    for (const Solid& s : solids_) { // Dive2 0x540502
        const int how = o.stops[s.like_mech ? 0 : 4];
        if (how == 0 || x + r <= s.box.left || x + l >= s.box.right || y + b <= s.box.top || y + t >= s.box.bottom || low > s.box.high || high < s.box.low)
            continue;
        what |= 32;
        stops = stops || how == 1 || how == 3;
    }
    static constexpr std::pair<unsigned, int> kKinds[] = {{2, 5}, {4, 6}, {8, 7}, {16, 8}};
    for (const auto& [bit, slot] : kKinds)
        if ((all & bit) && o.stops[slot] != 0) {
            what |= bit;
            stops = stops || o.stops[slot] == 1 || o.stops[slot] == 3;
        }
    return stops;
}

// It goes from there to where it is, along the walls that stop it (0x52c7a0).
void BaldrBattle::walls(Object& o, int from_x, int from_y) {
    o.touched &= 1;
    if (!arena_ || !fighting_) return;
    if (o.kind == kThing) return;
    if (o.stops[0] == 0 && o.stops[4] == 0 && o.stops[5] == 0 && o.stops[6] == 0 && o.stops[7] == 0 && o.stops[8] == 0) return;
    const int to_x = o.x, to_y = o.y;
    unsigned what = 0;
    if (blocked(o, px(from_x), px(from_y), what)) { // it was in it already: free but for the edge, that lets it back only (Dive2 0x548a43)
        if (!(what & 16) || (o.stops[8] != 1 && o.stops[8] != 3)) return;
        const auto& e = arena_->section_b[0].bytes;
        int32_t edge[4];
        std::memcpy(edge, e.data(), sizeof edge);
        const auto body = body_of(o);
        const int l = body ? body->left - px(to_x) : -12, t = body ? body->top - px(to_y) : -8, r = body ? body->right - px(to_x) : 12, b = body ? body->bottom - px(to_y) : 8;
        if ((to_x < from_x && px(to_x) + l < edge[0]) || (to_x > from_x && px(to_x) + r > edge[2])) o.x = from_x;
        if ((to_y < from_y && px(to_y) + t < edge[1]) || (to_y > from_y && px(to_y) + b > edge[3])) o.y = from_y;
        return;
    }
    const int n = std::max({1, std::abs(to_x - from_x) / (6 * kOne) + 1, std::abs(to_y - from_y) / (6 * kOne) + 1});
    int x = from_x, y = from_y;
    bool go_x = true, go_y = true;
    for (int i = 1; i <= n; ++i) {
        const int nx = from_x + static_cast<int>(static_cast<int64_t>(to_x - from_x) * i / n);
        const int ny = from_y + static_cast<int>(static_cast<int64_t>(to_y - from_y) * i / n);
        if (go_x) {
            if (blocked(o, px(nx), px(y), what)) go_x = false;
            else x = nx;
            o.touched |= what;
        }
        if (go_y) {
            if (blocked(o, px(x), px(ny), what)) go_y = false;
            else y = ny;
            o.touched |= what;
        }
        if (!go_x && !go_y) break;
    }
    o.x = x, o.y = y;
}

} // namespace nexas
