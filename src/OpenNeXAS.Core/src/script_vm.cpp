#include "script_vm.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace nexas {

static constexpr int StepsPerSlice = 500000;

// The exe's frame count of a time argument: (value & 0xffff) × 3 / 5, truncated, except that the
// whole value 1 gives one frame (0x448940 and the other handlers: with easing bits set, 1 unit
// gives 0 frames).
static int frames_of(int value) { return value == 1 ? 1 : (value & 0xffff) * 3 / 5; }

int time_ms(int value) { return frames_of(value) * 1000 / 60; }

// The exe turns the time into frames (units × 3 / 5, 1 for 1) and multiplies them by
// (32 - speed) / 16: [0x632abc] in the transition classes (0x4539b0, 0x494730-0x498900), [0x632ac0]
// in the stand builtins 0x120-0x13a (0x44b1e0-0x44d970) but not 0x130, 0x131 or 0x13b.
static int scaled_ms(int value, int speed) {
    return frames_of(value) * (32 - std::clamp(speed, 0, 32)) / 16 * 1000 / 60; // frames, then × (32 - speed) / 16
}
int ScriptVm::screen_ms(int value) const { return scaled_ms(value, screen_effect_speed); }
int ScriptVm::stand_ms(int value) const { return scaled_ms(value, stand_effect_speed); }

// 0x454c70 = 1: マジこい！'s stands change at once (no fade, slide or glide) when there is no
// background object ([0x64110c], set by 0x436110) or it has not run its update yet (+0x660,
// 0x423bb0), after a closing transition has ended (0x57ee49, set by the fades' destructors), or
// while the screen darken (0x0f1, CMain +0x14c = 1) is at 0 or the white (0x0f2, = 2) at 100.
// The player looks at the darken / white targets, not their counters.
bool ScriptVm::stands_still() const {
    return scene_.background_row < 0 || !scene_.background_drawn || scene_.screen_covered ||
           scene_.screen.darken <= 0 || scene_.screen.white >= 1;
}

// The easing of a sprite fade (0x478544): the time's high half exactly 0x10000 accelerates,
// 0x20000 decelerates.
static int fade_easing(int time) {
    uint32_t high = static_cast<uint32_t>(time) & 0xffff0000u;
    return high == 0x10000 ? 1 : high == 0x20000 ? 2 : 0;
}

// 0x064 / 0x13a's mode → the sprite's blit flag (table at 0x448947; other modes read past it).
static int fade_blit(int mode) {
    static const int table[] = {0, 0x10, 0x20, 0x80, 0x100, 0x200, 0x100000};
    return mode >= 0 && mode < 7 ? table[mode] : 0x80;
}

static std::string hex(uint32_t v) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%x", v);
    return buf;
}

ScriptVm::ScriptVm(ProgramLoader loader, SceneState& scene) : loader_(std::move(loader)), scene_(scene) {}

bool ScriptVm::start(const std::string& file, int function) {
    const ScriptProgram* program = loader_(file);
    if (!program) return false;
    auto it = program->functions.find(function);
    if (it == program->functions.end()) return false;

    calls_.clear();
    expr_stack_.clear();
    args_.clear();
    enter(program);
    pc_ = it->second + 1;
    ended_ = false;
    return true;
}

void ScriptVm::reset_state() {
    vars_by_program_.clear();
    no_program_vars_.clear();
    vars_ = &no_program_vars_;
    sys_vars_.clear();
    std::fill(std::begin(r_), std::end(r_), 0);
    calls_.clear();
    expr_stack_.clear();
    args_.clear();
    busy_.clear();
    ended_ = true;
    parfait_choice_ = ParfaitChoice::None;
    parfait_pending_menu_ = -1;
}

void ScriptVm::resume(int result) {
    r_[0] = result;
    if (generation == Generation::Aozora) {
        sys_vars_[result_sys_var] = result;
    } else if (generation == Generation::Parfait) {
        ParfaitChoice mode = parfait_choice_;
        parfait_choice_ = ParfaitChoice::None;
        if (mode == ParfaitChoice::Title) {
            scene_.images.erase(900);
            scene_.images.erase(901);
            if (result == 0) {
                // New Game (Parfait.exe 0x42841b): reset playthrough state and jump to プロローグ.bin #0.
                scene_.reset();
                sys_vars_.clear();
                busy_.clear();
                start("プロローグ.bin", 0);
            } else if (result == 10 || result == 11 || result == 12) {
                // Parfait Re-order bonus scenarios (reorder1.bin / reorder2.bin / reorder3.bin).
                static const char* const kReorderBins[] = {"reorder1.bin", "reorder2.bin", "reorder3.bin"};
                scene_.reset();
                sys_vars_.clear();
                busy_.clear();
                start(kReorderBins[result - 10], 0);
            } else if (result == 1) {
                parfait_pending_menu_ = 3; // Load
            } else if (result == 2) {
                parfait_pending_menu_ = 4; // Config
            } else if (result == 3) {
                parfait_pending_menu_ = 5; // CG / Extras
            } else if (result == 4) {
                parfait_pending_menu_ = 10; // Quit
            }
        } else if (mode == ParfaitChoice::MapEvent) {
            // Normal day event select (Parfait.exe 0x423615): store selected event id and mark done/status.
            sys_vars_[-1] = result;
            sys_vars_[-1000 - result] = 1;
            if (global_.lists[0x168][result] != 2) global_.lists[0x168][result] = 2;
        } else {
            sys_vars_[result_sys_var] = result;
        }
    }
}

VmSnapshot ScriptVm::capture() const {
    VmSnapshot s;
    s.program = program_ ? program_->name : "";
    s.pc = pc_;
    for (const auto& f : calls_) s.calls.push_back({f.program->name, f.pc});
    s.expr_stack = expr_stack_;
    std::copy(std::begin(r_), std::end(r_), s.registers);
    for (const auto& [program, vars] : vars_by_program_)
        s.vars[program->name] = std::map<int, int>(vars.begin(), vars.end());
    s.sys_vars = sys_vars_;
    s.last_line = last_line_;
    return s;
}

bool ScriptVm::restore(const VmSnapshot& s) {
    const ScriptProgram* program = loader_(s.program);
    if (!program) return false;

    std::vector<Frame> frames;
    for (const auto& f : s.calls) {
        const ScriptProgram* p = loader_(f.program);
        if (!p) return false;
        frames.push_back({p, f.pc});
    }

    vars_by_program_.clear();
    for (const auto& [name, vars] : s.vars)
        if (const ScriptProgram* p = loader_(name))
            vars_by_program_[p] = std::unordered_map<int, int>(vars.begin(), vars.end());

    sys_vars_ = s.sys_vars;
    calls_ = std::move(frames);
    expr_stack_ = s.expr_stack;
    args_.clear();
    std::copy(std::begin(s.registers), std::end(s.registers), r_);
    last_line_ = s.last_line;
    enter(program);
    pc_ = s.pc;
    ended_ = false;
    return true;
}

void ScriptVm::enter(const ScriptProgram* program) {
    program_ = program;
    vars_ = &vars_by_program_[program];
}

void ScriptVm::call_function(const ScriptProgram* program, int function, const std::vector<Arg>& args, size_t first_arg) {
    auto it = program->functions.find(function);
    if (it == program->functions.end()) {
        log(program->name + ": no function " + std::to_string(function));
        return;
    }
    calls_.push_back({program_, pc_});
    enter(program);
    if (generation == Generation::Aozora) {
        for (size_t i = 0; i < 8 && first_arg + i < args.size(); ++i)
            sys_vars_[call_arg_sys_vars[i]] = args[first_arg + i].value;
    } else {
        auto params = program->function_params.find(function);
        auto defs = program->function_defaults.find(function);
        if (params != program->function_params.end()) {
            for (size_t i = 0; i < params->second.size(); ++i) {
                int val = first_arg + i < args.size() ? args[first_arg + i].value : 99999;
                if (val == 99999 && defs != program->function_defaults.end() && i < defs->second.size())
                    val = defs->second[i];
                (*vars_)[params->second[i]] = val;
            }
        }
    }
    pc_ = it->second + 1;
}

// Runs a function of the current file to its end at once, its arguments in its parameters, as
// 0x454ba0 does for 0x0ab's function: it steps the VM until the function returns (0x51fa10 until
// 0), waits included, then the script goes on where it was.
void ScriptVm::run_callback(int function, const std::vector<int>& values) {
    if (ended_ || !program_ || callback_depth_ >= 0) return;
    const ScriptProgram* program = program_;
    int pc = pc_;
    int registers[4];
    std::copy(std::begin(r_), std::end(r_), registers);
    auto expr = expr_stack_;
    auto args = args_;
    int64_t clock = own_clock_;
    size_t depth = calls_.size();
    std::vector<Arg> in;
    for (int v : values) in.push_back({v, false});
    call_function(program_, function, in, 0);
    if (calls_.size() == depth) return; // no such function
    callback_depth_ = static_cast<int>(depth) + 1;
    for (int slices = 0; slices < 64 && !ended_ && calls_.size() > depth; ++slices) run();
    callback_depth_ = -1;
    if (ended_) return;
    calls_.resize(std::min(calls_.size(), depth));
    enter(program);
    pc_ = pc;
    std::copy(std::begin(registers), std::end(registers), r_);
    expr_stack_ = std::move(expr);
    args_ = std::move(args);
    own_clock_ = clock;
}

VmWait ScriptVm::end() {
    ended_ = true;
    return {WaitKind::Ended, 0};
}

int ScriptVm::get_var(int index) const {
    auto it = vars_->find(index);
    return it == vars_->end() ? 0 : it->second;
}

VmWait ScriptVm::run() {
    if (parfait_pending_menu_ >= 0) {
        int m = parfait_pending_menu_;
        parfait_pending_menu_ = -1;
        // Re-enter title loop after returning from system menu.
        if (program_ && program_->name == "System.bin") {
            auto it = program_->functions.find(1);
            if (it != program_->functions.end()) pc_ = it->second + 1;
        }
        return {WaitKind::SystemMenu, m};
    }
    if (ended_ || !program_) return {WaitKind::Ended, 0};

    for (int steps = 0; steps < StepsPerSlice; ++steps) {
        const ScriptProgram& prog = *program_;
        if (pc_ < 0 || pc_ >= static_cast<int>(prog.ops.size())) {
            if (!return_from_function()) return end();
            continue;
        }

        uint32_t op = prog.ops[pc_];
        int v = static_cast<int>(prog.operands[pc_]);
        int pc = pc_++;
        auto& vars = *vars_;

        switch (op) {
        case op::LoadImm: r_[0] = v; break;
        case op::Jump: jump_local(prog, pc, static_cast<uint32_t>(v)); break;
        case op::JumpIfZero: if (r_[0] == 0) jump_local(prog, pc, static_cast<uint32_t>(v)); break;
        case op::Push: expr_stack_.push_back(r_[v & 3]); break;
        case op::PushArg: args_.push_back({r_[0], v == 1}); break;
        case op::Pop:
            if (!expr_stack_.empty()) {
                r_[v & 3] = expr_stack_.back();
                expr_stack_.pop_back();
            }
            break;
        case op::Call: {
            VmWait wait;
            if (on_builtin) {
                size_t argc = std::min<size_t>(static_cast<uint32_t>(v) >> 16, args_.size());
                std::vector<int> a;
                for (size_t k = args_.size() - argc; k < args_.size(); ++k) a.push_back(args_[k].value);
                on_builtin(static_cast<uint32_t>(v) & 0xffff, a);
            }
            if (call_builtin(prog, static_cast<uint32_t>(v) & 0xffff, static_cast<int>(static_cast<uint32_t>(v) >> 16), wait)) {
                if (wait.kind == WaitKind::Time) own_clock_ += wait.ms;
                return wait;
            }
            break;
        }
        case op::LoadVar: r_[v & 3] = get_var(r_[v & 3]); break;
        case op::Add: r_[0] = r_[1] + r_[0]; break;
        case op::Sub: r_[0] = r_[1] - r_[0]; break;
        case op::Mul: r_[0] = r_[1] * r_[0]; break;
        case op::Div: r_[0] = r_[0] == 0 ? 0 : r_[1] / r_[0]; break;
        case op::Mod: r_[0] = r_[0] == 0 ? 0 : r_[1] % r_[0]; break;
        case op::StoreVar: vars[v] = r_[0]; break;
        case op::LogicOr: r_[0] = (r_[0] != 0 || r_[1] != 0) ? 1 : 0; break;
        case op::LogicAnd: r_[0] = (r_[0] != 0 && r_[1] != 0) ? 1 : 0; break;
        case op::BitOr: r_[0] = r_[1] | r_[0]; break;
        case op::BitAnd: r_[0] = r_[1] & r_[0]; break;
        case op::BitXor: r_[0] = r_[1] ^ r_[0]; break;
        case op::BitNot: r_[0] = ~r_[0]; break;
        case op::CmpLe: r_[0] = r_[0] <= r_[1] ? 1 : 0; break;
        case op::CmpGe: r_[0] = r_[0] >= r_[1] ? 1 : 0; break;
        case op::CmpLt: r_[0] = r_[0] < r_[1] ? 1 : 0; break;
        case op::CmpGt: r_[0] = r_[0] > r_[1] ? 1 : 0; break;
        case op::CmpEq: r_[0] = r_[0] == r_[1] ? 1 : 0; break;
        case op::CmpNe: r_[0] = r_[0] != r_[1] ? 1 : 0; break;
        case op::Return:
            if (!return_from_function()) return end();
            if (callback_depth_ >= 0 && static_cast<int>(calls_.size()) < callback_depth_) return {WaitKind::Time, 0};
            break;
        case op::JumpGlobal: jump_search(prog, 0, op::GlobalLabel, static_cast<uint32_t>(v)); break;
        case op::JumpFwdIfZero: if (r_[0] == 0) jump_search(prog, pc + 1, op::FwdLabel, static_cast<uint32_t>(v)); break;
        case op::IncVar: vars[v] = get_var(v) + 1; break;
        case op::DecVar: vars[v] = get_var(v) - 1; break;
        case op::Jump36: jump_search(prog, 0, op::Label36, static_cast<uint32_t>(v)); break;
        case op::JumpFwd38IfZero: if (r_[0] == 0) jump_search(prog, pc + 1, op::Label38, static_cast<uint32_t>(v)); break;
        case op::Jump41: jump_search(prog, 0, op::Label41, static_cast<uint32_t>(v)); break;
        case op::LogicNot: r_[0] = r_[0] == 0 ? 1 : 0; break;
        // Shift counts are masked like the x86 shift instructions the exe uses.
        case op::Shr: r_[0] = r_[1] >> (r_[0] & 31); break;
        case op::Shl: r_[0] = static_cast<int>(static_cast<uint32_t>(r_[1]) << (r_[0] & 31)); break;
        case op::AddVar: vars[v] = get_var(v) + r_[0]; break;
        case op::SubVar: vars[v] = get_var(v) - r_[0]; break;
        case op::MulVar: vars[v] = get_var(v) * r_[0]; break;
        case op::DivVar: vars[v] = r_[0] == 0 ? 0 : get_var(v) / r_[0]; break;
        case op::ModVar: vars[v] = r_[0] == 0 ? 0 : get_var(v) % r_[0]; break;
        case op::OrVar: vars[v] = get_var(v) | r_[0]; break;
        case op::AndVar: vars[v] = get_var(v) & r_[0]; break;
        case op::XorVar: vars[v] = get_var(v) ^ r_[0]; break;
        case op::ShrVar: vars[v] = get_var(v) >> (r_[0] & 31); break;
        case op::ShlVar: vars[v] = static_cast<int>(static_cast<uint32_t>(get_var(v)) << (r_[0] & 31)); break;
        case op::JumpFwd57: jump_search(prog, pc + 1, op::Label57, static_cast<uint32_t>(v)); break;
        case op::JumpFwd38: jump_search(prog, pc + 1, op::Label38, static_cast<uint32_t>(v)); break;
        case op::Line: last_line_ = v; break;
        // 3, 27, 29, 30, 32, 36, 38, 40, 41, 44, 57: labels and line markers
        default: break;
        }
    }
    // A long busy loop (usually polling UI state we don't emulate): yield a frame.
    own_clock_ += 16;
    return {WaitKind::Time, 16};
}

// op 1/2: find op 3 with the label, first backward until the start of its block
// (label & 0xffff0000), then forward. Execution resumes after the label.
void ScriptVm::jump_local(const ScriptProgram& prog, int pc, uint32_t label) {
    auto key = std::make_pair(&prog, pc);
    auto cached = jump_cache_.find(key);
    int target;
    if (cached != jump_cache_.end()) {
        target = cached->second;
    } else {
        target = -1;
        uint32_t block_start = label & 0xffff0000u;
        int n = static_cast<int>(prog.ops.size());
        for (int i = pc - 1; i >= 0; --i) {
            if (prog.ops[i] != op::Label) continue;
            if (prog.operands[i] == label) { target = i; break; }
            if (prog.operands[i] == block_start) break;
        }
        if (target < 0)
            for (int i = pc + 1; i < n; ++i)
                if (prog.ops[i] == op::Label && prog.operands[i] == label) { target = i; break; }
        if (target < 0) {
            // The compiler sometimes skips a label id (System.bin 0x60013); the next label
            // of the same block is where that else-branch would have landed.
            for (int i = pc + 1; i < n; ++i)
                if (prog.ops[i] == op::Label && (prog.operands[i] & 0xffff0000u) == block_start &&
                    prog.operands[i] >= label) { target = i; break; }
        }
        jump_cache_[key] = target;
    }
    if (target >= 0) pc_ = target + 1;
    else log("label " + hex(label) + " not found from " + std::to_string(pc));
}

void ScriptVm::jump_search(const ScriptProgram& prog, int from, uint32_t label_op, uint32_t label) {
    int pc = pc_ - 1;
    auto key = std::make_pair(&prog, pc);
    auto cached = jump_cache_.find(key);
    int target;
    if (cached != jump_cache_.end()) {
        target = cached->second;
    } else {
        target = -1;
        for (int i = from; i < static_cast<int>(prog.ops.size()); ++i)
            if (prog.ops[i] == label_op && prog.operands[i] == label) { target = i; break; }
        jump_cache_[key] = target;
    }
    if (target >= 0) pc_ = target + 1;
    else log("op" + std::to_string(label_op) + " label " + hex(label) + " not found from " + std::to_string(pc));
}

// op 28 / falling off the code. False when the script is over.
bool ScriptVm::return_from_function() {
    if (!calls_.empty()) {
        Frame frame = calls_.back();
        calls_.pop_back();
        enter(frame.program);
        pc_ = frame.pc;
        r_[0] = 0;
        return true;
    }

    // Top level: continue with the next scene function in the file
    // (functions only reached through 0x16c are subroutines, not scenes).
    const ScriptProgram& prog = *program_;
    int here = pc_ - 1;
    for (int start : prog.function_starts) {
        if (start <= here) continue;
        if (prog.local_call_targets.count(static_cast<int>(prog.operands[start]))) continue;
        log("top-level return, continuing at function " + std::to_string(prog.operands[start]));
        pc_ = start + 1;
        return true;
    }
    return false;
}

// A stand removed or shown anew: the exe frees or makes its sprite, so rotations and 3D turns
// of that slot (-1: all slots) do not carry over.
void ScriptVm::forget_stand_motion(int slot) {
    if (slot < 0) {
        scene_.stand_rotations.clear();
        scene_.stand_turns.clear();
    } else {
        scene_.stand_rotations.erase(slot);
        scene_.stand_turns.erase(slot);
    }
}

bool ScriptVm::start_effect(Busy kind, int target, int type, int ms, bool wait, VmWait& out) {
    auto key = std::make_tuple(static_cast<int>(kind), target, type);
    if (ms <= 0) {
        busy_.erase(key);
        return false;
    }
    busy_[key] = now() + ms;
    if (!wait) return false;
    out = {WaitKind::Time, ms};
    return true;
}

bool ScriptVm::wait_effects(Busy kind, int target, int type, bool finish_now, VmWait& out) {
    int64_t until = 0;
    for (auto it = busy_.begin(); it != busy_.end();) {
        const auto& [k, t, ty] = it->first;
        if (k == static_cast<int>(kind) && (target < 0 || t == target) && (type < 0 || ty == type)) {
            until = std::max(until, it->second);
            it = busy_.erase(it);
        } else {
            ++it;
        }
    }
    int64_t left = until - now();
    if (finish_now || left <= 0) return false;
    out = {WaitKind::Time, static_cast<int>(left)};
    return true;
}

// An SE starts on a channel (-1: the engine's next free one): it is busy for the sound's length,
// or until stopped when it loops. WaitSe (0x17c) waits on these.
int ScriptVm::play_se(int channel, const std::string& name, bool loop) {
    static int auto_channel = 0;
    int target = channel >= 0 ? channel : 1000 + (auto_channel++ % 8);
    int ms = loop ? 1 << 30 : (se_length ? se_length(name) : -1);
    VmWait ignore;
    wait_effects(Busy::Se, target, -1, true, ignore);
    if (ms > 0) start_effect(Busy::Se, target, 0, ms, false, ignore);
    return target;
}

