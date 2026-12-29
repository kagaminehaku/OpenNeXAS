#include "profile.h"
#include "material_brave.h"
#include "parfait_remake.h"
#include "baldr_dive1.h"
#include "baldr_kin.h"
#include "fossette.h"
#include "script.h"
#include "formats.h"
#include "pac_archive.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

namespace nexas {

namespace fs = std::filesystem;

const char* generation_name(Generation g) {
    switch (g) {
    case Generation::Parfait: return "Parfait";
    case Generation::Aozora: return "Aozora";
    case Generation::Majikoi: return "Majikoi";
    case Generation::MajikoiS: return "MajikoiS";
    case Generation::MajikoiA: return "MajikoiA";
    default: return "unknown";
    }
}

GameProfile::Rules GameProfile::rules_for(Generation g) {
    Rules r; // defaults match Majikoi (2009)
    switch (g) {
    case Generation::Aozora:
        r.history_limit = 100;
        r.call_local_builtin = 0x0b8u;
        r.default_volume = 1.0f;
        r.system_se_scale = 1.0;
        r.se_duck_step = 4;
        r.voice_kill_fade_ms = 0;
        r.sysvoice_save = 7;
        r.sysvoice_load = 8;
        r.sysvoice_config = 11;
        r.sysvoice_exit = 15;
        r.last_autosave_slot = 109;
        r.save_list_rows = 109;
        r.face_fade_ms = 200;
        r.auto_wait_poll_ms = 16;
        r.default_glyph_fade_frames = 6;
        r.bgm_toast_note_y = 3;
        r.cursor_idle_hide_ms = 5000;
        r.ui_save_comment_color = 0xD8F0FFu;
        break;
    case Generation::Parfait:
        r.history_limit = 64;
        r.stand_y_offset = 8;
        r.event_char_col = 8;
        r.call_local_builtin = 0xffffffffu;
        r.default_volume = 1.0f;
        r.system_se_scale = 1.0;
        r.exit_fade_ms = 2000;
        r.sysvoice_load = 8;
        r.sysvoice_config = 10;
        r.sysvoice_exit = 14;
        r.last_autosave_slot = 109;
        r.save_list_rows = 109;
        r.face_fade_ms = 333;
        r.auto_wait_poll_ms = 16;
        r.default_glyph_fade_frames = 6;
        r.wave_shift = 3;
        r.shake_phase_step = 7282;
        r.cursor_idle_hide_ms = 5000;
        r.white_transition_fill = 255;
        r.backlog_middle_frame = 6;
        r.backlog_bottom_frame = 1;
        r.legacy_config_panel_bg = 0x0A2812u;
        r.legacy_config_border = 0xC8A848u;
        r.legacy_config_track_bg = 0x164420u;
        r.legacy_config_track_fill = 0x48B858u;
        break;
    case Generation::MajikoiS:
        // DATA (Task A5/A6): System.bin calls local subroutines via 0x041 (returning via 0x042).
        r.call_local_builtin = 0x041u;
        break;
    case Generation::MajikoiA:
        // DATA (Script1..5.pac System.bin): local subroutines are called via 9-arg 0x047 (returning via 0-arg 0x048).
        r.call_local_builtin = 0x047u;
        break;
    case Generation::Majikoi:
    case Generation::Unknown:
    default:
        break;
    }
    return r;
}

static std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

static bool ends_with(const std::string& s, const char* tail) {
    size_t n = strlen(tail);
    return s.size() >= n && lower(s.substr(s.size() - n)) == tail;
}

static std::string path_utf8(const fs::path& p) {
#if defined(__cpp_char8_t)
    auto s = p.u8string();
    return std::string(s.begin(), s.end());
#else
    return p.u8string();
#endif
}

static fs::path utf8_path(const std::string& s) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(s.begin(), s.end()));
#else
    return fs::u8path(s);
#endif
}

// The game's own .exe in the folder: not the installer, checker or launcher tools that come with it.
static std::vector<std::string> game_exes(const std::string& game_dir) {
    static const char* const helpers[] = {"uninstall.exe", "filechk.exe", "startuptool.exe", "alphacheck.exe",
                                          "launcher.exe", "autoupdate.exe"};
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(utf8_path(game_dir), ec)) {
        std::string name = path_utf8(e.path().filename());
        if (!e.is_regular_file(ec) || !ends_with(name, ".exe")) continue;
        if (std::find(std::begin(helpers), std::end(helpers), lower(name)) == std::end(helpers)) out.push_back(name);
    }
    std::sort(out.begin(), out.end());
    return out;
}

// Aozora's System.dat: 0x900-byte fixed struct (loaded to 0xa86b80 in Aozora.exe).
static std::string cell_sjis(const std::vector<uint8_t>& data, size_t offset, size_t max_len) {
    if (offset >= data.size()) return {};
    size_t avail = std::min(max_len, data.size() - offset);
    const char* p = reinterpret_cast<const char*>(data.data() + offset);
    const std::string_view cell(p, strnlen(p, avail));
    TextEncoding text(false); // a translation's font has a Chinese name
    text.add(cell);
    return text.decode(cell);
}

static std::string cell_0x80(const std::vector<uint8_t>& data, size_t index) {
    return cell_sjis(data, index * 0x80, 0x80);
}

static int32_t le32_at(const std::vector<uint8_t>& data, size_t offset, int32_t fallback = 0) {
    if (offset + 4 > data.size()) return fallback;
    return static_cast<int32_t>(data[offset] | (data[offset + 1] << 8) | (data[offset + 2] << 16) |
                                (static_cast<uint32_t>(data[offset + 3]) << 24));
}

static void read_aozora_system_dat(GameProfile& p, const std::vector<uint8_t>& d) {
    p.exe = cell_0x80(d, 0);
    p.id = cell_0x80(d, 1);
    p.title = cell_0x80(d, 2);
    p.version = cell_0x80(d, 3);
    p.font = cell_0x80(d, 6);
    p.width = le32_at(d, 0x388, 800);
    p.height = le32_at(d, 0x38c, 600);
    if (p.width <= 0 || p.height <= 0) { p.width = 800; p.height = 600; }
    p.weekday_base = le32_at(d, 0x39c, 0);        // Aozora System.dat +0x39c (CMain_004226f0:7835)
    p.leap_year = le32_at(d, 0x3a0, 0) != 0;      // Aozora System.dat +0x3a0 (CMain_004226f0:7853)
    p.save_comment_bytes = le32_at(d, 0x544, 44); // Aozora System.dat +0x544 (DAT_00a870c8)
    p.voice_switch_count = le32_at(d, 0x8c4, 12); // Aozora System.dat +0x8c4 (DAT_00a87444)
    p.default_save_font_color = le32_at(d, 0x8c8, 13); // Aozora System.dat +0x8c8 (DAT_00a87448)
    p.boot_script = cell_sjis(d, 0x3a4, 0x80);
    if (p.boot_script.empty()) p.boot_script = "System.bin";
    p.boot_function = le32_at(d, 0x424, 0);
    p.title_script = cell_sjis(d, 0x428, 0x80);
    if (p.title_script.empty()) p.title_script = p.boot_script;
    p.title_function = le32_at(d, 0x4a8, 1);

    GameProfile::Layout& l = p.layout;
    l.scroll_bar_width = le32_at(d, 0x398, l.scroll_bar_width);
    l.notice_box_x = le32_at(d, 0x504, 200);
    l.notice_box_y = le32_at(d, 0x508, 260);
    l.window_x = le32_at(d, 0x4ac, 19);
    l.window_y = le32_at(d, 0x4b0, 410);
    l.text_x = le32_at(d, 0x4b4, 116);
    l.text_y = le32_at(d, 0x4b8, 16);
    l.text_width = le32_at(d, 0x4bc, 616);
    l.row_inset = le32_at(d, 0x4c0, 12);
    l.wait_anim_x = le32_at(d, 0x4c4, 734);
    l.wait_anim_y = le32_at(d, 0x4c8, 140);
    l.wait_icon_x = le32_at(d, 0x4cc, 732);
    l.wait_icon_y = le32_at(d, 0x4d0, -12);
    l.face_x = le32_at(d, 0x4d4, 12);
    l.face_y = le32_at(d, 0x4d8, 34);
    l.name_x = le32_at(d, 0x4dc, 19);
    l.name_y = le32_at(d, 0x4e0, 358);
    l.name_text_x = le32_at(d, 0x4e4, 108);
    l.name_text_y = le32_at(d, 0x4e8, 24);
    l.day_window_x = le32_at(d, 0x4ec, 8);
    l.day_window_y = le32_at(d, 0x4f0, 8);
    l.day_text_cx = le32_at(d, 0x4f4, 105);
    l.day_text_y = le32_at(d, 0x4f8, 24);
    l.check_window_x = le32_at(d, 0x4fc, 185);
    l.check_window_y = le32_at(d, 0x500, 245);
    l.backlog_text_x = le32_at(d, 0x52c, 144);
    l.control_bar_x = le32_at(d, 0x530, 195);
    l.system_bar_x = le32_at(d, 0x534, 505);
    l.mode_bar_x = le32_at(d, 0x538, 430);
    l.skip_bar_x = le32_at(d, 0x53c, 448);
    // Font size groups at +0x578 (16 groups × 16 bytes: w, h, spacing, line_gap; Aozora 0x430560 / 0x4313e0).
    for (int g = 0; g < 16; ++g)
        for (int k = 0; k < 4; ++k)
            l.aozora_size_groups[g][k] = le32_at(d, 0x578 + g * 16 + k * 4, 0);
    // Group 2 (message text, +0x598), group 6 (ruby, +0x5d8), group 7 (name, +0x5e8), group 8 (choices, +0x5f8).
    l.font_width = le32_at(d, 0x598, 22);
    l.font_height = le32_at(d, 0x59c, 30);
    l.font_spacing = le32_at(d, 0x5a0, 0);
    l.line_gap = le32_at(d, 0x5a4, 14);
    l.ruby_width = le32_at(d, 0x5d8, 10);
    l.ruby_height = le32_at(d, 0x5dc, 10);
    l.ruby_gap = le32_at(d, 0x5e0, 0);
    l.name_font_width = le32_at(d, 0x5e8, l.font_width);
    l.name_font_height = le32_at(d, 0x5ec, l.font_height);
    l.name_font_spacing = le32_at(d, 0x5f0, l.font_spacing);
    l.choice_char_width = le32_at(d, 0x5f8, 22);
    // CString 0x4301c0 enables kinsoku and hanging indent unconditionally for message/backlog types (1, 2, 0x10).
    l.kinsoku = true;
    l.hang_indent = true;
    // CMessageLine (0x424490): System.dat +0x554..+0x55c main RGB, +0x560..+0x568 shadow RGB.
    auto rgb_at = [&](size_t off, uint32_t fb) {
        if (off + 12 > d.size()) return fb;
        uint32_t r = static_cast<uint32_t>(std::clamp(le32_at(d, off, 0), 0, 255));
        uint32_t g = static_cast<uint32_t>(std::clamp(le32_at(d, off + 4, 0), 0, 255));
        uint32_t b = static_cast<uint32_t>(std::clamp(le32_at(d, off + 8, 0), 0, 255));
        return 0xFF000000u | (r << 16) | (g << 8) | b;
    };
    l.underline_color = rgb_at(0x554, 0xFF58ACFAu);
    l.underline_shadow = rgb_at(0x560, 0xFF285078u);

    p.result_sys_var = le32_at(d, 0x8cc, 34);
    for (int i = 0; i < 8; ++i) p.call_arg_sys_vars[i] = le32_at(d, 0x8d0 + i * 4, 35 + i);
}

