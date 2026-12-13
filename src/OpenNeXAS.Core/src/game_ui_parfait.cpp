// Parfait (2005) screens read from Parfait.exe: the title (CTitle), the map / route select and the day effect.
#include "game.h"
#include "game_ui_shared.h"
#include "opcodes.h"
#include "text.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>

namespace nexas {

using namespace screen_ui;

// =============================================================================
// Parfait ~Chocolat Second Brew~ Re-order (2005) — Authentic CTitle (0x428490)
// =============================================================================
// Reconstructed from Parfait.exe:
//   - TitleBG01.bmp / TitleBG02.bmp (1520x600): smooth 720 px horizontal pan (0x2d0) + crossfade
//   - TitleSnow.ani (16x16): gentle snow particles drifting down-left (CTitle_Sub_00429640)
//   - TitleLine01..08.bmp + -msk.fil: exact 8-piece 800x600 ornate café border (CTitle_InitLine_004297d0)
//   - TitleLogo.bmp + -msk.fil at (122, -4) (0x7a, -4) & Copyright.bmp centered at bottom (CTitle_Sub_00429af0)
//   - TitleMenu.ani (8 plaques 160x32 at x=400, y=320+i*34): START, LOAD, Parfait au Chocolat,
//     CG MODE, MUSIC MODE, REPLAY MODE, CONFIG, EXIT (or 7 plaques on non-Reorder)
//   - TitleSubMenu.ani (4 plaques 240x32): 第1章『curio』, 第2章『famille』, 第3章『つまんない恋』, 戻る
//   - TitlePac.bmp + -msk.fil (531x44): Re-order advisory note shown for Parfait au Chocolat
class ParfaitTitleScreen : public GameScreen {
public:
    explicit ParfaitTitleScreen(Game& game) : GameScreen(game) {
        if (const SpmFile* tm = game_.engine().load_spm("TitleMenu.ani"))
            menu_count_ = std::min<int>(8, static_cast<int>(tm->frames.size()));
        if (menu_count_ <= 0) menu_count_ = 8;
        has_reorder_ = menu_count_ >= 8 && game_.engine().load_spm("TitleSubMenu.ani") != nullptr;
        has_bg2_ = game_.engine().find("TitleBG02.bmp", {"System"}).valid();
        has_snow_ = game_.engine().load_spm("TitleSnow.ani") != nullptr;

        // Seed gentle snow particles (matching CTitle_Sub_00429640 velocities: dx=-v/4, dy=v*2 in 1/256 px)
        uint32_t seed = 0x50415246u;
        auto rng = [&]() -> uint32_t { seed = seed * 1103515245u + 12345u; return (seed >> 16) & 0x7fffu; };
        for (auto& s : snow_) {
            s.x = static_cast<double>(rng() % 800);
            s.y = static_cast<double>(rng() % 600);
            int speed = static_cast<int>(rng() % 0xc0) + 0x40;
            s.vx = -(speed / 4) / 256.0;
            s.vy = (speed * 2) / 256.0;
            s.alpha = 0.55 + (rng() % 45) / 100.0;
        }

        // Parfait.exe CTitle_Init_00428490 line 693: DAT_00e99bd8 = 5; play Title BGM row 5 if silent.
        if (!game_.bgm_playing()) game_.play_bgm_row(5);
    }

