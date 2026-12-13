// Parfait config screen (Parfait.exe CConfigMenu 0x407e60 / table 0x46bd50).
#include "ui/classic/classic_kit.h"

#include <cstdio>

namespace nexas {

using namespace screen_ui;

namespace {

// --- Parfait's config (CConfigMenu: init 0x408850, update 0x408c20, draw 0x408c80, close 0x408fc0;
// its controls 0x408e00) ---
//
// One picture, ConfigMenu.bmp (770 × 2460, with ConfigMenu-msk.fil), at (x, 35 - scroll) inside
// y 35-535; its controls are rows 0xab-0x136 of the exe's button table (0x46bd50, 0xa0 a row: x, y,
// frame, type; variable +0x98 ([0xe9xxxx], the low half below), value +0x9c). Type 0xa is an
// option, on while its variable holds its value; 0xb a check box, 0xc a radio button, 0xd a slider
// (the frame is its width); the rest are plain buttons. The picture has every option painted lit:
// 0x408850 stamps an option that is off with its ConfigMenuButton.ani frame at colour × 0x80
// (blit 0x10), a check that is on with CheckButton.ani frame 1 at x + 10 (x + 5 for the voices),
// the radio that is on with RadioButton.ani frame 1 at x + 5.
struct PfRow {
    int row, x, y, frame, type, var, value;
};
constexpr PfRow kPfRows[] = {
    {0xab, 310, 70, 0, 0xa, 0xa680, 1}, {0xac, 510, 70, 1, 0xa, 0xa680, 0}, {0xad, 310, 100, 31, 0xa, 0xa6b8, 1},
    {0xae, 510, 100, 32, 0xa, 0xa6b8, 0}, {0xaf, 270, 130, 2, 0xa, 0xaf0c, 0}, {0xb0, 410, 130, 3, 0xa, 0xaf0c, 1},
    {0xb1, 550, 130, 4, 0xa, 0xaf0c, 2}, {0xb2, 310, 160, 5, 0xa, 0xa684, 1}, {0xb3, 510, 160, 6, 0xa, 0xa684, 0},
    {0xb4, 310, 190, 7, 0xa, 0xa6a4, 1}, {0xb5, 510, 190, 8, 0xa, 0xa6a4, 0}, {0xb6, 310, 220, 7, 0xa, 0xa698, 1},
    {0xb7, 510, 220, 8, 0xa, 0xa698, 0}, {0xb8, 310, 250, 7, 0xa, 0xa69c, 1}, {0xb9, 510, 250, 8, 0xa, 0xa69c, 0},
    {0xba, 310, 280, 7, 0xa, 0xa6a8, 1}, {0xbb, 510, 280, 8, 0xa, 0xa6a8, 0}, {0xbc, 310, 880, 9, 0xa, 0xa688, 0},
    {0xbd, 510, 880, 10, 0xa, 0xa688, 1}, {0xbe, 310, 910, 11, 0xa, 0xa6b0, 1}, {0xbf, 510, 910, 12, 0xa, 0xa6b0, 0},
    {0xc0, 270, 1060, 13, 0xa, 0xaef0, 0}, {0xc1, 410, 1060, 14, 0xa, 0xaef0, 1},
    {0xc2, 550, 1060, 15, 0xa, 0xaef0, 2}, {0xc3, 310, 1090, 11, 0xa, 0xa6c0, 1},
    {0xc4, 510, 1090, 12, 0xa, 0xa6c0, 0}, {0xc5, 310, 1120, 11, 0xa, 0xa6bc, 1},
    {0xc6, 510, 1120, 12, 0xa, 0xa6bc, 0}, {0xc7, 310, 400, 16, 0xa, 0xa6c4, 0},
    {0xc8, 510, 400, 17, 0xa, 0xa6c4, 1}, {0xc9, 310, 430, 16, 0xa, 0xa6c8, 0}, {0xca, 510, 430, 17, 0xa, 0xa6c8, 1},
    {0xcb, 310, 460, 16, 0xa, 0xa6cc, 0}, {0xcc, 510, 460, 17, 0xa, 0xa6cc, 1}, {0xcd, 310, 490, 16, 0xa, 0xa6d0, 0},
    {0xce, 510, 490, 17, 0xa, 0xa6d0, 1}, {0xcf, 270, 2260, 18, 0xa, 0xaef4, 1},
    {0xd0, 410, 2260, 19, 0xa, 0xaef4, 2}, {0xd1, 550, 2260, 20, 0xa, 0xaef4, 4},
    {0xd2, 270, 2290, 18, 0xa, 0xaef8, 1}, {0xd3, 410, 2290, 19, 0xa, 0xaef8, 2},
    {0xd4, 550, 2290, 20, 0xa, 0xaef8, 4}, {0xd5, 270, 2320, 18, 0xa, 0xaefc, 1},
    {0xd6, 410, 2320, 19, 0xa, 0xaefc, 2}, {0xd7, 550, 2320, 20, 0xa, 0xaefc, 4},
    {0xd8, 270, 2350, 18, 0xa, 0xaf00, 1}, {0xd9, 410, 2350, 19, 0xa, 0xaf00, 2},
    {0xda, 550, 2350, 20, 0xa, 0xaf00, 4}, {0xdb, 270, 2380, 18, 0xa, 0xaf04, 1},
    {0xdc, 410, 2380, 19, 0xa, 0xaf04, 2}, {0xdd, 550, 2380, 20, 0xa, 0xaf04, 4},
    {0xde, 270, 2410, 18, 0xa, 0xaf08, 1}, {0xdf, 410, 2410, 19, 0xa, 0xaf08, 2},
    {0xe0, 550, 2410, 20, 0xa, 0xaf08, 4}, {0xe1, 310, 550, 21, 0xa, 0xa6d4, 1},
    {0xe2, 510, 550, 22, 0xa, 0xa6d4, 0}, {0xe3, 310, 580, 21, 0xa, 0xa6d8, 1}, {0xe4, 510, 580, 22, 0xa, 0xa6d8, 0},
    {0xe5, 310, 610, 21, 0xa, 0xa6dc, 1}, {0xe6, 510, 610, 22, 0xa, 0xa6dc, 0}, {0xe7, 310, 640, 21, 0xa, 0xa6e0, 1},
    {0xe8, 510, 640, 22, 0xa, 0xa6e0, 0}, {0xe9, 310, 670, 21, 0xa, 0xa6e4, 1}, {0xea, 510, 670, 22, 0xa, 0xa6e4, 0},
    {0xeb, 310, 700, 21, 0xa, 0xa6e8, 1}, {0xec, 510, 700, 22, 0xa, 0xa6e8, 0}, {0xed, 635, 1180, 23, 0xa, 0x0, 0},
    {0xee, 635, 1210, 23, 0xa, 0x0, 0}, {0xef, 635, 1240, 23, 0xa, 0x0, 0}, {0xf0, 635, 1270, 23, 0xa, 0x0, 0},
    {0xf1, 635, 1300, 23, 0xa, 0x0, 0}, {0xf2, 635, 1330, 23, 0xa, 0x0, 0}, {0xf3, 635, 1360, 23, 0xa, 0x0, 0},
    {0xf4, 635, 1390, 23, 0xa, 0x0, 0}, {0xf5, 635, 1420, 23, 0xa, 0x0, 0}, {0xf6, 410, 2020, 26, 0xa, 0x0, 0},
    {0xf7, 410, 2050, 26, 0xa, 0x0, 0}, {0xf8, 410, 2080, 26, 0xa, 0x0, 0}, {0xf9, 410, 2140, 26, 0xa, 0x0, 0},
    {0xfa, 410, 2170, 26, 0xa, 0x0, 0}, {0xfb, 410, 2200, 26, 0xa, 0x0, 0}, {0xfc, 60, 1690, 28, 0xb, 0xa68c, 0},
    {0xfd, 60, 1720, 28, 0xb, 0xa690, 0}, {0xfe, 60, 310, 28, 0xb, 0xa6ec, 0}, {0xff, 60, 340, 28, 0xb, 0xa6f0, 0},
    {0x100, 60, 940, 28, 0xb, 0xa6ac, 0}, {0x101, 60, 970, 28, 0xb, 0xa6b4, 0},
    {0x102, 65, 1780, 27, 0xb, 0xa640, 0}, {0x103, 170, 1780, 27, 0xb, 0xa644, 0},
    {0x104, 275, 1780, 27, 0xb, 0xa648, 0}, {0x105, 380, 1780, 27, 0xb, 0xa64c, 0},
    {0x106, 485, 1780, 27, 0xb, 0xa650, 0}, {0x107, 590, 1780, 27, 0xb, 0xa654, 0},
    {0x108, 65, 1810, 27, 0xb, 0xa658, 0}, {0x109, 170, 1810, 27, 0xb, 0xa65c, 0},
    {0x10a, 275, 1810, 27, 0xb, 0xa660, 0}, {0x10b, 380, 1810, 27, 0xb, 0xa664, 0},
    {0x10c, 65, 1870, 27, 0xc, 0xaf3c, 1}, {0x10d, 170, 1870, 27, 0xc, 0xaf3c, 2},
    {0x10e, 275, 1870, 27, 0xc, 0xaf3c, 3}, {0x10f, 380, 1870, 27, 0xc, 0xaf3c, 4},
    {0x110, 485, 1870, 27, 0xc, 0xaf3c, 5}, {0x111, 590, 1870, 27, 0xc, 0xaf3c, 6},
    {0x112, 65, 1900, 27, 0xc, 0xaf3c, 0}, {0x113, 295, 1030, 24, 0xa, 0x0, 0}, {0x114, 630, 1030, 25, 0xa, 0x0, 0},
    {0x115, 310, 1550, 350, 0xd, 0xaec0, 0}, {0x116, 310, 1580, 350, 0xd, 0xaec4, 0},
    {0x117, 310, 1610, 350, 0xd, 0xaec8, 0}, {0x118, 310, 1640, 350, 0xd, 0xaecc, 0},
    {0x119, 310, 1670, 350, 0xd, 0xaed0, 0}, {0x11a, 310, 830, 350, 0xd, 0xaed4, 0},
    {0x11b, 310, 860, 350, 0xd, 0xaed8, 0}, {0x11c, 180, 1190, 120, 0xd, 0xae1c, 0},
    {0x11d, 340, 1190, 120, 0xd, 0xae20, 0}, {0x11e, 500, 1190, 120, 0xd, 0xae24, 0},
    {0x11f, 180, 1220, 120, 0xd, 0xae28, 0}, {0x120, 340, 1220, 120, 0xd, 0xae2c, 0},
    {0x121, 500, 1220, 120, 0xd, 0xae30, 0}, {0x122, 180, 1250, 120, 0xd, 0xae34, 0},
    {0x123, 340, 1250, 120, 0xd, 0xae38, 0}, {0x124, 500, 1250, 120, 0xd, 0xae3c, 0},
    {0x125, 180, 1280, 120, 0xd, 0xae40, 0}, {0x126, 340, 1280, 120, 0xd, 0xae44, 0},
    {0x127, 500, 1280, 120, 0xd, 0xae48, 0}, {0x128, 180, 1310, 120, 0xd, 0xae4c, 0},
    {0x129, 340, 1310, 120, 0xd, 0xae50, 0}, {0x12a, 500, 1310, 120, 0xd, 0xae54, 0},
    {0x12b, 180, 1340, 120, 0xd, 0xae58, 0}, {0x12c, 340, 1340, 120, 0xd, 0xae5c, 0},
    {0x12d, 500, 1340, 120, 0xd, 0xae60, 0}, {0x12e, 180, 1370, 120, 0xd, 0xae64, 0},
    {0x12f, 340, 1370, 120, 0xd, 0xae68, 0}, {0x130, 500, 1370, 120, 0xd, 0xae6c, 0},
    {0x131, 180, 1400, 120, 0xd, 0xae70, 0}, {0x132, 340, 1400, 120, 0xd, 0xae74, 0},
    {0x133, 500, 1400, 120, 0xd, 0xae78, 0}, {0x134, 180, 1430, 120, 0xd, 0xae7c, 0},
    {0x135, 340, 1430, 120, 0xd, 0xae80, 0}, {0x136, 500, 1430, 120, 0xd, 0xae84, 0},
};

class ParfaitConfigScreen : public GameScreen {
public:
    explicit ParfaitConfigScreen(Game& game) : GameScreen(game) {
        const ClassicSystem& s = ao_system(game);
        int w = 0, h = 0;
        AssetRef ref = game.engine().find("ConfigMenu.bmp", {"System"});
        total_ = ref.valid() && game.engine().size_of(ref, w, h) ? h : 2460;
        scroll() = std::clamp(scroll(), 0, std::max(0, total_ - Shown));
        // 0x408c20: the menu's 通常 / 瞬間 effect ([0xe9a6d0]) puts it straight in.
        x_ = pf_var(game, 0xa6d0) ? 0 : -0x30;
        title_.anim = 0, title_.frame = 2;
        scroll_bar_.parfait = true;
        scroll_bar_.total = total_, scroll_bar_.shown = Shown;
        tabs_.anim = 0, tabs_.frame = 0, tabs_.first = 31, tabs_.last = 34, tabs_.x = -s.bw;
        for (auto& gl : tabs_.glow) gl.parfait();
        for (auto& gl : sys_.glow) gl.parfait();
        bar_ = make_classic_dock_for(game, [this](int d) { move(d); });
        bar_x_ = game.save_bar_left();
        for (const auto& r : kPfRows) {
            if (r.type == 0xe) continue;
            ClassicGlow& gl = glows_[r.row];
            if (r.type == 0xd) gl.top = 0x80; // CSlider 0x424ee0: to 0xc0 by 0x20, then 0 ↔ 0x80 by 4
            else gl.parfait();                // CButton 0x405b00
        }
        game.play_system_se(4); // Parfait CConfigMenu::Open (0x408e00:1136): SystemSE_Menu (4)
    }

