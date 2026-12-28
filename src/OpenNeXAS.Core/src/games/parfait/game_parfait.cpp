// Parfait (2005) only parts of Game: its effect objects, title and scenario start.
#include "game.h"
#include "opcodes.h"
#include "support_check.h"
#include "text.h"
#include "ui/own_ui.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <filesystem>
#include <fstream>

namespace nexas {

// Parfait (2005) 0x01c effect objects (Cast.ani, StaffTitle/StaffGiga.ani, Staff.ani,
// Ending01..06.bmp, green ribbon, Ending10.ani, TitleSnow.ani, YuiPiano.bmp; Parfait.exe 0x40be40..0x40ce20).
void Game::step_parfait_effects() {
    const auto& effects = engine_.scene().parfait_effects;
    // Detect newly created or replaced slots.
    for (const auto& [slot, fx] : effects) {
        auto it = parfait_fx_views_.find(slot);
        if (it != parfait_fx_views_.end() && it->second.fx.serial == fx.serial) continue;
        ParfaitEffectView v;
        v.fx = fx;
        int a0 = fx.args[0], a1 = fx.args[1], a2 = fx.args[2];
        if (fx.type == 3) {
            // Type 3 (CCast_InitEndingCredits_0040c5d0 / 0x40c7c0): per-glyph delay = i * 4, 16f decel (total 0x88 = 136).
            int count = 0;
            if (const SpmFile* cast = engine_.load_spm("Cast.ani");
                cast && a0 >= 0 && a0 < static_cast<int>(cast->animations.size())) {
                count = static_cast<int>(cast->animations[a0].steps.size());
            }
            v.glyphs.resize(count);
            for (int i = 0; i < count; ++i) {
                v.glyphs[i].delay = fast() ? 0 : i * 4;
                v.glyphs[i].state = fast() ? 2 : 0;
                v.glyphs[i].c = fast() ? 136 : 0;
                v.glyphs[i].step = fast() ? 0 : 16;
            }
            v.state = fast() ? 1 : 0;
            v.alpha = 256;
        } else if (fx.type == 5) {
            // Type 5 (vtable 0x4616dc, Init 0x40caf0): StaffTitle.ani (a3==0) / StaffGiga.ani (a3!=0),
            // 32-frame decelerating counter (step = 32..1, total = 0x210 = 528).
            v.x = a1 >= 0 ? a1 : 400.0;
            v.y = a2 >= 0 ? a2 : 300.0;
            v.decel_max = 0x210;
            v.decel_step = fast() ? 0 : 32;
            v.decel_c = fast() ? 0x210 : 0;
            v.state = fast() ? 1 : 0;
            v.alpha = fast() ? 256 : 0;
        } else if (fx.type == 6) {
            // Type 6 (vtable 0x461688, init 0x40ccb0): Staff.ani BGM-timed credit roll.
            bool has_other_type6 = false;
            for (const auto& [s2, v2] : parfait_fx_views_)
                if (v2.fx.type == 6 && v2.state != 2) { has_other_type6 = true; break; }
            if (!has_other_type6) {
                pf_staff_cursor_ = 600;
                if (pf_bgm_anchor_ms_ <= 0) pf_bgm_anchor_ms_ = std::max(0, audio_.position_ms("bgm"));
            }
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
            v.bgm_start_ms = pf_bgm_anchor_ms_; // 0x40cd79: shared CMain+0x48 BGM sync timestamp
            v.state = 1, v.alpha = 256;
        } else if (fx.type == 8) {
            // Type 8 (vtable 0x461634, Init 0x40be40): Ending01..06.bmp scroll (1/256 px), 16f fade from white (blit 0x20).
            if (a0 == 0 || a0 == 4) { v.x_fixed = 0; v.y_fixed = 0; v.vx_fixed = -0x40; v.vy_fixed = 0; }
            else if (a0 == 1 || a0 == 5) { v.x_fixed = 0; v.y_fixed = 0; v.vx_fixed = 0; v.vy_fixed = -0x40; }
            else if (a0 == 2) { v.x_fixed = -100 << 8; v.y_fixed = 0; v.vx_fixed = 0x40; v.vy_fixed = 0; }
            else if (a0 == 3) { v.x_fixed = 0; v.y_fixed = -100 << 8; v.vx_fixed = 0; v.vy_fixed = 0x40; }
            v.state = fast() ? 1 : 0;
            v.alpha = fast() ? 0 : 256; // State 0 whiteout decays 256 -> 0 by -16/frame
        } else if (fx.type == 9) {
            // Type 9 (vtable 0x4615e0, Init 0x40bff0): translucent dark green ribbon (0x004000, h=100), 16f decel (total 0x88 = 136).
            v.x = a1 >= 0 ? a1 : 400.0;
            v.y = a2 >= 0 ? a2 : 475.0;
            v.decel_max = 0x88;
            v.decel_step = fast() ? 0 : 16;
            v.decel_c = fast() ? 0x88 : 0;
            v.state = fast() ? 1 : 0;
            v.alpha = fast() ? 256 : 0;
        } else if (fx.type == 10) {
            // Type 10 (vtable 0x46158c, init 0x40c190): Ending10.ani anim a0, x = (a0&1)?200:0, y = 50.
            v.x = (a0 & 1) ? 0xc8 : 0.0;
            v.y = 0x32;
        } else if (fx.type == 11) {
            // Type 11 (vtable 0x461538, init 0x40c2c0 / 0x429640): 100 snow flakes fading in +4/f, spawning 1 every 5f.
            v.rng_seed = 0x13579bdfu ^ static_cast<uint32_t>(slot * 2654435761u);
            auto rnd = [&]() { v.rng_seed = v.rng_seed * 1103515245u + 12345u; return (v.rng_seed >> 16) & 0x7fffu; };
            v.flakes.reserve(160);
            for (int k = 0; k < 100; ++k) {
                int spd = static_cast<int>(rnd() % 0xc0) + 0x40;
                v.flakes.push_back({static_cast<double>(rnd() % 800), static_cast<double>(rnd() % 600), spd, fast() ? 256 : 0});
            }
            v.state = 1;
            v.alpha = 256;
        } else if (fx.type == 12) {
            // Type 12 (vtable 0x4614e4, init 0x40c4c0): YuiPiano.bmp scrolling vertically.
            v.y_fixed = (a0 == 0) ? 0xdc00 : 0x1400;
            v.vy_fixed = (a0 == 0) ? -0x80 : 0x80;
        }
        if (fast() && fx.type != 8) v.state = 1, v.alpha = 256;
        parfait_fx_views_[slot] = std::move(v);
    }
    // Any view whose slot was removed by 0x01d transitions to closing state.
    for (auto& [slot, v] : parfait_fx_views_) {
        if (!effects.count(slot) && v.state != 2) {
            v.state = 2;
            if (v.fx.type == 3) {
                // CCast::Close (0x40cac0): each glyph transitions to exit state 5 (16f decel 0..136).
                for (auto& g : v.glyphs) {
                    g.state = 5;
                    g.c = 0;
                    g.step = 16;
                }
            } else if (v.fx.type == 5) {
                v.decel_step = 32;
                v.decel_c = v.decel_max;
            } else if (v.fx.type == 8) {
                v.alpha = 256; // State 2 darken 256 -> 0 by -4/frame (for a0==3 || a0==5)
            } else if (v.fx.type == 9) {
                v.decel_step = 16;
                v.decel_c = v.decel_max;
            }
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
            // 0x40ce20: Type 6 erases immediately on 0x01d (no fade-out).
            if (v.state == 2) { it = parfait_fx_views_.erase(it); continue; }
            // CCast_Sub_0040cd90: y = start_y - (bgmPos - CMain+0x48) * DAT_00e99508 / 0x1de20
            int64_t dy = static_cast<int64_t>(bgm_pos - v.bgm_start_ms) * pf_staff_cursor_ / 0x1de20;
            v.y = static_cast<double>(v.start_y - dy);
            ++it;
            continue;
        }
        if (v.fx.type == 3) {
            // Type 3 (0x40c820): per-glyph delay (i*4) -> state 1 (16f decel 0..136) -> state 2 hold;
            // exit state 5 (16f decel 0..136) -> erase once all glyphs finish.
            bool all_done = true;
            for (auto& g : v.glyphs) {
                if (g.state == 0) {
                    if (fast() || g.delay <= 0) { g.state = 1; g.c = 0; g.step = 16; }
                    else --g.delay;
                    all_done = false;
                } else if (g.state == 1) {
                    if (fast()) { g.c = 136; g.step = 0; g.state = 2; }
                    else if (g.step > 0) { g.c += g.step--; if (g.step == 0) { g.c = 136; g.state = 2; } }
                    all_done = false;
                } else if (g.state == 5) {
                    if (fast()) { g.c = 136; g.step = 0; g.state = 6; }
                    else if (g.step > 0) { g.c += g.step--; if (g.step == 0) { g.c = 136; g.state = 6; } else all_done = false; }
                } else if (g.state != 6) {
                    all_done = false;
                }
            }
            if (v.state == 2 && (all_done || v.glyphs.empty())) { it = parfait_fx_views_.erase(it); continue; }
            ++it;
            continue;
        }
        if (v.fx.type == 5 || v.fx.type == 9) {
            // 0x410ce0: decelerating counter (type 5: 32f/0x210, type 9: 16f/0x88).
            if (v.state == 0) {
                if (fast()) { v.decel_c = v.decel_max; v.decel_step = 0; v.state = 1; }
                else if (v.decel_step > 0) {
                    v.decel_c += v.decel_step--;
                    if (v.decel_step == 0) { v.decel_c = v.decel_max; v.state = 1; }
                }
            } else if (v.state == 2) {
                if (fast()) { it = parfait_fx_views_.erase(it); continue; }
                if (v.decel_step > 0) v.decel_c -= v.decel_step--;
                else v.decel_c = 0;
                if (v.decel_c <= 0) { it = parfait_fx_views_.erase(it); continue; }
            }
            v.alpha = std::clamp(v.decel_c * 256 / std::max(1, v.decel_max), 0, 256);
            ++it;
            continue;
        }
        if (v.fx.type == 8) {
            // 0x40bf10 / 0x40bfc0: Ending01..06.bmp scrolling + whiteout-in (16f) + darken-out for a0==3||5 (64f).
            v.x_fixed += v.vx_fixed;
            v.y_fixed += v.vy_fixed;
            if (v.state == 0) {
                v.alpha = fast() ? 0 : std::max(0, v.alpha - 16);
                if (v.alpha <= 0) v.state = 1;
            } else if (v.state == 2) {
                int a0 = v.fx.args[0];
                if (fast() || (a0 != 3 && a0 != 5)) { it = parfait_fx_views_.erase(it); continue; }
                v.alpha = std::max(0, v.alpha - 4);
                if (v.alpha <= 0) { it = parfait_fx_views_.erase(it); continue; }
            }
            ++it;
            continue;
        }
        if (v.fx.type == 11) {
            // 0x40c3d0 / 0x4296e0: spawn 1 snowflake every 5 frames at (rand()%850, -8); drift (-speed>>2, speed*2)/256.
            if (v.state == 2) {
                v.alpha = fast() ? 0 : std::max(0, v.alpha - 4);
                if (v.alpha <= 0) { it = parfait_fx_views_.erase(it); continue; }
            } else if (++v.spawn_tick >= 5) {
                v.spawn_tick = 0;
                auto rnd = [&]() { v.rng_seed = v.rng_seed * 1103515245u + 12345u; return (v.rng_seed >> 16) & 0x7fffu; };
                if (v.flakes.size() < 200) {
                    int spd = static_cast<int>(rnd() % 0xc0) + 0x40;
                    v.flakes.push_back({static_cast<double>(rnd() % 850), -8.0, spd, 256});
                }
            }
            for (auto& f : v.flakes) {
                f.x -= (f.speed >> 2) / 256.0;
                f.y += (f.speed * 2) / 256.0;
                if (f.alpha < 256) f.alpha = std::min(256, f.alpha + 4);
            }
            v.flakes.erase(std::remove_if(v.flakes.begin(), v.flakes.end(),
                                          [](const ParfaitEffectView::Flake& f) { return f.y > 616.0 || f.x < -16.0; }),
                           v.flakes.end());
            ++it;
            continue;
        }
        // Standard +4 / -4 fade (CCast_Sub_0040c210 / 0x40c520: types 10, 12).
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
        ++it;
    }
}

void Game::draw_parfait_effects(DrawList& list) {
    if (parfait_fx_views_.empty()) return;
    auto scale_drawn = [&](size_t first, double ax, double ay, double sx, double sy) {
        for (size_t k = first; k < list.items.size(); ++k) {
            DrawItem& it = list.items[k];
            it.x = static_cast<float>(ax + (it.x - ax) * sx);
            it.y = static_cast<float>(ay + (it.y - ay) * sy);
            it.w = static_cast<float>(it.w * sx);
            it.h = static_cast<float>(it.h * sy);
        }
    };
    for (const auto& [slot, v] : parfait_fx_views_) {
        const auto& fx = v.fx;
        int a0 = fx.args[0], a1 = fx.args[1], a2 = fx.args[2], a3 = fx.args[3], a4 = fx.args[4];
        double op = std::clamp(v.alpha, 0, 256) / 256.0;
        switch (fx.type) {
        // Types 0 / 1 / 2 (vtables 0x46182c / 0x4617d8 / 0x461784) only preload assets; draw is `ret`.
        case 0: case 1: case 2:
            break;
        case 3: { // Cast.ani multi-glyph VA line (0x40c8f0): per-glyph delay i*4, 16f decel, X/Y stretch.
            const SpmFile* cast = engine_.load_spm("Cast.ani");
            if (!cast || a0 < 0 || a0 >= static_cast<int>(cast->animations.size())) break;
            const auto& anim = cast->animations[a0];
            int count = std::min(static_cast<int>(anim.steps.size()), static_cast<int>(v.glyphs.size()));
            if (count <= 0) break;
            int align = a1; // 0=right, 1=left, 2=center
            double cx = a2 >= 0 ? a2 : 400.0;
            double cy = a3 >= 0 ? a3 : 450.0;
            double step = (a4 == 1) ? 20.0 : 30.0;
            for (int i = 0; i < count; ++i) {
                const auto& g = v.glyphs[i];
                if (g.state == 0 || g.state == 6) continue;
                double p = std::clamp(g.c / 136.0, 0.0, 1.0);
                double dx = 0.0, sx = 1.0, sy = 1.0, ga = 1.0;
                if (g.state == 1) {
                    dx = p * 48.0 - 48.0;
                    if (align == 0) dx = -dx;
                    sx = 3.0 - 2.0 * p; // 0x300 - (t<<9)/0x88
                    sy = p;
                    ga = p;
                } else if (g.state == 5) {
                    dx = p * 48.0;
                    if (align == 0) dx = -dx;
                    sx = sy = ga = 1.0 - p;
                }
                if (ga <= 0.0 || sx <= 0.0 || sy <= 0.0) continue;
                double gx = cx;
                if (align == 0) gx = cx - (count - 1 - i) * step;
                else if (align == 1) gx = cx + i * step;
                else gx = cx - (count * step) * 0.5 + i * step;
                int fi = anim.steps[i].frame;
                size_t b1 = list.items.size();
                draw_spm(list, "Cast.ani", fi, gx + dx + 3.0, cy + 3.0, ga, 0x200);
                scale_drawn(b1, gx + dx + 3.0, cy + 3.0, sx, sy);
                size_t b2 = list.items.size();
                draw_spm(list, "Cast.ani", fi, gx + dx, cy, ga, 0x100);
                scale_drawn(b2, gx + dx, cy, sx, sy);
            }
            break;
        }
        case 5: { // StaffTitle.ani (a3==0) / StaffGiga.ani (a3!=0) (0x40caf0 / 0x40cb60): 32f decel (0x210).
            if (a0 < 0 || v.decel_c <= 0) break;
            const char* ani_file = (a3 == 0) ? "StaffTitle.ani" : "StaffGiga.ani";
            int fi = a0;
            if (const SpmAnimation* a = engine_.spm_animation(ani_file, 0);
                a && a0 < static_cast<int>(a->steps.size())) {
                fi = a->steps[a0].frame;
            }
            double frac = std::clamp(static_cast<double>(v.decel_c) / std::max(1, v.decel_max), 0.0, 1.0);
            double dy = 0.0;
            if (v.state == 0) {
                dy = 16.0 - frac * 16.0;
                if (v.y < 300.0) dy = -dy;
            }
            static const double sh[4][2] = {{-2, -2}, {-2, 2}, {2, -2}, {2, 2}};
            for (const auto& d : sh) draw_spm(list, ani_file, fi, v.x + d[0], v.y + dy + d[1], frac * 0.5, 0x200);
            draw_spm(list, ani_file, fi, v.x, v.y + dy, frac, 0x100);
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
        case 8: { // Ending01..06.bmp scrolling background (0x40bf60): state 0 blit 0x20, state 1 blit 0, state 2 blit 0x10.
            char bmp[32];
            snprintf(bmp, sizeof(bmp), "Ending%02d.bmp", a0 + 1);
            double bx = static_cast<double>(v.x_fixed >> 8);
            double by = static_cast<double>(v.y_fixed >> 8);
            if (v.state == 0) draw_asset(list, bmp, "", bx, by, std::clamp(v.alpha, 0, 256) / 256.0, 0x20);
            else if (v.state == 1) draw_asset(list, bmp, "", bx, by, 1.0, 0);
            else if (v.alpha > 0) draw_asset(list, bmp, "", bx, by, std::clamp(v.alpha, 0, 256) / 256.0, 0x10);
            break;
        }
        case 9: { // Dark green translucent ribbon 0x004000, h=100, + 64 gradient columns (0x40c020).
            if (v.decel_c <= 0) break;
            int t = v.decel_c, m = std::max(1, v.decel_max);
            double y_top = v.y - 50.0;
            int solid_a = std::clamp((t << 6) / m, 0, 255);
            uint32_t solid_col = (static_cast<uint32_t>(solid_a) << 24) | 0x004000u;
            if (a0 == 0) {
                double w = std::max(0.0, v.x * t / m);
                if (w > 0) fill(list, 0.0, y_top, w, 100.0, solid_col);
                for (int k = 0; k < 64; ++k) {
                    int ca = std::clamp(((64 - k) * t) / m, 0, 255);
                    if (ca > 0) fill(list, w + k, y_top, 1.0, 100.0, (static_cast<uint32_t>(ca) << 24) | 0x004000u);
                }
            } else {
                double w = std::max(0.0, (ScreenWidth - v.x) * t / m);
                double x0 = ScreenWidth - w;
                if (w > 0) fill(list, x0, y_top, w, 100.0, solid_col);
                for (int k = 0; k < 64; ++k) {
                    int ca = std::clamp(((64 - k) * t) / m, 0, 255);
                    if (ca > 0) fill(list, x0 - 1.0 - k, y_top, 1.0, 100.0, (static_cast<uint32_t>(ca) << 24) | 0x004000u);
                }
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
        case 11: { // TitleSnow.ani falling snow (0x429780): frame 0, scale speed/256, blit 0x80.
            if (op <= 0) break;
            for (const auto& f : v.flakes) {
                double fa = op * (std::clamp(f.alpha, 0, 256) / 256.0);
                if (fa <= 0.0) continue;
                double sc = f.speed / 256.0;
                size_t b = list.items.size();
                draw_spm(list, "TitleSnow.ani", 0, f.x, f.y, fa, 0x80);
                scale_drawn(b, f.x, f.y, sc, sc);
            }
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
    pf_bgm_anchor_ms_ = 0;
    stand_views_.clear();
    layer_views_.clear();
    dying_layers_.clear();
    dying_stands_.clear();
    ghosts_.clear();
    choices_.clear();
    closing_choices_.clear();
    if (own_ui_) {
        own_ui_->reset();
        if (own_ui_->title_from_script()) {
            screen_.reset();
            start_script(profile().boot_script, 1);
            return;
        }
        screen_ = own_ui_->title();
        return;
    }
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
    pf_bgm_anchor_ms_ = 0;
    engine_.vm().reset_state();
    start_script(bin_file, 0);
}

} // namespace nexas
