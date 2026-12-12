#include "script_vm.h"
#include "script_vm_shared.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace nexas {

static constexpr int StepsPerSlice = 500000;

int time_ms(int value) { return frames_of(value) * 1000 / 60; }

// The exe turns the time into frames (units × 3 / 5, 1 for 1) and multiplies them by
// (32 - speed) / 16: [0x632abc] in the transition classes (0x4539b0, 0x494730-0x498900), [0x632ac0]
// in the stand builtins 0x120-0x13a (0x44b1e0-0x44d970) but not 0x130, 0x131 or 0x13b.
static int scaled_ms(int value, int speed) {
    return frames_of(value) * (32 - std::clamp(speed, 0, 32)) / 16 * 1000 / 60; // frames, then × (32 - speed) / 16
}
int ScriptVm::screen_ms(int value) const {
    if (generation == Generation::Parfait) return (value * 3 / 5) * 1000 / 60; // Parfait: plain (t*3)/5, no speed scale
    return scaled_ms(value, screen_effect_speed);
}
int ScriptVm::stand_ms(int value) const {
    if (generation == Generation::Parfait) return (value * 3 / 5) * 1000 / 60; // Parfait 0x45/0x46/0x47
    return scaled_ms(value, stand_effect_speed);
}

// 0x454c70 = 1: マジこい！'s stands change at once (no fade, slide or glide) when there is no
// background object ([0x64110c], set by 0x436110) or it has not run its update yet (+0x660,
// 0x423bb0), after a closing transition has ended (0x57ee49, set by the fades' destructors), or
// while the screen darken (0x0f1, CMain +0x14c = 1) is at 0 or the white (0x0f2, = 2) at 100.
// The player looks at the darken / white targets, not their counters.
bool ScriptVm::stands_still() const {
    return scene_.background_row < 0 || !scene_.background_drawn || scene_.screen_covered ||
           scene_.screen.darken <= 0 || scene_.screen.white >= 1;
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
        if (generation == Generation::Parfait) {
            // Parfait CDecode_JumpToBlock_0040b5b0: forward-only from pc + 1, matching label or (label | 0xffff).
            for (int i = pc + 1; i < n; ++i)
                if (prog.ops[i] == op::Label && (prog.operands[i] == label || prog.operands[i] == (label | 0xffffu))) {
                    target = i;
                    break;
                }
        } else {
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
        scene_.pending_audio.push_back({AudioKind::Voice, 0, true, message.voice, message.voice_volume, false, 0});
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
    // Aozora (0x430560): @h<SUFFIX> swaps matching speaker's stand & face.
    // Parfait (0x427080:571-619): deferred per segment in Game::apply_face_changes (only apply at==0 here if no hold).
    if (generation == Generation::Aozora && !message.face_suffix.empty() && stand_by_suffix) {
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
        scene_.pending_audio.push_back({AudioKind::Voice, 0, true, message.voice, message.voice_volume, false, 0});

    scene_.face_file = message.face;
    if (generation == Generation::Aozora && !message.face_suffix.empty() && stand_by_suffix) {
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

} // namespace nexas
