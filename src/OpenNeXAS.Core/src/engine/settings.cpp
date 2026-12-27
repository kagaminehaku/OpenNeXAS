#include "settings.h"
#include "json.h"
#include "parfait_remake.h"
#include "profile.h"
#include "sakahari.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace nexas {

// The exe's constant defaults (0x407fd0-0x408228), as the index of the chosen row in each radio
// group (the rows sharing one variable, in row order; tools/re/btnheads.py) or a checkbox's 0 / 1.
// Columns 14-26 of System.dat override these via set_profile_defaults().
static const std::map<int, int>& default_options() {
    static const std::map<int, int> d = {
        {Settings::ScreenModeRow, 2},     // 0x632958 = 2: window
        {82, 1},                          // 0x6328f8 = column 18 (0): 曲名 not shown
        {Settings::SkipModeRow, 1},       // 0x6328dc = column 24 (1): read text only
        {137, 2},                         // 0x632990 = 2: gradient
        {144, 1},                         // 0x632998 = 1: weak outline
        {147, 1},                         // 0x63299c = 1: weak shadow
        {Settings::SimpleCgWindowRow, 1}, // 0x63294c = 1
        {160, 1},                         // 0x632914 = 1
        {129, 1},                         // 0x632954 = 1: the config's sample message on
        // Rows 176-199, one variable each, values 1 / 2 / 4 / 8: 0x6329a0 = 1, 0x6329a4 = 4,
        // 0x6329a8 = 1, 0x6329ac = 4, 0x6329b0 = 4, 0x6329b4 = 2.
        {Settings::RightClickRow, 0}, {Settings::WheelRow, 2}, {Settings::BButtonRow, 0},
        {Settings::CButtonRow, 2}, {Settings::CtrlRow, 2}, {Settings::ShiftRow, 1},
    };
    return d;
}

