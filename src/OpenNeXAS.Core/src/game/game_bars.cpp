#include "game/game_internal.h"
#include "baldr_mode_bar.h"
#include <algorithm>
#include <array>
#include <cstdio>

namespace nexas {

// --- Bars ---

namespace {

// BALDR SKY Steam's control bar uses ControlBar.spm instead of the empty
// Interface.spm animations in Button.dat columns 3-5.  CControlBarButton ctor
// 0x4397d0 loads ControlBar.spm (0x439a04) and reads the 11 records at
// 0x7534b8: layout kind, base frame (29/39/79 x 29), overlay frame, icon frame
// (pin toggles 5/6 at 0x439323), bottom highlight frame 17.
struct BaldrControlButton {
    double x;
    int width;
    int base_frame;
    int overlay_frame;
    int icon_frame;
};

constexpr std::array<BaldrControlButton, 11> kBaldrControlButtons{{
    {25, 29, 0, 3, 5}, {55, 39, 1, 4, 7}, {95, 39, 1, 4, 8}, {135, 39, 1, 4, 9},
    {175, 39, 1, 4, 10}, {215, 39, 1, 4, 11}, {255, 39, 1, 4, 12}, {295, 39, 1, 4, 13},
    {335, 79, 2, 4, 14}, {415, 79, 2, 4, 15}, {495, 79, 2, 4, 16},
}};
constexpr double kBaldrControlBarHeight = 29.0;

bool baldr_control_bar(const Game& game, const std::vector<Game::BarButton>& buttons) {
    return game.profile().is_baldr_sky() && &buttons == &Game::control_buttons();
}

void draw_control_frame_scaled(Game& game, DrawList& list, int frame, double x, double y, double width,
                               double opacity) {
    constexpr double source_width = 79.0; // ControlBar.spm frame 17 (79x5 bottom highlight)
    for (const auto& p : game.spm_pieces("ControlBar.spm", frame)) {
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = game.texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
        item.sx = static_cast<float>(p.sx);
        item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw);
        item.sh = static_cast<float>(p.sh);
        const double sx = width / source_width;
        item.x = static_cast<float>(x + p.dx * sx);
        item.y = static_cast<float>(y + p.dy);
        item.w = static_cast<float>(p.dw * sx);
        item.h = static_cast<float>(p.dh);
        item.opacity = static_cast<float>(opacity * std::clamp(p.alpha, 0, 256) / 256.0);
        if (p.blit != 0 && p.blit != 0x80) item.aux = p.blit;
    }
}

// BALDR SKY's ControlBar.spm pin icon switches frame 6 (unpinned) / 5 (pinned)
// at 0x439323; frame 6's part carries flag 0x20000000 (FlipY).  draw_spm drops
// part flip bits, so apply the flip through the texture effect and mirrored
// source rect locally for this BALDR-only icon.
void draw_baldr_control_pin_icon(Game& game, DrawList& list, int frame, double x, double y, double opacity) {
    bool flip_x = false, flip_y = false;
    if (const SpmFile* spm = game.engine().load_spm("ControlBar.spm");
        spm && frame >= 0 && frame < static_cast<int>(spm->frames.size())) {
        for (const auto& part : spm->frames[frame].parts) {
            if (part.flag & 0x10000000) flip_x = true;
            if (part.flag & 0x20000000) flip_y = true;
        }
    }
    for (const auto& p : game.spm_pieces("ControlBar.spm", frame)) {
        ImageEffect effect = p.effect;
        if (flip_x) effect.flags |= ImageEffect::FlipXFlag;
        if (flip_y) effect.flags |= ImageEffect::FlipYFlag;
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = game.texture({p.ref.archive, p.ref.file, p.keyed, effect, p.mask.archive, p.mask.file});
        int img_w = 0, img_h = 0;
        if ((flip_x || flip_y) && game.engine().size_of(p.ref, img_w, img_h)) {
            item.sx = static_cast<float>(flip_x ? img_w - (p.sx + p.sw) : p.sx);
            item.sy = static_cast<float>(flip_y ? img_h - (p.sy + p.sh) : p.sy);
        } else {
            item.sx = static_cast<float>(p.sx);
            item.sy = static_cast<float>(p.sy);
        }
        item.sw = static_cast<float>(p.sw);
        item.sh = static_cast<float>(p.sh);
        item.x = static_cast<float>(x + p.dx);
        item.y = static_cast<float>(y + p.dy);
        item.w = static_cast<float>(p.dw);
        item.h = static_cast<float>(p.dh);
        item.opacity = static_cast<float>(opacity);
        if (p.blit != 0 && p.blit != 0x80) item.aux = p.blit;
    }
}

} // namespace

