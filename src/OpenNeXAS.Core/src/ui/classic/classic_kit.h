// Shared UI kit for the Aozora (2006) / Parfait (2005) classic generation family.
#pragma once

#include "game.h"
#include "ui/ui_shared.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace nexas {

using screen_ui::W;
using screen_ui::H;

// A Button.dat record of Aozora (180 bytes; the exe keeps it after a 0x14-byte header, 200 apart
// at [0xa33f3c]): x, y, the .ani, its animations (normal, the one when its variable differs or -1,
// the hover picture or -1; a slider's third is its track width) and the help text.
struct ClassicButton {
    int x = 0, y = 0;
    std::string ani;
    int anim[3] = {-1, -1, -1};
    std::string help;
    // Parfait: the frame of its animation, and only a hover glow (its picture is in the bar's).
    int step = 0;
    bool glow_only = false;
};

struct ClassicSystem {
    bool read = false;
    // Parfait.exe (2005) has the same CSaveMenu / CSaveBar / CScrollBar / CTitleBar / CTabBar /
    // CSystemBar design with its numbers in the code and its buttons in a table in the exe (0x46bd50,
    // 0xa0 a row: x, y, frame, type, …, variable +0x98, value +0x9c).
    bool parfait = false;
    int bw = 30;                        // +0x398 ([0xa86f18]): the save bar's width
    int text_x[3] = {-1, 64, 560};      // +0x548 / +0x54c / +0x550: progress, comment, date x
    int glow[3] = {192, 128, 0};        // +0x56c / +0x570 / +0x574 ([0xa870ec..f4]): glow RGB
    int system_bar_x = 505;             // +0x534 ([0xa870b4]): CSystemBar's x
    int extra_bar_x = 448, sound_bar_x = 500; // +0x53c / +0x540 ([0xa870bc] / [0xa870c0])
    int control_bar_x = 195, auto_bar_x = 430; // +0x530 / +0x538 ([0xa870b0] / [0xa870b8])
    int group[16][4] = {};              // +0x578 + 16 g: char width, font size, -, row gap
    std::vector<ClassicButton> buttons;
    std::vector<std::pair<int, int>> strings; // ConfigString.dat: the config texts' centres
    const ClassicButton& row(int r) const {
        static const ClassicButton none;
        return r >= 0 && r < static_cast<int>(buttons.size()) ? buttons[r] : none;
    }
};

extern bool g_parfait_text;
extern int g_decoration;
extern bool g_aozora_gradient;
extern bool g_bold_text;
extern int g_thumb_version;

int32_t le32(const std::vector<uint8_t>& d, size_t off);
const ClassicSystem& ao_system(Game& g);
int ani_frame(Game& g, const std::string& file, int anim, int step = 0);
void draw_ani(Game& g, DrawList& list, const std::string& file, int anim, int step, double x, double y,
              double opacity = 1, int aux = 0, uint32_t color = 0);
bool ani_size(Game& g, const std::string& file, int anim, double& w, double& h, double& x0, double& y0);
void clip_items(DrawList& list, size_t first, double x, double y, double w, double h);
TextStyle ao_style(const ClassicSystem& s, int type, uint32_t rgb, double max_width);
TextStyle pf_style(int type, uint32_t rgb, double max_width);
void ao_text(DrawList& list, const std::string& utf8, const TextStyle& st, double x, double y, double opacity);
int cp932_bytes(const std::string& utf8);
uint32_t glow_of(const ClassicSystem& s, int v);
int ao_var(Game& g, int var);
void set_ao_var(Game& g, int var, int v);
int pf_var(Game& g, int var);
void set_pf_var(Game& g, int var, int v);
int text_decoration(Game& g);


