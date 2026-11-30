#include "script_program.h"
#include "opcodes.h"
#include "script.h"
#include "text.h"

#include <algorithm>

namespace nexas {

std::unique_ptr<ScriptProgram> ScriptProgram::load(const std::string& name, const uint8_t* data, size_t size) {
    auto script = Script::parse(data, size);
    if (!script) return nullptr;

    auto program = std::make_unique<ScriptProgram>();
    program->name = name;
    const auto& codes = script->codes();
    program->ops.reserve(codes.size());
    program->operands.reserve(codes.size());
    for (const auto& c : codes) {
        program->ops.push_back(c.opcode);
        program->operands.push_back(c.operand);
    }
    program->strings.reserve(script->strings().size());
    for (const auto& s : script->strings()) program->strings.push_back(sjis_to_utf8(s));
    program->analyse();
    return program;
}

const std::string& ScriptProgram::str(int index) const {
    static const std::string empty;
    return index >= 0 && index < static_cast<int>(strings.size()) ? strings[index] : empty;
}

void ScriptProgram::analyse() {
    uint32_t r0 = 0;
    std::vector<uint32_t> args;
    for (size_t i = 0; i < ops.size(); ++i) {
        switch (ops[i]) {
        case op::FuncStart:
            functions.emplace(static_cast<int>(operands[i]), static_cast<int>(i));
            function_starts.push_back(static_cast<int>(i));
            break;
        case op::LoadImm:
            r0 = operands[i];
            break;
        case op::PushArg:
            args.push_back(r0);
            break;
        case op::Call: {
            size_t argc = operands[i] >> 16;
            if ((operands[i] & 0xffff) == builtin::CallLocal && argc > 0 && args.size() >= argc)
                local_call_targets.insert(static_cast<int>(args[args.size() - argc]));
            args.resize(args.size() - std::min(argc, args.size()));
            break;
        }
        }
    }

    for (const auto& [number, start] : functions) {
        std::vector<int> slots;
        for (int i = start - 1; i >= 0 && ops[i] == op::LoadImm; --i) {
            if (static_cast<int>(operands[i]) == number) {
                std::reverse(slots.begin(), slots.end());
                function_params[number] = slots;
                break;
            }
            slots.push_back(static_cast<int>(operands[i]));
        }
    }
}

} // namespace nexas
