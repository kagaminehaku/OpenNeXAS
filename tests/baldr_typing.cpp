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

// Minimal 16-bit PCM mono WAV (silence) so the rig's mixer reports a playing
// "voice" channel at position 0; Game::step does not consume samples, so the
// position stays 0 until a seek moves it.
std::vector<uint8_t> silent_wav(int seconds = 3, int rate = 8000) {
    std::vector<uint8_t> w;
    auto tag = [&](const char* s) { for (int i = 0; i < 4; ++i) w.push_back(static_cast<uint8_t>(s[i])); };
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) w.push_back(static_cast<uint8_t>(v >> (8 * i))); };
    auto u16 = [&](uint16_t v) { w.push_back(static_cast<uint8_t>(v)); w.push_back(static_cast<uint8_t>(v >> 8)); };
    uint32_t data_bytes = static_cast<uint32_t>(seconds * rate * 2);
    tag("RIFF"); u32(36 + data_bytes); tag("WAVE");
    tag("fmt "); u32(16); u16(1); u16(1); u32(static_cast<uint32_t>(rate)); u32(static_cast<uint32_t>(rate * 2)); u16(2); u16(16);
    tag("data"); u32(data_bytes);
    w.resize(w.size() + data_bytes, 0);
    return w;
}

void play_voice(Game& g) { g.audio_.play("voice", silent_wav(), 1.0f, false, 0); }

bool left_click_wait(const Game& g) {
    return g.waiting_.has_value() && *g.waiting_ != WaitKind::Click;
}

void arm_click_wait(Game& g, bool auto_mode, int option713, int auto_speed = 32) {
    g.settings().auto_speed = auto_speed;
    g.settings().options[713] = option713;
    g.waiting_ = WaitKind::Click;
    if (auto_mode) {
        g.auto_ = true;
        g.auto_since_ = g.now_;
    }
    if (!g.typing_) g.on_typing_done(); // instant-typing profiles schedule in continue_vm
}

void run_steps(Game& g, int frames) {
    for (int i = 0; i < frames; ++i) g.step(16);
}

