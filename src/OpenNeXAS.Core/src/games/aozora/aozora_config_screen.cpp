// Aozora config screen (Aozora.exe CConfigMenu 0x408e50).
#include "ui/classic/classic_kit.h"

#include <cstdio>

namespace nexas {

using namespace screen_ui;

namespace {

// --- The config (CConfigMenu, vtable 0x48198c; init 0x408e50, update 0x408cd0, draw 0x409290,
// close 0x408d50, open 0x409440 from 0x4221a0) ---

// The exe's config variables ([0xa86000] + var) behind Button.dat rows 52-146 (the boot table at
// 0x407e60-0x408dc0 → [0xa33f3c] +0xc / +0x10): a row is "on" while its variable holds its value;
// a slider's value is its range.

constexpr ClassicBinding kBindings[] = {
    {52, 0x844, 1}, {53, 0x844, 0}, {54, 0x948, 0}, {55, 0x948, 1}, {56, 0x948, 2}, {57, 0x848, 1}, {58, 0x848, 0},
    {59, 0x864, 1}, {60, 0x864, 0}, {61, 0x858, 1}, {62, 0x858, 0}, {63, 0x85c, 1}, {64, 0x85c, 0}, {65, 0x868, 1},
    {66, 0x868, 0}, {67, 0x8b8, 1}, {68, 0x8bc, 1}, {69, 0x888, 0}, {70, 0x888, 1}, {71, 0x88c, 0}, {72, 0x88c, 1},
    {73, 0x890, 0}, {74, 0x890, 1}, {75, 0x894, 0}, {76, 0x894, 1}, {77, 0x898, 1}, {78, 0x898, 0}, {79, 0x89c, 1},
    {80, 0x89c, 0}, {81, 0x8a0, 1}, {82, 0x8a0, 0}, {83, 0x8a4, 1}, {84, 0x8a4, 0}, {85, 0x8a8, 1}, {86, 0x8a8, 0},
    {87, 0x8ac, 1}, {88, 0x8ac, 0}, {89, 0x8b0, 1}, {90, 0x8b0, 0}, {91, 0x8b4, 1}, {92, 0x8b4, 0}, {93, 0x90c, 0x20},
    {94, 0x910, 0x20}, {95, 0x84c, 0}, {96, 0x84c, 1}, {97, 0x874, 1}, {98, 0x874, 0}, {99, 0x8c8, 1}, {100, 0x8c8, 0},
    {101, 0x86c, 1}, {102, 0x870, 1}, {103, 0x878, 1}, {106, 0x92c, 0}, {107, 0x92c, 1}, {108, 0x92c, 2},
    {109, 0x884, 1}, {110, 0x884, 0}, {111, 0x880, 1}, {112, 0x880, 0}, {113, 0x914, 0x40}, {114, 0x8c4, 1},
    {115, 0x8f8, 0x40}, {116, 0x8fc, 0x40}, {117, 0x900, 0x40}, {118, 0x904, 0x40}, {119, 0x908, 0x40},
    {120, 0x850, 1}, {121, 0x854, 1}, {122, 0x87c, 0}, {129, 0x930, 1}, {130, 0x930, 2}, {131, 0x930, 4},
    {132, 0x934, 1}, {133, 0x934, 2}, {134, 0x934, 4}, {135, 0x938, 1}, {136, 0x938, 2}, {137, 0x938, 4},
    {138, 0x93c, 1}, {139, 0x93c, 2}, {140, 0x93c, 4}, {141, 0x940, 1}, {142, 0x940, 2}, {143, 0x940, 4},
    {144, 0x944, 1}, {145, 0x944, 2}, {146, 0x944, 4},
};
const ClassicBinding* binding_of(int row) {
    for (const auto& b : kBindings)
        if (b.row == row) return &b;
    return nullptr;
}
// The rows whose click flips their variable (0x413c9f: 0x43, 0x44, 0x65-0x67, 0x72, 0x78-0x7a).
bool toggles(int row) { return row == 67 || row == 68 || (row >= 101 && row <= 103) || row == 114 || (row >= 120 && row <= 122); }
// The sliders (type 0x400): the speeds, the window's opacity, the volumes and the text colours.
bool is_slider(int row) {
    return row == 93 || row == 94 || row == 113 || (row >= 115 && row <= 119) || (row >= 147 && row <= 198 && (row - 147) % 4 != 3);
}

class AozoraConfigScreen : public GameScreen {
public:
    explicit AozoraConfigScreen(Game& game) : GameScreen(game) {
        const ClassicSystem& s = ao_system(game);
        // The four pages (0x408e50): ConfigMenu01-04.png one below the other; ConfigMenu03_.png
        // while global flag 6 ([0xa33f74] +0x18) is 0 (0x409440 swaps 03 back in once it is set).
        flag6_ = game.engine().vm().read_global_flag(6) != 0;
        static const int fallback[4] = {590, 770, 450, 430};
        for (int k = 0; k < 4; ++k) {
            pages_[k] = page_name(k);
            int w = 0, h = 0;
            AssetRef ref = game.engine().find(pages_[k], {"System"});
            heights_[k] = ref.valid() && game.engine().size_of(ref, w, h) ? h : fallback[k];
        }
        offsets_[0] = 0;
        for (int k = 1; k < 4; ++k) offsets_[k] = offsets_[k - 1] + heights_[k - 1];
        total_ = offsets_[3] + heights_[3];
        shown_ = static_cast<int>(H) - s.bw - 0x46;
        scroll() = std::clamp(scroll(), 0, std::max(0, total_ - shown_));
        x_ = -0x30;
        title_.anim = 2;
        scroll_bar_.total = total_, scroll_bar_.shown = shown_;
        tabs_.anim = 0, tabs_.first = 31, tabs_.last = 34, tabs_.x = -s.bw;
        bar_ = std::unique_ptr<GameScreen>(make_dock());
        bar_x_ = game.save_bar_left();
        for (int r = 52; r <= 218; ++r)
            if (!s.row(r).ani.empty() && (r != 218 || flag6_)) rows_.push_back(r);
        for (int r : rows_)
            if (is_slider(r)) glows_[r].top = 0x80;
        game.play_system_se(4); // Aozora CConfigMenu::Open (0x409440:1345): SystemSE_Menu (4)
    }

