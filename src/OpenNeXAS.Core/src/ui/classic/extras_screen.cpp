// Classic extras screen (Aozora 2006 / Parfait 2005: CG, music, replay, event).
#include "ui/classic/classic_kit.h"

#include <cstdio>
#include <map>

namespace nexas {

using namespace screen_ui;

namespace {


// --- The extras (CExtraMode, vtable 0x4820bc; init 0x40b930, update 0x40d630, close 0x40bb00,
// page 0x40cf10) ---
//
// Modes ([0x4a79c0]): 0 CG (0x2000000) and 2 回想 (0x8000000): 20 CCGThumbnails (vtable 0x48098c)
// at (12 + 152 (i % 5), 64 + 116 (i / 5)), a CScrollBar of the rows, 4 shown; 1 music (0x4000000):
// 24 CBGMThumbnails (0x480a4c) and 3 event (0x10000000): 24 CEventThumbnails (0x480aac) at (20 +
// 380 (i % 2), 60 + 40 (i / 2)), 12 rows shown; CTitleBar 3 / 4 / 5 / 6. CExtraModeBar
// (ExtraModeBar.png at System.dat +0x53c, y -bw → 0; rows 45-48) and CSoundBar (SoundBar.png at
// +0x540, y H → H - bw; rows 40-44) show from the start (0x40d630 state 0).

int g_extras_page[4] = {0, 0, 0, 0}; // [0xa868e8] / [0xa868ec] / [0xa868f0] / [0xa868f4]

class ClassicExtrasScreen : public GameScreen {
public:
    ClassicExtrasScreen(Game& game, int mode, std::function<void(int, int)> play)
        : GameScreen(game), play_(std::move(play)) {
        const ClassicSystem& s = ao_system(game);
        parfait_ = s.parfait;
        Engine& e = game.engine();
        cg_ = e.int_table("CGMode.dat");
        for (const auto& r : e.int_table("MusicMode.dat")) music_.push_back(r.empty() ? -1 : r[0]);
        if (parfait_ && music_.empty()) {
            // Parfait (0x40f640 / 0x410530): 35 tracks in ExtraModeBGMName.ani matching BGMInfo.dat rows.
            const SpmFile* ani = e.load_spm("ExtraModeBGMName.ani");
            int bgm_n = e.bgm_table() ? e.bgm_table()->count() : 0;
            int n = ani ? std::min(static_cast<int>(ani->frames.size()), bgm_n) : bgm_n;
            for (int i = 0; i < n; ++i) music_.push_back(i);
        }
        replay_ = e.int_table("ReplayMode.dat");
        if (!parfait_) {
            for (const auto& r : e.int_table("EventMode.dat")) event_.push_back(r.empty() ? -1 : r[0]);
            if (e.vm().read_global_flag(8) == 0 && event_.size() >= 5) event_.resize(event_.size() - 5); // 0x40cd60 (respects unlock_flags)
        }
        mode_bar_y_ = parfait_ ? -22.0 : -s.bw; // Parfait 0x40e1d9: y = -0x16 -> +2 by +4/frame
        mode_bar_x_ = parfait_ ? 0.0 : s.extra_bar_x, sound_bar_x_ = s.sound_bar_x;
        if (parfait_) {
            for (auto& gl : mode_glow_) gl.parfait();
            for (auto& gl : sound_glow_) gl.parfait();
        }
        for (int k = 0; k < 2; ++k) { // the plates' size: the list items' hit area
            int w = 0, h = 0;
            const char* fn = parfait_ ? (k == 0 ? "ExtraModeBGMThumbnail.bmp" : "")
                                      : (k == 0 ? "ExtraModeBGMThumbnail.png" : "ExtraModeEventThumbnail.png");
            AssetRef ref = fn[0] ? e.find(fn, {"System"}) : AssetRef{};
            if (ref.valid() && e.size_of(ref, w, h)) plate_[k][0] = w, plate_[k][1] = h;
        }
        bar_ = make_classic_dock_for(game, [this](int d) { scroll(d); });
        bar_x_ = game.save_bar_left();
        set_mode(std::clamp(mode, 0, parfait_ ? 2 : 3));
    }

    bool backdrop() const override { return false; }
    void begin_close() override {
        if (closing_) return;
        closing_ = true; // 0x40bb00: the items fade out, the bars go, BGM fades out 50f (833 ms)
        for (auto& it : items_) it.closing = true;
        title_.close();
        scroll_bar_.close();
        game_.hide_help();
        game_.stop_bgm(833);
        current_ = -1;
    }
    bool closed() const override {
        const ClassicSystem& s = ao_system(game_);
        for (const auto& it : items_)
            if (it.fade > 0) return false;
        double mode_hidden = parfait_ ? -22.0 : -s.bw;
        return closing_ && title_.gone() && scroll_bar_.gone() && mode_bar_y_ <= mode_hidden && sound_bar_y_ >= H;
    }

