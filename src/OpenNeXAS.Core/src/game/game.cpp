#include "game/game_internal.h"
#include "sakahari.h"
#include "support_check.h"
#include "games/force/fight.h"
#include "games/force/force_ui.h"
#include "games/platinum/platinum_ui.h"
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace nexas {

static std::string lower_ascii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(c < 0x80 ? std::tolower(c) : c); });
    return s;
}

// --- Tween ---

// As the exe's counters move (CCounter 0x41dea0 / 0x41e120): one step a frame, n frames; linear
// k / n, accelerating (mode 1, steps 1, 2, 3 …) k (k + 1) / (n (n + 1)), decelerating (mode 2,
// steps n, n - 1 …) (2kn - k² + k) / (n (n + 1)), after k whole frames.
double Tween::at(int64_t now) const {
    if (ms <= 0 || now >= start + ms) return to;
    if (now <= start) return from;
    int64_t n = std::max<int64_t>(1, (static_cast<int64_t>(ms) * 60 + 500) / 1000);
    int64_t k = std::min(n, (now - start) * 60 / 1000);
    double t;
    if (easing == 1) t = static_cast<double>(k * (k + 1)) / static_cast<double>(n * (n + 1));
    else if (easing == 2) t = static_cast<double>(2 * k * n - k * k + k) / static_cast<double>(n * (n + 1));
    else t = static_cast<double>(k) / static_cast<double>(n);
    return from + (to - from) * t;
}

void Tween::go(double target, int64_t now, int duration, int ease) {
    from = at(now);
    to = target;
    start = now;
    ms = duration;
    easing = ease;
}

// --- Layout: positions from the profile (System.dat, GameProfile::Layout); what is left here
// is relative to them, or not found among System.dat's columns yet (measured on the original) ---

static int g_menu_speed = 16;
int menu_speed() { return g_menu_speed; }
void set_menu_speed(int speed) { g_menu_speed = std::clamp(speed, 0, 32); }


const std::vector<Game::BarButton>& Game::control_buttons() {
    // Button.dat x offsets; images are Interface.spm frames; help texts are Button.dat rows 3-13.
    static const std::vector<BarButton> b = {
        {BarAction::Pin, 25, 30, 118, 3}, {BarAction::HideWindow, 55, 40, 120, 4}, {BarAction::Voice, 95, 40, 121, 5},
        {BarAction::PrevChoice, 135, 40, 122, 6}, {BarAction::Backlog, 175, 40, 123, 7}, {BarAction::Auto, 215, 40, 124, 8},
        {BarAction::Skip, 255, 40, 125, 9}, {BarAction::NextChoice, 295, 40, 126, 10}, {BarAction::Save, 335, 80, 127, 11},
        {BarAction::Load, 415, 80, 128, 12}, {BarAction::Config, 495, 80, 129, 13},
    };
    return b;
}

const std::vector<Game::BarButton>& Game::active_control_buttons() const {
    if (profile().generation == Generation::Parfait) {
        // Parfait ControlBar.bmp (584x32): 10 ornate baked-in buttons; frame = ControlBarButton.ani glow mask (0/1/2).
        static const std::vector<BarButton> pb = {
            {BarAction::Pin, 0, 32, 0, 3}, {BarAction::HideWindow, 32, 40, 1, 4}, {BarAction::Voice, 72, 40, 1, 5},
            {BarAction::Backlog, 112, 40, 1, 7}, {BarAction::Auto, 152, 40, 1, 8}, {BarAction::Skip, 192, 40, 1, 9},
            {BarAction::Save, 232, 80, 2, 11}, {BarAction::Load, 312, 80, 2, 12}, {BarAction::Event, 392, 80, 2, 10},
            {BarAction::Config, 472, 80, 2, 13},
        };
        return pb;
    }
    return control_buttons();
}

const std::vector<Game::BarButton>& Game::system_buttons() {
    static const std::vector<BarButton> b = {
        {BarAction::Title, 25, 80, 134, 27}, {BarAction::Exit, 105, 80, 135, 28}, {BarAction::CloseMenu, 185, 80, 136, 29},
    };
    return b;
}

