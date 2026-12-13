#include "game.h"
#include "opcodes.h"
#include "support_check.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <filesystem>
#include <fstream>

namespace nexas {

// game_ui_aozora.cpp: Aozora's bars in play.
double aozora_bar_x(Game& g, int kind);
std::string aozora_button_help(Game& g, int row);
void aozora_bar_step(Game& g, std::initializer_list<int> hovered);
void aozora_draw_bar(Game& g, DrawList& list, int kind, double c, bool pinned, int speed);
int aozora_bar_row_at(Game& g, int kind, double c, double px, double py);
int aozora_bar_speed_at(Game& g, double c, double px);
void aozora_draw_event_chip(Game& g, DrawList& list, int event_id, double cx, double cy);
namespace screen_ui { void info_chip(Game& g, DrawList& list, int cx, int cy, int w, int h, int s, double alpha); }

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

static const char* const InterfaceSpm = "Interface.spm";
static int g_menu_speed = 16;
int menu_speed() { return g_menu_speed; }
void set_menu_speed(int speed) { g_menu_speed = std::clamp(speed, 0, 32); }

// A backlog entry's text is a text object of type 0x10: bit 4 → window-type entry 4 → size group 2,
// the message's own font (0x468f2f), column 121 wide (0x465706).
static TextStyle backlog_style(const GameProfile::Layout& l) {
    TextStyle s;
    s.char_width = l.font_width + l.font_spacing;
    s.row_pitch = l.font_height + l.line_gap;
    s.max_row_width = l.text_width;
    s.kinsoku = l.kinsoku, s.hang_indent = l.hang_indent; // type 0x10 (0x46aa30: types & 0x13)
    return s;
}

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

void Game::start_support_check(const std::string& game_dir, const std::string& save_dir) {
    stop_support_check();
    support_report_ = Json();
    support_notice_ = false;
    support_key_ = support_check_key(game_dir);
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
    support_future_ = std::async(std::launch::async, [game_dir, this] { return check_support(game_dir, &support_cancel_); });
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

bool Game::open(const std::string& game_dir, const std::string& save_dir, const std::string& settings_path) {
    settings_path_ = settings_path;
    std::error_code sec;
    bool had_settings = !settings_path.empty() && std::filesystem::exists(std::filesystem::u8path(settings_path), sec);
    settings_.load(settings_path);
    screen_.reset();
    closing_screens_.clear();
    stand_views_.clear();
    layer_views_.clear();
    dying_layers_.clear();
    dying_stands_.clear();
    ghosts_.clear();
    textures_.clear();
    texture_ids_.clear();
    frame_pieces_.clear();
    spm_pieces_.clear();
    virtual_frame_ids_.clear();
    next_virtual_frame_ = 100000;
    font_colors_.clear();
    font_colors_loaded_ = false;
    char_color_groups_.clear();
    open_error_.clear();
    if (!engine_.open(game_dir, save_dir)) {
        open_error_ = "No .pac archives found in " + game_dir;
        return false;
    }
    const GameProfile& profile = engine_.profile();
    if (!profile.playable()) {
        open_error_ = "This game is NeXAS generation \"" + std::string(generation_name(profile.generation)) +
                      "\"; OpenNeXAS plays the Majikoi generation (2009 on) only so far.";
        for (const auto& note : profile.notes) open_error_ += "\n" + note;
        engine_.close();
        return false;
    }
    settings_.set_profile_defaults(profile);
    if (!had_settings && profile.generation != Generation::Majikoi) {
        // Parfait (0x407810) & Aozora (0x408680:945): volume channels default 0x40 (100%), no master slider.
        settings_.master_volume = 1.0f;
        settings_.bgm_volume = 1.0f;
        settings_.se_volume = 1.0f;
        settings_.voice_volume = 1.0f;
        settings_.system_volume = 1.0f;
    }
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
    start_support_check(game_dir, save_dir);
    engine_.vm().clock = [this] { return now_; }; // effects the script waits for end on the frame clock

    // The boot script System.dat names (System.bin function 0: logo, then the game's own title menu).
    Json names = engine_.script_names();
    std::string first;
    for (const auto& n : names.items()) {
        if (lower_ascii(n.as_string()) == lower_ascii(profile.boot_script)) { first = n.as_string(); break; }
    }
    if (!first.empty()) {
        start_script(first, profile.boot_function);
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
    else status("No scripts found in Script.pac");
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

void Game::update_cursor() {
    int type = std::clamp(settings_.option(Settings::CursorRow), 0, 2);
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
    if (engine_.is_open() && engine_.scene().cursor_hidden) type = 3; // 0x012 (endings)
    // CMouseCursor (Majikoi 0x41f2f0 Interface.spm; Aozora/Parfait Mouse.ani): hide OS cursor
    // and draw the animated cursor in-canvas with smooth fade and idle auto-hide.
    bool anim_avail = false;
    bool use_ani = false;
    if ((type == 0 || type == 1) && engine_.is_open()) {
        if (profile().generation == Generation::Majikoi) {
            int anim_id = profile().number(260 + type, -1);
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
    int os_type = anim_avail ? 3 : type;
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
    int idle_ms = (ao || pf) ? 5000 : 3000; // Aozora 0x410800 / Parfait 0x4128f0: 300 frames (5 s)
    // Parfait 0x4128f0: auto-hide on 300-frame idle ONLY during Auto Mode (0x10000); key press hides immediately.
    bool auto_hide = ao
        ? (cursor_key_hidden_ || (now_ - last_pointer_move_ > idle_ms))
        : pf
            ? (cursor_key_hidden_ || (auto_ && !screen_ && !backlog_open_ && !confirm_ && (now_ - last_pointer_move_ > idle_ms)))
            : (settings_.option(Settings::CursorAutoHideRow) == 0 && in_story() && !screen_ && !backlog_open_ &&
               !confirm_ && (now_ - last_pointer_move_ > idle_ms));
    bool show = !hidden && in_bounds && !auto_hide;
    cursor_alpha_ = std::clamp(cursor_alpha_ + (show ? 32 : -32), 0, 256);
    if (!cursor_canvas_ && !hidden && (ao || pf || settings_.option(Settings::CursorAutoHideRow) == 0)) {
        int want = show ? std::clamp(settings_.option(Settings::CursorRow), 0, 2) : 3;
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
    int type = std::clamp(settings_.option(Settings::CursorRow), 0, 1);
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
    int anim_id = profile().number(260 + type, -1);
    if (anim_id < 0) return;
    draw_interface_anim(list, anim_id, cursor_ticks_, pointer_x_, pointer_y_, cursor_alpha_ / 256.0);
}

void Game::toggle_panic_mode() {
    bool legacy = engine_.is_open() && profile().generation != Generation::Majikoi;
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
    t["Title"] = panic_mode_ ? profile().text(8, "無題 - メモ帳") : "";
    request(t);
    update_cursor();
}

// CBGMName (0x458450 / 0x458750): top-right BGM track title toast with bouncing '♪' for 160 frames.
void Game::show_bgm_toast(const std::string& title) {
    if (title.empty() || fast() || settings_.option(Settings::BgmTitleRow) != 0) return;
    BgmToast t;
    t.title = title;
    t.frame = 0;
    t.fade = 0;
    t.closing = false;
    t.note_y = profile().generation == Generation::Aozora ? 3 : 4;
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
    int char_w = ao ? 14 : p.number(464, 16); // Aozora CBGMName 0x402990: group 10 = 14x21
    int char_h = ao ? 21 : p.number(465, 18);
    int bytes = 0;
    for (char32_t ch : utf8_to_utf32(t.title)) bytes += (ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F)) ? 1 : 2;
    double base_x = ScreenWidth - (char_w * bytes) / 2.0 - p.number(42, 30) - 0x38;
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
    draw_text(list, "♪", s, base_x + slide, t.note_y, alpha);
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

// --- Textures and drawing helpers ---

int Game::texture(const TextureKey& key) {
    auto it = texture_ids_.find(key);
    if (it != texture_ids_.end()) return it->second;
    int id = static_cast<int>(textures_.size()) + 1;
    textures_.push_back(key);
    texture_ids_[key] = id;
    return id;
}

Json Game::texture_info(int id) const {
    if (id == MovieTexture) {
        Json j = Json::object();
        j["Movie"] = true;
        return j;
    }
    if (id <= 0 || id > static_cast<int>(textures_.size())) return Json();
    const TextureKey& k = textures_[id - 1];
    Json j = Json::object();
    if (k.archive.empty()) j["Path"] = k.file;
    else {
        j["Archive"] = k.archive;
        j["File"] = k.file;
    }
    j["Keyed"] = k.keyed;
    if (!k.mask_file.empty()) {
        j["MaskArchive"] = k.mask_archive;
        j["MaskFile"] = k.mask_file;
    }
    if (!k.patch_file.empty()) {
        j["PatchArchive"] = k.patch_archive;
        j["PatchFile"] = k.patch_file;
        j["PatchX"] = k.patch_x;
        j["PatchY"] = k.patch_y;
    }
    j["Effect"] = Engine::effect_to_json(k.effect);
    return j;
}

const std::vector<Engine::Piece>& Game::frame_pieces(int frame) {
    auto it = frame_pieces_.find(frame);
    if (it != frame_pieces_.end()) return it->second;
    if (frame < 0 || frame >= 100000) {
        static const std::vector<Engine::Piece> empty;
        return empty;
    }
    ImageLayer layer;
    layer.file = InterfaceSpm;
    layer.frame = frame;
    return frame_pieces_[frame] = engine_.pieces(layer);
}

void Game::draw_frame(DrawList& list, int frame, double x, double y, double opacity, int32_t flags, const ImageEffect& effect) {
    for (const auto& p : frame_pieces(frame)) {
        ImageEffect e = effect.kind() || effect.flip_x() || effect.flip_y() ? effect : p.effect;
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, p.keyed, e, p.mask.archive, p.mask.file});
        item.flags = flags;
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>(p.sh);
        item.x = static_cast<float>(x + p.dx); item.y = static_cast<float>(y + p.dy);
        item.w = static_cast<float>(p.dw); item.h = static_cast<float>(p.dh);
        // No blit of the caller's own: the part's flag and alpha (CAnime 0x52a330). The part
        // flips (bits 0x30000000) are not used by any Interface.spm part.
        item.opacity = static_cast<float>(opacity * std::clamp(p.alpha, 0, 256) / 256.0);
        if (p.blit != 0 && p.blit != 0x80) item.aux = p.blit;
    }
}

const std::vector<Engine::Piece>& Game::spm_pieces(const std::string& file, int frame) {
    auto key = std::make_pair(file, frame);
    auto it = spm_pieces_.find(key);
    if (it != spm_pieces_.end()) return it->second;
    ImageLayer layer;
    layer.file = file;
    layer.frame = frame;
    return spm_pieces_[key] = frame >= 0 ? engine_.pieces(layer, true) : std::vector<Engine::Piece>{};
}

int Game::spm_frame(const std::string& file, int anim, int64_t ticks) {
    const SpmAnimation* a = engine_.spm_animation(file, anim);
    return a ? a->frame_at(ticks, true) : -1;
}

void Game::draw_spm(DrawList& list, const std::string& file, int frame, double x, double y, double opacity, int32_t blit,
                    uint32_t color) {
    for (const auto& p : spm_pieces(file, frame)) {
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
        item.aux = blit;
        item.color = color;
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>(p.sh);
        item.x = static_cast<float>(x + p.dx); item.y = static_cast<float>(y + p.dy);
        item.w = static_cast<float>(p.dw); item.h = static_cast<float>(p.dh);
        item.opacity = static_cast<float>(opacity);
    }
}

bool Game::spm_rect(const std::string& file, int frame, double& x0, double& y0, double& x1, double& y1) {
    const auto& pieces = spm_pieces(file, frame);
    if (pieces.empty()) return false;
    x0 = y0 = 1e9;
    x1 = y1 = -1e9;
    for (const auto& p : pieces) {
        x0 = std::min(x0, p.dx), y0 = std::min(y0, p.dy);
        x1 = std::max(x1, p.dx + p.dw), y1 = std::max(y1, p.dy + p.dh);
    }
    return true;
}

void Game::draw_frame_blit(DrawList& list, int frame, double x, double y, int32_t blit, uint32_t color, double opacity) {
    for (const auto& p : frame_pieces(frame)) {
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
        item.aux = blit;
        item.color = color;
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>(p.sh);
        item.x = static_cast<float>(x + p.dx); item.y = static_cast<float>(y + p.dy);
        item.w = static_cast<float>(p.dw); item.h = static_cast<float>(p.dh);
        item.opacity = static_cast<float>(opacity);
    }
}

void Game::draw_frame_stretched(DrawList& list, int frame, double x, double y, double w, double h, double opacity) {
    for (const auto& p : frame_pieces(frame)) {
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>(p.sh);
        item.x = static_cast<float>(x); item.y = static_cast<float>(y);
        item.w = static_cast<float>(w); item.h = static_cast<float>(std::max(0.0, h));
        item.opacity = static_cast<float>(opacity);
    }
}

void Game::draw_asset(DrawList& list, const std::string& file, const std::string& mask_file, double x, double y,
                      double opacity, int32_t blit, uint32_t color, bool keyed) {
    AssetRef ref = engine_.find(file, {"System", "Visual", "Bg"});
    if (!ref.valid()) return;
    int w = 0, h = 0;
    if (!engine_.size_of(ref, w, h) || w <= 0 || h <= 0) return;
    AssetRef mref;
    if (!mask_file.empty()) mref = engine_.find(mask_file, {"System", "Visual", "Bg"});
    DrawItem& item = list.add(DrawKind::Sprite);
    item.texture = texture({ref.archive, ref.file, keyed && !mref.valid(), {}, mref.archive, mref.file});
    item.aux = blit;
    item.color = color;
    item.sx = 0; item.sy = 0;
    item.sw = static_cast<float>(w); item.sh = static_cast<float>(h);
    item.x = static_cast<float>(x); item.y = static_cast<float>(y);
    item.w = static_cast<float>(w); item.h = static_cast<float>(h);
    item.opacity = static_cast<float>(opacity);
}

void Game::draw_asset_cropped(DrawList& list, const std::string& file, double sx, double sy, double sw, double sh,
                              double x, double y, double opacity) {
    AssetRef ref = engine_.find(file, {"System", "Visual", "Bg"});
    if (!ref.valid()) return;
    DrawItem& item = list.add(DrawKind::Sprite);
    item.texture = texture({ref.archive, ref.file, false, {}});
    item.sx = static_cast<float>(sx); item.sy = static_cast<float>(sy);
    item.sw = static_cast<float>(sw); item.sh = static_cast<float>(sh);
    item.x = static_cast<float>(x); item.y = static_cast<float>(y);
    item.w = static_cast<float>(sw); item.h = static_cast<float>(sh);
    item.opacity = static_cast<float>(opacity);
}

void Game::draw_texture(DrawList& list, const TextureKey& key, double x, double y, double w, double h, double opacity,
                        int32_t flags) {
    DrawItem& item = list.add(DrawKind::Sprite);
    item.texture = texture(key);
    item.flags = flags;
    item.sw = -1; // whole texture
    item.x = static_cast<float>(x); item.y = static_cast<float>(y);
    item.w = static_cast<float>(w); item.h = static_cast<float>(h);
    item.opacity = static_cast<float>(opacity);
}

void Game::fill(DrawList& list, double x, double y, double w, double h, uint32_t argb, int32_t flags) {
    DrawItem& item = list.add(DrawKind::Fill);
    item.flags = flags;
    item.x = static_cast<float>(x); item.y = static_cast<float>(y);
    item.w = static_cast<float>(w); item.h = static_cast<float>(h);
    item.color = argb;
}

void Game::toggle_save_bar_pin() {
    save_bar_pinned_ = !save_bar_pinned_;
    if (engine_.is_open() && profile().generation == Generation::Aozora) {
        settings_.options[0x1083c] = save_bar_pinned_ ? 1 : 0; // Aozora 0x426b50: DAT_00a8683c
        save_settings();
    }
}

void Game::hide_help() {
    help_text_.clear();
    for (auto& hc : help_chips_)
        if (!hc.closing) hc.closing = true, hc.c = 21, hc.step = 6;
}

void Game::show_help(const std::string& text, double x, double y, bool anchored) {
    if (text.empty() || text == "0" || settings_.option(Settings::HelpRow) != 0) {
        hide_help();
        return;
    }
    if (engine_.is_open() && profile().generation == Generation::Aozora) {
        // Aozora CHelpChip (0x40ff30): font group 9 (14x17), w = bytes*7 + 16, h = 25, clamped to [8, W-8] x [8, H-8].
        int bytes = 0;
        for (char32_t ch : utf8_to_utf32(text)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
        int gw = layout().aozora_size_groups[9][0] > 0 ? layout().aozora_size_groups[9][0] : 14;
        int gh = layout().aozora_size_groups[9][1] > 0 ? layout().aozora_size_groups[9][1] : 17;
        double w = (gw * bytes) / 2.0 + 16.0;
        double h = gh + 8.0;
        double x0 = std::clamp(anchored ? (x - w * 0.5) : (x - 35.0), 8.0, ScreenWidth - 8.0 - w);
        double y0 = anchored ? std::clamp(y - h * 0.5, 8.0, ScreenHeight - 8.0 - h)
                             : std::clamp(y + 24.0 + h > ScreenHeight - 8.0 ? y - h - 6.0 : y + 24.0, 8.0, ScreenHeight - 8.0 - h);
        // Keep the existing active chip alive when the tooltip text has not changed.
        for (auto& hc : help_chips_) {
            if (!hc.closing && hc.text == text) {
                if (anchored) hc.x0 = x0, hc.y0 = y0;
                return;
            }
        }
        for (auto& hc : help_chips_)
            if (!hc.closing) hc.closing = true, hc.c = 21, hc.step = 6;
        HelpChipView v;
        v.text = text, v.x0 = x0, v.y0 = y0, v.w = w, v.h = h;
        help_chips_.push_back(std::move(v));
        help_text_ = text;
        help_x_ = x;
        help_y_ = y;
        return;
    }
    help_text_ = text;
    help_x_ = x;
    help_y_ = y;
}

void Game::step_help_chips() {
    for (auto& hc : help_chips_) {
        if (hc.step > 0) hc.c += hc.closing ? -hc.step-- : hc.step--;
    }
    help_chips_.erase(std::remove_if(help_chips_.begin(), help_chips_.end(),
                                     [](const HelpChipView& hc) { return hc.closing && hc.step <= 0; }),
                      help_chips_.end());
}

void Game::status(const std::string& text) {
    status_text_ = text;
    status_until_ = now_ + 3000;
}

void Game::info(const std::string& text, bool sticky, bool warn) {
    int64_t frame = now_ * 60 / 1000;
    for (auto& i : infos_)
        if (i.closing < 0) i.closing = frame; // the old one closes (vt+8)
    if (text.empty() || settings_.option(80) != 0) return;
    infos_.push_back({text, ui_colour(profile(), warn ? 18 : sticky ? 17 : 16), sticky, frame, -1});
}

// CInfoMessage (0x45e7c0 / 0x45e890): its box is column 464 × the text's cp932 bytes / 2 + 12 wide
// and column 465 + 8 high at the screen's bottom left; it opens over a mode-2 counter of n = max(1,
// (32 - [0x632ac8]) × 8 / 16) frames (n, n - 1, … to n (n + 1) / 2), the box growing from its middle
// line and 32 px in from each side; it stays 0x80 frames (a sticky one restarts that) and closes
// the same way. The box is interface colour 19 at alpha 0x80 with its outline at 0x100 (device
// methods +0x7c / +0x84); the text (type 0x40) at (6, 600 - h + 4).
void Game::draw_info(DrawList& list) {
    const GameProfile& p = profile();
    bool ao = p.generation == Generation::Aozora;
    int64_t frame = now_ * 60 / 1000;
    // Aozora CInfoMessage (0x410190 / 0x4103d0): fixed 6-frame decelerating counter (total = 21), h = 28, text y = 576.
    const int n = ao ? 6 : menu_frames(8, 16), total = n * (n + 1) / 2;
    auto counter = [&](int64_t k) {
        int t = 0;
        for (int i = 0; i < k && i < n; ++i) t += n - i;
        return static_cast<double>(std::min(t, total)) / total;
    };
    int ao_deco = settings_.option(144) > 0 ? 1 : settings_.option(147) > 0 ? 0 : 2;
    for (auto it = infos_.begin(); it != infos_.end();) {
        Info& in = *it;
        if (in.closing < 0 && !in.sticky && frame - in.start >= n + 0x80) in.closing = frame;
        double f = in.closing >= 0 ? 1 - counter(frame - in.closing) : counter(frame - in.start);
        // The info line's CString (type 0x40, window-type entry 6) has its own 6-frame fade in and
        // out (CInfoMessage::close 0x45eaa0 calls CString::close 0x469b40).
        double tf = std::clamp(static_cast<double>(frame - in.start) / 6.0, 0.0, 1.0);
        if (in.closing >= 0) tf = std::min(tf, std::clamp((6.0 - static_cast<double>(frame - in.closing)) / 6.0, 0.0, 1.0));
        if (in.closing >= 0 && frame - in.closing >= std::max(n, 6)) {
            it = infos_.erase(it);
            continue;
        }
        int bytes = 0;
        for (char32_t ch : utf8_to_utf32(in.text)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
        double cw = ao ? 14.0 : p.number(464, 14), ch = ao ? 21.0 : p.number(465, 21);
        double w = cw * bytes / 2 + 12, h = ao ? 28.0 : (ch + 8);
        if (f > 0) {
            double x0 = 32 * f - 32, x1 = w + 32 - 32 * f;
            double y0 = ScreenHeight - h / 2 - h / 2 * f, y1 = ScreenHeight - h / 2 + h / 2 * f;
            uint32_t box = ui_colour(p, 19);
            fill(list, x0, y0, x1 - x0, y1 - y0, static_cast<uint32_t>(0x80 * f) << 24 | box);
            uint32_t edge = static_cast<uint32_t>(std::min(255.0, 256 * f)) << 24 | box;
            fill(list, x0, y0, x1 - x0, 1, edge);
            fill(list, x0, y1 - 1, x1 - x0, 1, edge);
            fill(list, x0, y0, 1, y1 - y0, edge);
            fill(list, x1 - 1, y0, 1, y1 - y0, edge);
            if (f >= 1 && in.closing < 0) {
                // 0x45ea26 / Aozora 0x4101f0: while shown, white is added over the box (blit 0x100) at
                // c < 32 ? 2c : 2 (64 - c), c starting at 0 when opening finishes (frame - in.start - n).
                int c = static_cast<int>(std::max<int64_t>(0, frame - in.start - (ao ? n : 0)) & 63);
                int v = c < 32 ? 2 * c : 2 * (64 - c);
                fill(list, x0, y0, x1 - x0, y1 - y0, static_cast<uint32_t>(std::min(255, v)) << 24 | 0xFFFFFFu);
                list.items.back().aux = 0x100;
            }
        }
        if (tf > 0) {
            TextStyle s;
            s.font_size = ch;
            s.char_width = cw;
            s.max_row_width = ScreenWidth;
            s.outline = 0;
            s.gradient = false;
            s.aozora_shadow = ao;
            s.parfait_deco = ao_deco;
            s.top = s.bottom = 0xFF000000u | in.colour;
            double ty = ao ? 576.0 : (ScreenHeight - h + 4);
            draw_text(list, in.text, s, 6, ty + GlyphTop, tf);
        }
        ++it;
    }
}

std::string Game::thumbnail_path(int slot) const {
    char name[32];
    if (slot == 0) snprintf(name, sizeof(name), "quick.png");
    else snprintf(name, sizeof(name), "save%02d.png", slot);
    std::string dir = engine_.save_dir();
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\') dir += '/';
    return dir + name;
}

// --- Driving the VM ---

// The player is in the story and the scripts allow the menus, bars and shortcut keys (0x013/0x014).
bool Game::in_story() const {
    return waiting_ && (*waiting_ == WaitKind::Click || *waiting_ == WaitKind::Choice || *waiting_ == WaitKind::Time) &&
           const_cast<Engine&>(engine_).scene().menus_enabled;
}

bool Game::can_save() const {
    if (engine_.is_open() && profile().generation != Generation::Majikoi && playing_extra_)
        return false; // Aozora 0x4130f0:2035 / Parfait 0x4143c0:2743: Save/Load blocked in Replay/Event Mode
    return engine_.is_open() && waiting_ &&
           (*waiting_ == WaitKind::Click || *waiting_ == WaitKind::Choice ||
            (*waiting_ == WaitKind::SystemMenu && engine_.scene().in_select_map)) &&
           !const_cast<Engine&>(engine_).vm().is_ended();
}

void Game::start_script(const std::string& file, int function) {
    if (movie_ || movie_loading_.valid()) { // a movie playing or opening is dropped
        end_movie_quietly_ = true;
        if (movie_loading_.valid()) movie_loading_.wait(), movie_loading_ = {};
        if (movie_) end_movie();
    }
    choice_points_.clear();
    window_hidden_ = false;
    system_bar_ = false;
    timer_at_ = -1;
    waiting_.reset();
    if (!engine_.start(file, function)) {
        status("Cannot start " + file + " #" + std::to_string(function));
        return;
    }
    status(file + " #" + std::to_string(function));
    continue_vm();
}

void Game::return_to_title() {
    // Tear down any open overlay screen, bars, backlog and scene state before starting the title
    // script (Aozora 0x4117e5 / 0x411867: close Config/Save/SystemBar, CMain_00418350/00419fe0/004227c0).
    screen_.reset();
    closing_screens_.clear();
    confirm_.reset();
    hide_help();
    backlog_open_ = false;
    backlog_shown_ = false;
    backlog_.clear();
    backlog_bar_.reset();
    backdrop_ = 0;
    system_bar_ = false;
    control_bar_ = false;
    system_slide_ = control_slide_ = mode_slide_ = save_bar_slide_ = 0;
    window_hidden_ = false;
    typing_ = false;
    typed_serial_ = -1;
    playing_extra_ = false;
    choice_points_.clear();
    choices_.clear();
    closing_choices_.clear();
    hovered_button_ = -1;
    stand_views_.clear();
    layer_views_.clear();
    dying_layers_.clear();
    dying_stands_.clear();
    ghosts_.clear();
    trail_frame_.clear();
    transition_.reset();
    exe_shake_ = ExeShake{};
    ao_shake_ = AozoraShake{};
    bgm_toast_.reset();
    infos_.clear();
    auto_ = skip_ = false;
    audio_.stop_all();
    engine_.reset_audio();
    if (profile().generation == Generation::Parfait) {
        open_parfait_title(true);
        return;
    }
    if (profile().generation == Generation::Aozora) {
        // System.dat +0x428 / +0x4a8 (Aozora.exe 0x411867: CMain_0041ff50(&DAT_00a86fa8, DAT_00a87028)).
        const std::string& script = profile().title_script.empty() ? std::string("System.bin") : profile().title_script;
        start_script(script, profile().title_function);
        return;
    }
    start_script("System.bin", 30); // Majikoi resets the play-through and shows the title menu
}

void Game::open_sub_screen(int menu_id, std::function<void()> on_done) {
    switch (static_cast<uint32_t>(menu_id)) {
    case builtin::OpenLoadMenu:
        screen_ = make_save_screen(*this, false);
        if (screen_) screen_->on_close = std::move(on_done);
        break;
    case builtin::OpenConfig:
        screen_ = make_config_screen(*this);
        if (screen_) screen_->on_close = std::move(on_done);
        break;
    case builtin::OpenCgMode:
    case builtin::OpenMusicMode:
    case builtin::OpenReplayMode:
    case builtin::OpenEventMode: {
        int mode = static_cast<int>(static_cast<uint32_t>(menu_id) - builtin::OpenCgMode);
        int allowed = 0xf;
        screen_ = make_extras_screen(*this, mode, allowed, [this](int m, int entry) { extra_pick_ = {m, entry}; });
        screen_->on_close = [this, done = std::move(on_done)] {
            if (extra_pick_.first >= 0) {
                auto [m, entry] = extra_pick_;
                extra_pick_ = {-1, -1};
                start_extra(m, entry);
            } else if (done) {
                done();
            }
        };
        break;
    }
    default:
        if (on_done) on_done();
        break;
    }
}

void Game::continue_vm(std::optional<int> result) {
    timer_at_ = -1;
    if (result) engine_.resume(*result);
    else engine_.resume();
    waiting_.reset();

    engine_.vm().replay = playing_extra_ && (profile().generation != Generation::Aozora || extra_mode_ == 2);
    engine_.vm().event_mode = playing_extra_ && extra_mode_ == 3;
    engine_.vm().screen_effect_speed = settings_.effect_speed(Settings::ScreenEffectRow);
    engine_.vm().stand_effect_speed = settings_.effect_speed(Settings::StandEffectRow);
    engine_.vm().window_effect_speed = settings_.effect_speed(Settings::WindowEffectRow);
    VmWait wait = engine_.run();
    SceneState& scene = engine_.scene();
    if (wait.kind == WaitKind::Click && skip_ && !settings_.skip_unread() && !skip_all_ && !scene.message_was_read)
        skip_ = false; // skipping stops at text not read before
    if (click_fast_ && (wait.kind != WaitKind::Click || !scene.message_was_read))
        click_fast_ = false;
    if (profile().generation == Generation::Aozora && wait.kind == WaitKind::Choice) {
        // Aozora 0x410f90:700: reaching a Choice exits Skip Mode.
        skip_ = false;
        skip_all_ = false;
    }

    // An event played from an extras list is over once it hands control back to the system
    // scripts: Aozora (0x40d682) returns to ExtraMode at the same mode; Majikoi/Parfait return to title.
    std::string file = engine_.vm().program() ? engine_.vm().program()->name : "";
    std::string lower = file;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (playing_extra_ && (wait.kind == WaitKind::Ended || lower == "system.bin" || lower == "charselect.bin")) {
        int prev_mode = extra_mode_;
        playing_extra_ = false;
        extra_mode_ = 0;
        if (profile().generation == Generation::Aozora && (prev_mode == 2 || prev_mode == 3)) {
            screen_ = make_extras_screen(*this, prev_mode, 0xf, [this](int m, int entry) { extra_pick_ = {m, entry}; });
            if (screen_) {
                screen_->on_close = [this] {
                    if (extra_pick_.first >= 0) {
                        auto [m, entry] = extra_pick_;
                        extra_pick_ = {-1, -1};
                        start_extra(m, entry);
                    } else {
                        return_to_title();
                    }
                };
            }
            return;
        }
        return_to_title();
        return;
    }

    present();
    if (engine_.scene().autosave) {
        engine_.scene().autosave = false;
        autosave();
    }
    waiting_ = wait.kind;
    wait_skip_mode_ = wait.skip_mode;
    switch (wait.kind) {
    case WaitKind::Time:
        if (wait.ms <= 0) {
            // Aozora Wait(0, mode) (0x41b1d0 / 0x41ffb0): waits for click / auto (mode 0) or skip (mode != 2).
            if (fast() && wait.skip_mode != 2) schedule(1);
            else if (auto_ && wait.skip_mode == 0) schedule(auto_wait_ms());
            else timer_at_ = -1;
        } else {
            schedule((fast() && wait.skip_mode != 2) ? 1 : wait.ms);
        }
        break;
    case WaitKind::BgmPos:
        bgm_wait_target_ = wait.ms;
        if (profile().generation == Generation::Parfait) pf_bgm_anchor_ms_ = std::max(0, wait.ms); // CMain+0x48
        if (fast() || !audio_.is_playing("bgm") || (bgm_wait_target_ > 0 && audio_.position_ms("bgm") >= bgm_wait_target_))
            schedule(1);
        else
            timer_at_ = -1;
        break;
    case WaitKind::Click:
        if (!typing_) on_typing_done();
        break;
    case WaitKind::Choice: {
        Json point = engine_.capture(true);
        if (!point.is_null()) {
            choice_points_.push_back(point);
            if (choice_points_.size() > 50) choice_points_.erase(choice_points_.begin());
        }
        show_choices();
        if (wait.ms > 0) schedule(wait.ms); // RunChoice with a time: -2 when it runs out
        break;
    }
    case WaitKind::Button:
        hovered_button_ = -1;
        break;
    case WaitKind::SystemMenu:
        open_system_menu(wait.ms);
        break;
    case WaitKind::Movie:
        start_movie(scene.movie_file, scene.movie_volume);
        break;
    case WaitKind::Ended:
        engine_.save_global();
        status("End of script");
        break;
    }
}

// Aozora Next-Choice Jump (CMain_0041ae10 / 0x410f90:833): silently fast-forward the VM until a
// Choice (-1), an unread line (-2), or builtin 0x022 stop_next_choice (-3).
void Game::run_next_choice_jump() {
    if (!engine_.is_open()) return;
    skip_ = false;
    skip_all_ = false;
    auto_ = false;
    click_fast_ = false;
    timer_at_ = -1;
    audio_.stop("voice", 0);
    audio_.stop("sysvoice", 0);
    std::vector<AudioRequest> bgm_ops;
    VmWait wait{WaitKind::Ended, 0};
    int reason = -3;
    for (int iter = 0; iter < 50000; ++iter) {
        engine_.scene().stop_next_choice = false;
        engine_.resume();
        engine_.vm().replay = playing_extra_ && (profile().generation != Generation::Aozora || extra_mode_ == 2);
        engine_.vm().event_mode = playing_extra_ && extra_mode_ == 3;
        engine_.vm().screen_effect_speed = 32;
        engine_.vm().stand_effect_speed = 32;
        engine_.vm().window_effect_speed = 32;
        wait = engine_.run();
        SceneState& sc = engine_.scene();
        // Keep only BGM transitions; discard intermediate voice/SE/sysvoice during silent jump.
        for (const auto& cmd : sc.pending_audio) {
            if (cmd.kind == AudioKind::Bgm || cmd.kind == AudioKind::Bgm2 || cmd.kind == AudioKind::BgmVolume ||
                cmd.kind == AudioKind::Bgm2Volume || cmd.kind == AudioKind::BgmPause || cmd.kind == AudioKind::BgmResume)
                bgm_ops.push_back(cmd);
        }
        sc.pending_audio.clear();
        sc.autosave = false;
        if (sc.stop_next_choice) {
            sc.stop_next_choice = false;
            reason = -3;
            break;
        }
        if (wait.kind == WaitKind::Choice) {
            reason = -1;
            break;
        }
        if (wait.kind == WaitKind::Click && !sc.message_was_read) {
            reason = -2;
            break;
        }
        if (wait.kind == WaitKind::Button || wait.kind == WaitKind::SystemMenu || wait.kind == WaitKind::Ended) {
            reason = -3;
            break;
        }
    }
    engine_.scene().pending_audio = std::move(bgm_ops);
    // Present the final state instantaneously (snap transitions/fades).
    bool saved_skip = skip_;
    skip_ = true;
    present();
    skip_ = saved_skip;
    waiting_ = wait.kind;
    wait_skip_mode_ = wait.skip_mode;
    if (wait.kind == WaitKind::Choice) {
        Json point = engine_.capture(true);
        if (!point.is_null()) {
            choice_points_.push_back(point);
            if (choice_points_.size() > 50) choice_points_.erase(choice_points_.begin());
        }
        show_choices();
        if (wait.ms > 0) schedule(wait.ms);
    } else if (wait.kind == WaitKind::Click) {
        if (!typing_) on_typing_done();
    } else if (wait.kind == WaitKind::SystemMenu) {
        open_system_menu(wait.ms);
    } else if (wait.kind == WaitKind::Ended) {
        engine_.save_global();
        status("End of script");
    }
    if (reason == -1) info("次の選択肢まで進みました");
    else if (reason == -2) info("未読文で停止しました");
    else info("強制的に停止しました");
}

void Game::play_bgm_row(int row) {
    engine_.play_bgm(row);
    const Json audio = engine_.process_audio(false, audio_.is_playing("bgm"));
    for (const auto& c : audio.items()) request(c);
}

void Game::stop_bgm(int fade_ms) {
    Json stop = Json::object();
    stop["Op"] = "stop";
    stop["Channel"] = "bgm";
    stop["FadeMs"] = fade_ms;
    request(stop);
}

// A 回想 / event picked in the extras (0x43d305): ReplayMode.bin (System.dat 71) or EventMode.bin
// (72) runs the function ReplayMode.dat / EventMode.dat gives for the entry.
// Parfait & Aozora ReplayMode: each row i IS scene i (its visuals list), running Replay.bin / ReplayMode.bin fn i.
void Game::start_extra(int mode, int entry) {
    const GameProfile& p = engine_.profile();
    auto table = engine_.int_table(mode == 2 ? "ReplayMode.dat" : "EventMode.dat");
    if (entry < 0 || entry >= static_cast<int>(table.size()) || table[entry].empty()) {
        continue_vm();
        return;
    }
    playing_extra_ = true;
    extra_mode_ = mode;
    last_extra_entry_ = entry;
    if (mode == 2 && p.generation != Generation::Majikoi) {
        start_script(p.generation == Generation::Parfait ? "Replay.bin" : "ReplayMode.bin", entry);
        return;
    }
    start_script(p.text(mode == 2 ? 71 : 72, mode == 2 ? "ReplayMode.bin" : "EventMode.bin"), table[entry][0]);
}

void Game::open_system_menu(int id) {
    auto resume = [this] { continue_vm(); };
    switch (static_cast<uint32_t>(id)) {
    case builtin::ParfaitTitle:
        open_parfait_title(true);
        return;
    case builtin::ParfaitSelectMap: {
        auto choices = engine_.scene().choices;
        bool is_map = engine_.scene().menu_arg != 0;
        engine_.scene().choices.clear();
        screen_ = make_parfait_select_map_screen(*this, choices, is_map, [this](int val) { continue_vm(val); });
        return;
    }
    case builtin::ParfaitDayEffect:
        screen_ = make_parfait_day_effect_screen(*this);
        if (screen_) screen_->on_close = resume;
        return;
    case builtin::OpenSaveMenu:
        if (profile().generation == Generation::Aozora) play_system_voice(7); // Aozora.exe 0x41aeb5
        screen_ = make_save_screen(*this, true);
        break;
    case builtin::OpenLoadMenu:
        if (profile().generation == Generation::Aozora) play_system_voice(8);      // Aozora.exe 0x41aee5
        else if (profile().generation == Generation::Parfait) play_system_voice(8); // Parfait.exe 0x42886a
        screen_ = make_save_screen(*this, false);
        break;
    case builtin::OpenConfig:
        if (profile().generation == Generation::Aozora) play_system_voice(11);       // Aozora.exe 0x41af15
        else if (profile().generation == Generation::Parfait) play_system_voice(10); // Parfait.exe 0x428900
        screen_ = make_config_screen(*this);
        break;
    case builtin::OpenCgMode:
    case builtin::OpenMusicMode:
    case builtin::OpenReplayMode:
    case builtin::OpenEventMode: {
        if (profile().generation == Generation::Aozora && id == builtin::OpenEventMode && engine_.scene().menu_arg >= 0) {
            // Aozora 0x004 -> CMain_0041af40 -> CEventChart (0x40b750): in-game EventSheet01/02.png chart.
            play_system_voice(9);
            screen_ = make_aozora_event_chart_screen(*this, engine_.scene().menu_arg);
            screen_->on_close = [this] { continue_vm(); };
            return;
        }
        int mode = static_cast<int>(static_cast<uint32_t>(id) - builtin::OpenCgMode);
        // 回想 / event: the next entry of the play list runs at once (0x44f0e3 → 0x48e980).
        if (mode >= 2) {
            int next = extras_next_listed(mode);
            if (next >= 0) {
                start_extra(mode, next);
                return;
            }
        }
        int allowed = engine_.scene().menu_arg & 0xf;
        screen_ = make_extras_screen(*this, mode, allowed, [this](int m, int entry) { extra_pick_ = {m, entry}; });
        screen_->on_close = [this, resume] {
            if (extra_pick_.first >= 0) {
                auto [m, entry] = extra_pick_;
                extra_pick_ = {-1, -1};
                start_extra(m, entry);
            } else {
                resume();
            }
        };
        return;
    }
    case builtin::Quit: {
        begin_exit();
        return;
    }
    default:
        resume();
        return;
    }
    if (screen_) screen_->on_close = resume;
}

void Game::close_screen() {
    auto screen = std::move(screen_);
    hide_help();
    if (!screen) return;
    auto on_close = std::move(screen->on_close);
    screen->begin_close();
    if (!screen->closed()) closing_screens_.push_back(std::move(screen));
    if (on_close) on_close();
}

void GameScreen::close() { game_.close_screen(); }

// After the VM stops: update the views from the scene, start transitions and typing.
void Game::present() {
    const Json audio = engine_.process_audio(fast(), audio_.is_playing("bgm"));
    for (const auto& c : audio.items()) {
        if (c["Op"].as_string() == "play" && c["Channel"].as_string() == "bgm" && !c["BgmRow"].is_null())
            show_bgm_toast(engine_.bgm_title(c["BgmRow"].as_int(-1)));
        request(c);
    }
    SceneState& scene = engine_.scene();

    // A transition draws pictures of the screen taken when it starts (exe: texture +0x3c, and +0x100
    // for CCrossFade): the screen before the script's changes ("old", taken now) and after them
    // ("new", taken once the views below are updated).
    std::optional<TransitionStart> starting;
    Picture before;
    if (scene.transition_ms > 0) {
        // Already scaled by 画面の演出速度 in the VM (ScriptVm::screen_ms).
        TransitionStart s;
        s.ms = fast() ? 1 : std::max(1, scene.transition_ms);
        s.rule = scene.transition_rule;
        s.kind = scene.transition_kind;
        s.mode = scene.transition_mode;
        s.dir = scene.transition_dir;
        s.arg2 = scene.transition_arg2;
        s.zoom_x = scene.transition_zoom_x;
        s.zoom_y = scene.transition_zoom_y;
        s.cx = scene.transition_cx;
        s.cy = scene.transition_cy;
        s.zoom2_x = scene.transition_zoom2_x, s.zoom2_y = scene.transition_zoom2_y;
        s.cx2 = scene.transition_cx2, s.cy2 = scene.transition_cy2;
        s.angle = scene.transition_angle;
        s.angle2 = scene.transition_angle2;
        scene.transition_angle = scene.transition_angle2 = 0;
        scene.transition_zoom2_x = scene.transition_zoom2_y = 256;
        s.easing = scene.transition_easing;
        s.closes = scene.transition_closes;
        starting = s;
        transition_.reset();
        before = take_picture();
        scene.transition_ms = 0;
        scene.transition_rule = 0;
        scene.transition_kind = scene.transition_mode = scene.transition_dir = scene.transition_arg2 = 0;
        scene.transition_easing = 0;
        scene.transition_closes = false;
    }

    background_ = engine_.background(scene.background_row, scene.background_effect);
    // 0x475c50 (a 0x064 / 0x065 / 0x130 / 0x13a / 0x13b without `queued`): before that action
    // starts, every queued action is applied at once at its end (its counters finished,
    // 0x41de40), in order.
    for (const auto& q : scene.queued_actions) {
        if (q.kind != QueuedSpriteAction::Kind::Clear) continue;
        auto& map = q.is_stand ? stand_views_ : layer_views_;
        if (auto it = map.find(q.target); it != map.end()) step_queue(it->second, true);
    }
    // 0x127 with time 0: the sprite is at its place + the new offset at once, before a 0x123 of the
    // same step glides it on (ACT_A_OP @4175: the robot dropped 600 below, then slid across unseen).
    for (const auto& [slot, ox, oy] : scene.stand_offset_snaps) {
        auto it = stand_views_.find(slot);
        if (it == stand_views_.end()) continue;
        LayerView& v = it->second;
        v.layer.x += ox - v.offset_x;
        v.layer.y += oy - v.offset_y;
        v.offset_x = ox, v.offset_y = oy;
        v.x.set(v.layer.x);
        v.y.set(v.layer.y);
    }
    scene.stand_offset_snaps.clear();
    // 0x123: the two slots' sprites change places (0x44e5d0), so they keep their looks and are not
    // faded in again; update_stands then puts each at its new place.
    for (const auto& [a, b] : scene.stand_swaps) {
        auto ia = stand_views_.find(a), ib = stand_views_.find(b);
        bool ha = ia != stand_views_.end(), hb = ib != stand_views_.end();
        LayerView va = ha ? ia->second : LayerView{}, vb = hb ? ib->second : LayerView{};
        if (ha) stand_views_.erase(a);
        if (hb) stand_views_.erase(b);
        if (ha) stand_views_[b] = va;
        if (hb) stand_views_[a] = vb;
    }
    scene.stand_swaps.clear();
    // The step's actions in script order. Those before a remove (0x04e / 0x126 with arg 1) run on
    // the sprite it parks; update_* then make the new views; the rest run after them.
    action_done_.assign(scene.queued_actions.size(), 0);
    run_sprite_actions(scene, true);
    update_stands(starting.has_value());
    update_images();
    run_sprite_actions(scene, false);
    scene.queued_actions.clear();
    drop_dead_layers();
    drop_left_stands();
    if (scene.background_row >= 0) scene.background_drawn = true; // CVisual has run (+0x660)

    if (scene.screen_shake && scene.screen_shake->aozora_model) {
        // 0x41dc70: while skipping a timed shake is not started, an endless one keeps its amplitude.
        const ScreenShake& sh = *scene.screen_shake;
        if (!fast() || sh.frames <= 0) ao_shake_ = AozoraShake{sh.amp, sh.frames, sh.frames, sh.flags};
        else ao_shake_ = AozoraShake{};
        scene.screen_shake.reset();
    }
    if (scene.screen_shake && scene.screen_shake->exe_model) {
        // 0x433810 starts nothing while fast-forwarding (0x57eedc).
        const ScreenShake& sh = *scene.screen_shake;
        if (!fast()) start_exe_shake(sh.flags, sh.frames, sh.amp, sh.period_frames);
        scene.screen_shake.reset();
    }
    if (scene.screen_shake) {
        if (!fast()) {
            shake_start_ = now_;
            shake_ms_ = scene.screen_shake->ms;
            shake_ax_ = scene.screen_shake->amp_x;
            shake_ay_ = scene.screen_shake->amp_y;
            shake_period_ = std::max(1, scene.screen_shake->period_ms);
            shake_flags_ = scene.screen_shake->flags;
        }
        scene.screen_shake.reset();
    }
    // Zoom, 3D turn and offset of the whole picture animate to the scene's values.
    auto follow = [&](Tween& t, double target, int ms) {
        if (t.to == target) return;
        if (fast() || ms <= 0) t.set(target);
        else t.go(target, now_, ms);
    };
    auto follow_eased = [&](Tween& t, double target, int ms, int easing) {
        if (t.to == target) return;
        if (fast() || ms <= 0) t.set(target);
        else t.go(target, now_, ms, easing);
    };
    const ScreenView& sv = scene.screen;
    follow_eased(view_.zoom_x, sv.zoom_x, sv.zoom_ms, sv.zoom_easing);
    follow_eased(view_.zoom_y, sv.zoom_y, sv.zoom_ms, sv.zoom_easing);
    follow_eased(view_.cx, sv.cx, sv.zoom_ms, sv.zoom_easing);
    follow_eased(view_.cy, sv.cy, sv.zoom_ms, sv.zoom_easing);
    follow(view_.yaw, sv.yaw, sv.turn_ms);
    follow(view_.pitch, sv.pitch, sv.turn_ms);
    follow_eased(view_.dx, sv.dx, sv.scroll_ms, sv.scroll_easing);
    follow_eased(view_.dy, sv.dy, sv.scroll_ms, sv.scroll_easing);
    follow(view_.bg_zoom_x, sv.bg_zoom_x, sv.bg_zoom_ms);
    follow(view_.bg_zoom_y, sv.bg_zoom_y, sv.bg_zoom_ms);
    view_.bg_cx = sv.bg_cx;
    view_.bg_cy = sv.bg_cy;
    if (sv.bg_cx == -999999 || sv.bg_cy == -999999) { // the sprite's width / 2, height / 2 (+0xb8 / +0xbc)
        int w = ScreenWidth, h = ScreenHeight;
        auto bg = engine_.background(engine_.scene().background_row, ImageEffect{});
        if (bg.image.valid()) engine_.size_of(bg.image, w, h);
        if (sv.bg_cx == -999999) view_.bg_cx = w / 2;
        if (sv.bg_cy == -999999) view_.bg_cy = h / 2;
    }
    if (view_.bg_blit != sv.bg_blit) { // 0x0b2 switches the sprite at full value (0x450588)
        view_.bg_blit = sv.bg_blit;
        view_.bg_value.set(1);
    }
    if (view_.bg_value.to != sv.bg_value) {
        if (fast() || sv.bg_value_ms <= 0) view_.bg_value.set(sv.bg_value);
        else view_.bg_value.go(sv.bg_value, now_, sv.bg_value_ms, sv.bg_value_easing);
    }
    follow_eased(view_.legacy_brightness, sv.legacy_brightness, sv.legacy_brightness_ms, sv.legacy_brightness_easing);
    follow_eased(view_.wave_amp, sv.wave_amp, sv.wave_ms, sv.wave_easing);
    if (profile().generation == Generation::Parfait) view_.wave_speed.set(sv.wave_speed);
    else follow_eased(view_.wave_speed, sv.wave_speed, sv.wave_ms, sv.wave_easing);
    view_.wave_freq = sv.wave_freq;
    follow_eased(view_.vwave_amp, sv.vwave_amp, sv.vwave_ms, sv.vwave_easing); // 0x0f8
    follow_eased(view_.vwave_speed, sv.vwave_speed, sv.vwave_ms, sv.vwave_easing);
    view_.vwave_freq = sv.vwave_freq;
    follow_eased(view_.blur_strength, sv.blur_strength * 256 / 100, sv.blur_ms, sv.blur_easing); // × 256 / 100 (0x444100)
    follow_eased(view_.blur_distance, sv.blur_distance, sv.blur_ms, sv.blur_easing);
    follow_eased(view_.blur_copies, sv.blur_copies, sv.blur_ms, sv.blur_easing);
    view_.blur_pattern = sv.blur_pattern;
    follow_eased(view_.trail_alpha, sv.trail_alpha, sv.trail_ms, sv.trail_easing);
    follow_eased(view_.trail_zoom, sv.trail_zoom, sv.trail_ms, sv.trail_easing);
    follow_eased(view_.trail_speed, sv.trail_speed, sv.trail_ms, sv.trail_easing);
    view_.trail_angle = sv.trail_angle;
    if (view_.white.to != sv.white) {
        if (fast() || sv.white_ms <= 0) view_.white.set(sv.white);
        else view_.white.go(sv.white, now_, sv.white_ms, sv.white_easing);
    }
    follow_eased(view_.darken, sv.darken, sv.darken_ms, sv.darken_easing);
    follow_eased(view_.mul_r, sv.mul_r, sv.mul_ms, sv.mul_easing);
    follow_eased(view_.mul_g, sv.mul_g, sv.mul_ms, sv.mul_easing);
    follow_eased(view_.mul_b, sv.mul_b, sv.mul_ms, sv.mul_easing);
    follow_eased(view_.add_r, sv.add_r, sv.add_ms, sv.add_easing);
    follow_eased(view_.add_g, sv.add_g, sv.add_ms, sv.add_easing);
    follow_eased(view_.add_b, sv.add_b, sv.add_ms, sv.add_easing);
    follow(view_.roll, sv.roll, sv.roll_ms);
    curtain_ = scene.screen_covered;
    curtain_color_ = scene.curtain_color;
    if (starting) begin_transition(*starting, std::move(before));
    if (scene.stop_auto) { auto_ = false; scene.stop_auto = false; }   // 0x023
    if (scene.stop_skip) { skip_ = false; scene.stop_skip = false; }   // 0x025
    update_cursor();

    if (!scene.message.voice.empty()) {
        last_voice_ = scene.message.voice;
        last_voice_volume_ = scene.message.voice_volume;
    } else if (profile().generation != Generation::Majikoi && scene.message_serial != typed_serial_) {
        last_voice_.clear(); // Parfait 0x427080 & Aozora 0x42fe60: voice replay only replays current line's voice
        last_voice_volume_ = 100;
    }
    if (scene.message_serial != typed_serial_) start_typing();
    if (waiting_ != WaitKind::Click) set_click_wait(false);
    choices_.clear();
}

// Stand sprites keep a view per slot so offsets (0x127) can animate; a changed sprite crossfades
// with a ghost of the old one, and a removed one fades out.
void Game::update_stands(bool instant) {
    SceneState& scene = engine_.scene();
    std::map<int, ImageLayer> stands;
    for (auto& [slot, layer] : engine_.stands()) stands[slot] = layer;
    // When a screen transition is capturing the new scene (instant), snap stands with no fading
    // ghosts so old stands never linger into the new scene (matching Aozora 0x41fa30 / 0x41e1c0).
    if (instant) ghosts_.clear();
    // The times come scaled by 立ちキャラの演出速度 from the VM (ScriptVm::stand_ms).
    int hide_ms = (fast() || instant) ? 0 : scene.stand_hide_ms;
    scene.stand_hide_ms = 0;

    for (auto it = stand_views_.begin(); it != stand_views_.end();) {
        if (stands.count(it->first)) { ++it; continue; }
        if (hide_ms > 0) {
            Ghost g{it->second.layer, it->second.x.at(now_), it->second.y.at(now_), it->second.angle.at(now_), {}};
            g.z = stand_z(it->first, it->second.layer.depth, it->second.layer.spawn_order);
            g.opacity.set(it->second.opacity.at(now_));
            g.opacity.go(0, now_, hide_ms);
            // 0x4220b0: マジこい！'s slide-out goes from where the sprite is to its place moved by
            // the entry table (1 / 2 x ∓ W/16, 3 / 4 y ∓ H/4, 5-8 x ∓ W/8 and y ∓ H/4),
            // decelerating (0x20000), over the fade.
            auto sl = scene.stand_hide_slides.find(it->first);
            if (sl == scene.stand_hide_slides.end()) sl = scene.stand_hide_slides.find(-1);
            if (sl != scene.stand_hide_slides.end()) {
                int m = sl->second;
                g.slide_x.set(0);
                g.slide_y.set(0);
                if (profile().generation == Generation::Aozora) {
                    // Aozora.exe CStand_0042e500 (0x42e500): slide 1 = -50 x, 2 = +50 x, 3 = +200 y, decelerating.
                    double dx = (m == 1 ? -50.0 : m == 2 ? 50.0 : 0.0);
                    double dy = (m == 3 ? 200.0 : 0.0);
                    if (dx != 0) g.slide_x.go(dx, now_, hide_ms, 2);
                    if (dy != 0) g.slide_y.go(dy, now_, hide_ms, 2);
                } else {
                    static const int dx16[9] = {0, -1, 1, 0, 0, -2, 2, -2, 2};
                    static const int dy4[9] = {0, 0, 0, -1, 1, -1, -1, 1, 1};
                    if (m >= 1 && m <= 8) {
                        g.slide_x.go(it->second.x.to + dx16[m] * (ScreenWidth / 16) - g.x, now_, hide_ms, 2);
                        g.slide_y.go(it->second.y.to + dy4[m] * (ScreenHeight / 4) - g.y, now_, hide_ms, 2);
                    }
                }
            }
            ghosts_.push_back(g);
        }
        it = stand_views_.erase(it);
    }
    scene.stand_hide_slides.clear();

    for (auto& [slot, layer] : stands) {
        int fade = (fast() || instant) ? 0 : layer.fade_ms;
        bool created = !stand_views_.count(slot);
        LayerView& view = stand_views_[slot];
        if (created) {
            view.layer = layer;
            view.opacity.set(fade > 0 ? 0 : layer.opacity);
            view.x.set(layer.x);
            view.y.set(layer.y);
            view.angle.set(0);
        }
        const ImageLayer old = view.layer;
        bool changed = !created && (old.file != layer.file || old.frame != layer.frame ||
                                    old.patch_file != layer.patch_file || !(old.effect == layer.effect));
        if (changed && fade > 0) {
            // Crossfade: the old sprite fades out on top of the new one.
            Ghost g{old, view.x.at(now_), view.y.at(now_), view.angle.at(now_), {}};
            g.z = stand_z(slot, old.depth, old.spawn_order);
            g.opacity.set(view.opacity.at(now_));
            g.opacity.go(0, now_, fade);
            ghosts_.push_back(g);
        }
        if (created && fade > 0) {
            view.opacity.go(layer.opacity, now_, fade);
        } else if (!created && view.opacity.to != layer.opacity) {
            // 0x13a fades a stand that is already shown
            auto st = scene.stands.find(slot);
            int alpha_ms = st == scene.stands.end() || fast() ? 0 : st->second.alpha_ms;
            if (alpha_ms > 0 && !changed) view.opacity.go(layer.opacity, now_, alpha_ms, st->second.alpha_easing);
            else view.opacity.set(layer.opacity);
        }

        bool moved = old.x != layer.x || old.y != layer.y;
        auto off = scene.stand_offsets.find(slot);
        view.offset_x = off != scene.stand_offsets.end() ? off->second.x : 0;
        view.offset_y = off != scene.stand_offsets.end() ? off->second.y : 0;
        // A queued 0x127 move is left to the stand's queue (Game::step_queue).
        if (!created && off != scene.stand_offsets.end() && off->second.queued) moved = false;
        int ms = fast() || created || !moved ? 0 : layer.move_ms;
        // Made by 0x120 / 0x121 in another slot this step and moved here by 0x123 (walk-ins from
        // the off-screen slots): the sprite starts at that slot's place, moved by the entry slide,
        // and the 0x123 glide (0x422310, decelerating) takes over at once.
        auto stit = scene.stands.find(slot);
        int spawn = stit != scene.stands.end() ? stit->second.spawn_slot : -1;
        int px0 = 0, py0 = 0, px1 = 0, py1 = 0;
        bool walked = created && spawn >= 0 && spawn != slot && !fast() && !instant &&
                      engine_.stand_place(spawn, px0, py0) && engine_.stand_place(slot, px1, py1);
        if (walked) {
            double sx = layer.x + (px0 - px1);
            double sy = layer.y + (py0 - py1);
            if (profile().generation == Generation::Majikoi) {
                static const int dx16[9] = {0, -1, 1, 0, 0, -2, 2, -2, 2};
                static const int dy4[9] = {0, 0, 0, -1, 1, -1, -1, 1, 1};
                int m = stit->second.slide_mode >= 1 && stit->second.slide_mode <= 8 ? stit->second.slide_mode : 0;
                sx += dx16[m] * (ScreenWidth / 16);
                sy += dy4[m] * (ScreenHeight / 4);
            }
            view.x.set(sx);
            view.y.set(sy);
            if (layer.move_ms > 0) {
                view.x.go(layer.x, now_, layer.move_ms, 2);
                view.y.go(layer.y, now_, layer.move_ms, 2);
            } else {
                view.x.set(layer.x);
                view.y.set(layer.y);
            }
        } else if (ms > 0) {
            view.x.go(layer.x, now_, ms, layer.easing);
            view.y.go(layer.y, now_, ms, layer.easing);
        } else if (created && fade > 0) {
            auto st = scene.stands.find(slot);
            int slide = st == scene.stands.end() ? 0 : st->second.slide_mode;
            double sx = layer.x + (slide == 1 ? -50 : slide == 2 ? 50 : 0);
            double sy = layer.y + (slide == 3 ? 200 : 0);
            if (profile().generation == Generation::Majikoi) {
                // 0x4216a0: 1 / 2 x ∓ W/16, 3 / 4 y ∓ H/4, 5-8 x ∓ W/8 with y ∓ H/4 (5 left up,
                // 6 right up, 7 left down, 8 right down); then a glide to its place, decelerating
                // (0x20000), over the fade's frames (0x4218b7).
                const int W = ScreenWidth, H = ScreenHeight;
                static const int dx16[9] = {0, -1, 1, 0, 0, -2, 2, -2, 2}; // in W/16 steps
                static const int dy4[9] = {0, 0, 0, -1, 1, -1, -1, 1, 1};  // in H/4 steps
                int m = slide >= 1 && slide <= 8 ? slide : 0;
                sx = layer.x + dx16[m] * (W / 16);
                sy = layer.y + dy4[m] * (H / 4);
            }
            view.x.set(sx);
            view.y.set(sy);
            if (sx != layer.x) view.x.go(layer.x, now_, fade, 2);
            if (sy != layer.y) view.y.go(layer.y, now_, fade, 2);
        } else if (moved || created) {
            view.x.set(layer.x);
            view.y.set(layer.y);
        }
        view.layer = layer;
        follow_wave(view, layer.wave);
        if (auto st = scene.stands.find(slot); st != scene.stands.end() && st->second.after.serial != view.after.serial) {
            const Afterimage& a = st->second.after;
            view.after = a;
            int ms = fast() ? 0 : a.ms;
            for (auto [t, to] : {std::pair<Tween*, int>{&view.after_p, a.p}, {&view.after_q, a.q}, {&view.after_r, a.r}}) {
                double from = t->at(now_);
                t->set(from);
                if (ms > 0) t->go(to, now_, ms, a.easing);
                else t->set(to);
            }
            if (view.after_frame < 0) view.after_frame = now_ * 60 / 1000;
        }
        if (layer.pulse.serial != view.pulse_serial) { // 0x065 / 0x13b restarted
            view.pulse_serial = layer.pulse.serial;
            view.pulse_start = now_;
        }
    }

    for (const auto& [slot, rot] : scene.stand_rotations) {
        auto it = stand_views_.find(slot);
        if (it == stand_views_.end() || it->second.angle.to == rot.first) continue;
        if (fast() || rot.second <= 0) it->second.angle.set(rot.first);
        else it->second.angle.go(rot.first, now_, rot.second);
    }
    for (const auto& [slot, turn] : scene.stand_turns) {
        auto it = stand_views_.find(slot);
        if (it == stand_views_.end()) continue;
        LayerView& v = it->second;
        if (turn.swing) {
            if (v.swing && v.swing_serial == turn.serial) continue;
            // 0x130 starts at the phase whose angles are nearest the turn shown now (0x477a96).
            v.yaw_swing = Pulse{turn.yaw, turn.yaw_b, turn.ms, turn.serial};
            v.pitch_swing = Pulse{turn.pitch, turn.pitch_b, turn.ms, turn.serial};
            double yaw = v.yaw_at(now_), pitch = v.pitch_at(now_);
            int frames = std::max(1, (turn.ms * 60 + 500) / 1000);
            int best = 0;
            double best_diff = 1e18;
            for (int c = 0; c < frames; ++c) {
                int64_t t = static_cast<int64_t>(c) * 1000 / 60;
                double d = std::abs(v.yaw_swing.at(t) - yaw) + std::abs(v.pitch_swing.at(t) - pitch);
                if (d < best_diff) { best_diff = d; best = c; }
            }
            v.swing = true;
            v.swing_serial = turn.serial;
            v.swing_start = now_ - static_cast<int64_t>(best) * 1000 / 60;
            continue;
        }
        if (v.swing) { // a plain turn takes over from where the swing is
            double yaw = v.yaw_at(now_), pitch = v.pitch_at(now_);
            v.swing = false;
            v.yaw.set(yaw);
            v.pitch.set(pitch);
        }
        if (v.yaw.to == turn.yaw && v.pitch.to == turn.pitch) continue;
        int ms = fast() ? 0 : turn.ms;
        if (ms > 0) {
            v.yaw.go(turn.yaw, now_, ms);
            v.pitch.go(turn.pitch, now_, ms);
        } else {
            v.yaw.set(turn.yaw);
            v.pitch.set(turn.pitch);
        }
    }
    for (const auto& s : scene.stand_shakes) {
        auto it = stand_views_.find(s.slot);
        if (it == stand_views_.end()) continue;
        if (s.aozora_motion) {
            it->second.motion = fast() ? 0 : s.aozora_motion;
            it->second.motion_frame = 0;
            continue;
        }
        if (s.exe_model) { // not while fast-forwarding (0x57eedc)
            if (s.queued) queue_shake(it->second, s);
            else if (!fast()) start_sprite_shake(it->second.sshake, s.frames, s.flags, s.amp, s.period_frames);
            continue;
        }
        it->second.shake_start = fast() ? -1 : now_;
        it->second.shake_ms = s.ms;
        it->second.shake_ax = s.amp_x;
        it->second.shake_ay = s.amp_y;
        it->second.shake_period = std::max(1, s.period_ms);
    }
    scene.stand_shakes.clear();
    for (auto& [slot, st] : scene.stands) st.spawn_slot = -1; // the step is drawn
}

// Image / SPM layers keep a view per layer so fades, moves and zooms animate.
void Game::update_images() {
    SceneState& scene = engine_.scene();
    for (auto it = layer_views_.begin(); it != layer_views_.end();)
        it = scene.images.count(it->first) ? std::next(it) : layer_views_.erase(it);

    for (const auto& [id, layer] : scene.images) {
        // removed and shown again since the last frame: a new sprite
        if (auto it = layer_views_.find(id); it != layer_views_.end() && it->second.layer.sprite_serial != layer.sprite_serial)
            layer_views_.erase(it);
        bool created = !layer_views_.count(id);
        LayerView& view = layer_views_[id];
        int fade = fast() ? 0 : layer.fade_ms, move = fast() ? 0 : layer.move_ms;
        // A sprite 0x044 / 0x045 made starts where it was put, at 100 %, unturned (0x47f6a0 /
        // 0x47f760); a move, scale, rotation or turn from the same step then runs from there, as
        // in the exe (e.g. ACT_A_OP @3152: #BG001.bmp put at (-800, 0) and moved to (-800, -600)
        // over 400 units).
        bool from_show = created && layer.show_x != ImageLayer::kNoShow;
        if (created) {
            view.opacity.set(layer.fade_ms > 0 && !fast() ? 0 : layer.opacity);
            view.x.set(from_show ? layer.show_x : layer.x);
            view.y.set(from_show ? layer.show_y : layer.y);
            view.scale_x.set(from_show ? 1.0 : layer.scale_x);
            view.scale_y.set(from_show ? 1.0 : layer.scale_y);
            view.angle.set(from_show ? 0.0 : layer.angle);
        }
        // A property with an action on the queue or this step (run_sprite_actions) is left to it.
        auto queued = [&](QueuedSpriteAction::Kind k) {
            if (std::any_of(view.queue.begin(), view.queue.end(), [&](const QueuedSpriteAction& q) { return q.kind == k; }))
                return true;
            for (size_t j = 0; j < scene.queued_actions.size(); ++j) {
                const QueuedSpriteAction& q = scene.queued_actions[j];
                if (!q.is_stand && q.target == id && q.kind == k && !(j < action_done_.size() && action_done_[j])) return true;
            }
            return false;
        };
        // 0x084 (0x47b530): another animation restarts the timer only when its length differs.
        if (created || view.anim != layer.frame || view.layer.file != layer.file) {
            bool keep = false;
            if (!created && view.layer.file == layer.file && layer.is_spm())
                if (const SpmFile* spm = engine_.load_spm(layer.file)) {
                    int n = static_cast<int>(spm->animations.size());
                    keep = view.anim >= 0 && view.anim < n && layer.frame >= 0 && layer.frame < n &&
                           spm->animations[view.anim].total_frames() == spm->animations[layer.frame].total_frames();
                }
            if (!keep) view.anim_ticks = 0;
            view.anim = layer.frame;
        }
        if (!created && layer.rotate_serial != view.layer.rotate_serial) view.angle.set(layer.rotate_from); // 0x057
        if (view.angle.to != layer.angle && !queued(QueuedSpriteAction::Kind::Rotate)) {
            if (!fast() && layer.rotate_ms > 0) view.angle.go(layer.angle, now_, layer.rotate_ms, layer.rotate_easing);
            else view.angle.set(layer.angle);
        }
        if ((view.yaw.to != layer.yaw || view.pitch.to != layer.pitch) && !queued(QueuedSpriteAction::Kind::Turn)) {
            if (!fast() && (!created || from_show) && layer.turn_ms > 0) {
                view.yaw.go(layer.yaw, now_, layer.turn_ms);
                view.pitch.go(layer.pitch, now_, layer.turn_ms);
            } else {
                view.yaw.set(layer.yaw);
                view.pitch.set(layer.pitch);
            }
        }
        if (view.opacity.to != layer.opacity && !queued(QueuedSpriteAction::Kind::Fade)) {
            if (fade > 0) view.opacity.go(layer.opacity, now_, fade, layer.fade_easing);
            else view.opacity.set(layer.opacity);
        }
        // While queued moves / scales / turns wait their turn, the queue drives them (step_queue).
        if ((view.x.to != layer.x || view.y.to != layer.y) && !queued(QueuedSpriteAction::Kind::Move)) {
            if (move > 0) {
                view.x.go(layer.x, now_, move, layer.easing);
                view.y.go(layer.y, now_, move, layer.easing);
            } else {
                view.x.set(layer.x);
                view.y.set(layer.y);
            }
        }
        // Aozora 0x035 / 0x036 / 0x03a rates move to their values over their time (linear counters).
        auto rate = [&](Tween& t, int target, int ms) {
            if (t.to == target) return;
            if (fast() || ms <= 0) t.set(target);
            else t.go(target, now_, ms);
        };
        rate(view.drift_x, layer.drift_x, layer.drift_ms);
        rate(view.drift_y, layer.drift_y, layer.drift_ms);
        rate(view.speed, layer.speed, layer.speed_ms);
        rate(view.direction, layer.direction, layer.speed_ms);
        rate(view.spin, layer.spin_rate, layer.spin_ms);
        if ((view.scale_x.to != layer.scale_x || view.scale_y.to != layer.scale_y) && !queued(QueuedSpriteAction::Kind::Scale)) {
            int scale_ms = fast() || (created && !from_show) ? 0 : layer.scale_ms;
            if (scale_ms > 0) {
                view.scale_x.go(layer.scale_x, now_, scale_ms, layer.scale_easing);
                view.scale_y.go(layer.scale_y, now_, scale_ms, layer.scale_easing);
            } else {
                view.scale_x.set(layer.scale_x);
                view.scale_y.set(layer.scale_y);
            }
        }
        view.layer = layer;
        follow_wave(view, layer.wave);
        if (layer.pulse.serial != view.pulse_serial) { // 0x065 / 0x13b restarted
            view.pulse_serial = layer.pulse.serial;
            view.pulse_start = now_;
        }
        if (layer.scale_pulse_x.serial != view.scale_pulse_serial) { // 0x054 restarted
            view.scale_pulse_serial = layer.scale_pulse_x.serial;
            view.scale_pulse_start = now_;
            if (layer.scale_pulse_x.period_ms <= 0) { // ended: the scale from where it is
                view.scale_x.set(layer.scale_x);
                view.scale_y.set(layer.scale_y);
            }
        }
    }
    for (const auto& s : scene.layer_shakes) { // 0x05b / Aozora 0x03b
        auto it = layer_views_.find(s.slot);
        if (it == layer_views_.end()) continue;
        if (s.aozora_layer_shake) {
            if (!fast() || s.frames <= 0) {
                SpriteShake& sh = it->second.sshake;
                sh = SpriteShake{};
                sh.aozora_model = true;
                sh.flags = s.flags;
                sh.aozora_phase = 0;
                if (s.frames < 1) sh.from = 0, sh.to = s.amp, sh.total = 1, sh.pos = 1;
                else sh.from = s.amp, sh.to = 0, sh.total = s.frames, sh.pos = 0;
            }
            continue;
        }
        if (s.exe_model) {
            if (s.queued) queue_shake(it->second, s);
            else if (!fast()) start_sprite_shake(it->second.sshake, s.frames, s.flags, s.amp, s.period_frames);
            continue;
        }
        it->second.shake_start = fast() ? -1 : now_;
        it->second.shake_ms = s.ms;
        it->second.shake_ax = s.amp_x;
        it->second.shake_ay = s.amp_y;
        it->second.shake_period = std::max(1, s.period_ms);
    }
    scene.layer_shakes.clear();
}

Game::Picture Game::take_picture() {
    DrawList list;
    capturing_ = true;
    draw_world(list);
    capturing_ = false;
    return {std::move(list.items), std::move(list.strings)};
}

// The transition draws `picture` — the new screen when it opens, the old one when it closes —
// and CCrossFade also the old one. A class not read yet (TransitionPlain) fades the old picture
// out over the live screen.
void Game::begin_transition(const TransitionStart& s, Picture old) {
    transition_.reset();
    if (s.ms <= 1) return;
    Transition t;
    t.id = ++transition_serial_;
    t.second_id = ++transition_serial_;
    t.start = now_;
    t.ms = s.ms;
    t.kind = s.kind;
    t.mode = s.mode;
    t.dir = s.dir;
    t.arg2 = s.arg2;
    t.zoom_x = s.zoom_x;
    t.zoom_y = s.zoom_y;
    t.cx = s.cx;
    t.cy = s.cy;
    t.zoom2_x = s.zoom2_x, t.zoom2_y = s.zoom2_y, t.cx2 = s.cx2, t.cy2 = s.cy2;
    t.angle = s.angle;
    t.angle2 = s.angle2;
    t.easing = s.easing;
    t.closes = s.closes;
    if (s.kind == SceneState::TransitionRule || s.kind == SceneState::TransitionRuleCross) {
        // 0x496e3b / Parfait 0x401e10 / 0x4020f0: Rule%02d.fil / FadeFilter%02d.fil with (arg & 0xffff) + 1;
        // bits 0x10000 / 0x20000 / 0x40000 flip x / y and invert the mask, the last toggled for white modes 1 and 3.
        t.rule_file = (s.rule & 0xffff) + 1;
        bool white_invert = s.kind == SceneState::TransitionRule && (s.mode & 1);
        t.rule_flags = ((s.rule >> 16) & 7) ^ (white_invert ? 4 : 0);
        if (rule_mask(t.rule_file, t.rule_flags).empty()) t.kind = SceneState::TransitionPlain;
    }
    if (t.kind == SceneState::TransitionPlain) {
        t.picture = std::move(old);
    } else if (t.kind == SceneState::TransitionCross || t.kind == SceneState::TransitionScrollCross ||
               t.kind == SceneState::TransitionRuleCross) {
        t.picture = take_picture();
        t.second = std::move(old);
    } else {
        t.picture = s.closes ? std::move(old) : take_picture();
    }
    transition_ = std::move(t);
}

const std::vector<uint8_t>& Game::rule_mask(int file, int flags) {
    int key = file | (flags << 16);
    auto it = rule_masks_.find(key);
    if (it != rule_masks_.end()) return it->second;
    const std::vector<uint8_t>& base = engine_.rule_mask(file);
    std::vector<uint8_t> mask;
    const int w = ScreenWidth, h = ScreenHeight;
    if (static_cast<int>(base.size()) >= w * h) {
        mask.resize(static_cast<size_t>(w) * h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                uint8_t m = base[(flags & 2 ? h - 1 - y : y) * w + (flags & 1 ? w - 1 - x : x)];
                mask[y * w + x] = flags & 4 ? static_cast<uint8_t>(255 - m) : m;
            }
    }
    return rule_masks_[key] = std::move(mask);
}

// The software blits of CMemorySurface (vtable 0x557c0c) the transitions draw with; they write the
// destination per channel. Flag 0x10 (0x50e600): towards black; 0x20 (0x50e500): towards white;
// 0x80 (0x50e330): blend src over dst by v (v = 128: the average of both, 0x50e480); 0x200
// (0x50dfe0): subtract.
static inline int blit_black(int c, int v) { return v <= 0 ? 0 : v >= 256 ? c : (c * v) >> 8; }
static inline int blit_white(int c, int v) { return v <= 0 ? c : v >= 256 ? 255 : c + (((255 - c) * v) >> 8); }
static inline int blit_blend(int d, int s, int v) {
    if (v <= 0) return d;
    if (v >= 256) return s;
    if (v == 128) return (s >> 1) + (d >> 1);
    return s + (((d - s) * (256 - v)) >> 8); // arithmetic shift: the exe's packed lanes floor too
}

// The exe's 3D draw (surface +0x20 / +0x44, Direct3D 0x518b30 / 0x5185e0): the corners of a
// rectangle about a pivot through D3DXMatrixRotationYawPitchRoll(-yaw, pitch, roll) (row vectors:
// roll about z, then pitch about x, then yaw about y), seen from d = 3 · max(w, h) / 2 of the
// rectangle drawn: x · d / (z + d) + pivot. Angles in degrees; corners TL TR BR BL.
static void turn_point(double x, double y, double ox, double oy, double roll, double yaw, double pitch, double d,
                       double& out_x, double& out_y) {
    const double rad = 3.14159265358979323846 / 180;
    double cr = std::cos(roll * rad), sr = std::sin(roll * rad);
    double cp = std::cos(pitch * rad), sp = std::sin(pitch * rad);
    double cy = std::cos(-yaw * rad), sy = std::sin(-yaw * rad);
    x -= ox; y -= oy;
    double x1 = x * cr - y * sr, y1 = x * sr + y * cr;   // roll (z)
    double y2 = y1 * cp, z2 = y1 * sp;                    // pitch (x)
    double x3 = x1 * cy + z2 * sy, z3 = -x1 * sy + z2 * cy; // yaw (y)
    double k = d / (z3 + d);
    out_x = x3 * k + ox;
    out_y = y2 * k + oy;
}

// The projective map of the unit square onto a quad (TL TR BR BL; Heckbert), as the 3x3 matrix
// m (x = (m0 u + m1 v + m2) / (m6 u + m7 v + 1), y likewise with m3 m4 m5), and its inverse.
static bool square_to_quad(const double q[8], double m[9]) {
    double x0 = q[0], y0 = q[1], x1 = q[2], y1 = q[3], x2 = q[4], y2 = q[5], x3 = q[6], y3 = q[7];
    double dx1 = x1 - x2, dx2 = x3 - x2, dx3 = x0 - x1 + x2 - x3, dy1 = y1 - y2, dy2 = y3 - y2, dy3 = y0 - y1 + y2 - y3;
    double g = 0, h = 0;
    if (std::fabs(dx3) > 1e-9 || std::fabs(dy3) > 1e-9) {
        double den = dx1 * dy2 - dx2 * dy1;
        if (std::fabs(den) < 1e-12) return false;
        g = (dx3 * dy2 - dx2 * dy3) / den;
        h = (dx1 * dy3 - dx3 * dy1) / den;
    }
    double r[9] = {x1 - x0 + g * x1, x3 - x0 + h * x3, x0, y1 - y0 + g * y1, y3 - y0 + h * y3, y0, g, h, 1};
    std::copy(r, r + 9, m);
    return true;
}

static bool invert3(const double m[9], double o[9]) {
    double det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
    if (std::fabs(det) < 1e-12) return false;
    o[0] = (m[4] * m[8] - m[5] * m[7]) / det; o[1] = (m[2] * m[7] - m[1] * m[8]) / det; o[2] = (m[1] * m[5] - m[2] * m[4]) / det;
    o[3] = (m[5] * m[6] - m[3] * m[8]) / det; o[4] = (m[0] * m[8] - m[2] * m[6]) / det; o[5] = (m[2] * m[3] - m[0] * m[5]) / det;
    o[6] = (m[3] * m[7] - m[4] * m[6]) / det; o[7] = (m[1] * m[6] - m[0] * m[7]) / det; o[8] = (m[0] * m[4] - m[1] * m[3]) / det;
    return true;
}

// One frame of a transition read from the exe, on the pictures `pic` (and `old` for CCrossFade),
// BGRA ScreenWidth x ScreenHeight, into `dst` (opaque): `aux` from Game::blend_aux, `cut` the
// counter's value.
void Game::transition_blend(int aux, int cut, const uint8_t* pic, const uint8_t* old, uint8_t* dst, int pixels) {
    const int w = ScreenWidth, h = ScreenHeight, n = std::min(pixels, w * h);
    if (!(aux & ExeBlend)) {
        std::copy(pic, pic + static_cast<size_t>(n) * 4, dst);
        return;
    }
    int kind = (aux >> 24) & 0xf, mode = (aux >> 20) & 0xf, dir = (aux >> 16) & 0xf;
    auto put = [&](int i, int b, int g, int r) {
        dst[i * 4] = static_cast<uint8_t>(b);
        dst[i * 4 + 1] = static_cast<uint8_t>(g);
        dst[i * 4 + 2] = static_cast<uint8_t>(r);
        dst[i * 4 + 3] = 255;
    };
    if (kind == BlendScreen) {
        screen_blend(cut, pic, dst, n);
        return;
    }
    if (kind == BlendDayWater) {
        // Parfait.exe CDayEffect::Draw states 3 & 4 (0x4097cd / 0x4098d3):
        // Height-modulated darken/brighten from 200x150 water simulation + optional State 4 fade to black.
        int fade_alpha = (cut >> 16) & 0x1ff;
        for (int y = 0; y < h; ++y) {
            int row_off = (y >> 2) * 200;
            for (int x = 0; x < w; ++x) {
                int idx = y * w + x;
                if (idx >= n) return;
                int d = (day_water_[row_off + (x >> 2)] >> 8) + fade_alpha - 256;
                const uint8_t* src = pic + static_cast<size_t>(idx) * 4;
                uint8_t* out = dst + static_cast<size_t>(idx) * 4;
                if (d < 0) {
                    int v = d + 256;
                    if (v <= 0) {
                        out[0] = out[1] = out[2] = 0;
                    } else {
                        out[0] = static_cast<uint8_t>((src[0] * v) >> 8);
                        out[1] = static_cast<uint8_t>((src[1] * v) >> 8);
                        out[2] = static_cast<uint8_t>((src[2] * v) >> 8);
                    }
                } else {
                    int v = std::min(256, d);
                    out[0] = static_cast<uint8_t>(src[0] + (((255 - src[0]) * v) >> 8));
                    out[1] = static_cast<uint8_t>(src[1] + (((255 - src[1]) * v) >> 8));
                    out[2] = static_cast<uint8_t>(src[2] + (((255 - src[2]) * v) >> 8));
                }
                out[3] = 255;
            }
        }
        return;
    }
    switch (kind) {
    case SceneState::TransitionFade: {
        // CFade (draw 0x495b60 / Aozora 0x40f000): mode 0 flag 0x10 at cut, 1 flag 0x20 at 256 - cut,
        // 2 flag 0x10 at 256 - cut, 3 flag 0x20 at cut, 4/5 Aozora additive whiteout (0x100) at 256 - cut / cut.
        bool additive = (mode == 4 || mode == 5);
        bool opening = (mode <= 1 || mode == 4);
        int v = (mode == 0 || mode == 3 || mode == 5) ? cut : 256 - cut;
        bool white = (mode == 1 || mode == 3);
        int zx = transition_ ? transition_->zoom_x : 256, zy = transition_ ? transition_->zoom_y : 256;
        int cx = transition_ ? transition_->cx : 0, cy = transition_ ? transition_->cy : 0;
        int sx = opening ? zx + (256 - zx) * cut / 256 : 256 + (zx - 256) * cut / 256;
        int sy = opening ? zy + (256 - zy) * cut / 256 : 256 + (zy - 256) * cut / 256;
        // Aozora's CFade turns too (0x40f000): angle × (256 - counter) >> 8 opening, × counter
        // closing, in 1/65536 of a turn about the centre, the screen cleared to black first.
        int turn = transition_ ? (transition_->angle * (opening ? 256 - cut : cut)) / 256 : 0;
        double tc = std::cos(-turn * 6.28318 / 65536.0), ts = std::sin(-turn * 6.28318 / 65536.0);
        bool zoomed = zx != 256 || zy != 256 || turn != 0;
        int left = cx - ((cx * sx) >> 8), right = cx + (((w - cx) * sx) >> 8);
        int top = cy - ((cy * sy) >> 8), bottom = cy + (((h - cy) * sy) >> 8);
        int dw = std::max(1, right - left), dh = std::max(1, bottom - top);
        // The stretch blit (0x51e320) clips the start and then steps source = start + j·w / dw.
        int x0 = std::max(0, left), y0 = std::max(0, top);
        int sx0 = (x0 - left) * w / dw, sy0 = (y0 - top) * h / dh;
        for (int i = 0; i < n; ++i) {
            int x = i % w, y = i / w;
            if (turn != 0) {
                double rx = cx + (x - cx) * tc - (y - cy) * ts, ry = cy + (x - cx) * ts + (y - cy) * tc;
                x = static_cast<int>(std::floor(rx)), y = static_cast<int>(std::floor(ry));
            }
            int px = x, py = y;
            if (zoomed) {
                if (x < left || x >= right || y < top || y >= bottom) { put(i, 0, 0, 0); continue; }
                px = sx0 + (x - x0) * w / dw;
                py = sy0 + (y - y0) * h / dh;
                if (px >= w || py >= h) { put(i, 0, 0, 0); continue; }
            }
            const uint8_t* s = pic + (py * w + px) * 4;
            if (additive) put(i, std::min(255, s[0] + v), std::min(255, s[1] + v), std::min(255, s[2] + v));
            else if (white) put(i, blit_white(s[0], v), blit_white(s[1], v), blit_white(s[2], v));
            else put(i, blit_black(s[0], v), blit_black(s[1], v), blit_black(s[2], v));
        }
        break;
    }
    case SceneState::TransitionCross: {
        // CCrossFade (draw 0x4949b0 / Aozora 0x409d50): supports zoom & rotation (0x074 / 0x07b).
        if (transition_ && (transition_->zoom_x != 256 || transition_->zoom_y != 256 ||
                            transition_->zoom2_x != 256 || transition_->zoom2_y != 256 ||
                            transition_->angle != 0 || transition_->angle2 != 0)) {
            const Transition& t = *transition_;
            auto ramp = [](int z, int k) { return 256 + (z - 256) * k / 256; };
            int ox = ramp(t.zoom2_x, cut), oy = ramp(t.zoom2_y, cut);
            int nx = ramp(t.zoom_x, 256 - cut), ny = ramp(t.zoom_y, 256 - cut);
            int old_ang = (t.angle2 * cut) >> 8;
            int new_ang = (t.angle * (256 - cut)) >> 8;
            double oc = std::cos(-old_ang * 6.28318 / 65536.0), os = std::sin(-old_ang * 6.28318 / 65536.0);
            double nc = std::cos(-new_ang * 6.28318 / 65536.0), ns = std::sin(-new_ang * 6.28318 / 65536.0);
            bool old_plain = old_ang == 0 && ox >= 256 && oy >= 256;
            auto sample = [&](int x, int y, int s_x, int s_y, int cx, int cy, int ang, double tc, double ts, int& px, int& py) {
                if (ang != 0) {
                    double rx = cx + (x - cx) * tc - (y - cy) * ts;
                    double ry = cy + (x - cx) * ts + (y - cy) * tc;
                    x = static_cast<int>(std::floor(rx));
                    y = static_cast<int>(std::floor(ry));
                }
                int left = cx - ((cx * s_x) >> 8), right = cx + (((w - cx) * s_x) >> 8);
                int top = cy - ((cy * s_y) >> 8), bottom = cy + (((h - cy) * s_y) >> 8);
                if (x < left || x >= right || y < top || y >= bottom) return false;
                px = (x - left) * w / std::max(1, right - left);
                py = (y - top) * h / std::max(1, bottom - top);
                return px >= 0 && py >= 0 && px < w && py < h;
            };
            for (int i = 0; i < n; ++i) {
                int x = i % w, y = i / w, px, py;
                int d[3] = {0, 0, 0};
                if (old && sample(x, y, ox, oy, t.cx2, t.cy2, old_ang, oc, os, px, py)) {
                    const uint8_t* o = old + (py * w + px) * 4;
                    for (int c = 0; c < 3; ++c) d[c] = old_plain ? o[c] : blit_black(o[c], 256 - cut);
                }
                if (sample(x, y, nx, ny, t.cx, t.cy, new_ang, nc, ns, px, py)) {
                    const uint8_t* s = pic + (py * w + px) * 4;
                    for (int c = 0; c < 3; ++c) d[c] = blit_blend(d[c], s[c], cut);
                }
                put(i, d[0], d[1], d[2]);
            }
            break;
        }
        for (int i = 0; i < n; ++i) {
            const uint8_t* s = pic + i * 4;
            const uint8_t* o = old ? old + i * 4 : s;
            int d[3];
            for (int c = 0; c < 3; ++c) d[c] = blit_blend(o[c], s[c], cut);
            put(i, d[0], d[1], d[2]);
        }
        break;
    }
    case SceneState::TransitionRule: {
        // CRuleFade (draw 0x496f70, blits 0x503110 / 0x502fd0): the mask m per pixel and
        // V = counter (modes 0, 3) or 256 - counter (1, 2); k = m + 2V - 256. Black (modes 0, 2):
        // k <= 0 black, k >= 256 the picture, else picture × k >> 8. White (1, 3): k <= 0 the
        // picture, k >= 256 white, else picture + ((255 - picture) × k >> 8).
        const std::vector<uint8_t>& mask = rule_mask(aux & 0xff, (aux >> 8) & 7);
        int v = mode == 0 || mode == 3 ? cut : 256 - cut;
        bool white = mode & 1;
        for (int i = 0; i < n; ++i) {
            const uint8_t* s = pic + i * 4;
            int k = (mask.empty() ? 255 : mask[i]) + 2 * v - 256;
            if (white) put(i, blit_white(s[0], k), blit_white(s[1], k), blit_white(s[2], k));
            else put(i, blit_black(s[0], k), blit_black(s[1], k), blit_black(s[2], k));
        }
        break;
    }
    case SceneState::TransitionRuleCross: {
        // Parfait CFilterCrossFade (0x401e10 / 0x402020) & Aozora CFilterCrossFade (0x08b):
        // draws old scene, then blends new scene over it through FadeFilter%02d.fil mask.
        const std::vector<uint8_t>& mask = rule_mask(aux & 0xff, (aux >> 8) & 7);
        for (int i = 0; i < n; ++i) {
            int m = i < static_cast<int>(mask.size()) ? mask[i] : 0;
            int k = std::clamp(m + 2 * cut - 256, 0, 256);
            uint8_t* d = dst + static_cast<size_t>(i) * 4;
            const uint8_t* p = pic + static_cast<size_t>(i) * 4;
            const uint8_t* o = old ? old + static_cast<size_t>(i) * 4 : nullptr;
            for (int c = 0; c < 3; ++c) {
                int ov = o ? o[c] : 0;
                d[c] = static_cast<uint8_t>(ov + (((p[c] - ov) * k) >> 8));
            }
            d[3] = 255;
        }
        break;
    }
    case SceneState::TransitionScroll: {
        // CScrollFade (Majikoi 0x4978a0 / Aozora 0x42bd20 / Parfait 0x402937):
        // modes 0/1 scroll in (full offset -> 0), modes 2/3 scroll out (0 -> full offset);
        // modes 0/2 fade black (0x10 at cut / 256-cut), modes 1/3 fade white (0x20 at 256-cut / cut).
        static const int DirX[9] = {0, 1, 1, 0, -1, -1, -1, 0, 1}; // 0x4977c8: 1 = right, clockwise
        static const int DirY[9] = {0, 0, 1, 1, 1, 0, -1, -1, -1};
        int d = dir <= 8 ? dir : 0;
        int fx = DirX[d] * w, fy = DirY[d] * h;
        bool opening = mode <= 1;
        bool white = (mode & 1) != 0;
        int ox = opening ? fx - fx * cut / 256 : fx * cut / 256;
        int oy = opening ? fy - fy * cut / 256 : fy * cut / 256;
        int v = (mode == 0 || mode == 3) ? cut : 256 - cut;
        int bgc = (white && profile().generation == Generation::Parfait) ? 255 : 0;
        for (int i = 0; i < n; ++i) {
            int sx = i % w - ox, sy = i / w - oy;
            if (sx < 0 || sy < 0 || sx >= w || sy >= h) { put(i, bgc, bgc, bgc); continue; }
            const uint8_t* s = pic + (sy * w + sx) * 4;
            if (white) put(i, blit_white(s[0], v), blit_white(s[1], v), blit_white(s[2], v));
            else put(i, blit_black(s[0], v), blit_black(s[1], v), blit_black(s[2], v));
        }
        break;
    }
    case SceneState::TransitionCurtain: {
        // CCurtainFade (draw 0x4955a0): P = counter 0 .. ScreenWidth + 256; per 20 px column at x,
        // v = 256 - P + x opening (mode 0), P - x closing. v >= 256: the column is black (fill
        // 0x519970); v <= 0: the picture; 0 < v <= 128: each 20 x 20 tile subtracts
        // CurtainFade.bmp (flag 0x200 at 2v: max(0, dst - (tile × 2v >> 8))); 128 < v < 256: the
        // tile is brightened first (flag 0x20 at 2v - 256) and subtracted whole (0x200 at 256).
        const std::vector<uint8_t>& tile = engine_.curtain_tile();
        for (int i = 0; i < n; ++i) {
            int px = i % w, py = i / w;
            int x = px - px % 20;
            int v = mode == 0 ? 256 - cut + x : cut - x;
            const uint8_t* s = pic + i * 4;
            if (v >= 256) { put(i, 0, 0, 0); continue; }
            if (v <= 0 || tile.empty()) { put(i, s[0], s[1], s[2]); continue; }
            const uint8_t* t = &tile[((py % 20) * 20 + px % 20) * 3];
            int out[3];
            for (int c = 0; c < 3; ++c) {
                int sub = v <= 128 ? (t[c] * (2 * v)) >> 8 : blit_white(t[c], 2 * v - 256);
                out[c] = std::max(0, s[c] - sub);
            }
            put(i, out[0], out[1], out[2]);
        }
        break;
    }
    case SceneState::TransitionWave:
        wave_blend(mode, cut, dir, (aux >> 8) & 0xf, pic, dst, n);
        break;
    case SceneState::TransitionMosaic: {
        // CMosaicFade (Majikoi 0x496690 / Aozora 0x424f00 / Parfait 0x42d920):
        // k = 65 - cut/4 (modes 0, 1) or cut/4 + 1 (2, 3);
        // modes 0/2 black (0x10 at cut / 256-cut), modes 1/3 white (0x20 at 256-cut / cut).
        int k = mode <= 1 ? 65 - cut / 4 : cut / 4 + 1;
        int sw = std::max(1, w / k), sh = std::max(1, h / k);
        bool white = (mode & 1) != 0;
        int v = (mode == 0 || mode == 3) ? cut : 256 - cut;
        for (int i = 0; i < n; ++i) {
            int x = i % w, y = i / w;
            int tx = x * sw / w, ty = y * sh / h;          // screen ← small surface
            int px = tx * w / sw, py = ty * h / sh;        // small surface ← picture
            const uint8_t* s = pic + (py * w + px) * 4;
            if (white) put(i, blit_white(s[0], v), blit_white(s[1], v), blit_white(s[2], v));
            else put(i, blit_black(s[0], v), blit_black(s[1], v), blit_black(s[2], v));
        }
        break;
    }
    case SceneState::TransitionTurn: {
        // CTurnFade (draw 0x497f70): screen cleared to black, the picture turned about the screen
        // centre in the exe's 3D draw (turn_point) and drawn with flag 0x10. Mode 0 (0x0e7): value
        // P, direction 0 yaw, 1 pitch, 2 yaw, 3 pitch of (P - 256), (P - 256), (256 - P),
        // (256 - P) × 64; mode 1 (0x0e8): value 256 - P, angle P, P, -P, -P × 64 (65536 a turn).
        int d = dir & 3;
        int a = mode == 0 ? (d < 2 ? cut - 256 : 256 - cut) : (d < 2 ? cut : -cut);
        double deg = a * 64 * 360.0 / 65536.0;
        double yaw = d % 2 == 0 ? deg : 0, pitch = d % 2 == 1 ? deg : 0, dist = 3.0 * std::max(w, h) / 2;
        double q[8];
        const double cx[4] = {0, double(w), double(w), 0}, cy[4] = {0, 0, double(h), double(h)};
        for (int c = 0; c < 4; ++c) turn_point(cx[c], cy[c], w / 2.0, h / 2.0, 0, yaw, pitch, dist, q[c * 2], q[c * 2 + 1]);
        double m[9], inv[9];
        bool ok = square_to_quad(q, m) && invert3(m, inv);
        int v = mode == 0 ? cut : 256 - cut;
        for (int i = 0; i < n; ++i) {
            int x = i % w, y = i / w;
            double px = x + 0.5, py = y + 0.5;
            double uw = inv[0] * px + inv[1] * py + inv[2], vw = inv[3] * px + inv[4] * py + inv[5], ww = inv[6] * px + inv[7] * py + inv[8];
            if (!ok || ww == 0) { put(i, 0, 0, 0); continue; }
            double u = uw / ww, vv = vw / ww;
            if (u < 0 || vv < 0 || u >= 1 || vv >= 1) { put(i, 0, 0, 0); continue; }
            const uint8_t* s = pic + (static_cast<int>(vv * h) * w + static_cast<int>(u * w)) * 4;
            put(i, blit_black(s[0], v), blit_black(s[1], v), blit_black(s[2], v));
        }
        break;
    }
    case SceneState::TransitionScrollCross: {
        // CScrollCrossFade (ctor 0x497060, draw 0x497330; 0x0dc always fades): the screen cleared
        // to black; the old picture moves from 0 to its direction × screen size, drawn with flag
        // 0x10 at 256 - counter (copied as it is when its direction is 0); the new one moves from
        // its direction × screen size to 0 and is blended over with flag 0x80 at the counter.
        static const int DirX[9] = {0, 1, 1, 0, -1, -1, -1, 0, 1}; // 0x4972dc / 0x497300
        static const int DirY[9] = {0, 0, 1, 1, 1, 0, -1, -1, -1};
        int nd = dir <= 8 ? dir : 0, od = ((aux >> 8) & 0xf) <= 8 ? (aux >> 8) & 0xf : 0;
        int oox = DirX[od] * w * cut / 256, ooy = DirY[od] * h * cut / 256;
        int nox = DirX[nd] * w - DirX[nd] * w * cut / 256, noy = DirY[nd] * h - DirY[nd] * h * cut / 256;
        bool old_still = od == 0;
        for (int i = 0; i < n; ++i) {
            int x = i % w, y = i / w;
            int d[3] = {0, 0, 0};
            int sx = x - oox, sy = y - ooy;
            if (old && sx >= 0 && sy >= 0 && sx < w && sy < h) {
                const uint8_t* o = old + (sy * w + sx) * 4;
                for (int c = 0; c < 3; ++c) d[c] = old_still ? o[c] : blit_black(o[c], 256 - cut);
            }
            sx = x - nox; sy = y - noy;
            if (sx >= 0 && sy >= 0 && sx < w && sy < h) {
                const uint8_t* s = pic + (sy * w + sx) * 4;
                for (int c = 0; c < 3; ++c) d[c] = blit_blend(d[c], s[c], cut);
            }
            put(i, d[0], d[1], d[2]);
        }
        break;
    }
    default:
        std::copy(pic, pic + static_cast<size_t>(n) * 4, dst);
        break;
    }
}

namespace {
// The tables まじこい.exe builds at start (0x527d80): sin / cos of i / 65536 turns × 1024,
// sqrt(a² + b²) × 1024 and atan2(b, a) in degrees × 1024 for a, b in 0..255, truncated (_ftol).
struct ExeTrig {
    std::vector<int32_t> sin, cos, dist, angle;
    ExeTrig() : sin(65536), cos(65536), dist(65536), angle(65536) {
        for (int i = 0; i < 65536; ++i) {
            double r = i * 1.52587890625e-05 * 360.0 * 0.017453292519943295;
            sin[i] = static_cast<int32_t>(std::sin(r) * 1024.0);
            cos[i] = static_cast<int32_t>(std::cos(r) * 1024.0);
        }
        for (int b = 0; b < 256; ++b)
            for (int a = 0; a < 256; ++a) {
                dist[b * 256 + a] = static_cast<int32_t>(std::sqrt(static_cast<double>(b * b) + a * a) * 1024.0);
                angle[b * 256 + a] = static_cast<int32_t>(std::atan2(static_cast<double>(b), static_cast<double>(a)) /
                                                          3.141592653589793 * 180.0 * 1024.0);
            }
    }
    // 0x431760: distance × 1024 through the 256 x 256 table.
    int32_t distance(int32_t x, int32_t y) const {
        int32_t ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
        if (ax & ~0xff) {
            int32_t c = ay * 255 / ax, s = 255;
            if (c & ~0xff) { s = 0xfe01 / c; c = 255; }
            return dist[c * 256 + s] / s * ax;
        }
        if (ay & ~0xff) {
            int32_t e = dist[255 * 256 + ax * 255 / ay];
            return e / 255 * ay;
        }
        return dist[ay * 256 + ax];
    }
    // 0x4986e0: angle × 1024 in degrees, 0 .. 360 × 1024.
    int32_t direction(int32_t x, int32_t y) const {
        auto look = [&](int32_t a, int32_t b) {
            if (a & ~0xff) { b = b * 255 / a; a = 255; }
            if (b & ~0xff) { a = a * 255 / b; b = 255; }
            return angle[b * 256 + a];
        };
        if (x >= 0) return y >= 0 ? look(x, y) : 0x5a000 - look(x, -y);
        return y >= 0 ? 0x2d000 - look(-x, y) : look(-x, -y) + 0x2d000;
    }
};
const ExeTrig& exe_trig() {
    static const ExeTrig t;
    return t;
}
}

int counter_cos(int pos, int frames, int from, int to) {
    if (frames <= 0) return from;
    int c = exe_trig().cos[((pos << 16) / frames) & 0xffff];
    return to - (to - from) * (((c * frames + 0x200) >> 10) + frames) / (2 * frames);
}

// A sprite's shake, 0x477b90: the same flags and amplitude as before with a non-zero amplitude keep
// the current points and countdown; otherwise they restart. Amplitude counter +0x57c from the
// amplitude to 0 over the time's frames, or held at it when the time is 0.
// --- 0x108 radial lines ---

// 0x435900 → 0x4853a0: the manager is made the first time (its counters at 0 but the centre at
// (400, 300)); then each counter moves from its value to the new target over the time (× 3 / 5,
// its easing bits 0x10000 / 0x20000). The alpha target is arg 7 × 256 / 100 twice over (0x4443f0
// and 0x435900 both scale it); the life is in frames (× 3 / 5); R / G / B the low bytes.
void Game::start_radial(const std::vector<int>& a) {
    if (a.size() < 12 || fast()) return;
    if (!radial_.active) {
        radial_ = RadialLines{true, radial_.serial, 0, {}, {}};
        radial_.c[1].to = 400, radial_.c[2].to = 300; // +0x138 / +0x154 start at 400 / 300 (0x484ad0)
    }
    auto frames = [](int v) { return v == 1 ? 1 : (v & 0xffff) * 3 / 5; };
    int t = frames(a[0]), mode = (a[0] & 0x10000) ? 1 : (a[0] & 0x20000) ? 2 : 0;
    int target[11] = {a[1], a[2], a[3], a[4], a[5], a[6], a[7] * 256 / 100 * 256 / 100, frames(a[8]),
                      a[9] & 0xff, a[10] & 0xff, a[11] & 0xff};
    for (int k = 0; k < 11; ++k) radial_.c[k].go(target[k], t, mode);
}

// One frame of the manager (0x484dc0) and its lines (0x4849c0): every counter steps; the lines take
// the current width / height ((v << 8) / the frame's size) and colour; the rate's value is added
// up and every 16 makes a line (0x4847d0): angle 2 × (LCG >> 16 & 0x7fff), at the centre minus
// cos / sin × radius, its alpha counter from the alpha to 0 over the life. A line goes when its
// alpha counter ends; the manager when the rate is 0 with no lines, or alpha / width / height reach 0.
void Game::step_radial() {
    if (!radial_.active) return;
    { // called once a frame, from the shake loop
        for (auto& c : radial_.c) c.step();
        int frame_id = spm_frame("RadialLine.spm", 0);
        double x0 = 0, y0 = 0, x1 = 1, y1 = 1;
        spm_rect("RadialLine.spm", frame_id, x0, y0, x1, y1);
        int fw = std::max(1, static_cast<int>(x1 - x0)), fh = std::max(1, static_cast<int>(y1 - y0));
        for (auto& l : radial_.lines) {
            l.w = (radial_.c[4].value() << 8) / fw;
            l.h = (radial_.c[5].value() << 8) / fh;
            l.r = radial_.c[8].value(), l.g = radial_.c[9].value(), l.b = radial_.c[10].value();
        }
        radial_.acc += radial_.c[0].value();
        const ExeTrig& T = exe_trig();
        while (radial_.acc > 15) {
            radial_.acc -= 16;
            RadialLine l;
            shake_rng_ = shake_rng_ * 0x343fd + 0x269ec3;
            l.angle = static_cast<int>((shake_rng_ >> 16) & 0x7fff) * 2;
            int radius = radial_.c[3].value();
            l.x = radial_.c[1].value() - ((T.cos[l.angle] * radius + 0x200) >> 10);
            l.y = radial_.c[2].value() - ((T.sin[l.angle] * radius + 0x200) >> 10);
            l.w = (radial_.c[4].value() << 8) / fw;
            l.h = (radial_.c[5].value() << 8) / fh;
            l.r = radial_.c[8].value(), l.g = radial_.c[9].value(), l.b = radial_.c[10].value();
            l.alpha.from = radial_.c[6].value(), l.alpha.to = 0;
            l.alpha.total = std::max(1, radial_.c[7].value()), l.alpha.pos = radial_.c[7].value() == 0 ? l.alpha.total : 0;
            radial_.lines.push_back(l);
        }
        for (auto& l : radial_.lines) l.alpha.step();
        radial_.lines.erase(std::remove_if(radial_.lines.begin(), radial_.lines.end(),
                                           [](const RadialLine& l) { return l.alpha.done(); }),
                            radial_.lines.end());
        auto zero = [&](int k) { return radial_.c[k].done() && radial_.c[k].value() == 0; };
        if ((zero(0) && radial_.lines.empty()) || zero(6) || zero(4) || zero(5)) {
            radial_.active = false;
            radial_.lines.clear();
            return;
        }
    }
}

// 0x484a00: RadialLine.spm stretched (w, h) / 256 about the line's place and turned by its angle,
// added (0x2000) in (R, G, B) × its alpha >> 8, each channel's low byte.
void Game::draw_radial(DrawList& list) {
    if (!radial_.active) return;
    int frame_id = spm_frame("RadialLine.spm", 0);
    const auto& pieces = spm_pieces("RadialLine.spm", frame_id);
    for (const auto& l : radial_.lines) {
        int a = l.alpha.value();
        uint32_t rgb = static_cast<uint32_t>(((l.r * a) >> 8 & 0xff) << 16 | ((l.g * a) >> 8 & 0xff) << 8 | ((l.b * a) >> 8 & 0xff));
        double sx = l.w / 256.0, sy = l.h / 256.0, deg = l.angle * 360.0 / 65536.0;
        for (const auto& p : pieces) {
            DrawItem& item = list.add(DrawKind::Sprite);
            item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
            item.flags = DrawWorld;
            item.sx = static_cast<float>(p.sx), item.sy = static_cast<float>(p.sy);
            item.sw = static_cast<float>(p.sw), item.sh = static_cast<float>(p.sh);
            item.x = static_cast<float>(l.x + p.dx * sx), item.y = static_cast<float>(l.y + p.dy * sy);
            item.w = static_cast<float>(p.dw * sx), item.h = static_cast<float>(p.dh * sy);
            item.angle = static_cast<float>(deg);
            item.ox = static_cast<float>(l.x), item.oy = static_cast<float>(l.y);
            item.aux = 0x2000;
            item.color = rgb;
        }
    }
}

// --- 0x107 speed lines ---

// 0x4357c0 → 0x486a60: the manager is made the first time (every counter at 0); each counter moves
// to its target over time × 3 / 5 frames with the time's easing bits. The angle is degrees ×
// 65536 / 360 (0x444390); the alpha arg 6 × 256 / 100 twice over (0x444350 and 0x4357c0).
void Game::start_speed(const std::vector<int>& a) {
    if (a.size() < 10 || fast()) return;
    if (!speed_.active) speed_ = SpeedLines{true, speed_.serial, 0, {}, {}};
    int t = a[0] == 1 ? 1 : (a[0] & 0xffff) * 3 / 5, mode = (a[0] & 0x10000) ? 1 : (a[0] & 0x20000) ? 2 : 0;
    int target[9] = {a[1], static_cast<int>(static_cast<int64_t>(a[2]) * 0x10000 / 360), a[3], a[4], a[5],
                     a[6] * 256 / 100 * 256 / 100, a[7] & 0xff, a[8] & 0xff, a[9] & 0xff};
    for (int k = 0; k < 9; ++k) speed_.c[k].go(target[k], t, mode);
}

// One frame (0x486390, then each line's 0x485f60): the counters step; the rate × speed is added up
// and every 1000 makes a line (when alpha, length and thickness are above 0) placed on a screen
// edge by its angle (0x485cf9-0x485f3b, LCG [0x57a7e0]); every line moves by (cos, sin)[angle] ×
// speed × 256 (+0x200 >> 10, in 1/256 px) with the current values, and goes once it is past the
// screen by more than thickness + length.
void Game::step_speed() {
    if (!speed_.active) return;
    for (auto& c : speed_.c) c.step();
    auto angle = [&] { return static_cast<int>(static_cast<uint32_t>(speed_.c[1].value() + 0x1000000) & 0xffff); };
    int W = ScreenWidth, H = ScreenHeight;
    auto rnd = [&](int m) {
        shake_rng_ = shake_rng_ * 0x343fd + 0x269ec3;
        return m > 0 ? static_cast<int>((shake_rng_ >> 16) & 0x7fff) % m : 0;
    };
    const ExeTrig& T = exe_trig();
    speed_.acc += speed_.c[0].value() * speed_.c[2].value();
    while (speed_.acc > 999) {
        speed_.acc -= 1000;
        if (speed_.c[5].value() <= 0 || speed_.c[3].value() <= 0 || speed_.c[4].value() <= 0) continue;
        int a = angle(), b = speed_.c[4].value(); // ebx: the thickness
        SpeedLine l;
        auto edge_x = [&] { l.x = rnd(W + b) * 256 - b * 256; };
        auto side_y = [&] { l.y = rnd(H + b) * 256 - b * 256; };
        if (a == 0) {
            l.x = 0, l.y = rnd(H + b) * 256 - b; // this branch skips the shift of b (0x485d12)
        } else if (a == 0x4000) {
            edge_x(), l.y = 0;
        } else if (a == 0x8000) {
            l.x = W * 256, side_y();
        } else if (a == 0xc000) {
            edge_x(), l.y = H * 256;
        } else {
            shake_rng_ = shake_rng_ * 0x343fd + 0x269ec3;
            int p = static_cast<int>((shake_rng_ >> 16) & 0x7fff) % 100;
            int s = (T.sin[a] * 100 + 0x200) >> 10;
            if (a < 0x4000) {
                if (p < s) edge_x(), l.y = 0;
                else l.x = 0, side_y();
            } else if (a < 0x8000) {
                if (p < s) edge_x(), l.y = 0;
                else l.x = W * 256, side_y();
            } else if (a < 0xc000) {
                if (p >= -s) l.x = W * 256, side_y();
                else edge_x(), l.y = H * 256;
            } else {
                if (p < -s) edge_x(), l.y = H * 256;
                else l.x = 0, side_y();
            }
        }
        speed_.lines.push_back(l);
    }
    int a = angle(), v = speed_.c[2].value(), m = speed_.c[4].value() + speed_.c[3].value();
    for (auto& l : speed_.lines) {
        l.x += (T.cos[a] * v * 0x100 + 0x200) >> 10;
        l.y += (T.sin[a] * v * 0x100 + 0x200) >> 10;
    }
    speed_.lines.erase(std::remove_if(speed_.lines.begin(), speed_.lines.end(),
                                      [&](const SpeedLine& l) {
                                          return (l.x >> 8) < -m || (l.y >> 8) < -m || (l.x >> 8) > W + m || (l.y >> 8) > H + m;
                                      }),
                       speed_.lines.end());
    auto zero = [&](int k) { return speed_.c[k].done() && speed_.c[k].value() == 0; };
    if ((zero(0) && speed_.lines.empty()) || zero(5) || zero(3) || zero(4)) {
        speed_.active = false;
        speed_.lines.clear();
    }
}

// 0x486000: SpeedLine.spm stretched (length << 8) / frame width, (thickness << 8) / frame height,
// turned by the angle, added (0x2000) in (R, G, B) × alpha >> 8, each channel's low byte.
void Game::draw_speed(DrawList& list) {
    if (!speed_.active) return;
    int frame_id = spm_frame("SpeedLine.spm", 0);
    double x0 = 0, y0 = 0, x1 = 1, y1 = 1;
    spm_rect("SpeedLine.spm", frame_id, x0, y0, x1, y1);
    int fw = std::max(1, static_cast<int>(x1 - x0)), fh = std::max(1, static_cast<int>(y1 - y0));
    double sx = ((speed_.c[3].value() << 8) / fw) / 256.0, sy = ((speed_.c[4].value() << 8) / fh) / 256.0;
    int al = speed_.c[5].value();
    uint32_t rgb = static_cast<uint32_t>(((speed_.c[6].value() * al) >> 8 & 0xff) << 16 |
                                         ((speed_.c[7].value() * al) >> 8 & 0xff) << 8 | ((speed_.c[8].value() * al) >> 8 & 0xff));
    double deg = (static_cast<uint32_t>(speed_.c[1].value() + 0x1000000) & 0xffff) * 360.0 / 65536.0;
    const auto& pieces = spm_pieces("SpeedLine.spm", frame_id);
    for (const auto& l : speed_.lines) {
        double X = l.x >> 8, Y = l.y >> 8;
        for (const auto& p : pieces) {
            DrawItem& item = list.add(DrawKind::Sprite);
            item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
            item.flags = DrawWorld;
            item.sx = static_cast<float>(p.sx), item.sy = static_cast<float>(p.sy);
            item.sw = static_cast<float>(p.sw), item.sh = static_cast<float>(p.sh);
            item.x = static_cast<float>(X + p.dx * sx), item.y = static_cast<float>(Y + p.dy * sy);
            item.w = static_cast<float>(p.dw * sx), item.h = static_cast<float>(p.dh * sy);
            item.angle = static_cast<float>(deg);
            item.ox = static_cast<float>(X), item.oy = static_cast<float>(Y);
            item.aux = 0x2000;
            item.color = rgb;
        }
    }
}

// A shake with its queued argument set goes behind the sprite's queued actions (0x4792a0).
void Game::queue_shake(LayerView& v, const StandShake& s) {
    QueuedSpriteAction q;
    q.kind = QueuedSpriteAction::Kind::Shake;
    q.shake_frames = s.frames, q.shake_flags = s.flags, q.shake_amp = s.amp, q.shake_period = s.period_frames;
    v.queue.push_back(q);
    step_queue(v);
}

void Game::start_sprite_shake(SpriteShake& s, int frames, int flags, int amp, int period) {
    if (!(s.flags == flags && s.amp() != 0)) {
        s.flags = flags;
        s.countdown = 0;
        s.bx = s.by = 0;
    }
    s.period = std::max(1, period);
    s.fixed = 0;
    if (frames < 1) s.from = 0, s.to = amp, s.total = 1, s.pos = 1;
    else s.from = amp, s.to = 0, s.total = frames, s.pos = 0;
}

// 0x472470 (its shake part): as the screen shake (0x427310) with the sprite's own rounding,
// (table × 256 + 0x200) >> 10, and choices: 4 / 0x10 / 2 / 8 the axes 0 / 0x4000 / 0x8000 /
// 0xc000, 0x80 the angle at +0x5a4 (0 here), else always a random angle. The offset
// (point × amplitude / 256) moves the sprite (0x4737be / 0x473826). Fast-forwarding (0x57eee0
// = 9) ends it.
void Game::step_sprite_shake(SpriteShake& s) {
    if (s.aozora_model) {
        // Aozora.exe CScriptObject_00429d00 / CScriptObject_Close_0042a090 (0x42a090:2118-2142):
        // linear decay amp * left / total; phase step 0x200; flag 1 random X/Y, flag 2 cos X, else cos Y.
        if (s.pos < s.total) s.pos = fast() ? s.total : s.pos + 1;
        if (fast()) s.from = s.to = 0, s.total = s.pos = 1;
        int a = s.amp();
        if (a <= 0) { s.ox = s.oy = 0; return; }
        if (s.flags & 1) {
            auto rnd = [&]() { shake_rng_ = shake_rng_ * 0x343fd + 0x269ec3; return static_cast<int>((shake_rng_ >> 16) & 0x7fff); };
            s.ox = (rnd() % (a + 1)) - a / 2;
            s.oy = (rnd() % (a + 1)) - a / 2;
        } else {
            s.aozora_phase = (s.aozora_phase + 0x200) & 0xffff;
            int off = (exe_trig().cos[s.aozora_phase] * a) >> 10; // table is 10-bit fixed (1024 = 1.0)
            if (s.flags & 2) s.ox = off, s.oy = 0;
            else s.ox = 0, s.oy = off;
        }
        return;
    }
    if (s.pos < s.total) s.pos = fast() ? s.total : s.pos + 1;
    if (fast()) s.from = s.to = 0, s.total = s.pos = 1;
    int amp = s.amp();
    if (amp == 0 || s.period == 0) {
        s.ox = s.oy = 0;
        return;
    }
    const ExeTrig& T = exe_trig();
    auto px = [&](int i) { return (T.cos[i & 0xffff] * 0x100 + 0x200) >> 10; };
    auto py = [&](int i) { return (T.sin[i & 0xffff] * 0x100 + 0x200) >> 10; };
    const int f = s.flags;
    if (--s.countdown < 1) {
        int per = s.period;
        if ((f & 0x60) == 0) {
            int u, b = f & 0xff;
            if ((b & 0x14) == 0x14) u = 0x2000;
            else if ((b & 0x12) == 0x12) u = 0x6000;
            else if ((b & 0x0a) == 0x0a) u = 0xa000;
            else if ((b & 0x0c) == 0x0c) u = 0xe000;
            else if (f & 4) u = 0;
            else if (f & 0x10) u = 0x4000;
            else if (f & 2) u = 0x8000;
            else if (f & 8) u = 0xc000;
            else if (b & 0x80) u = s.fixed;
            else {
                shake_rng_ = shake_rng_ * 0x343fd + 0x269ec3;
                u = (shake_rng_ >> 16) & 0x7fff;
            }
            int opp = (u + 0x8000) & 0xffff;
            if (s.bx == 0 && s.by == 0) {
                s.ax = px(u), s.ay = py(u);
                s.bx = px(opp), s.by = py(opp);
                per = s.period / 2;
                s.toggle = 0;
            } else {
                s.ax = s.bx, s.ay = s.by;
                if (s.toggle == 0) s.bx = px(u), s.by = py(u), s.toggle = 1;
                else s.bx = px(opp), s.by = py(opp), s.toggle = 0;
            }
        }
        s.countdown = per;
    }
    int x, y, c = s.countdown;
    auto mag = [&](int t) { int v = T.cos[t & 0xffff] * 0x100 + 0x200; return v < 0 ? -(v >> 10) : (v >> 10); };
    if (f & 0x20) {
        int t = (c << 16) / s.period;
        x = -px(t), y = py(t);
    } else if (f & 0x40) {
        int t = (c << 16) / s.period;
        x = px(t), y = py(t);
    } else {
        int t = (c << 15) / s.period;
        if (f & 0x100) x = -mag(t), y = 0;
        else if (f & 0x200) x = mag(t), y = 0;
        else if (f & 0x400) x = 0, y = -mag(t);
        else if (f & 0x800) x = 0, y = mag(t);
        else {
            int e = ((T.cos[t & 0xffff] * 0x80 + 0x200) >> 10) + 0x80;
            x = -((s.bx - s.ax) * e / 256) - s.ax;
            y = -((s.by - s.ay) * e / 256) - s.ay;
        }
    }
    s.ox = amp * x / 256, s.oy = amp * y / 256;
}

// マジこい！'s screen shake. 0x433810 (from 0x0f5, and from a load with the endless amplitude,
// 0x452068): flags at +0x128, period frames at +0x12c, countdown +0x130 = 0, second point
// (+0x144, +0x148) = 0, the amplitude counter +0x10c from the amplitude to 0 over the time's
// frames, or held at the amplitude when the time is 0.
void Game::start_exe_shake(int flags, int frames, int amp, int period) {
    ExeShake& s = exe_shake_;
    s.flags = flags;
    s.period = std::max(1, period);
    s.countdown = 0;
    s.bx = s.by = 0;
    if (frames < 1) s.from = 0, s.to = amp, s.total = 1, s.pos = 1;
    else s.from = amp, s.to = 0, s.total = frames, s.pos = 0;
}

// 0x427310, each frame: the amplitude counter steps (a skip finishes it). With an amplitude and a
// period, the countdown runs; at its end a direction is picked from the flags (0x14 / 0x12 / 0x0a
// / 0x0c the diagonals 0x2000 / 0x6000 / 0xa000 / 0xe000; 0x204 / 0x810 / 0x102 / 0x408 the axes
// 0 / 0x4000 / 0x8000 / 0xc000; 0x80 the angle at +0x134, taken as 0; 1 a random angle from the
// LCG; else the amplitude itself) and the shake goes from point A to point B (the direction and
// its opposite in turn, on the unit circle × 256) over the period with a cosine ease, the first
// time over half a period. Flags 0x20 / 0x40 go round a circle each period instead, 0x100 / 0x200
// / 0x400 / 0x800 swing on one axis (-x, +x, -y, +y). The offset is that point × amplitude / 256,
// for the world picture (flag 0x1000) and the message window's group (0x2000).
void Game::step_shake() {
    ExeShake& s = exe_shake_;
    if (s.pos < s.total) s.pos = fast() ? s.total : s.pos + 1;
    int amp = s.from + static_cast<int>(static_cast<int64_t>(s.to - s.from) * s.pos / s.total);
    if (amp == 0 || s.period == 0) {
        s.world_x = s.world_y = s.win_x = s.win_y = 0;
        return;
    }
    const ExeTrig& T = exe_trig();
    auto px = [&](int i) { return ((T.cos[i & 0xffff] + 2) * 0x100) >> 10; };
    auto py = [&](int i) { return ((T.sin[i & 0xffff] + 2) * 0x100) >> 10; };
    auto tdiv = [](int v, int d) { return v / d; }; // C division, toward zero (the exe's +0xff >> 8)
    const int f = s.flags;
    if (--s.countdown < 1) {
        int per = s.period;
        if ((f & 0x60) == 0) {
            int u;
            int b = f & 0xff;
            if ((b & 0x14) == 0x14) u = 0x2000;
            else if ((b & 0x12) == 0x12) u = 0x6000;
            else if ((b & 0x0a) == 0x0a) u = 0xa000;
            else if ((b & 0x0c) == 0x0c) u = 0xe000;
            else if (f & 0x204) u = 0;
            else if (f & 0x810) u = 0x4000;
            else if (f & 0x102) u = 0x8000;
            else if (f & 0x408) u = 0xc000;
            else if (f & 0x80) u = 0;
            else {
                u = amp;
                if (f & 1) {
                    shake_rng_ = shake_rng_ * 0x343fd + 0x269ec3;
                    u = (shake_rng_ >> 16) & 0x7fff;
                }
            }
            int opp = (u + 0x8000) & 0xffff;
            if (s.bx == 0 && s.by == 0) {
                s.ax = px(u), s.ay = py(u);
                s.bx = px(opp), s.by = py(opp);
                per = s.period / 2;
                s.toggle = 0;
            } else {
                s.ax = s.bx, s.ay = s.by;
                if (s.toggle) s.bx = px(opp), s.by = py(opp), s.toggle = 0;
                else s.bx = px(u), s.by = py(u), s.toggle = 1;
            }
        }
        s.countdown = per;
    }
    int x, y, c = s.countdown;
    if (f & 0x20) {
        int t = (c << 16) / s.period;
        x = -px(t), y = py(t);
    } else if (f & 0x40) {
        int t = (c << 16) / s.period;
        x = px(t), y = py(t);
    } else {
        int t = (c << 15) / s.period;
        int v = (T.cos[t & 0xffff] + 2) * 0x100, mag = v < 0 ? -(v >> 10) : (v >> 10);
        if (f & 0x100) x = -mag, y = 0;
        else if (f & 0x200) x = mag, y = 0;
        else if (f & 0x400) x = 0, y = -mag;
        else if (f & 0x800) x = 0, y = mag;
        else {
            int e = (((T.cos[t & 0xffff] + 4) * 0x80) >> 10) + 0x80;
            x = -tdiv((s.bx - s.ax) * e, 256) - s.ax;
            y = -tdiv((s.by - s.ay) * e, 256) - s.ay;
        }
    }
    int ox = tdiv(x * amp, 256), oy = tdiv(y * amp, 256);
    s.world_x = (f & 0x1000) ? ox : 0, s.world_y = (f & 0x1000) ? oy : 0;
    s.win_x = (f & 0x2000) ? ox : 0, s.win_y = (f & 0x2000) ? oy : 0;
}

// CWaveFade (ctor 0x498830, draw 0x498ad0): counter p 0 → 256 (modes 0, 3) or 256 → 0 (1, 2).
// Every pixel (x, y) of the screen, from the centre (X, Y) = (x - w/2, y - h/2), takes the
// picture's pixel moved back along its radius by sin(((r - p·1024) << frequency) & ~7) × 8 / 360)
// × amplitude: amplitude = 256 - p (modes 0, 2) or p (1, 3), shifted right by 9 - its argument.
// The pixel is darkened by p (black modes, as flag 0x10) or whitened by p (white modes, as 0x20);
// when the source falls outside the picture the screen keeps the pixel it had — the first frame
// is black (mode 0), white (1) or the screen before (2, 3).
// 0x0fc (0x47cf3f): with copies d, distance c, strength b (× 256 / 100) and pattern a ≤ 4, the
// picture is drawn, then for k = 1 … d and each direction (x, y) of the pattern's list (table
// 0x57d678, ten pairs per pattern, ended by -999) again moved by -(x, y) × (k · c / (d + 1)) with
// blit 0x80 at b - (k - 1) · b / (d + 1) (where the copy covers the screen). Then 0x0f6 (surface
// +0xa0, 0x510260, rows, same-size pictures): row y is the picture's row y stretched over
// x0 = -dx - a … W - dx + a (a = amplitude, the strip's margin), dx = (cos[(phase + 8 · frequency
// · y) & 0xffff] · a + 0x200) >> 10; the stretch blit (0x51e320) takes pixel i of the strip from
// source i × W / (W + 2a). 0x0f8 is that function's second wave (amplitude b = +0x3f0, frequency
// +0x428, phase +0x42c; 0x510700): row y shows the picture's row y - ((cos[(phase + 8 · frequency
// · y) & 0xffff] · b + 0x200) >> 10), nothing when that is outside it. The column waves (+0x3b0,
// +0x430) and the rows' random jitter (+0x470 / +0x48c) are not driven by any builtin マジこい！ calls.
void Game::screen_blend(int phase, const uint8_t* pic, uint8_t* dst, int n) {
    static const int patterns[5][10][2] = {
        {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}, {-999, -999}},
        {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {0, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}, {-999, -999}},
        {{0, -1}, {-1, 0}, {0, 1}, {1, 0}, {-999, -999}},
        {{-1, 0}, {1, 0}, {-999, -999}},
        {{0, -1}, {0, 1}, {-999, -999}},
    };
    const int w = ScreenWidth, h = std::min(ScreenHeight, n / ScreenWidth);
    std::vector<uint8_t> blurred;
    const uint8_t* src = pic;
    int pattern = view_.blur_pattern, b = static_cast<int>(view_.blur_strength.at(now_));
    int c = static_cast<int>(view_.blur_distance.at(now_)), count = static_cast<int>(view_.blur_copies.at(now_)) + 1;
    if (pattern >= 0 && pattern <= 4 && b != 0 && c != 0 && count > 1) {
        blurred.assign(pic, pic + static_cast<size_t>(w) * h * 4);
        for (int k = 1; k < count; ++k) {
            int step = k * c / count, v = b - (k - 1) * b / count;
            for (int j = 0; j < 10 && patterns[pattern][j][0] != -999; ++j) {
                int ox = -patterns[pattern][j][0] * step, oy = -patterns[pattern][j][1] * step;
                for (int y = std::max(0, oy); y < std::min(h, h + oy); ++y)
                    for (int x = std::max(0, ox); x < std::min(w, w + ox); ++x) {
                        const uint8_t* s = pic + (static_cast<size_t>(y - oy) * w + (x - ox)) * 4;
                        uint8_t* d = blurred.data() + (static_cast<size_t>(y) * w + x) * 4;
                        for (int ch = 0; ch < 3; ++ch) d[ch] = static_cast<uint8_t>(blit_blend(d[ch], s[ch], v));
                    }
            }
        }
        src = blurred.data();
    }
    const ExeTrig& T = exe_trig();
    int a = static_cast<int>(view_.wave_amp.at(now_)), freq = view_.wave_freq;
    int strip = w + 2 * std::max(0, a);
    int va = static_cast<int>(view_.vwave_amp.at(now_)), vfreq = view_.vwave_freq, vphase = view_.vwave_phase;
    // 0x47bf20 Stage 2 (1950-1957 → 0x510260): stretches dst vertically by ±va (H + 2*va) so rows never expose black bars.
    int vstrip = h + 2 * std::max(0, va);
    for (int y = 0; y < h; ++y) {
        int dx = a > 0 ? (T.cos[(phase + 8 * freq * y) & 0xffff] * a + 0x200) >> 10 : 0;
        int x0 = a > 0 ? -dx - a : 0;
        int base_sy = va > 0 ? static_cast<int>(static_cast<int64_t>(y + va) * h / vstrip) : y;
        int sy = va > 0 ? std::clamp(base_sy - ((T.cos[(vphase + 8 * vfreq * y) & 0xffff] * va + 0x200) >> 10), 0, h - 1) : y;
        uint8_t* out = dst + static_cast<size_t>(y) * w * 4;
        const uint8_t* row = src + static_cast<size_t>(sy) * w * 4;
        for (int x = 0; x < w; ++x) {
            int i = x - x0;
            uint8_t* o = out + x * 4;
            if (i < 0 || i >= strip) { o[0] = o[1] = o[2] = 0; o[3] = 255; continue; }
            const uint8_t* s = row + static_cast<size_t>(static_cast<int64_t>(i) * w / strip) * 4;
            o[0] = s[0]; o[1] = s[1]; o[2] = s[2]; o[3] = 255;
        }
    }
    // 0x102 (0x47d728-0x47d945): persistent feedback buffer when trail_alpha (+0x2d8) < 256.
    // Skipping at full speed ([0x57eee0] = skip speed + 1 = 9) reads the alpha as 256 (0x47c550).
    int ta = trail_off_for_skip() ? 256 : std::clamp(static_cast<int>(view_.trail_alpha.at(now_)), 0, 256);
    if (ta < 256) {
        const size_t bytes = static_cast<size_t>(w) * h * 4;
        if (trail_frame_.size() != bytes) {
            trail_frame_.assign(dst, dst + bytes);
        } else {
            int zoom = std::max(-24, static_cast<int>(view_.trail_zoom.at(now_)));
            int speed = std::min(0x1800, static_cast<int>(view_.trail_speed.at(now_)));
            int ang = view_.trail_angle & 0xffff;
            int dx = (T.cos[ang] * speed + 0x200) >> 10;
            int dy = (T.sin[ang] * speed + 0x200) >> 10;
            double scale = zoom != 0 ? (256.0 + zoom) / 256.0 : 1.0;
            std::vector<uint8_t> next(bytes);
            for (int y = 0; y < h; ++y) {
                int sy = static_cast<int>(std::floor((y - h / 2.0) / scale + h / 2.0)) - dy;
                for (int x = 0; x < w; ++x) {
                    int sx = static_cast<int>(std::floor((x - w / 2.0) / scale + w / 2.0)) - dx;
                    const uint8_t* cur = dst + (static_cast<size_t>(y) * w + x) * 4;
                    uint8_t* outp = next.data() + (static_cast<size_t>(y) * w + x) * 4;
                    if (sx >= 0 && sy >= 0 && sx < w && sy < h) {
                        const uint8_t* prev = trail_frame_.data() + (static_cast<size_t>(sy) * w + sx) * 4;
                        for (int ch = 0; ch < 3; ++ch)
                            outp[ch] = static_cast<uint8_t>(blit_blend(prev[ch], cur[ch], ta));
                    } else {
                        for (int ch = 0; ch < 3; ++ch)
                            outp[ch] = static_cast<uint8_t>(blit_blend(0, cur[ch], ta));
                    }
                    outp[3] = 255;
                }
            }
            trail_frame_.swap(next);
            std::copy(trail_frame_.begin(), trail_frame_.end(), dst);
        }
    }
}

void Game::wave_blend(int mode, int cut, int amp_arg, int freq, const uint8_t* pic, uint8_t* dst, int n) {
    const ExeTrig& T = exe_trig();
    const int w = ScreenWidth, h = ScreenHeight;
    if (profile().generation == Generation::Aozora) {
        // Aozora CWaveFade_Show_00432b10 (0x432b10): padded (w+64)x(h+64) black-bordered surface,
        // concentric radial ripple from (w/2, h/2) with black (modes 0/2) or white (modes 1/3) fade.
        bool white = (mode & 1) != 0;
        int s = (mode == 0 || mode == 3) ? cut : 256 - cut;
        int scale = (mode == 0 || mode == 2) ? (256 - s) : s;
        for (int y = 0; y < h; ++y) {
            double dy = y - h * 0.5;
            for (int x = 0; x < w; ++x) {
                int idx = y * w + x;
                if (idx >= n) break;
                double dx = x - w * 0.5;
                int dist = static_cast<int>(std::sqrt(dx * dx + dy * dy));
                int ang = static_cast<int>(std::atan2(-dy, dx) * 10430.380520449504 + 65536.0) & 0xffff;
                int phase = ((dist * 16) - s * 16) & 0x3ff;
                int disp = (T.sin[(phase << 6) & 0xffff] * scale) >> 8; // ±1024
                int ox = (T.cos[ang] * disp) >> 15;                    // ±32 px
                int oy = (T.sin[ang] * disp) >> 15;
                int sx = x + ox, sy = y - oy;
                uint8_t* out = dst + static_cast<size_t>(idx) * 4;
                if (sx < 0 || sy < 0 || sx >= w || sy >= h) {
                    int c = white ? s : 0;
                    out[0] = out[1] = out[2] = static_cast<uint8_t>(c);
                } else {
                    const uint8_t* src = pic + (static_cast<size_t>(sy) * w + sx) * 4;
                    for (int c = 0; c < 3; ++c)
                        out[c] = static_cast<uint8_t>(white ? blit_white(src[c], s) : blit_black(src[c], s));
                }
                out[3] = 255;
            }
        }
        return;
    }
    int id = transition_ ? transition_->id : 0;
    if (wave_for_ != id || static_cast<int>(wave_frame_.size()) != w * h * 4) {
        wave_for_ = id;
        wave_frame_.assign(static_cast<size_t>(w) * h * 4, 0);
        for (int i = 0; i < w * h; ++i) {
            uint8_t* f = &wave_frame_[static_cast<size_t>(i) * 4];
            if (mode == 1) f[0] = f[1] = f[2] = 255;
            else if (mode >= 2) std::copy(pic + i * 4, pic + i * 4 + 3, f);
            f[3] = 255;
        }
    }
    bool white = mode & 1;
    // 0x498ad0: the counter's value S is 0 -> 256 in modes 0 / 3 and 256 -> 0 in modes 1 / 2; it
    // sets the radius phase, the brightness and (256 - S black, S white) the amplitude.
    cut = mode == 1 || mode == 2 ? 256 - cut : cut;
    int scale = white ? cut : 256 - cut;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int32_t X = x - w / 2, Y = y - h / 2;
            int32_t r = T.distance(X, Y);
            int32_t a = T.direction(X, Y);
            uint32_t t = static_cast<uint32_t>(r - (cut << 10)) << freq;
            t = (t & 0xfffffff8u) * 8u;
            int32_t phase = static_cast<int32_t>(t) / 360;
            int32_t amp = (T.sin[phase & 0xffff] * scale) >> (9 - amp_arg);
            int32_t q = (a << 6) / 360;
            // a = 360° gives q = 65536: the exe then reads the next table in memory (sin is
            // followed by cos, cos by the angle table).
            int32_t cq = q < 65536 ? T.cos[q] : T.angle[q - 65536];
            int32_t sq = q < 65536 ? T.sin[q] : T.cos[q - 65536];
            int32_t ox = (static_cast<int32_t>((static_cast<int64_t>(cq) * amp) >> 10) + 0x200) >> 10;
            int32_t oy = (static_cast<int32_t>((static_cast<int64_t>(sq) * amp) >> 10) + 0x200) >> 10;
            int sx = x - ox, sy = y - oy;
            if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
            const uint8_t* s = pic + (sy * w + sx) * 4;
            uint8_t* f = &wave_frame_[(static_cast<size_t>(y) * w + x) * 4];
            for (int c = 0; c < 3; ++c)
                f[c] = static_cast<uint8_t>(white ? s[c] + (((255 - s[c]) * cut) >> 8) : (s[c] * cut) >> 8);
        }
    std::copy(wave_frame_.begin(), wave_frame_.begin() + std::min<size_t>(wave_frame_.size(), static_cast<size_t>(n) * 4), dst);
}

int Game::blend_aux(const Transition& t) {
    bool two = t.kind == SceneState::TransitionWave || t.kind == SceneState::TransitionScrollCross;
    int low = two ? (t.arg2 & 0xf) << 8 : (t.rule_flags << 8) | (t.rule_file & 0xff);
    return ExeBlend | (t.kind << 24) | (t.mode << 20) | ((t.dir & 0xf) << 16) | low;
}

void Game::add_picture(DrawList& list, int id, const Picture& p, float opacity, int aux, int cut, int second) {
    DrawItem& begin = list.add(DrawKind::GroupBegin);
    begin.texture = id;
    begin.flags = DrawWorld;
    begin.opacity = opacity;
    begin.aux = aux;
    begin.aux2 = cut;
    begin.length = second;
    int32_t base = static_cast<int32_t>(list.strings.size());
    list.strings += p.strings;
    for (DrawItem item : p.items) {
        if (item.kind == static_cast<int32_t>(DrawKind::Text)) item.texture += base;
        list.items.push_back(item);
    }
    list.add(DrawKind::GroupEnd).flags = DrawWorld;
}

void Game::draw_crossfade(DrawList& list, int old_id, const DrawList& old_pic, int new_id, const DrawList& new_pic, int cut) {
    add_picture(list, old_id, {old_pic.items, old_pic.strings}, 0, 0, 0, 0); // kept, not shown
    add_picture(list, new_id, {new_pic.items, new_pic.strings}, 1, ExeBlend | (SceneState::TransitionCross << 24),
                std::clamp(cut, 0, 256), old_id);
}

// --- Typewriter ---

void Game::apply_face_changes(int up_to) {
    Generation gen = profile().generation;
    if (gen != Generation::Parfait && gen != Generation::Aozora) return;
    const auto& changes = engine_.scene().message.face_changes;
    bool changed = false;
    // Parfait 0x425bf0(row, 0x14): 20 frames (333 ms); Aozora 0x42f5d0(row, 0x14): 12 frames (200 ms).
    int fade_ms = fast() ? 0 : (gen == Generation::Parfait ? 333 : 200);
    while (face_change_next_ < changes.size() && changes[face_change_next_].at <= up_to) {
        engine_.apply_stand_suffix(changes[face_change_next_].suffix, fade_ms);
        ++face_change_next_;
        changed = true;
    }
    if (changed) update_stands(false);
}

void Game::start_typing() {
    const MessageText& m = engine_.scene().message;
    typed_serial_ = engine_.scene().message_serial;
    typing_ = false;
    typing_forced_done_ = false;
    message_start_ = now_;
    face_change_next_ = 0;
    set_click_wait(false);
    bool read_at_once = settings_.option(Settings::ReadTextAtOnceRow) == 1 && engine_.scene().message_was_read;
    typing_read_at_once_ = read_at_once;
    if (profile().generation == Generation::Majikoi) {
        if (fast() || m.text.empty() || settings_.text_speed >= 32 || read_at_once) {
            shown_chars_ = static_cast<int>(m.text.size());
            typing_forced_done_ = true;
            apply_face_changes(shown_chars_);
            return;
        }
        char_times_ = m.schedule(settings_.text_speed, settings_.option(Settings::PunctuationWaitRow) == 0);
    } else {
        // Parfait 0x4267e0:161 & Aozora: text_speed == 32 still runs @m/@w/@p/@t/@f/@h; read_at_once skips @m/@w/@f but still stops at @p/@t.
        if (fast() || m.text.empty()) {
            shown_chars_ = static_cast<int>(m.text.size());
            typing_forced_done_ = true;
            apply_face_changes(shown_chars_);
            return;
        }
        int spd = read_at_once ? 32 : settings_.text_speed;
        bool punc = !read_at_once && settings_.option(Settings::PunctuationWaitRow) == 0;
        char_times_ = m.schedule(spd, punc, read_at_once);
        if (read_at_once && m.holds.empty()) {
            shown_chars_ = static_cast<int>(m.text.size());
            typing_forced_done_ = true;
            apply_face_changes(shown_chars_);
            return;
        }
    }
    shown_chars_ = m.shown_before;
    type_start_ = now_;
    typing_ = true;
    hold_next_ = 0;
    hold_since_ = -1;
    apply_face_changes(shown_chars_);
}

void Game::finish_typing(bool forced) {
    typing_ = false;
    if (forced) typing_forced_done_ = true;
    shown_chars_ = static_cast<int>(engine_.scene().message.text.size());
    apply_face_changes(shown_chars_);
    on_typing_done();
}

// The full text is on screen: decide whether to continue without a click.
void Game::on_typing_done() {
    if (waiting_ != WaitKind::Click) return;
    const SceneState& scene = engine_.scene();
    MessageEnd end = scene.message.end;
    set_click_wait(scene.window_visible && end == MessageEnd::Click);
    if (fast()) schedule(skip_interval_ms());
    else if (end == MessageEnd::AfterVoice) schedule(1); // the timer waits for the voice
    else if (auto_ || end == MessageEnd::Auto) {
        if (profile().generation != Generation::Majikoi)
            schedule(auto_wait_ms()); // Aozora 0x41a070 / Parfait 0x41a2b0: counter starts when last glyph appears
        else
            // The counter runs from the message's start, or from when auto mode was turned on.
            schedule(auto_wait_ms() - static_cast<int>(now_ - std::max(message_start_, auto_ ? auto_since_ : 0)));
    }
}

// 0x43a2e4: in auto mode (or a message that goes on by itself) a counter goes up once a frame
// while the window is open and the script waits, and the message moves on when it reaches
// (+0x1dc + 100) × (32 - auto speed) / 20 + 1, +0x1dc being 2 for each glyph typed (0x46b7c7).
int Game::auto_wait_ms() const {
    int glyphs = engine_.scene().message.new_glyphs();
    int frames = (2 * glyphs + 100) * (32 - std::clamp(settings_.auto_speed, 0, 32)) / 20 + 1;
    return frames * 1000 / 60;
}

// 0x43a373: skipping moves on when a frame counter reaches 9 - (skip speed + 1) (0x427255).
int Game::skip_interval_ms() const { return std::max(1, 8 - std::clamp(settings_.skip_speed, 0, 8)) * 1000 / 60; }

bool Game::waits_for_voice() const {
    MessageEnd end = const_cast<Engine&>(engine_).scene().message.end;
    return auto_ || end == MessageEnd::Auto || end == MessageEnd::AfterVoice;
}

void Game::set_click_wait(bool on) {
    click_wait_ = on;
}

// 0x45ee80, once a frame: while the game waits for a click on a finished message the icon fades
// in by 32/256 a frame and its animation (column 123, or 124 on a line read before) moves on a
// frame; otherwise it fades out on the frame it stopped at. Each animation keeps its own counter.
void Game::step_wait_icon() {
    if (click_wait_) {
        if (wait_icon_.alpha < 256) wait_icon_.alpha += 32;
        ++wait_icon_.ticks[engine_.scene().message_was_read ? 1 : 0];
    } else if (wait_icon_.alpha > 0) {
        wait_icon_.alpha -= 32;
    }
    // Parfait read mark (0x420475): +-32/frame when window is open and line was read.
    bool show_read = engine_.is_open() && engine_.scene().window_visible && engine_.scene().message_was_read;
    read_mark_alpha_ = std::clamp(read_mark_alpha_ + (show_read ? 32 : -32), 0, 256);
    // Parfait CFace 4-frame fade (0x4108d0): +64/frame on face change or window open.
    if (engine_.is_open() && profile().generation == Generation::Parfait) {
        AssetRef face = engine_.scene().window_visible ? engine_.face() : AssetRef{};
        std::string key = face.valid() ? (face.archive + "/" + face.file) : "";
        if (key != face_key_) {
            face_key_ = key;
            face_alpha_ = (key.empty() || fast()) ? 256 : 0;
        }
        if (!key.empty() && face_alpha_ < 256)
            face_alpha_ = fast() ? 256 : std::min(256, face_alpha_ + 64);
    }
}

void Game::draw_interface_anim(DrawList& list, int anim, int64_t ticks, double x, double y, double opacity) {
    const SpmAnimation* a = engine_.spm_animation(InterfaceSpm, anim);
    int frame = a ? a->frame_at(ticks, true) : -1;
    if (frame >= 0) draw_frame(list, frame, x, y, opacity);
}

// A hold let go: the typing clock moves on by the time held, so the rest keeps its spacing.
void Game::release_hold() {
    if (hold_since_ < 0) return;
    type_start_ += now_ - hold_since_;
    hold_since_ = -1;
    ++hold_next_;
}

void Game::advance() {
    if (typing_ && hold_since_ >= 0 && hold_next_ < engine_.scene().message.holds.size()) {
        // Parfait 0x426fc0 (0x427002..0x42703b): clicking during voiced @tNNNN seeks voice to NNNN*10 ms
        // and releases only this hold instead of dumping the rest of the message.
        if (hold_voice_) {
            if (profile().generation != Generation::Majikoi) {
                int target_ms = engine_.scene().message.holds[hold_next_].voice_ms;
                if (target_ms >= 0 && audio_.is_playing("voice") && audio_.position_ms("voice") < target_ms)
                    audio_.seek_ms("voice", target_ms);
                release_hold();
                return;
            }
        } else {
            release_hold(); // a click goes on past @p (or @t with no voice)
            return;
        }
    }
    if (typing_ && hold_since_ < 0 && hold_next_ < engine_.scene().message.holds.size()) {
        // A click while typing shows the text up to the next @p / @t, which then holds.
        const auto& h = engine_.scene().message.holds[hold_next_];
        int at = std::min(h.at, static_cast<int>(char_times_.size()));
        shown_chars_ = at;
        type_start_ = now_ - (at < static_cast<int>(char_times_.size()) ? char_times_[at] : 0);
        hold_since_ = now_;
        hold_voice_ = h.voice_ms >= 0 && audio_.is_playing("voice");
        return;
    }
    if (typing_) {
        finish_typing(true); // the first click completes the text, the next one advances
        return;
    }
    // 0x43a43c: going on from a line stops its voice only with row 160 (ボイスをクリックで止める) on
    // ([0x632914]); it fades out over 12 frames (CVoice 0x4250f0), at once when fast-forwarding.
    if (waiting_ == WaitKind::Click && settings_.option(160) != 0) {
        Json stop = Json::object();
        stop["Op"] = "stop";
        stop["Channel"] = "voice";
        stop["FadeMs"] = (fast() || profile().generation == Generation::Aozora) ? 0 : 200; // Aozora 0x41a070:1788 CVoice::Kill = 0 ms
        request(stop);
    }
    // A click closes Aozora's notice box (CMessageBox +0x14, 0x424330) as it goes on.
    if (waiting_ == WaitKind::Click && engine_.is_open()) engine_.scene().info_box.clear();
    if (waiting_ == WaitKind::Click && profile().generation == Generation::Aozora) {
        auto it = settings_.options.find(0x10870);
        if (it != settings_.options.end() && it->second != 0) click_fast_ = true; // Aozora 0x41a070:1794
    }
    if (waiting_ == WaitKind::Click || (waiting_ == WaitKind::Time && wait_skip_mode_ == 0)) continue_vm();
}

// 0x43a090 (+0x104 / +0x108): every frame the left button is down (0x57ef03 & 5) over the screen
// while a message window is up (not the plain CG window with row 151 on) and the pointer is not
// on a bar button, or pad A is held (0x57ef0c & 0x100), a counter goes up; anything else resets
// it. From 61 frames on, the click wait goes on by itself every frame (the text is completed on
// one frame, the next line comes on the next, 0x469c00).
void Game::step_hold() {
    if (profile().generation != Generation::Majikoi) return; // Aozora 0x41a070 / Parfait: no 61-frame left/A hold
    const SceneState& scene = engine_.scene();
    bool plain = settings_.option(Settings::SimpleCgWindowRow) == 1 && scene.window_plain;
    bool inside = pointer_x_ >= 0 && pointer_y_ >= 0 && pointer_x_ < ScreenWidth && pointer_y_ < ScreenHeight;
    bool mouse = left_held_ && scene.window_visible && !plain && inside && bar_hover_ < 0 && system_hover_ < 0;
    hold_frames_ = (mouse || key_a_held_) ? hold_frames_ + 1 : 0;
    if (hold_frames_ < 61 || !in_story() || screen_ || backlog_open_ || confirm_ || editing()) return;
    if (typing_ || waiting_ == WaitKind::Click) advance();
}

void Game::step(int dt_ms) {
    if (exiting_) {
        now_ += std::max(0, dt_ms);
        if (exit_frame_ < 0) exit_frame_ = now_ * 60 / 1000;
        for (int64_t f = now_ * 60 / 1000; exit_frame_ < f; ++exit_frame_) {
            if (exit_step_ > 0) exit_c_ += exit_step_--;
        }
        if (exit_step_ <= 0 && !audio_.is_playing("sysvoice")) finish_exit();
        return;
    }
    if (panic_mode_ && engine_.is_open() && profile().generation != Generation::Majikoi) {
        // Aozora 0x411e00:1098 / Parfait 0x411810:360: Panic Mode freezes the entire game loop and only steps the 64-frame caret blink.
        panic_blink_ms_ += std::max(0, dt_ms);
        while (panic_blink_ms_ >= 16) {
            panic_blink_ms_ -= 16;
            panic_blink_ = (panic_blink_ + 1) & 0x3f;
        }
        return;
    }
    now_ += std::max(0, dt_ms);
    bool ao_fx_paused = engine_.is_open() && profile().generation == Generation::Aozora &&
                        (screen_ || backlog_open_ || confirm_); // Aozora 0x410af0:289 (0x1c030b0)
    poll_support_check();
    for (auto& [id, v] : stand_views_) {
        advance_wave(v);
        step_afterimages(id, v);
        step_queue(v);
    }
    for (auto& [id, v] : layer_views_) {
        advance_wave(v);
        step_queue(v);
    }
    for (auto& [id, v] : dying_layers_) {
        advance_wave(v);
        step_queue(v);
    }
    for (auto& [id, v] : dying_stands_) {
        advance_wave(v);
        step_queue(v);
    }
    drop_dead_layers();
    drop_left_stands();
    // 0x0f6's and 0x0f8's phases move by speed << 6 every frame (0x4277d1, 0x42785b), wrapping
    // at a full turn.
    int wave_shift = (profile().generation == Generation::Parfait) ? 3 : 6;
    for (int64_t frame = now_ * 60 / 1000; view_.wave_frame < frame; ++view_.wave_frame) {
        if (ao_fx_paused) continue;
        view_.wave_phase += static_cast<int>(view_.wave_speed.at(view_.wave_frame * 1000 / 60)) << wave_shift;
        while (view_.wave_phase >= 0x10000) view_.wave_phase -= 0x10000;
        while (view_.wave_phase < 0) view_.wave_phase += 0x10000;
        view_.vwave_phase += static_cast<int>(view_.vwave_speed.at(view_.wave_frame * 1000 / 60)) << 6;
        while (view_.vwave_phase >= 0x10000) view_.vwave_phase -= 0x10000;
    }
    // The screen shake moves on a frame at a time (0x427310).
    if (shake_frame_ < 0) shake_frame_ = now_ * 60 / 1000;
    for (int64_t frame = now_ * 60 / 1000; shake_frame_ < frame; ++shake_frame_) {
        step_shake();
        if (profile().generation == Generation::Aozora) {
            if (ao_fx_paused) {
                exe_shake_.world_x = exe_shake_.world_y = exe_shake_.win_x = exe_shake_.win_y = 0;
            } else {
                step_aozora_shake();
                if (!engine_.scene().sprites_paused) step_particles();
            }
        } else if (profile().generation == Generation::Parfait) {
            step_aozora_shake(); // Parfait.exe CMain_Sub_00412b90 (0x040..0x042)
            step_parfait_effects();
        }
        step_hold();
        for (auto& [id, v] : stand_views_) {
            step_sprite_shake(v.sshake);
            if (v.motion && (++v.motion_frame >= (v.motion == 6 ? 16 : 20) || fast())) v.motion = 0;
        }
        for (auto& [id, v] : layer_views_) step_sprite_shake(v.sshake);
        if (engine_.scene().screen.radial_line_serial != radial_.serial) {
            radial_.serial = engine_.scene().screen.radial_line_serial;
            start_radial(engine_.scene().screen.radial_line_args);
        }
        step_radial();
        if (engine_.scene().screen.speed_line_serial != speed_.serial) {
            speed_.serial = engine_.scene().screen.speed_line_serial;
            start_speed(engine_.scene().screen.speed_line_args);
        }
        step_speed();
        for (auto* views : {&stand_views_, &layer_views_})
            for (auto& [id, v] : *views) { // the depth counter (0x4771e0)
                if (!v.depth_set) v.depth.set(v.layer.depth), v.depth_set = true;
                else if (v.depth.to != v.layer.depth) {
                    if (!fast() && v.layer.depth_ms > 0) v.depth.go(v.layer.depth, now_, v.layer.depth_ms, v.layer.depth_easing);
                    else v.depth.set(v.layer.depth);
                }
            }
        step_duck();
        for (auto& [row, b] : bar_exe_buttons_) b.step();
        bool paused = engine_.is_open() && engine_.scene().sprites_paused; // Aozora 0x04b
        if (!paused) {
            for (auto& [id, v] : layer_views_) ++v.anim_ticks;
            for (auto& [id, v] : dying_layers_) ++v.anim_ticks;
        }
        // Aozora sprites add their drift, speed and spin every frame (0x42a090).
        for (auto* views : {&layer_views_})
            for (auto& [id, v] : *views) {
                if (paused) break;
                if (v.bounce_serial != v.layer.bounce_serial) v.bounce_serial = v.layer.bounce_serial, v.bounce_frame = 0;
                ++v.bounce_frame;
                double dx = v.drift_x.at(now_), dy = v.drift_y.at(now_), sp = v.speed.at(now_);
                if (sp != 0) {
                    double a = v.direction.at(now_) * 6.28318 / 65536.0;
                    dx += std::trunc(std::cos(a) * 65536.0) * sp / 65536.0;
                    dy += std::trunc(std::sin(a) * 65536.0) * sp / 65536.0;
                }
                v.moved_x += dx, v.moved_y += dy, v.turned += v.spin.at(now_);
            }
    }
    if (!engine_.is_open()) return;
    if (bool open = engine_.scene().window_visible; open != window_open_) {
        window_open_ = open;
        // 16 frames at the default speed; skipping finishes it at once (0x468b01 → 0x41de40).
        int frames = std::max(1, 32 - settings_.effect_speed(Settings::WindowEffectRow));
        // Aozora / Parfait: 12 frames whose steps fall 12..1 out of 78 (Aozora 0x424850 /
        // 0x4246d0 / 0x424770; Parfait's window ctor 0x41ff86 the same), decelerating both ways.
        bool aozora = profile().generation == Generation::Aozora || profile().generation == Generation::Parfait;
        if (aozora) frames = 12;
        window_fade_.set(open ? 0 : 1);
        window_fade_.go(open ? 1 : 0, now_, fast() ? 0 : frames * 1000 / 60, aozora ? 2 : 0);
    }
    if (bar_frame_ < 0) bar_frame_ = now_ * 60 / 1000;
    for (int64_t frame = now_ * 60 / 1000; bar_frame_ < frame; ++bar_frame_) {
        bool ao = profile().generation == Generation::Aozora;
        bool legacy = profile().generation != Generation::Majikoi;
        // Aozora DAT_00a86894 / Parfait DAT_00e9a6d0: MenuEffect OFF / 瞬間表示 snaps bars instantaneously.
        bool instant_menu = legacy && settings_.effect_speed(95) >= 32;
        if (ao) {
            // Aozora CControlBar::Update (0x409b50): re-evaluate every frame (does not require window_visible).
            bool over = pointer_x_ >= control_bar_x() && pointer_y_ >= ScreenHeight - bar_height() && pointer_y_ < ScreenHeight;
            bool allow_ctrl = in_story() && !window_hidden_ && !auto_ && !skip_ && !system_bar_ && !screen_ && !backlog_open_ && !confirm_;
            if (!allow_ctrl) control_bar_ = false;
            else if (bar_pinned_) control_bar_ = true;
            else if (mouse_used_) control_bar_ = over;
        }
        if (instant_menu) {
            control_slide_ = control_bar_ ? BarFrames() : 0;
            system_slide_ = system_bar_ ? BarFrames() : 0;
        } else {
            control_slide_ = std::clamp(control_slide_ + (control_bar_ ? 1 : -1), 0, BarFrames());
            system_slide_ = std::clamp(system_slide_ + (system_bar_ ? 1 : -1), 0, BarFrames());
        }
        // [0x57eecb], the mouse in use: set by any pointer use, cleared by a key or after 0x80
        // frames without one (0x427076).
        if (mouse_used_ && ++mouse_idle_ >= 0x80) mouse_used_ = false;
        step_mode_bar_state();
        if (instant_menu) mode_slide_ = mode_bar_shown_ ? BarFrames() : 0;
        else mode_slide_ = std::clamp(mode_slide_ + (mode_bar_shown_ ? 1 : -1), 0, BarFrames());
        if (profile().generation != Generation::Majikoi)
            aozora_bar_step(*this, {bar_hover_ >= 0 ? bar_hover_ + 1 : -1, system_hover_ >= 0 ? 25 + system_hover_ : -1, aozora_mode_hover_});
        // The save bar opens while the pointer is in the screen's right column 42 (30) px and
        // closes otherwise unless pinned; it is closed while a system screen is open (0x482760).
        // Aozora 0x426d20:487-490: pointer trigger requires mouse_used_ (keeps current state when !mouse_used_).
        bool save_bar = save_bar_allowed() &&
                        (save_bar_pinned_ ||
                         (ao ? (mouse_used_ ? (pointer_x_ >= ScreenWidth - profile().number(42, 30)) : (save_bar_slide_ > 0))
                             : (pointer_x_ >= ScreenWidth - profile().number(42, 30))));
        if (instant_menu) save_bar_slide_ = save_bar ? SaveBarFrames() : 0;
        else save_bar_slide_ = std::clamp(save_bar_slide_ + (save_bar ? 1 : -1), 0, SaveBarFrames());
        for (auto& b : save_bar_buttons_) b.step();
        step_help_chips();
    }
    if (auto_ || skip_) mode_bar_skip_ = skip_;
    if (wait_icon_.frame < 0) wait_icon_.frame = now_ * 60 / 1000;
    for (int64_t frame = now_ * 60 / 1000; wait_icon_.frame < frame; ++wait_icon_.frame) step_wait_icon();
    if (backlog_frame_ < 0) backlog_frame_ = now_ * 60 / 1000;
    for (int64_t frame = now_ * 60 / 1000; backlog_frame_ < frame; ++backlog_frame_) step_backlog();
    if (choice_frame_ < 0) choice_frame_ = now_ * 60 / 1000;
    for (int64_t frame = now_ * 60 / 1000; choice_frame_ < frame; ++choice_frame_) step_choices();
    if (confirm_frame_ < 0) confirm_frame_ = now_ * 60 / 1000;
    for (int64_t frame = now_ * 60 / 1000; confirm_frame_ < frame; ++confirm_frame_) step_confirm();
    if (bgm_toast_frame_ < 0) bgm_toast_frame_ = now_ * 60 / 1000;
    for (int64_t frame = now_ * 60 / 1000; bgm_toast_frame_ < frame; ++bgm_toast_frame_) {
        step_bgm_toast();
        bool day_on = true;
        if (profile().generation == Generation::Parfait) {
            auto it = settings_.options.find(0x40000 + 0xa6a4); // Parfait Config 0xb4/0xb5: DayWindow ON/OFF
            if (it != settings_.options.end() && it->second == 0) day_on = false;
        } else if (profile().generation == Generation::Aozora) {
            auto it = settings_.options.find(0x10864); // Aozora CDayWindow 0x40a6f0: DAT_00a86864
            if (it != settings_.options.end() && it->second == 0) day_on = false;
        }
        bool show_day = day_on && engine_.scene().day_window_visible && in_story() && !window_hidden_;
        bool instant_day = profile().generation == Generation::Aozora && settings_.effect_speed(Settings::WindowEffectRow) >= 32; // DAT_00a86890
        if (instant_day) day_window_alpha_ = show_day ? 256 : 0;
        else {
            if (show_day && day_window_alpha_ == 0 && fast()) day_window_alpha_ = 256; // made while skipping: state 1, no fade (0x45c000)
            day_window_alpha_ = std::clamp(day_window_alpha_ + (show_day ? 32 : -32), 0, 256);
        }
    }
    if (engine_.scene().info_message_serial != info_message_serial_) {
        info_message_serial_ = engine_.scene().info_message_serial;
        if (!engine_.scene().info_message.empty())
            info(engine_.scene().info_message, false, engine_.scene().info_message_color != 0);
    }
    if (cursor_frame_ < 0) cursor_frame_ = now_ * 60 / 1000;
    for (int64_t frame = now_ * 60 / 1000; cursor_frame_ < frame; ++cursor_frame_) step_cursor();
    if (line_fx_frame_ < 0) line_fx_frame_ = now_ * 60 / 1000;
    for (int64_t frame = now_ * 60 / 1000; line_fx_frame_ < frame; ++line_fx_frame_) ++line_fx_ticks_;
    closing_screens_.erase(std::remove_if(closing_screens_.begin(), closing_screens_.end(),
                                          [](const std::unique_ptr<GameScreen>& s) { return s->closed(); }),
                           closing_screens_.end());
    update_movie();

    if (typing_) {
        // Aozora 0x403f90 (CChar_004038a0) / Parfait 0x406010 (CChar_IsAnyStandBusy 0x4063c0):
        // Parfait checks on every glyph while typing and waits ONLY on opacity/ghost fades (states 0,2,3,4),
        // never on MoveStand (state 5).
        if (profile().generation == Generation::Parfait && !fast()) {
            bool stand_busy = !ghosts_.empty();
            for (const auto& [id, v] : stand_views_)
                if (!v.opacity.done(now_)) { stand_busy = true; break; }
            if (stand_busy) {
                type_start_ += std::max(0, dt_ms);
                goto typing_done_check;
            }
        } else if (profile().generation == Generation::Aozora && shown_chars_ == engine_.scene().message.shown_before && !fast()) {
            bool stand_busy = !ghosts_.empty();
            for (const auto& [id, v] : stand_views_)
                if (!v.opacity.done(now_) || !v.x.done(now_) || !v.y.done(now_)) { stand_busy = true; break; }
            if (stand_busy) {
                type_start_ += std::max(0, dt_ms);
                goto typing_done_check;
            }
        }
        // @p / @t (MessageText::holds): the text stops before the hold's character until
        // a click (advance), voice position (@t), or auto-mode segment wait (Parfait 0x41a2b0:1630).
        const auto& holds = engine_.scene().message.holds;
        if (hold_since_ >= 0 && hold_next_ < holds.size()) {
            const auto& h = holds[hold_next_];
            int pos = audio_.position_ms("voice");
            if (h.voice_ms >= 0 && hold_voice_ && (pos < 0 || pos >= h.voice_ms)) {
                release_hold();
            } else if (!hold_voice_ && (auto_ || engine_.scene().message.end == MessageEnd::Auto)) {
                const auto& txt = engine_.scene().message.text;
                int prev = hold_next_ > 0 ? holds[hold_next_ - 1].at : engine_.scene().message.shown_before;
                int seg_glyphs = 0;
                for (int k = prev; k < h.at && k < static_cast<int>(txt.size()); ++k)
                    if (txt[k] != U'\n') ++seg_glyphs;
                int seg_ms = ((2 * seg_glyphs + 100) * (32 - std::clamp(settings_.auto_speed, 0, 32)) / 20 + 1) * 1000 / 60;
                if (now_ - hold_since_ >= seg_ms && !audio_.is_playing("voice")) release_hold();
            }
        }
        int64_t elapsed = now_ - type_start_;
        int n = shown_chars_;
        int limit = hold_next_ < holds.size() ? holds[hold_next_].at : static_cast<int>(char_times_.size());
        while (n < limit && n < static_cast<int>(char_times_.size()) && char_times_[n] <= elapsed) ++n;
        if (hold_since_ < 0 && hold_next_ < holds.size() && n >= limit && (limit >= static_cast<int>(char_times_.size()) || char_times_[limit] <= elapsed)) {
            hold_since_ = now_; // reached: wait flag 8, or 0x40 with a voice playing
            hold_voice_ = holds[hold_next_].voice_ms >= 0 && audio_.is_playing("voice");
        }
        if (hold_since_ >= 0) n = std::min(n, limit);
        shown_chars_ = n;
        apply_face_changes(shown_chars_);
        if (hold_since_ >= 0) n = -1; // not done while held
        if (n >= static_cast<int>(char_times_.size())) finish_typing();
    }
typing_done_check:
    if (waiting_ == WaitKind::BgmPos && !screen_) {
        if (fast() || !audio_.is_playing("bgm") || (bgm_wait_target_ > 0 && audio_.position_ms("bgm") >= bgm_wait_target_)) {
            timer_at_ = -1;
            continue_vm();
        }
    }
    if (timer_at_ >= 0 && now_ >= timer_at_ && !screen_) {
        timer_at_ = -1;
        // Aozora 0x41a070:1767: Auto waits on voice only when the current line actually has a voice (+0xe4); poll every frame (16 ms).
        bool has_cur_voice = (profile().generation == Generation::Majikoi) || !engine_.scene().message.voice.empty();
        if (waiting_ == WaitKind::Click && waits_for_voice() && !fast() && has_cur_voice && audio_.is_playing("voice"))
            schedule(profile().generation == Generation::Majikoi ? 250 : 16);
        else if (waiting_ == WaitKind::Time || waiting_ == WaitKind::Click || waiting_ == WaitKind::BgmPos) {
            if (waiting_ == WaitKind::Click) audio_.stop("voice", 0);
            continue_vm();
        }
        else if (waiting_ == WaitKind::Movie && !movie_ && !movie_loading_.valid()) continue_vm(); // no movie to show
        else if (waiting_ == WaitKind::Choice && !choices_ready()) {
            schedule(1); // the timer runs from the menu's making but is tested only once every item shows (0x463fb0)
        } else if (waiting_ == WaitKind::Choice) { // a timed choice ran out: -2 (0x4640a4), the items fade out
            close_choices();
            engine_.vm().resume(-2);
            continue_vm();
        }
    }
    ghosts_.erase(std::remove_if(ghosts_.begin(), ghosts_.end(), [&](const Ghost& g) { return g.opacity.done(now_); }),
                  ghosts_.end());
    if (transition_ && now_ >= transition_->start + transition_->ms) transition_.reset();
}

// --- Modes ---

void Game::toggle_auto() {
    auto_ = !auto_;
    skip_ = false;
    auto_since_ = now_;
    if (auto_ && waiting_ == WaitKind::Click && !typing_) schedule(auto_wait_ms()); // the counter starts at 0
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

void Game::hide_message_window() {
    if (!engine_.scene().window_visible) return;
    window_hidden_ = !window_hidden_;
}

// Right-click / wheel / B / C / CTRL / SHIFT, as assigned on the KEY page (rows 176-199).
// 0x0ab's function (see SceneState::button_function), run at once; what it changes shows at once.
void Game::button_callback(int code, int layer) {
    int function = engine_.scene().button_function;
    if (function < 0) return;
    engine_.vm().run_callback(function, {code, layer});
    present();
}

// The pointer moving over the 0x0ab buttons: the one it left gets 1, the one it entered 0 (each
// button's hover change, 0x47fc40).
void Game::hover_button(int id) {
    if (id == hovered_button_) return;
    int old = hovered_button_;
    hovered_button_ = id;
    // CSelectButtonManager (Majikoi 0x4625b7 / Aozora 0x42ca10): pointer on another button plays SystemSE_Cursor (0).
    if (id >= 0 && profile().generation != Generation::Parfait) play_system_se(0);
    if (old >= 0) button_callback(1, old);
    if (id >= 0) button_callback(0, id);
}

void Game::run_input_function(int row, bool released) {
    auto function = settings_.function(row);
    bool legacy = profile().generation != Generation::Majikoi;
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
        if (row == Settings::RightClickRow && !legacy) { // Aozora 0x415350 / Parfait 0x411c90: action 1 hides window
            system_bar_ = !system_bar_;
            if (system_bar_) control_bar_ = false;
        } else {
            hide_message_window();
        }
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
        toggle_skip();
        break;
    }
}

// --- Saves ---

void Game::save_slot(int slot) {
    if (!can_save()) {
        status("Can only save while waiting for a click or a choice");
        return;
    }
    bool ok = engine_.save_to(slot, waiting_ == WaitKind::Choice,
                              profile().generation == Generation::Aozora ? &choice_points_ : nullptr);
    if (ok) {
        Json t = Json::object();
        t["Op"] = "thumbnail";
        t["Path"] = thumbnail_path(slot);
        request(t);
        if (profile().generation != Generation::Majikoi && slot > 0) {
            play_system_se(5); // Parfait 0x411c90:858 / Aozora: SystemSE_Save
            info(std::to_string(slot) + "番にセーブしました");
            if (profile().generation == Generation::Aozora && slot <= 99) {
                settings_.options[0x10918] = slot - 1; // Aozora DAT_00a86918 (0x410f90:903): last manual save slot
                save_settings();
            }
        }
    }
    status(ok ? (slot == 0 ? "Quick saved" : "Saved to slot " + std::to_string(slot)) : "Save failed");
}

// An autosave (0x4540f0): the autosaves move one row down (files 100-118 to 101-119, the last
// one dropped: DeleteFileA / MoveFileA from slot 118 down to 100), the state is written to the
// first (0x450a80 with 99, the exe's slots being one less than its file numbers) and the info line
// says オートセーブしました.
void Game::edit_text(double x, double y, double w, double h, const std::string& text, int max_bytes,
                     std::function<void(bool, const std::string&)> done) {
    edit_done_ = std::move(done);
    Json j = Json::object();
    j["Op"] = "edit";
    j["X"] = x, j["Y"] = y, j["W"] = w, j["H"] = h;
    j["Text"] = text;
    j["MaxBytes"] = max_bytes;
    request(j);
}

uint32_t Game::char_font_colour(int char_id, uint32_t fallback) const {
    if (char_id < 0) return fallback;
    if (!font_colors_loaded_) {
        font_colors_ = engine_.font_colors();
        font_colors_loaded_ = true;
    }
    auto it = char_color_groups_.find(char_id);
    int group = it != char_color_groups_.end() ? it->second : (char_color_groups_[char_id] = engine_.char_color_group(char_id));
    if (group < 0 || group >= static_cast<int>(font_colors_.size())) return fallback;
    int base = 200 + 4 * group;
    auto ch = [&](int k, int def) {
        auto s = settings_.sliders.find(base + k);
        int v = s != settings_.sliders.end() ? static_cast<int>(std::lround(s->second * 16)) : def;
        return static_cast<uint32_t>(std::clamp(v * 16, 0, 255));
    };
    const auto& fc = font_colors_[group];
    uint32_t rgb = ch(0, fc.r) << 16 | ch(1, fc.g) << 8 | ch(2, fc.b);
    return rgb == 0 ? 1 : rgb; // 0x408cd0: an all-zero colour gets blue 1

}

// 0x467dbd: [0x632990] (row 137: 文字のグラデーション, 0 none, 1 weak, 2 medium default, 3 strong)
// shifts each channel of the character's FontColor by (top_delta, bottom_delta): table
// {0,0, 0,-0x80, 0x40,-0x40, 0x80,0}; the top is capped at 255, the bottom floored at 0.
void Game::apply_text_gradient(TextStyle& s, uint32_t rgb) const {
    int mode = std::clamp(settings_.option(137), 0, 3);
    static const int top_d[4] = {0, 0, 0x40, 0x80};
    static const int bot_d[4] = {0, -0x80, -0x40, 0};
    auto shift = [&](int d) {
        int r = std::clamp(static_cast<int>((rgb >> 16) & 0xff) + d, 0, 255);
        int g = std::clamp(static_cast<int>((rgb >> 8) & 0xff) + d, 0, 255);
        int b = std::clamp(static_cast<int>(rgb & 0xff) + d, 0, 255);
        return 0xFF000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
    };
    s.top = shift(top_d[mode]);
    s.bottom = shift(bot_d[mode]);
    s.gradient = mode != 0;
}

void Game::cycle_font(int d) {
    if (fonts_.empty()) return;
    std::string now = settings_.font.empty() ? profile().text(13, "ＭＳ ゴシック") : settings_.font;
    auto at = std::find(fonts_.begin(), fonts_.end(), now);
    int n = static_cast<int>(fonts_.size());
    int i = at == fonts_.end() ? 0 : static_cast<int>((at - fonts_.begin() + d + n) % n);
    settings_.font = fonts_[i];
    Json f = Json::object();
    f["Op"] = "font";
    f["Name"] = settings_.font;
    request(f);
}

void Game::autosave() {
    namespace fs = std::filesystem;
    std::error_code ec;
    // Parfait (0x41e9d0) & Aozora (0x423190) keep 10 autosaves, files 100-109 (9 moves); Majikoi keeps 20.
    int last = profile().generation == Generation::Majikoi ? 119 : 109;
    for (int s = last - 1; s >= 100; --s) {
        engine_.delete_save(s + 1);
        engine_.swap_saves(s, s + 1);
        fs::remove(fs::u8path(thumbnail_path(s + 1)), ec);
        if (fs::exists(fs::u8path(thumbnail_path(s)), ec)) fs::rename(fs::u8path(thumbnail_path(s)), fs::u8path(thumbnail_path(s + 1)), ec);
    }
    if (engine_.save_to(100, waiting_ == WaitKind::Choice)) {
        Json t = Json::object();
        t["Op"] = "thumbnail";
        t["Path"] = thumbnail_path(100);
        request(t);
        info("オートセーブしました");
    }
}

// The save list's move and delete: the save and its thumbnail together.
void Game::swap_slots(int a, int b) {
    engine_.swap_saves(a, b);
    std::error_code ec;
    namespace fs = std::filesystem;
    fs::path ta = fs::u8path(thumbnail_path(a)), tb = fs::u8path(thumbnail_path(b)), tmp = fs::u8path(thumbnail_path(a) + ".swap");
    bool has_a = fs::exists(ta, ec), has_b = fs::exists(tb, ec);
    if (has_a) fs::rename(ta, tmp, ec);
    if (has_b) fs::rename(tb, ta, ec);
    if (has_a) fs::rename(tmp, tb, ec);
}

void Game::delete_slot(int slot) {
    engine_.delete_save(slot);
    std::error_code ec;
    std::filesystem::remove(std::filesystem::u8path(thumbnail_path(slot)), ec);
}

void Game::load_slot(int slot) {
    if (!engine_.is_open()) return;
    timer_at_ = -1;
    typing_ = false;
    if (!engine_.load_from(slot, profile().generation == Generation::Aozora ? &choice_points_ : nullptr)) {
        status(slot == 0 ? "No quick save" : "Slot " + std::to_string(slot) + " is empty or unreadable");
        return;
    }
    show_restored(!engine_.scene().choices.empty());
    if (profile().generation != Generation::Majikoi && slot > 0) {
        info(slot >= 100 ? ("AUTO " + std::to_string(slot - 99) + "番をロードしました")
                         : (std::to_string(slot) + "番をロードしました"));
    }
    status(slot == 0 ? "Quick loaded" : "Loaded slot " + std::to_string(slot));
}

// Redraws everything after the engine state was replaced (load, previous choice).
void Game::show_restored(bool at_choice) {
    timer_at_ = -1;
    typing_ = false;
    backlog_open_ = false;
    backlog_shown_ = false;
    backlog_.clear();
    backdrop_ = 0;
    system_bar_ = false;
    window_hidden_ = false;
    stand_views_.clear();
    layer_views_.clear();
    dying_layers_.clear();
    dying_stands_.clear();
    ghosts_.clear();
    trail_frame_.clear();
    transition_.reset();
    hovered_button_ = -1;
    screen_.reset();
    closing_screens_.clear();
    typed_serial_ = -1;
    // 0x452068: a load starts the saved shake again, endless at its saved amplitude (0 for a shake
    // that was dying away, which then shows nothing).
    exe_shake_ = ExeShake{};
    ao_shake_ = AozoraShake{};
    {
        const SceneState& sc = engine_.scene();
        if (sc.shake_flags != 0) {
            if (profile().generation != Generation::Majikoi) {
                if (sc.shake_amp > 0) ao_shake_ = AozoraShake{sc.shake_amp, 0, 0, sc.shake_flags}; // Aozora 0x423570:8657
            } else {
                start_exe_shake(sc.shake_flags, 0, sc.shake_amp, sc.shake_period);
            }
        }
    }
    if (engine_.scene().in_select_map && !engine_.scene().parfait_map_slots.empty()) {
        waiting_ = WaitKind::SystemMenu;
        present();
        screen_ = make_parfait_select_map_screen(*this, engine_.scene().choices, engine_.scene().menu_arg != 0,
                                                 [this](int val) { continue_vm(val); });
        return;
    }
    waiting_ = at_choice ? WaitKind::Choice : WaitKind::Click;
    present();
    if (at_choice) show_choices();
    else if (!typing_) on_typing_done();
}

void Game::go_to_previous_choice() {
    if (choice_points_.empty()) return;
    if (waiting_ == WaitKind::Choice && choice_points_.size() > 1) choice_points_.pop_back();
    Json target = choice_points_.back();
    if (engine_.restore(target)) show_restored(target["AtChoice"].as_bool());
}

void Game::play_voice(const std::string& voice) {
    Json ref = engine_.voice_file(voice);
    if (ref.is_null()) return;
    Json j = ref;
    j["Op"] = "play";
    j["Channel"] = "voice";
    double scale = (profile().generation == Generation::Parfait && voice == last_voice_)
        ? (std::clamp(last_voice_volume_, 0, 100) / 100.0) : 1.0;
    j["Volume"] = static_cast<double>(settings_.voice_volume) * scale;
    j["Loop"] = false;
    j["FadeMs"] = 0;
    request(j);
}

void Game::play_system_voice(int event_id) {
    if (!engine_.is_open() || fast()) return;
    int ch = -1;
    float vol = 1.0f;
    if (profile().generation == Generation::Aozora) {
        auto it = settings_.options.find(0x10000 + 0x978);
        ch = it != settings_.options.end() ? it->second : -1;
        auto vit = settings_.options.find(0x10000 + 0x908);
        vol = std::clamp(vit != settings_.options.end() ? vit->second : 0x40, 0, 0x40) / 64.0f;
    } else if (profile().generation == Generation::Parfait) {
        auto it = settings_.options.find(0x40000 + 0xaf3c);
        ch = it != settings_.options.end() ? it->second : 0;
        auto vit = settings_.options.find(0x40000 + 0xaed0);
        vol = std::clamp(vit != settings_.options.end() ? vit->second : 0x40, 0, 0x40) / 64.0f;
    } else {
        return;
    }
    if (ch < 1) return;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "SystemVoice%02d%02d", ch, event_id + 1);
    AssetRef ref = engine_.find(std::string(buf) + ".ogg", {"System"});
    if (!ref.valid()) ref = engine_.find(std::string(buf) + ".wav", {"System"});
    if (!ref.valid()) {
        for (const char* a : {"Update", "Update2", "Update3", "Update4", "Update5", "Voice", "Voice2", "Voice3", "Voice4"}) {
            ref = engine_.find(std::string(buf) + ".ogg", {a});
            if (ref.valid()) break;
            ref = engine_.find(std::string(buf) + ".wav", {a});
            if (ref.valid()) break;
        }
    }
    if (!ref.valid()) return;
    Json j = Json::object();
    j["Op"] = "play";
    j["Channel"] = "sysvoice";
    j["Archive"] = ref.archive;
    j["File"] = ref.file;
    j["Volume"] = static_cast<double>(vol);
    j["Loop"] = false;
    j["FadeMs"] = 0;
    request(j);
}

// --- Choices (CSelectMenu items; the menu 0x463bc0 / 0x463ff0) ---

// The six frames of a choice item: System.dat columns 245-250 hold Interface animations 80-85 (the
// ctor resolves them at 0x462fb0): box left / middle / right, glow left / middle / right.
static std::array<int, 6> choice_frames(Game& g) {
    std::array<int, 6> f{};
    for (int k = 0; k < 6; ++k) f[k] = g.interface_frame(g.profile().number(245 + k, 80 + k));
    return f;
}

void Game::show_choices() {
    choices_.clear();
    hovered_choice_ = -1;
    choice_cursor_ = engine_.scene().choice_default;
    choices_were_ready_ = false;
    const auto& choices = engine_.scene().choices;
    // As the exe lays the items out (0x463d02): all as wide as the longest text's cp932 bytes x
    // column 456 / 2 + 20, at least 300, centred; 50 apart, centred on y 180 of 600 (260 when no
    // message window exists, which a choice always has here). The filled slots show in slot order
    // (SceneState::choices keeps them so).
    const GameProfile::Layout& l = layout();
    double width = 300;
    for (const auto& c : choices) {
        double bytes = 0; // cp932: one byte for ASCII and half-width kana, two otherwise
        for (char32_t ch : utf8_to_utf32(c.text)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
        width = std::max(width, std::floor(bytes * l.choice_char_width / 2) + 20);
    }
    double centre = ScreenHeight * 180 / 600;
    if (profile().generation != Generation::Majikoi) {
        // Parfait 0x424820 & Aozora 0x42d620: (cp932 bytes + 2) x 10 wide, at least 300, x = (800 - w) / 2;
        // centred on y 260 (0x104), 100 higher (160) while the message window exists.
        width = 300;
        for (const auto& c : choices) {
            int bytes = 0;
            for (char32_t ch : utf8_to_utf32(c.text)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
            width = std::max(width, (bytes + 2) * 10.0);
        }
        centre = engine_.scene().window_visible ? 160 : 260;
    }
    double left = std::floor((ScreenWidth - width) / 2);
    double span = 50.0 * (static_cast<double>(choices.size()) - 1);
    double top = centre - std::trunc(span / 2);
    bool ao = profile().generation == Generation::Aozora;
    bool pf = profile().generation == Generation::Parfait;
    bool legacy = ao || pf;
    bool legacy_fast = legacy && settings_.effect_speed(95) >= 32; // Aozora DAT_00a86894 / Parfait DAT_00e9a6d0
    for (size_t i = 0; i < choices.size(); ++i) {
        ChoiceView c;
        c.slot = choices[i].value;
        c.x = left;
        c.y = top + 50.0 * i;
        c.w = width;
        c.text = choices[i].text;
        c.chosen_before = engine_.choice_chosen(c.slot); // 0x463e2f
        if (legacy) {
            // Aozora 0x42ce40 / Parfait 0x4241c0: delay = slot * 2 (0 when instant menu enabled).
            if (legacy_fast) {
                c.state = 2, c.ao_c = 136, c.ao_step = 0;
                c.text_made = true, c.text_state = 2, c.text_fade = 6;
            } else {
                int wait = c.slot * 2;
                c.start(0, wait, std::max(1, wait));
                if (wait == 0) {
                    c.state = 3, c.ao_c = 0, c.ao_step = 16;
                    c.text_made = true, c.text_state = 3, c.text_fade = 0;
                }
            }
        } else {
            // Each item first waits (32 - [0x632ac8]) × slot × 2 / 16 frames, at least 1 (0x462fd0):
            // counter +0x74 from 0 to that.
            int wait = std::max(1, (32 - menu_speed()) * c.slot * 2 / 16);
            c.start(0, wait, wait);
        }
        choices_.push_back(std::move(c));
    }
}

bool Game::choices_ready() const {
    for (const auto& c : choices_)
        if (c.state != 2) return false;
    return !choices_.empty();
}

// The first shown item whose glow texture covers the point (0x464260, hit test 0x47b4c0: the
// item's place and its texture +0x3c's size). Aozora 0x42d830 tests Surface A (w x h[0], i.e. w x 40).
int Game::choice_at(double x, double y) {
    auto f = choice_frames(*this);
    double w80, h80, w82, h82, w83, h83, w85, h85;
    frame_size(f[0], w80, h80);
    frame_size(f[2], w82, h82);
    frame_size(f[3], w83, h83);
    frame_size(f[5], w85, h85);
    bool ao = profile().generation == Generation::Aozora;
    if (h83 <= 0) { w82 = w85 = 0; h83 = 40; }
    if (h80 <= 0) h80 = 40;
    for (size_t i = 0; i < choices_.size(); ++i) {
        const auto& c = choices_[i];
        double w = ao ? c.w : (c.w + w85 - w82);
        double h = ao ? h80 : h83;
        if (c.state == 2 && x >= c.x && x < c.x + w && y >= c.y && y < c.y + h) return static_cast<int>(i);
    }
    return -1;
}

// The pointer moved (0x46424a): over another shown item, the old one lets go of its glow and the
// new one takes it (+0x168, 0x4639a0) with SystemSE_Cursor; over none, the glow is let go.
void Game::hover_choice(double x, double y) {
    if (!choices_ready()) return; // the menu waits until every item has faded in (0x46401a)
    int hit = choice_at(x, y);
    if (hit == hovered_choice_) return;
    if (hovered_choice_ >= 0) choices_[hovered_choice_].hovered = false;
    hovered_choice_ = hit;
    if (hit < 0) return;
    choices_[hit].hovered = true;
    choice_cursor_ = choices_[hit].slot; // param[0x73]
    play_system_se(0);
}

// A click on the hovered item (0x4640d5): the choices go to the backlog (0x46410f: "【選択肢】@n"
// with "＞" on the picked one and "　" on the rest, 0x43b530), the choice is recorded (0x4547d0),
// its slot goes to R0 (0x4641e7), SystemSE_Select plays, the items fade out (0x464370), and the VM
// resumes at once (0x43cff4 checks CSelectMenu state 4 / 6).
void Game::pick_choice(double x, double y) {
    if (x >= 0) hover_choice(x, y); // x < 0: A on the hovered item
    if (hovered_choice_ < 0) return;
    int slot = choices_[hovered_choice_].slot;
    if (profile().generation != Generation::Parfait) { // Parfait's CSelectMenu writes no backlog line
        std::string log = "【選択肢】";
        for (const auto& c : choices_) {
            log += "\n";
            log += (c.slot == slot ? "＞" : "　") + c.text;
        }
        engine_.scene().add_history({"", log, "", {}});
    }
    engine_.record_choice(slot);
    if (profile().generation == Generation::Aozora) {
        // Aozora 0x41ffb0:7228 (DAT_00a86878): if row 103 is ON, picking a choice stops Auto Mode.
        auto it = settings_.options.find(0x10878);
        if (it != settings_.options.end() && it->second != 0) auto_ = false;
    }
    play_system_se(1);
    close_choices();
    continue_vm(slot);
}

// 0x464370: every item fades out (0x463910: its counter from where it is to 0 over (32 -
// [0x632ac8]) frames; its text object hides, 0x469b40) on its own, and the menu lets go of them.
void Game::close_choices() {
    bool legacy = profile().generation != Generation::Majikoi;
    bool legacy_fast = legacy && settings_.effect_speed(95) >= 32;
    for (auto& c : choices_) {
        c.state = legacy_fast ? 0 : 6;
        c.start(c.value(), 0, 32 - menu_speed());
        c.ao_c = legacy_fast ? 0 : 136;
        c.ao_step = legacy_fast ? 0 : 16;
        c.hovered = false;
        if (c.text_made) c.text_state = 6, c.text_fade = legacy_fast ? 0 : 6;
        if (!legacy_fast) closing_choices_.push_back(std::move(c));
    }
    choices_.clear();
    hovered_choice_ = -1;
}

// The keys (0x4644f0 / Aozora 0x42d4d0: up = 2, down = 4, left = 6 first, right = 8 last):
// 0 takes the current slot (+0x1cc, RunChoice arg 1 at first, the hovered one after a pointer hover);
// 2 / 4 the previous / next shown slot, no wrap; 6 / 8 first / last shown slot.
void Game::select_choice(int dir) {
    if (!choices_ready()) return;
    auto index_of = [&](int slot) {
        for (size_t i = 0; i < choices_.size(); ++i)
            if (choices_[i].slot == slot) return static_cast<int>(i);
        return -1;
    };
    int target = -1;
    if (dir == 0) {
        target = index_of(choice_cursor_);
    } else if (dir == 6) {
        target = choices_.empty() ? -1 : 0;
    } else if (dir == 8) {
        target = choices_.empty() ? -1 : static_cast<int>(choices_.size()) - 1;
    } else {
        int d = dir == 2 ? -1 : 1;
        for (int s = choice_cursor_ + d; s >= 0 && s < 16 && target < 0; s += d) target = index_of(s);
    }
    if (target < 0) return;
    choice_cursor_ = choices_[target].slot;
    if (hovered_choice_ >= 0) choices_[hovered_choice_].hovered = false;
    hovered_choice_ = target;
    choices_[target].hovered = true;
    play_system_se(0);
}

void Game::step_choices() {
    // Every item shown (state 3 → 2, 0x46423f): with the mouse not in use the current slot is taken.
    bool ready = choices_ready();
    if (ready && !choices_were_ready_ && !mouse_used_) select_choice(0);
    choices_were_ready_ = ready;
    for (auto& c : choices_) step_choice(c);
    for (auto& c : closing_choices_) step_choice(c);
    closing_choices_.erase(std::remove_if(closing_choices_.begin(), closing_choices_.end(),
                                          [](const ChoiceView& c) { return c.state == 0 && !c.text_made; }),
                           closing_choices_.end());
}

// One frame of an item (0x463670) and of its text object (CString 0x469360).
void Game::step_choice(ChoiceView& c) {
    // The text: +0xd4 up by 1 a frame to 6 while it fades in (state 3 → 2), down to 0 while it
    // fades out, then it is gone.
    if (c.text_made) {
        if (c.text_state == 3 && ++c.text_fade >= 6) c.text_state = 2;
        else if (c.text_state == 6 && --c.text_fade <= 0) c.text_made = false;
    }
    bool ao = profile().generation == Generation::Aozora;
    bool pf = profile().generation == Generation::Parfait;
    bool legacy = ao || pf;
    switch (c.state) {
    case 1: // waiting; then fade in
        if (c.time < c.frames) ++c.time;
        if (c.time >= c.frames) {
            c.state = 3;
            c.start(c.value(), 256, 32 - menu_speed());
            c.ao_c = 0, c.ao_step = 16; // Aozora 0x42d090 / Parfait 0x4243f0: 16-frame triangular fade (total 136)
            // its text: type 8 shows at once (speed 32, table 0x57d288) and fades in (0x469109)
            c.text_made = true;
            c.text_state = 3;
            c.text_fade = 0;
        }
        break;
    case 3:
        if (legacy) {
            if (c.ao_step > 0) c.ao_c += c.ao_step--;
            if (c.ao_step <= 0) c.state = 2, c.ao_c = 136;
        } else {
            if (c.time < c.frames) ++c.time;
            if (c.time >= c.frames) c.state = 2;
        }
        break;
    case 2: // the glow counter up under the pointer, else down; the pulse always on
        if (ao) {
            // Aozora CSelectMenu::Tick (0x42d1be): AoGlow (on 0..0xc0 ±0x20, pulse 0..0xc0 ±4).
            if (c.hovered != c.ao_hov) c.ao_pulse = 0, c.ao_dir = 4, c.ao_hov = c.hovered;
            if (c.hovered) {
                if (c.ao_on >= 0xc0) {
                    c.ao_pulse += c.ao_dir;
                    if (c.ao_pulse == 0 || c.ao_pulse == 0xc0) c.ao_dir = -c.ao_dir;
                } else c.ao_on += 0x20;
            } else if (c.ao_on >= 1) c.ao_on -= 0x20;
        } else if (pf) {
            // Parfait CSelectMenuItem::Update (0x4243f0): white additive ramp 0..0x80 (+0x10/-0x10).
            c.ao_on = std::clamp(c.ao_on + (c.hovered ? 0x10 : -0x10), 0, 0x80);
        } else {
            c.hover = std::clamp(c.hover + (c.hovered ? 1 : -1), 0, 8);
            c.pulse = (c.pulse + 1) % 64;
        }
        break;
    case 6:
        if (legacy) {
            if (c.ao_step > 0) c.ao_c = std::max(0, c.ao_c - c.ao_step--);
            if (c.ao_step <= 0) c.state = 0, c.ao_c = 0;
        } else {
            if (c.time < c.frames) ++c.time;
            if (c.time >= c.frames) c.state = 0;
        }
        break;
    default: break;
    }
}

void Game::draw_choice(DrawList& list, const ChoiceView& c) {
    bool ao = profile().generation == Generation::Aozora;
    bool pf = profile().generation == Generation::Parfait;
    bool legacy = ao || pf;
    double cx = c.x + (ao ? exe_shake_.world_x : 0.0); // Aozora 0x42cbe0: +DAT_004a79a0 / +DAT_004a799c
    double cy = c.y + (ao ? exe_shake_.world_y : 0.0);
    auto f = choice_frames(*this);
    double w[6], h[6];
    for (int k = 0; k < 6; ++k) frame_size(f[k], w[k], h[k]);
    bool has_interface = h[0] > 0 && h[3] > 0;
    double leg_alpha = legacy ? ((std::clamp(c.ao_c, 0, 136) << 8) / 136) / 256.0 : (c.value() / 256.0);
    if (!has_interface) {
        double alpha = c.state == 2 ? 1.0 : (c.state == 3 || c.state == 6 ? leg_alpha : 0.0);
        if (alpha > 0) {
            uint32_t bg = c.hovered ? 0xD8285090u : 0xC8102038u;
            fill(list, cx, cy, c.w, 40, bg);
            fill(list, cx, cy, c.w, 2, 0xCCFFFFFFu);
            fill(list, cx, cy + 38, c.w, 2, 0xCCFFFFFFu);
        }
        h[3] = 40;
    } else {
    double bw = c.w + w[5] - w[2];
    auto texture = [&](int left, int middle, int right, double tw, double th, int32_t blit, uint32_t colour,
                       double opacity) {
        size_t first = list.items.size();
        for (double x = w[3]; w[4] > 0 && x < bw - w[5]; x += w[4]) draw_frame_blit(list, middle, cx + x, cy, blit, colour, opacity);
        draw_frame_blit(list, left, cx, cy, blit, colour, opacity);
        draw_frame_blit(list, right, cx + bw - w[5], cy, blit, colour, opacity);
        for (size_t i = first; i < list.items.size(); ++i) { // the texture's own edges
            DrawItem& item = list.items[i];
            item.clip_x = static_cast<float>(cx), item.clip_y = static_cast<float>(cy);
            item.clip_w = static_cast<float>(tw), item.clip_h = static_cast<float>(th);
        }
    };
    if (ao) {
        // Aozora CSelectMenu::Show (0x42cbe0): Surface B (frames 3..5, with drop shadow) is drawn in ALL states.
        if (c.state == 2) {
            texture(f[3], f[4], f[5], bw, h[3], 0, 0, 1);
            int gv = std::max(0, c.ao_on - c.ao_pulse);
            if (gv > 0) {
                uint32_t glow = (static_cast<uint32_t>((gv * 192 / 255) & 0xff) << 16) |
                                (static_cast<uint32_t>((gv * 128 / 255) & 0xff) << 8);
                texture(f[3], f[4], f[5], bw, h[3], 0x2000, glow, 1);
            }
        } else if (c.state == 3 || c.state == 6) {
            texture(f[3], f[4], f[5], bw, h[3], 0x80, 0, leg_alpha);
        }
    } else if (pf) {
        // Parfait CSelectMenuItem::Draw (0x4245c0): box drawn at alpha, hover glow is white additive (blit 0x100).
        if (c.state == 2) {
            texture(f[0], f[1], f[2], c.w, h[0], 0, 0, 1);
            if (c.ao_on > 0) texture(f[0], f[1], f[2], c.w, h[0], 0x100, 0, c.ao_on / 256.0);
        } else if (c.state == 3 || c.state == 6) {
            texture(f[0], f[1], f[2], c.w, h[0], 0x80, 0, leg_alpha);
        }
    } else if (c.state == 2) {
        texture(f[0], f[1], f[2], c.w, h[0], 0, 0, 1);
        uint32_t glow = glow_colour(profile(), 256 * c.hover / 8, c.pulse);
        if (glow != 0) texture(f[3], f[4], f[5], bw, h[3], 0x2000, glow, 1);
    } else if (c.state == 3 || c.state == 6) {
        texture(f[0], f[1], f[2], c.w, h[0], 0x80, 0, c.value() / 256.0);
    }
    }
    if (c.text_made && c.text_fade > 0) {
        const GameProfile& p = profile();
        TextStyle s;
        s.char_width = ao ? (p.layout.aozora_size_groups[8][0] > 0 ? p.layout.aozora_size_groups[8][0] : 22)
                          : pf ? 20 : p.number(456, 22);
        s.font_size = ao ? (p.layout.aozora_size_groups[8][1] > 0 ? p.layout.aozora_size_groups[8][1] : 30)
                         : pf ? 30 : p.number(457, 30);
        s.row_pitch = s.font_size + p.number(459, 0);
        s.max_row_width = ScreenWidth;
        if (ao) {
            // Aozora 0x42d0cf: unread = 0xffff00 (yellow), chosen_before = 0xffffff (white); ty = y + 6.
            uint32_t rgb = c.chosen_before ? 0xFFFFFFu : 0xFFFF00u;
            s.aozora_shadow = true;
            s.parfait_deco = settings_.option(144) > 0 ? 1 : settings_.option(147) > 0 ? 0 : 2;
            auto bit = settings_.options.find(0x10880);
            s.bold = (bit != settings_.options.end() && bit->second != 0);
            apply_text_gradient(s, rgb);
            draw_text(list, c.text, s, cx + 10, cy + 6 + GlyphTop, c.text_fade / 6.0);
        } else if (pf) {
            // Parfait 0x424429: always white 0xffffff, type 4 (20x30) at (x + 10, y + 6) with Parfait decoration.
            s.top = s.bottom = 0xFFFFFFFFu;
            s.gradient = false;
            s.outline = 0;
            s.parfait_shadow = true;
            s.parfait_deco = settings_.option(144) > 0 ? 1 : settings_.option(147) > 0 ? 0 : 2;
            auto bit = settings_.options.find(0x40000 + 0xa6bc);
            s.bold = (bit != settings_.options.end() && bit->second != 0);
            draw_text(list, c.text, s, cx + 10, cy + 6 + GlyphTop, c.text_fade / 6.0);
        } else {
            s.top = s.bottom = 0xFF000000u | ui_colour(p, c.chosen_before ? 1 : 2);
            s.gradient = false;
            s.outline = 0;
            double ty = cy + std::trunc((h[3] - s.font_size) / 2);
            draw_text(list, c.text, s, cx + 10, ty + GlyphTop, c.text_fade / 6.0);
        }
    }
}

void Game::draw_choices(DrawList& list) {
    if (backlog_open_ || window_hidden_) return; // Aozora 0x422070: hiding window hides choices too
    for (const auto& c : closing_choices_) draw_choice(list, c);
    for (const auto& c : choices_) draw_choice(list, c);
}

// SystemSE_* (names from 0x55286c, 16 bytes apart; sounds [0x6408d0 + 8k]) from System.pac, at システム音 (Button.dat
// row 156, [0x632970]); each has its own sound, so playing one again restarts it.
void Game::play_system_se(int k) {
    static const char* const names[] = {"Cursor", "Select", "Cancel", "Fail", "Menu", "Save", "Start", "Mascot"};
    if (k < 0 || k >= 8) return;
    std::string base = std::string("SystemSE_") + names[k];
    AssetRef ref = engine_.find(base + ".ogg", {"System"});
    if (!ref.valid()) ref = engine_.find(base + ".wav", {"System"});
    if (!ref.valid()) return;
    Json j = Json::object();
    j["Op"] = "play";
    j["Archive"] = ref.archive;
    j["File"] = ref.file;
    j["Channel"] = "sysse" + std::to_string(k);
    // Parfait (0x419c40) & Aozora (0x4181e0): vol * 0x100 >> 6 (no 3/4 factor); Majikoi (0x409591): 3/4.
    j["Volume"] = profile().generation == Generation::Majikoi ? settings_.system_volume * 192 / 256.0
                                                              : static_cast<double>(settings_.system_volume);
    j["Loop"] = false;
    j["FadeMs"] = 0;
    request(j);
}

// --- Bars ---

ExeButton& Game::bar_exe_button(int row) {
    auto it = bar_exe_buttons_.find(row);
    if (it == bar_exe_buttons_.end()) it = bar_exe_buttons_.emplace(row, ExeButton::of(button_def(row))).first;
    return it->second;
}

// The pointer entering a button plays SystemSE_Cursor (CButton, docs "Buttons").
void Game::hover_bar_buttons(const std::vector<BarButton>& buttons, int hover) {
    if (profile().generation != Generation::Majikoi) return;
    for (size_t i = 0; i < buttons.size(); ++i) {
        ExeButton& b = bar_exe_button(buttons[i].help_row);
        bool on = static_cast<int>(i) == hover;
        if (on && !b.hovered) play_system_se(0);
        b.hovered = on;
    }
}

int Game::bar_button_at(double px, double py, double bar_x, const std::vector<BarButton>& buttons) {
    if (profile().generation == Generation::Majikoi) {
        // Inside the button's picture at its Button.dat place (ExeButton::hit).
        for (size_t i = 0; i < buttons.size(); ++i) {
            Json d = button_def(buttons[i].help_row);
            if (!d.is_null() && bar_exe_button(buttons[i].help_row).hit(*this, bar_x + d["X"].as_double(), bar_y() + d["Y"].as_double(), px, py))
                return static_cast<int>(i);
        }
        return -1;
    }
    if (py < bar_y() || py >= ScreenHeight) return -1;
    double x = px - bar_x;
    for (size_t i = 0; i < buttons.size(); ++i)
        if (x >= buttons[i].x && x < buttons[i].x + buttons[i].width) return static_cast<int>(i);
    return -1;
}

static const char* bar_short_label(Game::BarAction action) {
    switch (action) {
    case Game::BarAction::Pin: return "固";
    case Game::BarAction::HideWindow: return "消";
    case Game::BarAction::Voice: return "声";
    case Game::BarAction::PrevChoice: return "前";
    case Game::BarAction::Backlog: return "履歴";
    case Game::BarAction::Auto: return "自動";
    case Game::BarAction::Skip: return "早送";
    case Game::BarAction::NextChoice: return "次";
    case Game::BarAction::Save: return "保存";
    case Game::BarAction::Load: return "読込";
    case Game::BarAction::Event: return "EVENT";
    case Game::BarAction::Config: return "設定";
    case Game::BarAction::Title: return "題";
    case Game::BarAction::Exit: return "終了";
    case Game::BarAction::CloseMenu: return "閉";
    }
    return "";
}

void Game::draw_bar(DrawList& list, double x, int background, const std::vector<BarButton>& buttons, int hover,
                    double c) {
    if (profile().generation != Generation::Majikoi && (background == 52 || background == 54)) {
        aozora_draw_bar(*this, list, background == 52 ? 0 : 1, c, bar_pinned_, 0);
        return;
    }
    double bh = bar_height();
    double y = ScreenHeight - bh * c;
    bool legacy = profile().generation != Generation::Majikoi;
    bool is_parfait = profile().generation == Generation::Parfait;
    bool legacy_sysbar = legacy && background == 54;
    bool legacy_ctrlbar = legacy && background == 52;
    bool has_sysbar_btn = legacy_sysbar && engine_.load_spm("SystemBarButton.ani") != nullptr;
    const SpmFile* ctrl_spm = legacy_ctrlbar ? engine_.load_spm("ControlBarButton.ani") : nullptr;
    bool has_aoz_ctrl_btn = ctrl_spm && ctrl_spm->frames.size() >= 12;
    bool has_parfait_ctrl_mask = is_parfait && legacy_ctrlbar && ctrl_spm && ctrl_spm->frames.size() >= 3;
    int bg_frame = background;
    if (legacy) {
        if (background == 54) {
            bg_frame = virtual_frame_for("SystemBar.png", -1);
            if (bg_frame < 0) bg_frame = virtual_frame_for("SystemBar.bmp", -1, "SystemBar-msk.fil");
        } else if (background == 52) {
            bg_frame = virtual_frame_for("ControlBar.png", -1);
            if (bg_frame < 0) bg_frame = virtual_frame_for("ControlBar.bmp", -1, "ControlBar-msk.fil");
        } else {
            bg_frame = interface_frame(background);
        }
    }
    if (bg_frame >= 0 && !frame_pieces(bg_frame).empty()) {
        double bx = (legacy_sysbar && is_parfait) ? x + 15.0 : x;
        draw_frame(list, bg_frame, bx, y, c);
    } else if (legacy) {
        double total_w = 0;
        for (const auto& b : buttons) total_w = std::max(total_w, b.x + b.width);
        uint32_t bg_col = is_parfait ? 0x0A3214u : 0x0E2240u;
        fill(list, x, y, total_w + 4, bh, (static_cast<uint32_t>(c * 215) << 24) | bg_col);
    }
    for (size_t i = 0; i < buttons.size(); ++i) {
        int frame = buttons[i].frame;
        if (!is_parfait && legacy && buttons[i].action == BarAction::Pin && bar_pinned_) ++frame;
        bool hot = static_cast<int>(i) == hover && c >= 1;
        if (!legacy) {
            // CButton draw (ExeButton): its picture, the pin's `on` while pinned, and the hover
            // picture or glow once the bar is fully in.
            Json d = button_def(buttons[i].help_row);
            if (!d.is_null())
                bar_exe_button(buttons[i].help_row)
                    .draw(*this, list, x + d["X"].as_double(), y + d["Y"].as_double(),
                          buttons[i].action != BarAction::Pin || bar_pinned_, static_cast<int>(256 * c));
        } else if (has_sysbar_btn) {
            // Aozora SystemBarButton.ani: frames 0=TITLE, 1=EXIT, 2=BACK (80x30 each)
            draw_spm(list, "SystemBarButton.ani", static_cast<int>(i), x + buttons[i].x, y, c);
            if (hot) draw_spm(list, "SystemBarButton.ani", static_cast<int>(i), x + buttons[i].x, y, c, 0x2000, 0xC08000u);
        } else if (has_aoz_ctrl_btn) {
            // Aozora ControlBarButton.ani: 0=PinOff, 1=PinOn, 2..11=Hide..Config
            int fi = (i == 0) ? (bar_pinned_ ? 1 : 0) : static_cast<int>(i + 1);
            draw_spm(list, "ControlBarButton.ani", fi, x + buttons[i].x, y, c);
            if (hot) draw_spm(list, "ControlBarButton.ani", fi, x + buttons[i].x, y, c, 0x2000, 0xC08000u);
        } else if (is_parfait && bg_frame >= 0 && !frame_pieces(bg_frame).empty()) {
            // Parfait ControlBar.bmp & SystemBar.bmp already have ornate buttons baked in; only draw shaped hover/pin glow.
            bool pinned_glow = buttons[i].action == BarAction::Pin && bar_pinned_;
            if (hot || pinned_glow) {
                uint32_t col = pinned_glow ? 0x604800u : 0x504000u;
                if (has_parfait_ctrl_mask) {
                    draw_spm(list, "ControlBarButton.ani", frame, x + buttons[i].x, y, c, 0x2000, col);
                } else if (engine_.load_spm("ControlBarButton.ani")) {
                    draw_spm(list, "ControlBarButton.ani", 2, x + buttons[i].x, y, c, 0x2000, col);
                } else {
                    fill(list, x + buttons[i].x + 2, y + 3, buttons[i].width - 4, bh - 6, 0x40FFE880u);
                }
            }
        } else {
            uint32_t pill = is_parfait
                ? (hot ? 0xD0206E30u : 0x980A2E14u)
                : (hot ? 0xD0205898u : 0x980E2240u);
            if (buttons[i].action == BarAction::Pin && bar_pinned_) pill = 0xD0B8860Bu;
            fill(list, x + buttons[i].x + 1, y + 2, buttons[i].width - 2, bh - 4,
                 (static_cast<uint32_t>(((pill >> 24) & 0xff) * c) << 24) | (pill & 0xFFFFFFu));
            TextStyle ts;
            ts.font_size = 13;
            ts.char_width = 12;
            ts.row_pitch = 16;
            ts.max_row_width = buttons[i].width;
            ts.outline = 1.0;
            ts.gradient = false;
            ts.top = ts.bottom = hot ? 0xFFFFFFB0u : 0xFFF0F8F0u;
            const char* lbl = bar_short_label(buttons[i].action);
            double tw = text_width(utf8_to_utf32(lbl), ts);
            draw_text(list, lbl, ts, x + buttons[i].x + (buttons[i].width - tw) * 0.5, y + 7, c);
        }
    }
}

// Shows the control bar while the pointer is over the message window (or when pinned).
void Game::update_control_bar(double x, double y) {
    // マジこい！ (CControlBar 0x481f40), Aozora (0x409b50) and Parfait (0x4035b5):
    // pointer in the strip x >= bar x, 600 - bar height <= y < 600. Aozora does not require window_visible.
    bool ao = profile().generation == Generation::Aozora;
    bool over = x >= control_bar_x() && y >= ScreenHeight - bar_height() && y < ScreenHeight;
    bool win_ok = ao || engine_.scene().window_visible;
    bool show = win_ok && !window_hidden_ && !auto_ && !skip_ && !system_bar_ && (over || bar_pinned_) && in_story();
    const auto& btns = active_control_buttons();
    int prev = bar_hover_;
    bar_hover_ = show ? bar_button_at(x, y, control_bar_x(), btns) : -1;
    if (profile().generation != Generation::Majikoi && bar_hover_ >= 0 && bar_hover_ != prev)
        play_system_se(0); // Aozora 0x412520 / Parfait 0x4124b0: SystemSE 0 on bar hover
    hover_bar_buttons(btns, bar_hover_);
    control_bar_ = show;
    if (!system_bar_) {
        std::string help;
        if (bar_hover_ >= 0) {
            bool legacy = profile().generation != Generation::Majikoi;
            help = legacy ? aozora_button_help(*this, bar_hover_ + 1)
                          : engine_.button(btns[bar_hover_].help_row)["Help"].as_string();
            if (ao) {
                double cx = control_bar_x() + btns[bar_hover_].x + btns[bar_hover_].width * 0.5;
                show_help(help, cx, 552.0, true); // Aozora 0x412520: ControlBar chip anchored at y=0x228
                return;
            }
        }
        show_help(help, x, y);
    }
}

// --- The save bar in play (CSaveBar 0x482450, draw 0x482760; docs/engine-notes.md "Save list") ---

bool Game::save_bar_allowed() const {
    if (engine_.is_open() && profile().generation == Generation::Aozora) {
        if (playing_extra_ || !can_save() || window_hidden_ || skip_) return false; // Aozora 0x426d20
        auto it = settings_.options.find(0x10848); // Aozora 0x426d20 (DAT_00a86848): Quick Save bar ON/OFF
        if (it != settings_.options.end() && it->second == 0) return false;
    } else if (engine_.is_open() && profile().generation == Generation::Parfait) {
        if (playing_extra_) return false;
        auto it = settings_.options.find(0x40000 + 0xa684); // Parfait 0x407810 (DAT_00e9a684): Quick Save bar ON/OFF
        if (it != settings_.options.end() && it->second == 0) return false;
    }
    return in_story() && !screen_ && !backlog_open_ && !confirm_ && !editing();
}

double Game::save_bar_x() const {
    return ScreenWidth - profile().number(42, 30) * static_cast<double>(save_bar_slide_) / SaveBarFrames();
}

// Animation column 188 at (800 - 30 × c, 0), alpha c; the save list's items docked at its x; its
// buttons: Button.dat 14 up, 25 down, 26 pin (its `on` picture while pinned).
void Game::draw_save_bar(DrawList& list) {
    if (profile().generation != Generation::Majikoi) { // the bar, its buttons and items: game_ui_aozora.cpp (Aozora, Parfait)
        if (screen_) return; // an open save list draws the bar itself
        if (!save_dock_) save_dock_ = make_save_dock(*this);
        save_dock_->draw_docked(list, save_bar_x(), static_cast<double>(save_bar_slide_) / SaveBarFrames());
        return;
    }
    static const int rows[3] = {14, 25, 26};
    if (!save_bar_buttons_made_) {
        for (int k = 0; k < 3; ++k) save_bar_buttons_[k] = ExeButton::of(button_def(rows[k]));
        save_bar_buttons_made_ = true;
    }
    double c = static_cast<double>(save_bar_slide_) / SaveBarFrames(), x = save_bar_x();
    draw_frame(list, interface_frame(profile().number(188, 33)), x, 0, c);
    if (!save_dock_) save_dock_ = make_save_dock(*this);
    save_dock_->draw_docked(list, x, c);
    for (int k = 0; k < 3; ++k) {
        Json d = button_def(rows[k]);
        if (!d.is_null()) {
            save_bar_buttons_[k].draw(*this, list, x + d["X"].as_double(), d["Y"].as_double(), k < 2 || save_bar_pinned_,
                                      static_cast<int>(256 * c));
        } else if (profile().generation != Generation::Majikoi) {
            static const double kY[3] = {2.0, 568.0, 536.0};
            draw_spm(list, "SaveBarButton.ani", k, x, kY[k], c * (save_bar_buttons_[k].hovered || (k == 2 && save_bar_pinned_) ? 1.0 : 0.78));
        }
    }
}

// Pointer events while the save bar shows: its buttons hover and answer clicks (up / down move the
// list as the scroll bar's arrows do, pin holds the bar open), the items take theirs; a click
// inside the bar goes no further.
bool Game::save_bar_pointer(int type, double x, double y, int button) {
    if (save_bar_slide_ <= 0 || !save_dock_) return false;
    if (profile().generation != Generation::Majikoi) {
        save_dock_->pointer(type, x, y, button);
        return type == 1 && x >= save_bar_x();
    }
    static const int rows[3] = {14, 25, 26};
    double bx = save_bar_x();
    int hit = -1;
    for (int k = 0; k < 3; ++k) {
        Json d = button_def(rows[k]);
        bool on = false;
        if (!d.is_null()) {
            on = save_bar_buttons_[k].hit(*this, bx + d["X"].as_double(), d["Y"].as_double(), x, y);
        } else if (profile().generation != Generation::Majikoi) {
            static const double kY[3] = {2.0, 568.0, 536.0};
            on = (x >= bx && x < bx + 32.0 && y >= kY[k] && y < kY[k] + 30.0);
        }
        if (on && !save_bar_buttons_[k].hovered) play_system_se(0);
        save_bar_buttons_[k].hovered = on;
        if (on) hit = k;
    }
    save_dock_->pointer(type, x, y, button);
    if (type != 1 || x < bx) return false;
    if (button == 0 && hit == 0) save_dock_->wheel(1);
    else if (button == 0 && hit == 1) save_dock_->wheel(-1);
    else if (button == 0 && hit == 2) save_bar_pinned_ = !save_bar_pinned_;
    return true;
}

bool Game::handle_bar_click(double x, double y) {
    if (system_bar_) {
        const auto& sbtns = active_system_buttons();
        int i = bar_button_at(x, y, system_bar_x(), sbtns);
        if (i >= 0 && profile().generation == Generation::Majikoi) play_system_se(1); // CButton click (0x42bd3c)
        if (i >= 0) run_bar_action(sbtns[i].action);
        else system_bar_ = false;
        return true; // any click while the menu is open only closes it
    }
    if (control_bar_) {
        const auto& btns = active_control_buttons();
        int i = bar_button_at(x, y, control_bar_x(), btns);
        if (i >= 0) {
            if (profile().generation == Generation::Majikoi) play_system_se(1); // CButton click (0x42bd3c)
            run_bar_action(btns[i].action);
            return true;
        }
    }
    return false;
}

void Game::run_bar_action(BarAction action) {
    system_bar_ = false;
    hide_help();
    bool ao = profile().generation == Generation::Aozora;
    bool pf = profile().generation == Generation::Parfait;
    bool legacy = ao || pf;
    auto err = [&](const char* msg) {
        info(msg, false, true);
        play_system_se(3);
    };
    switch (action) {
    case BarAction::Pin:
        if (legacy) play_system_se(1);
        bar_pinned_ = !bar_pinned_;
        if (ao) {
            settings_.options[0x10838] = bar_pinned_ ? 1 : 0; // Aozora 0x409a10: DAT_00a86838
            save_settings();
        }
        break;
    case BarAction::HideWindow:
        if (legacy) play_system_se(1);
        window_hidden_ = true;
        break;
    case BarAction::Voice:
        if (last_voice_.empty()) {
            if (legacy) err("ボイスがありません");
        } else {
            if (legacy) play_system_se(1);
            play_voice(last_voice_);
        }
        break;
    case BarAction::PrevChoice: // confirmation 5 (0x42971b); none to go back to: an info line (0x429648)
        if (choice_points_.empty()) {
            if (legacy) err("これ以上戻れません");
            else info("これ以上戻れません");
        } else {
            if (legacy) play_system_se(1);
            confirm(5, [this] { go_to_previous_choice(); });
        }
        break;
    case BarAction::Backlog:
        if (legacy && engine_.scene().history.empty()) {
            err("バックログが存在しません");
        } else {
            if (legacy) play_system_se(1);
            open_backlog();
        }
        break;
    case BarAction::Auto:
        if (pf && engine_.scene().in_select_map) {
            err("マップ選択では使用できません");
        } else if (legacy && waiting_ == WaitKind::Choice) {
            err("選択肢では使用できません");
        } else {
            if (legacy) play_system_se(1);
            toggle_auto();
        }
        break;
    case BarAction::Skip:
        if (pf && engine_.scene().in_select_map) {
            err("マップ選択では使用できません");
        } else if (legacy && waiting_ == WaitKind::Choice) {
            err("選択肢では使用できません");
        } else if (legacy && !settings_.skip_unread() && !engine_.scene().message_was_read) {
            err("未読文はスキップできません");
        } else {
            if (legacy) play_system_se(1);
            if (!skip_) toggle_skip();
        }
        break;
    case BarAction::NextChoice: // skips read text until the next choice, after confirmation 6 (0x429c53)
        if (ao) {
            if (waiting_ == WaitKind::Choice) { err("選択肢では使用できません"); break; }
            if (!engine_.scene().message_was_read) { err("未読文はスキップできません"); break; }
            play_system_se(1);
            confirm(6, [this] { run_next_choice_jump(); });
        } else {
            confirm(6, [this] { if (!skip_) toggle_skip(); });
        }
        break;
    case BarAction::Save:
        if (legacy && playing_extra_) {
            err((ao && extra_mode_ == 3) ? "ｲﾍﾞﾝﾄﾓｰﾄﾞでは使用できません" : "回想モードでは使用できません");
            break;
        }
        if (can_save()) {
            if (legacy) play_system_se(1);
            if (ao) play_system_voice(7);
            else if (pf) play_system_voice(8);
            screen_ = make_save_screen(*this, true);
        }
        break;
    case BarAction::Load:
        if (legacy && playing_extra_) {
            err((ao && extra_mode_ == 3) ? "ｲﾍﾞﾝﾄﾓｰﾄﾞでは使用できません" : "回想モードでは使用できません");
            break;
        }
        if (legacy) play_system_se(1);
        if (ao) play_system_voice(8);
        else if (pf) play_system_voice(8);
        screen_ = make_save_screen(*this, false);
        break;
    case BarAction::Event:
        if (pf && playing_extra_) {
            err("回想モードでは使用できません");
            break;
        }
        if (legacy) play_system_se(1);
        if (legacy) play_system_voice(9);
        if (pf) screen_ = make_parfait_event_sheet_screen(*this);
        else if (ao) screen_ = make_aozora_event_chart_screen(*this, 0);
        else info("Event Sheet");
        break;
    case BarAction::Config:
        if (legacy) play_system_se(1);
        if (ao) play_system_voice(11);
        else if (pf) play_system_voice(10);
        screen_ = make_config_screen(*this);
        break;
    case BarAction::Title:
        if (legacy) play_system_se(1);
        confirm(7, [this] { return_to_title(); }); // 0x42a40c
        break;
    case BarAction::Exit:                          // 0x42a6f0
        if (legacy) play_system_se(1);
        confirm(8, [this] { begin_exit(); });
        break;
    case BarAction::CloseMenu:
        if (legacy) play_system_se(1);
        break;
    }
    control_bar_ = false;
}

// The rectangle a frame covers when drawn at (0, 0) (0x41f050): its pieces' bounds; empty when it
// has none.
bool Game::frame_rect(int frame, double& x0, double& y0, double& x1, double& y1) {
    const auto& pieces = frame_pieces(frame);
    if (pieces.empty()) return false;
    x0 = y0 = 1e9;
    x1 = y1 = -1e9;
    for (const auto& p : pieces) {
        x0 = std::min(x0, p.dx), y0 = std::min(y0, p.dy);
        x1 = std::max(x1, p.dx + p.dw), y1 = std::max(y1, p.dy + p.dh);
    }
    return true;
}

void Game::frame_size(int frame, double& width, double& height) {
    width = height = 0;
    for (const auto& p : frame_pieces(frame)) {
        width = std::max(width, p.dx + p.dw);
        height = std::max(height, p.dy + p.dh);
    }
}

// The auto bar (0x481820; skip 0x4835d7): Interface animation column 191 / 193 at x column 192 /
// 194; fully shown its top is the screen height (column 12) less its frame's height (0x481cdc;
// it slides up from the bottom as it opens). Its buttons are Button.dat rows 30-31 (skip 33-34:
// pin, close) and the speed slider row 32 (skip 35), placed from the bar (0x4819a0, 0x481a20).
Game::ModeBar Game::mode_bar() {
    const GameProfile::Layout& l = layout();
    ModeBar b;
    if (profile().generation != Generation::Majikoi) { // CAutoModeBar: Aozora (0x4012d0) / Parfait (0x402e90)
        b.frame = -1;
        b.height = bar_height();
        b.x = aozora_bar_x(*this, 2);
        b.y = ScreenHeight - b.height;
        b.row = 28;
        return b;
    }
    const SpmAnimation* a = engine_.spm_animation(InterfaceSpm, skip_ ? l.skip_bar_anim : l.auto_bar_anim);
    b.frame = a ? a->frame_at(0, false) : -1;
    double width;
    frame_size(b.frame, width, b.height);
    b.x = skip_ ? l.skip_bar_x : l.mode_bar_x;
    b.y = ScreenHeight - b.height;
    b.row = skip_ ? 33 : 30;
    return b;
}

// Clicks on the mode bar: the close button stops auto/skip, the track sets the auto speed.
// CAutoModeBar 0x481a70 / CSkipModeBar 0x4837e0 (state +0x90: 2 shown, 5 hidden, as made): shown
// once the mouse in use is in the strip x ≥ the bar's x, 600 - column 42 ≤ y < 600, or while
// pinned ([0x632800] / [0x632804]); hidden when the mouse in use leaves it; hidden whenever its
// mode is not on (auto [0x632cec] & 0x400, skip == 0x800; the auto bar also while skipping,
// [0x57eee0], which here shows the skip bar instead). The keyboard keep flag +0x100 (slot 6, 0x481d10) is not used: the player has no
// keyboard focus on the bars.
void Game::step_mode_bar_state() {
    if (auto_ || skip_) mode_bar_skip_ = skip_;
    ModeBar b = mode_bar();
    bool in_strip = pointer_x_ >= b.x && pointer_y_ >= ScreenHeight - profile().number(42, 30) && pointer_y_ < ScreenHeight;
    bool pinned = mode_bar_pinned_[skip_ ? 1 : 0];
    if (!mode_bar_shown_) {
        if (in_strip && mouse_used_) mode_bar_shown_ = true;
    } else if (!in_strip && mouse_used_) {
        mode_bar_shown_ = false;
    }
    if (pinned) mode_bar_shown_ = true;
    if (!(auto_ || skip_)) mode_bar_shown_ = false;
    if (profile().generation != Generation::Majikoi && (!auto_ || skip_)) mode_bar_shown_ = false; // only in auto (0x10000: Aozora 0x401110, Parfait 0x403207)
    if (!in_story() || window_hidden_ || screen_ || backlog_open_ || confirm_) mode_bar_shown_ = false; // Aozora 0x401110:41-96
}

bool Game::handle_mode_bar_click(double px, double py) {
    if (!(auto_ || skip_) || mode_slide_ <= 0) return false; // hidden: its buttons are below the screen
    if (profile().generation != Generation::Majikoi) {
        double c = static_cast<double>(mode_slide_) / BarFrames();
        if (px < aozora_bar_x(*this, 2) || py < ScreenHeight - bar_height() * c) return false;
        int row = aozora_bar_row_at(*this, 2, c, px, py);
        if (row == 28) {
            play_system_se(1);
            mode_bar_pinned_[0] = !mode_bar_pinned_[0];
            if (profile().generation == Generation::Aozora) {
                settings_.options[0x10840] = mode_bar_pinned_[0] ? 1 : 0; // Aozora 0x401040: DAT_00a86840
                save_settings();
            }
        } else if (row == 29) {
            play_system_se(1);
            auto_ = skip_ = false;
            timer_at_ = -1;
        } else if (row == 30) {
            mode_bar_dragging_ = true; // Parfait 0x412da0:1297 / Aozora: drag AutoModeBar speed slider
            settings_.auto_speed = aozora_bar_speed_at(*this, c, px);
        }
        return true;
    }
    ModeBar b = mode_bar();
    b.y += b.height * (1 - static_cast<double>(mode_slide_) / BarFrames());
    double x = px - b.x, y = py - b.y;
    if (y < 0 || y >= b.height || x < 0) return false;
    Json pin = engine_.button(b.row), close = engine_.button(b.row + 1), slider = engine_.button(b.row + 2);
    double sx = slider["X"].as_double(), sw = slider["Width"].as_double();
    bool majikoi = profile().generation == Generation::Majikoi;
    double cw, ch;
    frame_size(close["On"].as_int(-1), cw, ch);
    double cx = close["X"].as_double();
    bool on_close = majikoi ? bar_exe_button(b.row + 1).hit(*this, b.x + cx, b.y + close["Y"].as_double(), px, py)
                            : x >= cx && x < cx + cw;
    // The pin (rows 30 / 33, variables 0x632800 / 0x632804) flips its picture.
    bool on_pin = majikoi && bar_exe_button(b.row).hit(*this, b.x + pin["X"].as_double(), b.y + pin["Y"].as_double(), px, py);
    if (on_pin) {
        play_system_se(1);
        mode_bar_pinned_[skip_ ? 1 : 0] = !mode_bar_pinned_[skip_ ? 1 : 0];
    } else if (on_close) {
        if (majikoi) play_system_se(1);
        auto_ = skip_ = false;
        timer_at_ = -1;
    } else if (x >= sx - 9 && x <= sx + sw + 9 && auto_ && sw > 0) {
        // Row 32 sets the auto speed, 0..32 across the track (head of Button.dat row 32: 0x632980, 32).
        settings_.auto_speed = static_cast<int>(std::lround(std::clamp((x - sx) / sw, 0.0, 1.0) * 32));
    }
    return true;
}

// --- Backlog ---

// As the exe builds it (0x4663b7; entries 0x4653d0): the newest entry's bottom is the screen's
// bottom (column 12) and each older entry sits right above the one after it (its top, 0x466564).
// An entry is the text's height + 22 tall (0x4657ca: from the first row's top to the last row's
// cell bottom) with the text centred in it, i.e. 11 below the entry's top. The text is
// "【name】@n" + the message (0x4456a4, columns 36 / 37; the message alone without a name) at
// the entry + column 179.
//
// The interface's fades run at [0x632ac8], 16 (0x4080c6), out of 32: the system-screen backdrop
// over 32 - that frames (0x45ec40), an entry and its pointer box over half of it (0x465524 /
// 0x46557d), at least 1 frame each.
static int backdrop_frames() { return std::max(32 - menu_speed(), 1); }
static int backlog_entry_frames() { return std::max((32 - menu_speed()) * 8 / 16, 1); }

std::unique_ptr<GameScreen> make_aozora_backlog(Game& game); // game_ui_aozora.cpp

void Game::open_backlog() {
    if (profile().generation != Generation::Majikoi) { // CBackLogManager: its own screen (Aozora, Parfait)
        if (screen_ || engine_.scene().history.empty()) return;
        screen_ = make_aozora_backlog(*this);
        return;
    }
    if (backlog_open_) {
        close_backlog();
        return;
    }
    const auto& history = engine_.scene().history;
    if (history.empty()) return;
    backlog_.clear();
    const GameProfile::Layout& l = layout();
    TextStyle style = backlog_style(l);
    double total = 0;
    for (size_t i = 0; i < history.size(); ++i) {
        const auto& h = history[i];
        std::string prefix = h.speaker.empty() ? std::string() : l.name_open + h.speaker + l.name_close + "\n";
        std::string text = prefix + h.text;
        std::vector<CharSize> sizes;
        if (!h.sizes.empty()) {
            sizes.assign(utf8_to_utf32(prefix).size(), CharSize{});
            sizes.insert(sizes.end(), h.sizes.begin(), h.sizes.end());
        }
        // The last row's bottom less one default row: (rows - 1) row pitches for plain text.
        double bottom = 0;
        for (const auto& run : layout_text(utf8_to_utf32(text), sizes, style)) bottom = std::max(bottom, run.y + run.h);
        double rows_height = std::max(0.0, bottom - style.font_size);
        double height = rows_height + l.font_height + 22;
        BacklogEntry entry{total, height, text, h.voice};
        entry.sizes = std::move(sizes);
        backlog_.push_back(std::move(entry));
        total += height;
    }
    // Fewer entries than fill the screen still end at its bottom.
    double base = std::max(0.0, ScreenHeight - total);
    for (auto& e : backlog_) e.y += base;
    backlog_height_ = base + total;
    // The scroll bar: the backlog's height, 600 shown, 40 px a step (0x57a800), at the bottom
    // (the newest entry; 0x4665b5).
    backlog_bar_ = std::make_unique<ScrollBar>(*this, &backlog_scroll_, static_cast<int>(backlog_height_), ScreenHeight, 40);
    backlog_bar_->set(static_cast<int>(backlog_height_));
    backlog_bar_slide_ = 0;
    backlog_bar_pulse_ = 0;
    backlog_hover_ = -1;
    backlog_opened_frame_ = now_ * 60 / 1000;
    backlog_open_ = true;
    backlog_shown_ = true;
    backlog_fade_ = 0; // new entries; a backdrop still fading out goes on from where it is (0x439d19)
    backlog_text_fade_ = 0;
}

void Game::close_backlog() {
    backlog_open_ = false;
    backlog_text_fade_ = BacklogTextFrames; // the text's fade-out starts from the top (0x469b40)
}

// Once a frame. The backdrop counts up while the backlog or a system screen is open (state 2,
// 0x45ecf9) and down after (state 5). Open, each entry counts up until it is full (state 3 → 2,
// 0x465989); closed, it counts down (state 6) and is deleted at 0. The pointer box's counter
// counts up while its entry is under the pointer and not closing, else down (0x4659ac).
void Game::step_backlog() {
    bool system = backlog_open_ || (screen_ && screen_->backdrop());
    backdrop_ = std::clamp(backdrop_ + (system ? 1 : -1), 0, backdrop_frames());
    // The scroll bar slides in (state 3), then pulses its arrow glows (state 2); after closing it
    // slides back out (state 6) and is deleted (0x482f10).
    if (backlog_bar_) {
        if (!backlog_open_) {
            if (--backlog_bar_slide_ <= 0) backlog_bar_.reset();
        } else if (backlog_bar_slide_ < ScrollBar::SlideFrames()) {
            ++backlog_bar_slide_;
        } else {
            ++backlog_bar_pulse_;
        }
    }
    if (!backlog_shown_) return;
    int fade = backlog_entry_frames();
    int dir = backlog_open_ ? 1 : -1;
    backlog_fade_ = std::clamp(backlog_fade_ + dir, 0, fade);
    backlog_text_fade_ = std::clamp(backlog_text_fade_ + dir, 0, BacklogTextFrames);
    for (size_t i = 0; i < backlog_.size(); ++i) {
        bool on = backlog_open_ && static_cast<int>(i) == backlog_hover_;
        backlog_[i].cursor = std::clamp(backlog_[i].cursor + (on ? 1 : -1), 0, fade);
    }
    if (!backlog_open_ && backlog_fade_ == 0) {
        backlog_shown_ = false;
        backlog_.clear();
    }
}

void Game::backlog_pointer(int type, double x, double y, int button) {
    double bar_c = static_cast<double>(backlog_bar_slide_) / ScrollBar::SlideFrames();
    if (type == 2) {
        if (backlog_bar_) backlog_bar_->release();
        return;
    }
    if (type != 0 && type != 1) return;
    if (type == 1 && button == 1) {
        close_backlog();
        return;
    }
    if (type == 1 && button == 0 && backlog_bar_ && backlog_bar_->press(x, y, bar_c)) return;
    double cy = y + backlog_scroll_;
    if (type == 0) {
        if (backlog_bar_ && backlog_bar_->drag(y)) return;
        if (backlog_bar_) show_help(backlog_bar_->help(x, y, bar_c), x, y);
        backlog_hover_ = -1;
        if (x < ScreenWidth - layout().scroll_bar_width)
            for (size_t i = 0; i < backlog_.size(); ++i)
                if (cy >= backlog_[i].y && cy < backlog_[i].y + backlog_[i].height) backlog_hover_ = static_cast<int>(i);
        return;
    }
    // A click on an entry's voice icon (the frame's rectangle about its centre) plays the voice.
    const GameProfile::Layout& l = layout();
    for (const auto& e : backlog_) {
        if (e.voice.empty()) continue;
        double vx = l.backlog_voice_x, vy = e.y + (l.backlog_voice_y < 0 ? std::trunc(e.height / 2) : l.backlog_voice_y);
        for (const auto& p : frame_pieces(interface_frame(l.backlog_voice_anim))) {
            if (x >= vx + p.dx && x < vx + p.dx + p.dw && cy >= vy + p.dy && cy < vy + p.dy + p.dh) {
                play_voice(e.voice);
                return;
            }
        }
    }
}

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
    if (button == 1 && type == 2 && engine_.is_open() && profile().generation != Generation::Majikoi)
        run_input_function(Settings::RightClickRow, true);
    if (button == 2 && type == 2 && profile().generation != Generation::Majikoi)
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
        if (type == 1 && (profile().generation == Generation::Majikoi || button == 0 || button == 1))
            end_movie(); // Aozora 0x41ffb0 / Parfait: Left or Right click skips movie (not Middle-click)
        return;
    }
    if (screen_) {
        screen_->pointer(type, x, y, button);
        return;
    }
    if (backlog_open_) {
        backlog_pointer(type, x, y, button);
        return;
    }
    if (save_bar_pointer(type, x, y, button)) return;
    if (type == 0) {
        if (waiting_ == WaitKind::Button) hover_button(engine_.hit_button(x, y));
        else if (waiting_ == WaitKind::Choice) hover_choice(x, y);
        update_control_bar(x, y);
        if (profile().generation != Generation::Majikoi) {
            int row = auto_ && mode_slide_ > 0 ? aozora_bar_row_at(*this, 2, static_cast<double>(mode_slide_) / BarFrames(), x, y) : -1;
            if (row >= 0 && row != aozora_mode_hover_) play_system_se(0);
            aozora_mode_hover_ = row;
            if (row >= 0)
                show_help(aozora_button_help(*this, row), x, 552.0, profile().generation == Generation::Aozora);
        }
        if ((auto_ || skip_) && profile().generation == Generation::Majikoi) {
            ModeBar b = mode_bar();
            std::vector<BarButton> mb;
            int hover = -1;
            for (int k = 0; k < 2; ++k) {
                Json d = engine_.button(b.row + k);
                mb.push_back({BarAction::Pin, 0, 0, -1, b.row + k});
                if (!d.is_null() && bar_exe_button(b.row + k).hit(*this, b.x + d["X"].as_double(), b.y + d["Y"].as_double(), x, y)) hover = k;
            }
            hover_bar_buttons(mb, hover);
        }
        if (system_bar_) {
            const auto& sbtns = active_system_buttons();
            int prev_sys = system_hover_;
            system_hover_ = bar_button_at(x, y, system_bar_x(), sbtns);
            if (profile().generation != Generation::Majikoi && system_hover_ >= 0 && system_hover_ != prev_sys)
                play_system_se(0); // Aozora 0x412520 / Parfait: SystemSE 0 on SystemBar hover
            hover_bar_buttons(sbtns, system_hover_);
            std::string help;
            if (system_hover_ >= 0) {
                bool ao = profile().generation == Generation::Aozora;
                bool legacy = profile().generation != Generation::Majikoi;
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
    if (profile().generation == Generation::Aozora && engine_.scene().skip_jump) {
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
        if (profile().generation != Generation::Majikoi) play_system_se(1); // Aozora 0x410f90:920 / Parfait 0x411c90:875
        return;
    }
    // Aozora 0x410f90:687 / Parfait 0x411c90:659: Left-click or Right-click during toggle Skip Mode cancels Skip.
    if (profile().generation != Generation::Majikoi && skip_ && (button == 0 || button == 1)) {
        skip_ = false;
        skip_all_ = false;
        timer_at_ = -1;
        return;
    }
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
        if (in_story()) run_input_function(Settings::RightClickRow);
        return;
    }
    if (button == 2) {
        if (in_story()) run_input_function(Settings::WheelRow);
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
            button_callback(2, id); // 0x462355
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
    if (profile().generation == Generation::Aozora && engine_.scene().skip_jump && !screen_) return;
    if (screen_) {
        screen_->wheel(dy);
        return;
    }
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
        info(legacy ? "画面を保存しました" : "スクリーンショットを保存しました"); // Aozora 0x411e00:1113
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
        if (engine_.is_open() && profile().generation != Generation::Majikoi &&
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
    if (!down) keys_down_.erase(name);
    else if (!arrow && !keys_down_.insert(name).second) return;
    if (!engine_.is_open() || edit_done_) return;
    if (confirm_) {
        if (down) confirm_key(name); // Parfait 0x406f00 / Aozora CheckWindow keyboard nav
        return;
    }
    if (panic_mode_) {
        bool exit_panic = name == settings_.key(Settings::KeyPanic) ||
                          (profile().generation == Generation::Majikoi && name == "Escape");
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
    if (!down) {
        // Key repeat sends key-down again while held; only the first one counts.
        if (ctrl && held_["ctrl"]) {
            held_["ctrl"] = false;
            run_input_function(Settings::CtrlRow, true);
        } else if (shift && held_["shift"]) {
            held_["shift"] = false;
            run_input_function(Settings::ShiftRow, true);
        } else if (profile().generation != Generation::Majikoi && name == settings_.key(Settings::KeyC)) {
            run_input_function(Settings::CButtonRow, true);
        } else if (profile().generation != Generation::Majikoi &&
                   (name == settings_.key(Settings::KeyB) || name == "Escape" || name == "Back" || name == "Backspace")) {
            run_input_function(Settings::BButtonRow, true);
        }
        return;
    }
    // Aozora (0x411e00:1136) & Parfait (0x411810:429) F9 Ganbare easter egg.
    if (profile().generation != Generation::Majikoi && name == "F9") {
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
        screen_->key(name);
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
    if (profile().generation == Generation::Aozora && engine_.scene().skip_jump) {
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
        // a screen down, the bottom.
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
            if (profile().generation != Generation::Majikoi) play_system_se(1);
            return;
        }
        if (profile().generation != Generation::Majikoi) return;
    }
    // Aozora 0x410f90:687 / Parfait 0x411c90:659: A/B/Enter/Space/Esc/Backspace during toggle Skip Mode cancels Skip.
    if (profile().generation != Generation::Majikoi && skip_ &&
        (name == settings_.key(Settings::KeyA) || name == settings_.key(Settings::KeyB) ||
         name == "Space" || name == "Return" || name == "Enter" || name == "Escape" ||
         name == "Back" || name == "Backspace")) {
        skip_ = false;
        skip_all_ = false;
        timer_at_ = -1;
        return;
    }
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
               (name == "Down" && profile().generation == Generation::Majikoi)) {
        advance();
    } else if (profile().generation != Generation::Majikoi && in_story() && !auto_ && !skip_ &&
               waiting_ != WaitKind::Choice && name == "Up") {
        if (!engine_.scene().history.empty()) {
            play_system_se(1);
            open_backlog(); // Aozora 0x4142e0:2794 / Parfait 0x415500: Up opens Backlog
        }
    } else if (profile().generation != Generation::Majikoi && in_story() && !auto_ && !skip_ &&
               waiting_ != WaitKind::Choice && name == "Down") {
        control_bar_ = true; // Aozora 0x4142e0:2819 / Parfait 0x415500: Down opens ControlBar
    } else if (!in_story()) {
        return; // the function below is one the scripts can switch off (0x014)
    } else if (name == "Escape" || name == "Back" || name == "Backspace") {
        // Esc and Backspace are pad B (key table 0x57cf20): the B button's function (row 184).
        run_input_function(Settings::BButtonRow);
    }
}

// --- Drawing ---

void Game::draw_layer(DrawList& list, const ImageLayer& layer, double x, double y, double opacity, double angle,
                      double scale_x, double scale_y, bool hovered, bool around_center, const LayerView* view,
                      double yaw, double pitch) {
    bool opaque_blit = layer.blit == 0 || layer.blit == 0x10 || layer.blit == 0x20;
    if (!opaque_blit && opacity <= 0) return;
    // 0x068: the BGM-timed move (draw 0x473790).
    if ((layer.bgm_dx != 0 || layer.bgm_dy != 0) && layer.bgm_to > layer.bgm_from && audio_.is_playing("bgm")) {
        int pos = audio_.position_ms("bgm");
        if (layer.bgm_unclamped) {
            x += static_cast<double>(pos - layer.bgm_from) * layer.bgm_dx / (layer.bgm_to - layer.bgm_from);
            y += static_cast<double>(pos - layer.bgm_from) * layer.bgm_dy / (layer.bgm_to - layer.bgm_from);
        } else if (pos > layer.bgm_from) {
            int t = std::min(pos, layer.bgm_to) - layer.bgm_from, span = layer.bgm_to - layer.bgm_from;
            x += layer.bgm_dx * t / span;
            y += layer.bgm_dy * t / span;
        }
    }
    // 0x06a flips and 0x06b tiling: drawn as copies of the plain sprite.
    if (layer.flip_bits != 0 || layer.tile_x || layer.tile_y) {
        ImageLayer plain = layer;
        plain.bgm_dx = plain.bgm_dy = 0;
        if (layer.flip_bits & 0x10000000) plain.effect.flags ^= ImageEffect::FlipXFlag;
        if (layer.flip_bits & 0x20000000) plain.effect.flags ^= ImageEffect::FlipYFlag;
        plain.flip_bits = 0;
        plain.tile_x = plain.tile_y = false;
        double w = 0, h = 0;
        for (const auto& p : engine_.pieces(plain)) w = std::max(w, p.dx + p.dw), h = std::max(h, p.dy + p.dh);
        auto starts = [](bool tile, double pos, double size, double screen) {
            std::vector<double> v;
            if (!tile || size < 1) return std::vector<double>{pos};
            int isize = static_cast<int>(size);
            double from = (static_cast<int>(pos) + 10000000) % isize - isize;
            for (double p = from; p < from + screen + 2 * size; p += size) v.push_back(p);
            return v;
        };
        for (double ty : starts(layer.tile_y, y, h, ScreenHeight))
            for (double tx : starts(layer.tile_x, x, w, ScreenWidth))
                draw_layer(list, plain, tx, ty, opacity, angle, scale_x, scale_y, hovered, around_center, view, yaw, pitch);
        return;
    }
    (void)hovered; // the 0x0ab buttons' hover look is the script's (button_callback)
    double sx = scale_x, sy = scale_y;
    x += layer.value081_a; // 0x081 (0x4737ca)
    y += layer.value081_b;
    if (layer.fill_w > 0 && layer.fill_h > 0) {
        // Aozora 0x031 (CScriptObject::Init 0x42860e): real CSurface — scales from center, rotates, honors blit mode.
        double cx = layer.fill_w / 2.0, cy = layer.fill_h / 2.0;
        DrawItem& item = list.add(DrawKind::Fill);
        item.flags = DrawWorld;
        item.x = static_cast<float>(x + cx - cx * sx);
        item.y = static_cast<float>(y + cy - cy * sy);
        item.w = static_cast<float>(layer.fill_w * sx);
        item.h = static_cast<float>(layer.fill_h * sy);
        item.ox = static_cast<float>(x + cx);
        item.oy = static_cast<float>(y + cy);
        item.angle = static_cast<float>(angle);
        item.color = layer.fill_color;
        item.opacity = static_cast<float>(opacity);
        item.aux = layer.blit == 0 ? 1 : layer.blit;
        return;
    }
    auto pieces = engine_.pieces(layer);
    size_t first = list.items.size();
    // Scale and rotation pivot: the layer's position, or for image layers its centre (0x082;
    // by default the middle of the picture, as the exe's sprites).
    // Aozora .ani sprites (CSprite 0x435000): pivot is the frame origin (ox, oy), already at (0, 0).
    double cx = 0, cy = 0;
    if (around_center && !pieces.empty() && !(profile().generation == Generation::Aozora && layer.is_spm())) {
        double l = 1e9, t = 1e9, r = -1e9, b = -1e9;
        for (const auto& p : pieces) {
            l = std::min(l, p.dx); t = std::min(t, p.dy);
            r = std::max(r, p.dx + p.dw); b = std::max(b, p.dy + p.dh);
        }
        cx = layer.center_x == -999999 ? (l + r) / 2 : l + layer.center_x;
        cy = layer.center_y == -999999 ? (t + b) / 2 : t + layer.center_y;
    }
    // 0x05c / 0x134: the sprite cut into destination rows one pixel high (surface +0xa0, 0x510260),
    // each moved by its waves. A sprite with any angle (2D, yaw or pitch, a full turn counting as
    // 0) takes the 3D draw (0x473e21 → 0x474649), which has no wave.
    auto turned = [](double degrees) { return std::fmod(std::round(degrees * 65536 / 360), 65536) != 0; };
    bool flat = !turned(angle) && !turned(yaw) && !turned(pitch);
    int amp_a = view && flat ? static_cast<int>(view->a_amp.at(now_)) : 0;
    int amp_b = view && flat ? static_cast<int>(view->b_amp.at(now_)) : 0;
    if ((amp_a > 0 || amp_b > 0) && !pieces.empty()) {
        const auto& T = exe_trig();
        double sl = 1e9, st = 1e9, sr = -1e9, sb = -1e9;
        for (const auto& p : pieces) {
            sl = std::min(sl, p.dx); st = std::min(st, p.dy);
            sr = std::max(sr, p.dx + p.dw); sb = std::max(sb, p.dy + p.dh);
        }
        // The exe computes the scaled + camera-depth destination rectangle before calling +0xa0
        // (0x4741f2-0x4742d9), then walks destination screen rows with a DDA back into source rows.
        double cam_k = 1;
        const GameProfile::Camera& cam = engine_.profile().camera;
        if (!(layer.flags & 0xc0)) {
            int depth = layer.depth * 256 / 100, zoom = cam.zoom * 256 / 100;
            if (depth > 0 && zoom != depth) cam_k = ((zoom << 8) / depth) / 256.0;
        }
        auto to_dst_x = [&](double lx) {
            double wx = x + cx + (lx - cx) * sx;
            return cam_k == 1 ? wx : cam.eye_x + (wx - cam.eye_x) * cam_k;
        };
        auto to_dst_y = [&](double ly) {
            double wy = y + cy + (ly - cy) * sy;
            return cam_k == 1 ? wy : cam.eye_y + (wy - cam.eye_y) * cam_k;
        };
        double dl = to_dst_x(sl), dr = to_dst_x(sr), dt = to_dst_y(st), db = to_dst_y(sb);
        int dst_top = static_cast<int>(std::floor(dt)), dst_bottom = static_cast<int>(std::ceil(db));
        int dst_h = std::max(1, dst_bottom - dst_top);
        double src_h = sb - st, dst_w = dr - dl;
        // Majikoi widens by amp on each side only when sprite width == ScreenWidth (0x473c35).
        // Aozora (CScriptObject_004286c0:1318) always widens by min(amp, w/2 - 1) on each side.
        double margin = profile().generation == Generation::Aozora
                            ? static_cast<double>(std::max(0, std::min(amp_a, static_cast<int>(dst_w) / 2 - 1)))
                            : (static_cast<int>(std::lround(dst_w)) == ScreenWidth ? amp_a : 0);
        double kw = dst_w > 0 ? (dst_w + 2 * margin) / dst_w : 1;
        for (int row = dst_top - amp_b; row < dst_bottom + amp_b; ++row) {
            int src = static_cast<int>(std::floor(st + (row - dst_top) * src_h / dst_h));
            if (amp_b > 0)
                src -= (T.cos[(view->b_phase + 8 * view->layer.wave.b_freq * row) & 0xffff] * amp_b + 0x200) >> 10;
            if (src < st || src >= sb) continue;
            int dx = amp_a > 0 ? (T.cos[(view->a_phase + 8 * view->layer.wave.a_freq * row) & 0xffff] * amp_a + 0x200) >> 10 : 0;
            for (const auto& p : pieces) {
                if (src < p.dy || src >= p.dy + p.dh || p.dh <= 0) continue;
                double ps = p.sh / p.dh;
                double pl = to_dst_x(p.dx), pr = to_dst_x(p.dx + p.dw);
                DrawItem& item = list.add(DrawKind::Sprite);
                item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file,
                                        p.patch.archive, p.patch.file, p.patch_x, p.patch_y});
                item.flags = DrawWorld;
                item.sx = static_cast<float>(p.sx);
                item.sy = static_cast<float>(p.sy + static_cast<int>((src - p.dy) * ps));
                item.sw = static_cast<float>(p.sw);
                item.sh = static_cast<float>(std::max(1, static_cast<int>(ps)));
                item.x = static_cast<float>(dl + (pl - dl) * kw - dx - margin);
                item.y = static_cast<float>(row);
                item.w = static_cast<float>((pr - pl) * kw);
                item.h = 1;
                item.opacity = static_cast<float>(opacity);
                item.aux = layer.blit == 0 ? 1 : layer.blit;
            }
        }
        return;
    }
    for (const auto& p : pieces) {
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file,
                                p.patch.archive, p.patch.file, p.patch_x, p.patch_y});
        item.flags = DrawWorld;
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>(p.sh);
        item.x = static_cast<float>(x + cx + (p.dx - cx) * sx);
        item.y = static_cast<float>(y + cy + (p.dy - cy) * sy);
        item.w = static_cast<float>(p.dw * sx);
        item.h = static_cast<float>(p.dh * sy);
        item.opacity = static_cast<float>(opacity);
        item.angle = static_cast<float>(angle);
        item.ox = static_cast<float>(x + cx);
        item.oy = static_cast<float>(y + cy);
        item.aux = layer.blit == 0 ? 1 : layer.blit;
    }

    // A 3D turn (yaw / pitch; the exe's 3D draw, surface +0x44, Direct3D 0x5185e0): each corner
    // about the pivot through D3DXMatrixRotationYawPitchRoll(-yaw, pitch, the 2D angle), then
    // seen from D = 3 · max(w, h) / 2 of the sprite's rectangle: x · D / (z + D) + pivot.
    if (yaw != 0 || pitch != 0) {
        double l = 1e9, t = 1e9, r = -1e9, b = -1e9;
        for (size_t i = first; i < list.items.size(); ++i) {
            const DrawItem& it = list.items[i];
            l = std::min<double>(l, it.x); t = std::min<double>(t, it.y);
            r = std::max<double>(r, it.x + it.w); b = std::max<double>(b, it.y + it.h);
        }
        double d = 3 * std::max(r - l, b - t) / 2;
        for (size_t i = first; i < list.items.size() && d > 0; ++i) {
            DrawItem& it = list.items[i];
            const double px[4] = {it.x, it.x + it.w, it.x + it.w, it.x};
            const double py[4] = {it.y, it.y, it.y + it.h, it.y + it.h};
            for (int c = 0; c < 4; ++c) {
                double qx, qy;
                turn_point(px[c], py[c], it.ox, it.oy, angle, yaw, pitch, d, qx, qy);
                it.quad[c * 2] = static_cast<float>(qx);
                it.quad[c * 2 + 1] = static_cast<float>(qy);
            }
            it.kind = static_cast<int32_t>(DrawKind::SpriteQuad);
            it.angle = 0;
        }
    }

    // The camera (0x4739d5): sprites without flag 0x80 / 0x40 are scaled by (zoom << 8) / depth
    // (counters, × 256 / 100) about the eye point, after their own scale. With まじこい！'s zoom
    // 100 only the stands 0x121 puts at another depth than 100 change.
    if (layer.flags & 0xc0) return;
    const GameProfile::Camera& cam = engine_.profile().camera;
    int depth = layer.depth * 256 / 100, zoom = cam.zoom * 256 / 100;
    if (depth <= 0 || zoom == depth) return;
    double k = ((zoom << 8) / depth) / 256.0;
    for (size_t i = first; i < list.items.size(); ++i) {
        DrawItem& it = list.items[i];
        it.x = static_cast<float>(cam.eye_x + (it.x - cam.eye_x) * k);
        it.y = static_cast<float>(cam.eye_y + (it.y - cam.eye_y) * k);
        it.w = static_cast<float>(it.w * k);
        it.h = static_cast<float>(it.h * k);
        it.ox = static_cast<float>(cam.eye_x + (it.ox - cam.eye_x) * k);
        it.oy = static_cast<float>(cam.eye_y + (it.oy - cam.eye_y) * k);
        for (int c = 0; c < 4; ++c) {
            it.quad[c * 2] = static_cast<float>(cam.eye_x + (it.quad[c * 2] - cam.eye_x) * k);
            it.quad[c * 2 + 1] = static_cast<float>(cam.eye_y + (it.quad[c * 2 + 1] - cam.eye_y) * k);
        }
    }
}

void Game::follow_wave(LayerView& view, const SpriteWave& w) {
    auto go = [&](Tween& t, double target, int ms, int easing) {
        if (t.to == target) return;
        if (fast() || ms <= 0) t.set(target);
        else t.go(target, now_, ms, easing);
    };
    if (profile().generation == Generation::Aozora) {
        // Aozora CScriptObject_00429d60: does not reset phase, applies speed immediately, linear amp tween.
        view.a_serial = w.a_serial;
        go(view.a_amp, w.a_amp, w.a_ms, 0);
        view.a_speed.set(w.a_speed);
        if (view.wave_frame < 0) view.wave_frame = now_ * 60 / 1000;
        return;
    }
    if (w.a_serial != view.a_serial) { view.a_serial = w.a_serial; view.a_phase = 0; } // 0x477c6a
    if (w.b_serial != view.b_serial) { view.b_serial = w.b_serial; view.b_phase = 0; } // 0x477dea
    go(view.a_amp, w.a_amp, w.a_ms, w.a_easing);
    go(view.a_speed, w.a_speed, w.a_ms, w.a_easing);
    go(view.b_amp, w.b_amp, w.b_ms, w.b_easing);
    go(view.b_speed, w.b_speed, w.b_ms, w.b_easing);
    if (view.wave_frame < 0) view.wave_frame = now_ * 60 / 1000;
}

// 0x139 (see Afterimage): the frame count goes up each frame; at the interval it restarts and,
// while p is above 0 (and not skipping, [0x57ee49]), a copy of the stand is left behind.
void Game::step_afterimages(int slot, LayerView& v) {
    if (v.after_frame < 0 || v.after.interval <= 0) return;
    for (int64_t frame = now_ * 60 / 1000; v.after_frame < frame; ++v.after_frame) {
        if (++v.after_count < v.after.interval) continue;
        v.after_count = 0;
        int64_t t = v.after_frame * 1000 / 60;
        double p = v.after_p.at(t);
        if (p <= 0 || fast()) continue;
        Ghost g{v.layer, v.x.at(t), v.y.at(t), v.angle.at(t), {}};
        g.layer.blit = v.after.blit;
        g.layer.wave = {};
        g.z = stand_z(slot, v.layer.depth, v.layer.spawn_order) + v.after.order - 1;
        int life = std::max(1, v.after.life) * 1000 / 60;
        g.opacity.set(p / 256);
        g.opacity.go(0, t, life, v.after.life_easing);
        g.scale_x.set(1);
        g.scale_x.go(v.after_q.at(t) / 256, t, life, v.after.life_easing);
        g.scale_y.set(1);
        g.scale_y.go(v.after_r.at(t) / 256, t, life, v.after.life_easing);
        g.around_center = true;
        ghosts_.push_back(g);
    }
}

// Every frame the phases move by speed << 6, wrapping at a full turn (sprite update 0x472f8d,
// 0x473012).
void Game::advance_wave(LayerView& v) {
    if (v.wave_frame < 0) return;
    for (int64_t frame = now_ * 60 / 1000; v.wave_frame < frame; ++v.wave_frame) {
        int64_t t = v.wave_frame * 1000 / 60;
        v.a_phase = (v.a_phase + (static_cast<int>(v.a_speed.at(t)) << 6)) & 0xffff;
        v.b_phase = (v.b_phase + (static_cast<int>(v.b_speed.at(t)) << 6)) & 0xffff;
    }
}

// Exe sprite FIFO action queue (+0x110, 0x4792a0 / 0x479320 → 0x47a180): starts the next queued
// action once the previous action on the target counter has finished.
void Game::step_queue(LayerView& v, bool flush, bool force_first) {
    bool forced = force_first;
    while (!v.queue.empty()) {
        const QueuedSpriteAction& q = v.queue.front();
        const bool wait_ok = !flush && !forced && !fast(); // may wait for the running counters
        forced = false;
        if (q.kind == QueuedSpriteAction::Kind::Fade) {
            if (wait_ok && !v.opacity.done(now_)) break;
            v.layer.blit = q.blit;
            v.layer.opacity = q.opacity;
            if (flush || fast() || q.ms <= 0) v.opacity.set(q.opacity);
            else v.opacity.go(q.opacity, now_, q.ms, q.easing);
            v.queue.pop_front();
        } else if (q.kind == QueuedSpriteAction::Kind::Shake) {
            // Type 0x15 (0x475170): waits for the shake counter alone.
            if (wait_ok && v.sshake.pos < v.sshake.total) break;
            if (!fast()) start_sprite_shake(v.sshake, q.shake_frames, q.shake_flags, q.shake_amp, q.shake_period);
            v.queue.pop_front();
        } else if (q.kind == QueuedSpriteAction::Kind::Pulse) {
            // Type 0x1c (0x475170): reset the pulse counter and start, waiting for nothing.
            v.layer.pulse = q.pulse;
            v.pulse_serial = q.pulse.serial;
            v.pulse_start = now_;
            v.queue.pop_front();
        } else if (q.kind == QueuedSpriteAction::Kind::Swing) {
            // Type 0x14: reset both counters and start (0x477980), waiting for nothing.
            const Turn3d& turn = q.turn;
            if (turn.swing) {
                v.yaw_swing = Pulse{turn.yaw, turn.yaw_b, turn.ms, turn.serial};
                v.pitch_swing = Pulse{turn.pitch, turn.pitch_b, turn.ms, turn.serial};
                double yaw = v.yaw_at(now_), pitch = v.pitch_at(now_);
                int frames = std::max(1, (turn.ms * 60 + 500) / 1000);
                int best = 0;
                double best_diff = 1e18;
                for (int c = 0; c < frames; ++c) {
                    int64_t t = static_cast<int64_t>(c) * 1000 / 60;
                    double d = std::abs(v.yaw_swing.at(t) - yaw) + std::abs(v.pitch_swing.at(t) - pitch);
                    if (d < best_diff) { best_diff = d; best = c; }
                }
                v.swing = true;
                v.swing_serial = turn.serial;
                v.swing_start = now_ - static_cast<int64_t>(best) * 1000 / 60;
            } else {
                v.swing = false;
                v.yaw.set(turn.yaw);
                v.pitch.set(turn.pitch);
            }
            v.queue.pop_front();
        } else if (q.kind == QueuedSpriteAction::Kind::Scale || q.kind == QueuedSpriteAction::Kind::Rotate ||
                   q.kind == QueuedSpriteAction::Kind::Turn) {
            Tween* t1 = q.kind == QueuedSpriteAction::Kind::Scale ? &v.scale_x : q.kind == QueuedSpriteAction::Kind::Rotate ? &v.angle : &v.yaw;
            Tween* t2 = q.kind == QueuedSpriteAction::Kind::Scale ? &v.scale_y : q.kind == QueuedSpriteAction::Kind::Turn ? &v.pitch : nullptr;
            if (wait_ok && (!t1->done(now_) || (t2 && !t2->done(now_)))) break;
            if (flush || fast() || q.ms <= 0) {
                t1->set(q.a);
                if (t2) t2->set(q.b);
            } else {
                t1->go(q.a, now_, q.ms);
                if (t2) t2->go(q.b, now_, q.ms);
            }
            v.queue.pop_front();
        } else if (q.kind == QueuedSpriteAction::Kind::Move) {
            // 0x476340 when it comes up: the stand to its StandPos.dat place + the queued offset;
            // a layer to the queued place.
            if (wait_ok && (!v.x.done(now_) || !v.y.done(now_))) break;
            double tx = q.is_stand ? v.layer.x - v.offset_x + q.move_x : q.move_x;
            double ty = q.is_stand ? v.layer.y - v.offset_y + q.move_y : q.move_y;
            if (flush || fast() || q.ms <= 0) {
                v.x.set(tx);
                v.y.set(ty);
            } else {
                v.x.go(tx, now_, q.ms, q.easing);
                v.y.go(ty, now_, q.ms, q.easing);
            }
            v.queue.pop_front();
        } else if (q.kind == QueuedSpriteAction::Kind::Remove) {
            // Action 0x37 comes up once everything before it has run.
            bool busy = !v.opacity.done(now_) || !v.x.done(now_) || !v.y.done(now_) || !v.scale_x.done(now_) ||
                        !v.scale_y.done(now_) || !v.angle.done(now_) || !v.yaw.done(now_) || !v.pitch.done(now_);
            if (wait_ok && busy) break;
            v.removed = true;
            v.queue.clear();
        } else {
            v.queue.pop_front();
        }
    }
}

// CBGM / CSE each own a counter of 32 frames from 0x100 to 0x80 (0x41c2e7, 0x41ff37) that moves
// up while a voice object exists (0x640944) and the config row is on (158 BGM 0x6328e0, 159 SE
// 0x6328e4), else back down; the volume is multiplied by it >> 8 (0x41ce60, 0x420690). Fast
// forward finishes the counters at once (0x41c80f).
void Game::step_duck() {
    bool voice = audio_.is_playing("voice");
    auto move = [&](int& c, bool up, int step) {
        if (fast()) c = up ? 32 : 0;
        else c = std::clamp(c + (up ? step : -step), 0, 32);
    };
    int b = duck_bgm_, e = duck_se_;
    move(duck_bgm_, voice && settings_.option(158) != 0, 1);
    // Aozora CSE::Tick (0x42c1db): SE voice-ducking steps +-0x10/frame (8 frames), vs 32 frames on Majikoi/Parfait.
    int se_step = (engine_.is_open() && profile().generation == Generation::Aozora) ? 4 : 1;
    move(duck_se_, voice && settings_.option(159) != 0, se_step);
    if (b != duck_bgm_ || e != duck_se_)
        audio_.set_duck(static_cast<float>(256 - duck_bgm_ * 4) / 256.0f, static_cast<float>(256 - duck_se_ * 4) / 256.0f);
}

// One step's sprite actions (scene.queued_actions) in script order. before_views: only the removes
// with arg 1 (0x479420): the actions of the same sprite before each run on the old view, which then
// leaves its slot for dying_layers_ / dying_stands_ with the remove queued. Otherwise every action
// not yet run: a non-queued one (`now`) applies the sprite's queue at its end and starts at once
// (0x475c50), a queued one joins the queue (0x478940).
void Game::run_sprite_actions(SceneState& scene, bool before_views) {
    auto& qa = scene.queued_actions;
    auto run_on = [&](LayerView& v, const QueuedSpriteAction& q) {
        if (q.kind == QueuedSpriteAction::Kind::Clear) {
            step_queue(v, true);
        } else if (q.now) {
            step_queue(v, true);
            v.queue.push_front(q);
            step_queue(v, false, true);
        } else {
            v.queue.push_back(q);
            step_queue(v);
        }
    };
    if (before_views) {
        for (size_t k = 0; k < qa.size(); ++k) {
            const QueuedSpriteAction& r = qa[k];
            if (r.kind != QueuedSpriteAction::Kind::Remove) continue;
            auto& map = r.is_stand ? stand_views_ : layer_views_;
            auto it = map.find(r.target);
            action_done_[k] = 1;
            if (it == map.end()) continue;
            for (size_t j = 0; j < k; ++j)
                if (!action_done_[j] && qa[j].is_stand == r.is_stand && qa[j].target == r.target &&
                    qa[j].kind != QueuedSpriteAction::Kind::Remove) {
                    run_on(it->second, qa[j]);
                    action_done_[j] = 1;
                }
            auto& dying = r.is_stand ? dying_stands_ : dying_layers_;
            dying.emplace_back(r.target, std::move(it->second));
            map.erase(it);
            LayerView& v = dying.back().second;
            v.queue.push_back(r);
            step_queue(v);
        }
        return;
    }
    for (size_t k = 0; k < qa.size(); ++k) {
        if (action_done_[k]) continue;
        const QueuedSpriteAction& q = qa[k];
        if (q.kind == QueuedSpriteAction::Kind::Remove) continue;
        auto& map = q.is_stand ? stand_views_ : layer_views_;
        auto it = map.find(q.target);
        if (it == map.end()) continue;
        if (q.kind == QueuedSpriteAction::Kind::Clear) continue; // applied before the step (above)
        run_on(it->second, q);
    }
}

// A stand moved into an off-screen slot (StandState::leaving) is deleted once it has got there.
void Game::drop_left_stands() {
    if (!engine_.is_open()) return;
    auto& stands = engine_.scene().stands;
    for (auto it = stand_views_.begin(); it != stand_views_.end();) {
        auto st = stands.find(it->first);
        if (st != stands.end() && st->second.leaving && (fast() || (it->second.x.done(now_) && it->second.y.done(now_)))) {
            stands.erase(st);
            it = stand_views_.erase(it);
        } else {
            ++it;
        }
    }
}

// The layer as drawn now: a マジこい！ SPM layer shows the frame its animation has reached,
// looping unless layer flag 0x400 holds the last one.
ImageLayer Game::animated(const LayerView& v) const {
    ImageLayer l = v.layer;
    if (v.depth_set) l.depth = static_cast<int>(std::lround(v.depth.at(now_)));
    // Aozora's .ani sprites run their animation, looping (0x42a090 +0x3c).
    if (profile().generation == Generation::Aozora && l.is_spm()) l.ani_ticks = v.anim_ticks;
    if (profile().generation != Generation::Majikoi || !l.is_spm()) return l;
    const SpmFile* spm = const_cast<Engine&>(engine_).load_spm(l.file);
    if (!spm || l.frame < 0 || l.frame >= static_cast<int>(spm->animations.size())) return l;
    int f = spm->animations[l.frame].frame_at(v.anim_ticks, (l.flags & 0x400) == 0);
    if (f >= 0) l.frame = f;
    return l;
}

void Game::drop_dead_layers() {
    drop_dead_stands_();
    dying_layers_.erase(std::remove_if(dying_layers_.begin(), dying_layers_.end(),
                                       [](const auto& d) { return d.second.removed || d.second.queue.empty(); }),
                        dying_layers_.end());
}
void Game::drop_dead_stands_() {
    dying_stands_.erase(std::remove_if(dying_stands_.begin(), dying_stands_.end(),
                                       [](const auto& d) { return d.second.removed || d.second.queue.empty(); }),
                        dying_stands_.end());
}

// The draw group from the flags (0x47208b, first found): 0x80 → 0x20, 0x02 → 0x10, 0x40 → 0x08.
// The main draw (0x47bf20) makes the world picture of the other groups, then walks the sprites
// again in their order and draws these three over it (0x47d95e): 0x10 moved by the screen shake,
// 0x20 not moved, 0x08 by the camera's offsets. So they are outside the world's zoom, turn, wave,
// white and transitions, like the message window (group 0x10).
static double shake_offset(int64_t now, int64_t start, int ms, int amp, int period, bool endless_ok);

bool Game::second_pass(int flags) const {
    if (profile().generation == Generation::Aozora) return false; // Aozora CObjectManager::Draw 0x426090: all CScriptObjects in world pass
    return (flags & (0x80 | 0x02 | 0x40)) != 0;
}

void Game::draw_second_pass(DrawList& list, bool over_message) {
    // 0x47bf20:2330-2703: group 0x08 (flag 0x40 + CSpeedLine/CRadialLine) draws before the message window
    // (and is included in save thumbnails, param_4==0); groups 0x10 (flag 0x02) and 0x20 (flag 0x80) draw
    // after the message window (excluded from thumbnails).
    std::vector<std::pair<int64_t, const LayerView*>> order;
    auto want = [&](int sf) {
        if (!second_pass(sf)) return false;
        bool is_g08 = !(sf & (0x80 | 0x02)) && (sf & 0x40);
        return over_message ? !is_g08 : is_g08;
    };
    for (const auto& [id, v] : dying_layers_)
        if (want(v.layer.sort_flags())) order.push_back({layer_z(id, v.layer.sort_flags()), &v});
    for (const auto& [id, v] : layer_views_)
        if (want(v.layer.sort_flags())) order.push_back({layer_z(id, v.layer.sort_flags()), &v});
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    size_t start_idx = list.items.size();
    double scx = view_.dx.at(now_), scy = view_.dy.at(now_);
    for (const auto& [z, vp] : order) {
        const LayerView& v = *vp;
        int sf = v.layer.sort_flags();
        // CActionObject 0x471f70:4604-4611: flag 0x10/0x80 disables shake (+0xfc = 0); flag 0x08/0x80 disables scroll.
        // Group 0x20 (0x80) is never shaken; group 0x10 (0x02) takes 0x57eecc/0x57eed0 (flag 0x2000) unless 0x10;
        // group 0x08 (0x40) takes scroll (unless 0x08) and world shake (unless 0x10, 0x47bf20:2491-2495).
        bool g10 = !(sf & 0x80) && (sf & 0x02);
        bool g08 = !(sf & (0x80 | 0x02)) && (sf & 0x40);
        bool allow_shake = !(sf & 0x10);
        bool allow_scroll = g08 && allow_shake && !(sf & 0x08);
        bool old_shaken = allow_shake && ((g10 && (shake_flags_ & 0x2000)) || (g08 && (shake_flags_ & 0x1000)));
        double old_x = shake_offset(now_, shake_start_, shake_ms_, shake_ax_, shake_period_, false);
        double old_y = shake_offset(now_, shake_start_, shake_ms_, shake_ay_, shake_period_, false);
        double ex = !allow_shake ? 0 : (g10 ? exe_shake_.win_x : g08 ? exe_shake_.world_x : 0);
        double ey = !allow_shake ? 0 : (g10 ? exe_shake_.win_y : g08 ? exe_shake_.world_y : 0);
        double sx = shake_offset(now_, v.shake_start, v.shake_ms, v.shake_ax, v.shake_period, true) +
                    (old_shaken ? old_x : 0) + ex + (allow_scroll ? scx : 0) + v.sshake.ox;
        double sy = shake_offset(now_, v.shake_start, v.shake_ms, v.shake_ay, v.shake_period, true) +
                    (old_shaken ? old_y : 0) + ey + (allow_scroll ? scy : 0) + v.sshake.oy;
        double opacity = v.opacity.at(now_) * v.layer.pulse.at(now_ - v.pulse_start);
        bool breathing = v.layer.scale_pulse_x.period_ms > 0; // 0x054
        double zx = v.scale_x.at(now_) * (breathing ? v.layer.scale_pulse_x.at(now_ - v.scale_pulse_start) : 1);
        double zy = v.scale_y.at(now_) * (breathing ? v.layer.scale_pulse_y.at(now_ - v.scale_pulse_start) : 1);
        draw_layer(list, animated(v), v.x.at(now_) + sx + v.moved_x / 256, v.y.at(now_) + sy + v.moved_y / 256, opacity,
                   v.angle.at(now_) + v.turned * 360.0 / 65536.0, zx, zy, false, true, &v, v.yaw.at(now_), v.pitch.at(now_));
    }
    if (!over_message) {
        draw_speed(list);  // group 0x08, order 0x1925a (0x4860b0)
        draw_radial(list); // group 0x08, order 0x1925b (0x484ad0)
        // Emitters whose sprites are screen-fixed (flag 0x10, as 0x02f / 0x030 map it), after the layers.
        if (engine_.is_open() && profile().generation != Generation::Aozora)
            for (const auto& [id, set] : engine_.scene().particle_sets)
                if (second_pass(set.flags | ((set.flags & 0x10) ? 0x40 : 0))) draw_particles(list, id);
    } else {
        // Groups 0x10 / 0x20 are excluded from save thumbnails (0x47bf20:2112-2328).
        for (size_t i = start_idx; i < list.items.size(); ++i) list.items[i].flags &= ~DrawWorld;
    }
}

int64_t Game::layer_z(int id, int flags) const {
    if (profile().generation == Generation::Aozora) {
        // Aozora.exe CScriptObject::Init (0x42856d): ONLY bit 0x02 lifts layer to list 4 (in front of CStand);
        // without bit 0x02 it sits in list 2 (behind CStand), sorted by id. Flag 0x01 is opaque blit only.
        return (flags & 0x02) ? (id + 0x18a8a) : (id + 2);
    }
    // 0x47fbc0: the first flag found of 0x80, 0x02, 0x40, 0x01 (sprite +0x9c = the layer number)
    if (flags & 0x80) return id + 0x19653;
    if (flags & 0x02) return id + 0x1926b;
    if (flags & 0x40) return id + 0x18e72;
    if (flags & 0x01) return id + 0x18a8a;
    return id + 2;
}

int64_t Game::stand_z(int slot, int depth, int spawn_order) const {
    if (profile().generation == Generation::Parfait) {
        // Parfait.exe CStand::Init (0x425410) + CObjectManager::Commit (0x4216d0): all stands
        // share layer 2 and draw in creation order (later spawns draw on top of earlier ones).
        return static_cast<int64_t>(spawn_order) + 1002;
    }
    // 0x4217b2 (made) / 0x421c44 (every frame): (999 - depth counter, at most 999) × 100 + slot + 1002;
    // the counter is the depth × 256 / 100 (0x44b27e).
    int counter = depth * 256 / 100;
    return static_cast<int64_t>(std::min(999 - counter, 999)) * 100 + slot + 1002;
}

static double shake_offset(int64_t now, int64_t start, int ms, int amp, int period, bool endless_ok) {
    if (start < 0) return 0;
    int64_t elapsed = now - start;
    if (endless_ok ? (ms > 0 && elapsed >= ms) : elapsed >= std::max(ms, period)) return 0;
    int64_t k = elapsed / std::max(1, period);
    if (k == 0) return 0;
    return (k % 2 == 1) ? -amp : amp;
}

void Game::draw_world(DrawList& list) {
    double wx = shake_offset(now_, shake_start_, shake_ms_, shake_ax_, shake_period_, false) + exe_shake_.world_x;
    double wy = shake_offset(now_, shake_start_, shake_ms_, shake_ay_, shake_period_, false) + exe_shake_.world_y;
    double dx = view_.dx.at(now_), dy = view_.dy.at(now_);
    auto shift_items = [&](size_t from, double ox, double oy) {
        if (ox == 0 && oy == 0) return;
        for (size_t i = from; i < list.items.size(); ++i) {
            list.items[i].x += static_cast<float>(ox);
            list.items[i].y += static_cast<float>(oy);
            list.items[i].ox += static_cast<float>(ox);
            list.items[i].oy += static_cast<float>(oy);
            for (int c = 0; c < 4; ++c) {
                list.items[i].quad[c * 2] += static_cast<float>(ox);
                list.items[i].quad[c * 2 + 1] += static_cast<float>(oy);
            }
        }
    };
    size_t first = list.items.size();

    int bg_w = ScreenWidth, bg_h = ScreenHeight;
    if (background_ && background_->image.valid()) {
        int bw = ScreenWidth, bh = ScreenHeight;
        engine_.size_of(background_->image, bw, bh);
        bg_w = bw > 0 ? bw : ScreenWidth;
        bg_h = bh > 0 ? bh : ScreenHeight;
        draw_texture(list, {background_->image.archive, background_->image.file, false, background_->effect}, 0, 0,
                     bg_w, bg_h, 1, DrawWorld);
    }
    if (background_ && background_->patch.valid()) {
        int w, h;
        if (engine_.size_of(background_->patch, w, h))
            draw_texture(list, {background_->patch.archive, background_->patch.file, true, background_->effect},
                         background_->patch_x, background_->patch_y, w, h, 1, DrawWorld);
    }
    // Aozora 0x065 (CVisual_00432030): up to 16 overlays composited into the background surface,
    // inheriting background effect, flips, AozoraZoom, and 0x06c brightness.
    if (profile().generation == Generation::Aozora && engine_.is_open() && !engine_.scene().bg_overlays.empty()) {
        ImageEffect ov_eff = background_ ? background_->effect : ImageEffect{};
        for (const auto& ov : engine_.scene().bg_overlays) {
            AssetRef ref = engine_.find(ov.file, {"Visual", "System", "Bg"});
            int w = 0, h = 0;
            if (!ref.valid() || !engine_.size_of(ref, w, h)) continue;
            int ox = ov_eff.flip_x() ? (bg_w - ov.x - w) : ov.x;
            int oy = ov_eff.flip_y() ? (bg_h - ov.y - h) : ov.y;
            draw_texture(list, {ref.archive, ref.file, false, ov_eff}, ox, oy, w, h, 1, DrawWorld);
        }
    }
    // Aozora 0x063 (CVisual::Init 0x4325d0): raw effect bits 0x7c0000 overlay SpotB / SpotW / Cinema.
    if (profile().generation == Generation::Aozora && background_ && background_->spot_bits != 0) {
        int bits = background_->spot_bits;
        const char* spot_name = (bits & 0xc0000) ? "SpotB.png" : (bits & 0x300000) ? "SpotW.png" : "Cinema.png";
        AssetRef ref = engine_.find(spot_name, {"Visual", "System"});
        if (ref.valid()) {
            double op = (bits & 0x540000) ? 1.0 : 0.5;
            draw_texture(list, {ref.archive, ref.file, false, ImageEffect{}}, 0, 0, bg_w, bg_h, op, DrawWorld);
        }
    }
    if (profile().generation == Generation::Aozora && background_ &&
        background_->effect.kind() == ImageEffect::AozoraZoom) {
        // Aozora.exe CVisual_00432030 case 0xd (0x4323b0): centered zoom (v1<<8)/100 x (v2<<8)/100 about (W/2, H/2).
        double sx = ((background_->effect.v1 << 8) / 100) / 256.0;
        double sy = ((background_->effect.v2 << 8) / 100) / 256.0;
        double ox = bg_w / 2.0, oy = bg_h / 2.0;
        for (size_t i = first; i < list.items.size(); ++i) {
            DrawItem& it = list.items[i];
            it.x = static_cast<float>(ScreenWidth / 2.0 + (it.x - ox) * sx);
            it.y = static_cast<float>(ScreenHeight / 2.0 + (it.y - oy) * sy);
            it.w = static_cast<float>(it.w * sx);
            it.h = static_cast<float>(it.h * sy);
        }
    }
    if (view_.bg_blit != 0) // 0x0b2
        for (size_t i = first; i < list.items.size(); ++i) {
            list.items[i].aux = view_.bg_blit;
            list.items[i].opacity = static_cast<float>(std::clamp(view_.bg_value.at(now_), 0.0, 1.0));
        }
    // 0x0b0 zooms the background sprite alone
    double bzx = view_.bg_zoom_x.at(now_), bzy = view_.bg_zoom_y.at(now_);
    if (bzx != 1 || bzy != 1)
        for (size_t i = first; i < list.items.size(); ++i) {
            DrawItem& it = list.items[i];
            it.x = static_cast<float>(view_.bg_cx + (it.x - view_.bg_cx) * bzx);
            it.y = static_cast<float>(view_.bg_cy + (it.y - view_.bg_cy) * bzy);
            it.w = static_cast<float>(it.w * bzx);
            it.h = static_cast<float>(it.h * bzy);
        }
    // 0x47e760: world scroll and shake apply per-object in the first pass, BEFORE zoom, 3D turn,
    // darken/white/mul/add, curtain and post-processing (0x47bf20:1747-1922).
    shift_items(first, dx + wx, dy + wy);

    // Stands, the fading ghosts of replaced / removed stands and image layers in the exe's draw
    // order; equal orders keep this order (a ghost over the stand that replaced it).
    struct Entry {
        int64_t z;
        int kind; // 0 stand, 1 ghost, 2 layer, 3 / 4 removed layer / stand finishing its queue (0x04e / 0x126)
        int key;
    };
    std::vector<Entry> order;
    for (const auto& [slot, v] : stand_views_) order.push_back({stand_z(slot, v.layer.depth, v.layer.spawn_order), 0, slot});
    for (size_t i = 0; i < ghosts_.size(); ++i) order.push_back({ghosts_[i].z, 1, static_cast<int>(i)});
    for (size_t i = 0; i < dying_stands_.size(); ++i)
        order.push_back({stand_z(dying_stands_[i].first, dying_stands_[i].second.layer.depth, dying_stands_[i].second.layer.spawn_order), 4, static_cast<int>(i)});
    bool aozora = profile().generation == Generation::Aozora;
    auto skip_aozora_layer = [&](int flags) {
        if (!aozora) return false;
        if (capturing_ && (flags & 0x08)) return true; // 0x42a68e: hidden in snapshot
        return false;
    };
    for (size_t i = 0; i < dying_layers_.size(); ++i)
        if (!second_pass(dying_layers_[i].second.layer.sort_flags()) &&
            !skip_aozora_layer(dying_layers_[i].second.layer.flags))
            order.push_back({layer_z(dying_layers_[i].first, dying_layers_[i].second.layer.sort_flags()), 3, static_cast<int>(i)});
    for (const auto& [id, v] : layer_views_)
        if (!second_pass(v.layer.sort_flags()) && !skip_aozora_layer(v.layer.flags))
            order.push_back({v.layer.bg_overlay ? INT64_MIN / 2 : layer_z(id, v.layer.sort_flags()), 2, id});
    if (engine_.is_open())
        for (const auto& [id, set] : engine_.scene().particle_sets) { // their sprites carry the set's id
            int fl = aozora ? set.flags : (set.flags | ((set.flags & 0x10) ? 0x40 : 0));
            if (!second_pass(fl) && !skip_aozora_layer(set.flags)) order.push_back({layer_z(id, fl), 5, id});
        }
    std::stable_sort(order.begin(), order.end(), [](const Entry& a, const Entry& b) { return a.z < b.z; });
    auto draw_world_entry = [&](const Entry& e) {
        size_t obj_first = list.items.size();
        if (e.kind == 5) {
            draw_particles(list, e.key);
            auto it = engine_.scene().particle_sets.find(e.key);
            bool no_scroll = aozora && it != engine_.scene().particle_sets.end() && (it->second.flags & 0x10) != 0;
            shift_items(obj_first, (no_scroll ? 0.0 : dx) + wx, (no_scroll ? 0.0 : dy) + wy);
            return;
        }
        if (e.kind == 1) {
            const Ghost& g = ghosts_[e.key];
            draw_layer(list, g.layer, g.x + g.slide_x.at(now_), g.y + g.slide_y.at(now_), g.opacity.at(now_), g.angle, g.around_center ? g.scale_x.at(now_) : 1,
                       g.around_center ? g.scale_y.at(now_) : 1, false, g.around_center);
            shift_items(obj_first, dx + wx, dy + wy);
            return;
        }
        const LayerView& v = e.kind == 3   ? dying_layers_[e.key].second
                             : e.kind == 4 ? dying_stands_[e.key].second
                                           : (e.kind == 0 ? stand_views_ : layer_views_).at(e.key);
        double sx = shake_offset(now_, v.shake_start, v.shake_ms, v.shake_ax, v.shake_period, true) + v.sshake.ox;
        double sy = shake_offset(now_, v.shake_start, v.shake_ms, v.shake_ay, v.shake_period, true) + v.sshake.oy;
        if (v.motion) { // Aozora CStand states 6 / 7 / 8 (0x42e3af-0x42e434)
            static const int jump[17] = {0, 3, 5, 6, 7, 8, 8, 7, 6, 5, 3, 0, -2, -3, -2, -1, 0};          // 0x482798
            static const int nod[21] = {0, 2, 4, 5, 6, 7, 8, 8, 8, 8, 8, 8, 8, 8, 8, 6, 4, 3, 2, 1, 0};   // 0x482740
            static const int side[21] = {0, 3, 5, 6, 7, 6, 5, 3, 0, -2, -3, -4, -3, -2, 0, 1, 2, 1, 0, -1, 0}; // 0x4826e8
            int f = v.motion_frame;
            if (v.motion == 6) sy -= jump[std::clamp(f, 0, 16)];
            else if (v.motion == 7) sy += nod[std::clamp(f, 0, 20)];
            else sx += side[std::clamp(f, 0, 20)];
        }
        double opacity = v.opacity.at(now_) * v.layer.pulse.at(now_ - v.pulse_start);
        if (e.kind == 0 || e.kind == 4) {
            draw_layer(list, v.layer, v.x.at(now_) + sx, v.y.at(now_) + sy, opacity, v.angle.at(now_), 1, 1, false,
                       false, &v, v.yaw_at(now_), v.pitch_at(now_));
            shift_items(obj_first, dx + wx, dy + wy);
        } else {
            bool breathing = v.layer.scale_pulse_x.period_ms > 0; // 0x054
            double zx = v.scale_x.at(now_) * (breathing ? v.layer.scale_pulse_x.at(now_ - v.scale_pulse_start) : 1);
            double zy = v.scale_y.at(now_) * (breathing ? v.layer.scale_pulse_y.at(now_ - v.scale_pulse_start) : 1);
            // Aozora 0x038: the scale bounces linearly between its two values (update 0x42a090 +0xec).
            if (int n = v.layer.bounce_frames; n > 0) {
                int half = v.bounce_frame / n, k = v.bounce_frame % n;
                double fx = half % 2 ? v.layer.bounce_to_x : v.layer.bounce_from_x, tx = half % 2 ? v.layer.bounce_from_x : v.layer.bounce_to_x;
                double fy = half % 2 ? v.layer.bounce_to_y : v.layer.bounce_from_y, ty = half % 2 ? v.layer.bounce_from_y : v.layer.bounce_to_y;
                zx = fx + (tx - fx) * k / n, zy = fy + (ty - fy) * k / n;
            }
            // Aozora 0x03f: the parallax replaces the screen scroll on both axes.
            bool has_parallax = (v.layer.par_div_x != 0 || v.layer.par_div_y != 0);
            if (has_parallax) {
                int scx = static_cast<int>(-dx), scy = static_cast<int>(-dy);
                if (v.layer.par_div_x != 0) sx += v.layer.par_mul_x * scx / v.layer.par_div_x;
                else sy += v.layer.par_mul_y * scy / v.layer.par_div_y;
            }
            draw_layer(list, animated(v), v.x.at(now_) + sx + v.moved_x / 256, v.y.at(now_) + sy + v.moved_y / 256, opacity,
                       v.angle.at(now_) + v.turned * 360.0 / 65536.0, zx, zy, false, true, &v, v.yaw.at(now_), v.pitch.at(now_));
            int sf = v.layer.sort_flags();
            double ox = 0, oy = 0;
            if (aozora) {
                // Aozora CScriptObject_004286c0 (0x4286c0:1106,1149): flag 0x10 disables scroll; all layers take world shake.
                bool no_scroll = has_parallax || ((v.layer.flags & 0x10) != 0);
                ox = (no_scroll ? 0.0 : dx) + wx;
                oy = (no_scroll ? 0.0 : dy) + wy;
            } else {
                // Majikoi 0x471f70:4604-4611: flag 0x08 disables scroll, flag 0x10 disables shake.
                ox = ((has_parallax || (sf & 0x08)) ? 0.0 : dx) + ((sf & 0x10) ? 0.0 : wx);
                oy = ((has_parallax || (sf & 0x08)) ? 0.0 : dy) + ((sf & 0x10) ? 0.0 : wy);
            }
            shift_items(obj_first, ox, oy);
        }
    };
    for (const Entry& e : order) draw_world_entry(e);

    // Zoom about (cx, cy) (0x47bf20 Stage 1, forced neutral while a transition runs, 1503-1509).
    // Aozora CObjectManager::Draw (0x426090:673-779): ScreenWave occupies the else branch of ScreenZoom.
    bool aozora_wave_active = aozora && static_cast<int>(view_.wave_amp.at(now_)) > 0;
    double kx = (transition_ || aozora_wave_active) ? 1.0 : view_.zoom_x.at(now_);
    double ky = (transition_ || aozora_wave_active) ? 1.0 : view_.zoom_y.at(now_);
    double cx = view_.cx.at(now_), cy = view_.cy.at(now_);
    if (kx != 1 || ky != 1) {
        for (size_t i = first; i < list.items.size(); ++i) {
            DrawItem& it = list.items[i];
            it.x = static_cast<float>(cx + (it.x - cx) * kx);
            it.y = static_cast<float>(cy + (it.y - cy) * ky);
            it.w = static_cast<float>(it.w * kx);
            it.h = static_cast<float>(it.h * ky);
            it.ox = static_cast<float>(cx + (it.ox - cx) * kx);
            it.oy = static_cast<float>(cy + (it.oy - cy) * ky);
            for (int c = 0; c < 4; ++c) {
                it.quad[c * 2] = static_cast<float>(cx + (it.quad[c * 2] - cx) * kx);
                it.quad[c * 2 + 1] = static_cast<float>(cy + (it.quad[c * 2 + 1] - cy) * ky);
            }
        }
    }

    // 0x100 / 0x101: the picture so far turned in the exe's 3D draw (surface +0x20, 0x47d134) about the
    // centre of the (zoomed) screen rectangle, roll +0x284, yaw +0x2a0 and pitch +0x2bc (neutral during transition).
    double yaw = transition_ ? 0.0 : view_.yaw.at(now_);
    double pitch = transition_ ? 0.0 : view_.pitch.at(now_);
    double roll = transition_ ? 0.0 : view_.roll.at(now_);
    if (yaw != 0 || pitch != 0 || roll != 0) {
        double sl = cx + (0 - cx) * kx, sr = cx + (ScreenWidth - cx) * kx;
        double st = cy + (0 - cy) * ky, sb = cy + (ScreenHeight - cy) * ky;
        double pcx = (sl + sr) / 2, pcy = (st + sb) / 2, d = 3 * std::max(sr - sl, sb - st) / 2;
        for (size_t i = first; i < list.items.size() && d > 0; ++i) {
            DrawItem& it = list.items[i];
            bool quad = it.kind == static_cast<int32_t>(DrawKind::SpriteQuad);
            if (!quad && it.kind != static_cast<int32_t>(DrawKind::Sprite)) continue;
            double px[4], py[4];
            if (quad) {
                for (int c = 0; c < 4; ++c) { px[c] = it.quad[c * 2]; py[c] = it.quad[c * 2 + 1]; }
            } else {
                const double rx[4] = {it.x, it.x + it.w, it.x + it.w, it.x}, ry[4] = {it.y, it.y, it.y + it.h, it.y + it.h};
                for (int c = 0; c < 4; ++c) turn_point(rx[c], ry[c], it.ox, it.oy, it.angle, 0, 0, 1e300, px[c], py[c]);
            }
            for (int c = 0; c < 4; ++c) {
                double qx, qy;
                turn_point(px[c], py[c], pcx, pcy, roll, yaw, pitch, d, qx, qy);
                it.quad[c * 2] = static_cast<float>(qx);
                it.quad[c * 2 + 1] = static_cast<float>(qy);
            }
            it.kind = static_cast<int32_t>(DrawKind::SpriteQuad);
            it.angle = 0;
        }
    }

    // Aozora 0x06c (0x416600) & Parfait 0x02c (0x416db0): brightness 0..200 darkens (<100, blit 0x10)
    // or whitens (>100, blit 0x20) both background and stands before curtain/transitions/message window.
    if (profile().generation != Generation::Majikoi) {
        double b = std::clamp(view_.legacy_brightness.at(now_), 0.0, 200.0);
        if (b < 99.5) {
            uint32_t a = static_cast<uint32_t>(std::clamp((100.0 - b) * 255.0 / 100.0 + 0.5, 0.0, 255.0));
            fill(list, 0, 0, ScreenWidth, ScreenHeight, a << 24, DrawWorld);
        } else if (b > 100.5) {
            uint32_t a = static_cast<uint32_t>(std::clamp((b - 100.0) * 255.0 / 100.0 + 0.5, 0.0, 255.0));
            fill(list, 0, 0, ScreenWidth, ScreenHeight, (a << 24) | 0xFFFFFFu, DrawWorld);
        }
    }
    // Curtain (0x47bf20:1726-1732), transition (1718-1725), Parfait 0x01c overlays, and Stage 1
    // darken/mul/add/white (1875-1896) all precede Stage 2-5 post-processing (blur/wave/trail).
    draw_parfait_effects(list);
    if (curtain_) fill(list, 0, 0, ScreenWidth, ScreenHeight, 0xFF000000u | curtain_color_, DrawWorld);
    if (transition_ && transition_->kind == SceneState::TransitionPlain) {
        double t = static_cast<double>(now_ - transition_->start) / transition_->ms;
        add_picture(list, transition_->id, transition_->picture, static_cast<float>(1 - t), 0, 0, 0);
    } else if (transition_) {
        // The exe draws only the transition until it ends: the frontend computes the frame with
        // transition_blend from the picture(s).
        Tween counter;
        counter.from = 0;
        counter.to = transition_->kind == SceneState::TransitionCurtain ? ScreenWidth + 256 : 256;
        counter.start = transition_->start;
        counter.ms = transition_->ms;
        counter.easing = transition_->easing;
        int cut = static_cast<int>(counter.at(now_));
        int second = 0;
        if (transition_->kind == SceneState::TransitionCross || transition_->kind == SceneState::TransitionScrollCross ||
            transition_->kind == SceneState::TransitionRuleCross) {
            add_picture(list, transition_->second_id, transition_->second, 0, 0, 0, 0); // cached, not shown
            second = transition_->second_id;
        }
        add_picture(list, transition_->id, transition_->picture, 1, blend_aux(*transition_), cut, second);
    }
    // Aozora CScriptObject flags 0x04 (draw over transition, 0x42a63f) & 0x20 (draw over closed curtain, 0x42a65a).
    if (aozora && (curtain_ || transition_)) {
        for (const Entry& e : order) {
            int fl = 0;
            if (e.kind == 2) fl = layer_views_.at(e.key).layer.flags;
            else if (e.kind == 3) fl = dying_layers_[e.key].second.layer.flags;
            else if (e.kind == 5) {
                auto it = engine_.scene().particle_sets.find(e.key);
                if (it != engine_.scene().particle_sets.end()) fl = it->second.flags;
            } else continue;
            bool over = (transition_ && (fl & 0x04)) || (!transition_ && curtain_ && (fl & 0x20));
            if (over) draw_world_entry(e);
        }
    }
    if (double d = std::clamp(view_.darken.at(now_), 0.0, 1.0); d < 1.0)
        fill(list, 0, 0, ScreenWidth, ScreenHeight, static_cast<uint32_t>((1.0 - d) * 255 + 0.5) << 24, DrawWorld);
    if (double mr = view_.mul_r.at(now_), mg = view_.mul_g.at(now_), mb = view_.mul_b.at(now_);
        mr < 254.5 || mg < 254.5 || mb < 254.5) {
        int r = std::clamp(static_cast<int>(mr + 0.5), 0, 255);
        int g = std::clamp(static_cast<int>(mg + 0.5), 0, 255);
        int b = std::clamp(static_cast<int>(mb + 0.5), 0, 255);
        int avg = (r + g + b) / 3;
        uint32_t a = static_cast<uint32_t>(std::clamp(255 - avg, 0, 255));
        fill(list, 0, 0, ScreenWidth, ScreenHeight, (a << 24) | (r << 16) | (g << 8) | b, DrawWorld);
    }
    if (double ar = view_.add_r.at(now_), ag = view_.add_g.at(now_), ab = view_.add_b.at(now_);
        ar > 0.5 || ag > 0.5 || ab > 0.5) {
        int r = std::clamp(static_cast<int>(ar + 0.5), 0, 255);
        int g = std::clamp(static_cast<int>(ag + 0.5), 0, 255);
        int b = std::clamp(static_cast<int>(ab + 0.5), 0, 255);
        uint32_t a = static_cast<uint32_t>(std::max({r, g, b}));
        fill(list, 0, 0, ScreenWidth, ScreenHeight, (a << 24) | (r << 16) | (g << 8) | b, DrawWorld);
    }
    if (double w = std::clamp(view_.white.at(now_), 0.0, 1.0); w > 0)
        fill(list, 0, 0, ScreenWidth, ScreenHeight, (static_cast<uint32_t>(w * 255 + 0.5) << 24) | 0xFFFFFFu, DrawWorld);

    // 0x0fc / 0x0f6 / 0x0f8 / 0x102: the picture so far drawn again with shifted copies (0x47cf3f), swaying
    // rows (0x47d3ff → surface +0xa0, 0x510260) and trail feedback (0x47d728), via screen_blend.
    bool blurred = view_.blur_pattern <= 4 && static_cast<int>(view_.blur_strength.at(now_)) != 0 &&
                   static_cast<int>(view_.blur_distance.at(now_)) != 0 && static_cast<int>(view_.blur_copies.at(now_)) > 0;
    bool trailed = !trail_off_for_skip() && static_cast<int>(view_.trail_alpha.at(now_)) < 256;
    if (!trailed) trail_frame_.clear();
    if ((static_cast<int>(view_.wave_amp.at(now_)) > 0 || static_cast<int>(view_.vwave_amp.at(now_)) > 0 || blurred || trailed) &&
        list.items.size() > first) {
        DrawItem begin{};
        begin.kind = static_cast<int32_t>(DrawKind::GroupBegin);
        begin.texture = 0x3E000000 | static_cast<int32_t>(view_.wave_frame & 0xFFFFFF); // a new picture each frame
        begin.flags = DrawWorld;
        begin.aux = ExeBlend | (BlendScreen << 24);
        begin.aux2 = view_.wave_phase;
        list.items.insert(list.items.begin() + static_cast<std::ptrdiff_t>(first), begin);
        list.add(DrawKind::GroupEnd).flags = DrawWorld;
    }
}

// The message window and its name are group 0x10 objects (CNameWindow +0x94 = 0x10, 0x45f140),
// moved by the screen shake's second offset (0x57eed0 / 0x57eecc, flag 0x2000; 0x47dd7b).
void Game::draw_message(DrawList& list) {
    size_t first = list.items.size();
    draw_message_items(list);
    float dx = static_cast<float>(exe_shake_.win_x), dy = static_cast<float>(exe_shake_.win_y);
    if (dx == 0 && dy == 0) return;
    for (size_t i = first; i < list.items.size(); ++i) {
        list.items[i].x += dx, list.items[i].y += dy;
        list.items[i].ox += dx, list.items[i].oy += dy;
        for (int c = 0; c < 4; ++c) list.items[i].quad[c * 2] += dx, list.items[i].quad[c * 2 + 1] += dy;
    }
}

void Game::draw_message_items(DrawList& list) {
    const SceneState& scene = engine_.scene();
    if (window_hidden_ || backlog_open_) return;

    // Parfait CMessageWindow (0x41ff40): arg0 != 0 unconditionally uses simple frame 1 at alpha 0xc0 (75%)
    // without window_opacity; normal frame 0 and NameWindow draw at 100% alpha.
    bool is_parfait = profile().generation == Generation::Parfait;
    bool is_aozora_only = profile().generation == Generation::Aozora;
    bool is_aozora = is_aozora_only || is_parfait;
    bool simple = is_parfait ? scene.window_plain : (settings_.option(Settings::SimpleCgWindowRow) == 1 && scene.window_plain);
    const GameProfile::Layout& l = layout();
    double wx = l.window_x, wy = l.window_y;
    // The frame at its fade × ウィンドウの不透明度 / 32 (0x468a40, blit 0x80); a closing window
    // only fades its frame.
    double frame_alpha = is_parfait ? window_fade_.at(now_) * (simple ? (0xc0 / 256.0) : 1.0)
                                    : window_fade_.at(now_) * settings_.window_opacity;
    double name_frame_alpha = is_parfait ? window_fade_.at(now_) : frame_alpha;
    bool window = scene.window_visible;
    auto draw_msg_frame = [&](double alpha) {
        if (!is_aozora) {
            // Drawn with blit 0x80 of its own, so CAnime 0x52a330 ignores the part's alpha (0
            // for both window frames in Interface.spm); only a caller blit of 0 takes the part's.
            draw_frame_blit(list, simple ? 1 : 0, wx, wy, 0x80, 0, alpha);
        } else {
            int f = spm_frame("MessageWindow.ani", simple ? 1 : 0);
            if (f < 0 && simple) f = 1; // Parfait MessageWindow.ani keeps frame 0/1 under a single animation
            if (f >= 0) draw_spm(list, "MessageWindow.ani", f, wx, wy, alpha);
            else if (AssetRef mb = engine_.find("MessageBox.png", {"System"}); mb.valid()) {
                int mw = 0, mh = 0;
                if (engine_.size_of(mb, mw, mh)) draw_texture(list, {mb.archive, mb.file, false, {}}, wx, wy, mw, mh, alpha);
            }
        }
    };
    if (!window && !window_fade_.done(now_)) draw_msg_frame(frame_alpha);
    const MessageText& m = scene.message;
    if (!window && m.text.empty()) return;
    // The text box: the window + columns 119 / 120, 121 wide (0x43a5d8); a message shown with no
    // window open has its text alone, made at (20, 200), 760 wide, then moved to y 280 less half
    // its surface's height (0x43ab88, 0x43ac39; surface height at 0x46b16f: extent + row_inset +
    // shadow + 2 × outline + 16; once in マジこい！, ACT_A_OP line 23548).
    double box_x = window ? wx + l.text_x : 20, box_y = window ? wy + l.text_y : 200;
    if (!window) {
        TextStyle s;
        s.max_row_width = 760;
        s.char_width = l.font_width + l.font_spacing;
        s.font_size = l.font_height;
        s.row_pitch = l.font_height + l.line_gap;
        s.kinsoku = l.kinsoku, s.hang_indent = l.hang_indent;
        s.parfait_wrap = is_parfait;
        s.aozora_wrap = is_aozora_only;
        if (is_aozora_only) { s.ruby_w = l.ruby_width; s.ruby_h = l.ruby_height; s.ruby_gap = l.ruby_gap; }
        double bottom = 0;
        for (const auto& run : layout_text(m.text, m.sizes, s, m.rubies.empty() ? nullptr : &m.rubies))
            bottom = std::max(bottom, run.y + run.h);
        int outline_px = std::clamp(settings_.option(144), 0, 2);
        int shadow_px = std::clamp(settings_.option(147), 0, 2);
        int surface_h = static_cast<int>(bottom) + l.row_inset + shadow_px + 2 * outline_px + 16;
        box_y = 280 - surface_h / 2;
    }
    // The first row's top (box + column 122), and the glyphs inside their cell.
    double row_top = box_y + l.row_inset;
    double text_x = box_x, text_y = row_top + GlyphTop;
    bool has_face = false;
    if (window) {
        draw_msg_frame(frame_alpha);
        AssetRef face = engine_.face();
        int fw, fh;
        if (face.valid() && engine_.size_of(face, fw, fh)) {
            has_face = true;
            double f_alpha = is_parfait ? (face_alpha_ / 256.0) * window_fade_.at(now_) : 1.0;
            if (is_aozora_only || is_parfait) {
                // Aozora CFace (0x40eca0) & Parfait CFace (0x410940): 1 px black border around the face box.
                DrawItem& border = list.add(DrawKind::Fill);
                border.x = static_cast<float>(wx + l.face_x - 1), border.y = static_cast<float>(wy + l.face_y - 1);
                border.w = static_cast<float>(fw + 2), border.h = static_cast<float>(fh + 2);
                border.color = 0xFF000000u;
                border.opacity = static_cast<float>(is_parfait ? f_alpha : frame_alpha);
            }
            draw_texture(list, {face.archive, face.file, false, {}}, wx + l.face_x, wy + l.face_y, fw, fh, f_alpha);
        }
    }

    int pf_deco = settings_.option(144) > 0 ? 1 : settings_.option(147) > 0 ? 0 : 2; // [0xe9aef0] / [0xa8692c]
    TextStyle style;
    style.max_row_width = window ? l.text_width : 760;
    style.char_width = l.font_width + l.font_spacing;
    style.font_size = l.font_height;
    style.row_pitch = l.font_height + l.line_gap;
    style.kinsoku = l.kinsoku, style.hang_indent = l.hang_indent; // message types 1 / 2
    style.parfait_wrap = is_parfait;
    style.aozora_wrap = is_aozora_only;
    style.parfait_shadow = is_parfait;
    style.aozora_shadow = is_aozora_only;
    style.parfait_deco = pf_deco;
    if (is_parfait) {
        // Parfait.exe DAT_00e9a6bc (Config 0xc5/0xc6): Bold defaults OFF (0).
        auto bit = settings_.options.find(0x40000 + 0xa6bc);
        style.bold = (bit != settings_.options.end() && bit->second != 0);
    } else if (is_aozora_only) {
        // Aozora.exe DAT_00a86880 (Config rows 111/112): Bold defaults OFF (0).
        auto bit = settings_.options.find(0x10880);
        style.bold = (bit != settings_.options.end() && bit->second != 0);
    }
    if (is_aozora_only) {
        style.ruby_w = l.ruby_width;
        style.ruby_h = l.ruby_height;
        style.ruby_gap = l.ruby_gap;
    }
    int msg_char = ((is_parfait || is_aozora_only) && m.color_override >= 0) ? m.color_override : scene.speaker_char;
    apply_text_gradient(style, char_font_colour(msg_char));
    int visible = typing_ ? shown_chars_ : static_cast<int>(m.text.size());
    if (!m.text.empty() && (is_parfait ? window : settings_.option(Settings::UnderlineRow) == 0)) {
        // MessageLine (Interface frame 2, column 116) 2 below the row's glyphs, i.e. the cell's
        // bottom + 2 (0x43a242 → 0x46c660, 0x46c81f).
        // Aozora CMessageLine (0x424490): two 1 px lines across text_width at y + 1 (System.dat +0x554)
        // and (x + 1, y + 2) (+0x560), gated by [0xa868c8] (UnderlineRow == 0).
        // Parfait CMessageLine (0x41fdb0): always drawn when window open, x=152..720 (568 px), y=rowBottom+2,
        // main #004000 alpha 0xc0/256 + shadow #000000 at (+1,+1) alpha 0x60/256.
        std::map<int, double> line_y;
        for (const auto& run : layout_text(m.text, m.sizes, style, m.rubies.empty() ? nullptr : &m.rubies)) {
            if (is_parfait && run.start >= visible) break;
            if (line_y.count(run.row)) continue;
            for (char32_t c : run.text)
                if (c != U' ' && c != U'　') {
                    line_y[run.row] = run.y + run.h;
                    break;
                }
        }
        if (is_aozora_only) {
            for (const auto& [r, y] : line_y) {
                DrawItem& sh = list.add(DrawKind::Fill);
                sh.x = static_cast<float>(text_x + 1), sh.y = static_cast<float>(row_top + y + 2);
                sh.w = static_cast<float>(style.max_row_width), sh.h = 1.0f;
                sh.color = l.underline_shadow, sh.opacity = static_cast<float>(frame_alpha);
                DrawItem& ln = list.add(DrawKind::Fill);
                ln.x = static_cast<float>(text_x), ln.y = static_cast<float>(row_top + y + 1);
                ln.w = static_cast<float>(style.max_row_width), ln.h = 1.0f;
                ln.color = l.underline_color, ln.opacity = static_cast<float>(frame_alpha);
            }
        } else if (is_parfait) {
            double wf = window_fade_.at(now_);
            for (const auto& [r, y] : line_y) {
                DrawItem& sh = list.add(DrawKind::Fill);
                sh.x = 153.0f, sh.y = static_cast<float>(row_top + y + 3);
                sh.w = 568.0f, sh.h = 1.0f;
                sh.color = 0xFF000000u, sh.opacity = static_cast<float>((0x60 / 256.0) * wf);
                DrawItem& ln = list.add(DrawKind::Fill);
                ln.x = 152.0f, ln.y = static_cast<float>(row_top + y + 2);
                ln.w = 568.0f, ln.h = 1.0f;
                ln.color = 0xFF004000u, ln.opacity = static_cast<float>((0xc0 / 256.0) * wf);
            }
        } else {
            for (const auto& [r, y] : line_y) draw_frame(list, 2, text_x, row_top + y + 2);
        }
    }
    // Speaker name (CNameWindow 0x45f140 / 0x45f270 / 0x43a864-0x43aa6f; Aozora 0x41a910:2267 & Parfait 0x41a530:1762
    // hide CNameWindow whenever window_plain != 0 regardless of SimpleCgWindowRow).
    bool show_name = window && !scene.speaker.empty() && ((is_aozora_only || is_parfait) ? !scene.window_plain : !simple);
    if (show_name) {
        const GameProfile& p = profile();
        if (is_aozora) {
            int nf = spm_frame("NameWindow.ani", 0);
            if (nf >= 0) draw_spm(list, "NameWindow.ani", nf, l.name_x, l.name_y, name_frame_alpha);
            TextStyle ns;
            int nw = is_aozora_only ? l.name_font_width : l.font_width;
            int nh = is_aozora_only ? l.name_font_height : l.font_height;
            int nsp = is_aozora_only ? l.name_font_spacing : l.font_spacing;
            ns.char_width = nw + nsp;
            ns.font_size = nh;
            ns.row_pitch = nh;
            ns.max_row_width = l.text_width;
            ns.parfait_shadow = is_parfait;
            ns.aozora_shadow = is_aozora_only;
            ns.parfait_deco = pf_deco;
            ns.bold = style.bold;
            apply_text_gradient(ns, char_font_colour(scene.speaker_char));
            int bytes = 0;
            for (char32_t ch : utf8_to_utf32(scene.speaker)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
            double nx = l.name_x + l.name_text_x - (bytes * nw) / 4.0;
            double ny = l.name_y + l.name_text_y - ns.font_size / 2.0;
            draw_text(list, scene.speaker, ns, nx, ny + GlyphTop);
        } else {
        double nw_x = p.number(has_face ? 140 : 142, 140), nw_y = p.number(has_face ? 141 : 143, 410);
        if (int nf = p.number(138, -1); nf >= 0) draw_frame(list, interface_frame(nf), nw_x, nw_y, frame_alpha);
        std::string name_text = p.text(34, "") + scene.speaker + p.text(35, "");
        TextStyle ns;
        ns.char_width = p.number(452, 22) + p.number(454, 0);
        ns.font_size = p.number(453, 30);
        ns.row_pitch = ns.font_size + p.number(455, 0);
        ns.max_row_width = l.text_width;
        apply_text_gradient(ns, char_font_colour(scene.speaker_char));
        double nx = nw_x + p.number(has_face ? 146 : 148, 46);
        double ny = nw_y + p.number(has_face ? 147 : 149, 26);
        if (p.number(has_face ? 144 : 145, 0) != 0) {
            int bytes = 0;
            for (char32_t ch : utf8_to_utf32(name_text)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
            nx -= (bytes * p.number(452, 22)) / 4;
            ny -= ns.font_size / 2;
        }
        draw_text(list, name_text, ns, nx, ny + GlyphTop);
        }
    }
    if (!m.hidden) {
        // Parfait 0x4267e0:157-159 / Aozora 0x4313e0:2947: windowless message sets centring on.
        style.centered = m.centered || ((is_parfait || is_aozora_only) && !window);
        style.center_from = m.center_from;
        if (MessageText::exe_codes()) { // ruby size group, System.dat 448-450
            style.ruby_w = profile().number(448, 10);
            style.ruby_h = profile().number(449, 10);
            style.ruby_gap = profile().number(450, 0);
        }
        if (m.outline_override >= 0) style.outline = m.outline_override;
        // マジこい！ @fNN (0x467380) and Aozora/Parfait default 6 frames / per-glyph @fNN (0x4313e0 / 0x4267e0):
        // each glyph fades in over its own fade_frames from when it shows; do not snap final glyphs when typing ends naturally.
        std::vector<float> alphas;
        bool want_fade = (is_parfait || is_aozora_only)
            ? (!typing_forced_done_ && !typing_read_at_once_ && !fast() && !char_times_.empty())
            : (MessageText::exe_codes() && m.fade_override > 1 && typing_);
        if (want_fade) {
            int def_fade = (is_parfait || is_aozora_only) ? 6 : m.fade_override;
            bool any_fading = false;
            alphas.assign(m.text.size(), 1.0f);
            for (size_t i = m.shown_before; i < m.text.size() && i < char_times_.size(); ++i) {
                int ff = (i < m.fade_overrides.size() && m.fade_overrides[i] > 0) ? m.fade_overrides[i] : def_fade;
                if (ff <= 1) continue;
                double fade_ms = ff * 1000.0 / 60.0;
                float a = static_cast<float>(std::clamp((now_ - type_start_ - char_times_[i]) / fade_ms, 0.0, 1.0));
                alphas[i] = a;
                if (a < 0.999f) any_fading = true;
            }
            if (!any_fading) alphas.clear();
        }
        // Per-glyph @iNN colour overrides (Aozora 0x430560:2373 / Parfait 0x427080:621, including @k + append_message).
        std::vector<GlyphColor> gcolors;
        if ((is_aozora_only || is_parfait) && !m.color_overrides.empty()) {
            gcolors.resize(m.text.size());
            for (size_t i = 0; i < m.text.size(); ++i) {
                int cid = (i < m.color_overrides.size() && m.color_overrides[i] >= 0) ? m.color_overrides[i]
                                                                                      : scene.speaker_char;
                TextStyle tmp = style;
                apply_text_gradient(tmp, char_font_colour(cid));
                gcolors[i] = {tmp.top, tmp.bottom};
            }
        }
        draw_text(list, m.text, m.sizes, style, text_x, text_y, visible, 1, 0, m.rubies.empty() ? nullptr : &m.rubies,
                  alphas.empty() ? nullptr : &alphas, gcolors.empty() ? nullptr : &gcolors);
    }
    if (!window) return;

    // The click-wait icon (0x45efe0) at the window + columns 126 / 127 with its own alpha; the read
    // mark on a line read before at the window + 129 / 130 with the window's opacity (+0x90).
    // Aozora CModeIcon (0x424c30): MessageIcon.ani anim 0/1 click-wait, anim 2 @p/unvoiced-@t mark, anim 3 read mark.
    bool read = scene.message_was_read;
    if (wait_icon_.alpha > 0 && !((is_aozora_only || is_parfait) && auto_)) {
        if (is_aozora) {
            int wf = spm_frame("MessageIcon.ani", read ? 1 : 0, wait_icon_.ticks[read ? 1 : 0]);
            if (wf >= 0) draw_spm(list, "MessageIcon.ani", wf, wx + l.wait_anim_x, wy + l.wait_anim_y, wait_icon_.alpha / 256.0);
        } else {
            draw_interface_anim(list, read ? l.wait_anim_read : l.wait_anim, wait_icon_.ticks[read ? 1 : 0],
                                wx + l.wait_anim_x, wy + l.wait_anim_y, wait_icon_.alpha / 256.0);
        }
    }
    if ((is_aozora_only || is_parfait) && !auto_ && typing_ && hold_since_ >= 0 && !hold_voice_ && visible > 0) {
        // Aozora CModeIcon (0x424c30) & Parfait (0x42041d/0x420552): MessageIcon.ani anim 2 pulsing 0<->256 by +-8/frame.
        int64_t f = (now_ - hold_since_) * 60 / 1000;
        int phase = static_cast<int>((f * 8) % 512);
        double pulse = (phase <= 256 ? phase : 512 - phase) / 256.0;
        auto runs = layout_text(m.text, m.sizes, style, m.rubies.empty() ? nullptr : &m.rubies);
        double lx = text_x, ly = text_y + style.font_size;
        for (const auto& run : runs) {
            if (run.start >= visible) break;
            int cnt = std::min(static_cast<int>(run.text.size()), visible - run.start);
            double rx = run.x;
            for (int k = 0; k < cnt; ++k) {
                char32_t ch = run.text[k];
                rx += (ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) || ch == 0xA5 || ch == 0x203E) ? run.w / 2 : run.w;
            }
            lx = text_x + rx;
            ly = text_y + run.y + run.h;
        }
        int pf = spm_frame("MessageIcon.ani", 2, 0);
        // Parfait frame 6 already embeds dest y = -21..0; Aozora's needs -21 offset.
        if (pf >= 0) draw_spm(list, "MessageIcon.ani", pf, lx, is_parfait ? ly : (ly - 21), pulse);
    }
    if (is_parfait) {
        // Parfait ModeIcon.ani anim 2 (0x420475 / 0x4205c3): read mark at MsgWin + (0x2c6, 0) = (710, 0).
        if (read_mark_alpha_ > 0) {
            int rf = spm_frame("ModeIcon.ani", 2, 0);
            if (rf >= 0) draw_spm(list, "ModeIcon.ani", rf, wx + 710, wy, read_mark_alpha_ / 256.0);
        }
    } else if (read) {
        if (is_aozora_only) {
            int rf = spm_frame("MessageIcon.ani", 3, 0);
            if (rf >= 0) draw_spm(list, "MessageIcon.ani", rf, wx + l.wait_icon_x, wy + l.wait_icon_y, frame_alpha);
        } else {
            draw_interface_anim(list, l.read_mark_anim, 0, wx + l.wait_icon_x, wy + l.wait_icon_y, settings_.window_opacity);
        }
    }

    // Auto / skip mode bar (see mode_bar): the bar, its pin and close buttons, and the speed
    // slider's knob on its track.
    if (mode_slide_ > 0) {
        bool was_skip = skip_;
        skip_ = mode_bar_skip_; // the bar sliding out keeps its kind
        ModeBar b = mode_bar();
        skip_ = was_skip;
        double c = static_cast<double>(mode_slide_) / BarFrames();
        b.y += b.height * (1 - c);
        if (profile().generation != Generation::Majikoi) aozora_draw_bar(*this, list, 2, c, mode_bar_pinned_[0], settings_.auto_speed);
    }
    if (mode_slide_ > 0 && profile().generation == Generation::Majikoi) {
        bool was_skip = skip_;
        skip_ = mode_bar_skip_;
        ModeBar b = mode_bar();
        skip_ = was_skip;
        double c = static_cast<double>(mode_slide_) / BarFrames();
        b.y += b.height * (1 - c);
        draw_frame(list, b.frame, b.x, b.y, c);
        for (int row : {b.row, b.row + 1}) {
            Json d = engine_.button(row);
            if (profile().generation == Generation::Majikoi)
                bar_exe_button(row).draw(*this, list, b.x + d["X"].as_double(), b.y + d["Y"].as_double(),
                                         row != b.row || mode_bar_pinned_[mode_bar_skip_ ? 1 : 0], static_cast<int>(256 * c));
            else
                draw_frame(list, d["On"].as_int(-1), b.x + d["X"].as_double(), b.y + d["Y"].as_double(), c);
        }
        Json slider = engine_.button(b.row + 2);
        // Rows 32 / 35: the auto speed (0..32) or the skip speed (0..8).
        double speed = mode_bar_skip_ ? settings_.skip_speed / 8.0 : settings_.auto_speed / 32.0;
        draw_frame(list, slider["On"].as_int(-1), b.x + slider["X"].as_double() + std::clamp(speed, 0.0, 1.0) * slider["Width"].as_double(),
                   b.y + slider["Y"].as_double(), c);
    }
    if (control_slide_ > 0) draw_bar(list, control_bar_x(), 52, active_control_buttons(), bar_hover_, static_cast<double>(control_slide_) / BarFrames());
}

int Game::virtual_frame_for(const std::string& file, int frame, const std::string& mask_file, bool keyed) {
    VirtualFrameKey key{file, frame, mask_file, keyed};
    if (auto it = virtual_frame_ids_.find(key); it != virtual_frame_ids_.end()) return it->second;

    std::vector<Engine::Piece> pieces;
    if (frame >= 0) {
        pieces = spm_pieces(file, frame);
    } else {
        AssetRef ref = engine_.find(file, {"System", "Visual", "Bg"});
        int w = 0, h = 0;
        if (ref.valid() && engine_.size_of(ref, w, h) && w > 0 && h > 0) {
            Engine::Piece p;
            p.ref = ref;
            p.sx = 0; p.sy = 0; p.sw = w; p.sh = h;
            p.dx = 0; p.dy = 0; p.dw = w; p.dh = h;
            if (!mask_file.empty()) p.mask = engine_.find(mask_file, {"System", "Visual", "Bg"});
            p.keyed = keyed && !p.mask.valid();
            pieces.push_back(std::move(p));
        }
    }
    if (pieces.empty()) return -1;
    int id = next_virtual_frame_++;
    virtual_frame_ids_[key] = id;
    frame_pieces_[id] = std::move(pieces);
    return id;
}

int Game::resolve_legacy_interface(int anim, int64_t ticks) {
    if (profile().generation == Generation::Majikoi) return -1;
    const auto& p = profile();
    const auto& l = p.layout;

    // Choices (SelectMenu.ani: 0..2 normal box L/M/R, 3..5 hover glow L/M/R)
    for (int k = 0; k < 6; ++k) {
        if (anim == p.number(245 + k, 80 + k))
            return virtual_frame_for("SelectMenu.ani", k);
    }

    // TitleBar banners (Save, Load, Config, CG, Music, Replay, Event)
    for (int k = 0; k < 7; ++k) {
        if (anim == p.number(237 + k, 72 + k))
            return virtual_frame_for("TitleBar.ani", k);
    }

    // ScrollBar (Aozora: 0..2 track, 3..5 thumb T/M/B, 6..7 arrows; Parfait: 0 track, 1..3 thumb T/M/B, 4..5 arrows)
    if (const SpmFile* sb = engine_.load_spm("ScrollBar.ani"); sb && !sb->frames.empty()) {
        bool aoz = sb->frames.size() >= 8;
        if (anim == p.number(180, 26)) return virtual_frame_for("ScrollBar.ani", aoz ? 1 : 0);
        if (anim == p.number(181, 27)) return virtual_frame_for("ScrollBar.ani", aoz ? 3 : 1);
        if (anim == p.number(182, 28)) return virtual_frame_for("ScrollBar.ani", aoz ? 4 : 2);
        if (anim == p.number(183, 29)) return virtual_frame_for("ScrollBar.ani", aoz ? 5 : 3);
        if (anim == p.number(184, 30)) return virtual_frame_for("ScrollBar.ani", aoz ? 6 : 4);
        if (anim == p.number(185, 31)) return virtual_frame_for("ScrollBar.ani", aoz ? 7 : 5);
    }

    // Backlog box & voice button (BackLog.ani)
    if (const SpmFile* bl = engine_.load_spm("BackLog.ani"); bl && bl->frames.size() >= 11) {
        bool is_parfait = profile().generation == Generation::Parfait;
        if (anim == l.backlog_top_anim || anim == l.backlog_cursor_top_anim)
            return virtual_frame_for("BackLog.ani", 0);
        if (anim == l.backlog_middle_anim || anim == l.backlog_cursor_middle_anim)
            return virtual_frame_for("BackLog.ani", is_parfait ? 6 : 1);
        if (anim == l.backlog_bottom_anim || anim == l.backlog_cursor_bottom_anim)
            return virtual_frame_for("BackLog.ani", is_parfait ? 1 : 2);
        if (anim == l.backlog_voice_anim) {
            int f = spm_frame("BackLog.ani", is_parfait ? 1 : 3, ticks);
            return virtual_frame_for("BackLog.ani", f >= 0 ? f : (is_parfait ? 7 : 3));
        }
    }

    // Save/Load slot panels (Aozora SaveMenu.ani 0/1; Parfait SaveMenu.bmp + -msk.fil)
    if (anim == p.number(203, 42) || anim == p.number(204, 43)) {
        bool prot = anim == p.number(204, 43);
        int f = virtual_frame_for("SaveMenu.ani", prot ? 1 : 0);
        if (f >= 0) return f;
        return virtual_frame_for("SaveMenu.bmp", -1, "SaveMenu-msk.fil");
    }

    // Save/Load slot numbers (SaveMenuNo.ani 0..9 / 10..19)
    for (int d = 0; d < 10; ++d) {
        if (anim == p.number(205 + d, 44 + d)) return virtual_frame_for("SaveMenuNo.ani", d);
        if (anim == p.number(215 + d, 54 + d)) return virtual_frame_for("SaveMenuNo.ani", 10 + d);
    }

    // AUTO label (SaveMenuNo.ani frame 20), NEW icon (NewIcon.ani frame 0) & NoData
    if (anim == p.number(225, 64)) return virtual_frame_for("SaveMenuNo.ani", 20);
    if (anim == p.number(227, 66)) return virtual_frame_for("NewIcon.ani", 0);
    if (anim == p.number(228, 67)) return virtual_frame_for("NoData.bmp", -1);

    // HelpChip 9-slice popup box (HelpChip.ani 0..8)
    for (int k = 0; k < 9; ++k) {
        if (anim == p.number(251 + k, 86 + k))
            return virtual_frame_for("HelpChip.ani", k);
    }

    // TabBar (Save/Load = frame 1, Config = frame 0)
    if (anim == p.number(201, 37)) return virtual_frame_for("TabBar.ani", 1);
    if (anim == p.number(202, 38)) return virtual_frame_for("TabBar.ani", 0);

    // SaveBar, ControlBar & SystemBar backgrounds
    if (anim == p.number(188, 33)) {
        int f = virtual_frame_for("SaveBar.png", -1);
        return f >= 0 ? f : virtual_frame_for("SaveBar.bmp", -1, "SaveBar-msk.fil");
    }
    if (anim == 52) {
        int f = virtual_frame_for("ControlBar.png", -1);
        return f >= 0 ? f : virtual_frame_for("ControlBar.bmp", -1, "ControlBar-msk.fil");
    }
    if (anim == 54) {
        int f = virtual_frame_for("SystemBar.png", -1);
        return f >= 0 ? f : virtual_frame_for("SystemBar.bmp", -1, "SystemBar-msk.fil");
    }

    // ConfirmWindow (Parfait CheckWindow1..4.bmp + -msk.fil; Aozora CheckWindow01..06.png)
    for (int t = 0; t < 9; ++t) {
        if (anim == p.number(154 + t, 9 + t)) {
            if (profile().generation == Generation::Parfait) {
                // Parfait CheckWindow (0x406b75..0x406c58): 0=save (1), 1=load (2), 7=title (3), 8=quit (4).
                int idx = (t == 0) ? 1 : (t == 1) ? 2 : (t == 7) ? 3 : 4;
                char bmp[32], msk[32];
                snprintf(bmp, sizeof(bmp), "CheckWindow%d.bmp", idx);
                snprintf(msk, sizeof(msk), "CheckWindow%d-msk.fil", idx);
                return virtual_frame_for(bmp, -1, msk);
            } else {
                // Aozora CCheckWindow (0x4041a0): 0=Save(1), 1=Load(2), 5=PrevChoice(3), 6=NextChoice(4), 7=Title(5), 8=Exit(6).
                int idx = (t == 0) ? 1 : (t == 1) ? 2 : (t == 5) ? 3 : (t == 6) ? 4 : (t == 7) ? 5 : 6;
                char png[32];
                snprintf(png, sizeof(png), "CheckWindow%02d.png", idx);
                return virtual_frame_for(png, -1);
            }
        }
    }

    // ConfigMenu page backgrounds (Aozora ConfigMenu01..04.png; Parfait single tall ConfigMenu.bmp on page 0)
    for (int page = 0; page < 4; ++page) {
        if (anim == p.number(233 + page, 68 + page)) {
            char png[32];
            snprintf(png, sizeof(png), "ConfigMenu%02d.png", page + 1);
            int f = virtual_frame_for(png, -1);
            if (f >= 0) return f;
            return page == 0 ? virtual_frame_for("ConfigMenu.bmp", -1) : -1;
        }
    }

    // Extras mode item boxes: CG (231), Replay (233), Music (235), Event (236)
    if (anim == p.number(268, 231) || anim == p.number(270, 233)) {
        int f = virtual_frame_for("ExtraModeCGThumbnail.png", -1);
        return f >= 0 ? f : virtual_frame_for("ExtraModeCGThumbnail.bmp", -1);
    }
    if (anim == p.number(272, 235)) {
        int f = virtual_frame_for("ExtraModeBGMThumbnail.png", -1);
        return f >= 0 ? f : virtual_frame_for("ExtraModeBGMThumbnail.bmp", -1, "ExtraModeBGMThumbnail-msk.fil");
    }
    if (anim == p.number(273, 236)) {
        return virtual_frame_for("ExtraModeEventThumbnail.png", -1);
    }

    return -1;
}

int Game::interface_frame(int anim, int64_t ticks) {
    const SpmAnimation* a = engine_.spm_animation(InterfaceSpm, anim);
    if (a) return a->frame_at(ticks, true);
    return resolve_legacy_interface(anim, ticks);
}

void Game::draw_frame_clipped(DrawList& list, int frame, double x, double y, double clip_top, double clip_bottom,
                              double opacity) {
    for (const auto& p : frame_pieces(frame)) {
        double top = y + p.dy, y0 = std::max(top, clip_top), y1 = std::min(top + p.dh, clip_bottom);
        if (y1 <= y0 || p.dh <= 0) continue;
        double scale = p.sh / p.dh;
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy + (y0 - top) * scale);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>((y1 - y0) * scale);
        item.x = static_cast<float>(x + p.dx); item.y = static_cast<float>(y0);
        item.w = static_cast<float>(p.dw); item.h = static_cast<float>(y1 - y0);
        item.opacity = static_cast<float>(opacity);
    }
}

// An entry's box as 0x465a10 draws it: the middle frame repeated down from below the top frame to
// above the bottom frame, the last copy cut there (a clip rectangle, 0x465b92), then the top and
// bottom frames.
void Game::draw_backlog_box(DrawList& list, int top, int middle, int bottom, double y, double height, double opacity) {
    double tw, th, mw, mh, bw, bh;
    frame_size(top, tw, th);
    frame_size(middle, mw, mh);
    frame_size(bottom, bw, bh);
    double from = y + th, to = y + height - bh;
    if (mh > 0)
        for (double ty = from; ty < to; ty += mh) draw_frame_clipped(list, middle, 0, ty, from, to, opacity);
    draw_frame(list, top, 0, y, opacity);
    draw_frame(list, bottom, 0, to, opacity);
}

// The system-screen backdrop (0x45ed10): colour from sliders 86-88 ([0x632acc-0x632ad4], default
// System.dat columns 19-21), then Interlace.png, each at sliders 90-91 ([0x632ad8-0x632adc],
// default columns 22-23) × 8 × the counter (0x41e050: alpha × pos / frames).
void Game::draw_backdrop(DrawList& list) {
    if (backdrop_ <= 0) return;
    int back = backdrop_frames();
    auto rgb = [&](int row) {
        int v = static_cast<int>(std::lround(settings_.slider(row) * 16));
        return static_cast<uint32_t>(std::clamp(v * 16, 0, 255));
    };
    int back_alpha = static_cast<int>(std::lround(settings_.slider(90) * 32));
    int interlace_alpha_cfg = static_cast<int>(std::lround(settings_.slider(91) * 32));
    int fill_alpha = back_alpha * 8 * backdrop_ / back;
    if (fill_alpha > 0)
        fill(list, 0, 0, ScreenWidth, ScreenHeight,
             static_cast<uint32_t>(std::min(fill_alpha, 255)) << 24 | rgb(86) << 16 | rgb(87) << 8 | rgb(88));
    int interlace_alpha = interlace_alpha_cfg * 8 * backdrop_ / back;
    if (AssetRef il = engine_.find("Interlace.png", {"System"}); il.valid() && interlace_alpha > 0)
        draw_texture(list, {il.archive, il.file, false, {}}, 0, 0, ScreenWidth, ScreenHeight, interlace_alpha / 256.0);
}

void Game::draw_backlog(DrawList& list) {
    auto draw_bar = [&] {
        if (backlog_bar_)
            backlog_bar_->draw(list, static_cast<double>(backlog_bar_slide_) / ScrollBar::SlideFrames(),
                               backlog_bar_pulse_ + ScrollBar::SlideFrames());
    };
    if (!backlog_shown_) {
        draw_bar();
        return;
    }
    const GameProfile::Layout& l = layout();
    // The entries' box and voice icon at the entry's counter; the pointer box at its own counter
    // (0x465a10). The text is its own CString (0x469820), drawn at its counter × 256 / 6: up a
    // frame after it is made (state 3), down after the backlog closes (state 6).
    int fade = backlog_entry_frames();
    double opacity = static_cast<double>(256 * backlog_fade_ / fade) / 256;
    double text_opacity = static_cast<double>(256 * backlog_text_fade_ / BacklogTextFrames) / 256;
    TextStyle style = backlog_style(l);
    // Each entry steps its voice icon's animation once when made and once a frame after (0x4659df).
    int64_t ticks = now_ * 60 / 1000 - backlog_opened_frame_ + 1;
    for (size_t i = 0; i < backlog_.size(); ++i) {
        const auto& e = backlog_[i];
        double y = e.y - backlog_scroll_;
        if (y >= ScreenHeight || y + e.height < 0) continue; // 0x465a44
        draw_backlog_box(list, interface_frame(l.backlog_top_anim), interface_frame(l.backlog_middle_anim),
                         interface_frame(l.backlog_bottom_anim), y, e.height, opacity);
        if (e.cursor > 0)
            draw_backlog_box(list, interface_frame(l.backlog_cursor_top_anim), interface_frame(l.backlog_cursor_middle_anim),
                             interface_frame(l.backlog_cursor_bottom_anim), y, e.height,
                             static_cast<double>(256 * e.cursor / fade) / 256);
        if (!e.voice.empty() && l.backlog_voice_x >= 0) {
            double vy = l.backlog_voice_y < 0 ? std::trunc(e.height / 2) : l.backlog_voice_y;
            draw_frame(list, interface_frame(l.backlog_voice_anim, ticks), l.backlog_voice_x, y + vy, opacity);
        }
        draw_text(list, utf8_to_utf32(e.text), e.sizes, style, l.backlog_text_x, y + 11 + GlyphTop, 1 << 30, text_opacity);
    }
    draw_bar();
}

void Game::draw_overlay(DrawList& list) {
    // 簡易ヘルプ: Aozora uses HelpChip.ani 9-slice with 6-frame zoom/fade and cyan text (0x40ff30 / 0x40fb00).
    if (engine_.is_open() && profile().generation == Generation::Aozora) {
        int ao_deco = settings_.option(144) > 0 ? 1 : settings_.option(147) > 0 ? 0 : 2;
        int gw = layout().aozora_size_groups[9][0] > 0 ? layout().aozora_size_groups[9][0] : 14;
        int gh = layout().aozora_size_groups[9][1] > 0 ? layout().aozora_size_groups[9][1] : 17;
        for (const auto& hc : help_chips_) {
            int c = std::clamp(hc.c, 0, 21);
            bool still = !hc.closing && hc.step == 0;
            int scale = still ? 0x100 : (0x120 - (c << 5) / 21);
            double a = still ? 1.0 : ((c << 8) / 21) / 256.0;
            if (a <= 0) continue;
            screen_ui::info_chip(*this, list, static_cast<int>(hc.x0 + hc.w * 0.5),
                                 static_cast<int>(hc.y0 + hc.h * 0.5), static_cast<int>(hc.w),
                                 static_cast<int>(hc.h), scale, a);
            TextStyle s;
            s.font_size = gh;
            s.char_width = gw;
            s.max_row_width = ScreenWidth;
            s.outline = 0;
            s.gradient = false;
            s.bold = false;
            s.aozora_shadow = true;
            s.parfait_deco = ao_deco;
            s.top = s.bottom = 0xFF00FFFFu; // cyan (CHelpChip::Init 0x40ff30)
            draw_text(list, hc.text, s, hc.x0 + 8.0, hc.y0 + 4.0 + GlyphTop, a);
        }
    } else if (!help_text_.empty()) {
        TextStyle s;
        s.font_size = 16;
        s.char_width = 15;
        s.max_row_width = 760;
        s.outline = 0;
        s.gradient = false;
        s.bold = false;
        s.top = s.bottom = 0xFFFFFFFF;
        double w = text_width(utf8_to_utf32(help_text_), s) + 14, h = 25;
        double x = std::clamp(help_x_ - 35, 0.0, ScreenWidth - w);
        double y = help_y_ + 24 + h > ScreenHeight ? help_y_ - h - 6 : help_y_ + 24;
        fill(list, x + 3, y + 3, w, h, 0x80000000);
        fill(list, x, y, w, h, 0xFFFFF4D0);
        fill(list, x + 1, y + 1, w - 2, h - 2, 0xE60C0C0C);
        draw_text(list, help_text_, s, x + 7, y + 4);
    }
    draw_info(list);
    draw_bgm_toast(list);
    draw_day_window(list);
    if (!status_text_.empty() && now_ < status_until_) {
        TextStyle s;
        s.font_size = 12;
        s.char_width = 12;
        s.max_row_width = 780;
        s.outline = 0;
        s.gradient = false;
        s.bold = false;
        s.top = s.bottom = 0xFFDDDDDD;
        double w = text_width(utf8_to_utf32(status_text_), s) + 16;
        fill(list, ScreenWidth - 8 - w, 8, w, 22, 0xA0000000);
        draw_text(list, status_text_, s, ScreenWidth - w, 13);
    }
}

// --- Movies (0x00e) ---

void Game::start_movie(const std::string& file, int volume) {
    end_movie_quietly_ = false;
    movie_volume_ = volume;
    if (profile().generation == Generation::Majikoi && fast()) { // Majikoi 0x44f46a skips on fast; Aozora 0x41f450 does not
        schedule(1);
        return;
    }
    std::string dir = engine_.game_dir();
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\') dir += '/';
    std::string path = dir + "Movie/" + file;
    std::error_code ec;
    if (!std::filesystem::exists(std::filesystem::u8path(path), ec) &&
        std::filesystem::exists(std::filesystem::u8path(dir + file), ec))
        path = dir + file;
    movie_loading_ = std::async(std::launch::async, [path] { return Movie::open(path); });
}

void Game::update_movie() {
    if (movie_loading_.valid() && movie_loading_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        movie_ = movie_loading_.get();
        if (end_movie_quietly_ || waiting_ != WaitKind::Movie) { // skipped while it was opening
            movie_.reset();
            return;
        }
        if (!movie_) {
            status("Cannot play Movie/" + engine_.scene().movie_file);
            schedule(1);
            return;
        }
        engine_.set_movie_sound(&movie_->wave());
        int start_ms = std::max(0, engine_.scene().movie_start_ms);
        movie_start_ = now_ - start_ms;
        if (!movie_->wave().empty()) {
            Json j = Json::object();
            j["Op"] = "play";
            j["Channel"] = "movie";
            j["Archive"] = "@movie";
            j["File"] = engine_.scene().movie_file;
            // Aozora (0x425330) & Parfait (0x434730): movie volume is vol/100 directly (no bgm_volume factor).
            double mv = profile().generation == Generation::Majikoi
                ? static_cast<double>(settings_.bgm_volume * movie_volume_ / 100.0)
                : static_cast<double>(movie_volume_ / 100.0);
            j["Volume"] = mv;
            j["Loop"] = false;
            j["FadeMs"] = 0;
            request(j);
            if (start_ms > 0) audio_.seek_ms("movie", start_ms);
        }
    }
    if (!movie_) return;
    movie_->advance(now_ - movie_start_);
    if (movie_->ended()) end_movie();
}

void Game::end_movie() {
    if (movie_loading_.valid()) { // still opening: dropped when it is ready
        end_movie_quietly_ = true;
    }
    if (movie_) {
        Json j = Json::object();
        j["Op"] = "stop";
        j["Channel"] = "movie";
        j["FadeMs"] = 0;
        request(j);
        engine_.set_movie_sound(nullptr);
        movie_.reset();
    }
    movie_start_ = -1;
    if (waiting_ == WaitKind::Movie) continue_vm();
}

// Black, and the picture as large as it fits (1280 x 720 → 800 x 450 in the middle).
void Game::draw_movie(DrawList& list) {
    fill(list, 0, 0, ScreenWidth, ScreenHeight, 0xFF000000, DrawWorld);
    if (!movie_ || movie_->serial() == 0) return;
    double scale = std::min(static_cast<double>(ScreenWidth) / movie_->width(), static_cast<double>(ScreenHeight) / movie_->height());
    double w = movie_->width() * scale, h = movie_->height() * scale;
    DrawItem& item = list.add(DrawKind::Sprite);
    item.texture = MovieTexture;
    item.flags = DrawWorld;
    item.sx = 0; item.sy = 0;
    item.sw = static_cast<float>(movie_->width());
    item.sh = static_cast<float>(movie_->height());
    item.x = static_cast<float>((ScreenWidth - w) / 2);
    item.y = static_cast<float>((ScreenHeight - h) / 2);
    item.w = static_cast<float>(w);
    item.h = static_cast<float>(h);
    item.opacity = 1;
}

bool Game::movie_frame(const uint8_t** bgra, int* width, int* height, int* serial) const {
    if (!movie_ || movie_->serial() == 0) return false;
    *bgra = movie_->bgra().data();
    *width = movie_->width();
    *height = movie_->height();
    *serial = movie_->serial();
    return true;
}

const DrawList& Game::draw() {
    list_.clear();
    if (!engine_.is_open()) {
        draw_overlay(list_);
        return list_;
    }
    if (panic_mode_) {
        std::string bmp = profile().text(7, "PanicMode.bmp");
        AssetRef ref = engine_.find(bmp, {"System"});
        if (!ref.valid()) ref = engine_.find("Fake.bmp", {"System"}); // Parfait Re-order (0x411810)
        if (ref.valid()) {
            draw_texture(list_, {ref.archive, ref.file, false, {}}, 0, 0, ScreenWidth, ScreenHeight, 1.0);
        } else {
            fill(list_, 0, 0, ScreenWidth, ScreenHeight, 0xFFFFFFFF);
        }
        if (profile().generation != Generation::Majikoi && panic_blink_ < 32)
            fill(list_, 3, 41, 1, 18, 0xFF000000); // Aozora 0x410750 / Parfait 0x411c00: Notepad blinking caret (3, 41..58)
        return list_;
    }
    if (waiting_ == WaitKind::Movie) {
        draw_movie(list_);
        draw_overlay(list_);
        if (profile().generation == Generation::Majikoi) draw_cursor(list_); // Aozora 0x4107c0 / Parfait: no cursor over movie
        return list_;
    }
    draw_world(list_);
    draw_second_pass(list_, false);
    draw_message(list_);
    draw_second_pass(list_, true);
    draw_notice_box(list_);
    if (profile().generation == Generation::Aozora)
        aozora_draw_event_chip(*this, list_, engine_.scene().aozora_event_chip, engine_.scene().aozora_event_chip_x,
                               engine_.scene().aozora_event_chip_y);
    if (system_slide_ > 0) draw_bar(list_, system_bar_x(), 54, active_system_buttons(), system_hover_, static_cast<double>(system_slide_) / BarFrames());
    if (save_bar_slide_ > 0) draw_save_bar(list_);
    draw_backdrop(list_);
    draw_backlog(list_);
    draw_choices(list_);
    for (auto& s : closing_screens_) s->draw(list_);
    if (screen_) screen_->draw(list_);
    draw_confirm(list_);
    draw_overlay(list_);
    if (exiting_) draw_exit(list_);
    else draw_cursor(list_);
    return list_;
}

void Game::begin_exit() {
    engine_.save_global();
    save_settings();
    if (profile().generation == Generation::Majikoi || !engine_.is_open()) {
        finish_exit();
        return;
    }
    if (exiting_) return;
    exiting_ = true;
    exit_sent_ = false;
    exit_c_ = 0;
    exit_step_ = 64; // Aozora 0x40b890 / Parfait 0x40e030: 64-frame decelerating counter (total 0x820 = 2080)
    exit_frame_ = -1;
    hide_help();
    audio_.stop("voice", 0);
    int fade_ms = profile().generation == Generation::Parfait ? 2000 : 1500;
    audio_.stop("bgm", fade_ms);
    audio_.stop("bgm2", fade_ms);
    if (profile().generation == Generation::Aozora) play_system_voice(15);       // Aozora.exe 0x411c40 / 0x41f3f0
    else if (profile().generation == Generation::Parfait) play_system_voice(14); // Parfait.exe 0x4125fa / 0x428977
}

void Game::finish_exit() {
    if (exit_sent_) return;
    exit_sent_ = true;
    Json q = Json::object();
    q["Op"] = "quit";
    request(q);
}

void Game::draw_exit(DrawList& list) {
    double frac = std::clamp(exit_c_ / 2080.0, 0.0, 1.0);
    fill(list, 0, 0, ScreenWidth, ScreenHeight, static_cast<uint32_t>(std::lround(frac * 255.0)) << 24);
    if (profile().generation == Generation::Aozora) {
        // Aozora CExit::Draw (0x40b8e0): Exit.png at (W - w * c / 2080 - 6, H - h - 6), alpha c / 2080.
        AssetRef ref = engine_.find("Exit.png", {"System"});
        int w = 0, h = 0;
        if (ref.valid() && engine_.size_of(ref, w, h)) {
            double x = ScreenWidth - w * frac - 6.0;
            double y = ScreenHeight - h - 6.0;
            draw_asset(list, "Exit.png", "", x, y, frac, 0x80);
        }
    } else if (profile().generation == Generation::Parfait) {
        // Parfait CExit::Draw (0x40e0f0): Exit.bmp at (0x318 - w * t / 2080, 0x250 - h), shadow (+2,+2) 0x200 + main 0x100.
        AssetRef ref = engine_.find("Exit.bmp", {"System"});
        int w = 0, h = 0;
        if (ref.valid() && engine_.size_of(ref, w, h)) {
            double x = 0x318 - w * frac;
            double y = 0x250 - h;
            draw_asset(list, "Exit.bmp", "", x + 2.0, y + 2.0, frac, 0x200, 0, true);
            draw_asset(list, "Exit.bmp", "", x, y, frac, 0x100, 0, true);
        }
    }
}

void Game::request(Json event) {
    const Json& e = event; // read without adding keys
    const std::string op = e["Op"].as_string();
    if (op == "sysse") {
        play_system_se(e["Id"].as_int());
        return;
    }
    const std::string channel = e["Channel"].as_string();
    int fade = e["FadeMs"].as_int();
    if (op == "play") {
        // Voice mute switch per character: Majikoi (0x46c3b0: rows 244+sw), Aozora (0x42fe60: rows 199..210),
        // Parfait (0x427080:764: 0xa640 + sw*4, default 1). Returns before releasing the previous voice.
        if (int sw = e["VoiceSwitch"].is_null() ? -1 : e["VoiceSwitch"].as_int(); sw >= 0) {
            bool muted = false;
            if (profile().generation == Generation::Aozora) {
                auto it = settings_.options.find(0x20000 + 199 + sw);
                muted = (it != settings_.options.end() && it->second == 0);
            } else if (profile().generation == Generation::Parfait) {
                auto it = settings_.options.find(0x40000 + 0xa640 + sw * 4);
                muted = (it != settings_.options.end() && it->second == 0);
            } else {
                muted = (settings_.option(244 + sw) == 0);
            }
            if (muted) return;
        }
        if (e["IfIdle"].as_bool() && audio_.is_playing(channel)) return; // Aozora 0x0bc (0x41e790)
        auto data = engine_.read_file(e["Archive"].as_string(), e["File"].as_string());
        int64_t loop_start = e["LoopStart"].is_null() ? 0 : static_cast<int64_t>(e["LoopStart"].as_int());
        int64_t start_sample = e["StartSample"].is_null() ? 0 : static_cast<int64_t>(e["StartSample"].as_int());
        float start_vol = e["StartVolume"].is_null() ? -1.0f : static_cast<float>(e["StartVolume"].as_double(-1.0));
        if (!data || !audio_.play(channel, std::move(*data), static_cast<float>(e["Volume"].as_double(1)),
                                  e["Loop"].as_bool(), fade, static_cast<float>(e["Pitch"].as_int(100)) / 100.0f,
                                  loop_start, start_sample, start_vol))
            fprintf(stderr, "[Audio] cannot play %s/%s on %s\n", e["Archive"].as_string().c_str(),
                    e["File"].as_string().c_str(), channel.c_str());
    } else if (op == "stop") {
        audio_.stop(channel, fade);
    } else if (op == "stopall") {
        audio_.stop_all();
    } else if (op == "setvolume") {
        audio_.set_volume(channel, static_cast<float>(e["Volume"].as_double(1)), fade);
    } else if (op == "pause") {
        audio_.set_paused(channel, true);
    } else if (op == "resume") {
        audio_.set_paused(channel, false);
    } else if (op == "master") {
        audio_.set_master(static_cast<float>(e["Volume"].as_double(1)));
    } else {
        events_.push_back(std::move(event));
    }
}

Json Game::take_events() {
    Json out = Json::array();
    for (auto& e : events_) out.push_back(std::move(e));
    events_.clear();
    return out;
}

// Commands from the frontend's menus: {"Op": ...}. Anything else goes to the engine (engine_call.cpp).
Json Game::call(const Json& r) {
    const std::string& op = r["Op"].as_string();
    Json ok = Json::object();
    ok["Ok"] = true;
    if (op == "StartScript") { start_script(r["File"].as_string(), r["Function"].as_int()); return ok; }
    if (op == "ToggleAuto") { toggle_auto(); return ok; }
    if (op == "ToggleSkip") { toggle_skip(); return ok; }
    if (op == "Backlog") { open_backlog(); return ok; }
    if (op == "OpenScreen") { // "Save", "Load" or "Config", as the bar buttons open them; "Extras" (Mode 0-3)
        std::string which = r["Screen"].as_string();
        if (which == "Save" && can_save()) screen_ = make_save_screen(*this, true);
        else if (which == "Load") screen_ = make_save_screen(*this, false);
        else if (which == "Config") screen_ = make_config_screen(*this);
        else if (which == "Extras") screen_ = make_extras_screen(*this, std::clamp(r["Mode"].as_int(0), 0, 3), 0xf, nullptr);
        return screen_ ? ok : Json();
    }
    if (op == "SaveSlot") { save_slot(r["Slot"].as_int()); return ok; }
    if (op == "Fonts") { // the frontend's system fonts, for rows 135 / 136
        fonts_.clear();
        for (const auto& f : r["List"].items()) fonts_.push_back(f.as_string());
        return ok;
    }
    if (op == "EditDone") { // the frontend's text box closed: {"Ok": entered, "Text": its text}
        auto done = std::move(edit_done_);
        edit_done_ = nullptr;
        if (done) done(r["Ok"].as_bool(), r["Text"].as_string());
        return ok;
    }
    if (op == "LoadSlot") { load_slot(r["Slot"].as_int()); return ok; }
    if (op == "SkipUnread") {
        settings_.options[Settings::SkipModeRow] = r["On"].as_bool() ? 0 : 1;
        save_settings();
        return ok;
    }
    if (op == "State") {
        Json j = Json::object();
        j["Open"] = engine_.is_open();
        j["Auto"] = auto_;
        j["Skip"] = skip_;
        j["SkipUnread"] = settings_.skip_unread();
        j["CanSave"] = can_save();
        return j;
    }
    if (op == "SupportReport") { // the support check's result; {"Pending": true} while it runs
        poll_support_check();
        if (support_report_.is_null()) {
            Json p = Json::object();
            p["Pending"] = support_future_.valid();
            return p;
        }
        return support_report_;
    }
    if (op == "SaveSettings") { save_settings(); return ok; }
    if (op == "ApplySettings") { apply_settings(); return ok; }
    if (op == "ScriptNames") return engine_.script_names();
    if (op == "Events") return engine_.events();
    return engine_.call(r);
}

} // namespace nexas
