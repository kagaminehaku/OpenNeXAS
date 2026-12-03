#include "game.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace nexas {

static std::string lower_ascii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(c < 0x80 ? std::tolower(c) : c); });
    return s;
}

// --- Tween ---

double Tween::at(int64_t now) const {
    if (ms <= 0 || now >= start + ms) return to;
    if (now <= start) return from;
    double t = static_cast<double>(now - start) / ms;
    if (easing == 1) t = t * t;
    else if (easing == 2) t = 1 - (1 - t) * (1 - t);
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
static constexpr double SpeakerDX = 168, SpeakerDY = 12;  // name, from the window

// A backlog entry's text is a text object of type 0x10: bit 4 → window-type entry 4 → size group 2,
// the message's own font (0x468f2f), column 121 wide (0x465706).
static TextStyle backlog_style(const GameProfile::Layout& l) {
    TextStyle s;
    s.char_width = l.font_width + l.font_spacing;
    s.row_pitch = l.font_height + l.line_gap;
    s.max_row_width = l.text_width;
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

const std::vector<Game::BarButton>& Game::system_buttons() {
    static const std::vector<BarButton> b = {
        {BarAction::Title, 25, 80, 134, 27}, {BarAction::Exit, 105, 80, 135, 28}, {BarAction::CloseMenu, 185, 80, 136, 29},
    };
    return b;
}

// --- Setup ---

Game::Game() = default;
Game::~Game() {
    if (engine_.is_open()) engine_.save_global();
}

bool Game::open(const std::string& game_dir, const std::string& save_dir, const std::string& settings_path) {
    settings_path_ = settings_path;
    settings_.load(settings_path);
    screen_.reset();
    closing_screens_.clear();
    stand_views_.clear();
    layer_views_.clear();
    ghosts_.clear();
    textures_.clear();
    texture_ids_.clear();
    frame_pieces_.clear();
    spm_pieces_.clear();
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
    apply_settings();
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
    Json master = Json::object();
    master["Op"] = "master";
    master["Volume"] = static_cast<double>(settings_.master_volume);
    request(master);
    if (!settings_.font.empty()) {
        Json f = Json::object();
        f["Op"] = "font";
        f["Name"] = settings_.font;
        request(f);
    }
    double bgm = engine_.set_volumes(settings_.bgm_volume, settings_.se_volume, settings_.voice_volume);
    Json vol = Json::object();
    vol["Op"] = "setvolume";
    vol["Channel"] = "bgm";
    vol["Volume"] = bgm;
    request(vol);
    Json full = Json::object();
    full["Op"] = "fullscreen";
    full["On"] = settings_.option(Settings::ScreenModeRow) != 2;
    request(full);
    update_cursor();
}

void Game::save_settings() { settings_.save(settings_path_); }

void Game::update_cursor() {
    int type = std::clamp(settings_.option(Settings::CursorRow), 0, 2);
    if (engine_.is_open() && engine_.scene().cursor_hidden) type = 3; // 0x012 (endings)
    if (type == cursor_type_) return;
    cursor_type_ = type;
    Json j = Json::object();
    j["Op"] = "cursor";
    j["Type"] = type; // 0 TYPE1 (katana, Mouse.png right cell), 1 TYPE2 (rapier, left cell), 2 the OS cursor, 3 none
    request(j);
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
    j["Effect"] = Engine::effect_to_json(k.effect);
    return j;
}

const std::vector<Engine::Piece>& Game::frame_pieces(int frame) {
    auto it = frame_pieces_.find(frame);
    if (it != frame_pieces_.end()) return it->second;
    ImageLayer layer;
    layer.file = InterfaceSpm;
    layer.frame = frame;
    return frame_pieces_[frame] = engine_.pieces(layer);
}

void Game::draw_frame(DrawList& list, int frame, double x, double y, double opacity, int32_t flags, const ImageEffect& effect) {
    for (const auto& p : frame_pieces(frame)) {
        ImageEffect e = effect.kind() || effect.flip_x() || effect.flip_y() ? effect : p.effect;
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, false, e});
        item.flags = flags;
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>(p.sh);
        item.x = static_cast<float>(x + p.dx); item.y = static_cast<float>(y + p.dy);
        item.w = static_cast<float>(p.dw); item.h = static_cast<float>(p.dh);
        item.opacity = static_cast<float>(opacity);
    }
}

const std::vector<Engine::Piece>& Game::spm_pieces(const std::string& file, int frame) {
    auto key = std::make_pair(file, frame);
    auto it = spm_pieces_.find(key);
    if (it != spm_pieces_.end()) return it->second;
    ImageLayer layer;
    layer.file = file;
    layer.frame = frame;
    return spm_pieces_[key] = frame >= 0 ? engine_.pieces(layer) : std::vector<Engine::Piece>{};
}

int Game::spm_frame(const std::string& file, int anim, int64_t ticks) {
    const SpmAnimation* a = engine_.spm_animation(file, anim);
    return a ? a->frame_at(ticks, true) : -1;
}

void Game::draw_spm(DrawList& list, const std::string& file, int frame, double x, double y, double opacity, int32_t blit,
                    uint32_t color) {
    for (const auto& p : spm_pieces(file, frame)) {
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, false, p.effect});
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
        item.texture = texture({p.ref.archive, p.ref.file, false, p.effect});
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
        item.texture = texture({p.ref.archive, p.ref.file, false, p.effect});
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>(p.sh);
        item.x = static_cast<float>(x); item.y = static_cast<float>(y);
        item.w = static_cast<float>(w); item.h = static_cast<float>(std::max(0.0, h));
        item.opacity = static_cast<float>(opacity);
    }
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

