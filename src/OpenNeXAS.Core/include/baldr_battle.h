#pragma once

#include "baldr_arena.h"
#include "baldr_gear.h"
#include "baldr_survival.h"
#include "baldr_waz.h"
#include "formats.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace nexas {

// The battles of BALDR SKY Dive1, Dive2 (2009) and DiveX (2010): the arena, the mechs and what their attacks throw, 60 steps a
// second, and the commands a script acts a scene with. Addresses are Dive1's where nothing else is said. Places and speeds are
// pixels × 1024, angles degrees × 1024 (0 down, 90 left, 180 up, 270 right), as there.
// The builtins that BaldrBattle::command answers (Dive2's numbers).
inline constexpr uint32_t kBaldrBattleBuiltins[] = {
    0x1e0, 0x1e3, 0x1eb, 0x1f3, 0x1f5, 0x211, 0x212, 0x214, 0x215, 0x216, 0x217, 0x218, 0x21a, 0x21b, 0x21c, 0x223,
    0x224, 0x22e, 0x22f, 0x230, 0x231, 0x232, 0x233, 0x234, 0x235, 0x236, 0x237, 0x238, 0x239, 0x23a, 0x23b, 0x23c,
    0x23d, 0x23e, 0x23f, 0x240, 0x241, 0x242, 0x243, 0x244, 0x247, 0x260, 0x262, 0x263, 0x264, 0x265, 0x266, 0x267,
    0x268, 0x269, 0x26a, 0x26b, 0x26c, 0x26d, 0x26e, 0x26f, 0x270, 0x271, 0x272, 0x275,
    0x1b3, 0x1b5, 0x1cc, 0x1d3, 0x1d4, 0x1d5, 0x1fd, 0x1fe, 0x200, 0x201, 0x1e2, 0x1e5, 0x1e7, 0x1ea, 0x1ed, 0x20f, 0x210, 0x226, 0x228, 0x22b, 0x27d, 0x27e, 0x27f,
    0x280, 0x284, 0x285,
    0x21f, 0x220, 0x219, 0x21e, 0x248};
// What the player gets and equips (Engine::gear_command).
inline constexpr uint32_t kBaldrGearBuiltins[] = {0x1af, 0x1b0, 0x1b1, 0x1b2, 0x1bf, 0x1c0, 0x1c2, 0x1c3, 0x1cd, 0x1ce, 0x1cf, 0x1d0,
                                                  0x1c1, 0x1c4, 0x1c8, 0x1c9, 0x1ca, 0x1cb, 0x1e1, 0x1e4, 0x1e6, 0x1ec, 0x1ee, 0x1f1, 0x1f4,
                                                  0x1b4, 0x1b6, 0x1b8, 0x1b9, 0x1ba, 0x1bb, 0x1bc, 0x1d2, 0x20b, 0x20c, 0x20d, 0x20e, 0x22a, 0x27b};
// Those only Dive2 and DiveX use, and DiveX's own (0x800 + its number).
inline constexpr uint32_t kBaldrBattleBuiltins2[] = {0x1fc, 0x1ff, 0x202, 0x203, 0x229, 0x281, 0x283, 0x213, 0x21d, 0x221, 0x22c, 0x22d, 0x261, 0x276, 0x277, 0x278,
                                                     0x9f4, 0xa12, 0xa13, 0xa14, 0xa15, 0xa1d, 0xa1e, 0xa37, 0xa38, 0xa45, 0xa59, 0xa9d,
                                                     0x274, 0xab3, 0xab4, 0xab6, 0xabb, 0xabc, 0xabd, 0xabe, 0xabf, 0xac0};

class BaldrBattle {
public:
    struct Files {
        std::function<std::optional<std::vector<uint8_t>>(const std::string&)> read;
        std::function<const SpmFile*(const std::string&)> sprite;
    };
    BaldrBattle(Files files, BaldrFormat format);
    ~BaldrBattle();

    // One command of the script (Dive2's numbers), with its result; nullopt when it is not one of these.
    std::optional<int> command(uint32_t id, const std::vector<int>& args);
    // 0x275: whether something acted still goes on.
    bool acting() const;
    BaldrFormat format() const { return format_; }
    void finish_acting(); // all of it at once
    void step();          // a sixtieth of a second

