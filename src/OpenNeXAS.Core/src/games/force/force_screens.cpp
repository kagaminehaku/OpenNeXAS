// BALDR FORCE's screens: the title, the saves, the lines read, the settings and the lists of pictures, scenes and music. In
// BaldrForce.exe they are objects of its own; the places are theirs.
#include "games/force/force_ui.h"

#include <algorithm>
#include <cmath>

namespace nexas {
namespace {

constexpr uint32_t White = 0xf0f0f0, Dim = 0x709080, Bright = 0x85b338, Dark = 0x103020, Yellow = 0xf0f000;
constexpr double ExitX = 589, ExitY = 4;

uint32_t argb(uint32_t rgb, double alpha) { return static_cast<uint32_t>(std::clamp(alpha, 0.0, 1.0) * 255) << 24 | (rgb & 0xffffff); }

class ForceScreen : public HitScreen {
public:
    explicit ForceScreen(ForceUi& ui) : HitScreen(ui.game()), ui_(ui) {}

    void draw(DrawList& list) final {
        const int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = frame;
        for (; frame_ < frame; ++frame_) {
            shade_ = std::min(256, shade_ + 16);
            ++ticks_;
            step();
        }
        hits_.clear();
        draw_parts(list, shade_ / 256.0);
        int over = -1;
        for (size_t i = 0; i < hits_.size(); ++i)
            if (inside(hits_[i], px_, py_)) over = static_cast<int>(i);
        if (over != over_ && over >= 0 && ticks_ > 1) ui_.sound(ForceUi::Over);
        over_ = over;
    }
    bool key(const std::string& name) override {
        if (name == "Escape") right_click();
        return true;
    }

protected:
    virtual void step() {}
    virtual void draw_parts(DrawList& list, double alpha) = 0;
    void go(const char* sound, std::function<void()> f) {
        ui_.sound(sound);
        ui_.later(std::move(f));
    }
    // The picture behind is the story's, darkened, or the title's.
    void behind(DrawList& list, double alpha) { game_.fill(list, 0, 0, 640, 480, argb(0x103010, 0.75 * alpha)); }
    void head(DrawList& list, int n, double alpha) { // MenuTitle.ani: SAVE, LOAD, BACKLOG, CONFIG
        ui_.frame(list, "MenuTitle.ani", 0, n, 0, -33 * (1 - alpha), alpha);
        exit(list, "MenuTitle.ani", 1, 0, ExitX, ExitY, 36, 22, alpha);
    }
    void exit(DrawList& list, const char* file, int anim, int n, double x, double y, double w, double h, double alpha) {
        button(list, file, anim, n, x, y, w, h, alpha, [this] { right_click(); });
    }
    void button(DrawList& list, const char* file, int anim, int n, double x, double y, double w, double h, double alpha,
                std::function<void()> click) {
        ui_.frame(list, file, anim, n, x, y, alpha);
        if (hot(x, y, w, h)) ui_.frame(list, file, anim, n, x, y, 0.5 * alpha, 0x100);
        hits_.push_back({x, y, w, h, std::move(click), ""});
    }