    bool backdrop() const override { return true; }

    void begin_close() override {
        if (state_ == 3 || state_ == 0) return;
        state_ = 3; // 0x408fc0
        game_.hide_help();
        title_.close();
        scroll_bar_.close();
        tabs_.close();
        sys_.shown = false;
        drag_ = -1;
        game_.save_settings();
    }
    bool closed() const override {
        const ClassicSystem& s = ao_system(game_);
        return state_ == 0 && title_.gone() && scroll_bar_.gone() && tabs_.gone(s) && sys_.gone();
    }

    void draw(DrawList& list) override {
        tick();
        g_decoration = pf_var(game_, 0xaef0);
        const ClassicSystem& s = ao_system(game_);
        int a = alpha();
        double op = std::clamp(a, 0, 256) / 256.0;
        double y0 = 35 - scroll();
        size_t first = list.items.size();
        game_.draw_asset(list, "ConfigMenu.bmp", "ConfigMenu-msk.fil", x_, y0, op);
        for (const auto& r : kPfRows) draw_stamp(list, r, y0, op);
        if (state_ == 2)
            for (const auto& r : kPfRows) draw_control(list, r, y0);
        else if (state_ == 1)
            for (const auto& r : kPfRows)
                if (r.type == 0xd) draw_knob(list, r, y0, op); // 0x424f40 while the menu moves: the knob at its alpha
        draw_strings(list, y0, op);
        clip_items(list, first, 0, 35, W, Shown);

        if (auto* dock = bar_.get()) dock->draw_docked(list, bar_x_, std::clamp((W - bar_x_) / s.bw, 0.0, 1.0));
        scroll_bar_.draw(game_, list, s, scroll(), bar_x_);
        title_.draw(game_, list);
        tabs_.draw(game_, list, s);
        sys_.draw(game_, list, s);
        ao_message_box(game_, list, box_text_, box_fade_);
    }