    void draw(DrawList& list) override {
        tick();
        g_decoration = text_decoration(game_);
        const ClassicSystem& s = ao_system(game_);
        if (viewer_ >= 0) return draw_viewer(list);
        if (parfait_) game_.draw_asset(list, "VISUAL_EXTRAMODE.bmp", "", 0, 0, 1.0); // 0x40e263: Visual row 0x16b
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) draw_item(list, s, i);
        if (auto* dock = bar_.get()) dock->draw_docked(list, bar_x_, std::clamp((W - bar_x_) / s.bw, 0.0, 1.0));
        scroll_bar_.draw(game_, list, s, page(), bar_x_);
        title_.draw(game_, list);
        if (parfait_) { // 0x40e310..0x40e3d5: ExtraModeButton.ani frames 0-2 at x 426 / 538 / 650, y -22 -> +2
            int ma = static_cast<int>((mode_bar_y_ + 22.0) * 256 / 24.0);
            if (mode_bar_y_ > -22.0) {
                double op = std::clamp(ma, 0, 256) / 256.0;
                static const double bx[3] = {426, 538, 650};
                for (int k = 0; k < 3; ++k) draw_ani(game_, list, "ExtraModeButton.ani", 0, k, bx[k], mode_bar_y_, op);
                for (int k = 0; k < 3; ++k) ao_button(game_, list, s, 45 + k, 0, mode_bar_y_, ma, true, mode_glow_[k]);
            }
            int sa = static_cast<int>(((H - sound_bar_y_ - s.bw) * 256) / s.bw + 256);
            if (sound_bar_y_ < H) { // CSoundBar (0x403c20): SoundBar.bmp + -msk.fil at x 0x208
                game_.draw_asset(list, "SoundBar.bmp", "SoundBar-msk.fil", sound_bar_x_, sound_bar_y_, std::clamp(sa, 0, 256) / 256.0);
                for (int k = 0; k < 5; ++k) ao_button(game_, list, s, 40 + k, sound_bar_x_, sound_bar_y_, sa, true, sound_glow_[k]);
            }
            draw_viewer_exit_fade(list);
            return;
        }
        int ma = static_cast<int>((mode_bar_y_ + s.bw) * 256 / s.bw);
        if (mode_bar_y_ > -s.bw) {
            game_.draw_asset(list, "ExtraModeBar.png", "", mode_bar_x_, mode_bar_y_, std::clamp(ma, 0, 256) / 256.0);
            for (int k = 0; k < 4; ++k) ao_button(game_, list, s, 45 + k, mode_bar_x_, mode_bar_y_, ma, true, mode_glow_[k]);
        }
        int sa = static_cast<int>(((H - sound_bar_y_ - s.bw) * 256) / s.bw + 256);
        if (sound_bar_y_ < H) {
            game_.draw_asset(list, "SoundBar.png", "", sound_bar_x_, sound_bar_y_, std::clamp(sa, 0, 256) / 256.0);
            for (int k = 0; k < 5; ++k) ao_button(game_, list, s, 40 + k, sound_bar_x_, sound_bar_y_, sa, true, sound_glow_[k]);
        }
        draw_event_panels(list, s);
        draw_viewer_exit_fade(list);
    }

    void pointer(int type, double x, double y, int button) override {
        if (closing_) return;
        mx_ = x, my_ = y;
        if (viewer_ >= 0) return viewer_pointer(type, button);
        const ClassicSystem& s = ao_system(game_);
        // The bar pages its shown rows (0x4122a0 / 0x4123c0, states 0x1e000000).
        if (scroll_bar_input(game_, scroll_bar_, type, x, y, button, page(), scroll_bar_.shown, scroll_bar_.shown,
                             [this](int v) { scroll(v - page()); }))
            return;
        bool on_bar = dock_bar_pointer(bar_.get(), type, x, y, button);
        int mode_count = parfait_ ? 3 : 4;
        int mode_row = -1, sound_row = -1;
        for (int k = 0; k < mode_count && !on_bar; ++k)
            if (ao_button_hit(game_, s, 45 + k, mode_bar_x_, mode_bar_y_, x, y)) mode_row = 45 + k;
        for (int k = 0; k < 5 && !on_bar; ++k)
            if (ao_button_hit(game_, s, 40 + k, sound_bar_x_, sound_bar_y_, x, y)) sound_row = 40 + k;
        hover_glows(game_, mode_glow_, 45, mode_count, mode_row);
        hover_glows(game_, sound_glow_, 40, 5, sound_row);
        int hit = (on_bar || mode_row >= 0 || sound_row >= 0) ? -1 : item_at(x, y);
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            bool on = i == hit && items_[i].valid;
            if (on && !items_[i].glow.hovered) game_.play_system_se(0);
            items_[i].glow.hover(on);
        }
        if (hit >= 0 && items_[hit].valid) selected_ = hit;
        event_panel_follow(hit);
        if (type == 0) {
            int row = mode_row >= 0 ? mode_row : sound_row;
            if (row >= 0) {
                const ClassicButton& hb = s.row(row);
                if (!parfait_) {
                    if (mode_row >= 0) game_.show_help(hb.help, mode_bar_x_ + hb.x + 40.0, 40.0, true);
                    else game_.show_help(hb.help, sound_bar_x_ + hb.x + 20.0, 552.0, true);
                } else {
                    game_.show_help(hb.help, x, y);
                }
            } else if (!on_bar) {
                game_.hide_help();
            }
        }
        if (type != 1 || on_bar) return;
        if (button == 1) { // 0x40d630 state 2: closes, SE 2
            game_.play_system_se(2);
            return close();
        }
        if (button != 0) return;
        if (mode_row >= 0) { // rows 45-48 (0x4142c9): another mode builds its page
            static const int modes[4] = {0, 1, 2, 3};
            if (modes[mode_row - 45] != mode_) {
                game_.play_system_se(1);
                set_mode(modes[mode_row - 45]);
            }
            return;
        }
        if (sound_row >= 0) {
            if (sound_row != 44) game_.play_system_se(1);
            return sound(sound_row);
        }
        if (hit >= 0 && items_[hit].valid) click(items_[hit]);
    }

