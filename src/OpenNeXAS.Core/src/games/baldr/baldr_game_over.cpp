// The screen after a lost battle of BALDR SKY (CGameOver, Dive1 0x4f26a0; its lines CGameOverMenu 0x4f49f0):
// 0x1cc(0) offers the battle again, the load list, the settings, the title and the end of the game;
// 0x1cc(1) only shows the words, the story goes on after a click. The same window with other words is the pause of a battle.
#include "game.h"
#include "opcodes.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace nexas {

namespace {

constexpr const char* kSheet = "GameOver.spm";

class GameOverScreen : public GameScreen {
public:
    GameOverScreen(Game& game, bool menu, bool again, bool pause = false)
        : GameScreen(game), y_(menu ? 260 : 300), start_(game.now()), pause_(pause) {
        if (!menu) return;
        const BaldrGear* gear = game.engine().gear();
        if (pause && game.engine().baldr_mode != Engine::BaldrMode::Story) lines_.push_back(Retire);
        if (again) {
            lines_.push_back(Retry);
            if (gear && gear->ready() && gear->on(BaldrGear::Plug::Equipment)) lines_.push_back(Setup);
        }
        if (pause && gear && gear->on(BaldrGear::Plug::Skip) && skip_picture() >= 0) lines_.push_back(Skip);
        for (int line : {Load, Config, Title, Exit}) lines_.push_back(line);
    }

    void draw(DrawList& list) override {
        const double t = (game_.now() - start_) * 60 / 1000.0; // frames
        const double in = std::clamp(t / 16, 0.0, 1.0);
        if (pause_) {
            DrawItem& dark = list.add(DrawKind::Fill);
            dark.x = 0, dark.y = 0, dark.w = 800, dark.h = 600, dark.color = 0xFF000000, dark.opacity = static_cast<float>(in * 0.6);
        } else {
            game_.draw_asset(list, "GameOverFrame.png", "", 0, 0, std::clamp(t / 32, 0.0, 1.0));
        }
        draw_ripples(list, t);
        for (int side : {-1, 1}) game_.draw_spm(list, kSheet, pause_ ? frame(7, 0) : 1, 400, y_ + side * (88 - 50 * in), in);
        const int letters = pause_ ? 5 : 8, words = pause_ ? 8 : 1;
        for (int i = 0; i < letters; ++i) { // each lit up once more every 256 frames
            const double x = pause_ ? 256 + i * 72 : 168 + i * 72 - (i < 4 ? 40 : 0);
            const double late = t - i * 4;
            game_.draw_spm(list, kSheet, frame(words, i + letters), x, y_, std::clamp(late / 16, 0.0, 1.0));
            const double lit = std::fmod(late, 256.0) - 16;
            if (late < 16 || lit > 16) continue;
            const size_t from = list.items.size();
            game_.draw_spm(list, kSheet, frame(words, i), x, y_, 1 - lit / 16);
            zoom(list, from, x, y_, 1 + lit / 64);
        }
        for (size_t i = 0; i < lines_.size(); ++i) {
            const double y = line_y(i);
            if (static_cast<int>(i) == at_) {
                game_.draw_spm(list, kSheet, frame(5, 0), 400, y, in);
                for (int side : {-1, 1}) {
                    game_.draw_spm(list, kSheet, 18, 400, y + side * 10, in);
                    game_.draw_spm(list, kSheet, side < 0 ? 19 : 20, 400 + side * 160, y, in);
                }
            }
            game_.draw_spm(list, kSheet, picture(lines_[i]), 400, y, static_cast<int>(i) == at_ ? in : in * 0.6);
        }
    }

    void pointer(int type, double x, double y, int button) override {
        if (pause_ && type == 1 && button == 1) return go_on();
        const int before = at_;
        at_ = -1;
        for (size_t i = 0; i < lines_.size(); ++i)
            if (std::abs(x - 400) < 220 && std::abs(y - line_y(i)) < 10) at_ = static_cast<int>(i);
        if (at_ >= 0 && at_ != before) game_.play_system_se(0);
        if (type != 1 || button != 0) return;
        if (lines_.empty()) {
            if (game_.now() - start_ > 500) close();
        } else if (at_ >= 0) {
            pick();
        }
    }

    bool key(const std::string& name) override {
        const int n = static_cast<int>(lines_.size());
        if (pause_ && name == "Escape") {
            go_on();
        } else if (name == "Enter" || name == "Return") {
            if (n == 0) close();
            else if (at_ >= 0) pick();
        } else if (n > 0 && (name == "Up" || name == "Down")) {
            at_ = at_ < 0 ? 0 : (at_ + (name == "Up" ? n - 1 : 1)) % n;
            game_.play_system_se(0);
        }
        return true;
    }

private:
    enum Line { Retry, Load, Config, Title, Exit, Setup, Skip, Retire };

