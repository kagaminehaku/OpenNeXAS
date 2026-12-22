// Pure combat-input checks (synthetic codes/states only; no game data).
// Build privately, e.g.:
//   c++ -std=c++17 -Wall -Wextra -Isrc/OpenNeXAS.Core/src \
//       tests/baldr_combat_input.cpp -o <temp-binary> && <temp-binary>
#include "games/baldr/combat_input.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <limits>

namespace bc = nexas::baldr_combat;

namespace {

int failures = 0;
int checks = 0;

void check(const char* what, std::uint32_t got, std::uint32_t want) {
    ++checks;
    if (got != want) {
        ++failures;
        std::printf("FAIL %s: got 0x%08x want 0x%08x\n", what, got, want);
    }
}

using Codes = std::array<std::array<std::uint8_t, 32>, 4>;
using State = std::array<std::uint8_t, 256>;
using Delays = std::array<std::int32_t, 32>;

void test_keyboard() {
    Codes codes{};
    for (int i = 0; i < 8; ++i) codes[0][i] = static_cast<std::uint8_t>(0x10 + i);
    for (int i = 0; i < 8; ++i) {  // directions 0..7; no expansion at this stage
        State s{};
        s[codes[0][i]] = 0x80;
        check("direction", bc::keyboard_mask(s, codes), std::uint32_t{1} << i);
    }
    for (int a = 0; a < 4; ++a) {  // each array alone sets bit 5
        Codes c{};
        c[a][5] = static_cast<std::uint8_t>(0x30 + a);
        State s{};
        s[c[a][5]] = 0x80;
        check("array-or", bc::keyboard_mask(s, c), 0x20u);
    }
    const int highs[] = {8, 9, 11, 15, 16, 30, 31};
    for (int i : highs) {  // high bits, top bit via code 255 in array 3
        Codes c{};
        c[3][i] = 255;
        State s{};
        s[255] = 0x80;
        check("high", bc::keyboard_mask(s, c), std::uint32_t{1} << i);
    }
    // One evolving state: code 0 inert, chord, 0x7f up / 0xff down.
    Codes c{};
    c[0][0] = 0x40;
    c[1][2] = 0x41;
    c[2][8] = 0x42;
    c[1][3] = 0x50;
    c[0][4] = 0x60;
    State s{};
    s[0] = 0x80;
    check("zero-idle", bc::keyboard_mask(s, c), 0u);
    s[0x40] = s[0x41] = s[0x42] = 0x80;
    s[0x60] = 0x7f;
    check("chord", bc::keyboard_mask(s, c), 0x105u);
    s[0x50] = 0x80;
    check("chord+bit3", bc::keyboard_mask(s, c), 0x10du);
    s[0x60] = 0xff;
    check("chord+bit4", bc::keyboard_mask(s, c), 0x11du);
}

void test_expand_combine() {
    struct Case {
        std::uint32_t in, out;
    };
    const Case expand[] = {{0x02u, 0x07u}, {0x08u, 0x1cu}, {0x20u, 0x70u}, {0x80u, 0xc1u},
                           {0xaau, 0xffu}, {0x55u, 0x55u}, {0x100u, 0x100u},
                           {0x80000000u, 0x80000000u}, {0u, 0u}, {0xffffff00u, 0xffffff00u}};
    for (const Case& c : expand) check("expand", bc::expand_diagonals(c.in), c.out);
    struct Combine {
        std::uint32_t kb, pad, out;
    };
    const Combine combine[] = {{0x02u, 0x08u, 0x1fu}, {0x20u, 0x20u, 0x70u},
                               {0x01u, 0x04u, 0x05u}, {0x80000000u, 0u, 0x80000000u},
                               {0u, 0x80u, 0xc1u}};
    for (const Combine& c : combine) check("combine", bc::combine_masks(c.kb, c.pad), c.out);
}

void test_edge_repeat() {
    // Held-bit ticks that fire, as a tick bitmask (tick 1 = bit 0).
    auto seen = [](std::uint32_t held, const Delays& delays, int frames, int bit) {
        bc::Repeat repeat{};
        std::uint32_t seen = 0;
        for (int f = 0; f < frames; ++f) {
            if (bc::edge_repeat_mask(held, delays, repeat) & (std::uint32_t{1} << bit))
                seen |= std::uint32_t{1} << f;
        }
        return seen;
    };
    struct Case {
        int bit, delay, frames;
        std::uint32_t want;
    };
    const Case cases[] = {
        {0, 0, 6, 0x01u},   // edge only
        {1, 1, 9, 0x089u},  // ticks 1,4,8
        {2, 5, 10, 0x081u}, // ticks 1,8
        {3, 2, 8, 0x089u},  // ticks 1,4,8
        {0, -1, 8, 0x088u}, // negative delay: no edge, ticks 4,8 (count%4)
        {1, -5, 6, 0x008u}, // tick 4 only
    };
    for (const Case& c : cases) {
        Delays d{};
        d[c.bit] = c.delay;
        check("edge-case", seen(1u << c.bit, d, c.frames, c.bit), c.want);
    }

    {  // release resets; repress edges again
        Delays d{};
        bc::Repeat r{};
        check("rel-press", bc::edge_repeat_mask(0x10u, d, r), 0x10u);
        check("rel-held", bc::edge_repeat_mask(0x10u, d, r), 0u);
        check("rel-release", bc::edge_repeat_mask(0u, d, r), 0u);
        check("rel-count0", static_cast<std::uint32_t>(r.counts[4]), 0u);
        check("rel-repress", bc::edge_repeat_mask(0x10u, d, r), 0x10u);
    }
    {  // independent delays, both held
        Delays d{};
        d[1] = 1;
        bc::Repeat r{};
        check("mix1", bc::edge_repeat_mask(0x03u, d, r), 0x03u);
        check("mix2", bc::edge_repeat_mask(0x03u, d, r), 0u);
        check("mix3", bc::edge_repeat_mask(0x03u, d, r), 0u);
        check("mix4", bc::edge_repeat_mask(0x03u, d, r), 0x02u);
    }
    {  // wrap at INT32_MAX -> INT32_MIN, then delay branches on the wrapped count
        Delays d{};
        bc::Repeat r{};
        const std::int32_t hi = std::numeric_limits<std::int32_t>::max();
        const std::int32_t lo = std::numeric_limits<std::int32_t>::min();
        r.counts[0] = hi;  // delay 0: wrapped != 1, no fire
        r.counts[1] = hi;  // delay 1: wrapped <= delay, fires
        d[1] = 1;
        r.counts[2] = hi;  // delay 5: wrapped <= delay, neither 1, no fire
        d[2] = 5;
        r.counts[3] = hi - 1;  // delay 0: reaches hi, no fire
        check("wrap-mask", bc::edge_repeat_mask(0x0fu, d, r), 0x02u);
        for (int i = 0; i < 3; ++i)
            check("wrap-count", static_cast<std::uint32_t>(r.counts[i]),
                  static_cast<std::uint32_t>(lo));
        check("wrap-count3", static_cast<std::uint32_t>(r.counts[3]),
              static_cast<std::uint32_t>(hi));
    }
    {  // end to end: diagonal code -> combine -> edge
        Codes codes{};
        codes[0][1] = 0x21;
        State s{};
        s[0x21] = 0x80;
        Delays d{};
        bc::Repeat r{};
        const std::uint32_t cur = bc::combine_masks(bc::keyboard_mask(s, codes), 0u);
        check("e2e-current", cur, 0x07u);
        check("e2e-edge", bc::edge_repeat_mask(cur, d, r), 0x07u);
        check("e2e-held", bc::edge_repeat_mask(cur, d, r), 0u);
    }
}

}  // namespace

int main() {
    test_keyboard();
    test_expand_combine();
    test_edge_repeat();
    std::printf("baldr_combat_input: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
