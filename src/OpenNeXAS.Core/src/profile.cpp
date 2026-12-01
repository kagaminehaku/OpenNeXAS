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
    GameProfile::Layout& l = p.layout;
    l.window_x = num(117, l.window_x);
    l.window_y = num(118, l.window_y);
    l.text_x = num(119, l.text_x);
    l.text_y = num(120, l.text_y);
    l.text_width = num(121, l.text_width);
    l.wait_anim_x = num(126, l.wait_anim_x);
    l.wait_anim_y = num(127, l.wait_anim_y);
    l.wait_icon_x = num(129, l.wait_icon_x);
    l.wait_icon_y = num(130, l.wait_icon_y);
    l.face_x = num(133, l.face_x);
    l.face_y = num(134, l.face_y);
    l.control_bar_x = num(187, l.control_bar_x);
    l.system_bar_x = num(190, l.system_bar_x);
    l.mode_bar_x = num(192, l.mode_bar_x);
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
    lj["WaitAnimX"] = layout.wait_anim_x;
    lj["WaitAnimY"] = layout.wait_anim_y;
    lj["WaitIconX"] = layout.wait_icon_x;
    lj["WaitIconY"] = layout.wait_icon_y;
    lj["FaceX"] = layout.face_x;
    lj["FaceY"] = layout.face_y;
    lj["ControlBarX"] = layout.control_bar_x;
    lj["SystemBarX"] = layout.system_bar_x;
    lj["ModeBarX"] = layout.mode_bar_x;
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