    ForceUi& ui_;
    int shade_ = 0, over_ = -1;
    int64_t ticks_ = 0, frame_ = -1;
};

// --- The title (0x4bedb4) ---

class Title : public ForceScreen {
public:
    explicit Title(ForceUi& ui) : ForceScreen(ui) {}

protected:
    void right_click() override {}
    void step() override {
        for (int i = 0; i < Entries; ++i) glow_[i] = std::clamp(glow_[i] + (i == at_ ? 16 : -16), 0, 256);
    }
    bool key(const std::string& name) override {
        if (name == "Up" || name == "Down") {
            const int d = name == "Up" ? -1 : 1;
            do at_ = (at_ + d + Entries) % Entries;
            while (!shown(at_));
            ui_.sound(ForceUi::Over);
        } else if (name == "Return" || name == "Enter" || name == "Space") {
            pick(at_);
        }
        return true;
    }
    void draw_parts(DrawList& list, double a) override {
        game_.fill(list, 0, 0, 640, 480, 0xff000000);
        ui_.row(list, 914, a);
        const double logo = std::clamp((ticks_ - 16) / 32.0, 0.0, 1.0); // its light, then itself (0x4a7660)
        ui_.frame(list, "Title_Logo.ani", 0, 0, 320, 384, logo, 0x100);
        ui_.frame(list, "Title_Logo.ani", 0, 1, 320, 384, logo);
        ui_.picture(list, "Title_Giga2002.bmp", 160, 434, std::clamp((ticks_ - 48) / 16.0, 0.0, 1.0), true);
        int place = 0;
        for (int i = 0; i < Entries; ++i) {
            if (!shown(i)) continue;
            const double come = std::clamp((ticks_ - 32 - 4 * place) / 16.0, 0.0, 1.0), y = 16 + 34 * place++, x = 16 - 180 * (1 - come) * (1 - come);
            if (come <= 0) continue;
            const double seen = usable(i) ? 1 : 0.5;
            if (hot(x, y, 160, 24) && usable(i)) at_ = i;
            entry(list, 0, i, x, y, seen);
            if (glow_[i] > 0) entry(list, 1, i, x, y, seen * glow_[i] / 256.0);
            if (usable(i)) hits_.push_back({x, y, 160, 24, [this, i] { pick(i); }, ""});
        }
    }

private:
    enum { NewGame, LoadGame, Survival, Hell, Pictures, Scenes, Sounds, Config, Exit, Entries };

    void entry(DrawList& list, int anim, int n, double x, double y, double alpha) { ui_.frame(list, "Title_Menu.ani", anim, n, x, y, alpha); }
    static bool shown(int i) { return i != Hell; }                // it comes with a fight that is not played
    static bool usable(int i) { return i != Survival && i != Hell; } // nothing but fights
    void pick(int i) {
        if (!usable(i)) return;
        ForceUi& ui = ui_;
        Game& g = game_;
        auto title = [&ui] { ui.show(make_force_title(ui)); };
        auto result = [&](int value) {
            go(ForceUi::Select, [&ui, &g, value] {
                ui.close();
                g.continue_vm(value);
            });
        };
        switch (i) {
        case LoadGame: go(ForceUi::Select, [&ui, title] { ui.show(make_force_saves(ui, false, title)); }); break;
        case Config: go(ForceUi::Select, [&ui, title] { ui.show(make_force_settings(ui, title)); }); break;
        case Exit:
            ui_.sound(ForceUi::Select);
            ui.ask("ゲームを終了しますか？", [&g] { g.begin_exit(); });
            break;
        case Scenes: result(5); break;
        case Pictures: result(4); break;
        case Sounds: result(6); break;
        default: result(0);
        }
    }

    int at_ = 0, glow_[Entries] = {};
};

// --- The saves (0x4917b0): ten pages of ten ---

class Saves : public ForceScreen {
public:
    Saves(ForceUi& ui, bool save, std::function<void()> back) : ForceScreen(ui), save_(save), back_(std::move(back)) { read(); }

protected:
    static constexpr int Rows = 10, Pages = force::SaveSlots / Rows;

    void right_click() override { go(ForceUi::Cancel, back_); }
    bool key(const std::string& name) override {
        if (name == "PageUp" || name == "Left") turn(-1);
        else if (name == "PageDown" || name == "Right") turn(1);
        else return ForceScreen::key(name);
        return true;
    }
    void draw_parts(DrawList& list, double a) override {
        behind(list, a);
        for (int i = 0; i < Rows; ++i) {
            const double come = std::clamp((ticks_ - 2 * i) / 16.0, 0.0, 1.0), x = (i & 1 ? 640 : -640) * (1 - come) * (1 - come), y = 44 + 40 * i;
            const int slot = page_ * Rows + i;
            const Entry& e = entries_[i];
            ui_.frame(list, "SaveMenu.ani", 0, i & 1, x, y, a);
            if (hot(0, y, 640, 40)) game_.fill(list, x + 40, y + 4, 560, 32, argb(Bright, 0.3));
            char number[8];
            std::snprintf(number, sizeof number, "%02d", slot + 1);
            ui_.text(list, x + 44, y + 12, number, White, a);
            if (e.time.empty()) {
                ui_.text(list, x + 76, y + 12, "NO DATA", Dim, a);
            } else {
                ui_.text(list, x + 76, y + 5, e.title, White, a);
                ui_.text(list, x + 76, y + 24, e.line, Dim, a, ForceUi::Small);
                ui_.text(list, x + 600 - ForceUi::width(e.time, ForceUi::Small), y + 8, e.time, Yellow, a, ForceUi::Small);
            }
            hits_.push_back({0, y, 640, 40, [this, i] { pick(i); }, ""});
        }
        ui_.frame(list, "SaveMenu.ani", 0, 2, 0, 480 - 30 * a, a);
        button(list, "SaveMenu.ani", 0, 3, 11, 456, 43, 22, a, [this] { turn(-1); });
        button(list, "SaveMenu.ani", 0, 4, 78, 456, 42, 22, a, [this] { turn(1); });
        ui_.text(list, 150, 459, std::to_string(page_ + 1) + " / " + std::to_string(Pages), White, a);
        head(list, save_ ? 0 : 1, a);
    }

private:
    struct Entry { std::string title, line, time; };

