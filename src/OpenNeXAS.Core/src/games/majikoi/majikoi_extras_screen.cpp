// Majikoi extras screen (CExtraMode 0x488870: CG, music, replay, event).
#include "game.h"
#include "ui/ui_shared.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>

namespace nexas {

using namespace screen_ui;

namespace {

// The text of the extras' event panel: type 0x400, window-type table entry 10 (0x57d288): size
// group 14 (columns 480-483), wrapped at the panel's width.
TextStyle extras_text_style(const GameProfile& p, uint32_t rgb, int width) {
    TextStyle s;
    s.char_width = p.ui_number(480, 16);
    s.font_size = p.ui_number(481, 21);
    s.row_pitch = s.font_size + p.ui_number(483, 0);
    s.max_row_width = width;
    s.top = s.bottom = 0xFF000000u | rgb;
    s.gradient = false;
    s.outline = 0;
    return s;
}

// A text whose rows are each centred in `width` (CString +0x1c4, set by entry field 5 = 2; the
// row's glyphs moved at each row end by (width - glyph width - last glyph's x + first glyph's x) /
// 2, toward zero, 0x46c200).
void draw_centred_rows(DrawList& list, const std::string& utf8, const TextStyle& style, double x, double y, int width,
                       double opacity) {
    auto runs = layout_text(utf8_to_utf32(utf8), {}, style);
    std::map<int, std::pair<double, double>> rows; // row → first and last glyph x
    for (const auto& r : runs) {
        double gx = r.x;
        for (char32_t c : r.text) {
            auto it = rows.find(r.row);
            if (it == rows.end()) rows[r.row] = {gx, gx};
            else it->second.second = gx;
            gx += c < 0x80 || (c >= 0xFF61 && c <= 0xFF9F) || c == 0xA5 || c == 0x203E ? r.w / 2 : r.w;
        }
    }
    TextStyle one = style;
    one.max_row_width = 1e9;
    for (const auto& r : runs) {
        const auto& row = rows[r.row];
        double offset = std::trunc((width - style.char_width - row.second + row.first) / 2);
        draw_text(list, utf32_to_utf8(r.text), one, x + r.x + offset, y + r.y, opacity);
    }
}

// --- Extras (CExtraMode 0x488870; docs/engine-notes.md, "Extras") ---
//
// One screen for the CG, music, 回想 and event modes (builtins 0x005-0x008, [0x632cec] = 0x1000 /
// 0x2000 / 0x4000 / 0x8000): a page of items (CThumbnail kinds) laid out from System.dat, scrolled by
// rows with the scroll bar, the title bar, the mode bar at the top (Button.dat rows 60-63) and the
// sound bar at the bottom (rows 49-54). A left click opens an item, a middle click marks it into
// the play list (CPlayList), a right click stops the music or closes the screen.

namespace extras {

// CGMode.dat entries (S, A): the Visual row and its option bits.
constexpr int CgRow = 0xffff, CgHidden = 0x40000000;

constexpr int Modes = 4; // CG, music, 回想, event; the character mode (0x10000) is not done

// The first row shown in each mode, kept between openings ([0x632830] + 4 × mode).
int g_scroll[Modes] = {0, 0, 0, 0};
// The play list (list 0x64b7a0): the entries marked with a middle click, in order, and its mode.
std::vector<int> g_list;
int g_list_mode = -1;
int g_list_pos = -1; // the list entry playing ([0x64b7bc]), -1 when the pick was not listed

// System.dat columns of each mode's page (0x48b360): columns, rows, first item's x / y, the
// items' x / y step.
struct Page {
    int cols, rows, x, y, dx, dy;
};
Page page_of(const GameProfile& p, int mode) {
    if (!p.is_majikoi_family()) {
        if (mode == 1 || mode == 3) return {2, 10, 16, 48, 374, 48};
        return {5, 4, 12, 54, 152, 120};
    }
    int c = 276 + 6 * mode;
    return {std::max(1, p.ui_number(c, 5)), std::max(1, p.ui_number(c + 1, 4)), p.ui_number(c + 2, 12), p.ui_number(c + 3, 64),
            p.ui_number(c + 4, 152), p.ui_number(c + 5, 116)};
}

} // namespace extras

class ExtrasScreen : public GameScreen {
public:
    // mode: 0 CG … 3 event; allowed: bit k for mode k (the builtin's argument, [0x57ee4c] + 4k);
    // play(mode, entry): a 回想 or event picked, to run once the screen is gone.
    ExtrasScreen(Game& game, int mode, int allowed, std::function<void(int, int)> play)
        : GameScreen(game), mode_(mode), allowed_(allowed), play_(std::move(play)),
          opened_frame_(game.now() * 60 / 1000) {
        Engine& e = game_.engine();
        cycles_ = e.profile().generation == Generation::MajikoiS || e.profile().generation == Generation::MajikoiA;
        cg_ = e.int_table("CGMode.dat");
        for (const auto& r : e.int_table("MusicMode.dat")) music_.push_back(r.empty() ? -1 : r[0]);
        if (music_.empty() && e.profile().generation == Generation::Parfait) {
            const SpmFile* ani = e.load_spm("ExtraModeBGMName.ani");
            int bgm_n = e.bgm_table() ? e.bgm_table()->count() : 0;
            int n = ani ? std::min(static_cast<int>(ani->frames.size()), bgm_n) : bgm_n;
            for (int i = 0; i < n; ++i) music_.push_back(i);
        }
        scene_ = e.int_table("Scene.dat");
        auto replay_table = e.int_table("ReplayMode.dat");
        if (scene_.empty() && !replay_table.empty() && replay_table[0].size() > 1) {
            // Parfait (SceneInfo.dat) & Aozora (ReplayMode.dat): each row i IS scene i's visuals list.
            scene_ = std::move(replay_table);
            for (int i = 0; i < static_cast<int>(scene_.size()); ++i) replay_.push_back(i);
        } else {
            for (const auto& r : replay_table) replay_.push_back(r.empty() ? -1 : r[0]);
        }
        for (const auto& r : e.int_table("EventMode.dat")) event_.push_back(r.empty() ? -1 : r[0]);
        for (int k = 0; k < 6; ++k) sound_buttons_[k] = ExeButton::of(game_.button_def(49 + k));
        for (int k = 0; k < Modes; ++k) mode_buttons_[k] = ExeButton::of(game_.button_def(60 + k));
        for (int k = 0; k < 5; ++k) show_buttons_[k] = ExeButton::of(game_.button_def(55 + k));
        // State 0 (0x489c82): 0x48b0b0 then the page at once (0x48b360), which ends with a
        // crossfade (0x432100 (20)) from the screen before.
        build();
        page_frame_ = built_frame_;
        begin_fade(game_.world_picture());
    }

    void draw(DrawList& list) override;
    void pointer(int type, double x, double y, int button) override;
    void wheel(double dy) override;
    bool key(const std::string& name) override;

private:
    static constexpr int Modes = extras::Modes;
    static int FadeFrames() { return menu_frames(8, 16); }

    struct Item {
        int entry = -1;          // index into the mode's table (row of the page × cols + cell)
        bool valid = false;      // +0x139: the entry exists
        bool seen = false;       // +0x13a: seen / heard
        int total = 0;           // CG / 回想: the entry's pictures, seen or not (+0x2c0)
        std::vector<int> visuals; // CG / 回想: the seen ones (+0x140)
        std::vector<int> thumbs;  // the pictures the thumbnail shows (S +0x470): those without CgHidden
        int thumb = 0;            // which one now (S +0x674)
        int bgm = -1, event = -1, character = -1;
        int hover = 0, pulse = 0; // hover counter (8 frames to 192) and the glow pulse (64 frames)
        bool hovered = false;
        int pan = 0, phase = 0;  // CG / 回想: the thumbnail's pan (64 frames a side, 4 sides)
    };

    int count() const;
    // The items of the page at the scroll position, fading in (0x48b360).
    void build();
    void step(int64_t frame);
    double bar_c(int64_t frame) const;
    double page_c(int64_t frame) const; // the title and scroll bars' counter (made with the page)
    // The frame the items' boxes use, by mode (System.dat 268-273).
    int box_frame() const;
    void draw_item(DrawList& list, const Item& it, double x, double y, int a);
    void draw_picture(DrawList& list, const Item& it, double x, double y, double cw, double ch, int a);
    int item_at(double px, double py);
    void open(Item& it);
    void mark(Item& it);
    void locked();
    void switch_mode(int mode);
    void stop_music();
    void play_music(int bgm);
    void sound_button(int k);
    int music_entry(int bgm) const;
    void play_listed();
    void move_music(int d);
    // CG viewer ([0x632cec] = 0x20000, CExtraMode state 4, 0x48a80d): the pictures one at a time.
    void draw_viewer(DrawList& list, int64_t frame);
    void viewer_pointer(int type, double x, double y, int button);
    void open_viewer(std::vector<int> pictures);
    void close_viewer();               // 0x48bcf0
    void viewer_show(int index, bool fade); // 0x48eac0
    void viewer_advance();             // a click, A, the slideshow: the next, after the last back
    void viewer_move(int d, bool fade); // 0x48f000 / 0x48f0c0: previous / next, none past the ends
    // The list (state 2) or the viewer, as the screen shows it; a capture of it for a crossfade.
    void draw_list(DrawList& list, int64_t frame);
    void draw_content(DrawList& list, int64_t frame);
    void draw_page(DrawList& list, int64_t frame); // background, items, scroll and title bars
    void draw_bars(DrawList& list, int64_t frame); // the mode and sound bars, the event panels
    void begin_fade(DrawList old_pic);
    // The slideshow bar (CSlideshowBar 0x4839d0, update 0x483c20).
    void step_slideshow_bar();
    void draw_slideshow_bar(DrawList& list);
    double slideshow_bar_y() const;
    int slideshow_control_at(double x, double y) const;
    void slideshow_button(int k);
    void drag_speed(double x);
    std::string help_at(double x, double y);