    void draw(DrawList& list) override {
        int64_t frame = game_.now() * 60 / 1000;
        if (stepped_ < 0) stepped_ = frame;
        for (; stepped_ < frame; ++stepped_) step_one();

        double intro = std::clamp(intro_t_ / 24.0, 0.0, 1.0);
        // 1. Panoramic scrolling background (1520x600 -> 720 px horizontal pan, smooth cosine ping-pong)
        double phase = bg_tick_ / 720.0;
        double pan = 360.0 * (1.0 - std::cos(phase * 3.141592653589793));
        game_.draw_asset_cropped(list, "TitleBG01.bmp", pan, 0, W, H, 0, 0, 1.0);
        if (has_bg2_) {
            double cycle = std::fmod(bg_tick_ / 1440.0, 2.0);
            double blend = cycle < 1.0 ? std::clamp((cycle - 0.75) * 4.0, 0.0, 1.0)
                                       : std::clamp((1.75 - cycle) * 4.0, 0.0, 1.0);
            if (blend > 0.005)
                game_.draw_asset_cropped(list, "TitleBG02.bmp", pan, 0, W, H, 0, 0, blend);
        }

        // 2. Drifting snow particles (TitleSnow.ani)
        if (has_snow_) {
            for (const auto& s : snow_)
                game_.draw_spm(list, "TitleSnow.ani", 0, s.x, s.y, s.alpha * intro);
        }

        // 3. Ornate 8-piece 800x600 café frame (exact coords from CTitle_InitLine_004297d0)
        static const struct { const char* bmp; const char* msk; double x; double y; } kLines[8] = {
            {"TitleLine01.bmp", "TitleLine01-msk.fil", 160, 0},
            {"TitleLine02.bmp", "TitleLine02-msk.fil", 160, 560},
            {"TitleLine03.bmp", "TitleLine03-msk.fil", 0, 160},
            {"TitleLine04.bmp", "TitleLine04-msk.fil", 760, 160},
            {"TitleLine05.bmp", "TitleLine05-msk.fil", 0, 0},
            {"TitleLine06.bmp", "TitleLine06-msk.fil", 640, 0},
            {"TitleLine07.bmp", "TitleLine07-msk.fil", 0, 440},
            {"TitleLine08.bmp", "TitleLine08-msk.fil", 640, 440},
        };
        for (const auto& ln : kLines)
            game_.draw_asset(list, ln.bmp, ln.msk, ln.x, ln.y, intro);

        // 4. TitleLogo.bmp at (122, -4) (0x7a, -4) & Copyright.bmp centered at bottom (0x252 - h)
        game_.draw_asset(list, "TitleLogo.bmp", "TitleLogo-msk.fil", 122.0, -4.0, intro);
        {
            AssetRef cr = game_.engine().find("Copyright.bmp", {"System"});
            int cw = 238, ch = 18;
            if (cr.valid()) game_.engine().size_of(cr, cw, ch);
            double cx = (W - cw) * 0.5;
            double cy = 594.0 - ch;
            game_.draw_asset(list, "Copyright.bmp", "", cx + 2.0, cy + 2.0, intro * 0.88, 0x200, 0, true);
            game_.draw_asset(list, "Copyright.bmp", "", cx, cy, intro * 0.88, 0x100, 0, true);
        }

        // 5. Menu plaques: main TitleMenu.ani OR Parfait au Chocolat TitleSubMenu.ani
        double menu_a = intro * std::clamp(menu_fade_ / 12.0, 0.0, 1.0);
        double pulse = 0.5 + 0.5 * std::sin(bg_tick_ * 0.14);
        uint32_t glow_col = (static_cast<uint32_t>(48 + 44 * pulse) << 16)
                          | (static_cast<uint32_t>(44 + 40 * pulse) << 8)
                          | static_cast<uint32_t>(32 + 28 * pulse);

        if (!in_submenu_) {
            for (int i = 0; i < menu_count_; ++i) {
                double by = 320.0 + i * 34.0;
                double bx = 400.0;
                bool hot = (i == hovered_);
                game_.draw_spm(list, "TitleMenu.ani", i, bx, by, menu_a * (hot ? 1.0 : 0.92));
                if (hot)
                    game_.draw_spm(list, "TitleMenu.ani", i, bx, by, menu_a, 0x2000, glow_col);
            }
        } else {
            for (int i = 0; i < 4; ++i) {
                double by = 352.0 + i * 38.0;
                double bx = 400.0;
                bool hot = (i == hovered_);
                game_.draw_spm(list, "TitleSubMenu.ani", i, bx, by, menu_a * (hot ? 1.0 : 0.92));
                if (hot)
                    game_.draw_spm(list, "TitleSubMenu.ani", i, bx, by, menu_a, 0x2000, glow_col);
            }
            // Parfait.exe CTitle::Draw (0x429110): TitlePac.bmp only shown in submenu at (136, 516), 32-frame fade.
            double pac_a = intro * std::clamp(menu_fade_ / 32.0, 0.0, 1.0);
            game_.draw_asset(list, "TitlePac.bmp", "TitlePac-msk.fil", 136.0, 516.0, pac_a);
        }
    }

