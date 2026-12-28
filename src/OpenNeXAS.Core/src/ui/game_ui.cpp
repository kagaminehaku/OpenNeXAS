// Shared UI widgets, help-chip, legacy config fallback, and screen factories.
#include "game.h"
#include "ui/ui_shared.h"
#include "games/platinum/platinum_ui.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace nexas {

using namespace screen_ui;

// 7: a save's comment, 8: its date, 9: NO DATA; 1 / 2: a choice's text picked before / not.
uint32_t ui_colour(const GameProfile& p, int i) {
    if (!p.is_majikoi_family()) {
        switch (i) {
        case 1: return 0xFFE8A0u;
        case 2: return 0xFFFFFFu;
        case 7: return p.rules.ui_save_comment_color;
        case 8: return 0xFFE840u; // warm yellow-gold dates & chapter caption (Aozora/Parfait)
        case 9: return 0xFFFFFFu;
        case 10: return 0xFFE880u;
        case 16: case 17: return 0x00FF00u; // Aozora CMain_0041a7e0 (0x00ff00 normal info)
        case 18: return 0xFF0000u;          // Aozora CMain_0041a7e0 (0xff0000 warning/error info)
        case 19: return 0x000040u;          // Aozora CInfoMessage 0x4101f0 (0x000040 dark navy fill & border)
        default: return 0xFFFFFFu;
        }
    }
    auto ch = [&](int c) { return static_cast<uint32_t>(std::clamp(p.ui_number(c, 255), 0, 255)); };
    return ch(361 + 3 * i) << 16 | ch(362 + 3 * i) << 8 | ch(363 + 3 * i);
}

uint32_t glow_colour(const GameProfile& p, int on, int pulse) {
    int g = counter_cos(pulse, 64, on, 0);
    auto ch = [&](int col, int fallback) { return static_cast<uint32_t>(g * p.ui_number(col, fallback) / 255) & 0xff; };
    return ch(361, 192) << 16 | ch(362, 128) << 8 | ch(363, 0);
}

// --- A Button.dat button as the exe draws it (CButton; ExeButton in game.h) ---

ExeButton ExeButton::of(const Json& def) {
    ExeButton b;
    b.on = def["On"].as_int(-1), b.off = def["Off"].as_int(-1), b.over = def["Extra"].as_int(-1);
    return b;
}

void ExeButton::draw(Game& g, DrawList& list, double x, double y, bool selected, int a) const {
    int base = !selected && off >= 0 ? off : on;
    if (a < 256) {
        if (base >= 0) g.draw_frame(list, base, x, y, a / 256.0);
        return;
    }
    if (base >= 0) g.draw_frame(list, base, x, y);
    if (over >= 0) {
        g.draw_frame(list, over, x, y, hover_value() / 256.0);
    } else if (base >= 0) {
        uint32_t glow = glow_colour(g.profile(), hover_value(), pulse);
        if (glow) g.draw_frame_blit(list, base, x, y, 0x2000, glow);
    }
}

bool ExeButton::hit(Game& g, double x, double y, double px, double py) const {
    double x0, y0, x1, y1;
    if (!g.frame_rect(over >= 0 ? over : on, x0, y0, x1, y1)) return false;
    return px >= x + x0 && px < x + x1 && py >= y + y0 && py < y + y1;
}

// --- The scroll bar (CScrollBar 0x4829e0): what it does is described in game.h ---

ScrollBar::ScrollBar(Game& game, int* pos, int total, int shown, int step)
    : game_(game), pos_(pos), total_(std::max(1, total)), shown_(std::min(shown, std::max(1, total))), step_(step) {
    set(*pos_);
    for (int k = 0; k < 2; ++k) arrows_[k] = ExeButton::of(game_.button_def(1 + k));
}

void ScrollBar::set(int v) { *pos_ = std::clamp(v, 0, max()); }

void ScrollBar::wheel(double dy) {
    if (dy > 0) set(*pos_ - 2 * step_);
    else if (dy < 0) set(*pos_ + 2 * step_);
}

