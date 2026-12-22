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

    auto& s = scene.screen;
    // BALDR SKY Steam 0x0ff screen zoom -> Dive1 slot 0x0fd (0x5f50c4 -> 0x5ebd60 -> 0x5c26d0):
    // time 50 frames is 30 frames = 500 ms; every call bumps the serial so Game::present
    // restarts all four axes from their current values even for a repeated target.
    const int64_t zoom_serial0 = s.zoom_serial;
    if (run(0x0ff, {50, 120, 120, 500, 200, 0}) != 0 || s.zoom_x != 1.2 ||
        s.zoom_y != 1.2 || s.cx != 500 || s.cy != 200 || s.zoom_ms != 500 ||
        s.zoom_easing != 0 || s.zoom_serial != zoom_serial0 + 1) return 140;
    if (run(0x0ff, {0, 120, 120, 500, 200, 0}) != 0 ||
        s.zoom_serial != zoom_serial0 + 2 || s.zoom_ms != 0) return 141;
    if (run(0x0ff, {0x10000 | 50, 120, 120, 500, 200, 0}) != 0 ||
        s.zoom_serial != zoom_serial0 + 3 || s.zoom_ms != 500 || s.zoom_easing != 1) return 142;
    // Other Majikoi-family profiles keep the existing behavior (serial unchanged).
    vm.baldr_sky = false;
    if (run(0x0ff, {50, 150, 150, static_cast<uint32_t>(-999999), static_cast<uint32_t>(-999999), 0}) != 0 || s.zoom_x != 1.5 ||
        s.zoom_y != 1.5 || s.cx != 400 || s.cy != 300 || s.zoom_serial != zoom_serial0 + 3) return 143;
    vm.baldr_sky = true;
    s.zoom_x = s.zoom_y = 1;
    s.cx = 400;
    s.cy = 300;
    s.zoom_ms = 0;
    s.zoom_easing = 0;
    if (run(0x103, {100, 4, 45, 4, 0}) != 0 || s.trail_angle != 8192 ||
        s.trail_speed != 4 || s.trail_alpha != 51 || s.trail_ms != 1000) return 1;
    if (run(0x104, {30, 3, 2, 1}) != 300 || s.trail_zoom != 2 ||
        s.trail_angle != 0 || s.trail_speed != 0) return 2;
    if (run(0x103, {0x10000 | 20, 6, 225, 6, 1}) != 200 || s.trail_angle != 40960 ||
        s.trail_speed != 6 || s.trail_zoom != 0 || s.trail_easing != 1) return 3;
    if (run(0x103, {50, 0, 0, 0, 0}) != 0 || s.trail_alpha != 256 ||
        s.trail_angle != 0 || s.trail_speed != 0) return 4;

    // BALDR SKY Steam 0x106 -> Dive1 table[0x104] 0x5f51a1 -> 0x5ebfa0 -> 0x5c3310:
    // (time, level, wait), type 0x11; waits when arg2 != 0 (0x5ebfbd..0x5ebfce). Time is
    // plain frames ((v & 0xffff) * 3 / 5, 1 stays 1) with easing bits 0x10000 / 0x20000
    // (starters 0x4550e0 / 0x432520 / 0x429f00 in 0x5c3310), like 0x103/0x104 above.
    if (run(0x106, {50, 16, 1}) != 500 || s.mosaic_level != 16 || s.mosaic_ms != 500 ||
        s.mosaic_easing != 0) return 50;
    if (run(0x106, {0, 32, 0}) != 0 || s.mosaic_level != 32 || s.mosaic_ms != 0) return 51;
    if (run(0x106, {0x10000u | 20, 8, 1}) != 200 || s.mosaic_level != 8 ||
        s.mosaic_easing != 1) return 52;
    if (run(0x106, {0x20000u | 20, 4, 0}) != 0 || s.mosaic_level != 4 ||
        s.mosaic_easing != 2) return 53;
    if (run(0x106, {1, 2, 1}) != 16 || s.mosaic_level != 2) return 54;
    if (run(0x106, {0, 0, 0}) != 0 || s.mosaic_level != 0) return 55;
    // Every call bumps the serial, so the game restarts the tween even for a same-level
    // re-call (the exe starters always run from the current counter value).
    auto serial_before = s.mosaic_serial;
    if (run(0x106, {0, 16, 0}) != 0 || s.mosaic_serial != serial_before + 1) return 58;
    if (run(0x106, {0, 16, 0}) != 0 || s.mosaic_serial != serial_before + 2) return 59;
    if (run(0x106, {0, 0, 0}) != 0 || s.mosaic_level != 0) return 60;
    if (vm.unhandled().count(0x106)) return 56;
    vm.baldr_sky = false; // other profiles have no 0x106 case and keep returning 0
    if (run(0x106, {50, 16, 1}) != 0 || s.mosaic_level != 0) return 57;
    vm.baldr_sky = true;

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
    // Majikoi's 0x160 (dispatcher case 0x160) is the same.
    vm.baldr_sky = false;
    int majikoi_read = flag_roundtrip(23, 1, 0);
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

    // BALDR SKY 0x176 PlaySeChannelEx -> Dive1 slot 0x174 (0x5f5d73 -> 0x61cdc0):
    // (ch, name, fade, volume, start, pan, pitch %, once). Ctor 0x5fc600 uses arg2 as
    // the fade (raw 1/100 s converted to frames at 0x5fc9e9), arg3 as volume and arg6
    // as pitch; the loop record stores arg3 at +0x44 and arg6 at +0x4c. Pan (arg5) is
    // not modelled. The Majikoi family shares it (0x44ab40).
    se_reset();
    if (run(0x175, {3, 0, 90, 0, 110, 0}) != 0) return 50;
    if (scene.pending_audio.empty() || scene.pending_audio.back().pitch != 110) return 51;
    if (!scene.looping_se.count(3) || scene.looping_se.at(3).volume != 90 ||
        scene.looping_se.at(3).pitch != 110) return 57;
    // 0x178 FadeSeVolume updates the saved volume only; the saved pitch is kept.
    if (run(0x178, {3, 50, 40}) != 0) return 59;
    if (scene.looping_se.at(3).volume != 40 || scene.looping_se.at(3).pitch != 110) return 60;
    se_reset();
    if (run(0x176, {2, 0, 200, 70, 0, 0, 80, 0}) != 0) return 52;
    if (!scene.looping_se.count(2) || scene.pending_audio.empty()) return 53;
    {
        const auto& a = scene.pending_audio.back();
        if (!a.loop || a.volume != 70 || a.fade_ms != 2000 || a.pitch != 80) return 54;
    }
    if (scene.looping_se.at(2).volume != 70 || scene.looping_se.at(2).pitch != 80) return 58;
    // Observed pitch extremes in the supported scripts are 10..140; both persist
    // verbatim. An out-of-ceiling script pitch is clamped at store time so a
    // capture can never produce a value restore would reject.
    se_reset();
    if (run(0x176, {5, 0, 0, 100, 0, 0, 140, 0}) != 0) return 62;
    if (!scene.looping_se.count(5) || scene.looping_se.at(5).pitch != 140) return 62;
    se_reset();
    if (run(0x176, {5, 0, 0, 100, 0, 0, 10, 0}) != 0) return 63;
    if (scene.looping_se.at(5).pitch != 10) return 63;
    se_reset();
    if (run(0x175, {6, 0, 100, 0, 2147483647, 0}) != 0) return 64;
    if (!scene.looping_se.count(6) || scene.looping_se.at(6).pitch != 1000) return 64;
    se_reset();
    vm.baldr_sky = false;
    if (run(0x176, {2, 0, 200, 70, 0, 0, 80, 0}) != 0) return 55;
    if (scene.pending_audio.empty()) return 56;
    {
        const auto& a = scene.pending_audio.back();
        if (!a.loop || a.volume != 70 || a.fade_ms != 2000 || a.pitch != 80) return 56;
    }
    // Every game of the Majikoi family keeps a loop's pitch for its saves (0x62f484).
    se_reset();
    vm.baldr_sky = false;
    if (run(0x175, {4, 0, 90, 0, 110, 0}) != 0) return 61;
    if (!scene.looping_se.count(4) || scene.looping_se.at(4).pitch != 110 ||
        scene.pending_audio.empty() || scene.pending_audio.back().pitch != 110) return 61;
    vm.baldr_sky = true;

    // BALDR SKY 0x18f StopBgm2Now -> Dive1 table slot 0x18d (0x5f5fb0 -> 0x5f04e0):
    // zero args, clears the BGM2 row/volume [0x824184]/[0x824188] and releases the
    // BGM2 object [0x9c8cc0] (tail 0x58d0d0, vtbl+0x2c), no wait. Mirrors 0x18e
    // StopBgmNow (slot 0x18c -> 0x5f04b0, [0x82416c]/[0x824170], tail 0x58d0b0).
    se_reset();
    if (run(0x181, {15, 100, 100, 0, 100, 0, 0}) != 0) return 70;
    if (scene.pending_audio.empty() || scene.pending_audio.back().kind != AudioKind::Bgm2 ||
        !scene.pending_audio.back().has_name) return 71;
    scene.pending_audio.clear();
    if (run(0x18f, {}) != 0) return 72;
    if (vm.unhandled().count(0x18f)) return 73;
    if (scene.pending_audio.size() != 1) return 74;
    {
        const auto& a = scene.pending_audio.back();
        if (a.kind != AudioKind::Bgm2 || a.has_name || a.fade_ms != 0) return 75;
    }
    // Other profiles have no 0x18f case and keep returning 0 without audio.
    se_reset();
    vm.baldr_sky = false;
    if (run(0x18f, {}) != 0) return 76;
    if (!scene.pending_audio.empty()) return 77;
    vm.baldr_sky = true;

    // BALDR SKY combat difficulty: Steam 0x1e8 setter (1 arg) -> Dive1 table[0x1db]
    // 0x41c201 -> 0x587260 stores the raw arg to [0x76d43c]; Steam 0x1e9 getter
    // (0 args) -> Dive1 table[0x1dc] 0x41c219 -> 0x587270 returns [0x76d43c]
    // (no xor). Default 2 (0x58dbe8 mov ecx,2 -> 0x58dc54 store). Neighbours
    // Dive1 0x1d8-0x1e1 argc 0,1,1,1,0,2,4,0,1,1 match Steam 0x1e5-0x1ee (10 ids), fixing
    // this local alignment (not a global shift).
    auto difficulty_value = [&](int setter_arg) {
        auto emit = [&](uint32_t opcode, uint32_t operand) {
            program.ops.push_back(opcode);
            program.operands.push_back(operand);
        };
        program.ops = {op::FuncStart};
        program.operands = {0};
        if (setter_arg >= 0) {
            emit(op::LoadImm, static_cast<uint32_t>(setter_arg));
            emit(op::PushArg, 0);
            emit(op::Call, 0x1e8u | (1u << 16));
        }
        emit(op::Call, 0x1e9u);
        emit(op::Push, 0);
        emit(op::LoadImm, 7);
        emit(op::PushArg, 0);
        emit(op::Pop, 0);
        emit(op::PushArg, 0);
        emit(op::Call, 0x15eu | (2u << 16));
        emit(op::Return, 0);
        if (!vm.start("test", 0)) return -1;
        auto wait = vm.run();
        return wait.kind == WaitKind::Ended ? vm.read_sys_var(7) : -2;
    };
    if (difficulty_value(-1) != 2) return 78; // exe default before any setter
    if (difficulty_value(4) != 4) return 79;  // setter -> getter, raw store
    if (difficulty_value(1) != 1) return 80;  // the one shipped setter argument
    if (vm.unhandled().count(0x1e8) || vm.unhandled().count(0x1e9)) return 81;
    // Bound source (game-layer settings linkage): live read/write with no
    // cached field -- the fallback field holds 1 at this point, so a bound
    // value of 3 can only come from the source, and the setter writes it.
    {
        std::map<int, int> opts{{660, 3}};
        vm.battle_difficulty_get = [&] {
            auto it = opts.find(660);
            return it == opts.end() ? 2 : it->second;
        };
        vm.battle_difficulty_set = [&](int v) { opts[660] = v; };
        if (difficulty_value(-1) != 3) return 82;
        if (difficulty_value(0) != 0 || opts[660] != 0) return 83;
        vm.battle_difficulty_get = nullptr;
        vm.battle_difficulty_set = nullptr;
    }
    // Config lifetime: a script reset does not clear the fallback store.
    if (difficulty_value(4) != 4) return 84;
    vm.reset_state();
    if (difficulty_value(-1) != 4) return 85;
    // Other profiles have no 0x1e8/0x1e9 case: results stay 0 and the
    // BALDR store is untouched by a Majikoi-profile setter call.
    vm.baldr_sky = false;
    if (difficulty_value(3) != 0) return 86;
    vm.baldr_sky = true;
    if (difficulty_value(-1) != 4) return 87;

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

    // BALDR SKY 0x10c -> Dive1 table[0x10a] 0x5f5290 -> 0x5ec1d0: zero-arg screen
    // wait type 2 (wait state 0x80 at 0x76faa4, type at +0x150). Steam 0x0f5
    // (0x5ec5f0) sets the same type at 0x5ec671, and the wait finishes when the
    // amplitude tween +0x1a4 is done (0x5f70c7 -> 0x4311d0). The builtin waits for
    // whatever remains of an active shake, and does nothing when none is active.
    {
        int64_t now = 0;
        vm.clock = [&] { return now; };
        auto count_10c = [&] {
            return vm.unhandled().count(0x10c) ? vm.unhandled().at(0x10c) : 0;
        };
        auto begin_seq = [&] {
            program.ops = {op::FuncStart};
            program.operands = {0};
        };
        auto call = [&](uint32_t id, std::initializer_list<uint32_t> args) {
            for (auto value : args) {
                program.ops.insert(program.ops.end(), {op::LoadImm, op::PushArg});
                program.operands.insert(program.operands.end(), {value, 0});
            }
            program.ops.push_back(op::Call);
            program.operands.push_back(id | (uint32_t(args.size()) << 16));
        };
        auto call0 = [&](uint32_t id) {
            program.ops.push_back(op::Call);
            program.operands.push_back(id);
        };
        auto finish = [&]() -> VmWait {
            program.ops.push_back(op::Return);
            program.operands.push_back(0);
            if (!vm.start("test", 0)) {
                VmWait bad;
                bad.kind = WaitKind::Ended;
                bad.ms = -1;
                return bad;
            }
            return vm.run();
        };
        const int u0 = count_10c();

        // Remaining wait: 50 -> 30 frames / 500 ms; 100 -> 60 frames / 1000 ms.
        begin_seq(); call(0x0f5, {50, 1, 8, 1, 0}); call0(0x10c);
        auto w = finish();
        if (w.kind != WaitKind::Time || w.ms != 500) return 100;
        begin_seq(); call(0x0f5, {100, 1, 32, 1, 0}); call0(0x10c);
        w = finish();
        if (w.kind != WaitKind::Time || w.ms != 1000) return 101;
        if (count_10c() != u0) return 102;

        // Non-waiting shake alone, then 0x10c after 200 ms: 300 ms remains.
        begin_seq(); call(0x0f5, {50, 1, 8, 1, 0});
        w = finish();
        if (w.kind != WaitKind::Ended || w.ms != 0) return 103;
        now = 200;
        begin_seq(); call0(0x10c);
        w = finish();
        if (w.kind != WaitKind::Time || w.ms != 300) return 104;

        // After the shake's 500 ms deadline, 0x10c is an empty wait.
        now = 0;
        begin_seq(); call(0x0f5, {50, 1, 8, 1, 0});
        w = finish();
        now = 600;
        begin_seq(); call0(0x10c);
        w = finish();
        if (w.kind != WaitKind::Ended || w.ms != 0) return 105;

        // Direct 0x0f5 wait=1: 500 ms, then resuming at +250 ms leaves 250 ms
        // through 0x10c, and the final resume ends.
        now = 0;
        begin_seq(); call(0x0f5, {50, 1, 8, 1, 1}); call0(0x10c);
        program.ops.push_back(op::Return); program.operands.push_back(0);
        if (!vm.start("test", 0) || (w = vm.run()).kind != WaitKind::Time || w.ms != 500) return 106;
        now = 250;
        w = vm.run();
        if (w.kind != WaitKind::Time || w.ms != 250) return 107;
        now = 500;
        w = vm.run();
        if (w.kind != WaitKind::Ended || w.ms != 0) return 108;

        // Direct 100-frame wait remains 1000 ms; a following 0x10c consumes it.
        now = 0;
        if (run(0x0f5, {100, 1, 32, 1, 1}) != 1000) return 109;
        begin_seq(); call0(0x10c);
        w = finish();

        // Empty: 0x10c with no shake does not wait or become unhandled.
        now = 0;
        const int u1 = count_10c();
        begin_seq(); call0(0x10c);
        w = finish();
        if (w.kind != WaitKind::Ended || w.ms != 0) return 110;
        if (count_10c() != u1) return 111;

        // Endless shake (time 0) has a completed tween, so 0x10c does not wait.
        begin_seq(); call(0x0f5, {0, 1, 8, 1, 0}); call0(0x10c);
        w = finish();
        if (w.kind != WaitKind::Ended || w.ms != 0) return 112;

        // Type isolation: 0x10c waits only for type 2 (500 ms), leaving the
        // 300 ms wave wait (type 3) for 0x10d.
        now = 0;
        const int u2 = count_10c();
        begin_seq(); call(0x0f6, {30, 8, 4, 2, 0}); call(0x0f5, {50, 1, 8, 1, 0});
        call0(0x10c); call0(0x10d);
        program.ops.push_back(op::Return); program.operands.push_back(0);
        if (!vm.start("test", 0) || (w = vm.run()).kind != WaitKind::Time || w.ms != 500) return 113;
        w = vm.run();
        if (w.kind != WaitKind::Time || w.ms != 300) return 114;
        w = vm.run();
        if (count_10c() != u2) return 115;

        // Type isolation when only another screen wait is active: 0x10c is empty
        // and does not consume the 300 ms wave wait left for 0x10d.
        now = 0;
        begin_seq(); call(0x0f6, {30, 8, 4, 2, 0}); call0(0x10c);
        w = finish();
        if (w.kind != WaitKind::Ended || w.ms != 0) return 116;
        if (run(0x10d, {}) != 300) return 117;

        // Profile isolation: outside BALDR SKY, 0x10c stays unhandled and does not
        // wait even after an active screen shake.
        now = 0;
        vm.baldr_sky = false;
        const int u3 = count_10c();
        begin_seq(); call(0x0f5, {50, 1, 8, 1, 0}); call0(0x10c);
        w = finish();
        if (w.kind != WaitKind::Ended || w.ms != 0) return 118;
        if (count_10c() != u3 + 1) return 119;
        vm.baldr_sky = true;
        vm.clock = nullptr;
    }

    // BALDR SKY immediate persistence gate (Dive1 0x61d6f0/0x61d7a0/0x61d850/0x61d900/0x61d9b0
    // -> 0x58e880; 0x168 has 0 shipped setter sites, its paired getter 0x169 is live): a changed
    // value with a nonzero third argument invokes the save callback synchronously; unchanged
    // values and a zero/missing save argument do not. Majikoi's 0x160 is the same; the lists
    // of other profiles keep their direct assignment and never call it.
    int save_calls = 0;
    auto arm_save = [&] { save_calls = 0; vm.on_global_save = [&] { ++save_calls; }; };
    arm_save();
    if (run(0x160, {100, 1, 1}) != 0 || save_calls != 1 || vm.read_global_flag(100) != 1) return 120;
    save_calls = 0;
    if (run(0x160, {100, 1, 1}) != 0 || save_calls != 0 || vm.read_global_flag(100) != 1) return 121;
    save_calls = 0;
    if (run(0x160, {100, 0, 1}) != 0 || save_calls != 1 || vm.read_global_flag(100) != 0) return 122;
    save_calls = 0;
    if (run(0x160, {101, 1, 0}) != 0 || save_calls != 0 || vm.read_global_flag(101) != 1) return 123;
    save_calls = 0;
    if (run(0x160, {101, 0}) != 0 || save_calls != 0 || vm.read_global_flag(101) != 0) return 124;
    save_calls = 0;
    if (run(0x160, {102, 1, 0}) != 0 || run(0x160, {102}) != 0 || save_calls != 0 ||
        vm.read_global_flag(102) != 0) return 125;
    vm.on_global_save = nullptr;
    if (run(0x160, {103, 1, 1}) != 0 || vm.read_global_flag(103) != 1) return 126;
    arm_save();
    vm.baldr_sky = false;
    const int non_baldr_flag_wait = run(0x160, {104, 5, 0});
    const int non_baldr_flag_value = vm.read_global_flag(104);
    vm.baldr_sky = true;
    if (non_baldr_flag_wait != 0 || save_calls != 0 || non_baldr_flag_value != 5) return 127;

    for (int id : {0x162, 0x164, 0x166, 0x168}) {
        save_calls = 0;
        if (run(id, {500, 1, 1}) != 0 || save_calls != 1 || vm.read_global_list(id, 500) != 1) return 128;
    }
    for (int id : {0x162, 0x164, 0x166, 0x168}) {
        save_calls = 0;
        if (run(id, {500, 1, 1}) != 0 || save_calls != 0 || vm.read_global_list(id, 500) != 1) return 129;
    }
    for (int id : {0x162, 0x164, 0x166, 0x168}) {
        save_calls = 0;
        if (run(id, {500, 0, 1}) != 0 || save_calls != 1 || vm.read_global_list(id, 500) != 0) return 130;
    }
    for (int id : {0x162, 0x164, 0x166, 0x168}) {
        save_calls = 0;
        if (run(id, {501, 1, 0}) != 0 || save_calls != 0 || vm.read_global_list(id, 501) != 1) return 131;
    }
    for (int id : {0x162, 0x164, 0x166, 0x168}) {
        save_calls = 0;
        if (run(id, {501, 0}) != 0 || save_calls != 0 || vm.read_global_list(id, 501) != 0) return 132;
    }
    for (int id : {0x162, 0x164, 0x166, 0x168}) {
        save_calls = 0;
        if (run(id, {502}) != 0 || save_calls != 0 || vm.read_global_list(id, 502) != 0) return 133;
    }
    for (int id : {0x162, 0x164, 0x166, 0x168}) {
        save_calls = 0;
        if (run(id, {502, 1}) != 0 || save_calls != 0 || vm.read_global_list(id, 502) != 1) return 134;
    }
    vm.on_global_save = nullptr;
    for (int id : {0x162, 0x164, 0x166, 0x168}) {
        if (run(id, {503, 1, 1}) != 0 || vm.read_global_list(id, 503) != 1) return 135;
    }
    arm_save();
    vm.baldr_sky = false;
    for (int id : {0x162, 0x164, 0x166, 0x168}) {
        save_calls = 0;
        if (run(id, {504, 1, 1}) != 0 || run(id, {504, 1, 1}) != 0 || save_calls != 0 ||
            vm.read_global_list(id, 504) != 1) {
            vm.baldr_sky = true;
            return 136;
        }
    }
    vm.baldr_sky = true;
    int stale_calls = 0, fresh_calls = 0;
    vm.on_global_save = [&] { ++stale_calls; };
    vm.on_global_save = [&] { ++fresh_calls; };
    if (run(0x160, {106, 1, 1}) != 0 || stale_calls != 0 || fresh_calls != 1) return 137;
    vm.on_global_save = nullptr;
    fresh_calls = 0;
    vm.on_global_save = [&] { ++fresh_calls; };
    if (run(0x166, {505, 1, 1}) != 0 || fresh_calls != 1 || vm.read_global_list(0x166, 505) != 1) return 138;
    fresh_calls = 0;
    if (run(0x168, {506, 1, 1}) != 0 || fresh_calls != 1 || vm.read_global_list(0x168, 506) != 1) return 139;
    fresh_calls = 0;
    if (run(0x168, {506, 1, 1}) != 0 || fresh_calls != 0 || vm.read_global_list(0x168, 506) != 1) return 139;
    fresh_calls = 0;
    if (run(0x168, {506, 0, 0}) != 0 || fresh_calls != 0 || vm.read_global_list(0x168, 506) != 0) return 139;
    vm.on_global_save = nullptr;
    return 0;
}
