// Parfait (2005) builtins (Parfait.exe dispatcher 0x41b3e3).
#include "script_vm.h"
#include "vm/script_vm_shared.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace nexas {

// ============================================================================
// Parfait (2005, パルフェ ～ショコラ second brew～) builtin dispatcher
// Verified against Parfait.exe (dispatcher 0x41b3e3 -> jump table 0x41ce58,
// 115 cases 0x000..0x072; sys_vars @ 0xe7bcf8, choice result = sys_vars[22]).
// ============================================================================
bool ScriptVm::call_builtin_parfait(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    argc = std::min(argc, static_cast<int>(args_.size()));
    std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);

    const int n = static_cast<int>(args.size());
    auto I = [&](int i) { return i < n ? args[i].value : 0; };
    auto S = [&](int i) -> const std::string& {
        static const std::string empty;
        return i < n && args[i].is_string ? prog.str(args[i].value) : empty;
    };
    auto parfait_weekday = [](int month, int day) {
        // Parfait.exe CMainSave_Sub_0041eb60 (03_cmain_save_and_slots.c:987-999):
        if (month == 10) return (day + 3) % 7;
        if (month == 11) return (day + 6) % 7;
        if (month == 12) return (day + 1) % 7;
        return 0;
    };
    auto set_event_date = [&](int ev) {
        if (!event_date) return;
        auto [m, d] = event_date(ev);
        if (m > 0) {
            scene_.date_month = m;
            scene_.date_day = d;
            scene_.date_weekday = parfait_weekday(m, d);
        }
    };

    r_[0] = 0;
    switch (id) {
    // --- System / title / movie / wait / scene reset (0x000..0x00b) ---
    case 0x000: { // TitleScreen (Parfait.exe CTitle @ 0x428490)
        scene_.background_row = -1;
        scene_.stands.clear();
        scene_.images.clear();
        scene_.choices.clear();
        scene_.window_visible = false;
        scene_.clear_message();
        wait = {WaitKind::SystemMenu, static_cast<int>(builtin::ParfaitTitle)};
        return true;
    }
    case 0x001: // EndScenario (Parfait.exe 0x41b980 case 1: CMain_Sub_004166d0, DAT_00489cdc = 1)
        scene_.background_row = -1;
        scene_.stands.clear();
        scene_.images.clear();
        scene_.window_visible = false;
        scene_.clear_message();
        ended_ = true;
        wait = {WaitKind::Ended, 0};
        return true;
    case 0x002: case 0x003: case 0x004: case 0x007:
    case 0x00f: case 0x010: case 0x011: case 0x012: case 0x013: case 0x014: case 0x015:
        break; // no-ops in Parfait.exe (all jump directly to 0x41ce3b)
    case 0x005: { // PlayMovie(file, vol, start_ms) — Parfait.exe CDShow 0x4346f0
        std::string file = S(0);
        if (!file.empty()) {
            scene_.movie_file = file;
            scene_.movie_volume = n > 1 ? I(1) : 100;
            scene_.movie_start_ms = n > 2 ? std::max(0, I(2)) : 0;
            wait = {WaitKind::Movie, 0};
            return true;
        }
        break;
    }
    case 0x006: { // Wait(time, canSkip) — Parfait.exe 0x41b980:522 & 0x41b540:284
        int frames = (I(0) * 3) / 5;
        if (frames > 0) {
            wait = {WaitKind::Time, frames * 1000 / 60, n > 1 ? I(1) : 0};
            return true;
        }
        break;
    }
    // Parfait.exe dispatcher 0x008 / 0x009: CMouseCursor (CMain +0x10, Mouse.ani, vtable 0x4610d4)
    // slot 5 (0x4207e0) sets +0x5c = 1 (ShowCursor) and slot 6 (0x4207f0) sets +0x5c = 0 (HideCursor);
    // update 0x420690 shows the cursor only while +0x5c != 0 and mouse_used [0x489cbc] != 0.
    case 0x008: scene_.cursor_hidden = false; break;
    case 0x009: scene_.cursor_hidden = true; break;
    case 0x00a: scene_.menus_enabled = true; break;
    case 0x00b: scene_.menus_enabled = false; break;

    // --- Map / event select & choices (0x00c..0x00e) ---
    case 0x00c: { // MapSelect (Parfait.exe CSelectMap @ 0x4239f0, CSelectMapItem::Init @ 0x41eec0)
        // Parfait.exe dispatcher 0x00c: the map object is made, then an autosave (0x41e9d0).
        scene_.autosave = true;
        scene_.stop_auto = scene_.stop_skip = true;
        scene_.choices.clear();
        scene_.parfait_map_slots.clear();
        auto is_done = [&](int ev) -> bool {
            auto it = sys_vars_.find(-1000 - ev);
            return it != sys_vars_.end() && it->second != 0;
        };
        auto count_char = [&](int ch) -> int {
            return parfait_count_char_events ? parfait_count_char_events(ch, is_done) : 0;
        };
        if (sys_vars_[0] == 0) {
            // Normal day event select (0x41f02e..0x41f185): 4 diamond slots for base = (cur / 4) * 4.
            int base = (sys_vars_[-1] / 4) * 4;
            for (int i = 0; i < 4; ++i) {
                int ev = base + i;
                SceneState::ParfaitMapSlot ms;
                if (parfait_eval_map_slot) {
                    ms = parfait_eval_map_slot(ev, is_done, count_char);
                } else {
                    ms.slot_event = ms.display_event = ms.result_value = ev;
                }
                if (ms.enabled && global_.lists[0x168][ev] == 0)
                    global_.lists[0x168][ev] = 1; // 0x41f185: appeared on map
                int st = read_global_list(0x168, ev);
                ms.seen = (st == 2 || st == 3); // 0x41f660: tooltip only when previously cleared
                if (ms.enabled)
                    scene_.choices.push_back({ev, ms.title.empty() ? ("イベント " + std::to_string(ev)) : ms.title});
                scene_.parfait_map_slots.push_back(std::move(ms));
            }
            if (!scene_.choices.empty()) {
                parfait_choice_ = ParfaitChoice::MapEvent;
                scene_.menu_arg = 1; // day map mode
                scene_.in_select_map = true;
                wait = {WaitKind::SystemMenu, static_cast<int>(builtin::ParfaitSelectMap)};
                return true;
            }
        } else {
            // Heroine route choice (DAT_00e994b0 != 0, 0x41ef42..0x41f029, jump table 0x41f214):
            // 4 diamond slots reading sys_vars[1..4]; values map to EventInfo 0xd4..0xde.
            static const char* const kHeroines[12] = {
                "ノーマル", "風美 由飛", "花鳥 玲愛", "涼波 かすり",
                "夏海 里伽子", "杉澤 恵麻", "雪乃 明日香", "", "", "", "", "恵麻＆明日香"
            };
            bool yuhi_rea_alt = is_done(94) && is_done(110) && is_done(118); // 0xe99948, 0xe99988, 0xe999a8
            bool rikako_alt = is_done(49) && is_done(77);                    // 0xe99894, 0xe99904
            for (int i = 0; i < 4; ++i) {
                int h = sys_vars_[1 + i];
                SceneState::ParfaitMapSlot ms;
                ms.slot_event = i;
                int disp = -1;
                switch (h) {
                case 0: disp = 0xde; break;
                case 1: disp = yuhi_rea_alt ? 0xd4 : 0xd5; break;
                case 2: disp = yuhi_rea_alt ? 0xd6 : 0xd7; break;
                case 3: disp = 0xd8; break;
                case 4: disp = rikako_alt ? 0xd9 : 0xda; break;
                case 5: disp = 0xdc; break;
                case 6: disp = 0xdd; break;
                case 11: disp = 0xdb; break;
                default: disp = -1; break;
                }
                if (disp >= 0) {
                    ms.display_event = disp;
                    ms.result_value = h;
                    ms.enabled = true;
                    ms.seen = true; // 0x41f660: route mode always shows tooltip on hover
                    if (parfait_event_display) parfait_event_display(disp, ms.char0, ms.char1, ms.title);
                    std::string label = (h >= 0 && h < 12 && kHeroines[h][0]) ? kHeroines[h] : ("ルート " + std::to_string(h));
                    if (ms.title.empty()) ms.title = label;
                    scene_.choices.push_back({h, label});
                }
                scene_.parfait_map_slots.push_back(std::move(ms));
            }
            if (scene_.choices.empty()) {
                scene_.choices.push_back({0, kHeroines[0]});
                scene_.parfait_map_slots[0].enabled = true;
                scene_.parfait_map_slots[0].display_event = 0xde;
                scene_.parfait_map_slots[0].result_value = 0;
                scene_.parfait_map_slots[0].seen = true;
                scene_.parfait_map_slots[0].title = kHeroines[0];
            }
            parfait_choice_ = ParfaitChoice::Normal;
            scene_.menu_arg = 0; // route mode (still uses diamond SelectMapA/B art)
            scene_.in_select_map = true;
            wait = {WaitKind::SystemMenu, static_cast<int>(builtin::ParfaitSelectMap)};
            return true;
        }
        break;
    }
    case 0x00d: { // AddChoice(slot, text)
        Choice c{I(0), utf32_to_utf8(MessageText::parse(S(1)).text)};
        auto it = std::find_if(scene_.choices.begin(), scene_.choices.end(), [&](const Choice& o) { return o.value >= c.value; });
        if (it != scene_.choices.end() && it->value == c.value) *it = std::move(c);
        else scene_.choices.insert(it, std::move(c));
        break;
    }
    case 0x00e: // RunChoice() -> writes sys_vars[22]
        // Parfait.exe dispatcher 0x00e: the select menu (0x461928) is made, then an autosave.
        scene_.autosave = true;
        scene_.stop_auto = scene_.stop_skip = true;
        if (!scene_.choices.empty()) {
            parfait_choice_ = ParfaitChoice::Normal;
            wait = {WaitKind::Choice, 0};
            return true;
        }
        break;

    // --- Date, eyecatch, system voice, particle effects (0x016..0x01d) ---
    case 0x016: // SetDate(month, day) — Parfait.exe CMainSave_Sub_0041eb60
        scene_.date_month = I(0);
        scene_.date_day = I(1);
        scene_.date_weekday = parfait_weekday(scene_.date_month, scene_.date_day);
        break;
    case 0x017: scene_.day_window_visible = true; break;  // ShowDateWindow (Parfait.exe CMainInit_Sub_0041abf0)
    case 0x018: scene_.day_window_visible = false; break; // HideDateWindow (Parfait.exe CMainInit_Sub_0041ac80)
    case 0x019: // Eyecatch / DayEffect screen (Parfait.exe CDayEffect @ 0x461880)
        // Parfait.exe 0x41b980:615: cancel any active transition before opening CDayEffect.
        {
            VmWait ignore;
            wait_effects(Busy::Screen, 0, -1, true, ignore);
            scene_.transition_ms = 0;
            // Outside System.bin the exe sets CMain +0xcc: the next message autosaves (0x41a2b0).
            std::string lower = prog.name;
            for (char& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (lower != "system.bin") scene_.autosave_at_message = true; // __strcmpi at 0x41b6c9
        }
        wait = {WaitKind::SystemMenu, static_cast<int>(builtin::ParfaitDayEffect)};
        return true;
    case 0x01a: { // AdvanceDaySlot: cur = (cur / 4) * 4 + 4 (0x41b6eb)
        int cur = (sys_vars_[-1] / 4) * 4 + 4;
        sys_vars_[-1] = cur;
        set_event_date(cur);
        break;
    }
    case 0x01b: { // PlaySystemVoice(event_id) — Parfait.exe 0x41bdb8 -> 0x4085f0: SystemVoice<DAT_00e9af3c><id+1>
        scene_.pending_audio.push_back({AudioKind::SystemVoice, I(0), false, "", 100, false, 0});
        break;
    }
    case 0x01c: { // CreateEffect(slot, type, a, b, c, d, ...) (Parfait.exe 0x41bd90)
        int slot = I(0);
        if (scene_.parfait_effects.count(slot)) break; // 0x41bd90: makes an effect only for an empty slot
        SceneState::ParfaitEffect fx;
        fx.slot = slot;
        fx.type = I(1);
        for (int k = 0; k < 8; ++k) fx.args[k] = (k + 2 < n) ? I(k + 2) : -1;
        fx.serial = ++scene_.parfait_effect_serial;
        scene_.parfait_effects[slot] = fx;
        break;
    }
    case 0x01d: { // RemoveEffect(slot | -1 = all) (Parfait.exe 0x41c090)
        int slot = I(0);
        if (slot < 0) scene_.parfait_effects.clear();
        else scene_.parfait_effects.erase(slot);
        break;
    }

    // --- Background & transitions (0x01e..0x044) ---
    case 0x01e: { // Background(row, effect, v1, v2, v3)
        int row = I(0);
        scene_.background_row = row;
        scene_.background_drawn = false; // Parfait.exe CVisual +0x60 = 0 until first draw/open
        if (row >= 0) {
            global_.seen_visuals.insert(row);
            global_.lists[0x162][row] = 1;
        }
        int raw = I(1);
        int kind = raw & 0xffff;
        // Parfait CVisual_LoadAndBlend_0042a720: 9 = negative (11), 10 = blur (ParfaitBlur), 11 = dusk (ParfaitDusk).
        if (kind == 9) kind = 11;
        else if (kind == 10) kind = ImageEffect::ParfaitBlur;
        else if (kind == 11) kind = ImageEffect::ParfaitDusk;
        int fl = kind;
        if (raw & 0x10000) fl |= ImageEffect::FlipXFlag; // Parfait.exe CVisual::Init 0x42a514
        if (raw & 0x20000) fl |= ImageEffect::FlipYFlag; // Parfait.exe CVisual::Init 0x42a51d
        scene_.background_effect = ImageEffect{fl, n > 2 ? I(2) : 100, n > 3 ? I(3) : 100, n > 4 ? I(4) : 100};
        scene_.screen.bg_blit = 0;
        scene_.screen.bg_value = 1;
        scene_.screen.bg_value_ms = 0;
        scene_.screen.legacy_brightness = 100.0;
        scene_.screen.legacy_brightness_ms = 0;
        break;
    }
    case 0x01f: // ClearBackground
        scene_.background_row = -1;
        scene_.background_drawn = false;
        scene_.background_effect = ImageEffect{};
        scene_.screen.legacy_brightness = 100.0;
        scene_.screen.legacy_brightness_ms = 0;
        break;
    case 0x02c: { // ScreenBrightness(time, brightness 0..200, noWait) — Parfait.exe 0x416db0 (CVisual 0x42ab20 + CStand 0x4265d0)
        int ms = I(0) > 0 ? screen_ms(I(0)) : 0;
        scene_.screen.legacy_brightness = std::clamp(I(1), 0, 200);
        scene_.screen.legacy_brightness_ms = ms;
        scene_.screen.legacy_brightness_easing = fade_easing(I(0));
        if (scene_.screen_covered) {
            scene_.screen_covered = false;
            scene_.curtain_closed = false;
        }
        return start_effect(Busy::Screen, 0, 0, ms, I(2) == 0, wait);
    }
    case 0x020: case 0x021: case 0x022: case 0x023:
    case 0x024: case 0x025: case 0x026: case 0x027:
    case 0x028: case 0x029: case 0x02a: case 0x02b:
    case 0x02d: case 0x02e:
    case 0x02f: case 0x030: case 0x031: case 0x032: case 0x033:
    case 0x034: case 0x035:
    case 0x036: case 0x037: case 0x038: case 0x039: case 0x03a:
    case 0x03b: case 0x03c: case 0x03d: case 0x03e: {
        bool closes = (id == 0x021 || id == 0x023 || id == 0x025 || id == 0x027 ||
                       id == 0x029 || id == 0x02b || id == 0x030 || id == 0x032 ||
                       id == 0x035 || id == 0x037 || id == 0x039 || id == 0x03c || id == 0x03e);
        bool white = (id == 0x022 || id == 0x023 || id == 0x026 || id == 0x027 ||
                      id == 0x02a || id == 0x02b || id == 0x031 || id == 0x032 ||
                      id == 0x038 || id == 0x039 || id == 0x03d || id == 0x03e);
        // Parfait.exe 0x416a70..0x417c30:
        //   0x028..0x02b = CFade modes 4..7 (mosaic flag 0x40000000 -> CSurface_Sub_0042d920)
        //   0x02f..0x032 = CScrollFade (dir 0..7 -> 1..8), 0x033 = CScrollCrossFade (dir 0..7 -> 1..8)
        //   0x034..0x035 = CCurtainFade
        //   0x036..0x039 = CFilterFade/CRuleFade (FadeFilter%02d.fil), 0x03a = CFilterCrossFade/CRuleCrossFade
        //   0x03b..0x03e = CWaveFade
        bool cross = (id == 0x02d || id == 0x02e || id == 0x033 || id == 0x03a);
        int kind = (id >= 0x028 && id <= 0x02b) ? SceneState::TransitionMosaic
                 : (id >= 0x02f && id <= 0x032) ? SceneState::TransitionScroll
                 : (id == 0x033) ? SceneState::TransitionScrollCross
                 : (id == 0x034 || id == 0x035) ? SceneState::TransitionCurtain
                 : (id >= 0x036 && id <= 0x039) ? SceneState::TransitionRule
                 : (id == 0x03a) ? SceneState::TransitionRuleCross
                 : (id >= 0x03b && id <= 0x03e) ? SceneState::TransitionWave
                 : cross ? SceneState::TransitionCross : SceneState::TransitionFade;
        int rule = (id >= 0x036 && id <= 0x03a) ? I(1) : 0;
        // Parfait 0x4166f0..0x417c30: when sys_vars[21] (DAT_00e99504) != 0, force non-instant transition timing.
        int ms = I(0) > 0 ? (scene_.parfait_staff_lock ? time_ms(I(0)) : screen_ms(I(0))) : 0;
        int no_wait_idx = ((id >= 0x024 && id <= 0x027) || id == 0x02e) ? 4
                        : ((id >= 0x02f && id <= 0x033) || (id >= 0x036 && id <= 0x03a)) ? 2 : 1;
        bool no_wait = I(no_wait_idx) != 0;
        scene_.transition_ms = ms;
        scene_.transition_rule = rule;
        scene_.transition_kind = kind;
        scene_.transition_mode = (closes ? 2 : 0) + (white ? 1 : 0);
        int pdir = (id >= 0x02f && id <= 0x033 && I(1) >= 0 && I(1) <= 7) ? (I(1) + 1) : 0;
        scene_.transition_dir = pdir;
        scene_.transition_arg2 = (id == 0x033) ? pdir : 0;
        scene_.transition_easing = fade_easing(I(0));
        scene_.transition_closes = closes;
        scene_.curtain_closed = scene_.screen_covered = closes;
        scene_.curtain_color = white ? 0xFFFFFFu : 0x000000u;
        scene_.transition_zoom_x = scene_.transition_zoom_y = 256;
        scene_.transition_cx = 400;
        scene_.transition_cy = 300;
        if ((id >= 0x024 && id <= 0x027) || id == 0x02e) {
            scene_.transition_zoom_x = (I(1) << 8) / 100;
            scene_.transition_zoom_y = (I(1) << 8) / 100;
            scene_.transition_cx = I(2);
            scene_.transition_cy = I(3);
        }
        return start_effect(Busy::Screen, 0, 0, ms, !no_wait, wait);
    }
    case 0x03f: return wait_effects(Busy::Screen, 0, -1, false, wait);
    case 0x040: case 0x041: case 0x042: { // ScreenShake(amp, time, wait, dir)
        // Parfait.exe dispatcher 0x41c5e8: flags = 1 << dir | 0x18 (0x040 world + window), | 8
        // (0x041 world), | 0x10 (0x042 window); amplitude arg 0, time × 3 / 5 frames (0 = for
        // ever), arg 2 waits for the end (0x4000). The shake (0x412b90) is Aozora's: linear decay,
        // flag 1 a random offset each frame (every script call has dir 0).
        ScreenShake sh;
        sh.aozora_model = true;
        sh.amp = I(0);
        sh.frames = std::max(0, I(1) * 3 / 5);
        sh.flags = (1 << (I(3) & 31)) | (id == 0x040 ? 0x18 : id == 0x041 ? 0x08 : 0x10);
        scene_.screen_shake = sh;
        int ms = sh.frames * 1000 / 60;
        return start_effect(Busy::Screen, 0, 1, ms, I(2) != 0 && ms > 0, wait);
    }
    case 0x043: { // ScreenWave(amp, phase_step, time, wait) — Parfait.exe 0x41b980:936 / CObjectManager:1784
        int ms = I(2) > 0 ? (I(2) * 3 / 5) * 1000 / 60 : 0;
        scene_.screen.wave_amp = I(0);
        scene_.screen.wave_freq = 8;      // fixed 1024-row cycle (u = ((phase >> 3) + y) & 0x3ff -> 8*8*y in 65536 table)
        scene_.screen.wave_speed = I(1);  // per-frame phase step mod 0x2000 (shifted << 3 in Game::step)
        scene_.screen.wave_ms = ms;
        scene_.screen.wave_easing = 0;
        return start_effect(Busy::Screen, 0, 2, ms, I(3) != 0, wait);
    }
    case 0x044: { // ScreenZoom(zoom%, cx, cy, easing, time, wait) — Parfait.exe case 0x44
        int ms = I(4) > 0 ? time_ms(I(4)) : 0;
        double z = I(0) > 0 ? I(0) / 100.0 : 1.0;
        scene_.screen.zoom_x = z;
        scene_.screen.zoom_y = z;
        scene_.screen.cx = I(1);
        scene_.screen.cy = I(2);
        scene_.screen.zoom_ms = ms;
        scene_.screen.zoom_easing = 0; // Parfait.exe 01_cmain_loop_and_ui_dispatch.c:1203: linear interpolation
        return start_effect(Busy::Zoom, 0, 0, ms, I(5) != 0, wait);
    }

    // --- Stands (0x045..0x04a) ---
    case 0x045: { // ShowStand(row=I(0), slot=I(1), slide=I(2), time=I(3), noWait=I(4)) — Parfait.exe 0x41c6b0 / 0x425bf0
        int row = I(0), slot = I(1);
        bool still = stands_still();
        auto existing = scene_.stands.find(slot);
        bool replacing = existing != scene_.stands.end();
        int ms = 0;
        if (!still && I(3) > 0) {
            if (replacing) {
                // Parfait.exe 0x045 passes (t*3)/5 to CStand_Sub_00425bf0 (0x425c59), which clamps <2 -> 2 and multiplies by 3/5 again.
                int frames = (std::max(2, (I(3) * 3) / 5) * 3) / 5;
                ms = frames * 1000 / 60;
            } else {
                ms = stand_ms(I(3));
            }
        }
        scene_.stand_offsets.erase(slot);
        forget_stand_motion(slot);
        if (row < 0) {
            scene_.stands.erase(slot);
            break;
        }
        StandState st;
        st.row = row;
        st.slot = slot;
        st.fade_ms = ms;
        st.opacity = 1;
        // Parfait.exe 0x045: replacing an existing stand crossfades in place (ignores slide arg2) and keeps its creation order.
        st.slide_mode = (still || replacing) ? 0 : I(2); // 0=fade, 1=left(-50), 2=right(+50)
        st.spawn_order = replacing ? existing->second.spawn_order : ++scene_.stand_spawn_serial;
        // Parfait.exe CStand_CompositeBodyAndFace_00425db0 (0x425db0:231-336): unconditionally inherits
        // BG colour effect 1..9 (11 = negative) without copying BG flip flags or Blur/Dusk.
        int bg_kind = scene_.background_effect.kind();
        if (bg_kind != 0 && bg_kind != ImageEffect::ParfaitBlur && bg_kind != ImageEffect::ParfaitDusk) {
            st.effect = scene_.background_effect;
            st.effect.flags &= 0xffff;
        }
        scene_.stands[slot] = st;
        if (still) break;
        return start_effect(Busy::Stand, slot, 0, ms, I(4) == 0, wait);
    }
    case 0x046: { // HideStand(slot, effect, time, noWait) — Parfait.exe 0x41c790 / 0x425ab0
        int slot = I(0);
        if (slot >= 0 ? !scene_.stands.count(slot) : scene_.stands.empty()) break; // empty slot: no-op, no wait
        bool still = stands_still();
        int ms = (!still && I(2) > 0) ? stand_ms(I(2)) : 0;
        scene_.stand_hide_ms = ms;
        // Parfait.exe 0x425ab0: effect 1 / 2 slide the sprite 50 px left / right while it fades.
        if (!still && ms > 0 && (I(1) == 1 || I(1) == 2)) scene_.stand_hide_slides[slot] = I(1);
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
    case 0x047: { // MoveStand(from, to, time, noWait) — Parfait.exe 0x425b40
        int from = I(0), to = I(1);
        auto it = scene_.stands.find(from);
        if (it == scene_.stands.end()) break; // empty source slot: no-op, no wait
        bool still = stands_still();
        int ms = (!still && I(2) > 0) ? stand_ms(I(2)) : 0;
        StandState st = it->second;
        scene_.stands.erase(it);
        st.slot = to;
        st.fade_ms = 0;
        scene_.stands[to] = st;
        scene_.stand_swaps.push_back({from, to}); // the view goes with it
        StandOffset off;
        if (auto oit = scene_.stand_offsets.find(from); oit != scene_.stand_offsets.end()) {
            off = oit->second;
            scene_.stand_offsets.erase(oit);
        }
        off.move_ms = ms;
        off.easing = 2;
        off.queued = false;
        scene_.stand_offsets[to] = off;
        if (still) break;
        return start_effect(Busy::Stand, to, 1, ms, I(3) == 0, wait);
    }
    case 0x048: // StandJump(slot, noWait)
    case 0x049: // StandNod(slot, noWait)
    case 0x04a: { // StandShake(slot, noWait)
        // Parfait.exe 0x426780 / 0x426790 / 0x4267a0: CStand states 6 / 7 / 8, the same per-frame
        // tables as Aozora's 0x09e-0x0a0 (0x461c94 jump, 0x461cd8 nod, 0x461d2c sideways; update
        // 0x42568a-0x4256e9); the script waits (0x80) unless noWait.
        if (!scene_.stands.count(I(0))) break;
        StandShake sh{I(0), 0, 0, 0, 16};
        sh.aozora_motion = id == 0x048 ? 6 : id == 0x049 ? 7 : 8;
        scene_.stand_shakes.push_back(sh);
        int ms = (id == 0x048 ? 16 : 20) * 1000 / 60;
        return start_effect(Busy::Stand, I(0), 2, ms, I(1) == 0, wait);
    }

    // --- Messages (0x04b..0x050) ---
    // Parfait.exe dispatcher 0x04b / 0x04c: the window object opens (0x41aa50) / closes and the
    // script waits for it (0x200 / 0x400), 12 steps out of 78 as Aozora's 0x0a2 / 0x0a3.
    case 0x04b: {
        scene_.window_plain = I(0) != 0; // Parfait.exe 0x41b980:1118 always updates DAT_00e99c14
        if (scene_.window_visible) {
            if (wait_effects(Busy::Window, 0, 0, false, wait)) return true;
            break;
        }
        scene_.window_visible = true;
        if (start_effect(Busy::Window, 0, 0, 12 * 1000 / 60, true, wait)) return true;
        break;
    }
    case 0x04c: {
        scene_.clear_message();
        if (!scene_.window_visible) break;
        scene_.window_visible = false;
        scene_.window_plain = false;
        busy_.erase(std::make_tuple(static_cast<int>(Busy::Window), 0, 0));
        if (start_effect(Busy::Window, 0, 1, 12 * 1000 / 60, true, wait)) return true;
        break;
    }
    case 0x04d: { // Message(char_id, face_row, name, text)
        if (scene_.autosave_at_message) {
            scene_.autosave_at_message = false;
            scene_.autosave = true;
        }
        int face_row = I(1);
        // Parfait.exe 0x41a530:1818-1853 -> CStand_Sub_00425bf0(face_row, 20): when the message window
        // is open, auto-update matching on-screen stands with a 12-frame (20*3/5 = 200 ms) crossfade.
        if (scene_.window_visible && face_row >= 0 && stand_char_id) {
            int fch = stand_char_id(face_row);
            int ms = stands_still() ? 0 : stand_ms(20);
            if (fch >= 0) {
                for (auto& [slot, st] : scene_.stands) {
                    if (st.row != face_row && stand_char_id(st.row) == fch) {
                        st.row = face_row;
                        st.fade_ms = ms;
                    }
                }
            }
        }
        return show_message(I(0), face_row, S(2), S(3), wait);
    }
    case 0x04e:
        // Parfait.exe 0x41b980:1144: guarded on DAT_00e9af5c != 0 (active message).
        if (!scene_.message.text.empty()) return append_message(S(0), wait);
        break;
    case 0x04f: scene_.clear_message(); break;
    case 0x050:
        // Parfait.exe 0x41b540:394: immediately released when no message is displayed.
        if (!scene_.message.text.empty()) { wait = {WaitKind::Click, 0}; return true; }
        break;

    // --- Variables, flags, events & unlocks (0x051..0x05c) ---
    case 0x051:
        sys_vars_[I(0)] = I(1);
        if (I(0) == 21) scene_.parfait_staff_lock = (I(1) != 0);
        else if (I(0) == 23) scene_.parfait_ending_skip = (I(1) != 0);
        break;
    case 0x052: {
        auto it = sys_vars_.find(I(0));
        r_[0] = it == sys_vars_.end() ? 0 : it->second;
        break;
    }
    case 0x053: global_.flags[I(0)] = I(1); break;
    case 0x054: r_[0] = read_global_flag(I(0)); break;
    case 0x055: global_.lists[0x166][I(0)] = 1; break; // UnlockReplay
    case 0x056: // SetCurrentEvent(id)
        sys_vars_[-1] = I(0);
        scene_.event_id = I(0);
        set_event_date(I(0));
        break;
    case 0x057: r_[0] = sys_vars_[-1]; break; // GetCurrentEvent
    case 0x058: { // GetEventDone(id)
        auto it = sys_vars_.find(-1000 - I(0));
        r_[0] = it == sys_vars_.end() ? 0 : it->second;
        break;
    }
    case 0x059: r_[0] = read_global_list(0x168, I(0)); break; // GetEventStatus(id)
    case 0x05a: r_[0] = (unlock_all || global_.seen_visuals.count(I(0))) ? 1 : 0; break; // GetVisualSeen
    case 0x05b: global_.lists[0x164][I(0)] = 1; break; // UnlockBgm
    case 0x05c: // CountCharEventsDone(char_id) (0x41e540)
        if (parfait_count_char_events) {
            r_[0] = parfait_count_char_events(I(0), [&](int ev) {
                auto it = sys_vars_.find(-1000 - ev);
                return it != sys_vars_.end() && it->second != 0;
            });
        }
        break;

    // --- Script jumps (0x05d..0x05f) ---
    case 0x05d: { // JumpFile(file, fn) — Parfait.exe CDecode_LoadBin_0040aca0 resets local VM state
        const ScriptProgram* next = loader_(S(0));
        if (!next) { log("JumpFile: missing " + S(0)); return false; }
        auto it = next->functions.find(I(1));
        if (it == next->functions.end()) { log("JumpFile: missing func"); return false; }
        calls_.clear();
        expr_stack_.clear();
        args_.clear();
        last_line_ = -1;
        vars_by_program_.erase(next);
        enter(next);
        pc_ = it->second + 1;
        break;
    }
    case 0x05e: { // JumpEvent(ev) (0x41c78d)
        int ev = I(0);
        sys_vars_[-1] = ev;
        scene_.event_id = ev;
        set_event_date(ev);
        sys_vars_[-1000 - ev] = 1;
        if (global_.lists[0x168][ev] != 3) global_.lists[0x168][ev] = 2;
        if (!event_entry) break;
        auto [file, fn] = event_entry(ev);
        const ScriptProgram* next = !file.empty() ? loader_(file) : nullptr;
        if (!next) { log("JumpEvent: missing row " + std::to_string(ev)); return false; }
        auto it = next->functions.find(fn);
        if (it == next->functions.end()) return false;
        calls_.clear();
        expr_stack_.clear();
        args_.clear();
        last_line_ = -1;
        vars_by_program_.erase(next);
        enter(next);
        pc_ = it->second + 1;
        break;
    }
    case 0x05f: { // JumpLocal(fn)
        auto it = prog.functions.find(I(0));
        if (it != prog.functions.end()) pc_ = it->second + 1;
        break;
    }

    // --- SE (0x060..0x065) ---
    case 0x060: { // PlaySe(name, vol, wait)
        scene_.pending_audio.push_back({AudioKind::Se, -1, true, S(0), n > 1 ? I(1) : 100, false, 0});
        // Parfait.exe dispatcher 0x060: with arg 2 the script waits for this sound alone.
        int ch = play_se(-1, S(0), false);
        if (I(2) != 0) return wait_effects(Busy::Se, ch, -1, false, wait);
        break;
    }
    case 0x061: { // PlaySeChannel(ch, name, vol)
        int vol = n > 2 ? I(2) : 100;
        scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), vol, true, 0});
        scene_.pending_audio.back().if_idle = true; // only on an empty channel, as 0x062
        if (!scene_.looping_se.count(I(0))) scene_.looping_se[I(0)] = {S(1), vol, 100}; // Parfait 0x41d730:238
        play_se(I(0), S(1), true);
        break;
    }
    case 0x062: { // PlaySeChannelFade(ch, name, fade, vol, start_vol)
        int vol = n > 3 ? I(3) : 100;
        scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), vol, true, I(2) > 0 ? time_ms(I(2)) : 0});
        // Parfait.exe dispatcher 0x062: the channel's object is made only when it has none
        // ([0xe9b6c8 + 4 ch]), as Aozora's 0x0bc; arg4 is fade start volume (0x4235c3).
        scene_.pending_audio.back().if_idle = true;
        scene_.pending_audio.back().start_volume = n > 4 ? I(4) : 0;
        if (!scene_.looping_se.count(I(0))) scene_.looping_se[I(0)] = {S(1), vol, 100};
        play_se(I(0), S(1), true);
        break;
    }
    case 0x063: { // StopSe(ch, fade, wait) — Parfait.exe 0x41b980:1388: empty channel does not wait
        int fade = I(1) > 0 ? time_ms(I(1)) : 0;
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 0, false, fade});
        if (I(0) < 0) scene_.looping_se.clear();
        else scene_.looping_se.erase(I(0));
        VmWait probe;
        bool active = wait_effects(Busy::Se, I(0), -1, false, probe);
        if (!active) break;
        return start_effect(Busy::Se, I(0), 1, fade, I(2) != 0, wait);
    }
    case 0x064: // FadeSeVolume(ch, fade, vol)
        scene_.pending_audio.push_back({AudioKind::SeVolume, I(0), true, "", I(2), false, I(1) > 0 ? time_ms(I(1)) : 0});
        if (auto it = scene_.looping_se.find(I(0)); it != scene_.looping_se.end()) it->second.volume = I(2);
        break;
    case 0x065: { // StopSeNow(ch)
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 0, false, 0});
        // Parfait.exe dispatcher 0x065: -1 closes the sounds that have no channel (+0x1c < 0)
        // only; the numbered channels go on.
        scene_.pending_audio.back().auto_only = true;
        if (I(0) >= 0) scene_.looping_se.erase(I(0));
        VmWait ignore;
        wait_effects(Busy::Se, I(0), -1, true, ignore);
        break;
    }

    // --- BGM (0x066..0x072) ---
    case 0x066:
    case 0x067: { // PlayBgm(row, vol, skip_intro) / Bgm2 — Parfait.exe 0x41b980:1426 & CBGM::Init 0x405220
        int row = I(0);
        global_.lists[0x164][row] = 1;
        int& active = (id == 0x066) ? current_bgm_row_ : current_bgm2_row_;
        if (row >= 0 && row == active) break; // same-track no-op: keep bgm_wait_position_ intact
        bool loops = !bgm_loop_start || bgm_loop_start(row) >= 0;
        AudioRequest req{id == 0x066 ? AudioKind::Bgm : AudioKind::Bgm2, row, true, "", n > 1 ? I(1) : 100, loops, 0};
        req.skip_intro = (n > 2 && I(2) != 0);
        scene_.pending_audio.push_back(std::move(req));
        active = loops ? row : -1;
        if (id == 0x066) bgm_started_ = now();
        bgm_wait_position_ = 0; // Parfait.exe resets CMain+0x48 on both 0x66/0x67
        break;
    }
    case 0x068:
    case 0x069: { // PlayBgmFade(row, fade, vol, start_vol, skip_intro) / Bgm2
        int row = I(0), fade = I(1) > 0 ? time_ms(I(1)) : 0;
        global_.lists[0x164][row] = 1;
        int& active = (id == 0x068) ? current_bgm_row_ : current_bgm2_row_;
        if (row >= 0 && row == active) break;
        bool loops = !bgm_loop_start || bgm_loop_start(row) >= 0;
        AudioRequest req{id == 0x068 ? AudioKind::Bgm : AudioKind::Bgm2, row, true, "", n > 2 ? I(2) : 100, loops, fade};
        req.start_volume = n > 3 ? I(3) : 0;
        req.skip_intro = (n > 4 && I(4) != 0);
        scene_.pending_audio.push_back(std::move(req));
        active = loops ? row : -1;
        if (id == 0x068) bgm_started_ = now();
        bgm_wait_position_ = 0;
        break;
    }
    case 0x06a: { // StopBgm(fade, wait)
        int fade = I(0) > 0 ? time_ms(I(0)) : 0;
        current_bgm_row_ = -1;
        scene_.pending_audio.push_back({AudioKind::Bgm, 0, false, "", 0, false, fade});
        return start_effect(Busy::Bgm, 0, 0, fade, I(1) != 0, wait);
    }
    case 0x06b: { // StopBgm2(fade) — Parfait.exe 0x41b980:1506: takes 1 arg and never waits
        int fade = I(0) > 0 ? time_ms(I(0)) : 0;
        current_bgm2_row_ = -1;
        scene_.pending_audio.push_back({AudioKind::Bgm2, 0, false, "", 0, false, fade});
        break;
    }
    case 0x06c:
    case 0x06d: { // FadeBgmVolume(fade, vol) / Bgm2
        scene_.pending_audio.push_back({id == 0x06c ? AudioKind::BgmVolume : AudioKind::Bgm2Volume, 0, true, "", I(1), false, I(0) > 0 ? time_ms(I(0)) : 0});
        break;
    }
    case 0x06e: // StopBgmNow
        current_bgm_row_ = -1;
        scene_.pending_audio.push_back({AudioKind::Bgm, 0, false, "", 0, false, 0});
        break;
    case 0x06f: // StopBgm2Now
        current_bgm2_row_ = -1;
        scene_.pending_audio.push_back({AudioKind::Bgm2, 0, false, "", 0, false, 0});
        break;
    case 0x070: // RestartBgm
    case 0x071: // RestartBgm2
        // Parfait.exe dispatcher 0x070 / 0x071: 0x408490 / 0x4084a0 call the BGM / BGM2 object's
        // 0x4055d0, i.e. CWave +0x14 (0x430000): stop, then play again from position 0. Not a
        // pause (that is +0x10, 0x42ffa0, used only by the panic screen).
        scene_.pending_audio.push_back({id == 0x070 ? AudioKind::Bgm : AudioKind::Bgm2, 0, true, "", 0, false, 0});
        scene_.pending_audio.back().restart = true;
        break;
    case 0x072: { // WaitBgm(ms) — Parfait.exe 0x41b540:361: polls actual BGM playback & position
        int pos = I(0);
        if (pos <= 0) {
            bgm_wait_position_ = -1;
            if (wait_effects(Busy::Bgm, 0, 0, false, wait)) return true;
            wait = {WaitKind::BgmPos, 0};
            return true;
        }
        bgm_wait_position_ = std::max(0, bgm_wait_position_) + pos;
        wait = {WaitKind::BgmPos, bgm_wait_position_};
        return true;
    }

    default:
        ++unhandled_[id];
        log("unhandled parfait builtin 0x" + hex(id) + " (" + std::to_string(n) + " args)");
        break;
    }
    return false;
}


} // namespace nexas
