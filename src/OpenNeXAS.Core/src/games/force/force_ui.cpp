// BALDR FORCE's story windows: the texts in their boxes, a choice, a question, the menu at the side, and what its scripts let
// play over the picture (force.h). Places and speeds are BaldrForce.exe's, which draws 30 frames a second.
#include "games/force/force_ui.h"

#include <algorithm>
#include <cmath>

namespace nexas {
namespace {

constexpr uint32_t Bright = 0x85b338, Line = 0x84b239, White = 0xf0f0f0;
constexpr int Opened = 36, FaceSide = 48, FaceShift = 64;
constexpr double QuestionY = 160;
constexpr int MenuX = 480, MenuTop = 204, MenuStep = 32, MenuClosed = 612;

double part(int v) { return std::clamp(v, 0, 256) / 256.0; }
int toward(int v, bool up, int by, int most = 256) { return std::clamp(v + (up ? by : -by), 0, most); }
bool wide(char32_t c) { return !(c < 0x80 || (c >= 0xff61 && c <= 0xff9f)); }
uint32_t argb(uint32_t rgb, double alpha) { return static_cast<uint32_t>(std::clamp(alpha, 0.0, 1.0) * 255) << 24 | (rgb & 0xffffff); }
int font_of(const CharSize& size) { return size.height == 13 ? 0 : size.height == 25 ? 2 : size.height == 33 ? 3 : 1; }

} // namespace

// --- Drawing ---

int ForceUi::option(int which) const {
    const auto& options = game_.settings().options;
    const auto it = options.find(which);
    return it == options.end() ? force::option_default(which) : it->second;
}

int ForceUi::width(const std::string& text, int font) { return platinum_text_bytes(text) * cell(font); }

void ForceUi::text(DrawList& list, double x, double y, const std::string& text, uint32_t rgb, double alpha, int font) const {
    static constexpr const char* files[] = {"g0612.fnt", "g0816.fnt", "g1224.fnt", "g1632.fnt"};
    if (text.empty() || alpha <= 0) return;
    char colour[8];
    std::snprintf(colour, sizeof colour, "%06x", static_cast<unsigned>(rgb & 0xffffff));
    // An edge, and darker at the top and the bottom (0x4b.., its mode 8).
    game_.draw_texture(list, {"@platinum", std::string("text|") + files[font] + "|" + colour + "|2|2|" + text}, x, y, width(text, font),
                       height(font), alpha);
}

void ForceUi::picture(DrawList& list, const std::string& file, double x, double y, double alpha, bool keyed) const {
    const AssetRef ref = game_.engine().find(file, {"Bmp_Adv", "Visual"});
    int w = 0, h = 0;
    if (alpha <= 0 || !ref.valid() || !game_.engine().size_of(ref, w, h)) return;
    TextureKey key{ref.archive, ref.file};
    key.keyed = keyed;
    game_.draw_texture(list, key, x, y, w, h, alpha);
}

void ForceUi::row(DrawList& list, int visual, double alpha) const {
    const auto picture = game_.engine().background(visual, ImageEffect{});
    if (picture.image.valid()) this->picture(list, picture.image.file, 0, 0, alpha);
    if (picture.patch.valid()) this->picture(list, picture.patch.file, picture.patch_x, picture.patch_y, alpha, true);
}

void ForceUi::frame(DrawList& list, const std::string& file, int anim, int n, double x, double y, double alpha, int32_t blit) const {
    const SpmAnimation* a = game_.engine().spm_animation(file, anim);
    if (a && alpha > 0 && n >= 0 && n < static_cast<int>(a->steps.size())) game_.draw_spm(list, file, a->steps[n].frame, x, y, alpha, blit);
}

void ForceUi::net_part(DrawList& list, const std::string& picture, double x, double y, int left, int top, int right, int bottom, double alpha) const {
    const int texture = right > left && bottom > top && alpha > 0 && game_.engine().net_texture ? game_.engine().net_texture(picture, 0) : -1;
    if (texture < 0) return;
    DrawItem& item = list.add(DrawKind::Sprite);
    item.texture = texture;
    item.x = static_cast<float>(x), item.y = static_cast<float>(y);
    item.sx = static_cast<float>(left), item.sy = static_cast<float>(top);
    item.w = item.sw = static_cast<float>(right - left), item.h = item.sh = static_cast<float>(bottom - top);
    item.opacity = static_cast<float>(alpha);
}

int ForceUi::net_width(const std::string& text, NetFont font) { return platinum_text_bytes(text) * (font == Tiny ? 5 : 6); }

void ForceUi::net_text(DrawList& list, double x, double y, const std::string& text, NetFont font, const NetInk& ink, double alpha) const {
    if (text.empty() || alpha <= 0) return;
    char head[64];
    std::snprintf(head, sizeof head, "text|%s|%06x|%06x|%06x|", font == Tiny ? "Fnt10x10.fnt" : "Fnt12x12.fnt", ink.top, ink.bottom, ink.edge);
    game_.draw_texture(list, {"@force", head + text}, x - 1, y - 1, net_width(text, font) + 2, font == Tiny ? 12 : 14, alpha);
}

void ForceUi::net_sounds() const {
    const Json audio = game_.engine_.process_audio(false, game_.audio_.is_playing("bgm"));
    for (const auto& c : audio.items()) game_.request(c);
}

void ForceUi::sound(const char* file) const {
    const AssetRef ref = game_.engine().find(file, {"Se_Adv", "Se"});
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

std::vector<ForceUi::Row> ForceUi::rows(const std::u32string& text, int width, const std::vector<CharSize>& sizes) {
    static const std::u32string not_first = U"、。，．・：；？！ー―～…‥」』）］｝】〉》’”ぁぃぅぇぉっゃゅょァィゥェォッャュョ々", not_last = U"「『（［｛【〈《‘“";
    std::vector<Row> rows{{0, {}}};
    double x = 0;
    auto advance = [&](size_t i) { return cell(i < sizes.size() ? font_of(sizes[i]) : Normal) * (wide(text[i]) ? 2 : 1); };
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == U'\n') {
            rows.push_back({i + 1, {}});
            x = 0;
            continue;
        }
        const int w = advance(i);
        if (x + w > width && !rows.back().text.empty()) {
            size_t from = i; // where the new row starts
            for (int back = 0; back < 3 && from > rows.back().from + 1; ++back) {
                if (not_first.find(text[from]) == std::u32string::npos && not_last.find(text[from - 1]) == std::u32string::npos) break;
                --from;
            }
            rows.back().text.resize(from - rows.back().from);
            Row next{from, {}};
            x = 0;
            for (size_t k = from; k < i; ++k) next.text += text[k], x += advance(k);
            rows.push_back(std::move(next));
        }
        rows.back().text += text[i];
        x += w;
    }
    return rows;
}

