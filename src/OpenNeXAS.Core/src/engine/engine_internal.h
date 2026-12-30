// What the engine_*.cpp files share. Internal to the core: include it only from src/engine/.
#pragma once

#include "engine.h"
#include "compression.h"
#include "image_ops.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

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
    const fs::path target = u8(path);
    const fs::path parent = target.parent_path();
    std::error_code ec;
    if (!parent.empty()) fs::create_directories(parent, ec);
    static std::atomic<unsigned long long> counter{0};
#ifdef _WIN32
    const std::wstring prefix = L".nexas-write-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                std::to_wstring(GetTickCount64()) + L"-";
    for (int attempt = 0; attempt < 64; ++attempt) {
        const fs::path temp = parent / (prefix + std::to_wstring(counter.fetch_add(1)) + L".tmp");
        HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            const DWORD err = GetLastError();
            if (err == ERROR_FILE_EXISTS || err == ERROR_ALREADY_EXISTS) continue;
            return false;
        }
        bool ok = true;
        size_t off = 0;
        while (off < text.size()) {
            const DWORD chunk = static_cast<DWORD>(std::min<size_t>(text.size() - off, 1u << 30));
            DWORD written = 0;
            if (!WriteFile(h, text.data() + off, chunk, &written, nullptr) || written == 0) {
                ok = false;
                break;
            }
            off += written;
        }
        if (ok && !FlushFileBuffers(h)) ok = false;
        if (!CloseHandle(h)) ok = false;
        if (ok && !MoveFileExW(temp.c_str(), target.c_str(),
                               MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            ok = false;
        if (!ok) DeleteFileW(temp.c_str());
        return ok;
    }
    return false;
#else
    int fd = -1;
    fs::path temp;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::string prefix = ".nexas-write-" + std::to_string(::getpid()) + "-" +
                               std::to_string(stamp) + "-";
    for (int attempt = 0; attempt < 64 && fd < 0; ++attempt) {
        fs::path candidate = parent / (prefix + std::to_string(counter.fetch_add(1)) + ".tmp");
        const int flags = O_WRONLY | O_CREAT | O_EXCL
#ifdef O_CLOEXEC
                          | O_CLOEXEC
#endif
            ;
        fd = ::open(candidate.c_str(), flags, 0666);
        if (fd >= 0) temp = std::move(candidate);
        else if (errno != EEXIST) return false;
    }
    if (fd < 0) return false;
    bool ok = true;
    size_t off = 0;
    while (off < text.size()) {
        const size_t remaining = text.size() - off;
        const size_t chunk = std::min<size_t>(remaining, 1u << 30);
        const ssize_t n = ::write(fd, text.data() + off, chunk);
        if (n < 0) {
            if (errno == EINTR) continue;
            ok = false;
            break;
        }
        if (n == 0) {
            ok = false;
            break;
        }
        off += static_cast<size_t>(n);
    }
    if (ok && ::fsync(fd) != 0) ok = false;
    if (::close(fd) != 0) ok = false;
    if (ok && ::rename(temp.c_str(), target.c_str()) != 0) ok = false;
    if (!ok) {
        ::unlink(temp.c_str());
        return false;
    }
    // Best effort: make the rename durable too; the replacement itself is already complete.
    int dir_flags = O_RDONLY;
#ifdef O_DIRECTORY
    dir_flags |= O_DIRECTORY;
#endif
#ifdef O_CLOEXEC
    dir_flags |= O_CLOEXEC;
#endif
    const fs::path dir = parent.empty() ? fs::path(".") : parent;
    const int dfd = ::open(dir.c_str(), dir_flags);
    if (dfd >= 0) {
        (void)::fsync(dfd);
        ::close(dfd);
    }
    return true;
#endif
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
Json blur_to_json(const SpriteBlur& b);
SpriteBlur blur_from_json(const Json& j);
Json afterimage_to_json(const Afterimage& a);
Afterimage afterimage_from_json(const Json& j);
Json asset_json(const AssetRef& ref);
Json message_json(const MessageText& m);

} // namespace nexas
