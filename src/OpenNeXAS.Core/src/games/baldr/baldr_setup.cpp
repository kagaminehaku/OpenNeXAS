// The setup before a battle of BALDR SKY (Dive2 0x4600a0): the equipment (CEquipMenu 0x47a5f0), what can be developed
// (0x4d55f0) and the plug-ins (CPlugInMenu 0x4ef320). The places are those of Button.dat's rows 351 to 450.
#include "baldr_screens.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace nexas {

namespace {

const std::string kButton = "WeaponButton.spm", kPlugs = "PlugInMenu.spm";
constexpr double kListX = 270, kListY = 34, kInfoX = 314, kInfoY = 277, kEquipX = 195, kEquipY = 393, kSetsY = 34;
constexpr int kListRows = 9;

class SetupScreen : public BaldrScreen {
public:
    explicit SetupScreen(Game& game) : BaldrScreen(game) {
        for (int w : gear_.offers()) news_.push_back(w);
        if (gear_.on(BaldrGear::Plug::Equipment) || gear_.row(BaldrGear::Plug::Equipment) < 0) tabs_.push_back(Equip);
        if (gear_.on(BaldrGear::Plug::Develop)) tabs_.push_back(Develop);
        tabs_.push_back(PlugIns);
        tab_ = tabs_[0];
        fill();
    }

    void draw(DrawList& list) override {
        game_.draw_asset(list, "SetupMenuBG01.png", "", 0, 0, 1);
        box(list, 0, 0, 800, 28, 0x101820, 0.85);
        for (size_t i = 0; i < tabs_.size(); ++i) {
            const double x = 8 + i * 124.0;
            const bool now = tabs_[i] == tab_, over = tab_at_ == static_cast<int>(i);
            box(list, x, 3, 118, 22, now ? 0x3A7AA8 : over ? 0x2A4C66 : 0x203040, 0.9);
            centred(list, tabs_[i] == Equip ? "装備" : tabs_[i] == Develop ? "開発" : "プラグイン", x + 59, 6, 14);
        }
        right(list, "フォース " + std::to_string(gear_.points), 650, 6, 14, 0xA0E8FF);
        box(list, 672, 3, 120, 22, start_at_ ? 0xD06020 : 0x903810, 0.95);
        centred(list, "戦闘開始", 732, 6, 14);
        if (leaves()) {
            box(list, 400, 3, 110, 22, leave_at_ ? 0x2A4C66 : 0x203040, 0.95);
            centred(list, "タイトルへ", 455, 6, 14);
        }
        if (tab_ == Equip) draw_equip(list);
        else if (tab_ == Develop) draw_develop(list);
        else draw_plugs(list);
        const double t = game_.now() - start_;
        if (!news_.empty() && t < 6000) { // what the last battles have made possible
            std::string names;
            for (size_t i = 0; i < news_.size() && i < 4; ++i) names += (i ? "、" : "") + gear_.mech()->weapons[news_[i]].texts[0];
            const double a = std::clamp((6000 - t) / 600, 0.0, 1.0);
            box(list, 0, 566, 800, 28, 0x000000, 0.7 * a);
            centred(list, "開発可能になった兵器：" + names, 400, 572, 14, 0xFFFF80, a);
        }
    }

    void pointer(int type, double x, double y, int button) override {
        const Spot before = at_;
        const int tab_before = tab_at_;
        const bool start_before = start_at_;
        at_ = spot(x, y);
        tab_at_ = -1;
        for (size_t i = 0; i < tabs_.size(); ++i)
            if (y < 28 && x >= 8 + i * 124.0 && x < 126 + i * 124.0) tab_at_ = static_cast<int>(i);
        start_at_ = y < 28 && x >= 672 && x < 792;
        const bool leave_before = std::exchange(leave_at_, leaves() && y < 28 && x >= 400 && x < 510);
        if (leave_at_ && !leave_before) game_.play_system_se(0);
        if ((at_.kind && (at_.kind != before.kind || at_.row != before.row)) || (tab_at_ >= 0 && tab_at_ != tab_before) || (start_at_ && !start_before))
            game_.play_system_se(0);
        if (type != 1) return;
        if (button == 1) return drop();
        if (button != 0) return;
        if (start_at_) {
            game_.play_system_se(1);
            close();
            return;
        }
        if (leave_at_) return game_.confirm(7, [g = &game_] { g->return_to_title(); });
        if (tab_at_ >= 0) {
            show(tabs_[tab_at_]);
            return;
        }
        press();
    }

