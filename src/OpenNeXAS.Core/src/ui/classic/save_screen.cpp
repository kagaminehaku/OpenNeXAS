// Classic save / load screen (Aozora 2006 / Parfait 2005).
#include "ui/classic/classic_kit.h"

#include <cstdio>
#include <filesystem>
#include <fstream>

namespace nexas {

using namespace screen_ui;

namespace {

constexpr int SlotRows = 99, AutoRows = 10, Rows = SlotRows + AutoRows, Shown = 10;
constexpr int MenuW = 770, MenuH = 50; // SaveMenu.ani's frames

class ClassicSaveScreen : public GameScreen {
public:
    ClassicSaveScreen(Game& game, bool docked, bool save) : GameScreen(game), docked_(docked), save_(save) {
        const ClassicSystem& s = ao_system(game);
        page() = std::clamp(page(), 0, Rows - Shown);
        bar_x_ = game.save_bar_left();
        title_.anim = save ? 0 : 1;
        // [0xa86918], the last manual slot saved (kept in Settings 0x10918; fallback newest in 0..98, never AUTO).
        if (!s.parfait) {
            auto it = game.settings().options.find(0x10918);
            if (it != game.settings().options.end() && it->second >= 0 && it->second < SlotRows) {
                newest_ = it->second;
            } else {
                std::string best;
                for (int k = 0; k < SlotRows; ++k) {
                    Json info = game.engine().save_info(k + 1);
                    if (info.is_null()) continue;
                    std::string t = info["Time"].as_string();
                    if (t > best) best = t, newest_ = k;
                }
            }
        } else {
            std::string best;
            for (int k = 0; k < Rows; ++k) {
                Json info = game.engine().save_info(k + 1);
                if (info.is_null()) continue;
                std::string t = info["Time"].as_string();
                if (t > best) best = t, newest_ = k;
            }
        }
        scroll_.total = Rows, scroll_.shown = Shown;
        tabs_.anim = 1, tabs_.first = 35, tabs_.last = 39, tabs_.x = -s.bw;
        if (s.parfait) { // the same objects, drawn Parfait's way (0x41e320)
            title_.anim = 0, title_.frame = save ? 0 : 1;
            tabs_.anim = 0, tabs_.frame = 1;
            scroll_.parfait = true;
            for (auto& gl : bar_glow_) gl.parfait();
            for (auto& gl : tabs_.glow) gl.parfait();
            for (auto& gl : sys_.glow) gl.parfait();
        }
        bool instant = game.settings().effect_speed(95) >= 32; // Aozora 0x427e70 (DAT_00a86894) / Parfait 0x4227b0 (DAT_00e9a6d0)
        if (!docked) game.play_system_se(4); // Aozora 0x427b10 / Parfait 0x4227b0: SystemSE_Menu (4)
        for (int i = 0; i < Shown; ++i) {
            items_[i].x = docked ? W : (instant ? 0.0 : bar_x_);
            if (!docked) { // 0x427e70: state 1, waiting its index frames (or state 3 immediately if instant)
                items_[i].state = instant ? 3 : 1;
                items_[i].p = instant ? 78 : i;
            }
        }
    }

    bool backdrop() const override { return !docked_; }

    // Hosted in another menu (the config): the bar's up / down buttons and the wheel move that
    // menu instead, and the items take no input.
    std::function<void(int)> bar_scroll;
    void start_items_at(double x) {
        for (auto& it : items_) it.x = x;
    }

    void begin_close() override {
        if (closing_) return;
        closing_ = true;
        panel_close();
        game_.hide_help();
        bool instant = game_.settings().effect_speed(95) >= 32;
        for (auto& it : items_) { // 0x427ad0: state 4, 12 frames back to the bar
            it.state = instant ? 0 : 4;
            it.step = instant ? 0 : 12;
            it.p = instant ? 0 : 78;
            if (instant) it.x = bar_x_;
        }
        title_.close();
        scroll_.close();
        tabs_.close();
        sys_.shown = false;
    }
    bool closed() const override {
        if (!closing_) return false;
        for (const auto& it : items_)
            if (it.state != 0) return false;
        const ClassicSystem& s = ao_system(game_);
        return title_.gone() && scroll_.gone() && tabs_.gone(s) && sys_.gone();
    }