    void wheel(double dy) override {
        if (closing_ || viewer_ >= 0) return;
        scroll(dy > 0 ? -1 : 1); // 0x412bb0 / 0x412ec0: a row
    }

    // Keyboard / pad navigation (Aozora 0x40d630 / Parfait 0x40e2b0): arrows move selection across
    // the 5x4 grid or 2x12 list (auto-scrolling), A/Enter opens/plays, B/Escape closes.
    bool key(const std::string& name) override {
        if (closing_) return false;
        bool back = name == "Escape" || name == "Back" || name == "Backspace" || name == game_.settings().key(Settings::KeyB);
        bool ok = name == "Return" || name == "Enter" || name == "Space" || name == game_.settings().key(Settings::KeyA);
        if (viewer_ >= 0) {
            if (back) { viewer_pointer(1, 1); return true; }
            if (ok) { viewer_pointer(1, 0); return true; }
            bool can_pan_x = view_w_ > static_cast<int>(W);
            bool can_pan_y = view_h_ > static_cast<int>(H);
            if (can_pan_x && (name == "Left" || name == "Right")) {
                pan_x_ = std::clamp(pan_x_ + (name == "Right" ? 24 : -24), 0, view_w_ - static_cast<int>(W));
                return true;
            }
            if (can_pan_y && (name == "Up" || name == "Down")) {
                pan_y_ = std::clamp(pan_y_ + (name == "Down" ? 24 : -24), 0, view_h_ - static_cast<int>(H));
                return true;
            }
            return true;
        }
        if (back) {
            game_.play_system_se(2);
            close();
            return true;
        }
        if (ok) {
            if (selected_ >= 0 && selected_ < static_cast<int>(items_.size()) && items_[selected_].valid) click(items_[selected_]);
            return true;
        }
        int c = cols(), r = rows(), total = count();
        if (total <= 0) return false;
        int cur = selected_ >= 0 ? page() * c + selected_ : page() * c;
        int next = cur;
        if (name == "Left") next = (cur % c > 0) ? cur - 1 : cur;
        else if (name == "Right") next = (cur % c + 1 < c && cur + 1 < total) ? cur + 1 : cur;
        else if (name == "Up") next = std::max(0, cur - c);
        else if (name == "Down") next = std::min(total - 1, cur + c);
        else if (name == "PageUp") next = std::max(0, cur - c * r);
        else if (name == "PageDown") next = std::min(total - 1, cur + c * r);
        else return false;
        int target_row = next / c;
        if (target_row < page()) scroll(target_row - page());
        else if (target_row >= page() + r) scroll(target_row - (page() + r - 1));
        int local = next - page() * c;
        if (local >= 0 && local < static_cast<int>(items_.size()) && items_[local].valid) {
            if (local != selected_) game_.play_system_se(0);
            selected_ = local;
            for (int i = 0; i < static_cast<int>(items_.size()); ++i) items_[i].glow.hover(i == selected_);
            event_panel_follow(selected_);
        }
        return true;
    }

private:
    struct Item {
        int entry = -1;
        bool valid = false, seen = false, closing = false;
        std::vector<int> pictures; // CG / 回想: the thumbnails it cycles through (+0xb4)
        int bgm = -1, event = -1, icon = -1;
        int fade = 0;  // +0x4c: 0x20 a frame to 0x100, back when closing
        int shown = 0, tick = 0; // +0xf4 / +0xf8: the picture shown, its 64-frame counter
        ClassicGlow glow;
    };

    bool grid() const { return mode_ == 0 || mode_ == 2; }
    int cols() const { return grid() ? 5 : 2; }
    int rows() const { return grid() ? 4 : 12; }
    int count() const {
        switch (mode_) {
        case 0: return static_cast<int>(cg_.size());
        case 1: return static_cast<int>(music_.size());
        case 2: return static_cast<int>(replay_.size());
        default: return static_cast<int>(event_.size());
        }
    }
    int& page() { return g_extras_page[mode_]; }
    int page() const { return g_extras_page[mode_]; }
    int total_rows() const { return std::max(1, (count() + cols() - 1) / cols()); }

