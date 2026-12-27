// What Parfait Remake's keys and mouse buttons do. Each has one of the actions of the settings' last pages (Button.dat rows
// 297-326, a bit each), KeyCommand.dat's at first.
#include "game/game_internal.h"
#include "parfait_remake.h"

namespace nexas {

namespace {

enum Command : int {
    CloseWindow = 1, Voice = 2, PreviousChoice = 4, Backlog = 8, Auto = 0x10, SkipReadHeld = 0x20, SkipRead = 0x40, SkipAllHeld = 0x80,
    SkipAll = 0x100, NextChoice = 0x200, Save = 0x400, Load = 0x800, QuickSave = 0x1000, QuickLoad = 0x2000, Config = 0x4000,
    Title = 0x8000, Minimise = 0x10000, Panic = 0x20000, Suspend = 0x40000, Exit = 0x80000, ScreenMode = 0x100000, Focus = 0x200000,
    LeftClick = 0x400000, WheelClick = 0x800000, RightClick = 0x1000000, Screenshot = 0x2000000, Fast = 0x4000000,
};

// The keys in the order of KeyboardButton.spm, by the names the frontend gives them.
constexpr const char* kKeys[] = {
    "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
    "D1", "D2", "D3", "D4", "D5", "D6", "D7", "D8", "D9", "D0", "OemMinus", "OemPlus", "OemPipe", "Back",
    "Tab", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "OemOpenBrackets", "OemCloseBrackets",
    "A", "S", "D", "F", "G", "H", "J", "K", "L", "OemSemicolon", "OemQuotes", "OemBackslash",
    "LeftShift", "Z", "X", "C", "V", "B", "N", "M", "OemComma", "OemPeriod", "OemQuestion", "AbntC1", "RightShift",
    "LeftCtrl", "Space", "RightCtrl", "Divide", "Multiply", "Subtract", "NumPad7", "NumPad8", "NumPad9", "NumPad4", "NumPad5", "NumPad6",
    "Add", "NumPad1", "NumPad2", "NumPad3", "NumPad0", "Decimal",
};
static_assert(std::size(kKeys) == kParfaitRemakeKeys);

} // namespace

int Game::key_command(const std::string& name) const {
    if (name == "Escape") return RightClick;
    for (int i = 0; i < kParfaitRemakeKeys; ++i)
        if (name == kKeys[i]) return settings_.option(kParfaitRemakeFirstKey + i);
    return -1;
}

bool Game::key_is_right_click(const std::string& name) const { return key_command(name) == RightClick; }
bool Game::key_is_panic(const std::string& name) const { return key_command(name) == Panic; }

bool Game::run_key_command(const std::string& name, bool down) {
    const int command = key_command(name);
    if (command > 0) run_command(command, down);
    return command >= 0;
}

void Game::hold_skip(bool on, bool all) {
    if (on == command_skip_) return;
    if (!on) {
        command_skip_ = false;
        if (skip_) skip_all_ = false, toggle_skip();
        return;
    }
    if (skip_ || !in_story()) return;
    skip_all_ = all;
    if (skip_refused()) {
        skip_all_ = false;
        return;
    }
    command_skip_ = true;
    toggle_skip();
}

void Game::quick_save() {
    if (!can_save()) return;
    confirm(9, [this] {
        if (!save_rotating(kParfaitRemakeFirstQuickSave, kParfaitRemakeFirstQuickSave + 11)) return;
        play_system_se(5);
        info(program_text("クイックセーブしました"));
    });
}

void Game::quick_load() {
    if (engine_.save_info(kParfaitRemakeFirstQuickSave).is_null()) {
        info(program_text("クイックセーブされていません"), false, true);
        play_system_se(3);
        return;
    }
    confirm(10, [this] { load_slot(kParfaitRemakeFirstQuickSave); });
}

void Game::run_command(int command, bool down) {
    if (command == SkipReadHeld || command == SkipAllHeld || command == Fast) return hold_skip(down, command == SkipAllHeld);
    if (!down) return;
    switch (command) {
    case LeftClick: return advance();
    case RightClick: {
        if (backlog_shown_) return pointer(1, pointer_x_, pointer_y_, 1);
        // Two buttons that stand for each other would not end.
        const int right = settings_.option(kParfaitRemakeSettings + 421);
        return run_command(right == RightClick || right == WheelClick ? CloseWindow : right, true);
    }
    case WheelClick: {
        const int wheel = settings_.option(kParfaitRemakeSettings + 422);
        if (wheel != RightClick && wheel != WheelClick) run_command(wheel, true);
        return;
    }
    case Panic: return toggle_panic_mode();
    case Screenshot: {
        Json s = Json::object();
        s["Op"] = "screenshot";
        s["Dir"] = engine_.save_dir() + "/ScreenShot";
        request(s);
        info(program_text("スクリーンショットを保存しました"));
        return;
    }
    case ScreenMode:
        if (keys_down_.count("LeftAlt") || keys_down_.count("RightAlt")) return;
        settings_.options[Settings::ScreenModeRow] = settings_.option(Settings::ScreenModeRow) == 2 ? 0 : 2;
        apply_settings();
        save_settings();
        return;
    case Exit: return run_bar_action(BarAction::Exit);
    default: break;
    }
    if (!in_story()) return;
    switch (command) {
    case CloseWindow: return hide_message_window();
    case Voice: return run_bar_action(BarAction::Voice);
    case PreviousChoice: return run_bar_action(BarAction::PrevChoice);
    case Backlog: return open_backlog();
    case Auto: return toggle_auto();
    case SkipRead:
    case SkipAll:
        skip_all_ = command == SkipAll && !skip_;
        return toggle_skip();
    case NextChoice: return run_bar_action(BarAction::NextChoice);
    case Save: return run_bar_action(BarAction::Save);
    case Load: return run_bar_action(BarAction::Load);
    case QuickSave: return quick_save();
    case QuickLoad: return quick_load();
    case Config: return run_bar_action(BarAction::Config);
    case Title: return run_bar_action(BarAction::Title);
    default: return; // the window's minimising, suspend, focus: nothing yet
    }
}

} // namespace nexas