    // The open list (save or load screen).
    void draw(DrawList& list) override {
        tick();
        g_decoration = text_decoration(game_);
        const ClassicSystem& s = ao_system(game_);
        draw_bar(list, bar_x_, 256);
        for (int i = 0; i < Shown; ++i) draw_item(list, s, i, items_[i].x, 1.0);
        scroll_.draw(game_, list, s, page(), bar_x_);
        title_.draw(game_, list);
        tabs_.draw(game_, list, s);
        sys_.draw(game_, list, s);
        draw_new_icons(list);
        draw_panels(list, s);
    }

    // The save bar in play: the bar, its buttons and the items at its x (state 0: no contents).
    void draw_docked(DrawList& list, double x, double alpha) override {
        tick();
        g_decoration = text_decoration(game_);
        const ClassicSystem& s = ao_system(game_);
        bar_x_ = x;
        // In play the items follow the bar. Hosted in another menu (config, backlog, extras…),
        // they leave it: CSaveMenu's state 0 (Aozora 0x427b90 with mode & 0x1fc0f004, Parfait
        // 0x4222f0 with & 0x39cf004) moves them 5 px a frame to x 800 while only CSaveBar
        // (the bar and its 3 buttons) comes in under the menu's scroll bar.
        if (!bar_scroll)
            for (auto& it : items_) it.x = x;
        draw_bar(list, x, static_cast<int>(256 * alpha));
        for (int i = 0; i < Shown; ++i)
            if (items_[i].x < W) draw_item(list, s, i, items_[i].x, alpha);
        draw_new_icons(list);
        if (!bar_scroll) draw_panels(list, s);
    }