ExeButton& Game::bar_exe_button(int row) {
    auto it = bar_exe_buttons_.find(row);
    if (it == bar_exe_buttons_.end()) it = bar_exe_buttons_.emplace(row, ExeButton::of(button_def(row))).first;
    return it->second;
}

// The pointer entering a button plays SystemSE_Cursor (CButton, docs "Buttons").
void Game::hover_bar_buttons(const std::vector<BarButton>& buttons, int hover) {
    if (!profile().is_majikoi_family()) return;
    for (size_t i = 0; i < buttons.size(); ++i) {
        ExeButton& b = bar_exe_button(buttons[i].help_row);
        bool on = static_cast<int>(i) == hover;
        if (on && !b.hovered) play_system_se(0);
        b.hovered = on;
    }
}

int Game::bar_button_at(double px, double py, double bar_x, const std::vector<BarButton>& buttons) {
    if (baldr_control_bar(*this, buttons)) {
        // CControlBarButton::Hit (0x439470) tests the base frame's 29/39/79 x 29
        // rectangle at the bar top (600 - 29 = 571), not the empty Interface frames.
        const double top = ScreenHeight - kBaldrControlBarHeight;
        if (py < top || py >= ScreenHeight) return -1;
        for (size_t i = 0; i < buttons.size() && i < kBaldrControlButtons.size(); ++i) {
            const auto& b = kBaldrControlButtons[i];
            const double bx = bar_x + b.x;
            if (px >= bx && px < bx + b.width) return static_cast<int>(i);
        }
        return -1;
    }
    if (profile().is_majikoi_family()) {
        // Inside the button's picture at its Button.dat place (ExeButton::hit).
        for (size_t i = 0; i < buttons.size(); ++i) {
            Json d = button_def(buttons[i].help_row);
            if (!d.is_null() && bar_exe_button(buttons[i].help_row).hit(*this, bar_x + d["X"].as_double(), bar_y() + d["Y"].as_double(), px, py))
                return static_cast<int>(i);
        }
        return -1;
    }
    if (py < bar_y() || py >= ScreenHeight) return -1;
    double x = px - bar_x;
    for (size_t i = 0; i < buttons.size(); ++i)
        if (x >= buttons[i].x && x < buttons[i].x + buttons[i].width) return static_cast<int>(i);
    return -1;
}

static const char* bar_short_label(Game::BarAction action) {
    switch (action) {
    case Game::BarAction::Pin: return "固";
    case Game::BarAction::HideWindow: return "消";
    case Game::BarAction::Voice: return "声";
    case Game::BarAction::PrevChoice: return "前";
    case Game::BarAction::Backlog: return "履歴";
    case Game::BarAction::Auto: return "自動";
    case Game::BarAction::Skip: return "早送";
    case Game::BarAction::NextChoice: return "次";
    case Game::BarAction::Save: return "保存";
    case Game::BarAction::Load: return "読込";
    case Game::BarAction::Event: return "EVENT";
    case Game::BarAction::Config: return "設定";
    case Game::BarAction::Title: return "題";
    case Game::BarAction::Exit: return "終了";
    case Game::BarAction::CloseMenu: return "閉";
    }
    return "";
}