const std::vector<Game::BarButton>& Game::active_system_buttons() const {
    if (profile().generation == Generation::Parfait) {
        // Parfait CSystemBar (0x403e30): x = 520 (0x208), buttons at +8, +88, +168 (width 80).
        static const std::vector<BarButton> pb = {
            {BarAction::Title, 8, 80, 2, 27}, {BarAction::Exit, 88, 80, 2, 28}, {BarAction::CloseMenu, 168, 80, 2, 29},
        };
        return pb;
    }
    return system_buttons();
}

// --- Setup ---

Game::Game() = default;
Game::~Game() {
    stop_support_check();
    if (engine_.is_open()) engine_.save_global();
}

static std::filesystem::path support_u8(const std::string& s) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
#else
    return std::filesystem::u8path(s);
#endif
}

void Game::stop_support_check() {
    if (support_future_.valid()) {
        support_cancel_ = true;
        support_future_.wait();
        support_future_ = {};
    }
    support_cancel_ = false;
}

void Game::start_support_check(const std::string& game_dir, const std::string& save_dir, const std::string& part) {
    stop_support_check();
    support_report_ = Json();
    support_notice_ = false;
    support_key_ = support_check_key(game_dir, part);
    support_path_ = save_dir.empty() ? "" : save_dir + "/support_check.json";
    if (!support_path_.empty()) {
        std::ifstream in(support_u8(support_path_), std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        Json saved = Json::parse(text);
        if (saved["Key"].as_string() == support_key_ && !saved["Report"].is_null()) {
            support_report_ = saved["Report"];
            support_notice_ = support_report_["Issues"].as_int() > 0;
            return;
        }
    }
    support_future_ = std::async(std::launch::async,
                                 [game_dir, part, this] { return check_support(game_dir, &support_cancel_, part); });
}

void Game::poll_support_check() {
    if (support_future_.valid() && support_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        support_report_ = support_future_.get();
        if (!support_report_.is_null()) {
            if (!support_path_.empty()) {
                Json saved = Json::object();
                saved["Key"] = support_key_;
                saved["Report"] = support_report_;
                std::error_code ec;
                std::filesystem::create_directories(support_u8(support_path_).parent_path(), ec);
                std::ofstream(support_u8(support_path_), std::ios::binary) << saved.dump();
            }
            int n = support_report_["Issues"].as_int();
            if (n > 0) fprintf(stderr, "[support] %d unsupported things in this game: %s\n", n, support_path_.c_str());
            support_notice_ = n > 0;
        }
    }
    // Shown once, when the story runs, so it does not cover the title screen's own lines.
    if (support_notice_ && in_story() && !screen_) {
        support_notice_ = false;
        info("OpenNeXAS: " + std::to_string(support_report_["Issues"].as_int()) +
             " things this game uses are not supported yet (support_check.json)");
    }
}

bool Game::open(const std::string& game_dir, const std::string& save_dir, const std::string& settings_path,
                const std::string& part) {
    settings_path_ = settings_path;
    settings_.load(settings_path);
    screen_.reset();
    closing_screens_.clear();
    exiting_ = false;
    exit_sent_ = false;
    in_exit_skit_ = false;
    stand_views_.clear();
    layer_views_.clear();
    dying_layers_.clear();
    dying_stands_.clear();
    ghosts_.clear();
    emitters_.clear();
    textures_.clear();
    texture_ids_.clear();
    frame_pieces_.clear();
    spm_pieces_.clear();
    virtual_frame_ids_.clear();
    next_virtual_frame_ = 100000;
    font_colors_.clear();
    font_colors_loaded_ = false;
    char_color_groups_.clear();
    last_voice_.clear();
    last_voice_char_ = -1;
    last_voice_volume_ = 100;
    extras_reset();
    open_error_.clear();
    if (!engine_.open(game_dir, save_dir, part)) {
        open_error_ = "No .pac archives found in " + game_dir;
        return false;
    }
    const GameProfile& profile = engine_.profile();
    if (!profile.playable()) {
        open_error_ = profile.is_baldr_sky()
                          ? std::string("OpenNeXAS does not play this edition yet.")
                          : "This game is NeXAS generation \"" + std::string(generation_name(profile.generation)) +
                                "\"; OpenNeXAS plays the Majikoi generation (2009 on) only so far.";
        for (const auto& note : profile.notes) open_error_ += "\n" + note;
        engine_.close();
        return false;
    }
    settings_.set_profile_defaults(profile);
    own_ui_.reset();
    if (profile.is_platinum()) {
        own_ui_ = std::make_unique<PlatinumUi>(*this);
        settings_.set_default(Settings::SkipModeRow, 1);
        settings_.set_default(Settings::PunctuationWaitRow, 1);
    }
    if (profile.is_force()) {
        own_ui_ = std::make_unique<ForceUi>(*this);
        engine_.net()->difficulty = [this] {
            const auto it = settings_.options.find(force::Difficulty);
            return std::clamp(it != settings_.options.end() ? it->second : force::option_default(force::Difficulty), 0, 3) - 1;
        };
        settings_.set_default(Settings::SkipModeRow, 1);
        settings_.set_default(Settings::PunctuationWaitRow, 1);
        engine_.vm().force_voice_off = [this](int speaker) {
            const auto it = settings_.options.find(force::FirstVoice + speaker);
            return it != settings_.options.end() && it->second != 0;
        };
    }
    if (profile.is_parfait_remake()) {
        const auto commands = engine_.int_table("KeyCommand.dat");
        for (int i = 0; !commands.empty() && i < std::min<int>(kParfaitRemakeKeys, static_cast<int>(commands[0].size())); ++i)
            settings_.set_default(kParfaitRemakeFirstKey + i, commands[0][i]);
    }
    // Parfait (0x407810) & Aozora (0x408680:945): volume channels default 0x40 (100%), no master slider.
    if (!settings_.volumes_chosen()) settings_.use_default_volumes();
    // Parfait 0x407810:103-104: ControlBar (DAT_00e9a670) and AutoModeBar (DAT_00e9a678) default pinned ON.
    // Aozora 0x409a10 / 0x426b50 / 0x401040: load persisted pin flags (0x10838/3c/40).
    if (profile.generation == Generation::Parfait) {
        bar_pinned_ = true;
        mode_bar_pinned_[0] = true;
    } else if (profile.generation == Generation::Aozora) {
        auto pin = [&](int key) {
            auto it = settings_.options.find(key);
            return it != settings_.options.end() && it->second != 0;
        };
        bar_pinned_ = pin(0x10838);
        save_bar_pinned_ = pin(0x1083c);
        mode_bar_pinned_[0] = pin(0x10840);
    }
    apply_settings();
    start_support_check(game_dir, save_dir, part);
    engine_.vm().clock = [this] { return now_; }; // effects the script waits for end on the frame clock
    if (profile.is_baldr_sky()) {
        // BALDR SKY combat difficulty (Steam 0x1e8/0x1e9, [0x76d43c]): live
        // settings option 660, the ConfigScreen radio group (default index 2
        // when unset, as in ConfigScreen::option_index). The setter only
        // writes the map; persistence rides save_settings() at config
        // close/save points, as a UI radio choice does. Engine::close()
        // clears these callbacks.
        engine_.vm().battle_difficulty_get = [this] {
            auto it = settings_.options.find(660);
            return it == settings_.options.end() ? 2 : it->second;
        };
        engine_.vm().battle_difficulty_set = [this](int v) { settings_.options[660] = v; };
        // BALDR SKY script save-point autosave switch (Steam 0x1a4 -> Dive1 0x1a2 ->
        // [0x833e80]): settings option 650 is the ConfigScreen radio group at Steam rows
        // 650/651 (default index 0 = ON, matching exe default 1 at 0x58dc30; index 1 = OFF
        // -> 0). The exe stores 1/0 in [0x833e80]; the player stores the chosen row in
        // settings.json Options and persists it on config close. Engine::close() clears it.
        engine_.vm().baldr_save_point_autosave_get = [this] {
            auto it = settings_.options.find(650);
            return (it == settings_.options.end() ? 0 : it->second) == 0 ? 1 : 0;
        };
        engine_.vm().baldr_ask_to_save = [this] { // config row 613, on at first (Dive1 0x58c798)
            auto it = settings_.options.find(613);
            return it == settings_.options.end() || it->second != 0;
        };
    }
    engine_.vm().event_playlist_index = [] { return extras_playlist_index(3); };
    engine_.vm().event_playlist_count = [] { return extras_playlist_count(3); };

    // The boot script System.dat names (System.bin function 0: logo, then the game's own title menu).
    Json names = engine_.script_names();
    std::string first;
    for (const auto& n : names.items()) {
        if (lower_ascii(n.as_string()) == lower_ascii(profile.boot_script)) { first = n.as_string(); break; }
    }
    if (profile.is_platinum()) first = profile.boot_script; // in its machine code: platinum_front_script
    if (!first.empty()) {
        start_front_script(first, profile.boot_function);
        return true;
    }
    for (const auto& n : names.items()) {
        std::string lower = n.as_string();
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower == "system.bin") { first = n.as_string(); break; }
        if (first.empty() && lower.rfind("act_a", 0) == 0) first = n.as_string();
    }
    if (first.empty() && names.size() > 0) first = names.items().front().as_string();
    if (!first.empty()) start_script(first, 0);
    else status("No scripts found in " + profile.script_archive + ".pac");
    return true;
}

