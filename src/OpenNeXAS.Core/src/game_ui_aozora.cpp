// Aozora's save bar and save / load list, from Aozora.exe (docs/engine-notes.md, "Aozora and Parfait
// screens against their exes"). The exe keeps the ten list items (CSaveMenu, vtable 0x48192c) for
// its whole run: docked in the save bar in play (state 0), sliding out to the open list when the
// save or load screen opens (0x423000) and back when it closes.
#include "game.h"
#include "game_ui_shared.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>

namespace nexas {

using namespace screen_ui;

namespace {

// A Button.dat record of Aozora (180 bytes; the exe keeps it after a 0x14-byte header, 200 apart
// at [0xa33f3c]): x, y, the .ani, its animations (normal, the one when its variable differs or -1,
// the hover picture or -1; a slider's third is its track width) and the help text.
struct AoButton {
    int x = 0, y = 0;
    std::string ani;
    int anim[3] = {-1, -1, -1};
    std::string help;
    // Parfait: the frame of its animation, and only a hover glow (its picture is in the bar's).
    int step = 0;
    bool glow_only = false;
};

struct AoSystem {
    bool read = false;
    // Parfait.exe (2005) has the same CSaveMenu / CSaveBar / CScrollBar / CTitleBar / CTabBar /
    // CSystemBar design with its numbers in the code and its buttons in a table in the exe (0x46bd50,
    // 0xa0 a row: x, y, frame, type, …, variable +0x98, value +0x9c).
    bool parfait = false;
    int bw = 30;                        // +0x398 ([0xa86f18]): the save bar's width
    int text_x[3] = {-1, 64, 560};      // +0x548 / +0x54c / +0x550: progress, comment, date x
    int glow[3] = {192, 128, 0};        // +0x56c / +0x570 / +0x574 ([0xa870ec..f4]): glow RGB
    int system_bar_x = 505;             // +0x534 ([0xa870b4]): CSystemBar's x
    int extra_bar_x = 448, sound_bar_x = 500; // +0x53c / +0x540 ([0xa870bc] / [0xa870c0])
    int control_bar_x = 195, auto_bar_x = 430; // +0x530 / +0x538 ([0xa870b0] / [0xa870b8])
    int group[16][4] = {};              // +0x578 + 16 g: char width, font size, -, row gap
    std::vector<AoButton> buttons;
    std::vector<std::pair<int, int>> strings; // ConfigString.dat: the config texts' centres
    const AoButton& row(int r) const {
        static const AoButton none;
        return r >= 0 && r < static_cast<int>(buttons.size()) ? buttons[r] : none;
    }
};

bool g_parfait_text = false; // Parfait's 0x4086b0: its outline is the 4 diagonal places

int32_t le32(const std::vector<uint8_t>& d, size_t off) {
    if (off + 4 > d.size()) return 0;
    return static_cast<int32_t>(d[off] | d[off + 1] << 8 | d[off + 2] << 16 | static_cast<uint32_t>(d[off + 3]) << 24);
}

const AoSystem& ao_system(Game& g) {
    static AoSystem s;
    static const Engine* read_for = nullptr;
    if (read_for == &g.engine() && s.read) return s;
    s = AoSystem{};
    read_for = &g.engine();
    g_parfait_text = g.profile().generation == Generation::Parfait;
    if (g.profile().generation == Generation::Parfait) {
        s.parfait = true;
        s.bw = 30;               // 0x1e in CSaveBar / CSaveMenu (0x403af0, 0x422540)
        s.control_bar_x = 0xd8;  // CControlBar (0x4033c0)
        s.system_bar_x = 0x208;  // CSystemBar (0x403e30)
        s.auto_bar_x = 0x1c8;    // CAutoModeBar (0x402e90)
        s.sound_bar_x = 0x208;   // CSoundBar (0x403c20)
        s.buttons.resize(54);
        auto set = [&](int row, int x, int y, const char* ani, int step, const char* help = "") {
            AoButton& b = s.buttons[row];
            b.x = x, b.y = y, b.ani = ani, b.anim[0] = 0, b.step = step, b.glow_only = true, b.help = help;
        };
        // CControlBar rows 1-10 (0x4033c0, table 0x46bd50+stride 0xa0): ControlBarButton.ani frames 0 / 1 / 2.
        static const int ctrl_x[10] = {0, 32, 72, 112, 152, 192, 232, 312, 392, 472};
        static const int ctrl_f[10] = {0, 1, 1, 1, 1, 1, 2, 2, 2, 2};
        static const char* const ctrl_help[10] = {
            "バーを固定します", "ウィンドウを閉じます", "音声を再生します", "過去ログを表示します",
            "オートモードへ移行します", "スキップモードへ移行します", "セーブメニューを開きます",
            "ロードメニューを開きます", "イベントシートを開きます", "設定メニューを開きます"};
        for (int k = 0; k < 10; ++k) set(1 + k, ctrl_x[k], 0, "ControlBarButton.ani", ctrl_f[k], ctrl_help[k]);
        // The save bar's rows 0xb / 0x16 / 0x17 (0x403770): SaveBarButton.ani frames 0-2.
        set(12, 0, 1, "SaveBarButton.ani", 0, "上へスクロールします");
        set(23, 0, 0x219, "SaveBarButton.ani", 1, "下へスクロールします");
        set(24, 0, 0x23a, "SaveBarButton.ani", 2, "バーを固定します");
        // CSystemBar rows 0x18-0x1a, CTabBar rows 0x96-0x99 (config) / 0x9a-0x9e (save):
        // ControlBarButton.ani frame 2 (80 wide) at the table's x.
        static const char* const sys_help[3] = {"タイトル画面に戻ります", "ゲームを終了します", "メニューを閉じます"};
        for (int k = 0; k < 3; ++k) set(25 + k, 8 + 80 * k, 0, "ControlBarButton.ani", 2, sys_help[k]);
        // CAutoModeBar (0x402e90): pin 0x1d (rel x 0, frame 0), off 0x1b (rel x 32, frame 1),
        // speed slider 0x1c at (0x23a - 0x1c8 = 114, 0x267 - 600 = 15), width 0x9c (156), range 0x20.
        set(28, 0, 0, "ControlBarButton.ani", 0, "バーを固定します");
        set(29, 32, 0, "ControlBarButton.ani", 1, "オートモードを終了します");
        s.buttons[30].x = 0x23a - 0x1c8, s.buttons[30].y = 0x267 - 600;
        s.buttons[30].ani = "Slider.ani", s.buttons[30].anim[0] = 0, s.buttons[30].anim[2] = 0x9c;
        s.buttons[30].help = "オートモードの速度を変更します";
        static const char* const cfg_tab_help[4] = {
            "システム関連の項目へ移動します", "メッセージ関連の項目へ移動します",
            "サウンド関連の項目へ移動します", "キー入力関連の項目へ移動します"};
        for (int k = 0; k < 4; ++k) set(31 + k, 80 * k, 0, "ControlBarButton.ani", 2, cfg_tab_help[k]);
        static const char* const save_tab_help[5] = {
            "１番のデータに移動します", "２５番のデータに移動します", "５０番のデータに移動します",
            "７５番のデータに移動します", "オートセーブのデータに移動します"};
        for (int k = 0; k < 5; ++k) set(35 + k, 80 * k, 0, "ControlBarButton.ani", 2, save_tab_help[k]);
        // CSoundBar rows 0xa3-0xa7 (0x403c20, table 0x472330): ControlBarButton.ani frames 1,1,1,1,2.
        static const char* const sound_help[5] = {
            "前の曲を再生します", "曲を再生します", "次の曲を再生します", "曲を停止します", "タイトル画面に戻ります"};
        for (int k = 0; k < 4; ++k) set(40 + k, 8 + 40 * k, 0, "ControlBarButton.ani", 1, sound_help[k]);
        set(44, 168, 0, "ControlBarButton.ani", 2, sound_help[4]);
        // CExtraMode buttons rows 0xa8-0xaa (0x40e310, table 0x472650): ExtraModeButton.ani frames 0-2.
        set(45, 426, 0, "ExtraModeButton.ani", 0, "ＣＧモードへ移行します");
        set(46, 538, 0, "ExtraModeButton.ani", 1, "音楽モードへ移行します");
        set(47, 650, 0, "ExtraModeButton.ani", 2, "回想モードへ移行します");
        // CTabBar EventSheet rows 0x9f-0xa2 (0x404090, frame 2): 4 quarters at x=0,80,160,240.
        static const char* const ev_tab_help[4] = {
            "第１クォーターへ移動します", "第２クォーターへ移動します",
            "第３クォーターへ移動します", "第４クォーターへ移動します"};
        for (int k = 0; k < 4; ++k) set(48 + k, 80 * k, 0, "ControlBarButton.ani", 2, ev_tab_help[k]);
        s.read = true;
        return s;
    }
    if (auto d = g.engine().read_any("System.dat"); d && d->size() >= 0x678) {
        s.bw = le32(*d, 0x398);
        s.system_bar_x = le32(*d, 0x534);
        s.extra_bar_x = le32(*d, 0x53c), s.sound_bar_x = le32(*d, 0x540);
        s.control_bar_x = le32(*d, 0x530), s.auto_bar_x = le32(*d, 0x538);
        for (int k = 0; k < 3; ++k) s.text_x[k] = le32(*d, 0x548 + 4 * k), s.glow[k] = le32(*d, 0x56c + 4 * k);
        for (int gi = 0; gi < 16; ++gi)
            for (int k = 0; k < 4; ++k) s.group[gi][k] = le32(*d, 0x578 + 16 * gi + 4 * k);
    }
    if (auto d = g.engine().read_any("Button.dat")) {
        for (size_t o = 0; o + 180 <= d->size(); o += 180) {
            AoButton b;
            b.x = le32(*d, o);
            b.y = le32(*d, o + 4);
            const char* name = reinterpret_cast<const char*>(d->data() + o + 8);
            b.ani.assign(name, strnlen(name, 32));
            for (int k = 0; k < 3; ++k) b.anim[k] = le32(*d, o + 40 + 4 * k);
            const char* help = reinterpret_cast<const char*>(d->data() + o + 52);
            b.help = sjis_to_utf8(std::string_view(help, strnlen(help, 128)));
            s.buttons.push_back(b);
        }
    }
    if (auto d = g.engine().read_any("ConfigString.dat"))
        for (size_t o = 0; o + 8 <= d->size(); o += 8) s.strings.push_back({le32(*d, o), le32(*d, o + 4)});
    s.read = true;
    return s;
}

// The frame an .ani animation shows first (every animation these screens use has one step, or
// steps the exe picks by index: SaveMenuNo.ani's digits).
int ani_frame(Game& g, const std::string& file, int anim, int step = 0) {
    const SpmAnimation* a = g.engine().spm_animation(file, anim);
    if (!a || step < 0 || step >= static_cast<int>(a->steps.size())) return -1;
    return a->steps[step].frame;
}

void draw_ani(Game& g, DrawList& list, const std::string& file, int anim, int step, double x, double y, double opacity = 1,
              int32_t blit = 0, uint32_t colour = 0) {
    int f = ani_frame(g, file, anim, step);
    if (f >= 0) g.draw_spm(list, file, f, x, y, opacity, blit, colour);
}

bool ani_size(Game& g, const std::string& file, int anim, double& w, double& h, double& x0, double& y0) {
    double x1, y1;
    int f = ani_frame(g, file, anim);
    if (f < 0 || !g.spm_rect(file, f, x0, y0, x1, y1)) return false;
    w = x1 - x0, h = y1 - y0;
    return true;
}

// The items added since `first` cut to the rectangle (the exe's clip 0xa4 calls: the config and its
// controls draw inside (0, 35) - (W, H - bw - 35)).
void clip_items(DrawList& list, size_t first, double x, double y, double w, double h) {
    for (size_t i = first; i < list.items.size(); ++i) {
        DrawItem& it = list.items[i];
        double l = x, t = y, r = x + w, b = y + h;
        if (it.clip_w > 0) {
            l = std::max<double>(l, it.clip_x), t = std::max<double>(t, it.clip_y);
            r = std::min<double>(r, it.clip_x + it.clip_w), b = std::min<double>(b, it.clip_y + it.clip_h);
        }
        it.clip_x = static_cast<float>(l), it.clip_y = static_cast<float>(t);
        it.clip_w = static_cast<float>(std::max(0.0, r - l)), it.clip_h = static_cast<float>(std::max(0.0, b - t));
        if (it.clip_w <= 0 || it.clip_h <= 0) it.opacity = 0;
    }
}

// A CString's font type as size group (the exe measures type 0x20 with group 9's width
// [0xa87188], 0x80 with group 12's [0xa871b8 / bc], 0x100 with group 13's height [0xa871cc],
// 0x800 with group 11's [0xa871a8 / ac]).
TextStyle pf_style(int type, uint32_t rgb, double max_width);
int text_decoration(Game& g);

int ao_var(Game& g, int var);
int g_decoration = 1; // [0xa8692c] (文字装飾, config rows 106-108): 0 shadow, 1 outline (its start), 2 none
bool g_aozora_gradient = true; // [0xa86884] (グラデーション, CChar 0x4038d0: +0x40 top / -0x40 bottom)
bool g_bold_text = false;      // Aozora [0xa86880] / Parfait [0xe9a6bc] (フォントを太字にします)

TextStyle ao_style(const AoSystem& s, int type, uint32_t rgb, double max_width) {
    if (s.parfait) return pf_style(type, rgb, max_width);
    // 0x4313e0's table: 1, 2, 0x10 → 2; 4 → 7; 8 → 8; 0x20 → 9; 0x40 → 10; 0x80 → 12; 0x100 → 13;
    // 0x200, 0x400 → 14; 0x800 → 11; 0x1000 → 15.
    int g = 9;
    switch (type) {
    case 1: case 2: case 0x10: g = 2; break;
    case 4: g = 7; break;
    case 8: g = 8; break;
    case 0x40: g = 10; break;
    case 0x80: g = 12; break;
    case 0x100: g = 13; break;
    case 0x200: case 0x400: g = 14; break;
    case 0x800: g = 11; break;
    case 0x1000: g = 15; break;
    default: break;
    }
    TextStyle t;
    t.char_width = s.group[g][0] > 0 ? s.group[g][0] : 14;
    t.font_size = s.group[g][1] > 0 ? s.group[g][1] : 17;
    t.row_pitch = t.font_size + s.group[g][3];
    t.max_row_width = max_width;
    t.top = t.bottom = 0xFF000000u | rgb;
    t.gradient = false;
    t.outline = 0;
    t.bold = g_bold_text;
    return t;
}

// Parfait's CString sizes (0x4267e0, +0x90 / +0x94 / +0xa0): 1 / 2 / 4 / 8 20 × 30 (8 between
// rows), 0x10 12 × 18, 0x20 14 × 21, 0x40 20 × 30, 0x80 16 × 24, 0x100 14 × 21 (6), 0x200 14 × 21,
// 0x400 14 × 21 (8).
TextStyle pf_style(int type, uint32_t rgb, double max_width) {
    int cw = 14, size = 21, gap = 0;
    switch (type) {
    case 1: case 2: case 4: case 8: cw = 20, size = 30, gap = 8; break;
    case 0x10: cw = 12, size = 18; break;
    case 0x40: cw = 20, size = 30; break;
    case 0x80: cw = 16, size = 24; break;
    case 0x100: gap = 6; break;
    case 0x400: gap = 8; break;
    default: break;
    }
    TextStyle t;
    t.char_width = cw, t.font_size = size, t.row_pitch = size + gap;
    t.max_row_width = max_width;
    t.top = t.bottom = 0xFF000000u | rgb;
    t.gradient = false;
    t.outline = 0;
    t.bold = g_bold_text;
    return t;
}

// A text surface as 0x405090 draws it: with [0xa8692c] = 0 a shadow 2 px right and down, with 1 an
// outline (the 8 places 1 px around), each blit 0x20000 (black) at 3/4 of the alpha; then the text.
void ao_text(DrawList& list, const std::string& utf8, const TextStyle& st, double x, double y, double opacity) {
    std::string text = utf8;
    for (size_t at; (at = text.find("@n")) != std::string::npos;) text.replace(at, 2, "\n");
    std::u32string u = utf8_to_utf32(text);
    TextStyle shadow = st;
    shadow.top = shadow.bottom = 0xFF000000u;
    if (g_decoration == 0) {
        draw_text(list, u, {}, shadow, x + 2, y + 2 + Game::GlyphTop, 1 << 30, opacity * 0.75);
    } else if (g_decoration == 1) {
        static const int around[8][2] = {{1, 1}, {-1, 1}, {1, -1}, {-1, -1}, {1, 0}, {0, 1}, {-1, 0}, {0, -1}};
        for (int k = 0; k < (g_parfait_text ? 4 : 8); ++k) {
            const auto& d = around[k];
            draw_text(list, u, {}, shadow, x + d[0], y + d[1] + Game::GlyphTop, 1 << 30, opacity * 0.75);
        }
    }
    TextStyle body = st;
    if (g_aozora_gradient && !g_parfait_text) {
        auto shift = [](uint32_t c, int d) {
            int r = std::clamp(static_cast<int>((c >> 16) & 0xff) + d, 0, 255);
            int g = std::clamp(static_cast<int>((c >> 8) & 0xff) + d, 0, 255);
            int b = std::clamp(static_cast<int>(c & 0xff) + d, 0, 255);
            return 0xFF000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
        };
        body.top = shift(st.top, 0x40);
        body.bottom = shift(st.top, -0x40);
        body.gradient = true;
    }
    draw_text(list, u, {}, body, x, y + Game::GlyphTop, 1 << 30, opacity);
}

int cp932_bytes(const std::string& utf8) {
    int n = 0;
    for (char32_t c : utf8_to_utf32(utf8)) n += (c < 0x80 || (c >= 0xFF61 && c <= 0xFF9F)) ? 1 : 2;
    return n;
}

// The glow colour of a hovered item or button (0x427dd5, 0x402fb0): (v × R / 255, v × G / 255,
// v × B / 255), R, G, B from System.dat +0x56c / +0x570 / +0x574.
uint32_t glow_of(const AoSystem& s, int v) {
    auto ch = [&](int c) { return static_cast<uint32_t>((v * c / 255) & 0xff); };
    return ch(s.glow[0]) << 16 | ch(s.glow[1]) << 8 | ch(s.glow[2]);
}

// A CButton's or CSlider's hover (0x402fb0 / 0x42dc50): `on` up 0x20 a frame to 0xc0 while
// hovered, then `pulse` bouncing 0 ↔ top (0xc0, a slider's 0x80) by 4; down 0x20 a frame after.
// Entering (0x402e50) and leaving (0x402e70) put the pulse back to 0.
struct AoGlow {
    int on = 0, pulse = 0, dir = 4, top = 0xc0;
    int on_max = 0xc0, on_step = 0x20, pulse_step = 4; // Parfait's CButton (0x405b00): to 0x80, then 0 ↔ 0x60 by 2
    bool hovered = false;
    void parfait() { on_max = 0x80, top = 0x60, pulse_step = 2, dir = 2; }
    void hover(bool h) {
        if (h != hovered) pulse = 0, dir = pulse_step;
        hovered = h;
    }
    void step() {
        if (hovered) {
            if (on >= on_max) {
                pulse += dir;
                if (pulse == 0 || pulse == top) dir = -dir;
            } else {
                on = std::min(on_max, on + on_step);
            }
        } else if (on >= 1) {
            on = std::max(0, on - on_step);
        }
    }
    int value() const { return on - pulse; }
};

// A CButton (vtable 0x4802d4; draw 0x403090) of Button.dat `row` on its parent at (px, py) whose
// alpha is a: its first animation while its variable holds its value (or it has none, or no
// second animation), else its second. Under 256 the picture alone at a; at 256 the picture, then
// its hover picture at the glow's value, or without one the picture again added in the glow colour.
void ao_button(Game& g, DrawList& list, const AoSystem& s, int row, double px, double py, int a, bool selected,
               const AoGlow& glow) {
    const AoButton& b = s.row(row);
    if (b.ani.empty()) return;
    int anim = b.anim[1] < 0 || selected ? b.anim[0] : b.anim[1];
    double x = px + b.x, y = py + b.y;
    if (b.glow_only) { // Parfait's CButton (0x405b50): its frame added (blit 0x100) at the glow
        if (a >= 256 && glow.value() > 0) draw_ani(g, list, b.ani, anim, b.step, x, y, glow.value() / 256.0, 0x100);
        return;
    }
    if (a < 256) {
        if (anim >= 0) draw_ani(g, list, b.ani, anim, 0, x, y, std::max(0, a) / 256.0);
        return;
    }
    if (anim >= 0) draw_ani(g, list, b.ani, anim, 0, x, y);
    if (b.anim[2] < 0) {
        if (anim >= 0) draw_ani(g, list, b.ani, anim, 0, x, y, 1, 0x2000, glow_of(s, glow.value()));
    } else if (glow.value() > 0) {
        draw_ani(g, list, b.ani, b.anim[2], 0, x, y, glow.value() / 256.0);
    }
}

// Inside its hover picture's rectangle, or its first animation's (0x403340 → 0x402f10), with pixel alpha check.
bool ao_button_hit(Game& g, const AoSystem& s, int row, double px, double py, double mx, double my) {
    const AoButton& b = s.row(row);
    int anim = b.anim[2] >= 0 ? b.anim[2] : b.anim[0];
    double w = 0, h = 0, x0 = 0, y0 = 0, x1, y1;
    if (b.ani.empty() || anim < 0) return false;
    int f = ani_frame(g, b.ani, anim, b.step);
    if (f < 0 || !g.spm_rect(b.ani, f, x0, y0, x1, y1)) return false;
    w = x1 - x0, h = y1 - y0;
    double x = px + b.x + x0, y = py + b.y + y0;
    if (mx < x || mx >= x + w || my < y || my >= y + h) return false;
    // Aozora 0x402f10: surface->vt[0x98](src_x, src_y) != 0 rejects transparent pixels.
    if (!s.parfait) {
        const auto& pcs = g.spm_pieces(b.ani, f);
        if (!pcs.empty()) {
            double lx = mx - (px + b.x), ly = my - (py + b.y);
            bool any = false;
            for (const auto& pc : pcs)
                if (g.engine().piece_opaque(pc, lx, ly)) { any = true; break; }
            if (!any) return false;
        }
    }
    return true;
}

// CTitleBar (vtable 0x4809ec; 0x431db0, update 0x431e20, draw 0x431d00, close 0x431d90):
// TitleBar.ani animation 0 (save), 1 (load) or 2 (config) at (0, c × 35 / 36 - 35), alpha c / 36,
// c by steps of 8 … 1 to 36 and back out; at (0, 0) once in.
struct AoTitleBar {
    int anim = 0, state = 0, step_n = 8, c = 0;
    int frame = 0; // Parfait (0x42a2a0): TitleBar.ani's one animation, frame 0 save / 1 load / 2 config
    void close() { state = 2, step_n = 8, c = 36; }
    bool gone() const { return state == 3; }
    void step(bool instant = false) {
        if (state == 0) {
            if (instant) { state = 1, c = 36, step_n = 0; return; }
            c += step_n--;
            if (step_n == 0) state = 1, c = 36;
        } else if (state == 2) {
            if (instant) { state = 3, c = 0, step_n = 0; return; }
            c -= step_n--;
            if (step_n == 0) state = 3, c = 0;
        }
    }
    void draw(Game& g, DrawList& list) const {
        if (state == 3) return;
        if (state == 1) draw_ani(g, list, "TitleBar.ani", anim, frame, 0, 0);
        else draw_ani(g, list, "TitleBar.ani", anim, frame, 0, c * 35 / 36 - 35, c / 36.0);
    }
};

// CScrollBar (vtable 0x480464; init 0x42b5c0, update 0x42b250, draw 0x42b340, close 0x42b4f0) at
// x W - bw from y 35 to H - bw - 35: the track ScrollBar.ani 0 at the top, 1 every its height, 2 at
// the bottom; the thumb (shown × track / total + 1 high) 3, 4 repeated, 5, at track × pos / total.
// It waits a frame, slides in 6 frames (x + bw - 5 c, alpha c / 5), then pulses animations 6 / 7
// (0 ↔ 0x80 by 4) at the save bar's up / down buttons (rows 12 / 23) while pos can move that way.
struct AoScrollBar {
    int total = 1, shown = 1;
    // Parfait (0x46038c; 0x422ec0 / 0x423110 / 0x423200): ScrollBar.ani 0 every 16 px for the track,
    // 1's frames 0 / 1 every 16 / 2 for the thumb; the arrows animation 2 frame 0 / 1 at (0x308, 7) /
    // (0x308, 0x21d), added (blit 0x100) at the pulse.
    bool parfait = false;
    int state = 0, wait = 1, c = 0, pulse = 0, dir = 4;
    // Input (CMain 0x41313b on Button.dat row 0): a press on the bar (0x42b570: x from W - bw, y 35 to
    // H - bw - 35) above the thumb pages back, below it pages on (0x4122a0 / 0x4123c0), on it starts a
    // drag (CMain +0x124, 0x415603): pos = pos at the press + (y - y at the press) × total / track.
    bool dragging = false;
    int drag_pos = 0, drag_y = 0;
    int track(const AoSystem& s) const { return static_cast<int>(H) - s.bw - 70; }
    bool hit(const AoSystem& s, double px, double py) const {
        return state == 1 && px >= W - s.bw && px < W && py >= 35 && py < H - s.bw - 35;
    }
    // 0x42b500: 0 above the thumb (+0x7c), 2 on it (to +0x84), 1 below.
    int zone(const AoSystem& s, double py, int pos) const {
        int top = 35 + track(s) * pos / total, bottom = 35 + track(s) * (shown + pos) / total + 1;
        if (py < top) return 0;
        return py <= bottom ? 2 : 1;
    }
    int drag_to(const AoSystem& s, double py) const {
        return drag_pos + (static_cast<int>(py) - drag_y) * total / std::max(1, track(s));
    }
    void draw_parfait(Game& g, DrawList& list, const AoSystem& s, int pos) const;
    void close() { state = 2; }
    bool gone() const { return state == 2 && c <= 0; }
    void step(bool instant = false) {
        if (state == 0) {
            if (instant) { wait = 0, c = 6, state = 1; return; }
            if (wait > 0) --wait;
            else if (++c == 6) state = 1;
        } else if (state == 1) {
            pulse += dir;
            if (pulse == 0 || pulse == 0x80) dir = -dir;
        } else if (c > 0) {
            if (instant) c = 0;
            else --c;
        }
    }
    void draw(Game& g, DrawList& list, const AoSystem& s, int pos, double bar_x) const {
        if (c <= 0 && state != 1) return;
        if (parfait) return draw_parfait(g, list, s, pos);
        double x0 = W - s.bw, top = 35, h = H - s.bw - 35 - top;
        double dx = state == 1 ? 0 : s.bw - 5.0 * c;
        double a = state == 1 ? 1.0 : std::min(1.0, c / 5.0);
        auto piece_h = [&](int anim) {
            double w, ph, ax, ay;
            return ani_size(g, "ScrollBar.ani", anim, w, ph, ax, ay) ? ph : 10.0;
        };
        auto column = [&](int first, double y0, double len) {
            draw_ani(g, list, "ScrollBar.ani", first, 0, x0 + dx, y0, a);
            double step_h = piece_h(first + 1);
            for (double py = piece_h(first); py < len - piece_h(first + 2); py += step_h)
                draw_ani(g, list, "ScrollBar.ani", first + 1, 0, x0 + dx, y0 + py, a);
            draw_ani(g, list, "ScrollBar.ani", first + 2, 0, x0 + dx, y0 + len - piece_h(first + 2), a);
        };
        column(0, top, h);
        column(3, top + static_cast<int>(h * pos) / total, static_cast<int>(shown * h) / total + 1);
        if (state != 1) return;
        double pa = pulse / 256.0;
        const AoButton& up = s.row(12);
        const AoButton& down = s.row(23);
        if (pos != 0) draw_ani(g, list, "ScrollBar.ani", 6, 0, bar_x + up.x, up.y, pa);
        if (pos != total - shown) draw_ani(g, list, "ScrollBar.ani", 7, 0, bar_x + down.x, down.y, pa);
    }
};

void AoScrollBar::draw_parfait(Game& g, DrawList& list, const AoSystem& s, int pos) const {
    double x0 = W - s.bw, top = 35, h = H - s.bw - 35 - top;
    double dx = state == 1 ? 0 : (6 - c) * 5.0;
    double a = state == 1 ? 1.0 : std::min(1.0, c / 5.0);
    draw_ani(g, list, "ScrollBar.ani", 0, 0, x0 + dx, top, a);
    for (double y = 16; y < h - 16; y += 16) draw_ani(g, list, "ScrollBar.ani", 0, 0, x0 + dx, top + y, a);
    draw_ani(g, list, "ScrollBar.ani", 0, 0, x0 + dx, top + h - 16, a);
    double ty = top + static_cast<int>(h * pos) / total, th = static_cast<int>(shown * h) / total + 1;
    draw_ani(g, list, "ScrollBar.ani", 1, 0, x0 + dx, ty, a);
    for (double y = 16; y < th - 16; y += 16) draw_ani(g, list, "ScrollBar.ani", 1, 1, x0 + dx, ty + y, a);
    draw_ani(g, list, "ScrollBar.ani", 1, 2, x0 + dx, ty + th - 16, a);
    if (state != 1) return;
    if (pos != 0) draw_ani(g, list, "ScrollBar.ani", 2, 0, 0x308, 7, pulse / 256.0, 0x100);
    if (pos != total - shown) draw_ani(g, list, "ScrollBar.ani", 2, 1, 0x308, 0x21d, pulse / 256.0, 0x100);
}

// A menu's scroll bar input: true when the event was the bar's. set(pos) takes the new position
// (kept in range by the menu); up / down are the page steps.
template <class Set>
bool scroll_bar_input(Game& g, AoScrollBar& sb, int type, double x, double y, int button, int pos, int up, int down, Set set) {
    const AoSystem& s = ao_system(g);
    if (type == 2 && button == 0) {
        bool was = sb.dragging;
        sb.dragging = false;
        return was;
    }
    if (type == 0 && sb.dragging) {
        set(sb.drag_to(s, y));
        return true;
    }
    if (type != 1 || button != 0 || !sb.hit(s, x, y)) return false;
    switch (sb.zone(s, y, pos)) {
    case 0: set(pos - up); break;
    case 1: set(pos + down); break;
    default: sb.dragging = true, sb.drag_pos = pos, sb.drag_y = static_cast<int>(y); break;
    }
    return true;
}

// CTabBar (vtable 0x4818cc; init 0x431af0, show 0x431c20, update 0x431b40, draw 0x431bb0, close
// 0x431be0): TabBar.ani animation 1 with rows 35-39 for the save list, 0 with rows 31-34 for the
// config, at (x, H - bw - 35); x 5 px a frame from -bw to 0 once shown and back, alpha (x + bw) ×
// 256 / bw. Closing takes its buttons away at once.
struct AoTabBar {
    int anim = 0, first = 31, last = 34;
    int frame = 0; // Parfait (0x404090): TabBar.ani frame 1 save / 0 config / 2 extras
    double x = -30;
    bool shown = false, buttons = false;
    AoGlow glow[8];
    void show() { shown = buttons = true; }
    void close() { shown = buttons = false; }
    bool gone(const AoSystem& s) const { return !shown && x <= -s.bw; }
    int alpha(const AoSystem& s) const { return static_cast<int>((x + s.bw) * 256 / s.bw); }
    double y(const AoSystem& s) const { return H - s.bw - 35; }
    void step(const AoSystem& s, bool instant = false) {
        if (instant) x = shown ? 0.0 : static_cast<double>(-s.bw);
        else x = shown ? std::min(0.0, x + 5) : std::max<double>(-s.bw, x - 5);
        for (auto& gl : glow) gl.step();
    }
    void draw(Game& g, DrawList& list, const AoSystem& s) const {
        if (!shown && x <= -s.bw) return;
        draw_ani(g, list, "TabBar.ani", anim, frame, x, y(s), alpha(s) / 256.0);
        if (buttons)
            for (int r = first; r <= last; ++r) ao_button(g, list, s, r, x, y(s), alpha(s), true, glow[r - first]);
    }
    int hit(Game& g, const AoSystem& s, double mx, double my) const {
        if (!buttons) return -1;
        for (int r = first; r <= last; ++r)
            if (ao_button_hit(g, s, r, x, y(s), mx, my)) return r;
        return -1;
    }
};

// CSystemBar (vtable 0x4816ec; init 0x431a20, update 0x4319a0, draw 0x4099e0): SystemBar.png at
// (System.dat +0x534, y), y 5 px a frame between H and H - bw, alpha ((H - y - bw) × 256) / bw +
// 256; its buttons rows 25 (title), 26 (exit), 27 (close the menu). Shown with the tab bar
// (0x42db20), hidden when the menu closes (0x42e0a0).
struct AoSystemBar {
    double y = 600;
    bool shown = false;
    AoGlow glow[3];
    int alpha(const AoSystem& s) const { return static_cast<int>(((H - y - s.bw) * 256) / s.bw + 256); }
    bool gone() const { return !shown && y >= H; }
    void step(const AoSystem& s, bool instant = false) {
        if (instant) y = shown ? static_cast<double>(H - s.bw) : static_cast<double>(H);
        else y = shown ? std::max<double>(H - s.bw, y - 5) : std::min<double>(H, y + 5);
        for (auto& gl : glow) gl.step();
    }
    void draw(Game& g, DrawList& list, const AoSystem& s) const {
        if (y >= H) return;
        int a = alpha(s);
        g.draw_asset(list, s.parfait ? "SystemBar.bmp" : "SystemBar.png", s.parfait ? "SystemBar-msk.fil" : "", s.system_bar_x, y,
                     std::clamp(a, 0, 256) / 256.0);
        for (int k = 0; k < 3; ++k) ao_button(g, list, s, 25 + k, s.system_bar_x, y, a, true, glow[k]);
    }
    int hit(Game& g, const AoSystem& s, double mx, double my) const {
        if (!shown) return -1;
        for (int k = 0; k < 3; ++k)
            if (ao_button_hit(g, s, 25 + k, s.system_bar_x, y, mx, my)) return 25 + k;
        return -1;
    }
};

// The hovers of a bar's buttons: each glow follows whether `row` is the one under the pointer,
// with the system sound 0 on entering.
void hover_glows(Game& g, AoGlow* glows, int first, int count, int row) {
    for (int k = 0; k < count; ++k) {
        bool on = first + k == row;
        if (on && !glows[k].hovered) g.play_system_se(0);
        glows[k].hover(on);
    }
}

// A CMessageBox: Aozora uses MessageBox.png at System.dat +0x504/+0x508 (0x480ea4);
// Parfait uses MessageBox.bmp + MessageBox-msk.fil centered at (400, 284) with 14x21 yellow text (0x41fa80).
void ao_message_box(Game& g, DrawList& list, const std::string& utf8, int fade) {
    if (fade <= 0 || utf8.empty()) return;
    double f = std::min(fade, 6) / 6.0;
    std::string text = utf8;
    for (size_t at; (at = text.find("@n")) != std::string::npos;) text.replace(at, 2, "\n");
    std::u32string u = utf8_to_utf32(text);

    AssetRef box = g.engine().find("MessageBox.png", {"System"});
    int bw = 0, bh = 0;
    if (box.valid() && g.engine().size_of(box, bw, bh)) {
        const GameProfile::Layout& l = g.layout();
        g.draw_texture(list, {box.archive, box.file, false, {}}, l.notice_box_x, l.notice_box_y, bw, bh, f * 0xe0 / 256.0);
        TextStyle st;
        st.char_width = l.font_width + l.font_spacing;
        st.font_size = l.font_height;
        st.row_pitch = l.font_height + l.line_gap;
        st.max_row_width = bw;
        st.gradient = false;
        st.top = st.bottom = 0xFFFFFFFF;
        double bottom = 0;
        for (const auto& run : layout_text(u, {}, st)) bottom = std::max(bottom, run.y + run.h);
        double tw = text_width(u, st);
        draw_text(list, u, {}, st, l.notice_box_x + (bw - tw) / 2, l.notice_box_y + (bh - bottom - 10) / 2 + Game::GlyphTop, 1 << 30, f);
        return;
    }
    AssetRef pbox = g.engine().find("MessageBox.bmp", {"System"});
    if (!pbox.valid() || !g.engine().size_of(pbox, bw, bh)) return;
    double bx = (W - bw) * 0.5, by = 284.0 - bh * 0.5; // Parfait CMessageBox_Init_0041fa80: center (400, 0x11c)
    g.draw_asset(list, "MessageBox.bmp", "MessageBox-msk.fil", bx, by, f * 0xe0 / 256.0);
    TextStyle st = pf_style(0x400, 0xFFFF00u, bw);
    st.char_width = 14;
    st.font_size = 21;
    st.row_pitch = 21 + 8;
    st.centered = true;
    st.parfait_wrap = true;
    double bottom = 0;
    for (const auto& run : layout_text(u, {}, st)) bottom = std::max(bottom, run.y + run.h);
    draw_text(list, u, {}, st, bx, 284.0 - bottom * 0.5 + Game::GlyphTop, 1 << 30, f);
}

int g_thumb_version = 0; // bumped on each save, so a thumbnail is read again

constexpr int SlotRows = 99, AutoRows = 10, Rows = SlotRows + AutoRows, Shown = 10;
constexpr int MenuW = 770, MenuH = 50; // SaveMenu.ani's frames

class AozoraSaveScreen : public GameScreen {
public:
    AozoraSaveScreen(Game& game, bool docked, bool save) : GameScreen(game), docked_(docked), save_(save) {
        const AoSystem& s = ao_system(game);
        page() = std::clamp(page(), 0, Rows - Shown);
        bar_x_ = game.save_bar_left();
        title_.anim = save ? 0 : 1;
        // [0xa86918], the last manual slot saved (kept in Settings 0x10918; fallback newest in 0..98, never AUTO).
        if (!s.parfait) {
            auto it = game.settings().options.find(0x10918);
            if (it != game.settings().options.end() && it->second >= 0 && it->second < SlotRows) {
                newest_ = it->second;
            } else {
                std::string best;
                for (int k = 0; k < SlotRows; ++k) {
                    Json info = game.engine().save_info(k + 1);
                    if (info.is_null()) continue;
                    std::string t = info["Time"].as_string();
                    if (t > best) best = t, newest_ = k;
                }
            }
        } else {
            std::string best;
            for (int k = 0; k < Rows; ++k) {
                Json info = game.engine().save_info(k + 1);
                if (info.is_null()) continue;
                std::string t = info["Time"].as_string();
                if (t > best) best = t, newest_ = k;
            }
        }
        scroll_.total = Rows, scroll_.shown = Shown;
        tabs_.anim = 1, tabs_.first = 35, tabs_.last = 39, tabs_.x = -s.bw;
        if (s.parfait) { // the same objects, drawn Parfait's way (0x41e320)
            title_.anim = 0, title_.frame = save ? 0 : 1;
            tabs_.anim = 0, tabs_.frame = 1;
            scroll_.parfait = true;
            for (auto& gl : bar_glow_) gl.parfait();
            for (auto& gl : tabs_.glow) gl.parfait();
            for (auto& gl : sys_.glow) gl.parfait();
        }
        bool instant = game.settings().effect_speed(95) >= 32; // Aozora 0x427e70 (DAT_00a86894) / Parfait 0x4227b0 (DAT_00e9a6d0)
        if (!docked) game.play_system_se(4); // Aozora 0x427b10 / Parfait 0x4227b0: SystemSE_Menu (4)
        for (int i = 0; i < Shown; ++i) {
            items_[i].x = docked ? W : (instant ? 0.0 : bar_x_);
            if (!docked) { // 0x427e70: state 1, waiting its index frames (or state 3 immediately if instant)
                items_[i].state = instant ? 3 : 1;
                items_[i].p = instant ? 78 : i;
            }
        }
    }

