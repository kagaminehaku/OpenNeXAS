// Parfait Remake's settings (CConfigMenu 0x5f6f58): nine pages, one shown at a time, under the title bar and the tabs.
#include "game.h"
#include "parfait_remake.h"
#include "text.h"
#include "ui/ui_shared.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace nexas {

using namespace screen_ui;

namespace {

enum class Kind {
    Pair,     // yes, no: the setting is 0 for the first of the two
    Radio,    // one of several: the setting is its number
    Check,    // the setting is 1 while it is ticked
    CheckOff, // ticked while the setting is 0
    Slider,
    Button,
    Command,  // one of the actions on the right of the last four pages
    Slot,     // what a key, a mouse button, a gesture or a pad button does
};

// The fixed rows of Button.dat (the table filled at 0x549000-0x5537a0: the kind, the setting's variable, its value).
struct Rows { int first, count, page; Kind kind; int key, max; };
constexpr int kOwn = kParfaitRemakeSettings; // settings Majikoi A has no row for: its own row from here on
constexpr Rows kRows[] = {
    // What is shown; the message window.
    {129, 2, 0, Kind::Pair, Settings::QuickSaveBarRow, 0}, {131, 2, 0, Kind::Pair, 1095, 0}, {133, 2, 0, Kind::Pair, 1097, 0},
    {135, 2, 0, Kind::Pair, 1103, 0}, {137, 2, 0, Kind::Pair, 1105, 0}, {139, 2, 0, Kind::Pair, Settings::BgmTitleRow, 0},
    {141, 2, 0, Kind::Pair, 1109, 0}, {147, 1, 0, Kind::Slider, 150, 32}, {150, 2, 0, Kind::Pair, 1207, 0},
    {152, 2, 0, Kind::Pair, Settings::UnderlineRow, 0}, {154, 1, 0, Kind::CheckOff, 3222, 0},
    // The program.
    {156, 3, 1, Kind::Radio, Settings::ScreenModeRow, 0}, {159, 6, 1, Kind::Radio, 3091, 0}, {167, 2, 1, Kind::Pair, kOwn + 167, 0},
    {169, 2, 1, Kind::Pair, 1091, 0}, {171, 2, 1, Kind::Pair, Settings::HelpRow, 0}, {173, 2, 1, Kind::Pair, 80, 0},
    {175, 8, 1, Kind::Check, kOwn + 175, 0}, {183, 2, 1, Kind::Pair, 1161, 0}, {185, 2, 1, Kind::Pair, 1163, 0},
    {187, 2, 1, Kind::Pair, 1165, 0}, {189, 2, 1, Kind::Pair, kOwn + 189, 0}, {191, 2, 1, Kind::Pair, 1186, 0},
    // What asks first; the speed of effects.
    {193, 2, 2, Kind::Pair, 96, 0}, {195, 2, 2, Kind::Pair, 98, 0}, {197, 2, 2, Kind::Pair, kOwn + 197, 0},
    {199, 2, 2, Kind::Pair, kOwn + 199, 0}, {201, 2, 2, Kind::Pair, 100, 0}, {203, 2, 2, Kind::Pair, 102, 0},
    {205, 2, 2, Kind::Pair, 104, 0}, {207, 2, 2, Kind::Pair, 106, 0}, {209, 2, 2, Kind::Pair, 108, 0},
    {211, 2, 2, Kind::Pair, 1155, 0}, {213, 2, 2, Kind::Pair, 110, 0}, {215, 2, 2, Kind::Pair, 112, 0},
    {217, 2, 2, Kind::Pair, kOwn + 217, 0}, {219, 2, 2, Kind::Pair, 116, 0}, {221, 2, 2, Kind::Pair, 114, 0},
    {229, 1, 2, Kind::Slider, kOwn + 229, 32}, {230, 1, 2, Kind::Slider, 92, 32}, {231, 1, 2, Kind::Slider, 93, 32},
    {232, 1, 2, Kind::Slider, 94, 32}, {233, 1, 2, Kind::Slider, 95, 32},
    // Messages, auto mode, skipping.
    {234, 1, 3, Kind::Slider, 120, 32}, {235, 1, 3, Kind::Button, 136, 0}, {236, 1, 3, Kind::Button, 135, 0},
    {237, 1, 3, Kind::Button, 136, 0}, {238, 4, 3, Kind::Radio, 137, 0}, {242, 3, 3, Kind::Radio, 141, 0},
    {245, 3, 3, Kind::Radio, 144, 0}, {248, 3, 3, Kind::Radio, 147, 0}, {251, 2, 3, Kind::Radio, Settings::SkipModeRow, 0},
    {253, 2, 3, Kind::Pair, Settings::PunctuationWaitRow, 0}, {255, 2, 3, Kind::Check, kOwn + 255, 0},
    {257, 1, 3, Kind::Check, Settings::ReadTextAtOnceRow, 0}, {258, 1, 3, Kind::Check, kOwn + 258, 0},
    {259, 1, 3, Kind::Button, 259, 0}, {260, 1, 3, Kind::Slider, 200, 16}, {261, 1, 3, Kind::Slider, 201, 16},
    {262, 1, 3, Kind::Slider, 202, 16}, {263, 1, 3, Kind::Button, 263, 0}, {264, 1, 3, Kind::Check, kOwn + 264, 0},
    {266, 1, 3, Kind::Slider, 130, 32}, {267, 1, 3, Kind::Check, 712, 0}, {268, 2, 3, Kind::Check, kOwn + 268, 0},
    {270, 1, 3, Kind::Slider, 133, 8}, {271, 1, 3, Kind::Check, 715, 0}, {272, 1, 3, Kind::Check, kOwn + 272, 0},
    // Sound; a sample of each beside its volume.
    {273, 1, 4, Kind::Slider, 152, 32}, {274, 1, 4, Kind::Slider, 153, 32}, {275, 1, 4, Kind::Button, 275, 0},
    {276, 1, 4, Kind::Slider, 154, 32}, {277, 1, 4, Kind::Button, 277, 0}, {278, 1, 4, Kind::Slider, 155, 32},
    {279, 1, 4, Kind::Button, 279, 0}, {282, 1, 4, Kind::Slider, 156, 32}, {283, 1, 4, Kind::Button, 283, 0},
    {284, 1, 4, Kind::Slider, kOwn + 284, 32}, {285, 1, 4, Kind::Button, 285, 0}, {286, 1, 4, Kind::Check, 158, 0},
    {287, 1, 4, Kind::Check, 159, 0}, {289, 1, 4, Kind::Check, kOwn + 289, 0}, {290, 1, 4, Kind::CheckOff, 160, 0},
    {291, 1, 4, Kind::Check, kOwn + 291, 0}, {292, 1, 4, Kind::Button, 292, 0}, {293, 2, 4, Kind::Button, 293, 0},
    {295, 1, 4, Kind::Slider, kParfaitRemakeVoiceVolumes, 32}, {296, 1, 4, Kind::Button, 296, 0}, {456, 8, 4, Kind::Button, 456, 0},
    {480, 7, 4, Kind::Button, 480, 0},
    // Keys, mouse, touch, pad.
    {327, kParfaitRemakeKeys, 5, Kind::Slot, kOwn + 327, 0}, {409, 1, 5, Kind::Check, kOwn + 409, 0},
    {410, 3, 6, Kind::Radio, kOwn + 410, 0}, {413, 2, 6, Kind::Check, kOwn + 413, 0}, {415, 1, 6, Kind::CheckOff, kOwn + 415, 0},
    {416, 5, 6, Kind::Radio, Settings::CursorRow, 0}, {421, 8, 6, Kind::Slot, kOwn + 421, 0},
    {429, 1, 7, Kind::CheckOff, kOwn + 429, 0}, {430, 10, 7, Kind::Slot, kOwn + 430, 0},
    {440, 1, 8, Kind::Check, kOwn + 440, 0}, {441, 15, 8, Kind::Slot, kOwn + 441, 0},
};
constexpr int kFirstCommand = 297, kLastCommand = 326; // rows, on the last four pages

int g_page = 0;                     // [0x8c3748]
int g_colour = 0, g_voice = 0;      // the character whose text colour / voice is set

class ConfigScreen : public GameScreen {
public:
    explicit ConfigScreen(Game& game) : GameScreen(game), opened_(now()), page_from_(g_page) {
        colours_ = game_.engine().font_colors();
        places_ = game_.engine().int_table("ConfigString.dat");
        for (const auto& row : game_.engine().int_table("VoiceTab.dat")) voice_pictures_.push_back(row.empty() ? -1 : row[0]);
        for (const Rows& r : kRows)
            for (int i = 0; i < r.count; ++i) add(r.first + i, r.page, r.kind, own_keys(r.kind) ? r.key + i : r.key, i, r.max);
        for (int page = 5; page < Pages; ++page)
            for (int row = kFirstCommand; row <= kLastCommand; ++row) add(row, page, Kind::Command, 0, row - kFirstCommand, 0);
        const Json extra = game_.engine().button_ex_defs();
        for (const auto& d : extra.items()) {
            if (d["On"].as_int(-1) < 0) continue;
            controls_.push_back({-1, d["Page"].as_int(0), Kind::Radio, d["Flag"].as_int(0), d["Value"].as_int(0), 0, d, ExeButton::of(d)});
            controls_.back().flag = true;
        }
        for (int k = 0; k < Tabs; ++k) tabs_[k] = ExeButton::of(button(FirstTab + k));
    }

