// Classic backlog screen (Aozora 2006 / Parfait 2005).
#include "ui/classic/classic_kit.h"

#include <cstdio>

namespace nexas {

using namespace screen_ui;

namespace {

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
class ClassicBacklogScreen : public GameScreen {
public:
    explicit ClassicBacklogScreen(Game& game) : GameScreen(game) {
        const ClassicSystem& s = ao_system(game);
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
        bar_ = make_classic_dock_for(game, [this](int d) { move(d); });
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
        const ClassicSystem& s = ao_system(game_);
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
        bool on_bar = dock_bar_pointer(bar_.get(), type, x, y, button);
        const ClassicSystem& s = ao_system(game_);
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

    bool is_backlog() const override { return true; }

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

    TextStyle text_style(const ClassicSystem& s, uint32_t rgb) const {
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
        const ClassicSystem& s = ao_system(game_);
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
    ClassicScrollBar scroll_bar_;
    std::unique_ptr<GameScreen> bar_;
    double bar_x_ = W;
    int64_t frame_ = -1, opened_ = 0;
};

} // namespace

std::unique_ptr<GameScreen> make_classic_backlog(Game& game) { return std::make_unique<ClassicBacklogScreen>(game); }

} // namespace nexas