static void read_system_dat(GameProfile& p, const DatTable& t) {
    // Some Majikoi-era games (e.g. Baldr Sky Dive2: 496 cols) omit Majikoi 1's two columns at
    // 69-70 (shifting ReplayMode.bin..end down by 2, so Visual.dat sits at col 79 instead of 81).
    const int shift = (t.columns() == 496 && t.is_string(79) && ends_with(t.get_str(0, 79), ".dat")) ? 2 : 0;
    auto map_col = [&](int col) { return (shift && col >= 71) ? col - shift : col; };
    auto str = [&](int col) {
        int c = map_col(col);
        return c >= 0 && c < t.columns() && t.is_string(c) ? t.get_str(0, c) : std::string();
    };
    auto num = [&](int col, int fallback) {
        int c = map_col(col);
        return c >= 0 && c < t.columns() && !t.is_string(c) ? t.get_int(0, c) : fallback;
    };
    p.exe = str(0);
    p.id = str(1);
    p.title = str(2);
    p.version = str(3);
    p.width = num(11, 800);
    p.height = num(12, 600);
    p.font = str(13);
    p.weekday_base = num(63, 0);
    p.leap_year = num(64, 0) != 0;
    p.save_comment_bytes = num(229, 44);
    // Columns 65/66: boot script/function (Baldr Sky Dive1 EXE 0x5fa807/0x5fa80d and
    // 0x5f79fb/0x5f7a02: col 66 @0x9d2cd8, col 65 @0x9d2cbc).
    if (ends_with(str(65), ".bin")) {
        p.boot_script = str(65);
        p.boot_function = num(66, 0);
    } else {
        p.notes.push_back("System.dat column 65 is not a script: \"" + str(65) + "\"");
    }
    // Columns 67/68: return-to-title script/function (Baldr Sky Dive1 EXE 0x5ea516/0x5ea51d:
    // col 68 @0x9d2cf8, col 67 @0x9d2cdc, started at 0x5f6ed0; Baldr Sky is System.bin #1).
    if (p.is_baldr_sky() && ends_with(str(67), ".bin")) {
        p.title_script = str(67);
        p.title_function = num(68, p.rules.title_function);
    }
    p.tables.clear();
    p.sprites.clear();
    for (int c = 81; map_col(c) < t.columns(); ++c) {
        std::string s = str(c);
        if (s.empty()) break;
        if (ends_with(s, ".dat")) p.tables.push_back(s);
        else if (ends_with(s, ".spm")) p.sprites.push_back(s);
        else break;
    }
    const int logical_cols = t.columns() + shift;
    p.numbers.assign(logical_cols, std::nullopt);
    p.texts.assign(logical_cols, std::string());
    for (int c = 0; c < logical_cols; ++c) {
        if (shift && (c == 69 || c == 70)) continue;
        int src = map_col(c);
        if (src >= 0 && src < t.columns()) {
            if (!t.is_string(src)) p.numbers[c] = t.get_int(0, src);
            else p.texts[c] = t.get_str(0, src);
        }
    }
    GameProfile::Layout& l = p.layout;
    l.window_x = num(117, l.window_x);
    l.window_y = num(118, l.window_y);
    l.text_x = num(119, l.text_x);
    l.text_y = num(120, l.text_y);
    l.text_width = num(121, l.text_width);
    l.kinsoku = num(32, 0) != 0;
    l.hang_indent = num(33, 0) != 0;
    l.row_inset = num(122, l.row_inset);
    l.font_width = num(432, l.font_width);
    l.font_height = num(433, l.font_height);
    l.font_spacing = num(434, l.font_spacing);
    l.line_gap = num(435, l.line_gap);
    l.choice_char_width = num(456, l.choice_char_width);
    if (std::string s = str(36); !s.empty()) l.name_open = s;
    if (std::string s = str(37); !s.empty()) l.name_close = s;
    // Majikoi! Love Me Seriously! has both columns empty: the name stands alone.
    if (str(36).empty() && str(37).empty() && map_col(37) < t.columns() && t.is_string(map_col(36)) && t.is_string(map_col(37)))
        l.name_open.clear(), l.name_close.clear();
    l.scroll_bar_width = num(42, l.scroll_bar_width);
    l.backlog_top_anim = num(168, l.backlog_top_anim);
    l.backlog_middle_anim = num(169, l.backlog_middle_anim);
    l.backlog_bottom_anim = num(170, l.backlog_bottom_anim);
    l.backlog_cursor_top_anim = num(171, l.backlog_cursor_top_anim);
    l.backlog_cursor_middle_anim = num(172, l.backlog_cursor_middle_anim);
    l.backlog_cursor_bottom_anim = num(173, l.backlog_cursor_bottom_anim);
    l.backlog_voice_anim = num(174, l.backlog_voice_anim);
    l.backlog_voice_x = num(175, l.backlog_voice_x);
    l.backlog_voice_y = num(176, l.backlog_voice_y);
    l.backlog_text_x = num(179, l.backlog_text_x);
    l.wait_anim_x = num(126, l.wait_anim_x);
    l.wait_anim_y = num(127, l.wait_anim_y);
    l.wait_icon_x = num(129, l.wait_icon_x);
    l.wait_icon_y = num(130, l.wait_icon_y);
    l.wait_anim = num(123, l.wait_anim);
    l.wait_anim_read = num(124, l.wait_anim_read);
    l.enter_mark_anim = num(125, l.enter_mark_anim);
    l.read_mark_anim = num(128, l.read_mark_anim);
    l.face_x = num(133, l.face_x);
    l.face_y = num(134, l.face_y);
    l.control_bar_x = num(187, l.control_bar_x);
    l.system_bar_x = num(190, l.system_bar_x);
    l.auto_bar_anim = num(191, l.auto_bar_anim);
    l.mode_bar_x = num(192, l.mode_bar_x);
    l.skip_bar_anim = num(193, l.skip_bar_anim);
    l.skip_bar_x = num(194, l.skip_bar_x);
    l.back_red = num(19, l.back_red);
    l.back_green = num(20, l.back_green);
    l.back_blue = num(21, l.back_blue);
    l.back_alpha = num(22, l.back_alpha);
    l.interlace_alpha = num(23, l.interlace_alpha);
    // 99999 leaves the counter as it was (0x431aa9); the defaults are まじこい！'s values.
    auto cam = [&](int col, int& v) { if (int n = num(col, 99999); n != 99999) v = n; };
    cam(54, p.camera.zoom);
    cam(55, p.camera.eye_x);
    cam(56, p.camera.eye_y);
    if (p.width <= 0 || p.height <= 0) {
        p.notes.push_back("System.dat columns 11/12 are not a screen size");
        p.width = 800;
        p.height = 600;
    }
}

// Fossette: Majikoi's columns, and Aozora's places in the scene (fossette.h; the offsets are Aozora's in another order).
static void read_fossette_system_dat(GameProfile& p, const std::vector<uint8_t>& d) {
    const auto table = fossette_system(d);
    read_system_dat(p, *table);
    for (auto& n : p.numbers)
        if (n == FossetteNoNumber) n.reset();
    p.title_script = cell_sjis(d, 0x26c, 0x40);
    p.title_function = le32_at(d, 0x2ac, 1);
    p.voice_switch_count = le32_at(d, 0x1090, 28);
    p.default_save_font_color = le32_at(d, 0x1094, 31);
    p.result_sys_var = le32_at(d, 0x1098, 2);
    for (int i = 0; i < 8; ++i) p.call_arg_sys_vars[i] = le32_at(d, 0x109c + i * 4, 3 + i);
    GameProfile::Layout& l = p.layout;
    for (int g = 0; g < 16; ++g)
        for (int k = 0; k < 4; ++k) l.aozora_size_groups[g][k] = le32_at(d, 0xd44 + g * 16 + k * 4, 0);
    auto rgb = [&](size_t off) {
        auto part = [&](size_t i) { return static_cast<uint32_t>(std::clamp(le32_at(d, off + 4 * i, 0), 0, 255)); };
        return 0xFF000000u | part(0) << 16 | part(1) << 8 | part(2);
    };
    l.underline_color = rgb(0xd20), l.underline_shadow = rgb(0xd2c);
    l.ruby_width = l.aozora_size_groups[6][0], l.ruby_height = l.aozora_size_groups[6][1], l.ruby_gap = l.aozora_size_groups[6][2];
}

