// Debug mode: the scripts' builtin calls written to a file, for bug reports. The frontend turns it
// on with {"Op": "DebugLog", "Path": …} (Settings > Debug, or OPENNEXAS_DEBUG=1) and puts the file
// in the game's save folder. The lines are the ones nexas_run's NEXAS_STEPLOG writes.

#include "game/game_internal.h"

#include <cstdio>
#include <ctime>
#include <filesystem>

namespace nexas {

struct Game::DebugLogFile {
    static constexpr long Limit = 32L * 1024 * 1024;
    std::string path;
    std::FILE* file = nullptr;
    long bytes = 0;

    ~DebugLogFile() { close(); }

    static std::filesystem::path u8(const std::string& s) {
#if defined(__cpp_char8_t)
        return std::filesystem::path(std::u8string(s.begin(), s.end()));
#else
        return std::filesystem::u8path(s);
#endif
    }

    void close() {
        if (file) std::fclose(file);
        file = nullptr;
    }

    bool open() {
        std::error_code ec;
        std::filesystem::create_directories(u8(path).parent_path(), ec);
#ifdef _WIN32
        file = _wfopen(u8(path).c_str(), L"ab");
#else
        file = std::fopen(path.c_str(), "ab");
#endif
        if (!file) return false;
        std::fseek(file, 0, SEEK_END);
        bytes = std::ftell(file);
        return true;
    }

    // Past the limit the file becomes path.1 (an older one is dropped) and a new one starts.
    void turn_over() {
        close();
        std::error_code ec;
        std::filesystem::path p = u8(path), old = u8(path + ".1");
        std::filesystem::remove(old, ec);
        std::filesystem::rename(p, old, ec);
        open();
    }

    void write(const std::string& line) {
        if (!file) return;
        if (bytes > Limit) {
            turn_over();
            if (!file) return;
        }
        std::fputs(line.c_str(), file);
        std::fputc('\n', file);
        bytes += static_cast<long>(line.size()) + 1;
    }
};

void Game::set_debug_log(const std::string& path) {
    ScriptVm& vm = engine_.vm();
    vm.on_builtin = nullptr;
    vm.trace = nullptr;
    debug_log_.reset();
    if (path.empty()) return;

    auto log = std::make_shared<DebugLogFile>();
    log->path = path;
    if (!log->open()) return;
    char stamp[32];
    std::time_t t = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &t);
#else
    localtime_r(&t, &local);
#endif
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &local);
    log->write(std::string("# ") + stamp + " " + engine_.game_dir());

    debug_log_ = log;
    std::weak_ptr<DebugLogFile> weak = log;
    vm.on_builtin = [weak](uint32_t id, const std::vector<int>& args) {
        auto l = weak.lock();
        if (!l) return;
        char buf[16];
        std::snprintf(buf, sizeof(buf), "C %x", id);
        std::string line = buf;
        for (int a : args) line += " " + std::to_string(a);
        l->write(line);
    };
    vm.trace = [weak](const std::string& s) {
        if (auto l = weak.lock()) l->write("~ " + s);
    };
}

} // namespace nexas
