// Parfait (2005) only parts of Game: its effect objects, title and scenario start.
#include "game.h"
#include "opcodes.h"
#include "support_check.h"
#include "text.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <filesystem>
#include <fstream>

namespace nexas {

// Parfait (2005) 0x01c effect objects (Staff.ani, Cast.ani, StaffTitle.ani, StaffGiga.ani,
// Ending10.ani, Visual/Stand overlays).
void Game::draw_parfait_effects(DrawList& list) {
    const auto& effects = engine_.scene().parfait_effects;
    if (effects.empty()) return;
    for (const auto& [slot, fx] : effects) {
        int a0 = fx.args[0], a1 = fx.args[1], a2 = fx.args[2], a3 = fx.args[3], a4 = fx.args[4];
        switch (fx.type) {
        // Types 0 / 1 / 2 (vtables 0x46182c / 0x4617d8 / 0x461784) only load an ending picture,
        // a Visual.dat row or a Stand.dat row: their update and draw slots are 0x41ed30 (`ret`).
        case 0: case 1: case 2:
            break;
        case 3: { // Cast.ani multi-glyph VA line (01_extra_cast_eventsheet_fades.c:179-225)
            const SpmFile* cast = engine_.load_spm("Cast.ani");
            if (!cast || a0 < 0 || a0 >= static_cast<int>(cast->animations.size())) break;
            const auto& anim = cast->animations[a0];
            int count = static_cast<int>(anim.steps.size());
            if (count <= 0) break;
            int align = a1; // 0=right, 1=left, 2=center
            double cx = a2 >= 0 ? a2 : 400.0;
            double cy = a3 >= 0 ? a3 : 450.0;
            double step = (a4 == 1) ? 20.0 : 30.0;
            for (int i = 0; i < count; ++i) {
                double gx = cx;
                if (align == 0) gx = cx - (count - 1 - i) * step;
                else if (align == 1) gx = cx + i * step;
                else gx = cx - (count * step) * 0.5 + i * step;
                draw_spm(list, "Cast.ani", anim.steps[i].frame, gx, cy, 1.0);
            }
            break;
        }
        case 5: { // Staff.ani credit line at (a1, a2)
            double cx = a1 >= 0 ? a1 : 400.0;
            double cy = a2 >= 0 ? a2 : 300.0;
            if (a0 >= 0) draw_spm(list, "Staff.ani", a0, cx, cy, 1.0);
            break;
        }
        case 8: { // StaffTitle.ani centered
            if (a0 >= 0) draw_spm(list, "StaffTitle.ani", a0, 400.0, 300.0, 1.0);
            break;
        }
        case 9: { // StaffGiga.ani at (a1, a2)
            double cx = a1 >= 0 ? a1 : 400.0;
            double cy = a2 >= 0 ? a2 : 475.0;
            if (a0 >= 0) draw_spm(list, "StaffGiga.ani", a0, cx, cy, 1.0);
            break;
        }
        default: break;
        }
    }
}

void Game::open_parfait_title(bool stop_all_audio) {
    choice_points_.clear();
    auto_ = skip_ = false;
    playing_extra_ = false;
    window_hidden_ = false;
    backlog_open_ = false;
    backlog_shown_ = false;
    if (stop_all_audio) {
        audio_.stop_all();
        engine_.reset_audio();
    } else {
        audio_.stop("voice", 0);
        audio_.stop("sysvoice", 0);
        audio_.stop("bgm2", 0);
    }
    engine_.scene().reset();
    stand_views_.clear();
    layer_views_.clear();
    dying_layers_.clear();
    dying_stands_.clear();
    ghosts_.clear();
    choices_.clear();
    closing_choices_.clear();
    screen_ = make_parfait_title_screen(*this);
}

void Game::start_parfait_scenario(const std::string& bin_file) {
    choice_points_.clear();
    auto_ = skip_ = false;
    playing_extra_ = false;
    screen_.reset();
    closing_screens_.clear();
    engine_.scene().reset();
    engine_.vm().reset_state();
    start_script(bin_file, 0);
}

} // namespace nexas
