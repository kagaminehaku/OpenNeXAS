// Platinum's story windows: the message, the speaker's name, the date, the buttons, a choice, a question; and what its
// scripts put over the picture (platinum.h). Places and speeds are Platinum.exe's.
#include "games/platinum/platinum_ui.h"

#include <algorithm>
#include <cmath>

namespace nexas {
namespace {

constexpr double WindowX = 16, WindowY = 336; // 0x40fb70
constexpr int WindowW = 608, WindowH = 128;
constexpr double TextX = 36, TextY = 356, TextRight = 592;
constexpr struct { int x, w; } kButtons[5] = {{448, 48}, {496, 32}, {528, 32}, {560, 32}, {592, 32}};
constexpr int ButtonY = 300;
constexpr double QuestionTop = 160;
constexpr const char* kWeekdays[7] = {"日", "月", "火", "水", "木", "金", "土"};

double part(int v) { return std::clamp(v, 0, 256) / 256.0; }
int toward(int v, bool up, int by) { return std::clamp(v + (up ? by : -by), 0, 256); }

bool wide(char32_t c) { return !(c < 0x80 || (c >= 0xff61 && c <= 0xff9f)); }

std::string hex6(uint32_t rgb) {
    char s[8];
    std::snprintf(s, sizeof s, "%06x", static_cast<unsigned>(rgb & 0xffffff));
    return s;
}

} // namespace

// --- Drawing ---

int PlatinumUi::option(int which) const {
    const auto& options = game_.settings().options;
    const auto it = options.find(which);
    return it == options.end() ? platinum::option_default(which) : it->second;
}

void PlatinumUi::set_option(int which, int value) { game_.settings().options[which] = value; }

std::string PlatinumUi::font_file() const {
    static constexpr const char* sizes[] = {"0922", "1024", "1228"};
    return std::string(option(platinum::Gothic) ? "g" : "m") + sizes[std::clamp(option(platinum::TextSize), 0, 2)] + ".fnt";
}

static std::string text_picture(const PlatinumUi& ui, const std::string& font, uint32_t rgb, const std::string& text) {
    return "text|" + font + "|" + hex6(rgb) + "|" + std::to_string(ui.option(platinum::TextDecoration)) + "|" +
           std::to_string(ui.option(platinum::TextGradation)) + "|" + text;
}

void PlatinumUi::text(DrawList& list, double x, double y, const std::string& text, uint32_t rgb, double alpha) const {
    if (text.empty() || alpha <= 0) return;
    game_.draw_texture(list, {"@platinum", text_picture(*this, MenuFont, rgb, text)}, x, y, platinum_text_bytes(text) * MenuCell, 24, alpha);
}

void PlatinumUi::glyphs(DrawList& list, const std::string& font, double x, double y, const std::u32string& text, size_t shown,
                        uint32_t rgb, double alpha) const {
    const int cell = font[2] == '9' ? 9 : font[2] == '0' ? 10 : 12, height = font[2] == '9' ? 22 : font[2] == '0' ? 24 : 28;
    for (size_t i = 0; i < text.size() && i < shown; ++i) {
        const int w = wide(text[i]) ? 2 * cell : cell;
        if (text[i] != U' ' && text[i] != U'\u3000')
            game_.draw_texture(list, {"@platinum", text_picture(*this, font, rgb, utf32_to_utf8(text.substr(i, 1)))}, x, y, w, height, alpha);
        x += w;
    }
}

void PlatinumUi::window(DrawList& list, double x, double y, int w, int h, double alpha, int shape, int frame) const {
    if (alpha <= 0) return;
    const std::string name = "window|" + std::to_string(shape) + "|" + std::to_string(frame >= 0 ? frame : option(platinum::WindowFrame)) +
                             "|" + std::to_string(w) + "|" + std::to_string(h) + "|" + hex6(option(platinum::WindowColour)) + "|" +
                             std::to_string(option(platinum::WindowAlpha));
    game_.draw_texture(list, {"@platinum", name}, x, y, w, h, alpha);
}

void PlatinumUi::picture(DrawList& list, const std::string& file, double x, double y, double alpha, bool keyed) const {
    const AssetRef ref = game_.engine().find(file, {"System", "Visual", "Bg"});
    int w = 0, h = 0;
    if (ref.valid() && game_.engine().size_of(ref, w, h)) {
        TextureKey key{ref.archive, ref.file};
        key.keyed = keyed;
        game_.draw_texture(list, key, x, y, w, h, alpha);
    }
}

void PlatinumUi::frame(DrawList& list, const std::string& file, int frame, double x, double y, double alpha, double glow) const {
    game_.draw_spm(list, file, frame, x, y, alpha);
    if (glow > 0) game_.draw_spm(list, file, frame, x, y, glow * alpha, 0x20);
}

// 0x413e60: a row ends before the letter that would pass the window's edge; up to two that must not start a row stay on it.
std::vector<PlatinumUi::Row> PlatinumUi::rows(const std::u32string& text) const {
    static const std::u32string not_first = U"、。，．・：；？！ー―～…‥」』）］｝】〉》ぁぃぅぇぉっゃゅょァィゥェォッャュョヵヶ々";
    const std::string font = font_file();
    const int cell = font[2] == '9' ? 9 : font[2] == '0' ? 10 : 12;
    std::vector<Row> rows{{0, {}}};
    double x = TextX;
    int over = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        const double w = wide(text[i]) ? 2 * cell : cell;
        if (text[i] == U'\n') {
            rows.push_back({i + 1, {}});
            x = TextX, over = 0;
            continue;
        }
        if (x + w > TextRight && !(over < 2 && not_first.find(text[i]) != std::u32string::npos)) {
            rows.push_back({i, {}});
            x = TextX, over = 0;
        } else if (x + w > TextRight) {
            ++over;
        }
        rows.back().text += text[i];
        x += w;
    }
    return rows;
}

