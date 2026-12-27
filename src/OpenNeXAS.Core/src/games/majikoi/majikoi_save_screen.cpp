// Majikoi save / load screen (CSaveMenu 0x460ca0).
#include "game.h"
#include "ui/ui_shared.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <optional>

namespace nexas {

using namespace screen_ui;

namespace {

// --- Save / load: the exe's save list (docs/engine-notes.md, "Save list") ---
//
// The title bar (CTabBar-like CTitleBar 0x484690) at the top, ten items (CSaveMenu 0x460ca0) of
// Button.dat rows 15-24 below it, the tab bar (CTabBar 0x484510) with rows 36-43 at the bottom,
// the scroll bar on the right, over the system-screen backdrop. The save bar (CSaveBar) closes
// while a system screen is open (0x482889: [0x632cec] = 0x40). Not read yet: the items' slide in
// from the bar, moving / deleting / editing a slot, the overwrite and load confirmations.

// The scroll position, kept between openings like the exe's [0x632828].
int g_save_scroll = 0;

class SaveScreen : public HitScreen {
public:
    SaveScreen(Game& game, bool save)
        : HitScreen(game), save_(save), opened_frame_(game.now() * 60 / 1000),
          bar_(game, &(g_save_scroll = std::clamp(game.settings().save_scroll, 0, rows_of(game) - shown_of(game.profile()))), rows_of(game),
               shown_of(game.profile()), 1), Shown(shown_of(game.profile())) {
        newest_ = newest_slot();
        for (int k = 0; k < 8; ++k) tabs_[k] = ExeButton::of(game_.button_def(36 + k));
        new_fade_.start();
    }

    ~SaveScreen() override { game_.settings().save_scroll = g_save_scroll; }
    bool backdrop() const override { return true; }
    void begin_close() override {
        if (closing_ < 0) closing_ = game_.now() * 60 / 1000;
        hits_.clear();
        game_.hide_help();
    }
    // Gone once the items have slid back to the bar (0x461130: 32 - [0x632ac8] frames); the bars
    // are back sooner.
    bool closed() const override { return closing_ >= 0 && game_.now() * 60 / 1000 - closing_ >= SlideFrames(); }

    void draw(DrawList& list) override {
        hits_.clear();
        int64_t frame = game_.now() * 60 / 1000;
        step(frame);
        const GameProfile& p = game_.profile();
        Engine& engine = game_.engine();
        // A bar's counter: (32 - [0x632ac8]) × 8 / 16 frames from opening (0x4845b5), linear; it
        // counts back down once the screen closes (0x484524).
        double c = bar_counter(frame);

        // Title bar (0x484690): column 237 + 0 save / 1 load at (0, 35 × c - 35), alpha c.
        game_.draw_frame(list, game_.interface_frame(p.ui_number(237 + (save_ ? 0 : 1), 72 + (save_ ? 0 : 1))), 0, 35 * c - 35, c);

        // The items (0x460ca0), each at its slide (item_x).
        for (int i = 0; i < Shown; ++i) {
            size_t first = list.items.size();
            draw_item(list, engine, p, i, frame);
            double dx = item_x(i, frame);
            for (size_t k = first; k < list.items.size(); ++k) {
                list.items[k].x += static_cast<float>(dx);
                if (list.items[k].clip_w > 0) list.items[k].clip_x += static_cast<float>(dx);
            }
            if (!hits_.empty() && hits_.back().y == 35 + 50.0 * i) hits_.back().x += dx;
        }

        // The scroll bar (CScrollBar, made for the list at 0x4396a5).
        bar_.draw(list, c, frame - opened_frame_);

        // Tab bar (0x484510): column 201 at (30 × c - 30, 600 - 30 - 35), its buttons 36-43 on it:
        // the first slot shown becomes 1, 25, 50, 75 or the first autosave.
        double tab_x = p.ui_number(42, 30) * c - p.ui_number(42, 30), tab_y = p.tab_bar_y(H);
        int a = static_cast<int>(256 * c);
        bool has_btn_dat = !game_.button_def(36).is_null();
        if (has_btn_dat) {
            game_.draw_frame(list, game_.interface_frame(p.ui_number(201, 37)), tab_x, tab_y, c);
            if (p.is_baldr_sky()) {
                // BALDR SKY: the tab rows have no Interface.spm pictures. The exe draws tabbar.spm
                // frame 0 (79x25) and label animations 21..28 at each row's absolute (X, Y). Keep
                // only the four proven jump tabs live; AUTO (0x4351c2) and edit modes stay gated.
                for (int k = 0; k < BaldrJumpTabs; ++k) {
                    double bx, by, bw, bh;
                    if (!baldr_tab_rect(k, tab_x, bx, by, bw, bh)) continue;
                    game_.draw_spm(list, "tabbar.spm", 0, bx, by, c);
                    int lf = game_.spm_frame("tabbar.spm", 21 + k, 0);
                    double lx0, ly0, lx1, ly1;
                    if (lf < 0 || !game_.spm_rect("tabbar.spm", lf, lx0, ly0, lx1, ly1)) continue;
                    double lx = bx + (bw - (lx1 - lx0)) / 2.0 - lx0;
                    double ly = by + (bh - (ly1 - ly0)) / 2.0 - ly0;
                    game_.draw_spm(list, "tabbar.spm", lf, lx, ly, c);
                }
            } else {
                for (int k = 0; k < 8; ++k) {
                    Json d = game_.button_def(36 + k);
                    if (!d.is_null()) tabs_[k].draw(game_, list, tab_x + d["X"].as_double(), tab_y + d["Y"].as_double(), k < 5 || mode_ == k - 4, a);
                }
            }
        } else if (game_.engine().load_spm("TabBarButton.ani")) {
            // Aozora: TabBarButton.ani frames 4..8 are 80x30 glossy pills ("1~", "25~", "50~", "75~", "AUTO").
            for (int k = 0; k < 5; ++k) {
                double bx = tab_x + 80.0 * k;
                game_.draw_spm(list, "TabBarButton.ani", 4 + k, bx, tab_y, c);
                if (tabs_[k].hover_value() > 0)
                    game_.draw_spm(list, "TabBarButton.ani", 4 + k, bx, tab_y, c, 0x2000,
                                   glow_colour(p, tabs_[k].hover_value(), tabs_[k].pulse));
            }
        } else {
            // Parfait: TabBar.ani frame 1 (408x32) already has the five green/gold pills baked in.
            game_.draw_frame(list, game_.interface_frame(p.ui_number(201, 37)), tab_x, tab_y, c);
            for (int k = 0; k < 5; ++k) {
                if (tabs_[k].hovered)
                    game_.fill(list, tab_x + 80.0 * k + 3, tab_y + 3, 74, 26, 0x40FFE880u);
            }
        }

        // Aozora / Parfait bottom-right SystemBar (TITLE / EXIT / BACK).
        if (!p.is_majikoi_family())
            game_.draw_bar(list, game_.system_bar_x(), game_.interface_frame(p.ui_number(189, 34)), Game::system_buttons(), system_hover_, c);

        if (closing_ < 0) draw_panel(list, engine, p, frame);
    }