    bool backdrop() const override { return true; }

    void begin_close() override {
        if (state_ == 3 || state_ == 0) return;
        state_ = 3; // 0x408d50: the controls go at once, the pages and texts slide out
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
        g_decoration = text_decoration(game_);
        const ClassicSystem& s = ao_system(game_);
        double clip_y = 35, clip_h = H - s.bw - 35 - 35;
        int a = alpha();
        double y0 = 35 - scroll();
        // The pages (0x409290): at (x, 35 - scroll + their offset), alpha (x × 256) / 48 + 256 while
        // moving, inside the clip.
        size_t first = list.items.size();
        for (int k = 0; k < 4; ++k) game_.draw_asset(list, pages_[k], "", x_, y0 + offsets_[k], std::clamp(a, 0, 256) / 256.0);
        if (state_ != 3 && state_ != 0) {
            for (int r : rows_) draw_control(list, s, r, y0, a);
        }
        draw_strings(list, s, y0, a);
        clip_items(list, first, 0, clip_y, W, clip_h);

        if (auto* dock = bar_.get()) dock->draw_docked(list, bar_x_, std::clamp((W - bar_x_) / s.bw, 0.0, 1.0));
        scroll_bar_.draw(game_, list, s, scroll(), bar_x_);
        title_.draw(game_, list);
        tabs_.draw(game_, list, s);
        sys_.draw(game_, list, s);
        ao_message_box(game_, list, box_text_, box_fade_);
    }

