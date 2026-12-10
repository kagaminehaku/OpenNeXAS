// The engine's own screens (まじこい.exe draws these natively): save / load, config, the extras
// lists and the CG gallery. Each screen rebuilds its clickable areas while drawing.
#include "game.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>

namespace nexas {

namespace {

constexpr double W = Game::ScreenWidth, H = Game::ScreenHeight;

// An exe counter in mode 2 (0x41dedd): it moves by n, n - 1, … 1 a frame to n (n + 1) / 2; n =
// (32 - [0x632ac8]) × 8 / 16 = 8 for the confirmation window, the NEW icon and the slot panel.
struct Mode2Counter {
    int n = 8, total = 36, t = 0, inc = 8;
    void start() { t = 0, inc = n; }
    void step() {
        if (t < total) t += inc, --inc;
    }
    // Backwards (0x41dfe4): the step grows back by one, then comes off, so it retraces the steps.
    void back() {
        if (t > 0) ++inc, t -= inc;
    }
    bool done() const { return t >= total; }
    bool at_start() const { return t <= 0; } // 0x41e070
    // value(from, to) (0x41e120): from + (to - from) × t / total, the division toward zero.
    int value(int from, int to) const { return from + (to - from) * t / total; }
};

struct Hit {
    double x, y, w, h;
    std::function<void()> click;
    std::string help;
    bool enabled = true;
};

TextStyle style(double size, double char_width) {
    TextStyle s;
    s.font_size = size;
    s.char_width = char_width;
    s.max_row_width = 760;
    return s;
}

bool inside(const Hit& h, double x, double y) { return x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h; }

// A screen with clickable areas collected while drawing.
class HitScreen : public GameScreen {
public:
    using GameScreen::GameScreen;

    void pointer(int type, double x, double y, int button) override {
        px_ = x;
        py_ = y;
        if (type == 0) {
            moved(x, y);
            return;
        }
        if (type == 2) {
            released();
            return;
        }
        if (button == 1) {
            right_click();
            return;
        }
        if (button != 0) return;
        if (pressed(x, y)) return;
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
            if (inside(*it, x, y)) {
                if (it->enabled && it->click) {
                    auto click = it->click; // may destroy this screen
                    click();
                }
                return;
            }
    }

protected:
    virtual void right_click() { close(); }
    virtual bool pressed(double, double) { return false; }
    virtual void moved(double, double) {}
    virtual void released() {}

    bool hot(double x, double y, double w, double h) const { return px_ >= x && px_ < x + w && py_ >= y && py_ < y + h; }

    // Text button in the message font; brighter while the pointer is over it.
    void text_button(DrawList& list, const std::string& text, double size, double x, double y, std::function<void()> click,
                     bool enabled = true) {
        TextStyle s = style(size, size - 2);
        double w = text_width(utf8_to_utf32(text), s) + 4, h = size + 8;
        if (enabled && hot(x, y, w, h)) s.top = 0xFFFFF0C8;
        draw_text(list, text, s, x, y, enabled ? 1 : 0.45);
        hits_.push_back({x, y, w, h, std::move(click), "", enabled});
    }

