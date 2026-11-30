#include "text_layout.h"
#include "text.h"

#include <algorithm>

namespace nexas {

static bool half_width(char32_t c) { return c < 0x100 || (c >= 0xFF61 && c <= 0xFF9F); }

std::vector<TextRun> layout_text(const std::u32string& text, const std::vector<CharSize>& sizes, const TextStyle& style) {
    std::vector<TextRun> runs;
    double spacing = style.row_pitch - style.font_size;
    double w = style.char_width, h = style.font_size, x = 0, y = 0;
    bool line_start = true;
    int row = 0;
    TextRun current;
    current.x = 0;

    auto flush = [&](int next) {
        if (!current.text.empty()) {
            current.y = y;
            current.w = w;
            current.h = h;
            current.row = row;
            runs.push_back(current);
        }
        current = TextRun{};
        current.start = next;
        current.x = x;
    };
    auto new_line = [&](int next) {
        flush(next);
        x = 0;
        y += h + spacing;
        ++row;
        line_start = true;
        current.x = 0;
    };

    for (int i = 0; i < static_cast<int>(text.size()); ++i) {
        CharSize size = i < static_cast<int>(sizes.size()) ? sizes[i] : CharSize{};
        double cw = size.is_default() ? style.char_width : size.width;
        double ch = size.is_default() ? style.font_size : size.height;
        if (cw != w || ch != h) {
            flush(i);
            if (!line_start) y += h - ch;
            w = cw;
            h = ch;
        }
        char32_t c = text[i];
        if (c == U'\n') {
            new_line(i + 1);
            continue;
        }
        double advance = half_width(c) ? w / 2 : w;
        if (x + advance > style.max_row_width && x > 0) new_line(i);
        if (current.text.empty()) {
            current.start = i;
            current.x = x;
        }
        current.text += c;
        x += advance;
        line_start = false;
    }
    flush(static_cast<int>(text.size()));
    return runs;
}

int text_rows(const std::u32string& text, const std::vector<CharSize>& sizes, const TextStyle& style) {
    auto runs = layout_text(text, sizes, style);
    return runs.empty() ? 1 : runs.back().row + 1;
}

double text_width(const std::u32string& text, const TextStyle& style) {
    double widest = 0;
    for (const auto& r : layout_text(text, {}, style)) {
        double end = r.x;
        for (char32_t c : r.text) end += half_width(c) ? r.w / 2 : r.w;
        widest = std::max(widest, end);
    }
    return widest;
}

void draw_text(DrawList& list, const std::u32string& text, const std::vector<CharSize>& sizes, const TextStyle& style,
               double x, double y, int visible, double opacity, int32_t flags) {
    if (text.empty() || visible <= 0) return;
    for (const auto& run : layout_text(text, sizes, style)) {
        if (run.start >= visible) break;
        int count = std::min(static_cast<int>(run.text.size()), visible - run.start);
        if (count <= 0) continue;
        std::string utf8 = utf32_to_utf8(run.text.substr(0, count));
        DrawItem& item = list.add(DrawKind::Text);
        item.texture = list.add_string(utf8);
        item.length = static_cast<int32_t>(utf8.size());
        item.flags = flags | (style.bold ? DrawBold : 0) | (style.gradient ? DrawGradient : 0) |
                     (style.outline > 0 ? 0 : DrawNoOutline);
        item.sx = static_cast<float>(run.w);
        item.sy = static_cast<float>(run.h);
        item.x = static_cast<float>(x + run.x);
        item.y = static_cast<float>(y + run.y);
        item.opacity = static_cast<float>(opacity);
        item.color = style.top;
        item.color2 = style.bottom;
        item.color3 = style.outline_color;
        item.outline = static_cast<float>(style.outline);
    }
}

void draw_text(DrawList& list, const std::string& utf8, const TextStyle& style, double x, double y, double opacity,
               int32_t flags) {
    draw_text(list, utf8_to_utf32(utf8), {}, style, x, y, 1 << 30, opacity, flags);
}

} // namespace nexas
