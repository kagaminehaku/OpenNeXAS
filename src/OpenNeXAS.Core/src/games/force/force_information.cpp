// BALDR FORCE's machines that were met (0x427260): their list, and what is known of one (0x428660). Their names and what is said
// of them are read from the player's own BaldrForce.exe.
#include "exe_image.h"
#include "games/force/fight.h"
#include "games/force/force_screen.h"

#include <filesystem>

namespace nexas {
namespace {

using force::Fight;

struct Known { // what the program has of a machine
    std::string name, lines[5];
    int pilot = -1, kind = 0, small = 0, range = 0, fights = 0; // fights: after how many something more is told
};

constexpr int Listed = 75;

std::vector<Known> read_known(const std::string& folder) {
    std::vector<Known> all(Listed);
    std::error_code ec;
    std::string path;
    for (const auto& e : std::filesystem::directory_iterator(std::filesystem::u8path(folder), ec)) {
        std::string name = e.path().filename().u8string();
        for (char& c : name)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        if (name == "baldrforce.exe") path = e.path().u8string();
    }
    if (path.empty()) return all;
    const ExeImage exe(path);
    constexpr uint32_t Names = 0x4caba8, Table = 0x4cacac, Size = 532, Code = 0x428660, CodeEnd = 0x429727;
    if (exe.built() != 0x3e1ce454 || !exe.at(Names) || !exe.at(Table + Size * Listed) || !exe.at(CodeEnd)) return all;
    for (int i = 0; i < Listed; ++i) {
        const uint8_t* row = exe.at(Table + Size * i);
        all[i].name = sjis_to_utf8(exe.string_at(Names + Size * i));
        all[i].pilot = static_cast<int8_t>(row[0x104]);
        all[i].kind = row[0x106], all[i].small = row[0x10c], all[i].range = row[0x10d], all[i].fights = row[0x10e];
    }
    // The lines are put into a table on its stack, five for each machine from esp + 0x50: mov dword [esp + n], address.
    for (const uint8_t *p = exe.at(Code), *end = exe.at(CodeEnd) - 11; p < end; ++p) {
        if (p[0] != 0xc7 || (p[1] != 0x44 && p[1] != 0x84) || p[2] != 0x24) continue;
        const auto number = [](const uint8_t* at) { return at[0] | at[1] << 8 | at[2] << 16 | static_cast<uint32_t>(at[3]) << 24; };
        const bool near = p[1] == 0x44;
        const uint32_t place = near ? p[3] : number(p + 3), text = number(p + (near ? 4 : 7));
        if (place >= 0x50 && place < 0x50 + 20 * Listed && place % 4 == 0 && text >= 0x4d0000 && text < 0x4e0000)
            all[(place - 0x50) / 20].lines[(place - 0x50) / 4 % 5] = sjis_to_utf8(exe.string_at(text));
        p += near ? 7 : 10;
    }
    return all;
}

class Information : public ForceScreen {
public:
    explicit Information(ForceUi& ui) : ForceScreen(ui), records_(ui.game().engine().net()->records), known_(read_known(ui.game().engine().game_dir())) {
        for (int i = 0; i < Listed && at_ < 0; ++i)
            if (records_[i].met) at_ = i;
    }

protected:
    void step() override {
        const int to = open_ ? Slide : 0;
        if (slide_ != to) { // fast at first
            const int left = std::abs(to - slide_);
            slide_ += (to > slide_ ? 1 : -1) * std::max(1, left / 6);
            if (slide_ == 0) card_ = -1;
        }
        shown_ += std::abs(top_ - shown_) < 4 ? top_ - shown_ : (top_ - shown_) / 4;
    }

