// The fights on the net of BALDR FORCE EXE (BaldrForce.exe; addresses are its own): machines, what they shoot, a map, the scenes
// acted there. Thirty steps a second; places are pixels, speeds pixels × 256 a step, angles degrees (0 right, 90 down).
#pragma once

#include "draw.h"
#include "arms.h"
#include "fight_files.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace nexas::force {

inline constexpr int None = -999, NoBlock = 157, NoTurn = 32768;
inline constexpr int BarLife = 2080, FullHeat = 130, FullGauge = 10000;

struct Thing;

// A number on its way to another (0x4489a0). turn and look go round at 360 × 256.
struct Track {
    int on = 0; // 2: the shorter way; 3: its vector ends there
    int from = 0, to = 0, offset = 0, step = 0, now = 0;
    int goal() const { return to + offset; }
    void set(int value) { from = to = now = value, offset = step = 0; }                 // 0x448850
    void go(int start, int end, int more, int by) {                                     // 0x448890
        from = now = start, to = end, offset = more;
        step = start >= end + more ? -(by < 0 ? -by : by) : (by < 0 ? -by : by);
    }
};
struct Vector {
    bool on = false;
    int left = 0; // frames, 0 = no end
    Track turn, speed, rise, look;
};

struct Target {
    Thing* who = nullptr;
    int x = 0, y = 0, z = 0, dx = 0, dy = 0, dz = 0;
    int box_x = 0, box_y = 0, box_z = 0;
    int box = 0, next_box = 0, way = 1; // which of its boxes (0x4404e0)
};

// What is drawn of a thing: a frame of a .spr (0x412d00).
struct Sprite {
    const SpriteFile* file = nullptr;
    bool shown = true, runs = false, clipped = false;
    int order = 128;
    int x = 0, y = 0, z = 0;
    int blit = 0, value = 0, value2 = 0; // DrawBlit
    int width = 256, height = 256;
    int frame = 0, turn = 0; // the frame shown is their sum
    int step = 0, animation = 0, left = 0;
    bool loops = false;

    const SpriteFile::Frame* now() const;
    void play(int which, bool loop, bool again); // 0x4131d0
    void hold(int which, int at);                // 0x413300
    bool box(int which, SpriteFile::Box& out) const; // 0x414a30
};

enum class Kind : uint8_t { Machine = 5, Shot = 6, Effect = 7 };
enum class Mind : uint8_t { Player, Player2, Follows, Follows2, Computer };
enum Posture : int8_t { Stand, Walk, Dash, Brake, Search, Jump, Down, Rise, ComeIn, Leave, LeaveSlowly };

struct Act { // an entry of the queue of something acted (0x44c860)
    enum Kind { Go, Look, Attack, Show, Hide, Die, ComeIn, Leave, LeaveSlowly };
    int kind = 0, a = 0, b = 0, c = 0, d = 0;
};

struct Machine { // what only a machine has (+38)
    Mind mind = Mind::Player;
    int level = 0, height = 0, walk_speed = 0;
    int power = 10, power_special = 10; // tenths
    int heating = 100, heating_special = 100; // %
    int life = BarLife, bars = 2, all_bars = 2, healing = 0; // life it gets back a little at a time
    int heat = 0, defence = 0, breaker = 300;
    int sound_walk = 40, sound_dash = 121, sound_run = 122, sound_brake = 123, sound_search = 124, sound_land = 41;
    int posture = -1, walk_kind = 0, weapon_level = -1;
    int way = 0; // +38: 0 stands, 1 dashes, 2 searches, 3 lies, 4 comes or goes
    int gauge = 0;
    bool attacking = false, combo = false, cancel = true, crash = false;
    int combo_end = 0, protected_for = 0;
    std::array<bool, 13> used{};
    std::array<int, 13> hits{}, damage{}, times{}, resist{};
    int combo_hits = 0, combo_damage = 0, combo_less = 0;
    int last_slot = -1, queued = -1, dies_in = 0;
    int combo_count = 0;
    // The mind of the computer (0x455300): rows of its .cpu, -1 = none.
    struct {
        bool free = true;          // to choose how it moves
        int state = 0, left = 0;   // 0 nothing chosen, 1 it waits before it moves, 2 it moves
        int move = -1;
        int stage = 0, combo = -1, step = -1, wait = 0; // 0 no attacks, 1 a row of them, 2 the last one ends
        int guard = -1, guard_stage = 0, guard_wait = 0;
        Thing* target = nullptr;
        int dx = 0, dy = 0, dz = 0; // where to, from where it is
        int angle = 0, turn = 0, side = 0;
    } cpu;
    // Acting (0x44cf30).
    std::vector<Act> acts;
    int act_wait = 0, act_stage = 0;
    bool acting = false;
};

