// Majikoi S (2012, Generation::MajikoiS) builtin dispatcher.
// Phase A: ONLY DATA-proven builtins from ref code/majikoi_s/builtin_map.md (264 scripts in Update3.pac).
// Everything unproven remains unhandled and is tracked in ref code/majikoi_s/open-questions.md.
#include "script_vm.h"
#include "vm/script_vm_shared.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>

namespace nexas {
namespace {

// UTF-8 codepoint helpers: ScriptProgram converts CP932 strings to UTF-8, so 1 UTF-8 codepoint ==
// 1 Shift-JIS character (DBCS lead+trail pair or ASCII byte), matching S's character-indexed string
// builtins 0x1a8..0x1ac (DATA: "燕@Girl" -> find("@") == 1, erase(0, 2) == "Girl").
std::vector<size_t> utf8_offsets(const std::string& s) {
    std::vector<size_t> off;
    for (size_t i = 0; i < s.size();) {
        off.push_back(i);
        unsigned char c = static_cast<unsigned char>(s[i]);
        size_t step = (c < 0x80) ? 1 : (c < 0xE0) ? 2 : (c < 0xF0) ? 3 : 4;
        i += std::min(step, s.size() - i);
    }
    off.push_back(s.size());
    return off;
}

std::string lower_ascii_s(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

} // namespace

bool ScriptVm::call_builtin_majikoi_s(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    argc = std::min(argc, static_cast<int>(args_.size()));
    std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);

    const int n = static_cast<int>(args.size());
    auto I = [&](int i) { return i < n ? args[i].value : 0; };
    auto S = [&](int i) -> const std::string& {
        static const std::string empty;
        if (i >= n) return empty;
        return args[i].is_string ? resolve_str(prog, args[i].value) : empty;
    };
    auto effect_args = [&](int i) {
        ImageEffect e;
        if (i < n) e = ImageEffect{I(i), i + 1 < n ? I(i + 1) : 100, i + 2 < n ? I(i + 2) : 100, i + 3 < n ? I(i + 3) : 100};
        return e;
    };

