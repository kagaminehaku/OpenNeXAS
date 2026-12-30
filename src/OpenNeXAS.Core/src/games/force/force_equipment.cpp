// BALDR FORCE's weapons before a fight (0x47adc0): the thirteen the machine carries, ten sets of them, the list of all there are,
// and behind them the machine that shows what each one does.
#include "games/force/fight.h"
#include "games/force/force_screen.h"

namespace nexas {
namespace {

using force::Arms;
using force::Fight;

class Equipment : public ForceScreen {
public:
    explicit Equipment(ForceUi& ui) : ForceScreen(ui), arms_(ui.game().engine().net()->arms), show_(ui.game().engine().new_net()) {
        show_->open_show();
        point(0);
    }
    ~Equipment() override {
        show_->clear();
        ui_.net_sounds();
    }

protected:
    void step() override {
        const int to = slot_ >= 0 ? Slide : 0;
        if (ticks_ % 2 == 0) {
            show_->arms.rows = arms_.rows;
            show_->step();
            ui_.net_sounds();
            if (slide_ != to) { // 8 at first, one less each frame
                int done = 0, by = 8;
                while (by > 0 && done < Slide - std::abs(slide_ - to)) done += by--;
                slide_ += (to > slide_ ? 1 : -1) * std::min(std::max(1, by), std::abs(slide_ - to));
                show_->put_show(show_top());
            }
            if (slide_ == 0 && slot_ < 0) from_ = -1;
        }
        come_ = std::min(come_ + 16, 256);
        glow_ += 4;
    }

    void draw_parts(DrawList& list, double alpha) override {
        show_->draw(list);
        const int top = show_top();
        ground(list, 0, top);
        ground(list, top + Fight::ShowHigh, 480);
        if (slide_ < Slide) draw_slots(list, alpha);
        if (slide_ > 0) draw_list(list, alpha);
        if (detail_ >= 0) ui_.detail(list, about(detail_), 1);
        if (shade_ < 256) game_.fill(list, 0, 0, 640, 480, argb(0, 1 - alpha));
    }

    void moved(double x, double y) override {
        if (drag_) return scroll_to(y);
        if (detail_ >= 0) return;
        if (const int i = at(x, y); i >= 0 && i != at_) point(i);
    }
    void released() override { drag_ = false; }
    bool pressed(double x, double y) override {
        if (detail_ >= 0) {
            detail_ = -1;
            return true;
        }
        if (slot_ >= 0 && last_row() > 0 && hot(BarX, ListTop, 20, ListHigh)) {
            drag_ = true;
            scroll_to(y);
            return true;
        }
        if (const int i = at(x, y); i >= 0) {
            if (i != at_) point(i);
            choose();
        }
        return true;
    }
    void right_click() override {
        if (detail_ >= 0) {
            detail_ = -1;
            ui_.sound(ForceUi::Leave);
        } else if (at(px_, py_) >= 0 && explain()) {
        } else {
            leave();
        }
    }
    void wheel(double dy) override {
        if (slot_ < 0 || detail_ >= 0) return;
        top_ = std::clamp(top_ + (dy > 0 ? -1 : 1), 0, last_row());
    }
    bool key(const std::string& name) override {
        const bool enter = name == "Return" || name == "Enter" || name == "Space";
        if (detail_ >= 0) {
            if (enter || name == "Escape" || name == "Tab") detail_ = -1;
        } else if (name == "Escape") {
            leave();
        } else if (enter) {
            choose();
        } else if (name == "Tab") {
            explain();
        } else if (name == "Left" || name == "Right" || name == "Up" || name == "Down") {
            const int to = slot_ < 0 ? beside(name) : std::clamp(at_ + (name == "Left" ? -1 : name == "Right" ? 1 : name == "Up" ? -3 : 3), 0, count() - 1);
            if (to != at_) {
                ui_.sound(ForceUi::Over);
                point(to);
            }
            if (slot_ >= 0) top_ = std::clamp(top_, std::max(0, at_ / 3 - Rows + 1), std::min(last_row(), at_ / 3));
        }
        return true;
    }

private:
    static constexpr int Slide = 36, Rows = 7, Wide = 194, High = 27, ListTop = 291, ListHigh = 189, ListX = 30, BarX = 612;
    static constexpr int First = Arms::Slots; // of the sets, after the slots
    enum Look { Free, Carried, Making, Open, Unknown };
    static constexpr const char *File = "Equipment.ani", *Put = "System07.wav", *Slides = "System06.wav";

    int show_top() const { return Fight::ShowTop * (Slide - slide_) / Slide; }

