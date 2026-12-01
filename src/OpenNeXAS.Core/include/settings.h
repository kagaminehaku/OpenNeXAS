#pragma once

#include <map>
#include <string>

namespace nexas {

// Player settings from the config screen (settings.json, shared by all games). Options and
// Sliders hold every Button.dat control by its row, so controls the player does not act on yet
// still keep their state.
class Settings {
public:
    // メッセージ速度 0..32 as the exe keeps it (0x63297c, default 16 at 0x407ffa): a full-width
    // character waits (32 - speed) / 8 frames; 32 shows the text at once.
    int text_speed = 16;
    int auto_delay_ms = 2200;
    double window_opacity = 1;
    float master_volume = 1, bgm_volume = 0.6f, se_volume = 0.8f, voice_volume = 1, system_volume = 0.8f;

    std::map<int, int> options;      // radio group (first Button.dat row) → index; checkbox row → 0/1
    std::map<int, double> sliders;   // other slider rows (effect speeds, skip speed, text colours) → 0..1
    std::map<int, std::string> keys; // KEY page bindings: Button.dat row → key name

    // Button.dat rows of the options the player acts on.
    static constexpr int ScreenModeRow = 68;   // フルスクリーン / 仮想フルスクリーン / ウィンドウ
    static constexpr int CursorRow = 71;       // マウスカーソル: TYPE1 / TYPE2 / システム
    static constexpr int HelpRow = 78;         // 簡易ヘルプ: 表示 / 非表示
    static constexpr int SkipModeRow = 121;    // 全文 / 既読文のみ
    static constexpr int UnderlineRow = 125;   // 表示 / 非表示
    static constexpr int ReadTextAtOnceRow = 127; // 既読メッセージは最速表示する (checkbox): speed 32, no @w (0x469027)
    static constexpr int SimpleCgWindowRow = 151; // CG表示中はシンプルなウィンドウを使用する (checkbox)
    static constexpr int RightClickRow = 176, WheelRow = 180, BButtonRow = 184, CButtonRow = 188,
                         CtrlRow = 192, ShiftRow = 196;
    static constexpr int ScreenEffectRow = 92, StandEffectRow = 93;
    static constexpr int KeyA = 161, KeyB = 162, KeyC = 163;
    static constexpr int KeyPanic = 169, KeyFast = 170, KeyScreenshot = 171, KeyScreenMode = 172,
                         KeySave = 173, KeyLoad = 174, KeyConfig = 175;

    // Functions for right-click / wheel / B / C / CTRL / SHIFT (rows 176-199).
    enum class InputFunction { CloseWindow, Auto, ReadSkip, AllSkip };

    int option(int row) const;
    double slider(int row) const;
    std::string key(int row) const;
    bool skip_unread() const { return option(SkipModeRow) == 0; }
    InputFunction function(int row) const;
    // Duration factor from an effect-speed slider: middle = as scripted, right = instant.
    double effect_factor(int row) const;
    void reset_to_defaults();

    bool load(const std::string& path);
    bool save(const std::string& path) const;
};

} // namespace nexas