    r_[0] = 0;
    switch (id) {
    // --- System & flow ---
    case 0x000: // DATA: LoadSystemTable(file) — System.bin #0 @5 ("System.dat")
        scene_.system_table = S(0);
        break;
    case 0x001: { // DATA: ResetScene() — EventMode.bin #0, ReplayMode.bin #0, System.bin #11
        bool menus = scene_.menus_enabled, cursor = scene_.cursor_hidden;
        auto audio = std::move(scene_.pending_audio);
        auto history = std::move(scene_.history);
        scene_.reset();
        scene_.menus_enabled = menus;
        scene_.cursor_hidden = cursor;
        scene_.pending_audio = std::move(audio);
        scene_.history = std::move(history);
        sys_vars_.clear();
        busy_.clear();
        break;
    }
    case 0x002: // DATA: Quit(from_title) — System.bin #13 (1), #1 (0)
        scene_.menu_arg = n > 0 ? I(0) : -1;
        if (I(0) == 0) { wait = end(); return true; }
        wait = {WaitKind::SystemMenu, static_cast<int>(builtin::Quit)};
        return true;
    case 0x003: // DATA: PlayMovie(file, vol, ?, ?) — a1_0500_0.bin ("...mpg", 100, 0, 1)
        scene_.movie_file = S(0);
        scene_.movie_volume = I(1);
        if (!scene_.movie_file.empty()) { wait = {WaitKind::Movie, 0}; return true; }
        break;
    case 0x004: { // DATA: Random(n) — System.bin #0 (99)/(10)/(2); MSVC rand() formula UNVERIFIED (matches Majikoi 1)
        int m = I(0);
        random_seed = random_seed * 0x343fd + 0x269ec3;
        int v = static_cast<int>((random_seed >> 16) & 0x7fff);
        r_[0] = m > 0 ? v % m : 0;
        break;
    }
    case 0x005: // DATA: Wait(time, mode) — a1_0500_0.bin (830, 0), (200, 1); mode semantics UNVERIFIED
        if (I(0) > 0) {
            wait = {WaitKind::Time, time_ms(I(0)), I(1)};
            return true;
        }
        break;
    case 0x009: { // DATA: GetLocalTime(y,m,d,h,min,s) -> sys_vars — System.bin #0 @639 read by 0x04b(0..2)
        std::time_t t = std::time(nullptr);
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &t);
#else
        localtime_r(&t, &local);
#endif
        int parts[6] = {local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec};
        for (int i = 0; i < std::min(n, 6); ++i)
            if (I(i) >= 0) sys_vars_[I(i)] = parts[i];
        break;
    }
    case 0x013: // DATA: OpenLoadMenu() — System.bin #13 @2836
        wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenLoadMenu)};
        return true;
    case 0x014: // DATA: OpenConfig() — System.bin #13 @2843, #2 @20638
        wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenConfig)};
        return true;
    case 0x015: { // DATA: OpenExtraMode(mode, tab) — System.bin #14 (1,-1), ReplayMode #1 (4,-1), EventMode #1 (8,-1)
        int mapped = I(0) == 1 ? builtin::OpenCgMode : I(0) == 2 ? builtin::OpenMusicMode
                   : I(0) == 4 ? builtin::OpenReplayMode : builtin::OpenEventMode;
        scene_.menu_arg = I(0);
        wait = {WaitKind::SystemMenu, mapped};
        return true;
    }
    case 0x01d: // DATA: SaveChoicePoint(slot, msg) — a1_0500_0.bin #0, a1_0600_0.bin #513
        if (!replay) {
            scene_.autosave = true;
            wait = {WaitKind::Time, 0};
            return true;
        }
        break;
    case 0x022: // DATA: OpenUrl(url, a, b) — System.bin survey link; safe no-op
        break;
    case 0x03d: { // DATA: JumpFile(file, func, args...) — 627 calls across 260 files
        std::string target_name = S(0);
        int fn = I(1);
        const ScriptProgram* target = loader_(target_name);
        if (!target) {
            log("0x03d: cannot load " + target_name);
            wait = end();
            return true;
        }
        auto it = target->functions.find(fn);
        if (it == target->functions.end()) {
            log("0x03d: " + target_name + " has no function " + std::to_string(fn));
            wait = end();
            return true;
        }
        calls_.clear();
        enter(target);
        auto params = target->function_params.find(fn);
        auto defs = target->function_defaults.find(fn);
        if (params != target->function_params.end()) {
            for (size_t i = 0; i < params->second.size(); ++i) {
                int val = 2 + i < args.size() ? args[2 + i].value : 99999;
                if (val == 99999 && defs != target->function_defaults.end() && i < defs->second.size())
                    val = defs->second[i];
                (*vars_)[params->second[i]] = val;
            }
        }
        pc_ = it->second + 1;
        if (lower_ascii_s(target_name) == "system.bin") {
            scene_.images.clear();
            scene_.buttons.clear();
            scene_.stands.clear();
            scene_.choices.clear();
            scene_.window_visible = false;
        }
        break;
    }
    case 0x03e: { // DATA: JumpEvent(event_row, args...) — EventMode.bin #0 @66
        if (!event_entry) break;
        auto [file, fn] = event_entry(I(0));
        if (file.empty()) break;
        if (!start(file, fn)) { wait = end(); return true; }
        break;
    }
    case 0x03f: { // DATA: JumpLocal(func, args...) — System.bin #0->#12, #13->#100/#14/#11, story jumps
        int fn = I(0);
        auto it = prog.functions.find(fn);
        if (it == prog.functions.end()) {
            log("0x03f: " + prog.name + " has no function " + std::to_string(fn));
            wait = end();
            return true;
        }
        auto params = prog.function_params.find(fn);
        auto defs = prog.function_defaults.find(fn);
        if (params != prog.function_params.end()) {
            for (size_t i = 0; i < params->second.size(); ++i) {
                int val = 1 + i < args.size() ? args[1 + i].value : 99999;
                if (val == 99999 && defs != prog.function_defaults.end() && i < defs->second.size())
                    val = defs->second[i];
                (*vars_)[params->second[i]] = val;
            }
        }
        pc_ = it->second + 1;
        break;
    }
    case 0x040: { // DATA: CallFile(file, func, args...) — System.bin #15/#31/#1 ("Y4_0000_0.bin", ...)
        const ScriptProgram* target = loader_(S(0));
        if (target) call_function(target, I(1), args, 2);
        else log("0x040: cannot load " + S(0));
        break;
    }
    case 0x041: // DATA: CallLocal(func, args...) — System.bin #0->#19, #12->#10, #31->#32 (return via 0x042)
        call_function(&prog, I(0), args, 1);
        break;
    case 0x042: // DATA: ReturnFile() — System.bin #10/#19/#32/#34
        if (!return_from_function()) { wait = end(); return true; }
        if (callback_depth_ >= 0 && static_cast<int>(calls_.size()) < callback_depth_) {
            wait = {WaitKind::Time, 0};
            return true;
        }
        break;

    // --- Variables & flags (DATA: paired setters/getters) ---
    case 0x04a: // DATA: SetSysVar(idx, val)
        sys_vars_[I(0)] = I(1);
        break;
    case 0x04b: // DATA: GetSysVar(idx)
        r_[0] = read_sys_var(I(0));
        break;
    case 0x04c: // DATA: SetGlobalFlag(idx, val, save) — paired with 0x04d
        global_.flags[I(0)] = I(1);
        break;
    case 0x04d: // DATA: GetGlobalFlag(idx)
        r_[0] = read_global_flag(I(0));
        break;
    case 0x04e: // DATA: SetGlobalList4e(idx, val, save)
    case 0x050: // DATA: SetGlobalList50(idx, val, save)
    case 0x052: // DATA: SetGlobalList52(idx, val, save)
    case 0x054: // DATA: SetEventSeen(row, val, save)
        global_.lists[static_cast<int>(id)][I(0)] = I(1);
        break;
    case 0x053: // DATA: GetGlobalList52(idx)
    case 0x055: // DATA: GetEventSeen(row)
        r_[0] = read_global_list(static_cast<int>(id) - 1, I(0));
        break;

    // --- Choices, buttons & messages ---
    case 0x056: { // DATA: AddChoice(slot, text, flags) — a1_0600_0.bin #513; empty string clears slot
        const std::string& raw = S(1);
        if (raw.empty()) {
            scene_.choices.erase(std::remove_if(scene_.choices.begin(), scene_.choices.end(),
                                                [&](const Choice& o) { return o.value == I(0); }),
                                 scene_.choices.end());
            break;
        }
        Choice c{I(0), utf32_to_utf8(MessageText::parse(raw).text)};
        auto it = std::find_if(scene_.choices.begin(), scene_.choices.end(), [&](const Choice& o) { return o.value >= c.value; });
        if (it != scene_.choices.end() && it->value == c.value) *it = std::move(c);
        else scene_.choices.insert(it, std::move(c));
        break;
    }
    case 0x057: // DATA: RunChoice(cancel, def, autosave, timeout) -> selected slot
        if (!scene_.choices.empty()) {
            scene_.choice_cancel = (I(0) & 0xff) != 0;
            scene_.choice_default = I(1);
            wait = {WaitKind::Choice, time_ms(I(3))}; // UNVERIFIED: arg order a2/a3
            return true;
        }
        r_[0] = 0;
        break;
    case 0x058: { // DATA: WaitButton(text, cb_fn, cancel, ...) -> clicked layer id (System.bin #13/#14/#19/#21/#31/#33)
        for (auto it = scene_.buttons.begin(); it != scene_.buttons.end();)
            it = scene_.images.count(*it) ? std::next(it) : scene_.buttons.erase(it);
        scene_.button_function = n > 1 ? I(1) : -1;
        scene_.button_cancel = n > 2;
        if (!scene_.buttons.empty()) { wait = {WaitKind::Button, 0}; return true; }
        r_[0] = -1;
        break;
    }
    case 0x05a: // DATA: MessageWindow(style) — 58,534 calls before 0x05d
        scene_.window_visible = true;
        scene_.window_plain = I(0);
        break;
    case 0x05b: // DATA: ClearMessage() — 14,212 calls before scene changes
        scene_.window_visible = false;
        scene_.speaker.clear();
        scene_.face_row = -1;
        scene_.face_file.clear();
        scene_.message = {};
        break;
    case 0x05d: // DATA: Message(char_id, face_row, name, text) — 58,534 calls
        return show_message(I(0), I(1), S(2), S(3), wait);
    case 0x05e: // DATA: AppendMessage(text) — 42 calls
        return append_message(S(0), wait);

    // --- Background & stands ---
    case 0x06d: // DATA: Background(visual_row, filter, p1, p2, p3) — 8,630 calls
        scene_.background_row = I(0);
        scene_.background_drawn = false;
        scene_.background_effect = effect_args(1);
        if (I(0) >= 0) global_.seen_visuals.insert(I(0));
        break;
    case 0x06e: // DATA: ClearBackground() — EventMode.bin #1, ReplayMode.bin #1
        scene_.background_row = -1;
        scene_.background_drawn = false;
        break;
    case 0x07f: // DATA: TransitionFade(time, noWait) — 10,079 calls (visual style UNVERIFIED)
    case 0x0a5: { // DATA: TransitionRule(time, rule, noWait) — 10,013 calls (visual style UNVERIFIED)
        int no_wait = id == 0x07f ? I(1) : I(2);
        int ms = screen_ms(I(0));
        if (start_effect(Busy::Screen, 0, 0, ms, no_wait == 0, wait)) return true;
        break;
    }
    case 0x0b5: { // DATA: ScreenShake(time, flags, amp, period, wait) — 7,179 calls
        int ms = I(0) == 0 ? 0 : time_ms(I(0));
        if (start_effect(Busy::Screen, 0, 2, ms, I(4) != 0, wait)) return true;
        break;
    }
    case 0x0e2: { // DATA: ShowStand(slot, row, dir, time, noWait, filter, p1, p2, p3) — 24,150 calls
        StandState& st = scene_.stands[I(0)];
        st.slot = I(0);
        st.row = I(1);
        st.effect = effect_args(5);
        int ms = stand_ms(I(3));
        if (start_effect(Busy::Stand, I(0), 0, ms, I(4) == 0, wait)) return true;
        break;
    }
    case 0x0e4: { // DATA: HideStand(slot|-1, dir, time, noWait) — 2,107 calls
        if (I(0) < 0) { scene_.stands.clear(); scene_.stand_offsets.clear(); }
        else { scene_.stands.erase(I(0)); scene_.stand_offsets.erase(I(0)); }
        int ms = stand_ms(I(2));
        if (start_effect(Busy::Stand, I(0), 0, ms, I(3) == 0, wait)) return true;
        break;
    }
    case 0x0e5: { // DATA: MoveStand(fromSlot, toSlot, time|ease, noWait) — 2,386 calls
        auto it = scene_.stands.find(I(0));
        if (it != scene_.stands.end()) {
            StandState st = it->second;
            st.slot = I(1);
            scene_.stands.erase(it);
            scene_.stands[I(1)] = st;
        }
        int ms = stand_ms(I(2));
        if (start_effect(Busy::Stand, I(1), 1, ms, I(3) == 0, wait)) return true;
        break;
    }
    case 0x0e6: // DATA: ChangeStandFace(slot, face, filter, p1, p2, p3) — 634 calls
        if (auto it = scene_.stands.find(I(0)); it != scene_.stands.end()) {
            it->second.row = I(1);
            it->second.effect = effect_args(2);
        }
        break;
    case 0x0e8: // DATA: EraseStand(slot|-1, finish) — 8,545 calls
        if (I(0) < 0) { scene_.stands.clear(); scene_.stand_offsets.clear(); }
        else { scene_.stands.erase(I(0)); scene_.stand_offsets.erase(I(0)); }
        break;
    case 0x0e9: // DATA: OffsetStand(slot, time, dx, dy, queued, wait) — 11,530 calls
        scene_.stand_offsets[I(0)].x = I(2);
        scene_.stand_offsets[I(0)].y = I(3);
        scene_.stand_offsets[I(0)].move_ms = stand_ms(I(1));
        if (start_effect(Busy::Stand, I(0), 1, stand_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    case 0x0fc: // DATA: FadeStand(slot, time, mode, val%, queued, wait) — 25,570 calls
        if (start_effect(Busy::Stand, I(0), 0xe, stand_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    case 0x0fe: // DATA: WaitStand(slot|-1, finishNow) — 921 calls
        if (wait_effects(Busy::Stand, I(0), -1, I(1) != 0, wait)) return true;
        break;
    case 0x10e: // DATA: GetStandCharId(stand_row) -> char_id — m3_0803_0.bin
        r_[0] = stand_char_id ? stand_char_id(I(0)) : 0;
        break;
    case 0x115: // DATA: GetStandX(slot) — 3,240 calls
        r_[0] = scene_.stand_offsets.count(I(0)) ? scene_.stand_offsets[I(0)].x : 0;
        break;
    case 0x116: // DATA: GetStandY(slot) — 3,240 calls
        r_[0] = scene_.stand_offsets.count(I(0)) ? scene_.stand_offsets[I(0)].y : 0;
        break;
    case 0x119: // DATA: StandExists(slot) — m3_0803_0.bin
        r_[0] = scene_.stands.count(I(0)) ? 1 : 0;
        break;

    // --- Image layers & buttons ---
    case 0x11c: { // DATA: ShowImage(layer, file, x, y, flags, filter, p1, p2, p3) — 6,416 calls
        ImageLayer layer;
        layer.file = S(1);
        layer.x = I(2);
        layer.y = I(3);
        layer.flags = I(4);
        layer.effect = effect_args(5);
        scene_.images[I(0)] = std::move(layer);
        break;
    }
    case 0x11d: { // DATA: ShowSpm(layer, spm_file, anim, x, y, flags) — 469 calls
        ImageLayer layer;
        layer.file = S(1);
        layer.frame = I(2);
        layer.x = I(3);
        layer.y = I(4);
        layer.flags = I(5);
        scene_.images[I(0)] = std::move(layer);
        break;
    }
    case 0x125: { // DATA: ShowImageByVisualId(layer, visual_row, x, y, flags, filter, p1, p2, p3) — 110 calls
        ImageLayer layer;
        layer.file = "#" + std::to_string(I(1));
        layer.x = I(2);
        layer.y = I(3);
        layer.flags = I(4);
        layer.effect = effect_args(5);
        scene_.images[I(0)] = std::move(layer);
        if (I(1) >= 0) global_.seen_visuals.insert(I(1));
        break;
    }
    case 0x127: { // DATA: ReplaceImage/ShowNmv(layer, file, x, y, flags) — 1,067 calls
        ImageLayer& layer = scene_.images[I(0)];
        layer.file = S(1);
        layer.x = I(2);
        layer.y = I(3);
        layer.flags = I(4);
        break;
    }
    case 0x128: // DATA: RemoveImage(layer|-1, finish) — 11,720 calls
        if (I(0) < 0) { scene_.images.clear(); scene_.buttons.clear(); }
        else { scene_.images.erase(I(0)); scene_.buttons.erase(I(0)); }
        break;
    case 0x129: // DATA: MoveLayer(layer, time|ease, x, y, queued, wait) — 9,039 calls
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            it->second.x = I(2);
            it->second.y = I(3);
        }
        if (start_effect(Busy::Layer, I(0), 1, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    case 0x12d: // DATA: ScaleLayer(layer, time|ease, sx%, sy%, queued, wait) — 3,034 calls
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            it->second.scale_x = I(2) / 100.0;
            it->second.scale_y = I(3) / 100.0;
        }
        if (start_effect(Busy::Layer, I(0), 5, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    case 0x12f: // DATA: RotateLayer(layer, time|ease, angle, queued, wait) — 374 calls
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) it->second.angle = I(2);
        if (start_effect(Busy::Layer, I(0), 6, time_ms(I(1)), I(4) != 0, wait)) return true;
        break;
    case 0x132: // DATA: TurnLayer(layer, time|ease, yaw, pitch, queued, wait) — 3,265 calls
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            it->second.yaw = I(2);
            it->second.pitch = I(3);
        }
        if (start_effect(Busy::Layer, I(0), 8, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    case 0x13e: // DATA: FadeLayer(layer, time|ease, mode, val%, queued, wait) — 4,674 calls
        if (start_effect(Busy::Layer, I(0), 0x10, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    case 0x146: // DATA: RegisterButton(layer, str, clickable, enabled, ?) — System.bin 60 calls
        if (I(2) != 0 && I(3) != 0) scene_.buttons.insert(I(0));
        else scene_.buttons.erase(I(0));
        break;
    case 0x149: // DATA: WaitLayer(layer, finishNow) — 2,100 calls
        if (wait_effects(Busy::Layer, I(0), -1, I(1) != 0, wait)) return true;
        break;
    case 0x161: // DATA: GetLayerX(layer) — 904 calls
        r_[0] = scene_.images.count(I(0)) ? scene_.images[I(0)].x : 0;
        break;
    case 0x162: // DATA: GetLayerY(layer) — 904 calls
        r_[0] = scene_.images.count(I(0)) ? scene_.images[I(0)].y : 0;
        break;
    case 0x167: // DATA: GetLayerWidth(layer) — 4,626 calls (headless returns 0; UNVERIFIED asset size query)
    case 0x168: // DATA: GetLayerHeight(layer) — 4,626 calls (headless returns 0; UNVERIFIED asset size query)
        r_[0] = 0;
        break;
    case 0x169: // DATA: LayerExists(layer) — o2_0926_8.bin
        r_[0] = scene_.images.count(I(0)) ? 1 : 0;
        break;

    // --- Audio (DATA: BGM & SE macros in a1_0500_0.bin + System.bin) ---
    case 0x17d: // DATA: PlayBgmNow(row, fade, ?, vol, ?) — System.bin 43 calls
        scene_.pending_audio.push_back({AudioKind::Bgm, 0, true, std::to_string(I(0)), I(3), true, time_ms(I(1))});
        current_bgm_row_ = I(0);
        break;
    case 0x17e: // DATA: PlayBgm(row, fade, vol, ?, pan, pitch, ?) — 3,934 calls
        scene_.pending_audio.push_back({AudioKind::Bgm, 0, true, std::to_string(I(0)), I(2), true, time_ms(I(1))});
        current_bgm_row_ = I(0);
        break;
    case 0x17f: // DATA: StopBgm(fade, wait) — 7,913 calls
        scene_.pending_audio.push_back({AudioKind::Bgm, 0, false, "", 0, false, time_ms(I(0))});
        current_bgm_row_ = -1;
        break;
    case 0x180: // DATA: FadeBgmVolume(time, vol) — 3,960 calls (proven from a1_0500_0.bin BGM macro)
        scene_.pending_audio.push_back({AudioKind::BgmVolume, 0, false, "", I(1), false, time_ms(I(0))});
        break;
    case 0x189: // DATA: PlaySe(file, fade, loop, vol, wait) — System.bin #21
        scene_.pending_audio.push_back({AudioKind::Se, -1, true, S(0), I(3), I(2) != 0, time_ms(I(1))});
        break;
    case 0x18b: // DATA: PlaySeChannelEx(ch, name, fade, vol, ?, pan, pitch, once) — 6,643 calls
        if (!S(1).empty())
            scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), I(3), I(0) >= 0 && I(7) == 0, time_ms(I(2))});
        break;
    case 0x18c: // DATA: StopSe(ch|-1, fade, wait) — 6,484 calls
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 0, false, time_ms(I(1))});
        break;
    case 0x190: // DATA: StopSeNow(ch|-1) — 46 calls
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 0, false, 0});
        break;
    case 0x1a4: // DATA: PlayNamedVoice(file) — System.bin boot/title voices
        if (!S(0).empty())
            scene_.pending_audio.push_back({AudioKind::Voice, 0, true, S(0), 100, false, 0});
        break;
    case 0x1a5: // DATA: StopSystemVoice() — System.bin
        scene_.pending_audio.push_back({AudioKind::Voice, 0, false, "", 0, false, 0});
        break;
    case 0x1a6: // DATA: WaitNamedVoice() — System.bin #0 (headless: no audio duration wait)
        break;

    // --- String functions (DATA: 0x1a8..0x1ac) ---
    case 0x1a8: { // DATA: StrInsert(s, ins, pos) -> dyn_str
        const std::string s = S(0);
        const std::string ins = S(1);
        auto off = utf8_offsets(s);
        int chars = static_cast<int>(off.size()) - 1;
        int p = std::clamp(I(2), 0, chars);
        r_[0] = alloc_str(s.substr(0, off[p]) + ins + s.substr(off[p]));
        break;
    }
    case 0x1a9: { // DATA: StrErase(s, pos, len) -> dyn_str — 58,534 calls ("燕@Girl" -> "Girl")
        const std::string s = S(0);
        auto off = utf8_offsets(s);
        int chars = static_cast<int>(off.size()) - 1;
        int p = std::clamp(I(1), 0, chars);
        int e = std::clamp(p + std::max(0, I(2)), 0, chars);
        r_[0] = alloc_str(s.substr(0, off[p]) + s.substr(off[e]));
        break;
    }
    case 0x1aa: { // DATA: StrSubstr(s, pos, len) -> dyn_str — 58,534 calls ("@vS050..." -> "050")
        const std::string s = S(0);
        auto off = utf8_offsets(s);
        int chars = static_cast<int>(off.size()) - 1;
        int p = std::clamp(I(1), 0, chars);
        int e = std::clamp(p + std::max(0, I(2)), 0, chars);
        r_[0] = alloc_str(s.substr(off[p], off[e] - off[p]));
        break;
    }
    case 0x1ab: { // DATA: StrFind(s, sub) -> char_index|-1 — 117,068 calls ("@v", "@")
        const std::string& s = S(0);
        const std::string& sub = S(1);
        if (sub.empty()) { r_[0] = 0; break; }
        size_t pos = s.find(sub);
        if (pos == std::string::npos) { r_[0] = -1; break; }
        auto off = utf8_offsets(s);
        auto it = std::lower_bound(off.begin(), off.end(), pos);
        r_[0] = static_cast<int>(it - off.begin());
        break;
    }
    case 0x1ac: { // DATA: StrLen(s) -> char_count — System.bin #0 @1639
        auto off = utf8_offsets(S(0));
        r_[0] = static_cast<int>(off.size()) - 1;
        break;
    }

    default:
        ++unhandled_[id];
        break;
    }
    return false;
}

} // namespace nexas
