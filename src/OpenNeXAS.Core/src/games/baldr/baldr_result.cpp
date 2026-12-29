// After a battle of BALDR SKY: how it went and what the weapons have learnt (CBattleResult, Dive2 0x4d8ae0, Dive1 0x4cd9b0),
// and the window for what was found (CGetItem 0x4bdb70).
#include "baldr_screens.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <utility>

namespace nexas {

namespace {

const std::string kResult = "BattleResult.spm", kItem = "GetItem.spm";

class ResultScreen : public BaldrScreen {
public:
    explicit ResultScreen(Game& game) : BaldrScreen(game), result_(game.engine().result), grown_(game.engine().grown) {}

    void draw(DrawList& list) override {
        const double t = game_.now() - start_;
        box(list, 0, 0, 800, 600, 0x000810, std::min(0.75, t / 400));
        const double in = std::clamp(t / 300, 0.0, 1.0), grow = std::clamp((t - 700) / 900, 0.0, 1.0);
        int destroyed = 0;
        for (const auto& [mech, n] : result_.destroyed) destroyed += n;
        char time[32];
        std::snprintf(time, sizeof time, "%d:%02d:%02d", result_.frames / 3600, result_.frames / 60 % 60, result_.frames % 60 * 100 / 60);
        const std::string values[4] = {std::to_string(destroyed), time, std::to_string(static_cast<int>(result_.points * grow + 0.5)),
                                       std::to_string(result_.combo)};
        for (int i = 0; i < 4; ++i) {
            const double x = 4 + i * 198 - (1 - in) * 60, y = 24;
            picture(list, kResult, 0, i, x, y, in);
            right(list, values[i], x + 190, y + 6, 16, 0xFFFF90, in);
        }
        picture(list, kResult, 1, 0, 92, 62, in); // who was destroyed
        double x = 112;
        for (const auto& [mech, n] : result_.destroyed) {
            const BaldrMech* m = game_.engine().battle()->mech_file(mech);
            if (!m) continue;
            const std::string words = m->texts[0] + (n > 1 ? " ×" + std::to_string(n) : "");
            const double wide = text_width(utf8_to_utf32(words), style(14)) + 18;
            if (x + wide > 700) break;
            text(list, words, x, 74, 14, 0xFFFFFF, in);
            x += wide;
        }
        picture(list, kResult, 2, 0, 8, 116, in);
        for (int row = 0; row < 4; ++row) {
            const double y = 138 + row * 109;
            picture(list, kResult, 3, row, 8, y, in);
            for (int button = 0; button < 3; ++button) draw_weapon(list, row * 3 + button, y + button * 35, in, grow);
        }
        picture(list, kResult, 2, 1, 8, 572, in);
    }

    void pointer(int type, double, double, int button) override {
        if (type == 1 && button == 0) go_on();
    }
    bool key(const std::string& name) override {
        if (name == "Enter" || name == "Return" || name == "Space") go_on();
        return true;
    }

private:
    void draw_weapon(DrawList& list, int slot, double y, double in, double grow) const {
        picture(list, kResult, 4, slot % 3, 40, y, in);
        picture(list, kResult, 5, 0, 132, y, in);
        const auto g = std::find_if(grown_.begin(), grown_.end(), [&](const BaldrGear::Grown& one) {
            return one.weapon >= 0 && one.weapon == result_.hand[static_cast<size_t>(slot)];
        });
        if (g == grown_.end()) return;
        const auto& w = gear_.mech()->weapons[g->weapon];
        text(list, w.texts[0], 216, y + 5, 14, 0xFFFFFF, in);
        const double heat = gear_.weapons[g->weapon].heat + g->cooler * (1 - grow);
        bar(list, kResult, 7, g->cooler > 0 ? 1 : 0, 166, y + 23, heat / 80);
        picture(list, kResult, 5, 1, 330, y, in);
        const int need = std::max(1, w.numbers[5] * (g->level == 1 ? 2 : 1));
        const bool up = g->new_level > g->level && grow >= 1;
        const int level = up ? g->new_level : g->level;
        const double part = level >= 2 ? 1 : up ? static_cast<double>(g->after) / std::max(1, w.numbers[5] * (level == 1 ? 2 : 1))
                                                : (g->before + g->exp * grow) / need;
        bar(list, kResult, 8, 1, 372, y + 9, part);
        picture(list, kResult, 6, std::clamp(level, 0, 2), 362, y + 15, in);
        if (up) picture(list, kResult, 5, 3, 436, y + 15, 0.6 + 0.4 * std::cos(game_.now() * 0.01));
        picture(list, kResult, 5, 2, 494, y + 2, in);
        const std::string numbers[5] = {std::to_string(g->used.uses), std::to_string(g->used.hits), std::to_string(g->used.damage),
                                        g->level >= 2 ? "MAX" : "+" + std::to_string(g->exp), g->cooler > 0 ? "-" + std::to_string(g->cooler) : "0"};
        static constexpr double kEnd[5] = {552, 607, 664, 722, 772};
        for (int i = 0; i < 5; ++i) right(list, numbers[i], kEnd[i], y + 8, 13, i == 4 && g->cooler > 0 ? 0x90E0FF : 0xFFFFFF, in);
    }