    bool backdrop() const override { return true; }
    int wallpaper() const override { return 4; }
    void begin_close() override {
        if (closing_ < 0) closing_ = now();
        game_.hide_help();
    }
    bool closed() const override { return closing_ >= 0 && now() - closing_ >= frames(); }

    void draw(DrawList& list) override {
        step();
        const double c = counter();
        const double at = scroll();
        for (int page = 0; page < Pages; ++page) {
            const double y = PageTop + (page - at) * H - 48 * (1 - c);
            if (y > -H && y < H) draw_page(list, page, y, c);
        }
        if (list_open_) draw_colour_list(list, PageTop);
        const double y = tab_bar_y(c);
        game_.draw_frame(list, frame_of(419), 0, y, c);
        for (int k = 0; k < Tabs; ++k) {
            const Json d = button(FirstTab + k);
            tabs_[k].draw(game_, list, d["X"].as_double(), y + d["Y"].as_double(), k == g_page, static_cast<int>(256 * c));
        }
        game_.draw_frame(list, frame_of(534), 0, height(534) * (c - 1), c);
        if (held_ >= 0) {
            game_.draw_frame(list, button(FirstMouseSlot)["On"].as_int(-1), px_, py_, 0.75);
            game_.draw_frame(list, button(kFirstCommand + held_)["On"].as_int(-1), px_, py_, 0.75);
        }
    }

