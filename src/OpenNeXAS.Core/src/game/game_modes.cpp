#include "game/game_internal.h"

namespace nexas {

// --- Modes ---

void Game::toggle_auto() {
    auto_ = !auto_;
    skip_ = false;
    auto_since_ = now_;
    if (auto_ && waiting_ == WaitKind::Click && !typing_) schedule(auto_wait_ms()); // the counter starts at 0
    // BALDR SKY only, ordinary click waits: cancelling Auto Mode must drop the pending
    // mode-Auto deadline. In the exe the counter only counts while the mode word is
    // 0x400 (0x5c00f9; advance flag set at 0x5c0194, tested at 0x5c0270) and StopAuto
    // merely stores mode 1 (0x5eeb70/0x5eeb7c), so no advance may follow. Scripted @a
    // (end Auto) and @e (end AfterVoice) timers, Time/Choice waits and skip timers
    // are untouched.
    else if (!auto_ && profile().is_baldr_sky() && waiting_ == WaitKind::Click && !typing_ && !fast() &&
             engine_.scene().message.end == MessageEnd::Click)
        timer_at_ = -1;
}

void Game::toggle_skip() {
    // 0x027 SetSkipJump (exe 0x425d14): if a skip jump function >= 0 is armed, pressing skip jumps there.
    if (!skip_ && engine_.scene().skip_jump && engine_.scene().skip_jump_func >= 0 && engine_.vm().program()) {
        int target = engine_.scene().skip_jump_func;
        engine_.scene().skip_jump = false;
        engine_.scene().skip_jump_func = -1;
        start_script(engine_.vm().program()->name, target);
        return;
    }
    // まじこい.exe skip key (case 9 near 0x4264xx): reading-only skip at a line not read before
    // does not start: the info line "未読文はスキップできません" and SystemSE 3. (Turning it on
    // here and stopping after the line let each press skip one unread line.)
    if (!skip_ && skip_refused()) {
        info(program_text("未読文はスキップできません"), false, true);
        play_system_se(3);
        return;
    }
    skip_ = !skip_;
    if (!skip_) skip_all_ = false;
    auto_ = false;
    if (fast()) {
        audio_.stop("voice", 0);
        audio_.stop("sysvoice", 0);
    }
    if (fast() && typing_) finish_typing(true);
    else if (fast() && (waiting_ == WaitKind::Click || waiting_ == WaitKind::Time)) schedule(skip_interval_ms());
}

// Reading-only skip (row 122, not AllSkip) waiting on a line not read before (the exe's
// CMain_IsLineRead 0x4542a0 checks: 0x426xxx, 0x4272cc).
bool Game::skip_refused() {
    return !settings_.skip_unread() && !skip_all_ && waiting_ == WaitKind::Click &&
           !engine_.scene().message_was_read && !playing_extra_;
}

void Game::hide_message_window() {
    if (!engine_.scene().window_visible) return;
    window_hidden_ = !window_hidden_;
}

// Right-click / wheel / B / C / CTRL / SHIFT, as assigned on the KEY page (rows 176-199).
// 0x0ab's function (see SceneState::button_function), run at once; what it changes shows at once.
bool Game::button_callback(int code, int layer) {
    int function = engine_.scene().button_function;
    if (function < 0) return false;
    engine_.vm().run_callback(function, {code, layer});
    present();
    if (!engine_.scene().button_exit) return false;
    engine_.scene().button_exit = false;
    hovered_button_ = -1;
    continue_vm(engine_.scene().button_exit_value);
    return true;
}

// The pointer moving over the 0x0ab buttons: the one it left gets 1, the one it entered 0 (each
// button's hover change, 0x47fc40).
void Game::hover_button(int id) {
    if (id == hovered_button_) return;
    int old = hovered_button_;
    hovered_button_ = id;
    // CSelectButtonManager (Majikoi 0x4625b7 / Aozora 0x42ca10): pointer on another button plays SystemSE_Cursor (0).
    if (id >= 0 && profile().generation != Generation::Parfait) play_system_se(0);
    if (old >= 0 && button_callback(1, old)) return;
    if (id >= 0) button_callback(0, id);
}

void Game::run_input_function(int row, bool released) {
    auto function = settings_.function(row);
    bool legacy = !profile().is_majikoi_family();
    // Aozora 0x4108d0 / Parfait 0x4129d0: ALL 6 rows (RightClick, Wheel, B, C, Ctrl, Shift) use hold-to-skip
    // when assigned Skip (4), keeping Auto Mode intact (hold_skip_ separate from toggle skip_).
    bool hold = legacy || row == Settings::CtrlRow || row == Settings::ShiftRow;
    bool skip_fn = function == Settings::InputFunction::ReadSkip || function == Settings::InputFunction::AllSkip;
    if (released) {
        if (hold && skip_fn) {
            if (legacy) {
                if (hold_skip_) {
                    hold_skip_ = false;
                    if (!skip_) skip_all_ = false;
                    if (auto_ && waiting_ == WaitKind::Click && !typing_) schedule(auto_wait_ms());
                }
            } else if (skip_) {
                skip_all_ = false;
                toggle_skip();
            }
        }
        return;
    }
    // Aozora 0x410f90:736 / Parfait 0x411c90:659-706: right-click or B button exits Auto or Skip Mode instead of hiding window.
    if (legacy && (row == Settings::RightClickRow || row == Settings::BButtonRow)) {
        if (auto_) { toggle_auto(); return; }
        if (skip_) { skip_ = false; skip_all_ = false; timer_at_ = -1; return; }
    }
    switch (function) {
    case Settings::InputFunction::CloseWindow:
        if (row == Settings::RightClickRow && !legacy && !profile().is_baldr_sky()) { // Aozora 0x415350 / Parfait 0x411c90: action 1 hides window
            system_bar_ = !system_bar_;
            if (system_bar_) control_bar_ = false;
        } else {
            hide_message_window();
        }
        break;
    case Settings::InputFunction::SystemMenu: // Baldr Sky Dive1 (2009-03-12) 0x6171ce: value 16; 1 hides the window (0x6170d3)
        system_bar_ = !system_bar_;
        if (system_bar_) control_bar_ = false;
        break;
    case Settings::InputFunction::Auto:
        toggle_auto();
        break;
    case Settings::InputFunction::ReadSkip:
    case Settings::InputFunction::AllSkip:
        if (legacy && hold) {
            if (hold_skip_) return;
            hold_skip_ = true;
            skip_all_ = function == Settings::InputFunction::AllSkip;
            if (fast()) {
                audio_.stop("voice", 0);
                audio_.stop("sysvoice", 0);
                if (typing_) finish_typing(true);
                else if (waiting_ == WaitKind::Click || waiting_ == WaitKind::Time) schedule(skip_interval_ms());
            }
            return;
        }
        if (hold && skip_) return;
        skip_all_ = function == Settings::InputFunction::AllSkip;
        // Ctrl / Shift held (the exe's fast-forward 0x4272cc): at an unread line it just stops,
        // without the info line.
        if (hold && skip_refused()) return;
        toggle_skip();
        break;
    }
}

} // namespace nexas
