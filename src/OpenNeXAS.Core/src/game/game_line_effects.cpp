#include "game/game_internal.h"
#include <array>

namespace nexas {

// A sprite's shake, 0x477b90: the same flags and amplitude as before with a non-zero amplitude keep
// the current points and countdown; otherwise they restart. Amplitude counter +0x57c from the
// amplitude to 0 over the time's frames, or held at it when the time is 0.
// --- 0x108 radial lines ---

// 0x435900 → 0x4853a0: the manager is made the first time (its counters at 0 but the centre at
// (400, 300)); then each counter moves from its value to the new target over the time (× 3 / 5,
// its easing bits 0x10000 / 0x20000). The alpha target is arg 7 × 256 / 100 twice over (0x4443f0
// and 0x435900 both scale it); the life is in frames (× 3 / 5); R / G / B the low bytes.
void Game::start_radial(const std::vector<int>& a) {
    if (a.size() < 12 || fast()) return;
    if (!radial_.active) {
        radial_ = RadialLines{true, radial_.serial, 0, {}, {}};
        radial_.c[1].to = 400, radial_.c[2].to = 300; // +0x138 / +0x154 start at 400 / 300 (0x484ad0)
    }
    auto frames = [](int v) { return v == 1 ? 1 : (v & 0xffff) * 3 / 5; };
    int t = frames(a[0]), mode = (a[0] & 0x10000) ? 1 : (a[0] & 0x20000) ? 2 : 0;
    int target[11] = {a[1], a[2], a[3], a[4], a[5], a[6], a[7] * 256 / 100 * 256 / 100, frames(a[8]),
                      a[9] & 0xff, a[10] & 0xff, a[11] & 0xff};
    for (int k = 0; k < 11; ++k) radial_.c[k].go(target[k], t, mode);
}

// One frame of the manager (0x484dc0) and its lines (0x4849c0): every counter steps; the lines take
// the current width / height ((v << 8) / the frame's size) and colour; the rate's value is added
// up and every 16 makes a line (0x4847d0): angle 2 × (LCG >> 16 & 0x7fff), at the centre minus
// cos / sin × radius, its alpha counter from the alpha to 0 over the life. A line goes when its
// alpha counter ends; the manager when the rate is 0 with no lines, or alpha / width / height reach 0.
void Game::step_radial() {
    if (!radial_.active) return;
    { // called once a frame, from the shake loop
        for (auto& c : radial_.c) c.step();
        int frame_id = spm_frame("RadialLine.spm", 0);
        double x0 = 0, y0 = 0, x1 = 1, y1 = 1;
        spm_rect("RadialLine.spm", frame_id, x0, y0, x1, y1);
        int fw = std::max(1, static_cast<int>(x1 - x0)), fh = std::max(1, static_cast<int>(y1 - y0));
        for (auto& l : radial_.lines) {
            l.w = (radial_.c[4].value() << 8) / fw;
            l.h = (radial_.c[5].value() << 8) / fh;
            l.r = radial_.c[8].value(), l.g = radial_.c[9].value(), l.b = radial_.c[10].value();
        }
        radial_.acc += radial_.c[0].value();
        const ExeTrig& T = exe_trig();
        while (radial_.acc > 15) {
            radial_.acc -= 16;
            RadialLine l;
            shake_rng_ = shake_rng_ * 0x343fd + 0x269ec3;
            l.angle = static_cast<int>((shake_rng_ >> 16) & 0x7fff) * 2;
            int radius = radial_.c[3].value();
            l.x = radial_.c[1].value() - ((T.cos[l.angle] * radius + 0x200) >> 10);
            l.y = radial_.c[2].value() - ((T.sin[l.angle] * radius + 0x200) >> 10);
            l.w = (radial_.c[4].value() << 8) / fw;
            l.h = (radial_.c[5].value() << 8) / fh;
            l.r = radial_.c[8].value(), l.g = radial_.c[9].value(), l.b = radial_.c[10].value();
            l.alpha.from = radial_.c[6].value(), l.alpha.to = 0;
            l.alpha.total = std::max(1, radial_.c[7].value()), l.alpha.pos = radial_.c[7].value() == 0 ? l.alpha.total : 0;
            radial_.lines.push_back(l);
        }
        for (auto& l : radial_.lines) l.alpha.step();
        radial_.lines.erase(std::remove_if(radial_.lines.begin(), radial_.lines.end(),
                                           [](const RadialLine& l) { return l.alpha.done(); }),
                            radial_.lines.end());
        auto zero = [&](int k) { return radial_.c[k].done() && radial_.c[k].value() == 0; };
        if ((zero(0) && radial_.lines.empty()) || zero(6) || zero(4) || zero(5)) {
            radial_.active = false;
            radial_.lines.clear();
            return;
        }
    }
}

// 0x484a00: RadialLine.spm stretched (w, h) / 256 about the line's place and turned by its angle,
// added (0x2000) in (R, G, B) × its alpha >> 8, each channel's low byte.
void Game::draw_radial(DrawList& list) {
    if (!radial_.active) return;
    int frame_id = spm_frame("RadialLine.spm", 0);
    const auto& pieces = spm_pieces("RadialLine.spm", frame_id);
    for (const auto& l : radial_.lines) {
        int a = l.alpha.value();
        uint32_t rgb = static_cast<uint32_t>(((l.r * a) >> 8 & 0xff) << 16 | ((l.g * a) >> 8 & 0xff) << 8 | ((l.b * a) >> 8 & 0xff));
        double sx = l.w / 256.0, sy = l.h / 256.0, deg = l.angle * 360.0 / 65536.0;
        for (const auto& p : pieces) {
            DrawItem& item = list.add(DrawKind::Sprite);
            item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
            item.flags = DrawWorld;
            item.sx = static_cast<float>(p.sx), item.sy = static_cast<float>(p.sy);
            item.sw = static_cast<float>(p.sw), item.sh = static_cast<float>(p.sh);
            item.x = static_cast<float>(l.x + p.dx * sx), item.y = static_cast<float>(l.y + p.dy * sy);
            item.w = static_cast<float>(p.dw * sx), item.h = static_cast<float>(p.dh * sy);
            item.angle = static_cast<float>(deg);
            item.ox = static_cast<float>(l.x), item.oy = static_cast<float>(l.y);
            item.aux = 0x2000;
            item.color = rgb;
        }
    }
}

// --- 0x107 speed lines ---

// 0x4357c0 → 0x486a60: the manager is made the first time (every counter at 0); each counter moves
// to its target over time × 3 / 5 frames with the time's easing bits. The angle is degrees ×
// 65536 / 360 (0x444390); the alpha arg 6 × 256 / 100 twice over (0x444350 and 0x4357c0).
void Game::start_speed(const std::vector<int>& a) {
    if (a.size() < 10 || fast()) return;
    if (!speed_.active) speed_ = SpeedLines{true, speed_.serial, 0, {}, {}};
    int t = a[0] == 1 ? 1 : (a[0] & 0xffff) * 3 / 5, mode = (a[0] & 0x10000) ? 1 : (a[0] & 0x20000) ? 2 : 0;
    int target[9] = {a[1], static_cast<int>(static_cast<int64_t>(a[2]) * 0x10000 / 360), a[3], a[4], a[5],
                     a[6] * 256 / 100 * 256 / 100, a[7] & 0xff, a[8] & 0xff, a[9] & 0xff};
    for (int k = 0; k < 9; ++k) speed_.c[k].go(target[k], t, mode);
}

// One frame (0x486390, then each line's 0x485f60): the counters step; the rate × speed is added up
// and every 1000 makes a line (when alpha, length and thickness are above 0) placed on a screen
// edge by its angle (0x485cf9-0x485f3b, LCG [0x57a7e0]); every line moves by (cos, sin)[angle] ×
// speed × 256 (+0x200 >> 10, in 1/256 px) with the current values, and goes once it is past the
// screen by more than thickness + length.
void Game::step_speed() {
    if (!speed_.active) return;
    for (auto& c : speed_.c) c.step();
    auto angle = [&] { return static_cast<int>(static_cast<uint32_t>(speed_.c[1].value() + 0x1000000) & 0xffff); };
    int W = ScreenWidth, H = ScreenHeight;
    auto rnd = [&](int m) {
        shake_rng_ = shake_rng_ * 0x343fd + 0x269ec3;
        return m > 0 ? static_cast<int>((shake_rng_ >> 16) & 0x7fff) % m : 0;
    };
    const ExeTrig& T = exe_trig();
    speed_.acc += speed_.c[0].value() * speed_.c[2].value();
    while (speed_.acc > 999) {
        speed_.acc -= 1000;
        if (speed_.c[5].value() <= 0 || speed_.c[3].value() <= 0 || speed_.c[4].value() <= 0) continue;
        int a = angle(), b = speed_.c[4].value(); // ebx: the thickness
        SpeedLine l;
        auto edge_x = [&] { l.x = rnd(W + b) * 256 - b * 256; };
        auto side_y = [&] { l.y = rnd(H + b) * 256 - b * 256; };
        if (a == 0) {
            l.x = 0, l.y = rnd(H + b) * 256 - b; // this branch skips the shift of b (0x485d12)
        } else if (a == 0x4000) {
            edge_x(), l.y = 0;
        } else if (a == 0x8000) {
            l.x = W * 256, side_y();
        } else if (a == 0xc000) {
            edge_x(), l.y = H * 256;
        } else {
            shake_rng_ = shake_rng_ * 0x343fd + 0x269ec3;
            int p = static_cast<int>((shake_rng_ >> 16) & 0x7fff) % 100;
            int s = (T.sin[a] * 100 + 0x200) >> 10;
            if (a < 0x4000) {
                if (p < s) edge_x(), l.y = 0;
                else l.x = 0, side_y();
            } else if (a < 0x8000) {
                if (p < s) edge_x(), l.y = 0;
                else l.x = W * 256, side_y();
            } else if (a < 0xc000) {
                if (p >= -s) l.x = W * 256, side_y();
                else edge_x(), l.y = H * 256;
            } else {
                if (p < -s) edge_x(), l.y = H * 256;
                else l.x = 0, side_y();
            }
        }
        speed_.lines.push_back(l);
    }
    int a = angle(), v = speed_.c[2].value(), m = speed_.c[4].value() + speed_.c[3].value();
    for (auto& l : speed_.lines) {
        l.x += (T.cos[a] * v * 0x100 + 0x200) >> 10;
        l.y += (T.sin[a] * v * 0x100 + 0x200) >> 10;
    }
    speed_.lines.erase(std::remove_if(speed_.lines.begin(), speed_.lines.end(),
                                      [&](const SpeedLine& l) {
                                          return (l.x >> 8) < -m || (l.y >> 8) < -m || (l.x >> 8) > W + m || (l.y >> 8) > H + m;
                                      }),
                       speed_.lines.end());
    auto zero = [&](int k) { return speed_.c[k].done() && speed_.c[k].value() == 0; };
    if ((zero(0) && speed_.lines.empty()) || zero(5) || zero(3) || zero(4)) {
        speed_.active = false;
        speed_.lines.clear();
    }
}

// 0x486000: SpeedLine.spm stretched (length << 8) / frame width, (thickness << 8) / frame height,
// turned by the angle, added (0x2000) in (R, G, B) × alpha >> 8, each channel's low byte.
void Game::draw_speed(DrawList& list) {
    if (!speed_.active) return;
    int frame_id = spm_frame("SpeedLine.spm", 0);
    double x0 = 0, y0 = 0, x1 = 1, y1 = 1;
    spm_rect("SpeedLine.spm", frame_id, x0, y0, x1, y1);
    int fw = std::max(1, static_cast<int>(x1 - x0)), fh = std::max(1, static_cast<int>(y1 - y0));
    double sx = ((speed_.c[3].value() << 8) / fw) / 256.0, sy = ((speed_.c[4].value() << 8) / fh) / 256.0;
    int al = speed_.c[5].value();
    uint32_t rgb = static_cast<uint32_t>(((speed_.c[6].value() * al) >> 8 & 0xff) << 16 |
                                         ((speed_.c[7].value() * al) >> 8 & 0xff) << 8 | ((speed_.c[8].value() * al) >> 8 & 0xff));
    double deg = (static_cast<uint32_t>(speed_.c[1].value() + 0x1000000) & 0xffff) * 360.0 / 65536.0;
    const auto& pieces = spm_pieces("SpeedLine.spm", frame_id);
    for (const auto& l : speed_.lines) {
        double X = l.x >> 8, Y = l.y >> 8;
        for (const auto& p : pieces) {
            DrawItem& item = list.add(DrawKind::Sprite);
            item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
            item.flags = DrawWorld;
            item.sx = static_cast<float>(p.sx), item.sy = static_cast<float>(p.sy);
            item.sw = static_cast<float>(p.sw), item.sh = static_cast<float>(p.sh);
            item.x = static_cast<float>(X + p.dx * sx), item.y = static_cast<float>(Y + p.dy * sy);
            item.w = static_cast<float>(p.dw * sx), item.h = static_cast<float>(p.dh * sy);
            item.angle = static_cast<float>(deg);
            item.ox = static_cast<float>(X), item.oy = static_cast<float>(Y);
            item.aux = 0x2000;
            item.color = rgb;
        }
    }
}

// A shake with its queued argument set goes behind the sprite's queued actions (0x4792a0).
void Game::queue_shake(LayerView& v, const StandShake& s) {
    QueuedSpriteAction q;
    q.kind = QueuedSpriteAction::Kind::Shake;
    q.shake_frames = s.frames, q.shake_flags = s.flags, q.shake_amp = s.amp, q.shake_period = s.period_frames;
    v.queue.push_back(q);
    step_queue(v);
}

void Game::start_sprite_shake(SpriteShake& s, int frames, int flags, int amp, int period) {
    if (!(s.flags == flags && s.amp() != 0)) {
        s.flags = flags;
        s.countdown = 0;
        s.bx = s.by = 0;
    }
    s.period = std::max(1, period);
    s.fixed = 0;
    if (frames < 1) s.from = 0, s.to = amp, s.total = 1, s.pos = 1;
    else s.from = amp, s.to = 0, s.total = frames, s.pos = 0;
}

// 0x472470 (its shake part): as the screen shake (0x427310) with the sprite's own rounding,
// (table × 256 + 0x200) >> 10, and choices: 4 / 0x10 / 2 / 8 the axes 0 / 0x4000 / 0x8000 /
// 0xc000, 0x80 the angle at +0x5a4 (0 here), else always a random angle. The offset
// (point × amplitude / 256) moves the sprite (0x4737be / 0x473826). Fast-forwarding (0x57eee0
// = 9) ends it.
void Game::step_sprite_shake(SpriteShake& s) {
    if (s.aozora_model) {
        // Aozora.exe CScriptObject_00429d00 / CScriptObject_Close_0042a090 (0x42a090:2118-2142):
        // linear decay amp * left / total; phase step 0x200; flag 1 random X/Y, flag 2 cos X, else cos Y.
        if (s.pos < s.total) s.pos = fast() ? s.total : s.pos + 1;
        if (fast()) s.from = s.to = 0, s.total = s.pos = 1;
        int a = s.amp();
        if (a <= 0) { s.ox = s.oy = 0; return; }
        if (s.flags & 1) {
            auto rnd = [&]() { shake_rng_ = shake_rng_ * 0x343fd + 0x269ec3; return static_cast<int>((shake_rng_ >> 16) & 0x7fff); };
            s.ox = (rnd() % (a + 1)) - a / 2;
            s.oy = (rnd() % (a + 1)) - a / 2;
        } else {
            s.aozora_phase = (s.aozora_phase + 0x200) & 0xffff;
            int off = (exe_trig().cos[s.aozora_phase] * a) >> 10; // table is 10-bit fixed (1024 = 1.0)
            if (s.flags & 2) s.ox = off, s.oy = 0;
            else s.ox = 0, s.oy = off;
        }
        return;
    }
    if (s.pos < s.total) s.pos = fast() ? s.total : s.pos + 1;
    if (fast()) s.from = s.to = 0, s.total = s.pos = 1;
    int amp = s.amp();
    if (amp == 0 || s.period == 0) {
        s.ox = s.oy = 0;
        return;
    }
    const ExeTrig& T = exe_trig();
    auto px = [&](int i) { return (T.cos[i & 0xffff] * 0x100 + 0x200) >> 10; };
    auto py = [&](int i) { return (T.sin[i & 0xffff] * 0x100 + 0x200) >> 10; };
    const int f = s.flags;
    if (--s.countdown < 1) {
        int per = s.period;
        if ((f & 0x60) == 0) {
            int u, b = f & 0xff;
            if ((b & 0x14) == 0x14) u = 0x2000;
            else if ((b & 0x12) == 0x12) u = 0x6000;
            else if ((b & 0x0a) == 0x0a) u = 0xa000;
            else if ((b & 0x0c) == 0x0c) u = 0xe000;
            else if (f & 4) u = 0;
            else if (f & 0x10) u = 0x4000;
            else if (f & 2) u = 0x8000;
            else if (f & 8) u = 0xc000;
            else if (b & 0x80) u = s.fixed;
            else {
                shake_rng_ = shake_rng_ * 0x343fd + 0x269ec3;
                u = (shake_rng_ >> 16) & 0x7fff;
            }
            int opp = (u + 0x8000) & 0xffff;
            if (s.bx == 0 && s.by == 0) {
                s.ax = px(u), s.ay = py(u);
                s.bx = px(opp), s.by = py(opp);
                per = s.period / 2;
                s.toggle = 0;
            } else {
                s.ax = s.bx, s.ay = s.by;
                if (s.toggle == 0) s.bx = px(u), s.by = py(u), s.toggle = 1;
                else s.bx = px(opp), s.by = py(opp), s.toggle = 0;
            }
        }
        s.countdown = per;
    }
    int x, y, c = s.countdown;
    auto mag = [&](int t) { int v = T.cos[t & 0xffff] * 0x100 + 0x200; return v < 0 ? -(v >> 10) : (v >> 10); };
    if (f & 0x20) {
        int t = (c << 16) / s.period;
        x = -px(t), y = py(t);
    } else if (f & 0x40) {
        int t = (c << 16) / s.period;
        x = px(t), y = py(t);
    } else {
        int t = (c << 15) / s.period;
        if (f & 0x100) x = -mag(t), y = 0;
        else if (f & 0x200) x = mag(t), y = 0;
        else if (f & 0x400) x = 0, y = -mag(t);
        else if (f & 0x800) x = 0, y = mag(t);
        else {
            int e = ((T.cos[t & 0xffff] * 0x80 + 0x200) >> 10) + 0x80;
            x = -((s.bx - s.ax) * e / 256) - s.ax;
            y = -((s.by - s.ay) * e / 256) - s.ay;
        }
    }
    s.ox = amp * x / 256, s.oy = amp * y / 256;
}

// マジこい！'s screen shake. 0x433810 (from 0x0f5, and from a load with the endless amplitude,
// 0x452068): flags at +0x128, period frames at +0x12c, countdown +0x130 = 0, second point
// (+0x144, +0x148) = 0, the amplitude counter +0x10c from the amplitude to 0 over the time's
// frames, or held at the amplitude when the time is 0.
void Game::start_exe_shake(int flags, int frames, int amp, int period) {
    ExeShake& s = exe_shake_;
    s.flags = flags;
    s.period = std::max(1, period);
    s.countdown = 0;
    s.bx = s.by = 0;
    if (frames < 1) s.from = 0, s.to = amp, s.total = 1, s.pos = 1;
    else s.from = amp, s.to = 0, s.total = frames, s.pos = 0;
}

// 0x427310, each frame: the amplitude counter steps (a skip finishes it). With an amplitude and a
// period, the countdown runs; at its end a direction is picked from the flags (0x14 / 0x12 / 0x0a
// / 0x0c the diagonals 0x2000 / 0x6000 / 0xa000 / 0xe000; 0x204 / 0x810 / 0x102 / 0x408 the axes
// 0 / 0x4000 / 0x8000 / 0xc000; 0x80 the angle at +0x134, taken as 0; 1 a random angle from the
// LCG; else the amplitude itself) and the shake goes from point A to point B (the direction and
// its opposite in turn, on the unit circle × 256) over the period with a cosine ease, the first
// time over half a period. Flags 0x20 / 0x40 go round a circle each period instead, 0x100 / 0x200
// / 0x400 / 0x800 swing on one axis (-x, +x, -y, +y). The offset is that point × amplitude / 256,
// for the world picture (flag 0x1000) and the message window's group (0x2000).
void Game::step_shake() {
    ExeShake& s = exe_shake_;
    if (s.pos < s.total) s.pos = fast() ? s.total : s.pos + 1;
    int amp = s.from + static_cast<int>(static_cast<int64_t>(s.to - s.from) * s.pos / s.total);
    if (amp == 0 || s.period == 0) {
        s.world_x = s.world_y = s.win_x = s.win_y = 0;
        return;
    }
    const ExeTrig& T = exe_trig();
    auto px = [&](int i) { return ((T.cos[i & 0xffff] + 2) * 0x100) >> 10; };
    auto py = [&](int i) { return ((T.sin[i & 0xffff] + 2) * 0x100) >> 10; };
    auto tdiv = [](int v, int d) { return v / d; }; // C division, toward zero (the exe's +0xff >> 8)
    const int f = s.flags;
    if (--s.countdown < 1) {
        int per = s.period;
        if ((f & 0x60) == 0) {
            int u;
            int b = f & 0xff;
            if ((b & 0x14) == 0x14) u = 0x2000;
            else if ((b & 0x12) == 0x12) u = 0x6000;
            else if ((b & 0x0a) == 0x0a) u = 0xa000;
            else if ((b & 0x0c) == 0x0c) u = 0xe000;
            else if (f & 0x204) u = 0;
            else if (f & 0x810) u = 0x4000;
            else if (f & 0x102) u = 0x8000;
            else if (f & 0x408) u = 0xc000;
            else if (f & 0x80) u = 0;
            else {
                u = amp;
                if (f & 1) {
                    shake_rng_ = shake_rng_ * 0x343fd + 0x269ec3;
                    u = (shake_rng_ >> 16) & 0x7fff;
                }
            }
            int opp = (u + 0x8000) & 0xffff;
            if (s.bx == 0 && s.by == 0) {
                s.ax = px(u), s.ay = py(u);
                s.bx = px(opp), s.by = py(opp);
                per = s.period / 2;
                s.toggle = 0;
            } else {
                s.ax = s.bx, s.ay = s.by;
                if (s.toggle) s.bx = px(opp), s.by = py(opp), s.toggle = 0;
                else s.bx = px(u), s.by = py(u), s.toggle = 1;
            }
        }
        s.countdown = per;
    }
    int x, y, c = s.countdown;
    if (f & 0x20) {
        int t = (c << 16) / s.period;
        x = -px(t), y = py(t);
    } else if (f & 0x40) {
        int t = (c << 16) / s.period;
        x = px(t), y = py(t);
    } else {
        int t = (c << 15) / s.period;
        int v = (T.cos[t & 0xffff] + 2) * 0x100, mag = v < 0 ? -(v >> 10) : (v >> 10);
        if (f & 0x100) x = -mag, y = 0;
        else if (f & 0x200) x = mag, y = 0;
        else if (f & 0x400) x = 0, y = -mag;
        else if (f & 0x800) x = 0, y = mag;
        else {
            int e = (((T.cos[t & 0xffff] + 4) * 0x80) >> 10) + 0x80;
            x = -tdiv((s.bx - s.ax) * e, 256) - s.ax;
            y = -tdiv((s.by - s.ay) * e, 256) - s.ay;
        }
    }
    int ox = tdiv(x * amp, 256), oy = tdiv(y * amp, 256);
    s.world_x = (f & 0x1000) ? ox : 0, s.world_y = (f & 0x1000) ? oy : 0;
    s.win_x = (f & 0x2000) ? ox : 0, s.win_y = (f & 0x2000) ? oy : 0;
}

} // namespace nexas