    void wheel(double dy) override {
        const int step = dy > 0 ? -1 : 1;
        if (tab_ == PlugIns) scroll_ = std::clamp(scroll_ + step * 80, 0, std::max(0, tall_ - 560));
        else if (tab_ == Develop) scroll_ = std::clamp(scroll_ + step, 0, std::max(0, static_cast<int>(offers_.size()) - 12));
        else scroll_ = std::clamp(scroll_ + step, 0, std::max(0, (static_cast<int>(owned_.size()) + 2) / 3 - kListRows));
    }

    bool key(const std::string& name) override {
        if (name == "Enter" || name == "Return") {
            game_.play_system_se(1);
            close();
        } else if (name == "Tab" || name == "Left" || name == "Right") {
            const auto now = std::find(tabs_.begin(), tabs_.end(), tab_) - tabs_.begin();
            const auto n = static_cast<std::ptrdiff_t>(tabs_.size());
            show(tabs_[static_cast<size_t>((now + (name == "Left" ? n - 1 : 1)) % n)]);
        } else if (name == "Up" || name == "Down" || name == "PageUp" || name == "PageDown") {
            wheel(name == "Up" || name == "PageUp" ? 1 : -1);
        } else if (name == "Escape") {
            picked_ = Spot{};
        }
        return true;
    }

private:
    enum Tab { Equip, Develop, PlugIns };
    enum Kind { Nothing, Slot, Owned, SetRow, Offer, Plug };
    struct Spot {
        int kind = Nothing, row = -1;
        double dx = 0, dy = 0; // in it
    };

    void show(Tab tab) {
        tab_ = tab;
        scroll_ = 0;
        at_ = picked_ = Spot{};
        fill();
        game_.play_system_se(1);
    }

    void fill() {
        owned_.clear();
        const auto& weapons = gear_.mech()->weapons;
        for (size_t i = 0; i < weapons.size(); ++i) {
            if (!weapons[i].present || gear_.weapons[i].state < 0) continue;
            const int kind = weapons[i].numbers[7];
            const bool crash = gear_.force_gauges() > 0 && gear_.on(BaldrGear::Plug::ForceAB);
            if ((kind == 1 && !crash) || (kind == 2 && !gear_.on(BaldrGear::Plug::Initializer)) || kind > 2) continue;
            owned_.push_back(static_cast<int>(i));
        }
        offers_.clear();
        for (const auto& r : gear_.recipes)
            if (r.weapon >= 0 && r.weapon < static_cast<int>(weapons.size()) && gear_.weapons[r.weapon].state == BaldrGear::kOffered)
                offers_.push_back(r.weapon);
        lines_.clear();
        int y = 0;
        for (int row : gear_.plug_order) {
            if (row < 0 || row >= static_cast<int>(gear_.plugs.size())) continue;
            const int kind = gear_.plug_rows[row].kind;
            if (kind != 0 && !(gear_.plugs[row] & BaldrGear::kOwned)) continue;
            if (kind == 0 && !lines_.empty() && gear_.plug_rows[lines_.back().row].kind == 0) y -= 38, lines_.pop_back(); // none under it
            lines_.push_back({row, y});
            y += kind == 0 ? 38 : kind == 3 ? 66 : 80;
        }
        tall_ = y;
        scroll_ = std::clamp(scroll_, 0, tab_ == PlugIns ? std::max(0, tall_ - 560) : 1 << 20);
    }