void ForceUi::schedule_typing(const MessageText& message, std::vector<int>& times) const {
    // @m: a letter every 4 frames, every 2, every one, two a frame, all at once.
    static constexpr int ms[5] = {133, 67, 33, 17, 0};
    const int usual = std::clamp(option(force::TextSpeed), 0, 3) + 1;
    times.resize(message.text.size());
    int at = 0;
    for (size_t i = 0; i < times.size(); ++i) {
        const int own = i < message.speed_overrides.size() ? message.speed_overrides[i] : -1;
        times[i] = at += ms[own >= 0 && usual < 4 ? own : usual];
    }
}

void ForceUi::show(std::unique_ptr<GameScreen> screen) {
    game_.closing_screens_.clear();
    game_.screen_ = std::move(screen);
}

void ForceUi::reset() {
    windows_.clear();
    pictures_.clear();
    menu_ = lost_ = false;
    if (std::exchange(prepares_, false)) game_.script_save_ = false;
    choice_ = menu_open_ = face_ = 0;
    db_state_ = Shown_;
    face_file_.clear();
}

void ForceUi::to_title() {
    reset();
    game_.close_screen();
    game_.open_parfait_title();
}

std::unique_ptr<GameScreen> ForceUi::title() { return make_force_title(*this); }
std::unique_ptr<GameScreen> ForceUi::saves(bool save) { return make_force_saves(*this, save, [this] { close(); }); }
std::unique_ptr<GameScreen> ForceUi::settings() { return make_force_settings(*this, [this] { close(); }); }
std::unique_ptr<GameScreen> ForceUi::extras(int mode) { return make_force_extras(*this, std::min(mode, 2)); }

bool ForceUi::open(int id) {
    SceneState& scene = game_.engine().scene();
    prepares_ = id == 0x0c, lost_ = id == 0x0e;
    switch (id) {
    case 0x0c: // 0x465846
        if (game_.skip_) game_.toggle_skip();
        game_.script_save_ = true;
        item_ = -1, menu_open_ = 0;
        return true;
    case 0x0e:
        if (game_.skip_) game_.toggle_skip();
        item_ = -1, menu_open_ = lost_ticks_ = 0;
        return true;
    case 0x02: show(title()); return true;
    case 0x03: show(extras(0)); return true;
    case 0x04: show(extras(1)); return true;
    case 0x07: show(extras(2)); return true;
    case 0x11:
        db_state_ = Choosing, db_hover_ = -1;
        if (game_.skip_) game_.toggle_skip();
        return true;
    case 0x18: ask(scene.question, [this] { game_.continue_vm(1); }, [this] { game_.continue_vm(0); }); return true;
    case 0x19: {
        const bool asks = scene.menu_arg != 0;
        scene.menu_arg = -1; // it marks nothing (Game::save_slot)
        auto go_on = [this] {
            game_.script_save_ = false;
            game_.continue_vm(0);
        };
        auto saves = [this, go_on] {
            game_.script_save_ = true;
            show(make_force_saves(*this, true, [this, go_on] {
                close();
                go_on();
            }));
        };
        if (asks) ask("セーブしますか？", saves, go_on);
        else saves();
        return true;
    }
    default: return false;
    }
}

// --- What plays over the picture ---