    void set_mode(int mode) {
        mode_ = mode;
        static const int titles[4] = {3, 4, 5, 6};
        title_ = ClassicTitleBar{};
        if (parfait_) title_.anim = 0, title_.frame = titles[mode];
        else title_.anim = titles[mode];
        scroll_bar_ = ClassicScrollBar{};
        scroll_bar_.parfait = parfait_;
        scroll_bar_.total = total_rows();
        scroll_bar_.shown = std::min(rows(), scroll_bar_.total);
        page() = std::clamp(page(), 0, scroll_bar_.total - scroll_bar_.shown);
        items_.assign(cols() * rows(), Item{});
        if (parfait_) {
            if (mode_ == 1) { // Parfait CBGMThumbnail (0x410530): on_max 0x80, step 0x10, pulse 0 <-> 0x40
                for (auto& it : items_) { it.glow.on_max = 0x80; it.glow.top = 0x40; it.glow.on_step = 0x10; }
            } else {
                for (auto& it : items_) it.glow.top = 0x80; // 0x40fed0: +0x20 to 0xc0, pulse 0 <-> 0x80
            }
            if (mode_ >= 0 && mode_ <= 2) game_.play_system_voice(4 + mode_); // Parfait.exe 0x414c8d/4cbc/4ceb
        }
        fill();
    }