    // The list: the crashes for the last slot, else the weapons.
    int count() const { return slot_ == Arms::Crash ? Arms::Crashes : Arms::Weapons; }
    int in_list(int i) const { return slot_ == Arms::Crash ? Arms::Weapons + i : i; }
    int last_row() const { return std::max(0, (count() + 2) / 3 - Rows); }

    Look look(int place) const {
        if (arms_.making == place) return Making;
        const auto& row = arms_.rows[place];
        if (row.state == Arms::Had) return arms_.slot_of(place) >= 0 ? Carried : Free;
        const bool item = place >= Arms::Weapons && game_.engine().global_list(0x166, Arms::FirstItem + place - Arms::Weapons) != 0;
        return row.state == Arms::Open || item ? Open : Unknown;
    }

    static void slot_place(int slot, double& x, double& y) {
        x = 58 + Wide * (slot % 3), y = slot == Arms::Crash ? 25 : 133 - High * (slot / 3);
    }

    // What is under the pointer: a slot or a set, or of the list.
    int at(double x, double y) const {
        if (slide_ != (slot_ >= 0 ? Slide : 0)) return -1;
        if (slot_ >= 0) {
            const int c = static_cast<int>(std::floor((x - ListX) / Wide)), r = static_cast<int>(std::floor((y - ListTop) / High));
            const int i = (top_ + r) * 3 + c;
            return c >= 0 && c < 3 && r >= 0 && r < Rows && i < count() ? i : -1;
        }
        if (y >= 0 && y < 24 && x >= 0 && x < 640) return First + static_cast<int>(x / 64);
        for (int i = 0; i < Arms::Slots; ++i) {
            double sx, sy;
            slot_place(i, sx, sy);
            if (x >= sx && x < sx + Wide && y >= sy && y < sy + High) return i;
        }
        return -1;
    }
    int beside(const std::string& name) const {
        const int d = name == "Left" ? -1 : name == "Right" ? 1 : 0;
        if (at_ >= First) return d ? First + (at_ - First + d + Arms::Sets) % Arms::Sets : name == "Down" ? int(Arms::Crash) : at_;
        if (at_ == Arms::Crash) return d ? at_ : name == "Up" ? First + arms_.set : 9;
        if (d) return at_ / 3 * 3 + (at_ % 3 + d + 3) % 3;
        if (name == "Up") return at_ >= 9 ? int(Arms::Crash) : at_ + 3;
        return at_ >= 3 ? at_ - 3 : at_;
    }

    void point(int i) {
        at_ = i;
        glow_ = 0;
        int place = -1;
        if (slot_ < 0 && i < Arms::Slots) place = Arms::place(arms_.now()[i]);
        else if (slot_ >= 0) place = in_list(i);
        if (place < 0 || (slot_ >= 0 && look(place) == Unknown) || place == shown_) return;
        shown_ = place;
        come_ = 0;
        const int number = Arms::number(place);
        show_->show_weapon(place < Arms::Weapons ? number + arms_.level(number) : number);
    }

    void choose() {
        if (slide_ != (slot_ >= 0 ? Slide : 0)) return;
        if (slot_ < 0) {
            if (at_ >= First) {
                arms_.set = at_ - First;
                shown_ = -1;
                ui_.sound(ForceUi::Select);
                return;
            }
            ui_.sound(Slides);
            slot_ = from_ = at_;
            const int place = Arms::place(arms_.now()[slot_]), i = slot_ == Arms::Crash ? place - Arms::Weapons : place;
            top_ = std::clamp(i / 3 - Rows / 2, 0, last_row());
            point(i);
            return;
        }
        const int place = in_list(at_);
        switch (look(place)) {
        case Free: case Carried:
            ui_.sound(Put);
            arms_.put(slot_, place);
            back();
            break;
        case Open:
            detail_ = place;
            ui_.sound(ForceUi::Select);
            ui_.ask("この兵器を開発しますか？", [this, place] {
                if (arms_.rows[place].state == Arms::Locked) arms_.rows[place].state = Arms::Open; // one that was found
                arms_.making = place;
                detail_ = -1;
            }, [this] { detail_ = -1; });
            break;
        default: ui_.sound(ForceUi::Cancel);
        }
    }
    bool explain() {
        const int place = slot_ >= 0 ? in_list(at_) : at_ < Arms::Slots ? Arms::place(arms_.now()[at_]) : -1;
        if (place < 0 || look(place) == Unknown) return false;
        detail_ = place;
        ui_.sound(ForceUi::Select);
        return true;
    }
    void back() {
        const int slot = slot_;
        slot_ = -1;
        shown_ = -1;
        drag_ = false;
        point(slot);
    }
    void leave() {
        if (slot_ >= 0) {
            ui_.sound(Slides);
            back();
        } else {
            go(ForceUi::Cancel, [&ui = ui_] { ui.close(); });
        }
    }
    double knob() const { return std::max(16.0, double(ListHigh) * Rows / (last_row() + Rows)); }
    void scroll_to(double y) {
        top_ = std::clamp(static_cast<int>(std::lround((y - ListTop - knob() / 2) / (ListHigh - knob()) * last_row())), 0, last_row());
    }