    // A key being set (rows 0xf6-0xfb, CKeyConfig vtable 0x4609ec): as Aozora's.
    bool key(const std::string& name) override {
        if (capture_ < 0) {
            if (state_ != 2) return false;
            if (name == "Escape" || name == "Back" || name == "Backspace" || name == game_.settings().key(Settings::KeyB)) {
                game_.play_system_se(2);
                close();
                return true;
            }
            if (name == "PageUp") { scroll() = std::max(0, scroll() - 400); return true; }
            if (name == "PageDown") { scroll() = std::min(std::max(0, total_ - Shown), scroll() + Shown); return true; }
            if (name == "Up") { move(-1); return true; }
            if (name == "Down") { move(1); return true; }
            return false;
        }
        if (name == "Escape") {
            cancel_capture();
            return true;
        }
        if (capture_ > 0xf8) return true; // the pad's rows wait for a pad button
        Settings& st = game_.settings();
        int k = capture_ - 0xf6;
        std::string old = st.key(Settings::KeyA + k);
        for (int j = 0; j < 3; ++j)
            if (j != k && st.key(Settings::KeyA + j) == name) st.keys[Settings::KeyA + j] = old;
        st.keys[Settings::KeyA + k] = name;
        capture_ = -1;
        game_.apply_settings();
        return true;
    }

