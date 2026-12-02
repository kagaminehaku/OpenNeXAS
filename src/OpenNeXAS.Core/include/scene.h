#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace nexas {

// What happens once a message is fully shown. まじこい.exe keeps this in its global mode
// (0x57eeec): 0x159/0x15a set 4 (click wait) and the text codes override it.
enum class MessageEnd {
    Click,      // wait for a click (mode 4)
    Continue,   // @k — mode 2: the script keeps running while the text is shown
    Auto,       // @a — mode 0x10: advance by itself after the auto-mode delay
    AfterVoice, // @e — mode 0x20: advance once the text and the voice are done
};

// Character box from @sWWHH (px); 0 × 0 = the window's default.
struct CharSize {
    int width = 0, height = 0;
    bool is_default() const { return width == 0 && height == 0; }
};

// A message string with its inline codes resolved (switch at 0x469d80 in まじこい.exe):
//   @vB00010001 / @v00250001  voice file id (route letter included when present)
//   @n  line break            @sWWHH  character size from here on
//   @wNNNN  pause, 1/100 s    @HNAME / @hNAME  face graphic F_NAME.png
//   @k  no click wait, the script continues    @a  auto-advance    @e  advance after the voice
// Other codes the exe knows (@p @i @m @f @c @o @t @r @g @d @l) are not used by マジこい！.
class MessageText {
public:
    static MessageText parse(const std::string& utf8);

    // 0x15a: more text in the same window. Sizes carry on; end mode, voice and face come from
    // the new part only; the characters already shown are not typed again.
    MessageText append(const std::string& more) const;

    // Time in ms at which each character appears, for a per-character delay.
    // When each character shows, ms after typing starts, at text speed 0..32 (Settings::text_speed);
    // with punctuation_wait 、。… hold the next character 4 × as long (0x46b743).
    std::vector<int> schedule(int speed, bool punctuation_wait = false) const;
    // The glyphs typed this time (the exe's +0x1dc counts 2 for each, 0x46b7c7): the characters
    // after shown_before, less the line breaks.
    int new_glyphs() const;

    std::u32string text;       // one entry per character the UI draws
    std::string source;        // the raw script string, with codes (kept for saves)
    std::vector<int> pause;    // per character: extra wait before it (from @w), in the exe's glyph units (see schedule)
    std::vector<CharSize> sizes; // per character, empty when the message has no @s
    std::string voice;         // empty = none
    std::string face;          // F_*.png, empty = none
    MessageEnd end = MessageEnd::Click;
    int shown_before = 0;
};

// Colour effect of a background (0x0ae), stand (0x120/0x121) or image layer (0x044): the exe's
// effect switch at 0x422847. The low word picks the effect, with v1..v3 as its parameters:
//   1 darken to v1 %          2 whiten by v1 %          3 sepia (grey × #FFF0C8)
//   4 grey                    5/6/7 grey × red/green/blue   8 grey × (v1,v2,v3)
//   9 multiply by (v1,v2,v3)  10 add (v1,v2,v3)         11 negative
// (each a blit flag of the Direct3D draw 0x5177c0; see docs/engine-notes.md "Image effects")
// Bits 0x10000 / 0x20000 flip horizontally / vertically (they swap the quad's texture coordinates).
// Bit 0x40000 on the background makes stands without an effect of their own take its effect.
struct ImageEffect {
    static constexpr int FlipXFlag = 0x10000, FlipYFlag = 0x20000, InheritFlag = 0x40000;
    int flags = 0, v1 = 100, v2 = 100, v3 = 100;

    int kind() const { return flags & 0xffff; }
    bool flip_x() const { return (flags & FlipXFlag) != 0; }
    bool flip_y() const { return (flags & FlipYFlag) != 0; }
    bool is_none() const { return kind() == 0 && !flip_x() && !flip_y(); }
    bool operator==(const ImageEffect& o) const {
        return flags == o.flags && v1 == o.v1 && v2 == o.v2 && v3 == o.v3;
    }
};