    std::string about(int place) {
        if (about_.empty()) about_ = game_.engine().read_any("EquipmentInfo.dat").value_or(std::vector<uint8_t>(1));
        constexpr size_t Size = 240;
        std::string text;
        for (size_t i = Size * (place < Arms::Weapons ? place : place + 1); i < about_.size() && about_[i]; ++i) text += static_cast<char>(about_[i]);
        return sjis_to_utf8(text);
    }

    // The picture of the menu, darker, over what the machine must not cover.
    void ground(DrawList& list, double y0, double y1) {
        if (y1 <= y0) return;
        const size_t first = list.items.size();
        ui_.row(list, 912);
        for (size_t i = first; i < list.items.size(); ++i) cut(list.items[i], 0, y0, 640, y1);
        game_.fill(list, 0, y0, 640, y1 - y0, argb(0x103010, 0.75));
    }
    static void cut(DrawItem& item, double x0, double y0, double x1, double y1) {
        const double left = std::max<double>(item.x, x0), top = std::max<double>(item.y, y0);
        const double w = std::max(0.0, std::min<double>(item.x + item.w, x1) - left), h = std::max(0.0, std::min<double>(item.y + item.h, y1) - top);
        item.sx = static_cast<float>(std::max(0.f, item.sx) + left - item.x), item.sy = static_cast<float>(std::max(0.f, item.sy) + top - item.y);
        item.x = static_cast<float>(left), item.y = static_cast<float>(top);
        item.w = item.sw = static_cast<float>(w), item.h = item.sh = static_cast<float>(h);
    }
    // A bar: a part of a frame.
    void part(DrawList& list, int n, double x, double y, double from, double to, double alpha) {
        if (to <= from) return;
        const size_t first = list.items.size();
        ui_.frame(list, File, 6, n, x, y, alpha);
        for (size_t i = first; i < list.items.size(); ++i) cut(list.items[i], x + from, y, x + to, y + 100);
    }