    static double slot_x(int slot) { return kEquipX + (slot == 12 ? 201 : slot == 13 ? 441 : 121 + slot % 3 * 160); }
    static double slot_y(int slot) { return kEquipY + (slot >= 12 ? 141 : 37 + slot / 3 * 26); }

    Spot spot(double x, double y) const {
        const auto in = [&](double l, double t, double w, double h) { return x >= l && y >= t && x < l + w && y < t + h; };
        if (tab_ == Equip) {
            for (int i = 0; i < 14; ++i)
                if (in(slot_x(i), slot_y(i), 159, 25)) return {Slot, i, x - slot_x(i), y - slot_y(i)};
            for (int i = 0; i < kListRows * 3; ++i) {
                const size_t at = static_cast<size_t>(scroll_) * 3 + i;
                const double l = kListX + 21 + i % 3 * 160, t = kListY + 5 + i / 3 * 26;
                if (at < owned_.size() && in(l, t, 159, 25)) return {Owned, owned_[at], x - l, y - t};
            }
            for (int i = 0; i < static_cast<int>(gear_.sets.size()) && i < 20; ++i)
                if (sets() && in(5, kSetsY + 5 + i * 26, 159, 25)) return {SetRow, i};
        } else if (tab_ == Develop) {
            for (int i = 0; i < 12 && scroll_ + i < static_cast<int>(offers_.size()); ++i)
                if (in(40, 60 + i * 40, 720, 38)) return {Offer, offers_[scroll_ + i]};
        } else {
            for (const Line& l : lines_) {
                const int kind = gear_.plug_rows[l.row].kind;
                if (kind != 0 && in(kind == 3 ? 340 : 36, 32 + l.y - scroll_, kind == 3 ? 418 : 720, kind == 3 ? 62 : 74) && y > 30) return {Plug, l.row};
            }
        }
        return {};
    }

    bool sets() const { return gear_.row(BaldrGear::Plug::Sets) < 0 || gear_.on(BaldrGear::Plug::Sets); }
    void refuse(const std::string& why) { said_ = why, said_at_ = game_.now(); }

    void press() {
        switch (at_.kind) {
        case Slot: case Owned: {
            const int weapon = at_.kind == Slot ? gear_.hand[at_.row] : at_.row;
            if (weapon >= 0 && at_.dx >= 120 && gear_.mech()->weapons[weapon].numbers[7] == 0 && gear_.weapons[weapon].state > 0) { // its attack
                auto& w = gear_.weapons[weapon];
                w.variant = (w.variant + 1) % (std::min(w.state, 2) + 1);
                game_.play_system_se(1);
                return;
            }
            if (picked_.kind == Nothing || picked_.kind == at_.kind + 100) {
                picked_ = at_;
            } else if (picked_.kind == Owned && at_.kind == Slot) {
                put(at_.row, picked_.row);
            } else if (picked_.kind == Slot && at_.kind == Owned) {
                put(picked_.row, at_.row);
            } else if (picked_.kind == Slot && at_.kind == Slot && picked_.row != at_.row) {
                if (gear_.hand[picked_.row] >= 0) put(at_.row, gear_.hand[picked_.row]);
                else picked_ = at_;
            } else {
                picked_ = picked_.row == at_.row ? Spot{} : at_;
            }
            game_.play_system_se(1);
            break;
        }
        case SetRow:
            gear_.use_set(at_.row);
            picked_ = Spot{};
            game_.play_system_se(1);
            break;
        case Offer:
            if (picked_.kind != Offer || picked_.row != at_.row) {
                picked_ = at_;
                game_.play_system_se(1);
            } else if (gear_.develop(at_.row)) {
                sound("PlugInUnlock");
                refuse(gear_.mech()->weapons[at_.row].texts[0] + "を開発しました");
                picked_ = Spot{};
                fill();
            } else {
                refuse("フォースが足りません");
            }
            break;
        case Plug: {
            const int flags = gear_.plugs[at_.row], kind = gear_.plug_rows[at_.row].kind;
            if (flags & BaldrGear::kLocked) {
                if (picked_.kind != Plug || picked_.row != at_.row) {
                    picked_ = at_;
                    game_.play_system_se(1);
                } else if (gear_.unlock(at_.row)) {
                    sound("PlugInUnlock");
                    gear_.turn(at_.row, true);
                    picked_ = Spot{};
                } else {
                    refuse("フォースが足りません");
                }
                break;
            }
            const bool one_of = kind == 3 && group(at_.row) == 2;
            if (one_of && (flags & BaldrGear::kOn)) break;
            gear_.turn(at_.row, !(flags & BaldrGear::kOn));
            game_.play_system_se(1);
            break;
        }
        default: break;
        }
    }