void Game::draw_bar(DrawList& list, double x, int background, const std::vector<BarButton>& buttons, int hover,
                    double c) {
    if (!profile().is_majikoi_family() && (background == 52 || background == 54)) {
        aozora_draw_bar(*this, list, background == 52 ? 0 : 1, c, bar_pinned_, 0);
        return;
    }
    if (baldr_control_bar(*this, buttons)) {
        const double y = ScreenHeight - kBaldrControlBarHeight * c;
        for (size_t i = 0; i < buttons.size() && i < kBaldrControlButtons.size(); ++i) {
            const auto& b = kBaldrControlButtons[i];
            const double bx = x + b.x;
            draw_spm(list, "ControlBar.spm", b.base_frame, bx, y, c);
            const int icon = i == 0 ? (bar_pinned_ ? 5 : 6) : b.icon_frame;
            if (i == 0)
                draw_baldr_control_pin_icon(*this, list, icon, bx, y, c);
            else
                draw_spm(list, "ControlBar.spm", icon, bx, y, c);
            if (static_cast<int>(i) == hover && c >= 1) {
                const double hot = bar_exe_button(buttons[i].help_row).hover_value() / 256.0;
                if (hot > 0) {
                    draw_spm(list, "ControlBar.spm", b.overlay_frame, bx, y, c * hot);
                    draw_control_frame_scaled(*this, list, 17, bx, y, b.width, c * hot);
                }
            }
        }
        return;
    }
    double bh = bar_height();
    double y = ScreenHeight - bh * c;
    bool legacy = !profile().is_majikoi_family();
    bool is_parfait = profile().generation == Generation::Parfait;
    bool legacy_sysbar = legacy && background == 54;
    bool legacy_ctrlbar = legacy && background == 52;
    bool has_sysbar_btn = legacy_sysbar && engine_.load_spm("SystemBarButton.ani") != nullptr;
    const SpmFile* ctrl_spm = legacy_ctrlbar ? engine_.load_spm("ControlBarButton.ani") : nullptr;
    bool has_aoz_ctrl_btn = ctrl_spm && ctrl_spm->frames.size() >= 12;
    bool has_parfait_ctrl_mask = is_parfait && legacy_ctrlbar && ctrl_spm && ctrl_spm->frames.size() >= 3;
    int bg_frame = background;
    if (legacy) {
        if (background == 54) {
            bg_frame = virtual_frame_for("SystemBar.png", -1);
            if (bg_frame < 0) bg_frame = virtual_frame_for("SystemBar.bmp", -1, "SystemBar-msk.fil");
        } else if (background == 52) {
            bg_frame = virtual_frame_for("ControlBar.png", -1);
            if (bg_frame < 0) bg_frame = virtual_frame_for("ControlBar.bmp", -1, "ControlBar-msk.fil");
        } else {
            bg_frame = interface_frame(background);
        }
    }
    if (bg_frame >= 0 && !frame_pieces(bg_frame).empty()) {
        double bx = (legacy_sysbar && is_parfait) ? x + 15.0 : x;
        draw_frame(list, bg_frame, bx, y, c);
    } else if (legacy) {
        double total_w = 0;
        for (const auto& b : buttons) total_w = std::max(total_w, b.x + b.width);
        uint32_t bg_col = is_parfait ? 0x0A3214u : 0x0E2240u;
        fill(list, x, y, total_w + 4, bh, (static_cast<uint32_t>(c * 215) << 24) | bg_col);
    }
    for (size_t i = 0; i < buttons.size(); ++i) {
        int frame = buttons[i].frame;
        if (!is_parfait && legacy && buttons[i].action == BarAction::Pin && bar_pinned_) ++frame;
        bool hot = static_cast<int>(i) == hover && c >= 1;
        if (!legacy) {
            // CButton draw (ExeButton): its picture, the pin's `on` while pinned, and the hover
            // picture or glow once the bar is fully in.
            Json d = button_def(buttons[i].help_row);
            if (!d.is_null())
                bar_exe_button(buttons[i].help_row)
                    .draw(*this, list, x + d["X"].as_double(), y + d["Y"].as_double(),
                          buttons[i].action != BarAction::Pin || bar_pinned_, static_cast<int>(256 * c));
        } else if (has_sysbar_btn) {
            // Aozora SystemBarButton.ani: frames 0=TITLE, 1=EXIT, 2=BACK (80x30 each)
            draw_spm(list, "SystemBarButton.ani", static_cast<int>(i), x + buttons[i].x, y, c);
            if (hot) draw_spm(list, "SystemBarButton.ani", static_cast<int>(i), x + buttons[i].x, y, c, 0x2000, 0xC08000u);
        } else if (has_aoz_ctrl_btn) {
            // Aozora ControlBarButton.ani: 0=PinOff, 1=PinOn, 2..11=Hide..Config
            int fi = (i == 0) ? (bar_pinned_ ? 1 : 0) : static_cast<int>(i + 1);
            draw_spm(list, "ControlBarButton.ani", fi, x + buttons[i].x, y, c);
            if (hot) draw_spm(list, "ControlBarButton.ani", fi, x + buttons[i].x, y, c, 0x2000, 0xC08000u);
        } else if (is_parfait && bg_frame >= 0 && !frame_pieces(bg_frame).empty()) {
            // Parfait ControlBar.bmp & SystemBar.bmp already have ornate buttons baked in; only draw shaped hover/pin glow.
            bool pinned_glow = buttons[i].action == BarAction::Pin && bar_pinned_;
            if (hot || pinned_glow) {
                uint32_t col = pinned_glow ? 0x604800u : 0x504000u;
                if (has_parfait_ctrl_mask) {
                    draw_spm(list, "ControlBarButton.ani", frame, x + buttons[i].x, y, c, 0x2000, col);
                } else if (engine_.load_spm("ControlBarButton.ani")) {
                    draw_spm(list, "ControlBarButton.ani", 2, x + buttons[i].x, y, c, 0x2000, col);
                } else {
                    fill(list, x + buttons[i].x + 2, y + 3, buttons[i].width - 4, bh - 6, 0x40FFE880u);
                }
            }
        } else {
            uint32_t pill = is_parfait
                ? (hot ? 0xD0206E30u : 0x980A2E14u)
                : (hot ? 0xD0205898u : 0x980E2240u);
            if (buttons[i].action == BarAction::Pin && bar_pinned_) pill = 0xD0B8860Bu;
            fill(list, x + buttons[i].x + 1, y + 2, buttons[i].width - 2, bh - 4,
                 (static_cast<uint32_t>(((pill >> 24) & 0xff) * c) << 24) | (pill & 0xFFFFFFu));
            TextStyle ts;
            ts.font_size = 13;
            ts.char_width = 12;
            ts.row_pitch = 16;
            ts.max_row_width = buttons[i].width;
            ts.outline = 1.0;
            ts.gradient = false;
            ts.top = ts.bottom = hot ? 0xFFFFFFB0u : 0xFFF0F8F0u;
            const char* lbl = bar_short_label(buttons[i].action);
            double tw = text_width(utf8_to_utf32(lbl), ts);
            draw_text(list, lbl, ts, x + buttons[i].x + (buttons[i].width - tw) * 0.5, y + 7, c);
        }
    }
}

