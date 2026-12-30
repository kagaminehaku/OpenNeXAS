#pragma once

#include "profile.h"
#include "program_code.h"
#include "scene.h"
#include "script_program.h"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace nexas {

// Click: message shown. Time: ms delay. Choice: pick from SceneState::choices.
// Button: click one of SceneState::buttons (resume with its layer id, or -1).
// SystemMenu: the engine's own screen (ms = builtin id: 3 load, 4 config, 5-8 extras, 10 quit).
// Movie: SceneState::movie_file plays (0x00e); resume when it ends or is skipped.
enum class WaitKind { Click, Time, Choice, Ended, Button, SystemMenu, Movie, BgmPos };

struct VmWait {
    WaitKind kind = WaitKind::Ended;
    int ms = 0;
    int skip_mode = 0; // Wait(time, mode): 0 = click+skip, 1 = skip only, 2 = unskippable
    bool restart_auto_delay = false; // explicit click wait after a continuing message
};

// Shared by all saves: global flags (0x160/0x161), lines already read, CG unlocks.
struct GlobalData {
    std::map<int, int> flags;
    // The exe's four global lists, by the id of their setter (0x162, 0x164, 0x166, 0x168) → index → value.
    std::map<int, std::map<int, int>> lists;
    std::unordered_set<std::string> read_lines;
    std::set<int> seen_visuals;
    // The choices picked before (0x4547d0 / 0x454990): per script, the Line operand the VM last
    // passed (+0x20c) when the choice showed, "file:line" -> bit i for choice slot i (0-15).
    std::map<std::string, int> chosen;
    // Save slots 1-99 protected with the wheel (the global block's first 99 ints, [0x632608]).
    std::set<int> protected_slots;
};

struct FrameSnapshot {
    std::string program;
    int pc = 0;
    bool marked = false;
};

struct UserFrameSnapshot {
    std::string owner;
    uint32_t uid = 0;
    int pc = 0;
    std::map<int, int> int_vars;
    std::map<int, std::string> str_vars;
};

// A script object (ScriptVm::ScriptObject).
struct ScriptObjectSnapshot {
    int slot = 0;
    std::string program;
    int update = -1, finish = -1;
    std::map<std::string, std::map<int, int>> vars;
};

// Everything needed to resume the interpreter at a wait point.
struct VmSnapshot {
    std::vector<ScriptObjectSnapshot> objects;
    std::string program;
    int pc = 0;
    std::vector<FrameSnapshot> calls; // bottom to top
    std::vector<int> expr_stack;
    int registers[4] = {};
    std::map<std::string, std::map<int, int>> vars;
    std::map<std::string, std::map<int, std::string>> str_vars;
    std::map<int, int> global_int_vars;
    std::map<int, std::string> global_str_vars;
    std::vector<std::string> initialized_programs;
    std::vector<UserFrameSnapshot> user_calls;
    std::map<int, int> sys_vars;
    int last_line = 0;
    int parfait_choice = 0;
};

// Interpreter for NeXAS script bytecode, following the step function of まじこい.exe (0x51FA10).
// run() executes until the script has to wait for the player (click, timer, choice) or ends;
// resume() continues after that, optionally with a result in R0 (the chosen choice value).
class ScriptVm {
public:
    using ProgramLoader = std::function<const ScriptProgram*(const std::string&)>;

    ScriptVm(ProgramLoader loader, SceneState& scene);

    bool start(const std::string& file, int function);
    bool start_with_args(const std::string& file, int function, const std::vector<int>& args);
    void reset_state(); // forget variables and system variables for a fresh start
    void resume() {}
    void resume(int result);
    bool jump_to_function(int function); // jump to function in current script keeping scene (Aozora 0x41ade0)
    VmWait run();
    void run_callback(int function, const std::vector<int>& values);
    // One frame of the script objects, 60 a second.
    void step_script_objects();
    bool has_script_objects() const { return !script_objects_.empty(); }

    const ScriptProgram* program() const { return program_; }
    int last_line() const { return last_line_; } // the last Line opcode's operand (exe VM +0x20c)
    size_t call_depth() const { return calls_.size(); } // 0 = in the function started last (not a call)
    bool is_ended() const { return ended_; }
    GlobalData& global() { return global_; }