    std::vector<Hit> hits_;
    double px_ = -1, py_ = -1;
};

} // namespace

// 7: a save's comment, 8: its date, 9: NO DATA; 1 / 2: a choice's text picked before / not.
uint32_t ui_colour(const GameProfile& p, int i) {
    if (p.generation != Generation::Majikoi) {
        switch (i) {
        case 1: return 0xFFE8A0u;
        case 2: return 0xFFFFFFu;
        case 7: return p.generation == Generation::Aozora ? 0xD8F0FFu : 0xFFFFFFu;
        case 8: return 0xFFE840u; // warm yellow-gold dates & chapter caption (Aozora/Parfait)
        case 9: return 0xFFFFFFu;
        case 10: return 0xFFE880u;
        default: return 0xFFFFFFu;
        }
    }
    auto ch = [&](int c) { return static_cast<uint32_t>(std::clamp(p.number(c, 255), 0, 255)); };
    return ch(361 + 3 * i) << 16 | ch(362 + 3 * i) << 8 | ch(363 + 3 * i);
}

uint32_t glow_colour(const GameProfile& p, int on, int pulse) {
    int g = counter_cos(pulse, 64, on, 0);
    auto ch = [&](int col, int fallback) { return static_cast<uint32_t>(g * p.number(col, fallback) / 255) & 0xff; };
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
    if (p.generation != Generation::Majikoi) {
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
    game_.draw_frame(list, game_.interface_frame(p.number(180, 26)), x, 0, c);

    int top_frame = game_.interface_frame(p.number(181, 27)), mid_frame = game_.interface_frame(p.number(182, 28)),
        bottom_frame = game_.interface_frame(p.number(183, 29));
    int len = thumb_length(), y0 = thumb_top(), top_h = height(top_frame), mid_h = height(mid_frame),
        bottom_h = height(bottom_frame);
    game_.draw_frame(list, top_frame, x, y0, c);
    for (int y = top_h; mid_h > 0 && y < len - bottom_h; y += mid_h) game_.draw_frame(list, mid_frame, x, y0 + y, c);
    game_.draw_frame(list, bottom_frame, x, y0 + len - bottom_h, c);

    int pulse = static_cast<int>(std::max<int64_t>(0, frames - SlideFrames()) % 64);
    double glow = counter_cos(pulse, 64, 0, 256) / 256.0;
    if (*pos_ != 0) draw_glow(list, p.number(184, 30), 1, 14, x, glow);
    if (*pos_ != max()) draw_glow(list, p.number(185, 31), 2, 25, x, glow);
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
    const GameProfile& p = game_.profile();
    return p.generation == Generation::Majikoi ? p.number(42, 30) : p.layout.scroll_bar_width;
}
double ScrollBar::x(double c) const { return Game::ScreenWidth - width() * c; }
int ScrollBar::track() const {
    return game_.profile().generation == Generation::Majikoi
               ? Game::ScreenHeight - width() - 70
               : Game::ScreenHeight - 70;
}
int ScrollBar::thumb_length() const { return std::max(game_.profile().number(43, 64), track() * shown_ / total_); }
int ScrollBar::thumb_top() const { return TrackTop + (max() == 0 ? 0 : (track() - thumb_length()) * *pos_ / max()); }

int ScrollBar::height(int frame) {
    double h = 0;
    for (const auto& piece : game_.frame_pieces(frame)) h = std::max(h, piece.dy + piece.dh);
    return static_cast<int>(h);
}

bool ScrollBar::in_button(int row, double x, double px, double py) {
    Json b = game_.button_def(row);
    if (!b.is_null()) return arrows_[row - 1].hit(game_, x + b["X"].as_int(), b["Y"].as_int(), px, py);
    if (game_.profile().generation != Generation::Majikoi) {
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

namespace {

// --- Save / load: the exe's save list (docs/engine-notes.md, "Save list") ---
//
// The title bar (CTabBar-like CTitleBar 0x484690) at the top, ten items (CSaveMenu 0x460ca0) of
// Button.dat rows 15-24 below it, the tab bar (CTabBar 0x484510) with rows 36-43 at the bottom,
// the scroll bar on the right, over the system-screen backdrop. The save bar (CSaveBar) closes
// while a system screen is open (0x482889: [0x632cec] = 0x40). Not read yet: the items' slide in
// from the bar, moving / deleting / editing a slot, the overwrite and load confirmations.

// The scroll position, kept between openings like the exe's [0x632828].
int g_save_scroll = 0;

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
        f[i] = game_.interface_frame(p.number(251 + i, 86 + i));
        double x0, y0, x1, y1;
        if (game_.frame_rect(f[i], x0, y0, x1, y1)) fw[i] = x1 - x0, fh[i] = y1 - y0;
        else fw[i] = fh[i] = 0;
    }
    if (fw[0] <= 0 || fw[4] <= 0 || fh[4] <= 0 || fw[7] <= 0) return;
    size_t first = list.items.size();
    auto put = [&](int i, double px, double py) { game_.draw_frame(list, f[i], x + px, y + py, opacity); };
    put(0, 0, 0);
    for (double tx = fw[0]; tx < w; tx += fw[0]) put(1, tx, 0);
    put(2, w - fw[2], 0);
    for (double ty = fh[1]; ty < h; ty += fh[4]) {
        put(3, 0, ty);
        for (double tx = fw[3]; tx < w; tx += fw[4]) put(4, tx, ty);
        put(5, w - fw[5], ty);
    }
    put(6, 0, h - fh[6]);
    for (double tx = fw[6]; tx < w; tx += fw[7]) put(7, tx, h - fh[7]);
    put(8, w - fw[8], h - fh[8]);
    for (size_t i = first; i < list.items.size(); ++i) {
        DrawItem& it = list.items[i];
        it.clip_x = static_cast<float>(x), it.clip_y = static_cast<float>(y);
        it.clip_w = static_cast<float>(w), it.clip_h = static_cast<float>(h);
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

// The text of the extras' event panel: type 0x400, window-type table entry 10 (0x57d288): size
// group 14 (columns 480-483), wrapped at the panel's width.
TextStyle extras_text_style(const GameProfile& p, uint32_t rgb, int width) {
    TextStyle s;
    s.char_width = p.number(480, 16);
    s.font_size = p.number(481, 21);
    s.row_pitch = s.font_size + p.number(483, 0);
    s.max_row_width = width;
    s.top = s.bottom = 0xFF000000u | rgb;
    s.gradient = false;
    s.outline = 0;
    return s;
}

// A text whose rows are each centred in `width` (CString +0x1c4, set by entry field 5 = 2; the
// row's glyphs moved at each row end by (width - glyph width - last glyph's x + first glyph's x) /
// 2, toward zero, 0x46c200).
void draw_centred_rows(DrawList& list, const std::string& utf8, const TextStyle& style, double x, double y, int width,
                       double opacity) {
    auto runs = layout_text(utf8_to_utf32(utf8), {}, style);
    std::map<int, std::pair<double, double>> rows; // row → first and last glyph x
    for (const auto& r : runs) {
        double gx = r.x;
        for (char32_t c : r.text) {
            auto it = rows.find(r.row);
            if (it == rows.end()) rows[r.row] = {gx, gx};
            else it->second.second = gx;
            gx += c < 0x80 || (c >= 0xFF61 && c <= 0xFF9F) || c == 0xA5 || c == 0x203E ? r.w / 2 : r.w;
        }
    }
    TextStyle one = style;
    one.max_row_width = 1e9;
    for (const auto& r : runs) {
        const auto& row = rows[r.row];
        double offset = std::trunc((width - style.char_width - row.second + row.first) / 2);
        draw_text(list, utf32_to_utf8(r.text), one, x + r.x + offset, y + r.y, opacity);
    }
}

class SaveScreen : public HitScreen {
public:
    SaveScreen(Game& game, bool save)
        : HitScreen(game), save_(save), opened_frame_(game.now() * 60 / 1000),
          bar_(game, &(g_save_scroll = std::clamp(game.settings().save_scroll, 0, rows_of(game) - Shown)), rows_of(game), Shown, 1) {
        newest_ = newest_slot();
        for (int k = 0; k < 8; ++k) tabs_[k] = ExeButton::of(game_.button_def(36 + k));
        new_fade_.start();
    }

    ~SaveScreen() override { game_.settings().save_scroll = g_save_scroll; }
    bool backdrop() const override { return true; }
    void begin_close() override {
        if (closing_ < 0) closing_ = game_.now() * 60 / 1000;
        hits_.clear();
        game_.hide_help();
    }
    // Gone once the items have slid back to the bar (0x461130: 32 - [0x632ac8] frames); the bars
    // are back sooner.
    bool closed() const override { return closing_ >= 0 && game_.now() * 60 / 1000 - closing_ >= SlideFrames(); }

    void draw(DrawList& list) override {
        hits_.clear();
        int64_t frame = game_.now() * 60 / 1000;
        step(frame);
        const GameProfile& p = game_.profile();
        Engine& engine = game_.engine();
        // A bar's counter: (32 - [0x632ac8]) × 8 / 16 frames from opening (0x4845b5), linear; it
        // counts back down once the screen closes (0x484524).
        double c = bar_counter(frame);

        // Title bar (0x484690): column 237 + 0 save / 1 load at (0, 35 × c - 35), alpha c.
        game_.draw_frame(list, game_.interface_frame(p.number(237 + (save_ ? 0 : 1), 72 + (save_ ? 0 : 1))), 0, 35 * c - 35, c);

        // The items (0x460ca0), each at its slide (item_x).
        for (int i = 0; i < Shown; ++i) {
            size_t first = list.items.size();
            draw_item(list, engine, p, i, frame);
            double dx = item_x(i, frame);
            for (size_t k = first; k < list.items.size(); ++k) {
                list.items[k].x += static_cast<float>(dx);
                if (list.items[k].clip_w > 0) list.items[k].clip_x += static_cast<float>(dx);
            }
            if (!hits_.empty() && hits_.back().y == 35 + 50.0 * i) hits_.back().x += dx;
        }

        // The scroll bar (CScrollBar, made for the list at 0x4396a5).
        bar_.draw(list, c, frame - opened_frame_);

        // Tab bar (0x484510): column 201 at (30 × c - 30, 600 - 30 - 35), its buttons 36-43 on it:
        // the first slot shown becomes 1, 25, 50, 75 or the first autosave.
        double tab_x = p.number(42, 30) * c - p.number(42, 30), tab_y = H - p.number(42, 30) - 35;
        int a = static_cast<int>(256 * c);
        bool has_btn_dat = !game_.button_def(36).is_null();
        if (has_btn_dat) {
            game_.draw_frame(list, game_.interface_frame(p.number(201, 37)), tab_x, tab_y, c);
            for (int k = 0; k < 8; ++k) {
                Json d = game_.button_def(36 + k);
                if (!d.is_null()) tabs_[k].draw(game_, list, tab_x + d["X"].as_double(), tab_y + d["Y"].as_double(), k < 5 || mode_ == k - 4, a);
            }
        } else if (game_.engine().load_spm("TabBarButton.ani")) {
            // Aozora: TabBarButton.ani frames 4..8 are 80x30 glossy pills ("1~", "25~", "50~", "75~", "AUTO").
            for (int k = 0; k < 5; ++k) {
                double bx = tab_x + 80.0 * k;
                game_.draw_spm(list, "TabBarButton.ani", 4 + k, bx, tab_y, c);
                if (tabs_[k].hover_value() > 0)
                    game_.draw_spm(list, "TabBarButton.ani", 4 + k, bx, tab_y, c, 0x2000,
                                   glow_colour(p, tabs_[k].hover_value(), tabs_[k].pulse));
            }
        } else {
            // Parfait: TabBar.ani frame 1 (408x32) already has the five green/gold pills baked in.
            game_.draw_frame(list, game_.interface_frame(p.number(201, 37)), tab_x, tab_y, c);
            for (int k = 0; k < 5; ++k) {
                if (tabs_[k].hovered)
                    game_.fill(list, tab_x + 80.0 * k + 3, tab_y + 3, 74, 26, 0x40FFE880u);
            }
        }

        // Aozora / Parfait bottom-right SystemBar (TITLE / EXIT / BACK).
        if (p.generation != Generation::Majikoi)
            game_.draw_bar(list, game_.system_bar_x(), 54, Game::system_buttons(), system_hover_, c);

        if (closing_ < 0) draw_panel(list, engine, p, frame);
    }

    // The save bar in play (Game::draw_save_bar): the ten items docked at the bar's x with its
    // alpha (CSaveMenu state 0, 0x460875: x = the bar's, alpha = the bar's), so their left 30 px
    // show in the bar; the hovered one gets its panel to its left (anchor 2).
    void draw_docked(DrawList& list, double x, double alpha) override {
        docked_ = true;
        dock_x_ = x;
        hits_.clear();
        int64_t frame = game_.now() * 60 / 1000;
        step(frame);
        const GameProfile& p = game_.profile();
        Engine& engine = game_.engine();
        for (int i = 0; i < Shown; ++i) {
            size_t first = list.items.size();
            draw_item(list, engine, p, i, frame);
            for (size_t k = first; k < list.items.size(); ++k) {
                list.items[k].x += static_cast<float>(x);
                if (list.items[k].clip_w > 0) list.items[k].clip_x += static_cast<float>(x);
                list.items[k].opacity *= static_cast<float>(alpha);
            }
            if (!hits_.empty() && hits_.back().y == 35 + 50.0 * i) hits_.back().x += x;
        }
        draw_panel(list, engine, p, frame);
    }

    void pointer(int type, double x, double y, int button) override {
        if (closing_ >= 0) return;
        if (docked_) {
            // In play the items answer the help line of their panel: 「■左クリックでセーブ /
            // 右クリックでロード」.
            px_ = x;
            py_ = y;
            if (type != 1 || (button != 0 && button != 1)) return;
            for (int i = 0; i < Shown; ++i)
                if (hot(dock_x_, 35 + 50.0 * i, ItemWidth, 50)) {
                    int slot = slot_of(g_save_scroll + i);
                    if (button == 0 && g_save_scroll + i + 1 < FirstAuto && game_.can_save()) choose(slot);
                    else if (button == 1) load_docked(slot);
                    return;
                }
            return;
        }
        if (type == 0) {
            int tab = tab_at(x, y);
            for (int k = 0; k < 8; ++k) {
                bool on = k == tab;
                if (on && !tabs_[k].hovered) game_.play_system_se(0);
                tabs_[k].hovered = on;
            }
            if (game_.profile().generation != Generation::Majikoi) {
                int sh = game_.bar_button_at(x, y, game_.system_bar_x(), Game::system_buttons());
                if (sh >= 0 && sh != system_hover_) game_.play_system_se(0);
                system_hover_ = sh;
            }
            std::string help = tab >= 0 ? game_.button_def(36 + tab)["Help"].as_string() : bar_.help(x, y, bar_counter(game_.now() * 60 / 1000));
            game_.show_help(help, x, y);
        }
        if (type == 1 && button == 0) {
            if (int tab = tab_at(x, y); tab >= 0) {
                press_tab(tab);
                return;
            }
            if (game_.profile().generation != Generation::Majikoi) {
                int sb = game_.bar_button_at(x, y, game_.system_bar_x(), Game::system_buttons());
                if (sb >= 0) {
                    Game::BarAction act = Game::system_buttons()[sb].action;
                    if (act == Game::BarAction::CloseMenu) close();
                    else game_.run_bar_action(act);
                    return;
                }
            }
        }
        HitScreen::pointer(type, x, y, button);
    }

    // The wheel on an item (0x42ca80, in play or in the save / load list) protects slots 1-99 or
    // lifts that (SE 1); an autosave row says 「このデータの保護は解除できません」 (SE 3). Elsewhere it
    // scrolls.
    void wheel(double dy) override {
        if (closing_ >= 0) return;
        for (int i = 0; i < Shown; ++i)
            if (docked_ ? hot(dock_x_, 35 + 50.0 * i, ItemWidth, 50) : hot(0, 35 + 50.0 * i, ItemWidth, 50) && px_ < W - 30) {
                int row = g_save_scroll + i, slot = slot_of(row);
                if (row + 1 < FirstAuto) {
                    game_.engine().set_slot_protected(slot, !game_.engine().slot_protected(slot));
                    game_.play_system_se(1);
                } else {
                    game_.info("このデータの保護は解除できません");
                    game_.play_system_se(3);
                }
                return;
            }
        bar_.wheel(dy);
    }

private:
    static int SlideFrames() { return menu_frames(1, 1); } // an item's slide: 32 - [0x632ac8] frames (0x4608e0)

    double bar_counter(int64_t frame) const {
        int64_t open = std::min<int64_t>(BarFrames(), (closing_ < 0 ? frame : closing_) - opened_frame_);
        if (closing_ >= 0) open = std::max<int64_t>(0, open - (frame - closing_));
        return static_cast<double>(open) / BarFrames();
    }

    // An item's x (CSaveMenu 0x460830): item i waits max(1, (32 - [0x632ac8]) × i / 16) frames
    // (0x461070), then slides from the save bar's x (800: the bar is closed in system screens) to
    // 0 over 32 - [0x632ac8] frames (state 3); closing, it slides from 0 back to the bar over the
    // same frames (0x461130, state 6).
    double item_x(int i, int64_t frame) const {
        if (closing_ >= 0) {
            int t = static_cast<int>(std::min<int64_t>(SlideFrames(), frame - closing_));
            return W * t / SlideFrames();
        }
        int wait = std::max(1, (32 - menu_speed()) * i / 16);
        int t = static_cast<int>(std::clamp<int64_t>(frame - opened_frame_ - wait, 0, SlideFrames()));
        return W + (-W * t) / SlideFrames();
    }

    int tab_at(double x, double y) {
        const GameProfile& p = game_.profile();
        double c = bar_counter(game_.now() * 60 / 1000);
        double tab_x = p.number(42, 30) * c - p.number(42, 30), tab_y = H - p.number(42, 30) - 35;
        if (!game_.button_def(36).is_null()) {
            for (int k = 0; k < 8; ++k) {
                Json d = game_.button_def(36 + k);
                if (!d.is_null() && tabs_[k].hit(game_, tab_x + d["X"].as_double(), tab_y + d["Y"].as_double(), x, y)) return k;
            }
            return -1;
        }
        for (int k = 0; k < 5; ++k) {
            double bx = tab_x + 80.0 * k;
            if (x >= bx && x < bx + 80.0 && y >= tab_y && y < tab_y + 32.0) return k;
        }
        return -1;
    }

    // The tab bar's buttons (the button switch, 0x42aaf1-0x42ac38): rows 36-40 scroll to slot 1,
    // 25, 50, 75 or the first autosave (table 0x57ca08); rows 41-43 switch the move / delete /
    // comment-edit mode ([0x57ee68] = 1 / 2 / 3; again: off) with its prompt line.
    void press_tab(int k) {
        static const int jumps[] = {0, 24, 49, 74, 99};
        if (k < 5) {
            bar_.set(jumps[k]);
            return;
        }
        int mode = k - 4;
        source_ = -1;
        if (mode_ == mode) {
            mode_ = 0;
            game_.info("");
            return;
        }
        mode_ = mode;
        static const char* const prompts[] = {"移動（入れ替え）するデータを選択してください", "削除するデータを選択してください",
                                              "コメントを編集するデータを選択してください"};
        game_.info(prompts[mode - 1], true);
    }

    // A right click leaves the mode (0x426250, SystemSE_Cancel), else closes the list.
    void right_click() override {
        if (mode_ != 0) {
            mode_ = 0;
            source_ = -1;
            game_.info("");
            game_.play_system_se(2);
            return;
        }
        close();
    }
    bool pressed(double x, double y) override {
        int64_t frame = game_.now() * 60 / 1000;
        return bar_.press(x, y, std::min(1.0, static_cast<double>(frame - opened_frame_) / BarFrames()));
    }
    void moved(double, double y) override { bar_.drag(y); }
    void released() override { bar_.release(); }

    // 99 slots, then 20 autosaves: the scroll bar is made for 119 rows, 10 shown (0x4396a5); a
    // row of 100 or more is drawn as an autosave (0x460ed5).
    static constexpr int Shown = 10, FirstAuto = 100;
    // 99 slots + 20 autosaves; Parfait 99 + 10 (0x41e320: 0x6d rows).
    static int rows_of(Game& g) { return g.profile().generation == Generation::Parfait ? 109 : 119; }
    static int BarFrames() { return menu_frames(8, 16); }
    static int GlowFrames() { return menu_frames(8, 16); } // +0xd5a8 (0x46053c)
    static constexpr int PulseFrames = 64;               // +0xd5c4: mode 4, 64 frames (0x460556)

    struct Glow {
        int on = 0, pulse = 0;
    };

    // The hovered slot's panel (CSaveInfo 0x45f640; vtable 0x554054: update 0x45d8f0, close
    // 0x45dc10 — the same mode-2 fade in and back out as CEventInfo): a help-chip box column 41
    // (340) wide and 110 high (140 with column 40 set), placed by 0x45e3d0 with anchor 7 for items
    // 1-5 (right-aligned with the item, 2 px below it) or 6 for items 6-10 (2 px above), or 2 when
    // docked, kept 8 px inside the screen's height. Inside (0x45fae0, column 40 = 0): the 133 × 100
    // thumbnail (columns 38 / 39) at (6, 5), or NoData (column 228) for an empty slot; the comment
    // (type 0x200 → size group 14, 176 wide) at (150, 21) and the date at (145, 81), or
    // 「<<　ＮＯ　ＤＡＴＡ　>>」 (type 0x20 → group 9) at (145, 50) — when docked, at (145, 13)
    // over the help line (also type 0x20 → group 9, 0x45feca) in colour 10 at (145, 41).
    void draw_panel(DrawList& list, Engine& engine, const GameProfile& p, int64_t) {
        int hover = -1;
        for (int i = 0; i < Shown; ++i)
            if (docked_ ? hot(dock_x_, 35 + 50.0 * i, ItemWidth, 50) : hot(0, 35 + 50.0 * i, ItemWidth, 50) && px_ < W - 30)
                hover = i;
        int hover_slot = hover >= 0 ? slot_of(g_save_scroll + hover) : -1;
        if (hover != panel_item_ || hover_slot != panel_slot_) {
            for (auto& pn : panels_) pn.closing = true;
            panel_item_ = hover;
            panel_slot_ = hover_slot;
            if (hover >= 0) {
                SavePanel pn;
                pn.item = hover;
                pn.slot = hover_slot;
                pn.docked = docked_;
                pn.dock_x = dock_x_;
                pn.fade.start();
                panels_.push_back(pn);
            }
        }
        double w = p.number(41, 340);
        double tw = p.number(38, 133), th = p.number(39, 100);
        bool legacy = p.generation != Generation::Majikoi;
        for (const auto& pn : panels_) {
            bool shown = !pn.closing && pn.fade.done();
            double alpha = shown ? 1.0 : pn.fade.value(0, 256) / 256.0;
            if (alpha <= 0) continue;
            int scale = shown ? 0x100 : pn.fade.value(0x120, 0x100); // 0x45da60
            Json info = engine.save_info(pn.slot);
            std::string caption = !info.is_null() ? info["Caption"].as_string() : "";
            bool has_cap = (p.number(40, 0) != 0) || (p.generation == Generation::Aozora && !caption.empty());
            double h = has_cap ? 140.0 : 110.0; // 0x45f610: 0x6e / 0x8c
            double item_y = 35 + 50.0 * pn.item;
            double left = ItemWidth - w;
            double top = pn.item < 5 ? item_y + 50 + 2 : item_y - 2 - h;
            if (pn.docked) { // anchor 2: left of the item, 2 px off, centred on it
                left = (pn.closing ? pn.dock_x : dock_x_) - 2 - w;
                top = item_y + std::trunc((50 - h) / 2);
            }
            top = std::max(8.0, std::min(top, H - 8 - h));
            draw_info_chip(game_, list, p, static_cast<int>(left + w / 2), static_cast<int>(top + h / 2),
                           static_cast<int>(w), static_cast<int>(h), scale, alpha);

            double thumb_y = top + (has_cap ? 35.0 : 5.0); // 0x45f840: centre - 0x23 / - 0x32
            if (has_cap && !caption.empty()) {
                TextStyle cap_s = group_style(p, 14, ui_colour(p, 8));
                cap_s.max_row_width = w - 16;
                draw_text(list, caption, cap_s, left + 8, top + 4 + Game::GlyphTop, alpha);
            }

            std::string thumb = game_.thumbnail_path(pn.slot);
            std::error_code ec;
            if (legacy) {
                uint32_t bdr = (static_cast<uint32_t>(alpha * 220) << 24) | 0x203858u;
                game_.fill(list, left + 5, thumb_y - 1, tw + 2, th + 2, bdr);
            }
            if (!info.is_null() && std::filesystem::exists(std::filesystem::u8path(thumb), ec))
                game_.draw_texture(list, {"", thumb + "|" + std::to_string(thumb_version_), false, {}}, left + 6, thumb_y,
                                   tw, th, alpha);
            else
                game_.draw_frame(list, game_.interface_frame(p.number(228, 67)), left + 6, thumb_y, alpha);

            if (info.is_null()) {
                TextStyle s = group_style(p, 9, ui_colour(p, 9));
                // In play the text moves up to (145, 13) over the bar's help (type 0x20 = group 9) in colour 10 at (145, 41).
                draw_text(list, "<<　ＮＯ　ＤＡＴＡ　>>", s, left + 145, top + (pn.docked ? 13 : 50) + Game::GlyphTop, alpha);
                if (pn.docked) {
                    TextStyle help = group_style(p, 9, ui_colour(p, 10));
                    help.max_row_width = w - 145;
                    // the exe's string (file offset 0x1529a0): "@c※左クリックでセーブ@n　右クリックでロード@n　　ホイールでデータ保護"
                    draw_text(list, utf8_to_utf32("※左クリックでセーブ\n　右クリックでロード\n　　ホイールでデータ保護"), {},
                              help, left + 145, top + 41 + Game::GlyphTop, 1 << 30, alpha);
                }
                continue;
            }
            uint32_t cc = game_.char_font_colour(info["FontColor"].as_int(-1), ui_colour(p, 7)); // 0x46002f
            TextStyle comment = group_style(p, 14, cc);
            comment.max_row_width = p.number(480, 16) * p.number(229, 44) / 4;
            double comment_y = top + (has_cap ? 32.0 : 18.0);
            double date_y = top + (has_cap ? 105.0 : 81.0);
            size_t c_first = list.items.size();
            draw_text(list, info["Summary"].as_string(), comment, left + 148, comment_y + Game::GlyphTop, alpha);
            for (size_t ci = c_first; ci < list.items.size(); ++ci) {
                list.items[ci].clip_x = static_cast<float>(left + 144);
                list.items[ci].clip_y = static_cast<float>(comment_y - 2);
                list.items[ci].clip_w = static_cast<float>(w - 150);
                list.items[ci].clip_h = static_cast<float>(std::max(1.0, date_y - comment_y - 2));
            }
            TextStyle date = group_style(p, 14, ui_colour(p, 8));
            draw_text(list, format_time(info["Time"].as_string()), date, left + 145, date_y + Game::GlyphTop, alpha);
        }
    }

    // The slot a row shows: rows 0-98 are slots 1-99, rows 99-118 the autosaves (slots 100-119 here).
    static int slot_of(int row) { return row + 1; }

    // The last slot saved ([0x632844]): here the one with the newest time.
    int newest_slot() {
        int best = -1;
        std::string best_time;
        for (int row = 0; row < rows_of(game_); ++row) {
            Json info = game_.engine().save_info(slot_of(row));
            if (info.is_null()) continue;
            std::string t = info["Time"].as_string();
            if (best < 0 || t > best_time) best = slot_of(row), best_time = t;
        }
        return best;
    }

    // Once a frame (0x460b7e): the glow counter up while the item is under the pointer, else
    // down; the pulse counter always moves on, wrapping at 64 (0x41def3).
    void step(int64_t frame) {
        if (frame_ < 0) frame_ = frame;
        for (; frame_ < frame; ++frame_) {
            new_fade_.step();
            for (auto& t : tabs_) t.step();
            for (auto& pn : panels_) pn.closing ? pn.fade.back() : pn.fade.step();
            panels_.erase(std::remove_if(panels_.begin(), panels_.end(),
                                         [](const SavePanel& pn) { return pn.closing && pn.fade.at_start(); }),
                          panels_.end());
            for (int i = 0; i < Shown; ++i) {
                bool on = docked_ ? hot(dock_x_, 35 + 50.0 * i, ItemWidth, 50)
                                  : hot(0, 35 + 50.0 * i, ItemWidth, 50) && px_ < W - 30;
                glow_[i].on = std::clamp(glow_[i].on + (on ? 1 : -1), 0, GlowFrames());
                glow_[i].pulse = (glow_[i].pulse + 1) % PulseFrames;
            }
        }
    }

    // The glow's colour (0x460bb0): the pulse between 0 and the glow counter's value, times
    // columns 361-363 / 255 per channel.
    uint32_t glow_color(int i, const GameProfile& p) const {
        return glow_colour(p, 256 * glow_[i].on / GlowFrames(), glow_[i].pulse);
    }

    // A text type's size group (window-type table 0x57d288, field 2): 0x20 → 9, 0x80 → 12,
    // 0x100 → 13; group g is columns 424 + 4g (width) and 425 + 4g (height).
    static TextStyle group_style(const GameProfile& p, int group, uint32_t rgb) {
        TextStyle s;
        if (p.generation != Generation::Majikoi) {
            // Aozora System.dat (+0x578 + 16*g) / Parfait authentic save-list font groups.
            switch (group) {
            case 9:  s.char_width = 14; s.font_size = 17; s.row_pitch = 21; break; // NO DATA
            case 12: s.char_width = 22; s.font_size = 28; s.row_pitch = 28; break; // row comment
            case 13: s.char_width = 18; s.font_size = 24; s.row_pitch = 24; break; // row date
            case 14: s.char_width = 16; s.font_size = 21; s.row_pitch = 25; break; // SaveInfo popup
            default: s.char_width = 22; s.font_size = 30; s.row_pitch = 30; break;
            }
            s.max_row_width = W;
            s.top = s.bottom = 0xFF000000u | rgb;
            s.gradient = false;
            s.outline = 1.5;
            s.outline_color = 0xFF182840u;
            return s;
        }
        s.char_width = p.number(424 + 4 * group, 22);
        s.font_size = p.number(425 + 4 * group, 30);
        s.row_pitch = s.font_size + p.number(427 + 4 * group, 0);
        s.max_row_width = W;
        s.top = s.bottom = 0xFF000000u | rgb;
        s.gradient = false;
        s.outline = 0;
        return s;
    }

    // A number from one digit set (columns `first` + 0-9): one digit at x + 15, two at x + 10
    // and x + 19 (0x460dc6). Drawn plain, then again added in the glow's colour.
    void draw_number(DrawList& list, const GameProfile& p, int first, int n, double y, uint32_t glow) {
        auto digit = [&](int d, double x) {
            int fallback = (first == 215 ? 54 : 44) + d;
            int f = game_.interface_frame(p.number(first + d, fallback));
            game_.draw_frame(list, f, x, y);
            game_.draw_frame_blit(list, f, x, y, 0x2000, glow);
        };
        if (n < 10) {
            digit(n, 15);
        } else {
            digit(n / 10, 10);
            digit(n % 10, 19);
        }
    }

    void draw_item(DrawList& list, Engine& engine, const GameProfile& p, int i, int64_t) {
        int row = g_save_scroll + i, slot = slot_of(row);
        double y = 35 + 50.0 * i;
        Json info = engine.save_info(slot);
        bool saved = !info.is_null();
        uint32_t glow = glow_color(i, p);

        // Box (0x460d16): column 203, or 204 for a protected slot (770 × 50), then added in the
        // glow's colour.
        bool prot = engine.slot_protected(slot);
        int box = game_.interface_frame(p.number(prot ? 204 : 203, prot ? 43 : 42));
        game_.draw_frame(list, box, 0, y);
        game_.draw_frame_blit(list, box, 0, y, 0x2000, glow);

        // The item's picture (0x4611a0): its texts centred in the box's height.
        double box_h = 50;
        if (!saved) {
            // 「<<　ＮＯ　ＤＡＴＡ　>>」, size group 9, centred between x 30 and 770.
            static const char* const no_data = "<<　ＮＯ　ＤＡＴＡ　>>";
            TextStyle s = group_style(p, 9, ui_colour(p, 9));
            int bytes = 0; // its cp932 length: 1 byte for ASCII and half-width kana, 2 for the rest
            for (char32_t ch : utf8_to_utf32(no_data)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
            double x = (W - 2 * p.number(42, 30) - bytes * s.char_width / 2) / 2 + p.number(42, 30);
            draw_text(list, no_data, s, std::floor(x), y + std::floor((box_h - s.font_size) / 2) + Game::GlyphTop);
        } else {
            // The comment at column 231 (group 12, slot's FontColor or colour 7, 0x46152f), the date at column 232 (group 13).
            int date_x = p.number(232, 560);
            if (int x = p.number(231, 64); x >= 0) {
                uint32_t cc = game_.char_font_colour(info["FontColor"].as_int(-1), ui_colour(p, 7));
                TextStyle s = group_style(p, 12, cc);
                size_t c_first = list.items.size();
                draw_text(list, info["Summary"].as_string(), s, x, y + std::floor((box_h - s.font_size) / 2) + Game::GlyphTop);
                if (date_x > x + 8) {
                    for (size_t ci = c_first; ci < list.items.size(); ++ci) {
                        list.items[ci].clip_x = static_cast<float>(x - 2);
                        list.items[ci].clip_y = static_cast<float>(y);
                        list.items[ci].clip_w = static_cast<float>(date_x - x - 6);
                        list.items[ci].clip_h = static_cast<float>(box_h);
                    }
                }
            }
            if (date_x >= 0) {
                TextStyle s = group_style(p, 13, ui_colour(p, 8));
                draw_text(list, format_time(info["Time"].as_string()), s, date_x,
                          y + std::floor((box_h - s.font_size) / 2) + Game::GlyphTop);
            }
        }

        // The number: slots 1-99 from columns 205-214 at y + 25; autosaves the AUTO label (column
        // 225) at (15, y + 19) and their number from columns 215-224 at y + 33.
        int n = row + 1;
        if (n < FirstAuto) {
            draw_number(list, p, 205, n, y + 25, glow);
        } else {
            int f = game_.interface_frame(p.number(225, 64));
            game_.draw_frame(list, f, 15, y + 19);
            game_.draw_frame_blit(list, f, 15, y + 19, 0x2000, glow);
            draw_number(list, p, 215, n - (FirstAuto - 1), y + 33, glow);
        }

        // NEW on the last saved slot (CNewIcon 0x45f3c0): column 227, bobbing between -4 and 4 over
        // 48 frames (counter +0x100, mode 4), fading in by the mode-2 steps. On Aozora/Parfait the
        // speech-bubble badge sits at the row's top-left corner (15, y + 2) so the row number stays clear.
        if (slot == newest_) {
            int bob = counter_cos(static_cast<int>(frame_ % 48), 48, -4, 4);
            double ny = (p.generation != Generation::Majikoi && !docked_) ? (y + 2 + bob) : (y + 25 + bob);
            game_.draw_frame(list, game_.interface_frame(p.number(227, 66)), 15, ny,
                             std::min(1.0, new_fade_.t / static_cast<double>(new_fade_.total)));
        }

        bool enabled = save_ ? row + 1 < FirstAuto : true; // an empty slot answers with a line
        if (mode_ != 0) enabled = true;
        hits_.push_back({0, y, ItemWidth, 50, [this, slot] { click_item(slot); }, "", enabled});
    }

    // A Button.dat row on a bar at (bx, by): column 3's frame (column 4's for the move / delete /
    // edit switches, which show it while off).
    void bar_button(DrawList& list, int row, double bx, double by, double opacity, std::function<void()> click,
                    bool off_frame = false) {
        Json b = game_.button_def(row);
        if (b.is_null()) return;
        int frame = off_frame && b["Off"].as_int() >= 0 ? b["Off"].as_int() : b["On"].as_int();
        double x = bx + b["X"].as_int(), y = by + b["Y"].as_int();
        game_.draw_frame(list, frame, x, y, opacity);
        double w = 0, h = 0;
        for (const auto& piece : game_.frame_pieces(frame)) {
            w = std::max(w, piece.dx + piece.dw);
            h = std::max(h, piece.dy + piece.dh);
        }
        hits_.push_back({x, y, w, h, std::move(click), b["Help"].as_string(), click != nullptr});
    }

    static std::string format_time(const std::string& iso) {
        // "2026-11-30T18:13:41…" → "2026/11/30 18:13:41" ("%d/%02d/%02d %02d:%02d:%02d", 0x461694)
        if (iso.size() < 19) return iso;
        std::string s = iso.substr(0, 19);
        s[4] = '/';
        s[7] = '/';
        s[10] = ' ';
        return s;
    }

    // A click on an item (0x42b801): saving asks confirmation 0 for any slot, then saves, plays
    // SystemSE_Save and says "%d番にセーブしました" (0x426b29); loading a saved slot asks
    // confirmation 1 and loads (0x426c08), an empty one only says "%d番にはセーブされていません"
    // ("AUTO %d番…" for an autosave row, 0x42b93b).
    // An item in the move / delete mode (0x42b132-0x42b7bb): move takes the slot to move, then the
    // slot to swap it with, and asks confirmation 2 (both changing places, NEW following the save,
    // SystemSE_Save, 0x426c43); delete asks confirmation 3 for a saved slot (0x426d11); comment
    // editing (mode 3) opens a text box over the item (CSaveEditBox, Game::edit_text).
    void click_item(int slot) {
        Game& game = game_;
        // A protected slot (0x42b10d): the move / delete / comment modes refuse it (SE 3); saving
        // says so (choose).
        if (mode_ != 0 && game.engine().slot_protected(slot)) {
            game.play_system_se(3);
            return;
        }
        if (mode_ == 0) {
            choose(slot);
        } else if (mode_ == 1) {
            if (source_ < 0) {
                source_ = slot;
                game.info("移動（入れ替え）先のデータを選択してください", true);
            } else if (slot != source_) {
                int from = source_;
                auto again = [this] {
                    source_ = -1;
                    game_.info("移動（入れ替え）するデータを選択してください", true);
                };
                game.confirm(2, [this, from, slot, again] {
                    game_.swap_slots(from, slot);
                    if (newest_ == from) newest_ = slot;
                    else if (newest_ == slot) newest_ = from;
                    ++thumb_version_;
                    game_.play_system_se(5);
                    again();
                }, again);
            }
        } else if (mode_ == 3) {
            // A saved slot's comment in a text box (CSaveEditBox 0x461960-0x461a70): at
            // (item.x + col231 - 2, item.y + (50 - col473)/2 - 2), width ((col472 + col474) * col229)/2 + 4,
            // height col473 + 4; text cut to column 229's bytes (cp932) when stored.
            Json info = game.engine().save_info(slot);
            if (info.is_null()) return;
            const GameProfile& p = game.profile();
            int cw = p.number(472, 22), ch = p.number(473, 30), sp = p.number(474, 0), max_bytes = p.number(229, 44);
            double x = p.number(231, 64) - 2;
            double y = 35 + 50.0 * (slot - 1 - g_save_scroll) + (50 - ch) / 2 - 2;
            double w = ((cw + sp) * max_bytes) / 2 + 4, h = ch + 4;
            game.edit_text(x, y, w, h, info["Summary"].as_string(), max_bytes,
                           [this, slot, max_bytes](bool ok, const std::string& text) {
                               if (!ok) return;
                               std::string cut;
                               int bytes = 0;
                               for (char32_t ch : utf8_to_utf32(text)) {
                                   bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
                                   if (bytes > max_bytes) break;
                                   cut += utf32_to_utf8(std::u32string(1, ch));
                               }
                               game_.engine().set_save_comment(slot, cut);
                           });
        } else if (mode_ == 2) {
            if (game.engine().save_info(slot).is_null()) return;
            game.confirm(3, [this, slot] {
                game_.delete_slot(slot);
                if (newest_ == slot) newest_ = -1;
                ++thumb_version_;
                game_.play_system_se(5);
            });
        }
    }

    // A right click on a docked item (0x4290ac → 0x42c7b0): empty slot says so with SE 3; saved
    // slot opens load confirmation 1 with SE 1.
    void load_docked(int slot) {
        Game& game = game_;
        int row = slot - 1;
        if (game.engine().save_info(slot).is_null()) {
            game.info(row + 1 < FirstAuto ? std::to_string(row + 1) + "番にはセーブされていません"
                                            : "AUTO " + std::to_string(row + 1 - (FirstAuto - 1)) + "番にはセーブされていません");
            game.play_system_se(3);
            return;
        }
        game.play_system_se(1);
        game.confirm(1, [&game, slot] { game.load_slot(slot); }, nullptr, !docked_);
    }

    void choose(int slot) {
        Game& game = game_;
        int row = slot - 1;
        if (save_ && game.engine().slot_protected(slot)) { // 0x42b874 / 0x42ba43
            game.info("このデータは保護されています", false, true);
            return;
        }
        if (save_) {
            game.confirm(0, [this, slot] {
                game_.save_slot(slot);
                newest_ = slot;
                ++thumb_version_;
                game_.play_system_se(5);
                game_.info(std::to_string(slot) + "番にセーブしました");
            }, nullptr, !docked_);
            return;
        }
        if (game.engine().save_info(slot).is_null()) {
            game.info(row + 1 < FirstAuto ? std::to_string(row + 1) + "番にはセーブされていません"
                                            : "AUTO " + std::to_string(row + 1 - (FirstAuto - 1)) + "番にはセーブされていません");
            return;
        }
        game.confirm(1, [this, &game, slot] {
            on_close = nullptr;  // the caller is not resumed after a load
            game.close_screen(); // destroys this screen; loading replaces the script position
            game.load_slot(slot);
        }, nullptr, !docked_);
    }

    static constexpr double ItemWidth = 770;
    bool docked_ = false; // the save bar in play (draw_docked)
    double dock_x_ = W;
    bool save_;
    int64_t opened_frame_, frame_ = -1;
    ScrollBar bar_;
    int newest_ = -1;
    Glow glow_[Shown];
    int thumb_version_ = 0;     // bumped on each save, so the thumbnail is read again
    struct SavePanel {
        int item = -1, slot = -1;
        bool docked = false, closing = false;
        double dock_x = W;
        Mode2Counter fade;
    };
    std::vector<SavePanel> panels_;
    int panel_item_ = -1;       // the item the active panel is for
    int panel_slot_ = -1;
    int64_t closing_ = -1;      // the frame the list began to close on
    ExeButton tabs_[8];         // the tab bar's CButtons, Button.dat rows 36-43
    int system_hover_ = -1;     // Aozora / Parfait bottom-right SystemBar hover index
    int mode_ = 0;              // [0x57ee68]: 1 move, 2 delete, 3 edit a comment
    int source_ = -1;           // [0x57ee64]: the slot to move
    Mode2Counter new_fade_;     // the NEW icon's fade-in
};

// --- Extras (CExtraMode 0x488870; docs/engine-notes.md, "Extras") ---
//
// One screen for the CG, music, 回想 and event modes (builtins 0x005-0x008, [0x632cec] = 0x1000 /
// 0x2000 / 0x4000 / 0x8000): a page of items (CThumbnail kinds) laid out from System.dat, scrolled by
// rows with the scroll bar, the title bar, the mode bar at the top (Button.dat rows 60-63) and the
// sound bar at the bottom (rows 49-54). A left click opens an item, a middle click marks it into
// the play list (CPlayList), a right click stops the music or closes the screen.

namespace extras {

constexpr int Modes = 4; // CG, music, 回想, event; the character mode (0x10000) is not done

// The first row shown in each mode, kept between openings ([0x632830] + 4 × mode).
int g_scroll[Modes] = {0, 0, 0, 0};
// The play list (list 0x64b7a0): the entries marked with a middle click, in order, and its mode.
std::vector<int> g_list;
int g_list_mode = -1;
int g_list_pos = -1; // the list entry playing ([0x64b7bc]), -1 when the pick was not listed

// System.dat columns of each mode's page (0x48b360): columns, rows, first item's x / y, the
// items' x / y step.
struct Page {
    int cols, rows, x, y, dx, dy;
};
Page page_of(const GameProfile& p, int mode) {
    if (p.generation != Generation::Majikoi) {
        if (mode == 1 || mode == 3) return {2, 10, 16, 48, 374, 48};
        return {5, 4, 12, 54, 152, 120};
    }
    int c = 276 + 6 * mode;
    return {std::max(1, p.number(c, 5)), std::max(1, p.number(c + 1, 4)), p.number(c + 2, 12), p.number(c + 3, 64),
            p.number(c + 4, 152), p.number(c + 5, 116)};
}

} // namespace extras

class ExtrasScreen : public GameScreen {
public:
    // mode: 0 CG … 3 event; allowed: bit k for mode k (the builtin's argument, [0x57ee4c] + 4k);
    // play(mode, entry): a 回想 or event picked, to run once the screen is gone.
    ExtrasScreen(Game& game, int mode, int allowed, std::function<void(int, int)> play)
        : GameScreen(game), mode_(mode), allowed_(allowed), play_(std::move(play)),
          opened_frame_(game.now() * 60 / 1000) {
        Engine& e = game_.engine();
        cg_ = e.int_table("CGMode.dat");
        for (const auto& r : e.int_table("MusicMode.dat")) music_.push_back(r.empty() ? -1 : r[0]);
        if (music_.empty() && e.profile().generation == Generation::Parfait) {
            const SpmFile* ani = e.load_spm("ExtraModeBGMName.ani");
            int bgm_n = e.bgm_table() ? e.bgm_table()->count() : 0;
            int n = ani ? std::min(static_cast<int>(ani->frames.size()), bgm_n) : bgm_n;
            for (int i = 0; i < n; ++i) music_.push_back(i);
        }
        scene_ = e.int_table("Scene.dat");
        auto replay_table = e.int_table("ReplayMode.dat");
        if (scene_.empty() && !replay_table.empty() && replay_table[0].size() > 1) {
            // Parfait (SceneInfo.dat) & Aozora (ReplayMode.dat): each row i IS scene i's visuals list.
            scene_ = std::move(replay_table);
            for (int i = 0; i < static_cast<int>(scene_.size()); ++i) replay_.push_back(i);
        } else {
            for (const auto& r : replay_table) replay_.push_back(r.empty() ? -1 : r[0]);
        }
        for (const auto& r : e.int_table("EventMode.dat")) event_.push_back(r.empty() ? -1 : r[0]);
        for (int k = 0; k < 6; ++k) sound_buttons_[k] = ExeButton::of(game_.button_def(49 + k));
        for (int k = 0; k < Modes; ++k) mode_buttons_[k] = ExeButton::of(game_.button_def(60 + k));
        for (int k = 0; k < 5; ++k) show_buttons_[k] = ExeButton::of(game_.button_def(55 + k));
        // State 0 (0x489c82): 0x48b0b0 then the page at once (0x48b360), which ends with a
        // crossfade (0x432100 (20)) from the screen before.
        build();
        page_frame_ = built_frame_;
        begin_fade(game_.world_picture());
    }

    void draw(DrawList& list) override;
    void pointer(int type, double x, double y, int button) override;
    void wheel(double dy) override;
    bool key(const std::string& name) override;

private:
    static constexpr int Modes = extras::Modes;
    static int FadeFrames() { return menu_frames(8, 16); }

    struct Item {
        int entry = -1;          // index into the mode's table (row of the page × cols + cell)
        bool valid = false;      // +0x139: the entry exists
        bool seen = false;       // +0x13a: seen / heard
        int total = 0;           // CG / 回想: the entry's pictures, seen or not (+0x2c0)
        std::vector<int> visuals; // CG / 回想: the seen ones (+0x140)
        int bgm = -1, event = -1, character = -1;
        int hover = 0, pulse = 0; // hover counter (8 frames to 192) and the glow pulse (64 frames)
        bool hovered = false;
        int pan = 0, phase = 0;  // CG / 回想: the thumbnail's pan (64 frames a side, 4 sides)
    };

    int count() const;
    // The items of the page at the scroll position, fading in (0x48b360).
    void build();
    void step(int64_t frame);
    double bar_c(int64_t frame) const;
    double page_c(int64_t frame) const; // the title and scroll bars' counter (made with the page)
    // The frame the items' boxes use, by mode (System.dat 268-273).
    int box_frame() const;
    void draw_item(DrawList& list, const Item& it, double x, double y, int a);
    void draw_picture(DrawList& list, const Item& it, double x, double y, double cw, double ch, int a);
    int item_at(double px, double py);
    void open(Item& it);
    void mark(Item& it);
    void locked();
    void switch_mode(int mode);
    void stop_music();
    void play_music(int bgm);
    void sound_button(int k);
    int music_entry(int bgm) const;
    void play_listed();
    void move_music(int d);
    // CG viewer ([0x632cec] = 0x20000, CExtraMode state 4, 0x48a80d): the pictures one at a time.
    void draw_viewer(DrawList& list, int64_t frame);
    void viewer_pointer(int type, double x, double y, int button);
    void open_viewer(std::vector<int> pictures);
    void close_viewer();               // 0x48bcf0
    void viewer_show(int index, bool fade); // 0x48eac0
    void viewer_advance();             // a click, A, the slideshow: the next, after the last back
    void viewer_move(int d, bool fade); // 0x48f000 / 0x48f0c0: previous / next, none past the ends
    // The list (state 2) or the viewer, as the screen shows it; a capture of it for a crossfade.
    void draw_list(DrawList& list, int64_t frame);
    void draw_content(DrawList& list, int64_t frame);
    void draw_page(DrawList& list, int64_t frame); // background, items, scroll and title bars
    void draw_bars(DrawList& list, int64_t frame); // the mode and sound bars, the event panels
    void begin_fade(DrawList old_pic);
    // The slideshow bar (CSlideshowBar 0x4839d0, update 0x483c20).
    void step_slideshow_bar();
    void draw_slideshow_bar(DrawList& list);
    double slideshow_bar_y() const;
    int slideshow_control_at(double x, double y) const;
    void slideshow_button(int k);
    void drag_speed(double x);
    std::string help_at(double x, double y);

    int mode_, allowed_;
    std::function<void(int, int)> play_;
    int64_t opened_frame_, built_frame_ = 0, stepped_ = -1, page_frame_ = 0;
    // A mode switch (0x48b0b0, state 6): the old page's items, scroll bar and title bar counting
    // back (their state 6, vt+8) while the screen waits max(1, (32 - [0x632ac8]) × 8 / 16) frames
    // from the last switch (+0xd4), then the new page (0x48b360).
    struct Leaving {
        std::vector<Item> items;
        int mode = 0;
        std::unique_ptr<ScrollBar> bar;
        int64_t start = 0, wait_from = 0;
    };
    std::optional<Leaving> leaving_;
    void finish_switch(int64_t frame);
    std::vector<std::vector<int>> cg_, scene_;
    std::vector<int> music_, replay_, event_;
    std::vector<Item> items_;
    std::unique_ptr<ScrollBar> bar_;
    int built_scroll_ = -1;
    ExeButton sound_buttons_[6], mode_buttons_[Modes], show_buttons_[5];
    bool hide_ = false;        // row 49: the items and bars hidden
    int playing_bgm_ = -1;     // [0x6322bc]: the track played from here
    // The play list in music mode: frames without a sounding BGM (+0x314) and whether the
    // track has been sent fading out after its first loop (the BGM object's state 5).
    int track_gap_ = 0;
    bool bgm_fading_ = false;
    // CG viewer
    std::vector<int> viewer_;
    int viewer_index_ = 0;
    int64_t viewer_frame_ = 0; // auto advance: frames since the picture showed (+0x310)
    double mx_ = 0, my_ = 0;
    // The crossfade the viewer starts (0x432100 (20) → CCrossFade 0x494730): the screen before and
    // after, its counter t of n frames. While it runs ([0x641118] set) the viewer takes no input
    // and its slideshow does not count (0x48a80d); the list's state (0x489d4f) does not check it.
    struct Fade {
        int old_id = 0, new_id = 0;
        DrawList old_pic, new_pic;
        int t = 0, n = 1;
    };
    std::optional<Fade> fade_;
    // The slideshow bar: its slide counter (+0x74, 0..FadeFrames()), shown (+0x90 2) or not (5, as
    // made), the control under the pointer (0-3 rows 55-58, 4 the slider row 59; the hovered
    // object [0x632ce8] + 0x24), and the slider being dragged.
    int ss_t_ = 0;
    bool ss_shown_ = false;
    int ss_hover_ = -1;
    bool ss_drag_ = false;
    // The mouse in use ([0x57eecb], 0x427090): set by a pointer move, click or wheel; cleared by a
    // key, or after 128 frames without one ([0x57eec4]).
    bool mouse_used_ = false;
    int mouse_idle_ = 0;
    // Event panels (CEventInfo 0x45c130, made by 0x43b1d0): the one for the hovered event last,
    // the ones let go before it fading out.
    struct EventPanel {
        int left = 0, top = 0, right = 0, bottom = 0; // +0x114 / +0x118 / +0x11c / +0x120
        int sep = -1, sep2 = -1, text2_y = 0;          // +0x148 / +0x14c: rules under the lines
        Json info;
        Mode2Counter fade;
        bool closing = false;                          // state 6
    };
    std::vector<EventPanel> panels_;
    int panel_entry_ = -1; // the event entry whose panel is shown ([0x64113c])
    std::map<int, int64_t> marked_at_; // when each play list entry was marked here (its marker's fade)
    struct FadingMarker {
        int mode = 0, entry = -1, number = 0;
        int64_t start = 0;
    };
    std::vector<FadingMarker> fading_markers_; // CPlayList vt+2 (0x493200): 256 → 0 by 32/frame
    void hover_panel(int hit);
    int key_index_ = 0;                // +0x2d0: the item the keys last chose
    void key_hover(int i);             // 0x48be60
    int nearest(int from, int dir) const; // 0x4302d0
    void key_move(int dir);            // the list's pad bits (0x489ffd …)
    void open_panel(int item);
    void close_panel();
    void draw_panel(DrawList& list, const EventPanel& panel);
};

int ExtrasScreen::count() const {
    switch (mode_) {
    case 0: return static_cast<int>(cg_.size());
    case 1: return static_cast<int>(music_.size());
    case 2: return static_cast<int>(replay_.size());
    default: return static_cast<int>(event_.size());
    }
}

void ExtrasScreen::build() {
    const GameProfile& p = game_.profile();
    Engine& e = game_.engine();
    extras::Page pg = extras::page_of(p, mode_);
    int total_rows = (count() + pg.cols - 1) / pg.cols;
    int& scroll = extras::g_scroll[mode_];
    scroll = std::clamp(scroll, 0, std::max(0, total_rows - pg.rows));
    if (!bar_ || built_scroll_ < 0) bar_ = std::make_unique<ScrollBar>(game_, &scroll, total_rows, pg.rows, 1);
    built_scroll_ = scroll;
    built_frame_ = game_.now() * 60 / 1000;
    items_.assign(pg.cols * pg.rows, Item{});
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        Item& it = items_[i];
        it.entry = scroll * pg.cols + i;
        it.pan = pg.cols * pg.rows - i; // +0x2c8 starts at cols × rows - the cell (0x487af6)
        if (it.entry >= count()) continue;
        it.valid = true;
        auto pictures = [&](const std::vector<int>& row, int list) {
            for (int v : row) {
                if (v < 0) continue;
                ++it.total;
                if (e.global_list(list, v)) it.visuals.push_back(v);
            }
        };
        switch (mode_) {
        case 0: // CCGThumbnail 0x487a00: the CG's pictures seen (list 0x162 by Visual row)
            pictures(cg_[it.entry], 0x162);
            it.seen = !it.visuals.empty();
            break;
        case 1: // CBGMThumbnail 0x487240: heard (list 0x164 by Bgm.dat row)
            it.bgm = music_[it.entry];
            it.seen = it.bgm >= 0 && e.global_list(0x164, it.bgm) != 0;
            break;
        case 2: { // CReplayThumbnail 0x493500: the scene seen (list 0x166), its Scene.dat pictures
            int s = replay_[it.entry];
            if (s >= 0 && s < static_cast<int>(scene_.size()) && e.global_list(0x166, s)) {
                for (int v : scene_[s]) if (v >= 0) ++it.total, it.visuals.push_back(v);
            }
            it.seen = !it.visuals.empty();
            break;
        }
        default: // CEventThumbnail 0x488640: seen (list 0x168 by Event.dat row)
            it.event = event_[it.entry];
            it.seen = it.event >= 0 && e.global_list(0x168, it.event) != 0;
            it.character = e.event_character(it.event);
            break;
        }
    }
    // A scroll refreshes the items (0x4886c5): the one under the pointer shows its new event's
    // panel when that one is seen (0x488735 → 0x488780); otherwise the old panel stays.
    if (mode_ == 3 && panel_entry_ >= 0) {
        int hit = item_at(mx_, my_);
        if (hit >= 0 && items_[hit].seen && items_[hit].entry != panel_entry_) open_panel(hit);
    }
}

double ExtrasScreen::bar_c(int64_t frame) const {
    return std::clamp(static_cast<double>(frame - opened_frame_) / FadeFrames(), 0.0, 1.0);
}

double ExtrasScreen::page_c(int64_t frame) const {
    if (leaving_) return 1 - std::clamp(static_cast<double>(frame - leaving_->start) / FadeFrames(), 0.0, 1.0);
    return std::clamp(static_cast<double>(frame - page_frame_) / FadeFrames(), 0.0, 1.0);
}

int ExtrasScreen::box_frame() const {
    const GameProfile& p = game_.profile();
    static const int cols[Modes] = {268, 272, 270, 273}, fallback[Modes] = {231, 235, 233, 236};
    return game_.interface_frame(p.number(cols[mode_], fallback[mode_]));
}

void ExtrasScreen::step(int64_t frame) {
    if (stepped_ < 0) stepped_ = frame;
    for (; stepped_ < frame; ++stepped_) {
        for (auto& it : items_) {
            it.hover = std::clamp(it.hover + (it.hovered ? 1 : -1), 0, 8);
            it.pulse = (it.pulse + 1) % 64;
            // CCGThumbnail 0x4874b0: every 64 frames the pan moves on to the next side.
            if (++it.pan >= 64) it.pan = 0, it.phase = (it.phase + 1) % 4;
        }
        for (auto& b : sound_buttons_) b.step();
        for (auto& b : mode_buttons_) b.step();
        for (auto& b : show_buttons_) b.step();
        if (mouse_used_ && ++mouse_idle_ >= 0x80) mouse_used_ = false;
        step_slideshow_bar();
        if (fade_ && ++fade_->t >= fade_->n) fade_.reset();
        if (leaving_ && stepped_ + 1 - leaving_->wait_from >= FadeFrames()) finish_switch(stepped_ + 1);
        // Music mode with the play list on an entry (0x489bcb): a track that has reached its end
        // once fades out over 400 / 100 s (0x41c8d0: 240 frames); with no BGM sounding, after
        // 180 frames the next entry (0x48f1b0).
        if (mode_ == 1 && viewer_.empty() && !extras::g_list.empty() && extras::g_list_pos >= 0) {
            if (!game_.bgm_playing()) {
                if (++track_gap_ > 180) {
                    move_music(1);
                    track_gap_ = 0;
                }
            } else if (game_.bgm_loops() > 0 && !bgm_fading_) {
                game_.stop_bgm(4000);
                bgm_fading_ = true;
            }
        }
        // The event panels (0x45d8f0): state 3 counts up to 2; state 6 counts back, then the panel goes.
        for (auto& panel : panels_) panel.closing ? panel.fade.back() : panel.fade.step();
        panels_.erase(std::remove_if(panels_.begin(), panels_.end(),
                                     [](const EventPanel& e) { return e.closing && e.fade.at_start(); }),
                      panels_.end());
        if (!viewer_.empty() && !fade_) {
            // Slideshow speed (row 59, [0x632988], 0..32, 0 = off): +0x310 counts while nothing is
            // under the pointer; past (35 - speed) × 10 frames the next picture, after the last
            // back to the list without a sound (0x48a959).
            const auto& sliders = game_.settings().sliders;
            int speed = sliders.count(59) ? static_cast<int>(std::lround(sliders.at(59) * 32)) : 0; // 0 at 0x408125
            if (speed > 0 && ss_hover_ < 0) ++viewer_frame_;
            if (viewer_frame_ > (35 - speed) * 10) viewer_advance();
        }
    }
    if (!leaving_ && built_scroll_ != extras::g_scroll[mode_]) build();
}

void ExtrasScreen::draw_picture(DrawList& list, const Item& it, double x, double y, double cw, double ch, int a) {
    if (it.visuals.empty()) return;
    Json t = game_.engine().visual_thumbnail(it.visuals[0]);
    if (t.is_null()) return;
    AssetRef ref{t["Archive"].as_string(), t["File"].as_string()};
    int w = 0, h = 0;
    if (!game_.engine().size_of(ref, w, h)) return;
    // Full-size fallback image (when no thumbnail exists): scale to fit cw × ch instead of cropping a corner.
    bool full_scale = w > static_cast<int>(cw) * 2 || h > static_cast<int>(ch) * 2;
    // The window cw × ch moves along the picture's edges (0x487540): right, down, left, up.
    int t64 = it.pan, sx = 0, sy = 0, ex = std::max(0, w - static_cast<int>(cw)), ey = std::max(0, h - static_cast<int>(ch));
    if (!full_scale) {
        switch (it.phase) {
        case 0: sx = ex * t64 / 64; break;
        case 1: sx = ex, sy = ey * t64 / 64; break;
        case 2: sx = ex - ex * t64 / 64, sy = ey; break;
        default: sy = ey - ey * t64 / 64; break;
        }
    }
    int tex = game_.texture({ref.archive, ref.file, false, {}});
    auto item = [&](int32_t blit, uint32_t colour) {
        DrawItem& d = list.add(DrawKind::Sprite);
        d.texture = tex;
        d.sx = static_cast<float>(sx), d.sy = static_cast<float>(sy);
        d.sw = static_cast<float>(full_scale ? w : std::min<double>(cw, w));
        d.sh = static_cast<float>(full_scale ? h : std::min<double>(ch, h));
        d.x = static_cast<float>(x), d.y = static_cast<float>(y);
        d.w = static_cast<float>(full_scale ? cw : d.sw);
        d.h = static_cast<float>(full_scale ? ch : d.sh);
        d.aux = blit;
        d.color = colour;
        d.opacity = static_cast<float>(a / 256.0);
    };
    item(a < 256 ? 0x80 : 0, 0);
    if (a >= 256) {
        uint32_t glow = glow_colour(game_.profile(), it.hover * 192 / 8, it.pulse);
        if (glow) item(0x2000, glow);
    }
}

void ExtrasScreen::draw_item(DrawList& list, const Item& it, double x, double y, int a) {
    if (!it.valid) return;
    const GameProfile& p = game_.profile();
    int box = box_frame();
    double x0, y0, x1, y1;
    if (!game_.frame_rect(box, x0, y0, x1, y1)) return;
    double cw = x1 - x0, ch = y1 - y0;
    uint32_t glow = a >= 256 ? glow_colour(p, it.hover * 192 / 8, it.pulse) : 0;
    double alpha = a / 256.0;
    switch (mode_) {
    case 0:
    case 2: {
        // The frame (System.dat 269 / 271) under the picture, or the box when nothing was seen.
        int frame = game_.interface_frame(p.number(mode_ == 0 ? 269 : 271, mode_ == 0 ? 232 : 234));
        game_.draw_frame(list, frame, x, y, alpha);
        if (it.seen) {
            draw_picture(list, it, x, y, cw, ch, a);
        } else {
            game_.draw_frame(list, box, x, y, alpha);
            if (glow) game_.draw_frame_blit(list, box, x, y, 0x2000, glow);
        }
        // Hovered with more than one picture: "seen/total" in CGNo.spm's digits, right-aligned at the
        // box's right edge - 4, its bottom - 4 (0x4878c0).
        if (mode_ == 0 && it.hovered && it.total > 1 && a >= 256) {
            std::string s = std::to_string(it.visuals.size()) + "/" + std::to_string(it.total);
            double dx0, dy0, dx1, dy1;
            double digit_h = game_.spm_rect("CGNo.spm", game_.spm_frame("CGNo.spm", 0), dx0, dy0, dx1, dy1) ? dy1 - dy0 : 0;
            double right = x + cw - 4, ty = y - digit_h / 2 + ch - 4;
            for (auto c = s.rbegin(); c != s.rend(); ++c) {
                int f = game_.spm_frame("CGNo.spm", *c == '/' ? 10 : *c - '0');
                double w = game_.spm_rect("CGNo.spm", f, dx0, dy0, dx1, dy1) ? dx1 - dx0 : 0;
                game_.draw_spm(list, "CGNo.spm", f, right - w / 2, ty);
                right -= w;
            }
        }
        break;
    }
    case 1: {
        game_.draw_frame(list, box, x, y, alpha);
        bool now = it.seen && it.bgm == playing_bgm_ && game_.bgm_playing();
        if (it.seen) {
            if (p.generation != Generation::Majikoi) {
                const SpmFile* ani = game_.engine().load_spm("ExtraModeBGMName.ani");
                int f = (ani && ani->animations.size() <= 1) ? it.bgm : game_.spm_frame("ExtraModeBGMName.ani", it.bgm);
                if (f >= 0) game_.draw_spm(list, "ExtraModeBGMName.ani", f, x + cw / 2, y + ch / 2, alpha);
            } else {
                // The track's name at the box's middle: PlayBGMName.spm while it plays, else BGMName.spm.
                std::string spm = p.text(now ? 105 : 104, now ? "PlayBGMName.spm" : "BGMName.spm");
                game_.draw_spm(list, spm, game_.spm_frame(spm, it.bgm), x + cw / 2, y + ch / 2, alpha);
            }
        }
        uint32_t hi = glow ? glow : (now && p.generation != Generation::Majikoi && a >= 256 ? 0x583800u : 0u);
        if (hi) game_.draw_frame_blit(list, box, x, y, 0x2000, hi);
        break;
    }
    default: {
        game_.draw_frame(list, box, x, y, alpha);
        if (it.seen) {
            if (p.generation != Generation::Majikoi) {
                if (it.character >= 0) {
                    int icon_f = game_.spm_frame("ExtraModeEventIcon.ani", it.character);
                    if (icon_f >= 0) game_.draw_spm(list, "ExtraModeEventIcon.ani", icon_f, x + 36, y + ch, alpha);
                }
                int name_f = game_.spm_frame("ExtraModeEventName.ani", it.event);
                if (name_f >= 0) game_.draw_spm(list, "ExtraModeEventName.ani", name_f, x + cw / 2 + 12, y + ch / 2, alpha);
            } else {
                if (it.character >= 0) {
                    std::string icon = p.text(107, "CharIcon.spm");
                    game_.draw_spm(list, icon, game_.spm_frame(icon, it.character), x + 40, y + 33, alpha);
                }
                std::string name = p.text(106, "EventName.spm");
                game_.draw_spm(list, name, game_.spm_frame(name, it.event), x + cw / 2, y + ch / 2, alpha);
            }
        }
        if (glow) game_.draw_frame_blit(list, box, x, y, 0x2000, glow);
        break;
    }
    }
}

void ExtrasScreen::draw(DrawList& list) {
    int64_t frame = game_.now() * 60 / 1000;
    step(frame);
    // A crossfade draws only its two pictures until it ends; the slideshow bar is drawn live over
    // it (where the exe's bar is in the draw order against the transition is not read).
    if (fade_) game_.draw_crossfade(list, fade_->old_id, fade_->old_pic, fade_->new_id, fade_->new_pic, 256 * fade_->t / fade_->n);
    else draw_content(list, frame);
    draw_slideshow_bar(list);
}

void ExtrasScreen::draw_content(DrawList& list, int64_t frame) {
    if (!viewer_.empty()) draw_viewer(list, frame);
    else draw_list(list, frame);
}

void ExtrasScreen::draw_list(DrawList& list, int64_t frame) {
    // While a switch waits, the old mode's page is drawn (its background stays until the new
    // page sets its own, 0x48f3b0), its parts counting back.
    if (leaving_) {
        std::swap(mode_, leaving_->mode), std::swap(items_, leaving_->items), std::swap(bar_, leaving_->bar);
        draw_page(list, frame);
        std::swap(mode_, leaving_->mode), std::swap(items_, leaving_->items), std::swap(bar_, leaving_->bar);
    } else {
        draw_page(list, frame);
    }
    if (!hide_) {
        draw_bars(list, frame);
        ScrollBar* sb = leaving_ ? leaving_->bar.get() : bar_.get();
        if (sb) sb->draw(list, page_c(frame), frame - page_frame_);
        for (const auto& panel : panels_) draw_panel(list, panel);
    }
}

void ExtrasScreen::draw_page(DrawList& list, int64_t frame) {
    const GameProfile& p = game_.profile();
    Engine& e = game_.engine();
    // The mode's background (0x48f3b0: Visual.dat row from System.dat 264-267; Parfait & Aozora use VISUAL_EXTRAMODE.bmp).
    if (p.generation != Generation::Majikoi) {
        AssetRef extra_bg = e.find("VISUAL_EXTRAMODE.bmp", {"Visual", "Bg"});
        if (extra_bg.valid()) {
            game_.draw_texture(list, {extra_bg.archive, extra_bg.file, false, {}}, 0, 0, W, H);
        } else {
            auto bg = e.background(p.number(264 + mode_, 0), ImageEffect{});
            if (bg.image.valid()) game_.draw_texture(list, {bg.image.archive, bg.image.file, false, {}}, 0, 0, W, H);
        }
    } else {
        auto bg = e.background(p.number(264 + mode_, 0), ImageEffect{});
        if (bg.image.valid()) game_.draw_texture(list, {bg.image.archive, bg.image.file, false, {}}, 0, 0, W, H);
    }
    if (hide_) return;
    double c = page_c(frame);
    int a = static_cast<int>(std::clamp<int64_t>((frame - built_frame_) * 256 / FadeFrames(), 0, 256));
    if (leaving_) a = static_cast<int>(256 * std::clamp<int64_t>(FadeFrames() - (frame - leaving_->start), 0, FadeFrames()) / FadeFrames());

    extras::Page pg = extras::page_of(p, mode_);
    for (int i = 0; i < static_cast<int>(items_.size()); ++i)
        draw_item(list, items_[i], pg.x + (i % pg.cols) * pg.dx, pg.y + (i / pg.cols) * pg.dy, a);

    // Play list markers (CPlayList: ctor 0x492e10, update 0x492e80, draw 0x492ef0), on the marked
    // items of the page: System.dat 308's frame at the item + System.dat 300 + 2 × mode / 301 + 2 ×
    // mode; over it the entry's place in the list (+0x100: [0x632cf8] + 1 when made, one less for
    // each entry taken out before it, 0x48e6a8) in the digits of System.dat 309-318 (0x493260),
    // from x - (the widths + 2 of all digits but the first) / 2, each the last one's width + 2 on.
    // A new marker fades in by 32 a frame (state 3, blit 0x80), then is drawn plain.
    if (static_cast<int>(extras::g_list_mode) == mode_ || !fading_markers_.empty()) {
        int marker = game_.interface_frame(p.number(308, 239));
        auto draw_marker = [&](int x, int y, int num, int fade) {
            if (fade <= 0) return;
            game_.draw_frame(list, marker, x, y, fade / 256.0);
            std::string number = std::to_string(num);
            std::vector<std::pair<int, int>> digits; // frame, width
            for (char d : number) {
                int f = game_.interface_frame(p.number(309 + (d - '0'), 240 + (d - '0')));
                double x0, y0, x1, y1;
                digits.push_back({f, game_.frame_rect(f, x0, y0, x1, y1) ? static_cast<int>(x1 - x0) : 0});
            }
            int width = 0;
            for (size_t k = 1; k < digits.size(); ++k) width += digits[k].second + 2;
            int dx = x - width / 2;
            for (const auto& [f, w] : digits) {
                game_.draw_frame(list, f, dx, y, fade / 256.0);
                dx += w + 2;
            }
        };
        if (static_cast<int>(extras::g_list_mode) == mode_) {
            for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
                auto at = std::find(extras::g_list.begin(), extras::g_list.end(), items_[i].entry);
                if (at == extras::g_list.end() || !items_[i].valid) continue;
                int x = pg.x + (i % pg.cols) * pg.dx + p.number(300 + 2 * mode_, 0);
                int y = pg.y + (i / pg.cols) * pg.dy + p.number(301 + 2 * mode_, 0);
                auto made = marked_at_.find(*at);
                int fade = made == marked_at_.end() ? 256 : static_cast<int>(std::min<int64_t>(256, 32 * (frame - made->second)));
                draw_marker(x, y, static_cast<int>(at - extras::g_list.begin() + 1), fade);
            }
        }
        // Unmarked / cleared markers fading out (CPlayList vt+2, 0x493200: 256 → 0 by 32/frame).
        fading_markers_.erase(std::remove_if(fading_markers_.begin(), fading_markers_.end(),
                                             [&](const FadingMarker& m) { return frame - m.start >= 8; }),
                              fading_markers_.end());
        for (const auto& fm : fading_markers_) {
            if (fm.mode != mode_) continue;
            for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
                if (!items_[i].valid || items_[i].entry != fm.entry) continue;
                int x = pg.x + (i % pg.cols) * pg.dx + p.number(300 + 2 * mode_, 0);
                int y = pg.y + (i / pg.cols) * pg.dy + p.number(301 + 2 * mode_, 0);
                draw_marker(x, y, fm.number, static_cast<int>(256 - 32 * (frame - fm.start)));
            }
        }
    }

    // Title bar (CTitleBar 0x484590, type 3 + mode): column 237 + type at (0, 35 c - 35).
    game_.draw_frame(list, game_.interface_frame(p.number(240 + mode_, 75 + mode_)), 0, 35 * c - 35, c);
}

void ExtrasScreen::draw_bars(DrawList& list, int64_t frame) {
    const GameProfile& p = game_.profile();
    double c = bar_c(frame);

    // Mode bar (CExtraModeBar 0x482200): column 195 at (column 196, h c - h), rows 60-63 on it; a
    // tab shows `on` while its mode may be opened ([0x57ee4c] + 4k = 1).
    int mbar = game_.interface_frame(p.number(195, 41));
    double bx0, by0, bx1, by1;
    if (game_.frame_rect(mbar, bx0, by0, bx1, by1)) {
        double mx = p.number(196, 448), my = (by1 - by0) * c - (by1 - by0);
        game_.draw_frame(list, mbar, mx, my, c);
        for (int k = 0; k < Modes; ++k) {
            Json d = game_.button_def(60 + k);
            if (!d.is_null()) mode_buttons_[k].draw(game_, list, mx + d["X"].as_double(), my + d["Y"].as_double(), (allowed_ >> k & 1) != 0, static_cast<int>(256 * c));
        }
    } else if (p.generation != Generation::Majikoi) {
        if (game_.engine().load_spm("ExtraModeBarButton.ani")) {
            // Aozora: ExtraModeBarButton.ani frames 0..3 (80x30 each = CG, MUSIC, REPLAY, EVENT).
            double mx = 448.0, my = 30.0 * c - 30.0;
            for (int k = 0; k < Modes; ++k) {
                double bx = mx + k * 80.0;
                bool active = (k == mode_);
                game_.draw_spm(list, "ExtraModeBarButton.ani", k, bx, my, c);
                uint32_t g = active ? 0x604000u : glow_colour(p, mode_buttons_[k].hover_value(), mode_buttons_[k].pulse);
                if (g) game_.draw_spm(list, "ExtraModeBarButton.ani", k, bx, my, c, 0x2000, g);
            }
        } else if (game_.engine().load_spm("ExtraModeButton.ani")) {
            // Parfait: ExtraModeButton.ani frames 0..2 (112x32 each = CG MODE, MUSIC MODE, REPLAY MODE).
            double mx = 432.0, my = 32.0 * c - 32.0;
            for (int k = 0; k < 3; ++k) {
                double bx = mx + k * 112.0;
                bool active = (k == mode_);
                game_.draw_spm(list, "ExtraModeButton.ani", k, bx, my, c * (active ? 1.0 : 0.92));
                uint32_t g = active ? 0x583800u : glow_colour(p, mode_buttons_[k].hover_value(), mode_buttons_[k].pulse);
                if (g) game_.draw_spm(list, "ExtraModeButton.ani", k, bx, my, c, 0x2000, g);
            }
        }
    }
    // Sound bar (CSoundBar 0x483e10): column 197 at (column 198, 600 - h c), rows 49-54 on it.
    int sbar = game_.interface_frame(p.number(197, 39));
    if (game_.frame_rect(sbar, bx0, by0, bx1, by1)) {
        double sx = p.number(198, 480), sy = H - (by1 - by0) * c;
        game_.draw_frame(list, sbar, sx, sy, c);
        for (int k = 0; k < 6; ++k) {
            Json d = game_.button_def(49 + k);
            if (!d.is_null()) sound_buttons_[k].draw(game_, list, sx + d["X"].as_double(), sy + d["Y"].as_double(), true, static_cast<int>(256 * c));
        }
    } else if (p.generation != Generation::Majikoi) {
        // Aozora: SoundBar.png + SoundBarButton.ani (0=<<, 1=>, 2=>>, 3=■, 4=BACK -> sound_buttons_[1..5]).
        // Parfait: SoundBar.bmp + SoundBar-msk.fil (280x32 with all 5 ornate buttons baked in).
        double sx = 520.0, sy = H - 32.0 * c;
        static const double kOff[5] = {8, 48, 88, 128, 168};
        static const double kBtnW[5] = {40, 40, 40, 40, 80};
        if (game_.engine().load_spm("SoundBarButton.ani")) {
            int bg = game_.virtual_frame_for("SoundBar.png", -1);
            if (bg >= 0) game_.draw_frame(list, bg, sx, sy, c);
            for (int j = 0; j < 5; ++j) {
                int k = j + 1;
                game_.draw_spm(list, "SoundBarButton.ani", j, sx + kOff[j], sy, c);
                if (sound_buttons_[k].hover_value() > 0)
                    game_.draw_spm(list, "SoundBarButton.ani", j, sx + kOff[j], sy, c, 0x2000,
                                   glow_colour(p, sound_buttons_[k].hover_value(), sound_buttons_[k].pulse));
            }
        } else {
            int bg = game_.virtual_frame_for("SoundBar.bmp", -1, "SoundBar-msk.fil");
            if (bg >= 0) game_.draw_frame(list, bg, sx, sy, c);
            for (int j = 0; j < 5; ++j) {
                int k = j + 1;
                if (sound_buttons_[k].hovered)
                    game_.fill(list, sx + kOff[j] + 2, sy + 3, kBtnW[j] - 4, 26, 0x40FFE880u);
            }
        }
    }
}

// --- The event panel (CEventInfo: ctor 0x45c130, update 0x45d8f0, draw 0x45cc80) ---

// The pointer over item `hit` of the event list (-1: none). Entering a seen item (vt slot 6,
// 0x488750 → 0x488780) shows its panel; leaving one (0x488770 → 0x43b180) lets the panel go.
void ExtrasScreen::hover_panel(int hit) {
    int entry = mode_ == 3 && hit >= 0 ? items_[hit].entry : -1;
    if (entry == panel_entry_) return;
    close_panel();
    if (entry >= 0 && items_[hit].seen) open_panel(hit);
}

// 0x43b180: the shown panel to state 6 (0x45dc10), where its counter runs back and it goes.
void ExtrasScreen::close_panel() {
    for (auto& panel : panels_) panel.closing = true;
    panel_entry_ = -1;
}

// 0x488780 → 0x43b1d0 → 0x45c130. The item's centre x and, for an item above y 280, its centre y
// + 20 as the panel's top, else its centre y - 20 as its bottom. The panel is 340 wide from that x
// - 170, at least 10 from the left; past 790 on the right it becomes 470-790 (the exe moves the
// left edge to 800 + 10 - 340 and keeps the right one at 790, so it is 320 wide then). It is 60
// high plus, for each of Event.dat columns 2 and 3 that is set, the text's height + 5; at least
// 10 from the top, and past 590 at the bottom it becomes 610 - height to 590 (again 20 shorter).
// Inside (type 0x400 texts: size group 14, each row centred in the width; 0x46c200): the name
// (column 1, interface colour 12) at y 7, the type line (the EventType.dat colour) at y 34, column
// 2 (colour 13) at y 61 and column 3 (colour 14) 5 below it; a rule at y 30, and one at 58 / 3
// above column 3's text when they are set.
void ExtrasScreen::open_panel(int item) {
    const GameProfile& p = game_.profile();
    Json info = game_.engine().event_info(items_[item].entry < static_cast<int>(event_.size()) ? event_[items_[item].entry] : -1);
    if (info.is_null()) return;
    extras::Page pg = extras::page_of(p, mode_);
    double x0, y0, x1, y1;
    if (!game_.frame_rect(box_frame(), x0, y0, x1, y1)) return;
    int bw = static_cast<int>(x1 - x0), bh = static_cast<int>(y1 - y0);
    int ix = pg.x + (item % pg.cols) * pg.dx, iy = pg.y + (item / pg.cols) * pg.dy;
    int cx = ix + bw / 2;
    bool above = iy >= 0x118;
    int py = above ? iy + bh / 2 - 20 : iy + bh / 2 + 20;

    EventPanel panel;
    panel.info = info;
    panel.left = std::max(10, cx - 170);
    panel.right = panel.left + 340;
    if (panel.right > static_cast<int>(W) - 10) panel.left = static_cast<int>(W) + 10 - 340, panel.right = static_cast<int>(W) - 10;
    int w = panel.right - panel.left;
    TextStyle s = extras_text_style(p, 0, w);
    auto text_height = [&](const std::string& text) {
        int rows = text_rows(utf8_to_utf32(text), {}, s);
        return static_cast<int>((rows - 1) * s.row_pitch + s.font_size); // +0x1fc - +0xa4 + +0x1a4
    };
    int h = 60, y = 56;
    std::string text = info["Text"].as_string(), text2 = info["Text2"].as_string();
    if (!text.empty()) {
        int th = text_height(text);
        h += th + 5;
        panel.sep = 58;
        y = th + 61;
    }
    if (!text2.empty()) {
        h += text_height(text2) + 5;
        panel.sep2 = y + 2;
        panel.text2_y = y + 5;
    }
    panel.top = std::max(10, py - (above ? h : 0));
    panel.bottom = panel.top + h;
    if (panel.bottom > static_cast<int>(H) - 10) panel.top = static_cast<int>(H) + 10 - h, panel.bottom = static_cast<int>(H) - 10;
    panel.fade.start();
    close_panel();
    panels_.push_back(std::move(panel));
    panel_entry_ = items_[item].entry;
}

void ExtrasScreen::draw_panel(DrawList& list, const EventPanel& panel) {
    const GameProfile& p = game_.profile();
    int w = panel.right - panel.left, h = panel.bottom - panel.top;
    bool shown = !panel.closing && panel.fade.done(); // state 2
    double alpha = shown ? 1 : panel.fade.value(0, 256) / 256.0;
    draw_info_chip(game_, list, p, (panel.left + panel.right) / 2, (panel.top + panel.bottom) / 2, w, h,
                   shown ? 256 : panel.fade.value(0x120, 0x100), alpha);
    // The rules: a black box from (7, y - 1) to (w - 6, y + 2) and a line of interface colour 15
    // from x 8 to w - 8 (the screen surface's rectangle and line, CD3DSurface vt+0x78 / +0x88:
    // the rectangle covers [x0, x1) × [y0, y1); the line is taken the same way, one row high).
    uint32_t a = static_cast<uint32_t>(std::lround(std::min(alpha * 256, 255.0))) << 24;
    auto rule = [&](int y) {
        game_.fill(list, panel.left + 7, panel.top + y - 1, w - 13, 3, a);
        game_.fill(list, panel.left + 8, panel.top + y, w - 16, 1, a | ui_colour(p, 15));
    };
    rule(30);
    if (panel.sep >= 0) rule(panel.sep);
    if (panel.sep2 >= 0) rule(panel.sep2);
    auto text = [&](const std::string& t, uint32_t rgb, int y) {
        if (t.empty()) return;
        draw_centred_rows(list, t, extras_text_style(p, rgb, w), panel.left, panel.top + y + Game::GlyphTop, w, alpha);
    };
    bool light_chip = p.generation == Generation::Aozora;
    uint32_t name_col = light_chip ? 0x103068u : ui_colour(p, 12);
    uint32_t type_col = static_cast<uint32_t>(panel.info["TypeColour"].as_int(0xffffff));
    if (light_chip && type_col == 0xffffffu) type_col = 0x185088u;
    uint32_t text_col = light_chip ? 0x203048u : ui_colour(p, 13);
    uint32_t text2_col = light_chip ? 0x304868u : ui_colour(p, 14);
    text(panel.info["Name"].as_string(), name_col, 7);
    text(panel.info["Type"].as_string(), type_col, 34);
    text(panel.info["Text"].as_string(), text_col, 61);
    text(panel.info["Text2"].as_string(), text2_col, panel.text2_y);
}

int ExtrasScreen::item_at(double px, double py) {
    const GameProfile& p = game_.profile();
    extras::Page pg = extras::page_of(p, mode_);
    double x0, y0, x1, y1;
    if (!game_.frame_rect(box_frame(), x0, y0, x1, y1)) return -1;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        if (!items_[i].valid) continue;
        double x = pg.x + (i % pg.cols) * pg.dx, y = pg.y + (i / pg.cols) * pg.dy;
        // CThumbnail 0x493cc0: (+0xa0, +0xa4) to + the box's size.
        if (px >= x && px < x + (x1 - x0) && py >= y && py < y + (y1 - y0)) return i;
    }
    return -1;
}

std::string ExtrasScreen::help_at(double x, double y) {
    const GameProfile& p = game_.profile();
    double c = bar_c(game_.now() * 60 / 1000), bx0, by0, bx1, by1;
    int mbar = game_.interface_frame(p.number(195, 41)), sbar = game_.interface_frame(p.number(197, 39));
    if (game_.frame_rect(mbar, bx0, by0, bx1, by1)) {
        double mx = p.number(196, 448), my = (by1 - by0) * c - (by1 - by0);
        for (int k = 0; k < Modes; ++k) {
            Json d = game_.button_def(60 + k);
            bool on = !d.is_null() && mode_buttons_[k].hit(game_, mx + d["X"].as_double(), my + d["Y"].as_double(), x, y);
            if (on && !mode_buttons_[k].hovered) game_.play_system_se(0);
            mode_buttons_[k].hovered = on;
            if (on) return d["Help"].as_string();
        }
    } else if (p.generation != Generation::Majikoi) {
        bool aoz_modes = game_.engine().load_spm("ExtraModeBarButton.ani") != nullptr;
        int count = aoz_modes ? Modes : 3;
        double mx = aoz_modes ? 448.0 : 432.0;
        double bw = aoz_modes ? 80.0 : 112.0;
        double bh = aoz_modes ? 30.0 : 32.0;
        double my = bh * c - bh;
        for (int k = 0; k < Modes; ++k) {
            bool on = k < count && (x >= mx + k * bw && x < mx + (k + 1) * bw && y >= my && y < my + bh);
            if (on && !mode_buttons_[k].hovered) game_.play_system_se(0);
            mode_buttons_[k].hovered = on;
        }
    }
    if (game_.frame_rect(sbar, bx0, by0, bx1, by1)) {
        double sx = p.number(198, 480), sy = H - (by1 - by0) * c;
        for (int k = 0; k < 6; ++k) {
            Json d = game_.button_def(49 + k);
            bool on = !d.is_null() && sound_buttons_[k].hit(game_, sx + d["X"].as_double(), sy + d["Y"].as_double(), x, y);
            if (on && !sound_buttons_[k].hovered) game_.play_system_se(0);
            sound_buttons_[k].hovered = on;
            if (on) return d["Help"].as_string();
        }
    } else if (p.generation != Generation::Majikoi) {
        double sx = 520.0, sy = H - 32.0 * c;
        static const double kOff[5] = {8, 48, 88, 128, 168};
        static const double kBtnW[5] = {40, 40, 40, 40, 80};
        sound_buttons_[0].hovered = false;
        for (int j = 0; j < 5; ++j) {
            int k = j + 1;
            bool on = (x >= sx + kOff[j] && x < sx + kOff[j] + kBtnW[j] && y >= sy && y < sy + 32.0);
            if (on && !sound_buttons_[k].hovered) game_.play_system_se(0);
            sound_buttons_[k].hovered = on;
        }
    }
    return bar_ ? bar_->help(x, y, page_c(game_.now() * 60 / 1000)) : std::string();
}

void ExtrasScreen::pointer(int type, double x, double y, int button) {
    mx_ = x, my_ = y;
    mouse_used_ = true, mouse_idle_ = 0;
    if (!viewer_.empty()) {
        viewer_pointer(type, x, y, button);
        return;
    }
    if (type == 0) {
        if (bar_ && bar_->drag(y)) return;
        int hit = hide_ ? -1 : item_at(x, y);
        hover_panel(hit);
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) items_[i].hovered = i == hit;
        game_.show_help(help_at(x, y), x, y);
        return;
    }
    if (type == 2) {
        if (bar_) bar_->release();
        return;
    }
    if (button == 1) { // right / B (0x48a763): empty the play list (0x48e790) when it has entries, else close; SE 2
        game_.play_system_se(2);
        if (!extras::g_list.empty()) {
            int64_t frame = game_.now() * 60 / 1000;
            for (size_t k = 0; k < extras::g_list.size(); ++k)
                fading_markers_.push_back({extras::g_list_mode, extras::g_list[k], static_cast<int>(k + 1), frame});
            extras::g_list.clear(), extras::g_list_mode = -1, extras::g_list_pos = -1;
        } else {
            close();
        }
        return;
    }
    if (hide_) { // any click shows the items again
        hide_ = false;
        return;
    }
    if (button == 0 && bar_ && bar_->press(x, y, page_c(game_.now() * 60 / 1000))) return;
    for (int k = 0; k < Modes; ++k)
        if (button == 0 && mode_buttons_[k].hovered) {
            // 0x42afa4…: the mode shown already: nothing; not allowed ([0x57ee4c] + 4k = 0):
            // SystemSE_Fail (0x42b143); else the play list emptied (0x48e790), the switch
            // (0x48b0b0) and system voice line 6 + k (silent here, see "System voices").
            // SystemSE_Select otherwise (0x42bd3c).
            bool refused = k != mode_ && !(allowed_ >> k & 1);
            game_.play_system_se(refused ? 3 : 1);
            if (k != mode_ && !refused) switch_mode(k);
            return;
        }
    for (int k = 0; k < 6; ++k)
        if (button == 0 && sound_buttons_[k].hovered) {
            game_.play_system_se(1); // 0x42bd3c
            sound_button(k);
            return;
        }
    int hit = item_at(x, y);
    if (hit < 0) return;
    Item& it = items_[hit];
    if (button == 0) open(it);
    else if (button == 2) mark(it);
}

void ExtrasScreen::wheel(double dy) {
    mouse_used_ = true, mouse_idle_ = 0;
    if (!viewer_.empty()) {
        // [0x57ef18] > 0 the previous picture, < 0 the next, without a crossfade (0x48a90e).
        if (!fade_) viewer_move(dy > 0 ? -1 : 1, false);
        return;
    }
    if (bar_) bar_->wheel(dy);
}

bool ExtrasScreen::key(const std::string& name) {
    mouse_used_ = false; // a key leaves mouse mode (0x4270d3)
    if (!viewer_.empty()) {
        // The pad bits of [0x57ef10] (0x524e30): 0x100 A (the A key, Return by default), 0x200 B
        // (the B key; Escape here as everywhere in the player), 0x40 left, 4 right. A and the
        // arrows only while no control is under the pointer.
        const Settings& s = game_.settings();
        bool a = name == "Return" || name == "Enter" || name == s.key(Settings::KeyA);
        bool b = name == "Escape" || name == s.key(Settings::KeyB);
        if (fade_) return a || b || name == "Left" || name == "Right";
        if (a && ss_hover_ < 0) {
            game_.play_system_se(1);
            viewer_advance();
        } else if (b) {
            close_viewer();
            game_.play_system_se(2);
        } else if (name == "Left" && ss_hover_ < 0) {
            viewer_move(-1, false);
        } else if (name == "Right" && ss_hover_ < 0) {
            viewer_move(1, false);
        } else {
            return false;
        }
        return true;
    }
    if (name == "Escape") {
        pointer(1, mx_, my_, 1);
        return true;
    }
    if (hide_ || leaving_) return false;
    static const char* const dirs[4] = {"Up", "Down", "Left", "Right"};
    for (int d = 0; d < 4; ++d)
        if (name == dirs[d]) {
            key_move(d);
            return true;
        }
    // A (0x100) on the hovered item opens it as a left click does (0x489d98 → 0x48bfa0).
    if (name == "Return" || name == "Enter" || name == game_.settings().key(Settings::KeyA)) {
        for (auto& it : items_)
            if (it.hovered) {
                open(it);
                return true;
            }
    }
    return false;
}

// 0x48be60: the item i becomes the hovered one (the old one let go, 0x48bf40), +0x2d0 = i, and a
// valid one plays SystemSE_Cursor (0x409590 with 0).
void ExtrasScreen::key_hover(int i) {
    if (i < 0 || i >= static_cast<int>(items_.size())) return;
    if (items_[i].hovered) return;
    for (int k = 0; k < static_cast<int>(items_.size()); ++k) items_[k].hovered = k == i;
    hover_panel(i);
    key_index_ = i;
    if (items_[i].valid) game_.play_system_se(0);
}

// 0x4302d0 over the valid items (0x48f490 collects them): dir 0 up / 1 down takes the nearest row
// above / below the item (none: the last / first row), 2 left / 3 right the nearest column (none:
// the last / first); on that line the item nearest in the other direction, the lower / righter one
// on a tie (0x43055c / 0x430814 / 0x430aba / 0x430d67: cmp candidate, best; jle skip). -1 when there
// is no valid item.
int ExtrasScreen::nearest(int from, int dir) const {
    extras::Page pg = extras::page_of(game_.profile(), mode_);
    auto pos = [&](int i, int& x, int& y) {
        x = pg.x + (i % pg.cols) * pg.dx;
        y = pg.y + (i / pg.cols) * pg.dy;
    };
    int fx, fy;
    pos(from, fx, fy);
    bool vertical = dir < 2;
    int best = 10000, line = 0, far_line = 0;
    bool found = false, any = false;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        if (!items_[i].valid) continue;
        int x, y;
        pos(i, x, y);
        int v = vertical ? y : x, f = vertical ? fy : fx;
        int d = dir == 0 || dir == 2 ? f - v : v - f;
        if (d > 0 && d < best) best = d, line = v, found = true;
        bool further = dir == 0 || dir == 2 ? v > far_line : v < far_line;
        if (!any || further) far_line = v;
        any = true;
    }
    if (!any) return -1;
    if (!found) line = far_line;
    int pick = -1, pick_d = 0, pick_o = 0;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        if (!items_[i].valid) continue;
        int x, y;
        pos(i, x, y);
        if ((vertical ? y : x) != line) continue;
        int o = vertical ? x : y, d = std::abs((vertical ? fx : fy) - o);
        if (pick < 0 || d < pick_d || (d == pick_d && o > pick_o)) pick = i, pick_d = d, pick_o = o;
    }
    return pick;
}