void ScrollBar::draw(DrawList& list, double c, int64_t frames) {
    const GameProfile& p = game_.profile();
    double x = this->x(c);
    // The arrows are CButtons (ExeButton): stepped once a frame, drawn at the bar's alpha.
    if (stepped_ < 0) stepped_ = frames;
    for (; stepped_ < frames; ++stepped_)
        for (auto& a : arrows_) a.step();
    if (!p.is_majikoi_family()) {
        const SpmFile* sb = game_.engine().load_spm("ScrollBar.ani");
        bool aoz = sb && sb->frames.size() >= 8;
        int track_top = TrackTop, track_end = TrackTop + track();
        if (aoz) {
            // Aozora ScrollBar.ani: 0/1/2 track T/M/B (10x10 at dx=10), 3/4/5 thumb T/M/B (20x10 at dx=5),
            // 6=UP arrow (20x25 at dx=5,dy=8), 7=DOWN arrow (20x25 at dx=5,dy=2).
            game_.draw_spm(list, "ScrollBar.ani", 0, x, track_top, c);
            for (int ty = track_top + 10; ty < track_end - 10; ty += 10)
                game_.draw_spm(list, "ScrollBar.ani", 1, x, ty, c);
            game_.draw_spm(list, "ScrollBar.ani", 2, x, track_end - 10, c);

            int len = thumb_length(), y0 = thumb_top();
            game_.draw_spm(list, "ScrollBar.ani", 3, x, y0, c);
            for (int y = 10; y < len - 10; y += 10) game_.draw_spm(list, "ScrollBar.ani", 4, x, y0 + y, c);
            game_.draw_spm(list, "ScrollBar.ani", 5, x, y0 + len - 10, c);

            for (int k = 0; k < 2; ++k) {
                double ay = (k == 0) ? 0.0 : (Game::ScreenHeight - 35.0);
                game_.draw_spm(list, "ScrollBar.ani", 6 + k, x, ay, c);
                if (arrows_[k].hovered)
                    game_.draw_spm(list, "ScrollBar.ani", 6 + k, x, ay, c, 0x2000,
                                   glow_colour(p, arrows_[k].hover_value(), arrows_[k].pulse));
            }
        } else {
            // Parfait ScrollBar.ani: 0 track (32x16), 1/2/3 thumb T/M/B (32x16), 4/5 arrows (20x20).
            for (int ty = track_top; ty < track_end; ty += 16)
                game_.draw_frame_clipped(list, game_.interface_frame(26), x, ty, track_top, track_end, c);
            int top_frame = game_.interface_frame(27), mid_frame = game_.interface_frame(28),
                bottom_frame = game_.interface_frame(29);
            int len = thumb_length(), y0 = thumb_top(), top_h = height(top_frame), mid_h = height(mid_frame),
                bottom_h = height(bottom_frame);
            game_.draw_frame(list, top_frame, x, y0, c);
            for (int y = top_h; mid_h > 0 && y < len - bottom_h; y += mid_h) game_.draw_frame(list, mid_frame, x, y0 + y, c);
            game_.draw_frame(list, bottom_frame, x, y0 + len - bottom_h, c);
            for (int k = 0; k < 2; ++k) {
                double ay = (k == 0) ? 8.0 : (Game::ScreenHeight - 28.0);
                game_.draw_spm(list, "ScrollBar.ani", 4 + k, x + 6.0, ay, c * (arrows_[k].hovered ? 1.0 : 0.85));
            }
        }
        return;
    }

    for (int k = 0; k < 2; ++k) {
        Json b = game_.button_def(1 + k);
        if (!b.is_null()) {
            arrows_[k].draw(game_, list, x + b["X"].as_int(), b["Y"].as_int(), true, static_cast<int>(256 * c));
        }
    }
    game_.draw_frame(list, game_.interface_frame(p.ui_number(180, 26)), x, 0, c);

    int top_frame = game_.interface_frame(p.ui_number(181, 27)), mid_frame = game_.interface_frame(p.ui_number(182, 28)),
        bottom_frame = game_.interface_frame(p.ui_number(183, 29));
    int len = thumb_length(), y0 = thumb_top(), top_h = height(top_frame), mid_h = height(mid_frame),
        bottom_h = height(bottom_frame);
    game_.draw_frame(list, top_frame, x, y0, c);
    for (int y = top_h; mid_h > 0 && y < len - bottom_h; y += mid_h) game_.draw_frame(list, mid_frame, x, y0 + y, c);
    game_.draw_frame(list, bottom_frame, x, y0 + len - bottom_h, c);

    int pulse = static_cast<int>(std::max<int64_t>(0, frames - SlideFrames()) % 64);
    double glow = counter_cos(pulse, 64, 0, 256) / 256.0;
    if (int up_glow = p.ui_number(184, 30); up_glow >= 0 && *pos_ != 0) draw_glow(list, up_glow, 1, 14, x, glow);
    if (int dn_glow = p.ui_number(185, 31); dn_glow >= 0 && *pos_ != max()) draw_glow(list, dn_glow, 2, 25, x, glow);
}

