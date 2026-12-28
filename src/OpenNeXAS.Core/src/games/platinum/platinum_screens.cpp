// Platinum's screens: the title, the menu, the saves, the settings, the hero's names and the extras. In Platinum.exe they are
// objects of its own; the places and speeds are theirs.
#include "games/platinum/platinum_ui.h"

#include <algorithm>
#include <cmath>

namespace nexas {
namespace {

constexpr uint32_t White = 0xffffff, Grey = 0x808080, Yellow = 0xffff00;
constexpr int SaveSlots = 10;

class PlatinumScreen : public HitScreen {
public:
    explicit PlatinumScreen(PlatinumUi& ui) : HitScreen(ui.game()), ui_(ui) {}

    void draw(DrawList& list) final {
        const int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = frame;
        for (; frame_ < frame; ++frame_) {
            shade_ = std::min(256, shade_ + 16);
            ++ticks_;
            step();
        }
        hits_.clear();
        if (ui_.in_title()) ui_.picture(list, "Title_bg.bmp", 0, 0);
        draw_parts(list, shade_ / 256.0);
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
    // An entry of a list: lighter under the pointer.
    void entry(DrawList& list, const std::string& text, double x, double y, double w, double alpha, std::function<void()> click,
               uint32_t rgb = White) {
        if (hot(x - 8, y, w, 24)) game_.fill(list, x - 8, y, w, 24, static_cast<uint32_t>(96 * alpha) << 24 | 0xffffff);
        ui_.text(list, x, y, text, rgb, alpha);
        hits_.push_back({x - 8, y, w, 24, std::move(click), ""});
    }

    PlatinumUi& ui_;
    int shade_ = 0;
    int64_t ticks_ = 0, frame_ = -1;
};

// --- The menu (0x4106c0) ---

class Menu : public PlatinumScreen {
public:
    using PlatinumScreen::PlatinumScreen;

protected:
    void right_click() override { go("Cancel.wav", [&g = game_] { g.close_screen(); }); }
    void draw_parts(DrawList& list, double a) override {
        const bool replay = game_.playing_extra();
        std::vector<std::pair<const char*, std::function<void()>>> items;
        PlatinumUi& ui = ui_;
        auto again = [&ui] { ui.show(make_platinum_menu(ui)); };
        if (!replay) {
            items.emplace_back("ロード", [&ui, again] { ui.show(make_platinum_saves(ui, false, again)); });
            items.emplace_back("セーブ", [&ui, again] { ui.show(make_platinum_saves(ui, true, again)); });
        }
        items.emplace_back("設定", [&ui, again] { ui.show(make_platinum_settings(ui, again)); });
        items.emplace_back("名前変更", [&ui, again] { ui.show(make_platinum_names(ui, again, again)); });
        items.emplace_back(replay ? "回想モードに戻る" : "タイトルに戻る", [&ui, replay] {
            ui.ask(replay ? "回想モードへ戻りますか？" : "タイトルへ戻りますか？", [&ui, replay] {
                if (replay) ui.game().set_playing_extra(false);
                ui.game().open_parfait_title();
                if (replay) ui.show(make_platinum_extras(ui, 1));
            });
        });
        items.emplace_back("キャンセル", [&g = game_] { g.close_screen(); });
        const double top = 320 - 24.0 * items.size() - 40 + (replay ? 4 : 0); // 0x40e12a: 188 and 320
        game_.fill(list, 0, 0, 640, 480, static_cast<uint32_t>(128 * a) << 24);
        ui_.window(list, 416, top, 208, static_cast<int>(320 - top), a);
        for (size_t i = 0; i < items.size(); ++i)
            entry(list, items[i].first, 436, top + 20 + 24.0 * i, 176, a, [this, f = items[i].second] { go("Select.wav", f); });
    }
};

// --- The saves (0x413f00): ten of them, one more every other frame ---

class Saves : public PlatinumScreen {
public:
    Saves(PlatinumUi& ui, bool save, std::function<void()> back) : PlatinumScreen(ui), save_(save), back_(std::move(back)) { read(); }

protected:
    void right_click() override { go("Cancel.wav", back_); }
    void draw_parts(DrawList& list, double a) override {
        game_.fill(list, 0, 0, 640, 480, static_cast<uint32_t>(128 * a) << 24);
        for (int i = 0; i < SaveSlots && i * 2 <= ticks_; ++i) {
            const double y = 48.0 * i, bar = std::min(1.0, (ticks_ - i * 2) / 8.0);
            ui_.window(list, 16, y, 608, 48, bar, 2);
            if (hot(16, y, 608, 48)) game_.fill(list, 24, y + 8, 592, 32, 0x40ffffff);
            ui_.text(list, 32, y + 12, lines_[i], White, bar);
            hits_.push_back({16, y, 608, 48, [this, i] { pick(i); }, ""});
        }
    }

private:
    void read() {
        static constexpr const char* days[7] = {"日", "月", "火", "水", "木", "金", "土"};
        lines_.assign(SaveSlots, "");
        for (int i = 0; i < SaveSlots; ++i) {
            const Json info = game_.engine().save_info(i + 1);
            if (!info.is_object()) continue;
            int y = 0, mo = 0, d = 0, h = 0, mi = 0;
            std::sscanf(info["Time"].as_string().c_str(), "%d-%d-%dT%d:%d", &y, &mo, &d, &h, &mi);
            const int month = info["DateMonth"].as_int(), day = info["DateDay"].as_int();
            // "%s月%s日（%s）%-22s %4d/%02d/%02d %02d:%02d"
            std::string text;
            for (char32_t c : utf8_to_utf32(info["Summary"].as_string())) {
                const std::string more = text + utf32_to_utf8(std::u32string(1, c));
                if (platinum_text_bytes(more) > 22) break;
                text = more;
            }
            text.append(static_cast<size_t>(22 - platinum_text_bytes(text)), ' ');
            char date[32], time[40];
            std::snprintf(date, sizeof date, "%2d月%2d日（", month, day);
            std::snprintf(time, sizeof time, " %4d/%02d/%02d %02d:%02d", y, mo, d, h, mi);
            lines_[i] = std::string(date) + days[(day + 3) % 7] + "）" + text + time;
        }
    }
    void pick(int i) {
        const bool empty = lines_[i].empty();
        if (!save_ && empty) return ui_.sound("Fail.wav");
        ui_.sound("Select.wav");
        PlatinumUi& ui = ui_;
        if (save_) {
            ui.ask("セーブしますか？", [this, i] {
                game_.save_slot(i + 1);
                read();
            });
        } else {
            ui.ask("ロードしますか？", [&ui, i] {
                ui.reset();
                ui.game().close_screen();
                ui.game().load_slot(i + 1);
            });
        }
    }