    int mode_, allowed_;
    bool cycles_ = false; // S / A: a thumbnail shows its pictures in turn
    std::function<void(int, int)> play_;
    int64_t opened_frame_, built_frame_ = 0, stepped_ = -1, page_frame_ = 0;
    // A mode switch (0x48b0b0, state 6): the old page's items, scroll bar and title bar counting
    // back (their state 6, vt+8) while the screen waits max(1, (32 - [0x632ac8]) × 8 / 16) frames
    // from the last switch (+0xd4), then the new page (0x48b360).
    struct Leaving {
        std::vector<Item> items;
        int mode = 0;
        std::unique_ptr<ScrollBar> bar;
        int64_t start = 0, wait_from = 0;
    };
    std::optional<Leaving> leaving_;
    void finish_switch(int64_t frame);
    std::vector<std::vector<int>> cg_, scene_;
    std::vector<int> music_, replay_, event_;
    std::vector<Item> items_;
    std::unique_ptr<ScrollBar> bar_;
    int built_scroll_ = -1;
    ExeButton sound_buttons_[6], mode_buttons_[Modes], show_buttons_[5];
    bool hide_ = false;        // row 49: the items and bars hidden
    int playing_bgm_ = -1;     // [0x6322bc]: the track played from here
    // The play list in music mode: frames without a sounding BGM (+0x314) and whether the
    // track has been sent fading out after its first loop (the BGM object's state 5).
    int track_gap_ = 0;
    bool bgm_fading_ = false;
    // CG viewer
    std::vector<int> viewer_;
    int viewer_index_ = 0;
    int64_t viewer_frame_ = 0; // auto advance: frames since the picture showed (+0x310)
    double mx_ = 0, my_ = 0;
    // The crossfade the viewer starts (0x432100 (20) → CCrossFade 0x494730): the screen before and
    // after, its counter t of n frames. While it runs ([0x641118] set) the viewer takes no input
    // and its slideshow does not count (0x48a80d); the list's state (0x489d4f) does not check it.
    struct Fade {
        int old_id = 0, new_id = 0;
        DrawList old_pic, new_pic;
        int t = 0, n = 1;
    };
    std::optional<Fade> fade_;
    // The slideshow bar: its slide counter (+0x74, 0..FadeFrames()), shown (+0x90 2) or not (5, as
    // made), the control under the pointer (0-3 rows 55-58, 4 the slider row 59; the hovered
    // object [0x632ce8] + 0x24), and the slider being dragged.
    int ss_t_ = 0;
    bool ss_shown_ = false;
    int ss_hover_ = -1;
    bool ss_drag_ = false;
    // The mouse in use ([0x57eecb], 0x427090): set by a pointer move, click or wheel; cleared by a
    // key, or after 128 frames without one ([0x57eec4]).
    bool mouse_used_ = false;
    int mouse_idle_ = 0;
    // Event panels (CEventInfo 0x45c130, made by 0x43b1d0): the one for the hovered event last,
    // the ones let go before it fading out.
    struct EventPanel {
        int left = 0, top = 0, right = 0, bottom = 0; // +0x114 / +0x118 / +0x11c / +0x120
        int sep = -1, sep2 = -1, text2_y = 0;          // +0x148 / +0x14c: rules under the lines
        Json info;
        Mode2Counter fade;
        bool closing = false;                          // state 6
    };
    std::vector<EventPanel> panels_;
    int panel_entry_ = -1; // the event entry whose panel is shown ([0x64113c])
    std::map<int, int64_t> marked_at_; // when each play list entry was marked here (its marker's fade)
    struct FadingMarker {
        int mode = 0, entry = -1, number = 0;
        int64_t start = 0;
    };
    std::vector<FadingMarker> fading_markers_; // CPlayList vt+2 (0x493200): 256 → 0 by 32/frame
    void hover_panel(int hit);
    int key_index_ = 0;                // +0x2d0: the item the keys last chose
    void key_hover(int i);             // 0x48be60
    int nearest(int from, int dir) const; // 0x4302d0
    void key_move(int dir);            // the list's pad bits (0x489ffd …)
    void open_panel(int item);
    void close_panel();
    void draw_panel(DrawList& list, const EventPanel& panel);
};

int ExtrasScreen::count() const {
    switch (mode_) {
    case 0: return static_cast<int>(cg_.size());
    case 1: return static_cast<int>(music_.size());
    case 2: return static_cast<int>(replay_.size());
    default: return static_cast<int>(event_.size());
    }
}

void ExtrasScreen::build() {
    const GameProfile& p = game_.profile();
    Engine& e = game_.engine();
    extras::Page pg = extras::page_of(p, mode_);
    int total_rows = (count() + pg.cols - 1) / pg.cols;
    int& scroll = extras::g_scroll[mode_];
    scroll = std::clamp(scroll, 0, std::max(0, total_rows - pg.rows));
    // A scroll refresh updates the items in place (0x60a970 → item vt+0x1c): their fade, hover
    // and pulse state carry on. Only a new page (opening or a mode switch) starts the fade again.
    bool refresh = game_.profile().is_baldr_sky() && !leaving_ && built_scroll_ >= 0 &&
                   static_cast<int>(items_.size()) == pg.cols * pg.rows;
    std::vector<Item> previous;
    if (refresh) previous = std::move(items_);
    if (!bar_ || built_scroll_ < 0) bar_ = std::make_unique<ScrollBar>(game_, &scroll, total_rows, pg.rows, 1);
    built_scroll_ = scroll;
    if (!refresh) built_frame_ = game_.now() * 60 / 1000;
    items_.assign(pg.cols * pg.rows, Item{});
    if (refresh)
        for (int i = 0; i < static_cast<int>(previous.size()); ++i) {
            items_[i].hover = previous[i].hover;
            items_[i].pulse = previous[i].pulse;
            items_[i].hovered = previous[i].hovered;
        }
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        Item& it = items_[i];
        it.entry = scroll * pg.cols + i;
        it.pan = pg.cols * pg.rows - i; // +0x2c8 starts at cols × rows - the cell (0x487af6)
        if (it.entry >= count()) continue;
        it.valid = true;
        // S 0x4ee242 / A-1 0x506d79: an entry's low 16 bits are the Visual row; CgHidden keeps the picture
        // out of the thumbnail (it still counts and shows in the viewer, 0x5379bb). With only such ones
        // seen the thumbnail is the first seen (0x4ee4e8).
        auto pictures = [&](const std::vector<int>& row, int list) {
            for (int v : row) {
                if (v < 0) continue;
                ++it.total;
                int visual = v & extras::CgRow;
                if (!e.global_list(list, visual)) continue;
                it.visuals.push_back(visual);
                if (!(v & extras::CgHidden)) it.thumbs.push_back(visual);
            }
            if (it.thumbs.empty() && !it.visuals.empty()) it.thumbs.push_back(it.visuals[0]);
        };
        switch (mode_) {
        case 0: // CCGThumbnail 0x487a00: the CG's pictures seen (list 0x162 by Visual row)
            pictures(cg_[it.entry], 0x162);
            it.seen = !it.visuals.empty();
            break;
        case 1: // CBGMThumbnail 0x487240: heard (list 0x164 by Bgm.dat row)
            it.bgm = music_[it.entry];
            it.seen = it.bgm >= 0 && e.global_list(0x164, it.bgm) != 0;
            break;
        case 2: { // CReplayThumbnail 0x493500: the scene seen (list 0x166), its Scene.dat pictures
            int s = replay_[it.entry];
            if (s >= 0 && s < static_cast<int>(scene_.size()) && e.global_list(0x166, s)) {
                for (int v : scene_[s]) if (v >= 0) ++it.total, it.visuals.push_back(v);
            }
            it.seen = !it.visuals.empty();
            break;
        }
        default: // CEventThumbnail 0x488640: seen (list 0x168 by Event.dat row)
            it.event = event_[it.entry];
            it.seen = it.event >= 0 && e.global_list(0x168, it.event) != 0;
            it.character = e.event_character(it.event);
            break;
        }
    }
    // A scroll refreshes the items (0x4886c5): the one under the pointer shows its new event's
    // panel when that one is seen (0x488735 → 0x488780); otherwise the old panel stays.
    if (mode_ == 3 && panel_entry_ >= 0) {
        int hit = item_at(mx_, my_);
        if (hit >= 0 && items_[hit].seen && items_[hit].entry != panel_entry_) open_panel(hit);
    }
}

double ExtrasScreen::bar_c(int64_t frame) const {
    return std::clamp(static_cast<double>(frame - opened_frame_) / FadeFrames(), 0.0, 1.0);
}

double ExtrasScreen::page_c(int64_t frame) const {
    if (leaving_) return 1 - std::clamp(static_cast<double>(frame - leaving_->start) / FadeFrames(), 0.0, 1.0);
    return std::clamp(static_cast<double>(frame - page_frame_) / FadeFrames(), 0.0, 1.0);
}

int ExtrasScreen::box_frame() const {
    const GameProfile& p = game_.profile();
    static const int cols[Modes] = {268, 272, 270, 273}, fallback[Modes] = {231, 235, 233, 236};
    return game_.interface_frame(p.ui_number(cols[mode_], fallback[mode_]));
}

void ExtrasScreen::step(int64_t frame) {
    if (stepped_ < 0) stepped_ = frame;
    for (; stepped_ < frame; ++stepped_) {
        for (auto& it : items_) {
            it.hover = std::clamp(it.hover + (it.hovered ? 1 : -1), 0, 8);
            it.pulse = (it.pulse + 1) % 64;
            // CCGThumbnail 0x4874b0: every 64 frames the pan moves on to the next side.
            // S 0x4ed9f0 / A-1 0x506570 also go on to the entry's next picture; Majikoi has only the first.
            if (++it.pan >= 64) {
                it.pan = 0, it.phase = (it.phase + 1) % 4;
                if (cycles_ && !it.thumbs.empty()) it.thumb = (it.thumb + 1) % static_cast<int>(it.thumbs.size());
            }
        }
        for (auto& b : sound_buttons_) b.step();
        for (auto& b : mode_buttons_) b.step();
        for (auto& b : show_buttons_) b.step();
        if (mouse_used_ && ++mouse_idle_ >= 0x80) mouse_used_ = false;
        step_slideshow_bar();
        if (fade_ && ++fade_->t >= fade_->n) fade_.reset();
        if (leaving_ && stepped_ + 1 - leaving_->wait_from >= FadeFrames()) finish_switch(stepped_ + 1);
        // Music mode with the play list on an entry (0x489bcb): a track that has reached its end
        // once fades out over 400 / 100 s (0x41c8d0: 240 frames); with no BGM sounding, after
        // 180 frames the next entry (0x48f1b0).
        if (mode_ == 1 && viewer_.empty() && !extras::g_list.empty() && extras::g_list_pos >= 0) {
            if (!game_.bgm_playing()) {
                if (++track_gap_ > 180) {
                    move_music(1);
                    track_gap_ = 0;
                }
            } else if (game_.bgm_loops() > 0 && !bgm_fading_) {
                game_.stop_bgm(4000);
                bgm_fading_ = true;
            }
        }
        // The event panels (0x45d8f0): state 3 counts up to 2; state 6 counts back, then the panel goes.
        for (auto& panel : panels_) panel.closing ? panel.fade.back() : panel.fade.step();
        panels_.erase(std::remove_if(panels_.begin(), panels_.end(),
                                     [](const EventPanel& e) { return e.closing && e.fade.at_start(); }),
                      panels_.end());
        if (!viewer_.empty() && !fade_) {
            // Slideshow speed (row 59, [0x632988], 0..32, 0 = off): +0x310 counts while nothing is
            // under the pointer; past (35 - speed) × 10 frames the next picture, after the last
            // back to the list without a sound (0x48a959).
            const auto& sliders = game_.settings().sliders;
            int speed = sliders.count(59) ? static_cast<int>(std::lround(sliders.at(59) * 32)) : 0; // 0 at 0x408125
            if (speed > 0 && ss_hover_ < 0) ++viewer_frame_;
            if (viewer_frame_ > (35 - speed) * 10) viewer_advance();
        }
    }
    if (!leaving_ && built_scroll_ != extras::g_scroll[mode_]) build();
}

void ExtrasScreen::draw_picture(DrawList& list, const Item& it, double x, double y, double cw, double ch, int a) {
    if (it.thumbs.empty()) return;
    Json t = game_.engine().visual_thumbnail(it.thumbs[it.thumb % it.thumbs.size()]);
    if (t.is_null()) return;
    AssetRef ref{t["Archive"].as_string(), t["File"].as_string()};
    int w = 0, h = 0;
    if (!game_.engine().size_of(ref, w, h)) return;
    // Full-size fallback image (when no thumbnail exists): scale to fit cw × ch instead of cropping a corner.
    bool full_scale = w > static_cast<int>(cw) * 2 || h > static_cast<int>(ch) * 2;
    // The window cw × ch moves along the picture's edges (0x487540): right, down, left, up.
    int t64 = it.pan, sx = 0, sy = 0, ex = std::max(0, w - static_cast<int>(cw)), ey = std::max(0, h - static_cast<int>(ch));
    if (!full_scale) {
        switch (it.phase) {
        case 0: sx = ex * t64 / 64; break;
        case 1: sx = ex, sy = ey * t64 / 64; break;
        case 2: sx = ex - ex * t64 / 64, sy = ey; break;
        default: sy = ey - ey * t64 / 64; break;
        }
    }
    int tex = game_.texture({ref.archive, ref.file, false, {}});
    auto item = [&](int32_t blit, uint32_t colour) {
        DrawItem& d = list.add(DrawKind::Sprite);
        d.texture = tex;
        d.sx = static_cast<float>(sx), d.sy = static_cast<float>(sy);
        d.sw = static_cast<float>(full_scale ? w : std::min<double>(cw, w));
        d.sh = static_cast<float>(full_scale ? h : std::min<double>(ch, h));
        d.x = static_cast<float>(x), d.y = static_cast<float>(y);
        d.w = static_cast<float>(full_scale ? cw : d.sw);
        d.h = static_cast<float>(full_scale ? ch : d.sh);
        d.aux = blit;
        d.color = colour;
        d.opacity = static_cast<float>(a / 256.0);
    };
    item(a < 256 ? 0x80 : 0, 0);
    if (a >= 256) {
        uint32_t glow = glow_colour(game_.profile(), it.hover * 192 / 8, it.pulse);
        if (glow) item(0x2000, glow);
    }
}

void ExtrasScreen::draw_item(DrawList& list, const Item& it, double x, double y, int a) {
    if (!it.valid) return;
    const GameProfile& p = game_.profile();
    int box = box_frame();
    double x0, y0, x1, y1;
    if (!game_.frame_rect(box, x0, y0, x1, y1)) return;
    double cw = x1 - x0, ch = y1 - y0;
    uint32_t glow = a >= 256 ? glow_colour(p, it.hover * 192 / 8, it.pulse) : 0;
    double alpha = a / 256.0;
    switch (mode_) {
    case 0:
    case 2: {
        // The frame (System.dat 269 / 271) under the picture, or the box when nothing was seen.
        int frame = game_.interface_frame(p.ui_number(mode_ == 0 ? 269 : 271, mode_ == 0 ? 232 : 234));
        game_.draw_frame(list, frame, x, y, alpha);
        if (it.seen) {
            draw_picture(list, it, x, y, cw, ch, a);
        } else {
            game_.draw_frame(list, box, x, y, alpha);
            if (glow) game_.draw_frame_blit(list, box, x, y, 0x2000, glow);
        }
        // Hovered with more than one picture: "seen/total" in CGNo.spm's digits, right-aligned at the
        // box's right edge - 4, its bottom - 4 (0x4878c0).
        if (mode_ == 0 && it.hovered && it.total > 1 && a >= 256) {
            std::string s = std::to_string(it.visuals.size()) + "/" + std::to_string(it.total);
            double dx0, dy0, dx1, dy1;
            double digit_h = game_.spm_rect("CGNo.spm", game_.spm_frame("CGNo.spm", 0), dx0, dy0, dx1, dy1) ? dy1 - dy0 : 0;
            double right = x + cw - 4, ty = y - digit_h / 2 + ch - 4;
            for (auto c = s.rbegin(); c != s.rend(); ++c) {
                int f = game_.spm_frame("CGNo.spm", *c == '/' ? 10 : *c - '0');
                double w = game_.spm_rect("CGNo.spm", f, dx0, dy0, dx1, dy1) ? dx1 - dx0 : 0;
                game_.draw_spm(list, "CGNo.spm", f, right - w / 2, ty);
                right -= w;
            }
        }
        break;
    }
    case 1: {
        game_.draw_frame(list, box, x, y, alpha);
        bool now = it.seen && it.bgm == playing_bgm_ && game_.bgm_playing();
        if (it.seen) {
            if (!p.is_majikoi_family()) {
                const SpmFile* ani = game_.engine().load_spm("ExtraModeBGMName.ani");
                int f = (ani && ani->animations.size() <= 1) ? it.bgm : game_.spm_frame("ExtraModeBGMName.ani", it.bgm);
                if (f >= 0) game_.draw_spm(list, "ExtraModeBGMName.ani", f, x + cw / 2, y + ch / 2, alpha);
            } else {
                // The track's name at the box's middle: PlayBGMName.spm while it plays, else BGMName.spm.
                std::string spm = p.ui_text(now ? 105 : 104, now ? "PlayBGMName.spm" : "BGMName.spm");
                game_.draw_spm(list, spm, game_.spm_frame(spm, it.bgm), x + cw / 2, y + ch / 2, alpha);
            }
        }
        uint32_t hi = glow ? glow : (now && !p.is_majikoi_family() && a >= 256 ? 0x583800u : 0u);
        if (hi) game_.draw_frame_blit(list, box, x, y, 0x2000, hi);
        break;
    }
    default: {
        game_.draw_frame(list, box, x, y, alpha);
        if (it.seen) {
            if (!p.is_majikoi_family()) {
                if (it.character >= 0) {
                    int icon_f = game_.spm_frame("ExtraModeEventIcon.ani", it.character);
                    if (icon_f >= 0) game_.draw_spm(list, "ExtraModeEventIcon.ani", icon_f, x + 36, y + ch, alpha);
                }
                int name_f = game_.spm_frame("ExtraModeEventName.ani", it.event);
                if (name_f >= 0) game_.draw_spm(list, "ExtraModeEventName.ani", name_f, x + cw / 2 + 12, y + ch / 2, alpha);
            } else {
                if (it.character >= 0) {
                    std::string icon = p.ui_text(107, "CharIcon.spm");
                    game_.draw_spm(list, icon, game_.spm_frame(icon, it.character), x + 40, y + 33, alpha);
                }
                std::string name = p.ui_text(106, "EventName.spm");
                game_.draw_spm(list, name, game_.spm_frame(name, it.event), x + cw / 2, y + ch / 2, alpha);
            }
        }
        if (glow) game_.draw_frame_blit(list, box, x, y, 0x2000, glow);
        break;
    }
    }
}

void ExtrasScreen::draw(DrawList& list) {
    int64_t frame = game_.now() * 60 / 1000;
    step(frame);
    // A crossfade draws only its two pictures until it ends; the slideshow bar is drawn live over
    // it (where the exe's bar is in the draw order against the transition is not read).
    if (fade_) game_.draw_crossfade(list, fade_->old_id, fade_->old_pic, fade_->new_id, fade_->new_pic, 256 * fade_->t / fade_->n);
    else draw_content(list, frame);
    draw_slideshow_bar(list);
}

void ExtrasScreen::draw_content(DrawList& list, int64_t frame) {
    if (!viewer_.empty()) draw_viewer(list, frame);
    else draw_list(list, frame);
}

void ExtrasScreen::draw_list(DrawList& list, int64_t frame) {
    // While a switch waits, the old mode's page is drawn (its background stays until the new
    // page sets its own, 0x48f3b0), its parts counting back.
    if (leaving_) {
        std::swap(mode_, leaving_->mode), std::swap(items_, leaving_->items), std::swap(bar_, leaving_->bar);
        draw_page(list, frame);
        std::swap(mode_, leaving_->mode), std::swap(items_, leaving_->items), std::swap(bar_, leaving_->bar);
    } else {
        draw_page(list, frame);
    }
    if (!hide_) {
        draw_bars(list, frame);
        ScrollBar* sb = leaving_ ? leaving_->bar.get() : bar_.get();
        if (sb) sb->draw(list, page_c(frame), frame - page_frame_);
        for (const auto& panel : panels_) draw_panel(list, panel);
    }
}

void ExtrasScreen::draw_page(DrawList& list, int64_t frame) {
    const GameProfile& p = game_.profile();
    Engine& e = game_.engine();
    // The mode's background (0x48f3b0: Visual.dat row from System.dat 264-267; Parfait & Aozora use VISUAL_EXTRAMODE.bmp).
    if (!p.is_majikoi_family()) {
        AssetRef extra_bg = e.find("VISUAL_EXTRAMODE.bmp", {"Visual", "Bg"});
        if (extra_bg.valid()) {
            game_.draw_texture(list, {extra_bg.archive, extra_bg.file, false, {}}, 0, 0, W, H);
        } else {
            auto bg = e.background(p.ui_number(264 + mode_, 0), ImageEffect{});
            if (bg.image.valid()) game_.draw_texture(list, {bg.image.archive, bg.image.file, false, {}}, 0, 0, W, H);
        }
    } else {
        auto bg = e.background(p.ui_number(264 + mode_, 0), ImageEffect{});
        if (bg.image.valid()) game_.draw_texture(list, {bg.image.archive, bg.image.file, false, {}}, 0, 0, W, H);
    }
    if (hide_) return;
    double c = page_c(frame);
    int a = static_cast<int>(std::clamp<int64_t>((frame - built_frame_) * 256 / FadeFrames(), 0, 256));
    if (leaving_) a = static_cast<int>(256 * std::clamp<int64_t>(FadeFrames() - (frame - leaving_->start), 0, FadeFrames()) / FadeFrames());

    extras::Page pg = extras::page_of(p, mode_);
    for (int i = 0; i < static_cast<int>(items_.size()); ++i)
        draw_item(list, items_[i], pg.x + (i % pg.cols) * pg.dx, pg.y + (i / pg.cols) * pg.dy, a);

    // Play list markers (CPlayList: ctor 0x492e10, update 0x492e80, draw 0x492ef0), on the marked
    // items of the page: System.dat 308's frame at the item + System.dat 300 + 2 × mode / 301 + 2 ×
    // mode; over it the entry's place in the list (+0x100: [0x632cf8] + 1 when made, one less for
    // each entry taken out before it, 0x48e6a8) in the digits of System.dat 309-318 (0x493260),
    // from x - (the widths + 2 of all digits but the first) / 2, each the last one's width + 2 on.
    // A new marker fades in by 32 a frame (state 3, blit 0x80), then is drawn plain.
    if (static_cast<int>(extras::g_list_mode) == mode_ || !fading_markers_.empty()) {
        int marker = game_.interface_frame(p.ui_number(308, 239));
        auto draw_marker = [&](int x, int y, int num, int fade) {
            if (fade <= 0) return;
            game_.draw_frame(list, marker, x, y, fade / 256.0);
            std::string number = std::to_string(num);
            std::vector<std::pair<int, int>> digits; // frame, width
            for (char d : number) {
                int f = game_.interface_frame(p.ui_number(309 + (d - '0'), 240 + (d - '0')));
                double x0, y0, x1, y1;
                digits.push_back({f, game_.frame_rect(f, x0, y0, x1, y1) ? static_cast<int>(x1 - x0) : 0});
            }
            int width = 0;
            for (size_t k = 1; k < digits.size(); ++k) width += digits[k].second + 2;
            int dx = x - width / 2;
            for (const auto& [f, w] : digits) {
                game_.draw_frame(list, f, dx, y, fade / 256.0);
                dx += w + 2;
            }
        };
        if (static_cast<int>(extras::g_list_mode) == mode_) {
            for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
                auto at = std::find(extras::g_list.begin(), extras::g_list.end(), items_[i].entry);
                if (at == extras::g_list.end() || !items_[i].valid) continue;
                int x = pg.x + (i % pg.cols) * pg.dx + p.ui_number(300 + 2 * mode_, 0);
                int y = pg.y + (i / pg.cols) * pg.dy + p.ui_number(301 + 2 * mode_, 0);
                auto made = marked_at_.find(*at);
                int fade = made == marked_at_.end() ? 256 : static_cast<int>(std::min<int64_t>(256, 32 * (frame - made->second)));
                draw_marker(x, y, static_cast<int>(at - extras::g_list.begin() + 1), fade);
            }
        }
        // Unmarked / cleared markers fading out (CPlayList vt+2, 0x493200: 256 → 0 by 32/frame).
        fading_markers_.erase(std::remove_if(fading_markers_.begin(), fading_markers_.end(),
                                             [&](const FadingMarker& m) { return frame - m.start >= 8; }),
                              fading_markers_.end());
        for (const auto& fm : fading_markers_) {
            if (fm.mode != mode_) continue;
            for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
                if (!items_[i].valid || items_[i].entry != fm.entry) continue;
                int x = pg.x + (i % pg.cols) * pg.dx + p.ui_number(300 + 2 * mode_, 0);
                int y = pg.y + (i / pg.cols) * pg.dy + p.ui_number(301 + 2 * mode_, 0);
                draw_marker(x, y, fm.number, static_cast<int>(256 - 32 * (frame - fm.start)));
            }
        }
    }

    // Title bar (CTitleBar 0x484590, type 3 + mode): column 237 + type at (0, 35 c - 35).
    game_.draw_frame(list, game_.interface_frame(p.ui_number(240 + mode_, 75 + mode_)), 0, 35 * c - 35, c);
}

