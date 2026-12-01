// Headless runner for the C++ script VM:
//
//   nexas_run <game folder> [file] [function] [max waits] [--sweep]
//
// Prints the same lines as the C# harness (messages, waits, choices, scene changes), always
// picking the first choice and the first button, so the two can be diffed. Builtin calls the VM
// has no case for are listed at the end ("unhandled builtins").
//
// --sweep (tests\sweep.ps1): nothing per line, one summary line at the end:
//   [sweep] <tab> file <tab> function <tab> result <tab> messages <tab> choices <tab> waits <tab> ms <tab> unhandled
// result: "ended" (the function returned), "left <file>" (the script jumped to another file, e.g.
// back to System.bin), "out of waits", or "cannot start". Exit code 0 unless it cannot start.
#include "opcodes.h"
#include "pac_archive.h"
#include "script_program.h"
#include "script_vm.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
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
    bool sweep = false;
    args.erase(std::remove_if(args.begin(), args.end(), [&](const std::string& a) { return a == "--sweep" && (sweep = true); }),
               args.end());
    if (args.size() < 2) {
        fprintf(stderr, "usage: nexas_run <game folder> [file] [function] [max waits] [--sweep]\n");
        return 2;
    }
    std::string game = args[1];
    std::string file = args.size() > 2 ? args[2] : "ACT_A_OP.bin";
    int function = args.size() > 3 ? std::stoi(args[3]) : 0;
    int max_waits = args.size() > 4 ? std::stoi(args[4]) : 60;

    auto pac = PacArchive::open(game + "/Script.pac");
    if (!pac) {
        fprintf(stderr, "cannot open Script.pac\n");
        return 1;
    }
    std::map<std::string, const PacEntry*> by_name;
    for (const auto& e : pac->entries()) by_name.emplace(lower_ascii(sjis_to_utf8(e.name)), &e);

    std::map<std::string, std::unique_ptr<ScriptProgram>> cache;
    auto load = [&](const std::string& name) -> const ScriptProgram* {
        std::string key = lower_ascii(name);
        auto cached = cache.find(key);
        if (cached != cache.end()) return cached->second.get();
        std::unique_ptr<ScriptProgram> program;
        auto it = by_name.find(key);
        if (it != by_name.end()) {
            auto data = pac->read_entry(*it->second);
            program = ScriptProgram::load(name, data.data(), data.size());
        }
        return (cache[key] = std::move(program)).get();
    };

    SceneState scene;
    ScriptVm vm(load, scene);
    if (!sweep) vm.trace = [](const std::string& s) { printf("   ~ %s\n", s.c_str()); };
    bool started = vm.start(file, function);
    if (!sweep) printf("start %s #%d: %s\n", file.c_str(), function, started ? "True" : "False");

    auto t0 = std::chrono::steady_clock::now();
    int last_bg = -2;
    std::string last_stands, last_images;
    int messages = 0, choices = 0, waits = 0;
    std::string result = started ? "out of waits" : "cannot start";
    for (int n = 0; started && n < max_waits; ++n) {
        VmWait w = vm.run();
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
            int layer = scene.buttons.empty() ? -1 : *scene.buttons.begin();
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