// The list's pad bits (state 2: 1 up 0x489ffd, 0x10 down 0x48a156, 0x40 left / 4 right
// 0x48a361). With nothing hovered the item the keys last chose is hovered again (0x489fd9).
// Up on the top row scrolls the list a row up (0x483320, 0x48bba0) and keeps the place; at the
// top it goes to the end and on to the last row. Down on the bottom row scrolls a row down,
// taking the item above when the place is empty; at the end it goes back to the top and on to
// the first row. Otherwise, and left / right, the nearest item that way (0x48f490).
void ExtrasScreen::key_move(int dir) {
    int h = -1;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i)
        if (items_[i].hovered) h = i;
    if (h < 0) {
        key_hover(std::min(key_index_, static_cast<int>(items_.size()) - 1));
        return;
    }
    extras::Page pg = extras::page_of(game_.profile(), mode_);
    int& scroll = extras::g_scroll[mode_];
    auto rebuild = [&](int to) {
        if (bar_) bar_->set(to);
        else scroll = to;
        build();
    };
    int max = bar_ ? bar_->max() : 0;
    if (dir == 0 && h < pg.cols) {
        if (scroll > 0) {
            rebuild(scroll - 1);
            key_index_ = -1;
            key_hover(h);
            return;
        }
        rebuild(max);
    } else if (dir == 1 && h >= (pg.rows - 1) * pg.cols) {
        if (scroll < max) {
            rebuild(scroll + 1);
            int at = h < static_cast<int>(items_.size()) && items_[h].valid ? h : h - pg.cols;
            key_hover(at);
            return;
        }
        rebuild(0);
    }
    int to = nearest(h, dir);
    if (to >= 0) key_hover(to);
}