    // A key being set (CMain +0x134, 0x4156b0): Escape cancels (SE 2); the A / B / C keyboard rows
    // take the key pressed, the row that had it before taking this one's old key (0x415740), SE 1.
    // The pad rows wait for a pad button, which the player has none of: only cancelling ends them.
    bool key(const std::string& name) override {
        if (capture_ < 0) {
            if (state_ != 2) return false;
            if (key_slider_ >= 0) {
                // Aozora CSlider keyboard edit mode (CMain+0x128 == 2, 0x42dd30): Left/Right adjust value, A/B/Esc exits.
                if (name == "Left" || name == "Right") {
                    int v = std::clamp(value_of(key_slider_) + (name == "Right" ? 1 : -1), 0, range_of(key_slider_));
                    set_value(key_slider_, v);
                    game_.play_system_se(0);
                    return true;
                }
                if (name == "Escape" || name == "Return" || name == "Enter" || name == "Space" ||
                    name == game_.settings().key(Settings::KeyA) || name == game_.settings().key(Settings::KeyB)) {
                    game_.play_system_se(1);
                    key_slider_ = -1;
                    return true;
                }
                return true;
            }
            if (name == "Escape" || name == "Back" || name == "Backspace" || name == game_.settings().key(Settings::KeyB)) {
                game_.play_system_se(2);
                close();
                return true;
            }
            if ((name == "Return" || name == "Enter" || name == "Space" || name == game_.settings().key(Settings::KeyA)) &&
                hovered_row_ >= 0 && is_slider(hovered_row_)) {
                key_slider_ = hovered_row_;
                game_.play_system_se(1);
                return true;
            }
            if (name == "PageUp") { scroll() = std::max(0, scroll() - 400); return true; }
            if (name == "PageDown") { scroll() = std::min(std::max(0, total_ - shown_), scroll() + shown_); return true; }
            if (name == "Up") { move(-1); return true; }
            if (name == "Down") { move(1); return true; }
            return false;
        }
        if (name == "Escape") {
            cancel_capture();
            return true;
        }
        if (capture_ > 125) return true;
        Settings& st = game_.settings();
        int k = capture_ - 123;
        std::string old = st.key(Settings::KeyA + k);
        for (int j = 0; j < 3; ++j)
            if (j != k && st.key(Settings::KeyA + j) == name) st.keys[Settings::KeyA + j] = old;
        st.keys[Settings::KeyA + k] = name;
        capture_ = -1;
        game_.play_system_se(1);
        game_.apply_settings();
        return true;
    }

    void pointer(int type, double x, double y, int button) override {
        if (state_ == 3 || state_ == 0) return;
        const ClassicSystem& s = ao_system(game_);
        if (type == 2) drag_ = -1;
        if (drag_ >= 0 && type == 0) {
            drag_to(s, drag_, x);
            return;
        }
        if (capture_ >= 0) { // a key being set: a right click cancels (SE 2)
            if (type == 1 && button == 1) cancel_capture();
            return;
        }
        // The bar pages 400 back and its shown height on (0x4122a0 / 0x4123c0, state 0x2000).
        if (state_ == 2 && scroll_bar_input(game_, scroll_bar_, type, x, y, button, scroll(), 400, shown_,
                                            [this](int v) { scroll() = std::clamp(v, 0, std::max(0, total_ - shown_)); }))
            return;
        int tab = tabs_.hit(game_, s, x, y), sys = sys_.hit(game_, s, x, y);
        hover_glows(game_, tabs_.glow, 31, 4, tab);
        hover_glows(game_, sys_.glow, 25, 3, sys);
        auto* dock = static_cast<GameScreen*>(bar_.get());
        bool on_bar = dock && bar_pointer(type, x, y, button);
        int row = (tab >= 0 || sys >= 0 || on_bar || state_ != 2) ? -1 : control_at(s, x, y);
        hovered_row_ = row;
        for (int r : rows_) {
            bool on = r == row || r == key_slider_;
            if (on && !glows_[r].hovered) game_.play_system_se(0);
            glows_[r].hover(on);
        }
        if (type == 0) {
            int help_row = row >= 0 ? row : tab >= 0 ? tab : sys;
            if (help_row >= 0) {
                const ClassicButton& hb = s.row(help_row);
                if (tab >= 0) game_.show_help(hb.help, tabs_.x + hb.x + 40.0, 578.0, true);
                else if (sys >= 0) game_.show_help(hb.help, s.system_bar_x + hb.x + 40.0, 552.0, true);
                else {
                    double py = 35.0 - scroll() + offsets_[section_of(help_row)] + hb.y;
                    double hy = py < 0x118 ? py + 28.0 : py - 24.0;
                    double hx = is_slider(help_row) ? (x_ + hb.x + hb.anim[2] * 0.5) : x;
                    game_.show_help(hb.help, hx, hy, true);
                }
            } else if (!on_bar) {
                game_.hide_help();
            }
        }
        if (type != 1 || on_bar) return;
        if (button == 1) {
            if (key_slider_ >= 0) { key_slider_ = -1; game_.play_system_se(2); return; }
            game_.play_system_se(2);
            return close();
        }
        if (button != 0) return;
        if (tab >= 0) { // rows 31-34 (0x413e2f): the scroll at that page's top, kept in range
            game_.play_system_se(1);
            scroll() = std::min(offsets_[tab - 31], total_ - shown_);
            return;
        }
        if (sys >= 0) {
            game_.play_system_se(1);
            if (sys == 25) game_.run_bar_action(Game::BarAction::Title);
            else if (sys == 26) game_.run_bar_action(Game::BarAction::Exit);
            else close();
            return;
        }
        if (row >= 0) {
            key_slider_ = -1;
            click(s, row, x);
        }
    }

