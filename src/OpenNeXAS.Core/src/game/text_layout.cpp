#include "text_layout.h"
#include "text.h"

#include <algorithm>
#include <cmath>

namespace nexas {

// A single cp932 byte (__mbsbtype in 0x469ca0 / 0x46b380): ASCII, the half-width katakana, and
// the two characters cp932 keeps at 0x5c / 0x7e (¥, ‾). Latin-1 symbols such as × § ° are double
// byte in cp932, so full width.
static bool g_latin_font = false;

void set_latin_font(bool on) { g_latin_font = on; }

// The characters as the font has them. The layout still counts them as the half-width ones the text was read as.
static std::string font_text(std::u32string text) {
    if (g_latin_font)
        for (char32_t& c : text)
            if (c >= 0xFF61 && c <= 0xFF9F) c -= 0xFF61 - 0xA1;
    return utf32_to_utf8(text);
}

static bool half_width(char32_t c) {
    return c < 0x80 || (c >= 0xFF61 && c <= 0xFF9F) || c == 0xA5 || c == 0x203E;
}

// 0x46bab0 (Majikoi) / 0x42f9e0 (Aozora) / 0x479204 (Parfait): 1 = may not begin a row, 2 = may not end one.
static int kinsoku_class(char32_t c, bool with_ellipsis = false) {
    static const std::u32string no_head = U"・：；！？゛゜‐’”）〕］｝〉》」』】、。，．";
    static const std::u32string legacy_no_head = U"」、。…．，】』》〉｝］〕）”’‐゜゛？！；：・";
    static const std::u32string no_tail = U"‘“（〔［｛〈《「『【";
    const auto& nh = with_ellipsis ? legacy_no_head : no_head;
    if (nh.find(c) != std::u32string::npos) return 1;
    if (no_tail.find(c) != std::u32string::npos) return 2;
    return 0;
}

std::vector<TextRun> layout_text(const std::u32string& text, const std::vector<CharSize>& sizes, const TextStyle& style,
                                 const std::vector<RubySpan>* rubies) {
    std::vector<TextRun> runs;
    double spacing = style.row_pitch - style.font_size;
    double w = style.char_width, h = style.font_size, x = 0, y = 0;
    bool line_start = true;
    bool just_wrapped = false; // Aozora 0x4301c0 (+0xf4): @n right after an auto-wrap is skipped
    int row = 0;
    // +0x1d8 (0x46aa3d): an opening bracket first on a row adds 999 (「) / 1 (『) / 100 (（), its
    // closing one anywhere takes it off; a new row starts one cell in while it is >= 1 (0x46b8d0).
    // Aozora 0x4301c0 (+0xec): 「 and 『 add 1, 」 and 』 subtract 1.
    int brackets = 0;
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
    auto new_line = [&](int next, bool auto_wrap = false) {
        flush(next);
        x = style.hang_indent && brackets >= 1 ? (style.parfait_wrap ? w : style.char_width) : 0;
        y += h + spacing;
        ++row;
        line_start = true;
        just_wrapped = auto_wrap;
        current.x = x;
    };
    // 0x46b940 (Majikoi) / 0x42f960 (Aozora): the glyphs of the row so far moved to x × width / (where the row got to).
    auto stretch_row = [&](int next) {
        flush(next);
        if (x <= 0) return;
        double k = style.max_row_width / x;
        std::vector<TextRun> out;
        for (const auto& r : runs) {
            if (r.row != row) { out.push_back(r); continue; }
            double cx = r.x;
            for (size_t j = 0; j < r.text.size(); ++j) {
                TextRun one = r;
                one.start = r.start + static_cast<int>(j);
                one.text = r.text.substr(j, 1);
                one.x = cx * k;
                out.push_back(one);
                cx += half_width(r.text[j]) ? r.w / 2 : r.w;
            }
        }
        runs.swap(out);
    };

    size_t ruby_idx = 0;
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
            // Parfait 0x427080:628: @n at row start ignored; Aozora 0x430560:2391: @n ignored right after auto-wrap.
            if (style.parfait_wrap) {
                if (!line_start) new_line(i + 1, false);
            } else if (style.aozora_wrap) {
                if (!just_wrapped) new_line(i + 1, false);
                just_wrapped = false;
            } else {
                new_line(i + 1, false);
            }
            continue;
        }
        // BALDR SKY Dive1 0x5e408e case 'r': atomic ruby span max(base_w, read_w), stretched wrap
        // before the span when it overflows, base glyphs centred in the span (0x5e424c..0x5e4284).
        if (style.baldr_ruby && rubies && style.ruby_w > 0) {
            while (ruby_idx < rubies->size() && (*rubies)[ruby_idx].start < i) ++ruby_idx;
            if (ruby_idx < rubies->size() && (*rubies)[ruby_idx].start == i && (*rubies)[ruby_idx].length > 0) {
                const auto& rb = (*rubies)[ruby_idx++];
                double base_w = 0;
                for (int k = 0; k < rb.length && i + k < static_cast<int>(text.size()); ++k)
                    base_w += half_width(text[i + k]) ? w / 2 : w;
                double read_w = 0;
                for (char32_t rc : rb.reading)
                    read_w += (half_width(rc) ? style.ruby_w / 2 : style.ruby_w) + style.ruby_gap;
                if (!rb.reading.empty()) read_w -= style.ruby_gap;
                double span_w = std::max(base_w, read_w);
                if (x + span_w > style.max_row_width) {
                    stretch_row(i);
                    new_line(i, true);
                }
                double span_x = x;
                double base_pad = std::trunc((span_w - base_w) / 2);
                double tail = span_w - base_w - base_pad;
                if (base_pad > 0) { flush(i); x += base_pad; current.x = x; }
                for (int k = 0; k < rb.length && i + k < static_cast<int>(text.size()); ++k) {
                    char32_t bc = text[i + k];
                    if (style.hang_indent) {
                        if (span_x == 0) {
                            if (bc == U'「') brackets += 999;
                            else if (bc == U'『') brackets += 1;
                            else if (bc == U'（') brackets += 100;
                        }
                        if (bc == U'」') brackets -= 999;
                        else if (bc == U'』') brackets -= 1;
                        else if (bc == U'）') brackets -= 100;
                    }
                    if (current.text.empty()) { current.start = i + k; current.x = x; }
                    current.text += bc;
                    x += half_width(bc) ? w / 2 : w;
                }
                if (base_pad > 0 || tail > 0) {
                    flush(i + rb.length);
                    x += tail;
                    current.x = x;
                }
                line_start = false;
                just_wrapped = false;
                i += rb.length - 1;
                continue;
            }
        }
        // Aozora 0x430560 case 'r': atomic ruby span, stretched wrap if it overflows, widened to max(base_w, read_w).
        if (style.aozora_wrap && rubies && style.ruby_w > 0) {
            while (ruby_idx < rubies->size() && (*rubies)[ruby_idx].start < i) ++ruby_idx;
            if (ruby_idx < rubies->size() && (*rubies)[ruby_idx].start == i && (*rubies)[ruby_idx].length > 0) {
                const auto& rb = (*rubies)[ruby_idx++];
                double base_w = 0;
                for (int k = 0; k < rb.length && i + k < static_cast<int>(text.size()); ++k)
                    base_w += half_width(text[i + k]) ? w / 2 : w;
                double read_w = 0;
                for (char32_t rc : rb.reading)
                    read_w += (half_width(rc) ? style.ruby_w / 2 : style.ruby_w) + style.ruby_gap;
                if (!rb.reading.empty()) read_w -= style.ruby_gap;
                double span_w = std::max(base_w, read_w);
                if (x > 0 && x + span_w > style.max_row_width) {
                    stretch_row(i);
                    new_line(i, true);
                }
                double pad = std::max(0.0, (span_w - base_w) * 0.5);
                if (pad > 0) { flush(i); x += pad; current.x = x; }
                for (int k = 0; k < rb.length && i + k < static_cast<int>(text.size()); ++k) {
                    char32_t bc = text[i + k];
                    if (current.text.empty()) { current.start = i + k; current.x = x; }
                    current.text += bc;
                    x += half_width(bc) ? w / 2 : w;
                }
                if (pad > 0) { flush(i + rb.length); x += span_w - base_w - pad; current.x = x; }
                line_start = false;
                just_wrapped = false;
                i += rb.length - 1;
                continue;
            }
        }
        double advance = half_width(c) ? w / 2 : w;
        if (style.parfait_wrap) {
            // Parfait.exe 0x427910:916-925: 「 anywhere sets hanging indent = 1; 」 clears it to 0.
            if (style.hang_indent) {
                if (c == U'「') brackets = 1;
                else if (c == U'」') brackets = 0;
            }
            if (current.text.empty()) {
                current.start = i;
                current.x = x;
            }
            current.text += c;
            x += advance;
            line_start = false;
            // Parfait 0x427910 (disasm 0x427bd4-0x427cb3): post-glyph break rule (no row stretch).
            if (i + 1 < static_cast<int>(text.size()) && text[i + 1] != U'\n') {
                bool brk = (x + w >= style.max_row_width);
                if (!brk && x + 2 * w >= style.max_row_width) {
                    if (kinsoku_class(c, true) != 2 && kinsoku_class(text[i + 1], true) != 1) brk = true;
                }
                if (!brk && i + 3 < static_cast<int>(text.size()) && x + 3 * w >= style.max_row_width) {
                    if (kinsoku_class(text[i + 1], true) == 0 && kinsoku_class(text[i + 2], true) == 1 &&
                        kinsoku_class(text[i + 3], true) == 1)
                        brk = true;
                }
                if (brk) new_line(i + 1, true);
            }
            continue;
        }
        if (x + advance > style.max_row_width && x > 0) {
            new_line(i, true);
        } else if (style.kinsoku && x > 0) {
            // 0x46b7f0 (Majikoi) / 0x4ffdd0 (Majikoi S) / 0x4301c0:2085 (Aozora): with fewer than 4 cells left
            // after this glyph and more text after them, the row ends here, stretched to the full width, when
            // no later place in it may end the row. Majikoi (0x46b880-0x46b8a5) / S (0x4ffe01-0x4ffe8e): each of
            // the next n + 1 glyphs may not end a row (class 2) or is followed by one that may not begin one
            // (class 1); a code such as @n before or among them leaves the row as it is.
            int n = static_cast<int>((style.max_row_width - (x + advance)) / style.char_width);
            if (n < 4) {
                int bytes = 0;
                for (size_t k = i; k < text.size(); ++k) bytes += half_width(text[k]) ? 1 : 2;
                if (bytes > n * 2 + 4) {
                    bool all = true;
                    for (int k = 0; k <= n && all; ++k) {
                        size_t at = static_cast<size_t>(i + k);
                        if (at >= text.size() || text[at] == U'\n') {
                            all = false;
                        } else if (style.aozora_wrap) {
                            all = kinsoku_class(text[at], true) != 0;
                        } else {
                            bool next_no_head = at + 1 < text.size() && kinsoku_class(text[at + 1]) == 1;
                            all = next_no_head || kinsoku_class(text[at]) == 2;
                        }
                    }
                    if (all) {
                        stretch_row(i);
                        new_line(i, true);
                    }
                }
            }
        }
        if (style.hang_indent) {
            if (style.aozora_wrap) {
                // Aozora 0x4301c0:1986-2004: 「 and 『 at row start increment +0xec, 」 and 』 decrement it.
                if (x == 0 && (c == U'「' || c == U'『')) ++brackets;
                if ((c == U'」' || c == U'』') && brackets > 0) --brackets;
            } else {
                if (x == 0) {
                    if (c == U'「') brackets += 999;
                    else if (c == U'『') brackets += 1;
                    else if (c == U'（') brackets += 100;
                }
                if (c == U'」') brackets -= 999;
                else if (c == U'』') brackets -= 1;
                else if (c == U'）') brackets -= 100;
            }
        }
        if (current.text.empty()) {
            current.start = i;
            current.x = x;
        }
        current.text += c;
        x += advance;
        line_start = false;
        just_wrapped = false;
    }
    flush(static_cast<int>(text.size()));
    bool legacy_center = style.parfait_wrap || style.aozora_wrap;
    if (style.center_from >= 0 && !runs.empty()) {
        int from_row = runs.back().row;
        for (const auto& r : runs)
            if (style.center_from < r.start + static_cast<int>(r.text.size())) { from_row = r.row; break; }
        for (int row = from_row; row <= runs.back().row; ++row) {
            double first = 1e18, last = -1e18;
            for (const auto& r : runs) {
                if (r.row != row) continue;
                double gx = r.x;
                for (char32_t c : r.text) {
                    first = std::min(first, gx), last = std::max(last, gx);
                    gx += half_width(c) ? r.w / 2 : r.w;
                }
            }
            if (last < first) continue;
            double shift = legacy_center
                               ? std::trunc(((style.max_row_width - last) + 0x10 + first) / 2.0 - style.char_width)
                               : std::trunc((style.max_row_width - style.char_width - last + first) / 2);
            for (auto& r : runs)
                if (r.row == row) r.x += shift;
        }
    }
    if (style.centered && !runs.empty()) {
        int max_row = runs.back().row;
        for (int r = 0; r <= max_row; ++r) {
            if (legacy_center) { // Parfait 0x428130 / Aozora 0x42fd90: ((limit - last) + 0x10 + first)/2 - w
                double first = 1e18, last = -1e18;
                for (const auto& run : runs) {
                    if (run.row != r) continue;
                    double gx = run.x;
                    for (char32_t c : run.text) {
                        first = std::min(first, gx), last = std::max(last, gx);
                        gx += half_width(c) ? run.w / 2 : run.w;
                    }
                }
                if (last < first) continue;
                double shift = std::trunc(((style.max_row_width - last) + 0x10 + first) / 2.0 - style.char_width);
                for (auto& run : runs)
                    if (run.row == r) run.x += shift;
                continue;
            }
            double row_w = 0;
            for (const auto& run : runs) {
                if (run.row != r) continue;
                double end = run.x;
                for (char32_t c : run.text) end += half_width(c) ? run.w / 2 : run.w;
                row_w = std::max(row_w, end);
            }
            double shift = std::max(0.0, (style.max_row_width - row_w) * 0.5);
            for (auto& run : runs)
                if (run.row == r) run.x += shift;
        }
    }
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
               double x, double y, int visible, double opacity, int32_t flags, const std::vector<RubySpan>* rubies,
               const std::vector<float>* glyph_alpha, const std::vector<GlyphColor>* glyph_colors) {
    if (text.empty() || visible <= 0) return;
    auto runs = layout_text(text, sizes, style, rubies);
    if (glyph_alpha || glyph_colors) { // split per glyph for per-glyph fade (@f) or per-glyph colour (@iNN)
        std::vector<TextRun> single;
        for (const auto& run : runs) {
            double gx = run.x;
            for (size_t k = 0; k < run.text.size(); ++k) {
                TextRun g = run;
                g.start = run.start + static_cast<int>(k);
                g.text = run.text.substr(k, 1);
                g.x = gx;
                gx += half_width(run.text[k]) ? run.w / 2 : run.w;
                single.push_back(g);
            }
        }
        runs = std::move(single);
    }
    bool legacy_shadow = style.parfait_shadow || style.aozora_shadow;
    auto emit_legacy_deco = [&](int32_t tex, int32_t len, double gx, double gy, double gw, double gh, double alpha) {
        auto emit_sh = [&](double dx, double dy) {
            DrawItem& sh = list.add(DrawKind::Text);
            sh.texture = tex, sh.length = len;
            sh.flags = flags | (style.bold ? DrawBold : 0) | DrawNoOutline;
            sh.sx = static_cast<float>(gw), sh.sy = static_cast<float>(gh);
            sh.x = static_cast<float>(gx + dx), sh.y = static_cast<float>(gy + dy);
            sh.opacity = static_cast<float>(alpha * 0.75);
            sh.color = sh.color2 = 0xFF000000u;
            sh.outline = 0;
        };
        if (style.parfait_deco == 0) {
            emit_sh(2, 2);
        } else if (style.parfait_deco == 1) {
            // Parfait 0x4061a0: 4 diagonal offsets; Aozora 0x403580: 8-way 1 px offsets, all 75% alpha.
            static constexpr int kOff[8][2] = {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            int count = style.aozora_shadow ? 8 : 4;
            for (int k = 0; k < count; ++k) emit_sh(kOff[k][0], kOff[k][1]);
        }
    };
    // Parfait CString::Draw (0x426e50) & Aozora: 2-pass draw (all shadows first, then all glyph bodies)
    // so glyph i+1's diagonal shadow never paints over glyph i's right edge.
    struct PreparedRun {
        const TextRun* run;
        int32_t tex;
        int32_t len;
        float a;
    };
    std::vector<PreparedRun> prepared;
    prepared.reserve(runs.size());
    for (const auto& run : runs) {
        if (run.start >= visible) break;
        int count = std::min(static_cast<int>(run.text.size()), visible - run.start);
        if (count <= 0) continue;
        float a = glyph_alpha && run.start < static_cast<int>(glyph_alpha->size()) ? (*glyph_alpha)[run.start] : 1.0f;
        if (a <= 0) continue;
        std::string utf8 = font_text(run.text.substr(0, count));
        int32_t tex = list.add_string(utf8);
        int32_t len = static_cast<int32_t>(utf8.size());
        prepared.push_back({&run, tex, len, a});
    }
    if (legacy_shadow) {
        for (const auto& p : prepared)
            emit_legacy_deco(p.tex, p.len, x + p.run->x, y + p.run->y, p.run->w, p.run->h, opacity * p.a);
    }
    for (const auto& p : prepared) {
        const TextRun& run = *p.run;
        DrawItem& item = list.add(DrawKind::Text);
        item.texture = p.tex;
        item.length = p.len;
        item.flags = flags | (style.bold ? DrawBold : 0) | (style.gradient ? DrawGradient : 0) |
                     ((style.outline > 0 && !legacy_shadow) ? 0 : DrawNoOutline);
        item.sx = static_cast<float>(run.w);
        item.sy = static_cast<float>(run.h);
        item.x = static_cast<float>(x + run.x);
        item.y = static_cast<float>(y + run.y);
        item.opacity = static_cast<float>(opacity * p.a);
        if (glyph_colors && run.start < static_cast<int>(glyph_colors->size())) {
            item.color = (*glyph_colors)[run.start].top;
            item.color2 = (*glyph_colors)[run.start].bottom;
        } else {
            item.color = style.top;
            item.color2 = style.bottom;
        }
        item.color3 = style.outline_color;
        item.outline = legacy_shadow ? 0.0f : static_cast<float>(style.outline);
    }
    if (rubies && !rubies->empty() && style.ruby_w > 0) {
        for (const auto& rb : *rubies) {
            if (rb.start >= visible || rb.reading.empty()) continue;
            double x0 = 1e18, x1 = -1e18, top = 0;
            for (const auto& run : runs) {
                double gx = run.x;
                for (size_t k = 0; k < run.text.size(); ++k) {
                    int idx = run.start + static_cast<int>(k);
                    double adv = half_width(run.text[k]) ? run.w / 2 : run.w;
                    if (idx >= rb.start && idx < rb.start + rb.length) {
                        if (idx == rb.start) top = run.y;
                        x0 = std::min(x0, gx), x1 = std::max(x1, gx + adv);
                    }
                    gx += adv;
                }
            }
            if (x1 < x0) continue;
            double read_w = -style.ruby_gap;
            for (char32_t rc : rb.reading) read_w += (half_width(rc) ? style.ruby_w / 2 : style.ruby_w) + style.ruby_gap;
            double rx = x + std::trunc((x0 + x1 - read_w) / 2);
            double ry = y + top - style.ruby_h - (style.aozora_wrap ? 1.0 : 0.0); // Aozora 0x430560: row_y - ruby_h - 1
            float ra = glyph_alpha && rb.start < static_cast<int>(glyph_alpha->size()) ? (*glyph_alpha)[rb.start] : 1.0f;
            if (ra <= 0) continue;
            uint32_t c_top = style.top, c_bot = style.bottom;
            if (glyph_colors && rb.start < static_cast<int>(glyph_colors->size())) {
                c_top = (*glyph_colors)[rb.start].top;
                c_bot = (*glyph_colors)[rb.start].bottom;
            }
            for (char32_t rc : rb.reading) {
                std::string utf8 = font_text(std::u32string(1, rc));
                int32_t tex = list.add_string(utf8);
                int32_t len = static_cast<int32_t>(utf8.size());
                if (legacy_shadow) emit_legacy_deco(tex, len, rx, ry, style.ruby_w, style.ruby_h, opacity * ra);
                DrawItem& item = list.add(DrawKind::Text);
                item.texture = tex;
                item.length = len;
                item.flags = flags | (style.bold ? DrawBold : 0) | (style.gradient ? DrawGradient : 0) |
                             ((style.outline > 0 && !legacy_shadow) ? 0 : DrawNoOutline);
                item.sx = static_cast<float>(style.ruby_w);
                item.sy = static_cast<float>(style.ruby_h);
                item.x = static_cast<float>(rx);
                item.y = static_cast<float>(ry);
                item.opacity = static_cast<float>(opacity * ra);
                item.color = c_top;
                item.color2 = c_bot;
                item.color3 = style.outline_color;
                item.outline = legacy_shadow ? 0.0f : static_cast<float>(style.outline);
                rx += (half_width(rc) ? style.ruby_w / 2 : style.ruby_w) + style.ruby_gap;
            }
        }
    } else if (rubies && !rubies->empty()) {
        for (const auto& rb : *rubies) {
            if (rb.start >= visible || rb.reading.empty()) continue;
            // Locate the run containing rb.start and compute the base span's horizontal bounds.
            double base_x0 = 0, base_x1 = 0, base_y = 0, base_w = style.char_width, base_h = style.font_size;
            bool found = false;
            for (const auto& run : runs) {
                int run_end = run.start + static_cast<int>(run.text.size());
                if (rb.start < run_end && rb.start + rb.length > run.start) {
                    double cx = run.x;
                    for (int k = 0; k < static_cast<int>(run.text.size()); ++k) {
                        double adv = half_width(run.text[k]) ? run.w / 2 : run.w;
                        int idx = run.start + k;
                        if (idx == rb.start) {
                            base_x0 = cx;
                            base_y = run.y;
                            base_w = run.w;
                            base_h = run.h;
                            found = true;
                        }
                        if (idx >= rb.start && idx < rb.start + rb.length) base_x1 = cx + adv;
                        cx += adv;
                    }
                }
            }
            if (!found) continue;
            double rw = std::max(8.0, base_w * 0.48), rh = std::max(10.0, base_h * 0.45);
            double read_w = 0;
            for (char32_t rc : rb.reading) read_w += half_width(rc) ? rw / 2 : rw;
            double rx = x + (base_x0 + base_x1 - read_w) * 0.5;
            double ry = y + base_y - rh * 0.92;
            std::string utf8 = font_text(rb.reading);
            DrawItem& item = list.add(DrawKind::Text);
            item.texture = list.add_string(utf8);
            item.length = static_cast<int32_t>(utf8.size());
            item.flags = flags | (style.bold ? DrawBold : 0) | (style.gradient ? DrawGradient : 0) |
                         (style.outline > 0 ? 0 : DrawNoOutline);
            item.sx = static_cast<float>(rw);
            item.sy = static_cast<float>(rh);
            item.x = static_cast<float>(rx);
            item.y = static_cast<float>(ry);
            item.opacity = static_cast<float>(opacity);
            item.color = style.top;
            item.color2 = style.bottom;
            item.color3 = style.outline_color;
            item.outline = static_cast<float>(std::max(1.0, style.outline * 0.6));
        }
    }
}

void draw_text(DrawList& list, const std::string& utf8, const TextStyle& style, double x, double y, double opacity,
               int32_t flags) {
    draw_text(list, utf8_to_utf32(utf8), {}, style, x, y, 1 << 30, opacity, flags);
}

} // namespace nexas