void Game::apply_settings() {
    set_menu_speed(settings_.effect_speed(95));
    bool pf = engine_.is_open() && profile().generation == Generation::Parfait;
    bool ao = engine_.is_open() && profile().generation == Generation::Aozora;
    if (pf) {
        auto it = settings_.options.find(0x40000 + 0xa6b8);
        bool bank0 = (it == settings_.options.end() || it->second != 0);
        engine_.set_bgm_bank_offset(bank0 ? 0 : 39);
        auto ch_it = settings_.options.find(0x40000 + 0xaf3c);
        int sv_ch = ch_it != settings_.options.end() ? ch_it->second : 0;
        auto vol_it = settings_.options.find(0x40000 + 0xaed0);
        float sv_vol = std::clamp(vol_it != settings_.options.end() ? vol_it->second : 0x40, 0, 0x40) / 64.0f;
        engine_.set_system_voice(sv_ch > 0 ? sv_ch : -1, sv_vol);
    } else if (ao) {
        engine_.set_bgm_bank_offset(0);
        auto ch_it = settings_.options.find(0x10000 + 0x978);
        int sv_ch = ch_it != settings_.options.end() ? ch_it->second : -1;
        auto vol_it = settings_.options.find(0x10000 + 0x908);
        float sv_vol = std::clamp(vol_it != settings_.options.end() ? vol_it->second : 0x40, 0, 0x40) / 64.0f;
        engine_.set_system_voice(sv_ch >= 1 ? sv_ch : -1, sv_vol);
    } else {
        engine_.set_bgm_bank_offset(0);
        engine_.set_system_voice(-1, 1.0f);
        if (profile().is_sakahari() || profile().generation == Generation::MajikoiS)
            if (auto speakers = engine_.load_table("SystemVoice.dat"); speakers && speakers->count() > 2) {
                int row = settings_.option(SakahariSystemVoiceRow);
                if (row < 0 || row >= speakers->count()) row = speakers->count() - 1;
                engine_.set_system_voice(speakers->get_int(row, 0), 1.0f);
                engine_.set_system_voice_character(speakers->get_int(row, 0));
            }
        if (profile().is_parfait_remake()) engine_.set_system_voice_character(settings_.option(kParfaitRemakeSystemVoice));
    }
    Json master = Json::object();
    master["Op"] = "master";
    // Parfait (0x4055e0) & Aozora (0x402540): no master volume slider; Parfait SE is halved (sar 1).
    master["Volume"] = (pf || ao) ? 1.0 : static_cast<double>(settings_.master_volume);
    request(master);
    if (!settings_.font.empty()) {
        Json f = Json::object();
        f["Op"] = "font";
        f["Name"] = settings_.font;
        request(f);
    }
    float se_vol = pf ? settings_.se_volume * 0.5f : settings_.se_volume;
    engine_.set_volumes(settings_.bgm_volume, se_vol, settings_.voice_volume);
    // Live-update every active channel (bgm, bgm2, voice, se0..se15) when Config sliders move (Aozora 0x402540 / 0x42bf30).
    for (const auto& [ch, v] : engine_.active_channel_volumes()) {
        Json vol = Json::object();
        vol["Op"] = "setvolume";
        vol["Channel"] = ch;
        vol["Volume"] = static_cast<double>(v);
        request(vol);
    }
    Json full = Json::object();
    full["Op"] = "fullscreen";
    full["On"] = settings_.option(Settings::ScreenModeRow) != 2;
    request(full);
    update_cursor();
}