    void pointer(int type, double x, double y, int button) override {
        if (type == 0) {
            int hit = hit_at(x, y);
            if (hit != hovered_) {
                hovered_ = hit;
                if (hit >= 0) game_.play_system_se(0);
            }
            return;
        }
        if (type != 1) return;
        if (button == 1 && in_submenu_) {
            game_.play_system_se(2);
            in_submenu_ = false;
            hovered_ = 2;
            menu_fade_ = 0;
            return;
        }
        if (button != 0) return;
        int hit = hit_at(x, y);
        if (hit >= 0) {
            hovered_ = hit;
            activate(hit);
        }
    }

    bool key(const std::string& name) override {
        int count = in_submenu_ ? 4 : menu_count_;
        if (name == "Up") {
            hovered_ = hovered_ <= 0 ? count - 1 : hovered_ - 1;
            game_.play_system_se(0);
            return true;
        }
        if (name == "Down") {
            hovered_ = (hovered_ + 1) % count;
            game_.play_system_se(0);
            return true;
        }
        if (name == "Escape" || name == "Back") {
            if (in_submenu_) {
                game_.play_system_se(2);
                in_submenu_ = false;
                hovered_ = 2;
                menu_fade_ = 0;
            }
            return true;
        }
        if (name == "Return" || name == "Enter" || name == "Space") {
            if (hovered_ < 0) hovered_ = 0;
            activate(hovered_);
            return true;
        }
        return false;
    }

private:
    struct Snow { double x, y, vx, vy, alpha; };

    void step_one() {
        if (intro_t_ < 24) {
            ++intro_t_;
            if (intro_t_ == 24 && !intro_voiced_) {
                intro_voiced_ = true;
                game_.play_system_voice(0); // Parfait.exe 0x428704: title call once menu finishes intro
            }
        }
        if (menu_fade_ < 12) ++menu_fade_;
        bg_tick_ += 0.35;
        for (auto& s : snow_) {
            s.x += s.vx;
            s.y += s.vy;
            if (s.y > H + 12.0) { s.y = -12.0; s.x = std::fmod(s.x + 860.0, 860.0); }
            if (s.x < -12.0) s.x += 824.0;
        }
    }

    int hit_at(double px, double py) const {
        if (!in_submenu_) {
            for (int i = 0; i < menu_count_; ++i) {
                double by = 320.0 + i * 34.0;
                if (px >= 320.0 && px < 480.0 && py >= by - 16.0 && py < by + 16.0) return i;
            }
        } else {
            for (int i = 0; i < 4; ++i) {
                double by = 352.0 + i * 38.0;
                if (px >= 280.0 && px < 520.0 && py >= by - 16.0 && py < by + 16.0) return i;
            }
        }
        return -1;
    }

