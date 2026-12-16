// Parfait (2005) screens read from Parfait.exe: the title (CTitle), the map / route select and the day effect.
#include "game.h"
#include "ui/ui_shared.h"
#include "opcodes.h"
#include "text.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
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

        // Parfait.exe CTitleBG::Init (0x429330..0x42944a): GetLocalTime selects day (6..18) TitleBG01.bmp
        // vs night TitleBG02.bmp with NO crossfade, and only spawns 100 snowflakes when wDay == 25.
        std::time_t now_t = std::time(nullptr);
        std::tm local_tm{};
#ifdef _WIN32
        localtime_s(&local_tm, &now_t);
#else
        localtime_r(&now_t, &local_tm);
#endif
        bool night = local_tm.tm_hour < 6 || local_tm.tm_hour > 18;
        bg_file_ = (night && game_.engine().find("TitleBG02.bmp", {"System"}).valid()) ? "TitleBG02.bmp" : "TitleBG01.bmp";
        snow_enabled_ = (local_tm.tm_mday == 25) && game_.engine().load_spm("TitleSnow.ani") != nullptr;

        if (snow_enabled_) {
            snow_.resize(100);
            for (auto& s : snow_) {
                s.x = static_cast<double>(rng() % 800);
                s.y = static_cast<double>(rng() % 600);
                s.speed = static_cast<int>(rng() % 0xc0) + 0x40;
                s.alpha = 256;
            }
        }
        init_buttons(false, true);

        // Parfait.exe CTitle_Init_00428490 line 693: DAT_00e99bd8 = 5; play Title BGM row 5 if silent.
        if (!game_.bgm_playing()) game_.play_bgm_row(5);
    }

    void draw(DrawList& list) override {
        int64_t frame = game_.now() * 60 / 1000;
        if (stepped_ < 0) stepped_ = frame;
        for (; stepped_ < frame; ++stepped_) {
            step_one();
            // The fade after START ended: starting the scenario resets Game::screen_, which
            // deletes this screen. Nothing of it may be touched after (it read the freed
            // bg_file_ in draw_asset_cropped: the crash makoroviz reported).
            if (launch_) {
                finish_pending_scenario();
                return;
            }
        }

        double intro = std::clamp(intro_t_ / 24.0, 0.0, 1.0);
        // 1. Panoramic background (CTitleBG::Update 0x429519: linear -1 px per 5 frames, 0 -> 720, no crossfade)
        game_.draw_asset_cropped(list, bg_file_, bg_pan_, 0, W, H, 0, 0, 1.0);

        // 2. Drifting snow particles (TitleSnow.ani — only on day 25, CTitleBG 0x4293ab / 0x429640)
        if (snow_enabled_) {
            for (const auto& s : snow_) {
                double sc = s.speed / 256.0;
                double a = (s.alpha / 256.0) * intro;
                if (a <= 0.0) continue;
                size_t before = list.items.size();
                game_.draw_spm(list, "TitleSnow.ani", 0, s.x, s.y, a, 0x80);
                for (size_t k = before; k < list.items.size(); ++k) {
                    DrawItem& it = list.items[k];
                    it.x = static_cast<float>(s.x + (it.x - s.x) * sc);
                    it.y = static_cast<float>(s.y + (it.y - s.y) * sc);
                    it.w = static_cast<float>(it.w * sc);
                    it.h = static_cast<float>(it.h * sc);
                }
            }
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

        // 5. Menu plaques: CTitleMenu (0x429cb3..0x429ef2) & CTitleSubMenu (0x4287d5: y=388+i*34)
        // Full 100% alpha base + pure additive 0x100 hover overlay ramping ±32/256 per frame.
        const char* ani = in_submenu_ ? "TitleSubMenu.ani" : "TitleMenu.ani";
        int count = in_submenu_ ? 4 : menu_count_;
        for (int i = 0; i < count; ++i) {
            const Btn& b = btns_[i];
            if (b.alpha <= 0) continue;
            double ba = std::clamp(b.alpha / 256.0, 0.0, 1.0);
            game_.draw_spm(list, ani, i, b.x, b.y, ba);
            if (b.hover > 0)
                game_.draw_spm(list, ani, i, b.x, b.y, ba * (b.hover / 256.0), 0x100);
        }
        if (in_submenu_) {
            // Parfait.exe CTitle::Draw (0x429110): TitlePac.bmp only shown in submenu at (136, 516), 32-frame fade.
            double pac_a = intro * std::clamp(menu_fade_ / 32.0, 0.0, 1.0);
            game_.draw_asset(list, "TitlePac.bmp", "TitlePac-msk.fil", 136.0, 516.0, pac_a);
        }

        // 6. Black fade-out when launching a scenario (CTitle_Sub_00429260: 2000 ms fade + BGM fade)
        if (!pending_scenario_.empty()) {
            double fa = std::clamp(exit_fade_ / 120.0, 0.0, 1.0);
            uint32_t col = (static_cast<uint32_t>(std::lround(fa * 255.0)) << 24);
            game_.fill(list, 0, 0, W, H, col);
        }
    }

    void pointer(int type, double x, double y, int button) override {
        if (!pending_scenario_.empty()) {
            if (type == 1 && button == 0) finish_pending_scenario();
            return;
        }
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
            switch_submenu(false, 2);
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
        if (!pending_scenario_.empty()) {
            if (name == "Return" || name == "Enter" || name == "Space") finish_pending_scenario();
            return true;
        }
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
                switch_submenu(false, 2);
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
    bool launch_ = false;
    struct Snow { double x = 0, y = 0; int speed = 0x80, alpha = 256; };
    struct Btn {
        double base_x = 400.0, base_y = 320.0;
        double x = 400.0, y = 320.0;
        int delay = 0, step = 0, c = 0, alpha = 0, hover = 0;
        bool slide_h = false;
        int dir = 1;
    };

    uint32_t rng() {
        rng_seed_ = rng_seed_ * 1103515245u + 12345u;
        return (rng_seed_ >> 16) & 0x7fffu;
    }

    void init_buttons(bool submenu, bool vertical_intro) {
        int count = submenu ? 4 : menu_count_;
        for (int i = 0; i < count; ++i) {
            Btn& b = btns_[i];
            b.base_x = 400.0;
            b.base_y = submenu ? (388.0 + i * 34.0) : (320.0 + i * 34.0);
            b.delay = vertical_intro ? i * 4 : i * 2;
            b.step = vertical_intro ? 32 : 16;
            b.c = 0;
            b.alpha = 0;
            b.hover = 0;
            b.slide_h = !vertical_intro;
            b.dir = (i & 1) ? 1 : -1;
            b.x = vertical_intro ? b.base_x : (b.base_x + b.dir * 64.0);
            b.y = vertical_intro ? (b.base_y + 128.0) : b.base_y;
        }
    }

    void switch_submenu(bool sub, int hover_idx) {
        in_submenu_ = sub;
        hovered_ = hover_idx;
        menu_fade_ = 0;
        init_buttons(sub, false);
    }

    void begin_scenario(const std::string& bin) {
        pending_scenario_ = bin;
        exit_fade_ = 0;
        game_.stop_bgm(2000); // Parfait.exe CTitle_Sub_00429260: BGM fade-out 2000 ms
    }

    void finish_pending_scenario() {
        std::string bin = std::move(pending_scenario_);
        pending_scenario_.clear();
        game_.start_parfait_scenario(bin);
    }

    void step_one() {
        if (!pending_scenario_.empty()) {
            if (++exit_fade_ >= 120) { launch_ = true; return; } // draw() starts it, last
        }
        if (intro_t_ < 24) ++intro_t_;
        if (menu_fade_ < 32) ++menu_fade_;
        // CTitleBG::Update (0x429519): linear -1 px per 5 frames from 0 to 720.
        if (++bg_pan_tick_ >= 5) {
            bg_pan_tick_ = 0;
            if (bg_pan_ < 720.0) bg_pan_ = std::min(720.0, bg_pan_ + 1.0);
            else bg_pan_ = 0.0;
        }
        // CTitleBG snow (0x42954d / 0x429640): drift (-speed/4, speed*2)/256, fade-in +4/f, spawn every 5f.
        if (snow_enabled_) {
            if (++snow_spawn_tick_ >= 5) {
                snow_spawn_tick_ = 0;
                if (snow_.size() < 160) {
                    Snow ns;
                    ns.x = static_cast<double>(rng() % 850);
                    ns.y = -8.0;
                    ns.speed = static_cast<int>(rng() % 0xc0) + 0x40;
                    ns.alpha = 0;
                    snow_.push_back(ns);
                }
            }
            for (auto& s : snow_) {
                s.x -= (s.speed >> 2) / 256.0;
                s.y += (s.speed * 2) / 256.0;
                if (s.alpha < 256) s.alpha = std::min(256, s.alpha + 4);
                if (s.y > H + 12.0 || s.x < -16.0) {
                    s.x = static_cast<double>(rng() % 850);
                    s.y = -8.0;
                    s.speed = static_cast<int>(rng() % 0xc0) + 0x40;
                    s.alpha = 0;
                }
            }
        }
        // CTitleMenu::Update (0x429cb3..0x429d22): intro rise (+128->0 over 32f decel total 528) or
        // horizontal submenu slide (±64->0 over 16f decel total 136), plus hover ramp ±32/f.
        int count = in_submenu_ ? 4 : menu_count_;
        bool all_in = true;
        for (int i = 0; i < count; ++i) {
            Btn& b = btns_[i];
            if (b.delay > 0) {
                --b.delay;
                all_in = false;
            } else if (b.step > 0) {
                b.c += b.step--;
                int total = b.slide_h ? 136 : 528;
                b.alpha = std::clamp(b.c * 256 / total, 0, 256);
                if (b.slide_h) {
                    b.x = b.base_x + b.dir * (64.0 - 64.0 * b.c / total);
                    b.y = b.base_y;
                } else {
                    b.x = b.base_x;
                    b.y = b.base_y + (128.0 - 128.0 * b.c / total);
                }
                if (b.step > 0) all_in = false;
            } else {
                b.x = b.base_x, b.y = b.base_y, b.alpha = 256;
            }
            bool hot = (i == hovered_) && pending_scenario_.empty();
            b.hover = std::clamp(b.hover + (hot ? 32 : -32), 0, 256);
        }
        if (all_in && !intro_voiced_) {
            intro_voiced_ = true;
            game_.play_system_voice(0); // Parfait.exe 0x428703: title call once all buttons finish intro
        }
    }

    int hit_at(double px, double py) const {
        if (!in_submenu_) {
            for (int i = 0; i < menu_count_; ++i) {
                double by = 320.0 + i * 34.0;
                if (px >= 320.0 && px < 480.0 && py >= by - 16.0 && py < by + 16.0) return i;
            }
        } else {
            // Parfait.exe 0x4287d5: TitleSubMenu y = 388 + i * 34 (388, 422, 456, 490)
            for (int i = 0; i < 4; ++i) {
                double by = 388.0 + i * 34.0;
                if (px >= 280.0 && px < 520.0 && py >= by - 16.0 && py < by + 16.0) return i;
            }
        }
        return -1;
    }

    void activate(int idx) {
        if (in_submenu_) {
            if (idx == 3) {
                game_.play_system_se(2);
                switch_submenu(false, 2);
                return;
            }
            game_.play_system_se(6); // SystemSE_Start
            game_.play_system_voice(3); // Parfait.exe 0x428e4f
            static const char* const kBins[3] = {"reorder1.bin", "reorder2.bin", "reorder3.bin"};
            begin_scenario(kBins[std::clamp(idx, 0, 2)]);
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
            begin_scenario("プロローグ.bin");
            break;
        case 1: // LOAD
            game_.play_system_se(1);
            game_.play_system_voice(8); // Parfait.exe 0x428868
            game_.open_sub_screen(static_cast<int>(builtin::OpenLoadMenu), back_to_title);
            break;
        case 2: // Parfait au Chocolat submenu
            game_.play_system_se(1);
            switch_submenu(true, 0);
            break;
        case 3: // CG MODE
            game_.play_system_se(1);
            game_.stop_bgm(833); // Parfait.exe 0x4288c8: fade BGM 50f (833 ms)
            game_.open_sub_screen(static_cast<int>(builtin::OpenCgMode), back_to_title);
            break;
        case 4: // MUSIC MODE
            game_.play_system_se(1);
            game_.stop_bgm(833);
            game_.open_sub_screen(static_cast<int>(builtin::OpenMusicMode), back_to_title);
            break;
        case 5: // REPLAY MODE
            game_.play_system_se(1);
            game_.stop_bgm(833);
            game_.open_sub_screen(static_cast<int>(builtin::OpenReplayMode), back_to_title);
            break;
        case 6: // CONFIG
            game_.play_system_se(1);
            game_.play_system_voice(10); // Parfait.exe 0x4288fe
            game_.open_sub_screen(static_cast<int>(builtin::OpenConfig), back_to_title);
            break;
        case 7: // EXIT
            game_.play_system_se(1);
            game_.confirm(8, [g = &game_] { g->begin_exit(); });
            break;
        }
    }

    int menu_count_ = 8;
    bool has_reorder_ = false;
    std::string bg_file_ = "TitleBG01.bmp";
    bool snow_enabled_ = false;
    bool in_submenu_ = false;
    int hovered_ = -1;
    int intro_t_ = 0;
    bool intro_voiced_ = false;
    int menu_fade_ = 32;
    int64_t stepped_ = -1;
    double bg_pan_ = 0.0;
    int bg_pan_tick_ = 0;
    int snow_spawn_tick_ = 0;
    uint32_t rng_seed_ = 0x50415246u;
    std::vector<Snow> snow_;
    std::array<Btn, 8> btns_{};
    std::string pending_scenario_;
    int exit_fade_ = 0;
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
// Rebuilt from Parfait.exe 0x409360 (Init), 0x409470 (Update, states 0..4), 0x409770 (Draw),
// 0x409a00 (200x150 water sim), 0x409a80 (cosine drop radius 4), 0x409b50/0x409bd0 (20-piece
// DayEffectFrame.ani), 0x409c90/0x409d50 (DayEffectStand), 0x409d90/0x409ee0 (DayEffectName/String).
class ParfaitDayEffectScreen : public GameScreen {
public:
    explicit ParfaitDayEffectScreen(Game& game) : GameScreen(game) {
        const SceneState& sc = game_.engine().scene();
        int route_choice = game_.engine().vm().read_sys_var(0); // DAT_00e994b0
        route_ = game_.engine().vm().read_sys_var(19);          // DAT_00e994fc
        rng_seed_ = static_cast<uint32_t>(game_.now() ^ (sc.date_month * 131 + sc.date_day * 37 + route_ * 17 + 0x504152u));

        // 0x4093ae..0x4093ef: DayEffectBG17.bmp if route_choice != 0, else random DayEffectBG01..16.bmp.
        int bg_idx = route_choice != 0 ? 17 : static_cast<int>(rng() % 16) + 1;
        snprintf(bg_file_, sizeof(bg_file_), "DayEffectBG%02d.bmp", bg_idx);

        // 0x409c90: Heroine route (route_ > 0) loads DayEffectStand%02d%c.ani (A..D) at (240, 600 - h)
        // and DayEffectName.ani frame (route_ - 1) at (650, 540).
        if (route_ > 0) {
            char variant = static_cast<char>('A' + (rng() % 4));
            snprintf(stand_file_, sizeof(stand_file_), "DayEffectStand%02d%c.ani", route_, variant);
            if (const SpmFile* st = game_.engine().load_spm(stand_file_); st && !st->frames.empty()) {
                double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
                if (game_.spm_rect(stand_file_, 0, x0, y0, x1, y1)) stand_y_ = 600.0 - (y1 - y0);
            }
            name_frame_ = route_ - 1;
        }
        group_id_ = game_.next_group_id();
        std::memset(game_.day_water_buf(), 0, sizeof(int32_t) * 200 * 150);
    }

    void draw(DrawList& list) override {
        int64_t frame = game_.now() * 60 / 1000;
        if (stepped_ < 0) stepped_ = frame;
        for (; stepped_ < frame && !done_; ++stepped_) step_one();
        if (done_) return;

        if (state_ == 0) {
            game_.fill(list, 0, 0, W, H, 0xFF000000u);
            draw_baked_content(list, alpha_ / 256.0, 0.0, 0.0);
        } else if (state_ == 1) {
            draw_baked_content(list, 1.0, stand_alpha_ / 256.0, 0.0);
            draw_frame_pieces(list, frame_alpha_ / 256.0);
        } else if (state_ == 2) {
            draw_baked_content(list, 1.0, 1.0, str_alpha_ / 256.0);
            draw_frame_pieces(list, 1.0);
        } else {
            // States 3 & 4 (0x4097cd / 0x4098d3): BG + Stand + Date/Name baked into offscreen group
            // modulated by the 200x150 water heightfield (BlendDayWater), with 20-piece frame on top.
            DrawItem& begin = list.add(DrawKind::GroupBegin);
            begin.texture = group_id_;
            begin.opacity = 1.0f;
            begin.aux = Game::ExeBlend | (Game::BlendDayWater << 24);
            int fade_a = (state_ == 3) ? 256 : std::clamp(alpha_, 0, 256);
            begin.aux2 = (fade_a << 16) | (water_tick_ & 0xffff);
            draw_baked_content(list, 1.0, 1.0, 1.0);
            list.add(DrawKind::GroupEnd);
            draw_frame_pieces(list, frame_alpha_ / 256.0);
        }
    }

    void pointer(int type, double x, double y, int button) override {
        mx_ = x;
        my_ = y;
        if (type == 1) {
            if (button == 0 && state_ == 3) want_exit_ = true;
            else if (button == 1) {
                mouse_ripple_ = true;
                if (state_ == 3) drop_ripple(static_cast<int>(x) >> 2, static_cast<int>(y) >> 2);
            }
        } else if (type == 2) {
            mouse_ripple_ = false;
        }
    }

    bool key(const std::string& name) override {
        if (name == "Return" || name == "Enter" || name == "Space" || name == "Escape" ||
            name == game_.settings().key(Settings::KeyA)) {
            if (state_ == 3) want_exit_ = true;
            return true;
        }
        return false;
    }

private:
    static constexpr int WaterW = 200, WaterH = 150;

    uint32_t rng() {
        rng_seed_ = rng_seed_ * 1103515245u + 12345u;
        return (rng_seed_ >> 16) & 0x7fffu;
    }

    // Parfait.exe 0x409a80: cosine drop of radius 4 into velocity buffer (val += (cos(r*pi/4)+1)*6144).
    void drop_ripple(int cx, int cy) {
        if (cx <= 3 || cx >= WaterW - 4 || cy <= 3 || cy >= WaterH - 4) return;
        for (int dx = -4; dx < 4; ++dx) {
            for (int dy = -4; dy < 4; ++dy) {
                int r2 = dx * dx + dy * dy;
                if (r2 < 16) {
                    int add = static_cast<int>((std::cos(std::sqrt(static_cast<double>(r2)) * 0.7853975) + 1.0) * 6144.0);
                    vel_[(cy + dy) * WaterW + (cx + dx)] += add;
                }
            }
        }
    }

    // Parfait.exe 0x409a00: 200x150 water wave step (interior x=7..192, y=7..142, damping v -= v>>5).
    void step_water() {
        for (int y = 7; y < 7 + 0x88; ++y) {
            int row = y * WaterW;
            for (int x = 7; x < 7 + 0xba; ++x) {
                int idx = row + x;
                int c = cur_[idx];
                int next = ((prev_[idx - WaterW] + prev_[idx - 1] + c * 4 + cur_[idx + 1] + cur_[idx + WaterW]) >> 3) + vel_[idx];
                prev_[idx] = c;
                next -= (next >> 5);
                vel_[idx] = next - c;
                cur_[idx] = next;
            }
        }
        std::memcpy(game_.day_water_buf(), cur_.data(), sizeof(int32_t) * WaterW * WaterH);
        ++water_tick_;
    }

    void step_one() {
        if (game_.is_skip_mode() && state_ < 3) {
            state_ = 3;
            alpha_ = stand_alpha_ = frame_alpha_ = str_alpha_ = 256;
            timer_ = 0;
        }
        switch (state_) {
        case 0:
            alpha_ += 16;
            if (alpha_ >= 256) { state_ = 1; alpha_ = 256; timer_ = 0; stand_alpha_ = frame_alpha_ = 0; }
            break;
        case 1:
            stand_alpha_ = std::min(256, stand_alpha_ + 16);
            frame_alpha_ = std::min(256, frame_alpha_ + 16);
            if (++timer_ >= 16) { state_ = 2; timer_ = 0; str_alpha_ = 0; }
            break;
        case 2:
            str_alpha_ = std::min(256, str_alpha_ + 16);
            if (++timer_ >= 16) { state_ = 3; timer_ = 0; drops_ = 0; }
            break;
        case 3:
            if (timer_ == 0) {
                drop_ripple(static_cast<int>(rng() % WaterW), static_cast<int>(rng() % WaterH));
                timer_ = 32;
                ++drops_;
            } else {
                --timer_;
            }
            step_water();
            // 0x409470:1403-1404: exit on click, key, skip, or AutoMode after 6 drops.
            if (want_exit_ || game_.is_skip_mode() || (game_.is_auto_mode() && drops_ >= 6)) {
                state_ = 4;
                alpha_ = 256;
                frame_alpha_ = 256;
            } else if (mouse_ripple_ && (timer_ % 6 == 0)) {
                drop_ripple(static_cast<int>(mx_) >> 2, static_cast<int>(my_) >> 2);
            }
            break;
        case 4:
            step_water();
            alpha_ -= 16;
            frame_alpha_ = std::max(0, frame_alpha_ - 16);
            if (alpha_ <= 0) {
                done_ = true;
                close();
            }
            break;
        }
    }

    int ani_step_frame(const char* file, int anim, int step) const {
        const SpmAnimation* a = game_.engine().spm_animation(file, anim);
        if (!a || step < 0 || step >= static_cast<int>(a->steps.size())) return -1;
        return a->steps[step].frame;
    }

    void draw_ani_step(DrawList& list, const char* file, int anim, int step, double x, double y, double a) {
        int f = ani_step_frame(file, anim, step);
        if (f >= 0) game_.draw_spm(list, file, f, x, y, a);
    }

    // Draws BG + optional heroine stand + DayEffectName / DayEffectString (baked into water surface in state 3/4).
    void draw_baked_content(DrawList& list, double bg_a, double stand_a, double str_a) {
        game_.draw_asset(list, bg_file_, "", 0, 0, bg_a);
        if (route_ > 0 && stand_a > 0.0 && stand_file_[0] != '\0') {
            draw_ani_step(list, stand_file_, 0, 0, 240.0, stand_y_, stand_a); // 0x409d22: x=0xf0, y=600-h
        }
        if (str_a <= 0.0) return;
        int str_a256 = std::clamp(static_cast<int>(std::lround(str_a * 256.0)), 0, 256);
        int slide = (256 - str_a256) >> 4; // 0x409ee0:1554
        if (route_ > 0) {
            draw_ani_step(list, "DayEffectName.ani", 0, name_frame_, 0x28a - slide, 0x21c, str_a); // (650, 540)
            return;
        }
        // Common route (0x409ee0:1572-1615): DayEffectString.ani centered at y=300.
        const SceneState& sc = game_.engine().scene();
        int m = std::max(0, sc.date_month);
        int d = std::max(0, sc.date_day);
        int wd = std::clamp(sc.date_weekday, 0, 6);
        if (d / 10 == 0) {
            draw_ani_step(list, "DayEffectString.ani", 0, (m / 10) % 10, 0x87 - slide, 300.0, str_a);
            draw_ani_step(list, "DayEffectString.ani", 0, m % 10, 0xb9 - slide, 300.0, str_a);
            draw_ani_step(list, "DayEffectString.ani", 1, 0, 0xff - slide, 300.0, str_a);
            draw_ani_step(list, "DayEffectString.ani", 0, d % 10, 0x145 - slide, 300.0, str_a);
            draw_ani_step(list, "DayEffectString.ani", 1, 1, 0x18b - slide, 300.0, str_a);
            draw_ani_step(list, "DayEffectString.ani", 2, wd, 0x23f - slide, 300.0, str_a);
        } else {
            draw_ani_step(list, "DayEffectString.ani", 0, (m / 10) % 10, 0x6e - slide, 300.0, str_a);
            draw_ani_step(list, "DayEffectString.ani", 0, m % 10, 0xa0 - slide, 300.0, str_a);
            draw_ani_step(list, "DayEffectString.ani", 1, 0, 0xe6 - slide, 300.0, str_a);
            draw_ani_step(list, "DayEffectString.ani", 0, (d / 10) % 10, 300.0 - slide, 300.0, str_a);
            draw_ani_step(list, "DayEffectString.ani", 0, d % 10, 0x15e - slide, 300.0, str_a);
            draw_ani_step(list, "DayEffectString.ani", 1, 1, 0x1a4 - slide, 300.0, str_a);
            draw_ani_step(list, "DayEffectString.ani", 2, wd, 600.0 - slide, 300.0, str_a);
        }
    }

    // 0x409bd0: draw all 20 pieces of DayEffectFrame.ani at each frame's embedded (src_left, src_top).
    void draw_frame_pieces(DrawList& list, double a) {
        if (a <= 0.0) return;
        const SpmFile* spm = game_.engine().load_spm("DayEffectFrame.ani");
        if (!spm) return;
        const SpmAnimation* anim = game_.engine().spm_animation("DayEffectFrame.ani", 0);
        int count = anim ? std::min<int>(20, static_cast<int>(anim->steps.size())) : std::min<int>(20, static_cast<int>(spm->frames.size()));
        for (int i = 0; i < count; ++i) {
            int f = anim ? anim->steps[i].frame : i;
            if (f < 0 || f >= static_cast<int>(spm->frames.size()) || spm->frames[f].parts.empty()) continue;
            const SpmPart& pt = spm->frames[f].parts[0];
            game_.draw_spm(list, "DayEffectFrame.ani", f, pt.src_left, pt.src_top, a);
        }
    }

    char bg_file_[32]{};
    char stand_file_[32]{};
    int route_ = 0;
    int name_frame_ = 0;
    double stand_y_ = 0.0;
    int group_id_ = 0;
    int state_ = 0;
    int alpha_ = 0, stand_alpha_ = 0, frame_alpha_ = 0, str_alpha_ = 0;
    int timer_ = 0, drops_ = 0, water_tick_ = 0;
    bool want_exit_ = false, mouse_ripple_ = false, done_ = false;
    double mx_ = 0.0, my_ = 0.0;
    int64_t stepped_ = -1;
    uint32_t rng_seed_ = 0x50415246u;
    std::array<int32_t, WaterW * WaterH> vel_{};
    std::array<int32_t, WaterW * WaterH> prev_{};
    std::array<int32_t, WaterW * WaterH> cur_{};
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