void ExtrasScreen::draw_bars(DrawList& list, int64_t frame) {
    const GameProfile& p = game_.profile();
    double c = bar_c(frame);

    // Mode bar (CExtraModeBar 0x482200): column 195 at (column 196, h c - h), rows 60-63 on it; a
    // tab shows `on` while its mode may be opened ([0x57ee4c] + 4k = 1).
    int mbar = game_.interface_frame(p.ui_number(195, 41));
    double bx0, by0, bx1, by1;
    if (game_.frame_rect(mbar, bx0, by0, bx1, by1)) {
        double mx = p.ui_number(196, 448), my = (by1 - by0) * c - (by1 - by0);
        game_.draw_frame(list, mbar, mx, my, c);
        for (int k = 0; k < Modes; ++k) {
            Json d = game_.button_def(60 + k);
            if (!d.is_null()) mode_buttons_[k].draw(game_, list, mx + d["X"].as_double(), my + d["Y"].as_double(), (allowed_ >> k & 1) != 0, static_cast<int>(256 * c));
        }
    } else if (!p.is_majikoi_family()) {
        if (game_.engine().load_spm("ExtraModeBarButton.ani")) {
            // Aozora: ExtraModeBarButton.ani frames 0..3 (80x30 each = CG, MUSIC, REPLAY, EVENT).
            double mx = 448.0, my = 30.0 * c - 30.0;
            for (int k = 0; k < Modes; ++k) {
                double bx = mx + k * 80.0;
                bool active = (k == mode_);
                game_.draw_spm(list, "ExtraModeBarButton.ani", k, bx, my, c);
                uint32_t g = active ? 0x604000u : glow_colour(p, mode_buttons_[k].hover_value(), mode_buttons_[k].pulse);
                if (g) game_.draw_spm(list, "ExtraModeBarButton.ani", k, bx, my, c, 0x2000, g);
            }
        } else if (game_.engine().load_spm("ExtraModeButton.ani")) {
            // Parfait: ExtraModeButton.ani frames 0..2 (112x32 each = CG MODE, MUSIC MODE, REPLAY MODE).
            double mx = 432.0, my = 32.0 * c - 32.0;
            for (int k = 0; k < 3; ++k) {
                double bx = mx + k * 112.0;
                bool active = (k == mode_);
                game_.draw_spm(list, "ExtraModeButton.ani", k, bx, my, c * (active ? 1.0 : 0.92));
                uint32_t g = active ? 0x583800u : glow_colour(p, mode_buttons_[k].hover_value(), mode_buttons_[k].pulse);
                if (g) game_.draw_spm(list, "ExtraModeButton.ani", k, bx, my, c, 0x2000, g);
            }
        }
    }
    // Sound bar (CSoundBar 0x483e10): column 197 at (column 198, 600 - h c), rows 49-54 on it.
    int sbar = game_.interface_frame(p.ui_number(197, 39));
    if (game_.frame_rect(sbar, bx0, by0, bx1, by1)) {
        double sx = p.ui_number(198, 480), sy = H - (by1 - by0) * c;
        game_.draw_frame(list, sbar, sx, sy, c);
        for (int k = 0; k < 6; ++k) {
            Json d = game_.button_def(49 + k);
            if (!d.is_null()) sound_buttons_[k].draw(game_, list, sx + d["X"].as_double(), sy + d["Y"].as_double(), true, static_cast<int>(256 * c));
        }
    } else if (!p.is_majikoi_family()) {
        // Aozora: SoundBar.png + SoundBarButton.ani (0=<<, 1=>, 2=>>, 3=■, 4=BACK -> sound_buttons_[1..5]).
        // Parfait: SoundBar.bmp + SoundBar-msk.fil (280x32 with all 5 ornate buttons baked in).
        double sx = 520.0, sy = H - 32.0 * c;
        static const double kOff[5] = {8, 48, 88, 128, 168};
        static const double kBtnW[5] = {40, 40, 40, 40, 80};
        if (game_.engine().load_spm("SoundBarButton.ani")) {
            int bg = game_.virtual_frame_for("SoundBar.png", -1);
            if (bg >= 0) game_.draw_frame(list, bg, sx, sy, c);
            for (int j = 0; j < 5; ++j) {
                int k = j + 1;
                game_.draw_spm(list, "SoundBarButton.ani", j, sx + kOff[j], sy, c);
                if (sound_buttons_[k].hover_value() > 0)
                    game_.draw_spm(list, "SoundBarButton.ani", j, sx + kOff[j], sy, c, 0x2000,
                                   glow_colour(p, sound_buttons_[k].hover_value(), sound_buttons_[k].pulse));
            }
        } else {
            int bg = game_.virtual_frame_for("SoundBar.bmp", -1, "SoundBar-msk.fil");
            if (bg >= 0) game_.draw_frame(list, bg, sx, sy, c);
            for (int j = 0; j < 5; ++j) {
                int k = j + 1;
                if (sound_buttons_[k].hovered)
                    game_.fill(list, sx + kOff[j] + 2, sy + 3, kBtnW[j] - 4, 26, 0x40FFE880u);
            }
        }
    }
}

