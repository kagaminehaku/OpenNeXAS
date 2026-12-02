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
    default: return "unknown";
    }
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

// Aozora's System.dat: NUL-padded Shift-JIS strings in 0x80-byte cells.
static std::string cell_0x80(const std::vector<uint8_t>& data, size_t index) {
    size_t at = index * 0x80;
    if (at + 0x80 > data.size()) return {};
    const char* p = reinterpret_cast<const char*>(data.data() + at);
    return sjis_to_utf8(std::string_view(p, strnlen(p, 0x80)));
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

void GameProfile::read_system(const DatTable& table) { read_system_dat(*this, table); }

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
            p.generation = Generation::Majikoi;
            read_system_dat(p, *table);
        } else if (ends_with(cell_0x80(*system, 0), ".exe")) {
            p.generation = Generation::Aozora;
            p.exe = cell_0x80(*system, 0);
            p.id = cell_0x80(*system, 1);
            p.title = cell_0x80(*system, 2);
            p.notes.push_back("Aozora generation: System.dat fields past the title, the tables, .ani sprites and builtins are not read yet");
        } else {
            p.notes.push_back("System.dat is neither a column table nor 0x80-byte cells");
        }
    } else if (has_archive("table") && read("VisualInfo.dat")) {
        p.generation = Generation::Parfait;
        p.notes.push_back("Parfait generation: *Info.dat records, the boot script and builtins are not read yet");
    } else {
        p.notes.push_back("no System.dat and no Table.pac: unknown NeXAS generation");
    }

    if (p.exe.empty() && !exes.empty()) p.exe = exes.front();
    if (!p.exe.empty() && std::none_of(exes.begin(), exes.end(), [&](const std::string& e) { return lower(e) == lower(p.exe); }))
        p.notes.push_back("the .exe System.dat names (" + p.exe + ") is not in the folder");
    if (p.generation == Generation::Majikoi && !p.boot_script.empty() && !read(p.boot_script))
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