    bool backdrop() const override { return !docked_; }

    // Hosted in another menu (the config): the bar's up / down buttons and the wheel move that
    // menu instead, and the items take no input.
    std::function<void(int)> bar_scroll;

    void begin_close() override {
        if (closing_) return;
        closing_ = true;
        panel_close();
        game_.hide_help();
        bool instant = game_.settings().effect_speed(95) >= 32;
        for (auto& it : items_) { // 0x427ad0: state 4, 12 frames back to the bar
            it.state = instant ? 0 : 4;
            it.step = instant ? 0 : 12;
            it.p = instant ? 0 : 78;
            if (instant) it.x = bar_x_;
        }
        title_.close();
        scroll_.close();
        tabs_.close();
        sys_.shown = false;
    }
    bool closed() const override {
        if (!closing_) return false;
        for (const auto& it : items_)
            if (it.state != 0) return false;
        const AoSystem& s = ao_system(game_);
        return title_.gone() && scroll_.gone() && tabs_.gone(s) && sys_.gone();
    }

    // The open list (save or load screen).
    void draw(DrawList& list) override {
        tick();
        g_decoration = text_decoration(game_);
        const AoSystem& s = ao_system(game_);
        draw_bar(list, bar_x_, 256);
        for (int i = 0; i < Shown; ++i) draw_item(list, s, i, items_[i].x, 1.0);
        scroll_.draw(game_, list, s, page(), bar_x_);
        title_.draw(game_, list);
        tabs_.draw(game_, list, s);
        sys_.draw(game_, list, s);
        draw_new_icons(list);
        draw_panels(list, s);
    }

    // The save bar in play: the bar, its buttons and the items at its x (state 0: no contents).
    void draw_docked(DrawList& list, double x, double alpha) override {
        tick();
        g_decoration = text_decoration(game_);
        const AoSystem& s = ao_system(game_);
        bar_x_ = x;
        for (auto& it : items_) it.x = x;
        draw_bar(list, x, static_cast<int>(256 * alpha));
        for (int i = 0; i < Shown; ++i) draw_item(list, s, i, x, alpha);
        draw_new_icons(list);
        if (!bar_scroll) draw_panels(list, s);
    }

    void pointer(int type, double x, double y, int button) override {
        if (closing_) return;
        px_ = x, py_ = y;
        const AoSystem& s = ao_system(game_);
        if (!docked_ && scroll_bar_input(game_, scroll_, type, x, y, button, page(), 10, 10, [this](int v) { set_page(v); }))
            return;
        int hit_button = button_at(s, x, y);
        int hit_item = bar_scroll ? -1 : item_at(x, y);
        hover_glows(game_, bar_glow_, 0, 3, hit_button);
        int tab = tabs_.hit(game_, s, x, y), sys = sys_.hit(game_, s, x, y);
        hover_glows(game_, tabs_.glow, tabs_.first, 5, tab);
        hover_glows(game_, sys_.glow, 25, 3, sys);
        if (type == 0) {
            int row = hit_button >= 0 ? (hit_button == 0 ? 12 : hit_button == 1 ? 23 : 24) : tab >= 0 ? tab : sys;
            if (row >= 0) {
                const AoButton& b = s.row(row);
                if (!s.parfait) {
                    if (hit_button >= 0) {
                        int bytes = cp932_bytes(b.help);
                        double bx = std::max(8.0, (0xfc - bytes) * 3.0);
                        game_.show_help(b.help, bx + (bytes * 7 + 16) * 0.5, b.y + 15.0, true);
                    } else if (tab >= 0) {
                        game_.show_help(b.help, tabs_.x + b.x + 40.0, 578.0, true);
                    } else {
                        game_.show_help(b.help, s.system_bar_x + b.x + 40.0, 552.0, true);
                    }
                } else {
                    game_.show_help(b.help, x, y);
                }
            } else {
                game_.hide_help();
            }
        }
        for (int i = 0; i < Shown; ++i) {
            bool on = i == hit_item;
            if (on && !items_[i].hovered) { // 0x427b40
                items_[i].pulse = 0;
                items_[i].dir = 4;
                game_.play_system_se(0); // Aozora / Parfait: SystemSE_Cursor (0) on slot hover
            } else if (!on && items_[i].hovered) {
                items_[i].pulse = 0; // 0x427b60
            }
            items_[i].hovered = on;
        }
        panel_follow(hit_item);
        if (type != 1) return;
        if (button == 0 && tab >= 0) { // rows 35-39 (0x413f60): the first row 0, 24, 49, 74, 99
            static const int firsts[5] = {0, 24, 49, 74, 99};
            game_.play_system_se(1);
            page() = std::clamp(firsts[tab - 35], 0, Rows - Shown);
            panel_close(), panel_item_ = -1;
            return;
        }
        if (button == 0 && sys >= 0) { // rows 25 / 26: confirmation 4 / 5; 27 closes the menu
            game_.play_system_se(1);
            if (sys == 25) game_.run_bar_action(Game::BarAction::Title);
            else if (sys == 26) game_.run_bar_action(Game::BarAction::Exit);
            else close();
            return;
        }
        if (button == 0) {
            if (hit_button == 0) {
                int before = page();
                scroll(-2);
                game_.play_system_se((!bar_scroll && page() == before) ? 3 : 1); // 0x412bb0 / 0x4130f0:2157
                return;
            }
            if (hit_button == 1) {
                int before = page();
                scroll(2);
                game_.play_system_se((!bar_scroll && page() == before) ? 3 : 1); // 0x412ec0 / 0x4130f0:2162
                return;
            }
            if (hit_button == 2) { game_.play_system_se(1); return game_.toggle_save_bar_pin(); } // row 24: 0x426b50
            if (hit_item >= 0) return click_item(page() + hit_item);
        } else if (button == 1) {
            if (docked_) {
                if (hit_item >= 0) load_item(page() + hit_item); // 0x414080
            } else {
                game_.play_system_se(2); // Parfait 0x411c90:576 / Aozora: SystemSE_Cancel on close
                close();
            }
        } else if (button == 2 && !s.parfait) { // Aozora third button (0x412190): pages of 10, protection (Parfait has no protect)
            if (hit_button == 0) { game_.play_system_se(1); return scroll(-10); }
            if (hit_button == 1) { game_.play_system_se(1); return scroll(10); }
            if (hit_item >= 0) {
                game_.play_system_se(1);
                int slot = page() + hit_item + 1;
                game_.engine().set_slot_protected(slot, !game_.engine().slot_protected(slot));
            }
        }
    }

    // The wheel moves the list two rows (0x415a0e: 0x412bb0 up, 0x412ec0 down).
    void wheel(double dy) override {
        if (closing_) return;
        scroll(dy > 0 ? -2 : 2);
    }

    // Keyboard navigation (Aozora 0x4122a0 / 0x4123c0 / 0x4142e0): PageUp/PageDown +-10, Up/Down +-2, Esc/B closes.
    bool key(const std::string& name) override {
        if (closing_ || docked_) return false;
        if (name == "Escape" || name == "Back" || name == "Backspace" || name == game_.settings().key(Settings::KeyB)) {
            game_.play_system_se(2);
            close();
            return true;
        }
        if (name == "PageUp") { scroll(-10); return true; }
        if (name == "PageDown") { scroll(10); return true; }
        if (name == "Up") { scroll(-2); return true; }
        if (name == "Down") { scroll(2); return true; }
        if (name == "Return" || name == "Enter" || name == "Space" || name == game_.settings().key(Settings::KeyA)) {
            int idx = panel_item_ >= 0 ? panel_item_ : 0;
            click_item(page() + idx);
            return true;
        }
        return false;
    }

    // The menus' pointer: the bar's buttons only.
    bool bar_pointer(int type, double x, double y, int button) {
        const AoSystem& s = ao_system(game_);
        int hit = button_at(s, x, y);
        hover_glows(game_, bar_glow_, 0, 3, hit);
        if (type == 0 && hit >= 0) {
            int row = hit == 0 ? 12 : hit == 1 ? 23 : 24;
            const AoButton& b = s.row(row);
            if (!s.parfait) {
                int bytes = cp932_bytes(b.help);
                double bx = std::max(8.0, (0xfc - bytes) * 3.0);
                game_.show_help(b.help, bx + (bytes * 7 + 16) * 0.5, b.y + 15.0, true);
            } else {
                game_.show_help(b.help, x, y);
            }
        }
        if (type != 1 || button != 0 || hit < 0) return hit >= 0;
        game_.play_system_se(1);
        if (hit == 2) game_.toggle_save_bar_pin();
        else scroll(hit == 0 ? -2 : 2);
        return true;
    }

private:
    struct Item {
        int state = 0;       // +0x48
        int p = 0, step = 0; // +0x4c / +0x50 (+0x6c = 78)
        double x = W;        // +0x20
        bool hovered = false;
        int on = 0;    // +0x78: 0 → 0xc0 by 0x20 while hovered
        int pulse = 0; // +0x70: 0 ↔ 0xc0 by +0x74 = ±4 once on
        int dir = 4;
    };
    struct Panel {
        int slot = 0; // the exe's index (0-108)
        int item = 0;
        bool docked = false, closing = false;
        int c = 0, step = 6; // +0x4c, +0x50; out of +0x54 = 21
    };

    int& page() { return game_.settings().save_scroll; } // [0xa868dc]

    void scroll(int d) {
        if (bar_scroll) return bar_scroll(d > 0 ? 1 : -1);
        set_page(page() + d);
    }
    void set_page(int v) {
        int before = page();
        page() = std::clamp(v, 0, Rows - Shown);
        if (page() != before) panel_close(), panel_item_ = -1;
    }

    void tick() {
        int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = frame;
        for (int n = 0; frame_ < frame && n < 120; ++n) ++frame_, step();
        frame_ = frame;
    }

    void step() {
        const AoSystem& s = ao_system(game_);
        bool instant = game_.settings().effect_speed(95) >= 32; // Aozora DAT_00a86894 / Parfait DAT_00e9a6d0
        // The bar (CSaveBar 0x426d20): 5 px a frame, shown while a system screen is open.
        if (!docked_) {
            double to = closing_ ? W : W - s.bw;
            if (instant) bar_x_ = to;
            else bar_x_ = bar_x_ < to ? std::min(to, bar_x_ + 5) : std::max(to, bar_x_ - 5);
        }
        for (int i = 0; i < Shown; ++i) {
            Item& it = items_[i];
            switch (it.state) { // 0x427b90
            case 1:
                if (it.p < 1) it.state = 2, it.p = 0, it.step = 12; // 0x427b10
                else --it.p;
                break;
            case 2:
                it.p += it.step--;
                it.x = (W - (W - s.bw) * it.p / 78) - s.bw;
                if (it.step == 0) it.state = 3;
                break;
            case 4:
                it.p -= it.step--;
                it.x = bar_x_ - it.p * W / 78;
                if (it.step == 0) it.state = 0, it.x = bar_x_;
                break;
            default:
                break;
            }
            if (s.parfait) { // 0x4222f0: +0x70 up 0x10 a frame to 0x80 while hovered, back after
                it.on = std::clamp(it.on + (it.hovered ? 0x10 : -0x10), 0, 0x80);
            } else if (it.hovered) {
                if (it.on > 0xbf) {
                    it.pulse += it.dir;
                    if (it.pulse == 0 || it.pulse == 0xc0) it.dir = -it.dir;
                } else {
                    it.on += 0x20;
                }
            } else if (it.on >= 1) {
                it.on -= 0x20;
            }
        }
        for (auto& gl : bar_glow_) gl.step();
        step_new_icons(s);
        if (!docked_) {
            title_.step(instant);
            scroll_.step(instant);
            // Once every item is still (0x4111f5), CTabBar shows rows 35-39 and CSystemBar comes up.
            bool still = !closing_;
            for (const auto& it : items_) still = still && it.state == 3;
            if (still && !tabs_.shown) tabs_.show(), sys_.shown = true;
            tabs_.step(s, instant);
            sys_.step(s, instant);
        }
        for (auto& pn : panels_) {
            if (!pn.closing) {
                if (pn.step > 0) pn.c += pn.step--;
            } else if (pn.step > 0) { // 0x40acd0 then 0x40fac0: from 21 back by 6, 5, … 1
                pn.c -= pn.step--;
            } else {
                pn.c = 0;
            }
        }
        panels_.erase(std::remove_if(panels_.begin(), panels_.end(), [](const Panel& p) { return p.closing && p.c <= 0; }),
                      panels_.end());
    }

    // CSaveBar's draw (0x4099e0): SaveBar.png at (x, 0) at alpha (W - x) × 256 / bw; its buttons
    // (CButtons for Button.dat rows 12, 23, 24) at the bar's x plus their Button.dat place.
    void draw_bar(DrawList& list, double x, int alpha) {
        const AoSystem& s = ao_system(game_);
        double a = std::clamp(alpha, 0, 256) / 256.0;
        if (s.parfait) { // CSaveBar (0x403af0): SaveBar.bmp; the pin's LockButton.ani 1 frame stamped on it at 0x238 (0x403b40)
            game_.draw_asset(list, "SaveBar.bmp", "SaveBar-msk.fil", x, 0, a);
            draw_ani(game_, list, "LockButton.ani", 1, game_.save_bar_pinned() ? 1 : 0, x, 0x238, a);
            for (int k = 0; k < 3; ++k) ao_button(game_, list, s, k == 0 ? 12 : k == 1 ? 23 : 24, x, 0, alpha, true, bar_glow_[k]);
            return;
        }
        game_.draw_asset(list, "SaveBar.png", "", x, 0, a);
        // Row 24's variable is the pin ([0xa8683c], value 1): its first animation while pinned.
        ao_button(game_, list, s, 12, x, 0, alpha, true, bar_glow_[0]);
        ao_button(game_, list, s, 23, x, 0, alpha, true, bar_glow_[1]);
        ao_button(game_, list, s, 24, x, 0, alpha, game_.save_bar_pinned(), bar_glow_[2]);
    }

    int button_at(const AoSystem& s, double px, double py) {
        static const int rows[3] = {12, 23, 24};
        for (int k = 0; k < 3; ++k)
            if (ao_button_hit(game_, s, rows[k], bar_x_, 0, px, py)) return k;
        return -1;
    }

    int item_at(double px, double py) const {
        if (px >= W - ao_system(game_).bw && !docked_) return -1; // the scroll bar
        for (int i = 0; i < Shown; ++i) {
            const Item& it = items_[i];
            if (it.state == 1 || it.state == 2 || it.state == 4) continue;
            double y = 35 + MenuH * i;
            if (px >= it.x && px < std::min<double>(W, it.x + MenuW) && py >= y && py < y + MenuH) return i;
        }
        return -1;
    }

    // An item (0x427650): SaveMenu.ani animation 0, or 1 for a protected slot ([0xa86628 + slot]),
    // then again added in the glow colour; its contents in states 1-4; its number from
    // SaveMenuNo.ani.
    void draw_item(DrawList& list, const AoSystem& s, int i, double x, double alpha) {
        const Item& it = items_[i];
        int slot = page() + i; // the exe's index
        double y = 35 + MenuH * i;
        if (s.parfait) return draw_parfait_item(list, s, i, slot, x, y, alpha);
        uint32_t glow = glow_of(s, it.on - it.pulse);
        int anim = game_.engine().slot_protected(slot + 1) ? 1 : 0;
        draw_ani(game_, list, "SaveMenu.ani", anim, 0, x, y, alpha);
        draw_ani(game_, list, "SaveMenu.ani", anim, 0, x, y, alpha, 0x2000, glow);
        if (it.state != 0) draw_contents(list, s, slot, x, y, alpha);

        auto digit = [&](int set, int d, double dx, double dy) {
            draw_ani(game_, list, "SaveMenuNo.ani", set, d, x + dx, y + dy, alpha);
            draw_ani(game_, list, "SaveMenuNo.ani", set, d, x + dx, y + dy, alpha, 0x2000, glow);
        };
        int n = slot + 1;
        int set = 0;
        double dy = 25;
        if (n >= 100) { // an autosave: 'A' (animation 2) at (+15, +19), its number below at +33
            n -= 99;
            draw_ani(game_, list, "SaveMenuNo.ani", 2, 0, x + 15, y + 19, alpha);
            draw_ani(game_, list, "SaveMenuNo.ani", 2, 0, x + 15, y + 19, alpha, 0x2000, glow);
            set = 1;
            dy = 33;
        }
        if (n < 10) {
            digit(set, n, 15, dy);
        } else {
            digit(set, n / 10, 10, dy);
            digit(set, n % 10, 19, dy);
        }
    }

    // Parfait's item (0x422540): SaveMenu.bmp, its number column added (blit 0x100) at 0xe0 (docked:
    // both at the bar's share, (770 - x) × 256 / 30 + 256 and × 0xe0 / 30 + 0xe0), its contents in
    // states 1-4, and under the pointer SaveMenu.bmp added again at +0x70. The numbers (0x422870):
    // SaveMenuNo.ani 0 at (+0x11, +0x19), or (+0xc / +0x15, +0x19); an autosave 2 at (+0x11, +0x13)
    // and 1's digits at +0x21.
    void draw_parfait_item(DrawList& list, const AoSystem& s, int i, int slot, double x, double y, double alpha) {
        const Item& it = items_[i];
        double a = alpha, na = 0xe0 / 256.0 * alpha;
        game_.draw_asset(list, "SaveMenu.bmp", "SaveMenu-msk.fil", x, y, a);
        auto digit = [&](int set, int d, double dx, double dy) {
            draw_ani(game_, list, "SaveMenuNo.ani", set, d, x + dx, y + dy, na, 0x100);
        };
        int n = slot + 1, set = 0;
        double dy = 0x19;
        if (n >= 100) {
            n -= 99;
            draw_ani(game_, list, "SaveMenuNo.ani", 2, 0, x + 0x11, y + 0x13, na, 0x100);
            set = 1, dy = 0x21;
        }
        if (n < 10) {
            digit(set, n, 0x11, dy);
        } else {
            digit(set, n / 10, 0xc, dy);
            digit(set, n % 10, 0x15, dy);
        }
        if (it.state != 0) draw_parfait_contents(list, slot, x, y, alpha);
        if (it.on > 0) game_.draw_asset(list, "SaveMenu.bmp", "SaveMenu-msk.fil", x, y, it.on / 256.0, 0x100);
        (void)s;
    }

    // Parfait's contents (0x422870): an empty slot 「<<　ＮＯ　ＤＡＴＡ　>>」 at (0x148, 0x10) in
    // 0xff6000 (type 0x10); a saved one its date "%d/%d" (or the route's name, or 「－」) right-aligned
    // at 0x52 - 5 × its bytes, y 10 (type 0x40), the comment at (0x7c, 10) (type 0x40) in its
    // character's colour, the time at (0x250, 0xf) in 0xffff00 (type 0x80).
    void draw_parfait_contents(DrawList& list, int slot, double x, double y, double alpha) {
        Json info = game_.engine().save_info(slot + 1);
        if (info.is_null()) {
            ao_text(list, "<<　ＮＯ　ＤＡＴＡ　>>", pf_style(0x10, 0xff6000, W), x + 0x148, y + 0x10, alpha);
            return;
        }
        int month = info["DateMonth"].as_int(0), day = info["DateDay"].as_int(0);
        int route = info["RouteId"].as_int(0);
        static const char* const kRouteNames[7] = {"", " 由飛", " 玲愛", "明日香", "かすり", " 恵麻", "里伽子"};
        std::string date = "－";
        uint32_t c0 = game_.char_font_colour(0, 0xffffff) & 0xffffff;
        if (month >= 1) {
            date = std::to_string(month) + "/" + std::to_string(day);
        } else if (route >= 1 && route <= 6) { // Parfait 0x422870:768 (PTR_DAT_0047908c)
            date = kRouteNames[route];
            c0 = game_.char_font_colour(route, 0xffffff) & 0xffffff;
        }
        ao_text(list, date, pf_style(0x40, c0, W), x + 0x52 - 5 * cp932_bytes(date), y + 10, alpha);
        uint32_t cc = game_.char_font_colour(info["FontColor"].as_int(-1), 0xFFFFFF) & 0xffffff;
        ao_text(list, info["Summary"].as_string(), pf_style(0x40, cc, W), x + 0x7c, y + 10, alpha);
        ao_text(list, format_time(info["Time"].as_string()), pf_style(0x80, 0xffff00, W), x + 0x250, y + 0xf, alpha);
    }

    // An item's contents (0x427ee0, a surface of the item's size drawn by 0x405090).
    void draw_contents(DrawList& list, const AoSystem& s, int slot, double x, double y, double alpha) {
        Json info = game_.engine().save_info(slot + 1);
        if (info.is_null()) {
            static const char* const no_data = "<<　ＮＯ　ＤＡＴＡ　>>"; // 0x4825b4
            TextStyle st = ao_style(s, 0x20, 0xff6000, W);
            double tx = (W - 2 * s.bw - cp932_bytes(no_data) * st.char_width / 2) / 2 + s.bw;
            ao_text(list, no_data, st, x + std::trunc(tx), y + std::trunc((MenuH - st.font_size) / 2), alpha);
            return;
        }
        // +0x548 (the progress "%d/%d" of the save's +0x4c70 / +0x4c74) is -1 in Aozora's System.dat.
        if (s.text_x[1] >= 0) { // the comment (save +0x4bf0), type 0x80, in its character's colour
            uint32_t cc = game_.char_font_colour(info["FontColor"].as_int(-1), 0xFFFFFF);
            TextStyle st = ao_style(s, 0x80, cc & 0xFFFFFF, W);
            ao_text(list, info["Summary"].as_string(), st, x + s.text_x[1], y + std::trunc((MenuH - st.font_size) / 2), alpha);
        }
        if (s.text_x[2] >= 0) { // the date, type 0x100, 0xffff00
            TextStyle st = ao_style(s, 0x100, 0xffff00, W);
            ao_text(list, format_time(info["Time"].as_string()), st, x + s.text_x[2], y + std::trunc((MenuH - st.font_size) / 2),
                    alpha);
        }
    }

    static std::string format_time(const std::string& iso) {
        // "2026-11-30T18:13:41…" → "2026/11/30 18:13:41" ("%d/%02d/%02d %02d:%02d:%02d", 0x482540)
        if (iso.size() < 19) return iso;
        std::string t = iso.substr(0, 19);
        t[4] = '/', t[7] = '/', t[10] = ' ';
        return t;
    }

    // The hovered item's panel (CSaveInfo, 0x41a630 / 0x41a6e0): centred on (604, y): in play the
    // item's middle; in the list 70 below the item for the first five, 70 above for the rest.
    void panel_follow(int item) {
        int slot = item >= 0 ? page() + item : -1;
        if (item == panel_item_ && slot == panel_slot_) return;
        panel_close();
        panel_item_ = item, panel_slot_ = slot;
        if (item < 0) return;
        Panel pn;
        pn.slot = slot, pn.item = item, pn.docked = docked_;
        panels_.push_back(pn);
    }
    void panel_close() {
        for (auto& pn : panels_)
            if (!pn.closing) pn.closing = true, pn.step = 6, pn.c = 21;
    }

