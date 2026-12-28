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
//   Majikoi  (2009-) Config.pac tables with a column header (DatTable), System.dat one settings row (498 cols), .spm sprites
//   MajikoiS (2012)  Config.pac DatTable System.dat with 740 columns (col 1 == "MAJIKOI_S"), renumbered builtins, .nmv effects
//   MajikoiA (2016)  Per-part .pac DatTable System.dat with 707 columns (col 5 == "MAJIKOI_A1".."MAJIKOI_A5") + PackList.dat;
//                    also the editions sold one part at a time (2013-2016: A-1 753 columns, A-2 694) and SPARK! ("MAJIKOI_BS")
enum class Generation { Unknown, Parfait, Aozora, Majikoi, MajikoiS, MajikoiA };

const char* generation_name(Generation g);

class DatTable;

// One game inside a folder: single-game folders have one part with system_archive == "";
// multi-game folders (e.g. Majikoi A's five parts) have one part per System.dat archive.
struct GamePart {
    std::string id;
    std::string title;
    std::string exe;
    std::string system_archive; // empty for single-game folders; .pac stem for multi-part folders
    Generation generation = Generation::Unknown;
    bool playable = false;
};

// What a game folder says about itself, read before anything runs.
struct GameProfile {
    Generation generation = Generation::Unknown;
    std::string exe, id, title, version, font;  // System.dat 0, 1, 2, 3, 13
    int width = 800, height = 600;                // System.dat 11, 12
    int weekday_base = 0;                         // System.dat 63: weekday offset of the calendar (0x4543bf)
    bool leap_year = false;                       // System.dat 64: February has 29 days (0x454367)
    std::string boot_script;                      // System.dat 65: the script run first (function 66)
    int boot_function = 0;
    // Return-to-title entry: Aozora System.dat +0x428 / +0x4a8 (0x411867); Majikoi-family
    // System.dat columns 67/68 (Baldr Sky Dive1 EXE 0x5ea51d / 0x5ea516: col 67 @0x9d2cdc,
    // col 68 @0x9d2cf8, started through 0x5f6ed0; Majikoi S EXE 0x55d48a).
    std::string title_script;
    int title_function = 0;
    std::string exit_script;                      // MajikoiS System.dat col 59/60 (EXE 0x51662e/0x55cd63/0x569cbf): exit skit
    int exit_function = 1;
    std::vector<std::string> tables, sprites;     // System.dat 81-102 (.dat) and 103-113 (.spm); S: 242-265 and 266-276
    std::vector<std::string> patch_archives;      // MajikoiS System.dat 73-88 / MajikoiA PackList.dat: Update* patch archives
    std::vector<std::string> archive_order;       // MajikoiS System.dat 73-112 / MajikoiA PackList.dat: archive lookup order
    std::string system_archive;                   // Multi-part System.dat .pac stem (e.g. "まじこいＡ－１"); empty for single-part
    std::string script_archive = "Script";        // Script .pac stem ("Script", or "Script1".."Script5" from PackList.dat)
    std::vector<std::string> voice_archives;      // Voice .pac stems from PackList.dat (empty = default kVoiceArchives)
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
    // Per-generation numeric constants verified from each exe; populated by rules_for(generation).
    // New per-game numbers belong here rather than in a new `generation ==` branch.
    struct Rules {
        // Engine / tables / VM
        int history_limit = 200;               // Majikoi 0x466340: 200; Aozora 0x402000: 100; Parfait 0x41b050: 64
        int stand_y_offset = 0;                // Majikoi/Aozora: 0; Parfait 0x425db0: +8
        int event_char_col = 7;                // Majikoi/Aozora Event.dat: col 7; Parfait EventInfo.dat: col 8
        uint32_t call_local_builtin = 0x16cu;  // Majikoi: 0x16c (CallLocal); Aozora: 0x0b8; Parfait: 0xffffffff (none)
        int title_function = 30;               // Majikoi fallback: System.bin #30; Majikoi S #11 / Baldr Sky #1 come from System.dat cols 67/68

