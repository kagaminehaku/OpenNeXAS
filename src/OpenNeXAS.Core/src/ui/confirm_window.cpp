// Confirmation window (CCheckWindow, all generations).
#include "game.h"
#include "parfait_remake.h"
#include "ui/ui_shared.h"
#include "games/platinum/platinum_ui.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace nexas {

using namespace screen_ui;

// --- The confirmation window (CCheckWindow, ctor 0x459c60; docs/engine-notes.md "Confirmation window") ---

class ConfirmWindow {
public:
    ConfirmWindow(Game& game, int type, std::function<void()> yes, std::function<void()> no, bool in_list = true)
        : game_(game), type_(type), in_list_(in_list), yes_(std::move(yes)), no_(std::move(no)) {
        for (int k = 0; k < 3; ++k) buttons_[k] = ExeButton::of(game_.button_def(65 + k));
        fade_.start();
    }

    // The 1/60 s frame (0x45a090): fading in (state 3), shown (2), fading out (6) and then gone.
    void step() {
        if (game_.profile().generation == Generation::Parfait || game_.profile().generation == Generation::Aozora) {
            bool ao = game_.profile().generation == Generation::Aozora;
            // Parfait (0x406f00) & Aozora (0x4043f0): 6-frame decelerating counter (steps 6..1 -> 21 = 0x15)
            // opening (state 3) and closing (state 6).
            // Parfait CButton glow: +0x20 to 0x80, pulse 0<->0x60 by 2.
            // Aozora CButton glow (0x402fb0): +0x20 to 0xc0, pulse 0<->0xc0 by 4.
            int on_max = ao ? 0xc0 : 0x80;
            int p_top = ao ? 0xc0 : 0x60;
            int p_step = ao ? 4 : 2;
            if (state_ == 3 || state_ == 6) {
                if (pf_step_ > 0) pf_c_ += pf_step_--;
                if (pf_step_ == 0) state_ = state_ == 3 ? 2 : 0;
            }
            for (int k = 0; k < 3; ++k) {
                bool h = state_ == 2 && hovered_ == k;
                if (h != pf_hov_[k]) pf_pulse_[k] = 0, pf_dir_[k] = p_step, pf_hov_[k] = h;
                if (h) {
                    if (pf_on_[k] >= on_max) {
                        pf_pulse_[k] += pf_dir_[k];
                        if (pf_pulse_[k] == 0 || pf_pulse_[k] == p_top) pf_dir_[k] = -pf_dir_[k];
                    } else pf_on_[k] += 0x20;
                } else if (pf_on_[k] >= 1) pf_on_[k] -= 0x20;
            }
            alpha_ = state_ == 2 ? 256 : state_ == 3 ? (pf_c_ << 8) / 21 : state_ == 6 ? 256 - (pf_c_ << 8) / 21 : 0;
            return;
        }
        if (state_ == 2) {
            for (auto& b : buttons_) b.step();
        } else if (state_ == 3 || state_ == 6) {
            fade_.step();
            for (auto& b : buttons_) b.step();
            if (fade_.done()) state_ = state_ == 3 ? 2 : 0;
        }
        alpha_ = state_ == 6 || state_ == 0 ? 256 + (-256 * fade_.t) / fade_.total : 256 * fade_.t / fade_.total;
    }
    bool gone() const { return state_ == 0; }
    void finish() {
        if (answer_ ? yes_ : no_) (answer_ ? yes_ : no_)();
    }

