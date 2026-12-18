// BALDR SKY (Dive1) message typing: at text speed 32 the @m/@w codes still run, and
// @p/@t holds still stop the text; with read-at-once on an already-read message the
// speed is forced to 32 and @m/@w are suppressed, but @p/@t still hold (Dive1 parser
// 0x5e35d0, speed init 0x5e50ac..0x5e50db). Baldr's read-at-once option is Steam config
// row 707 (Dive1 head 690 -> global [0x833c70], the gate at 0x5e50ac), stored under key
// 707 — not Majikoi's canonical row/key 127. Other Majikoi-generation profiles keep the
// instant path. White-box: drives Game::start_typing/step/advance on a bare Game with
// a synthetic in-memory message (no game files, saves or settings files are touched).
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#define private public
#include "game.h"
#undef private

using namespace nexas;

namespace {

struct Rig {
    // key < 0: the profile's real read-at-once key (Baldr Steam row 707, Majikoi 127).
    Rig(bool baldr, int speed, bool read_once_setting, bool was_read, const std::string& source, int key = -1) {
        MessageText::set_dialect(MessageText::Dialect::Majikoi);
        g.engine_.archives_["dummy"]; // engine_.is_open() without touching any game file
        GameProfile& p = g.engine_.profile_;
        p.generation = Generation::Majikoi;
        p.id = baldr ? "BALDRSKYDIVE2" : "MAJIKOI1";
        g.settings().text_speed = speed;
        if (key < 0) key = baldr ? 707 : Settings::ReadTextAtOnceRow;
        g.settings().options[key] = read_once_setting ? 1 : 0;
        SceneState& sc = g.engine_.scene();
        sc.message = MessageText::parse(source);
        sc.message_was_read = was_read;
        ++sc.message_serial;
        g.start_typing();
    }
    void steps(int n) {
        for (int i = 0; i < n; ++i) g.step(16);
    }
    void until_done(int max_steps = 2000) {
        for (int i = 0; i < max_steps && g.typing_; ++i) g.step(16);
    }
    Game g;
};

std::string letters(int n) { return std::string(static_cast<size_t>(n), 'a'); }

} // namespace

int main() {
    // 1: Baldr, normal speed, plain text types and finishes.
    {
        Rig r(true, 16, false, false, letters(20));
        if (!r.g.typing_ || r.g.shown_chars_ != 0) return 1;
        r.until_done();
        if (r.g.typing_ || r.g.shown_chars_ != 20) return 2;
    }
    // 2: Baldr, speed 32: @m04 still slows the text after it; typing progresses to the end.
    {
        Rig r(true, 32, false, false, letters(10) + "@m04" + letters(10));
        if (!r.g.typing_) return 3;
        if (r.g.char_times_.size() != 20 || r.g.char_times_[19] == 0 ||
            r.g.char_times_[15] <= r.g.char_times_[10]) return 4;
        r.steps(1);
        if (r.g.shown_chars_ >= 20) return 5;
        r.until_done();
        if (r.g.typing_ || r.g.shown_chars_ != 20) return 6;
    }
    // 3: Baldr, speed 32: @w0050 still pauses (50 * 24/5 units = 30 frames = 500 ms).
    {
        Rig r(true, 32, false, false, letters(10) + "@w0050" + letters(10));
        if (!r.g.typing_) return 7;
        if (r.g.char_times_.size() != 20 || r.g.char_times_[10] < 500) return 8;
        r.until_done();
        if (r.g.typing_ || r.g.shown_chars_ != 20) return 9;
    }
    // 4: Baldr, speed 32: @p holds at its character until a click releases it.
    {
        Rig r(true, 32, false, false, letters(10) + "@p" + letters(10));
        if (!r.g.typing_) return 10;
        r.steps(3);
        if (r.g.shown_chars_ != 10 || r.g.hold_since_ < 0) return 11;
        r.steps(10); // held: no progress, no suppression of the control
        if (r.g.shown_chars_ != 10 || !r.g.typing_) return 12;
        r.g.advance(); // click releases @p
        if (r.g.hold_since_ >= 0) return 13;
        r.until_done();
        if (r.g.typing_ || r.g.shown_chars_ != 20) return 14;
    }
    // 5: Baldr, read-at-once + already read: @m suppressed (all times 0) but @t still holds.
    {
        Rig r(true, 16, true, true, letters(10) + "@m04" + letters(5) + "@t0100" + letters(10));
        if (!r.g.typing_) return 15;
        if (r.g.char_times_.size() != 25 || r.g.char_times_[14] != 0) return 16;
        r.steps(3);
        if (r.g.shown_chars_ != 15 || r.g.hold_since_ < 0) return 17;
        r.g.advance(); // no voice playing: @t releases like @p
        if (r.g.hold_since_ >= 0) return 18;
        r.until_done();
        if (r.g.typing_ || r.g.shown_chars_ != 25) return 19;
    }
    // 6: Baldr, read-at-once + already read, no hold: instant, suppression intact.
    {
        Rig r(true, 16, true, true, letters(10) + "@m04" + letters(10));
        if (r.g.typing_ || r.g.shown_chars_ != 20) return 20;
    }
    // 7: Profile isolation: non-Baldr Majikoi keeps the instant path at speed 32.
    {
        Rig r(false, 32, false, false, letters(10) + "@t0100" + letters(10));
        if (r.g.typing_ || r.g.shown_chars_ != 20) return 21;
    }
    // 8: Baldr, read-at-once setting on but message unread: @m still applies at speed 32.
    {
        Rig r(true, 32, true, false, letters(10) + "@m04" + letters(10));
        if (!r.g.typing_ || r.g.char_times_.size() != 20 || r.g.char_times_[19] == 0) return 22;
        r.until_done();
        if (r.g.typing_ || r.g.shown_chars_ != 20) return 23;
    }
    // 9: Baldr with only the canonical Majikoi key 127 set: ignored (real key is 707),
    // so the message types normally and @m04 applies at speed 16.
    {
        Rig r(true, 16, true, true, letters(10) + "@m04" + letters(10), Settings::ReadTextAtOnceRow);
        if (!r.g.typing_ || r.g.char_times_.size() != 20 || r.g.char_times_[19] <= r.g.char_times_[10]) return 24;
        r.until_done();
        if (r.g.typing_ || r.g.shown_chars_ != 20) return 25;
    }
    return 0;
}
