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

// --- Save / load (SaveMenu.png rows 61/62, SaveMenuNo digits 63-72, NoData 86) ---

class SaveScreen : public HitScreen {
public:
    SaveScreen(Game& game, bool save) : HitScreen(game), save_(save) {}

    void draw(DrawList& list) override {
        hits_.clear();
        game_.fill(list, 0, 0, W, H, 0xC8000000);
        draw_text(list, save_ ? "セーブ" : "ロード", style(22, 20), 20, 8);
        Engine& engine = game_.engine();
        for (int i = 0; i < SlotsPerPage; ++i) {
            int slot = page_ * SlotsPerPage + i + 1;
            Json info = engine.save_info(slot);
            double rx = 15, ry = 40 + i * 54;
            bool enabled = save_ || !info.is_null();
            double opacity = enabled ? 1 : 0.6;
            game_.draw_frame(list, enabled && hot(rx, ry, 770, 50) ? 62 : 61, rx, ry, opacity);

            std::string digits = std::to_string(slot);
            double x = 14 - (digits.size() - 1) * 4.5;
            for (char c : digits) {
                game_.draw_frame(list, 63 + (c - '0'), rx + x, ry + 25, opacity);
                x += 9;
            }
            std::string thumb = game_.thumbnail_path(slot);
            std::error_code ec;
            if (!info.is_null() && std::filesystem::exists(std::filesystem::u8path(thumb), ec))
                game_.draw_texture(list, {"", thumb + "|" + std::to_string(thumb_version_), false, {}}, rx + 40, ry + 4, 56, 42, opacity);
            else if (!game_.frame_pieces(86).empty())
                game_.draw_frame_stretched(list, 86, rx + 40, ry + 4, 56, 42, opacity);

            std::string time = info.is_null() ? "NO DATA" : format_time(info["Time"].as_string());
            draw_text(list, time, style(16, 14), rx + 110, ry + 5, opacity);
            if (!info.is_null()) {
                TextStyle s = style(16, 14);
                s.max_row_width = 620;
                draw_text(list, info["Summary"].as_string(), s, rx + 110, ry + 26, opacity);
            }
            hits_.push_back({rx, ry, 770, 50, [this, slot] { choose(slot); }, "", enabled});
        }

        // Page tabs and back
        for (int p = 0; p < Pages; ++p) {
            TextStyle s = style(18, 16);
            s.top = p == page_ ? 0xFFFFE6F0 : 0xFFC8C8C8;
            s.bottom = p == page_ ? 0xFFF096BE : 0xFF787878;
            double x = 300 + p * 80;
            draw_text(list, std::to_string(p * SlotsPerPage + 1) + "-" + std::to_string((p + 1) * SlotsPerPage), s, x, 8);
            hits_.push_back({x, 8, 70, 24, [this, p] { page_ = p; }});
        }
        text_button(list, "戻る", 18, 720, 8, [this] { close(); });
    }

    void wheel(double dy) override { page_ = std::clamp(page_ - (dy > 0 ? 1 : dy < 0 ? -1 : 0), 0, Pages - 1); }

private:
    static constexpr int SlotsPerPage = 10, Pages = 5;

    static std::string format_time(const std::string& iso) {
        // "2026-11-30T18:13:41…" → "2026/11/30 18:13"
        if (iso.size() < 16) return iso;
        std::string s = iso.substr(0, 16);
        s[4] = '/';
        s[7] = '/';
        s[10] = ' ';
        return s;
    }

    void choose(int slot) {
        if (save_) {
            game_.save_slot(slot);
            ++thumb_version_;
            return;
        }
        on_close = nullptr; // loading replaces the script position; the caller is not resumed
        Game& game = game_;
        game.close_screen(); // destroys this screen
        game.load_slot(slot);
    }

    bool save_;
    int page_ = 0;
    int thumb_version_ = 0;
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