    // The window (System.dat column 154 + type: animations 9-17) at (column 163, column 164) at its
    // alpha (0x45a420); its buttons はい / いいえ / the "do not ask" check (Button.dat 65-67) on it.
    // For Parfait (CheckWindow1..4.bmp + YesNoButton.ani + CheckButton.ani) and Aozora
    // (CheckWindow01..06.png + CheckWindowButton.ani), uses their native centered layouts.
    void draw(DrawList& list) {
        const GameProfile& p = game_.profile();
        double a = std::min(alpha_, 256) / 256.0;
        if (p.generation == Generation::Parfait) {
            // Parfait CheckWindow (0x406cd4..0x40730d): CheckWindow1..4.bmp (296x144) anchored at
            // (w/2 - 5, h/2 - 5) = (143, 67) around (400, 300), scale 1.25->1.0 opening / 1.0->0.875 closing.
            // CheckButton.ani frame !asks()?1:0 stamped at (+0x36, +0x5e); YesNoButton.ani frames 0/1/2
            // at (0x12d, 0x12a) / (0x195, 0x12a) / (0x11f, 0x147) added (blit 0x100) at CButton glow.
            if (alpha_ <= 0) return;
            double scale = state_ == 2 ? 1.0 : state_ == 3 ? (0x140 - (pf_c_ << 6) / 21) / 256.0 : (0x100 - (pf_c_ << 5) / 21) / 256.0;
            int idx = (type_ == 0) ? 1 : (type_ == 1) ? 2 : (type_ == 7) ? 3 : 4;
            char bmp[32], msk[32];
            snprintf(bmp, sizeof(bmp), "CheckWindow%d.bmp", idx);
            snprintf(msk, sizeof(msk), "CheckWindow%d-msk.fil", idx);
            int w = 296, h = 144;
            AssetRef ref = game_.engine().find(bmp, {"System"});
            AssetRef mref = game_.engine().find(msk, {"System"});
            if (ref.valid()) game_.engine().size_of(ref, w, h);
            double ax = w / 2 - 5, ay = h / 2 - 5;
            double x = 400.0 - ax * scale, y = 300.0 - ay * scale;
            DrawItem& it = list.add(DrawKind::Sprite);
            it.texture = game_.texture({ref.archive, ref.file, !mref.valid(), {}, mref.archive, mref.file});
            it.sx = 0, it.sy = 0, it.sw = static_cast<float>(w), it.sh = static_cast<float>(h);
            it.x = static_cast<float>(x), it.y = static_cast<float>(y);
            it.w = static_cast<float>(w * scale), it.h = static_cast<float>(h * scale);
            it.opacity = static_cast<float>(a);
            size_t cb_first = list.items.size();
            game_.draw_spm(list, "CheckButton.ani", !asks() ? 1 : 0, x + 0x36 * scale, y + 0x5e * scale, a);
            // Parfait 0x407270: CheckButton.ani is stamped onto CheckWindow surface before zooming, so scale w/h too.
            for (size_t i = cb_first; i < list.items.size(); ++i) {
                list.items[i].w = static_cast<float>(list.items[i].w * scale);
                list.items[i].h = static_cast<float>(list.items[i].h * scale);
            }
            if (state_ == 2) {
                static const double bx[3] = {0x12d, 0x195, 0x11f};
                static const double by[3] = {0x12a, 0x12a, 0x147};
                for (int k = 0; k < 3; ++k) {
                    int gl = pf_on_[k] - pf_pulse_[k];
                    if (gl > 0) game_.draw_spm(list, "YesNoButton.ani", k, bx[k], by[k], gl / 256.0, 0x100);
                }
            }
            return;
        }
        if (p.generation == Generation::Aozora) {
            // Aozora CCheckWindow (0x4041a0 / 0x404140): System.dat +0x4fc/+0x500 (185, 245);
            // Button.dat rows 49..51 at (+107,+57), (+322,+57), (+175,+95). Buttons destroy on close (state 6).
            // CheckWindowButton.ani: anim 0->f0 (Yes), anim 1->f1 (No), anim 2->f3 (checked), anim 3->f2 (unchecked), anim 4->f4 (hover).
            double x = p.layout.check_window_x, y = p.layout.check_window_y;
            if (alpha_ > 0) game_.draw_frame(list, game_.interface_frame(p.number(154 + type_, 9 + type_)), x, y, a);
            if (state_ == 6 || alpha_ <= 0) return;
            auto ao_glow_rgb = [](int v) -> uint32_t {
                uint32_t r = static_cast<uint32_t>((v * 192 / 255) & 0xff);
                uint32_t g = static_cast<uint32_t>((v * 128 / 255) & 0xff);
                return (r << 16) | (g << 8);
            };
            static const double bx[3] = {107.0, 322.0, 175.0};
            static const double by[3] = {57.0, 57.0, 95.0};
            for (int k = 0; k < 2; ++k) {
                int f = game_.spm_frame("CheckWindowButton.ani", k);
                if (f < 0) f = k;
                game_.draw_spm(list, "CheckWindowButton.ani", f, x + bx[k], y + by[k], a);
                if (state_ == 2) {
                    int gl = std::max(0, pf_on_[k] - pf_pulse_[k]);
                    if (gl > 0)
                        game_.draw_spm(list, "CheckWindowButton.ani", f, x + bx[k], y + by[k], 1.0, 0x2000, ao_glow_rgb(gl));
                }
            }
            int cb_anim = !asks() ? 2 : 3; // anim 2 (frame 3) when checked (!asks), anim 3 (frame 2) when unchecked (asks)
            int cb_f = game_.spm_frame("CheckWindowButton.ani", cb_anim);
            if (cb_f < 0) cb_f = !asks() ? 3 : 2;
            game_.draw_spm(list, "CheckWindowButton.ani", cb_f, x + bx[2], y + by[2], a);
            if (state_ == 2) {
                int gl = std::max(0, pf_on_[2] - pf_pulse_[2]);
                if (gl > 0) {
                    int hf = game_.spm_frame("CheckWindowButton.ani", 4);
                    if (hf < 0) hf = 4;
                    game_.draw_spm(list, "CheckWindowButton.ani", hf, x + bx[2], y + by[2], gl / 256.0);
                }
            }
            return;
        }
        if (p.is_baldr_sky()) {
            // BALDR SKY CCheckWindow (Dive1 ctor 0x44be00) uses its own dialog SPM
            // loaded at 0x44c30f (string VA 0x6f01e4), not the generic Interface frames.
            // Anchors are the constructor targets: frame 0 at (400,300), frame 9 at
            // (716,328), two frame-1 lines at (400,300), and frame-2/3 ornaments at
            // 400 +- max(textWidth/2 + 60, 0xbe). The question is text of the program itself,
            // one per type (the constructor's switch on the type; the same in Dive1 and Dive2).
            static const char* const questions[] = {
                "セーブしますか？",
                "ロードしますか？",
                "セーブデータを移動しますか？",
                "セーブデータを削除しますか？",
                "デフォルトに戻しますか？",
                "前の選択肢かセットアップに戻りますか？",
                "次の選択肢かセットアップに進みますか？",
                "タイトルに戻りますか？",
                "ゲームを終了しますか？",
            };
            const double a = std::min(alpha_, 256) / 256.0;
            if (a <= 0) return;
            const double cx = 400.0, cy = 300.0;
            TextStyle prompt_style;
            prompt_style.font_size = 12;
            prompt_style.char_width = 12;
            prompt_style.row_pitch = 16;
            prompt_style.max_row_width = 100000;
            prompt_style.outline = 0;
            prompt_style.gradient = false;
            prompt_style.bold = false;
            prompt_style.top = prompt_style.bottom = 0xFFE0F0FFu;
            std::u32string prompt;
            if (type_ >= 0 && type_ < static_cast<int>(std::size(questions))) prompt = utf8_to_utf32(questions[type_]);
            const double prompt_w = prompt.empty() ? 0.0 : text_width(prompt, prompt_style);
            const double ornament_x = std::max(prompt_w / 2.0 + 60.0, 190.0); // 0x44c631..0x44c64b, 0xbe minimum
            game_.draw_spm(list, "CheckWindow.spm", 0, cx, cy, a);
            game_.draw_spm(list, "CheckWindow.spm", 1, cx, cy, a);
            game_.draw_spm(list, "CheckWindow.spm", 1, cx, cy, a);
            for (double ox : {cx - ornament_x, cx + ornament_x}) {
                game_.draw_spm(list, "CheckWindow.spm", 2, ox, cy, a);
                game_.draw_spm(list, "CheckWindow.spm", 3, ox, cy, a);
            }
            game_.draw_spm(list, "CheckWindow.spm", 9, 716.0, 328.0, a);
            if (!prompt.empty()) {
                // 0x44c47d creates the 12px text object; 0x44c8a1 places it at
                // (400 - width/2, 300 - height/2 - 30).
                draw_text(list, prompt, {}, prompt_style, cx - prompt_w / 2.0,
                          cy - prompt_style.font_size / 2.0 - 30.0, 1 << 30, a);
            }
            // CCheckWindowButton (ctor 0x4382a0, same SPM string at 0x4384cd): frame 4
            // is the 99x33 base at the row's raw X/Y, frame 5 its 99x7 highlight, and
            // frames 7/8 are the YES/NO labels (row index - 0x232 in Dive1 rows 0x239/
            // 0x23a; the profile maps canonical rows 65/66 to raw 584/585).
            // Selection/hover state (0x438770(true) vs false): frame 4 and frame 5
            // settle at full alpha with flag 0x20 (whiten) when focused/hovered, and
            // with normal alpha (0x80) otherwise. The label settles at y=0 either way
            // (0x168 is the duplicate used only for the 8-frame 40px slide transition).
            for (int k = 0; k < 2; ++k) {
                Json d = game_.button_def(65 + k);
                if (d.is_null()) continue;
                const double bx = d["X"].as_double(), by = d["Y"].as_double();
                const int32_t focus_blit = hovered_ == k ? 0x20 : 0;
                game_.draw_spm(list, "CheckWindow.spm", 4, bx, by, a, focus_blit);
                game_.draw_spm(list, "CheckWindow.spm", 5, bx, by, a, focus_blit);
                game_.draw_spm(list, "CheckWindow.spm", 7 + k, bx, by, a);
            }
            // Row 67 / raw 586 is the check CButton (Dive1 row 0x23b), whose icon frames
            // stay on the Interface path already in buttons_[2].
            Json check = game_.button_def(67);
            if (!check.is_null()) {
                buttons_[2].draw(game_, list, check["X"].as_double(), check["Y"].as_double(), !asks(), alpha_);
            }
            return;
        }
        double x = p.ui_number(163, 185), y = p.ui_number(164, 245);
        if (alpha_ > 0) game_.draw_frame(list, game_.interface_frame(type_ >= 9 ? p.number(kParfaitRemakeSystemColumns + 335 + type_ - 9, 0) // quick save, quick load
                                                                        : p.ui_number(154 + type_, 9 + type_)), x, y, a);
        for (int k = 0; k < 3; ++k) {
            Json d = game_.button_def(65 + k);
            if (!d.is_null()) buttons_[k].draw(game_, list, x + d["X"].as_double(), y + d["Y"].as_double(), k != 2 || !asks(), alpha_);
        }
    }

