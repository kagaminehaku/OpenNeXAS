// The engine's own screens (まじこい.exe draws these natively): save / load, config, the extras
// lists and the CG gallery. Each screen rebuilds its clickable areas while drawing.
#include "game.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>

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
    bool done() const { return t >= total; }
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
    for (int k = 0; k < 2; ++k) {
        Json b = game_.button_def(1 + k);
        if (!b.is_null()) arrows_[k].draw(game_, list, x + b["X"].as_int(), b["Y"].as_int(), true, static_cast<int>(256 * c));
    }
    game_.draw_frame(list, game_.interface_frame(p.number(180, 26)), x, 0, c);

    int top_frame = game_.interface_frame(p.number(181, 27)), mid_frame = game_.interface_frame(p.number(182, 28)),
        bottom_frame = game_.interface_frame(p.number(183, 29));
    int len = thumb_length(), y0 = thumb_top(), top_h = height(top_frame), mid_h = height(mid_frame),
        bottom_h = height(bottom_frame);
    game_.draw_frame(list, top_frame, x, y0, c);
    for (int y = top_h; mid_h > 0 && y < len - bottom_h; y += mid_h) game_.draw_frame(list, mid_frame, x, y0 + y, c);
    game_.draw_frame(list, bottom_frame, x, y0 + len - bottom_h, c);

    int pulse = static_cast<int>(std::max<int64_t>(0, frames - SlideFrames) % 64);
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

int ScrollBar::width() const { return game_.profile().number(42, 30); }
double ScrollBar::x(double c) const { return Game::ScreenWidth - width() * c; }
int ScrollBar::track() const { return Game::ScreenHeight - width() - 70; }
int ScrollBar::thumb_length() const { return std::max(game_.profile().number(43, 64), track() * shown_ / total_); }
int ScrollBar::thumb_top() const { return TrackTop + (max() == 0 ? 0 : (track() - thumb_length()) * *pos_ / max()); }

int ScrollBar::height(int frame) {
    double h = 0;
    for (const auto& piece : game_.frame_pieces(frame)) h = std::max(h, piece.dy + piece.dh);
    return static_cast<int>(h);
}