    void draw_weapon(DrawList& list, int place, Look how, double x, double y, double alpha, bool lit) {
        const auto frame = [&](int anim, int n, double dx, double dy, double a, int32_t blit = 0) { ui_.frame(list, File, anim, n, x + dx, y + dy, a * alpha, blit); };
        const bool crash = place >= Arms::Weapons;
        // 0 to 128 and back; a letter's height, 0 to 3 and back, each weapon its own (0x47e3f0).
        const int t = static_cast<int>(ticks_ % 32), beat = 8 * std::min(t, 32 - t), u = static_cast<int>((ticks_ / 4 + place * 5) % 6), rise = std::min(u, 6 - u);
        if (how == Unknown) {
            frame(1, 1, 0, 0, 1);
            frame(0, 2, 0, 0, 1);
            for (int i = 0; i < 6; ++i) frame(11, 0, 47 + 20 * i, i % 2 ? 11 + rise : 15 - rise, (i % 2 ? beat + 128 : 256 - beat) / 256.0);
        } else {
            const auto& row = arms_.rows[place];
            const int number = Arms::number(place), level = std::clamp(row.level, 0, 2);
            frame(0, 3, 0, 0, 1);
            if (how == Free || how == Carried) {
                frame(0, crash ? 1 : 0, 0, 0, 1);
                if (crash) {
                    part(list, 0, x + 16, y + 19, 0, std::min(130, show_->attack_heat(number)), alpha);
                } else {
                    const int full = std::min(130, show_->attack_heat(number + level)), left = Arms::cooler(full, row.relief);
                    part(list, 0, x + 16, y + 19, 0, left, alpha);
                    part(list, 1, x + 16, y + 19, left, full, alpha);
                    frame(5, level, 131, 3, 1);
                    part(list, 2, x + 142, y + 9, 0, 48.0 * std::min(row.points, int(Arms::Full)) / Arms::Full, alpha);
                    if (level == 2 && row.points >= Arms::Full && left <= full / 3) frame(7, 0, 145 + rise, 8, beat / 256.0, 0x100);
                }
            } else {
                frame(0, 4, 0, 0, 0.75);
            }
            const std::string name = sjis_to_utf8(show_->attack_name(number));
            for (const auto& [dx, dy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) ui_.text(list, x + 5 + dx, y + 3 + dy, name, 0x103010, alpha);
            ui_.text(list, x + 5, y + 3, name, how == Making || how == Open ? 0xb0c0b0 : White, alpha);
            if (how == Carried) frame(10, 0, 167, 13, 1);
            if (how == Making) frame(10, 2, 167, 13, 1 - beat / 256.0);
            if (how == Open) frame(10, 3, 159, 13, beat / 256.0, 0x100);
        }
        if (lit) game_.fill(list, x + 1, y + 1, Wide - 2, High - 2, argb(Bright, 0.12 + 0.3 * std::max(0.0, 1 - glow_ / 128.0)));
    }

    void draw_slots(DrawList& list, double alpha) {
        const double up = -Fight::ShowTop * slide_ / double(Slide);
        const auto frame = [&](int anim, int n, double x, double y) { ui_.frame(list, File, anim, n, x, y + up, alpha); };
        for (int i = 0; i < Arms::Sets; ++i) {
            const bool now = i == arms_.set;
            ui_.frame(list, File, 8, 1, 64 * i, up, alpha * (now ? 1 : 0.5));
            ui_.frame(list, File, 8, 0, 64 * i, up, alpha * (now ? 1 : 0.5));
            char name[24];
            std::snprintf(name, sizeof name, "装備%2d", i + 1);
            ui_.text(list, 64 * i + 5, up + 4, name, now ? Yellow : Dim, alpha);
            if (at_ == First + i) game_.fill(list, 64 * i + 1, up + 1, 62, 22, argb(Bright, 0.3));
        }
        for (const double x : {252.0, 446.0}) frame(1, 1, x, 25), frame(0, 2, x, 25);
        for (int k = 0; k < 6; ++k) {
            frame(2, 1, 1, 25 + High * k), frame(2, 0, 1, 25 + High * k);
            if (k >= 1 && k < 5) frame(3, k - 1, 5, 30 + High * k);
        }
        for (int k = 0; k < 3; ++k) frame(1, 1, 58 + Wide * k, 160), frame(1, 0, 58 + Wide * k, 160), frame(4, k, 132 + Wide * k, 163);
        for (int i = 0; i < Arms::Slots; ++i) {
            if (i == from_) continue; // it goes to the top
            double x, y;
            slot_place(i, x, y);
            draw_weapon(list, Arms::place(arms_.now()[i]), Free, x, y + up, alpha, at_ == i && slot_ < 0);
        }
        if (from_ >= 0) moving(list, alpha);
    }
    void moving(DrawList& list, double alpha) {
        double x, y;
        slot_place(from_, x, y);
        const double k = 1 - slide_ / double(Slide);
        draw_weapon(list, Arms::place(arms_.now()[from_]), Free, x * k, y * k, alpha, false);
    }

    void draw_list(DrawList& list, double alpha) {
        const double down = ListHigh * (1 - slide_ / double(Slide));
        for (int i = top_ * 3; i < std::min(count(), (top_ + Rows) * 3); ++i)
            draw_weapon(list, in_list(i), look(in_list(i)), ListX + Wide * (i % 3), ListTop + High * (i / 3 - top_) + down, alpha, i == at_ && slot_ >= 0);
        if (last_row() > 0) {
            const double y = ListTop + (ListHigh - knob()) * top_ / last_row() + down;
            game_.fill(list, BarX + 4, ListTop + down, 12, ListHigh, argb(Dark, 0.9 * alpha));
            game_.fill(list, BarX + 5, y, 10, knob(), argb(Bright, (drag_ ? 1 : 0.8) * alpha));
        }
        if (from_ >= 0 && slide_ == Slide) moving(list, alpha);
        if (slot_ >= 0 && shown_ >= 0 && shown_ != Arms::place(arms_.now()[slot_])) {
            const double k = 1 - come_ / 256.0;
            draw_weapon(list, shown_, look(shown_), -200 * k * k, 40, alpha, false);
        }
    }

    Arms& arms_;
    std::unique_ptr<Fight> show_;
    int slot_ = -1, from_ = -1; // the slot whose list is open; the one that goes to the top
    int at_ = 0, shown_ = -1, detail_ = -1; // places, but at_
    int slide_ = 0, come_ = 0, glow_ = 0, top_ = 0;
    bool drag_ = false;
    std::vector<uint8_t> about_;
};

} // namespace

std::unique_ptr<GameScreen> make_force_equipment(ForceUi& ui) { return std::make_unique<Equipment>(ui); }

} // namespace nexas