    void pointer(int type, double x, double y, int id) override {
        if (closing_ >= 0) return;
        px_ = x, py_ = y;
        if (type == 2) return release();
        if (type == 0) {
            if (dragging_) return drag(*dragging_, x);
            return hover();
        }
        hover();
        if (list_open_) return pick_colour();
        if (id == 1) return close_config();
        if (id != 0) return;
        if (const int tab = tab_at(); tab >= 0) return press_tab(tab);
        if (Control* control = control_at()) press(*control, x);
    }
    void wheel(double dy) override {
        if (closing_ < 0 && !dragging_) set_page(std::clamp(g_page + (dy < 0 ? 1 : -1), 0, Pages - 1));
    }
    bool key(const std::string& name) override {
        if (closing_ >= 0) return false;
        if (name == "Escape") {
            if (list_open_) list_open_ = false;
            else close_config();
            return true;
        }
        if (name == "PageUp" || name == "PageDown") {
            wheel(name == "PageUp" ? 1 : -1);
            return true;
        }
        return false;
    }

private:
    static constexpr int Pages = 9, Tabs = 11, FirstTab = 96;
    static constexpr double PageTop = 86; // the pages' pictures end at the screen's bottom, under the tabs' own
    double tab_bar_y(double c) const { return PageTop - height(419) - 48 * (1 - c); }