// Shows the control bar while the pointer is over the message window (or when pinned).
void Game::update_control_bar(double x, double y) {
    // マジこい！ (CControlBar 0x481f40), Aozora (0x409b50) and Parfait (0x4035b5):
    // pointer in the strip x >= bar x, 600 - bar height <= y < 600. Aozora does not require window_visible.
    bool ao = profile().generation == Generation::Aozora;
    const double bar_h = profile().is_baldr_sky() ? kBaldrControlBarHeight : bar_height();
    bool over = x >= control_bar_x() && y >= ScreenHeight - bar_h && y < ScreenHeight;
    bool win_ok = ao || engine_.scene().window_visible;
    bool show = win_ok && !window_hidden_ && !auto_ && !skip_ && !system_bar_ && (over || bar_pinned_ || touch_menu_) && in_story();
    if (!show) touch_menu_ = false;
    const auto& btns = active_control_buttons();
    int prev = bar_hover_;
    bar_hover_ = show ? bar_button_at(x, y, control_bar_x(), btns) : -1;
    if (!profile().is_majikoi_family() && bar_hover_ >= 0 && bar_hover_ != prev)
        play_system_se(0); // Aozora 0x412520 / Parfait 0x4124b0: SystemSE 0 on bar hover
    hover_bar_buttons(btns, bar_hover_);
    control_bar_ = show;
    if (!system_bar_) {
        std::string help;
        if (bar_hover_ >= 0) {
            bool legacy = !profile().is_majikoi_family();
            help = legacy ? aozora_button_help(*this, bar_hover_ + 1)
                          : button_def(btns[bar_hover_].help_row)["Help"].as_string();
            if (ao) {
                double cx = control_bar_x() + btns[bar_hover_].x + btns[bar_hover_].width * 0.5;
                show_help(help, cx, 552.0, true); // Aozora 0x412520: ControlBar chip anchored at y=0x228
                return;
            }
        }
        show_help(help, x, y);
    }
}

// --- The save bar in play (CSaveBar 0x482450, draw 0x482760; docs/engine-notes.md "Save list") ---

bool Game::save_bar_allowed() const {
    if (engine_.is_open() && profile().generation == Generation::Aozora) {
        if (playing_extra_ || !can_save() || window_hidden_ || skip_) return false; // Aozora 0x426d20
        auto it = settings_.options.find(0x10848); // Aozora 0x426d20 (DAT_00a86848): Quick Save bar ON/OFF
        if (it != settings_.options.end() && it->second == 0) return false;
    } else if (engine_.is_open() && profile().generation == Generation::Parfait) {
        if (playing_extra_) return false;
        auto it = settings_.options.find(0x40000 + 0xa684); // Parfait 0x407810 (DAT_00e9a684): Quick Save bar ON/OFF
        if (it != settings_.options.end() && it->second == 0) return false;
    } else if (engine_.is_open() && profile().is_majikoi_family()) {
        // Majikoi 0x4827eb ([0x6328d8]), Majikoi S 0x5249df / 0x567cb7 ([0x82a0d8]), Majikoi A-1 0x475590 ([0x67c518]).
        if (settings_.option(Settings::QuickSaveBarRow) != 0) return false;
    }
    return in_story() && !screen_ && !backlog_open_ && !confirm_ && !editing();
}