    bool save_;
    std::function<void()> back_;
    std::vector<std::string> lines_;
};

// --- The settings (0x409a70): four pages, the message window shows how the letters look ---

class SettingsScreen : public PlatinumScreen {
public:
    SettingsScreen(PlatinumUi& ui, std::function<void()> back) : PlatinumScreen(ui), back_(std::move(back)) {}

protected:
    static constexpr double X = 16, Y = 48;

    void right_click() override {
        game_.save_settings();
        go("Cancel.wav", back_);
    }
    void released() override { slider_ = -1; }
    void moved(double x, double) override {
        if (slider_ >= 0 && slider_ < static_cast<int>(sliders_.size())) drag(sliders_[slider_], x);
    }
    bool pressed(double x, double y) override {
        for (size_t i = 0; i < sliders_.size(); ++i)
            if (const Slider& s = sliders_[i]; x >= s.x - 6 && x < s.x + s.w + 6 && y >= s.y && y < s.y + 22) {
                slider_ = static_cast<int>(i);
                drag(s, x);
                return true;
            }
        return false;
    }

    void draw_parts(DrawList& list, double a) override {
        static constexpr const char* tabs[] = {" システム ", "ウィンドウ", "　 文字　 ", "　文字色　"};
        static constexpr const char* helps[] = {"システムの設定を行います。", "ウィンドウの設定を行います。", "文字の設定を行います。",
                                                "文字色の設定を行います。"};
        sliders_.clear();
        help_ = helps[page_];
        game_.fill(list, 0, 0, 640, 480, static_cast<uint32_t>(128 * a) << 24);
        for (int i = 0; i < 4; ++i) {
            ui_.window(list, 16 + 128.0 * i, 0, 128, 48, a);
            choose(list, tabs[i], 30 + 128.0 * i, 12, page_ == i, a, helps[i], [this, i] { page_ = i; });
        }
        ui_.window(list, X, Y, 608, 272, a);
        ui_.window(list, X, 336, 608, 128, a);
        if (page_ == 0) system_page(list, a);
        else if (page_ == 1) window_page(list, a);
        else if (page_ == 2) text_page(list, a);
        else colour_page(list, a);
        // The help is written like a message, over and over.
        const int speed = ui_.option(platinum::TextSpeed);
        if (help_ != shown_help_) shown_help_ = help_, typed_from_ = ticks_;
        const int n = static_cast<int>(ticks_ - typed_from_);
        ui_.message(list, help_, White, speed == 0 ? n / 2 : speed == 1 ? n : n * 2, a);
    }

private:
    struct Slider {
        double x, y, w;
        int steps;
        std::function<void(int)> set;
    };

