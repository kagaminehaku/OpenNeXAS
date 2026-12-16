#include "profile.h"
#include "formats.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <filesystem>

namespace nexas {

namespace fs = std::filesystem;

const char* generation_name(Generation g) {
    switch (g) {
    case Generation::Parfait: return "Parfait";
    case Generation::Aozora: return "Aozora";
    case Generation::Majikoi: return "Majikoi";
    case Generation::MajikoiS: return "MajikoiS";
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
    static const char* const helpers[] = {"uninstall.exe", "filechk.exe", "startuptool.exe", "alphacheck.exe"};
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
    return sjis_to_utf8(std::string_view(p, strnlen(p, avail)));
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
    auto str = [&](int col) { return col < t.columns() && t.is_string(col) ? t.get_str(0, col) : std::string(); };
    auto num = [&](int col, int fallback) { return col < t.columns() && !t.is_string(col) ? t.get_int(0, col) : fallback; };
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
    if (ends_with(str(65), ".bin")) {
        p.boot_script = str(65);
        p.boot_function = num(66, 0);
    } else {
        p.notes.push_back("System.dat column 65 is not a script: \"" + str(65) + "\"");
    }
    for (int c = 81; c < t.columns() && t.is_string(c); ++c) {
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

static void read_majikoi_s_system_dat(GameProfile& p, const DatTable& t) {
    auto str = [&](int col) { return col < t.columns() && t.is_string(col) ? t.get_str(0, col) : std::string(); };
    auto num = [&](int col, int fallback) { return col < t.columns() && !t.is_string(col) ? t.get_int(0, col) : fallback; };

    // DATA (System.dat 740-column dump, 2026-12-16): identity & version strings
    p.exe = str(0);
    p.id = str(1);
    p.title = str(2);
    p.version = str(3);
    // DATA: col 22/23 = 800/600 (preceding window-size list 24-37); exe use UNVERIFIED until Phase B
    p.width = num(22, 800);
    p.height = num(23, 600);
    // DATA: col 199 = "ＭＳ ゴシック"
    p.font = str(199);
    // UNVERIFIED: cols 54/55 precede boot script col 57 (analogous to Majikoi cols 63/64); values are 0/0
    p.weekday_base = num(54, 0);
    p.leap_year = num(55, 0) != 0;

    // DATA: cols 57-68 are six (script, function) pairs for System.bin (0, 1, 2, 3, 4, 11).
    // Col 57/58 = boot (System.bin #0); col 67/68 = return-to-title (System.bin #11, UNVERIFIED exe use).
    if (ends_with(str(57), ".bin")) {
        p.boot_script = str(57);
        p.boot_function = num(58, 0);
    } else {
        p.notes.push_back("System.dat column 57 is not a script: \"" + str(57) + "\"");
    }
    if (ends_with(str(67), ".bin")) {
        p.title_script = str(67);
        p.title_function = num(68, 11);
    }

    // DATA: cols 73-88 patch archives (Update8..Update, pairs with type 0) and cols 89-112 base archives
    // (Config, System, Script, Voice, Stand, Face, Thumbnail, Bgm, Visual, Se, Movie, Effect).
    p.patch_archives.clear();
    p.archive_order.clear();
    for (int c = 73; c <= 112; c += 2) {
        std::string a = str(c);
        if (!a.empty()) {
            if (c <= 88) p.patch_archives.push_back(a);
            p.archive_order.push_back(a);
        }
    }

    // DATA: cols 242-265 (.dat tables, 24 entries) and cols 266-276 (.spm sprites, 11 entries).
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

    // Layout positions below are UNVERIFIED until Phase B (column contents are DATA, exe usage is not yet read);
    // Interface.spm animation IDs are DATA (verified 1-to-1 against Interface.spm animation names).
    GameProfile::Layout& l = p.layout;
    l.window_x = num(286, l.window_x);      // UNVERIFIED (data: 0)
    l.window_y = num(287, l.window_y);      // UNVERIFIED (data: 425)
    l.text_x = num(288, l.text_x);          // UNVERIFIED (data: 170)
    l.text_y = num(289, l.text_y);          // UNVERIFIED (data: 40)
    l.text_width = num(290, l.text_width);  // UNVERIFIED (data: 600)
    l.row_inset = num(291, l.row_inset);    // UNVERIFIED (data: 0)
    l.wait_anim = num(292, l.wait_anim);            // DATA: Interface.spm anim 10
    l.wait_anim_read = num(293, l.wait_anim_read);  // DATA: Interface.spm anim 11
    l.enter_mark_anim = num(294, l.enter_mark_anim); // DATA: Interface.spm anim 12
    l.wait_anim_x = num(295, l.wait_anim_x);        // UNVERIFIED (data: 760)
    l.wait_anim_y = num(296, l.wait_anim_y);        // UNVERIFIED (data: 140)
    l.read_mark_anim = num(297, l.read_mark_anim);  // DATA: Interface.spm anim 13
    l.wait_icon_x = num(298, l.wait_icon_x);        // UNVERIFIED (data: 750)
    l.wait_icon_y = num(299, l.wait_icon_y);        // UNVERIFIED (data: -10)
    l.face_x = num(302, l.face_x);                  // UNVERIFIED (data: -30)
    l.face_y = num(303, l.face_y);                  // UNVERIFIED (data: 50)
    l.notice_box_x = num(345, l.notice_box_x);      // UNVERIFIED (data: 200; anim 28 at col 344)
    l.notice_box_y = num(346, l.notice_box_y);      // UNVERIFIED (data: 260)
    if (std::string s = str(347); !s.empty()) l.name_open = s;  // DATA: "【"
    if (std::string s = str(348); !s.empty()) l.name_close = s; // DATA: "】"
    l.backlog_voice_anim = num(355, l.backlog_voice_anim); // DATA: Interface.spm anim 41
    l.backlog_voice_x = num(356, l.backlog_voice_x);       // UNVERIFIED (data: 9)
    l.backlog_voice_y = num(357, l.backlog_voice_y);       // UNVERIFIED (data: 0)
    l.backlog_top_anim = num(362, l.backlog_top_anim);     // DATA: Interface.spm anim 35
    l.backlog_middle_anim = num(363, l.backlog_middle_anim); // DATA: Interface.spm anim 36
    l.backlog_bottom_anim = num(364, l.backlog_bottom_anim); // DATA: Interface.spm anim 37
    l.backlog_cursor_top_anim = num(365, l.backlog_cursor_top_anim);       // DATA: Interface.spm anim 38
    l.backlog_cursor_middle_anim = num(366, l.backlog_cursor_middle_anim); // DATA: Interface.spm anim 39
    l.backlog_cursor_bottom_anim = num(367, l.backlog_cursor_bottom_anim); // DATA: Interface.spm anim 40
    l.backlog_text_x = num(368, l.backlog_text_x);         // UNVERIFIED (data: 135)
    l.scroll_bar_width = num(371, l.scroll_bar_width);     // UNVERIFIED (data: 30; scrollbar anims 42-45 at 373-376)
    l.control_bar_x = num(378, l.control_bar_x);           // UNVERIFIED (data: 195; anim 46 at col 377)
    l.system_bar_x = num(381, l.system_bar_x);             // UNVERIFIED (data: 505; anim 48 at col 380)
    l.auto_bar_anim = num(382, l.auto_bar_anim);           // DATA: Interface.spm anim 49
    l.mode_bar_x = num(383, l.mode_bar_x);                 // UNVERIFIED (data: 430)
    l.skip_bar_anim = num(384, l.skip_bar_anim);           // DATA: Interface.spm anim 50
    l.skip_bar_x = num(385, l.skip_bar_x);                 // UNVERIFIED (data: 430)
    // UNVERIFIED: cols 158-162 match backdrop defaults (0,0,0,16,16); cint says S reads backdrop from config sliders.
    l.back_red = num(158, l.back_red);
    l.back_green = num(159, l.back_green);
    l.back_blue = num(160, l.back_blue);
    l.back_alpha = num(161, l.back_alpha);
    l.interlace_alpha = num(162, l.interlace_alpha);
    // DATA: font size groups cols 642-677 (stride 4: w, h, spacing, gap); group 2 (650-653) = 22x30 gap 4;
    // group 6 (666-669) = 10x10 ruby; group 7 (670-673) = 22x30 name; group 8 (674-677) = 22x30 choices.
    // Exe group-index mapping is UNVERIFIED until Phase B.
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

    // UNVERIFIED: cols 51-53 = (100, 400, 150) match Majikoi camera cols 54-56 shifted -3.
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

void GameProfile::read_system(const DatTable& table) {
    if (generation == Generation::MajikoiS) read_majikoi_s_system_dat(*this, table);
    else read_system_dat(*this, table);
}

GameProfile GameProfile::detect(const std::string& game_dir,
                                 const std::function<std::optional<std::vector<uint8_t>>(const std::string&)>& read,
                                 const std::vector<std::string>& archives) {
    GameProfile p;
    auto has_archive = [&](const char* name) {
        return std::any_of(archives.begin(), archives.end(), [&](const std::string& a) { return lower(a) == name; });
    };
    std::vector<std::string> exes = game_exes(game_dir);

    auto system = read("System.dat");
    if (system) {
        if (auto table = DatTable::parse(system->data(), system->size()); table && table->count() == 1) {
            // DATA (System.dat dump, 2026-12-16): Majikoi S has 740 columns and col 1 == "MAJIKOI_S" (Majikoi has 498).
            if (table->columns() == 740 && table->is_string(1) && table->get_str(0, 1) == "MAJIKOI_S") {
                p.generation = Generation::MajikoiS;
                read_majikoi_s_system_dat(p, *table);
            } else {
                p.generation = Generation::Majikoi;
                read_system_dat(p, *table);
            }
        } else if (ends_with(cell_0x80(*system, 0), ".exe")) {
            p.generation = Generation::Aozora;
            read_aozora_system_dat(p, *system);
        } else {
            p.notes.push_back("System.dat is neither a column table nor 0x80-byte cells");
        }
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
    } else {
        p.notes.push_back("no System.dat and no Table.pac: unknown NeXAS generation");
    }

    p.rules = GameProfile::rules_for(p.generation);

    if (p.exe.empty() && !exes.empty()) p.exe = exes.front();
    if (!p.exe.empty() && std::none_of(exes.begin(), exes.end(), [&](const std::string& e) { return lower(e) == lower(p.exe); }))
        p.notes.push_back("the .exe System.dat names (" + p.exe + ") is not in the folder");
    if (p.playable() && !p.boot_script.empty() && !read(p.boot_script))
        p.notes.push_back("the boot script " + p.boot_script + " is not in the archives");
    return p;
}

Json GameProfile::to_json() const {
    Json j = Json::object();
    j["Generation"] = generation_name(generation);
    j["Playable"] = playable();
    j["Exe"] = exe;
    j["Id"] = id;
    j["Title"] = title;
    j["Version"] = version;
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
