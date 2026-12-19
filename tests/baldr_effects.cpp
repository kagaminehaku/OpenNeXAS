#include "opcodes.h"
#include "script_vm.h"

#include <initializer_list>

using namespace nexas;

int main() {
    SceneState scene;
    ScriptProgram program;
    ScriptVm vm([&](const std::string&) { return &program; }, scene);
    vm.baldr_sky = true;
    program.functions[0] = 0;
    auto run = [&](uint32_t id, std::initializer_list<uint32_t> args) {
        program.ops = {op::FuncStart};
        program.operands = {0};
        for (auto value : args) {
            program.ops.insert(program.ops.end(), {op::LoadImm, op::PushArg});
            program.operands.insert(program.operands.end(), {value, 0});
        }
        program.ops.insert(program.ops.end(), {op::Call, op::Return});
        program.operands.insert(program.operands.end(), {id | (uint32_t(args.size()) << 16), 0});
        if (!vm.start("test", 0)) return -1;
        auto wait = vm.run();
        return wait.kind == WaitKind::Time ? wait.ms : wait.kind == WaitKind::Ended ? 0 : -1;
    };

    const auto& s = scene.screen;
    if (run(0x103, {100, 4, 45, 4, 0}) != 0 || s.trail_angle != 8192 ||
        s.trail_speed != 4 || s.trail_alpha != 51 || s.trail_ms != 1000) return 1;
    if (run(0x104, {30, 3, 2, 1}) != 300 || s.trail_zoom != 2 ||
        s.trail_angle != 0 || s.trail_speed != 0) return 2;
    if (run(0x103, {0x10000 | 20, 6, 225, 6, 1}) != 200 || s.trail_angle != 40960 ||
        s.trail_speed != 6 || s.trail_zoom != 0 || s.trail_easing != 1) return 3;
    if (run(0x103, {50, 0, 0, 0, 0}) != 0 || s.trail_alpha != 256 ||
        s.trail_angle != 0 || s.trail_speed != 0) return 4;

    // BALDR SKY SetFlag 0x160 -> Dive1 table slot 0x15e (0x5f5adf -> 0x61d6f0):
    // arg1 is the stored value; arg2 only selects the save/update path. GetFlag 0x161
    // (Dive1 slot 0x15f, 0x5f5afa -> 0x61d760) reads the stored value back.
    auto flag_roundtrip = [&](int flag, int value, int save) {
        auto emit = [&](uint32_t opcode, uint32_t operand) {
            program.ops.push_back(opcode);
            program.operands.push_back(operand);
        };
        program.ops = {op::FuncStart};
        program.operands = {0};
        // 0x160 SetFlag(flag, value, save)
        emit(op::LoadImm, flag); emit(op::PushArg, 0);
        emit(op::LoadImm, value); emit(op::PushArg, 0);
        emit(op::LoadImm, save); emit(op::PushArg, 0);
        emit(op::Call, 0x160u | (3u << 16));
        // 0x161 GetFlag(flag) -> R0
        emit(op::LoadImm, flag); emit(op::PushArg, 0);
        emit(op::Call, 0x161u | (1u << 16));
        // 0x15e SetSysVar(7, R0): observable readback of GetFlag's result.
        emit(op::Push, 0);
        emit(op::LoadImm, 7); emit(op::PushArg, 0);
        emit(op::Pop, 0);
        emit(op::PushArg, 0);
        emit(op::Call, 0x15eu | (2u << 16));
        emit(op::Return, 0);
        if (!vm.start("test", 0)) return -1;
        auto wait = vm.run();
        return wait.kind == WaitKind::Ended ? vm.read_sys_var(7) : -2;
    };

    int flag_failures = 0;
    // arg1=0 must clear even though arg2=1 (save/update flag).
    int read_clear = flag_roundtrip(20, 0, 1);
    if (vm.global().flags[20] != 0) flag_failures |= 1;
    if (read_clear != 0) flag_failures |= 2;
    // arg1=1 must set even when arg2=0: the third argument is not the stored value.
    int read_set_no_save = flag_roundtrip(21, 1, 0);
    if (vm.global().flags[21] != 1) flag_failures |= 4;
    if (read_set_no_save != 1) flag_failures |= 8;
    int read_set = flag_roundtrip(20, 1, 1);
    if (vm.global().flags[20] != 1) flag_failures |= 16;
    if (read_set != 1) flag_failures |= 32;
    int read_clear_no_save = flag_roundtrip(22, 0, 0);
    if (vm.global().flags[22] != 0) flag_failures |= 64;
    if (read_clear_no_save != 0) flag_failures |= 128;
    if (flag_failures) return 100 + flag_failures;
    // Other profiles keep the existing Majikoi argument selection (arg2 as value).
    vm.baldr_sky = false;
    int majikoi_read = flag_roundtrip(23, 0, 1);
    vm.baldr_sky = true;
    if (vm.global().flags[23] != 1 || majikoi_read != 1) return 5;

    // BALDR SKY StopSe 0x177 -> Dive1 table slot 0x175 (0x5f5da3 -> 0x61caf0):
    // third arg = wait, which sets wait state 0x1000 (0x61cbce). The wait completes when
    // 0x5fc580 sees no CSe with its wait byte (+0xe8) set; an active CSe clears that byte
    // when its fade counter +0xec reaches zero. Covered evidence-backed subset: a
    // channel >= 0 that is currently a tracked looping SE, non-zero fade, BALDR SKY only.
    auto se_reset = [&] {
        vm.reset_state();
        vm.baldr_sky = true;
        scene.looping_se.clear();
        scene.pending_audio.clear();
    };
    auto start_loop = [&](int ch) {
        // 0x175 PlaySeChannel(ch, name, volume, ?, pitch %, once=0)
        return run(0x175, {static_cast<uint32_t>(ch), 0, 100, 0, 100, 0});
    };

    // Active looping target: waits the fade duration derived from arg1 (200 -> 120 frames).
    se_reset();
    if (start_loop(1) != 0 || !scene.looping_se.count(1)) return 10;
    if (run(0x177, {1, 200, 1}) != 2000) return 11;
    if (scene.looping_se.count(1)) return 12;
    // Duration follows the fade argument rather than a hard-coded 2000 ms.
    se_reset();
    if (start_loop(1) != 0 || !scene.looping_se.count(1)) return 13;
    if (run(0x177, {1, 100, 1}) != 1000) return 14;

    // Inactive channel, non-looping channel, zero fade and wait flag 0 do not wait.
    se_reset();
    if (run(0x177, {1, 200, 1}) != 0) return 15;
    se_reset();
    if (run(0x175, {1, 0, 100, 0, 100, 1}) != 0) return 16;
    if (run(0x177, {1, 200, 1}) != 0) return 17;
    se_reset();
    if (start_loop(1) != 0 || run(0x177, {1, 0, 1}) != 0) return 18;
    se_reset();
    if (start_loop(1) != 0 || run(0x177, {1, 200, 0}) != 0) return 19;

    // Another active channel neither satisfies an inactive target's wait nor is cleared
    // when a different active target is stopped.
    se_reset();
    if (start_loop(2) != 0 || run(0x177, {1, 200, 1}) != 0) return 20;
    if (!scene.looping_se.count(2)) return 21;
    se_reset();
    if (start_loop(1) != 0 || start_loop(2) != 0) return 22;
    if (run(0x177, {1, 200, 1}) != 2000) return 23;
    if (scene.looping_se.count(1) || !scene.looping_se.count(2)) return 24;

    // channel < 0 (all channels) is outside the evidence-backed single-channel subset.
    se_reset();
    if (start_loop(1) != 0 || run(0x177, {static_cast<uint32_t>(-1), 200, 1}) != 0) return 25;
    if (!scene.looping_se.empty()) return 26;

    // Other profiles keep the existing non-waiting StopSe behavior.
    se_reset();
    vm.baldr_sky = false;
    if (start_loop(1) != 0 || run(0x177, {1, 200, 1}) != 0) return 27;
    if (scene.looping_se.count(1)) return 28;
    vm.baldr_sky = true;

    // BALDR SKY 0x00d -> Dive1 slot 0x00d (0x5f35d4 -> 0x5eefd0): (string, index) ->
    // unsigned byte at index, 0 when the unsigned index is out of range. Observed
    // Steam sites are single-byte strings; stored strings are UTF-8, so input that
    // is not single-byte is out of scope and returns 0 rather than guessing bytes.
    program.strings = {"x@y", std::string("\xc3\xa9", 2)};
    auto byte_at = [&](int string_index, int index, bool string_typed) {
        auto emit = [&](uint32_t opcode, uint32_t operand) {
            program.ops.push_back(opcode);
            program.operands.push_back(operand);
        };
        program.ops = {op::FuncStart};
        program.operands = {0};
        emit(op::LoadImm, static_cast<uint32_t>(string_index));
        emit(op::PushArg, string_typed ? 1 : 0);
        emit(op::LoadImm, static_cast<uint32_t>(index));
        emit(op::PushArg, 0);
        emit(op::Call, 0x00du | (2u << 16));
        emit(op::Push, 0);
        emit(op::LoadImm, 7); emit(op::PushArg, 0);
        emit(op::Pop, 0);
        emit(op::PushArg, 0);
        emit(op::Call, 0x15eu | (2u << 16)); // SetSysVar(7, R0) readback
        emit(op::Return, 0);
        if (!vm.start("test", 0)) return -999;
        return vm.run().kind == WaitKind::Ended ? vm.read_sys_var(7) : -998;
    };
    const int unhandled_before = vm.unhandled().count(0x00d) ? vm.unhandled().at(0x00d) : 0;
    if (byte_at(0, 0, true) != 120) return 30;
    if (byte_at(0, 1, true) != 64) return 31;
    if (byte_at(0, 2, true) != 121) return 32;
    if (byte_at(0, 3, true) != 0) return 33;
    if (byte_at(0, 100, true) != 0) return 34;
    if (byte_at(0, -1, true) != 0) return 35;
    if (byte_at(1, 0, true) != 0) return 36;
    if (byte_at(0, 1, false) != 0) return 37;
    const int unhandled_baldr = vm.unhandled().count(0x00d) ? vm.unhandled().at(0x00d) : 0;
    if (unhandled_baldr != unhandled_before) return 39;
    vm.baldr_sky = false; // other profiles have no 0x00d case and keep returning 0
    if (byte_at(0, 1, true) != 0) return 38;
    vm.baldr_sky = true;

    // BALDR SKY Steam 0xe6 mask-cross transition -> Dive1 table[0xe4] 0x5f4dcc -> 0x621ff0
    // -> starter 0x5c5750 -> ctor 0x6094b0 (vtable 0x705f7c): (time, rule, noWait); waits
    // on Busy::Screen type 0 when noWait==0 (0x622028/0x62202f), like 0xe2..0xe5.
    // Anchors: Steam 0xe0/0xe1 (2 args) -> Dive1 0xde/0xdf; Steam 0xf0 (0 args) -> Dive1 0xee.
    auto reset_transition = [&] {
        scene.transition_ms = 0;
        scene.transition_rule = 0;
        scene.transition_kind = 0;
        scene.transition_mode = 0;
        scene.transition_dir = 0;
        scene.transition_arg2 = 0;
        scene.transition_easing = 0;
        scene.transition_closes = true;
        scene.transition_zoom_x = scene.transition_zoom_y = 0;
        scene.transition_cx = scene.transition_cy = -1;
    };
    reset_transition();
    if (run(0xe6, {50, 7, 0}) != 500) return 40;
    if (scene.transition_kind != SceneState::TransitionRuleCross || scene.transition_rule != 7 ||
        scene.transition_ms != 500 || scene.transition_closes || scene.transition_easing != 0 ||
        scene.transition_mode != 0 || scene.transition_dir != 0 || scene.transition_arg2 != 0 ||
        scene.transition_zoom_x != 256 || scene.transition_zoom_y != 256 ||
        scene.transition_cx != 0 || scene.transition_cy != 0) return 41;
    reset_transition();
    if (run(0xe6, {0x10000u | 50, 7, 1}) != 0) return 42;
    if (scene.transition_kind != SceneState::TransitionRuleCross || scene.transition_ms != 500 ||
        scene.transition_easing != 1) return 43;
    {
        program.ops = {op::FuncStart};
        program.operands = {0};
        auto emit2 = [&](uint32_t opcode, uint32_t operand) {
            program.ops.push_back(opcode);
            program.operands.push_back(operand);
        };
        emit2(op::LoadImm, 50); emit2(op::PushArg, 0);
        emit2(op::LoadImm, 7); emit2(op::PushArg, 0);
        emit2(op::LoadImm, 1); emit2(op::PushArg, 0);
        emit2(op::Call, 0xe6u | (3u << 16));
        emit2(op::Call, 0xf0u);
        emit2(op::Return, 0);
        if (!vm.start("t", 0)) return 44;
        auto w = vm.run();
        if (w.kind != WaitKind::Time || w.ms != 500) return 45;
    }
    reset_transition();
    if (run(0xe2, {50, 7, 0}) != 500) return 46;
    if (scene.transition_kind != SceneState::TransitionRule || scene.transition_mode != 0 ||
        scene.transition_rule != 7) return 47;
    vm.baldr_sky = false;
    reset_transition();
    if (run(0xe6, {50, 7, 0}) != 0) return 48;
    if (scene.transition_kind != 0 || scene.transition_ms != 0 || scene.transition_rule != 0) return 49;
    vm.baldr_sky = true;

    // BALDR SKY Steam 0xfa/0xfb (time, arg1, arg2, wait) -> Dive1 table[0xf8] 0x5f5025 /
    // table[0xf9] 0x5f5044 -> wrappers 0x5ebbc0 (type 7 at 0x5ebbf3) / 0x5ebc10 (type 8 at
    // 0x5ebc43) -> starters 0x5c1cf0/0x5c1ee0. Separate waits: Steam 0x111 -> Dive1 0x10f ->
    // 0x5ec270 (type 7), 0x112 -> Dive1 0x110 -> 0x5ec290 (type 8). Timing only.
    if (run(0xfa, {50, 300, 100, 1}) != 500) return 50;
    if (run(0xfb, {30, 10, 20, 1}) != 300) return 51;
    if (run(0xfa, {50, 300, 100, 0}) != 0) return 52;
    {
        program.ops = {op::FuncStart};
        program.operands = {0};
        auto emit3 = [&](uint32_t opcode, uint32_t operand) {
            program.ops.push_back(opcode);
            program.operands.push_back(operand);
        };
        auto emit_call = [&](uint32_t id, std::initializer_list<uint32_t> args) {
            for (auto v : args) { emit3(op::LoadImm, v); emit3(op::PushArg, 0); }
            emit3(op::Call, id | (uint32_t(args.size()) << 16));
        };
        // Asynchronous request then separate wait, same step: full duration remains.
        emit_call(0xfa, {100, 300, 100, 0});
        emit_call(0x111, {});
        emit3(op::Return, 0);
        if (!vm.start("t", 0)) return 53;
        auto w = vm.run();
        if (w.kind != WaitKind::Time || w.ms != 1000) return 54;
        // Replacement: a second request supersedes the pending tween.
        program.ops = {op::FuncStart};
        program.operands = {0};
        emit_call(0xfa, {50, 300, 100, 0});
        emit_call(0xfa, {100, 200, 50, 0});
        emit_call(0x111, {});
        emit3(op::Return, 0);
        if (!vm.start("t", 0)) return 55;
        w = vm.run();
        if (w.kind != WaitKind::Time || w.ms != 1000) return 56;
        // Remaining wait after 200 ms of elapsed time.
        program.ops = {op::FuncStart};
        program.operands = {0};
        emit_call(0xfa, {100, 300, 100, 0});
        emit_call(0x00f, {20});
        emit_call(0x111, {});
        emit3(op::Return, 0);
        if (!vm.start("t", 0)) return 57;
        w = vm.run();
        if (w.kind != WaitKind::Time || w.ms != 200) return 58;
        vm.resume();
        w = vm.run();
        if (w.kind != WaitKind::Time || w.ms != 800) return 59;
    }
    if (run(0x112, {}) != 0) return 60;
    if (run(0xfa, {0, 300, 100, 1}) != 0) return 61;
    if (run(0x111, {}) != 0) return 62;
    if (vm.unhandled().count(0xfa) || vm.unhandled().count(0xfb) || vm.unhandled().count(0x111) ||
        vm.unhandled().count(0x112))
        return 63;
    // Neighbouring trail ids keep their own wait/request shapes.
    if (run(0x102, {50, 4, 1}) != 500) return 64;
    if (run(0x104, {30, 3, 2, 0}) != 0) return 65;
    vm.baldr_sky = false;
    if (run(0xfa, {50, 300, 100, 1}) != 0) return 66;
    if (run(0x111, {}) != 0) return 67;
    vm.baldr_sky = true;
    return 0;
}
