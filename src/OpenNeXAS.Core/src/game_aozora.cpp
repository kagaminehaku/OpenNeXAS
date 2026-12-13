// Aozora (2006) only parts of Game, read from Aozora.exe: the screen shake model, the CMessageBox notice and the CScriptObjectSet sprite emitters.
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

// Aozora's shake, a frame of 0x410af0: the amplitude falls as left × amp / total (left counted
// down, the shake gone at 0; total 0 is endless); the phase moves 0x2000 a frame through the cos
// table 0xa8ab00 (trunc(cos(i / 65536 × 6.28318) × 65536), built at 0x438cf0). Flag 1: x and y
// rand % (a + 1) - a / 2 (CRT rand); else flag 2: x = cos × a >> 16; else y = cos × a >> 16.
// Flag 8 moves the world, 0x10 the message window and its text.
void Game::step_aozora_shake() {
    AozoraShake& s = ao_shake_;
    if (s.amp == 0) return;
    int a = s.amp;
    if (s.total > 0) {
        a = s.left * s.amp / s.total;
        if (--s.left <= 0 || fast()) s = AozoraShake{};
    }
    // Aozora 0x410af0 advances 0x2000/0x10000 (45 deg/frame); Parfait 0x412b90 advances 40/360 deg/frame.
    int phase_step = profile().generation == Generation::Parfait ? 7282 : 0x2000;
    ao_shake_phase_ = (ao_shake_phase_ + phase_step) & 0xffff;
    int c = static_cast<int>(std::cos(ao_shake_phase_ * 1.52587890625e-05 * 6.28318) * 65536.0);
    int wave = static_cast<int>((static_cast<int64_t>(c) * a) >> 16);
    int x = 0, y = 0;
    if (s.flags & 1) {
        auto rnd = [&] {
            shake_rng_ = shake_rng_ * 0x343fd + 0x269ec3;
            return static_cast<int>((shake_rng_ >> 16) & 0x7fff);
        };
        x = rnd() % (a + 1) - a / 2;
        y = rnd() % (a + 1) - a / 2;
    } else if (s.flags & 2) {
        x = wave;
    } else {
        y = wave;
    }
    exe_shake_.world_x = (s.flags & 8) ? x : 0, exe_shake_.world_y = (s.flags & 8) ? y : 0;
    exe_shake_.win_x = (s.flags & 0x10) ? x : 0, exe_shake_.win_y = (s.flags & 0x10) ? y : 0;
}

// Aozora's CMessageBox: MessageBox.png at System.dat +0x504 / +0x508 with blit 0x80 at 0xe0 × the
// fade (0x4242c0), the text over it, centred across and at y = (box height - text height - 10) / 2
// down (0x424360; the text object's own placement and font are not read: the message font, centred).
void Game::draw_notice_box(DrawList& list) {
    if (!engine_.is_open() || profile().generation != Generation::Aozora) return;
    const std::string& text = engine_.scene().info_box;
    int ms = fast() ? 0 : 6 * 1000 / 60;
    if (!text.empty() && (!notice_open_ || text != notice_text_)) {
        notice_text_ = text;
        notice_open_ = true;
        notice_fade_.set(0);
        notice_fade_.go(1, now_, ms, 2);
    } else if (text.empty() && notice_open_) {
        notice_open_ = false;
        notice_fade_.go(0, now_, ms, 2);
    }
    double f = notice_fade_.at(now_);
    if (f <= 0 || notice_text_.empty()) return;
    AssetRef box = engine_.find("MessageBox.png", {"System"});
    int bw = 0, bh = 0;
    if (!box.valid() || !engine_.size_of(box, bw, bh)) return;
    const GameProfile::Layout& l = layout();
    double alpha = f * 0xe0 / 256.0;
    draw_texture(list, {box.archive, box.file, false, {}}, l.notice_box_x, l.notice_box_y, bw, bh, alpha);
    TextStyle s;
    s.char_width = l.font_width + l.font_spacing;
    s.font_size = l.font_height;
    s.row_pitch = l.font_height + l.line_gap;
    s.max_row_width = bw;
    s.gradient = false;
    s.top = s.bottom = 0xFFFFFFFF;
    double tw = text_width(utf8_to_utf32(notice_text_), s);
    double x = l.notice_box_x + (bw - tw) / 2;
    double y = l.notice_box_y + ((bh - l.font_height) - 10) / 2;
    draw_text(list, notice_text_, s, x, y, f);
}

