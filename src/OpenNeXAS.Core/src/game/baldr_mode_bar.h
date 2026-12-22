#pragma once

// BALDR SKY's Auto / Skip mode bar buttons (CAutoModeBar / CSkipModeBar, Dive1).
//
// Steam Button.dat rows 87/88 (Auto pin/close, canonical rows 30/31) and 90/91 (Skip
// pin/close, canonical rows 33/34) point at Interface.spm animation ids whose frames
// 148/150 are empty.  The exe draws and hit-tests these four buttons from
// AutoModeBar.spm instead:
//   CAutoModeBar ctor 0x431f3a..0x431ff5 creates CAutoModeBarButton (0x436ad0) for
//   Dive1 Button.dat rows 0x55/0x56 (Steam rows 87/88) and CSlider row 0x57 (Steam 89);
//   CSkipModeBar ctor 0x4339ba..0x433a75 creates rows 0x58/0x59 (Steam 90/91) and
//   slider row 0x5a (Steam 92).
//   CAutoModeBarButton ctor 0x436ad0 loads "AutoModeBar.spm" (0x436d04), takes the
//   Button.dat X/Y (+0x14/+0x18 -> object +0x80/+0x84) and selects animations from the
//   5-dword records at 0x75343c (0x436dc0..0x436dcd):
//     row 0x55: 0, 0, 3, 5, 8   (pin: base 0, hover overlay 3, icon 5, underline 8;
//                                 icon 6 while unpinned, 0x436dd6..0x436dde / 0x436620)
//     row 0x56: 1, 1, 4, 7, 8   (close: base 1, hover overlay 4, icon 7, underline 8)
//   CSkipModeBarButton uses AutoModeBar.spm (0x43f994) and an identical 5-dword record
//   table at 0x753654 (row 0x58/0x59 selected at 0x43fa50..0x43fa5d; unpinned icon 6 when
//   [0x831c4c]==0 at 0x43fa66).
//   Pin toggles are isolated globals: Auto [0x831c48] (toggle 0x431b70, read at
//   0x431c68/0x436dd6), Skip [0x831c4c] (toggle 0x433690, read at 0x433781/0x43fa66).
// AutoModeBar.spm frames (Steam data): 0 pin base 29x29, 1 close base 39x29,
// 2 track 239x29, 3 pin overlay 15x15 at (7,7), 4 close overlay 4x7 at (0,8),
// 5 pin icon 11x10 at (9,9) flag 0, 6 unpinned pin piece 11x10 at (9,-19) flag 0,
// 7 close icon 12x11 at (14,6), 8 underline 79x5 at (0,24).  No external FlipY
// is set on CAutoModeBarButton/CSkipModeBarButton children; frame 6 draws raw at
// (9,-19).  The bar background (Interface.spm animation 32/33) and slider knob
// (Button.dat row 89/92 On/Off/Extra 316..318) are already correct and unchanged.

#include "game.h"
#include <algorithm>

