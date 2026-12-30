// BALDR FORCE EXE's builtins (BaldrForce.exe dispatcher 0x4653b7), over the state of Parfait's engine (force.h).
#include "force.h"
#include "script_vm.h"
#include "vm/script_vm_shared.h"

#include <algorithm>

namespace nexas {
namespace {

int frames_ms(int frames) { return frames * 1000 / 30; } // it draws 30 a second

} // namespace

bool ScriptVm::call_builtin_force(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    using namespace force;
    argc = std::min(argc, static_cast<int>(args_.size()));
    const std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);
    const int n = static_cast<int>(args.size());
    auto I = [&](int i) { return i < n ? args[i].value : 0; };
    auto S = [&](int i) -> const std::string& {
        static const std::string empty;
        return i < n && args[i].is_string ? prog.str(args[i].value) : empty;
    };
    // How long a change of `step` of 256 a frame takes; the setting halves the step or doubles it.
    auto steps = [&](int step) {
        if (step >= 256) return 0;
        if (step != 0) step = force_fade_speed == 0 ? std::max(1, step / 2) : force_fade_speed == 2 ? step * 2 : step;
        return (255 + std::max(1, step)) / std::max(1, step);
    };
    auto background = [&](int row) {
        scene_.background_row = row;
        scene_.background_drawn = false;
        if (row >= 0) global_.seen_visuals.insert(row);
    };
    auto change = [&](int kind, bool closes, bool white, int frames, int dir = 0) {
        const int ms = frames_ms(frames);
        scene_.transition_ms = ms;
        scene_.transition_rule = 0;
        scene_.transition_kind = kind;
        scene_.transition_mode = (closes ? 2 : 0) + (white ? 1 : 0);
        scene_.transition_dir = dir;
        scene_.transition_arg2 = scene_.transition_easing = 0;
        scene_.transition_closes = closes;
        scene_.curtain_closed = scene_.screen_covered = closes;
        scene_.curtain_color = white ? 0xffffffu : 0;
        scene_.transition_zoom_x = scene_.transition_zoom_y = 256;
        scene_.transition_cx = 320, scene_.transition_cy = 240;
        return start_effect(Busy::Screen, 0, 0, ms, true, wait);
    };
    auto jump = [&](const std::string& file, int function) {
        const ScriptProgram* next = file.empty() ? &prog : loader_(file);
        const auto it = next ? next->functions.find(function) : std::map<int, int>::const_iterator();
        if (!next || it == next->functions.end()) {
            log("no function " + std::to_string(function) + " in " + (file.empty() ? prog.name : file));
            ended_ = true;
            wait = {WaitKind::Ended, 0};
            return true;
        }
        calls_.clear();
        expr_stack_.clear();
        args_.clear();
        last_line_ = -1;
        enter(next);
        pc_ = it->second + 1;
        return false;
    };
    auto stand = [&](int slot, int row, bool change_it, bool waits) {
        const auto old = scene_.stands.find(slot);
        if ((old != scene_.stands.end()) != change_it) return false;
        const int ms = stands_still() ? 0 : frames_ms(change_it ? 4 : 8); // 0x49b6c0: 32 of 256 a frame, 64 for a change
        StandState st;
        st.row = row;
        st.slot = slot;
        st.fade_ms = ms;
        st.effect = scene_.background_effect;
        st.spawn_order = change_it ? old->second.spawn_order : ++scene_.stand_spawn_serial;
        scene_.stands[slot] = st;
        return start_effect(Busy::Stand, slot, 0, ms, waits, wait);
    };
    auto effect = [&](int slot, int type, std::initializer_list<int> values) {
        SceneState::ParfaitEffect fx;
        fx.slot = slot;
        fx.type = type;
        std::copy(values.begin(), values.end(), fx.args);
        fx.serial = ++scene_.parfait_effect_serial;
        scene_.parfait_effects[slot] = fx;
    };
    auto play = [&](int frames, int number = 0) { // something that plays by itself
        effect(ShowSlot, Show | static_cast<int>(id), {number, frames});
        wait = {WaitKind::Time, frames_ms(frames), 0};
        return true;
    };
    auto flashback = [&](int v1, int v2, int v3) { // 0x4e70: grey with less blue; 0x4e74: with less red
        ImageEffect fx;
        if (v1 != 0) fx.flags = 8 | ImageEffect::LegacyAvgGreyFlag, fx.v1 = v1, fx.v2 = v2, fx.v3 = v3;
        scene_.background_effect = fx;
        for (auto& [slot, st] : scene_.stands) st.effect = fx;
    };
    auto music = [&](int row, int fade_ms) {
        global_.lists[0x164][row] = 1;
        if (row == current_bgm_row_) return;
        const bool loops = !bgm_loop_start || bgm_loop_start(row) >= 0;
        scene_.pending_audio.push_back({AudioKind::Bgm, row, true, "", 100, loops, fade_ms});
        current_bgm_row_ = row;
        bgm_started_ = now();
    };
    auto music_stops = [&](int fade_ms) {
        current_bgm_row_ = -1;
        scene_.pending_audio.push_back({AudioKind::Bgm, 0, false, "", 0, false, fade_ms});
    };
    auto sound = [&](int channel, const std::string& file, bool loop) {
        scene_.pending_audio.push_back({AudioKind::Se, channel, true, file, 100, loop, 0});
        scene_.looping_se.erase(channel);
        if (loop) scene_.looping_se[channel] = {file, 100, 100};
        play_se(channel, file, loop);
    };
    auto sound_stops = [&](int channel) {
        scene_.pending_audio.push_back({AudioKind::Se, channel, false, "", 0, false, 0});
        scene_.looping_se.erase(channel);
        VmWait ignore;
        wait_effects(Busy::Se, channel, -1, true, ignore);
    };
    auto windows_open = [&] {
        scene_.window_visible = std::any_of(scene_.text_windows.begin(), scene_.text_windows.end(),
                                            [](const auto& w) { return w.first < ItemWindow; });
    };
    auto choose = [&](std::vector<Choice> choices) {
        scene_.choices = std::move(choices);
        scene_.stop_auto = scene_.stop_skip = true;
        wait = {WaitKind::Choice, 0};
        return true;
    };
    auto screen = [&] {
        wait = {WaitKind::SystemMenu, static_cast<int>(id)};
        return true;
    };

