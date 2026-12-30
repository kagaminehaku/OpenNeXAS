// Platinum (2001-11-14), the oldest game with this engine that is known: Platinum.exe, 640x480. It has no System.dat
// and no System.bin; the title, the saves and the settings are code. Its scripts are a stack machine with the texts
// between the instructions. Here they become programs of the later engines, and the tables those of Parfait
// (docs/engine-notes.md).
#pragma once

#include "script_program.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace nexas {

// Builtins no script of the game has: they are what its own code does between the scripts.
namespace platinum {
constexpr uint32_t ShowTitle = 0x100, PlayOpening = 0x101;
constexpr int DateVisible = 237, LowSnow = 236; // flags the engine looks at
constexpr int Unattended = 20001;               // set while the lines go on by themselves
constexpr int ObjectEffect = 0x100, FlashEffect = 0x200; // SceneState::ParfaitEffect::type; an object's low byte is its blit
const char* object_file(int n);
constexpr const char *Surname = "相沢", *GivenName = "直弥"; // the hero, unless the player says otherwise
constexpr int Scenes = 7, Tracks = 12, CgRows = 71, CgColumns = 16;

// Its settings among Settings::options.
enum Option {
    FirstOption = 0x50000,
    RightClick = FirstOption, // 0 skips, 1 opens the menu, 2 closes the window
    WindowFrame,              // 0..7
    WindowColour,             // 0xRRGGBB
    WindowAlpha,              // 0..256
    Gothic,
    TextSize,       // 0..2
    TextDecoration, // 0 none, 1 shadow, 2 edge
    TextGradation,  // 0 none, 1 from top to bottom, 2 brightest in the middle
    TextSpeed,      // 0 slow, 1 normal, 2 fast
    TextAppears,    // 0..5
    FirstColour,    // the hero, five more, the others, a line read again
    Colours = 8
};
int option_default(int option);
} // namespace platinum

// force: BALDR FORCE's, which have variables and more to calculate (force.h).
std::unique_ptr<ScriptProgram> parse_platinum_script(const std::string& name, const uint8_t* data, size_t size, bool force = false);
// "System.bin": 0 = the logo, the opening and the title, 1 = the title.
std::unique_ptr<ScriptProgram> platinum_front_script();

// One of Parfait's tables ("VisualInfo.dat" ...) made of what the archives hold; empty when it has none.
std::vector<uint8_t> platinum_table(const std::string& name,
                                    const std::function<std::vector<std::string>(const std::string&)>& files,
                                    const std::function<std::optional<std::vector<uint8_t>>(const std::string&)>& read);

// Font.pac: glyphs of 2 bits a pixel, 1 and 2 are the edge, 3 the letter.
class PlatinumFont {
public:
    static std::unique_ptr<PlatinumFont> parse(std::vector<uint8_t> data);
    int width() const { return width_; } // of a letter of one byte
    int height() const { return height_; }
    // A .png of one row: decoration 0-2, gradation 0-2 (platinum::Option).
    std::vector<uint8_t> draw(const std::string& text, uint32_t rgb, int decoration, int gradation) const;

private:
    std::vector<uint8_t> data_;
    int width_ = 0, height_ = 0;
};

int platinum_text_bytes(const std::string& utf8);
int sjis_code(char32_t c); // its bytes in Shift-JIS, first byte high; -1 none
// A window of w x h put together from WindowChip.bmp (24 bits) as a .png. shape: 0 a window, 1 the speaker's name,
// 2 the date, 3.. one of the five buttons.
std::vector<uint8_t> platinum_window(const std::vector<uint8_t>& chips, int shape, int frame, int w, int h, uint32_t rgb, int alpha);

} // namespace nexas