    void label(DrawList& list, const char* text, double x, double y, double a) { ui_.text(list, X + x, Y + y, text, White, a); }
    void choose(DrawList& list, const std::string& text, double x, double y, bool on, double a, const char* help,
                std::function<void()> click, uint32_t rgb = White) {
        const double w = platinum_text_bytes(text) * PlatinumUi::MenuCell;
        const bool over = hot(x, y, w, 24);
        if (over) {
            help_ = help;
            game_.fill(list, x - 4, y, w + 8, 24, static_cast<uint32_t>(64 * a) << 24 | 0xffffff);
        }
        ui_.text(list, x, y, text, on ? rgb : Grey, a);
        hits_.push_back({x, y, w, 24, [this, f = std::move(click)] {
                             ui_.sound("Select.wav");
                             f();
                         }, ""});
    }
    void option_line(DrawList& list, int which, int value, const char* text, double x, double y, double a, const char* help) {
        choose(list, text, X + x, Y + y, ui_.option(which) == value, a, help, [this, which, value] { ui_.set_option(which, value); });
    }
    // 0x408e00: a line with ticks, what is set filled in the slider's colour.
    void slider(DrawList& list, double x, double y, double w, int steps, int value, uint32_t rgb, double a, const char* help,
                std::function<void(int)> set) {
        x += X, y += Y;
        const uint32_t white = static_cast<uint32_t>(255 * a) << 24 | 0xffffff;
        if (hot(x - 6, y, w + 12, 22)) help_ = help;
        game_.fill(list, x, y + 2, w * value / steps, 18, static_cast<uint32_t>(160 * a) << 24 | rgb);
        game_.fill(list, x, y + 20, w, 1, white);
        for (int i = 0; i <= 8; ++i) game_.fill(list, x + w * i / 8, y + (i % 4 == 0 ? 13 : 16), 1, i % 4 == 0 ? 7 : 4, white);
        game_.fill(list, x + w * value / steps - 1, y, 3, 22, white);
        sliders_.push_back({x, y, w, steps, std::move(set)});
    }
    void drag(const Slider& s, double x) {
        s.set(std::clamp(static_cast<int>((x - s.x) * s.steps / s.w + 0.5), 0, s.steps));
        game_.apply_settings();
    }

    // 0x405849: (5 v - 160) x 500 / 32 hundredths of a dB.
    static float loudness(int v) { return v == 0 ? 0.0f : static_cast<float>(std::pow(10.0, (v - 32) * 0.78125 / 20)); }
    static int step_of(float v) { return v <= 0.0001f ? 0 : std::clamp(static_cast<int>(std::lround(32 + 20 * std::log10(v) / 0.78125)), 0, 32); }