    // A fight (0x1e5 .. 0x1e2): the player's keys, until one of the script's goals comes true.
    enum Key : unsigned { kKeyA = 1, kKeyB = 2, kKeyC = 4, kKeyD = 8, kKeyUp = 16, kKeyDown = 32, kKeyLeft = 64, kKeyRight = 128 };
    bool fighting() const { return fighting_; }
    void acts_count(bool on) { counts_ = on; }
    void hold(bool on) { held_ = on; }
    void key(unsigned which, bool down);
    void let_keys_go() { keys_ = keys_new_ = 0; }
    void win(); // nobody plays it: as if the first goal had come true
    void lose(); // the player gives up
    bool played = false; // there is somebody to play it
    std::function<int()> difficulty; // 0 .. 4
    struct Fighter { // for the gauges
        const BaldrMech* mech;
        double x, y; // in the arena, the middle of its body
        int hp, hp_max, heat, heat_max, boosters, boosters_max, force, force_max, guard, guard_max;
        bool player, enemy, target, overheated, cooling;
    };
    std::vector<Fighter> fighters() const;
    struct Hand { // the player's weapons for where it is now, by button
        const BaldrMech::Weapon* weapon;
        bool used;
    };
    std::array<Hand, 3> hand() const;
    int combo() const;
    bool aims_at(double& x, double& y) const; // a thing of the arena is the player's target: where it is
    bool lost() const; // the player is gone
    struct Talk { // what is said during a fight, one after another (0x1b3)
        int side = 0, face = -1; // 0 left, 1 right
        std::string name, text;
        int frames = 0; // it has been there
    };
    std::vector<Talk> talk;
    int intro() const { return intro_; } // frames of "OPEN COMBAT" left
    // What the player has equipped, where the game keeps it; without it the mech's own first weapons.
    BaldrGear* gear = nullptr;
    const BaldrMech* mech_file(int row); // of MekaGroup.grp
    // How the fights went since this was last asked: what each slot of the equipment did (0x1e7).
    struct Record {
        std::array<BaldrGear::Used, 14> used{};
        std::array<int, 14> hand{};
        std::map<int, int> destroyed; // by mech
        int frames = 0, points = 0, combo = 0, damage = 0, taken = 0, most_damage = 0;
    };
    const Record& record() const { return record_; }
    void clear_record() { record_ = Record{}; }
    int hits_of_combo() const { return combo_damage_; } // what the combo that goes on has done
    int countdown() const { return countdown_; } // frames; -1 none
    // A stage of the survival mode (0x1e2 with 3): a command of its own, that opens the fight. The player goes on with
    // the strength the last stage left.
    static constexpr uint32_t kSurvival = 0x10001;
    std::vector<int> survival_line(const SurvivalStage& stage) const;
    bool survival() const { return survival_; }
    static constexpr int kIntro = 100;

    // What the scene was made from, to make it again from a save.
    const std::vector<std::vector<int>>& commands() const { return commands_; }
    void replay(const std::vector<std::vector<int>>& commands);
    struct Heat { int id, mech, value, limit; };
    std::vector<Heat> residual_heat() const;
    void restore_heat(Heat heat);

    bool shown() const { return arena_ != nullptr; }
    // Steps are only made for a player who watches; else 0x275 finishes everything.
    bool live = false;

    struct Tile { // of the ground: a rectangle of tile_file at a place of the arena
        int sx, sy, x, y, w, h;
    };
    const std::vector<Tile>& tiles() const { return tiles_; }
    const std::string& tile_file() const { return arena_->trailer_g; }
    int width() const { return arena_->width * 16; }
    int height() const { return arena_->height * 16; }

    struct Sprite {
        const std::string* file; // the .spm
        int frame;
        double x, y;
        double zoom_x, zoom_y; // 1 as drawn
        bool flip_x, flip_y;
        double angle;          // degrees
        int blit;              // 0: each part's own
        double value;          // the blit's, 0 to 1
        uint32_t color;        // of blits that have one
        bool shadow;
    };
    // Everything on the ground, back to front.
    std::vector<Sprite> sprites() const;

    struct Sound {
        std::string name; // empty: the one of this channel stops
        int channel = -1; // of one that goes on until its attack is over
    };
    std::vector<Sound> sounds; // since they were last taken