    // The wheel and the bar's up / down buttons move the pages 80 px (0x412bb0 / 0x412ec0).
    void wheel(double dy) override {
        if (state_ != 2) return;
        move(dy > 0 ? -1 : 1);
    }

private:
    std::string page_name(int k) const {
        char name[32];
        snprintf(name, sizeof(name), "ConfigMenu%02d.png", k + 1);
        if (k == 2 && !flag6_) return "ConfigMenu03_.png";
        return name;
    }
    int& scroll() { return game_.settings().config_scroll; } // [0xa868e0]
    int scroll() const { return game_.settings().config_scroll; }
    void move(int d) { scroll() = std::clamp(scroll() + 0x50 * d, 0, std::max(0, total_ - shown_)); }

    GameScreen* make_dock();
    bool bar_pointer(int type, double x, double y, int button);

    // 0x408cd0: x 6 px a frame from -48 to 0 (state 1 → 2) and back (3 → 0); alpha x × 256 / 48 + 256.
    int alpha() const { return state_ == 2 ? 256 : (static_cast<int>(x_) << 8) / 0x30 + 0x100; }

    void tick() {
        int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = frame;
        for (int n = 0; frame_ < frame && n < 120; ++n) ++frame_, step();
        frame_ = frame;
    }
    void step() {
        const ClassicSystem& s = ao_system(game_);
        bool instant = game_.settings().effect_speed(95) >= 32; // Aozora DAT_00a86894 / Parfait DAT_00e9a6d0
        if (state_ == 1) {
            if (instant) x_ = 0, state_ = 2;
            else {
                x_ += 6;
                if (x_ >= 0) x_ = 0, state_ = 2;
            }
        } else if (state_ == 3) {
            if (instant) x_ = -0x30, state_ = 0;
            else {
                x_ -= 6;
                if (x_ <= -0x30) x_ = -0x30, state_ = 0;
            }
        }
        // Once in (0x411656), CTabBar shows rows 31-34 and CSystemBar comes up.
        if (state_ == 2 && !tabs_.shown && !tabs_.buttons) tabs_.show(), sys_.shown = true;
        double to = state_ == 3 || state_ == 0 ? W : W - s.bw; // the save bar shows while a menu is open
        if (instant) bar_x_ = to;
        else bar_x_ = bar_x_ < to ? std::min(to, bar_x_ + 5) : std::max(to, bar_x_ - 5);
        title_.step(instant);
        scroll_bar_.step(instant);
        tabs_.step(s, instant);
        sys_.step(s, instant);
        for (auto& [r, gl] : glows_) gl.step();
        box_fade_ = std::clamp(box_fade_ + (capture_ >= 0 ? 1 : -1), 0, 6);
    }