void ForceUi::draw_show(DrawList& list) const {
    const auto& effects = game_.engine().scene().parfait_effects;
    const auto it = effects.find(force::ShowSlot);
    if (it == effects.end()) return;
    const int t = show_ticks_ / 2, frames = std::max(1, it->second.args[1]); // 30 a second
    auto black = [&](double alpha) { game_.fill(list, 0, 0, 640, 480, argb(0, alpha)); };
    switch (it->second.type - force::Show) {
    case 0x40: // the heart (0x4a2420): a line that beats
        black(1);
        for (int x = 0; x < std::min(640, 80 * t); x += 4) {
            const int d = std::abs(x - 320), high = d < 120 ? (120 - d) * std::max(0, 160 - 32 * std::max(0, t - 4)) / 256 : 0;
            game_.fill(list, x, 240 - ((x >> 3) & 1 ? high : 0), 4, std::max(2, high), argb(0x40ff80, 1));
        }
        break;
    case 0x41: // into the net (0x479090): rings of its blocks come nearer
        black(1);
        for (int ring = 0; ring < 9; ++ring) {
            const double near = std::fmod(ring / 9.0 + t / 24.0, 1.0), r = 24 + 460 * near * near;
            for (int k = 0; k < 20; ++k) {
                const double a = (k + ring * 0.5) * 0.314159265 + t * 0.03, size = 4 + 28 * near * near;
                game_.fill(list, 320 + std::cos(a) * r - size / 2, 240 + std::sin(a) * r * 0.75 - size / 2, size, size,
                           argb(k % 5 == 0 ? 0xc0ffc0 : 0x208048, near));
            }
        }
        if (t > frames - 12) game_.fill(list, 0, 0, 640, 480, argb(0xffffff, (t - frames + 12) / 12.0));
        break;
    case 0x42: case 0x43: // out of it (0x477732): rows go dark one after the other; an abort flickers
        for (int y = 0; y < 30; ++y)
            if ((y * 7) % 30 < t * 30 / frames) game_.fill(list, 0, y * 16, 640, 16, 0xff000000);
        if (it->second.type - force::Show == 0x43 && t % 4 < 2) game_.fill(list, 0, 0, 640, 480, argb(0xff2020, 0.35));
        break;
    case 0x44: { // the name of the chapter (0x45ee70)
        const auto table = game_.engine().read_any("ChapterFlowInfo.dat");
        const size_t at = static_cast<size_t>(std::max(0, it->second.args[0])) * 156 + 4;
        std::string file;
        for (size_t i = at; table && i < table->size() && i < at + 32 && (*table)[i]; ++i) file += static_cast<char>((*table)[i]);
        black(std::min(1.0, t / 8.0));
        const double open = std::min(1.0, t / 8.0), w = 640 * open;
        game_.fill(list, 320 - w / 2, 210 - 32 * open, w, 2, argb(0xffffff, 1));
        game_.fill(list, 320 - w / 2, 273 + 32 * open, w, 2, argb(0xffffff, 1));
        file += ".ani";
        const SpmAnimation* a = game_.engine().spm_animation(file, 0);
        const int n = a ? static_cast<int>(a->steps.size()) : 0;
        double total = 0, x0, y0, x1, y1;
        for (int i = 1; i < n; ++i)
            if (game_.spm_rect(file, a->steps[i].frame, x0, y0, x1, y1)) total += x1 - x0;
        double x = 320 - total / 2;
        for (int i = 1; i < n; ++i) { // the letters from the left, each out of the white
            if (!game_.spm_rect(file, a->steps[i].frame, x0, y0, x1, y1)) continue;
            const double come = std::clamp((t - 8 - 4 * i) / 8.0, 0.0, 1.0);
            frame(list, file, 0, i, x - x0, 242 - (y0 + y1) / 2, come);
            if (come > 0 && come < 1) frame(list, file, 0, i, x - x0, 242 - (y0 + y1) / 2, 1 - come, 0x20);
            x += x1 - x0;
        }
        if (n > 0 && game_.spm_rect(file, a->steps[0].frame, x0, y0, x1, y1)) // what it is read as
            frame(list, file, 0, 0, 632 - x1, 170, std::clamp((t - 24 - 4 * n) / 8.0, 0.0, 1.0));
        if (t > frames - 16) game_.fill(list, 0, 0, 640, 480, argb(0xffffff, (t - frames + 16) / 16.0));
        break;
    }
    case 0x45: // the chapter is over: noise, then black
        for (int y = 0; y < 480; y += 4)
            game_.fill(list, 0, y, 640, 4, argb((y * 7919 + t * 104729) % 97 < 48 ? 0 : 0x606060, std::min(0.8, t / 20.0)));
        if (t > frames - 16) black((t - frames + 16) / 16.0);
        break;
    case 0x46: { // a weapon is loaded (0x4a3f10)
        frame(list, "Download.ani", 0, 0, 188, 200);
        frame(list, "Download.ani", 0, 1, 452, 200);
        game_.fill(list, 192, 194, 256.0 * std::min(1.0, t / 48.0), 12, argb(0x108010, 1));
        if (t / 8 % 2 == 0) frame(list, "Download.ani", 0, 2, 320, 180);
        break;
    }
    }
}

void ForceUi::draw_credits(DrawList& list) const {
    const SceneState& scene = game_.engine().scene();
    for (const auto& [slot, fx] : scene.parfait_effects) {
        const auto file = scene.effect_files.find(slot);
        if (fx.type == force::Picture && file != scene.effect_files.end()) {
            const auto value = pictures_.find(slot);
            frame(list, file->second, 0, fx.args[0], fx.args[1], fx.args[2], value == pictures_.end() ? 0 : part(value->second.second),
                  fx.args[3] == 11 ? 0x100 : 0);
        } else if (fx.type == force::Credit && fx.args[0] == 6) {
            game_.draw_spm(list, "StaffRoll2.ani", fx.args[1], fx.args[2], fx.args[3], 1);
        } else if (fx.type == force::Credit && fx.args[0] == 7 && file != scene.effect_files.end()) {
            picture(list, file->second, 0, 0, 1, true);
        }
    }
}

