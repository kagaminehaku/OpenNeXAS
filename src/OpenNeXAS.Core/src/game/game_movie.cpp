#include "baldr_battle.h"
#include "game/game_internal.h"
#include "ui/own_ui.h"
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace nexas {

// --- Movies (0x00e) ---

void Game::start_movie(const std::string& file, int volume) {
    end_movie_quietly_ = false;
    movie_volume_ = volume;
    if (profile().is_majikoi_family() && fast()) { // Majikoi 0x44f46a & A-1 0x4c9757 skip on fast; Aozora 0x41f450 does not
        schedule(1);
        return;
    }
    // Majikoi S & Majikoi A 0x003 (S EXE 0x54f45a, A-1 EXE 0x49c010 / 0x49c36e): movies live in
    // Effect.pac (*.mpg) or disk Movie/<file>; open from archive in memory first, then disk.
    if (profile().is_majikoi_s_family()) {
        AssetRef ref = engine_.find(file, {"Effect", "Movie"});
        if (ref.valid()) {
            if (auto data = engine_.read_file(ref.archive, ref.file)) {
                Bytes buf = std::move(*data);
                std::string label = ref.archive + "/" + ref.file;
                movie_loading_ = std::async(std::launch::async,
                                            [b = std::move(buf), label]() mutable { return Movie::open_memory(std::move(b), label); });
                return;
            }
        }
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
            // Majikoi, Majikoi S (EXE 0x54f570) & Majikoi A (EXE A-1 0x49c405): scaled by bgm_volume (and master).
            double mv = profile().is_majikoi_family()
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
        // PanicMode image: S col 17 / A col 21 (EXE A-1 0x475061); earlier games col 7.
        std::string bmp = profile().is_majikoi_s_family() ? profile().s_text(17, "PanicMode.bmp")
                                                          : profile().text(7, "PanicMode.bmp");
        AssetRef ref = engine_.find(bmp, {"System"});
        if (!ref.valid()) ref = engine_.find("Fake.bmp", {"System"}); // Parfait Re-order (0x411810)
        if (ref.valid()) {
            draw_texture(list_, {ref.archive, ref.file, false, {}}, 0, 0, ScreenWidth, ScreenHeight, 1.0);
        } else {
            fill(list_, 0, 0, ScreenWidth, ScreenHeight, 0xFFFFFFFF);
        }
        if (!profile().is_majikoi_family() && panic_blink_ < 32)
            fill(list_, 3, 41, 1, 18, 0xFF000000); // Aozora 0x410750 / Parfait 0x411c00: Notepad blinking caret (3, 41..58)
        return list_;
    }
    if (waiting_ == WaitKind::Movie) {
        draw_movie(list_);
        draw_overlay(list_);
        if (profile().is_majikoi_family()) draw_cursor(list_); // Aozora 0x4107c0 / Parfait: no cursor over movie
        return list_;
    }
    draw_world(list_);
    if (own_ui_) {
        const size_t first = list_.items.size();
        own_ui_->draw(list_);
        for (size_t i = first; i < list_.items.size(); ++i)
            list_.items[i].x += static_cast<float>(exe_shake_.win_x), list_.items[i].y += static_cast<float>(exe_shake_.win_y);
        if (screen_) screen_->draw(list_);
        own_ui_->draw_question(list_);
        if (exiting_) fill(list_, 0, 0, ScreenWidth, ScreenHeight, 0xFF000000);
        else draw_cursor(list_);
        return list_;
    }
    draw_second_pass(list_, false);
    draw_fight(list_);
    draw_training(list_);
    draw_message(list_);
    draw_second_pass(list_, true);
    draw_notice_box(list_);
    if (profile().generation == Generation::Aozora)
        aozora_draw_event_chip(*this, list_, engine_.scene().aozora_event_chip, engine_.scene().aozora_event_chip_x,
                               engine_.scene().aozora_event_chip_y);
    if (system_slide_ > 0) {
        int sb_bg = profile().is_majikoi_family() ? interface_frame(profile().ui_number(189, 34)) : 54;
        draw_bar(list_, system_bar_x(), sb_bg, active_system_buttons(), system_hover_, static_cast<double>(system_slide_) / BarFrames());
    }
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

bool Game::start_exit_skit() {
    engine_.save_global();
    save_settings();
    if (!profile().is_majikoi_s_family() || in_exit_skit_ || profile().exit_script.empty() || !engine_.is_open()) {
        finish_exit();
        return false;
    }
    // S EXE 0x51665e / 0x55cd9a / 0x569ceb; A-1 EXE 0x489970 / 0x46da70 / 0x4c94f0: close PanicMode
    // and UI, set in-exit-skit flag (S 0x82956e / A-1 0x676536), and run System.bin #1 (checked against
    // ButtonEx.dat global flag 2 at the top of System.bin #1).
    if (panic_mode_) toggle_panic_mode();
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
    touch_menu_ = false;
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
    auto_ = skip_ = hold_skip_ = click_fast_ = false;
    audio_.stop_all();
    engine_.reset_audio();
    in_exit_skit_ = true;
    if (!start_script(profile().exit_script, profile().exit_function)) {
        finish_exit();
        return false;
    }
    return true;
}

void Game::begin_exit() {
    engine_.save_global();
    save_settings();
    if (profile().is_majikoi_s_family() && engine_.is_open()) {
        start_exit_skit();
        return;
    }
    if (profile().is_majikoi_family() || !engine_.is_open()) {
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
    int fade_ms = profile().rules.exit_fade_ms;
    audio_.stop("bgm", fade_ms);
    audio_.stop("bgm2", fade_ms);
    if (int sv = profile().rules.sysvoice_exit; sv >= 0) play_system_voice(sv);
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
        // Voice mute switch per character (Settings::voice_switch_on). Returns before releasing the previous voice.
        if (int sw = e["VoiceSwitch"].is_null() ? -1 : e["VoiceSwitch"].as_int();
            sw >= 0 && !settings_.voice_switch_on(profile(), sw)) {
            return;
        }
        if (e["IfIdle"].as_bool() && audio_.is_playing(channel)) return; // Aozora 0x0bc (0x41e790)
        auto data = engine_.read_file(e["Archive"].as_string(), e["File"].as_string());
        int64_t loop_start = e["LoopStart"].is_null() ? 0 : static_cast<int64_t>(e["LoopStart"].as_int());
        int64_t start_sample = e["StartSample"].is_null() ? 0 : static_cast<int64_t>(e["StartSample"].as_int());
        float start_vol = e["StartVolume"].is_null() ? -1.0f : static_cast<float>(e["StartVolume"].as_double(-1.0));
        double volume = e["Volume"].as_double(1);
        if (profile().is_parfait_remake()) { // each character's voice and the system voice have a volume of their own
            if (!e["VoiceSwitch"].is_null()) volume *= settings_.slider(kParfaitRemakeVoiceVolumes + e["VoiceSwitch"].as_int());
            else if (channel == "sysvoice") volume = settings_.slider(kParfaitRemakeSettings + 284);
        }
        if (!data || !audio_.play(channel, std::move(*data), static_cast<float>(volume),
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
    if (op == "StartScript") { ok["Ok"] = start_script(r["File"].as_string(), r["Function"].as_int()); return ok; }
    // The touch bar's Auto / Skip / Log: switching a mode on, or the backlog, only where the
    // keys could (in the story, no system screen or question open); a mode always goes off.
    bool free_play = in_story() && !screen_ && !confirm_ && !panic_mode_;
    if (op == "ToggleAuto") { if (auto_ || (free_play && !backlog_open_)) toggle_auto(); return ok; }
    if (op == "ToggleSkip") { if (skip_ || (free_play && !backlog_open_)) toggle_skip(); return ok; }
    if (op == "Backlog") { // a second press closes it, as Escape does
        if (screen_ && screen_->is_backlog()) screen_->key("Escape");
        else if (backlog_open_ || free_play) {
            if (!backlog_open_) system_bar_ = touch_menu_ = false; // the menus close, as a bar button does
            open_backlog();
        }
        return ok;
    }
    // The touch bar's Menu: the bars a mouse reaches, in turn. 1: the control bar (Save, Load,
    // Config…; a mouse opens it at the screen's bottom edge), held open (touch_menu_); skipped
    // when it is pinned (Parfait's default). 2: the system bar (Title, Exit; right click in
    // マジこい！). 3: both closed. Elsewhere (a system screen, the backlog, a question, the
    // title) {"Handled": false}: the frontend sends a right click, the screens' back.
    if (op == "Menu") {
        Json r2 = Json::object();
        bool open = (touch_menu_ || system_bar_) && !screen_ && !backlog_open_ && !confirm_;
        if (!open && !(free_play && !backlog_open_ && !auto_ && !skip_ && !window_hidden_)) {
            r2["Handled"] = false;
            return r2;
        }
        if (system_bar_) { // 3
            system_bar_ = false;
            touch_menu_ = false;
        } else if (touch_menu_ || bar_pinned_) { // 2
            touch_menu_ = false;
            system_bar_ = true;
        } else { // 1
            touch_menu_ = true;
        }
        if (system_bar_) control_bar_ = false;
        update_control_bar(pointer_x_, pointer_y_);
        r2["Handled"] = true;
        return r2;
    }
    if (op == "OpenScreen") { // "Save", "Load" or "Config", as the bar buttons open them; "Extras" (Mode 0-3)
        std::string which = r["Screen"].as_string();
        if (which == "Save" && can_save()) screen_ = make_save_screen(*this, true);
        else if (which == "Load") screen_ = make_save_screen(*this, false);
        else if (which == "Config") screen_ = make_config_screen(*this);
        else if (which == "Extras") {
            extra_pick_ = {-1, -1};
            screen_ = make_extras_screen(*this, std::clamp(r["Mode"].as_int(0), 0, 3), 0xf,
                                         [this](int m, int entry) { extra_pick_ = {m, entry}; });
            if (screen_) {
                screen_->on_close = [this] {
                    if (extra_pick_.first >= 0) {
                        auto [m, entry] = extra_pick_;
                        extra_pick_ = {-1, -1};
                        start_extra(m, entry);
                    }
                };
            }
        } else {
            return Json();
        }
        return screen_ ? ok : Json();
    }
    if (op == "SaveSlot") { ok["Ok"] = save_slot(r["Slot"].as_int()); return ok; }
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
    if (op == "LoadSlot") { ok["Ok"] = load_slot(r["Slot"].as_int()); return ok; }
    if (op == "SkipUnread") {
        settings_.options[Settings::SkipModeRow] = r["On"].as_bool() ? 0 : 1;
        save_settings();
        return ok;
    }
    if (op == "RequestClose") {
        // Window close button / Alt+F4: Majikoi S (EXE 0x516490) & Majikoi A (EXE A-1 0x489970).
        Json r2 = Json::object();
        // Nothing runs (the scripts could not start): no scene to ask in, so the window just closes.
        if (!engine_.is_open() || !profile().is_majikoi_s_family() || engine_.vm().is_ended()) {
            r2["Handled"] = false;
            return r2;
        }
        if (in_exit_skit_) {
            // S EXE 0x5164ce / 0x5165ed; A-1 EXE 0x4899b0 / 0x489b12: already in exit skit -> skip confirm and close immediately.
            engine_.save_global();
            save_settings();
            finish_exit();
            r2["Handled"] = false;
            return r2;
        }
        if (!confirm_) confirm(8, [this] { begin_exit(); });
        r2["Handled"] = true;
        return r2;
    }
    if (op == "State") {
        Json j = Json::object();
        j["Open"] = engine_.is_open();
        j["Auto"] = auto_;
        j["Skip"] = skip_;
        j["SkipUnread"] = settings_.skip_unread();
        j["CanSave"] = can_save();
        j["Menu"] = touch_menu_ || system_bar_; // the touch bar's Menu lit
        j["SystemBar"] = system_bar_;
        j["ControlBar"] = control_bar_;
        // The story is read: a finger that moves drags nothing. (The bar of Aozora's Auto mode has a slider.)
        j["Reading"] = engine_.is_open() && !screen_ && !confirming() && !backlog_open_ && !(own_ui_ && own_ui_->has_page()) &&
                       !(auto_ && mode_slide_ > 0) && waiting_ != WaitKind::Movie && waiting_ != WaitKind::Button;
        if (const BaldrBattle* battle = engine_.battle(); battle && battle->fighting()) j["Fighting"] = true;
        if (net_fighting()) j["Fighting"] = true;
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
    if (op == "DebugLog") { set_debug_log(r["Path"].as_string()); return ok; } // "" stops it
    if (op == "ApplySettings") { apply_settings(); return ok; }
    if (op == "ScriptNames") return engine_.script_names();
    if (op == "Events") return engine_.events();
    return engine_.call(r);
}

} // namespace nexas
