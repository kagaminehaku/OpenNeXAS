// What the engine_*.cpp files share. Internal to the core: include it only from src/engine/.
#pragma once

#include "engine.h"
#include "compression.h"
#include "image_ops.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace nexas {

inline std::string lower_ascii(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

inline fs::path u8(const std::string& s) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(s.begin(), s.end()));
#else
    return fs::u8path(s);
#endif
}

inline std::string path_utf8(const fs::path& p) {
#if defined(__cpp_char8_t)
    auto s = p.u8string();
    return std::string(s.begin(), s.end());
#else
    return p.u8string();
#endif
}

inline std::optional<std::string> read_text_file(const std::string& path) {
    std::ifstream in(u8(path), std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

inline std::optional<std::vector<uint8_t>> read_binary_file(const std::string& path) {
    std::ifstream in(u8(path), std::ios::binary | std::ios::ate);
    if (!in) return std::nullopt;
    auto sz = in.tellg();
    if (sz < 0) return std::nullopt;
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    if (sz > 0 && !in.read(reinterpret_cast<char*>(buf.data()), sz)) return std::nullopt;
    return buf;
}

inline bool write_text_file(const std::string& path, const std::string& text) {
    std::error_code ec;
    fs::create_directories(u8(path).parent_path(), ec);
    std::ofstream out(u8(path), std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << text;
    return static_cast<bool>(out);
}

inline std::string now_iso() {
    std::time_t t = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &t);
#else
    localtime_r(&t, &local);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &local);
    return buf;
}

// Dictionary<int, …> keys are written as strings (System.Text.Json compatible).
inline int key_int(const std::string& k) {
    try { return std::stoi(k); } catch (...) { return 0; }
}

// engine_json.cpp
Json wave_to_json(const SpriteWave& w);
SpriteWave wave_from_json(const Json& j);
Json afterimage_to_json(const Afterimage& a);
Afterimage afterimage_from_json(const Json& j);
Json asset_json(const AssetRef& ref);
Json message_json(const MessageText& m);

} // namespace nexas