    // CSaveInfo (0x426ff0, draw 0x426f10): a HelpChip box 340 × 140 from x 604 ± 170, kept 8 px
    // inside the screen's height, growing from 0x120 / 0x100 of its size as it fades in over 6
    // frames (c to 21); the 133 × 100 thumbnail (NoData.bmp for an empty slot) at (6, 35); texts
    // (type 0x20) of its surface at the box's corner.
    void draw_panels(DrawList& list, const AoSystem& s) {
        for (const Panel& pn : panels_) {
            double cy = 35 + MenuH * pn.item + MenuH / 2.0;
            if (!pn.docked) cy = pn.item < 5 ? 35 + MenuH * pn.item + MenuH + 70 : 35 + MenuH * pn.item - 70;
            int left = 604 - 0xaa, right = 604 + 0xaa;
            int top = static_cast<int>(cy) - 0x46;
            if (top < 8) top = 8;
            int bottom = top + 0x8c;
            if (bottom > H - 8) top = top - bottom + 8 + static_cast<int>(H), bottom = static_cast<int>(H) - 8;
            int w = right - left, h = bottom - top;
            int c = std::clamp(pn.c, 0, 21);
            bool still = !pn.closing && pn.step == 0;
            int scale = still ? 0x100 : 0x120 - c * 32 / 21;
            double a = still ? 1.0 : (c * 256 / 21) / 256.0;
            if (a <= 0) continue;
            draw_panel_box(list, (left + right) / 2, (top + bottom) / 2, w, h, scale, a);

            Json info = game_.engine().save_info(pn.slot + 1);
            double tx = (left + right) / 2.0 - w / 2.0 + 6, ty = (top + bottom) / 2.0 - 0x23;
            std::string thumb = game_.thumbnail_path(pn.slot + 1);
            std::error_code ec;
            if (!info.is_null() && std::filesystem::exists(std::filesystem::u8path(thumb), ec))
                game_.draw_texture(list, {"", thumb + "|" + std::to_string(g_thumb_version), false, {}}, tx, ty, 133, 100, a);
            else
                game_.draw_asset(list, "NoData.bmp", "", tx, ty, a);

            TextStyle st;
            if (s.parfait) { // Parfait's (0x4219b2-0x421f8b)
                if (info.is_null()) {
                    ao_text(list, "<<　ＮＯ　ＤＡＴＡ　>>", pf_style(0x10, 0xff6000, 0xb4), left + 0xa2, top + (pn.docked ? 0x37 : 0x4b), a);
                    if (pn.docked)
                        ao_text(list, "※左クリックでセーブ@n　右クリックでロード", pf_style(0x10, 0x00ffff, 0xb4), left + 0xa6, top + 0x5a, a);
                    continue;
                }
                int month = info["DateMonth"].as_int(0), day = info["DateDay"].as_int(0);
                int route = info["RouteId"].as_int(0);
                static const char* const kRouteNames[7] = {"", " 由飛", " 玲愛", "明日香", "かすり", " 恵麻", "里伽子"};
                std::string date = month >= 1 ? std::to_string(month) + "月" + std::to_string(day) + "日" : "－";
                ao_text(list, date, pf_style(0x100, game_.char_font_colour(0, 0xffffff) & 0xffffff, 0xb4), left + 8, top + 6, a);
                std::string rname = (route >= 1 && route <= 6) ? kRouteNames[route] : "－";
                uint32_t rcol = (route >= 1 && route <= 6) ? (game_.char_font_colour(route, 0xffff00) & 0xffffff) : 0xffff00u;
                ao_text(list, rname, pf_style(0x100, rcol, 0xb4), left + 0x46, top + 6, a); // Parfait 0x4219b2: RouteId [0xe994fc]
                uint32_t cc = game_.char_font_colour(info["FontColor"].as_int(-1), 0xFFFFFF) & 0xffffff;
                ao_text(list, info["Summary"].as_string(), pf_style(0x100, cc, 0xb4), left + 0x98, top + 0x2e, a);
                ao_text(list, format_time(info["Time"].as_string()), pf_style(0x100, 0xffff00, 0xb4), left + 0xa4, top + 0x6a, a);
                continue;
            }
            if (info.is_null()) {
                st = ao_style(s, 0x20, 0xff6000, w);
                ao_text(list, "<<　ＮＯ　ＤＡＴＡ　>>", st, left + 162, top + (pn.docked ? 0x37 : 0x4b), a);
                if (pn.docked) { // 0x482588 (0x482560 with a pad)
                    st = ao_style(s, 0x20, 0x00ffff, 0xb4);
                    ao_text(list, "※左クリックでセーブ@n　右クリックでロード", st, left + 0xa6, top + 0x56, a);
                }
                continue;
            }
            std::string title = info["EventTitle"].as_string(); // Aozora CSaveInfo (0x4273bc): Event.dat[event_id].title (+0x04)
            if (title.empty()) title = info["Caption"].as_string();
            st = ao_style(s, 0x20, 0xffff00, w);
            ao_text(list, title.empty() ? "－" : title, st, left + 10, top + 6, a);
            // Aozora CSaveInfo::Init (0x427121): white horizontal divider line at y = top + 30 (left+8 .. right-8).
            game_.fill(list, left + 8, top + 0x1e, w - 16, 1, (static_cast<uint32_t>(a * 255) << 24) | 0xFFFFFFu);
            uint32_t cc = game_.char_font_colour(info["FontColor"].as_int(-1), 0xFFFFFF);
            st = ao_style(s, 0x20, cc & 0xFFFFFF, 0xb4);
            ao_text(list, info["Summary"].as_string(), st, left + 0x98, top + 0x2e, a);
            st = ao_style(s, 0x20, 0xffff00, 0xb4);
            ao_text(list, format_time(info["Time"].as_string()), st, left + 0xa4, top + 0x6a, a);
        }
    }

    void draw_panel_box(DrawList& list, int cx, int cy, int w, int h, int scale, double a) { info_chip(game_, list, cx, cy, w, h, scale, a); }

    // A left click (0x412fd0 switch, rows 13-22): in the save list a slot below 99 asks
    // confirmation 0; in the load list a saved slot asks confirmation 1, an empty one says
    // "%d番にはセーブされていません" ("AUTO %d番…" from 99, 0x481168 / 0x481144). In play a left click
    // saves (below 99), a right click loads (0x414080).
    void click_item(int slot) {
        if (docked_ || save_) {
            if (slot > 0x62) {
                game_.info("オートセーブ専用です", false, true);
                game_.play_system_se(3);
                return;
            }
            if (!game_.can_save()) {
                if (game_.playing_extra()) game_.info("回想モードでは使用できません", false, true);
                game_.play_system_se(3);
                return;
            }
            game_.play_system_se(1);
            game_.confirm(0, [this, slot] {
                game_.save_slot(slot + 1);
                newest_ = slot;
                ++g_thumb_version;
            }, nullptr, !docked_);
            return;
        }
        load_item(slot);
    }

    void load_item(int slot) {
        if (game_.playing_extra()) {
            game_.info("回想モードでは使用できません", false, true);
            game_.play_system_se(3);
            return;
        }
        if (game_.engine().save_info(slot + 1).is_null()) {
            game_.info(slot < 99 ? std::to_string(slot + 1) + "番にはセーブされていません"
                                 : "AUTO " + std::to_string(slot - 0x62) + "番にはセーブされていません",
                       false, true);
            game_.play_system_se(3);
            return;
        }
        game_.play_system_se(1);
        Game& game = game_;
        bool docked = docked_;
        game.confirm(1, [this, &game, slot, docked] {
            if (!docked) {
                on_close = nullptr;
                game.close_screen();
            }
            game.load_slot(slot + 1);
        }, nullptr, !docked_);
    }

    bool docked_, save_;
    bool closing_ = false;
    double bar_x_ = W;
    Item items_[Shown];
    AoGlow bar_glow_[3];
    AoTitleBar title_;
    AoScrollBar scroll_;
    AoTabBar tabs_;
    // CNewIcon (vtable 0x4825dc; init 0x425670, update 0x425730, draw 0x4256b0, close 0x425700),
    // made by an item (0x427b90) whose slot is the last saved while the item is still at 0 or docked at
    // W - bw: NewIcon.ani 1 at (x + 0x1c, y) in the list, 0 at (x - 4, y) docked; it grows in from
    // twice its size (scale 0x200 - c × 256 / 36, alpha c / 36, c by 8 … 1 to 36), then bobs a pixel
    // every 6 frames, 3 down and 3 back; closing, it shrinks back the same way.
    struct NewIcon {
        int item = 0, anim = 0, state = 0, c = 0, step = 8, t = 0, dir = 1;
        double x = 0, y = 0;
    };
    std::vector<NewIcon> icons_;
    int newest_ = -1;

    void step_new_icons(const AoSystem& s) {
        for (int i = 0; i < Shown; ++i) {
            double x = items_[i].x;
            bool want = newest_ >= 0 && page() + i == newest_ && (x == 0 || x == W - s.bw);
            auto at = std::find_if(icons_.begin(), icons_.end(), [&](const NewIcon& n) { return n.item == i && n.state != 2; });
            if (want && at == icons_.end()) {
                NewIcon n;
                n.item = i;
                n.anim = x != W - s.bw ? 1 : 0;
                n.x = x != W - s.bw ? x + 0x1c : x - 4;
                n.y = 35 + MenuH * i;
                icons_.push_back(n);
            } else if (!want && at != icons_.end()) {
                at->state = 2, at->step = 8, at->c = 36;
            }
        }
        for (auto& n : icons_) {
            if (n.state == 0) {
                n.c += n.step--;
                if (n.step == 0) n.state = 1, n.c = 36;
            } else if (n.state == 1) {
                if (++n.t % 6 == 0) n.y += n.dir;
                if (n.t == 0x12) n.dir = -n.dir, n.t = 0;
            } else if (n.step > 0) {
                n.c -= n.step--;
            }
        }
        icons_.erase(std::remove_if(icons_.begin(), icons_.end(), [](const NewIcon& n) { return n.state == 2 && n.step == 0; }),
                     icons_.end());
    }

    void draw_new_icons(DrawList& list) {
        for (const auto& n : icons_) {
            int a = n.c * 256 / 36, k = 0x200 - a;
            size_t first = list.items.size();
            if (ao_system(game_).parfait) draw_ani(game_, list, "NewIcon.ani", 0, n.anim, n.x, n.y, a / 256.0); // 0x461b44
            else draw_ani(game_, list, "NewIcon.ani", n.anim, 0, n.x, n.y, a / 256.0);
            for (size_t j = first; j < list.items.size(); ++j) { // 0x4337a0: scaled about its place
                DrawItem& it = list.items[j];
                it.x = static_cast<float>(n.x + (it.x - n.x) * k / 256.0);
                it.y = static_cast<float>(n.y + (it.y - n.y) * k / 256.0);
                it.w = static_cast<float>(it.w * k / 256.0);
                it.h = static_cast<float>(it.h * k / 256.0);
            }
        }
    }

    AoSystemBar sys_;
    std::vector<Panel> panels_;
    int panel_item_ = -1, panel_slot_ = -1;
    int64_t frame_ = -1;
    double px_ = -1, py_ = -1;
};

// --- The config (CConfigMenu, vtable 0x48198c; init 0x408e50, update 0x408cd0, draw 0x409290,
// close 0x408d50, open 0x409440 from 0x4221a0) ---

// The exe's config variables ([0xa86000] + var) behind Button.dat rows 52-146 (the boot table at
// 0x407e60-0x408dc0 → [0xa33f3c] +0xc / +0x10): a row is "on" while its variable holds its value;
// a slider's value is its range.
struct AoBinding {
    int row, var, value;
};
constexpr AoBinding kBindings[] = {
    {52, 0x844, 1}, {53, 0x844, 0}, {54, 0x948, 0}, {55, 0x948, 1}, {56, 0x948, 2}, {57, 0x848, 1}, {58, 0x848, 0},
    {59, 0x864, 1}, {60, 0x864, 0}, {61, 0x858, 1}, {62, 0x858, 0}, {63, 0x85c, 1}, {64, 0x85c, 0}, {65, 0x868, 1},
    {66, 0x868, 0}, {67, 0x8b8, 1}, {68, 0x8bc, 1}, {69, 0x888, 0}, {70, 0x888, 1}, {71, 0x88c, 0}, {72, 0x88c, 1},
    {73, 0x890, 0}, {74, 0x890, 1}, {75, 0x894, 0}, {76, 0x894, 1}, {77, 0x898, 1}, {78, 0x898, 0}, {79, 0x89c, 1},
    {80, 0x89c, 0}, {81, 0x8a0, 1}, {82, 0x8a0, 0}, {83, 0x8a4, 1}, {84, 0x8a4, 0}, {85, 0x8a8, 1}, {86, 0x8a8, 0},
    {87, 0x8ac, 1}, {88, 0x8ac, 0}, {89, 0x8b0, 1}, {90, 0x8b0, 0}, {91, 0x8b4, 1}, {92, 0x8b4, 0}, {93, 0x90c, 0x20},
    {94, 0x910, 0x20}, {95, 0x84c, 0}, {96, 0x84c, 1}, {97, 0x874, 1}, {98, 0x874, 0}, {99, 0x8c8, 1}, {100, 0x8c8, 0},
    {101, 0x86c, 1}, {102, 0x870, 1}, {103, 0x878, 1}, {106, 0x92c, 0}, {107, 0x92c, 1}, {108, 0x92c, 2},
    {109, 0x884, 1}, {110, 0x884, 0}, {111, 0x880, 1}, {112, 0x880, 0}, {113, 0x914, 0x40}, {114, 0x8c4, 1},
    {115, 0x8f8, 0x40}, {116, 0x8fc, 0x40}, {117, 0x900, 0x40}, {118, 0x904, 0x40}, {119, 0x908, 0x40},
    {120, 0x850, 1}, {121, 0x854, 1}, {122, 0x87c, 0}, {129, 0x930, 1}, {130, 0x930, 2}, {131, 0x930, 4},
    {132, 0x934, 1}, {133, 0x934, 2}, {134, 0x934, 4}, {135, 0x938, 1}, {136, 0x938, 2}, {137, 0x938, 4},
    {138, 0x93c, 1}, {139, 0x93c, 2}, {140, 0x93c, 4}, {141, 0x940, 1}, {142, 0x940, 2}, {143, 0x940, 4},
    {144, 0x944, 1}, {145, 0x944, 2}, {146, 0x944, 4},
};
const AoBinding* binding_of(int row) {
    for (const auto& b : kBindings)
        if (b.row == row) return &b;
    return nullptr;
}
// The rows whose click flips their variable (0x413c9f: 0x43, 0x44, 0x65-0x67, 0x72, 0x78-0x7a).
bool toggles(int row) { return row == 67 || row == 68 || (row >= 101 && row <= 103) || row == 114 || (row >= 120 && row <= 122); }
// The sliders (type 0x400): the speeds, the window's opacity, the volumes and the text colours.
bool is_slider(int row) {
    return row == 93 || row == 94 || row == 113 || (row >= 115 && row <= 119) || (row >= 147 && row <= 198 && (row - 147) % 4 != 3);
}

// A config variable as the player keeps it: the ones the player acts on map onto its settings;
// the rest are kept as they are (Settings::options 0x10000 + var) with the exe's starting values
// (0x4089xx).
int ao_var(Game& g, int var) {
    Settings& st = g.settings();
    auto stored = [&](int def) {
        auto it = st.options.find(0x10000 + var);
        return it != st.options.end() ? it->second : def;
    };
    auto fn = [&](int row) { // 1 close the window, 2 auto, 4 skip
        int f = st.option(row);
        return f == 0 ? 1 : f == 1 ? 2 : 4;
    };
    switch (var) {
    case 0x844: return st.option(Settings::ScreenModeRow) == 2 ? 0 : 1;
    case 0x948: return std::clamp(st.option(Settings::CursorRow), 0, 2);
    case 0x858: return st.option(Settings::HelpRow) == 0;
    case 0x85c: return st.option(80) == 0;
    case 0x868: return st.option(Settings::BgmTitleRow) == 0;
    case 0x888: return st.effect_speed(Settings::ScreenEffectRow) >= 32;
    case 0x88c: return st.effect_speed(Settings::StandEffectRow) >= 32;
    case 0x890: return st.effect_speed(Settings::WindowEffectRow) >= 32;
    case 0x894: return st.effect_speed(95) >= 32;
    case 0x90c: return std::clamp(st.text_speed, 0, 32);
    case 0x910: return std::clamp(st.auto_speed, 0, 32);
    case 0x84c: return st.option(Settings::SkipModeRow) != 0;
    case 0x874: return st.option(Settings::PunctuationWaitRow) == 0;
    case 0x8c8: return st.option(Settings::UnderlineRow) == 0;
    case 0x86c: return st.option(Settings::ReadTextAtOnceRow) == 1;
    case 0x92c: return st.option(144) > 0 ? 1 : st.option(147) > 0 ? 0 : 2;
    case 0x884: return st.option(137) != 0;
    case 0x914: return static_cast<int>(std::lround(st.window_opacity * 64));
    case 0x8c4: return st.option(Settings::SimpleCgWindowRow) == 1;
    case 0x8f8: return static_cast<int>(std::lround(st.bgm_volume * 64));
    case 0x8fc: return static_cast<int>(std::lround(st.se_volume * 64));
    case 0x900: return static_cast<int>(std::lround(st.voice_volume * 64));
    case 0x904: return static_cast<int>(std::lround(st.system_volume * 64));
    case 0x850: return st.option(158) != 0;
    case 0x854: return st.option(159) != 0;
    case 0x87c: return st.option(160) != 0; // CMain 0x41a070:1788 stop voice on click (row 122)
    case 0x930: return fn(Settings::RightClickRow);
    case 0x934: return fn(Settings::WheelRow);
    case 0x938: return fn(Settings::BButtonRow);
    case 0x93c: return fn(Settings::CButtonRow);
    case 0x940: return fn(Settings::CtrlRow);
    case 0x944: return fn(Settings::ShiftRow);
    case 0x908: return stored(0x40);
    case 0x978: return stored(-1); // Aozora.exe 0x408680:957: SystemVoice char defaults to -1 (OFF)
    // Aozora 0x4130f0:2380-2453: 8 confirm toggles mapped to ConfirmWindow::setting_row (inverted: 1=ask <-> option==0).
    case 0x898: return st.option(96) == 0 ? 1 : 0;
    case 0x89c: return st.option(98) == 0 ? 1 : 0;
    case 0x8a0: return st.option(100) == 0 ? 1 : 0;
    case 0x8a4: return st.option(102) == 0 ? 1 : 0;
    case 0x8a8: return st.option(110) == 0 ? 1 : 0;
    case 0x8ac: return st.option(112) == 0 ? 1 : 0;
    case 0x8b0: return st.option(114) == 0 ? 1 : 0;
    case 0x8b4: return st.option(116) == 0 ? 1 : 0;
    case 0x848: case 0x864: return stored(1);
    default: return stored(0);
    }
}

void set_ao_var(Game& g, int var, int v) {
    Settings& st = g.settings();
    auto fn = [&](int row) { st.options[row] = v == 1 ? 0 : v == 2 ? 1 : 2; };
    switch (var) {
    case 0x844: st.options[Settings::ScreenModeRow] = v ? 0 : 2; break;
    case 0x948: st.options[Settings::CursorRow] = v; break;
    case 0x858: st.options[Settings::HelpRow] = v ? 0 : 1; break;
    case 0x85c: st.options[80] = v ? 0 : 1; break;
    case 0x868: st.options[Settings::BgmTitleRow] = v ? 0 : 1; break;
    case 0x888: st.sliders[Settings::ScreenEffectRow] = v ? 1.0 : 0.5; break;
    case 0x88c: st.sliders[Settings::StandEffectRow] = v ? 1.0 : 0.5; break;
    case 0x890: st.sliders[Settings::WindowEffectRow] = v ? 1.0 : 0.5; break;
    case 0x894: st.sliders[95] = v ? 1.0 : 0.5; break;
    case 0x90c: st.text_speed = v; break;
    case 0x910: st.auto_speed = v; break;
    case 0x84c: st.options[Settings::SkipModeRow] = v; break;
    case 0x874: st.options[Settings::PunctuationWaitRow] = v ? 0 : 1; break;
    case 0x8c8: st.options[Settings::UnderlineRow] = v ? 0 : 1; break;
    case 0x86c: st.options[Settings::ReadTextAtOnceRow] = v ? 1 : 0; break;
    case 0x92c: // shadow / outline / none: the player's shadow (147) and outline (144) widths
        st.options[147] = v == 0 ? 2 : 0;
        st.options[144] = v == 1 ? 1 : 0;
        break;
    case 0x884: st.options[137] = v ? 2 : 0; break;
    case 0x914: st.window_opacity = v / 64.0; break;
    case 0x8c4: st.options[Settings::SimpleCgWindowRow] = v ? 1 : 0; break;
    case 0x8f8: st.bgm_volume = v / 64.0f; break;
    case 0x8fc: st.se_volume = v / 64.0f; break;
    case 0x900: st.voice_volume = v / 64.0f; break;
    case 0x904: st.system_volume = v / 64.0f; break;
    case 0x850: st.options[158] = v; break;
    case 0x854: st.options[159] = v; break;
    case 0x87c: st.options[160] = v ? 1 : 0; break;
    case 0x930: fn(Settings::RightClickRow); break;
    case 0x934: fn(Settings::WheelRow); break;
    case 0x938: fn(Settings::BButtonRow); break;
    case 0x93c: fn(Settings::CButtonRow); break;
    case 0x940: fn(Settings::CtrlRow); break;
    case 0x944: fn(Settings::ShiftRow); break;
    case 0x898: st.options[96] = v ? 0 : 1; break;
    case 0x89c: st.options[98] = v ? 0 : 1; break;
    case 0x8a0: st.options[100] = v ? 0 : 1; break;
    case 0x8a4: st.options[102] = v ? 0 : 1; break;
    case 0x8a8: st.options[110] = v ? 0 : 1; break;
    case 0x8ac: st.options[112] = v ? 0 : 1; break;
    case 0x8b0: st.options[114] = v ? 0 : 1; break;
    case 0x8b4: st.options[116] = v ? 0 : 1; break;
    default: st.options[0x10000 + var] = v; break;
    }
}

int pf_var(Game& g, int var);
// The text decoration (0 shadow, 1 outline, 2 none): Aozora's [0xa8692c], Parfait's [0xe9aef0].
int text_decoration(Game& g) {
    bool is_pf = g.profile().generation == Generation::Parfait;
    g_aozora_gradient = !is_pf && ao_var(g, 0x884) != 0;
    g_bold_text = is_pf ? (pf_var(g, 0xa6bc) != 0) : (ao_var(g, 0x880) != 0);
    return is_pf ? pf_var(g, 0xaef0) : ao_var(g, 0x92c);
}

class AozoraConfigScreen : public GameScreen {
public:
    explicit AozoraConfigScreen(Game& game) : GameScreen(game) {
        const AoSystem& s = ao_system(game);
        // The four pages (0x408e50): ConfigMenu01-04.png one below the other; ConfigMenu03_.png
        // while global flag 6 ([0xa33f74] +0x18) is 0 (0x409440 swaps 03 back in once it is set).
        flag6_ = game.engine().vm().read_global_flag(6) != 0;
        static const int fallback[4] = {590, 770, 450, 430};
        for (int k = 0; k < 4; ++k) {
            pages_[k] = page_name(k);
            int w = 0, h = 0;
            AssetRef ref = game.engine().find(pages_[k], {"System"});
            heights_[k] = ref.valid() && game.engine().size_of(ref, w, h) ? h : fallback[k];
        }
        offsets_[0] = 0;
        for (int k = 1; k < 4; ++k) offsets_[k] = offsets_[k - 1] + heights_[k - 1];
        total_ = offsets_[3] + heights_[3];
        shown_ = static_cast<int>(H) - s.bw - 0x46;
        scroll() = std::clamp(scroll(), 0, std::max(0, total_ - shown_));
        x_ = -0x30;
        title_.anim = 2;
        scroll_bar_.total = total_, scroll_bar_.shown = shown_;
        tabs_.anim = 0, tabs_.first = 31, tabs_.last = 34, tabs_.x = -s.bw;
        bar_ = std::unique_ptr<GameScreen>(make_dock());
        bar_x_ = game.save_bar_left();
        for (int r = 52; r <= 218; ++r)
            if (!s.row(r).ani.empty() && (r != 218 || flag6_)) rows_.push_back(r);
        for (int r : rows_)
            if (is_slider(r)) glows_[r].top = 0x80;
        game.play_system_se(4); // Aozora CConfigMenu::Open (0x409440:1345): SystemSE_Menu (4)
    }

    bool backdrop() const override { return true; }

    void begin_close() override {
        if (state_ == 3 || state_ == 0) return;
        state_ = 3; // 0x408d50: the controls go at once, the pages and texts slide out
        game_.hide_help();
        title_.close();
        scroll_bar_.close();
        tabs_.close();
        sys_.shown = false;
        drag_ = -1;
        game_.save_settings();
    }
    bool closed() const override {
        const AoSystem& s = ao_system(game_);
        return state_ == 0 && title_.gone() && scroll_bar_.gone() && tabs_.gone(s) && sys_.gone();
    }

    void draw(DrawList& list) override {
        tick();
        g_decoration = text_decoration(game_);
        const AoSystem& s = ao_system(game_);
        double clip_y = 35, clip_h = H - s.bw - 35 - 35;
        int a = alpha();
        double y0 = 35 - scroll();
        // The pages (0x409290): at (x, 35 - scroll + their offset), alpha (x × 256) / 48 + 256 while
        // moving, inside the clip.
        size_t first = list.items.size();
        for (int k = 0; k < 4; ++k) game_.draw_asset(list, pages_[k], "", x_, y0 + offsets_[k], std::clamp(a, 0, 256) / 256.0);
        if (state_ != 3 && state_ != 0) {
            for (int r : rows_) draw_control(list, s, r, y0, a);
        }
        draw_strings(list, s, y0, a);
        clip_items(list, first, 0, clip_y, W, clip_h);

        if (auto* dock = bar_.get()) dock->draw_docked(list, bar_x_, std::clamp((W - bar_x_) / s.bw, 0.0, 1.0));
        scroll_bar_.draw(game_, list, s, scroll(), bar_x_);
        title_.draw(game_, list);
        tabs_.draw(game_, list, s);
        sys_.draw(game_, list, s);
        ao_message_box(game_, list, box_text_, box_fade_);
    }

    // A key being set (CMain +0x134, 0x4156b0): Escape cancels (SE 2); the A / B / C keyboard rows
    // take the key pressed, the row that had it before taking this one's old key (0x415740), SE 1.
    // The pad rows wait for a pad button, which the player has none of: only cancelling ends them.
    bool key(const std::string& name) override {
        if (capture_ < 0) {
            if (state_ != 2) return false;
            if (key_slider_ >= 0) {
                // Aozora CSlider keyboard edit mode (CMain+0x128 == 2, 0x42dd30): Left/Right adjust value, A/B/Esc exits.
                if (name == "Left" || name == "Right") {
                    int v = std::clamp(value_of(key_slider_) + (name == "Right" ? 1 : -1), 0, range_of(key_slider_));
                    set_value(key_slider_, v);
                    game_.play_system_se(0);
                    return true;
                }
                if (name == "Escape" || name == "Return" || name == "Enter" || name == "Space" ||
                    name == game_.settings().key(Settings::KeyA) || name == game_.settings().key(Settings::KeyB)) {
                    game_.play_system_se(1);
                    key_slider_ = -1;
                    return true;
                }
                return true;
            }
            if (name == "Escape" || name == "Back" || name == "Backspace" || name == game_.settings().key(Settings::KeyB)) {
                game_.play_system_se(2);
                close();
                return true;
            }
            if ((name == "Return" || name == "Enter" || name == "Space" || name == game_.settings().key(Settings::KeyA)) &&
                hovered_row_ >= 0 && is_slider(hovered_row_)) {
                key_slider_ = hovered_row_;
                game_.play_system_se(1);
                return true;
            }
            if (name == "PageUp") { scroll() = std::max(0, scroll() - 400); return true; }
            if (name == "PageDown") { scroll() = std::min(std::max(0, total_ - shown_), scroll() + shown_); return true; }
            if (name == "Up") { move(-1); return true; }
            if (name == "Down") { move(1); return true; }
            return false;
        }
        if (name == "Escape") {
            cancel_capture();
            return true;
        }
        if (capture_ > 125) return true;
        Settings& st = game_.settings();
        int k = capture_ - 123;
        std::string old = st.key(Settings::KeyA + k);
        for (int j = 0; j < 3; ++j)
            if (j != k && st.key(Settings::KeyA + j) == name) st.keys[Settings::KeyA + j] = old;
        st.keys[Settings::KeyA + k] = name;
        capture_ = -1;
        game_.play_system_se(1);
        game_.apply_settings();
        return true;
    }

    void pointer(int type, double x, double y, int button) override {
        if (state_ == 3 || state_ == 0) return;
        const AoSystem& s = ao_system(game_);
        if (type == 2) drag_ = -1;
        if (drag_ >= 0 && type == 0) {
            drag_to(s, drag_, x);
            return;
        }
        if (capture_ >= 0) { // a key being set: a right click cancels (SE 2)
            if (type == 1 && button == 1) cancel_capture();
            return;
        }
        // The bar pages 400 back and its shown height on (0x4122a0 / 0x4123c0, state 0x2000).
        if (state_ == 2 && scroll_bar_input(game_, scroll_bar_, type, x, y, button, scroll(), 400, shown_,
                                            [this](int v) { scroll() = std::clamp(v, 0, std::max(0, total_ - shown_)); }))
            return;
        int tab = tabs_.hit(game_, s, x, y), sys = sys_.hit(game_, s, x, y);
        hover_glows(game_, tabs_.glow, 31, 4, tab);
        hover_glows(game_, sys_.glow, 25, 3, sys);
        auto* dock = static_cast<GameScreen*>(bar_.get());
        bool on_bar = dock && bar_pointer(type, x, y, button);
        int row = (tab >= 0 || sys >= 0 || on_bar || state_ != 2) ? -1 : control_at(s, x, y);
        hovered_row_ = row;
        for (int r : rows_) {
            bool on = r == row || r == key_slider_;
            if (on && !glows_[r].hovered) game_.play_system_se(0);
            glows_[r].hover(on);
        }
        if (type == 0) {
            int help_row = row >= 0 ? row : tab >= 0 ? tab : sys;
            if (help_row >= 0) {
                const AoButton& hb = s.row(help_row);
                if (tab >= 0) game_.show_help(hb.help, tabs_.x + hb.x + 40.0, 578.0, true);
                else if (sys >= 0) game_.show_help(hb.help, s.system_bar_x + hb.x + 40.0, 552.0, true);
                else {
                    double py = 35.0 - scroll() + offsets_[section_of(help_row)] + hb.y;
                    double hy = py < 0x118 ? py + 28.0 : py - 24.0;
                    double hx = is_slider(help_row) ? (x_ + hb.x + hb.anim[2] * 0.5) : x;
                    game_.show_help(hb.help, hx, hy, true);
                }
            } else if (!on_bar) {
                game_.hide_help();
            }
        }
        if (type != 1 || on_bar) return;
        if (button == 1) {
            if (key_slider_ >= 0) { key_slider_ = -1; game_.play_system_se(2); return; }
            game_.play_system_se(2);
            return close();
        }
        if (button != 0) return;
        if (tab >= 0) { // rows 31-34 (0x413e2f): the scroll at that page's top, kept in range
            game_.play_system_se(1);
            scroll() = std::min(offsets_[tab - 31], total_ - shown_);
            return;
        }
        if (sys >= 0) {
            game_.play_system_se(1);
            if (sys == 25) game_.run_bar_action(Game::BarAction::Title);
            else if (sys == 26) game_.run_bar_action(Game::BarAction::Exit);
            else close();
            return;
        }
        if (row >= 0) {
            key_slider_ = -1;
            click(s, row, x);
        }
    }

    // The wheel and the bar's up / down buttons move the pages 80 px (0x412bb0 / 0x412ec0).
    void wheel(double dy) override {
        if (state_ != 2) return;
        move(dy > 0 ? -1 : 1);
    }

private:
    std::string page_name(int k) const {
        char name[32];
        snprintf(name, sizeof(name), "ConfigMenu%02d.png", k + 1);
        if (k == 2 && !flag6_) return "ConfigMenu03_.png";
        return name;
    }
    int& scroll() { return game_.settings().config_scroll; } // [0xa868e0]
    int scroll() const { return game_.settings().config_scroll; }
    void move(int d) { scroll() = std::clamp(scroll() + 0x50 * d, 0, std::max(0, total_ - shown_)); }

    GameScreen* make_dock();
    bool bar_pointer(int type, double x, double y, int button);

    // 0x408cd0: x 6 px a frame from -48 to 0 (state 1 → 2) and back (3 → 0); alpha x × 256 / 48 + 256.
    int alpha() const { return state_ == 2 ? 256 : (static_cast<int>(x_) << 8) / 0x30 + 0x100; }