void PlatinumUi::message(DrawList& list, const std::string& text, uint32_t rgb, int shown, double alpha) const {
    const std::string font = font_file();
    const int pitch = (font[2] == '9' ? 22 : font[2] == '0' ? 24 : 28) + 2;
    double y = TextY;
    for (const Row& row : rows(utf8_to_utf32(text))) {
        if (static_cast<int>(row.from) < shown) glyphs(list, font, TextX, y, row.text, static_cast<size_t>(shown) - row.from, rgb, alpha);
        y += pitch;
    }
}

void PlatinumUi::schedule_typing(const MessageText& message, std::vector<int>& times) const {
    const int speed = option(platinum::TextSpeed); // 0x4146e0: a letter every 2 frames, every frame, 2 a frame
    times.resize(message.text.size());
    for (size_t i = 0; i < times.size(); ++i)
        times[i] = static_cast<int>(speed == 0 ? (i + 1) * 2000 / 60 : speed == 1 ? (i + 1) * 1000 / 60 : (i + 1) * 500 / 60);
}

void PlatinumUi::sound(const char* file) const {
    const AssetRef ref = game_.engine().find(file, {"Se", "System"});
    if (!ref.valid()) return;
    Json j = Json::object();
    j["Op"] = "play";
    j["Archive"] = ref.archive;
    j["File"] = ref.file;
    j["Channel"] = std::string("sys") + file;
    j["Volume"] = static_cast<double>(game_.settings().system_volume);
    j["Loop"] = false;
    j["FadeMs"] = 0;
    game_.request(j);
}

// --- Objects and snow ---

int PlatinumUi::dice(int n) {
    seed_ = seed_ * 214013u + 2531011u;
    return static_cast<int>(seed_ >> 16 & 0x7fff) % n;
}

void PlatinumUi::reset() {
    objects_.clear();
    flakes_.clear();
    window_ = name_ = date_ = choice_ = read_back_ = 0;
    shown_name_.clear();
}