static void read_majikoi_s_system_dat(GameProfile& p, const DatTable& t) {
    auto str = [&](int col) { return col < t.columns() && t.is_string(col) ? t.get_str(0, col) : std::string(); };
    auto num = [&](int col, int fallback) { return col < t.columns() && !t.is_string(col) ? t.get_int(0, col) : fallback; };

    // EXE 0x514e80 / 0x51d660: System.dat loaded into 0x0083a680..0x0083bd08.
    p.exe = str(0);      // EXE 0x514f76
    p.id = str(1);       // EXE 0x5139ce / 0x51d8cc
    p.title = str(2);    // EXE 0x50d1d8 / 0x51d8cc
    p.version = str(3);  // EXE 0x447790
    // EXE 0x42f52f / 0x51d7e0: base screen size 800x600
    p.width = num(22, 800);
    p.height = num(23, 600);
    // EXE 0x56dcc7 / 0x57ccc0: default font face "ＭＳ ゴシック"
    p.font = str(199);
    // Majikoi S has no CDayWindow (cols 45-56 are all 12 camera defaults, EXE 0x50bdb0 / 0x55b3f0).
    p.weekday_base = 0;
    p.leap_year = false;

    // EXE 0x51db07 (57/58 boot), 0x51662e/0x55cd63/0x569cbf (59/60 exit skit), 0x51db1a (61/62 alt boot),
    // 0x516ab5/0x516ae8 (63-66 preloaded slots), 0x55d48a (67/68 return-to-title).
    if (ends_with(str(57), ".bin")) {
        p.boot_script = str(57);
        p.boot_function = num(58, 0);
    } else {
        p.notes.push_back("System.dat column 57 is not a script: \"" + str(57) + "\"");
    }
    if (ends_with(str(59), ".bin")) {
        p.exit_script = str(59);
        p.exit_function = num(60, 1);
    }
    if (ends_with(str(67), ".bin")) {
        p.title_script = str(67);
        p.title_function = num(68, 11);
    }

    // EXE 0x514f94: cols 73-88 patch archives (Update8..Update) and cols 89-112 base archives.
    p.patch_archives.clear();
    p.archive_order.clear();
    for (int c = 73; c <= 112; c += 2) {
        std::string a = str(c);
        if (!a.empty()) {
            if (c <= 88) p.patch_archives.push_back(a);
            p.archive_order.push_back(a);
        }
    }

    // EXE 0x515108..0x5155e0 / 0x51c550..0x53cd01: cols 242-265 (.dat tables, 24) & 266-276 (.spm sprites, 11).
    p.tables.clear();
    p.sprites.clear();
    for (int c = 242; c < t.columns() && t.is_string(c); ++c) {
        const std::string& s = t.get_str(0, c);
        if (ends_with(s, ".dat")) p.tables.push_back(s);
        else if (ends_with(s, ".spm")) p.sprites.push_back(s);
        else break;
    }

    p.numbers.assign(t.columns(), std::nullopt);
    p.texts.assign(t.columns(), std::string());
    for (int c = 0; c < t.columns(); ++c)
        if (!t.is_string(c)) p.numbers[c] = t.get_int(0, c);
        else p.texts[c] = t.get_str(0, c);

    // Every layout column below is verified against majikois_mem.exe (Task B4).
    GameProfile::Layout& l = p.layout;
    l.kinsoku = num(278, 1) != 0;            // EXE 0x4ffd98 / 0x502547
    l.hang_indent = num(279, 1) != 0;        // EXE 0x5006e4 / 0x5019d0
    l.window_x = num(286, l.window_x);       // EXE 0x53f453 / 0x56a0db / 0x58697b (0)
    l.window_y = num(287, l.window_y);       // EXE 0x53f45f / 0x56a0cd / 0x586985 (425)
    l.text_x = num(288, l.text_x);           // EXE 0x5590a8 / 0x56a0d5 (170)
    l.text_y = num(289, l.text_y);           // EXE 0x559098 / 0x56a0c8 (40)
    l.text_width = num(290, l.text_width);   // EXE 0x559087 / 0x56a0c2 (600)
    l.row_inset = num(291, l.row_inset);     // EXE 0x502b3d (0)
    l.wait_anim = num(292, l.wait_anim);             // EXE 0x586cc8 (Interface.spm anim 10)
    l.wait_anim_read = num(293, l.wait_anim_read);   // EXE 0x586d0a (Interface.spm anim 11)
    l.enter_mark_anim = num(294, l.enter_mark_anim); // EXE 0x586af9 (Interface.spm anim 12)
    l.wait_anim_x = num(295, l.wait_anim_x);         // EXE 0x5869a9 (760)
    l.wait_anim_y = num(296, l.wait_anim_y);         // EXE 0x5869a3 (140)
    l.read_mark_anim = num(297, l.read_mark_anim);   // EXE 0x586b61 (Interface.spm anim 13)
    l.wait_icon_x = num(298, l.wait_icon_x);         // EXE 0x586a0f (750)
    l.wait_icon_y = num(299, l.wait_icon_y);         // EXE 0x586a0a (-10)
    l.face_x = num(301, l.face_x);                   // EXE 0x50aba3 (0; cols 303-305 are mascot bounds EXE 0x53f64f)
    l.face_y = num(302, l.face_y);                   // EXE 0x50abbc (-30)
    l.name_x = num(314, l.name_x);                   // EXE 0x542193 (120)
    l.name_y = num(315, l.name_y);                   // EXE 0x54219f (425)
    l.name_text_x = num(320, l.name_text_x);         // EXE 0x55938d (108, centered when col 318/319 != 0)
    l.name_text_y = num(321, l.name_text_y);         // EXE 0x559397 (24)
    l.notice_box_x = num(345, l.notice_box_x);       // EXE 0x5030e1 (200; anim 28 at col 344 EXE 0x50316f)
    l.notice_box_y = num(346, l.notice_box_y);       // EXE 0x5030ec (260)
    if (std::string s = str(347); !s.empty()) l.name_open = s;  // EXE 0x50cf90 ("【")
    if (std::string s = str(348); !s.empty()) l.name_close = s; // EXE 0x50cfa0 ("】")
    l.backlog_voice_anim = num(355, l.backlog_voice_anim); // EXE 0x5051a7 (Interface.spm anim 41)
    l.backlog_voice_x = num(358, l.backlog_voice_x);       // EXE 0x504bd2 (14; col 356=9 is anim id EXE 0x505106)
    l.backlog_voice_y = num(359, l.backlog_voice_y);       // EXE 0x504bbe (-1 = vertically centered)
    l.backlog_top_anim = num(362, l.backlog_top_anim);     // EXE 0x50628f (Interface.spm anim 35)
    l.backlog_middle_anim = num(363, l.backlog_middle_anim); // EXE 0x5062e7 (Interface.spm anim 36)
    l.backlog_bottom_anim = num(364, l.backlog_bottom_anim); // EXE 0x50633f (Interface.spm anim 37)
    l.backlog_cursor_top_anim = num(365, l.backlog_cursor_top_anim);       // EXE 0x506397 (anim 38)
    l.backlog_cursor_middle_anim = num(366, l.backlog_cursor_middle_anim); // EXE 0x5063f6 (anim 39)
    l.backlog_cursor_bottom_anim = num(367, l.backlog_cursor_bottom_anim); // EXE 0x506455 (anim 40)
    l.backlog_text_x = num(368, 135) + num(369, 10);       // EXE 0x5056a3 (135) + EXE 0x50655e (10) = 145
    l.scroll_bar_width = num(371, l.scroll_bar_width);     // EXE 0x4ef4eb (30; anims 42-45 at 373-376 EXE 0x4ef150)
    l.control_bar_x = num(378, l.control_bar_x);           // EXE 0x568902 (195; anim 46 at col 377)
    l.system_bar_x = num(381, l.system_bar_x);             // EXE 0x566de2 (505; anim 48 at col 380)
    l.auto_bar_anim = num(382, l.auto_bar_anim);           // EXE 0x568d43 (Interface.spm anim 49)
    l.mode_bar_x = num(383, l.mode_bar_x);                 // EXE 0x568cd2 (430)
    l.skip_bar_anim = num(384, l.skip_bar_anim);           // EXE 0x5678e9 (Interface.spm anim 50)
    l.skip_bar_x = num(385, l.skip_bar_x);                 // EXE 0x567882 (430)
    // EXE 0x57cde0..0x57ce0d / 0x5291b3: menu backdrop RGB (cols 158-160), alpha (161), interlace alpha (162).
    l.back_red = num(158, l.back_red);
    l.back_green = num(159, l.back_green);
    l.back_blue = num(160, l.back_blue);
    l.back_alpha = num(161, l.back_alpha);
    l.interlace_alpha = num(162, l.interlace_alpha);
    // EXE 0x56dcd4 (group 2: 22x30 gap 4), 0x5018fb (group 6: 10x10 ruby),
    // 0x5593a7 (group 7: 22x30 name), 0x50801b (group 8: 22x30 choice).
    l.font_width = num(650, l.font_width);
    l.font_height = num(651, l.font_height);
    l.font_spacing = num(652, l.font_spacing);
    l.line_gap = num(653, l.line_gap);
    l.ruby_width = num(666, l.ruby_width);
    l.ruby_height = num(667, l.ruby_height);
    l.ruby_gap = num(668, l.ruby_gap);
    l.name_font_width = num(670, l.name_font_width);
    l.name_font_height = num(671, l.name_font_height);
    l.name_font_spacing = num(672, l.name_font_spacing);
    l.choice_char_width = num(674, l.choice_char_width);

    p.save_comment_bytes = num(431, 40);     // EXE 0x5408e0
    p.voice_switch_count = num(738, 76);     // EXE 0x543bef / 0x5840b1
    p.default_save_font_color = num(739, 102); // EXE 0x5064e2 / 0x513ccd

    // EXE 0x50bdb0 / 0x55b3f0: cols 45-56 are camera defaults (99999 leaves counter unchanged);
    // cols 51-53 = zoom (100), eye_x (400), eye_y (150).
    auto cam = [&](int col, int& v) { if (int n = num(col, 99999); n != 99999) v = n; };
    cam(51, p.camera.zoom);
    cam(52, p.camera.eye_x);
    cam(53, p.camera.eye_y);

    if (p.width <= 0 || p.height <= 0) {
        p.notes.push_back("System.dat columns 22/23 are not a screen size");
        p.width = 800;
        p.height = 600;
    }
}

// The single editions of Majikoi A-1 and A-2 (2013) have fewer columns than the 707 the reader below knows. DATA (the
// five editions' System.dat, column by column; every value they share is the same):
//   A-2, 694: the 707 without 25..36 and 69.
//   A-1, 753: A-2's without 1..4 (StartUpTool.exe .. Uninstall.exe) and 194 (PackList.dat), and with Majikoi S's list of
//   32 archives (name, kind) at 81..144 instead of that file.
constexpr int kA1ArchiveColumn = 81, kA1ArchiveCount = 32;