// A stand in a slot. fade_ms: fade-in / crossfade time of the last change; opacity 0..1.
// A second opacity factor that swings between two values (0x065 on a layer, 0x13b on a stand):
// the sprite's counter +0x560 in mode 4 runs 0..T-1 frames over and over, and the drawn opacity is
// the sprite's own times from + (to - from) * (1 - cos(2 pi c / T)) / 2 (0x41e15f, 0x473d03).
// A sprite's own waves (sprite 0x477c50 / 0x477dd0, drawn by surface +0xc0 → +0xbc, rows):
// A (0x05c) moves row y sideways by (cos[(phaseA + 8 · freqA · y) & 0xffff] · ampA + 0x200) >> 10,
// B (0x134) draws row y from the sprite's row y - (cos[(phaseB + 8 · freqB · y) & 0xffff] ·
// ampB + 0x200) >> 10, y on the screen. Amplitudes and speeds are counters going to their values
// over ms (easing as 0x064's); each phase restarts at 0 and moves by speed << 6 a frame.
struct SpriteWave {
    int a_amp = 0, a_freq = 0, a_speed = 0, a_ms = 0, a_easing = 0, a_serial = 0;
    int b_amp = 0, b_freq = 0, b_speed = 0, b_ms = 0, b_easing = 0, b_serial = 0;
};

// 0x139 (slot, time, interval, order, life, mode, p %, q %, r %, queued, wait; 0x44d6f0 → sprite
// 0x4782f0): the stand leaves copies of itself. Its counters p (the copies' alpha), q and r (their
// x and y scale) go from where they are to × 256 / 100 over the time; every interval frames
// while p is above 0 a copy is made (0x47311f), drawn order - 1 below the stand with the mode's
// blit flag at alpha p, which fades to 0 and scales to q × r of the stand's scale over its life
// and is then deleted (0x4792a0, 0x478ae0, 0x479420).
struct Afterimage {
    int interval = 0;           // frames (1 stays 1, else × 3 / 5)
    int order = 0;
    int life = 0, life_easing = 0; // frames of a copy, its easing
    int blit = 0x80;
    int p = 0, q = 0, r = 0;    // × 256 / 100
    int ms = 0, easing = 0;     // the counters' time
    int serial = 0;
};

struct Pulse {
    double from = 1, to = 1; // 0..1
    int period_ms = 0;       // T; 0 = stays at `from`
    int serial = 0;          // changes when it restarts
    double at(int64_t elapsed_ms) const;
    bool operator==(const Pulse& o) const { return from == o.from && to == o.to && period_ms == o.period_ms && serial == o.serial; }
};

struct StandState {
    int row = -1, slot = 0, fade_ms = 0;
    double opacity = 1;
    ImageEffect effect;
    int alpha_ms = 0; // time of the last opacity change by 0x13a
    int alpha_easing = 0; // its easing (see ImageLayer::fade_easing)
    int blit = 0x80;      // 0x13a's mode as a blit flag (see ImageLayer::blit)
    Pulse pulse;      // 0x13b
    SpriteWave wave;  // 0x134
    Afterimage after; // 0x139
    // 0x121's fifth argument, % (0x120: 100), kept while the slot is filled (0x44b217): the
    // sprite's depth counter +0x240 (× 256 / 100), which sets its scale (0x473a8e) and its
    // place among the stands (0x4217b2).
    int depth = 100;
};

// Per-slot stand offset from builtin 0x127 (the exe's table at 0x6286ac).
// easing: 0 linear, 1 accelerate, 2 decelerate.
struct StandOffset {
    int x = 0, y = 0, move_ms = 0, easing = 0;
};