void PlatinumUi::draw_objects(DrawList& list) const {
    for (const auto& [slot, o] : objects_) {
        if (o.fx.type == platinum::FlashEffect) {
            if (o.value > 0) {
                game_.fill(list, 0, 0, 640, 480, static_cast<uint32_t>(o.value * 255 / 256) << 24 | 0xffffff, DrawWorld);
            }
            continue;
        }
        const std::string file = platinum::object_file(o.fx.args[0]);
        const int frame = game_.spm_frame(file, o.fx.args[1], o.ticks);
        if (frame < 0) continue;
        const size_t first = list.items.size();
        const double x = o.x >> 8, y = o.y >> 8;
        const bool white = (o.fx.type & 0xff) == 6; // 0x420d00: opaque, out of the white
        if (white) game_.draw_spm(list, file, frame, x, y, 1 - part(o.value), 0x20);
        else game_.draw_spm(list, file, frame, x, y, part(o.value));
        for (size_t i = first; i < list.items.size(); ++i) list.items[i].flags |= DrawWorld;
    }
    const size_t first = list.items.size();
    for (const Flake& f : flakes_) game_.draw_spm(list, "Snow.ani", f.frame, f.x >> 8, f.y >> 8, 0.75 * part(f.value), 0x100);
    for (size_t i = first; i < list.items.size(); ++i) list.items[i].flags |= DrawWorld;
}

// --- A frame ---

void PlatinumUi::step() {
    if (later_) {
        auto f = std::move(later_);
        later_ = nullptr;
        f();
    }
    if (question_) {
        question_->alpha = toward(question_->alpha, !question_->closing, 16);
        if (question_->closing && question_->alpha == 0) {
            auto q = std::move(question_);
            if (q->answer ? q->yes : q->no) (q->answer ? q->yes : q->no)();
        }
    }
    const SceneState& scene = game_.engine().scene();
    // The objects (0x40c9e0): 8 of 256 a frame in and out; a flash goes in 25.
    for (const auto& [slot, fx] : scene.parfait_effects) {
        auto it = objects_.find(slot);
        if (it != objects_.end() && it->second.fx.serial == fx.serial) continue;
        Object o;
        o.fx = fx;
        if (fx.type == platinum::FlashEffect) o.value = 256;
        else o.x = fx.args[2] * 256, o.y = fx.args[3] * 256, o.speed = fx.args[5];
        objects_[slot] = o;
    }
    const bool hurry = game_.fast() && !scene.no_fast_forward;
    for (auto it = objects_.begin(); it != objects_.end();) {
        Object& o = it->second;
        if (o.fx.type == platinum::FlashEffect) {
            o.value -= 10;
            it = o.value <= 0 && !scene.parfait_effects.count(it->first) ? objects_.erase(it) : std::next(it);
            continue;
        }
        if (!scene.parfait_effects.count(it->first)) o.state = 2;
        ++o.ticks;
        if (o.state == 0 && (o.value += 8) >= 256) o.value = 256, o.state = 1;
        if (o.state == 2) o.value -= 8;
        if (o.state == 2 && (o.value <= 0 || hurry)) {
            it = objects_.erase(it);
            continue;
        }
        const int change = o.fx.args[6], end = o.fx.args[7];
        if (o.speed != end) {
            o.speed += change;
            if (change > 0 ? o.speed > end : o.speed < end) o.speed = end;
        }
        const double a = o.fx.args[4] * 6.283185307179586 / 256;
        o.x += static_cast<int>(std::cos(a) * o.speed);
        o.y += static_cast<int>(std::sin(a) * o.speed);
        ++it;
    }
    // The snow (0x415690): a flake every other frame.
    if (scene.snowing && ++snow_ticks_ % 2 == 0) {
        Flake f{};
        f.value = 256;
        f.x = dice(640) * 256;
        const int speed = dice(1280) + 128;
        f.speed = speed;
        f.frame = speed < 512 ? 2 : speed < 896 ? 1 : 0;
        f.y = game_.engine().vm().read_sys_var(platinum::LowSnow) ? 160 * 256 : -20 * 256;
        flakes_.push_back(f);
    }
    for (Flake& f : flakes_) {
        f.y += f.speed;
        if (!scene.snowing) f.value -= 8;
    }
    flakes_.erase(std::remove_if(flakes_.begin(), flakes_.end(), [&](const Flake& f) { return f.y >= 500 * 256 || f.value <= 0 || hurry; }), flakes_.end());

    if (message_ != scene.message_serial) message_ = scene.message_serial, read_back_ = 0;
    // The windows: 16 of 256 a frame.
    const int by = hurry ? 256 : 16;
    const bool open = scene.window_visible && !game_.window_hidden_;
    window_ = toward(window_, open, by);
    const bool named = open && !scene.speaker.empty();
    if (named && shown_name_ != scene.speaker) {
        shown_name_ = scene.speaker;
        const int who = scene.speaker_char;
        name_colour_ = static_cast<uint32_t>(option(platinum::FirstColour + (who >= 0 && who < 6 ? who : 6)));
    }
    name_ = toward(name_, named, by);
    date_ = toward(date_, open && scene.day_window_visible && scene.date_month > 0, by);
    const bool choosing = game_.waiting_ == WaitKind::Choice && !scene.choices.empty();
    choice_ = toward(choice_, choosing, by);
    if (!choosing) line_ = -1;
    if (!open || game_.waiting_ != WaitKind::Click) button_ = -1;
    for (int i = 0; i < 5; ++i) // 0x40ffa0: a button under the pointer pulses
        button_glow_[i] = i == button_ ? static_cast<int>(64 + 64 * std::sin(game_.now() * 0.006)) : std::max(0, button_glow_[i] - 8);
    for (int i = 0; i < 2; ++i) line_glow_[i] = std::clamp(line_glow_[i] + (i == line_ ? 16 : -16), 0, 128);
}