    VmSnapshot capture() const;
    bool restore(const VmSnapshot& snapshot);

    std::function<void(const std::string&)> trace;
    // Called before every builtin with its id and argument values (tools: nexas_run's step log).
    std::function<void(uint32_t, const std::vector<int>&)> on_builtin;
    // BALDR SKY 0x160/0x162/0x164/0x166/0x168 changed a global flag/list with a nonzero save
    // argument: Dive1 handlers 0x61d6f0/0x61d7a0/0x61d850/0x61d900/0x61d9b0 call 0x58e880 and
    // persist before returning. Engine binds this only while open; standalone VM tests leave it empty.
    std::function<void()> on_global_save;
    // BALDR SKY combat difficulty (Steam 0x1e8/0x1e9 -> Dive1 0x1db/0x1dc ->
    // 0x587260/0x587270, global [0x76d43c]): the game layer binds these to
    // settings option 660 while open (live read/write, no cached copy);
    // unbound (runner/tests) battle_difficulty below is the store. It is
    // config state, not script state: reset_state() leaves it, and
    // Engine::open() restores the exe default 2 (0x58dbe8 -> 0x58dc54).
    std::function<int()> battle_difficulty_get;
    std::function<void(int)> battle_difficulty_set;
    int battle_difficulty = 2;
    // BALDR SKY choice save-point autosave switch: Steam 0x1a4 (0 args, expression result)
    // -> Dive1 0x1a2 (0 args, handler 0x41be3d) returns [0x833e80] (1 ON / 0 OFF; exe default
    // 1 at 0x58d823/0x58dc30). The game layer binds this to settings option 650 while open
    // (Steam config rows 650/651, descriptors 0x59ea83/0x59eae6; live read, no cached copy).
    // Unbound runner/VM tests use the exe default below. It gates the script's save point
    // (0x02c), not the selection event itself; reset_state() leaves it, and Engine::open()
    // restores the exe default 1.
    std::function<int()> baldr_save_point_autosave_get;
    int baldr_save_point_autosave = 1;

    // Set while an event plays from the 回想 / event lists (Majikoi 0x034; Aozora 0x02b replay vs 0x02c event).
    bool replay = false;
    bool event_mode = false;
    // Non-destructive "Unlock All" overlay (never persisted to global.json).
    bool unlock_all = false;
    std::map<int, int> unlock_flags;

    int read_global_flag(int id) const {
        auto it = global_.flags.find(id);
        int v = it == global_.flags.end() ? 0 : it->second;
        if (unlock_all) {
            if (auto u = unlock_flags.find(id); u != unlock_flags.end() && u->second > v) return u->second;
        }
        return v;
    }
    void write_sys_var(int id, int value) { sys_vars_[id] = value; }
    // Whether the script stopped at a call of this builtin.
    bool stopped_at(uint32_t builtin) const;
    int read_sys_var(int id) const {
        auto it = sys_vars_.find(id);
        return it == sys_vars_.end() ? 0 : it->second;
    }
    int read_global_list(int list_id, int index) const {
        int v = 0;
        if (auto l = global_.lists.find(list_id); l != global_.lists.end()) {
            if (auto it = l->second.find(index); it != l->second.end()) v = it->second;
        }
        if (unlock_all && index >= 0) {
            // Aozora EventStatus (0x168): 0=unseen, 2=in-progress, 1=cleared -> force 1 so unfinished prologue never hides Extra!
            if (list_id == 0x168 && generation == Generation::Aozora) return 1;
            int floor_val = (list_id == 0x168) ? 2 : 1;
            if (floor_val > v) return floor_val;
        }
        return v;
    }
    // 画面 / 立ちキャラの演出速度 (Button.dat rows 92 / 93, [0x632abc] / [0x632ac0], 0..32,
    // default 16): the screen transitions and the stand builtins run (32 - speed) / 16 as long.
    int screen_effect_speed = 16, stand_effect_speed = 16;
    // 演出速度変更無効 (Majikoi A builtins 0x008 = 1 / 0x007 = 0, EXE A-1 0x4c9f50 / 0x4c9f30, around
    // the opening in System.bin #40 / #41): HideStand and MoveStand then take their time unscaled
    // (Majikoi S reads the same variable there, EXE 0x546150 / 0x548fe0).
    bool effect_speed_locked = false;
    // ウィンドウの演出速度 (row 94, [0x632ac4]): the window opens / closes in max(1, 32 - speed) frames.
    int window_effect_speed = 16;
    // Milliseconds since some start, for the effects the script waits for. When unset, the VM
    // counts the time waits it hands out (the headless tools).
    std::function<int64_t()> clock;