    void pointer(int type, double px, double py, int button) {
        if (state_ != 2) return;
        if (type == 0) { // the first of rows 65-67 under the pointer takes the hover (0x45a226)
            int hit = button_at(px, py);
            if (hit == hovered_) return;
            if (hovered_ >= 0) buttons_[hovered_].hovered = false;
            hovered_ = hit;
            if (hit >= 0) {
                buttons_[hit].hovered = true;
                game_.play_system_se(0);
            }
            return;
        }
        if (type != 1) return;
        if (button == 1) { // a right click is no (0x45a301)
            game_.play_system_se(2);
            close(false);
            return;
        }
        if (button != 0) return;
        int hit = button_at(px, py);
        if (hit != hovered_) {
            if (hovered_ >= 0) buttons_[hovered_].hovered = false;
            hovered_ = hit;
            if (hit >= 0) buttons_[hit].hovered = true;
        }
        if (hovered_ < 0) return;
        game_.play_system_se(1); // 0x45a17c
        if (hovered_ == 0) close(true);
        else if (hovered_ == 1) close(false);
        else set_asks(!asks());   // the check flips its setting at once (0x45a19f)
    }

    // Keyboard navigation (Parfait CheckWindow_Update 0x406f00:778-899 & Aozora CCheckWindow):
    // Left/Right toggle Yes(0)/No(1), Up/Down toggle Yes/No <-> Checkbox(2), A/Enter confirms, B/Esc cancels.
    void key(const std::string& name) {
        if (state_ != 2) return;
        auto focus = [&](int idx) {
            if (idx == hovered_) return;
            if (hovered_ >= 0) buttons_[hovered_].hovered = false;
            hovered_ = idx;
            if (hovered_ >= 0) {
                buttons_[hovered_].hovered = true;
                if (hovered_ == 0 || hovered_ == 1) last_yn_ = hovered_;
                game_.play_system_se(0);
            }
        };
        if (name == "Left" || name == "Right") {
            if (game_.profile().is_baldr_sky()) {
                // CCheckWindow update 0x44b964..0x44ba22: Left/Right toggles rows
                // 0x239<->0x23a; with no focus it selects the remembered/default
                // 0x239 (YES), and while the check control (0x23b) is focused it does nothing.
                if (hovered_ == 2) return;
                if (hovered_ == 0) focus(1);
                else focus(0);
            } else {
                if (hovered_ == 0) focus(1);
                else if (hovered_ == 1) focus(0);
                else focus(name == "Left" ? 0 : 1);
            }
            return;
        }
        if (name == "Up" || name == "Down") {
            if (hovered_ == 2) focus(last_yn_);
            else focus(2);
            return;
        }
        if (name == "Escape" || name == "Back" || name == "Backspace" || name == game_.settings().key(Settings::KeyB)) {
            game_.play_system_se(2);
            close(false);
            return;
        }
        if (name == "Return" || name == "Enter" || name == "Space" || name == game_.settings().key(Settings::KeyA)) {
            if (hovered_ < 0) focus(0);
            game_.play_system_se(1);
            if (hovered_ == 0) close(true);
            else if (hovered_ == 1) close(false);
            else set_asks(!asks());
        }
    }