        // Audio & settings
        float default_volume = 0.5f;           // Majikoi: 0.5 (32/64); Aozora/Parfait: 1.0 (64/64)
        double system_se_scale = 192.0 / 256.0; // Majikoi 0x409591: 3/4; Aozora 0x4181e0 / Parfait 0x419c40: 1.0
        int se_duck_step = 1;                  // Majikoi/Parfait: 1 (32 frames); Aozora 0x42c1db: 4 (8 frames)
        int voice_kill_fade_ms = 200;          // Majikoi/Parfait: 200 ms; Aozora 0x41a070:1788: 0 ms
        int exit_fade_ms = 1500;               // Majikoi/Aozora 0x411c40: 1500 ms; Parfait 0x4125fa: 2000 ms
        int sysvoice_save = -1;                // Majikoi/Parfait: -1; Aozora 0x41aeb5: 7
        int sysvoice_load = -1;                // Majikoi: -1; Aozora 0x41aee5: 8; Parfait 0x42886a: 8
        int sysvoice_config = -1;              // Majikoi: -1; Aozora 0x41af15: 11; Parfait 0x428900: 10
        int sysvoice_exit = -1;                // Majikoi: -1; Aozora 0x411c40: 15; Parfait 0x4125fa: 14

        // Saves & text / typewriter
        int first_autosave_slot = 100;
        int last_autosave_slot = 119;          // Majikoi: 119 (20 autosaves); Aozora 0x423190 / Parfait 0x41e9d0: 109 (10)
        int save_list_rows = 119;              // Majikoi 0x4396a5: 119; Aozora 0x428340 / Parfait 0x41e320: 109
        int face_fade_ms = 0;                  // Majikoi: 0; Aozora 0x42f5d0: 200 (12 f); Parfait 0x425bf0: 333 (20 f)
        int auto_wait_poll_ms = 250;           // Majikoi: 250 ms; Aozora 0x41a070:1767 / Parfait 0x41a2b0: 16 ms
        int default_glyph_fade_frames = 0;     // Majikoi: 0 (uses @f); Aozora 0x4313e0 / Parfait 0x4267e0: 6 frames

        // Effects, animation & UI
        int wave_shift = 6;                    // Majikoi 0x4277d1 / Aozora: 6; Parfait: 3
        int shake_phase_step = 0x2000;         // Majikoi/Aozora 0x410af0: 0x2000 (45 deg/f); Parfait 0x412b90: 7282 (40 deg/f)
        int bgm_toast_note_y = 4;              // Majikoi/Parfait: 4; Aozora CBGMName 0x402990: 3
        int cursor_idle_hide_ms = 3000;        // Majikoi: 3000 ms; Aozora 0x410800 / Parfait 0x4128f0: 5000 ms (300 f)
        int white_transition_fill = 0;         // Majikoi/Aozora: 0 (black); Parfait: 255 (white)
        int backlog_middle_frame = 1;          // BackLog.ani middle frame: Aozora: 1; Parfait: 6
        int backlog_bottom_frame = 2;          // BackLog.ani bottom frame: Aozora: 2; Parfait: 1
        uint32_t ui_save_comment_color = 0xFFFFFFu; // ui_colour(7): Aozora 0xD8F0FF; Parfait/Majikoi 0xFFFFFF
        uint32_t legacy_config_panel_bg = 0x0D1E38u;   // LegacyConfigScreen: Aozora blue / Parfait green
        uint32_t legacy_config_border = 0x38BDF8u;
        uint32_t legacy_config_track_bg = 0x1A3458u;
        uint32_t legacy_config_track_fill = 0x38BDF8u;
    } rules;
    static Rules rules_for(Generation g);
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