static std::unique_ptr<DatTable> majikoi_a_columns(const DatTable& t) {
    std::vector<int> from;
    for (int c = 0; c < 707; ++c) {
        int two = c <= 24 ? c : c <= 36 || c == 69 ? DatTable::NoNumber : c < 69 ? c - 12 : c - 13;
        if (t.columns() == 753 && two > 0)
            two = two <= 4 || two == 194 ? DatTable::NoString : two <= 84 ? two - 4 : two < 194 ? two + 60 : two + 59;
        from.push_back(two);
    }
    return t.with_columns(from);
}

using ArchiveList = std::vector<std::pair<std::string, int>>; // name, kind

// listed: the archives when System.dat itself names them (A-1's single edition), else PackList.dat has them.
static void read_majikoi_a_system_dat(
    GameProfile& p, const DatTable& t,
    const std::function<std::optional<std::vector<uint8_t>>(const std::string&)>& read = {}, ArchiveList listed = {}) {
    auto str = [&](int col) { return col < t.columns() && t.is_string(col) ? t.get_str(0, col) : std::string(); };
    auto num = [&](int col, int fallback) { return col < t.columns() && !t.is_string(col) ? t.get_int(0, col) : fallback; };

    // EXE A-1 0x48db90: System.dat (1 row x 707 columns) loaded into 0x6769b0..0x677d2c.
    p.exe = str(0);      // EXE A-1 0x48b516 / 0x48b5e4 ("まじこいＡ－１.exe" .. "まじこいＡ－５.exe")
    p.id = str(5);       // EXE A-1 0x488a46 / 0x4955c2 ("MAJIKOI_A1" .. "MAJIKOI_A5"; col 8 disc label at 0x4718cb)
    p.title = str(6);    // EXE A-1 0x471a8c / 0x4724e0 / 0x488a00 ("真剣で私に恋しなさい！Ａ－１" .. "Ａ－５")
    p.version = str(7);  // EXE A-1 0x42607b / 0x42648a ("1.00")
    p.width = num(38, 800);  // EXE A-1 0x46a53d / 0x470962 / 0x472719: base screen size 800x600 (40-41: 1024x1024 cap; 42-57: window sizes)
    p.height = num(39, 600); // EXE A-1 0x46a531 / 0x470959
    p.font = str(163);   // EXE A-1 0x4942f7 / 0x5020d5 ("ＭＳ ゴシック")
    // EXE A-1 0x4740a0 (col 69: @h/@H auto stand-face sync = 0) and 0x46e640 / 0x4ca5d0 (cols 70..81: 12 camera defaults; no CDayWindow).
    p.weekday_base = 0;
    p.leap_year = false;

    // EXE A-1 0x472e02 / 0x4a8b53 (82/83 boot System.bin #0), 0x489970 / 0x46da70 / 0x4c94f0 (84/85 exit skit System.bin #1),
    // 0x472de8 (86/87 alt boot #2), 0x472e41 / 0x4881d3 (88/89 #3), 0x472e7e / 0x488107 (90/91 #4),
    // 0x46d9a0 (92/93 return to title System.bin #11), 0x4a8fdf / 0x4b994d (94/95 ReplayMode.bin #0),
    // 0x4a9016 / 0x4b9a28 (96/97 EventMode.bin #0).
    if (ends_with(str(82), ".bin")) {
        p.boot_script = str(82);
        p.boot_function = num(83, 0);
    } else {
        p.notes.push_back("System.dat column 82 is not a script: \"" + str(82) + "\"");
    }
    if (ends_with(str(84), ".bin")) {
        p.exit_script = str(84);
        p.exit_function = num(85, 1);
    }
    if (ends_with(str(92), ".bin")) {
        p.title_script = str(92);
        p.title_function = num(93, 11);
    }

    // EXE A-1 0x48b450 (bootstrap CPack loads System.dat at 0x48db90 and PackList.dat col 207 at 0x493720,
    // resets at 0x59b3c0, and mounts PackList.dat rows up to the first type != 0 row before reloading tables),
    // 0x4719c0 / 0x471800 (runtime CPack mounts all PackList.dat rows 0..N-1 in row order: type 0 optional,
    // type 1 required/disc, type 2..3 optional on [0x676537], type 3 directory fallback 0x59c650), and
    // 0x59bc80 ("Config.pac" -> "<exe_stem>.pac" alias at 0x59be47 via 0x59b9b0 / 0x59bba0; missing .pac
    // ignored at 0x59be85; first-wins hash insertion at 0x59c5b6 / 0x41afd0).
    p.patch_archives.clear();
    p.archive_order.clear();
    p.voice_archives.clear();
    p.script_archive = "Script";
    std::string cfg_stem = p.system_archive;
    if (cfg_stem.empty() && !p.exe.empty()) {
        size_t dot = p.exe.find('.');
        cfg_stem = dot == std::string::npos ? p.exe : p.exe.substr(0, dot);
    }
    std::string pack_list_name = str(207);
    if (!pack_list_name.empty() && read)
        if (auto pack_raw = read(pack_list_name))
            if (auto pack_tbl = DatTable::parse(pack_raw->data(), pack_raw->size());
                pack_tbl && pack_tbl->columns() >= 1 && pack_tbl->is_string(0))
                for (int r = 0; r < pack_tbl->count(); ++r)
                    listed.emplace_back(pack_tbl->get_str(r, 0),
                                        pack_tbl->columns() >= 2 && !pack_tbl->is_string(1) ? pack_tbl->get_int(r, 1) : 0);
    const bool has_config_row =
        std::any_of(listed.begin(), listed.end(), [](const auto& row) { return lower(row.first) == "config"; });
    bool before_config = has_config_row;
    for (auto [a, type] : listed) {
        if (a.empty()) continue;
        std::string low = lower(a);
        if (low == "config") {
            before_config = false;
            if (!cfg_stem.empty()) a = cfg_stem;
            p.archive_order.push_back(a);
            continue;
        }
        bool is_patch = has_config_row ? (before_config && type == 0)
                                       : (type == 0 && (low == "update" || (low.size() > 6 && low.rfind("update", 0) == 0)));
        if (is_patch) p.patch_archives.push_back(a);
        p.archive_order.push_back(a);
        if (low.rfind("script", 0) == 0) p.script_archive = a;
        if (low.rfind("voice", 0) == 0) p.voice_archives.push_back(a);
    }
    if (!cfg_stem.empty() &&
        std::none_of(p.archive_order.begin(), p.archive_order.end(),
                     [&](const std::string& s) { return lower(s) == lower(cfg_stem); })) {
        p.archive_order.push_back(cfg_stem);
    }

    // EXE A-1 0x48b609..0x48bb9d / 0x50cb30 (cols 207-231: 25 .dat tables) and 0x471515 / 0x506061..0x50d260 (cols 232-242: 11 .spm sprites).
    p.tables.clear();
    p.sprites.clear();
    for (int c = pack_list_name.empty() ? 208 : 207; c < t.columns() && t.is_string(c); ++c) { // A-1 alone has no PackList.dat
        const std::string& s = t.get_str(0, c);
        if (ends_with(s, ".dat")) p.tables.push_back(s);
        else if (ends_with(s, ".spm")) p.sprites.push_back(s);
        else break;
    }

    p.numbers.assign(t.columns(), std::nullopt);
    p.texts.assign(t.columns(), std::string());
    for (int c = 0; c < t.columns(); ++c)
        if (!t.is_string(c)) p.numbers[c] = t.get_int(0, c);
        else p.texts[c] = t.get_str(0, c);

    // Every layout column below is verified against A1_mem.exe (sysdat_a1_refs.txt, 0x6769b0..0x677d2c).
    GameProfile::Layout& l = p.layout;
    l.kinsoku = num(244, 1) != 0;            // EXE A-1 0x4e2728 / 0x4e4349 (1)
    l.hang_indent = num(245, 1) != 0;        // EXE A-1 0x4e2a77 / 0x4e313d (1)
    l.window_x = num(252, l.window_x);       // EXE A-1 0x4d1b32 / 0x4e1043 (0)
    l.window_y = num(253, l.window_y);       // EXE A-1 0x4d1b27 / 0x4e104f (436)
    l.text_x = num(254, l.text_x);           // EXE A-1 0x474466 / 0x4e09fa (170)
    l.text_y = num(255, l.text_y);           // EXE A-1 0x474456 / 0x4c9899 (34)
    l.text_width = num(256, l.text_width);   // EXE A-1 0x474444 / 0x4e0a13 (600)
    l.row_inset = num(257, l.row_inset);     // EXE A-1 0x4e493f (0)
    l.wait_anim = num(258, l.wait_anim);             // EXE A-1 0x4d1da5 (Interface.spm anim 10)
    l.wait_anim_read = num(259, l.wait_anim_read);   // EXE A-1 0x4d1dcc (Interface.spm anim 11)
    l.enter_mark_anim = num(260, l.enter_mark_anim); // EXE A-1 0x4d1c98 (Interface.spm anim 12)
    l.wait_anim_x = num(261, l.wait_anim_x);         // EXE A-1 0x4d1b56 (760)
    l.wait_anim_y = num(262, l.wait_anim_y);         // EXE A-1 0x4d1b50 (130)
    l.read_mark_anim = num(263, l.read_mark_anim);   // EXE A-1 0x4d1cc4 (Interface.spm anim 13)
    l.wait_icon_x = num(264, l.wait_icon_x);         // EXE A-1 0x4d1bb8 (750)
    l.wait_icon_y = num(265, l.wait_icon_y);         // EXE A-1 0x4d1bb3 (-10)
    l.face_x = num(267, l.face_x);                   // EXE A-1 0x4cfc30 (0; cols 269-271 are mascot offsets 0x49b227 / 0x4e11ad)
    l.face_y = num(268, l.face_y);                   // EXE A-1 0x4cfc49 (-35)
    l.name_x = num(280, l.name_x);                   // EXE A-1 0x474015 / 0x4d2034 (120)
    l.name_y = num(281, l.name_y);                   // EXE A-1 0x474023 / 0x4d2040 (430)
    l.name_text_x = num(286, l.name_text_x);         // EXE A-1 0x47457d (108, centered when col 284/285 != 0)
    l.name_text_y = num(287, l.name_text_y);         // EXE A-1 0x474583 (24)
    l.notice_box_x = num(311, l.notice_box_x);       // EXE A-1 0x4e064f (200; anim 28 at col 310 EXE A-1 0x4e06e3)
    l.notice_box_y = num(312, l.notice_box_y);       // EXE A-1 0x4e065a (260)
    if (std::string s = str(313); !s.empty()) l.name_open = s;  // EXE A-1 0x4ba3e0 ("【")
    if (std::string s = str(314); !s.empty()) l.name_close = s; // EXE A-1 0x4ba3eb ("】")
    l.backlog_voice_anim = num(321, l.backlog_voice_anim); // EXE A-1 0x4dbd56 / 0x4dc948 (Interface.spm anim 41)
    l.backlog_voice_x = num(324, l.backlog_voice_x);       // EXE A-1 0x4dc408 (14; col 322=9 at 0x4dc8a5)
    l.backlog_voice_y = num(325, l.backlog_voice_y);       // EXE A-1 0x4dc445 (-1 = vertically centered)
    l.backlog_top_anim = num(328, l.backlog_top_anim);     // EXE A-1 0x4da901 (Interface.spm anim 35)
    l.backlog_middle_anim = num(329, l.backlog_middle_anim); // EXE A-1 0x4da958 (Interface.spm anim 36)
    l.backlog_bottom_anim = num(330, l.backlog_bottom_anim); // EXE A-1 0x4da9af (Interface.spm anim 37)
    l.backlog_cursor_top_anim = num(331, l.backlog_cursor_top_anim);       // EXE A-1 0x4daa0e (anim 38)
    l.backlog_cursor_middle_anim = num(332, l.backlog_cursor_middle_anim); // EXE A-1 0x4daa6d (anim 39)
    l.backlog_cursor_bottom_anim = num(333, l.backlog_cursor_bottom_anim); // EXE A-1 0x4daacc (anim 40)
    l.backlog_text_x = num(334, 135) + num(335, 10);       // EXE A-1 0x4db1cc (135) + 0x4dabc4 (10) = 145
    l.scroll_bar_width = num(337, l.scroll_bar_width);     // EXE A-1 0x4d357c / 0x4d419e (30; anims 42-45 at cols 339-342 EXE A-1 0x4ffdb0)
    l.control_bar_x = num(344, l.control_bar_x);           // EXE A-1 0x4feb4e (195; anim 46 at col 343)
    l.system_bar_x = num(347, l.system_bar_x);             // EXE A-1 0x5013be (505; anim 48 at col 346)
    l.auto_bar_anim = num(348, l.auto_bar_anim);           // EXE A-1 0x4fe734 (Interface.spm anim 49)
    l.mode_bar_x = num(349, l.mode_bar_x);                 // EXE A-1 0x4fe6be (430)
    l.skip_bar_anim = num(350, l.skip_bar_anim);           // EXE A-1 0x50083a (Interface.spm anim 50)
    l.skip_bar_x = num(351, l.skip_bar_x);                 // EXE A-1 0x5007ce (430)
    // EXE A-1 0x494422..0x49444f / 0x460824: menu backdrop RGB (cols 122-124), alpha (125), interlace alpha (126).
    l.back_red = num(122, l.back_red);
    l.back_green = num(123, l.back_green);
    l.back_blue = num(124, l.back_blue);
    l.back_alpha = num(125, l.back_alpha);
    l.interlace_alpha = num(126, l.interlace_alpha);
    // EXE A-1 0x4e4841 / 0x502102 (22 font groups, stride 4 at cols 609..696; group 2 at 617..620,
    // group 6 ruby at 633..636 EXE A-1 0x4e304f / 0x4e3611, group 7 name at 637..640 EXE A-1 0x474595,
    // group 8 choice at 641..644 EXE A-1 0x4d8eff).
    l.font_width = num(617, l.font_width);
    l.font_height = num(618, l.font_height);
    l.font_spacing = num(619, l.font_spacing);
    l.line_gap = num(620, l.line_gap);
    l.ruby_width = num(633, l.ruby_width);
    l.ruby_height = num(634, l.ruby_height);
    l.ruby_gap = num(635, l.ruby_gap);
    l.name_font_width = num(637, l.name_font_width);
    l.name_font_height = num(638, l.name_font_height);
    l.name_font_spacing = num(639, l.name_font_spacing);
    l.choice_char_width = num(641, l.choice_char_width);

    p.save_comment_bytes = num(398, 40);       // EXE A-1 0x4d3a30 / 0x4e42ff (40)
    p.voice_switch_count = num(705, 59);       // EXE A-1 0x455cea / 0x49490e (59/67/69/61/63 across A-1..A-5)
    p.default_save_font_color = num(706, 120); // EXE A-1 0x474ebb / 0x48a213 / 0x4ce604 (120)

    // EXE A-1 0x46e640 / 0x4ca5d0: cols 70..81 are the 12 camera defaults (99999 leaves counter unchanged);
    // cols 76..78 = zoom (100), eye_x (400), eye_y (150).
    auto cam = [&](int col, int& v) { if (int n = num(col, 99999); n != 99999) v = n; };
    cam(76, p.camera.zoom);
    cam(77, p.camera.eye_x);
    cam(78, p.camera.eye_y);

    if (p.width <= 0 || p.height <= 0) {
        p.notes.push_back("System.dat columns 38/39 are not a screen size");
        p.width = 800;
        p.height = 600;
    }
}