void Settings::set_profile_defaults(const GameProfile& p) {
    profile_options_.clear();
    profile_sliders_.clear();
    default_volumes_.fill(p.rules.default_volume);
    default_window_opacity_ = 1;
    if (p.is_sakahari()) profile_options_[SakahariSystemVoiceRow] = SakahariSystemVoices - 1; // [0x62b0c8] = -1: nobody
    if (p.generation == Generation::MajikoiS) profile_options_[SakahariSystemVoiceRow] = -1; // System.dat column 220: nobody
    if (p.is_majikoi_s_family()) {
        // S EXE 0x57ccc0 / A-1 EXE 0x4942e0: settings defaults live in System.dat (backdrop RGB/A/interlace in layout.back_*).
        // S EXE 0x57cddb (col 155, [0x82a118]) / A-1 EXE 0x494400 (col 119, [0x67c558]): 4 = the system's cursor.
        profile_options_[CursorRow] = std::clamp(p.s_number(155, 4), 0, 4);
        // S EXE 0x57cd25 (col 139 = 1, [0x82a0d8], rows 93/94) / A-1 EXE 0x494345 (col 100 = 1, [0x67c518], rows 101/102).
        profile_options_[QuickSaveBarRow] = (p.generation == Generation::MajikoiA ? p.number(100, 1) : p.number(139, 1)) != 0 ? 0 : 1;
        profile_options_[HelpRow] = 0; // help ON (S col 141 / A col 103 = 1, EXE A-1 0x49434b)
        profile_options_[80] = 0; // info ON (S col 142 / A col 104 = 1, EXE A-1 0x494356)
        // S EXE 0x57cd75 (col 146, [0x82a0f4]) / A-1 EXE 0x494378 (col 107, [0x67c534]): 0 = BGM title OFF (radio index 1).
        profile_options_[82] = p.number(p.generation == Generation::MajikoiA ? 107 : 146, 0) != 0 ? 0 : 1;
        profile_options_[SkipModeRow] = 1; // read text only (S col 185 / A col 149 = 1, EXE A-1 0x49454a)
        // S EXE 0x57cdf1 (col 157 = 1, [0x82a120], Config row 126) / A-1 EXE 0x494433 (col 121 = 1, [0x67c560], Config row 135):
        // cursor idle auto-hide checkbox (canonical key 1126) starts ON (1).
        profile_options_[1126] = (p.generation == Generation::MajikoiA ? p.number(121, 1) : p.number(157, 1)) != 0 ? 1 : 0;
        // S EXE 0x57d061 / 0x57d06b (cols 216 / 217, [0x82a228] / [0x82a22c]), A-1 cols 181 / 182 ([0x67c668] / [0x67c66c]):
        // BGM and SE get lower under a voice, both ON.
        profile_options_[158] = p.s_number(216, 1) != 0 ? 1 : 0;
        profile_options_[159] = p.s_number(217, 1) != 0 ? 1 : 0;
        if (p.generation == Generation::MajikoiA) {
            // EXE A-1 0x4cc140:10029-10031: [0x67bf68] == 0 highlights window-size row 93 (800x600, index 2 in 91..98).
            profile_options_[3091] = 2;
            // EXE A-1 0x4943a5: col 111 ([0x67c53c] = 1, Config row 119: background run when unfocused in window mode).
            profile_options_[3119] = p.number(111, 1) != 0 ? 1 : 0;
            // EXE A-1 0x4945df: col 172 ([0x67c6c4] = (col 172 > 0), Config row 222: show face even when stand is on screen).
            profile_options_[3222] = p.number(172, 1) > 0 ? 1 : 0;
        }
        if (p.is_parfait_remake()) set_parfait_remake_defaults(p);
        profile_sliders_[86] = std::clamp(p.layout.back_red, 0, 16) / 16.0;
        profile_sliders_[87] = std::clamp(p.layout.back_green, 0, 16) / 16.0;
        profile_sliders_[88] = std::clamp(p.layout.back_blue, 0, 16) / 16.0;
        profile_sliders_[90] = std::clamp(p.layout.back_alpha, 0, 32) / 32.0;
        profile_sliders_[91] = std::clamp(p.layout.interlace_alpha, 0, 32) / 32.0;
        // S EXE 0x57ce35-0x57ce57 (cols 163..166, [0x82a138-0x82a144]) / A-1 cols 127..130 ([0x67c578-0x67c584]):
        // screen, stand, window (24) and menu effect speeds.
        for (int i = 0; i < 4; ++i)
            profile_sliders_[92 + i] = std::clamp(p.s_number(163 + i, i == 2 ? 24 : 16), 0, 32) / 32.0;
        // S EXE 0x57d011-0x57d049 ([0x82a20c-0x82a220]) / A-1 cols 174..177, 179 ([0x67c64c-0x67c660]):
        // master, BGM (24), SE, voice; 213 is the loop voice; system.
        static constexpr int kVolumeColumns[5] = {209, 210, 211, 212, 214};
        for (int i = 0; i < 5; ++i)
            default_volumes_[i] = std::clamp(p.s_number(kVolumeColumns[i], i == 1 ? 24 : 32), 0, 32) / 32.0f;
        // S EXE 0x57d2c7..0x57d2eb / A-1 EXE 0x49490e: all character voice switches ([0x83a630] / [0x676960], 1309+sw) start ON (1).
        for (int i = 0; i < p.voice_switch_count; ++i)
            profile_options_[1309 + i] = 1;
        if (!window_opacity_chosen_) use_default_window_opacity();
        return;
    }
    // 0x40802c-0x408228: System.dat columns 14-26 copied into settings variables.
    profile_options_[CursorRow] = std::clamp(p.number(14, 0), 0, 2); // 0x632978
    profile_options_[QuickSaveBarRow] = p.number(15, 1) != 0 ? 0 : 1; // 0x6328d8 (74=1 ON, 75=0 OFF)
    profile_options_[HelpRow] = p.number(16, 1) != 0 ? 0 : 1;        // 0x6328e8
    profile_options_[80] = p.number(17, 1) != 0 ? 0 : 1;             // 0x6328ec (info)
    profile_options_[82] = p.number(18, 0) != 0 ? 0 : 1;             // 0x6328f8 (BGM title)
    profile_options_[SkipModeRow] = p.number(24, 1) != 0 ? 1 : 0;    // 0x6328dc (121=0 all, 122=1 read)
    profile_options_[158] = p.number(25, 0) != 0 ? 1 : 0;            // 0x6328e0
    profile_options_[159] = p.number(26, 0) != 0 ? 1 : 0;            // 0x6328e4
    // Columns 19-23: backdrop RGB (0..16, sliders 86-88) and alphas (0..32, sliders 90-91).
    profile_sliders_[86] = std::clamp(p.number(19, 0), 0, 16) / 16.0;
    profile_sliders_[87] = std::clamp(p.number(20, 0), 0, 16) / 16.0;
    profile_sliders_[88] = std::clamp(p.number(21, 0), 0, 16) / 16.0;
    profile_sliders_[90] = std::clamp(p.number(22, 16), 0, 32) / 32.0;
    profile_sliders_[91] = std::clamp(p.number(23, 16), 0, 32) / 32.0;
    if (p.is_baldr_sky()) {
        // Dive1 of 2009-03-12, 0x58c330: what it sets otherwise than Majikoi.
        profile_options_[137] = 3;           // 0x58c806 ([0x8716b4]): bright gradient
        profile_options_[RightClickRow] = 4; // 0x58c713 / 0x58c718 ([0x8716c4] / [0x8716cc] = 16): system menu
        profile_options_[BButtonRow] = 4;
        profile_options_[1126] = 1;          // 0x58c76e ([0x871828]): the cursor hides when idle
        default_volumes_.fill(1.0f);         // 0x58c445-0x58c45e ([0x871684-0x871698] = 32)
        // Sound sliders keyed by Steam rows 742-747 (Dive1 heads 721-723, 725, 726,
        // max 32): their variables final-store 32 in 0x58d7e0 ([0x833e64] 0x58dbd2,
        // [0x833e68] 0x58dbd7, [0x833e6c] 0x58dbdc, [0x833ce8] 0x58d90e, [0x833e70]
        // 0x58dbe1), like the canonical volume sliders above. Rows 748/751 are
        // Steam-only additions with no Dive1 counterpart and keep the 0.5 fallback.
        profile_sliders_[742] = 1.0;
        profile_sliders_[743] = 1.0;
        profile_sliders_[744] = 1.0;
        profile_sliders_[746] = 1.0;
        profile_sliders_[747] = 1.0;
        // Dive1 0x58d7e0: [0x833d00] (row 150 slider, max 32 at 0x5a0932) = 32 at 0x58d913,
        // then 16 at 0x58dbbe; the window draw multiplies its fade by it / 32 at 0x603121.
        default_window_opacity_ = 0.5;
    }
    if (!window_opacity_chosen_) use_default_window_opacity();
}

