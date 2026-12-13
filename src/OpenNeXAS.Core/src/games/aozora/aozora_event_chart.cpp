// Aozora event chart screen (Aozora.exe CEventChart 0x40b330..0x40b750).
#include "ui/classic/classic_kit.h"

#include <cstdio>

namespace nexas {

using namespace screen_ui;

namespace {

// --- Aozora EventChart (CEventChart 0x40b330..0x40b750: EventSheet01/02.png + EventSheet.dat + EventSheetButton.ani + CEventInfo) ---
int g_aozora_event_chart_scroll = 0; // Aozora.exe DAT_00a868e4

class AozoraEventChartScreen : public GameScreen {
public:
    AozoraEventChartScreen(Game& game, int focus_row) : GameScreen(game) {
        const ClassicSystem& s = ao_system(game);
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
        bar_ = make_classic_dock_for(game, [this](int d) { move(d); });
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
        const ClassicSystem& s = ao_system(game_);
        return state_ == 0 && (!has_title_ || title_.gone()) && scroll_bar_.gone() && sys_.gone();
    }

    void draw(DrawList& list) override {
        tick();
        g_decoration = text_decoration(game_);
        const ClassicSystem& s = ao_system(game_);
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
        const ClassicSystem& s = ao_system(game_);
        if (state_ == 2 && scroll_bar_input(game_, scroll_bar_, type, x, y, button, scroll(), 400, shown_,
                                            [this](int v) { set_scroll(v); }))
            return;
        int sys = sys_.hit(game_, s, x, y);
        hover_glows(game_, sys_.glow, 25, 3, sys);
        bool on_bar = bar_ && dock_bar_pointer(bar_.get(), type, x, y, button);
        int hit = (sys >= 0 || on_bar || state_ != 2) ? -1 : node_at(x, y);
        for (int i = 0; i < static_cast<int>(nodes_.size()); ++i) {
            bool on = (i == hit);
            if (on && !nodes_[i].glow.hovered) game_.play_system_se(0);
            nodes_[i].glow.hover(on);
        }
        panel_follow(hit);
        if (type == 0 && !on_bar) {
            if (sys >= 0) {
                const ClassicButton& hb = s.row(sys);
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
        ClassicGlow glow;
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
        const ClassicSystem& s = ao_system(game_);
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
        const ClassicSystem& s = ao_system(game_);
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

    void draw_panels(DrawList& list, const ClassicSystem& s) {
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
        const ClassicSystem& s = ao_system(game_);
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
    ClassicTitleBar title_;
    ClassicScrollBar scroll_bar_;
    ClassicSystemBar sys_;
    std::unique_ptr<GameScreen> bar_;
    double bar_x_ = W;
    int64_t frame_ = -1;
};

} // namespace

std::unique_ptr<GameScreen> make_aozora_event_chart_screen(Game& game, int focus_row) {
    return std::make_unique<AozoraEventChartScreen>(game, focus_row);
}

} // namespace nexas