    void pointer(int type, double x, double y, int button) override {
        if (state_ == 3 || state_ == 0) return;
        const ClassicSystem& s = ao_system(game_);
        if (type == 2) drag_ = -1;
        if (drag_ >= 0 && type == 0) {
            drag_to(*drag_row_, x);
            return;
        }
        if (capture_ >= 0) {
            if (type == 1 && button == 1) cancel_capture();
            return;
        }
        // The bar pages 400 (0x412xxx: DAT_00e9aeac -= 400) and the wheel 0x50.
        if (state_ == 2 && scroll_bar_input(game_, scroll_bar_, type, x, y, button, scroll(), 400, Shown,
                                            [this](int v) { scroll() = std::clamp(v, 0, std::max(0, total_ - Shown)); }))
            return;
        int tab = tabs_.hit(game_, s, x, y), sys = sys_.hit(game_, s, x, y);
        hover_glows(game_, tabs_.glow, 31, 4, tab);
        hover_glows(game_, sys_.glow, 25, 3, sys);
        bool on_bar = bar_ && dock_bar_pointer(bar_.get(), type, x, y, button);
        const PfRow* row = (tab >= 0 || sys >= 0 || on_bar || state_ != 2) ? nullptr : control_at(x, y);
        for (auto& [r, gl] : glows_) {
            bool on = row && row->row == r;
            if (on && !gl.hovered) game_.play_system_se(0); // Parfait 0x413840: hover plays SystemSE_Cursor
            gl.hover(on);
        }
        if (type == 0 && !on_bar) {
            std::string help;
            if (tab >= 0) help = s.row(tab).help;
            else if (sys >= 0) help = s.row(sys).help;
            else if (row) help = pf_config_help(row->row);
            if (!help.empty()) game_.show_help(help, x, y);
            else game_.hide_help();
        }
        if (type != 1 || on_bar) return;
        if (button == 1) {
            game_.play_system_se(2); // Parfait 0x411c90:970: right-click closes with SystemSE_Cancel
            return close();
        }
        if (button != 0) return;
        if (tab >= 0) { // rows 0x96-0x99: the scroll from 0x478190 (0 / 720 / 1440 / 1920)
            game_.play_system_se(1);
            static const int top[4] = {0, 720, 1440, 1920};
            scroll() = std::clamp(top[tab - 31], 0, std::max(0, total_ - Shown));
            return;
        }
        if (sys >= 0) {
            game_.play_system_se(1);
            if (sys == 25) game_.run_bar_action(Game::BarAction::Title);
            else if (sys == 26) game_.run_bar_action(Game::BarAction::Exit);
            else close();
            return;
        }
        if (row) click(*row, x);
    }