bool ScrollBar::press(double px, double py, double c) {
    double x = this->x(c);
    for (int row : {1, 2})
        if (in_button(row, x, px, py)) {
            set(*pos_ + (row == 1 ? -2 : 2) * step_);
            return true;
        }
    if (px < x || px >= x + width() || py < TrackTop || py >= TrackTop + track()) return false;
    int top = thumb_top();
    if (py < top) set(*pos_ - shown_);
    else if (py > top + thumb_length()) set(*pos_ + shown_);
    else {
        dragging_ = true;
        drag_pos_ = *pos_;
        drag_y_ = static_cast<int>(py);
    }
    return true;
}

bool ScrollBar::drag(double py) {
    if (!dragging_) return false;
    int range = track() - thumb_length();
    if (range > 0) set(drag_pos_ + max() * (static_cast<int>(py) - drag_y_) / range);
    return true;
}

std::string ScrollBar::help(double px, double py, double c) {
    // The pointer entering an arrow gives it the hover and plays SystemSE_Cursor (0x42d982).
    std::string help;
    for (int k = 0; k < 2; ++k) {
        bool in = in_button(1 + k, x(c), px, py);
        if (in && !arrows_[k].hovered) game_.play_system_se(0);
        arrows_[k].hovered = in;
        if (in) help = game_.button_def(1 + k)["Help"].as_string();
    }
    return help;
}

int ScrollBar::width() const {
    return game_.profile().layout.scroll_bar_width;
}
double ScrollBar::x(double c) const { return Game::ScreenWidth - width() * c; }
int ScrollBar::track() const {
    return game_.profile().is_majikoi_family()
               ? Game::ScreenHeight - width() - 70
               : Game::ScreenHeight - 70;
}
int ScrollBar::thumb_length() const { return std::max(game_.profile().ui_number(43, 64), track() * shown_ / total_); }
int ScrollBar::thumb_top() const { return TrackTop + (max() == 0 ? 0 : (track() - thumb_length()) * *pos_ / max()); }

int ScrollBar::height(int frame) {
    double h = 0;
    for (const auto& piece : game_.frame_pieces(frame)) h = std::max(h, piece.dy + piece.dh);
    return static_cast<int>(h);
}

bool ScrollBar::in_button(int row, double x, double px, double py) {
    Json b = game_.button_def(row);
    if (!b.is_null()) return arrows_[row - 1].hit(game_, x + b["X"].as_int(), b["Y"].as_int(), px, py);
    if (!game_.profile().is_majikoi_family()) {
        double ay = (row == 1) ? 0.0 : (Game::ScreenHeight - 35.0);
        return px >= x && px < x + width() && py >= ay && py < ay + 35.0;
    }
    return false;
}

void ScrollBar::draw_glow(DrawList& list, int anim, int x_row, int y_row, double x, double alpha) {
    Json bx = game_.button_def(x_row), by = game_.button_def(y_row);
    if (bx.is_null() || by.is_null() || alpha <= 0) return;
    game_.draw_frame(list, game_.interface_frame(anim), x + bx["X"].as_int(), by["Y"].as_int(), alpha);
}

