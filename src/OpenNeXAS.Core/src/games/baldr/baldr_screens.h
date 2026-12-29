#pragma once

#include "baldr_gear.h"
#include "engine.h"
#include "game.h"
#include "text.h"
#include "text_layout.h"

#include <cmath>
#include <string>

namespace nexas {

// What the screens between the battles of BALDR SKY draw with.
class BaldrScreen : public GameScreen {
public:
    explicit BaldrScreen(Game& game) : GameScreen(game), gear_(*game.engine().gear()), start_(game.now()) {}

protected:
    static constexpr int kNoWrap = 1 << 30;

    int frame(const std::string& file, int animation, int step = 0) const {
        const SpmFile* sheet = game_.engine().load_spm(file);
        if (!sheet || animation < 0 || animation >= static_cast<int>(sheet->animations.size())) return -1;
        const auto& steps = sheet->animations[animation].steps;
        return step >= 0 && step < static_cast<int>(steps.size()) ? steps[step].frame : -1;
    }
    void picture(DrawList& list, const std::string& file, int animation, int step, double x, double y, double opacity = 1) const {
        game_.draw_spm(list, file, frame(file, animation, step), x, y, opacity);
    }
    // Only its first `part`, from the left.
    void bar(DrawList& list, const std::string& file, int animation, int step, double x, double y, double part) const {
        const size_t first = list.items.size();
        picture(list, file, animation, step, x, y);
        for (size_t i = first; i < list.items.size(); ++i)
            list.items[i].w = list.items[i].sw = std::floor(list.items[i].w * static_cast<float>(std::clamp(part, 0.0, 1.0)));
    }
    void box(DrawList& list, double x, double y, double w, double h, uint32_t colour, double opacity) const {
        DrawItem& item = list.add(DrawKind::Fill);
        item.x = static_cast<float>(x), item.y = static_cast<float>(y), item.w = static_cast<float>(w), item.h = static_cast<float>(h);
        item.color = 0xFF000000u | colour, item.opacity = static_cast<float>(opacity);
    }
    static TextStyle style(double size, uint32_t colour = 0xFFFFFF) {
        TextStyle s;
        s.font_size = s.char_width = size, s.row_pitch = size + 4, s.max_row_width = 100000;
        s.outline = 1, s.gradient = false, s.bold = false;
        s.top = s.bottom = 0xFF000000u | colour;
        return s;
    }
    void text(DrawList& list, const std::string& words, double x, double y, double size, uint32_t colour = 0xFFFFFF, double opacity = 1) const {
        draw_text(list, utf8_to_utf32(words), {}, style(size, colour), x, y, kNoWrap, opacity);
    }
    void right(DrawList& list, const std::string& words, double x, double y, double size, uint32_t colour = 0xFFFFFF, double opacity = 1) const {
        text(list, words, x - text_width(utf8_to_utf32(words), style(size)), y, size, colour, opacity);
    }
    void centred(DrawList& list, const std::string& words, double x, double y, double size, uint32_t colour = 0xFFFFFF, double opacity = 1) const {
        text(list, words, x - text_width(utf8_to_utf32(words), style(size)) / 2, y, size, colour, opacity);
    }
    // Rows of `words` with @n between, broken where they get too long.
    std::vector<std::string> rows(const std::string& words, double size, double width) const {
        std::vector<std::string> all{""};
        const std::u32string from = utf8_to_utf32(words);
        std::u32string row;
        for (size_t i = 0; i < from.size(); ++i) {
            if (from[i] == U'@' && i + 1 < from.size() && from[i + 1] == U'n') {
                all.back() = utf32_to_utf8(row), all.emplace_back(), row.clear(), ++i;
                continue;
            }
            row += from[i];
            if (text_width(row, style(size)) <= width) continue;
            const char32_t last = row.back();
            row.pop_back();
            all.back() = utf32_to_utf8(row), all.emplace_back(), row.assign(1, last);
        }
        all.back() = utf32_to_utf8(row);
        return all;
    }
    // A weapon as the equipment and the list show it (CWeaponButton).
    void weapon(DrawList& list, int row, double x, double y, double opacity = 1) const {
        static const std::string kSheet = "WeaponButton.spm";
        const auto& weapons = gear_.mech()->weapons;
        if (row < 0 || row >= static_cast<int>(weapons.size()) || !weapons[row].present) {
            picture(list, kSheet, 2, 0, x, y, opacity);
            return;
        }
        const auto& w = weapons[row];
        const auto& mine = gear_.weapons[row];
        const int kind = w.numbers[7];
        picture(list, kSheet, kind == 1 ? 1 : kind == 2 && frame(kSheet, 13) >= 0 ? 13 : 0, 0, x, y, opacity);
        text(list, w.texts[0], x + 7, y + 3, 12, 0xFFFFFF, opacity);
        bar(list, kSheet, 4, 0, x + 32, y + 19, std::min(1.0, mine.heat / 80.0));
        if (kind != 0) return;
        picture(list, kSheet, 6 + std::clamp(mine.variant, 0, 2), 0, x + 141, y + 7, opacity);
        const int need = gear_.experience(row);
        bar(list, kSheet, 5, 0, x + 122, y + 20, mine.state >= 2 ? 1.0 : need > 0 ? static_cast<double>(mine.exp) / need : 0);
    }

    BaldrGear& gear_;
    double start_;
};

} // namespace nexas