void Game::show_help(const std::string& text, double x, double y) {
    if (text.empty() || text == "0" || settings_.option(Settings::HelpRow) != 0) {
        help_text_.clear();
        return;
    }
    help_text_ = text;
    help_x_ = x;
    help_y_ = y;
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
    int64_t frame = now_ * 60 / 1000;
    const int n = menu_frames(8, 16), total = n * (n + 1) / 2;
    auto counter = [&](int64_t k) {
        int t = 0;
        for (int i = 0; i < k && i < n; ++i) t += n - i;
        return static_cast<double>(std::min(t, total)) / total;
    };
    for (auto it = infos_.begin(); it != infos_.end();) {
        Info& in = *it;
        if (in.closing < 0 && !in.sticky && frame - in.start >= n + 0x80) in.closing = frame;
        double f = in.closing >= 0 ? 1 - counter(frame - in.closing) : counter(frame - in.start);
        if (in.closing >= 0 && frame - in.closing >= n) {
            it = infos_.erase(it);
            continue;
        }
        int bytes = 0;
        for (char32_t ch : utf8_to_utf32(in.text)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
        double cw = p.number(464, 14), ch = p.number(465, 21);
        double w = cw * bytes / 2 + 12, h = ch + 8;
        double x0 = 32 * f - 32, x1 = w + 32 - 32 * f;
        double y0 = ScreenHeight - h / 2 - h / 2 * f, y1 = ScreenHeight - h / 2 + h / 2 * f;
        uint32_t box = ui_colour(p, 19);
        fill(list, x0, y0, x1 - x0, y1 - y0, static_cast<uint32_t>(0x80 * f) << 24 | box);
        uint32_t edge = static_cast<uint32_t>(std::min(255.0, 256 * f)) << 24 | box;
        fill(list, x0, y0, x1 - x0, 1, edge);
        fill(list, x0, y1 - 1, x1 - x0, 1, edge);
        fill(list, x0, y0, 1, y1 - y0, edge);
        fill(list, x1 - 1, y0, 1, y1 - y0, edge);
        TextStyle s;
        s.font_size = ch;
        s.char_width = cw;
        s.max_row_width = ScreenWidth;
        s.outline = 0;
        s.gradient = false;
        s.top = s.bottom = 0xFF000000u | in.colour;
        draw_text(list, in.text, s, 6, ScreenHeight - h + 4 + GlyphTop, f);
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
    return engine_.is_open() && waiting_ && (*waiting_ == WaitKind::Click || *waiting_ == WaitKind::Choice) &&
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
    choice_points_.clear();
    auto_ = skip_ = false;
    start_script("System.bin", 30); // resets the play-through and shows the title menu
}

void Game::continue_vm(std::optional<int> result) {
    timer_at_ = -1;
    if (result) engine_.resume(*result);
    else engine_.resume();
    waiting_.reset();

    engine_.vm().replay = playing_extra_; // 0x034: the event is not part of a play-through
    engine_.vm().screen_effect_speed = settings_.effect_speed(Settings::ScreenEffectRow);
    engine_.vm().stand_effect_speed = settings_.effect_speed(Settings::StandEffectRow);
    engine_.vm().window_effect_speed = settings_.effect_speed(Settings::WindowEffectRow);
    VmWait wait = engine_.run();
    SceneState& scene = engine_.scene();
    if (wait.kind == WaitKind::Click && skip_ && !settings_.skip_unread() && !skip_all_ && !scene.message_was_read)
        skip_ = false; // skipping stops at text not read before

    // An event played from an extras list is over once it hands control back to the system
    // scripts: return to the title instead of continuing the story.
    std::string file = engine_.vm().program() ? engine_.vm().program()->name : "";
    std::string lower = file;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (playing_extra_ && (wait.kind == WaitKind::Ended || lower == "system.bin" || lower == "charselect.bin")) {
        playing_extra_ = false;
        start_script("System.bin", 30);
        return;
    }

    present();
    if (engine_.scene().autosave) {
        engine_.scene().autosave = false;
        autosave();
    }
    waiting_ = wait.kind;
    switch (wait.kind) {
    case WaitKind::Time:
        schedule(fast() ? 1 : wait.ms);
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
void Game::start_extra(int mode, int entry) {
    const GameProfile& p = engine_.profile();
    auto table = engine_.int_table(mode == 2 ? "ReplayMode.dat" : "EventMode.dat");
    if (entry < 0 || entry >= static_cast<int>(table.size()) || table[entry].empty()) {
        continue_vm();
        return;
    }
    playing_extra_ = true;
    start_script(p.text(mode == 2 ? 71 : 72, mode == 2 ? "ReplayMode.bin" : "EventMode.bin"), table[entry][0]);
}

void Game::open_system_menu(int id) {
    auto resume = [this] { continue_vm(); };
    switch (static_cast<uint32_t>(id)) {
    case builtin::OpenLoadMenu: screen_ = make_save_screen(*this, false); break;
    case builtin::OpenConfig: screen_ = make_config_screen(*this); break;
    case builtin::OpenCgMode:
    case builtin::OpenMusicMode:
    case builtin::OpenReplayMode:
    case builtin::OpenEventMode: {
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
        engine_.save_global();
        Json q = Json::object();
        q["Op"] = "quit";
        request(q);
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
    for (const auto& c : audio.items()) request(c);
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
    update_stands();
    update_images();

    if (scene.screen_shake) {
        if (!fast()) {
            shake_start_ = now_;
            shake_ms_ = scene.screen_shake->ms;
            shake_ax_ = scene.screen_shake->amp_x;
            shake_ay_ = scene.screen_shake->amp_y;
            shake_period_ = std::max(1, scene.screen_shake->period_ms);
        }
        scene.screen_shake.reset();
    }
    // Zoom, 3D turn and offset of the whole picture animate to the scene's values.
    auto follow = [&](Tween& t, double target, int ms) {
        if (t.to == target) return;
        if (fast() || ms <= 0) t.set(target);
        else t.go(target, now_, ms);
    };
    const ScreenView& sv = scene.screen;
    follow(view_.zoom_x, sv.zoom_x, sv.zoom_ms);
    follow(view_.zoom_y, sv.zoom_y, sv.zoom_ms);
    view_.cx = sv.cx;
    view_.cy = sv.cy;
    follow(view_.yaw, sv.yaw, sv.turn_ms);
    follow(view_.pitch, sv.pitch, sv.turn_ms);
    follow(view_.dx, sv.dx, sv.scroll_ms);
    follow(view_.dy, sv.dy, sv.scroll_ms);
    follow(view_.bg_zoom_x, sv.bg_zoom_x, sv.bg_zoom_ms);
    follow(view_.bg_zoom_y, sv.bg_zoom_y, sv.bg_zoom_ms);
    view_.bg_cx = sv.bg_cx;
    view_.bg_cy = sv.bg_cy;
    if (view_.bg_blit != sv.bg_blit) { // 0x0b2 switches the sprite at full value (0x450588)
        view_.bg_blit = sv.bg_blit;
        view_.bg_value.set(1);
    }
    if (view_.bg_value.to != sv.bg_value) {
        if (fast() || sv.bg_value_ms <= 0) view_.bg_value.set(sv.bg_value);
        else view_.bg_value.go(sv.bg_value, now_, sv.bg_value_ms, sv.bg_value_easing);
    }
    auto follow_eased = [&](Tween& t, double target, int ms, int easing) {
        if (t.to == target) return;
        if (fast() || ms <= 0) t.set(target);
        else t.go(target, now_, ms, easing);
    };
    follow_eased(view_.wave_amp, sv.wave_amp, sv.wave_ms, sv.wave_easing);
    follow_eased(view_.wave_speed, sv.wave_speed, sv.wave_ms, sv.wave_easing);
    view_.wave_freq = sv.wave_freq;
    follow_eased(view_.blur_strength, sv.blur_strength * 256 / 100, sv.blur_ms, sv.blur_easing); // × 256 / 100 (0x444100)
    follow_eased(view_.blur_distance, sv.blur_distance, sv.blur_ms, sv.blur_easing);
    follow_eased(view_.blur_copies, sv.blur_copies, sv.blur_ms, sv.blur_easing);
    view_.blur_pattern = sv.blur_pattern;
    if (view_.white.to != sv.white) {
        if (fast() || sv.white_ms <= 0) view_.white.set(sv.white);
        else view_.white.go(sv.white, now_, sv.white_ms, sv.white_easing);
    }
    curtain_ = scene.curtain_closed;
    curtain_color_ = scene.curtain_color;
    if (starting) begin_transition(*starting, std::move(before));
    if (scene.stop_auto) { auto_ = false; scene.stop_auto = false; }   // 0x023
    if (scene.stop_skip) { skip_ = false; scene.stop_skip = false; }   // 0x025
    update_cursor();

    if (!scene.message.voice.empty()) last_voice_ = scene.message.voice;
    if (scene.message_serial != typed_serial_) start_typing();
    if (waiting_ != WaitKind::Click) set_click_wait(false);
    choices_.clear();
}

// Stand sprites keep a view per slot so offsets (0x127) can animate; a changed sprite crossfades
// with a ghost of the old one, and a removed one fades out.
void Game::update_stands() {
    SceneState& scene = engine_.scene();
    std::map<int, ImageLayer> stands;
    for (auto& [slot, layer] : engine_.stands()) stands[slot] = layer;
    // The times come scaled by 立ちキャラの演出速度 from the VM (ScriptVm::stand_ms).
    int hide_ms = fast() ? 0 : scene.stand_hide_ms;
    scene.stand_hide_ms = 0;

    for (auto it = stand_views_.begin(); it != stand_views_.end();) {
        if (stands.count(it->first)) { ++it; continue; }
        if (hide_ms > 0) {
            Ghost g{it->second.layer, it->second.x.at(now_), it->second.y.at(now_), it->second.angle.at(now_), {}};
            g.z = stand_z(it->first, it->second.layer.depth);
            g.opacity.set(it->second.opacity.at(now_));
            g.opacity.go(0, now_, hide_ms);
            ghosts_.push_back(g);
        }
        it = stand_views_.erase(it);
    }

    for (auto& [slot, layer] : stands) {
        int fade = fast() ? 0 : layer.fade_ms;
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
        bool changed = !created && (old.file != layer.file || old.frame != layer.frame || !(old.effect == layer.effect));
        if (changed && fade > 0) {
            // Crossfade: the old sprite fades out on top of the new one.
            Ghost g{old, view.x.at(now_), view.y.at(now_), view.angle.at(now_), {}};
            g.z = stand_z(slot, old.depth);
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
        int ms = fast() || created || !moved ? 0 : layer.move_ms;
        if (ms > 0) {
            view.x.go(layer.x, now_, ms, layer.easing);
            view.y.go(layer.y, now_, ms, layer.easing);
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
        it->second.shake_start = fast() ? -1 : now_;
        it->second.shake_ms = s.ms;
        it->second.shake_ax = s.amp_x;
        it->second.shake_ay = s.amp_y;
        it->second.shake_period = std::max(1, s.period_ms);
    }
    scene.stand_shakes.clear();
}

// Image / SPM layers keep a view per layer so fades, moves and zooms animate.
void Game::update_images() {
    SceneState& scene = engine_.scene();
    for (auto it = layer_views_.begin(); it != layer_views_.end();)
        it = scene.images.count(it->first) ? std::next(it) : layer_views_.erase(it);

    for (const auto& [id, layer] : scene.images) {
        bool created = !layer_views_.count(id);
        LayerView& view = layer_views_[id];
        int fade = fast() ? 0 : layer.fade_ms, move = fast() ? 0 : layer.move_ms;
        if (created) {
            view.opacity.set(layer.fade_ms > 0 && !fast() ? 0 : layer.opacity);
            view.x.set(layer.x);
            view.y.set(layer.y);
            view.scale_x.set(layer.scale_x);
            view.scale_y.set(layer.scale_y);
            view.angle.set(layer.angle);
        }
        if (!created && layer.rotate_serial != view.layer.rotate_serial) view.angle.set(layer.rotate_from); // 0x057
        if (view.angle.to != layer.angle) {
            if (!fast() && layer.rotate_ms > 0) view.angle.go(layer.angle, now_, layer.rotate_ms);
            else view.angle.set(layer.angle);
        }
        if (view.yaw.to != layer.yaw || view.pitch.to != layer.pitch) {
            if (!fast() && !created && layer.turn_ms > 0) {
                view.yaw.go(layer.yaw, now_, layer.turn_ms);
                view.pitch.go(layer.pitch, now_, layer.turn_ms);
            } else {
                view.yaw.set(layer.yaw);
                view.pitch.set(layer.pitch);
            }
        }
        if (view.opacity.to != layer.opacity) {
            if (fade > 0) view.opacity.go(layer.opacity, now_, fade, layer.fade_easing);
            else view.opacity.set(layer.opacity);
        }
        if (view.x.to != layer.x || view.y.to != layer.y) {
            if (move > 0) {
                view.x.go(layer.x, now_, move);
                view.y.go(layer.y, now_, move);
            } else {
                view.x.set(layer.x);
                view.y.set(layer.y);
            }
        }
        if (view.scale_x.to != layer.scale_x || view.scale_y.to != layer.scale_y) {
            int scale_ms = fast() || created ? 0 : layer.scale_ms;
            if (scale_ms > 0) {
                view.scale_x.go(layer.scale_x, now_, scale_ms);
                view.scale_y.go(layer.scale_y, now_, scale_ms);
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
    }
    for (const auto& s : scene.layer_shakes) { // 0x05b
        auto it = layer_views_.find(s.slot);
        if (it == layer_views_.end()) continue;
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
    draw_world(list);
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
    t.easing = s.easing;
    t.closes = s.closes;
    if (s.kind == SceneState::TransitionRule) {
        // 0x496e3b: Rule%02d.fil with (argument & 0xffff) + 1; bits 0x10000 / 0x20000 / 0x40000 flip
        // x / y and invert the mask (0x514360), the last toggled for the white modes 1 and 3.
        t.rule_file = (s.rule & 0xffff) + 1;
        t.rule_flags = ((s.rule >> 16) & 7) ^ ((s.mode & 1) ? 4 : 0);
        if (rule_mask(t.rule_file, t.rule_flags).empty()) t.kind = SceneState::TransitionPlain;
    }
    if (t.kind == SceneState::TransitionPlain) {
        t.picture = std::move(old);
    } else if (t.kind == SceneState::TransitionCross || t.kind == SceneState::TransitionScrollCross) {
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
    int kind = (aux >> 24) & 0xf, mode = (aux >> 20) & 3, dir = (aux >> 16) & 0xf;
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
    switch (kind) {
    case SceneState::TransitionFade: {
        // CFade (draw 0x495b60): mode 0 flag 0x10 at the counter, 1 flag 0x20 at 256 - counter,
        // 2 flag 0x10 at 256 - counter, 3 flag 0x20 at the counter. With a zoom (0x0c3 / 0x0c4,
        // 0x495c91) the size goes from the zoom to 256 (modes 0, 1) or 256 to the zoom (2, 3); the
        // picture is stretched into the rectangle cx - cx·s, … cx + (w - cx)·s (>> 8) — the
        // screen cleared to black first when the size is below 256.
        int v = mode == 0 || mode == 3 ? cut : 256 - cut;
        bool white = mode & 1;
        int zx = transition_ ? transition_->zoom_x : 256, zy = transition_ ? transition_->zoom_y : 256;
        int cx = transition_ ? transition_->cx : 0, cy = transition_ ? transition_->cy : 0;
        int sx = mode <= 1 ? zx + (256 - zx) * cut / 256 : 256 + (zx - 256) * cut / 256;
        int sy = mode <= 1 ? zy + (256 - zy) * cut / 256 : 256 + (zy - 256) * cut / 256;
        bool zoomed = zx != 256 || zy != 256;
        int left = cx - ((cx * sx) >> 8), right = cx + (((w - cx) * sx) >> 8);
        int top = cy - ((cy * sy) >> 8), bottom = cy + (((h - cy) * sy) >> 8);
        int dw = std::max(1, right - left), dh = std::max(1, bottom - top);
        // The stretch blit (0x51e320) clips the start and then steps source = start + j·w / dw.
        int x0 = std::max(0, left), y0 = std::max(0, top);
        int sx0 = (x0 - left) * w / dw, sy0 = (y0 - top) * h / dh;
        for (int i = 0; i < n; ++i) {
            int x = i % w, y = i / w;
            int px = x, py = y;
            if (zoomed) {
                if (x < left || x >= right || y < top || y >= bottom) { put(i, 0, 0, 0); continue; }
                px = sx0 + (x - x0) * w / dw;
                py = sy0 + (y - y0) * h / dh;
                if (px >= w || py >= h) { put(i, 0, 0, 0); continue; }
            }
            const uint8_t* s = pic + (py * w + px) * 4;
            if (white) put(i, blit_white(s[0], v), blit_white(s[1], v), blit_white(s[2], v));
            else put(i, blit_black(s[0], v), blit_black(s[1], v), blit_black(s[2], v));
        }
        break;
    }
    case SceneState::TransitionCross: {
        // CCrossFade (draw 0x4949b0, 0x0c0's zoom arguments 100% / centre): the screen cleared to
        // black, the old picture drawn with flag 0x10 at 256 - counter, the new one over it with
        // flag 0x80 at the counter.
        for (int i = 0; i < n; ++i) {
            const uint8_t* s = pic + i * 4;
            const uint8_t* o = old ? old + i * 4 : s;
            int d[3];
            for (int c = 0; c < 3; ++c) d[c] = blit_blend(blit_black(o[c], 256 - cut), s[c], cut);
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
    case SceneState::TransitionScroll: {
        // CScrollFade (draw 0x4978a0): the screen cleared to black, the picture drawn with flag
        // 0x10, moved by direction × screen size: mode 0 from the full offset to 0 at the counter,
        // mode 2 from 0 to the full offset at 256 - counter.
        static const int DirX[9] = {0, 1, 1, 0, -1, -1, -1, 0, 1}; // 0x4977c8: 1 = right, clockwise
        static const int DirY[9] = {0, 0, 1, 1, 1, 0, -1, -1, -1};
        int d = dir <= 8 ? dir : 0;
        int fx = DirX[d] * w, fy = DirY[d] * h;
        int ox = mode == 0 ? fx - fx * cut / 256 : fx * cut / 256;
        int oy = mode == 0 ? fy - fy * cut / 256 : fy * cut / 256;
        int v = mode == 0 ? cut : 256 - cut;
        for (int i = 0; i < n; ++i) {
            int sx = i % w - ox, sy = i / w - oy;
            if (sx < 0 || sy < 0 || sx >= w || sy >= h) { put(i, 0, 0, 0); continue; }
            const uint8_t* s = pic + (sy * w + sx) * 4;
            put(i, blit_black(s[0], v), blit_black(s[1], v), blit_black(s[2], v));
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
        // CMosaicFade (ctor 0x496300, draw 0x496690): k = 65 - P/4 (modes 0, 1) or P/4 + 1 (2, 3);
        // the picture is stretched into a surface of (w / k) x (h / k) with flag 0x10 at P (mode 0)
        // or 256 - P (mode 2), and that is stretched back over the screen. The stretch blit
        // (0x51e320) takes for destination pixel i the source pixel i × source / destination.
        int k = mode <= 1 ? 65 - cut / 4 : cut / 4 + 1;
        int sw = std::max(1, w / k), sh = std::max(1, h / k);
        int v = mode == 0 ? cut : 256 - cut;
        for (int i = 0; i < n; ++i) {
            int x = i % w, y = i / w;
            int tx = x * sw / w, ty = y * sh / h;          // screen ← small surface
            int px = tx * w / sw, py = ty * h / sh;        // small surface ← picture
            const uint8_t* s = pic + (py * w + px) * 4;
            put(i, blit_black(s[0], v), blit_black(s[1], v), blit_black(s[2], v));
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
// source i × W / (W + 2a). The other row and column waves the exe has there (counters +0x3b0 …
// +0x4c4) are not used by マジこい！.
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
    for (int y = 0; y < h; ++y) {
        int dx = a > 0 ? (T.cos[(phase + 8 * freq * y) & 0xffff] * a + 0x200) >> 10 : 0;
        int x0 = a > 0 ? -dx - a : 0;
        const uint8_t* row = src + static_cast<size_t>(y) * w * 4;
        uint8_t* out = dst + static_cast<size_t>(y) * w * 4;
        for (int x = 0; x < w; ++x) {
            int i = x - x0;
            uint8_t* o = out + x * 4;
            if (i < 0 || i >= strip) { o[0] = o[1] = o[2] = 0; o[3] = 255; continue; }
            const uint8_t* s = row + static_cast<size_t>(static_cast<int64_t>(i) * w / strip) * 4;
            o[0] = s[0]; o[1] = s[1]; o[2] = s[2]; o[3] = 255;
        }
    }
}

void Game::wave_blend(int mode, int cut, int amp_arg, int freq, const uint8_t* pic, uint8_t* dst, int n) {
    const ExeTrig& T = exe_trig();
    const int w = ScreenWidth, h = ScreenHeight;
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

void Game::start_typing() {
    const MessageText& m = engine_.scene().message;
    typed_serial_ = engine_.scene().message_serial;
    typing_ = false;
    message_start_ = now_;
    set_click_wait(false);
    bool read_at_once = settings_.option(Settings::ReadTextAtOnceRow) == 1 && engine_.scene().message_was_read;
    if (fast() || m.text.empty() || settings_.text_speed >= 32 || read_at_once) {
        shown_chars_ = static_cast<int>(m.text.size());
        return;
    }
    char_times_ = m.schedule(settings_.text_speed, settings_.option(Settings::PunctuationWaitRow) == 0);
    shown_chars_ = m.shown_before;
    type_start_ = now_;
    typing_ = true;
}

void Game::finish_typing() {
    typing_ = false;
    shown_chars_ = static_cast<int>(engine_.scene().message.text.size());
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
    else if (auto_ || end == MessageEnd::Auto)
        // The counter runs from the message's start, or from when auto mode was turned on.
        schedule(auto_wait_ms() - static_cast<int>(now_ - std::max(message_start_, auto_ ? auto_since_ : 0)));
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
}

void Game::draw_interface_anim(DrawList& list, int anim, int64_t ticks, double x, double y, double opacity) {
    const SpmAnimation* a = engine_.spm_animation(InterfaceSpm, anim);
    int frame = a ? a->frame_at(ticks, true) : -1;
    if (frame >= 0) draw_frame(list, frame, x, y, opacity);
}

void Game::advance() {
    if (typing_) {
        finish_typing(); // the first click completes the text, the next one advances
        return;
    }
    if (waiting_ == WaitKind::Click) {
        Json stop = Json::object();
        stop["Op"] = "stop";
        stop["Channel"] = "voice";
        stop["FadeMs"] = 0;
        request(stop);
    }
    if (waiting_ == WaitKind::Click || waiting_ == WaitKind::Time) continue_vm();
}

void Game::step(int dt_ms) {
    now_ += std::max(0, dt_ms);
    for (auto& [id, v] : stand_views_) {
        advance_wave(v);
        step_afterimages(id, v);
    }
    for (auto& [id, v] : layer_views_) advance_wave(v);
    // 0x0f6's phase moves by speed << 6 every frame (0x4277d1), wrapping at a full turn.
    for (int64_t frame = now_ * 60 / 1000; view_.wave_frame < frame; ++view_.wave_frame) {
        view_.wave_phase += static_cast<int>(view_.wave_speed.at(view_.wave_frame * 1000 / 60)) << 6;
        while (view_.wave_phase >= 0x10000) view_.wave_phase -= 0x10000;
    }
    if (!engine_.is_open()) return;
    if (bool open = engine_.scene().window_visible; open != window_open_) {
        window_open_ = open;
        // 16 frames at the default speed; skipping finishes it at once (0x468b01 → 0x41de40).
        int frames = std::max(1, 32 - settings_.effect_speed(Settings::WindowEffectRow));
        window_fade_.set(open ? 0 : 1);
        window_fade_.go(open ? 1 : 0, now_, fast() ? 0 : frames * 1000 / 60);
    }
    if (bar_frame_ < 0) bar_frame_ = now_ * 60 / 1000;
    for (int64_t frame = now_ * 60 / 1000; bar_frame_ < frame; ++bar_frame_) {
        control_slide_ = std::clamp(control_slide_ + (control_bar_ ? 1 : -1), 0, BarFrames());
        system_slide_ = std::clamp(system_slide_ + (system_bar_ ? 1 : -1), 0, BarFrames());
        mode_slide_ = std::clamp(mode_slide_ + (auto_ || skip_ ? 1 : -1), 0, BarFrames());
        // The save bar opens while the pointer is in the screen's right column 42 (30) px and
        // closes otherwise unless pinned; it is closed while a system screen is open (0x482760).
        bool save_bar = save_bar_allowed() && (save_bar_pinned_ || pointer_x_ >= ScreenWidth - profile().number(42, 30));
        save_bar_slide_ = std::clamp(save_bar_slide_ + (save_bar ? 1 : -1), 0, SaveBarFrames());
        for (auto& b : save_bar_buttons_) b.step();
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
    closing_screens_.erase(std::remove_if(closing_screens_.begin(), closing_screens_.end(),
                                          [](const std::unique_ptr<GameScreen>& s) { return s->closed(); }),
                           closing_screens_.end());
    update_movie();

    if (typing_) {
        int64_t elapsed = now_ - type_start_;
        int n = shown_chars_;
        while (n < static_cast<int>(char_times_.size()) && char_times_[n] <= elapsed) ++n;
        shown_chars_ = n;
        if (n >= static_cast<int>(char_times_.size())) finish_typing();
    }
    if (timer_at_ >= 0 && now_ >= timer_at_ && !screen_) {
        timer_at_ = -1;
        if (waiting_ == WaitKind::Click && waits_for_voice() && !fast() && audio_.is_playing("voice")) schedule(250);
        else if (waiting_ == WaitKind::Time || waiting_ == WaitKind::Click) continue_vm();
        else if (waiting_ == WaitKind::Movie && !movie_ && !movie_loading_.valid()) continue_vm(); // no movie to show
        else if (waiting_ == WaitKind::Choice) { // a timed choice ran out: -2 (0x4640a4), the items fade out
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
    skip_ = !skip_;
    if (!skip_) skip_all_ = false;
    auto_ = false;
    if (fast() && typing_) finish_typing();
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
    if (old >= 0) button_callback(1, old);
    if (id >= 0) button_callback(0, id);
}

void Game::run_input_function(int row, bool released) {
    auto function = settings_.function(row);
    bool hold = row == Settings::CtrlRow || row == Settings::ShiftRow;
    bool skip_fn = function == Settings::InputFunction::ReadSkip || function == Settings::InputFunction::AllSkip;
    if (released) {
        if (hold && skip_fn && skip_) { // CTRL / SHIFT skip only while held
            skip_all_ = false;
            toggle_skip();
        }
        return;
    }
    switch (function) {
    case Settings::InputFunction::CloseWindow:
        if (row == Settings::RightClickRow) {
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
    bool ok = engine_.save_to(slot, waiting_ == WaitKind::Choice);
    if (ok) {
        Json t = Json::object();
        t["Op"] = "thumbnail";
        t["Path"] = thumbnail_path(slot);
        request(t);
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
    for (int s = 118; s >= 100; --s) {
        engine_.delete_save(s + 1);
        engine_.swap_saves(s, s + 1);
        fs::remove(fs::u8path(thumbnail_path(s + 1)), ec);
        if (fs::exists(fs::u8path(thumbnail_path(s)), ec)) fs::rename(fs::u8path(thumbnail_path(s)), fs::u8path(thumbnail_path(s + 1)), ec);
    }
    if (engine_.save_to(100, false)) {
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
    if (!engine_.load_from(slot)) {
        status(slot == 0 ? "No quick save" : "Slot " + std::to_string(slot) + " is empty or unreadable");
        return;
    }
    show_restored(!engine_.scene().choices.empty());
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
    ghosts_.clear();
    transition_.reset();
    hovered_button_ = -1;
    screen_.reset();
    closing_screens_.clear();
    typed_serial_ = -1;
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
    j["Volume"] = static_cast<double>(settings_.voice_volume);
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
    double left = std::floor((ScreenWidth - width) / 2);
    double span = 50.0 * (static_cast<double>(choices.size()) - 1);
    double top = ScreenHeight * 180 / 600 - std::trunc(span / 2);
    for (size_t i = 0; i < choices.size(); ++i) {
        ChoiceView c;
        c.slot = choices[i].value;
        c.x = left;
        c.y = top + 50.0 * i;
        c.w = width;
        c.text = choices[i].text;
        c.chosen_before = engine_.choice_chosen(c.slot); // 0x463e2f
        // Each item first waits (32 - [0x632ac8]) × slot × 2 / 16 frames, at least 1 (0x462fd0):
        // counter +0x74 from 0 to that.
        int wait = std::max(1, (32 - menu_speed()) * c.slot * 2 / 16);
        c.start(0, wait, wait);
        choices_.push_back(std::move(c));
    }
}

bool Game::choices_ready() const {
    for (const auto& c : choices_)
        if (c.state != 2) return false;
    return !choices_.empty();
}

// The first shown item whose glow texture covers the point (0x464260, hit test 0x47b4c0: the
// item's place and its texture +0x3c's size).
int Game::choice_at(double x, double y) {
    auto f = choice_frames(*this);
    double w82, h82, w83, h83, w85, h85;
    frame_size(f[2], w82, h82);
    frame_size(f[3], w83, h83);
    frame_size(f[5], w85, h85);
    for (size_t i = 0; i < choices_.size(); ++i) {
        const auto& c = choices_[i];
        double w = c.w + w85 - w82;
        if (c.state == 2 && x >= c.x && x < c.x + w && y >= c.y && y < c.y + h83) return static_cast<int>(i);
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
    play_system_se(0);
}

// A click on the hovered item (0x4640d5): the choice is recorded as picked here (0x4547d0), its
// slot goes to R0 (0x4641e7), SystemSE_Select plays and the items fade out (0x464370).
void Game::pick_choice(double x, double y) {
    hover_choice(x, y);
    if (hovered_choice_ < 0) return;
    int slot = choices_[hovered_choice_].slot;
    engine_.record_choice(slot);
    play_system_se(1);
    close_choices();
    continue_vm(slot);
}

// 0x464370: every item fades out (0x463910: its counter from where it is to 0 over (32 -
// [0x632ac8]) frames; its text object hides, 0x469b40) on its own, and the menu lets go of them.
void Game::close_choices() {
    for (auto& c : choices_) {
        c.state = 6;
        c.start(c.value(), 0, 32 - menu_speed());
        c.hovered = false;
        if (c.text_made) c.text_state = 6, c.text_fade = 6;
        closing_choices_.push_back(std::move(c));
    }
    choices_.clear();
    hovered_choice_ = -1;
}

void Game::step_choices() {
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
    switch (c.state) {
    case 1: // waiting; then 0x4639c0: fade in from the wait counter's value to 256 over 32 - speed
        if (c.time < c.frames) ++c.time;
        if (c.time >= c.frames) {
            c.state = 3;
            c.start(c.value(), 256, 32 - menu_speed());
            // its text: type 8 shows at once (speed 32, table 0x57d288) and fades in (0x469109)
            c.text_made = true;
            c.text_state = 3;
            c.text_fade = 0;
        }
        break;
    case 3:
        if (c.time < c.frames) ++c.time;
        if (c.time >= c.frames) c.state = 2;
        break;
    case 2: // the glow counter up under the pointer, else down; the pulse always on
        c.hover = std::clamp(c.hover + (c.hovered ? 1 : -1), 0, 8);
        c.pulse = (c.pulse + 1) % 64;
        break;
    case 6:
        if (c.time < c.frames) ++c.time;
        if (c.time >= c.frames) c.state = 0;
        break;
    default: break;
    }
}

// Draws an item as 0x463850 does. Its two textures are built in the ctor (0x463072-0x463540):
// A (+0x100), the item's width × frame 80's height: frame 81 repeated from x = frame 83's width
// while x < B's width - frame 85's width, a frame 84's width apart, then 80 at 0 and 82 at B's
// width - 85's width; B (+0x3c, the glow), width + 85's width - 82's width × 83's height: 84 at the
// same places, 83 at 0, 85 at its width - 85's width. Shown, A is drawn as it is and B added in
// the glow colour (blit 0x2000); fading in or out, A alone at the counter's alpha (0x80). The text
// (type 8, size group 8: columns 456-459) is at x + 10 and centred on B's height (0x463aa5), in
// interface colour 1 when picked before here, else 2 (0x463a74), at its own fade × 256 / 6.
void Game::draw_choice(DrawList& list, const ChoiceView& c) {
    auto f = choice_frames(*this);
    double w[6], h[6];
    for (int k = 0; k < 6; ++k) frame_size(f[k], w[k], h[k]);
    double bw = c.w + w[5] - w[2];
    auto texture = [&](int left, int middle, int right, double tw, double th, int32_t blit, uint32_t colour,
                       double opacity) {
        size_t first = list.items.size();
        for (double x = w[3]; w[4] > 0 && x < bw - w[5]; x += w[4]) draw_frame_blit(list, middle, c.x + x, c.y, blit, colour, opacity);
        draw_frame_blit(list, left, c.x, c.y, blit, colour, opacity);
        draw_frame_blit(list, right, c.x + bw - w[5], c.y, blit, colour, opacity);
        for (size_t i = first; i < list.items.size(); ++i) { // the texture's own edges
            DrawItem& item = list.items[i];
            item.clip_x = static_cast<float>(c.x), item.clip_y = static_cast<float>(c.y);
            item.clip_w = static_cast<float>(tw), item.clip_h = static_cast<float>(th);
        }
    };
    if (c.state == 2) {
        texture(f[0], f[1], f[2], c.w, h[0], 0, 0, 1);
        uint32_t glow = glow_colour(profile(), 256 * c.hover / 8, c.pulse);
        if (glow != 0) texture(f[3], f[4], f[5], bw, h[3], 0x2000, glow, 1);
    } else if (c.state == 3 || c.state == 6) {
        texture(f[0], f[1], f[2], c.w, h[0], 0x80, 0, c.value() / 256.0);
    }
    if (c.text_made && c.text_fade > 0) {
        const GameProfile& p = profile();
        TextStyle s;
        s.char_width = p.number(456, 22);
        s.font_size = p.number(457, 30);
        s.row_pitch = s.font_size + p.number(459, 0);
        s.max_row_width = ScreenWidth;
        s.top = s.bottom = 0xFF000000u | ui_colour(p, c.chosen_before ? 1 : 2);
        s.gradient = false;
        s.outline = 0;
        double ty = c.y + std::trunc((h[3] - s.font_size) / 2);
        draw_text(list, c.text, s, c.x + 10, ty + GlyphTop, c.text_fade / 6.0);
    }
}

void Game::draw_choices(DrawList& list) {
    if (backlog_open_) return;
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
    j["Volume"] = settings_.system_volume * 192 / 256.0; // 0x409591: system sounds at 3/4
    j["Loop"] = false;
    j["FadeMs"] = 0;
    request(j);
}

// --- Bars ---

int Game::bar_button_at(double px, double py, double bar_x, const std::vector<BarButton>& buttons) {
    if (py < BarY || py >= BarY + BarHeight) return -1;
    double x = px - bar_x;
    for (size_t i = 0; i < buttons.size(); ++i)
        if (x >= buttons[i].x && x < buttons[i].x + buttons[i].width) return static_cast<int>(i);
    return -1;
}

void Game::draw_bar(DrawList& list, double x, int background, const std::vector<BarButton>& buttons, int hover,
                    double c) {
    double y = BarY + BarHeight * (1 - c);
    draw_frame(list, background, x, y, c);
    for (size_t i = 0; i < buttons.size(); ++i) {
        int frame = buttons[i].frame;
        if (buttons[i].action == BarAction::Pin && bar_pinned_) ++frame;
        bool hot = static_cast<int>(i) == hover && c >= 1;
        draw_frame(list, frame, x + buttons[i].x, y, (hot ? 1 : 0.8) * c);
        if (hot) fill(list, x + buttons[i].x, y, buttons[i].width, BarHeight, 0x40FFFFFF);
    }
}

// Shows the control bar while the pointer is over the message window (or when pinned).
void Game::update_control_bar(double x, double y) {
    bool over = x >= 19 && y >= 426;
    bool show = engine_.scene().window_visible && !window_hidden_ && !auto_ && !skip_ && !system_bar_ &&
                (over || bar_pinned_) && in_story();
    bar_hover_ = show ? bar_button_at(x, y, control_bar_x(), control_buttons()) : -1;
    control_bar_ = show;
    if (!system_bar_) {
        std::string help;
        if (bar_hover_ >= 0) help = engine_.button(control_buttons()[bar_hover_].help_row)["Help"].as_string();
        show_help(help, x, y);
    }
}

// --- The save bar in play (CSaveBar 0x482450, draw 0x482760; docs/engine-notes.md "Save list") ---

bool Game::save_bar_allowed() const {
    return in_story() && !screen_ && !backlog_open_ && !confirm_ && !editing();
}

double Game::save_bar_x() const {
    return ScreenWidth - profile().number(42, 30) * static_cast<double>(save_bar_slide_) / SaveBarFrames();
}

// Animation column 188 at (800 - 30 × c, 0), alpha c; the save list's items docked at its x; its
// buttons: Button.dat 14 up, 25 down, 26 pin (its `on` picture while pinned).
void Game::draw_save_bar(DrawList& list) {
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
        if (d.is_null()) continue;
        save_bar_buttons_[k].draw(*this, list, x + d["X"].as_double(), d["Y"].as_double(), k < 2 || save_bar_pinned_,
                                  static_cast<int>(256 * c));
    }
}

// Pointer events while the save bar shows: its buttons hover and answer clicks (up / down move the
// list as the scroll bar's arrows do, pin holds the bar open), the items take theirs; a click
// inside the bar goes no further.
bool Game::save_bar_pointer(int type, double x, double y, int button) {
    if (save_bar_slide_ <= 0 || !save_dock_) return false;
    static const int rows[3] = {14, 25, 26};
    double bx = save_bar_x();
    int hit = -1;
    for (int k = 0; k < 3; ++k) {
        Json d = button_def(rows[k]);
        bool on = !d.is_null() && save_bar_buttons_[k].hit(*this, bx + d["X"].as_double(), d["Y"].as_double(), x, y);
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
        int i = bar_button_at(x, y, system_bar_x(), system_buttons());
        if (i >= 0) run_bar_action(system_buttons()[i].action);
        else system_bar_ = false;
        return true; // any click while the menu is open only closes it
    }
    if (control_bar_) {
        int i = bar_button_at(x, y, control_bar_x(), control_buttons());
        if (i >= 0) {
            run_bar_action(control_buttons()[i].action);
            return true;
        }
    }
    return false;
}

void Game::run_bar_action(BarAction action) {
    system_bar_ = false;
    hide_help();
    switch (action) {
    case BarAction::Pin: bar_pinned_ = !bar_pinned_; break;
    case BarAction::HideWindow: window_hidden_ = true; break;
    case BarAction::Voice: if (!last_voice_.empty()) play_voice(last_voice_); break;
    case BarAction::PrevChoice: // confirmation 5 (0x42971b); none to go back to: an info line (0x429648)
        if (choice_points_.empty()) info("これ以上戻れません");
        else confirm(5, [this] { go_to_previous_choice(); });
        break;
    case BarAction::Backlog: open_backlog(); break;
    case BarAction::Auto: toggle_auto(); break;
    case BarAction::Skip:
        if (!skip_) toggle_skip();
        break;
    case BarAction::NextChoice: // skips read text until the next choice, after confirmation 6 (0x429c53)
        confirm(6, [this] { if (!skip_) toggle_skip(); });
        break;
    case BarAction::Save: if (can_save()) screen_ = make_save_screen(*this, true); break;
    case BarAction::Load: screen_ = make_save_screen(*this, false); break;
    case BarAction::Config: screen_ = make_config_screen(*this); break;
    case BarAction::Title: confirm(7, [this] { return_to_title(); }); break; // 0x42a40c
    case BarAction::Exit:                                                       // 0x42a6f0
        confirm(8, [this] {
            Json q = Json::object();
            q["Op"] = "quit";
            request(q);
        });
        break;
    case BarAction::CloseMenu: break;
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
bool Game::handle_mode_bar_click(double px, double py) {
    if (!(auto_ || skip_)) return false;
    ModeBar b = mode_bar();
    double x = px - b.x, y = py - b.y;
    if (y < 0 || y >= b.height || x < 0) return false;
    Json close = engine_.button(b.row + 1), slider = engine_.button(b.row + 2);
    double cw, ch;
    frame_size(close["On"].as_int(-1), cw, ch);
    double cx = close["X"].as_double(), sx = slider["X"].as_double(), sw = slider["Width"].as_double();
    if (x >= cx && x < cx + cw) {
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

void Game::open_backlog() {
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
    pointer_x_ = x;
    pointer_y_ = y;
    if (!engine_.is_open()) return;
    if (confirm_) { // the confirmation window takes all input while it is up
        confirm_pointer(type, x, y, button);
        return;
    }
    if (edit_done_) return; // the text box has the input
    if (waiting_ == WaitKind::Movie) {
        if (type == 1) end_movie(); // a click skips the movie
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
        if (system_bar_) {
            system_hover_ = bar_button_at(x, y, system_bar_x(), system_buttons());
            std::string help;
            if (system_hover_ >= 0) help = engine_.button(system_buttons()[system_hover_].help_row)["Help"].as_string();
            show_help(help, x, y);
        }
        return;
    }
    if (type != 1) return;

    // In-game (not on the title or character select): right-click runs its KEY page function,
    // and any click brings a hidden message window back.
    if (window_hidden_) {
        window_hidden_ = false;
        return;
    }
    if (button == 1) {
        if (waiting_ == WaitKind::Button && engine_.scene().button_cancel) { // 0x4623bc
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
    if (!engine_.is_open() || confirm_) return;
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
        if (dy > 0 && in_story()) open_backlog();
        return;
    }
    // Not from the exe: the wheel closing the backlog at its bottom (0x42edd0 only scrolls).
    if (dy < 0 && backlog_bar_ && backlog_scroll_ >= backlog_bar_->max()) close_backlog();
    else if (backlog_bar_) backlog_bar_->wheel(dy);
}

bool Game::handle_bound_key(const std::string& name) {
    const int rows[] = {Settings::KeyA, Settings::KeyB, Settings::KeyC, Settings::KeyPanic, Settings::KeyFast,
                        Settings::KeyScreenshot, Settings::KeyScreenMode, Settings::KeySave, Settings::KeyLoad,
                        Settings::KeyConfig};
    int row = -1;
    for (int r : rows)
        if (settings_.key(r) == name) { row = r; break; }
    if (row < 0) return false;
    switch (row) {
    case Settings::KeyA: advance(); break;
    case Settings::KeyB: run_input_function(Settings::BButtonRow); break;
    case Settings::KeyC: run_input_function(Settings::CButtonRow); break;
    case Settings::KeyPanic: hide_message_window(); break;
    case Settings::KeyFast: toggle_skip(); break;
    case Settings::KeyScreenshot: {
        // 画面保存: the exe writes ScreenShot\%04d.bmp; the frontend writes the next free PNG.
        Json s = Json::object();
        s["Op"] = "screenshot";
        s["Dir"] = engine_.save_dir() + "/ScreenShot";
        request(s);
        break;
    }
    case Settings::KeyScreenMode:
        settings_.options[Settings::ScreenModeRow] = settings_.option(Settings::ScreenModeRow) == 2 ? 0 : 2;
        apply_settings();
        save_settings();
        break;
    case Settings::KeySave: if (in_story() && can_save()) screen_ = make_save_screen(*this, true); break;
    case Settings::KeyLoad: if (in_story()) screen_ = make_save_screen(*this, false); break;
    case Settings::KeyConfig: if (in_story()) screen_ = make_config_screen(*this); break;
    }
    return true;
}

void Game::key(const std::string& name, bool down) {
    if (!engine_.is_open() || confirm_ || edit_done_) return;
    if (waiting_ == WaitKind::Movie) {
        if (down && (name == "Escape" || name == "Return" || name == "Enter" || name == "Space")) end_movie();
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
        }
        return;
    }
    if (screen_) {
        screen_->key(name);
        return;
    }
    if (backlog_open_) {
        if (name == "Escape" || name == "H") close_backlog();
        else if (!backlog_bar_) return;
        else if (name == "Up" || name == "PageUp") backlog_bar_->set(backlog_scroll_ - (name == "Up" ? 60 : 500));
        else if (name == "Down" || name == "PageDown") backlog_bar_->set(backlog_scroll_ + (name == "Down" ? 60 : 500));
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
    } else if (name == "Space" || name == "Return" || name == "Enter" || name == "Down") {
        advance();
    } else if (!in_story()) {
        return; // the shortcuts below are menus the scripts can switch off (0x014)
    } else if (name == "F5") {
        save_slot(0);
    } else if (name == "F9") {
        load_slot(0);
    } else if (name == "A") {
        toggle_auto();
    } else if (name == "S") {
        toggle_skip();
    } else if (name == "H") {
        open_backlog();
    } else if (name == "Escape") {
        auto_ = skip_ = false;
    }
}

// --- Drawing ---

void Game::draw_layer(DrawList& list, const ImageLayer& layer, double x, double y, double opacity, double angle,
                      double scale_x, double scale_y, bool hovered, bool around_center, const LayerView* view,
                      double yaw, double pitch) {
    if (opacity <= 0) return;
    (void)hovered; // the 0x0ab buttons' hover look is the script's (button_callback)
    double sx = scale_x, sy = scale_y;
    x += layer.value081_a; // 0x081 (0x4737ca)
    y += layer.value081_b;
    auto pieces = engine_.pieces(layer);
    size_t first = list.items.size();
    // 0x05c / 0x134: the sprite cut into rows one pixel high, each moved by its waves. A sprite
    // with any angle (2D, yaw or pitch, a full turn counting as 0) takes the 3D draw (0x473e21 →
    // 0x474649), which has no wave.
    auto turned = [](double degrees) { return std::fmod(std::round(degrees * 65536 / 360), 65536) != 0; };
    bool flat = !turned(angle) && !turned(yaw) && !turned(pitch);
    int amp_a = view && flat ? static_cast<int>(view->a_amp.at(now_)) : 0;
    int amp_b = view && flat ? static_cast<int>(view->b_amp.at(now_)) : 0;
    if ((amp_a > 0 || amp_b > 0) && !pieces.empty()) {
        const auto& T = exe_trig();
        double l = 1e9, t = 1e9, r = -1e9, b = -1e9;
        for (const auto& p : pieces) {
            l = std::min(l, p.dx); t = std::min(t, p.dy);
            r = std::max(r, p.dx + p.dw); b = std::max(b, p.dy + p.dh);
        }
        int top = static_cast<int>(std::floor(t)), bottom = static_cast<int>(std::ceil(b));
        // the strip is widened by A's amplitude on each side only for a sprite as wide as the
        // screen (0x473c35); its rows reach B's amplitude above and below the picture
        double margin = static_cast<int>(r - l) == ScreenWidth ? amp_a : 0, width = r - l;
        double k = width > 0 ? (width + 2 * margin) / width : 1;
        std::vector<Engine::Piece> rows;
        for (int row = top - amp_b; row < bottom + amp_b; ++row) {
            int screen_y = static_cast<int>(std::floor(y)) + row;
            int src = row;
            if (amp_b > 0)
                src -= (T.cos[(view->b_phase + 8 * view->layer.wave.b_freq * screen_y) & 0xffff] * amp_b + 0x200) >> 10;
            if (src < top || src >= bottom) continue;
            int dx = amp_a > 0 ? (T.cos[(view->a_phase + 8 * view->layer.wave.a_freq * screen_y) & 0xffff] * amp_a + 0x200) >> 10 : 0;
            for (const auto& p : pieces) {
                if (src < p.dy || src >= p.dy + p.dh || p.dh <= 0) continue;
                Engine::Piece q = p;
                double scale = p.sh / p.dh;
                q.sy = p.sy + static_cast<int>((src - p.dy) * scale);
                q.sh = std::max(1, static_cast<int>(scale));
                q.dy = row;
                q.dh = 1;
                q.dx = l + (p.dx - l) * k - dx - margin;
                q.dw = p.dw * k;
                rows.push_back(q);
            }
        }
        pieces = std::move(rows);
    }
    // Scale and rotation pivot: the layer's position, or for image layers its centre (0x082;
    // by default the middle of the picture, as the exe's sprites).
    double cx = 0, cy = 0;
    if (around_center && !pieces.empty()) {
        double l = 1e9, t = 1e9, r = -1e9, b = -1e9;
        for (const auto& p : pieces) {
            l = std::min(l, p.dx); t = std::min(t, p.dy);
            r = std::max(r, p.dx + p.dw); b = std::max(b, p.dy + p.dh);
        }
        cx = layer.center_x == -999999 ? (l + r) / 2 : l + layer.center_x;
        cy = layer.center_y == -999999 ? (t + b) / 2 : t + layer.center_y;
    }
    for (const auto& p : pieces) {
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, false, p.effect});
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
        item.aux = layer.blit;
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
        g.z = stand_z(slot, v.layer.depth) + v.after.order - 1;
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

// The draw group from the flags (0x47208b, first found): 0x80 → 0x20, 0x02 → 0x10, 0x40 → 0x08.
// The main draw (0x47bf20) makes the world picture of the other groups, then walks the sprites
// again in their order and draws these three over it (0x47d95e): 0x10 moved by the screen shake,
// 0x20 not moved, 0x08 by the camera's offsets. So they are outside the world's zoom, turn, wave,
// white and transitions, like the message window (group 0x10).
static double shake_offset(int64_t now, int64_t start, int ms, int amp, int period, bool endless_ok);

bool Game::second_pass(int flags) { return (flags & (0x80 | 0x02 | 0x40)) != 0; }

void Game::draw_second_pass(DrawList& list) {
    double wx = shake_offset(now_, shake_start_, shake_ms_, shake_ax_, shake_period_, false);
    double wy = shake_offset(now_, shake_start_, shake_ms_, shake_ay_, shake_period_, false);
    std::vector<std::pair<int64_t, int>> order;
    for (const auto& [id, v] : layer_views_)
        if (second_pass(v.layer.flags)) order.push_back({layer_z(id, v.layer.flags), id});
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [z, id] : order) {
        const LayerView& v = layer_views_.at(id);
        // Group 0x10 (flag 0x02, the first found after 0x80) moves with the screen shake; 0x08's
        // camera offsets (+0xe4 / +0xe8, off with flag 8; 0x427310) are taken as 0.
        bool shaken = !(v.layer.flags & 0x80) && (v.layer.flags & 0x02);
        double sx = shake_offset(now_, v.shake_start, v.shake_ms, v.shake_ax, v.shake_period, true) + (shaken ? wx : 0);
        double sy = shake_offset(now_, v.shake_start, v.shake_ms, v.shake_ay, v.shake_period, true) + (shaken ? wy : 0);
        double opacity = v.opacity.at(now_) * v.layer.pulse.at(now_ - v.pulse_start);
        draw_layer(list, v.layer, v.x.at(now_) + sx, v.y.at(now_) + sy, opacity, v.angle.at(now_), v.scale_x.at(now_),
                   v.scale_y.at(now_), false, true, &v, v.yaw.at(now_), v.pitch.at(now_));
    }
}

int64_t Game::layer_z(int id, int flags) {
    // 0x47fbc0: the first flag found of 0x80, 0x02, 0x40, 0x01 (sprite +0x9c = the layer number)
    if (flags & 0x80) return id + 0x19653;
    if (flags & 0x02) return id + 0x1926b;
    if (flags & 0x40) return id + 0x18e72;
    if (flags & 0x01) return id + 0x18a8a;
    return id + 2;
}

int64_t Game::stand_z(int slot, int depth) {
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
    double wx = shake_offset(now_, shake_start_, shake_ms_, shake_ax_, shake_period_, false);
    double wy = shake_offset(now_, shake_start_, shake_ms_, shake_ay_, shake_period_, false);
    size_t first = list.items.size();

    if (background_ && background_->image.valid())
        draw_texture(list, {background_->image.archive, background_->image.file, false, background_->effect}, 0, 0,
                     ScreenWidth, ScreenHeight, 1, DrawWorld);
    if (background_ && background_->patch.valid()) {
        int w, h;
        if (engine_.size_of(background_->patch, w, h))
            draw_texture(list, {background_->patch.archive, background_->patch.file, true, background_->effect},
                         background_->patch_x, background_->patch_y, w, h, 1, DrawWorld);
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

    // Stands, the fading ghosts of replaced / removed stands and image layers in the exe's draw
    // order; equal orders keep this order (a ghost over the stand that replaced it).
    struct Entry {
        int64_t z;
        int kind; // 0 stand, 1 ghost, 2 layer
        int key;
    };
    std::vector<Entry> order;
    for (const auto& [slot, v] : stand_views_) order.push_back({stand_z(slot, v.layer.depth), 0, slot});
    for (size_t i = 0; i < ghosts_.size(); ++i) order.push_back({ghosts_[i].z, 1, static_cast<int>(i)});
    for (const auto& [id, v] : layer_views_)
        if (!second_pass(v.layer.flags)) order.push_back({layer_z(id, v.layer.flags), 2, id});
    std::stable_sort(order.begin(), order.end(), [](const Entry& a, const Entry& b) { return a.z < b.z; });
    for (const Entry& e : order) {
        if (e.kind == 1) {
            const Ghost& g = ghosts_[e.key];
            draw_layer(list, g.layer, g.x, g.y, g.opacity.at(now_), g.angle, g.around_center ? g.scale_x.at(now_) : 1,
                       g.around_center ? g.scale_y.at(now_) : 1, false, g.around_center);
            continue;
        }
        const LayerView& v = (e.kind == 0 ? stand_views_ : layer_views_).at(e.key);
        double sx = shake_offset(now_, v.shake_start, v.shake_ms, v.shake_ax, v.shake_period, true);
        double sy = shake_offset(now_, v.shake_start, v.shake_ms, v.shake_ay, v.shake_period, true);
        double opacity = v.opacity.at(now_) * v.layer.pulse.at(now_ - v.pulse_start);
        if (e.kind == 0)
            draw_layer(list, v.layer, v.x.at(now_) + sx, v.y.at(now_) + sy, opacity, v.angle.at(now_), 1, 1, false,
                       false, &v, v.yaw_at(now_), v.pitch_at(now_));
        else
            draw_layer(list, v.layer, v.x.at(now_) + sx, v.y.at(now_) + sy, opacity, v.angle.at(now_),
                       v.scale_x.at(now_), v.scale_y.at(now_), false, true, &v, v.yaw.at(now_),
                       v.pitch.at(now_));
    }

    // Zoom / 3D turn / offset of the whole picture (0x0b0, 0x0ff, 0x101, 0x105), before the curtain
    // and the transition's frozen picture, which already carries the transform it was taken with.
    double kx = view_.zoom_x.at(now_), ky = view_.zoom_y.at(now_);
    double dx = view_.dx.at(now_), dy = view_.dy.at(now_);
    if (kx != 1 || ky != 1 || dx != 0 || dy != 0) {
        double cx = view_.cx, cy = view_.cy;
        for (size_t i = first; i < list.items.size(); ++i) {
            DrawItem& it = list.items[i];
            it.x = static_cast<float>(cx + (it.x - cx) * kx + dx);
            it.y = static_cast<float>(cy + (it.y - cy) * ky + dy);
            it.w = static_cast<float>(it.w * kx);
            it.h = static_cast<float>(it.h * ky);
            it.ox = static_cast<float>(cx + (it.ox - cx) * kx + dx);
            it.oy = static_cast<float>(cy + (it.oy - cy) * ky + dy);
            for (int c = 0; c < 4; ++c) {
                it.quad[c * 2] = static_cast<float>(cx + (it.quad[c * 2] - cx) * kx + dx);
                it.quad[c * 2 + 1] = static_cast<float>(cy + (it.quad[c * 2 + 1] - cy) * ky + dy);
            }
        }
    }

    // 0x101: the picture so far turned in the exe's 3D draw (surface +0x20, 0x47d134) about the
    // centre of the (zoomed) screen rectangle, yaw +0x2a0 and pitch +0x2bc; every sprite becomes
    // a quad (a quad's corners map exactly, both being projective).
    if (double yaw = view_.yaw.at(now_), pitch = view_.pitch.at(now_); yaw != 0 || pitch != 0) {
        double sl = view_.cx + (0 - view_.cx) * kx + view_.dx.at(now_), sr = view_.cx + (ScreenWidth - view_.cx) * kx + view_.dx.at(now_);
        double st = view_.cy + (0 - view_.cy) * ky + view_.dy.at(now_), sb = view_.cy + (ScreenHeight - view_.cy) * ky + view_.dy.at(now_);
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
                turn_point(px[c], py[c], pcx, pcy, 0, yaw, pitch, d, qx, qy);
                it.quad[c * 2] = static_cast<float>(qx);
                it.quad[c * 2 + 1] = static_cast<float>(qy);
            }
            it.kind = static_cast<int32_t>(DrawKind::SpriteQuad);
            it.angle = 0;
        }
    }

    // 0x0fc / 0x0f6: the picture so far drawn again with shifted copies (0x47cf3f) and swaying
    // rows (0x47d3ff → surface +0xa0, 0x510260), computed by screen_blend.
    bool blurred = view_.blur_pattern <= 4 && static_cast<int>(view_.blur_strength.at(now_)) != 0 &&
                   static_cast<int>(view_.blur_distance.at(now_)) != 0 && static_cast<int>(view_.blur_copies.at(now_)) > 0;
    if ((static_cast<int>(view_.wave_amp.at(now_)) > 0 || blurred) && list.items.size() > first) {
        DrawItem begin{};
        begin.kind = static_cast<int32_t>(DrawKind::GroupBegin);
        begin.texture = 0x3E000000 | static_cast<int32_t>(view_.wave_frame & 0xFFFFFF); // a new picture each frame
        begin.flags = DrawWorld;
        begin.aux = ExeBlend | (BlendScreen << 24);
        begin.aux2 = view_.wave_phase;
        list.items.insert(list.items.begin() + static_cast<std::ptrdiff_t>(first), begin);
        list.add(DrawKind::GroupEnd).flags = DrawWorld;
    }
    // 0x0f2 whitens the composed picture (0x20: white at the value over it), before the curtain.
    if (double w = std::clamp(view_.white.at(now_), 0.0, 1.0); w > 0)
        fill(list, 0, 0, ScreenWidth, ScreenHeight, (static_cast<uint32_t>(w * 255 + 0.5) << 24) | 0xFFFFFFu, DrawWorld);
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
        if (transition_->kind == SceneState::TransitionCross || transition_->kind == SceneState::TransitionScrollCross) {
            add_picture(list, transition_->second_id, transition_->second, 0, 0, 0, 0); // cached, not shown
            second = transition_->second_id;
        }
        add_picture(list, transition_->id, transition_->picture, 1, blend_aux(*transition_), cut, second);
    }

    if (wx != 0 || wy != 0)
        for (size_t i = first; i < list.items.size(); ++i) {
            list.items[i].x += static_cast<float>(wx);
            list.items[i].y += static_cast<float>(wy);
            list.items[i].ox += static_cast<float>(wx);
            list.items[i].oy += static_cast<float>(wy);
            for (int c = 0; c < 4; ++c) {
                list.items[i].quad[c * 2] += static_cast<float>(wx);
                list.items[i].quad[c * 2 + 1] += static_cast<float>(wy);
            }
        }
}

void Game::draw_message(DrawList& list) {
    const SceneState& scene = engine_.scene();
    if (window_hidden_ || backlog_open_) return;

    // With 「CG表示中はシンプルなウィンドウを使用する」 on, a window opened by 0x157 with a non-zero
    // argument gets the plain frame (CMessageWindow +0x9c → texture 0x64ae54, Interface.spm frame 1,
    // System.dat column 115) and no name.
    bool simple = settings_.option(Settings::SimpleCgWindowRow) == 1 && scene.window_plain;
    const GameProfile::Layout& l = layout();
    double wx = l.window_x, wy = l.window_y;
    // The frame at its fade × ウィンドウの不透明度 / 32 (0x468a40, blit 0x80); a closing window
    // only fades its frame.
    double frame_alpha = window_fade_.at(now_) * settings_.window_opacity;
    bool window = scene.window_visible;
    if (!window && !window_fade_.done(now_)) draw_frame(list, simple ? 1 : 0, wx, wy, frame_alpha);
    const MessageText& m = scene.message;
    if (!window && m.text.empty()) return;
    // The text box: the window + columns 119 / 120, 121 wide (0x43a5d8); a message shown with no
    // window open has its text alone, made at (20, 200), 760 wide, then moved to y 280 less half
    // its surface's height, so centred on 280 (0x43ab88, 0x43ac39; once in マジこい！, ACT_A_OP
    // line 23548, without its name, face or icons). The surface's height is taken as the text's
    // extent.
    double box_x = window ? wx + l.text_x : 20, box_y = window ? wy + l.text_y : 200;
    if (!window) {
        TextStyle s;
        s.max_row_width = 760;
        s.char_width = l.font_width + l.font_spacing;
        s.font_size = l.font_height;
        s.row_pitch = l.font_height + l.line_gap;
        double bottom = 0;
        for (const auto& run : layout_text(m.text, m.sizes, s)) bottom = std::max(bottom, run.y + run.h);
        box_y = 280 - std::trunc(bottom / 2);
    }
    // The first row's top (box + column 122), and the glyphs inside their cell.
    double row_top = box_y + l.row_inset;
    double text_x = box_x, text_y = row_top + GlyphTop;
    if (window) {
        draw_frame(list, simple ? 1 : 0, wx, wy, frame_alpha);
        AssetRef face = engine_.face();
        int fw, fh;
        if (face.valid() && engine_.size_of(face, fw, fh))
            draw_texture(list, {face.archive, face.file, false, {}}, wx + l.face_x, wy + l.face_y, fw, fh);
    }

    TextStyle style;
    style.max_row_width = window ? l.text_width : 760;
    style.char_width = l.font_width + l.font_spacing;
    style.row_pitch = l.font_height + l.line_gap;
    if (!m.text.empty() && settings_.option(Settings::UnderlineRow) == 0) {
        // MessageLine (Interface frame 2, column 116) 2 below the row's glyphs, i.e. the cell's
        // bottom + 2 (0x43a242 → 0x46c660, 0x46c81f).
        int rows = text_rows(m.text, m.sizes, style);
        for (int r = 0; r < rows; ++r) draw_frame(list, 2, text_x, row_top + l.font_height + 2 + r * style.row_pitch);
    }
    if (window && !scene.speaker.empty() && !simple) draw_text(list, scene.speaker, style, wx + SpeakerDX, wy + SpeakerDY);
    int visible = typing_ ? shown_chars_ : static_cast<int>(m.text.size());
    draw_text(list, m.text, m.sizes, style, text_x, text_y, visible);
    if (!window) return;

    // The click-wait icon (0x45efe0) at the window + columns 126 / 127 with its own alpha; the read
    // mark on a line read before at the window + 129 / 130 with the window's opacity (+0x90).
    // The @p ENTER mark (column 125) is not drawn: マジこい！ has no @p.
    bool read = scene.message_was_read;
    if (wait_icon_.alpha > 0)
        draw_interface_anim(list, read ? l.wait_anim_read : l.wait_anim, wait_icon_.ticks[read ? 1 : 0],
                            wx + l.wait_anim_x, wy + l.wait_anim_y, wait_icon_.alpha / 256.0);
    if (read) draw_interface_anim(list, l.read_mark_anim, 0, wx + l.wait_icon_x, wy + l.wait_icon_y, settings_.window_opacity);

    // Auto / skip mode bar (see mode_bar): the bar, its pin and close buttons, and the speed
    // slider's knob on its track.
    if (mode_slide_ > 0) {
        bool was_skip = skip_;
        skip_ = mode_bar_skip_; // the bar sliding out keeps its kind
        ModeBar b = mode_bar();
        skip_ = was_skip;
        double c = static_cast<double>(mode_slide_) / BarFrames();
        b.y += b.height * (1 - c);
        draw_frame(list, b.frame, b.x, b.y, c);
        for (int row : {b.row, b.row + 1}) {
            Json d = engine_.button(row);
            draw_frame(list, d["On"].as_int(-1), b.x + d["X"].as_double(), b.y + d["Y"].as_double(), c);
        }
        Json slider = engine_.button(b.row + 2);
        // Rows 32 / 35: the auto speed (0..32) or the skip speed (0..8).
        double speed = mode_bar_skip_ ? settings_.skip_speed / 8.0 : settings_.auto_speed / 32.0;
        draw_frame(list, slider["On"].as_int(-1), b.x + slider["X"].as_double() + std::clamp(speed, 0.0, 1.0) * slider["Width"].as_double(),
                   b.y + slider["Y"].as_double(), c);
    }
    if (control_slide_ > 0) draw_bar(list, control_bar_x(), 52, control_buttons(), bar_hover_, static_cast<double>(control_slide_) / BarFrames());
}

int Game::interface_frame(int anim, int64_t ticks) {
    const SpmAnimation* a = engine_.spm_animation(InterfaceSpm, anim);
    return a ? a->frame_at(ticks, true) : -1;
}

void Game::draw_frame_clipped(DrawList& list, int frame, double x, double y, double clip_top, double clip_bottom,
                              double opacity) {
    for (const auto& p : frame_pieces(frame)) {
        double top = y + p.dy, y0 = std::max(top, clip_top), y1 = std::min(top + p.dh, clip_bottom);
        if (y1 <= y0 || p.dh <= 0) continue;
        double scale = p.sh / p.dh;
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, false, p.effect});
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

// The system-screen backdrop (0x45ed10): the colour of columns 19-21, then Interlace.png, each at
// its column's alpha × the counter (0x41e050: alpha × pos / frames).
void Game::draw_backdrop(DrawList& list) {
    if (backdrop_ <= 0) return;
    const GameProfile::Layout& l = layout();
    int back = backdrop_frames();
    auto channel = [](int v) { return static_cast<uint32_t>(std::clamp(v * 16, 0, 255)); };
    int fill_alpha = l.back_alpha * 8 * backdrop_ / back;
    if (fill_alpha > 0)
        fill(list, 0, 0, ScreenWidth, ScreenHeight,
             static_cast<uint32_t>(std::min(fill_alpha, 255)) << 24 | channel(l.back_red) << 16 |
                 channel(l.back_green) << 8 | channel(l.back_blue));
    int interlace_alpha = l.interlace_alpha * 8 * backdrop_ / back;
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
    // 簡易ヘルプ: a dark box below the cursor with the Button.dat help text.
    if (!help_text_.empty()) {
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
    if (fast()) { // not while skipping (exe 0x44f46a checks 0x57eedc)
        schedule(1);
        return;
    }
    std::string path = engine_.game_dir();
    if (!path.empty() && path.back() != '/' && path.back() != '\\') path += '/';
    path += "Movie/" + file;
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
        movie_start_ = now_;
        if (!movie_->wave().empty()) {
            Json j = Json::object();
            j["Op"] = "play";
            j["Channel"] = "movie";
            j["Archive"] = "@movie";
            j["File"] = engine_.scene().movie_file;
            j["Volume"] = static_cast<double>(settings_.bgm_volume * movie_volume_ / 100.0);
            j["Loop"] = false;
            j["FadeMs"] = 0;
            request(j);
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
    if (waiting_ == WaitKind::Movie) {
        draw_movie(list_);
        draw_overlay(list_);
        return list_;
    }
    draw_world(list_);
    draw_second_pass(list_);
    draw_message(list_);
    if (system_slide_ > 0) draw_bar(list_, system_bar_x(), 54, system_buttons(), system_hover_, static_cast<double>(system_slide_) / BarFrames());
    if (save_bar_slide_ > 0) draw_save_bar(list_);
    draw_backdrop(list_);
    draw_backlog(list_);
    draw_choices(list_);
    for (auto& s : closing_screens_) s->draw(list_);
    if (screen_) screen_->draw(list_);
    draw_confirm(list_);
    draw_overlay(list_);
    return list_;
}

void Game::request(Json event) {
    const Json& e = event; // read without adding keys
    const std::string op = e["Op"].as_string();
    const std::string channel = e["Channel"].as_string();
    int fade = e["FadeMs"].as_int();
    if (op == "play") {
        auto data = engine_.read_file(e["Archive"].as_string(), e["File"].as_string());
        if (!data || !audio_.play(channel, std::move(*data), static_cast<float>(e["Volume"].as_double(1)),
                                  e["Loop"].as_bool(), fade))
            fprintf(stderr, "[Audio] cannot play %s/%s on %s\n", e["Archive"].as_string().c_str(),
                    e["File"].as_string().c_str(), channel.c_str());
    } else if (op == "stop") {
        audio_.stop(channel, fade);
    } else if (op == "stopall") {
        audio_.stop_all();
    } else if (op == "setvolume") {
        audio_.set_volume(channel, static_cast<float>(e["Volume"].as_double(1)), fade);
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
    if (op == "SaveSettings") { save_settings(); return ok; }
    if (op == "ApplySettings") { apply_settings(); return ok; }
    if (op == "ScriptNames") return engine_.script_names();
    if (op == "Events") return engine_.events();
    return engine_.call(r);
}

} // namespace nexas