// 0x5b2150-0x5b3110: the settings Parfait Remake has besides Majikoi A's, from System.dat. The first button of a pair is 0.
void Settings::set_parfait_remake_defaults(const GameProfile& p) {
    auto column = [&](int c) { return p.number(kParfaitRemakeSystemColumns + c, 0); };
    static constexpr int kPairs[][2] = {{1095, 100}, {1097, 101}, {1103, 102}, {1105, 103}, {1109, 105}, {1207, 110}, {UnderlineRow, 111},
                                        {5167, 115}, {1091, 116}, {1161, 127}, {1163, 128}, {1165, 129}, {5189, 130}, {1186, 131},
                                        {PunctuationWaitRow, 162}, {160, 187}};
    for (const auto& [row, c] : kPairs) profile_options_[row] = column(c) != 0 ? 0 : 1;
    static constexpr int kValues[][2] = {{137, 157}, {141, 158}, {144, 159}, {147, 160}, {5255, 163}, {5256, 164}, {ReadTextAtOnceRow, 165},
                                         {5258, 166}, {5264, 167}, {712, 170}, {5268, 171}, {5269, 172}, {715, 174}, {5272, 175},
                                         {5289, 186}, {5291, 188}, {kParfaitRemakeSystemVoice, 189}, {5409, 190}, {5413, 192},
                                         {5414, 193}, {5415, 194}, {5429, 204}};
    for (const auto& [row, c] : kValues) profile_options_[row] = column(c);
    for (int i = 0; i < 8; ++i) profile_options_[5175 + i] = column(119 + i);  // the program's checks
    for (int i = 0; i < 8; ++i) profile_options_[5421 + i] = column(196 + i);  // mouse buttons and gestures
    for (int i = 0; i < 10; ++i) profile_options_[5430 + i] = column(205 + i); // touch
    for (int i = 0; i < 15; ++i) profile_options_[5441 + i] = column(215 + i); // pad
    default_window_opacity_ = std::clamp(column(108), 0, 32) / 32.0;
    profile_options_[5440] = 1;
    profile_options_[5410] = column(191) >= 4 ? 2 : column(191) >= 2 ? 1 : 0;  // the wheel's lines, 1 2 4
    profile_options_[3091] = 3;                                                // the fourth window size, 1280 x 720
    profile_sliders_[5284] = std::clamp(column(182), 0, 32) / 32.0;
    for (int i = 0; i < p.voice_switch_count; ++i) profile_sliders_[kParfaitRemakeVoiceVolumes + i] = 1;
}