void Game::save_settings() { settings_.save(settings_path_); }

// The animated cursors Config offers; the type after them is the system's. Baldr Sky (Dive1 of 2009-03-12,
// 0x625b03-0x625b1a) has four, at the Interface.spm animation of System.dat column 258 (260 here) + type.
int Game::custom_cursors() const {
    return engine_.is_open() && (profile().is_majikoi_s_family() || profile().is_baldr_sky()) ? 4 : 2;
}

int Game::cursor_anim(int type) const {
    if (!profile().is_baldr_sky()) return profile().ui_number(260 + type, -1);
    int base = profile().ui_number(260, -1);
    return base < 0 ? -1 : base + type;
}

void Game::update_cursor() {
    // CMouseCursor: Majikoi S & Majikoi A (EXE A-1 0x49b570 / 0x49b790 / 0x49b840) have 4 custom
    // animated cursors (System.dat cols 477..480 in S, 444..447 in A; type 4 = OS cursor).
    int max_custom = custom_cursors();
    int type = std::clamp(settings_.option(Settings::CursorRow), 0, max_custom);
    if (panic_mode_) {
        // Aozora 0x411e00:1080 / Parfait 0x411810: Panic Mode shows the standard OS cursor (ShowCursor(1)).
        cursor_canvas_ = false;
        cursor_ani_ = false;
        if (cursor_type_ != 2) {
            cursor_type_ = 2;
            Json j = Json::object();
            j["Op"] = "cursor";
            j["Type"] = 2;
            request(j);
        }
        return;
    }
    bool hidden_scene = engine_.is_open() && engine_.scene().cursor_hidden;
    // CMouseCursor (Majikoi 0x41f2f0 Interface.spm; Aozora/Parfait Mouse.ani): hide OS cursor
    // and draw the animated cursor in-canvas with smooth fade and idle auto-hide.
    bool anim_avail = false;
    bool use_ani = false;
    if (!hidden_scene && type < max_custom && engine_.is_open()) {
        if (profile().is_majikoi_family()) {
            int anim_id = cursor_anim(type);
            anim_avail = anim_id >= 0 && engine_.spm_animation(InterfaceSpm, anim_id) != nullptr;
        } else {
            const SpmFile* ani = engine_.load_spm("Mouse.ani");
            if (ani && !ani->frames.empty()) {
                anim_avail = true;
                use_ani = true;
            }
        }
    }
    cursor_canvas_ = anim_avail;
    cursor_ani_ = use_ani;
    int os_type = hidden_scene || anim_avail ? 3 : (type >= max_custom ? 2 : type);
    if (os_type == cursor_type_) return;
    cursor_type_ = os_type;
    Json j = Json::object();
    j["Op"] = "cursor";
    j["Type"] = os_type; // 0 TYPE1 (katana), 1 TYPE2 (rapier), 2 OS cursor, 3 hidden (or in-canvas)
    request(j);
}