void ForceUi::draw_objects(DrawList& list) const {
    const size_t first = list.items.size();
    draw_database(list);
    draw_credits(list);
    draw_show(list);
    for (size_t i = first; i < list.items.size(); ++i) list.items[i].flags |= DrawWorld;
}

// --- A frame ---

bool ForceUi::in_story() const {
    return (game_.waiting_ == WaitKind::Click || game_.waiting_ == WaitKind::Choice) && !game_.screen_;
}

bool ForceUi::preparing() const { return (prepares_ || lost_) && game_.waiting_ == WaitKind::SystemMenu && !game_.screen_; }

void ForceUi::dive() {
    prepares_ = menu_ = false;
    menu_open_ = 0, item_ = -1;
    game_.script_save_ = false;
    game_.engine_.net_dives();
    game_.continue_vm(0);
}

void ForceUi::again(bool dives) {
    Engine& engine = game_.engine();
    reset();
    if (!(dives ? engine.dive_again() : engine.fight_net_again())) return to_title();
    game_.show_restored(false);
    if (!dives) game_.continue_vm();
}

void ForceUi::step() {
    if (later_) {
        auto f = std::move(later_);
        later_ = nullptr;
        f();
    }
    ++ticks_;
    step_database();
    if (question_) {
        question_->alpha = toward(question_->alpha, !question_->closing, 16);
        if (question_->closing && question_->alpha == 0) {
            auto q = std::move(question_);
            if (q->answer ? q->yes : q->no) (q->answer ? q->yes : q->no)();
        }
    }
    const SceneState& scene = game_.engine().scene();
    const bool hurry = game_.fast(), hidden = game_.window_hidden_;

    if (const auto it = scene.parfait_effects.find(force::ShowSlot); it != scene.parfait_effects.end()) {
        if (it->second.serial != show_serial_) {
            static const std::map<int, const char*> sounds = {{0x41, "Dive01.wav"}, {0x42, "Logout.wav"}, {0x43, "Abort.wav"},
                                                              {0x44, "Chapter01.wav"}, {0x45, "Chapter03.wav"}, {0x46, "Database02.wav"}};
            show_serial_ = it->second.serial, show_ticks_ = 0;
            if (const auto s = sounds.find(it->second.type - force::Show); s != sounds.end() && !hurry) sound(s->second);
        } else {
            ++show_ticks_;
        }
    }
    for (const auto& [slot, fx] : scene.parfait_effects) {
        if (fx.type != force::Picture) continue;
        auto& [serial, value] = pictures_[slot];
        if (serial != fx.serial) serial = fx.serial, value = fx.args[4];
        else if (ticks_ % 2 == 0 && value != fx.args[5])
            value = value < fx.args[5] ? std::min(fx.args[5], value + fx.args[6]) : std::max(fx.args[5], value - fx.args[6]);
    }
    // The boxes: 36 steps, 8 at first and one less each frame.
    for (const auto& [number, w] : scene.text_windows) {
        if (number >= force::ItemWindow) continue;
        Shown& s = windows_[number];
        if (s.closing) s = Shown{};
        s.window = w;
    }
    for (auto it = windows_.begin(); it != windows_.end();) {
        Shown& s = it->second;
        s.closing = !scene.text_windows.count(it->first);
        const bool open = !s.closing && !hidden;
        if (hurry || s.window.kind >= 2) s.open = open ? Opened : 0;
        else if (ticks_ % 2 == 0) {
            int done = 0, by = 8;
            while (by > 0 && done < (open ? s.open : Opened - s.open)) done += by--;
            s.open = toward(s.open, open, std::max(1, by), Opened);
        }
        s.name = toward(s.name, open && !s.window.name.empty(), hurry ? 256 : 32);
        it = s.closing && s.open == 0 ? windows_.erase(it) : std::next(it);
    }
    // The face: 64 of 256 a frame.
    std::string face;
    const int letters = game_.typing_ ? game_.shown_chars_ : 1 << 20;
    for (const auto& change : scene.message.face_changes)
        if (change.at <= letters && change.suffix.size() == 6)
            face = force::speaker_file(scene.speaker_char) + change.suffix.substr(0, 1) + change.suffix.substr(4) + ".bmp";
    if (face != face_file_) face_file_ = face, face_ = 0;
    face_ = toward(face_, !face_file_.empty(), hurry ? 256 : 32);

    const bool choosing = game_.waiting_ == WaitKind::Choice && !scene.choices.empty() && !hidden;
    choice_ = toward(choice_, choosing, hurry ? 256 : 2, 60);
    if (!choosing) line_ = -1;
    for (int i = 0; i < 8; ++i) line_glow_[i] = toward(line_glow_[i], i == line_, 16, 128);
    if (preparing()) menu_ = true, ++lost_ticks_;
    else if (!in_story()) menu_ = false, item_ = -1;
    menu_open_ = toward(menu_open_, menu_, 16);
    for (int i = 0; i < 12; ++i) item_glow_[i] = toward(item_glow_[i], i == item_, 16, 160);
}

// --- The boxes ---

