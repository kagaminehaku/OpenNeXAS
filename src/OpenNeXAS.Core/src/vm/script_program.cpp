#include "script_program.h"
#include "baldr_dive1.h"
#include "baldr_kin.h"
#include "fossette.h"
#include "opcodes.h"
#include "parfait_remake.h"
#include "platinum.h"
#include "profile.h"
#include "script.h"
#include "text.h"

#include <algorithm>

namespace nexas {

static uint32_t normalize_opcode(uint32_t opcode, Generation generation) {
    // Parfait (2005) and Aozora (2006) predated Mod (13), BitXor (19) and BitNot (20):
    // 0..12 match Majikoi; 13..17 are +1 (StoreVar..BitAnd); 18..40 are +3 (CmpLe..LogicNot).
    if (generation == Generation::Aozora || generation == Generation::Parfait) {
        if (opcode >= 18) return opcode + 3;
        if (opcode >= 13) return opcode + 1;
    }
    // Majikoi A (EXE A-1 0x591270, 69-case switch, table 0x5920f8; cases checked against Majikoi S's
    // 0x4e5920): 0..46 match S. A inserts an unsigned R0 = R1 >> R0 at 47 and an unsigned var >>= at 58,
    // so A's 48..57 are S's 47..56 (AddVar..ShlVar; DATA: 1,134 uses of 48 = AddVar, 14 of 49 = SubVar,
    // 45 of 55 = XorVar). 59..62 fall to the switch default, and 63..68 are S's 61..66.
    if (generation == Generation::MajikoiA) {
        if (opcode == 47) return op::ShrUnsigned;
        if (opcode >= 48 && opcode <= 57) return opcode - 1;
        if (opcode == 58) return op::ShrUnsignedVar;
        if (opcode >= 59 && opcode <= 62) return op::NoOp;
        if (opcode >= 63 && opcode <= 68) return opcode - 2;
        // Parfait Remake: 69 and 70 have no case, 71 and 72 check an argument against its least and greatest value and
        // only report one outside them (0x749d5c).
        if (opcode >= 69 && opcode <= 72) return op::NoOp;
    }
    return opcode;
}

// The engines of the single editions of Majikoi A had fewer builtins than the 2016 one (dispatcher 0x49cd06, 451 cases,
// table 0x4a7b50), and each new one moved the ids after it up. EXE (main.bin of each edition, the handlers compared in
// order, no other difference): A-1 0x582ed8 441 cases, A-2 0x584804 443, A-3 0x586d14 445, A-4 0x49c146 449.
static uint32_t renumber_call(uint32_t operand, int engine_builtins) {
    static constexpr struct { int builtins; uint32_t first, count; } added[] = {
        {443, 0x026, 1}, {443, 0x06f, 1}, // A-2: ProgramFile, 0x06f
        {445, 0x04c, 2},                  // A-3
        {449, 0x00b, 4},                  // A-4: CodeCrc .. CrcTable
        {451, 0x175, 2},                  // A-5
    };
    uint32_t id = operand & 0xffffu;
    if (id & 0x8000u) return operand; // a script's own function
    if (engine_builtins == GameProfile::SakahariBuiltins) {
        // EXE: Sakahari.exe 0x44d9c8 (table 0x450c3c) against Majikoi's 0x43d72d, handler by handler: these came later.
        for (uint32_t later : {0x02au, 0x02bu, 0x02du, 0x04du, 0x0aau, 0x170u, 0x171u})
            if (id >= later) ++id;
        return (operand & 0xffff0000u) | id;
    }
    if (engine_builtins == GameProfile::FossetteBuiltins) return (operand & 0xffff0000u) | fossette_builtin(id);
    if (engine_builtins == GameProfile::BaldrDiveXBuiltins) return (operand & 0xffff0000u) | baldr_divex_builtin(id);
    if (engine_builtins == GameProfile::CoreDefenderBuiltins) return (operand & 0xffff0000u) | core_defender_builtin(id);
    if (engine_builtins == GameProfile::BaldrDive1Builtins) return (operand & 0xffff0000u) | baldr_dive1_builtin(id);
    if (GameProfile::is_giga(engine_builtins))
        return (operand & 0xffff0000u) | parfait_remake_builtin(giga_builtin(id, engine_builtins / GameProfile::GigaStep));
    for (const auto& a : added)
        if (engine_builtins < a.builtins && id >= a.first) id += a.count;
    return (operand & 0xffff0000u) | id;
}

std::unique_ptr<ScriptProgram> ScriptProgram::load(const std::string& name, const uint8_t* data, size_t size,
                                                   Generation generation, int engine_builtins) {
    if (generation == Generation::Parfait && engine_builtins == GameProfile::PlatinumBuiltins)
        return parse_platinum_script(name, data, size, false);
    if (generation == Generation::Parfait && engine_builtins == GameProfile::ForceBuiltins)
        return parse_platinum_script(name, data, size, true);
    // Up to A-3 the opcodes are Majikoi S's (67 cases): no unsigned shifts yet.
    const Generation opcodes =
        engine_builtins == GameProfile::FossetteBuiltins ? Generation::Aozora :
        generation == Generation::MajikoiA && engine_builtins != 0 && engine_builtins < 449 ? Generation::MajikoiS : generation;
    auto operand_of = [engine_builtins](uint32_t opcode, uint32_t operand) {
        return engine_builtins != 0 && opcode == op::Call ? renumber_call(operand, engine_builtins) : operand;
    };
    // Parfait Remake's only names the two variables all scripts share, in another layout; the others' is empty.
    if ((GameProfile::is_giga(engine_builtins) || engine_builtins == GameProfile::BaldrDiveXBuiltins) && size >= 16 &&
        name == "__global.bin") {
        auto program = std::make_unique<ScriptProgram>();
        program->name = name;
        return program;
    }
    const bool has_str_container = generation == Generation::MajikoiS || generation == Generation::MajikoiA ||
                                   engine_builtins == GameProfile::BaldrDiveXBuiltins;
    auto script = has_str_container ? Script::parse_majikoi_s(data, size)
                                    : Script::parse(data, size);
    if (!script) return nullptr;

    auto program = std::make_unique<ScriptProgram>();
    program->name = name;
    if (has_str_container) {
        const auto& init_codes = script->init_codes();
        program->init_ops.reserve(init_codes.size());
        program->init_operands.reserve(init_codes.size());
        for (const auto& c : init_codes) {
            program->init_ops.push_back(normalize_opcode(c.opcode, opcodes));
            program->init_operands.push_back(operand_of(c.opcode, c.operand));
        }
    }
    const auto& codes = script->codes();
    program->ops.reserve(codes.size());
    program->operands.reserve(codes.size());
    for (const auto& c : codes) {
        program->ops.push_back(normalize_opcode(c.opcode, opcodes));
        program->operands.push_back(operand_of(c.opcode, c.operand));
    }
    TextEncoding text(script->has_header());
    for (const auto& s : script->strings()) text.add(s);
    for (const auto& uf : script->user_functions())
        for (const auto& s : uf.strings) text.add(s);
    program->strings.reserve(script->strings().size());
    for (const auto& s : script->strings()) program->strings.push_back(text.decode(s));
    for (const auto& def : script->function_defs()) {
        program->function_params[def.id] = def.param_vars;
        program->function_defaults[def.id] = def.param_defaults;
    }
    if (has_str_container) {
        for (const auto& uf : script->user_functions()) {
            auto sub = std::make_unique<ScriptProgram>();
            sub->name = name + "#u" + std::to_string(uf.id);
            sub->ops.reserve(uf.codes.size());
            sub->operands.reserve(uf.codes.size());
            for (const auto& c : uf.codes) {
                sub->ops.push_back(normalize_opcode(c.opcode, opcodes));
                sub->operands.push_back(operand_of(c.opcode, c.operand));
            }
            sub->strings.reserve(uf.strings.size());
            for (const auto& s : uf.strings) sub->strings.push_back(text.decode(s));
            program->user_functions[uf.id] = std::move(sub);
        }
    }
    program->analyse(generation, has_str_container);
    return program;
}

const std::string& ScriptProgram::str(int index) const {
    static const std::string empty;
    return index >= 0 && index < static_cast<int>(strings.size()) ? strings[index] : empty;
}

void ScriptProgram::analyse(Generation generation, bool has_function_table) {
    uint32_t call_local_id = GameProfile::rules_for(generation).call_local_builtin;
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
            if ((operands[i] & 0xffff) == call_local_id && argc > 0 && args.size() >= argc)
                local_call_targets.insert(static_cast<int>(args[args.size() - argc]));
            args.resize(args.size() - std::min(argc, args.size()));
            break;
        }
        }
    }

    // The scripts without a function table; in Majikoi S / A only a cut file has none (Script::parse_majikoi_s).
    if (function_params.empty() && !has_function_table) {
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
}

} // namespace nexas
