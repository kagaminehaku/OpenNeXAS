#include "parfait_remake.h"

#include <algorithm>
#include <vector>

namespace nexas {
namespace {

enum InterfaceFile {
    MessageWindow, MessageIcon, TimeGauge, CheckWindow, MessageBox, BackLog, ScrollBar, ControlBar, SystemBar,
    SpeedControlBar, QuickConfigBar, ExtraModeBar, SoundBar, SlideshowBar, TabBar, Save, NewIcon, TitleBar, SelectMenu,
    HelpChip, MouseCursor, Config, Slider, ExtraMode, PlayList, Loading, ExtraModeControlBar,
    ExtraModeButton, Command, KeyboardButton, InterfaceFiles, Plain = -1
};
constexpr const char* kInterfaceFiles[InterfaceFiles] = {
    "MessageWindow", "MessageIcon", "TimeGauge", "CheckWindow", "MessageBox", "BackLog", "ScrollBar", "ControlBar", "SystemBar",
    "SpeedControlBar", "QuickConfigBar", "ExtraModeBar", "SoundBar", "SlideshowBar", "TabBar", "Save", "NewIcon", "TitleBar", "SelectMenu",
    "HelpChip", "MouseCursor", "Config", "Slider", "ExtraMode", "PlayList", "Loading", "ExtraModeControlBar", "ExtraModeButton",
    "Command", "KeyboardButton"};
constexpr int kInterfaceStep = 300; // Config.spm, the largest, has 183 animations, Aquarium's 242

// `one`: the game keeps them all in Interface.spm, the numbers go on through it (Amaekata); only the keys have their own file.
int interface_anim(int file, int anim, bool one) {
    return file == Plain || anim < 0 || (one && file != KeyboardButton) ? anim : file * kInterfaceStep + anim;
}

// Majikoi A's columns first..last are this System.dat's from `from` on; animation numbers are those of `file`.
struct Columns { int first, last, from, file; };
constexpr Columns kColumns[] = {
    {0, 4, 0, Plain}, {5, 5, 9, Plain}, {6, 6, 7, Plain}, {7, 7, 8, Plain}, // exe, tools, id (the disc's label), title, version
    {8, 97, 9, Plain},                      // texts, screen, stands, camera, scripts
    // Defaults of the settings.
    {100, 100, 99, Plain}, {103, 103, 117, Plain}, {104, 104, 118, Plain}, {107, 107, 104, Plain}, {111, 111, 119, Plain},
    {119, 119, 195, Plain}, {121, 121, 192, Plain}, {122, 126, 146, Plain}, {127, 130, 151, Plain}, {163, 163, 156, Plain},
    {172, 172, 113, Plain}, {174, 179, 176, Plain}, {181, 182, 183, Plain},
    // Files.
    {207, 217, 230, Plain}, {218, 219, 242, Plain}, {220, 220, 245, Plain}, {221, 229, 248, Plain}, {230, 231, 259, Plain},
    {232, 232, 261, Plain}, {233, 234, 263, Plain}, {235, 236, 268, Plain}, {237, 243, 270, Plain},
    // The message window.
    {244, 245, 277, Plain}, {246, 246, 279, Plain}, {247, 251, 280, MessageWindow}, {252, 257, 285, Plain},
    {258, 260, 291, MessageIcon}, {261, 262, 294, Plain}, {263, 263, 296, MessageIcon}, {264, 265, 297, Plain},
    {266, 268, 299, Plain}, {269, 270, 302, Plain}, {271, 271, 306, Plain}, {272, 274, 307, Plain}, {275, 278, 310, MessageWindow},
    {279, 289, 314, Plain}, {290, 291, 325, TimeGauge}, {292, 293, 327, Plain}, {294, 295, 329, TimeGauge}, {296, 297, 331, Plain},
    // The confirmation window: quick save and quick load have pictures of their own here (335, 336).
    {298, 299, 333, CheckWindow}, {300, 307, 337, CheckWindow}, {308, 309, 345, Plain}, {310, 310, 347, MessageBox}, {311, 312, 348, Plain},
    // The backlog and the bars.
    {313, 314, 350, Plain}, {315, 322, 352, BackLog}, {323, 327, 360, Plain}, {328, 333, 365, BackLog}, {334, 338, 371, Plain},
    {339, 342, 376, ScrollBar}, {343, 343, 380, ControlBar}, {344, 344, 381, Plain}, {345, 345, 382, Save},
    {346, 346, 385, SystemBar}, {347, 347, 386, Plain}, {348, 348, 387, SpeedControlBar}, {349, 349, 388, Plain},
    {350, 350, 389, SpeedControlBar}, {351, 351, 390, Plain}, {352, 352, 391, QuickConfigBar}, {353, 353, 392, Plain},
    {354, 354, 393, ExtraModeBar}, {355, 355, 394, Plain}, {356, 356, 397, SoundBar}, {357, 357, 399, Plain},
    {358, 358, 416, SlideshowBar}, {359, 359, 417, Plain}, {360, 361, 418, TabBar}, {362, 362, 420, Plain},
    // Save and load, the settings' texts, titles.
    {363, 385, 423, Save}, {386, 387, 457, NewIcon}, {388, 389, 459, Save}, {390, 393, 461, Plain}, {394, 397, 469, Plain},
    {398, 398, 474, Plain}, {399, 399, 476, Plain}, {400, 401, 478, Save}, {402, 404, 480, Plain}, {405, 409, 485, Plain},
    {410, 414, 505, Plain}, {415, 415, 520, Config}, {416, 418, 522, Config}, {419, 426, 532, TitleBar},
    // Choices, help, cursor.
    {427, 432, 540, SelectMenu}, {433, 434, 546, Plain}, {435, 443, 548, HelpChip}, {444, 447, 528, MouseCursor}, {448, 448, 557, Loading},
    // The extras.
    {449, 452, 559, Plain}, {453, 460, 566, ExtraModeButton}, {461, 466, 586, Plain}, {467, 472, 592, Plain}, {473, 478, 605, Plain},
    {479, 484, 617, Plain}, {485, 492, 623, Plain}, {493, 503, 631, PlayList}, {504, 545, 642, Plain},
    // Colours: one more here, the save list's event name (703). Then the numbers at the end.
    {546, 563, 685, Plain}, {564, 608, 706, Plain}, {697, 706, 937, Plain},
};
constexpr int kColumnCount = kParfaitRemakeSystemColumns;
// 22 fonts of width, height, spacing and line gap; here each has four more numbers, and number 12 is one more.
constexpr int kFontColumn = 609, kFonts = 22, kFontFrom = 751, kFontStep = 8;
// Texts that have no counterpart here: key names and the like.
constexpr struct { int first, last; } kTextColumns[] = {{186, 189}, {194, 200}};

// Majikoi A's Button.dat rows first..last are this one's from `from` on.
struct Rows { int first, last, from, file; };
constexpr Rows kRows[] = {
    {1, 2, 1, Save}, {3, 13, 3, ControlBar}, {14, 34, 15, Save}, {35, 36, 36, Save},
    {37, 39, 61, SystemBar}, {40, 45, 64, SpeedControlBar}, {46, 55, 70, QuickConfigBar},
    {56, 60, 80, TabBar}, {61, 63, 93, TabBar}, {64, 64, 97, TabBar}, {65, 67, 99, TabBar}, {68, 68, 106, TabBar},
    {69, 69, 114, ExtraModeControlBar}, {70, 71, 107, SoundBar}, {72, 72, 110, SoundBar}, {73, 73, 109, SoundBar},
    {74, 74, 115, ExtraModeControlBar}, {75, 79, 116, SlideshowBar}, {80, 84, 121, ExtraModeBar}, {85, 87, 126, CheckWindow},
};
constexpr int kRowCount = kParfaitRemakeButtonRows;
constexpr int kFirstConfigRow = 129;

// {id here, Majikoi A's id}: the same function with the same arguments. Both dispatchers keep the engine's own order,
// so the differences are in steps, each where one of them has a function the other has not.
struct Builtin { uint16_t id, a_id; };
constexpr Builtin kBuiltins[] = {
    {0x000, 0x000}, {0x001, 0x001}, {0x002, 0x002}, {0x003, 0x003}, {0x004, 0x004}, {0x005, 0x005}, {0x012, 0x010},
    {0x013, 0x011}, {0x014, 0x012}, {0x015, 0x013}, {0x017, 0x015}, {0x019, 0x017}, {0x01a, 0x018}, {0x01b, 0x019},
    {0x01e, 0x01c}, {0x01f, 0x01d}, {0x021, 0x01f}, {0x023, 0x021}, {0x02b, 0x027}, {0x041, 0x03d}, {0x042, 0x03e},
    {0x049, 0x043}, {0x04a, 0x044}, {0x04b, 0x045}, {0x04c, 0x046}, {0x04d, 0x047}, {0x04e, 0x048}, {0x058, 0x052},
    {0x059, 0x053}, {0x05a, 0x054}, {0x05b, 0x055}, {0x05c, 0x056}, {0x05e, 0x058}, {0x060, 0x05a}, {0x061, 0x05b},
    {0x062, 0x05c}, {0x063, 0x05d}, {0x064, 0x05e}, {0x065, 0x05f}, {0x066, 0x060}, {0x068, 0x062}, {0x069, 0x063},
    {0x06b, 0x065}, {0x06c, 0x066}, {0x070, 0x06a}, {0x072, 0x06c}, {0x073, 0x06d}, {0x076, 0x070}, {0x077, 0x071},
    {0x078, 0x072}, {0x07c, 0x076}, {0x07d, 0x077}, {0x08e, 0x084}, {0x08f, 0x085}, {0x092, 0x088}, {0x093, 0x089},
    {0x094, 0x08a}, {0x0a3, 0x099}, {0x0a4, 0x09a}, {0x0a5, 0x09b}, {0x0a6, 0x09c}, {0x0aa, 0x0a0}, {0x0ab, 0x0a1},
    {0x0ac, 0x0a2}, {0x0ad, 0x0a3}, {0x0b0, 0x0a6}, {0x0b4, 0x0aa}, {0x0b5, 0x0ab}, {0x0bc, 0x0b0}, {0x0c1, 0x0b5},
    {0x0c2, 0x0b6}, {0x0c6, 0x0ba}, {0x0c8, 0x0bc}, {0x0c9, 0x0bd}, {0x0ca, 0x0be}, {0x0cb, 0x0bf}, {0x0cf, 0x0c0},
    {0x0d0, 0x0c1}, {0x0d9, 0x0ca}, {0x0dc, 0x0cd}, {0x0de, 0x0cf}, {0x0df, 0x0d0}, {0x0fc, 0x0ed}, {0x0fe, 0x0ef},
    {0x0ff, 0x0f0}, {0x102, 0x0f3}, {0x105, 0x0f6}, {0x10d, 0x0fe}, {0x116, 0x107}, {0x134, 0x121}, {0x135, 0x122},
    {0x13a, 0x125}, {0x13d, 0x128}, {0x13e, 0x129}, {0x146, 0x131}, {0x148, 0x133}, {0x149, 0x134}, {0x14a, 0x135},
    {0x14e, 0x139}, {0x150, 0x13b}, {0x156, 0x141}, {0x157, 0x142}, {0x15e, 0x149}, {0x15f, 0x14a}, {0x160, 0x14b},
    {0x168, 0x152}, {0x16c, 0x155}, {0x185, 0x16d}, {0x186, 0x16e}, {0x18b, 0x173}, {0x18c, 0x174}, {0x18d, 0x177},
    {0x190, 0x17a}, {0x191, 0x17b}, {0x192, 0x17c}, {0x193, 0x17d}, {0x194, 0x17e}, {0x196, 0x180}, {0x197, 0x181},
    {0x198, 0x182}, {0x199, 0x183}, {0x19a, 0x184}, {0x19b, 0x185}, {0x19d, 0x187}, {0x1aa, 0x192}, {0x1ab, 0x193},
    {0x1ac, 0x194}, {0x1ad, 0x195}, {0x1b2, 0x19a}, {0x1b4, 0x19c}, {0x1b5, 0x19d}, {0x1b9, 0x1a0}, {0x1ba, 0x1a1},
    {0x1bb, 0x1a2}, {0x1be, 0x1a5}, {0x1c5, 0x1ac}, {0x1d5, 0x1bc}, {0x1d8, 0x1bf}, {0x1d9, 0x1c0}, {0x1da, 0x1c1},
    {0x1db, 0x1c2},
};

} // namespace

bool is_parfait_remake_table(const DatTable& system) {
    return system.columns() == 947 && system.is_string(9) && system.count() == 1 && system.get_str(0, 9) == "PARFAITREMAKE";
}

std::unique_ptr<DatTable> parfait_remake_columns(const DatTable& system, bool one) {
    std::vector<int> from(kColumnCount, DatTable::NoNumber), file(kColumnCount, Plain);
    for (const auto& t : kTextColumns) std::fill(from.begin() + t.first, from.begin() + t.last + 1, DatTable::NoString);
    for (const auto& c : kColumns)
        for (int i = c.first; i <= c.last; ++i) from[i] = c.from + i - c.first, file[i] = c.file;
    for (int f = 0; f < kFonts; ++f)
        for (int i = 0; i < 4; ++i) from[kFontColumn + 4 * f + i] = kFontFrom + kFontStep * (f + (f >= 12)) + i;
    // After them the table as it is, for the screens that differ, with the same animation numbers.
    for (int c = 0; c < system.columns(); ++c) from.push_back(c), file.push_back(Plain);
    for (const auto& c : kColumns)
        for (int i = 0; i <= c.last - c.first; ++i) file[kColumnCount + c.from + i] = c.file;
    // Animations Majikoi A has no column for: the quick saves' digits; the sound bar's gauge and digits; the questions before
    // a quick save and quick load; the list of characters and the pages of the settings.
    static const struct { int first, count, file; } kOwn[] = {{446, 11, Save}, {398, 1, SoundBar}, {400, 12, SoundBar}, {335, 2, CheckWindow},
                                                                 {515, 3, Config}, {519, 9, Config}};
    for (const auto& c : kOwn) std::fill_n(file.begin() + kColumnCount + c.first, c.count, c.file);
    auto table = system.with_columns(from);
    for (int c = 0; c < static_cast<int>(from.size()); ++c)
        if (file[c] != Plain) table->set_int(0, c, interface_anim(file[c], table->get_int(0, c), one));
    return table;
}

// Button.dat with Majikoi A's rows. The settings pages have other controls: their rows stay empty.
static std::unique_ptr<DatTable> parfait_remake_buttons(const DatTable& buttons, bool one) {
    if (buttons.count() != 494 || buttons.columns() < 6) return nullptr;
    std::vector<int> from(kRowCount, 0), file(kRowCount, Plain); // row 0 is an empty one
    for (const auto& r : kRows)
        for (int i = r.first; i <= r.last; ++i) from[i] = r.from + i - r.first, file[i] = r.file;
    // After them the table as it is, for the screens that differ.
    for (int r = 0; r < buttons.count(); ++r) from.push_back(r), file.push_back(r >= kFirstConfigRow ? Config : Plain);
    for (const auto& r : kRows)
        for (int i = 0; i <= r.last - r.first; ++i) file[kRowCount + r.from + i] = r.file;
    std::fill(file.begin() + kRowCount + 80, file.begin() + kRowCount + 107, TabBar);
    // The settings' actions, the keys they go on, and the other places for them.
    static const struct { int first, last, file; } kInputs[] = {{297, 326, Command}, {327, 408, KeyboardButton}, {421, 428, Command}, {430, 439, Command}, {441, 455, Command}};
    for (const auto& r : kInputs) std::fill(file.begin() + kRowCount + r.first, file.begin() + kRowCount + r.last + 1, r.file);
    auto table = buttons.with_rows(from);
    for (int r = 0; r < static_cast<int>(from.size()); ++r) {
        if (file[r] == Plain) continue;
        const bool slider = table->get_int(r, 2) > 0;
        for (int c = 3; c <= 5; ++c)
            table->set_int(r, c, interface_anim(slider ? Slider : (r == 55 || r == kRowCount + 79) && c != 5 ? Config : file[r], table->get_int(r, c), one));
    }
    // Yes and No have no plain picture, only the one of a button that is not pointed at (column 4) and the lit one (5).
    for (int r : {85, 86}) {
        table->set_int(r, 3, table->get_int(r, 4));
        table->set_int(r, 4, -1);
    }
    return table;
}

std::unique_ptr<DatTable> parfait_remake_table(const std::string& name, std::unique_ptr<DatTable> table, int game) {
    if (!table) return table;
    const bool one = giga_one_interface(game);
    if (name == "system.dat") {
        if (auto columns = giga_columns(*table, game)) table = std::move(columns);
        return parfait_remake_columns(*table, one);
    }
    // What the columns left out hold: a character's voice volume (always 32); the middle of a stand's face; the tab and
    // the flag of an entry of the extras.
    static const struct { const char* name; int columns, first, count; } kAdded[] = {
        {"char.dat", 13, 3, 1}, {"stand.dat", 9, 3, 2}, {"cgmode.dat", 34, 0, 2}, {"cgmode.dat", 50, 0, 2}, {"replaymode.dat", 3, 0, 2}, {"musicmode.dat", 2, 0, 1},
    };
    for (const auto& t : kAdded) {
        if (name != t.name || table->columns() != t.columns) continue;
        std::vector<int> from;
        for (int c = 0; c < t.columns; ++c)
            if (c < t.first || c >= t.first + t.count) from.push_back(c);
        return table->with_columns(from);
    }
    if (name == "buttonex.dat" && table->columns() == 12)
        for (int r = 0; r < table->count(); ++r)
            for (int c = 8; c <= 10; ++c) table->set_int(r, c, interface_anim(Config, table->get_int(r, c), one));
    if (name == "button.dat")
        if (auto rows = giga_buttons(*table, game)) table = std::move(rows);
    if (name == "button.dat")
        if (auto rows = parfait_remake_buttons(*table, one)) return rows;
    return table;
}

uint32_t parfait_remake_builtin(uint32_t id) {
    auto it = std::lower_bound(std::begin(kBuiltins), std::end(kBuiltins), id, [](const Builtin& b, uint32_t i) { return b.id < i; });
    return it != std::end(kBuiltins) && it->id == id ? it->a_id : kParfaitRemakeBase + id;
}

bool parfait_remake_draws(uint32_t a_id) {
    auto in = [&](uint32_t first, uint32_t last) { return a_id >= first && a_id <= last; };
    if (a_id == kParfaitRemakeBase + 0x18e || a_id == kParfaitRemakeBase + 0x19e) return false; // the free numbers
    return in(0x076, 0x083) || a_id == 0x0d0 || in(0x0ed, 0x124) || in(0x126, 0x189) || in(kParfaitRemakeBase + 0x07c, kParfaitRemakeBase + 0x08d) ||
           in(kParfaitRemakeBase + 0x0fc, kParfaitRemakeBase + 0x13a) || in(kParfaitRemakeBase + 0x13d, kParfaitRemakeBase + 0x1a0) ||
           a_id == 0x89b || a_id == 0x97e || a_id == 0x9c5;
}

std::unique_ptr<SpmFile> parfait_remake_interface(const std::function<std::unique_ptr<SpmFile>(const std::string&)>& load,
                                                  bool one) {
    auto all = std::make_unique<SpmFile>();
    for (int f = 0; f < InterfaceFiles; ++f) {
        if (one && f != 0 && f != KeyboardButton) continue;
        all->animations.resize(static_cast<size_t>(f) * kInterfaceStep);
        auto part = load(std::string(one && f == 0 ? "Interface" : kInterfaceFiles[f]) + ".spm");
        if (!part) continue;
        const int part_frames = static_cast<int>(part->frames.size());
        const int first_frame = static_cast<int>(all->frames.size()), first_image = static_cast<int>(all->images.size());
        for (auto& frame : part->frames) {
            for (auto& p : frame.parts)
                if (p.image >= 0) p.image += first_image;
            all->frames.push_back(std::move(frame));
        }
        for (auto& image : part->images) all->images.push_back(std::move(image));
        for (auto& anim : part->animations) {
            // Two of MessageIcon.spm's animations name frames past its last one: they show nothing.
            for (auto& step : anim.steps)
                step.frame = step.frame >= 0 && step.frame < part_frames ? step.frame + first_frame : -1;
            all->animations.push_back(std::move(anim));
        }
    }
    return all;
}

} // namespace nexas