void ForceUi::draw_text(DrawList& list, const Shown& shown, const MessageText& message, int letters, double alpha) const {
    const SceneState::TextWindow& w = shown.window;
    const bool face = !message.face_changes.empty() && w.kind < 2;
    const double left = w.box[0] + 2 + (face ? FaceShift : 0), right = w.box[2] - 2;
    const uint32_t rgb = colour(w.speaker);
    const auto rows = this->rows(message.text, static_cast<int>(right - left), message.sizes);
    double y = w.box[1] + 2 + height(Small) + 1, end_x = left, end_y = y;
    for (const Row& row : rows) {
        int high = height(Normal);
        double total = 0;
        auto font = [&](size_t i) { return row.from + i < message.sizes.size() ? font_of(message.sizes[row.from + i]) : static_cast<int>(Normal); };
        for (size_t i = 0; i < row.text.size(); ++i)
            high = std::max(high, height(font(i))), total += cell(font(i)) * (wide(row.text[i]) ? 2 : 1);
        double x = w.kind == 3 ? (left + right - total) / 2 : left;
        if (w.kind < 2 && static_cast<int>(row.from) <= letters)
            game_.fill(list, w.box[0], y + high, (w.box[2] - w.box[0] - 4) * alpha, 1, argb(Line, alpha));
        std::map<size_t, double> at; // where the letters with others over them start
        for (size_t i = 0; i <= row.text.size(); ++i) {
            at[row.from + i] = x;
            if (i == row.text.size()) break;
            const int f = font(i);
            if (static_cast<int>(row.from + i) < letters && row.text[i] != U' ' && row.text[i] != U'\u3000')
                text(list, x, y + high - height(f), utf32_to_utf8(row.text.substr(i, 1)), rgb, alpha, f);
            x += cell(f) * (wide(row.text[i]) ? 2 : 1);
            if (static_cast<int>(row.from + i) < letters) end_x = x, end_y = y;
        }
        for (const RubySpan& ruby : message.rubies) {
            const size_t from = std::max(static_cast<size_t>(ruby.start), row.from), to = std::min(static_cast<size_t>(ruby.start + ruby.length), row.from + row.text.size());
            if (from >= to || static_cast<int>(from) >= letters || static_cast<size_t>(ruby.start) < row.from) continue;
            const std::string reading = utf32_to_utf8(ruby.reading);
            text(list, std::max(left, (at[from] + at[to] - width(reading, Small)) / 2), y - height(Small) - 1, reading, rgb, alpha, Small);
        }
        y += height(Small) + 3 + high;
    }
    if (game_.click_wait_ && !message.text.empty() && letters >= static_cast<int>(message.text.size())) { // it waits: a square that fades
        const int cycle = ticks_ / 2 % 24;
        game_.fill(list, end_x + 2, end_y + 1, 16, 16, argb(Bright, alpha * (cycle < 12 ? 1 : (24 - cycle) / 12.0)));
    }
}

void ForceUi::draw_window(DrawList& list, int number, const Shown& shown) const {
    const SceneState::TextWindow& w = shown.window;
    const double v = shown.open / double(Opened), cx = (w.box[0] + w.box[2]) / 2.0, cy = (w.box[1] + w.box[3]) / 2.0;
    const double hw = (w.box[2] - w.box[0]) / 2.0 * v, hh = (w.box[3] - w.box[1]) / 2.0 * v;
    if (shown.open <= 0) return;
    if (w.kind <= 1) {
        for (int band = 0; band < 16; ++band) { // from one green to a darker one
            const double t = band / 15.0;
            const uint32_t rgb = static_cast<uint32_t>(24 - 8 * t) << 16 | static_cast<uint32_t>(100 - 50 * t) << 8 | static_cast<uint32_t>(77 - 45 * t);
            const double top = std::floor(cy - hh + 2 * hh * band / 16), bottom = std::floor(cy - hh + 2 * hh * (band + 1) / 16);
            game_.fill(list, cx - hw, top, 2 * hw, bottom - top, argb(rgb, (w.kind == 1 ? 0.5 : 0.75) * v));
        }
    }
    if (w.kind == 0) {
        const double named = -11 * part(shown.name), x = cx - hw, y = cy - hh;
        frame(list, "Message.ani", 0, 4, x, y, v);
        frame(list, "Message.ani", 0, 5, x, y, v);
        frame(list, "Message.ani", 0, 2, x, y, v);
        frame(list, "Message.ani", 0, 3, x, y, v);
        frame(list, "Message.ani", 0, 0, x + named, y + named, v);
        frame(list, "Message.ani", 0, 1, x + named, y + named, v);
        frame(list, "Message.ani", 0, 6, cx + hw, cy + hh, v);
        frame(list, "Message.ani", 0, 7, cx + hw, cy + hh, v);
        if (shown.name > 0)
            text(list, w.box[0] + 35 + (184 - 2 * platinum_text_bytes(w.name) * 9) / 2 + platinum_text_bytes(w.name) * 9 / 2.0, w.box[1] - 35, w.name,
                 colour(w.speaker), part(shown.name) * v);
    }
    if (shown.open < Opened || shown.closing) return;
    const SceneState& scene = game_.engine().scene();
    if (number == scene.text_window) {
        if (!face_file_.empty() && w.kind < 2) picture(list, face_file_, w.box[0] + 10, w.box[1] + 10, part(face_));
        draw_text(list, shown, scene.message, game_.typing_ ? game_.shown_chars_ : 1 << 20, 1);
    } else {
        const MessageText old = MessageText::parse(w.source);
        if (!old.face_changes.empty() && old.face_changes.back().suffix.size() == 6 && w.kind < 2)
            picture(list, force::speaker_file(w.speaker) + old.face_changes.back().suffix.substr(0, 1) + old.face_changes.back().suffix.substr(4) + ".bmp",
                    w.box[0] + 10, w.box[1] + 10);
        draw_text(list, shown, old, 1 << 20, 1);
    }
}