    // The save bar in play (Game::draw_save_bar): the ten items docked at the bar's x with its
    // alpha (CSaveMenu state 0, 0x460875: x = the bar's, alpha = the bar's), so their left 30 px
    // show in the bar; the hovered one gets its panel to its left (anchor 2).
    void draw_docked(DrawList& list, double x, double alpha) override {
        docked_ = true;
        dock_x_ = x;
        hits_.clear();
        int64_t frame = game_.now() * 60 / 1000;
        step(frame);
        const GameProfile& p = game_.profile();
        Engine& engine = game_.engine();
        for (int i = 0; i < Shown; ++i) {
            size_t first = list.items.size();
            draw_item(list, engine, p, i, frame);
            for (size_t k = first; k < list.items.size(); ++k) {
                list.items[k].x += static_cast<float>(x);
                if (list.items[k].clip_w > 0) list.items[k].clip_x += static_cast<float>(x);
                list.items[k].opacity *= static_cast<float>(alpha);
            }
            if (!hits_.empty() && hits_.back().y == 35 + 50.0 * i) hits_.back().x += x;
        }
        draw_panel(list, engine, p, frame);
    }

    void pointer(int type, double x, double y, int button) override {
        if (closing_ >= 0) return;
        if (docked_) {
            // In play the items answer the help line of their panel: 「■左クリックでセーブ /
            // 右クリックでロード」.
            px_ = x;
            py_ = y;
            if (type != 1 || (button != 0 && button != 1)) return;
            for (int i = 0; i < Shown; ++i)
                if (hot(dock_x_, 35 + 50.0 * i, ItemWidth, 50)) {
                    int slot = slot_of(g_save_scroll + i);
                    if (button == 0 && g_save_scroll + i + 1 < FirstAuto && game_.can_save()) choose(slot);
                    else if (button == 1) load_docked(slot);
                    return;
                }
            return;
        }
        if (type == 0) {
            int tab = tab_at(x, y);
            for (int k = 0; k < 8; ++k) {
                bool on = k == tab;
                if (on && !tabs_[k].hovered) game_.play_system_se(0);
                tabs_[k].hovered = on;
            }
            if (!game_.profile().is_majikoi_family()) {
                int sh = game_.bar_button_at(x, y, game_.system_bar_x(), Game::system_buttons());
                if (sh >= 0 && sh != system_hover_) game_.play_system_se(0);
                system_hover_ = sh;
            }
            std::string help = tab >= 0 ? game_.button_def(36 + tab)["Help"].as_string() : bar_.help(x, y, bar_counter(game_.now() * 60 / 1000));
            game_.show_help(help, x, y);
        }
        if (type == 1 && button == 0) {
            if (int tab = tab_at(x, y); tab >= 0) {
                press_tab(tab);
                return;
            }
            if (!game_.profile().is_majikoi_family()) {
                int sb = game_.bar_button_at(x, y, game_.system_bar_x(), Game::system_buttons());
                if (sb >= 0) {
                    Game::BarAction act = Game::system_buttons()[sb].action;
                    if (act == Game::BarAction::CloseMenu) close();
                    else game_.run_bar_action(act);
                    return;
                }
            }
        }
        HitScreen::pointer(type, x, y, button);
    }