    void go_on() {
        if (game_.now() - start_ < 1700) {
            start_ = game_.now() - 1700;
            return;
        }
        game_.play_system_se(1);
        close();
    }

    BaldrBattle::Record result_;
    std::vector<BaldrGear::Grown> grown_;
};

class FindsScreen : public BaldrScreen {
public:
    explicit FindsScreen(Game& game) : BaldrScreen(game), finds_(std::move(game.engine().finds)) {
        game.engine().finds.clear();
        begin();
    }

    void draw(DrawList& list) override {
        if (at_ >= finds_.size()) return;
        const double t = (game_.now() - start_) * 60 / 1000.0;
        const auto& f = finds_[at_];
        const double open = std::clamp(t / 8, 0.0, 1.0), half = 70 * open;
        box(list, 0, 300 - half, 800, half * 2, 0x04080C, 0.88);
        picture(list, kItem, 0, 0, 400, 300 - half);
        picture(list, kItem, 1, 0, 400, 300 + half);
        if (open < 1) return;
        const auto& weapons = gear_.mech()->weapons;
        const auto name_of = [](const auto& all, int row) { return row >= 0 && row < static_cast<int>(all.size()); };
        std::string kind, name, about;
        switch (f.kind) {
        case 0:
            kind = "兵器";
            if (name_of(weapons, f.row)) name = weapons[f.row].texts[0], about = weapons[f.row].texts[2];
            break;
        case 2:
            kind = "プラグイン";
            if (name_of(gear_.plug_rows, f.row)) {
                const auto& p = gear_.plug_rows[f.row];
                name = p.name, about = p.text;
                if (p.kind == 3) { // whose option it is
                    int first = f.row;
                    while (first > 0 && gear_.plug_rows[first].kind == 3) --first;
                    name = gear_.plug_rows[first].name + "」のオプション「" + name;
                }
            }
            break;
        case 3:
            kind = "チュートリアル";
            if (name_of(gear_.tutorial_names, f.row)) name = gear_.tutorial_names[f.row][0], about = gear_.tutorial_names[f.row][1];
            break;
        case 4:
            kind = "ヘルプ";
            if (name_of(gear_.help_names, f.row)) name = gear_.help_names[f.row];
            break;
        case 5:
            kind = "機体";
            if (const BaldrMech* m = game_.engine().battle()->mech_file(f.row)) name = m->texts[0];
            break;
        default: kind = "コイン", name = std::to_string(f.row); break;
        }
        centred(list, kind + "「" + name + "」を入手しました", 400, 246, 18, 0xFFFF80);
        double y = 274;
        int row = 0;
        for (const std::string& words : rows(about, 14, 720))
            if (row++ < 3) centred(list, words, 400, y, 14), y += 19;
        if (asks()) {
            centred(list, "プラグインを有効にしますか？", 400, 334, 14, 0xA0E0FF);
            for (int i = 0; i < 2; ++i) {
                box(list, 300 + i * 110, 351, 90, 18, choice_ == i ? 0x3A7AA8 : 0x203040, 0.95);
                centred(list, i == 0 ? "はい" : "いいえ", 345 + i * 110, 353, 14);
            }
        } else if (f.kind == 2 && name_of(gear_.plugs, f.row) && (gear_.plugs[f.row] & BaldrGear::kLocked)) {
            centred(list, "解除には " + std::to_string(gear_.plug_rows[f.row].cost) + " フォースが必要です", 400, 340, 14, 0xFFC080);
        } else if (f.kind == 2 && f.on) {
            centred(list, "プラグインを有効にします", 400, 340, 14, 0xA0E0FF);
        }
    }