int Settings::option(int row) const {
    if (auto it = options.find(row); it != options.end()) return it->second;
    if (auto it = profile_options_.find(row); it != profile_options_.end()) return it->second;
    if (auto it = default_options().find(row); it != default_options().end()) return it->second;
    return row >= 244 && row <= 272 ? 1 : 0; // character voices start ON
}

bool Settings::voice_switch_on(const GameProfile& profile, int sw) const {
    if (sw < 0) return true;
    // Voice mute switch per character (every original exe initializes all switches to 1 = ON):
    // - Aozora (0x4308bd: DAT_00a33f84[sw], Config rows 199..210; default 1 at 0x408954..0x408972)
    // - Parfait (0x427080:764 / 0x427393: 0xe9a640 + sw*4; default 1 at 0x407a6d..0x407a77)
    // - Majikoi S (0x5013f2 / 0x545700 / 0x56f949 / 0x56fb0b: [0x83a630 + 4*sw]; default 1 at 0x57d2c7..0x57d2eb)
    //   and Majikoi A-1 (0x4e5cdc / 0x4e5efc / 0x4cb33c / 0x4b8d66 / 0x4b8f16: [0x676960 + 4*sw]; default 1 at 0x49490e):
    //   stored at 1309 + sw.
    // - Majikoi (0x46a328 / 0x450764 / 0x46c3b0: [0x64b4d4 + 4*sw], Config rows 244 + sw; default 1 at 0x40833c..0x408377).
    if (profile.generation == Generation::Aozora) {
        auto it = options.find(0x20000 + 199 + sw);
        return it == options.end() || it->second != 0;
    }
    if (profile.generation == Generation::Parfait) {
        auto it = options.find(0x40000 + 0xa640 + sw * 4);
        return it == options.end() || it->second != 0;
    }
    if (profile.is_majikoi_s_family()) {
        return option(1309 + sw) != 0;
    }
    return option(244 + sw) != 0;
}

double Settings::slider(int row) const {
    if (auto it = sliders.find(row); it != sliders.end()) return it->second;
    if (auto it = profile_sliders_.find(row); it != profile_sliders_.end()) return it->second;
    return 0.5;
}

std::string Settings::key(int row) const {
    if (auto it = keys.find(row); it != keys.end()) return it->second;
    // The exe's default key bindings (0x4081d3-0x408266): Z/X/C/V for A/B/C/D, F1-F7 for shortcuts.
    switch (row) {
    case KeyA: return "Z";
    case KeyB: return "X";
    case KeyC: return "C";
    case KeyD: return "V";
    case KeyPanic: return "F1";
    case KeyFast: return "F2";
    case KeyScreenshot: return "F3";
    case KeyScreenMode: return "F4";
    case KeySave: return "F5";
    case KeyLoad: return "F6";
    case KeyConfig: return "F7";
    default: return "";
    }
}

Settings::InputFunction Settings::function(int row) const {
    return static_cast<InputFunction>(std::clamp(option(row), 0, 4));
}

int Settings::effect_speed(int row) const { return std::clamp(static_cast<int>(std::lround(slider(row) * 32)), 0, 32); }

void Settings::reset_to_defaults() {
    auto po = std::move(profile_options_);
    auto ps = std::move(profile_sliders_);
    auto dv = default_volumes_;
    auto dwo = default_window_opacity_;
    *this = Settings{};
    profile_options_ = std::move(po);
    profile_sliders_ = std::move(ps);
    default_volumes_ = dv;
    default_window_opacity_ = dwo;
    use_default_volumes();
    use_default_window_opacity();
}

void Settings::use_default_volumes() {
    master_volume = default_volumes_[0];
    bgm_volume = default_volumes_[1];
    se_volume = default_volumes_[2];
    voice_volume = default_volumes_[3];
    system_volume = default_volumes_[4];
    volumes_chosen_ = false;
}

void Settings::use_default_window_opacity() {
    window_opacity = default_window_opacity_;
    window_opacity_chosen_ = false;
}

static std::filesystem::path u8path_of(const std::string& s) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
#else
    return std::filesystem::u8path(s);