// An image (0x044) or SPM sprite (0x045) layer. fade_ms / move_ms / scale_ms are the
// durations over which the UI animates to the current values.
struct ImageLayer {
    std::string file;
    int x = 0, y = 0, frame = 0;
    int put_x = 0, put_y = 0; // where 0x044 / 0x045 put it (record +0x98 / +0x9c; moves do not change it)
    double opacity = 1;
    int fade_ms = 0, move_ms = 0, easing = 0;
    // 0x064's easing: its time with 0x10000 accelerates, 0x20000 decelerates (sprite 0x478544
    // compares the high half to each exactly).
    int fade_easing = 0;
    // The blit flag the sprite is drawn with (+0xcc): 0x064's mode 0-6 picks 0, 0x10, 0x20, 0x80,
    // 0x100, 0x200, 0x100000 (0x448947); stands start at 0x80 (0x4217f0). Its opacity is the value.
    int blit = 0x80;
    double scale_x = 1, scale_y = 1;
    int scale_ms = 0;
    double angle = 0;   // degrees, around the layer's position (0x055 / 0x056)
    int rotate_ms = 0;
    double rotate_from = 0; // 0x057: the angle the rotation starts at, when rotate_serial changes
    // Centre of scale and rotation, from the layer's top-left (0x082); the exe's -999999 (also
    // the default) is the middle of the picture.
    int center_x = -999999, center_y = -999999;
    int rotate_serial = 0;
    double yaw = 0, pitch = 0; // 3D turn in degrees (0x058), drawn flat: width × |cos yaw|, height × |cos pitch|
    int turn_ms = 0;
    ImageEffect effect;
    // The sprite flags of 0x044 (argument 4) / 0x045 (argument 5), changed by 0x06d (exe sprite
    // +0x150): 0x80 / 0x02 / 0x40 / 0x01 put the sprite above the others (draw order 0x47fbc0,
    // Game::layer_z), 0x80 / 0x02 / 0x40 / 0x20 its draw group (+0x94, 0x47208b), 0x80 / 0x40
    // keep it out of the camera's zoom (0x4739ea), 0x100 starts an animation at a random frame,
    // 0x400 plays it once.
    int flags = 0;
    Pulse pulse; // 0x065 (stands: 0x13b)
    SpriteWave wave; // 0x05c (stands: 0x134)
    int value081_a = 0, value081_b = 0; // 0x081 (sprite +0x158 / +0x15c): added to the position (0x4737ca)
    int depth = 100; // stands: StandState::depth

    bool is_spm() const;
};

struct Choice {
    int value = 0;
    std::string text;
};

struct HistoryEntry {
    std::string speaker, text, voice;
    // The message's @s sizes, one per character of text (empty: all the default size); the backlog
    // draws them as the message did (its text object parses the same codes).
    std::vector<CharSize> sizes;
};

// SystemVoice: System.pac SystemVoice*.ogg (0x01e), name without extension. BgmVolume: the
// playing BGM's volume fades to `volume` over fade_ms (0x184).
enum class AudioKind { Bgm, Se, Voice, SystemVoice, BgmVolume };

// has_name false means stop. BGM uses channel for the Bgm.dat row. Volume is 0..100.
struct AudioRequest {
    AudioKind kind = AudioKind::Se;
    int channel = 0;
    bool has_name = false;
    std::string name;
    int volume = 100;
    bool loop = false;
    int fade_ms = 0;
};

struct StandShake {
    int slot = 0, ms = 0, amp_x = 0, amp_y = 0, period_ms = 16; // ms 0 = until stopped
};

struct ScreenShake {
    int ms = 0, amp_x = 0, amp_y = 0, period_ms = 16;
};

// A 3D turn of a stand (0x12e): degrees around the vertical (yaw) and horizontal (pitch) axes.
struct Turn3d {
    double yaw = 0, pitch = 0;
    int ms = 0;
    // 0x130: the turn swings between (yaw, pitch) and (yaw_b, pitch_b) every ms, as a Pulse does.
    bool swing = false;
    double yaw_b = 0, pitch_b = 0;
    int serial = 0;
};