// A help-chip box (CHelpChip 0x45dc40, drawn into a w × h texture): System.dat columns 251-259
// (top left, top, top right, left, middle, right, bottom left, bottom, bottom right). Top row:
// the top left at 0, the top from x = the top left's width every that width while x < w, the
// top right at w - its width. Rows from y = the top's height every the middle's height while
// y < h: the left at 0, the middle from x = the left's width every its width, the right at w - its
// width. Bottom row at h - each piece's height: the bottom left at 0, the bottom from its width
// every the bottom's width, the bottom right at w - its width. Later pieces go over earlier ones
// (the right and bottom pieces, wider / taller for the shadow, over the middles); all cut at the
// texture's edges.
void draw_help_chip(Game& game_, DrawList& list, const GameProfile& p, double x, double y, double w, double h, double opacity) {
    int f[9];
    double fw[9], fh[9];
    for (int i = 0; i < 9; ++i) {
        f[i] = game_.interface_frame(p.ui_number(251 + i, 86 + i));
        double x0, y0, x1, y1;
        if (game_.frame_rect(f[i], x0, y0, x1, y1)) fw[i] = x1 - x0, fh[i] = y1 - y0;
        else fw[i] = fh[i] = 0;
    }
    if (fw[0] <= 0 || fw[4] <= 0 || fh[4] <= 0 || fw[7] <= 0) return;
    size_t first = list.items.size();
    auto put = [&](int i, double px, double py) { game_.draw_frame(list, f[i], x + px, y + py, opacity); };
    // Aozora CHelpChip::Build9Slice (0x40fbe0): right/bottom shadow pieces extend outside w x h to (w+5) x (h+5).
    bool ext_shadow = !p.is_majikoi_family() && (fw[2] > fw[1] || fh[6] > fh[3]);
    double rx = ext_shadow ? (w - fw[0]) : (w - fw[2]);
    double by = ext_shadow ? (h - fh[0]) : (h - fh[6]);
    double clip_w = ext_shadow ? (w + (fw[2] - fw[1])) : w;
    double clip_h = ext_shadow ? (h + (fh[6] - fh[3])) : h;
    put(0, 0, 0);
    for (double tx = fw[0]; tx < rx; tx += fw[0]) put(1, tx, 0);
    put(2, rx, 0);
    for (double ty = fh[1]; ty < by; ty += fh[4]) {
        put(3, 0, ty);
        for (double tx = fw[3]; tx < rx; tx += fw[4]) put(4, tx, ty);
        put(5, ext_shadow ? rx : (w - fw[5]), ty);
    }
    put(6, 0, by);
    for (double tx = fw[6]; tx < rx; tx += fw[7]) put(7, tx, ext_shadow ? by : (h - fh[7]));
    put(8, ext_shadow ? rx : (w - fw[8]), ext_shadow ? by : (h - fh[8]));
    for (size_t i = first; i < list.items.size(); ++i) {
        DrawItem& it = list.items[i];
        it.clip_x = static_cast<float>(x), it.clip_y = static_cast<float>(y);
        it.clip_w = static_cast<float>(clip_w), it.clip_h = static_cast<float>(clip_h);
    }
}

// The box of the info panels (CSaveInfo, CEventInfo) as their draw's first step (0x45da60) puts
// it: the help chip (made once as a texture of w × h by 0x45dc40) at its place while shown; while
// fading in or out (states 3 / 6) stretched about the centre (cx, cy) to cx ± w × s / 512, cy ±
// h × s / 512 (toward zero), s = the panel's counter's value from 0x120 to 0x100, at its alpha.
void draw_info_chip(Game& g, DrawList& list, const GameProfile& p, int cx, int cy, int w, int h, int s, double alpha) {
    int left = cx - w / 2, top = cy - h / 2;
    size_t first = list.items.size();
    draw_help_chip(g, list, p, left, top, w, h, alpha);
    if (s == 256 || w <= 0 || h <= 0) return;
    double l = cx - w * s / 512, r = cx + w * s / 512, t = cy - h * s / 512, b = cy + h * s / 512;
    double kx = (r - l) / w, ky = (b - t) / h;
    for (size_t i = first; i < list.items.size(); ++i) {
        DrawItem& it = list.items[i];
        it.x = static_cast<float>(l + (it.x - left) * kx);
        it.y = static_cast<float>(t + (it.y - top) * ky);
        it.w = static_cast<float>(it.w * kx);
        it.h = static_cast<float>(it.h * ky);
        if (it.clip_w > 0) {
            it.clip_x = static_cast<float>(l + (it.clip_x - left) * kx);
            it.clip_y = static_cast<float>(t + (it.clip_y - top) * ky);
            it.clip_w = static_cast<float>(it.clip_w * kx);
            it.clip_h = static_cast<float>(it.clip_h * ky);
        }
    }
}

std::unique_ptr<GameScreen> make_classic_save_screen(Game& game, bool save); // game_ui_aozora.cpp
std::unique_ptr<GameScreen> make_classic_save_dock(Game& game);

std::unique_ptr<GameScreen> make_save_screen(Game& game, bool save) {
    if (PlatinumUi* ui = game.platinum()) return make_platinum_saves(*ui, save, [&game] { game.close_screen(); });
    if (!game.profile().is_majikoi_family()) return make_classic_save_screen(game, save); // and Parfait's (same design)
    if (game.profile().is_parfait_remake()) return make_parfait_remake_save_screen(game, save);
    return make_majikoi_save_screen(game, save);
}
std::unique_ptr<GameScreen> make_save_dock(Game& game) {
    if (!game.profile().is_majikoi_family()) return make_classic_save_dock(game);
    if (game.profile().is_parfait_remake()) return make_parfait_remake_save_screen(game, true);
    return make_majikoi_save_screen(game, true);
}