// --- The event panel (CEventInfo: ctor 0x45c130, update 0x45d8f0, draw 0x45cc80) ---

// The pointer over item `hit` of the event list (-1: none). Entering a seen item (vt slot 6,
// 0x488750 → 0x488780) shows its panel; leaving one (0x488770 → 0x43b180) lets the panel go.
void ExtrasScreen::hover_panel(int hit) {
    int entry = mode_ == 3 && hit >= 0 ? items_[hit].entry : -1;
    if (entry == panel_entry_) return;
    close_panel();
    if (entry >= 0 && items_[hit].seen) open_panel(hit);
}

// 0x43b180: the shown panel to state 6 (0x45dc10), where its counter runs back and it goes.
void ExtrasScreen::close_panel() {
    for (auto& panel : panels_) panel.closing = true;
    panel_entry_ = -1;
}

// 0x488780 → 0x43b1d0 → 0x45c130. The item's centre x and, for an item above y 280, its centre y
// + 20 as the panel's top, else its centre y - 20 as its bottom. The panel is 340 wide from that x
// - 170, at least 10 from the left; past 790 on the right it becomes 470-790 (the exe moves the
// left edge to 800 + 10 - 340 and keeps the right one at 790, so it is 320 wide then). It is 60
// high plus, for each of Event.dat columns 2 and 3 that is set, the text's height + 5; at least
// 10 from the top, and past 590 at the bottom it becomes 610 - height to 590 (again 20 shorter).
// Inside (type 0x400 texts: size group 14, each row centred in the width; 0x46c200): the name
// (column 1, interface colour 12) at y 7, the type line (the EventType.dat colour) at y 34, column
// 2 (colour 13) at y 61 and column 3 (colour 14) 5 below it; a rule at y 30, and one at 58 / 3
// above column 3's text when they are set.
void ExtrasScreen::open_panel(int item) {
    const GameProfile& p = game_.profile();
    Json info = game_.engine().event_info(items_[item].entry < static_cast<int>(event_.size()) ? event_[items_[item].entry] : -1);
    if (info.is_null()) return;
    extras::Page pg = extras::page_of(p, mode_);
    double x0, y0, x1, y1;
    if (!game_.frame_rect(box_frame(), x0, y0, x1, y1)) return;
    int bw = static_cast<int>(x1 - x0), bh = static_cast<int>(y1 - y0);
    int ix = pg.x + (item % pg.cols) * pg.dx, iy = pg.y + (item / pg.cols) * pg.dy;
    int cx = ix + bw / 2;
    bool above = iy >= 0x118;
    int py = above ? iy + bh / 2 - 20 : iy + bh / 2 + 20;

    EventPanel panel;
    panel.info = info;
    panel.left = std::max(10, cx - 170);
    panel.right = panel.left + 340;
    if (panel.right > static_cast<int>(W) - 10) panel.left = static_cast<int>(W) + 10 - 340, panel.right = static_cast<int>(W) - 10;
    int w = panel.right - panel.left;
    TextStyle s = extras_text_style(p, 0, w);
    auto text_height = [&](const std::string& text) {
        int rows = text_rows(utf8_to_utf32(text), {}, s);
        return static_cast<int>((rows - 1) * s.row_pitch + s.font_size); // +0x1fc - +0xa4 + +0x1a4
    };
    int h = 60, y = 56;
    std::string text = info["Text"].as_string(), text2 = info["Text2"].as_string();
    if (!text.empty()) {
        int th = text_height(text);
        h += th + 5;
        panel.sep = 58;
        y = th + 61;
    }
    if (!text2.empty()) {
        h += text_height(text2) + 5;
        panel.sep2 = y + 2;
        panel.text2_y = y + 5;
    }
    panel.top = std::max(10, py - (above ? h : 0));
    panel.bottom = panel.top + h;
    if (panel.bottom > static_cast<int>(H) - 10) panel.top = static_cast<int>(H) + 10 - h, panel.bottom = static_cast<int>(H) - 10;
    panel.fade.start();
    close_panel();
    panels_.push_back(std::move(panel));
    panel_entry_ = items_[item].entry;
}