bool reach_voiced_t_hold(Game& g, int at = 10, int max_steps = 400) {
    for (int i = 0; i < max_steps && g.hold_since_ < 0; ++i) g.step(16);
    return g.hold_since_ >= 0 && g.hold_voice_ && g.shown_chars_ == at;
}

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
    // 10: Baldr, voiced @t: a manual advance seeks the voice to the hold target and
    // releases only that hold (Dive1 step 0x5e51f0, seek call 0x5e523c); typing
    // resumes and stops again at the later @p.
    {
        Rig r(true, 16, false, false, letters(10) + "@t0100" + letters(5) + "@p" + letters(10));
        play_voice(r.g);
        for (int i = 0; i < 200 && r.g.hold_since_ < 0; ++i) r.g.step(16);
        if (r.g.shown_chars_ != 10 || !r.g.hold_voice_ || r.g.audio_.position_ms("voice") != 0) return 26;
        r.g.advance();
        if (r.g.hold_since_ >= 0 || r.g.hold_next_ != 1 || r.g.shown_chars_ != 10 || !r.g.typing_) return 27;
        if (r.g.audio_.position_ms("voice") != 1000) return 28;
        for (int i = 0; i < 200 && r.g.hold_since_ < 0; ++i) r.g.step(16);
        if (r.g.shown_chars_ != 15 || r.g.hold_since_ < 0) return 29;
        r.g.advance(); // releases @p only
        r.until_done();
        if (r.g.typing_ || r.g.shown_chars_ != 25) return 30;
    }
    // 11: Baldr, unvoiced @t (no voice playing): advance releases only that hold, as @p.
    {
        Rig r(true, 16, false, false, letters(10) + "@t0100" + letters(10));
        for (int i = 0; i < 200 && r.g.hold_since_ < 0; ++i) r.g.step(16);
        if (r.g.shown_chars_ != 10 || r.g.hold_since_ < 0 || r.g.hold_voice_) return 31;
        r.g.advance();
        if (r.g.hold_since_ >= 0 || r.g.shown_chars_ != 10 || !r.g.typing_) return 32;
        r.until_done();
        if (r.g.typing_ || r.g.shown_chars_ != 20) return 33;
    }
    // 12: Non-Baldr Majikoi keeps its existing voiced-@t advance path (completes the
    // text): the seek+release fix above is BALDR-only until other exes are verified.
    {
        Rig r(false, 16, false, false, letters(10) + "@t0100" + letters(10));
        play_voice(r.g);
        for (int i = 0; i < 200 && r.g.hold_since_ < 0; ++i) r.g.step(16);
        if (r.g.shown_chars_ != 10 || !r.g.hold_voice_) return 34;
        r.g.advance();
        if (r.g.typing_ || r.g.shown_chars_ != 20) return 35;
    }
    // 13: BALDR row 713 voice-wait decision matrix (Dive1 0x5c0177 [0x833c84]; @e state 0x20
    // outside Auto Mode still waits at 0x5c0241..0x5c026e), default 0, and non-BALDR isolation.
    {
        for (int baldr = 0; baldr < 2; ++baldr) {
            for (int end_i = 0; end_i < 3; ++end_i) {
                MessageEnd end = end_i == 0 ? MessageEnd::Click
                                : end_i == 1 ? MessageEnd::Auto : MessageEnd::AfterVoice;
                for (int am = 0; am < 2; ++am) {
                    for (int opt = 0; opt < 2; ++opt) {
                        Rig r(baldr != 0, 16, false, false, letters(2));
                        r.g.engine_.scene().message.end = end;
                        r.g.auto_ = am != 0;
                        r.g.settings().options[713] = opt;
                        bool expect = am != 0 || end != MessageEnd::Click;
                        if (baldr && opt != 0) expect = end == MessageEnd::AfterVoice && am == 0;
                        if (r.g.waits_for_voice() != expect) return 36;
                    }
                }
            }
        }
        Rig r(true, 16, false, false, letters(2));
        r.g.engine_.scene().message.end = MessageEnd::Auto;
        r.g.settings().options.erase(713);
        if (!r.g.waits_for_voice()) return 37;
    }
    // 14: BALDR Auto Mode, click-wait, row 713 = 1: advances at the auto delay while the
    // voice is still playing (0x5c0177 -> 0x5c0194).
    {
        Rig r(true, 32, false, false, letters(8));
        play_voice(r.g);
        arm_click_wait(r.g, true, 1, 32);
        run_steps(r.g, 3);
        if (!left_click_wait(r.g)) return 38;
    }
    // 15: BALDR Auto Mode, click-wait, row 713 = 0: still waits for voice, then advances.
    {
        Rig r(true, 32, false, false, letters(8));
        play_voice(r.g);
        arm_click_wait(r.g, true, 0, 32);
        run_steps(r.g, 4);
        if (left_click_wait(r.g) || !r.g.audio_.is_playing("voice")) return 39;
        r.g.audio_.stop("voice", 0);
        run_steps(r.g, 20);
        if (!left_click_wait(r.g)) return 40;
    }
    // 16: BALDR, normal mode, @a (wait state 0x10), row 713 = 1: auto delay advances despite voice.
    {
        Rig r(true, 32, false, false, letters(8) + "@a");
        play_voice(r.g);
        arm_click_wait(r.g, false, 1, 32);
        run_steps(r.g, 3);
        if (!left_click_wait(r.g)) return 41;
    }
    // 17: BALDR, normal mode, @a, row 713 = 0: still waits for voice.
    {
        Rig r(true, 32, false, false, letters(8) + "@a");
        play_voice(r.g);
        arm_click_wait(r.g, false, 0, 32);
        run_steps(r.g, 4);
        if (left_click_wait(r.g)) return 42;
        r.g.audio_.stop("voice", 0);
        run_steps(r.g, 20);
        if (!left_click_wait(r.g)) return 43;
    }
    // 18: BALDR, normal mode, @e (wait state 0x20), row 713 = 1: @e must still wait for voice.
    {
        Rig r(true, 32, false, false, letters(8) + "@e");
        play_voice(r.g);
        arm_click_wait(r.g, false, 1, 32);
        run_steps(r.g, 4);
        if (left_click_wait(r.g) || !r.g.audio_.is_playing("voice")) return 44;
        r.g.audio_.stop("voice", 0);
        run_steps(r.g, 20);
        if (!left_click_wait(r.g)) return 45;
    }
    // 19: BALDR, normal mode, @e, row 713 = 0 baseline.
    {
        Rig r(true, 32, false, false, letters(8) + "@e");
        play_voice(r.g);
        arm_click_wait(r.g, false, 0, 32);
        run_steps(r.g, 4);
        if (left_click_wait(r.g)) return 46;
        r.g.audio_.stop("voice", 0);
        run_steps(r.g, 20);
        if (!left_click_wait(r.g)) return 47;
    }
    // 20: BALDR Auto Mode, @e, row 713 = 1, longer auto delay: waits while voice plays, then
    // advances when the auto threshold is reached (auto wins at its threshold).
    {
        Rig r(true, 32, false, false, letters(5) + "@e");
        play_voice(r.g);
        arm_click_wait(r.g, true, 1, 16);
        run_steps(r.g, 10);
        if (left_click_wait(r.g) || !r.g.audio_.is_playing("voice")) return 48;
        run_steps(r.g, 100);
        if (!left_click_wait(r.g)) return 49;
    }
    // 21: BALDR Auto Mode, @e, row 713 = 1: voice ending before the auto delay advances at once.
    {
        Rig r(true, 32, false, false, letters(5) + "@e");
        play_voice(r.g);
        arm_click_wait(r.g, true, 1, 16);
        run_steps(r.g, 10);
        if (left_click_wait(r.g)) return 50;
        r.g.audio_.stop("voice", 0);
        run_steps(r.g, 2);
        if (!left_click_wait(r.g)) return 51;
    }
    // 22: BALDR Auto Mode, @e, row 713 = 0: waits for voice past the auto delay, then advances.
    {
        Rig r(true, 32, false, false, letters(5) + "@e");
        play_voice(r.g);
        arm_click_wait(r.g, true, 0, 16);
        run_steps(r.g, 110);
        if (left_click_wait(r.g)) return 52;
        r.g.audio_.stop("voice", 0);
        run_steps(r.g, 20);
        if (!left_click_wait(r.g)) return 53;
    }
    // 23: Non-Baldr Majikoi ignores row 713: Auto Mode click wait and @a still wait for voice.
    {
        Rig r(false, 32, false, false, letters(8));
        play_voice(r.g);
        arm_click_wait(r.g, true, 1, 32);
        run_steps(r.g, 4);
        if (left_click_wait(r.g) || !r.g.audio_.is_playing("voice")) return 54;
        r.g.audio_.stop("voice", 0);
        run_steps(r.g, 20);
        if (!left_click_wait(r.g)) return 55;
    }
    {
        Rig r(false, 32, false, false, letters(8) + "@a");
        play_voice(r.g);
        arm_click_wait(r.g, false, 1, 32);
        run_steps(r.g, 4);
        if (left_click_wait(r.g)) return 56;
        r.g.audio_.stop("voice", 0);
        run_steps(r.g, 20);
        if (!left_click_wait(r.g)) return 57;
    }
    // 24: BALDR Auto Mode, row 713 = 1, auto speed 32, voiced @t: the auto threshold
    // releases the voiced hold through the same seek+resume path as a manual advance
    // (Dive1 0x5c0177->0x5c0194 sets bl=1; wait 0x40 0x5c0204..0x5c0278 calls 0x5e51f0;
    // 0x5e5209..0x5e523c seeks voice to target*10 and resumes parsing).
    {
        Rig r(true, 16, false, false, letters(10) + "@t0100" + letters(10));
        play_voice(r.g);
        r.g.settings().auto_speed = 32;
        r.g.settings().options[713] = 1;
        r.g.auto_ = true;
        r.g.auto_since_ = r.g.now_;
        if (!reach_voiced_t_hold(r.g)) return 58;
        r.steps(2);
        if (r.g.hold_since_ >= 0 || r.g.hold_next_ != 1 || r.g.audio_.position_ms("voice") != 1000) return 59;
        if (!r.g.typing_) return 60;
    }
    // 25: BALDR Auto Mode, row 713 = 1, non-max auto speed 16: the voiced @t hold must
    // stay until the auto threshold and then seek/release, not wait for voice end.
    {
        Rig r(true, 16, false, false, letters(10) + "@t0100" + letters(10));
        play_voice(r.g);
        r.g.settings().auto_speed = 16;
        r.g.settings().options[713] = 1;
        r.g.auto_ = true;
        r.g.auto_since_ = r.g.now_;
        if (!reach_voiced_t_hold(r.g)) return 61;
        int wait_ms = r.g.auto_wait_ms();
        if (wait_ms <= 0) return 62;
        while (r.g.now_ + 16 < std::max(r.g.message_start_, r.g.auto_since_) + wait_ms) {
            r.steps(1);
            if (r.g.hold_since_ < 0) return 63;
        }
        r.steps(4);
        if (r.g.hold_since_ >= 0 || r.g.hold_next_ != 1 || r.g.audio_.position_ms("voice") != 1000) return 64;
    }
    // 26: BALDR Auto Mode, row 713 = 0 control: a voiced @t hold still waits for the
    // voice while it plays; stopping the voice releases the hold.
    {
        Rig r(true, 16, false, false, letters(10) + "@t0100" + letters(10));
        play_voice(r.g);
        r.g.settings().auto_speed = 32;
        r.g.settings().options[713] = 0;
        r.g.auto_ = true;
        r.g.auto_since_ = r.g.now_;
        if (!reach_voiced_t_hold(r.g)) return 65;
        r.steps(10);
        if (r.g.hold_since_ < 0 || r.g.audio_.position_ms("voice") != 0) return 66;
        r.g.audio_.stop("voice", 0);
        r.steps(2);
        if (r.g.hold_since_ >= 0 || r.g.hold_next_ != 1) return 67;
    }
    // 27: Non-BALDR profiles ignore row 713 and keep the voiced @t hold while voice plays.
    {
        for (int gi = 0; gi < 3; ++gi) {
            Rig r(false, 16, false, false, letters(10) + "@t0100" + letters(10));
            r.g.engine_.profile_.generation = gi == 0 ? Generation::Majikoi
                                             : gi == 1 ? Generation::Aozora : Generation::Parfait;
            play_voice(r.g);
            r.g.settings().auto_speed = 32;
            r.g.settings().options[713] = 1;
            r.g.auto_ = true;
            r.g.auto_since_ = r.g.now_;
            if (!reach_voiced_t_hold(r.g)) return 68;
            r.steps(10);
            if (r.g.hold_since_ < 0 || r.g.audio_.position_ms("voice") != 0) return 69;
        }
    }
    // 28: BALDR Auto Mode, row 713 = 1, two voiced @t holds: the timer resets on the first
    // crossing (0x5c0194), so the second hold must wait for the next crossing, and the end
    // wait after the second seek must schedule a fresh full auto interval.
    {
        Rig r(true, 32, false, false, letters(10) + "@t0100" + letters(5) + "@t0200" + letters(10));
        r.g.waiting_ = WaitKind::Click;
        play_voice(r.g);
        r.g.settings().auto_speed = 16;
        r.g.settings().options[713] = 1;
        r.g.auto_ = true;
        r.g.auto_since_ = r.g.now_;
        if (!reach_voiced_t_hold(r.g)) return 70;
        int wait_ms = r.g.auto_wait_ms();
        if (wait_ms <= 0) return 71;
        while (r.g.now_ + 16 < std::max(r.g.message_start_, r.g.auto_since_) + wait_ms) {
            r.steps(1);
            if (r.g.hold_since_ < 0 || r.g.shown_chars_ != 10) return 72;
        }
        r.steps(1); // first crossing releases the first hold and seeks to 1000 ms
        if (r.g.hold_next_ != 1 || r.g.hold_since_ < 0 || r.g.shown_chars_ != 15 ||
            r.g.audio_.position_ms("voice") != 1000) return 73;
        int64_t first_cross = r.g.now_;
        r.steps(2);
        if (r.g.hold_next_ != 1 || r.g.hold_since_ < 0 || r.g.audio_.position_ms("voice") != 1000) return 74;
        while (r.g.now_ + 16 < first_cross + wait_ms) {
            r.steps(1);
            if (r.g.hold_since_ < 0 || r.g.shown_chars_ != 15) return 75;
        }
        r.steps(1); // second crossing releases the second hold and seeks to 2000 ms
        if (r.g.hold_next_ != 2 || r.g.hold_since_ >= 0 || r.g.shown_chars_ != 25 ||
            r.g.audio_.position_ms("voice") != 2000) return 76;
        int64_t next_advance = r.g.timer_at_;
        if (next_advance < r.g.now_ + wait_ms - 16 || next_advance <= r.g.now_ + wait_ms / 2) return 77;
        r.steps(4);
        if (!r.g.waiting_ || *r.g.waiting_ != WaitKind::Click || r.g.timer_at_ != next_advance) return 78;
    }
    // 29: BALDR Auto Mode, row 713 = 1, late voiced @t hold: a threshold crossing happened
    // during the long prefix, resetting the counter; reaching the hold after that crossing
    // must not release it immediately, only at the next crossing.
    {
        Rig r(true, 0, false, false, letters(400) + "@t0100" + letters(10));
        r.g.waiting_ = WaitKind::Click;
        play_voice(r.g);
        r.g.settings().auto_speed = 16;
        r.g.settings().options[713] = 1;
        r.g.auto_ = true;
        r.g.auto_since_ = r.g.now_;
        if (!reach_voiced_t_hold(r.g, 400, 2500)) return 79;
        int wait_ms = r.g.auto_wait_ms();
        if (wait_ms <= 0 || r.g.now_ - std::max(r.g.message_start_, r.g.auto_since_) < wait_ms) return 80;
        r.steps(2);
        if (r.g.hold_since_ < 0) return 81; // old >= check releases here, before the next crossing
        if (r.g.audio_.position_ms("voice") != 0) return 82;
        r.steps(30);
        if (r.g.hold_since_ < 0 || r.g.audio_.position_ms("voice") != 0) return 83;
        int released = 0;
        for (int i = 0; i < wait_ms / 16 + 20; ++i) {
            r.steps(1);
            if (r.g.hold_since_ < 0) { released = 1; break; }
        }
        if (!released || r.g.hold_next_ != 1 || r.g.audio_.position_ms("voice") != 1000) return 84;
    }
    return 0;
}