    // Whether the setting of this type asks (the variable the ctor gives row 67: Button.dat rows
    // 96-117 in ON / OFF pairs, ON first; 0x459cce).
    // Types 0 / 1 (save / load) take rows 96 / 98 only inside the save list (game mode 0x40) and
    // 100 / 102 elsewhere, e.g. the save bar in play (0x459c60).
    static int setting_row(int type, bool in_list = true) {
        static const int rows[] = {96, 98, 104, 106, 108, 110, 112, 114, 116, kParfaitRemakeSettings + 197, kParfaitRemakeSettings + 199};
        if (!in_list && (type == 0 || type == 1)) return type == 0 ? 100 : 102;
        return type >= 0 && type < static_cast<int>(std::size(rows)) ? rows[type] : 96;
    }
    static bool asks(Game& game, int type, bool in_list = true) { return game.settings().option(setting_row(type, in_list)) == 0; }

private:
    bool asks() const { return asks(game_, type_, in_list_); }
    void set_asks(bool on) {
        game_.settings().options[setting_row(type_, in_list_)] = on ? 0 : 1;
        game_.save_settings();
    }
    int button_at(double px, double py) {
        const GameProfile& p = game_.profile();
        if (p.generation == Generation::Parfait) { // 0x406d3d..0x406e19: YesNoButton.ani frames 0 (96x22), 1 (95x22), 2 (228x20)
            if (px >= 0x12d && px < 0x12d + 96 && py >= 0x12a && py < 0x12a + 22) return 0;
            if (px >= 0x195 && px < 0x195 + 95 && py >= 0x12a && py < 0x12a + 22) return 1;
            if (px >= 0x11f && px < 0x11f + 228 && py >= 0x147 && py < 0x147 + 20) return 2;
            return -1;
        }
        if (p.generation == Generation::Aozora) {
            double x = p.layout.check_window_x, y = p.layout.check_window_y;
            static const double bx[3] = {107.0, 322.0, 175.0};
            static const double by[3] = {57.0, 57.0, 95.0};
            static const int hit_anim[3] = {0, 1, 4}; // CButton::HitTest uses anim[2] (4) for checkbox
            for (int k = 0; k < 3; ++k) {
                int f = game_.spm_frame("CheckWindowButton.ani", hit_anim[k]);
                if (f < 0) f = hit_anim[k];
                double x0, y0, x1, y1;
                if (!game_.spm_rect("CheckWindowButton.ani", f, x0, y0, x1, y1)) continue;
                double lx = px - (x + bx[k]), ly = py - (y + by[k]);
                if (lx >= x0 && lx < x1 && ly >= y0 && ly < y1) {
                    const auto& pcs = game_.spm_pieces("CheckWindowButton.ani", f);
                    bool opaque = pcs.empty();
                    for (const auto& pc : pcs)
                        if (game_.engine().piece_opaque(pc, lx, ly)) { opaque = true; break; }
                    if (opaque) return k;
                }
            }
            return -1;
        }
        if (p.is_baldr_sky()) {
            // CCheckWindowButton hit test (Dive1 0x438130) delegates to child +0x144,
            // the frame-4 base at the raw choice row's X/Y; test its actual pixels.
            for (int k = 0; k < 2; ++k) {
                Json d = game_.button_def(65 + k);
                if (d.is_null()) continue;
                const double bx = d["X"].as_double(), by = d["Y"].as_double();
                for (const auto& pc : game_.spm_pieces("CheckWindow.spm", 4))
                    if (game_.engine().piece_opaque(pc, px - bx, py - by)) return k;
            }
            Json check = game_.button_def(67);
            if (!check.is_null() && buttons_[2].hit(game_, check["X"].as_double(), check["Y"].as_double(), px, py))
                return 2;
            return -1;
        }
        double x = p.ui_number(163, 185), y = p.ui_number(164, 245);
        for (int k = 0; k < 3; ++k) {
            Json d = game_.button_def(65 + k);
            if (!d.is_null() && buttons_[k].hit(game_, x + d["X"].as_double(), y + d["Y"].as_double(), px, py)) return k;
        }
        return -1;
    }
    // 0x45a460: the fade starts again, 256 → 0; the answer is acted on once the window is gone
    // (0x4268c0 waits for [0x64a4c0] to be empty).
    void close(bool yes) {
        answer_ = yes;
        state_ = 6;
        fade_.start();
        pf_c_ = 0, pf_step_ = 6;
        if (hovered_ >= 0) buttons_[hovered_].hovered = false;
        hovered_ = -1;
    }