#endif
}

// Same layout as the earlier C# settings.json (PascalCase, int keys as strings).
bool Settings::load(const std::string& path) {
    std::ifstream in(u8path_of(path), std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    bool ok = false;
    Json j = Json::parse(ss.str(), &ok);
    if (!ok) return false;
    auto po = std::move(profile_options_);
    auto ps = std::move(profile_sliders_);
    auto dwo = default_window_opacity_;
    *this = Settings{};
    profile_options_ = std::move(po);
    profile_sliders_ = std::move(ps);
    default_window_opacity_ = dwo;
    if (j.has("TextSpeed")) text_speed = std::clamp(j["TextSpeed"].as_int(text_speed), 0, 32);
    else if (j.has("TextSpeedMs")) // earlier settings: ms a character
        text_speed = std::clamp(32 - static_cast<int>(std::lround(j["TextSpeedMs"].as_int() * 0.48)), 0, 32);
    auto_speed = std::clamp(j["AutoSpeed"].as_int(auto_speed), 0, 32);
    skip_speed = std::clamp(j["SkipSpeed"].as_int(skip_speed), 0, 8);
    config_scroll = std::max(0, j["ConfigScroll"].as_int(0));
    save_scroll = std::max(0, j["SaveScroll"].as_int(0));
    if (j.has("WindowOpacity")) {
        window_opacity = j["WindowOpacity"].as_double(window_opacity);
        window_opacity_chosen_ = true;
    }
    font = j["Font"].as_string();
    master_volume = static_cast<float>(j["MasterVolume"].as_double(master_volume));
    bgm_volume = static_cast<float>(j["BgmVolume"].as_double(bgm_volume));
    se_volume = static_cast<float>(j["SeVolume"].as_double(se_volume));
    voice_volume = static_cast<float>(j["VoiceVolume"].as_double(voice_volume));
    system_volume = static_cast<float>(j["SystemVolume"].as_double(system_volume));
    // Files written before "VolumesChosen" have all five volumes; 0.5 in each is the default of then.
    volumes_chosen_ = j.has("VolumesChosen")
                          ? j["VolumesChosen"].as_bool()
                          : master_volume != 0.5f || bgm_volume != 0.5f || se_volume != 0.5f ||
                                voice_volume != 0.5f || system_volume != 0.5f;
    auto key_int = [](const std::string& k) { try { return std::stoi(k); } catch (...) { return -1; } };
    for (const auto& [k, v] : j["Options"].members()) options[key_int(k)] = v.as_int();
    for (const auto& [k, v] : j["Sliders"].members()) sliders[key_int(k)] = v.as_double();
    for (const auto& [k, v] : j["Keys"].members()) keys[key_int(k)] = v.as_string();
    if (!window_opacity_chosen_) use_default_window_opacity();
    return true;
}

bool Settings::save(const std::string& path) const {
    Json j = Json::object();
    j["TextSpeed"] = text_speed;
    j["AutoSpeed"] = auto_speed;
    j["SkipSpeed"] = skip_speed;
    j["ConfigScroll"] = config_scroll;
    j["SaveScroll"] = save_scroll;
    j["WindowOpacity"] = window_opacity;
    j["Font"] = font;
    j["MasterVolume"] = static_cast<double>(master_volume);
    j["BgmVolume"] = static_cast<double>(bgm_volume);
    j["SeVolume"] = static_cast<double>(se_volume);
    j["VoiceVolume"] = static_cast<double>(voice_volume);
    j["SystemVolume"] = static_cast<double>(system_volume);
    const std::array<float, 5> volumes{master_volume, bgm_volume, se_volume, voice_volume, system_volume};
    j["VolumesChosen"] = volumes_chosen_ || volumes != default_volumes_;
    Json o = Json::object(), s = Json::object(), k = Json::object();
    for (const auto& [row, v] : options) o[std::to_string(row)] = v;
    for (const auto& [row, v] : sliders) s[std::to_string(row)] = v;
    for (const auto& [row, v] : keys) k[std::to_string(row)] = v;
    j["Options"] = o;
    j["Sliders"] = s;
    j["Keys"] = k;
    std::error_code ec;
    std::filesystem::create_directories(u8path_of(path).parent_path(), ec);
    std::ofstream out(u8path_of(path), std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << j.dump();
    return static_cast<bool>(out);
}

} // namespace nexas