    // The wheel on an item (0x42ca80, in play or in the save / load list) protects slots 1-99 or
    // lifts that (SE 1); an autosave row says 「このデータの保護は解除できません」 (SE 3). Elsewhere it
    // scrolls.
    void wheel(double dy) override {
        if (closing_ >= 0) return;
        for (int i = 0; i < Shown; ++i)
            if (docked_ ? hot(dock_x_, 35 + 50.0 * i, ItemWidth, 50) : hot(0, 35 + 50.0 * i, ItemWidth, 50) && px_ < W - 30) {
                int row = g_save_scroll + i, slot = slot_of(row);
                if (row + 1 < FirstAuto) {
                    game_.engine().set_slot_protected(slot, !game_.engine().slot_protected(slot));
                    game_.play_system_se(1);
                } else {
                    game_.info(game_.program_text("このデータの保護は解除できません"));
                    game_.play_system_se(3);
                }
                return;
            }
        bar_.wheel(dy);
    }

private:
    static int SlideFrames() { return menu_frames(1, 1); } // an item's slide: 32 - [0x632ac8] frames (0x4608e0)

    double bar_counter(int64_t frame) const {
        int64_t open = std::min<int64_t>(BarFrames(), (closing_ < 0 ? frame : closing_) - opened_frame_);
        if (closing_ >= 0) open = std::max<int64_t>(0, open - (frame - closing_));
        return static_cast<double>(open) / BarFrames();
    }

    // An item's x (CSaveMenu 0x460830): item i waits max(1, (32 - [0x632ac8]) × i / 16) frames
    // (0x461070), then slides from the save bar's x (800: the bar is closed in system screens) to
    // 0 over 32 - [0x632ac8] frames (state 3); closing, it slides from 0 back to the bar over the
    // same frames (0x461130, state 6).
    double item_x(int i, int64_t frame) const {
        if (closing_ >= 0) {
            int t = static_cast<int>(std::min<int64_t>(SlideFrames(), frame - closing_));
            return W * t / SlideFrames();
        }
        int wait = std::max(1, (32 - menu_speed()) * i / 16);
        int t = static_cast<int>(std::clamp<int64_t>(frame - opened_frame_ - wait, 0, SlideFrames()));
        return W + (-W * t) / SlideFrames();
    }

    // BALDR SKY's save/load tab rows are pictureless in Button.dat (-1 frames) and use absolute
    // row coordinates: tabbar.spm frame 0 is the 79x25 surface, at (X, Y) for Dive1 rows 92..99.
    // Only jump tabs 0..3 are enabled: AUTO (row 96, gate 0x4351c2) and the three edit controls
    // (rows 97..99) stay gated until their policies are verified.
    static constexpr int BaldrJumpTabs = 4;
    bool baldr_tab_rect(int k, double tab_x, double& bx, double& by, double& bw, double& bh) {
        if (!game_.profile().is_baldr_sky() || k < 0 || k >= BaldrJumpTabs) return false;
        Json d = game_.button_def(36 + k);
        if (d.is_null()) return false;
        double x0, y0, x1, y1;
        if (!game_.spm_rect("tabbar.spm", 0, x0, y0, x1, y1)) return false;
        bx = tab_x + d["X"].as_double() + x0;
        by = d["Y"].as_double() + y0;
        bw = x1 - x0;
        bh = y1 - y0;
        return bw > 0 && bh > 0;
    }

    int tab_at(double x, double y) {
        const GameProfile& p = game_.profile();
        double c = bar_counter(game_.now() * 60 / 1000);
        double tab_x = p.ui_number(42, 30) * c - p.ui_number(42, 30), tab_y = p.tab_bar_y(H);
        if (p.is_baldr_sky()) {
            for (int k = 0; k < BaldrJumpTabs; ++k) {
                double bx, by, bw, bh;
                if (!baldr_tab_rect(k, tab_x, bx, by, bw, bh)) continue;
                if (x >= bx && x < bx + bw && y >= by && y < by + bh) return k;
            }
            return -1;
        }
        if (!game_.button_def(36).is_null()) {
            for (int k = 0; k < 8; ++k) {
                Json d = game_.button_def(36 + k);
                if (!d.is_null() && tabs_[k].hit(game_, tab_x + d["X"].as_double(), tab_y + d["Y"].as_double(), x, y)) return k;
            }
            return -1;
        }
        for (int k = 0; k < 5; ++k) {
            double bx = tab_x + 80.0 * k;
            if (x >= bx && x < bx + 80.0 && y >= tab_y && y < tab_y + 32.0) return k;
        }
        return -1;
    }

    // The tab bar's buttons (the button switch, 0x42aaf1-0x42ac38): rows 36-40 scroll to slot 1,
    // 25, 50, 75 or the first autosave (table 0x57ca08); rows 41-43 switch the move / delete /
    // comment-edit mode ([0x57ee68] = 1 / 2 / 3; again: off) with its prompt line.
    void press_tab(int k) {
        static const int jumps[] = {0, 24, 49, 74, 99};
        if (game_.profile().is_baldr_sky() && k >= BaldrJumpTabs) return;
        if (k < 5) {
            bar_.set(jumps[k]);
            return;
        }
        int mode = k - 4;
        source_ = -1;
        if (mode_ == mode) {
            mode_ = 0;
            game_.info("");
            return;
        }
        mode_ = mode;
        static const char* const prompts[] = {"移動（入れ替え）するデータを選択してください", "削除するデータを選択してください",
                                              "コメントを編集するデータを選択してください"};
        game_.info(game_.program_text(prompts[mode - 1]), true);
    }