    struct Control {
        int row, page;
        Kind kind;
        int key, value, max;
        Json def;
        ExeButton button;
        bool flag = false; // one of ButtonEX.dat: `key` is a script's flag
        double x() const { return def["X"].as_double(); }
        double y() const { return def["Y"].as_double(); }
    };

    static bool own_keys(Kind kind) { return kind == Kind::Check || kind == Kind::CheckOff || kind == Kind::Slot; }
    int64_t now() const { return game_.now() * 60 / 1000; }
    static int frames() { return menu_frames(8, 16); }
    double counter() const {
        int64_t open = std::min<int64_t>(frames(), (closing_ < 0 ? now() : closing_) - opened_);
        if (closing_ >= 0) open = std::max<int64_t>(0, open - (now() - closing_));
        return static_cast<double>(open) / frames();
    }
    // The pages stand one below the other; a tab moves to its own, slower and slower (0x5f8a70).
    double scroll() const {
        const double t = std::clamp<double>(static_cast<double>(now() - paged_) / frames(), 0, 1);
        return g_page + (page_from_ - g_page) * (1 - t) * (1 - t);
    }

    Json button(int row) const { return game_.button_def(kParfaitRemakeButtonRows + row); }
    int number(int column) const { return game_.profile().number(kParfaitRemakeSystemColumns + column, 0); }
    int frame_of(int column) const { return game_.interface_frame(number(column)); }
    double height(int column) const {
        double x0, y0, x1, y1;
        return game_.frame_rect(frame_of(column), x0, y0, x1, y1) ? y1 : 0;
    }
    Settings& settings() const { return game_.settings(); }

    void add(int row, int page, Kind kind, int key, int value, int max) {
        Json d = button(row);
        if (d.is_null() || (d["On"].as_int(-1) < 0 && d["Extra"].as_int(-1) < 0)) return;
        // From left to right without, bright, plain, dark (0x54f5b0).
        static const int gradients[] = {0, 3, 2, 1};
        if (row >= 238 && row <= 241) value = gradients[value];
        controls_.push_back({row, page, kind, key, value, max, d, ExeButton::of(d)});
    }

    void step() {
        if (frame_ < 0) frame_ = now();
        for (; frame_ < now(); ++frame_) {
            for (auto& c : controls_) c.button.step();
            for (auto& t : tabs_) t.step();
        }
    }