void screen_ui::info_chip(Game& g, DrawList& list, int cx, int cy, int w, int h, int s, double alpha) {
    draw_info_chip(g, list, g.profile(), cx, cy, w, h, s, alpha);
}

// =============================================================================
// Legacy (Parfait 2005 / Aozora 2006) — Interactive Native Config Screen
// =============================================================================
// Uses TitleBar.ani (CONFIG MENU), TabBar.ani (SYSTEM / MESSAGE / SOUND), Slider.ani,
// RadioButton.ani, and CheckButton.ani so Parfait & Aozora (which do not ship Majikoi's
// Button.dat) have a complete, responsive, real-time Config screen.
class LegacyConfigScreen : public HitScreen {
public:
    explicit LegacyConfigScreen(Game& game) : HitScreen(game) {}

    bool backdrop() const override { return true; }

    void draw(DrawList& list) override {
        hits_.clear();
        sliders_.clear();
        int64_t frame = game_.now() * 60 / 1000;
        if (stepped_ < 0) stepped_ = frame;
        for (; stepped_ < frame; ++stepped_)
            if (fade_ < 10) ++fade_;
        double a = fade_ / 10.0;
        bool parfait = game_.profile().generation == Generation::Parfait;
        const GameProfile::Rules& rules = game_.profile().rules;
        uint32_t panel_bg = rules.legacy_config_panel_bg;
        uint32_t border = rules.legacy_config_border;
        uint32_t track_bg = rules.legacy_config_track_bg;
        uint32_t track_fill = rules.legacy_config_track_fill;

        // Top TitleBar ("CONFIG MENU")
        game_.draw_spm(list, "TitleBar.ani", 2, 0.0, 35.0 * a - 35.0, a);

        // Main card container
        double cx = 56.0, cy = 54.0, cw = 688.0, ch = 468.0;
        game_.fill(list, cx - 2, cy - 2, cw + 4, ch + 4, (static_cast<uint32_t>(a * 170) << 24) | border);
        game_.fill(list, cx, cy, cw, ch, (static_cast<uint32_t>(a * 228) << 24) | panel_bg);

        // Top section tabs: 0 = SYSTEM, 1 = MESSAGE, 2 = SOUND
        static const char* const kTabs[3] = {"SYSTEM", "MESSAGE", "SOUND"};
        for (int t = 0; t < 3; ++t) {
            double tx = cx + 16.0 + t * 144.0, ty = cy + 14.0, tw = 134.0, th = 30.0;
            bool active = (page_ == t);
            bool is_hot = hot(tx, ty, tw, th);
            uint32_t col = active ? (parfait ? 0xE8B47418u : 0xE82563EBu)
                         : is_hot ? (parfait ? 0xD0247034u : 0xD01E4474u)
                                  : (parfait ? 0xA0103C1Cu : 0xA0122848u);
            game_.fill(list, tx, ty, tw, th, (static_cast<uint32_t>(((col >> 24) & 0xff) * a) << 24) | (col & 0xFFFFFFu));
            TextStyle ts = style(15, 14);
            ts.top = ts.bottom = (active || is_hot) ? 0xFFFFFFB8u : 0xFFE8F0F0u;
            ts.gradient = false;
            double lw = text_width(utf8_to_utf32(kTabs[t]), ts);
            draw_text(list, kTabs[t], ts, tx + (tw - lw) * 0.5, ty + 7.0, a);
            hits_.push_back({tx, ty, tw, th, [this, t] {
                game_.play_system_se(1);
                page_ = t;
            }});
        }

        // Reset defaults & Close buttons at top right of card
        draw_pill(list, cx + cw - 238.0, cy + 14.0, 134.0, 30.0, "デフォルト", a, parfait, [this] {
            game_.play_system_se(1);
            Game& g = game_;
            g.confirm(4, [&g] {
                g.settings().reset_to_defaults();
                g.apply_settings();
                g.save_settings();
            });
        });
        draw_pill(list, cx + cw - 96.0, cy + 14.0, 80.0, 30.0, "戻る", a, parfait, [this] {
            game_.play_system_se(2);
            game_.save_settings();
            close();
        });

        game_.fill(list, cx + 16.0, cy + 54.0, cw - 32.0, 1.0, (static_cast<uint32_t>(a * 110) << 24) | border);

        Settings& s = game_.settings();
        double y = cy + 72.0;

        auto draw_slider_row = [&](int id, const char* label, double val, std::function<void(double)> set_val) {
            TextStyle ts = style(17, 16);
            ts.top = ts.bottom = 0xFFF4F8F4u;
            ts.gradient = false;
            draw_text(list, label, ts, cx + 28.0, y + 4.0, a);

            double sx = cx + 260.0, sw = 320.0, sy = y + 13.0;
            game_.fill(list, sx, sy - 3.0, sw, 6.0, (static_cast<uint32_t>(a * 220) << 24) | track_bg);
            game_.fill(list, sx, sy - 3.0, sw * std::clamp(val, 0.0, 1.0), 6.0,
                       (static_cast<uint32_t>(a * 235) << 24) | track_fill);
            double kx = sx + sw * std::clamp(val, 0.0, 1.0);
            if (game_.engine().load_spm("Slider.ani"))
                game_.draw_spm(list, "Slider.ani", dragging_id_ == id ? 1 : 0, kx, sy, a);
            else
                game_.fill(list, kx - 7, sy - 7, 14, 14, (static_cast<uint32_t>(a * 255) << 24) | border);

            char pct[16];
            snprintf(pct, sizeof(pct), "%d%%", static_cast<int>(std::lround(val * 100.0)));
            TextStyle ps = style(15, 13);
            ps.top = ps.bottom = 0xFFE0ECE0u;
            ps.gradient = false;
            draw_text(list, pct, ps, sx + sw + 18.0, y + 5.0, a);

            sliders_.push_back({id, sx, sy - 14.0, sw, 28.0, std::move(set_val)});
            y += 46.0;
        };

        auto draw_toggle_row = [&](const char* label, bool on, std::function<void()> toggle) {
            TextStyle ts = style(17, 16);
            ts.top = ts.bottom = 0xFFF4F8F4u;
            ts.gradient = false;
            draw_text(list, label, ts, cx + 28.0, y + 4.0, a);

            double bx = cx + 260.0, by = y + 2.0;
            if (game_.engine().load_spm("CheckButton.ani")) {
                game_.draw_spm(list, "CheckButton.ani", on ? 1 : 0, bx, by + 2.0, a);
            } else {
                game_.fill(list, bx, by + 2.0, 20.0, 20.0, (static_cast<uint32_t>(a * 220) << 24) | (on ? track_fill : track_bg));
            }
            TextStyle vs = style(15, 14);
            vs.top = vs.bottom = on ? 0xFFFFFFA8u : 0xFFB0C0B8u;
            vs.gradient = false;
            draw_text(list, on ? "ON" : "OFF", vs, bx + 30.0, by + 4.0, a);
            hits_.push_back({bx - 4.0, by - 2.0, 140.0, 28.0, [this, fn = std::move(toggle)] {
                game_.play_system_se(1);
                fn();
                game_.apply_settings();
                game_.save_settings();
            }});
            y += 42.0;
        };

        if (page_ == 0) { // SYSTEM
            bool full = s.option(Settings::ScreenModeRow) != 2;
            TextStyle ts = style(17, 16);
            ts.top = ts.bottom = 0xFFF4F8F4u;
            ts.gradient = false;
            draw_text(list, "画面モード", ts, cx + 28.0, y + 4.0, a);
            draw_radio(list, cx + 260.0, y + 2.0, "ウィンドウ", !full, a, [this] {
                game_.settings().options[Settings::ScreenModeRow] = 2;
                game_.apply_settings();
                game_.save_settings();
            });
            draw_radio(list, cx + 410.0, y + 2.0, "フルスクリーン", full, a, [this] {
                game_.settings().options[Settings::ScreenModeRow] = 0;
                game_.apply_settings();
                game_.save_settings();
            });
            y += 44.0;

            draw_slider_row(1, "画面効果速度", s.sliders.count(94) ? s.sliders[94] : 0.75, [this](double v) {
                game_.settings().sliders[94] = v;
                game_.settings().sliders[93] = v;
                game_.settings().sliders[95] = v;
                game_.apply_settings();
            });
            draw_slider_row(2, "ウィンドウ透明度", s.window_opacity, [this](double v) {
                game_.settings().window_opacity = std::clamp(v, 0.1, 1.0);
                game_.apply_settings();
            });
            draw_toggle_row("BGM曲名表示", s.option(Settings::BgmTitleRow) == 0, [this] {
                auto& v = game_.settings().options[Settings::BgmTitleRow];
                v = (v == 0) ? 1 : 0;
            });
            draw_toggle_row("カーソル自動非表示", s.option(1126) != 0, [this] {
                game_.settings().options[1126] = game_.settings().option(1126) != 0 ? 0 : 1;
            });
            draw_toggle_row("セーブ/ロード確認", s.option(96) == 0, [this] {
                int nv = (game_.settings().option(96) == 0) ? 1 : 0;
                game_.settings().options[96] = nv;
                game_.settings().options[98] = nv;
            });
            draw_toggle_row("終了/タイトル確認", s.option(116) == 0, [this] {
                int nv = (game_.settings().option(116) == 0) ? 1 : 0;
                game_.settings().options[114] = nv;
                game_.settings().options[116] = nv;
            });
        } else if (page_ == 1) { // MESSAGE
            draw_slider_row(10, "文字表示速度", s.text_speed / 32.0, [this](double v) {
                game_.settings().text_speed = static_cast<int>(std::lround(v * 32.0));
                game_.apply_settings();
            });
            draw_slider_row(11, "オートモード速度", s.auto_speed / 32.0, [this](double v) {
                game_.settings().auto_speed = static_cast<int>(std::lround(v * 32.0));
                game_.apply_settings();
            });
            draw_slider_row(12, "スキップ速度", s.skip_speed / 8.0, [this](double v) {
                game_.settings().skip_speed = static_cast<int>(std::lround(v * 8.0));
                game_.apply_settings();
            });
            draw_toggle_row("未読テキストスキップ", s.skip_unread(), [this] {
                game_.settings().options[Settings::SkipModeRow] = game_.settings().skip_unread() ? 1 : 0;
            });
            draw_toggle_row("句読点ウェイト", s.option(Settings::PunctuationWaitRow) == 0, [this] {
                auto& v = game_.settings().options[Settings::PunctuationWaitRow];
                v = (v == 0) ? 1 : 0;
            });

            // Font switcher
            TextStyle ts = style(17, 16);
            ts.top = ts.bottom = 0xFFF4F8F4u;
            ts.gradient = false;
            draw_text(list, "フォント選択", ts, cx + 28.0, y + 6.0, a);
            draw_pill(list, cx + 260.0, y + 2.0, 38.0, 28.0, "◀", a, parfait, [this] {
                game_.play_system_se(1);
                game_.cycle_font(-1);
                game_.save_settings();
            });
            std::string fn = s.font.empty() ? "標準フォント" : s.font;
            TextStyle fs = style(15, 14);
            fs.top = fs.bottom = 0xFFFFFFC0u;
            fs.gradient = false;
            draw_text(list, fn, fs, cx + 308.0, y + 7.0, a);
            draw_pill(list, cx + 540.0, y + 2.0, 38.0, 28.0, "▶", a, parfait, [this] {
                game_.play_system_se(1);
                game_.cycle_font(1);
                game_.save_settings();
            });
        } else { // SOUND
            draw_slider_row(20, "マスター音量", s.master_volume, [this](double v) {
                game_.settings().master_volume = v;
                game_.apply_settings();
            });
            draw_slider_row(21, "BGM音量", s.bgm_volume, [this](double v) {
                game_.settings().bgm_volume = v;
                game_.apply_settings();
            });
            draw_slider_row(22, "効果音 (SE) 音量", s.se_volume, [this](double v) {
                game_.settings().se_volume = v;
                game_.apply_settings();
            });
            draw_slider_row(23, "キャラクター音声", s.voice_volume, [this](double v) {
                game_.settings().voice_volume = v;
                game_.apply_settings();
            });
            draw_slider_row(24, "システム音声", s.system_volume, [this](double v) {
                game_.settings().system_volume = v;
                game_.apply_settings();
            });
        }
    }