    void turn(int d) {
        ui_.sound(ForceUi::Select);
        page_ = (page_ + d + Pages) % Pages;
        ticks_ = 0;
        read();
    }
    static std::string cut(const std::string& text, int bytes) {
        std::string out;
        for (char32_t c : utf8_to_utf32(text)) {
            if (c == U'\n') continue;
            const std::string more = out + utf32_to_utf8(std::u32string(1, c));
            if (platinum_text_bytes(more) > bytes) return out;
            out = more;
        }
        return out;
    }
    void read() {
        entries_.assign(Rows, {});
        for (int i = 0; i < Rows; ++i) {
            const Json info = game_.engine().save_info(page_ * Rows + i + 1);
            if (!info.is_object()) continue;
            int y = 0, mo = 0, d = 0, h = 0, mi = 0;
            std::sscanf(info["Time"].as_string().c_str(), "%d-%d-%dT%d:%d", &y, &mo, &d, &h, &mi);
            char time[40];
            std::snprintf(time, sizeof time, "%04d/%02d/%02d %02d:%02d", y, mo, d, h, mi);
            entries_[i] = {cut(info["EventName"].as_string(), 36), cut(info["Summary"].as_string(), 70), time};
        }
    }
    void pick(int i) {
        const int slot = page_ * Rows + i + 1;
        if (!save_ && entries_[i].time.empty()) return;
        ui_.sound(ForceUi::Select);
        ForceUi& ui = ui_;
        if (save_) {
            ui.ask("セーブしますか？", [this, slot] {
                game_.save_slot(slot);
                read();
            });
        } else {
            ui.ask("ロードしますか？", [&ui, slot] {
                ui.reset();
                ui.close();
                ui.game().load_slot(slot);
            });
        }
    }

    static inline int page_ = 0;
    bool save_;
    std::function<void()> back_;
    std::vector<Entry> entries_;
};

// --- The lines read (0x48aef0) ---

class Backlog : public ForceScreen {
public:
    explicit Backlog(ForceUi& ui) : ForceScreen(ui) {
        for (const HistoryEntry& h : game_.engine().scene().history) {
            Line line;
            line.speaker = h.char_id;
            line.name = h.speaker;
            line.voice = h.voice;
            line.rows = ForceUi::rows(utf8_to_utf32(h.text), 540);
            line.top = total_;
            line.height = std::max(56.0, 8 + (line.name.empty() ? 0 : 22) + 24.0 * line.rows.size());
            total_ += line.height + 8;
            lines_.push_back(std::move(line));
        }
        at_ = to_ = last();
    }

protected:
    static constexpr double Top = 40, Bottom = 472, BarX = 612;