    // What the exe can make the script wait for (its 0x57eeec states), with an effect type.
    enum class Busy { Screen = 0x80, Zoom = 0x100, Stand = 0x200, Window = 0x400, Se = 0x1000, Bgm = 0x4000, Layer = 0x200000 };

    // The random generator of 0x00c: MSVC rand() on the exe's own seed, which it sets to
    // time(NULL) at start (0x436705). The tools set it to a fixed value.
    uint32_t random_seed = 1;
    // The calendar of 0x01a (System.dat 63 / 64).
    int weekday_base = 0;
    bool leap_year = false;
    // Generation-specific VM dispatch & parameter conventions.
    Generation generation = Generation::Majikoi;
    // Parfait Remake's engine: a jump to another file leaves the calls as they are, so a Return there goes back to who
    // called the file left (Girls Frantic Clan 0x63e640, 0x63e6c0: only 0x63e7c0 and 0x63eb20 touch the depth).
    bool jumps_keep_calls = false;
    // BALDR SKY (Steam): the Steam Script.pac uses newer builtin ids than the Dive1 exe table.
    bool baldr_sky = false;
    // The battles of Dive1 (baldr_battle.h): a command of theirs (nullopt: not one), and whether something acted goes on.
    std::function<std::optional<int>(uint32_t, const std::vector<int>&)> battle_command;
    std::function<bool()> battle_acts;
    // Whether a fight goes on: the script waits for its end (0x1e2). begins: at the start of that wait, the place to come
    // back to for another try; lost: whether the last one was; says: somebody talks while it goes on (side, face, name, text).
    std::function<bool()> battle_fights, battle_lost;
    std::function<void()> battle_begins;
    std::function<void(int, int, const std::string&, const std::string&)> battle_says;
    // What the player of those battles has (baldr_gear.h): its commands, and a new game.
    std::function<std::optional<int>(uint32_t, const std::vector<int>&)> gear_command;
    std::function<void(int, int, const std::string&)> training_says; // 0x1b6
    std::function<void()> gear_reset;
    // The windows between the battles (WaitKind::SystemMenu, builtin::BaldrMenu + kind): whether there is one to wait for.
    std::function<bool(int)> gear_window;
    void wait_for_battle() { battle_waits_ = true; }
    // BALDR FORCE's net: a builtin with its result, nullopt when it is not one; whether what it waits for goes on.
    std::function<std::optional<int>(int, const std::vector<int>&, const std::string&)> net_command;
    std::function<bool()> net_waits;
    // GameProfile::baldr_2009; Dive2 of that year: Dive1 is there too (baldr_dive1.h, find_baldr_dive1).
    bool baldr_2009 = false;
    bool baldr_dive1_installed = false;
    // Sakaagari Hurricane (GameProfile::SakahariBuiltins): what its scripts use and Majikoi's do not.
    bool sakahari = false;
    // The setting "ask whether to save at the end of a chapter" (on when unset).
    std::function<bool()> baldr_ask_to_save;
    int result_sys_var = 34;
    int call_arg_sys_vars[8] = {35, 36, 37, 38, 39, 40, 41, 42};
    // Event.dat row → (file, function), for 0x16b (Majikoi) / 0x0b5 (Aozora).
    std::function<std::pair<std::string, int>(int)> event_entry;
    // Aozora EventGroup.dat / Event.dat queries (0x017 / 0x018 / 0x019).
    std::function<int(int, int)> event_group_entry;
    std::function<int(int)> event_extra;
    std::function<int(int, int)> event_char;
    // Parfait EventInfo.dat / StandInfo.dat queries (0x00c, 0x01a, 0x04d, 0x056, 0x05c, 0x05e).
    std::function<std::pair<int, int>(int)> event_date;
    std::function<std::vector<std::pair<int, std::string>>(int)> parfait_day_events;
    std::function<int(int, const std::function<bool(int)>&)> parfait_count_char_events;
    // Parfait CSelectMap (0x41eec0): evaluate EventInfo[ev] conditions and fetch display info (char0, char1, title).
    std::function<SceneState::ParfaitMapSlot(int, const std::function<bool(int)>&, const std::function<int(int)>&)> parfait_eval_map_slot;
    std::function<bool(int, int&, int&, std::string&)> parfait_event_display;
    // Bgm.dat / BGMInfo.dat loop_start sample for track row (< 0 = one-shot, >= 0 = looping).
    std::function<int(int)> bgm_loop_start;
    // Majikoi S 0x167 / 0x168 (GetLayerWidth / GetLayerHeight): pixel dimensions of an ImageLayer.
    std::function<std::pair<int, int>(const ImageLayer&)> layer_size;
    std::function<std::array<int, 4>(const ImageLayer&)> layer_box; // left, top, width, height
    std::function<std::array<int, 4>(int)> stand_box;               // the same of a slot's stand, on the screen
    std::function<int(int, int)> font_colour;                       // FontColor.dat's row, 0 red 1 green 2 blue: 0..15
    std::function<int(int)> stand_char_id;
    // Platinum: generation is Parfait, its own builtins (platinum.h). The hero's names are the player's: two of its
    // variables, and what a new story starts with.
    bool platinum = false;
    // BALDR FORCE EXE: the same with its own builtins (force.h).
    bool force = false;
    int force_fade_speed = 1;                       // force::FadeSpeed
    std::function<std::string(int)> item_name;      // ItemInfo.dat
    std::function<std::string(int)> net_arms;       // BALDR FORCE's weapons, by the builtin: 0x1e what has been made, 0x29 the first ones again
    std::function<std::string(int)> chapter_name;   // ChapterFlowInfo.dat
    std::function<bool(int)> force_voice_off;       // force::FirstVoice + the speaker
    static constexpr int HeroName = 1000;
    std::string hero_names[2];
    std::string hero_name(int part) const;
    void name_hero(const std::string& surname, const std::string& given);
    std::function<int(const std::string&)> picture_row, stand_row; // the row of a file
    // マジこい！ 0x423030: the Char.dat row (speaker) a Stand.dat row belongs to, -1 if none.
    std::function<int(int)> stand_row_speaker;
    std::function<bool(int)> stand_exit_slot; // StandPos.dat column 2 (マジこい！)
    // Aozora / Parfait @h<SUFFIX> live stand/face expression lookup: (char_id, suffix) -> Stand.dat row (-1 if none).
    std::function<int(int, const std::string&)> stand_by_suffix;
    // Aozora 0x028: Stand.dat char_id range lookup (char_id, find_last) -> first/last row matching char_id.
    std::function<int(int, bool)> stand_char_range;
    // A sound's length in ms (Se.pac name without extension; -1 when not found), for 0x17c.
    std::function<int(const std::string&)> se_length;
    // Archive existence query (Majikoi S 0x023, EXE 0x56aae0 -> 0x4e4150).
    std::function<bool(const std::string&)> file_exists;
    // Majikoi A 0x029: the CRC-32 of a file, 0 when it cannot be read (kind 0: in the archives, 1: in the game folder).
    std::function<uint32_t(const std::string&, int)> file_crc;
    // Majikoi A 0x02a: 0 = the running engine's own file name, 1..4 = the game's other programs.
    std::function<std::string(int)> program_file;
    std::function<std::pair<int, int>()> background_size; // of the picture that shows
    // Parfait Remake's engine: a slot's place on the screen, a table by its file name, an .spm's number of animations.
    std::function<bool(int, int&, int&)> stand_place;
    std::function<std::shared_ptr<DatTable>(const std::string&)> load_script_table;
    std::function<int(const std::string&)> animation_count;
    // Parfait Remake: the file of a system voice (what for, character: -1 the settings', -2 any), "" for none.
    std::function<std::string(int, int)> system_voice_file;
    bool fossette = false;       // generation is Aozora: Fossette's builtins over it (fossette.h)
    bool string_scripts = false; // Majikoi S's kind of scripts (strings, functions of their own) with other builtins: DiveX
    std::function<std::string(int)> stand_face_file; // Stand.dat's row -> its face's file
    // Majikoi A 0x00b..0x00d: the code of the single edition's engine; null when it cannot be read.
    std::function<const ProgramCode*()> program_code;
    // Event Mode play list queries (Majikoi A 0x050 / 0x051, EXE A-1 0x508190 / 0x4b1fc0).
    std::function<int()> event_playlist_index;
    std::function<int()> event_playlist_count;