int Game::particle_rand(int lo, int hi) {
    if (lo >= hi) return lo;
    particle_rng_ = particle_rng_ * 0x343fd + 0x269ec3;
    return static_cast<int>((particle_rng_ >> 16) & 0x7fff) % (hi - lo + 1) + lo;
}

static int ao_cos(int i) {
    return static_cast<int>(std::cos((i & 0xffff) * 1.52587890625e-05 * 6.28318) * 65536.0); // 0xa8ab00
}

static int ao_sin(int i) {
    return static_cast<int>(std::sin((i & 0xffff) * 1.52587890625e-05 * 6.28318) * 65536.0); // 0xacab00
}

// One frame of an emitter and then of its sprites. Returns false when a sprite has left the
// rectangle (the prewarm of 0x42b130 stops there).
bool Game::step_emitter(const SceneState::ParticleSet& set, Emitter& e) {
    bool skip = fast();
    // 0x05b / 0x05c ranges move linearly to their targets.
    if (e.vel_pos < e.vel_total) {
        e.vel_pos = skip ? e.vel_total : e.vel_pos + 1;
        for (int k = 0; k < 4; ++k) e.vel_cur[k] = (set.vel_to[k] - e.vel_from[k]) * e.vel_pos / e.vel_total + e.vel_from[k];
    }
    if (e.spin_pos < e.spin_total) {
        e.spin_pos = skip ? e.spin_total : e.spin_pos + 1;
        for (int k = 0; k < 2; ++k) e.spin_cur[k] = (set.spin_to[k] - e.spin_from[k]) * e.spin_pos / e.spin_total + e.spin_from[k];
    }
    // Sprites out of the rectangle go; a set that does not move drops each sprite once its fade
    // has ended.
    bool still = e.vel_cur[0] == 0 && e.vel_cur[1] == 0;
    bool left = false;
    e.parts.erase(std::remove_if(e.parts.begin(), e.parts.end(), [&](const Particle& p) {
        if (still) return p.op_frames >= 1 && p.op_pos == p.op_frames;
        bool out = p.x < set.alive[0] || p.y < set.alive[1] || p.x >= set.alive[2] || p.y >= set.alive[3];
        left |= out;
        return out;
    }), e.parts.end());
    // The countdown: a sprite when it reaches 1, then a new count from 0x050's range.
    if (e.countdown > 0) {
        if (e.countdown > 1) {
            --e.countdown;
        } else {
            e.countdown = particle_rand(set.interval_min, set.interval_max);
            Particle p;
            p.x = particle_rand(set.spawn[0], set.spawn[2]) * 256;
            p.y = particle_rand(set.spawn[1], set.spawn[3]) * 256;
            p.anim = particle_rand(set.anim_min, set.anim_max);
            if (e.vel_cur[1] > 0) {
                int v = particle_rand(e.vel_cur[0], e.vel_cur[1]);
                int d = particle_rand(e.vel_cur[2], e.vel_cur[3]);
                p.speed = (v << 8) / 100;
                p.dir = d * 0x10000 / 360;
            }
            if (set.scale[0] != 0x100 || set.scale[1] != 0x100 || set.scale[2] != 0x100 || set.scale[3] != 0x100) {
                int sx = particle_rand(set.scale[0], set.scale[1]);
                int sy = sx;
                if (set.scale[2] >= 0 && set.scale[3] >= 0) sy = particle_rand(set.scale[2], set.scale[3]);
                p.scale_x = (sx << 8) / 100, p.scale_y = (sy << 8) / 100;
            }
            if (set.rot_min != 0 || set.rot_max != 0) p.angle = particle_rand(set.rot_min, set.rot_max) * 0x10000 / 360;
            if (e.spin_cur[0] != 0 || e.spin_cur[1] != 0) p.spin = particle_rand(e.spin_cur[0], e.spin_cur[1]);
            p.blit = e.blit, p.op = p.op_to = e.value;
            if (e.vel_cur[1] == 0) // still: fade out over 100 units
                p.op_from = p.op, p.op_to = 0, p.op_frames = 60, p.op_pos = 0;
            e.parts.push_back(p);
        }
    }
    // The sprites' own frame (0x42a090).
    for (Particle& p : e.parts) {
        if (p.speed != 0) {
            p.x += static_cast<int>((static_cast<int64_t>(ao_cos(p.dir)) * p.speed) >> 16);
            p.y += static_cast<int>((static_cast<int64_t>(ao_sin(p.dir)) * p.speed) >> 16);
        }
        p.angle += p.spin;
        if (p.op_pos < p.op_frames) {
            p.op_pos = skip ? p.op_frames : p.op_pos + 1;
            p.op = (p.op_to - p.op_from) * p.op_pos / p.op_frames + p.op_from;
        }
        ++p.ticks;
    }
    return !left;
}