// --- The windows ---

double PlatinumUi::choice_left() const { // 0x40f4f4: as wide as the longer line
    int n = 0;
    for (const Choice& c : game_.engine().scene().choices) n = std::max(n, platinum_text_bytes(c.text));
    return 288 - 5 * n;
}

void PlatinumUi::draw(DrawList& list) {
    const SceneState& scene = game_.engine().scene();
    if (window_ > 0) {
        const double a = part(window_);
        window(list, WindowX, WindowY, WindowW, WindowH, a);
        if (read_back_ > 0 && read_back_ < static_cast<int>(scene.history.size())) {
            const auto& line = scene.history[scene.history.size() - 1 - static_cast<size_t>(read_back_)];
            message(list, line.text, static_cast<uint32_t>(option(platinum::FirstColour + 7)), 1 << 20, a);
        } else if (!scene.message.text.empty()) {
            const int who = scene.speaker_char;
            message(list, utf32_to_utf8(scene.message.text),
                    static_cast<uint32_t>(option(platinum::FirstColour + (who >= 0 && who < 6 ? who : 6))),
                    game_.typing_ ? game_.shown_chars_ : 1 << 20, a);
        }
        if (!game_.engine().scene().no_fast_forward)
            for (int i = 0; i < 5; ++i) {
                window(list, kButtons[i].x, ButtonY, kButtons[i].w, 32, a, 3 + i);
                const int glow = i == 3 && game_.skip_ ? 128 : button_glow_[i];
                if (glow > 0) {
                    window(list, kButtons[i].x, ButtonY, kButtons[i].w, 32, a * glow / 256, 3 + i);
                    list.items.back().aux = 0x100;
                }
            }
    }
    if (name_ > 0) { // 0x4046d0
        window(list, 16, 288, 128, 48, part(name_), 1);
        text(list, 16 + (112 - platinum_text_bytes(shown_name_) * MenuCell) / 2 + 8, 300, shown_name_, name_colour_, part(name_));
    }
    if (date_ > 0) { // 0x40d930: "%2d月%2d日（%s）"
        const double a = part(date_);
        window(list, 8, 8, 200, 48, a, 2);
        char month[8], day[8];
        std::snprintf(month, sizeof month, "%2d", scene.date_month);
        std::snprintf(day, sizeof day, "%2d", scene.date_day);
        const std::string weekday = kWeekdays[std::clamp(scene.date_weekday, 0, 6)];
        const uint32_t number = 0x80ffff, white = 0xffffff;
        text(list, 18, 20, month, number, a);
        text(list, 38, 20, "月", white, a);
        text(list, 58, 20, day, number, a);
        text(list, 78, 20, "日（", white, a);
        text(list, 118, 20, weekday, scene.date_weekday == 0 ? 0xff8080 : white, a);
        text(list, 138, 20, "）", white, a);
    }
    if (choice_ > 0 && !scene.choices.empty()) {
        const double left = choice_left(), a = part(choice_);
        window(list, left, 160, static_cast<int>(640 - 2 * left), 88, a);
        for (size_t i = 0; i < scene.choices.size() && i < 2; ++i) {
            const double y = 180 + 24.0 * i;
            text(list, left + 20, y, scene.choices[i].text, 0xffffff, a);
            if (line_glow_[i] > 0)
                game_.fill(list, left + 16, y, 640 - 2 * left - 32, 24, static_cast<uint32_t>(line_glow_[i] * 255 / 256 * a) << 24 | 0xffffff);
        }
    }
}

