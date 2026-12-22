#pragma once

#include <cstdint>

// Pure scheduling segment of Dive1 update 0x5eb440 (0x5eb77d..0x5eb8dc),
// called once per pump completion from 0x5f0ee0. Caller snapshots inputs
// each frame, owns the bool half phase, and re-evaluates pass_gate() per
// pass (exe re-reads gate globals @0x5eb8b0). No player wiring here.
// Limits: exe initial phase is unwritten in ctor 0x5eaa10/init 0x5fa370, so
// phase is an explicit caller input. Speed gate is kind!=0 only (@0x506650
// factory kinds 0..5); no combat-specific kind asserted. The exe skip path
// calls 0x5c7f30(0xce) @0x5eb842; schedule() only reports skip_frame.

namespace nexas::baldr_combat {

struct ScheduleInputs {
    bool holder_active; // [0x76b794] != 0
    int kind;           // [0x76b6dc]
    bool byte525;       // byte [0x76c525] != 0
    bool blocked_ac;    // [0x9c94ac] != 0
    bool blocked_a0;    // [0x9c94a0] != 0
    int speed;          // [0x76f260]
    std::int32_t prev98; // [0x76fa98] leftover from previous pass
};

struct ScheduleResult {
    std::int32_t passes;
    bool skip_frame;
    bool half_phase_after;
};

inline ScheduleResult schedule(const ScheduleInputs& in, bool half_phase) {
    // prev98+1 @0x5eb77e, signed loop guard @0x5eb7e0; out-of-range => 0.
    std::int32_t passes =
        (in.prev98 >= 0 && in.prev98 < INT32_MAX) ? in.prev98 + 1 : 0;
    if (!in.holder_active || in.kind == 0)
        return {passes, false, half_phase};
    passes = 1; // @0x5eb79e
    if (!in.byte525 || in.blocked_ac || in.blocked_a0)
        return {passes, false, half_phase};
    if (in.speed == 0) // half-rate @0x5eb822: phase+1, on 2 reset+skip
        return half_phase ? ScheduleResult{0, true, false}
                          : ScheduleResult{passes, false, true};
    if (in.speed == 2)
        passes = 2; // @0x5eb81b
    else if (in.speed == 3)
        passes = 4; // @0x5eb7c7
    return {passes, false, half_phase};
}

struct PassGateInputs {
    bool holder_active; // [0x76b794] != 0
    bool blocked_a0;    // [0x9c94a0] != 0
    bool blocked_ac;    // [0x9c94ac] != 0
    bool blocked_94;    // [0x9c9494] != 0
    bool e1cc_is_zero;  // [0x76e1cc] == 0
};

// Predicate 0x41df20; require_e1cc_zero mirrors arg!=0 @0x5eb8b0 (@0x41df44).
inline bool pass_gate(const PassGateInputs& in, bool require_e1cc_zero) {
    return in.holder_active && !in.blocked_a0 && !in.blocked_ac && !in.blocked_94 &&
           (!require_e1cc_zero || in.e1cc_is_zero);
}

} // namespace nexas::baldr_combat
