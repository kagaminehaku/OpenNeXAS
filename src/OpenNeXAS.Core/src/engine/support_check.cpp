#include "support_check.h"

#include "baldr_battle.h"
#include "baldr_dive1.h"
#include "force.h"
#include "formats.h"
#include "fossette.h"
#include "opcodes.h"
#include "pac_archive.h"
#include "profile.h"
#include "script_program.h"
#include "script_vm.h"
#include "text.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <set>

namespace nexas {
namespace {

#include "vm_cases.inc"

namespace fs = std::filesystem;

// Bump when what the check looks at changes, so saved results are made again.
constexpr int CheckVersion = 8;

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

fs::path u8(const std::string& s) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(s.begin(), s.end()));
#else
    return fs::u8path(s);
#endif
}

std::string utf8(const fs::path& p) {
#if defined(__cpp_char8_t)
    auto s = p.u8string();
    return std::string(s.begin(), s.end());
#else
    return p.u8string();
#endif
}

template <size_t N> std::set<uint32_t> to_set(const uint32_t (&a)[N]) {
    std::set<uint32_t> s;
    for (size_t i = 0; i < N; ++i)
        if (a[i] != 0xffffffffu) s.insert(a[i]);
    return s;
}

const std::set<uint32_t>& vm_cases(Generation g) {
    static const std::set<uint32_t> majikoi = to_set(kMajikoiCases), aozora = to_set(kAozoraCases),
                                    parfait = to_set(kParfaitCases),
                                    majikoi_a = to_set(kMajikoiACases), none;
    static const std::set<uint32_t> majikoi_s = [] {
        std::set<uint32_t> s = to_set(kMajikoiSCases), known = to_set(kBaldrCases);
        known.insert(std::begin(GameProfile::SakahariOnly), std::end(GameProfile::SakahariOnly));
        for (uint32_t id = 0; id < 429; ++id)
            if (known.count(zero_extreme_to_majikoi(id)) && zero_extreme_to_majikoi(id) != 0) s.insert(id);
        return s;
    }();
    switch (g) {
    case Generation::Majikoi: return majikoi;
    case Generation::Aozora: return aozora;
    case Generation::Parfait: return parfait;
    case Generation::MajikoiS: return majikoi_s;
    case Generation::MajikoiA: return majikoi_a;
    default: return none;
    }
}

// The @ codes MessageText::parse (scene.cpp) knows; keep in step with its switch.
constexpr const char* KnownTextCodes = "vVbnswthHkaecldofmigrp@";

// Codes the parser takes but does not do as the generation's exe does, with why
// (docs/engine-notes.md). None at present: the Majikoi generation's @c / @l / @p / @t / @f / @r
// follow 0x469ca0 (MessageText::exe_codes); the older generations' exes are not read yet, so their
// codes are not judged here.
const char* approximate_note(Generation, char) { return nullptr; }

// The tables the player reads and their columns in まじこい！, the game it was written against.
const std::map<std::string, int>& majikoi_shapes() {
    static const std::map<std::string, int> m = {
        {"bgm.dat", 4},       {"button.dat", 7},      {"cgmode.dat", 32},    {"char.dat", 11},
        {"event.dat", 15},    {"eventtype.dat", 4},   {"fontcolor.dat", 4},  {"musicmode.dat", 1},
        {"replaymode.dat", 1}, {"stand.dat", 5},      {"standpos.dat", 3},   {"visual.dat", 12},
    };
    return m;
}

struct Use {
    int count = 0;
    std::string first;
    void add(const std::string& where) {
        if (count++ == 0) first = where;
    }
};

std::string hex(uint32_t v) {
    char b[16];
    snprintf(b, sizeof b, "0x%03x", v);
    return b;
}