void GameProfile::read_system(const DatTable& table) {
    if (generation == Generation::MajikoiS) read_majikoi_s_system_dat(*this, table);
    else if (generation == Generation::MajikoiA) read_majikoi_a_system_dat(*this, table);
    else read_system_dat(*this, table);
}

static int s_to_a_col(int s_col) {
    // EXE A-1 (sysdat_a1_refs.txt): 17/18 -> 21/22 (PanicMode, 0x475030), 45..56 -> 70..81 (12 camera defaults,
    // 0x46e640 / 0x4ca5d0), 57..72 -> 82..97 (script slots, 0x472de8..0x4b9a28), 155..207 -> 119..171 (settings,
    // 0x4942e0), 208..241 -> 173..206 (volumes & keys, 0x4942e0), 242..386 -> 207..352 (-34 on 243..352 layout),
    // 387..739 -> 354..706 (-33 after A-only col 353 at 0x474e80).
    if (s_col >= 1 && s_col <= 20) return s_col + 4;
    if (s_col >= 22 && s_col <= 44) return s_col + 16;
    if (s_col >= 45 && s_col <= 72) return s_col + 25;
    if (s_col >= 155 && s_col <= 207) return s_col - 36;
    if (s_col >= 208 && s_col <= 241) return s_col - 35;
    if (s_col >= 242 && s_col <= 386) return s_col - 34;
    if (s_col >= 387 && s_col <= 739) return s_col - 33;
    return -1;
}

int GameProfile::s_number(int s_col, int fallback) const {
    if (generation != Generation::MajikoiA) return number(s_col, fallback);
    int c = s_to_a_col(s_col);
    return c >= 0 ? number(c, fallback) : fallback;
}

std::string GameProfile::s_text(int s_col, const std::string& fallback) const {
    if (generation != Generation::MajikoiA) return text(s_col, fallback);
    int c = s_to_a_col(s_col);
    return c >= 0 ? text(c, fallback) : fallback;
}

int GameProfile::ui_number(int m1_col, int fallback) const {
    if (generation != Generation::MajikoiS && generation != Generation::MajikoiA) return number(m1_col, fallback);
    auto col = [&](int s_col) {
        int c = generation == Generation::MajikoiA ? s_to_a_col(s_col) : s_col;
        return c >= 0 ? number(c, fallback) : fallback;
    };
    // Verified 1:1 mapping from Majikoi 1 System.dat columns to Majikoi S/A System.dat columns.
    if (m1_col >= 19 && m1_col <= 23) return col(158 + (m1_col - 19));                    // menu backdrop RGB/A/interlace
    if (m1_col == 38) return col(436);                                                    // save preview thumb w (144)
    if (m1_col == 39) return col(437);                                                    // save preview thumb h (108)
    if (m1_col == 40) return col(438);                                                    // save preview caption flag (0)
    if (m1_col == 41) return col(435);                                                    // save preview panel width (400)
    if (m1_col == 42) return col(371);                                                    // scroll bar width (30)
    if (m1_col == 43) return col(372);                                                    // scroll bar min thumb (64)
    if (m1_col == 114) return col(281);                                                   // message window normal anim (0)
    if (m1_col == 115) return col(283);                                                   // message window simple anim (2)
    if (m1_col == 116) return col(285);                                                   // message line anim (4)
    if (m1_col == 138) return col(309);                                                   // name window anim (-1)
    if (m1_col >= 140 && m1_col <= 149) return col(314 + (m1_col - 140));                 // name window pos/center/text
    if (m1_col >= 154 && m1_col <= 160) return col(332 + (m1_col - 154));                 // confirm anims 0..6 (18..24)
    if (m1_col >= 161 && m1_col <= 162) return col(340 + (m1_col - 161));                 // confirm title/quit (26..27; 25=quickjump)
    if (m1_col >= 163 && m1_col <= 167) return col(342 + (m1_col - 163));                 // confirm pos + notice anim/pos
    if (m1_col >= 180 && m1_col <= 183) return col(373 + (m1_col - 180));                 // scroll bar anims 42..45
    if (m1_col == 184 || m1_col == 185) return -1;                                        // S/A have no separate scroll arrow glow anims
    if (m1_col >= 186 && m1_col <= 194) return col(377 + (m1_col - 186));                 // control/save/system/auto/skip bars
    if (m1_col >= 195 && m1_col <= 200) return col(387 + (m1_col - 195));                 // extra/sound/slideshow bars (skip quickcfg)
    if (m1_col >= 201 && m1_col <= 202) return col(393 + (m1_col - 201));                 // tab bar save/config
    if (m1_col >= 203 && m1_col <= 227) return col(396 + (m1_col - 203));                 // save box/prot/digits/auto/NEW
    if (m1_col == 228) return col(433);                                                   // NoData preview anim (81)
    if (m1_col == 229) return col(431);                                                   // save comment max bytes (40)
    if (m1_col == 230) return col(427);                                                   // save date X (-1)
    if (m1_col == 231) return col(430);                                                   // save comment X (100)
    if (m1_col == 232) return col(432);                                                   // save timestamp X (560)
    if (m1_col >= 233 && m1_col <= 250) return col(448 + (m1_col - 233));                 // config pages 0..3, title bars, choice box 0..5
    if (m1_col >= 251 && m1_col <= 259) return col(468 + (m1_col - 251));                 // help chip 9-slice (102..110)
    if (m1_col >= 260 && m1_col <= 263) return col(477 + (m1_col - 260));                 // mouse cursor anims (111..114)
    if (m1_col >= 264 && m1_col <= 318) return col(482 + (m1_col - 264));                 // extra BG, thumbs, grids, badges, page digits
    if (m1_col >= 361 && m1_col <= 417) return col(579 + (m1_col - 361));                 // 19 RGB interface colours
    if (m1_col >= 424 && m1_col <= 475) return col(642 + (m1_col - 424));                 // font groups 0..12
    if (m1_col >= 476 && m1_col <= 479) return col(698 + (m1_col - 476));                 // save timestamp font group (18x24)
    if (m1_col >= 480 && m1_col <= 483) return col(706 + (m1_col - 480));                 // save preview / event info font group (16x21)
    if (m1_col == 497) return col(739);                                                   // default narrator char ID
    return fallback;
}

