#include "fossette.h"

#include <cstring>

namespace nexas {
namespace {

using Kind = DatTable::FixedKind;
using Field = DatTable::FixedField;

Field number_at(size_t offset) { return {Kind::Int32, offset, 4, 0}; }
Field text_at(size_t offset, size_t size) { return {Kind::SjisFixed, offset, size, 0}; }
Field constant(int32_t value) { return {Kind::ConstInt, 0, 0, value}; }

// The numbers of System.dat from here on are one row of 32-bit integers.
constexpr size_t Numbers = 0x9b0;

struct ColumnStretch {
    int column, count, number; // Majikoi's first column, how many, and Fossette's first number
};

} // namespace

bool is_fossette_system(const std::vector<uint8_t>& system) {
    return system.size() == FossetteSystemSize && std::memcmp(system.data(), "Fossette", 8) == 0;
}

std::unique_ptr<DatTable> fossette_system(const std::vector<uint8_t>& system) {
    // DATA: both rows side by side; the animation numbers were paired by the names in Interface.spc and Interface.spm.
    std::vector<Field> f(498, constant(FossetteNoNumber));
    constexpr size_t Cell = 0x40, Nothing = FossetteSystemSize;
    for (int c : {5, 6, 7, 8, 27, 28, 29, 30, 31, 34, 35, 36, 37, 62, 69, 71, 72}) f[c] = text_at(Nothing, Cell);
    for (int c = 73; c <= 113; ++c) f[c] = text_at(Nothing, Cell);
    f[0] = text_at(0x000, Cell);
    f[1] = text_at(0x100, Cell); // the id
    f[2] = text_at(0x080, Cell);
    f[3] = text_at(0x0c0, Cell);
    f[4] = text_at(Nothing, Cell);
    f[11] = number_at(0x204), f[12] = number_at(0x208);
    f[13] = text_at(0x1c0, Cell);
    for (int c : {19, 20, 21}) f[c] = constant(0); // what lies behind a menu
    f[22] = f[23] = constant(16);
    f[32] = f[33] = constant(1); // line ends and hanging indents, always on in Aozora's text (0x4301c0)
    f[38] = number_at(0x20c), f[39] = number_at(0x210), f[40] = constant(0);
    f[41] = number_at(0x218), f[42] = number_at(0x21c);
    f[54] = f[55] = f[56] = constant(99999); // no camera
    f[63] = number_at(0x220), f[64] = number_at(0x224);
    f[65] = text_at(0x228, Cell), f[66] = number_at(0x268);
    f[67] = text_at(0x26c, Cell), f[68] = number_at(0x2ac);
    for (int i = 0; i < 28; ++i) f[81 + i] = text_at(0x2b0 + Cell * static_cast<size_t>(i), Cell); // tables and sprites
    f[104] = f[105] = text_at(0x770, Cell), f[106] = text_at(0x7b0, Cell), f[107] = text_at(0x7f0, Cell); // names of tracks and events, icons

    static constexpr ColumnStretch stretches[] = {
        {114, 2, 0},   {117, 6, 2},   {123, 8, 8},    {133, 2, 16},   {138, 1, 21},   {140, 2, 22},   {142, 2, 22},
        {146, 2, 24},  {148, 2, 24},  {150, 4, 26},   {154, 2, 30},   {159, 4, 32},   {163, 2, 36},   {165, 1, 38},
        {166, 2, 39},  {168, 3, 41},  {174, 6, 48},   {180, 1, 58},   {181, 3, 54},   {184, 2, 60},   {186, 2, 62},
        {188, 3, 64},  {191, 2, 67},  {194, 1, 68},   {195, 4, 69},   {201, 2, 73},   {203, 26, 75},  {229, 4, 101},
        {233, 4, 105}, {237, 8, 109}, {245, 19, 117}, {268, 1, 136},  {270, 1, 136},  {272, 4, 137},  {276, 12, 141},
        {288, 12, 153}, {302, 2, 165}, {306, 2, 165}, {308, 11, 167}, {319, 42, 178}, {361, 3, 226},  {424, 64, 229},
        {495, 3, 439},
    };
    for (const ColumnStretch& s : stretches)
        for (int i = 0; i < s.count; ++i) f[s.column + i] = number_at(Numbers + 4 * static_cast<size_t>(s.number + i));
    // Animations it has not: the message line, the backlog's cursor, the skip bar, the slide show's bar, more questions.
    for (int c : {116, 131, 132, 156, 157, 158, 171, 172, 173, 193, 199}) f[c] = constant(-1);
    f[144] = f[145] = constant(1);
    f[300] = f[304] = constant(16), f[301] = f[305] = constant(0);
    return DatTable::parse_fixed(system.data(), system.size(), FossetteSystemSize, f);
}

static std::unique_ptr<DatTable> buttons(const uint8_t* data, size_t size) {
    // DATA: the rows paired by their pictures' names and help texts.
    struct RowStretch {
        int first, last, row; // Majikoi's rows and Fossette's first
    };
    static constexpr RowStretch stretches[] = {
        {0, 0, 0},       {1, 1, 12},      {2, 2, 23},      {3, 13, 1},      {14, 26, 12},    {27, 29, 25},    {30, 32, 28},
        {33, 34, 28},    {36, 40, 31},    {44, 47, 36},    {49, 54, 40},    {60, 64, 46},    {65, 67, 51},    {68, 68, 54},
        {70, 70, 55},    {71, 73, 58},    {74, 75, 61},    {78, 83, 65},    {84, 85, 71},    {96, 103, 81},   {110, 113, 89},
        {114, 117, 93},  {120, 120, 97},  {121, 128, 99},  {130, 130, 98},  {135, 136, 108}, {139, 139, 113}, {137, 137, 114},
        {142, 142, 115}, {141, 141, 116}, {150, 151, 117}, {153, 157, 119}, {158, 160, 124}, {161, 163, 127}, {165, 167, 130},
        {176, 178, 133}, {180, 182, 136}, {184, 186, 139}, {188, 190, 142}, {192, 194, 145}, {196, 198, 148}, {200, 243, 151},
        {244, 271, 263},
    };
    auto table = DatTable::parse_fixed(data, size, 152,
                                       {number_at(0), number_at(4), number_at(8), number_at(12), number_at(16), number_at(20),
                                        text_at(24, 128)});
    if (!table || table->count() < 325) return table;
    std::vector<int> from(310, -1);
    for (const RowStretch& s : stretches)
        for (int row = s.first; row <= s.last; ++row) from[row] = s.row + row - s.first;
    return table->with_rows(from);
}

std::unique_ptr<DatTable> fossette_table(const std::string& name, const uint8_t* data, size_t size) {
    auto fixed = [&](size_t record, const std::vector<Field>& fields) { return DatTable::parse_fixed(data, size, record, fields); };
    auto numbers = [&](size_t count) {
        std::vector<Field> fields;
        for (size_t i = 0; i < count; ++i) fields.push_back(number_at(4 * i));
        return fixed(4 * count, fields);
    };
    if (name == "visual.dat")
        return fixed(148, {number_at(0), number_at(4), number_at(8), constant(0), constant(0), constant(100), constant(100),
                           constant(100), text_at(12, 64), text_at(76, 64), number_at(140), number_at(144)});
    if (name == "stand.dat") return fixed(104, {number_at(0), text_at(4, 32), text_at(36, 32), text_at(68, 32), number_at(100)});
    if (name == "bgm.dat") return fixed(104, {text_at(0, 32), text_at(32, 64), number_at(96), number_at(100)});
    if (name == "event.dat")
        return fixed(396, {number_at(0), text_at(4, 64), text_at(68, 128), text_at(196, 128), text_at(324, 32), number_at(356),
                           number_at(360), number_at(364), number_at(368), number_at(372), number_at(376), number_at(380),
                           number_at(384), number_at(388), number_at(392)});
    if (name == "char.dat") return fixed(40, {text_at(0, 32), number_at(32), number_at(36)});
    if (name == "fontcolor.dat") return fixed(76, {text_at(0, 64), number_at(64), number_at(68), number_at(72)});
    if (name.size() >= 10 && name.compare(name.size() - 10, 10, "button.dat") == 0) return buttons(data, size);
    if (name.size() >= 10 && name.compare(name.size() - 10, 10, "cgmode.dat") == 0) return numbers(16);
    if (name == "musicmode.dat" || name == "eventmode.dat" || name == "replaymode.dat") return numbers(1);
    if (name == "configstring.dat" || name == "systemvoice.dat") return numbers(2);
    return nullptr;
}

uint32_t fossette_builtin(uint32_t id) {
    // EXE: Fossette.exe 0x41f58f (231 cases, table 0x420bd8) against Aozora.exe 0x42089e (206 cases, table 0x421cf4), by the
    // handlers in order and by the arguments the scripts give.
    struct Stretch {
        uint32_t first;
        int to_aozora;
    };
    static constexpr int None = 0x800;
    static constexpr Stretch stretches[] = {
        {0x00, None},  {0x01, -1},    {0x05, 0},     {0x09, None},  {0x0a, -1},    {0x21, None},  {0x22, -2},    {0x31, None},  {0x32, -3},    {0x44, None},  {0x45, -4},
        {0x52, None},  {0x55, -7},    {0x5b, None},  {0x5d, -9},    {0x5f, None},  {0x60, -10},
        {0x68, None},  {0x69, -11},   {0x79, None},  {0x7a, -12},   {0x86, -11},   {0xa0, None},  {0xa2, -13},   {0xa3, None},
        {0xa4, -14},   {0xa8, None},  {0xa9, -15},   {0xb7, None},  {0xb8, -16},   {0xca, None},  {0xcc, -18},   {0xe0, None},
    };
    int shift = 0;
    for (const Stretch& s : stretches)
        if (id >= s.first) shift = s.to_aozora;
    return id + shift;
}

} // namespace nexas