    void tick() {
        int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = frame;
        for (int n = 0; frame_ < frame && n < 120; ++n) ++frame_, step();
        frame_ = frame;
    }
    void step() {
        const AoSystem& s = ao_system(game_);
        bool instant = game_.settings().effect_speed(95) >= 32; // Aozora DAT_00a86894 / Parfait DAT_00e9a6d0
        if (state_ == 1) {
            if (instant) x_ = 0, state_ = 2;
            else {
                x_ += 6;
                if (x_ >= 0) x_ = 0, state_ = 2;
            }
        } else if (state_ == 3) {
            if (instant) x_ = -0x30, state_ = 0;
            else {
                x_ -= 6;
                if (x_ <= -0x30) x_ = -0x30, state_ = 0;
            }
        }
        // Once in (0x411656), CTabBar shows rows 31-34 and CSystemBar comes up.
        if (state_ == 2 && !tabs_.shown && !tabs_.buttons) tabs_.show(), sys_.shown = true;
        double to = state_ == 3 || state_ == 0 ? W : W - s.bw; // the save bar shows while a menu is open
        if (instant) bar_x_ = to;
        else bar_x_ = bar_x_ < to ? std::min(to, bar_x_ + 5) : std::max(to, bar_x_ - 5);
        title_.step(instant);
        scroll_bar_.step(instant);
        tabs_.step(s, instant);
        sys_.step(s, instant);
        for (auto& [r, gl] : glows_) gl.step();
        box_fade_ = std::clamp(box_fade_ + (capture_ >= 0 ? 1 : -1), 0, 6);
    }

    // A control's place: its Button.dat (x, y) on the page it belongs to (0x408e50 adds the pages
    // above to rows 93-114 and 147-198, 115-122 and 199-218, 123-146).
    int section_of(int row) const {
        if ((row >= 93 && row <= 114) || (row >= 147 && row <= 198)) return 1;
        if ((row >= 115 && row <= 122) || (row >= 199 && row <= 218)) return 2;
        if (row >= 123 && row <= 146) return 3;
        return 0;
    }

    void cancel_capture() {
        capture_ = -1;
        game_.play_system_se(2);
    }

    // Aozora.exe 0x409440: SystemVoice.dat (val, flag) pairs; when flag 6 == 0, row 217 is patched to (-1, -1) (OFF).
    std::pair<int, int> sv_entry(int row) const {
        if (!flag6_ && row == 217) return {-1, -1};
        if (auto d = game_.engine().read_any("SystemVoice.dat")) {
            size_t off = static_cast<size_t>(row - 211) * 8;
            if (off + 8 <= d->size()) return {le32(*d, off), le32(*d, off + 4)};
        }
        return row == 218 ? std::pair<int, int>{-1, -1} : std::pair<int, int>{row - 210, row - 211};
    }
    int value_of(int row) const {
        if (row >= 147 && row <= 198) { // FontColor slider: 0-16 of channel (row - 147) % 4
            int g = (row - 147) / 4, k = (row - 147) % 4;
            auto& sl = game_.settings().sliders;
            auto it = sl.find(200 + 4 * g + k);
            if (it != sl.end()) return static_cast<int>(std::lround(it->second * 16));
            auto colors = const_cast<Game&>(game_).engine().font_colors();
            if (g >= static_cast<int>(colors.size())) return 16;
            return k == 0 ? colors[g].r : k == 1 ? colors[g].g : colors[g].b;
        }
        if (row >= 199 && row <= 210) {
            auto& o = game_.settings().options;
            auto it = o.find(0x20000 + row);
            return it != o.end() ? it->second : 1;
        }
        if (row >= 211) return ao_var(const_cast<Game&>(game_), 0x978);
        const AoBinding* b = binding_of(row);
        return b ? ao_var(const_cast<Game&>(game_), b->var) : 0;
    }
    int range_of(int row) const {
        if (row >= 147 && row <= 198) return 0x10;
        const AoBinding* b = binding_of(row);
        return b ? b->value : 1;
    }
    bool selected(int row) const {
        if (row >= 211) return value_of(row) == sv_entry(row).first;
        if (row >= 199) return value_of(row) == 1;
        const AoBinding* b = binding_of(row);
        return !b || value_of(row) == b->value;
    }

    void draw_control(DrawList& list, const AoSystem& s, int row, double y0, int a) {
        double px = x_, py = y0 + offsets_[section_of(row)];
        if (!is_slider(row)) {
            ao_button(game_, list, s, row, px, py, a, selected(row), glows_[row]);
            return;
        }
        // CSlider (vtable 0x480334; draw 0x42dd30): its knob (animation 0) at x + width × value /
        // range, plain then added in the glow colour once the menu is in; at the menu's alpha while
        // it moves.
        const AoButton& b = s.row(row);
        double kx = px + b.x + b.anim[2] * value_of(row) / std::max(1, range_of(row)), ky = py + b.y;
        if (a < 256) {
            draw_ani(game_, list, b.ani, b.anim[0], 0, kx, ky, std::max(0, a) / 256.0);
            return;
        }
        draw_ani(game_, list, b.ani, b.anim[0], 0, kx, ky);
        draw_ani(game_, list, b.ani, b.anim[0], 0, kx, ky, 1, 0x2000, glow_of(s, glows_[row].value()));
        if (key_slider_ == row) {
            // Aozora CSlider::Draw (0x42dd30:842-889): flashing left/right arrows (Slider.ani anim 1 & 2) in key edit mode.
            const AoGlow& gl = glows_[row];
            double off = 24.0 + gl.pulse / 32.0;
            double aa = std::clamp((gl.on - gl.pulse / 2) / 256.0, 0.0, 1.0);
            draw_ani(game_, list, b.ani, 1, 0, kx - off, ky, aa);
            draw_ani(game_, list, b.ani, 2, 0, kx + off, ky, aa);
        }
    }

    // CConfigString (vtable 0x480764; 0x409780): the font's name (0), the keyboard's A / B / C keys
    // (1-3) and the characters' names in their colours (7-) in type 0x800 (group 11), centred on
    // ConfigString.dat's point; white but the names. The pad's buttons (4-6) are not drawn here.
    void draw_strings(DrawList& list, const AoSystem& s, double y0, int a) {
        auto colors = game_.engine().font_colors();
        for (int i = 0; i < static_cast<int>(s.strings.size()); ++i) {
            std::string text;
            uint32_t rgb = 0xffffff;
            int section = i == 0 ? 1 : i <= 6 ? 3 : 1;
            if (i == 0) text = game_.settings().font;
            else if (i <= 3) text = game_.settings().key(Settings::KeyA + i - 1);
            else if (i <= 6) { // the pad's A / B / C buttons ([0xa867dc], starting 0 / 1 / 2): "BUTTON%d"
                auto& o = game_.settings().options;
                auto it = o.find(0x30000 + i - 4);
                text = "BUTTON" + std::to_string((it != o.end() ? it->second : i - 4) + 1);
            }
            else if (i - 7 < static_cast<int>(colors.size())) {
                int g = i - 7;
                auto ch = [&](int k) { return static_cast<uint32_t>(std::min(255, value_of(147 + 4 * g + k) * 16)); };
                text = colors[g].name;
                rgb = ch(0) << 16 | ch(1) << 8 | ch(2);
            }
            if (text.empty()) continue;
            TextStyle st = ao_style(s, 0x800, rgb, W);
            double w = cp932_bytes(text) * st.char_width / 2;
            double tx = x_ + s.strings[i].first - std::trunc(w / 2);
            double ty = y0 + offsets_[section] + s.strings[i].second - std::trunc(st.font_size / 2);
            ao_text(list, text, st, tx, ty, std::clamp(a, 0, 256) / 256.0);
        }
    }

    int control_at(const AoSystem& s, double mx, double my) const {
        // Type 0x200 / 0x400 controls answer only inside the clip (0x403340, 0x42db30).
        if (my < s.bw || my >= H - s.bw - 35) return -1;
        double y0 = 35 - scroll();
        for (int r : rows_) {
            double px = x_, py = y0 + offsets_[section_of(r)];
            if (is_slider(r)) {
                const AoButton& b = s.row(r);
                double sx = px + b.x, sy = py + b.y;
                if (mx >= sx - 6 && mx < sx + b.anim[2] + 6 && my >= sy - 12 && my < sy + 12) return r;
            } else if (ao_button_hit(const_cast<Game&>(game_), s, r, px, py, mx, my)) {
                return r;
            }
        }
        return -1;
    }

    void drag_to(const AoSystem& s, int row, double mx) {
        const AoButton& b = s.row(row);
        // 0x42e040: ((width / range) / 2 + x - the track's x) × range / width.
        int range = range_of(row), w = std::max(1, b.anim[2]);
        int v = std::clamp((w / range / 2 + static_cast<int>(mx - (x_ + b.x))) * range / w, 0, range);
        set_value(row, v);
    }

    void set_value(int row, int v) {
        if (row >= 147 && row <= 198) {
            int g = (row - 147) / 4, k = (row - 147) % 4;
            game_.settings().sliders[200 + 4 * g + k] = v / 16.0;
        } else if (row >= 199 && row <= 210) {
            game_.settings().options[0x20000 + row] = v;
        } else if (row >= 211) {
            set_ao_var(game_, 0x978, v);
        } else if (const AoBinding* b = binding_of(row)) {
            set_ao_var(game_, b->var, v);
        }
        game_.apply_settings();
    }

    // A click (0x413c9f-0x413f0f): a slider is taken by the pointer until it is let go; a row that
    // flips flips; a font button picks the previous / next font; a colour's reset button puts the
    // FontColor.dat colour back; other rows set their variable to their value.
    void click(const AoSystem& s, int row, double mx) {
        if (is_slider(row)) {
            drag_ = row;
            drag_to(s, row, mx);
            return;
        }
        if (row == 104 || row == 105) {
            game_.play_system_se(1);
            game_.cycle_font(row == 104 ? -1 : 1);
            game_.apply_settings();
            return;
        }
        if (row >= 147 && row <= 198) { // (row - 147) % 4 == 3
            game_.play_system_se(1);
            int g = (row - 147) / 4;
            for (int k = 0; k < 3; ++k) game_.settings().sliders.erase(200 + 4 * g + k);
            game_.apply_settings();
            return;
        }
        if (row >= 123 && row <= 128) { // 0x413b3x: the CMessageBox prompt, then the key (0x4156b0)
            game_.play_system_se(1);
            static const char* const prompts[6] = {
                "Ａボタンに割り当てるキーを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｂボタンに割り当てるキーを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｃボタンに割り当てるキーを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ａボタンに割り当てるボタンを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｂボタンに割り当てるボタンを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｃボタンに割り当てるボタンを押してください@n（右クリック、ＥＳＣキーでキャンセル）"};
            capture_ = row;
            box_text_ = prompts[row - 123];
            return;
        }
        if (row >= 211) { // Aozora.exe 0x413ec3..0x413f14: val < 0 (OFF) is always allowed; val >= 0 checks global flag
            auto [val, flag] = sv_entry(row);
            if (val >= 0 && flag >= 0 && game_.engine().vm().read_global_flag(flag) == 0) {
                game_.info("クリアしないと使用できません");
                game_.play_system_se(3);
                return;
            }
            if (value_of(row) != val) {
                set_value(row, val);
                game_.play_system_se(1);
                if (val >= 1) game_.play_system_voice(0);
            }
            return;
        }
        if (row >= 199 || toggles(row)) {
            game_.play_system_se(1);
            return set_value(row, value_of(row) == 0); // *var = *var == 0
        }
        const AoBinding* b = binding_of(row);
        if (b && value_of(row) != b->value) {
            game_.play_system_se(1);
            set_value(row, b->value);
        }
    }

    std::string pages_[4];
    int heights_[4] = {}, offsets_[4] = {}, total_ = 1, shown_ = 1;
    bool flag6_ = false;
    int state_ = 1;
    double x_ = -0x30;
    std::vector<int> rows_;
    std::map<int, AoGlow> glows_;
    int drag_ = -1, hovered_row_ = -1, key_slider_ = -1;
    int capture_ = -1, box_fade_ = 0; // the key row being set; its prompt box's fade
    std::string box_text_;
    AoTitleBar title_;
    AoScrollBar scroll_bar_;
    AoTabBar tabs_;
    AoSystemBar sys_;
    std::unique_ptr<GameScreen> bar_;
    double bar_x_ = W;
    int64_t frame_ = -1;
};

GameScreen* AozoraConfigScreen::make_dock() {
    auto* dock = new AozoraSaveScreen(game_, true, true);
    dock->bar_scroll = [this](int d) { move(d); };
    return dock;
}

bool AozoraConfigScreen::bar_pointer(int type, double x, double y, int button) {
    return static_cast<AozoraSaveScreen*>(bar_.get())->bar_pointer(type, x, y, button);
}

// --- Parfait's config (CConfigMenu: init 0x408850, update 0x408c20, draw 0x408c80, close 0x408fc0;
// its controls 0x408e00) ---
//
// One picture, ConfigMenu.bmp (770 × 2460, with ConfigMenu-msk.fil), at (x, 35 - scroll) inside
// y 35-535; its controls are rows 0xab-0x136 of the exe's button table (0x46bd50, 0xa0 a row: x, y,
// frame, type; variable +0x98 ([0xe9xxxx], the low half below), value +0x9c). Type 0xa is an
// option, on while its variable holds its value; 0xb a check box, 0xc a radio button, 0xd a slider
// (the frame is its width); the rest are plain buttons. The picture has every option painted lit:
// 0x408850 stamps an option that is off with its ConfigMenuButton.ani frame at colour × 0x80
// (blit 0x10), a check that is on with CheckButton.ani frame 1 at x + 10 (x + 5 for the voices),
// the radio that is on with RadioButton.ani frame 1 at x + 5.
struct PfRow {
    int row, x, y, frame, type, var, value;
};
constexpr PfRow kPfRows[] = {
    {0xab, 310, 70, 0, 0xa, 0xa680, 1}, {0xac, 510, 70, 1, 0xa, 0xa680, 0}, {0xad, 310, 100, 31, 0xa, 0xa6b8, 1},
    {0xae, 510, 100, 32, 0xa, 0xa6b8, 0}, {0xaf, 270, 130, 2, 0xa, 0xaf0c, 0}, {0xb0, 410, 130, 3, 0xa, 0xaf0c, 1},
    {0xb1, 550, 130, 4, 0xa, 0xaf0c, 2}, {0xb2, 310, 160, 5, 0xa, 0xa684, 1}, {0xb3, 510, 160, 6, 0xa, 0xa684, 0},
    {0xb4, 310, 190, 7, 0xa, 0xa6a4, 1}, {0xb5, 510, 190, 8, 0xa, 0xa6a4, 0}, {0xb6, 310, 220, 7, 0xa, 0xa698, 1},
    {0xb7, 510, 220, 8, 0xa, 0xa698, 0}, {0xb8, 310, 250, 7, 0xa, 0xa69c, 1}, {0xb9, 510, 250, 8, 0xa, 0xa69c, 0},
    {0xba, 310, 280, 7, 0xa, 0xa6a8, 1}, {0xbb, 510, 280, 8, 0xa, 0xa6a8, 0}, {0xbc, 310, 880, 9, 0xa, 0xa688, 0},
    {0xbd, 510, 880, 10, 0xa, 0xa688, 1}, {0xbe, 310, 910, 11, 0xa, 0xa6b0, 1}, {0xbf, 510, 910, 12, 0xa, 0xa6b0, 0},
    {0xc0, 270, 1060, 13, 0xa, 0xaef0, 0}, {0xc1, 410, 1060, 14, 0xa, 0xaef0, 1},
    {0xc2, 550, 1060, 15, 0xa, 0xaef0, 2}, {0xc3, 310, 1090, 11, 0xa, 0xa6c0, 1},
    {0xc4, 510, 1090, 12, 0xa, 0xa6c0, 0}, {0xc5, 310, 1120, 11, 0xa, 0xa6bc, 1},
    {0xc6, 510, 1120, 12, 0xa, 0xa6bc, 0}, {0xc7, 310, 400, 16, 0xa, 0xa6c4, 0},
    {0xc8, 510, 400, 17, 0xa, 0xa6c4, 1}, {0xc9, 310, 430, 16, 0xa, 0xa6c8, 0}, {0xca, 510, 430, 17, 0xa, 0xa6c8, 1},
    {0xcb, 310, 460, 16, 0xa, 0xa6cc, 0}, {0xcc, 510, 460, 17, 0xa, 0xa6cc, 1}, {0xcd, 310, 490, 16, 0xa, 0xa6d0, 0},
    {0xce, 510, 490, 17, 0xa, 0xa6d0, 1}, {0xcf, 270, 2260, 18, 0xa, 0xaef4, 1},
    {0xd0, 410, 2260, 19, 0xa, 0xaef4, 2}, {0xd1, 550, 2260, 20, 0xa, 0xaef4, 4},
    {0xd2, 270, 2290, 18, 0xa, 0xaef8, 1}, {0xd3, 410, 2290, 19, 0xa, 0xaef8, 2},
    {0xd4, 550, 2290, 20, 0xa, 0xaef8, 4}, {0xd5, 270, 2320, 18, 0xa, 0xaefc, 1},
    {0xd6, 410, 2320, 19, 0xa, 0xaefc, 2}, {0xd7, 550, 2320, 20, 0xa, 0xaefc, 4},
    {0xd8, 270, 2350, 18, 0xa, 0xaf00, 1}, {0xd9, 410, 2350, 19, 0xa, 0xaf00, 2},
    {0xda, 550, 2350, 20, 0xa, 0xaf00, 4}, {0xdb, 270, 2380, 18, 0xa, 0xaf04, 1},
    {0xdc, 410, 2380, 19, 0xa, 0xaf04, 2}, {0xdd, 550, 2380, 20, 0xa, 0xaf04, 4},
    {0xde, 270, 2410, 18, 0xa, 0xaf08, 1}, {0xdf, 410, 2410, 19, 0xa, 0xaf08, 2},
    {0xe0, 550, 2410, 20, 0xa, 0xaf08, 4}, {0xe1, 310, 550, 21, 0xa, 0xa6d4, 1},
    {0xe2, 510, 550, 22, 0xa, 0xa6d4, 0}, {0xe3, 310, 580, 21, 0xa, 0xa6d8, 1}, {0xe4, 510, 580, 22, 0xa, 0xa6d8, 0},
    {0xe5, 310, 610, 21, 0xa, 0xa6dc, 1}, {0xe6, 510, 610, 22, 0xa, 0xa6dc, 0}, {0xe7, 310, 640, 21, 0xa, 0xa6e0, 1},
    {0xe8, 510, 640, 22, 0xa, 0xa6e0, 0}, {0xe9, 310, 670, 21, 0xa, 0xa6e4, 1}, {0xea, 510, 670, 22, 0xa, 0xa6e4, 0},
    {0xeb, 310, 700, 21, 0xa, 0xa6e8, 1}, {0xec, 510, 700, 22, 0xa, 0xa6e8, 0}, {0xed, 635, 1180, 23, 0xa, 0x0, 0},
    {0xee, 635, 1210, 23, 0xa, 0x0, 0}, {0xef, 635, 1240, 23, 0xa, 0x0, 0}, {0xf0, 635, 1270, 23, 0xa, 0x0, 0},
    {0xf1, 635, 1300, 23, 0xa, 0x0, 0}, {0xf2, 635, 1330, 23, 0xa, 0x0, 0}, {0xf3, 635, 1360, 23, 0xa, 0x0, 0},
    {0xf4, 635, 1390, 23, 0xa, 0x0, 0}, {0xf5, 635, 1420, 23, 0xa, 0x0, 0}, {0xf6, 410, 2020, 26, 0xa, 0x0, 0},
    {0xf7, 410, 2050, 26, 0xa, 0x0, 0}, {0xf8, 410, 2080, 26, 0xa, 0x0, 0}, {0xf9, 410, 2140, 26, 0xa, 0x0, 0},
    {0xfa, 410, 2170, 26, 0xa, 0x0, 0}, {0xfb, 410, 2200, 26, 0xa, 0x0, 0}, {0xfc, 60, 1690, 28, 0xb, 0xa68c, 0},
    {0xfd, 60, 1720, 28, 0xb, 0xa690, 0}, {0xfe, 60, 310, 28, 0xb, 0xa6ec, 0}, {0xff, 60, 340, 28, 0xb, 0xa6f0, 0},
    {0x100, 60, 940, 28, 0xb, 0xa6ac, 0}, {0x101, 60, 970, 28, 0xb, 0xa6b4, 0},
    {0x102, 65, 1780, 27, 0xb, 0xa640, 0}, {0x103, 170, 1780, 27, 0xb, 0xa644, 0},
    {0x104, 275, 1780, 27, 0xb, 0xa648, 0}, {0x105, 380, 1780, 27, 0xb, 0xa64c, 0},
    {0x106, 485, 1780, 27, 0xb, 0xa650, 0}, {0x107, 590, 1780, 27, 0xb, 0xa654, 0},
    {0x108, 65, 1810, 27, 0xb, 0xa658, 0}, {0x109, 170, 1810, 27, 0xb, 0xa65c, 0},
    {0x10a, 275, 1810, 27, 0xb, 0xa660, 0}, {0x10b, 380, 1810, 27, 0xb, 0xa664, 0},
    {0x10c, 65, 1870, 27, 0xc, 0xaf3c, 1}, {0x10d, 170, 1870, 27, 0xc, 0xaf3c, 2},
    {0x10e, 275, 1870, 27, 0xc, 0xaf3c, 3}, {0x10f, 380, 1870, 27, 0xc, 0xaf3c, 4},
    {0x110, 485, 1870, 27, 0xc, 0xaf3c, 5}, {0x111, 590, 1870, 27, 0xc, 0xaf3c, 6},
    {0x112, 65, 1900, 27, 0xc, 0xaf3c, 0}, {0x113, 295, 1030, 24, 0xa, 0x0, 0}, {0x114, 630, 1030, 25, 0xa, 0x0, 0},
    {0x115, 310, 1550, 350, 0xd, 0xaec0, 0}, {0x116, 310, 1580, 350, 0xd, 0xaec4, 0},
    {0x117, 310, 1610, 350, 0xd, 0xaec8, 0}, {0x118, 310, 1640, 350, 0xd, 0xaecc, 0},
    {0x119, 310, 1670, 350, 0xd, 0xaed0, 0}, {0x11a, 310, 830, 350, 0xd, 0xaed4, 0},
    {0x11b, 310, 860, 350, 0xd, 0xaed8, 0}, {0x11c, 180, 1190, 120, 0xd, 0xae1c, 0},
    {0x11d, 340, 1190, 120, 0xd, 0xae20, 0}, {0x11e, 500, 1190, 120, 0xd, 0xae24, 0},
    {0x11f, 180, 1220, 120, 0xd, 0xae28, 0}, {0x120, 340, 1220, 120, 0xd, 0xae2c, 0},
    {0x121, 500, 1220, 120, 0xd, 0xae30, 0}, {0x122, 180, 1250, 120, 0xd, 0xae34, 0},
    {0x123, 340, 1250, 120, 0xd, 0xae38, 0}, {0x124, 500, 1250, 120, 0xd, 0xae3c, 0},
    {0x125, 180, 1280, 120, 0xd, 0xae40, 0}, {0x126, 340, 1280, 120, 0xd, 0xae44, 0},
    {0x127, 500, 1280, 120, 0xd, 0xae48, 0}, {0x128, 180, 1310, 120, 0xd, 0xae4c, 0},
    {0x129, 340, 1310, 120, 0xd, 0xae50, 0}, {0x12a, 500, 1310, 120, 0xd, 0xae54, 0},
    {0x12b, 180, 1340, 120, 0xd, 0xae58, 0}, {0x12c, 340, 1340, 120, 0xd, 0xae5c, 0},
    {0x12d, 500, 1340, 120, 0xd, 0xae60, 0}, {0x12e, 180, 1370, 120, 0xd, 0xae64, 0},
    {0x12f, 340, 1370, 120, 0xd, 0xae68, 0}, {0x130, 500, 1370, 120, 0xd, 0xae6c, 0},
    {0x131, 180, 1400, 120, 0xd, 0xae70, 0}, {0x132, 340, 1400, 120, 0xd, 0xae74, 0},
    {0x133, 500, 1400, 120, 0xd, 0xae78, 0}, {0x134, 180, 1430, 120, 0xd, 0xae7c, 0},
    {0x135, 340, 1430, 120, 0xd, 0xae80, 0}, {0x136, 500, 1430, 120, 0xd, 0xae84, 0},
};

// A Parfait config variable as the player keeps it (as ao_var: the ones the player acts on map onto
// its settings, the rest are kept, Settings::options 0x40000 + var, from 0x407e60's starting values).
int pf_var(Game& g, int var) {
    Settings& st = g.settings();
    auto stored = [&](int def) {
        auto it = st.options.find(0x40000 + var);
        return it != st.options.end() ? it->second : def;
    };
    auto fn = [&](int row) { // 1 close the window, 2 auto, 4 skip
        int f = st.option(row);
        return f == 0 ? 1 : f == 1 ? 2 : 4;
    };
    switch (var) {
    case 0xa680: return st.option(Settings::ScreenModeRow) == 2 ? 0 : 1;
    case 0xaf0c: return std::clamp(st.option(Settings::CursorRow), 0, 2);
    case 0xa698: return st.option(Settings::HelpRow) == 0;
    case 0xa69c: return st.option(80) == 0;
    case 0xa6a8: return st.option(Settings::BgmTitleRow) == 0;
    case 0xa6c4: return st.effect_speed(Settings::ScreenEffectRow) >= 32 ? 1 : 0; // Parfait 0x407810: 0 通常表示, 1 瞬間表示
    case 0xa6c8: return st.effect_speed(Settings::StandEffectRow) >= 32 ? 1 : 0;
    case 0xa6cc: return st.effect_speed(Settings::WindowEffectRow) >= 32 ? 1 : 0;
    case 0xa6d0: return st.effect_speed(95) >= 32 ? 1 : 0;
    case 0xa688: return st.option(Settings::SkipModeRow) != 0;
    case 0xa6b0: return st.option(Settings::PunctuationWaitRow) == 0;
    case 0xaef0: return st.option(144) > 0 ? 1 : st.option(147) > 0 ? 0 : 2;
    case 0xa6c0: return st.option(137) != 0;
    case 0xa6ac: return st.option(Settings::ReadTextAtOnceRow) == 1;
    case 0xa68c: return st.option(158) != 0;
    case 0xa690: return st.option(159) != 0;
    case 0xaef4: return fn(Settings::RightClickRow);
    case 0xaef8: return fn(Settings::WheelRow);
    case 0xaefc: return fn(Settings::BButtonRow);
    case 0xaf00: return fn(Settings::CButtonRow);
    case 0xaf04: return fn(Settings::CtrlRow);
    case 0xaf08: return fn(Settings::ShiftRow);
    case 0xaec0: return static_cast<int>(std::lround(st.bgm_volume * 64));
    case 0xaec4: return static_cast<int>(std::lround(st.se_volume * 64));
    case 0xaec8: return static_cast<int>(std::lround(st.voice_volume * 64));
    case 0xaecc: return static_cast<int>(std::lround(st.system_volume * 64));
    case 0xaed0: return stored(0x40);
    case 0xaed4: return std::clamp(st.text_speed, 0, 32);
    case 0xaed8: return std::clamp(st.auto_speed, 0, 32);
    case 0xa6d4: return st.option(96) == 0;  // CheckWindow (0x406b8e): save confirm in list
    case 0xa6d8: return st.option(98) == 0;  // load confirm in list
    case 0xa6dc: return st.option(100) == 0; // save confirm from bar
    case 0xa6e0: return st.option(102) == 0; // load confirm from bar
    case 0xa6e4: return st.option(114) == 0; // title confirm
    case 0xa6e8: return st.option(116) == 0; // quit confirm
    case 0xa640: case 0xa644: case 0xa648: case 0xa64c: case 0xa650:
    case 0xa654: case 0xa658: case 0xa65c: case 0xa660: case 0xa664: // Parfait.exe 0x407810:162: all 10 char voice switches default ON (1)
    case 0xa6b8: case 0xa684: case 0xa6a4: return stored(1);
    default: return stored(0);
    }
}

void set_pf_var(Game& g, int var, int v) {
    Settings& st = g.settings();
    auto fn = [&](int row) { st.options[row] = v == 1 ? 0 : v == 2 ? 1 : 2; };
    switch (var) {
    case 0xa680: st.options[Settings::ScreenModeRow] = v ? 0 : 2; break;
    case 0xaf0c: st.options[Settings::CursorRow] = v; break;
    case 0xa698: st.options[Settings::HelpRow] = v ? 0 : 1; break;
    case 0xa69c: st.options[80] = v ? 0 : 1; break;
    case 0xa6a8: st.options[Settings::BgmTitleRow] = v ? 0 : 1; break;
    case 0xa6c4: st.sliders[Settings::ScreenEffectRow] = v ? 1.0 : 0.5; break;
    case 0xa6c8: st.sliders[Settings::StandEffectRow] = v ? 1.0 : 0.5; break;
    case 0xa6cc: st.sliders[Settings::WindowEffectRow] = v ? 1.0 : 0.5; break;
    case 0xa6d0: st.sliders[95] = v ? 1.0 : 0.5; break;
    case 0xa688: st.options[Settings::SkipModeRow] = v; break;
    case 0xa6b0: st.options[Settings::PunctuationWaitRow] = v ? 0 : 1; break;
    case 0xaef0:
        st.options[147] = v == 0 ? 2 : 0;
        st.options[144] = v == 1 ? 1 : 0;
        break;
    case 0xa6c0: st.options[137] = v ? 2 : 0; break;
    case 0xa6ac: st.options[Settings::ReadTextAtOnceRow] = v ? 1 : 0; break;
    case 0xa68c: st.options[158] = v; break;
    case 0xa690: st.options[159] = v; break;
    case 0xaef4: fn(Settings::RightClickRow); break;
    case 0xaef8: fn(Settings::WheelRow); break;
    case 0xaefc: fn(Settings::BButtonRow); break;
    case 0xaf00: fn(Settings::CButtonRow); break;
    case 0xaf04: fn(Settings::CtrlRow); break;
    case 0xaf08: fn(Settings::ShiftRow); break;
    case 0xaec0: st.bgm_volume = v / 64.0f; break;
    case 0xaec4: st.se_volume = v / 64.0f; break;
    case 0xaec8: st.voice_volume = v / 64.0f; break;
    case 0xaecc: st.system_volume = v / 64.0f; break;
    case 0xa6d4: st.options[96] = v ? 0 : 1; break;
    case 0xa6d8: st.options[98] = v ? 0 : 1; break;
    case 0xa6dc: st.options[100] = v ? 0 : 1; break;
    case 0xa6e0: st.options[102] = v ? 0 : 1; break;
    case 0xa6e4: st.options[114] = v ? 0 : 1; break;
    case 0xa6e8: st.options[116] = v ? 0 : 1; break;
    case 0xaed4: st.text_speed = v; break;
    case 0xaed8: st.auto_speed = v; break;
    default: st.options[0x40000 + var] = v; break;
    }
}

class ParfaitConfigScreen : public GameScreen {
public:
    explicit ParfaitConfigScreen(Game& game) : GameScreen(game) {
        const AoSystem& s = ao_system(game);
        int w = 0, h = 0;
        AssetRef ref = game.engine().find("ConfigMenu.bmp", {"System"});
        total_ = ref.valid() && game.engine().size_of(ref, w, h) ? h : 2460;
        scroll() = std::clamp(scroll(), 0, std::max(0, total_ - Shown));
        // 0x408c20: the menu's 通常 / 瞬間 effect ([0xe9a6d0]) puts it straight in.
        x_ = pf_var(game, 0xa6d0) ? 0 : -0x30;
        title_.anim = 0, title_.frame = 2;
        scroll_bar_.parfait = true;
        scroll_bar_.total = total_, scroll_bar_.shown = Shown;
        tabs_.anim = 0, tabs_.frame = 0, tabs_.first = 31, tabs_.last = 34, tabs_.x = -s.bw;
        for (auto& gl : tabs_.glow) gl.parfait();
        for (auto& gl : sys_.glow) gl.parfait();
        auto* dock = new AozoraSaveScreen(game, true, true);
        dock->bar_scroll = [this](int d) { move(d); };
        bar_ = std::unique_ptr<GameScreen>(dock);
        bar_x_ = game.save_bar_left();
        for (const auto& r : kPfRows) {
            if (r.type == 0xe) continue;
            AoGlow& gl = glows_[r.row];
            if (r.type == 0xd) gl.top = 0x80; // CSlider 0x424ee0: to 0xc0 by 0x20, then 0 ↔ 0x80 by 4
            else gl.parfait();                // CButton 0x405b00
        }
        game.play_system_se(4); // Parfait CConfigMenu::Open (0x408e00:1136): SystemSE_Menu (4)
    }