    bool key(const std::string& name) override {
        if (name == "Escape" || name == "Back") {
            game_.play_system_se(2);
            game_.save_settings();
            close();
            return true;
        }
        return false;
    }

protected:
    void right_click() override {
        game_.play_system_se(2);
        game_.save_settings();
        close();
    }

    bool pressed(double x, double y) override {
        for (const auto& sl : sliders_) {
            if (x >= sl.x - 10 && x <= sl.x + sl.w + 10 && y >= sl.y && y <= sl.y + sl.h) {
                dragging_id_ = sl.id;
                double v = std::clamp((x - sl.x) / sl.w, 0.0, 1.0);
                sl.set(v);
                game_.play_system_se(0);
                return true;
            }
        }
        return false;
    }

    void moved(double x, double) override {
        if (dragging_id_ < 0) return;
        for (const auto& sl : sliders_) {
            if (sl.id == dragging_id_) {
                double v = std::clamp((x - sl.x) / sl.w, 0.0, 1.0);
                sl.set(v);
                return;
            }
        }
    }

    void released() override {
        if (dragging_id_ >= 0) {
            dragging_id_ = -1;
            game_.save_settings();
        }
    }

private:
    struct SliderHit {
        int id;
        double x, y, w, h;
        std::function<void(double)> set;
    };