    void system_page(DrawList& list, double a) {
        Settings& s = game_.settings();
        label(list, "音量　      ＢＧＭ", 20, 20, a);
        label(list, "　　　　ＶＯＩＣＥ", 20, 52, a);
        label(list, "　　　　　　　画面", 20, 92, a);
        label(list, "　　　　右クリック", 20, 140, a);
        label(list, "メッセージスキップ", 20, 188, a);
        slider(list, 230, 22, 320, 32, step_of(s.bgm_volume), Yellow, a, "ＢＧＭの音量を変更します。",
               [&s](int v) { s.bgm_volume = loudness(v); });
        slider(list, 230, 54, 320, 32, step_of(s.voice_volume), Yellow, a, "音声の音量を変更します。",
               [&s](int v) { s.voice_volume = loudness(v); });
        auto screen = [&](int mode, const char* text, double x, const char* help) {
            const bool window = s.option(Settings::ScreenModeRow) == 2;
            choose(list, text, X + x, Y + 92, window == (mode == 2), a, help, [this, mode] {
                game_.settings().options[Settings::ScreenModeRow] = mode;
                game_.apply_settings();
            });
        };
        screen(0, "フルスクリーン", 230, "フルスクリーンで表示します。");
        screen(2, "ウィンドウ", 450, "ウィンドウで表示します。");
        const char* right = "右クリックの動作を設定します。";
        option_line(list, platinum::RightClick, 0, "メッセージスキップ", 220, 124, a, right);
        option_line(list, platinum::RightClick, 1, "メニューを開く", 430, 124, a, right);
        option_line(list, platinum::RightClick, 2, "ウィンドウを閉じる", 220, 156, a, right);
        auto skip = [&](int mode, const char* text, double x, const char* help) {
            choose(list, text, X + x, Y + 188, s.option(Settings::SkipModeRow) == mode, a, help,
                   [this, mode] { game_.settings().options[Settings::SkipModeRow] = mode; });
        };
        skip(0, "フル", 290, "すべてのメッセージをスキップします。");
        skip(1, "オート", 470, "メッセージスキップを既読メッセージのみ有効にします。");
        choose(list, "全ての設定をデフォルトに戻す", X + 184, Y + 224, true, a, "すべての設定をデフォルトに戻します。", [this] {
            ui_.ask("デフォルトに戻しますか？", [this] {
                Settings& set = game_.settings();
                set.reset_to_defaults();
                for (int o = platinum::FirstOption; o < platinum::FirstColour + platinum::Colours; ++o) set.options.erase(o);
                set.bgm_volume = set.voice_volume = 1;
                game_.apply_settings();
            });
        }, Yellow);
    }

    static int level(uint32_t rgb, int shift) { return (static_cast<int>(rgb >> shift & 0xff) + 1) >> 4; }
    void colour(DrawList& list, int which, double y, double a, const char* help) { // red, green, blue: 0-16
        const uint32_t rgb = static_cast<uint32_t>(ui_.option(which));
        for (int i = 0; i < 3; ++i) {
            const int shift = 16 - 8 * i;
            slider(list, 144 + 152.0 * i, y, 128, 16, level(rgb, shift), 0xffu << shift, a, help, [this, which, shift](int v) {
                const uint32_t c = static_cast<uint32_t>(ui_.option(which)) & ~(0xffu << shift);
                ui_.set_option(which, static_cast<int>(c | static_cast<uint32_t>(std::min(255, v << 4)) << shift));
            });
        }
    }

    void window_page(DrawList& list, double a) {
        label(list, "フレーム", 40, 92, a);
        label(list, "　　　色", 40, 190, a);
        label(list, "　透明度", 40, 222, a);
        for (int i = 0; i < 8; ++i) {
            const double x = X + 165 + 112 * (i % 4), y = Y + 32 + 80 * (i / 4);
            const bool on = ui_.option(platinum::WindowFrame) == i;
            ui_.window(list, x, y, 80, 64, on ? a : a / 2, 0, i);
            if (hot(x, y, 80, 64)) {
                help_ = "ウィンドウのフレームを変更します。";
                game_.fill(list, x, y, 80, 64, static_cast<uint32_t>(48 * a) << 24 | 0xffffff);
            }
            hits_.push_back({x, y, 80, 64, [this, i] {
                                 ui_.sound("Select.wav");
                                 ui_.set_option(platinum::WindowFrame, i);
                             }, ""});
        }
        colour(list, platinum::WindowColour, 192, a, "ウィンドウの色を変更します。");
        slider(list, 144, 226, 432, 32, ui_.option(platinum::WindowAlpha) >> 3, Yellow, a, "ウィンドウの透明度を変更します。",
               [this](int v) { ui_.set_option(platinum::WindowAlpha, v << 3); });
    }