    // A right click leaves the mode (0x426250, SystemSE_Cancel), else closes the list.
    void right_click() override {
        if (mode_ != 0) {
            mode_ = 0;
            source_ = -1;
            game_.info("");
            game_.play_system_se(2);
            return;
        }
        close();
    }
    bool pressed(double x, double y) override {
        int64_t frame = game_.now() * 60 / 1000;
        return bar_.press(x, y, std::min(1.0, static_cast<double>(frame - opened_frame_) / BarFrames()));
    }
    void moved(double, double y) override { bar_.drag(y); }
    void released() override { bar_.release(); }

    // 99 slots, then 20 autosaves: the scroll bar is made for 119 rows, 10 shown (0x4396a5); a
    // row of 100 or more is drawn as an autosave (0x460ed5).
    // ZERO EXTREME and Material Brave, 720 high: 12 (System.dat's column 423).
    static int shown_of(const GameProfile& p) { return p.generation == Generation::MajikoiS ? std::clamp(p.number(423, 10), 1, MostShown) : 10; }
    static constexpr int MostShown = 16, FirstAuto = 100;
    const int Shown;
    // 99 slots + 20 autosaves; Parfait 99 + 10 (0x41e320: 0x6d rows).
    static int rows_of(Game& g) { return g.profile().rules.save_list_rows; }
    static int BarFrames() { return menu_frames(8, 16); }
    static int GlowFrames() { return menu_frames(8, 16); } // +0xd5a8 (0x46053c)
    static constexpr int PulseFrames = 64;               // +0xd5c4: mode 4, 64 frames (0x460556)

    struct Glow {
        int on = 0, pulse = 0;
    };

