// Aozora's save bar and save / load list, from Aozora.exe (docs/engine-notes.md, "Aozora and Parfait
// screens against their exes"). The exe keeps the ten list items (CSaveMenu, vtable 0x48192c) for
// its whole run: docked in the save bar in play (state 0), sliding out to the open list when the
// save or load screen opens (0x423000) and back when it closes.
#include "game.h"
#include "game_ui_shared.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <filesystem>

namespace nexas {

using namespace screen_ui;

namespace {

// A Button.dat record of Aozora (180 bytes; the exe keeps it after a 0x14-byte header): x, y, the
// .ani, its animations (normal, the second one or -1, a third or -1) and the help text.
struct AoButton {
    int x = 0, y = 0;
    std::string ani;
    int anim[3] = {-1, -1, -1};
};

struct AoSystem {
    bool read = false;
    int bw = 30;                        // +0x398 ([0xa86f18]): the save bar's width
    int text_x[3] = {-1, 64, 560};      // +0x548 / +0x54c / +0x550: progress, comment, date x
    int glow[3] = {192, 128, 0};        // +0x56c / +0x570 / +0x574 ([0xa870ec..f4]): glow RGB
    int group[16][4] = {};              // +0x578 + 16 g: char width, font size, -, row gap
    AoButton buttons[32];
};

int32_t le32(const std::vector<uint8_t>& d, size_t off) {
    if (off + 4 > d.size()) return 0;
    return static_cast<int32_t>(d[off] | d[off + 1] << 8 | d[off + 2] << 16 | static_cast<uint32_t>(d[off + 3]) << 24);
}

const AoSystem& ao_system(Game& g) {
    static AoSystem s;
    static const Engine* read_for = nullptr;
    if (read_for == &g.engine() && s.read) return s;
    s = AoSystem{};
    read_for = &g.engine();
    if (auto d = g.engine().read_any("System.dat"); d && d->size() >= 0x678) {
        s.bw = le32(*d, 0x398);
        for (int k = 0; k < 3; ++k) s.text_x[k] = le32(*d, 0x548 + 4 * k), s.glow[k] = le32(*d, 0x56c + 4 * k);
        for (int gi = 0; gi < 16; ++gi)
            for (int k = 0; k < 4; ++k) s.group[gi][k] = le32(*d, 0x578 + 16 * gi + 4 * k);
    }
    if (auto d = g.engine().read_any("Button.dat")) {
        for (int r = 0; r < 32 && (r + 1) * 180 <= static_cast<int>(d->size()); ++r) {
            AoButton& b = s.buttons[r];
            size_t o = static_cast<size_t>(r) * 180;
            b.x = le32(*d, o);
            b.y = le32(*d, o + 4);
            const char* name = reinterpret_cast<const char*>(d->data() + o + 8);
            b.ani.assign(name, strnlen(name, 32));
            for (int k = 0; k < 3; ++k) b.anim[k] = le32(*d, o + 40 + 4 * k);
        }
    }
    s.read = true;
    return s;
}

// The frame an .ani animation shows first (every animation these screens use has one step, or
// steps the exe picks by index: SaveMenuNo.ani's digits).
int ani_frame(Game& g, const std::string& file, int anim, int step = 0) {
    const SpmAnimation* a = g.engine().spm_animation(file, anim);
    if (!a || step < 0 || step >= static_cast<int>(a->steps.size())) return -1;
    return a->steps[step].frame;
}

void draw_ani(Game& g, DrawList& list, const std::string& file, int anim, int step, double x, double y, double opacity = 1,
              int32_t blit = 0, uint32_t colour = 0) {
    int f = ani_frame(g, file, anim, step);
    if (f >= 0) g.draw_spm(list, file, f, x, y, opacity, blit, colour);
}

bool ani_size(Game& g, const std::string& file, int anim, double& w, double& h, double& x0, double& y0) {
    double x1, y1;
    int f = ani_frame(g, file, anim);
    if (f < 0 || !g.spm_rect(file, f, x0, y0, x1, y1)) return false;
    w = x1 - x0, h = y1 - y0;
    return true;
}

// A CString's font type as size group (the exe measures type 0x20 with group 9's width
// [0xa87188], 0x80 with group 12's [0xa871b8 / bc], 0x100 with group 13's height [0xa871cc]).
TextStyle ao_style(const AoSystem& s, int type, uint32_t rgb, double max_width) {
    int g = type == 0x80 ? 12 : type == 0x100 ? 13 : 9;
    TextStyle t;
    t.char_width = s.group[g][0] > 0 ? s.group[g][0] : 14;
    t.font_size = s.group[g][1] > 0 ? s.group[g][1] : 17;
    t.row_pitch = t.font_size + s.group[g][3];
    t.max_row_width = max_width;
    t.top = t.bottom = 0xFF000000u | rgb;
    t.gradient = false;
    t.outline = 0;
    return t;
}

// A text surface as 0x405090 draws it with [0xa8692c] = 0 (its value at start, 0x408856): a
// shadow 2 px right and down (blit 0x20000) at 3/4 of the alpha, then the text.
void ao_text(DrawList& list, const std::string& utf8, const TextStyle& st, double x, double y, double opacity) {
    std::string text = utf8;
    for (size_t at; (at = text.find("@n")) != std::string::npos;) text.replace(at, 2, "\n");
    std::u32string u = utf8_to_utf32(text);
    TextStyle shadow = st;
    shadow.top = shadow.bottom = 0xFF000000u;
    draw_text(list, u, {}, shadow, x + 2, y + 2 + Game::GlyphTop, 1 << 30, opacity * 0.75);
    draw_text(list, u, {}, st, x, y + Game::GlyphTop, 1 << 30, opacity);
}

int cp932_bytes(const std::string& utf8) {
    int n = 0;
    for (char32_t c : utf8_to_utf32(utf8)) n += (c < 0x80 || (c >= 0xFF61 && c <= 0xFF9F)) ? 1 : 2;
    return n;
}

int g_thumb_version = 0; // bumped on each save, so a thumbnail is read again

constexpr int SlotRows = 99, AutoRows = 10, Rows = SlotRows + AutoRows, Shown = 10;
constexpr int MenuW = 770, MenuH = 50; // SaveMenu.ani's frames

class AozoraSaveScreen : public GameScreen {
public:
    AozoraSaveScreen(Game& game, bool docked, bool save) : GameScreen(game), docked_(docked), save_(save) {
        const AoSystem& s = ao_system(game);
        page() = std::clamp(page(), 0, Rows - Shown);
        bar_x_ = game.save_bar_left();
        for (int i = 0; i < Shown; ++i) {
            items_[i].x = docked ? W : bar_x_;
            if (!docked) { // 0x427e70: state 1, waiting its index frames
                items_[i].state = 1;
                items_[i].p = i;
            }
        }
        (void)s;
    }

