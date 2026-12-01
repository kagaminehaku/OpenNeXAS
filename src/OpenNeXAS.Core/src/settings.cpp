#include "settings.h"
#include "json.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace nexas {

static const std::map<int, int>& default_options() {
    static const std::map<int, int> d = {
        {Settings::ScreenModeRow, 2}, // window
        {82, 1},                      // 曲名: 非表示 (as the original starts)
        {Settings::SkipModeRow, 1},   // read text only
        {137, 2},                     // text gradient on
        {141, 1},                     // bold
        {144, 1},                     // outline
        {Settings::SimpleCgWindowRow, 1}, // simple window while a CG shows
        {Settings::RightClickRow, 0}, {Settings::WheelRow, 1}, {Settings::BButtonRow, 0},
        {Settings::CButtonRow, 2}, {Settings::CtrlRow, 2}, {Settings::ShiftRow, 0},
    };
    return d;
}

int Settings::option(int row) const {
    if (auto it = options.find(row); it != options.end()) return it->second;
    if (auto it = default_options().find(row); it != default_options().end()) return it->second;
    return row >= 244 && row <= 272 ? 1 : 0; // character voices start ON
}

double Settings::slider(int row) const {
    auto it = sliders.find(row);
    return it == sliders.end() ? 0.5 : it->second;
}

std::string Settings::key(int row) const {
    if (auto it = keys.find(row); it != keys.end()) return it->second;
    // Only A is bound by default, so Space / Esc / the letter shortcuts keep working.
    return row == KeyA ? "Return" : "";
}

Settings::InputFunction Settings::function(int row) const {
    return static_cast<InputFunction>(std::clamp(option(row), 0, 3));
}

double Settings::effect_factor(int row) const { return std::clamp(2 * (1 - slider(row)), 0.0, 2.0); }

void Settings::reset_to_defaults() { *this = Settings{}; }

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
    *this = Settings{};
    if (j.has("TextSpeed")) text_speed = std::clamp(j["TextSpeed"].as_int(text_speed), 0, 32);
    else if (j.has("TextSpeedMs")) // earlier settings: ms a character
        text_speed = std::clamp(32 - static_cast<int>(std::lround(j["TextSpeedMs"].as_int() * 0.48)), 0, 32);
    auto_delay_ms = j["AutoDelayMs"].as_int(auto_delay_ms);
    window_opacity = j["WindowOpacity"].as_double(window_opacity);
    master_volume = static_cast<float>(j["MasterVolume"].as_double(master_volume));
    bgm_volume = static_cast<float>(j["BgmVolume"].as_double(bgm_volume));
    se_volume = static_cast<float>(j["SeVolume"].as_double(se_volume));
    voice_volume = static_cast<float>(j["VoiceVolume"].as_double(voice_volume));
    system_volume = static_cast<float>(j["SystemVolume"].as_double(system_volume));
    auto key_int = [](const std::string& k) { try { return std::stoi(k); } catch (...) { return -1; } };
    for (const auto& [k, v] : j["Options"].members()) options[key_int(k)] = v.as_int();
    for (const auto& [k, v] : j["Sliders"].members()) sliders[key_int(k)] = v.as_double();
    for (const auto& [k, v] : j["Keys"].members()) keys[key_int(k)] = v.as_string();
    return true;
}

bool Settings::save(const std::string& path) const {
    Json j = Json::object();
    j["TextSpeed"] = text_speed;
    j["AutoDelayMs"] = auto_delay_ms;
    j["WindowOpacity"] = window_opacity;
    j["MasterVolume"] = static_cast<double>(master_volume);
    j["BgmVolume"] = static_cast<double>(bgm_volume);
    j["SeVolume"] = static_cast<double>(se_volume);
    j["VoiceVolume"] = static_cast<double>(voice_volume);
    j["SystemVolume"] = static_cast<double>(system_volume);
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