    // The hovered slot's panel (CSaveInfo 0x45f640; vtable 0x554054: update 0x45d8f0, close
    // 0x45dc10 — the same mode-2 fade in and back out as CEventInfo): a help-chip box column 41
    // (340) wide and 110 high (140 with column 40 set), placed by 0x45e3d0 with anchor 7 for items
    // 1-5 (right-aligned with the item, 2 px below it) or 6 for items 6-10 (2 px above), or 2 when
    // docked, kept 8 px inside the screen's height. Inside (0x45fae0, column 40 = 0): the 133 × 100
    // thumbnail (columns 38 / 39) at (6, 5), or NoData (column 228) for an empty slot; the comment
    // (type 0x200 → size group 14, 176 wide) at (150, 21) and the date at (145, 81), or
    // 「<<　ＮＯ　ＤＡＴＡ　>>」 (type 0x20 → group 9) at (145, 50) — when docked, at (145, 13)
    // over the help line (also type 0x20 → group 9, 0x45feca) in colour 10 at (145, 41).
    void draw_panel(DrawList& list, Engine& engine, const GameProfile& p, int64_t) {
        int hover = -1;
        for (int i = 0; i < Shown; ++i)
            if (docked_ ? hot(dock_x_, 35 + 50.0 * i, ItemWidth, 50) : hot(0, 35 + 50.0 * i, ItemWidth, 50) && px_ < W - 30)
                hover = i;
        int hover_slot = hover >= 0 ? slot_of(g_save_scroll + hover) : -1;
        if (hover != panel_item_ || hover_slot != panel_slot_) {
            for (auto& pn : panels_) pn.closing = true;
            panel_item_ = hover;
            panel_slot_ = hover_slot;
            if (hover >= 0) {
                SavePanel pn;
                pn.item = hover;
                pn.slot = hover_slot;
                pn.docked = docked_;
                pn.dock_x = dock_x_;
                pn.fade.start();
                panels_.push_back(pn);
            }
        }
        double w = p.ui_number(41, 340);
        double tw = p.ui_number(38, 133), th = p.ui_number(39, 100);
        bool legacy = !p.is_majikoi_family();
        for (const auto& pn : panels_) {
            bool shown = !pn.closing && pn.fade.done();
            double alpha = shown ? 1.0 : pn.fade.value(0, 256) / 256.0;
            if (alpha <= 0) continue;
            int scale = shown ? 0x100 : pn.fade.value(0x120, 0x100); // 0x45da60
            Json info = engine.save_info(pn.slot);
            std::string caption = !info.is_null() ? info["Caption"].as_string() : "";
            bool has_cap = (p.ui_number(40, 0) != 0) || (p.generation == Generation::Aozora && !caption.empty());
            double h = has_cap ? 140.0 : 110.0; // 0x45f610: 0x6e / 0x8c
            double item_y = 35 + 50.0 * pn.item;
            double left = ItemWidth - w;
            double top = pn.item < 5 ? item_y + 50 + 2 : item_y - 2 - h;
            if (pn.docked) { // anchor 2: left of the item, 2 px off, centred on it
                left = (pn.closing ? pn.dock_x : dock_x_) - 2 - w;
                top = item_y + std::trunc((50 - h) / 2);
            }
            top = std::max(8.0, std::min(top, H - 8 - h));
            draw_info_chip(game_, list, p, static_cast<int>(left + w / 2), static_cast<int>(top + h / 2),
                           static_cast<int>(w), static_cast<int>(h), scale, alpha);

            double thumb_y = top + (has_cap ? 35.0 : 5.0); // 0x45f840: centre - 0x23 / - 0x32
            if (has_cap && !caption.empty()) {
                TextStyle cap_s = group_style(p, 14, ui_colour(p, 8));
                cap_s.max_row_width = w - 16;
                draw_text(list, caption, cap_s, left + 8, top + 4 + Game::GlyphTop, alpha);
            }

            std::string thumb = game_.thumbnail_path(pn.slot);
            std::error_code ec;
            if (legacy) {
                uint32_t bdr = (static_cast<uint32_t>(alpha * 220) << 24) | 0x203858u;
                game_.fill(list, left + 5, thumb_y - 1, tw + 2, th + 2, bdr);
            }
            if (!info.is_null() && std::filesystem::exists(std::filesystem::u8path(thumb), ec))
                game_.draw_texture(list, {"", thumb + "|" + std::to_string(thumb_version_), false, {}}, left + 6, thumb_y,
                                   tw, th, alpha);
            else
                game_.draw_frame(list, game_.interface_frame(p.ui_number(228, 67)), left + 6, thumb_y, alpha);

            // The texts are drawn on a picture of the panel's size (0x45fba5), from x 145 on. The English game's panel is
            // 145 wide (column 41): only the thumbnail shows.
            if (w <= 145) continue;

            if (info.is_null()) {
                TextStyle s = group_style(p, 9, ui_colour(p, 9));
                // In play the text moves up to (145, 13) over the bar's help (type 0x20 = group 9) in colour 10 at (145, 41).
                draw_text(list, "<<　ＮＯ　ＤＡＴＡ　>>", s, left + 145, top + (pn.docked ? 13 : 50) + Game::GlyphTop, alpha);
                if (pn.docked) {
                    TextStyle help = group_style(p, 9, ui_colour(p, 10));
                    help.max_row_width = w - 145;
                    // the exe's string (file offset 0x1529a0): "@c※左クリックでセーブ@n　右クリックでロード@n　　ホイールでデータ保護"
                    draw_text(list, utf8_to_utf32("※左クリックでセーブ\n　右クリックでロード\n　　ホイールでデータ保護"), {},
                              help, left + 145, top + 41 + Game::GlyphTop, 1 << 30, alpha);
                }
                continue;
            }
            uint32_t cc = game_.char_font_colour(info["FontColor"].as_int(-1), ui_colour(p, 7)); // 0x46002f
            TextStyle comment = group_style(p, 14, cc);
            comment.max_row_width = p.ui_number(480, 16) * p.ui_number(229, 44) / 4;
            double comment_y = top + (has_cap ? 32.0 : 18.0);
            double date_y = top + (has_cap ? 105.0 : 81.0);
            size_t c_first = list.items.size();
            draw_text(list, info["Summary"].as_string(), comment, left + 148, comment_y + Game::GlyphTop, alpha);
            for (size_t ci = c_first; ci < list.items.size(); ++ci) {
                list.items[ci].clip_x = static_cast<float>(left + 144);
                list.items[ci].clip_y = static_cast<float>(comment_y - 2);
                list.items[ci].clip_w = static_cast<float>(w - 150);
                list.items[ci].clip_h = static_cast<float>(std::max(1.0, date_y - comment_y - 2));
            }
            TextStyle date = group_style(p, 14, ui_colour(p, 8));
            draw_text(list, format_time(info["Time"].as_string()), date, left + 145, date_y + Game::GlyphTop, alpha);
        }
    }

    // The slot a row shows: rows 0-98 are slots 1-99, rows 99-118 the autosaves (slots 100-119 here).
    static int slot_of(int row) { return row + 1; }

    // The last slot saved ([0x632844]): here the one with the newest time.
    int newest_slot() {
        int best = -1;
        std::string best_time;
        for (int row = 0; row < rows_of(game_); ++row) {
            Json info = game_.engine().save_info(slot_of(row));
            if (info.is_null()) continue;
            std::string t = info["Time"].as_string();
            if (best < 0 || t > best_time) best = slot_of(row), best_time = t;
        }
        return best;
    }

    // Once a frame (0x460b7e): the glow counter up while the item is under the pointer, else
    // down; the pulse counter always moves on, wrapping at 64 (0x41def3).
    void step(int64_t frame) {
        if (frame_ < 0) frame_ = frame;
        for (; frame_ < frame; ++frame_) {
            new_fade_.step();
            for (auto& t : tabs_) t.step();
            for (auto& pn : panels_) pn.closing ? pn.fade.back() : pn.fade.step();
            panels_.erase(std::remove_if(panels_.begin(), panels_.end(),
                                         [](const SavePanel& pn) { return pn.closing && pn.fade.at_start(); }),
                          panels_.end());
            for (int i = 0; i < Shown; ++i) {
                bool on = docked_ ? hot(dock_x_, 35 + 50.0 * i, ItemWidth, 50)
                                  : hot(0, 35 + 50.0 * i, ItemWidth, 50) && px_ < W - 30;
                glow_[i].on = std::clamp(glow_[i].on + (on ? 1 : -1), 0, GlowFrames());
                glow_[i].pulse = (glow_[i].pulse + 1) % PulseFrames;
            }
        }
    }