// A CButton's or CSlider's hover (0x402fb0 / 0x42dc50): `on` up 0x20 a frame to 0xc0 while
// hovered, then `pulse` bouncing 0 ↔ top (0xc0, a slider's 0x80) by 4; down 0x20 a frame after.
// Entering (0x402e50) and leaving (0x402e70) put the pulse back to 0.
struct ClassicGlow {
    int on = 0, pulse = 0, dir = 4, top = 0xc0;
    int on_max = 0xc0, on_step = 0x20, pulse_step = 4; // Parfait's CButton (0x405b00): to 0x80, then 0 ↔ 0x60 by 2
    bool hovered = false;
    void parfait() { on_max = 0x80, top = 0x60, pulse_step = 2, dir = 2; }
    void hover(bool h) {
        if (h != hovered) pulse = 0, dir = pulse_step;
        hovered = h;
    }
    void step() {
        if (hovered) {
            if (on >= on_max) {
                pulse += dir;
                if (pulse == 0 || pulse == top) dir = -dir;
            } else {
                on = std::min(on_max, on + on_step);
            }
        } else if (on >= 1) {
            on = std::max(0, on - on_step);
        }
    }
    int value() const { return on - pulse; }
};

// A CButton (vtable 0x4802d4; draw 0x403090) of Button.dat `row` on its parent at (px, py) whose
// alpha is a: its first animation while its variable holds its value (or it has none, or no
// second animation), else its second. Under 256 the picture alone at a; at 256 the picture, then

void ao_button(Game& g, DrawList& list, const ClassicSystem& s, int row, double px, double py, int a, bool selected,
               const ClassicGlow& gl);
bool ao_button_hit(Game& g, const ClassicSystem& s, int row, double px, double py, double mx, double my);

// CTitleBar (vtable 0x4809ec; 0x431db0, update 0x431e20, draw 0x431d00, close 0x431d90):
// TitleBar.ani animation 0 (save), 1 (load) or 2 (config) at (0, c × 35 / 36 - 35), alpha c / 36,
// c by steps of 8 … 1 to 36 and back out; at (0, 0) once in.
struct ClassicTitleBar {
    int anim = 0, state = 0, step_n = 8, c = 0;
    int frame = 0; // Parfait (0x42a2a0): TitleBar.ani's one animation, frame 0 save / 1 load / 2 config
    void close() { state = 2, step_n = 8, c = 36; }
    bool gone() const { return state == 3; }
    void step(bool instant = false) {
        if (state == 0) {
            if (instant) { state = 1, c = 36, step_n = 0; return; }
            c += step_n--;
            if (step_n == 0) state = 1, c = 36;
        } else if (state == 2) {
            if (instant) { state = 3, c = 0, step_n = 0; return; }
            c -= step_n--;
            if (step_n == 0) state = 3, c = 0;
        }
    }
    void draw(Game& g, DrawList& list) const {
        if (state == 3) return;
        if (state == 1) draw_ani(g, list, "TitleBar.ani", anim, frame, 0, 0);
        else draw_ani(g, list, "TitleBar.ani", anim, frame, 0, c * 35 / 36 - 35, c / 36.0);
    }
};