    // The items of the page (0x40c3e0 / 0x40c960 / 0x40cd60), kept on scrolling (no new fade).
    void fill() {
        Engine& e = game_.engine();
        for (auto& p : panels_) // a new page drops the panel; the pointer makes it again
            if (!p.closing) p.closing = true, p.c = 21, p.step = 6;
        panel_item_ = -1;
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            Item& it = items_[i];
            int fade = it.fade;
            ClassicGlow glow = it.glow;
            it = Item{};
            it.fade = fade, it.glow = glow;
            it.entry = page() * cols() + i;
            it.tick = static_cast<int>(items_.size()) - i;
            if (it.entry >= count()) continue;
            it.valid = true;
            switch (mode_) {
            case 0: // the CG's pictures seen (Visual rows in list 0x162)
                for (int v : cg_[it.entry])
                    if (v >= 0 && e.global_list(0x162, v)) it.pictures.push_back(v);
                it.seen = !it.pictures.empty();
                break;
            case 1:
                it.bgm = music_[it.entry];
                it.seen = it.bgm >= 0 && e.global_list(0x164, it.bgm) != 0;
                break;
            case 2: // a scene seen (list 0x166): all of its pictures
                if (e.global_list(0x166, it.entry))
                    for (int v : replay_[it.entry]) if (v >= 0) it.pictures.push_back(v);
                it.seen = !it.pictures.empty();
                break;
            default:
                it.event = event_[it.entry];
                it.seen = it.event >= 0 && e.global_list(0x168, it.event) == 1;
                it.icon = e.event_character(it.event);
                break;
            }
        }
    }

    void scroll(int d) {
        int before = page();
        page() = std::clamp(page() + d, 0, scroll_bar_.total - scroll_bar_.shown);
        if (page() != before) fill();
    }

    double item_x(int i) const { return grid() ? 12 + 152 * (i % 5) : 20 + 380 * (i % 2); }
    double item_y(int i) const { return grid() ? 64 + 116 * (i / 5) : 60 + 40 * (i / 2); }

    int item_at(double x, double y) const {
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            double w = grid() ? 144 : plate_[mode_ == 3][0], h = grid() ? 108 : plate_[mode_ == 3][1];
            if (x >= item_x(i) && x < item_x(i) + w && y >= item_y(i) && y < item_y(i) + h) return i;
        }
        return -1;
    }

    void draw_thumbnail(DrawList& list, int v, double x, double y, double a, int32_t blit = 0, uint32_t colour = 0) {
        Json t = game_.engine().visual_thumbnail(v);
        if (t.is_null()) return;
        TextureKey key{t["Archive"].as_string(), t["File"].as_string(), false, {}};
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = game_.texture(key);
        int w = 144, h = 108;
        AssetRef ref{t["Archive"].as_string(), t["File"].as_string()};
        game_.engine().size_of(ref, w, h);
        item.sx = 0, item.sy = 0, item.sw = static_cast<float>(w), item.sh = static_cast<float>(h);
        item.x = static_cast<float>(x), item.y = static_cast<float>(y), item.w = 144.0f, item.h = 108.0f;
        item.opacity = static_cast<float>(a);
        item.aux = blit;
        item.color = colour;
    }

    void outline(DrawList& list, double l, double t, double r, double b, uint32_t rgb, double a) {
        uint32_t c = (static_cast<uint32_t>(std::clamp(a, 0.0, 1.0) * 255) << 24) | rgb;
        game_.fill(list, l, t, r - l, 1, c);
        game_.fill(list, l, b - 1, r - l, 1, c);
        game_.fill(list, l, t + 1, 1, b - t - 2, c);
        game_.fill(list, r - 1, t + 1, 1, b - t - 2, c);
    }

    // CCGThumbnail draw (0x40c230): a white frame 1 px out and a black one 2 px out (rectangle
    // outlines), the picture shown (every 64 frames the next seen one) or ExtraModeCGThumbnail.png,
    // plain then added in the glow colour once in. CBGMThumbnail (0x40c850) / CEventThumbnail
    // (0x40cbf0): their plate, the event's icon (ExtraModeEventIcon.ani, its character - 1) at
    // (+0x28, +0x21), the name (ExtraModeBGMName.ani by Bgm.dat row / ExtraModeEventName.ani by
    // Event.dat row) at the plate's middle, then the plate again in the glow colour.
    void draw_item(DrawList& list, const ClassicSystem& s, int i) {
        const Item& it = items_[i];
        if (!it.valid || it.fade <= 0) return;
        double x = item_x(i), y = item_y(i);
        bool in = it.fade >= 256 && !it.closing;
        double a = in ? 1.0 : it.fade / 256.0;
        uint32_t glow = glow_of(s, it.glow.value());
        if (parfait_) {
            if (grid()) { // Parfait CCGThumbnail (0x40ffd0): white/black outlines, 50% unseen ExtraModeCGThumbnail.bmp, cyan additive hover
                outline(list, x - 1, y - 1, x + 0x91, y + 0x6d, 0xffffff, a);
                outline(list, x - 2, y - 2, x + 0x92, y + 0x6e, 0, a);
                if (!it.pictures.empty()) {
                    int v = it.pictures[it.shown % it.pictures.size()];
                    draw_thumbnail(list, v, x, y, a);
                } else {
                    game_.draw_asset(list, "ExtraModeCGThumbnail.bmp", "", x, y, a * 0.5);
                }
                if (in && it.glow.hovered && it.glow.value() > 0) {
                    uint32_t ca = static_cast<uint32_t>(std::clamp(it.glow.value(), 0, 255)) << 24 | 0x00ffffu;
                    DrawItem& r = list.add(DrawKind::Fill);
                    r.x = static_cast<float>(x), r.y = static_cast<float>(y), r.w = 0x90, r.h = 0x6c;
                    r.color = ca, r.aux = 0x100;
                }
                return;
            }
            // Parfait CBGMThumbnail (0x410530): ExtraModeBGMThumbnail.bmp + -msk.fil (hovered: white fade blit 0x20),
            // ExtraModeBGMName.ani frame (entry) at (+w/2+1,+h/2+2) shadow 0x200 then (+w/2,+h/2+1) add 0x100.
            if (in && it.glow.hovered && it.glow.value() > 0)
                game_.draw_asset(list, "ExtraModeBGMThumbnail.bmp", "ExtraModeBGMThumbnail-msk.fil", x, y, it.glow.value() / 256.0, 0x20);
            else
                game_.draw_asset(list, "ExtraModeBGMThumbnail.bmp", "ExtraModeBGMThumbnail-msk.fil", x, y, a);
            if (it.seen) {
                double cx = x + plate_[0][0] / 2, cy = y + plate_[0][1] / 2;
                draw_ani(game_, list, "ExtraModeBGMName.ani", 0, it.entry, cx + 1, cy + 2, a, 0x200);
                draw_ani(game_, list, "ExtraModeBGMName.ani", 0, it.entry, cx, cy + 1, a, 0x100);
            }
            return;
        }
        if (grid()) {
            outline(list, x - 1, y - 1, x + 0x91, y + 0x6d, 0xffffff, a);
            outline(list, x - 2, y - 2, x + 0x92, y + 0x6e, 0, a);
            if (!it.pictures.empty()) {
                int v = it.pictures[it.shown % it.pictures.size()];
                draw_thumbnail(list, v, x, y, a);
                if (in) draw_thumbnail(list, v, x, y, 1, 0x2000, glow);
            } else {
                game_.draw_asset(list, "ExtraModeCGThumbnail.png", "", x, y, a);
                if (in) game_.draw_asset(list, "ExtraModeCGThumbnail.png", "", x, y, 1, 0x2000, glow);
            }
            return;
        }
        const char* plate = mode_ == 1 ? "ExtraModeBGMThumbnail.png" : "ExtraModeEventThumbnail.png";
        game_.draw_asset(list, plate, "", x, y, a);
        if (it.seen) {
            if (mode_ == 3 && it.icon > 0) draw_ani(game_, list, "ExtraModeEventIcon.ani", it.icon - 1, 0, x + 0x28, y + 0x21, a);
            const char* name = mode_ == 1 ? "ExtraModeBGMName.ani" : "ExtraModeEventName.ani";
            draw_ani(game_, list, name, mode_ == 1 ? it.bgm : it.event, 0, x + plate_[mode_ == 3][0] / 2, y + plate_[mode_ == 3][1] / 2, a);
        }
        if (in) game_.draw_asset(list, plate, "", x, y, 1, 0x2000, glow);
    }

    // A left click (0x40d630 state 2): a CG with pictures seen opens them one at a time; a track
    // heard plays (SE 1); a 回想 or event seen is picked and the extras close; otherwise the info
    // line and SE 3.
    void click(Item& it) {
        static const char* const unseen[4] = {"一度も見たことがないＣＧです", "一度も聞いたことがない曲です",
                                              "一度も見たことがないシーンです", "一度も見たことがないシーンです"};
        if (!it.seen) {
            game_.info(unseen[mode_], false, false);
            game_.play_system_se(3);
            return;
        }
        game_.play_system_se(1);
        if (mode_ == 0) {
            viewer_pictures_ = it.pictures;
            viewer_ = 0;
            viewer_prev_ = -1;
            viewer_fade_ = 0;
            pan_x_ = pan_y_ = prev_pan_x_ = prev_pan_y_ = vx_ = vy_ = 0;
            return;
        }
        if (mode_ == 1) {
            current_ = it.entry; // Aozora 0x40d8d9 / Parfait 0x40f640: record active track for Play/Prev/Next
            game_.play_bgm_row(it.bgm);
            return;
        }
        if (play_) play_(mode_, it.entry);
        close();
    }

    // CSoundBar's rows 40-44: the previous track, play, the next, stop, back (closes the extras).
    void sound(int row) {
        if (row == 44) {
            game_.play_system_se(2);
            return close();
        }
        if (row == 43) return game_.stop_bgm();
        int n = static_cast<int>(music_.size());
        if (n == 0) return;
        if (row == 41) {
            if (current_ >= 0 && current_ < n && music_[current_] >= 0) {
                game_.play_bgm_row(music_[current_]);
                return;
            }
            // Aozora 0x4130f0:2269: when no track selected (current_ < 0), Play falls through to Next (first unlocked track).
            row = 42;
        }
        for (int k = 0; k < n; ++k) { // the next / previous track heard
            current_ = ((current_ < 0 ? (row == 42 ? -1 : 0) : current_) + (row == 42 ? 1 : -1) + n) % n;
            if (music_[current_] >= 0 && game_.engine().global_list(0x164, music_[current_])) {
                game_.play_bgm_row(music_[current_]);
                return;
            }
        }
    }

    // The CG shown full (state 4): a left click the next picture (after the last, back to the
    // list), a right click back; the pointer within 20 px of an edge pans that way, 8 px a frame at
    // most, speeding up by 1 a frame (0x40e7d0-0x40e8f0).
    void viewer_pointer(int type, int button) {
        if (type != 1) return;
        if (button == 1 || (button == 0 && viewer_ + 1 >= static_cast<int>(viewer_pictures_.size()))) {
            game_.play_system_se(button == 1 ? 2 : 1);
            if (viewer_ >= 0 && viewer_ < static_cast<int>(viewer_pictures_.size())) {
                viewer_exit_prev_ = viewer_pictures_[viewer_];
                viewer_exit_px_ = pan_x_, viewer_exit_py_ = pan_y_;
                viewer_exit_fade_ = 16; // Parfait 0x40f0b0 / Aozora: 16-frame crossfade back to Extras grid
            }
            viewer_ = -1;
            return;
        }
        if (button == 0) {
            viewer_prev_ = viewer_pictures_[viewer_];
            prev_pan_x_ = pan_x_, prev_pan_y_ = pan_y_;
            ++viewer_;
            viewer_fade_ = 0;
            pan_x_ = pan_y_ = 0;
            game_.play_system_se(1);
        }
    }

    void draw_viewer(DrawList& list) {
        int v = viewer_pictures_[viewer_];
        auto bg = game_.engine().background(v, ImageEffect{});
        if (!bg.image.valid()) return;
        int w = static_cast<int>(W), h = static_cast<int>(H);
        game_.engine().size_of(bg.image, w, h);
        view_w_ = w, view_h_ = h;
        game_.fill(list, 0, 0, W, H, 0xFF000000u);
        // Aozora 0x40e953 -> CMain_004166e0(0x10): crossfade 16 frames from previous CG variant without black flash.
        if (viewer_prev_ >= 0 && viewer_fade_ < 16) {
            auto pbg = game_.engine().background(viewer_prev_, ImageEffect{});
            if (pbg.image.valid()) {
                int pw = static_cast<int>(W), ph = static_cast<int>(H);
                game_.engine().size_of(pbg.image, pw, ph);
                DrawItem& prev = list.add(DrawKind::Sprite);
                prev.texture = game_.texture({pbg.image.archive, pbg.image.file, false, {}});
                prev.sx = 0, prev.sy = 0, prev.sw = static_cast<float>(pw), prev.sh = static_cast<float>(ph);
                prev.x = static_cast<float>(-prev_pan_x_), prev.y = static_cast<float>(-prev_pan_y_);
                prev.w = prev.sw, prev.h = prev.sh;
                prev.opacity = 1.0f;
            }
        }
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = game_.texture({bg.image.archive, bg.image.file, false, {}});
        item.sx = 0, item.sy = 0, item.sw = static_cast<float>(w), item.sh = static_cast<float>(h);
        item.x = static_cast<float>(-pan_x_), item.y = static_cast<float>(-pan_y_);
        item.w = item.sw, item.h = item.sh;
        item.opacity = static_cast<float>(std::min(16, viewer_fade_) / 16.0); // 0x4166e0 (0x10)
    }

    void draw_viewer_exit_fade(DrawList& list) {
        if (viewer_ >= 0 || viewer_exit_fade_ <= 0 || viewer_exit_prev_ < 0) return;
        auto pbg = game_.engine().background(viewer_exit_prev_, ImageEffect{});
        if (!pbg.image.valid()) return;
        int pw = static_cast<int>(W), ph = static_cast<int>(H);
        game_.engine().size_of(pbg.image, pw, ph);
        DrawItem& prev = list.add(DrawKind::Sprite);
        prev.texture = game_.texture({pbg.image.archive, pbg.image.file, false, {}});
        prev.sx = 0, prev.sy = 0, prev.sw = static_cast<float>(pw), prev.sh = static_cast<float>(ph);
        prev.x = static_cast<float>(-viewer_exit_px_), prev.y = static_cast<float>(-viewer_exit_py_);
        prev.w = prev.sw, prev.h = prev.sh;
        prev.opacity = static_cast<float>(viewer_exit_fade_ / 16.0);
    }

    void tick() {
        int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = frame;
        for (int n = 0; frame_ < frame && n < 120; ++n) ++frame_, step();
        frame_ = frame;
    }
    void step() {
        const ClassicSystem& s = ao_system(game_);
        for (auto& it : items_) {
            it.fade = it.closing ? std::max(0, it.fade - 0x20) : std::min(0x100, it.fade + 0x20);
            it.glow.step();
            if (++it.tick >= 0x40) { // 0x40c0c0: every 64 frames the next picture
                it.tick = 0;
                if (!it.pictures.empty()) it.shown = (it.shown + 1) % static_cast<int>(it.pictures.size());
            }
        }
        bool instant = game_.settings().effect_speed(95) >= 32; // Aozora DAT_00a86894 / Parfait DAT_00e9a6d0
        title_.step(instant);
        scroll_bar_.step(instant);
        for (auto& gl : mode_glow_) gl.step();
        for (auto& gl : sound_glow_) gl.step();
        for (auto& p : panels_) { // 0x40fac0: c by 6 … 1 to 21; closing (0x40acd0) from 21 back the same
            if (p.step > 0) p.c += p.closing ? -p.step-- : p.step--;
        }
        panels_.erase(std::remove_if(panels_.begin(), panels_.end(), [](const EventPanel& p) { return p.closing && p.step == 0; }),
                      panels_.end());
        if (parfait_) { // 0x40e3d5: y moves -22 <-> +2 by 4/frame (instant if DAT_00e9a6d0)
            if (instant) mode_bar_y_ = closing_ ? -22.0 : 2.0;
            else mode_bar_y_ = closing_ ? std::max(-22.0, mode_bar_y_ - 4) : std::min(2.0, mode_bar_y_ + 4);
        } else if (instant) {
            mode_bar_y_ = closing_ ? static_cast<double>(-s.bw) : 0.0;
        } else {
            mode_bar_y_ = closing_ ? std::max<double>(-s.bw, mode_bar_y_ - 5) : std::min(0.0, mode_bar_y_ + 5);
        }
        if (instant) {
            sound_bar_y_ = closing_ ? static_cast<double>(H) : static_cast<double>(H - s.bw);
            bar_x_ = closing_ ? static_cast<double>(W) : static_cast<double>(W - s.bw);
        } else {
            sound_bar_y_ = closing_ ? std::min<double>(H, sound_bar_y_ + 5) : std::max<double>(H - s.bw, sound_bar_y_ - 5);
            double to = closing_ ? W : W - s.bw;
            bar_x_ = bar_x_ < to ? std::min(to, bar_x_ + 5) : std::max(to, bar_x_ - 5);
        }
        if (viewer_ < 0 && viewer_exit_fade_ > 0) --viewer_exit_fade_;
        if (viewer_ >= 0) {
            ++viewer_fade_;
            auto edge = [](double p, double size, int& vel) {
                if (p < 0x15) vel = std::max(-8, vel - 1);
                else if (p >= size - 0x14) vel = std::min(8, vel + 1);
                else if (vel > 0) --vel;
                else if (vel < 0) ++vel;
            };
            edge(mx_, W, vx_);
            edge(my_, H, vy_);
            pan_x_ = std::clamp(pan_x_ + vx_, 0, std::max(0, view_w_ - static_cast<int>(W)));
            pan_y_ = std::clamp(pan_y_ + vy_, 0, std::max(0, view_h_ - static_cast<int>(H)));
        }
    }

    std::function<void(int, int)> play_;
    bool parfait_ = false;
    std::vector<std::vector<int>> cg_, replay_;
    std::vector<int> music_, event_;
    int mode_ = 0, current_ = -1;
    std::vector<Item> items_;
    ClassicTitleBar title_;
    ClassicScrollBar scroll_bar_;
    ClassicGlow mode_glow_[4], sound_glow_[5];
    double mode_bar_x_ = 448, mode_bar_y_ = -30, sound_bar_x_ = 500, sound_bar_y_ = 600;
    int plate_[2][2] = {{360, 36}, {360, 36}};
    bool closing_ = false;
    std::unique_ptr<GameScreen> bar_;
    double bar_x_ = W;
    int viewer_ = -1, viewer_prev_ = -1, viewer_fade_ = 0, pan_x_ = 0, pan_y_ = 0, prev_pan_x_ = 0, prev_pan_y_ = 0, vx_ = 0, vy_ = 0, view_w_ = 800, view_h_ = 600;
    int viewer_exit_prev_ = -1, viewer_exit_fade_ = 0, viewer_exit_px_ = 0, viewer_exit_py_ = 0;
    std::vector<int> viewer_pictures_;
    // CEventInfo (vtable 0x481f9c; init 0x40acf0, update 0x40fac0, draw 0x40ac60, close 0x40acd0), made
    // by a seen event's item under the pointer (0x40cd60 → 0x41a580): 340 wide about the plate's middle,
    // 20 below it for items above y 0x118, else 20 above it (its height taken off), kept 10 px inside;
    // 60 high plus each summary's height + 5. On it (type 0x400, its width): the title at (0, 7) in
    // 0xffff00, a white line at 30 from 8 to the width - 8, the kind ([0x4965e8]) and
    // "（name，name）" (Char.dat, Event.dat +0x16c…) at (0, 34) in the kind's colour ([0x480928]), a
    // line at 58, the first summary (+0x44) at (0, 61) in 0x00ffff, a line 2 below it, the second
    // (+0xc4) 5 below it in white. A HelpChip box like CSaveInfo's.
    struct EventPanel {
        int event = -1, item = -1;
        double x0 = 0, y0 = 0, w = 340, h = 60, h1 = 0, h2 = 0;
        std::string title, kind, text1, text2;
        uint32_t kind_rgb = 0xffffff;
        int c = 0, step = 6;
        bool closing = false;
    };
    std::vector<EventPanel> panels_;
    int panel_item_ = -1;

    double text_height(const std::string& t, const TextStyle& st) const {
        double bottom = 0;
        for (const auto& run : layout_text(utf8_to_utf32(t), {}, st)) bottom = std::max(bottom, run.y + run.h);
        return bottom;
    }

    void event_panel_follow(int hit) {
        int item = mode_ == 3 && hit >= 0 && items_[hit].valid && items_[hit].seen ? hit : -1;
        if (item == panel_item_) return;
        for (auto& p : panels_)
            if (!p.closing) p.closing = true, p.c = 21, p.step = 6;
        panel_item_ = item;
        if (item < 0) return;
        static const char* const kinds[7] = {"通常イベント", "重要イベント", "強制イベント", "条件付き強制イベント",
                                              "キャラルートイベント", "エピローグ", "特別イベント"};
        static const uint32_t colours[7] = {0xffffff, 0xff2020, 0x00ff00, 0x4040ff, 0xff6000, 0xff6000, 0xff6000};
        const ClassicSystem& s = ao_system(game_);
        Json info = game_.engine().event_info(items_[item].event);
        EventPanel p;
        p.event = items_[item].event, p.item = item;
        p.title = info["Name"].as_string();
        int kind = info["Kind"].as_int(-1);
        p.kind = (kind >= 0 && kind < 7 ? kinds[kind] : "") + info["Type"].as_string();
        p.kind_rgb = kind >= 0 && kind < 7 ? colours[kind] : 0xffffff;
        p.text1 = info["Text"].as_string(), p.text2 = info["Text2"].as_string();
        TextStyle st = ao_style(s, 0x400, 0xffffff, p.w);
        if (!p.text1.empty()) p.h1 = text_height(p.text1, st), p.h += p.h1 + 5;
        if (!p.text2.empty()) p.h2 = text_height(p.text2, st), p.h += p.h2 + 5;
        double pw = plate_[1][0], ph = plate_[1][1];
        double cx = item_x(item) + pw / 2, iy = item_y(item);
        bool below = iy < 0x118;
        double y = iy + ph / 2 + (below ? 20 : -20);
        p.x0 = std::clamp(cx - 0xaa, 10.0, W - 10 - p.w);
        p.y0 = below ? y : y - p.h;
        p.y0 = std::clamp(p.y0, 10.0, H - 10 - p.h);
        panels_.push_back(p);
    }

    void draw_event_panels(DrawList& list, const ClassicSystem& s) {
        for (const auto& p : panels_) {
            int c = std::clamp(p.c, 0, 21);
            bool still = !p.closing && p.step == 0;
            int scale = still ? 0x100 : 0x120 - c * 32 / 21;
            double a = still ? 1.0 : (c * 256 / 21) / 256.0;
            if (a <= 0) continue;
            info_chip(game_, list, static_cast<int>(p.x0 + p.w / 2), static_cast<int>(p.y0 + p.h / 2), static_cast<int>(p.w),
                      static_cast<int>(p.h), scale, a);
            auto line = [&](double ly) {
                game_.fill(list, p.x0 + 8, p.y0 + ly, p.w - 16, 1, (static_cast<uint32_t>(a * 255) << 24) | 0xffffff);
            };
            ao_text(list, p.title, ao_style(s, 0x400, 0xffff00, p.w), p.x0, p.y0 + 7, a);
            line(0x1e);
            ao_text(list, p.kind, ao_style(s, 0x400, p.kind_rgb, p.w), p.x0, p.y0 + 0x22, a);
            double y2 = 0x38;
            if (!p.text1.empty()) {
                line(0x3a);
                ao_text(list, p.text1, ao_style(s, 0x400, 0x00ffff, p.w), p.x0, p.y0 + 0x3d, a);
                y2 = p.h1 + 0x3d;
            }
            if (!p.text2.empty()) {
                line(y2 + 2);
                ao_text(list, p.text2, ao_style(s, 0x400, 0xffffff, p.w), p.x0, p.y0 + y2 + 5, a);
            }
        }
    }

    double mx_ = 0, my_ = 0;
    int selected_ = -1;
    int64_t frame_ = -1;
};

} // namespace

std::unique_ptr<GameScreen> make_classic_extras_screen(Game& game, int mode, std::function<void(int, int)> play) {
    return std::make_unique<ClassicExtrasScreen>(game, mode, std::move(play));
}

} // namespace nexas