std::string GameProfile::ui_text(int m1_col, const std::string& fallback) const {
    if (generation != Generation::MajikoiS && generation != Generation::MajikoiA) return text(m1_col, fallback);
    auto col = [&](int s_col) {
        int c = generation == Generation::MajikoiA ? s_to_a_col(s_col) : s_col;
        return c >= 0 ? text(c, fallback) : fallback;
    };
    if (m1_col == 13) return col(199);                                                    // default font face
    if (m1_col >= 27 && m1_col <= 31) return col(443 + (m1_col - 27));                    // config sample message lines
    if (m1_col == 34) return col(307);                                                    // name prefix
    if (m1_col == 35) return col(308);                                                    // name suffix
    if (m1_col == 36) return col(347);                                                    // backlog name open
    if (m1_col == 37) return col(348);                                                    // backlog name close
    if (m1_col >= 103 && m1_col <= 113) return col(266 + (m1_col - 103));                 // .spm filenames
    return fallback;
}

int GameProfile::ui_button_row(int m1_row) const {
    if (is_baldr_sky()) {
        // Baldr Sky Dive1/Dive2 Button.dat layout (verified against Button.dat dump):
        //    0..2:   ScrollBar (+0)
        //    3..35:  ControlBar / SaveBar / SystemBar / AutoBar / SkipBar -> 60..92 (+57)
        //   36..43:  SaveTabBar -> 99..106 (+63)
        //   44..48:  ConfigTabBar -> 107 (sys), 109 (msg, skip 108 battle), 110 (snd), 111 (key), 112 (def)
        //   49..54:  SoundBar -> 568..573
        //   55..59:  SlideShowBar -> 574..578
        //   60..64:  ExtraBar -> 579..583
        //   65..67:  ConfirmWindow (Yes/No/Check) -> 584..586
        if (m1_row >= 0 && m1_row <= 2) return m1_row;
        if (m1_row >= 3 && m1_row <= 35) return m1_row + 57;
        if (m1_row >= 36 && m1_row <= 43) return m1_row + 63;
        if (m1_row == 44) return 107;
        if (m1_row >= 45 && m1_row <= 48) return m1_row + 64;
        if (m1_row >= 49 && m1_row <= 54) return 568 + (m1_row - 49);
        if (m1_row >= 55 && m1_row <= 59) return 574 + (m1_row - 55);
        if (m1_row >= 60 && m1_row <= 64) return 579 + (m1_row - 60);
        if (m1_row >= 65 && m1_row <= 67) return 584 + (m1_row - 65);
        return m1_row;
    }
    if (generation != Generation::MajikoiS && generation != Generation::MajikoiA) return m1_row;
    // Majikoi S Button.dat shifts (verified against Button.dat dump):
    //   0..24  (+0): ScrollBar, ControlBar, SaveBar up, Save items 0..9 (S adds 10 extra slot rows 25..34)
    //  25..35 (+10): SaveBar down/pin (35..36), SystemBar (37..39), AutoModeBar (40..42), SkipModeBar (43..45)
    //  36..67 (+20): S adds QuickConfigBar (46..55), shifting TabBars/Sound/Slide/Extra/Confirm to 56..87.
    if (m1_row >= 0 && m1_row <= 24) return m1_row;
    if (m1_row >= 25 && m1_row <= 35) return m1_row + 10;
    if (m1_row >= 36 && m1_row <= 67) return m1_row + 20;
    return m1_row;
}

GameProfile GameProfile::detect(const std::string& game_dir,
                                 const std::function<std::optional<std::vector<uint8_t>>(const std::string&)>& read,
                                 const std::vector<std::string>& archives,
                                 const std::string& system_archive) {
    GameProfile p;
    p.system_archive = system_archive;
    auto has_archive = [&](const char* name) {
        return std::any_of(archives.begin(), archives.end(), [&](const std::string& a) { return lower(a) == name; });
    };
    std::vector<std::string> exes = game_exes(game_dir);

    auto system = read("System.dat");
    if (system) {
        if (auto table = DatTable::parse(system->data(), system->size()); table && table->count() == 1) {
            // DATA (System.dat dump, 2026-12-16): Majikoi S has 740 columns and col 1 == "MAJIKOI_S" (Majikoi has 498).
            // DATA (System.dat dump, 2026-12-18): Majikoi A has 707 columns and col 5 == "MAJIKOI_A1".."MAJIKOI_A5".
            // DATA (2026-12-22): its single editions A-1 (753 columns, id in col 1) and A-2 (694); SPARK! is "MAJIKOI_BS".
            const int columns = table->columns();
            const int id_column = columns == 753 ? 1 : 5;
            const std::string id = table->is_string(id_column) ? table->get_str(0, id_column) : std::string();
            const bool majikoi_a_id = id.rfind("MAJIKOI_A", 0) == 0 || id == "MAJIKOI_BS";
            if (columns == 740 || (columns == MaterialBraveColumns && table->is_string(1) && table->get_str(0, 1) == "MATERIALBRAVE")) {
                p.generation = Generation::MajikoiS;
                if (columns == MaterialBraveColumns) {
                    table = material_brave_columns(*table);
                    p.system_voice_lines = 26;
                }
                read_majikoi_s_system_dat(p, *table);
                if (p.id == "BALDRSKYZERO_EXTREME") p.id = "ZERO_EXTREME"; // not BALDR SKY's engine (is_baldr_sky)
            } else if ((columns == 707 || columns == 753 || columns == 694) && majikoi_a_id) {
                p.generation = Generation::MajikoiA;
                ArchiveList listed;
                for (int i = 0; columns == 753 && i < kA1ArchiveCount; ++i)
                    listed.emplace_back(table->get_str(0, kA1ArchiveColumn + 2 * i), table->get_int(0, kA1ArchiveColumn + 2 * i + 1));
                if (columns != 707) table = majikoi_a_columns(*table);
                read_majikoi_a_system_dat(p, *table, read, std::move(listed));
                // A single edition's PackList.dat names Script5 .. Script: take the first one in the folder.
                for (const std::string& a : p.archive_order)
                    if (lower(a).rfind("script", 0) == 0 && has_archive(lower(a).c_str())) {
                        p.script_archive = a;
                        break;
                    }
                // The engine behind a single edition (GameProfile::engine_builtins). A-4's differs from the 2016 one in
                // two builtins only, which nothing in the data shows: the bundle's A-4 has an archive of its own instead.
                if (columns == 753) p.engine_builtins = 441;
                else if (columns == 694) p.engine_builtins = 443;
                else if (p.is_single_edition() && p.id == "MAJIKOI_A4") p.engine_builtins = 449;
                // DATA: the scripts from A-4 on jump with opcodes 67 / 68 and never use 64; A-3's the other way round.
                else if (auto boot = p.boot_script.empty() ? std::nullopt : read(p.boot_script)) {
                    if (auto script = Script::parse_majikoi_s(boot->data(), boot->size())) {
                        const auto& codes = script->codes();
                        auto uses = [&](uint32_t op) {
                            return std::any_of(codes.begin(), codes.end(), [op](const auto& c) { return c.opcode == op; });
                        };
                        if (uses(64) && !uses(67) && !uses(68)) p.engine_builtins = 445;
                    }
                }
            } else if (const int game = find_giga_game(*table); game >= 0) {
                p.generation = Generation::MajikoiA;
                p.engine_builtins = ParfaitRemakeBuiltins + GigaStep * game;
                p.system_voice_lines = 19;
                p.rules.first_autosave_slot = kParfaitRemakeFirstAutosave;
                p.rules.last_autosave_slot = kParfaitRemakeFirstAutosave + 23;
                read_majikoi_a_system_dat(p, *parfait_remake_table("system.dat", std::move(table), game), read);
            } else {
                p.generation = Generation::Majikoi;
                const bool divex = columns == 505;
                if (divex) table = baldr_divex_columns(*table);
                read_system_dat(p, *table);
                if (divex) p.engine_builtins = BaldrDiveXBuiltins;
                if (p.id == "BALDRSKYCOREDEFENDER") p.engine_builtins = CoreDefenderBuiltins;
                if (p.id == "SAKAHARI") p.engine_builtins = SakahariBuiltins;
                if (p.id == "BALDRSKY" && !p.boot_script.empty())
                    if (auto boot = read(p.boot_script))
                        if (auto script = Script::parse(boot->data(), boot->size()); script && is_baldr_dive1_script(*script))
                            p.engine_builtins = BaldrDive1Builtins;
                std::error_code ec;
                p.baldr_2009 = p.is_read_as_dive2() ||
                               (p.id == "BALDRSKYDIVE2" && !fs::exists(utf8_path(game_dir) / "BaldrUtil.dll", ec));
            }
        } else if (is_fossette_system(*system)) {
            p.generation = Generation::Majikoi;
            p.engine_builtins = FossetteBuiltins;
            read_fossette_system_dat(p, *system);
        } else if (ends_with(cell_0x80(*system, 0), ".exe")) {
            p.generation = Generation::Aozora;
            read_aozora_system_dat(p, *system);
        } else {
            p.notes.push_back("System.dat is neither a column table nor 0x80-byte cells");
        }
    } else if (has_archive("table") && read("ChapterFlowInfo.dat") && read("FlowInfo.dat")) {
        p.id = "BALDRFORCE";
        p.generation = Generation::Parfait;
        p.engine_builtins = ForceBuiltins;
        p.width = 640;
        p.height = 480;
        p.boot_script = "Title.bin";
        p.boot_function = 0;
        p.title = "BALDR FORCE EXE";
        p.save_comment_bytes = 40;
        GameProfile::Layout& l = p.layout; // 0x4d(0, 0, 38, 362, 602, 470), what nearly all scripts give
        l.window_x = 38;
        l.window_y = 362;
        l.text_x = 2;
        l.text_y = 16;
        l.text_width = 562;
        l.font_width = 18;
        l.font_height = 17;
        l.line_gap = 16;
        l.kinsoku = true;
    } else if (has_archive("table") && read("VisualInfo.dat")) {
        p.generation = Generation::Parfait;
        p.width = 800;
        p.height = 600;
        p.boot_script = "System.bin";
        p.boot_function = 0; // Parfait.exe 0x418099 (logo + OP -> System.bin #1 title)
        p.title = !exes.empty() && lower(exes.front()) == "parfait.exe"
                      ? (has_archive("reorder") ? "パルフェ ～ショコラ　second brew～ Re-order"
                                                : "パルフェ ～ショコラ　second brew～")
                      : (!exes.empty() ? exes.front().substr(0, exes.front().size() - 4) : "Parfait");
        // Verified against Parfait.exe CMessageWindow (0x41a44f, 0x419f58), CFace (0x410711), CNameWindow (0x41a514).
        GameProfile::Layout& l = p.layout;
        l.window_x = 26;
        l.window_y = 410;
        l.text_x = 128;
        l.text_y = 22;
        l.text_width = 640;
        l.row_inset = 0;
        l.face_x = 22;
        l.face_y = 25;
        l.name_x = 26;
        l.name_y = 350;
        l.name_text_x = 88;
        l.name_text_y = 25; // CNameWindow (0x41a514): y = 0x168 = 360 (= 350 + 25 - 30/2)
        // CString::Init (0x4267e0) kinds 1/2/4/8: 20x30 (0x14 x 0x1e) with 8 px row gap.
        l.font_width = 20;
        l.font_height = 30;
        l.font_spacing = 0;
        l.line_gap = 8;
        l.kinsoku = true;       // Parfait.exe 0x427910 / 0x427d60
        l.hang_indent = true;   // Parfait.exe 0x427910:916-925 (「...」 hanging indent)
        l.choice_char_width = 20;
        l.wait_anim_x = 700;    // Parfait.exe 0x420539: MsgWin.x + 0x2bc (700)
        l.wait_anim_y = 112;    // Parfait.exe 0x420523: MsgWin.y + 0x70 (112)
        l.control_bar_x = 216; // Parfait ControlBar.bmp (0x4033c0: x = 0xd8 = 216)
        l.system_bar_x = 520;  // Parfait SystemBar.bmp (0x403e30: x = 0x208 = 520, buttons +8/+88/+168)
        l.scroll_bar_width = 30; // Parfait CSaveBar / CScrollBar (0x403af0: 0x1e = 30 px)
        p.result_sys_var = 22; // CSelectMenuManager vt[2] @ 0x424468 -> [0xe7bd50] = sys_vars[22]
        p.default_save_font_color = 0xb; // Parfait.exe 0x41d730:60-113: white when message window is closed
    } else if (has_archive("table") && read("ScriptInfo.dat")) {
        p.id = "PLATINUM";
        p.generation = Generation::Parfait;
        p.engine_builtins = PlatinumBuiltins;
        p.width = 640;
        p.height = 480;
        p.boot_script = "System.bin"; // platinum_front_script
        p.boot_function = 0;
        p.title = "プラチナ";
        p.save_comment_bytes = 22;
        GameProfile::Layout& l = p.layout; // 0x40fb70
        l.window_x = 16;
        l.window_y = 336;
        l.text_x = 20;
        l.text_y = 20;
        l.text_width = 560;
        l.font_width = 20;
        l.font_height = 24;
        l.line_gap = 2;
        l.kinsoku = true;
    } else {
        p.notes.push_back("no System.dat and no Table.pac: unknown NeXAS generation");
    }

    p.rules = GameProfile::rules_for(p.is_fossette() ? Generation::Aozora : p.generation);

    if (p.is_platinum()) {
        p.rules.history_limit = 100; // 0x404570
        p.rules.stand_y_offset = 0;
    }
    if (p.is_force()) {
        p.rules.history_limit = 256;
        p.rules.stand_y_offset = 0;
        p.rules.face_fade_ms = 133; // 0x49b6c0: 64 of 256 a frame
    }
    if (p.exe.empty() && !exes.empty()) p.exe = exes.front();
    if (!p.exe.empty() && std::none_of(exes.begin(), exes.end(), [&](const std::string& e) { return lower(e) == lower(p.exe); }))
        p.notes.push_back("the .exe System.dat names (" + p.exe + ") is not in the folder");
    if (p.playable() && !p.is_platinum() && !p.boot_script.empty() && !read(p.boot_script))
        p.notes.push_back("the boot script " + p.boot_script + " is not in the archives");
    return p;
}