    // Builtin id → calls the VM had no case for (they did nothing and returned 0). For the tools.
    const std::map<uint32_t, int>& unhandled() const { return unhandled_; }

private:
    struct Frame {
        const ScriptProgram* program;
        int pc;
        bool marked = false; // made by CallFile / CallLocal2: what ReturnFile goes back to
    };
    // Majikoi S user-defined function frame (0x8000+uid, EXE 0x4e5710 / 0x4e5830):
    // separate stack with its own bytecode, string literal table, local int vars and local str vars.
    struct UserFrame {
        const ScriptProgram* owner = nullptr;
        uint32_t uid = 0;
        const ScriptProgram* program = nullptr;
        int pc = 0;
        std::unordered_map<int, int> int_vars;
        std::unordered_map<int, std::string> str_vars;
    };
    struct Arg {
        int value;
        bool is_string;
    };

    void enter(const ScriptProgram* program);
    void run_init_codes(const ScriptProgram* program);
    void bind_parameters(int function, const std::vector<int>& args);
    const std::string& resolve_str(const ScriptProgram& prog, int handle) const;
    std::string& str_var_ref(int handle);
    int& int_var_ref(int idx);
    int alloc_str(std::string s);
    void call_function(const ScriptProgram* program, int function, const std::vector<Arg>& args, size_t first_arg);
    bool return_from_function();
    VmWait end();
    int get_var(int index) const;
    void jump_local(const ScriptProgram& prog, int pc, uint32_t label);
    void jump_search(const ScriptProgram& prog, int from, uint32_t label_op, uint32_t label);
    bool call_builtin(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait);
    bool call_builtin_baldr(const ScriptProgram& prog, uint32_t id, const std::vector<Arg>& args, VmWait& wait);
    // What the editions of 2009 have on top of it: nothing for another id, else whether the script waits.
    std::optional<bool> call_builtin_baldr_2009(const ScriptProgram& prog, uint32_t id, const std::vector<Arg>& args, VmWait& wait);
    std::optional<bool> call_builtin_sakahari(const ScriptProgram& prog, uint32_t id, const std::vector<Arg>& args, VmWait& wait);
    void run_script_object(int slot, int function, const std::vector<int>& values);
    void delete_script_object(int slot); // -1: all of them
    bool call_builtin_majikoi(const ScriptProgram& prog, uint32_t id, const std::vector<Arg>& args, VmWait& wait);
    bool call_builtin_aozora(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait);
    bool call_builtin_fossette(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait);
    bool call_builtin_parfait(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait);
    bool call_builtin_platinum(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait);
    bool call_builtin_force(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait);
    void reset_scene_for_title();
    bool call_builtin_majikoi_s(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait);
    // The builtins of the same engine that only BALDR SKY ZERO EXTREME's and Material Brave's scripts call.
    std::optional<bool> call_builtin_material_brave(const ScriptProgram& prog, uint32_t id, const std::vector<Arg>& args,
                                                    VmWait& wait);
    bool has_string_vm() const;
    bool call_builtin_zero_extreme(const ScriptProgram& prog, uint32_t id, std::vector<Arg> args, VmWait& wait);
    bool call_builtin_majikoi_a(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait);
    bool call_builtin_parfait_remake(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait);
    // One about pictures while there are planes: the numbers it names are the current plane's.
    bool call_builtin_on_plane(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait);
    bool on_plane_ = false; // it is being called with those numbers
    int64_t now() const { return clock ? clock() : own_clock_; }
    // A builtin's time scaled by an effect speed: frames × (32 - speed) / 16.
    int screen_ms(int value) const;
    int stand_ms(int value) const;
    bool stands_still() const;
    void forget_stand_motion(int slot);
    // An effect of `ms` starts on target; the script waits for it when `wait` is set.
    bool start_effect(Busy kind, int target, int type, int ms, bool wait, VmWait& out);
    // Time left of the effects on target (-1: all) of type (-1: all); finish_now forgets them.
    bool wait_effects(Busy kind, int target, int type, bool finish_now, VmWait& out);
    bool show_message(int char_id, int face_row, const std::string& name, const std::string& text, VmWait& wait);
    bool append_message(const std::string& text, VmWait& wait);
    bool message_wait(const MessageText& message, VmWait& wait) const;
    void log(const std::string& s) const { if (trace) trace(s); }