struct Shot { // what only a shot has
    int from_attack = -1, from_block = 0, from_step = 0;
    int wide = 0;                                                          // how far a beam strays from the one it follows
    int low = 0, high = 0, turn = 0, step = 0, way = 1, step_from = 0, step_to = 0; // its swing (+38.c)
};

struct EffectState {
    int number = 0, stage = 0, a = 0, b = 0, c = 0, d = 0, time = 0;
    int speed = 0, speed_to = 0, speed_step = 0, way = 0; // px × 256
    int size_step = 0;
    bool over = false;
};

struct Thing {
    Kind kind = Kind::Machine;
    bool alive = true;
    int id = 0;
    Thing *owner = nullptr, *previous = nullptr, *next = nullptr, *first = nullptr, *last = nullptr, *touched = nullptr;
    Sprite sprite;
    int animation = 6, under = 1; // +60.c, +60.10: its shadow, 0 none, 1 a flat one, 2 a whole one
    SpriteFile::Box body, feet;   // of its first frame

    // Where it is (+64).
    int64_t fx = 0, fy = 0, fz = 0; // × 65536
    int x = 0, y = 0, z = 0, last_x = 0, last_y = 0, last_z = 0;
    int heading = 90, speed = 0, rise = 0, facing = 90, last_speed = 0;
    Vector vectors[6]; // 0 its own way, 1 its weight, 2 thrown back, 3 its attack, 4 pushed, 5 the search dash

    // What it does (+68).
    int follow = 0;      // a shot: 1 stays with what shot it, 2 a piece of a beam
    int attack_kind = 0; // 1: the force crash
    int team = 0, index = -1, character = 0;
    Thing *smoke = nullptr, *smoke2 = nullptr;
    bool smoked = false;
    const AttackFile::Attack* attack = nullptr;
    const AttackFile* attacks = nullptr;
    int attack_number = -1, slot = 0;
    int block = -1, asked = NoBlock, order = 0, step = 0;
    std::array<uint8_t, 4> repeats{};
    bool shown_over = false;
    std::array<int, 128> times{};
    int loops = 0;
    int tall = 0, deep = 0; // above and below its place
    int side_x = 1, side_y = 1; // the ways it went last
    std::array<int, 32> distance{};
    int nearest = -1, block_left = 0, sight = -1;
    bool alone = false; // moves while everything else stands still
    int start_heat = 0;
    Target targets[4]; // 0 the first, 1 the enemy, 2 the third, 3 remembered by what it shoots
    int shots_left = 0, shots_each = 0, shot_wait = 0;
    Target shot_box; // which box its shots come from
    int spread = 0, spread_random = 0, spread_place = 0, spread_height = 0;
    int next_each = 0, next_wait = 0, next_spread = 0, next_random = 0, next_place = 0, next_height = 0;
    int spread_low = 0, spread_high = 0, spread_step = 0;
    int hits_taken = 0, hits = 0, shot_hits = 0, hit_wait = 0, breaker = 0, stopped = 0;
    int usual = 6;
    bool usual_again = true, usual_loops = true;
    int count = 0, count2 = 0, look_ahead = 300;
    bool moved = false;
    std::array<uint8_t, 7> meets{}; // what stops it: friends, foes, their shots, foes' shots, things, walls, the edge (2: it slides)
    int touches = 0;                // bits: 1 friend, 2 foe, 4 5 .., 32 stands on a wall
    int landing = -1, landing_time = 0, lift = 0, floor = 0, down = 0, thrown = 0, stun = 0, stun_less = 0, stun_frame = 0;
    Row hurt; // how it was thrown back
    int size = 256, size_to = 256, size_step = 0;
    int blink = -1, blink_frame = 0, step_blit = 0, step_value = 0;
    std::array<int, 4> sounds{-1, -1, -1, -1};

