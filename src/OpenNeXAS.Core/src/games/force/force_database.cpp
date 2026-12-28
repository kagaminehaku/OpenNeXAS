// BALDR FORCE's terminal of the army's database (0x470a60): a list at the right, and the pages of the one that is chosen.
// DATA: DatabaseInfo.dat, rows of 4116 bytes: the face (DatabaseFace.ani, -1 none), the name (16 bytes), four pages of 1024.
#include "games/force/force_ui.h"

#include <algorithm>
#include <cmath>

namespace nexas {
namespace {

constexpr int WayOut = 100, ListX = 504, ListY = 72, ListStep = 24, PageX = 160, PageY = 72, PageRows = 24, RowStep = 16, PageWidth = 245;
constexpr uint32_t Bright = 0x85b338, Pale = 0xb3d37d;

uint32_t argb(uint32_t rgb, double alpha) { return static_cast<uint32_t>(std::clamp(alpha, 0.0, 1.0) * 255) << 24 | (rgb & 0xffffff); }

// The pieces of its frame: place, animation and frame of Database.ani, and when it comes.
constexpr int Pieces[][5] = {
    {0, 0, 0, 0, 0}, {49, 0, 0, 1, 0}, {325, 0, 0, 2, 0}, {371, 42, 0, 3, 0}, {635, 53, 0, 4, 0}, {0, 470, 0, 5, 0}, {0, 48, 0, 6, 0},
    {47, 9, 6, 0, 1}, {336, 0, 6, 1, 2}, {8, 44, 1, 0, 3}, {112, 63, 1, 1, 3}, {447, 70, 1, 2, 3}, {447, 314, 1, 3, 3}, {478, 347, 1, 4, 3},
    {144, 455, 1, 5, 3}, {144, 211, 1, 6, 3}, {118, 178, 1, 7, 3}, {112, 70, 1, 8, 3}, {56, 166, 1, 9, 3}, {8, 166, 1, 10, 3}, {8, 65, 1, 11, 3},
    {8, 175, 2, 0, 4}, {51, 175, 2, 1, 4}, {68, 190, 2, 2, 4}, {115, 190, 2, 3, 4}, {135, 215, 2, 4, 4}, {8, 457, 2, 5, 4}, {8, 180, 2, 6, 4},
    {456, 63, 3, 0, 5}, {625, 71, 3, 1, 5}, {487, 455, 3, 2, 5}, {487, 341, 3, 3, 5}, {473, 291, 3, 4, 5}, {489, 206, 3, 5, 5}, {456, 70, 3, 6, 5},
    {456, 178, 3, 7, 5}, {456, 233, 3, 8, 5}, {16, 60, 4, 0, 7}, {16, 183, 4, 1, 8}, {122, 72, 4, 2, 9}, {153, 206, 4, 3, 9}, {438, 72, 4, 4, 10},
    {438, 319, 4, 5, 10}, {465, 72, 4, 6, 11}, {496, 206, 4, 7, 11}, {181, 11, 5, 0, 13},
};

} // namespace

const ForceUi::Record* ForceUi::record(int row) const {
    if (records_.empty()) {
        const auto table = game_.engine().read_any("DatabaseInfo.dat");
        constexpr size_t Size = 4116;
        for (size_t at = 0; table && at + Size <= table->size(); at += Size) {
            const uint8_t* p = table->data() + at;
            auto cell = [&](size_t from, size_t size) {
                std::string s;
                for (size_t i = from; i < from + size && p[i]; ++i) s += static_cast<char>(p[i]);
                s = sjis_to_utf8(s);
                for (size_t i; (i = s.find("@n")) != std::string::npos;) s.replace(i, 2, "\n");
                return s;
            };
            Record r;
            r.face = static_cast<int32_t>(p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24);
            r.name = cell(4, 16);
            for (size_t i = 0; i < 4; ++i) r.pages[i] = cell(20 + 1024 * i, 1024);
            records_.push_back(std::move(r));
        }
    }
    return row >= 0 && row < static_cast<int>(records_.size()) ? &records_[row] : nullptr;
}

int ForceUi::database_rows() const {
    const auto& db = game_.engine().scene().database;
    const Record* r = record(db.chosen);
    return r && db.page >= 0 && db.page < 4 ? static_cast<int>(rows(utf8_to_utf32(r->pages[db.page]), PageWidth, std::vector<CharSize>(1024, {14, 13})).size()) : 0;
}

void ForceUi::step_database() {
    auto& db = game_.engine().scene().database;
    if (!db.open) {
        db_open_ = false, db_state_ = Shown_;
        return;
    }
    if (!db_open_) db_open_ = true, db_ticks_ = game_.fast() ? 240 : 0, db_shown_ = -1, db_serial_ = db.serial;
    ++db_ticks_, ++db_since_;
    if (const Record* r = record(db.chosen)) // opened by the script: its first page with anything
        while (db.page >= 0 && db.page < 3 && r->pages[db.page].empty()) ++db.page;
    if (db.serial != db_serial_) {
        db_serial_ = db.serial, db_since_ = 0;
        if (db.prompt > 1 || db.picture >= 0) sound(db.prompt == 3 || db.picture == 3 ? "Database03.wav" : "Database02.wav");
    }
    if (const int now = db.chosen * 4 + db.page; now != db_shown_) db_shown_ = now, db_top_ = 0;
    if (db_state_ == Opening && db_since_ > 64) db_state_ = Reading, db_since_ = 0;
}

// The next page of the one chosen that has anything and may be read; there is none: the script goes on.
void ForceUi::next_page(int page) {
    auto& db = game_.engine().scene().database;
    const Record* r = record(db.chosen);
    while (r && page < 4 && r->pages[page].empty()) ++page;
    if (!r || page >= std::min(4, std::max(1, db.level))) {
        db_state_ = Shown_;
        game_.continue_vm(0);
        return;
    }
    db.page = page;
    db_state_ = Opening, db_since_ = 0;
    sound("Database01.wav");
}

bool ForceUi::database_pointer(int type, double x, double y, int button) {
    auto& db = game_.engine().scene().database;
    const int lines = database_rows(), most = std::max(0, lines - PageRows);
    if (type == 2) db_drag_ = false;
    if (db_drag_ && type == 0) db_top_ = std::clamp(static_cast<int>((y - 68) * lines / 388 - PageRows / 2), 0, most);
    if (type == 0 && db_state_ == Choosing) {
        const int n = static_cast<int>(db.entries.size()), at = static_cast<int>(std::floor((y - ListY) / ListStep));
        const int over = x >= ListX && x < ListX + 118 && at >= 0 && at < n && y < ListY + at * ListStep + 20 ? at : -1;
        if (over != db_hover_ && over >= 0) sound(Over);
        db_hover_ = over;
    }
    if (type != 1 || button != 0) return true;
    if (most > 0 && x >= 428 && x < 440 && y >= 68 && y < 456 && db_state_ != Opening) {
        db_drag_ = true;
        return database_pointer(0, x, y, 0);
    }
    if (db_state_ == Choosing) {
        database_pointer(0, x, y, 0);
        if (db_hover_ < 0) return true;
        sound(Select);
        db.chosen = db.entries[db_hover_];
        db.page = -1;
        if (db.chosen == WayOut || !record(db.chosen)) {
            db_state_ = Shown_;
            game_.continue_vm(0);
        } else {
            next_page(0);
        }
    } else if (db_state_ == Opening) {
        db_state_ = Reading, db_since_ = 0;
    } else if (db_top_ < most) {
        db_top_ = std::min(most, db_top_ + PageRows - 1);
    } else {
        sound(Select);
        next_page(db.page + 1);
    }
    return true;
}

void ForceUi::draw_database(DrawList& list) const {
    const auto& db = game_.engine().scene().database;
    if (!db.open) return;
    const char* const file = "Database.ani";
    game_.fill(list, 0, 0, 640, 480, argb(0, std::min(0.5, db_ticks_ / 32.0)));
    for (const auto& p : Pieces) {
        const double come = std::clamp((db_ticks_ - 4 * p[4]) / 12.0, 0.0, 1.0);
        frame(list, file, p[2], p[3], p[0], p[1], come);
    }
    for (int i = 0; i < 31 && db_ticks_ > 40; ++i) frame(list, file, 12, (i + db_ticks_ / 8) % 37, 16, 212 + 8 * i, 0.8); // what it runs
    if (db.level > 0) {
        frame(list, file, 10, 0, 526, 24, 1);
        frame(list, file, 10, std::min(db.level, 4), 616, 24, 1);
    }
    for (size_t i = 0; i < db.entries.size() && i < 16; ++i) { // the list
        const double y = ListY + ListStep * static_cast<double>(i);
        const bool over = db_state_ == Choosing && static_cast<int>(i) == db_hover_;
        const uint32_t rgb = over || (db_state_ != Choosing && db.entries[i] == db.chosen) ? 0xd8ff70 : Bright;
        const Record* r = record(db.entries[i]);
        const std::string name = db.entries[i] == WayOut ? "終了" : r ? r->name : std::string();
        game_.fill(list, ListX, y, 4, 20, argb(rgb, 1));
        game_.fill(list, ListX + 6, y, 106, 20, argb(rgb, 1));
        game_.fill(list, ListX + 114, y, 4, 20, argb(rgb, 1));
        const double w = platinum_text_bytes(name) * cell(Small);
        if (!name.empty())
            game_.draw_texture(list, {"@platinum", "text|g0612.fnt|000000|0|0|" + name}, ListX + (118 - w) / 2, y + 4, w, height(Small), 1);
    }
    if (const Record* r = record(db.chosen); r && db.page >= 0 && db.page < 4) {
        static constexpr int people[4] = {3, 6, 5, 7}; // the tenth is a list of them
        const int face = db.chosen == 10 ? people[db.page] : r->face;
        if (face >= 0) frame(list, "DatabaseFace.ani", 0, face, 62, 111);
        if (db_state_ == Opening) { // [LEVEL n ACCESS OK]
            const double a = db_since_ / 16 % 2 ? 0.5 : 1;
            for (const auto& [at, x] : {std::pair(0, 0), std::pair(2, 16), std::pair(3 + db.page, 72), std::pair(7, 90), std::pair(1, 172)})
                frame(list, file, 8, at, 194 + x, 258, a);
            game_.fill(list, 168, 254, 233, 1, argb(Bright, a));
            game_.fill(list, 168, 270, 233, 1, argb(Bright, a));
        } else if (r->pages[db.page] == "　") {
            frame(list, file, 11, 2, 284, 262);
        } else {
            const auto lines = rows(utf8_to_utf32(r->pages[db.page]), PageWidth, std::vector<CharSize>(1024, {14, 13}));
            const int typed = db_state_ == Reading ? db_since_ : 1 << 20; // a row at a time
            for (int i = 0; i < PageRows && db_top_ + i < static_cast<int>(lines.size()) && i < typed; ++i)
                text(list, PageX, PageY + RowStep * i, utf32_to_utf8(lines[db_top_ + i].text), Pale, 1, Small);
            if (const double n = static_cast<double>(lines.size()); n > PageRows) {
                game_.fill(list, 433, 68, 2, 388, argb(Bright, 0.4));
                game_.fill(list, 430, 68 + 388 * db_top_ / n, 8, 388 * PageRows / n, argb(Bright, 1));
            }
        }
    }
    if (db.prompt > 0 && (db.prompt == 1 || db_since_ < 176)) { // the key
        game_.fill(list, 218, 252, 132, 20, argb(0, 0.8));
        game_.fill(list, 218, 252, 132, 1, argb(Bright, 1));
        game_.fill(list, 218, 271, 132, 1, argb(Bright, 1));
        const int stars = db.prompt == 1 ? 0 : std::min(6, db_since_ / 8);
        if (stars < 6 || db_since_ < 80) {
            for (int i = 0; i < stars; ++i) frame(list, file, 9, 0, 230 + 16 * i, 262);
            if (ticks_ / 16 % 2 && stars < 6) game_.fill(list, 222 + 16 * stars, 266, 14, 4, argb(Bright, 1));
        } else {
            frame(list, file, 11, db.prompt == 2 ? 0 : 1, 284, 262);
        }
    }
    if (db.picture >= 0) {
        frame(list, file, 13, 0, 320, 160);
        const double come = std::min(1.0, db_since_ / 16.0);
        frame(list, file, 14, db.picture, 320 + 32 * (1 - come), 160, come);
        if (come < 1) frame(list, file, 14, db.picture, 320 - 32 * (1 - come), 160, come * 0.5);
    }
}

} // namespace nexas
