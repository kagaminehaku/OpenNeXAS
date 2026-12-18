// Smoke test for the engine C API: nexas_api_test <game folder> <save folder> [max waits]
// Boots System.bin, presses はじめから on the title, plays a few lines through the
// JSON API, then exercises saves, layer pieces and asset reads; last, runs the player and checks
// that its mixed sound (nexas_game_audio_read) is not silent. For BALDR SKY the player reuses
// the title button coordinates found by hit testing, waits for a real story click wait and
// checks CanSave, a real SaveInfo, History, the save bar/panel and the backlog. Output is
// spoiler-free: no dialogue, script names or save summaries are printed.
#include "nexas_api.h"
#include "json.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <initializer_list>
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

// Steam System.bin @3613 registers layer 50 (0x06c/5), @4085 waits (0x0ab/5) and @4094
// compares the returned layer with 50. Exercise JSON hit testing instead of supplying an
// answer: a visible button must be clickable at its script position. Return the coordinates
// as well as the id so the player part can click the same dynamic title button.
struct StartHit {
    int id = -1;
    double x = 0, y = 0;
};

static StartHit hit_start(NexasEngine* e, const Json& frame) {
    for (const auto& button : frame["Buttons"].items()) {
        for (const auto& image : frame["Images"].items()) {
            const auto& layer = image["Layer"];
            if (image["Id"].as_int() != button.as_int() || layer["Opacity"].as_double() <= 0) continue;
            auto hit = call(e, "{\"Op\":\"Hit\",\"X\":" + std::to_string(layer["X"].as_int()) +
                               ",\"Y\":" + std::to_string(layer["Y"].as_int()) + "}");
            if (Json::parse(hit)["Id"].as_int(-1) != button.as_int()) continue;
            StartHit found;
            found.id = button.as_int();
            found.x = layer["X"].as_double();
            found.y = layer["Y"].as_double();
            return found;
        }
    }
    return {};
}

// The support report lists the first script of every unsupported builtin/opcode/text code,
// which can contain story names. Keep only aggregate fields and counts.
static std::string support_summary(const std::string& raw) {
    const Json report = Json::parse(raw);
    if (!report.is_object()) return "{}";
    Json safe = Json::object();
    for (const char* key : {"Generation", "Issues", "Scripts", "UnreadableScripts", "BuiltinCalls", "TextCodes"})
        if (report.has(key)) safe[key] = report[key];
    for (const char* key : {"UnhandledBuiltins", "UnknownOps", "UnknownTextCodes", "ApproximateTextCodes", "Tables"})
        if (report.has(key)) safe[key] = static_cast<int>(report[key].size());
    return safe.dump();
}

