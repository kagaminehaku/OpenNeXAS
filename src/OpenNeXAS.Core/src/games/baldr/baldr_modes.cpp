// The menus of what is not the story in BALDR SKY: the chapters of the training (CTutorialMenu, Dive2 0x4f5a60) and
// DiveX's own (its modes CSelectGameMode 0x5d94b0, the stories, the stages of the survival mode CSelectSurvivalStage
// 0x5cdf50 and of the hell mode CSelectHellStage 0x5387d0). What is chosen goes to a system variable of the script.
#include "baldr_screens.h"
#include "opcodes.h"

#include <algorithm>
#include <cmath>

namespace nexas {

namespace {

// Rows on the left, what the one under the pointer is about on the right.
class ListScreen : public BaldrScreen {
public:
    struct Row {
        std::string name, note, about;
        bool done = false;
    };
    struct Look {
        std::string title, sheet;
        int item, cursor;            // animations of the sheet: a row, the mark on one
        double wide, name_x, name_y; // of a row
        std::string leave;           // the words of the way out
    };
    ListScreen(Game& game, Look look, std::vector<Row> rows, std::function<void(int)> pick, std::function<void()> leave)
        : BaldrScreen(game), look_(std::move(look)), rows_(std::move(rows)), pick_(std::move(pick)), leave_(std::move(leave)) {}

    void draw(DrawList& list) override {
        const double in = std::min(1.0, (game_.now() - start_) / 250.0);
        box(list, 0, 0, 800, 600, 0x080C14, 0.86 * in);
        box(list, 0, 0, 800, 30, 0x101820, 0.9 * in);
        text(list, look_.title, 14, 6, 17, 0xA0E8FF, in);
        box(list, 660, 4, 132, 22, leave_at_ ? 0x3A7AA8 : 0x203040, 0.95 * in);
        centred(list, look_.leave, 726, 7, 14, 0xFFFFFF, in);
        const int shown = std::min(kShown, static_cast<int>(rows_.size()) - first_);
        for (int i = 0; i < shown; ++i) {
            const Row& row = rows_[static_cast<size_t>(first_ + i)];
            const double x = kLeft - (1 - in) * 60, y = kTop + i * kStep;
            picture(list, look_.sheet, look_.item, 0, x, y, in);
            if (at_ == first_ + i) picture(list, look_.sheet, look_.cursor, 0, x + look_.wide / 2, y + 21, in * (0.75 + 0.25 * std::cos(game_.now() * 0.006)));
            right(list, std::to_string(first_ + i + 1), x + look_.name_x - 14, y + look_.name_y, 14, row.done ? 0x80FF90 : 0xFFFFFF, in);
            text(list, row.name, x + look_.name_x, y + look_.name_y, 14, 0xFFFFFF, in);
            right(list, row.note, x + look_.wide - 12, y + look_.name_y, 12, 0xA0E8FF, in);
        }
        if (static_cast<int>(rows_.size()) > kShown) {
            const double tall = kShown * kStep, part = tall * kShown / rows_.size();
            box(list, 6, kTop, 8, tall, 0x101820, 0.8 * in);
            box(list, 7, kTop + (tall - part) * first_ / (rows_.size() - kShown), 6, part, 0x8CB4C8, 0.9 * in);
        }
        if (at_ < 0 || at_ >= static_cast<int>(rows_.size())) return;
        const Row& row = rows_[static_cast<size_t>(at_)];
        const double x = kLeft + look_.wide + 14, wide = 790 - x;
        box(list, x, kTop, wide, 230, 0x141C28, 0.92 * in);
        double y = kTop + 10;
        for (const auto& line : rows(row.name, 16, wide - 20)) text(list, line, x + 10, y, 16, 0xFFFF90, in), y += 21;
        y += 8;
        for (const auto& line : rows(row.about, 14, wide - 20)) text(list, line, x + 10, y, 14, 0xFFFFFF, in), y += 19;
    }