    void draw_parts(DrawList& list, double alpha) override {
        ui_.row(list, 912);
        behind(list, alpha);
        const double k = slide_ / double(Slide), away = -Wide * 1.4 * k;
        if (k < 1) {
            tiles(list, Left, 0, Wide, 480, 0.6 * alpha, away);
            for (int i = 0; i < Listed; ++i) {
                const double y = Head + High * i - shown_;
                if (i == card_ || y + High <= Head || y >= 480 - Head) continue;
                draw_row(list, i, Left + away, y, Wide, alpha);
                if (records_[i].met && i == at_ && !open_) game_.fill(list, Left, y, Wide, Plate, argb(Bright, 0.22 * alpha));
            }
            for (const double y : {0.0, 480.0 - Head}) game_.fill(list, Left + away, y, Wide, Head, argb(Dark, 0.95 * alpha));
            if (top_ > 0) ui_.net_part(list, Menu, Left + away + 100, 8, 232, 16, 264, 32, alpha);
            if (top_ < most()) ui_.net_part(list, Menu, Left + away + 100, 456, 232, 40, 264, 56, alpha);
            const double knob_y = Head + (480 - 2 * Head - Knob) * top_ / most();
            game_.fill(list, BarX + 3 + away, Head, 10, 480 - 2 * Head, argb(Dark, 0.95 * alpha));
            game_.fill(list, BarX + 4 + away, knob_y, 8, Knob, argb(Bright, (drag_ ? 1 : 0.8) * alpha));
        }
        if (card_ >= 0) {
            const double from = Head + High * card_ - top_;
            draw_card(list, CardTop + (from - CardTop) * (1 - k), k, alpha);
        }
    }

    void moved(double, double y) override {
        if (drag_) return scroll_to(y);
        if (const int i = row_at(); i >= 0 && i != at_) at_ = i, ui_.sound(ForceUi::Over);
    }
    void released() override { drag_ = false; }
    bool pressed(double x, double y) override {
        if (open_) {
            if (!hot(CardLeft, CardTop, CardWide, CardHigh)) shut();
            return true;
        }
        if (slide_ > 0) return true;
        if (hot(BarX, Head, 16, 480 - 2 * Head)) {
            drag_ = true;
            scroll_to(y);
        } else if (x >= Left && x < Left + Wide && (y < Head || y >= 480 - Head)) {
            scroll(y < Head ? -High : High);
        } else if (const int i = row_at(); i >= 0) {
            at_ = i;
            choose();
        }
        return true;
    }
    void right_click() override {
        if (open_) shut();
        else go(ForceUi::Cancel, [&ui = ui_] { ui.close(); });
    }
    void wheel(double dy) override {
        if (!open_) scroll(dy > 0 ? -High : High);
    }
    bool key(const std::string& name) override {
        const bool enter = name == "Return" || name == "Enter" || name == "Space";
        if (name == "Escape" || (open_ && enter)) {
            right_click();
        } else if (name == "Up" || name == "Down") {
            const int by = name == "Up" ? -1 : 1;
            int i = at_ + by;
            while (i >= 0 && i < Listed && !records_[i].met) i += by;
            if (at_ < 0 || i < 0 || i >= Listed) return true;
            at_ = i;
            ui_.sound(ForceUi::Over);
            top_ = std::clamp(top_, std::max(0, High * (i + 1) - Seen), std::min(most(), High * i));
            if (open_) card_ = i, read_mind();
        } else if (enter) {
            choose();
        }
        return true;
    }

private:
    static constexpr int Left = 16, Wide = 232, High = 60, Plate = 56, Head = 32, Seen = 480 - 2 * Head, BarX = 250, Knob = 48, Slide = 48;
    static constexpr int CardLeft = 16, CardTop = 16, CardWide = 284, CardHigh = 448;
    static constexpr const char *Menu = "Bmp/Menu/Menu.grp", *Parts = "Bmp/BatParts/Parts.grp", *Letters = "Bmp/DebugEft.grp";
    static constexpr ForceUi::NetInk Text{0xffffff, 0xffffff, 0x804040}, Hidden{0xc0c0c0, 0xc0c0c0, 0x404040};
    static constexpr uint32_t Green = 0x80ff80, Red = 0xff6060, Blue = 0x6060ff;

