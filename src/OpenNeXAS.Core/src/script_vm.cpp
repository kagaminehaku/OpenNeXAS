#include "script_vm.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace nexas {

static constexpr int StepsPerSlice = 500000;

int time_ms(int value) {
    int units = value & 0xffff;
    return units == 1 ? 16 : units * 10;
}

// The exe turns the time into frames (units × 3 / 5, 1 for 1) and multiplies them by
// (32 - speed) / 16: [0x632abc] in the transition classes (0x4539b0, 0x494730-0x498900), [0x632ac0]
// in the stand builtins 0x120-0x13a (0x44b1e0-0x44d970) but not 0x130, 0x131 or 0x13b.
static int scaled_ms(int value, int speed) { return time_ms(value) * (32 - std::clamp(speed, 0, 32)) / 16; }
int ScriptVm::screen_ms(int value) const { return scaled_ms(value, screen_effect_speed); }
int ScriptVm::stand_ms(int value) const { return scaled_ms(value, stand_effect_speed); }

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
    auto params = program->function_params.find(function);
    if (params != program->function_params.end())
        for (size_t i = 0; i < params->second.size() && first_arg + i < args.size(); ++i)
            (*vars_)[params->second[i]] = args[first_arg + i].value;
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
void ScriptVm::play_se(int channel, const std::string& name, bool loop) {
    static int auto_channel = 0;
    int target = channel >= 0 ? channel : 1000 + (auto_channel++ % 8);
    int ms = loop ? 1 << 30 : (se_length ? se_length(name) : -1);
    VmWait ignore;
    wait_effects(Busy::Se, target, -1, true, ignore);
    if (ms > 0) start_effect(Busy::Se, target, 0, ms, false, ignore);
}