// Not seen: the info message (0x43b3f0) and SE 3.
void ExtrasScreen::locked() {
    static const char* const text[Modes] = {"一度も見たことがないＣＧです", "一度も聞いたことがない曲です",
                                            "一度も見たことがないシーンです", "一度も見たことがないイベントです"};
    game_.info(text[mode_], false, true);
    game_.play_system_se(3);
}

// A middle click (0x48a52e → 0x48e4f0): a seen item goes into the play list or out of it.
void ExtrasScreen::mark(Item& it) {
    if (!it.seen) {
        locked();
        return;
    }
    if (extras::g_list_mode != mode_) extras::g_list.clear(), extras::g_list_mode = mode_, extras::g_list_pos = -1;
    auto at = std::find(extras::g_list.begin(), extras::g_list.end(), it.entry);
    if (at != extras::g_list.end()) {
        // Taking out the entry the list position is on moves the position to the one before it,
        // from the first to the last (0x48e5a2); its marker fades out over 8 frames (0x493200).
        int k = static_cast<int>(at - extras::g_list.begin()), n = static_cast<int>(extras::g_list.size());
        fading_markers_.push_back({mode_, *at, k + 1, game_.now() * 60 / 1000});
        int& pos = extras::g_list_pos;
        if (pos == k) pos = k == 0 ? n - 1 : k - 1;
        extras::g_list.erase(at);
        if (pos > k) --pos;
        if (extras::g_list.empty()) pos = -1;
    } else {
        extras::g_list.push_back(it.entry);
        marked_at_[it.entry] = game_.now() * 60 / 1000;
    }
    game_.play_system_se(1);
}

