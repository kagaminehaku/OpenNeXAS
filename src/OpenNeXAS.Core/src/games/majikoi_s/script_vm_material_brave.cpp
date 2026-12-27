// Material Brave's own builtins, 0x1ad .. 0x303 (MaterialBrave.exe 0x4f68c2, table 0x4fc95c): the days of a chapter, the
// free time, the exploring of the island and its battles. The days are counted as the engine counts them, for they choose
// which part of the story comes next. The free time, the exploring and the battles are not there: the script goes on as if
// the player had walked to every place where the story waits, one after the other, and had won.
#include "script_vm.h"
#include "vm/script_vm_shared.h"
#include "opcodes.h"

#include <vector>

namespace nexas {
namespace {

// Kept with フラグ, far from the numbers the scripts use, so that they are saved with it.
constexpr int Chapter = 0x4d420000; // [0x7f2bb4]
constexpr int Day = Chapter + 1;    // [0x7f2bb8]
constexpr int DaysLeft = Chapter + 2; // [0x7f629c]
constexpr int FirstEvent = Chapter + 0x100, LastEvent = Chapter + 0x1ff; // function << 8 | kind

enum EventKind { AskedToStop = 0, OutOfStamina = 1, ReachedPlace = 3, Found = 7, Won = 9 };

} // namespace

std::optional<bool> ScriptVm::call_builtin_material_brave(const ScriptProgram& prog, uint32_t id, const std::vector<Arg>& args,
                                                          VmWait& wait) {
    auto I = [&](size_t i) { return i < args.size() ? args[i].value : 0; };
    auto events = [&] {
        return std::pair{sys_vars_.lower_bound(FirstEvent), sys_vars_.upper_bound(LastEvent)};
    };
    auto forget = [&](int function) {
        for (auto [it, end] = events(); it != end;)
            it = it->second >> 8 == function ? sys_vars_.erase(it) : std::next(it);
    };
    switch (id) {
    case 0x1ad: // a chapter begins
        sys_vars_[Chapter] = I(0);
        sys_vars_[Day] = 1;
        return false;
    case 0x1ae: r_[0] = sys_vars_[Chapter]; return false;
    case 0x1b1: sys_vars_[Day] = I(0); return false;
    case 0x1b2: r_[0] = sys_vars_[Day]; return false;
    case 0x2d1: ++sys_vars_[DaysLeft]; return false;
    case 0x2d2: --sys_vars_[DaysLeft]; return false;
    case 0x2d3: sys_vars_[DaysLeft] = I(0); return false;
    case 0x2d4: r_[0] = sys_vars_[DaysLeft]; return false;

    case 0x1c3: r_[0] = 1; return false; // a yes / no question about exploring
    case 0x1c8: // (5, -1): the free time of a day. The day ends (DayFlow.bin #3).
        if (I(0) != 5) return false;
        --sys_vars_[DaysLeft];
        args_.insert(args_.end(), {Arg{alloc_str("DayFlow.bin"), true}, Arg{3, false}, Arg{1, false}});
        return call_builtin_majikoi_s(prog, 0x03d, 3, wait);

    case 0x2b7: { // (function, once, kind, two values): what an event of the exploring calls
        auto [begin, end] = events();
        const int next = begin == end ? FirstEvent : std::prev(end)->first + 1;
        if (next <= LastEvent) sys_vars_[next] = I(0) << 8 | (I(2) & 0xff);
        return false;
    }
    case 0x2b9: forget(I(0)); return false;
    case 0x2b0: { // the exploring is over
        auto [begin, end] = events();
        sys_vars_.erase(begin, end);
        return false;
    }
    case 0x2bc: { // the function of the event that ended the last walk
        // The places of the story first, then what ends the exploring.
        auto ends = [&](int function) {
            auto f = prog.functions.find(function);
            if (f == prog.functions.end()) return false;
            for (size_t i = f->second + 1; i < prog.ops.size() && prog.ops[i] != op::FuncStart; ++i)
                if (prog.ops[i] == op::Call && (prog.operands[i] & 0xffff) == 0x2b0) return true;
            return false;
        };
        int best = -1, best_rank = 99;
        for (auto [it, end] = events(); it != end; ++it) {
            const int function = it->second >> 8, kind = it->second & 0xff;
            if (!prog.functions.count(function) && function > 99) continue; // small numbers are answers the caller looks at
            const int rank = kind == ReachedPlace ? 0
                             : ends(function)     ? 1
                             : kind == Won        ? 2
                             : kind == Found      ? 3
                             : kind == OutOfStamina ? 4
                             : kind == AskedToStop  ? 5
                                                    : 99;
            if (rank < best_rank) best = function, best_rank = rank;
        }
        if (best >= 0) forget(best);
        else
            for (const auto& [function, start] : prog.functions)
                if (ends(function)) {
                    best = function;
                    break;
                }
        r_[0] = best;
        return false;
    }
    default: return std::nullopt;
    }
}

} // namespace nexas
