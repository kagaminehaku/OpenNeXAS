// The windows of a game that has its own, in place of the ones the later engines share. Internal to the core.
#pragma once

#include "draw.h"
#include "scene.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace nexas {

class GameScreen;

class OwnUi {
public:
    virtual ~OwnUi() = default;

    virtual void step() = 0; // a frame, 60 a second
    virtual void draw_objects(DrawList& list) const = 0;  // what the scripts put over the picture
    virtual void draw(DrawList& list) = 0;                // the windows of the story
    virtual void draw_question(DrawList& list) const = 0; // over everything
    // True: they had it.
    virtual bool pointer(int type, double x, double y, int button) = 0;
    virtual bool question_pointer(int type, double x, double y, int button) = 0;
    virtual bool wheel(double dy) = 0;
    virtual bool key(const std::string& name) = 0;
    virtual void reset() = 0;
    virtual void ask(const std::string& question, std::function<void()> yes, std::function<void()> no = nullptr) = 0;
    virtual bool asking() const = 0;
    virtual bool has_page() const { return false; } // over the story, with a bar to drag
    virtual void schedule_typing(const MessageText& message, std::vector<int>& times) const = 0;

    virtual std::unique_ptr<GameScreen> title() = 0;
    virtual std::unique_ptr<GameScreen> saves(bool save) = 0; // these three close themselves
    virtual std::unique_ptr<GameScreen> settings() = 0;
    virtual std::unique_ptr<GameScreen> extras(int mode) = 0; // 0 pictures, 1 scenes, 2 music
    // The title belongs to a script: it runs again. The place in the script a wait (WaitKind::SystemMenu) opens.
    virtual bool title_from_script() { return false; }
    virtual bool open(int) { return false; }
};

} // namespace nexas
