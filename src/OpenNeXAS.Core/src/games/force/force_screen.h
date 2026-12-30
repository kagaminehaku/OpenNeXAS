// What BALDR FORCE's screens share. Internal to the core.
#pragma once

#include "games/force/force_ui.h"

#include <algorithm>
#include <cmath>

namespace nexas {
namespace {

constexpr uint32_t White = 0xf0f0f0, Dim = 0x709080, Bright = 0x85b338, Dark = 0x103020, Yellow = 0xf0f000;
constexpr double ExitX = 589, ExitY = 4;

uint32_t argb(uint32_t rgb, double alpha) { return static_cast<uint32_t>(std::clamp(alpha, 0.0, 1.0) * 255) << 24 | (rgb & 0xffffff); }

class ForceScreen : public HitScreen {
public:
    explicit ForceScreen(ForceUi& ui) : HitScreen(ui.game()), ui_(ui) {}

    void draw(DrawList& list) final {
        const int64_t frame = game_.now() * 60 / 1000;
        if (frame_ < 0) frame_ = frame;
        for (; frame_ < frame; ++frame_) {
            shade_ = std::min(256, shade_ + 16);
            ++ticks_;
            step();
        }
        hits_.clear();
        draw_parts(list, shade_ / 256.0);
        int over = -1;
        for (size_t i = 0; i < hits_.size(); ++i)
            if (inside(hits_[i], px_, py_)) over = static_cast<int>(i);
        if (over != over_ && over >= 0 && ticks_ > 1) ui_.sound(ForceUi::Over);
        over_ = over;
    }
    bool key(const std::string& name) override {
        if (name == "Escape") right_click();
        return true;
    }

protected:
    virtual void step() {}
    virtual void draw_parts(DrawList& list, double alpha) = 0;
    void go(const char* sound, std::function<void()> f) {
        ui_.sound(sound);
        ui_.later(std::move(f));
    }
    // The picture behind is the story's, darkened, or the title's.
    void behind(DrawList& list, double alpha) { game_.fill(list, 0, 0, 640, 480, argb(0x103010, 0.75 * alpha)); }
    void head(DrawList& list, int n, double alpha) { // MenuTitle.ani: SAVE, LOAD, BACKLOG, CONFIG
        ui_.frame(list, "MenuTitle.ani", 0, n, 0, -33 * (1 - alpha), alpha);
        exit(list, "MenuTitle.ani", 1, 0, ExitX, ExitY, 36, 22, alpha);
    }
    void exit(DrawList& list, const char* file, int anim, int n, double x, double y, double w, double h, double alpha) {
        button(list, file, anim, n, x, y, w, h, alpha, [this] { right_click(); });
    }
    void button(DrawList& list, const char* file, int anim, int n, double x, double y, double w, double h, double alpha,
                std::function<void()> click) {
        ui_.frame(list, file, anim, n, x, y, alpha);
        if (hot(x, y, w, h)) ui_.frame(list, file, anim, n, x, y, 0.5 * alpha, 0x100);
        hits_.push_back({x, y, w, h, std::move(click), ""});
    }

    ForceUi& ui_;
    int shade_ = 0, over_ = -1;
    int64_t ticks_ = 0, frame_ = -1;
};

} // namespace
} // namespace nexas