    Machine machine;
    Shot shot;
    EffectState effect;

    const AttackFile::Block* now() const {
        return attack && block >= 0 && block < static_cast<int>(attack->blocks.size()) ? &attack->blocks[block] : nullptr;
    }
    const Row* now_step() const {
        const auto* b = now();
        return b && step < static_cast<int>(b->steps.size()) ? &b->steps[step] : nullptr;
    }
    bool is_machine() const { return kind == Kind::Machine; }
    bool computer() const { return machine.mind == Mind::Computer; }
};

// What the frames of a fight are drawn with.
struct View {
    Thing* owner = nullptr;    // the machine it belongs to
    int x = 0, y = 0;          // the middle of what is seen
    int left = 0, top = 0;     // of the map
    int high = 0, down = 0;    // of the screen: how high it is, 0 all of it, and where it begins
    int follows = 0;           // 0 nothing, 1 a place, 2 a machine, 3 two
    Thing *first = nullptr, *second = nullptr;
    int to_x = 0, to_y = 0, limit_x = 80, limit_y = 80;
    int speed = 32, speed_step = 0, speed_to = 32;
    bool there = true;         // where it wants to be
    int64_t fx = 0, fy = 0;    // × 65536
    int hold = 0, held = 0, quake = 0, quake_now = 0, quake_loss = 1024, quake_fade = 0; // +100 ..
    int zoom_x = 256, zoom_y = 256, zoom_to_x = 256, zoom_to_y = 256; // how much of the map is seen, 256 = as much as the screen holds
    int zoom_step_x = 0, zoom_step_y = 0, zoom_back_x = 0, zoom_back_y = 0;
};

class Fight {
public:
    struct Files {
        std::function<std::optional<Bytes>(const std::string& path)> read; // "Bmp/Meka/akira.spr"
        std::function<int(const std::string& picture, int how)> texture; // "Bmp/Meka/akira001.grp"; how: 1 its shape in black, 2 nothing of it clear, -1 = none
        std::function<void(const std::string& file, int number, bool loop)> sound; // number: -1 a voice, 1000 a door
        std::function<void(int number)> hush; // -1 all
        std::function<bool(const std::string& picture, int& width, int& height)> size;
    };
    explicit Fight(Files files);
    ~Fight();

    // A builtin (0x84 .. 0xd0) with its result; nullopt: not one of these.
    std::optional<int> command(int id, const std::vector<int>& args, const std::string& text);
    bool waiting() const;  // a builtin that waits goes on
    void step();           // a thirtieth of a second
    void finish();         // what a builtin waits for, at once
    void draw(DrawList& list) const;

    bool here() const { return entered_; }
    bool fighting() const { return fighting_; }
    int result() const { return result_; }
    enum Keys : unsigned { Up = 1, Down_ = 2, Left = 4, Right = 8, AttackA = 16, AttackB = 32, AttackC = 64, DashKey = 128 };
    void key(unsigned which, bool down);
    void let_keys_go() { keys_ = 0; }
    void win(); // nobody plays it: as if it had been won
    void lose();
    static constexpr int Fought = 0x187;         // a line of the log: how a fight went
    std::function<int()> difficulty; // -1 very easy .. 2 hard

    const std::vector<std::pair<std::vector<int>, std::string>>& log() const { return log_; } // what the scene was made with
    void replay(const std::vector<std::pair<std::vector<int>, std::string>>& log);
    void clear();

    Arms arms; // the player's
    // What the player knows of each machine (0x7cbd1c).
    struct Met {
        bool met = false, known = false, pilot = false; // its picture, its name, who is in it
        int fights = 0;
    };
    std::array<Met, Machines> records{};
    void start_records(); // of a new story (0x4a7ff0)

