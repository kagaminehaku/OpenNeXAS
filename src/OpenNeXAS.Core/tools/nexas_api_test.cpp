// Smoke test for the engine C API: nexas_api_test <game folder> <save folder> [max waits]
// Boots System.bin, presses はじめから on the title, plays a few lines through the
// JSON API, then exercises saves, layer pieces and asset reads; last, runs the player for 20 s and
// checks that its mixed sound (nexas_game_audio_read) is not silent.
#include "nexas_api.h"
#include "json.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

static std::string esc(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '\\' || c == '"') out += '\\';
        out += c;
    }
    return out;
}

static std::string call(NexasEngine* e, const std::string& req, bool print = true) {
    std::string r = nexas_engine_call(e, req.c_str());
    if (print) printf("> %s\n< %.600s%s\n", req.c_str(), r.c_str(), r.size() > 600 ? " ..." : "");
    return r;
}

using nexas::Json;

// Steam System.bin @4063..4094 tests the returned layer. Exercise hit testing instead of
// supplying an answer: the first visible button must be clickable at its script position.
static int hit_start(NexasEngine* e, const Json& frame) {
    for (const auto& button : frame["Buttons"].items()) {
        for (const auto& image : frame["Images"].items()) {
            const auto& layer = image["Layer"];
            if (image["Id"].as_int() != button.as_int() || layer["Opacity"].as_double() <= 0) continue;
            auto hit = call(e, "{\"Op\":\"Hit\",\"X\":" + std::to_string(layer["X"].as_int()) +
                               ",\"Y\":" + std::to_string(layer["Y"].as_int()) + "}");
            return Json::parse(hit)["Id"].as_int(-1) == button.as_int() ? button.as_int() : -1;
        }
    }
    return -1;
}

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    (void)argc; (void)argv; // the wide command line above gives UTF-8 arguments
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
    std::vector<std::string> args(argv, argv + argc); // argv is already UTF-8 here
