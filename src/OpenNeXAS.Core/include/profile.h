#pragma once

#include "json.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace nexas {

// NeXAS games come in generations that differ in their table format, sprites, builtins and boot.
// Each is named after the first game of it OpenNeXAS met:
//   Parfait  (2005)  Table.pac with *Info.dat fixed-size records, .bmp images, .wav music, no System.bin
//   Aozora   (2006)  Config.pac, System.dat of 0x80-byte string cells, other tables fixed-size records, .ani sprites
//   Majikoi  (2009-) Config.pac tables with a column header (DatTable), System.dat one settings row, .spm sprites
// Only Majikoi plays; for the others the profile says what was found and the player stops with a message.
enum class Generation { Unknown, Parfait, Aozora, Majikoi };

const char* generation_name(Generation g);

class DatTable;

// What a game folder says about itself, read before anything runs.
struct GameProfile {
    Generation generation = Generation::Unknown;
    std::string exe, id, title, version, font;  // System.dat 0, 1, 2, 3, 13
    int width = 800, height = 600;                // System.dat 11, 12
    int weekday_base = 0;                         // System.dat 63: weekday offset of the calendar (0x4543bf)
    bool leap_year = false;                       // System.dat 64: February has 29 days (0x454367)
    std::string boot_script;                      // System.dat 65: the script run first (function 66)
    int boot_function = 0;
    std::vector<std::string> tables, sprites;     // System.dat 81-102 (.dat) and 103-113 (.spm)
    // The message window and bars, from the System.dat columns まじこい.exe reads them from. The
    // exe copies System.dat column by column into one struct at 0x64a658 (strings 0x1c bytes,
    // numbers 4), so each column has a fixed address; the comments name the code that uses it.
    struct Layout {
        int window_x = 19, window_y = 426;   // 117, 118: the window frame (0x468788, 0x44f631)
        int text_x = 144, text_y = 28;       // 119, 120: text box, from the window (0x44f62b: box at window + this)
        int text_width = 616;                // 121: the box's width
        int wait_anim_x = 734, wait_anim_y = 140; // 126, 127: click-wait animation, from the window (0x45f024)
        int wait_icon_x = 732, wait_icon_y = -18; // 129, 130: click-wait icon, from the window (0x45f072)
        int face_x = -20, face_y = -46;      // 133, 134: face graphic, from the window (0x45d2f9)
        int control_bar_x = 195;             // 187: control bar (0x481d97)
        int system_bar_x = 505;              // 190: right-click system bar (0x4840c7)
        int mode_bar_x = 430;                // 192: auto / skip bar (0x481867)
    } layout;
    // The sprites' camera (object 0x632ce8, counters set from these columns each time a background
    // is made, 0x431aa4): sprites are scaled by zoom × 256 / depth about the eye point (0x4739d5).
    struct Camera {
        int zoom = 100;              // 54: % (counter +0x1a4, × 256 / 100)
        int eye_x = 400, eye_y = 150; // 55, 56: counters +0x1c0 / +0x1dc
    } camera;
    std::vector<std::string> notes;              // what could not be read, for the tools' reports

    bool playable() const { return generation == Generation::Majikoi && !boot_script.empty(); }

    // read: a file by name (case-insensitive) from any archive; archives: the .pac names without extension.
    static GameProfile detect(const std::string& game_dir,
                              const std::function<std::optional<std::vector<uint8_t>>(const std::string&)>& read,
                              const std::vector<std::string>& archives);
    Json to_json() const;

    // The settings of another System.dat-like table (builtin 0x000): what read_system_dat reads.
    void read_system(const DatTable& table);
    std::string system_table = "System.dat"; // the one read last
};

} // namespace nexas