    void draw_pill(DrawList& list, double x, double y, double w, double h, const char* text, double a, bool parfait,
                   std::function<void()> click) {
        bool is_hot = hot(x, y, w, h);
        uint32_t col = parfait ? (is_hot ? 0xD8287C38u : 0xA812421Eu) : (is_hot ? 0xD82563EBu : 0xA8143058u);
        game_.fill(list, x, y, w, h, (static_cast<uint32_t>(((col >> 24) & 0xff) * a) << 24) | (col & 0xFFFFFFu));
        TextStyle ts = style(14, 13);
        ts.top = ts.bottom = is_hot ? 0xFFFFFFB8u : 0xFFF0F8F0u;
        ts.gradient = false;
        double tw = text_width(utf8_to_utf32(text), ts);
        draw_text(list, text, ts, x + (w - tw) * 0.5, y + (h - 16.0) * 0.5, a);
        hits_.push_back({x, y, w, h, std::move(click)});
    }

    void draw_radio(DrawList& list, double x, double y, const char* label, bool on, double a, std::function<void()> click) {
        if (game_.engine().load_spm("RadioButton.ani"))
            game_.draw_spm(list, "RadioButton.ani", on ? 1 : 0, x, y + 2.0, a);
        else
            game_.fill(list, x, y + 4.0, 16.0, 16.0, (static_cast<uint32_t>(a * 220) << 24) | (on ? 0x48B858u : 0x203828u));
        TextStyle ts = style(15, 14);
        ts.top = ts.bottom = on ? 0xFFFFFFA8u : 0xFFD0DCD4u;
        ts.gradient = false;
        draw_text(list, label, ts, x + 26.0, y + 4.0, a);
        hits_.push_back({x - 4.0, y - 2.0, 140.0, 28.0, [this, fn = std::move(click)] {
            game_.play_system_se(1);
            fn();
        }});
    }