void ExtrasScreen::draw_panel(DrawList& list, const EventPanel& panel) {
    const GameProfile& p = game_.profile();
    int w = panel.right - panel.left, h = panel.bottom - panel.top;
    bool shown = !panel.closing && panel.fade.done(); // state 2
    double alpha = shown ? 1 : panel.fade.value(0, 256) / 256.0;
    draw_info_chip(game_, list, p, (panel.left + panel.right) / 2, (panel.top + panel.bottom) / 2, w, h,
                   shown ? 256 : panel.fade.value(0x120, 0x100), alpha);
    // The rules: a black box from (7, y - 1) to (w - 6, y + 2) and a line of interface colour 15
    // from x 8 to w - 8 (the screen surface's rectangle and line, CD3DSurface vt+0x78 / +0x88:
    // the rectangle covers [x0, x1) × [y0, y1); the line is taken the same way, one row high).
    uint32_t a = static_cast<uint32_t>(std::lround(std::min(alpha * 256, 255.0))) << 24;
    auto rule = [&](int y) {
        game_.fill(list, panel.left + 7, panel.top + y - 1, w - 13, 3, a);
        game_.fill(list, panel.left + 8, panel.top + y, w - 16, 1, a | ui_colour(p, 15));
    };
    rule(30);
    if (panel.sep >= 0) rule(panel.sep);
    if (panel.sep2 >= 0) rule(panel.sep2);
    auto text = [&](const std::string& t, uint32_t rgb, int y) {
        if (t.empty()) return;
        draw_centred_rows(list, t, extras_text_style(p, rgb, w), panel.left, panel.top + y + Game::GlyphTop, w, alpha);
    };
    bool light_chip = p.generation == Generation::Aozora;
    uint32_t name_col = light_chip ? 0x103068u : ui_colour(p, 12);
    uint32_t type_col = static_cast<uint32_t>(panel.info["TypeColour"].as_int(0xffffff));
    if (light_chip && type_col == 0xffffffu) type_col = 0x185088u;
    uint32_t text_col = light_chip ? 0x203048u : ui_colour(p, 13);
    uint32_t text2_col = light_chip ? 0x304868u : ui_colour(p, 14);
    text(panel.info["Name"].as_string(), name_col, 7);
    text(panel.info["Type"].as_string(), type_col, 34);
    text(panel.info["Text"].as_string(), text_col, 61);
    text(panel.info["Text2"].as_string(), text2_col, panel.text2_y);
}

int ExtrasScreen::item_at(double px, double py) {
    const GameProfile& p = game_.profile();
    extras::Page pg = extras::page_of(p, mode_);
    double x0, y0, x1, y1;
    if (!game_.frame_rect(box_frame(), x0, y0, x1, y1)) return -1;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        if (!items_[i].valid) continue;
        double x = pg.x + (i % pg.cols) * pg.dx, y = pg.y + (i / pg.cols) * pg.dy;
        // CThumbnail 0x493cc0: (+0xa0, +0xa4) to + the box's size.
        if (px >= x && px < x + (x1 - x0) && py >= y && py < y + (y1 - y0)) return i;
    }
    return -1;
}

std::string ExtrasScreen::help_at(double x, double y) {
    const GameProfile& p = game_.profile();
    double c = bar_c(game_.now() * 60 / 1000), bx0, by0, bx1, by1;
    int mbar = game_.interface_frame(p.ui_number(195, 41)), sbar = game_.interface_frame(p.ui_number(197, 39));
    if (game_.frame_rect(mbar, bx0, by0, bx1, by1)) {
        double mx = p.ui_number(196, 448), my = (by1 - by0) * c - (by1 - by0);
        for (int k = 0; k < Modes; ++k) {
            Json d = game_.button_def(60 + k);
            bool on = !d.is_null() && mode_buttons_[k].hit(game_, mx + d["X"].as_double(), my + d["Y"].as_double(), x, y);
            if (on && !mode_buttons_[k].hovered) game_.play_system_se(0);
            mode_buttons_[k].hovered = on;
            if (on) return d["Help"].as_string();
        }
    } else if (!p.is_majikoi_family()) {
        bool aoz_modes = game_.engine().load_spm("ExtraModeBarButton.ani") != nullptr;
        int count = aoz_modes ? Modes : 3;
        double mx = aoz_modes ? 448.0 : 432.0;
        double bw = aoz_modes ? 80.0 : 112.0;
        double bh = aoz_modes ? 30.0 : 32.0;
        double my = bh * c - bh;
        for (int k = 0; k < Modes; ++k) {
            bool on = k < count && (x >= mx + k * bw && x < mx + (k + 1) * bw && y >= my && y < my + bh);
            if (on && !mode_buttons_[k].hovered) game_.play_system_se(0);
            mode_buttons_[k].hovered = on;
        }
    }
    if (game_.frame_rect(sbar, bx0, by0, bx1, by1)) {
        double sx = p.ui_number(198, 480), sy = H - (by1 - by0) * c;
        for (int k = 0; k < 6; ++k) {
            Json d = game_.button_def(49 + k);
            bool on = !d.is_null() && sound_buttons_[k].hit(game_, sx + d["X"].as_double(), sy + d["Y"].as_double(), x, y);
            if (on && !sound_buttons_[k].hovered) game_.play_system_se(0);
            sound_buttons_[k].hovered = on;
            if (on) return d["Help"].as_string();
        }
    } else if (!p.is_majikoi_family()) {
        double sx = 520.0, sy = H - 32.0 * c;
        static const double kOff[5] = {8, 48, 88, 128, 168};
        static const double kBtnW[5] = {40, 40, 40, 40, 80};
        sound_buttons_[0].hovered = false;
        for (int j = 0; j < 5; ++j) {
            int k = j + 1;
            bool on = (x >= sx + kOff[j] && x < sx + kOff[j] + kBtnW[j] && y >= sy && y < sy + 32.0);
            if (on && !sound_buttons_[k].hovered) game_.play_system_se(0);
            sound_buttons_[k].hovered = on;
        }
    }
    return bar_ ? bar_->help(x, y, page_c(game_.now() * 60 / 1000)) : std::string();
}