    // What a weapon looks like before a fight (0x42ee40): the machine shows it on another, again and again.
    static constexpr int ShowHigh = 304, ShowTop = 176; // its picture; where it is under the thirteen, 0 over the list
    void open_show();
    void show_weapon(int number);
    void put_show(int top);
    bool showing() const { return show_.on; }
    // Practice before a fight (0x42f3f0): the player's machine against one that only stands there and does not die.
    void open_practice();
    const Machine* practising() const { return practice_ && machine(0) ? &machine(0)->machine : nullptr; }
    std::string attack_name(int number); // Shift-JIS, of the player's machine
    int attack_heat(int number);

private:
    struct Unit { // the files of a machine
        std::optional<SpriteFile> sprite;
        std::optional<AttackFile> attacks;
        std::optional<MindFile> mind;
        std::vector<std::string> voices; // 12 groups of 4
    };
    struct Coming { // 0xcd
        int state = 0, when = 0, most = 0, team = 0, character = 0, level = 0, mind = 0, bars = 0;
    };
    struct End { // 0xcf
        bool on = false;
        int kind = 0, a = 0, b = 0;
    };
    struct Prop { // a thing of the map
        Sprite sprite;
        int home = 0;               // its x
        int door = -1, kind = 0, to = 0, speed = 0, now = 0; // the row of its moves; how it moves now, 0 it does not
        int seen = None;            // of its first piece, from the top
        bool moving = false;
    };
    struct Source { // 0x8f: an effect that comes again and again
        int number = -1, times = 0, every = 0, wait = 0; // every: < 0 at random
        int of = -1, x = 0, y = 0, z = 0, wide = 0;
    };
    struct Obstacle {
        int kind, x_kind; // 0 friend, 1 foe, 2 its shots, 3 the foe's shots, 4 a thing, 5 a wall, 6 the edge
        SpriteFile::Box box;
        Thing* who;
    };

    // fight_motion.cpp
    void rest(Thing& t);                                  // its own vectors at the start
    void step_vectors(Thing& t);                          // 0x448960
    void step_track(Thing& t, Vector& v, int which);
    void sum_vectors(Thing& t);                           // 0x448c90
    void limit_shot_turn(Thing& t, Vector& v);            // 0x448b30
    void fall(Thing& t);                                  // 0x440300
    void move_all();                                      // 0x446340
    void move_machine(Thing& t);
    void move_free(Thing& t);
    bool move_with_owner(Thing& t);                       // 0x4467f0
    void slide(Thing& t, int from_x, int from_y, bool again); // 0x444890
    void what_stops(const Thing& t, std::array<uint8_t, 7>& out) const; // 0x4461d0
    std::vector<Obstacle> obstacles(Thing& t, const SpriteFile::Box& around);
    void push_others(Thing& t, const std::vector<Obstacle>& touched); // 0x446060
    void stands_on_wall(Thing& t, const SpriteFile::Box& box, int layer); // 0x446ad0
    SpriteFile::Box body_at(const Thing& t, int x, int y) const;
    bool leaves(Thing& t);                                // 0x4465b0
    void measure();                                       // 0x41abf0
    void place(Thing& t, int x, int y, int z);            // 0x4486d0
    void face(Thing& t, int degrees);                     // 0x43fd20
    void head(Thing& t, int vector, int degrees);         // 0x43f5c0
    void push(Thing& t, int vector, int from, int to, int by); // 0x440c80
    void first_sizes(Thing& t);                           // 0x4431f0
    bool clear_line(int x, int y, int x2, int y2, int layer) const; // 0x420c30
    int clear_way(const Thing& t, int vector, int far) const; // 0x420e10
    bool sees(Thing& t);                                  // 0x44ec70