    bool is_baldr_sky() const { return id.rfind("BALDRSKY", 0) == 0; }
    // Steam's combined release uses different builtin numbers from the standalone Dive1 binary.
    bool uses_baldr_steam_builtins() const { return generation == Generation::Majikoi && id == "BALDRSKYDIVE2"; }
    bool is_majikoi_family() const {
        return generation == Generation::Majikoi || generation == Generation::MajikoiS || generation == Generation::MajikoiA;
    }
    // Majikoi S and Majikoi A share the interface: A's exe has 168 of S's 170 RTTI classes
    // (CBackLogVoice, CQuickConfigBar, CConfigMenu ...), so S's screens serve both.
    bool is_majikoi_s_family() const {
        return generation == Generation::MajikoiS || generation == Generation::MajikoiA;
    }
    // A System.dat number / text named by its Majikoi S column (A's own column for Majikoi A).
    int s_number(int s_col, int fallback) const;
    std::string s_text(int s_col, const std::string& fallback) const;
    // Map Majikoi 1 System.dat columns and Button.dat rows to each profile's equivalents.
    int ui_number(int m1_col, int fallback) const;
    std::string ui_text(int m1_col, const std::string& fallback) const;
    int ui_button_row(int m1_row) const;
    // The bar with the tabs of the settings and the save list: 535 of 600.
    int tab_bar_y(int height) const {
        return generation == Generation::MajikoiS ? number(395, height - 65) : height - ui_number(42, 30) - 35;
    }

    // Aozora System.dat +0x8cc..+0x8ec: sys_var index for choice/button results and CallFile/CallLocal args.
    int result_sys_var = 34;
    int call_arg_sys_vars[8] = {35, 36, 37, 38, 39, 40, 41, 42};
    // Aozora System.dat +0x544 / +0x8c4 / +0x8c8 (Aozora.exe 0x405310): save comment byte limit, voice switch count, default save font char_id.
    int save_comment_bytes = 44;
    int voice_switch_count = 12;
    int default_save_font_color = 13;
    // SystemVoiceFileName.dat: rows for each character, one for each thing the menus have a line for.
    int system_voice_lines = 16;