void PlatinumUi::ask(const std::string& question, std::function<void()> yes, std::function<void()> no) {
    question_ = std::make_unique<Question>();
    question_->text = question;
    question_->yes = std::move(yes);
    question_->no = std::move(no);
}

void PlatinumUi::draw_question(DrawList& list) const { // 0x4147f0
    if (!question_) return;
    const Question& q = *question_;
    const double a = part(q.alpha);
    game_.fill(list, 0, 0, 640, 480, static_cast<uint32_t>(96 * a) << 24);
    window(list, 0, QuestionTop, 640, 80, a);
    text(list, (640 - platinum_text_bytes(q.text) * MenuCell) / 2, QuestionTop + 12, q.text, 0xffff00, a);
    text(list, 228, QuestionTop + 48, " はい ", 0xffffff, a);
    text(list, 352, QuestionTop + 48, "いいえ", 0xffffff, a);
    if (q.hover >= 0) game_.fill(list, 212 + 124 * q.hover, QuestionTop + 48, 92, 24, static_cast<uint32_t>(96 * a) << 24 | 0xffffff);
}

// --- Input ---

void PlatinumUi::answer(bool yes) {
    if (question_->closing) return;
    question_->closing = true;
    question_->answer = yes;
    sound(yes ? "Select.wav" : "Cancel.wav");
}

bool PlatinumUi::question_pointer(int type, double x, double y, int button) {
    if (!question_) return false;
    const bool row = y >= QuestionTop + 48 && y < QuestionTop + 72;
    question_->hover = row && x >= 212 && x < 304 ? 0 : row && x >= 336 && x < 428 ? 1 : -1;
    if (type == 1 && button == 1) answer(false);
    else if (type == 1 && button == 0 && question_->hover >= 0) answer(question_->hover == 0);
    return true;
}

bool PlatinumUi::in_story() const {
    return (game_.waiting_ == WaitKind::Click || game_.waiting_ == WaitKind::Choice) && !game_.engine().scene().no_fast_forward;
}

void PlatinumUi::read_back(int d) {
    const int n = static_cast<int>(game_.engine().scene().history.size());
    const int to = read_back_ + d;
    if (to < 0 || to >= n || game_.typing_) return sound("Fail.wav");
    read_back_ = to;
}

void PlatinumUi::press(int button) {
    if (button != 1 && button != 2) read_back_ = 0;
    switch (button) {
    case 0:
        sound("Select.wav");
        show(make_platinum_menu(*this));
        break;
    case 1: read_back(1); break;
    case 2: read_back(-1); break;
    case 3:
        if (game_.waiting_ == WaitKind::Choice) return sound("Fail.wav");
        sound("Select.wav");
        game_.toggle_skip();
        break;
    case 4:
        sound("Select.wav");
        game_.window_hidden_ = true;
        break;
    }
}