    bool backdrop() const override { return !docked_; }

    void begin_close() override {
        if (closing_) return;
        closing_ = true;
        panel_close();
        game_.hide_help();
        for (auto& it : items_) { // 0x427ad0: state 4, 12 frames back to the bar
            it.state = 4;
            it.step = 12;
            it.p = 78;
        }
        title_state_ = 2, title_step_ = 8, title_c_ = 36; // 0x431d90
        scroll_state_ = 2;                                 // 0x42b4f0
    }
    bool closed() const override {
        if (!closing_) return false;
        for (const auto& it : items_)
            if (it.state != 0) return false;
        return title_state_ == 3 && scroll_c_ <= 0;
    }

    // The open list (save or load screen).
    void draw(DrawList& list) override {
        tick();
        const AoSystem& s = ao_system(game_);
        draw_bar(list, bar_x_, 256);
        draw_scroll_bar(list, s);
        for (int i = 0; i < Shown; ++i) draw_item(list, s, i, items_[i].x, 1.0);
        draw_title(list);
        draw_panels(list, s);
    }

    // The save bar in play: the bar, its buttons and the items at its x (state 0: no contents).
    void draw_docked(DrawList& list, double x, double alpha) override {
        tick();
        const AoSystem& s = ao_system(game_);
        bar_x_ = x;
        for (auto& it : items_) it.x = x;
        draw_bar(list, x, static_cast<int>(256 * alpha));
        for (int i = 0; i < Shown; ++i) draw_item(list, s, i, x, alpha);
        draw_panels(list, s);
    }

