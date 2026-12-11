// What the screen files (game_ui.cpp, game_ui_aozora.cpp, game_ui_parfait.cpp) share. Internal to the core.
#pragma once

#include "game.h"
#include "text_layout.h"

namespace nexas::screen_ui {

inline constexpr double W = Game::ScreenWidth, H = Game::ScreenHeight;

inline TextStyle style(double size, double char_width) {
    TextStyle s;
    s.font_size = size;
    s.char_width = char_width;
    s.max_row_width = 760;
    return s;
}

// The info panels' help-chip box (game_ui.cpp draw_info_chip): centred on (cx, cy), w × h,
// stretched to s / 256 of its size about the centre, at alpha.
void info_chip(Game& g, DrawList& list, int cx, int cy, int w, int h, int s, double alpha);

} // namespace nexas::screen_ui