// --- A choice (0x494a50) ---

int ForceUi::choice_at(double x, double y) const {
    const auto& choices = game_.engine().scene().choices;
    int longest = 0;
    for (const Choice& c : choices) longest = std::max(longest, platinum_text_bytes(c.text));
    const double w = longest * 9 + 100, left = 320 - w / 2, top = 160 - 24.0 * choices.size();
    for (size_t i = 0; i < choices.size(); ++i)
        if (x >= left && x < left + w && y >= top + 48.0 * i && y < top + 48.0 * i + 32) return static_cast<int>(i);
    return -1;
}

void ForceUi::draw_choice(DrawList& list) const {
    const auto& choices = game_.engine().scene().choices;
    int longest = 0;
    for (const Choice& c : choices) longest = std::max(longest, platinum_text_bytes(c.text));
    const int w = longest * 9 + 100;
    const double left = 320 - w / 2, top = 160 - 24.0 * choices.size();
    for (size_t i = 0; i < choices.size() && i < 8; ++i) {
        const double come = std::clamp((choice_ - 6.0 * i) / 16.0, 0.0, 1.0), y = top + 48.0 * i, x = left - 64 * (1 - come);
        if (come <= 0) continue;
        for (int layer = 1; layer >= 0; --layer) { // the ground, then the frame over it
            const double a = layer ? 0.75 * come : come;
            frame(list, "SelectMenu.ani", 0, layer, x, y, a);
            frame(list, "SelectMenu.ani", 0, 2 + layer, x + 82, y, a);
            for (double at = 85; at < w - 3; at += 16) frame(list, "SelectMenu.ani", 0, 4 + layer, x + std::min(at, w - 19.0), y, a);
            frame(list, "SelectMenu.ani", 0, 6 + layer, x + w - 3, y, a);
        }
        if (line_glow_[i] > 0) game_.fill(list, x + 4, y + 2, w - 8, 28, argb(Bright, line_glow_[i] / 256.0));
        frame(list, "SelectMenu.ani", 0, 8 + static_cast<int>(i), x + 41, y + 16, come);
        text(list, x + 91, y + 8, choices[i].text, White, come);
    }
}

// --- The menu at the side (GameMenu.ani) ---

bool ForceUi::missing(int icon) const {
    const Engine& engine = game_.engine();
    return (icon == 18 && !engine.can_fight_net_again()) || (icon == 19 && !engine.can_dive_again());
}

std::vector<ForceUi::Item> ForceUi::menu_items() const {
    if (lost_)
        return {{18, "戦闘前から再開します"}, {19, "ダイブポイントから再開します"}, {4, "保存したデータを読み込みます"}, {7, "ゲームを終了してタイトルに戻ります"}};
    if (prepares_)
        return {{10, "兵器の装備と開発を行います"}, {11, "シュミクラムの練習を行います"}, {12, "情報を閲覧します"}, {4, "保存したデータを読み込みます"},
                {5, "現在のデータを保存します"}, {6, "オプションの設定を行います"}, {7, "ゲームを終了してタイトルに戻ります"},
                {9, "メニューを閉じてダイブに移行します"}};
    if (replaying())
        return {{0, "ウィンドウを閉じて画面を表示します"}, {1, "メッセージを早送りします"}, {3, "過去ログを表示します"}, {6, "オプションの設定を行います"},
                {13, "シーンモードに戻ります"}, {8, "メニューを閉じます"}};
    return {{0, "ウィンドウを閉じて画面を表示します"}, {1, "メッセージを早送りします"}, {3, "過去ログを表示します"}, {4, "保存したデータを読み込みます"},
            {5, "現在のデータを保存します"}, {6, "オプションの設定を行います"}, {7, "ゲームを終了してタイトルに戻ります"}, {8, "メニューを閉じます"}};
}

double ForceUi::menu_top() const { return prepares_ ? 204 : lost_ ? 332 : 480 - MenuStep * static_cast<double>(menu_items().size()); }

int ForceUi::menu_at(double x, double y) const {
    const int n = static_cast<int>(menu_items().size());
    if (!menu_) return x >= MenuClosed && y >= 448 && y < 480 ? n - 1 : -1;
    const int i = static_cast<int>(std::floor((y - menu_top()) / MenuStep));
    return x >= MenuX && i >= 0 && i < n ? i : -1;
}