    void activate(int idx) {
        if (in_submenu_) {
            if (idx == 3) {
                game_.play_system_se(2);
                in_submenu_ = false;
                hovered_ = 2;
                menu_fade_ = 0;
                return;
            }
            game_.play_system_se(6); // SystemSE_Start
            game_.play_system_voice(3); // Parfait.exe 0x428e56
            static const char* const kBins[3] = {"reorder1.bin", "reorder2.bin", "reorder3.bin"};
            game_.start_parfait_scenario(kBins[std::clamp(idx, 0, 2)]);
            return;
        }

        // Map main menu index (8-item Re-order vs 7-item original Parfait)
        int logical = idx;
        if (!has_reorder_ && idx >= 2) logical = idx + 1;

        auto back_to_title = [g = &game_] { g->open_parfait_title(false); };
        switch (logical) {
        case 0: // START
            game_.play_system_se(6);
            game_.play_system_voice(3); // Parfait.exe 0x42878c
            game_.start_parfait_scenario("プロローグ.bin");
            break;
        case 1: // LOAD
            game_.play_system_se(1);
            game_.open_sub_screen(static_cast<int>(builtin::OpenLoadMenu), back_to_title);
            break;
        case 2: // Parfait au Chocolat submenu
            game_.play_system_se(1);
            in_submenu_ = true;
            hovered_ = 0;
            menu_fade_ = 0;
            break;
        case 3: // CG MODE
            game_.play_system_se(1);
            game_.open_sub_screen(static_cast<int>(builtin::OpenCgMode), back_to_title);
            break;
        case 4: // MUSIC MODE
            game_.play_system_se(1);
            game_.open_sub_screen(static_cast<int>(builtin::OpenMusicMode), back_to_title);
            break;
        case 5: // REPLAY MODE
            game_.play_system_se(1);
            game_.open_sub_screen(static_cast<int>(builtin::OpenReplayMode), back_to_title);
            break;
        case 6: // CONFIG
            game_.play_system_se(1);
            game_.open_sub_screen(static_cast<int>(builtin::OpenConfig), back_to_title);
            break;
        case 7: // EXIT
            game_.play_system_se(1);
            game_.confirm(8, [g = &game_] {
                g->play_system_voice(14); // Parfait.exe 0x428979
                g->engine().save_global();
                Json q = Json::object();
                q["Op"] = "quit";
                g->request(q);
            });
            break;
        }
    }

    int menu_count_ = 8;
    bool has_reorder_ = false;
    bool has_bg2_ = false;
    bool has_snow_ = false;
    bool in_submenu_ = false;
    int hovered_ = -1;
    int intro_t_ = 0;
    bool intro_voiced_ = false;
    int menu_fade_ = 12;
    int64_t stepped_ = -1;
    double bg_tick_ = 0;
    std::array<Snow, 24> snow_{};
};

// =============================================================================
// Parfait ~Chocolat Second Brew~ Re-order (2005) — Authentic CSelectMap (0x4239f0)
// =============================================================================
// Rebuilt from Parfait.exe CSelectMap_Init_004239f0, CSelectMapItem::Init (0x41eec0),
// CSelectMapItem::Draw (0x41f2f0), Hover (0x41f660), HitTest (0x41f780), CSelectMapTitle (0x424050).
class ParfaitSelectMapScreen : public GameScreen {
public:
    ParfaitSelectMapScreen(Game& game, const std::vector<Choice>& choices, bool is_map, std::function<void(int)> pick)
        : GameScreen(game), choices_(choices), is_map_(is_map), pick_(std::move(pick)) {
        slots_ = game_.engine().scene().parfait_map_slots;
        // Fallback if invoked without parfait_map_slots
        if (slots_.size() < 4) {
            slots_.resize(4);
            for (size_t i = 0; i < choices_.size() && i < 4; ++i) {
                slots_[i].slot_event = static_cast<int>(i);
                slots_[i].result_value = choices_[i].value;
                slots_[i].enabled = true;
                slots_[i].seen = true;
                slots_[i].title = choices_[i].text;
            }
        }
        // Parfait.exe 0x41f190: cmp [0xe99c20], 2 (Tuesday uses SelectMapB.ani + SelectMapName anim 1)
        use_map_b_ = (game_.engine().scene().date_weekday == 2);
        has_map_art_ = game_.engine().load_spm(map_ani()) != nullptr;
    }