    bool backdrop() const override { return true; }

    void begin_close() override {
        if (state_ == 3 || state_ == 0) return;
        state_ = 3; // 0x408fc0
        game_.hide_help();
        title_.close();
        scroll_bar_.close();
        tabs_.close();
        sys_.shown = false;
        drag_ = -1;
        game_.save_settings();
    }
    bool closed() const override {
        const AoSystem& s = ao_system(game_);
        return state_ == 0 && title_.gone() && scroll_bar_.gone() && tabs_.gone(s) && sys_.gone();
    }

    void draw(DrawList& list) override {
        tick();
        g_decoration = pf_var(game_, 0xaef0);
        const AoSystem& s = ao_system(game_);
        int a = alpha();
        double op = std::clamp(a, 0, 256) / 256.0;
        double y0 = 35 - scroll();
        size_t first = list.items.size();
        game_.draw_asset(list, "ConfigMenu.bmp", "ConfigMenu-msk.fil", x_, y0, op);
        for (const auto& r : kPfRows) draw_stamp(list, r, y0, op);
        if (state_ == 2)
            for (const auto& r : kPfRows) draw_control(list, r, y0);
        else if (state_ == 1)
            for (const auto& r : kPfRows)
                if (r.type == 0xd) draw_knob(list, r, y0, op); // 0x424f40 while the menu moves: the knob at its alpha
        draw_strings(list, y0, op);
        clip_items(list, first, 0, 35, W, Shown);

        if (auto* dock = bar_.get()) dock->draw_docked(list, bar_x_, std::clamp((W - bar_x_) / s.bw, 0.0, 1.0));
        scroll_bar_.draw(game_, list, s, scroll(), bar_x_);
        title_.draw(game_, list);
        tabs_.draw(game_, list, s);
        sys_.draw(game_, list, s);
        ao_message_box(game_, list, box_text_, box_fade_);
    }

    // A key being set (rows 0xf6-0xfb, CKeyConfig vtable 0x4609ec): as Aozora's.
    bool key(const std::string& name) override {
        if (capture_ < 0) {
            if (state_ != 2) return false;
            if (name == "Escape" || name == "Back" || name == "Backspace" || name == game_.settings().key(Settings::KeyB)) {
                game_.play_system_se(2);
                close();
                return true;
            }
            if (name == "PageUp") { scroll() = std::max(0, scroll() - 400); return true; }
            if (name == "PageDown") { scroll() = std::min(std::max(0, total_ - Shown), scroll() + Shown); return true; }
            if (name == "Up") { move(-1); return true; }
            if (name == "Down") { move(1); return true; }
            return false;
        }
        if (name == "Escape") {
            cancel_capture();
            return true;
        }
        if (capture_ > 0xf8) return true; // the pad's rows wait for a pad button
        Settings& st = game_.settings();
        int k = capture_ - 0xf6;
        std::string old = st.key(Settings::KeyA + k);
        for (int j = 0; j < 3; ++j)
            if (j != k && st.key(Settings::KeyA + j) == name) st.keys[Settings::KeyA + j] = old;
        st.keys[Settings::KeyA + k] = name;
        capture_ = -1;
        game_.apply_settings();
        return true;
    }

    void pointer(int type, double x, double y, int button) override {
        if (state_ == 3 || state_ == 0) return;
        const AoSystem& s = ao_system(game_);
        if (type == 2) drag_ = -1;
        if (drag_ >= 0 && type == 0) {
            drag_to(*drag_row_, x);
            return;
        }
        if (capture_ >= 0) {
            if (type == 1 && button == 1) cancel_capture();
            return;
        }
        // The bar pages 400 (0x412xxx: DAT_00e9aeac -= 400) and the wheel 0x50.
        if (state_ == 2 && scroll_bar_input(game_, scroll_bar_, type, x, y, button, scroll(), 400, Shown,
                                            [this](int v) { scroll() = std::clamp(v, 0, std::max(0, total_ - Shown)); }))
            return;
        int tab = tabs_.hit(game_, s, x, y), sys = sys_.hit(game_, s, x, y);
        hover_glows(game_, tabs_.glow, 31, 4, tab);
        hover_glows(game_, sys_.glow, 25, 3, sys);
        bool on_bar = bar_ && static_cast<AozoraSaveScreen*>(bar_.get())->bar_pointer(type, x, y, button);
        const PfRow* row = (tab >= 0 || sys >= 0 || on_bar || state_ != 2) ? nullptr : control_at(x, y);
        for (auto& [r, gl] : glows_) {
            bool on = row && row->row == r;
            if (on && !gl.hovered) game_.play_system_se(0); // Parfait 0x413840: hover plays SystemSE_Cursor
            gl.hover(on);
        }
        if (type == 0 && !on_bar) {
            std::string help;
            if (tab >= 0) help = s.row(tab).help;
            else if (sys >= 0) help = s.row(sys).help;
            else if (row) help = pf_config_help(row->row);
            if (!help.empty()) game_.show_help(help, x, y);
            else game_.hide_help();
        }
        if (type != 1 || on_bar) return;
        if (button == 1) {
            game_.play_system_se(2); // Parfait 0x411c90:970: right-click closes with SystemSE_Cancel
            return close();
        }
        if (button != 0) return;
        if (tab >= 0) { // rows 0x96-0x99: the scroll from 0x478190 (0 / 720 / 1440 / 1920)
            game_.play_system_se(1);
            static const int top[4] = {0, 720, 1440, 1920};
            scroll() = std::clamp(top[tab - 31], 0, std::max(0, total_ - Shown));
            return;
        }
        if (sys >= 0) {
            game_.play_system_se(1);
            if (sys == 25) game_.run_bar_action(Game::BarAction::Title);
            else if (sys == 26) game_.run_bar_action(Game::BarAction::Exit);
            else close();
            return;
        }
        if (row) click(*row, x);
    }

    void wheel(double dy) override {
        if (state_ != 2) return;
        move(dy > 0 ? -1 : 1);
    }

private:
    static constexpr int Shown = 500; // the clip 35-535 (0x408c80)
    int& scroll() { return game_.settings().config_scroll; } // [0xe9aeac]
    int scroll() const { return game_.settings().config_scroll; }
    void move(int d) { scroll() = std::clamp(scroll() + 0x50 * d, 0, std::max(0, total_ - Shown)); }

    int alpha() const { return state_ == 2 ? 256 : (static_cast<int>(x_) << 8) / 0x30 + 0x100; }

    void tick() {
        int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = frame;
        for (int n = 0; frame_ < frame && n < 120; ++n) ++frame_, step();
        frame_ = frame;
    }
    void step() {
        const AoSystem& s = ao_system(game_);
        bool instant = pf_var(game_, 0xa6d0) != 0;
        if (state_ == 1) {
            x_ = instant ? 0 : x_ + 6;
            if (x_ >= 0) x_ = 0, state_ = 2;
        } else if (state_ == 3) {
            x_ = instant ? -0x30 : x_ - 6;
            if (x_ <= -0x30) x_ = -0x30, state_ = 0;
        }
        if (state_ == 2 && !tabs_.shown && !tabs_.buttons) tabs_.show(), sys_.shown = true;
        double to = state_ == 3 || state_ == 0 ? W : W - s.bw;
        if (instant) bar_x_ = to;
        else bar_x_ = bar_x_ < to ? std::min(to, bar_x_ + 5) : std::max(to, bar_x_ - 5);
        title_.step(instant);
        scroll_bar_.step(instant);
        tabs_.step(s, instant);
        sys_.step(s, instant);
        for (auto& [r, gl] : glows_) gl.step();
        box_fade_ = std::clamp(box_fade_ + (capture_ >= 0 ? 1 : -1), 0, 6);
    }

    void cancel_capture() {
        capture_ = -1;
        game_.play_system_se(2);
    }

    // Parfait.exe 0x408e00 has a bug (cmp esi, 0x476bb4) giving rows 0x118/0x119 (SystemSE/SystemVoice)
    // range 0x20 even though their defaults & volume formulas use 0x40 (>> 6). Use 0x40 so 0..100% works cleanly.
    static int range_of(const PfRow& r) { return r.row <= 0x119 ? 0x40 : r.row <= 0x11b ? 0x20 : 0x10; }

    // A colour slider's value: 0-16 of group (row - 0x11c) / 3's channel, the exe's default (0x460450).
    int colour_value(int g, int k) const {
        auto& sl = game_.settings().sliders;
        auto it = sl.find(200 + 4 * g + k);
        if (it != sl.end()) return static_cast<int>(std::lround(it->second * 16));
        auto colors = game_.engine().font_colors();
        if (g >= static_cast<int>(colors.size())) return 16;
        return k == 0 ? colors[g].r : k == 1 ? colors[g].g : colors[g].b;
    }
    int value_of(const PfRow& r) const {
        if (r.row >= 0x11c) return colour_value((r.row - 0x11c) / 3, (r.row - 0x11c) % 3);
        if (r.var == 0) return 0;
        int v = pf_var(const_cast<Game&>(game_), r.var);
        return r.type == 0xd ? std::clamp(v, 0, range_of(r)) : v; // 0x424e50 keeps it in range
    }
    bool on(const PfRow& r) const {
        if (r.type == 0xb) return value_of(r) != 0;
        return value_of(r) == r.value;
    }

    void draw_stamp(DrawList& list, const PfRow& r, double y0, double op) {
        double x = x_ + r.x, y = y0 + r.y;
        if (r.type == 0xa && r.var != 0 && !on(r)) {
            draw_ani(game_, list, "ConfigMenuButton.ani", 0, r.frame, x, y, (0x80 / 256.0) * op, 0x10);
        } else if (r.type == 0xb && on(r)) {
            draw_ani(game_, list, "CheckButton.ani", 0, 1, x + (r.row >= 0x102 ? 5 : 10), y, op);
        } else if (r.type == 0xc && on(r)) {
            draw_ani(game_, list, "RadioButton.ani", 0, 1, x + 5, y, op);
        }
    }

    // CSlider's knob (0x424f40): Slider.ani 0 at x + width × value / range, then added at its glow.
    void draw_knob(DrawList& list, const PfRow& r, double y0, double op) {
        double kx = x_ + r.x + r.frame * value_of(r) / range_of(r), ky = y0 + r.y;
        draw_ani(game_, list, "Slider.ani", 0, 0, kx, ky, op);
    }
    void draw_control(DrawList& list, const PfRow& r, double y0) {
        if (r.type == 0xe) return;
        const AoGlow& gl = glows_[r.row];
        if (r.type == 0xd) {
            draw_knob(list, r, y0, 1);
            double kx = x_ + r.x + r.frame * value_of(r) / range_of(r);
            if (gl.value() > 0) draw_ani(game_, list, "Slider.ani", 0, 0, kx, y0 + r.y, gl.value() / 256.0, 0x100);
            return;
        }
        // CButton (0x405b50): its ConfigMenuButton.ani frame added at the glow.
        if (gl.value() > 0) draw_ani(game_, list, "ConfigMenuButton.ani", 0, r.frame, x_ + r.x, y0 + r.y, gl.value() / 256.0, 0x100);
    }

    // The texts (0x409030, 16 surfaces drawn by 0x4086b0 at 0x460570's places): the keyboard's
    // A / B / C keys and the pad's "BUTTON%d" (120 wide), the font's name (180), the characters'
    // names in their colours (100); type 0x200, centred: (width - 7 × bytes) / 2.
    void draw_strings(DrawList& list, double y0, double op) {
        static const int place[16][2] = {{410, 2020}, {410, 2050}, {410, 2080}, {410, 2140}, {410, 2170}, {410, 2200},
                                         {380, 1030}, {40, 1180},  {40, 1210},  {40, 1240},  {40, 1270},  {40, 1300},
                                         {40, 1330},  {40, 1360},  {40, 1390},  {40, 1420}};
        auto colors = game_.engine().font_colors();
        for (int i = 0; i < 16; ++i) {
            std::string text;
            uint32_t rgb = 0xffffff;
            int width = i < 6 ? 120 : i == 6 ? 180 : 100;
            if (i < 3) text = game_.settings().key(Settings::KeyA + i);
            else if (i < 6) {
                auto& o = game_.settings().options;
                auto it = o.find(0x30000 + i - 3);
                text = "BUTTON" + std::to_string((it != o.end() ? it->second : i - 3) + 1);
            } else if (i == 6) text = game_.settings().font;
            else if (i - 7 < static_cast<int>(colors.size())) {
                int g = i - 7;
                auto ch = [&](int k) { return static_cast<uint32_t>(std::min(255, colour_value(g, k) * 16)); };
                text = colors[g].name;
                rgb = ch(0) << 16 | ch(1) << 8 | ch(2);
                if (rgb == 0) rgb = 1;
            }
            if (text.empty()) continue;
            double tx = x_ + place[i][0] + ((width - 7 * cp932_bytes(text)) >> 1);
            ao_text(list, text, pf_style(0x200, rgb, W), tx, y0 + place[i][1], op);
        }
    }

    // A control under the pointer: inside y 0x1e-0x217 (0x405cb0 / 0x425250); a slider's track
    // ± 6 / ± 12, a button its frame.
    const PfRow* control_at(double mx, double my) const {
        if (my < 0x1e || my >= 0x217) return nullptr;
        double y0 = 35 - scroll();
        for (const auto& r : kPfRows) {
            double rx = x_ + r.x, ry = y0 + r.y;
            if (r.type == 0xe) continue;
            if (r.type == 0xd) {
                if (mx >= rx - 6 && mx < rx + r.frame + 6 && my >= ry - 12 && my < ry + 12) return &r;
                continue;
            }
            int f = ani_frame(const_cast<Game&>(game_), "ConfigMenuButton.ani", 0, r.frame);
            double x0, y0f, x1, y1;
            if (f < 0 || !const_cast<Game&>(game_).spm_rect("ConfigMenuButton.ani", f, x0, y0f, x1, y1)) continue;
            if (mx >= rx + x0 && mx < rx + x1 && my >= ry + y0f && my < ry + y1) return &r;
        }
        return nullptr;
    }

    // Parfait's CSlider::drag (0x425330 -> 0x425380): ((width / range) / 2 + x - track_x) * range / width, clamped 0..range.
    void drag_to(const PfRow& r, double mx) {
        int range = range_of(r), w = std::max(1, r.frame);
        int v = std::clamp((w / range / 2 + static_cast<int>(mx - (x_ + r.x))) * range / w, 0, range);
        set_value(r, v);
    }

    void set_value(const PfRow& r, int v) {
        if (r.row >= 0x11c) {
            int g = (r.row - 0x11c) / 3, k = (r.row - 0x11c) % 3;
            game_.settings().sliders[200 + 4 * g + k] = v / 16.0;
        } else if (r.var != 0) {
            set_pf_var(game_, r.var, v);
        }
        game_.apply_settings();
    }

    // A click (0x414xxx, rows 0xab-0x136).
    void click(const PfRow& r, double mx) {
        if (r.type == 0xd) {
            drag_ = r.row;
            drag_row_ = &r;
            drag_to(r, mx);
            return;
        }
        if (r.row == 0x113 || r.row == 0x114) { // Parfait 0x4143c0:2436-2570: 0x113 left=prev (-1), 0x114 right=next (+1)
            game_.play_system_se(1);
            game_.cycle_font(r.row == 0x113 ? -1 : 1);
            game_.apply_settings();
            return;
        }
        if (r.row >= 0xed && r.row <= 0xf5) { // デフォルト: 0x407ce0 puts 0x460450's colour back
            game_.play_system_se(1);
            int g = r.row - 0xed;
            for (int k = 0; k < 3; ++k) game_.settings().sliders.erase(200 + 4 * g + k);
            game_.apply_settings();
            return;
        }
        if (r.row >= 0xf6 && r.row <= 0xfb) {
            game_.play_system_se(1);
            static const char* const prompts[6] = {
                "Ａボタンに割り当てるキーを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｂボタンに割り当てるキーを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｃボタンに割り当てるキーを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ａボタンに割り当てるボタンを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｂボタンに割り当てるボタンを押してください@n（右クリック、ＥＳＣキーでキャンセル）",
                "Ｃボタンに割り当てるボタンを押してください@n（右クリック、ＥＳＣキーでキャンセル）"};
            capture_ = r.row;
            box_text_ = prompts[r.row - 0xf6];
            return;
        }
        if (r.type == 0xb) { game_.play_system_se(1); return set_value(r, value_of(r) == 0); } // *var = *var == 0
        if (r.var == 0 || value_of(r) == r.value) return;
        // A system voice (0x10c-0x112) needs its global flag (value - 1, [0xe9aaf8 + value × 4], 0x414d84).
        if (r.type == 0xc && r.value > 0) {
            if (game_.engine().vm().read_global_flag(r.value - 1) == 0) {
                game_.info("クリアしないと使用できません", false, true);
                game_.play_system_se(3);
                return;
            }
        }
        set_value(r, r.value);
        game_.play_system_se(1);
        if (r.var == 0xa6b8 && game_.engine().bgm_row() >= 0) {
            // Parfait 0x4143c0:2359: switching Arrange/Classic BGM restarts active track in the new bank.
            game_.play_bgm_row(game_.engine().bgm_row());
        }
        if (r.type == 0xc && r.value > 0) game_.play_system_voice(0);
    }

    // Parfait.exe button table 0x46bd50 (+0x18, stride 0xa0) help strings for ConfigMenu rows 0xab..0x136.
    static std::string pf_config_help(int row) {
        static const char* const kFixed[0x42] = {
            "ゲーム画面をフルスクリーンで表示します", "ゲーム画面をウィンドウモードで表示します",
            "ＢＧＭをオリジナルバージョンで再生します", "ＢＧＭをアレンジバージョンで再生します",
            "TYPE1のマウスカーソルを使用します", "TYPE2のマウスカーソルを使用します", "システムのマウスカーソルを使用します",
            "クイックセーブ機能（画面右のバー）を使用します", "クイックセーブの機能（画面右のバー）を使用しないようにします",
            "画面左上に日付を表示します", "日付を表示しないようにします",
            "メニューやボタンなどの簡易ヘルプを表示します", "簡易ヘルプを表示しないようにします",
            "エラーなどの情報メッセージを画面左下に表示します", "情報メッセージを表示しないようにします",
            "ＢＧＭの再生時、曲名を画面右上に表示します", "曲名を表示しないようにします",
            "全ての文章をスキップ可能にします", "既読文のみスキップ可能にします",
            "句読点で少しウェイトがかかるようにします", "句読点でウェイトをかけないようにします",
            "フォントに影を付けます", "フォントに縁取りを付けます", "フォントを普通に表示します",
            "フォントにグラデーションをかけます", "フォントを普通に表示します",
            "フォントを太字にします", "フォントを通常の太さで表示します",
            "ビジュアルCGをフェードさせて表示します", "ビジュアルCGをフェードさせずに高速表示します",
            "立ちキャラをフェードさせて表示します", "立ちキャラをフェードさせずに高速表示します",
            "ウィンドウをフェードさせて表示します", "ウィンドウをフェードさせずに高速表示します",
            "メニューをフェードさせて表示します", "メニューをフェードさせずに高速表示します",
        };
        if (row >= 0xab && row <= 0xce) return kFixed[row - 0xab];
        if (row >= 0xcf && row <= 0xe0) {
            static const char* const kIn[6] = {"右クリック", "ホイールクリック", "Ｂボタン", "Ｃボタン", "ＣＴＲＬキー", "ＳＨＩＦＴキー"};
            static const char* const kFn[3] = {"の機能を［ウィンドウ閉じる］に割り当てます", "の機能を［オートモード］に割り当てます",
                                               "の機能を［スキップ］に割り当てます"};
            return std::string(kIn[(row - 0xcf) / 3]) + kFn[(row - 0xcf) % 3];
        }
        if (row >= 0xe1 && row <= 0xec) {
            static const char* const kCf[6] = {"セーブ", "ロード", "クイックセーブ", "クイックロード", "タイトルへ戻る", "ゲーム終了"};
            return std::string(kCf[(row - 0xe1) / 2]) + ((row - 0xe1) % 2 == 0 ? "時に確認ウィンドウを表示します" : "時に確認しないようにします");
        }
        static const char* const kCh[9] = {"仁", "由飛", "玲愛", "明日香", "かすり", "恵麻", "里伽子", "サブキャラ", "その他文章"};
        if (row >= 0xed && row <= 0xf5) return std::string(kCh[row - 0xed]) + "の文字色をデフォルトに戻します";
        if (row >= 0xf6 && row <= 0xfb) {
            static const char* const kKey[3] = {"Ａボタン", "Ｂボタン", "Ｃボタン"};
            return std::string(kKey[(row - 0xf6) % 3]) + (row < 0xf9 ? "に割り当てるキーを設定します" : "に割り当てるボタンを設定します");
        }
        if (row == 0x113 || row == 0x114) return "フォントタイプを変更します";
        if (row >= 0x115 && row <= 0x11b) {
            static const char* const kSl[7] = {"ＢＧＭの音量を変更します", "効果音の音量を変更します", "音声の音量を変更します",
                                               "システム音の音量を変更します", "システムボイスの音量を変更します",
                                               "メッセージの表示速度を変更します", "オートモードの待ち時間を変更します"};
            return kSl[row - 0x115];
        }
        if (row >= 0x11c && row <= 0x136) {
            static const char* const kRgb[3] = {"の文字色の赤色の輝度を変更します", "の文字色の緑色の輝度を変更します",
                                                "の文字色の青色の輝度を変更します"};
            return std::string(kCh[(row - 0x11c) / 3]) + kRgb[(row - 0x11c) % 3];
        }
        return {};
    }

    int total_ = 2460;
    int state_ = 1;
    double x_ = -0x30;
    mutable std::map<int, AoGlow> glows_;
    int drag_ = -1;
    const PfRow* drag_row_ = nullptr;
    int capture_ = -1, box_fade_ = 0;
    std::string box_text_;
    AoTitleBar title_;
    AoScrollBar scroll_bar_;
    AoTabBar tabs_;
    AoSystemBar sys_;
    std::unique_ptr<GameScreen> bar_;
    double bar_x_ = W;
    int64_t frame_ = -1;
};

// --- The backlog (CBackLogManager, vtable 0x480de4; init 0x402000, update 0x402260, close
// 0x401e60; a CBackLog per line, vtable 0x480404: init 0x401570, update 0x401790, draw 0x401820) ---
//
// The lines are made newest first from the screen's bottom up, each W - bw wide and max(its
// text's height + 0x16, its face's + 0x18) high. A line: BackLog.ani 0 at its top, the middle cut
// from a surface of animation 1 every its height from the screen's top, 2 at its bottom; under the
// pointer two white frames (System.dat +0x50c..+0x518 in, the inner at half) at a counter up 0x10
// a frame to 0x80; its face (Stand.dat's, at x +0x524, centred or at y +0x528) in a black frame;
// its voice icon (animation 3, stepping) at (+0x51c, its middle or +0x520) when it has a voice; its
// text (type 0x10 = group 2, +0x4bc wide) at x +0x52c, centred, in its character's colour or
// 0xffff00. Each fades in 0x20 a frame and out the same once the backlog closes. The scroll bar
// (0x4021b7) is CScrollBar over the lines' height, 600 shown, at the newest; the wheel and the
// save bar's arrows move it 80 px (0x412bb0 / 0x412ec0); a click on a line with a voice plays it.
//
// Parfait's (CBackLogManager vtable 0x460998: init 0x404c60, update 0x404e90, close 0x405050; a
// CBackLog per line, vtable 0x4603e0: init 0x404250, update 0x404490, draw 0x404520): each line
// 770 wide and its text's height + 0x16 high (0x7c at least with a face); BackLog.ani 0's frame 6
// tiled every 16 px from the screen's top fills it (its middle, and 8 px bands inside the top and
// bottom), frames 0 / 1 its top / bottom, 2-5 its corners; under the pointer the two white frames
// at a counter up 0x10 to 0x80; its face at (0x40, centred) in a black frame; its voice icon
// (animation 1, a frame a tick) at (0x20, its middle); its text (type 8, 0x280 wide) at x 0xb4,
// centred, in its colour ([0xe9a6f8 + i × 4]). The scroll bar runs over the lines' height + 600 with
// 600 shown, at the newest; the wheel moves it 0x50 (0x413eb0 / 0x414190); a hovered line plays SE 0;
// a click plays its voice (and SE 1) or SE 3.
class AozoraBacklogScreen : public GameScreen {
public:
    explicit AozoraBacklogScreen(Game& game) : GameScreen(game) {
        const AoSystem& s = ao_system(game);
        parfait_ = s.parfait;
        if (parfait_) text_x_ = 0xb4, text_w_ = 0x280, face_x_ = 0x40, voice_x_ = 0x20;
        if (auto d = game.engine().read_any("System.dat"); !parfait_ && d && d->size() >= 0x530) {
            text_w_ = le32(*d, 0x4bc);
            for (int k = 0; k < 4; ++k) inset_[k] = le32(*d, 0x50c + 4 * k);
            voice_x_ = le32(*d, 0x51c), voice_y_ = le32(*d, 0x520);
            face_x_ = le32(*d, 0x524), face_y_ = le32(*d, 0x528);
            text_x_ = le32(*d, 0x52c);
        }
        const auto& history = game.engine().scene().history;
        const GameProfile::Layout& l = game.layout();
        double y = H;
        for (size_t i = history.size(); i-- > 0;) {
            const auto& h = history[i];
            Line line;
            std::string prefix = h.speaker.empty() ? std::string() : l.name_open + h.speaker + l.name_close + "\n";
            line.text = prefix + h.text;
            line.voice = h.voice;
            line.colour = h.char_id >= 0 ? game.char_font_colour(h.char_id, 0xffff00) & 0xffffff : 0xffff00;
            if (parfait_) line.colour = game.char_font_colour(h.char_id >= 0 ? h.char_id : 11, 0xf0f0f0) & 0xffffff; // Parfait 0x404250:62 (11=その他)
            line.face = game.engine().face_of(h.face_row, h.face_file);
            if (line.face.valid()) game.engine().size_of(line.face, line.face_w, line.face_h);
            TextStyle st = text_style(s, line.colour);
            double bottom = 0;
            for (const auto& run : layout_text(utf8_to_utf32(line.text), {}, st)) bottom = std::max(bottom, run.y + run.h);
            line.text_h = bottom;
            if (parfait_) line.h = std::max(bottom + 0x16, line.face.valid() ? 124.0 : 0.0);
            else line.h = std::max(bottom + 0x16, line.face.valid() ? line.face_h + 24.0 : 0.0);
            y -= line.h;
            line.y = y;
            lines_.push_back(std::move(line));
        }
        total_ = static_cast<int>(H - y);
        scroll_bar_.total = std::max(1, total_);
        scroll_bar_.shown = std::min(static_cast<int>(H), scroll_bar_.total);
        if (parfait_) { // 0x404c60: 1200 - the top line's y, 600 shown, at 600 - that y
            scroll_bar_.parfait = true;
            scroll_bar_.total = total_ + static_cast<int>(H);
            scroll_bar_.shown = static_cast<int>(H);
        }
        pos_ = scroll_bar_.total - scroll_bar_.shown;
        auto* dock = new AozoraSaveScreen(game, true, true);
        dock->bar_scroll = [this](int d) { move(d); };
        bar_.reset(dock);
        bar_x_ = game.save_bar_left();
    }

    bool backdrop() const override { return true; }
    void begin_close() override {
        if (closing_) return;
        closing_ = true; // 0x401e60: the lines fade out, the scroll bar goes, 16 frames
        scroll_bar_.close();
        game_.hide_help();
        if (replayed_) {
            // Aozora CBackLogManager::Close (0x401e60:400) / Parfait (0x405050): fade out replayed voice (20f = 333ms).
            Json st = Json::object();
            st["Op"] = "stop";
            st["Channel"] = "voice";
            st["FadeMs"] = 333;
            game_.request(st);
            replayed_ = false;
        }
    }
    bool closed() const override { return closing_ && out_ >= 16 && scroll_bar_.gone(); }

    void draw(DrawList& list) override {
        tick();
        g_decoration = text_decoration(game_);
        const AoSystem& s = ao_system(game_);
        double off = scroll_bar_.total - scroll_bar_.shown - pos_;
        double tile_h = 20, top_h = 15, bottom_h = 15, w;
        double ax, ay;
        ani_size(game_, "BackLog.ani", 1, w, tile_h, ax, ay);
        ani_size(game_, "BackLog.ani", 0, w, top_h, ax, ay);
        ani_size(game_, "BackLog.ani", 2, w, bottom_h, ax, ay);
        double lw = W - s.bw;
        if (parfait_) {
            for (const Line& line : lines_) draw_parfait_line(list, line, line.y + off, lw);
            if (auto* dock = bar_.get()) dock->draw_docked(list, bar_x_, std::clamp((W - bar_x_) / s.bw, 0.0, 1.0));
            scroll_bar_.draw(game_, list, s, pos_, bar_x_);
            return;
        }
        for (const Line& line : lines_) {
            double y = line.y + off;
            if (y >= H || y + line.h < 0) continue; // 0x401820
            double a = std::min(256, line.fade) / 256.0;
            size_t first = list.items.size();
            for (double ty = std::floor((y + top_h) / tile_h) * tile_h; ty < y + line.h - bottom_h; ty += tile_h)
                draw_ani(game_, list, "BackLog.ani", 1, 0, 0, ty, a);
            clip_items(list, first, 0, y + top_h, lw, std::max(0.0, line.h - top_h - bottom_h));
            draw_ani(game_, list, "BackLog.ani", 0, 0, 0, y, a);
            draw_ani(game_, list, "BackLog.ani", 2, 0, 0, y + line.h - bottom_h, a);
            if (line.hover > 0 && !closing_) {
                // Aozora CBackLog::Show (0x401820:252-262): two white hover frames drawn with additive blit 0x100.
                frame(list, inset_[0] + 1, y + inset_[1] + 1, lw - inset_[2] - 1, y + line.h - inset_[3] - 1, 0xffffff,
                      line.hover / 2 / 256.0, 0x100);
                frame(list, inset_[0], y + inset_[1], lw - inset_[2], y + line.h - inset_[3], 0xffffff,
                      line.hover / 256.0, 0x100);
            }
            if (line.face.valid() && face_x_ >= 0) {
                double fx = face_x_ - line.face_w / 2, fy = face_y_ < 0 ? y + std::trunc((line.h - line.face_h) / 2) : y + face_y_;
                DrawItem& it = list.add(DrawKind::Sprite);
                it.texture = game_.texture({line.face.archive, line.face.file, false, {}, "", ""});
                it.sx = 0, it.sy = 0, it.sw = static_cast<float>(line.face_w), it.sh = static_cast<float>(line.face_h);
                it.x = static_cast<float>(fx), it.y = static_cast<float>(fy);
                it.w = it.sw, it.h = it.sh;
                it.opacity = static_cast<float>(a);
                frame(list, fx - 1, fy - 1, fx + line.face_w + 1, fy + line.face_h + 1, 0, a);
            }
            if (!line.voice.empty() && voice_x_ >= 0) {
                int step = static_cast<int>((frame_ - opened_) / 5 % 4);
                draw_ani(game_, list, "BackLog.ani", 3, step, voice_x_, voice_y_ < 0 ? y + std::trunc(line.h / 2) : y + voice_y_, a);
            }
            TextStyle st = ao_style(s, 0x10, line.colour, text_w_);
            ao_text(list, line.text, st, text_x_, y + std::trunc((line.h - line.text_h) / 2), a);
        }
        if (auto* dock = bar_.get()) dock->draw_docked(list, bar_x_, std::clamp((W - bar_x_) / s.bw, 0.0, 1.0));
        scroll_bar_.draw(game_, list, s, pos_, bar_x_);
    }