void ForceUi::draw_menu(DrawList& list) const {
    const SceneState& scene = game_.engine().scene();
    if (game_.window_hidden_ || (!in_story() && menu_open_ == 0) || (!prepares_ && !lost_ && scene.text_windows.empty() && scene.choices.empty())) return;
    const auto items = menu_items();
    const int n = static_cast<int>(items.size());
    if (menu_open_ == 0) {
        frame(list, "GameMenu.ani", 1, 20, 628, 464, 1);
        return;
    }
    for (int i = 0; i < n; ++i) {
        const double come = std::clamp(menu_open_ / 128.0 - (n - 1 - i) / double(n), 0.0, 1.0), y = menu_top() + MenuStep * i, x = 640 - (640 - MenuX) * come;
        if (come <= 0) continue;
        frame(list, "GameMenu.ani", 0, 0, x, y, 0.85);
        if (item_glow_[i] > 0) frame(list, "GameMenu.ani", 0, 1, x, y, item_glow_[i] / 256.0, 0x100);
        const bool on = items[i].icon == 1 && game_.skip_;
        const double seen = missing(items[i].icon) ? 0.35 : 1;
        frame(list, "GameMenu.ani", 1, items[i].icon, x + 19, y + 16, seen);
        frame(list, "GameMenu.ani", 2, items[i].icon, x + 90, y + 16, seen);
        if (on) frame(list, "GameMenu.ani", 2, items[i].icon, x + 90, y + 16, 0.5, 0x100);
    }
    if (item_ >= 0 && item_ < n && option(force::HelpChips)) {
        const std::string help = items[item_].help;
        const double w = width(help) + 12, x = std::min(MenuX - 8.0 - w, x_), y = menu_top() + MenuStep * item_ + 4;
        game_.fill(list, x, y, w, 24, argb(0x103020, 0.85));
        text(list, x + 6, y + 4, help);
    }
}

// GAME OVER (0x4a2830): each letter comes from two sides, flashes and stays.
void ForceUi::draw_lost(DrawList& list) const {
    game_.fill(list, 0, 0, 640, 480, 0xff000000);
    for (int i = 0; i < 8; ++i) {
        const int t = lost_ticks_ / 2 - 4 * i;
        if (t < 0) continue;
        const double x = 72 * i + (i < 4 ? 60 : 76), y = 200;
        int come = 0; // 36 steps, 8 at first and one less each frame
        for (int by = 8, k = 0; by > 0 && k < t; ++k) come += by--;
        const double off = 64 - 64 * come / 36.0;
        if (come < 36) {
            frame(list, "GameOver.ani", 0, i, x - off, y - off, come / 72.0);
            frame(list, "GameOver.ani", 0, i, x + off, y + off, come / 72.0);
            continue;
        }
        frame(list, "GameOver.ani", 0, i, x, y);
        const double flash = std::max(64, 256 - 16 * (t - 8)) / 256.0;
        frame(list, "GameOver.ani", 0, i, x, y, flash, 0x100);
    }
}

// 0x488590
void ForceUi::detail(DrawList& list, const std::string& source, double alpha) const {
    game_.fill(list, 160, 336, 465, 113, argb(0x103020, 0.85 * alpha));
    for (int y = 340; y < 448; y += 8) game_.fill(list, 160, y, 465, 1, argb(0x1c5038, 0.8 * alpha));
    frame(list, "Detail.ani", 0, 0, 160, 336, alpha);
    frame(list, "Detail.ani", 0, 1, 318, 431, alpha);
    const auto lines = rows(utf8_to_utf32(source), 440);
    const double step = lines.size() > 3 ? 19 : 24;
    double y = lines.size() > 3 ? 354 : 368;
    for (const Row& row : lines) {
        text(list, 172, y, utf32_to_utf8(row.text), White, alpha);
        y += step;
    }
}

void ForceUi::draw(DrawList& list) {
    const SceneState& scene = game_.engine().scene();
    for (const auto& [number, shown] : windows_) draw_window(list, number, shown);
    if (choice_ > 0 && !scene.choices.empty() && game_.waiting_ == WaitKind::Choice) draw_choice(list);
    if (const auto item = scene.text_windows.find(force::ItemWindow); item != scene.text_windows.end() && !item->second.source.empty()) { // 0x488590
        detail(list, item->second.source);
    }
    if (lost_) draw_lost(list);
    draw_menu(list);
    if (game_.skip_ && in_story()) frame(list, "Cursor.ani", 2, ticks_ / 8 % 5, x_, y_);
}

// --- A question (0x4703a0) ---

void ForceUi::ask(const std::string& question, std::function<void()> yes, std::function<void()> no) {
    question_ = std::make_unique<Question>();
    question_->text = question;
    question_->yes = std::move(yes);
    question_->no = std::move(no);
    menu_ = false;
}

void ForceUi::draw_question(DrawList& list) const {
    if (!question_) return;
    const Question& q = *question_;
    const double a = part(q.alpha);
    game_.fill(list, 0, 0, 640, 480, argb(0, 0.375 * a));
    game_.fill(list, 0, QuestionY - 33, 640, 100, argb(0, 0.625 * a));
    frame(list, "Confirmation.ani", 0, 0, 0, QuestionY - 33 - 32 * (1 - a), a);
    frame(list, "Confirmation.ani", 0, 1, 217, 181, a);
    text(list, (640 - width(q.text)) / 2, 140, q.text, White, a);
    for (int i = 0; i < 2; ++i) {
        frame(list, "Confirmation.ani", 0, 2 + i, 216 + 128 * i, 190, a);
        if (q.hover == i) frame(list, "Confirmation.ani", 0, 2 + i, 216 + 128 * i, 190, 0.4 * a, 0x100);
    }
}

void ForceUi::answer(bool yes) {
    if (question_->closing) return;
    question_->closing = true;
    question_->answer = yes;
    sound(yes ? Select : Cancel);
}

bool ForceUi::question_pointer(int type, double x, double y, int button) {
    x_ = x, y_ = y;
    if (!question_) return false;
    const bool row = y >= 190 && y < 219;
    question_->hover = row && x >= 216 && x < 295 ? 0 : row && x >= 344 && x < 423 ? 1 : -1;
    if (type == 1 && button == 1) answer(false);
    else if (type == 1 && button == 0 && question_->hover >= 0) answer(question_->hover == 0);
    return true;
}