// The whole picture (background, stands, layers): zoom around (cx, cy) (0x0ff), 3D turn (0x101)
// and offset (0x105); the background alone: zoom (0x0b0). Each with the time of its last change.
struct ScreenView {
    double zoom_x = 1, zoom_y = 1, cx = 400, cy = 300;
    int zoom_ms = 0;
    double yaw = 0, pitch = 0;
    int turn_ms = 0;
    double dx = 0, dy = 0;
    int scroll_ms = 0;
    double bg_zoom_x = 1, bg_zoom_y = 1, bg_cx = 400, bg_cy = 300; // the background alone (0x0b0)
    int bg_zoom_ms = 0;
    // 0x0f2: the picture whitened by this much (0-1, screen effect type 2: blit flag 0x20 at the
    // counter +0x150 when it is above 0, 0x47c0f0), over its time and easing.
    double white = 0;
    int white_ms = 0, white_easing = 0;
    // 0x0b2: the background sprite's blit flag (0 until 0x0b2 makes it 0x10, colour × value;
    // a new background resets it, 0x4500e1) and its value 0-1 over its time and easing.
    int bg_blit = 0;
    double bg_value = 1;
    int bg_value_ms = 0, bg_value_easing = 0;
    // 0x0f6: rows of the picture swaying sideways (0x4338d0: counters +0x370 amplitude px and
    // +0x38c speed, +0x3a8 frequency at once), over its time and easing.
    int wave_amp = 0, wave_freq = 0, wave_speed = 0;
    int wave_ms = 0, wave_easing = 0;
    // 0x0fc: copies of the picture shifted along a pattern's directions (0x4344d0: +0x4e0 pattern
    // at once, counters +0x4e4 strength %, +0x500 distance px, +0x51c copies), over time / easing.
    int blur_pattern = 0, blur_strength = 0, blur_distance = 0, blur_copies = 0;
    int blur_ms = 0, blur_easing = 0;
};

// What the script has put on screen, independent of any UI toolkit.
class SceneState {
public:
    int background_row = -1;
    ImageEffect background_effect;
    std::map<int, StandState> stands;          // slot → stand
    std::map<int, StandOffset> stand_offsets;  // slot → offset from StandPos.dat (0x127)
    int stand_hide_ms = 0;                     // fade-out for stands removed since the last render
    std::map<int, std::pair<double, int>> stand_rotations; // slot → (angle°, ms)
    std::vector<StandShake> stand_shakes;      // started since the last render
    std::map<int, Turn3d> stand_turns;         // slot → 3D turn (0x12e)
    std::vector<StandShake> layer_shakes;      // 0x05b, slot = image layer; started since the last render
    std::map<int, ImageLayer> images;          // layer → image

    // The message window (CMessageWindow [0x64a424]): opened by 0x157, closed by 0x158.
    // window_plain is 0x157's first argument (+0x9c): with row 151 on, the plain frame.
    bool window_visible = false;
    bool window_plain = false;
    // The argument of the last 0x003-0x008 / Quit call (the extras: bit k lets mode k open,
    // [0x57ee4c] + 4k, 0x44eeb0).
    int menu_arg = -1;
    // 0x2c asked for an autosave at this point (0x4540f0); the player writes it and clears this.
    bool autosave = false;
    std::string speaker;
    MessageText message;
    int face_row = -1;          // Stand.dat row whose face goes in the window (-1 = none)
    std::string face_file;      // Face.pac file from an inline @H code; overrides face_row
    bool message_was_read = false;
    int message_serial = 0;     // bumped whenever message is replaced (the UI restarts typing)

