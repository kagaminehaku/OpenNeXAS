// Parfait event sheet screen (Parfait.exe CEventSheet 0x40d8c0, CEventSheetInfo 0x40ce60).
#include "ui/classic/classic_kit.h"

#include <cstdio>

namespace nexas {

using namespace screen_ui;

namespace {

// --- Parfait EventSheet (CEventSheet vtable 0x4607e0, 0x40d8c0 / 0x40dc70, popup CEventSheetInfo 0x40ce60 / 0x40d810) ---
int g_parfait_event_scroll = 0; // Parfait.exe DAT_00e9aeb0

class ParfaitEventSheetScreen : public GameScreen {
public:
    explicit ParfaitEventSheetScreen(Game& game) : GameScreen(game) {
        const ClassicSystem& s = ao_system(game);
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
        bar_ = make_classic_dock_for(game, [this](int d) { move(d); });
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
        const ClassicSystem& s = ao_system(game_);
        return state_ == 0 && title_.gone() && scroll_bar_.gone() && tabs_.gone(s) && sys_.gone();
    }

    void draw(DrawList& list) override {
        tick();
        g_decoration = text_decoration(game_);
        const ClassicSystem& s = ao_system(game_);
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
        const ClassicSystem& s = ao_system(game_);
        if (state_ == 2 && scroll_bar_input(game_, scroll_bar_, type, x, y, button, scroll(), 400, Shown,
                                            [this](int v) { set_scroll(v); }))
            return;
        int tab = tabs_.hit(game_, s, x, y), sys = sys_.hit(game_, s, x, y);
        hover_glows(game_, tabs_.glow, tabs_.first, 4, tab);
        hover_glows(game_, sys_.glow, 25, 3, sys);
        bool on_bar = bar_ && dock_bar_pointer(bar_.get(), type, x, y, button);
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
        ClassicGlow glow;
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
        const ClassicSystem& s = ao_system(game_);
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
    ClassicTitleBar title_;
    ClassicScrollBar scroll_bar_;
    ClassicTabBar tabs_;
    ClassicSystemBar sys_;
    std::unique_ptr<GameScreen> bar_;
    double bar_x_ = W;
    int64_t frame_ = -1;
};

} // namespace

std::unique_ptr<GameScreen> make_parfait_event_sheet_screen(Game& game) { return std::make_unique<ParfaitEventSheetScreen>(game); }

} // namespace nexas