// DATA: the single editions of Majikoi A also hold scripts from their making (A-3: 50), some in yet another numbering, that
// nothing starts. The ones the game uses: System.dat's and Event.dat's, and from those on every script a string names,
// whole or without ".bin" (the scenes put "G1_0820_1" and ".bin" together).
std::set<std::string> scripts_in_use(const PacArchive& scripts, const GameProfile& profile,
                                     const std::optional<std::vector<uint8_t>>& events) {
    std::map<std::string, std::set<std::string>> names; // script -> the strings that may name another
    auto add = [](const ScriptProgram& p, std::set<std::string>& to) {
        for (const auto& s : p.strings)
            if (!s.empty() && s.size() < 64) to.insert(lower(s));
    };
    for (const auto& entry : scripts.entries()) {
        const std::string name = lower(entry.file_name());
        auto data = scripts.read_entry(entry);
        auto& to = names[name];
        if (auto program = ScriptProgram::load(name, data.data(), data.size(), profile.generation, profile.engine_builtins)) {
            add(*program, to);
            for (const auto& [_, sub] : program->user_functions) add(*sub, to);
        }
    }
    std::vector<std::string> open = {lower(profile.boot_script), "__global.bin"};
    for (const auto& s : profile.texts) open.push_back(lower(s));
    if (events)
        if (auto table = DatTable::parse(events->data(), events->size()))
            for (int c = 0; c < table->columns(); ++c)
                for (int r = 0; table->is_string(c) && r < table->count(); ++r) open.push_back(lower(table->get_str(r, c)));
    std::set<std::string> used;
    while (!open.empty()) {
        std::string name = std::move(open.back());
        open.pop_back();
        auto it = names.find(name);
        if (it == names.end()) it = names.find(name + ".bin");
        if (it == names.end() || !used.insert(it->first).second) continue;
        open.insert(open.end(), it->second.begin(), it->second.end());
    }
    return used;
}

} // namespace

std::string support_check_key(const std::string& game_dir, const std::string& part) {
    std::string key = "v" + std::to_string(CheckVersion);
    if (!part.empty()) key += ";part=" + lower(part);
    for (Generation g : {Generation::Majikoi, Generation::Aozora, Generation::Parfait, Generation::MajikoiS, Generation::MajikoiA}) {
        uint32_t h = 2166136261u; // FNV-1a over the case ids
        for (uint32_t id : vm_cases(g)) h = (h ^ id) * 16777619u;
        key += ";" + std::to_string(h);
    }
    uint32_t baldr_hash = 2166136261u;
    for (uint32_t id : kBaldrCases) baldr_hash = (baldr_hash ^ id) * 16777619u;
    key += ";" + std::to_string(baldr_hash);
    std::vector<std::string> pacs;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(u8(game_dir), ec)) {
        if (!e.is_regular_file(ec) || lower(utf8(e.path().extension())) != ".pac") continue;
        auto size = static_cast<unsigned long long>(e.file_size(ec));
        auto time = static_cast<long long>(e.last_write_time(ec).time_since_epoch().count());
        pacs.push_back(lower(utf8(e.path().filename())) + ":" + std::to_string(size) + ":" + std::to_string(time));
    }
    std::sort(pacs.begin(), pacs.end());
    for (const auto& p : pacs) key += ";" + p;
    return key;
}

