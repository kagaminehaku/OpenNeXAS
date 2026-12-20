// Standalone checks for the pure combat scheduling primitive (no wiring).
// Build: c++ -std=c++17 -Wall -Wextra -I src/OpenNeXAS.Core/src tests/baldr_combat_clock.cpp -o baldr_combat_clock
// Evidence: schedule 0x5eb77d..0x5eb8dc in 0x5eb440; gate 0x41df20 @0x5eb8b0.

#include "games/baldr/combat_clock.h"

#include <cstdint>
#include <iostream>

namespace {
int checks = 0, failures = 0;
void expect(const char* name, bool ok) {
    ++checks;
    if (!ok) ++failures;
    std::cout << (ok ? "PASS " : "FAIL ") << name << "\n";
}
using nexas::baldr_combat::PassGateInputs;
using nexas::baldr_combat::ScheduleInputs;
using nexas::baldr_combat::pass_gate;
using nexas::baldr_combat::schedule;

ScheduleInputs active() { return {true, 2, true, false, false, 0, 0}; }
PassGateInputs gate_open() { return {true, false, false, false, true}; }
} // namespace

int main() {
    // Half-rate explicit phases: false runs, true skips and resets.
    auto r = schedule(active(), false);
    expect("half false runs", r.passes == 1 && !r.skip_frame && r.half_phase_after);
    r = schedule(active(), r.half_phase_after);
    expect("half next skips", r.passes == 0 && r.skip_frame && !r.half_phase_after);

    // Speeds: 2=>2, 3=>4, others=>1; phase preserved across trips.
    for (auto [speed, want] : {std::pair{2, 2}, {3, 4}, {1, 1}, {4, 1}, {-1, 1}}) {
        auto in = active();
        in.speed = speed;
        auto s = schedule(in, true);
        expect("speed passes+phase kept", s.passes == want && s.half_phase_after && !s.skip_frame);
    }
    {
        auto in = active();
        in.speed = 2;
        bool kept = schedule(in, true).half_phase_after;
        in.speed = 0;
        expect("phase survives speed trip", kept && schedule(in, kept).skip_frame);
    }

    // Inactive (no holder / kind 0): prev98+1, speed+phase bypassed.
    for (auto prev : {std::int32_t{9}, std::int32_t{0}}) {
        auto in = active();
        in.holder_active = false;
        in.prev98 = prev;
        auto s = schedule(in, true);
        expect("inactive prev98+1", s.passes == prev + 1 && s.half_phase_after && !s.skip_frame);
    }
    {
        auto in = active();
        in.kind = 0;
        in.prev98 = -1;
        expect("prev98 -1 zero passes", schedule(in, false).passes == 0);
        in.prev98 = INT32_MAX;
        expect("prev98 INT32_MAX zero", schedule(in, false).passes == 0);
        in.prev98 = INT32_MAX - 1;
        expect("prev98 INT32_MAX-1 ok", schedule(in, false).passes == INT32_MAX);
    }

    // Overrides: byte525/blockers force 1 pass, phase kept, no skip.
    for (int which = 0; which < 3; ++which) {
        auto in = active();
        if (which == 0) in.byte525 = false;
        if (which == 1) in.blocked_ac = true;
        if (which == 2) in.blocked_a0 = true;
        auto s = schedule(in, true);
        expect("override forces 1", s.passes == 1 && !s.skip_frame && s.half_phase_after);
    }

    // Gate predicate corners.
    expect("gate open", pass_gate(gate_open(), true));
    for (int which = 0; which < 4; ++which) {
        auto g = gate_open();
        if (which == 0) g.holder_active = false;
        if (which == 1) g.blocked_a0 = true;
        if (which == 2) g.blocked_ac = true;
        if (which == 3) g.blocked_94 = true;
        expect("gate blocker closes", !pass_gate(g, true));
    }
    {
        auto g = gate_open();
        g.e1cc_is_zero = false;
        expect("gate e1cc required", !pass_gate(g, true));
        expect("gate e1cc arg0 exempt", pass_gate(g, false));
    }

    // Gate re-evaluated per pass: blocker appearing mid-loop stops later passes.
    {
        auto in = active();
        in.speed = 3;
        auto s = schedule(in, false);
        int updates = 0;
        for (int i = 0; i < s.passes; ++i) {
            auto g = gate_open();
            if (i == 2) g.blocked_94 = true;
            if (pass_gate(g, true)) ++updates;
        }
        expect("gate per-pass recheck", s.passes == 4 && updates == 3);
    }

    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