static bool is_overlay_archive_stem(const std::string& low) {
    return low == "update" || (low.size() > 6 && low.rfind("update", 0) == 0) ||
           low == "classic" || low == "reorder" || low == "reorder2";
}

static std::optional<std::vector<uint8_t>> read_pac_file(const PacArchive& pac, const std::string& want_lower) {
    for (int pass = 0; pass < 2; ++pass) {
        for (const auto& e : pac.entries()) {
            std::string entry = lower(e.file_name());
            bool hit = pass == 0 ? entry == want_lower
                                 : (entry.size() > want_lower.size() &&
                                    entry.compare(entry.size() - want_lower.size(), want_lower.size(), want_lower) == 0 &&
                                    (entry[entry.size() - want_lower.size() - 1] == '/' ||
                                     entry[entry.size() - want_lower.size() - 1] == '\\'));
            if (hit) return pac.read_entry(e);
        }
    }
    return std::nullopt;
}

// A translation comes with a copy of the game's program in which the names of some archives have been written over:
// Fossette_chs.exe reads FARMER.pac where Fossette.exe reads Update.pac. Each copy: the archive that names it as a part,
// and its archives, the name in the game's own program -> the file's.
struct GameCopy {
    std::string system_archive;
    std::map<std::string, std::string> archives;
};

static std::vector<GameCopy> game_copies(const std::string& game_dir) {
    static const std::set<std::string> known = {"bgm", "config", "face", "script", "se", "stand", "system", "thumbnail", "update", "visual", "voice"};
    auto is_update = [](const std::string& name) { return name == "update" || (name.size() == 7 && name.rfind("update", 0) == 0 && isdigit(name[6])); };
    std::error_code ec;
    std::map<std::string, std::string> disk;
    bool others = false;
    for (const auto& e : fs::directory_iterator(utf8_path(game_dir), ec)) {
        if (!e.is_regular_file(ec) || lower(path_utf8(e.path().extension())) != ".pac") continue;
        const std::string stem = path_utf8(e.path().stem()), low = lower(stem);
        disk[low] = stem;
        others = others || (!known.count(low) && !is_update(low));
    }
    if (!others || !disk.count("config") || !disk.count("script")) return {};

    std::vector<std::vector<uint8_t>> programs;
    for (const auto& name : game_exes(game_dir)) {
        const fs::path path = utf8_path(game_dir) / utf8_path(name);
        const auto size = fs::file_size(path, ec);
        if (ec || size > 64u << 20) continue;
        std::ifstream in(path, std::ios::binary);
        std::vector<uint8_t> bytes(static_cast<size_t>(size));
        if (in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))) programs.push_back(std::move(bytes));
    }
    std::vector<std::map<std::string, std::string>> renamed; // one for each translation
    for (const auto& own : programs)
        for (const auto& copy : programs) {
            if (&own == &copy || own.size() != copy.size()) continue;
            std::map<std::string, std::string> names;
            for (const auto& [low, stem] : disk) {
                for (auto at = copy.begin(); (at = std::search(at, copy.end(), stem.begin(), stem.end())) != copy.end(); ++at) {
                    const size_t from = static_cast<size_t>(at - copy.begin());
                    const uint8_t after = from + stem.size() < copy.size() ? copy[from + stem.size()] : 0;
                    if (after != 0 && after != '.') continue;
                    std::string was;
                    for (size_t i = from; i < own.size() && isalnum(own[i]) && was.size() < 16; ++i) was += static_cast<char>(own[i]);
                    was = lower(was);
                    if (was != low && (known.count(was) || is_update(was))) names[was] = stem;
                }
            }
            if (names.empty()) continue;
            if (names.count("update")) // the numbered ones follow: "%s%d"
                for (char n = '2'; n <= '9'; ++n)
                    if (auto it = disk.find(lower(names["update"]) + n); it != disk.end()) names.emplace(std::string("update") + n, it->second);
            renamed.push_back(std::move(names));
        }
    if (renamed.empty()) return {};

    std::set<std::string> foreign;
    for (const auto& names : renamed)
        for (const auto& [_, stem] : names) foreign.insert(lower(stem));
    GameCopy own{disk["config"], {}};
    for (const auto& [low, stem] : disk)
        if (!foreign.count(low)) own.archives[low] = stem;
    std::vector<GameCopy> copies = {own};
    for (const auto& names : renamed) {
        GameCopy copy = own;
        if (names.count("update"))
            for (auto it = copy.archives.begin(); it != copy.archives.end();) it = is_update(it->first) ? copy.archives.erase(it) : std::next(it);
        for (const auto& [was, stem] : names) copy.archives[was] = stem;
        copy.system_archive = names.count("config") ? names.at("config") : names.begin()->second;
        copies.push_back(std::move(copy));
    }
    return copies;
}

std::vector<std::pair<std::string, std::string>> GameProfile::copy_archives(const std::string& game_dir, const std::string& system_archive) {
    std::vector<std::pair<std::string, std::string>> out;
    if (system_archive.empty()) return out;
    for (const auto& copy : game_copies(game_dir))
        if (lower(copy.system_archive) == lower(system_archive))
            for (const auto& [name, stem] : copy.archives) out.emplace_back(name, path_utf8(utf8_path(game_dir) / utf8_path(stem + ".pac")));
    return out;
}