    void pointer(int type, double x, double y, int button) override {
        if (closing_) return;
        // The bar pages 480 px (0x4122a0 / 0x4123c0, state 0x1000000).
        if (scroll_bar_input(game_, scroll_bar_, type, x, y, button, pos_, 0x1e0, 0x1e0, [this](int v) {
                pos_ = std::clamp(v, 0, scroll_bar_.total - scroll_bar_.shown);
            }))
            return;
        bool on_bar = static_cast<AozoraSaveScreen*>(bar_.get())->bar_pointer(type, x, y, button);
        const AoSystem& s = ao_system(game_);
        double off = scroll_bar_.total - scroll_bar_.shown - pos_;
        int hit = -1;
        if (!on_bar && x < W - s.bw)
            for (size_t i = 0; i < lines_.size(); ++i) // CBackLog's hit (0x4014a0): its rectangle
                if (y >= lines_[i].y + off && y < lines_[i].y + off + lines_[i].h) hit = static_cast<int>(i);
        if (hit >= 0 && !lines_[hit].hovered) game_.play_system_se(0); // Aozora 0x402260 / Parfait 0x404e90
        for (size_t i = 0; i < lines_.size(); ++i) lines_[i].hovered = static_cast<int>(i) == hit;
        selected_ = hit;
        if (type != 1 || on_bar) return;
        if (button == 1) return close();
        if (button == 0 && hit >= 0) play_line(hit);
    }

    bool key(const std::string& name) override {
        if (closing_) return false;
        if (name == "Escape" || name == "Back" || name == "Backspace" || name == game_.settings().key(Settings::KeyB)) {
            close();
            return true;
        }
        if (lines_.empty()) return false;
        int n = static_cast<int>(lines_.size());
        auto select = [&](int idx) {
            for (int i = 0; i < n; ++i) lines_[i].hovered = (i == idx);
            selected_ = idx;
            // CBackLog_Sub_00405110: recentre the selected entry in the 600 px viewport.
            double off = H / 2.0 - (lines_[idx].y + lines_[idx].h / 2.0);
            pos_ = std::clamp(static_cast<int>(std::lround(scroll_bar_.total - scroll_bar_.shown - off)), 0,
                              scroll_bar_.total - scroll_bar_.shown);
            game_.play_system_se(0); // Aozora 0x401f30:463 / Parfait 0x405110
        };
        if (name == "Up") {
            int next = selected_ < 0 ? 0 : (selected_ + 1 == n ? 0 : selected_ + 1);
            select(next);
            return true;
        }
        if (name == "Down") {
            int next = selected_ < 0 ? 0 : (selected_ - 1 < 0 ? n - 1 : selected_ - 1);
            select(next);
            return true;
        }
        if (name == "Left" || name == "PageUp") {
            select(std::min(n - 1, std::max(0, selected_) + 4));
            return true;
        }
        if (name == "Right" || name == "PageDown") {
            select(std::max(0, (selected_ < 0 ? 0 : selected_) - 4));
            return true;
        }
        if (name == "Return" || name == "Enter" || name == "Space" || name == game_.settings().key(Settings::KeyA)) {
            if (selected_ >= 0 && selected_ < n) play_line(selected_);
            return true;
        }
        return false;
    }

    void wheel(double dy) override {
        if (!closing_) move(dy > 0 ? -1 : 1);
    }

private:
    struct Line {
        std::string text, voice;
        uint32_t colour = 0xffff00;
        AssetRef face;
        int face_w = 0, face_h = 0;
        double y = 0, h = 0, text_h = 0;
        int fade = 0, hover = 0;
        bool hovered = false;
    };

    void play_line(int hit) { // 0x40236c (Aozora) / 0x404e90 (Parfait): voice + SE 1, or SE 3
        if (lines_[hit].voice.empty()) {
            game_.play_system_se(3);
        } else {
            game_.play_voice(lines_[hit].voice);
            replayed_ = true;
            game_.play_system_se(1);
        }
    }

    void move(int d) { pos_ = std::clamp(pos_ + 0x50 * d, 0, scroll_bar_.total - scroll_bar_.shown); }

    TextStyle text_style(const AoSystem& s, uint32_t rgb) const {
        return parfait_ ? pf_style(8, rgb, text_w_) : ao_style(s, 0x10, rgb, text_w_);
    }

    // Parfait's line (0x404520): drawn plain once in, at its fade while it comes or goes.
    void draw_parfait_line(DrawList& list, const Line& line, double y, double w) {
        if (y >= H || y + line.h < 0) return;
        double a = std::min(256, line.fade) / 256.0, h = line.h;
        auto band = [&](double l, double t, double r, double b) {
            if (b <= t) return;
            size_t first = list.items.size();
            for (double ty = std::floor(t / 16) * 16; ty < b; ty += 16) draw_ani(game_, list, "BackLog.ani", 0, 6, 0, ty, a);
            clip_items(list, first, l, t, r - l, b - t);
        };
        band(8, y + 8, w - 8, y + 16);
        band(8, y + h - 16, w - 8, y + h - 8);
        band(0, y + 16, w, y + h - 16);
        draw_ani(game_, list, "BackLog.ani", 0, 0, 0, y, a);
        draw_ani(game_, list, "BackLog.ani", 0, 1, 0, y + h - 8, a);
        draw_ani(game_, list, "BackLog.ani", 0, 2, 0, y + 8, a);
        draw_ani(game_, list, "BackLog.ani", 0, 3, w - 8, y + 8, a);
        draw_ani(game_, list, "BackLog.ani", 0, 4, 0, y + h - 16, a);
        draw_ani(game_, list, "BackLog.ani", 0, 5, w - 8, y + h - 16, a);
        if (line.hover > 0 && line.fade >= 0x100 && !closing_) {
            frame(list, 7, y + 7, w - 7, y + h - 7, 0xffffff, line.hover / 2 / 256.0);
            frame(list, 8, y + 8, w - 8, y + h - 8, 0xffffff, line.hover / 256.0);
        }
        if (line.face.valid()) {
            double fx = face_x_, fy = y + std::trunc((h - line.face_h) / 2);
            DrawItem& it = list.add(DrawKind::Sprite);
            it.texture = game_.texture({line.face.archive, line.face.file, false, {}, "", ""});
            it.sx = 0, it.sy = 0, it.sw = static_cast<float>(line.face_w), it.sh = static_cast<float>(line.face_h);
            it.x = static_cast<float>(fx), it.y = static_cast<float>(fy);
            it.w = it.sw, it.h = it.sh;
            it.opacity = static_cast<float>(a);
            frame(list, 0x3f, fy - 1, 0xa5, fy + 0x65, 0, a);
        }
        if (!line.voice.empty()) {
            const SpmAnimation* an = game_.engine().spm_animation("BackLog.ani", 1);
            int n = an ? std::max<int>(1, static_cast<int>(an->steps.size())) : 1;
            draw_ani(game_, list, "BackLog.ani", 1, static_cast<int>((frame_ - opened_) % n), voice_x_, y + std::trunc(h / 2), a);
        }
        ao_text(list, line.text, pf_style(8, line.colour, text_w_), text_x_, y + std::trunc((h - line.text_h) / 2), a);
    }

    // A rectangle's outline (the exe's 0x5c draw: CBackLog's pointer frames and its face's frame).
    void frame(DrawList& list, double l, double t, double r, double b, uint32_t rgb, double a, int32_t blit = 0) {
        uint32_t c = (static_cast<uint32_t>(std::clamp(a, 0.0, 1.0) * 255) << 24) | rgb;
        auto edge = [&](double x, double y, double w, double h) {
            game_.fill(list, x, y, w, h, c);
            if (blit != 0) list.items.back().aux = blit;
        };
        edge(l, t, r - l, 1);
        edge(l, b - 1, r - l, 1);
        edge(l, t + 1, 1, b - t - 2);
        edge(r - 1, t + 1, 1, b - t - 2);
    }

    void tick() {
        int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = opened_ = frame;
        for (int n = 0; frame_ < frame && n < 120; ++n) ++frame_, step();
        frame_ = frame;
    }
    void step() {
        const AoSystem& s = ao_system(game_);
        for (Line& line : lines_) {
            line.fade = closing_ ? std::max(0, line.fade - 0x20) : std::min(0x100, line.fade + 0x20);
            line.hover = std::clamp(line.hover + (line.hovered && !closing_ ? 0x10 : -0x10), 0, 0x80);
        }
        if (closing_) ++out_;
        scroll_bar_.step();
        double to = closing_ ? W : W - s.bw;
        bar_x_ = bar_x_ < to ? std::min(to, bar_x_ + 5) : std::max(to, bar_x_ - 5);
    }

    std::vector<Line> lines_;
    bool parfait_ = false;
    int text_w_ = 616, inset_[4] = {6, 6, 6, 6}, voice_x_ = 20, voice_y_ = -1, face_x_ = 88, face_y_ = -1, text_x_ = 144;
    int total_ = 0, pos_ = 0, out_ = 0, selected_ = -1;
    bool closing_ = false, replayed_ = false;
    AoScrollBar scroll_bar_;
    std::unique_ptr<GameScreen> bar_;
    double bar_x_ = W;
    int64_t frame_ = -1, opened_ = 0;
};

// --- The extras (CExtraMode, vtable 0x4820bc; init 0x40b930, update 0x40d630, close 0x40bb00,
// page 0x40cf10) ---
//
// Modes ([0x4a79c0]): 0 CG (0x2000000) and 2 回想 (0x8000000): 20 CCGThumbnails (vtable 0x48098c)
// at (12 + 152 (i % 5), 64 + 116 (i / 5)), a CScrollBar of the rows, 4 shown; 1 music (0x4000000):
// 24 CBGMThumbnails (0x480a4c) and 3 event (0x10000000): 24 CEventThumbnails (0x480aac) at (20 +
// 380 (i % 2), 60 + 40 (i / 2)), 12 rows shown; CTitleBar 3 / 4 / 5 / 6. CExtraModeBar
// (ExtraModeBar.png at System.dat +0x53c, y -bw → 0; rows 45-48) and CSoundBar (SoundBar.png at
// +0x540, y H → H - bw; rows 40-44) show from the start (0x40d630 state 0).
std::unique_ptr<GameScreen> make_dock_for(Game& game, std::function<void(int)> scroll) {
    auto* dock = new AozoraSaveScreen(game, true, true);
    dock->bar_scroll = std::move(scroll);
    return std::unique_ptr<GameScreen>(dock);
}

int g_extras_page[4] = {0, 0, 0, 0}; // [0xa868e8] / [0xa868ec] / [0xa868f0] / [0xa868f4]

class AozoraExtrasScreen : public GameScreen {
public:
    AozoraExtrasScreen(Game& game, int mode, std::function<void(int, int)> play)
        : GameScreen(game), play_(std::move(play)) {
        const AoSystem& s = ao_system(game);
        parfait_ = s.parfait;
        Engine& e = game.engine();
        cg_ = e.int_table("CGMode.dat");
        for (const auto& r : e.int_table("MusicMode.dat")) music_.push_back(r.empty() ? -1 : r[0]);
        if (parfait_ && music_.empty()) {
            // Parfait (0x40f640 / 0x410530): 35 tracks in ExtraModeBGMName.ani matching BGMInfo.dat rows.
            const SpmFile* ani = e.load_spm("ExtraModeBGMName.ani");
            int bgm_n = e.bgm_table() ? e.bgm_table()->count() : 0;
            int n = ani ? std::min(static_cast<int>(ani->frames.size()), bgm_n) : bgm_n;
            for (int i = 0; i < n; ++i) music_.push_back(i);
        }
        replay_ = e.int_table("ReplayMode.dat");
        if (!parfait_) {
            for (const auto& r : e.int_table("EventMode.dat")) event_.push_back(r.empty() ? -1 : r[0]);
            if (e.vm().read_global_flag(8) == 0 && event_.size() >= 5) event_.resize(event_.size() - 5); // 0x40cd60 (respects unlock_flags)
        }
        mode_bar_y_ = parfait_ ? -22.0 : -s.bw; // Parfait 0x40e1d9: y = -0x16 -> +2 by +4/frame
        mode_bar_x_ = parfait_ ? 0.0 : s.extra_bar_x, sound_bar_x_ = s.sound_bar_x;
        if (parfait_) {
            for (auto& gl : mode_glow_) gl.parfait();
            for (auto& gl : sound_glow_) gl.parfait();
        }
        for (int k = 0; k < 2; ++k) { // the plates' size: the list items' hit area
            int w = 0, h = 0;
            const char* fn = parfait_ ? (k == 0 ? "ExtraModeBGMThumbnail.bmp" : "")
                                      : (k == 0 ? "ExtraModeBGMThumbnail.png" : "ExtraModeEventThumbnail.png");
            AssetRef ref = fn[0] ? e.find(fn, {"System"}) : AssetRef{};
            if (ref.valid() && e.size_of(ref, w, h)) plate_[k][0] = w, plate_[k][1] = h;
        }
        bar_ = make_dock_for(game, [this](int d) { scroll(d); });
        bar_x_ = game.save_bar_left();
        set_mode(std::clamp(mode, 0, parfait_ ? 2 : 3));
    }

    bool backdrop() const override { return false; }
    void begin_close() override {
        if (closing_) return;
        closing_ = true; // 0x40bb00: the items fade out, the bars go, BGM fades out 50f (833 ms)
        for (auto& it : items_) it.closing = true;
        title_.close();
        scroll_bar_.close();
        game_.hide_help();
        game_.stop_bgm(833);
        current_ = -1;
    }
    bool closed() const override {
        const AoSystem& s = ao_system(game_);
        for (const auto& it : items_)
            if (it.fade > 0) return false;
        double mode_hidden = parfait_ ? -22.0 : -s.bw;
        return closing_ && title_.gone() && scroll_bar_.gone() && mode_bar_y_ <= mode_hidden && sound_bar_y_ >= H;
    }

    void draw(DrawList& list) override {
        tick();
        g_decoration = text_decoration(game_);
        const AoSystem& s = ao_system(game_);
        if (viewer_ >= 0) return draw_viewer(list);
        if (parfait_) game_.draw_asset(list, "VISUAL_EXTRAMODE.bmp", "", 0, 0, 1.0); // 0x40e263: Visual row 0x16b
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) draw_item(list, s, i);
        if (auto* dock = bar_.get()) dock->draw_docked(list, bar_x_, std::clamp((W - bar_x_) / s.bw, 0.0, 1.0));
        scroll_bar_.draw(game_, list, s, page(), bar_x_);
        title_.draw(game_, list);
        if (parfait_) { // 0x40e310..0x40e3d5: ExtraModeButton.ani frames 0-2 at x 426 / 538 / 650, y -22 -> +2
            int ma = static_cast<int>((mode_bar_y_ + 22.0) * 256 / 24.0);
            if (mode_bar_y_ > -22.0) {
                double op = std::clamp(ma, 0, 256) / 256.0;
                static const double bx[3] = {426, 538, 650};
                for (int k = 0; k < 3; ++k) draw_ani(game_, list, "ExtraModeButton.ani", 0, k, bx[k], mode_bar_y_, op);
                for (int k = 0; k < 3; ++k) ao_button(game_, list, s, 45 + k, 0, mode_bar_y_, ma, true, mode_glow_[k]);
            }
            int sa = static_cast<int>(((H - sound_bar_y_ - s.bw) * 256) / s.bw + 256);
            if (sound_bar_y_ < H) { // CSoundBar (0x403c20): SoundBar.bmp + -msk.fil at x 0x208
                game_.draw_asset(list, "SoundBar.bmp", "SoundBar-msk.fil", sound_bar_x_, sound_bar_y_, std::clamp(sa, 0, 256) / 256.0);
                for (int k = 0; k < 5; ++k) ao_button(game_, list, s, 40 + k, sound_bar_x_, sound_bar_y_, sa, true, sound_glow_[k]);
            }
            draw_viewer_exit_fade(list);
            return;
        }
        int ma = static_cast<int>((mode_bar_y_ + s.bw) * 256 / s.bw);
        if (mode_bar_y_ > -s.bw) {
            game_.draw_asset(list, "ExtraModeBar.png", "", mode_bar_x_, mode_bar_y_, std::clamp(ma, 0, 256) / 256.0);
            for (int k = 0; k < 4; ++k) ao_button(game_, list, s, 45 + k, mode_bar_x_, mode_bar_y_, ma, true, mode_glow_[k]);
        }
        int sa = static_cast<int>(((H - sound_bar_y_ - s.bw) * 256) / s.bw + 256);
        if (sound_bar_y_ < H) {
            game_.draw_asset(list, "SoundBar.png", "", sound_bar_x_, sound_bar_y_, std::clamp(sa, 0, 256) / 256.0);
            for (int k = 0; k < 5; ++k) ao_button(game_, list, s, 40 + k, sound_bar_x_, sound_bar_y_, sa, true, sound_glow_[k]);
        }
        draw_event_panels(list, s);
        draw_viewer_exit_fade(list);
    }

    void pointer(int type, double x, double y, int button) override {
        if (closing_) return;
        mx_ = x, my_ = y;
        if (viewer_ >= 0) return viewer_pointer(type, button);
        const AoSystem& s = ao_system(game_);
        // The bar pages its shown rows (0x4122a0 / 0x4123c0, states 0x1e000000).
        if (scroll_bar_input(game_, scroll_bar_, type, x, y, button, page(), scroll_bar_.shown, scroll_bar_.shown,
                             [this](int v) { scroll(v - page()); }))
            return;
        bool on_bar = static_cast<AozoraSaveScreen*>(bar_.get())->bar_pointer(type, x, y, button);
        int mode_count = parfait_ ? 3 : 4;
        int mode_row = -1, sound_row = -1;
        for (int k = 0; k < mode_count && !on_bar; ++k)
            if (ao_button_hit(game_, s, 45 + k, mode_bar_x_, mode_bar_y_, x, y)) mode_row = 45 + k;
        for (int k = 0; k < 5 && !on_bar; ++k)
            if (ao_button_hit(game_, s, 40 + k, sound_bar_x_, sound_bar_y_, x, y)) sound_row = 40 + k;
        hover_glows(game_, mode_glow_, 45, mode_count, mode_row);
        hover_glows(game_, sound_glow_, 40, 5, sound_row);
        int hit = (on_bar || mode_row >= 0 || sound_row >= 0) ? -1 : item_at(x, y);
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            bool on = i == hit && items_[i].valid;
            if (on && !items_[i].glow.hovered) game_.play_system_se(0);
            items_[i].glow.hover(on);
        }
        if (hit >= 0 && items_[hit].valid) selected_ = hit;
        event_panel_follow(hit);
        if (type == 0) {
            int row = mode_row >= 0 ? mode_row : sound_row;
            if (row >= 0) {
                const AoButton& hb = s.row(row);
                if (!parfait_) {
                    if (mode_row >= 0) game_.show_help(hb.help, mode_bar_x_ + hb.x + 40.0, 40.0, true);
                    else game_.show_help(hb.help, sound_bar_x_ + hb.x + 20.0, 552.0, true);
                } else {
                    game_.show_help(hb.help, x, y);
                }
            } else if (!on_bar) {
                game_.hide_help();
            }
        }
        if (type != 1 || on_bar) return;
        if (button == 1) { // 0x40d630 state 2: closes, SE 2
            game_.play_system_se(2);
            return close();
        }
        if (button != 0) return;
        if (mode_row >= 0) { // rows 45-48 (0x4142c9): another mode builds its page
            static const int modes[4] = {0, 1, 2, 3};
            if (modes[mode_row - 45] != mode_) {
                game_.play_system_se(1);
                set_mode(modes[mode_row - 45]);
            }
            return;
        }
        if (sound_row >= 0) {
            if (sound_row != 44) game_.play_system_se(1);
            return sound(sound_row);
        }
        if (hit >= 0 && items_[hit].valid) click(items_[hit]);
    }

    void wheel(double dy) override {
        if (closing_ || viewer_ >= 0) return;
        scroll(dy > 0 ? -1 : 1); // 0x412bb0 / 0x412ec0: a row
    }

    // Keyboard / pad navigation (Aozora 0x40d630 / Parfait 0x40e2b0): arrows move selection across
    // the 5x4 grid or 2x12 list (auto-scrolling), A/Enter opens/plays, B/Escape closes.
    bool key(const std::string& name) override {
        if (closing_) return false;
        bool back = name == "Escape" || name == "Back" || name == "Backspace" || name == game_.settings().key(Settings::KeyB);
        bool ok = name == "Return" || name == "Enter" || name == "Space" || name == game_.settings().key(Settings::KeyA);
        if (viewer_ >= 0) {
            if (back) { viewer_pointer(1, 1); return true; }
            if (ok) { viewer_pointer(1, 0); return true; }
            bool can_pan_x = view_w_ > static_cast<int>(W);
            bool can_pan_y = view_h_ > static_cast<int>(H);
            if (can_pan_x && (name == "Left" || name == "Right")) {
                pan_x_ = std::clamp(pan_x_ + (name == "Right" ? 24 : -24), 0, view_w_ - static_cast<int>(W));
                return true;
            }
            if (can_pan_y && (name == "Up" || name == "Down")) {
                pan_y_ = std::clamp(pan_y_ + (name == "Down" ? 24 : -24), 0, view_h_ - static_cast<int>(H));
                return true;
            }
            return true;
        }
        if (back) {
            game_.play_system_se(2);
            close();
            return true;
        }
        if (ok) {
            if (selected_ >= 0 && selected_ < static_cast<int>(items_.size()) && items_[selected_].valid) click(items_[selected_]);
            return true;
        }
        int c = cols(), r = rows(), total = count();
        if (total <= 0) return false;
        int cur = selected_ >= 0 ? page() * c + selected_ : page() * c;
        int next = cur;
        if (name == "Left") next = (cur % c > 0) ? cur - 1 : cur;
        else if (name == "Right") next = (cur % c + 1 < c && cur + 1 < total) ? cur + 1 : cur;
        else if (name == "Up") next = std::max(0, cur - c);
        else if (name == "Down") next = std::min(total - 1, cur + c);
        else if (name == "PageUp") next = std::max(0, cur - c * r);
        else if (name == "PageDown") next = std::min(total - 1, cur + c * r);
        else return false;
        int target_row = next / c;
        if (target_row < page()) scroll(target_row - page());
        else if (target_row >= page() + r) scroll(target_row - (page() + r - 1));
        int local = next - page() * c;
        if (local >= 0 && local < static_cast<int>(items_.size()) && items_[local].valid) {
            if (local != selected_) game_.play_system_se(0);
            selected_ = local;
            for (int i = 0; i < static_cast<int>(items_.size()); ++i) items_[i].glow.hover(i == selected_);
            event_panel_follow(selected_);
        }
        return true;
    }

private:
    struct Item {
        int entry = -1;
        bool valid = false, seen = false, closing = false;
        std::vector<int> pictures; // CG / 回想: the thumbnails it cycles through (+0xb4)
        int bgm = -1, event = -1, icon = -1;
        int fade = 0;  // +0x4c: 0x20 a frame to 0x100, back when closing
        int shown = 0, tick = 0; // +0xf4 / +0xf8: the picture shown, its 64-frame counter
        AoGlow glow;
    };

    bool grid() const { return mode_ == 0 || mode_ == 2; }
    int cols() const { return grid() ? 5 : 2; }
    int rows() const { return grid() ? 4 : 12; }
    int count() const {
        switch (mode_) {
        case 0: return static_cast<int>(cg_.size());
        case 1: return static_cast<int>(music_.size());
        case 2: return static_cast<int>(replay_.size());
        default: return static_cast<int>(event_.size());
        }
    }
    int& page() { return g_extras_page[mode_]; }
    int page() const { return g_extras_page[mode_]; }
    int total_rows() const { return std::max(1, (count() + cols() - 1) / cols()); }

    void set_mode(int mode) {
        mode_ = mode;
        static const int titles[4] = {3, 4, 5, 6};
        title_ = AoTitleBar{};
        if (parfait_) title_.anim = 0, title_.frame = titles[mode];
        else title_.anim = titles[mode];
        scroll_bar_ = AoScrollBar{};
        scroll_bar_.parfait = parfait_;
        scroll_bar_.total = total_rows();
        scroll_bar_.shown = std::min(rows(), scroll_bar_.total);
        page() = std::clamp(page(), 0, scroll_bar_.total - scroll_bar_.shown);
        items_.assign(cols() * rows(), Item{});
        if (parfait_) {
            if (mode_ == 1) { // Parfait CBGMThumbnail (0x410530): on_max 0x80, step 0x10, pulse 0 <-> 0x40
                for (auto& it : items_) { it.glow.on_max = 0x80; it.glow.top = 0x40; it.glow.on_step = 0x10; }
            } else {
                for (auto& it : items_) it.glow.top = 0x80; // 0x40fed0: +0x20 to 0xc0, pulse 0 <-> 0x80
            }
            if (mode_ >= 0 && mode_ <= 2) game_.play_system_voice(4 + mode_); // Parfait.exe 0x414c8d/4cbc/4ceb
        }
        fill();
    }

