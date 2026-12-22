#include "game/game_internal.h"

namespace nexas {

// --- Backlog ---

// As the exe builds it (0x4663b7; entries 0x4653d0): the newest entry's bottom is the screen's
// bottom (column 12) and each older entry sits right above the one after it (its top, 0x466564).
// An entry is the text's height + 22 tall (0x4657ca: from the first row's top to the last row's
// cell bottom) with the text centred in it, i.e. 11 below the entry's top. The text is
// "【name】@n" + the message (0x4456a4, columns 36 / 37; the message alone without a name) at
// the entry + column 179.
//
// The interface's fades run at [0x632ac8], 16 (0x4080c6), out of 32: the system-screen backdrop
// over 32 - that frames (0x45ec40), an entry and its pointer box over half of it (0x465524 /
// 0x46557d), at least 1 frame each.


std::unique_ptr<GameScreen> make_classic_backlog(Game& game); // game_ui_aozora.cpp

void Game::open_backlog() {
    if (!profile().is_majikoi_family()) { // CBackLogManager: its own screen (Aozora, Parfait)
        if (screen_ || engine_.scene().history.empty()) return;
        screen_ = make_classic_backlog(*this);
        return;
    }
    if (backlog_open_) {
        close_backlog();
        return;
    }
    const auto& history = engine_.scene().history;
    if (history.empty()) return;
    backlog_.clear();
    const GameProfile::Layout& l = layout();
    TextStyle style = backlog_style(l);
    double total = 0;
    for (size_t i = 0; i < history.size(); ++i) {
        const auto& h = history[i];
        std::string prefix = h.speaker.empty() ? std::string() : l.name_open + h.speaker + l.name_close + "\n";
        std::string text = prefix + h.text;
        std::vector<CharSize> sizes;
        if (!h.sizes.empty()) {
            sizes.assign(utf8_to_utf32(prefix).size(), CharSize{});
            sizes.insert(sizes.end(), h.sizes.begin(), h.sizes.end());
        }
        // The last row's bottom less one default row: (rows - 1) row pitches for plain text.
        double bottom = 0;
        for (const auto& run : layout_text(utf8_to_utf32(text), sizes, style)) bottom = std::max(bottom, run.y + run.h);
        double rows_height = std::max(0.0, bottom - style.font_size);
        double height = rows_height + l.font_height + 22;
        BacklogEntry entry{total, height, text, h.voice, h.char_id};
        entry.sizes = std::move(sizes);
        backlog_.push_back(std::move(entry));
        total += height;
    }
    // Fewer entries than fill the screen still end at its bottom.
    double base = std::max(0.0, ScreenHeight - total);
    for (auto& e : backlog_) e.y += base;
    backlog_height_ = base + total;
    // The scroll bar: the backlog's height, 600 shown, 40 px a step (0x57a800), at the bottom
    // (the newest entry; 0x4665b5).
    backlog_bar_ = std::make_unique<ScrollBar>(*this, &backlog_scroll_, static_cast<int>(backlog_height_), ScreenHeight, 40);
    backlog_bar_->set(static_cast<int>(backlog_height_));
    backlog_bar_slide_ = 0;
    backlog_bar_pulse_ = 0;
    backlog_hover_ = -1;
    backlog_opened_frame_ = now_ * 60 / 1000;
    backlog_open_ = true;
    backlog_shown_ = true;
    backlog_fade_ = 0; // new entries; a backdrop still fading out goes on from where it is (0x439d19)
    backlog_text_fade_ = 0;
}

void Game::close_backlog() {
    backlog_open_ = false;
    backlog_text_fade_ = BacklogTextFrames; // the text's fade-out starts from the top (0x469b40)
    // BALDR only: the closing fade still gates input (exe predicate 0x5b65f0, state 6);
    // restart the hold-to-skip counter so input held from before the close cannot fire
    // step_hold advances during the fade. Other profiles keep the original counter.
    if (profile().is_baldr_sky()) hold_frames_ = 0;
}

// Once a frame. The backdrop counts up while the backlog or a system screen is open (state 2,
// 0x45ecf9) and down after (state 5). Open, each entry counts up until it is full (state 3 → 2,
// 0x465989); closed, it counts down (state 6) and is deleted at 0. The pointer box's counter
// counts up while its entry is under the pointer and not closing, else down (0x4659ac).
void Game::step_backlog() {
    bool system = backlog_open_ || (screen_ && screen_->backdrop());
    backdrop_ = std::clamp(backdrop_ + (system ? 1 : -1), 0, backdrop_frames());
    // The scroll bar slides in (state 3), then pulses its arrow glows (state 2); after closing it
    // slides back out (state 6) and is deleted (0x482f10).
    if (backlog_bar_) {
        if (!backlog_open_) {
            if (--backlog_bar_slide_ <= 0) backlog_bar_.reset();
        } else if (backlog_bar_slide_ < ScrollBar::SlideFrames()) {
            ++backlog_bar_slide_;
        } else {
            ++backlog_bar_pulse_;
        }
    }
    if (!backlog_shown_) return;
    int fade = backlog_entry_frames();
    int dir = backlog_open_ ? 1 : -1;
    backlog_fade_ = std::clamp(backlog_fade_ + dir, 0, fade);
    backlog_text_fade_ = std::clamp(backlog_text_fade_ + dir, 0, BacklogTextFrames);
    for (size_t i = 0; i < backlog_.size(); ++i) {
        bool on = backlog_open_ && static_cast<int>(i) == backlog_hover_;
        backlog_[i].cursor = std::clamp(backlog_[i].cursor + (on ? 1 : -1), 0, fade);
    }
    if (!backlog_open_ && backlog_fade_ == 0) {
        backlog_shown_ = false;
        backlog_.clear();
    }
}

void Game::backlog_pointer(int type, double x, double y, int button) {
    double bar_c = static_cast<double>(backlog_bar_slide_) / ScrollBar::SlideFrames();
    if (type == 2) {
        if (backlog_bar_) backlog_bar_->release();
        return;
    }
    if (type != 0 && type != 1) return;
    if (type == 1 && button == 1) {
        close_backlog();
        return;
    }
    if (type == 1 && button == 0 && backlog_bar_ && backlog_bar_->press(x, y, bar_c)) return;
    double cy = y + backlog_scroll_;
    if (type == 0) {
        if (backlog_bar_ && backlog_bar_->drag(y)) return;
        if (backlog_bar_) show_help(backlog_bar_->help(x, y, bar_c), x, y);
        backlog_hover_ = -1;
        if (x < ScreenWidth - layout().scroll_bar_width)
            for (size_t i = 0; i < backlog_.size(); ++i)
                if (cy >= backlog_[i].y && cy < backlog_[i].y + backlog_[i].height) backlog_hover_ = static_cast<int>(i);
        return;
    }
    // A click on an entry's voice icon (the frame's rectangle about its centre) plays the voice.
    const GameProfile::Layout& l = layout();
    for (const auto& e : backlog_) {
        if (e.voice.empty()) continue;
        double vx = l.backlog_voice_x, vy = e.y + (l.backlog_voice_y < 0 ? std::trunc(e.height / 2) : l.backlog_voice_y);
        for (const auto& p : frame_pieces(interface_frame(l.backlog_voice_anim))) {
            if (x >= vx + p.dx && x < vx + p.dx + p.dw && cy >= vy + p.dy && cy < vy + p.dy + p.dh) {
                play_voice(e.voice, e.char_id);
                return;
            }
        }
    }
}

} // namespace nexas
