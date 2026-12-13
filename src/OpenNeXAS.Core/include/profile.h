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
//   Parfait  (2005)  Table.pac with *Info.dat fixed-size records, .bmp/.ani sprites, .wav music, System.bin
//   Aozora   (2006)  Config.pac, System.dat of 0x80-byte string cells, other tables fixed-size records, .ani sprites
//   Majikoi  (2009-) Config.pac tables with a column header (DatTable), System.dat one settings row, .spm sprites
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
    std::string title_script;                     // Aozora System.dat +0x428 (0x411867): return-to-title script (+0x4a8)
    int title_function = 0;
    std::vector<std::string> tables, sprites;     // System.dat 81-102 (.dat) and 103-113 (.spm)
    // The message window and bars, from the System.dat columns まじこい.exe reads them from. The
    // exe copies System.dat column by column into one struct at 0x64a658 (strings 0x1c bytes,
    // numbers 4), so each column has a fixed address; the comments name the code that uses it.
    struct Layout {
        int window_x = 19, window_y = 426;   // 117, 118: the window frame (0x468788, 0x44f631)
        int text_x = 144, text_y = 28;       // 119, 120: text box, from the window (0x44f62b: box at window + this)
        int text_width = 616;                // 121: the box's width
        // 32 / 33 (マジこい！ 1 / 1): the line-break rule (0x46b7f0) and the indent under an
        // opening bracket (0x46aa3d, 0x46b8d0) of message and backlog text (types 1, 2, 0x10).
        bool kinsoku = false, hang_indent = false;
        int row_inset = 12;                  // 122: the first row's top below the box, messages of type 1 / 2 (0x4690a3)
        // The message text's size group: the text object of a message (type 1, ctor 0x468d30
        // called at 0x4458d3) takes group 2 of the exe's window-type table 0x57d288, columns
        // 432-435 (0x468f5f): glyph width, glyph height (the CreateFontA cell, 0x46781c), spacing
        // added to the width, gap added to the height. A row is height + gap below the last
        // (0x46b916); a full-width glyph advances width + spacing, a half-width one half of it.
        int font_width = 22, font_height = 30, font_spacing = 0, line_gap = 8;
        int name_font_width = 22, name_font_height = 30, name_font_spacing = 0; // Aozora System.dat group 7 (+0x5e8)
        int ruby_width = 10, ruby_height = 10, ruby_gap = 0; // Aozora System.dat group 6 (+0x5d8)
        int aozora_size_groups[16][4] = {};  // Aozora System.dat +0x578 (16 × 4 int32: w, h, spacing, gap)
        uint32_t underline_color = 0xFF58ACFA;  // Aozora System.dat +0x554..+0x55c (CMessageLine 0x424490)
        uint32_t underline_shadow = 0xFF285078; // Aozora System.dat +0x560..+0x568
        int choice_char_width = 22;          // 456: a choice item's width per character (0x463d02)
        std::string name_open = "【", name_close = "】"; // 36, 37: around the name in a backlog entry (0x4456a5)
        int notice_box_x = 200, notice_box_y = 260; // Aozora System.dat +0x504 / +0x508: CMessageBox (0x424360)
        int scroll_bar_width = 30;           // 42: the backlog's entries are the screen width less this (0x4657a3)
        // 168-174: Interface animations of a backlog entry: box top / middle / bottom, the same
        // for the entry under the pointer, the voice icon (0x4655d5-0x465860)
        int backlog_top_anim = 19, backlog_middle_anim = 20, backlog_bottom_anim = 21;
        int backlog_cursor_top_anim = 22, backlog_cursor_middle_anim = 23, backlog_cursor_bottom_anim = 24;
        int backlog_voice_anim = 25;
        int backlog_voice_x = 20, backlog_voice_y = -1; // 175, 176: the voice icon in the entry; y < 0 centres it (0x465f7f)
        int backlog_text_x = 144;            // 179: the entry's text, from the entry (0x465719)
        int wait_anim_x = 734, wait_anim_y = 140; // 126, 127: click-wait animation, from the window (0x45f024)
        int wait_icon_x = 732, wait_icon_y = -18; // 129, 130: read mark, from the window (0x45f072)
        // 123-125, 128: Interface.spm animations (ids into its animation table, not frames) of the
        // click-wait icon, the icon on a line read before, the @p ENTER mark and the read mark
        // (0x45ef2d; 0x41afb0 looks an id up).
        int wait_anim = 5, wait_anim_read = 6, enter_mark_anim = 7, read_mark_anim = 8;
        int face_x = -20, face_y = -46;      // 133, 134: face graphic, from the window (0x45d2f9)
        int name_x = 19, name_y = 358;       // Aozora: CNameWindow frame (System.dat +0x4dc/+0x4e0)
        int name_text_x = 108, name_text_y = 24; // Aozora: name text inside CNameWindow (+0x4e4/+0x4e8)
        int day_window_x = 8, day_window_y = 8; // Aozora: CDayWindow (System.dat +0x4ec/+0x4f0)
        int day_text_cx = 105, day_text_y = 24; // Aozora: CDayWindow text centre (+0x4f4/+0x4f8)
        int check_window_x = 185, check_window_y = 245; // Aozora: CCheckWindow (System.dat +0x4fc/+0x500)
        int control_bar_x = 195;             // 187: control bar (0x481d97)
        int system_bar_x = 505;              // 190: right-click system bar (0x4840c7)
        // 191-194: the auto / skip mode bar's Interface animation and x (0x481820 / 0x4835d7)
        int auto_bar_anim = 35, mode_bar_x = 430, skip_bar_anim = 36, skip_bar_x = 430;
        // 19-23: the backdrop of the backlog and the other system screens (object 0x45eb60, drawn at
        // 0x45ed10): the screen filled with colour (19, 20, 21) × 16 each (at most 255) at alpha
        // column 22 × 8 / 256, then System.pac's Interlace.png at alpha column 23 × 8 / 256. The exe
        // copies them into the settings at start (0x40808a-0x4080ec).
        int back_red = 0, back_green = 0, back_blue = 0, back_alpha = 16, interlace_alpha = 16;
    } layout;
    // The sprites' camera (object 0x632ce8, counters set from these columns each time a background
    // is made, 0x431aa4): sprites are scaled by zoom × 256 / depth about the eye point (0x4739d5).
    struct Camera {
        int zoom = 100;              // 54: % (counter +0x1a4, × 256 / 100)
        int eye_x = 400, eye_y = 150; // 55, 56: counters +0x1c0 / +0x1dc
    } camera;
    std::vector<std::string> notes;              // what could not be read, for the tools' reports
    // Every number column of System.dat, for the screens that read many of them (game_ui.cpp);
    // number(column, fallback) gives the fallback for a missing or string column.
    std::vector<std::optional<int>> numbers;
    int number(int column, int fallback) const {
        return column >= 0 && column < static_cast<int>(numbers.size()) && numbers[column] ? *numbers[column] : fallback;
    }
    // Its string columns (UTF-8; empty for a number column), e.g. 71 ReplayMode.bin, 104 BGMName.spm.
    std::vector<std::string> texts;
    std::string text(int column, const std::string& fallback) const {
        return column >= 0 && column < static_cast<int>(texts.size()) && !texts[column].empty() ? texts[column] : fallback;
    }

    // Aozora System.dat +0x8cc..+0x8ec: sys_var index for choice/button results and CallFile/CallLocal args.
    int result_sys_var = 34;
    int call_arg_sys_vars[8] = {35, 36, 37, 38, 39, 40, 41, 42};
    // Aozora System.dat +0x544 / +0x8c4 / +0x8c8 (Aozora.exe 0x405310): save comment byte limit, voice switch count, default save font char_id.
    int save_comment_bytes = 44;
    int voice_switch_count = 12;
    int default_save_font_color = 13;

    bool playable() const {
        return (generation == Generation::Majikoi || generation == Generation::Aozora ||
                generation == Generation::Parfait) && !boot_script.empty();
    }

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