    void right_click() override { go(ForceUi::Cancel, [&ui = ui_] { ui.close(); }); }
    void released() override { drag_ = false; }
    void moved(double, double y) override {
        if (drag_) at_ = to_ = std::clamp((y - Top - knob() / 2) / (Bottom - Top - knob()), 0.0, 1.0) * last();
    }
    bool pressed(double x, double y) override {
        if (x < BarX || y < Top || y >= Bottom) return false;
        drag_ = true;
        moved(x, y);
        return true;
    }
    void wheel(double dy) override {
        if (dy < 0 && to_ >= last()) return right_click();
        to_ = std::clamp(to_ - dy * 64, 0.0, last());
    }
    bool key(const std::string& name) override {
        if (name == "Up" || name == "Down") to_ = std::clamp(to_ + (name == "Up" ? -64 : 64), 0.0, last());
        else if (name == "PageUp" || name == "PageDown") to_ = std::clamp(to_ + (name == "PageUp" ? -400 : 400), 0.0, last());
        else return ForceScreen::key(name);
        return true;
    }
    void step() override { at_ += (to_ - at_) * 0.25; }
    void draw_parts(DrawList& list, double a) override {
        behind(list, a);
        for (const Line& line : lines_) {
            const double y = Top + line.top - at_, x = 40;
            if (y + line.height < Top || y > Bottom) continue;
            game_.fill(list, x, y, 560, line.height, argb(Dark, 0.7 * a));
            ui_.frame(list, "BackLog.ani", 1, 0, x, y, a);
            ui_.frame(list, "BackLog.ani", 1, 1, x + 560, y + line.height, a);
            const uint32_t rgb = ui_.colour(line.speaker);
            double at = y + 4;
            if (!line.name.empty()) ui_.text(list, x + 8, at, line.name, rgb, a), at += 22;
            for (const auto& row : line.rows) {
                ui_.text(list, x + 8, at, utf32_to_utf8(row.text), rgb, a);
                at += 24;
            }
            if (line.voice.empty()) continue;
            const bool over = hot(x - 27, y + 4, 16, 19);
            ui_.frame(list, "BackLog.ani", 0, over ? static_cast<int>(ticks_ / 8 % 3) : 0, x, y, a);
            hits_.push_back({x - 27, y + 4, 16, 19, [this, &line] { game_.play_voice(line.voice, line.speaker); }, ""});
        }
        game_.fill(list, BarX, Top, 28, Bottom - Top, argb(Dark, 0.8 * a));
        const double y = Top + (last() > 0 ? at_ / last() : 1) * (Bottom - Top - knob());
        game_.fill(list, BarX + 4, y, 20, knob(), argb(Bright, drag_ ? 1 : 0.8));
        head(list, 2, a);
    }

private:
    struct Line {
        int speaker = -1;
        std::string name, voice;
        std::vector<ForceUi::Row> rows;
        double top = 0, height = 0;
    };
    double last() const { return std::max(0.0, total_ - (Bottom - Top)); }
    double knob() const { return std::max(24.0, (Bottom - Top) * std::min(1.0, (Bottom - Top) / std::max(1.0, total_))); }

    std::vector<Line> lines_;
    double total_ = 0, at_ = 0, to_ = 0;
    bool drag_ = false;
};

// --- The settings: four of its seven pages; the others are for the fights and the keys ---

class SettingsScreen : public ForceScreen {
public:
    SettingsScreen(ForceUi& ui, std::function<void()> back) : ForceScreen(ui), back_(std::move(back)) {}

protected:
    void right_click() override {
        game_.save_settings();
        go(ForceUi::Cancel, back_);
    }
    void released() override { slider_ = -1; }
    void moved(double x, double) override {
        if (slider_ >= 0 && slider_ < static_cast<int>(sliders_.size())) drag(sliders_[slider_], x);
    }
    bool pressed(double x, double y) override {
        for (size_t i = 0; i < sliders_.size(); ++i)
            if (const Slider& s = sliders_[i]; x >= s.x - 6 && x < s.x + s.w + 6 && y >= s.y && y < s.y + 18) {
                slider_ = static_cast<int>(i);
                drag(s, x);
                return true;
            }
        return false;
    }
    void draw_parts(DrawList& list, double a) override {
        static constexpr const char* tabs[] = {"SYSTEM", "VOLUME", "VOICE", "FONTCOLOR"};
        sliders_.clear();
        behind(list, a);
        for (int i = 0; i < 4; ++i) {
            const double x = 24 + 150 * i;
            const bool over = hot(x, 44, 140, 28);
            game_.fill(list, x, 44, 140, 28, argb(page_ == i ? 0x38b088 : over ? 0x287858 : 0x1c5040, a));
            ui_.text(list, x + (140 - ForceUi::width(tabs[i])) / 2, 50, tabs[i], White, a);
            hits_.push_back({x, 44, 140, 28, [this, i] {
                                 ui_.sound(ForceUi::Select);
                                 page_ = i;
                             }, ""});
        }
        game_.fill(list, 24, 76, 592, 2, argb(0x38b088, a));
        if (page_ == 0) system_page(list, a);
        else if (page_ == 1) volume_page(list, a);
        else if (page_ == 2) voice_page(list, a);
        else colour_page(list, a);
        head(list, 3, a);
    }

private:
    struct Slider {
        double x, y, w;
        int steps;
        std::function<void(int)> set;
    };