    // fight_machine.cpp
    void posture(Thing& m, int which);                    // 0x41a8e0
    void begin_posture(Thing& m);
    void step_posture(Thing& m);
    void think(Thing& m);                                 // component 1
    void think_player(Thing& m);                          // 0x418820
    bool flow(Thing& m, int degrees);                     // 0x4189f0
    void look(Thing& m);                                  // component 3
    void aim(Thing& m);                                   // 0x4186f0
    void pick_enemy(Thing& m);                            // 0x4187b0
    int attack_keys(Thing& m, bool queue);                // 0x4180d0
    bool dash_keys(Thing& m);                             // 0x418610
    void used_attack(Thing& m, int slot, int number);     // 0x418360
    void end_combo(Thing& m);                             // 0x418bd0
    void combo_over(Thing& m);                            // 0x418c40
    bool land(Thing& m);                                  // 0x418500
    void landing_show(Thing& m);                          // 0x4190c0
    int land_or_hurt(Thing& m);                           // 0x4192a0
    int show_landing(Thing& m);                           // 0x4192c0
    int show_hurt(Thing& m);                              // 0x419420
    void show(Thing& m, bool force, int animation, bool again, bool loop); // 0x41aa90
    void usual_show(Thing& m, int animation, bool again, bool loop); // 0x418f90
    void usual_or_air(Thing& m, int animation, bool again, bool loop); // 0x419020
    void remember(Thing& m, int animation, bool again, bool loop); // 0x418ff0
    void meets(Thing& m, std::array<uint8_t, 7> what);
    int quarter(const Thing& m) const;                    // 0x41aa10
    int heat(Thing& m, int more);                         // 0x41ae50
    int heat_of(const Thing& m, int number) const;        // 0x41ad70
    bool gauge(Thing& m, int more);                       // 0x41ab50
    void die(Thing& m, bool quiet);                       // 0x41af70
    bool dying(Thing& m);                                 // 0x41b2a0
    int stepped_on(Thing& by, Thing& m);                  // 0x41b2f0
    void set_up(Thing& m, bool all);                      // 0x41b580
    void reset(Thing& m, bool all);                       // 0x41b8a0
    void forget(Thing& m);                                // 0x41a9a0
    Thing* add_machine(int team, int slot, int character, int level, int mind, int x, int y, int z); // 0x41bc10
    int weapon_number(const Thing& m, int slot) const;
    int first_row(const Thing& m, int number) const;      // 0x43ef50

    // fight_attack.cpp
    bool start_attack(Thing& t, int number);              // 0x43f1f0
    void stop_attack(Thing& t);                           // 0x43f0f0
    bool enter_block(Thing& t, int order);                // 0x443ae0
    bool step_attack(Thing& t);                           // 0x444030
    int leave_block(Thing& t);                            // 0x444310
    int step_done(Thing& t);                              // 0x443350
    int start_step(Thing& t, int step);                   // 0x443510
    int step_times(Thing& t);                             // 0x443840
    int next_order(Thing& t);                             // 0x443430
    bool find(Thing& t, const Row& how, Target& out, bool resolve_box = true, const Thing* from = nullptr); // 0x4406e0
    bool to_box(Target& target, const Row& how, int box);  // 0x440a70
    void pick_box(const Row& how, Target& target);        // 0x4404e0
    void set_heading(Thing& t, int vector);               // 0x43f9f0
    void set_facing(Thing& t, int vector);                // 0x43fde0
    void set_speed(Thing& t, int vector);                 // 0x440b90
    void set_height(Thing& t, int vector);                // 0x440170
    void home(Thing& t);                                  // 0x43f760
    void home_slower(Thing& t);                           // 0x43fb60
    void face_target(Thing& t);                           // 0x43fd60
    void swing(Thing& t);                                 // 0x43f600
    void set_size(Thing& t);                              // 0x440df0
    void step_size(Thing& t);                             // 0x440ee0
    void place_at_target(Thing& t, const Row& block);
    void after_image(Thing& t);                           // 0x43f490
    void attack_sound(Thing& t, const Row& step);         // 0x442dc0
    void hush_sounds(Thing& t);                           // 0x442eb0
    void end_thing(Thing& t);                             // 0x442ee0
    void shots_begin(Thing& t);                           // 0x4da2e8
    void shots_step(Thing& t);                            // 0x4da2f4
    void shots_change(Thing& t, bool born);               // 0x449be0
    Thing* shoot(Thing& t, int which);                    // 0x44a4a0
    void place_shot(Thing& shot, Thing& by, int which);   // 0x449d20
    void turn_shot(Thing& shot, Thing& by);               // 0x449ed0
    void look_shot(Thing& shot, Thing& by);               // 0x44a0b0
    void shot_point(Thing& t, bool of_target, int how, int& x, int& y); // 0x440640
    void chain_ends(Thing& t);                            // 0x449790
    void beam_hit(Thing& t, bool goes_on);                // 0x4497c0