    // Where the camera is when it goes with somebody (0x1f5): the arena's place at the top left of the screen.
    bool camera(int& x, int& y) const;
    void leave_camera() { camera_ = Camera{}; }
    void see_from(int x, int y) { camera_.x = x, camera_.y = y; }

private:
    struct Value { // an event's number that goes from one to another (0x5061a0)
        double from[4] = {}, to[4] = {}, now[4] = {};
    };
    struct Slot {
        int frame = 0;
        std::vector<char> started;
        std::vector<int> loops;
        std::vector<Value> values;
    };
    struct Vector { // 0x519fd0
        int angle = 0, speed = 0, slow = 0;
        double x() const, y() const;
    };
    enum class Aim { Point, Angle, Object, ObjectOnce, Moving, Own }; // 0x534fd0
    struct Pointer {
        Aim mode = Aim::Angle;
        int x = 0, y = 0;  // px
        int object = -1;   // its serial
        int angle = 0;     // × 1024
        int distance = 0;  // px
    };
    struct Step { // one acted thing
        int kind = 0;
        std::vector<int> args;
        int frames = 0, count = 0;
        int from[3] = {}, to[3] = {};
    };
    enum Bonus { // percent of what it is (Dive2 0x1820, DiveX's 3 .. 14): 0x22c
        kHitsNear = 0, kHitsFar = 1, kHurtNear = 2, kHurtFar = 3, kWalks = 4, kDashes = 5, kBoosts = 6, kSearches = 7, kAttackMoves = 8,
        kShotsMove = 9, kCools = 10, kDesperate = 11, kBonuses = 12
    };
    enum class Look { Plain, Appear = 2, Vanish = 3, Faint = 4, Flash = 5, Hot = 6 };
    struct Object {
        int serial = 0, id = -1;
        int side = 0;        // 0 with the player, 1 against
        int kind = 0;        // 0 a mech, 1.. what an attack throws (0x588a10), kThing
        bool player = false; // 0x211 with -1
        const BaldrMech* mech = nullptr;
        const std::string* sprite = nullptr; // file
        int sprite_group = -1, anim = 0, anim_step = 0;
        int frame = -1;
        bool flip_x = false, flip_y = false;
        int x = 0, y = 0, z = 0;
        int zoom_x = 256, zoom_y = 256, zoom_y_slow = 100, base_x = 100, base_y = 100;
        int blit = 0, value = 256;
        uint32_t color = 0xFFFFFF;
        int angle = 0, want = 0, want_add = 0, turn = -1024, turn_kept = -1024;
        int shadow = 64, depth = 0, floor = 0;
        int hp = 1000, hp_max = 1000;
        Vector attack, move, search, knock, push;
        int rise = 0, gravity = 0;
        int rates[9] = {100, 100, 100, 100, 100, 100, 100, 100, 100}; // slots 23..31
        int vector_angle = 0, vector_want = 0, vector_add = 0, vector_turn = -1024, vector_turn_kept = -1024, vector_speed = 0;
        int inertia = 0;
        double glide_x = 0, glide_y = 0;
        Pointer goes, faces;
        int motion = 0, walk_side = 0;
        int next_motion = -1;
        int weapon = -1, weapon_button = 0;        // what it attacks with
        int going_x = 0, going_y = 0, going_z = 0; // this frame
        int key_way = -1;                          // the player's or the thought of the computer: degrees
        unsigned held = 0, pressed = 0;            // 1 2 4 attack, 8 dash
        int heat = 0, heat_max = 10000;
        int attacks = -1, attack_no = -1, block = -1; // 0xfa8, 0xfac: where it is in WazaGroup.grp; block: the entry of its order
        std::vector<std::array<int, 3>> loops; // {entry it ends at, where it goes back to, how often}
        std::vector<Slot> slots;
        const WazBlock* running = nullptr;
        int pending = 0, pending_a = 0, pending_b = 0, pending_c = 0; // 0xf88
        int ticks = 1, tick = 0; // a frame's, and how many are left of it
        std::vector<Step> queue;
        int queue_at = -1;
        Look look = Look::Plain;
        int look_frames = 0, look_at = 0, look_phase = 0;
        bool gone = false, hidden = false;
        int age = 0;