    // --- What a control stands for ---
    int slider_key(const Control& c) const {
        if (c.row >= 260 && c.row <= 262) return c.key + 4 * g_colour;
        return c.row == 295 ? c.key + g_voice : c.key;
    }
    double value(const Control& c) const {
        const Settings& s = settings();
        const int key = slider_key(c);
        switch (key) {
        case 120: return s.text_speed / 32.0;
        case 130: return s.auto_speed / 32.0;
        case 133: return s.skip_speed / 8.0;
        case 150: return s.window_opacity;
        case 152: return s.master_volume;
        case 153: return s.bgm_volume;
        case 154: return s.se_volume;
        case 155: return s.voice_volume;
        case 156: return s.system_volume;
        case kOwn + 229: return s.slider(92);
        }
        if (c.row >= 260 && c.row <= 262 && !s.sliders.count(key) && g_colour < static_cast<int>(colours_.size())) {
            const auto& f = colours_[g_colour];
            return std::clamp(c.row == 260 ? f.r : c.row == 261 ? f.g : f.b, 0, 16) / 16.0;
        }
        return s.slider(key);
    }
    void set_value(const Control& c, double v) {
        Settings& s = settings();
        const int key = slider_key(c), steps = static_cast<int>(std::lround(v * c.max));
        switch (key) {
        case 120: s.text_speed = steps; break;
        case 130: s.auto_speed = steps; break;
        case 133: s.skip_speed = steps; break;
        case 150: s.window_opacity = v; break;
        case 152: s.master_volume = static_cast<float>(v); break;
        case 153: s.bgm_volume = static_cast<float>(v); break;
        case 154: s.se_volume = static_cast<float>(v); break;
        case 155: s.voice_volume = static_cast<float>(v); break;
        case 156: s.system_volume = static_cast<float>(v); break;
        case kOwn + 229: for (int k = 92; k <= 95; ++k) s.sliders[k] = v; break; // all four at once
        default: s.sliders[key] = v; break;
        }
        game_.apply_settings();
    }
    bool lit(const Control& c) const {
        const Settings& s = settings();
        if (c.flag) return game_.engine().global_flag(c.key) == c.value;
        switch (c.kind) {
        case Kind::Pair:
        case Kind::Radio: return s.option(c.key) == c.value;
        case Kind::Check: return s.option(c.key) != 0;
        case Kind::CheckOff: return s.option(c.key) == 0;
        case Kind::Button: break;
        default: return true;
        }
        switch (c.key) {
        case 293: return s.voice_switch_on(game_.profile(), g_voice) == (c.value == 0);
        case 296: return s.option(kParfaitRemakeSystemVoice) == -2;
        case 456: return c.value == g_voice;
        case 480: return s.option(kParfaitRemakeSystemVoice) == c.value;
        }
        return true;
    }

    // --- Drawing ---
    void draw_page(DrawList& list, int page, double top, double c) {
        const int a = static_cast<int>(256 * c);
        game_.draw_frame(list, game_.interface_frame(number(FirstPageColumn) + page), 0, top, c);
        if (page == 4 && g_voice < static_cast<int>(voice_pictures_.size()))
            game_.draw_frame(list, game_.interface_frame(number(FirstPageColumn) + voice_pictures_[g_voice]), number(511), top + number(512), c);
        for (auto& control : controls_) {
            if (control.page != page) continue;
            const double x = control.x(), y = top + control.y();
            if (control.kind == Kind::Slider) {
                const double knob = x + std::lround(value(control) * control.max) * control.def["Width"].as_double() / control.max;
                game_.draw_frame(list, control.def["On"].as_int(-1), knob, y, c);
                if (a >= 256)
                    game_.draw_frame_blit(list, control.def["On"].as_int(-1), knob, y, 0x2000,
                                          glow_colour(game_.profile(), control.button.hover_value(), control.button.pulse));
                continue;
            }
            if (control.kind == Kind::Command) game_.draw_frame(list, button(FirstMouseSlot)["On"].as_int(-1), x, y, c); // the plain tile
            control.button.draw(game_, list, x, y, lit(control), a);
            if (control.kind == Kind::Slot) draw_action(list, control, x, y, c);
        }
        if (page == 3) draw_texts(list, top, c);
    }

    // The action of a key or button on it, as large as the picture under it (0x56497e).
    void draw_action(DrawList& list, const Control& control, double x, double y, double alpha) {
        const int command = settings().option(control.key);
        for (int k = 0; command != 0 && k < kLastCommand - kFirstCommand; ++k) {
            if (command != 1 << k) continue;
            const int frame = button(kFirstCommand + k)["On"].as_int(-1);
            double x0, y0, x1, y1, bx0, by0, bx1, by1;
            if (!game_.frame_rect(frame, x0, y0, x1, y1) || !game_.frame_rect(control.def["On"].as_int(-1), bx0, by0, bx1, by1)) return;
            const double scale = std::min((bx1 - bx0) / (x1 - x0), (by1 - by0) / (y1 - y0));
            game_.draw_frame_stretched(list, frame, x + x0 * scale, y + y0 * scale, (x1 - x0) * scale, (y1 - y0) * scale, alpha);
        }
    }

