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
    return 0;
}
