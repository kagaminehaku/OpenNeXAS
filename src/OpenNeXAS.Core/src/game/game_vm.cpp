#include "baldr_battle.h"
#include "game/game_internal.h"
#include "force.h"
#include "ui/own_ui.h"
#include <array>
#include <cstdio>

namespace nexas {

// --- Driving the VM ---

// The player is in the story and the scripts allow the menus, bars and shortcut keys (0x013/0x014).
bool Game::in_story() const {
    return waiting_ && (*waiting_ == WaitKind::Click || *waiting_ == WaitKind::Choice || *waiting_ == WaitKind::Time) &&
           const_cast<Engine&>(engine_).scene().menus_enabled;
}

bool Game::can_save() const {
    // Baldr Sky Dive1 waits ([0x76faa4], dispatcher 0x5f7050): movie 0x8000 (PlayMovie case
    // 0x5f35f7 -> 0x5f00c9), button 0x40000 (0x6230b4, Dive1 slot 0x0a9), load menu
    // 0x100000 (0x5ee949) and explicit click wait 4 (0x6229c9).
    if (engine_.is_open() && profile().is_majikoi_s_family() && in_exit_skit_)
        return false; // System.bin #1 disables save ("終了時の掛け合いでは使用出来ません": S 0x00f, A 0x013)
    if (engine_.is_open() && !profile().is_majikoi_family() && playing_extra_)
        return false; // Aozora 0x4130f0:2035 / Parfait 0x4143c0:2743: Save/Load blocked in Replay/Event Mode
    if (script_save_) return engine_.is_open();
    return engine_.is_open() && waiting_ &&
           (*waiting_ == WaitKind::Click || *waiting_ == WaitKind::Choice ||
            (*waiting_ == WaitKind::SystemMenu && engine_.scene().in_select_map)) &&
           !const_cast<Engine&>(engine_).vm().is_ended();
}

bool Game::start_front_script(const std::string& file, int function) {
    front_script_ = profile().is_majikoi_family();
    const bool ok = start_script(file, function);
    front_script_ = false;
    return ok;
}

bool Game::start_script(const std::string& file, int function, const std::vector<int>& args) {
    if (!engine_.can_start(file, function)) {
        status("Cannot start " + file + " #" + std::to_string(function));
        return false;
    }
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
    bool ok = args.empty() ? engine_.start(file, function) : engine_.start(file, function, args);
    if (!ok) {
        status("Cannot start " + file + " #" + std::to_string(function));
        return false;
    }
    status(file + " #" + std::to_string(function));
    if (front_script_) {
        front_script_ = false;
        engine_.scene().menus_enabled = false;
    }
    continue_vm();
    return true;
}

void Game::return_to_title() {
    engine_.leave_baldr_mode();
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
    extras_clear_playlist();
    choice_points_.clear();
    choices_.clear();
    closing_choices_.clear();
    hovered_button_ = -1;
    stand_views_.clear();
    layer_views_.clear();
    dying_layers_.clear();
    dying_stands_.clear();
    ghosts_.clear();
    emitters_.clear();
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
    if (profile().generation == Generation::Aozora || profile().is_majikoi_s_family() ||
        !profile().title_script.empty()) {
        // Aozora: System.dat +0x428 / +0x4a8 (Aozora.exe 0x411867: CMain_0041ff50(&DAT_00a86fa8, DAT_00a87028)).
        // Majikoi S (cols 67/68, EXE 0x55d48a) & Majikoi A (cols 92/93, EXE A-1 0x46d9a0): System.bin #11 (neither has #30).
        // Baldr Sky: System.dat columns 67/68 (Dive1 EXE 0x5ea516/0x5ea51d, 0x9d2cf8 / 0x9d2cdc -> 0x5f6ed0):
        // System.bin #1 (title wrapper), not #30.
        const std::string& script = profile().title_script.empty() ? std::string("System.bin") : profile().title_script;
        start_front_script(script, profile().title_function);
        return;
    }
    start_front_script("System.bin", profile().rules.title_function); // Majikoi fallback: System.bin #30 title entry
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
    if (profile().is_baldr_sky() && waiting_ && *waiting_ == WaitKind::Choice) {
        // Dive1 0x5f764a..0x5f775d (choice wait state 0x20000 ends when [0x9d2774] == 0):
        // setting [0x833c7c] (Steam Button.dat row 712) stops Auto Mode after the choice and
        // setting [0x833c80] (row 715) stops Skip Mode; zero keeps both running. Shared by
        // selection, cancellation and timeout because all three resume through here.
        if (settings_.option(712) != 0) auto_ = false;
        if (settings_.option(715) != 0) {
            skip_ = false;
            skip_all_ = false;
        }
    }
    if (result) engine_.resume(*result);
    else engine_.resume();
    waiting_.reset();

    engine_.vm().replay = playing_extra_ && (profile().generation != Generation::Aozora || extra_mode_ == 2);
    engine_.vm().event_mode = playing_extra_ && extra_mode_ == 3;
    if (engine_.vm().force) {
        const auto speed = settings_.options.find(force::FadeSpeed);
        engine_.vm().force_fade_speed = speed == settings_.options.end() ? force::option_default(force::FadeSpeed) : speed->second;
    }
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
        if (own_ui_) {
            open_parfait_title();
            screen_ = own_ui_->extras(1);
            return;
        }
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

    // BALDR SKY Steam builtin 0x02c (Dive1 slot 0x02c 0x5f37b6 -> 0x5eec50 -> 0x5bc910) writes
    // its autosave synchronously and returns to the VM without setting a wait state. In BALDR
    // this is the only producer of scene_.autosave and it yields with WaitKind::Time, 0, so the
    // marker distinguishes it from real Aozora Wait(0, mode) click waits.
    const bool autosave_yield = engine_.scene().autosave;
    present();
    if (autosave_yield) {
        engine_.scene().autosave = false;
        autosave();
    }
    waiting_ = wait.kind;
    wait_skip_mode_ = wait.skip_mode;
    switch (wait.kind) {
    case WaitKind::Time:
        if (wait.ms <= 0) {
            if (profile().is_baldr_sky() && autosave_yield) {
                // Resume on the next frame (no recursion if 0x02c is called repeatedly) after
                // the autosave has been written, instead of stopping on an invisible click wait.
                schedule(1);
            } else if (autosave_yield) {
                schedule(1); // Majikoi's 0x02c (0x4540f0) waits for nothing either
            } else if (fast() && wait.skip_mode != 2) schedule(1);
            // Aozora Wait(0, mode) (0x41b1d0 / 0x41ffb0): waits for click / auto (mode 0) or skip (mode != 2).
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
        if (wait.restart_auto_delay) message_start_ = now_;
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
        if (profile().is_majikoi_s_family() && (in_exit_skit_ || engine_.scene().quit_requested)) {
            save_settings();
            finish_exit();
        } else {
            status("End of script");
        }
        break;
    }
}

// Aozora Next-Choice Jump (CMain_0041ae10 / 0x410f90:833): silently fast-forward the VM until a
// Choice (-1), an unread line (-2), or builtin 0x022 stop_next_choice (-3).
void Game::run_next_choice_jump() {
    if (!engine_.is_open()) return;
    if (BaldrBattle* battle = engine_.battle()) { // nobody plays the fights on the way
        battle->played = false;
        battle->win();
    }
    pass_net();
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
        if (profile().is_majikoi_s_family() && (in_exit_skit_ || engine_.scene().quit_requested)) {
            save_settings();
            finish_exit();
        } else {
            status("End of script");
        }
    }
    if (reason == -1) info(program_text("次の選択肢まで進みました"));
    else if (reason == -2) info(program_text("未読文で停止しました"));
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
    if (p.is_platinum()) {
        char file[24];
        std::snprintf(file, sizeof file, "Scene_%02d.bin", entry + 1);
        screen_.reset();
        start_script(file, 0);
        return;
    }
    if (mode == 2 && !p.is_majikoi_family()) {
        start_script(p.generation == Generation::Parfait ? "Replay.bin" : "ReplayMode.bin", entry);
        return;
    }
    if (p.is_majikoi_s_family()) {
        // EXE A-1 0x4a8fdf..0x4a9044: loads ReplayMode.bin / EventMode.bin function 0 (s_text 69/71,
        // s_number 70/72 -> A cols 94..97) and binds ReplayMode.dat / EventMode.dat col 0 as arg 0.
        start_script(p.s_text(mode == 2 ? 69 : 71, mode == 2 ? "ReplayMode.bin" : "EventMode.bin"),
                     p.s_number(mode == 2 ? 70 : 72, 0), {table[entry][0]});
        return;
    }
    start_script(p.text(mode == 2 ? 71 : 72, mode == 2 ? "ReplayMode.bin" : "EventMode.bin"), table[entry][0]);
}

void Game::open_system_menu(int id) {
    auto resume = [this] { continue_vm(); };
    if (own_ui_ && own_ui_->open(id)) return;
    if (id >= static_cast<int>(builtin::BaldrMenu) && id < static_cast<int>(builtin::BaldrMenu) + 10) return open_baldr_menu(id - static_cast<int>(builtin::BaldrMenu));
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
        if (int sv = profile().rules.sysvoice_save; sv >= 0) play_system_voice(sv);
        screen_ = make_save_screen(*this, true);
        if (profile().baldr_2009 && screen_) {
            script_save_ = true;
            screen_->on_close = [this, resume] {
                script_save_ = false;
                resume();
            };
            return;
        }
        break;
    case builtin::GameOver:
    case builtin::GameOver + 1:
        engine_.scene().pending_audio.push_back({AudioKind::Se, -1, true, "MVGameOver", 100, false, 0});
        engine_.scene().pending_audio.push_back({AudioKind::Bgm, 0, false, "", 0, false, 800});
        if (id == builtin::GameOver) return open_game_over();
        screen_ = make_game_over_screen(*this, false, false);
        break;
    case builtin::AskToSave:
        confirm(0, [this] { continue_vm(1); }, [this] { continue_vm(0); });
        return;
    case builtin::OpenLoadMenu:
        if (int sv = profile().rules.sysvoice_load; sv >= 0) play_system_voice(sv);
        screen_ = make_save_screen(*this, false);
        break;
    case builtin::OpenConfig:
        if (int sv = profile().rules.sysvoice_config; sv >= 0) play_system_voice(sv);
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
    const bool zoom_restart = sv.zoom_serial != view_.zoom_serial;
    if (zoom_restart) view_.zoom_serial = sv.zoom_serial;
    auto follow_zoom = [&](Tween& t, double target, int ms, int easing) {
        if (!zoom_restart && t.to == target) return; // BALDR 0x0ff restarts even for the same target
        if (fast() || ms <= 0) t.set(target);
        else t.go(target, now_, ms, easing);
    };
    follow_zoom(view_.zoom_x, sv.zoom_x, sv.zoom_ms, sv.zoom_easing);
    follow_zoom(view_.zoom_y, sv.zoom_y, sv.zoom_ms, sv.zoom_easing);
    follow_zoom(view_.cx, sv.cx, sv.zoom_ms, sv.zoom_easing);
    follow_zoom(view_.cy, sv.cy, sv.zoom_ms, sv.zoom_easing);
    follow(view_.yaw, sv.yaw, sv.turn_ms);
    follow(view_.pitch, sv.pitch, sv.turn_ms);
    if (sv.scroll_put) view_.dx.set(sv.scroll_put_x), view_.dy.set(sv.scroll_put_y);
    if (sv.bg_zoom_put) view_.bg_zoom_x.set(sv.bg_zoom_put_x), view_.bg_zoom_y.set(sv.bg_zoom_put_y);
    engine_.scene().screen.scroll_put = engine_.scene().screen.bg_zoom_put = false;
    follow_eased(view_.dx, sv.dx, sv.scroll_ms, sv.scroll_easing);
    follow_eased(view_.dy, sv.dy, sv.scroll_ms, sv.scroll_easing);
    erase_where(plane_views_, [&](const auto& entry) { return !scene.planes.count(entry.first); });
    for (const auto& [number, plane] : scene.planes) {
        PlaneView& view = plane_views_[number];
        follow_eased(view.x, plane.x, plane.move_ms, plane.move_easing);
        follow_eased(view.y, plane.y, plane.move_ms, plane.move_easing);
        follow_eased(view.dx, plane.dx, plane.scroll_ms, plane.scroll_easing);
        follow_eased(view.dy, plane.dy, plane.scroll_ms, plane.scroll_easing);
    }
    follow(view_.bg_zoom_x, sv.bg_zoom_x, sv.bg_zoom_ms);
    follow(view_.bg_zoom_y, sv.bg_zoom_y, sv.bg_zoom_ms);
    follow_eased(view_.bg_x, sv.bg_x, sv.bg_move_ms, sv.bg_move_easing);
    follow_eased(view_.bg_y, sv.bg_y, sv.bg_move_ms, sv.bg_move_easing);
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
    for (auto [v, s] : {std::pair{&view_.col_wave, &sv.col_wave}, std::pair{&view_.col_vwave, &sv.col_vwave}}) { // 0x0f7, 0x0f9
        follow_eased(v->amp, s->amp, s->ms, s->easing);
        follow_eased(v->speed, s->speed, s->ms, s->easing);
        v->freq = s->freq;
    }
    follow_eased(view_.row_noise, sv.row_noise.value, sv.row_noise.ms, sv.row_noise.easing);
    follow_eased(view_.row_noise_rate, sv.row_noise.rate, sv.row_noise.ms, sv.row_noise.easing);
    follow_eased(view_.col_noise, sv.col_noise.value, sv.col_noise.ms, sv.col_noise.easing);
    follow_eased(view_.col_noise_rate, sv.col_noise.rate, sv.col_noise.ms, sv.col_noise.easing);
    follow_eased(view_.blur_strength, sv.blur_strength * 256 / 100, sv.blur_ms, sv.blur_easing); // × 256 / 100 (0x444100)
    follow_eased(view_.blur_distance, sv.blur_distance, sv.blur_ms, sv.blur_easing);
    follow_eased(view_.blur_copies, sv.blur_copies, sv.blur_ms, sv.blur_easing);
    view_.blur_pattern = sv.blur_pattern;
    follow_eased(view_.trail_alpha, sv.trail_alpha, sv.trail_ms, sv.trail_easing);
    follow_eased(view_.trail_zoom, sv.trail_zoom, sv.trail_ms, sv.trail_easing);
    follow_eased(view_.trail_speed, sv.trail_speed, sv.trail_ms, sv.trail_easing);
    view_.trail_angle = sv.trail_angle;
    // 0x106 (BALDR SKY Steam, type 0x11): stamp on every call (serial), so a same-level
    // re-call restarts from the current animated value (manager +0x5d0 counter, Dive1
    // 0x5c874b) like the exe starters; the target check covers a just-loaded level.
    if (sv.mosaic_serial != view_.mosaic_serial || view_.mosaic_level.to != sv.mosaic_level) {
        view_.mosaic_serial = sv.mosaic_serial;
        if (fast() || sv.mosaic_ms <= 0) view_.mosaic_level.set(sv.mosaic_level);
        else view_.mosaic_level.go(sv.mosaic_level, now_, sv.mosaic_ms, sv.mosaic_easing);
    }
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
        last_voice_char_ = scene.speaker_char;
        last_voice_volume_ = scene.message.voice_volume;
    } else if (!profile().is_majikoi_family() && scene.message_serial != typed_serial_) {
        last_voice_.clear(); // Parfait 0x427080 & Aozora 0x42fe60: voice replay only replays current line's voice
        last_voice_char_ = -1;
        last_voice_volume_ = 100;
    }
    if (scene.message_serial != typed_serial_) start_typing();
    if (waiting_ != WaitKind::Click) set_click_wait(false);
    choices_.clear();
}