    void choose(DrawList& list, const std::string& text, double x, double y, bool on, double a, std::function<void()> click) {
        const double w = ForceUi::width(text) + 16;
        if (on) game_.fill(list, x, y, w, 25, argb(0x28805c, 0.9 * a));
        else if (hot(x, y, w, 25)) game_.fill(list, x, y, w, 25, argb(0x28805c, 0.4 * a));
        ui_.text(list, x + 8, y + 4, text, on ? White : Dim, a);
        hits_.push_back({x, y, w, 25, [this, f = std::move(click)] {
                             ui_.sound(ForceUi::Select);
                             f();
                             game_.apply_settings();
                         }, ""});
    }
    // A line of the page: what it is, and its values.
    void options(DrawList& list, const char* label, double y, double a, int now, std::initializer_list<const char*> values,
                 std::function<void(int)> set) {
        ui_.text(list, 40, y + 4, label, White, a);
        double x = 260;
        int i = 0;
        for (const char* v : values) {
            choose(list, v, x, y, now == i, a, [set, i] { set(i); });
            x += ForceUi::width(v) + 28;
            ++i;
        }
    }
    void slider(DrawList& list, double x, double y, double w, int steps, int value, uint32_t rgb, double a, std::function<void(int)> set) {
        game_.fill(list, x - 2, y, w + 4, 18, argb(0x38b088, a));
        game_.fill(list, x, y + 2, w, 14, argb(Dark, a));
        game_.fill(list, x, y + 2, w * value / steps, 14, argb(rgb, a));
        sliders_.push_back({x, y, w, steps, std::move(set)});
    }
    void drag(const Slider& s, double x) {
        s.set(std::clamp(static_cast<int>((x - s.x) * s.steps / s.w + 0.5), 0, s.steps));
        game_.apply_settings();
    }

    void system_page(DrawList& list, double a) {
        Settings& s = game_.settings();
        ForceUi& ui = ui_;
        auto own = [&](int which) { return [&ui, which](int v) { ui.set_option(which, v); }; };
        options(list, "画面モード", 100, a, s.option(Settings::ScreenModeRow) == 2 ? 1 : 0, {"フルスクリーン", "ウィンドウ"},
                [&s](int v) { s.options[Settings::ScreenModeRow] = v == 1 ? 2 : 0; });
        options(list, "メッセージスキップ", 140, a, s.option(Settings::SkipModeRow), {"全て", "既読のみ"},
                [&s](int v) { s.options[Settings::SkipModeRow] = v; });
        options(list, "メッセージ速度", 180, a, ui.option(force::TextSpeed), {"低速", "通常", "高速", "瞬間"}, own(force::TextSpeed));
        options(list, "フェード速度", 220, a, ui.option(force::FadeSpeed), {"低速", "通常", "高速"}, [this](int v) {
            ui_.set_option(force::FadeSpeed, v);
            game_.engine().vm().force_fade_speed = v;
        });
        options(list, "ヘルプチップ", 260, a, ui.option(force::HelpChips), {"なし", "あり"}, own(force::HelpChips));
        options(list, "難易度", 300, a, ui.option(force::Difficulty), {"VERY EASY", "EASY", "NORMAL", "HARD"}, own(force::Difficulty));
        choose(list, "全ての設定をデフォルトに戻す", 180, 400, false, a, [this] {
            ui_.ask("全ての設定をデフォルトに戻しますか？", [this] {
                Settings& set = game_.settings();
                set.reset_to_defaults();
                for (int o = force::FirstOption; o < force::LastOption; ++o) set.options.erase(o);
                game_.engine().vm().force_fade_speed = force::option_default(force::FadeSpeed);
                game_.apply_settings();
            });
        });
    }