    // fight_hit.cpp
    void hit_all();                                       // 0x441220
    bool touch(Thing& by, Thing& what, int& x, int& y, int& z); // 0x442780
    int hit(Thing& by, Thing& what, int x, int y, int z); // 0x441530
    int damage(Thing& by, Thing& what);                   // 0x442350
    void take_breaker(Thing& by, Thing& what, int amount); // 0x4425e0
    int take_life(Thing& by, Thing& what, int amount);   // 0x441100
    int throw_back(Thing& by, Thing& what);               // 0x441cb0
    void throw_way(Thing& by, Thing& what, int how);      // 0x441fd0
    void throw_up(Thing& what, int lift, int how);        // 0x441f70
    int shot_back(Thing& by, Thing& what);                // 0x442230
    void hurt(Thing& by, Thing& what);                    // 0x440ff0
    void mark(Thing& by, const Thing& what);              // 0x442300
    void clash(Thing& a, Thing& b, int x, int y, int z);  // 0x4426b0
    void blink(Thing& t, int how);                        // 0x44ea20

    // fight_mind.cpp
    void think_computer(Thing& m);                        // 0x455300
    void clear_mind(Thing& m);                            // 0x454d80
    const MindFile* mind_of(const Thing& m) const;
    int choose(const std::vector<std::pair<int, int>>& chances); // of rows with their chance in 1000, -1 = none
    bool state_free(Thing& m, int mask, bool now);        // 0x454ee0
    bool fits(Thing& m, const Row& when, int rank, bool now); // 0x4551e0
    int choose_move(Thing& m);                            // 0x453ac0
    void begin_move(Thing& m, int number);                // 0x453880
    void end_move(Thing& m);                              // 0x453990
    void step_move(Thing& m);                             // 0x4539e0
    void go_move(Thing& m);                               // 0x454e50
    void aim_move(Thing& m, const Row& move, bool turn);  // where it goes
    void head_move(Thing& m, const Row& move);            // 0x455380, 0x4553d0
    int choose_combo(Thing& m);                           // 0x4530d0
    void begin_combo(Thing& m, int combo, int step);      // 0x452eb0
    void step_combo(Thing& m);                            // 0x452f50
    void react(Thing& m);                                 // 0x453360: the enemy of what begins an attack
    void step_guard(Thing& m);                            // 0x453690

    // fight_acting.cpp
    void begin_acts();                                    // 0x44cc20
    bool begin_act(Thing& m, int which);                  // 0x44cc80
    void step_acts(Thing& m);                             // 0x44d000
    void acts_over(Thing& m);                             // 0x44ced0
    void begin_fight();                                   // 0x44aa00
    void step_fight();                                    // 0x44ef60
    int ends(int kind, int who, bool settle);             // 0x44ad70
    void end_fight();                                     // 0x44eef0
    void act(int slot, const Act& a);                     // 0x44c9e0
    void place_props();                                   // 0x41e360
    void move_prop(Prop& p, int how);                     // 0x44bdf0
    void step_props();
    Prop* prop(int number);
    bool wait_over();
    void step_coming();                                   // 0x44d500
    bool come(Coming& c);                                 // 0x44d5c0
    void hurry_coming();                                  // 0x44d3f0
    int free_gate();                                      // 0x44d730
    int enemies() const;
    int enemies_left() const;                             // 0x44bec0: with those still to come
    void award(const Thing& fallen, int amount);          // 0x41aae0: life for whoever fought it
    void heal(Thing& m);                                  // 0x44fcb0, 0x44fd90
    bool load_map(const std::string& name, int area);
    int apply(int id, const std::vector<int>& a, const std::string& text);