namespace nexas {
namespace baldr_mode_bar {

constexpr const char* kSpm = "AutoModeBar.spm";
constexpr double kHeight = 29.0;
constexpr int kPinBase = 0, kCloseBase = 1;
constexpr int kPinOverlay = 3, kCloseOverlay = 4;
constexpr int kPinPinnedIcon = 5, kPinUnpinnedIcon = 6, kCloseIcon = 7;
constexpr int kUnderline = 8;
constexpr double kUnderlineSourceWidth = 79.0;

inline int pin_row(bool skip) { return skip ? 33 : 30; }

struct Rect {
    double x = 0, y = 0, w = 0, h = 0;
};

// A base button's rectangle: Button.dat X of the mapped Steam row + AutoModeBar.spm base frame.
inline bool button_rect(Game& game, bool skip, int which, double bar_x, double bar_y, Rect& out) {
    if (!game.profile().is_baldr_sky() || which < 0 || which > 1) return false;
    Json d = game.button_def(pin_row(skip) + which);
    if (d.is_null()) return false;
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (!game.spm_rect(kSpm, which == 0 ? kPinBase : kCloseBase, x0, y0, x1, y1)) return false;
    out.x = bar_x + d["X"].as_double() + x0;
    out.y = bar_y + d["Y"].as_double() + y0;
    out.w = x1 - x0;
    out.h = y1 - y0;
    return out.w > 0 && out.h > 0;
}

// 0 = pin, 1 = close, -1 = none.  CButton hit test 0x5d1af0 / CAutoModeBarButton Hit
// 0x436770 use the button's own stored frame coordinates, not the raw canonical row.
inline int button_at(Game& game, double bar_x, double bar_y, double px, double py, bool skip) {
    for (int k = 0; k < 2; ++k) {
        Rect r;
        if (button_rect(game, skip, k, bar_x, bar_y, r) &&
            px >= r.x && px < r.x + r.w && py >= r.y && py < r.y + r.h)
            return k;
    }
    return -1;
}

inline void draw_scaled_frame(Game& game, DrawList& list, int frame, double x, double y, double width,
                              double opacity) {
    for (const auto& p : game.spm_pieces(kSpm, frame)) {
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = game.texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
        item.sx = static_cast<float>(p.sx);
        item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw);
        item.sh = static_cast<float>(p.sh);
        const double sx = width / kUnderlineSourceWidth;
        item.x = static_cast<float>(x + p.dx * sx);
        item.y = static_cast<float>(y + p.dy);
        item.w = static_cast<float>(p.dw * sx);
        item.h = static_cast<float>(p.dh);
        item.opacity = static_cast<float>(opacity * std::clamp(p.alpha, 0, 256) / 256.0);
        if (p.blit != 0 && p.blit != 0x80) item.aux = p.blit;
    }
}

inline void draw_buttons(Game& game, DrawList& list, double bar_x, double bar_y, double opacity,
                         bool skip, bool pinned) {
    if (!game.profile().is_baldr_sky()) return;
    int pin = pin_row(skip);
    Json pd = game.button_def(pin), cd = game.button_def(pin + 1);
    if (pd.is_null() || cd.is_null()) return;
    double px = bar_x + pd["X"].as_double(), py = bar_y + pd["Y"].as_double();
    double cx = bar_x + cd["X"].as_double(), cy = bar_y + cd["Y"].as_double();
    Rect pr, cr;
    bool pin_ok = button_rect(game, skip, 0, bar_x, bar_y, pr);
    bool close_ok = button_rect(game, skip, 1, bar_x, bar_y, cr);
    double pin_w = pin_ok ? pr.w : 29.0, close_w = close_ok ? cr.w : 39.0;

    game.draw_spm(list, kSpm, kPinBase, px, py, opacity);
    game.draw_spm(list, kSpm, pinned ? kPinPinnedIcon : kPinUnpinnedIcon, px, py, opacity);
    game.draw_spm(list, kSpm, kCloseBase, cx, cy, opacity);
    game.draw_spm(list, kSpm, kCloseIcon, cx, cy, opacity);

    if (opacity >= 1.0) {
        ExeButton& pb = game.bar_exe_button(pin);
        double ph = pb.hover_value() / 256.0;
        if (ph > 0) {
            game.draw_spm(list, kSpm, kPinOverlay, px, py, opacity * ph);
            draw_scaled_frame(game, list, kUnderline, px, py, pin_w, opacity * ph);
        }
        ExeButton& cb = game.bar_exe_button(pin + 1);
        double ch = cb.hover_value() / 256.0;
        if (ch > 0) {
            game.draw_spm(list, kSpm, kCloseOverlay, cx, cy, opacity * ch);
            draw_scaled_frame(game, list, kUnderline, cx, cy, close_w, opacity * ch);
        }
    }
}

} // namespace baldr_mode_bar
} // namespace nexas