Json check_support(const std::string& game_dir, const std::atomic<bool>* cancel, const std::string& part) {
    auto cancelled = [&] { return cancel && cancel->load(); };
    std::string sys_arc = GameProfile::resolve_part_archive(game_dir, part);
    if (sys_arc == "__invalid_part__") return Json();

    std::map<std::string, std::unique_ptr<PacArchive>> archives;
    std::error_code ec;
    const auto copy = GameProfile::copy_archives(game_dir, sys_arc);
    if (!copy.empty()) sys_arc.clear();
    for (const auto& [name, path] : copy)
        if (auto pac = PacArchive::open(path)) archives[name] = std::move(pac);
    for (const auto& e : fs::directory_iterator(u8(game_dir), ec)) {
        if (!copy.empty() || !e.is_regular_file(ec) || lower(utf8(e.path().extension())) != ".pac") continue;
        if (auto pac = PacArchive::open(utf8(e.path()))) archives[lower(utf8(e.path().stem()))] = std::move(pac);
    }
    auto find_in = [&](const std::string& name, const std::vector<std::string>& order) -> std::optional<std::vector<uint8_t>> {
        std::string want = lower(name);
        if (!order.empty()) {
            for (const auto& arc_name : order) {
                auto it = archives.find(lower(arc_name));
                if (it == archives.end()) continue;
                for (const auto& entry : it->second->entries())
                    if (lower(entry.file_name()) == want) return it->second->read_entry(entry);
            }
            return std::nullopt;
        }
        for (const auto& [_, pac] : archives)
            for (const auto& entry : pac->entries())
                if (lower(entry.file_name()) == want) return pac->read_entry(entry);
        return std::nullopt;
    };
    std::vector<std::string> names;
    for (const auto& [n, _] : archives) names.push_back(n);
    std::vector<std::string> part_seed;
    if (!sys_arc.empty()) {
        for (const auto& [n, _] : archives)
            if (n == "update" || (n.size() > 6 && n.rfind("update", 0) == 0)) part_seed.push_back(n);
        part_seed.push_back(sys_arc);
    }
    GameProfile profile = GameProfile::detect(
        game_dir, [&](const std::string& n) { return find_in(n, part_seed); },
        sys_arc.empty() ? names : std::vector<std::string>{sys_arc}, sys_arc);
    if (!sys_arc.empty()) {
        std::set<std::string> allowed = {lower(sys_arc)};
        for (const auto& a : profile.archive_order) allowed.insert(lower(a));
        for (auto it = archives.begin(); it != archives.end();) {
            if (!allowed.count(it->first)) it = archives.erase(it);
            else ++it;
        }
    }

    Json report = Json::object();
    report["Generation"] = generation_name(profile.generation);
    int issues = 0;

    // Scripts: opcodes, builtins and the @ codes of their strings.
    std::map<uint32_t, Use> ops, builtins;
    std::map<char, Use> unknown_codes, approximate_codes;
    int scripts = 0, unreadable = 0, calls = 0, codes = 0;
    static const auto baldr_cases = to_set(kBaldrCases);
    const auto& cases = profile.uses_baldr_steam_builtins() ? baldr_cases : vm_cases(profile.generation);
    std::set<uint32_t> known_2009;
    if (profile.baldr_2009) {
        known_2009.insert(baldr_cases.begin(), baldr_cases.end());
        known_2009.insert(std::begin(kBaldr2009Builtins), std::end(kBaldr2009Builtins));
    }
    if (profile.has_baldr_battle()) {
        known_2009.insert(std::begin(kBaldrBattleBuiltins), std::end(kBaldrBattleBuiltins));
        known_2009.insert(std::begin(kBaldrGearBuiltins), std::end(kBaldrGearBuiltins));
        if (!profile.is_baldr_dive1()) known_2009.insert(std::begin(kBaldrBattleBuiltins2), std::end(kBaldrBattleBuiltins2));
    }
    if (profile.is_sakahari()) known_2009 = cases;
    if (profile.is_sakahari() || profile.is_read_as_dive2()) {
        known_2009.insert(std::begin(GameProfile::SakahariOnly), std::end(GameProfile::SakahariOnly));
    }
    if (profile.is_fossette()) {
        known_2009 = vm_cases(Generation::Aozora);
        known_2009.insert({0x852, 0x853, 0x854, 0x879, 0x8a8, 0x8b7, 0x8ca, 0x8cb, 0x8e0, 0x8e1}); // script_vm_fossette.cpp
    }
    if (profile.is_force()) known_2009.insert({force::LocalGet, force::LocalSet});
    if (profile.is_force()) // script_vm_force.cpp
        for (uint32_t id = 0; id < GameProfile::ForceBuiltins; ++id) known_2009.insert(id);
    if (profile.is_platinum()) // script_vm_platinum.cpp: all its engine has
        for (uint32_t id = 0; id < GameProfile::PlatinumBuiltins; ++id) known_2009.insert(id);
    const auto& known_builtins = known_2009.empty() ? cases : known_2009;
    const std::string known = KnownTextCodes;
    if (auto it = archives.find(lower(profile.script_archive)); it != archives.end()) {
        const std::set<std::string> used =
            profile.is_single_edition() ? scripts_in_use(*it->second, profile, find_in("Event.dat", {})) : std::set<std::string>{};
        // A patch's copy is the one that runs (Engine::find): it has to load too. Its codes are not judged, translations
        // hold a plain @ now and then.
        for (const auto& patch : profile.patch_archives) {
            auto p = archives.find(lower(patch));
            if (p == archives.end()) continue;
            for (const auto& entry : p->second->entries()) {
                if (cancelled()) return Json();
                const std::string name = lower(entry.file_name());
                if (name.size() < 4 || name.substr(name.size() - 4) != ".bin" || (!used.empty() && !used.count(name))) continue;
                auto data = p->second->read_entry(entry);
                if (!ScriptProgram::load(name, data.data(), data.size(), profile.generation, profile.engine_builtins)) ++unreadable;
            }
        }
        for (const auto& entry : it->second->entries()) {
            if (cancelled()) return Json();
            std::string name = entry.file_name();
            if (name.size() < 4 || lower(name.substr(name.size() - 4)) != ".bin") continue;
            if (!used.empty() && !used.count(lower(name))) continue;
            auto data = it->second->read_entry(entry);
            auto program = ScriptProgram::load(name, data.data(), data.size(), profile.generation, profile.engine_builtins);
            if (!program) {
                ++unreadable;
                continue;
            }
            ++scripts;
            auto count_codes = [&](const ScriptProgram& p) {
                for (size_t i = 0; i < p.ops.size(); ++i) {
                    uint32_t o = p.ops[i];
                    bool known_op = o <= op::JumpFwd38 ||
                                    ((profile.generation == Generation::MajikoiS || profile.generation == Generation::MajikoiA ||
                                     profile.is_baldr_divex()) &&
                                     (o == op::IntToStr || o == op::ReturnValue || o == op::JumpAbs ||
                                      o == op::JumpAbsIfZero || o == op::JumpAbsIfNonZero || o == op::StrToInt)) ||
                                    (profile.generation == Generation::MajikoiA &&
                                     (o == op::ShrUnsigned || o == op::ShrUnsignedVar || o == op::NoOp));
                    if (!known_op) ops[o].add(name);
                    else if (o == op::Call) {
                        ++calls;
                        uint32_t bid = p.operands[i] & 0xffffu;
                        bool is_user_fn = (profile.generation == Generation::MajikoiS || profile.generation == Generation::MajikoiA ||
                                     profile.is_baldr_divex()) &&
                                          (bid & 0x8000u) != 0;
                        if (!is_user_fn && !known_builtins.count(bid)) builtins[bid].add(name);
                    }
                }
            };
            count_codes(*program);
            for (const auto& [_, sub] : program->user_functions) count_codes(*sub);
            for (const auto& s : program->strings)
                for (size_t k = 0; k + 1 < s.size(); ++k) {
                    if (s[k] != '@') continue;
                    char c = s[k + 1];
                    if (c == '@') { ++k; continue; }
                    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) continue;
                    ++codes;
                    if (known.find(c) == std::string::npos) unknown_codes[c].add(name);
                    else if (approximate_note(profile.generation, c)) approximate_codes[c].add(name);
                    // As in MessageText::parse, both delimiters belong to @r<base>@<reading>@.
                    // Dive1 0x5e408e: scan to '@' at 0x5e4108 and 0x5e41dd, advance at 0x5e4245.
                    if (c == 'r' && profile.is_force()) {
                        const auto mid = s.find('@', k + 2), end = mid == std::string::npos ? mid : s.find('@', mid + 1);
                        if (end != std::string::npos) k = end;
                    }
                    if (c == 'r' && profile.generation != Generation::Parfait) {
                        const auto mid = s.find('@', k + 2);
                        if (mid != std::string::npos) {
                            const auto end = s.find('@', mid + 1);
                            if (end != std::string::npos) k = end;
                        }
                    }
                }
        }
    }
    report["Scripts"] = scripts;
    report["UnreadableScripts"] = unreadable;
    report["BuiltinCalls"] = calls;
    report["TextCodes"] = codes;
    issues += unreadable;
    auto uses = [](const auto& m, auto key_of) {
        Json a = Json::array();
        for (const auto& [k, u] : m) {
            Json j = Json::object();
            key_of(j, k);
            j["Count"] = u.count;
            j["First"] = u.first;
            a.push_back(j);
        }
        return a;
    };
    report["UnknownOps"] = uses(ops, [](Json& j, uint32_t o) { j["Op"] = static_cast<int>(o); });
    report["UnhandledBuiltins"] = uses(builtins, [](Json& j, uint32_t id) { j["Id"] = hex(id); });
    report["UnknownTextCodes"] = uses(unknown_codes, [](Json& j, char c) { j["Code"] = std::string("@") + c; });
    Json approx = Json::array();
    for (const auto& [c, u] : approximate_codes) {
        Json j = Json::object();
        j["Code"] = std::string("@") + c;
        j["Count"] = u.count;
        j["First"] = u.first;
        j["Note"] = approximate_note(profile.generation, c);
        approx.push_back(j);
    }
    report["ApproximateTextCodes"] = approx;
    issues += static_cast<int>(ops.size() + builtins.size() + unknown_codes.size() + approximate_codes.size());

    // Tables (the Majikoi generation's variable-column .dat files): each parses, and the ones the
    // player reads have まじこい！'s shape.
    Json tables = Json::array();
    if (profile.generation == Generation::Majikoi) {
        const auto& shapes = majikoi_shapes();
        std::set<std::string> named;
        for (const auto& t : profile.tables) named.insert(lower(t));
        for (const auto& [arc_name, pac] : archives)
            for (const auto& entry : pac->entries()) {
                if (cancelled()) return Json();
                std::string name = entry.file_name();
                std::string base = lower(name.substr(name.find_last_of('/') + 1));
                if (base.size() < 4 || base.substr(base.size() - 4) != ".dat") continue;
                // Name, order, voice switch: the first 3 of 11.
                if ((profile.is_sakahari() || profile.baldr_2009) && base == "char.dat") continue;
                auto shape = shapes.find(base);
                // A .dat System.dat does not name and the player does not read may be anything
                // (まじこい！'s TDM45.dat is a tool's memory dump).
                if (shape == shapes.end() && !named.count(base) && base != "system.dat") continue;
                auto data = pac->read_entry(entry);
                auto t = DatTable::parse(data.data(), data.size());
                if (profile.is_fossette()) // its own layout
                    t = base == "system.dat" ? fossette_system(data) : fossette_table(base, data.data(), data.size());
                std::string problem;
                if (!t) problem = "does not parse";
                else if (shape != shapes.end() && t->columns() != shape->second)
                    problem = std::to_string(t->columns()) + " columns, まじこい！ has " + std::to_string(shape->second);
                if (problem.empty()) continue;
                Json j = Json::object();
                j["File"] = arc_name + "/" + name;
                j["Problem"] = problem;
                tables.push_back(j);
            }
    }
    report["Tables"] = tables;
    issues += static_cast<int>(tables.size());
    report["Issues"] = issues;
    return report;
}

} // namespace nexas