    Game& game_;
    int type_;
    bool in_list_ = true;
    std::function<void()> yes_, no_;
    ExeButton buttons_[3];
    Mode2Counter fade_;
    int state_ = 3, alpha_ = 0, hovered_ = -1, last_yn_ = 0;
    int pf_c_ = 0, pf_step_ = 6;
    int pf_on_[3] = {}, pf_pulse_[3] = {}, pf_dir_[3] = {2, 2, 2};
    bool pf_hov_[3] = {};
    bool answer_ = false;
};

void ConfirmWindowDeleter::operator()(ConfirmWindow* w) const { delete w; }

// A confirmation (types: 0 save, 1 load, 2 move a save, 3 delete one, 4 the defaults, 5 / 6 the
// previous / next choice, 7 to the title, 8 quit). With its setting off the action runs at once
// (0x459df4: the window goes before showing, answering yes).
bool Game::confirming() const { return confirm_ || (platinum_ && platinum_->asking()); }

void Game::confirm(int type, std::function<void()> yes, std::function<void()> no, bool in_list) {
    if (platinum_) {
        platinum_->ask(type == 0 ? "セーブしますか？" : type == 1 ? "ロードしますか？" : type == 7 ? "タイトルへ戻りますか？"
                       : type == 8 ? "終了しますか？" : "よろしいですか？", std::move(yes), std::move(no));
        return;
    }
    if (!ConfirmWindow::asks(*this, type, in_list)) {
        if (yes) yes();
        return;
    }
    hide_help();
    if (profile().generation == Generation::Aozora) {
        // Aozora.exe: 0x4042c0 (save/load -> 0x0c), 0x41358f (title -> 0x0d), 0x4135ee (exit -> 0x0e).
        if (type == 0 || type == 1) play_system_voice(12);
        else if (type == 7) play_system_voice(13);
        else if (type == 8) play_system_voice(14);
    } else if (profile().generation == Generation::Parfait) {
        // Parfait.exe: 0x406c22 (save/load -> 0x0b), 0x4147e8 (title -> 0x0c), 0x41484f (exit -> 0x0d).
        if (type == 0 || type == 1) play_system_voice(11);
        else if (type == 7) play_system_voice(12);
        else if (type == 8) play_system_voice(13);
    }
    confirm_.reset(new ConfirmWindow(*this, type, std::move(yes), std::move(no), in_list));
}

void Game::step_confirm() {
    if (!confirm_) return;
    confirm_->step();
    if (confirm_->gone()) {
        std::unique_ptr<ConfirmWindow, ConfirmWindowDeleter> w = std::move(confirm_);
        w->finish();
    }
}

void Game::draw_confirm(DrawList& list) {
    if (confirm_) confirm_->draw(list);
}

void Game::confirm_pointer(int type, double x, double y, int button) {
    if (confirm_) confirm_->pointer(type, x, y, button);
}

void Game::confirm_key(const std::string& name) {
    if (confirm_) confirm_->key(name);
}

} // namespace nexas