    void wheel(double dy) override {
        if (state_ != 2) return;
        move(dy > 0 ? -1 : 1);
    }

private:
    static constexpr int Shown = 500; // the clip 35-535 (0x408c80)
    int& scroll() { return game_.settings().config_scroll; } // [0xe9aeac]
    int scroll() const { return game_.settings().config_scroll; }
    void move(int d) { scroll() = std::clamp(scroll() + 0x50 * d, 0, std::max(0, total_ - Shown)); }

    int alpha() const { return state_ == 2 ? 256 : (static_cast<int>(x_) << 8) / 0x30 + 0x100; }

    void tick() {
        int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = frame;
        for (int n = 0; frame_ < frame && n < 120; ++n) ++frame_, step();
        frame_ = frame;
    }
    void step() {
        const ClassicSystem& s = ao_system(game_);
        bool instant = pf_var(game_, 0xa6d0) != 0;
        if (state_ == 1) {
            x_ = instant ? 0 : x_ + 6;
            if (x_ >= 0) x_ = 0, state_ = 2;
        } else if (state_ == 3) {
            x_ = instant ? -0x30 : x_ - 6;
            if (x_ <= -0x30) x_ = -0x30, state_ = 0;
        }
        if (state_ == 2 && !tabs_.shown && !tabs_.buttons) tabs_.show(), sys_.shown = true;
        double to = state_ == 3 || state_ == 0 ? W : W - s.bw;
        if (instant) bar_x_ = to;
        else bar_x_ = bar_x_ < to ? std::min(to, bar_x_ + 5) : std::max(to, bar_x_ - 5);
        title_.step(instant);
        scroll_bar_.step(instant);
        tabs_.step(s, instant);
        sys_.step(s, instant);
        for (auto& [r, gl] : glows_) gl.step();
        box_fade_ = std::clamp(box_fade_ + (capture_ >= 0 ? 1 : -1), 0, 6);
    }

    void cancel_capture() {
        capture_ = -1;
        game_.play_system_se(2);
    }

    // Parfait.exe 0x408e00 has a bug (cmp esi, 0x476bb4) giving rows 0x118/0x119 (SystemSE/SystemVoice)
    // range 0x20 even though their defaults & volume formulas use 0x40 (>> 6). Use 0x40 so 0..100% works cleanly.
    static int range_of(const PfRow& r) { return r.row <= 0x119 ? 0x40 : r.row <= 0x11b ? 0x20 : 0x10; }

    // A colour slider's value: 0-16 of group (row - 0x11c) / 3's channel, the exe's default (0x460450).
    int colour_value(int g, int k) const {
        auto& sl = game_.settings().sliders;
        auto it = sl.find(200 + 4 * g + k);
        if (it != sl.end()) return static_cast<int>(std::lround(it->second * 16));
        auto colors = game_.engine().font_colors();
        if (g >= static_cast<int>(colors.size())) return 16;
        return k == 0 ? colors[g].r : k == 1 ? colors[g].g : colors[g].b;
    }
    int value_of(const PfRow& r) const {
        if (r.row >= 0x11c) return colour_value((r.row - 0x11c) / 3, (r.row - 0x11c) % 3);
        if (r.var == 0) return 0;
        int v = pf_var(const_cast<Game&>(game_), r.var);
        return r.type == 0xd ? std::clamp(v, 0, range_of(r)) : v; // 0x424e50 keeps it in range
    }
    bool on(const PfRow& r) const {
        if (r.type == 0xb) return value_of(r) != 0;
        return value_of(r) == r.value;
    }

