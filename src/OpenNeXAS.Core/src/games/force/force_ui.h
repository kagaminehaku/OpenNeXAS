// BALDR FORCE EXE's windows (force.h). Internal to the core.
#pragma once

#include "force.h"
#include "ui/own_ui.h"
#include "ui/ui_shared.h"

namespace nexas {

class ForceUi : public OwnUi {
public:
    explicit ForceUi(Game& game) : game_(game) {}

    void step() override;
    void draw_objects(DrawList& list) const override;
    void draw(DrawList& list) override;
    void draw_question(DrawList& list) const override;
    bool pointer(int type, double x, double y, int button) override;
    bool question_pointer(int type, double x, double y, int button) override;
    bool wheel(double dy) override;
    bool key(const std::string& name) override;
    void reset() override;
    void ask(const std::string& question, std::function<void()> yes, std::function<void()> no = nullptr) override;
    bool asking() const override { return static_cast<bool>(question_); }
    bool has_page() const override { return db_open_; }
    void schedule_typing(const MessageText& message, std::vector<int>& times) const override;
    std::unique_ptr<GameScreen> title() override;
    std::unique_ptr<GameScreen> saves(bool save) override;
    std::unique_ptr<GameScreen> settings() override;
    std::unique_ptr<GameScreen> extras(int mode) override;
    bool title_from_script() override { return true; }
    bool open(int id) override;

    // Run at the start of the next frame, when no screen is in the middle of something.
    void later(std::function<void()> f) { later_ = std::move(f); }
    void show(std::unique_ptr<GameScreen> screen);
    void close() { game_.close_screen(); }
    // Its own sounds: what they are for.
    static constexpr const char *Over = "System01.wav", *Select = "System02.wav", *Leave = "System04.wav", *Cancel = "System05.wav";
    void sound(const char* file) const;

    int option(int which) const;
    void set_option(int which, int value) { game_.settings().options[which] = value; }

    enum Font { Small, Normal, Large, Huge }; // g0612, g0816, g1224, g1632
    static int cell(int font) { return font == Small ? 7 : font == Normal ? 9 : font == Large ? 13 : 17; } // of one byte
    static int height(int font) { return font == Small ? 13 : font == Normal ? 17 : font == Large ? 25 : 33; }
    void text(DrawList& list, double x, double y, const std::string& text, uint32_t rgb = 0xf0f0f0, double alpha = 1, int font = Normal) const;
    static int width(const std::string& text, int font = Normal);
    void picture(DrawList& list, const std::string& file, double x, double y, double alpha = 1, bool keyed = false) const;
    void row(DrawList& list, int visual, double alpha = 1) const; // of VisualInfo.dat
    // The n-th frame of an animation, black clear; blit 0x100 adds it.
    void frame(DrawList& list, const std::string& file, int anim, int n, double x, double y, double alpha = 1, int32_t blit = 0) const;
    // A part of a picture of the fights ("Bmp/BatParts/Parts.grp"), its last colour clear.
    void net_part(DrawList& list, const std::string& picture, double x, double y, int left, int top, int right, int bottom, double alpha = 1) const;
    enum NetFont { Tiny, Thin }; // Fnt10x10, Fnt12x12: 5 and 6 px a byte
    struct NetInk { uint32_t top = 0xffffff, bottom = 0xe0e0e0, edge = 0; };
    void net_text(DrawList& list, double x, double y, const std::string& text, NetFont font, const NetInk& ink, double alpha = 1) const;
    static int net_width(const std::string& text, NetFont font);
    void net_sounds() const; // what a fight on a screen of its own has to be heard of
    void practise(force::Fight* fight) { game_.practice_ = fight; } // it gets the keys; null: no more
    Game& game() const { return game_; }
    bool replaying() const { return game_.engine().vm().read_sys_var(force::Replaying) != 0; }
    uint32_t colour(int speaker) const { return static_cast<uint32_t>(option(force::FirstColour + force::colour_of(speaker))); }
    void to_title();
    void detail(DrawList& list, const std::string& text, double alpha = 1) const; // the box a thing is described in

    struct Row { size_t from; std::u32string text; };
    // The rows of a text `width` px wide.
    static std::vector<Row> rows(const std::u32string& text, int width, const std::vector<CharSize>& sizes = {});

private:
    struct Shown { // a box as it opens and closes
        SceneState::TextWindow window;
        int open = 0; // of 36
        bool closing = false;
        int name = 0;
    };
    struct Question {
        std::string text;
        std::function<void()> yes, no;
        int alpha = 0, hover = -1;
        bool closing = false, answer = false;
    };
    struct Item { int icon; const char* help; };

    bool in_story() const;
    bool preparing() const; // the menu before a fight or after a lost one is open
    void dive();
    bool missing(int icon) const;
    void again(bool dives); // the lost fight, from the menu before it or from its start
    void draw_lost(DrawList& list) const;
    double menu_top() const;
    void draw_window(DrawList& list, int number, const Shown& shown) const;
    void draw_text(DrawList& list, const Shown& shown, const MessageText& message, int letters, double alpha) const;
    void draw_choice(DrawList& list) const;
    void draw_menu(DrawList& list) const;
    void draw_show(DrawList& list) const;
    void draw_credits(DrawList& list) const;
    // The database: its rows are read once.
    struct Record { int face = -1; std::string name, pages[4]; };
    const Record* record(int row) const;
    void step_database();
    void draw_database(DrawList& list) const;
    bool database_pointer(int type, double x, double y, int button);
    int database_rows() const;
    void next_page(int page);
    std::vector<Item> menu_items() const;
    int menu_at(double x, double y) const;
    void press(int icon);
    int choice_at(double x, double y) const;
    void pick(int line);
    void answer(bool yes);

    Game& game_;
    std::map<int, Shown> windows_;
    std::unique_ptr<Question> question_;
    std::function<void()> later_;
    int ticks_ = 0;            // 60 a second
    int choice_ = 0, line_ = -1;
    int line_glow_[8] = {};
    bool menu_ = false, prepares_ = false, lost_ = false;
    int lost_ticks_ = 0;
    int menu_open_ = 0, item_ = -1;
    int item_glow_[12] = {};
    int face_ = 0;             // how far the face shows, of 256
    std::string face_file_;
    int show_serial_ = -1, show_ticks_ = 0;
    std::map<int, std::pair<int, int>> pictures_; // the title's letters of the staff roll: serial, value
    double x_ = 0, y_ = 0;
    enum DatabaseState { Shown_, Choosing, Opening, Reading };
    int db_state_ = Shown_, db_ticks_ = 0, db_serial_ = -1, db_since_ = 0, db_hover_ = -1, db_top_ = 0;
    int db_shown_ = -1; // chosen * 4 + page
    bool db_open_ = false, db_drag_ = false;
    mutable std::vector<Record> records_;
};

std::unique_ptr<GameScreen> make_force_title(ForceUi& ui);
std::unique_ptr<GameScreen> make_force_saves(ForceUi& ui, bool save, std::function<void()> back);
std::unique_ptr<GameScreen> make_force_settings(ForceUi& ui, std::function<void()> back);
std::unique_ptr<GameScreen> make_force_backlog(ForceUi& ui);
std::unique_ptr<GameScreen> make_force_equipment(ForceUi& ui);
std::unique_ptr<GameScreen> make_force_practice(ForceUi& ui);
std::unique_ptr<GameScreen> make_force_information(ForceUi& ui);
std::unique_ptr<GameScreen> make_force_extras(ForceUi& ui, int mode);

} // namespace nexas