        int flash = 0;
        int sound = -1; // the channel of the one that goes on
        bool immortal = false;
        bool left = false;                     // it went away (0x267): nobody to beat any more
        bool still_wanted = false;             // 0x229: ... and is aimed at while it lies there
        int parent = -1, owner = -1;           // serials: what threw it, and the mech behind that
        int target = -1;
        int counter = 0, damage_rate = 0;      // 0x11a0, 0x11a4
        bool invincible = false;
        bool grounded = true;                  // 0x1010
        int stop = 0;                          // frames it stands still after a hit (0x1008)
        int hurt = 0, stun = 0, landed_stun = 0; // 0x12f4: 1 staggers, 2 thrown, 3 lies; 0x12f0, 0x1278
        int bounces = 0, bounce = 0;
        bool from_front = false;               // 0x12fc
        int motion_frames = 0, motion_step = 0;
        struct Hits { int count = 0, wait = 0; };
        std::map<int, Hits> hits;              // by whom it hit
        // The fight.
        int level = 4;
        int dash_way = 0;                      // the picture of a dash: which way it goes from where it looks (0x542dc0)
        int boosters = 0, boosters_max = 0;
        int mech_row = -1;
        int mind = 0;                          // of its mech's
        int gait = 0;                          // the computer walks (1) or runs (2)
        int hot = 0;                           // 0x12ec: 1 too hot, 2 a force crash, 3 it cools down
        int heat_add = 0, heat_wait = 0, heat_seen = 0, hp_seen = 0;
        int cancel = 1;                        // 0x1304: 0 not yet, 1 the next weapon may come
        int spent = 0;                         // 0x1330: the heat its weapon has used up again as a charge
        int armour = 0, armour_seen = 0;       // 0x134c, 0x11b0: takes the blows while it attacks
        bool landed = false;                   // a blow of this weapon
        int combo_time = 0, combo = 0;         // 0x10c.60, .64
        unsigned used = 0;                     // the slots of the equipment this combo has had
        int slot = -1;                         // the one it uses
        int hover = 0;                         // 0x12d4: frames it does not fall
        int force = 0;                         // of 10000
        int dying_in = 0;                      // 0x130c
        bool seen_down = false;
        struct Thinking {
            const BaldrMech::Thought* now = nullptr;
            int frames = 0, sign = 1, look_sign = 1, way = 0, look = 0;
        };
        Thinking move_mind, attack_mind;
        int hits_left[2] = {0, 0}, hits_made = 0; // of its events against mechs, against shots; 0x10c.c4
        int last_hit = -1;                     // who (0xef0)
        std::map<int, int> weaker;             // percent less from somebody who has hit it before (0x10c.3c)
        unsigned touched = 0, overlaps = 0;    // 1 a mech, 2 4 8 walls, 16 the edge
        std::array<int, 14> stops{};           // what each of those does to it (0x1104)
        // Dive2 and DiveX.
        const BaldrMech::Weapon* arms = nullptr; // what an attack was made with
        std::array<int, kBonuses> bonus{100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 0};
        struct State { // DiveX (CEventStatus 0x641430): something makes one of these numbers another one for a while
            int which, value, adds, left;
        };
        std::vector<State> states;
        std::array<int, kBonuses> other{}; // what they add up to
        int now(int which) const { // 0x6204c0
            const int sum = bonus[which] + other[which];
            return which == kDesperate ? sum : std::max(sum, which == kHurtNear || which == kHurtFar ? 30 : 0);
        }
        int guard = 0, guard_max = 0, guard_wait = 0; // takes the blows instead of it; comes back while it does nothing
        int hovers = 0;                        // px over the ground
        int hit_way = 0;                       // slot 68: degrees between where it looks and where its blow comes from
        int attacker = -1, last_shot = -1;     // serials
        bool struck = false, guarded = false;     // since it was last asked: a blow, and one its guard took
        int before[3] = {-1, -1, -1};          // group, attack, block a step ago
        int parent_before[3] = {-1, -1, -1};
        int vector_place = -1, place_point = 0; // whom it keeps to (slot 11)
        int place[3] = {};
        // A thing of the arena.
        bool named = false;       // 0x1fd: a script has to do with it
        bool safe = false;        // 0x201: nothing hits it
        bool like_mech = false;   // 0x202: what a mech does to another decides whether it is in the way
        bool wanted[2] = {};      // 0x200: the player's side, the others aim at it
    };
    static constexpr int kThing = 6; // a door, a box, a pillar of the arena (Dive2's CMapObject2)
    struct Box { // px, on the ground, and how high
        int left, top, right, bottom, low, high;
    };
    struct Camera {
        int object = -1;
        int dx = 0, dy = 0; // × 1024: how far it still is from them
        int x = 0, y = 0;
    };

    bool load_groups();
    const WazFile* attacks(int group);
    const BaldrMech* mech(int row);
    const std::string* sprite_of(int group) const;
    void load_arena(int row);
    Object* find(int id);
    Object* thing(int id);
    bool add_thing(int id, int group, int attack, int x, int y, int z);
    void see_things();
    void hit_thing(Object& by, Object& whom, int damage);
    const Object* by_serial(int serial) const;
    Object& make(Object o);