    void draw(DrawList& list) override {
        int64_t frame = game_.now() * 60 / 1000;
        if (stepped_ < 0) stepped_ = frame;
        for (; stepped_ < frame; ++stepped_) {
            // 8-frame decelerating intro (0x423f70: step = 8..1, sum = 36)
            if (intro_step_ < 8) {
                intro_acc_ += 8 - intro_step_;
                ++intro_step_;
            }
            for (int i = 0; i < 4; ++i) {
                int target = (i == hovered_ && slots_[i].enabled) ? 6 : 0;
                if (hover_t_[i] < target) ++hover_t_[i];
                else if (hover_t_[i] > target) --hover_t_[i];
            }
            ++tick_;
        }
        double a = std::clamp(intro_acc_ / 36.0, 0.0, 1.0);

        // SelectMapTitle.ani (+ SelectMapTitle-msk.fil auto-loaded by Engine::pieces) at (400, 100),
        // sliding horizontally from 400 - 40 to 400 with alpha c/36 (0x423f70 / 0x424050).
        double title_x = 400.0 - 40.0 * (1.0 - a);
        game_.draw_spm(list, "SelectMapTitle.ani", 0, title_x, 100.0, a);

        if (!has_map_art_) return;
        const char* ani = map_ani();
        const SpmFile* map_spm = game_.engine().load_spm(ani);
        int name_base = use_map_b_ ? 4 : 0;

        // Diamond coordinates from Parfait.exe 0x478ef8:
        //   slot 0 = (400, 240) top, slot 1 = (620, 350) right, slot 2 = (400, 460) bottom, slot 3 = (180, 350) left
        for (int i = 0; i < 4; ++i) {
            double cx = kDiamond[i][0], cy = kDiamond[i][1];
            const auto& sl = slots_[i];
            int fi = anim_step_frame(map_spm, 0, i);
            if (!sl.enabled) {
                // 0x41f306..0x41f336: locked slot drawn darkened (blit 0x10, alpha 0x60 = 96/256), no icons.
                game_.draw_spm(list, ani, fi, cx, cy, (0x60 / 256.0) * a, 0x10);
                continue;
            }
            // Normal / hovered diorama (0x41f337..0x41f35a)
            game_.draw_spm(list, ani, fi, cx, cy, a);
            if (hover_t_[i] > 0) {
                double hb = (hover_t_[i] / 6.0) * 0.25 * a;
                game_.draw_spm(list, ani, fi, cx, cy, hb, 0x100);
            }

            // Character icons (0x41f35f..0x41f5ea): SelectMapIcon.ani
            // anim 1 frame 0 (= frame 6) additive halo (blit 0x100) + anim 0 frame (char - 1).
            if (sl.char0 >= 1) {
                auto draw_icon = [&](int ch, double ix, double iy) {
                    if (ch < 1 || ch > 6) return;
                    game_.draw_spm(list, "SelectMapIcon.ani", 6, ix, iy, a, 0x100);
                    game_.draw_spm(list, "SelectMapIcon.ani", ch - 1, ix, iy, a);
                };
                if (sl.char1 < 1) {
                    draw_icon(sl.char0, cx, cy);
                } else {
                    draw_icon(sl.char0, cx - 32.0, cy);
                    draw_icon(sl.char1, cx + 32.0, cy);
                }
            }
        }

        // Hover overlay (0x41f660): draw SelectMapName.ani at (cx, cy + 60) ONLY for hovered slot,
        // and event title tooltip at (cx, cy - 30) ONLY when seen (status 2/3) or route mode.
        if (hovered_ >= 0 && hovered_ < 4) {
            double cx = kDiamond[hovered_][0], cy = kDiamond[hovered_][1];
            const auto& sl = slots_[hovered_];
            game_.draw_spm(list, "SelectMapName.ani", name_base + hovered_, cx, cy + 60.0, a);
            if (sl.enabled && sl.seen && !sl.title.empty()) {
                TextStyle ts = style(16, 15);
                ts.top = 0xFFFFFFC0u;
                ts.bottom = 0xFFFFE890u;
                double tw = text_width(utf8_to_utf32(sl.title), ts);
                double tx = std::clamp(cx - tw * 0.5, 16.0, W - tw - 16.0);
                double ty = cy - 30.0;
                game_.fill(list, tx - 10, ty - 4, tw + 20, 24,
                           (static_cast<uint32_t>(a * 200) << 24) | 0x0A2410u);
                draw_text(list, sl.title, ts, tx, ty, a);
            }
        }
    }

    void pointer(int type, double x, double y, int button) override {
        if (type == 0) {
            int hit = hit_at(x, y);
            if (hit != hovered_) {
                hovered_ = hit;
                if (hit >= 0) game_.play_system_se(0);
            }
            return;
        }
        if (type == 1 && button == 0) {
            int hit = hit_at(x, y);
            if (hit >= 0 && hit < 4) try_choose(hit);
        }
    }

