#pragma once

#include "scene.h"
#include "script_program.h"

#include <functional>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace nexas {

// Click: message shown. Time: ms delay. Choice: pick from SceneState::choices.
// Button: click one of SceneState::buttons (resume with its layer id, or -1).
// SystemMenu: the engine's own screen (ms = builtin id: 3 load, 4 config, 5-8 extras, 10 quit).
enum class WaitKind { Click, Time, Choice, Ended, Button, SystemMenu };

struct VmWait {
    WaitKind kind = WaitKind::Ended;
    int ms = 0;
};

// Shared by all saves: global flags (0x160/0x161), lines already read, CG unlocks.
struct GlobalData {
    std::map<int, int> flags;
    std::unordered_set<std::string> read_lines;
    std::set<int> seen_visuals;
};

struct FrameSnapshot {
    std::string program;
    int pc = 0;
};

// Everything needed to resume the interpreter at a wait point.
struct VmSnapshot {
    std::string program;
    int pc = 0;
    std::vector<FrameSnapshot> calls; // bottom to top
    std::vector<int> expr_stack;
    int registers[4] = {};
    std::map<std::string, std::map<int, int>> vars;
    std::map<int, int> sys_vars;
    int last_line = 0;
};

// Interpreter for NeXAS script bytecode, following the step function of まじこい.exe (0x51FA10).
// run() executes until the script has to wait for the player (click, timer, choice) or ends;
// resume() continues after that, optionally with a result in R0 (the chosen choice value).
class ScriptVm {
public:
    using ProgramLoader = std::function<const ScriptProgram*(const std::string&)>;

    ScriptVm(ProgramLoader loader, SceneState& scene);

    bool start(const std::string& file, int function);
    void reset_state(); // forget variables and system variables for a fresh start
    void resume() {}
    void resume(int result) { r_[0] = result; }
    VmWait run();

    const ScriptProgram* program() const { return program_; }
    size_t call_depth() const { return calls_.size(); } // 0 = in the function started last (not a call)
    bool is_ended() const { return ended_; }
    GlobalData& global() { return global_; }

    VmSnapshot capture() const;
    bool restore(const VmSnapshot& snapshot);

    std::function<void(const std::string&)> trace;

    // Builtin id → calls the VM had no case for (they did nothing and returned 0). For the tools.
    const std::map<uint32_t, int>& unhandled() const { return unhandled_; }

private:
    struct Frame {
        const ScriptProgram* program;
        int pc;
    };
    struct Arg {
        int value;
        bool is_string;
    };

    void enter(const ScriptProgram* program);
    void call_function(const ScriptProgram* program, int function, const std::vector<Arg>& args, size_t first_arg);
    bool return_from_function();
    VmWait end();
    int get_var(int index) const;
    void jump_local(const ScriptProgram& prog, int pc, uint32_t label);
    void jump_search(const ScriptProgram& prog, int from, uint32_t label_op, uint32_t label);
    bool call_builtin(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait);
    bool wait_for(int slot, int ms, bool no_wait, VmWait& wait);
    bool show_message(int face_row, const std::string& name, const std::string& text, VmWait& wait);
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
    std::unordered_map<int, int> no_program_vars_;
    std::unordered_map<int, int>* vars_ = &no_program_vars_;
    GlobalData global_;
    std::map<int, int> sys_vars_;
    int last_line_ = 0;
    std::map<uint32_t, int> unhandled_;
    std::map<std::pair<const ScriptProgram*, int>, int> jump_cache_;
    // Stand animations the script did not wait for, so a later 0x13c can wait for them.
    std::map<int, int> stand_busy_ms_;

    const ScriptProgram* program_ = nullptr;
    int pc_ = 0;
    bool ended_ = true;
};

// Engine time arguments: low 16 bits in 1/100 s, 1 = a single frame.
int time_ms(int value);

} // namespace nexas
