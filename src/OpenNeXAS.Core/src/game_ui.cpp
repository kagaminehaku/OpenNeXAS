// The engine's own screens (まじこい.exe draws these natively): save / load, config, the extras
// lists and the CG gallery. Each screen rebuilds its clickable areas while drawing.
#include "game.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace nexas {

namespace {

constexpr double W = Game::ScreenWidth, H = Game::ScreenHeight;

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

// The interface colours (0x4022c7): 21 colours at 0x57ee70, colour i from System.dat columns
// 361 + 3i, 362 + 3i, 363 + 3i (red, green, blue). 7: a save's comment, 8: its date, 9: NO DATA.
uint32_t ui_colour(const GameProfile& p, int i) {
    auto ch = [&](int c) { return static_cast<uint32_t>(std::clamp(p.number(c, 255), 0, 255)); };
    return ch(361 + 3 * i) << 16 | ch(362 + 3 * i) << 8 | ch(363 + 3 * i);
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

// --- Save / load: the exe's save list (docs/engine-notes.md, "Save list") ---
//
// The title bar (CTabBar-like CTitleBar 0x484690) at the top, ten items (CSaveMenu 0x460ca0) of
// Button.dat rows 15-24 below it, the tab bar (CTabBar 0x484510) with rows 36-43 at the bottom,
// the save bar (CSaveBar) with rows 14 / 25 / 26 on the right, over the system-screen backdrop.
// Not read yet: the hovered slot's panel (CSaveInfo: thumbnail and details), the items' slide in
// from the bar, moving / deleting / editing a slot, the overwrite and load confirmations.

// The scroll position, kept between openings like the exe's [0x632828].
int g_save_scroll = 0;

class SaveScreen : public HitScreen {
public:
    SaveScreen(Game& game, bool save) : HitScreen(game), save_(save), opened_frame_(game.now() * 60 / 1000) {
        g_save_scroll = std::clamp(g_save_scroll, 0, Rows - Shown);
        newest_ = newest_slot();
    }

    bool backdrop() const override { return true; }

    void draw(DrawList& list) override {
        hits_.clear();
        int64_t frame = game_.now() * 60 / 1000;
        step(frame);
        const GameProfile& p = game_.profile();
        Engine& engine = game_.engine();
        // A bar's counter: (32 - [0x632ac8]) × 8 / 16 frames from opening (0x4845b5), linear.
        double c = std::min(1.0, static_cast<double>(frame - opened_frame_) / BarFrames);

        // Title bar (0x484690): column 237 + 0 save / 1 load at (0, 35 × c - 35), alpha c.
        game_.draw_frame(list, game_.interface_frame(p.number(237 + (save_ ? 0 : 1), 72)), 0, 35 * c - 35, c);

        // The items (0x460ca0), at x 0 with the list open.
        for (int i = 0; i < Shown; ++i) draw_item(list, engine, p, i);

        // Save bar (0x482760): column 188 at x 800 - 30 × c; buttons up 14, down 25, pin 26.
        double bar_x = W - p.number(42, 30) * c;
        game_.draw_frame(list, game_.interface_frame(p.number(188, 33)), bar_x, 0, c);
        bar_button(list, 14, bar_x, 0, c, [] { g_save_scroll = std::max(0, g_save_scroll - 1); });
        bar_button(list, 25, bar_x, 0, c, [] { g_save_scroll = std::min(Rows - Shown, g_save_scroll + 1); });
        bar_button(list, 26, bar_x, 0, c, nullptr);

        // Tab bar (0x484510): column 201 at (30 × c - 30, 600 - 30 - 35), its buttons 36-43 on it:
        // the first slot shown becomes 1, 25, 50, 75 or the first autosave.
        double tab_x = p.number(42, 30) * c - p.number(42, 30), tab_y = H - p.number(42, 30) - 35;
        game_.draw_frame(list, game_.interface_frame(p.number(201, 37)), tab_x, tab_y, c);
        static const int jumps[] = {0, 24, 49, 74, 99};
        for (int r = 0; r < 5; ++r)
            bar_button(list, 36 + r, tab_x, tab_y, c, [r] { g_save_scroll = std::min(Rows - Shown, jumps[r]); });
        for (int r = 41; r <= 43; ++r) bar_button(list, r, tab_x, tab_y, c, nullptr, true);

        draw_panel(list, engine, p, frame);
    }

    void wheel(double dy) override {
        if (dy > 0) g_save_scroll = std::max(0, g_save_scroll - 1);
        else if (dy < 0) g_save_scroll = std::min(Rows - Shown, g_save_scroll + 1);
    }

private:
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
        for (; frame_ < frame; ++frame_)
            for (int i = 0; i < Shown; ++i) {
                bool on = hot(0, 35 + 50.0 * i, ItemWidth, 50) && px_ < W - 30;
                glow_[i].on = std::clamp(glow_[i].on + (on ? 1 : -1), 0, GlowFrames);
                glow_[i].pulse = (glow_[i].pulse + 1) % PulseFrames;
            }
    }

    // The glow's colour (0x460bb0): the pulse between 0 and the glow counter's value, times
    // columns 361-363 / 255 per channel.
    uint32_t glow_color(int i, const GameProfile& p) const {
        int v = 256 * glow_[i].on / GlowFrames;
        int g = counter_cos(glow_[i].pulse, PulseFrames, 0, v);
        auto ch = [&](int col, int fallback) {
            return static_cast<uint32_t>(std::clamp(g * p.number(col, fallback) / 255, 0, 255));
        };
        return ch(361, 192) << 16 | ch(362, 128) << 8 | ch(363, 0);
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

    void draw_item(DrawList& list, Engine& engine, const GameProfile& p, int i) {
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

        // NEW on the last saved slot (CNewIcon 0x45f3c0): column 227 at (15, y + 25), bobbing
        // between -4 and 4 over 48 frames (counter +0x100, mode 4).
        if (slot == newest_) {
            int bob = counter_cos(static_cast<int>(frame_ % 48), 48, -4, 4);
            game_.draw_frame(list, game_.interface_frame(p.number(227, 66)), 15, y + 25 + bob);
        }

        bool enabled = save_ ? row + 1 < FirstAuto : saved;
        hits_.push_back({0, y, ItemWidth, 50, [this, slot] { choose(slot); }, "", enabled});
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

    void choose(int slot) {
        if (save_) {
            game_.save_slot(slot);
            newest_ = slot;
            ++thumb_version_;
            return;
        }
        on_close = nullptr; // loading replaces the script position; the caller is not resumed
        Game& game = game_;
        game.close_screen(); // destroys this screen
        game.load_slot(slot);
    }

    static constexpr double ItemWidth = 770;
    bool save_;
    int64_t opened_frame_, frame_ = -1;
    int newest_ = -1;
    Glow glow_[Shown];
    int thumb_version_ = 0;     // bumped on each save, so the thumbnail is read again
    int panel_item_ = -1;       // the item the panel is for
    int64_t panel_frame_ = 0;   // the frame it was made on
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

// --- Config (Interface.spm 87-90 = ConfigMenu01-04: SYSTEM, MESSAGE, SOUND, KEY) ---
//
// Built from Button.dat like the exe: each row is a control centred at (X, Y) on the page image.
// Rows with a track width are sliders, rows sharing a Y are one radio group (lit frame = chosen),
// CheckButton frames are checkboxes, and the KEY page's boxes take a key binding. Layout measured
// on the original: CONFIG MENU banner (93) at (0, 0), page at (0, 35) scrolled inside y 35-535,
// scroll bar at x 770 (arrows 50/51, a fixed 90 px thumb 44-46), tab buttons (rows 44-47) and
// デフォルトに戻す (row 48) at y 535, and the system bar (TITLE / EXIT / BACK) at (505, 570).

class ConfigScreen : public GameScreen {
public:
    explicit ConfigScreen(Game& game) : GameScreen(game) { build(); }

    void draw(DrawList& list) override;
    void pointer(int type, double x, double y, int button) override;
    void wheel(double dy) override { scroll_to(scroll_ - dy * 60); }
    bool key(const std::string& name) override;

private:
    enum class Kind { Slider, Radio, Check, Key, Button };
    struct Control {
        int row;
        Json def;
        Kind kind;
        int group;
        int index;
        double x() const { return def["X"].as_double(); }
        double y() const { return def["Y"].as_double(); }
        double width() const { return def["Width"].as_double(); }
        int on() const { return def["On"].as_int(-1); }
        int off() const { return def["Off"].as_int(-1); }
        int extra() const { return def["Extra"].as_int(-1); }
        std::string help() const { return def["Help"].as_string(); }
    };

    static constexpr int CheckedFrame = 237, KeyBoxFrame = 235;
    static constexpr double PageTop = 35, PageBottom = 535, TabY = 535;
    static constexpr double ScrollX = 770, TrackTop = 36, TrackBottom = 528, ThumbHeight = 90;

    void build();
    double page_height();
    double max_scroll() { return std::max(0.0, page_height() - (PageBottom - PageTop)); }
    double thumb_top() {
        double m = max_scroll();
        return TrackTop + (m <= 0 ? 0 : (TrackBottom - TrackTop - ThumbHeight) * scroll_ / m);
    }
    void scroll_to(double v) { scroll_ = std::clamp(v, 0.0, max_scroll()); }
    const Control* control_at(double px, double py) const; // page coordinates
    double slider_value(int row) const;
    void set_slider(int row, double v);
    void press_button(int row);
    void arrow(DrawList& list, int frame, double top);
    void close_config() {
        capturing_ = -1;
        game_.save_settings();
        close();
    }

    int page_ = 1;
    std::vector<Control> controls_;
    double scroll_ = 0;
    int capturing_ = -1;
    const Control* dragging_ = nullptr;
    bool dragging_thumb_ = false;
    double thumb_grab_ = 0;
    int system_hover_ = -1;
    static int last_page_;
};

int ConfigScreen::last_page_ = 1;

void ConfigScreen::build() {
    page_ = last_page_;
    controls_.clear();
    static const std::vector<std::vector<std::pair<int, int>>> page_rows = {
        {{68, 119}},              // SYSTEM
        {{120, 151}, {200, 243}}, // MESSAGE (+ character text colours)
        {{152, 160}, {244, 272}}, // SOUND (+ character voice switches)
        {{161, 199}},             // KEY
    };
    std::vector<std::pair<int, Json>> defs;
    for (const auto& [from, to] : page_rows[page_])
        for (int row = from; row <= to; ++row) {
            Json d = game_.button_def(row);
            if (d.is_null() || (d["X"].as_int() == 0 && d["Y"].as_int() == 0)) continue;
            defs.emplace_back(row, d);
        }
    auto radio = [](const Json& d) {
        return d["Width"].as_int() <= 0 && d["On"].as_int(-1) >= 0 && d["Off"].as_int(-1) >= 0 && d["On"].as_int() != CheckedFrame;
    };
    for (const auto& [row, d] : defs) {
        if (d["Width"].as_int() > 0) controls_.push_back({row, d, Kind::Slider, row, 0});
        else if (d["On"].as_int() == CheckedFrame) controls_.push_back({row, d, Kind::Check, row, 0});
        else if (d["On"].as_int(-1) < 0 && d["Extra"].as_int(-1) == KeyBoxFrame) controls_.push_back({row, d, Kind::Key, row, 0});
        else if (radio(d)) {
            // A radio group: the rows of this page with both frames on the same line.
            int first = -1, index = 0, n = 0;
            for (const auto& [r2, d2] : defs) {
                if (d2["Y"].as_int() != d["Y"].as_int() || !radio(d2)) continue;
                if (first < 0) first = r2;
                if (r2 == row) index = n;
                ++n;
            }
            controls_.push_back({row, d, Kind::Radio, first, index});
        } else if (d["On"].as_int(-1) >= 0) controls_.push_back({row, d, Kind::Button, row, 0});
    }
}

double ConfigScreen::page_height() {
    const auto& p = game_.frame_pieces(87 + page_);
    return p.empty() ? 0 : p[0].dh;
}

double ConfigScreen::slider_value(int row) const {
    const Settings& s = game_.settings();
    switch (row) {
    case 120: return std::clamp(s.text_speed / 32.0, 0.0, 1.0);
    case 130: return std::clamp(1 - (s.auto_delay_ms - 500) / 3500.0, 0.0, 1.0);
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
    switch (row) {
    case 120: s.text_speed = static_cast<int>(std::lround(std::clamp(v, 0.0, 1.0) * 32)); break;
    case 130: s.auto_delay_ms = static_cast<int>(500 + (1 - v) * 3500); break;
    case 150: s.window_opacity = std::max(0.2, v); break;
    case 152: s.master_volume = static_cast<float>(v); break;
    case 153: s.bgm_volume = static_cast<float>(v); break;
    case 154: s.se_volume = static_cast<float>(v); break;
    case 155: s.voice_volume = static_cast<float>(v); break;
    case 156: s.system_volume = static_cast<float>(v); break;
    default: s.sliders[row] = v; break;
    }
    game_.apply_settings();
}

void ConfigScreen::press_button(int row) {
    // デフォルト after each character's R/G/B sliders.
    if (row >= 203 && row <= 243 && (row - 203) % 4 == 0)
        for (int r = row - 3; r < row; ++r) game_.settings().sliders.erase(r);
}

const ConfigScreen::Control* ConfigScreen::control_at(double px, double py) const {
    for (const auto& c : controls_) {
        if (std::abs(py - c.y()) > 9) continue;
        bool hit = false;
        switch (c.kind) {
        case Kind::Slider: hit = px >= c.x() - 10 && px <= c.x() + c.width() + 10; break;
        case Kind::Key: hit = std::abs(px - c.x()) <= 129; break;
        case Kind::Check: hit = std::abs(px - c.x()) <= 10; break;
        default: hit = std::abs(px - c.x()) <= 39; break;
        }
        if (hit) return &c;
    }
    return nullptr;
}

// The arrows are the white ScrollBarButton sprites enlarged to 28x31, drawn as a pale outline with
// a smaller teal fill on top (measured on the original).
void ConfigScreen::arrow(DrawList& list, int frame, double top) {
    const auto& pieces = game_.frame_pieces(frame);
    if (pieces.empty()) return;
    const auto& p = pieces[0];
    const double passes[2][4] = {{1.4, 178, 222, 212}, {1.0, 22, 160, 165}};
    for (const auto& pass : passes) {
        double scale = pass[0], w = p.dw * scale, h = p.dh * scale;
        ImageEffect tint{9, static_cast<int>(pass[1]), static_cast<int>(pass[2]), static_cast<int>(pass[3])};
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = game_.texture({p.ref.archive, p.ref.file, false, tint});
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>(p.sh);
        item.x = static_cast<float>(ScrollX + 1 + (28 - w) / 2);
        item.y = static_cast<float>(top + (31 - h) / 2);
        item.w = static_cast<float>(w);
        item.h = static_cast<float>(h);
    }
}

static std::string key_label(const std::string& key) {
    if (key.empty()) return "未設定";
    if (key == "Return") return "Enter";
    if (key == "Escape") return "Esc";
    return key;
}

void ConfigScreen::draw(DrawList& list) {
    Settings& s = game_.settings();
    game_.fill(list, 0, 0, W, H, 0xFF000000);

    // The page, scrolled and clipped to y 35-535.
    size_t first = list.items.size();
    double top = PageTop - scroll_;
    game_.draw_frame(list, 87 + page_, 0, top);
    for (const auto& c : controls_) {
        double x = c.x(), y = top + c.y();
        switch (c.kind) {
        case Kind::Slider: game_.draw_frame(list, c.on(), x + std::clamp(slider_value(c.row), 0.0, 1.0) * c.width(), y); break;
        case Kind::Radio: game_.draw_frame(list, s.option(c.group) == c.index ? c.on() : c.off(), x, y); break;
        case Kind::Check: game_.draw_frame(list, s.option(c.row) != 0 ? c.on() : c.off(), x, y); break;
        case Kind::Button: game_.draw_frame(list, c.on(), x, y); break;
        case Kind::Key: {
            bool capturing = capturing_ == c.row;
            if (capturing) game_.draw_frame(list, c.extra(), x, y);
            draw_text(list, capturing ? "キーを押してください" : key_label(s.key(c.row)), style(16, 14), x - 118, y - 9);
            break;
        }
        }
    }
    for (size_t i = first; i < list.items.size(); ++i) {
        list.items[i].clip_x = 0;
        list.items[i].clip_y = static_cast<float>(PageTop);
        list.items[i].clip_w = static_cast<float>(ScrollX);
        list.items[i].clip_h = static_cast<float>(PageBottom - PageTop);
    }

    // Scroll bar: the 600 px track shown down to the bottom arrow, arrows, and the thumb.
    for (const auto& p : game_.frame_pieces(43)) {
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = game_.texture({p.ref.archive, p.ref.file, false, p.effect});
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>(p.sh);
        item.x = static_cast<float>(ScrollX + p.dx);
        item.y = static_cast<float>(p.dy * 566.0 / 600);
        item.w = static_cast<float>(p.dw);
        item.h = static_cast<float>(p.dh * 566.0 / 600);
    }
    arrow(list, 50, 2);
    arrow(list, 51, 534);
    double tt = thumb_top();
    game_.draw_frame(list, 44, ScrollX, tt);
    game_.draw_frame_stretched(list, 45, ScrollX + 5, tt + 10, 20, ThumbHeight - 20);
    game_.draw_frame(list, 46, ScrollX, tt + ThumbHeight - 10);

    // Tabs (rows 44-47), デフォルトに戻す (row 48), system bar, banner.
    for (int row = 44; row <= 48; ++row) {
        Json d = game_.button_def(row);
        if (!d.is_null()) game_.draw_frame(list, d["On"].as_int(), d["X"].as_double(), TabY);
    }
    game_.draw_bar(list, game_.system_bar_x(), 54, Game::system_buttons(), system_hover_);
    game_.draw_frame(list, 93, 0, 0);
}

void ConfigScreen::pointer(int type, double x, double y, int button) {
    double py = y - PageTop + scroll_; // page coordinates
    bool in_page = y >= PageTop && y < PageBottom && x < ScrollX;
    if (type == 2) {
        dragging_ = nullptr;
        dragging_thumb_ = false;
        return;
    }
    if (type == 0) {
        if (dragging_) {
            set_slider(dragging_->row, std::clamp((x - dragging_->x()) / dragging_->width(), 0.0, 1.0));
            return;
        }
        if (dragging_thumb_) {
            double range = TrackBottom - TrackTop - ThumbHeight;
            if (range > 0) scroll_to((y - thumb_grab_ - TrackTop) / range * max_scroll());
            return;
        }
        system_hover_ = Game::bar_button_at(x, y, game_.system_bar_x(), Game::system_buttons());
        std::string help;
        if (in_page) {
            if (const Control* c = control_at(x, py)) help = c->help();
        } else if (system_hover_ >= 0) {
            help = game_.button_def(Game::system_buttons()[system_hover_].help_row)["Help"].as_string();
        } else if (y >= TabY && y < TabY + 30) {
            for (int row = 44; row <= 48; ++row) {
                Json d = game_.button_def(row);
                if (!d.is_null() && x >= d["X"].as_double() && x < d["X"].as_double() + (row == 48 ? 158 : 100))
                    help = d["Help"].as_string();
            }
        }
        game_.show_help(help, x, y);
        return;
    }

    if (button == 1) {
        close_config();
        return;
    }
    if (button != 0) return;

    if (in_page) {
        const Control* c = control_at(x, py);
        capturing_ = -1;
        if (!c) return;
        Settings& s = game_.settings();
        switch (c->kind) {
        case Kind::Slider:
            dragging_ = c;
            set_slider(c->row, std::clamp((x - c->x()) / c->width(), 0.0, 1.0));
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

    // Tabs (100 wide) and デフォルトに戻す (158 wide), 30 high.
    if (y >= TabY && y < TabY + 30) {
        for (int row = 44; row <= 48; ++row) {
            Json d = game_.button_def(row);
            if (d.is_null() || x < d["X"].as_double() || x >= d["X"].as_double() + (row == 48 ? 158 : 100)) continue;
            if (row == 48) {
                game_.settings().reset_to_defaults();
                game_.apply_settings();
            } else if (row - 44 != page_) {
                last_page_ = row - 44;
                scroll_ = 0;
                build();
            }
            return;
        }
    }

    int b = Game::bar_button_at(x, y, game_.system_bar_x(), Game::system_buttons());
    if (b >= 0) {
        auto action = Game::system_buttons()[b].action;
        Game& game = game_;
        close_config(); // destroys this screen
        if (action != Game::BarAction::CloseMenu) game.run_bar_action(action);
        return;
    }

    if (x >= ScrollX) {
        double tt = thumb_top();
        if (y < TrackTop) scroll_to(scroll_ - 60);
        else if (y >= TrackBottom) scroll_to(scroll_ + 60);
        else if (y < tt) scroll_to(scroll_ - (PageBottom - PageTop));
        else if (y >= tt + ThumbHeight) scroll_to(scroll_ + (PageBottom - PageTop));
        else {
            dragging_thumb_ = true;
            thumb_grab_ = y - tt;
        }
    }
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

std::unique_ptr<GameScreen> make_save_screen(Game& game, bool save) { return std::make_unique<SaveScreen>(game, save); }
std::unique_ptr<GameScreen> make_config_screen(Game& game) { return std::make_unique<ConfigScreen>(game); }
std::unique_ptr<GameScreen> make_list_screen(Game& game, const std::string& title,
                                             std::vector<std::tuple<std::string, bool, std::function<void()>>> items) {
    return std::make_unique<ListScreen>(game, title, std::move(items));
}
std::unique_ptr<GameScreen> make_cg_screen(Game& game) { return std::make_unique<CgScreen>(game); }

} // namespace nexas