    // Hundredths of a dB, as Platinum's.
    static float loudness(int v) { return v == 0 ? 0.0f : static_cast<float>(std::pow(10.0, (v - 32) * 0.78125 / 20)); }
    static int step_of(float v) { return v <= 0.0001f ? 0 : std::clamp(static_cast<int>(std::lround(32 + 20 * std::log10(v) / 0.78125)), 0, 32); }

    void volume_page(DrawList& list, double a) {
        Settings& s = game_.settings();
        const std::pair<const char*, float*> lines[] = {{"BGM", &s.bgm_volume}, {"VOICE", &s.voice_volume}, {"SE", &s.se_volume}, {"SYSTEM", &s.system_volume}};
        double y = 120;
        for (const auto& [name, volume] : lines) {
            ui_.text(list, 40, y, name, White, a);
            slider(list, 140, y, 440, 32, step_of(*volume), 0x30a8f8, a, [v = volume](int n) { *v = loudness(n); });
            y += 56;
        }
    }

    static const char* name_of(int speaker) {
        static constexpr const char* names[force::Colours] = {"透", "みのり", "彩音", "月菜", "リャン", "バチェラ", "憐", "玲佳", "クーウォン",
                                                              "ゲンハ", "八木澤", "権堂", "カイラ", "洋介", "あきら", "優哉", "その他"};
        return names[std::clamp(speaker, 0, force::Colours - 1)];
    }

    void voice_page(DrawList& list, double a) {
        for (int i = 0; i < force::Speakers; ++i) {
            const double x = 40 + 290 * (i % 2), y = 92 + 42 * (i / 2);
            ui_.text(list, x, y + 4, name_of(i), White, a);
            const bool off = ui_.option(force::FirstVoice + i) != 0;
            choose(list, "ON", x + 130, y, !off, a, [this, i] { ui_.set_option(force::FirstVoice + i, 0); });
            choose(list, "OFF", x + 185, y, off, a, [this, i] { ui_.set_option(force::FirstVoice + i, 1); });
        }
    }

    void colour_page(DrawList& list, double a) {
        for (int i = 0; i < force::Colours; ++i) {
            const int speaker = i < force::Speakers ? i : -1, which = force::FirstColour + force::colour_of(speaker);
            const uint32_t rgb = static_cast<uint32_t>(ui_.option(which));
            const double y = 84 + 21.5 * i;
            ui_.text(list, 40, y, name_of(i), rgb, a);
            for (int c = 0; c < 3; ++c) {
                const int shift = 16 - 8 * c;
                slider(list, 152 + 152 * c, y, 140, 31, static_cast<int>(rgb >> shift & 0xff) >> 3, c == 0 ? 0xe05858 : c == 1 ? 0x58e058 : 0x5858e0, a,
                       [this, which, shift](int v) {
                           const uint32_t old = static_cast<uint32_t>(ui_.option(which)) & ~(0xffu << shift);
                           ui_.set_option(which, static_cast<int>(old | static_cast<uint32_t>(v << 3 | v >> 2) << shift));
                       });
            }
        }
        choose(list, "配色をデフォルトに戻す", 200, 452, false, a, [this] {
            ui_.ask("配色をデフォルトに戻しますか？", [this] {
                for (int i = 0; i < force::Colours; ++i) game_.settings().options.erase(force::FirstColour + i);
            });
        });
    }