void Game::step_cursor() {
    if (!engine_.is_open()) return;
    ++cursor_ticks_;
    bool hidden = engine_.scene().cursor_hidden || panic_mode_;
    bool in_bounds = pointer_seen_ && pointer_x_ >= 0 && pointer_y_ >= 0 && pointer_x_ < ScreenWidth && pointer_y_ < ScreenHeight;
    bool ao = profile().generation == Generation::Aozora;
    bool pf = profile().generation == Generation::Parfait;
    int idle_ms = profile().rules.cursor_idle_hide_ms; // Aozora 0x410800 / Parfait 0x4128f0: 300 frames (5 s)
    // Parfait 0x4128f0: auto-hide on 300-frame idle ONLY during Auto Mode (0x10000); key press hides immediately.
    // Majikoi 0x41f3ac / 0x41f41f: unconditional idle auto-hide in story mode (no Config toggle; row 74 is Quick-Save Bar).
    // Majikoi S 0x511c52 / 0x511d25 ([0x82a120], row 126) & A-1 0x49b4c0 / 0x49b5c7 ([0x67c560], row 135): checkbox 1126.
    // Baldr Sky Dive1 (2009-03-12) 0x625bbb / 0x625c39 ([0x871828], Button.dat row 612): kept in 1126 too.
    bool mjk_auto_hide = !(profile().is_majikoi_s_family() || profile().is_baldr_sky()) || settings_.option(1126) != 0;
    bool auto_hide = ao
        ? (cursor_key_hidden_ || (now_ - last_pointer_move_ > idle_ms))
        : pf
            ? (cursor_key_hidden_ || (auto_ && !screen_ && !backlog_open_ && !confirm_ && (now_ - last_pointer_move_ > idle_ms)))
            : (mjk_auto_hide && in_story() && !screen_ && !backlog_open_ &&
               !confirm_ && (now_ - last_pointer_move_ > idle_ms));
    bool show = !hidden && in_bounds && !auto_hide;
    cursor_alpha_ = std::clamp(cursor_alpha_ + (show ? 32 : -32), 0, 256);
    if (!cursor_canvas_ && !hidden && (ao || pf || mjk_auto_hide)) {
        int max_custom = custom_cursors();
        int cur = std::clamp(settings_.option(Settings::CursorRow), 0, max_custom);
        int want = show ? (cur >= max_custom ? 2 : cur) : 3;
        if (want != cursor_type_) {
            cursor_type_ = want;
            Json j = Json::object();
            j["Op"] = "cursor";
            j["Type"] = want;
            request(j);
        }
    }
}