    // The glow's colour (0x460bb0): the pulse between 0 and the glow counter's value, times
    // columns 361-363 / 255 per channel.
    uint32_t glow_color(int i, const GameProfile& p) const {
        return glow_colour(p, 256 * glow_[i].on / GlowFrames(), glow_[i].pulse);
    }

    // A text type's size group (window-type table 0x57d288, field 2): 0x20 → 9, 0x80 → 12,
    // 0x100 → 13; group g is columns 424 + 4g (width) and 425 + 4g (height).
    static TextStyle group_style(const GameProfile& p, int group, uint32_t rgb) {
        TextStyle s;
        if (!p.is_majikoi_family()) {
            // Aozora System.dat (+0x578 + 16*g) / Parfait authentic save-list font groups.
            switch (group) {
            case 9:  s.char_width = 14; s.font_size = 17; s.row_pitch = 21; break; // NO DATA
            case 12: s.char_width = 22; s.font_size = 28; s.row_pitch = 28; break; // row comment
            case 13: s.char_width = 18; s.font_size = 24; s.row_pitch = 24; break; // row date
            case 14: s.char_width = 16; s.font_size = 21; s.row_pitch = 25; break; // SaveInfo popup
            default: s.char_width = 22; s.font_size = 30; s.row_pitch = 30; break;
            }
            s.max_row_width = W;
            s.top = s.bottom = 0xFF000000u | rgb;
            s.gradient = false;
            s.outline = 1.5;
            s.outline_color = 0xFF182840u;
            return s;
        }
        s.char_width = p.ui_number(424 + 4 * group, 22);
        s.font_size = p.ui_number(425 + 4 * group, 30);
        s.row_pitch = s.font_size + p.ui_number(427 + 4 * group, 0);
        s.max_row_width = W;
        s.top = s.bottom = 0xFF000000u | rgb;
        s.gradient = false;
        s.outline = 0;
        return s;
    }

    // A number from one digit set (columns `first` + 0-9): one digit at x + 15, two at x + 10
    // and x + 19 (0x460dc6). Drawn plain, then again added in the glow's colour.
    void draw_number(DrawList& list, const GameProfile& p, int first, int n, double y, uint32_t glow) {
        auto digit = [&](int d, double x) {
            int fallback = (first == 215 ? 54 : 44) + d;
            int f = game_.interface_frame(p.ui_number(first + d, fallback));
            game_.draw_frame(list, f, x, y);
            game_.draw_frame_blit(list, f, x, y, 0x2000, glow);
        };
        if (n < 10) {
            digit(n, 15);
        } else {
            digit(n / 10, 10);
            digit(n % 10, 19);
        }
    }