    void draw_stamp(DrawList& list, const PfRow& r, double y0, double op) {
        double x = x_ + r.x, y = y0 + r.y;
        if (r.type == 0xa && r.var != 0 && !on(r)) {
            draw_ani(game_, list, "ConfigMenuButton.ani", 0, r.frame, x, y, (0x80 / 256.0) * op, 0x10);
        } else if (r.type == 0xb && on(r)) {
            draw_ani(game_, list, "CheckButton.ani", 0, 1, x + (r.row >= 0x102 ? 5 : 10), y, op);
        } else if (r.type == 0xc && on(r)) {
            draw_ani(game_, list, "RadioButton.ani", 0, 1, x + 5, y, op);
        }
    }

    // CSlider's knob (0x424f40): Slider.ani 0 at x + width × value / range, then added at its glow.
    void draw_knob(DrawList& list, const PfRow& r, double y0, double op) {
        double kx = x_ + r.x + r.frame * value_of(r) / range_of(r), ky = y0 + r.y;
        draw_ani(game_, list, "Slider.ani", 0, 0, kx, ky, op);
    }
    void draw_control(DrawList& list, const PfRow& r, double y0) {
        if (r.type == 0xe) return;
        const ClassicGlow& gl = glows_[r.row];
        if (r.type == 0xd) {
            draw_knob(list, r, y0, 1);
            double kx = x_ + r.x + r.frame * value_of(r) / range_of(r);
            if (gl.value() > 0) draw_ani(game_, list, "Slider.ani", 0, 0, kx, y0 + r.y, gl.value() / 256.0, 0x100);
            return;
        }
        // CButton (0x405b50): its ConfigMenuButton.ani frame added at the glow.
        if (gl.value() > 0) draw_ani(game_, list, "ConfigMenuButton.ani", 0, r.frame, x_ + r.x, y0 + r.y, gl.value() / 256.0, 0x100);
    }

    // The texts (0x409030, 16 surfaces drawn by 0x4086b0 at 0x460570's places): the keyboard's
    // A / B / C keys and the pad's "BUTTON%d" (120 wide), the font's name (180), the characters'
    // names in their colours (100); type 0x200, centred: (width - 7 × bytes) / 2.
    void draw_strings(DrawList& list, double y0, double op) {
        static const int place[16][2] = {{410, 2020}, {410, 2050}, {410, 2080}, {410, 2140}, {410, 2170}, {410, 2200},
                                         {380, 1030}, {40, 1180},  {40, 1210},  {40, 1240},  {40, 1270},  {40, 1300},
                                         {40, 1330},  {40, 1360},  {40, 1390},  {40, 1420}};
        auto colors = game_.engine().font_colors();
        for (int i = 0; i < 16; ++i) {
            std::string text;
            uint32_t rgb = 0xffffff;
            int width = i < 6 ? 120 : i == 6 ? 180 : 100;
            if (i < 3) text = game_.settings().key(Settings::KeyA + i);
            else if (i < 6) {
                auto& o = game_.settings().options;
                auto it = o.find(0x30000 + i - 3);
                text = "BUTTON" + std::to_string((it != o.end() ? it->second : i - 3) + 1);
            } else if (i == 6) text = game_.settings().font;
            else if (i - 7 < static_cast<int>(colors.size())) {
                int g = i - 7;
                auto ch = [&](int k) { return static_cast<uint32_t>(std::min(255, colour_value(g, k) * 16)); };
                text = colors[g].name;
                rgb = ch(0) << 16 | ch(1) << 8 | ch(2);
                if (rgb == 0) rgb = 1;
            }
            if (text.empty()) continue;
            double tx = x_ + place[i][0] + ((width - 7 * cp932_bytes(text)) >> 1);
            ao_text(list, text, pf_style(0x200, rgb, W), tx, y0 + place[i][1], op);
        }
    }

