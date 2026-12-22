#pragma once

#include <array>
#include <cstdint>
#include <limits>

// Pure combat-input normalization; no platform calls or binding tables.
// Keyboard 0x688120: bit i from any of 4 arrays (kb +0x08,+0x28,+0x48,+0x68 test
// order @0x6881a0) whose code has state&0x80; code 0 inert (byte 0 zeroed @0x68818c).
// Poll failure returns 0 @0x68816d, so callers pass zero state then. Hub 0x6a6f20:
// keyboard, then pad OR, then expand low bits 1/3/5/7 once (@0x6a6f42..5a); 0 for an
// absent device (@0x6a6f29/39).
// Edge/repeat 0x6a6f70 (delays hub+0x18, counts hub+0x98): first tick fires; delay 0
// only there; count>delay fires iff count%4==0 (@0x6a6ff1); count<=delay fires iff
// count==1 or delay==1 (@0x6a7001). Clear bit resets count. Caller owns counts and
// the current mask (hub +0x14).

namespace nexas::baldr_combat {

using Mask = std::uint32_t;

struct Repeat {
    std::array<std::int32_t, 32> counts{};
};

// codes[a][i]: array a's code for bit i, in keyboard-object order above.
inline Mask keyboard_mask(const std::array<std::uint8_t, 256>& state,
                          const std::array<std::array<std::uint8_t, 32>, 4>& codes) {
    Mask mask = 0;
    for (int i = 0; i < 32; ++i) {
        const Mask bit = std::uint32_t{1} << i;
        for (int a = 0; a < 4; ++a) {
            const std::uint8_t code = codes[a][i];
            if (code != 0 && (state[code] & 0x80) != 0) mask |= bit;
        }
    }
    return mask;
}

inline Mask expand_diagonals(Mask mask) {
    if ((mask & 0x02u) != 0) mask |= 0x05u;
    if ((mask & 0x08u) != 0) mask |= 0x14u;
    if ((mask & 0x20u) != 0) mask |= 0x50u;
    if ((mask & 0x80u) != 0) mask |= 0x41u;
    return mask;
}

inline Mask combine_masks(Mask keyboard, Mask pad) {
    return expand_diagonals(keyboard | pad);
}

inline Mask edge_repeat_mask(Mask current, const std::array<std::int32_t, 32>& delays,
                             Repeat& repeat) {
    Mask mask = 0;
    for (int i = 0; i < 32; ++i) {
        const Mask bit = std::uint32_t{1} << i;
        if ((current & bit) == 0) {
            repeat.counts[i] = 0;
            continue;
        }
        // Exe ++ wraps the dword; reproduce without signed overflow.
        std::int32_t& counter = repeat.counts[i];
        counter = (counter == std::numeric_limits<std::int32_t>::max())
                      ? std::numeric_limits<std::int32_t>::min()
                      : counter + 1;
        const std::int32_t count = counter;
        const std::int32_t delay = delays[i];
        bool fire = false;
        if (delay == 0) {
            fire = (count == 1);
        } else if (count > delay) {
            fire = (count % 4 == 0);
        } else {
            fire = (delay == 1 || count == 1);
        }
        if (fire) mask |= bit;
    }
    return mask;
}

}  // namespace nexas::baldr_combat