    // Majikoi A sold one part at a time (2013-2016): how many builtins the engine its scripts were written for has
    // (A-1 441, A-2 443, A-3 445, A-4 449); 0 = the 451 of A-5, SPARK! and the 2016 bundle, whose numbers the VM uses.
    // ScriptProgram::load turns the others into those.
    // BALDR SKY Dive1 as sold in 2009: 401 (baldr_dive1.h), read as Dive2's 405.
    int engine_builtins = 0;
    static constexpr int BaldrDive1Builtins = 401;
    static constexpr int BaldrDiveXBuiltins = 706, CoreDefenderBuiltins = 403; // baldr_kin.h, read as Dive2's too
    static constexpr int SakahariBuiltins = 398; // Sakaagari Hurricane (2008), read as Majikoi's 405
    // Majikoi's numbers only script_vm_sakahari.cpp knows.
    static constexpr uint32_t SakahariOnly[] = {0x015, 0x024, 0x033, 0x050, 0x092, 0x093, 0x094, 0x095, 0x096, 0x097, 0x098,
                                                0x099, 0x09a, 0x09b, 0x09c, 0x09d, 0x09e, 0x09f, 0x0a0, 0x0e6, 0x124, 0x129,
                                                0x12d, 0x14a, 0x14b, 0x14c, 0x150, 0x151, 0x152, 0x153, 0x156, 0x15b, 0x178};
    // BALDR SKY Dive1 / Dive2 as sold in 2009, not the Steam release (which comes with BaldrUtil.dll).
    bool baldr_2009 = false;
    bool is_sakahari() const { return generation == Generation::Majikoi && engine_builtins == SakahariBuiltins; }
    bool is_baldr_dive1() const { return generation == Generation::Majikoi && engine_builtins == BaldrDive1Builtins; }
    bool is_baldr_divex() const { return generation == Generation::Majikoi && engine_builtins == BaldrDiveXBuiltins; }
    // The fights of Dive1, Dive2 (2009) and DiveX (baldr_battle.h).
    bool has_baldr_battle() const { return baldr_2009 && is_baldr_sky() && !is_core_defender(); }
    static constexpr int FossetteColourGroups = 11; // its settings rows 200..243; the voices follow
    static constexpr int FossetteBuiltins = 231; // fossette.h
    static constexpr int PlatinumBuiltins = 56; // platinum.h
    static constexpr int ForceBuiltins = 211; // force.h
    bool is_force() const { return generation == Generation::Parfait && engine_builtins == ForceBuiltins; }
    bool is_platinum() const { return generation == Generation::Parfait && engine_builtins == PlatinumBuiltins; }
    bool is_fossette() const { return generation == Generation::Majikoi && engine_builtins == FossetteBuiltins; }
    // The scripts and the scene are Aozora's; Fossette has Majikoi's interface around them.
    bool has_aozora_scene() const { return generation == Generation::Aozora || is_fossette(); }
    bool is_core_defender() const { return generation == Generation::Majikoi && engine_builtins == CoreDefenderBuiltins; }
    // The BALDR games whose scripts are loaded with Dive2's numbers.
    bool is_read_as_dive2() const { return is_baldr_dive1() || is_baldr_divex() || is_core_defender(); }
    // Parfait Remake, read as Majikoi A (parfait_remake.h): 476.
    static constexpr int ParfaitRemakeBuiltins = 476;
    static constexpr int GigaStep = 1000; // the games with Parfait Remake's engine: its number + this x the game's
    static bool is_giga(int engine_builtins) { return engine_builtins % GigaStep == ParfaitRemakeBuiltins; }
    bool is_parfait_remake() const { return generation == Generation::MajikoiA && is_giga(engine_builtins); }
    int giga_game() const { return engine_builtins / GigaStep; }
    // Majikoi A in a folder of its own, not a part of the bundle.
    bool is_single_edition() const { return generation == Generation::MajikoiA && system_archive.empty() && !is_parfait_remake(); }

    bool playable() const {
        if (is_read_as_dive2()) return !boot_script.empty();
        return (generation == Generation::Majikoi || generation == Generation::MajikoiS ||
                generation == Generation::MajikoiA || generation == Generation::Aozora ||
                generation == Generation::Parfait) && !boot_script.empty() &&
               !(is_baldr_sky() && !uses_baldr_steam_builtins()); // Dive1 alone: its own builtins and rows are not done
    }

    // read: a file by name (case-insensitive) from any archive; archives: the .pac names without extension.
    static GameProfile detect(const std::string& game_dir,
                              const std::function<std::optional<std::vector<uint8_t>>(const std::string&)>& read,
                              const std::vector<std::string>& archives,
                              const std::string& system_archive = "");
    // Lists the game parts of a folder (1 entry with system_archive == "" for single-game folders;
    // N entries for multi-part folders; empty if not a NeXAS folder).
    static std::vector<GamePart> list_parts(const std::string& game_dir);
    // Resolves an optional part selector ("" / Id / SystemArchive stem / Exe) to a System.dat .pac stem:
    // "" for single-game folders, a .pac stem for multi-part folders, or "__invalid_part__" if unknown.
    static std::string resolve_part_archive(const std::string& game_dir, const std::string& part);
    // A game and a translation of it in one folder are parts too. They share archives: these are the ones of the part
    // (name as the game's own program has it, path), empty when the folder holds no such pair.
    static std::vector<std::pair<std::string, std::string>> copy_archives(const std::string& game_dir, const std::string& system_archive);
    Json to_json() const;

    // The settings of another System.dat-like table (builtin 0x000): what read_system_dat reads.
    void read_system(const DatTable& table);
    std::string system_table = "System.dat"; // the one read last
};

} // namespace nexas