    bool key(const std::string& name) override {
        if (name == "Up" || name == "Left") {
            hovered_ = hovered_ <= 0 ? 3 : hovered_ - 1;
            game_.play_system_se(0);
            return true;
        }
        if (name == "Down" || name == "Right") {
            hovered_ = (hovered_ + 1) % 4;
            game_.play_system_se(0);
            return true;
        }
        if (name == "Return" || name == "Enter" || name == "Space") {
            if (hovered_ >= 0 && hovered_ < 4) try_choose(hovered_);
            return true;
        }
        return false;
    }

private:
    static constexpr double kDiamond[4][2] = {{400, 240}, {620, 350}, {400, 460}, {180, 350}}; // 0x478ef8

    const char* map_ani() const { return use_map_b_ ? "SelectMapB.ani" : "SelectMapA.ani"; }

    static int anim_step_frame(const SpmFile* spm, int anim, int step) {
        if (spm && anim >= 0 && anim < static_cast<int>(spm->animations.size())) {
            const auto& st = spm->animations[anim].steps;
            if (step >= 0 && step < static_cast<int>(st.size())) return st[step].frame;
        }
        return step;
    }

    int hit_at(double px, double py) const {
        const char* ani = map_ani();
        const SpmFile* map_spm = game_.engine().load_spm(ani);
        // Check from bottom-most to top-most (reverse draw order: 3, 2, 1, 0) using real .ani bounds.
        for (int i = 3; i >= 0; --i) {
            double cx = kDiamond[i][0], cy = kDiamond[i][1];
            int fi = anim_step_frame(map_spm, 0, i);
            double x0 = -117, y0 = -98, x1 = 117, y1 = 62;
            game_.spm_rect(ani, fi, x0, y0, x1, y1);
            if (px >= cx + x0 && px < cx + x1 && py >= cy + y0 && py < cy + y1) return i;
        }
        return -1;
    }

    void try_choose(int idx) {
        if (idx < 0 || idx >= 4) return;
        if (!slots_[idx].enabled) {
            game_.play_system_se(3); // 0x423ae0:1278: locked slot error SE
            return;
        }
        game_.play_system_se(1);
        int val = slots_[idx].result_value;
        auto cb = std::move(pick_);
        close();
        if (cb) cb(val);
    }

    std::vector<Choice> choices_;
    std::vector<SceneState::ParfaitMapSlot> slots_;
    bool is_map_ = true;
    bool use_map_b_ = false;
    bool has_map_art_ = false;
    std::function<void(int)> pick_;
    int hovered_ = -1;
    int intro_step_ = 0;
    int intro_acc_ = 0;
    int hover_t_[4] = {};
    int64_t stepped_ = -1;
    int64_t tick_ = 0;
};

// =============================================================================
// Parfait ~Chocolat Second Brew~ Re-order (2005) — Authentic CDayEffect (0x019)
// =============================================================================
// Plays the daily eyecatch: DayEffectBG01..17.bmp + DayEffectFrame.ani (top/bottom café ribbons)
// + DayEffectStand01A..05D.ani + DayEffectName.ani + DayWindow.ani date plaque.
// Click, Enter, or Skip ends it immediately.
class ParfaitDayEffectScreen : public GameScreen {
public:
    explicit ParfaitDayEffectScreen(Game& game) : GameScreen(game) {
        const SceneState& sc = game_.engine().scene();
        int idx = std::max(1, ((sc.date_day > 0 ? sc.date_day : 1) - 1) % 17 + 1);
        snprintf(bg_file_, sizeof(bg_file_), "DayEffectBG%02d.bmp", idx);
        int heroine = (idx - 1) % 5 + 1;
        char variant = static_cast<char>('A' + ((idx - 1) % 4));
        snprintf(stand_file_, sizeof(stand_file_), "DayEffectStand%02d%c.ani", heroine, variant);
        name_frame_ = heroine - 1;
    }