// Returns true when the script has to wait (wait is filled in).
// A sprite builtin's time in frames (0x44cc30 / 0x447de0): 1 stays 1, else (v & 0xffff) x 3 / 5.
static int sprite_frames(int v) { return v == 1 ? 1 : (v & 0xffff) * 3 / 5; }

// A layer action with the `queued` argument goes on the sprite's queue (0x478940: at once when the
// queue is empty and its counters are done); without it the queue is applied at once first
// (0x475c50). The layer record keeps the new value either way.
static void queue_layer_action(SceneState& scene, int layer, bool queued, QueuedSpriteAction::Kind kind, int ms,
                               int mx, int my, double a, double b) {
    QueuedSpriteAction q;
    q.is_stand = false;
    q.target = layer;
    q.kind = kind;
    q.now = !queued;
    q.ms = ms, q.move_x = mx, q.move_y = my, q.a = a, q.b = b;
    scene.queued_actions.push_back(q);
}

bool ScriptVm::call_builtin(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    if (generation == Generation::Aozora) return call_builtin_aozora(prog, id, argc, wait);
    if (generation == Generation::Parfait) return call_builtin_parfait(prog, id, argc, wait);
    argc = std::min(argc, static_cast<int>(args_.size()));
    std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);

    const int n = static_cast<int>(args.size());
    auto I = [&](int i) { return i < n ? args[i].value : 0; };
    auto S = [&](int i) -> const std::string& {
        static const std::string empty;
        return i < n && args[i].is_string ? prog.str(args[i].value) : empty;
    };
    // Effect flags followed by its three values (see ImageEffect).
    auto effect_args = [&](int i) {
        ImageEffect e;
        if (i < n) e = ImageEffect{I(i), i + 1 < n ? I(i + 1) : 100, i + 2 < n ? I(i + 2) : 100, i + 3 < n ? I(i + 3) : 100};
        return e;
    };

    r_[0] = 0;
    switch (id) {
    case builtin::Wait:
        if (I(0) > 0) { wait = {WaitKind::Time, time_ms(I(0))}; return true; }
        break;

    case builtin::ShowImage: {
        ImageLayer layer;
        layer.file = S(1);
        layer.x = I(2);
        layer.y = I(3);
        layer.flags = I(4);
        layer.put_x = layer.show_x = layer.x;
        layer.put_y = layer.show_y = layer.y;
        layer.effect = effect_args(5);
        // A new sprite only for an empty slot (0x445a50 / 0x445c20 build one only then).
        if (auto old = scene_.images.find(I(0)); old != scene_.images.end()) layer.sprite_serial = old->second.sprite_serial;
        else layer.sprite_serial = ++scene_.next_sprite_serial;
        scene_.images[I(0)] = layer;
        break;
    }
    case builtin::ShowSpm: {
        ImageLayer layer;
        layer.file = S(1);
        layer.x = I(3);
        layer.y = I(4);
        layer.frame = I(2);
        layer.flags = I(5);
        layer.put_x = layer.show_x = layer.x;
        layer.put_y = layer.show_y = layer.y;
        // A new sprite only for an empty slot (0x445a50 / 0x445c20 build one only then).
        if (auto old = scene_.images.find(I(0)); old != scene_.images.end()) layer.sprite_serial = old->second.sprite_serial;
        else layer.sprite_serial = ++scene_.next_sprite_serial;
        scene_.images[I(0)] = layer;
        break;
    }
    // A second opacity swinging between two values (sprite 0x478600); the script does not wait.
    // With `queued` (I(4)) set, pushes onto the sprite's FIFO queue (0x479320).
    case builtin::PulseLayer:
    case builtin::PulseStand: {
        bool is_stand = id == builtin::PulseStand;
        Pulse* p = nullptr;
        if (!is_stand) {
            if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) p = &it->second.pulse;
        } else if (auto it = scene_.stands.find(I(0)); it != scene_.stands.end()) {
            p = &it->second.pulse;
        }
        if (p) {
            int serial = p->serial + 1;
            // Exe 0x478635 + 0x473cf4: time == 0 marks the pulse counter done, so draw skips multiplying by pulse (factor 1).
            Pulse next = I(1) > 0 ? Pulse{I(2) / 100.0, I(3) / 100.0, time_ms(I(1)), serial}
                                  : Pulse{1.0, 1.0, 0, serial};
            if (I(4) != 0) {
                QueuedSpriteAction q;
                q.is_stand = is_stand;
                q.target = I(0);
                q.kind = QueuedSpriteAction::Kind::Pulse;
                q.pulse = next;
                scene_.queued_actions.push_back(q);
            } else {
                *p = next;
                scene_.queued_actions.push_back({is_stand, I(0), QueuedSpriteAction::Kind::Clear});
            }
        }
        break;
    }
    // 0x066-0x06b (never called by マジこい！; see ImageLayer). Arguments as the dispatcher passes
    // them (0x43e3f0-0x43e4ee).
    case 0x066:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end())
            for (int k = 0; k < 4; ++k) it->second.args066[k] = I(2 + k);
        break;
    case 0x067:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end())
            for (int k = 0; k < 4; ++k) it->second.args067[k] = I(1 + k);
        break;
    case 0x068:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            it->second.bgm_dx = I(1), it->second.bgm_dy = I(2), it->second.bgm_from = I(3), it->second.bgm_to = I(4);
        }
        break;
    case 0x069:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) it->second.hold_counters = I(1) != 0;
        break;
    case 0x06a:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end())
            it->second.flip_bits = (I(1) != 0 ? 0x10000000 : 0) | (I(2) != 0 ? 0x20000000 : 0);
        break;
    case 0x06b:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            it->second.tile_x = I(1) != 0;
            it->second.tile_y = I(2) != 0;
        }
        break;
    case builtin::SetLayerFlags:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            if (it->second.order_flags < 0) it->second.order_flags = it->second.flags;
            it->second.flags = I(1);
        }
        break;
    // The record's x / y (+0x98 / +0x9c: set by 0x044 / 0x045 and MoveLayer's target); 0 for no layer.
    case builtin::GetLayerX:
    case builtin::GetLayerY:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end())
            r_[0] = id == builtin::GetLayerX ? it->second.put_x : it->second.put_y;
        break;
    // 0x090 / 0x091: CScriptObjectGroup records (exe 0x449b50 / 0x449c90).
    case builtin::CreateObjectGroup: {
        int group = I(0);
        auto& members = scene_.object_groups[group];
        for (int k = 1; k < n; ++k)
            if (I(k) >= 0) members.push_back(I(k));
        break;
    }
    case builtin::DeleteObjectGroup: {
        int group = I(0);
        if (group < 0) {
            for (const auto& [g, ids] : scene_.object_groups)
                for (int lid : ids) scene_.images.erase(lid);
            scene_.object_groups.clear();
        } else if (auto it = scene_.object_groups.find(group); it != scene_.object_groups.end()) {
            for (int lid : it->second) scene_.images.erase(lid);
            scene_.object_groups.erase(it);
        }
        break;
    }
    case builtin::SetSpmFrame: {
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) it->second.frame = I(1);
        break;
    }
    // Layer animations (layer, time, …, wait): the exe waits (0x200000 + type) when the last
    // argument is set; 0x06e/0x073/0x074/0x07e wait for them later.
    case builtin::FadeLayer: {
        auto it = scene_.images.find(I(0));
        int ms = time_ms(I(1));
        if (it != scene_.images.end()) {
            double op = I(3) * 256 / 100 / 256.0; // 0x448940 / 0x44d970: (v × 256) / 100, not clamped
            int easing = fade_easing(I(1)), blit = fade_blit(I(2));
            if (I(4) != 0) {
                QueuedSpriteAction q;
                q.is_stand = false;
                q.target = I(0);
                q.kind = QueuedSpriteAction::Kind::Fade;
                q.opacity = op;
                q.ms = ms;
                q.easing = easing;
                q.blit = blit;
                scene_.queued_actions.push_back(q);
            } else {
                it->second.opacity = op;
                it->second.fade_ms = ms;
                it->second.fade_easing = easing;
                it->second.blit = blit;
                QueuedSpriteAction q;
                q.target = I(0);
                q.kind = QueuedSpriteAction::Kind::Fade;
                q.now = true;
                q.opacity = op, q.ms = ms, q.easing = easing, q.blit = blit;
                scene_.queued_actions.push_back(q);
            }
        }
        if (start_effect(Busy::Layer, I(0), 0x10, ms, I(5) != 0, wait)) return true;
        break;
    }
    case builtin::MoveLayer: { // (layer, time, x, y, queued, wait): 0x447000
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            it->second.x = I(2);
            it->second.y = I(3);
            it->second.put_x = I(2); // the record's x / y (0x44701a), read by 0x086 / 0x087
            it->second.put_y = I(3);
            it->second.move_ms = time_ms(I(1));
            queue_layer_action(scene_, I(0), I(4) != 0, QueuedSpriteAction::Kind::Move, time_ms(I(1)), I(2), I(3), 0, 0);
        }
        if (start_effect(Busy::Layer, I(0), 1, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    }
    case builtin::RotateLayer:
    case builtin::SpinLayer: {
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            // 0x055 sets the rotation in degrees and resets the spin (0x4772b0); 0x056's angle is
            // in 1/100 degree, (a << 16) / 36000 of a turn, the spin counter's new value added to
            // the rotation (0x4477f0 -> 0x4773a0).
            if (id == builtin::SpinLayer) {
                double spin = I(2) / 100.0;
                it->second.angle += spin - it->second.spin;
                it->second.spin = spin;
            } else {
                it->second.angle = I(2);
                it->second.spin = 0;
            }
            it->second.rotate_ms = time_ms(I(1));
            if (id == builtin::RotateLayer) // (layer, time, angle, queued, wait): 0x4476e0
                queue_layer_action(scene_, I(0), I(3) != 0, QueuedSpriteAction::Kind::Rotate, time_ms(I(1)), 0, 0,
                                   it->second.angle, 0);
        }
        if (start_effect(Busy::Layer, I(0), 6, time_ms(I(1)), I(4) != 0, wait)) return true;
        break;
    }
    case builtin::TurnLayer: {
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            it->second.yaw = I(2);
            it->second.pitch = I(3);
            it->second.turn_ms = time_ms(I(1));
            // (layer, time, yaw, pitch, queued, wait): 0x447a20
            queue_layer_action(scene_, I(0), I(4) != 0, QueuedSpriteAction::Kind::Turn, time_ms(I(1)), 0, 0, I(2), I(3));
        }
        if (start_effect(Busy::Layer, I(0), 8, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    }
    case builtin::ShakeLayer: {
        int ms = I(1) == 0 ? 0 : time_ms(I(1)); // time 0 shakes until stopped
        // (layer, time, flags, amplitude, period, queued, wait): 0x447de0 -> 0x477b90.
        StandShake sh{I(0), ms, I(2), I(3), std::max(16, time_ms(I(4)))};
        sh.exe_model = true;
        sh.frames = sprite_frames(I(1)), sh.flags = I(2), sh.amp = I(3), sh.period_frames = std::max(1, sprite_frames(I(4)));
        sh.queued = I(5) != 0;
        scene_.layer_shakes.push_back(sh);
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            it->second.shake_endless = I(1) == 0 && I(3) != 0;
            it->second.shake_flags = I(2), it->second.shake_amp = I(3), it->second.shake_period = I(4);
        }
        if (start_effect(Busy::Layer, I(0), 0xa, ms, I(6) != 0, wait)) return true;
        break;
    }
    // Not drawn yet: only its time, so the script waits as long as the exe's.
    case builtin::LayerWave:
        // exe 0x447f70 → sprite 0x477c50 (layer, time, amplitude, frequency, speed, queued, wait)
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            SpriteWave& w = it->second.wave;
            w.a_amp = I(2); w.a_freq = I(3); w.a_speed = I(4);
            w.a_ms = time_ms(I(1)); w.a_easing = fade_easing(I(1)); ++w.a_serial;
        }
        if (start_effect(Busy::Layer, I(0), 0xb, time_ms(I(1)), I(6) != 0, wait)) return true;
        break;
    case builtin::WaitLayer:
    case builtin::WaitLayerScale:
    case builtin::WaitLayerRotate:
    case builtin::WaitLayerFade: {
        int type = id == builtin::WaitLayerScale ? 5 : id == builtin::WaitLayerRotate ? 6 : id == builtin::WaitLayerFade ? 0x10 : -1;
        if (wait_effects(Busy::Layer, I(0), type, I(1) != 0, wait)) return true;
        break;
    }

    // Screen transitions (time, …, noWait), 0x80 type 0 (exe 0x4444c0, 0x444510, …): the
    // script waits when the last argument is 0. Some close the screen to black (0x6311b8 = 1),
    // the others open it with the new picture. Drawn as a crossfade, or a rule wipe for those
    // that take a Rule%02d.fil number.
    case builtin::Transition0ba:
    case builtin::Transition0bb:
    case builtin::Transition0bc:
    case builtin::Transition0bd:
    case builtin::Transition0c0:
    case builtin::Transition0c3:
    case builtin::Transition0c4:
    case builtin::Transition0cf:
    case builtin::Transition0d0:
    case builtin::WipeIn:
    case builtin::WipeOut:
    case builtin::Transition0dc:
    case builtin::TransitionE0: case builtin::TransitionE1: case builtin::TransitionE2:
    case builtin::TransitionE3: case builtin::TransitionE4: case builtin::TransitionE5:
    case builtin::Transition0e7:
    case builtin::Transition0e8:
    case builtin::Transition0eb:
    case builtin::Transition0ec:
    case builtin::Transition0ed:
    case builtin::Transition0ee: {
        // Closing ones set 0x6311b8 and the colour 0x632160: white for 0x0bd, 0x0c4, 0x0e5, 0x0ee,
        // black for the others (each handler, 0x4444c0-0x445470).
        bool white = id == builtin::Transition0bd || id == builtin::Transition0c4 || id == builtin::TransitionE5 ||
                     id == builtin::Transition0ee;
        bool closes = white || id == builtin::Transition0bb || id == builtin::WipeOut || id == builtin::Transition0d0 ||
                      id == builtin::TransitionE1 || id == builtin::TransitionE3 || id == builtin::Transition0e8 ||
                      id == builtin::Transition0ec;
        // Opening ones clear the flags only when there is a background (0x4444c0 ...).
        if (closes || scene_.background_row >= 0) scene_.curtain_closed = scene_.screen_covered = closes;
        if (closes) scene_.curtain_color = white ? 0xffffff : 0;
        int ms = I(0) > 0 ? screen_ms(I(0)) : 0;
        scene_.transition_ms = std::max(ms, 1);
        bool ruled = id >= builtin::TransitionE2 && id <= builtin::TransitionE5;
        scene_.transition_rule = ruled ? I(1) : 0;  // the raw argument; Game derives file and flags
        scene_.transition_closes = closes;
        scene_.transition_easing = (I(0) >> 16) & 3;
        scene_.transition_dir = 0;
        scene_.transition_arg2 = 0;
        scene_.transition_zoom_x = scene_.transition_zoom_y = 256;
        scene_.transition_cx = scene_.transition_cy = 0;
        // The class each builtin creates (tools/re/classes.py) and the mode its handler passes
        // (0x431ce0 / 0x431d90 / 0x431e40 / 0x431ef0, 0x432d00 / 0x432da0 / 0x432e30 / 0x432ed0).
        scene_.transition_mode = 0;
        switch (id) {
        case builtin::Transition0ba: case builtin::Transition0bb: case builtin::Transition0bc:
        case builtin::Transition0bd: case builtin::Transition0c3: case builtin::Transition0c4:
            // CFade. 0x0c3 / 0x0c4 also take a zoom (sx%, sy%, cx, cy); マジこい！ passes 100%
            // (no zoom) in all but two calls, and the zoomed draw is not read yet.
            scene_.transition_kind = SceneState::TransitionFade;
            scene_.transition_mode = id == builtin::Transition0ba ? 0 : id == builtin::Transition0bb ? 2
                                   : id == builtin::Transition0bc || id == builtin::Transition0c3 ? 1 : 3;
            if (id == builtin::Transition0c3 || id == builtin::Transition0c4) {
                scene_.transition_zoom_x = (I(1) << 8) / 100;
                scene_.transition_zoom_y = (I(2) << 8) / 100;
                scene_.transition_cx = I(3);
                scene_.transition_cy = I(4);
            }
            break;
        case builtin::Transition0c0:                                      // CCrossFade (time, noWait)
            scene_.transition_kind = SceneState::TransitionCross;
            break;
        case builtin::TransitionE2: case builtin::TransitionE3:           // CRuleFade (time, rule, noWait)
        case builtin::TransitionE4: case builtin::TransitionE5:
            scene_.transition_kind = SceneState::TransitionRule;
            scene_.transition_mode = id == builtin::TransitionE2 ? 0 : id == builtin::TransitionE3 ? 2
                                   : id == builtin::TransitionE4 ? 1 : 3;
            break;
        case builtin::WipeIn: case builtin::WipeOut:                      // CScrollFade (time, direction, noWait)
            scene_.transition_kind = SceneState::TransitionScroll;
            scene_.transition_mode = id == builtin::WipeIn ? 0 : 2;
            scene_.transition_dir = I(1);
            break;
        case builtin::TransitionE0: case builtin::TransitionE1:           // CCurtainFade (time, noWait)
            scene_.transition_kind = SceneState::TransitionCurtain;
            scene_.transition_mode = id == builtin::TransitionE0 ? 0 : 2;
            break;
        case builtin::Transition0eb: case builtin::Transition0ec:          // CWaveFade (time, amplitude, frequency, noWait)
        case builtin::Transition0ed: case builtin::Transition0ee:
            scene_.transition_kind = SceneState::TransitionWave;
            scene_.transition_mode = id == builtin::Transition0eb ? 0 : id == builtin::Transition0ec ? 2
                                   : id == builtin::Transition0ed ? 1 : 3;
            scene_.transition_dir = std::clamp(I(1), 0, 9);   // ctor 0x498830: both clamped to 0..9
            scene_.transition_arg2 = std::clamp(I(2), 0, 9);
            break;
        case builtin::Transition0dc:                                      // CScrollCrossFade (time, newDir, oldDir, noWait)
            scene_.transition_kind = SceneState::TransitionScrollCross;
            scene_.transition_dir = I(1);
            scene_.transition_arg2 = I(2);
            break;
        case builtin::Transition0cf: case builtin::Transition0d0:          // CMosaicFade (time, noWait)
            scene_.transition_kind = SceneState::TransitionMosaic;
            scene_.transition_mode = id == builtin::Transition0cf ? 0 : 2; // 0x4321c0 / 0x432260
            break;
        case builtin::Transition0e7: case builtin::Transition0e8:          // CTurnFade (time, direction 0-3, noWait)
            scene_.transition_kind = SceneState::TransitionTurn;
            scene_.transition_mode = id == builtin::Transition0e7 ? 0 : 1; // 0x433000 / 0x4330a0
            scene_.transition_dir = I(1);
            break;
        default:
            scene_.transition_kind = SceneState::TransitionPlain;
            break;
        }
        if (start_effect(Busy::Screen, 0, 0, ms, n > 0 && I(n - 1) == 0, wait)) return true;
        break;
    }
    case builtin::WaitTransition:
        if (wait_effects(Busy::Screen, 0, 0, false, wait)) return true;
        break;

    // Screen effects (time, …, wait), 0x80 + type: the script waits when the last argument is set.
    case builtin::ScreenShake: {
        // (time, flags, amplitude, period, wait): 0x43f59d -> 0x443f70 -> 0x433810. Times in
        // frames: 1 stays 1, else (v & 0xffff) x 3 / 5; time 0 shakes until the next call.
        auto frames = [](int v) { return v == 1 ? 1 : (v & 0xffff) * 3 / 5; };
        int flags = I(1);
        if ((flags & 0x3000) == 0) flags |= 0x3000; // 0x43381f
        int dur = frames(I(0)), period = std::max(1, frames(I(3)));
        ScreenShake sh;
        sh.exe_model = true;
        sh.flags = flags, sh.frames = dur, sh.amp = I(2), sh.period_frames = period;
        sh.ms = dur * 1000 / 60;
        scene_.screen_shake = sh;
        scene_.shake_flags = flags, scene_.shake_amp = dur < 1 ? I(2) : 0, scene_.shake_period = period;
        if (start_effect(Busy::Screen, 0, 2, sh.ms, I(4) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenShake0f8: {
        // (time, amplitude px, frequency, speed, wait): 0x43f60d -> 0x444080 -> 0x433cd0, the
        // second row wave of the screen (amplitude +0x3f0 and speed +0x40c counters, frequency
        // +0x428 at once; easing in the time's 0x10000 / 0x20000 bits). Not a shake.
        ScreenView& v = scene_.screen;
        v.vwave_amp = I(1);
        v.vwave_freq = I(2);
        v.vwave_speed = I(3);
        v.vwave_ms = time_ms(I(0));
        v.vwave_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 5, v.vwave_ms, I(4) != 0, wait)) return true;
        break;
    }
    // The background sprite (made again by every 0x0ae, so a new background is not zoomed):
    // zoom around (cx, cy) (-999999 = the middle).
    case builtin::BackgroundZoom: {
        ScreenView& v = scene_.screen;
        v.bg_zoom_x = I(1) / 100.0;
        v.bg_zoom_y = I(2) / 100.0;
        v.bg_cx = I(3); // -999999: half the background sprite's size, taken by Game (0x450340)
        v.bg_cy = I(4);
        v.bg_zoom_ms = time_ms(I(0));
        if (start_effect(Busy::Zoom, 0, 1, v.bg_zoom_ms, I(5) != 0, wait)) return true;
        break;
    }
    case builtin::ClearBackground:
        scene_.background_row = -1;
        scene_.background_drawn = false;
        scene_.curtain_closed = false; // 0x450310 (the screen itself stays covered)
        break;
    // The whole picture: zoom around (cx, cy), 3D turn, offset.
    case builtin::ScreenZoom0ff: {
        ScreenView& v = scene_.screen;
        v.zoom_x = I(1) / 100.0;
        v.zoom_y = I(2) / 100.0;
        v.cx = I(3) == -999999 ? 400 : I(3);
        v.cy = I(4) == -999999 ? 300 : I(4);
        v.zoom_ms = time_ms(I(0));
        v.zoom_easing = fade_easing(I(0));
        if (start_effect(Busy::Screen, 0, 0xc, v.zoom_ms, I(5) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenTurn:
        scene_.screen.yaw = I(1);
        scene_.screen.pitch = I(2);
        scene_.screen.turn_ms = time_ms(I(0));
        if (start_effect(Busy::Screen, 0, 0xe, time_ms(I(0)), I(3) != 0, wait)) return true;
        break;
    case builtin::ScreenScroll:
        scene_.screen.dx = I(1);
        scene_.screen.dy = I(2);
        scene_.screen.scroll_ms = time_ms(I(0));
        scene_.screen.scroll_easing = fade_easing(I(0));
        if (start_effect(Busy::Screen, 0, 0x10, time_ms(I(0)), I(3) != 0, wait)) return true;
        break;
    case builtin::SpeedLine: {
        // 0x107 (time, rate, angle °, speed, length, thickness, alpha %, R, G, B, wait): args 2 and 6
        // go in ecx / eax (0x43f93f / 0x43f943); 0x444350 → 0x4357c0 → 0x486a60. Game::start_speed.
        scene_.screen.speed_line_args = {I(0), I(1), I(2), I(3), I(4), I(5), I(6), I(7), I(8), I(9)};
        ++scene_.screen.speed_line_serial;
        if (start_effect(Busy::Screen, 0, 0x12, time_ms(I(0)), I(10) != 0, wait)) return true;
        break;
    }
    case builtin::RadialLine: {
        // 0x108 (time, rate, cx, cy, radius, width, height, alpha %, life, R, G, B, wait): arg 7 goes
        // in eax (0x43f989); 0x4443f0 → 0x435900 → 0x4853a0. Game::start_radial.
        scene_.screen.radial_line_args = {I(0), I(1), I(2), I(3), I(4), I(5), I(6), I(7), I(8), I(9), I(10), I(11)};
        ++scene_.screen.radial_line_serial;
        if (start_effect(Busy::Screen, 0, 0x13, time_ms(I(0)), I(12) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenRoll: {
        // 0x109 (exe 0x444480): screen roll angle
        int ms = time_ms(I(0));
        scene_.screen.roll = I(1);
        scene_.screen.roll_ms = ms;
        if (start_effect(Busy::Screen, 0, 0x14, ms, n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenDarken: {
        // 0x0f1 (exe 0x443240): screen effect type 1 (blit 0x10 darken to value %)
        if (scene_.background_row >= 0) scene_.curtain_closed = scene_.screen_covered = false;
        scene_.screen.darken = I(1) * 256 / 100 / 256.0; // × 256 / 100, not clamped
        scene_.screen.darken_ms = time_ms(I(0));
        scene_.screen.darken_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 1, scene_.screen.darken_ms, n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenWhite: {
        // exe 0x443560: screen effect type 2 at value % (counter +0x150, × 256 / 100); a picture
        // under the curtain (background row 0x632280 ≥ 0) opens it (0x6311b8 = 0).
        if (scene_.background_row >= 0) scene_.curtain_closed = scene_.screen_covered = false;
        scene_.screen.white = I(1) * 256 / 100 / 256.0; // × 256 / 100, not clamped
        scene_.screen.white_ms = time_ms(I(0));
        scene_.screen.white_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0; // bits (0x4435fe)
        if (start_effect(Busy::Screen, 0, 1, time_ms(I(0)), n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenMultiply: {
        // 0x0f3 (exe 0x443890): screen effect type 9 (RGB multiply, 0..255)
        if (scene_.background_row >= 0) scene_.curtain_closed = scene_.screen_covered = false;
        scene_.screen.mul_r = std::clamp(I(1), 0, 255);
        scene_.screen.mul_g = std::clamp(I(2), 0, 255);
        scene_.screen.mul_b = std::clamp(I(3), 0, 255);
        scene_.screen.mul_ms = time_ms(I(0));
        scene_.screen.mul_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 1, scene_.screen.mul_ms, n > 4 && I(4) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenAdd: {
        // 0x0f4 (exe 0x443c00): screen effect type 10 (RGB additive tint, 0..255)
        if (scene_.background_row >= 0) scene_.curtain_closed = scene_.screen_covered = false;
        scene_.screen.add_r = std::clamp(I(1), 0, 255);
        scene_.screen.add_g = std::clamp(I(2), 0, 255);
        scene_.screen.add_b = std::clamp(I(3), 0, 255);
        scene_.screen.add_ms = time_ms(I(0));
        scene_.screen.add_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 1, scene_.screen.add_ms, n > 4 && I(4) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenWave: {
        // exe 0x444000 → 0x4338d0 (time, amplitude px, frequency, speed, wait): the amplitude and
        // speed counters go to their values (easing: the time's 0x10000 / 0x20000 bits), the
        // frequency is set at once.
        ScreenView& v = scene_.screen;
        v.wave_amp = I(1);
        v.wave_freq = I(2);
        v.wave_speed = I(3);
        v.wave_ms = time_ms(I(0));
        v.wave_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 3, v.wave_ms, n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenBlur: {
        // exe 0x444100 → 0x4344d0 (time, pattern, strength %, distance px, copies, wait): the
        // pattern is set at once, the other three are counters (easing: the time's bits).
        ScreenView& v = scene_.screen;
        v.blur_pattern = I(1);
        v.blur_strength = I(2);
        v.blur_distance = I(3);
        v.blur_copies = I(4);
        v.blur_ms = time_ms(I(0));
        v.blur_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 9, v.blur_ms, n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenEffect102: {
        // exe 0x4442d0 → 0x4351b0 (time, a, wait): persistent feedback buffer when alpha < 256;
        // alpha = a <= 0 ? 256 : 256 / (a + 1), zoom = 0, speed = 0, angle = 0.
        ScreenView& v = scene_.screen;
        int a = I(1);
        v.trail_alpha = a <= 0 ? 256 : 256 / (a + 1);
        v.trail_zoom = 0;
        v.trail_speed = 0;
        v.trail_angle = 0;
        v.trail_ms = time_ms(I(0));
        v.trail_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 0xf, v.trail_ms, n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::WaitScreenWhite:
    case builtin::WaitScreenWave:
    case builtin::WaitScreenZoom0ff:
    case builtin::WaitScreenScroll: {
        int type = id == builtin::WaitScreenWhite ? 1 : id == builtin::WaitScreenWave ? 3 : id == builtin::WaitScreenZoom0ff ? 0xc : 0x10;
        if (wait_effects(Busy::Screen, 0, type, false, wait)) return true;
        break;
    }
    case builtin::BackgroundDarken: {
        // exe 0x450510: the background sprite's blit becomes 0x10 at full value if it was not,
        // then its value fades to value % (sprite 0x478530: easing when the time's high half is
        // exactly 0x10000 / 0x20000).
        ScreenView& v = scene_.screen;
        v.bg_blit = 0x10; // Game starts it at full value when it changes
        v.bg_value = std::max(0, I(1)) / 100.0;
        v.bg_value_ms = time_ms(I(0));
        v.bg_value_easing = fade_easing(I(0));
        if (start_effect(Busy::Zoom, 0, 3, v.bg_value_ms, n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::WaitBackgroundZoom:
    case builtin::WaitBackgroundDarken:
        if (wait_effects(Busy::Zoom, 0, id == builtin::WaitBackgroundZoom ? 1 : 3, false, wait)) return true;
        break;

    case builtin::ScaleLayer2: { // (layer, time, sx0%, sy0%, sx%, sy%, queued)
        // 0x447580 -> 0x4770b0: both scale counters in mode 4, from sx0 / sy0 to sx / sy and
        // back every `time` frames, for ever; time 0 finishes them. マジこい！ stops one with
        // (…, 100, 100, 100, 100).
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            ImageLayer& l = it->second;
            int ms = I(1) > 0 ? time_ms(I(1)) : 0;
            int serial = l.scale_pulse_x.serial + 1;
            l.scale_pulse_x = Pulse{I(2) / 100.0, I(4) / 100.0, ms, serial};
            l.scale_pulse_y = Pulse{I(3) / 100.0, I(5) / 100.0, ms, serial};
            // The plain scale (+0x25c / +0x278) is not touched: the draw multiplies it by the
            // pulse while that runs (0x473790).
        }
        break;
    }
    case builtin::LayerCenter: { // (layer, cx, cy), -999999 = the middle (exe 0x4499f0)
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            it->second.center_x = I(1);
            it->second.center_y = I(2);
        }
        break;
    }
    case builtin::RotateLayerFrom: { // (layer, time, from°, to°, ?)
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            it->second.angle = I(3);
            it->second.rotate_from = I(2);
            it->second.rotate_ms = time_ms(I(1));
            ++it->second.rotate_serial;
        }
        break;
    }
    case builtin::ScaleLayer: {
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            // A plain scale ends a 0x054 breathing (its counters back in mode 0).
            if (it->second.scale_pulse_x.period_ms > 0) {
                int serial = it->second.scale_pulse_x.serial + 1;
                it->second.scale_pulse_x = Pulse{1, 1, 0, serial};
                it->second.scale_pulse_y = Pulse{1, 1, 0, serial};
            }
            it->second.scale_x = I(2) / 100.0;
            it->second.scale_y = I(3) / 100.0;
            it->second.scale_ms = time_ms(I(1));
            // (layer, time, sx, sy, queued, wait): 0x447460
            queue_layer_action(scene_, I(0), I(4) != 0, QueuedSpriteAction::Kind::Scale, time_ms(I(1)), 0, 0, I(2) / 100.0,
                               I(3) / 100.0);
        }
        if (start_effect(Busy::Layer, I(0), 5, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    }
    case builtin::WaitLayerMove:
        // 0x448f00: (layer, queued). Not queued: the script waits for the layer's move (sub-state
        // 0x200000, type 1); queued: a wait marker (0x1f) goes on the sprite's queue instead.
        // Nothing is removed. マジこい！ calls it 127 times, always (layer, 0).
        if (I(1) == 0 && wait_effects(Busy::Layer, I(0), 1, false, wait)) return true;
        break;
    case builtin::RemoveImage: {
        // 0x446d80: the record is cleared at once; with arg 1 the sprite goes through 0x479420,
        // which deletes it only after its running and queued actions (queue action 0x37).
        auto remove_after_queue = [&](int layer) {
            if (I(1) == 0) return;
            QueuedSpriteAction q;
            q.target = layer;
            q.kind = QueuedSpriteAction::Kind::Remove;
            scene_.queued_actions.push_back(q);
        };
        if (I(0) < 0) {
            log("remove all layers (0x" + hex(id) + ")");
            for (const auto& [layer, _] : scene_.images) remove_after_queue(layer);
            scene_.images.clear();
            scene_.buttons.clear();
        } else {
            if (scene_.images.count(I(0))) remove_after_queue(I(0));
            scene_.images.erase(I(0));
            scene_.buttons.erase(I(0));
        }
        break;
    }

    case builtin::AddChoice: {
        // The text goes to slot I(0) of 16 (0x44ae00: 0x6308b8 + 64 × slot), replacing what the
        // slot held; the choice shows the filled slots in slot order (0x463d02) and the slot is
        // the value R0 gets (0x4641d9).
        Choice c{I(0), utf32_to_utf8(MessageText::parse(S(1)).text)};
        auto it = std::find_if(scene_.choices.begin(), scene_.choices.end(), [&](const Choice& o) { return o.value >= c.value; });
        if (it != scene_.choices.end() && it->value == c.value) *it = std::move(c);
        else scene_.choices.insert(it, std::move(c));
        break;
    }
    case builtin::RunChoice:
        // (a, b, time, c): with a time the choice runs out and returns -2, the choices kept for
        // the script's next round (timed choices loop on it with a timer animation).
        if (!scene_.choices.empty()) {
            scene_.choice_cancel = (I(0) & 0xff) != 0;
            scene_.choice_default = I(1);
            wait = {WaitKind::Choice, I(2) > 0 ? time_ms(I(2)) : 0};
            return true;
        }
        break;

    case builtin::Background:
        scene_.background_row = I(0);
        scene_.background_drawn = false; // a new CVisual (0x436110)
        scene_.curtain_closed = false;   // 0x4500d0 (the screen itself stays covered)
        // a new background resets bg zoom/tint AND screen scroll/zoom/turn/roll (0x4500d0 -> 0x431810)
        scene_.screen.bg_zoom_x = scene_.screen.bg_zoom_y = 1;
        scene_.screen.bg_zoom_ms = 0;
        scene_.screen.bg_blit = 0; // and drawn as it is (0x4500e1)
        scene_.screen.bg_value = 1;
        scene_.screen.bg_value_ms = 0;
        scene_.screen.dx = scene_.screen.dy = 0;
        scene_.screen.scroll_ms = scene_.screen.scroll_easing = 0;
        scene_.screen.zoom_x = scene_.screen.zoom_y = 1;
        scene_.screen.cx = 400;
        scene_.screen.cy = 300;
        scene_.screen.zoom_ms = scene_.screen.zoom_easing = 0;
        scene_.screen.yaw = scene_.screen.pitch = 0;
        scene_.screen.turn_ms = 0;
        scene_.screen.roll = 0;
        scene_.screen.roll_ms = 0;
        scene_.background_effect = effect_args(1);
        global_.seen_visuals.insert(I(0));
        log("bg " + std::to_string(I(0)));
        break;
    case builtin::ShowStand:
    case builtin::ShowStandEx: {
        bool ex = id == builtin::ShowStandEx;
        int slot = I(0);
        bool still = stands_still();
        int ms = still ? 0 : stand_ms(ex ? I(6) : I(3));
        bool no_wait = (ex ? I(7) : I(4)) != 0;
        // A stand entering an empty slot starts at the given offset (0x120: none).
        // A stand entering an empty slot takes the offset and depth (0x121's fifth argument, 0x120
        // 100) into the slot's record (0x44b25c); a filled slot keeps them.
        int depth = 100;
        if (auto it = scene_.stands.find(slot); it != scene_.stands.end()) {
            depth = it->second.depth;
        } else {
            scene_.stand_offsets[slot] = StandOffset{ex ? I(2) : 0, ex ? I(3) : 0, 0, 0};
            forget_stand_motion(slot); // a new sprite: not rotated or turned
            if (ex) depth = I(4);
        }
        ImageEffect effect = effect_args(ex ? 8 : 5);
        bool has_effect = I(ex ? 8 : 5) != 0;
        // A stand without an effect takes the background's when it carries 0x40000 (0x422779).
        if (effect.flags == 0 && (scene_.background_effect.flags & ImageEffect::InheritFlag) != 0)
            effect = scene_.background_effect;
        bool entering = !scene_.stands.count(slot);
        if (entering) {
            scene_.stands[slot] = StandState{I(1), slot, ms, 1.0, effect};
            scene_.stands[slot].depth = depth;
            // The slide mode (0x120 arg 2, 0x121 arg 5; dispatcher 0x43d620): a sprite made in an
            // empty slot starts moved by it and glides in over the fade (CStand 0x4216a0).
            scene_.stands[slot].slide_mode = still ? 0 : ex ? I(5) : I(2);
            scene_.stands[slot].spawn_slot = slot;
        } else {
            // 0x44b1e0 on a filled slot writes only the row, and the effect when one is given;
            // opacity, blit, wave, afterimage and pulse stay. The sprite crossfades to the new
            // row over the show time (0x422440), at once when stands are still.
            StandState& st = scene_.stands[slot];
            st.row = I(1);
            st.fade_ms = ms;
            st.leaving = false;
            if (has_effect) st.effect = effect;
        }
        if (start_effect(Busy::Stand, slot, 0, ms, !no_wait, wait)) return true;
        break;
    }
    case builtin::HideStand: {
        // (slot | -1, slide, time, noWait) (0x44b610): the sprite fades out while sliding away
        // by the entry table (0x4220b0); at once when stands are still.
        int ms = stands_still() ? 0 : stand_ms(I(2));
        if (I(0) < 0) scene_.stands.clear();
        else scene_.stands.erase(I(0));
        forget_stand_motion(I(0));
        scene_.stand_hide_ms = ms;
        if (ms > 0 && I(1) >= 1 && I(1) <= 8) scene_.stand_hide_slides[I(0)] = I(1);
        if (start_effect(Busy::Stand, I(0), 0, ms, I(3) == 0, wait)) return true;
        break;
    }
    // (slot | -1, finishNow): wait for that stand's motions (0x13c: any of them).
    case builtin::WaitStand:
    case builtin::WaitStandRotate:
    case builtin::WaitStandTurn:
    case builtin::WaitStandShake: {
        int type = id == builtin::WaitStandRotate ? 4 : id == builtin::WaitStandTurn ? 6 : id == builtin::WaitStandShake ? 8 : -1;
        if (wait_effects(Busy::Stand, I(0), type, I(1) != 0, wait)) return true;
        break;
    }
    case builtin::OffsetStand: {
        int timing = I(1);
        int ms = stand_ms(timing);
        // (slot, time, x, y, queued, wait): dispatcher 0x43fe44 -> 0x44bfe0 -> 0x422f50. The slot
        // record keeps the offset either way; queued puts the move on the stand's queue
        // (0x478940), else the queue is applied at once and the move starts (0x475c50, 0x476340).
        bool queued = I(4) != 0;
        scene_.stand_offsets[I(0)] = StandOffset{I(2), I(3), ms, (timing >> 16) & 0xffff, queued};
        if (ms == 0 && !queued) scene_.stand_offset_snaps.emplace_back(I(0), I(2), I(3));
        QueuedSpriteAction q;
        q.is_stand = true;
        q.target = I(0);
        q.kind = queued ? QueuedSpriteAction::Kind::Move : QueuedSpriteAction::Kind::Clear;
        q.ms = ms, q.easing = (timing >> 16) & 0xffff, q.move_x = I(2), q.move_y = I(3);
        scene_.queued_actions.push_back(q);
        if (start_effect(Busy::Stand, I(0), 1, ms, I(5) != 0, wait)) return true;
        break;
    }
    case builtin::RotateStand:
        scene_.stand_rotations[I(0)] = {static_cast<double>(I(2)), stand_ms(I(1))};
        if (start_effect(Busy::Stand, I(0), 4, stand_ms(I(1)), n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    // A swinging 3D turn: two mode-4 counters from A to B and back every `time`; the script does
    // not wait. Time 0 sets the turn to the middle of A and B at once (0x4779c7).
    case builtin::SwingStand: {
        Turn3d t;
        if (I(1) == 0) {
            t.yaw = (I(2) + I(4)) / 2.0;
            t.pitch = (I(3) + I(5)) / 2.0;
        } else {
            t.swing = true;
            t.yaw = I(2);
            t.pitch = I(3);
            t.yaw_b = I(4);
            t.pitch_b = I(5);
            t.ms = time_ms(I(1));
        }
        auto old = scene_.stand_turns.find(I(0));
        t.serial = old == scene_.stand_turns.end() ? 1 : old->second.serial + 1;
        if (I(6) != 0) {
            QueuedSpriteAction q;
            q.is_stand = true;
            q.target = I(0);
            q.kind = QueuedSpriteAction::Kind::Swing;
            q.turn = t;
            scene_.queued_actions.push_back(q);
        } else {
            scene_.stand_turns[I(0)] = t;
            scene_.queued_actions.push_back({true, I(0), QueuedSpriteAction::Kind::Clear});
        }
        break;
    }
    case builtin::LayerValue081:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            it->second.value081_a = I(1);
            it->second.value081_b = I(2);
        }
        break;
    case builtin::TurnStand: // 3D turn, the stand version of 0x058
        scene_.stand_turns[I(0)] = Turn3d{static_cast<double>(I(2)), static_cast<double>(I(3)), stand_ms(I(1))};
        if (start_effect(Busy::Stand, I(0), 6, stand_ms(I(1)), n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    case builtin::ShakeStand:
    {
        // (slot, time, flags, amplitude, period, queued, wait): 0x44cc30 -> 0x477b90. Times in
        // frames, not scaled by the effect speed; queued: behind the sprite's queue (type 0x15).
        StandShake sh{I(0), I(1) == 0 ? 0 : time_ms(I(1)), I(2), I(3), std::max(16, time_ms(I(4)))};
        sh.exe_model = true;
        sh.frames = sprite_frames(I(1)), sh.flags = I(2), sh.amp = I(3), sh.period_frames = std::max(1, sprite_frames(I(4)));
        sh.queued = I(5) != 0;
        scene_.stand_shakes.push_back(sh);
    }
        // time 0 shakes until stopped: nothing to wait for
        if (start_effect(Busy::Stand, I(0), 8, I(1) == 0 ? 0 : time_ms(I(1)), n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    // 0x052 (0x447360) / 0x128 (0x44c0a0): (sprite, time, depth %, queued, wait), never called by
    // マジこい！: the depth counter moves to depth × 256 / 100 (0x4771e0; the queued form is not
    // modelled, it moves at once here too). Waits: layer type 4 (0x200000), stand type 2 (0x200).
    case 0x052:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            it->second.depth = I(2);
            it->second.depth_ms = time_ms(I(1));
            it->second.depth_easing = fade_easing(I(1));
        }
        if (start_effect(Busy::Layer, I(0), 4, time_ms(I(1)), I(4) != 0, wait)) return true;
        break;
    case 0x128:
        if (auto it = scene_.stands.find(I(0)); it != scene_.stands.end()) {
            it->second.depth = I(2);
            it->second.depth_ms = stand_ms(I(1));
            it->second.depth_easing = fade_easing(I(1));
        }
        if (start_effect(Busy::Stand, I(0), 2, stand_ms(I(1)), I(4) != 0, wait)) return true;
        break;
    case builtin::FadeStand: { // the stand version of 0x064
        auto it = scene_.stands.find(I(0));
        int ms = stand_ms(I(1));
        if (it != scene_.stands.end()) {
            double op = I(3) * 256 / 100 / 256.0; // 0x448940 / 0x44d970: (v × 256) / 100, not clamped
            int easing = fade_easing(I(1)), blit = fade_blit(I(2));
            if (I(4) != 0) {
                QueuedSpriteAction q;
                q.is_stand = true;
                q.target = I(0);
                q.kind = QueuedSpriteAction::Kind::Fade;
                q.opacity = op;
                q.ms = ms;
                q.easing = easing;
                q.blit = blit;
                scene_.queued_actions.push_back(q);
            } else {
                it->second.opacity = op;
                it->second.alpha_ms = ms;
                it->second.alpha_easing = easing;
                it->second.blit = blit;
                scene_.queued_actions.push_back({true, I(0), QueuedSpriteAction::Kind::Clear});
            }
        }
        if (start_effect(Busy::Stand, I(0), 0xe, ms, I(5) != 0, wait)) return true;
        break;
    }
    // Not drawn yet: only their time.
    case builtin::StandWave:
        // exe 0x44d060 → sprite 0x477dd0 (slot, time, amplitude, frequency, speed, queued, wait)
        if (auto it = scene_.stands.find(I(0)); it != scene_.stands.end()) {
            SpriteWave& w = it->second.wave;
            w.b_amp = I(2); w.b_freq = I(3); w.b_speed = I(4);
            w.b_ms = stand_ms(I(1)); w.b_easing = fade_easing(I(1)); ++w.b_serial;
        }
        if (start_effect(Busy::Stand, I(0), 0xa, stand_ms(I(1)), n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    case builtin::StandEffect139: {
        auto frames = [](int v) { return v == 1 ? 1 : (v & 0xffff) * 3 / 5; }; // 0x44d742
        if (auto it = scene_.stands.find(I(0)); it != scene_.stands.end() && n >= 9) {
            Afterimage& a = it->second.after;
            a.interval = frames(I(2));
            a.order = I(3);
            a.life = frames(I(4));
            a.life_easing = fade_easing(I(4));
            a.blit = fade_blit(I(5));
            a.p = I(6) * 256 / 100;
            a.q = I(7) * 256 / 100;
            a.r = I(8) * 256 / 100;
            a.ms = stand_ms(I(1));
            a.easing = fade_easing(I(1));
            ++a.serial;
        }
        if (start_effect(Busy::Stand, I(0), 0xd, stand_ms(I(1)), n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::MoveStand: {
        // (from, to, time, noWait): 0x44b920 swaps the two slot records (0x6286a8 + slot × 0xe4)
        // and the two sprites (0x44e5d0), each going to its new slot's StandPos.dat place plus its
        // own offset. The moving sprite's queue is applied first (0x475c50); both glide there
        // decelerating (0x422310, 0x20000) over the time × the stand speed and the script waits
        // for the target slot's position (wait code 1) unless noWait; when stands are still
        // (0x454c70 = 1) they are put there at once and nobody waits.
        int from = I(0), to = I(1);
        bool still = stands_still();
        int ms = still ? 0 : stand_ms(I(2));
        if (from != to) {
            if (!still && scene_.stands.count(from)) scene_.queued_actions.push_back({true, from, QueuedSpriteAction::Kind::Clear});
            auto swap_maps = [&](auto& m) {
                auto a = m.find(from), b = m.find(to);
                bool ha = a != m.end(), hb = b != m.end();
                auto va = ha ? a->second : typename std::decay_t<decltype(m)>::mapped_type{};
                auto vb = hb ? b->second : typename std::decay_t<decltype(m)>::mapped_type{};
                if (ha) m.erase(from);
                if (hb) m.erase(to);
                if (ha) m[to] = va;
                if (hb) m[from] = vb;
            };
            swap_maps(scene_.stands);
            swap_maps(scene_.stand_offsets);
            swap_maps(scene_.stand_rotations);
            swap_maps(scene_.stand_turns);
            if (auto it = scene_.stands.find(to); it != scene_.stands.end()) it->second.slot = to, it->second.fade_ms = 0;
            if (auto it = scene_.stands.find(from); it != scene_.stands.end()) it->second.slot = from, it->second.fade_ms = 0;
            for (int s : {from, to}) {
                if (!scene_.stands.count(s)) continue;
                StandOffset& o = scene_.stand_offsets[s];
                o.move_ms = ms;
                o.easing = 2;
                o.queued = false;
                // A StandPos.dat slot with column 2 set (the off-screen ones) takes no record: the
                // sprite glides there and is then deleted (0x44b920, 0x422310 -> 0x479420).
                if (stand_exit_slot && stand_exit_slot(s)) scene_.stands[s].leaving = true;
            }
            scene_.stand_swaps.push_back({from, to});
            if (scene_.stands.count(to) && start_effect(Busy::Stand, to, 1, ms, I(3) == 0, wait)) return true;
        }
        break;
    }
    case builtin::EraseStand: // at once, no fade
        // (slot | -1, afterQueue) (0x44be50): with arg 1 a busy sprite is deleted only after its
        // running and queued actions (queue action 0x37), as 0x04e's.
        if (I(1) != 0)
            for (const auto& [slot, st] : scene_.stands)
                if (I(0) < 0 || slot == I(0)) {
                    QueuedSpriteAction q;
                    q.is_stand = true;
                    q.target = slot;
                    q.kind = QueuedSpriteAction::Kind::Remove;
                    scene_.queued_actions.push_back(q);
                }
        if (I(0) < 0) scene_.stands.clear();
        else scene_.stands.erase(I(0));
        forget_stand_motion(I(0));
        scene_.stand_hide_ms = 0;
        break;

    // 0x157 (plain, ?) opens the message window when none is (0x43ad90 → CMessageWindow 0x468730,
    // which fades in), its argument choosing the plain frame; 0x158 closes it (0x450930: the
    // window's close 0x468aa0, which fades out, and its name and text). The script waits in state
    // 0x400 until the window has opened (+0x90 = 2) and in 0x800 until it is gone (0x43ce05 /
    // 0x43ceb9). Both are skipped while the exe replays a script to rebuild its state ([0x57eedc]).
    case builtin::MessageWindow: {
        if (scene_.window_visible) {
            if (wait_effects(Busy::Window, 0, 0, false, wait)) return true; // still opening
            break;
        }
        scene_.window_visible = true;
        scene_.window_plain = I(0) != 0;
        int frames = std::max(1, 32 - std::clamp(window_effect_speed, 0, 32));
        if (start_effect(Busy::Window, 0, 0, frames * 1000 / 60, true, wait)) return true;
        break;
    }
    case builtin::ClearMessage: {
        scene_.clear_message();
        if (!scene_.window_visible) break;
        scene_.window_visible = false;
        busy_.erase(std::make_tuple(static_cast<int>(Busy::Window), 0, 0));
        int frames = std::max(1, 32 - std::clamp(window_effect_speed, 0, 32));
        if (start_effect(Busy::Window, 0, 1, frames * 1000 / 60, true, wait)) return true;
        break;
    }
    case builtin::Message:
        return show_message(I(0), I(1), S(2), S(3), wait);
    case builtin::AppendMessage:
        return append_message(S(0), wait);

    case builtin::SetSysVar: sys_vars_[I(0)] = I(1); break;
    case builtin::GetSysVar: {
        auto it = sys_vars_.find(I(0));
        r_[0] = it == sys_vars_.end() ? 0 : it->second;
        break;
    }
    // The exe's four global lists (index, value, save) / (index) → value; global like the flags.
    case builtin::SetGlobalList162:
    case builtin::SetGlobalList164:
    case builtin::SetGlobalList166:
    case builtin::SetEventSeen:
        global_.lists[static_cast<int>(id)][I(0)] = I(1);
        break;
    case builtin::GetGlobalList162:
    case builtin::GetGlobalList164:
    case builtin::GetGlobalList166:
    case builtin::GetEventSeen: {
        r_[0] = read_global_list(static_cast<int>(id) - 1, I(0));
        break;
    }
    // UI state the scripts switch around endings and timed choices.
    case builtin::ShowCursor: scene_.cursor_hidden = false; break;
    case builtin::HideCursor: scene_.cursor_hidden = true; break;
    case builtin::EnableMenus: scene_.menus_enabled = true; break;
    case builtin::DisableMenus: scene_.menus_enabled = false; break;
    case builtin::StopAuto: scene_.stop_auto = true; break;
    case builtin::StopSkip: scene_.stop_skip = true; break;
    case builtin::AllTextReadOn: scene_.all_text_read = true; break;
    case builtin::AllTextReadOff: scene_.all_text_read = false; break;
    // A skip key press jumping to a function (exe 0x425d14): function >= 0 jumps when skipping.
    case builtin::SetSkipJump:
        scene_.skip_jump = true;
        scene_.skip_jump_func = I(0);
        break;
    case builtin::ClearSkipJump:
        scene_.skip_jump = false;
        scene_.skip_jump_func = -1;
        break;
    case builtin::NoFastForward: scene_.no_fast_forward = true; break;
    case builtin::AllowFastForward: scene_.no_fast_forward = false; break;
    case builtin::Random: {
        int m = I(0);
        random_seed = random_seed * 0x343fd + 0x269ec3;
        int v = static_cast<int>((random_seed >> 16) & 0x7fff);
        r_[0] = m != 0 ? v % m : 0; // the exe divides anyway (idiv), 0 would fault
        break;
    }
    // Another settings table: the engine reloads the profile from it when it is not the one in use.
    case builtin::LoadSystemTable:
        scene_.system_table = S(0);
        break;
    // The play state back to its defaults (exe 0x438430 on 0x57f148..0x632604): layers, stands,
    // background, message, choices, curtain, skip flags, system variables and the effects under
    // way. Script variables (in the VM object) and the global data stay, and so do the menus and
    // cursor flags (0x57eec9, 0x640920, outside the block).
    case builtin::ResetScene: {
        bool menus = scene_.menus_enabled, cursor = scene_.cursor_hidden;
        auto audio = std::move(scene_.pending_audio);
        auto history = std::move(scene_.history);
        scene_.reset();
        scene_.menus_enabled = menus;
        scene_.cursor_hidden = cursor;
        scene_.pending_audio = std::move(audio);
        scene_.history = std::move(history);
        sys_vars_.clear();
        busy_.clear();
        break;
    }
    case builtin::SaveCaption:
        scene_.save_caption = S(0);
        break;
    // (month, day): the weekday is the days before the month + day + System.dat 63 - 1, mod 7
    // (exe 0x4542e0, month lengths with February 28 or, System.dat 64 set, 29).
    case builtin::SetDate: {
        static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        int month = I(0), before = 0;
        for (int m = 1; m < month && m <= 12; ++m) before += days[m - 1] + (m == 2 && leap_year ? 1 : 0);
        scene_.date_month = month;
        scene_.date_day = I(1);
        scene_.date_weekday = ((before + I(1) + weekday_base - 1) % 7 + 7) % 7;
        break;
    }
    case builtin::ShowDayWindow:
        scene_.day_window_visible = true;
        break;
    case builtin::HideDayWindow:
        scene_.day_window_visible = false;
        break;
    case builtin::JumpEvent: {
        if (!event_entry) break;
        auto [file, function] = event_entry(I(0));
        if (file.empty()) break;
        log("jump event " + std::to_string(I(0)) + ": " + file + " #" + std::to_string(function));
        if (!start(file, function)) { wait = end(); return true; }
        break;
    }
    // 前の選択肢 points: the game layer keeps one at every choice already.
    // An autosave (0x4540f0) unless an extras 回想 / event is playing ([0x57ee4a]): the VM stops
    // for no time so the player saves the state right after this call.
    case builtin::SaveChoicePoint:
        if (!replay) {
            scene_.autosave = true;
            wait = {WaitKind::Time, 0};
            return true;
        }
        break;
    case builtin::SaveChoicePointLater:
        break;
    case builtin::PlayMovie: // (file, volume, ?): the script waits until it ends (exe 0x8000)
        scene_.movie_file = S(0);
        scene_.movie_volume = I(1);
        if (!scene_.movie_file.empty()) { wait = {WaitKind::Movie, 0}; return true; }
        break;
    case builtin::IsReplay:
        r_[0] = replay ? 1 : 0;
        break;
    case builtin::SetFlag: global_.flags[I(0)] = I(2); break;
    case builtin::GetFlag: {
        r_[0] = read_global_flag(I(0));
        break;
    }
    case builtin::GetDate: {
        std::time_t now = std::time(nullptr);
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &now);
#else
        localtime_r(&now, &local);
#endif
        int parts[6] = {local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec};
        for (int i = 0; i < std::min(n, 6); ++i) sys_vars_[I(i)] = parts[i];
        break;
    }

    case builtin::RegisterButton:
        scene_.buttons.insert(I(0));
        break;
    case builtin::LayerExists:
        r_[0] = scene_.images.count(I(0)) ? 1 : 0;
        break;
    case builtin::WaitButton: {
        for (auto it = scene_.buttons.begin(); it != scene_.buttons.end();)
            it = scene_.images.count(*it) ? std::next(it) : scene_.buttons.erase(it);
        scene_.button_function = n > 0 ? I(0) : -1;
        scene_.button_cancel = n > 2 && I(2) != 0 && !scene_.menus_enabled;
        if (!scene_.buttons.empty()) { wait = {WaitKind::Button, 0}; return true; }
        log("0x0ab with no buttons");
        r_[0] = -1;
        break;
    }
    case builtin::OpenLoadMenu:
    case builtin::OpenConfig:
    case builtin::OpenCgMode:
    case builtin::OpenMusicMode:
    case builtin::OpenReplayMode:
    case builtin::OpenEventMode:
    case builtin::Quit:
        scene_.menu_arg = n > 0 ? I(0) : -1;
        wait = {WaitKind::SystemMenu, static_cast<int>(id)};
        return true;

    case builtin::JumpFile: {
        std::string file = S(0);
        log("jump file " + file + " #" + std::to_string(I(1)));
        if (!start(file, I(1))) { wait = end(); return true; }
        break;
    }
    case builtin::CallLocal:
    case builtin::CallLocal2:
        call_function(&prog, I(0), args, 1);
        break;
    case builtin::CallFile:
        if (const ScriptProgram* other = loader_(S(0))) call_function(other, I(1), args, 2);
        break;
    case builtin::ReturnFile: {
        // Back to the file that called this one with 0x16d, leaving the local calls made in
        // this file; nothing when no other file called it (exe: no record at 0x632270).
        size_t k = calls_.size();
        while (k > 0 && calls_[k - 1].program == program_) --k;
        if (k == 0) break;
        calls_.resize(k);
        return_from_function();
        break;
    }

    // A CSE loops when its channel is >= 0 and its "once" argument is 0 (ctor 0x41fdd0); 0x174
    // has channel -1 and never loops (0x44a950). The looping ones are also kept for a load
    // (0x44aa00: 0x62f438 + channel × 0x50).
    case builtin::PlaySe:
        scene_.pending_audio.push_back({AudioKind::Se, -1, true, S(0), I(1), false, 0, I(3) > 0 ? I(3) : 100});
        play_se(-1, S(0), false);
        break;
    case builtin::PlaySeChannel: { // (channel, name, volume, ?, pitch %, once)
        bool loop = I(0) >= 0 && I(5) == 0;
        if (loop) scene_.looping_se[I(0)] = {S(1), I(2)};
        else if (I(0) >= 0) scene_.looping_se.erase(I(0));
        scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), I(2), loop, 0, I(4) > 0 ? I(4) : 100});
        play_se(I(0), S(1), loop);
        break;
    }
    case builtin::PlaySeChannelEx: { // (channel, name, volume, ?, ?, ?, ?, once): 0x44ab40
        bool loop = I(0) >= 0 && I(7) == 0;
        if (loop) scene_.looping_se[I(0)] = {S(1), I(2)};
        else if (I(0) >= 0) scene_.looping_se.erase(I(0));
        scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), I(2), loop, 0});
        play_se(I(0), S(1), loop);
        break;
    }
    case builtin::StopSe: { // (channel, fade, 0): fade in 1/100 s (exe 0x4204d0)
        int fade = I(1) > 0 ? time_ms(I(1)) : 0;
        if (I(0) < 0) scene_.looping_se.clear();
        else scene_.looping_se.erase(I(0));
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 100, false, fade});
        VmWait ignore;
        wait_effects(Busy::Se, I(0), -1, true, ignore);
        start_effect(Busy::Se, I(0) < 0 ? 0 : I(0), 0, fade, false, ignore);
        break;
    }
    case builtin::PlayBgm: // (Bgm.dat row, fade, volume, ...): fade in 1/100 s as 0x182 / 0x184
        // 0x442500 (and 0x442320 for 0x17e): the track is marked heard ([0x64b4a4] = list 0x164).
        if (I(0) >= 0) global_.lists[0x164][I(0)] = 1;
        scene_.pending_audio.push_back({AudioKind::Bgm, I(0), true, "", I(2), true, I(1) > 0 ? time_ms(I(1)) : 0});
        bgm_started_ = now();
        bgm_wait_position_ = 0;
        break;
    case builtin::StopSeNow: { // (channel | -1)
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 100, false, 0});
        VmWait ignore;
        wait_effects(Busy::Se, I(0), -1, true, ignore);
        break;
    }
    // The script waits until the channel (-1: every channel) has stopped (exe 0x44adc0, 0x1000).
    case builtin::WaitSe:
        if (wait_effects(Busy::Se, I(0), -1, false, wait)) return true;
        break;
    case builtin::PlaySystemVoice: {
        if (I(1) < 0) break; // the character chosen in the config (0x6329b8): no script of マジこい！ asks for it
        char name[32];
        snprintf(name, sizeof(name), "SystemVoice%02d%02d", I(1), I(0) + 1);
        scene_.pending_audio.push_back({AudioKind::SystemVoice, 0, true, name, 100, false, 0});
        break;
    }
    // (time, volume): the BGM's volume fades to `volume` (exe 0x41c940, 1/100 s).
    case builtin::FadeBgmVolume:
        scene_.pending_audio.push_back({AudioKind::BgmVolume, -1, true, "", I(1), false, I(0) > 0 ? time_ms(I(0)) : 0});
        break;
    // (position, relative): ≤ 0 waits until the BGM fade-out ends (0x64b73c), else until the BGM
    // has played that long (ms, exe 0x43c040), relative ones from the position waited for last.
    case builtin::WaitBgm: {
        if (I(0) <= 0) {
            bgm_wait_position_ = -1;
            if (wait_effects(Busy::Bgm, 0, 0, false, wait)) return true;
            break;
        }
        bgm_wait_position_ = I(1) != 0 && bgm_wait_position_ > 0 ? bgm_wait_position_ + I(0) : I(0);
        int64_t left = bgm_started_ + bgm_wait_position_ - now();
        if (left > 0) { wait = {WaitKind::Time, static_cast<int>(left)}; return true; }
        break;
    }
    case builtin::StopBgmNow:
        scene_.pending_audio.push_back({AudioKind::Bgm, -1, false, "", 100, false, 0});
        break;
    case builtin::PlayBgmNow:
        if (I(0) >= 0) global_.lists[0x164][I(0)] = 1; // 0x442320
        scene_.pending_audio.push_back({AudioKind::Bgm, I(0), true, "", I(1), false, 0});
        bgm_started_ = now();
        bgm_wait_position_ = 0;
        break;
    // (fade, wait): fade in 1/100 s (exe 0x41c8d0); with wait set the script waits for the end of
    // the fade, as 0x192 (-1) does (exe 0x442700).
    case builtin::StopBgm: {
        int fade = I(0) > 0 ? time_ms(I(0)) : 0;
        scene_.pending_audio.push_back({AudioKind::Bgm, -1, false, "", 100, false, fade});
        if (start_effect(Busy::Bgm, 0, 0, fade, I(1) != 0, wait)) return true;
        break;
    }
    case builtin::SaveColour: scene_.save_char = I(0); break; // 0x43d926: [0x6323d8] = arg 0
    // The second BGM (object 0x640938, [0x6322cc] row / [0x6322d0] volume), never called by
    // マジこい！: 0x17f now (0x442410) and 0x181 with a fade (0x442600) mark the track heard as the
    // first BGM's do; 0x183 (0x4093e0) stops it, waiting (0x4000) with arg 1; 0x185 fades its
    // volume (0x41c940 on 0x640938).
    case 0x17f:
        if (I(0) >= 0) global_.lists[0x164][I(0)] = 1;
        scene_.pending_audio.push_back({AudioKind::Bgm2, I(0), true, "", I(1), true, 0});
        break;
    case 0x181:
        if (I(0) >= 0) global_.lists[0x164][I(0)] = 1;
        scene_.pending_audio.push_back({AudioKind::Bgm2, I(0), true, "", I(2), true, I(1) > 0 ? time_ms(I(1)) : 0});
        break;
    case 0x183: {
        int fade = I(0) > 0 ? time_ms(I(0)) : 0;
        scene_.pending_audio.push_back({AudioKind::Bgm2, 0, false, "", 0, false, fade});
        if (start_effect(Busy::Bgm, 1, 0, fade, I(1) != 0, wait)) return true;
        break;
    }
    case 0x185:
        scene_.pending_audio.push_back({AudioKind::Bgm2Volume, 0, true, "", I(1), false, I(0) > 0 ? time_ms(I(0)) : 0});
        break;
    default:
        ++unhandled_[id];
        break;
    }
    return false;
}

// @k leaves the exe in "run script" mode (2): the text types out while the script goes on.
bool ScriptVm::message_wait(const MessageText& message, VmWait& wait) const {
    if (message.end == MessageEnd::Continue) return false;
    wait = {WaitKind::Click, 0};
    return true;
}

// 0x159: voice ids already carry the route letter (@vB00010001 → B00010001.ogg).
bool ScriptVm::show_message(int char_id, int face_row, const std::string& name, const std::string& text, VmWait& wait) {
    // A message is identified by its file and the statement number (op 29) before it.
    scene_.message_was_read = !global_.read_lines.insert(program_->name + ":" + std::to_string(last_line_)).second ||
                              scene_.all_text_read;

    MessageText message = MessageText::parse(text, &sys_vars_);
    if (!message.voice.empty()) {
        scene_.pending_audio.push_back({AudioKind::Voice, 0, true, message.voice, 100, false, 0});
        scene_.pending_audio.back().voice_char = message.voice_no_char ? -1 : char_id; // @l
    }

    // A message does not open the window: without one the exe draws the text alone (0x43ab88).
    int old_face = scene_.face_row;
    if (generation == Generation::Majikoi) {
        // 0x43a500: face -2 = the row of the first stand on screen that belongs to the speaker.
        if (face_row == -2) {
            face_row = -1;
            for (const auto& [slot, st] : scene_.stands)
                if (stand_row_speaker && stand_row_speaker(st.row) == char_id) {
                    face_row = st.row;
                    break;
                }
        }
        // A face that changes (the face object closes when its row differs, 0x43af80): every
        // stand on screen with the face row's Stand.dat column 0 and another row takes the face
        // row at once (a new CStand at full alpha, 0x4216a0, or 0x422440), its record too.
        // Stands crossfade over 12 frames × (32 - stand speed) / 16 (0x43a7cc -> 0x422440), or
        // are made anew at once when stands are still (0x43a7a2).
        if (face_row >= 0 && face_row != old_face && stand_char_id) {
            int key = stand_char_id(face_row);
            int ms = stands_still() ? 0 : stand_ms(20);
            for (auto& [slot, st] : scene_.stands)
                if (st.row != face_row && stand_char_id(st.row) == key) {
                    st.row = face_row;
                    st.fade_ms = ms;
                }
        }
    }
    scene_.speaker = name;
    scene_.speaker_char = char_id;
    scene_.face_row = face_row;
    scene_.face_file = message.face;
    // Aozora (0x430560) & Parfait (0x427080): @h<SUFFIX> swaps matching speaker's stand & face mid-dialogue.
    if ((generation == Generation::Aozora || generation == Generation::Parfait) &&
        !message.face_suffix.empty() && stand_by_suffix) {
        int ch = (face_row >= 0 && stand_char_id) ? stand_char_id(face_row) : char_id;
        int matched = stand_by_suffix(ch, message.face_suffix);
        if (matched >= 0) {
            scene_.face_row = matched;
            scene_.face_file.clear();
            int mch = stand_char_id ? stand_char_id(matched) : ch;
            if (mch >= 0) {
                for (auto& [slot, st] : scene_.stands) {
                    if (st.row != matched && stand_char_id && stand_char_id(st.row) == mch) {
                        st.row = matched;
                        st.fade_ms = 200;
                    }
                }
            }
        }
    }
    scene_.add_history({name, utf32_to_utf8(message.text), message.voice, message.sizes});
    scene_.message = std::move(message);
    ++scene_.message_serial;
    return message_wait(scene_.message, wait);
}

// 0x15a: appended to the shown message and to its backlog line (strcat at 0x445975).
bool ScriptVm::append_message(const std::string& text, VmWait& wait) {
    scene_.message_was_read = !global_.read_lines.insert(program_->name + ":" + std::to_string(last_line_)).second;

    MessageText message = scene_.message.append(text, &sys_vars_);
    if (!message.voice.empty())
        scene_.pending_audio.push_back({AudioKind::Voice, 0, true, message.voice, 100, false, 0});

    scene_.face_file = message.face;
    if ((generation == Generation::Aozora || generation == Generation::Parfait) &&
        !message.face_suffix.empty() && stand_by_suffix) {
        int ch = (scene_.face_row >= 0 && stand_char_id) ? stand_char_id(scene_.face_row) : scene_.speaker_char;
        int matched = stand_by_suffix(ch, message.face_suffix);
        if (matched >= 0) {
            scene_.face_row = matched;
            scene_.face_file.clear();
            int mch = stand_char_id ? stand_char_id(matched) : ch;
            if (mch >= 0) {
                for (auto& [slot, st] : scene_.stands) {
                    if (st.row != matched && stand_char_id && stand_char_id(st.row) == mch) {
                        st.row = matched;
                        st.fade_ms = 200;
                    }
                }
            }
        }
    }
    std::string all = utf32_to_utf8(message.text);
    if (!scene_.history.empty()) {
        auto& last = scene_.history.back();
        last.text = all;
        last.sizes = message.sizes;
        if (!message.voice.empty()) last.voice = message.voice;
    } else {
        scene_.add_history({scene_.speaker, all, message.voice, message.sizes});
    }
    scene_.message = std::move(message);
    ++scene_.message_serial;
    return message_wait(scene_.message, wait);
}

// Aozora (2006) builtin dispatcher: jump table at 0x421cf4 in Aozora.exe (cases 0x000..0x0cd).
bool ScriptVm::call_builtin_aozora(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    argc = std::min(argc, static_cast<int>(args_.size()));
    std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);

    const int n = static_cast<int>(args.size());
    auto I = [&](int i) { return i < n ? args[i].value : 0; };
    auto S = [&](int i) -> const std::string& {
        static const std::string empty;
        return i < n && args[i].is_string ? prog.str(args[i].value) : empty;
    };
    auto aozora_fade_blit = [](int mode) {
        static const int table[] = {0x10, 0x20, 0x80, 0x100, 0x200};
        return mode >= 0 && mode < 5 ? table[mode] : 0x80;
    };

    r_[0] = 0;
    switch (id) {
    // --- System screens & flow ---
    case 0x000: { // ResetScene / NewGame init (called right before JumpFile('プロローグ01.bin', 0))
        auto audio = std::move(scene_.pending_audio);
        scene_.reset();
        scene_.pending_audio = std::move(audio);
        sys_vars_.clear();
        busy_.clear();
        break;
    }
    case 0x001:
    case 0x002: wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenLoadMenu)}; return true;
    case 0x003: wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenConfig)}; return true;
    case 0x004: wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenEventMode)}; return true;
    case 0x005: wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenCgMode)}; return true;
    case 0x006: wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenMusicMode)}; return true;
    case 0x007: wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenReplayMode)}; return true;
    case 0x008: wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenEventMode)}; return true;
    case 0x009: wait = {WaitKind::SystemMenu, static_cast<int>(builtin::Quit)}; return true;
    case 0x00b: { // Random(range)
        random_seed = random_seed * 214013u + 2531011u;
        int raw = static_cast<int>((random_seed >> 16) & 0x7fff);
        r_[0] = I(0) > 0 ? raw % I(0) : raw;
        break;
    }
    case 0x00c: // PlayMovie(file, vol, canSkip)
        scene_.movie_file = S(0);
        scene_.movie_volume = n > 1 ? I(1) : 100;
        wait = {WaitKind::Movie, 0};
        return true;
    case 0x00d: // Wait(time, canSkip)
        if (I(0) > 0) { wait = {WaitKind::Time, time_ms(I(0))}; return true; }
        break;
    case 0x00f: // ResetScene
        scene_.reset();
        busy_.clear();
        break;
    case 0x010: break; // RefreshDisplay (Aozora.exe 0x420853 case 0x10)
    case 0x011: scene_.menus_enabled = true; break;
    case 0x012: scene_.menus_enabled = false; break;
    case 0x015: // MessageBox(text): a CMessageBox notice ("…のシステムボイスが使用可能になりました")
        scene_.info_box = S(0);
        wait = {WaitKind::Click, 0};
        return true;
    case 0x016: { // SetCurrentEvent(id): marks event_seen[id] = 2 if 0
        int ev = I(0);
        auto& list = global_.lists[0x168];
        if (list[ev] == 0) list[ev] = 2;
        break;
    }
    case 0x017: r_[0] = event_group_entry ? event_group_entry(I(0), I(1)) : -1; break;
    case 0x018: r_[0] = event_extra ? event_extra(I(0)) : -1; break;
    case 0x019: r_[0] = event_char ? event_char(I(0), I(1)) : -1; break;
    case 0x01a: { // SetDate(month, day) (Aozora.exe CMain_0041b160 / 0x4226f0)
        int month = I(0), day = I(1);
        scene_.date_month = month;
        scene_.date_day = day;
        static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        int sum = std::max(0, day - 1);
        for (int m = 1; m < month && m <= 12; ++m) sum += (m == 2 && leap_year) ? 29 : kDays[m - 1];
        scene_.date_weekday = (weekday_base + sum) % 7;
        break;
    }
    case 0x01b: scene_.day_window_visible = true; break;  // ShowDayWindow (CMain_0041b190 -> CDayWindow)
    case 0x01c: scene_.day_window_visible = false; break; // HideDayWindow (CMain_0041b1b0)
    case 0x01d: break; // FlushObjectList (CMain_0041b220)
    case 0x01e: { // PlaySystemVoice(id)
        char buf[32];
        snprintf(buf, sizeof(buf), "SystemVoice%02d00", I(0));
        scene_.pending_audio.push_back({AudioKind::SystemVoice, 0, true, buf, 100, false, 0});
        break;
    }
    case 0x01f: // ShowInfoMessage(text, color_mode) (Aozora.exe CMain_0041a7e0 -> CInfoMessage)
        scene_.info_message = S(0);
        scene_.info_message_color = I(1);
        ++scene_.info_message_serial;
        break;
    case 0x020: scene_.save_caption = S(0); break;
    case 0x021: scene_.stop_auto = true; break;
    case 0x022: scene_.stop_skip = true; break;
    case 0x023: scene_.skip_jump = false; break;
    case 0x024: scene_.skip_jump = true; break;
    case 0x025: scene_.no_fast_forward = false; break; // Aozora.exe DAT_00a8513c = 0
    case 0x026: scene_.no_fast_forward = true; break;  // Aozora.exe DAT_00a8513c = 1
    case 0x027: scene_.autosave = true; break;
    case 0x028: // StandCharRange(char_id, find_last) (Aozora.exe CMain_0041b2e0)
        r_[0] = stand_char_range ? stand_char_range(I(0), I(1) != 0) : 0;
        break;
    case 0x029: { // GetDate(sv0..sv5)
        std::time_t t = std::time(nullptr);
        std::tm lt{};
#ifdef _WIN32
        localtime_s(&lt, &t);
#else
        localtime_r(&t, &lt);
#endif
        int vals[6] = {lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min, lt.tm_sec};
        for (int i = 0; i < 6 && i < n; ++i)
            if (I(i) >= 0) sys_vars_[I(i)] = vals[i];
        break;
    }
    case 0x02a: // DebugMessage(fmt, ...) (Aozora.exe CMain_0041b400)
        log("aozora debug: " + S(0));
        break;
    case 0x02b:
    case 0x02c: r_[0] = replay ? 1 : 0; break;
    case 0x02d: scene_.cursor_hidden = false; break; // Aozora.exe DAT_00a8641c = 0
    case 0x02e: scene_.cursor_hidden = true; break;  // Aozora.exe DAT_00a8641c = 1

    // --- Image / .ani layers (0x02f..0x04d) ---
    case 0x02f: { // ShowImage(id, file, x, y, flags)
        ImageLayer layer;
        layer.file = S(1);
        layer.x = I(2);
        layer.y = I(3);
        int fl = I(4);
        if (fl & 0x10) fl |= 0x40; // Aozora screen-fixed overlay -> second pass (un-scrolled)
        layer.flags = fl;
        layer.put_x = layer.x;
        layer.put_y = layer.y;
        scene_.images[I(0)] = layer;
        break;
    }
    case 0x030: { // ShowAni(id, ani, anim, x, y, flags)
        ImageLayer layer;
        layer.file = S(1);
        layer.frame = I(2);
        layer.x = I(3);
        layer.y = I(4);
        int fl = I(5);
        if (fl & 0x10) fl |= 0x40;
        layer.flags = fl;
        layer.put_x = layer.x;
        layer.put_y = layer.y;
        scene_.images[I(0)] = layer;
        break;
    }
    case 0x031: { // ShowRect(id, x0, y0, x1, y1, r, g, b, flags)
        ImageLayer layer;
        layer.x = I(1);
        layer.y = I(2);
        layer.put_x = layer.x;
        layer.put_y = layer.y;
        layer.fill_w = std::max(0, I(3) - I(1));
        layer.fill_h = std::max(0, I(4) - I(2));
        layer.fill_color = 0xFF000000u | ((I(5) & 0xff) << 16) | ((I(6) & 0xff) << 8) | (I(7) & 0xff);
        int fl = I(8);
        if (fl & 0x10) fl |= 0x40;
        layer.flags = fl;
        scene_.images[I(0)] = layer;
        break;
    }
    case 0x033: // RemoveImage(id)
        if (I(0) < 0) {
            scene_.images.clear();
            scene_.buttons.clear();
        } else {
            scene_.images.erase(I(0));
            scene_.buttons.erase(I(0));
        }
        break;
    case 0x034: { // MoveLayer(id, ms, x, y, wait)
        int id0 = I(0), ms = I(1) > 0 ? time_ms(I(1)) : 0;
        if (auto it = scene_.images.find(id0); it != scene_.images.end()) {
            it->second.x = I(2);
            it->second.y = I(3);
            it->second.move_ms = ms;
            it->second.easing = fade_easing(I(1));
        }
        return start_effect(Busy::Layer, id0, 1, ms, I(4) != 0, wait);
    }
    case 0x035: // drift (id, time, x, y, wait): 0x41b8b0 → 0x429820, 1/256 px a frame
    case 0x036: { // speed (id, time, speed, direction°, wait): 0x41b920 → 0x4298c0
        int ms = I(1) * 3 / 5 * 1000 / 60;
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            if (id == 0x035) it->second.drift_x = I(2), it->second.drift_y = I(3), it->second.drift_ms = ms;
            else it->second.speed = (I(2) << 8) / 100, it->second.direction = I(3) * 0x10000 / 360, it->second.speed_ms = ms;
        }
        return start_effect(Busy::Layer, I(0), 1, ms, I(4) != 0, wait);
    }
    case 0x037: { // ScaleLayer(id, ms, sx, sy, wait)
        int id0 = I(0), ms = I(1) > 0 ? time_ms(I(1)) : 0;
        if (auto it = scene_.images.find(id0); it != scene_.images.end()) {
            it->second.scale_x = I(2) / 100.0;
            it->second.scale_y = I(3) / 100.0;
            it->second.scale_ms = ms;
        }
        return start_effect(Busy::Layer, id0, 2, ms, I(4) != 0, wait);
    }
    case 0x038: // (id, time, x %, y %): CMain_0041ba30 → 0x429ae0, the scale bounces linearly
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            auto& l = it->second;
            l.bounce_from_x = l.scale_x, l.bounce_from_y = l.scale_y;
            l.bounce_to_x = ((I(2) << 8) / 100) / 256.0, l.bounce_to_y = ((I(3) << 8) / 100) / 256.0;
            l.bounce_frames = I(1) * 3 / 5;
            ++l.bounce_serial;
        }
        break;
    case 0x039: { // RotateLayer(id, ms, deg, wait)
        int id0 = I(0), ms = I(1) > 0 ? time_ms(I(1)) : 0;
        if (auto it = scene_.images.find(id0); it != scene_.images.end()) {
            it->second.angle = I(2);
            it->second.rotate_ms = ms;
        }
        return start_effect(Busy::Layer, id0, 3, ms, I(3) != 0, wait);
    }
    case 0x03a: { // spin (id, time, 1/65536 turn a frame, wait): 0x41bb00 → 0x429c70
        int ms = I(1) * 3 / 5 * 1000 / 60;
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end())
            it->second.spin_rate = I(2), it->second.spin_ms = ms;
        return start_effect(Busy::Layer, I(0), 3, ms, I(3) != 0, wait);
    }
    case 0x03b: // SetLayerTurn/Effect(id, ms, val1, val2, wait) (Aozora.exe CMain_0041bb60 -> CScriptObject_00429d00)
        return start_effect(Busy::Layer, I(0), 4, I(1) > 0 ? time_ms(I(1)) : 0, I(4) != 0, wait);
    case 0x03c: { // SetLayerWave(id, ms, amp, wavelength, speed, wait)
        int id0 = I(0), ms = I(1) > 0 ? time_ms(I(1)) : 0;
        if (auto it = scene_.images.find(id0); it != scene_.images.end()) {
            auto& w = it->second.wave;
            w.a_amp = I(2); w.a_freq = I(3); w.a_speed = I(4);
            w.a_ms = ms; w.a_easing = fade_easing(I(1)); ++w.a_serial;
        }
        return start_effect(Busy::Layer, id0, 5, ms, I(5) != 0, wait);
    }
    case 0x03d: { // FadeLayer(id, ms, mode, alpha, wait): wait==2 fades out & removes layer without blocking
        int id0 = I(0), ms = I(1) > 0 ? time_ms(I(1)) : 0;
        if (I(4) == 2) {
            // CMain_0041bc60: the record is cleared at once, but the sprite fades to the value
            // and only then deletes itself (CScriptObject_00429de0 with 1).
            if (scene_.images.count(id0)) {
                QueuedSpriteAction f;
                f.target = id0;
                f.kind = QueuedSpriteAction::Kind::Fade;
                f.now = true;
                f.opacity = (I(3) << 8) / 100 / 256.0;
                f.ms = ms;
                f.easing = fade_easing(I(1));
                f.blit = aozora_fade_blit(I(2));
                scene_.queued_actions.push_back(f);
                QueuedSpriteAction r;
                r.target = id0;
                r.kind = QueuedSpriteAction::Kind::Remove;
                scene_.queued_actions.push_back(r);
            }
            scene_.images.erase(id0);
            scene_.buttons.erase(id0);
            break;
        }
        if (auto it = scene_.images.find(id0); it != scene_.images.end()) {
            it->second.blit = aozora_fade_blit(I(2));
            it->second.opacity = std::clamp(I(3), 0, 100) / 100.0;
            it->second.fade_ms = ms;
            it->second.fade_easing = fade_easing(I(1));
        }
        return start_effect(Busy::Layer, id0, 6, ms, I(4) == 1, wait);
    }
    case 0x03e: { // PulseLayer(id, period, max, min)
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            Pulse& p = it->second.pulse;
            p = Pulse{I(2) / 100.0, I(3) / 100.0, I(1) > 0 ? time_ms(I(1)) : 0, p.serial + 1};
        }
        break;
    }
    // 0x040 (id, from ms, to ms, dx, dy): moved by (BGM position - from) × d / (to - from) while a
    // BGM plays, not held to from..to (0x41bea0 → +0x1ac..+0x1b8, draw 0x4286c0).
    case 0x040:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            it->second.bgm_from = I(1), it->second.bgm_to = I(2);
            it->second.bgm_dx = I(3), it->second.bgm_dy = I(4);
            it->second.bgm_unclamped = true;
        }
        break;
    // 0x03f (id, x div, y div, x mul, y mul → +0x19c..+0x1a8): a parallax against the screen
    // scroll (draw 0x4286c0), not drawn; 0x041 (+0x1c0 / +0x1c4) not read further.
    case 0x03f: // (id, x div, y div, x mul, y mul): 0x41be40
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end())
            it->second.par_div_x = I(1), it->second.par_div_y = I(2), it->second.par_mul_x = I(3), it->second.par_mul_y = I(4);
        break;
    case 0x041: // (id, across, down): 0x41bf00 → +0x1c0 / +0x1c4, the sprite tiled over the screen
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end())
            it->second.tile_x = I(1) != 0, it->second.tile_y = I(2) != 0;
        break;
    case 0x042: { // RegisterButton(id, enabled, hover, click, mode)
        int id0 = I(0);
        if (I(1) != 0) scene_.buttons.insert(id0);
        else scene_.buttons.erase(id0);
        break;
    }
    case 0x043:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) it->second.flags = I(1);
        break;
    case 0x044: return wait_effects(Busy::Layer, I(0), -1, false, wait);
    case 0x045: return wait_effects(Busy::Layer, I(0), 1, false, wait); // WaitLayerMove (CMain_0041c040)
    case 0x046: return wait_effects(Busy::Layer, I(0), 2, false, wait); // WaitLayerScale (CMain_0041c070)
    case 0x047: return wait_effects(Busy::Layer, I(0), 3, false, wait); // WaitLayerRotate (CMain_0041c0a0)
    case 0x048: return wait_effects(Busy::Layer, I(0), 4, false, wait); // WaitLayerEffect (CMain_0041c0d0)
    case 0x04a: return wait_effects(Busy::Layer, I(0), 6, false, wait);
    case 0x04b: scene_.sprites_paused = I(0) != 0; break; // 0x41c130
    case 0x04c: {
        auto it = scene_.images.find(I(0));
        r_[0] = it != scene_.images.end() ? it->second.x : 0;
        break;
    }
    case 0x04d: {
        auto it = scene_.images.find(I(0));
        r_[0] = it != scene_.images.end() ? it->second.y : 0;
        break;
    }

    // --- Particle & preload / CBufferObject slots (0x04e..0x05d) ---
    // CScriptObjectSet, the sprite emitter (records 0xa65c78 + 0xa0 × id): 0x04e (id, ani, anim
    // min, anim max, flags) makes one only for an empty slot (0x41f6c0); 0x04f (id, -1 all)
    // removes it with its sprites (0x41c1c0); 0x050 (id, min, max) frames between sprites
    // (0x42a8a0, the countdown picked at once); 0x051 the rectangle sprites live in (<< 8,
    // 0x42a8e0); 0x052 the one they start in (0x42a920); 0x053 (id, min, max) start angle
    // (0x42aa50); 0x05a (id, x min, x max, y min, y max) % scale (0x42aa20); 0x05b (id, time,
    // speed min, max, direction min, max, wait) and 0x05c (id, time, spin min, max, wait) move
    // to their new ranges over time × 3 / 5 frames (0x42a950 / 0x42aa70); 0x05d (id, time, mode,
    // value, wait) fades the set (0x42b130). Waits are state 0x10000000 (+0x4c 1 / 6).
    case 0x04e: {
        auto [it, made] = scene_.particle_sets.try_emplace(I(0));
        auto& p = it->second;
        p.file = S(1);
        p.anim_min = I(2), p.anim_max = I(3), p.flags = I(4);
        if (made) p.serial = ++scene_.particle_serial;
        break;
    }
    case 0x04f:
        if (I(0) < 0) scene_.particle_sets.clear();
        else scene_.particle_sets.erase(I(0));
        break;
    case 0x050:
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end()) {
            it->second.interval_min = I(1), it->second.interval_max = I(2);
            ++it->second.interval_serial;
        }
        break;
    case 0x051:
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end())
            for (int k = 0; k < 4; ++k) it->second.alive[k] = I(1 + k) << 8;
        break;
    case 0x052:
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end())
            for (int k = 0; k < 4; ++k) it->second.spawn[k] = I(1 + k);
        break;
    case 0x053:
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end())
            it->second.rot_min = I(1), it->second.rot_max = I(2);
        break;
    case 0x05a:
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end())
            for (int k = 0; k < 4; ++k) it->second.scale[k] = I(1 + k);
        break;
    case 0x05b: {
        auto it = scene_.particle_sets.find(I(0));
        if (it == scene_.particle_sets.end()) break;
        it->second.vel_frames = I(1) * 3 / 5;
        for (int k = 0; k < 4; ++k) it->second.vel_to[k] = I(2 + k);
        ++it->second.vel_serial;
        int ms = it->second.vel_frames * 1000 / 60;
        if (I(6) != 0 && ms > 0) { wait = {WaitKind::Time, ms}; return true; }
        break;
    }
    case 0x05c: {
        auto it = scene_.particle_sets.find(I(0));
        if (it == scene_.particle_sets.end()) break;
        it->second.spin_frames = I(1) * 3 / 5;
        it->second.spin_to[0] = I(2), it->second.spin_to[1] = I(3);
        ++it->second.spin_serial;
        int ms = it->second.spin_frames * 1000 / 60;
        if (I(4) != 0 && ms > 0) { wait = {WaitKind::Time, ms}; return true; }
        break;
    }
    case 0x05d: {
        auto it = scene_.particle_sets.find(I(0));
        if (it == scene_.particle_sets.end()) break;
        it->second.blit = aozora_fade_blit(I(2));
        it->second.value = (I(3) << 8) / 100;
        it->second.fade_frames = I(1) * 3 / 5;
        ++it->second.fade_serial;
        int ms = it->second.fade_frames * 1000 / 60;
        if (I(4) != 0 && ms > 0) { wait = {WaitKind::Time, ms}; return true; }
        break;
    }
    case 0x054: case 0x055: case 0x056: case 0x057: case 0x058: case 0x059:
        break;

    // --- Choices & WaitButton (0x05e..0x062) ---
    case 0x05e: // AddChoice(value, text)
        scene_.choices.push_back({I(0), S(1)});
        break;
    case 0x05f: // RunChoice()
        wait = {WaitKind::Choice, 0};
        return true;
    case 0x060: // WaitButton(callback_fn, can_cancel)
        scene_.button_function = I(0);
        scene_.button_cancel = I(1) != 0;
        wait = {WaitKind::Button, 0};
        return true;
    case 0x061: case 0x062: break; // Show/HideHelpChip

    // --- Background & transitions (0x063..0x09a) ---
    case 0x063: { // Background(row, effect, v1, v2, v3) — Aozora.exe CMain_0041cc90 resets scroll & overlays
        int row = I(0);
        scene_.background_row = row;
        if (row >= 0) {
            global_.seen_visuals.insert(row);
            global_.lists[0x162][row] = 1;
        }
        int raw = I(1);
        int fl = raw & 0xffff;
        if (raw & 0x800000) fl |= ImageEffect::InheritFlag;
        if (raw & 0x10000000) fl |= ImageEffect::FlipXFlag;
        if (raw & 0x20000000) fl |= ImageEffect::FlipYFlag;
        scene_.background_effect = ImageEffect{fl, n > 2 ? I(2) : 100, n > 3 ? I(3) : 100, n > 4 ? I(4) : 100};
        scene_.screen.bg_blit = 0;
        scene_.screen.bg_value = 1;
        scene_.screen.bg_value_ms = 0;
        scene_.screen.dx = 0;
        scene_.screen.dy = 0;
        scene_.screen.scroll_ms = 0;
        scene_.screen.scroll_easing = 0;
        scene_.images.erase(999);
        break;
    }
    case 0x064: // ClearBackground (CMain_0041cd70)
        scene_.background_row = -1;
        scene_.background_effect = ImageEffect{};
        scene_.screen.bg_blit = 0;
        scene_.screen.bg_value = 1;
        scene_.screen.bg_value_ms = 0;
        scene_.images.erase(999);
        break;
    case 0x065: { // (file, x, y): CMain_0041cda0 → CVisual 0x432030, part of the background picture
        if (!S(0).empty()) {
            ImageLayer layer;
            layer.file = S(0);
            layer.x = layer.put_x = I(1), layer.y = layer.put_y = I(2);
            layer.bg_overlay = true;
            scene_.images[999] = layer;
        } else {
            scene_.images.erase(999);
        }
        break;
    }
    case 0x06c: { // BackgroundDarken(ms, brightness_pct, noWait)
        int ms = I(0) > 0 ? screen_ms(I(0)) : 0;
        scene_.screen.bg_blit = 0x10;
        scene_.screen.bg_value = std::clamp(I(1), 0, 100) / 100.0;
        scene_.screen.bg_value_ms = ms;
        scene_.screen.bg_value_easing = fade_easing(I(0));
        return start_effect(Busy::Screen, 0, 0, ms, I(2) == 0, wait);
    }
    case 0x066: case 0x067: case 0x068: case 0x069: case 0x06a: case 0x06b: case 0x06d:
    case 0x06e: case 0x06f: case 0x070: case 0x071: case 0x072: case 0x073: case 0x074:
    case 0x075: case 0x076: case 0x077: case 0x078: case 0x079: case 0x07a: case 0x07b:
    case 0x07c: case 0x07d: case 0x07e: case 0x07f:
    case 0x080: case 0x081: case 0x082: case 0x083: case 0x084:
    case 0x085: case 0x086:
    case 0x087: case 0x088: case 0x089: case 0x08a: case 0x08b:
    case 0x08c: case 0x08d: case 0x08e: case 0x08f: {
        bool closes = (id == 0x067 || id == 0x069 || id == 0x06b || id == 0x06f || id == 0x071 ||
                       id == 0x073 || id == 0x076 || id == 0x078 || id == 0x07a ||
                       id == 0x07d || id == 0x07f || id == 0x081 || id == 0x083 ||
                       id == 0x086 || id == 0x088 || id == 0x08a || id == 0x08d || id == 0x08f);
        bool white = (id == 0x068 || id == 0x069 || id == 0x06a || id == 0x06b ||
                      id == 0x070 || id == 0x071 || id == 0x072 || id == 0x073 ||
                      id == 0x077 || id == 0x078 || id == 0x079 || id == 0x07a ||
                      id == 0x07e || id == 0x07f || id == 0x082 || id == 0x083 ||
                      id == 0x089 || id == 0x08a || id == 0x08e || id == 0x08f);
        bool cross = (id == 0x06d || id == 0x074 || id == 0x07b || id == 0x084 || id == 0x08b);
        int kind = (id >= 0x087 && id <= 0x08b) ? SceneState::TransitionRule
                 : (id >= 0x08c && id <= 0x08f) ? SceneState::TransitionWave
                 : (id >= 0x080 && id <= 0x083) ? SceneState::TransitionScroll
                 : (id == 0x084) ? SceneState::TransitionScrollCross
                 : (id >= 0x07c && id <= 0x07f) ? SceneState::TransitionMosaic
                 : (id == 0x085 || id == 0x086) ? SceneState::TransitionCurtain
                 : cross ? SceneState::TransitionCross : SceneState::TransitionFade;
        int rule = (id >= 0x087 && id <= 0x08b) ? I(1) : 0;
        int dir = (id >= 0x080 && id <= 0x084) ? I(1) : 0;
        int arg2 = (id == 0x084) ? I(2) : 0;
        int no_wait_idx = (id >= 0x087 && id <= 0x08b) ? 2
                        : (id >= 0x080 && id <= 0x083) ? 2
                        : (id == 0x084) ? 3
                        : (id == 0x07b) ? 11
                        : (id == 0x074) ? 9
                        : (id >= 0x075 && id <= 0x07a) ? 6
                        : (id >= 0x06e && id <= 0x073) ? 5 : 1;
        int ms = I(0) > 0 ? screen_ms(I(0)) : 0;
        scene_.transition_ms = ms;
        scene_.transition_rule = rule;
        scene_.transition_kind = kind;
        scene_.transition_mode = (closes ? 2 : 0) + (white ? 1 : 0);
        scene_.transition_dir = dir;
        scene_.transition_arg2 = arg2;
        scene_.transition_easing = fade_easing(I(0));
        scene_.transition_closes = closes;
        scene_.curtain_closed = scene_.screen_covered = closes;
        scene_.curtain_color = white ? 0xFFFFFFu : 0x000000u;
        scene_.transition_zoom_x = scene_.transition_zoom_y = 256;
        scene_.transition_cx = 400;
        scene_.transition_cy = 300;
        // 0x06e..0x07b zoom ONLY the transition object (CMain_00415e40..004166e0), never persistent screen zoom.
        if (id >= 0x06e && id <= 0x073) {
            scene_.transition_zoom_x = (I(1) << 8) / 100;
            scene_.transition_zoom_y = (I(2) << 8) / 100;
            scene_.transition_cx = I(3);
            scene_.transition_cy = I(4);
        } else if (id >= 0x075 && id <= 0x07a) {
            scene_.transition_angle = I(1); // CMain_00415e40 arg 2: CFade +0x78, 1/65536 turn
            scene_.transition_zoom_x = (I(2) << 8) / 100;
            scene_.transition_zoom_y = (I(3) << 8) / 100;
            scene_.transition_cx = I(4);
            scene_.transition_cy = I(5);
        } else if (id == 0x074 || id == 0x07b) {
            // CMain_004166e0 (time, turn 1, zoom 1 x / y, centre 1, turn 2, zoom 2 x / y, centre 2):
            // 0x074 passes (time, 0, a1..a4, 0, a5..a8), 0x07b all eleven. The new picture zooms
            // from set 1 to 100 %, the old one from 100 % to set 2 (CCrossFade 0x409d50); the
            // turns are not drawn. Scripts: mostly (50, 150, 150, 400, 300, 100, 100, 400, 300, 1).
            int b = id == 0x074 ? 1 : 2;
            scene_.transition_zoom_x = (I(b) << 8) / 100;
            scene_.transition_zoom_y = (I(b + 1) << 8) / 100;
            scene_.transition_cx = I(b + 2);
            scene_.transition_cy = I(b + 3);
            int b2 = id == 0x074 ? 5 : 7;
            scene_.transition_zoom2_x = (I(b2) << 8) / 100;
            scene_.transition_zoom2_y = (I(b2 + 1) << 8) / 100;
            scene_.transition_cx2 = I(b2 + 2);
            scene_.transition_cy2 = I(b2 + 3);
        }
        return start_effect(Busy::Screen, 0, 0, ms, I(no_wait_idx) == 0, wait);
    }
    case 0x090: return wait_effects(Busy::Screen, 0, -1, false, wait);
    case 0x091: { // ScreenShake(time, amplitude, flags, wait): CMain_0041dc70, e.g. (50, 4, 1, 0)
        ScreenShake sh;
        sh.aozora_model = true;
        sh.frames = std::max(0, I(0) * 3 / 5);
        sh.amp = I(1);
        sh.flags = (I(2) & 0x18) == 0 ? I(2) | 0x18 : I(2);
        scene_.screen_shake = sh;
        int ms = sh.frames * 1000 / 60;
        // State 0x4000 waits for the shake's end; an endless one is not waited for.
        return start_effect(Busy::Screen, 0, 1, ms, I(3) != 0 && ms > 0, wait);
    }
    case 0x092: { // ScreenWave(ms, amp, freq, speed, wait)
        int ms = I(0) > 0 ? time_ms(I(0)) : 0;
        scene_.screen.wave_amp = I(1);
        scene_.screen.wave_freq = I(2);
        scene_.screen.wave_speed = I(3);
        scene_.screen.wave_ms = ms;
        scene_.screen.wave_easing = fade_easing(I(0));
        return start_effect(Busy::Screen, 0, 2, ms, I(4) != 0, wait);
    }
    case 0x093: { // ScreenZoom(ms, sx, sy, cx, cy, wait) — CMain_0041dda0
        int ms = I(0) > 0 ? time_ms(I(0)) : 0;
        scene_.screen.zoom_x = I(1) / 100.0;
        scene_.screen.zoom_y = I(2) / 100.0;
        scene_.screen.cx = I(3);
        scene_.screen.cy = I(4);
        scene_.screen.zoom_ms = ms;
        scene_.screen.zoom_easing = fade_easing(I(0));
        return start_effect(Busy::Zoom, 0, 0, ms, I(5) != 0, wait);
    }
    case 0x094: { // ScreenTrail(time, level, wait)
        // CMain_0041df40: the world picture's afterimage, drawn over the last frame at 0x100 / level
        // (level < 1: 0x100, none) with blit 0x80 (0x426281), the value moving linearly over
        // time × 3 / 5 frames (+0xcc..+0xdc); wait 0x20000. Majikoi 0x102's feedback, no zoom / speed.
        int frames = I(0) * 3 / 5;
        scene_.screen.trail_alpha = I(1) < 1 ? 256 : 256 / I(1);
        scene_.screen.trail_zoom = scene_.screen.trail_speed = scene_.screen.trail_angle = 0;
        scene_.screen.trail_ms = frames * 1000 / 60;
        scene_.screen.trail_easing = 0;
        return start_effect(Busy::Screen, 0, 3, scene_.screen.trail_ms, I(2) != 0, wait);
    }
    case 0x095: { // ScreenScroll(ms, cam_x, cam_y, wait, unused) — dispatch passes I(0..3) to CMain_0041dff0
        int ms = I(0) > 0 ? time_ms(I(0)) : 0;
        scene_.screen.dx = -I(1);
        scene_.screen.dy = -I(2);
        scene_.screen.scroll_ms = ms;
        scene_.screen.scroll_easing = fade_easing(I(0));
        return start_effect(Busy::Zoom, 0, 1, ms, I(3) != 0, wait);
    }
    case 0x096: return wait_effects(Busy::Screen, 0, 1, false, wait); // WaitScreenShake (CMain_0041e140)
    case 0x097: return wait_effects(Busy::Screen, 0, 2, false, wait); // WaitScreenWave (CMain_0041e160)
    case 0x098: return wait_effects(Busy::Zoom, 0, 0, false, wait);
    case 0x09a: return wait_effects(Busy::Zoom, 0, 1, false, wait);

    // --- Stands (0x09b..0x0a1) ---
    case 0x09b: { // ShowStand(row=arg0, slot=arg1, slide=arg2, time=arg3, noWait=arg4) — CMain_0041fa30 / CStand_Update_0042f470
        int row = I(0), slot = I(1);
        int col = ((slot % 11) + 11) % 11;
        int ms = I(3) > 0 ? stand_ms(I(3)) : 0;
        scene_.stand_offsets.erase(slot);
        forget_stand_motion(slot);
        if (col < 2 || row < 0) {
            scene_.stands.erase(slot);
        } else {
            StandState st;
            st.row = row;
            st.slot = slot;
            st.fade_ms = ms;
            st.opacity = 1;
            st.slide_mode = I(2); // 0=fade, 1=left(-50), 2=right(+50), 3=bottom(+200) — NOT ImageEffect
            if (scene_.background_effect.flags & ImageEffect::InheritFlag)
                st.effect = scene_.background_effect;
            scene_.stands[slot] = st;
        }
        return start_effect(Busy::Stand, slot, 0, ms, I(4) == 0, wait);
    }
    case 0x09c: { // HideStand(slot, effect, time, noWait)
        int slot = I(0), ms = I(2) > 0 ? stand_ms(I(2)) : 0;
        scene_.stand_hide_ms = ms;
        if (slot < 0) {
            scene_.stands.clear();
            scene_.stand_offsets.clear();
        } else {
            scene_.stands.erase(slot);
            scene_.stand_offsets.erase(slot);
            forget_stand_motion(slot);
        }
        return start_effect(Busy::Stand, slot, 0, ms, I(3) == 0, wait);
    }
    case 0x09d: { // MoveStand(from, to, time, noWait)
        int from = I(0), to = I(1), ms = I(2) > 0 ? stand_ms(I(2)) : 0;
        int col = ((to % 11) + 11) % 11;
        auto it = scene_.stands.find(from);
        if (it != scene_.stands.end()) {
            StandState st = it->second;
            scene_.stands.erase(it);
            if (col >= 2) {
                st.slot = to;
                st.fade_ms = 0;
                scene_.stands[to] = st;
            }
        }
        if (auto oit = scene_.stand_offsets.find(from); oit != scene_.stand_offsets.end()) {
            StandOffset off = oit->second;
            scene_.stand_offsets.erase(oit);
            if (col >= 2) {
                off.move_ms = ms;
                scene_.stand_offsets[to] = off;
            }
        }
        return start_effect(Busy::Stand, to, 1, ms, I(3) == 0, wait);
    }
    case 0x09e: // StandJump(slot, noWait)
    case 0x09f: // StandNod(slot, noWait)
    case 0x0a0: { // StandShake(slot, noWait)
        // Aozora.exe 0x41e3d0 / 0x41e410 / 0x41e450: a stand on screen goes to CStand state 6 / 7 / 8
        // (0x42e810-0x42e830), a per-frame table of 16 / 20 frames (0x482798 jump up, 0x482740
        // nod down, 0x4826e8 sideways); the script waits for it (0x80) unless noWait. Skipping:
        // nothing (0x4a79ac).
        if (!scene_.stands.count(I(0))) break;
        StandShake sh{I(0), 0, 0, 0, 16};
        sh.aozora_motion = id == 0x09e ? 6 : id == 0x09f ? 7 : 8;
        scene_.stand_shakes.push_back(sh);
        int ms = (id == 0x09e ? 16 : 20) * 1000 / 60;
        return start_effect(Busy::Stand, I(0), 2, ms, I(1) == 0, wait);
    }
    case 0x0a1: { // OffsetStand(slot, dx, dy, time, noWait)
        int slot = I(0), ms = I(3) > 0 ? stand_ms(I(3)) : 0;
        scene_.stand_offsets[slot] = {I(1), I(2), ms, fade_easing(I(3))};
        return start_effect(Busy::Stand, slot, 1, ms, I(4) == 0, wait);
    }

    // --- Messages (0x0a2..0x0a7) ---
    // 0x0a2 (CMain_0041cc10) makes the window when none is (0x41a320; its init 0x424850 fades in
    // over 12 frames, steps 12..1 of 78) and waits in state 0x200 until it is open (+0x48 = 1);
    // 0x0a3 (0x41cc40) clears the text and closes it (0x424770, the same 12 frames back) and waits
    // in state 0x400 until it is gone (0x41ffb0).
    case 0x0a2: {
        if (scene_.window_visible) {
            if (wait_effects(Busy::Window, 0, 0, false, wait)) return true; // still opening
            break;
        }
        scene_.window_visible = true;
        scene_.window_plain = I(0) != 0;
        if (start_effect(Busy::Window, 0, 0, 12 * 1000 / 60, true, wait)) return true;
        break;
    }
    case 0x0a3: {
        scene_.clear_message();
        if (!scene_.window_visible) break;
        scene_.window_visible = false;
        scene_.window_plain = false;
        busy_.erase(std::make_tuple(static_cast<int>(Busy::Window), 0, 0));
        if (start_effect(Busy::Window, 0, 1, 12 * 1000 / 60, true, wait)) return true;
        break;
    }
    case 0x0a4: return show_message(I(0), I(1), S(2), S(3), wait);
    case 0x0a5: return append_message(S(0), wait);
    case 0x0a6: scene_.clear_message(); break;
    case 0x0a7: wait = {WaitKind::Click, 0}; return true;

    // --- System vars & global lists (0x0a8..0x0b3) ---
    case 0x0a8: sys_vars_[I(0)] = I(1); break;
    case 0x0a9: {
        auto it = sys_vars_.find(I(0));
        r_[0] = it == sys_vars_.end() ? 0 : it->second;
        break;
    }
    case 0x0aa: global_.flags[I(0)] = I(1); break;
    case 0x0ab: r_[0] = read_global_flag(I(0)); break;
    case 0x0ac: global_.lists[0x162][I(0)] = I(1); if (I(1)) global_.seen_visuals.insert(I(0)); break;
    case 0x0ad: r_[0] = read_global_list(0x162, I(0)); break;
    case 0x0ae: global_.lists[0x164][I(0)] = I(1); break;
    case 0x0af: r_[0] = read_global_list(0x164, I(0)); break;
    case 0x0b0: global_.lists[0x166][I(0)] = I(1); break;
    case 0x0b1: r_[0] = read_global_list(0x166, I(0)); break;
    case 0x0b2: global_.lists[0x168][I(0)] = I(1); break;
    case 0x0b3: r_[0] = read_global_list(0x168, I(0)); break;

    // --- Script jumps & calls (0x0b4..0x0b9) ---
    case 0x0b4: { // JumpFile(file, fn)
        const ScriptProgram* next = loader_(S(0));
        if (!next) { log("JumpFile: missing " + S(0)); return false; }
        auto it = next->functions.find(I(1));
        if (it == next->functions.end()) { log("JumpFile: missing func"); return false; }
        calls_.clear();
        enter(next);
        pc_ = it->second + 1;
        break;
    }
    case 0x0b5: { // JumpEvent(event_row)
        if (!event_entry) break;
        auto [file, fn] = event_entry(I(0));
        const ScriptProgram* next = !file.empty() ? loader_(file) : nullptr;
        if (!next) { log("JumpEvent: missing row " + std::to_string(I(0))); return false; }
        auto it = next->functions.find(fn);
        if (it == next->functions.end()) return false;
        calls_.clear();
        enter(next);
        pc_ = it->second + 1;
        break;
    }
    case 0x0b6: { // JumpLocal(fn)
        auto it = prog.functions.find(I(0));
        if (it != prog.functions.end()) pc_ = it->second + 1;
        break;
    }
    case 0x0b7: { // CallFile(file, fn, a0..a7)
        const ScriptProgram* next = loader_(S(0));
        if (!next) { log("CallFile: missing " + S(0)); return false; }
        call_function(next, I(1), args, 2);
        break;
    }
    case 0x0b8: // CallLocal(fn, a0..a7)
        call_function(&prog, I(0), args, 1);
        break;
    case 0x0b9: // Return
        if (!return_from_function()) { wait = end(); return true; }
        break;

    // --- SE (0x0ba..0x0c0) ---
    case 0x0ba: { // PlaySe(name, vol, wait)
        scene_.pending_audio.push_back({AudioKind::Se, -1, true, S(0), n > 1 ? I(1) : 100, false, 0});
        // Aozora.exe 0x41fe90: with arg 2 the script waits for this sound alone (0x800).
        int ch = play_se(-1, S(0), false);
        if (I(2) != 0) return wait_effects(Busy::Se, ch, -1, false, wait);
        break;
    }
    case 0x0bb: { // PlaySeChannel(ch, name, vol, loop)
        bool loop = n > 3 ? (I(3) == 0) : true; // Aozora: 0 = loop on channel
        scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), n > 2 ? I(2) : 100, loop, 0});
        // CMain_0041e6a0: as 0x0bc, the channel's sound is made only when it has none.
        scene_.pending_audio.back().if_idle = true;
        play_se(I(0), S(1), loop);
        break;
    }
    case 0x0bc: { // PlaySeChannelFade(ch, name, fade, vol, ?, loop)
        bool loop = n > 5 ? (I(5) == 0) : true;
        scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), n > 3 ? I(3) : 100, loop, I(2) > 0 ? time_ms(I(2)) : 0});
        // Aozora.exe 0x41e790: the channel's object is made only when it has none ([0xa88898 + 4 ch]
        // empty), so a sound still playing there is not replaced.
        scene_.pending_audio.back().if_idle = true;
        play_se(I(0), S(1), loop);
        break;
    }
    case 0x0bd: { // StopSe(ch, fade, wait)
        int fade = I(1) > 0 ? time_ms(I(1)) : 0;
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 0, false, fade});
        VmWait ignore;
        wait_effects(Busy::Se, I(0), -1, true, ignore);
        return start_effect(Busy::Se, I(0), 1, fade, I(2) != 0, wait);
    }
    case 0x0be: // FadeSeVolume(ch, fade, vol)
        scene_.pending_audio.push_back({AudioKind::SeVolume, I(0), true, "", I(2), false, I(1) > 0 ? time_ms(I(1)) : 0});
        break;
    case 0x0bf: { // StopSeNow(ch)
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 0, false, 0});
        // CMain_0041e9d0: -1 closes only the sounds with no channel (+0x1c < 0), as Parfait's 0x065.
        scene_.pending_audio.back().auto_only = true;
        VmWait ignore;
        wait_effects(Busy::Se, I(0), -1, true, ignore);
        break;
    }
    case 0x0c0: return wait_effects(Busy::Se, I(0), -1, false, wait);

    // --- BGM (0x0c1..0x0cd) ---
    case 0x0c1:
    case 0x0c2: { // PlayBgm(row, vol, ?) / Bgm2
        int row = I(0);
        global_.lists[0x164][row] = 1;
        if (id == 0x0c1) {
            scene_.pending_audio.push_back({AudioKind::Bgm, row, true, "", n > 1 ? I(1) : 100, true, 0});
            bgm_started_ = now();
            bgm_wait_position_ = 0;
        } else {
            scene_.pending_audio.push_back({AudioKind::Bgm2, row, true, "", n > 1 ? I(1) : 100, true, 0});
        }
        break;
    }
    case 0x0c3:
    case 0x0c4: { // PlayBgmFade(row, fade, vol, ?, ?) / Bgm2
        int row = I(0), fade = I(1) > 0 ? time_ms(I(1)) : 0;
        global_.lists[0x164][row] = 1;
        if (id == 0x0c3) {
            scene_.pending_audio.push_back({AudioKind::Bgm, row, true, "", n > 2 ? I(2) : 100, true, fade});
            bgm_started_ = now();
            bgm_wait_position_ = 0;
        } else {
            scene_.pending_audio.push_back({AudioKind::Bgm2, row, true, "", n > 2 ? I(2) : 100, true, fade});
        }
        break;
    }
    case 0x0c5:
    case 0x0c6: { // StopBgm(fade, wait) / Bgm2
        int fade = I(0) > 0 ? time_ms(I(0)) : 0;
        scene_.pending_audio.push_back({id == 0x0c5 ? AudioKind::Bgm : AudioKind::Bgm2, 0, false, "", 0, false, fade});
        return start_effect(Busy::Bgm, id == 0x0c5 ? 0 : 1, 0, fade, I(1) != 0, wait);
    }
    case 0x0c7:
    case 0x0c8: { // FadeBgmVolume(fade, vol) / Bgm2
        scene_.pending_audio.push_back({id == 0x0c7 ? AudioKind::BgmVolume : AudioKind::Bgm2Volume, 0, true, "", I(1), false, I(0) > 0 ? time_ms(I(0)) : 0});
        break;
    }
    case 0x0c9: // StopBgmNow
        scene_.pending_audio.push_back({AudioKind::Bgm, 0, false, "", 0, false, 0});
        break;
    case 0x0ca: // StopBgm2Now (Aozora.exe CMain_0041ee50)
        scene_.pending_audio.push_back({AudioKind::Bgm2, 0, false, "", 0, false, 0});
        break;
    case 0x0cb: // PauseBgm
        scene_.pending_audio.push_back({AudioKind::BgmPause, 0, false, "", 0, false, 0});
        break;
    case 0x0cc: // ResumeBgm
        scene_.pending_audio.push_back({AudioKind::BgmResume, 0, false, "", 0, false, 0});
        break;
    // WaitBgm(position, absolute): CMain_0041ee80, state 0x1000 (0x41ffb0). ≤ 0 waits until the
    // BGM is gone (its fade-out ended, +0x54 = -1); else arg 1 = 0 adds the position to the one
    // waited for last (0x0c3 resets it to 0), non-zero sets it; done once the BGM has played that
    // long (ms) or none plays. Scripts: (-1, 0) ×228, (0, 0) ×20, (ms, 1) for the rest.
    case 0x0cd: {
        int pos = I(0);
        if (pos <= 0) {
            bgm_wait_position_ = -1;
            if (wait_effects(Busy::Bgm, 0, 0, false, wait)) return true;
            break;
        }
        if (I(1) == 0) bgm_wait_position_ = std::max(0, bgm_wait_position_) + pos;
        else bgm_wait_position_ = pos;
        int64_t left = bgm_started_ + bgm_wait_position_ - now();
        if (left > 0) { wait = {WaitKind::Time, static_cast<int>(left)}; return true; }
        break;
    }

    default:
        ++unhandled_[id];
        log("unhandled aozora builtin 0x" + hex(id) + " (" + std::to_string(n) + " args)");
        break;
    }
    return false;
}

