// What the screen files share. Internal to the core.
#pragma once

#include "game.h"
#include "text.h"
#include "text_layout.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace nexas {

namespace screen_ui {

inline const double &W = ScreenSize::w, &H = ScreenSize::h;

inline TextStyle style(double size, double char_width) {
    TextStyle s;
    s.font_size = size;
    s.char_width = char_width;
    s.max_row_width = 760;
    return s;
}

// The info panels' help-chip box (ui/game_ui.cpp draw_info_chip): centred on (cx, cy), w × h,
// stretched to s / 256 of its size about the centre, at alpha.
void info_chip(Game& g, DrawList& list, int cx, int cy, int w, int h, int s, double alpha);

} // namespace screen_ui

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

inline bool inside(const Hit& h, double x, double y) { return x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h; }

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
        TextStyle s = screen_ui::style(size, size - 2);
        double w = text_width(utf8_to_utf32(text), s) + 4, h = size + 8;
        if (enabled && hot(x, y, w, h)) s.top = 0xFFFFF0C8;
        draw_text(list, text, s, x, y, enabled ? 1 : 0.45);
        hits_.push_back({x, y, w, h, std::move(click), "", enabled});
    }

    std::vector<Hit> hits_;
    double px_ = -1, py_ = -1;
};

void draw_help_chip(Game& game_, DrawList& list, const GameProfile& p, double x, double y, double w, double h, double opacity);
void draw_info_chip(Game& g, DrawList& list, const GameProfile& p, int cx, int cy, int w, int h, int s, double alpha);

// Majikoi screen factories (games/majikoi/)
std::unique_ptr<GameScreen> make_majikoi_save_screen(Game& game, bool save);
std::unique_ptr<GameScreen> make_parfait_remake_save_screen(Game& game, bool save);
std::unique_ptr<GameScreen> make_parfait_remake_config_screen(Game& game);
std::unique_ptr<GameScreen> make_majikoi_extras_screen(Game& game, int mode, int allowed, std::function<void(int, int)> play);
std::unique_ptr<GameScreen> make_majikoi_config_screen(Game& game);

} // namespace nexas