    void pointer(int type, double x, double y, int button) override {
        const int before = at_;
        const bool leave_before = leave_at_;
        leave_at_ = y >= 4 && y < 26 && x >= 660 && x < 792;
        const int i = y >= kTop ? static_cast<int>((y - kTop) / kStep) : -1;
        if (i >= 0 && i < kShown && first_ + i < static_cast<int>(rows_.size()) && x >= kLeft && x < kLeft + look_.wide) at_ = first_ + i;
        else if (type == 1) at_ = leave_at_ ? at_ : -1;
        if ((at_ >= 0 && at_ != before) || (leave_at_ && !leave_before)) game_.play_system_se(0);
        if (type != 1) return;
        if (button == 1 || (button == 0 && leave_at_)) return end(leave_);
        if (button == 0 && at_ >= 0) end([pick = pick_, row = at_] { pick(row); });
    }
    void wheel(double dy) override {
        first_ = std::clamp(first_ + (dy > 0 ? -1 : 1), 0, std::max(0, static_cast<int>(rows_.size()) - kShown));
    }
    bool key(const std::string& name) override {
        const int last = static_cast<int>(rows_.size()) - 1;
        if (name == "Escape") end(leave_);
        else if ((name == "Enter" || name == "Return" || name == "Space") && at_ >= 0) end([pick = pick_, row = at_] { pick(row); });
        else if ((name == "Up" || name == "Down") && last >= 0) {
            at_ = std::clamp(at_ + (name == "Up" ? -1 : 1), 0, last);
            first_ = std::clamp(first_, std::max(0, at_ - kShown + 1), at_);
            game_.play_system_se(0);
        }
        return true;
    }

private:
    static constexpr int kShown = 12;
    static constexpr double kLeft = 20, kTop = 44, kStep = 45;

    void end(const std::function<void()>& then) {
        game_.play_system_se(1);
        on_close = then;
        close();
    }

    Look look_;
    std::vector<Row> rows_;
    std::function<void(int)> pick_;
    std::function<void()> leave_;
    int at_ = -1, first_ = 0;
    bool leave_at_ = false;
};

// Plates with pictures of their own.
class PlateScreen : public BaldrScreen {
public:
    PlateScreen(Game& game, bool stories, std::function<void(int)> pick) : BaldrScreen(game), stories_(stories), pick_(std::move(pick)) {
        if (stories_) return;
        texts_ = game.engine().load_table("SelectGameMode.dat");
    }

    void draw(DrawList& list) override {
        const double in = std::min(1.0, (game_.now() - start_) / 250.0);
        if (stories_) {
            static const std::string kSheet = "ScenarioSelect.spm";
            picture(list, kSheet, 0, 0, 400, 300, in);
            for (int i = 0; i < count(); ++i) {
                const auto [x, y] = place(i);
                const double part = in * (at_ < 0 || at_ == i ? 1 : 0.6);
                if (i < kStories - 1) picture(list, kSheet, 4, i + 1, x, y, part);
                else picture(list, kSheet, 6, 0, x, y, part);
            }
            picture(list, kSheet, 1, 0, 0, 0, in);
            picture(list, kSheet, 2, 0, 0, 593, in);
        } else {
            static const std::string kSheet = "ModeSelectParts.spm";
            picture(list, kSheet, 11, 0, 0, 0, in);
            for (int i = 0; i < count(); ++i) {
                const auto [x, y] = place(i);
                picture(list, kSheet, at_ == i ? 6 : 0, 0, x, y, in);
                picture(list, kSheet, 1, i, x, y, in * (open(i) ? 1 : 0.35));
                if (!open(i)) picture(list, kSheet, 4, 0, x, y, in);
            }
            picture(list, kSheet, 3, 0, 0, 424, in);
            if (at_ >= 0) {
                double y = 440;
                const std::string words = open(at_) ? texts_ ? texts_->get_str(at_, 1) : std::string() : "このモードはまだ遊べません";
                for (const auto& line : rows(words, 18, 720)) text(list, line, 40, y, 18, 0xFFFFFF, in), y += 26;
            }
        }
        box(list, 660, 4, 132, 22, leave_at_ ? 0x3A7AA8 : 0x203040, 0.95 * in);
        centred(list, stories_ ? "モード選択へ" : "タイトルへ", 726, 7, 14, 0xFFFFFF, in);
    }