    void text_page(DrawList& list, double a) {
        using namespace platinum;
        label(list, "　　　フォント", 32, 24, a);
        label(list, "　　　　サイズ", 32, 56, a);
        label(list, "　　　文字修飾", 32, 88, a);
        label(list, "グラデーション", 32, 120, a);
        label(list, "メッセージ速度", 32, 156, a);
        label(list, "　　　表示方法", 32, 204, a);
        auto line = [&](int which, double y, const char* help, std::initializer_list<std::pair<const char*, double>> values, int first = 0) {
            for (const auto& [text, x] : values) option_line(list, which, first++, text, x, y, a, help);
        };
        line(Gothic, 24, "メッセージのフォントを変更します。", {{"明朝体", 250}, {"ゴシック体", 410}});
        line(TextSize, 56, "メッセージの文字サイズを変更します。", {{"小", 250}, {"中", 350}, {"大", 450}});
        line(TextDecoration, 88, "文字の修飾を変更します。", {{"なし", 240}, {"影付き", 330}, {"縁取り", 430}});
        line(TextGradation, 120, "文字のグラデーションを変更します。", {{"なし", 240}, {"タイプＡ", 320}, {"タイプＢ", 420}});
        line(TextSpeed, 156, "メッセージの表示速度を変更します。", {{"低速", 240}, {"通常", 340}, {"高速", 440}});
        const char* how = "メッセージの表示方法を変更します。";
        line(TextAppears, 188, how, {{"タイプＡ", 220}, {"タイプＢ", 320}, {"タイプＣ", 420}});
        line(TextAppears, 220, how, {{"タイプＤ", 220}, {"タイプＥ", 320}, {"タイプＦ", 420}}, 3);
    }

    void colour_page(DrawList& list, double a) {
        const std::string hero = game_.engine().vm().hero_name(0) + "　" + game_.engine().vm().hero_name(1);
        const std::string names[] = {hero, "白坂　雪音", "藤野 あられ", "金城　風花", "宗谷　真希", "宗谷　美希", "　その他　", " 過去ログ"};
        for (int i = 0; i < platinum::Colours; ++i) {
            ui_.text(list, X + 20, Y + 22 + 29 * i, names[i], static_cast<uint32_t>(ui_.option(platinum::FirstColour + i)), a);
            colour(list, platinum::FirstColour + i, 24 + 29.0 * i, a, "文字色を変更します。");
        }
    }