// A left click (0x48bfa0).
void ExtrasScreen::open(Item& it) {
    if (!it.seen) {
        locked();
        return;
    }
    bool listed = extras::g_list_mode == mode_ &&
                  std::find(extras::g_list.begin(), extras::g_list.end(), it.entry) != extras::g_list.end();
    switch (mode_) {
    case 0: {
        // The CG viewer: this CG's seen pictures, or those of every listed CG in list order.
        std::vector<int> pictures;
        if (listed) {
            for (int entry : extras::g_list)
                if (entry >= 0 && entry < static_cast<int>(cg_.size()))
                    for (int v : cg_[entry]) if (v >= 0 && game_.engine().global_list(0x162, v)) pictures.push_back(v);
        } else {
            pictures = it.visuals;
        }
        open_viewer(std::move(pictures));
        break;
    }
    case 1:
        // 0x48c3c5: the track becomes [0x6322bc]; listed, the list plays on from it (0x48ec00),
        // else the list position goes to its end and the track plays.
        playing_bgm_ = it.bgm;
        if (listed) {
            sound_button(2);
        } else {
            extras::g_list_pos = -1;
            play_music(it.bgm);
        }
        break;
    default:
        // 回想 / event ([0x57a754] / [0x57a758], [0x57ee4a] = 1): run once the screen is gone; a
        // listed one goes on with the rest of the list after it (0x48c51a).
        extras::g_list_pos = -1;
        if (listed) extras::g_list_pos = static_cast<int>(std::find(extras::g_list.begin(), extras::g_list.end(), it.entry) - extras::g_list.begin());
        if (play_) play_(mode_, it.entry);
        close();
        break;
    }
    game_.play_system_se(1);
}

void ExtrasScreen::play_music(int bgm) {
    if (bgm < 0) return;
    playing_bgm_ = bgm;
    bgm_fading_ = false;
    game_.play_bgm_row(bgm);
}

// Row 53 (0x42af4a): the BGM object goes at once; the track ([0x6322bc]) is kept, so play starts
// it again.
void ExtrasScreen::stop_music() {
    game_.stop_bgm();
}

// 0x48f360: the MusicMode.dat entry of a track: 0 for no track (bgm < 0), -1 when not listed.
int ExtrasScreen::music_entry(int bgm) const {
    if (music_.empty()) return -1;
    if (bgm < 0) return 0;
    auto at = std::find(music_.begin(), music_.end(), bgm);
    return at == music_.end() ? -1 : static_cast<int>(at - music_.begin());
}

// The play list's entry at the list position as a track (MusicMode.dat[entry], [0x64b594]).
void ExtrasScreen::play_listed() {
    int pos = extras::g_list_pos;
    if (pos < 0 || pos >= static_cast<int>(extras::g_list.size())) return;
    int entry = extras::g_list[pos];
    if (entry >= 0 && entry < static_cast<int>(music_.size())) play_music(music_[entry]);
}

// Previous (d -1, 0x48ed80) / next (d 1, 0x48f1b0). With a play list whose position is on an
// entry ([0x64b7bc] not at its end): the list's previous / next entry, wrapping. Otherwise the
// MusicMode.dat entry before / after the track's (0x48f360), wrapping, skipping tracks not heard
// (list 0x164).
void ExtrasScreen::move_music(int d) {
    int n = static_cast<int>(extras::g_list.size());
    if (n > 0 && extras::g_list_pos >= 0 && extras::g_list_pos < n) {
        extras::g_list_pos = (extras::g_list_pos + d + n) % n;
        play_listed();
        return;
    }
    int count = static_cast<int>(music_.size());
    bool any = false;
    for (int b : music_) any = any || (b >= 0 && game_.engine().global_list(0x164, b) != 0);
    if (!any) return; // the exe would search for ever
    int i = music_entry(playing_bgm_);
    do {
        i += d;
        if (i < 0) i = count - 1;
        if (i >= count) i = 0;
    } while (music_[i] < 0 || game_.engine().global_list(0x164, music_[i]) == 0);
    play_music(music_[i]);
}

// The sound bar's buttons (the button switch, 0x42af13-0x42af70).
void ExtrasScreen::sound_button(int k) {
    switch (k) {
    case 0: hide_ = true; game_.hide_help(); break; // row 49: hide the items and bars (CExtraMode vt+0x10)
    case 1: move_music(-1); break;                  // 50
    case 2: {                                       // 51, 0x48ec00
        // With a play list: from its first entry, or from the playing track's entry when that is
        // listed; the track gap counter (+0x314) starts again. Without one: the track again, or
        // the next one when there is none.
        if (!extras::g_list.empty()) {
            extras::g_list_pos = 0;
            if (playing_bgm_ >= 0) {
                auto at = std::find(extras::g_list.begin(), extras::g_list.end(), music_entry(playing_bgm_));
                if (at != extras::g_list.end()) extras::g_list_pos = static_cast<int>(at - extras::g_list.begin());
            }
            track_gap_ = 0;
            play_listed();
        } else if (playing_bgm_ >= 0) {
            play_music(playing_bgm_);
        } else {
            move_music(1);
        }
        break;
    }
    case 3: move_music(1); break;                   // 52
    case 4: stop_music(); break;                    // 53
    case 5:                                         // 54: the play list emptied (0x48e790), then closed
        extras::g_list.clear(), extras::g_list_mode = -1, extras::g_list_pos = -1;
        close();
        break;
    }
}

void ExtrasScreen::switch_mode(int mode) {
    close_panel();
    extras::g_list.clear(); // 0x48e790: the BGM plays on
    extras::g_list_mode = -1;
    extras::g_list_pos = -1;
    int64_t frame = game_.now() * 60 / 1000;
    if (!leaving_) {
        leaving_.emplace();
        leaving_->items = std::move(items_);
        leaving_->mode = mode_;
        leaving_->bar = std::move(bar_);
        leaving_->start = frame;
    }
    leaving_->wait_from = frame; // a second switch starts the wait again; the old page keeps fading
    items_.clear();
    mode_ = mode;
    built_scroll_ = -1;
}

// The wait over (0x48ab44): the new page (items fading in, the title and scroll bars made again)
// with a crossfade from the screen as it is (0x48bb75).
void ExtrasScreen::finish_switch(int64_t frame) {
    DrawList old;
    draw_content(old, frame);
    leaving_.reset();
    build();
    page_frame_ = built_frame_ = frame;
    begin_fade(std::move(old));
}

// The crossfade between what was on the screen (`old_pic`, taken before the change) and what is
// now: CCrossFade with time 20, which its ctor (0x494730) makes 20 × 3 / 5 × (32 - [0x632abc]) / 16
// frames at the screen-effect speed, counted linearly.
void ExtrasScreen::begin_fade(DrawList old_pic) {
    Fade f;
    f.old_id = game_.new_group_id();
    f.new_id = game_.new_group_id();
    f.old_pic = std::move(old_pic);
    draw_content(f.new_pic, game_.now() * 60 / 1000);
    f.n = std::max(1, 20 * 3 / 5 * (32 - game_.settings().effect_speed(Settings::ScreenEffectRow)) / 16);
    fade_ = std::move(f);
}

// A seen CG picked (0x48bfa0): the items hide (vt+0x10, state 9), the mode and sound bars slide
// out (vt+8, state 5), the title and scroll bars go, and the first picture shows with a crossfade
// from the list (0x48eac0 with 0); CExtraMode state 4.
void ExtrasScreen::open_viewer(std::vector<int> pictures) {
    if (pictures.empty()) return;
    close_panel();
    int64_t frame = game_.now() * 60 / 1000;
    DrawList old;
    draw_content(old, frame);
    viewer_ = std::move(pictures);
    viewer_index_ = 0;
    viewer_frame_ = 0;
    game_.hide_help();
    begin_fade(std::move(old));
}

// 0x48bcf0: back to the CG list ([0x632cec] = 0x1000, state 5): the title bar and the scroll bar
// made again, the mode and sound bars sliding back in (state 2), the items shown again (vt+0xc:
// state 3, their fade long over, so at once), with a crossfade from the picture (0x432100 (20)).
void ExtrasScreen::close_viewer() {
    int64_t frame = game_.now() * 60 / 1000;
    DrawList old;
    draw_content(old, frame);
    viewer_.clear();
    ss_drag_ = false;
    opened_frame_ = page_frame_ = frame; // the bars from the start of their slide (they slid out in the viewer)
    // CPlayList vt+3 (0x493230): markers return by fading in from 0 to 256 by 32/frame.
    for (int entry : extras::g_list) marked_at_[entry] = frame;
    begin_fade(std::move(old));
}

// 0x48eac0: picture `index` as the background (0x431810), offset for the pointer; with fade 0 a
// crossfade (0x432100 (20)); the slideshow count (+0x310) starts again.
void ExtrasScreen::viewer_show(int index, bool fade) {
    DrawList old;
    if (fade) draw_content(old, game_.now() * 60 / 1000);
    viewer_index_ = index;
    viewer_frame_ = 0;
    if (fade) begin_fade(std::move(old));
}

// A left click or A with no control under the pointer, and the slideshow: the next picture with a
// crossfade, after the last back to the list (0x48a853, 0x48a984).
void ExtrasScreen::viewer_advance() {
    if (viewer_index_ + 1 >= static_cast<int>(viewer_.size())) close_viewer();
    else viewer_show(viewer_index_ + 1, true);
}

// 0x48f000 / 0x48f0c0: the previous / next picture while there is one (no wrap, no closing).
void ExtrasScreen::viewer_move(int d, bool fade) {
    int next = viewer_index_ + d;
    if (next < 0 || next >= static_cast<int>(viewer_.size())) return;
    viewer_show(next, fade);
}

// The viewer's input (state 4, 0x48a80d). The slideshow bar's controls take the pointer first
// (the hovered object [0x632ce8] + 0x24): a left click on one is the bar's; a right click goes back
// whatever is under the pointer.
void ExtrasScreen::viewer_pointer(int type, double x, double y, int button) {
    if (type == 0) {
        if (ss_drag_) drag_speed(x);
        int hit = slideshow_control_at(x, y);
        if (hit != ss_hover_ && hit >= 0) game_.play_system_se(0); // 0x42d982
        ss_hover_ = hit;
        for (int k = 0; k < 5; ++k) show_buttons_[k].hovered = k == hit;
        if (hit >= 0) game_.show_help(game_.button_def(55 + hit)["Help"].as_string(), x, y);
        else game_.hide_help();
        return;
    }
    if (type == 2) {
        ss_drag_ = false;
        return;
    }
    if (button == 0 && ss_hover_ >= 0) {
        game_.play_system_se(1); // 0x42bd3c (the slider's row 59 too, 0x42aa01)
        if (ss_hover_ == 4) {
            ss_drag_ = true; // 0x465320: the value follows the pointer while the button is held
            drag_speed(x);
        } else {
            slideshow_button(ss_hover_);
        }
        return;
    }
    if (fade_) return; // [0x641118]
    if (button == 0) { // the next picture; after the last, back to the list (SE 1)
        game_.play_system_se(1);
        viewer_advance();
    } else if (button == 1) { // back to the list (SE 2)
        close_viewer();
        game_.play_system_se(2);
    }
}

// The bar's buttons (the button switch 0x42958f, rows 55-58): 55 pins / unpins it ([0x632808]
// 0 ↔ 1, 0x42aa8d), 56 ends the slideshow (0x48bcf0), 57 / 58 the previous / next picture with a
// crossfade (0x48f000 / 0x48f0c0 with 0).
void ExtrasScreen::slideshow_button(int k) {
    Settings& s = game_.settings();
    switch (k) {
    case 0: s.options[55] = s.option(55) ? 0 : 1; break;
    case 1: close_viewer(); break;
    case 2: viewer_move(-1, true); break;
    case 3: viewer_move(1, true); break;
    }
}

// CSlideshowBar (ctor 0x4839d0, update 0x483c20; made with the extras screen, 0x488b23): System.dat
// 199 (Interface animation 40, 420 × 30) at x column 200 (380), y 600 - its slide counter's value
// of its height; Button.dat rows 55-58 (CButtons, kind 0x10) and 59 (a CSlider, kind 0x11: the
// slideshow speed [0x632988], 0..32) at its place + their X / Y. Shown (state 2) while the mouse is
// in use and the pointer is at x ≥ column 200, 600 - column 42 ≤ y < 600, or while pinned (row 55,
// [0x632808]); it hides (5) when the mouse in use leaves that strip, and always outside the viewer
// (CExtraMode +0x2c8 ≠ 4). The counter (max(1, (32 - [0x632ac8]) × 8 / 16) frames) moves up while
// shown and down while hidden; once down, a control of the bar keeping the hover lets go of it
// (0x42dc20 for kinds 0x10 / 0x11). Not read: what calls its vtable slot 6 (0x483de0, +0x100 = 1,
// keeping it shown until the mouse is used again).
void ExtrasScreen::step_slideshow_bar() {
    const GameProfile& p = game_.profile();
    bool in_strip = mx_ >= p.number(200, 380) && my_ >= H - p.number(42, 30) && my_ < H;
    if (!ss_shown_) {
        if (in_strip && mouse_used_) ss_shown_ = true;
    } else if (!in_strip && mouse_used_) {
        ss_shown_ = false;
    }
    if (game_.settings().option(55) != 0) ss_shown_ = true;
    if (viewer_.empty()) ss_shown_ = false;
    if (ss_shown_) {
        ss_t_ = std::min(ss_t_ + 1, FadeFrames());
    } else if (ss_t_ > 0) {
        --ss_t_;
    } else if (ss_hover_ >= 0) {
        show_buttons_[ss_hover_].hovered = false;
        ss_hover_ = -1;
        ss_drag_ = false;
    }
}

double ExtrasScreen::slideshow_bar_y() const {
    double x0, y0, x1, y1;
    int frame = const_cast<Game&>(game_).interface_frame(game_.profile().number(199, 40));
    int h = const_cast<Game&>(game_).frame_rect(frame, x0, y0, x1, y1) ? static_cast<int>(y1 - y0) : 0;
    return H - h * ss_t_ / FadeFrames();
}

// The bar's control under a point: a button inside its picture (ExeButton::hit), the slider from 6
// left of its track to 6 past its end, 12 above and below (0x465200); -1 for none.
int ExtrasScreen::slideshow_control_at(double x, double y) const {
    if (ss_t_ == 0) return -1;
    double bx = game_.profile().number(200, 380), by = slideshow_bar_y();
    for (int k = 0; k < 5; ++k) {
        Json d = const_cast<Game&>(game_).button_def(55 + k);
        if (d.is_null()) continue;
        double cx = bx + d["X"].as_double(), cy = by + d["Y"].as_double();
        bool hit = k == 4 ? x >= cx - 6 && x < cx + d["Width"].as_double() + 6 && y >= cy - 12 && y < cy + 12
                          : show_buttons_[k].hit(const_cast<Game&>(game_), cx, cy, x, y);
        if (hit) return k;
    }
    return -1;
}

// The slider (0x465320): (x - track + width / max / 2) × max / width, kept in 0..max.
void ExtrasScreen::drag_speed(double x) {
    Json d = game_.button_def(59);
    int w = d.is_null() ? 0 : d["Width"].as_int(0), m = 32;
    if (w <= 0) return;
    int track = static_cast<int>(game_.profile().number(200, 380) + d["X"].as_double());
    int v = (static_cast<int>(std::floor(x)) - track + w / m / 2) * m / w;
    game_.settings().sliders[59] = std::clamp(v, 0, m) / static_cast<double>(m);
}

void ExtrasScreen::draw_slideshow_bar(DrawList& list) {
    if (ss_t_ == 0) return;
    const GameProfile& p = game_.profile();
    int a = 256 * ss_t_ / FadeFrames(); // +0xd0: the counter's value of 256
    double bx = p.number(200, 380), by = slideshow_bar_y();
    game_.draw_frame(list, game_.interface_frame(p.number(199, 40)), bx, by, a / 256.0);
    bool pinned = game_.settings().option(55) != 0;
    for (int k = 0; k < 4; ++k) {
        Json d = game_.button_def(55 + k);
        // Row 55's setting is the pin (value 1): column 3 while pinned, column 4 while not.
        if (!d.is_null()) show_buttons_[k].draw(game_, list, bx + d["X"].as_double(), by + d["Y"].as_double(), k != 0 || pinned, a);
    }
    // The speed's knob (CSlider draw 0x464ec0): column 3 at the track's x + value × width / 32;
    // shown, drawn and then added in the glow colour, else at the bar's alpha.
    Json d = game_.button_def(59);
    if (!d.is_null()) {
        const auto& sliders = game_.settings().sliders;
        int speed = sliders.count(59) ? static_cast<int>(std::lround(sliders.at(59) * 32)) : 0;
        int knob = d["On"].as_int(-1), w = d["Width"].as_int(0);
        double kx = bx + d["X"].as_double() + speed * w / 32, ky = by + d["Y"].as_double();
        if (a < 256) {
            game_.draw_frame(list, knob, kx, ky, a / 256.0);
        } else {
            game_.draw_frame(list, knob, kx, ky);
            uint32_t glow = glow_colour(p, show_buttons_[4].hover_value(), show_buttons_[4].pulse);
            if (glow) game_.draw_frame_blit(list, knob, kx, ky, 0x2000, glow);
        }
    }
}

// The picture as the background (0x48eac0 → 0x431810); one larger than the screen moves with the
// pointer: offset = (size - screen) × pointer / screen (0x4887f0 / 0x488830).
void ExtrasScreen::draw_viewer(DrawList& list, int64_t frame) {
    (void)frame;
    game_.fill(list, 0, 0, W, H, 0xFF000000);
    auto bg = game_.engine().background(viewer_[viewer_index_], ImageEffect{});
    int w = static_cast<int>(W), h = static_cast<int>(H);
    if (bg.image.valid()) game_.engine().size_of(bg.image, w, h);
    double ox = w > W ? (w - W) * std::clamp(mx_, 0.0, W) / W : 0;
    double oy = h > H ? (h - H) * std::clamp(my_, 0.0, H) / H : 0;
    if (bg.image.valid()) game_.draw_texture(list, {bg.image.archive, bg.image.file, false, {}}, -ox, -oy, w, h);
    int pw, ph;
    if (bg.patch.valid() && game_.engine().size_of(bg.patch, pw, ph))
        game_.draw_texture(list, {bg.patch.archive, bg.patch.file, true, {}}, bg.patch_x - ox, bg.patch_y - oy, pw, ph);
}