    // A control's place: its Button.dat (x, y) on the page it belongs to (0x408e50 adds the pages
    // above to rows 93-114 and 147-198, 115-122 and 199-218, 123-146).
    int section_of(int row) const {
        if ((row >= 93 && row <= 114) || (row >= 147 && row <= 198)) return 1;
        if ((row >= 115 && row <= 122) || (row >= 199 && row <= 218)) return 2;
        if (row >= 123 && row <= 146) return 3;
        return 0;
    }

    void cancel_capture() {
        capture_ = -1;
        game_.play_system_se(2);
    }

    // Aozora.exe 0x409440: SystemVoice.dat (val, flag) pairs; when flag 6 == 0, row 217 is patched to (-1, -1) (OFF).
    std::pair<int, int> sv_entry(int row) const {
        if (!flag6_ && row == 217) return {-1, -1};
        if (auto d = game_.engine().read_any("SystemVoice.dat")) {
            size_t off = static_cast<size_t>(row - 211) * 8;
            if (off + 8 <= d->size()) return {le32(*d, off), le32(*d, off + 4)};
        }
        return row == 218 ? std::pair<int, int>{-1, -1} : std::pair<int, int>{row - 210, row - 211};
    }
    int value_of(int row) const {
        if (row >= 147 && row <= 198) { // FontColor slider: 0-16 of channel (row - 147) % 4
            int g = (row - 147) / 4, k = (row - 147) % 4;
            auto& sl = game_.settings().sliders;
            auto it = sl.find(200 + 4 * g + k);
            if (it != sl.end()) return static_cast<int>(std::lround(it->second * 16));
            auto colors = const_cast<Game&>(game_).engine().font_colors();
            if (g >= static_cast<int>(colors.size())) return 16;
            return k == 0 ? colors[g].r : k == 1 ? colors[g].g : colors[g].b;
        }
        if (row >= 199 && row <= 210) {
            auto& o = game_.settings().options;
            auto it = o.find(0x20000 + row);
            return it != o.end() ? it->second : 1;
        }
        if (row >= 211) return ao_var(const_cast<Game&>(game_), 0x978);
        const ClassicBinding* b = binding_of(row);
        return b ? ao_var(const_cast<Game&>(game_), b->var) : 0;
    }
    int range_of(int row) const {
        if (row >= 147 && row <= 198) return 0x10;
        const ClassicBinding* b = binding_of(row);
        return b ? b->value : 1;
    }
    bool selected(int row) const {
        if (row >= 211) return value_of(row) == sv_entry(row).first;
        if (row >= 199) return value_of(row) == 1;
        const ClassicBinding* b = binding_of(row);
        return !b || value_of(row) == b->value;
    }

    void draw_control(DrawList& list, const ClassicSystem& s, int row, double y0, int a) {
        double px = x_, py = y0 + offsets_[section_of(row)];
        if (!is_slider(row)) {
            ao_button(game_, list, s, row, px, py, a, selected(row), glows_[row]);
            return;
        }
        // CSlider (vtable 0x480334; draw 0x42dd30): its knob (animation 0) at x + width × value /
        // range, plain then added in the glow colour once the menu is in; at the menu's alpha while
        // it moves.
        const ClassicButton& b = s.row(row);
        double kx = px + b.x + b.anim[2] * value_of(row) / std::max(1, range_of(row)), ky = py + b.y;
        if (a < 256) {
            draw_ani(game_, list, b.ani, b.anim[0], 0, kx, ky, std::max(0, a) / 256.0);
            return;
        }
        draw_ani(game_, list, b.ani, b.anim[0], 0, kx, ky);
        draw_ani(game_, list, b.ani, b.anim[0], 0, kx, ky, 1, 0x2000, glow_of(s, glows_[row].value()));
        if (key_slider_ == row) {
            // Aozora CSlider::Draw (0x42dd30:842-889): flashing left/right arrows (Slider.ani anim 1 & 2) in key edit mode.
            const ClassicGlow& gl = glows_[row];
            double off = 24.0 + gl.pulse / 32.0;
            double aa = std::clamp((gl.on - gl.pulse / 2) / 256.0, 0.0, 1.0);
            draw_ani(game_, list, b.ani, 1, 0, kx - off, ky, aa);
            draw_ani(game_, list, b.ani, 2, 0, kx + off, ky, aa);
        }
    }