    void put(int slot, int weapon) {
        if (gear_.equip(slot, weapon)) sound("SystemSE_Equip");
        else refuse(slot >= 12 ? "フォースクラッシュ専用の装備欄です" : "フォースクラッシュの装備欄に装備して下さい");
        picked_ = Spot{};
    }

    void drop() { // the other button takes a weapon off, or gives up what was picked
        if (tab_ == Equip && at_.kind == Slot && picked_.kind == Nothing && gear_.hand[at_.row] >= 0) {
            if (gear_.equip(at_.row, -1)) sound("SystemSE_NoEquip");
            else refuse("全ての通常装備を外すことは出来ません");
            return;
        }
        picked_ = Spot{};
    }

    int group(int row) const {
        while (row > 0 && gear_.plug_rows[row].kind == 3) --row;
        return gear_.plug_rows[row].kind;
    }

    void sound(const std::string& name) {
        game_.engine().scene().pending_audio.push_back({AudioKind::Se, -1, true, name, 100, false, 0});
    }

    void draw_said(DrawList& list, double y) const {
        const double t = game_.now() - said_at_;
        if (said_.empty() || t > 2500) return;
        const double a = std::clamp((2500 - t) / 400, 0.0, 1.0);
        box(list, 150, y - 6, 500, 30, 0x000000, 0.8 * a);
        centred(list, said_, 400, y, 16, 0xFFFFA0, a);
    }

    void glow(DrawList& list, int animation, double x, double y) const {
        const double pulse = 0.65 + 0.35 * std::cos((game_.now() - start_) * 0.006);
        picture(list, kButton, animation, 0, x + 79, y + 12, pulse);
    }