    void pointer(int type, double x, double y, int button) override {
        if (closing_) return;
        px_ = x, py_ = y;
        const AoSystem& s = ao_system(game_);
        int hit_button = button_at(s, x, y);
        int hit_item = item_at(x, y);
        for (int k = 0; k < 3; ++k) {
            bool on = k == hit_button;
            if (on && !bar_hover_[k]) game_.play_system_se(0);
            bar_hover_[k] = on;
        }
        for (int i = 0; i < Shown; ++i) {
            bool on = i == hit_item;
            if (on && !items_[i].hovered) { // 0x427b40
                items_[i].pulse = 0;
                items_[i].dir = 4;
            } else if (!on && items_[i].hovered) {
                items_[i].pulse = 0; // 0x427b60
            }
            items_[i].hovered = on;
        }
        panel_follow(hit_item);
        if (type != 1) return;
        if (button == 0) {
            if (hit_button == 0) return scroll(-2); // row 12, a left click: 0x412bb0
            if (hit_button == 1) return scroll(2);  // row 23: 0x412ec0
            if (hit_button == 2) return game_.toggle_save_bar_pin(); // row 24: 0x426b50
            if (hit_item >= 0) return click_item(page() + hit_item);
        } else if (button == 1) {
            if (docked_) {
                if (hit_item >= 0) load_item(page() + hit_item); // 0x414080
            } else {
                close();
            }
        } else if (button == 2) { // the third button (0x412190): pages of 10, protection
            if (hit_button == 0) return scroll(-10);
            if (hit_button == 1) return scroll(10);
            if (hit_item >= 0) {
                int slot = page() + hit_item + 1;
                game_.engine().set_slot_protected(slot, !game_.engine().slot_protected(slot));
            }
        }
    }

    // The wheel moves the list two rows (0x415a0e: 0x412bb0 up, 0x412ec0 down).
    void wheel(double dy) override {
        if (closing_) return;
        scroll(dy > 0 ? -2 : 2);
    }

private:
    struct Item {
        int state = 0;       // +0x48
        int p = 0, step = 0; // +0x4c / +0x50 (+0x6c = 78)
        double x = W;        // +0x20
        bool hovered = false;
        int on = 0;    // +0x78: 0 → 0xc0 by 0x20 while hovered
        int pulse = 0; // +0x70: 0 ↔ 0xc0 by +0x74 = ±4 once on
        int dir = 4;
    };
    struct Panel {
        int slot = 0; // the exe's index (0-108)
        int item = 0;
        bool docked = false, closing = false;
        int c = 0, step = 6; // +0x4c, +0x50; out of +0x54 = 21
    };

    int& page() { return game_.settings().save_scroll; } // [0xa868dc]

    void scroll(int d) {
        int before = page();
        page() = std::clamp(page() + d, 0, Rows - Shown);
        if (page() != before) panel_close(), panel_item_ = -1;
    }

    void tick() {
        int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = frame;
        for (int n = 0; frame_ < frame && n < 120; ++n) ++frame_, step();
        frame_ = frame;
    }

    void step() {
        const AoSystem& s = ao_system(game_);
        // The bar (CSaveBar 0x426d20): 5 px a frame, shown while a system screen is open.
        if (!docked_) {
            double to = closing_ ? W : W - s.bw;
            bar_x_ = bar_x_ < to ? std::min(to, bar_x_ + 5) : std::max(to, bar_x_ - 5);
        }
        for (int i = 0; i < Shown; ++i) {
            Item& it = items_[i];
            switch (it.state) { // 0x427b90
            case 1:
                if (it.p < 1) it.state = 2, it.p = 0, it.step = 12; // 0x427b10
                else --it.p;
                break;
            case 2:
                it.p += it.step--;
                it.x = (W - (W - s.bw) * it.p / 78) - s.bw;
                if (it.step == 0) it.state = 3;
                break;
            case 4:
                it.p -= it.step--;
                it.x = bar_x_ - it.p * W / 78;
                if (it.step == 0) it.state = 0, it.x = bar_x_;
                break;
            default:
                break;
            }
            if (it.hovered) {
                if (it.on > 0xbf) {
                    it.pulse += it.dir;
                    if (it.pulse == 0 || it.pulse == 0xc0) it.dir = -it.dir;
                } else {
                    it.on += 0x20;
                }
            } else if (it.on >= 1) {
                it.on -= 0x20;
            }
        }
        for (int k = 0; k < 3; ++k) bar_glow_[k] = std::clamp(bar_glow_[k] + (bar_hover_[k] ? 0x20 : -0x20), 0, 0xc0);
        if (!docked_) {
            // CTitleBar (0x431e20): 36 by steps of 8 … 1 in and back out.
            if (title_state_ == 0) {
                title_c_ += title_step_--;
                if (title_step_ == 0) title_state_ = 1, title_c_ = 36;
            } else if (title_state_ == 2) {
                title_c_ -= title_step_--;
                if (title_step_ == 0) title_state_ = 3, title_c_ = 0;
            }
            // CScrollBar (0x42b250): a frame's wait, 6 frames in, then the arrows' pulse; 6 out.
            if (scroll_state_ == 0) {
                if (scroll_wait_ > 0) --scroll_wait_;
                else if (++scroll_c_ == 6) scroll_state_ = 1;
            } else if (scroll_state_ == 1) {
                scroll_pulse_ += scroll_dir_;
                if (scroll_pulse_ == 0 || scroll_pulse_ == 0x80) scroll_dir_ = -scroll_dir_;
            } else if (scroll_c_ > 0) {
                --scroll_c_;
            }
        }
        for (auto& pn : panels_) {
            if (!pn.closing) {
                if (pn.step > 0) pn.c += pn.step--;
            } else {
                pn.c -= ++pn.step;
                if (pn.step >= 6) pn.c = 0;
            }
        }
        panels_.erase(std::remove_if(panels_.begin(), panels_.end(), [](const Panel& p) { return p.closing && p.c <= 0; }),
                      panels_.end());
    }