    std::function<void()> back_;
    int page_ = 0, slider_ = -1;
    std::vector<Slider> sliders_;
    std::string help_, shown_help_;
    int64_t typed_from_ = 0;
};

// --- The hero's names (0x40a300); a text box takes the place of its table of letters ---

class Names : public PlatinumScreen {
public:
    Names(PlatinumUi& ui, std::function<void()> done, std::function<void()> back)
        : PlatinumScreen(ui), done_(std::move(done)), back_(std::move(back)) {
        for (int i = 0; i < 2; ++i) name_[i] = game_.engine().vm().hero_name(i);
    }

protected:
    void right_click() override { go("Cancel.wav", back_); }
    void draw_parts(DrawList& list, double a) override {
        game_.fill(list, 0, 0, 640, 480, static_cast<uint32_t>(128 * a) << 24);
        ui_.window(list, 144, 152, 352, 176, a);
        ui_.text(list, 172, 176, "名前：", White, a);
        for (int i = 0; i < 2; ++i) {
            const double x = 244 + 112.0 * i;
            game_.fill(list, x, 200, 92, 1, static_cast<uint32_t>(255 * a) << 24 | 0xffffff);
            entry(list, name_[i], x + 8, 174, 92, a, [this, i, x] {
                ui_.sound("Select.wav");
                game_.edit_text(x, 172, 92, 28, name_[i], 6, [this, i](bool ok, const std::string& text) {
                    if (ok && !text.empty()) name_[i] = text;
                });
            });
        }
        entry(list, "デフォルト", 172, 224, 120, a, [this] {
            ui_.sound("Select.wav");
            name_[0] = platinum::Surname, name_[1] = platinum::GivenName;
        });
        entry(list, "決定", 172, 252, 120, a, [this] {
            ui_.sound("Select.wav");
            ui_.ask("主人公の名前は" + name_[0] + " " + name_[1] + "でよろしいですか？", [this] {
                game_.engine().vm().name_hero(name_[0], name_[1]);
                ui_.later(done_);
            });
        });
        entry(list, "戻る", 172, 280, 120, a, [this] { go("Cancel.wav", back_); });
    }

private:
    std::function<void()> done_, back_;
    std::string name_[2];
};

// --- The title (0x411a80) ---

class Title : public PlatinumScreen {
public:
    explicit Title(PlatinumUi& ui) : PlatinumScreen(ui) {
        for (int i = 0; i < 60; ++i) flakes_.push_back(flake(dice(480) * 256));
    }

protected:
    void right_click() override {
        if (extras_) go("Cancel.wav", [this] { turn(false); });
    }
    void step() override {
        for (Flake& f : flakes_) {
            f.y += f.speed;
            f.x += f.wind;
            if (f.y > 500 * 256) f = flake(-20 * 256);
        }
        for (int i = 0; i < 9; ++i) glow_[i] = std::clamp(glow_[i] + (i == over_ ? 8 : -8), 0, 128);
        if (++shown_ > 1 << 20) shown_ = 1 << 20;
    }
    void draw_parts(DrawList& list, double a) override {
        ui_.picture(list, "Title_bg.bmp", 0, 0, a);
        for (const Flake& f : flakes_) game_.draw_spm(list, "Snow.ani", f.frame, f.x >> 8, f.y >> 8, 0.75 * a, 0x100);
        ui_.picture(list, "Giga2001.bmp", 480, 440, a, true);
        over_ = -1;
        const int first = extras_ ? 5 : 0, n = extras_ ? 4 : 5;
        for (int i = 0; i < n; ++i) {
            const int item = first + i;
            const double y = extras_ ? i * 48 + 240 : (3 * i + 15) * 16;
            const double come = std::clamp((shown_ - 4 * i) / 32.0, 0.0, 1.0);
            double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            if (come <= 0 || !game_.spm_rect("TitleMenu.ani", item, x0, y0, x1, y1)) continue;
            if (hot(320 + x0, y + y0, x1 - x0, y1 - y0)) over_ = item;
            ui_.frame(list, "TitleMenu.ani", item, 320, y, come * a, glow_[item] / 256.0);
            hits_.push_back({320 + x0, y + y0, x1 - x0, y1 - y0, [this, item] { pick(item); }, ""});
        }
    }

private:
    struct Flake { int x, y, speed, wind, frame; };
    int dice(int n) {
        seed_ = seed_ * 214013u + 2531011u;
        return static_cast<int>(seed_ >> 16 & 0x7fff) % n;
    }
    Flake flake(int y) {
        const int kind = dice(3); // the farther the slower
        return {dice(640) * 256, y, (3 - kind) * 128 + dice(128), dice(129) - 64, kind};
    }
    void turn(bool extras) { extras_ = extras, shown_ = 0; }
    void pick(int item) {
        PlatinumUi& ui = ui_;
        Game& g = game_;
        auto title = [&ui] { ui.show(make_platinum_title(ui)); };
        switch (item) {
        case 0:
            go("Select.wav", [&ui, &g, title] {
                ui.show(make_platinum_names(ui, [&ui, &g] {
                    ui.reset();
                    g.start_parfait_scenario("0101.bin");
                }, title));
            });
            break;
        case 1: go("Select.wav", [&ui, title] { ui.show(make_platinum_saves(ui, false, title)); }); break;
        case 2: go("Select.wav", [&ui, title] { ui.show(make_platinum_settings(ui, title)); }); break;
        case 3: go("Select.wav", [this] { turn(true); }); break;
        case 4:
            ui_.sound("Select.wav");
            ui.ask("終了しますか？", [&g] { g.begin_exit(); });
            break;
        case 5: case 6: case 7: go("Select.wav", [&ui, item] { ui.show(make_platinum_extras(ui, item - 5)); }); break;
        case 8: go("Cancel.wav", [this] { turn(false); }); break;
        }
    }