    void draw_equip(DrawList& list) {
        // The list, no longer than there is room.
        const size_t first = list.items.size();
        picture(list, "WeaponList.spm", 0, 0, kListX, kListY);
        const float most = 5 + kListRows * 26;
        for (size_t i = first; i < list.items.size(); ++i) list.items[i].h = list.items[i].sh = std::min(list.items[i].h, most);
        box(list, kListX + 16, kListY + most - 1, 514, 2, 0x7C8C94, 1);
        for (int i = 0; i < kListRows * 3; ++i) {
            const size_t at = static_cast<size_t>(scroll_) * 3 + i;
            if (at >= owned_.size()) break;
            const double x = kListX + 21 + i % 3 * 160, y = kListY + 5 + i / 3 * 26;
            const bool worn = std::find(gear_.hand.begin(), gear_.hand.end(), owned_[at]) != gear_.hand.end();
            weapon(list, owned_[at], x, y, worn ? 0.55 : 1);
            if (picked_.kind == Owned && picked_.row == owned_[at]) glow(list, 11, x, y);
            else if (at_.kind == Owned && at_.row == owned_[at]) glow(list, 9, x, y);
        }
        const int all = (static_cast<int>(owned_.size()) + 2) / 3;
        if (all > kListRows) { // how far it is down
            const double room = most - 10, h = room * kListRows / all;
            box(list, kListX + 505, kListY + 5, 14, room, 0x101820, 0.7);
            box(list, kListX + 507, kListY + 5 + (room - h) * scroll_ / (all - kListRows), 10, h, 0x8CB4C8, 0.9);
        }
        picture(list, "EquipInfo.spm", 0, 0, kInfoX, kInfoY);
        const int shown = at_.kind == Owned ? at_.row : at_.kind == Slot ? gear_.hand[at_.row] : picked_.kind == Owned ? picked_.row
                        : picked_.kind == Slot ? gear_.hand[picked_.row] : -1;
        if (shown >= 0) draw_info(list, shown);
        picture(list, "EquipList.spm", 0, 0, kEquipX, kEquipY);
        for (int i = 0; i < 14; ++i) {
            const bool shut = (i == 12 && !gear_.on(BaldrGear::Plug::ForceAB)) || (i == 13 && !gear_.on(BaldrGear::Plug::ForceBC));
            if (shut) {
                if (i == 13) picture(list, "EquipList.spm", 3, 0, kEquipX + 361, kEquipY + 141);
                continue;
            }
            weapon(list, gear_.hand[i], slot_x(i), slot_y(i));
            if (picked_.kind == Slot && picked_.row == i) glow(list, 11, slot_x(i), slot_y(i));
            else if (at_.kind == Slot && at_.row == i) glow(list, 9, slot_x(i), slot_y(i));
        }
        if (sets()) {
            picture(list, "EquipSetList.spm", 0, 0, 0, kSetsY);
            for (int i = 0; i < static_cast<int>(gear_.sets.size()) && i < 20; ++i) {
                const double y = kSetsY + 5 + i * 26;
                picture(list, "EquipSetButton.spm", 0, 0, 5, y);
                text(list, gear_.sets[i].name, 12, y + 3, 12);
                if (gear_.set == i) picture(list, "EquipSetButton.spm", 2, 0, 84, y + 12);
                else if (at_.kind == SetRow && at_.row == i) picture(list, "EquipSetButton.spm", 2, 0, 84, y + 12, 0.5);
            }
        }
        draw_said(list, 572);
    }

    void draw_info(DrawList& list, int weapon) const { // CEquipInfo 0x477530
        const auto& w = gear_.mech()->weapons[weapon];
        const auto& mine = gear_.weapons[weapon];
        text(list, w.texts[0], kInfoX + 10, kInfoY + 2, 13, 0xA0E0FF);
        int row = 0;
        for (const std::string& words : rows(w.texts[2].empty() ? w.texts[1] : w.texts[2], 13, 462))
            if (row < 4) text(list, words, kInfoX + 12, kInfoY + 21 + row++ * 18, 13);
        std::string numbers = "熱量 " + std::to_string(mine.heat);
        if (w.numbers[7] == 0)
            numbers += mine.state >= 2 ? "　経験値 MAX" : "　経験値 " + std::to_string(mine.exp) + "/" + std::to_string(gear_.experience(weapon));
        right(list, numbers, kInfoX + 474, kInfoY + 93, 13, 0xFFE0A0);
    }

    void draw_develop(DrawList& list) const {
        text(list, "開発可能な兵器", 40, 38, 16, 0xA0E0FF);
        if (offers_.empty()) centred(list, "開発できる兵器はありません", 400, 280, 18, 0xC0C8D0);
        for (int i = 0; i < 12 && scroll_ + i < static_cast<int>(offers_.size()); ++i) {
            const int weapon_row = offers_[scroll_ + i];
            const auto* r = gear_.recipe(weapon_row);
            const auto& w = gear_.mech()->weapons[weapon_row];
            const double y = 60 + i * 40;
            const bool over = at_.kind == Offer && at_.row == weapon_row, picked = picked_.kind == Offer && picked_.row == weapon_row;
            box(list, 40, y, 720, 38, picked ? 0x704010 : over ? 0x2A4C66 : 0x182430, 0.85);
            text(list, w.texts[0], 52, y + 4, 16);
            const auto about = rows(w.texts[2], 12, 480);
            if (!about.empty()) text(list, about[0], 56, y + 23, 12, 0xB8C4CC);
            right(list, std::to_string(r->cost) + " フォース", 748, y + 4, 15, gear_.points >= r->cost ? 0xA0FFB0 : 0xFF8080);
            if (picked) right(list, "もう一度押すと開発します", 748, y + 22, 12, 0xFFFFA0);
        }
        draw_said(list, 552);
    }

