#pragma once

#include <array>
#include <map>
#include <string>

namespace nexas {

struct GameProfile;

// Player settings from the config screen (settings.json in the game's save folder). Options and
// Sliders hold every Button.dat control by its row, so controls the player does not act on yet
// still keep their state.
class Settings {
public:
    // メッセージ速度 0..32 as the exe keeps it (0x63297c, default 16 at 0x407ffa): a full-width
    // character waits (32 - speed) / 8 frames; 32 shows the text at once.
    int text_speed = 16;
    // オートモードの速度 0..32 (0x632980, default 16 at 0x4080d2; Button.dat rows 32 and 130): a
    // message waits (2 × its glyphs + 100) × (32 - speed) / 20 + 1 frames (0x43a2e4).
    int auto_speed = 16;
    // スキップモードの速度 0..8 (0x632984, default 8 at 0x40811b; rows 35 and 133): skipping moves
    // on every max(1, 8 - speed) frames (0x427255, 0x43a373).
    int skip_speed = 8;
    // The config column's scroll ([0x63282c]) and the save list's first row ([0x632828]): inside the
    // block the exe keeps in its settings file (0x632608, 0x6d8 bytes, 0x408930 / 0x4083f0).
    int config_scroll = 0, save_scroll = 0;
    // ウィンドウの不透明度 (row 150, [0x63298c], 0..32 kept as / 32, default 32): the message window
    // is drawn at its fade × opacity / 32 (CMessageWindow 0x468a40), nothing else.
    // Baldr Sky differs: Dive1 sets [0x833d00] to 32 at 0x58d913, then 16 at 0x58dbbe,
    // so its profile default is 16/32 (see set_profile_defaults).
    double window_opacity = 1;
    // 文字のフォントタイプ ([0x6328b8], System.dat 13 at start): the font's name, "" for that default.
    std::string font;
    // Volumes (rows 152-156, [0x632960-0x632970], 0..32 kept as / 32; 0x407fd0 sets 32 at 0x4080f8
    // and then 16 in its last statements, 0x4083bf, so they start at 16 / 32): a
    // sound's amplitude is master / 32 × its kind's / 32 × its own fade (BGM 0x41ce60, SE 0x420690,
    // voice 0x425130; system sounds × 192 / 256, 0x409590), set as 2000 × log10(v / 256) hundredths
    // of a dB (0x41acb0); master scales every sound buffer there ([0x57a644] = master × 8).
    float master_volume = 0.5f, bgm_volume = 0.5f, se_volume = 0.5f, voice_volume = 0.5f, system_volume = 0.5f;

    std::map<int, int> options;      // radio group (first Button.dat row) → index; checkbox row → 0/1
    std::map<int, double> sliders;   // other slider rows (effect speeds, skip speed, text colours) → 0..1
    std::map<int, std::string> keys; // KEY page bindings: Button.dat row → key name

    // Button.dat rows of the options the player acts on.
    static constexpr int ScreenModeRow = 68;   // フルスクリーン / 仮想フルスクリーン / ウィンドウ
    static constexpr int CursorRow = 71;       // マウスカーソル: TYPE1 / TYPE2 / システム
    static constexpr int QuickSaveBarRow = 74; // クイックセーブ機能 (0x6328d8: 0 = ON, 1 = OFF)
    static constexpr int HelpRow = 78;         // 簡易ヘルプ: 表示 / 非表示
    static constexpr int BgmTitleRow = 82;     // BGMタイトル表示 (0x6328f8: 0 = ON, 1 = OFF)
    static constexpr int SkipModeRow = 121;    // 全文 / 既読文のみ
    static constexpr int UnderlineRow = 125;   // 表示 / 非表示
    // 句読点で少しウェイトがかかる / かけない (0x632904, default on at 0x408155): 、。… wait 4 × as
    // long (0x46b743).
    static constexpr int PunctuationWaitRow = 123;
    static constexpr int ReadTextAtOnceRow = 127; // 既読メッセージは最速表示する (checkbox): speed 32, no @w (0x469027)
    static constexpr int SimpleCgWindowRow = 151; // CG表示中はシンプルなウィンドウを使用する (checkbox)
    static constexpr int RightClickRow = 176, WheelRow = 180, BButtonRow = 184, CButtonRow = 188,
                         CtrlRow = 192, ShiftRow = 196;
    static constexpr int ScreenEffectRow = 92, StandEffectRow = 93, WindowEffectRow = 94;
    static constexpr int KeyA = 161, KeyB = 162, KeyC = 163, KeyD = 164;
    static constexpr int KeyPanic = 169, KeyFast = 170, KeyScreenshot = 171, KeyScreenMode = 172,
                         KeySave = 173, KeyLoad = 174, KeyConfig = 175;

    // Functions for right-click / wheel / B / C / CTRL / SHIFT (rows 176-199). SystemMenu: Baldr Sky only.
    enum class InputFunction { CloseWindow, Auto, ReadSkip, AllSkip, SystemMenu };

    // Defaults the exe reads from System.dat (columns 14-26, 0x40802c-0x408228), kept separate
    // from saved overrides so reset_to_defaults() restores them.
    void set_profile_defaults(const GameProfile& profile);

    void set_default(int row, int value) { profile_options_[row] = value; }

    int option(int row) const;
    bool voice_switch_on(const GameProfile& profile, int sw) const;
    double slider(int row) const;
    std::string key(int row) const;
    bool skip_unread() const { return option(SkipModeRow) == 0; }
    InputFunction function(int row) const;
    // An effect-speed slider (rows 92-95) as the exe keeps it, 0..32 (default 16).
    int effect_speed(int row) const;
    void reset_to_defaults();
    // Whether the player changed a volume. While not, the game's own default volumes are used, also
    // over those of a file copied from the one earlier versions shared between the games.
    bool volumes_chosen() const { return volumes_chosen_; }
    void use_default_volumes();

    bool load(const std::string& path);
    bool save(const std::string& path) const;

private:
    std::map<int, int> profile_options_;
    std::map<int, double> profile_sliders_;
    // Master, BGM, SE, voice, system. Parfait / Aozora: 1 (0x40 / 0x40), Majikoi: 0.5 (16 / 32), Majikoi S: System.dat.
    std::array<float, 5> default_volumes_{0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    bool volumes_chosen_ = false;
    // Row 150 profile default: 1 (32/32) except Baldr Sky, 0.5 (16/32, Dive1 0x58dbbe).
    // Applied by set_profile_defaults/load/reset while no saved WindowOpacity key chose it.
    double default_window_opacity_ = 1;
    bool window_opacity_chosen_ = false;
    void use_default_window_opacity();
    void set_parfait_remake_defaults(const GameProfile& profile);
};

} // namespace nexas
