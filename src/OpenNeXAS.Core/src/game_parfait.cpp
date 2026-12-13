// Parfait (2005) only parts of Game: its effect objects, title and scenario start.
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

// Parfait (2005) 0x01c effect objects (Staff.ani, Cast.ani, StaffTitle.ani, StaffGiga.ani,
// Ending10.ani, TitleSnow.ani, YuiPiano.bmp; Parfait.exe 0x40c190..0x40cdc0).
void Game::step_parfait_effects() {
    const auto& effects = engine_.scene().parfait_effects;
    // Detect newly created or replaced slots.
    for (const auto& [slot, fx] : effects) {
        auto it = parfait_fx_views_.find(slot);
        if (it != parfait_fx_views_.end() && it->second.fx.serial == fx.serial) continue;
        ParfaitEffectView v;
        v.fx = fx;
        int a0 = fx.args[0], a1 = fx.args[1], a2 = fx.args[2];
        if (fx.type == 6) {
            // Type 6 (vtable 0x461688, init 0x40ccb0): Staff.ani BGM-timed credit roll.
            bool has_other_type6 = false;
            for (const auto& [s2, v2] : parfait_fx_views_)
                if (v2.fx.type == 6 && v2.state != 2) { has_other_type6 = true; break; }
            if (!has_other_type6) pf_staff_cursor_ = 600;
            int anim = a0;
            if (anim == 0) pf_staff_cursor_ += 0x32;
            else if (anim == 1) pf_staff_cursor_ += 0xa;
            else { pf_staff_cursor_ += 0x50; anim = 1; }
            int frame_h = 24;
            if (const SpmFile* spm = engine_.load_spm("Staff.ani")) {
                if (anim >= 0 && anim < static_cast<int>(spm->animations.size()) && a1 >= 0 &&
                    a1 < static_cast<int>(spm->animations[anim].steps.size())) {
                    int fi = spm->animations[anim].steps[a1].frame;
                    if (fi >= 0 && fi < static_cast<int>(spm->frames.size()))
                        frame_h = std::max(1, spm->frames[fi].bottom - spm->frames[fi].top);
                }
            }
            v.staff_anim = anim, v.staff_frame = a1;
            v.x = 400.0;
            v.start_y = pf_staff_cursor_ + frame_h / 2;
            v.y = v.start_y;
            pf_staff_cursor_ += frame_h;
            v.bgm_start_ms = std::max(0, audio_.position_ms("bgm"));
            v.state = 1, v.alpha = 256;
        } else if (fx.type == 10) {
            // Type 10 (vtable 0x46158c, init 0x40c190): Ending10.ani anim a0, x = (a0&1)?200:0, y = 50.
            v.x = (a0 & 1) ? 0xc8 : 0.0;
            v.y = 0x32;
        } else if (fx.type == 11) {
            // Type 11 (vtable 0x461538, init 0x40c2c0): 100 falling snow flakes (vtable 0x460720).
            uint32_t seed = 0x13579bdfu ^ static_cast<uint32_t>(slot * 2654435761u);
            auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return seed >> 16; };
            v.flakes.reserve(100);
            for (int k = 0; k < 100; ++k) {
                v.flakes.push_back({static_cast<double>(rnd() % 800), static_cast<double>(rnd() % 600),
                                    -0.5 + (rnd() % 100) / 100.0, 0.8 + (rnd() % 120) / 100.0,
                                    static_cast<int>(rnd() % 3)});
            }
        } else if (fx.type == 12) {
            // Type 12 (vtable 0x4614e4, init 0x40c4c0): YuiPiano.bmp scrolling vertically.
            v.y_fixed = (a0 == 0) ? 0xdc00 : 0x1400;
            v.vy_fixed = (a0 == 0) ? -0x80 : 0x80;
        } else if (fx.type == 5 || fx.type == 9) {
            v.x = a1 >= 0 ? a1 : 400.0;
            v.y = a2 >= 0 ? a2 : (fx.type == 9 ? 475.0 : 300.0);
        } else if (fx.type == 8) {
            v.x = 400.0, v.y = 300.0;
        }
        if (fast()) v.state = 1, v.alpha = 256;
        parfait_fx_views_[slot] = std::move(v);
    }
    // Any view whose slot was removed by 0x01d transitions to state 2 (fade out -4/frame).
    for (auto& [slot, v] : parfait_fx_views_) {
        if (!effects.count(slot) && v.state != 2) {
            v.state = 2;
            if (v.fx.type == 3) v.tick = 0;
        }
    }
    int bgm_pos = std::max(0, audio_.position_ms("bgm"));
    for (auto it = parfait_fx_views_.begin(); it != parfait_fx_views_.end();) {
        ParfaitEffectView& v = it->second;
        if (v.fx.type <= 2) {
            if (v.state == 2) it = parfait_fx_views_.erase(it);
            else ++it;
            continue;
        }
        if (v.fx.type == 6) {
            // CCast_Sub_0040cd90: y = start_y - (bgmPos - bgmPosAtStart) * DAT_00e99508 / 0x1de20
            int64_t dy = static_cast<int64_t>(bgm_pos - v.bgm_start_ms) * pf_staff_cursor_ / 0x1de20;
            v.y = static_cast<double>(v.start_y - dy);
            if (v.state == 2) {
                v.alpha = fast() ? 0 : std::max(0, v.alpha - 8);
                if (v.alpha <= 0) { it = parfait_fx_views_.erase(it); continue; }
            }
            ++it;
            continue;
        }
        if (v.fx.type == 3) {
            // Type 3 (CCast_Sub_0040c8f0): 24-frame slide/zoom in, hold, 24-frame slide/fade out.
            if (v.state == 0) {
                v.tick = fast() ? 24 : v.tick + 1;
                if (v.tick >= 24) v.state = 1, v.alpha = 256;
            } else if (v.state == 2) {
                v.tick = fast() ? 24 : v.tick + 1;
                if (v.tick >= 24) { it = parfait_fx_views_.erase(it); continue; }
            }
            ++it;
            continue;
        }
        // Standard +4 / -4 fade (CCast_Sub_0040c210 / 0x40c520).
        if (v.state == 0) {
            v.alpha = fast() ? 256 : std::min(256, v.alpha + 4);
            if (v.alpha >= 256) v.state = 1;
        } else if (v.state == 2) {
            v.alpha = fast() ? 0 : std::max(0, v.alpha - 4);
            if (v.alpha <= 0) { it = parfait_fx_views_.erase(it); continue; }
        }
        ++v.tick;
        if (v.fx.type == 10 && (v.tick & 1) == 0) v.y += 1.0; // 0x40c210: y += 1 every 2 frames
        if (v.fx.type == 12) v.y_fixed += v.vy_fixed;         // 0x40c520: y += vy every frame
        if (v.fx.type == 11) {
            for (auto& f : v.flakes) {
                f.x += f.vx;
                f.y += f.vy;
                if (f.y > 610) f.y = -10, f.x = std::fmod(f.x + 800.0, 800.0);
                if (f.x < -10) f.x += 820;
                if (f.x > 810) f.x -= 820;
            }
        }
        ++it;
    }
}

