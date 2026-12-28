// Platinum's builtins (Platinum.exe dispatcher 0x40eb6e, table 0x40f7c8), over the state of Parfait's engine.
#include "platinum.h"
#include "opcodes.h"
#include "script_vm.h"
#include "vm/script_vm_shared.h"

#include <algorithm>

namespace nexas {
namespace {

int frames_ms(int frames) { return frames * 1000 / 60; }

std::string replace(std::string s, const char* what, const std::string& with) {
    const size_t n = std::char_traits<char>::length(what);
    for (size_t at = 0; (at = s.find(what, at)) != std::string::npos; at += with.size()) s.replace(at, n, with);
    return s;
}

// The scripts' animations, by the number a script object keeps for them.
constexpr const char* kObjectFiles[] = {"Day.ani", "Staff.ani", "End.ani", "EndS.ani", "EndW.ani"};

} // namespace

const char* platinum::object_file(int n) { return n >= 0 && n < 5 ? kObjectFiles[n] : ""; }

std::string ScriptVm::hero_name(int part) const {
    const auto it = global_str_vars_.find(HeroName + part);
    return it == global_str_vars_.end() ? hero_names[part] : it->second;
}

void ScriptVm::name_hero(const std::string& surname, const std::string& given) {
    global_str_vars_[HeroName] = hero_names[0] = surname;
    global_str_vars_[HeroName + 1] = hero_names[1] = given;
}

bool ScriptVm::call_builtin_platinum(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    using namespace platinum;
    argc = std::min(argc, static_cast<int>(args_.size()));
    const std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);
    const int n = static_cast<int>(args.size());
    auto I = [&](int i) { return i < n ? args[i].value : 0; };
    auto S = [&](int i) -> const std::string& {
        static const std::string empty;
        return i < n && args[i].is_string ? prog.str(args[i].value) : empty;
    };
    auto background = [&](const std::string& file) {
        scene_.background_row = picture_row ? picture_row(file) : -1;
        scene_.background_drawn = false;
        scene_.screen.legacy_brightness = 100;
        scene_.screen.legacy_brightness_ms = 0;
        if (scene_.background_row >= 0) global_.seen_visuals.insert(scene_.background_row);
    };
    // A change of the whole screen; the script goes on when it is over.
    auto change = [&](int kind, bool closes, bool white, int frames) {
        const int ms = frames_ms(frames);
        scene_.transition_ms = ms;
        scene_.transition_rule = 0;
        scene_.transition_kind = kind;
        scene_.transition_mode = (closes ? 2 : 0) + (white ? 1 : 0);
        scene_.transition_dir = scene_.transition_arg2 = scene_.transition_easing = 0;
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
    auto stand = [&](bool change_it) { // 0x25: file, slot, whether the script goes on; 0x26: file, slot
        const int slot = I(1), row = stand_row ? stand_row(S(0)) : -1;
        const auto old = scene_.stands.find(slot);
        if (row < 0 || (old != scene_.stands.end()) != change_it) return false;
        const int ms = stands_still() ? 0 : frames_ms(16); // 0x410ea0: 16 of 256 a frame
        StandState st;
        st.row = row;
        st.slot = slot;
        st.fade_ms = ms;
        st.spawn_order = change_it ? old->second.spawn_order : ++scene_.stand_spawn_serial;
        scene_.stands[slot] = st;
        return start_effect(Busy::Stand, slot, 0, ms, change_it || (I(2) == 0 && scene_.background_row >= 0), wait);
    };

    r_[0] = 0;
    switch (id) {
    case 0x00: // the date (0x410260)
        scene_.date_month = I(0);
        scene_.date_day = I(1);
        scene_.date_weekday = (I(1) + 3) % 7; // DATA: all of it in December 2001
        break;
    case 0x01: scene_.snowing = true; break;
    case 0x02: scene_.snowing = false; break;
    case 0x03: case 0x04: case 0x05: case 0x07: case 0x09: case 0x0c:
        break; // they load pictures the next objects show, or no script has them
    case 0x06: // after an ending
    case ShowTitle:
        reset_scene_for_title();
        wait = {WaitKind::SystemMenu, static_cast<int>(builtin::ParfaitTitle)};
        return true;
    case 0x08: { // an object: slot, animation, its number, frame, x, y, angle, speed, its change and end, the blits
        SceneState::ParfaitEffect fx;
        fx.slot = I(0);
        fx.type = ObjectEffect | I(10);
        for (int i = 0; i < 5; ++i)
            if (S(1) == kObjectFiles[i]) fx.args[0] = i;
        fx.args[1] = I(2);
        for (int i = 2; i < 8; ++i) fx.args[i] = I(i + 2); // x, y, angle, speed, change, end
        fx.serial = ++scene_.parfait_effect_serial;
        scene_.parfait_effects[I(0)] = fx;
        break;
    }
    case 0x0a: scene_.parfait_effects.erase(I(0)); break;
    case 0x0b: // the credits: the lines go on by themselves
        sys_vars_[Unattended] = I(0);
        scene_.no_fast_forward = true;
        scene_.stop_auto = scene_.stop_skip = true;
        break;
    case 0x0d: // the end of a replay
        ended_ = true;
        wait = {WaitKind::Ended, 0};
        return true;
    case 0x0e: return jump("Ending.bin", 0);
    case 0x0f:
        sys_vars_[I(0)] = I(1);
        if (I(0) == DateVisible) scene_.day_window_visible = I(1) != 0;
        break;
    case 0x10: {
        const auto it = sys_vars_.find(I(0));
        r_[0] = it == sys_vars_.end() ? 0 : it->second;
        break;
    }
    case 0x11: global_.lists[0x166][I(0)] = 1; break;
    case 0x12: background(S(0)); break;
    case 0x13:
        scene_.background_row = -1;
        scene_.background_drawn = false;
        scene_.stands.clear();
        break;
    case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
        // 0x403a60 ...: 8 of 256 a frame, the last four 2.
        return change(SceneState::TransitionFade, id & 1, id & 2, id < 0x18 ? 32 : 128);
    case 0x1c: case 0x1d: // light again; half dark, for a choice (0x403f10, 0x403f30)
        scene_.screen.legacy_brightness = id == 0x1d ? 50 : 100;
        scene_.screen.legacy_brightness_ms = frames_ms(16);
        return start_effect(Busy::Screen, 0, 1, frames_ms(16), true, wait);
    case 0x1e: case 0x1f: // 0x404020: 4 and 16 of 256 a frame
        background(S(0));
        return change(SceneState::TransitionCross, false, false, id == 0x1e ? 64 : 16);
    case 0x20: case 0x21: return change(SceneState::TransitionCurtain, id & 1, false, 112); // 0x40c090
    case 0x22: case 0x23: return change(SceneState::TransitionTiles, id & 1, false, 128);   // 0x40c570
    case 0x24: { // 0x40c7d0: up to 32 px, less each of 25 frames
        ScreenShake sh;
        sh.aozora_model = true;
        sh.amp = 16;
        sh.frames = 25;
        sh.flags = 1 | 0x18;
        scene_.screen_shake = sh;
        if (I(0) != 0) { // out of the white (0x40c820)
            SceneState::ParfaitEffect fx;
            fx.slot = FlashEffect;
            fx.type = FlashEffect;
            fx.serial = ++scene_.parfait_effect_serial;
            scene_.parfait_effects[FlashEffect] = fx;
        }
        return start_effect(Busy::Screen, 0, 1, frames_ms(25), true, wait);
    }
    case 0x25: return stand(false);
    case 0x26: return stand(true);
    case 0x27: {
        if (!scene_.stands.count(I(0))) break;
        const int ms = stands_still() ? 0 : frames_ms(16);
        scene_.stand_hide_ms = ms;
        scene_.stands.erase(I(0));
        return start_effect(Busy::Stand, I(0), 0, ms, I(1) == 0, wait);
    }
    case 0x28: case 0x29: {
        const bool open = id == 0x28;
        if (!open) scene_.clear_message(), scene_.speaker.clear();
        if (scene_.window_visible == open) break;
        scene_.window_visible = open;
        return start_effect(Busy::Window, 0, open ? 0 : 1, frames_ms(16), true, wait);
    }
    case 0x2a: { // speaker, text
        scene_.parfait_effects.erase(FlashEffect);
        for (int i = 0; i < 2; ++i) global_str_vars_.emplace(HeroName + i, hero_names[i]); // so that a save has it
        const auto it = global_str_vars_.find(I(0));
        const std::string text = replace(replace(replace(S(1), "@l", hero_name(0)), "@f", hero_name(1)), "@n",
                                         hero_name(0) + hero_name(1));
        const bool waits = show_message(I(0), -1, it == global_str_vars_.end() ? std::string() : it->second, text, wait);
        return waits && !sys_vars_[Unattended];
    }
    case 0x2b: global_str_vars_[I(0)] = S(1); break;
    case 0x2c: // the flag that keeps the answer, two lines
        scene_.choices = {{0, S(1)}, {1, S(2)}};
        scene_.stop_auto = scene_.stop_skip = true;
        wait = {WaitKind::Choice, 0};
        return true;
    case 0x2d:
        if (I(0) <= 0) break;
        wait = {WaitKind::Time, frames_ms(I(0)), sys_vars_[Unattended] ? 2 : 1};
        return true;
    case 0x2e: return jump(S(0), I(1));
    case 0x2f: return jump("", I(0));
    case 0x30: case 0x31: // one sound at a time (0x40f5ff): the next takes its place
        scene_.pending_audio.push_back({AudioKind::Se, 0, true, S(0), 100, id == 0x31, 0});
        scene_.looping_se.clear();
        if (id == 0x31) scene_.looping_se[0] = {S(0), 100, 100};
        play_se(0, S(0), id == 0x31);
        break;
    case 0x32: {
        scene_.pending_audio.push_back({AudioKind::Se, 0, false, "", 0, false, 0});
        scene_.looping_se.clear();
        VmWait ignore;
        wait_effects(Busy::Se, 0, -1, true, ignore);
        break;
    }
    case 0x33: return !scene_.looping_se.count(0) && wait_effects(Busy::Se, 0, -1, false, wait);
    case 0x34: case 0x36: { // a row of BGMInfo.dat, over and over or once
        const int row = I(0);
        global_.lists[0x164][row] = 1;
        if (row == current_bgm_row_) break;
        const bool loops = id == 0x34 && (!bgm_loop_start || bgm_loop_start(row) >= 0);
        scene_.pending_audio.push_back({AudioKind::Bgm, row, true, "", 100, loops, 0});
        current_bgm_row_ = loops ? row : -1;
        bgm_started_ = now();
        break;
    }
    case 0x35: case 0x37: // at once; over so many ms
        current_bgm_row_ = -1;
        scene_.pending_audio.push_back({AudioKind::Bgm, 0, false, "", 0, false, id == 0x37 ? I(0) : 0});
        break;
    case PlayOpening:
        scene_.movie_file = "Opening.mpg";
        scene_.movie_volume = 100;
        scene_.movie_start_ms = 0;
        wait = {WaitKind::Movie, 0};
        return true;
    default:
        ++unhandled_[id];
        log("unhandled platinum builtin 0x" + hex(id) + " (" + std::to_string(n) + " args)");
        break;
    }
    return false;
}

void ScriptVm::reset_scene_for_title() {
    scene_.background_row = -1;
    scene_.stands.clear();
    scene_.images.clear();
    scene_.parfait_effects.clear();
    scene_.choices.clear();
    scene_.window_visible = scene_.snowing = scene_.no_fast_forward = false;
    scene_.clear_message();
}

} // namespace nexas