    TextStyle font(int group, uint32_t rgb) const {
        TextStyle s;
        s.char_width = number(751 + 8 * group);
        s.font_size = number(752 + 8 * group);
        s.max_row_width = W;
        s.top = s.bottom = 0xFF000000u | rgb;
        s.gradient = false;
        s.outline = std::clamp(settings().option(144), 0, 2);
        return s;
    }
    uint32_t colour_of(int k) const {
        uint32_t rgb = 0;
        for (const auto& c : controls_)
            if (c.row >= 260 && c.row <= 262) {
                const auto it = settings().sliders.find(c.key + 4 * k);
                const auto& f = colours_[k];
                const int v = it != settings().sliders.end() ? static_cast<int>(std::lround(it->second * 16))
                                                             : c.row == 260 ? f.r : c.row == 261 ? f.g : f.b;
                rgb = rgb << 8 | static_cast<uint32_t>(std::clamp(v * 16, 0, 255));
            }
        return rgb;
    }
    // ConfigString.dat: the sample message, the font's name and the name of the character whose colour is set.
    void draw_texts(DrawList& list, double top, double c) {
        if (places_.size() < 3 || places_[0].size() < 3) return;
        const Settings& s = settings();
        auto centred = [&](int row, const std::string& text, uint32_t rgb) {
            draw_text(list, text, font(11, rgb), places_[row][1], top + places_[row][2], c, DrawInkCentre);
        };
        centred(1, s.font.empty() ? game_.profile().ui_text(13, "ＭＳ ゴシック") : s.font, 0xFFFFFF);
        if (g_colour < static_cast<int>(colours_.size())) centred(2, colours_[g_colour].name, colour_of(g_colour));

        const std::string text = game_.profile().text(kParfaitRemakeSystemColumns + 504, "");
        const std::u32string letters = utf8_to_utf32(text);
        // Typed at the text speed, kept as long as auto mode would, then again.
        const double each = (32 - s.text_speed) / 8.0;
        const int wait = (2 * static_cast<int>(letters.size()) + 100) * (32 - std::clamp(s.auto_speed, 0, 32)) / 20 + 1;
        const int64_t period = static_cast<int64_t>(each * letters.size()) + wait + 30;
        const int64_t t = (now() - opened_) % std::max<int64_t>(1, period);
        const int shown = each <= 0 ? static_cast<int>(letters.size()) : std::min<int>(static_cast<int>(letters.size()), static_cast<int>(t / each));
        int speaker = static_cast<int>(colours_.size()) - 1;
        for (int k = 0; k < static_cast<int>(colours_.size()); ++k)
            if (colours_[k].name == game_.profile().text(kParfaitRemakeSystemColumns + 503, "")) speaker = k;
        if (speaker < 0) return;
        TextStyle style = font(1, colour_of(speaker));
        draw_text(list, letters, {}, style, places_[0][1], top + places_[0][2] - style.font_size / 2, shown, c);
    }

    // The characters under the box that names the one picked, one row each (columns 515-518).
    double list_row(int k) const { return button(259)["Y"].as_double() + 19 * (k + 1); }
    void draw_colour_list(DrawList& list, double top) {
        const int count = static_cast<int>(colours_.size());
        const double x = button(259)["X"].as_double();
        for (int k = 0; k < count; ++k) {
            const double y = top + list_row(k);
            game_.draw_frame(list, frame_of(k == 0 ? ListColumn : k == count - 1 ? ListColumn + 2 : ListColumn + 1), x, y);
            if (k == list_hover_) game_.draw_frame(list, button(259)["Extra"].as_int(-1), x, y);
            draw_text(list, colours_[k].name, font(11, colour_of(k)), x, y, 1.0, DrawInkCentre);
        }
    }

