#include "game/game_internal.h"
#include "baldr_mode_bar.h"
#include "ui/own_ui.h"
#include <array>

namespace nexas {

// --- Input ---

void Game::pointer(int type, double x, double y, int button) {
    if (exiting_) {
        if (type == 1) finish_exit();
        return;
    }
    if (button == 0 && (type == 1 || type == 2)) left_held_ = type == 1; // for the hold (0x43a090)
    if (button == 0 && type == 2 && mode_bar_dragging_) {
        mode_bar_dragging_ = false;
        save_settings();
    }
    if (type == 2 && button > 0 && command_skip_) hold_skip(false, false);
    if (button == 1 && type == 2 && engine_.is_open() && !profile().is_majikoi_family())
        run_input_function(Settings::RightClickRow, true);
    if (button == 2 && type == 2 && !profile().is_majikoi_family())
        run_input_function(Settings::WheelRow, true);
    pointer_x_ = x;
    pointer_y_ = y;
    pointer_seen_ = true;
    last_pointer_move_ = now_;
    cursor_key_hidden_ = false;
    mouse_used_ = true, mouse_idle_ = 0;
    if (!engine_.is_open() || panic_mode_) return;
    if (mode_bar_dragging_ && type == 0 && auto_ && mode_slide_ > 0) {
        double c = static_cast<double>(mode_slide_) / BarFrames();
        settings_.auto_speed = aozora_bar_speed_at(*this, c, x);
        return;
    }
    if (confirm_) { // the confirmation window takes all input while it is up
        confirm_pointer(type, x, y, button);
        return;
    }
    if (edit_done_) return; // the text box has the input
    if (waiting_ == WaitKind::Movie) {
        if (type == 1 && (button == 0 || button == 1 ||
                          (profile().is_majikoi_family() && !profile().is_baldr_sky())))
            end_movie(); // Aozora 0x41ffb0 / Parfait: Left or Right click skips movie (not Middle-click).
                         // BALDR SKY Dive1 0x5f75d1 tests only [0x76fac4]/[0x76fabb] (VK 1/2 via
                         // 0x687dd0); the middle byte [0x76faba] (VK 4) does not end it.
        return;
    }
    if (own_ui_ && own_ui_->question_pointer(type, x, y, button)) return;
    if (screen_) {
        screen_->pointer(type, x, y, button);
        return;
    }
    if (type == 1 && button == 1 && net_fighting()) {
        pause_net();
        return;
    }
    if (own_ui_) {
        own_ui_->pointer(type, x, y, button);
        return;
    }
    if (backlog_open_) {
        backlog_pointer(type, x, y, button);
        return;
    }
    // BALDR closing fade: the entries are still drawn (backlog_shown_) but the backlog is no
    // longer open. The original exe still gates wait/input processing in this transition
    // (state 6: predicate 0x5b65f0, from the wait poller at 0x5e9c89 and the key handler at
    // 0x5eb68c), so swallow pointer input until the fade ends instead of advancing behind
    // it. Clearing left_held_ keeps a press begun here from feeding the hold-to-skip counter
    // (step_hold). Scoped to BALDR: other profiles sharing this path have no equivalent exe
    // evidence for the fade gate.
    if (profile().is_baldr_sky() && backlog_shown_) {
        left_held_ = false;
        return;
    }
    if (save_bar_pointer(type, x, y, button)) return;
    if (type == 0) {
        if (waiting_ == WaitKind::Button) hover_button(engine_.hit_button(x, y));
        else if (waiting_ == WaitKind::Choice) hover_choice(x, y);
        update_control_bar(x, y);
        if (!profile().is_majikoi_family()) {
            int row = auto_ && mode_slide_ > 0 ? aozora_bar_row_at(*this, 2, static_cast<double>(mode_slide_) / BarFrames(), x, y) : -1;
            if (row >= 0 && row != aozora_mode_hover_) play_system_se(0);
            aozora_mode_hover_ = row;
            if (row >= 0)
                show_help(aozora_button_help(*this, row), x, 552.0, profile().generation == Generation::Aozora);
        }
        if ((auto_ || skip_) && profile().is_majikoi_family()) {
            ModeBar b = mode_bar();
            std::vector<BarButton> mb;
            int hover = -1;
            for (int k = 0; k < 2; ++k) mb.push_back({BarAction::Pin, 0, 0, -1, b.row + k});
            if (profile().is_baldr_sky()) {
                // BALDR SKY mode-bar buttons use AutoModeBar.spm basis geometry (0x436ad0)
                // and follow the bar's slide; the raw canonical rows 30/31 are empty.
                double c = static_cast<double>(mode_slide_) / BarFrames();
                double bar_y = b.y + b.height * (1 - c);
                hover = baldr_mode_bar::button_at(*this, b.x, bar_y, x, y, mode_bar_skip_);
            } else {
                for (int k = 0; k < 2; ++k) {
                    Json d = engine_.button(b.row + k);
                    if (!d.is_null() && bar_exe_button(b.row + k).hit(*this, b.x + d["X"].as_double(), b.y + d["Y"].as_double(), x, y)) hover = k;
                }
            }
            hover_bar_buttons(mb, hover);
        }
        if (system_bar_) {
            const auto& sbtns = active_system_buttons();
            int prev_sys = system_hover_;
            system_hover_ = bar_button_at(x, y, system_bar_x(), sbtns);
            if (!profile().is_majikoi_family() && system_hover_ >= 0 && system_hover_ != prev_sys)
                play_system_se(0); // Aozora 0x412520 / Parfait: SystemSE 0 on SystemBar hover
            hover_bar_buttons(sbtns, system_hover_);
            std::string help;
            if (system_hover_ >= 0) {
                bool ao = profile().generation == Generation::Aozora;
                bool legacy = !profile().is_majikoi_family();
                help = legacy ? aozora_button_help(*this, 25 + system_hover_)
                              : engine_.button(sbtns[system_hover_].help_row)["Help"].as_string();
                if (ao) {
                    const auto& sb = sbtns[system_hover_];
                    show_help(help, system_bar_x() + sb.x + sb.width * 0.5, 552.0, true);
                    return;
                }
            }
            show_help(help, x, y);
        }
        return;
    }
    if (type != 1) return;

    // Aozora 0x024 SetSkipJump (CMain_00411e00:1160 / CChar_004046c0): locks all normal input;
    // Left-click triggers jump to skip_jump_func when >= 0 and read/extra.
    if (profile().has_aozora_scene() && engine_.scene().skip_jump) {
        if (button == 0 && engine_.scene().skip_jump_func >= 0 &&
            (engine_.scene().message_was_read || playing_extra_)) {
            int target = engine_.scene().skip_jump_func;
            engine_.scene().skip_jump = false;
            engine_.scene().skip_jump_func = -1;
            if (engine_.vm().jump_to_function(target)) continue_vm();
        }
        return;
    }
    // Parfait 0x411810:447-476 (sys_vars[21] Staff Roll -> label 4, sys_vars[23] Ending -> label 1):
    // Left-click skips credits when already read, clearing layers/stands/effects and fading audio 50 frames (833 ms).
    if (profile().generation == Generation::Parfait && button == 0 &&
        (engine_.scene().parfait_staff_lock || engine_.scene().parfait_ending_skip) &&
        (engine_.scene().message_was_read || playing_extra_)) {
        int target = engine_.scene().parfait_staff_lock ? 4 : 1;
        engine_.scene().parfait_staff_lock = false;
        engine_.scene().parfait_ending_skip = false;
        engine_.scene().images.clear();
        engine_.scene().stands.clear();
        engine_.scene().parfait_effects.clear();
        engine_.scene().background_row = -1;
        audio_.stop("bgm", 833);
        audio_.stop("bgm2", 833);
        audio_.stop("voice", 0);
        if (engine_.vm().jump_to_function(target)) continue_vm();
        return;
    }

    // In-game (not on the title or character select): right-click runs its KEY page function,
    // and any click brings a hidden message window back.
    click_fast_ = false;
    if (window_hidden_) {
        window_hidden_ = false;
        if (!profile().is_majikoi_family()) play_system_se(1); // Aozora 0x410f90:920 / Parfait 0x411c90:875
        return;
    }
    // Aozora 0x410f90:687 / Parfait 0x411c90:659: Left-click or Right-click during toggle Skip Mode cancels Skip.
    if (!profile().is_majikoi_family() && skip_ && (button == 0 || button == 1)) {
        skip_ = false;
        skip_all_ = false;
        timer_at_ = -1;
        return;
    }
    if (const BaldrBattle* battle = engine_.battle(); button == 1 && battle && battle->fighting() && battle->shown()) {
        open_battle_pause();
        return;
    }
    if (button == 1 && engine_.baldr_mode == Engine::BaldrMode::Training && battle_key("Escape", true)) return; // its menu
    if (button == 1) {
        if (waiting_ == WaitKind::Choice && engine_.scene().choice_cancel && choices_ready()) { // 0x463fb0: R0 = -1
            timer_at_ = -1;
            play_system_se(2); // 0x46422b
            close_choices();
            continue_vm(-1);
            return;
        }
        if (waiting_ == WaitKind::Button && engine_.scene().button_cancel) { // 0x4623bc / Aozora 0x42ca10
            if (profile().generation != Generation::Parfait) play_system_se(2); // SystemSE_Cancel
            button_callback(3, 0);
            hovered_button_ = -1;
            continue_vm(-1);
            return;
        }
        // BALDR SKY Dive1 toggled Skip Mode right-button exit: per-frame skip handler
        // 0x5ea828 tests the right button at 0x5ea835, then 0x5ea864 calls 0x5cce40,
        // sets mode 1 at 0x5ea86b and clears [0x76fa03] at 0x5ea875. The configured
        // SystemMenu action (0x619732, mode mask 1 in entry 0x44) is suppressed while
        // mode is 0x800, so consume the press instead of opening the system bar.
        // Held Ctrl/Shift ReadSkip/AllSkip is separate (0x5e774e/0x5e775c requests
        // fast-forward 9 while mode remains 1); keep the normal right-click resolver there.
        if (profile().is_baldr_sky() && skip_) {
            auto is_down = [&](const char* key) {
                auto it = held_.find(key);
                return it != held_.end() && it->second;
            };
            auto skip_key = [&](int row) {
                auto function = settings_.function(row);
                return function == Settings::InputFunction::ReadSkip || function == Settings::InputFunction::AllSkip;
            };
            bool held_skip_key = (is_down("ctrl") && skip_key(Settings::CtrlRow)) ||
                                 (is_down("shift") && skip_key(Settings::ShiftRow));
            if (!held_skip_key) {
                skip_ = false;
                skip_all_ = false;
                // Only the ordinary click-wait skip deadline is ours to cancel; scripted
                // Time/Choice and @a/@e message timers keep running.
                if (waiting_ == WaitKind::Click && engine_.scene().message.end == MessageEnd::Click)
                    timer_at_ = -1;
                return;
            }
        }
        if (profile().is_parfait_remake()) run_command(settings_.option(kParfaitRemakeSettings + 421), true);
        else if (in_story()) run_input_function(Settings::RightClickRow);
        return;
    }
    if (button == 2) {
        if (profile().is_parfait_remake()) run_command(settings_.option(kParfaitRemakeSettings + 422), true);
        else if (in_story()) run_input_function(Settings::WheelRow);
        return;
    }
    if (handle_bar_click(x, y)) return;

    if (waiting_ == WaitKind::Button) {
        int id = engine_.hit_button(x, y);
        if (id >= 0) {
            // Aozora 0x042 (CSelectButtonManager 0x42ca10): hoverable but non-clickable button (+0x1cc == 0)
            // plays SystemSE 3 (error) and stays in WaitButton.
            if (auto bm = engine_.scene().button_meta.find(id);
                bm != engine_.scene().button_meta.end() && !bm->second.clickable) {
                play_system_se(3);
                return;
            }
            if (profile().generation != Generation::Parfait) play_system_se(1); // SystemSE_Select (0x462394 / Aozora 0x42ca10)
            if (button_callback(2, id)) return; // 0x462355
            hovered_button_ = -1;
            continue_vm(id);
        }
    } else if (waiting_ == WaitKind::Choice) {
        pick_choice(x, y);
    } else if (!handle_mode_bar_click(x, y)) {
        advance();
    }
}

// Wheel up opens the backlog; inside it the wheel scrolls, and past the newest entry closes it.
void Game::wheel(double dy) {
    cursor_key_hidden_ = false;
    mouse_used_ = true, mouse_idle_ = 0;
    if (!engine_.is_open() || confirm_ || panic_mode_ || window_hidden_) return; // Aozora 0x410f90:915 blocks wheel when hidden
    if (profile().has_aozora_scene() && engine_.scene().skip_jump && !screen_) return;
    if (own_ui_ && own_ui_->asking()) return;
    if (screen_) {
        screen_->wheel(dy);
        return;
    }
    if (own_ui_) {
        own_ui_->wheel(dy);
        return;
    }
    if (profile().is_baldr_sky() && backlog_shown_ && !backlog_open_) return; // BALDR closing fade: input gated (0x5b65f0 predicate)
    if (!backlog_open_ && save_bar_slide_ > 0 && save_dock_ && pointer_x_ >= save_bar_x()) {
        save_dock_->wheel(dy); // the save bar's items: protection (0x42ca80)
        return;
    }
    if (!backlog_open_ && waiting_ == WaitKind::Button && dy != 0) {
        // 0x462432: the wheel gives 5 up / 6 down with the button under the pointer (0: none).
        button_callback(dy > 0 ? 5 : 6, std::max(hovered_button_, 0));
        return;
    }
    if (!backlog_open_) {
        bool allow_backlog = profile().generation != Generation::Aozora || (!skip_ && !window_hidden_); // Aozora 0x412bb0:1759
        if (dy > 0 && in_story() && allow_backlog) open_backlog();
        else if (dy < 0 && in_story() && waiting_ == WaitKind::Click && profile().generation != Generation::Parfait)
            advance(); // Majikoi 0x43a3b4; Parfait 0x414190 wheel-down does nothing in story
        return;
    }
    // 0x4287ca → 0x42ec60 / 0x42edd0: the wheel only scrolls the backlog (does not close it).
    if (backlog_bar_) backlog_bar_->wheel(dy);
}

bool Game::handle_bound_key(const std::string& name) {
    if (profile().is_parfait_remake()) return run_key_command(name, true);
    bool ao = profile().generation == Generation::Aozora;
    bool pf = profile().generation == Generation::Parfait;
    bool legacy = ao || pf;
    bool menu_ok = !legacy || (!auto_ && !skip_ && !window_hidden_ && waiting_ != WaitKind::Time);
    // Parfait (0x411810 / 0x412da0:1529-1612): F3=Screenshot, F4=Fullscreen, F5=Save, F6=Load, F7=EventSheet, F8=Config, F9=Ganbare.
    if (pf) {
        if (name == "F3") {
            Json s = Json::object();
            s["Op"] = "screenshot";
            s["Dir"] = engine_.save_dir() + "/ScreenShot";
            request(s);
            info("画面を保存しました");
            return true;
        }
        if (name == "F4") {
            if (!keys_down_.count("LeftAlt") && !keys_down_.count("RightAlt") && waiting_ != WaitKind::Movie) {
                settings_.options[Settings::ScreenModeRow] = settings_.option(Settings::ScreenModeRow) == 2 ? 0 : 2;
                apply_settings();
                save_settings();
            }
            return true;
        }
        if (name == "F5") { if (in_story() && menu_ok) run_bar_action(BarAction::Save); return true; }
        if (name == "F6") { if (in_story() && menu_ok) run_bar_action(BarAction::Load); return true; }
        if (name == "F7") { if (in_story() && menu_ok) run_bar_action(BarAction::Event); return true; }
        if (name == "F8") { if (in_story() && menu_ok) run_bar_action(BarAction::Config); return true; }
    }
    const int rows[] = {Settings::KeyA, Settings::KeyB, Settings::KeyC, Settings::KeyPanic, Settings::KeyFast,
                        Settings::KeyScreenshot, Settings::KeyScreenMode, Settings::KeySave, Settings::KeyLoad,
                        Settings::KeyConfig};
    int limit = pf ? 4 : 10;
    int row = -1;
    for (int i = 0; i < limit; ++i)
        if (settings_.key(rows[i]) == name) { row = rows[i]; break; }
    if (row < 0) return false;
    switch (row) {
    case Settings::KeyA: advance(); break;
    case Settings::KeyB: run_input_function(Settings::BButtonRow); break;
    case Settings::KeyC: run_input_function(Settings::CButtonRow); break;
    case Settings::KeyPanic: toggle_panic_mode(); break;
    case Settings::KeyFast:
        if (!legacy) toggle_skip(); // Aozora 0x410f90 & Parfait have no F2 toggle-skip
        break;
    case Settings::KeyScreenshot: {
        // 画面保存: the exe writes ScreenShot\%04d.bmp; the frontend writes the next free PNG.
        Json s = Json::object();
        s["Op"] = "screenshot";
        s["Dir"] = engine_.save_dir() + "/ScreenShot";
        request(s);
        info(legacy ? "画面を保存しました"
             : engine_.program_text().latin() ? "Screenshot saved" : "スクリーンショットを保存しました"); // Aozora 0x411e00:1113
        break;
    }
    case Settings::KeyScreenMode:
        if (keys_down_.count("LeftAlt") || keys_down_.count("RightAlt") || waiting_ == WaitKind::Movie)
            break; // Aozora 0x411e00:1066: ignore Alt+F4 and Movie
        settings_.options[Settings::ScreenModeRow] = settings_.option(Settings::ScreenModeRow) == 2 ? 0 : 2;
        apply_settings();
        save_settings();
        break;
    case Settings::KeySave:
        if (in_story() && menu_ok) {
            if (ao && playing_extra_) {
                info(extra_mode_ == 3 ? "ｲﾍﾞﾝﾄﾓｰﾄﾞでは使用できません" : "回想モードでは使用できません", false, true);
                play_system_se(3);
            } else if (can_save()) {
                if (ao) { play_system_se(1); play_system_voice(7); }
                screen_ = make_save_screen(*this, true);
            }
        }
        break;
    case Settings::KeyLoad:
        if (in_story() && menu_ok) {
            if (ao && playing_extra_) {
                info(extra_mode_ == 3 ? "ｲﾍﾞﾝﾄﾓｰﾄﾞでは使用できません" : "回想モードでは使用できません", false, true);
                play_system_se(3);
            } else {
                if (ao) { play_system_se(1); play_system_voice(8); }
                screen_ = make_save_screen(*this, false);
            }
        }
        break;
    case Settings::KeyConfig:
        if (in_story() && menu_ok) {
            if (ao) { play_system_se(1); play_system_voice(11); }
            screen_ = make_config_screen(*this);
        }
        break;
    }
    return true;
}

void Game::key(const std::string& name, bool down) {
    if (exiting_) {
        if (down) finish_exit();
        return;
    }
    // BALDR closing-fade suppression, before all other key handling (choice included): a
    // key first pressed while the backlog is fading out, and every OS repeat of it until
    // its key-up, is ignored -- the exe gates its key handler in this transition (state 6:
    // predicate 0x5b65f0 from 0x5eb68c). Normal BALDR keys and all other profiles are
    // untouched; key-up cleanup below clears the set alongside keys_down_.
    if (profile().is_baldr_sky() && down) {
        if (backlog_shown_ && !backlog_open_) fade_suppressed_keys_.insert(name);
        if (fade_suppressed_keys_.count(name)) return;
    }
    if (net_key(name, down)) return;
    if (own_ui_ && down && !edit_done_ && own_ui_->key(name)) return;
    if (down && waiting_ == WaitKind::Choice && choices_ready() && !screen_ && !confirm_) {
        // 0x42dc80 / 0x463fb0: up / down move (nothing hovered yet: the current slot), A picks the
        // hovered item, B cancels when RunChoice allows it (R0 = -1, SystemSE_Cancel).
        if (name == "Up" || name == "Down") {
            select_choice(hovered_choice_ < 0 ? 0 : name == "Up" ? 2 : 4);
            return;
        }
        if (name == "Left" || name == "Right" || name == "Home" || name == "End") { // Aozora 0x42d4d0 / Parfait 0x424d10
            select_choice((name == "Left" || name == "Home") ? 6 : 8);
            return;
        }
        if (name == settings_.key(Settings::KeyA) || name == "Return" || name == "Enter" || name == "Space") {
            if (hovered_choice_ >= 0) { pick_choice(-1, -1); return; }
        }
        if ((name == "Escape" || name == "Backspace" || name == settings_.key(Settings::KeyB)) && engine_.scene().choice_cancel) {
            timer_at_ = -1;
            play_system_se(2);
            close_choices();
            continue_vm(-1);
            return;
        }
    }
    if (down) {
        mouse_used_ = false; // a pad / key bit clears [0x57eecb] (0x4270d3)
        if (engine_.is_open() && !profile().is_majikoi_family() &&
            (name == "Up" || name == "Down" || name == "Left" || name == "Right" ||
             name == settings_.key(Settings::KeyA) || name == settings_.key(Settings::KeyB) ||
             name == settings_.key(Settings::KeyC) || name == "Return" || name == "Enter" ||
             name == "Space" || name == "Escape" || name == "Back" || name == "Backspace"))
            cursor_key_hidden_ = true; // Aozora 0x410800:165 / Parfait 0x4128f0:1027
    }
    if (name == settings_.key(Settings::KeyA) || name == "Return" || name == "Enter" || name == "Space")
        key_a_held_ = down; // pad A (0x57ef0c & 0x100), for the hold
    // 0x524e30: a held button fires on its first frame only; the 8 directions repeat (after 16
    // frames, every 4th). The OS's key repeat is dropped for everything but the arrows.
    bool arrow = name == "Up" || name == "Down" || name == "Left" || name == "Right";
    if (!down) {
        keys_down_.erase(name);
        if (profile().is_baldr_sky()) fade_suppressed_keys_.erase(name);
    } else if (!arrow && !keys_down_.insert(name).second) return;
    if (battle_key(name, down)) return;
    if (!engine_.is_open() || edit_done_) return;
    if (confirm_) {
        if (down) confirm_key(name); // Parfait 0x406f00 / Aozora CheckWindow keyboard nav
        return;
    }
    if (panic_mode_) {
        bool exit_panic = (profile().is_parfait_remake() ? key_is_panic(name) : name == settings_.key(Settings::KeyPanic)) ||
                          (profile().is_majikoi_family() && name == "Escape");
        if (down && exit_panic) toggle_panic_mode();
        return;
    }
    if (waiting_ == WaitKind::Movie) {
        if (down && (name == "Escape" || name == "Return" || name == "Enter" || name == "Space" ||
                     name == settings_.key(Settings::KeyA) || name == settings_.key(Settings::KeyB) ||
                     name == "Backspace" || name == "Back"))
            end_movie();
        return;
    }
    bool ctrl = name == "LeftCtrl" || name == "RightCtrl";
    bool shift = name == "LeftShift" || name == "RightShift";
    if (!down && profile().is_parfait_remake()) {
        run_key_command(name, false);
        return;
    }
    if (!down) {
        // Key repeat sends key-down again while held; only the first one counts.
        if (ctrl && held_["ctrl"]) {
            held_["ctrl"] = false;
            run_input_function(Settings::CtrlRow, true);
        } else if (shift && held_["shift"]) {
            held_["shift"] = false;
            run_input_function(Settings::ShiftRow, true);
        } else if (!profile().is_majikoi_family() && name == settings_.key(Settings::KeyC)) {
            run_input_function(Settings::CButtonRow, true);
        } else if (!profile().is_majikoi_family() &&
                   (name == settings_.key(Settings::KeyB) || name == "Escape" || name == "Back" || name == "Backspace")) {
            run_input_function(Settings::BButtonRow, true);
        }
        return;
    }
    // Aozora (0x411e00:1136) & Parfait (0x411810:429) F9 Ganbare easter egg.
    if (!profile().is_majikoi_family() && name == "F9") {
        audio_.stop("voice", 0);
        if (profile().generation == Generation::Aozora) {
            auto it = settings_.options.find(0x10000 + 0x978);
            int sv_ch = it != settings_.options.end() ? it->second : -1;
            if (sv_ch >= 1) { play_system_voice(0x10); return; }
        }
        play_voice("Ganbare");
        return;
    }
    if (screen_) {
        if (!screen_->key(name) && profile().is_parfait_remake() && key_is_right_click(name))
            screen_->pointer(1, pointer_x_, pointer_y_, 1);
        return;
    }
    // Parfait 0x411810:447-476 (sys_vars[21] Staff Roll -> label 4, sys_vars[23] Ending -> label 1):
    // Button A skips credits when already read.
    if (profile().generation == Generation::Parfait &&
        (engine_.scene().parfait_staff_lock || engine_.scene().parfait_ending_skip) &&
        (engine_.scene().message_was_read || playing_extra_) &&
        (name == settings_.key(Settings::KeyA) || name == "Return" || name == "Enter" || name == "Space")) {
        int target = engine_.scene().parfait_staff_lock ? 4 : 1;
        engine_.scene().parfait_staff_lock = false;
        engine_.scene().parfait_ending_skip = false;
        engine_.scene().images.clear();
        engine_.scene().stands.clear();
        engine_.scene().parfait_effects.clear();
        engine_.scene().background_row = -1;
        audio_.stop("bgm", 833);
        audio_.stop("bgm2", 833);
        audio_.stop("voice", 0);
        if (engine_.vm().jump_to_function(target)) continue_vm();
        return;
    }
    // Aozora 0x024 SetSkipJump (CMain_00411e00:1160): locks normal gameplay keys; Button A jumps if eligible.
    if (profile().has_aozora_scene() && engine_.scene().skip_jump) {
        if (name == settings_.key(Settings::KeyPanic) || name == settings_.key(Settings::KeyScreenshot) ||
            name == settings_.key(Settings::KeyScreenMode)) {
            handle_bound_key(name);
            return;
        }
        if ((name == settings_.key(Settings::KeyA) || name == "Return" || name == "Enter" || name == "Space") &&
            engine_.scene().skip_jump_func >= 0 && (engine_.scene().message_was_read || playing_extra_)) {
            int target = engine_.scene().skip_jump_func;
            engine_.scene().skip_jump = false;
            engine_.scene().skip_jump_func = -1;
            if (engine_.vm().jump_to_function(target)) continue_vm();
        }
        return;
    }
    if (backlog_open_) {
        // Home / PgUp / PgDn / End (0x42f3b0, 0x42ef20, 0x42f150, 0x42f4a0): the top, a screen up,
        // a screen down, the bottom. (BALDR closing-fade keys never reach here: key() drops
        // them at its early suppression guard above.)
        if (name == "Escape") close_backlog();
        else if (!backlog_bar_) return;
        else if (name == "Home") backlog_bar_->set(0);
        else if (name == "PageUp") backlog_bar_->set(backlog_scroll_ - ScreenHeight);
        else if (name == "PageDown") backlog_bar_->set(backlog_scroll_ + ScreenHeight);
        else if (name == "End") backlog_bar_->set(backlog_bar_->max());
        return;
    }
    click_fast_ = false;
    // Hidden message window (Aozora 0x410f90:915 / Parfait 0x411c90:867): A/B/C/Enter/Space/Esc/Backspace or CloseWindow restores with SE 1,
    // blocking all other gameplay input (except system hotkeys F1/F3/F4).
    if (window_hidden_) {
        if (name == settings_.key(Settings::KeyPanic) || name == settings_.key(Settings::KeyScreenshot) ||
            name == settings_.key(Settings::KeyScreenMode) || name == "F3" || name == "F4") {
            handle_bound_key(name);
            return;
        }
        bool is_restore =
            name == settings_.key(Settings::KeyA) || name == settings_.key(Settings::KeyB) ||
            name == settings_.key(Settings::KeyC) || name == "Space" || name == "Return" ||
            name == "Enter" || name == "Escape" || name == "Back" || name == "Backspace" ||
            (ctrl && settings_.function(Settings::CtrlRow) == Settings::InputFunction::CloseWindow) ||
            (shift && settings_.function(Settings::ShiftRow) == Settings::InputFunction::CloseWindow);
        if (is_restore) {
            window_hidden_ = false;
            if (!profile().is_majikoi_family()) play_system_se(1);
            return;
        }
        // BALDR SKY Dive1: unbound Down is pad bit 0x10 (DIK_DOWN 0xd0, default
        // table entry 4 at 0x58da49); the hidden-state handler at 0x5e9b33
        // restores only on pad bits 0xf00 (0x5e9b6e), so Down neither restores
        // nor advances while hidden (state 2 set by the hide case at
        // 0x614c18; in-play advance requires state & 0xc01 at 0x5c00b6). A Down
        // bound to KeyA/KeyB was already handled as a restore above.
        if (profile().is_baldr_sky() && name == "Down") return;
        if (!profile().is_majikoi_family()) return;
    }
    // Aozora 0x410f90:687 / Parfait 0x411c90:659: A/B/Enter/Space/Esc/Backspace during toggle Skip Mode cancels Skip.
    if (!profile().is_majikoi_family() && skip_ &&
        (name == settings_.key(Settings::KeyA) || name == settings_.key(Settings::KeyB) ||
         name == "Space" || name == "Return" || name == "Enter" || name == "Escape" ||
         name == "Back" || name == "Backspace")) {
        skip_ = false;
        skip_all_ = false;
        timer_at_ = -1;
        return;
    }
    // BALDR SKY Dive1 button manager Update 0x5fe980 decides the hovered button on the
    // pad-A bit (0x5fea3a; keyboard Return/Space bind that bit through the hub arrays
    // 0x7596e0/0x759720): callback 2 at 0x5feb22, or SE 3 and stay when the entry is not
    // clickable (+0xc0 == 0, 0x5feb51) -- the same decision as the pointer click above.
    if (profile().is_baldr_sky() && waiting_ == WaitKind::Button && hovered_button_ >= 0 &&
        (name == settings_.key(Settings::KeyA) || name == "Return" || name == "Enter" || name == "Space")) {
        int id = hovered_button_;
        if (auto bm = engine_.scene().button_meta.find(id);
            bm != engine_.scene().button_meta.end() && !bm->second.clickable) {
            play_system_se(3);
            return;
        }
        play_system_se(1);
        button_callback(2, id);
        hovered_button_ = -1;
        continue_vm(id);
        return;
    }
    if (own_ui_ && !ctrl && name != "F3" && name != "F4") return;
    if (handle_bound_key(name)) return;
    if (ctrl) {
        if (in_story() && !held_["ctrl"]) {
            held_["ctrl"] = true;
            run_input_function(Settings::CtrlRow);
        }
    } else if (shift) {
        if (in_story() && !held_["shift"]) {
            held_["shift"] = true;
            run_input_function(Settings::ShiftRow);
        }
    } else if (name == "Space" || name == "Return" || name == "Enter" ||
               (name == "Down" && profile().is_majikoi_family())) {
        advance();
    } else if (!profile().is_majikoi_family() && in_story() && !auto_ && !skip_ &&
               waiting_ != WaitKind::Choice && name == "Up") {
        if (!engine_.scene().history.empty()) {
            play_system_se(1);
            open_backlog(); // Aozora 0x4142e0:2794 / Parfait 0x415500: Up opens Backlog
        }
    } else if (!profile().is_majikoi_family() && in_story() && !auto_ && !skip_ &&
               waiting_ != WaitKind::Choice && name == "Down") {
        control_bar_ = true; // Aozora 0x4142e0:2819 / Parfait 0x415500: Down opens ControlBar
    } else if (!in_story()) {
        return; // the function below is one the scripts can switch off (0x014)
    } else if (name == "Escape" || name == "Back" || name == "Backspace") {
        // Esc and Backspace are pad B (key table 0x57cf20): the B button's function (row 184).
        run_input_function(Settings::BButtonRow);
    }
}

} // namespace nexas