void PlatinumUi::pick(int line) {
    sound("Select.wav");
    game_.engine().record_choice(line);
    game_.continue_vm(line);
}

std::unique_ptr<GameScreen> PlatinumUi::title() { return make_platinum_title(*this); }
std::unique_ptr<GameScreen> PlatinumUi::saves(bool save) { return make_platinum_saves(*this, save, [this] { game_.close_screen(); }); }
std::unique_ptr<GameScreen> PlatinumUi::settings() { return make_platinum_settings(*this, [this] { game_.close_screen(); }); }
std::unique_ptr<GameScreen> PlatinumUi::extras(int mode) { return make_platinum_extras(*this, std::min(mode, 2)); }

void PlatinumUi::show(std::unique_ptr<GameScreen> screen) {
    game_.closing_screens_.clear();
    game_.screen_ = std::move(screen);
}

bool PlatinumUi::pointer(int type, double x, double y, int button) {
    const SceneState& scene = game_.engine().scene();
    if (type == 0) {
        int over = -1;
        for (int i = 0; i < 5; ++i)
            if (y >= ButtonY && y < ButtonY + 32 && x >= kButtons[i].x && x < kButtons[i].x + kButtons[i].w) over = i;
        button_ = window_ == 256 && in_story() ? over : -1;
        line_ = -1;
        if (choice_ == 256 && x >= choice_left() + 16 && x < 624 - choice_left() && y >= 180)
            if (const int line = static_cast<int>(y - 180) / 24; line < static_cast<int>(scene.choices.size())) line_ = line;
        return true;
    }
    if (type != 1) return true;
    pointer(0, x, y, 0);
    if (game_.window_hidden_) {
        game_.window_hidden_ = false;
        return true;
    }
    if (game_.skip_) {
        game_.toggle_skip();
        if (game_.waiting_ != WaitKind::Choice) return true;
    }
    if (button == 1) {
        if (!in_story()) return true;
        const int does = option(platinum::RightClick); // 0x40dfe0
        press(does == 0 ? 3 : does == 1 ? 0 : 4);
        return true;
    }
    if (button != 0) return true;
    if (button_ >= 0) press(button_);
    else if (game_.waiting_ == WaitKind::Choice) {
        if (line_ >= 0) pick(line_);
    } else if (read_back_ > 0) read_back_ = 0;
    else if (in_story()) game_.advance();
    return true;
}

bool PlatinumUi::wheel(double dy) {
    if (!in_story() || window_ < 256) return true;
    if (dy > 0) read_back(1);
    else if (read_back_ > 0) read_back(-1);
    else if (game_.waiting_ == WaitKind::Click) game_.advance();
    return true;
}

bool PlatinumUi::key(const std::string& name) {
    if (question_) {
        if (name == "Left" || name == "Right") question_->hover = name == "Left" ? 0 : 1;
        else if (name == "Escape") answer(false);
        else if ((name == "Return" || name == "Enter" || name == "Space") && question_->hover >= 0) answer(question_->hover == 0);
        return true;
    }
    if (game_.screen_ || !in_story()) return false;
    if (name == "Return" || name == "Enter" || name == "Space") {
        if (game_.window_hidden_) game_.window_hidden_ = false;
        else if (game_.waiting_ == WaitKind::Choice) {
            if (line_ >= 0) pick(line_);
        } else if (read_back_ > 0) read_back_ = 0;
        else game_.advance();
        return true;
    }
    if (game_.waiting_ == WaitKind::Choice && (name == "Up" || name == "Down")) {
        line_ = name == "Up" ? 0 : 1;
        return true;
    }
    if (name == "Left" || name == "Right") {
        read_back(name == "Left" ? 1 : -1);
        return true;
    }
    if (name == "Escape") {
        press(0);
        return true;
    }
    return false;
}

} // namespace nexas