// Returns true when the script has to wait (wait is filled in).
bool ScriptVm::call_builtin(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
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
        layer.put_x = layer.x;
        layer.put_y = layer.y;
        layer.effect = effect_args(5);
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
        layer.put_x = layer.x;
        layer.put_y = layer.y;
        scene_.images[I(0)] = layer;
        break;
    }
    // A second opacity swinging between two values (sprite 0x478600); the script does not wait.
    // With `queued` set the exe starts it after the sprite's queued actions (0x479320); every
    // call in マジこい！ has it 0.
    case builtin::PulseLayer:
    case builtin::PulseStand: {
        Pulse* p = nullptr;
        if (id == builtin::PulseLayer) {
            if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) p = &it->second.pulse;
        } else if (auto it = scene_.stands.find(I(0)); it != scene_.stands.end()) {
            p = &it->second.pulse;
        }
        if (p) {
            int serial = p->serial + 1;
            *p = Pulse{I(2) / 100.0, I(3) / 100.0, I(1) > 0 ? time_ms(I(1)) : 0, serial};
        }
        break;
    }
    case builtin::SetLayerFlags:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) it->second.flags = I(1);
        break;
    // Where the layer was put (record +0x98 / +0x9c, set by 0x044 / 0x045); 0 for no layer.
    case builtin::GetLayerX:
    case builtin::GetLayerY:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end())
            r_[0] = id == builtin::GetLayerX ? it->second.put_x : it->second.put_y;
        break;
    // Object groups are made by 0x090, which マジこい！'s scripts never call: none to delete.
    case builtin::DeleteObjectGroup:
        break;
    case builtin::SetSpmFrame: {
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) it->second.frame = I(1);
        break;
    }
    // Layer animations (layer, time, …, wait): the exe waits (0x200000 + type) when the last
    // argument is set; 0x06e/0x073/0x074/0x07e wait for them later.
    case builtin::FadeLayer: {
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            it->second.opacity = std::clamp(I(3), 0, 100) / 100.0;
            it->second.fade_ms = time_ms(I(1));
            it->second.fade_easing = fade_easing(I(1));
            it->second.blit = fade_blit(I(2));
        }
        if (start_effect(Busy::Layer, I(0), 0x10, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    }
    case builtin::MoveLayer: {
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            it->second.x = I(2);
            it->second.y = I(3);
            it->second.move_ms = time_ms(I(1));
        }
        if (start_effect(Busy::Layer, I(0), 1, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    }
    case builtin::RotateLayer:
    case builtin::SpinLayer: {
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            it->second.angle = (id == builtin::SpinLayer ? it->second.angle : 0) + I(2);
            it->second.rotate_ms = time_ms(I(1));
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
        }
        if (start_effect(Busy::Layer, I(0), 8, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    }
    case builtin::ShakeLayer: {
        int ms = I(1) == 0 ? 0 : time_ms(I(1)); // time 0 shakes until stopped
        scene_.layer_shakes.push_back({I(0), ms, I(2), I(3), std::max(16, time_ms(I(4)))});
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
        scene_.curtain_closed = closes;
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
    case builtin::ScreenShake:
    case builtin::ScreenShake0f8: {
        int ms = time_ms(I(0));
        scene_.screen_shake = ScreenShake{ms, I(1), I(2), std::max(16, time_ms(I(3)))};
        if (start_effect(Busy::Screen, 0, id == builtin::ScreenShake ? 2 : 5, ms, I(4) != 0, wait)) return true;
        break;
    }
    // The background sprite (made again by every 0x0ae, so a new background is not zoomed):
    // zoom around (cx, cy) (-999999 = the middle).
    case builtin::BackgroundZoom: {
        ScreenView& v = scene_.screen;
        v.bg_zoom_x = I(1) / 100.0;
        v.bg_zoom_y = I(2) / 100.0;
        v.bg_cx = I(3) == -999999 ? 400 : I(3);
        v.bg_cy = I(4) == -999999 ? 300 : I(4);
        v.bg_zoom_ms = time_ms(I(0));
        if (start_effect(Busy::Zoom, 0, 1, v.bg_zoom_ms, I(5) != 0, wait)) return true;
        break;
    }
    case builtin::ClearBackground:
        scene_.background_row = -1;
        break;
    // The whole picture: zoom around (cx, cy), 3D turn, offset.
    case builtin::ScreenZoom0ff: {
        ScreenView& v = scene_.screen;
        v.zoom_x = I(1) / 100.0;
        v.zoom_y = I(2) / 100.0;
        v.cx = I(3) == -999999 ? 400 : I(3);
        v.cy = I(4) == -999999 ? 300 : I(4);
        v.zoom_ms = time_ms(I(0));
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
        if (start_effect(Busy::Screen, 0, 0x10, time_ms(I(0)), I(3) != 0, wait)) return true;
        break;
    case builtin::ScreenWhite: {
        // exe 0x443560: screen effect type 2 at value % (counter +0x150, × 256 / 100); a picture
        // under the curtain (background row 0x632280 ≥ 0) opens it (0x6311b8 = 0).
        if (scene_.background_row >= 0) scene_.curtain_closed = false;
        scene_.screen.white = std::max(0, I(1)) / 100.0;
        scene_.screen.white_ms = time_ms(I(0));
        scene_.screen.white_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0; // bits (0x4435fe)
        if (start_effect(Busy::Screen, 0, 1, time_ms(I(0)), n > 0 && I(n - 1) != 0, wait)) return true;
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
    // Not drawn yet: only their time.
    case builtin::ScreenEffect102: {
        int type = 0xf;
        if (start_effect(Busy::Screen, 0, type, time_ms(I(0)), n > 0 && I(n - 1) != 0, wait)) return true;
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

    case builtin::ScaleLayer2: { // (layer, time, sx0%, sy0%, sx%, sy%, ?): always from 100% in マジこい！
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            it->second.scale_x = I(4) / 100.0;
            it->second.scale_y = I(5) / 100.0;
            it->second.scale_ms = time_ms(I(1));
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
            it->second.scale_x = I(2) / 100.0;
            it->second.scale_y = I(3) / 100.0;
            it->second.scale_ms = time_ms(I(1));
        }
        if (start_effect(Busy::Layer, I(0), 5, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    }
    case builtin::RemoveImage:
    case builtin::RemoveImage2:
        if (I(0) < 0) {
            log("remove all layers (0x" + hex(id) + ")");
            scene_.images.clear();
            scene_.buttons.clear();
        } else {
            scene_.images.erase(I(0));
            scene_.buttons.erase(I(0));
        }
        break;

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
        if (!scene_.choices.empty()) { wait = {WaitKind::Choice, I(2) > 0 ? time_ms(I(2)) : 0}; return true; }
        break;

    case builtin::Background:
        scene_.background_row = I(0);
        // a new background sprite: not zoomed (0x0b0)
        scene_.screen.bg_zoom_x = scene_.screen.bg_zoom_y = 1;
        scene_.screen.bg_zoom_ms = 0;
        scene_.screen.bg_blit = 0; // and drawn as it is (0x4500e1)
        scene_.screen.bg_value = 1;
        scene_.screen.bg_value_ms = 0;
        scene_.background_effect = effect_args(1);
        global_.seen_visuals.insert(I(0));
        log("bg " + std::to_string(I(0)));
        break;
    case builtin::ShowStand:
    case builtin::ShowStandEx: {
        bool ex = id == builtin::ShowStandEx;
        int slot = I(0);
        int ms = stand_ms(ex ? I(6) : I(3));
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
        // A stand without an effect takes the background's when it carries 0x40000 (0x422779).
        if (effect.flags == 0 && (scene_.background_effect.flags & ImageEffect::InheritFlag) != 0)
            effect = scene_.background_effect;
        scene_.stands[slot] = StandState{I(1), slot, ms, 1.0, effect};
        scene_.stands[slot].depth = depth;
        if (start_effect(Busy::Stand, slot, 0, ms, !no_wait, wait)) return true;
        break;
    }
    case builtin::HideStand: {
        int ms = stand_ms(I(2));
        if (I(0) < 0) scene_.stands.clear();
        else scene_.stands.erase(I(0));
        forget_stand_motion(I(0));
        scene_.stand_hide_ms = ms;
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
        scene_.stand_offsets[I(0)] = StandOffset{I(2), I(3), ms, (timing >> 16) & 0xffff};
        if (start_effect(Busy::Stand, I(0), 1, ms, I(4) != 0, wait)) return true;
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
        scene_.stand_turns[I(0)] = t;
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
        scene_.stand_shakes.push_back({I(0), I(1) == 0 ? 0 : time_ms(I(1)), I(2), I(3), std::max(16, time_ms(I(4)))});
        // time 0 shakes until stopped: nothing to wait for
        if (start_effect(Busy::Stand, I(0), 8, I(1) == 0 ? 0 : time_ms(I(1)), n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    case builtin::FadeStand: { // the stand version of 0x064
        auto it = scene_.stands.find(I(0));
        if (it != scene_.stands.end()) {
            it->second.opacity = std::clamp(I(3), 0, 100) / 100.0;
            it->second.alpha_ms = stand_ms(I(1));
            it->second.alpha_easing = fade_easing(I(1));
            it->second.blit = fade_blit(I(2));
        }
        if (start_effect(Busy::Stand, I(0), 0xe, stand_ms(I(1)), I(5) != 0, wait)) return true;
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
        auto it = scene_.stands.find(I(0));
        if (it != scene_.stands.end()) {
            StandState moved = it->second;
            scene_.stands.erase(it);
            moved.slot = I(1);
            scene_.stands[I(1)] = moved;
            // the sprite keeps its rotation and turn in the new slot
            forget_stand_motion(I(1));
            if (auto r = scene_.stand_rotations.find(I(0)); r != scene_.stand_rotations.end()) {
                scene_.stand_rotations[I(1)] = r->second;
                scene_.stand_rotations.erase(r);
            }
            if (auto t = scene_.stand_turns.find(I(0)); t != scene_.stand_turns.end()) {
                scene_.stand_turns[I(1)] = t->second;
                scene_.stand_turns.erase(t);
            }
        }
        break;
    }
    case builtin::EraseStand: // at once, no fade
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
        return show_message(I(1), S(2), S(3), wait);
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
        const auto& list = global_.lists[static_cast<int>(id) - 1];
        auto it = list.find(I(0));
        r_[0] = it == list.end() ? 0 : it->second;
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
    // A skip key press jumping to a function: every call in マジこい！ is (-1, 1), which never
    // jumps (exe 0x425d1d). While it is set (0x6311b9) skip and Ctrl do not fast-forward.
    case builtin::SetSkipJump: scene_.skip_jump = true; break;
    case builtin::ClearSkipJump: scene_.skip_jump = false; break;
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
        auto it = global_.flags.find(I(0));
        r_[0] = it == global_.flags.end() ? 0 : it->second;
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

    case builtin::PlaySe:
        scene_.pending_audio.push_back({AudioKind::Se, -1, true, S(0), I(1), I(4) != 0, 0});
        play_se(-1, S(0), I(4) != 0);
        break;
    case builtin::PlaySeChannel:
        scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), I(2), I(5) != 0, 0});
        play_se(I(0), S(1), I(5) != 0);
        break;
    case builtin::PlaySeChannelEx: // (channel, name, volume, ?, ?, ?, ?, loop)
        scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), I(2), I(7) != 0, 0});
        play_se(I(0), S(1), I(7) != 0);
        break;
    case builtin::StopSe: { // (channel, fade, 0): fade in 1/100 s (exe 0x4204d0)
        int fade = I(1) > 0 ? time_ms(I(1)) : 0;
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 100, false, fade});
        VmWait ignore;
        wait_effects(Busy::Se, I(0), -1, true, ignore);
        start_effect(Busy::Se, I(0) < 0 ? 0 : I(0), 0, fade, false, ignore);
        break;
    }
    case builtin::PlayBgm: // (Bgm.dat row, fade, volume, ...): fade in 1/100 s as 0x182 / 0x184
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
bool ScriptVm::show_message(int face_row, const std::string& name, const std::string& text, VmWait& wait) {
    // A message is identified by its file and the statement number (op 29) before it.
    scene_.message_was_read = !global_.read_lines.insert(program_->name + ":" + std::to_string(last_line_)).second ||
                              scene_.all_text_read;

    MessageText message = MessageText::parse(text);
    if (!message.voice.empty())
        scene_.pending_audio.push_back({AudioKind::Voice, 0, true, message.voice, 100, false, 0});

    // A message does not open the window: without one the exe draws the text alone (0x43ab88).
    scene_.speaker = name;
    scene_.face_row = face_row;
    scene_.face_file = message.face;
    scene_.add_history({name, utf32_to_utf8(message.text), message.voice, message.sizes});
    scene_.message = std::move(message);
    ++scene_.message_serial;
    return message_wait(scene_.message, wait);
}

// 0x15a: appended to the shown message and to its backlog line (strcat at 0x445975).
bool ScriptVm::append_message(const std::string& text, VmWait& wait) {
    scene_.message_was_read = !global_.read_lines.insert(program_->name + ":" + std::to_string(last_line_)).second;

    MessageText message = scene_.message.append(text);
    if (!message.voice.empty())
        scene_.pending_audio.push_back({AudioKind::Voice, 0, true, message.voice, 100, false, 0});

    scene_.face_file = message.face;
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