void Game::draw_cursor(DrawList& list) {
    if (!cursor_canvas_ || cursor_alpha_ <= 0 || !pointer_seen_ || panic_mode_) return;
    int max_custom = custom_cursors();
    int type = std::clamp(settings_.option(Settings::CursorRow), 0, max_custom - 1);
    if (cursor_ani_) {
        int fi = -1;
        if (const SpmFile* m = engine_.load_spm("Mouse.ani"); m && !m->animations.empty()) {
            // Aozora stores each cursor style in its own anim (0: pencil, 1: arrow);
            // Parfait packs both static styles into anim 0 as 1(+0) 0(+0) (feather / fork).
            if (type < static_cast<int>(m->animations.size()))
                fi = m->animations[type].frame_at(0, true);
            else if (type < static_cast<int>(m->animations[0].steps.size()))
                fi = m->animations[0].steps[type].frame;
        }
        if (fi < 0) fi = type;
        draw_spm(list, "Mouse.ani", fi, pointer_x_, pointer_y_, cursor_alpha_ / 256.0);
        return;
    }
    int anim_id = cursor_anim(type);
    if (anim_id < 0) return;
    draw_interface_anim(list, anim_id, cursor_ticks_, pointer_x_, pointer_y_, cursor_alpha_ / 256.0);
}

void Game::toggle_panic_mode() {
    bool legacy = engine_.is_open() && !profile().is_majikoi_family();
    if (!panic_mode_ && legacy && waiting_ == WaitKind::Movie)
        return; // Aozora 0x411e00:1072 / Parfait 0x411810: cannot enter Panic Mode during Movie
    panic_mode_ = !panic_mode_;
    panic_blink_ = 0;
    panic_blink_ms_ = 0;
    if (legacy) {
        // Aozora 0x411e00:1080-1109 / Parfait 0x411810:325-378: pause BGM & all SE channels, stop voice on enter; resume on exit.
        audio_.set_paused("bgm", panic_mode_);
        audio_.set_paused("bgm2", panic_mode_);
        for (int ch = 0; ch < 16; ++ch) audio_.set_paused("se" + std::to_string(ch), panic_mode_);
        if (panic_mode_) {
            audio_.stop("voice", 0);
            audio_.stop("sysvoice", 0);
        }
    } else {
        audio_.set_master(panic_mode_ ? 0.0f : settings_.master_volume);
    }
    Json t = Json::object();
    t["Op"] = "title";
    // PanicMode window title: S col 18 / A col 22 (EXE A-1 0x47514d); earlier games col 8.
    t["Title"] = panic_mode_
        ? (profile().is_majikoi_s_family() ? profile().s_text(18, "無題 - メモ帳") : profile().text(8, "無題 - メモ帳"))
        : "";
    request(t);
    update_cursor();
}