    // baldr_battle_act.cpp: the acted scenes
    std::optional<int> act(uint32_t id, const std::vector<int>& args);
    void run_queue(Object& o);
    int start_step(Object& o, int index); // < 0: there is none, 0 it goes on, 1 done at once
    bool step_done(Object& o, Step& s);
    void aim(Object& o, Pointer& p);
    void put(Object& o, int x, int y, int z);
    void reset_attack(Object& o);
    void start_weapon(Object& o, int weapon, int variant);
    void set_motion(Object& o, int motion, int phase = 0); // phase: a dash starts, goes on, stops
    int own_speed(const Object& o, int motion) const;
    void step_look(Object& o);
    void throw_attack(const std::vector<int>& args); // 0x247

    // baldr_battle_object.cpp: what the attacks do to an object
    void want_attack(Object& o, int group, int attack, int block);
    bool begin_attack(Object& o, int group, int attack, int block);
    bool begin_block(Object& o, int entry);
    void clear_attack(Object& o);
    int next_block(Object& o);
    void see_parent(Object& o);
    bool change(Object& o); // what is pending; false: the object ends
    void next_frame(Object& o);
    void run_block(Object& o);
    void move(Object& o);
    void pick_frame(Object& o);
    const WazEvent* event_of(Object& o, int slot, Value*& value);
    std::optional<double> number(Object& o, int slot, double now);
    std::optional<int> angle_of(const Object& o, const WazTerm& term);
    bool holds(const Object& o, const WazTerm& term);
    const Object* object_of(const Object& o, int which) const;
    Object* by_serial(int serial);
    void run_changes(Object& o);
    void run_sounds(Object& o);
    std::string sound_of(const WazEvent& e, bool& goes_on);
    void stop_sound(Object& o);
    void sweep();
    void place_by_event(Object& o);
    bool place_of(const Object& o, const WazTerm& term, bool second, int out[3], const Object** whom = nullptr) const;
    void point_of(const Object& o, int point, int out[3]) const;

    // baldr_battle_hit.cpp: what they throw, and whom it hits
    std::optional<Box> box_of(const Object& o, int number, int frame = -1) const;
    std::optional<Box> body_of(const Object& o) const;
    void run_throws(Object& o);
    void throw_one(Object& o, const WazEvent& e, int add); // add: degrees
    void run_hits(Object& o);
    void hit(Object& by, const WazEvent& e, Object& whom, const int at[3]);
    void knock(Object& o, const Object& by, const WazEvent& e, bool dead);
    void hurt_motion(Object& o);
    void step_motion(Object& o);
    void step_dash(Object& o);
    void walls(Object& o, int from_x, int from_y);
    unsigned wall_at(int x, int y) const;
    bool blocked(const Object& o, int x, int y, unsigned& what) const;
    bool lies(const Object& o) const { return o.motion == 10; }
    bool helpless(const Object& o) const;
    void step_object(Object& o);
    void step_speed();

    // baldr_battle_fight.cpp
    struct Goal {
        int result, priority, event, a, b, linked;
        bool done = false;
        std::vector<int> all; // kTogether: when all of these are done
    };
    struct Wave {
        int delay, most, side, mech, level, hp, z, id;
        int place = -1; // of the arena's
        int there = -1; // somebody who has only to come (0xa12)
        int mind = -1;
        bool hurries = false; // DiveX: does not wait when nobody is left
    };
    void come(const Wave& w);
    std::optional<int> fight(uint32_t id, const std::vector<int>& args);
    void begin_fight();
    void end_fight();
    void restore_fight(const std::vector<int>& line);
    void set_survival(const std::vector<int>& args); // baldr_survival.cpp
    void step_fight();
    void step_waves();
    void happened(int event, int a = -999, int b = -999);
    Object* player();
    const Object* player() const;
    int enemies_left() const;
    void arm(Object& o, int level, int hp);
    int rate(const Object& o, int which) const;   // of its level, percent (0x7871a0)
    int level_of(int side, int level) const;      // with the difficulty (0x5370e0)
    void create(int id, int side, int mech, int level, int hp, bool player); // side 0 with the player, 1 against
    void take_control(Object& o, bool player);
    void run_height(Object& o);
    int guard_against(Object& o, const WazEvent& e, int damage); // what is left of it
    bool has(BaldrGear::Plug plug, const Object& o) const; // whether it may: the computer always
    bool dash_cancel(Object& o, int motion);               // out of an attack
    int slot_of(const Object& by) const;                   // of the player's equipment, what this comes from; -1
    void note_kill(const Object& by, const Object& whom);
    void heal_side(int hp);
    int force_max(const Object& o) const;
    void control(Object& o);
    void step_combo(Object& o);
    void end_combo(Object& o);
    void steer(Object& o);
    void dash(Object& o, int motion);
    void pick_weapon(Object& o);
    void fire(Object& o, int weapon, int slot);
    void begin_costs(Object& o, int weapon); // its heat and strength
    void gain_force(Object& o, int more);
    int slot_for(const Object& o, int button) const; // -1 none, -2 all used
    int stance(const Object& o) const;
    void weapon_over(Object& o);
    void run_costs(Object& o);
    void run_charge(Object& o, Object& mech);
    void change_state(Object& o, const WazEvent& e);
    void step_states(Object& o);
    void after_hit(Object& by, Object& whom, int damage, bool real);
    void explode(Object& o);
    void read_keys(Object& o);