    // fight_look.cpp
    void follow(int mode, Thing* first, Thing* second, int limit = None); // 0x41e510
    void step_look();
    void look_at(int& x, int& y) const;                   // 0x41e8d0: where it wants to be
    void put_look(int x, int y);                          // 0x41eed0
    void shake(int x, int y, int strength, int time);     // 0x41e6b0
    void zoom(int from, int to, int step, int back);      // 0x422a50
    void steady();                                        // 0x41e630

    // fight_effect.cpp
    Thing* effect(Thing* of, int number, int x, int y, int z); // 0x4267a0
    void step_effect(Thing& t);
    bool world_box(const Thing& t, int which, int& x, int& y) const; // the middle of a box, on the picture
    void dust(Thing& of, int x, int y, int how);          // 0x4269e0
    void steps_dust(Thing& of);                           // 0x426d10
    void spark(Thing& of, const Row& how, int x, int y, int z); // 0x426e20

    void draw_map(DrawList& list) const;
    void draw_sprite(DrawList& list, const Sprite& s, int under, int cut) const;
    void draw_gauges(DrawList& list) const;

    Unit& unit(int character);
    const SpriteFile* effects();
    Thing& add(Kind kind);
    void remove(Thing& t);
    void sweep();
    Thing* machine(int slot) const { return slot >= 0 && slot < 32 ? machines_[slot] : nullptr; }
    static bool good(const Thing* t) { return t && t->alive; }
    void sound(int number, bool loop = false);
    void step_sources();                                  // 0x426f50
    bool advance(Sprite& s, const std::array<int, 128>* times = nullptr); // 0x423780: over
    void step_blink(Thing& t);                            // 0x4229f0
    void hush(int number);
    int random(int below) { // rand() % n
        seed_ = seed_ * 214013 + 2531011;
        const int r = static_cast<int>(seed_ >> 16 & 0x7fff);
        return below > 0 ? r % below : 0;
    }
    int between(int low, int high) { return high - low + 1 <= 0 ? low : low + random(high - low + 1); }
    static bool given(int value) { return value != -NoTurn; }

    Files files_;
    std::map<int, Unit> units_;
    std::optional<SpriteFile> effect_file_, thing_file_;
    std::optional<AttackFile> shots_file_;
    std::optional<MapFile> map_;
    std::string map_name_;
    MapFile::Area area_{};
    std::vector<Prop> props_;
    std::vector<std::unique_ptr<Thing>> things_;
    void voice(Thing& m, int row, int which);             // 0x4559c0
    std::array<Thing*, 32> machines_{};
    View look_;
    bool entered_ = false, fighting_ = false;
    int result_ = -1, ended_ = -1, end_wait_ = 0, killed_ = 0, clock_ = 0, coming_clock_ = 0, frame_ = 0, held_ = 0; // held_: how many attacks stop the rest
    uint32_t seed_ = 1;
    unsigned keys_ = 0, keys_new_ = 0;
    std::array<unsigned, 32> keys_past_{}; // held 1, 2 .. frames ago
    std::vector<Coming> coming_;
    int coming_again_ = 0, coming_left_ = 0;
    std::array<End, 8> ends_{};
    int wait_ = 0, waited_ = 0, wait_a_ = 0, wait_b_ = 0;
    int next_id_ = 0;
    std::array<Source, 8> sources_{};
    int voice_rank_ = 0, voice_until_ = 0;
    bool replaying_ = false;
    struct {
        bool on = false;
        int top = ShowTop, number = -1, wait = 0, time = 0;
    } show_;
    void stand_show(); // 0x42f030
    void step_show();  // 0x42f280
    bool practice_ = false;
    void refill();
    std::vector<std::pair<std::vector<int>, std::string>> log_;
};

int sine(int degrees);   // × 65536
int cosine(int degrees);
int angle(int x, int y, int to_x, int to_y); // 0x40d430
int eighth(int degrees, int each = 45);      // 0x40d810
int around(int degrees);

} // namespace nexas::force