// CBGMName (0x458450 / 0x458750): top-right BGM track title toast with bouncing '♪' for 160 frames.
void Game::show_bgm_toast(const std::string& title) {
    if (own_ui_ || title.empty() || fast() || settings_.option(Settings::BgmTitleRow) != 0) return;
    BgmToast t;
    t.title = title;
    t.frame = 0;
    t.fade = 0;
    t.closing = false;
    t.note_y = profile().rules.bgm_toast_note_y;
    bgm_toast_ = std::move(t);
}

void Game::step_bgm_toast() {
    if (!bgm_toast_) return;
    BgmToast& t = *bgm_toast_;
    if (t.closing) {
        if (--t.fade <= 0) bgm_toast_.reset();
        return;
    }
    if (t.fade < 6) ++t.fade;
    switch (t.frame / 2) {
    case 0x10: case 0x11: case 0x17: case 0x1a: case 0x1b: case 0x21: ++t.note_y; break;
    case 0x13: case 0x14: case 0x15: case 0x1d: case 0x1e: case 0x1f: --t.note_y; break;
    default: break;
    }
    if (++t.frame >= 0xa0) t.closing = true;
}

void Game::draw_bgm_toast(DrawList& list) {
    if (!bgm_toast_ || bgm_toast_->fade <= 0) return;
    const BgmToast& t = *bgm_toast_;
    const GameProfile& p = profile();
    bool ao = p.generation == Generation::Aozora;
    int char_w = ao ? 14 : p.ui_number(464, 16); // Aozora CBGMName 0x402990: group 10 = 14x21
    int char_h = ao ? 21 : p.ui_number(465, 18);
    int bytes = 0;
    for (char32_t ch : utf8_to_utf32(t.title)) bytes += (ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F)) ? 1 : 2;
    double base_x = ScreenWidth - (char_w * bytes) / 2.0 - p.ui_number(42, 30) - 0x38;
    base_x = std::clamp(base_x, 8.0, ScreenWidth - 48.0);
    // Aozora CBGMName 0x402820: 8-frame decelerating counter (sum 8+7+...+1 = 36 = 0x24 -> 32 px).
    // Majikoi 0x458450: 36-frame decelerating counter.
    double slide;
    if (ao) {
        int k = std::min(t.frame, 8);
        int acc = k * (17 - k) / 2;
        slide = (acc * 32.0) / 36.0;
    } else {
        double u = std::clamp(t.frame / 36.0, 0.0, 1.0);
        slide = 32.0 * (1.0 - (1.0 - u) * (1.0 - u));
    }
    double alpha = std::clamp(t.fade / 6.0, 0.0, 1.0);
    TextStyle s;
    s.char_width = char_w;
    s.font_size = char_h;
    s.row_pitch = char_h + 2;
    s.max_row_width = ScreenWidth;
    s.outline = 1.5;
    s.gradient = false;
    s.top = s.bottom = 0xFFFFFFFF;
    draw_text(list, program_text("♪"), s, base_x + slide, t.note_y, alpha);
    draw_text(list, t.title, s, base_x + 18.0 + slide, 4.0, alpha);
}