    static int most() { return High * Listed - Seen; }
    int row_at() const {
        if (open_ || slide_ > 0 || !hot(Left, Head, Wide, Seen)) return -1;
        const int i = static_cast<int>(py_ - Head + top_) / High;
        return i >= 0 && i < Listed && records_[i].met ? i : -1;
    }
    void scroll(int by) { top_ = std::clamp(top_ + by, 0, most()); }
    void scroll_to(double y) { top_ = std::clamp(static_cast<int>((y - Head - Knob / 2.0) / (Seen - Knob) * most()), 0, most()); }
    void choose() {
        if (open_ || slide_ > 0 || at_ < 0 || !records_[at_].met) return;
        ui_.sound(ForceUi::Select);
        open_ = true;
        card_ = at_;
        read_mind();
    }
    void shut() {
        ui_.sound(ForceUi::Leave);
        open_ = false;
    }
    void read_mind() {
        mind_.reset();
        Engine& engine = game_.engine();
        const AssetRef ref = engine.net_file(std::string("Dat/Cpu/") + force::machine_info(card_).file + ".cpu");
        if (auto data = ref.valid() ? engine.read_file(ref.archive, ref.file) : std::nullopt) mind_ = force::MindFile::read(std::move(*data));
    }

    // The half-tone of the menu's window.
    void tiles(DrawList& list, int x, int y, int w, int h, double alpha, double dx = 0, double dy = 0) const {
        for (int at_y = 0; at_y < h; at_y += 40)
            for (int at_x = 0; at_x < w; at_x += 40)
                ui_.net_part(list, Menu, x + at_x + dx, y + at_y + dy, 186, 0, 186 + std::min(40, w - at_x), std::min(40, h - at_y), alpha);
    }
    void letters(DrawList& list, double x, double y, const std::string& text, double alpha) const { // 0x40dda0
        for (const char c : text) {
            if (c > ' ' && c < 0x70) ui_.net_part(list, Letters, x, y, (c - 33) * 8, 0, (c - 33) * 8 + 8, 8, alpha);
            x += 7;
        }
    }

    // "UNKNOWN": the program still takes it from where a name was put later (252, 168).
    void unknown(DrawList& list, double x, double y, double alpha) const { ui_.net_part(list, Parts, x, y, 252, 328, 336, 336, alpha); }

    void draw_row(DrawList& list, int i, double x, double y, int wide, double alpha) const { // 0x42a640, 0x42a3c0
        const auto& r = records_[i];
        if (!r.met) {
            game_.fill(list, x, y, wide, Plate, argb(0, 0.35 * alpha));
            unknown(list, x + 92, y + 24, alpha);
            return;
        }
        const Known& k = known_[i];
        if (k.pilot >= 0) {
            const double left = x + wide - 184;
            if (r.pilot) ui_.net_part(list, "Bmp/BatParts/PilotPnl.grp", left + 136, y + 4, k.pilot % 6 * 48, k.pilot / 6 * 48, k.pilot % 6 * 48 + 48, k.pilot / 6 * 48 + 48, alpha);
            else ui_.net_part(list, Menu, left + 136, y + 4, 48, 144, 96, 192, alpha);
            ui_.net_part(list, Menu, left, y, 0, 56, 184, 112, alpha);
        }
        ui_.net_part(list, "Bmp/BatParts/MekaPnl.grp", x, y + 4, i % 10 * 48, i / 10 * 48, i % 10 * 48 + 48, i / 10 * 48 + 48, alpha);
        ui_.net_part(list, Menu, x, y, 0, 0, 184, 56, alpha);
        if (r.known) ui_.net_part(list, Parts, x + 54, y + 3, i / 24 * 84, 144 + i % 24 * 8, i / 24 * 84 + 84, 152 + i % 24 * 8, alpha);
        else unknown(list, x + 54, y + 3, alpha);
        ui_.net_text(list, x + 54, y + 16, r.known ? k.name : "- UNKNOWN -", ForceUi::Thin, r.known ? ForceUi::NetInk{0, 0x532a00, 0xc0c0c0} : ForceUi::NetInk{0, 0xa05420, 0xb4b4b4}, alpha);
    }