    // A control under the pointer: inside y 0x1e-0x217 (0x405cb0 / 0x425250); a slider's track
    // ± 6 / ± 12, a button its frame.
    const PfRow* control_at(double mx, double my) const {
        if (my < 0x1e || my >= 0x217) return nullptr;
        double y0 = 35 - scroll();
        for (const auto& r : kPfRows) {
            double rx = x_ + r.x, ry = y0 + r.y;
            if (r.type == 0xe) continue;
            if (r.type == 0xd) {
                if (mx >= rx - 6 && mx < rx + r.frame + 6 && my >= ry - 12 && my < ry + 12) return &r;
                continue;
            }
            int f = ani_frame(const_cast<Game&>(game_), "ConfigMenuButton.ani", 0, r.frame);
            double x0, y0f, x1, y1;
            if (f < 0 || !const_cast<Game&>(game_).spm_rect("ConfigMenuButton.ani", f, x0, y0f, x1, y1)) continue;
            if (mx >= rx + x0 && mx < rx + x1 && my >= ry + y0f && my < ry + y1) return &r;
        }
        return nullptr;
    }

    // Parfait's CSlider::drag (0x425330 -> 0x425380): ((width / range) / 2 + x - track_x) * range / width, clamped 0..range.
    void drag_to(const PfRow& r, double mx) {
        int range = range_of(r), w = std::max(1, r.frame);
        int v = std::clamp((w / range / 2 + static_cast<int>(mx - (x_ + r.x))) * range / w, 0, range);
        set_value(r, v);
    }

    void set_value(const PfRow& r, int v) {
        if (r.row >= 0x11c) {
            int g = (r.row - 0x11c) / 3, k = (r.row - 0x11c) % 3;
            game_.settings().sliders[200 + 4 * g + k] = v / 16.0;
        } else if (r.var != 0) {
            set_pf_var(game_, r.var, v);
        }
        game_.apply_settings();
    }

    // A click (0x414xxx, rows 0xab-0x136).
    void click(const PfRow& r, double mx) {
        if (r.type == 0xd) {
            drag_ = r.row;
            drag_row_ = &r;
            drag_to(r, mx);
            return;
        }
        if (r.row == 0x113 || r.row == 0x114) { // Parfait 0x4143c0:2436-2570: 0x113 left=prev (-1), 0x114 right=next (+1)
            game_.play_system_se(1);
            game_.cycle_font(r.row == 0x113 ? -1 : 1);
            game_.apply_settings();
            return;
        }
        if (r.row >= 0xed && r.row <= 0xf5) { // デフォルト: 0x407ce0 puts 0x460450's colour back
            game_.play_system_se(1);
            int g = r.row - 0xed;
            for (int k = 0; k < 3; ++k) game_.settings().sliders.erase(200 + 4 * g + k);
            game_.apply_settings();
            return;
        }
        if (r.row >= 0xf6 && r.row <= 0xfb) {
            game_.play_system_se(1);
            static const char* const prompts[6] = {
                "Ａボタンに割り当てるキーを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｂボタンに割り当てるキーを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｃボタンに割り当てるキーを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ａボタンに割り当てるボタンを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｂボタンに割り当てるボタンを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｃボタンに割り当てるボタンを押してください@n（右クリック、ＥＳＣキーでキャンセル）"};
            capture_ = r.row;
            box_text_ = prompts[r.row - 0xf6];
            return;
        }
        if (r.type == 0xb) { game_.play_system_se(1); return set_value(r, value_of(r) == 0); } // *var = *var == 0
        if (r.var == 0 || value_of(r) == r.value) return;
        // A system voice (0x10c-0x112) needs its global flag (value - 1, [0xe9aaf8 + value × 4], 0x414d84).
        if (r.type == 0xc && r.value > 0) {
            if (game_.engine().vm().read_global_flag(r.value - 1) == 0) {
                game_.info("クリアしないと使用できません", false, true);
                game_.play_system_se(3);
                return;
            }
        }
        set_value(r, r.value);
        game_.play_system_se(1);
        if (r.var == 0xa6b8 && game_.engine().bgm_row() >= 0) {
            // Parfait 0x4143c0:2359: switching Arrange/Classic BGM restarts active track in the new bank.
            game_.play_bgm_row(game_.engine().bgm_row());
        }
        if (r.type == 0xc && r.value > 0) game_.play_system_voice(0);
    }