    std::function<void()> back_;
    int page_ = 0, slider_ = -1;
    std::vector<Slider> sliders_;
};

// --- The pictures (0x45db70), the scenes (0x490460) and the music (0x49a640) ---

class Extras : public ForceScreen {
public:
    Extras(ForceUi& ui, int mode) : ForceScreen(ui), mode_(mode) {
        auto numbers = [&](const char* name) {
            std::vector<int32_t> v;
            if (const auto t = game_.engine().read_any(name))
                for (size_t i = 0; i + 4 <= t->size(); i += 4)
                    v.push_back(static_cast<int32_t>((*t)[i] | (*t)[i + 1] << 8 | (*t)[i + 2] << 16 | static_cast<uint32_t>((*t)[i + 3]) << 24));
            return v;
        };
        // DATA: 41 numbers, 40 of them rows of VisualInfo.dat; 272 bytes, four of those rows and the title.
        const size_t each = mode == 0 ? 41 : 68, first = mode == 0 ? 1 : 0, count = mode == 0 ? 40 : 4;
        if (mode < 2) {
            const auto v = numbers(mode == 0 ? "CGInfo.dat" : "SceneInfo.dat");
            for (size_t at = 0; at + each <= v.size(); at += each) {
                items_.emplace_back(v.begin() + at + first, v.begin() + at + first + count);
                if (mode == 1) {
                    std::string title;
                    for (int c = 0; c < 256; ++c) {
                        const char b = static_cast<char>(static_cast<uint32_t>(v[at + 4 + c / 4]) >> (c % 4 * 8));
                        if (!b) break;
                        title += b;
                    }
                    titles_.push_back(sjis_to_utf8(title));
                }
            }
            if (mode == 1 && items_.size() > static_cast<size_t>(force::Replays)) items_.resize(force::Replays);
        }
    }

protected:
    void right_click() override {
        if (picture_ >= 0) picture_ = -1, ui_.sound(ForceUi::Cancel);
        else leave(-1);
    }
    bool pressed(double, double) override {
        if (picture_ < 0) return false;
        if (since_ < 8) return true;
        const std::vector<int> rows = seen_rows(picture_);
        before_ = rows[shown_];
        since_ = 0;
        if (++shown_ >= static_cast<int>(rows.size())) picture_ = -1, shown_ = 0;
        return true;
    }
    void step() override { ++since_; }
    void draw_parts(DrawList& list, double a) override {
        game_.fill(list, 0, 0, 640, 480, 0xff000000);
        if (picture_ >= 0) {
            const std::vector<int> rows = seen_rows(picture_);
            if (before_ >= 0) ui_.row(list, before_);
            ui_.row(list, rows[shown_], std::min(1.0, since_ / 13.0));
            return;
        }
        ui_.row(list, 916 + mode_, a);
        if (mode_ == 2) return draw_music(list, a);
        const int count = static_cast<int>(items_.size()), from = page_ * 16, pages = (count + 15) / 16;
        for (int i = 0; i < 16 && from + i < count; ++i) {
            const int item = from + i;
            const std::vector<int> rows = seen_rows(item);
            const double x = 33 + 144 * (i % 4), y = 50 + 101 * (i / 4), come = std::clamp((ticks_ - i) / 16.0, 0.0, 1.0);
            char file[24] = "Thum_Nodata.bmp";
            if (!rows.empty()) {
                const int row = rows[mode_ == 1 && hot(x, y, 128, 96) ? ticks_ / 30 % rows.size() : 0];
                std::snprintf(file, sizeof file, "Thum_%03d.bmp", row);
            }
            ui_.picture(list, file, x, y, come * a);
            if (hot(x, y, 128, 96)) ui_.frame(list, "CGMode.ani", 1, static_cast<int>(ticks_ / 16 % 2), x, y, a);
            if (rows.empty()) continue;
            if (hot(x, y, 128, 96) && mode_ == 1 && item < static_cast<int>(titles_.size())) help_ = titles_[item];
            hits_.push_back({x, y, 128, 96, [this, item] { pick(item); }, ""});
        }
        button(list, "CGMode.ani", 0, 0, 361, 5, 48, 23, a, [this, pages] { turn(-1, pages); });
        button(list, "CGMode.ani", 0, 1, 465, 5, 49, 23, a, [this, pages] { turn(1, pages); });
        exit(list, "CGMode.ani", 0, 2, 585, 5, 47, 23, a);
        const std::string page = std::to_string(page_ + 1) + "/" + std::to_string(pages);
        ui_.text(list, 438 - ForceUi::width(page) / 2, 8, page, White, a);
        if (!help_.empty()) {
            const double w = ForceUi::width(help_) + 16;
            game_.fill(list, 320 - w / 2, 452, w, 25, argb(Dark, 0.85));
            ui_.text(list, 320 - w / 2 + 8, 456, help_);
            help_.clear();
        }
    }

private:
    void leave(int value) {
        go(ForceUi::Leave, [&ui = ui_, &g = game_, value] {
            ui.close();
            g.continue_vm(value);
        });
    }
    void turn(int d, int pages) {
        ui_.sound(ForceUi::Select);
        page_ = (page_ + d + pages) % std::max(1, pages);
        ticks_ = 0;
    }
    std::vector<int> seen_rows(int item) const {
        Engine& e = game_.engine();
        const GlobalData& global = e.vm().global();
        std::vector<int> rows;
        if (mode_ == 1) { // a scene is seen when its first picture is
            const bool seen = e.vm().unlock_all || (items_[item][0] >= 0 && global.seen_visuals.count(items_[item][0]));
            for (int row : items_[item])
                if (seen && row >= 0) rows.push_back(row);
            return rows;
        }
        for (int row : items_[item])
            if (row >= 0 && (e.vm().unlock_all || global.seen_visuals.count(row))) rows.push_back(row);
        return rows;
    }
    void pick(int item) {
        if (mode_ == 1) {
            go(ForceUi::Select, [&ui = ui_, &g = game_, item] {
                ui.reset();
                ui.close();
                g.continue_vm(item);
            });
            return;
        }
        ui_.sound(ForceUi::Select);
        picture_ = item;
        shown_ = since_ = 0;
        before_ = -1;
    }
    void draw_music(DrawList& list, double a) {
        for (int i = 0; i < force::Tracks; ++i) {
            const double x = 20 + 300 * (i / 15), y = 40 + 28 * (i % 15), come = std::clamp((ticks_ - i % 15) / 16.0, 0.0, 1.0);
            const bool over = hot(x, y, 298, 26);
            ui_.frame(list, "SoundMode.ani", 2, i, x, y, come * a);
            ui_.frame(list, "SoundMode.ani", 1, 0, x + 43, y, come * a);
            ui_.frame(list, "SoundMode.ani", 3, i, x + 170, y + 13, come * a);
            if (i == track_ || over) game_.fill(list, x, y, 298, 26, argb(Bright, i == track_ ? 0.4 : 0.2));
            hits_.push_back({x, y, 298, 26, [this, i] { play(i); }, ""});
        }
        button(list, "SoundMode.ani", 0, 0, 386, 6, 22, 22, a, [this] { play(std::max(0, track_)); });
        button(list, "SoundMode.ani", 0, 1, 426, 6, 22, 22, a, [this] { track_ = -1, game_.stop_bgm(0); });
        exit(list, "SoundMode.ani", 0, 2, 585, 5, 47, 23, a);
    }
    void play(int track) {
        track_ = track;
        game_.stop_bgm(0);
        game_.play_bgm_row(track);
    }

    int mode_, page_ = 0, track_ = -1, picture_ = -1, shown_ = 0, since_ = 0, before_ = -1;
    std::vector<std::vector<int>> items_;
    std::vector<std::string> titles_;
    std::string help_;
};

} // namespace

std::unique_ptr<GameScreen> make_force_title(ForceUi& ui) { return std::make_unique<Title>(ui); }
std::unique_ptr<GameScreen> make_force_saves(ForceUi& ui, bool save, std::function<void()> back) {
    return std::make_unique<Saves>(ui, save, std::move(back));
}
std::unique_ptr<GameScreen> make_force_settings(ForceUi& ui, std::function<void()> back) {
    return std::make_unique<SettingsScreen>(ui, std::move(back));
}
std::unique_ptr<GameScreen> make_force_backlog(ForceUi& ui) { return std::make_unique<Backlog>(ui); }
std::unique_ptr<GameScreen> make_force_extras(ForceUi& ui, int mode) { return std::make_unique<Extras>(ui, mode); }

} // namespace nexas
