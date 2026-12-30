// BALDR FORCE's practice before a fight (0x42f3f0): the player's machine and one that only stands there, with a table of what each
// weapon has done since the combo began (0x452510).
#include "games/force/fight.h"
#include "games/force/force_screen.h"

namespace nexas {
namespace {

using force::Arms;
using force::Fight;

class Practice : public ForceScreen {
public:
    explicit Practice(ForceUi& ui) : ForceScreen(ui), fight_(ui.game().engine().new_net()) {
        fight_->arms = ui.game().engine().net()->arms; // what they learn here is not kept
        fight_->difficulty = ui.game().engine().net()->difficulty;
        fight_->open_practice();
        for (int i = 0; i < Arms::Slots; ++i) {
            names_[i] = sjis_to_utf8(fight_->attack_name(fight_->arms.now()[i]));
            longest_ = std::max(longest_, ForceUi::net_width(names_[i], ForceUi::Tiny));
        }
        ui_.practise(fight_.get());
    }
    ~Practice() override {
        ui_.practise(nullptr);
        fight_->clear();
        ui_.net_sounds();
    }

protected:
    void step() override {
        if (ticks_ % 2) return; // thirty a second
        fight_->step();
        ui_.net_sounds();
    }

    void draw_parts(DrawList& list, double alpha) override {
        fight_->draw(list);
        if (const auto* m = fight_->practising()) draw_table(list, *m);
        ui_.net_part(list, "Bmp/BatParts/Parts.grp", ExitLeft, 4, 0, 384, 208, 412, alpha);
        hits_.push_back({ExitLeft, 4, 208, 28, [this] { right_click(); }, ""});
        if (alpha < 1) game_.fill(list, 0, 0, 640, 480, argb(0, 1 - alpha));
    }

    void right_click() override {
        fight_->let_keys_go();
        go(ForceUi::Cancel, [&ui = ui_] { ui.close(); });
    }

private:
    static constexpr double Top = 240, ExitLeft = 432;
    static constexpr int High = 14;
    static constexpr const char* Picture = "Bmp/BatParts/Practice.grp";

    void part(DrawList& list, double x, double y, int left, int top, int right, int bottom, double alpha = 1) const {
        ui_.net_part(list, Picture, x, Top + y, left, top, right, bottom, alpha);
    }
    void number(DrawList& list, double x, double y, int value, int from) const { // three digits
        value = std::clamp(value, 0, 999);
        for (int i = 2; i >= 0 && (value > 0 || i == 2); --i, value /= 10) part(list, x + 6 * i, y, from + value % 10 * 6, 0, from + value % 10 * 6 + 6, 9);
    }
    // A bar of 100 for each bar of life, one over the other, and what is left (0x451e00, 0x452200).
    void bars(DrawList& list, double x, double y, int value, int from) const {
        for (int k = 0; value > 0 && k < 8; ++k, value -= 100, x += 2, y += 2) {
            const int wide = std::min(value, 100);
            part(list, x, y, 0, from, wide, from + 5);
            part(list, x, y, 0, from, 1, from + 5);
            part(list, x + wide - 1, y, 99, from, 100, from + 5);
        }
    }
    static int percent(int damage) { return static_cast<int>(int64_t{damage} * 100 / force::BarLife); } // of a bar

    void draw_table(DrawList& list, const force::Machine& m) const {
        const int hit = (longest_ & ~7) + 28, damage = hit + 44, bar = damage + 44, wide = bar + 124;
        for (int i = 0; i < Arms::Slots; ++i) {
            const double y = High * i;
            for (int x = 0; x < wide - 8; x += 16) part(list, x, y, 104, 12, 104 + std::min(16, wide - 8 - x), 24, 0.5);
            const int line = i % 3 == 2 || i == Arms::Crash ? 28 : 0, end = bar - 8;
            part(list, 0, y + 12, line, 24, line + 16, 27);
            int x = 16;
            for (; x < end; x += 8) part(list, x, y + 12, line + 8, 24, line + 16, 27);
            part(list, x, y + 12, line + 20, 24, line + 28, 27);
            const bool used = m.used[i];
            const int row = used ? 40 : 28;
            if (i < Arms::Crash) part(list, 4, y, i % 3 * 8, row, i % 3 * 8 + 8, row + 12);
            else part(list, 2, y, 24, row, 36, row + 12);
            ui_.net_text(list, 16 + longest_ - ForceUi::net_width(names_[i], ForceUi::Tiny), Top + y + 1, names_[i], ForceUi::Tiny,
                         used ? ForceUi::NetInk{0xa0a0ff, 0x8080e0} : ForceUi::NetInk{});
            part(list, hit + 20, y + 4, 96, 28, 112, 36);
            part(list, damage + 20, y + 4, 112, 28, 132, 36);
            number(list, hit, y + 2, m.hits[i], 0);
            number(list, damage, y + 2, percent(m.damage[i]), 60);
            bars(list, bar, y + 4, percent(m.damage[i]), 12);
        }
        ui_.net_text(list, 1 + longest_, Top + 183, "ALL", ForceUi::Tiny, {0xccccff, 0xb4b4e0});
        part(list, hit + 20, 186, 96, 28, 112, 36);
        part(list, damage + 20, 186, 112, 28, 132, 36);
        number(list, hit, 184, m.combo_hits, 0);
        number(list, damage, 184, percent(m.combo_damage), 60);
        bars(list, bar, 184, percent(m.combo_damage), 17);
    }

    std::unique_ptr<Fight> fight_;
    std::string names_[Arms::Slots];
    int longest_ = 0;
};

} // namespace

std::unique_ptr<GameScreen> make_force_practice(ForceUi& ui) { return std::make_unique<Practice>(ui); }

} // namespace nexas