double Game::save_bar_x() const {
    return ScreenWidth - profile().ui_number(42, 30) * static_cast<double>(save_bar_slide_) / SaveBarFrames();
}

// Animation column 188 at (800 - 30 × c, 0), alpha c; the save list's items docked at its x; its
// buttons: Button.dat 14 up, 25 down, 26 pin (its `on` picture while pinned).
void Game::draw_save_bar(DrawList& list) {
    if (!profile().is_majikoi_family()) { // the bar, its buttons and items: game_ui_aozora.cpp (Aozora, Parfait)
        if (screen_) return; // an open save list draws the bar itself
        if (!save_dock_) save_dock_ = make_save_dock(*this);
        save_dock_->draw_docked(list, save_bar_x(), static_cast<double>(save_bar_slide_) / SaveBarFrames());
        return;
    }
    static const int rows[3] = {14, 25, 26};
    if (!save_bar_buttons_made_) {
        for (int k = 0; k < 3; ++k) save_bar_buttons_[k] = ExeButton::of(button_def(rows[k]));
        save_bar_buttons_made_ = true;
    }
    double c = static_cast<double>(save_bar_slide_) / SaveBarFrames(), x = save_bar_x();
    draw_frame(list, interface_frame(profile().ui_number(188, 33)), x, 0, c);
    if (!save_dock_) save_dock_ = make_save_dock(*this);
    save_dock_->draw_docked(list, x, c);
    for (int k = 0; k < 3; ++k) {
        Json d = button_def(rows[k]);
        if (!d.is_null()) {
            save_bar_buttons_[k].draw(*this, list, x + d["X"].as_double(), d["Y"].as_double(), k < 2 || save_bar_pinned_,
                                      static_cast<int>(256 * c));
        } else if (!profile().is_majikoi_family()) {
            static const double kY[3] = {2.0, 568.0, 536.0};
            draw_spm(list, "SaveBarButton.ani", k, x, kY[k], c * (save_bar_buttons_[k].hovered || (k == 2 && save_bar_pinned_) ? 1.0 : 0.78));
        }
    }
}

// Pointer events while the save bar shows: its buttons hover and answer clicks (up / down move the
// list as the scroll bar's arrows do, pin holds the bar open), the items take theirs; a click
// inside the bar goes no further.
bool Game::save_bar_pointer(int type, double x, double y, int button) {
    if (save_bar_slide_ <= 0 || !save_dock_) return false;
    if (!profile().is_majikoi_family()) {
        save_dock_->pointer(type, x, y, button);
        return type == 1 && x >= save_bar_x();
    }
    static const int rows[3] = {14, 25, 26};
    double bx = save_bar_x();
    int hit = -1;
    for (int k = 0; k < 3; ++k) {
        Json d = button_def(rows[k]);
        bool on = false;
        if (!d.is_null()) {
            on = save_bar_buttons_[k].hit(*this, bx + d["X"].as_double(), d["Y"].as_double(), x, y);
        } else if (!profile().is_majikoi_family()) {
            static const double kY[3] = {2.0, 568.0, 536.0};
            on = (x >= bx && x < bx + 32.0 && y >= kY[k] && y < kY[k] + 30.0);
        }
        if (on && !save_bar_buttons_[k].hovered) play_system_se(0);
        save_bar_buttons_[k].hovered = on;
        if (on) hit = k;
    }
    save_dock_->pointer(type, x, y, button);
    if (type != 1 || x < bx) return false;
    if (button == 0 && hit == 0) save_dock_->wheel(1);
    else if (button == 0 && hit == 1) save_dock_->wheel(-1);
    else if (button == 0 && hit == 2) save_bar_pinned_ = !save_bar_pinned_;
    return true;
}