    // --- Pointing and pressing ---
    int tab_at() {
        const double y = tab_bar_y(counter());
        for (int k = 0; k < Tabs; ++k) {
            const Json d = button(FirstTab + k);
            if (tabs_[k].hit(game_, d["X"].as_double(), y + d["Y"].as_double(), px_, py_)) return k;
        }
        return -1;
    }
    Control* control_at() {
        const double py = py_ - PageTop;
        if (py < 0) return nullptr;
        for (auto& c : controls_) {
            if (c.page != g_page) continue;
            const double w = c.def["Width"].as_double();
            if (c.kind == Kind::Slider ? px_ >= c.x() - 6 && px_ < c.x() + w + 6 && py >= c.y() - 12 && py < c.y() + 12
                                       : c.button.hit(game_, c.x(), c.y(), px_, py))
                return &c;
        }
        return nullptr;
    }
    void hover() {
        if (list_open_) {
            list_hover_ = -1;
            for (int k = 0; k < static_cast<int>(colours_.size()); ++k)
                if (std::abs(px_ - button(259)["X"].as_double()) < 108 && std::abs(py_ - PageTop - list_row(k)) < 9.5) list_hover_ = k;
            return;
        }
        const int tab = tab_at();
        Control* over = tab >= 0 ? nullptr : control_at();
        ExeButton* b = tab >= 0 ? &tabs_[tab] : over ? &over->button : nullptr;
        if (b != hovered_) {
            if (hovered_) hovered_->hovered = false;
            if (b) b->hovered = true, game_.play_system_se(0);
            hovered_ = b;
        }
        std::string help = tab >= 0 ? button(FirstTab + tab)["Help"].as_string() : over ? over->def["Help"].as_string() : "";
        if (over && over->kind == Kind::Slot) {
            const int command = settings().option(over->key);
            for (int k = 0; k < kLastCommand - kFirstCommand; ++k)
                if (command == 1 << k) help = button(kFirstCommand + k)["Help"].as_string();
        }
        game_.show_help(help, px_, py_);
    }
    void drag(const Control& c, double x) {
        const double w = c.def["Width"].as_double();
        if (w > 0) set_value(c, std::round(std::clamp((x - c.x()) / w, 0.0, 1.0) * c.max) / c.max);
    }
    void release() {
        dragging_ = nullptr;
        if (held_ < 0) return;
        Control* c = control_at();
        // Let go where it was taken: it stays with the pointer until the next press.
        if (c && c->kind == Kind::Command && c->value == held_ && !carried_) {
            carried_ = true;
            return;
        }
        put(c);
    }
    void put(Control* c) {
        if (c && c->kind == Kind::Slot) {
            const int command = kFirstCommand + held_ == kLastCommand ? 0 : 1 << held_;
            settings().options[c->key] = command;
            game_.play_system_se(1);
        }
        held_ = -1, carried_ = false;
    }
    void press(Control& c, double x) {
        Settings& s = settings();
        if (held_ >= 0) return put(&c);
        game_.play_system_se(1);
        if (c.flag) return game_.engine().set_global_flag(c.key, c.value);
        switch (c.kind) {
        case Kind::Slider:
            dragging_ = &c;
            return drag(c, x);
        case Kind::Pair:
        case Kind::Radio: s.options[c.key] = c.value; break;
        case Kind::Check:
        case Kind::CheckOff: s.options[c.key] = s.option(c.key) ? 0 : 1; break;
        case Kind::Command: held_ = c.value, carried_ = false; return;
        case Kind::Slot: return;
        case Kind::Button: press_button(c); break;
        }
        game_.apply_settings();
    }
    void press_button(const Control& c) {
        Settings& s = settings();
        const int spoken = s.option(kParfaitRemakeSystemVoice);
        switch (c.key) {
        case 135: return game_.cycle_font(-1);
        case 136: return game_.cycle_font(1);
        case 259: list_open_ = true, list_hover_ = -1; return;
        case 263: for (int k = 0; k < 3; ++k) s.sliders.erase(200 + 4 * g_colour + k); return;
        // VolumeTestFileName.dat: BGM, sound effect, voice, then a system voice for each character.
        case 275: return game_.play_volume_test("bgm", test_name(0), s.bgm_volume);
        case 277: return game_.play_volume_test("se9", test_name(1), s.se_volume);
        case 279: return game_.play_volume_test("voice", test_name(2), s.voice_volume);
        case 283: return game_.play_system_se(1);
        case 285: return game_.play_volume_test("sysvoice", test_name(5 + std::clamp(spoken, 0, 5)), s.slider(kOwn + 284));
        case 292: return game_.play_volume_test("voice", test_name(12 + g_voice), s.voice_volume * s.slider(kParfaitRemakeVoiceVolumes + g_voice));
        case 293: s.options[1309 + g_voice] = c.value == 0 ? 1 : 0; return;
        case 296: s.options[kParfaitRemakeSystemVoice] = spoken == -2 ? 0 : -2; return;
        case 456: g_voice = c.value; return;
        case 480: s.options[kParfaitRemakeSystemVoice] = c.value; return;
        }
    }
    std::string test_name(int row) const {
        const auto rows = game_.engine().string_column("VolumeTestFileName.dat");
        return row < static_cast<int>(rows.size()) ? rows[row] : "";
    }
    void pick_colour() {
        if (list_hover_ >= 0) g_colour = list_hover_, game_.play_system_se(1);
        list_open_ = false;
    }

