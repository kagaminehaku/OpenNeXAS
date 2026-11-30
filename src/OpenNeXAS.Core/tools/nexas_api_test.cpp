// Smoke test for the engine C API: nexas_api_test <game folder> <save folder> [max waits]
// Boots System.bin, presses はじめから on the title (layer 14), plays a few lines through the
// JSON API, then exercises saves, layer pieces and asset reads.
#include "nexas_api.h"

#include <cstdio>
#include <cstring>
#include <string>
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

static int field_int(const std::string& json, const char* key) {
    std::string k = std::string("\"") + key + "\":";
    size_t p = json.find(k);
    return p == std::string::npos ? -999 : std::atoi(json.c_str() + p + k.size());
}

int main() {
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
    std::vector<std::string> args; // not used off Windows
#endif
    if (args.size() < 3) {
        fprintf(stderr, "usage: nexas_api_test <game folder> <save folder> [max waits]\n");
        return 2;
    }
    int max_waits = args.size() > 3 ? std::stoi(args[3]) : 200;

    NexasEngine* e = nexas_engine_create();
    std::string open = call(e, "{\"Op\":\"Open\",\"GameDir\":\"" + esc(args[1]) + "\",\"SaveDir\":\"" + esc(args[2]) + "\"}", false);
    printf("open: %.200s\n", open.c_str());
    call(e, "{\"Op\":\"Start\",\"File\":\"System.bin\",\"Function\":0}");

    int messages = 0;
    bool pressed_start = false, saved = false;
    for (int n = 0; n < max_waits; ++n) {
        std::string w = call(e, "{\"Op\":\"Run\"}", false);
        int kind = field_int(w, "Kind");
        std::string frame = call(e, "{\"Op\":\"Frame\",\"Skipping\":false,\"BgmPlaying\":true}", false);
        if (kind == 0) { // click
            ++messages;
            if (messages <= 3 || messages % 50 == 0) printf("[%d] msg %d: %.300s\n", n, messages, frame.c_str());
            if (messages == 20 && !saved) {
                call(e, "{\"Op\":\"Save\",\"Slot\":99,\"AtChoice\":false}");
                call(e, "{\"Op\":\"SaveInfo\",\"Slot\":99}");
                saved = true;
            }
            call(e, "{\"Op\":\"Resume\"}", false);
        } else if (kind == 1) { // time
            call(e, "{\"Op\":\"Resume\"}", false);
        } else if (kind == 2) { // choice
            printf("[%d] choice: %.300s\n", n, frame.c_str());
            call(e, "{\"Op\":\"Resume\",\"Value\":0}");
        } else if (kind == 4) { // button
            printf("[%d] button wait: %.400s\n", n, frame.c_str());
            if (pressed_start) break;
            pressed_start = true;
            call(e, "{\"Op\":\"Hit\",\"X\":400,\"Y\":300}");
            call(e, "{\"Op\":\"Resume\",\"Value\":14}");
        } else {
            printf("[%d] stop: %s\n", n, w.c_str());
            break;
        }
    }
    printf("messages: %d\n", messages);

    call(e, "{\"Op\":\"Pieces\",\"File\":\"Interface.spm\",\"Frame\":0}");
    call(e, "{\"Op\":\"Button\",\"Row\":120}");
    call(e, "{\"Op\":\"History\"}", false);
    call(e, "{\"Op\":\"Load\",\"Slot\":99}");
    call(e, "{\"Op\":\"Frame\",\"Skipping\":false,\"BgmPlaying\":false}");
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
    return 0;
}