void ExtrasScreen::pointer(int type, double x, double y, int button) {
    mx_ = x, my_ = y;
    mouse_used_ = true, mouse_idle_ = 0;
    if (!viewer_.empty()) {
        viewer_pointer(type, x, y, button);
        return;
    }
    if (leaving_ && game_.profile().is_baldr_sky()) return;
    if (type == 0) {
        if (bar_ && bar_->drag(y)) return;
        int hit = hide_ ? -1 : item_at(x, y);
        hover_panel(hit);
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) items_[i].hovered = i == hit;
        game_.show_help(help_at(x, y), x, y);
        return;
    }
    if (type == 2) {
        if (bar_) bar_->release();
        return;
    }
    if (button == 1) { // right / B (0x48a763): empty the play list (0x48e790) when it has entries, else close; SE 2
        game_.play_system_se(2);
        if (!extras::g_list.empty()) {
            int64_t frame = game_.now() * 60 / 1000;
            for (size_t k = 0; k < extras::g_list.size(); ++k)
                fading_markers_.push_back({extras::g_list_mode, extras::g_list[k], static_cast<int>(k + 1), frame});
            extras::g_list.clear(), extras::g_list_mode = -1, extras::g_list_pos = -1;
        } else {
            close();
        }
        return;
    }
    if (hide_) { // any click shows the items again
        hide_ = false;
        return;
    }
    if (button == 0 && bar_ && bar_->press(x, y, page_c(game_.now() * 60 / 1000))) return;
    if (button == 0) {
        // Hit-test the bars at the click position as well as using the hover flags: the script /
        // API can press without a preceding pointer move, and the exe's buttons hit at the pointer
        // (Baldr Sky Dive1 CButton 0x5d1af0; まじこい！ 0x459a20 / 0x459bb0); the geometry is the
        // draw / help_at geometry.
        const GameProfile& p = game_.profile();
        double c = bar_c(game_.now() * 60 / 1000);
        double bx0, by0, bx1, by1;
        int mbar = game_.interface_frame(p.ui_number(195, 41));
        for (int k = 0; k < Modes; ++k) {
            bool on = mode_buttons_[k].hovered;
            if (p.is_baldr_sky() && game_.frame_rect(mbar, bx0, by0, bx1, by1)) {
                Json d = game_.button_def(60 + k);
                double mx = p.ui_number(196, 448), my = (by1 - by0) * c - (by1 - by0);
                on = !d.is_null() && mode_buttons_[k].hit(game_, mx + d["X"].as_double(), my + d["Y"].as_double(), x, y);
            }
            if (on) {
                // 0x42afa4…: the mode shown already: nothing; not allowed ([0x57ee4c] + 4k = 0):
                // SystemSE_Fail (0x42b143); else the play list emptied (0x48e790), the switch
                // (0x48b0b0) and system voice line 6 + k (silent here, see "System voices").
                // SystemSE_Select otherwise (0x42bd3c).
                bool refused = k != mode_ && !(allowed_ >> k & 1);
                game_.play_system_se(refused ? 3 : 1);
                if (k != mode_ && !refused) switch_mode(k);
                return;
            }
        }
        int sbar = game_.interface_frame(p.ui_number(197, 39));
        for (int k = 0; k < 6; ++k) {
            bool on = sound_buttons_[k].hovered;
            if (p.is_baldr_sky() && game_.frame_rect(sbar, bx0, by0, bx1, by1)) {
                Json d = game_.button_def(49 + k);
                double sx = p.ui_number(198, 480), sy = H - (by1 - by0) * c;
                on = !d.is_null() && sound_buttons_[k].hit(game_, sx + d["X"].as_double(), sy + d["Y"].as_double(), x, y);
            }
            if (on) {
                game_.play_system_se(1); // 0x42bd3c
                sound_button(k);
                return;
            }
        }
    }
    int hit = item_at(x, y);
    if (hit < 0) return;
    Item& it = items_[hit];
    if (button == 0) open(it);
    else if (button == 2) mark(it);
}

void ExtrasScreen::wheel(double dy) {
    mouse_used_ = true, mouse_idle_ = 0;
    if (!viewer_.empty()) {
        // [0x57ef18] > 0 the previous picture, < 0 the next, without a crossfade (0x48a90e).
        if (!fade_) viewer_move(dy > 0 ? -1 : 1, false);
        return;
    }
    if (leaving_ && game_.profile().is_baldr_sky()) return;
    if (bar_) bar_->wheel(dy);
}

bool ExtrasScreen::key(const std::string& name) {
    mouse_used_ = false; // a key leaves mouse mode (0x4270d3)
    if (!viewer_.empty()) {
        // The pad bits of [0x57ef10] (0x524e30): 0x100 A (the A key, Return by default), 0x200 B
        // (the B key; Escape here as everywhere in the player), 0x40 left, 4 right. A and the
        // arrows only while no control is under the pointer.
        const Settings& s = game_.settings();
        bool a = name == "Return" || name == "Enter" || name == s.key(Settings::KeyA);
        bool b = name == "Escape" || name == s.key(Settings::KeyB);
        if (fade_) return a || b || name == "Left" || name == "Right";
        if (a && ss_hover_ < 0) {
            game_.play_system_se(1);
            viewer_advance();
        } else if (b) {
            close_viewer();
            game_.play_system_se(2);
        } else if (name == "Left" && ss_hover_ < 0) {
            viewer_move(-1, false);
        } else if (name == "Right" && ss_hover_ < 0) {
            viewer_move(1, false);
        } else {
            return false;
        }
        return true;
    }
    if (name == "Escape") {
        pointer(1, mx_, my_, 1);
        return true;
    }
    if (hide_ || leaving_) return false;
    static const char* const dirs[4] = {"Up", "Down", "Left", "Right"};
    for (int d = 0; d < 4; ++d)
        if (name == dirs[d]) {
            key_move(d);
            return true;
        }
    // A (0x100) on the hovered item opens it as a left click does (0x489d98 → 0x48bfa0).
    if (name == "Return" || name == "Enter" || name == game_.settings().key(Settings::KeyA)) {
        for (auto& it : items_)
            if (it.hovered) {
                open(it);
                return true;
            }
    }
    return false;
}

// 0x48be60: the item i becomes the hovered one (the old one let go, 0x48bf40), +0x2d0 = i, and a
// valid one plays SystemSE_Cursor (0x409590 with 0).
void ExtrasScreen::key_hover(int i) {
    if (i < 0 || i >= static_cast<int>(items_.size())) return;
    if (items_[i].hovered) return;
    for (int k = 0; k < static_cast<int>(items_.size()); ++k) items_[k].hovered = k == i;
    hover_panel(i);
    key_index_ = i;
    if (items_[i].valid) game_.play_system_se(0);
}

// 0x4302d0 over the valid items (0x48f490 collects them): dir 0 up / 1 down takes the nearest row
// above / below the item (none: the last / first row), 2 left / 3 right the nearest column (none:
// the last / first); on that line the item nearest in the other direction, the lower / righter one
// on a tie (0x43055c / 0x430814 / 0x430aba / 0x430d67: cmp candidate, best; jle skip). -1 when there
// is no valid item.
int ExtrasScreen::nearest(int from, int dir) const {
    extras::Page pg = extras::page_of(game_.profile(), mode_);
    auto pos = [&](int i, int& x, int& y) {
        x = pg.x + (i % pg.cols) * pg.dx;
        y = pg.y + (i / pg.cols) * pg.dy;
    };
    int fx, fy;
    pos(from, fx, fy);
    bool vertical = dir < 2;
    int best = 10000, line = 0, far_line = 0;
    bool found = false, any = false;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        if (!items_[i].valid) continue;
        int x, y;
        pos(i, x, y);
        int v = vertical ? y : x, f = vertical ? fy : fx;
        int d = dir == 0 || dir == 2 ? f - v : v - f;
        if (d > 0 && d < best) best = d, line = v, found = true;
        bool further = dir == 0 || dir == 2 ? v > far_line : v < far_line;
        if (!any || further) far_line = v;
        any = true;
    }
    if (!any) return -1;
    if (!found) line = far_line;
    int pick = -1, pick_d = 0, pick_o = 0;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        if (!items_[i].valid) continue;
        int x, y;
        pos(i, x, y);
        if ((vertical ? y : x) != line) continue;
        int o = vertical ? x : y, d = std::abs((vertical ? fx : fy) - o);
        if (pick < 0 || d < pick_d || (d == pick_d && o > pick_o)) pick = i, pick_d = d, pick_o = o;
    }
    return pick;
}

// The list's pad bits (state 2: 1 up 0x489ffd, 0x10 down 0x48a156, 0x40 left / 4 right
// 0x48a361). With nothing hovered the item the keys last chose is hovered again (0x489fd9).
// Up on the top row scrolls the list a row up (0x483320, 0x48bba0) and keeps the place; at the
// top it goes to the end and on to the last row. Down on the bottom row scrolls a row down,
// taking the item above when the place is empty; at the end it goes back to the top and on to
// the first row. Otherwise, and left / right, the nearest item that way (0x48f490).
void ExtrasScreen::key_move(int dir) {
    int h = -1;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i)
        if (items_[i].hovered) h = i;
    if (h < 0) {
        key_hover(std::min(key_index_, static_cast<int>(items_.size()) - 1));
        return;
    }
    extras::Page pg = extras::page_of(game_.profile(), mode_);
    int& scroll = extras::g_scroll[mode_];
    auto rebuild = [&](int to) {
        if (bar_) bar_->set(to);
        else scroll = to;
        build();
    };
    int max = bar_ ? bar_->max() : 0;
    if (dir == 0 && h < pg.cols) {
        if (scroll > 0) {
            rebuild(scroll - 1);
            key_index_ = -1;
            key_hover(h);
            return;
        }
        rebuild(max);
    } else if (dir == 1 && h >= (pg.rows - 1) * pg.cols) {
        if (scroll < max) {
            rebuild(scroll + 1);
            int at = h < static_cast<int>(items_.size()) && items_[h].valid ? h : h - pg.cols;
            key_hover(at);
            return;
        }
        rebuild(0);
    }
    int to = nearest(h, dir);
    if (to >= 0) key_hover(to);
}

// Not seen: the info message (0x43b3f0) and SE 3.
void ExtrasScreen::locked() {
    static const char* const text[Modes] = {"一度も見たことがないＣＧです", "一度も聞いたことがない曲です",
                                            "一度も見たことがないシーンです", "一度も見たことがないイベントです"};
    game_.info(text[mode_], false, true);
    game_.play_system_se(3);
}

// A middle click (0x48a52e → 0x48e4f0): a seen item goes into the play list or out of it.
void ExtrasScreen::mark(Item& it) {
    if (!it.seen) {
        locked();
        return;
    }
    if (extras::g_list_mode != mode_) extras::g_list.clear(), extras::g_list_mode = mode_, extras::g_list_pos = -1;
    auto at = std::find(extras::g_list.begin(), extras::g_list.end(), it.entry);
    if (at != extras::g_list.end()) {
        // Taking out the entry the list position is on moves the position to the one before it,
        // from the first to the last (0x48e5a2); its marker fades out over 8 frames (0x493200).
        int k = static_cast<int>(at - extras::g_list.begin()), n = static_cast<int>(extras::g_list.size());
        fading_markers_.push_back({mode_, *at, k + 1, game_.now() * 60 / 1000});
        int& pos = extras::g_list_pos;
        if (pos == k) pos = k == 0 ? n - 1 : k - 1;
        extras::g_list.erase(at);
        if (pos > k) --pos;
        if (extras::g_list.empty()) pos = -1;
    } else {
        extras::g_list.push_back(it.entry);
        marked_at_[it.entry] = game_.now() * 60 / 1000;
    }
    game_.play_system_se(1);
}