    // CConfigString (vtable 0x480764; 0x409780): the font's name (0), the keyboard's A / B / C keys
    // (1-3) and the characters' names in their colours (7-) in type 0x800 (group 11), centred on
    // ConfigString.dat's point; white but the names. The pad's buttons (4-6) are not drawn here.
    void draw_strings(DrawList& list, const ClassicSystem& s, double y0, int a) {
        auto colors = game_.engine().font_colors();
        for (int i = 0; i < static_cast<int>(s.strings.size()); ++i) {
            std::string text;
            uint32_t rgb = 0xffffff;
            int section = i == 0 ? 1 : i <= 6 ? 3 : 1;
            if (i == 0) text = game_.settings().font;
            else if (i <= 3) text = game_.settings().key(Settings::KeyA + i - 1);
            else if (i <= 6) { // the pad's A / B / C buttons ([0xa867dc], starting 0 / 1 / 2): "BUTTON%d"
                auto& o = game_.settings().options;
                auto it = o.find(0x30000 + i - 4);
                text = "BUTTON" + std::to_string((it != o.end() ? it->second : i - 4) + 1);
            }
            else if (i - 7 < static_cast<int>(colors.size())) {
                int g = i - 7;
                auto ch = [&](int k) { return static_cast<uint32_t>(std::min(255, value_of(147 + 4 * g + k) * 16)); };
                text = colors[g].name;
                rgb = ch(0) << 16 | ch(1) << 8 | ch(2);
            }
            if (text.empty()) continue;
            TextStyle st = ao_style(s, 0x800, rgb, W);
            double w = cp932_bytes(text) * st.char_width / 2;
            double tx = x_ + s.strings[i].first - std::trunc(w / 2);
            double ty = y0 + offsets_[section] + s.strings[i].second - std::trunc(st.font_size / 2);
            ao_text(list, text, st, tx, ty, std::clamp(a, 0, 256) / 256.0);
        }
    }

    int control_at(const ClassicSystem& s, double mx, double my) const {
        // Type 0x200 / 0x400 controls answer only inside the clip (0x403340, 0x42db30).
        if (my < s.bw || my >= H - s.bw - 35) return -1;
        double y0 = 35 - scroll();
        for (int r : rows_) {
            double px = x_, py = y0 + offsets_[section_of(r)];
            if (is_slider(r)) {
                const ClassicButton& b = s.row(r);
                double sx = px + b.x, sy = py + b.y;
                if (mx >= sx - 6 && mx < sx + b.anim[2] + 6 && my >= sy - 12 && my < sy + 12) return r;
            } else if (ao_button_hit(const_cast<Game&>(game_), s, r, px, py, mx, my)) {
                return r;
            }
        }
        return -1;
    }

    void drag_to(const ClassicSystem& s, int row, double mx) {
        const ClassicButton& b = s.row(row);
        // 0x42e040: ((width / range) / 2 + x - the track's x) × range / width.
        int range = range_of(row), w = std::max(1, b.anim[2]);
        int v = std::clamp((w / range / 2 + static_cast<int>(mx - (x_ + b.x))) * range / w, 0, range);
        set_value(row, v);
    }

