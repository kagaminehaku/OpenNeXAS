#pragma once

#include "draw.h"
#include "scene.h"

#include <string>
#include <vector>

namespace nexas {

// How a block of text is drawn: the engine's message font (MS Gothic asked 26 high and 22 wide,
// so glyphs are condensed), bold, a dark outline, and a vertical gradient per run.
struct TextStyle {
    double font_size = 26;
    double char_width = 22;
    double row_pitch = 46;
    double max_row_width = 616;
    uint32_t top = 0xFFFCFEFC;
    uint32_t bottom = 0xFF93C993;
    uint32_t outline_color = 0xFF000000;
    double outline = 2;
    bool bold = true;
    bool gradient = true;
    bool centered = false;
    // マジこい！ @c: rows from the one holding this character index are each centred at their end:
    // moved by (max_row_width - char_width - last glyph's x + first glyph's x) / 2, toward zero
    // (0x46c200). -1: off.
    int center_from = -1;
    // マジこい！ ruby (@r, 0x469ca0 case 'r'): each reading glyph ruby_w wide (half for one cp932
    // byte) and ruby_h high, ruby_gap apart, ruby_h above the row, centred over its base. 0: the
    // older generations' sizes.
    double ruby_w = 0, ruby_h = 0, ruby_gap = 0;
    // System.dat 32 / 33 (message and backlog text only): see layout_text.
    bool kinsoku = false, hang_indent = false;
    // Parfait (0x427910 / 0x428130 / 0x4061a0): post-glyph wrap/kinsoku without stretch,
    // centring shift ((limit - last) + 0x10 + first)/2 - w, and 4-diagonal / (+2,+2) 75% shadow.
    // Aozora (0x4301c0 / 0x42fd90 / 0x403580): kinsoku + stretch with …, hanging indent on 「/『,
    // @n ignored after auto-wrap, atomic @r spans at y - ruby_h - 1, and 8-way / (+2,+2) 75% shadow.
    bool parfait_wrap = false;
    bool aozora_wrap = false;
    // BALDR SKY Dive1 0x5e408e @r: an atomic span max(base_w, reading_w), stretched wrap before
    // the span when it overflows, base centred in the span; reading centred over it by draw_text.
    bool baldr_ruby = false;
    bool parfait_shadow = false;
    bool aozora_shadow = false;
    int parfait_deco = 1; // [0xe9aef0] / [0xa8692c]: 0 shadow (+2,+2), 1 4-diag (Parfait) / 8-way (Aozora), 2 none
};

struct GlyphColor {
    uint32_t top = 0xFFFFFFFFu;
    uint32_t bottom = 0xFFFFFFFFu;
};

// A run of characters on one row with one box size; start indexes the text.
struct TextRun {
    int start = 0;
    std::u32string text;
    double x = 0, y = 0, w = 0, h = 0;
    int row = 0;
};

// Lays text out like the exe (0x469ca0 / newline 0x46b8d0): a newline returns to the left edge and
// moves down by the box height plus the line spacing; a size change in mid-row moves the row by the
// height difference so the characters share their bottom edge; a character that would pass
// max_row_width starts a new row. Half-width characters take half a box.
std::vector<TextRun> layout_text(const std::u32string& text, const std::vector<CharSize>& sizes, const TextStyle& style,
                                 const std::vector<RubySpan>* rubies = nullptr);

int text_rows(const std::u32string& text, const std::vector<CharSize>& sizes, const TextStyle& style);
double text_width(const std::u32string& text, const TextStyle& style);

// ProgramText::latin(): half-width kana are drawn as the Latin-1 character of the same byte.
void set_latin_font(bool on);

// Adds the first `visible` characters of the text at (x, y).
void draw_text(DrawList& list, const std::u32string& text, const std::vector<CharSize>& sizes, const TextStyle& style,
               double x, double y, int visible = 1 << 30, double opacity = 1, int32_t flags = 0,
               const std::vector<RubySpan>* rubies = nullptr, const std::vector<float>* glyph_alpha = nullptr,
               const std::vector<GlyphColor>* glyph_colors = nullptr);
void draw_text(DrawList& list, const std::string& utf8, const TextStyle& style, double x, double y,
               double opacity = 1, int32_t flags = 0);

} // namespace nexas
