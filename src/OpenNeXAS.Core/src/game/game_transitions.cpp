#include "game/game_internal.h"
#include <array>
#include <cstdio>

namespace nexas {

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
        int bgc = white ? profile().rules.white_transition_fill : 0;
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
    case SceneState::TransitionTiles: {
        // Platinum 0x40c570: 8 x 6 tiles in any order, one more every other frame; each turns about its upright middle in 32
        // frames, faster at first, out of the dark (0x40c3a0). 128 frames in all.
        int order[48];
        for (int k = 0; k < 48; ++k) order[k] = k;
        uint32_t seed = 20011114;
        for (int k = 47; k > 0; --k) {
            seed = seed * 214013u + 2531011u;
            std::swap(order[k], order[(seed >> 16 & 0x7fff) % static_cast<uint32_t>(k + 1)]);
        }
        int open[48];
        for (int k = 0; k < 48; ++k) {
            const int t = std::clamp(cut / 2 - 2 * order[k], 0, 32), v = (t * 32 - t * (t - 1) / 2) * 256 / 528;
            open[k] = mode == 0 ? v : 256 - v;
        }
        for (int i = 0; i < n; ++i) {
            const int x = i % w, y = i / w, tile = std::min(y / 80, 5) * 8 + std::min(x / 80, 7), v = open[tile];
            const int dx = x % 80 - 40, from = v > 0 ? dx * 256 / v : 99;
            if (from < -40 || from >= 40) { put(i, 0, 0, 0); continue; }
            const uint8_t* s = pic + static_cast<size_t>(i + from - dx) * 4;
            put(i, blit_black(s[0], v), blit_black(s[1], v), blit_black(s[2], v));
        }
        break;
    }
    case SceneState::TransitionCells: {
        // BALDR FORCE. dir 0 (0x476950): lozenges 20 px apart, one column more each frame and every other row two later, each
        // over 16 frames; 50 in all. dir 1 (0x476fe0): hexagons of 80 px, each after up to 7 frames, over 8; 16 in all.
        const bool lozenges = dir == 0, closing = mode >= 2;
        const int frame = cut * (lozenges ? 50 : 16) >> 8;
        std::vector<int> value(static_cast<size_t>(n), 0); // how much of the picture shows
        auto cell = [&](int left, int top, int delay) {
            const int gone = std::clamp((frame - delay) * (lozenges ? 16 : 32), 0, 256), v = closing ? 256 - gone : gone;
            const int rows = lozenges ? 20 : 80;
            for (int k = 0; k < rows; ++k) {
                const int from_edge = std::min(k, rows - 1 - k);
                const int from = lozenges ? 10 - from_edge : 40 - 2 * std::min(from_edge, 20), to = lozenges ? 21 + from_edge : 80 - from;
                if (top + k < 0 || top + k >= h) continue;
                for (int x = std::max(0, left + from); x < std::min(w, left + to); ++x) value[static_cast<size_t>(top + k) * w + x] = v;
            }
        };
        uint32_t seed = 20030328;
        if (lozenges)
            for (int column = 0; column < 33; ++column)
                for (int row = 0; row < 25; ++row) cell(column * 20 - 10, row * 20 - (column & 1 ? 0 : 10), column + 2 * (row & 1));
        else
            for (int column = 0; column < 9; ++column)
                for (int row = 0; row < 9; ++row) {
                    seed = seed * 214013u + 2531011u;
                    cell((2 * column - (row & 1)) * 40, 60 * row - 60, static_cast<int>(seed >> 16 & 7));
                }
        for (int i = 0; i < n; ++i) {
            const uint8_t* s = pic + static_cast<size_t>(i) * 4;
            put(i, blit_black(s[0], value[i]), blit_black(s[1], value[i]), blit_black(s[2], value[i]));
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

ExeTrig::ExeTrig() : sin(65536), cos(65536), dist(65536), angle(65536) {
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
int32_t ExeTrig::distance(int32_t x, int32_t y) const {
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
int32_t ExeTrig::direction(int32_t x, int32_t y) const {
    auto look = [&](int32_t a, int32_t b) {
        if (a & ~0xff) { b = b * 255 / a; a = 255; }
        if (b & ~0xff) { a = a * 255 / b; b = 255; }
        return angle[b * 256 + a];
    };
    if (x >= 0) return y >= 0 ? look(x, y) : 0x5a000 - look(x, -y);
    return y >= 0 ? 0x2d000 - look(-x, y) : look(-x, -y) + 0x2d000;
}

const ExeTrig& exe_trig() {
    static const ExeTrig t;
    return t;
}

int counter_cos(int pos, int frames, int from, int to) {
    if (frames <= 0) return from;
    int c = exe_trig().cos[((pos << 16) / frames) & 0xffff];
    return to - (to - from) * (((c * frames + 0x200) >> 10) + frames) / (2 * frames);
}

// BALDR SKY Steam 0x106 (Dive1 renderer 0x5c98f1): small surface of w / (level + 1) by
// h / (level + 1) (idiv at 0x5c9911 / 0x5c992a over the plain screen size), stretched
// back with the surface stretch sampling (pixel i from source i * src / dst). The exe's
// 32 / 24 border locals (0x5c8977 / 0x5c897f) pad the surface to 864x648 only while the
// trail alpha is active (manager +0x370 fetched into [esp + 0x38] at 0x5c84c3, cmp
// 0x100 at 0x5c896f; borders 0 at 0x5c8834 when it is 256 or skipping); that padded
// domain is not reproduced here -- no border pixels are invented, the mosaic always
// runs on the plain picture. The divisor is widened before + 1 so a saved or computed
// INT_MAX level cannot overflow; it collapses to a 1x1 surface.
void mosaic_blend_level(uint8_t* dst, int w, int h, int level) {
    if (!dst || w <= 0 || h <= 0 || level <= 0) return;
    int64_t divisor = static_cast<int64_t>(level) + 1;
    int small_w = static_cast<int>(std::max<int64_t>(1, std::min<int64_t>(w, w / divisor)));
    int small_h = static_cast<int>(std::max<int64_t>(1, std::min<int64_t>(h, h / divisor)));
    std::vector<uint8_t> small(static_cast<size_t>(small_w) * small_h * 4);
    for (int y = 0; y < small_h; ++y) {
        const uint8_t* row = dst + static_cast<size_t>(y * h / small_h) * w * 4;
        for (int x = 0; x < small_w; ++x)
            std::copy(row + static_cast<size_t>(x * w / small_w) * 4,
                      row + static_cast<size_t>(x * w / small_w) * 4 + 4,
                      small.data() + (static_cast<size_t>(y) * small_w + x) * 4);
    }
    for (int y = 0; y < h; ++y) {
        const uint8_t* row = small.data() + static_cast<size_t>(y * small_h / h) * small_w * 4;
        uint8_t* out = dst + static_cast<size_t>(y) * w * 4;
        for (int x = 0; x < w; ++x)
            std::copy(row + static_cast<size_t>(x * small_w / w) * 4,
                      row + static_cast<size_t>(x * small_w / w) * 4 + 4, out + x * 4);
    }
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
// · y) & 0xffff] · b + 0x200) >> 10), nothing when that is outside it. Then the same two waves and
// the jitter for the columns (+0x3b0, +0x430, +0x4a8), which マジこい！ never calls but BALDR SKY does.
const int kBlurPatterns[5][10][2] = {
    {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}, {-999, -999}},
    {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {0, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}, {-999, -999}},
    {{0, -1}, {-1, 0}, {0, 1}, {1, 0}, {-999, -999}},
    {{-1, 0}, {1, 0}, {-999, -999}},
    {{0, -1}, {0, 1}, {-999, -999}},
};

void Game::screen_blend(int phase, const uint8_t* pic, uint8_t* dst, int n) {
    const int w = ScreenWidth, h = std::min(ScreenHeight, n / ScreenWidth);
    std::vector<uint8_t> blurred;
    const uint8_t* src = pic;
    int pattern = view_.blur_pattern, b = static_cast<int>(view_.blur_strength.at(now_));
    int c = static_cast<int>(view_.blur_distance.at(now_)), count = static_cast<int>(view_.blur_copies.at(now_)) + 1;
    if (pattern >= 0 && pattern <= 4 && b != 0 && c != 0 && count > 1) {
        blurred.assign(pic, pic + static_cast<size_t>(w) * h * 4);
        for (int k = 1; k < count; ++k) {
            int step = k * c / count, v = b - (k - 1) * b / count;
            for (int j = 0; j < 10 && kBlurPatterns[pattern][j][0] != -999; ++j) {
                int ox = -kBlurPatterns[pattern][j][0] * step, oy = -kBlurPatterns[pattern][j][1] * step;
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
    const int row_noise = static_cast<int>(view_.row_noise.at(now_)), row_rate = static_cast<int>(view_.row_noise_rate.at(now_));
    uint32_t seed = static_cast<uint32_t>(view_.wave_frame) * 0x9e3779b1u;
    for (int y = 0; y < h; ++y) {
        int dx = a > 0 ? (T.cos[(phase + 8 * freq * y) & 0xffff] * a + 0x200) >> 10 : 0;
        int x0 = a > 0 ? -dx - a : 0;
        if (row_noise > 0) x0 += noise_jump(seed, row_noise, row_rate);
        int base_sy = va > 0 ? static_cast<int>(static_cast<int64_t>(y + va) * h / vstrip) : y;
        int sy = va > 0 ? std::clamp(base_sy - ((T.cos[(vphase + 8 * vfreq * y) & 0xffff] * va + 0x200) >> 10), 0, h - 1) : y;
        uint8_t* out = dst + static_cast<size_t>(y) * w * 4;
        const uint8_t* row = src + static_cast<size_t>(sy) * w * 4;
        for (int x = 0; x < w; ++x) {
            int i = x - x0;
            if (row_noise > 0) i = std::clamp(i, 0, strip - 1); // the exe's picture is 32 px larger on each side
            uint8_t* o = out + x * 4;
            if (i < 0 || i >= strip) { o[0] = o[1] = o[2] = 0; o[3] = 255; continue; }
            const uint8_t* s = row + static_cast<size_t>(static_cast<int64_t>(i) * w / strip) * 4;
            o[0] = s[0]; o[1] = s[1]; o[2] = s[2]; o[3] = 255;
        }
    }
    column_blend(dst, w, h, seed);
    // BALDR SKY Steam 0x106 (Dive1 handler 0x5ebfa0 -> 0x5c3310, renderer 0x5c98f1):
    // mosaic_blend_level above, gated on the current animated level > 0 (cmp
    // [esp + 0x58], 0 at 0x5c9840) and applied BEFORE the trail feedback block
    // (0x5c9995 cmp), as in the exe.
    mosaic_blend_level(dst, w, h, static_cast<int>(view_.mosaic_level.at(now_)));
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

// 0x0f7, 0x0f9 and 0x0fb (surface +0xac, 0x50ffc0): column x moves down or up by the first wave and the noise, and shows
// the column the second wave points at.
void Game::column_blend(uint8_t* dst, int w, int h, uint32_t seed) const {
    const int a = std::max(0, static_cast<int>(view_.col_wave.amp.at(now_))), b = std::max(0, static_cast<int>(view_.col_vwave.amp.at(now_)));
    const int noise = static_cast<int>(view_.col_noise.at(now_)), rate = static_cast<int>(view_.col_noise_rate.at(now_));
    if (a == 0 && b == 0 && noise <= 0) return;
    const ExeTrig& T = exe_trig();
    std::vector<int> top(static_cast<size_t>(w)), from(static_cast<size_t>(w));
    for (int x = 0; x < w; ++x) {
        const size_t i = static_cast<size_t>(x);
        top[i] = a > 0 ? -((T.cos[(view_.col_wave.phase + 8 * view_.col_wave.freq * x) & 0xffff] * a + 0x200) >> 10) - a : 0;
        if (noise > 0) top[i] += noise_jump(seed, noise, rate);
        from[i] = x;
        if (b > 0)
            from[i] = std::clamp(static_cast<int>(static_cast<int64_t>(x + b) * w / (w + 2 * b)) -
                                     ((T.cos[(view_.col_vwave.phase + 8 * view_.col_vwave.freq * x) & 0xffff] * b + 0x200) >> 10),
                                 0, w - 1);
    }
    const std::vector<uint8_t> src(dst, dst + static_cast<size_t>(w) * h * 4);
    const int strip = h + 2 * a;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int i = std::clamp(y - top[static_cast<size_t>(x)], 0, strip - 1);
            const size_t row = static_cast<size_t>(static_cast<int64_t>(i) * h / strip);
            std::copy_n(src.data() + (row * w + from[static_cast<size_t>(x)]) * 4, 4, dst + (static_cast<size_t>(y) * w + x) * 4);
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

} // namespace nexas