// CScrollBar (vtable 0x480464; init 0x42b5c0, update 0x42b250, draw 0x42b340, close 0x42b4f0) at
// x W - bw from y 35 to H - bw - 35: the track ScrollBar.ani 0 at the top, 1 every its height, 2 at
// the bottom; the thumb (shown × track / total + 1 high) 3, 4 repeated, 5, at track × pos / total.
// It waits a frame, slides in 6 frames (x + bw - 5 c, alpha c / 5), then pulses animations 6 / 7
// (0 ↔ 0x80 by 4) at the save bar's up / down buttons (rows 12 / 23) while pos can move that way.
struct ClassicScrollBar {
    int total = 1, shown = 1;
    // Parfait (0x46038c; 0x422ec0 / 0x423110 / 0x423200): ScrollBar.ani 0 every 16 px for the track,
    // 1's frames 0 / 1 every 16 / 2 for the thumb; the arrows animation 2 frame 0 / 1 at (0x308, 7) /
    // (0x308, 0x21d), added (blit 0x100) at the pulse.
    bool parfait = false;
    int state = 0, wait = 1, c = 0, pulse = 0, dir = 4;
    // Input (CMain 0x41313b on Button.dat row 0): a press on the bar (0x42b570: x from W - bw, y 35 to
    // H - bw - 35) above the thumb pages back, below it pages on (0x4122a0 / 0x4123c0), on it starts a
    // drag (CMain +0x124, 0x415603): pos = pos at the press + (y - y at the press) × total / track.
    bool dragging = false;
    int drag_pos = 0, drag_y = 0;
    int track(const ClassicSystem& s) const { return static_cast<int>(H) - s.bw - 70; }
    bool hit(const ClassicSystem& s, double px, double py) const {
        return state == 1 && px >= W - s.bw && px < W && py >= 35 && py < H - s.bw - 35;
    }
    // 0x42b500: 0 above the thumb (+0x7c), 2 on it (to +0x84), 1 below.
    int zone(const ClassicSystem& s, double py, int pos) const {
        int top = 35 + track(s) * pos / total, bottom = 35 + track(s) * (shown + pos) / total + 1;
        if (py < top) return 0;
        return py <= bottom ? 2 : 1;
    }
    int drag_to(const ClassicSystem& s, double py) const {
        return drag_pos + (static_cast<int>(py) - drag_y) * total / std::max(1, track(s));
    }
    void draw_parfait(Game& g, DrawList& list, const ClassicSystem& s, int pos) const;
    void close() { state = 2; }
    bool gone() const { return state == 2 && c <= 0; }
    void step(bool instant = false) {
        if (state == 0) {
            if (instant) { wait = 0, c = 6, state = 1; return; }
            if (wait > 0) --wait;
            else if (++c == 6) state = 1;
        } else if (state == 1) {
            pulse += dir;
            if (pulse == 0 || pulse == 0x80) dir = -dir;
        } else if (c > 0) {
            if (instant) c = 0;
            else --c;
        }
    }
    void draw(Game& g, DrawList& list, const ClassicSystem& s, int pos, double bar_x) const {
        if (c <= 0 && state != 1) return;
        if (parfait) return draw_parfait(g, list, s, pos);
        double x0 = W - s.bw, top = 35, h = H - s.bw - 35 - top;
        double dx = state == 1 ? 0 : s.bw - 5.0 * c;
        double a = state == 1 ? 1.0 : std::min(1.0, c / 5.0);
        auto piece_h = [&](int anim) {
            double w, ph, ax, ay;
            return ani_size(g, "ScrollBar.ani", anim, w, ph, ax, ay) ? ph : 10.0;
        };
        auto column = [&](int first, double y0, double len) {
            draw_ani(g, list, "ScrollBar.ani", first, 0, x0 + dx, y0, a);
            double step_h = piece_h(first + 1);
            for (double py = piece_h(first); py < len - piece_h(first + 2); py += step_h)
                draw_ani(g, list, "ScrollBar.ani", first + 1, 0, x0 + dx, y0 + py, a);
            draw_ani(g, list, "ScrollBar.ani", first + 2, 0, x0 + dx, y0 + len - piece_h(first + 2), a);
        };
        column(0, top, h);
        column(3, top + static_cast<int>(h * pos) / total, static_cast<int>(shown * h) / total + 1);
        if (state != 1) return;
        double pa = pulse / 256.0;
        const ClassicButton& up = s.row(12);
        const ClassicButton& down = s.row(23);
        if (pos != 0) draw_ani(g, list, "ScrollBar.ani", 6, 0, bar_x + up.x, up.y, pa);
        if (pos != total - shown) draw_ani(g, list, "ScrollBar.ani", 7, 0, bar_x + down.x, down.y, pa);
    }
};

// A menu's scroll bar input: true when the event was the bar's. set(pos) takes the new position
// (kept in range by the menu); up / down are the page steps.
template <class Set>
bool scroll_bar_input(Game& g, ClassicScrollBar& sb, int type, double x, double y, int button, int pos, int up, int down, Set set) {
    const ClassicSystem& s = ao_system(g);
    if (type == 2 && button == 0) {
        bool was = sb.dragging;
        sb.dragging = false;
        return was;
    }
    if (type == 0 && sb.dragging) {
        set(sb.drag_to(s, y));
        return true;
    }
    if (type != 1 || button != 0 || !sb.hit(s, x, y)) return false;
    switch (sb.zone(s, y, pos)) {
    case 0: set(pos - up); break;
    case 1: set(pos + down); break;
    default: sb.dragging = true, sb.drag_pos = pos, sb.drag_y = static_cast<int>(y); break;
    }
    return true;
}