const QueuedSpriteAction* Game::waiting_action(const SceneState& scene, const LayerView* view, bool is_stand, int target,
                                               QueuedSpriteAction::Kind kind, bool& pending) const {
    pending = false;
    if (view)
        for (const auto& q : view->queue)
            if (q.kind == kind) {
                pending = true;
                return &q;
            }
    const QueuedSpriteAction* first = nullptr;
    for (size_t k = 0; k < scene.queued_actions.size(); ++k) {
        const QueuedSpriteAction& q = scene.queued_actions[k];
        if (q.is_stand != is_stand || q.target != target || (k < action_done_.size() && action_done_[k])) continue;
        if (q.kind == QueuedSpriteAction::Kind::Clear) first = nullptr; // the ones before are over (0x475c50)
        else if (q.kind == kind && !first) first = &q;
    }
    return first && !first->now ? first : nullptr;
}

void Game::hold_waiting(const SceneState& scene, const LayerView* view, bool is_stand, int target, ImageLayer& layer) const {
    bool pending = false;
    if (auto* q = waiting_action(scene, view, is_stand, target, QueuedSpriteAction::Kind::Fade, pending)) {
        layer.opacity = pending ? view->opacity.to : q->old_opacity;
        layer.blit = pending ? view->layer.blit : q->old_blit;
    }
    if (auto* q = waiting_action(scene, view, is_stand, target, QueuedSpriteAction::Kind::Pulse, pending))
        layer.pulse = pending ? view->layer.pulse : q->old_pulse;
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
        hold_waiting(scene, created ? nullptr : &view, true, slot, layer);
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
            if (profile().is_majikoi_family()) {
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
            if (profile().is_majikoi_family()) {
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
        follow_blur(view, layer.blur);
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

    // A rotation or turn with an action on the queue or in this step is left to it (run_sprite_actions).
    auto left_to_queue = [&](int slot, const LayerView& v, QueuedSpriteAction::Kind k) {
        for (const auto& q : v.queue)
            if (q.kind == k) return true;
        for (size_t j = 0; j < scene.queued_actions.size(); ++j) {
            const QueuedSpriteAction& q = scene.queued_actions[j];
            if (q.is_stand && q.target == slot && q.kind == k && !(j < action_done_.size() && action_done_[j])) return true;
        }
        return false;
    };
    for (const auto& [slot, state] : scene.stands) { // Parfait Remake 0x109
        auto it = stand_views_.find(slot);
        if (it == stand_views_.end()) continue;
        LayerView& v = it->second;
        if (state.rotate_cycle.period_ms > 0) {
            if (!v.angle_cycle || !(v.angle_pulse == state.rotate_cycle)) start_angle_cycle(v, state.rotate_cycle);
        } else if (v.angle_cycle) {
            v.angle.set(v.angle_at(now_));
            v.angle_cycle = false;
        }
    }
    for (const auto& [slot, rot] : scene.stand_rotations) {
        auto it = stand_views_.find(slot);
        if (it == stand_views_.end() || it->second.angle.to == rot.first) continue;
        if (left_to_queue(slot, it->second, QueuedSpriteAction::Kind::Rotate)) continue;
        if (fast() || rot.second <= 0) it->second.angle.set(rot.first);
        else it->second.angle.go(rot.first, now_, rot.second);
    }
    for (auto& [slot, v] : stand_views_) {
        const auto it = scene.stand_scales.find(slot);
        const auto to = it == scene.stand_scales.end() ? SceneState::StandScale{} : it->second;
        if (v.scale_x.to == to.x && v.scale_y.to == to.y) continue;
        if (fast() || to.ms <= 0) v.scale_x.set(to.x), v.scale_y.set(to.y);
        else v.scale_x.go(to.x, now_, to.ms), v.scale_y.go(to.y, now_, to.ms);
    }
    for (const auto& [slot, record] : scene.stand_turns) {
        auto it = stand_views_.find(slot);
        if (it == stand_views_.end()) continue;
        LayerView& v = it->second;
        Turn3d turn = record;
        bool pending = false;
        if (auto* q = waiting_action(scene, &v, true, slot, QueuedSpriteAction::Kind::Swing, pending)) {
            if (pending || !q->had_turn) continue;
            turn = q->old_turn;
        }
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
        if (left_to_queue(slot, v, QueuedSpriteAction::Kind::Turn)) continue;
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

    for (const auto& [id, record] : scene.images) {
        // removed and shown again since the last frame: a new sprite
        if (auto it = layer_views_.find(id); it != layer_views_.end() && it->second.layer.sprite_serial != record.sprite_serial)
            layer_views_.erase(it);
        bool created = !layer_views_.count(id);
        LayerView& view = layer_views_[id];
        // BALDR SKY occupied ShowImage/ShowSpm: the rewritten record is what saves keep, while
        // the existing sprite draws from its live snapshot (record.live); ordinary shows and
        // other profiles have no snapshot and use the record as before.
        ImageLayer layer = record.live ? *record.live : record;
        layer.sprite_serial = record.sprite_serial;
        layer.live.reset();
        hold_waiting(scene, created ? nullptr : &view, false, id, layer);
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
        if (created || view.layer.file != layer.file) {
            view.nmv_start = layer.is_nmv() ? now_ : -1;
        }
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
        // 0x057: started by its queue action; here only a loaded one starts and 0x056 ends one.
        if (!queued(QueuedSpriteAction::Kind::RotateCycle) && !queued(QueuedSpriteAction::Kind::Rotate)) {
            if (created && layer.rotate_cycle.period_ms > 0) {
                start_angle_cycle(view, layer.rotate_cycle);
            } else if (view.angle_cycle && layer.rotate_cycle.period_ms <= 0) {
                view.angle.set(view.angle_at(now_));
                view.angle_cycle = false;
            }
        }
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
        if (!queued(QueuedSpriteAction::Kind::Clip)) // 0x066
            for (int k = 0; k < 4; ++k) {
                if (view.clip[k].to == layer.args066[k]) continue;
                if (!fast() && !created && layer.clip_ms > 0) view.clip[k].go(layer.args066[k], now_, layer.clip_ms, layer.clip_easing);
                else view.clip[k].set(layer.args066[k]);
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
        if (!queued(QueuedSpriteAction::Kind::Spin) && view.spin.to != layer.spin_rate) {
            if (fast() || layer.spin_ms <= 0) view.spin.set(layer.spin_rate);
            else view.spin.go(layer.spin_rate, now_, layer.spin_ms, layer.spin_easing);
        }
        if (!queued(QueuedSpriteAction::Kind::Afterimage) && layer.after.serial != view.after.serial) {
            const Afterimage& a = layer.after;
            view.after = a;
            int ams = fast() ? 0 : a.ms;
            for (auto [tw, to] : {std::pair<Tween*, int>{&view.after_p, a.p}, {&view.after_q, a.q}, {&view.after_r, a.r}}) {
                double from = tw->at(now_);
                tw->set(from);
                if (ams > 0) tw->go(to, now_, ams, a.easing);
                else tw->set(to);
            }
            if (view.after_frame < 0) view.after_frame = now_ * 60 / 1000;
        }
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
        follow_blur(view, layer.blur);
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

} // namespace nexas
