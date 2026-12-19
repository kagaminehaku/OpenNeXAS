// Aozora (2006) builtins (Aozora.exe dispatcher 0x420853).
#include "script_vm.h"
#include "vm/script_vm_shared.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace nexas {

// Aozora (2006) builtin dispatcher: jump table at 0x421cf4 in Aozora.exe (cases 0x000..0x0cd).
bool ScriptVm::call_builtin_aozora(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    argc = std::min(argc, static_cast<int>(args_.size()));
    std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);

    const int n = static_cast<int>(args.size());
    auto I = [&](int i) { return i < n ? args[i].value : 0; };
    auto S = [&](int i) -> const std::string& {
        static const std::string empty;
        return i < n && args[i].is_string ? prog.str(args[i].value) : empty;
    };
    auto aozora_fade_blit = [](int mode) {
        static const int table[] = {0x10, 0x20, 0x80, 0x100, 0x200};
        return mode >= 0 && mode < 5 ? table[mode] : 0x80;
    };

    r_[0] = 0;
    switch (id) {
    // --- System screens & flow ---
    case 0x000: { // ResetScene / NewGame init (called right before JumpFile('プロローグ01.bin', 0))
        auto audio = std::move(scene_.pending_audio);
        scene_.reset();
        scene_.pending_audio = std::move(audio);
        sys_vars_.clear();
        busy_.clear();
        current_bgm_row_ = current_bgm2_row_ = -1;
        break;
    }
    case 0x001: wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenSaveMenu)}; return true; // CMain_0041aeb0: Save
    case 0x002: wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenLoadMenu)}; return true; // CMain_0041aee0: Load
    case 0x003: wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenConfig)}; return true;
    case 0x004: scene_.menu_arg = n > 0 ? I(0) : -1; wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenEventMode)}; return true;
    case 0x005: wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenCgMode)}; return true;
    case 0x006: wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenMusicMode)}; return true;
    case 0x007: wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenReplayMode)}; return true;
    case 0x008: scene_.menu_arg = -1; wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenEventMode)}; return true;
    case 0x009: scene_.menu_arg = n > 0 ? I(0) : 1; wait = {WaitKind::SystemMenu, static_cast<int>(builtin::Quit)}; return true;
    case 0x00b: { // Random(range)
        random_seed = random_seed * 214013u + 2531011u;
        int raw = static_cast<int>((random_seed >> 16) & 0x7fff);
        r_[0] = I(0) > 0 ? raw % I(0) : raw;
        break;
    }
    case 0x00c: // PlayMovie(file, vol, start_ms) — Aozora.exe CMovie 0x425330 / 0x43bef0
        scene_.movie_file = S(0);
        scene_.movie_volume = n > 1 ? I(1) : 100;
        scene_.movie_start_ms = n > 2 ? std::max(0, I(2)) : 0;
        wait = {WaitKind::Movie, 0};
        return true;
    case 0x00d: { // Wait(time, mode) — Aozora.exe CMain_0041b1d0 / CMain_0041ffb0: mode 0=click+skip, 1=skip only, 2=unskippable
        int raw = I(0), mode = n > 1 ? I(1) : 0;
        int frames = raw > 0 ? std::max(1, (raw * 3) / 5) : 0;
        int ms = frames > 0 ? frames * 1000 / 60 : 0;
        wait = {WaitKind::Time, ms, mode};
        return true;
    }
    case 0x00f: scene_.cursor_hidden = false; break; // ShowCursor (Aozora.exe CMouseCursor 0x4252b0)
    case 0x010: scene_.cursor_hidden = true; break;  // HideCursor (Aozora.exe CMouseCursor 0x4252c0)
    case 0x011: scene_.menus_enabled = true; break;
    case 0x012: scene_.menus_enabled = false; break;
    case 0x015: // MessageBox(text): a CMessageBox notice ("…のシステムボイスが使用可能になりました")
        scene_.info_box = S(0);
        wait = {WaitKind::Click, 0};
        return true;
    case 0x016: { // SetCurrentEvent(id): marks event_seen[id] = 2 if 0 (Aozora.exe 0x41b130: DAT_00a86410)
        int ev = I(0);
        scene_.event_id = ev;
        auto& list = global_.lists[0x168];
        if (list[ev] == 0) list[ev] = 2;
        break;
    }
    case 0x017: r_[0] = event_group_entry ? event_group_entry(I(0), I(1)) : -1; break;
    case 0x018: r_[0] = event_extra ? event_extra(I(0)) : -1; break;
    case 0x019: r_[0] = event_char ? event_char(I(0), I(1)) : -1; break;
    case 0x01a: { // SetDate(month, day) (Aozora.exe CMain_0041b160 / 0x4226f0)
        int month = I(0), day = I(1);
        scene_.date_month = month;
        scene_.date_day = day;
        static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        int sum = std::max(0, day - 1);
        for (int m = 1; m < month && m <= 12; ++m) sum += (m == 2 && leap_year) ? 29 : kDays[m - 1];
        scene_.date_weekday = (weekday_base + sum) % 7;
        break;
    }
    case 0x01b: scene_.day_window_visible = true; break;  // ShowDayWindow (CMain_0041b190 -> CDayWindow)
    case 0x01c: scene_.day_window_visible = false; break; // HideDayWindow (CMain_0041b1b0)
    case 0x01d: // PlaySystemSE(id) — Aozora.exe CMain_0041b220 -> CChar_00405000(id)
        scene_.pending_audio.push_back({AudioKind::SystemSe, I(0), true, "", 100, false, 0});
        break;
    case 0x01e: { // PlaySystemVoice(id) — Aozora.exe 0x41b240 -> CChar_00405010(id): SystemVoice<char><id+1>
        scene_.pending_audio.push_back({AudioKind::SystemVoice, I(0), false, "", 100, false, 0});
        break;
    }
    case 0x01f: // ShowInfoMessage(text, color_mode) (Aozora.exe CMain_0041a7e0 -> CInfoMessage)
        scene_.info_message = S(0);
        scene_.info_message_color = I(1);
        ++scene_.info_message_serial;
        break;
    case 0x020: scene_.save_caption = S(0); break;
    case 0x021: scene_.stop_auto = true; scene_.stop_skip = true; break; // CMain_0041b280: stops both Auto and Skip (0x30000)
    case 0x022: scene_.stop_next_choice = true; break;                   // CMain_0041b2a0: force-stop next-choice jump
    case 0x023: scene_.skip_jump = false; scene_.skip_jump_func = -1; break;
    case 0x024: scene_.skip_jump = true; scene_.skip_jump_func = n > 0 ? I(0) : -1; break;
    case 0x025: scene_.no_fast_forward = false; break; // Aozora.exe DAT_00a8513c = 0
    case 0x026: scene_.no_fast_forward = true; break;  // Aozora.exe DAT_00a8513c = 1
    case 0x027: scene_.autosave = true; break;
    case 0x028: // StandCharRange(char_id, find_last) (Aozora.exe CMain_0041b2e0)
        r_[0] = stand_char_range ? stand_char_range(I(0), I(1) != 0) : 0;
        break;
    case 0x029: { // GetDate(sv0..sv5)
        std::time_t t = std::time(nullptr);
        std::tm lt{};
#ifdef _WIN32
        localtime_s(&lt, &t);
#else
        localtime_r(&t, &lt);
#endif
        int vals[6] = {lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min, lt.tm_sec};
        for (int i = 0; i < 6 && i < n; ++i)
            if (I(i) >= 0) sys_vars_[I(i)] = vals[i];
        break;
    }
    case 0x02a: // DebugMessage(fmt, ...) (Aozora.exe CMain_0041b400)
        log("aozora debug: " + S(0));
        break;
    case 0x02b: r_[0] = replay ? 1 : 0; break;     // CMain_0041b470: IsReplayMode
    case 0x02c: r_[0] = event_mode ? 1 : 0; break; // CMain_0041b490: IsEventMode
    case 0x02d: scene_.backlog_face_hidden = false; break; // Aozora.exe DAT_00a8641c = 0 (0x41c9e0)
    case 0x02e: scene_.backlog_face_hidden = true; break;  // Aozora.exe DAT_00a8641c = 1 (0x41c9e0)

    // --- Image / .ani layers (0x02f..0x04d) ---
    case 0x02f: { // ShowImage(id, file, x, y, flags) — Aozora.exe CScriptObject::Init (0x428450): +0x40=0, +0x44=0
        ImageLayer layer;
        layer.file = S(1);
        layer.x = I(2);
        layer.y = I(3);
        layer.flags = I(4);
        layer.put_x = layer.show_x = layer.x;
        layer.put_y = layer.show_y = layer.y;
        layer.blit = 0;
        layer.opacity = 0.0;
        layer.sprite_serial = ++scene_.next_sprite_serial;
        scene_.images[I(0)] = layer;
        break;
    }
    case 0x030: { // ShowAni(id, ani, anim, x, y, flags) — Aozora.exe CScriptObject::Init (0x428450): +0x40=0, +0x44=0
        ImageLayer layer;
        layer.file = S(1);
        layer.frame = I(2);
        layer.x = I(3);
        layer.y = I(4);
        layer.flags = I(5);
        layer.put_x = layer.show_x = layer.x;
        layer.put_y = layer.show_y = layer.y;
        layer.blit = 0;
        layer.opacity = 0.0;
        layer.sprite_serial = ++scene_.next_sprite_serial;
        scene_.images[I(0)] = layer;
        break;
    }
    case 0x031: { // ShowRect(id, x0, y0, x1, y1, r, g, b, flags) — Aozora.exe CScriptObject::Init (0x42860e): flags |= 1, +0x40=0, +0x44=0
        ImageLayer layer;
        layer.x = I(1);
        layer.y = I(2);
        layer.put_x = layer.show_x = layer.x;
        layer.put_y = layer.show_y = layer.y;
        layer.fill_w = std::max(0, I(3) - I(1));
        layer.fill_h = std::max(0, I(4) - I(2));
        layer.fill_color = 0xFF000000u | ((I(5) & 0xff) << 16) | ((I(6) & 0xff) << 8) | (I(7) & 0xff);
        layer.flags = I(8) | 1;
        layer.blit = 0;
        layer.opacity = 0.0;
        layer.sprite_serial = ++scene_.next_sprite_serial;
        scene_.images[I(0)] = layer;
        break;
    }
    case 0x033: // RemoveImage(id)
        if (I(0) < 0) {
            scene_.images.clear();
            scene_.buttons.clear();
            scene_.button_meta.clear();
        } else {
            scene_.images.erase(I(0));
            scene_.buttons.erase(I(0));
            scene_.button_meta.erase(I(0));
        }
        break;
    case 0x034: { // MoveLayer(id, ms, x, y, wait) — CMain_0041b820 / CScriptObject_00429730
        int id0 = I(0), ms = (I(1) & 0xffff) > 0 ? time_ms(I(1)) : 0;
        if (auto it = scene_.images.find(id0); it != scene_.images.end()) {
            it->second.x = I(2);
            it->second.y = I(3);
            it->second.move_ms = ms;
            it->second.easing = fade_easing(I(1));
            it->second.drift_x = it->second.drift_y = it->second.drift_ms = 0;
            it->second.speed = it->second.speed_ms = 0;
        }
        return start_effect(Busy::Layer, id0, 1, ms, I(4) != 0, wait);
    }
    case 0x035: // drift (id, time, x, y, wait): 0x41b8b0 → 0x429820, 1/256 px a frame
    case 0x036: { // speed (id, time, speed, direction°, wait): 0x41b920 → 0x4298c0
        int ms = I(1) * 3 / 5 * 1000 / 60;
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            if (id == 0x035) it->second.drift_x = I(2), it->second.drift_y = I(3), it->second.drift_ms = ms;
            else it->second.speed = (I(2) << 8) / 100, it->second.direction = I(3) * 0x10000 / 360, it->second.speed_ms = ms;
        }
        return start_effect(Busy::Layer, I(0), 1, ms, I(4) != 0, wait);
    }
    case 0x037: { // ScaleLayer(id, ms, sx, sy, wait) — CScriptObject_00429990
        int id0 = I(0), ms = (I(1) & 0xffff) > 0 ? time_ms(I(1)) : 0;
        if (auto it = scene_.images.find(id0); it != scene_.images.end()) {
            it->second.scale_x = I(2) / 100.0;
            it->second.scale_y = I(3) / 100.0;
            it->second.scale_ms = ms;
            it->second.scale_easing = fade_easing(I(1));
        }
        return start_effect(Busy::Layer, id0, 2, ms, I(4) != 0, wait);
    }
    case 0x038: // (id, time, x %, y %): CMain_0041ba30 → 0x429ae0, the scale bounces linearly
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            auto& l = it->second;
            l.bounce_from_x = l.scale_x, l.bounce_from_y = l.scale_y;
            l.bounce_to_x = ((I(2) << 8) / 100) / 256.0, l.bounce_to_y = ((I(3) << 8) / 100) / 256.0;
            l.bounce_frames = I(1) * 3 / 5;
            ++l.bounce_serial;
        }
        break;
    case 0x039: { // RotateLayer(id, ms, deg, wait) — CScriptObject_00429b60
        int id0 = I(0), ms = (I(1) & 0xffff) > 0 ? time_ms(I(1)) : 0;
        if (auto it = scene_.images.find(id0); it != scene_.images.end()) {
            it->second.angle = I(2);
            it->second.rotate_ms = ms;
            it->second.rotate_easing = fade_easing(I(1));
            it->second.spin_rate = it->second.spin_ms = 0;
        }
        return start_effect(Busy::Layer, id0, 3, ms, I(3) != 0, wait);
    }
    case 0x03a: { // spin (id, time, 1/65536 turn a frame, wait): 0x41bb00 → 0x429c70
        int ms = I(1) * 3 / 5 * 1000 / 60;
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end())
            it->second.spin_rate = I(2), it->second.spin_ms = ms;
        return start_effect(Busy::Layer, I(0), 3, ms, I(3) != 0, wait);
    }
    case 0x03b: { // LayerShake(id, time, amp, flags, wait) — Aozora.exe CMain_0041bb60 -> CScriptObject_00429d00
        int id0 = I(0), frames = std::max(0, I(1) * 3 / 5), ms = frames * 1000 / 60;
        StandShake sh;
        sh.slot = id0;
        sh.aozora_layer_shake = true;
        sh.frames = frames;
        sh.amp = I(2);
        sh.flags = I(3);
        scene_.layer_shakes.push_back(sh);
        return start_effect(Busy::Layer, id0, 4, ms, I(4) != 0 && ms > 0, wait);
    }
    case 0x03c: { // SetLayerWave(id, ms, amp, wavelength, speed, wait) — CScriptObject_00429d60 (linear, no easing)
        int id0 = I(0), ms = I(1) > 0 ? (I(1) * 3 / 5) * 1000 / 60 : 0;
        if (auto it = scene_.images.find(id0); it != scene_.images.end()) {
            auto& w = it->second.wave;
            w.a_amp = I(2); w.a_freq = I(3); w.a_speed = I(4);
            w.a_ms = ms; w.a_easing = 0; ++w.a_serial;
        }
        return start_effect(Busy::Layer, id0, 5, ms, I(5) != 0, wait);
    }
    case 0x03d: { // FadeLayer(id, ms, mode, alpha, wait): wait==2 fades out & removes layer without blocking
        int id0 = I(0), ms = I(1) > 0 ? (I(1) * 3 / 5) * 1000 / 60 : 0;
        if (I(4) == 2) {
            // CMain_0041bc60: the record is cleared at once, but the sprite fades to the value
            // and only then deletes itself (CScriptObject_00429de0 with 1).
            if (scene_.images.count(id0)) {
                QueuedSpriteAction f;
                f.target = id0;
                f.kind = QueuedSpriteAction::Kind::Fade;
                f.now = true;
                f.opacity = (I(3) << 8) / 100 / 256.0;
                f.ms = ms;
                f.easing = 0;
                f.blit = aozora_fade_blit(I(2));
                scene_.queued_actions.push_back(f);
                QueuedSpriteAction r;
                r.target = id0;
                r.kind = QueuedSpriteAction::Kind::Remove;
                scene_.queued_actions.push_back(r);
            }
            scene_.images.erase(id0);
            scene_.buttons.erase(id0);
            break;
        }
        if (auto it = scene_.images.find(id0); it != scene_.images.end()) {
            it->second.blit = aozora_fade_blit(I(2));
            it->second.opacity = std::clamp(I(3), 0, 100) / 100.0;
            it->second.fade_ms = ms;
            it->second.fade_easing = 0;
            // CMain_0041bc60:3320 clears the layer's pulse record.
            it->second.pulse = Pulse{1.0, 1.0, 0, it->second.pulse.serial + 1, true};
        }
        return start_effect(Busy::Layer, id0, 6, ms, I(4) == 1, wait);
    }
    case 0x03e: { // PulseLayer(id, half_period, max, min) — Aozora 0x41bdc0 → 0x429e40 / 0x42a090 (linear triangle wave)
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            Pulse& p = it->second.pulse;
            // CScriptObject_00429e40: +0x18c = (period * 3) / 5 is the HALF cycle (max -> min, then min -> max).
            int ms = I(1) > 0 ? (I(1) * 3 / 5) * 1000 / 60 : 0;
            p = ms > 0 ? Pulse{I(2) / 100.0, I(3) / 100.0, ms, p.serial + 1, true}
                       : Pulse{1.0, 1.0, 0, p.serial + 1, true};
        }
        break;
    }
    // 0x040 (id, from ms, to ms, dx, dy): moved by (BGM position - from) × d / (to - from) while a
    // BGM plays, not held to from..to (0x41bea0 → +0x1ac..+0x1b8, draw 0x4286c0).
    case 0x040:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            it->second.bgm_from = I(1), it->second.bgm_to = I(2);
            it->second.bgm_dx = I(3), it->second.bgm_dy = I(4);
            it->second.bgm_unclamped = true;
        }
        break;
    // 0x03f (id, x div, y div, x mul, y mul → +0x19c..+0x1a8): a parallax against the screen
    // scroll (draw 0x4286c0), not drawn; 0x041 (+0x1c0 / +0x1c4) not read further.
    case 0x03f: // (id, x div, y div, x mul, y mul): 0x41be40
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end())
            it->second.par_div_x = I(1), it->second.par_div_y = I(2), it->second.par_mul_x = I(3), it->second.par_mul_y = I(4);
        break;
    case 0x041: // (id, across, down): 0x41bf00 → +0x1c0 / +0x1c4, the sprite tiled over the screen
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end())
            it->second.tile_x = I(1) != 0, it->second.tile_y = I(2) != 0;
        break;
    case 0x042: { // RegisterButton(id, hoverable, clickable, arg3, save_point) — Aozora.exe CMain_0041bf50
        int id0 = I(0);
        if (I(1) != 0) {
            scene_.buttons.insert(id0);
            scene_.button_meta[id0] = {n > 2 ? (I(2) != 0) : true, n > 4 ? (I(4) != 0) : false};
        } else {
            scene_.buttons.erase(id0);
            scene_.button_meta.erase(id0);
        }
        break;
    }
    case 0x043:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) it->second.flags = I(1);
        break;
    case 0x044: return wait_effects(Busy::Layer, I(0), -1, false, wait);
    case 0x045: return wait_effects(Busy::Layer, I(0), 1, false, wait); // WaitLayerMove (CMain_0041c040)
    case 0x046: return wait_effects(Busy::Layer, I(0), 2, false, wait); // WaitLayerScale (CMain_0041c070)
    case 0x047: return wait_effects(Busy::Layer, I(0), 3, false, wait); // WaitLayerRotate (CMain_0041c0a0)
    case 0x048: return wait_effects(Busy::Layer, I(0), 4, false, wait); // WaitLayerEffect (CMain_0041c0d0)
    case 0x04a: return wait_effects(Busy::Layer, I(0), 6, false, wait);
    case 0x04b: scene_.sprites_paused = I(0) != 0; break; // 0x41c130
    case 0x04c: {
        auto it = scene_.images.find(I(0));
        r_[0] = it != scene_.images.end() ? it->second.x : 0;
        break;
    }
    case 0x04d: {
        auto it = scene_.images.find(I(0));
        r_[0] = it != scene_.images.end() ? it->second.y : 0;
        break;
    }

    // --- Particle & preload / CBufferObject slots (0x04e..0x05d) ---
    // CScriptObjectSet, the sprite emitter (records 0xa65c78 + 0xa0 × id): 0x04e (id, ani, anim
    // min, anim max, flags) makes one only for an empty slot (0x41f6c0); 0x04f (id, -1 all)
    // removes it with its sprites (0x41c1c0); 0x050 (id, min, max) frames between sprites
    // (0x42a8a0, the countdown picked at once); 0x051 the rectangle sprites live in (<< 8,
    // 0x42a8e0); 0x052 the one they start in (0x42a920); 0x053 (id, min, max) start angle
    // (0x42aa50); 0x05a (id, x min, x max, y min, y max) % scale (0x42aa20); 0x05b (id, time,
    // speed min, max, direction min, max, wait) and 0x05c (id, time, spin min, max, wait) move
    // to their new ranges over time × 3 / 5 frames (0x42a950 / 0x42aa70); 0x05d (id, time, mode,
    // value, wait) fades the set (0x42b130). Waits are state 0x10000000 (+0x4c 1 / 6).
    case 0x04e: {
        auto [it, made] = scene_.particle_sets.try_emplace(I(0));
        auto& p = it->second;
        p.file = S(1);
        p.anim_min = I(2), p.anim_max = I(3), p.flags = I(4);
        if (made) p.serial = ++scene_.particle_serial;
        break;
    }
    case 0x04f:
        if (I(0) < 0) scene_.particle_sets.clear();
        else scene_.particle_sets.erase(I(0));
        break;
    case 0x050:
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end()) {
            it->second.interval_min = I(1), it->second.interval_max = I(2);
            ++it->second.interval_serial;
        }
        break;
    case 0x051:
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end())
            for (int k = 0; k < 4; ++k) it->second.alive[k] = I(1 + k) << 8;
        break;
    case 0x052:
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end())
            for (int k = 0; k < 4; ++k) it->second.spawn[k] = I(1 + k);
        break;
    case 0x053:
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end())
            it->second.rot_min = I(1), it->second.rot_max = I(2);
        break;
    case 0x05a:
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end())
            for (int k = 0; k < 4; ++k) it->second.scale[k] = I(1 + k);
        break;
    case 0x05b: {
        auto it = scene_.particle_sets.find(I(0));
        if (it == scene_.particle_sets.end()) break;
        it->second.vel_frames = I(1) * 3 / 5;
        for (int k = 0; k < 4; ++k) it->second.vel_to[k] = I(2 + k);
        ++it->second.vel_serial;
        int ms = it->second.vel_frames * 1000 / 60;
        if (I(6) != 0 && ms > 0) { wait = {WaitKind::Time, ms}; return true; }
        break;
    }
    case 0x05c: {
        auto it = scene_.particle_sets.find(I(0));
        if (it == scene_.particle_sets.end()) break;
        it->second.spin_frames = I(1) * 3 / 5;
        it->second.spin_to[0] = I(2), it->second.spin_to[1] = I(3);
        ++it->second.spin_serial;
        int ms = it->second.spin_frames * 1000 / 60;
        if (I(4) != 0 && ms > 0) { wait = {WaitKind::Time, ms}; return true; }
        break;
    }
    case 0x05d: {
        auto it = scene_.particle_sets.find(I(0));
        if (it == scene_.particle_sets.end()) break;
        it->second.blit = aozora_fade_blit(I(2));
        it->second.value = (I(3) << 8) / 100;
        it->second.fade_frames = I(1) * 3 / 5;
        ++it->second.fade_serial;
        int ms = it->second.fade_frames * 1000 / 60;
        if (I(4) != 0 && ms > 0) { wait = {WaitKind::Time, ms}; return true; }
        break;
    }
    case 0x054: case 0x055: case 0x056: case 0x057: case 0x058: case 0x059:
        break;

    // --- Choices & WaitButton (0x05e..0x062) ---
    case 0x05e: { // AddChoice(slot, text) — Aozora.exe CMain_0041c9a0: writes fixed slot 0..15 (empty erases)
        int slot = I(0);
        const std::string& txt = S(1);
        auto it = std::find_if(scene_.choices.begin(), scene_.choices.end(),
                               [&](const Choice& c) { return c.value == slot; });
        if (txt.empty()) {
            if (it != scene_.choices.end()) scene_.choices.erase(it);
        } else if (it != scene_.choices.end()) {
            it->text = txt;
        } else {
            scene_.choices.push_back({slot, txt});
        }
        break;
    }
    case 0x05f: // RunChoice()
        wait = {WaitKind::Choice, 0};
        return true;
    case 0x060: // WaitButton(callback_fn, can_cancel)
        scene_.button_function = I(0);
        scene_.button_cancel = I(1) != 0;
        wait = {WaitKind::Button, 0};
        return true;
    case 0x061: // ShowHelpChip(x, y, event_id) — Aozora.exe 0x41c9c0 -> CMain_0041a580 (CEventInfo 0x481f9c)
        scene_.aozora_event_chip_x = I(0);
        scene_.aozora_event_chip_y = I(1);
        scene_.aozora_event_chip = I(2);
        break;
    case 0x062: // HideHelpChip() — Aozora.exe 0x419fb0
        scene_.aozora_event_chip = -1;
        break;

    // --- Background & transitions (0x063..0x09a) ---
    case 0x063: { // Background(row, effect, v1, v2, v3) — Aozora.exe CMain_0041cc90 resets scroll & overlays
        int row = I(0);
        scene_.background_row = row;
        scene_.background_drawn = false; // Aozora.exe CVisual +0x68 = 0 until first draw/open
        scene_.curtain_closed = false;   // Aozora.exe CMain_0041cc90:4278 clears DAT_00a862f0
        if (row >= 0) {
            global_.seen_visuals.insert(row);
            global_.lists[0x162][row] = 1;
        }
        int raw = I(1);
        int fl = raw & 0xffff;
        if (raw & 0x800000) fl |= ImageEffect::InheritFlag;
        if (raw & 0x10000) fl |= ImageEffect::FlipXFlag; // Aozora.exe CVisual::Init 0x432558
        if (raw & 0x20000) fl |= ImageEffect::FlipYFlag; // Aozora.exe CVisual::Init 0x432578
        scene_.background_effect = ImageEffect{fl, n > 2 ? I(2) : 100, n > 3 ? I(3) : 100, n > 4 ? I(4) : 100};
        scene_.background_spot = raw & 0x7c0000; // Aozora.exe CVisual::Init 0x4325d0 (SpotB/SpotW/Cinema)
        scene_.screen.bg_blit = 0;
        scene_.screen.bg_value = 1;
        scene_.screen.bg_value_ms = 0;
        scene_.screen.legacy_brightness = 100.0;
        scene_.screen.legacy_brightness_ms = 0;
        scene_.screen.dx = 0;
        scene_.screen.dy = 0;
        scene_.screen.scroll_ms = 0;
        scene_.screen.scroll_easing = 0;
        scene_.bg_overlays.clear();
        break;
    }
    case 0x064: // ClearBackground (CMain_0041cd70)
        scene_.background_row = -1;
        scene_.background_drawn = false;
        scene_.curtain_closed = false; // Aozora.exe CMain_0041cd70:4316 clears DAT_00a862f0
        scene_.background_effect = ImageEffect{};
        scene_.background_spot = 0;
        scene_.screen.bg_blit = 0;
        scene_.screen.bg_value = 1;
        scene_.screen.bg_value_ms = 0;
        scene_.screen.legacy_brightness = 100.0;
        scene_.screen.legacy_brightness_ms = 0;
        scene_.bg_overlays.clear();
        break;
    case 0x065: { // (file, x, y): CMain_0041cda0 → CVisual_00432030, up to 16 overlays composited into BG
        if (!S(0).empty()) {
            if (scene_.bg_overlays.size() < 16)
                scene_.bg_overlays.push_back({S(0), I(1), I(2)});
        } else {
            scene_.bg_overlays.clear();
        }
        break;
    }
    case 0x06c: { // ScreenBrightness(time, brightness 0..200, noWait) — Aozora.exe 0x416600 (CVisual 0x431f70 + CStand 0x42e680)
        int ms = I(0) > 0 ? screen_ms(I(0)) : 0;
        scene_.screen.legacy_brightness = std::clamp(I(1), 0, 200);
        scene_.screen.legacy_brightness_ms = ms;
        scene_.screen.legacy_brightness_easing = fade_easing(I(0));
        if (scene_.screen_covered) scene_.curtain_closed = false;
        if (scene_.background_row >= 0) scene_.screen_covered = false;
        return start_effect(Busy::Screen, 0, 0, ms, I(2) == 0, wait);
    }
    case 0x066: case 0x067: case 0x068: case 0x069: case 0x06a: case 0x06b: case 0x06d:
    case 0x06e: case 0x06f: case 0x070: case 0x071: case 0x072: case 0x073: case 0x074:
    case 0x075: case 0x076: case 0x077: case 0x078: case 0x079: case 0x07a: case 0x07b:
    case 0x07c: case 0x07d: case 0x07e: case 0x07f:
    case 0x080: case 0x081: case 0x082: case 0x083: case 0x084:
    case 0x085: case 0x086:
    case 0x087: case 0x088: case 0x089: case 0x08a: case 0x08b:
    case 0x08c: case 0x08d: case 0x08e: case 0x08f: {
        bool closes = (id == 0x067 || id == 0x069 || id == 0x06b || id == 0x06f || id == 0x071 ||
                       id == 0x073 || id == 0x076 || id == 0x078 || id == 0x07a ||
                       id == 0x07d || id == 0x07f || id == 0x081 || id == 0x083 ||
                       id == 0x086 || id == 0x088 || id == 0x08a || id == 0x08d || id == 0x08f);
        bool white = (id == 0x068 || id == 0x069 || id == 0x06a || id == 0x06b ||
                      id == 0x070 || id == 0x071 || id == 0x072 || id == 0x073 ||
                      id == 0x077 || id == 0x078 || id == 0x079 || id == 0x07a ||
                      id == 0x07e || id == 0x07f || id == 0x082 || id == 0x083 ||
                      id == 0x089 || id == 0x08a || id == 0x08e || id == 0x08f);
        bool additive = (id == 0x06a || id == 0x06b || id == 0x072 || id == 0x073 || id == 0x079 || id == 0x07a);
        bool cross = (id == 0x06d || id == 0x074 || id == 0x07b || id == 0x084 || id == 0x08b);
        int kind = (id >= 0x087 && id <= 0x08a) ? SceneState::TransitionRule
                 : (id == 0x08b) ? SceneState::TransitionRuleCross
                 : (id >= 0x08c && id <= 0x08f) ? SceneState::TransitionWave
                 : (id >= 0x080 && id <= 0x083) ? SceneState::TransitionScroll
                 : (id == 0x084) ? SceneState::TransitionScrollCross
                 : (id >= 0x07c && id <= 0x07f) ? SceneState::TransitionMosaic
                 : (id == 0x085 || id == 0x086) ? SceneState::TransitionCurtain
                 : cross ? SceneState::TransitionCross : SceneState::TransitionFade;
        int rule = (id >= 0x087 && id <= 0x08b) ? I(1) : 0;
        int dir = (id >= 0x080 && id <= 0x084) ? I(1) : 0;
        int arg2 = (id == 0x084) ? I(2) : 0;
        int no_wait_idx = (id >= 0x087 && id <= 0x08b) ? 2
                        : (id >= 0x080 && id <= 0x083) ? 2
                        : (id == 0x084) ? 3
                        : (id == 0x07b) ? 11
                        : (id == 0x074) ? 9
                        : (id >= 0x075 && id <= 0x07a) ? 6
                        : (id >= 0x06e && id <= 0x073) ? 5 : 1;
        int ms = I(0) > 0 ? screen_ms(I(0)) : 0;
        scene_.transition_ms = ms;
        scene_.transition_rule = rule;
        scene_.transition_kind = kind;
        // CFade mode 4 / 5 (0x06a/b, 0x072/3, 0x079/a): additive whiteout (blit 0x100, 0x40f000).
        scene_.transition_mode = additive ? (closes ? 5 : 4) : ((closes ? 2 : 0) + (white ? 1 : 0));
        scene_.transition_dir = dir;
        scene_.transition_arg2 = arg2;
        scene_.transition_easing = fade_easing(I(0));
        scene_.transition_closes = closes;
        if (closes) {
            scene_.curtain_closed = scene_.screen_covered = true;
        } else if (scene_.background_row >= 0) {
            // Aozora CMain_0041ce10:4364: opening transitions only clear curtain when background_row >= 0.
            scene_.curtain_closed = scene_.screen_covered = false;
        }
        scene_.curtain_color = white ? 0xFFFFFFu : 0x000000u;
        scene_.transition_zoom_x = scene_.transition_zoom_y = 256;
        scene_.transition_zoom2_x = scene_.transition_zoom2_y = 256;
        scene_.transition_angle = scene_.transition_angle2 = 0;
        scene_.transition_cx = scene_.transition_cx2 = 400;
        scene_.transition_cy = scene_.transition_cy2 = 300;
        // 0x06e..0x07b zoom ONLY the transition object (CMain_00415e40..004166e0), never persistent screen zoom.
        if (id >= 0x06e && id <= 0x073) {
            scene_.transition_zoom_x = (I(1) << 8) / 100;
            scene_.transition_zoom_y = (I(2) << 8) / 100;
            scene_.transition_cx = I(3);
            scene_.transition_cy = I(4);
        } else if (id >= 0x075 && id <= 0x07a) {
            scene_.transition_angle = I(1); // CMain_00415e40 arg 2: CFade +0x78, 1/65536 turn
            scene_.transition_zoom_x = (I(2) << 8) / 100;
            scene_.transition_zoom_y = (I(3) << 8) / 100;
            scene_.transition_cx = I(4);
            scene_.transition_cy = I(5);
        } else if (id == 0x074 || id == 0x07b) {
            // CMain_004166e0 (time, turn 1, zoom 1 x / y, centre 1, turn 2, zoom 2 x / y, centre 2):
            // 0x074 passes (time, 0, a1..a4, 0, a5..a8), 0x07b all eleven (CCrossFade 0x409d50).
            if (id == 0x07b) {
                scene_.transition_angle = I(1);
                scene_.transition_angle2 = I(6);
            }
            int b = id == 0x074 ? 1 : 2;
            scene_.transition_zoom_x = (I(b) << 8) / 100;
            scene_.transition_zoom_y = (I(b + 1) << 8) / 100;
            scene_.transition_cx = I(b + 2);
            scene_.transition_cy = I(b + 3);
            int b2 = id == 0x074 ? 5 : 7;
            scene_.transition_zoom2_x = (I(b2) << 8) / 100;
            scene_.transition_zoom2_y = (I(b2 + 1) << 8) / 100;
            scene_.transition_cx2 = I(b2 + 2);
            scene_.transition_cy2 = I(b2 + 3);
        }
        return start_effect(Busy::Screen, 0, 0, ms, I(no_wait_idx) == 0, wait);
    }
    case 0x090: return wait_effects(Busy::Screen, 0, -1, false, wait);
    case 0x091: { // ScreenShake(time, amplitude, flags, wait): CMain_0041dc70, e.g. (50, 4, 1, 0)
        ScreenShake sh;
        sh.aozora_model = true;
        sh.frames = std::max(0, I(0) * 3 / 5);
        sh.amp = I(1);
        sh.flags = (I(2) & 0x18) == 0 ? I(2) | 0x18 : I(2);
        scene_.screen_shake = sh;
        // CMain_0041dc70:5185: endless shake (time == 0) is kept in DAT_00a863c8/cc for Save/Load; timed shake clears it.
        if (sh.frames == 0 && sh.amp > 0) {
            scene_.shake_flags = sh.flags;
            scene_.shake_amp = sh.amp;
        } else {
            scene_.shake_flags = 0;
            scene_.shake_amp = 0;
        }
        int ms = sh.frames * 1000 / 60;
        // State 0x4000 waits for the shake's end; an endless one is not waited for.
        return start_effect(Busy::Screen, 0, 1, ms, I(3) != 0 && ms > 0, wait);
    }
    case 0x092: { // ScreenWave(ms, amp, freq, speed, wait)
        int ms = I(0) > 0 ? time_ms(I(0)) : 0;
        scene_.screen.wave_amp = I(1);
        scene_.screen.wave_freq = I(2);
        scene_.screen.wave_speed = I(3);
        scene_.screen.wave_ms = ms;
        scene_.screen.wave_easing = fade_easing(I(0));
        return start_effect(Busy::Screen, 0, 2, ms, I(4) != 0, wait);
    }
    case 0x093: { // ScreenZoom(ms, sx, sy, cx, cy, wait) — CMain_0041dda0
        int ms = I(0) > 0 ? time_ms(I(0)) : 0;
        scene_.screen.zoom_x = I(1) / 100.0;
        scene_.screen.zoom_y = I(2) / 100.0;
        scene_.screen.cx = I(3);
        scene_.screen.cy = I(4);
        scene_.screen.zoom_ms = ms;
        scene_.screen.zoom_easing = fade_easing(I(0));
        return start_effect(Busy::Zoom, 0, 0, ms, I(5) != 0, wait);
    }
    case 0x094: { // ScreenTrail(time, level, wait)
        // CMain_0041df40: the world picture's afterimage, drawn over the last frame at 0x100 / level
        // (level < 1: 0x100, none) with blit 0x80 (0x426281), the value moving linearly over
        // time × 3 / 5 frames (+0xcc..+0xdc); wait 0x20000. Majikoi 0x102's feedback, no zoom / speed.
        int frames = I(0) * 3 / 5;
        scene_.screen.trail_alpha = I(1) < 1 ? 256 : 256 / I(1);
        scene_.screen.trail_zoom = scene_.screen.trail_speed = scene_.screen.trail_angle = 0;
        scene_.screen.trail_ms = frames * 1000 / 60;
        scene_.screen.trail_easing = 0;
        return start_effect(Busy::Screen, 0, 3, scene_.screen.trail_ms, I(2) != 0, wait);
    }
    case 0x095: { // ScreenScroll(ms, cam_x, cam_y, wait, unused) — dispatch passes I(0..3) to CMain_0041dff0
        int ms = I(0) > 0 ? time_ms(I(0)) : 0;
        scene_.screen.dx = -I(1);
        scene_.screen.dy = -I(2);
        scene_.screen.scroll_ms = ms;
        scene_.screen.scroll_easing = fade_easing(I(0));
        return start_effect(Busy::Zoom, 0, 1, ms, I(3) != 0, wait);
    }
    case 0x096: return wait_effects(Busy::Screen, 0, 1, false, wait); // WaitScreenShake (CMain_0041e140)
    case 0x097: return wait_effects(Busy::Screen, 0, 2, false, wait); // WaitScreenWave (CMain_0041e160)
    case 0x098: return wait_effects(Busy::Zoom, 0, 0, false, wait);
    case 0x09a: return wait_effects(Busy::Zoom, 0, 1, false, wait);

    // --- Stands (0x09b..0x0a1) ---
    case 0x09b: { // ShowStand(row=arg0, slot=arg1, slide=arg2, time=arg3, noWait=arg4) — CMain_0041fa30 / CStand_Update_0042f470
        int row = I(0), slot = I(1);
        int col = ((slot % 11) + 11) % 11;
        bool offscreen = col < 2;
        bool still = stands_still() || offscreen;
        bool replacing = scene_.stands.count(slot) != 0;
        // CMain_0041fa30 passes (time*3)/5 to CStand_0042f5d0 (0x42f64d), which applies 3/5 again on replace.
        int frames = (!still && (I(3) & 0xffff) > 0) ? ((I(3) & 0xffff) * 3) / 5 : 0;
        if (replacing && frames > 0) frames = std::max(2, (frames * 3) / 5);
        int ms = frames * 1000 / 60;
        if (!replacing) scene_.stand_offsets.erase(slot); // CStand_0042f5d0 preserves live offset when replacing
        forget_stand_motion(slot);
        if (row < 0) {
            scene_.stands.erase(slot);
            scene_.stand_offsets.erase(slot);
            break;
        }
        // Aozora.exe CMain_0041fa30 (0x41fa30): off-screen slots (col 0, 1: 0,1,11,12,22,23) STILL
        // store the stand record and spawn CStand at full alpha (CStand_0042e730) with no wait, so
        // a following 0x09d MoveStand can glide the character into view.
        StandState st;
        st.row = row;
        st.slot = slot;
        st.spawn_slot = slot;
        st.fade_ms = ms;
        st.opacity = 1;
        st.slide_mode = (still || replacing) ? 0 : I(2); // 0=fade, 1=left(-50), 2=right(+50), 3=bottom(+200)
        if (scene_.background_effect.flags & ImageEffect::InheritFlag)
            st.effect = scene_.background_effect;
        scene_.stands[slot] = st;
        // CMain_0041fa30:6960-6976: reverse-sync message face portrait when Stand.dat col 0 matches.
        if (scene_.face_row >= 0 && stand_char_id && stand_char_id(scene_.face_row) == stand_char_id(row))
            scene_.face_row = row;
        if (still) break;
        return start_effect(Busy::Stand, slot, 0, ms, I(4) == 0, wait);
    }
    case 0x09c: { // HideStand(slot, slide_mode, time, noWait) — Aozora.exe CMain_0041e1c0 / CStand_0042e500
        int slot = I(0);
        bool still = stands_still();
        int ms = (!still && (I(2) & 0xffff) > 0) ? stand_ms(I(2)) : 0;
        int slide = I(1);
        scene_.stand_hide_ms = ms;
        if (!still && ms > 0 && slide >= 1 && slide <= 3) scene_.stand_hide_slides[slot] = slide;
        if (slot < 0) {
            scene_.stands.clear();
            scene_.stand_offsets.clear();
            forget_stand_motion(-1);
        } else {
            scene_.stands.erase(slot);
            scene_.stand_offsets.erase(slot);
            forget_stand_motion(slot);
        }
        if (still) break;
        return start_effect(Busy::Stand, slot, 0, ms, I(3) == 0, wait);
    }
    case 0x09d: { // MoveStand(from, to, time, noWait) — Aozora.exe CMain_0041fce0 / CStand_0042e5c0
        int from = I(0), to = I(1);
        bool still = stands_still();
        int ms = (!still && I(2) > 0) ? stand_ms(I(2)) : 0;
        int col = ((to % 11) + 11) % 11;
        auto it = scene_.stands.find(from);
        if (it != scene_.stands.end()) {
            StandState st = it->second;
            scene_.stands.erase(it);
            st.slot = to;
            st.fade_ms = 0;
            st.leaving = (col < 2); // CMain_0041fce0:7006: glides off-screen then deletes
            if (still && st.leaving) {
                scene_.stand_offsets.erase(from);
                scene_.stand_offsets.erase(to);
                break;
            }
            scene_.stands[to] = st;
            StandOffset off{};
            if (auto oit = scene_.stand_offsets.find(from); oit != scene_.stand_offsets.end()) {
                off = oit->second;
                scene_.stand_offsets.erase(oit);
            }
            off.move_ms = ms;
            off.easing = 2; // CStand_0042e5c0: decelerating glide
            scene_.stand_offsets[to] = off;
            scene_.stand_swaps.push_back({from, to});
            return start_effect(Busy::Stand, to, 1, ms, I(3) == 0, wait);
        }
        break;
    }
    case 0x09e: // StandJump(slot, noWait)
    case 0x09f: // StandNod(slot, noWait)
    case 0x0a0: { // StandShake(slot, noWait)
        // Aozora.exe 0x41e3d0 / 0x41e410 / 0x41e450: a stand on screen goes to CStand state 6 / 7 / 8
        // (0x42e810-0x42e830), a per-frame table of 16 / 20 frames (0x482798 jump up, 0x482740
        // nod down, 0x4826e8 sideways); the script waits for it (0x80) unless noWait. Skipping:
        // nothing (0x4a79ac).
        if (!scene_.stands.count(I(0))) break;
        StandShake sh{I(0), 0, 0, 0, 16};
        sh.aozora_motion = id == 0x09e ? 6 : id == 0x09f ? 7 : 8;
        scene_.stand_shakes.push_back(sh);
        int ms = (id == 0x09e ? 16 : 20) * 1000 / 60;
        return start_effect(Busy::Stand, I(0), 2, ms, I(1) == 0, wait);
    }
    case 0x0a1: { // OffsetStand(slot, time, dx, dy, noWait) — Aozora.exe CMain_0041e490 / CStand_0042e840
        int slot = I(0);
        int raw_t = I(1);
        int ms = (!stands_still() && (raw_t & 0xffff) > 0) ? stand_ms(raw_t) : 0;
        scene_.stand_offsets[slot] = {I(2), I(3), ms, fade_easing(raw_t)};
        return start_effect(Busy::Stand, slot, 1, ms, I(4) == 0, wait);
    }

    // --- Messages (0x0a2..0x0a7) ---
    // 0x0a2 (CMain_0041cc10) makes the window when none is (0x41a320; its init 0x424850 fades in
    // over 12 frames, steps 12..1 of 78) and waits in state 0x200 until it is open (+0x48 = 1);
    // 0x0a3 (0x41cc40) clears the text and closes it (0x424770, the same 12 frames back) and waits
    // in state 0x400 until it is gone (0x41ffb0).
    case 0x0a2: {
        if (scene_.window_visible) {
            if (wait_effects(Busy::Window, 0, 0, false, wait)) return true; // still opening
            break;
        }
        scene_.window_visible = true;
        scene_.window_plain = I(0) != 0;
        if (start_effect(Busy::Window, 0, 0, 12 * 1000 / 60, true, wait)) return true;
        break;
    }
    case 0x0a3: {
        scene_.clear_message();
        if (!scene_.window_visible) break;
        scene_.window_visible = false;
        scene_.window_plain = false;
        busy_.erase(std::make_tuple(static_cast<int>(Busy::Window), 0, 0));
        if (start_effect(Busy::Window, 0, 1, 12 * 1000 / 60, true, wait)) return true;
        break;
    }
    case 0x0a4: return show_message(I(0), I(1), S(2), S(3), wait);
    case 0x0a5: return append_message(S(0), wait);
    case 0x0a6: scene_.clear_message(); break;
    case 0x0a7: wait = {WaitKind::Click, 0}; return true;

    // --- System vars & global lists (0x0a8..0x0b3) ---
    case 0x0a8: sys_vars_[I(0)] = I(1); break;
    case 0x0a9: {
        auto it = sys_vars_.find(I(0));
        r_[0] = it == sys_vars_.end() ? 0 : it->second;
        break;
    }
    case 0x0aa: global_.flags[I(0)] = I(1); break;
    case 0x0ab: r_[0] = read_global_flag(I(0)); break;
    case 0x0ac: global_.lists[0x162][I(0)] = I(1); if (I(1)) global_.seen_visuals.insert(I(0)); break;
    case 0x0ad: r_[0] = read_global_list(0x162, I(0)); break;
    case 0x0ae: global_.lists[0x164][I(0)] = I(1); break;
    case 0x0af: r_[0] = read_global_list(0x164, I(0)); break;
    case 0x0b0: global_.lists[0x166][I(0)] = I(1); break;
    case 0x0b1: r_[0] = read_global_list(0x166, I(0)); break;
    case 0x0b2: global_.lists[0x168][I(0)] = I(1); break;
    case 0x0b3: r_[0] = read_global_list(0x168, I(0)); break;

    // --- Script jumps & calls (0x0b4..0x0b9) ---
    case 0x0b4: { // JumpFile(file, fn)
        const ScriptProgram* next = loader_(S(0));
        if (!next) { log("JumpFile: missing " + S(0)); return false; }
        auto it = next->functions.find(I(1));
        if (it == next->functions.end()) { log("JumpFile: missing func"); return false; }
        calls_.clear();
        enter(next);
        pc_ = it->second + 1;
        break;
    }
    case 0x0b5: { // JumpEvent(event_row)
        if (!event_entry) break;
        auto [file, fn] = event_entry(I(0));
        const ScriptProgram* next = !file.empty() ? loader_(file) : nullptr;
        if (!next) { log("JumpEvent: missing row " + std::to_string(I(0))); return false; }
        auto it = next->functions.find(fn);
        if (it == next->functions.end()) return false;
        calls_.clear();
        enter(next);
        pc_ = it->second + 1;
        break;
    }
    case 0x0b6: { // JumpLocal(fn)
        auto it = prog.functions.find(I(0));
        if (it != prog.functions.end()) pc_ = it->second + 1;
        break;
    }
    case 0x0b7: { // CallFile(file, fn, a0..a7)
        const ScriptProgram* next = loader_(S(0));
        if (!next) { log("CallFile: missing " + S(0)); return false; }
        call_function(next, I(1), args, 2);
        break;
    }
    case 0x0b8: // CallLocal(fn, a0..a7)
        call_function(&prog, I(0), args, 1);
        break;
    case 0x0b9: // Return
        if (!return_from_function()) { wait = end(); return true; }
        break;

    // --- SE (0x0ba..0x0c0) ---
    case 0x0ba: { // PlaySe(name, vol, wait)
        scene_.pending_audio.push_back({AudioKind::Se, -1, true, S(0), n > 1 ? I(1) : 100, false, 0});
        // Aozora.exe 0x41fe90: with arg 2 the script waits for this sound alone (0x800).
        int ch = play_se(-1, S(0), false);
        if (I(2) != 0) return wait_effects(Busy::Se, ch, -1, false, wait);
        break;
    }
    case 0x0bb: { // PlaySeChannel(ch, name, vol, loop)
        bool loop = n > 3 ? (I(3) == 0) : true; // Aozora: 0 = loop on channel
        int vol = n > 2 ? I(2) : 100;
        scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), vol, loop, 0});
        // CMain_0041e6a0: as 0x0bc, the channel's sound is made only when it has none.
        scene_.pending_audio.back().if_idle = true;
        if (loop && !scene_.looping_se.count(I(0))) scene_.looping_se[I(0)] = {S(1), vol, 100};
        play_se(I(0), S(1), loop);
        break;
    }
    case 0x0bc: { // PlaySeChannelFade(ch, name, fade, vol, start_vol, no_loop)
        bool loop = n > 5 ? (I(5) == 0) : true;
        int vol = n > 3 ? I(3) : 100;
        scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), vol, loop, I(2) > 0 ? time_ms(I(2)) : 0});
        // Aozora.exe 0x41e790 / CSE::Init 0x42c0a2: channel created only if idle; arg 4 is fade start volume.
        scene_.pending_audio.back().if_idle = true;
        scene_.pending_audio.back().start_volume = n > 4 ? I(4) : 0;
        if (loop && !scene_.looping_se.count(I(0))) scene_.looping_se[I(0)] = {S(1), vol, 100};
        play_se(I(0), S(1), loop);
        break;
    }
    case 0x0bd: { // StopSe(ch, fade, wait)
        int fade = I(1) > 0 ? time_ms(I(1)) : 0;
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 0, false, fade});
        if (I(0) < 0) scene_.looping_se.clear();
        else scene_.looping_se.erase(I(0));
        VmWait ignore;
        wait_effects(Busy::Se, I(0), -1, true, ignore);
        return start_effect(Busy::Se, I(0), 1, fade, I(2) != 0, wait);
    }
    case 0x0be: // FadeSeVolume(ch, fade, vol)
        scene_.pending_audio.push_back({AudioKind::SeVolume, I(0), true, "", I(2), false, I(1) > 0 ? time_ms(I(1)) : 0});
        if (auto it = scene_.looping_se.find(I(0)); it != scene_.looping_se.end()) it->second.volume = I(2);
        break;
    case 0x0bf: { // StopSeNow(ch) — Aozora.exe CMain_0041e9d0: -1 closes only channel-less SEs (+0x1c < 0)
        int ch = I(0);
        scene_.pending_audio.push_back({AudioKind::Se, ch, false, "", 0, false, 0});
        scene_.pending_audio.back().auto_only = true;
        if (ch >= 0) scene_.looping_se.erase(ch);
        VmWait ignore;
        if (ch < 0) {
            for (int t = 1000; t < 1008; ++t) wait_effects(Busy::Se, t, -1, true, ignore);
        } else {
            wait_effects(Busy::Se, ch, -1, true, ignore);
        }
        break;
    }
    case 0x0c0: { // WaitSe(ch) — Aozora.exe CMain_0041ea60: -1 waits only for channel-less SEs (never looping 0..15)
        int ch = I(0);
        if (ch < 0) {
            int64_t until = 0;
            for (auto it = busy_.begin(); it != busy_.end();) {
                const auto& [k, t, ty] = it->first;
                if (k == static_cast<int>(Busy::Se) && t >= 1000) {
                    until = std::max(until, it->second);
                    it = busy_.erase(it);
                } else {
                    ++it;
                }
            }
            int64_t left = until - now();
            if (left > 0) {
                wait = {WaitKind::Time, static_cast<int>(left)};
                return true;
            }
            break;
        }
        return wait_effects(Busy::Se, ch, -1, false, wait);
    }

    // --- BGM (0x0c1..0x0cd) ---
    case 0x0c1:
    case 0x0c2: { // PlayBgm(row, vol, skip_intro) / Bgm2 — Aozora.exe CMain_0041eaf0 / 0041eb80
        int row = I(0);
        global_.lists[0x164][row] = 1;
        bool loop = !bgm_loop_start || bgm_loop_start(row) >= 0;
        AudioRequest req{id == 0x0c1 ? AudioKind::Bgm : AudioKind::Bgm2, row, true, "", n > 1 ? I(1) : 100, loop, 0};
        req.skip_intro = n > 2 && I(2) != 0;
        if (id == 0x0c1) {
            if (row == current_bgm_row_) break; // CMain_0041eaf0:6025 same track is a no-op
            current_bgm_row_ = loop ? row : -1;
            scene_.pending_audio.push_back(req);
            bgm_started_ = now();
            bgm_wait_position_ = 0;
        } else {
            if (row == current_bgm2_row_) break;
            current_bgm2_row_ = loop ? row : -1;
            scene_.pending_audio.push_back(req);
        }
        break;
    }
    case 0x0c3:
    case 0x0c4: { // PlayBgmFade(row, fade, vol, start_vol, skip_intro) / Bgm2 — Aozora.exe CMain_0041ec00 / 0041eca0
        int row = I(0), fade = I(1) > 0 ? time_ms(I(1)) : 0;
        global_.lists[0x164][row] = 1;
        bool loop = !bgm_loop_start || bgm_loop_start(row) >= 0;
        AudioRequest req{id == 0x0c3 ? AudioKind::Bgm : AudioKind::Bgm2, row, true, "", n > 2 ? I(2) : 100, loop, fade};
        req.start_volume = n > 3 ? I(3) : 0;
        req.skip_intro = n > 4 && I(4) != 0;
        if (id == 0x0c3) {
            if (row == current_bgm_row_) break;
            current_bgm_row_ = loop ? row : -1;
            scene_.pending_audio.push_back(req);
            bgm_started_ = now();
            bgm_wait_position_ = 0;
        } else {
            if (row == current_bgm2_row_) break;
            current_bgm2_row_ = loop ? row : -1;
            scene_.pending_audio.push_back(req);
        }
        break;
    }
    case 0x0c5:
    case 0x0c6: { // StopBgm(fade, wait) / Bgm2
        int fade = I(0) > 0 ? time_ms(I(0)) : 0;
        if (id == 0x0c5) current_bgm_row_ = -1;
        else current_bgm2_row_ = -1;
        scene_.pending_audio.push_back({id == 0x0c5 ? AudioKind::Bgm : AudioKind::Bgm2, 0, false, "", 0, false, fade});
        return start_effect(Busy::Bgm, id == 0x0c5 ? 0 : 1, 0, fade, I(1) != 0, wait);
    }
    case 0x0c7:
    case 0x0c8: { // FadeBgmVolume(fade, vol) / Bgm2
        scene_.pending_audio.push_back({id == 0x0c7 ? AudioKind::BgmVolume : AudioKind::Bgm2Volume, 0, true, "", I(1), false, I(0) > 0 ? time_ms(I(0)) : 0});
        break;
    }
    case 0x0c9: // StopBgmNow
        current_bgm_row_ = -1;
        scene_.pending_audio.push_back({AudioKind::Bgm, 0, false, "", 0, false, 0});
        break;
    case 0x0ca: // StopBgm2Now (Aozora.exe CMain_0041ee50)
        current_bgm2_row_ = -1;
        scene_.pending_audio.push_back({AudioKind::Bgm2, 0, false, "", 0, false, 0});
        break;
    case 0x0cb: { // RestartBgm1 — Aozora.exe CChar_00404f30 -> CWaveStream_VFunc05_00434880
        AudioRequest r{AudioKind::Bgm, 0, true, "", 100, true, 0};
        r.restart = true;
        scene_.pending_audio.push_back(r);
        bgm_started_ = now();
        bgm_wait_position_ = 0;
        break;
    }
    case 0x0cc: { // RestartBgm2 — Aozora.exe CChar_00404f40 -> CWaveStream_VFunc05_00434880
        AudioRequest r{AudioKind::Bgm2, 0, true, "", 100, true, 0};
        r.restart = true;
        scene_.pending_audio.push_back(r);
        break;
    }
    // WaitBgm(position, absolute): CMain_0041ee80, state 0x1000 (0x41ffb0:7176, 0x4200d3).
    // Uses live mixer position (WaitKind::BgmPos): <= 0 waits for BGM to stop (fade-out or one-shot end).
    case 0x0cd: {
        int pos = I(0);
        if (pos <= 0) {
            bgm_wait_position_ = -1;
            wait = {WaitKind::BgmPos, 0};
            return true;
        }
        if (I(1) == 0) bgm_wait_position_ = std::max(0, bgm_wait_position_) + pos;
        else bgm_wait_position_ = pos;
        wait = {WaitKind::BgmPos, bgm_wait_position_};
        return true;
    }

    default:
        ++unhandled_[id];
        log("unhandled aozora builtin 0x" + hex(id) + " (" + std::to_string(n) + " args)");
        break;
    }
    return false;
}


} // namespace nexas
