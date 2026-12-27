// Checks for a NeXAS game folder (like OpenShiina's ScnTools); docs/tools.md has the details.
//
//   nexas_tools probe <game>             the game's generation and System.dat profile (what the player reads)
//   nexas_tools arccheck <game>          every entry of every .pac read and decompressed
//   nexas_tools oggcheck <game>          every .ogg decoded; its sample count against its last page's granule position
//   nexas_tools dat <game> <file.dat>    a Config table, every row and column
//   nexas_tools spm <game> <file.spm> [anim]  animations (the UI ids) with their steps, frames with their parts
//   nexas_tools datcheck <game>          every .dat and .spm parsed; System.dat by column
//   nexas_tools opcheck <game>           every script loaded; opcodes and builtin ids the VM does not know
//   nexas_tools exeinfo <game>           the game .exe: build date and its jump-table switches (builtin dispatcher)
//   nexas_tools calls <game> <id hex|all> [n]      calls of one builtin with their arguments and the result's use
//   nexas_tools code <game> <file> <from> [count]  a stretch of one script's code
//   nexas_tools scenes <game>            every function with message lines: file, function, lines, title (for tests\sweep.ps1)
//   nexas_tools extract <game> <file> <out folder>   one file as stored, decompressed
//
// Output is UTF-8 text; the exit code is 0 when nothing failed, 2 when something did.
#include "audio_mixer.h"
#include "engine.h"
#include "formats.h"
#include "movie.h"
#include "nmv.h"
#include "opcodes.h"
#include "pac_archive.h"
#include "profile.h"
#include "script_program.h"
#include "settings.h"
#include "support_check.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <fcntl.h>
#include <io.h>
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
    std::string dir;
    std::string part_sys_arc;
    std::vector<std::string> lookup_order;
    std::map<std::string, std::unique_ptr<PacArchive>> archives; // file stem → archive, in name order

    bool open(const std::string& folder, const std::string& part = "") {
        dir = folder;
        archives.clear();
        lookup_order.clear();
        part_sys_arc = GameProfile::resolve_part_archive(folder, part);

        if (const auto copy = GameProfile::copy_archives(folder, part_sys_arc); !copy.empty()) {
            part_sys_arc.clear();
            for (const auto& [name, path] : copy)
                if (auto arc = PacArchive::open(path)) archives[name] = std::move(arc);
            return !archives.empty();
        }

        std::error_code ec;
        std::vector<fs::path> pacs;
        for (const auto& e : fs::directory_iterator(u8path_of(folder), ec))
            if (e.is_regular_file(ec) && lower(u8str(e.path().extension())) == ".pac") pacs.push_back(e.path());
        std::sort(pacs.begin(), pacs.end());

        if (part_sys_arc.empty()) {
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

        // Part-isolated open (EXE A-1 0x48b450 / 0x4719c0 / 0x59bc80): read System.dat & PackList.dat
        // from part_sys_arc first, overlay only this part's patch_archives if present, then mount in order.
        std::map<std::string, fs::path> disk_pacs;
        for (const auto& p : pacs) disk_pacs[lower(u8str(p.stem()))] = p;

        std::vector<std::pair<std::string, std::unique_ptr<PacArchive>>> bootstrap;
        if (auto it = disk_pacs.find(lower(part_sys_arc)); it != disk_pacs.end()) {
            if (auto arc = PacArchive::open(u8str(it->second)))
                bootstrap.push_back({u8str(it->second.stem()), std::move(arc)});
        }
        if (bootstrap.empty()) return false;

        auto boot_find = [&](const std::string& name) -> std::optional<std::vector<uint8_t>> {
            std::string key = lower(name);
            for (int pass = 0; pass < 2; ++pass)
                for (const auto& [stem, arc] : bootstrap)
                    for (const auto& e : arc->entries()) {
                        std::string entry = lower(e.file_name());
                        bool hit = pass == 0 ? entry == key
                                             : entry.size() > key.size() &&
                                                   entry.compare(entry.size() - key.size(), key.size(), key) == 0 &&
                                                   (entry[entry.size() - key.size() - 1] == '/' ||
                                                    entry[entry.size() - key.size() - 1] == 0x5c);
                        if (hit) return arc->read_entry(e);
                    }
            return std::nullopt;
        };
        GameProfile prof = GameProfile::detect(dir, boot_find, {part_sys_arc}, part_sys_arc);
        std::vector<std::pair<std::string, std::unique_ptr<PacArchive>>> patches;
        for (const std::string& patch : prof.patch_archives) {
            if (auto it = disk_pacs.find(lower(patch)); it != disk_pacs.end())
                if (auto arc = PacArchive::open(u8str(it->second)))
                    patches.push_back({u8str(it->second.stem()), std::move(arc)});
        }
        if (!patches.empty()) {
            for (auto& kv : bootstrap) patches.push_back(std::move(kv));
            bootstrap = std::move(patches);
            prof = GameProfile::detect(dir, boot_find, {part_sys_arc}, part_sys_arc);
        }
        std::vector<std::string> wanted = prof.archive_order;
        if (std::none_of(wanted.begin(), wanted.end(),
                         [&](const std::string& w) { return lower(w) == lower(part_sys_arc); }))
            wanted.push_back(part_sys_arc);

        for (const auto& w : wanted) {
            auto it = disk_pacs.find(lower(w));
            if (it == disk_pacs.end()) continue;
            std::string stem = u8str(it->second.stem());
            if (!archives.count(stem)) {
                auto arc = PacArchive::open(u8str(it->second));
                if (!arc) continue;
                archives[stem] = std::move(arc);
            }
            if (std::none_of(lookup_order.begin(), lookup_order.end(),
                             [&](const std::string& s) { return lower(s) == lower(stem); }))
                lookup_order.push_back(stem);
        }
        return !archives.empty();
    }

    // The first archive holding the file (case-insensitive name), also under a folder (Table/x.dat).
    std::optional<std::vector<uint8_t>> find(const std::string& name, std::string* where = nullptr) const {
        std::string key = lower(name);
        auto check_arc = [&](const std::string& arc_name, const PacArchive& arc, int pass) -> std::optional<std::vector<uint8_t>> {
            for (const auto& e : arc.entries()) {
                std::string entry = lower(e.file_name());
                bool hit = pass == 0 ? entry == key
                                     : entry.size() > key.size() && entry.compare(entry.size() - key.size(), key.size(), key) == 0 &&
                                           (entry[entry.size() - key.size() - 1] == '/' || entry[entry.size() - key.size() - 1] == 0x5c);
                if (hit) {
                    if (where) *where = arc_name;
                    return arc.read_entry(e);
                }
            }
            return std::nullopt;
        };
        for (int pass = 0; pass < 2; ++pass) {
            if (!lookup_order.empty()) {
                for (const auto& stem : lookup_order) {
                    auto it = archives.find(stem);
                    if (it != archives.end())
                        if (auto d = check_arc(it->first, *it->second, pass)) return d;
                }
            }
            for (const auto& [arc_name, arc] : archives)
                if (auto d = check_arc(arc_name, *arc, pass)) return d;
        }
        return std::nullopt;
    }

    GameProfile profile() const {
        std::vector<std::string> names;
        for (const auto& [name, arc] : archives) names.push_back(name);
        return GameProfile::detect(dir, [this](const std::string& n) { return find(n); }, names, part_sys_arc);
    }

    const PacArchive* archive(const char* name) const {
        for (const auto& [arc_name, arc] : archives)
            if (lower(arc_name) == lower(name)) return arc.get();
        return nullptr;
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
                if (bad < 5) printf("    %s/%s: empty after reading\n", name.c_str(), e.file_name().c_str());
                ++bad;
            } else if (e.is_packed && data.size() != e.unpacked_size) {
                if (bad < 5)
                    printf("    %s/%s: %zu bytes, expected %u\n", name.c_str(), e.file_name().c_str(), data.size(), e.unpacked_size);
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

// Every Ogg Vorbis file decoded by the core's decoder (stb_vorbis). The stream's own count of
// samples is exact: the granule position of its last page (end of stream). The decoder must give
// that many samples per channel.
int oggcheck(const Game& game) {
    struct Item {
        std::string name;
        std::vector<uint8_t> data;
        std::string error;
        int channels = 0, rate = 0;
    };
    std::map<std::string, int> formats;
    size_t total = 0, failed = 0;
    double seconds = 0;
    unsigned workers = std::max(1u, std::thread::hardware_concurrency());
    for (const auto& [arc_name, arc] : game.archives) {
        std::vector<const PacEntry*> oggs;
        for (const auto& e : arc->entries()) {
            std::string n = lower(e.file_name());
            if (n.size() > 4 && n.compare(n.size() - 4, 4, ".ogg") == 0) oggs.push_back(&e);
        }
        if (oggs.empty()) continue;
        size_t arc_failed = 0;
        for (size_t at = 0; at < oggs.size(); at += 512) {
            std::vector<Item> batch;
            for (size_t i = at; i < std::min(oggs.size(), at + 512); ++i)
                batch.push_back({sjis_to_utf8(oggs[i]->name), arc->read_entry(*oggs[i]), {}, 0, 0});
            std::vector<double> lengths(batch.size());
            auto work = [&](size_t first) {
                for (size_t i = first; i < batch.size(); i += workers) {
                    Item& it = batch[i];
                    const auto& d = it.data;
                    // The last page: "OggS", version 0, header type with bit 2 (end of stream).
                    int64_t granule = -1;
                    for (size_t p = d.size() >= 27 ? d.size() - 27 : 0; p + 27 <= d.size(); --p) {
                        if (memcmp(&d[p], "OggS", 4) == 0 && d[p + 4] == 0) {
                            granule = 0;
                            for (int b = 7; b >= 0; --b) granule = (granule << 8) | d[p + 6 + b];
                            break;
                        }
                        if (p == 0) break;
                    }
                    std::vector<float> samples;
                    if (!decode_vorbis(d.data(), d.size(), samples, it.channels, it.rate)) {
                        it.error = "does not decode";
                    } else if (granule < 0) {
                        it.error = "no Ogg page";
                    } else if (static_cast<int64_t>(samples.size() / it.channels) != granule) {
                        it.error = std::to_string(samples.size() / it.channels) + " samples, the stream says " + std::to_string(granule);
                    } else {
                        lengths[i] = static_cast<double>(granule) / it.rate;
                    }
                    it.data.clear();
                    it.data.shrink_to_fit();
                }
            };
            std::vector<std::thread> threads;
            for (unsigned w = 0; w < workers; ++w) threads.emplace_back(work, w);
            for (auto& t : threads) t.join();
            for (size_t i = 0; i < batch.size(); ++i) {
                const Item& it = batch[i];
                ++total;
                seconds += lengths[i];
                if (!it.error.empty()) {
                    if (arc_failed < 10) printf("    %s/%s: %s\n", arc_name.c_str(), it.name.c_str(), it.error.c_str());
                    ++arc_failed;
                } else {
                    ++formats[std::to_string(it.channels) + " ch " + std::to_string(it.rate) + " Hz"];
                }
            }
        }
        printf("%-12s %6zu .ogg  %s\n", arc_name.c_str(), oggs.size(), arc_failed ? "FAILED" : "ok");
        if (arc_failed) printf("    %zu files failed\n", arc_failed);
        failed += arc_failed;
    }
    for (const auto& [f, n] : formats) printf("  %s: %d\n", f.c_str(), n);
    printf("%zu files, %.1f hours, %zu failed\n", total, seconds / 3600, failed);
    return failed ? 2 : 0;
}

// Entries of every archive whose name contains `part` (case-insensitive; empty: all), with
// their archive and unpacked size.
int list(const Game& game, const std::string& part) {
    auto lower = [](std::string s) {
        for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    std::string want = lower(part);
    int n = 0;
    for (const auto& [name, arc] : game.archives)
        for (const auto& e : arc->entries()) {
            std::string file = e.file_name();
            if (!want.empty() && lower(file).find(want) == std::string::npos) continue;
            printf("%-10s %-40s %10u\n", name.c_str(), file.c_str(), e.unpacked_size);
            ++n;
        }
    printf("%d entries\n", n);
    return 0;
}

// One .spm: each animation (the ids System.dat and Button.dat use) with its steps, then each frame
// with its bounding box and parts. With an id, only that animation and the frames it shows.
int dump_spm(const Game& game, const std::string& name, int only) {
    std::string where;
    auto data = game.find(name, &where);
    if (!data) {
        printf("%s: not found\n", name.c_str());
        return 2;
    }
    auto spm = SpmFile::parse(data->data(), data->size());
    if (!spm) {
        printf("%s (%s): not an SPM\n", name.c_str(), where.c_str());
        return 2;
    }
    printf("%s (%s.pac): %zu frames, %zu images, %zu animations\n", name.c_str(), where.c_str(), spm->frames.size(),
           spm->images.size(), spm->animations.size());
    auto frame = [&](int f) {
        if (f < 0 || f >= static_cast<int>(spm->frames.size())) return;
        const SpmFrame& fr = spm->frames[f];
        printf("    frame %d: %d,%d - %d,%d (%dx%d)\n", f, fr.left, fr.top, fr.right, fr.bottom, fr.right - fr.left,
               fr.bottom - fr.top);
        for (const auto& p : fr.parts)
            printf("      %s src %d,%d-%d,%d dest %d,%d-%d,%d flag 0x%x alpha %d\n",
                   p.image >= 0 && p.image < static_cast<int>(spm->images.size()) ? spm->images[p.image].c_str() : "?",
                   p.src_left, p.src_top, p.src_right, p.src_bottom, p.dest_left, p.dest_top, p.dest_right, p.dest_bottom,
                   static_cast<unsigned>(p.flag), p.alpha);
    };
    for (size_t i = 0; i < spm->animations.size(); ++i) {
        if (only >= 0 && static_cast<int>(i) != only) continue;
        const SpmAnimation& a = spm->animations[i];
        printf("anim %zu \"%s\":", i, a.name.c_str());
        for (const auto& s : a.steps) printf(" %d(+%d)", s.frame, s.duration);
        printf("\n");
        if (only >= 0)
            for (const auto& s : a.steps) frame(s.frame);
    }
    if (only < 0)
        for (size_t f = 0; f < spm->frames.size(); ++f) frame(static_cast<int>(f));
    return 0;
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

// Every .dat and .spm parsed. When System.dat names its tables, a .dat it does not name that
// does not parse is listed but not a failure (マジこい！'s TDM45.dat is a developer tool's memory dump).
int datcheck(const Game& game) {
    GameProfile profile = game.profile();
    auto named = [&](const std::string& file) {
        std::string base = lower(file.substr(file.find_last_of("/") + 1));
        return std::any_of(profile.tables.begin(), profile.tables.end(), [&](const std::string& t) { return lower(t) == base; });
    };
    int failures = 0, ignored = 0, tables = 0, sprites = 0;
    for (const auto& [arc_name, arc] : game.archives)
        for (const auto& e : arc->entries()) {
            std::string name = e.file_name();
            std::string ext = name.size() > 4 ? lower(name.substr(name.size() - 4)) : "";
            if (ext != ".dat" && ext != ".spm") continue;
            auto data = arc->read_entry(e);
            bool ok = ext == ".dat" ? DatTable::parse(data.data(), data.size()) != nullptr
                                    : SpmFile::parse(data.data(), data.size()) != nullptr;
            (ext == ".dat" ? tables : sprites)++;
            if (ok) continue;
            if (ext == ".dat" && !profile.tables.empty() && !named(name) && lower(name) != "system.dat") {
                printf("  %s/%s: not a table, and System.dat does not name it (ignored)\n", arc_name.c_str(), name.c_str());
                ++ignored;
            } else {
                printf("  %s/%s: cannot parse\n", arc_name.c_str(), name.c_str());
                ++failures;
            }
        }
    printf("%d tables, %d sprites, %d failed, %d ignored\n\n", tables, sprites, failures, ignored);
    dump_dat(game, "System.dat");
    return failures ? 2 : 0;
}

std::string join(const std::vector<std::string>& v) {
    std::string out;
    for (const auto& s : v) out += (out.empty() ? "" : ", ") + s;
    return out;
}

// What the player reads from the folder before anything runs (GameProfile).
int probe(const Game& game) {
    GameProfile p = game.profile();
    std::vector<std::string> archives;
    for (const auto& [name, arc] : game.archives) archives.push_back(name);
    printf("generation  %s (%s)\n", generation_name(p.generation), p.playable() ? "plays" : "does not play yet");
    printf("exe         %s\n", p.exe.c_str());
    printf("id          %s\n", p.id.c_str());
    printf("title       %s\n", p.title.c_str());
    if (p.generation == Generation::Majikoi || p.generation == Generation::MajikoiS ||
        p.generation == Generation::MajikoiA) {
        printf("version     %s\n", p.version.c_str());
        printf("screen      %dx%d\n", p.width, p.height);
        printf("font        %s\n", p.font.c_str());
        printf("boot        %s #%d\n", p.boot_script.c_str(), p.boot_function);
        const auto& l = p.layout;
        printf("window      %d,%d; text box %+d,%+d width %d; click wait %+d,%+d and %+d,%+d; face %+d,%+d\n", l.window_x,
               l.window_y, l.text_x, l.text_y, l.text_width, l.wait_anim_x, l.wait_anim_y, l.wait_icon_x, l.wait_icon_y,
               l.face_x, l.face_y);
        printf("bars        control x %d, system x %d, auto/skip x %d\n", l.control_bar_x, l.system_bar_x, l.mode_bar_x);
        printf("backdrop    colour %d,%d,%d x16 alpha %d x8, Interlace.png alpha %d x8\n", l.back_red, l.back_green,
               l.back_blue, l.back_alpha, l.interlace_alpha);
        printf("camera      zoom %d%%, eye %d, %d\n", p.camera.zoom, p.camera.eye_x, p.camera.eye_y);
        printf("tables      %s\n", join(p.tables).c_str());
        printf("sprites     %s\n", join(p.sprites).c_str());
        if (!p.archive_order.empty()) printf("order       %s\n", join(p.archive_order).c_str());
    }
    printf("archives    %s\n", join(archives).c_str());
    for (const auto& n : p.notes) printf("note: %s\n", n.c_str());
    return p.playable() && p.notes.empty() ? 0 : 2;
}

struct Use {
    int count = 0;
    std::string first;
    void add(const std::string& file) {
        if (count++ == 0) first = file;
    }
};

// Every script of Script.pac loaded as the VM loads it; opcodes past the known 60 and builtin ids
// without a name in opcodes.h (NEXAS_BUILTINS). With -a every builtin id is listed.
int opcheck(const Game& game, bool all) {
    GameProfile prof = game.profile();
    const PacArchive* scripts = game.archive(prof.script_archive.c_str());
    if (!scripts) {
        printf("no %s.pac\n", prof.script_archive.c_str());
        return 2;
    }
    std::map<uint32_t, Use> ops, builtins;
    int files = 0, failed = 0;
    size_t codes = 0;
    std::vector<const PacArchive*> script_arcs;
    if (prof.generation == Generation::MajikoiS || prof.generation == Generation::MajikoiA) {
        for (const auto& ov : prof.patch_archives)
            if (const PacArchive* a = game.archive(ov.c_str())) script_arcs.push_back(a);
    }
    script_arcs.push_back(scripts);
    std::set<std::string> seen_bins;
    auto is_known_op = [](uint32_t o, Generation g) {
        if (o <= op::JumpFwd38) return true;
        if (g == Generation::MajikoiA && (o == op::ShrUnsigned || o == op::ShrUnsignedVar || o == op::NoOp))
            return true;
        if (g == Generation::MajikoiS || g == Generation::MajikoiA)
            return o == op::IntToStr || o == op::ReturnValue || o == op::JumpAbs ||
                   o == op::JumpAbsIfZero || o == op::JumpAbsIfNonZero || o == op::StrToInt;
        return false;
    };
    for (const PacArchive* arc : script_arcs)
    for (const auto& e : arc->entries()) {
        std::string name = e.file_name();
        std::string low = lower(name);
        if (low.size() < 4 || low.substr(low.size() - 4) != ".bin" || !seen_bins.insert(low).second) continue;
        auto data = arc->read_entry(e);
        auto program = ScriptProgram::load(name, data.data(), data.size(), prof.generation, prof.engine_builtins);
        if (!program) {
            if (failed < 10) printf("  %s: cannot load (%zu bytes)\n", name.c_str(), data.size());
            ++failed;
            continue;
        }
        ++files;
        codes += program->ops.size();
        for (size_t i = 0; i < program->ops.size(); ++i) {
            uint32_t o = program->ops[i];
            if (!is_known_op(o, prof.generation)) ops[o].add(name);
            if (o == op::Call) builtins[program->operands[i] & 0xffff].add(name);
        }
    }
    printf("%d scripts, %zu codes, %d failed to load\n", files, codes, failed);
    Generation generation = prof.generation;
    if (generation != Generation::Majikoi)
        printf("note: builtin names are the Majikoi generation's; %s numbers its builtins differently\n", generation_name(generation));

    if (ops.empty())
        printf("opcodes: all known (%s)\n",
               generation == Generation::MajikoiS ? "0-59, 61-66"
               : generation == Generation::MajikoiA ? "0-59, 63, 65-68"
                                                    : "0-59");
    else {
        printf("opcodes: %zu unknown\n", ops.size());
        for (const auto& [o, u] : ops) printf("    op %u x%d (first in %s)\n", o, u.count, u.first.c_str());
    }

    int named = 0, named_calls = 0, unnamed_calls = 0;
    std::vector<std::pair<uint32_t, Use>> unnamed;
    for (const auto& [id, u] : builtins) {
        if (builtin::name(id)) {
            ++named;
            named_calls += u.count;
        } else {
            unnamed.push_back({id, u});
            unnamed_calls += u.count;
        }
    }
    std::stable_sort(unnamed.begin(), unnamed.end(), [](const auto& a, const auto& b) { return a.second.count > b.second.count; });
    printf("builtins: %zu ids, %d identified (%d calls), %zu not identified (%d calls)\n", builtins.size(), named,
           named_calls, unnamed.size(), unnamed_calls);
    if (all)
        for (const auto& [id, u] : builtins)
            printf("    0x%03x x%d %s (first in %s)\n", id, u.count, builtin::name(id) ? builtin::name(id) : "-", u.first.c_str());
    else
        for (const auto& [id, u] : unnamed) printf("    0x%03x x%d (first in %s)\n", id, u.count, u.first.c_str());
    return failed || !ops.empty() || !unnamed.empty() ? 2 : 0;
}

uint32_t u32(const std::vector<uint8_t>& b, size_t at) {
    return at + 4 <= b.size() ? b[at] | (b[at + 1] << 8) | (b[at + 2] << 16) | (static_cast<uint32_t>(b[at + 3]) << 24) : 0;
}

// The .exe's build date and its switch statements compiled to jump tables
// (cmp reg, N-1 / ja default / jmp [reg*4 + table]): the builtin dispatcher is the largest
// (まじこい.exe: 0x195 cases at 0x43d620), the VM's opcode switch has 60 (0x51FA10).
int exeinfo_file(const fs::path& exe_path, const std::string& label) {
    std::ifstream in(exe_path, std::ios::binary);
    std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    uint32_t pe = u32(b, 0x3c);
    if (b.size() < 0x40 || b[0] != 'M' || b[1] != 'Z' || pe + 24 > b.size() || memcmp(b.data() + pe, "PE\0\0", 4) != 0) {
        printf("%s: not a PE file\n", label.c_str());
        return 2;
    }
    uint16_t sections = b[pe + 6] | (b[pe + 7] << 8), optional = b[pe + 20] | (b[pe + 21] << 8);
    uint32_t image_base = u32(b, pe + 24 + 28);
    time_t stamp = static_cast<time_t>(u32(b, pe + 8));
    char date[32] = "?";
    if (tm* t = gmtime(&stamp)) strftime(date, sizeof(date), "%Y-%m-%d", t);
    printf("%s: %zu bytes, built %s, image base 0x%08x\n", label.c_str(), b.size(), date, image_base);

    struct Switch {
        uint32_t at, table;
        int cases;
    };
    std::vector<Switch> found;
    for (uint16_t s = 0; s < sections; ++s) {
        size_t h = pe + 24 + optional + s * 40;
        uint32_t va = u32(b, h + 12), raw_size = u32(b, h + 16), raw = u32(b, h + 20), flags = u32(b, h + 36);
        if (!(flags & 0x20000000) || raw + raw_size > b.size()) continue; // executable sections only
        for (size_t i = raw + 24; i + 7 <= raw + raw_size; ++i) {
            if (b[i] != 0xff || b[i + 1] != 0x24 || (b[i + 2] & 0xc7) != 0x85) continue;
            int reg = (b[i + 2] >> 3) & 7;
            for (size_t j = i - 1; j >= i - 24; --j) {
                int64_t limit = -1;
                if (reg == 0 && b[j] == 0x3d) limit = u32(b, j + 1);
                else if (b[j] == 0x81 && b[j + 1] == 0xf8 + reg) limit = u32(b, j + 2);
                else if (b[j] == 0x83 && b[j + 1] == 0xf8 + reg) limit = b[j + 2];
                if (limit < 0 || limit > 0x10000) continue;
                found.push_back({static_cast<uint32_t>(image_base + va + (j - raw)), u32(b, i + 3), static_cast<int>(limit + 1)});
                break;
            }
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const Switch& a, const Switch& c) { return a.cases > c.cases; });
    int shown = 0;
    printf("switches with 40 cases or more (largest first):\n");
    for (const auto& s : found) {
        if (s.cases < 40) break;
        printf("    0x%08x  %4d cases  table 0x%08x%s\n", s.at, s.cases, s.table,
               shown == 0 ? "  <- builtin dispatcher?" : (s.cases == 60 || s.cases == 67) ? "  <- VM opcodes?" : "");
        ++shown;
    }
    if (!shown) printf("    none\n");
    return 0;
}

int exeinfo(const Game& game) {
    GameProfile p = game.profile();
    if (p.exe.empty()) {
        printf("no .exe in the folder\n");
        return 2;
    }
    return exeinfo_file(u8path_of(game.dir) / u8path_of(p.exe), p.exe);
}

// Calls of one builtin id with their arguments as the script pushes them: numbers, "strings",
// ? for a value computed at run time (a variable, an expression). Then what the script does with
// the result: "-> var N" when the next op stores it, "-> if" when a jump tests it. For reading
// a builtin's meaning next to its handler in the exe.
constexpr uint32_t kEveryBuiltin = 0xFFFFFFFF; // "all": how many arguments each builtin gets
int calls(const Game& game, uint32_t id, int max) {
    GameProfile prof = game.profile();
    const PacArchive* scripts = game.archive(prof.script_archive.c_str());
    if (!scripts) {
        printf("no %s.pac\n", prof.script_archive.c_str());
        return 2;
    }
    std::vector<const PacArchive*> script_arcs;
    if (prof.generation == Generation::MajikoiS || prof.generation == Generation::MajikoiA) {
        for (const auto& ov : prof.patch_archives)
            if (const PacArchive* a = game.archive(ov.c_str())) script_arcs.push_back(a);
    }
    script_arcs.push_back(scripts);
    std::set<std::string> seen_bins;
    int shown = 0, total = 0;
    std::map<int, int> argcs;
    struct Use {
        std::map<int, int> argcs;
        std::set<int> strings; // arguments that are strings
    };
    std::map<uint32_t, Use> every;
    for (const PacArchive* arc : script_arcs)
    for (const auto& e : arc->entries()) {
        std::string name = e.file_name();
        std::string low = lower(name);
        if (low.size() < 4 || low.substr(low.size() - 4) != ".bin" || !seen_bins.insert(low).second) continue;
        auto data = arc->read_entry(e);
        auto program = ScriptProgram::load(name, data.data(), data.size(), prof.generation, prof.engine_builtins);
        if (!program) continue;
        std::vector<const ScriptProgram*> parts{program.get()}; // the script, then its own functions
        for (const auto& [_, own] : program->user_functions) parts.push_back(own.get());
        for (const ScriptProgram* p : parts) {
        struct Arg {
            bool known;
            int value;
            bool is_string;
        };
        std::vector<Arg> args;
        bool known = false;
        int r0 = 0, function = -1;
        for (size_t i = 0; i < p->ops.size(); ++i) {
            uint32_t o = p->ops[i];
            int v = static_cast<int>(p->operands[i]);
            switch (o) {
            case op::FuncStart: function = v; known = false; break;
            case op::LoadImm: r0 = v; known = true; break;
            case op::PushArg: args.push_back({known, r0, v == 1}); break;
            case op::Line: case op::Label: case op::SourceLine: case op::Push: break;
            case op::Call: {
                uint32_t call_id = static_cast<uint32_t>(v) & 0xffff;
                size_t argc = std::min(static_cast<size_t>(static_cast<uint32_t>(v) >> 16), args.size());
                if (id == kEveryBuiltin) {
                    Use& use = every[call_id];
                    ++use.argcs[static_cast<int>(argc)];
                    for (size_t a = 0; a < argc; ++a)
                        if (args[args.size() - argc + a].is_string) use.strings.insert(static_cast<int>(a));
                } else if (call_id == id) {
                    ++total;
                    ++argcs[static_cast<int>(argc)];
                    if (shown < max) {
                        std::string line;
                        for (size_t a = args.size() - argc; a < args.size(); ++a) {
                            const Arg& arg = args[a];
                            line += line.empty() ? "" : ", ";
                            line += !arg.known ? "?" : arg.is_string ? "\"" + p->str(arg.value) + "\"" : std::to_string(arg.value);
                        }
                        std::string use;
                        if (i + 1 < p->ops.size()) {
                            uint32_t next = p->ops[i + 1];
                            if (next == op::StoreVar) use = " -> var " + std::to_string(p->operands[i + 1]);
                            else if (next == op::JumpIfZero || next == op::JumpFwdIfZero || next == op::JumpFwd38IfZero ||
                                     next == op::JumpAbsIfZero || next == op::JumpAbsIfNonZero) use = " -> if";
                            else if (next == op::Push || next == op::Pop) use = " -> expression";
                        }
                        printf("%s #%d @%zu: (%s)%s\n", p->name.c_str(), function, i, line.c_str(), use.c_str());
                        ++shown;
                    }
                }
                args.resize(args.size() - argc);
                known = false;
                break;
            }
            default: known = false; break;
            }
        }
        }
    }
    if (id == kEveryBuiltin) {
        for (const auto& [builtin, use] : every) {
            printf("0x%03x", builtin);
            for (const auto& [argc, n] : use.argcs) printf(" %d x%d", argc, n);
            for (int a : use.strings) printf(" s%d", a);
            printf("\n");
        }
        return 0;
    }
    std::string counts;
    for (const auto& [argc, n] : argcs) counts += (counts.empty() ? "" : ", ") + std::to_string(argc) + " args x" + std::to_string(n);
    printf("0x%03x%s%s: %d calls (%s)\n", id, builtin::name(id) ? " " : "", builtin::name(id) ? builtin::name(id) : "", total, counts.c_str());
    return 0;
}

// A stretch of one script's code: index, opcode, operand, and for op 7 the builtin and argc,
// for op 5 with a string the string.
// file#uN: the script's own function N.
int code(const Game& game, const std::string& name_arg, int from, int count) {
    GameProfile prof = game.profile();
    const size_t hash = name_arg.find("#u");
    const std::string file = name_arg.substr(0, hash);
    std::optional<std::vector<uint8_t>> data;
    if (prof.generation == Generation::MajikoiS || prof.generation == Generation::MajikoiA) {
        std::string key = lower(file);
        for (const auto& ov : prof.patch_archives) {
            if (const PacArchive* a = game.archive(ov.c_str())) {
                for (const auto& e : a->entries())
                    if (lower(e.file_name()) == key) { data = a->read_entry(e); break; }
            }
            if (data) break;
        }
    }
    if (!data) data = game.find(file);
    auto program = data ? ScriptProgram::load(file, data->data(), data->size(), prof.generation, prof.engine_builtins) : nullptr;
    const ScriptProgram* p = program.get();
    if (p && hash != std::string::npos) {
        auto it = p->user_functions.find(static_cast<uint32_t>(std::stoul(name_arg.substr(hash + 2))));
        p = it != p->user_functions.end() ? it->second.get() : nullptr;
    }
    if (!p) {
        printf("%s: not a script\n", name_arg.c_str());
        return 2;
    }
    int r0 = 0;
    for (int i = std::max(0, from); i < std::min(from + count, static_cast<int>(p->ops.size())); ++i) {
        uint32_t o = p->ops[i];
        uint32_t v = p->operands[i];
        printf("%6d  %2u %-10d", i, o, static_cast<int>(v));
        if (o == op::Call) {
            const char* name = builtin::name(v & 0xffff);
            printf("  call 0x%03x/%u %s", v & 0xffff, v >> 16, name ? name : "");
        } else if (o == op::PushArg && v == 1) {
            printf("  \"%s\"", p->str(r0).c_str());
        } else if (o == op::FuncStart) {
            printf("  function %d", static_cast<int>(v));
        }
        if (o == op::LoadImm) r0 = static_cast<int>(v);
        printf("\n");
    }
    return 0;
}

// A movie of the Movie folder (or an archive entry with from_entry=true) decoded to its end:
// size, frames, decoding speed, its sound; with an out folder, frame `at` saved there as a BMP.
int movie(const Game& game, const std::string& file, int at, const std::string& out, bool from_entry = false) {
    auto t0 = std::chrono::steady_clock::now();
    std::unique_ptr<Movie> m;
    std::string label;
    if (from_entry) {
        label = file;
        auto data = game.find(file);
        if (!data) {
            printf("%s: archive entry not found\n", file.c_str());
            return 2;
        }
        m = Movie::open_memory(std::move(*data), file);
    } else {
        label = u8str(u8path_of(game.dir) / "Movie" / u8path_of(file));
        m = Movie::open(label);
    }
    if (!m) {
        printf("%s: cannot open\n", label.c_str());
        return 2;
    }
    auto t1 = std::chrono::steady_clock::now();
    const auto& w = m->wave();
    int rate = w.size() >= 44 ? w[24] | (w[25] << 8) | (w[26] << 16) : 0, ch = w.size() >= 44 ? w[22] : 0;
    double audio_s = rate && ch ? (w.size() - 44) / 2.0 / ch / rate : 0;
    printf("%s: %dx%d, %.3f fps; sound %d Hz x %d, %.1f s (opened and sound decoded in %lld ms)\n", file.c_str(),
           m->width(), m->height(), m->frame_rate(), rate, ch, audio_s,
           static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count()));
    int frames = 0;
    int64_t late = 0; // a film the system decodes may need a moment more, or keep a picture longer
    while (true) {
        int64_t ms = static_cast<int64_t>((frames + 0.5) * 1000 / m->frame_rate()) + late;
        if (!m->advance(ms)) {
            if (m->ended()) break;
            ++late;
            continue;
        }
        ++frames;
        if (frames == at && !out.empty()) {
            std::error_code ec;
            fs::create_directories(u8path_of(out), ec);
            int W = m->width(), H = m->height();
            std::vector<uint8_t> bmp(54 + static_cast<size_t>(W) * H * 4, 0);
            auto put = [&](size_t o, uint32_t v) { for (int i = 0; i < 4; ++i) bmp[o + i] = static_cast<uint8_t>(v >> (8 * i)); };
            bmp[0] = 'B'; bmp[1] = 'M'; put(2, static_cast<uint32_t>(bmp.size())); put(10, 54); put(14, 40);
            put(18, static_cast<uint32_t>(W)); put(22, static_cast<uint32_t>(-H)); bmp[26] = 1; bmp[28] = 32;
            std::memcpy(bmp.data() + 54, m->bgra().data(), m->bgra().size());
            std::ofstream(u8path_of(out) / ("frame" + std::to_string(at) + ".bmp"), std::ios::binary)
                .write(reinterpret_cast<const char*>(bmp.data()), static_cast<std::streamsize>(bmp.size()));
        }
    }
    auto t2 = std::chrono::steady_clock::now();
    double secs = std::chrono::duration<double>(t2 - t1).count();
    printf("%d frames (%.1f s of video) decoded in %.1f s: %.0f frames a second\n", frames, frames / m->frame_rate(), secs,
           frames / std::max(secs, 0.001));
    return frames > 0 ? 0 : 2;
}

// The sweep's units: every function with message lines (0x159) that is not a subroutine (0x16c
// target), with its Event.dat title when it is a story event. Tab-separated: file, function,
// messages, title.
int scenes(const Game& game) {
    GameProfile prof = game.profile();
    const PacArchive* scripts = game.archive(prof.script_archive.c_str());
    if (!scripts) {
        printf("no %s.pac\n", prof.script_archive.c_str());
        return 2;
    }
    uint32_t msg_id = prof.generation == Generation::Aozora ? 0x0a4u
                    : prof.generation == Generation::Parfait ? 0x04du
                    : prof.generation == Generation::MajikoiS ? 0x05du
                    : prof.generation == Generation::MajikoiA ? 0x065u : builtin::Message;
    std::map<std::pair<std::string, int>, std::string> titles;
    if (prof.generation == Generation::Parfait) {
        if (auto data = game.find("EventInfo.dat")) {
            using K = DatTable::FixedKind;
            using F = DatTable::FixedField;
            auto t = DatTable::parse_fixed(data->data(), data->size(), 224,
                {F{K::SjisFixed, 32, 64, 0}, F{K::SjisFixed, 96, 64, 0}});
            if (t) for (int r = 0; r < t->count(); ++r) titles[{lower(t->get_str(r, 1)), 0}] = t->get_str(r, 0);
        }
    } else if (auto data = game.find("Event.dat")) {
        if (prof.generation == Generation::Aozora) {
            using K = DatTable::FixedKind;
            using F = DatTable::FixedField;
            auto t = DatTable::parse_fixed(data->data(), data->size(), 0x18c,
                {F{K::SjisFixed, 4, 64, 0}, F{K::SjisFixed, 324, 32, 0}, F{K::Int32, 356, 4, 0}});
            if (t) for (int r = 0; r < t->count(); ++r) titles[{lower(t->get_str(r, 1)), t->get_int(r, 2)}] = t->get_str(r, 0);
        } else if (auto t = DatTable::parse(data->data(), data->size()); t && t->columns() > 5 && t->is_string(4) && !t->is_string(5)) {
            for (int r = 0; r < t->count(); ++r) titles[{lower(t->get_str(r, 4)), t->get_int(r, 5)}] = t->get_str(r, 2);
        }
    }
    int count = 0;
    std::set<std::string> seen_bins;
    std::vector<const PacArchive*> script_arcs;
    if (prof.generation == Generation::MajikoiS || prof.generation == Generation::MajikoiA) {
        for (const auto& ov : prof.patch_archives)
            if (const PacArchive* a = game.archive(ov.c_str())) script_arcs.push_back(a);
    } else {
        for (const char* ov : {"Update", "Reorder", "Reorder2"})
            if (const PacArchive* a = game.archive(ov)) script_arcs.push_back(a);
    }
    script_arcs.push_back(scripts);
    for (const PacArchive* arc : script_arcs)
    for (const auto& e : arc->entries()) {
        std::string name = e.file_name();
        std::string low = lower(name);
        if (low.size() < 4 || low.substr(low.size() - 4) != ".bin" || !seen_bins.insert(low).second) continue;
        auto data = arc->read_entry(e);
        auto program = ScriptProgram::load(name, data.data(), data.size(), prof.generation, prof.engine_builtins);
        if (!program) continue;
        const auto& starts = program->function_starts;
        for (size_t f = 0; f < starts.size(); ++f) {
            int number = static_cast<int>(program->operands[starts[f]]);
            if (program->local_call_targets.count(number)) continue;
            size_t end = f + 1 < starts.size() ? starts[f + 1] : program->ops.size();
            int messages = 0;
            for (size_t i = starts[f]; i < end; ++i)
                if (program->ops[i] == op::Call && (program->operands[i] & 0xffff) == msg_id) ++messages;
            if (!messages) continue;
            auto title = titles.find({lower(name), number});
            printf("%s\t%d\t%d\t%s\n", name.c_str(), number, messages, title == titles.end() ? "" : title->second.c_str());
            ++count;
        }
    }
    fprintf(stderr, "%d scenes\n", count);
    return count ? 0 : 2;
}

} // namespace

int nmvcheck(const Game& game, const std::vector<std::string>& args) {
    const PacArchive* eff = game.archive("Effect");
    if (!eff) {
        fprintf(stderr, "no Effect.pac\n");
        return 2;
    }
    bool stream = args.size() > 3 && args[3] == "--stream";
    int max_per_file = (stream && args.size() > 4) ? std::stoi(args[4]) : 0;
#ifdef _WIN32
    if (stream) _setmode(_fileno(stdout), _O_BINARY);
#endif
    auto t0 = std::chrono::steady_clock::now();
    int files = 0, failed_files = 0;
    int total_frames = 0, failed_frames = 0;
    std::map<std::pair<int, int>, int> variants;

    for (const auto& e : eff->entries()) {
        std::string name = e.file_name();
        std::string low = lower(name);
        if (low.size() < 4 || low.substr(low.size() - 4) != ".nmv") continue;
        ++files;
        auto raw = eff->read_entry(e);
        auto nmv = NmvFile::parse(std::move(raw));
        if (!nmv) {
            ++failed_files;
            if (!stream) fprintf(stderr, "PARSE FAIL: %s\n", name.c_str());
            continue;
        }
        ++variants[{nmv->flag, nmv->bpp}];
        int count = static_cast<int>(nmv->frames.size());
        int limit = (max_per_file > 0 && count > max_per_file) ? max_per_file : count;
        std::vector<uint8_t> bgra;
        for (int fi = 0; fi < limit; ++fi) {
            ++total_frames;
            if (!nmv->decode_frame(fi, bgra)) {
                ++failed_frames;
                if (!stream) fprintf(stderr, "DECODE FAIL: %s frame %d\n", name.c_str(), fi);
                continue;
            }
            if (stream) {
                uint32_t nlen = static_cast<uint32_t>(name.size());
                uint32_t flag_bpp = (static_cast<uint32_t>(nmv->flag) << 16) | static_cast<uint32_t>(nmv->bpp);
                uint32_t w = static_cast<uint32_t>(nmv->width);
                uint32_t h = static_cast<uint32_t>(nmv->height);
                uint32_t idx = static_cast<uint32_t>(fi);
                const NmvFrame& fr = nmv->frames[fi];
                uint32_t psize = fr.size;
                uint32_t bsize = static_cast<uint32_t>(bgra.size());
                fwrite(&nlen, 4, 1, stdout);
                fwrite(name.data(), 1, nlen, stdout);
                fwrite(&flag_bpp, 4, 1, stdout);
                fwrite(&w, 4, 1, stdout);
                fwrite(&h, 4, 1, stdout);
                fwrite(&idx, 4, 1, stdout);
                fwrite(&psize, 4, 1, stdout);
                fwrite(nmv->data.data() + fr.offset, 1, psize, stdout);
                fwrite(&bsize, 4, 1, stdout);
                fwrite(bgra.data(), 1, bsize, stdout);
            }
        }
    }
    if (stream) {
        uint32_t zero = 0;
        fwrite(&zero, 4, 1, stdout);
        fflush(stdout);
        return (failed_files || failed_frames) ? 2 : 0;
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    printf("nmvcheck: %d files (%d failed), %d frames (%d failed) in %lld ms\n",
           files, failed_files, total_frames, failed_frames, static_cast<long long>(ms));
    for (const auto& [k, v] : variants)
        printf("  (flag=%d, bpp=%d): %d files\n", k.first, k.second, v);
    return (failed_files || failed_frames) ? 2 : 0;
}

static int voicecheck(const std::string& dir, const std::string& part) {
    Engine eng;
    if (!eng.open(dir, "", part)) {
        printf("cannot open engine in %s\n", dir.c_str());
        return 2;
    }
    Settings settings;
    settings.set_profile_defaults(eng.profile());

    std::map<int, std::vector<std::string>> by_switch;
    if (eng.profile().generation == Generation::Parfait) {
        // Parfait (0x427080:764): char_id 1..10 -> sw = char_id - 1 (ConfigMenu rows 0x102..0x10b, [0xe9a640..0xe9a664]).
        static const char* const kParfaitVoiceChars[10] = {
            "由飛", "玲愛", "明日香", "かすり", "恵麻", "里伽子", "瑞奈", "板橋", "男性サブ", "女性サブ"};
        for (int char_id = 1; char_id <= 10; ++char_id)
            by_switch[char_id - 1].push_back(kParfaitVoiceChars[char_id - 1]);
    } else {
        auto chars = eng.load_table("Char.dat");
        if (!chars || chars->columns() < 3 || chars->is_string(2)) {
            printf("cannot read Char.dat voice switches\n");
            return 2;
        }
        for (int c = 0; c < chars->count(); ++c) {
            int sw = chars->get_int(c, 2);
            if (sw < 0) continue;
            std::string name = (chars->columns() >= 1 && chars->is_string(0)) ? chars->get_str(c, 0) : "";
            if (name.empty()) name = "#" + std::to_string(c);
            by_switch[sw].push_back(std::move(name));
        }
    }
    if (by_switch.empty()) {
        printf("no character voice switches found\n");
        return 2;
    }
    int off = 0;
    for (const auto& [sw, names] : by_switch) {
        bool on = settings.voice_switch_on(eng.profile(), sw);
        if (!on) ++off;
        std::string joined;
        for (size_t i = 0; i < names.size(); ++i) {
            if (i > 0) joined += ", ";
            joined += names[i];
        }
        printf("  switch %d: %s (%s)\n", sw, on ? "on" : "OFF", joined.c_str());
    }
    printf("switches used %zu, off by default %d\n", by_switch.size(), off);
    return off > 0 ? 2 : 0;
}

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
    std::string part_arg;
    for (size_t i = 1; i < args.size();) {
        if (args[i] == "--part" && i + 1 < args.size()) {
            part_arg = args[i + 1];
            args.erase(args.begin() + static_cast<std::ptrdiff_t>(i),
                       args.begin() + static_cast<std::ptrdiff_t>(i + 2));
        } else {
            ++i;
        }
    }
    if (args.size() < 3) {
        fprintf(stderr, "usage: nexas_tools probe|parts|arccheck|oggcheck|datcheck|voicecheck|support|opcheck [-a]|exeinfo|scenes <game> [--part <part>]\n"
                        "       nexas_tools dat <game> <file.dat> [--part <part>]  |  nexas_tools spm <game> <file.spm> [anim]\n"
                        "       nexas_tools extract <game> <file> <out folder>\n"
                        "       nexas_tools calls <game> <id hex|all> [n] [--part <part>]  |  nexas_tools code <game> <file> <from> [count] [--part <part>]\n");
        return 1;
    }
    const std::string& cmd = args[1];
    if (cmd == "parts") {
        auto parts = GameProfile::list_parts(args[2]);
        for (const auto& pt : parts)
            printf("%s\t%s\t%s\t%s\t%s\t%s\n", pt.id.c_str(), pt.title.c_str(), pt.exe.c_str(),
                   pt.system_archive.c_str(), generation_name(pt.generation), pt.playable ? "plays" : "does not play yet");
        return parts.empty() ? 2 : 0;
    }
    if (cmd == "exeinfo" && fs::is_regular_file(u8path_of(args[2])))
        return exeinfo_file(u8path_of(args[2]), u8str(u8path_of(args[2]).filename()));
    if ((cmd == "probe" || cmd == "voicecheck") && part_arg.empty()) {
        auto parts = GameProfile::list_parts(args[2]);
        if (parts.size() > 1) {
            int rc = 0;
            for (size_t i = 0; i < parts.size(); ++i) {
                if (i > 0) printf("\n");
                printf("=== part %zu/%zu: %s (%s.pac) ===\n", i + 1, parts.size(), parts[i].id.c_str(),
                       parts[i].system_archive.c_str());
                if (cmd == "voicecheck") {
                    if (voicecheck(args[2], parts[i].system_archive) != 0) rc = 2;
                    continue;
                }
                Game pg;
                if (!pg.open(args[2], parts[i].system_archive)) {
                    rc = 2;
                    continue;
                }
                if (probe(pg) != 0) rc = 2;
            }
            return rc;
        }
    }
    if (cmd == "voicecheck") return voicecheck(args[2], part_arg);
    Game game;
    if (!game.open(args[2], part_arg)) {
        printf("no .pac archives in %s\n", args[2].c_str());
        return 2;
    }
    if (cmd == "probe") return probe(game);
    if (cmd == "opcheck") return opcheck(game, args.size() > 3 && args[3] == "-a");
    if (cmd == "exeinfo") return exeinfo(game);
    if (cmd == "scenes") return scenes(game);
    if (cmd == "movie" && args.size() > 3) {
        if (args[3] == "--entry" && args.size() > 4)
            return movie(game, args[4], args.size() > 5 ? std::stoi(args[5]) : 0, args.size() > 6 ? args[6] : "", true);
        return movie(game, args[3], args.size() > 4 ? std::stoi(args[4]) : 0, args.size() > 5 ? args[5] : "", false);
    }
    if (cmd == "code" && args.size() > 4) return code(game, args[3], std::stoi(args[4]), args.size() > 5 ? std::stoi(args[5]) : 40);
    if (cmd == "calls" && args.size() > 3)
        return calls(game, args[3] == "all" ? kEveryBuiltin : static_cast<uint32_t>(std::stoul(args[3], nullptr, 16)), args.size() > 4 ? std::stoi(args[4]) : 20);
    if (cmd == "arccheck") return arccheck(game);
    if (cmd == "oggcheck") return oggcheck(game);
    if (cmd == "nmvcheck") return nmvcheck(game, args);
    if (cmd == "list") return list(game, args.size() > 3 ? args[3] : "");
    if (cmd == "datcheck") return datcheck(game);
    if (cmd == "support") { // what the player checks when the game opens (support_check.h)
        auto t0 = std::chrono::steady_clock::now();
        Json r = check_support(game.dir, nullptr, part_arg);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        printf("%s\n%lld ms\n", r.dump().c_str(), static_cast<long long>(ms));
        return r["Issues"].as_int() > 0 ? 2 : 0;
    }
    if (cmd == "resolve" && args.size() > 3) {
        Engine eng;
        if (!eng.open(args[2], "", part_arg)) {
            printf("cannot open engine in %s\n", args[2].c_str());
            return 2;
        }
        int missing = 0;
        for (size_t i = 3; i < args.size(); ++i) {
            AssetRef ref = eng.find(args[i], {"Config", "System", "Script", "Visual", "Voice", "Stand", "Face", "Bgm", "Se", "Effect", "Thumbnail"});
            if (!ref.valid()) {
                printf("%s -> (not found)\n", args[i].c_str());
                ++missing;
            } else {
                auto data = eng.read_file(ref.archive, ref.file);
                printf("%s -> %s (%zu bytes)\n", args[i].c_str(), ref.archive.c_str(), data ? data->size() : 0u);
            }
        }
        return missing ? 2 : 0;
    }
    if (cmd == "dat" && args.size() > 3) return dump_dat(game, args[3]);
    if (cmd == "spm" && args.size() > 3) return dump_spm(game, args[3], args.size() > 4 ? std::stoi(args[4]) : -1);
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