void Game::draw_parfait_effects(DrawList& list) {
    if (parfait_fx_views_.empty()) return;
    for (const auto& [slot, v] : parfait_fx_views_) {
        const auto& fx = v.fx;
        int a0 = fx.args[0], a1 = fx.args[1], a2 = fx.args[2], a3 = fx.args[3], a4 = fx.args[4];
        double op = std::clamp(v.alpha, 0, 256) / 256.0;
        switch (fx.type) {
        // Types 0 / 1 / 2 (vtables 0x46182c / 0x4617d8 / 0x461784) only load an ending picture,
        // a Visual.dat row or a Stand.dat row: their update and draw slots are 0x41ed30 (`ret`).
        case 0: case 1: case 2:
            break;
        case 3: { // Cast.ani multi-glyph VA line (01_extra_cast_eventsheet_fades.c:179-292)
            const SpmFile* cast = engine_.load_spm("Cast.ani");
            if (!cast || a0 < 0 || a0 >= static_cast<int>(cast->animations.size())) break;
            const auto& anim = cast->animations[a0];
            int count = static_cast<int>(anim.steps.size());
            if (count <= 0) break;
            int align = a1; // 0=right, 1=left, 2=center
            double cx = a2 >= 0 ? a2 : 400.0;
            double cy = a3 >= 0 ? a3 : 450.0;
            double step = (a4 == 1) ? 20.0 : 30.0;
            double dx = 0, ga = 1.0;
            if (v.state == 0) {
                dx = (v.tick * 0x30) / 24.0 - 0x30;
                if (align == 0) dx = -dx;
                ga = v.tick / 24.0;
            } else if (v.state == 2) {
                dx = (v.tick * 0x30) / 24.0;
                if (align == 0) dx = -dx;
                ga = 1.0 - v.tick / 24.0;
            }
            if (ga <= 0) break;
            for (int i = 0; i < count; ++i) {
                double gx = cx;
                if (align == 0) gx = cx - (count - 1 - i) * step;
                else if (align == 1) gx = cx + i * step;
                else gx = cx - (count * step) * 0.5 + i * step;
                int fi = anim.steps[i].frame;
                // CCast_Sub_0040c8f0: shadow at (+3,+3) blit 0x200 then main glyph blit 0x100.
                draw_spm(list, "Cast.ani", fi, gx + dx + 3, cy + 3, ga, 0x200);
                draw_spm(list, "Cast.ani", fi, gx + dx, cy, ga, 0x100);
            }
            break;
        }
        case 5: { // Staff.ani credit line (0x40cb60): 4 shadows (±2,±2) at half alpha + ±16 px rise
            if (a0 < 0 || op <= 0) break;
            double dy = 0;
            if (v.state == 0) {
                dy = 16.0 - (v.alpha * 16.0 / 256.0);
                if (v.y < 300) dy = -dy;
            }
            static const double sh[4][2] = {{-2, -2}, {-2, 2}, {2, -2}, {2, 2}};
            for (const auto& d : sh) draw_spm(list, "Staff.ani", a0, v.x + d[0], v.y + dy + d[1], op * 0.5, 0x200);
            draw_spm(list, "Staff.ani", a0, v.x, v.y + dy, op, 0x100);
            break;
        }
        case 6: { // Staff.ani BGM-timed credit roll (0x40cdc0): shadow (+3,+3) 0x200 then frame 0x100
            if (v.y < -100 || v.y > 700 || op <= 0) break;
            const SpmFile* spm = engine_.load_spm("Staff.ani");
            if (!spm || v.staff_anim < 0 || v.staff_anim >= static_cast<int>(spm->animations.size())) break;
            const auto& st = spm->animations[v.staff_anim].steps;
            if (v.staff_frame < 0 || v.staff_frame >= static_cast<int>(st.size())) break;
            int fi = st[v.staff_frame].frame;
            draw_spm(list, "Staff.ani", fi, v.x + 3, v.y + 3, op, 0x200);
            draw_spm(list, "Staff.ani", fi, v.x, v.y, op, 0x100);
            break;
        }
        case 8: { // StaffTitle.ani centered
            if (a0 >= 0 && op > 0) {
                draw_spm(list, "StaffTitle.ani", a0, v.x + 3, v.y + 3, op, 0x200);
                draw_spm(list, "StaffTitle.ani", a0, v.x, v.y, op, 0x100);
            }
            break;
        }
        case 9: { // StaffGiga.ani at (a1, a2)
            if (a0 >= 0 && op > 0) {
                draw_spm(list, "StaffGiga.ani", a0, v.x + 3, v.y + 3, op, 0x200);
                draw_spm(list, "StaffGiga.ani", a0, v.x, v.y, op, 0x100);
            }
            break;
        }
        case 10: { // Ending10.ani (0x40c290): anim a0, blit 0x10 at alpha
            if (op <= 0) break;
            const SpmFile* spm = engine_.load_spm("Ending10.ani");
            if (!spm || a0 < 0 || a0 >= static_cast<int>(spm->animations.size())) break;
            const auto& st = spm->animations[a0].steps;
            if (st.empty()) break;
            int fi = st[v.tick % st.size()].frame;
            draw_spm(list, "Ending10.ani", fi, v.x, v.y, op, 0x10);
            break;
        }
        case 11: { // TitleSnow.ani 100 falling snow particles (0x40c2c0 / 0x460720)
            if (op <= 0) break;
            for (const auto& f : v.flakes) draw_spm(list, "TitleSnow.ani", f.frame, f.x, f.y, op, 0x100);
            break;
        }
        case 12: { // YuiPiano.bmp (0x40c580): scrolls vertically at (0, y_fixed >> 8)
            if (op <= 0) break;
            draw_asset(list, "YuiPiano.bmp", "", 0, static_cast<double>(v.y_fixed >> 8), op, v.state == 1 ? 0 : 0x80);
            break;
        }
        default: break;
        }
    }
}