// --- Config (CConfigMenu 0x45a600; docs/engine-notes.md, "Config menu") ---
//
// The four pages (System.dat columns 233-236: animations 68-71, SYSTEM 690, MESSAGE 970, SOUND
// 427, KEY 607 high) are one column, scrolled inside y 35-535 from y 35 - the scroll position
// ([0x63282c], kept between openings); it slides in from x -48 at alpha 0 over 8 frames (0x45aa50).
// Each Button.dat row is a control centred at (X, Y) on its page (the exe makes a CButton or a
// CSlider per row, 0x45a7df). The title bar (column 239: CONFIG MENU) and the tab bar (column 202,
// rows 44-48 on it) slide in like the save list's; the scroll bar (ScrollBar above) is made for the
// column's height, 600 - column 42 - 70 = 500 px shown, 40 px a step (0x439721). Not from the exe
// yet: how a row's kind and page are chosen (the 0x14-byte head of the exe's Button entries), the
// radio / check / key-box behaviour and the setting each slider maps to (the auto speed, the
// window opacity).

class ConfigScreen : public GameScreen {
public:
    explicit ConfigScreen(Game& game)
        : GameScreen(game), opened_frame_(game.now() * 60 / 1000), scroll_(game.settings().config_scroll),
          bar_(game, &scroll_, static_cast<int>(page_top(4)), static_cast<int>(H) - game.profile().number(42, 30) - 70, 40) {
        config_strings_ = game_.engine().int_table("ConfigString.dat");
        font_colors_ = game_.engine().font_colors();
        sample_color_group_ = game_.engine().char_color_group(game_.profile().number(497, 476));
        build();
    }
    bool backdrop() const override { return true; }

    void draw(DrawList& list) override;
    void pointer(int type, double x, double y, int button) override;
    void wheel(double dy) override { bar_.wheel(dy); }
    bool key(const std::string& name) override;

private:
    enum class Kind { Slider, Radio, Check, Key, Button };
    struct Control {
        int row;
        Json def;
        Kind kind;
        int group;
        int index;
        double top; // the page's top in the column
        ExeButton button;
        double x() const { return def["X"].as_double(); }
        double y() const { return top + def["Y"].as_double(); }
        double width() const { return def["Width"].as_double(); }
        int on() const { return def["On"].as_int(-1); }
        int off() const { return def["Off"].as_int(-1); }
        int extra() const { return def["Extra"].as_int(-1); }
        std::string help() const { return def["Help"].as_string(); }
    };

    static constexpr double PageTop = 35, PageBottom = 535, TabY = 535;
    static constexpr double ScrollX = 770;

    void build();
    void scroll_to(double v) { bar_.set(static_cast<int>(v)); }
    Control* control_at(double px, double py); // page coordinates
    int slider_steps(const Control& c) const;  // the slider's value as the exe keeps it, 0..maximum
    void step_controls();
    void hover(ExeButton* b);
    int tab_at(double x, double y); // the tab bar's button (rows 44-48) under the point, or -1
    double slider_value(int row) const;
    void set_slider(int row, double v);
    // 0x465320: value = (x - the track's x + width / maximum / 2) × maximum / width, kept in 0..maximum.
    void drag_slider(const Control& c, double x);
    void press_button(int row);
    void close_config() {
        capturing_ = -1;
        game_.settings().config_scroll = scroll_;
        game_.save_settings();
        close();
    }
    double page_top(int page);   // a page's top in the column
    // The bars' and the column's counter, 0 → 1 over 8 frames; after closing it counts back to 0
    // (0x45aa64, state 6) and the menu goes.
    double slide() const {
        int64_t now = game_.now() * 60 / 1000;
        int n = menu_frames(8, 16);
        int64_t open = std::min<int64_t>(n, (closing_ < 0 ? now : closing_) - opened_frame_);
        if (closing_ >= 0) open = std::max<int64_t>(0, open - (now - closing_));
        return static_cast<double>(open) / n;
    }
    void begin_close() override {
        if (closing_ < 0) closing_ = game_.now() * 60 / 1000;
        hover(nullptr);
    }
    bool closed() const override { return closing_ >= 0 && slide() <= 0; }
    int64_t closing_ = -1;

    int64_t opened_frame_;
    int scroll_;
    ScrollBar bar_;
    std::vector<Control> controls_;
    int capturing_ = -1;
    Control* dragging_ = nullptr;
    int focus_ = -1;                // focused control index (keyboard nav / slider grab)
    bool grabbed_ = false;          // CSlider keyboard-grabbed state ([[0x632ce8]+0xec] == 2)
    int system_hover_ = -1;
    int64_t frame_ = -1;            // the 1/60 s frames the controls have been stepped to
    ExeButton* hovered_ = nullptr;
    std::array<ExeButton, 5> tabs_;  // the tab bar's CButtons, Button.dat rows 44-48

    // サンプルメッセージ (CConfigString type 0, update 0x45b7e0): while row 129's switch is on, the
    // strings of System.dat columns 27-31 (the empty ones skipped, in turn) are typed one at a time
    // as a text of type 0x2000 at ConfigString.dat row 0 (40, 219) of its page, at the text speed;
    // once typed, each stays the auto mode's wait ((2 × glyphs + 100) × (32 - auto speed) / 20 + 1
    // frames, 0x45ba0a) and fades out over 6 frames (0x469b40) while the next one starts.
    struct Sample {
        MessageText text;
        std::vector<int> times;
        int64_t start = 0, typed = -1, out = -1;
    };
    std::optional<Sample> sample_;
    std::vector<Sample> samples_out_;
    int sample_next_ = 0;
    std::vector<std::vector<int>> config_strings_;
    std::vector<Engine::FontColorEntry> font_colors_;
    int sample_color_group_ = -1;
    uint32_t font_color_rgb(int group) const;
    void draw_config_strings(DrawList& list, double left, double top, double c_open);
    void step_sample(int64_t frame);
    void draw_sample(DrawList& list, double x, double y, int64_t frame);
};


uint32_t ConfigScreen::font_color_rgb(int group) const {
    if (group < 0 || group >= static_cast<int>(font_colors_.size())) return 0xFFFFFFu;
    int base = 200 + 4 * group;
    auto ch = [&](int k) {
        int v = static_cast<int>(std::lround(slider_value(base + k) * 16));
        return static_cast<uint32_t>(std::clamp(v * 16, 0, 255));
    };
    uint32_t rgb = ch(0) << 16 | ch(1) << 8 | ch(2);
    return rgb == 0 ? 1 : rgb; // 0x408cd0: an all-zero colour gets blue 1
}

void ConfigScreen::step_sample(int64_t frame) {
    const Settings& s = game_.settings();
    const GameProfile& prof = game_.profile();
    samples_out_.erase(std::remove_if(samples_out_.begin(), samples_out_.end(),
                                      [&](const Sample& o) { return frame - o.out >= 6; }),
                       samples_out_.end());
    // Row 129 (0x42c167) flips [0x632954] and calls CConfigString::refresh (0x45bb90), which frees
    // the sample CString and resets its index and wait counter.
    if (s.option(129) == 0) {
        sample_.reset();
        samples_out_.clear();
        sample_next_ = 0;
        return;
    }
    if (sample_) {
        Sample& cur = *sample_;
        int elapsed = static_cast<int>((frame - cur.start) * 1000 / 60);
        if (cur.typed < 0 && (cur.times.empty() || elapsed >= cur.times.back())) cur.typed = frame;
        if (cur.typed >= 0) {
            int glyphs = cur.text.new_glyphs();
            int wait = (2 * glyphs + 100) * (32 - std::clamp(s.auto_speed, 0, 32)) / 20 + 1;
            if (frame - cur.typed >= wait) {
                cur.out = frame;
                samples_out_.push_back(std::move(cur));
                sample_.reset();
            }
        }
        return;
    }
    auto text_of = [&](int i) { return prof.text(27 + i, ""); };
    if (text_of(sample_next_).empty()) return; // 0x45b885
    Sample next;
    next.text = MessageText::parse(text_of(sample_next_));
    next.times = next.text.schedule(s.text_speed, s.option(Settings::PunctuationWaitRow) == 0);
    next.start = frame;
    sample_ = std::move(next);
    for (int k = 0; k < 5; ++k) { // the next non-empty one (0x45b960)
        sample_next_ = (sample_next_ + 1) % 5;
        if (!text_of(sample_next_).empty()) break;
    }
}

// The sample message (type 0x2000 → size group 1, columns 428-431: 20 × 27, gap 14; width =
// System.dat column 11 = 800, colour = character System.dat column 497's FontColor, 0x45b8af).
void ConfigScreen::draw_sample(DrawList& list, double x, double y, int64_t frame) {
    const GameProfile& prof = game_.profile();
    TextStyle st;
    st.char_width = prof.number(428, 20) + prof.number(430, 0);
    st.font_size = prof.number(429, 27);
    st.row_pitch = st.font_size + prof.number(431, 14);
    st.max_row_width = prof.width;
    uint32_t rgb = font_color_rgb(sample_color_group_);
    st.top = st.bottom = 0xFF000000u | rgb;
    st.gradient = false;
    auto draw_one = [&](const Sample& smp, double alpha) {
        int elapsed = static_cast<int>((frame - smp.start) * 1000 / 60), visible = 0;
        while (visible < static_cast<int>(smp.times.size()) && smp.times[visible] <= elapsed) ++visible;
        draw_text(list, smp.text.text, smp.text.sizes, st, x, y + Game::GlyphTop, visible, alpha);
    };
    for (const auto& o : samples_out_) draw_one(o, static_cast<double>(256 * (6 - (frame - o.out)) / 6) / 256);
    if (sample_) draw_one(*sample_, 1);
}

// How まじこい.exe treats each config row. The heads of Button.dat rows 0-199 are filled by the
// system init (0x4026a0, copied at 0x40776b; tools/re/btnheads.py): +0 the kind (12 CButton, 13
// CSlider), +0xc the setting's variable, +0x10 a button's value or a slider's maximum; rows 200 on
// are added at 0x4077fb-0x407cf9: per character 4 text-colour rows from row 200 (R / G / B
// sliders, maximum 16, and a default button), then one voice switch each (from row 200 + 4 × the
// colour characters = 244). A button acts by its row in the button switch (0x42958f): the rows
// sharing a variable are a radio group, each setting it to its value (0x42ba91); a check toggles
// its variable between 0 and 1 (0x42c2e9); rows 161-175 take a key (0x42bbae); 89, 129, 135, 136
// and the colour defaults have their own handlers. The config menu makes a control for every
// kind-12 / 13 row with a picture (column 3 or 5, 0x45a7ad), on the page whose height the system
// init added to its Y (0x407d19-0x407f12: rows 120-151 and the colour rows below SYSTEM, 152-160
// and the voice rows below MESSAGE, 161-199 below SOUND).
namespace config_rows {
constexpr int ColourFirst = 200, ColourCharacters = 11, VoiceFirst = ColourFirst + 4 * ColourCharacters, VoiceLast = 272;

int slider_max(int row) {
    if (row >= ColourFirst && row < VoiceFirst) return (row - ColourFirst) % 4 < 3 ? 16 : 0;
    switch (row) {
    case 86: case 87: case 88: return 16;  // the backdrop's colour (0x632acc-0x632ad4)
    case 90: case 91: case 92: case 93: case 94: case 95:
    case 120: case 130: case 150: case 152: case 153: case 154: case 155: case 156: case 157: return 32;
    case 133: return 8;                     // skip speed (0x632984)
    default: return 0;
    }
}

bool check(int row) {
    switch (row) {
    case 84: case 85: case 127: case 128: case 131: case 132: case 134: case 151: case 158: case 159: case 160: return true;
    default: return row >= VoiceFirst && row <= VoiceLast;
    }
}

// The radio groups' rows, in row order (each group shares one variable).
const std::vector<std::vector<int>>& radio_groups() {
    static const std::vector<std::vector<int>> g = [] {
        std::vector<std::vector<int>> v = {{68, 69, 70}, {71, 72, 73}, {121, 122}, {123, 124}, {125, 126},
                                           {137, 138, 139, 140}, {141, 142, 143}, {144, 145, 146}, {147, 148, 149}};
        for (int r = 74; r <= 118; r += 2)
            if (r < 84 || r > 95) v.push_back({r, r + 1}); // 74-83 and 96-119 in pairs
        for (int r = 176; r <= 196; r += 4) v.push_back({r, r + 1, r + 2, r + 3});
        return v;
    }();
    return g;
}

int page(int row) {
    if (row >= 68 && row <= 119) return 0;
    if ((row >= 120 && row <= 151) || (row >= ColourFirst && row < VoiceFirst)) return 1;
    if ((row >= 152 && row <= 160) || (row >= VoiceFirst && row <= VoiceLast)) return 2;
    if (row >= 161 && row <= 199) return 3;
    return -1;
}
} // namespace config_rows

void ConfigScreen::build() {
    using namespace config_rows;
    controls_.clear();
    for (int row = 68; row <= VoiceLast; ++row) {
        int pg = page(row);
        if (pg < 0) continue;
        Json d = game_.button_def(row);
        if (d.is_null() || (d["On"].as_int(-1) < 0 && d["Extra"].as_int(-1) < 0)) continue;
        double top = page_top(pg);
        size_t before = controls_.size();
        if (slider_max(row) > 0) {
            controls_.push_back({row, d, Kind::Slider, row, 0, top});
        } else if (check(row)) {
            controls_.push_back({row, d, Kind::Check, row, 0, top});
        } else if (row >= 161 && row <= 175) {
            controls_.push_back({row, d, Kind::Key, row, 0, top});
        } else {
            Kind kind = Kind::Button;
            int first = row, index = 0;
            for (const auto& g : radio_groups()) {
                auto it = std::find(g.begin(), g.end(), row);
                if (it == g.end()) continue;
                kind = Kind::Radio;
                first = g.front();
                index = static_cast<int>(it - g.begin());
            }
            controls_.push_back({row, d, kind, first, index, top});
        }
        if (controls_.size() > before) controls_.back().button = ExeButton::of(d);
    }
    for (int k = 0; k < 5; ++k) tabs_[k] = ExeButton::of(game_.button_def(44 + k));
    hovered_ = nullptr;
}

// The pages' heights from their frames (System.dat columns 233-236); the column is all four.
double ConfigScreen::page_top(int page) {
    double top = 0;
    for (int k = 0; k < page; ++k) {
        const auto& p = game_.frame_pieces(game_.interface_frame(game_.profile().number(233 + k, 68 + k)));
        if (!p.empty()) top += p[0].dh;
    }
    return top;
}

double ConfigScreen::slider_value(int row) const {
    const Settings& s = game_.settings();
    switch (row) {
    case 120: return std::clamp(s.text_speed / 32.0, 0.0, 1.0);
    case 130: return std::clamp(s.auto_speed / 32.0, 0.0, 1.0);
    case 133: return std::clamp(s.skip_speed / 8.0, 0.0, 1.0);
    case 150: return s.window_opacity;
    case 152: return s.master_volume;
    case 153: return s.bgm_volume;
    case 154: return s.se_volume;
    case 155: return s.voice_volume;
    case 156: return s.system_volume;
    default:
        if (row >= 200 && row <= 243) { // FontColor.dat defaults (0x408b80)
            auto it = s.sliders.find(row);
            if (it != s.sliders.end()) return it->second;
            int idx = (row - 200) / 4, ch = (row - 200) % 4;
            if (idx < static_cast<int>(font_colors_.size()) && ch < 3) {
                int v = ch == 0 ? font_colors_[idx].r : ch == 1 ? font_colors_[idx].g : font_colors_[idx].b;
                return std::clamp(v, 0, 16) / 16.0;
            }
            return 1;
        }
        return s.slider(row);
    }
}

void ConfigScreen::set_slider(int row, double v) {
    Settings& s = game_.settings();
    // The exe keeps a slider's value as a whole number from 0 to its maximum (the row's head).
    if (int m = config_rows::slider_max(row); m > 0) v = std::round(std::clamp(v, 0.0, 1.0) * m) / m;
    switch (row) {
    case 120: s.text_speed = static_cast<int>(std::lround(std::clamp(v, 0.0, 1.0) * 32)); break;
    case 130: s.auto_speed = static_cast<int>(std::lround(std::clamp(v, 0.0, 1.0) * 32)); break;
    case 133: s.skip_speed = static_cast<int>(std::lround(std::clamp(v, 0.0, 1.0) * 8)); break;
    case 150: s.window_opacity = v; break;
    case 152: s.master_volume = static_cast<float>(v); break;
    case 153: s.bgm_volume = static_cast<float>(v); break;
    case 154: s.se_volume = static_cast<float>(v); break;
    case 155: s.voice_volume = static_cast<float>(v); break;
    case 156: s.system_volume = static_cast<float>(v); break;
    default: s.sliders[row] = v; break;
    }
    game_.apply_settings();
}

void ConfigScreen::drag_slider(const Control& c, double x) {
    int m = config_rows::slider_max(c.row), w = static_cast<int>(c.width());
    if (m <= 0 || w <= 0) return;
    int v = (static_cast<int>(std::floor(x)) - static_cast<int>(c.x()) + w / m / 2) * m / w;
    set_slider(c.row, std::clamp(v, 0, m) / static_cast<double>(m));
}

void ConfigScreen::press_button(int row) {
    // Row 89 (0x42c18a): restore backdrop colour from System.dat columns 19-21.
    if (row == 89)
        for (int r = 86; r <= 88; ++r) game_.settings().sliders.erase(r);
    // サンプルメッセージ (row 129, 0x42c167): flips [0x632954] and calls CConfigString::refresh(0)
    // (0x45ae80 → 0x45bb90), which deletes the active sample and resets the index.
    if (row == 129) {
        game_.settings().options[129] = game_.settings().option(129) ? 0 : 1;
        sample_.reset();
        samples_out_.clear();
        sample_next_ = 0;
    }
    // 文字のフォントタイプ (rows 135 / 136, 0x42bfb9 / 0x42bdd2).
    if (row == 135 || row == 136) game_.cycle_font(row == 135 ? -1 : 1);
    // デフォルト after each character's R/G/B sliders (0x408b80).
    if (row >= 203 && row <= 243 && (row - 203) % 4 == 0)
        for (int r = row - 3; r < row; ++r) game_.settings().sliders.erase(r);
}

// The control under a point of the column: a slider from 6 left of its track to 6 past its end,
// 12 above and below its line (0x465200); a button inside its picture (ExeButton::hit).
ConfigScreen::Control* ConfigScreen::control_at(double px, double py) {
    for (auto& c : controls_) {
        bool hit = c.kind == Kind::Slider
                       ? px >= c.x() - 6 && px < c.x() + c.width() + 6 && py >= c.y() - 12 && py < c.y() + 12
                       : c.button.hit(game_, c.x(), c.y(), px, py);
        if (hit) return &c;
    }
    return nullptr;
}

int ConfigScreen::slider_steps(const Control& c) const {
    int m = config_rows::slider_max(c.row);
    return static_cast<int>(std::lround(std::clamp(slider_value(c.row), 0.0, 1.0) * m));
}

// Once a frame, as the menu's buttons and sliders do (0x459110).
void ConfigScreen::step_controls() {
    int64_t now = game_.now() * 60 / 1000;
    if (frame_ < 0) frame_ = now;
    for (; frame_ < now; ++frame_) {
        for (auto& c : controls_) c.button.step();
        for (auto& t : tabs_) t.step();
    }
}

// The pointer entering a control (0x42d982): it takes the hover (+0x15c, the old one lets go),
// SystemSE_Cursor plays and its help shows.
void ConfigScreen::hover(ExeButton* b) {
    if (b == hovered_) return;
    if (hovered_) hovered_->hovered = false;
    hovered_ = b;
    if (!b) return;
    b->hovered = true;
    game_.play_system_se(0);
}

// The tab bar (CTabBar 0x484510, column 202) at (30 × c - 30, 535); its buttons at their X on it.
int ConfigScreen::tab_at(double x, double y) {
    double tab_x = 30 * slide() - 30;
    for (int k = 0; k < 5; ++k) {
        Json d = game_.button_def(44 + k);
        if (!d.is_null() && tabs_[k].hit(game_, tab_x + d["X"].as_double(), TabY, x, y)) return k;
    }
    return -1;
}

// Key names as まじこい.exe's table 0x57a8a0 displays them (full-width letters, digits, F-keys).
static std::string key_label(const std::string& key) {
    if (key.empty()) return "";
    if (key.size() == 1 && key[0] >= 'A' && key[0] <= 'Z') {
        char32_t ch = 0xFF21 + (key[0] - 'A');
        return utf32_to_utf8(std::u32string(1, ch));
    }
    if (key.size() == 2 && key[0] == 'D' && key[1] >= '0' && key[1] <= '9') {
        char32_t ch = 0xFF10 + (key[1] - '0');
        return utf32_to_utf8(std::u32string(1, ch));
    }
    if (key.size() >= 2 && key[0] == 'F' && std::isdigit(static_cast<unsigned char>(key[1]))) {
        std::u32string u(1, 0xFF26);
        for (size_t i = 1; i < key.size(); ++i)
            u.push_back(std::isdigit(static_cast<unsigned char>(key[i])) ? 0xFF10 + (key[i] - '0') : static_cast<char32_t>(key[i]));
        return utf32_to_utf8(u);
    }
    if (key.rfind("NumPad", 0) == 0 && key.size() == 7 && key[6] >= '0' && key[6] <= '9') {
        char32_t ch = 0xFF10 + (key[6] - '0');
        return utf32_to_utf8(std::u32string(1, ch)) + "（テンキー）";
    }
    if (key == "OemMinus") return "－";
    if (key == "OemPlus") return "＝";
    if (key == "OemOpenBrackets") return "［";
    if (key == "OemCloseBrackets") return "］";
    if (key == "OemSemicolon") return "；";
    if (key == "OemComma") return "，";
    if (key == "OemPeriod") return "．";
    if (key == "OemQuestion") return "／";
    if (key == "OemBackslash" || key == "OemPipe") return "バックスラッシュ";
    if (key == "Return" || key == "Enter") return "Enter";
    if (key == "Escape") return "Esc";
    return key;
}

// CConfigString rows 1..27 (ctor 0x45b6e0, refresh 0x45bb90, draw 0x45ba90): type 0x800 → size
// group 11 (System.dat columns 468-471: 14 × 17, spacing 0, gap 0), centred on each row's (x, y)
// in ConfigString.dat (page 1 added to rows 0, 1 and 17+, page 3 to rows 2-16; 0x407d96-0x407f46).
void ConfigScreen::draw_config_strings(DrawList& list, double left, double top, double c_open) {
    const Settings& s = game_.settings();
    const GameProfile& prof = game_.profile();
    int cw = prof.number(468, 14), ch = prof.number(469, 17), sp = prof.number(470, 0), gap = prof.number(471, 0);
    double msg_top = page_top(1), key_top = page_top(3);
    for (size_t row = 1; row < config_strings_.size(); ++row) {
        if (config_strings_[row].size() < 2 || config_strings_[row][0] < 0) continue;
        double cx = left + config_strings_[row][0];
        double cy = top + config_strings_[row][1] + (row >= 2 && row <= 16 ? key_top : msg_top);
        std::string text;
        uint32_t rgb = 0xFFFFFFu;
        if (row == 1) {
            text = s.font.empty() ? prof.text(13, "ＭＳ ゴシック") : s.font;
        } else if (row >= 2 && row <= 5) {
            int btn = 159 + static_cast<int>(row); // Button.dat 161-164 (A-D)
            text = capturing_ == btn ? "キーを押してください" : key_label(s.key(btn));
        } else if (row >= 6 && row <= 9) {
            // 0x45bc78: [0x632884 + i] + 1. The init sets [0x632884 + i] = i (0x4082c0); only a
            // pad button pressed on the row changes it (0x428c53), and the player has no pad.
            text = "BUTTON" + std::to_string(row - 5);
        } else if (row >= 10 && row <= 16) {
            int btn = 159 + static_cast<int>(row); // Button.dat 169-175 (shortcuts)
            text = capturing_ == btn ? "キーを押してください" : key_label(s.key(btn));
        } else {
            int idx = static_cast<int>(row) - 17;
            if (idx < 0 || idx >= static_cast<int>(font_colors_.size())) continue;
            text = font_colors_[idx].name;
            rgb = font_color_rgb(idx);
        }
        if (text.empty()) continue;
        TextStyle st;
        st.char_width = cw + sp;
        st.font_size = ch;
        st.row_pitch = ch + gap;
        st.max_row_width = W;
        st.top = st.bottom = 0xFF000000u | rgb;
        st.gradient = false;
        int bytes = 0;
        for (char32_t u : utf8_to_utf32(text)) bytes += u < 0x80 || (u >= 0xFF61 && u <= 0xFF9F) ? 1 : 2;
        double tw = ((cw + sp) * bytes) / 2.0; // 0x45be21
        // Full opacity here: ConfigScreen::draw scales every text by the slide once (0x45ba90:
        // alpha = 256 + x · 256 / 48 with x = -48 + 48 · c_open, i.e. 256 · c_open).
        (void)tw; // the earlier cell-width estimate (0x45be21 is only the texture's width)
        // Centred on its ink box by the frontend (DrawInkCentre; CConfigString 0x45bf17-0x45bf71).
        draw_text(list, text, st, cx, cy, 1.0, DrawInkCentre);
    }
}

