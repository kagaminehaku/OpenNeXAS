// Checks for a NeXAS game folder (like OpenShiina's ScnTools):
//
//   nexas_tools arccheck <game>          every entry of every .pac read and decompressed
//   nexas_tools dat <game> <file.dat>    a Config table, every row and column
//   nexas_tools datcheck <game>          every .dat and .spm parsed; System.dat by column
//   nexas_tools extract <game> <file> <out folder>   one file as stored, decompressed
//
// Output is UTF-8 text; the exit code is 0 when nothing failed, 2 when something did.
#include "formats.h"
#include "pac_archive.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace fs = std::filesystem;
using namespace nexas;

namespace {

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

std::string u8str(const fs::path& p) {
#if defined(__cpp_char8_t)
    auto s = p.u8string();
    return std::string(s.begin(), s.end());
#else
    return p.u8string();
#endif
}

fs::path u8path_of(const std::string& s) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(s.begin(), s.end()));
#else
    return fs::u8path(s);
#endif
}

struct Game {
    std::map<std::string, std::unique_ptr<PacArchive>> archives; // file stem → archive, in name order

    bool open(const std::string& dir) {
        std::error_code ec;
        std::vector<fs::path> pacs;
        for (const auto& e : fs::directory_iterator(u8path_of(dir), ec))
            if (e.is_regular_file(ec) && lower(u8str(e.path().extension())) == ".pac") pacs.push_back(e.path());
        std::sort(pacs.begin(), pacs.end());
        for (const auto& p : pacs) {
            auto arc = PacArchive::open(u8str(p));
            if (!arc) {
                printf("  cannot open %s\n", u8str(p.filename()).c_str());
                continue;
            }
            archives[u8str(p.stem())] = std::move(arc);
        }
        return !archives.empty();
    }

    // The first archive holding the file (case-insensitive name).
    std::optional<std::vector<uint8_t>> find(const std::string& name, std::string* where = nullptr) const {
        std::string key = lower(name);
        for (const auto& [arc_name, arc] : archives)
            for (const auto& e : arc->entries())
                if (lower(sjis_to_utf8(e.name)) == key) {
                    if (where) *where = arc_name;
                    return arc->read_entry(e);
                }
        return std::nullopt;
    }
};

std::string cell(const DatTable& t, int row, int col) {
    const std::string& s = t.get_str(row, col);
    return t.is_string(col) ? "\"" + s + "\"" : std::to_string(t.get_int(row, col));
}

int arccheck(const Game& game) {
    int failures = 0;
    for (const auto& [name, arc] : game.archives) {
        size_t bytes = 0, bad = 0;
        for (const auto& e : arc->entries()) {
            auto data = arc->read_entry(e);
            if (data.empty() && e.unpacked_size != 0) {
                if (bad < 5) printf("    %s/%s: empty after reading\n", name.c_str(), sjis_to_utf8(e.name).c_str());
                ++bad;
            } else if (e.is_packed && data.size() != e.unpacked_size) {
                if (bad < 5)
                    printf("    %s/%s: %zu bytes, expected %u\n", name.c_str(), sjis_to_utf8(e.name).c_str(), data.size(), e.unpacked_size);
                ++bad;
            }
            bytes += data.size();
        }
        printf("%-12s %6zu entries  compression %d  %8.1f MB  %s\n", name.c_str(), arc->entries().size(),
               static_cast<int>(arc->compression()), bytes / 1048576.0, bad ? "FAILED" : "ok");
        if (bad) printf("    %zu entries failed\n", bad);
        failures += bad ? 1 : 0;
    }
    return failures ? 2 : 0;
}

int dump_dat(const Game& game, const std::string& name) {
    std::string where;
    auto data = game.find(name, &where);
    if (!data) {
        printf("%s: not found\n", name.c_str());
        return 2;
    }
    auto t = DatTable::parse(data->data(), data->size());
    if (!t) {
        printf("%s (%s): not a table\n", name.c_str(), where.c_str());
        return 2;
    }
    printf("%s (%s.pac): %d rows x %d columns\n", name.c_str(), where.c_str(), t->count(), t->columns());
    if (t->count() == 1) { // a settings row (System.dat): one value per line
        for (int c = 0; c < t->columns(); ++c) printf("  [%3d] %s\n", c, cell(*t, 0, c).c_str());
        return 0;
    }
    for (int r = 0; r < t->count(); ++r) {
        printf("%4d:", r);
        for (int c = 0; c < t->columns(); ++c) printf(" %s", cell(*t, r, c).c_str());
        printf("\n");
    }
    return 0;
}

int datcheck(const Game& game) {
    int failures = 0, tables = 0, sprites = 0;
    for (const auto& [arc_name, arc] : game.archives)
        for (const auto& e : arc->entries()) {
            std::string name = sjis_to_utf8(e.name);
            std::string ext = name.size() > 4 ? lower(name.substr(name.size() - 4)) : "";
            if (ext != ".dat" && ext != ".spm") continue;
            auto data = arc->read_entry(e);
            bool ok = ext == ".dat" ? DatTable::parse(data.data(), data.size()) != nullptr
                                    : SpmFile::parse(data.data(), data.size()) != nullptr;
            (ext == ".dat" ? tables : sprites)++;
            if (!ok) {
                printf("  %s/%s: cannot parse\n", arc_name.c_str(), name.c_str());
                ++failures;
            }
        }
    printf("%d tables, %d sprites, %d failed\n\n", tables, sprites, failures);
    dump_dat(game, "System.dat");
    return failures ? 2 : 0;
}

} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    int wargc = 0;
    LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
    std::vector<std::string> args;
    for (int i = 0; i < wargc; ++i) {
        int len = WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, nullptr, 0, nullptr, nullptr);
        std::string s(len > 0 ? len - 1 : 0, '\0');
        WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, s.data(), len, nullptr, nullptr);
        args.push_back(s);
    }
    LocalFree(wargv);
#else
    std::vector<std::string> args(argv, argv + argc);
#endif
    if (args.size() < 3) {
        fprintf(stderr, "usage: nexas_tools arccheck|datcheck <game>  |  nexas_tools dat <game> <file.dat>\n");
        return 1;
    }
    Game game;
    if (!game.open(args[2])) {
        printf("no .pac archives in %s\n", args[2].c_str());
        return 2;
    }
    const std::string& cmd = args[1];
    if (cmd == "arccheck") return arccheck(game);
    if (cmd == "datcheck") return datcheck(game);
    if (cmd == "dat" && args.size() > 3) return dump_dat(game, args[3]);
    if (cmd == "extract" && args.size() > 4) {
        auto data = game.find(args[3]);
        if (!data) {
            printf("%s: not found\n", args[3].c_str());
            return 2;
        }
        std::error_code ec;
        fs::create_directories(u8path_of(args[4]), ec);
        FILE* f = nullptr;
#ifdef _WIN32
        _wfopen_s(&f, (u8path_of(args[4]) / u8path_of(args[3])).c_str(), L"wb");
#else
        f = fopen(u8str(u8path_of(args[4]) / u8path_of(args[3])).c_str(), "wb");
#endif
        if (!f) return 2;
        fwrite(data->data(), 1, data->size(), f);
        fclose(f);
        printf("%s: %zu bytes\n", args[3].c_str(), data->size());
        return 0;
    }
    fprintf(stderr, "unknown command %s\n", cmd.c_str());
    return 1;
}