    ProgramLoader loader_;
    SceneState& scene_;
    std::vector<Frame> calls_;
    std::vector<int> expr_stack_;
    std::vector<Arg> args_;
    int r_[4] = {};
    // Each file is compiled with its own variable table (Effect.bin's parameter slots would
    // otherwise clobber the story's variables); cross-file state uses system variables.
    std::unordered_map<const ScriptProgram*, std::unordered_map<int, int>> vars_by_program_;
    // A script running beside the story with variables of its own: `update` every frame until it is deleted, then `finish`.
    struct ScriptObject {
        const ScriptProgram* program = nullptr;
        int update = -1, finish = -1;
        int serial = 0;
        std::unordered_map<const ScriptProgram*, std::unordered_map<int, int>> vars;
    };
    std::map<int, ScriptObject> script_objects_;
    bool battle_waits_ = false;
    int script_object_serial_ = 0;
    std::unordered_map<int, int> no_program_vars_;
    std::unordered_map<int, int>* vars_ = &no_program_vars_;
    // Majikoi S string variables (bit 31 handles), __GLOBAL.bin vars (bit 30, EXE 0x4e4750/0x4e4870),
    // temp string pool (0xA0000000 handles), and user-defined function call stack (EXE 0x4e5710).
    std::unordered_map<const ScriptProgram*, std::unordered_map<int, std::string>> str_vars_by_program_;
    std::unordered_map<int, std::string> no_program_str_vars_;
    std::unordered_map<int, std::string>* str_vars_ = &no_program_str_vars_;
    std::unordered_map<int, int> global_int_vars_;
    std::unordered_map<int, std::string> global_str_vars_;
    std::map<int, std::string> choice_lines_; // BALDR FORCE 0x59-0x5b
    std::vector<std::string> dyn_strings_;
    std::vector<UserFrame> user_calls_;
    std::unordered_set<const ScriptProgram*> initialized_programs_;
    GlobalData global_;
    std::map<int, int> sys_vars_;
    int last_line_ = 0;
    int64_t own_clock_ = 0;
    std::vector<Frame> calls_after_jump() const;
    int callback_depth_ = -1; // run_callback: the call depth whose return ends it
    // (kind, target (layer / slot, 0 for the screen), effect type) → clock time it ends
    std::map<std::tuple<int, int, int>, int64_t> busy_;
    std::map<int, std::pair<std::string, std::shared_ptr<DatTable>>> script_tables_; // SceneState::script_tables, read
    std::map<uint32_t, int> unhandled_;
    // The BGM on the clock: when the current one started (0x180 / 0x17e), and the position 0x192
    // waits for (exe BGM object +0xd8, relative waits add to it).
    int64_t bgm_started_ = 0;
    int bgm_wait_position_ = 0;
    int current_bgm_row_ = -1, current_bgm2_row_ = -1; // active looping BGM rows for same-track no-op check
    // Where busy_ keeps the sounds without a channel (the engine's se-auto0..7).
    static constexpr int FirstAutoSe = 1000, AutoSeChannels = 8;
    int play_se(int channel, const std::string& name, bool loop); // keeps when the channel ends
    std::map<std::pair<const ScriptProgram*, int>, int> jump_cache_;

    const ScriptProgram* program_ = nullptr;
    int pc_ = 0;
    bool ended_ = true;
    enum class ParfaitChoice { None = 0, Normal = 1, MapEvent = 3 };
    ParfaitChoice parfait_choice_ = ParfaitChoice::None;
    int parfait_pending_menu_ = -1;
};

// Engine time arguments: low 16 bits in 1/100 s, 1 = a single frame.
int time_ms(int value);

// The Majikoi builtin a Majikoi S engine's number stands for, where script_vm_zero_extreme.cpp has no case of its own; else 0.
uint32_t zero_extreme_to_majikoi(uint32_t id);

} // namespace nexas