void ConfigScreen::draw(DrawList& list) {
    Settings& s = game_.settings();
    const GameProfile& prof = game_.profile();
    double c_open = slide();
    step_controls();
    int a = static_cast<int>(256 * c_open); // the menu's alpha (CConfigMenu +0x90)

    // The column (0x45aae0): the four pages one below the other, clipped to y 35-535, at x -48 + 48
    // × the counter and its alpha.
    size_t first = list.items.size();
    double top = PageTop - scroll_, left = -48 + 48 * c_open;
    for (int page = 0; page < 4; ++page)
        game_.draw_frame(list, game_.interface_frame(prof.number(233 + page, 68 + page)), left, top + page_top(page), c_open);
    for (size_t ci = 0; ci < controls_.size(); ++ci) {
        const auto& c = controls_[ci];
        double x = left + c.x(), y = top + c.y();
        switch (c.kind) {
        case Kind::Slider: {
            // CSlider (0x464ec0): the knob (column 3) at the track's x + value × width / maximum;
            // shown, drawn and then added in the glow colour, else at the menu's alpha. When grabbed
            // by keyboard (0x465019), draws Button.dat cols 4 / 5 at kx ∓ (24 + pulse 0..16).
            int m = config_rows::slider_max(c.row);
            double kx = x + (m > 0 ? slider_steps(c) * static_cast<int>(c.width()) / m : 0);
            if (a < 256) {
                game_.draw_frame(list, c.on(), kx, y, a / 256.0);
            } else {
                game_.draw_frame(list, c.on(), kx, y);
                uint32_t glow = glow_colour(prof, c.button.hover_value(), c.button.pulse);
                if (glow) game_.draw_frame_blit(list, c.on(), kx, y, 0x2000, glow);
                if (grabbed_ && static_cast<int>(ci) == focus_) {
                    double d = 24 + counter_cos(c.button.pulse, 64, 0, 16);
                    double alpha = c.button.hover_value() / 256.0;
                    if (c.off() >= 0) game_.draw_frame(list, c.off(), kx - d, y, alpha);
                    if (c.extra() >= 0) game_.draw_frame(list, c.extra(), kx + d, y, alpha);
                }
            }
            break;
        }
        case Kind::Radio: c.button.draw(game_, list, x, y, s.option(c.group) == c.index, a); break;
        case Kind::Check: c.button.draw(game_, list, x, y, s.option(c.row) != 0, a); break;
        case Kind::Button: c.button.draw(game_, list, x, y, true, a); break;
        case Kind::Key:
            c.button.draw(game_, list, x, y, true, a);
            break;
        }
    }
    draw_config_strings(list, left, top, c_open);
    int64_t now_frame = game_.now() * 60 / 1000;
    step_sample(now_frame);
    if (!config_strings_.empty() && config_strings_[0].size() >= 2 && config_strings_[0][0] >= 0)
        draw_sample(list, left + config_strings_[0][0], top + page_top(1) + config_strings_[0][1], now_frame);
    else
        draw_sample(list, left + 40, top + page_top(1) + 219, now_frame);
    for (size_t i = first; i < list.items.size(); ++i) {
        if (list.items[i].kind == static_cast<int32_t>(DrawKind::Text)) list.items[i].opacity *= static_cast<float>(c_open);
        list.items[i].clip_x = 0;
        list.items[i].clip_y = static_cast<float>(PageTop);
        list.items[i].clip_w = static_cast<float>(W); // the device clip (0, 35)-(800, 535) at 0x45ab35
        list.items[i].clip_h = static_cast<float>(PageBottom - PageTop);
    }

    // The scroll bar (made for the column at 0x43973e).
    bar_.draw(list, c_open, game_.now() * 60 / 1000 - opened_frame_);

    // The tab bar (CTabBar 0x484510, column 202) at (30 × c - 30, 535) with rows 44-48 on it: the
    // pages' tabs and デフォルトに戻す; the system bar; the title bar (column 237 + 2) at
    // (0, 35 × c - 35).
    double tab_x = 30 * c_open - 30;
    game_.draw_frame(list, game_.interface_frame(prof.number(202, 38)), tab_x, TabY, c_open);
    for (int row = 44; row <= 48; ++row) {
        Json d = game_.button_def(row);
        if (!d.is_null()) tabs_[row - 44].draw(game_, list, tab_x + d["X"].as_double(), TabY, true, a);
    }
    game_.draw_bar(list, game_.system_bar_x(), 54, Game::system_buttons(), system_hover_);
    game_.draw_frame(list, game_.interface_frame(prof.number(239, 74)), 0, 35 * c_open - 35, c_open);
}

void ConfigScreen::pointer(int type, double x, double y, int button) {
    if (closing_ >= 0) return;
    double py = y - PageTop + scroll_; // page coordinates
    // A control of the column takes the pointer between y column 42 and 600 - column 42 - 35
    // (0x459a6e, 0x465244).
    double edge = game_.profile().number(42, 30);
    bool in_page = y >= edge && y < H - edge - 35 && x >= 0 && x < W;
    if (type == 2) {
        dragging_ = nullptr;
        bar_.release();
        return;
    }
    if (type == 0) {
        if (dragging_) {
            drag_slider(*dragging_, x);
            return;
        }
        if (bar_.drag(y)) return;
        system_hover_ = game_.bar_button_at(x, y, game_.system_bar_x(), Game::system_buttons());
        std::string help;
        Control* over = in_page ? control_at(x, py) : nullptr;
        int tab = over ? -1 : tab_at(x, y);
        if (over) {
            int idx = static_cast<int>(over - controls_.data());
            if (grabbed_ && idx != focus_) grabbed_ = false;
            focus_ = idx;
        } else if (grabbed_ && tab >= 0) {
            grabbed_ = false;
        }
        hover(over ? &over->button : tab >= 0 ? &tabs_[tab] : nullptr);
        if (over) {
            help = over->help();
        } else if (tab >= 0) {
            help = game_.button_def(44 + tab)["Help"].as_string();
        } else if (system_hover_ >= 0) {
            help = game_.button_def(Game::system_buttons()[system_hover_].help_row)["Help"].as_string();
        } else {
            help = bar_.help(x, y, slide());
        }
        game_.show_help(help, x, y);
        return;
    }

    if (button == 1) {
        close_config();
        return;
    }
    if (button != 0) return;

    if (Control* c = in_page ? control_at(x, py) : nullptr) {
        capturing_ = -1;
        grabbed_ = false;
        focus_ = static_cast<int>(c - controls_.data());
        Settings& s = game_.settings();
        // Gamepad buttons (rows 165-168, 0x42bbae): with no gamepad connected, refuse (SE 3) and
        // show 「ジョイパッドが無効になっています」 in the warning colour.
        if (c->kind == Kind::Key && c->row >= 165 && c->row <= 168) {
            game_.info("ジョイパッドが無効になっています", false, true);
            game_.play_system_se(3);
            return;
        }
        // Every row's handler leaves the button switch through 0x42bd3c, which plays the system
        // sound [esp + 0x14]: 1 (SystemSE_Select) unless the handler set 3 (refused).
        game_.play_system_se(1);
        switch (c->kind) {
        case Kind::Slider:
            dragging_ = c;
            drag_slider(*c, x);
            break;
        case Kind::Radio:
            s.options[c->group] = c->index;
            game_.apply_settings();
            break;
        case Kind::Check: s.options[c->row] = s.option(c->row) != 0 ? 0 : 1; break;
        case Kind::Button: press_button(c->row); break;
        case Kind::Key: capturing_ = c->row; break;
        }
        return;
    }

    // The tabs and デフォルトに戻す.
    if (int tab = tab_at(x, y); tab >= 0) {
        game_.play_system_se(1); // 0x42bd3c
        if (tab == 4) { // after confirmation 4 (0x42ac6b)
            Game& game = game_;
            game_.confirm(4, [&game] {
                game.settings().reset_to_defaults();
                game.apply_settings();
            });
        } else {
            scroll_to(page_top(tab)); // a tab scrolls the column to its page
        }
        return;
    }

    int b = game_.bar_button_at(x, y, game_.system_bar_x(), Game::system_buttons());
    if (b >= 0) {
        auto action = Game::system_buttons()[b].action;
        Game& game = game_;
        close_config(); // destroys this screen
        if (action != Game::BarAction::CloseMenu) game.run_bar_action(action);
        return;
    }

    bar_.press(x, y, slide());
}

bool ConfigScreen::key(const std::string& name) {
    if (capturing_ >= 0) {
        Settings& s = game_.settings();
        if (name == "Back" || name == "Delete") s.keys.erase(capturing_);
        else if (name != "Escape") s.keys[capturing_] = name;
        capturing_ = -1;
        return true;
    }
    if (grabbed_ && focus_ >= 0 && focus_ < static_cast<int>(controls_.size())) {
        const Control& c = controls_[focus_];
        if (name == "Left" || name == "Right") {
            int m = config_rows::slider_max(c.row);
            if (m > 0) {
                int v = std::clamp(slider_steps(c) + (name == "Right" ? 1 : -1), 0, m);
                set_slider(c.row, v / static_cast<double>(m));
                game_.play_system_se(0);
            }
            return true;
        }
        if (name == "Return" || name == "Enter" || name == "Space" || name == "Escape") {
            grabbed_ = false;
            game_.play_system_se(name == "Escape" ? 2 : 1);
            return true;
        }
        return false;
    }
    if (name == "Up" || name == "Down") {
        if (controls_.empty()) return false;
        int n = static_cast<int>(controls_.size());
        focus_ = focus_ < 0 ? 0 : (focus_ + (name == "Down" ? 1 : -1) + n) % n;
        Control& c = controls_[focus_];
        hover(&c.button);
        if (c.y() < scroll_ + 20) scroll_to(std::max(0.0, c.y() - 40));
        else if (c.y() > scroll_ + (PageBottom - PageTop) - 20) scroll_to(c.y() - (PageBottom - PageTop) + 40);
        return true;
    }
    if ((name == "Return" || name == "Enter" || name == "Space") && focus_ >= 0 && focus_ < static_cast<int>(controls_.size())) {
        Control& c = controls_[focus_];
        if (c.kind == Kind::Slider) {
            grabbed_ = true;
            hover(&c.button);
            game_.play_system_se(1);
            return true;
        }
        if (c.kind == Kind::Key && c.row >= 165 && c.row <= 168) {
            game_.info("ジョイパッドが無効になっています", false, true);
            game_.play_system_se(3);
            return true;
        }
        game_.play_system_se(1);
        Settings& s = game_.settings();
        switch (c.kind) {
        case Kind::Radio: s.options[c.group] = c.index; game_.apply_settings(); break;
        case Kind::Check: s.options[c.row] = s.option(c.row) != 0 ? 0 : 1; break;
        case Kind::Button: press_button(c.row); break;
        case Kind::Key: capturing_ = c.row; break;
        case Kind::Slider: break;
        }
        return true;
    }
    if (name == "Escape") {
        close_config();
        return true;
    }
    return false;
}

} // namespace

// --- The confirmation window (CCheckWindow, ctor 0x459c60; docs/engine-notes.md "Confirmation window") ---

class ConfirmWindow {
public:
    ConfirmWindow(Game& game, int type, std::function<void()> yes, std::function<void()> no, bool in_list = true)
        : game_(game), type_(type), in_list_(in_list), yes_(std::move(yes)), no_(std::move(no)) {
        for (int k = 0; k < 3; ++k) buttons_[k] = ExeButton::of(game_.button_def(65 + k));
        fade_.start();
    }

    // The 1/60 s frame (0x45a090): fading in (state 3), shown (2), fading out (6) and then gone.
    void step() {
        if (state_ == 2) {
            for (auto& b : buttons_) b.step();
        } else if (state_ == 3 || state_ == 6) {
            fade_.step();
            for (auto& b : buttons_) b.step();
            if (fade_.done()) state_ = state_ == 3 ? 2 : 0;
        }
        alpha_ = state_ == 6 || state_ == 0 ? 256 + (-256 * fade_.t) / fade_.total : 256 * fade_.t / fade_.total;
    }
    bool gone() const { return state_ == 0; }
    void finish() {
        if (answer_ ? yes_ : no_) (answer_ ? yes_ : no_)();
    }

    // The window (System.dat column 154 + type: animations 9-17) at (column 163, column 164) at its
    // alpha (0x45a420); its buttons はい / いいえ / the "do not ask" check (Button.dat 65-67) on it.
    // For Parfait (CheckWindow1..4.bmp + YesNoButton.ani + CheckButton.ani) and Aozora
    // (CheckWindow01..06.png + CheckWindowButton.ani), uses their native centered layouts.
    void draw(DrawList& list) {
        const GameProfile& p = game_.profile();
        double a = std::min(alpha_, 256) / 256.0;
        if (p.generation == Generation::Parfait) {
            double x = 252.0, y = 228.0; // 296x144 centered in 800x600
            if (alpha_ > 0) game_.draw_frame(list, game_.interface_frame(p.number(154 + type_, 9 + type_)), x, y, a);
            if (hovered_ == 0) game_.draw_spm(list, "YesNoButton.ani", 0, x + 45, y + 65, a, 0x2000, 0x404040u);
            if (hovered_ == 1) game_.draw_spm(list, "YesNoButton.ani", 1, x + 150, y + 65, a, 0x2000, 0x404040u);
            if (!asks()) game_.draw_spm(list, "CheckButton.ani", 1, x + 55, y + 95, a);
            else if (hovered_ == 2) game_.draw_spm(list, "CheckButton.ani", 0, x + 55, y + 95, a, 0x2000, 0x404040u);
            return;
        }
        if (p.generation == Generation::Aozora) {
            double x = 180.0, y = 240.0; // 440x120 centered in 800x600
            if (alpha_ > 0) game_.draw_frame(list, game_.interface_frame(p.number(154 + type_, 9 + type_)), x, y, a);
            game_.draw_spm(list, "CheckWindowButton.ani", 0, x + 112, y + 72, a, hovered_ == 0 ? 0x2000 : 0, hovered_ == 0 ? 0x404040u : 0);
            game_.draw_spm(list, "CheckWindowButton.ani", 1, x + 328, y + 72, a, hovered_ == 1 ? 0x2000 : 0, hovered_ == 1 ? 0x404040u : 0);
            game_.draw_spm(list, "CheckWindowButton.ani", !asks() ? 2 : 3, x + 90, y + 104, a);
            return;
        }
        double x = p.number(163, 185), y = p.number(164, 245);
        if (alpha_ > 0) game_.draw_frame(list, game_.interface_frame(p.number(154 + type_, 9 + type_)), x, y, a);
        for (int k = 0; k < 3; ++k) {
            Json d = game_.button_def(65 + k);
            if (!d.is_null()) buttons_[k].draw(game_, list, x + d["X"].as_double(), y + d["Y"].as_double(), k != 2 || !asks(), alpha_);
        }
    }

    void pointer(int type, double px, double py, int button) {
        if (state_ != 2) return;
        if (type == 0) { // the first of rows 65-67 under the pointer takes the hover (0x45a226)
            int hit = button_at(px, py);
            if (hit == hovered_) return;
            if (hovered_ >= 0) buttons_[hovered_].hovered = false;
            hovered_ = hit;
            if (hit >= 0) {
                buttons_[hit].hovered = true;
                game_.play_system_se(0);
            }
            return;
        }
        if (type != 1) return;
        if (button == 1) { // a right click is no (0x45a301)
            game_.play_system_se(2);
            close(false);
            return;
        }
        if (button != 0) return;
        int hit = button_at(px, py);
        if (hit != hovered_) {
            if (hovered_ >= 0) buttons_[hovered_].hovered = false;
            hovered_ = hit;
            if (hit >= 0) buttons_[hit].hovered = true;
        }
        if (hovered_ < 0) return;
        game_.play_system_se(1); // 0x45a17c
        if (hovered_ == 0) close(true);
        else if (hovered_ == 1) close(false);
        else set_asks(!asks());   // the check flips its setting at once (0x45a19f)
    }

    // Whether the setting of this type asks (the variable the ctor gives row 67: Button.dat rows
    // 96-117 in ON / OFF pairs, ON first; 0x459cce).
    // Types 0 / 1 (save / load) take rows 96 / 98 only inside the save list (game mode 0x40) and
    // 100 / 102 elsewhere, e.g. the save bar in play (0x459c60).
    static int setting_row(int type, bool in_list = true) {
        static const int rows[] = {96, 98, 104, 106, 108, 110, 112, 114, 116};
        if (!in_list && (type == 0 || type == 1)) return type == 0 ? 100 : 102;
        return type >= 0 && type < 9 ? rows[type] : 96;
    }
    static bool asks(Game& game, int type, bool in_list = true) { return game.settings().option(setting_row(type, in_list)) == 0; }

private:
    bool asks() const { return asks(game_, type_, in_list_); }
    void set_asks(bool on) {
        game_.settings().options[setting_row(type_, in_list_)] = on ? 0 : 1;
        game_.save_settings();
    }
    int button_at(double px, double py) {
        const GameProfile& p = game_.profile();
        if (p.generation == Generation::Parfait) {
            double x = 252.0, y = 228.0;
            if (px >= x + 45 && px < x + 141 && py >= y + 65 && py < y + 87) return 0;
            if (px >= x + 150 && px < x + 245 && py >= y + 65 && py < y + 87) return 1;
            if (px >= x + 50 && px < x + 245 && py >= y + 92 && py < y + 118) return 2;
            return -1;
        }
        if (p.generation == Generation::Aozora) {
            double x = 180.0, y = 240.0;
            if (px >= x + 5 && px < x + 219 && py >= y + 50 && py < y + 95) return 0;
            if (px >= x + 221 && px < x + 435 && py >= y + 50 && py < y + 95) return 1;
            if (px >= x + 70 && px < x + 370 && py >= y + 94 && py < y + 118) return 2;
            return -1;
        }
        double x = p.number(163, 185), y = p.number(164, 245);
        for (int k = 0; k < 3; ++k) {
            Json d = game_.button_def(65 + k);
            if (!d.is_null() && buttons_[k].hit(game_, x + d["X"].as_double(), y + d["Y"].as_double(), px, py)) return k;
        }
        return -1;
    }
    // 0x45a460: the fade starts again, 256 → 0; the answer is acted on once the window is gone
    // (0x4268c0 waits for [0x64a4c0] to be empty).
    void close(bool yes) {
        answer_ = yes;
        state_ = 6;
        fade_.start();
        if (hovered_ >= 0) buttons_[hovered_].hovered = false;
        hovered_ = -1;
    }

    Game& game_;
    int type_;
    bool in_list_ = true;
    std::function<void()> yes_, no_;
    ExeButton buttons_[3];
    Mode2Counter fade_;
    int state_ = 3, alpha_ = 0, hovered_ = -1;
    bool answer_ = false;
};

void ConfirmWindowDeleter::operator()(ConfirmWindow* w) const { delete w; }

// A confirmation (types: 0 save, 1 load, 2 move a save, 3 delete one, 4 the defaults, 5 / 6 the
// previous / next choice, 7 to the title, 8 quit). With its setting off the action runs at once
// (0x459df4: the window goes before showing, answering yes).
void Game::confirm(int type, std::function<void()> yes, std::function<void()> no, bool in_list) {
    if (!ConfirmWindow::asks(*this, type, in_list)) {
        if (yes) yes();
        return;
    }
    hide_help();
    confirm_.reset(new ConfirmWindow(*this, type, std::move(yes), std::move(no), in_list));
}

void Game::step_confirm() {
    if (!confirm_) return;
    confirm_->step();
    if (confirm_->gone()) {
        std::unique_ptr<ConfirmWindow, ConfirmWindowDeleter> w = std::move(confirm_);
        w->finish();
    }
}

void Game::draw_confirm(DrawList& list) {
    if (confirm_) confirm_->draw(list);
}

void Game::confirm_pointer(int type, double x, double y, int button) {
    if (confirm_) confirm_->pointer(type, x, y, button);
}


std::unique_ptr<GameScreen> make_save_screen(Game& game, bool save) { return std::make_unique<SaveScreen>(game, save); }
std::unique_ptr<GameScreen> make_save_dock(Game& game) { return std::make_unique<SaveScreen>(game, true); }
int extras_next_listed(int mode) {
    if (extras::g_list_mode != mode || extras::g_list_pos < 0 || extras::g_list_pos + 1 >= static_cast<int>(extras::g_list.size())) {
        extras::g_list_pos = -1;
        return -1;
    }
    return extras::g_list[++extras::g_list_pos];
}

// =============================================================================
// Parfait ~Chocolat Second Brew~ Re-order (2005) — Authentic CTitle (0x428490)
// =============================================================================
// Reconstructed from Parfait.exe:
//   - TitleBG01.bmp / TitleBG02.bmp (1520x600): smooth 720 px horizontal pan (0x2d0) + crossfade
//   - TitleSnow.ani (16x16): gentle snow particles drifting down-left (CTitle_Sub_00429640)
//   - TitleLine01..08.bmp + -msk.fil: exact 8-piece 800x600 ornate café border (CTitle_InitLine_004297d0)
//   - TitleLogo.bmp + -msk.fil at (122, -4) (0x7a, -4) & Copyright.bmp centered at bottom (CTitle_Sub_00429af0)
//   - TitleMenu.ani (8 plaques 160x32 at x=400, y=320+i*34): START, LOAD, Parfait au Chocolat,
//     CG MODE, MUSIC MODE, REPLAY MODE, CONFIG, EXIT (or 7 plaques on non-Reorder)
//   - TitleSubMenu.ani (4 plaques 240x32): 第1章『curio』, 第2章『famille』, 第3章『つまんない恋』, 戻る
//   - TitlePac.bmp + -msk.fil (531x44): Re-order advisory note shown for Parfait au Chocolat
class ParfaitTitleScreen : public GameScreen {
public:
    explicit ParfaitTitleScreen(Game& game) : GameScreen(game) {
        if (const SpmFile* tm = game_.engine().load_spm("TitleMenu.ani"))
            menu_count_ = std::min<int>(8, static_cast<int>(tm->frames.size()));
        if (menu_count_ <= 0) menu_count_ = 8;
        has_reorder_ = menu_count_ >= 8 && game_.engine().load_spm("TitleSubMenu.ani") != nullptr;
        has_bg2_ = game_.engine().find("TitleBG02.bmp", {"System"}).valid();
        has_snow_ = game_.engine().load_spm("TitleSnow.ani") != nullptr;

        // Seed gentle snow particles (matching CTitle_Sub_00429640 velocities: dx=-v/4, dy=v*2 in 1/256 px)
        uint32_t seed = 0x50415246u;
        auto rng = [&]() -> uint32_t { seed = seed * 1103515245u + 12345u; return (seed >> 16) & 0x7fffu; };
        for (auto& s : snow_) {
            s.x = static_cast<double>(rng() % 800);
            s.y = static_cast<double>(rng() % 600);
            int speed = static_cast<int>(rng() % 0xc0) + 0x40;
            s.vx = -(speed / 4) / 256.0;
            s.vy = (speed * 2) / 256.0;
            s.alpha = 0.55 + (rng() % 45) / 100.0;
        }

        // Parfait.exe CTitle_Init_00428490 line 693: DAT_00e99bd8 = 5; play Title BGM row 5 if silent.
        if (!game_.bgm_playing()) game_.play_bgm_row(5);
    }