    void set_value(int row, int v) {
        if (row >= 147 && row <= 198) {
            int g = (row - 147) / 4, k = (row - 147) % 4;
            game_.settings().sliders[200 + 4 * g + k] = v / 16.0;
        } else if (row >= 199 && row <= 210) {
            game_.settings().options[0x20000 + row] = v;
        } else if (row >= 211) {
            set_ao_var(game_, 0x978, v);
        } else if (const ClassicBinding* b = binding_of(row)) {
            set_ao_var(game_, b->var, v);
        }
        game_.apply_settings();
    }

    // A click (0x413c9f-0x413f0f): a slider is taken by the pointer until it is let go; a row that
    // flips flips; a font button picks the previous / next font; a colour's reset button puts the
    // FontColor.dat colour back; other rows set their variable to their value.
    void click(const ClassicSystem& s, int row, double mx) {
        if (is_slider(row)) {
            drag_ = row;
            drag_to(s, row, mx);
            return;
        }
        if (row == 104 || row == 105) {
            game_.play_system_se(1);
            game_.cycle_font(row == 104 ? -1 : 1);
            game_.apply_settings();
            return;
        }
        if (row >= 147 && row <= 198) { // (row - 147) % 4 == 3
            game_.play_system_se(1);
            int g = (row - 147) / 4;
            for (int k = 0; k < 3; ++k) game_.settings().sliders.erase(200 + 4 * g + k);
            game_.apply_settings();
            return;
        }
        if (row >= 123 && row <= 128) { // 0x413b3x: the CMessageBox prompt, then the key (0x4156b0)
            game_.play_system_se(1);
            static const char* const prompts[6] = {
                "Ａボタンに割り当てるキーを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｂボタンに割り当てるキーを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｃボタンに割り当てるキーを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ａボタンに割り当てるボタンを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｂボタンに割り当てるボタンを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｃボタンに割り当てるボタンを押してください@n（右クリック、ＥＳＣキーでキャンセル）"};
            capture_ = row;
            box_text_ = prompts[row - 123];
            return;
        }
        if (row >= 211) { // Aozora.exe 0x413ec3..0x413f14: val < 0 (OFF) is always allowed; val >= 0 checks global flag
            auto [val, flag] = sv_entry(row);
            if (val >= 0 && flag >= 0 && game_.engine().vm().read_global_flag(flag) == 0) {
                game_.info("クリアしないと使用できません");
                game_.play_system_se(3);
                return;
            }
            if (value_of(row) != val) {
                set_value(row, val);
                game_.play_system_se(1);
                if (val >= 1) game_.play_system_voice(0);
            }
            return;
        }
        if (row >= 199 || toggles(row)) {
            game_.play_system_se(1);
            return set_value(row, value_of(row) == 0); // *var = *var == 0
        }
        const ClassicBinding* b = binding_of(row);
        if (b && value_of(row) != b->value) {
            game_.play_system_se(1);
            set_value(row, b->value);
        }
    }

    std::string pages_[4];
    int heights_[4] = {}, offsets_[4] = {}, total_ = 1, shown_ = 1;
    bool flag6_ = false;
    int state_ = 1;
    double x_ = -0x30;
    std::vector<int> rows_;
    std::map<int, ClassicGlow> glows_;
    int drag_ = -1, hovered_row_ = -1, key_slider_ = -1;
    int capture_ = -1, box_fade_ = 0; // the key row being set; its prompt box's fade
    std::string box_text_;
    ClassicTitleBar title_;
    ClassicScrollBar scroll_bar_;
    ClassicTabBar tabs_;
    ClassicSystemBar sys_;
    std::unique_ptr<GameScreen> bar_;
    double bar_x_ = W;
    int64_t frame_ = -1;
};

GameScreen* AozoraConfigScreen::make_dock() {
    return make_classic_dock_for(game_, [this](int d) { move(d); }).release();
}

bool AozoraConfigScreen::bar_pointer(int type, double x, double y, int button) {
    return dock_bar_pointer(bar_.get(), type, x, y, button);
}

} // namespace

std::unique_ptr<GameScreen> make_aozora_config_screen(Game& game) { return std::make_unique<AozoraConfigScreen>(game); }

} // namespace nexas
