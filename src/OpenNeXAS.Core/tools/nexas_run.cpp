// Headless runner for the C++ script VM:
//
//   nexas_run <game folder> [file] [function] [max waits] [--sweep] [--media]
//
// Prints the same lines as the C# harness (messages, waits, choices, scene changes), always
// picking the first choice and the first button, so the two can be diffed. Builtin calls the VM
// has no case for are listed at the end ("unhandled builtins").
//
// --sweep (tests\sweep.ps1): nothing per line, one summary line at the end:
//   [sweep] <tab> file <tab> function <tab> result <tab> messages <tab> choices <tab> waits <tab> ms <tab> unhandled
// result: "ended" (the function returned), "left <file>" (the script jumped to another file, e.g.
// back to System.bin), "out of waits", or "cannot start". Exit code 0 unless it cannot start.
#include "baldr_dive1.h"
#include "opcodes.h"
#include "engine.h"
#include "formats.h"
#include "pac_archive.h"
#include "profile.h"
#include "platinum.h"
#include "script_program.h"
#include "script_vm.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <unordered_set>
#include <memory>
#include <string>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

using namespace nexas;

static std::string lower_ascii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(c < 0x80 ? std::tolower(c) : c); });
    return s;
}

// "0x17b x3 Name, 0x13a x1" — most calls first.
static std::string unhandled_list(const std::map<uint32_t, int>& unhandled) {
    std::vector<std::pair<uint32_t, int>> v(unhandled.begin(), unhandled.end());
    std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string out;
    for (const auto& [id, n] : v) {
        char buf[64];
        snprintf(buf, sizeof(buf), "0x%03x x%d", id, n);
        out += (out.empty() ? "" : ", ") + std::string(buf);
        if (const char* name = builtin::name(id)) out += std::string(" ") + name;
    }
    return out;
}

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    // Arguments as UTF-8 (the game folder name is Japanese).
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
    // Optional media references on stderr, leaving the sweep TSV unchanged.
    bool media = std::find(args.begin(), args.end(), "--media") != args.end();
    args.erase(std::remove(args.begin(), args.end(), "--media"), args.end());
    bool sweep = false;
    std::string part_arg;
    for (size_t i = 1; i < args.size();) {
        if (args[i] == "--sweep") {
            sweep = true;
            args.erase(args.begin() + static_cast<std::ptrdiff_t>(i));
        } else if (args[i] == "--part" && i + 1 < args.size()) {
            part_arg = args[i + 1];
            args.erase(args.begin() + static_cast<std::ptrdiff_t>(i),
                       args.begin() + static_cast<std::ptrdiff_t>(i + 2));
        } else {
            ++i;
        }
    }
    if (args.size() < 2) {
        fprintf(stderr, "usage: nexas_run <game folder> [file] [function] [max waits] [--sweep] [--part <part>] [--media]\n");
        return 2;
    }
    std::string game = args[1];
    std::string file = args.size() > 2 ? args[2] : "ACT_A_OP.bin";
    int function = args.size() > 3 ? std::stoi(args[3]) : 0;
    int max_waits = args.size() > 4 ? std::stoi(args[4]) : 60;

    std::string sys_arc = GameProfile::resolve_part_archive(game, part_arg);
    if (sys_arc == "Config") sys_arc.clear(); // a game with a translation beside it: the game
    std::vector<std::unique_ptr<PacArchive>> overlays;
    for (const char* ov : {"Update.pac", "Reorder.pac", "Reorder2.pac"})
        if (auto p = PacArchive::open(game + "/" + ov)) overlays.push_back(std::move(p));

    // Detect generation from Config.pac / Table.pac (or part_sys_arc.pac for multi-part games)
    // so scripts normalize opcodes & dispatch cleanly.
    std::vector<std::string> cfg_names;
    std::unique_ptr<PacArchive> cfg_pac, tbl_pac, part_pac;
    std::vector<std::unique_ptr<PacArchive>> script_pacs;
    if (!sys_arc.empty()) {
        part_pac = PacArchive::open(game + "/" + sys_arc + ".pac");
        if (part_pac) cfg_names.push_back(sys_arc);
    } else {
        cfg_pac = PacArchive::open(game + "/Config.pac");
        if (cfg_pac) cfg_names.push_back("Config");
        tbl_pac = PacArchive::open(game + "/Table.pac");
        if (tbl_pac) cfg_names.push_back("Table");
        // The profile also looks at the boot script's numbers (Majikoi A's single editions: Script1.pac .. Script5.pac).
        for (const char* name : {"Script5", "Script4", "Script3", "Script2", "Script1", "Script"})
            if (auto p = PacArchive::open(game + "/" + name + ".pac")) {
                cfg_names.push_back(name);
                script_pacs.push_back(std::move(p));
            }
    }
    auto read_cfg = [&](const std::string& name) -> std::optional<std::vector<uint8_t>> {
        std::string key = lower_ascii(name);
        std::vector<PacArchive*> order;
        for (auto& ov : overlays) order.push_back(ov.get());
        if (part_pac) order.push_back(part_pac.get());
        if (cfg_pac) order.push_back(cfg_pac.get());
        if (tbl_pac) order.push_back(tbl_pac.get());
        for (auto& p : script_pacs) order.push_back(p.get());
        for (PacArchive* a : order) {
            for (const auto& e : a->entries()) {
                std::string en = lower_ascii(e.file_name());
                if (en == key || (en.size() > key.size() && en.compare(en.size() - key.size(), key.size(), key) == 0 &&
                                  (en[en.size() - key.size() - 1] == '/' || en[en.size() - key.size() - 1] == '\\')))
                    return a->read_entry(e);
            }
        }
        return std::nullopt;
    };
    GameProfile profile = GameProfile::detect(game, read_cfg, cfg_names, sys_arc);

    std::string script_pac_name = profile.script_archive.empty() ? "Script" : profile.script_archive;
    auto pac = PacArchive::open(game + "/" + script_pac_name + ".pac");
    if (!pac) {
        fprintf(stderr, "cannot open %s.pac\n", script_pac_name.c_str());
        return 1;
    }
    std::map<std::string, std::pair<PacArchive*, const PacEntry*>> by_name;
    if (profile.generation == Generation::MajikoiS || profile.generation == Generation::MajikoiA) {
        std::vector<std::unique_ptr<PacArchive>> s_overlays;
        for (const auto& name : profile.patch_archives)
            if (auto p = PacArchive::open(game + "/" + name + ".pac")) s_overlays.push_back(std::move(p));
        for (auto& ov : s_overlays)
            for (const auto& e : ov->entries()) by_name.emplace(lower_ascii(e.file_name()), std::make_pair(ov.get(), &e));
        for (const auto& e : pac->entries()) by_name.emplace(lower_ascii(e.file_name()), std::make_pair(pac.get(), &e));
        overlays = std::move(s_overlays);
    } else {
        for (auto& ov : overlays)
            for (const auto& e : ov->entries()) by_name.emplace(lower_ascii(e.file_name()), std::make_pair(ov.get(), &e));
        for (const auto& e : pac->entries()) by_name.emplace(lower_ascii(e.file_name()), std::make_pair(pac.get(), &e));
    }

    std::map<std::string, std::unique_ptr<ScriptProgram>> cache;
    auto load = [&](const std::string& name) -> const ScriptProgram* {
        std::string key = lower_ascii(name);
        auto cached = cache.find(key);
        if (cached != cache.end()) return cached->second.get();
        std::unique_ptr<ScriptProgram> program;
        auto it = by_name.find(key);
        if (it != by_name.end()) {
            auto data = it->second.first->read_entry(*it->second.second);
            program = ScriptProgram::load(name, data.data(), data.size(), profile.generation, profile.engine_builtins);
        }
        return (cache[key] = std::move(program)).get();
    };

    SceneState scene;
    if (profile.generation == Generation::MajikoiS || profile.generation == Generation::MajikoiA)
        MessageText::set_dialect(MessageText::Dialect::MajikoiS);
    ScriptVm vm(load, scene);
    vm.generation = profile.has_aozora_scene() ? Generation::Aozora : profile.generation;
    vm.fossette = profile.is_fossette();
    if (profile.is_fossette()) MessageText::set_dialect(MessageText::Dialect::Aozora);
    vm.baldr_sky = profile.uses_baldr_steam_builtins();
    if (profile.is_read_as_dive2()) vm.baldr_sky = true;
    vm.string_scripts = profile.is_baldr_divex();
    if ((vm.platinum = profile.is_platinum())) { // it names pictures by their files: any row will do here
        vm.picture_row = vm.stand_row = [](const std::string&) { return 0; };
        vm.name_hero(platinum::Surname, platinum::GivenName);
    }
    if ((vm.force = profile.is_force())) MessageText::set_dialect(MessageText::ForceDialect);
    vm.baldr_2009 = profile.baldr_2009;
    vm.sakahari = profile.is_sakahari() || profile.is_baldr_divex() || profile.is_core_defender();
    vm.baldr_dive1_installed = profile.baldr_2009 && !profile.is_baldr_dive1() && !find_baldr_dive1(std::filesystem::u8path(game)).empty();
    // Open the player's archive resolver only for entries that query a live layer.
    std::unique_ptr<Engine> assets;
    if (vm.baldr_sky) vm.layer_size = [&](const ImageLayer& layer) {
        if (!assets) {
            assets = std::make_unique<Engine>();
            assets->open(game, "");
        }
        return assets->layer_size(layer);
    };
    std::unique_ptr<GameFiles> files;
    auto game_files = [&]() -> GameFiles& {
        if (!files) files = std::make_unique<GameFiles>(game, profile, load(profile.boot_script));
        return *files;
    };
    vm.file_crc = [&](const std::string& name, int kind) { return kind == 1 ? game_files().crc(name) : 0u; };
    vm.program_file = [&](int index) { return game_files().program(index); };
    vm.program_code = [&] { return &game_files().code(); };
    vm.result_sys_var = profile.result_sys_var;
    std::copy(std::begin(profile.call_arg_sys_vars), std::end(profile.call_arg_sys_vars), vm.call_arg_sys_vars);
    std::unique_ptr<DatTable> ev_table, ev_group;
    if (profile.has_aozora_scene()) {
        using K = DatTable::FixedKind;
        using F = DatTable::FixedField;
        auto I = [](size_t off) { return F{K::Int32, off, 4, 0}; };
        auto S = [](size_t off, size_t sz) { return F{K::SjisFixed, off, sz, 0}; };
        if (auto d = read_cfg("Event.dat"))
            ev_table = DatTable::parse_fixed(d->data(), d->size(), 0x18c,
                {I(0), S(4, 64), S(68, 128), S(196, 128), S(324, 32), I(356), I(360),
                 I(364), I(368), I(372), I(376), I(380), I(384), I(388), I(392)});
        if (auto d = read_cfg("EventGroup.dat")) {
            std::vector<F> fields;
            for (size_t i = 0; i < 17; ++i) fields.push_back(I(i * 4));
            ev_group = DatTable::parse_fixed(d->data(), d->size(), 0x44, fields);
        }
        vm.event_entry = [&](int row) -> std::pair<std::string, int> {
            if (!ev_table || row < 0 || row >= ev_table->count()) return {};
            return {ev_table->get_str(row, 4), ev_table->get_int(row, 5)};
        };
        vm.event_group_entry = [&](int g, int i) -> int {
            if (!ev_group || g < 0 || g >= ev_group->count() || i < 0 || i >= 16) return -1;
            return i < ev_group->get_int(g, 0) ? ev_group->get_int(g, 1 + i) : -1;
        };
        vm.event_extra = [&](int r) -> int { return ev_table && r >= 0 && r < ev_table->count() ? ev_table->get_int(r, 6) : -1; };
        vm.event_char = [&](int r, int i) -> int { return ev_table && r >= 0 && r < ev_table->count() && i >= 0 && i < 8 ? ev_table->get_int(r, 7 + i) : -1; };
    } else if (profile.generation == Generation::Parfait) {
        using K = DatTable::FixedKind;
        using F = DatTable::FixedField;
        auto I = [](size_t off) { return F{K::Int32, off, 4, 0}; };
        auto S = [](size_t off, size_t sz) { return F{K::SjisFixed, off, sz, 0}; };
        auto C = [](int32_t v) { return F{K::ConstInt, 0, 0, v}; };
        if (auto d = read_cfg("EventInfo.dat"))
            ev_table = DatTable::parse_fixed(d->data(), d->size(), 224,
                {I(28), S(32, 64), S(32, 64), S(32, 1), S(96, 64), C(0), I(0), I(4), I(20), I(24)});
        vm.event_entry = [&](int row) -> std::pair<std::string, int> {
            if (!ev_table || row < 0 || row >= ev_table->count()) return {};
            return {ev_table->get_str(row, 4), ev_table->get_int(row, 5)};
        };
        vm.event_date = [&](int row) -> std::pair<int, int> {
            if (!ev_table || row < 0 || row >= ev_table->count()) return {0, 0};
            return {ev_table->get_int(row, 6), ev_table->get_int(row, 7)};
        };
        vm.parfait_day_events = [&](int cur) -> std::vector<std::pair<int, std::string>> {
            std::vector<std::pair<int, std::string>> out;
            if (!ev_table) return out;
            int base = (cur / 4) * 4;
            for (int i = 0; i < 4; ++i) {
                int ev = base + i;
                if (ev >= 0 && ev < ev_table->count() && !ev_table->get_str(ev, 4).empty())
                    out.emplace_back(ev, ev_table->get_str(ev, 1));
            }
            return out;
        };
        vm.parfait_count_char_events = [&](int ch, const std::function<bool(int)>& is_done) -> int {
            if (!ev_table) return 0;
            int cnt = 0, lim = std::min(120, ev_table->count());
            for (int i = 0; i < lim; ++i)
                if (ev_table->get_int(i, 0) == 0 && (ev_table->get_int(i, 8) == ch || ev_table->get_int(i, 9) == ch) && is_done(i))
                    ++cnt;
            return cnt;
        };
    }
    if (profile.generation == Generation::MajikoiS || profile.generation == Generation::MajikoiA) {
        auto all_files = std::make_shared<std::unordered_set<std::string>>();
        auto indexed = std::make_shared<bool>(false);
        vm.file_exists = [game, &profile, all_files, indexed](const std::string& name) {
            if (!*indexed) {
                *indexed = true;
                for (const auto& arc : profile.archive_order) {
                    if (auto p = PacArchive::open(game + "/" + arc + ".pac"))
                        for (const auto& e : p->entries())
                            all_files->insert(lower_ascii(e.file_name()));
                }
            }
            return all_files->count(lower_ascii(name)) > 0;
        };
        vm.load_script_table = [game](const std::string& name) -> std::shared_ptr<DatTable> {
            auto config = PacArchive::open(game + "/Config.pac");
            if (!config) return nullptr;
            for (const auto& e : config->entries())
                if (lower_ascii(e.file_name()) == lower_ascii(name)) {
                    auto data = config->read_entry(e);
                    return DatTable::parse(data.data(), data.size());
                }
            return nullptr;
        };
    }
    if (!sweep) vm.trace = [](const std::string& s) { printf("   ~ %s\n", s.c_str()); };
    // NEXAS_STEPLOG=<folder>: every builtin call ("C id args") and every return to the frame loop
    // ("Y kind") into <folder>/<pid>.log (sweeps run several at once): what one script step does.
    static FILE* steplog = nullptr;
    if (const char* dir = std::getenv("NEXAS_STEPLOG"); dir && !steplog) {
        std::string path = std::string(dir) + "/" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".log";
        steplog = std::fopen(path.c_str(), "a");
    }
    if (steplog) {
        std::fprintf(steplog, "S %s %d\n", file.c_str(), function);
        vm.on_builtin = [](uint32_t id, const std::vector<int>& a) {
            std::fprintf(steplog, "C %x", id);
            for (int x : a) std::fprintf(steplog, " %d", x);
            std::fputc('\n', steplog);
        };
    }
    bool started = vm.start(file, function);
    if (!sweep) printf("start %s #%d: %s\n", file.c_str(), function, started ? "True" : "False");

    auto t0 = std::chrono::steady_clock::now();
    int last_bg = -2;
    std::string last_stands, last_images;
    int messages = 0, choices = 0, waits = 0;
    std::string result = started ? "out of waits" : "cannot start";
    for (int n = 0; started && n < max_waits; ++n) {
        VmWait w = vm.run();
        for (int f = 0; f < 60 && vm.has_script_objects(); ++f) vm.step_script_objects(); // a second a step
        if (steplog) std::fprintf(steplog, "Y %d\n", static_cast<int>(w.kind));
        // As Game::render after each step: the background object has run (0x454c70's +0x660).
        if (scene.background_row >= 0) scene.background_drawn = true;
        waits = n + 1;
        if (!sweep) {
            if (scene.background_row != last_bg) {
                printf(" BG row %d\n", scene.background_row);
                last_bg = scene.background_row;
            }
            std::string st;
            for (const auto& [slot, s] : scene.stands) st += (st.empty() ? "" : ",") + std::to_string(s.slot) + ":" + std::to_string(s.row);
            if (st != last_stands) { printf(" STANDS %s\n", st.c_str()); last_stands = st; }
            std::string im;
            for (const auto& [id, l] : scene.images)
                im += (im.empty() ? "" : ",") + std::to_string(id) + ":" + l.file + "@" + std::to_string(l.x) + "," + std::to_string(l.y);
            if (im != last_images) { printf(" IMAGES %s\n", im.c_str()); last_images = im; }
            for (const auto& a : scene.pending_audio)
                printf(" AUDIO %d %d %s\n", static_cast<int>(a.kind), a.channel, a.has_name ? a.name.c_str() : "(stop)");
        }
        if (media) {
            if (scene.background_row >= 0) fprintf(stderr, "Visual\t%d\n", scene.background_row);
            for (const auto& [id, layer] : scene.images)
                if (!layer.file.empty()) fprintf(stderr, "PiecesAnim\t%d\t%s\n", layer.frame, layer.file.c_str());
            for (const auto& a : scene.pending_audio) {
                if (!a.has_name) continue;
                if (a.kind == AudioKind::Voice && !a.name.empty())
                    fprintf(stderr, "Voice\t%s\n", a.name.c_str());
                if (a.kind == AudioKind::Se && !a.name.empty())
                    fprintf(stderr, "Se\t%s\n", a.name.c_str());
                if (a.kind == AudioKind::Bgm || a.kind == AudioKind::Bgm2)
                    fprintf(stderr, "Bgm\t%d\n", a.channel);
            }
            // Baldr Sky Dive1 0x6095e9..0x609600: Rule%02d.fil, as in Game::begin_transition.
            if (scene.transition_ms > 0 && (scene.transition_kind == SceneState::TransitionRule ||
                                             scene.transition_kind == SceneState::TransitionRuleCross))
                fprintf(stderr, "Rule\t%d\n", (scene.transition_rule & 0xffff) + 1);
        }
        scene.pending_audio.clear();

        // A sweep runs one scene: it is over when the script goes on in another file.
        if (sweep && vm.program() && vm.call_depth() == 0 && lower_ascii(vm.program()->name) != lower_ascii(file)) {
            result = "left " + vm.program()->name;
            break;
        }

        switch (w.kind) {
        case WaitKind::Click: {
            if (!sweep) {
                std::string text = utf32_to_utf8(scene.message.text);
                std::string flat;
                for (char c : text) {
                    if (c == '\n') flat += " / ";
                    else flat += c;
                }
                printf("[%d] %s: %s  (face %d)\n", n, scene.speaker.c_str(), flat.c_str(), scene.face_row);
            }
            ++messages;
            vm.resume();
            break;
        }
        case WaitKind::Time:
            if (!sweep) printf("[%d] wait %dms\n", n, w.ms);
            vm.resume();
            break;
        case WaitKind::BgmPos:
            if (!sweep) printf("[%d] wait bgm %dms\n", n, w.ms);
            vm.resume();
            break;
        case WaitKind::Choice: {
            std::string list;
            for (const auto& c : scene.choices) list += (list.empty() ? "" : " | ") + std::to_string(c.value) + "=" + c.text;
            if (!sweep) printf("[%d] CHOICE %s\n", n, list.c_str());
            int v = scene.choices.empty() ? 0 : scene.choices[0].value;
            scene.choices.clear();
            ++choices;
            vm.resume(v);
            break;
        }
        case WaitKind::Button: {
            int layer = -1; // the first one a click takes
            for (int b : scene.buttons) {
                auto meta = scene.button_meta.find(b);
                if (meta != scene.button_meta.end() && !meta->second.clickable) continue;
                layer = b;
                break;
            }
            if (!sweep) printf("[%d] BUTTON %d\n", n, layer);
            vm.resume(layer);
            break;
        }
        case WaitKind::Movie:
            if (!sweep) printf("[%d] MOVIE %s\n", n, scene.movie_file.c_str());
            vm.resume();
            break;
        case WaitKind::SystemMenu:
            if (!sweep) printf("[%d] SYSTEM MENU 0x%03x\n", n, w.ms);
            if (auto& db = scene.database; w.ms == 0x11 && !db.entries.empty()) { // each of its entries in turn
                static size_t turn = 0;
                db.chosen = db.entries[turn++ % db.entries.size()];
            }
            vm.resume();
            break;
        case WaitKind::Ended:
            if (!sweep) printf("[%d] ENDED\n", n);
            result = "ended";
            n = max_waits;
            break;
        }
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::string unhandled = unhandled_list(vm.unhandled());
    if (sweep) {
        printf("[sweep]\t%s\t%d\t%s\t%d\t%d\t%d\t%lld\t%s\n", file.c_str(), function, result.c_str(), messages, choices, waits,
               static_cast<long long>(ms), unhandled.c_str());
    } else {
        printf("elapsed %lld ms\n", static_cast<long long>(ms));
        printf("unhandled builtins: %s\n", unhandled.empty() ? "none" : unhandled.c_str());
        fprintf(stderr, "messages %d, choices %d\n", messages, choices);
    }
    return started ? 0 : 2;
}