    void draw_item(DrawList& list, Engine& engine, const GameProfile& p, int i, int64_t) {
        int row = g_save_scroll + i, slot = slot_of(row);
        double y = 35 + 50.0 * i;
        Json info = engine.save_info(slot);
        bool saved = !info.is_null();
        uint32_t glow = glow_color(i, p);

        // Box (0x460d16): column 203, or 204 for a protected slot (770 × 50), then added in the
        // glow's colour.
        bool prot = engine.slot_protected(slot);
        int box = game_.interface_frame(p.ui_number(prot ? 204 : 203, prot ? 43 : 42));
        game_.draw_frame(list, box, 0, y);
        game_.draw_frame_blit(list, box, 0, y, 0x2000, glow);

        // The item's picture (0x4611a0): its texts centred in the box's height.
        double box_h = 50;
        if (!saved) {
            // 「<<　ＮＯ　ＤＡＴＡ　>>」, size group 9, centred between x 30 and 770.
            const std::string no_data = game_.program_text("<<　ＮＯ　ＤＡＴＡ　>>");
            TextStyle s = group_style(p, 9, ui_colour(p, 9));
            int bytes = 0; // its cp932 length: 1 byte for ASCII and half-width kana, 2 for the rest
            for (char32_t ch : utf8_to_utf32(no_data)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
            double x = (W - 2 * p.ui_number(42, 30) - bytes * s.char_width / 2) / 2 + p.ui_number(42, 30);
            draw_text(list, no_data, s, std::floor(x), y + std::floor((box_h - s.font_size) / 2) + Game::GlyphTop);
        } else {
            // The comment at column 231 (group 12, slot's FontColor or colour 7, 0x46152f), the date at column 232 (group 13).
            int date_x = p.ui_number(232, 560);
            if (int x = p.ui_number(231, 64); x >= 0) {
                uint32_t cc = game_.char_font_colour(info["FontColor"].as_int(-1), ui_colour(p, 7));
                TextStyle s = group_style(p, 12, cc);
                size_t c_first = list.items.size();
                draw_text(list, info["Summary"].as_string(), s, x, y + std::floor((box_h - s.font_size) / 2) + Game::GlyphTop);
                if (date_x > x + 8) {
                    for (size_t ci = c_first; ci < list.items.size(); ++ci) {
                        list.items[ci].clip_x = static_cast<float>(x - 2);
                        list.items[ci].clip_y = static_cast<float>(y);
                        list.items[ci].clip_w = static_cast<float>(date_x - x - 6);
                        list.items[ci].clip_h = static_cast<float>(box_h);
                    }
                }
            }
            if (date_x >= 0) {
                TextStyle s = group_style(p, 13, ui_colour(p, 8));
                draw_text(list, format_time(info["Time"].as_string()), s, date_x,
                          y + std::floor((box_h - s.font_size) / 2) + Game::GlyphTop);
            }
        }

        // The number: slots 1-99 from columns 205-214 at y + 25; autosaves the AUTO label (column
        // 225) at (15, y + 19) and their number from columns 215-224 at y + 33.
        int n = row + 1;
        if (n < FirstAuto) {
            draw_number(list, p, 205, n, y + 25, glow);
        } else {
            int f = game_.interface_frame(p.ui_number(225, 64));
            game_.draw_frame(list, f, 15, y + 19);
            game_.draw_frame_blit(list, f, 15, y + 19, 0x2000, glow);
            draw_number(list, p, 215, n - (FirstAuto - 1), y + 33, glow);
        }

        // NEW on the last saved slot (CNewIcon 0x45f3c0): column 227, bobbing between -4 and 4 over
        // 48 frames (counter +0x100, mode 4), fading in by the mode-2 steps. On Aozora/Parfait the
        // speech-bubble badge sits at the row's top-left corner (15, y + 2) so the row number stays clear.
        if (slot == newest_) {
            int bob = counter_cos(static_cast<int>(frame_ % 48), 48, -4, 4);
            double ny = (!p.is_majikoi_family() && !docked_) ? (y + 2 + bob) : (y + 25 + bob);
            game_.draw_frame(list, game_.interface_frame(p.ui_number(227, 66)), 15, ny,
                             std::min(1.0, new_fade_.t / static_cast<double>(new_fade_.total)));
        }

        bool enabled = save_ ? row + 1 < FirstAuto : true; // an empty slot answers with a line
        if (mode_ != 0) enabled = true;
        hits_.push_back({0, y, ItemWidth, 50, [this, slot] { click_item(slot); }, "", enabled});
    }

    // A Button.dat row on a bar at (bx, by): column 3's frame (column 4's for the move / delete /
    // edit switches, which show it while off).
    void bar_button(DrawList& list, int row, double bx, double by, double opacity, std::function<void()> click,
                    bool off_frame = false) {
        Json b = game_.button_def(row);
        if (b.is_null()) return;
        int frame = off_frame && b["Off"].as_int() >= 0 ? b["Off"].as_int() : b["On"].as_int();
        double x = bx + b["X"].as_int(), y = by + b["Y"].as_int();
        game_.draw_frame(list, frame, x, y, opacity);
        double w = 0, h = 0;
        for (const auto& piece : game_.frame_pieces(frame)) {
            w = std::max(w, piece.dx + piece.dw);
            h = std::max(h, piece.dy + piece.dh);
        }
        hits_.push_back({x, y, w, h, std::move(click), b["Help"].as_string(), click != nullptr});
    }

    static std::string format_time(const std::string& iso) {
        // "2026-11-30T18:13:41…" → "2026/11/30 18:13:41" ("%d/%02d/%02d %02d:%02d:%02d", 0x461694)
        if (iso.size() < 19) return iso;
        std::string s = iso.substr(0, 19);
        s[4] = '/';
        s[7] = '/';
        s[10] = ' ';
        return s;
    }

    // A click on an item (0x42b801): saving asks confirmation 0 for any slot, then saves, plays
    // SystemSE_Save and says "%d番にセーブしました" (0x426b29); loading a saved slot asks
    // confirmation 1 and loads (0x426c08), an empty one only says "%d番にはセーブされていません"
    // ("AUTO %d番…" for an autosave row, 0x42b93b).
    // An item in the move / delete mode (0x42b132-0x42b7bb): move takes the slot to move, then the
    // slot to swap it with, and asks confirmation 2 (both changing places, NEW following the save,
    // SystemSE_Save, 0x426c43); delete asks confirmation 3 for a saved slot (0x426d11); comment
    // editing (mode 3) opens a text box over the item (CSaveEditBox, Game::edit_text).
    void click_item(int slot) {
        Game& game = game_;
        // A protected slot (0x42b10d): the move / delete / comment modes refuse it (SE 3); saving
        // says so (choose).
        if (mode_ != 0 && game.engine().slot_protected(slot)) {
            game.play_system_se(3);
            return;
        }
        if (mode_ == 0) {
            choose(slot);
        } else if (mode_ == 1) {
            if (source_ < 0) {
                source_ = slot;
                game.info(game.program_text("移動（入れ替え）先のデータを選択してください"), true);
            } else if (slot != source_) {
                int from = source_;
                auto again = [this] {
                    source_ = -1;
                    game_.info(game_.program_text("移動（入れ替え）するデータを選択してください"), true);
                };
                game.confirm(2, [this, from, slot, again] {
                    game_.swap_slots(from, slot);
                    if (newest_ == from) newest_ = slot;
                    else if (newest_ == slot) newest_ = from;
                    ++thumb_version_;
                    game_.play_system_se(5);
                    again();
                }, again);
            }
        } else if (mode_ == 3) {
            // A saved slot's comment in a text box (CSaveEditBox 0x461960-0x461a70): at
            // (item.x + col231 - 2, item.y + (50 - col473)/2 - 2), width ((col472 + col474) * col229)/2 + 4,
            // height col473 + 4; text cut to column 229's bytes (cp932) when stored.
            Json info = game.engine().save_info(slot);
            if (info.is_null()) return;
            const GameProfile& p = game.profile();
            int cw = p.ui_number(472, 22), ch = p.ui_number(473, 30), sp = p.ui_number(474, 0), max_bytes = p.ui_number(229, 44);
            double x = p.ui_number(231, 64) - 2;
            double y = 35 + 50.0 * (slot - 1 - g_save_scroll) + (50 - ch) / 2 - 2;
            double w = ((cw + sp) * max_bytes) / 2 + 4, h = ch + 4;
            game.edit_text(x, y, w, h, info["Summary"].as_string(), max_bytes,
                           [this, slot, max_bytes](bool ok, const std::string& text) {
                               if (!ok) return;
                               std::string cut;
                               int bytes = 0;
                               for (char32_t ch : utf8_to_utf32(text)) {
                                   bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
                                   if (bytes > max_bytes) break;
                                   cut += utf32_to_utf8(std::u32string(1, ch));
                               }
                               game_.engine().set_save_comment(slot, cut);
                           });
        } else if (mode_ == 2) {
            if (game.engine().save_info(slot).is_null()) return;
            game.confirm(3, [this, slot] {
                game_.delete_slot(slot);
                if (newest_ == slot) newest_ = -1;
                ++thumb_version_;
                game_.play_system_se(5);
            });
        }
    }

    // A right click on a docked item (0x4290ac → 0x42c7b0): empty slot says so with SE 3; saved
    // slot opens load confirmation 1 with SE 1.
    void load_docked(int slot) {
        Game& game = game_;
        int row = slot - 1;
        if (game.engine().save_info(slot).is_null()) {
            game.info(row + 1 < FirstAuto ? game.program_text("%d番にはセーブされていません", row + 1)
                                            : game.program_text("AUTO %d番にはセーブされていません", row + 1 - (FirstAuto - 1)));
            game.play_system_se(3);
            return;
        }
        game.play_system_se(1);
        game.confirm(1, [&game, slot] { game.load_slot(slot); }, nullptr, !docked_);
    }

    void choose(int slot) {
        Game& game = game_;
        int row = slot - 1;
        if (save_ && game.engine().slot_protected(slot)) { // 0x42b874 / 0x42ba43
            game.info(game.program_text("このデータは保護されています"), false, true);
            return;
        }
        if (save_) {
            game.confirm(0, [this, slot] {
                game_.save_slot(slot);
                newest_ = slot;
                ++thumb_version_;
                game_.play_system_se(5);
                game_.info(game_.program_text("%d番にセーブしました", slot));
            }, nullptr, !docked_);
            return;
        }
        if (game.engine().save_info(slot).is_null()) {
            game.info(row + 1 < FirstAuto ? game.program_text("%d番にはセーブされていません", row + 1)
                                            : game.program_text("AUTO %d番にはセーブされていません", row + 1 - (FirstAuto - 1)));
            return;
        }
        game.confirm(1, [this, &game, slot] {
            on_close = nullptr;  // the caller is not resumed after a load
            game.close_screen(); // destroys this screen; loading replaces the script position
            game.load_slot(slot);
        }, nullptr, !docked_);
    }

    static constexpr double ItemWidth = 770;
    bool docked_ = false; // the save bar in play (draw_docked)
    double dock_x_ = W;
    bool save_;
    int64_t opened_frame_, frame_ = -1;
    ScrollBar bar_;
    int newest_ = -1;
    Glow glow_[MostShown];
    int thumb_version_ = 0;     // bumped on each save, so the thumbnail is read again
    struct SavePanel {
        int item = -1, slot = -1;
        bool docked = false, closing = false;
        double dock_x = W;
        Mode2Counter fade;
    };
    std::vector<SavePanel> panels_;
    int panel_item_ = -1;       // the item the active panel is for
    int panel_slot_ = -1;
    int64_t closing_ = -1;      // the frame the list began to close on
    ExeButton tabs_[8];         // the tab bar's CButtons, Button.dat rows 36-43
    int system_hover_ = -1;     // Aozora / Parfait bottom-right SystemBar hover index
    int mode_ = 0;              // [0x57ee68]: 1 move, 2 delete, 3 edit a comment
    int source_ = -1;           // [0x57ee64]: the slot to move
    Mode2Counter new_fade_;     // the NEW icon's fade-in
};

} // namespace

std::unique_ptr<GameScreen> make_majikoi_save_screen(Game& game, bool save) {
    return std::make_unique<SaveScreen>(game, save);
}

} // namespace nexas
