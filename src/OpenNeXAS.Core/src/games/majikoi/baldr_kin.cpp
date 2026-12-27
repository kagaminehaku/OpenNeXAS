#include "baldr_kin.h"

#include <vector>

namespace nexas {
namespace {

constexpr uint32_t Unknown = 0x800;

struct RowStretch {
    int first, last, shift; // Dive2's rows, and what makes them the other game's
};

template <size_t N>
std::unique_ptr<DatTable> as_dive2(const DatTable& buttons, int rows, const RowStretch (&stretches)[N]) {
    constexpr int Dive2Rows = 892;
    if (buttons.count() != rows) return nullptr;
    std::vector<int> from(Dive2Rows, -1);
    for (const RowStretch& s : stretches)
        for (int row = s.first; row <= s.last; ++row) from[row] = row + s.shift;
    return buttons.with_rows(from);
}

} // namespace

uint32_t baldr_divex_builtin(uint32_t id) {
    // EXE: the handlers of both dispatchers, with the functions they call, compared in order (DiveX 0x78047c / 0x449d87,
    // tables 0x7836f4 / 0x44bea4 from 0x19a on; Dive2 0x60b160 / 0x41c22a from 0x195 on). DATA: the arguments of the 340 ids
    // DiveX's scripts use agree, but for five of the battles'.
    struct Stretch {
        uint32_t first;
        int to_dive2; // 0x800: not in Dive2
    };
    static constexpr int None = static_cast<int>(Unknown);
    static constexpr Stretch stretches[] = {
        {0x000, 0},     {0x00a, None},  {0x00b, -1},    {0x01e, None},  {0x01f, -2},    {0x041, -1},    {0x042, None},
        {0x043, -2},    {0x0b0, None},  {0x0b1, -3},    {0x198, None},  {0x19a, -5},    {0x1cd, None},  {0x1ce, -4},
        {0x1e1, -1},    {0x1f4, None},  {0x1fa, -7},    {0x212, None},  {0x218, -0xd},  {0x21a, None},  {0x21f, -0x12},
        {0x223, None},  {0x229, -0x18}, {0x237, None},  {0x23c, -0x1d}, {0x245, None},  {0x246, -0x1e}, {0x259, None},
        {0x25a, -0x1f}, {0x29d, None},  {0x29e, -0x20}, {0x2aa, None},
    };
    int shift = 0;
    for (const Stretch& s : stretches)
        if (id >= s.first) shift = s.to_dive2;
    return id + shift;
}

uint32_t core_defender_builtin(uint32_t id) {
    // EXE: 0x4d90f2 (table 0x4dbc7c) against Dive2's 0x60b160: two came later. DATA: from 0x193 on (the battles) nothing
    // agrees.
    if (id >= 0x193) return id + Unknown;
    for (uint32_t later : {0x02du, 0x0aau})
        if (id >= later) ++id;
    return id;
}

std::unique_ptr<DatTable> baldr_divex_columns(const DatTable& system) {
    // 7..15: the address of the updates and the question about them.
    std::vector<int> from;
    for (int c = 0; c < system.columns(); ++c)
        if (c < 7 || c > 15) from.push_back(c);
    return system.with_columns(from);
}

// DATA: the rows of each pair of Button.dat, by place, picture and help text.

std::unique_ptr<DatTable> baldr_divex_buttons(const DatTable& buttons) {
    static constexpr RowStretch stretches[] = {
        {0, 2, 0},       {3, 271, 4},     {272, 344, 10},  {345, 364, 93},  {365, 365, 153}, {367, 426, 152}, {431, 449, 199},
        {450, 451, 204}, {452, 453, 211}, {454, 567, 214}, {573, 573, 209}, {582, 859, 214}, {860, 867, 218}, {868, 891, 219},
    };
    return as_dive2(buttons, 1111, stretches);
}

std::unique_ptr<DatTable> core_defender_buttons(const DatTable& buttons) {
    static constexpr RowStretch stretches[] = {
        {0, 2, 0},        {60, 67, -57},    {69, 69, -56},    {71, 92, -57},    {99, 107, -63},   {109, 112, -64},
        {558, 567, -509}, {573, 578, -514}, {582, 589, -514}, {592, 594, -516}, {600, 601, -521}, {604, 611, -523},
        {614, 647, -525}, {661, 662, -538}, {699, 705, -574}, {708, 731, -576}, {737, 741, -581}, {745, 746, -584},
        {749, 750, -586}, {753, 761, -588}, {763, 766, -589}, {769, 773, -589}, {775, 778, -590}, {780, 783, -591},
        {785, 788, -592}, {790, 793, -593}, {795, 798, -594}, {800, 811, -595}, {824, 827, -607}, {860, 867, -639},
        {880, 884, -651},
    };
    return as_dive2(buttons, 234, stretches);
}

} // namespace nexas