    void pointer(int type, double x, double y, int button) override {
        const int before = at_;
        const bool leave_before = leave_at_;
        leave_at_ = y >= 4 && y < 26 && x >= 660 && x < 792;
        int now = -1;
        for (int i = 0; i < count() && !leave_at_; ++i) {
            const auto [cx, cy] = place(i);
            if (std::abs(x - cx) < (stories_ ? 185 : 165) && std::abs(y - cy) < (stories_ ? 38 : 44)) now = i;
        }
        at_ = now;
        if ((at_ >= 0 && at_ != before) || (leave_at_ && !leave_before)) game_.play_system_se(0);
        if (type != 1) return;
        if (button == 1 || (button == 0 && leave_at_)) return end(-1);
        if (button == 0 && at_ >= 0) choose();
    }
    bool key(const std::string& name) override {
        if (name == "Escape") end(-1);
        else if ((name == "Enter" || name == "Return" || name == "Space") && at_ >= 0) choose();
        else if (name == "Up" || name == "Down" || name == "Left" || name == "Right") {
            const int by = name == "Up" ? -2 : name == "Down" ? 2 : name == "Left" ? -1 : 1;
            at_ = at_ < 0 ? 0 : std::clamp(at_ + by, 0, count() - 1);
            game_.play_system_se(0);
        }
        return true;
    }

private:
    static constexpr int kStories = 11, kModes = 6;
    int count() const { return stories_ ? kStories : kModes; }
    // BaldrQuest, the room where things are bought and the tournament are games of their own.
    bool open(int i) const { return stories_ || i == 0 || i >= 4; }
    std::pair<double, double> place(int i) const {
        if (!stories_) return {i % 2 ? 598.0 : 202.0, 92.0 + i / 2 * 116};
        if (i == kStories - 1) return {400.0, 560.0};
        return {i % 2 ? 603.0 : 203.0, 106.0 + i / 2 * 97};
    }
    void choose() {
        if (!open(at_)) return game_.play_system_se(3);
        end(at_);
    }
    void end(int value) {
        game_.play_system_se(1);
        on_close = [pick = pick_, value] { pick(value); };
        close();
    }

    bool stories_;
    std::function<void(int)> pick_;
    std::shared_ptr<DatTable> texts_;
    int at_ = -1;
    bool leave_at_ = false;
};

} // namespace

std::unique_ptr<GameScreen> make_baldr_training_screen(Game& game, std::function<void(int)> pick, std::function<void()> leave) {
    const BaldrGear& gear = *game.engine().gear();
    std::vector<ListScreen::Row> rows;
    for (size_t i = 0; i < gear.tutorial_names.size(); ++i) {
        const int times = game.engine().baldr_count(Engine::BaldrCount::Trained, static_cast<int>(i));
        rows.push_back({gear.tutorial_names[i][0], times > 0 ? "CLEAR" : "", gear.tutorial_names[i][1], times > 0});
    }
    return std::make_unique<ListScreen>(game, ListScreen::Look{"チュートリアル", "TutorialMenu.spm", 0, 14, 340, 36, 14, "終了する"}, std::move(rows),
                                        std::move(pick), std::move(leave));
}

std::unique_ptr<GameScreen> make_baldr_plate_screen(Game& game, bool stories, std::function<void(int)> pick) {
    return std::make_unique<PlateScreen>(game, stories, std::move(pick));
}

std::unique_ptr<GameScreen> make_baldr_stage_screen(Game& game, bool hell, std::function<void(int)> pick) {
    std::vector<ListScreen::Row> rows;
    std::vector<int> stages;
    Engine& engine = game.engine();
    if (hell) {
        const auto config = engine.load_table("HellConfig.dat");
        for (int i = 0; config && i < config->count(); ++i) {
            const int tried = engine.baldr_count(Engine::BaldrCount::HellTried, i), won = engine.baldr_count(Engine::BaldrCount::HellWon, i);
            std::string about = "地獄度 " + std::to_string(config->get_int(i, 1)) + "%　CLEAR / TRY " + std::to_string(won) + " / " + std::to_string(tried) + "@n@n敵：";
            for (int k = 0; k < 8; ++k) {
                const int mech = config->get_int(i, 3 + k), many = config->get_int(i, 11 + k);
                if (mech == -999) continue;
                const BaldrMech* m = engine.battle()->mech_file(std::max(mech, 0));
                if (m) about += "@n　" + m->texts[0] + (many > 1 ? " ×" + std::to_string(many) : "");
            }
            rows.push_back({config->get_str(i, 0), won > 0 ? "CLEAR" : "", about + "@n@n" + config->get_str(i, 22), won > 0});
            stages.push_back(i);
        }
    } else {
        const int reached = engine.baldr_count(Engine::BaldrCount::Survived, 0);
        for (int stage = 0; stage == 0 || stage < reached; stage += 5) {
            rows.push_back({"STAGE " + std::to_string(stage + 1), "", "ステージ " + std::to_string(stage + 1) + " から始めます。", false});
            stages.push_back(stage);
        }
    }
    return std::make_unique<ListScreen>(
        game, ListScreen::Look{hell ? "地獄モード" : "サバイバルモード", "SelectHellStage.spm", 0, 5, 408, 100, 14, "戻る"}, std::move(rows),
        [pick, stages](int row) { pick(stages[static_cast<size_t>(row)]); }, [pick] { pick(-1); });
}

} // namespace nexas
