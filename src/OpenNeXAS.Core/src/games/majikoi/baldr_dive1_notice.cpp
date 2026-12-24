#include "game/game_internal.h"

#include <algorithm>

namespace nexas {

// What builtin 0x015 shows in BALDR SKY Dive1 ("you can now choose ... on the title screen"): the CInfoWindow of the whole
// series, 400 wide at (200, 250), 20 px a line and 30 more, at least 70 high. InfoWindow.spm holds it as 3 x 3 tiles,
// 10 / 32 / 18 px wide and high; the text is 14 px, yellow, centred.
void Game::draw_baldr_dive1_notice(DrawList& list) {
    const std::string& notice = engine_.scene().info_box;
    if (notice.empty()) return;
    std::vector<std::u32string> lines;
    for (size_t at = 0; at != std::string::npos;) {
        const size_t end = notice.find("@n", at);
        lines.push_back(utf8_to_utf32(notice.substr(at, end == std::string::npos ? end : end - at)));
        at = end == std::string::npos ? end : end + 2;
    }
    constexpr double X = 200, Y = 250, Width = 400;
    constexpr double Edge[3] = {10, 32, 18}; // left / middle / right, top / middle / bottom
    const double rows = static_cast<double>(lines.size()), height = std::max(70.0, 20 * rows + 30);
    const double x_at[4] = {X, X + Edge[0], X + Width - Edge[2], X + Width};
    const double y_at[4] = {Y, Y + Edge[0], Y + height - Edge[2], Y + height};
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            for (double y = y_at[row]; y < y_at[row + 1]; y += Edge[row])
                for (double x = x_at[col]; x < x_at[col + 1]; x += Edge[col]) {
                    const size_t first = list.items.size();
                    draw_spm(list, "InfoWindow.spm", row * 3 + col, x, y);
                    for (size_t i = first; i < list.items.size(); ++i) { // a middle tile ends where the edge begins
                        DrawItem& item = list.items[i];
                        item.clip_x = static_cast<float>(x_at[col]), item.clip_w = static_cast<float>(x_at[col + 1] - x_at[col]);
                        item.clip_y = static_cast<float>(y_at[row]), item.clip_h = static_cast<float>(y_at[row + 1] - y_at[row]);
                    }
                }
    TextStyle style;
    style.font_size = style.char_width = 14;
    style.row_pitch = 20;
    style.max_row_width = 100000;
    style.outline = 0;
    style.bold = style.gradient = false;
    style.top = style.bottom = 0xFFFFFF00u;
    double y = Y + height / 2 - 10 * (rows - 1) - 7;
    for (const auto& line : lines) {
        draw_text(list, line, {}, style, X + (Width - text_width(line, style)) / 2, y, 1 << 30, 1.0);
        y += 20;
    }
}

} // namespace nexas