bool Game::handle_bar_click(double x, double y) {
    if (system_bar_) {
        const auto& sbtns = active_system_buttons();
        int i = bar_button_at(x, y, system_bar_x(), sbtns);
        if (i >= 0 && profile().is_majikoi_family()) play_system_se(1); // CButton click (0x42bd3c)
        if (i >= 0) run_bar_action(sbtns[i].action);
        else system_bar_ = false;
        return true; // any click while the menu is open only closes it
    }
    if (control_bar_) {
        const auto& btns = active_control_buttons();
        int i = bar_button_at(x, y, control_bar_x(), btns);
        if (i >= 0) {
            if (profile().is_majikoi_family()) play_system_se(1); // CButton click (0x42bd3c)
            run_bar_action(btns[i].action);
            return true;
        }
        if (touch_menu_) { // a tap off the bar the touch Menu opened only closes it
            touch_menu_ = false;
            update_control_bar(x, y);
            return true;
        }
    }
    return false;
}

void Game::run_bar_action(BarAction action) {
    system_bar_ = false;
    if (action != BarAction::Pin) touch_menu_ = false;
    hide_help();
    bool ao = profile().generation == Generation::Aozora;
    bool pf = profile().generation == Generation::Parfait;
    bool legacy = ao || pf;
    auto err = [&](const char* msg) {
        info(msg, false, true);
        play_system_se(3);
    };
    switch (action) {
    case BarAction::Pin:
        if (legacy) play_system_se(1);
        bar_pinned_ = !bar_pinned_;
        if (ao) {
            settings_.options[0x10838] = bar_pinned_ ? 1 : 0; // Aozora 0x409a10: DAT_00a86838
            save_settings();
        }
        break;
    case BarAction::HideWindow:
        if (legacy) play_system_se(1);
        window_hidden_ = true;
        break;
    case BarAction::Voice:
        if (last_voice_.empty()) {
            if (legacy) err("ボイスがありません");
        } else {
            if (legacy) play_system_se(1);
            play_voice(last_voice_, last_voice_char_);
        }
        break;
    case BarAction::PrevChoice: // confirmation 5 (0x42971b); none to go back to: an info line (0x429648)
        if (choice_points_.empty()) {
            if (legacy) err("これ以上戻れません");
            else info(program_text("これ以上戻れません"));
        } else {
            if (legacy) play_system_se(1);
            confirm(5, [this] { go_to_previous_choice(); });
        }
        break;
    case BarAction::Backlog:
        if (legacy && engine_.scene().history.empty()) {
            err("バックログが存在しません");
        } else {
            if (legacy) play_system_se(1);
            open_backlog();
        }
        break;
    case BarAction::Auto:
        if (pf && engine_.scene().in_select_map) {
            err("マップ選択では使用できません");
        } else if (legacy && waiting_ == WaitKind::Choice) {
            err("選択肢では使用できません");
        } else {
            if (legacy) play_system_se(1);
            toggle_auto();
        }
        break;
    case BarAction::Skip:
        if (pf && engine_.scene().in_select_map) {
            err("マップ選択では使用できません");
        } else if (legacy && waiting_ == WaitKind::Choice) {
            err("選択肢では使用できません");
        } else if (legacy && !settings_.skip_unread() && !engine_.scene().message_was_read) {
            err("未読文はスキップできません");
        } else {
            if (legacy) play_system_se(1);
            if (!skip_) toggle_skip();
        }
        break;
    case BarAction::NextChoice: // skips read text until the next choice, after confirmation 6 (0x429c53)
        if (ao) {
            if (waiting_ == WaitKind::Choice) { err("選択肢では使用できません"); break; }
            if (!engine_.scene().message_was_read) { err("未読文はスキップできません"); break; }
            play_system_se(1);
            confirm(6, [this] { run_next_choice_jump(); });
        } else {
            confirm(6, [this] { if (!skip_) toggle_skip(); });
        }
        break;
    case BarAction::Save:
        if (legacy && playing_extra_) {
            err((ao && extra_mode_ == 3) ? "ｲﾍﾞﾝﾄﾓｰﾄﾞでは使用できません" : "回想モードでは使用できません");
            break;
        }
        if (can_save()) {
            if (legacy) play_system_se(1);
            if (ao) play_system_voice(7);
            else if (pf) play_system_voice(8);
            screen_ = make_save_screen(*this, true);
        }
        break;
    case BarAction::Load:
        if (legacy && playing_extra_) {
            err((ao && extra_mode_ == 3) ? "ｲﾍﾞﾝﾄﾓｰﾄﾞでは使用できません" : "回想モードでは使用できません");
            break;
        }
        if (legacy) play_system_se(1);
        if (ao) play_system_voice(8);
        else if (pf) play_system_voice(8);
        screen_ = make_save_screen(*this, false);
        break;
    case BarAction::Event:
        if (pf && playing_extra_) {
            err("回想モードでは使用できません");
            break;
        }
        if (legacy) play_system_se(1);
        if (legacy) play_system_voice(9);
        if (pf) screen_ = make_parfait_event_sheet_screen(*this);
        else if (ao) screen_ = make_aozora_event_chart_screen(*this, 0);
        else info("Event Sheet");
        break;
    case BarAction::Config:
        if (legacy) play_system_se(1);
        if (ao) play_system_voice(11);
        else if (pf) play_system_voice(10);
        screen_ = make_config_screen(*this);
        break;
    case BarAction::Title:
        if (legacy) play_system_se(1);
        confirm(7, [this] { return_to_title(); }); // 0x42a40c
        break;
    case BarAction::Exit:                          // 0x42a6f0; S EXE 0x544504/0x55cd53, A-1 EXE 0x4cd537/0x46da70
        if (legacy) play_system_se(1);
        if (profile().is_majikoi_s_family() && in_exit_skit_) {
            engine_.save_global();
            save_settings();
            finish_exit();
        } else {
            confirm(8, [this] { begin_exit(); });
        }
        break;
    case BarAction::CloseMenu:
        if (legacy) play_system_se(1);
        break;
    }
    control_bar_ = false;
}