    // The glow colour of an item (0x427dd5): (v × R / 255, v × G / 255, v × B / 255), v = +0x78 -
    // +0x70, R, G, B from System.dat +0x56c / +0x570 / +0x574.
    static uint32_t glow_of(const AoSystem& s, int v) {
        auto ch = [&](int c) { return static_cast<uint32_t>((v * c / 255) & 0xff); };
        return ch(s.glow[0]) << 16 | ch(s.glow[1]) << 8 | ch(s.glow[2]);
    }

    // CSaveBar's draw (0x4099e0): SaveBar.png at (x, 0) at alpha (W - x) × 256 / bw; its buttons
    // (CButtons for Button.dat rows 12, 23, 24) at the bar's x plus their Button.dat place.
    void draw_bar(DrawList& list, double x, int alpha) {
        const AoSystem& s = ao_system(game_);
        double a = std::clamp(alpha, 0, 256) / 256.0;
        game_.draw_asset(list, "SaveBar.png", "", x, 0, a);
        static const int rows[3] = {12, 23, 24};
        for (int k = 0; k < 3; ++k) {
            const AoButton& b = s.buttons[rows[k]];
            std::string file = b.ani.empty() ? "SaveBarButton.ani" : b.ani;
            int anim = k == 2 && game_.save_bar_pinned() && b.anim[1] >= 0 ? b.anim[1] : b.anim[0];
            if (anim < 0) anim = k;
            draw_ani(game_, list, file, anim, 0, x + b.x, b.y, a);
            if (bar_glow_[k] > 0) draw_ani(game_, list, file, anim, 0, x + b.x, b.y, a, 0x2000, glow_of(s, bar_glow_[k]));
        }
    }

    int button_at(const AoSystem& s, double px, double py) {
        static const int rows[3] = {12, 23, 24};
        for (int k = 0; k < 3; ++k) {
            const AoButton& b = s.buttons[rows[k]];
            double w, h, x0, y0;
            int anim = b.anim[0] >= 0 ? b.anim[0] : k;
            if (!ani_size(game_, b.ani.empty() ? "SaveBarButton.ani" : b.ani, anim, w, h, x0, y0)) continue;
            double bx = bar_x_ + b.x + x0, by = b.y + y0;
            if (px >= bx && px < bx + w && py >= by && py < by + h) return k;
        }
        return -1;
    }

    int item_at(double px, double py) const {
        if (px >= W - ao_system(game_).bw && !docked_) return -1; // the scroll bar
        for (int i = 0; i < Shown; ++i) {
            const Item& it = items_[i];
            if (it.state == 1 || it.state == 2 || it.state == 4) continue;
            double y = 35 + MenuH * i;
            if (px >= it.x && px < std::min<double>(W, it.x + MenuW) && py >= y && py < y + MenuH) return i;
        }
        return -1;
    }

