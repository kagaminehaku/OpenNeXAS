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
    return 0;
}