    void press_tab(int k) {
        game_.play_system_se(1);
        if (k < Pages) return set_page(k);
        const bool all = k == Pages + 1;
        game_.confirm(4, [this, all] {
            if (all) {
                settings().reset_to_defaults();
                game_.engine().reset_button_ex_defaults();
            } else {
                reset_page();
            }
            game_.apply_settings();
        });
    }
    void reset_page() {
        Settings& s = settings();
        Settings fresh = s;
        fresh.reset_to_defaults();
        for (const auto& c : controls_) {
            if (c.page != g_page || c.flag) continue;
            if (c.kind == Kind::Slider) {
                if (c.row >= 260 && c.row <= 262)
                    for (size_t k = 0; k < colours_.size(); ++k) s.sliders.erase(c.key + static_cast<int>(4 * k));
                else if (c.row == 295)
                    for (size_t k = 0; k < voice_pictures_.size(); ++k) s.sliders.erase(c.key + static_cast<int>(k));
                else s.sliders.erase(c.key);
            } else {
                s.options.erase(c.key);
            }
        }
        if (g_page == 0) s.window_opacity = fresh.window_opacity;
        if (g_page == 3) s.text_speed = fresh.text_speed, s.auto_speed = fresh.auto_speed, s.skip_speed = fresh.skip_speed, s.font.clear();
        if (g_page == 4) {
            s.use_default_volumes();
            s.options.erase(kParfaitRemakeSystemVoice);
            for (size_t k = 0; k < voice_pictures_.size(); ++k) s.options.erase(1309 + static_cast<int>(k));
        }
    }
    void set_page(int page) {
        if (page == g_page) return;
        page_from_ = scroll();
        paged_ = now();
        g_page = page;
        if (hovered_) hovered_->hovered = false;
        hovered_ = nullptr;
    }
    void close_config() {
        game_.save_settings();
        close();
    }

    static constexpr int FirstPageColumn = 519, ListColumn = 515, FirstMouseSlot = 421;

    int64_t opened_, closing_ = -1, paged_ = -1000, frame_ = -1;
    double page_from_;
    std::vector<Control> controls_;
    std::array<ExeButton, Tabs> tabs_;
    ExeButton* hovered_ = nullptr;
    Control* dragging_ = nullptr;
    std::vector<Engine::FontColorEntry> colours_;
    std::vector<std::vector<int>> places_;
    std::vector<int> voice_pictures_;
    bool list_open_ = false, carried_ = false;
    int list_hover_ = -1, held_ = -1; // the action being put on a key
    double px_ = -1, py_ = -1;
};

} // namespace

std::unique_ptr<GameScreen> make_parfait_remake_config_screen(Game& game) { return std::make_unique<ConfigScreen>(game); }

} // namespace nexas
