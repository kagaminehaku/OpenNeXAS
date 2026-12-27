#include "material_brave.h"

#include <vector>

namespace nexas {

// Material Brave (2012): Majikoi S's columns with 17 more (EXE: MaterialBrave.exe's struct at 0x7f7fa0 against ZERO EXTREME's
// at 0x83b508, by what reads each column). The first two window sizes are gone, two larger ones stand at the end.
std::unique_ptr<DatTable> material_brave_columns(const DatTable& t) {
    static constexpr struct { int first, added; } parts[] = {{0, 0},    {28, -2},  {42, 0},   {45, 8},   {141, 9},  {146, 10},
                                                              {154, 11}, {208, 12}, {215, 13}, {216, 14}, {342, 15}, {728, 17}};
    std::vector<int> from;
    for (int c = 0; c < 740; ++c) {
        int added = 0;
        for (const auto& p : parts)
            if (c >= p.first) added = p.added;
        from.push_back(c == 26 || c == 27 ? DatTable::NoNumber : c + added);
    }
    return t.with_columns(from);
}

std::unique_ptr<DatTable> material_brave_buttons(const DatTable& buttons) {
    // DATA (against ZERO EXTREME's 389 rows, by picture and help text): rows for its window sizes, its battles and its gamepad
    // stand between Majikoi S's 261 fixed ones; what follows goes by the number of characters and moves as a whole.
    constexpr int Rows = 415, Fixed = 261, Moved = 32;
    static constexpr struct { int first, added; } parts[] = {{0, 0}, {69, 5}, {91, 13}, {118, 14}, {167, 28}, {211, 29}, {216, 31}, {230, Moved}};
    if (buttons.count() != Rows) return nullptr;
    std::vector<int> from;
    for (int row = 0; row < Rows - Moved; ++row) {
        int added = Moved;
        for (const auto& p : parts)
            if (row >= p.first && row < Fixed) added = p.added;
        from.push_back(row + added);
    }
    return buttons.with_rows(from);
}

} // namespace nexas