std::vector<GamePart> GameProfile::list_parts(const std::string& game_dir) {
    std::error_code ec;
    if (!fs::is_directory(utf8_path(game_dir), ec)) return {};

    if (const auto copies = game_copies(game_dir); !copies.empty()) {
        std::vector<GamePart> out;
        for (const auto& copy : copies) {
            std::vector<std::pair<std::string, std::unique_ptr<PacArchive>>> pacs;
            std::vector<std::string> names;
            for (const auto& [name, stem] : copy.archives)
                if (auto pac = PacArchive::open(path_utf8(utf8_path(game_dir) / utf8_path(stem + ".pac")))) {
                    names.push_back(name);
                    pacs.emplace_back(name, std::move(pac));
                }
            std::stable_sort(pacs.begin(), pacs.end(), [](const auto& a, const auto& b) { // the last update first
                const bool ua = a.first.rfind("update", 0) == 0, ub = b.first.rfind("update", 0) == 0;
                return ua != ub ? ua : ua && a.first > b.first;
            });
            auto read = [&](const std::string& name) -> std::optional<std::vector<uint8_t>> {
                for (const auto& [_, pac] : pacs)
                    if (auto data = read_pac_file(*pac, lower(name))) return data;
                return std::nullopt;
            };
            const GameProfile p = detect(game_dir, read, names);
            out.push_back({p.id, p.title.empty() ? copy.system_archive : p.title, p.exe, copy.system_archive, p.generation, p.playable()});
        }
        return out;
    }

    struct PacItem {
        std::string stem;
        std::string low;
        std::unique_ptr<PacArchive> pac;
    };
    std::vector<fs::path> pac_paths;
    for (const auto& e : fs::directory_iterator(utf8_path(game_dir), ec)) {
        if (e.is_regular_file(ec) && lower(path_utf8(e.path().extension())) == ".pac")
            pac_paths.push_back(e.path());
    }
    std::sort(pac_paths.begin(), pac_paths.end(), [](const fs::path& a, const fs::path& b) {
        return path_utf8(a.stem()) < path_utf8(b.stem());
    });

    std::vector<PacItem> all_pacs;
    std::vector<size_t> sys_indices;
    bool has_table_pac = false;
    for (const auto& p : pac_paths) {
        auto pac = PacArchive::open(path_utf8(p));
        if (!pac) continue;
        std::string stem = path_utf8(p.stem());
        std::string low = lower(stem);
        if (low == "table") has_table_pac = true;
        bool has_sys = !is_overlay_archive_stem(low) && read_pac_file(*pac, "system.dat").has_value();
        size_t idx = all_pacs.size();
        all_pacs.push_back({stem, low, std::move(pac)});
        if (has_sys) sys_indices.push_back(idx);
    }

    // Multi-game folder: 2 or more non-overlay .pac archives each holding their own System.dat.
    if (sys_indices.size() > 1) {
        std::vector<GamePart> out;
        for (size_t idx : sys_indices) {
            const PacItem& base = all_pacs[idx];
            // Check PackList.dat in base.pac so any part-specific Update*.pac overrides System.dat cleanly.
            std::vector<const PacArchive*> part_arcs;
            if (auto pack_raw = read_pac_file(*base.pac, "packlist.dat")) {
                if (auto pack_tbl = DatTable::parse(pack_raw->data(), pack_raw->size());
                    pack_tbl && pack_tbl->columns() >= 1 && pack_tbl->is_string(0)) {
                    for (int r = 0; r < pack_tbl->count(); ++r) {
                        std::string low = lower(pack_tbl->get_str(r, 0));
                        if (low == "update" || (low.size() > 6 && low.rfind("update", 0) == 0)) {
                            for (const auto& cand : all_pacs)
                                if (cand.low == low) part_arcs.push_back(cand.pac.get());
                        }
                    }
                }
            }
            part_arcs.push_back(base.pac.get());
            auto read_fn = [&](const std::string& name) -> std::optional<std::vector<uint8_t>> {
                std::string want = lower(name);
                for (const PacArchive* a : part_arcs)
                    if (auto d = read_pac_file(*a, want)) return d;
                return std::nullopt;
            };
            GameProfile prof = detect(game_dir, read_fn, {base.stem}, base.stem);
            out.push_back({prof.id, prof.title.empty() ? base.stem : prof.title, prof.exe, base.stem,
                           prof.generation, prof.playable()});
        }
        return out;
    }

    // Single-game folder: check that it actually holds a NeXAS game.
    bool has_loose_sys = fs::is_regular_file(utf8_path(game_dir) / "Config" / "System.dat", ec);
    if (sys_indices.empty() && !has_table_pac && !has_loose_sys) return {};

    std::vector<std::string> arc_names;
    for (const auto& it : all_pacs) arc_names.push_back(it.low);
    static const char* const kOverlays[] = {"update8", "update7", "update6", "update5", "update4", "update3",
                                            "update2", "update", "classic", "reorder", "reorder2"};
    auto read_all = [&](const std::string& name) -> std::optional<std::vector<uint8_t>> {
        std::string want = lower(name);
        if (!has_table_pac) {
            for (const char* ov : kOverlays)
                for (const auto& it : all_pacs)
                    if (it.low == ov)
                        if (auto d = read_pac_file(*it.pac, want)) return d;
        } else {
            for (const char* ov : {"update", "classic", "reorder", "reorder2"})
                for (const auto& it : all_pacs)
                    if (it.low == ov)
                        if (auto d = read_pac_file(*it.pac, want)) return d;
        }
        for (const auto& it : all_pacs)
            if (auto d = read_pac_file(*it.pac, want)) return d;
        return std::nullopt;
    };
    GameProfile prof = detect(game_dir, read_all, arc_names);
    if (prof.generation == Generation::Unknown) return {};
    std::string fallback_title = path_utf8(utf8_path(game_dir).filename());
    return {{prof.id, prof.title.empty() ? fallback_title : prof.title, prof.exe, "", prof.generation, prof.playable()}};
}

std::string GameProfile::resolve_part_archive(const std::string& game_dir, const std::string& part) {
    auto parts = list_parts(game_dir);
    if (parts.size() <= 1) {
        if (part.empty()) return "";
        if (!parts.empty()) {
            std::string want = lower(part);
            if (lower(parts[0].id) == want || lower(parts[0].exe) == want) return "";
        }
        return "__invalid_part__";
    }
    if (part.empty()) return parts[0].system_archive;
    std::string want = lower(part);
    if (ends_with(want, ".pac") || ends_with(want, ".exe")) want.resize(want.size() - 4);
    for (const auto& gp : parts) {
        std::string exe_stem = gp.exe;
        if (ends_with(exe_stem, ".exe")) exe_stem.resize(exe_stem.size() - 4);
        if (lower(gp.system_archive) == want || lower(gp.id) == want || lower(exe_stem) == want)
            return gp.system_archive;
    }
    return "__invalid_part__";
}

Json GameProfile::to_json() const {
    Json j = Json::object();
    j["Generation"] = generation_name(generation);
    j["Playable"] = playable();
    j["Exe"] = exe;
    j["Id"] = id;
    j["Title"] = title;
    j["Version"] = version;
    if (!system_archive.empty()) j["SystemArchive"] = system_archive;
    j["Font"] = font;
    j["Width"] = width;
    j["Height"] = height;
    j["BootScript"] = boot_script;
    j["BootFunction"] = boot_function;
    Json tables_json = Json::array(), sprites_json = Json::array(), notes_json = Json::array();
    for (const auto& t : tables) tables_json.push_back(t);
    for (const auto& s : sprites) sprites_json.push_back(s);
    for (const auto& n : notes) notes_json.push_back(n);
    j["Tables"] = tables_json;
    j["Sprites"] = sprites_json;
    Json lj = Json::object();
    lj["WindowX"] = layout.window_x;
    lj["WindowY"] = layout.window_y;
    lj["TextX"] = layout.text_x;
    lj["TextY"] = layout.text_y;
    lj["TextWidth"] = layout.text_width;
    lj["RowInset"] = layout.row_inset;
    lj["FontWidth"] = layout.font_width;
    lj["FontHeight"] = layout.font_height;
    lj["FontSpacing"] = layout.font_spacing;
    lj["LineGap"] = layout.line_gap;
    lj["ChoiceCharWidth"] = layout.choice_char_width;
    lj["NameOpen"] = layout.name_open;
    lj["NameClose"] = layout.name_close;
    lj["ScrollBarWidth"] = layout.scroll_bar_width;
    lj["BacklogTextX"] = layout.backlog_text_x;
    lj["BacklogVoiceX"] = layout.backlog_voice_x;
    lj["BacklogVoiceY"] = layout.backlog_voice_y;
    lj["WaitAnimX"] = layout.wait_anim_x;
    lj["WaitAnimY"] = layout.wait_anim_y;
    lj["WaitIconX"] = layout.wait_icon_x;
    lj["WaitIconY"] = layout.wait_icon_y;
    lj["WaitAnim"] = layout.wait_anim;
    lj["WaitAnimRead"] = layout.wait_anim_read;
    lj["EnterMarkAnim"] = layout.enter_mark_anim;
    lj["ReadMarkAnim"] = layout.read_mark_anim;
    lj["FaceX"] = layout.face_x;
    lj["FaceY"] = layout.face_y;
    lj["ControlBarX"] = layout.control_bar_x;
    lj["SystemBarX"] = layout.system_bar_x;
    lj["ModeBarX"] = layout.mode_bar_x;
    lj["AutoBarAnim"] = layout.auto_bar_anim;
    lj["SkipBarAnim"] = layout.skip_bar_anim;
    lj["SkipBarX"] = layout.skip_bar_x;
    lj["BackColor"] = layout.back_red * 0x10000 + layout.back_green * 0x100 + layout.back_blue;
    lj["BackAlpha"] = layout.back_alpha;
    lj["InterlaceAlpha"] = layout.interlace_alpha;
    j["Layout"] = lj;
    Json cj = Json::object();
    cj["Zoom"] = camera.zoom;
    cj["EyeX"] = camera.eye_x;
    cj["EyeY"] = camera.eye_y;
    j["Camera"] = cj;
    j["Notes"] = notes_json;
    return j;
}

} // namespace nexas