    int page_ = 0;
    int fade_ = 0;
    int dragging_id_ = -1;
    int64_t stepped_ = -1;
    std::vector<SliderHit> sliders_;
};

std::unique_ptr<GameScreen> make_aozora_config_screen(Game& game); // game_ui_aozora.cpp
std::unique_ptr<GameScreen> make_parfait_config_screen(Game& game); // game_ui_aozora.cpp

std::unique_ptr<GameScreen> make_config_screen(Game& game) {
    if (PlatinumUi* ui = game.platinum()) return make_platinum_settings(*ui, [&game] { game.close_screen(); });
    if (game.profile().generation == Generation::Aozora) return make_aozora_config_screen(game);
    if (game.profile().generation == Generation::Parfait) return make_parfait_config_screen(game);
    if (game.profile().is_parfait_remake()) return make_parfait_remake_config_screen(game);
    if (!game.profile().is_majikoi_family() && game.raw_button_def(68).is_null())
        return std::make_unique<LegacyConfigScreen>(game);
    return make_majikoi_config_screen(game);
}

std::unique_ptr<GameScreen> make_classic_extras_screen(Game& game, int mode, std::function<void(int, int)> play);

std::unique_ptr<GameScreen> make_extras_screen(Game& game, int mode, int allowed, std::function<void(int, int)> play) {
    if (PlatinumUi* ui = game.platinum()) return make_platinum_extras(*ui, std::min(mode, 2));
    if (!game.profile().is_majikoi_family()) return make_classic_extras_screen(game, mode, std::move(play));
    return make_majikoi_extras_screen(game, mode, allowed, std::move(play));
}

} // namespace nexas