    void draw_plugs(DrawList& list) const {
        for (const Line& l : lines_) {
            const double y = 32 + l.y - scroll_;
            if (y < -80 || y > 600) continue;
            const auto& p = gear_.plug_rows[l.row];
            const int flags = gear_.plugs[l.row];
            if (p.kind == 0) {
                picture(list, kPlugs, 3, 0, 19, y);
                text(list, p.name, 52, y + 8, 17);
                continue;
            }
            const bool on = (flags & BaldrGear::kOn) != 0, locked = (flags & BaldrGear::kLocked) != 0;
            const bool over = at_.kind == Plug && at_.row == l.row, picked = picked_.kind == Plug && picked_.row == l.row;
            const double shade = on ? 1 : 0.62;
            const std::string state = locked ? std::to_string(p.cost) : on ? "ON" : "OFF";
            const uint32_t colour = locked ? (gear_.points >= p.cost ? 0xFFFF60 : 0xFF8080) : on ? 0x80FF90 : 0x9098A0;
            if (p.kind == 3) {
                const double x = 340;
                picture(list, kPlugs, 2, 0, x, y, shade);
                if (locked) picture(list, kPlugs, 5, static_cast<int>((game_.now() - start_) / 60) % 8, x, y, picked ? 1 : 0.7);
                text(list, p.name, x + 26, y + 8, 15, 0xFFFFFF, shade);
                right(list, state, x + (locked ? 370 : 345), y + (locked ? 46 : 34), locked ? 12 : 13, colour);
                if (over) box(list, x + 4, y + 2, 410, 30, 0x60C0FF, 0.18);
                if (picked && locked) right(list, "もう一度押すと解除します", x + 405, y + 14, 12, 0xFFFFA0);
                continue;
            }
            const double x = 36;
            picture(list, kPlugs, 1, 0, x, y, shade);
            if (locked) picture(list, kPlugs, 4, static_cast<int>((game_.now() - start_) / 60) % 8, x + 58, y, picked ? 1 : 0.7);
            text(list, p.name, x + 84, y + 29, 13, 0xFFFFFF, shade);
            int row = 0;
            for (const std::string& words : rows(p.text, 12, 395))
                if (row < 3) text(list, words, x + 310, y + 5 + row++ * 15, 12, 0xD0D8E0, shade);
            right(list, state, x + (locked ? 662 : 640), y + (locked ? 68 : 48), locked ? 12 : 13, colour);
            if (over) box(list, x + 64, y + 18, 222, 40, 0x60C0FF, 0.18);
            if (picked && locked) right(list, "もう一度押すと解除します", x + 712, y + 40, 12, 0xFFFFA0);
        }
        if (tall_ > 560) {
            const double h = 560.0 * 560 / tall_;
            box(list, 786, 34, 10, 560, 0x101820, 0.7);
            box(list, 787, 34 + (560 - h) * scroll_ / (tall_ - 560), 8, h, 0x8CB4C8, 0.9);
        }
        draw_said(list, 560);
    }

    struct Line { int row, y; };
    std::vector<Tab> tabs_;
    Tab tab_ = Equip;
    std::vector<int> owned_, offers_, news_;
    std::vector<Line> lines_;
    int tall_ = 0, scroll_ = 0;
    Spot at_, picked_;
    int tab_at_ = -1;
    bool start_at_ = false, leave_at_ = false;
    bool leaves() const { return game_.engine().baldr_mode != Engine::BaldrMode::Story; } // there is no story to go on with
    std::string said_;
    double said_at_ = 0;
};

} // namespace

std::unique_ptr<GameScreen> make_baldr_setup_screen(Game& game) { return std::make_unique<SetupScreen>(game); }

} // namespace nexas