// --- Input ---

void ForceUi::pick(int line) {
    const auto& choices = game_.engine().scene().choices;
    if (line < 0 || line >= static_cast<int>(choices.size())) return;
    const int value = choices[line].value;
    sound(Select);
    game_.engine().record_choice(line);
    choice_ = 0;
    game_.continue_vm(value);
}

void ForceUi::press(int icon) {
    if (missing(icon)) return sound(Cancel);
    sound(icon == 8 && menu_ ? Cancel : Select);
    if (icon != 8) menu_ = false;
    switch (icon) {
    case 0: game_.window_hidden_ = true; break;
    case 1: game_.toggle_skip(); break;
    case 3: show(make_force_backlog(*this)); break;
    case 4: show(saves(false)); break;
    case 5: show(saves(true)); break;
    case 6: show(settings()); break;
    case 7: ask("タイトルに戻りますか？", [this] { to_title(); }); break;
    case 8: menu_ = !menu_; break;
    case 9: dive(); break;
    case 10: show(make_force_equipment(*this)); break;
    case 11: show(make_force_practice(*this)); break;
    case 12: show(make_force_information(*this)); break;
    case 18: case 19: later([this, icon] { again(icon == 19); }); break;
    case 13: ask("シーンモードに戻りますか？", [this] {
            reset();
            game_.audio_.stop_all();
            game_.engine_.reset_audio();
            game_.start_script("Title.bin", 2);
        });
        break;
    }
}

bool ForceUi::pointer(int type, double x, double y, int button) {
    x_ = x, y_ = y;
    if (db_state_ != Shown_ && !game_.screen_) return database_pointer(type, x, y, button);
    if (type == 0) {
        const int item = (in_story() || preparing()) && !game_.window_hidden_ ? menu_at(x, y) : -1, line = item < 0 && !menu_ && game_.waiting_ == WaitKind::Choice ? choice_at(x, y) : -1;
        if ((item != item_ && item >= 0) || (line != line_ && line >= 0)) sound(Over);
        item_ = item, line_ = line;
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
        if (in_story()) press(8);
        return true;
    }
    if (button != 0 || (preparing() && item_ < 0)) return true;
    if (item_ >= 0) press(menu_items()[item_].icon);
    else if (menu_) press(8);
    else if (game_.waiting_ == WaitKind::Choice) pick(line_);
    else game_.advance();
    return true;
}

bool ForceUi::wheel(double dy) {
    if (db_state_ != Shown_ && !game_.screen_) {
        db_top_ = std::clamp(db_top_ + (dy > 0 ? -3 : 3), 0, std::max(0, database_rows() - 24));
        return true;
    }
    if (!in_story() || menu_) return true;
    if (dy > 0) show(make_force_backlog(*this));
    else if (game_.waiting_ == WaitKind::Click) game_.advance();
    return true;
}

bool ForceUi::key(const std::string& name) {
    const bool enter = name == "Return" || name == "Enter" || name == "Space";
    if (question_) {
        if (name == "Left" || name == "Right") question_->hover = name == "Left" ? 0 : 1;
        else if (name == "Escape") answer(false);
        else if (enter && question_->hover >= 0) answer(question_->hover == 0);
        return true;
    }
    if (db_state_ != Shown_ && !game_.screen_) {
        const int n = static_cast<int>(game_.engine().scene().database.entries.size()), d = name == "Up" ? -1 : 1;
        if (name == "Up" || name == "Down") {
            if (db_state_ == Choosing && n > 0) db_hover_ = db_hover_ < 0 ? 0 : (db_hover_ + d + n) % n;
            else wheel(-d);
        } else if (enter && (db_state_ != Choosing || db_hover_ >= 0)) {
            database_pointer(1, db_state_ == Choosing ? 510 : 300, db_state_ == Choosing ? 76 + 24 * db_hover_ : 200, 0);
        }
        return true;
    }
    if (preparing()) {
        const int items = static_cast<int>(menu_items().size());
        if (name == "Up" || name == "Down") item_ = item_ < 0 ? 0 : (item_ + (name == "Up" ? items - 1 : 1)) % items, sound(Over);
        else if (enter && item_ >= 0) press(menu_items()[item_].icon);
        return true;
    }
    if (game_.screen_ || !in_story()) return false;
    const int items = static_cast<int>(menu_items().size()), lines = static_cast<int>(game_.engine().scene().choices.size());
    if (name == "Up" || name == "Down") {
        const int d = name == "Up" ? -1 : 1;
        if (menu_) item_ = (item_ < 0 ? (d > 0 ? 0 : items - 1) : (item_ + d + items) % items);
        else if (game_.waiting_ == WaitKind::Choice && lines > 0) line_ = line_ < 0 ? (d > 0 ? 0 : lines - 1) : (line_ + d + lines) % lines;
        else if (d < 0) show(make_force_backlog(*this));
        return true;
    }
    if (enter) {
        if (game_.window_hidden_) game_.window_hidden_ = false;
        else if (menu_) {
            if (item_ >= 0) press(menu_items()[item_].icon);
        } else if (game_.waiting_ == WaitKind::Choice) pick(line_);
        else game_.advance();
        return true;
    }
    if (name == "Escape") {
        press(8);
        return true;
    }
    return false;
}

} // namespace nexas