    r_[0] = 0;
    if (id < LocalGet) scene_.parfait_effects.erase(ShowSlot);
    switch (id) {
    case LocalGet: case LocalSet: {
        int& v = sys_vars_[FirstLocal + I(id == LocalGet ? 0 : 1)];
        if (id == LocalSet) v = I(0);
        r_[0] = v;
        break;
    }
    // --- The game around the story ---
    case 0x00: // the maker's name, then the film (0x48acd0)
        scene_.movie_file = "Opening.mpg";
        scene_.movie_volume = 100;
        scene_.movie_start_ms = 0;
        wait = {WaitKind::Movie, 0};
        return true;
    case 0x02: // the title
        reset_scene_for_title();
        scene_.text_windows.clear();
        scene_.database = {};
        flashback(0, 0, 0);
        sys_vars_[Replaying] = 0;
        return screen();
    case 0x03: case 0x04: case 0x07: return screen(); // the pictures, the scenes, the music
    case 0x05: {
        char file[24];
        std::snprintf(file, sizeof file, "Replay%02d.bin", I(0) + 1);
        reset_scene_for_title();
        if (jump(file, 0)) return true;
        sys_vars_[Replaying] = I(0) + 1;
        break;
    }
    case 0x06:
        reset_scene_for_title();
        scene_.text_windows.clear();
        flashback(0, 0, 0);
        if (jump("Title.bin", 2)) return true;
        sys_vars_[Replaying] = 0;
        break;
    case 0x0a: return jump("Title.bin", 4);
    case 0x0b:
        scene_.quit_requested = true;
        ended_ = true;
        wait = {WaitKind::Ended, 0};
        return true;
    case 0x0c: // before a fight: the weapons, the saves (0x465846)
        scene_.text_windows.erase(ItemWindow);
        scene_.menu_arg = -1;
        return screen();
    case 0x0e: return screen(); // a fight is lost: try it again or give up (0x4659b8)
    // --- The database (0x470a60) ---
    case 0x0f:
        scene_.database = {};
        scene_.database.open = true;
        wait = {WaitKind::Time, frames_ms(48), 0};
        return true;
    case 0x10:
        scene_.database.entries.clear();
        for (int i = 0; i < 16; ++i)
            if (I(i) >= 0) scene_.database.entries.push_back(I(i));
        scene_.database.prompt = 0;
        ++scene_.database.serial;
        wait = {WaitKind::Time, frames_ms(24), 0};
        return true;
    case 0x11: return screen(); // one is chosen and read
    case 0x12: scene_.database = {}; break;
    case 0x13: r_[0] = scene_.database.chosen; break;
    case 0x14:
        ++scene_.database.serial;
        if (I(0) == 5) { // the sixth is opened by itself
            if (scene_.database.entries.size() > 5) scene_.database.chosen = scene_.database.entries[5], scene_.database.page = 0;
        } else if (I(0) >= 6) { // somebody else has taken it over
            scene_.database.picture = I(0) == 7 ? -1 : std::max(0, I(0) - 8);
        } else {
            scene_.database.level = I(0);
            scene_.database.prompt = 0;
            wait = {WaitKind::Time, frames_ms(32), 0};
            return true;
        }
        break;
    case 0x15: case 0x16: case 0x17:
        scene_.database.prompt = static_cast<int>(id) - 0x14;
        ++scene_.database.serial;
        wait = {WaitKind::Time, frames_ms(id == 0x15 ? 20 : 88), 0};
        return true;
    case 0x18: scene_.question = S(0); return screen();
    case 0x19: // "save?", or the saves at once
        if (sys_vars_[Replaying]) break;
        scene_.menu_arg = I(0);
        return screen();
    case 0x1a: flashback(100, 100, 78); break; // 200 of 256
    case 0x1c: flashback(62, 100, 100); break; // 160 of 256
    case 0x1b: case 0x1d: flashback(0, 0, 0); break;
    case 0x1e: { // a weapon is made
        const std::string made = net_arms ? net_arms(id) : std::string();
        if (made.empty()) break;
        sound(0, "System09.wav", false);
        scene_.text_windows[ItemWindow].source = "『" + made + "』の開発が完了しました";
        wait = {WaitKind::Click, 0};
        return true;
    }
    case 0x51: scene_.text_windows[ItemWindow] = {}; break;
    case 0x52: scene_.text_windows.erase(ItemWindow); break;
    case 0x20: {
        global_.lists[0x166][I(0)] = 1;
        const std::string name = item_name ? item_name(I(0)) : std::string();
        if (!scene_.text_windows.count(ItemWindow) || name.empty()) break;
        scene_.text_windows[ItemWindow].source = "『" + name + "』を手に入れました";
        wait = {WaitKind::Click, 0};
        return true;
    }
    case 0x5d:
        scene_.text_windows[ItemWindow].source = S(0);
        wait = {WaitKind::Click, 0};
        return true;
    case 0x22: r_[0] = global_.lists[0x166].count(I(0)) ? 1 : 0; break;
    case 0x29: // a new story
        sys_vars_.clear();
        if (net_arms) net_arms(id);
        break;
    // --- The picture ---
    case 0x2c: background(I(0)); break;
    case 0x2d: background(-1); break;
    case 0x2e: case 0x2f: case 0x30: case 0x31: return change(SceneState::TransitionFade, id & 1, id >= 0x30, steps(I(0)));
    case 0x32: case 0x33: // light again; dark for a choice
        scene_.screen.legacy_brightness = id == 0x33 ? 25 : 100;
        scene_.screen.legacy_brightness_ms = frames_ms(steps(I(0)) * 3 / 4);
        return start_effect(Busy::Screen, 0, 1, scene_.screen.legacy_brightness_ms, true, wait);
    case 0x34: case 0x35: return change(SceneState::TransitionCurtain, id & 1, false, steps(I(0)));
    case 0x36: case 0x37: return change(SceneState::TransitionCells, id & 1, false, 50, 0); // 0x476c80: their own pace
    case 0x38: case 0x39: return change(SceneState::TransitionCells, id & 1, false, 16, 1); // 0x477430
    case 0x3c: // row, step
        background(I(0));
        return change(SceneState::TransitionCross, false, false, steps(I(1)));
    case 0x3d: case 0x3e: case 0x3f: { // 0x461bee: up to 1/16 of it, less each frame
        ScreenShake sh;
        sh.aozora_model = true;
        sh.amp = std::max(1, I(0) / 16);
        sh.frames = 2 * std::max(1, I(0) / std::max(1, I(1)));
        sh.flags = 1 | 0x18;
        scene_.screen_shake = sh;
        return start_effect(Busy::Screen, 0, 1, frames_ms(sh.frames / 2), id != 0x3f, wait);
    }
    case 0x40: return play(16);
    case 0x41: return play(48);
    case 0x42: return play(32);
    case 0x43: return play(32);
    case 0x44: return play(128, sys_vars_[ChapterNow]);
    case 0x45: return play(40);
    case 0x46: return play(64);
    case 0x47: return stand(I(0), I(1), false, true); // DATA: those with the wait stand before a line
    case 0x48: return stand(I(0), I(1), false, false);
    case 0x49: return stand(I(0), I(1), true, true);
    case 0x4a: return stand(I(0), I(1), true, false);
    case 0x4b: case 0x4c: {
        if (!scene_.stands.count(I(0))) break;
        const int ms = stands_still() ? 0 : frames_ms(8);
        scene_.stand_hide_ms = ms;
        scene_.stands.erase(I(0));
        return start_effect(Busy::Stand, I(0), 0, ms, id == 0x4b, wait);
    }
    // --- The texts ---
    case 0x4d: case 0x4e: { // number, kind, left, top, right, bottom
        SceneState::TextWindow w;
        w.kind = I(1);
        for (int i = 0; i < 4; ++i) w.box[i] = I(2 + i);
        scene_.text_windows[I(0)] = w;
        scene_.text_window = I(0);
        scene_.clear_message();
        scene_.speaker.clear();
        windows_open();
        return start_effect(Busy::Window, I(0), 0, w.kind >= 2 ? 0 : frames_ms(8), id == 0x4d, wait);
    }
    case 0x4f: case 0x50:
        if (!scene_.text_windows.erase(I(0))) break;
        if (I(0) == scene_.text_window) scene_.clear_message(), scene_.speaker.clear();
        windows_open();
        return start_effect(Busy::Window, I(0), 1, frames_ms(8), id == 0x4f, wait);
    case 0x53: case 0x54: { // window, speaker, text
        auto& w = scene_.text_windows[I(0)];
        scene_.text_window = I(0);
        const auto it = global_str_vars_.find(I(1));
        w.speaker = I(1);
        w.name = I(1) == Narrator || it == global_str_vars_.end() ? std::string() : it->second;
        w.source = S(2);
        const bool waits = show_message(I(1), -1, w.name, S(2), wait);
        if (!scene_.message.voice.empty() && force_voice_off && force_voice_off(I(1))) {
            auto& holds = scene_.message.holds; // nothing to wait for either
            holds.erase(std::remove_if(holds.begin(), holds.end(), [](const MessageText::Hold& h) { return h.voice_ms >= 0; }), holds.end());
            scene_.pending_audio.pop_back();
        }
        return id == 0x53 && waits;
    }
    case 0x55:
        scene_.text_windows[I(0)].source.clear();
        if (I(0) == scene_.text_window) scene_.clear_message();
        break;
    case 0x56:
        sys_vars_[ChapterNow] = I(0);
        if (chapter_name) scene_.event_name = chapter_name(I(0));
        break;
    case 0x57: global_str_vars_[I(0)] = S(1); break;
    case 0x58: {
        std::vector<Choice> choices;
        for (int i = 1; i <= 5; ++i)
            if (!S(i).empty()) choices.push_back({i - 1, S(i)});
        return choose(std::move(choices));
    }
    case 0x59: choice_lines_.clear(); break;
    case 0x5a: choice_lines_[I(0)] = S(1); break;
    case 0x5b: {
        std::vector<Choice> choices;
        for (const auto& [i, text] : choice_lines_) choices.push_back({i, text});
        choice_lines_.clear();
        return choose(std::move(choices));
    }
    case 0x5e:
        if (I(0) <= 0) break;
        wait = {WaitKind::Time, frames_ms(I(0)), 0};
        return true;
    case 0x5f:
        wait = {WaitKind::BgmPos, I(0)};
        return true;
    case 0x60:
        wait = {WaitKind::Click, 0};
        return true;
    // --- What the story remembers ---
    case 0x61: sys_vars_[I(0)] = I(1); break;
    case 0x62:
        if (const auto it = sys_vars_.find(I(0)); it != sys_vars_.end()) r_[0] = it->second;
        break;
    case 0x66: global_.lists[0x162][I(0)] = 1; break;
    case 0x67: global_.lists[0x168][I(0)] = 1; break;
    case 0x68: return jump(S(0), I(1));
    case 0x69: return jump("", I(0));
    // --- Sound ---
    case 0x6a: sound(0, S(0), false); break;
    case 0x6b: case 0x6c: sound(static_cast<int>(id - 0x6a), S(0), true); break;
    case 0x6d: case 0x6e: sound_stops(static_cast<int>(id - 0x6c)); break;
    case 0x6f: return wait_effects(Busy::Se, 0, -1, false, wait);
    case 0x70: case 0x71: music(I(0), 0); break;
    case 0x72: music_stops(0); break;
    case 0x73: case 0x74: music(I(0), 1000); break;
    case 0x75: music_stops(1000); break;
    case 0x76: case 0x77: music_stops(5000); break;
    // --- The staff roll ---
    case 0x79: // slot, file, frame, x, y
        scene_.effect_files[PictureSlot + I(0)] = S(1);
        effect(PictureSlot + I(0), Picture, {I(2), I(3), I(4), 9, 0, 0, 0});
        break;
    case 0x7a: scene_.parfait_effects.erase(PictureSlot + I(0)); break;
    case 0x7c: // slot, blit, to, from, step
        if (auto fx = scene_.parfait_effects.find(PictureSlot + I(0)); fx != scene_.parfait_effects.end()) {
            SceneState::ParfaitEffect& e = fx->second;
            e.args[3] = I(1), e.args[4] = I(3), e.args[5] = I(2), e.args[6] = I(4);
            e.serial = ++scene_.parfait_effect_serial;
        }
        break;
    case 0x81: // kind, file, slot, frame, x, y
        scene_.effect_files[CreditSlot + 16 * I(0) + I(2)] = S(1);
        effect(CreditSlot + 16 * I(0) + I(2), Credit, {I(0), I(3), I(4), I(5)});
        break;
    case 0x82: scene_.parfait_effects.erase(CreditSlot + 16 * I(0) + I(1)); break;
    default: { // those of the net (fight.h), and a few that do nothing here
        if (id == 0x84) background(-1);
        std::vector<int> values;
        std::string text;
        for (int i = 0; i < n; ++i) {
            values.push_back(args[i].is_string ? 0 : args[i].value);
            if (args[i].is_string && text.empty()) text = S(i);
        }
        if (const auto result = net_command ? net_command(static_cast<int>(id), values, text) : std::nullopt) {
            r_[0] = *result;
            if (!net_waits || !net_waits()) break;
            wait_for_battle();
            wait = {WaitKind::Time, 16};
            return true;
        }
        if (id == 0x89) r_[0] = 1;
        if (id == 0xd0) r_[0] = 2;
        if (id >= 0x100) {
            ++unhandled_[id];
            log("unhandled builtin 0x" + hex(id) + " (" + std::to_string(n) + " args)");
        }
        break;
    }
    }
    return false;
}

} // namespace nexas