// CDayWindow (0x45c000 / 0x45c060): date HUD at System.dat cols 150/151, fading alpha ±32/frame.
// In Parfait (2005) & Aozora (2006), draws DayWindow.ani (frame 0 = 217x56 ornate plaque,
// frames 1..10 = digits 0..9, frame 11 = '/', Parfait 12/13 = 月/日 + 14..20 = 月曜..日曜,
// Aozora 12..18 = 月曜..日曜).
void Game::draw_day_window(DrawList& list) {
    if (day_window_alpha_ <= 0) return;
    bool ao = profile().generation == Generation::Aozora;
    if (ao) {
        auto it = settings_.options.find(0x10864); // Aozora CDayWindow::Draw 0x40a6f0: DAT_00a86864
        if (it != settings_.options.end() && it->second == 0) return;
    }
    const SceneState& sc = engine_.scene();
    if (!ao && sc.date_month <= 0 && sc.date_day <= 0) return;
    double alpha = day_window_alpha_ / 256.0;
    const GameProfile::Layout& l = layout();
    double x = ao ? static_cast<double>(l.day_window_x) : static_cast<double>(profile().number(150, 16));
    double y = ao ? static_cast<double>(l.day_window_y) : static_cast<double>(profile().number(151, 16));

    if (const SpmFile* dw = engine_.load_spm("DayWindow.ani"); dw && dw->frames.size() >= 19) {
        draw_spm(list, "DayWindow.ani", 0, x, y, alpha);
        if (ao && (sc.date_month < 0 || sc.date_day < 0)) return;
        bool has_kanji_md = dw->frames.size() >= 21; // Parfait has 月 (12), 日 (13), weekdays 14..20
        int wd_base = has_kanji_md ? 14 : 12;
        // Aozora CDayWindow::Refresh (0x40aaf2): anim = 12 + date_weekday directly (no -1 offset).
        int wd = ao ? (12 + std::clamp(sc.date_weekday, 0, 6))
                    : (wd_base + ((std::clamp(sc.date_weekday, 0, 6) + 6) % 7));

        std::vector<int> glyphs;
        auto push_num = [&](int v) {
            if (v >= 10) glyphs.push_back(1 + ((v / 10) % 10));
            glyphs.push_back(1 + (v % 10));
        };
        push_num(sc.date_month);
        glyphs.push_back(has_kanji_md ? 12 : 11); // 月 or /
        push_num(sc.date_day);
        if (has_kanji_md) glyphs.push_back(13);   // 日

        double kern = ao ? 2.0 : 1.0;        // Aozora 0x40a8a0: +2 px kerning between digits/slash
        double wd_gap = ao ? 25.0 : 6.0;     // Aozora 0x40a8a0: +0x19 (+25) extra gap before weekday
        double total_w = 0;
        std::vector<double> gw;
        gw.reserve(glyphs.size());
        for (int g : glyphs) {
            double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            double w = spm_rect("DayWindow.ani", g, x0, y0, x1, y1) ? (x1 - x0) : 14.0;
            gw.push_back(w);
            total_w += w + kern;
        }
        double wx0 = 0, wy0 = 0, wx1 = 0, wy1 = 0;
        double wd_w = spm_rect("DayWindow.ani", wd, wx0, wy0, wx1, wy1) ? (wx1 - wx0) : 40.0;
        total_w += wd_gap + wd_w;

        double plate_w = 217.0, plate_h = 56.0;
        if (!ao) {
            double px0 = 0, py0 = 0, px1 = 0, py1 = 0;
            if (spm_rect("DayWindow.ani", 0, px0, py0, px1, py1)) {
                plate_w = px1 - px0;
                plate_h = py1 - py0;
            }
        }
        double cx = ao ? (x + l.day_text_cx - total_w * 0.5) : (x + (plate_w - total_w) * 0.5);
        double cy = ao ? (y + l.day_text_y) : (y + plate_h * 0.5);
        for (size_t i = 0; i < glyphs.size(); ++i) {
            double gx0 = 0, gy0 = 0, gx1 = 0, gy1 = 0;
            spm_rect("DayWindow.ani", glyphs[i], gx0, gy0, gx1, gy1);
            draw_spm(list, "DayWindow.ani", glyphs[i], cx - gx0, cy, alpha);
            cx += gw[i] + kern;
        }
        cx += wd_gap;
        draw_spm(list, "DayWindow.ani", wd, cx - wx0, cy, alpha);
        return;
    }

    static const char* const kWeekdays[7] = {"日", "月", "火", "水", "木", "金", "土"};
    char buf[64];
    snprintf(buf, sizeof(buf), "%d/%d (%s)", sc.date_month, sc.date_day, kWeekdays[std::clamp(sc.date_weekday, 0, 6)]);
    TextStyle s;
    s.font_size = 20;
    s.char_width = 18;
    s.row_pitch = 22;
    s.max_row_width = 200;
    s.outline = 1.5;
    s.gradient = false;
    s.top = s.bottom = 0xFFFFFFFF;
    double w = text_width(utf8_to_utf32(buf), s) + 20;
    fill(list, x, y, w, 30, (static_cast<uint32_t>(alpha * 160) << 24) | 0x101828u);
    draw_text(list, buf, s, x + 10, y + 5, alpha);
}

} // namespace nexas