    void go_on() {
        game_.play_system_se(2);
        close();
    }

    int skip_picture() const { // Dive1 has none
        const SpmFile* sheet = game_.engine().load_spm(kSheet);
        const size_t n = sheet && sheet->animations.size() > 4 ? sheet->animations[4].steps.size() : 0;
        return n == 12 ? frame(4, 6) : n == 14 ? frame(4, 8) : -1;
    }

    // The pictures of animation 4: the first one and the last four; the others, more in every later game, belong to the
    // equipment, the training and the survival.
    int picture(int line) const {
        const SpmFile* sheet = game_.engine().load_spm(kSheet);
        const int n = sheet && sheet->animations.size() > 4 ? static_cast<int>(sheet->animations[4].steps.size()) : 0;
        if (line == Setup) return frame(4, 1);
        if (line == Skip) return skip_picture();
        if (line == Retire) return frame(4, 2);
        return line == Retry ? frame(4, 0) : frame(4, std::max(0, n - 5 + line));
    }

    double line_y(size_t i) const { return 480 - 10.0 * lines_.size() + 20 * i; }

    int frame(int animation, int step) const {
        const SpmFile* sheet = game_.engine().load_spm(kSheet);
        if (!sheet || animation >= static_cast<int>(sheet->animations.size())) return -1;
        const auto& steps = sheet->animations[animation].steps;
        return step < static_cast<int>(steps.size()) ? steps[step].frame : -1;
    }

    static void zoom(DrawList& list, size_t from, double cx, double cy, double by) {
        for (size_t i = from; i < list.items.size(); ++i) {
            DrawItem& item = list.items[i];
            item.x = static_cast<float>(cx + (item.x - cx) * by), item.y = static_cast<float>(cy + (item.y - cy) * by);
            item.w = static_cast<float>(item.w * by), item.h = static_cast<float>(item.h * by);
        }
    }

    // One every 8 to 39 frames somewhere on the screen: it grows to at most twice its size and fades (0x4f3afd).
    void draw_ripples(DrawList& list, double t) {
        auto random = [this](int n) {
            seed_ = seed_ * 0x343fd + 0x269ec3;
            return static_cast<int>((seed_ >> 16 & 0x7fff) % static_cast<unsigned>(n));
        };
        for (; next_ <= t; next_ += 8 + random(32)) {
            Ripple r;
            r.from = next_, r.frames = 128 + random(128), r.size = (256 + random(256)) / 256.0;
            r.x = random(800), r.y = random(600);
            ripples_.push_back(r);
        }
        ripples_.erase(std::remove_if(ripples_.begin(), ripples_.end(), [t](const Ripple& r) { return t >= r.from + r.frames; }),
                       ripples_.end());
        for (const Ripple& r : ripples_) {
            const double part = (t - r.from) / r.frames;
            const size_t from = list.items.size();
            game_.draw_spm(list, kSheet, frame(pause_ ? 9 : 6, 0), r.x, r.y, 1 - part);
            zoom(list, from, r.x, r.y, part * r.size);
        }
    }

    void pick() {
        game_.play_system_se(1);
        const auto back = [g = &game_, pause = pause_] { pause ? g->open_battle_pause() : g->open_game_over(); };
        switch (lines_[at_]) {
        case Retry: game_.fight_again(); break;
        case Setup: game_.set_up_and_fight_again(); break;
        case Skip:
            game_.engine().battle()->win();
            close();
            break;
        case Retire:
            game_.engine().battle()->lose();
            close();
            break;
        case Load: game_.open_sub_screen(static_cast<int>(builtin::OpenLoadMenu), back); break;
        case Config: game_.open_sub_screen(static_cast<int>(builtin::OpenConfig), back); break;
        case Title: game_.confirm(7, [g = &game_] { g->return_to_title(); }); break;
        case Exit: game_.confirm(8, [g = &game_] { g->begin_exit(); }); break;
        }
    }

    struct Ripple {
        double from = 0, frames = 1, size = 1;
        int x = 0, y = 0;
    };
    std::vector<int> lines_;
    std::vector<Ripple> ripples_;
    double y_, next_ = 8;
    int64_t start_;
    bool pause_;
    int at_ = -1;
    uint32_t seed_ = 1;
};

} // namespace

std::unique_ptr<GameScreen> make_game_over_screen(Game& game, bool menu, bool again) {
    return std::make_unique<GameOverScreen>(game, menu, again);
}
std::unique_ptr<GameScreen> make_battle_pause_screen(Game& game, bool again) {
    return std::make_unique<GameOverScreen>(game, true, again, true);
}

} // namespace nexas