    // Parfait.exe button table 0x46bd50 (+0x18, stride 0xa0) help strings for ConfigMenu rows 0xab..0x136.
    static std::string pf_config_help(int row) {
        static const char* const kFixed[0x42] = {
            "ゲーム画面をフルスクリーンで表示します", "ゲーム画面をウィンドウモードで表示します",
            "ＢＧＭをオリジナルバージョンで再生します", "ＢＧＭをアレンジバージョンで再生します",
            "TYPE1のマウスカーソルを使用します", "TYPE2のマウスカーソルを使用します", "システムのマウスカーソルを使用します",
            "クイックセーブ機能（画面右のバー）を使用します", "クイックセーブの機能（画面右のバー）を使用しないようにします",
            "画面左上に日付を表示します", "日付を表示しないようにします",
            "メニューやボタンなどの簡易ヘルプを表示します", "簡易ヘルプを表示しないようにします",
            "エラーなどの情報メッセージを画面左下に表示します", "情報メッセージを表示しないようにします",
            "ＢＧＭの再生時、曲名を画面右上に表示します", "曲名を表示しないようにします",
            "全ての文章をスキップ可能にします", "既読文のみスキップ可能にします",
            "句読点で少しウェイトがかかるようにします", "句読点でウェイトをかけないようにします",
            "フォントに影を付けます", "フォントに縁取りを付けます", "フォントを普通に表示します",
            "フォントにグラデーションをかけます", "フォントを普通に表示します",
            "フォントを太字にします", "フォントを通常の太さで表示します",
            "ビジュアルCGをフェードさせて表示します", "ビジュアルCGをフェードさせずに高速表示します",
            "立ちキャラをフェードさせて表示します", "立ちキャラをフェードさせずに高速表示します",
            "ウィンドウをフェードさせて表示します", "ウィンドウをフェードさせずに高速表示します",
            "メニューをフェードさせて表示します", "メニューをフェードさせずに高速表示します",
        };
        if (row >= 0xab && row <= 0xce) return kFixed[row - 0xab];
        if (row >= 0xcf && row <= 0xe0) {
            static const char* const kIn[6] = {"右クリック", "ホイールクリック", "Ｂボタン", "Ｃボタン", "ＣＴＲＬキー", "ＳＨＩＦＴキー"};
            static const char* const kFn[3] = {"の機能を［ウィンドウ閉じる］に割り当てます", "の機能を［オートモード］に割り当てます",
                                               "の機能を［スキップ］に割り当てます"};
            return std::string(kIn[(row - 0xcf) / 3]) + kFn[(row - 0xcf) % 3];
        }
        if (row >= 0xe1 && row <= 0xec) {
            static const char* const kCf[6] = {"セーブ", "ロード", "クイックセーブ", "クイックロード", "タイトルへ戻る", "ゲーム終了"};
            return std::string(kCf[(row - 0xe1) / 2]) + ((row - 0xe1) % 2 == 0 ? "時に確認ウィンドウを表示します" : "時に確認しないようにします");
        }
        static const char* const kCh[9] = {"仁", "由飛", "玲愛", "明日香", "かすり", "恵麻", "里伽子", "サブキャラ", "その他文章"};
        if (row >= 0xed && row <= 0xf5) return std::string(kCh[row - 0xed]) + "の文字色をデフォルトに戻します";
        if (row >= 0xf6 && row <= 0xfb) {
            static const char* const kKey[3] = {"Ａボタン", "Ｂボタン", "Ｃボタン"};
            return std::string(kKey[(row - 0xf6) % 3]) + (row < 0xf9 ? "に割り当てるキーを設定します" : "に割り当てるボタンを設定します");
        }
        if (row == 0x113 || row == 0x114) return "フォントタイプを変更します";
        if (row >= 0x115 && row <= 0x11b) {
            static const char* const kSl[7] = {"ＢＧＭの音量を変更します", "効果音の音量を変更します", "音声の音量を変更します",
                                               "システム音の音量を変更します", "システムボイスの音量を変更します",
                                               "メッセージの表示速度を変更します", "オートモードの待ち時間を変更します"};
            return kSl[row - 0x115];
        }
        if (row >= 0x11c && row <= 0x136) {
            static const char* const kRgb[3] = {"の文字色の赤色の輝度を変更します", "の文字色の緑色の輝度を変更します",
                                                "の文字色の青色の輝度を変更します"};
            return std::string(kCh[(row - 0x11c) / 3]) + kRgb[(row - 0x11c) % 3];
        }
        return {};
    }

    int total_ = 2460;
    int state_ = 1;
    double x_ = -0x30;
    mutable std::map<int, ClassicGlow> glows_;
    int drag_ = -1;
    const PfRow* drag_row_ = nullptr;
    int capture_ = -1, box_fade_ = 0;
    std::string box_text_;
    ClassicTitleBar title_;
    ClassicScrollBar scroll_bar_;
    ClassicTabBar tabs_;
    ClassicSystemBar sys_;
    std::unique_ptr<GameScreen> bar_;
    double bar_x_ = W;
    int64_t frame_ = -1;
};

// --- The backlog (CBackLogManager, vtable 0x480de4; init 0x402000, update 0x402260, close

} // namespace

std::unique_ptr<GameScreen> make_parfait_config_screen(Game& game) { return std::make_unique<ParfaitConfigScreen>(game); }

} // namespace nexas