    std::vector<Flake> flakes_;
    uint32_t seed_ = 7;
    bool extras_ = false;
    int glow_[9] = {}, over_ = -1, shown_ = 0;
};

// --- The extras: pictures, scenes (sixteen a page) and music ---

class Extras : public PlatinumScreen {
public:
    Extras(PlatinumUi& ui, int mode) : PlatinumScreen(ui), mode_(mode) {
        cg_ = game_.engine().int_table("CGMode.dat");
        if (auto names = game_.engine().read_any("SceneInfo.dat"))
            for (int i = 0; i < platinum::Scenes && names->size() >= 64u * (i + 1); ++i)
                titles_.push_back(sjis_to_utf8(std::string(reinterpret_cast<const char*>(names->data()) + 64 * i + 32)));
    }

protected:
    void right_click() override {
        if (!pictures_.empty()) next_picture();
        else leave();
    }
    bool pressed(double, double) override {
        if (pictures_.empty()) return false;
        next_picture();
        return true;
    }
    void step() override {
        for (int& g : glow_) g = std::max(0, g - 16);
        if (since_ < 64) ++since_;
    }
    void draw_parts(DrawList& list, double a) override {
        if (!pictures_.empty()) {
            if (!before_.empty() && since_ < 32) ui_.picture(list, before_, 0, 0);
            else game_.fill(list, 0, 0, 640, 480, 0xff000000);
            ui_.picture(list, pictures_.front(), 0, 0, std::min(1.0, since_ / 32.0));
            return;
        }
        if (mode_ == 2) return draw_music(list, a);
        ui_.picture(list, "CGModeBG.bmp", 0, 0, a);
        static constexpr int xs[4] = {34, 176, 336, 478};
        const int count = mode_ == 0 ? static_cast<int>(cg_.size()) : platinum::Scenes, from = page_ * 16;
        for (int i = 0; i < 16 && from + i < count; ++i) {
            const int item = from + i;
            if (!seen(item)) continue;
            const double x = xs[i % 4] + 64, y = i / 4 * 110 + 60, come = std::clamp((ticks_ - i) / 16.0, 0.0, 1.0);
            const bool over = hot(x - 64, y - 48, 128, 96);
            if (over) glow_[i] = std::min(96, glow_[i] + 32);
            ui_.frame(list, mode_ == 0 ? "CGMode.ani" : "ReplayMode.ani", item, x, y, come * a, glow_[i] / 256.0);
            if (over && mode_ == 1 && item < static_cast<int>(titles_.size())) {
                const int w = platinum_text_bytes(titles_[item]) * PlatinumUi::MenuCell + 16;
                game_.fill(list, 152, 446, w, 28, 0xa0000000);
                ui_.text(list, 160, 448, titles_[item], White);
            }
            hits_.push_back({x - 64, y - 48, 128, 96, [this, item] { pick(item); }, ""});
        }
        button(list, 0, 34, a, [this] { leave(); });
        if (mode_ == 0) {
            const int pages = (count + 15) / 16;
            if (page_ > 0) button(list, 1, 430, a, [this] { turn(-1); });
            if (page_ + 1 < pages) button(list, 2, 520, a, [this] { turn(1); });
        }
    }

private:
    void leave() {
        go("Cancel.wav", [&ui = ui_, &g = game_, music = mode_ == 2] {
            if (music) g.stop_bgm(500);
            ui.show(make_platinum_title(ui));
        });
    }
    void turn(int d) {
        ui_.sound("Select.wav");
        page_ += d;
        ticks_ = 0;
    }
    void button(DrawList& list, int frame, double x, double a, std::function<void()> click) {
        ui_.frame(list, "Button.ani", frame, x, 442, a, hot(x, 442, 88, 36) ? 0.4 : 0);
        hits_.push_back({x, 442, 88, 36, std::move(click), ""});
    }
    bool seen(int item) const {
        Engine& e = game_.engine();
        if (e.vm().unlock_all) return true;
        const GlobalData& global = e.vm().global();
        if (mode_ == 1) {
            const auto list = global.lists.find(0x166);
            if (list == global.lists.end()) return false;
            const auto it = list->second.find(item);
            return it != list->second.end() && it->second != 0;
        }
        return std::any_of(cg_[item].begin(), cg_[item].end(), [&](int row) { return row >= 0 && global.seen_visuals.count(row); });
    }
    void pick(int item) {
        ui_.sound("Select.wav");
        if (mode_ == 1) {
            ui_.later([&ui = ui_, &g = game_, item] {
                ui.reset();
                g.start_extra(2, item);
            });
            return;
        }
        Engine& e = game_.engine();
        const GlobalData& global = e.vm().global();
        for (int row : cg_[item])
            if (row >= 0 && (e.vm().unlock_all || global.seen_visuals.count(row))) {
                const auto picture = e.background(row, ImageEffect{});
                if (picture.image.valid()) pictures_.push_back(picture.image.file);
            }
        before_.clear();
        since_ = 0;
    }
    void next_picture() {
        before_ = pictures_.front();
        pictures_.erase(pictures_.begin());
        since_ = 0;
        ticks_ = pictures_.empty() ? 32 : ticks_;
    }
    void draw_music(DrawList& list, double a) {
        ui_.picture(list, "MusicModeBG.bmp", 0, 0, a);
        for (int i = 0; i < platinum::Tracks; ++i) {
            const double x = 152 - 8.0 * i, y = 40 + 36.0 * i; // 0x410c5c
            const bool over = hot(x, y, 392, 28);
            ui_.frame(list, "MusicMode.ani", i, x, y, std::clamp((ticks_ - 2 * i) / 16.0, 0.0, 1.0), i == track_ ? 0.5 : over ? 0.25 : 0);
            hits_.push_back({x, y, 392, 28, [this, i] {
                                 track_ = i;
                                 game_.play_bgm_row(i);
                             }, ""});
        }
        auto control = [&](int frame, double y, std::function<void()> click) {
            ui_.frame(list, "Button2.ani", frame, 528, y, a, hot(528, y, 96, 40) ? 0.4 : 0);
            hits_.push_back({528, y, 96, 40, std::move(click), ""});
        };
        control(0, 312, [this] { if (track_ >= 0) game_.play_bgm_row(track_); });
        control(1, 368, [this] { track_ = -1, game_.stop_bgm(0); });
        control(2, 424, [this] { leave(); });
    }

    int mode_, page_ = 0, track_ = -1, since_ = 0;
    int glow_[16] = {};
    std::vector<std::vector<int>> cg_;
    std::vector<std::string> titles_, pictures_;
    std::string before_;
};

} // namespace

std::unique_ptr<GameScreen> make_platinum_title(PlatinumUi& ui) { return std::make_unique<Title>(ui); }
std::unique_ptr<GameScreen> make_platinum_menu(PlatinumUi& ui) { return std::make_unique<Menu>(ui); }
std::unique_ptr<GameScreen> make_platinum_saves(PlatinumUi& ui, bool save, std::function<void()> back) {
    return std::make_unique<Saves>(ui, save, std::move(back));
}
std::unique_ptr<GameScreen> make_platinum_settings(PlatinumUi& ui, std::function<void()> back) {
    return std::make_unique<SettingsScreen>(ui, std::move(back));
}
std::unique_ptr<GameScreen> make_platinum_names(PlatinumUi& ui, std::function<void()> done, std::function<void()> back) {
    return std::make_unique<Names>(ui, std::move(done), std::move(back));
}
std::unique_ptr<GameScreen> make_platinum_extras(PlatinumUi& ui, int mode) { return std::make_unique<Extras>(ui, mode); }

} // namespace nexas