    void draw(DrawList& list) override {
        int64_t frame = game_.now() * 60 / 1000;
        if (stepped_ < 0) stepped_ = frame;
        for (; stepped_ < frame; ++stepped_) ++tick_;

        constexpr int FadeIn = 20, Hold = 90, FadeOut = 20, Total = FadeIn + Hold + FadeOut;
        if (tick_ >= Total) {
            close();
            return;
        }
        double a = tick_ < FadeIn ? (tick_ / static_cast<double>(FadeIn))
                 : tick_ < FadeIn + Hold ? 1.0
                 : (Total - tick_) / static_cast<double>(FadeOut);
        double slide = tick_ < FadeIn ? (1.0 - tick_ / static_cast<double>(FadeIn)) : 0.0;

        game_.fill(list, 0, 0, W, H, static_cast<uint32_t>(a * 255) << 24);
        game_.draw_asset(list, bg_file_, "", 0, 0, a);

        // Heroine stand sliding in on the right
        if (game_.engine().load_spm(stand_file_))
            game_.draw_spm(list, stand_file_, 0, 560.0 + slide * 80.0, 46.0, a);

        // Top and bottom DayEffectFrame.ani ribbons
        if (game_.engine().load_spm("DayEffectFrame.ani")) {
            game_.draw_spm(list, "DayEffectFrame.ani", 0, 0, -35.0 * slide, a);
            game_.draw_spm(list, "DayEffectFrame.ani", 1, 0, 568.0 + 32.0 * slide, a);
        }

        // Heroine name banner
        if (game_.engine().load_spm("DayEffectName.ani"))
            game_.draw_spm(list, "DayEffectName.ani", name_frame_, 380.0 - slide * 60.0, 520.0, a);

        // Date plaque centered on left
        if (const SpmFile* dw = game_.engine().load_spm("DayWindow.ani"); dw && dw->frames.size() >= 21) {
            const SceneState& sc = game_.engine().scene();
            double dx = 72.0, dy = 240.0;
            game_.draw_spm(list, "DayWindow.ani", 0, dx, dy, a);
            if (sc.date_month > 0 || sc.date_day > 0) {
                std::vector<int> glyphs;
                auto push_num = [&](int v) {
                    if (v >= 10) glyphs.push_back(1 + ((v / 10) % 10));
                    glyphs.push_back(1 + (v % 10));
                };
                push_num(sc.date_month);
                glyphs.push_back(12); // 月
                push_num(sc.date_day);
                glyphs.push_back(13); // 日
                double cx = dx + 28.0, cy = dy + 28.0;
                for (int g : glyphs) {
                    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
                    double w = game_.spm_rect("DayWindow.ani", g, x0, y0, x1, y1) ? (x1 - x0) : 14.0;
                    game_.draw_spm(list, "DayWindow.ani", g, cx - x0, cy, a);
                    cx += w + 1.0;
                }
                int wd = 14 + ((std::clamp(sc.date_weekday, 0, 6) + 6) % 7);
                double wx0 = 0, wy0 = 0, wx1 = 0, wy1 = 0;
                game_.spm_rect("DayWindow.ani", wd, wx0, wy0, wx1, wy1);
                game_.draw_spm(list, "DayWindow.ani", wd, cx + 6.0 - wx0, cy, a);
            }
        }
    }

    void pointer(int type, double, double, int button) override {
        if (type == 1 && (button == 0 || button == 1)) close();
    }

    bool key(const std::string& name) override {
        if (name == "Return" || name == "Enter" || name == "Space" || name == "Escape") {
            close();
            return true;
        }
        return false;
    }

private:
    char bg_file_[32]{};
    char stand_file_[32]{};
    int name_frame_ = 0;
    int64_t stepped_ = -1;
    int64_t tick_ = 0;
};

std::unique_ptr<GameScreen> make_parfait_title_screen(Game& game) {
    return std::make_unique<ParfaitTitleScreen>(game);
}

std::unique_ptr<GameScreen> make_parfait_select_map_screen(Game& game, const std::vector<Choice>& choices, bool is_map,
                                                           std::function<void(int)> pick) {
    return std::make_unique<ParfaitSelectMapScreen>(game, choices, is_map, std::move(pick));
}

std::unique_ptr<GameScreen> make_parfait_day_effect_screen(Game& game) {
    return std::make_unique<ParfaitDayEffectScreen>(game);
}

} // namespace nexas