    void draw_card(DrawList& list, double y, double open, double alpha) const {
        const auto& r = records_[card_];
        const Known& k = known_[card_];
        const double x = CardLeft, down = Plate + (CardHigh - Plate) * open;
        const int wide = static_cast<int>(Wide + (CardWide - Wide) * open);
        tiles(list, CardLeft, 0, wide, static_cast<int>(down), 0.8 * alpha, 0, y);
        draw_row(list, card_, x, y, wide, alpha);
        const double a = alpha * std::clamp(open * 3 - 2, 0.0, 1.0);
        if (a <= 0) return;
        const auto line = [&](double from, double to, double at, uint32_t rgb) { game_.fill(list, x + from, y + at, to - from, 1, argb(rgb, a)); };
        const auto say = [&](double at, const std::string& label, const std::string& what) {
            ui_.net_text(list, x + 80, y + at, label + "　：　" + what, ForceUi::Thin, Text, a);
            line(64, 280, at + 13, Green);
        };
        static constexpr const char *kinds[] = {"シュミクラム", "ウィルス", "不明"}, *ranges[] = {"近距離", "遠距離", "ｵｰﾙﾗｳﾝﾄﾞ"};
        say(56, "　　　　分類", kinds[std::min(k.kind, 2)]);
        if (k.range >= 1 && k.range <= 3) say(80, "　得意間合い", ranges[k.range - 1]);
        say(104, "戦闘した回数", std::to_string(r.fights));

        char text[40];
        const auto number = [&](int from, int lv) { return mind_ ? mind_->head.s16(from) + mind_->head.s16(from + 2) * lv : 0; };
        line(0, 288 - 4, 128, Red);
        letters(list, x + 24, y + 140, "HP", a);
        if (mind_ && r.fights >= k.fights * 2) {
            for (int lv = 0; lv < 5; ++lv) {
                std::snprintf(text, sizeof text, "LV.%d", lv + 1);
                const double at = y + 140 + 12 * lv;
                letters(list, x + 56, at, text, a);
                const int bars = std::clamp(number(0, lv), 0, 7);
                for (int b = 0; b <= bars; ++b) {
                    const double left = x + 96 + 3 * b;
                    const bool half = k.small == 1 && b == bars;
                    ui_.net_part(list, Parts, left, at, 200, 7 * b + 7, half ? 265 : 330, 7 * b + 14, a);
                    if (half) ui_.net_part(list, Parts, left + 65, at, 200, 7 * b + 7, 201, 7 * b + 14, a);
                }
            }
        } else {
            letters(list, x + 112, y + 164, "UNKNOWN", a);
        }
        line(0, 288 - 4, 204, Red);
        letters(list, x + 4, y + 220, "ARMOR", a);
        const bool armour = mind_ && r.fights >= k.fights * 3, defence = mind_ && r.fights >= k.fights * 4;
        if (!armour) letters(list, x + 56, y + 244, "UNKNOWN", a);
        letters(list, x + 136, y + 220, "DEF", a);
        if (!defence) letters(list, x + 172, y + 244, "UNKNOWN", a);
        for (int lv = 0; lv < 5; ++lv) {
            std::snprintf(text, sizeof text, "LV%d  %4d", lv + 1, number(4, lv));
            if (armour) letters(list, x + 56, y + 220 + 12 * lv, text, a);
            std::snprintf(text, sizeof text, "LV%d  DAM -%3d%%", lv + 1, number(8, lv));
            if (defence) letters(list, x + 172, y + 220 + 12 * lv, text, a);
        }
        line(0, 288 - 4, 284, Red);
        ui_.net_part(list, Menu, x + 8, y + 300, 184, 48, 228, 56, a);
        if (r.fights >= k.fights && r.known) {
            for (int i = 0; i < 5 && !k.lines[i].empty(); ++i) {
                ui_.net_text(list, x + 4, y + 313 + 16 * i, k.lines[i], ForceUi::Thin, Text, a);
                line(4, 280, 326 + 16 * i, Red);
            }
        } else {
            ui_.net_text(list, x + 4, y + 313, "？？？…", ForceUi::Thin, Hidden, a);
            line(4, 280, 326, Blue);
        }
    }

    const std::array<Fight::Met, force::Machines>& records_;
    const std::vector<Known> known_;
    std::optional<force::MindFile> mind_;
    int at_ = -1, card_ = -1; // under the pointer; the one that is open
    bool open_ = false, drag_ = false;
    int top_ = 0, shown_ = 0, slide_ = 0; // pixels
};

} // namespace

std::unique_ptr<GameScreen> make_force_information(ForceUi& ui) { return std::make_unique<Information>(ui); }

} // namespace nexas