    void pointer(int type, double x, double y, int button) override {
        const int before = choice_;
        if (asks() && y >= 348 && y < 372) {
            for (int i = 0; i < 2; ++i)
                if (x >= 300 + i * 110 && x < 390 + i * 110) choice_ = i;
            if (choice_ != before) game_.play_system_se(0);
        }
        if (type != 1 || button != 0 || game_.now() - start_ < 200) return;
        if (asks() && !(y >= 348 && y < 372 && x >= 300 && x < 500)) return;
        next();
    }
    bool key(const std::string& name) override {
        if (name == "Left" || name == "Right") choice_ = 1 - choice_;
        else if ((name == "Enter" || name == "Return" || name == "Space") && game_.now() - start_ >= 200) next();
        return true;
    }

private:
    bool asks() const { // one that works at once but was not switched on by the story
        if (at_ >= finds_.size() || finds_[at_].kind != 2 || finds_[at_].on) return false;
        const int row = finds_[at_].row;
        return gear_.usable(row) && !(gear_.flags(row) & BaldrGear::kOn) && gear_.plug_rows[row].kind != 2;
    }
    void begin() {
        start_ = game_.now();
        choice_ = 0;
        game_.engine().scene().pending_audio.push_back({AudioKind::Se, -1, true, "GetItem", 100, false, 0});
    }
    void next() {
        if (asks() && choice_ == 0) gear_.turn(finds_[at_].row, true);
        game_.play_system_se(1);
        if (++at_ < finds_.size()) return begin();
        close();
    }

    std::vector<Engine::Find> finds_;
    size_t at_ = 0;
    int choice_ = 0;
};

// The three best of the survival mode (CSurvivalResult, Dive2 0x4d3180): how long, how many points, the longest combo.
class SurvivedScreen : public BaldrScreen {
public:
    explicit SurvivedScreen(Game& game) : BaldrScreen(game) {
        const auto& r = game.engine().survived;
        const int values[kLists] = {r.frames, r.points, r.combo};
        auto& kept = game.engine().vm().global().lists[kList];
        const std::time_t now = std::time(nullptr);
        const std::tm* day = std::localtime(&now);
        const int today = day ? (day->tm_year + 1900) * 10000 + (day->tm_mon + 1) * 100 + day->tm_mday : 0;
        for (int k = 0; k < kLists; ++k) {
            for (int i = 0; i < kRows; ++i) best_[k][i] = {kept[(k * kRows + i) * 2], kept[(k * kRows + i) * 2 + 1]};
            int at = 0;
            while (at < kRows && best_[k][at].first >= values[k]) ++at;
            if (at < kRows && values[k] > 0) {
                std::move_backward(best_[k] + at, best_[k] + kRows - 1, best_[k] + kRows);
                best_[k][at] = {values[k], today};
                new_[k] = at;
            }
            for (int i = 0; i < kRows; ++i) kept[(k * kRows + i) * 2] = best_[k][i].first, kept[(k * kRows + i) * 2 + 1] = best_[k][i].second;
        }
        game.engine().save_global();
    }

    void draw(DrawList& list) override {
        static const std::string kSheet = "SurvivalResult.spm";
        const double in = std::clamp((game_.now() - start_) / 270.0, 0.0, 1.0), x = 279 - (1 - in) * 520, y = 170;
        box(list, 0, 0, 800, 600, 0x000000, 0.35 * in);
        centred(list, "STAGE " + std::to_string(game_.engine().survival_stage_shown), x + 121, y - 34, 24, 0xFFFFFF, in);
        picture(list, kSheet, 0, 0, x, y);
        for (int k = 0; k < kLists; ++k)
            for (int i = 0; i < kRows; ++i) {
                const auto [value, day] = best_[k][i];
                if (value <= 0) continue;
                const double row = y + 30 + k * 80 + i * 20;
                if (new_[k] == i) picture(list, kSheet, 1, 0, x + 46, row, 0.25 + 0.15 * std::cos(game_.now() * 0.006));
                char words[32];
                if (k == 0) std::snprintf(words, sizeof words, "%d:%02d:%02d", value / 3600, value / 60 % 60, value % 60 * 100 / 60);
                else std::snprintf(words, sizeof words, "%d", value);
                right(list, words, x + 117, row, 12);
                std::snprintf(words, sizeof words, "%d/%02d/%02d", day / 10000, day / 100 % 100, day % 100);
                right(list, words, x + 215, row, 12, 0x101820);
            }
    }

    void pointer(int type, double, double, int) override {
        if (type == 1 && game_.now() - start_ > 400) close();
    }
    bool key(const std::string& name) override {
        if ((name == "Enter" || name == "Return" || name == "Space" || name == "Escape") && game_.now() - start_ > 400) close();
        return true;
    }

private:
    static constexpr int kLists = 3, kRows = 3, kList = 1000001; // no script's own
    std::pair<int, int> best_[kLists][kRows];                    // {value, day}
    int new_[kLists] = {-1, -1, -1};
};

} // namespace

std::unique_ptr<GameScreen> make_baldr_survived_screen(Game& game) { return std::make_unique<SurvivedScreen>(game); }
std::unique_ptr<GameScreen> make_baldr_result_screen(Game& game) { return std::make_unique<ResultScreen>(game); }
std::unique_ptr<GameScreen> make_baldr_finds_screen(Game& game) { return std::make_unique<FindsScreen>(game); }

} // namespace nexas