    // The items of the page (0x40c3e0 / 0x40c960 / 0x40cd60), kept on scrolling (no new fade).
    void fill() {
        Engine& e = game_.engine();
        for (auto& p : panels_) // a new page drops the panel; the pointer makes it again
            if (!p.closing) p.closing = true, p.c = 21, p.step = 6;
        panel_item_ = -1;
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            Item& it = items_[i];
            int fade = it.fade;
            AoGlow glow = it.glow;
            it = Item{};
            it.fade = fade, it.glow = glow;
            it.entry = page() * cols() + i;
            it.tick = static_cast<int>(items_.size()) - i;
            if (it.entry >= count()) continue;
            it.valid = true;
            switch (mode_) {
            case 0: // the CG's pictures seen (Visual rows in list 0x162)
                for (int v : cg_[it.entry])
                    if (v >= 0 && e.global_list(0x162, v)) it.pictures.push_back(v);
                it.seen = !it.pictures.empty();
                break;
            case 1:
                it.bgm = music_[it.entry];
                it.seen = it.bgm >= 0 && e.global_list(0x164, it.bgm) != 0;
                break;
            case 2: // a scene seen (list 0x166): all of its pictures
                if (e.global_list(0x166, it.entry))
                    for (int v : replay_[it.entry]) if (v >= 0) it.pictures.push_back(v);
                it.seen = !it.pictures.empty();
                break;
            default:
                it.event = event_[it.entry];
                it.seen = it.event >= 0 && e.global_list(0x168, it.event) == 1;
                it.icon = e.event_character(it.event);
                break;
            }
        }
    }

    void scroll(int d) {
        int before = page();
        page() = std::clamp(page() + d, 0, scroll_bar_.total - scroll_bar_.shown);
        if (page() != before) fill();
    }

    double item_x(int i) const { return grid() ? 12 + 152 * (i % 5) : 20 + 380 * (i % 2); }
    double item_y(int i) const { return grid() ? 64 + 116 * (i / 5) : 60 + 40 * (i / 2); }

    int item_at(double x, double y) const {
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            double w = grid() ? 144 : plate_[mode_ == 3][0], h = grid() ? 108 : plate_[mode_ == 3][1];
            if (x >= item_x(i) && x < item_x(i) + w && y >= item_y(i) && y < item_y(i) + h) return i;
        }
        return -1;
    }

    void draw_thumbnail(DrawList& list, int v, double x, double y, double a, int32_t blit = 0, uint32_t colour = 0) {
        Json t = game_.engine().visual_thumbnail(v);
        if (t.is_null()) return;
        TextureKey key{t["Archive"].as_string(), t["File"].as_string(), false, {}};
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = game_.texture(key);
        int w = 144, h = 108;
        AssetRef ref{t["Archive"].as_string(), t["File"].as_string()};
        game_.engine().size_of(ref, w, h);
        item.sx = 0, item.sy = 0, item.sw = static_cast<float>(w), item.sh = static_cast<float>(h);
        item.x = static_cast<float>(x), item.y = static_cast<float>(y), item.w = 144.0f, item.h = 108.0f;
        item.opacity = static_cast<float>(a);
        item.aux = blit;
        item.color = colour;
    }

    void outline(DrawList& list, double l, double t, double r, double b, uint32_t rgb, double a) {
        uint32_t c = (static_cast<uint32_t>(std::clamp(a, 0.0, 1.0) * 255) << 24) | rgb;
        game_.fill(list, l, t, r - l, 1, c);
        game_.fill(list, l, b - 1, r - l, 1, c);
        game_.fill(list, l, t + 1, 1, b - t - 2, c);
        game_.fill(list, r - 1, t + 1, 1, b - t - 2, c);
    }

    // CCGThumbnail draw (0x40c230): a white frame 1 px out and a black one 2 px out (rectangle
    // outlines), the picture shown (every 64 frames the next seen one) or ExtraModeCGThumbnail.png,
    // plain then added in the glow colour once in. CBGMThumbnail (0x40c850) / CEventThumbnail
    // (0x40cbf0): their plate, the event's icon (ExtraModeEventIcon.ani, its character - 1) at
    // (+0x28, +0x21), the name (ExtraModeBGMName.ani by Bgm.dat row / ExtraModeEventName.ani by
    // Event.dat row) at the plate's middle, then the plate again in the glow colour.
    void draw_item(DrawList& list, const AoSystem& s, int i) {
        const Item& it = items_[i];
        if (!it.valid || it.fade <= 0) return;
        double x = item_x(i), y = item_y(i);
        bool in = it.fade >= 256 && !it.closing;
        double a = in ? 1.0 : it.fade / 256.0;
        uint32_t glow = glow_of(s, it.glow.value());
        if (parfait_) {
            if (grid()) { // Parfait CCGThumbnail (0x40ffd0): white/black outlines, 50% unseen ExtraModeCGThumbnail.bmp, cyan additive hover
                outline(list, x - 1, y - 1, x + 0x91, y + 0x6d, 0xffffff, a);
                outline(list, x - 2, y - 2, x + 0x92, y + 0x6e, 0, a);
                if (!it.pictures.empty()) {
                    int v = it.pictures[it.shown % it.pictures.size()];
                    draw_thumbnail(list, v, x, y, a);
                } else {
                    game_.draw_asset(list, "ExtraModeCGThumbnail.bmp", "", x, y, a * 0.5);
                }
                if (in && it.glow.hovered && it.glow.value() > 0) {
                    uint32_t ca = static_cast<uint32_t>(std::clamp(it.glow.value(), 0, 255)) << 24 | 0x00ffffu;
                    DrawItem& r = list.add(DrawKind::Fill);
                    r.x = static_cast<float>(x), r.y = static_cast<float>(y), r.w = 0x90, r.h = 0x6c;
                    r.color = ca, r.aux = 0x100;
                }
                return;
            }
            // Parfait CBGMThumbnail (0x410530): ExtraModeBGMThumbnail.bmp + -msk.fil (hovered: white fade blit 0x20),
            // ExtraModeBGMName.ani frame (entry) at (+w/2+1,+h/2+2) shadow 0x200 then (+w/2,+h/2+1) add 0x100.
            if (in && it.glow.hovered && it.glow.value() > 0)
                game_.draw_asset(list, "ExtraModeBGMThumbnail.bmp", "ExtraModeBGMThumbnail-msk.fil", x, y, it.glow.value() / 256.0, 0x20);
            else
                game_.draw_asset(list, "ExtraModeBGMThumbnail.bmp", "ExtraModeBGMThumbnail-msk.fil", x, y, a);
            if (it.seen) {
                double cx = x + plate_[0][0] / 2, cy = y + plate_[0][1] / 2;
                draw_ani(game_, list, "ExtraModeBGMName.ani", 0, it.entry, cx + 1, cy + 2, a, 0x200);
                draw_ani(game_, list, "ExtraModeBGMName.ani", 0, it.entry, cx, cy + 1, a, 0x100);
            }
            return;
        }
        if (grid()) {
            outline(list, x - 1, y - 1, x + 0x91, y + 0x6d, 0xffffff, a);
            outline(list, x - 2, y - 2, x + 0x92, y + 0x6e, 0, a);
            if (!it.pictures.empty()) {
                int v = it.pictures[it.shown % it.pictures.size()];
                draw_thumbnail(list, v, x, y, a);
                if (in) draw_thumbnail(list, v, x, y, 1, 0x2000, glow);
            } else {
                game_.draw_asset(list, "ExtraModeCGThumbnail.png", "", x, y, a);
                if (in) game_.draw_asset(list, "ExtraModeCGThumbnail.png", "", x, y, 1, 0x2000, glow);
            }
            return;
        }
        const char* plate = mode_ == 1 ? "ExtraModeBGMThumbnail.png" : "ExtraModeEventThumbnail.png";
        game_.draw_asset(list, plate, "", x, y, a);
        if (it.seen) {
            if (mode_ == 3 && it.icon > 0) draw_ani(game_, list, "ExtraModeEventIcon.ani", it.icon - 1, 0, x + 0x28, y + 0x21, a);
            const char* name = mode_ == 1 ? "ExtraModeBGMName.ani" : "ExtraModeEventName.ani";
            draw_ani(game_, list, name, mode_ == 1 ? it.bgm : it.event, 0, x + plate_[mode_ == 3][0] / 2, y + plate_[mode_ == 3][1] / 2, a);
        }
        if (in) game_.draw_asset(list, plate, "", x, y, 1, 0x2000, glow);
    }

    // A left click (0x40d630 state 2): a CG with pictures seen opens them one at a time; a track
    // heard plays (SE 1); a 回想 or event seen is picked and the extras close; otherwise the info
    // line and SE 3.
    void click(Item& it) {
        static const char* const unseen[4] = {"一度も見たことがないＣＧです", "一度も聞いたことがない曲です",
                                              "一度も見たことがないシーンです", "一度も見たことがないシーンです"};
        if (!it.seen) {
            game_.info(unseen[mode_], false, false);
            game_.play_system_se(3);
            return;
        }
        game_.play_system_se(1);
        if (mode_ == 0) {
            viewer_pictures_ = it.pictures;
            viewer_ = 0;
            viewer_prev_ = -1;
            viewer_fade_ = 0;
            pan_x_ = pan_y_ = prev_pan_x_ = prev_pan_y_ = vx_ = vy_ = 0;
            return;
        }
        if (mode_ == 1) {
            current_ = it.entry; // Aozora 0x40d8d9 / Parfait 0x40f640: record active track for Play/Prev/Next
            game_.play_bgm_row(it.bgm);
            return;
        }
        if (play_) play_(mode_, it.entry);
        close();
    }

    // CSoundBar's rows 40-44: the previous track, play, the next, stop, back (closes the extras).
    void sound(int row) {
        if (row == 44) {
            game_.play_system_se(2);
            return close();
        }
        if (row == 43) return game_.stop_bgm();
        int n = static_cast<int>(music_.size());
        if (n == 0) return;
        if (row == 41) {
            if (current_ >= 0 && current_ < n && music_[current_] >= 0) {
                game_.play_bgm_row(music_[current_]);
                return;
            }
            // Aozora 0x4130f0:2269: when no track selected (current_ < 0), Play falls through to Next (first unlocked track).
            row = 42;
        }
        for (int k = 0; k < n; ++k) { // the next / previous track heard
            current_ = ((current_ < 0 ? (row == 42 ? -1 : 0) : current_) + (row == 42 ? 1 : -1) + n) % n;
            if (music_[current_] >= 0 && game_.engine().global_list(0x164, music_[current_])) {
                game_.play_bgm_row(music_[current_]);
                return;
            }
        }
    }

    // The CG shown full (state 4): a left click the next picture (after the last, back to the
    // list), a right click back; the pointer within 20 px of an edge pans that way, 8 px a frame at
    // most, speeding up by 1 a frame (0x40e7d0-0x40e8f0).
    void viewer_pointer(int type, int button) {
        if (type != 1) return;
        if (button == 1 || (button == 0 && viewer_ + 1 >= static_cast<int>(viewer_pictures_.size()))) {
            game_.play_system_se(button == 1 ? 2 : 1);
            if (viewer_ >= 0 && viewer_ < static_cast<int>(viewer_pictures_.size())) {
                viewer_exit_prev_ = viewer_pictures_[viewer_];
                viewer_exit_px_ = pan_x_, viewer_exit_py_ = pan_y_;
                viewer_exit_fade_ = 16; // Parfait 0x40f0b0 / Aozora: 16-frame crossfade back to Extras grid
            }
            viewer_ = -1;
            return;
        }
        if (button == 0) {
            viewer_prev_ = viewer_pictures_[viewer_];
            prev_pan_x_ = pan_x_, prev_pan_y_ = pan_y_;
            ++viewer_;
            viewer_fade_ = 0;
            pan_x_ = pan_y_ = 0;
            game_.play_system_se(1);
        }
    }

    void draw_viewer(DrawList& list) {
        int v = viewer_pictures_[viewer_];
        auto bg = game_.engine().background(v, ImageEffect{});
        if (!bg.image.valid()) return;
        int w = static_cast<int>(W), h = static_cast<int>(H);
        game_.engine().size_of(bg.image, w, h);
        view_w_ = w, view_h_ = h;
        game_.fill(list, 0, 0, W, H, 0xFF000000u);
        // Aozora 0x40e953 -> CMain_004166e0(0x10): crossfade 16 frames from previous CG variant without black flash.
        if (viewer_prev_ >= 0 && viewer_fade_ < 16) {
            auto pbg = game_.engine().background(viewer_prev_, ImageEffect{});
            if (pbg.image.valid()) {
                int pw = static_cast<int>(W), ph = static_cast<int>(H);
                game_.engine().size_of(pbg.image, pw, ph);
                DrawItem& prev = list.add(DrawKind::Sprite);
                prev.texture = game_.texture({pbg.image.archive, pbg.image.file, false, {}});
                prev.sx = 0, prev.sy = 0, prev.sw = static_cast<float>(pw), prev.sh = static_cast<float>(ph);
                prev.x = static_cast<float>(-prev_pan_x_), prev.y = static_cast<float>(-prev_pan_y_);
                prev.w = prev.sw, prev.h = prev.sh;
                prev.opacity = 1.0f;
            }
        }
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = game_.texture({bg.image.archive, bg.image.file, false, {}});
        item.sx = 0, item.sy = 0, item.sw = static_cast<float>(w), item.sh = static_cast<float>(h);
        item.x = static_cast<float>(-pan_x_), item.y = static_cast<float>(-pan_y_);
        item.w = item.sw, item.h = item.sh;
        item.opacity = static_cast<float>(std::min(16, viewer_fade_) / 16.0); // 0x4166e0 (0x10)
    }

    void draw_viewer_exit_fade(DrawList& list) {
        if (viewer_ >= 0 || viewer_exit_fade_ <= 0 || viewer_exit_prev_ < 0) return;
        auto pbg = game_.engine().background(viewer_exit_prev_, ImageEffect{});
        if (!pbg.image.valid()) return;
        int pw = static_cast<int>(W), ph = static_cast<int>(H);
        game_.engine().size_of(pbg.image, pw, ph);
        DrawItem& prev = list.add(DrawKind::Sprite);
        prev.texture = game_.texture({pbg.image.archive, pbg.image.file, false, {}});
        prev.sx = 0, prev.sy = 0, prev.sw = static_cast<float>(pw), prev.sh = static_cast<float>(ph);
        prev.x = static_cast<float>(-viewer_exit_px_), prev.y = static_cast<float>(-viewer_exit_py_);
        prev.w = prev.sw, prev.h = prev.sh;
        prev.opacity = static_cast<float>(viewer_exit_fade_ / 16.0);
    }

    void tick() {
        int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = frame;
        for (int n = 0; frame_ < frame && n < 120; ++n) ++frame_, step();
        frame_ = frame;
    }
    void step() {
        const AoSystem& s = ao_system(game_);
        for (auto& it : items_) {
            it.fade = it.closing ? std::max(0, it.fade - 0x20) : std::min(0x100, it.fade + 0x20);
            it.glow.step();
            if (++it.tick >= 0x40) { // 0x40c0c0: every 64 frames the next picture
                it.tick = 0;
                if (!it.pictures.empty()) it.shown = (it.shown + 1) % static_cast<int>(it.pictures.size());
            }
        }
        bool instant = game_.settings().effect_speed(95) >= 32; // Aozora DAT_00a86894 / Parfait DAT_00e9a6d0
        title_.step(instant);
        scroll_bar_.step(instant);
        for (auto& gl : mode_glow_) gl.step();
        for (auto& gl : sound_glow_) gl.step();
        for (auto& p : panels_) { // 0x40fac0: c by 6 … 1 to 21; closing (0x40acd0) from 21 back the same
            if (p.step > 0) p.c += p.closing ? -p.step-- : p.step--;
        }
        panels_.erase(std::remove_if(panels_.begin(), panels_.end(), [](const EventPanel& p) { return p.closing && p.step == 0; }),
                      panels_.end());
        if (parfait_) { // 0x40e3d5: y moves -22 <-> +2 by 4/frame (instant if DAT_00e9a6d0)
            if (instant) mode_bar_y_ = closing_ ? -22.0 : 2.0;
            else mode_bar_y_ = closing_ ? std::max(-22.0, mode_bar_y_ - 4) : std::min(2.0, mode_bar_y_ + 4);
        } else if (instant) {
            mode_bar_y_ = closing_ ? static_cast<double>(-s.bw) : 0.0;
        } else {
            mode_bar_y_ = closing_ ? std::max<double>(-s.bw, mode_bar_y_ - 5) : std::min(0.0, mode_bar_y_ + 5);
        }
        if (instant) {
            sound_bar_y_ = closing_ ? static_cast<double>(H) : static_cast<double>(H - s.bw);
            bar_x_ = closing_ ? static_cast<double>(W) : static_cast<double>(W - s.bw);
        } else {
            sound_bar_y_ = closing_ ? std::min<double>(H, sound_bar_y_ + 5) : std::max<double>(H - s.bw, sound_bar_y_ - 5);
            double to = closing_ ? W : W - s.bw;
            bar_x_ = bar_x_ < to ? std::min(to, bar_x_ + 5) : std::max(to, bar_x_ - 5);
        }
        if (viewer_ < 0 && viewer_exit_fade_ > 0) --viewer_exit_fade_;
        if (viewer_ >= 0) {
            ++viewer_fade_;
            auto edge = [](double p, double size, int& vel) {
                if (p < 0x15) vel = std::max(-8, vel - 1);
                else if (p >= size - 0x14) vel = std::min(8, vel + 1);
                else if (vel > 0) --vel;
                else if (vel < 0) ++vel;
            };
            edge(mx_, W, vx_);
            edge(my_, H, vy_);
            pan_x_ = std::clamp(pan_x_ + vx_, 0, std::max(0, view_w_ - static_cast<int>(W)));
            pan_y_ = std::clamp(pan_y_ + vy_, 0, std::max(0, view_h_ - static_cast<int>(H)));
        }
    }

    std::function<void(int, int)> play_;
    bool parfait_ = false;
    std::vector<std::vector<int>> cg_, replay_;
    std::vector<int> music_, event_;
    int mode_ = 0, current_ = -1;
    std::vector<Item> items_;
    AoTitleBar title_;
    AoScrollBar scroll_bar_;
    AoGlow mode_glow_[4], sound_glow_[5];
    double mode_bar_x_ = 448, mode_bar_y_ = -30, sound_bar_x_ = 500, sound_bar_y_ = 600;
    int plate_[2][2] = {{360, 36}, {360, 36}};
    bool closing_ = false;
    std::unique_ptr<GameScreen> bar_;
    double bar_x_ = W;
    int viewer_ = -1, viewer_prev_ = -1, viewer_fade_ = 0, pan_x_ = 0, pan_y_ = 0, prev_pan_x_ = 0, prev_pan_y_ = 0, vx_ = 0, vy_ = 0, view_w_ = 800, view_h_ = 600;
    int viewer_exit_prev_ = -1, viewer_exit_fade_ = 0, viewer_exit_px_ = 0, viewer_exit_py_ = 0;
    std::vector<int> viewer_pictures_;
    // CEventInfo (vtable 0x481f9c; init 0x40acf0, update 0x40fac0, draw 0x40ac60, close 0x40acd0), made
    // by a seen event's item under the pointer (0x40cd60 → 0x41a580): 340 wide about the plate's middle,
    // 20 below it for items above y 0x118, else 20 above it (its height taken off), kept 10 px inside;
    // 60 high plus each summary's height + 5. On it (type 0x400, its width): the title at (0, 7) in
    // 0xffff00, a white line at 30 from 8 to the width - 8, the kind ([0x4965e8]) and
    // "（name，name）" (Char.dat, Event.dat +0x16c…) at (0, 34) in the kind's colour ([0x480928]), a
    // line at 58, the first summary (+0x44) at (0, 61) in 0x00ffff, a line 2 below it, the second
    // (+0xc4) 5 below it in white. A HelpChip box like CSaveInfo's.
    struct EventPanel {
        int event = -1, item = -1;
        double x0 = 0, y0 = 0, w = 340, h = 60, h1 = 0, h2 = 0;
        std::string title, kind, text1, text2;
        uint32_t kind_rgb = 0xffffff;
        int c = 0, step = 6;
        bool closing = false;
    };
    std::vector<EventPanel> panels_;
    int panel_item_ = -1;

    double text_height(const std::string& t, const TextStyle& st) const {
        double bottom = 0;
        for (const auto& run : layout_text(utf8_to_utf32(t), {}, st)) bottom = std::max(bottom, run.y + run.h);
        return bottom;
    }

    void event_panel_follow(int hit) {
        int item = mode_ == 3 && hit >= 0 && items_[hit].valid && items_[hit].seen ? hit : -1;
        if (item == panel_item_) return;
        for (auto& p : panels_)
            if (!p.closing) p.closing = true, p.c = 21, p.step = 6;
        panel_item_ = item;
        if (item < 0) return;
        static const char* const kinds[7] = {"通常イベント", "重要イベント", "強制イベント", "条件付き強制イベント",
                                              "キャラルートイベント", "エピローグ", "特別イベント"};
        static const uint32_t colours[7] = {0xffffff, 0xff2020, 0x00ff00, 0x4040ff, 0xff6000, 0xff6000, 0xff6000};
        const AoSystem& s = ao_system(game_);
        Json info = game_.engine().event_info(items_[item].event);
        EventPanel p;
        p.event = items_[item].event, p.item = item;
        p.title = info["Name"].as_string();
        int kind = info["Kind"].as_int(-1);
        p.kind = (kind >= 0 && kind < 7 ? kinds[kind] : "") + info["Type"].as_string();
        p.kind_rgb = kind >= 0 && kind < 7 ? colours[kind] : 0xffffff;
        p.text1 = info["Text"].as_string(), p.text2 = info["Text2"].as_string();
        TextStyle st = ao_style(s, 0x400, 0xffffff, p.w);
        if (!p.text1.empty()) p.h1 = text_height(p.text1, st), p.h += p.h1 + 5;
        if (!p.text2.empty()) p.h2 = text_height(p.text2, st), p.h += p.h2 + 5;
        double pw = plate_[1][0], ph = plate_[1][1];
        double cx = item_x(item) + pw / 2, iy = item_y(item);
        bool below = iy < 0x118;
        double y = iy + ph / 2 + (below ? 20 : -20);
        p.x0 = std::clamp(cx - 0xaa, 10.0, W - 10 - p.w);
        p.y0 = below ? y : y - p.h;
        p.y0 = std::clamp(p.y0, 10.0, H - 10 - p.h);
        panels_.push_back(p);
    }

    void draw_event_panels(DrawList& list, const AoSystem& s) {
        for (const auto& p : panels_) {
            int c = std::clamp(p.c, 0, 21);
            bool still = !p.closing && p.step == 0;
            int scale = still ? 0x100 : 0x120 - c * 32 / 21;
            double a = still ? 1.0 : (c * 256 / 21) / 256.0;
            if (a <= 0) continue;
            info_chip(game_, list, static_cast<int>(p.x0 + p.w / 2), static_cast<int>(p.y0 + p.h / 2), static_cast<int>(p.w),
                      static_cast<int>(p.h), scale, a);
            auto line = [&](double ly) {
                game_.fill(list, p.x0 + 8, p.y0 + ly, p.w - 16, 1, (static_cast<uint32_t>(a * 255) << 24) | 0xffffff);
            };
            ao_text(list, p.title, ao_style(s, 0x400, 0xffff00, p.w), p.x0, p.y0 + 7, a);
            line(0x1e);
            ao_text(list, p.kind, ao_style(s, 0x400, p.kind_rgb, p.w), p.x0, p.y0 + 0x22, a);
            double y2 = 0x38;
            if (!p.text1.empty()) {
                line(0x3a);
                ao_text(list, p.text1, ao_style(s, 0x400, 0x00ffff, p.w), p.x0, p.y0 + 0x3d, a);
                y2 = p.h1 + 0x3d;
            }
            if (!p.text2.empty()) {
                line(y2 + 2);
                ao_text(list, p.text2, ao_style(s, 0x400, 0xffffff, p.w), p.x0, p.y0 + y2 + 5, a);
            }
        }
    }

    double mx_ = 0, my_ = 0;
    int selected_ = -1;
    int64_t frame_ = -1;
};

// --- Parfait EventSheet (CEventSheet vtable 0x4607e0, 0x40d8c0 / 0x40dc70, popup CEventSheetInfo 0x40ce60 / 0x40d810) ---
int g_parfait_event_scroll = 0; // Parfait.exe DAT_00e9aeb0

class ParfaitEventSheetScreen : public GameScreen {
public:
    explicit ParfaitEventSheetScreen(Game& game) : GameScreen(game) {
        const AoSystem& s = ao_system(game);
        int w = 0, h = 0;
        AssetRef ref = game.engine().find("EventSheet.bmp", {"System"});
        total_ = ref.valid() && game.engine().size_of(ref, w, h) ? h : 2020;
        x_ = pf_var(game, 0xa6d0) ? 0 : -0x30;
        title_.anim = 0, title_.frame = 6; // CMainSave_Sub_0041e770:820 (local_4c = 6)
        scroll_bar_.parfait = true;
        scroll_bar_.total = total_, scroll_bar_.shown = Shown;
        tabs_.anim = 0, tabs_.frame = 2, tabs_.first = 48, tabs_.last = 51, tabs_.x = -s.bw; // CTabBar 0x404090 frame 2
        for (auto& gl : tabs_.glow) gl.parfait();
        for (auto& gl : sys_.glow) gl.parfait();
        bar_ = make_dock_for(game, [this](int d) { move(d); });
        bar_x_ = game.save_bar_left();

        // Build 120 event nodes from EventInfo.dat (0x40dc70:985-1085).
        Engine& e = game.engine();
        const DatTable* t = e.event_table();
        cur_ev_ = e.vm().read_sys_var(-1); // DAT_00e99450
        int count = t ? std::min(120, t->count()) : 0;
        nodes_.resize(count);
        for (int i = 0; i < count; ++i) {
            Node& nd = nodes_[i];
            nd.index = i;
            nd.info_event = i;
            nd.sheet_state = e.global_list(0x168, i); // DAT_00e9a72c[i]: 0=locked, 1=seen on map, 2=cleared, 3=fallback cleared
            nd.done_run = e.vm().read_sys_var(-1000 - i) != 0; // DAT_00e997d0[i]
            nd.x = t->columns() > 24 ? t->get_int(i, 22) : 0;
            nd.y = t->columns() > 24 ? t->get_int(i, 23) : 0;
            nd.icon = t->columns() > 24 ? t->get_int(i, 24) : 0;
            if (nd.sheet_state == 3 && t->columns() > 24) {
                for (int k = 0; k < 6; ++k) {
                    if (t->get_int(i, 10 + k * 2) == 5) {
                        int alt = t->get_int(i, 11 + k * 2);
                        if (alt >= 0 && alt < t->count()) {
                            nd.info_event = alt;
                            nd.icon = t->get_int(alt, 24);
                        }
                        break;
                    }
                }
            }
            nd.glow.parfait();
        }
        // CMainSave_Sub_0041e770:832-848: center current day node (y - 0xdc) on open if valid.
        if (cur_ev_ >= 0 && cur_ev_ < count && nodes_[cur_ev_].y > 0)
            g_parfait_event_scroll = std::clamp(nodes_[cur_ev_].y - 0xdc, 0, std::max(0, total_ - Shown));
        else
            g_parfait_event_scroll = std::clamp(g_parfait_event_scroll, 0, std::max(0, total_ - Shown));
        // CMainSave_Sub_0041e770:853: fade out active voice 20 frames (333 ms).
        Json st = Json::object();
        st["Op"] = "stop";
        st["Channel"] = "voice";
        st["FadeMs"] = 333;
        game.request(st);
        game.play_system_se(4); // CEventSheet 0x40dc70:1086: SystemSE_Menu (4)
    }

    bool backdrop() const override { return true; }

    void begin_close() override {
        if (state_ == 3 || state_ == 0) return;
        state_ = 3;
        panel_close();
        game_.hide_help();
        title_.close();
        scroll_bar_.close();
        tabs_.close();
        sys_.shown = false;
    }

    bool closed() const override {
        const AoSystem& s = ao_system(game_);
        return state_ == 0 && title_.gone() && scroll_bar_.gone() && tabs_.gone(s) && sys_.gone();
    }

    void draw(DrawList& list) override {
        tick();
        g_decoration = text_decoration(game_);
        const AoSystem& s = ao_system(game_);
        int a = alpha();
        double op = std::clamp(a, 0, 256) / 256.0;
        double y0 = 35.0 - scroll();
        size_t first = list.items.size();
        game_.draw_asset(list, "EventSheet.bmp", "EventSheet-msk.fil", x_, y0, op);
        // CEventSheet 0x40dc70:978-981: current day highlight bar x=0x33..0x2ed, y=node_y-4..node_y+0x2c, blue 0x0000FF alpha 0x40 additive.
        if (cur_ev_ >= 0 && cur_ev_ < static_cast<int>(nodes_.size())) {
            double hy = y0 + nodes_[cur_ev_].y - 4.0;
            DrawItem& bar = list.add(DrawKind::Fill);
            bar.x = static_cast<float>(x_ + 0x33);
            bar.y = static_cast<float>(hy);
            bar.w = static_cast<float>(0x2ed - 0x33);
            bar.h = 0x30;
            bar.color = (static_cast<uint32_t>(std::clamp(static_cast<int>(0x40 * op), 0, 255)) << 24) | 0x0000FFu;
            bar.aux = 0x100;
        }
        // 120 event nodes (0x40dc70:989-1085).
        for (const Node& nd : nodes_) {
            if (nd.sheet_state < 1) continue;
            double nx = x_ + nd.x - 5.0;
            double ny = y0 + nd.y;
            if (ny + 64 < 35 || ny > 35 + Shown) continue;
            int anim = nd.sheet_state == 1 ? 0 : 1;
            int fr = nd.sheet_state == 1 ? 0 : nd.icon;
            if (nd.sheet_state == 1 || !nd.done_run)
                draw_ani(game_, list, "EventSheetButton.ani", anim, fr, nx, ny, (0x80 / 256.0) * op, 0x10);
            else
                draw_ani(game_, list, "EventSheetButton.ani", anim, fr, nx, ny, op);
            if (state_ == 2 && nd.glow.value() > 0)
                draw_ani(game_, list, "EventSheetButton.ani", anim, fr, nx, ny, nd.glow.value() / 256.0, 0x100);
        }
        clip_items(list, first, 0, 35, 0x302, Shown);

        if (auto* dock = bar_.get()) dock->draw_docked(list, bar_x_, std::clamp((W - bar_x_) / s.bw, 0.0, 1.0));
        scroll_bar_.draw(game_, list, s, scroll(), bar_x_);
        title_.draw(game_, list);
        tabs_.draw(game_, list, s);
        sys_.draw(game_, list, s);
        draw_panels(list);
    }

    void pointer(int type, double x, double y, int button) override {
        if (state_ == 3 || state_ == 0) return;
        const AoSystem& s = ao_system(game_);
        if (state_ == 2 && scroll_bar_input(game_, scroll_bar_, type, x, y, button, scroll(), 400, Shown,
                                            [this](int v) { set_scroll(v); }))
            return;
        int tab = tabs_.hit(game_, s, x, y), sys = sys_.hit(game_, s, x, y);
        hover_glows(game_, tabs_.glow, tabs_.first, 4, tab);
        hover_glows(game_, sys_.glow, 25, 3, sys);
        bool on_bar = bar_ && static_cast<AozoraSaveScreen*>(bar_.get())->bar_pointer(type, x, y, button);
        int hit_node = (tab >= 0 || sys >= 0 || on_bar || state_ != 2) ? -1 : node_at(x, y);
        for (int i = 0; i < static_cast<int>(nodes_.size()); ++i) {
            bool on = (i == hit_node);
            if (on && !nodes_[i].glow.hovered) game_.play_system_se(0); // Parfait 0x413840:1797
            nodes_[i].glow.hover(on);
        }
        panel_follow(hit_node);
        if (type == 0 && !on_bar) {
            std::string help;
            if (tab >= 0) help = s.row(tab).help;
            else if (sys >= 0) help = s.row(sys).help;
            if (!help.empty()) game_.show_help(help, x, y);
            else game_.hide_help();
        }
        if (type != 1 || on_bar) return;
        if (button == 1) {
            game_.play_system_se(2);
            return close();
        }
        if (button != 0) return;
        if (tab >= 0) { // Parfait.exe 0x478190[9..12]: 4 quarter scroll offsets
            game_.play_system_se(1);
            static const int qscroll[4] = {0, 530, 1060, 1520};
            set_scroll(qscroll[std::clamp(tab - tabs_.first, 0, 3)]);
            return;
        }
        if (sys >= 0) {
            game_.play_system_se(1);
            if (sys == 25) game_.run_bar_action(Game::BarAction::Title);
            else if (sys == 26) game_.run_bar_action(Game::BarAction::Exit);
            else close();
            return;
        }
    }

    void wheel(double dy) override {
        if (state_ == 2) move(dy > 0 ? -1 : 1);
    }

    bool key(const std::string& name) override {
        if (state_ != 2) return false;
        if (name == "Escape" || name == "Back" || name == "Backspace" || name == game_.settings().key(Settings::KeyB)) {
            game_.play_system_se(2);
            close();
            return true;
        }
        if (name == "Up") { move(-1); return true; }
        if (name == "Down") { move(1); return true; }
        if (name == "PageUp") { set_scroll(scroll() - 400); return true; }
        if (name == "PageDown") { set_scroll(scroll() + Shown); return true; }
        return false;
    }

private:
    static constexpr int Shown = 500;
    struct Node {
        int index = 0, info_event = 0, sheet_state = 0;
        bool done_run = false;
        int x = 0, y = 0, icon = 0;
        AoGlow glow;
    };
    struct InfoLine {
        std::string text;
        uint32_t rgb = 0xffffff;
        double y = 0;
        bool divider_before = false;
        double divider_y = 0;
    };
    struct InfoPanel {
        int node = -1;
        double x0 = 0, y0 = 0, w = 288, h = 60;
        std::vector<InfoLine> lines;
        int c = 0, step = 6;
        bool closing = false;
    };

    int& scroll() { return g_parfait_event_scroll; }
    int scroll() const { return g_parfait_event_scroll; }
    void set_scroll(int v) {
        int before = scroll();
        scroll() = std::clamp(v, 0, std::max(0, total_ - Shown));
        if (scroll() != before) panel_close(), panel_node_ = -1;
    }
    void move(int d) { set_scroll(scroll() + 0x50 * d); }
    int alpha() const { return state_ == 2 ? 256 : (static_cast<int>(x_) << 8) / 0x30 + 0x100; }

    int node_at(double mx, double my) const {
        if (my < 35 || my >= 35 + Shown || mx < 0 || mx >= 0x302) return -1;
        double y0 = 35.0 - scroll();
        for (int i = 0; i < static_cast<int>(nodes_.size()); ++i) {
            const Node& nd = nodes_[i];
            if (nd.sheet_state < 1) continue;
            double nx = x_ + nd.x - 5.0;
            double ny = y0 + nd.y;
            int anim = nd.sheet_state == 1 ? 0 : 1;
            int fr = nd.sheet_state == 1 ? 0 : nd.icon;
            int f = ani_frame(const_cast<Game&>(game_), "EventSheetButton.ani", anim, fr);
            double x0 = 0, y0f = 0, x1 = 40, y1 = 40;
            if (f >= 0) const_cast<Game&>(game_).spm_rect("EventSheetButton.ani", f, x0, y0f, x1, y1);
            if (mx >= nx + x0 && mx < nx + x1 && my >= ny + y0f && my < ny + y1) return i;
        }
        return -1;
    }

    void panel_close() {
        for (auto& p : panels_)
            if (!p.closing) p.closing = true, p.step = 6, p.c = 21;
    }

    // Parfait.exe CExtraMode_RouteCheck_0040ce60 (CEventSheetInfo): builds popup lines & bounds.
    void panel_follow(int hit) {
        int show_node = (hit >= 0 && hit < static_cast<int>(nodes_.size()) &&
                         (nodes_[hit].sheet_state == 2 || nodes_[hit].sheet_state == 3)) ? hit : -1;
        if (show_node == panel_node_) return;
        panel_close();
        panel_node_ = show_node;
        if (show_node < 0) return;

        const DatTable* t = game_.engine().event_table();
        const Node& nd = nodes_[show_node];
        int ev = nd.info_event;
        if (!t || ev < 0 || ev >= t->count()) return;

        static const char* const kKinds[3] = {"通常イベント", "重要イベント", "強制イベント"};
        static const uint32_t kKindCol[6] = {0xffffff, 0xff0000, 0x00ffff, 0xff6000, 0xff6000, 0xff6000};
        static const char* const kChars[7] = {"", "由飛", "玲愛", "明日香", "かすり", "恵麻", "里伽子"};
        auto ch_name = [&](int id) -> std::string {
            return (id >= 1 && id <= 6) ? kChars[id] : "";
        };

        InfoPanel p;
        p.node = show_node;
        p.w = 288.0; // 0x120
        p.h = 60.0;  // 0x3c

        // Line 1: event title (0xffff00 at y=7)
        p.lines.push_back({t->get_str(ev, 1), 0xffff00, 7.0, false, 0.0});

        // Line 2: event type + heroine(s) (y=34, divider 0xc0c0c0 at y=30)
        int kind = t->get_int(ev, 0);
        int c0 = t->get_int(ev, 8), c1 = t->get_int(ev, 9);
        std::string kstr;
        if (kind == 3) {
            if (c1 < 1) kstr = ch_name(c0) + "TRUEルート";
            else kstr = ch_name(c0) + "," + ch_name(c1) + "TRUEルート";
        } else if (kind == 4) {
            kstr = ch_name(c0) + "NORMALルート";
        } else if (kind == 5) {
            kstr = "共通BADルート";
        } else {
            std::string base = (kind >= 0 && kind < 3) ? kKinds[kind] : "";
            if (c0 < 1) kstr = base;
            else if (c1 < 1) kstr = base + "（" + ch_name(c0) + "）";
            else kstr = base + "（" + ch_name(c0) + "," + ch_name(c1) + "）";
        }
        uint32_t kcol = (kind >= 0 && kind < 6) ? kKindCol[kind] : 0xffffff;
        p.lines.push_back({kstr, kcol, 34.0, true, 30.0});

        // Route hints (up to 2, cols 25..28): shown when global flag (hint_char - 1) is set (0x40ce60:405, 563).
        double cur_y = 56.0; // 0x38
        if (t->columns() > 28) {
            for (int k = 0; k < 2; ++k) {
                int htype = t->get_int(ev, 25 + k * 2);
                int hchar = t->get_int(ev, 26 + k * 2);
                if (htype >= 0 && hchar >= 1 && game_.engine().vm().read_global_flag(hchar - 1) != 0) {
                    std::string htxt = ch_name(hchar) + (htype != 0 ? "TRUE条件" : "TRUE,NORMAL条件");
                    uint32_t hcol = game_.char_font_colour(hchar, 0xffffff) & 0xffffff;
                    p.lines.push_back({htxt, hcol, cur_y, false, 0.0});
                    cur_y += 22.0;
                    p.h += 22.0;
                }
            }
        }

        // Conditions (up to 6, cols 10..21): 0x40ce60:657-824.
        std::vector<std::pair<int, int>> conds;
        for (int k = 0; k < 6; ++k) {
            int ct = t->get_int(ev, 10 + k * 2);
            int cp = t->get_int(ev, 11 + k * 2);
            if (ct >= 0) conds.push_back({ct, cp});
        }
        if (!conds.empty()) {
            p.lines.push_back({"＜発生条件＞", 0x00ffff, cur_y + 5.0, true, cur_y + 1.0});
            cur_y += 27.0;
            p.h += 27.0;
            for (auto [ct, cp] : conds) {
                std::string ctxt;
                uint32_t ccol = 0x00ffff;
                if (ct == 5) {
                    std::string target = (cp >= 0 && cp < t->count()) ? t->get_str(cp, 1) : "";
                    ctxt = "条件未達成時[" + target + "]";
                    ccol = 0xff0000;
                } else if (ct == 6) {
                    ctxt = ch_name(cp) + "通常イベント×３発生";
                } else {
                    std::string target = (cp >= 0 && cp < t->count()) ? t->get_str(cp, 1) : "";
                    ctxt = target + (ct == 2 ? "発生" : ct == 3 ? "未発生" : "又は２発生");
                }
                p.lines.push_back({ctxt, ccol, cur_y, false, 0.0});
                cur_y += 22.0;
                p.h += 22.0;
            }
        }

        // Anchor to button center (0x40ce60:424-456).
        double y0 = 35.0 - scroll();
        int f = ani_frame(game_, "EventSheetButton.ani", 1, nd.icon);
        double bx0 = 0, by0 = 0, bx1 = 40, by1 = 40;
        if (f >= 0) game_.spm_rect("EventSheetButton.ani", f, bx0, by0, bx1, by1);
        double bx = x_ + nd.x - 5.0 + (bx1 - bx0) * 0.5;
        double by = y0 + nd.y;
        double py = (by < 0x118) ? (by + 0x30) : (by - p.h - 10.0);
        p.x0 = std::clamp(bx - 144.0, 10.0, W - 10.0 - p.w);
        p.y0 = std::clamp(py, 10.0, H - 10.0 - p.h);
        panels_.push_back(std::move(p));
    }

