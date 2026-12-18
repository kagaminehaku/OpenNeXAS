// Majikoi A (2016, Generation::MajikoiA) builtin dispatcher.
// Phase A (data-only): builtins proven from script call patterns across >= 3 scripts forward
// through kMajikoiAIdMap to ScriptVm::call_builtin_majikoi_s without duplicating code.
#include "script_vm.h"
#include "vm/script_vm_shared.h"
#include "opcodes.h"

#include <algorithm>

namespace nexas {
namespace {

struct MajikoiAIdMap {
    uint32_t a_id;
    uint32_t s_id;
};

// Proven {A id, Majikoi S id} map (parsed by cmake/vm_cases.cmake).
static const MajikoiAIdMap kMajikoiAIdMap[] = {
    {0xffffffffu, 0xffffffffu}, // placeholder until Task A5 populates DATA-proven builtins
};

} // namespace

bool ScriptVm::call_builtin_majikoi_a(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    for (const auto& entry : kMajikoiAIdMap) {
        if (entry.a_id != 0xffffffffu && entry.a_id == id)
            return call_builtin_majikoi_s(prog, entry.s_id, argc, wait);
    }

    argc = std::min(argc, static_cast<int>(args_.size()));
    std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);

    r_[0] = 0;
    switch (id) {
    default:
        ++unhandled_[id];
        return false;
    }
}

} // namespace nexas