// The rectangle a frame covers when drawn at (0, 0) (0x41f050): its pieces' bounds; empty when it
// has none.
bool Game::frame_rect(int frame, double& x0, double& y0, double& x1, double& y1) {
    const auto& pieces = frame_pieces(frame);
    if (pieces.empty()) return false;
    x0 = y0 = 1e9;
    x1 = y1 = -1e9;
    for (const auto& p : pieces) {
        x0 = std::min(x0, p.dx), y0 = std::min(y0, p.dy);
        x1 = std::max(x1, p.dx + p.dw), y1 = std::max(y1, p.dy + p.dh);
    }
    return true;
}

void Game::frame_size(int frame, double& width, double& height) {
    width = height = 0;
    for (const auto& p : frame_pieces(frame)) {
        width = std::max(width, p.dx + p.dw);
        height = std::max(height, p.dy + p.dh);
    }
}

// The auto bar (0x481820; skip 0x4835d7): Interface animation column 191 / 193 at x column 192 /
// 194; fully shown its top is the screen height (column 12) less its frame's height (0x481cdc;
// it slides up from the bottom as it opens). Its buttons are Button.dat rows 30-31 (skip 33-34:
// pin, close) and the speed slider row 32 (skip 35), placed from the bar (0x4819a0, 0x481a20).
Game::ModeBar Game::mode_bar() {
    const GameProfile::Layout& l = layout();
    ModeBar b;
    if (!profile().is_majikoi_family()) { // CAutoModeBar: Aozora (0x4012d0) / Parfait (0x402e90)
        b.frame = -1;
        b.height = bar_height();
        b.x = aozora_bar_x(*this, 2);
        b.y = ScreenHeight - b.height;
        b.row = 28;
        return b;
    }
    const SpmAnimation* a = engine_.spm_animation(InterfaceSpm, skip_ ? l.skip_bar_anim : l.auto_bar_anim);
    b.frame = a ? a->frame_at(0, false) : -1;
    double width;
    frame_size(b.frame, width, b.height);
    b.x = skip_ ? l.skip_bar_x : l.mode_bar_x;
    b.y = ScreenHeight - b.height;
    b.row = skip_ ? 33 : 30;
    return b;
}

