// The engine's own bitmap fonts (.fnt in System.pac): each glyph is a picture of brightness and alpha, most with a dark
// edge drawn in. The text objects of BALDR SKY and of Parfait Remake's engine are written with them (docs/engine-notes.md).
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace nexas {

// A .png of w x h pixels, red, green, blue and alpha.
std::vector<uint8_t> rgba_png(const std::vector<uint8_t>& rgba, int w, int h);

class FntFont {
public:
    static std::unique_ptr<FntFont> parse(std::vector<uint8_t> data); // null when it is none

    int height() const { return height_; }
    struct Box { int left = 0, top = 0, width = 1, height = 1; }; // from the text's place
    // gap: that many pixels more after each letter (BALDR SKY's fonts only).
    Box box(const std::string& text, int gap = 0) const; // of a UTF-8 text; '\n' starts a line
    std::vector<uint8_t> draw(const std::string& text, uint32_t rgb, int gap = 0) const; // its box as a .png, in one colour

private:
    struct Glyph { int x, y, w, h, advance; size_t pixels; };
    struct Placed { const Glyph* glyph; int x, y; };
    std::vector<Placed> place(const std::string& text, int gap, Box& box) const;
    std::vector<Placed> place_plain(const std::string& text, int gap, Box& box) const;
    bool read_plain();
    std::vector<uint8_t> data_;
    std::vector<Glyph> glyphs_;
    int width_ = 0, height_ = 0;
    bool plain_ = false; // BALDR SKY's kind
};

} // namespace nexas
