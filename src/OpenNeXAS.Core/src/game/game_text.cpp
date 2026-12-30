#include "game/game_internal.h"
#include "ui/own_ui.h"
#include <array>

namespace nexas {

// --- Typewriter ---

void Game::apply_face_changes(int up_to) {
    Generation gen = profile().generation;
    if (gen != Generation::Parfait && gen != Generation::Aozora) return;
    const auto& changes = engine_.scene().message.face_changes;
    bool changed = false;
    // Parfait 0x425bf0(row, 0x14): 20 frames (333 ms); Aozora 0x42f5d0(row, 0x14): 12 frames (200 ms).
    int fade_ms = fast() ? 0 : profile().rules.face_fade_ms;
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
    // BALDR SKY Steam stores read-at-once under row 707 (Dive1 head binding [0x833c70], the
    // gate at 0x5e50ac), not Majikoi's canonical row 127.
    const int read_once_key = profile().is_baldr_sky() ? 707 : Settings::ReadTextAtOnceRow;
    bool read_at_once = settings_.option(read_once_key) == 1 && engine_.scene().message_was_read;
    typing_read_at_once_ = read_at_once;
    // BALDR SKY Dive1 (parser 0x5e35d0, speed init 0x5e50ac..0x5e50db): text speed 32 only
    // sets the default speed — @m can still lower it and @w still pauses; read-at-once on a
    // read message forces speed 32 and suppresses @m/@w (+0x1ad) but @p/@t still hold. So
    // Baldr takes the legacy path below; other Majikoi profiles keep the instant path.
    if (profile().is_majikoi_family() && !profile().is_baldr_sky()) {
        if (fast() || m.text.empty() || settings_.text_speed >= 32 || read_at_once) {
            shown_chars_ = static_cast<int>(m.text.size());
            typing_forced_done_ = true;
            apply_face_changes(shown_chars_);
            return;
        }
        char_times_ = m.schedule(settings_.text_speed, settings_.option(Settings::PunctuationWaitRow) == 0);
    } else {
        // Parfait 0x4267e0:161, Aozora & BALDR SKY Dive1 (above): text_speed == 32 still runs @m/@w/@p/@t/@f/@h; read_at_once skips @m/@w/@f but still stops at @p/@t.
        if (fast() || m.text.empty()) {
            shown_chars_ = static_cast<int>(m.text.size());
            typing_forced_done_ = true;
            apply_face_changes(shown_chars_);
            return;
        }
        int spd = read_at_once ? 32 : settings_.text_speed;
        bool punc = !read_at_once && settings_.option(Settings::PunctuationWaitRow) == 0;
        char_times_ = m.schedule(spd, punc, read_at_once);
        if (own_ui_) own_ui_->schedule_typing(m, char_times_);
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
        if (!profile().is_majikoi_family())
            schedule(auto_wait_ms()); // Aozora 0x41a070 / Parfait 0x41a2b0: counter starts when last glyph appears
        else {
            // The counter runs from the message's start, or from when auto mode was turned on.
            // BALDR Auto Mode with row 713 set resets it at every threshold crossing (0x5c0194).
            int64_t base = std::max(message_start_, auto_ ? auto_since_ : 0);
            if (profile().is_baldr_sky() && auto_ && settings_.option(713) != 0 && baldr_auto_anchor_ == base)
                base = baldr_auto_phase_at_;
            schedule(auto_wait_ms() - static_cast<int>(now_ - base));
        }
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

// Dive1 0x5c0177: [0x833c84] (Steam Button.dat row 713, BALDR SKY only, default 0) gates the
// auto timer's voice wait. Nonzero: Auto Mode / @a advance at the auto threshold even while the
// message voice plays (0x5c0194 resets the counter and sets bl=1); zero: wait while the message
// has a voice flag [ecx+0x1ac] and voice channel [0x9c8ccc] is active (0x5c017f..0x5c0192).
// @e (wait state 0x20) outside Auto Mode still waits for its voice (0x5c0241..0x5c026e); inside
// Auto Mode the auto timer cuts that wait short once its threshold is reached.
bool Game::waits_for_voice() const {
    MessageEnd end = const_cast<Engine&>(engine_).scene().message.end;
    if (profile().is_baldr_sky() && settings_.option(713) != 0) {
        if (auto_ || end == MessageEnd::Auto) return false;
        return end == MessageEnd::AfterVoice;
    }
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
        // BALDR SKY Dive1 step 0x5e51f0 does the same on a manual advance (unsuppressed click at
        // caller 0x5c01f6 -> step 0x5c0278): seek via call 0x5e523c when pos < target*10
        // (0x5e5226), restore saved wait (0x5e5241), resume parsing (0x5e5276). Other
        // Majikoi-family profiles keep falling through until their exes are verified.
        if (hold_voice_) {
            if (!profile().is_majikoi_family() || profile().is_baldr_sky()) {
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
        stop["FadeMs"] = fast() ? 0 : profile().rules.voice_kill_fade_ms; // Aozora 0x41a070:1788 CVoice::Kill = 0 ms
        request(stop);
    }
    // A click closes Aozora's / the Majikoi-generation (Baldr Sky) notice box (CMessageBox +0x14,
    // 0x424330 / 0x467760) as it goes on; the script waits in WaitKind::Click.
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
    if (!profile().is_majikoi_family()) return; // Aozora 0x41a070 / Parfait: no 61-frame left/A hold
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
    if (panic_mode_ && engine_.is_open() && !profile().is_majikoi_family()) {
        // Aozora 0x411e00:1098 / Parfait 0x411810:360: Panic Mode freezes the entire game loop and only steps the 64-frame caret blink.
        panic_blink_ms_ += std::max(0, dt_ms);
        while (panic_blink_ms_ >= 16) {
            panic_blink_ms_ -= 16;
            panic_blink_ = (panic_blink_ + 1) & 0x3f;
        }
        return;
    }
    now_ += std::max(0, dt_ms);
    // BALDR Dive1 0x5c00f7 clears bl each frame; the auto timer counts while the message is
    // active and 0x5c0194 resets the counter on every threshold crossing. Track that phase so
    // row-713 @t holds only release on a crossing frame (not permanently once >= first elapsed).
    bool baldr_auto_tick = false;
    if (profile().is_baldr_sky() && auto_ && settings_.option(713) != 0 && engine_.is_open() &&
        (typing_ || (waiting_ && *waiting_ == WaitKind::Click))) {
        int64_t anchor = std::max(message_start_, auto_since_);
        if (baldr_auto_anchor_ != anchor) {
            baldr_auto_anchor_ = anchor;
            baldr_auto_phase_at_ = anchor;
        }
        int wait_ms = auto_wait_ms();
        if (wait_ms > 0 && now_ - baldr_auto_phase_at_ >= wait_ms) {
            baldr_auto_phase_at_ = now_;
            baldr_auto_tick = true;
        }
    }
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
        step_afterimages(id, v, false);
        step_queue(v);
    }
    for (auto& [id, v] : dying_layers_) {
        advance_wave(v);
        step_afterimages(id, v, false);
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
    int wave_shift = profile().rules.wave_shift;
    for (int64_t frame = now_ * 60 / 1000; view_.wave_frame < frame; ++view_.wave_frame) {
        if (ao_fx_paused) continue;
        view_.wave_phase += static_cast<int>(view_.wave_speed.at(view_.wave_frame * 1000 / 60)) << wave_shift;
        while (view_.wave_phase >= 0x10000) view_.wave_phase -= 0x10000;
        while (view_.wave_phase < 0) view_.wave_phase += 0x10000;
        view_.vwave_phase += static_cast<int>(view_.vwave_speed.at(view_.wave_frame * 1000 / 60)) << 6;
        while (view_.vwave_phase >= 0x10000) view_.vwave_phase -= 0x10000;
        for (auto* c : {&view_.col_wave, &view_.col_vwave})
            c->phase = (c->phase + (static_cast<int>(c->speed.at(view_.wave_frame * 1000 / 60)) << 6)) & 0xffff;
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
        } else if (profile().is_majikoi_family() && (!engine_.scene().particle_sets.empty() || !emitters_.empty()) &&
                   !engine_.scene().sprites_paused && !screen_ && !backlog_open_ && !confirm_) {
            // Majikoi A CScriptObjectGroup::Update (EXE A-1 0x4fdf20, vtable 0x6062ac): 60 Hz particle step.
            step_particles();
        }
        if (engine_.vm().has_script_objects() && !engine_.scene().sprites_paused && !screen_ && !backlog_open_ && !confirm_) {
            engine_.vm().step_script_objects();
            present();
        }
        step_battle();
        step_net();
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
        bool legacy = !profile().is_majikoi_family();
        // Aozora DAT_00a86894 / Parfait DAT_00e9a6d0: MenuEffect OFF / 瞬間表示 snaps bars instantaneously.
        bool instant_menu = legacy && settings_.effect_speed(95) >= 32;
        if (ao) {
            // Aozora CControlBar::Update (0x409b50): re-evaluate every frame (does not require window_visible).
            bool over = pointer_x_ >= control_bar_x() && pointer_y_ >= ScreenHeight - bar_height() && pointer_y_ < ScreenHeight;
            bool allow_ctrl = in_story() && !window_hidden_ && !auto_ && !skip_ && !system_bar_ && !screen_ && !backlog_open_ && !confirm_;
            if (!allow_ctrl) control_bar_ = touch_menu_ = false;
            else if (bar_pinned_ || touch_menu_) control_bar_ = true;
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
        if (!profile().is_majikoi_family())
            aozora_bar_step(*this, {bar_hover_ >= 0 ? bar_hover_ + 1 : -1, system_hover_ >= 0 ? 25 + system_hover_ : -1, aozora_mode_hover_});
        // The save bar opens while the pointer is in the screen's right column 42 (30) px and
        // closes otherwise unless pinned; it is closed while a system screen is open (0x482760).
        // Aozora 0x426d20:487-490: pointer trigger requires mouse_used_ (keeps current state when !mouse_used_).
        bool save_bar = save_bar_allowed() &&
                        (save_bar_pinned_ ||
                         (ao ? (mouse_used_ ? (pointer_x_ >= ScreenWidth - profile().ui_number(42, 30)) : (save_bar_slide_ > 0))
                             : (pointer_x_ >= ScreenWidth - profile().ui_number(42, 30))));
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
    for (int64_t frame = now_ * 60 / 1000; confirm_frame_ < frame; ++confirm_frame_) {
        step_confirm();
        if (own_ui_) own_ui_->step();
    }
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
            // BALDR Dive1 0x5c0177..0x5c01a2: with row 713 ([0x833c84]) set, the auto timer
            // threshold sets bl=1 only on a crossing frame even while voice plays. Wait 0x40
            // (@t, 0x5e48b2) then reaches 0x5c0278 -> 0x5e51f0, which seeks the voice to
            // target*10 if it is not past it (0x5e521b..0x5e523c), restores the previous wait
            // and resumes parsing.
            bool baldr_auto_t = h.voice_ms >= 0 && hold_voice_ && profile().is_baldr_sky() && auto_ &&
                                settings_.option(713) != 0 && baldr_auto_tick;
            if (h.voice_ms >= 0 && hold_voice_ && (pos < 0 || pos >= h.voice_ms || baldr_auto_t)) {
                if (baldr_auto_t && pos >= 0 && pos < h.voice_ms) audio_.seek_ms("voice", h.voice_ms);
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
        bool has_cur_voice = (profile().is_majikoi_family()) || !engine_.scene().message.voice.empty();
        bool voice_playing = waiting_ == WaitKind::Click && !fast() && has_cur_voice && audio_.is_playing("voice");
        bool reschedule = false;
        if (voice_playing && waits_for_voice()) {
            schedule(profile().rules.auto_wait_poll_ms);
            reschedule = true;
        } else if (voice_playing && profile().is_baldr_sky() && auto_ && settings_.option(713) != 0 &&
                   const_cast<Engine&>(engine_).scene().message.end == MessageEnd::AfterVoice) {
            // BALDR @e in Auto Mode with row 713 set: the auto counter also advances the message
            // (Dive1 0x5c0241..0x5c0278), so advance at voice end or at the auto threshold,
            // whichever comes first. A reset crossing (0x5c0194) consumes the threshold.
            int64_t base = std::max(message_start_, auto_since_);
            if (baldr_auto_anchor_ == base) base = baldr_auto_phase_at_;
            int elapsed = static_cast<int>(now_ - base);
            if (!baldr_auto_tick && auto_wait_ms() > elapsed) {
                schedule(1);
                reschedule = true;
            }
        }
        if (!reschedule) {
            if (waiting_ == WaitKind::Time || waiting_ == WaitKind::Click || waiting_ == WaitKind::BgmPos) {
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
    }
    ghosts_.erase(std::remove_if(ghosts_.begin(), ghosts_.end(), [&](const Ghost& g) { return g.opacity.done(now_); }),
                  ghosts_.end());
    if (transition_ && now_ >= transition_->start + transition_->ms) transition_.reset();
}

} // namespace nexas