    void pointer(int type, double x, double y, int button) override {
        if (closing_) return;
        px_ = x, py_ = y;
        const ClassicSystem& s = ao_system(game_);
        if (!docked_ && scroll_bar_input(game_, scroll_, type, x, y, button, page(), 10, 10, [this](int v) { set_page(v); }))
            return;
        int hit_button = button_at(s, x, y);
        int hit_item = bar_scroll ? -1 : item_at(x, y);
        hover_glows(game_, bar_glow_, 0, 3, hit_button);
        int tab = tabs_.hit(game_, s, x, y), sys = sys_.hit(game_, s, x, y);
        hover_glows(game_, tabs_.glow, tabs_.first, 5, tab);
        hover_glows(game_, sys_.glow, 25, 3, sys);
        if (type == 0) {
            int row = hit_button >= 0 ? (hit_button == 0 ? 12 : hit_button == 1 ? 23 : 24) : tab >= 0 ? tab : sys;
            if (row >= 0) {
                const ClassicButton& b = s.row(row);
                if (!s.parfait) {
                    if (hit_button >= 0) {
                        int bytes = cp932_bytes(b.help);
                        double bx = std::max(8.0, (0xfc - bytes) * 3.0);
                        game_.show_help(b.help, bx + (bytes * 7 + 16) * 0.5, b.y + 15.0, true);
                    } else if (tab >= 0) {
                        game_.show_help(b.help, tabs_.x + b.x + 40.0, 578.0, true);
                    } else {
                        game_.show_help(b.help, s.system_bar_x + b.x + 40.0, 552.0, true);
                    }
                } else {
                    game_.show_help(b.help, x, y);
                }
            } else {
                game_.hide_help();
            }
        }
        for (int i = 0; i < Shown; ++i) {
            bool on = i == hit_item;
            if (on && !items_[i].hovered) { // 0x427b40
                items_[i].pulse = 0;
                items_[i].dir = 4;
                game_.play_system_se(0); // Aozora / Parfait: SystemSE_Cursor (0) on slot hover
            } else if (!on && items_[i].hovered) {
                items_[i].pulse = 0; // 0x427b60
            }
            items_[i].hovered = on;
        }
        panel_follow(hit_item);
        if (type != 1) return;
        if (button == 0 && tab >= 0) { // rows 35-39 (0x413f60): the first row 0, 24, 49, 74, 99
            static const int firsts[5] = {0, 24, 49, 74, 99};
            game_.play_system_se(1);
            page() = std::clamp(firsts[tab - 35], 0, Rows - Shown);
            panel_close(), panel_item_ = -1;
            return;
        }
        if (button == 0 && sys >= 0) { // rows 25 / 26: confirmation 4 / 5; 27 closes the menu
            game_.play_system_se(1);
            if (sys == 25) game_.run_bar_action(Game::BarAction::Title);
            else if (sys == 26) game_.run_bar_action(Game::BarAction::Exit);
            else close();
            return;
        }
        if (button == 0) {
            if (hit_button == 0) {
                int before = page();
                scroll(-2);
                game_.play_system_se((!bar_scroll && page() == before) ? 3 : 1); // 0x412bb0 / 0x4130f0:2157
                return;
            }
            if (hit_button == 1) {
                int before = page();
                scroll(2);
                game_.play_system_se((!bar_scroll && page() == before) ? 3 : 1); // 0x412ec0 / 0x4130f0:2162
                return;
            }
            if (hit_button == 2) { game_.play_system_se(1); return game_.toggle_save_bar_pin(); } // row 24: 0x426b50
            if (hit_item >= 0) return click_item(page() + hit_item);
        } else if (button == 1) {
            if (docked_) {
                if (hit_item >= 0) load_item(page() + hit_item); // 0x414080
            } else {
                game_.play_system_se(2); // Parfait 0x411c90:576 / Aozora: SystemSE_Cancel on close
                close();
            }
        } else if (button == 2 && !s.parfait) { // Aozora third button (0x412190): pages of 10, protection (Parfait has no protect)
            if (hit_button == 0) { game_.play_system_se(1); return scroll(-10); }
            if (hit_button == 1) { game_.play_system_se(1); return scroll(10); }
            if (hit_item >= 0) {
                game_.play_system_se(1);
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

    // Keyboard navigation (Aozora 0x4122a0 / 0x4123c0 / 0x4142e0): PageUp/PageDown +-10, Up/Down +-2, Esc/B closes.
    bool key(const std::string& name) override {
        if (closing_ || docked_) return false;
        if (name == "Escape" || name == "Back" || name == "Backspace" || name == game_.settings().key(Settings::KeyB)) {
            game_.play_system_se(2);
            close();
            return true;
        }
        if (name == "PageUp") { scroll(-10); return true; }
        if (name == "PageDown") { scroll(10); return true; }
        if (name == "Up") { scroll(-2); return true; }
        if (name == "Down") { scroll(2); return true; }
        if (name == "Return" || name == "Enter" || name == "Space" || name == game_.settings().key(Settings::KeyA)) {
            int idx = panel_item_ >= 0 ? panel_item_ : 0;
            click_item(page() + idx);
            return true;
        }
        return false;
    }

    // The menus' pointer: the bar's buttons only.
    bool bar_pointer(int type, double x, double y, int button) {
        const ClassicSystem& s = ao_system(game_);
        int hit = button_at(s, x, y);
        hover_glows(game_, bar_glow_, 0, 3, hit);
        if (type == 0 && hit >= 0) {
            int row = hit == 0 ? 12 : hit == 1 ? 23 : 24;
            const ClassicButton& b = s.row(row);
            if (!s.parfait) {
                int bytes = cp932_bytes(b.help);
                double bx = std::max(8.0, (0xfc - bytes) * 3.0);
                game_.show_help(b.help, bx + (bytes * 7 + 16) * 0.5, b.y + 15.0, true);
            } else {
                game_.show_help(b.help, x, y);
            }
        }
        if (type != 1 || button != 0 || hit < 0) return hit >= 0;
        game_.play_system_se(1);
        if (hit == 2) game_.toggle_save_bar_pin();
        else scroll(hit == 0 ? -2 : 2);
        return true;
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
        if (bar_scroll) return bar_scroll(d > 0 ? 1 : -1);
        set_page(page() + d);
    }
    void set_page(int v) {
        int before = page();
        page() = std::clamp(v, 0, Rows - Shown);
        if (page() != before) panel_close(), panel_item_ = -1;
    }

    void tick() {
        int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = frame;
        for (int n = 0; frame_ < frame && n < 120; ++n) ++frame_, step();
        frame_ = frame;
    }

    void step() {
        const ClassicSystem& s = ao_system(game_);
        bool instant = game_.settings().effect_speed(95) >= 32; // Aozora DAT_00a86894 / Parfait DAT_00e9a6d0
        // The bar (CSaveBar 0x426d20): 5 px a frame, shown while a system screen is open.
        if (!docked_) {
            double to = closing_ ? W : W - s.bw;
            if (instant) bar_x_ = to;
            else bar_x_ = bar_x_ < to ? std::min(to, bar_x_ + 5) : std::max(to, bar_x_ - 5);
        }
        for (int i = 0; i < Shown; ++i) {
            Item& it = items_[i];
            switch (it.state) { // 0x427b90
            case 0: // docked; in a menu (bar_scroll) out to x 800, 5 px a frame (at once: [0xa86894])
                if (bar_scroll) it.x = instant ? W : std::min<double>(W, it.x + 5);
                break;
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
            if (s.parfait) { // 0x4222f0: +0x70 up 0x10 a frame to 0x80 while hovered, back after
                it.on = std::clamp(it.on + (it.hovered ? 0x10 : -0x10), 0, 0x80);
            } else if (it.hovered) {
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
        for (auto& gl : bar_glow_) gl.step();
        step_new_icons(s);
        if (!docked_) {
            title_.step(instant);
            scroll_.step(instant);
            // Once every item is still (0x4111f5), CTabBar shows rows 35-39 and CSystemBar comes up.
            bool still = !closing_;
            for (const auto& it : items_) still = still && it.state == 3;
            if (still && !tabs_.shown) tabs_.show(), sys_.shown = true;
            tabs_.step(s, instant);
            sys_.step(s, instant);
        }
        for (auto& pn : panels_) {
            if (!pn.closing) {
                if (pn.step > 0) pn.c += pn.step--;
            } else if (pn.step > 0) { // 0x40acd0 then 0x40fac0: from 21 back by 6, 5, … 1
                pn.c -= pn.step--;
            } else {
                pn.c = 0;
            }
        }
        panels_.erase(std::remove_if(panels_.begin(), panels_.end(), [](const Panel& p) { return p.closing && p.c <= 0; }),
                      panels_.end());
    }

    // CSaveBar's draw (0x4099e0): SaveBar.png at (x, 0) at alpha (W - x) × 256 / bw; its buttons
    // (CButtons for Button.dat rows 12, 23, 24) at the bar's x plus their Button.dat place.
    void draw_bar(DrawList& list, double x, int alpha) {
        const ClassicSystem& s = ao_system(game_);
        double a = std::clamp(alpha, 0, 256) / 256.0;
        if (s.parfait) { // CSaveBar (0x403af0): SaveBar.bmp; the pin's LockButton.ani 1 frame stamped on it at 0x238 (0x403b40)
            game_.draw_asset(list, "SaveBar.bmp", "SaveBar-msk.fil", x, 0, a);
            draw_ani(game_, list, "LockButton.ani", 1, game_.save_bar_pinned() ? 1 : 0, x, 0x238, a);
            for (int k = 0; k < 3; ++k) ao_button(game_, list, s, k == 0 ? 12 : k == 1 ? 23 : 24, x, 0, alpha, true, bar_glow_[k]);
            return;
        }
        game_.draw_asset(list, "SaveBar.png", "", x, 0, a);
        // Row 24's variable is the pin ([0xa8683c], value 1): its first animation while pinned.
        ao_button(game_, list, s, 12, x, 0, alpha, true, bar_glow_[0]);
        ao_button(game_, list, s, 23, x, 0, alpha, true, bar_glow_[1]);
        ao_button(game_, list, s, 24, x, 0, alpha, game_.save_bar_pinned(), bar_glow_[2]);
    }

    int button_at(const ClassicSystem& s, double px, double py) {
        static const int rows[3] = {12, 23, 24};
        for (int k = 0; k < 3; ++k)
            if (ao_button_hit(game_, s, rows[k], bar_x_, 0, px, py)) return k;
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
    void draw_item(DrawList& list, const ClassicSystem& s, int i, double x, double alpha) {
        const Item& it = items_[i];
        int slot = page() + i; // the exe's index
        double y = 35 + MenuH * i;
        if (s.parfait) return draw_parfait_item(list, s, i, slot, x, y, alpha);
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

    // Parfait's item (0x422540): SaveMenu.bmp, its number column added (blit 0x100) at 0xe0 (docked:
    // both at the bar's share, (770 - x) × 256 / 30 + 256 and × 0xe0 / 30 + 0xe0), its contents in
    // states 1-4, and under the pointer SaveMenu.bmp added again at +0x70. The numbers (0x422870):
    // SaveMenuNo.ani 0 at (+0x11, +0x19), or (+0xc / +0x15, +0x19); an autosave 2 at (+0x11, +0x13)
    // and 1's digits at +0x21.
    void draw_parfait_item(DrawList& list, const ClassicSystem& s, int i, int slot, double x, double y, double alpha) {
        const Item& it = items_[i];
        double a = alpha, na = 0xe0 / 256.0 * alpha;
        game_.draw_asset(list, "SaveMenu.bmp", "SaveMenu-msk.fil", x, y, a);
        auto digit = [&](int set, int d, double dx, double dy) {
            draw_ani(game_, list, "SaveMenuNo.ani", set, d, x + dx, y + dy, na, 0x100);
        };
        int n = slot + 1, set = 0;
        double dy = 0x19;
        if (n >= 100) {
            n -= 99;
            draw_ani(game_, list, "SaveMenuNo.ani", 2, 0, x + 0x11, y + 0x13, na, 0x100);
            set = 1, dy = 0x21;
        }
        if (n < 10) {
            digit(set, n, 0x11, dy);
        } else {
            digit(set, n / 10, 0xc, dy);
            digit(set, n % 10, 0x15, dy);
        }
        if (it.state != 0) draw_parfait_contents(list, slot, x, y, alpha);
        if (it.on > 0) game_.draw_asset(list, "SaveMenu.bmp", "SaveMenu-msk.fil", x, y, it.on / 256.0, 0x100);
        (void)s;
    }

    // Parfait's contents (0x422870): an empty slot 「<<　ＮＯ　ＤＡＴＡ　>>」 at (0x148, 0x10) in
    // 0xff6000 (type 0x10); a saved one its date "%d/%d" (or the route's name, or 「－」) right-aligned
    // at 0x52 - 5 × its bytes, y 10 (type 0x40), the comment at (0x7c, 10) (type 0x40) in its
    // character's colour, the time at (0x250, 0xf) in 0xffff00 (type 0x80).
    void draw_parfait_contents(DrawList& list, int slot, double x, double y, double alpha) {
        Json info = game_.engine().save_info(slot + 1);
        if (info.is_null()) {
            ao_text(list, "<<　ＮＯ　ＤＡＴＡ　>>", pf_style(0x10, 0xff6000, W), x + 0x148, y + 0x10, alpha);
            return;
        }
        int month = info["DateMonth"].as_int(0), day = info["DateDay"].as_int(0);
        int route = info["RouteId"].as_int(0);
        static const char* const kRouteNames[7] = {"", " 由飛", " 玲愛", "明日香", "かすり", " 恵麻", "里伽子"};
        std::string date = "－";
        uint32_t c0 = game_.char_font_colour(0, 0xffffff) & 0xffffff;
        if (month >= 1) {
            date = std::to_string(month) + "/" + std::to_string(day);
        } else if (route >= 1 && route <= 6) { // Parfait 0x422870:768 (PTR_DAT_0047908c)
            date = kRouteNames[route];
            c0 = game_.char_font_colour(route, 0xffffff) & 0xffffff;
        }
        ao_text(list, date, pf_style(0x40, c0, W), x + 0x52 - 5 * cp932_bytes(date), y + 10, alpha);
        uint32_t cc = game_.char_font_colour(info["FontColor"].as_int(-1), 0xFFFFFF) & 0xffffff;
        ao_text(list, info["Summary"].as_string(), pf_style(0x40, cc, W), x + 0x7c, y + 10, alpha);
        ao_text(list, format_time(info["Time"].as_string()), pf_style(0x80, 0xffff00, W), x + 0x250, y + 0xf, alpha);
    }

    // An item's contents (0x427ee0, a surface of the item's size drawn by 0x405090).
    void draw_contents(DrawList& list, const ClassicSystem& s, int slot, double x, double y, double alpha) {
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
            if (!pn.closing) pn.closing = true, pn.step = 6, pn.c = 21;
    }

    // CSaveInfo (0x426ff0, draw 0x426f10): a HelpChip box 340 × 140 from x 604 ± 170, kept 8 px
    // inside the screen's height, growing from 0x120 / 0x100 of its size as it fades in over 6
    // frames (c to 21); the 133 × 100 thumbnail (NoData.bmp for an empty slot) at (6, 35); texts
    // (type 0x20) of its surface at the box's corner.
    void draw_panels(DrawList& list, const ClassicSystem& s) {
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
            if (s.parfait) { // Parfait's (0x4219b2-0x421f8b)
                if (info.is_null()) {
                    ao_text(list, "<<　ＮＯ　ＤＡＴＡ　>>", pf_style(0x10, 0xff6000, 0xb4), left + 0xa2, top + (pn.docked ? 0x37 : 0x4b), a);
                    if (pn.docked)
                        ao_text(list, "※左クリックでセーブ@n　右クリックでロード", pf_style(0x10, 0x00ffff, 0xb4), left + 0xa6, top + 0x5a, a);
                    continue;
                }
                int month = info["DateMonth"].as_int(0), day = info["DateDay"].as_int(0);
                int route = info["RouteId"].as_int(0);
                static const char* const kRouteNames[7] = {"", " 由飛", " 玲愛", "明日香", "かすり", " 恵麻", "里伽子"};
                std::string date = month >= 1 ? std::to_string(month) + "月" + std::to_string(day) + "日" : "－";
                ao_text(list, date, pf_style(0x100, game_.char_font_colour(0, 0xffffff) & 0xffffff, 0xb4), left + 8, top + 6, a);
                std::string rname = (route >= 1 && route <= 6) ? kRouteNames[route] : "－";
                uint32_t rcol = (route >= 1 && route <= 6) ? (game_.char_font_colour(route, 0xffff00) & 0xffffff) : 0xffff00u;
                ao_text(list, rname, pf_style(0x100, rcol, 0xb4), left + 0x46, top + 6, a); // Parfait 0x4219b2: RouteId [0xe994fc]
                uint32_t cc = game_.char_font_colour(info["FontColor"].as_int(-1), 0xFFFFFF) & 0xffffff;
                ao_text(list, info["Summary"].as_string(), pf_style(0x100, cc, 0xb4), left + 0x98, top + 0x2e, a);
                ao_text(list, format_time(info["Time"].as_string()), pf_style(0x100, 0xffff00, 0xb4), left + 0xa4, top + 0x6a, a);
                continue;
            }
            if (info.is_null()) {
                st = ao_style(s, 0x20, 0xff6000, w);
                ao_text(list, "<<　ＮＯ　ＤＡＴＡ　>>", st, left + 162, top + (pn.docked ? 0x37 : 0x4b), a);
                if (pn.docked) { // 0x482588 (0x482560 with a pad)
                    st = ao_style(s, 0x20, 0x00ffff, 0xb4);
                    ao_text(list, "※左クリックでセーブ@n　右クリックでロード", st, left + 0xa6, top + 0x56, a);
                }
                continue;
            }
            std::string title = info["EventTitle"].as_string(); // Aozora CSaveInfo (0x4273bc): Event.dat[event_id].title (+0x04)
            if (title.empty()) title = info["Caption"].as_string();
            st = ao_style(s, 0x20, 0xffff00, w);
            ao_text(list, title.empty() ? "－" : title, st, left + 10, top + 6, a);
            // Aozora CSaveInfo::Init (0x427121): white horizontal divider line at y = top + 30 (left+8 .. right-8).
            game_.fill(list, left + 8, top + 0x1e, w - 16, 1, (static_cast<uint32_t>(a * 255) << 24) | 0xFFFFFFu);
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
            if (slot > 0x62) {
                game_.info("オートセーブ専用です", false, true);
                game_.play_system_se(3);
                return;
            }
            if (!game_.can_save()) {
                if (game_.playing_extra()) game_.info("回想モードでは使用できません", false, true);
                game_.play_system_se(3);
                return;
            }
            game_.play_system_se(1);
            game_.confirm(0, [this, slot] {
                game_.save_slot(slot + 1);
                newest_ = slot;
                ++g_thumb_version;
            }, nullptr, !docked_);
            return;
        }
        load_item(slot);
    }

    void load_item(int slot) {
        if (game_.playing_extra()) {
            game_.info("回想モードでは使用できません", false, true);
            game_.play_system_se(3);
            return;
        }
        if (game_.engine().save_info(slot + 1).is_null()) {
            game_.info(slot < 99 ? std::to_string(slot + 1) + "番にはセーブされていません"
                                 : "AUTO " + std::to_string(slot - 0x62) + "番にはセーブされていません",
                       false, true);
            game_.play_system_se(3);
            return;
        }
        game_.play_system_se(1);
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
    ClassicGlow bar_glow_[3];
    ClassicTitleBar title_;
    ClassicScrollBar scroll_;
    ClassicTabBar tabs_;
    // CNewIcon (vtable 0x4825dc; init 0x425670, update 0x425730, draw 0x4256b0, close 0x425700),
    // made by an item (0x427b90) whose slot is the last saved while the item is still at 0 or docked at
    // W - bw: NewIcon.ani 1 at (x + 0x1c, y) in the list, 0 at (x - 4, y) docked; it grows in from
    // twice its size (scale 0x200 - c × 256 / 36, alpha c / 36, c by 8 … 1 to 36), then bobs a pixel
    // every 6 frames, 3 down and 3 back; closing, it shrinks back the same way.
    struct NewIcon {
        int item = 0, anim = 0, state = 0, c = 0, step = 8, t = 0, dir = 1;
        double x = 0, y = 0;
    };
    std::vector<NewIcon> icons_;
    int newest_ = -1;

    void step_new_icons(const ClassicSystem& s) {
        for (int i = 0; i < Shown; ++i) {
            double x = items_[i].x;
            bool want = newest_ >= 0 && page() + i == newest_ && (x == 0 || x == W - s.bw);
            auto at = std::find_if(icons_.begin(), icons_.end(), [&](const NewIcon& n) { return n.item == i && n.state != 2; });
            if (want && at == icons_.end()) {
                NewIcon n;
                n.item = i;
                n.anim = x != W - s.bw ? 1 : 0;
                n.x = x != W - s.bw ? x + 0x1c : x - 4;
                n.y = 35 + MenuH * i;
                icons_.push_back(n);
            } else if (!want && at != icons_.end()) {
                at->state = 2, at->step = 8, at->c = 36;
            }
        }
        for (auto& n : icons_) {
            if (n.state == 0) {
                n.c += n.step--;
                if (n.step == 0) n.state = 1, n.c = 36;
            } else if (n.state == 1) {
                if (++n.t % 6 == 0) n.y += n.dir;
                if (n.t == 0x12) n.dir = -n.dir, n.t = 0;
            } else if (n.step > 0) {
                n.c -= n.step--;
            }
        }
        icons_.erase(std::remove_if(icons_.begin(), icons_.end(), [](const NewIcon& n) { return n.state == 2 && n.step == 0; }),
                     icons_.end());
    }

    void draw_new_icons(DrawList& list) {
        for (const auto& n : icons_) {
            int a = n.c * 256 / 36, k = 0x200 - a;
            size_t first = list.items.size();
            if (ao_system(game_).parfait) draw_ani(game_, list, "NewIcon.ani", 0, n.anim, n.x, n.y, a / 256.0); // 0x461b44
            else draw_ani(game_, list, "NewIcon.ani", n.anim, 0, n.x, n.y, a / 256.0);
            for (size_t j = first; j < list.items.size(); ++j) { // 0x4337a0: scaled about its place
                DrawItem& it = list.items[j];
                it.x = static_cast<float>(n.x + (it.x - n.x) * k / 256.0);
                it.y = static_cast<float>(n.y + (it.y - n.y) * k / 256.0);
                it.w = static_cast<float>(it.w * k / 256.0);
                it.h = static_cast<float>(it.h * k / 256.0);
            }
        }
    }

    ClassicSystemBar sys_;
    std::vector<Panel> panels_;
    int panel_item_ = -1, panel_slot_ = -1;
    int64_t frame_ = -1;
    double px_ = -1, py_ = -1;
};

} // namespace

std::unique_ptr<GameScreen> make_classic_dock_for(Game& game, std::function<void(int)> scroll) {
    auto* dock = new ClassicSaveScreen(game, true, true);
    dock->bar_scroll = std::move(scroll);
    dock->start_items_at(game.save_bar_left()); // where the play bar's items were
    return std::unique_ptr<GameScreen>(dock);
}

bool dock_bar_pointer(GameScreen* dock, int type, double x, double y, int button) {
    return dock && static_cast<ClassicSaveScreen*>(dock)->bar_pointer(type, x, y, button);
}

std::unique_ptr<GameScreen> make_classic_save_screen(Game& game, bool save) {
    return std::make_unique<ClassicSaveScreen>(game, false, save);
}
std::unique_ptr<GameScreen> make_classic_save_dock(Game& game) { return std::make_unique<ClassicSaveScreen>(game, true, true); }

} // namespace nexas