// A left click (0x48bfa0).
void ExtrasScreen::open(Item& it) {
    if (!it.seen) {
        locked();
        return;
    }
    bool listed = extras::g_list_mode == mode_ &&
                  std::find(extras::g_list.begin(), extras::g_list.end(), it.entry) != extras::g_list.end();
    switch (mode_) {
    case 0: {
        // The CG viewer: this CG's seen pictures, or those of every listed CG in list order.
        std::vector<int> pictures;
        if (listed) {
            for (int entry : extras::g_list)
                if (entry >= 0 && entry < static_cast<int>(cg_.size()))
                    for (int v : cg_[entry])
                        if (v >= 0 && game_.engine().global_list(0x162, v & extras::CgRow)) pictures.push_back(v & extras::CgRow);
        } else {
            pictures = it.visuals;
        }
        open_viewer(std::move(pictures));
        break;
    }
    case 1:
        // 0x48c3c5: the track becomes [0x6322bc]; listed, the list plays on from it (0x48ec00),
        // else the list position goes to its end and the track plays.
        playing_bgm_ = it.bgm;
        if (listed) {
            sound_button(2);
        } else {
            extras::g_list_pos = -1;
            play_music(it.bgm);
        }
        break;
    default:
        // 回想 / event ([0x57a754] / [0x57a758], [0x57ee4a] = 1): run once the screen is gone; a
        // listed one goes on with the rest of the list after it (0x48c51a).
        extras::g_list_pos = -1;
        if (listed) extras::g_list_pos = static_cast<int>(std::find(extras::g_list.begin(), extras::g_list.end(), it.entry) - extras::g_list.begin());
        if (play_) play_(mode_, it.entry);
        close();
        break;
    }
    game_.play_system_se(1);
}

void ExtrasScreen::play_music(int bgm) {
    if (bgm < 0) return;
    playing_bgm_ = bgm;
    bgm_fading_ = false;
    game_.play_bgm_row(bgm);
}

// Row 53 (0x42af4a): the BGM object goes at once; the track ([0x6322bc]) is kept, so play starts
// it again.
void ExtrasScreen::stop_music() {
    game_.stop_bgm();
}

// 0x48f360: the MusicMode.dat entry of a track: 0 for no track (bgm < 0), -1 when not listed.
int ExtrasScreen::music_entry(int bgm) const {
    if (music_.empty()) return -1;
    if (bgm < 0) return 0;
    auto at = std::find(music_.begin(), music_.end(), bgm);
    return at == music_.end() ? -1 : static_cast<int>(at - music_.begin());
}

// The play list's entry at the list position as a track (MusicMode.dat[entry], [0x64b594]).
void ExtrasScreen::play_listed() {
    int pos = extras::g_list_pos;
    if (pos < 0 || pos >= static_cast<int>(extras::g_list.size())) return;
    int entry = extras::g_list[pos];
    if (entry >= 0 && entry < static_cast<int>(music_.size())) play_music(music_[entry]);
}

// Previous (d -1, 0x48ed80) / next (d 1, 0x48f1b0). With a play list whose position is on an
// entry ([0x64b7bc] not at its end): the list's previous / next entry, wrapping. Otherwise the
// MusicMode.dat entry before / after the track's (0x48f360), wrapping, skipping tracks not heard
// (list 0x164).
void ExtrasScreen::move_music(int d) {
    int n = static_cast<int>(extras::g_list.size());
    if (n > 0 && extras::g_list_pos >= 0 && extras::g_list_pos < n) {
        extras::g_list_pos = (extras::g_list_pos + d + n) % n;
        play_listed();
        return;
    }
    int count = static_cast<int>(music_.size());
    bool any = false;
    for (int b : music_) any = any || (b >= 0 && game_.engine().global_list(0x164, b) != 0);
    if (!any) return; // the exe would search for ever
    int i = music_entry(playing_bgm_);
    do {
        i += d;
        if (i < 0) i = count - 1;
        if (i >= count) i = 0;
    } while (music_[i] < 0 || game_.engine().global_list(0x164, music_[i]) == 0);
    play_music(music_[i]);
}

// The sound bar's buttons (the button switch, 0x42af13-0x42af70).
void ExtrasScreen::sound_button(int k) {
    switch (k) {
    case 0: hide_ = true; game_.hide_help(); break; // row 49: hide the items and bars (CExtraMode vt+0x10)
    case 1: move_music(-1); break;                  // 50
    case 2: {                                       // 51, 0x48ec00
        // With a play list: from its first entry, or from the playing track's entry when that is
        // listed; the track gap counter (+0x314) starts again. Without one: the track again, or
        // the next one when there is none.
        if (!extras::g_list.empty()) {
            extras::g_list_pos = 0;
            if (playing_bgm_ >= 0) {
                auto at = std::find(extras::g_list.begin(), extras::g_list.end(), music_entry(playing_bgm_));
                if (at != extras::g_list.end()) extras::g_list_pos = static_cast<int>(at - extras::g_list.begin());
            }
            track_gap_ = 0;
            play_listed();
        } else if (playing_bgm_ >= 0) {
            play_music(playing_bgm_);
        } else {
            move_music(1);
        }
        break;
    }
    case 3: move_music(1); break;                   // 52
    case 4: stop_music(); break;                    // 53
    case 5:                                         // 54: the play list emptied (0x48e790), then closed
        extras::g_list.clear(), extras::g_list_mode = -1, extras::g_list_pos = -1;
        close();
        break;
    }
}

void ExtrasScreen::switch_mode(int mode) {
    close_panel();
    extras::g_list.clear(); // 0x48e790: the BGM plays on
    extras::g_list_mode = -1;
    extras::g_list_pos = -1;
    int64_t frame = game_.now() * 60 / 1000;
    if (!leaving_) {
        leaving_.emplace();
        leaving_->items = std::move(items_);
        leaving_->mode = mode_;
        leaving_->bar = std::move(bar_);
        leaving_->start = frame;
    }
    leaving_->wait_from = frame; // a second switch starts the wait again; the old page keeps fading
    items_.clear();
    mode_ = mode;
    built_scroll_ = -1;
}

// The wait over (0x48ab44): the new page (items fading in, the title and scroll bars made again)
// with a crossfade from the screen as it is (0x48bb75).
void ExtrasScreen::finish_switch(int64_t frame) {
    DrawList old;
    draw_content(old, frame);
    leaving_.reset();
    build();
    page_frame_ = built_frame_ = frame;
    begin_fade(std::move(old));
}

// The crossfade between what was on the screen (`old_pic`, taken before the change) and what is
// now: CCrossFade with time 20, which its ctor (0x494730) makes 20 × 3 / 5 × (32 - [0x632abc]) / 16
// frames at the screen-effect speed, counted linearly.
void ExtrasScreen::begin_fade(DrawList old_pic) {
    Fade f;
    f.old_id = game_.new_group_id();
    f.new_id = game_.new_group_id();
    f.old_pic = std::move(old_pic);
    draw_content(f.new_pic, game_.now() * 60 / 1000);
    f.n = std::max(1, 20 * 3 / 5 * (32 - game_.settings().effect_speed(Settings::ScreenEffectRow)) / 16);
    fade_ = std::move(f);
}

// A seen CG picked (0x48bfa0): the items hide (vt+0x10, state 9), the mode and sound bars slide
// out (vt+8, state 5), the title and scroll bars go, and the first picture shows with a crossfade
// from the list (0x48eac0 with 0); CExtraMode state 4.
void ExtrasScreen::open_viewer(std::vector<int> pictures) {
    if (pictures.empty()) return;
    close_panel();
    int64_t frame = game_.now() * 60 / 1000;
    DrawList old;
    draw_content(old, frame);
    viewer_ = std::move(pictures);
    viewer_index_ = 0;
    viewer_frame_ = 0;
    game_.hide_help();
    begin_fade(std::move(old));
}

// 0x48bcf0: back to the CG list ([0x632cec] = 0x1000, state 5): the title bar and the scroll bar
// made again, the mode and sound bars sliding back in (state 2), the items shown again (vt+0xc:
// state 3, their fade long over, so at once), with a crossfade from the picture (0x432100 (20)).
void ExtrasScreen::close_viewer() {
    int64_t frame = game_.now() * 60 / 1000;
    DrawList old;
    draw_content(old, frame);
    viewer_.clear();
    ss_drag_ = false;
    opened_frame_ = page_frame_ = frame; // the bars from the start of their slide (they slid out in the viewer)
    // CPlayList vt+3 (0x493230): markers return by fading in from 0 to 256 by 32/frame.
    for (int entry : extras::g_list) marked_at_[entry] = frame;
    begin_fade(std::move(old));
}

// 0x48eac0: picture `index` as the background (0x431810), offset for the pointer; with fade 0 a
// crossfade (0x432100 (20)); the slideshow count (+0x310) starts again.
void ExtrasScreen::viewer_show(int index, bool fade) {
    DrawList old;
    if (fade) draw_content(old, game_.now() * 60 / 1000);
    viewer_index_ = index;
    viewer_frame_ = 0;
    if (fade) begin_fade(std::move(old));
}

// A left click or A with no control under the pointer, and the slideshow: the next picture with a
// crossfade, after the last back to the list (0x48a853, 0x48a984).
void ExtrasScreen::viewer_advance() {
    if (viewer_index_ + 1 >= static_cast<int>(viewer_.size())) close_viewer();
    else viewer_show(viewer_index_ + 1, true);
}

// 0x48f000 / 0x48f0c0: the previous / next picture while there is one (no wrap, no closing).
void ExtrasScreen::viewer_move(int d, bool fade) {
    int next = viewer_index_ + d;
    if (next < 0 || next >= static_cast<int>(viewer_.size())) return;
    viewer_show(next, fade);
}