    // An item (0x427650): SaveMenu.ani animation 0, or 1 for a protected slot ([0xa86628 + slot]),
    // then again added in the glow colour; its contents in states 1-4; its number from
    // SaveMenuNo.ani.
    void draw_item(DrawList& list, const AoSystem& s, int i, double x, double alpha) {
        const Item& it = items_[i];
        int slot = page() + i; // the exe's index
        double y = 35 + MenuH * i;
        uint32_t glow = glow_of(s, it.on - it.pulse);
        int anim = game_.engine().slot_protected(slot + 1) ? 1 : 0;
        draw_ani(game_, list, "SaveMenu.ani", anim, 0, x, y, alpha);
        draw_ani(game_, list, "SaveMenu.ani", anim, 0, x, y, alpha, 0x2000, glow);
        if (it.state != 0) draw_contents(list, s, slot, x, y, alpha);

        auto digit = [&](int set, int d, double dx, double dy) {
            draw_ani(game_, list, "SaveMenuNo.ani", set, d, x + dx, y + dy, alpha);
            draw_ani(game_, list, "SaveMenuNo.ani", set, d, x + dx, y + dy, alpha, 0x2000, glow);
        };
        int n = slot + 1;
        int set = 0;
        double dy = 25;
        if (n >= 100) { // an autosave: 'A' (animation 2) at (+15, +19), its number below at +33
            n -= 99;
            draw_ani(game_, list, "SaveMenuNo.ani", 2, 0, x + 15, y + 19, alpha);
            draw_ani(game_, list, "SaveMenuNo.ani", 2, 0, x + 15, y + 19, alpha, 0x2000, glow);
            set = 1;
            dy = 33;
        }
        if (n < 10) {
            digit(set, n, 15, dy);
        } else {
            digit(set, n / 10, 10, dy);
            digit(set, n % 10, 19, dy);
        }
    }

    // An item's contents (0x427ee0, a surface of the item's size drawn by 0x405090).
    void draw_contents(DrawList& list, const AoSystem& s, int slot, double x, double y, double alpha) {
        Json info = game_.engine().save_info(slot + 1);
        if (info.is_null()) {
            static const char* const no_data = "<<　ＮＯ　ＤＡＴＡ　>>"; // 0x4825b4
            TextStyle st = ao_style(s, 0x20, 0xff6000, W);
            double tx = (W - 2 * s.bw - cp932_bytes(no_data) * st.char_width / 2) / 2 + s.bw;
            ao_text(list, no_data, st, x + std::trunc(tx), y + std::trunc((MenuH - st.font_size) / 2), alpha);
            return;
        }
        // +0x548 (the progress "%d/%d" of the save's +0x4c70 / +0x4c74) is -1 in Aozora's System.dat.
        if (s.text_x[1] >= 0) { // the comment (save +0x4bf0), type 0x80, in its character's colour
            uint32_t cc = game_.char_font_colour(info["FontColor"].as_int(-1), 0xFFFFFF);
            TextStyle st = ao_style(s, 0x80, cc & 0xFFFFFF, W);
            ao_text(list, info["Summary"].as_string(), st, x + s.text_x[1], y + std::trunc((MenuH - st.font_size) / 2), alpha);
        }
        if (s.text_x[2] >= 0) { // the date, type 0x100, 0xffff00
            TextStyle st = ao_style(s, 0x100, 0xffff00, W);
            ao_text(list, format_time(info["Time"].as_string()), st, x + s.text_x[2], y + std::trunc((MenuH - st.font_size) / 2),
                    alpha);
        }
    }

    static std::string format_time(const std::string& iso) {
        // "2026-11-30T18:13:41…" → "2026/11/30 18:13:41" ("%d/%02d/%02d %02d:%02d:%02d", 0x482540)
        if (iso.size() < 19) return iso;
        std::string t = iso.substr(0, 19);
        t[4] = '/', t[7] = '/', t[10] = ' ';
        return t;
    }

    // CTitleBar (vtable 0x4809ec): TitleBar.ani animation 0 (save) or 1 (load) at (0, c × 35 / 36 -
    // 35), alpha c × 256 / 36, while it moves; at (0, 0) once in.
    void draw_title(DrawList& list) {
        if (title_state_ == 3) return;
        int anim = save_ ? 0 : 1;
        if (title_state_ == 1) {
            draw_ani(game_, list, "TitleBar.ani", anim, 0, 0, 0);
            return;
        }
        draw_ani(game_, list, "TitleBar.ani", anim, 0, 0, title_c_ * 35 / 36 - 35, title_c_ / 36.0);
    }