    void draw(DrawList& list) override {
        int64_t frame = game_.now() * 60 / 1000;
        if (stepped_ < 0) stepped_ = frame;
        for (; stepped_ < frame; ++stepped_) step_one();

        double intro = std::clamp(intro_t_ / 24.0, 0.0, 1.0);
        // 1. Panoramic scrolling background (1520x600 -> 720 px horizontal pan, smooth cosine ping-pong)
        double phase = bg_tick_ / 720.0;
        double pan = 360.0 * (1.0 - std::cos(phase * 3.141592653589793));
        game_.draw_asset_cropped(list, "TitleBG01.bmp", pan, 0, W, H, 0, 0, 1.0);
        if (has_bg2_) {
            double cycle = std::fmod(bg_tick_ / 1440.0, 2.0);
            double blend = cycle < 1.0 ? std::clamp((cycle - 0.75) * 4.0, 0.0, 1.0)
                                       : std::clamp((1.75 - cycle) * 4.0, 0.0, 1.0);
            if (blend > 0.005)
                game_.draw_asset_cropped(list, "TitleBG02.bmp", pan, 0, W, H, 0, 0, blend);
        }

        // 2. Drifting snow particles (TitleSnow.ani)
        if (has_snow_) {
            for (const auto& s : snow_)
                game_.draw_spm(list, "TitleSnow.ani", 0, s.x, s.y, s.alpha * intro);
        }

        // 3. Ornate 8-piece 800x600 café frame (exact coords from CTitle_InitLine_004297d0)
        static const struct { const char* bmp; const char* msk; double x; double y; } kLines[8] = {
            {"TitleLine01.bmp", "TitleLine01-msk.fil", 160, 0},
            {"TitleLine02.bmp", "TitleLine02-msk.fil", 160, 560},
            {"TitleLine03.bmp", "TitleLine03-msk.fil", 0, 160},
            {"TitleLine04.bmp", "TitleLine04-msk.fil", 760, 160},
            {"TitleLine05.bmp", "TitleLine05-msk.fil", 0, 0},
            {"TitleLine06.bmp", "TitleLine06-msk.fil", 640, 0},
            {"TitleLine07.bmp", "TitleLine07-msk.fil", 0, 440},
            {"TitleLine08.bmp", "TitleLine08-msk.fil", 640, 440},
        };
        for (const auto& ln : kLines)
            game_.draw_asset(list, ln.bmp, ln.msk, ln.x, ln.y, intro);

        // 4. TitleLogo.bmp at (122, -4) (0x7a, -4) & Copyright.bmp centered at bottom (0x252 - h)
        game_.draw_asset(list, "TitleLogo.bmp", "TitleLogo-msk.fil", 122.0, -4.0, intro);
        {
            AssetRef cr = game_.engine().find("Copyright.bmp", {"System"});
            int cw = 238, ch = 18;
            if (cr.valid()) game_.engine().size_of(cr, cw, ch);
            double cx = (W - cw) * 0.5;
            double cy = 594.0 - ch;
            game_.draw_asset(list, "Copyright.bmp", "", cx + 2.0, cy + 2.0, intro * 0.88, 0x200, 0, true);
            game_.draw_asset(list, "Copyright.bmp", "", cx, cy, intro * 0.88, 0x100, 0, true);
        }

        // 5. Menu plaques: main TitleMenu.ani OR Parfait au Chocolat TitleSubMenu.ani
        double menu_a = intro * std::clamp(menu_fade_ / 12.0, 0.0, 1.0);
        double pulse = 0.5 + 0.5 * std::sin(bg_tick_ * 0.14);
        uint32_t glow_col = (static_cast<uint32_t>(48 + 44 * pulse) << 16)
                          | (static_cast<uint32_t>(44 + 40 * pulse) << 8)
                          | static_cast<uint32_t>(32 + 28 * pulse);

        if (!in_submenu_) {
            for (int i = 0; i < menu_count_; ++i) {
                double by = 320.0 + i * 34.0;
                double bx = 400.0;
                bool hot = (i == hovered_);
                game_.draw_spm(list, "TitleMenu.ani", i, bx, by, menu_a * (hot ? 1.0 : 0.92));
                if (hot)
                    game_.draw_spm(list, "TitleMenu.ani", i, bx, by, menu_a, 0x2000, glow_col);
            }
            if (has_reorder_ && hovered_ == 2) {
                // Show subtle Re-order advisory banner on right/bottom when hovering Parfait au Chocolat
                game_.draw_asset(list, "TitlePac.bmp", "TitlePac-msk.fil", (W - 531.0) * 0.5, 520.0, menu_a * 0.92);
            }
        } else {
            for (int i = 0; i < 4; ++i) {
                double by = 352.0 + i * 38.0;
                double bx = 400.0;
                bool hot = (i == hovered_);
                game_.draw_spm(list, "TitleSubMenu.ani", i, bx, by, menu_a * (hot ? 1.0 : 0.92));
                if (hot)
                    game_.draw_spm(list, "TitleSubMenu.ani", i, bx, by, menu_a, 0x2000, glow_col);
            }
            game_.draw_asset(list, "TitlePac.bmp", "TitlePac-msk.fil", (W - 531.0) * 0.5, 512.0, menu_a);
        }
    }

    void pointer(int type, double x, double y, int button) override {
        if (type == 0) {
            int hit = hit_at(x, y);
            if (hit != hovered_) {
                hovered_ = hit;
                if (hit >= 0) game_.play_system_se(0);
            }
            return;
        }
        if (type != 1) return;
        if (button == 1 && in_submenu_) {
            game_.play_system_se(2);
            in_submenu_ = false;
            hovered_ = 2;
            menu_fade_ = 0;
            return;
        }
        if (button != 0) return;
        int hit = hit_at(x, y);
        if (hit >= 0) {
            hovered_ = hit;
            activate(hit);
        }
    }

    bool key(const std::string& name) override {
        int count = in_submenu_ ? 4 : menu_count_;
        if (name == "Up") {
            hovered_ = hovered_ <= 0 ? count - 1 : hovered_ - 1;
            game_.play_system_se(0);
            return true;
        }
        if (name == "Down") {
            hovered_ = (hovered_ + 1) % count;
            game_.play_system_se(0);
            return true;
        }
        if (name == "Escape" || name == "Back") {
            if (in_submenu_) {
                game_.play_system_se(2);
                in_submenu_ = false;
                hovered_ = 2;
                menu_fade_ = 0;
            }
            return true;
        }
        if (name == "Return" || name == "Enter" || name == "Space") {
            if (hovered_ < 0) hovered_ = 0;
            activate(hovered_);
            return true;
        }
        return false;
    }

private:
    struct Snow { double x, y, vx, vy, alpha; };

    void step_one() {
        if (intro_t_ < 24) ++intro_t_;
        if (menu_fade_ < 12) ++menu_fade_;
        bg_tick_ += 0.35;
        for (auto& s : snow_) {
            s.x += s.vx;
            s.y += s.vy;
            if (s.y > H + 12.0) { s.y = -12.0; s.x = std::fmod(s.x + 860.0, 860.0); }
            if (s.x < -12.0) s.x += 824.0;
        }
    }

    int hit_at(double px, double py) const {
        if (!in_submenu_) {
            for (int i = 0; i < menu_count_; ++i) {
                double by = 320.0 + i * 34.0;
                if (px >= 320.0 && px < 480.0 && py >= by - 16.0 && py < by + 16.0) return i;
            }
        } else {
            for (int i = 0; i < 4; ++i) {
                double by = 352.0 + i * 38.0;
                if (px >= 280.0 && px < 520.0 && py >= by - 16.0 && py < by + 16.0) return i;
            }
        }
        return -1;
    }

    void activate(int idx) {
        if (in_submenu_) {
            if (idx == 3) {
                game_.play_system_se(2);
                in_submenu_ = false;
                hovered_ = 2;
                menu_fade_ = 0;
                return;
            }
            game_.play_system_se(6); // SystemSE_Start
            static const char* const kBins[3] = {"reorder1.bin", "reorder2.bin", "reorder3.bin"};
            game_.start_parfait_scenario(kBins[std::clamp(idx, 0, 2)]);
            return;
        }

        // Map main menu index (8-item Re-order vs 7-item original Parfait)
        int logical = idx;
        if (!has_reorder_ && idx >= 2) logical = idx + 1;

        auto back_to_title = [g = &game_] { g->open_parfait_title(false); };
        switch (logical) {
        case 0: // START
            game_.play_system_se(6);
            game_.start_parfait_scenario("プロローグ.bin");
            break;
        case 1: // LOAD
            game_.play_system_se(1);
            game_.open_sub_screen(static_cast<int>(builtin::OpenLoadMenu), back_to_title);
            break;
        case 2: // Parfait au Chocolat submenu
            game_.play_system_se(1);
            in_submenu_ = true;
            hovered_ = 0;
            menu_fade_ = 0;
            break;
        case 3: // CG MODE
            game_.play_system_se(1);
            game_.open_sub_screen(static_cast<int>(builtin::OpenCgMode), back_to_title);
            break;
        case 4: // MUSIC MODE
            game_.play_system_se(1);
            game_.open_sub_screen(static_cast<int>(builtin::OpenMusicMode), back_to_title);
            break;
        case 5: // REPLAY MODE
            game_.play_system_se(1);
            game_.open_sub_screen(static_cast<int>(builtin::OpenReplayMode), back_to_title);
            break;
        case 6: // CONFIG
            game_.play_system_se(1);
            game_.open_sub_screen(static_cast<int>(builtin::OpenConfig), back_to_title);
            break;
        case 7: // EXIT
            game_.play_system_se(1);
            game_.confirm(8, [g = &game_] {
                g->engine().save_global();
                Json q = Json::object();
                q["Op"] = "quit";
                g->request(q);
            });
            break;
        }
    }

    int menu_count_ = 8;
    bool has_reorder_ = false;
    bool has_bg2_ = false;
    bool has_snow_ = false;
    bool in_submenu_ = false;
    int hovered_ = -1;
    int intro_t_ = 0;
    int menu_fade_ = 12;
    int64_t stepped_ = -1;
    double bg_tick_ = 0;
    std::array<Snow, 24> snow_{};
};

// =============================================================================
// Parfait ~Chocolat Second Brew~ Re-order (2005) — Authentic CSelectMap (0x4239f0)
// =============================================================================
// Uses SelectMapTitle.ani (at 400, 100), SelectMapA.ani / SelectMapB.ani (4 isometric café/town
// dioramas), SelectMapName.ani (location plaques), and SelectMapIcon.ani markers.
class ParfaitSelectMapScreen : public GameScreen {
public:
    ParfaitSelectMapScreen(Game& game, const std::vector<Choice>& choices, bool is_map, std::function<void(int)> pick)
        : GameScreen(game), choices_(choices), is_map_(is_map), pick_(std::move(pick)) {
        has_map_art_ = is_map_ && game_.engine().load_spm("SelectMapA.ani") != nullptr;
    }

    void draw(DrawList& list) override {
        int64_t frame = game_.now() * 60 / 1000;
        if (stepped_ < 0) stepped_ = frame;
        for (; stepped_ < frame; ++stepped_) {
            if (fade_ < 12) ++fade_;
            ++tick_;
        }
        double a = fade_ / 12.0;
        game_.fill(list, 0, 0, W, H, static_cast<uint32_t>(a * 110) << 24);

        // SelectMapTitle.ani ("行き先を選んでください") at (400, 74)
        game_.draw_spm(list, "SelectMapTitle.ani", 0, 400.0, 68.0, a);

        double pulse = 0.5 + 0.5 * std::sin(tick_ * 0.14);
        uint32_t glow = (static_cast<uint32_t>(44 + 38 * pulse) << 16)
                      | (static_cast<uint32_t>(40 + 36 * pulse) << 8)
                      | static_cast<uint32_t>(26 + 24 * pulse);

        if (has_map_art_) {
            // 2x2 isometric café/town dioramas (SelectMapA.ani frames 0..3 / SelectMapB.ani frames 0..3)
            static const double kPos[4][2] = {{215, 255}, {585, 255}, {215, 455}, {585, 455}};
            const char* ani = use_map_b() ? "SelectMapB.ani" : "SelectMapA.ani";
            int name_base = use_map_b() ? 4 : 0;

            for (size_t i = 0; i < choices_.size() && i < 4; ++i) {
                double cx = kPos[i][0], cy = kPos[i][1];
                bool hot = static_cast<int>(i) == hovered_;
                int fi = static_cast<int>(i);
                game_.draw_spm(list, ani, fi, cx, cy, a * (hot ? 1.0 : 0.88));
                if (hot) game_.draw_spm(list, ani, fi, cx, cy, a, 0x2000, glow);

                // Location plaque below diorama
                game_.draw_spm(list, "SelectMapName.ani", name_base + fi, cx, cy + 56.0, a);
                if (hot) game_.draw_spm(list, "SelectMapName.ani", name_base + fi, cx, cy + 56.0, a, 0x2000, glow);

                // Event badge icon
                game_.draw_spm(list, "SelectMapIcon.ani", fi % 6, cx - 108.0, cy + 56.0, a);

                // Event title pill centered over bottom edge of plaque when available
                if (!choices_[i].text.empty()) {
                    TextStyle ts = style(15, 14);
                    ts.top = hot ? 0xFFFFFFB8u : 0xFFE8F4E0u;
                    ts.bottom = hot ? 0xFFFFE080u : 0xFFC8E0C0u;
                    double tw = text_width(utf8_to_utf32(choices_[i].text), ts);
                    game_.fill(list, cx - tw * 0.5 - 10, cy + 82.0, tw + 20, 22,
                               (static_cast<uint32_t>(a * (hot ? 210 : 165)) << 24) | 0x0A2410u);
                    draw_text(list, choices_[i].text, ts, cx - tw * 0.5, cy + 85.0, a);
                }
            }
        } else {
            // Heroine route selection using ornate SelectMenu.ani plaques
            double start_y = 300.0 - choices_.size() * 28.0;
            for (size_t i = 0; i < choices_.size(); ++i) {
                double cy = start_y + i * 56.0;
                bool hot = static_cast<int>(i) == hovered_;
                double bw = 360.0, bx = (W - bw) * 0.5;
                game_.draw_spm(list, "SelectMenu.ani", 0, bx, cy, a);
                game_.draw_frame_stretched(list, game_.interface_frame(81), bx + 20, cy, bw - 40, 40, a);
                game_.draw_spm(list, "SelectMenu.ani", 2, bx + bw - 20, cy, a);
                if (hot) {
                    game_.draw_spm(list, "SelectMenu.ani", 3, bx, cy - 5, a, 0x2000, glow);
                    game_.draw_spm(list, "SelectMenu.ani", 5, bx + bw - 30, cy - 5, a, 0x2000, glow);
                }
                TextStyle ts = style(22, 21);
                ts.top = hot ? 0xFFFFFFC0u : 0xFFFFFFFFu;
                double tw = text_width(utf8_to_utf32(choices_[i].text), ts);
                draw_text(list, choices_[i].text, ts, (W - tw) * 0.5, cy + 9.0, a);
            }
        }
    }

    void pointer(int type, double x, double y, int button) override {
        if (type == 0) {
            int hit = hit_at(x, y);
            if (hit != hovered_) {
                hovered_ = hit;
                if (hit >= 0) game_.play_system_se(0);
            }
            return;
        }
        if (type == 1 && button == 0) {
            int hit = hit_at(x, y);
            if (hit >= 0 && hit < static_cast<int>(choices_.size())) choose(hit);
        }
    }

    bool key(const std::string& name) override {
        if (choices_.empty()) return false;
        int n = static_cast<int>(choices_.size());
        if (name == "Up" || name == "Left") {
            hovered_ = hovered_ <= 0 ? n - 1 : hovered_ - 1;
            game_.play_system_se(0);
            return true;
        }
        if (name == "Down" || name == "Right") {
            hovered_ = (hovered_ + 1) % n;
            game_.play_system_se(0);
            return true;
        }
        if (name == "Return" || name == "Enter" || name == "Space") {
            choose(std::clamp(hovered_, 0, n - 1));
            return true;
        }
        return false;
    }

private:
    bool use_map_b() const {
        return !choices_.empty() && ((choices_[0].value / 4) & 1) != 0;
    }

    int hit_at(double px, double py) const {
        if (has_map_art_) {
            static const double kPos[4][2] = {{215, 255}, {585, 255}, {215, 455}, {585, 455}};
            for (size_t i = 0; i < choices_.size() && i < 4; ++i) {
                double cx = kPos[i][0], cy = kPos[i][1];
                if (px >= cx - 140 && px < cx + 140 && py >= cy - 115 && py < cy + 100) return static_cast<int>(i);
            }
        } else {
            double start_y = 300.0 - choices_.size() * 28.0;
            for (size_t i = 0; i < choices_.size(); ++i) {
                double cy = start_y + i * 56.0;
                if (px >= 220 && px < 580 && py >= cy && py < cy + 44) return static_cast<int>(i);
            }
        }
        return -1;
    }

    void choose(int idx) {
        game_.play_system_se(1);
        int val = choices_[idx].value;
        auto cb = std::move(pick_);
        close();
        if (cb) cb(val);
    }

    std::vector<Choice> choices_;
    bool is_map_ = true;
    bool has_map_art_ = false;
    std::function<void(int)> pick_;
    int hovered_ = -1;
    int fade_ = 0;
    int64_t stepped_ = -1;
    int64_t tick_ = 0;
};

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
        uint32_t panel_bg = parfait ? 0x0A2812u : 0x0D1E38u;
        uint32_t border = parfait ? 0xC8A848u : 0x38BDF8u;
        uint32_t track_bg = parfait ? 0x164420u : 0x1A3458u;
        uint32_t track_fill = parfait ? 0x48B858u : 0x38BDF8u;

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
            draw_toggle_row("カーソル自動非表示", s.option(Settings::CursorAutoHideRow) == 0, [this] {
                auto& v = game_.settings().options[Settings::CursorAutoHideRow];
                v = (v == 0) ? 1 : 0;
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

// =============================================================================
// Parfait ~Chocolat Second Brew~ Re-order (2005) — Authentic CDayEffect (0x019)
// =============================================================================
// Plays the daily eyecatch: DayEffectBG01..17.bmp + DayEffectFrame.ani (top/bottom café ribbons)
// + DayEffectStand01A..05D.ani + DayEffectName.ani + DayWindow.ani date plaque.
// Click, Enter, or Skip ends it immediately.
class ParfaitDayEffectScreen : public GameScreen {
public:
    explicit ParfaitDayEffectScreen(Game& game) : GameScreen(game) {
        const SceneState& sc = game_.engine().scene();
        int idx = std::max(1, ((sc.date_day > 0 ? sc.date_day : 1) - 1) % 17 + 1);
        snprintf(bg_file_, sizeof(bg_file_), "DayEffectBG%02d.bmp", idx);
        int heroine = (idx - 1) % 5 + 1;
        char variant = static_cast<char>('A' + ((idx - 1) % 4));
        snprintf(stand_file_, sizeof(stand_file_), "DayEffectStand%02d%c.ani", heroine, variant);
        name_frame_ = heroine - 1;
    }

    void draw(DrawList& list) override {
        int64_t frame = game_.now() * 60 / 1000;
        if (stepped_ < 0) stepped_ = frame;
        for (; stepped_ < frame; ++stepped_) ++tick_;

        constexpr int FadeIn = 20, Hold = 90, FadeOut = 20, Total = FadeIn + Hold + FadeOut;
        if (tick_ >= Total) {
            close();
            return;
        }
        double a = tick_ < FadeIn ? (tick_ / static_cast<double>(FadeIn))
                 : tick_ < FadeIn + Hold ? 1.0
                 : (Total - tick_) / static_cast<double>(FadeOut);
        double slide = tick_ < FadeIn ? (1.0 - tick_ / static_cast<double>(FadeIn)) : 0.0;

        game_.fill(list, 0, 0, W, H, static_cast<uint32_t>(a * 255) << 24);
        game_.draw_asset(list, bg_file_, "", 0, 0, a);

        // Heroine stand sliding in on the right
        if (game_.engine().load_spm(stand_file_))
            game_.draw_spm(list, stand_file_, 0, 560.0 + slide * 80.0, 46.0, a);

        // Top and bottom DayEffectFrame.ani ribbons
        if (game_.engine().load_spm("DayEffectFrame.ani")) {
            game_.draw_spm(list, "DayEffectFrame.ani", 0, 0, -35.0 * slide, a);
            game_.draw_spm(list, "DayEffectFrame.ani", 1, 0, 568.0 + 32.0 * slide, a);
        }

        // Heroine name banner
        if (game_.engine().load_spm("DayEffectName.ani"))
            game_.draw_spm(list, "DayEffectName.ani", name_frame_, 380.0 - slide * 60.0, 520.0, a);

        // Date plaque centered on left
        if (const SpmFile* dw = game_.engine().load_spm("DayWindow.ani"); dw && dw->frames.size() >= 21) {
            const SceneState& sc = game_.engine().scene();
            double dx = 72.0, dy = 240.0;
            game_.draw_spm(list, "DayWindow.ani", 0, dx, dy, a);
            if (sc.date_month > 0 || sc.date_day > 0) {
                std::vector<int> glyphs;
                auto push_num = [&](int v) {
                    if (v >= 10) glyphs.push_back(1 + ((v / 10) % 10));
                    glyphs.push_back(1 + (v % 10));
                };
                push_num(sc.date_month);
                glyphs.push_back(12); // 月
                push_num(sc.date_day);
                glyphs.push_back(13); // 日
                double cx = dx + 28.0, cy = dy + 28.0;
                for (int g : glyphs) {
                    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
                    double w = game_.spm_rect("DayWindow.ani", g, x0, y0, x1, y1) ? (x1 - x0) : 14.0;
                    game_.draw_spm(list, "DayWindow.ani", g, cx - x0, cy, a);
                    cx += w + 1.0;
                }
                int wd = 14 + ((std::clamp(sc.date_weekday, 0, 6) + 6) % 7);
                double wx0 = 0, wy0 = 0, wx1 = 0, wy1 = 0;
                game_.spm_rect("DayWindow.ani", wd, wx0, wy0, wx1, wy1);
                game_.draw_spm(list, "DayWindow.ani", wd, cx + 6.0 - wx0, cy, a);
            }
        }
    }

    void pointer(int type, double, double, int button) override {
        if (type == 1 && (button == 0 || button == 1)) close();
    }

    bool key(const std::string& name) override {
        if (name == "Return" || name == "Enter" || name == "Space" || name == "Escape") {
            close();
            return true;
        }
        return false;
    }

private:
    char bg_file_[32]{};
    char stand_file_[32]{};
    int name_frame_ = 0;
    int64_t stepped_ = -1;
    int64_t tick_ = 0;
};

std::unique_ptr<GameScreen> make_config_screen(Game& game) {
    if (game.profile().generation != Generation::Majikoi && game.button_def(68).is_null())
        return std::make_unique<LegacyConfigScreen>(game);
    return std::make_unique<ConfigScreen>(game);
}

std::unique_ptr<GameScreen> make_extras_screen(Game& game, int mode, int allowed, std::function<void(int, int)> play) {
    return std::make_unique<ExtrasScreen>(game, mode, allowed, std::move(play));
}

std::unique_ptr<GameScreen> make_parfait_title_screen(Game& game) {
    return std::make_unique<ParfaitTitleScreen>(game);
}

std::unique_ptr<GameScreen> make_parfait_select_map_screen(Game& game, const std::vector<Choice>& choices, bool is_map,
                                                           std::function<void(int)> pick) {
    return std::make_unique<ParfaitSelectMapScreen>(game, choices, is_map, std::move(pick));
}

std::unique_ptr<GameScreen> make_parfait_day_effect_screen(Game& game) {
    return std::make_unique<ParfaitDayEffectScreen>(game);
}

} // namespace nexas
