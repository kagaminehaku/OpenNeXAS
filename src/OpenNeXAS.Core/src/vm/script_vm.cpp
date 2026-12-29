#include "script_vm.h"
#include "vm/script_vm_shared.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace nexas {

static constexpr int StepsPerSlice = 500000;

bool ScriptVm::has_string_vm() const {
    return string_scripts || generation == Generation::MajikoiS || generation == Generation::MajikoiA;
}

int time_ms(int value) { return frames_of(value) * 1000 / 60; }

// The exe turns the time into frames (units × 3 / 5, 1 for 1) and multiplies them by
// (32 - speed) / 16: [0x632abc] in the transition classes (0x4539b0, 0x494730-0x498900), [0x632ac0]
// in the stand builtins 0x120-0x13a (0x44b1e0-0x44d970) but not 0x130, 0x131 or 0x13b.
static int scaled_ms(int value, int speed) {
    return frames_of(value) * (32 - std::clamp(speed, 0, 32)) / 16 * 1000 / 60; // frames, then × (32 - speed) / 16
}
int ScriptVm::screen_ms(int value) const {
    // Parfait (0x416db0..) & Aozora (0x40ee1b..): plain ((value & 0xffff) * 3 / 5) frames, no 0..32 speed scaling.
    if (generation == Generation::Parfait || generation == Generation::Aozora)
        return ((value & 0xffff) * 3 / 5) * 1000 / 60;
    return scaled_ms(value, screen_effect_speed);
}
int ScriptVm::stand_ms(int value) const {
    // Parfait (0x45/0x46/0x47) & Aozora (0x09b/0x09c/0x09d/0x0a1): plain ((value & 0xffff) * 3 / 5) frames.
    if (generation == Generation::Parfait || generation == Generation::Aozora)
        return ((value & 0xffff) * 3 / 5) * 1000 / 60;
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

// The calls that stay after a jump to another file; one made in a callback ends the callback.
std::vector<ScriptVm::Frame> ScriptVm::calls_after_jump() const {
    if (!jumps_keep_calls) return {};
    std::vector<Frame> kept = calls_;
    if (callback_depth_ > 0 && static_cast<int>(kept.size()) >= callback_depth_) kept.resize(callback_depth_ - 1);
    return kept;
}

bool ScriptVm::start(const std::string& file, int function) {
    const ScriptProgram* program = loader_(file);
    if (!program) return false;
    auto it = program->functions.find(function);
    if (it == program->functions.end()) return false;

    calls_.clear();
    user_calls_.clear();
    expr_stack_.clear();
    args_.clear();
    if (has_string_vm()) {
        // EXE 0x58ef70 -> 0x55c1c0 -> 0x4e67e0: CScript::Load clears local int_vars/str_vars
        // and re-runs init_codes for the newly loaded file.
        dyn_strings_.clear();
        vars_by_program_.erase(program);
        str_vars_by_program_.erase(program);
        initialized_programs_.erase(program);
    }
    enter(program);
    pc_ = it->second + 1;
    ended_ = false;
    return true;
}

bool ScriptVm::start_with_args(const std::string& file, int function, const std::vector<int>& args) {
    busy_.clear();
    bgm_started_ = 0;
    bgm_wait_position_ = 0;
    current_bgm_row_ = current_bgm2_row_ = -1;
    if (!start(file, function)) return false;
    bind_parameters(function, args);
    return true;
}

// EXE A-1 0x4a9044 -> 0x58eec0: bind top-level entry parameters (99999 falls back to trailer defaults).
void ScriptVm::bind_parameters(int function, const std::vector<int>& args) {
    auto params = program_->function_params.find(function);
    auto defs = program_->function_defaults.find(function);
    if (params != program_->function_params.end()) {
        for (size_t i = 0; i < params->second.size(); ++i) {
            int val = i < args.size() ? args[i] : 99999;
            if (val == 99999 && defs != program_->function_defaults.end() && i < defs->second.size())
                val = defs->second[i];
            (*vars_)[params->second[i]] = val;
        }
    }
}

void ScriptVm::reset_state() {
    vars_by_program_.clear();
    no_program_vars_.clear();
    vars_ = &no_program_vars_;
    str_vars_by_program_.clear();
    no_program_str_vars_.clear();
    str_vars_ = &no_program_str_vars_;
    global_int_vars_.clear();
    global_str_vars_.clear();
    dyn_strings_.clear();
    user_calls_.clear();
    initialized_programs_.clear();
    sys_vars_.clear();
    script_objects_.clear();
    std::fill(std::begin(r_), std::end(r_), 0);
    calls_.clear();
    expr_stack_.clear();
    args_.clear();
    busy_.clear();
    bgm_started_ = 0;
    bgm_wait_position_ = 0;
    current_bgm_row_ = current_bgm2_row_ = -1;
    ended_ = true;
    parfait_choice_ = ParfaitChoice::None;
    parfait_pending_menu_ = -1;
}

bool ScriptVm::jump_to_function(int function) {
    if (!program_) return false;
    auto it = program_->functions.find(function);
    if (it == program_->functions.end()) return false;
    calls_.clear();
    user_calls_.clear();
    expr_stack_.clear();
    args_.clear();
    pc_ = it->second + 1;
    ended_ = false;
    return true;
}

void ScriptVm::resume(int result) {
    r_[0] = result;
    if (generation == Generation::Aozora) {
        sys_vars_[result_sys_var] = result;
    } else if (generation == Generation::Parfait) {
        ParfaitChoice mode = parfait_choice_;
        parfait_choice_ = ParfaitChoice::None;
        if (mode == ParfaitChoice::MapEvent) {
            // Normal day event select (Parfait.exe 0x423ae0:1236-1242): store selected slot event id,
            // mark done, and set status 2 (or 3 if substituted display_event != slot_event) unless already 2.
            int status = 2;
            for (const auto& ms : scene_.parfait_map_slots) {
                if (ms.slot_event == result && ms.display_event >= 0 && ms.display_event != ms.slot_event) {
                    status = 3;
                    break;
                }
            }
            sys_vars_[-1] = result;
            sys_vars_[-1000 - result] = 1;
            if (global_.lists[0x168][result] != 2) global_.lists[0x168][result] = status;
        } else {
            sys_vars_[result_sys_var] = result;
        }
        scene_.in_select_map = false;
        scene_.parfait_map_slots.clear();
    }
}

VmSnapshot ScriptVm::capture() const {
    VmSnapshot s;
    s.program = program_ ? program_->name : "";
    s.pc = pc_;
    for (const auto& f : calls_) s.calls.push_back({f.program->name, f.pc, f.marked});
    s.expr_stack = expr_stack_;
    std::copy(std::begin(r_), std::end(r_), s.registers);
    for (const auto& [program, vars] : vars_by_program_)
        s.vars[program->name] = std::map<int, int>(vars.begin(), vars.end());
    for (const auto& [program, svars] : str_vars_by_program_)
        if (!svars.empty())
            s.str_vars[program->name] = std::map<int, std::string>(svars.begin(), svars.end());
    s.global_int_vars.insert(global_int_vars_.begin(), global_int_vars_.end());
    s.global_str_vars.insert(global_str_vars_.begin(), global_str_vars_.end());
    for (const ScriptProgram* p : initialized_programs_)
        if (p) s.initialized_programs.push_back(p->name);
    std::sort(s.initialized_programs.begin(), s.initialized_programs.end());
    for (const auto& uf : user_calls_) {
        if (!uf.owner) continue;
        UserFrameSnapshot us;
        us.owner = uf.owner->name;
        us.uid = uf.uid;
        us.pc = uf.pc;
        us.int_vars.insert(uf.int_vars.begin(), uf.int_vars.end());
        us.str_vars.insert(uf.str_vars.begin(), uf.str_vars.end());
        s.user_calls.push_back(std::move(us));
    }
    for (const auto& [slot, object] : script_objects_) {
        ScriptObjectSnapshot o{slot, object.program->name, object.update, object.finish, {}};
        for (const auto& [program, vars] : object.vars) o.vars[program->name] = std::map<int, int>(vars.begin(), vars.end());
        s.objects.push_back(std::move(o));
    }
    s.sys_vars = sys_vars_;
    s.last_line = last_line_;
    s.parfait_choice = static_cast<int>(parfait_choice_);
    return s;
}

bool ScriptVm::restore(const VmSnapshot& s) {
    auto valid_pc = [](const ScriptProgram* p, int pc) {
        return p && !p->ops.empty() && pc >= 0 && pc < static_cast<int>(p->ops.size());
    };
    const ScriptProgram* program = loader_(s.program);
    if (!valid_pc(program, s.pc)) return false;

    // Check every program, execution position and user frame before touching live state:
    // a rejected snapshot must leave the current variables and call stack intact.
    std::vector<Frame> frames;
    frames.reserve(s.calls.size());
    for (const auto& f : s.calls) {
        const ScriptProgram* p = loader_(f.program);
        if (!valid_pc(p, f.pc)) return false;
        frames.push_back({p, f.pc, f.marked});
    }

    std::vector<std::pair<const ScriptProgram*, std::unordered_map<int, int>>> restored_vars;
    restored_vars.reserve(s.vars.size());
    for (const auto& [name, vars] : s.vars)
        if (const ScriptProgram* p = loader_(name))
            restored_vars.emplace_back(p, std::unordered_map<int, int>(vars.begin(), vars.end()));

    std::vector<std::pair<const ScriptProgram*, std::unordered_map<int, std::string>>> restored_str_vars;
    restored_str_vars.reserve(s.str_vars.size());
    for (const auto& [name, svars] : s.str_vars)
        if (const ScriptProgram* p = loader_(name))
            restored_str_vars.emplace_back(p, std::unordered_map<int, std::string>(svars.begin(), svars.end()));

    std::unordered_set<const ScriptProgram*> restored_initialized;
    for (const auto& name : s.initialized_programs)
        if (const ScriptProgram* p = loader_(name))
            restored_initialized.insert(p);
    // Any program already present in restored vars/str_vars must not re-run init_codes on enter().
    for (const auto& [p, _] : restored_vars) restored_initialized.insert(p);
    for (const auto& [p, _] : restored_str_vars) restored_initialized.insert(p);
    restored_initialized.insert(program);

    std::vector<UserFrame> restored_user_calls;
    restored_user_calls.reserve(s.user_calls.size());
    for (const auto& us : s.user_calls) {
        const ScriptProgram* owner = loader_(us.owner);
        if (!owner) return false;
        auto uit = owner->user_functions.find(us.uid);
        if (uit == owner->user_functions.end() || !uit->second) return false;
        const ScriptProgram* user_program = uit->second.get();
        if (!valid_pc(user_program, us.pc)) return false;
        UserFrame uf;
        uf.owner = owner;
        uf.uid = us.uid;
        uf.program = user_program;
        uf.pc = us.pc;
        uf.int_vars.insert(us.int_vars.begin(), us.int_vars.end());
        uf.str_vars.insert(us.str_vars.begin(), us.str_vars.end());
        restored_user_calls.push_back(std::move(uf));
    }

    // Commit: nothing below can reject the snapshot.
    vars_by_program_.clear();
    for (auto& [p, vars] : restored_vars) vars_by_program_[p] = std::move(vars);
    str_vars_by_program_.clear();
    for (auto& [p, svars] : restored_str_vars) str_vars_by_program_[p] = std::move(svars);
    global_int_vars_.clear();
    global_int_vars_.insert(s.global_int_vars.begin(), s.global_int_vars.end());
    global_str_vars_.clear();
    global_str_vars_.insert(s.global_str_vars.begin(), s.global_str_vars.end());
    initialized_programs_ = std::move(restored_initialized);
    user_calls_ = std::move(restored_user_calls);
    script_objects_.clear();
    for (const auto& o : s.objects) {
        const ScriptProgram* p = loader_(o.program);
        if (!p) continue;
        ScriptObject object{p, o.update, o.finish, ++script_object_serial_, {}};
        for (const auto& [name, vars] : o.vars)
            if (const ScriptProgram* of = loader_(name)) object.vars[of] = std::unordered_map<int, int>(vars.begin(), vars.end());
        script_objects_[o.slot] = std::move(object);
    }
    sys_vars_ = s.sys_vars;
    calls_ = std::move(frames);
    expr_stack_ = s.expr_stack;
    args_.clear();
    dyn_strings_.clear();
    std::copy(std::begin(s.registers), std::end(s.registers), r_);
    last_line_ = s.last_line;
    parfait_choice_ = static_cast<ParfaitChoice>(s.parfait_choice);
    enter(program);
    pc_ = s.pc;
    ended_ = false;
    return true;
}

void ScriptVm::enter(const ScriptProgram* program) {
    program_ = program;
    vars_ = &vars_by_program_[program];
    if (has_string_vm()) {
        str_vars_ = &str_vars_by_program_[program];
        if (program && !program->init_ops.empty() && initialized_programs_.insert(program).second)
            run_init_codes(program);
    }
}

// EXE 0x4e67e0:1272-1286 (Majikoi S): CScript::Load runs init_codes through the VM switch
// before main_codes start (observed opcodes: {0, 4, 6, 8, 9, 11, 14, 29, 46}, plus string/indirect ops).
void ScriptVm::run_init_codes(const ScriptProgram* program) {
    int r[4] = {};
    std::vector<int> st;
    for (size_t i = 0; i < program->init_ops.size(); ++i) {
        uint32_t op = program->init_ops[i];
        int v = static_cast<int>(program->init_operands[i]);
        switch (op) {
        case op::LoadImm: r[0] = v; break;
        case op::Push: st.push_back(r[v & 3]); break;
        case op::Pop:
            if (!st.empty()) { r[v & 3] = st.back(); st.pop_back(); }
            break;
        case op::LoadVar: r[v & 3] = get_var(r[v & 3]); break;
        case op::Add:
            if (v == 1) r[0] = alloc_str(resolve_str(*program, r[1]) + resolve_str(*program, r[0]));
            else r[0] = r[1] + r[0];
            break;
        case op::Sub: r[0] = r[1] - r[0]; break;
        case op::Mul: r[0] = r[1] * r[0]; break;
        case op::Shl: r[0] = static_cast<int>(static_cast<uint32_t>(r[1]) << (r[0] & 31)); break;
        case op::StoreVar: {
            int idx = v, val = r[0];
            if (v == -1) { idx = r[0]; val = r[1]; }
            if (idx < 0) str_var_ref(idx) = resolve_str(*program, val);
            else int_var_ref(idx) = val;
            break;
        }
        default: break;
        }
    }
}

// Majikoi S string handle resolution (EXE 0x4e4bd0 / 0x4e4750 / 0x4e4910):
// - 0xA0000000..0xBFFFFFFF: temp/dynamic string pool (EXE uses negative ring slots -1..-3 at tail of str_vars)
// - 0xC0000000..0xDFFFFFFF: bit 31 | bit 30 = __GLOBAL.bin global string vars (EXE 0x4e4791)
// - 0x80000000..0x9FFFFFFF: bit 31 = current script or active user-function local string vars (EXE 0x4e47d1/0x4e47ff)
// - non-negative: literal string index in current script or active user function (EXE 0x4e4bee)
const std::string& ScriptVm::resolve_str(const ScriptProgram& prog, int handle) const {
    static const std::string empty;
    uint32_t u = static_cast<uint32_t>(handle);
    if ((u & 0xE0000000u) == 0xA0000000u) {
        size_t idx = u & 0x1fffffffu;
        return idx < dyn_strings_.size() ? dyn_strings_[idx] : empty;
    }
    if ((u & 0xC0000000u) == 0xC0000000u) {
        int idx = static_cast<int>(u & 0x3fffffffu);
        auto it = global_str_vars_.find(idx);
        return it == global_str_vars_.end() ? empty : it->second;
    }
    if (u & 0x80000000u) {
        int idx = static_cast<int>(u & 0x7fffffffu);
        const auto& tbl = user_calls_.empty() ? *str_vars_ : user_calls_.back().str_vars;
        auto it = tbl.find(idx);
        return it == tbl.end() ? empty : it->second;
    }
    return prog.str(handle);
}

std::string& ScriptVm::str_var_ref(int handle) {
    uint32_t u = static_cast<uint32_t>(handle);
    if ((u & 0xC0000000u) == 0xC0000000u)
        return global_str_vars_[static_cast<int>(u & 0x3fffffffu)];
    auto& tbl = user_calls_.empty() ? *str_vars_ : user_calls_.back().str_vars;
    return tbl[static_cast<int>(u & 0x7fffffffu)];
}

int& ScriptVm::int_var_ref(int idx) {
    if (has_string_vm()) {
        uint32_t u = static_cast<uint32_t>(idx);
        if (u & 0x40000000u) return global_int_vars_[static_cast<int>(u & 0x3fffffffu)];
        if (!user_calls_.empty()) return user_calls_.back().int_vars[idx];
    }
    return (*vars_)[idx];
}

int ScriptVm::alloc_str(std::string s) {
    uint32_t idx = static_cast<uint32_t>(dyn_strings_.size());
    dyn_strings_.push_back(std::move(s));
    return static_cast<int>(0xA0000000u | (idx & 0x1fffffffu));
}

// Majikoi S op 66 StrToInt (EXE 0x4e6530 -> 0x434dc0 -> 0x413790/0x4138b0):
// - If len > 2 && "0x" prefix (lowercase 'x' only): hex digits (isdigit -> c-'0', islower -> c-'a'+10, else c-'A'+10).
// - Else strict boost::lexical_cast<int>: no whitespace, optional '+'/'-', 1+ ASCII digits, strict int32 range.
// - On failure or overflow, returns false and SEH at 0x4e6564 leaves the target register unchanged.
static bool majikoi_s_str_to_int(const std::string& s, int& out) {
    if (s.size() > 2 && s[0] == '0' && s[1] == 'x') {
        uint32_t acc = 0;
        for (size_t i = 2; i < s.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            int d;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (c >= 'a' && c <= 'z') d = c - 0x57;
            else d = c - 0x37;
            acc = acc * 16u + static_cast<uint32_t>(d);
        }
        out = static_cast<int>(acc);
        return true;
    }
    if (s.empty()) return false;
    size_t i = 0;
    bool neg = false;
    if (s[i] == '-') { neg = true; ++i; }
    else if (s[i] == '+') { ++i; }
    if (i >= s.size()) return false;
    uint64_t acc = 0;
    const uint64_t limit = neg ? 0x80000000ull : 0x7fffffffull;
    for (; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < '0' || c > '9') return false;
        acc = acc * 10u + static_cast<uint64_t>(c - '0');
        if (acc > limit) return false;
    }
    out = neg ? static_cast<int>(0u - static_cast<uint32_t>(acc)) : static_cast<int>(acc);
    return true;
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
        // Aozora.exe CMain_00420660 / 0041e5b0: writes all 8 call_arg_sys_vars slots (omitted args = 0).
        for (size_t i = 0; i < 8; ++i)
            sys_vars_[call_arg_sys_vars[i]] = (first_arg + i < args.size()) ? args[first_arg + i].value : 0;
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

// 0x47afa0: the object's interpreter steps until the function returns, whatever it asks to wait for; the story's own
// state stays.
void ScriptVm::run_script_object(int slot, int function, const std::vector<int>& values) {
    auto it = script_objects_.find(slot);
    if (it == script_objects_.end() || function < 0 || ended_ || !program_ || callback_depth_ >= 0) return;
    const int serial = it->second.serial;
    const ScriptProgram* program = program_;
    const int pc = pc_, line = last_line_;
    int registers[4];
    std::copy(std::begin(r_), std::end(r_), registers);
    auto expr = std::move(expr_stack_);
    auto args = std::move(args_);
    auto calls = std::move(calls_);
    auto vars = std::move(vars_by_program_);
    const int64_t clock = own_clock_;
    expr_stack_.clear(), args_.clear(), calls_.clear();
    vars_by_program_ = std::move(it->second.vars);

    enter(it->second.program);
    std::vector<Arg> in;
    for (int v : values) in.push_back({v, false});
    call_function(program_, function, in, 0);
    callback_depth_ = 1;
    for (int slices = 0; slices < 64 && !ended_ && !calls_.empty(); ++slices) run();
    callback_depth_ = -1;

    // It may have deleted itself, or made another in its place.
    it = script_objects_.find(slot);
    if (it != script_objects_.end() && it->second.serial == serial) it->second.vars = std::move(vars_by_program_);
    vars_by_program_ = std::move(vars);
    calls_ = std::move(calls);
    expr_stack_ = std::move(expr);
    args_ = std::move(args);
    std::copy(std::begin(registers), std::end(registers), r_);
    own_clock_ = clock;
    last_line_ = line;
    ended_ = false;
    enter(program);
    pc_ = pc;
}

void ScriptVm::step_script_objects() {
    std::vector<int> slots;
    for (const auto& [slot, object] : script_objects_) slots.push_back(slot);
    for (int slot : slots)
        if (auto it = script_objects_.find(slot); it != script_objects_.end()) run_script_object(slot, it->second.update, {});
}

void ScriptVm::delete_script_object(int slot) {
    std::vector<int> slots;
    for (const auto& [s, object] : script_objects_)
        if (slot < 0 || s == slot) slots.push_back(s);
    for (int s : slots) {
        run_script_object(s, script_objects_[s].finish, {}); // nothing while an object deletes itself
        script_objects_.erase(s);
    }
}

VmWait ScriptVm::end() {
    ended_ = true;
    return {WaitKind::Ended, 0};
}

int ScriptVm::get_var(int index) const {
    if (has_string_vm()) {
        uint32_t u = static_cast<uint32_t>(index);
        if (u & 0x40000000u) {
            auto it = global_int_vars_.find(static_cast<int>(u & 0x3fffffffu));
            return it == global_int_vars_.end() ? 0 : it->second;
        }
        if (!user_calls_.empty()) {
            const auto& uvars = user_calls_.back().int_vars;
            auto it = uvars.find(index);
            return it == uvars.end() ? 0 : it->second;
        }
    }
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
    if (battle_waits_ && callback_depth_ < 0) { // not one of its own functions while it goes on
        if (battle_fights && battle_fights()) return {WaitKind::Time, 16};
        if (net_waits && net_waits()) return {WaitKind::Time, 16};
        battle_waits_ = false;
    }

    for (int steps = 0; steps < StepsPerSlice; ++steps) {
        const bool in_user = !user_calls_.empty();
        const ScriptProgram& prog = in_user ? *user_calls_.back().program : *program_;
        int& cur_pc = in_user ? user_calls_.back().pc : pc_;
        if (cur_pc < 0 || cur_pc >= static_cast<int>(prog.ops.size())) {
            if (in_user) {
                user_calls_.pop_back();
                continue;
            }
            if (!return_from_function()) return end();
            continue;
        }

        uint32_t op = prog.ops[cur_pc];
        int v = static_cast<int>(prog.operands[cur_pc]);
        int pc = cur_pc++;
        auto& vars = *vars_;

        switch (op) {
        case op::LoadImm: r_[0] = v; break;
        case op::Jump: jump_local(prog, pc, static_cast<uint32_t>(v)); break;
        case op::JumpIfZero: if (r_[0] == 0) jump_local(prog, pc, static_cast<uint32_t>(v)); break;
        case op::Push: expr_stack_.push_back(r_[v & 3]); break;
        case op::PushArg:
            // EXE 0x4e5b1a: when pushing a string arg inside a user function (or from a local str var),
            // resolve it in the caller's context immediately so callee/builtin reads the right string.
            if (has_string_vm() && v == 1 && in_user)
                args_.push_back({alloc_str(resolve_str(prog, r_[0])), true});
            else
                args_.push_back({r_[0], v == 1});
            break;
        case op::Pop:
            if (!expr_stack_.empty()) {
                r_[v & 3] = expr_stack_.back();
                expr_stack_.pop_back();
            }
            break;
        case op::Call: {
            uint32_t id = static_cast<uint32_t>(v) & 0xffffu;
            size_t argc = std::min<size_t>(static_cast<uint32_t>(v) >> 16, args_.size());
            if (has_string_vm() && (id & 0x8000u)) {
                // EXE 0x4e5c45..0x4e5d40 / 0x4e5710: call user-defined function (0x8000 | uid).
                // Args bind sequentially into callee's local int_vars / str_vars by is_string flag.
                size_t first = args_.size() - argc;
                std::vector<Arg> call_args(args_.begin() + first, args_.end());
                args_.resize(first);
                uint32_t uid = id ^ 0x8000u;
                auto it = program_->user_functions.find(uid);
                if (it != program_->user_functions.end() && !it->second->ops.empty()) {
                    UserFrame uf;
                    uf.owner = program_;
                    uf.uid = uid;
                    uf.program = it->second.get();
                    uf.pc = 0;
                    int int_i = 0, str_i = 0;
                    for (const auto& a : call_args) {
                        if (a.is_string) uf.str_vars[str_i++] = resolve_str(prog, a.value);
                        else uf.int_vars[int_i++] = a.value;
                    }
                    user_calls_.push_back(std::move(uf));
                }
                break;
            }
            VmWait wait;
            if (on_builtin) {
                std::vector<int> a;
                for (size_t k = args_.size() - argc; k < args_.size(); ++k) a.push_back(args_[k].value);
                on_builtin(id, a);
            }
            if (call_builtin(prog, id, static_cast<int>(static_cast<uint32_t>(v) >> 16), wait)) {
                if (wait.kind == WaitKind::Time) own_clock_ += wait.ms;
                return wait;
            }
            break;
        }
        case op::LoadVar:
            // EXE 0x4e5dcc: LoadVar only calls int-var lookup (0x4e4870); string var handles are loaded via LoadImm.
            r_[v & 3] = get_var(r_[v & 3]);
            break;
        case op::Add:
            if (has_string_vm() && v == 1)
                r_[0] = alloc_str(resolve_str(prog, r_[1]) + resolve_str(prog, r_[0]));
            else
                r_[0] = r_[1] + r_[0];
            break;
        case op::Sub: r_[0] = r_[1] - r_[0]; break;
        case op::Mul: r_[0] = r_[1] * r_[0]; break;
        case op::Div: r_[0] = r_[0] == 0 ? 0 : r_[1] / r_[0]; break;
        case op::Mod: r_[0] = r_[0] == 0 ? 0 : r_[1] % r_[0]; break;
        case op::StoreVar:
            if (has_string_vm()) {
                // EXE 0x4e5ef5: v == -1 uses indirect index R0 and value R1; idx < 0 writes str_var.
                int idx = v, val = r_[0];
                if (v == -1) { idx = r_[0]; val = r_[1]; }
                if (idx < 0) str_var_ref(idx) = resolve_str(prog, val);
                else int_var_ref(idx) = val;
            } else {
                vars[v] = r_[0];
            }
            break;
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
        case op::CmpEq:
            if (has_string_vm() && v == 1)
                r_[0] = resolve_str(prog, r_[0]) == resolve_str(prog, r_[1]) ? 1 : 0;
            else
                r_[0] = r_[0] == r_[1] ? 1 : 0;
            break;
        case op::CmpNe:
            if (has_string_vm() && v == 1)
                r_[0] = resolve_str(prog, r_[0]) != resolve_str(prog, r_[1]) ? 1 : 0;
            else
                r_[0] = r_[0] != r_[1] ? 1 : 0;
            break;
        case op::Return:
            if (!return_from_function()) return end();
            if (callback_depth_ >= 0 && static_cast<int>(calls_.size()) < callback_depth_) return {WaitKind::Time, 0};
            break;
        case op::JumpGlobal: jump_search(prog, 0, op::GlobalLabel, static_cast<uint32_t>(v)); break;
        case op::JumpFwdIfZero: if (r_[0] == 0) jump_search(prog, pc + 1, op::FwdLabel, static_cast<uint32_t>(v)); break;
        case op::IncVar:
            if (has_string_vm()) {
                int idx = (v == -1) ? r_[0] : v;
                int_var_ref(idx) = get_var(idx) + 1;
            } else {
                vars[v] = get_var(v) + 1;
            }
            break;
        case op::DecVar:
            if (has_string_vm()) {
                int idx = (v == -1) ? r_[0] : v;
                int_var_ref(idx) = get_var(idx) - 1;
            } else {
                vars[v] = get_var(v) - 1;
            }
            break;
        case op::Jump36: jump_search(prog, 0, op::Label36, static_cast<uint32_t>(v)); break;
        case op::JumpFwd38IfZero: if (r_[0] == 0) jump_search(prog, pc + 1, op::Label38, static_cast<uint32_t>(v)); break;
        case op::Jump41: jump_search(prog, 0, op::Label41, static_cast<uint32_t>(v)); break;
        case op::LogicNot: r_[0] = r_[0] == 0 ? 1 : 0; break;
        // Shift counts are masked like the x86 shift instructions the exe uses.
        case op::Shr: r_[0] = r_[1] >> (r_[0] & 31); break;
        case op::Shl: r_[0] = static_cast<int>(static_cast<uint32_t>(r_[1]) << (r_[0] & 31)); break;
        case op::ShrUnsigned: r_[0] = static_cast<int>(static_cast<uint32_t>(r_[1]) >> (r_[0] & 31)); break;
        case op::ShrUnsignedVar: {
            // EXE A-1 0x591270 case 0x3a: v == -1 uses indirect index R0 and count R1.
            int idx = (v == -1) ? r_[0] : v, val = (v == -1) ? r_[1] : r_[0];
            int_var_ref(idx) = static_cast<int>(static_cast<uint32_t>(get_var(idx)) >> (val & 31));
            break;
        }
        case op::AddVar:
            if (has_string_vm()) {
                // EXE 0x4e6233: v == -1 uses indirect index R0 and value R1; idx < 0 appends str_var.
                int idx = v, val = r_[0];
                if (v == -1) { idx = r_[0]; val = r_[1]; }
                if (idx < 0) str_var_ref(idx) += resolve_str(prog, val);
                else int_var_ref(idx) = get_var(idx) + val;
            } else {
                vars[v] = get_var(v) + r_[0];
            }
            break;
        case op::SubVar:
            if (has_string_vm()) {
                int idx = (v == -1) ? r_[0] : v, val = (v == -1) ? r_[1] : r_[0];
                int_var_ref(idx) = get_var(idx) - val;
            } else {
                vars[v] = get_var(v) - r_[0];
            }
            break;
        case op::MulVar:
            if (has_string_vm()) {
                int idx = (v == -1) ? r_[0] : v, val = (v == -1) ? r_[1] : r_[0];
                int_var_ref(idx) = get_var(idx) * val;
            } else {
                vars[v] = get_var(v) * r_[0];
            }
            break;
        case op::DivVar:
            if (has_string_vm()) {
                int idx = (v == -1) ? r_[0] : v, val = (v == -1) ? r_[1] : r_[0];
                if (val != 0) int_var_ref(idx) = get_var(idx) / val;
            } else {
                vars[v] = r_[0] == 0 ? 0 : get_var(v) / r_[0];
            }
            break;
        case op::ModVar:
            if (has_string_vm()) {
                int idx = (v == -1) ? r_[0] : v, val = (v == -1) ? r_[1] : r_[0];
                if (val != 0) int_var_ref(idx) = get_var(idx) % val;
            } else {
                vars[v] = r_[0] == 0 ? 0 : get_var(v) % r_[0];
            }
            break;
        case op::OrVar:
            if (has_string_vm()) {
                int idx = (v == -1) ? r_[0] : v, val = (v == -1) ? r_[1] : r_[0];
                int_var_ref(idx) = get_var(idx) | val;
            } else {
                vars[v] = get_var(v) | r_[0];
            }
            break;
        case op::AndVar:
            if (has_string_vm()) {
                int idx = (v == -1) ? r_[0] : v, val = (v == -1) ? r_[1] : r_[0];
                int_var_ref(idx) = get_var(idx) & val;
            } else {
                vars[v] = get_var(v) & r_[0];
            }
            break;
        case op::XorVar:
            if (has_string_vm()) {
                int idx = (v == -1) ? r_[0] : v, val = (v == -1) ? r_[1] : r_[0];
                int_var_ref(idx) = get_var(idx) ^ val;
            } else {
                vars[v] = get_var(v) ^ r_[0];
            }
            break;
        case op::ShrVar:
            if (has_string_vm()) {
                int idx = (v == -1) ? r_[0] : v, val = (v == -1) ? r_[1] : r_[0];
                int_var_ref(idx) = get_var(idx) >> (val & 31);
            } else {
                vars[v] = get_var(v) >> (r_[0] & 31);
            }
            break;
        case op::ShlVar:
            if (has_string_vm()) {
                int idx = (v == -1) ? r_[0] : v, val = (v == -1) ? r_[1] : r_[0];
                int_var_ref(idx) = static_cast<int>(static_cast<uint32_t>(get_var(idx)) << (val & 31));
            } else {
                vars[v] = static_cast<int>(static_cast<uint32_t>(get_var(v)) << (r_[0] & 31));
            }
            break;
        case op::JumpFwd57: jump_search(prog, pc + 1, op::Label57, static_cast<uint32_t>(v)); break;
        case op::JumpFwd38: jump_search(prog, pc + 1, op::Label38, static_cast<uint32_t>(v)); break;
        case op::IntToStr:
            // EXE 0x4e64e6: converts r_[v] to decimal string in temp slot and stores handle in r_[v].
            if (has_string_vm())
                r_[v & 3] = alloc_str(std::to_string(r_[v & 3]));
            break;
        case op::ReturnValue:
            // EXE 0x4e65a5 / 0x4e5830: if v != 0 copies R0 string to temp pool before popping user frame.
            if (has_string_vm()) {
                if (in_user) {
                    if (v != 0) r_[0] = alloc_str(resolve_str(prog, r_[0]));
                    user_calls_.pop_back();
                } else {
                    int ret = r_[0];
                    if (!return_from_function()) return end();
                    r_[0] = ret;
                    if (callback_depth_ >= 0 && static_cast<int>(calls_.size()) < callback_depth_) return {WaitKind::Time, 0};
                }
            }
            break;
        case op::JumpAbs:
            // EXE 0x4e61c3 + 0x4e65ce: sets pc = v, post-step +1 lands at v + 1.
            if (has_string_vm()) cur_pc = v + 1;
            break;
        case op::JumpAbsIfZero:
            // EXE 0x4e61a4 + 0x4e65ce
            if (has_string_vm() && r_[0] == 0) cur_pc = v + 1;
            break;
        case op::JumpAbsIfNonZero:
            // EXE 0x4e61b1 + 0x4e65ce
            if (has_string_vm() && r_[0] != 0) cur_pc = v + 1;
            break;
        case op::StrToInt:
            // EXE 0x4e6530 -> 0x434dc0 / 0x4138b0; SEH at 0x4e6564 leaves r_[v] unchanged on error.
            if (has_string_vm()) {
                int parsed = 0;
                if (majikoi_s_str_to_int(resolve_str(prog, r_[v & 3]), parsed))
                    r_[v & 3] = parsed;
            }
            break;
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
        if (generation == Generation::Parfait || generation == Generation::Aozora) {
            // Parfait 0x40b5b0 & Aozora 0x439450: forward-only from pc + 1, matching label or (label | 0xffff).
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

    // Parfait.exe 0x40b110 case 0x19: top-level Return stops execution (never falls through into
    // the next op 0x18 function in Replay.bin).
    if (generation == Generation::Parfait) return false;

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
        scene_.stand_scales.clear();
        scene_.stand_turns.clear();
    } else {
        scene_.stand_rotations.erase(slot);
        scene_.stand_scales.erase(slot);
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
    int target = channel >= 0 ? channel : FirstAutoSe + (auto_channel++ % AutoSeChannels);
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
    if (fossette && message.voice_volume == 100) message.voice_volume = scene_.line_voice_volume;
    if (!message.voice.empty()) {
        scene_.pending_audio.push_back({AudioKind::Voice, 0, true, message.voice, message.voice_volume, false, 0});
        scene_.pending_audio.back().voice_char = message.voice_no_char ? -1 : char_id; // @l
    }

    // A message does not open the window: without one the exe draws the text alone (0x43ab88).
    int old_face = scene_.face_row;
    if (generation == Generation::Majikoi || generation == Generation::MajikoiS || generation == Generation::MajikoiA) {
        // 0x43a500: face -2 = the row of the first stand on screen that belongs to the speaker.
        if (face_row == -2) {
            face_row = -1;
            for (const auto& [slot, st] : scene_.stands)
                if (stand_row_speaker && stand_row_speaker(st.row) == char_id) {
                    face_row = st.row;
                    break;
                }
        }
    }
    if (generation == Generation::Majikoi || generation == Generation::MajikoiS ||
        generation == Generation::MajikoiA || generation == Generation::Aozora) {
        // Majikoi 0x43a7cc -> 0x422440 & Aozora CMain_0041a910:2328 -> CStand_0042f5d0(face_row, 20):
        // every on-screen stand matching Stand.dat col 0 crossfades to the new face_row.
        if (face_row >= 0 && face_row != old_face && stand_char_id) {
            int key = stand_char_id(face_row);
            int ms = stands_still() ? 0 : stand_ms(20); // Aozora CStand_0042f5d0(row, 20) -> 20*3/5 = 12 frames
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
    // Aozora (0x430560) & Parfait (0x427080:571-619): @h<SUFFIX> runs incrementally per segment in
    // Game::apply_face_changes (so @tNNNN@h... fires when the voice reaches NNNN * 10 ms).
    scene_.add_history({name, utf32_to_utf8(message.text), message.voice, message.sizes});
    scene_.message = std::move(message);
    ++scene_.message_serial;
    return message_wait(scene_.message, wait);
}

// 0x15a: appended to the shown message and to its backlog line (strcat at 0x445975).
bool ScriptVm::append_message(const std::string& text, VmWait& wait) {
    scene_.message_was_read = !global_.read_lines.insert(program_->name + ":" + std::to_string(last_line_)).second;

    MessageText message = scene_.message.append(text, &sys_vars_);
    if (!message.voice.empty()) {
        scene_.pending_audio.push_back({AudioKind::Voice, 0, true, message.voice, message.voice_volume, false, 0});
        scene_.pending_audio.back().voice_char = message.voice_no_char ? -1 : scene_.speaker_char;
    }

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