static std::string field_str(const std::string& json, const char* key) {
    std::string k = std::string("\"") + key + "\":\"";
    size_t p = json.find(k);
    if (p == std::string::npos) return "";
    p += k.size();
    std::string out;
    for (; p < json.size() && json[p] != '"'; ++p) {
        if (json[p] == '\\' && p + 1 < json.size()) ++p;
        out += json[p];
    }
    return out;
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
        fprintf(stderr, "usage: nexas_api_test <game folder> <save folder> [max waits] [--part <part>]\n");
        return 2;
    }
    int max_waits = args.size() > 3 ? std::stoi(args[3]) : 200;

    if (!part_arg.empty()) {
        if (char* parts_json = nexas_game_parts(args[1].c_str())) {
            size_t parts_len = std::strlen(parts_json);
            printf("parts (%zu bytes): %.240s%s\n", parts_len, parts_json, parts_len > 240 ? " ..." : "");
            nexas_free(parts_json);
        }
    }

    NexasEngine* e = nexas_engine_create();
    std::string open_req = "{\"Op\":\"Open\",\"GameDir\":\"" + esc(args[1]) + "\",\"SaveDir\":\"" + esc(args[2]) + "\"";
    if (!part_arg.empty()) open_req += ",\"Part\":\"" + esc(part_arg) + "\"";
    open_req += "}";
    std::string open = call(e, open_req, false);
    const bool baldr = Json::parse(call(e, "{\"Op\":\"Profile\"}", false))["Id"].as_string().rfind("BALDRSKY", 0) == 0;
    if (!baldr) printf("open: %.200s\n", open.c_str());
    std::string prof = !part_arg.empty() ? call(e, "{\"Op\":\"Profile\"}", false) : "";
    if (!prof.empty()) printf("profile: %.240s%s\n", prof.c_str(), prof.size() > 240 ? " ..." : "");
    call(e, "{\"Op\":\"Start\",\"File\":\"System.bin\",\"Function\":0}");

    int messages = 0;
    bool pressed_start = false, saved = false;
    int movies = 0;
    std::string saved_message;
    bool start_hit = false;
    double start_x = 0, start_y = 0;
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
            int button = 14;
            if (baldr) {
                StartHit hit = hit_start(e, Json::parse(frame));
                button = hit.id;
                start_x = hit.x;
                start_y = hit.y;
                start_hit = button >= 0;
            }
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
    bool read_visual = false;
    std::string sys_arc = field_str(prof, "SystemArchive");
    if (nexas_engine_read_file(e, "Config", "Visual.dat", &data, &size) == 0) {
        printf("Visual.dat: %u bytes\n", size);
        nexas_free(data);
        read_visual = true;
    } else if (!part_arg.empty() && !sys_arc.empty() &&
               nexas_engine_read_file(e, sys_arc.c_str(), "Visual.dat", &data, &size) == 0) {
        printf("Visual.dat (%s): %u bytes\n", sys_arc.c_str(), size);
        nexas_free(data);
        read_visual = true;
    }
    if (nexas_engine_rule_mask(e, 1, &data, &size) == 0) {
        printf("Rule01: %u bytes\n", size);
        nexas_free(data);
    }
    call(e, "{\"Op\":\"Close\"}");
    nexas_engine_destroy(e);

    // The player's sound: 16 ms frames, a click each second for the legacy games (through the
    // logos, then on はじめから, title layer 14 at 294, 464, into the first lines with their SE
    // and voice). BALDR SKY gets a click every 250 ms at the dynamic title coordinates found by
    // hit testing until State says CanSave and History is not empty; then clicks stop so the
    // click wait stays open for the save UI checks below. The mixed sound is read after each
    // frame as an audio callback would.
    NexasGame* g = nexas_game_create();
    std::string game_saves = args[2] + "/game";
    int open_rc = part_arg.empty()
                      ? nexas_game_open(g, args[1].c_str(), game_saves.c_str(), (game_saves + "/settings.json").c_str())
                      : nexas_game_open_part(g, args[1].c_str(), part_arg.c_str(), game_saves.c_str(),
                                             (game_saves + "/settings.json").c_str());
    if (open_rc != 0) {
        if (!part_arg.empty() && prof.find("\"Playable\":false") != std::string::npos) {
            printf("game open gated (not playable yet): %s\n", nexas_last_error());
            nexas_game_destroy(g);
            return (open.find("\"Ok\":true") != std::string::npos && read_visual) ? 0 : 2;
        }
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
    const int player_ms = baldr ? 30000 : 20000;
    const int click_every = baldr ? 250 : 1000;
    const double click_x = baldr ? start_x : 320.0;
    const double click_y = baldr ? start_y : 475.0;
    bool story_ready = false;
    int next_click = 0, next_check = 0;
    for (int ms = 0; ms < player_ms; ms += 16, ++frames) {
        nexas_game_step(g, 16);
        const bool click_now = baldr ? ms >= next_click : ms % 1000 == 0;
        if (!story_ready && click_now) {
            if (baldr) next_click = ms + click_every;
            nexas_game_pointer(g, 0, static_cast<float>(click_x), static_cast<float>(click_y), 0);
            nexas_game_pointer(g, 1, static_cast<float>(click_x), static_cast<float>(click_y), 0);
            nexas_game_pointer(g, 2, static_cast<float>(click_x), static_cast<float>(click_y), 0);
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
        if (baldr && !story_ready && ms >= next_check) {
            next_check = ms + 250;
            const auto state = Json::parse(nexas_game_call(g, R"({"Op":"State"})"));
            if (state["CanSave"].as_bool()) {
                const auto capture = Json::parse(nexas_game_call(g, R"({"Op":"Capture","AtChoice":false})"));
                const auto history = Json::parse(nexas_game_call(g, R"({"Op":"History"})"));
                story_ready = capture["Scene"]["WindowVisible"].as_bool() &&
                              !capture["Summary"].as_string().empty() && history.size() > 0;
            }
        }
    }
    bool player_can_save = false, player_history = false, player_saved = false;
    if (baldr) {
        const auto state = Json::parse(nexas_game_call(g, R"({"Op":"State"})"));
        player_can_save = state["CanSave"].as_bool();
        player_history = Json::parse(nexas_game_call(g, R"({"Op":"History"})")).size() > 0;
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
    printf("support: %s\n", support_summary(support).c_str());

    // The save list: save slot 3, verify it through SaveInfo (never print its summary), open the
    // load list, let it slide in, point at the third item, turn the wheel on it (protects slot 3,
    // kept in global.json), and count what it draws.
    const auto save_result = Json::parse(nexas_game_call(g, R"({"Op":"SaveSlot","Slot":3})"));
    const auto save_info = Json::parse(nexas_game_call(g, R"({"Op":"SaveInfo","Slot":3})"));
    player_saved = save_result["Ok"].as_bool() && !save_info.is_null() &&
                   !save_info["Summary"].as_string().empty();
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

    // The save bar in play: the pointer in the right 30 px opens it; hover the first item for
    // its CSaveInfo panel. BALDR SKY measures the bar without an item (y 32, between the up
    // button and the first item) and then over item 0 (y 60), proving both the bar and panel
    // change the draw.
    for (int f = 0; f < 30; ++f) nexas_game_step(g, 16);
    int bar_drawn = 0, play_drawn = 0, panel_drawn = 0;
    {
        const NexasDrawItem* items = nullptr;
        const char* strings = nullptr;
        int32_t size = 0;
        play_drawn = nexas_game_draw(g, &items, &strings, &size);
        if (baldr) {
            nexas_game_pointer(g, 0, 790, 32, -1);
            for (int f = 0; f < 20; ++f) nexas_game_step(g, 16);
            bar_drawn = nexas_game_draw(g, &items, &strings, &size);
            nexas_game_pointer(g, 0, 790, 60, -1);
            for (int f = 0; f < 20; ++f) nexas_game_step(g, 16);
            panel_drawn = nexas_game_draw(g, &items, &strings, &size);
        } else {
            nexas_game_pointer(g, 0, 790, 60, -1);
            for (int f = 0; f < 12; ++f) nexas_game_step(g, 16);
            bar_drawn = nexas_game_draw(g, &items, &strings, &size);
            panel_drawn = bar_drawn;
        }
        nexas_game_pointer(g, 0, 300, 300, -1);
        for (int f = 0; f < 12; ++f) nexas_game_step(g, 16);
    }
    printf("save bar: %d items drawn in play, %d with the bar\n", play_drawn, bar_drawn);
    if (baldr) printf("save panel: %d items drawn with item hover\n", panel_drawn);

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
    if (baldr) {
        const bool panel_changed = bar_drawn != play_drawn && panel_drawn != bar_drawn;
        printf("Baldr player: start hit %d, can save %d, history %d, saved %d, panel changed %d\n",
               start_hit, player_can_save, player_history, player_saved, panel_changed);
        if (!start_hit || !movies || !pressed_start || !restored_ok || !story_ready ||
            !player_can_save || !player_history || !player_saved || !panel_changed ||
            backlog_drawn <= 0)
            return 2;
    }
    return sounding > 0 && drawn > 0 && debug_calls > 0 ? 0 : 2;
}
