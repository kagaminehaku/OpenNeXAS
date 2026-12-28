// Platinum's windows. Internal to the core.
#pragma once

#include "ui/ui_shared.h"
#include "platinum.h"
#include "ui/own_ui.h"

namespace nexas {

class PlatinumUi : public OwnUi {
public:
    explicit PlatinumUi(Game& game) : game_(game) {}

    void step() override;
    void draw_objects(DrawList& list) const override; // the scripts' objects and the snow
    void draw(DrawList& list) override;
    void draw_question(DrawList& list) const override;
    bool pointer(int type, double x, double y, int button) override;
    bool question_pointer(int type, double x, double y, int button) override;
    bool wheel(double dy) override;
    bool key(const std::string& name) override;
    void reset() override;
    std::unique_ptr<GameScreen> title() override;
    std::unique_ptr<GameScreen> saves(bool save) override;
    std::unique_ptr<GameScreen> settings() override;
    std::unique_ptr<GameScreen> extras(int mode) override;

    void ask(const std::string& question, std::function<void()> yes, std::function<void()> no = nullptr) override;
    bool asking() const override { return static_cast<bool>(question_); }
    // Run at the start of the next frame, when no screen is in the middle of something.
    void later(std::function<void()> f) { later_ = std::move(f); }
    void show(std::unique_ptr<GameScreen> screen);
    void sound(const char* file) const;
    void schedule_typing(const MessageText& message, std::vector<int>& times) const override;

    int option(int which) const;
    void set_option(int which, int value);
    static constexpr const char* MenuFont = "g1024.fnt";
    static constexpr int MenuCell = 10; // a letter of one byte in it
    void text(DrawList& list, double x, double y, const std::string& text, uint32_t rgb, double alpha = 1) const;
    void window(DrawList& list, double x, double y, int w, int h, double alpha = 1, int shape = 0, int frame = -1) const;
    void picture(DrawList& list, const std::string& file, double x, double y, double alpha = 1, bool keyed = false) const; // at its top left; keyed: its black is clear
    // A frame of an .ani with black clear; glow: 0..1 whiter.
    void frame(DrawList& list, const std::string& file, int frame, double x, double y, double alpha = 1, double glow = 0) const;
    // The rows of a message, each with the number of characters it starts at.
    struct Row { size_t from; std::u32string text; };
    std::vector<Row> rows(const std::u32string& text) const;
    void message(DrawList& list, const std::string& text, uint32_t rgb, int shown, double alpha) const;
    Game& game() const { return game_; }
    bool in_title() const { return !game_.waiting_ || *game_.waiting_ == WaitKind::SystemMenu; }

private:
    struct Object {
        SceneState::ParfaitEffect fx;
        int state = 0, value = 0, x = 0, y = 0, speed = 0, ticks = 0; // 0 comes, 1 is there, 2 goes
    };
    struct Flake { int x, y, speed, frame, value; };
    struct Question {
        std::string text;
        std::function<void()> yes, no;
        int alpha = 0, hover = -1;
        bool closing = false, answer = false;
    };

    int dice(int n);
    std::string font_file() const;
    void glyphs(DrawList& list, const std::string& font, double x, double y, const std::u32string& text, size_t shown, uint32_t rgb,
                double alpha) const;
    bool in_story() const;
    void answer(bool yes);
    void press(int button);
    void read_back(int d);
    void pick(int line);
    double choice_left() const;

    Game& game_;
    std::map<int, Object> objects_;
    std::vector<Flake> flakes_;
    int snow_ticks_ = 0;
    uint32_t seed_ = 1;
    int window_ = 0, name_ = 0, date_ = 0, choice_ = 0; // how far each is open, of 256
    std::string shown_name_;
    uint32_t name_colour_ = 0xffffff;
    int message_ = -1;
    int read_back_ = 0; // lines back from the one that shows
    int button_glow_[5] = {}, button_ = -1;
    int line_glow_[2] = {}, line_ = -1;
    std::unique_ptr<Question> question_;
    std::function<void()> later_;
};

std::unique_ptr<GameScreen> make_platinum_title(PlatinumUi& ui);
std::unique_ptr<GameScreen> make_platinum_menu(PlatinumUi& ui);
std::unique_ptr<GameScreen> make_platinum_saves(PlatinumUi& ui, bool save, std::function<void()> back);
std::unique_ptr<GameScreen> make_platinum_settings(PlatinumUi& ui, std::function<void()> back);
std::unique_ptr<GameScreen> make_platinum_names(PlatinumUi& ui, std::function<void()> done, std::function<void()> back);
std::unique_ptr<GameScreen> make_platinum_extras(PlatinumUi& ui, int mode); // 0 pictures, 1 scenes, 2 music

} // namespace nexas