// ============================================================================
// Parfait (2005, パルフェ ～ショコラ second brew～) builtin dispatcher
// Verified against Parfait.exe (dispatcher 0x41b3e3 -> jump table 0x41ce58,
// 115 cases 0x000..0x072; sys_vars @ 0xe7bcf8, choice result = sys_vars[22]).
// ============================================================================
bool ScriptVm::call_builtin_parfait(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    argc = std::min(argc, static_cast<int>(args_.size()));
    std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);

    const int n = static_cast<int>(args.size());
    auto I = [&](int i) { return i < n ? args[i].value : 0; };
    auto S = [&](int i) -> const std::string& {
        static const std::string empty;
        return i < n && args[i].is_string ? prog.str(args[i].value) : empty;
    };
    auto set_event_date = [&](int ev) {
        if (!event_date) return;
        auto [m, d] = event_date(ev);
        if (m > 0) { scene_.date_month = m; scene_.date_day = d; }
    };

    r_[0] = 0;
    switch (id) {
    // --- System / title / movie / wait / scene reset (0x000..0x00b) ---
    case 0x000: { // TitleScreen (Parfait.exe CTitle @ 0x428490)
        scene_.background_row = -1;
        scene_.stands.clear();
        scene_.images.clear();
        scene_.choices.clear();
        scene_.window_visible = false;
        scene_.clear_message();
        wait = {WaitKind::SystemMenu, static_cast<int>(builtin::ParfaitTitle)};
        return true;
    }
    case 0x001: // EndScenario / ClearBg & ReturnToTitle
        scene_.background_row = -1;
        scene_.stands.clear();
        scene_.window_visible = false;
        scene_.clear_message();
        break;
    case 0x002: case 0x003: case 0x004: case 0x007:
    case 0x00f: case 0x010: case 0x011: case 0x012: case 0x013: case 0x014: case 0x015:
        break; // no-ops in Parfait.exe (all jump directly to 0x41ce3b)
    case 0x005: { // PlayMovie(file, vol, canSkip)
        std::string file = S(0);
        if (!file.empty()) {
            scene_.movie_file = file;
            scene_.movie_volume = n > 1 ? I(1) : 100;
            wait = {WaitKind::Movie, 0};
            return true;
        }
        break;
    }
    case 0x006: // Wait(time, canSkip)
        if (I(0) > 0) { wait = {WaitKind::Time, time_ms(I(0))}; return true; }
        break;
    // Parfait.exe dispatcher 0x008 / 0x009: the mouse cursor object (CMain +0x10, Mouse.ani,
    // vtable 0x4610d4) slot 5 / 6 set its +0x5c to 1 / 0, which lets the cursor fade out while
    // [0x489cbc] is set (0x420700 / 0x420759). Nothing else: not a scene reset.
    case 0x008: scene_.cursor_autohide = true; break;
    case 0x009: scene_.cursor_autohide = false; break;
    case 0x00a: scene_.menus_enabled = true; break;
    case 0x00b: scene_.menus_enabled = false; break;

    // --- Map / event select & choices (0x00c..0x00e) ---
    case 0x00c: { // MapSelect (Parfait.exe CSelectMap @ 0x4239f0)
        // Parfait.exe dispatcher 0x00c: the map object is made, then an autosave (0x41e9d0).
        scene_.autosave = true;
        scene_.choices.clear();
        if (sys_vars_[0] == 0) {
            // Normal day event select: up to 4 slots for current day (base = (cur/4)*4).
            int cur = sys_vars_[-1];
            if (parfait_day_events) {
                for (const auto& [ev, title] : parfait_day_events(cur))
                    scene_.choices.push_back({ev, title.empty() ? ("イベント " + std::to_string(ev)) : title});
            }
            if (!scene_.choices.empty()) {
                parfait_choice_ = ParfaitChoice::MapEvent;
                scene_.menu_arg = 1; // 1 = isometric day map (SelectMapA/B)
                wait = {WaitKind::SystemMenu, static_cast<int>(builtin::ParfaitSelectMap)};
                return true;
            }
        } else {
            // Heroine route choice (sys_vars[1..4] hold unlocked heroine ids 1..5).
            static const char* const kHeroines[] = {"", "風美 由飛", "花鳥 玲愛", "夏海 里伽子", "杉澤 恵麻", "雪乃 明日香"};
            for (int k = 1; k <= 4; ++k) {
                int h = sys_vars_[k];
                if (h > 0) {
                    std::string label = (h < 6) ? kHeroines[h] : ("ルート " + std::to_string(h));
                    scene_.choices.push_back({h, label});
                }
            }
            if (scene_.choices.empty()) scene_.choices.push_back({5, kHeroines[5]});
            parfait_choice_ = ParfaitChoice::Normal;
            scene_.menu_arg = 0; // 0 = heroine route choice
            wait = {WaitKind::SystemMenu, static_cast<int>(builtin::ParfaitSelectMap)};
            return true;
        }
        break;
    }
    case 0x00d: { // AddChoice(slot, text)
        Choice c{I(0), utf32_to_utf8(MessageText::parse(S(1)).text)};
        auto it = std::find_if(scene_.choices.begin(), scene_.choices.end(), [&](const Choice& o) { return o.value >= c.value; });
        if (it != scene_.choices.end() && it->value == c.value) *it = std::move(c);
        else scene_.choices.insert(it, std::move(c));
        break;
    }
    case 0x00e: // RunChoice() -> writes sys_vars[22]
        // Parfait.exe dispatcher 0x00e: the select menu (0x461928) is made, then an autosave.
        scene_.autosave = true;
        if (!scene_.choices.empty()) {
            parfait_choice_ = ParfaitChoice::Normal;
            wait = {WaitKind::Choice, 0};
            return true;
        }
        break;

    // --- Date, eyecatch, system voice, particle effects (0x016..0x01d) ---
    case 0x016: // SetDate(month, day)
        scene_.date_month = I(0);
        scene_.date_day = I(1);
        break;
    case 0x017: scene_.day_window_visible = true; break;  // ShowDateWindow (Parfait.exe CMainInit_Sub_0041abf0)
    case 0x018: scene_.day_window_visible = false; break; // HideDateWindow (Parfait.exe CMainInit_Sub_0041ac80)
    case 0x019: // Eyecatch / DayEffect screen (Parfait.exe CDayEffect @ 0x461880)
        // Outside System.bin the exe sets CMain +0xcc: the next message autosaves (0x41a2b0).
        {
            std::string lower = prog.name;
            for (char& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (lower != "system.bin") scene_.autosave_at_message = true; // __strcmpi at 0x41b6c9
        }
        wait = {WaitKind::SystemMenu, static_cast<int>(builtin::ParfaitDayEffect)};
        return true;
    case 0x01a: { // AdvanceDaySlot: cur = (cur / 4) * 4 + 4 (0x41b6eb)
        int cur = (sys_vars_[-1] / 4) * 4 + 4;
        sys_vars_[-1] = cur;
        set_event_date(cur);
        break;
    }
    case 0x01b: { // PlaySystemVoice(event_id): SystemVoice<char 01..06><event 01..15>.ogg in System.pac
        random_seed = random_seed * 0x343fd + 0x269ec3;
        int ch = static_cast<int>((random_seed >> 16) & 0x7fff) % 6 + 1;
        char buf[32];
        snprintf(buf, sizeof(buf), "SystemVoice%02d%02d", ch, std::max(1, I(0)));
        scene_.pending_audio.push_back({AudioKind::SystemVoice, 0, true, buf, 100, false, 0});
        break;
    }
    case 0x01c: { // CreateEffect(slot, type, a, b, c, d, ...) (Parfait.exe 0x41bd90)
        int slot = I(0);
        SceneState::ParfaitEffect fx;
        fx.slot = slot;
        fx.type = I(1);
        for (int k = 0; k < 8; ++k) fx.args[k] = (k + 2 < n) ? I(k + 2) : -1;
        scene_.parfait_effects[slot] = fx;
        break;
    }
    case 0x01d: { // RemoveEffect(slot | -1 = all) (Parfait.exe 0x41c090)
        int slot = I(0);
        if (slot < 0) scene_.parfait_effects.clear();
        else scene_.parfait_effects.erase(slot);
        break;
    }

    // --- Background & transitions (0x01e..0x044) ---
    case 0x01e: { // Background(row, effect, v1, v2, v3)
        int row = I(0);
        scene_.background_row = row;
        if (row >= 0) {
            global_.seen_visuals.insert(row);
            global_.lists[0x162][row] = 1;
        }
        int raw = I(1);
        int fl = raw & 0xffff;
        if (raw & 0x800000) fl |= ImageEffect::InheritFlag;
        if (raw & 0x10000000) fl |= ImageEffect::FlipXFlag;
        if (raw & 0x20000000) fl |= ImageEffect::FlipYFlag;
        scene_.background_effect = ImageEffect{fl, n > 2 ? I(2) : 100, n > 3 ? I(3) : 100, n > 4 ? I(4) : 100};
        scene_.screen.bg_blit = 0;
        scene_.screen.bg_value = 1;
        scene_.screen.bg_value_ms = 0;
        break;
    }
    case 0x01f: // ClearBackground
        scene_.background_row = -1;
        scene_.background_effect = ImageEffect{};
        break;
    case 0x02c: { // BackgroundDarken(time, brightness, noWait)
        int ms = I(0) > 0 ? screen_ms(I(0)) : 0;
        scene_.screen.bg_blit = 0x10;
        scene_.screen.bg_value = std::clamp(I(1), 0, 100) / 100.0;
        scene_.screen.bg_value_ms = ms;
        scene_.screen.bg_value_easing = fade_easing(I(0));
        return start_effect(Busy::Screen, 0, 0, ms, I(2) == 0, wait);
    }
    case 0x020: case 0x021: case 0x022: case 0x023:
    case 0x024: case 0x025: case 0x026: case 0x027:
    case 0x028: case 0x029: case 0x02a: case 0x02b:
    case 0x02d: case 0x02e:
    case 0x02f: case 0x030: case 0x031: case 0x032: case 0x033:
    case 0x034: case 0x035:
    case 0x036: case 0x037: case 0x038: case 0x039: case 0x03a:
    case 0x03b: case 0x03c: case 0x03d: case 0x03e: {
        bool closes = (id == 0x021 || id == 0x023 || id == 0x025 || id == 0x027 ||
                       id == 0x029 || id == 0x02b || id == 0x030 || id == 0x032 ||
                       id == 0x035 || id == 0x037 || id == 0x039 || id == 0x03c || id == 0x03e);
        bool white = (id == 0x022 || id == 0x023 || id == 0x026 || id == 0x027 ||
                      id == 0x02a || id == 0x02b || id == 0x031 || id == 0x032 ||
                      id == 0x038 || id == 0x039 || id == 0x03d || id == 0x03e);
        bool cross = (id == 0x02d || id == 0x02e || id == 0x033 || id == 0x03a);
        int kind = (id >= 0x02f && id <= 0x033) ? SceneState::TransitionRule
                 : (id == 0x034 || id == 0x035) ? SceneState::TransitionCurtain
                 : (id >= 0x036 && id <= 0x039) ? SceneState::TransitionScroll
                 : (id == 0x03a) ? SceneState::TransitionScrollCross
                 : (id >= 0x03b && id <= 0x03e) ? SceneState::TransitionMosaic
                 : cross ? SceneState::TransitionCross : SceneState::TransitionFade;
        int rule = (id >= 0x02f && id <= 0x033) ? I(1) : 0;
        int ms = I(0) > 0 ? screen_ms(I(0)) : 0;
        int no_wait_idx = ((id >= 0x024 && id <= 0x027) || id == 0x02e) ? 4
                        : ((id >= 0x02f && id <= 0x033) || (id >= 0x036 && id <= 0x03a)) ? 2 : 1;
        bool no_wait = I(no_wait_idx) != 0;
        scene_.transition_ms = ms;
        scene_.transition_rule = rule;
        scene_.transition_kind = kind;
        scene_.transition_mode = (closes ? 2 : 0) + (white ? 1 : 0);
        scene_.transition_dir = (id >= 0x036 && id <= 0x03a) ? I(1) : 0;
        scene_.transition_easing = fade_easing(I(0));
        scene_.transition_closes = closes;
        scene_.curtain_closed = scene_.screen_covered = closes;
        scene_.curtain_color = white ? 0xFFFFFFu : 0x000000u;
        scene_.transition_zoom_x = scene_.transition_zoom_y = 256;
        scene_.transition_cx = 400;
        scene_.transition_cy = 300;
        if ((id >= 0x024 && id <= 0x027) || id == 0x02e) {
            scene_.transition_zoom_x = (I(1) << 8) / 100;
            scene_.transition_zoom_y = (I(1) << 8) / 100;
            scene_.transition_cx = I(2);
            scene_.transition_cy = I(3);
        }
        return start_effect(Busy::Screen, 0, 0, ms, !no_wait, wait);
    }
    case 0x03f: return wait_effects(Busy::Screen, 0, -1, false, wait);
    case 0x040: case 0x041: case 0x042: { // ScreenShake(amp, time, wait, dir)
        // Parfait.exe dispatcher 0x41c5e8: flags = 1 << dir | 0x18 (0x040 world + window), | 8
        // (0x041 world), | 0x10 (0x042 window); amplitude arg 0, time × 3 / 5 frames (0 = for
        // ever), arg 2 waits for the end (0x4000). The shake (0x412b90) is Aozora's: linear decay,
        // flag 1 a random offset each frame (every script call has dir 0).
        ScreenShake sh;
        sh.aozora_model = true;
        sh.amp = I(0);
        sh.frames = std::max(0, I(1) * 3 / 5);
        sh.flags = (1 << (I(3) & 31)) | (id == 0x040 ? 0x18 : id == 0x041 ? 0x08 : 0x10);
        scene_.screen_shake = sh;
        int ms = sh.frames * 1000 / 60;
        return start_effect(Busy::Screen, 0, 1, ms, I(2) != 0 && ms > 0, wait);
    }
    case 0x043: { // ScreenWave(amp, freq, time, wait)
        int ms = I(2) > 0 ? time_ms(I(2)) : 0;
        scene_.screen.wave_amp = I(0);
        scene_.screen.wave_freq = I(1);
        scene_.screen.wave_speed = 4;
        scene_.screen.wave_ms = ms;
        return start_effect(Busy::Screen, 0, 2, ms, I(3) != 0, wait);
    }
    case 0x044: { // ScreenZoom(zoom%, cx, cy, easing, time, wait) — Parfait.exe case 0x44
        int ms = I(4) > 0 ? time_ms(I(4)) : 0;
        double z = I(0) > 0 ? I(0) / 100.0 : 1.0;
        scene_.screen.zoom_x = z;
        scene_.screen.zoom_y = z;
        scene_.screen.cx = I(1);
        scene_.screen.cy = I(2);
        scene_.screen.zoom_ms = ms;
        scene_.screen.zoom_easing = I(3);
        return start_effect(Busy::Zoom, 0, 0, ms, I(5) != 0, wait);
    }

    // --- Stands (0x045..0x04a) ---
    case 0x045: { // ShowStand(row=I(0), slot=I(1), slide=I(2), time=I(3), noWait=I(4))
        int row = I(0), slot = I(1);
        int ms = I(3) > 0 ? stand_ms(I(3)) : 0;
        scene_.stand_offsets.erase(slot);
        forget_stand_motion(slot);
        if (row < 0) {
            scene_.stands.erase(slot);
        } else {
            StandState st;
            st.row = row;
            st.slot = slot;
            st.fade_ms = ms;
            st.opacity = 1;
            st.slide_mode = I(2); // 0=fade, 1=left(-50), 2=right(+50) — NOT ImageEffect
            if (scene_.background_effect.flags & ImageEffect::InheritFlag)
                st.effect = scene_.background_effect;
            scene_.stands[slot] = st;
        }
        return start_effect(Busy::Stand, slot, 0, ms, I(4) == 0, wait);
    }
    case 0x046: { // HideStand(slot, effect, time, noWait)
        int slot = I(0), ms = I(2) > 0 ? stand_ms(I(2)) : 0;
        scene_.stand_hide_ms = ms;
        // Parfait.exe 0x425ab0: effect 1 / 2 slide the sprite 50 px left / right while it fades.
        if (ms > 0 && (I(1) == 1 || I(1) == 2)) scene_.stand_hide_slides[slot] = I(1);
        if (slot < 0) {
            scene_.stands.clear();
            scene_.stand_offsets.clear();
        } else {
            scene_.stands.erase(slot);
            scene_.stand_offsets.erase(slot);
            forget_stand_motion(slot);
        }
        return start_effect(Busy::Stand, slot, 0, ms, I(3) == 0, wait);
    }
    case 0x047: { // MoveStand(from, to, time, noWait)
        // Parfait.exe 0x425b40: the sprite itself glides from its place to the new slot's over
        // time × 3 / 5 frames (state 5) and is filed under the new slot.
        int from = I(0), to = I(1), ms = I(2) > 0 ? stand_ms(I(2)) : 0;
        auto it = scene_.stands.find(from);
        if (it != scene_.stands.end()) {
            StandState st = it->second;
            scene_.stands.erase(it);
            st.slot = to;
            st.fade_ms = 0;
            scene_.stands[to] = st;
            scene_.stand_swaps.push_back({from, to}); // the view goes with it
        }
        StandOffset off;
        if (auto oit = scene_.stand_offsets.find(from); oit != scene_.stand_offsets.end()) {
            off = oit->second;
            scene_.stand_offsets.erase(oit);
        }
        off.move_ms = ms;
        off.easing = 2;
        off.queued = false;
        scene_.stand_offsets[to] = off;
        return start_effect(Busy::Stand, to, 1, ms, I(3) == 0, wait);
    }
    case 0x048: // StandJump(slot, noWait)
    case 0x049: // StandNod(slot, noWait)
    case 0x04a: { // StandShake(slot, noWait)
        // Parfait.exe 0x426780 / 0x426790 / 0x4267a0: CStand states 6 / 7 / 8, the same per-frame
        // tables as Aozora's 0x09e-0x0a0 (0x461c94 jump, 0x461cd8 nod, 0x461d2c sideways; update
        // 0x42568a-0x4256e9); the script waits (0x80) unless noWait.
        if (!scene_.stands.count(I(0))) break;
        StandShake sh{I(0), 0, 0, 0, 16};
        sh.aozora_motion = id == 0x048 ? 6 : id == 0x049 ? 7 : 8;
        scene_.stand_shakes.push_back(sh);
        int ms = (id == 0x048 ? 16 : 20) * 1000 / 60;
        return start_effect(Busy::Stand, I(0), 2, ms, I(1) == 0, wait);
    }

    // --- Messages (0x04b..0x050) ---
    // Parfait.exe dispatcher 0x04b / 0x04c: the window object opens (0x41aa50) / closes and the
    // script waits for it (0x200 / 0x400), 12 steps out of 78 as Aozora's 0x0a2 / 0x0a3.
    case 0x04b: {
        if (scene_.window_visible) {
            if (wait_effects(Busy::Window, 0, 0, false, wait)) return true;
            break;
        }
        scene_.window_visible = true;
        scene_.window_plain = I(0) != 0;
        if (start_effect(Busy::Window, 0, 0, 12 * 1000 / 60, true, wait)) return true;
        break;
    }
    case 0x04c: {
        scene_.clear_message();
        if (!scene_.window_visible) break;
        scene_.window_visible = false;
        scene_.window_plain = false;
        busy_.erase(std::make_tuple(static_cast<int>(Busy::Window), 0, 0));
        if (start_effect(Busy::Window, 0, 1, 12 * 1000 / 60, true, wait)) return true;
        break;
    }
    case 0x04d: { // Message(char_id, face_row, name, text)
        if (scene_.autosave_at_message) {
            scene_.autosave_at_message = false;
            scene_.autosave = true;
        }
        int face_row = I(1);
        // Parfait.exe 0x41a11c: auto-update matching on-screen stand's expression to face_row.
        if (face_row >= 0 && stand_char_id) {
            int fch = stand_char_id(face_row);
            if (fch >= 0) {
                for (auto& [slot, st] : scene_.stands) {
                    if (st.row != face_row && stand_char_id(st.row) == fch) {
                        st.row = face_row;
                        st.fade_ms = 0;
                    }
                }
            }
        }
        return show_message(I(0), face_row, S(2), S(3), wait);
    }
    case 0x04e: return append_message(S(0), wait);
    case 0x04f: scene_.clear_message(); break;
    case 0x050: wait = {WaitKind::Click, 0}; return true;

    // --- Variables, flags, events & unlocks (0x051..0x05c) ---
    case 0x051: sys_vars_[I(0)] = I(1); break;
    case 0x052: {
        auto it = sys_vars_.find(I(0));
        r_[0] = it == sys_vars_.end() ? 0 : it->second;
        break;
    }
    case 0x053: global_.flags[I(0)] = I(1); break;
    case 0x054: r_[0] = read_global_flag(I(0)); break;
    case 0x055: global_.lists[0x166][I(0)] = 1; break; // UnlockReplay
    case 0x056: // SetCurrentEvent(id)
        sys_vars_[-1] = I(0);
        set_event_date(I(0));
        break;
    case 0x057: r_[0] = sys_vars_[-1]; break; // GetCurrentEvent
    case 0x058: { // GetEventDone(id)
        auto it = sys_vars_.find(-1000 - I(0));
        r_[0] = it == sys_vars_.end() ? 0 : it->second;
        break;
    }
    case 0x059: r_[0] = read_global_list(0x168, I(0)); break; // GetEventStatus(id)
    case 0x05a: r_[0] = (unlock_all || global_.seen_visuals.count(I(0))) ? 1 : 0; break; // GetVisualSeen
    case 0x05b: global_.lists[0x164][I(0)] = 1; break; // UnlockBgm
    case 0x05c: // CountCharEventsDone(char_id) (0x41e540)
        if (parfait_count_char_events) {
            r_[0] = parfait_count_char_events(I(0), [&](int ev) {
                auto it = sys_vars_.find(-1000 - ev);
                return it != sys_vars_.end() && it->second != 0;
            });
        }
        break;

    // --- Script jumps (0x05d..0x05f) ---
    case 0x05d: { // JumpFile(file, fn)
        const ScriptProgram* next = loader_(S(0));
        if (!next) { log("JumpFile: missing " + S(0)); return false; }
        auto it = next->functions.find(I(1));
        if (it == next->functions.end()) { log("JumpFile: missing func"); return false; }
        calls_.clear();
        enter(next);
        pc_ = it->second + 1;
        break;
    }
    case 0x05e: { // JumpEvent(ev) (0x41c78d)
        int ev = I(0);
        sys_vars_[-1] = ev;
        set_event_date(ev);
        sys_vars_[-1000 - ev] = 1;
        if (global_.lists[0x168][ev] != 3) global_.lists[0x168][ev] = 2;
        if (!event_entry) break;
        auto [file, fn] = event_entry(ev);
        const ScriptProgram* next = !file.empty() ? loader_(file) : nullptr;
        if (!next) { log("JumpEvent: missing row " + std::to_string(ev)); return false; }
        auto it = next->functions.find(fn);
        if (it == next->functions.end()) return false;
        calls_.clear();
        enter(next);
        pc_ = it->second + 1;
        break;
    }
    case 0x05f: { // JumpLocal(fn)
        auto it = prog.functions.find(I(0));
        if (it != prog.functions.end()) pc_ = it->second + 1;
        break;
    }

    // --- SE (0x060..0x065) ---
    case 0x060: { // PlaySe(name, vol, wait)
        scene_.pending_audio.push_back({AudioKind::Se, -1, true, S(0), n > 1 ? I(1) : 100, false, 0});
        // Parfait.exe dispatcher 0x060: with arg 2 the script waits for this sound alone.
        int ch = play_se(-1, S(0), false);
        if (I(2) != 0) return wait_effects(Busy::Se, ch, -1, false, wait);
        break;
    }
    case 0x061: { // PlaySeChannel(ch, name, vol)
        scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), n > 2 ? I(2) : 100, true, 0});
        scene_.pending_audio.back().if_idle = true; // only on an empty channel, as 0x062
        play_se(I(0), S(1), true);
        break;
    }
    case 0x062: { // PlaySeChannelFade(ch, name, fade, vol)
        scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), n > 3 ? I(3) : 100, true, I(2) > 0 ? time_ms(I(2)) : 0});
        // Parfait.exe dispatcher 0x062: the channel's object is made only when it has none
        // ([0xe9b6c8 + 4 ch]), as Aozora's 0x0bc.
        scene_.pending_audio.back().if_idle = true;
        play_se(I(0), S(1), true);
        break;
    }
    case 0x063: { // StopSe(ch, fade, wait)
        int fade = I(1) > 0 ? time_ms(I(1)) : 0;
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 0, false, fade});
        VmWait ignore;
        wait_effects(Busy::Se, I(0), -1, true, ignore);
        return start_effect(Busy::Se, I(0), 1, fade, I(2) != 0, wait);
    }
    case 0x064: // FadeSeVolume(ch, fade, vol)
        scene_.pending_audio.push_back({AudioKind::SeVolume, I(0), true, "", I(2), false, I(1) > 0 ? time_ms(I(1)) : 0});
        break;
    case 0x065: { // StopSeNow(ch)
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 0, false, 0});
        // Parfait.exe dispatcher 0x065: -1 closes the sounds that have no channel (+0x1c < 0)
        // only; the numbered channels go on.
        scene_.pending_audio.back().auto_only = true;
        VmWait ignore;
        wait_effects(Busy::Se, I(0), -1, true, ignore);
        break;
    }

    // --- BGM (0x066..0x072) ---
    case 0x066:
    case 0x067: { // PlayBgm(row, vol, ?) / Bgm2
        int row = I(0);
        global_.lists[0x164][row] = 1;
        if (id == 0x066) {
            scene_.pending_audio.push_back({AudioKind::Bgm, row, true, "", n > 1 ? I(1) : 100, true, 0});
            bgm_started_ = now();
            bgm_wait_position_ = 0;
        } else {
            scene_.pending_audio.push_back({AudioKind::Bgm2, row, true, "", n > 1 ? I(1) : 100, true, 0});
        }
        break;
    }
    case 0x068:
    case 0x069: { // PlayBgmFade(row, fade, vol, ?, ?) / Bgm2
        int row = I(0), fade = I(1) > 0 ? time_ms(I(1)) : 0;
        global_.lists[0x164][row] = 1;
        if (id == 0x068) {
            scene_.pending_audio.push_back({AudioKind::Bgm, row, true, "", n > 2 ? I(2) : 100, true, fade});
            bgm_started_ = now();
            bgm_wait_position_ = 0;
        } else {
            scene_.pending_audio.push_back({AudioKind::Bgm2, row, true, "", n > 2 ? I(2) : 100, true, fade});
        }
        break;
    }
    case 0x06a:
    case 0x06b: { // StopBgm(fade, wait) / Bgm2
        int fade = I(0) > 0 ? time_ms(I(0)) : 0;
        scene_.pending_audio.push_back({id == 0x06a ? AudioKind::Bgm : AudioKind::Bgm2, 0, false, "", 0, false, fade});
        return start_effect(Busy::Bgm, id == 0x06a ? 0 : 1, 0, fade, I(1) != 0, wait);
    }
    case 0x06c:
    case 0x06d: { // FadeBgmVolume(fade, vol) / Bgm2
        scene_.pending_audio.push_back({id == 0x06c ? AudioKind::BgmVolume : AudioKind::Bgm2Volume, 0, true, "", I(1), false, I(0) > 0 ? time_ms(I(0)) : 0});
        break;
    }
    case 0x06e: // StopBgmNow
    case 0x06f: // StopBgm2Now
        scene_.pending_audio.push_back({id == 0x06e ? AudioKind::Bgm : AudioKind::Bgm2, 0, false, "", 0, false, 0});
        break;
    case 0x070: // RestartBgm
    case 0x071: // RestartBgm2
        // Parfait.exe dispatcher 0x070 / 0x071: 0x408490 / 0x4084a0 call the BGM / BGM2 object's
        // 0x4055d0, i.e. CWave +0x14 (0x430000): stop, then play again from position 0. Not a
        // pause (that is +0x10, 0x42ffa0, used only by the panic screen).
        scene_.pending_audio.push_back({id == 0x070 ? AudioKind::Bgm : AudioKind::Bgm2, 0, true, "", 0, false, 0});
        scene_.pending_audio.back().restart = true;
        break;
    case 0x072: { // WaitBgm(ms)
        // Parfait.exe dispatcher 0x072: a positive time adds to the last target (+0x48, reset
        // by PlayBgm) and waits for the BGM to reach it (state 0x1000); 0 or less waits for the
        // BGM object to be gone (its fade-out).
        int pos = I(0);
        if (pos <= 0) {
            bgm_wait_position_ = -1;
            if (wait_effects(Busy::Bgm, 0, 0, false, wait)) return true;
            break;
        }
        bgm_wait_position_ = std::max(0, bgm_wait_position_) + pos;
        int64_t left = bgm_started_ + bgm_wait_position_ - now();
        if (left > 0) { wait = {WaitKind::Time, static_cast<int>(left)}; return true; }
        break;
    }

    default:
        ++unhandled_[id];
        log("unhandled parfait builtin 0x" + hex(id) + " (" + std::to_string(n) + " args)");
        break;
    }
    return false;
}

} // namespace nexas