// CTabBar (vtable 0x4818cc; init 0x431af0, show 0x431c20, update 0x431b40, draw 0x431bb0, close
// 0x431be0): TabBar.ani animation 1 with rows 35-39 for the save list, 0 with rows 31-34 for the
// config, at (x, H - bw - 35); x 5 px a frame from -bw to 0 once shown and back, alpha (x + bw) ×
// 256 / bw. Closing takes its buttons away at once.
struct ClassicTabBar {
    int anim = 0, first = 31, last = 34;
    int frame = 0; // Parfait (0x404090): TabBar.ani frame 1 save / 0 config / 2 extras
    double x = -30;
    bool shown = false, buttons = false;
    ClassicGlow glow[8];
    void show() { shown = buttons = true; }
    void close() { shown = buttons = false; }
    bool gone(const ClassicSystem& s) const { return !shown && x <= -s.bw; }
    int alpha(const ClassicSystem& s) const { return static_cast<int>((x + s.bw) * 256 / s.bw); }
    double y(const ClassicSystem& s) const { return H - s.bw - 35; }
    void step(const ClassicSystem& s, bool instant = false) {
        if (instant) x = shown ? 0.0 : static_cast<double>(-s.bw);
        else x = shown ? std::min(0.0, x + 5) : std::max<double>(-s.bw, x - 5);
        for (auto& gl : glow) gl.step();
    }
    void draw(Game& g, DrawList& list, const ClassicSystem& s) const {
        if (!shown && x <= -s.bw) return;
        draw_ani(g, list, "TabBar.ani", anim, frame, x, y(s), alpha(s) / 256.0);
        if (buttons)
            for (int r = first; r <= last; ++r) ao_button(g, list, s, r, x, y(s), alpha(s), true, glow[r - first]);
    }
    int hit(Game& g, const ClassicSystem& s, double mx, double my) const {
        if (!buttons) return -1;
        for (int r = first; r <= last; ++r)
            if (ao_button_hit(g, s, r, x, y(s), mx, my)) return r;
        return -1;
    }
};

// CSystemBar (vtable 0x4816ec; init 0x431a20, update 0x4319a0, draw 0x4099e0): SystemBar.png at
// (System.dat +0x534, y), y 5 px a frame between H and H - bw, alpha ((H - y - bw) × 256) / bw +
// 256; its buttons rows 25 (title), 26 (exit), 27 (close the menu). Shown with the tab bar
// (0x42db20), hidden when the menu closes (0x42e0a0).
struct ClassicSystemBar {
    double y = 600;
    bool shown = false;
    ClassicGlow glow[3];
    int alpha(const ClassicSystem& s) const { return static_cast<int>(((H - y - s.bw) * 256) / s.bw + 256); }
    bool gone() const { return !shown && y >= H; }
    void step(const ClassicSystem& s, bool instant = false) {
        if (instant) y = shown ? static_cast<double>(H - s.bw) : static_cast<double>(H);
        else y = shown ? std::max<double>(H - s.bw, y - 5) : std::min<double>(H, y + 5);
        for (auto& gl : glow) gl.step();
    }
    void draw(Game& g, DrawList& list, const ClassicSystem& s) const {
        if (y >= H) return;
        int a = alpha(s);
        g.draw_asset(list, s.parfait ? "SystemBar.bmp" : "SystemBar.png", s.parfait ? "SystemBar-msk.fil" : "", s.system_bar_x, y,
                     std::clamp(a, 0, 256) / 256.0);
        for (int k = 0; k < 3; ++k) ao_button(g, list, s, 25 + k, s.system_bar_x, y, a, true, glow[k]);
    }
    int hit(Game& g, const ClassicSystem& s, double mx, double my) const {
        if (!shown) return -1;
        for (int k = 0; k < 3; ++k)
            if (ao_button_hit(g, s, 25 + k, s.system_bar_x, y, mx, my)) return 25 + k;
        return -1;
    }
};

// The hovers of a bar's buttons: each glow follows whether `row` is the one under the pointer,

void hover_glows(Game& g, ClassicGlow* glows, int first, int count, int row);
void ao_message_box(Game& g, DrawList& list, const std::string& utf8, int fade);

struct ClassicBinding {
    int row, var, value;
};

std::unique_ptr<GameScreen> make_classic_dock_for(Game& game, std::function<void(int)> scroll);
bool dock_bar_pointer(GameScreen* dock, int type, double x, double y, int button);

} // namespace nexas