bool ScrollBar::in_button(int row, double x, double px, double py) {
    Json b = game_.button_def(row);
    return !b.is_null() && arrows_[row - 1].hit(game_, x + b["X"].as_int(), b["Y"].as_int(), px, py);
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

class SaveScreen : public HitScreen {
public:
    SaveScreen(Game& game, bool save)
        : HitScreen(game), save_(save), opened_frame_(game.now() * 60 / 1000), bar_(game, &g_save_scroll, Rows, Shown, 1) {
        newest_ = newest_slot();
        for (int k = 0; k < 8; ++k) tabs_[k] = ExeButton::of(game_.button_def(36 + k));
        new_fade_.start();
    }

    bool backdrop() const override { return true; }
    void begin_close() override {
        if (closing_ < 0) closing_ = game_.now() * 60 / 1000;
        hits_.clear();
        game_.hide_help();
    }
    // Gone once the items have slid back to the bar (0x461130: 32 - [0x632ac8] frames); the bars
    // are back sooner.
    bool closed() const override { return closing_ >= 0 && game_.now() * 60 / 1000 - closing_ >= SlideFrames; }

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
        game_.draw_frame(list, game_.interface_frame(p.number(237 + (save_ ? 0 : 1), 72)), 0, 35 * c - 35, c);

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
        game_.draw_frame(list, game_.interface_frame(p.number(201, 37)), tab_x, tab_y, c);
        int a = static_cast<int>(256 * c);
        for (int k = 0; k < 8; ++k) {
            Json d = game_.button_def(36 + k);
            if (!d.is_null()) tabs_[k].draw(game_, list, tab_x + d["X"].as_double(), tab_y + d["Y"].as_double(), k < 5 || mode_ == k - 4, a);
        }

        if (closing_ < 0) draw_panel(list, engine, p, frame);
    }

    void pointer(int type, double x, double y, int button) override {
        if (closing_ >= 0) return;
        if (type == 0) {
            int tab = tab_at(x, y);
            for (int k = 0; k < 8; ++k) {
                bool on = k == tab;
                if (on && !tabs_[k].hovered) game_.play_system_se(0);
                tabs_[k].hovered = on;
            }
            std::string help = tab >= 0 ? game_.button_def(36 + tab)["Help"].as_string() : bar_.help(x, y, bar_counter(game_.now() * 60 / 1000));
            game_.show_help(help, x, y);
        }
        if (type == 1 && button == 0) {
            if (int tab = tab_at(x, y); tab >= 0) {
                press_tab(tab);
                return;
            }
        }
        HitScreen::pointer(type, x, y, button);
    }

    void wheel(double dy) override {
        if (closing_ < 0) bar_.wheel(dy);
    }

private:
    static constexpr int SlideFrames = 32 - 16; // an item's slide: 32 - [0x632ac8] frames (0x4608e0)

    double bar_counter(int64_t frame) const {
        int64_t open = std::min<int64_t>(BarFrames, (closing_ < 0 ? frame : closing_) - opened_frame_);
        if (closing_ >= 0) open = std::max<int64_t>(0, open - (frame - closing_));
        return static_cast<double>(open) / BarFrames;
    }

    // An item's x (CSaveMenu 0x460830): item i waits max(1, (32 - [0x632ac8]) × i / 16) frames
    // (0x461070), then slides from the save bar's x (800: the bar is closed in system screens) to
    // 0 over 32 - [0x632ac8] frames (state 3); closing, it slides from 0 back to the bar over the
    // same frames (0x461130, state 6).
    double item_x(int i, int64_t frame) const {
        if (closing_ >= 0) {
            int t = static_cast<int>(std::min<int64_t>(SlideFrames, frame - closing_));
            return W * t / SlideFrames;
        }
        int wait = std::max(1, (32 - 16) * i / 16);
        int t = static_cast<int>(std::clamp<int64_t>(frame - opened_frame_ - wait, 0, SlideFrames));
        return W + (-W * t) / SlideFrames;
    }

    int tab_at(double x, double y) {
        const GameProfile& p = game_.profile();
        double c = bar_counter(game_.now() * 60 / 1000);
        double tab_x = p.number(42, 30) * c - p.number(42, 30), tab_y = H - p.number(42, 30) - 35;
        for (int k = 0; k < 8; ++k) {
            Json d = game_.button_def(36 + k);
            if (!d.is_null() && tabs_[k].hit(game_, tab_x + d["X"].as_double(), tab_y + d["Y"].as_double(), x, y)) return k;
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
            game_.status("");
            return;
        }
        mode_ = mode;
        static const char* const prompts[] = {"移動（入れ替え）するデータを選択してください", "削除するデータを選択してください",
                                              "コメントを編集するデータを選択してください"};
        game_.status(prompts[mode - 1]);
    }

    // A right click leaves the mode (0x426250, SystemSE_Cancel), else closes the list.
    void right_click() override {
        if (mode_ != 0) {
            mode_ = 0;
            source_ = -1;
            game_.status("");
            game_.play_system_se(2);
            return;
        }
        close();
    }
    bool pressed(double x, double y) override {
        int64_t frame = game_.now() * 60 / 1000;
        return bar_.press(x, y, std::min(1.0, static_cast<double>(frame - opened_frame_) / BarFrames));
    }
    void moved(double, double y) override { bar_.drag(y); }
    void released() override { bar_.release(); }

    // 99 slots, then 20 autosaves: the scroll bar is made for 119 rows, 10 shown (0x4396a5); a
    // row of 100 or more is drawn as an autosave (0x460ed5).
    static constexpr int Shown = 10, Rows = 119, FirstAuto = 100;
    static constexpr int BarFrames = (32 - 16) * 8 / 16;  // [0x632ac8] = 16
    static constexpr int GlowFrames = (32 - 16) * 8 / 16; // +0xd5a8: 8 frames (0x46053c)
    static constexpr int PulseFrames = 64;               // +0xd5c4: mode 4, 64 frames (0x460556)

    struct Glow {
        int on = 0, pulse = 0;
    };

    // The hovered slot's panel (CSaveInfo 0x45f640; made when the pointer enters an item, 0x42db10
    // → 0x43b270): a help-chip box column 41 (340) wide and 110 high (140 with column 40 set),
    // placed by 0x45e3d0 with anchor 7 for items 1-5 (right-aligned with the item, 2 px below it)
    // or 6 for items 6-10 (2 px above), kept 8 px inside the screen's height. Its counter (mode 2:
    // steps of 8, 7, … 1 out of 36) fades it in (0x45f840). Inside (0x45fae0, column 40 = 0): the
    // 133 × 100 thumbnail (columns 38 / 39) at (6, 5), or NoData (column 228) for an empty slot;
    // the comment (type 0x200 → size group 14, 176 wide) at (150, 21) and the date at (145, 81),
    // or 「<<　ＮＯ　ＤＡＴＡ　>>」 (type 0x20) at (145, 50).
    void draw_panel(DrawList& list, Engine& engine, const GameProfile& p, int64_t frame) {
        int hover = -1;
        for (int i = 0; i < Shown; ++i)
            if (hot(0, 35 + 50.0 * i, ItemWidth, 50) && px_ < W - 30) hover = i;
        if (hover != panel_item_) {
            panel_item_ = hover;
            panel_frame_ = frame;
        }
        if (hover < 0) return;
        int n = BarFrames, k = static_cast<int>(std::min<int64_t>(n, frame - panel_frame_));
        double alpha = static_cast<double>(256 * (k * n - k * (k - 1) / 2) / (n * (n + 1) / 2)) / 256;
        if (alpha <= 0) return;

        int row = g_save_scroll + hover, slot = slot_of(row);
        Json info = engine.save_info(slot);
        double w = p.number(41, 340), h = p.number(40, 0) ? 140 : 110;
        double item_y = 35 + 50.0 * hover;
        double left = ItemWidth - w;
        double top = hover < 5 ? item_y + 50 + 2 : item_y - 2 - h;
        top = std::max(8.0, std::min(top, H - 8 - h));
        draw_chip(list, p, left, top, w, h, alpha);

        double tw = p.number(38, 133), th = p.number(39, 100);
        std::string thumb = game_.thumbnail_path(slot);
        std::error_code ec;
        if (!info.is_null() && std::filesystem::exists(std::filesystem::u8path(thumb), ec))
            game_.draw_texture(list, {"", thumb + "|" + std::to_string(thumb_version_), false, {}}, left + 6, top + 5, tw, th,
                               alpha);
        else
            game_.draw_frame(list, game_.interface_frame(p.number(228, 67)), left + 6, top + 5, alpha);

        if (info.is_null()) {
            TextStyle s = group_style(p, 9, ui_colour(p, 9));
            draw_text(list, "<<　ＮＯ　ＤＡＴＡ　>>", s, left + 145, top + 50 + Game::GlyphTop, alpha);
            return;
        }
        TextStyle comment = group_style(p, 14, ui_colour(p, 7));
        comment.max_row_width = p.number(480, 16) * p.number(229, 44) / 4;
        draw_text(list, info["Summary"].as_string(), comment, left + 150, top + 21 + Game::GlyphTop, alpha);
        TextStyle date = group_style(p, 14, ui_colour(p, 8));
        draw_text(list, format_time(info["Time"].as_string()), date, left + 145, top + 81 + Game::GlyphTop, alpha);
    }

    // A help-chip box (0x45dc40): System.dat columns 251-259 (top left, top, top right, left,
    // middle, right, bottom left, bottom, bottom right) at w × h, the right and bottom pieces
    // starting one middle piece in from the edge (they carry the shadow); the edges and middle
    // repeat, each copy cut at the next piece.
    void draw_chip(DrawList& list, const GameProfile& p, double x, double y, double w, double h, double opacity) {
        int f[9];
        for (int i = 0; i < 9; ++i) f[i] = game_.interface_frame(p.number(251 + i, 86 + i));
        auto size = [&](int frame, double& fw, double& fh) {
            fw = fh = 0;
            for (const auto& piece : game_.frame_pieces(frame)) {
                fw = std::max(fw, piece.dx + piece.dw);
                fh = std::max(fh, piece.dy + piece.dh);
            }
        };
        double lw, th, mw, mh;
        size(f[0], lw, th);
        size(f[4], mw, mh);
        if (mw <= 0 || mh <= 0) return;
        double right = x + w - mw, bottom = y + h - mh;
        auto tile = [&](int frame, double fx, double fy, double cx0, double cy0, double cx1, double cy1) {
            size_t first = list.items.size();
            game_.draw_frame(list, frame, fx, fy, opacity);
            for (size_t i = first; i < list.items.size(); ++i) {
                DrawItem& it = list.items[i];
                it.clip_x = static_cast<float>(cx0);
                it.clip_y = static_cast<float>(cy0);
                it.clip_w = static_cast<float>(cx1 - cx0);
                it.clip_h = static_cast<float>(cy1 - cy0);
            }
        };
        for (double ty = y + th; ty < bottom; ty += mh)
            for (double tx = x + lw; tx < right; tx += mw) tile(f[4], tx, ty, x + lw, y + th, right, bottom);
        for (double tx = x + lw; tx < right; tx += mw) {
            tile(f[1], tx, y, x + lw, y, right, y + th);
            tile(f[7], tx, bottom, x + lw, bottom, right, H);
        }
        for (double ty = y + th; ty < bottom; ty += mh) {
            tile(f[3], x, ty, x, y + th, x + lw, bottom);
            tile(f[5], right, ty, right, y + th, W, bottom);
        }
        game_.draw_frame(list, f[0], x, y, opacity);
        game_.draw_frame(list, f[2], right, y, opacity);
        game_.draw_frame(list, f[6], x, bottom, opacity);
        game_.draw_frame(list, f[8], right, bottom, opacity);
    }

    // The slot a row shows: rows 0-98 are slots 1-99, rows 99-118 the autosaves (slots 100-119 here).
    static int slot_of(int row) { return row + 1; }

    // The last slot saved ([0x632844]): here the one with the newest time.
    int newest_slot() {
        int best = -1;
        std::string best_time;
        for (int row = 0; row < Rows; ++row) {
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
            for (int i = 0; i < Shown; ++i) {
                bool on = hot(0, 35 + 50.0 * i, ItemWidth, 50) && px_ < W - 30;
                glow_[i].on = std::clamp(glow_[i].on + (on ? 1 : -1), 0, GlowFrames);
                glow_[i].pulse = (glow_[i].pulse + 1) % PulseFrames;
            }
        }
    }

    // The glow's colour (0x460bb0): the pulse between 0 and the glow counter's value, times
    // columns 361-363 / 255 per channel.
    uint32_t glow_color(int i, const GameProfile& p) const {
        return glow_colour(p, 256 * glow_[i].on / GlowFrames, glow_[i].pulse);
    }

    // A text type's size group (window-type table 0x57d288, field 2): 0x20 → 9, 0x80 → 12,
    // 0x100 → 13; group g is columns 424 + 4g (width) and 425 + 4g (height).
    static TextStyle group_style(const GameProfile& p, int group, uint32_t rgb) {
        TextStyle s;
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
            int f = game_.interface_frame(p.number(first + d, 44 + d));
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

        // Box: column 203 empty, 204 saved (770 × 50), then added in the glow's colour.
        int box = game_.interface_frame(p.number(saved ? 204 : 203, saved ? 43 : 42));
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
            // The comment at column 231 (group 12), the date at column 232 (group 13).
            if (int x = p.number(231, 64); x >= 0) {
                TextStyle s = group_style(p, 12, ui_colour(p, 7));
                draw_text(list, info["Summary"].as_string(), s, x, y + std::floor((box_h - s.font_size) / 2) + Game::GlyphTop);
            }
            if (int x = p.number(232, 560); x >= 0) {
                TextStyle s = group_style(p, 13, ui_colour(p, 8));
                draw_text(list, format_time(info["Time"].as_string()), s, x,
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

        // NEW on the last saved slot (CNewIcon 0x45f3c0): column 227 at (15, y + 25) of the item,
        // bobbing between -4 and 4 over 48 frames (counter +0x100, mode 4), fading in by the
        // mode-2 steps (8, 7, … 1 of 36; +0x74).
        if (slot == newest_) {
            int bob = counter_cos(static_cast<int>(frame_ % 48), 48, -4, 4);
            game_.draw_frame(list, game_.interface_frame(p.number(227, 66)), 15, y + 25 + bob,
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
    // SystemSE_Save, 0x426c43); delete asks confirmation 3 for a saved slot (0x426d11). Comment
    // editing (mode 3) opens a text box (CSaveEditBox) that is not made yet.
    void click_item(int slot) {
        Game& game = game_;
        if (mode_ == 0) {
            choose(slot);
        } else if (mode_ == 1) {
            if (source_ < 0) {
                source_ = slot;
                game.status("移動（入れ替え）先のデータを選択してください");
            } else if (slot != source_) {
                int from = source_;
                auto again = [this] {
                    source_ = -1;
                    game_.status("移動（入れ替え）するデータを選択してください");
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

    void choose(int slot) {
        Game& game = game_;
        int row = slot - 1;
        if (save_) {
            game.confirm(0, [this, slot] {
                game_.save_slot(slot);
                newest_ = slot;
                ++thumb_version_;
                game_.play_system_se(5);
                game_.status(std::to_string(slot) + "番にセーブしました");
            });
            return;
        }
        if (game.engine().save_info(slot).is_null()) {
            game.status(row + 1 < FirstAuto ? std::to_string(row + 1) + "番にはセーブされていません"
                                            : "AUTO " + std::to_string(row + 1 - (FirstAuto - 1)) + "番にはセーブされていません");
            return;
        }
        game.confirm(1, [this, &game, slot] {
            on_close = nullptr;  // the caller is not resumed after a load
            game.close_screen(); // destroys this screen; loading replaces the script position
            game.load_slot(slot);
        });
    }

    static constexpr double ItemWidth = 770;
    bool save_;
    int64_t opened_frame_, frame_ = -1;
    ScrollBar bar_;
    int newest_ = -1;
    Glow glow_[Shown];
    int thumb_version_ = 0;     // bumped on each save, so the thumbnail is read again
    int panel_item_ = -1;       // the item the panel is for
    int64_t panel_frame_ = 0;   // the frame it was made on
    int64_t closing_ = -1;      // the frame the list began to close on
    ExeButton tabs_[8];         // the tab bar's CButtons, Button.dat rows 36-43
    int mode_ = 0;              // [0x57ee68]: 1 move, 2 delete, 3 edit a comment
    int source_ = -1;           // [0x57ee64]: the slot to move
    Mode2Counter new_fade_;     // the NEW icon's fade-in
};

// --- Extras lists (music room, event / 回想 lists) on Backlog.png boxes ---

class ListScreen : public HitScreen {
public:
    ListScreen(Game& game, std::string title, std::vector<std::tuple<std::string, bool, std::function<void()>>> items)
        : HitScreen(game), title_(std::move(title)), items_(std::move(items)) {}

    void draw(DrawList& list) override {
        hits_.clear();
        int pages = std::max(1, static_cast<int>((items_.size() + PerPage - 1) / PerPage));
        game_.fill(list, 0, 0, W, H, 0xE004100E);
        draw_text(list, title_, style(22, 20), 20, 8);
        for (int i = 0; i < PerPage && page_ * PerPage + i < static_cast<int>(items_.size()); ++i) {
            auto& [label, enabled, click] = items_[page_ * PerPage + i];
            double bx = 15, by = 44 + i * 49;
            game_.draw_frame_stretched(list, 33, bx, by, 770, 15);
            game_.draw_frame_stretched(list, 34, bx, by + 15, 770, 14);
            game_.draw_frame_stretched(list, 35, bx, by + 29, 770, 15);
            text_button(list, label, 18, bx + 30, by + 9, click, enabled);
        }
        draw_text(list, std::to_string(page_ + 1) + " / " + std::to_string(pages), style(18, 16), 380, 10);
        text_button(list, "◀", 18, 340, 6, [this, pages] { page_ = (page_ + pages - 1) % pages; }, pages > 1);
        text_button(list, "▶", 18, 460, 6, [this, pages] { page_ = (page_ + 1) % pages; }, pages > 1);
        text_button(list, "戻る", 18, 720, 6, [this] { close(); });
    }

    void wheel(double dy) override {
        int pages = std::max(1, static_cast<int>((items_.size() + PerPage - 1) / PerPage));
        page_ = std::clamp(page_ - (dy > 0 ? 1 : dy < 0 ? -1 : 0), 0, pages - 1);
    }

private:
    static constexpr int PerPage = 11;
    std::string title_;
    std::vector<std::tuple<std::string, bool, std::function<void()>>> items_;
    int page_ = 0;
};

// --- CG gallery: 4x3 thumbnails per page (frames 247/248); click opens the viewer ---

class CgScreen : public HitScreen {
public:
    explicit CgScreen(Game& game) : HitScreen(game) {
        const auto& seen = game.engine().vm().global().seen_visuals;
        const Json cgs = game.engine().cg_entries();
        for (const auto& e : cgs.items()) {
            std::vector<int> rows;
            for (const auto& v : e["Visuals"].items())
                if (seen.count(v.as_int())) rows.push_back(v.as_int());
            entries_.push_back(rows);
        }
    }

    void draw(DrawList& list) override {
        hits_.clear();
        if (!viewer_.empty()) {
            draw_viewer(list);
            return;
        }
        int pages = std::max(1, static_cast<int>((entries_.size() + PerPage - 1) / PerPage));
        game_.fill(list, 0, 0, W, H, 0xE004100E);
        draw_text(list, "CGモード   " + std::to_string(page_ + 1) + " / " + std::to_string(pages), style(22, 20), 20, 8);
        for (int i = 0; i < PerPage && page_ * PerPage + i < static_cast<int>(entries_.size()); ++i) {
            const auto& rows = entries_[page_ * PerPage + i];
            double x = 40 + (i % 4) * 185, y = 60 + (i / 4) * 170;
            Json thumb = rows.empty() ? Json() : game_.engine().visual_thumbnail(rows[0]);
            if (!thumb.is_null())
                game_.draw_texture(list, {thumb["Archive"].as_string(), thumb["File"].as_string(), false, {}}, x, y, 144, 108);
            else
                game_.draw_frame(list, 247, x, y);
            game_.draw_frame(list, 248, x, y);
            if (!rows.empty()) hits_.push_back({x, y, 144, 108, [this, rows] { viewer_ = rows; index_ = 0; }});
        }
        text_button(list, "戻る", 18, 720, 6, [this] { close(); });
    }

    void wheel(double dy) override {
        if (!viewer_.empty()) return;
        int pages = std::max(1, static_cast<int>((entries_.size() + PerPage - 1) / PerPage));
        page_ = std::clamp(page_ - (dy > 0 ? 1 : dy < 0 ? -1 : 0), 0, pages - 1);
    }

protected:
    // Full-screen CG with its variants: click for the next one, right-click or the last one returns.
    bool pressed(double, double) override {
        if (viewer_.empty()) return false;
        if (++index_ >= static_cast<int>(viewer_.size())) viewer_.clear();
        return true;
    }
    void right_click() override {
        if (!viewer_.empty()) viewer_.clear();
        else close();
    }

private:
    void draw_viewer(DrawList& list) {
        game_.fill(list, 0, 0, W, H, 0xFF000000);
        auto bg = game_.engine().background(viewer_[index_], ImageEffect{});
        if (bg.image.valid()) game_.draw_texture(list, {bg.image.archive, bg.image.file, false, {}}, 0, 0, W, H);
        int w, h;
        if (bg.patch.valid() && game_.engine().size_of(bg.patch, w, h))
            game_.draw_texture(list, {bg.patch.archive, bg.patch.file, true, {}}, bg.patch_x, bg.patch_y, w, h);
    }

    static constexpr int PerPage = 12;
    std::vector<std::vector<int>> entries_;
    std::vector<int> viewer_;
    int index_ = 0, page_ = 0;
};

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
        : GameScreen(game), opened_frame_(game.now() * 60 / 1000), scroll_(last_scroll_),
          bar_(game, &scroll_, static_cast<int>(page_top(4)), static_cast<int>(H) - game.profile().number(42, 30) - 70, 40) {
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
        last_scroll_ = scroll_;
        game_.save_settings();
        close();
    }
    double page_top(int page);   // a page's top in the column
    // The bars' and the column's counter, 0 → 1 over 8 frames; after closing it counts back to 0
    // (0x45aa64, state 6) and the menu goes.
    double slide() const {
        int64_t now = game_.now() * 60 / 1000;
        int64_t open = std::min<int64_t>(8, (closing_ < 0 ? now : closing_) - opened_frame_);
        if (closing_ >= 0) open = std::max<int64_t>(0, open - (now - closing_));
        return static_cast<double>(open) / 8;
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
    int system_hover_ = -1;
    int64_t frame_ = -1;            // the 1/60 s frames the controls have been stepped to
    ExeButton* hovered_ = nullptr;
    std::array<ExeButton, 5> tabs_;  // the tab bar's CButtons, Button.dat rows 44-48
    static int last_scroll_;
};

int ConfigScreen::last_scroll_ = 0;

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
        if (row >= 200 && row <= 243) { // text colours start at white
            auto it = s.sliders.find(row);
            return it == s.sliders.end() ? 1 : it->second;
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
    // デフォルト after each character's R/G/B sliders.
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

static std::string key_label(const std::string& key) {
    if (key.empty()) return "未設定";
    if (key == "Return") return "Enter";
    if (key == "Escape") return "Esc";
    return key;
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
    for (const auto& c : controls_) {
        double x = left + c.x(), y = top + c.y();
        switch (c.kind) {
        case Kind::Slider: {
            // CSlider (0x464ec0): the knob (column 3) at the track's x + value × width / maximum;
            // shown, drawn and then added in the glow colour, else at the menu's alpha.
            int m = config_rows::slider_max(c.row);
            double kx = x + (m > 0 ? slider_steps(c) * static_cast<int>(c.width()) / m : 0);
            if (a < 256) {
                game_.draw_frame(list, c.on(), kx, y, a / 256.0);
            } else {
                game_.draw_frame(list, c.on(), kx, y);
                uint32_t glow = glow_colour(prof, c.button.hover_value(), c.button.pulse);
                if (glow) game_.draw_frame_blit(list, c.on(), kx, y, 0x2000, glow);
            }
            break;
        }
        case Kind::Radio: c.button.draw(game_, list, x, y, s.option(c.group) == c.index, a); break;
        case Kind::Check: c.button.draw(game_, list, x, y, s.option(c.row) != 0, a); break;
        case Kind::Button: c.button.draw(game_, list, x, y, true, a); break;
        case Kind::Key: {
            bool capturing = capturing_ == c.row;
            c.button.draw(game_, list, x, y, true, a);
            draw_text(list, capturing ? "キーを押してください" : key_label(s.key(c.row)), style(16, 14), x - 118, y - 9);
            break;
        }
        }
    }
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
        system_hover_ = Game::bar_button_at(x, y, game_.system_bar_x(), Game::system_buttons());
        std::string help;
        Control* over = in_page ? control_at(x, py) : nullptr;
        int tab = over ? -1 : tab_at(x, y);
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
        Settings& s = game_.settings();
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

    int b = Game::bar_button_at(x, y, game_.system_bar_x(), Game::system_buttons());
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
    if (capturing_ < 0) return false;
    Settings& s = game_.settings();
    if (name == "Back" || name == "Delete") s.keys.erase(capturing_);
    else if (name != "Escape") s.keys[capturing_] = name;
    capturing_ = -1;
    return true;
}

} // namespace

// --- The confirmation window (CCheckWindow, ctor 0x459c60; docs/engine-notes.md "Confirmation window") ---

class ConfirmWindow {
public:
    ConfirmWindow(Game& game, int type, std::function<void()> yes, std::function<void()> no)
        : game_(game), type_(type), yes_(std::move(yes)), no_(std::move(no)) {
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
    void draw(DrawList& list) {
        const GameProfile& p = game_.profile();
        double x = p.number(163, 185), y = p.number(164, 245);
        if (alpha_ > 0) game_.draw_frame(list, game_.interface_frame(p.number(154 + type_, 9 + type_)), x, y, std::min(alpha_, 256) / 256.0);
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
    static int setting_row(int type) {
        static const int rows[] = {96, 98, 104, 106, 108, 110, 112, 114, 116};
        return type >= 0 && type < 9 ? rows[type] : 96;
    }
    static bool asks(Game& game, int type) { return game.settings().option(setting_row(type)) == 0; }

private:
    bool asks() const { return asks(game_, type_); }
    void set_asks(bool on) {
        game_.settings().options[setting_row(type_)] = on ? 0 : 1;
        game_.save_settings();
    }
    int button_at(double px, double py) {
        const GameProfile& p = game_.profile();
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
void Game::confirm(int type, std::function<void()> yes, std::function<void()> no) {
    if (!ConfirmWindow::asks(*this, type)) {
        if (yes) yes();
        return;
    }
    hide_help();
    confirm_.reset(new ConfirmWindow(*this, type, std::move(yes), std::move(no)));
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
std::unique_ptr<GameScreen> make_config_screen(Game& game) { return std::make_unique<ConfigScreen>(game); }
std::unique_ptr<GameScreen> make_list_screen(Game& game, const std::string& title,
                                             std::vector<std::tuple<std::string, bool, std::function<void()>>> items) {
    return std::make_unique<ListScreen>(game, title, std::move(items));
}
std::unique_ptr<GameScreen> make_cg_screen(Game& game) { return std::make_unique<CgScreen>(game); }

} // namespace nexas
