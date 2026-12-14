// Shared classic UI kit (Aozora 2006 / Parfait 2005): System.dat/Button.dat tables, text,
// buttons, scroll/tab/title/system bars, config variables, and in-play bars.
#include "ui/classic/classic_kit.h"

#include <cstdio>
#include <cstring>
#include <map>

namespace nexas {

using namespace screen_ui;

bool g_parfait_text = false; // Parfait's 0x4086b0: its outline is the 4 diagonal places

int32_t le32(const std::vector<uint8_t>& d, size_t off) {
    if (off + 4 > d.size()) return 0;
    return static_cast<int32_t>(d[off] | d[off + 1] << 8 | d[off + 2] << 16 | static_cast<uint32_t>(d[off + 3]) << 24);
}

const ClassicSystem& ao_system(Game& g) {
    static ClassicSystem s;
    static const Engine* read_for = nullptr;
    if (read_for == &g.engine() && s.read) return s;
    s = ClassicSystem{};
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
            ClassicButton& b = s.buttons[row];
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
            ClassicButton b;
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
int ani_frame(Game& g, const std::string& file, int anim, int step) {
    const SpmAnimation* a = g.engine().spm_animation(file, anim);
    if (!a || step < 0 || step >= static_cast<int>(a->steps.size())) return -1;
    return a->steps[step].frame;
}

void draw_ani(Game& g, DrawList& list, const std::string& file, int anim, int step, double x, double y, double opacity,
              int32_t blit, uint32_t colour) {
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


int g_decoration = 1; // [0xa8692c] (文字装飾, config rows 106-108): 0 shadow, 1 outline (its start), 2 none
bool g_aozora_gradient = true; // [0xa86884] (グラデーション, CChar 0x4038d0: +0x40 top / -0x40 bottom)
bool g_bold_text = false;      // Aozora [0xa86880] / Parfait [0xe9a6bc] (フォントを太字にします)

TextStyle ao_style(const ClassicSystem& s, int type, uint32_t rgb, double max_width) {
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
uint32_t glow_of(const ClassicSystem& s, int v) {
    auto ch = [&](int c) { return static_cast<uint32_t>((v * c / 255) & 0xff); };
    return ch(s.glow[0]) << 16 | ch(s.glow[1]) << 8 | ch(s.glow[2]);
}

// its hover picture at the glow's value, or without one the picture again added in the glow colour.
void ao_button(Game& g, DrawList& list, const ClassicSystem& s, int row, double px, double py, int a, bool selected,
               const ClassicGlow& glow) {
    const ClassicButton& b = s.row(row);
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
bool ao_button_hit(Game& g, const ClassicSystem& s, int row, double px, double py, double mx, double my) {
    const ClassicButton& b = s.row(row);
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

void ClassicScrollBar::draw_parfait(Game& g, DrawList& list, const ClassicSystem& s, int pos) const {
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


// with the system sound 0 on entering.
void hover_glows(Game& g, ClassicGlow* glows, int first, int count, int row) {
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
std::map<int, ClassicGlow> g_bar_glows;
} // namespace

double aozora_bar_x(Game& g, int kind) {
    const ClassicSystem& s = ao_system(g);
    return kind == 0 ? s.control_bar_x : kind == 1 ? s.system_bar_x : s.auto_bar_x;
}

std::string aozora_button_help(Game& g, int row) { return ao_system(g).row(row).help; }

void aozora_bar_step(Game& g, std::initializer_list<int> hovered) {
    const ClassicSystem& s = ao_system(g);
    for (int kind = 0; kind < 3; ++kind) {
        int last = (kind == 0 && s.parfait) ? 10 : (kind == 2 ? 30 : kBarLast[kind]);
        for (int r = kBarFirst[kind]; r <= last; ++r) {
            ClassicGlow& gl = g_bar_glows[r];
            if (r == 30) gl.top = 0x80;
            else if (s.parfait) gl.parfait();
            gl.hover(std::find(hovered.begin(), hovered.end(), r) != hovered.end());
            gl.step();
        }
    }
}

void aozora_draw_bar(Game& g, DrawList& list, int kind, double c, bool pinned, int speed) {
    const ClassicSystem& s = ao_system(g);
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
            const ClassicButton& b = s.row(30);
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
        const ClassicButton& b = s.row(30);
        double kx = x + b.x + b.anim[2] * std::clamp(speed, 0, 32) / 32, ky = y + b.y;
        draw_ani(g, list, b.ani, b.anim[0], 0, kx, ky);
        draw_ani(g, list, b.ani, b.anim[0], 0, kx, ky, 1, 0x2000, glow_of(s, g_bar_glows[30].value()));
    }
}

int aozora_bar_row_at(Game& g, int kind, double c, double px, double py) {
    const ClassicSystem& s = ao_system(g);
    double x = aozora_bar_x(g, kind), y = H - s.bw * c;
    int last = (kind == 0 && s.parfait) ? 10 : kBarLast[kind];
    for (int r = kBarFirst[kind]; r <= last; ++r)
        if (ao_button_hit(g, s, r, x, y, px, py)) return r;
    if (kind == 2) { // 0x42db30: 6 px either side of the track, 12 above and below its line
        const ClassicButton& b = s.row(30);
        double sx = x + b.x, sy = y + b.y;
        if (px >= sx - 6 && px < sx + b.anim[2] + 6 && py >= sy - 12 && py < sy + 12) return 30;
    }
    return -1;
}

int aozora_bar_speed_at(Game& g, double c, double px) {
    (void)c;
    const ClassicSystem& s = ao_system(g);
    const ClassicButton& b = s.row(30);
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
    const ClassicSystem& s = ao_system(g);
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