void Game::open_parfait_title(bool stop_all_audio) {
    closing_screens_.clear();
    hide_help();
    choice_points_.clear();
    auto_ = skip_ = false;
    playing_extra_ = false;
    window_hidden_ = false;
    backlog_open_ = false;
    backlog_shown_ = false;
    backdrop_ = 0;
    system_bar_ = false;
    control_bar_ = false;
    system_slide_ = control_slide_ = mode_slide_ = save_bar_slide_ = 0;
    transition_.reset();
    if (stop_all_audio) {
        audio_.stop_all();
        engine_.reset_audio();
    } else {
        audio_.stop("voice", 0);
        audio_.stop("sysvoice", 0);
        audio_.stop("bgm2", 0);
    }
    engine_.scene().reset();
    parfait_fx_views_.clear();
    pf_staff_cursor_ = 600;
    stand_views_.clear();
    layer_views_.clear();
    dying_layers_.clear();
    dying_stands_.clear();
    ghosts_.clear();
    choices_.clear();
    closing_choices_.clear();
    screen_ = make_parfait_title_screen(*this);
}

void Game::start_parfait_scenario(const std::string& bin_file) {
    choice_points_.clear();
    auto_ = skip_ = false;
    playing_extra_ = false;
    screen_.reset();
    closing_screens_.clear();
    engine_.scene().reset();
    parfait_fx_views_.clear();
    pf_staff_cursor_ = 600;
    engine_.vm().reset_state();
    start_script(bin_file, 0);
}

} // namespace nexas