// The viewer's input (state 4, 0x48a80d). The slideshow bar's controls take the pointer first
// (the hovered object [0x632ce8] + 0x24): a left click on one is the bar's; a right click goes back
// whatever is under the pointer.
void ExtrasScreen::viewer_pointer(int type, double x, double y, int button) {
    if (fade_ && type != 2 && game_.profile().is_baldr_sky()) return; // Dive1 0x60f90e..0x60f922
    if (type == 0) {
        if (ss_drag_) drag_speed(x);
        int hit = slideshow_control_at(x, y);
        if (hit != ss_hover_ && hit >= 0) game_.play_system_se(0); // 0x42d982
        ss_hover_ = hit;
        for (int k = 0; k < 5; ++k) show_buttons_[k].hovered = k == hit;
        if (hit >= 0) game_.show_help(game_.button_def(55 + hit)["Help"].as_string(), x, y);
        else game_.hide_help();
        return;
    }
    if (type == 2) {
        ss_drag_ = false;
        return;
    }
    if (button == 0) {
        // The control under the pointer, hit at the click position so a press without a move works.
        int hit = game_.profile().is_baldr_sky() ? slideshow_control_at(x, y) : ss_hover_;
        if (hit >= 0) {
            ss_hover_ = hit;
            for (int k = 0; k < 5; ++k) show_buttons_[k].hovered = k == hit;
            game_.play_system_se(1); // 0x42bd3c (the slider's row 59 too, 0x42aa01)
            if (hit == 4) {
                ss_drag_ = true; // 0x465320: the value follows the pointer while the button is held
                drag_speed(x);
            } else {
                slideshow_button(hit);
            }
            return;
        }
    }
    if (button == 0) { // the next picture; after the last, back to the list (SE 1)
        game_.play_system_se(1);
        viewer_advance();
    } else if (button == 1) { // back to the list (SE 2)
        close_viewer();
        game_.play_system_se(2);
    }
}

// The bar's buttons (the button switch 0x42958f, rows 55-58): 55 pins / unpins it ([0x632808]
// 0 ↔ 1, 0x42aa8d), 56 ends the slideshow (0x48bcf0), 57 / 58 the previous / next picture with a
// crossfade (0x48f000 / 0x48f0c0 with 0).
void ExtrasScreen::slideshow_button(int k) {
    Settings& s = game_.settings();
    switch (k) {
    case 0: s.options[55] = s.option(55) ? 0 : 1; break;
    case 1: close_viewer(); break;
    case 2: viewer_move(-1, true); break;
    case 3: viewer_move(1, true); break;
    }
}

// CSlideshowBar (ctor 0x4839d0, update 0x483c20; made with the extras screen, 0x488b23): System.dat
// 199 (Interface animation 40, 420 × 30) at x column 200 (380), y 600 - its slide counter's value
// of its height; Button.dat rows 55-58 (CButtons, kind 0x10) and 59 (a CSlider, kind 0x11: the
// slideshow speed [0x632988], 0..32) at its place + their X / Y. Shown (state 2) while the mouse is
// in use and the pointer is at x ≥ column 200, 600 - column 42 ≤ y < 600, or while pinned (row 55,
// [0x632808]); it hides (5) when the mouse in use leaves that strip, and always outside the viewer
// (CExtraMode +0x2c8 ≠ 4). The counter (max(1, (32 - [0x632ac8]) × 8 / 16) frames) moves up while
// shown and down while hidden; once down, a control of the bar keeping the hover lets go of it
// (0x42dc20 for kinds 0x10 / 0x11). Not read: what calls its vtable slot 6 (0x483de0, +0x100 = 1,
// keeping it shown until the mouse is used again).
void ExtrasScreen::step_slideshow_bar() {
    const GameProfile& p = game_.profile();
    bool in_strip = mx_ >= p.ui_number(200, 380) && my_ >= H - p.ui_number(42, 30) && my_ < H;
    if (!ss_shown_) {
        if (in_strip && mouse_used_) ss_shown_ = true;
    } else if (!in_strip && mouse_used_) {
        ss_shown_ = false;
    }
    if (game_.settings().option(55) != 0) ss_shown_ = true;
    if (viewer_.empty()) ss_shown_ = false;
    if (ss_shown_) {
        ss_t_ = std::min(ss_t_ + 1, FadeFrames());
    } else if (ss_t_ > 0) {
        --ss_t_;
    } else if (ss_hover_ >= 0) {
        show_buttons_[ss_hover_].hovered = false;
        ss_hover_ = -1;
        ss_drag_ = false;
    }
}

double ExtrasScreen::slideshow_bar_y() const {
    double x0, y0, x1, y1;
    int frame = const_cast<Game&>(game_).interface_frame(game_.profile().ui_number(199, 40));
    int h = const_cast<Game&>(game_).frame_rect(frame, x0, y0, x1, y1) ? static_cast<int>(y1 - y0) : 0;
    return H - h * ss_t_ / FadeFrames();
}

// The bar's control under a point: a button inside its picture (ExeButton::hit), the slider from 6
// left of its track to 6 past its end, 12 above and below (0x465200); -1 for none.
int ExtrasScreen::slideshow_control_at(double x, double y) const {
    if (ss_t_ == 0) return -1;
    double bx = game_.profile().ui_number(200, 380), by = slideshow_bar_y();
    for (int k = 0; k < 5; ++k) {
        Json d = const_cast<Game&>(game_).button_def(55 + k);
        if (d.is_null()) continue;
        double cx = bx + d["X"].as_double(), cy = by + d["Y"].as_double();
        bool hit = k == 4 ? x >= cx - 6 && x < cx + d["Width"].as_double() + 6 && y >= cy - 12 && y < cy + 12
                          : show_buttons_[k].hit(const_cast<Game&>(game_), cx, cy, x, y);
        if (hit) return k;
    }
    return -1;
}

// The slider (0x465320): (x - track + width / max / 2) × max / width, kept in 0..max.
void ExtrasScreen::drag_speed(double x) {
    Json d = game_.button_def(59);
    int w = d.is_null() ? 0 : d["Width"].as_int(0), m = 32;
    if (w <= 0) return;
    int track = static_cast<int>(game_.profile().ui_number(200, 380) + d["X"].as_double());
    int v = (static_cast<int>(std::floor(x)) - track + w / m / 2) * m / w;
    game_.settings().sliders[59] = std::clamp(v, 0, m) / static_cast<double>(m);
}

void ExtrasScreen::draw_slideshow_bar(DrawList& list) {
    if (ss_t_ == 0) return;
    const GameProfile& p = game_.profile();
    int a = 256 * ss_t_ / FadeFrames(); // +0xd0: the counter's value of 256
    double bx = p.ui_number(200, 380), by = slideshow_bar_y();
    game_.draw_frame(list, game_.interface_frame(p.ui_number(199, 40)), bx, by, a / 256.0);
    bool pinned = game_.settings().option(55) != 0;
    for (int k = 0; k < 4; ++k) {
        Json d = game_.button_def(55 + k);
        // Row 55's setting is the pin (value 1): column 3 while pinned, column 4 while not.
        if (!d.is_null()) show_buttons_[k].draw(game_, list, bx + d["X"].as_double(), by + d["Y"].as_double(), k != 0 || pinned, a);
    }
    // The speed's knob (CSlider draw 0x464ec0): column 3 at the track's x + value × width / 32;
    // shown, drawn and then added in the glow colour, else at the bar's alpha.
    Json d = game_.button_def(59);
    if (!d.is_null()) {
        const auto& sliders = game_.settings().sliders;
        int speed = sliders.count(59) ? static_cast<int>(std::lround(sliders.at(59) * 32)) : 0;
        int knob = d["On"].as_int(-1), w = d["Width"].as_int(0);
        double kx = bx + d["X"].as_double() + speed * w / 32, ky = by + d["Y"].as_double();
        if (a < 256) {
            game_.draw_frame(list, knob, kx, ky, a / 256.0);
        } else {
            game_.draw_frame(list, knob, kx, ky);
            uint32_t glow = glow_colour(p, show_buttons_[4].hover_value(), show_buttons_[4].pulse);
            if (glow) game_.draw_frame_blit(list, knob, kx, ky, 0x2000, glow);
        }
    }
}

// The picture as the background (0x48eac0 → 0x431810); one larger than the screen moves with the
// pointer: offset = (size - screen) × pointer / screen (0x4887f0 / 0x488830).
void ExtrasScreen::draw_viewer(DrawList& list, int64_t frame) {
    (void)frame;
    game_.fill(list, 0, 0, W, H, 0xFF000000);
    auto bg = game_.engine().background(viewer_[viewer_index_], ImageEffect{});
    int w = static_cast<int>(W), h = static_cast<int>(H);
    if (bg.image.valid()) game_.engine().size_of(bg.image, w, h);
    double ox = w > W ? (w - W) * std::clamp(mx_, 0.0, W) / W : 0;
    double oy = h > H ? (h - H) * std::clamp(my_, 0.0, H) / H : 0;
    if (bg.image.valid()) game_.draw_texture(list, {bg.image.archive, bg.image.file, false, {}}, -ox, -oy, w, h);
    int pw, ph;
    if (bg.patch.valid() && game_.engine().size_of(bg.patch, pw, ph))
        game_.draw_texture(list, {bg.patch.archive, bg.patch.file, true, {}}, bg.patch_x - ox, bg.patch_y - oy, pw, ph);
}

} // namespace

int extras_next_listed(int mode) {
    if (extras::g_list_mode != mode || extras::g_list_pos < 0 || extras::g_list_pos + 1 >= static_cast<int>(extras::g_list.size())) {
        extras::g_list_pos = -1;
        return -1;
    }
    return extras::g_list[++extras::g_list_pos];
}

int extras_playlist_count(int mode) {
    return extras::g_list_mode == mode ? static_cast<int>(extras::g_list.size()) : 0;
}

int extras_playlist_index(int mode) {
    // EXE A-1 0x508190: returns 1-based iterator position when playing a listed entry, else list.size().
    int n = extras_playlist_count(mode);
    if (n != 0 && extras::g_list_pos >= 0 && extras::g_list_pos < n)
        return extras::g_list_pos + 1;
    return n;
}

void extras_clear_playlist() {
    extras::g_list.clear();
    extras::g_list_mode = -1;
    extras::g_list_pos = -1;
}

void extras_reset() {
    for (int& s : extras::g_scroll) s = 0;
    extras_clear_playlist();
}

std::unique_ptr<GameScreen> make_majikoi_extras_screen(Game& game, int mode, int allowed, std::function<void(int, int)> play) {
    return std::make_unique<ExtrasScreen>(game, mode, allowed, std::move(play));
}

} // namespace nexas
