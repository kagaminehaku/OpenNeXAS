#include "game/game_internal.h"
#include "ui/own_ui.h"
#include <array>
#include <cstdio>

namespace nexas {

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
    if (const int copies = view && !drawing_blur_ ? static_cast<int>(view->blur_copies.at(now_)) : 0; copies > 0) {
        // Dive2 0x5ebcfe: copy k of n, strength b - (k - 1) b / n, moved by k x distance / n along the pattern's directions.
        const int b = static_cast<int>(view->blur_strength.at(now_)), distance = static_cast<int>(view->blur_distance.at(now_));
        const int pattern = layer.blur.pattern;
        if (b != 0 && distance != 0 && pattern >= 0 && pattern <= 4) {
            drawing_blur_ = true;
            draw_layer(list, layer, x, y, opacity, angle, scale_x, scale_y, hovered, around_center, view, yaw, pitch);
            for (int k = 1; k <= copies; ++k)
                for (const int(&d)[2] : kBlurPatterns[pattern]) {
                    if (d[0] == -999) break;
                    draw_layer(list, layer, x - distance * k / copies * d[0], y - distance * k / copies * d[1],
                               opacity * (b - (k - 1) * b / copies) / 256, angle, scale_x, scale_y, hovered, around_center, view, yaw, pitch);
                }
            drawing_blur_ = false;
            return;
        }
    }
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
    if (!layer.text.empty() && !engine_.load_font(layer.text_font)) {
        draw_text(list, layer.text, object_text_style(layer), x, y, opacity, DrawWorld);
        return;
    }
    auto pieces = engine_.pieces(layer);
    size_t first = list.items.size();
    // Scale and rotation pivot: the layer's position, or for image layers its centre (0x082;
    // by default the middle of the picture, as the exe's sprites).
    // Aozora .ani sprites (CSprite 0x435000): pivot is the frame origin (ox, oy), already at (0, 0).
    double cx = 0, cy = 0;
    if (around_center && !pieces.empty() && !(profile().has_aozora_scene() && layer.is_spm())) {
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
    // The lines that jump (0x5100xx: rand % 100 <= rate, then rand % (2 x value) - value).
    const int noise = view && flat ? static_cast<int>(view->noise.at(now_)) : 0;
    const int noise_rate = noise > 0 ? static_cast<int>(view->noise_rate.at(now_)) : 0;
    uint32_t noise_seed = static_cast<uint32_t>(now_ * 60 / 1000) * 0x9e3779b1u + static_cast<uint32_t>(static_cast<int>(y) * 31 + static_cast<int>(x));
    auto jump = [&]() { return noise > 0 ? noise_jump(noise_seed, noise, noise_rate) : 0; };
    if ((amp_a > 0 || amp_b > 0 || noise > 0) && !pieces.empty()) {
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
        // EXE A-1 0x4bf5d0 -> 0x4eaee0 (1721) -> 0x596670 -> CSurface +0xc0 (0x5a80b0):
        // ラスタータイプ == 1 cuts the sprite into 1-px-wide vertical columns, shifting source X by wave B
        // and destination Y by wave A (widening height by amp_a on top/bottom when height == ScreenHeight).
        if (view && view->layer.wave.raster_type == 1) {
            int dst_left = static_cast<int>(std::floor(dl)), dst_right = static_cast<int>(std::ceil(dr));
            int dst_w = std::max(1, dst_right - dst_left);
            double src_w = sr - sl, dst_h = db - dt;
            double margin = static_cast<int>(std::lround(dst_h)) == ScreenHeight ? amp_a : 0;
            double kh = dst_h > 0 ? (dst_h + 2 * margin) / dst_h : 1;
            for (int col = dst_left - amp_b; col < dst_right + amp_b; ++col) {
                int src = static_cast<int>(std::floor(sl + (col - dst_left) * src_w / dst_w));
                if (amp_b > 0)
                    src -= (T.cos[(view->b_phase + 8 * view->layer.wave.b_freq * col) & 0xffff] * amp_b + 0x200) >> 10;
                if (src < sl || src >= sr) continue;
                int dy = amp_a > 0 ? (T.cos[(view->a_phase + 8 * view->layer.wave.a_freq * col) & 0xffff] * amp_a + 0x200) >> 10 : 0;
                dy -= jump();
                for (const auto& p : pieces) {
                    if (src < p.dx || src >= p.dx + p.dw || p.dw <= 0) continue;
                    double ps = p.sw / p.dw;
                    double pt = to_dst_y(p.dy), pb = to_dst_y(p.dy + p.dh);
                    DrawItem& item = list.add(DrawKind::Sprite);
                    item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file,
                                            p.patch.archive, p.patch.file, p.patch_x, p.patch_y});
                    item.flags = DrawWorld;
                    item.sx = static_cast<float>(p.sx + static_cast<int>((src - p.dx) * ps));
                    item.sy = static_cast<float>(p.sy);
                    item.sw = static_cast<float>(std::max(1, static_cast<int>(ps)));
                    item.sh = static_cast<float>(p.sh);
                    item.x = static_cast<float>(col);
                    item.y = static_cast<float>(dt + (pt - dt) * kh - dy - margin);
                    item.w = 1;
                    item.h = static_cast<float>((pb - pt) * kh);
                    item.opacity = static_cast<float>(opacity);
                    item.aux = layer.blit == 0 ? 1 : layer.blit;
                }
            }
            return;
        }
        int dst_top = static_cast<int>(std::floor(dt)), dst_bottom = static_cast<int>(std::ceil(db));
        int dst_h = std::max(1, dst_bottom - dst_top);
        double src_h = sb - st, dst_w = dr - dl;
        // Majikoi widens by amp on each side only when sprite width == ScreenWidth (0x473c35).
        // Aozora (CScriptObject_004286c0:1318) always widens by min(amp, w/2 - 1) on each side.
        double margin = profile().has_aozora_scene()
                            ? static_cast<double>(std::max(0, std::min(amp_a, static_cast<int>(dst_w) / 2 - 1)))
                            : (static_cast<int>(std::lround(dst_w)) == ScreenWidth ? amp_a : 0);
        double kw = dst_w > 0 ? (dst_w + 2 * margin) / dst_w : 1;
        for (int row = dst_top - amp_b; row < dst_bottom + amp_b; ++row) {
            int src = static_cast<int>(std::floor(st + (row - dst_top) * src_h / dst_h));
            if (amp_b > 0)
                src -= (T.cos[(view->b_phase + 8 * view->layer.wave.b_freq * row) & 0xffff] * amp_b + 0x200) >> 10;
            if (src < st || src >= sb) continue;
            int dx = amp_a > 0 ? (T.cos[(view->a_phase + 8 * view->layer.wave.a_freq * row) & 0xffff] * amp_a + 0x200) >> 10 : 0;
            dx -= jump();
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

void Game::follow_blur(LayerView& view, const SpriteBlur& b) {
    auto go = [&](Tween& t, double target) {
        if (t.to == target) return;
        if (fast() || b.ms <= 0) t.set(target);
        else t.go(target, now_, b.ms, b.easing);
    };
    go(view.blur_strength, b.strength);
    go(view.blur_distance, b.distance);
    go(view.blur_copies, b.copies);
}

void Game::follow_wave(LayerView& view, const SpriteWave& w) {
    auto go = [&](Tween& t, double target, int ms, int easing) {
        if (t.to == target) return;
        if (fast() || ms <= 0) t.set(target);
        else t.go(target, now_, ms, easing);
    };
    go(view.noise, w.noise, w.noise_ms, w.noise_easing);
    go(view.noise_rate, w.noise_rate, w.noise_ms, w.noise_easing);
    if (profile().has_aozora_scene()) {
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

// 0x139 / Majikoi A 0x149 (see Afterimage): the frame count goes up each frame; at the interval it
// restarts and, while p is above 0 (and not skipping, [0x57ee49]), a copy is left behind.
void Game::step_afterimages(int slot, LayerView& v, bool is_stand) {
    if (v.after_frame < 0 || v.after.interval <= 0) return;
    for (int64_t frame = now_ * 60 / 1000; v.after_frame < frame; ++v.after_frame) {
        if (++v.after_count < v.after.interval) continue;
        v.after_count = 0;
        int64_t t = v.after_frame * 1000 / 60;
        double p = v.after_p.at(t);
        if (p <= 0 || fast()) continue;
        if (is_stand) {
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
        } else {
            // EXE A-1 0x4f33d0 (1315..1450): layer clone at current frame/position/angle/scale with flags | 0x20,
            // order = parent_order + after.order - 1, fading p -> 0 and scaling cur_scale -> cur_scale * (q,r)/256.
            ImageLayer clone = animated(v);
            clone.blit = v.after.blit;
            clone.wave = {};
            double gx = v.x.at(t) + v.moved_x / 256.0;
            double gy = v.y.at(t) + v.moved_y / 256.0;
            double ga = v.angle_at(t) + v.turned * 360.0 / 65536.0;
            bool breathing = v.layer.scale_pulse_x.period_ms > 0;
            double sx0 = v.scale_x.at(t) * (breathing ? v.layer.scale_pulse_x.at(t - v.scale_pulse_start) : 1.0);
            double sy0 = v.scale_y.at(t) * (breathing ? v.layer.scale_pulse_y.at(t - v.scale_pulse_start) : 1.0);
            Ghost g{std::move(clone), gx, gy, ga, {}};
            g.z = layer_z(slot, v.layer.sort_flags() | 0x20) + v.after.order - 1;
            int life = std::max(1, v.after.life) * 1000 / 60;
            g.opacity.set(p / 256.0);
            g.opacity.go(0, t, life, v.after.life_easing);
            g.scale_x.set(sx0);
            g.scale_x.go(sx0 * v.after_q.at(t) / 256.0, t, life, v.after.life_easing);
            g.scale_y.set(sy0);
            g.scale_y.go(sy0 * v.after_r.at(t) / 256.0, t, life, v.after.life_easing);
            g.around_center = true;
            ghosts_.push_back(std::move(g));
        }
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

// 0x066: what a sprite has put on the list from `first` on is cut to its rectangle of the screen.
void Game::cut_to_clip(DrawList& list, size_t first, const LayerView& v) const {
    const int l = static_cast<int>(v.clip[0].at(now_)), t = static_cast<int>(v.clip[1].at(now_));
    const int r = static_cast<int>(v.clip[2].at(now_)), b = static_cast<int>(v.clip[3].at(now_));
    if (l == 0 && t == 0 && r == 0 && b == 0) return;
    if (r <= l || b <= t) {
        list.items.resize(first);
        return;
    }
    for (size_t i = first; i < list.items.size(); ++i) {
        DrawItem& it = list.items[i];
        it.clip_x = static_cast<float>(l), it.clip_y = static_cast<float>(t);
        it.clip_w = static_cast<float>(r - l), it.clip_h = static_cast<float>(b - t);
    }
}

// A line of text the script shows as an object (Parfait Remake 0x140): its font's file name ends in the letters' size.
TextStyle Game::object_text_style(const ImageLayer& layer) const {
    TextStyle s;
    int w = 0, h = 0;
    const size_t at = layer.text_font.rfind('_');
    if (at == std::string::npos || std::sscanf(layer.text_font.c_str() + at, "_%dx%d", &w, &h) != 2 || w <= 0 || h <= 0) w = h = 32;
    s.font_size = h;
    s.char_width = w;
    s.row_pitch = h;
    s.max_row_width = ScreenWidth;
    s.top = s.bottom = 0xFF000000u | layer.fill_color;
    s.gradient = false;
    s.outline = 0;
    s.bold = false;
    return s;
}

// 0x4774a0: the cycle starts at the phase whose angle is nearest the one shown now.
void Game::start_angle_cycle(LayerView& v, const Pulse& cycle) {
    double angle = v.angle_at(now_), best_diff = 1e18;
    int frames = std::max(1, (cycle.period_ms * 60 + 500) / 1000), best = 0;
    for (int c = 0; c < frames; ++c) {
        double d = std::abs(cycle.at((static_cast<int64_t>(c) * 1000 + 59) / 60) - angle);
        if (d < best_diff) { best_diff = d; best = c; }
    }
    v.angle.set(angle);
    v.angle_pulse = cycle;
    v.angle_cycle = true;
    v.angle_cycle_start = now_ - (static_cast<int64_t>(best) * 1000 + 59) / 60;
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
            if (q.kind == QueuedSpriteAction::Kind::Rotate && v.angle_cycle) { // from where the 0x057 is
                v.angle.set(v.angle_at(now_));
                v.angle_cycle = false;
            }
            if (q.kind == QueuedSpriteAction::Kind::Turn && v.swing) { // from where the 0x130 is
                double yaw = v.yaw_at(now_), pitch = v.pitch_at(now_);
                v.swing = false;
                v.yaw.set(yaw);
                v.pitch.set(pitch);
            }
            if (q.kind == QueuedSpriteAction::Kind::Rotate && (v.turned != 0 || v.spin.to != 0 || !v.spin.done(now_))) {
                // EXE A-1 0x4e99e0 / S 0x58a310: RotateLayer zeroes spin (+0xe80) and transitions +0xd9c from current angle.
                v.angle.set(v.angle.at(now_) + v.turned * 360.0 / 65536.0);
                v.turned = 0;
                v.spin.set(0);
                v.layer.spin_rate = v.layer.spin_ms = v.layer.spin_easing = 0;
            }
            if (flush || fast() || q.ms <= 0) {
                t1->set(q.a);
                if (t2) t2->set(q.b);
            } else {
                t1->go(q.a, now_, q.ms, q.easing);
                if (t2) t2->go(q.b, now_, q.ms, q.easing);
            }
            v.queue.pop_front();
        } else if (q.kind == QueuedSpriteAction::Kind::RotateCycle) {
            start_angle_cycle(v, q.pulse); // type 0x11 (0x475170): waits for nothing
            v.queue.pop_front();
        } else if (q.kind == QueuedSpriteAction::Kind::Spin) {
            // Type 0x10 (EXE A-1 0x4ecba0 / 0x4eda40 -> 0x4ebce0): waits for spin counter (+0xe80) alone.
            if (wait_ok && !v.spin.done(now_)) break;
            v.layer.spin_rate = static_cast<int>(q.a);
            v.layer.spin_ms = q.ms;
            v.layer.spin_easing = q.easing;
            if (flush || fast() || q.ms <= 0) v.spin.set(q.a);
            else v.spin.go(q.a, now_, q.ms, q.easing);
            v.queue.pop_front();
        } else if (q.kind == QueuedSpriteAction::Kind::Afterimage) {
            // Type 0x1b (EXE A-1 0x4ed160 / 0x4eda40 -> 0x4e9130): waits for afterimage counter (+0x1eb0).
            if (wait_ok && !v.after_p.done(now_)) break;
            const Afterimage& a = q.after;
            v.layer.after = a;
            v.after = a;
            int ams = (flush || fast()) ? 0 : q.ms;
            for (auto [tw, to] : {std::pair<Tween*, int>{&v.after_p, a.p}, {&v.after_q, a.q}, {&v.after_r, a.r}}) {
                double from = tw->at(now_);
                tw->set(from);
                if (ams > 0) tw->go(to, now_, ams, q.easing);
                else tw->set(to);
            }
            if (v.after_frame < 0) v.after_frame = now_ * 60 / 1000;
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
        } else if (q.kind == QueuedSpriteAction::Kind::Clip) { // 0x478660 / 0x479390
            if (wait_ok && !v.clip[0].done(now_)) break;
            for (int k = 0; k < 4; ++k) {
                if (flush || fast() || q.ms <= 0) v.clip[k].set(q.clip[k]);
                else v.clip[k].go(q.clip[k], now_, q.ms, q.easing);
            }
            v.queue.pop_front();
        } else if (q.kind == QueuedSpriteAction::Kind::Remove) {
            // Action 0x37 comes up once everything before it has run.
            bool busy = !v.opacity.done(now_) || !v.x.done(now_) || !v.y.done(now_) || !v.scale_x.done(now_) ||
                        !v.scale_y.done(now_) || !v.angle.done(now_) || !v.yaw.done(now_) || !v.pitch.done(now_) ||
                        !v.spin.done(now_) || !v.after_p.done(now_) || !v.clip[0].done(now_);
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
    int se_step = engine_.is_open() ? profile().rules.se_duck_step : 1;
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
    if (profile().has_aozora_scene() && l.is_spm()) l.ani_ticks = v.anim_ticks;
    if (l.is_nmv()) {
        if (const NmvFile* nmv = engine_.load_nmv(l.file)) {
            int64_t elapsed = v.nmv_start >= 0 ? std::max<int64_t>(0, now_ - v.nmv_start) : 0;
            // EXE 0x4ff020: (flags & 0x400) == 0 -> looping, != 0 -> one-shot.
            int f = nmv->frame_at(elapsed, (l.flags & 0x400) == 0);
            if (f >= 0) l.frame = f;
        }
        return l;
    }
    // Majikoi, Majikoi S & Majikoi A (EXE A-1 0x4bbf10 / 0x4f473e): CScriptObject steps .spm anims.
    if (!profile().is_majikoi_family() || !l.is_spm()) return l;
    const SpmFile* spm = const_cast<Engine&>(engine_).load_spm(l.file);
    if (!spm || l.frame < 0 || l.frame >= static_cast<int>(spm->animations.size())) return l;
    const SpmAnimation& anim = spm->animations[l.frame];
    int f = l.step >= 0 && l.step < static_cast<int>(anim.steps.size()) ? anim.steps[l.step].frame
                                                                       : anim.frame_at(v.anim_ticks, (l.flags & 0x400) == 0);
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
    if (profile().has_aozora_scene()) return false; // Aozora CObjectManager::Draw 0x426090: all CScriptObjects in world pass
    return (flags & (0x80 | 0x02 | 0x40)) != 0;
}

void Game::draw_second_pass(DrawList& list, bool over_message) {
    // 0x47bf20:2330-2703: group 0x08 (flag 0x40 + CSpeedLine/CRadialLine) draws before the message window
    // (and is included in save thumbnails, param_4==0); groups 0x10 (flag 0x02) and 0x20 (flag 0x80) draw
    // after the message window (excluded from thumbnails).
    struct SecondEntry {
        int64_t z;
        const LayerView* view;
        const Ghost* ghost;
    };
    std::vector<SecondEntry> order;
    auto want = [&](int sf) {
        if (!second_pass(sf)) return false;
        bool is_g08 = !(sf & (0x80 | 0x02)) && (sf & 0x40);
        return over_message ? !is_g08 : is_g08;
    };
    for (const auto& g : ghosts_)
        if (want(g.layer.sort_flags())) order.push_back({g.z, nullptr, &g});
    for (const auto& [id, v] : dying_layers_)
        if (want(v.layer.sort_flags())) order.push_back({layer_z(id, v.layer.sort_flags()), &v, nullptr});
    for (const auto& [id, v] : layer_views_)
        if (want(v.layer.sort_flags())) order.push_back({layer_z(id, v.layer.sort_flags()), &v, nullptr});
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.z < b.z; });
    size_t start_idx = list.items.size();
    double scx = view_.dx.at(now_), scy = view_.dy.at(now_);
    for (const auto& e : order) {
        if (e.ghost) {
            const Ghost& g = *e.ghost;
            int sf = g.layer.sort_flags();
            bool g10 = !(sf & 0x80) && (sf & 0x02);
            bool g08 = !(sf & (0x80 | 0x02)) && (sf & 0x40);
            bool allow_shake = !(sf & 0x10);
            bool allow_scroll = g08 && allow_shake && !(sf & 0x08);
            double ex = !allow_shake ? 0 : (g10 ? exe_shake_.win_x : g08 ? exe_shake_.world_x : 0);
            double ey = !allow_shake ? 0 : (g10 ? exe_shake_.win_y : g08 ? exe_shake_.world_y : 0);
            draw_layer(list, g.layer, g.x + g.slide_x.at(now_) + ex + (allow_scroll ? scx : 0),
                       g.y + g.slide_y.at(now_) + ey + (allow_scroll ? scy : 0), g.opacity.at(now_), g.angle,
                       g.around_center ? g.scale_x.at(now_) : 1, g.around_center ? g.scale_y.at(now_) : 1, false,
                       g.around_center);
            continue;
        }
        const LayerView& v = *e.view;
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
        const size_t from = list.items.size();
        draw_layer(list, animated(v), v.x.at(now_) + sx + v.moved_x / 256, v.y.at(now_) + sy + v.moved_y / 256, opacity,
                   v.angle_at(now_) + v.turned * 360.0 / 65536.0, zx, zy, false, true, &v, v.yaw.at(now_), v.pitch.at(now_));
        cut_to_clip(list, from, v);
    }
    if (!over_message) {
        draw_speed(list);  // group 0x08, order 0x1925a (0x4860b0)
        draw_radial(list); // group 0x08, order 0x1925b (0x484ad0)
        // Emitters whose sprites are screen-fixed (flag 0x10, as 0x02f / 0x030 map it), after the layers.
        if (engine_.is_open() && !profile().has_aozora_scene())
            for (const auto& [id, set] : engine_.scene().particle_sets) {
                // EXE A-1 0x4fdca0 (1641..1654): CScriptObjectGroup uses standard draw-group flags directly.
                int fl = profile().is_majikoi_family() ? set.flags : (set.flags | ((set.flags & 0x10) ? 0x40 : 0));
                if (want(fl)) draw_particles(list, id);
            }
    } else {
        // Groups 0x10 / 0x20 are excluded from save thumbnails (0x47bf20:2112-2328).
        for (size_t i = start_idx; i < list.items.size(); ++i) list.items[i].flags &= ~DrawWorld;
    }
}

int64_t Game::layer_z(int id, int flags) const {
    if (profile().has_aozora_scene()) {
        // Aozora.exe CScriptObject::Init (0x42856d): ONLY bit 0x02 lifts layer to list 4 (in front of CStand);
        // without bit 0x02 it sits in list 2 (behind CStand), sorted by id. Flag 0x01 is opaque blit only.
        return (flags & 0x02) ? (id + 0x18a8a) : (id + 2);
    }
    // 0x47fbc0: the first flag found of 0x80, 0x02, 0x40, 0x01 (sprite +0x9c = the layer number)
    if (id % kPlaneStep == kPlaneBackground && id >= kPlaneStep) return id - kPlaneBackground + 1; // a plane's background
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
    double px = 0, py = 0; // where the plane lies
    if (auto it = plane_views_.find(0); it != plane_views_.end()) px = it->second.x.at(now_), py = it->second.y.at(now_);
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
    if (profile().has_aozora_scene() && engine_.is_open() && !engine_.scene().bg_overlays.empty()) {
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
    if (profile().has_aozora_scene() && background_ && background_->spot_bits != 0) {
        int bits = background_->spot_bits;
        const char* spot_name = (bits & 0xc0000) ? "SpotB.png" : (bits & 0x300000) ? "SpotW.png" : "Cinema.png";
        AssetRef ref = engine_.find(spot_name, {"Visual", "System"});
        if (ref.valid()) {
            double op = (bits & 0x540000) ? 1.0 : 0.5;
            draw_texture(list, {ref.archive, ref.file, false, ImageEffect{}}, 0, 0, bg_w, bg_h, op, DrawWorld);
        }
    }
    if (profile().has_aozora_scene() && background_ &&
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
    // The background may take part in the scroll by some percent only, as something far away.
    const double far_dx = background_ ? dx * background_->scroll_x / 100.0 : dx, far_dy = background_ ? dy * background_->scroll_y / 100.0 : dy;
    // 0x0b0 zooms the background sprite alone, about a point of the picture (Material Brave 0x644c3f..0x644cdc); in
    // BALDR SKY that point is counted from where the picture lies (Dive1 0x603978..0x603a68).
    const bool from_place = background_ && profile().is_baldr_sky();
    const double pivot_x = view_.bg_cx + (from_place ? background_->origin_x + far_dx : 0), pivot_y = view_.bg_cy + (from_place ? background_->origin_y + far_dy : 0);
    double bzx = view_.bg_zoom_x.at(now_), bzy = view_.bg_zoom_y.at(now_);
    if (bzx != 1 || bzy != 1)
        for (size_t i = first; i < list.items.size(); ++i) {
            DrawItem& it = list.items[i];
            it.x = static_cast<float>(pivot_x + (it.x - pivot_x) * bzx);
            it.y = static_cast<float>(pivot_y + (it.y - pivot_y) * bzy);
            it.w = static_cast<float>(it.w * bzx);
            it.h = static_cast<float>(it.h * bzy);
        }
    {
        double x = view_.bg_x.at(now_), y = view_.bg_y.at(now_);
        // Visual.dat's point of the picture is at the top left of the screen (Dive1 0x5c58e6..0x5c58fd).
        if (background_) x -= background_->origin_x, y -= background_->origin_y;
        if (x != 0 || y != 0) shift_items(first, x, y);
    }
    // 0x47e760: world scroll and shake apply per-object in the first pass, BEFORE zoom, 3D turn,
    // darken/white/mul/add, curtain and post-processing (0x47bf20:1747-1922).
    shift_items(first, far_dx + px + wx, far_dy + py + wy);
    // And in the zoom of the screen, which comes below (0x603ad5..0x603af1): zoom = 1 + (zoom - 1) x percent.
    if (background_ && background_->zoom_part != 100 && !transition_) {
        const double zx = view_.zoom_x.at(now_), zy = view_.zoom_y.at(now_), part = background_->zoom_part / 100.0;
        const double x0 = view_.cx.at(now_), y0 = view_.cy.at(now_);
        if (zx > 0 && zy > 0 && (zx != 1 || zy != 1)) {
            const double kx = (1 + (zx - 1) * part) / zx, ky = (1 + (zy - 1) * part) / zy;
            for (size_t i = first; i < list.items.size(); ++i) {
                DrawItem& it = list.items[i];
                it.x = static_cast<float>(x0 + (it.x - x0) * kx);
                it.y = static_cast<float>(y0 + (it.y - y0) * ky);
                it.w = static_cast<float>(it.w * kx);
                it.h = static_cast<float>(it.h * ky);
            }
        }
    }

    if (!background_ || !background_->image.valid()) {
        const size_t ground = list.items.size();
        draw_battle(list);
        shift_items(ground, dx + px + wx, dy + py + wy);
        draw_net(list);
    }

    // Stands, the fading ghosts of replaced / removed stands and image layers in the exe's draw
    // order; equal orders keep this order (a ghost over the stand that replaced it).
    struct Entry {
        int64_t z;
        int kind; // 0 stand, 1 ghost, 2 layer, 3 / 4 removed layer / stand finishing its queue (0x04e / 0x126)
        int key;
    };
    std::vector<Entry> order;
    for (const auto& [slot, v] : stand_views_) order.push_back({stand_z(slot, v.layer.depth, v.layer.spawn_order), 0, slot});
    for (size_t i = 0; i < ghosts_.size(); ++i)
        if (!second_pass(ghosts_[i].layer.sort_flags())) order.push_back({ghosts_[i].z, 1, static_cast<int>(i)});
    for (size_t i = 0; i < dying_stands_.size(); ++i)
        order.push_back({stand_z(dying_stands_[i].first, dying_stands_[i].second.layer.depth, dying_stands_[i].second.layer.spawn_order), 4, static_cast<int>(i)});
    bool aozora = profile().has_aozora_scene();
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
            int fl = (aozora || profile().is_majikoi_family()) ? set.flags : (set.flags | ((set.flags & 0x10) ? 0x40 : 0));
            if (!second_pass(fl) && !skip_aozora_layer(set.flags)) order.push_back({layer_z(id, fl), 5, id});
        }
    std::stable_sort(order.begin(), order.end(), [](const Entry& a, const Entry& b) { return a.z < b.z; });
    auto draw_world_entry = [&](const Entry& e) {
        size_t obj_first = list.items.size();
        if (e.kind == 5) {
            draw_particles(list, e.key);
            auto it = engine_.scene().particle_sets.find(e.key);
            int pf = it != engine_.scene().particle_sets.end() ? it->second.flags : 0;
            if (aozora) {
                bool no_scroll = (pf & 0x10) != 0;
                shift_items(obj_first, (no_scroll ? 0.0 : dx) + wx, (no_scroll ? 0.0 : dy) + wy);
            } else {
                const bool follows = !(pf & 0x800);
                shift_items(obj_first, ((pf & 0x08) ? 0.0 : dx) + ((pf & 0x10) ? 0.0 : wx) + (follows ? px : 0.0),
                            ((pf & 0x08) ? 0.0 : dy) + ((pf & 0x10) ? 0.0 : wy) + (follows ? py : 0.0));
            }
            return;
        }
        if (e.kind == 1) {
            const Ghost& g = ghosts_[e.key];
            draw_layer(list, g.layer, g.x + g.slide_x.at(now_), g.y + g.slide_y.at(now_), g.opacity.at(now_), g.angle, g.around_center ? g.scale_x.at(now_) : 1,
                       g.around_center ? g.scale_y.at(now_) : 1, false, g.around_center);
            shift_items(obj_first, dx + px + wx, dy + py + wy);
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
            draw_layer(list, v.layer, v.x.at(now_) + sx, v.y.at(now_) + sy, opacity, v.angle_at(now_), v.scale_x.at(now_), v.scale_y.at(now_), false,
                       false, &v, v.yaw_at(now_), v.pitch_at(now_));
            shift_items(obj_first, dx + px + wx, dy + py + wy);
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
                       v.angle_at(now_) + v.turned * 360.0 / 65536.0, zx, zy, false, true, &v, v.yaw.at(now_), v.pitch.at(now_));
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
                if (!(v.layer.flags & 0x800)) ox += px, oy += py; // 0x61d46a of Parfait Remake
            }
            shift_items(obj_first, ox, oy);
            cut_to_clip(list, obj_first, v);
        }
    };
    // Parfait Remake's planes lie over the first in the order of their numbers. A layer with flag 0x2000 on one of them is
    // the shape the plane is cut to.
    int plane = 0;
    bool masked = false, shown = true;
    auto end_mask = [&] {
        if (masked) list.add(DrawKind::MaskEnd).flags = DrawWorld;
        masked = false;
    };
    auto enter_plane = [&](int number) {
        end_mask();
        plane = number;
        const auto state = engine_.scene().planes.find(number);
        shown = state != engine_.scene().planes.end() && !state->second.hidden;
        const PlaneView view = plane_views_.count(number) ? plane_views_[number] : PlaneView{};
        dx = view.dx.at(now_), dy = view.dy.at(now_), px = view.x.at(now_), py = view.y.at(now_);
        for (const Entry& e : order) {
            if (!shown || masked || e.kind != 2 || e.key / kPlaneStep != number || !(layer_views_.at(e.key).layer.flags & 0x2000)) continue;
            const size_t at = list.items.size();
            draw_world_entry(e);
            shown = list.items.size() > at; // faded out: nothing shows through
            if (!shown) break;
            list.items.resize(at + 1);
            list.items[at].kind = static_cast<int32_t>(DrawKind::MaskBegin);
            masked = true;
            DrawItem& black = list.add(DrawKind::Fill); // where nothing is on the plane (0x629a80)
            black.flags = DrawWorld;
            black.w = static_cast<float>(ScreenWidth), black.h = static_cast<float>(ScreenHeight);
            black.color = 0xFF000000;
        }
    };
    for (const Entry& e : order) {
        const int number = e.z < kPlaneStep ? 0 : static_cast<int>(e.z / kPlaneStep);
        if (number != plane) enter_plane(number);
        if (!shown || (number != 0 && e.kind == 2 && (layer_views_.at(e.key).layer.flags & 0x2000))) continue;
        draw_world_entry(e);
    }
    end_mask();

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
            if (it.clip_w > 0) {
                it.clip_x = static_cast<float>(cx + (it.clip_x - cx) * kx);
                it.clip_y = static_cast<float>(cy + (it.clip_y - cy) * ky);
                it.clip_w = static_cast<float>(it.clip_w * kx);
                it.clip_h = static_cast<float>(it.clip_h * ky);
            }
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
    if (!profile().is_majikoi_family()) {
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
    if (own_ui_ && !transition_) own_ui_->draw_objects(list);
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

    // 0x0fc / 0x0f6 / 0x0f8 / 0x102 / 0x106: the picture so far drawn again with shifted copies (0x47cf3f), swaying
    // rows (0x47d3ff → surface +0xa0, 0x510260), trail feedback (0x47d728) and the mosaic
    // downscale (Dive1 0x5c98f1), via screen_blend.
    bool blurred = view_.blur_pattern <= 4 && static_cast<int>(view_.blur_strength.at(now_)) != 0 &&
                   static_cast<int>(view_.blur_distance.at(now_)) != 0 && static_cast<int>(view_.blur_copies.at(now_)) > 0;
    bool trailed = !trail_off_for_skip() && static_cast<int>(view_.trail_alpha.at(now_)) < 256;
    bool mosaiced = static_cast<int>(view_.mosaic_level.at(now_)) > 0;
    if (!trailed) trail_frame_.clear();
    // The columns' waves and the lines that jump need the picture too.
    blurred = blurred || static_cast<int>(view_.col_wave.amp.at(now_)) > 0 || static_cast<int>(view_.col_vwave.amp.at(now_)) > 0 ||
              static_cast<int>(view_.row_noise.at(now_)) > 0 || static_cast<int>(view_.col_noise.at(now_)) > 0;
    if ((static_cast<int>(view_.wave_amp.at(now_)) > 0 || static_cast<int>(view_.vwave_amp.at(now_)) > 0 || blurred || trailed || mosaiced) &&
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

} // namespace nexas