void Game::step_particles() {
    if (!engine_.is_open()) return;
    const auto& sets = engine_.scene().particle_sets;
    for (auto it = emitters_.begin(); it != emitters_.end();)
        it = sets.count(it->first) ? std::next(it) : emitters_.erase(it);
    for (const auto& [id, set] : sets) {
        Emitter& e = emitters_[id];
        if (e.serial != set.serial) e = Emitter{}, e.serial = set.serial;
        if (e.interval_serial != set.interval_serial) { // 0x42a8a0
            e.interval_serial = set.interval_serial;
            e.countdown = particle_rand(set.interval_min, set.interval_max);
        }
        if (e.vel_serial != set.vel_serial) { // 0x42a950
            e.vel_serial = set.vel_serial;
            std::copy(e.vel_cur, e.vel_cur + 4, e.vel_from);
            e.vel_total = set.vel_frames, e.vel_pos = 0;
            if (e.vel_total <= 0) std::copy(set.vel_to, set.vel_to + 4, e.vel_cur), e.vel_total = 0;
        }
        if (e.spin_serial != set.spin_serial) { // 0x42aa70
            e.spin_serial = set.spin_serial;
            std::copy(e.spin_cur, e.spin_cur + 2, e.spin_from);
            e.spin_total = set.spin_frames, e.spin_pos = 0;
            if (e.spin_total <= 0) std::copy(set.spin_to, set.spin_to + 2, e.spin_cur), e.spin_total = 0;
        }
        if (e.fade_serial != set.fade_serial) { // 0x42b130
            e.fade_serial = set.fade_serial;
            // A moving set with no sprite yet runs until one has crossed its rectangle.
            if (e.parts.empty() && set.interval_max > 0 && (e.vel_cur[0] != 0 || e.vel_cur[1] != 0))
                for (int n = 0; n < 20000 && step_emitter(set, e); ++n) {}
            for (Particle& p : e.parts) { // 0x429de0
                p.blit = set.blit;
                p.op_from = p.op, p.op_to = set.value, p.op_frames = set.fade_frames, p.op_pos = 0;
                if (p.op_frames <= 0) p.op = set.value, p.op_frames = 0;
            }
            e.blit = set.blit, e.value = set.value;
        }
        step_emitter(set, e);
    }
}

void Game::draw_particles(DrawList& list, int id) {
    auto set_it = engine_.scene().particle_sets.find(id);
    auto e_it = emitters_.find(id);
    if (set_it == engine_.scene().particle_sets.end() || e_it == emitters_.end()) return;
    const auto& set = set_it->second;
    for (const Particle& p : e_it->second.parts) {
        ImageLayer l;
        l.file = set.file;
        l.frame = p.anim;
        l.flags = set.flags | ((set.flags & 0x10) ? 0x40 : 0);
        l.blit = p.blit;
        l.ani_ticks = p.ticks;
        draw_layer(list, l, p.x >> 8, p.y >> 8, p.op / 256.0, p.angle * 360.0 / 65536.0, p.scale_x / 256.0,
                   p.scale_y / 256.0, false, true);
    }
}

} // namespace nexas