// Clicks on the mode bar: the close button stops auto/skip, the track sets the auto speed.
// CAutoModeBar 0x481a70 / CSkipModeBar 0x4837e0 (state +0x90: 2 shown, 5 hidden, as made): shown
// once the mouse in use is in the strip x ≥ the bar's x, 600 - column 42 ≤ y < 600, or while
// pinned ([0x632800] / [0x632804]); hidden when the mouse in use leaves it; hidden whenever its
// mode is not on (auto [0x632cec] & 0x400, skip == 0x800; the auto bar also while skipping,
// [0x57eee0], which here shows the skip bar instead). The keyboard keep flag +0x100 (slot 6, 0x481d10) is not used: the player has no
// keyboard focus on the bars.
void Game::step_mode_bar_state() {
    if (auto_ || skip_) mode_bar_skip_ = skip_;
    ModeBar b = mode_bar();
    bool in_strip = pointer_x_ >= b.x && pointer_y_ >= ScreenHeight - profile().ui_number(42, 30) && pointer_y_ < ScreenHeight;
    bool pinned = mode_bar_pinned_[skip_ ? 1 : 0];
    if (!mode_bar_shown_) {
        if (in_strip && mouse_used_) mode_bar_shown_ = true;
    } else if (!in_strip && mouse_used_) {
        mode_bar_shown_ = false;
    }
    if (pinned) mode_bar_shown_ = true;
    if (!(auto_ || skip_)) mode_bar_shown_ = false;
    if (!profile().is_majikoi_family() && (!auto_ || skip_)) mode_bar_shown_ = false; // only in auto (0x10000: Aozora 0x401110, Parfait 0x403207)
    if (!in_story() || window_hidden_ || screen_ || backlog_open_ || confirm_) mode_bar_shown_ = false; // Aozora 0x401110:41-96
}

bool Game::handle_mode_bar_click(double px, double py) {
    if (!(auto_ || skip_) || mode_slide_ <= 0) return false; // hidden: its buttons are below the screen
    if (!profile().is_majikoi_family()) {
        double c = static_cast<double>(mode_slide_) / BarFrames();
        if (px < aozora_bar_x(*this, 2) || py < ScreenHeight - bar_height() * c) return false;
        int row = aozora_bar_row_at(*this, 2, c, px, py);
        if (row == 28) {
            play_system_se(1);
            mode_bar_pinned_[0] = !mode_bar_pinned_[0];
            if (profile().generation == Generation::Aozora) {
                settings_.options[0x10840] = mode_bar_pinned_[0] ? 1 : 0; // Aozora 0x401040: DAT_00a86840
                save_settings();
            }
        } else if (row == 29) {
            play_system_se(1);
            auto_ = skip_ = false;
            timer_at_ = -1;
        } else if (row == 30) {
            mode_bar_dragging_ = true; // Parfait 0x412da0:1297 / Aozora: drag AutoModeBar speed slider
            settings_.auto_speed = aozora_bar_speed_at(*this, c, px);
        }
        return true;
    }
    ModeBar b = mode_bar();
    b.y += b.height * (1 - static_cast<double>(mode_slide_) / BarFrames());
    double x = px - b.x, y = py - b.y;
    if (y < 0 || y >= b.height || x < 0) return false;
    Json pin = button_def(b.row), close = button_def(b.row + 1), slider = button_def(b.row + 2);
    double sx = slider["X"].as_double(), sw = slider["Width"].as_double();
    bool majikoi = profile().is_majikoi_family();
    double cw, ch;
    frame_size(close["On"].as_int(-1), cw, ch);
    double cx = close["X"].as_double();
    bool on_close = false, on_pin = false;
    if (profile().is_baldr_sky()) {
        // BALDR SKY Auto / Skip bar: rows 87/88 and 90/91 use AutoModeBar.spm frames 0/1
        // (Dive1 rows 0x55/0x56 and 0x58/0x59, 0x436ad0 / 0x43f760), not the empty Interface
        // frames their Button.dat animation ids resolve to.
        int which = baldr_mode_bar::button_at(*this, b.x, b.y, px, py, mode_bar_skip_);
        on_pin = which == 0;
        on_close = which == 1;
    } else {
        on_close = majikoi ? bar_exe_button(b.row + 1).hit(*this, b.x + cx, b.y + close["Y"].as_double(), px, py)
                           : x >= cx && x < cx + cw;
        // The pin (rows 30 / 33, variables 0x632800 / 0x632804) flips its picture.
        on_pin = majikoi && bar_exe_button(b.row).hit(*this, b.x + pin["X"].as_double(), b.y + pin["Y"].as_double(), px, py);
    }
    if (on_pin) {
        play_system_se(1);
        mode_bar_pinned_[skip_ ? 1 : 0] = !mode_bar_pinned_[skip_ ? 1 : 0];
    } else if (on_close) {
        if (majikoi) play_system_se(1);
        auto_ = skip_ = false;
        timer_at_ = -1;
    } else if (x >= sx - 9 && x <= sx + sw + 9 && auto_ && sw > 0) {
        // Row 32 sets the auto speed, 0..32 across the track (head of Button.dat row 32: 0x632980, 32).
        settings_.auto_speed = static_cast<int>(std::lround(std::clamp((x - sx) / sw, 0.0, 1.0) * 32));
    }
    return true;
}

} // namespace nexas