#endif
    if (args.size() < 3) {
        fprintf(stderr, "usage: nexas_api_test <game folder> <save folder> [max waits]\n");
        return 2;
    }
    int max_waits = args.size() > 3 ? std::stoi(args[3]) : 200;

    NexasEngine* e = nexas_engine_create();
    std::string open = call(e, "{\"Op\":\"Open\",\"GameDir\":\"" + esc(args[1]) + "\",\"SaveDir\":\"" + esc(args[2]) + "\"}", false);
    const bool baldr = Json::parse(call(e, "{\"Op\":\"Profile\"}", false))["Id"].as_string().rfind("BALDRSKY", 0) == 0;
    if (!baldr) printf("open: %.200s\n", open.c_str());
    call(e, "{\"Op\":\"Start\",\"File\":\"System.bin\",\"Function\":0}");

    int messages = 0;
    bool pressed_start = false, saved = false;
    int movies = 0;
    std::string saved_message;
    for (int n = 0; n < max_waits; ++n) {
        std::string w = call(e, "{\"Op\":\"Run\"}", false);
        int kind = Json::parse(w)["Kind"].as_int(-1);
        std::string frame = call(e, "{\"Op\":\"Frame\",\"Skipping\":false,\"BgmPlaying\":true}", false);
        if (kind == 0) { // click
            ++messages;
            if (!baldr && (messages <= 3 || messages % 50 == 0)) printf("[%d] msg %d: %.300s\n", n, messages, frame.c_str());
            if (messages == 20 && !saved) {
                const auto result = Json::parse(call(e, "{\"Op\":\"Save\",\"Slot\":99,\"AtChoice\":false}"));
                const auto info = Json::parse(call(e, "{\"Op\":\"SaveInfo\",\"Slot\":99}", !baldr));
                saved = result["Ok"].as_bool() && !info["Summary"].as_string().empty();
                saved_message = Json::parse(frame)["Message"]["Text"].as_string();
            }
            call(e, "{\"Op\":\"Resume\"}", false);
        } else if (kind == 1) { // time
            call(e, "{\"Op\":\"Resume\"}", false);
        } else if (kind == 2) { // choice
            if (!baldr) printf("[%d] choice: %.300s\n", n, frame.c_str());
            call(e, "{\"Op\":\"Resume\",\"Value\":0}");
        } else if (baldr && kind == 6) { // Dive1 0x5f35f7 -> 0x5f00c9: movie wait bit 0x8000
            ++movies;
            call(e, "{\"Op\":\"Resume\"}", false);
        } else if (kind == 4) { // button
            if (!baldr) printf("[%d] button wait: %.400s\n", n, frame.c_str());
            if (pressed_start) break;
            int button = baldr ? hit_start(e, Json::parse(frame)) : 14;
            if (button < 0) break;
            pressed_start = true;
            if (!baldr) call(e, "{\"Op\":\"Hit\",\"X\":400,\"Y\":300}");
            call(e, "{\"Op\":\"Resume\",\"Value\":" + std::to_string(button) + "}");
        } else {
            printf("[%d] stop: %s\n", n, w.c_str());
            break;
        }
    }
    printf("messages: %d\n", messages);

    call(e, "{\"Op\":\"Pieces\",\"File\":\"Interface.spm\",\"Frame\":0}");
    call(e, "{\"Op\":\"Button\",\"Row\":120}");
    call(e, "{\"Op\":\"History\"}", false);
    const auto load = Json::parse(call(e, "{\"Op\":\"Load\",\"Slot\":99}"));
    const auto restored = Json::parse(call(e, "{\"Op\":\"Frame\",\"Skipping\":false,\"BgmPlaying\":false}", !baldr));
    bool restored_ok = saved && load["Ok"].as_bool() && !saved_message.empty() &&
                       restored["Message"]["Text"].as_string() == saved_message;
    if (baldr) printf("Baldr API: movie waits %d, start hit %d, saved %d, restored %d\n",
                      movies, pressed_start, saved, restored_ok);
    call(e, "{\"Op\":\"Music\"}", false);
    call(e, "{\"Op\":\"Cg\"}", false);

    uint8_t* data = nullptr;
    uint32_t size = 0;
    if (nexas_engine_read_file(e, "Config", "Visual.dat", &data, &size) == 0) {
        printf("Visual.dat: %u bytes\n", size);
        nexas_free(data);
    }
    if (nexas_engine_rule_mask(e, 1, &data, &size) == 0) {
        printf("Rule01: %u bytes\n", size);
        nexas_free(data);
    }
    call(e, "{\"Op\":\"Close\"}");
    nexas_engine_destroy(e);

    // The player's sound: 20 s of 16 ms frames, a click each second (through the logos, then on
    // はじめから, the title's layer 14 at 294, 464, into the first lines with their SE and voice), the
    // mixed sound read after each frame as an audio callback would.
    NexasGame* g = nexas_game_create();
    std::string game_saves = args[2] + "/game";
    if (nexas_game_open(g, args[1].c_str(), game_saves.c_str(), (game_saves + "/settings.json").c_str()) != 0) {
        printf("game open failed: %s\n", nexas_last_error());
        nexas_game_destroy(g);
        return 2;
    }
    // Debug mode on for the frames below: script.log gets the builtin calls ("C id args").
    std::string debug_path = game_saves + "/script.log";
    std::remove(debug_path.c_str());
    std::string debug_json;
    for (char c : debug_path) {
        if (c == '\\' || c == '"') debug_json += '\\';
        debug_json += c;
    }
    nexas_game_call(g, ("{\"Op\":\"DebugLog\",\"Path\":\"" + debug_json + "\"}").c_str());
    std::vector<float> buffer(44100 * 2 * 16 / 1000);
    int frames = 0, sounding = 0, first = -1;
    float peak = 0;
    for (int ms = 0; ms < 20000; ms += 16, ++frames) {
        nexas_game_step(g, 16);
        if (ms % 1000 == 0) {
            nexas_game_pointer(g, 0, 320, 475, 0);
            nexas_game_pointer(g, 1, 320, 475, 0);
            nexas_game_pointer(g, 2, 320, 475, 0);
        }
        nexas_game_events(g);
        nexas_game_audio_read(g, buffer.data(), static_cast<int32_t>(buffer.size()));
        float frame_peak = 0;
        for (float s : buffer) frame_peak = std::max(frame_peak, s < 0 ? -s : s);
        if (frame_peak > 0) {
            ++sounding;
            if (first < 0) first = ms;
        }
        peak = std::max(peak, frame_peak);
    }
    printf("game audio: %d of %d frames with sound (first at %d ms), peak %.3f\n", sounding, frames, first, peak);
    nexas_game_call(g, R"({"Op":"DebugLog","Path":""})");
    int debug_calls = 0;
    if (std::FILE* f = std::fopen(debug_path.c_str(), "rb")) {
        char line[512];
        while (std::fgets(line, sizeof(line), f))
            if (line[0] == 'C' && line[1] == ' ') ++debug_calls;
        std::fclose(f);
    }
    printf("debug log: %d builtin calls\n", debug_calls);

    // The support check started by open: it ran on its own thread during the frames above (or
    // came from support_check.json); wait for it if it still runs.
    std::string support = nexas_game_call(g, R"({"Op":"SupportReport"})");
    for (int k = 0; k < 500 && support.find("\"Pending\":true") != std::string::npos; ++k) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        support = nexas_game_call(g, R"({"Op":"SupportReport"})");
    }
    printf("support: %s\n", support.c_str());

    // The save list: save slot 3, open the load list, let it slide in, point at the third item,
    // turn the wheel on it (protects slot 3, kept in global.json), and count what it draws.
    nexas_game_call(g, R"({"Op":"SaveSlot","Slot":3})");
    std::string opened = nexas_game_call(g, R"({"Op":"OpenScreen","Screen":"Load"})");
    int drawn = 0;
    for (int f = 0; f < 30; ++f) {
        nexas_game_step(g, 16);
        if (f == 10) nexas_game_pointer(g, 0, 300, 35 + 50 * 2 + 10, 0);
        if (f == 20) nexas_game_wheel(g, -1);
        const NexasDrawItem* items = nullptr;
        const char* strings = nullptr;
        int32_t size = 0;
        drawn = nexas_game_draw(g, &items, &strings, &size);
    }
    printf("load list: %s, %d items drawn\n", opened.c_str(), drawn);
    nexas_game_pointer(g, 1, 300, 300, 1); // right click closes the list
    nexas_game_pointer(g, 2, 300, 300, 1);

    // The config column: open it, let it slide in, jump to the SOUND page's tab, count the draw.
    std::string config = nexas_game_call(g, R"({"Op":"OpenScreen","Screen":"Config"})");
    int config_drawn = 0;
    for (int f = 0; f < 20; ++f) {
        nexas_game_step(g, 16);
        if (f == 12) {
            nexas_game_pointer(g, 1, 210, 545, 0);
            nexas_game_pointer(g, 2, 210, 545, 0);
        }
        const NexasDrawItem* items = nullptr;
        const char* strings = nullptr;
        int32_t size = 0;
        config_drawn = nexas_game_draw(g, &items, &strings, &size);
    }
    printf("config: %s, %d items drawn\n", config.c_str(), config_drawn);
    drawn = std::min(drawn, config_drawn);
    nexas_game_pointer(g, 1, 300, 300, 1); // right click closes the config
    nexas_game_pointer(g, 2, 300, 300, 1);

    // The extras: each mode's page, hovering the first item; a right click closes it.
    for (int mode = 0; mode < 4; ++mode) {
        char req[96];
        snprintf(req, sizeof(req), R"({"Op":"OpenScreen","Screen":"Extras","Mode":%d})", mode);
        std::string extras = nexas_game_call(g, req);
        int extras_drawn = 0;
        for (int f = 0; f < 16; ++f) {
            nexas_game_step(g, 16);
            if (f == 10) nexas_game_pointer(g, 0, 40, 90, -1);
            const NexasDrawItem* items = nullptr;
            const char* strings = nullptr;
            int32_t size = 0;
            extras_drawn = nexas_game_draw(g, &items, &strings, &size);
        }
        printf("extras %d: %s, %d items drawn\n", mode, extras.c_str(), extras_drawn);
        drawn = std::min(drawn, extras_drawn);
        nexas_game_pointer(g, 1, 300, 300, 1);
        nexas_game_pointer(g, 2, 300, 300, 1);
        for (int f = 0; f < 4; ++f) nexas_game_step(g, 16);
    }

    // The save bar in play: the pointer in the right 30 px opens it; hover the first item.
    for (int f = 0; f < 30; ++f) nexas_game_step(g, 16);
    int bar_drawn = 0, play_drawn = 0;
    {
        const NexasDrawItem* items = nullptr;
        const char* strings = nullptr;
        int32_t size = 0;
        play_drawn = nexas_game_draw(g, &items, &strings, &size);
        nexas_game_pointer(g, 0, 790, 60, -1);
        for (int f = 0; f < 12; ++f) nexas_game_step(g, 16);
        bar_drawn = nexas_game_draw(g, &items, &strings, &size);
        nexas_game_pointer(g, 0, 300, 300, -1);
        for (int f = 0; f < 12; ++f) nexas_game_step(g, 16);
    }
    printf("save bar: %d items drawn in play, %d with the bar\n", play_drawn, bar_drawn);

    // The backlog: a wheel notch up opens it; let its scroll bar slide in, press its up arrow
    // (Button.dat row 1 at the right edge) and count the draw.
    for (int f = 0; f < 30; ++f) nexas_game_step(g, 16);
    nexas_game_wheel(g, 1);
    int backlog_drawn = 0;
    for (int f = 0; f < 20; ++f) {
        nexas_game_step(g, 16);
        if (f == 12) {
            nexas_game_pointer(g, 1, 785, 15, 0);
            nexas_game_pointer(g, 2, 785, 15, 0);
        }
        const NexasDrawItem* items = nullptr;
        const char* strings = nullptr;
        int32_t size = 0;
        backlog_drawn = nexas_game_draw(g, &items, &strings, &size);
    }
    printf("backlog: %d items drawn\n", backlog_drawn);
    nexas_game_destroy(g);
    if (baldr && (!movies || !pressed_start || !restored_ok)) return 2;
    return sounding > 0 && drawn > 0 && debug_calls > 0 ? 0 : 2;
}