    // CScrollBar (vtable 0x480464, 0x42b5c0): at x W - bw from y 35 to H - bw - 35; 109 rows, 10
    // shown. The track: ScrollBar.ani 0 at the top, 1 every its height, 2 at the bottom; the thumb
    // (10 × 500 / 109 + 1 high): 3, 4 repeated, 5. While it moves both are at x + bw - 5 c with alpha
    // c × 256 / 5; once in, the arrows' glows (6 / 7 at Button.dat rows 12 / 23) pulse while the
    // list can move that way.
    void draw_scroll_bar(DrawList& list, const AoSystem& s) {
        if (scroll_c_ <= 0 && scroll_state_ != 1) return;
        double x0 = W - s.bw, top = 35, h = H - s.bw - 35 - top;
        double dx = scroll_state_ == 1 ? 0 : s.bw - 5.0 * scroll_c_;
        double a = scroll_state_ == 1 ? 1.0 : std::min(1.0, scroll_c_ / 5.0);
        auto piece_h = [&](int anim) {
            double w, ph, ax, ay;
            return ani_size(game_, "ScrollBar.ani", anim, w, ph, ax, ay) ? ph : 10.0;
        };
        auto column = [&](int first, double y0, double len) {
            draw_ani(game_, list, "ScrollBar.ani", first, 0, x0 + dx, y0, a);
            double step = piece_h(first + 1);
            for (double py = piece_h(first); py < len - piece_h(first + 2); py += step)
                draw_ani(game_, list, "ScrollBar.ani", first + 1, 0, x0 + dx, y0 + py, a);
            draw_ani(game_, list, "ScrollBar.ani", first + 2, 0, x0 + dx, y0 + len - piece_h(first + 2), a);
        };
        column(0, top, h);
        double thumb = static_cast<int>(Shown * h) / Rows + 1;
        column(3, top + static_cast<int>(h * page()) / Rows, thumb);
        if (scroll_state_ != 1) return;
        double pa = scroll_pulse_ / 256.0;
        const AoButton& up = s.buttons[12];
        const AoButton& down = s.buttons[23];
        if (page() != 0) draw_ani(game_, list, "ScrollBar.ani", 6, 0, bar_x_ + up.x, up.y, pa);
        if (page() != Rows - Shown) draw_ani(game_, list, "ScrollBar.ani", 7, 0, bar_x_ + down.x, down.y, pa);
    }

    // The hovered item's panel (CSaveInfo, 0x41a630 / 0x41a6e0): centred on (604, y): in play the
    // item's middle; in the list 70 below the item for the first five, 70 above for the rest.
    void panel_follow(int item) {
        int slot = item >= 0 ? page() + item : -1;
        if (item == panel_item_ && slot == panel_slot_) return;
        panel_close();
        panel_item_ = item, panel_slot_ = slot;
        if (item < 0) return;
        Panel pn;
        pn.slot = slot, pn.item = item, pn.docked = docked_;
        panels_.push_back(pn);
    }
    void panel_close() {
        for (auto& pn : panels_)
            if (!pn.closing) pn.closing = true, pn.step = 0;
    }