    // baldr_battle_mind.cpp: the computer's side (0x5725e0 .. 0x576150)
    void think(Object& o);
    bool may(const Object& o, const BaldrMech::Thought& t, bool answer);
    bool over(const Object& o, const Object::Thinking& t) const;
    const BaldrMech::Thought* pick(const Object& o, int kind, bool answer);
    void start_move(Object& o, const BaldrMech::Thought& t);
    void run_move(Object& o);
    unsigned state_of(const Object& o) const;
    bool sees(const Object& o, const Object& other) const;
    int random(int n);

    Files files_;
    BaldrFormat format_;
    std::vector<std::vector<std::string>> sound_files_;
    bool started_ = false, groups_ = false;
    BaldrGroup waz_files_, mech_files_, sprite_files_;
    std::unique_ptr<ArenaIndex> arenas_;
    std::unique_ptr<ArenaFile> arena_;
    std::vector<Tile> tiles_;
    std::map<int, std::unique_ptr<WazFile>> waz_;
    std::map<int, std::unique_ptr<BaldrMech>> mechs_;
    std::vector<std::unique_ptr<Object>> objects_;
    std::vector<std::unique_ptr<Object>> born_;
    int serial_ = 0;
    struct Solid { Box box; bool like_mech; };
    std::vector<Solid> solids_;  // the things that are in the way, this frame
    std::set<size_t> alive_;     // the pictures of the arena that are things
    bool opened_ = false;   // 0x1e5, and 0x1e2 is still to come
    bool fighting_ = false; // between 0x1e2 and its end: they can be hurt and walls stop them
    bool held_ = false;     // 0x1e6: nobody moves
    bool counts_ = false;   // 0x1ee: what they act costs heat and hurts too
    std::vector<Goal> goals_;
    std::vector<Wave> waves_;
    bool survival_ = false;
    int survivor_hp_ = -1, survivor_force_ = -1; // what the last stage left (Dive2 0x77dd4c, 0x77dd50)
    int goal_ = -1;          // the first in rank that has come true
    int goal_end_ = -1;      // of those that end the fight
    int wave_ids_ = 0;
    int ending_ = -1;        // frames until it is over
    int wave_clock_ = 0, fight_clock_ = 0, intro_ = 0;
    int countdown_ = -1, counted_ = 0, broken_ = 0;
    unsigned keys_ = 0, keys_new_ = 0;
    int key_age_[3] = {99, 99, 99}; // frames since each attack button went down
    std::array<int, 14> hand_{0, 3, 7, -1, -1, -1, -1, -1, -1, 36, 43, 60, -1, -1}; // 0x423e40: near, dashing, far, moving; force
    bool own_hand_ = false; // the script gives the weapons (0x20f)
    Record record_;
    int combo_damage_ = 0, combo_kills_ = 0;
    std::array<int, 14> slot_kills_{}; // of this combo
    std::array<int, 14> slot_place_{}; // its place in this combo, from 1
    Camera camera_;
    // How slow it goes (0x1eb): percent over, from one to another; at 2000 a frame takes 21 steps.
    double slow_from_ = 0, slow_to_ = 0;
    int slow_time_ = 1, slow_at_ = 1;
    int ramp_ = 0, ramp_at_ = 0;
    int frame_ticks_ = 1;
    std::vector<std::vector<int>> commands_;
    uint32_t seed_ = 1;
    int clock_ = 0;
};

} // namespace nexas
