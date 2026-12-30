#pragma once

#include "game.h"
#include "opcodes.h"
#include "parfait_remake.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace nexas {

// game_ui_aozora.cpp: Aozora's bars in play.
double aozora_bar_x(Game& g, int kind);
std::string aozora_button_help(Game& g, int row);
void aozora_bar_step(Game& g, std::initializer_list<int> hovered);
void aozora_draw_bar(Game& g, DrawList& list, int kind, double c, bool pinned, int speed);
int aozora_bar_row_at(Game& g, int kind, double c, double px, double py);
int aozora_bar_speed_at(Game& g, double c, double px);
void aozora_draw_event_chip(Game& g, DrawList& list, int event_id, double cx, double cy);
namespace screen_ui { void info_chip(Game& g, DrawList& list, int cx, int cy, int w, int h, int s, double alpha); }

inline constexpr const char* InterfaceSpm = "Interface.spm";

int menu_speed();
void set_menu_speed(int speed);

// A backlog entry's text is a text object of type 0x10: bit 4 → window-type entry 4 → size group 2,
// the message's own font (0x468f2f), column 121 wide (0x465706).
inline TextStyle backlog_style(const GameProfile::Layout& l) {
    TextStyle s;
    s.char_width = l.font_width + l.font_spacing;
    s.row_pitch = l.font_height + l.line_gap;
    s.max_row_width = l.text_width;
    s.kinsoku = l.kinsoku, s.hang_indent = l.hang_indent; // type 0x10 (0x46aa30: types & 0x13)
    return s;
}

inline int backdrop_frames() { return std::max(32 - menu_speed(), 1); }
inline int backlog_entry_frames() { return std::max((32 - menu_speed()) * 8 / 16, 1); }

// The exe's 3D draw (surface +0x20 / +0x44, Direct3D 0x518b30 / 0x5185e0): the corners of a
// rectangle about a pivot through D3DXMatrixRotationYawPitchRoll(-yaw, pitch, roll) (row vectors:
// roll about z, then pitch about x, then yaw about y), seen from d = 3 · max(w, h) / 2 of the
// rectangle drawn: x · d / (z + d) + pivot. Angles in degrees; corners TL TR BR BL.
inline void turn_point(double x, double y, double ox, double oy, double roll, double yaw, double pitch, double d,
                       double& out_x, double& out_y) {
    const double rad = 3.14159265358979323846 / 180;
    double cr = std::cos(roll * rad), sr = std::sin(roll * rad);
    double cp = std::cos(pitch * rad), sp = std::sin(pitch * rad);
    double cy = std::cos(-yaw * rad), sy = std::sin(-yaw * rad);
    x -= ox; y -= oy;
    double x1 = x * cr - y * sr, y1 = x * sr + y * cr;   // roll (z)
    double y2 = y1 * cp, z2 = y1 * sp;                    // pitch (x)
    double x3 = x1 * cy + z2 * sy, z3 = -x1 * sy + z2 * cy; // yaw (y)
    double k = d / (z3 + d);
    out_x = x3 * k + ox;
    out_y = y2 * k + oy;
}

// The tables まじこい.exe builds at start (0x527d80): sin / cos of i / 65536 turns × 1024,
// sqrt(a² + b²) × 1024 and atan2(b, a) in degrees × 1024 for a, b in 0..255, truncated (_ftol).
struct ExeTrig {
    std::vector<int32_t> sin, cos, dist, angle;
    ExeTrig();
    int32_t distance(int32_t x, int32_t y) const;
    int32_t direction(int32_t x, int32_t y) const;
};
const ExeTrig& exe_trig();

// The directions of a blur's copies (table 0x57d678, ended by -999).
extern const int kBlurPatterns[5][10][2];

// How far a row or column jumps in a noise (0x510260, 0x50ffc0): `rate` % of them, by less than `value` pixels.
inline int noise_jump(uint32_t& seed, int value, int rate) {
    auto next = [&] { seed = seed * 0x343fd + 0x269ec3; return static_cast<int>(seed >> 16 & 0x7fff); };
    if (next() % 100 > rate) return 0;
    return next() % (2 * value) - value;
}

} // namespace nexas