    std::vector<Choice> choices;
    std::set<int> buttons;      // image layers registered as clickable (0x06c) for 0x0ab
    // 0x0ab (function, first button, cancel, time, keys; 0x44afe0): the function of the current
    // file run at once on (0 hover on / 1 hover off / 2 click / 3 cancel / 4 time out / 5, 6
    // wheel, layer) ([0x632274], -1 none); a right click cancels with -1 when the 3rd argument is
    // set and the menus are off (+0x118, 0x462152).
    int button_function = -1;
    bool button_cancel = false;
    // The backlog's lines, newest last. The exe keeps [0x632878] of them (200, set at 0x4084ce) and
    // drops the oldest when a line is added past that (0x43b58a).
    static constexpr size_t HistoryLimit = 200;
    std::vector<HistoryEntry> history;
    void add_history(HistoryEntry entry) {
        history.push_back(std::move(entry));
        if (history.size() > HistoryLimit) history.erase(history.begin(), history.end() - HistoryLimit);
    }
    std::vector<AudioRequest> pending_audio; // issued since the UI last drained them

    int transition_ms = 0;      // crossfade from the previous screen (0 = none); the UI resets it
    int transition_rule = 0;    // CRuleFade: the script's argument (Rule%02d.fil = low 16 bits + 1, flags 0x70000)
    // How the transition draws: the exe class each builtin makes (tools/re/classes.py), the mode
    // its constructor gets (CFade / CRuleFade 0 open from black, 1 open from white, 2 close to
    // black, 3 close to white; CScrollFade / CCurtainFade 0 open, 2 close), the direction
    // (scroll: 1-8 clockwise from right), whether it closes the screen, and the easing bits of its
    // time (0x10000 accelerate, 0x20000 decelerate). TransitionPlain: a class not read yet, drawn
    // as a fade of the old picture.
    enum {
        TransitionPlain = 0, TransitionRule = 1, TransitionScroll = 2, TransitionCurtain = 3,
        TransitionFade = 4, TransitionCross = 5, TransitionWave = 6, TransitionScrollCross = 7,
        TransitionMosaic = 8, TransitionTurn = 9
    };
    // transition_dir is also CWaveFade's first argument / CScrollCrossFade's direction of the new
    // picture, transition_arg2 the second / the direction of the old one.
    int transition_kind = 0, transition_mode = 0, transition_dir = 0, transition_arg2 = 0, transition_easing = 0;
    // CFade's zoom (0x0c3 / 0x0c4): size in 1/256 (sx% × 256 / 100, ctor 0x495840) and centre.
    int transition_zoom_x = 256, transition_zoom_y = 256, transition_cx = 0, transition_cy = 0;
    bool transition_closes = false;
    std::optional<ScreenShake> screen_shake;
    ScreenView screen;
    bool menus_enabled = true;   // 0x013 / 0x014: right-click menu, bars and shortcut keys
    bool cursor_hidden = false;  // 0x012 / 0x011
    bool all_text_read = false;  // 0x02b / 0x02a: every line counts as read (skip goes through)
    bool stop_auto = false, stop_skip = false; // 0x023 / 0x025, for the UI to act on and reset
    std::string movie_file;      // 0x00e: Movie folder file, while WaitKind::Movie
    int movie_volume = 100;
    bool curtain_closed = false; // closed (0x0bb, 0x0d7 …) until a transition opens it
    uint32_t curtain_color = 0;  // its colour, 0xRRGGBB (exe 0x632160: black, or white for 0x0bd, 0x0c4 …)
    // Skip and Ctrl do not fast-forward while either is set (exe 0x4272ef): 0x029 / 0x028
    // (0x6311ba), and a skip jump 0x027 / 0x026 (0x6311b9).
    bool no_fast_forward = false, skip_jump = false;
    std::string system_table;    // 0x000: another System.dat to load (the engine takes and clears it)
    std::string save_caption;    // 0x021: a slot's text without message window or choices (0x630cb8)
    int date_month = 0, date_day = 0, date_weekday = 0; // 0x01a: the story's date (0x6323cc …), weekday 0-6

    void clear_message();
    void reset();
};

} // namespace nexas
