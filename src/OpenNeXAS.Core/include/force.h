// BALDR FORCE EXE (2003): BaldrForce.exe, 640x480. Its scripts are Platinum's stack machine (platinum.h) with more
// instructions and builtins of its own; the title, the saves, the settings and the lists are code. The fights on the net are
// not played: a story goes on as if each had been won (docs/engine-notes.md).
#pragma once

#include "scene.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace nexas {

namespace force {
constexpr uint32_t LocalGet = 0x200, LocalSet = 0x201; // what the loader makes of the variables of a script
constexpr int FirstLocal = 0x10000, Replaying = 0x10100, ChapterNow = 0x10101; // where the state keeps them; the number of the replay + 1
constexpr int Speakers = 16, Narrator = 19, ItemWindow = 16; // SceneState::text_windows: the box a found item is named in
constexpr int Replays = 41, Tracks = 30, SaveSlots = 100;
constexpr int Result = 63; // the flag that takes the answer of a question or a menu

// SceneState::ParfaitEffect::type.
enum Effect {
    Show = 0x100,     // + the builtin: something that plays by itself; args 0: its number
    Picture = 0x200,  // a frame of an .ani: args 0 frame, 1 x, 2 y, 3 blit, 4 from, 5 to, 6 step (of 256 a frame)
    Credit = 0x300    // a line of the staff roll: args 0 kind, 1 frame, 2 x, 3 y
};
constexpr int ShowSlot = 0x100, PictureSlot = 0x200, CreditSlot = 0x300;

// Its settings among Settings::options.
enum Option {
    FirstOption = 0x51000,
    TextSpeed = FirstOption, // 0 slow, 1 normal, 2 fast, 3 at once
    FadeSpeed,               // 0 slow, 1 normal, 2 fast
    HelpChips,
    FirstColour,             // of the speakers' letters, 0xRRGGBB
    Colours = 17,
    FirstVoice = FirstColour + Colours, // 1: the speaker's voice is not heard
    Difficulty = FirstVoice + Speakers, // of the fights: 0 very easy, 1 easy, 2 normal, 3 hard
    LastOption
};
int option_default(int option);
int colour_of(int speaker); // the place of its colour
const char* speaker_file(int speaker); // the part of the names of its pictures: "ST_MINO"
} // namespace force

// One of Parfait's tables ("VisualInfo.dat" ...) made of the game's.
std::vector<uint8_t> force_table(const std::string& name, const std::function<std::optional<std::vector<uint8_t>>(const std::string&)>& read);
// A row of VisualInfo.dat with more than one picture over the first: a .bmp.
std::vector<uint8_t> force_visual(int row, const std::function<std::optional<std::vector<uint8_t>>(const std::string&)>& read);
// Its texts: @v voice, @f face, @n, @p and @w a stop, @r letters over others, @m speed, @s size, @a how letters appear.
MessageText parse_force_text(const std::string& utf8);

} // namespace nexas
