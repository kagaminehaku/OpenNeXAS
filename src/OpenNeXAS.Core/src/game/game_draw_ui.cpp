#include "game/game_internal.h"
#include "baldr_mode_bar.h"
#include <array>
#include <cstdio>

namespace nexas {

// The message window and its name are group 0x10 objects (CNameWindow +0x94 = 0x10, 0x45f140),
// moved by the screen shake's second offset (0x57eed0 / 0x57eecc, flag 0x2000; 0x47dd7b).
void Game::draw_message(DrawList& list) {
    size_t first = list.items.size();
    draw_message_items(list);
    float dx = static_cast<float>(exe_shake_.win_x), dy = static_cast<float>(exe_shake_.win_y);
    if (dx == 0 && dy == 0) return;
    for (size_t i = first; i < list.items.size(); ++i) {
        list.items[i].x += dx, list.items[i].y += dy;
        list.items[i].ox += dx, list.items[i].oy += dy;
        for (int c = 0; c < 4; ++c) list.items[i].quad[c * 2] += dx, list.items[i].quad[c * 2 + 1] += dy;
    }
}

void Game::draw_message_items(DrawList& list) {
    const SceneState& scene = engine_.scene();
    if (window_hidden_ || backlog_open_) return;

    // Parfait CMessageWindow (0x41ff40): arg0 != 0 unconditionally uses simple frame 1 at alpha 0xc0 (75%)
    // without window_opacity; normal frame 0 and NameWindow draw at 100% alpha.
    bool is_parfait = profile().generation == Generation::Parfait;
    bool is_aozora = profile().generation == Generation::Aozora;
    bool is_classic = is_aozora || is_parfait;
    bool simple = is_parfait ? scene.window_plain : (settings_.option(Settings::SimpleCgWindowRow) == 1 && scene.window_plain);
    const GameProfile::Layout& l = layout();
    double wx = l.window_x, wy = l.window_y;
    // The frame at its fade × ウィンドウの不透明度 / 32 (0x468a40, blit 0x80); a closing window
    // only fades its frame.
    double frame_alpha = is_parfait ? window_fade_.at(now_) * (simple ? (0xc0 / 256.0) : 1.0)
                                    : window_fade_.at(now_) * settings_.window_opacity;
    double name_frame_alpha = is_parfait ? window_fade_.at(now_) : frame_alpha;
    bool window = scene.window_visible;
    auto draw_msg_frame = [&](double alpha) {
        if (!is_classic) {
            // Drawn with blit 0x80 of its own, so CAnime 0x52a330 ignores the part's alpha (0
            // for both window frames in Interface.spm); only a caller blit of 0 takes the part's.
            draw_frame_blit(list, interface_frame(profile().ui_number(simple ? 115 : 114, simple ? 1 : 0)), wx, wy, 0x80, 0, alpha);
        } else {
            int f = spm_frame("MessageWindow.ani", simple ? 1 : 0);
            if (f < 0 && simple) f = 1; // Parfait MessageWindow.ani keeps frame 0/1 under a single animation
            if (f >= 0) draw_spm(list, "MessageWindow.ani", f, wx, wy, alpha);
            else if (AssetRef mb = engine_.find("MessageBox.png", {"System"}); mb.valid()) {
                int mw = 0, mh = 0;
                if (engine_.size_of(mb, mw, mh)) draw_texture(list, {mb.archive, mb.file, false, {}}, wx, wy, mw, mh, alpha);
            }
        }
    };
    if (!window && !window_fade_.done(now_)) draw_msg_frame(frame_alpha);
    const MessageText& m = scene.message;
    if (!window && m.text.empty()) return;
    // The text box: the window + columns 119 / 120, 121 wide (0x43a5d8); a message shown with no
    // window open has its text alone, made at (20, 200), 760 wide, then moved to y 280 less half
    // its surface's height (0x43ab88, 0x43ac39; surface height at 0x46b16f: extent + row_inset +
    // shadow + 2 × outline + 16; once in マジこい！, ACT_A_OP line 23548).
    double box_x = window ? wx + l.text_x : scene.plain_x, box_y = window ? wy + l.text_y : scene.plain_y;
    if (!window) {
        TextStyle s;
        s.max_row_width = 760;
        s.char_width = l.font_width + l.font_spacing;
        s.font_size = l.font_height;
        s.row_pitch = l.font_height + l.line_gap;
        s.kinsoku = l.kinsoku, s.hang_indent = l.hang_indent;
        s.parfait_wrap = is_parfait;
        s.aozora_wrap = is_aozora;
        if (is_aozora) { s.ruby_w = l.ruby_width; s.ruby_h = l.ruby_height; s.ruby_gap = l.ruby_gap; }
        else if (MessageText::exe_codes()) {
            s.ruby_w = profile().ui_number(448, 10);
            s.ruby_h = profile().ui_number(449, 10);
            s.ruby_gap = profile().ui_number(450, 0);
            s.baldr_ruby = profile().is_baldr_sky();
        }
        double bottom = 0;
        for (const auto& run : layout_text(m.text, m.sizes, s, m.rubies.empty() ? nullptr : &m.rubies))
            bottom = std::max(bottom, run.y + run.h);
        int outline_px = std::clamp(settings_.option(144), 0, 2);
        int shadow_px = std::clamp(settings_.option(147), 0, 2);
        int surface_h = static_cast<int>(bottom) + l.row_inset + shadow_px + 2 * outline_px + 16;
        box_y = 280 - surface_h / 2;
    }
    // The first row's top (box + column 122), and the glyphs inside their cell.
    double row_top = box_y + l.row_inset;
    double text_x = box_x, text_y = row_top + GlyphTop;
    bool has_face = false;
    if (window) {
        draw_msg_frame(frame_alpha);
        // EXE A-1 0x4cfa20 / 0x4cfba0: System.dat col 172 (-1 always hide, 1 follow Config row 222 [0x67c6c4],
        // 2 always show) suppresses CFace when an active CStand shares Stand.dat[row].col[0].
        bool suppress_face = false;
        if (profile().generation == Generation::MajikoiA) {
            int policy = profile().number(172, 1);
            if (policy == -1 || (policy != 2 && settings_.option(3222) == 0))
                suppress_face = engine_.face_has_matching_stand();
        }
        AssetRef face = suppress_face ? AssetRef{} : engine_.face();
        int fw, fh;
        if (face.valid() && engine_.size_of(face, fw, fh)) {
            has_face = true;
            double f_alpha = is_parfait ? (face_alpha_ / 256.0) * window_fade_.at(now_) : 1.0;
            if (is_classic) {
                // Aozora CFace (0x40eca0) & Parfait CFace (0x410940): 1 px black border around the face box.
                DrawItem& border = list.add(DrawKind::Fill);
                border.x = static_cast<float>(wx + l.face_x - 1), border.y = static_cast<float>(wy + l.face_y - 1);
                border.w = static_cast<float>(fw + 2), border.h = static_cast<float>(fh + 2);
                border.color = 0xFF000000u;
                border.opacity = static_cast<float>(is_parfait ? f_alpha : frame_alpha);
            }
            if (profile().generation == Generation::Majikoi) // what is behind it (0x45d5eb)
                if (int frame = profile().ui_number(131, -1); frame >= 0)
                    draw_frame_blit(list, interface_frame(frame), wx + l.face_x, wy + l.face_y, 0x80, 0, f_alpha);
            draw_texture(list, {face.archive, face.file, false, {}}, wx + l.face_x, wy + l.face_y, fw, fh, f_alpha);
        }
    }

    int pf_deco = settings_.option(144) > 0 ? 1 : settings_.option(147) > 0 ? 0 : 2; // [0xe9aef0] / [0xa8692c]
    TextStyle style;
    style.max_row_width = window ? l.text_width : scene.plain_width;
    style.char_width = l.font_width + l.font_spacing;
    style.font_size = l.font_height;
    style.row_pitch = l.font_height + l.line_gap;
    style.kinsoku = l.kinsoku, style.hang_indent = l.hang_indent; // message types 1 / 2
    style.parfait_wrap = is_parfait;
    style.aozora_wrap = is_aozora;
    style.parfait_shadow = is_parfait;
    style.aozora_shadow = is_aozora;
    style.parfait_deco = pf_deco;
    if (is_parfait) {
        // Parfait.exe DAT_00e9a6bc (Config 0xc5/0xc6): Bold defaults OFF (0).
        auto bit = settings_.options.find(0x40000 + 0xa6bc);
        style.bold = (bit != settings_.options.end() && bit->second != 0);
    } else if (is_aozora) {
        // Aozora.exe DAT_00a86880 (Config rows 111/112): Bold defaults OFF (0).
        auto bit = settings_.options.find(0x10880);
        style.bold = (bit != settings_.options.end() && bit->second != 0);
    }
    if (is_aozora) {
        style.ruby_w = l.ruby_width;
        style.ruby_h = l.ruby_height;
        style.ruby_gap = l.ruby_gap;
    } else if (MessageText::exe_codes()) { // ruby size group, System.dat 448-450
        style.ruby_w = profile().ui_number(448, 10);
        style.ruby_h = profile().ui_number(449, 10);
        style.ruby_gap = profile().ui_number(450, 0);
        style.baldr_ruby = profile().is_baldr_sky(); // Dive1 0x5e408e atomic @r span
    }
    int msg_char = (is_classic && m.color_override >= 0) ? m.color_override : scene.speaker_char;
    apply_text_gradient(style, char_font_colour(msg_char));
    int visible = typing_ ? shown_chars_ : static_cast<int>(m.text.size());
    // The lines need the window: 0x43a215 asks for one that is wholly there (+0x90 = 2).
    if (!m.text.empty() && (is_parfait ? window : (window || is_aozora) && settings_.option(Settings::UnderlineRow) == 0)) {
        // MessageLine (Interface frame 2, column 116) 2 below the row's glyphs, i.e. the cell's
        // bottom + 2 (0x43a242 → 0x46c660, 0x46c81f).
        // Aozora CMessageLine (0x424490): two 1 px lines across text_width at y + 1 (System.dat +0x554)
        // and (x + 1, y + 2) (+0x560), gated by [0xa868c8] (UnderlineRow == 0).
        // Parfait CMessageLine (0x41fdb0): always drawn when window open, x=152..720 (568 px), y=rowBottom+2,
        // main #004000 alpha 0xc0/256 + shadow #000000 at (+1,+1) alpha 0x60/256.
        std::map<int, double> line_y;
        for (const auto& run : layout_text(m.text, m.sizes, style, m.rubies.empty() ? nullptr : &m.rubies)) {
            if (is_parfait && run.start >= visible) break;
            if (line_y.count(run.row)) continue;
            for (char32_t c : run.text)
                if (c != U' ' && c != U'　') {
                    line_y[run.row] = run.y + run.h;
                    break;
                }
        }
        if (profile().has_aozora_scene()) {
            for (const auto& [r, y] : line_y) {
                DrawItem& sh = list.add(DrawKind::Fill);
                sh.x = static_cast<float>(text_x + 1), sh.y = static_cast<float>(row_top + y + 2);
                sh.w = static_cast<float>(style.max_row_width), sh.h = 1.0f;
                sh.color = l.underline_shadow, sh.opacity = static_cast<float>(frame_alpha);
                DrawItem& ln = list.add(DrawKind::Fill);
                ln.x = static_cast<float>(text_x), ln.y = static_cast<float>(row_top + y + 1);
                ln.w = static_cast<float>(style.max_row_width), ln.h = 1.0f;
                ln.color = l.underline_color, ln.opacity = static_cast<float>(frame_alpha);
            }
        } else if (is_parfait) {
            double wf = window_fade_.at(now_);
            for (const auto& [r, y] : line_y) {
                DrawItem& sh = list.add(DrawKind::Fill);
                sh.x = 153.0f, sh.y = static_cast<float>(row_top + y + 3);
                sh.w = 568.0f, sh.h = 1.0f;
                sh.color = 0xFF000000u, sh.opacity = static_cast<float>((0x60 / 256.0) * wf);
                DrawItem& ln = list.add(DrawKind::Fill);
                ln.x = 152.0f, ln.y = static_cast<float>(row_top + y + 2);
                ln.w = 568.0f, ln.h = 1.0f;
                ln.color = 0xFF004000u, ln.opacity = static_cast<float>((0xc0 / 256.0) * wf);
            }
        } else {
            int ml = interface_frame(profile().ui_number(116, 2));
            for (const auto& [r, y] : line_y) draw_frame(list, ml, text_x, row_top + y + 2);
        }
    }
    // Speaker name (CNameWindow 0x45f140 / 0x45f270 / 0x43a864-0x43aa6f; Aozora 0x41a910:2267 & Parfait 0x41a530:1762
    // hide CNameWindow whenever window_plain != 0 regardless of SimpleCgWindowRow).
    bool show_name = window && !scene.speaker.empty() && (is_classic ? !scene.window_plain : !simple);
    if (show_name) {
        const GameProfile& p = profile();
        if (is_classic) {
            int nf = spm_frame("NameWindow.ani", 0);
            if (nf >= 0) draw_spm(list, "NameWindow.ani", nf, l.name_x, l.name_y, name_frame_alpha);
            TextStyle ns;
            int nw = is_aozora ? l.name_font_width : l.font_width;
            int nh = is_aozora ? l.name_font_height : l.font_height;
            int nsp = is_aozora ? l.name_font_spacing : l.font_spacing;
            ns.char_width = nw + nsp;
            ns.font_size = nh;
            ns.row_pitch = nh;
            ns.max_row_width = l.text_width;
            ns.parfait_shadow = is_parfait;
            ns.aozora_shadow = is_aozora;
            ns.parfait_deco = pf_deco;
            ns.bold = style.bold;
            apply_text_gradient(ns, char_font_colour(scene.speaker_char));
            int bytes = 0;
            for (char32_t ch : utf8_to_utf32(scene.speaker)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
            double nx = l.name_x + l.name_text_x - (bytes * nw) / 4.0;
            double ny = l.name_y + l.name_text_y - ns.font_size / 2.0;
            draw_text(list, scene.speaker, ns, nx, ny + GlyphTop);
        } else {
        double nw_x = p.ui_number(has_face ? 140 : 142, 140), nw_y = p.ui_number(has_face ? 141 : 143, 410);
        if (int nf = p.ui_number(138, -1); nf >= 0) draw_frame(list, interface_frame(nf), nw_x, nw_y, frame_alpha);
        std::string name_text = p.ui_text(34, "") + scene.speaker + p.ui_text(35, "");
        TextStyle ns;
        ns.char_width = p.ui_number(452, 22) + p.ui_number(454, 0);
        ns.font_size = p.ui_number(453, 30);
        ns.row_pitch = ns.font_size + p.ui_number(455, 0);
        ns.max_row_width = l.text_width;
        apply_text_gradient(ns, char_font_colour(scene.speaker_char));
        double nx = nw_x + p.ui_number(has_face ? 146 : 148, 46);
        double ny = nw_y + p.ui_number(has_face ? 147 : 149, 26);
        if (p.ui_number(has_face ? 144 : 145, 0) != 0) {
            int bytes = 0;
            for (char32_t ch : utf8_to_utf32(name_text)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
            nx -= (bytes * p.ui_number(452, 22)) / 4;
            ny -= ns.font_size / 2;
        }
        draw_text(list, name_text, ns, nx, ny + GlyphTop);
        }
    }
    if (!m.hidden) {
        // Parfait 0x4267e0:157-159 / Aozora 0x4313e0:2947: windowless message sets centring on.
        style.centered = m.centered || (is_classic && !window);
        style.center_from = m.center_from;
        if (m.outline_override >= 0) style.outline = m.outline_override;
        // マジこい！ @fNN (0x467380) and Aozora/Parfait default 6 frames / per-glyph @fNN (0x4313e0 / 0x4267e0):
        // each glyph fades in over its own fade_frames from when it shows; do not snap final glyphs when typing ends naturally.
        std::vector<float> alphas;
        bool want_fade = is_classic
            ? (!typing_forced_done_ && !typing_read_at_once_ && !fast() && !char_times_.empty())
            : (MessageText::exe_codes() && m.fade_override > 1 && typing_);
        if (want_fade) {
            int def_fade = profile().rules.default_glyph_fade_frames > 0 ? profile().rules.default_glyph_fade_frames : m.fade_override;
            bool any_fading = false;
            alphas.assign(m.text.size(), 1.0f);
            for (size_t i = m.shown_before; i < m.text.size() && i < char_times_.size(); ++i) {
                int ff = (i < m.fade_overrides.size() && m.fade_overrides[i] > 0) ? m.fade_overrides[i] : def_fade;
                if (ff <= 1) continue;
                double fade_ms = ff * 1000.0 / 60.0;
                float a = static_cast<float>(std::clamp((now_ - type_start_ - char_times_[i]) / fade_ms, 0.0, 1.0));
                alphas[i] = a;
                if (a < 0.999f) any_fading = true;
            }
            if (!any_fading) alphas.clear();
        }
        // Per-glyph @iNN colour overrides (Aozora 0x430560:2373 / Parfait 0x427080:621; BALDR SKY
        // Dive1 0x5e37fa reads packed RGB from 0x9d3810[char_row] into glyph +0x114, including
        // @k + append_message). Existing char_font_colour resolves Char.dat col 1 -> FontColor RGB.
        std::vector<GlyphColor> gcolors;
        if ((is_classic || profile().is_baldr_sky()) && !m.color_overrides.empty()) {
            gcolors.resize(m.text.size());
            for (size_t i = 0; i < m.text.size(); ++i) {
                int cid = (i < m.color_overrides.size() && m.color_overrides[i] >= 0) ? m.color_overrides[i]
                                                                                      : scene.speaker_char;
                TextStyle tmp = style;
                apply_text_gradient(tmp, char_font_colour(cid));
                gcolors[i] = {tmp.top, tmp.bottom};
            }
        }
        draw_text(list, m.text, m.sizes, style, text_x, text_y, visible, 1, 0, m.rubies.empty() ? nullptr : &m.rubies,
                  alphas.empty() ? nullptr : &alphas, gcolors.empty() ? nullptr : &gcolors);
    }
    if (!window) return;

    // The click-wait icon (0x45efe0) at the window + columns 126 / 127 with its own alpha; the read
    // mark on a line read before at the window + 129 / 130 with the window's opacity (+0x90).
    // Aozora CModeIcon (0x424c30): MessageIcon.ani anim 0/1 click-wait, anim 2 @p/unvoiced-@t mark, anim 3 read mark.
    bool read = scene.message_was_read;
    if (wait_icon_.alpha > 0 && !(is_classic && auto_) && !(profile().is_parfait_remake() && settings_.option(1207) != 0)) {
        if (is_classic) {
            int wf = spm_frame("MessageIcon.ani", read ? 1 : 0, wait_icon_.ticks[read ? 1 : 0]);
            if (wf >= 0) draw_spm(list, "MessageIcon.ani", wf, wx + l.wait_anim_x, wy + l.wait_anim_y, wait_icon_.alpha / 256.0);
        } else {
            draw_interface_anim(list, read ? l.wait_anim_read : l.wait_anim, wait_icon_.ticks[read ? 1 : 0],
                                wx + l.wait_anim_x, wy + l.wait_anim_y, wait_icon_.alpha / 256.0);
        }
    }
    if (is_classic && !auto_ && typing_ && hold_since_ >= 0 && !hold_voice_ && visible > 0) {
        // Aozora CModeIcon (0x424c30) & Parfait (0x42041d/0x420552): MessageIcon.ani anim 2 pulsing 0<->256 by +-8/frame.
        int64_t f = (now_ - hold_since_) * 60 / 1000;
        int phase = static_cast<int>((f * 8) % 512);
        double pulse = (phase <= 256 ? phase : 512 - phase) / 256.0;
        auto runs = layout_text(m.text, m.sizes, style, m.rubies.empty() ? nullptr : &m.rubies);
        double lx = text_x, ly = text_y + style.font_size;
        for (const auto& run : runs) {
            if (run.start >= visible) break;
            int cnt = std::min(static_cast<int>(run.text.size()), visible - run.start);
            double rx = run.x;
            for (int k = 0; k < cnt; ++k) {
                char32_t ch = run.text[k];
                rx += (ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) || ch == 0xA5 || ch == 0x203E) ? run.w / 2 : run.w;
            }
            lx = text_x + rx;
            ly = text_y + run.y + run.h;
        }
        int pf = spm_frame("MessageIcon.ani", 2, 0);
        // Parfait frame 6 already embeds dest y = -21..0; Aozora's needs -21 offset.
        if (pf >= 0) draw_spm(list, "MessageIcon.ani", pf, lx, is_parfait ? ly : (ly - 21), pulse);
    }
    if (is_parfait) {
        // Parfait ModeIcon.ani anim 2 (0x420475 / 0x4205c3): read mark at MsgWin + (0x2c6, 0) = (710, 0).
        if (read_mark_alpha_ > 0) {
            int rf = spm_frame("ModeIcon.ani", 2, 0);
            if (rf >= 0) draw_spm(list, "ModeIcon.ani", rf, wx + 710, wy, read_mark_alpha_ / 256.0);
        }
    } else if (read) {
        if (is_aozora) {
            int rf = spm_frame("MessageIcon.ani", 3, 0);
            if (rf >= 0) draw_spm(list, "MessageIcon.ani", rf, wx + l.wait_icon_x, wy + l.wait_icon_y, frame_alpha);
        } else {
            draw_interface_anim(list, l.read_mark_anim, 0, wx + l.wait_icon_x, wy + l.wait_icon_y, settings_.window_opacity);
        }
    }

    // Auto / skip mode bar (see mode_bar): the bar, its pin and close buttons, and the speed
    // slider's knob on its track.
    if (mode_slide_ > 0) {
        bool was_skip = skip_;
        skip_ = mode_bar_skip_; // the bar sliding out keeps its kind
        ModeBar b = mode_bar();
        skip_ = was_skip;
        double c = static_cast<double>(mode_slide_) / BarFrames();
        b.y += b.height * (1 - c);
        if (!profile().is_majikoi_family()) aozora_draw_bar(*this, list, 2, c, mode_bar_pinned_[0], settings_.auto_speed);
    }
    if (mode_slide_ > 0 && profile().is_majikoi_family()) {
        bool was_skip = skip_;
        skip_ = mode_bar_skip_;
        ModeBar b = mode_bar();
        skip_ = was_skip;
        double c = static_cast<double>(mode_slide_) / BarFrames();
        b.y += b.height * (1 - c);
        draw_frame(list, b.frame, b.x, b.y, c);
        if (profile().is_baldr_sky()) {
            baldr_mode_bar::draw_buttons(*this, list, b.x, b.y, c, mode_bar_skip_,
                                         mode_bar_pinned_[mode_bar_skip_ ? 1 : 0]);
        } else {
            for (int row : {b.row, b.row + 1}) {
                Json d = button_def(row);
                if (profile().is_majikoi_family())
                    bar_exe_button(row).draw(*this, list, b.x + d["X"].as_double(), b.y + d["Y"].as_double(),
                                             row != b.row || mode_bar_pinned_[mode_bar_skip_ ? 1 : 0], static_cast<int>(256 * c));
                else
                    draw_frame(list, d["On"].as_int(-1), b.x + d["X"].as_double(), b.y + d["Y"].as_double(), c);
            }
        }
        Json slider = button_def(b.row + 2);
        // Rows 32 / 35: the auto speed (0..32) or the skip speed (0..8).
        double speed = mode_bar_skip_ ? settings_.skip_speed / 8.0 : settings_.auto_speed / 32.0;
        draw_frame(list, slider["On"].as_int(-1), b.x + slider["X"].as_double() + std::clamp(speed, 0.0, 1.0) * slider["Width"].as_double(),
                   b.y + slider["Y"].as_double(), c);
    }
    if (control_slide_ > 0) {
        int cb_bg = profile().is_majikoi_family() ? interface_frame(profile().ui_number(186, 32)) : 52;
        draw_bar(list, control_bar_x(), cb_bg, active_control_buttons(), bar_hover_, static_cast<double>(control_slide_) / BarFrames());
    }
}

int Game::virtual_frame_for(const std::string& file, int frame, const std::string& mask_file, bool keyed) {
    VirtualFrameKey key{file, frame, mask_file, keyed};
    if (auto it = virtual_frame_ids_.find(key); it != virtual_frame_ids_.end()) return it->second;

    std::vector<Engine::Piece> pieces;
    if (frame >= 0) {
        pieces = spm_pieces(file, frame);
    } else {
        AssetRef ref = engine_.find(file, {"System", "Visual", "Bg"});
        int w = 0, h = 0;
        if (ref.valid() && engine_.size_of(ref, w, h) && w > 0 && h > 0) {
            Engine::Piece p;
            p.ref = ref;
            p.sx = 0; p.sy = 0; p.sw = w; p.sh = h;
            p.dx = 0; p.dy = 0; p.dw = w; p.dh = h;
            if (!mask_file.empty()) p.mask = engine_.find(mask_file, {"System", "Visual", "Bg"});
            p.keyed = keyed && !p.mask.valid();
            pieces.push_back(std::move(p));
        }
    }
    if (pieces.empty()) return -1;
    int id = next_virtual_frame_++;
    virtual_frame_ids_[key] = id;
    frame_pieces_[id] = std::move(pieces);
    return id;
}

int Game::resolve_legacy_interface(int anim, int64_t ticks) {
    if (profile().is_majikoi_family()) return -1;
    const auto& p = profile();
    const auto& l = p.layout;

    // Choices (SelectMenu.ani: 0..2 normal box L/M/R, 3..5 hover glow L/M/R)
    for (int k = 0; k < 6; ++k) {
        if (anim == p.number(245 + k, 80 + k))
            return virtual_frame_for("SelectMenu.ani", k);
    }

    // TitleBar banners (Save, Load, Config, CG, Music, Replay, Event)
    for (int k = 0; k < 7; ++k) {
        if (anim == p.number(237 + k, 72 + k))
            return virtual_frame_for("TitleBar.ani", k);
    }

    // ScrollBar (Aozora: 0..2 track, 3..5 thumb T/M/B, 6..7 arrows; Parfait: 0 track, 1..3 thumb T/M/B, 4..5 arrows)
    if (const SpmFile* sb = engine_.load_spm("ScrollBar.ani"); sb && !sb->frames.empty()) {
        bool aoz = sb->frames.size() >= 8;
        if (anim == p.number(180, 26)) return virtual_frame_for("ScrollBar.ani", aoz ? 1 : 0);
        if (anim == p.number(181, 27)) return virtual_frame_for("ScrollBar.ani", aoz ? 3 : 1);
        if (anim == p.number(182, 28)) return virtual_frame_for("ScrollBar.ani", aoz ? 4 : 2);
        if (anim == p.number(183, 29)) return virtual_frame_for("ScrollBar.ani", aoz ? 5 : 3);
        if (anim == p.number(184, 30)) return virtual_frame_for("ScrollBar.ani", aoz ? 6 : 4);
        if (anim == p.number(185, 31)) return virtual_frame_for("ScrollBar.ani", aoz ? 7 : 5);
    }

    // Backlog box & voice button (BackLog.ani)
    if (const SpmFile* bl = engine_.load_spm("BackLog.ani"); bl && bl->frames.size() >= 11) {
        if (anim == l.backlog_top_anim || anim == l.backlog_cursor_top_anim)
            return virtual_frame_for("BackLog.ani", 0);
        if (anim == l.backlog_middle_anim || anim == l.backlog_cursor_middle_anim)
            return virtual_frame_for("BackLog.ani", profile().rules.backlog_middle_frame);
        if (anim == l.backlog_bottom_anim || anim == l.backlog_cursor_bottom_anim)
            return virtual_frame_for("BackLog.ani", profile().rules.backlog_bottom_frame);
        if (anim == l.backlog_voice_anim) {
            bool is_parfait = profile().generation == Generation::Parfait;
            int f = spm_frame("BackLog.ani", is_parfait ? 1 : 3, ticks);
            return virtual_frame_for("BackLog.ani", f >= 0 ? f : (is_parfait ? 7 : 3));
        }
    }

    // Save/Load slot panels (Aozora SaveMenu.ani 0/1; Parfait SaveMenu.bmp + -msk.fil)
    if (anim == p.number(203, 42) || anim == p.number(204, 43)) {
        bool prot = anim == p.number(204, 43);
        int f = virtual_frame_for("SaveMenu.ani", prot ? 1 : 0);
        if (f >= 0) return f;
        return virtual_frame_for("SaveMenu.bmp", -1, "SaveMenu-msk.fil");
    }

    // Save/Load slot numbers (SaveMenuNo.ani 0..9 / 10..19)
    for (int d = 0; d < 10; ++d) {
        if (anim == p.number(205 + d, 44 + d)) return virtual_frame_for("SaveMenuNo.ani", d);
        if (anim == p.number(215 + d, 54 + d)) return virtual_frame_for("SaveMenuNo.ani", 10 + d);
    }

    // AUTO label (SaveMenuNo.ani frame 20), NEW icon (NewIcon.ani frame 0) & NoData
    if (anim == p.number(225, 64)) return virtual_frame_for("SaveMenuNo.ani", 20);
    if (anim == p.number(227, 66)) return virtual_frame_for("NewIcon.ani", 0);
    if (anim == p.number(228, 67)) return virtual_frame_for("NoData.bmp", -1);

    // HelpChip 9-slice popup box (HelpChip.ani 0..8)
    for (int k = 0; k < 9; ++k) {
        if (anim == p.number(251 + k, 86 + k))
            return virtual_frame_for("HelpChip.ani", k);
    }

    // TabBar (Save/Load = frame 1, Config = frame 0)
    if (anim == p.number(201, 37)) return virtual_frame_for("TabBar.ani", 1);
    if (anim == p.number(202, 38)) return virtual_frame_for("TabBar.ani", 0);

    // SaveBar, ControlBar & SystemBar backgrounds
    if (anim == p.number(188, 33)) {
        int f = virtual_frame_for("SaveBar.png", -1);
        return f >= 0 ? f : virtual_frame_for("SaveBar.bmp", -1, "SaveBar-msk.fil");
    }
    if (anim == 52) {
        int f = virtual_frame_for("ControlBar.png", -1);
        return f >= 0 ? f : virtual_frame_for("ControlBar.bmp", -1, "ControlBar-msk.fil");
    }
    if (anim == 54) {
        int f = virtual_frame_for("SystemBar.png", -1);
        return f >= 0 ? f : virtual_frame_for("SystemBar.bmp", -1, "SystemBar-msk.fil");
    }

    // ConfirmWindow (Parfait CheckWindow1..4.bmp + -msk.fil; Aozora CheckWindow01..06.png)
    for (int t = 0; t < 9; ++t) {
        if (anim == p.number(154 + t, 9 + t)) {
            if (profile().generation == Generation::Parfait) {
                // Parfait CheckWindow (0x406b75..0x406c58): 0=save (1), 1=load (2), 7=title (3), 8=quit (4).
                int idx = (t == 0) ? 1 : (t == 1) ? 2 : (t == 7) ? 3 : 4;
                char bmp[32], msk[32];
                snprintf(bmp, sizeof(bmp), "CheckWindow%d.bmp", idx);
                snprintf(msk, sizeof(msk), "CheckWindow%d-msk.fil", idx);
                return virtual_frame_for(bmp, -1, msk);
            } else {
                // Aozora CCheckWindow (0x4041a0): 0=Save(1), 1=Load(2), 5=PrevChoice(3), 6=NextChoice(4), 7=Title(5), 8=Exit(6).
                int idx = (t == 0) ? 1 : (t == 1) ? 2 : (t == 5) ? 3 : (t == 6) ? 4 : (t == 7) ? 5 : 6;
                char png[32];
                snprintf(png, sizeof(png), "CheckWindow%02d.png", idx);
                return virtual_frame_for(png, -1);
            }
        }
    }

    // ConfigMenu page backgrounds (Aozora ConfigMenu01..04.png; Parfait single tall ConfigMenu.bmp on page 0)
    for (int page = 0; page < 4; ++page) {
        if (anim == p.number(233 + page, 68 + page)) {
            char png[32];
            snprintf(png, sizeof(png), "ConfigMenu%02d.png", page + 1);
            int f = virtual_frame_for(png, -1);
            if (f >= 0) return f;
            return page == 0 ? virtual_frame_for("ConfigMenu.bmp", -1) : -1;
        }
    }

    // Extras mode item boxes: CG (231), Replay (233), Music (235), Event (236)
    if (anim == p.number(268, 231) || anim == p.number(270, 233)) {
        int f = virtual_frame_for("ExtraModeCGThumbnail.png", -1);
        return f >= 0 ? f : virtual_frame_for("ExtraModeCGThumbnail.bmp", -1);
    }
    if (anim == p.number(272, 235)) {
        int f = virtual_frame_for("ExtraModeBGMThumbnail.png", -1);
        return f >= 0 ? f : virtual_frame_for("ExtraModeBGMThumbnail.bmp", -1, "ExtraModeBGMThumbnail-msk.fil");
    }
    if (anim == p.number(273, 236)) {
        return virtual_frame_for("ExtraModeEventThumbnail.png", -1);
    }

    return -1;
}

// BALDR SKY's CTitleBar (Dive2 0x447890) puts its bar together from TitleBar.spm: the bar (0), the sign (6), three arrows
// (7) and the name of the menu (9: save, load, config, CG, music, replay, event). The places are those of the finished
// bars in Core Defender's TitleBar.png; the parts slide in there in the exe, which is not done.
int Game::baldr_title_bar(int type) {
    const std::string key = "titlebar.spm#" + std::to_string(type);
    if (auto it = virtual_frame_ids_.find({key, 0, "", false}); it != virtual_frame_ids_.end()) return it->second;
    std::vector<Engine::Piece> pieces;
    auto put = [&](int anim, double x, double y) {
        const int frame = spm_frame("titlebar.spm", anim, 0);
        double x0, y0, x1, y1;
        if (frame < 0 || !spm_rect("titlebar.spm", frame, x0, y0, x1, y1)) return;
        for (Engine::Piece p : spm_pieces("titlebar.spm", frame)) {
            p.dx += x - x0, p.dy += y - y0;
            pieces.push_back(std::move(p));
        }
    };
    put(0, 0, 0);
    if (!pieces.empty()) {
        put(6, 6, 6);
        for (int k = 0; k < 3; ++k) put(7, 24 + 4 * k, 10);
        put(9 + type, 40, 10);
    }
    const int id = pieces.empty() ? -1 : next_virtual_frame_++;
    virtual_frame_ids_[{key, 0, "", false}] = id;
    if (id >= 0) frame_pieces_[id] = std::move(pieces);
    return id;
}

int Game::interface_frame(int anim, int64_t ticks) {
    if (profile().is_baldr_sky() && anim > 0)
        for (int k = 0; k < 7; ++k)
            if (anim == profile().ui_number(237 + k, 72 + k))
                if (const int bar = baldr_title_bar(k); bar >= 0) return bar;
    const SpmAnimation* a = engine_.spm_animation(InterfaceSpm, anim);
    if (a) return a->frame_at(ticks, true);
    return resolve_legacy_interface(anim, ticks);
}

void Game::draw_frame_clipped(DrawList& list, int frame, double x, double y, double clip_top, double clip_bottom,
                              double opacity) {
    for (const auto& p : frame_pieces(frame)) {
        double top = y + p.dy, y0 = std::max(top, clip_top), y1 = std::min(top + p.dh, clip_bottom);
        if (y1 <= y0 || p.dh <= 0) continue;
        double scale = p.sh / p.dh;
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy + (y0 - top) * scale);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>((y1 - y0) * scale);
        item.x = static_cast<float>(x + p.dx); item.y = static_cast<float>(y0);
        item.w = static_cast<float>(p.dw); item.h = static_cast<float>(y1 - y0);
        item.opacity = static_cast<float>(opacity);
    }
}

// An entry's box as 0x465a10 draws it: the middle frame repeated down from below the top frame to
// above the bottom frame, the last copy cut there (a clip rectangle, 0x465b92), then the top and
// bottom frames.
void Game::draw_backlog_box(DrawList& list, int top, int middle, int bottom, double y, double height, double opacity, double x) {
    double tw, th, mw, mh, bw, bh;
    frame_size(top, tw, th);
    frame_size(middle, mw, mh);
    frame_size(bottom, bw, bh);
    double from = y + th, to = y + height - bh;
    if (mh > 0)
        for (double ty = from; ty < to; ty += mh) draw_frame_clipped(list, middle, x, ty, from, to, opacity);
    draw_frame(list, top, x, y, opacity);
    draw_frame(list, bottom, x, to, opacity);
}

// The system-screen backdrop (0x45ed10): colour from sliders 86-88 ([0x632acc-0x632ad4], default
// System.dat columns 19-21), then Interlace.png, each at sliders 90-91 ([0x632ad8-0x632adc],
// default columns 22-23) × 8 × the counter (0x41e050: alpha × pos / frames).
void Game::draw_backdrop(DrawList& list) {
    if (backdrop_ <= 0) return;
    int back = backdrop_frames();
    auto rgb = [&](int row) {
        int v = static_cast<int>(std::lround(settings_.slider(row) * 16));
        return static_cast<uint32_t>(std::clamp(v * 16, 0, 255));
    };
    int back_alpha = static_cast<int>(std::lround(settings_.slider(90) * 32));
    int interlace_alpha_cfg = static_cast<int>(std::lround(settings_.slider(91) * 32));
    int fill_alpha = back_alpha * 8 * backdrop_ / back;
    if (fill_alpha > 0)
        fill(list, 0, 0, ScreenWidth, ScreenHeight,
             static_cast<uint32_t>(std::min(fill_alpha, 255)) << 24 | rgb(86) << 16 | rgb(87) << 8 | rgb(88));
    int interlace_alpha = interlace_alpha_cfg * 8 * backdrop_ / back;
    if (AssetRef il = engine_.find("Interlace.png", {"System"}); il.valid() && interlace_alpha > 0)
        draw_texture(list, {il.archive, il.file, false, {}}, 0, 0, ScreenWidth, ScreenHeight, interlace_alpha / 256.0);
    if (AssetRef paper = engine_.menu_wallpaper(wallpaper_); paper.valid())
        draw_texture(list, {paper.archive, paper.file, false, {}}, 0, 0, ScreenWidth, ScreenHeight, static_cast<double>(backdrop_) / back);
}

void Game::draw_backlog(DrawList& list) {
    auto draw_bar = [&] {
        if (backlog_bar_)
            backlog_bar_->draw(list, static_cast<double>(backlog_bar_slide_) / ScrollBar::SlideFrames(),
                               backlog_bar_pulse_ + ScrollBar::SlideFrames());
    };
    if (!backlog_shown_) {
        draw_bar();
        return;
    }
    const GameProfile::Layout& l = layout();
    // The entries' box and voice icon at the entry's counter; the pointer box at its own counter
    // (0x465a10). The text is its own CString (0x469820), drawn at its counter × 256 / 6: up a
    // frame after it is made (state 3), down after the backlog closes (state 6).
    int fade = backlog_entry_frames();
    double opacity = static_cast<double>(256 * backlog_fade_ / fade) / 256;
    double text_opacity = static_cast<double>(256 * backlog_text_fade_ / BacklogTextFrames) / 256;
    TextStyle style = backlog_style(l);
    // Each entry steps its voice icon's animation once when made and once a frame after (0x4659df).
    int64_t ticks = now_ * 60 / 1000 - backlog_opened_frame_ + 1;
    for (size_t i = 0; i < backlog_.size(); ++i) {
        const auto& e = backlog_[i];
        double y = e.y - backlog_scroll_;
        if (y >= ScreenHeight || y + e.height < 0) continue; // 0x465a44
        if (profile().is_majikoi_s_family()) {
            // Majikoi S & Majikoi A (EXE A-1 0x4db0a0 / 0x4dc500 / 0x4da770) split backlog into
            // CBackLogVoice (left 135 px, anims 29..34, x = S col 357 / A col 323) and
            // CBackLog text box (right 635 px, anims 35..40, x = S col 368 / A col 334).
            const GameProfile& p = profile();
            double vx = p.s_number(357, 0);
            double bx = p.s_number(368, 135);
            draw_backlog_box(list, interface_frame(p.s_number(349, 29)), interface_frame(p.s_number(350, 30)),
                             interface_frame(p.s_number(351, 31)), y, e.height, opacity, vx);
            draw_backlog_box(list, interface_frame(l.backlog_top_anim), interface_frame(l.backlog_middle_anim),
                             interface_frame(l.backlog_bottom_anim), y, e.height, opacity, bx);
            if (e.cursor > 0) {
                double cop = static_cast<double>(256 * e.cursor / fade) / 256;
                draw_backlog_box(list, interface_frame(p.s_number(352, 32)), interface_frame(p.s_number(353, 33)),
                                 interface_frame(p.s_number(354, 34)), y, e.height, cop, vx);
                draw_backlog_box(list, interface_frame(l.backlog_cursor_top_anim), interface_frame(l.backlog_cursor_middle_anim),
                                 interface_frame(l.backlog_cursor_bottom_anim), y, e.height, cop, bx);
            }
        } else {
            draw_backlog_box(list, interface_frame(l.backlog_top_anim), interface_frame(l.backlog_middle_anim),
                             interface_frame(l.backlog_bottom_anim), y, e.height, opacity);
            if (e.cursor > 0)
                draw_backlog_box(list, interface_frame(l.backlog_cursor_top_anim), interface_frame(l.backlog_cursor_middle_anim),
                                 interface_frame(l.backlog_cursor_bottom_anim), y, e.height,
                                 static_cast<double>(256 * e.cursor / fade) / 256);
        }
        if (!e.voice.empty() && l.backlog_voice_x >= 0) {
            double vy = l.backlog_voice_y < 0 ? std::trunc(e.height / 2) : l.backlog_voice_y;
            draw_frame(list, interface_frame(l.backlog_voice_anim, ticks), l.backlog_voice_x, y + vy, opacity);
        }
        draw_text(list, utf8_to_utf32(e.text), e.sizes, style, l.backlog_text_x, y + 11 + GlyphTop, 1 << 30, text_opacity);
    }
    draw_bar();
}

void Game::draw_overlay(DrawList& list) {
    // 簡易ヘルプ: Aozora uses HelpChip.ani 9-slice with 6-frame zoom/fade and cyan text (0x40ff30 / 0x40fb00).
    if (engine_.is_open() && profile().generation == Generation::Aozora) {
        int ao_deco = settings_.option(144) > 0 ? 1 : settings_.option(147) > 0 ? 0 : 2;
        int gw = layout().aozora_size_groups[9][0] > 0 ? layout().aozora_size_groups[9][0] : 14;
        int gh = layout().aozora_size_groups[9][1] > 0 ? layout().aozora_size_groups[9][1] : 17;
        for (const auto& hc : help_chips_) {
            int c = std::clamp(hc.c, 0, 21);
            bool still = !hc.closing && hc.step == 0;
            int scale = still ? 0x100 : (0x120 - (c << 5) / 21);
            double a = still ? 1.0 : ((c << 8) / 21) / 256.0;
            if (a <= 0) continue;
            screen_ui::info_chip(*this, list, static_cast<int>(hc.x0 + hc.w * 0.5),
                                 static_cast<int>(hc.y0 + hc.h * 0.5), static_cast<int>(hc.w),
                                 static_cast<int>(hc.h), scale, a);
            TextStyle s;
            s.font_size = gh;
            s.char_width = gw;
            s.max_row_width = ScreenWidth;
            s.outline = 0;
            s.gradient = false;
            s.bold = false;
            s.aozora_shadow = true;
            s.parfait_deco = ao_deco;
            s.top = s.bottom = 0xFF00FFFFu; // cyan (CHelpChip::Init 0x40ff30)
            draw_text(list, hc.text, s, hc.x0 + 8.0, hc.y0 + 4.0 + GlyphTop, a);
        }
    } else if (!help_text_.empty()) {
        TextStyle s;
        s.font_size = 16;
        s.char_width = 15;
        s.max_row_width = 760;
        s.outline = 0;
        s.gradient = false;
        s.bold = false;
        s.top = s.bottom = 0xFFFFFFFF;
        double w = text_width(utf8_to_utf32(help_text_), s) + 14, h = 25;
        double x = std::clamp(help_x_ - 35, 0.0, ScreenWidth - w);
        double y = help_y_ + 24 + h > ScreenHeight ? help_y_ - h - 6 : help_y_ + 24;
        fill(list, x + 3, y + 3, w, h, 0x80000000);
        fill(list, x, y, w, h, 0xFFFFF4D0);
        fill(list, x + 1, y + 1, w - 2, h - 2, 0xE60C0C0C);
        draw_text(list, help_text_, s, x + 7, y + 4);
    }
    draw_info(list);
    draw_bgm_toast(list);
    draw_day_window(list);
    if (!status_text_.empty() && now_ < status_until_) {
        TextStyle s;
        s.font_size = 12;
        s.char_width = 12;
        s.max_row_width = 780;
        s.outline = 0;
        s.gradient = false;
        s.bold = false;
        s.top = s.bottom = 0xFFDDDDDD;
        double w = text_width(utf8_to_utf32(status_text_), s) + 16;
        fill(list, ScreenWidth - 8 - w, 8, w, 22, 0xA0000000);
        draw_text(list, status_text_, s, ScreenWidth - w, 13);
    }
    // Baldr Sky / マジこい！-generation 0x015 (CMessageBox 0x467790, vtable 0x6f1b7c): the system
    // notice builtin constructs a CInfoWindow at (200, 250), width 400 and height
    // max(70, 20 * lines + 30) where lines split at "@n" (0x6acf20).  The frame is the tiled
    // 9-slice anim 0 (InfoWindow.spm frames 0..8: 10 / 32 / 18 px columns and 10 / 32 / 18 rows),
    // and each line is drawn in the System14 bitmap font (14x14 cells, half-width ASCII 7 px),
    // colour #ffff00, centred in the box at 20 px row pitch.  Clicking closes it through
    // Game::advance() (wait 0x80000 -> wait flag cleared, same info_box as Aozora's 0x015).
    const std::string& notice = engine_.scene().info_box;
    if (!notice.empty() && profile().uses_baldr_steam_builtins()) {
        std::vector<std::string> lines;
        size_t at = 0;
        while (true) {
            size_t next = notice.find("@n", at);
            if (next == std::string::npos) { lines.push_back(notice.substr(at)); break; }
            lines.push_back(notice.substr(at, next - at));
            at = next + 2;
        }
        const double bx = 200.0, by = 250.0, bw = 400.0;
        const double bh = std::max(70.0, 20.0 * static_cast<double>(lines.size()) + 30.0);
        const double x1 = bx + bw, y1 = by + bh;
        auto tile = [&](int frame, double x, double y) {
            for (const auto& p : spm_pieces("InfoWindow.spm", frame)) {
                DrawItem& item = list.add(DrawKind::Sprite);
                item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
                item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy);
                item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>(p.sh);
                item.x = static_cast<float>(x + p.dx); item.y = static_cast<float>(y + p.dy);
                item.w = static_cast<float>(p.dw); item.h = static_cast<float>(p.dh);
                item.opacity = 1.0f;
                item.clip_x = static_cast<float>(bx); item.clip_y = static_cast<float>(by);
                item.clip_w = static_cast<float>(bw - (frame % 3 == 1 ? 18 : 0));
                item.clip_h = static_cast<float>(bh - (frame / 3 == 1 ? 18 : 0));
            }
        };
        constexpr double cL = 10, cM = 32, cR = 18, rT = 10, rM = 32, rB = 18;
        tile(0, bx, by);
        tile(2, x1 - cR, by);
        tile(6, bx, y1 - rB);
        tile(8, x1 - cR, y1 - rB);
        for (double x = bx + cL; x < x1 - cR; x += cM) tile(1, x, by);
        for (double y = by + rT; y < y1 - rB; y += rM) tile(3, bx, y);
        for (double y = by + rT; y < y1 - rB; y += rM)
            for (double x = bx + cL; x < x1 - cR; x += cM) tile(4, x, y);
        for (double y = by + rT; y < y1 - rB; y += rM) tile(5, x1 - cR, y);
        for (double x = bx + cL; x < x1 - cR; x += cM) tile(7, x, y1 - rB);

        TextStyle s;
        s.font_size = 14;
        s.char_width = 14;
        s.row_pitch = 20;
        s.max_row_width = 100000;
        s.outline = 0;
        s.bold = false;
        s.gradient = false;
        s.top = s.bottom = 0xFFFFFF00u; // System14 / 0xffff00
        const double cx = bx + bw / 2.0, cy = by + bh / 2.0;
        for (size_t i = 0; i < lines.size(); ++i) {
            std::u32string u = utf8_to_utf32(lines[i]);
            double w = text_width(u, s);
            double line_cy = cy + (static_cast<double>(i) * 20.0 - static_cast<double>(lines.size() - 1) * 10.0);
            draw_text(list, u, {}, s, cx - w / 2.0, line_cy - 7.0, 1 << 30, 1.0);
        }
    }
    if (profile().is_baldr_dive1()) draw_baldr_dive1_notice(list);
}

} // namespace nexas