    void draw_panels(DrawList& list) {
        for (const InfoPanel& p : panels_) {
            int c = std::clamp(p.c, 0, 21);
            bool still = !p.closing && p.step == 0;
            int scale = still ? 0x100 : 0x120 - c * 32 / 21;
            double a = still ? 1.0 : (c * 256 / 21) / 256.0;
            if (a <= 0) continue;
            info_chip(game_, list, static_cast<int>(p.x0 + p.w * 0.5), static_cast<int>(p.y0 + p.h * 0.5),
                      static_cast<int>(p.w), static_cast<int>(p.h), scale, a);
            for (const InfoLine& ln : p.lines) {
                if (ln.divider_before) {
                    game_.fill(list, p.x0 + 8.0, p.y0 + ln.divider_y, p.w - 16.0, 1.0,
                               (static_cast<uint32_t>(std::lround(a * 255.0)) << 24) | 0xc0c0c0u);
                }
                double tx = p.x0 + std::trunc((p.w - 7.0 * cp932_bytes(ln.text)) * 0.5);
                ao_text(list, ln.text, pf_style(0x100, ln.rgb, p.w), tx, p.y0 + ln.y, a);
            }
        }
    }

    void tick() {
        int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = frame;
        for (int n = 0; frame_ < frame && n < 120; ++n) ++frame_, step();
        frame_ = frame;
    }

    void step() {
        const AoSystem& s = ao_system(game_);
        bool instant = pf_var(game_, 0xa6d0) != 0;
        if (state_ == 1) {
            x_ = instant ? 0 : x_ + 6;
            if (x_ >= 0) x_ = 0, state_ = 2;
        } else if (state_ == 3) {
            x_ = instant ? -0x30 : x_ - 6;
            if (x_ <= -0x30) x_ = -0x30, state_ = 0;
        }
        if (state_ == 2 && !tabs_.shown && !tabs_.buttons) tabs_.show(), sys_.shown = true;
        double to = (state_ == 3 || state_ == 0) ? W : W - s.bw;
        if (instant) bar_x_ = to;
        else bar_x_ = bar_x_ < to ? std::min(to, bar_x_ + 5) : std::max(to, bar_x_ - 5);
        title_.step(instant);
        scroll_bar_.step(instant);
        tabs_.step(s, instant);
        sys_.step(s, instant);
        for (auto& nd : nodes_) nd.glow.step();
        for (auto& p : panels_) {
            if (p.step > 0) p.c += p.closing ? -p.step-- : p.step--;
            else if (p.closing) p.c = 0;
        }
        panels_.erase(std::remove_if(panels_.begin(), panels_.end(), [](const InfoPanel& p) { return p.closing && p.c <= 0; }),
                      panels_.end());
    }

    int total_ = 2020;
    int state_ = 1;
    double x_ = -0x30;
    int cur_ev_ = -1;
    std::vector<Node> nodes_;
    std::vector<InfoPanel> panels_;
    int panel_node_ = -1;
    AoTitleBar title_;
    AoScrollBar scroll_bar_;
    AoTabBar tabs_;
    AoSystemBar sys_;
    std::unique_ptr<GameScreen> bar_;
    double bar_x_ = W;
    int64_t frame_ = -1;
};

// --- Aozora EventChart (CEventChart 0x40b330..0x40b750: EventSheet01/02.png + EventSheet.dat + EventSheetButton.ani + CEventInfo) ---
int g_aozora_event_chart_scroll = 0; // Aozora.exe DAT_00a868e4

class AozoraEventChartScreen : public GameScreen {
public:
    AozoraEventChartScreen(Game& game, int focus_row) : GameScreen(game) {
        const AoSystem& s = ao_system(game);
        Engine& e = game.engine();
        static const int fallback_h[2] = {600, 600};
        for (int k = 0; k < 2; ++k) {
            pages_[k] = k == 0 ? "EventSheet01.png" : "EventSheet02.png";
            int w = 0, h = 0;
            AssetRef ref = e.find(pages_[k], {"System"});
            heights_[k] = ref.valid() && e.size_of(ref, w, h) ? h : fallback_h[k];
        }
        total_ = heights_[0] + heights_[1];
        shown_ = static_cast<int>(H) - s.bw - 0x46;
        x_ = ao_var(game, 0x894) ? 0 : -0x30;
        has_title_ = ani_frame(game, "TitleBar.ani", 7, 0) >= 0;
        title_.anim = 7;
        scroll_bar_.total = std::max(1, total_), scroll_bar_.shown = std::min(shown_, scroll_bar_.total);
        bar_ = make_dock_for(game, [this](int d) { move(d); });
        bar_x_ = game.save_bar_left();

        // Parse EventSheet.dat (20-byte records: event_id, anim_cleared, anim_seen, x, y; Aozora 0x40b750:394-425).
        if (auto d = e.read_any("EventSheet.dat")) {
            for (size_t o = 0; o + 20 <= d->size(); o += 20) {
                Node nd;
                nd.event_id = le32(*d, o);
                nd.anim1 = le32(*d, o + 4);
                nd.anim2 = le32(*d, o + 8);
                nd.x = le32(*d, o + 12);
                nd.y = le32(*d, o + 16);
                nd.status = e.global_list(0x168, nd.event_id);
                nodes_.push_back(nd);
            }
        }
        if (focus_row >= 0 && focus_row < static_cast<int>(nodes_.size()))
            g_aozora_event_chart_scroll = std::clamp(nodes_[focus_row].y - 0xe1, 0, std::max(0, total_ - shown_));
        else
            g_aozora_event_chart_scroll = std::clamp(g_aozora_event_chart_scroll, 0, std::max(0, total_ - shown_));
        game.play_system_se(4); // Aozora CEventChart::Open (0x40b750:426): SystemSE_Menu (4)
    }

    bool backdrop() const override { return true; }

    void begin_close() override {
        if (state_ == 3 || state_ == 0) return;
        state_ = 3; // 0x40b430
        panel_close();
        game_.hide_help();
        title_.close();
        scroll_bar_.close();
        sys_.shown = false;
    }

    bool closed() const override {
        const AoSystem& s = ao_system(game_);
        return state_ == 0 && (!has_title_ || title_.gone()) && scroll_bar_.gone() && sys_.gone();
    }

    void draw(DrawList& list) override {
        tick();
        g_decoration = text_decoration(game_);
        const AoSystem& s = ao_system(game_);
        int a = alpha();
        double op = std::clamp(a, 0, 256) / 256.0;
        double y0 = 35.0 - scroll();
        size_t first = list.items.size();
        game_.draw_asset(list, pages_[0], "", x_, y0, op);
        game_.draw_asset(list, pages_[1], "", x_, y0 + heights_[0], op);
        for (const Node& nd : nodes_) {
            if (nd.status == 0) continue;
            int anim = nd.status == 1 ? nd.anim1 : nd.anim2;
            double nx = x_ + nd.x, ny = y0 + nd.y;
            if (ny + 80 < 35 || ny > 35 + shown_) continue;
            draw_ani(game_, list, "EventSheetButton.ani", anim, 0, nx, ny, op);
            if (state_ == 2 && nd.glow.value() > 0)
                draw_ani(game_, list, "EventSheetButton.ani", anim, 0, nx, ny, 1.0, 0x2000, glow_of(s, nd.glow.value()));
        }
        clip_items(list, first, 0, 35, W - s.bw, shown_);

        if (auto* dock = bar_.get()) dock->draw_docked(list, bar_x_, std::clamp((W - bar_x_) / s.bw, 0.0, 1.0));
        scroll_bar_.draw(game_, list, s, scroll(), bar_x_);
        if (has_title_) title_.draw(game_, list);
        sys_.draw(game_, list, s);
        draw_panels(list, s);
    }

    void pointer(int type, double x, double y, int button) override {
        if (state_ == 3 || state_ == 0) return;
        const AoSystem& s = ao_system(game_);
        if (state_ == 2 && scroll_bar_input(game_, scroll_bar_, type, x, y, button, scroll(), 400, shown_,
                                            [this](int v) { set_scroll(v); }))
            return;
        int sys = sys_.hit(game_, s, x, y);
        hover_glows(game_, sys_.glow, 25, 3, sys);
        bool on_bar = bar_ && static_cast<AozoraSaveScreen*>(bar_.get())->bar_pointer(type, x, y, button);
        int hit = (sys >= 0 || on_bar || state_ != 2) ? -1 : node_at(x, y);
        for (int i = 0; i < static_cast<int>(nodes_.size()); ++i) {
            bool on = (i == hit);
            if (on && !nodes_[i].glow.hovered) game_.play_system_se(0);
            nodes_[i].glow.hover(on);
        }
        panel_follow(hit);
        if (type == 0 && !on_bar) {
            if (sys >= 0) {
                const AoButton& hb = s.row(sys);
                game_.show_help(hb.help, s.system_bar_x + hb.x + 40.0, 552.0, true);
            } else {
                game_.hide_help();
            }
        }
        if (type != 1 || on_bar) return;
        if (button == 1) {
            game_.play_system_se(2);
            return close();
        }
        if (button != 0) return;
        if (sys >= 0) {
            game_.play_system_se(1);
            if (sys == 25) game_.run_bar_action(Game::BarAction::Title);
            else if (sys == 26) game_.run_bar_action(Game::BarAction::Exit);
            else close();
        }
    }

    void wheel(double dy) override {
        if (state_ == 2) move(dy > 0 ? -1 : 1);
    }

    bool key(const std::string& name) override {
        if (state_ != 2) return false;
        if (name == "Escape" || name == "Back" || name == "Backspace" || name == game_.settings().key(Settings::KeyB)) {
            game_.play_system_se(2);
            close();
            return true;
        }
        if (name == "Up") { move(-1); return true; }
        if (name == "Down") { move(1); return true; }
        if (name == "PageUp") { set_scroll(scroll() - 400); return true; }
        if (name == "PageDown") { set_scroll(scroll() + shown_); return true; }
        return false;
    }

private:
    struct Node {
        int event_id = -1, anim1 = 0, anim2 = 0, x = 0, y = 0, status = 0;
        AoGlow glow;
    };
    struct EventPanel {
        int node = -1;
        double x0 = 0, y0 = 0, w = 340, h = 60, h1 = 0, h2 = 0;
        std::string title, kind, text1, text2;
        uint32_t kind_rgb = 0xffffff;
        int c = 0, step = 6;
        bool closing = false;
    };

    int& scroll() { return g_aozora_event_chart_scroll; }
    int scroll() const { return g_aozora_event_chart_scroll; }
    void set_scroll(int v) {
        int before = scroll();
        scroll() = std::clamp(v, 0, std::max(0, total_ - shown_));
        if (scroll() != before) panel_close(), panel_node_ = -1;
    }
    void move(int d) { set_scroll(scroll() + 0x50 * d); }
    int alpha() const { return state_ == 2 ? 256 : (static_cast<int>(x_) << 8) / 0x30 + 0x100; }

    int node_at(double mx, double my) const {
        const AoSystem& s = ao_system(game_);
        if (my < 35 || my >= 35 + shown_ || mx < 0 || mx >= W - s.bw) return -1;
        double y0 = 35.0 - scroll();
        for (int i = 0; i < static_cast<int>(nodes_.size()); ++i) {
            const Node& nd = nodes_[i];
            if (nd.status == 0) continue;
            int anim = nd.status == 1 ? nd.anim1 : nd.anim2;
            int f = ani_frame(const_cast<Game&>(game_), "EventSheetButton.ani", anim, 0);
            double x0 = 0, y0f = 0, x1 = 150, y1 = 40;
            if (f >= 0) const_cast<Game&>(game_).spm_rect("EventSheetButton.ani", f, x0, y0f, x1, y1);
            double nx = x_ + nd.x, ny = y0 + nd.y;
            if (mx >= nx + x0 && mx < nx + x1 && my >= ny + y0f && my < ny + y1) return i;
        }
        return -1;
    }

    void panel_close() {
        for (auto& p : panels_)
            if (!p.closing) p.closing = true, p.c = 21, p.step = 6;
    }

    double text_height(const std::string& t, const TextStyle& st) const {
        double bottom = 0;
        for (const auto& run : layout_text(utf8_to_utf32(t), {}, st)) bottom = std::max(bottom, run.y + run.h);
        return bottom;
    }

    void panel_follow(int hit) {
        if (hit == panel_node_) return;
        panel_close();
        panel_node_ = hit;
        if (hit < 0 || hit >= static_cast<int>(nodes_.size())) return;
        static const char* const kinds[7] = {"通常イベント", "重要イベント", "強制イベント", "条件付き強制イベント",
                                              "キャラルートイベント", "エピローグ", "特別イベント"};
        static const uint32_t colours[7] = {0xffffff, 0xff2020, 0x00ff00, 0x4040ff, 0xff6000, 0xff6000, 0xff6000};
        const AoSystem& s = ao_system(game_);
        const Node& nd = nodes_[hit];
        Json info = game_.engine().event_info(nd.event_id);
        if (info.is_null()) return;
        EventPanel p;
        p.node = hit;
        p.title = info["Name"].as_string();
        int kind = info["Kind"].as_int(-1);
        p.kind = (kind >= 0 && kind < 7 ? kinds[kind] : "") + info["Type"].as_string();
        p.kind_rgb = kind >= 0 && kind < 7 ? colours[kind] : 0xffffff;
        p.text1 = info["Text"].as_string(), p.text2 = info["Text2"].as_string();
        TextStyle st = ao_style(s, 0x400, 0xffffff, p.w);
        if (!p.text1.empty()) p.h1 = text_height(p.text1, st), p.h += p.h1 + 5;
        if (!p.text2.empty()) p.h2 = text_height(p.text2, st), p.h += p.h2 + 5;
        double y0 = 35.0 - scroll();
        double cx = x_ + nd.x + 75.0, iy = y0 + nd.y;
        bool below = iy < 0x118;
        double y = iy + 20.0 + (below ? 20 : -20);
        p.x0 = std::clamp(cx - 0xaa, 10.0, W - 10 - p.w);
        p.y0 = std::clamp(below ? y : y - p.h, 10.0, H - 10 - p.h);
        panels_.push_back(std::move(p));
    }

    void draw_panels(DrawList& list, const AoSystem& s) {
        for (const auto& p : panels_) {
            int c = std::clamp(p.c, 0, 21);
            bool still = !p.closing && p.step == 0;
            int scale = still ? 0x100 : 0x120 - c * 32 / 21;
            double a = still ? 1.0 : (c * 256 / 21) / 256.0;
            if (a <= 0) continue;
            info_chip(game_, list, static_cast<int>(p.x0 + p.w / 2), static_cast<int>(p.y0 + p.h / 2), static_cast<int>(p.w),
                      static_cast<int>(p.h), scale, a);
            auto line = [&](double ly) {
                game_.fill(list, p.x0 + 8, p.y0 + ly, p.w - 16, 1, (static_cast<uint32_t>(a * 255) << 24) | 0xffffff);
            };
            ao_text(list, p.title, ao_style(s, 0x400, 0xffff00, p.w), p.x0, p.y0 + 7, a);
            line(0x1e);
            ao_text(list, p.kind, ao_style(s, 0x400, p.kind_rgb, p.w), p.x0, p.y0 + 0x22, a);
            double y2 = 0x38;
            if (!p.text1.empty()) {
                line(0x3a);
                ao_text(list, p.text1, ao_style(s, 0x400, 0x00ffff, p.w), p.x0, p.y0 + 0x3d, a);
                y2 = p.h1 + 0x3d;
            }
            if (!p.text2.empty()) {
                line(y2 + 2);
                ao_text(list, p.text2, ao_style(s, 0x400, 0xffffff, p.w), p.x0, p.y0 + y2 + 5, a);
            }
        }
    }

    void tick() {
        int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = frame;
        for (int n = 0; frame_ < frame && n < 120; ++n) ++frame_, step();
        frame_ = frame;
    }

    void step() {
        const AoSystem& s = ao_system(game_);
        bool instant = ao_var(game_, 0x894) != 0;
        if (state_ == 1) {
            x_ = instant ? 0 : x_ + 6;
            if (x_ >= 0) x_ = 0, state_ = 2;
        } else if (state_ == 3) {
            x_ = instant ? -0x30 : x_ - 6;
            if (x_ <= -0x30) x_ = -0x30, state_ = 0;
        }
        if (state_ == 2 && !sys_.shown) sys_.shown = true;
        double to = (state_ == 3 || state_ == 0) ? W : W - s.bw;
        if (instant) bar_x_ = to;
        else bar_x_ = bar_x_ < to ? std::min(to, bar_x_ + 5) : std::max(to, bar_x_ - 5);
        if (has_title_) title_.step(instant);
        scroll_bar_.step(instant);
        sys_.step(s, instant);
        for (auto& nd : nodes_) nd.glow.step();
        for (auto& p : panels_) {
            if (p.step > 0) p.c += p.closing ? -p.step-- : p.step--;
            else if (p.closing) p.c = 0;
        }
        panels_.erase(std::remove_if(panels_.begin(), panels_.end(), [](const EventPanel& p) { return p.closing && p.c <= 0; }),
                      panels_.end());
    }

    std::string pages_[2];
    int heights_[2] = {600, 600};
    int total_ = 1200, shown_ = 500;
    int state_ = 1;
    double x_ = -0x30;
    bool has_title_ = false;
    std::vector<Node> nodes_;
    std::vector<EventPanel> panels_;
    int panel_node_ = -1;
    AoTitleBar title_;
    AoScrollBar scroll_bar_;
    AoSystemBar sys_;
    std::unique_ptr<GameScreen> bar_;
    double bar_x_ = W;
    int64_t frame_ = -1;
};

} // namespace

std::unique_ptr<GameScreen> make_aozora_save_screen(Game& game, bool save) {
    return std::make_unique<AozoraSaveScreen>(game, false, save);
}
std::unique_ptr<GameScreen> make_aozora_save_dock(Game& game) { return std::make_unique<AozoraSaveScreen>(game, true, true); }
std::unique_ptr<GameScreen> make_aozora_config_screen(Game& game) { return std::make_unique<AozoraConfigScreen>(game); }
std::unique_ptr<GameScreen> make_parfait_config_screen(Game& game) { return std::make_unique<ParfaitConfigScreen>(game); }
std::unique_ptr<GameScreen> make_parfait_event_sheet_screen(Game& game) { return std::make_unique<ParfaitEventSheetScreen>(game); }
std::unique_ptr<GameScreen> make_aozora_event_chart_screen(Game& game, int focus_row) {
    return std::make_unique<AozoraEventChartScreen>(game, focus_row);
}
std::unique_ptr<GameScreen> make_aozora_backlog(Game& game) { return std::make_unique<AozoraBacklogScreen>(game); }
std::unique_ptr<GameScreen> make_aozora_extras_screen(Game& game, int mode, std::function<void(int, int)> play) {
    return std::make_unique<AozoraExtrasScreen>(game, mode, std::move(play));
}

// --- The bars in play: CControlBar (vtable 0x48168c; init 0x409a70, update 0x409b50, draw
// 0x4099e0), CSystemBar (0x4816ec) and CAutoModeBar (0x48174c; init 0x4012d0, update 0x401110) ---
//
// kind 0: ControlBar.png at System.dat +0x530, rows 1-11 (row 1 the pin, [0xa86838]); 1:
// SystemBar.png at +0x534, rows 25-27; 2: AutoModeBar.png at +0x538, rows 28 (the pin,
// [0xa86840]), 29 (auto off) and the auto speed slider 30 ([0xa86910], 0-32, track 175 wide). Each
// is at y = H - bw × c (5 px a frame), alpha c, its buttons CButtons on it.
namespace {
const char* const kBarImages[3] = {"ControlBar.png", "SystemBar.png", "AutoModeBar.png"};
const int kBarFirst[3] = {1, 25, 28}, kBarLast[3] = {11, 27, 29};
std::map<int, AoGlow> g_bar_glows;
} // namespace

double aozora_bar_x(Game& g, int kind) {
    const AoSystem& s = ao_system(g);
    return kind == 0 ? s.control_bar_x : kind == 1 ? s.system_bar_x : s.auto_bar_x;
}

std::string aozora_button_help(Game& g, int row) { return ao_system(g).row(row).help; }

void aozora_bar_step(Game& g, std::initializer_list<int> hovered) {
    const AoSystem& s = ao_system(g);
    for (int kind = 0; kind < 3; ++kind) {
        int last = (kind == 0 && s.parfait) ? 10 : (kind == 2 ? 30 : kBarLast[kind]);
        for (int r = kBarFirst[kind]; r <= last; ++r) {
            AoGlow& gl = g_bar_glows[r];
            if (r == 30) gl.top = 0x80;
            else if (s.parfait) gl.parfait();
            gl.hover(std::find(hovered.begin(), hovered.end(), r) != hovered.end());
            gl.step();
        }
    }
}

void aozora_draw_bar(Game& g, DrawList& list, int kind, double c, bool pinned, int speed) {
    const AoSystem& s = ao_system(g);
    double x = aozora_bar_x(g, kind), y = H - s.bw * c;
    int a = static_cast<int>(256 * c);
    double op = std::clamp(c, 0.0, 1.0);
    if (s.parfait) {
        // Parfait CControlBar (0x4033c0), CSystemBar (0x403e30), CAutoModeBar (0x402e90):
        // .bmp + -msk.fil, LockButton.ani anim 0 frame pinned?1:0 stamped at (0,0) on control/auto bars,
        // CButton hover glow added (0x100), and Slider.ani frame 0 + glow on the auto speed track.
        static const char* const pf_bmp[3] = {"ControlBar.bmp", "SystemBar.bmp", "AutoModeBar.bmp"};
        static const char* const pf_msk[3] = {"ControlBar-msk.fil", "SystemBar-msk.fil", "AutoModeBar-msk.fil"};
        g.draw_asset(list, pf_bmp[kind], pf_msk[kind], x, y, op);
        if (kind == 0 || kind == 2) draw_ani(g, list, "LockButton.ani", 0, pinned ? 1 : 0, x, y, op);
        int last = kind == 0 ? 10 : kBarLast[kind];
        for (int r = kBarFirst[kind]; r <= last; ++r) ao_button(g, list, s, r, x, y, a, true, g_bar_glows[r]);
        if (kind == 2) { // CSlider 0x424f40 (id 0x1c): Slider.ani 0 at x + 156*speed/32, then added at glow
            const AoButton& b = s.row(30);
            double kx = x + b.x + b.anim[2] * std::clamp(speed, 0, 32) / 32, ky = y + b.y;
            draw_ani(g, list, b.ani, 0, 0, kx, ky, op);
            if (a >= 256 && g_bar_glows[30].value() > 0)
                draw_ani(g, list, b.ani, 0, 0, kx, ky, g_bar_glows[30].value() / 256.0, 0x100);
        }
        return;
    }
    g.draw_asset(list, kBarImages[kind], "", x, y, op);
    for (int r = kBarFirst[kind]; r <= kBarLast[kind]; ++r) {
        bool selected = (kind == 0 && r == 1) || (kind == 2 && r == 28) ? pinned : true;
        ao_button(g, list, s, r, x, y, a, selected, g_bar_glows[r]);
    }
    if (kind == 2) { // CSlider row 30 (0x42dd30, its 0x1e case): the knob plain, then in the glow colour
        const AoButton& b = s.row(30);
        double kx = x + b.x + b.anim[2] * std::clamp(speed, 0, 32) / 32, ky = y + b.y;
        draw_ani(g, list, b.ani, b.anim[0], 0, kx, ky);
        draw_ani(g, list, b.ani, b.anim[0], 0, kx, ky, 1, 0x2000, glow_of(s, g_bar_glows[30].value()));
    }
}

int aozora_bar_row_at(Game& g, int kind, double c, double px, double py) {
    const AoSystem& s = ao_system(g);
    double x = aozora_bar_x(g, kind), y = H - s.bw * c;
    int last = (kind == 0 && s.parfait) ? 10 : kBarLast[kind];
    for (int r = kBarFirst[kind]; r <= last; ++r)
        if (ao_button_hit(g, s, r, x, y, px, py)) return r;
    if (kind == 2) { // 0x42db30: 6 px either side of the track, 12 above and below its line
        const AoButton& b = s.row(30);
        double sx = x + b.x, sy = y + b.y;
        if (px >= sx - 6 && px < sx + b.anim[2] + 6 && py >= sy - 12 && py < sy + 12) return 30;
    }
    return -1;
}

int aozora_bar_speed_at(Game& g, double c, double px) {
    (void)c;
    const AoSystem& s = ao_system(g);
    const AoButton& b = s.row(30);
    double sx = aozora_bar_x(g, 2) + b.x;
    int w = std::max(1, b.anim[2]); // 0x42e040: ((width / range) / 2 + x - the track's x) × range / width
    return std::clamp((w / 32 / 2 + static_cast<int>(px - sx)) * 32 / w, 0, 32);
}

// Aozora 0x061 / 0x062 (CMain_0041c9c0 -> CMain_0041a580 -> CEventInfo 0x40acf0, mode = 0):
// Draws the HelpChip.ani event panel with 6-frame decelerating zoom/fade (0..21) and direct y0 clamping.
void aozora_draw_event_chip(Game& g, DrawList& list, int event_id, double cx, double cy) {
    struct ScriptEventChip {
        int event_id = -1;
        double cx = 0, cy = 0;
        int c = 0, step = 6;
        bool closing = false;
    };
    static const Game* owner = nullptr;
    static int64_t last_frame = -1;
    static std::vector<ScriptEventChip> chips;
    if (owner != &g) owner = &g, last_frame = -1, chips.clear();
    int64_t frame = g.now() * 60 / 1000;
    if (last_frame < 0) last_frame = frame;
    for (int n = 0; last_frame < frame && n < 120; ++n, ++last_frame) {
        for (auto& ch : chips)
            if (ch.step > 0) ch.c += ch.closing ? -ch.step-- : ch.step--;
        chips.erase(std::remove_if(chips.begin(), chips.end(),
                                   [](const ScriptEventChip& ch) { return ch.closing && ch.step <= 0; }),
                    chips.end());
    }
    last_frame = frame;

    bool match = false;
    for (auto& ch : chips) {
        if (!ch.closing && ch.event_id == event_id && event_id >= 0) {
            ch.cx = cx, ch.cy = cy;
            match = true;
        } else if (!ch.closing) {
            ch.closing = true, ch.c = 21, ch.step = 6;
        }
    }
    if (event_id >= 0 && !match) {
        ScriptEventChip ch;
        ch.event_id = event_id, ch.cx = cx, ch.cy = cy;
        chips.push_back(ch);
    }
    if (chips.empty()) return;

    static const char* const kinds[7] = {"通常イベント", "重要イベント", "強制イベント", "条件付き強制イベント",
                                          "キャラルートイベント", "エピローグ", "特別イベント"};
    static const uint32_t colours[7] = {0xffffff, 0xff2020, 0x00ff00, 0x4040ff, 0xff6000, 0xff6000, 0xff6000};
    const AoSystem& s = ao_system(g);
    g_decoration = text_decoration(g);
    for (const auto& ch : chips) {
        int c = std::clamp(ch.c, 0, 21);
        bool still = !ch.closing && ch.step == 0;
        int scale = still ? 0x100 : (0x120 - (c << 5) / 21);
        double a = still ? 1.0 : ((c << 8) / 21) / 256.0;
        if (a <= 0) continue;
        Json info = g.engine().event_info(ch.event_id);
        std::string title = info["Name"].as_string();
        int kind_id = info["Kind"].as_int(-1);
        std::string kind = (kind_id >= 0 && kind_id < 7 ? kinds[kind_id] : "") + info["Type"].as_string();
        uint32_t kind_rgb = kind_id >= 0 && kind_id < 7 ? colours[kind_id] : 0xffffff;
        std::string text1 = info["Text"].as_string(), text2 = info["Text2"].as_string();
        double w = 340, h = 60, h1 = 0, h2 = 0;
        TextStyle st = ao_style(s, 0x400, 0xffffff, w);
        auto th = [&](const std::string& t) {
            double bottom = 0;
            for (const auto& run : layout_text(utf8_to_utf32(t), {}, st)) bottom = std::max(bottom, run.y + run.h);
            return bottom;
        };
        if (!text1.empty()) h1 = th(text1), h += h1 + 5;
        if (!text2.empty()) h2 = th(text2), h += h2 + 5;
        // Aozora CEventInfo::Init (0x40acf0, mode = 0): direct y0 = clamp(cy, 10, H - 10 - h) without +-20 flip.
        double x0 = std::clamp(ch.cx - 0xaa, 10.0, W - 10 - w);
        double y0 = std::clamp(ch.cy, 10.0, H - 10 - h);
        info_chip(g, list, static_cast<int>(x0 + w / 2), static_cast<int>(y0 + h / 2), static_cast<int>(w),
                  static_cast<int>(h), scale, a);
        auto line = [&](double ly) {
            g.fill(list, x0 + 8, y0 + ly, w - 16, 1, (static_cast<uint32_t>(a * 255) << 24) | 0xffffffu);
        };
        ao_text(list, title, ao_style(s, 0x400, 0xffff00, w), x0, y0 + 7, a);
        line(0x1e);
        ao_text(list, kind, ao_style(s, 0x400, kind_rgb, w), x0, y0 + 0x22, a);
        double y2 = 0x38;
        if (!text1.empty()) {
            line(0x3a);
            ao_text(list, text1, ao_style(s, 0x400, 0x00ffff, w), x0, y0 + 0x3d, a);
            y2 = h1 + 0x3d;
        }
        if (!text2.empty()) {
            line(y2 + 2);
            ao_text(list, text2, ao_style(s, 0x400, 0xffffff, w), x0, y0 + y2 + 5, a);
        }
    }
}

} // namespace nexas