    // CSaveInfo (0x426ff0, draw 0x426f10): a HelpChip box 340 × 140 from x 604 ± 170, kept 8 px
    // inside the screen's height, growing from 0x120 / 0x100 of its size as it fades in over 6
    // frames (c to 21); the 133 × 100 thumbnail (NoData.bmp for an empty slot) at (6, 35); texts
    // (type 0x20) of its surface at the box's corner.
    void draw_panels(DrawList& list, const AoSystem& s) {
        for (const Panel& pn : panels_) {
            double cy = 35 + MenuH * pn.item + MenuH / 2.0;
            if (!pn.docked) cy = pn.item < 5 ? 35 + MenuH * pn.item + MenuH + 70 : 35 + MenuH * pn.item - 70;
            int left = 604 - 0xaa, right = 604 + 0xaa;
            int top = static_cast<int>(cy) - 0x46;
            if (top < 8) top = 8;
            int bottom = top + 0x8c;
            if (bottom > H - 8) top = top - bottom + 8 + static_cast<int>(H), bottom = static_cast<int>(H) - 8;
            int w = right - left, h = bottom - top;
            int c = std::clamp(pn.c, 0, 21);
            bool still = !pn.closing && pn.step == 0;
            int scale = still ? 0x100 : 0x120 - c * 32 / 21;
            double a = still ? 1.0 : (c * 256 / 21) / 256.0;
            if (a <= 0) continue;
            draw_panel_box(list, (left + right) / 2, (top + bottom) / 2, w, h, scale, a);

            Json info = game_.engine().save_info(pn.slot + 1);
            double tx = (left + right) / 2.0 - w / 2.0 + 6, ty = (top + bottom) / 2.0 - 0x23;
            std::string thumb = game_.thumbnail_path(pn.slot + 1);
            std::error_code ec;
            if (!info.is_null() && std::filesystem::exists(std::filesystem::u8path(thumb), ec))
                game_.draw_texture(list, {"", thumb + "|" + std::to_string(g_thumb_version), false, {}}, tx, ty, 133, 100, a);
            else
                game_.draw_asset(list, "NoData.bmp", "", tx, ty, a);

            TextStyle st;
            if (info.is_null()) {
                st = ao_style(s, 0x20, 0xff6000, w);
                ao_text(list, "<<　ＮＯ　ＤＡＴＡ　>>", st, left + 162, top + (pn.docked ? 0x37 : 0x4b), a);
                if (pn.docked) { // 0x482588 (0x482560 with a pad)
                    st = ao_style(s, 0x20, 0x00ffff, 0xb4);
                    ao_text(list, "※左クリックでセーブ@n　右クリックでロード", st, left + 0xa6, top + 0x56, a);
                }
                continue;
            }
            std::string title = info["Caption"].as_string(); // the event's title (Event table +4)
            st = ao_style(s, 0x20, 0xffff00, w);
            ao_text(list, title.empty() ? "－" : title, st, left + 10, top + 6, a);
            uint32_t cc = game_.char_font_colour(info["FontColor"].as_int(-1), 0xFFFFFF);
            st = ao_style(s, 0x20, cc & 0xFFFFFF, 0xb4);
            ao_text(list, info["Summary"].as_string(), st, left + 0x98, top + 0x2e, a);
            st = ao_style(s, 0x20, 0xffff00, 0xb4);
            ao_text(list, format_time(info["Time"].as_string()), st, left + 0xa4, top + 0x6a, a);
        }
    }

    void draw_panel_box(DrawList& list, int cx, int cy, int w, int h, int scale, double a) { info_chip(game_, list, cx, cy, w, h, scale, a); }

    // A left click (0x412fd0 switch, rows 13-22): in the save list a slot below 99 asks
    // confirmation 0; in the load list a saved slot asks confirmation 1, an empty one says
    // "%d番にはセーブされていません" ("AUTO %d番…" from 99, 0x481168 / 0x481144). In play a left click
    // saves (below 99), a right click loads (0x414080).
    void click_item(int slot) {
        if (docked_ || save_) {
            if (slot > 0x62 || !game_.can_save()) return;
            game_.confirm(0, [this, slot] {
                game_.save_slot(slot + 1);
                ++g_thumb_version;
            }, nullptr, !docked_);
            return;
        }
        load_item(slot);
    }

    void load_item(int slot) {
        if (game_.engine().save_info(slot + 1).is_null()) {
            game_.info(slot < 99 ? std::to_string(slot + 1) + "番にはセーブされていません"
                                 : "AUTO " + std::to_string(slot - 0x62) + "番にはセーブされていません");
            game_.play_system_se(3);
            return;
        }
        Game& game = game_;
        bool docked = docked_;
        game.confirm(1, [this, &game, slot, docked] {
            if (!docked) {
                on_close = nullptr;
                game.close_screen();
            }
            game.load_slot(slot + 1);
        }, nullptr, !docked_);
    }

    bool docked_, save_;
    bool closing_ = false;
    double bar_x_ = W;
    Item items_[Shown];
    bool bar_hover_[3] = {false, false, false};
    int bar_glow_[3] = {0, 0, 0};
    int title_state_ = 0, title_step_ = 8, title_c_ = 0;
    int scroll_state_ = 0, scroll_wait_ = 1, scroll_c_ = 0, scroll_pulse_ = 0, scroll_dir_ = 4;
    std::vector<Panel> panels_;
    int panel_item_ = -1, panel_slot_ = -1;
    int64_t frame_ = -1;
    double px_ = -1, py_ = -1;
};

} // namespace

std::unique_ptr<GameScreen> make_aozora_save_screen(Game& game, bool save) {
    return std::make_unique<AozoraSaveScreen>(game, false, save);
}
std::unique_ptr<GameScreen> make_aozora_save_dock(Game& game) { return std::make_unique<AozoraSaveScreen>(game, true, true); }

} // namespace nexas
