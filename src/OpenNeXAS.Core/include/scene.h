#pragma once

#include "screen_size.h"

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <tuple>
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

// Furigana / ruby span from @r<base>@<reading>@ (CString 0x469d80 case 'r').
struct RubySpan {
    int start = 0;          // index into MessageText::text
    int length = 0;         // character count of <base>
    std::u32string reading; // furigana text drawn above <base>
};

// A message string with all 18 inline codes resolved (switch at 0x469d80 in まじこい.exe):
//   @vB00010001 / @v00250001  voice file id (route letter included when present)
//   @n  line break            @sWWHH  character size (WW==0: preset group)
//   @wNNNN  pause, 1/100 s    @tNNNN  timed pause (Aozora)
//   @HNAME / @hNAME  face graphic F_NAME.png
//   @k  no click wait    @a  auto-advance    @e  advance after voice    @p  mid-message pause
//   @r<base>@<reading>@  ruby/furigana       @c / @l  center / left align
//   @d  hidden text      @oNNN  outline      @fNN  fade override        @mNN  speed override
//   @iNN  palette/font colour index (Aozora/Parfait/BALDR) or Majikoi variable interpolation
//   @gNN  inline glyph         @@  literal '@'
class MessageText {
public:
    static MessageText parse(const std::string& utf8, const std::map<int, int>* vars = nullptr);
    enum class Dialect { Aozora, Majikoi, Parfait, MajikoiS, Baldr };
    static constexpr Dialect ForceDialect = static_cast<Dialect>(5); // BALDR FORCE
    static void set_size_groups(std::vector<CharSize> groups);
    static void set_dialect(Dialect d);
    static Dialect dialect();
    // マジこい！'s meanings of @l / @c / @p / @t (CString 0x469ca0).
    static void set_exe_codes(bool on);
    static bool exe_codes();

    // 0x15a: more text in the same window. Sizes carry on; end mode, voice and face come from
    // the new part only; the characters already shown are not typed again.
    MessageText append(const std::string& more, const std::map<int, int>* vars = nullptr) const;

    // Time in ms at which each character appears, for a per-character delay.
    // When each character shows, ms after typing starts, at text speed 0..32 (Settings::text_speed);
    // with punctuation_wait 、。… hold the next character 4 × as long (0x46b743).
    std::vector<int> schedule(int speed, bool punctuation_wait = false, bool ignore_overrides = false) const;
    // The glyphs typed this time (the exe's +0x1dc counts 2 for each, 0x46b7c7): the characters
    // after shown_before, less the line breaks.
    int new_glyphs() const;

    std::u32string text;       // one entry per character the UI draws
    std::string source;        // the raw script string, with codes (kept for saves)
    std::vector<int> pause;    // per character: extra wait before it (from @w / @t / @p), in glyph units
    std::vector<int> speed_overrides; // per character: -1 = default, 0..32 = @mNN override
    std::vector<CharSize> sizes; // per character, empty when the message has no @s
    std::vector<RubySpan> rubies; // @r<base>@<reading>@ furigana spans
    std::string voice;         // empty = none
    std::string face;          // F_*.png, empty = none
    std::string face_suffix;   // raw suffix from @h/@H (for Aozora/Parfait stand expression lookup)
    MessageEnd end = MessageEnd::Click;
    bool centered = false;     // @c / @l (older generations: the whole message)
    // マジこい！: @c sets the string's centring flag (+0x1c4) from where it stands: each row is
    // centred at its end from then on (0x46c200 / 0x46b8d0), so from the row holding this index.
    int center_from = -1;
    // マジこい！ @l (+0x202): the voice starts with character -1, so no character's voice
    // switch or volume applies (0x46c3b0).
    bool voice_no_char = false;
    // マジこい！ @p / @tNNNN (message text only, type & 1): the text stops before character `at`;
    // @p waits for a click (wait flag 8), @t until the voice has played voice_ms (NNNN × 10, flag
    // 0x40, 0x469a10), or for a click when no voice plays.
    struct Hold {
        int at = 0, voice_ms = -1;
    };
    std::vector<Hold> holds;
    // Parfait @h<SUFFIX> (0x427080:571-619): expression swaps run when their segment is parsed (after @t/@p holds).
    struct FaceChange {
        int at = 0;
        std::string suffix;
    };
    std::vector<FaceChange> face_changes;
    bool hidden = false;       // @d
    int outline_override = -1; // @oNNN (-1 = default; Majikoi)
    int voice_volume = 100;    // Aozora 0x430560 / Parfait 0x427080 @oNNN: voice volume percent
    int color_override = -1;   // Aozora 0x430560 / Parfait 0x427080 @iNN colour group; BALDR 0x5e37fa palette index
    std::vector<int> color_overrides; // per-character @iNN (-1 = speaker/default colour; empty when unused)
    int fade_override = -1;    // @fNN (-1 = default)
    std::vector<int> fade_overrides; // per-character @fNN (-1 = default; empty when unused)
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
    // Aozora (0x44b620) & Parfait (0x434c50) use (R+G+B)/3 grey (not Majikoi BT.601) and scale BG sepia by v1/100.
    static constexpr int LegacyAvgGreyFlag = 0x80000, LegacySepiaScaleFlag = 0x100000;
    // Generation-specific effect kinds that do not collide with Majikoi/Aozora 0..13:
    static constexpr int AozoraZoom = 13;    // Aozora CVisual_00432030 case 0xd (0x4323b0): centered zoom v1% x v2%
    static constexpr int ParfaitBlur = 100;  // Parfait CVisual_LoadAndBlend_0042a720 case 0xa (0x42aa5d)
    static constexpr int ParfaitDusk = 101;  // Parfait CVisual_LoadAndBlend_0042a720 case 0xb (0x42ab20)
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
    int raster_type = 0; // EXE A-1 0x4bf460 (0: horizontal rows, +0xb4) vs 0x4bf5d0 (1: vertical columns, +0xc0)
    int a_amp = 0, a_freq = 0, a_speed = 0, a_ms = 0, a_easing = 0, a_serial = 0;
    int b_amp = 0, b_freq = 0, b_speed = 0, b_ms = 0, b_easing = 0, b_serial = 0;
    // 0x060 / 0x136 (Dive2 0x6380d0 / 0x631850): noise_rate % of the lines jump by up to `noise` pixels, others every frame.
    int noise = 0, noise_rate = 0, noise_ms = 0, noise_easing = 0;
};
// 0x062 / 0x138 (Dive2 0x6382f0 / 0x631ad0, draw 0x5ebc90): a sprite drawn again around itself, as 0x0fc does it with the
// whole picture. Strength x 256 / 100.
struct SpriteBlur {
    int pattern = 0, strength = 0, distance = 0, copies = 0;
    int ms = 0, easing = 0;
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
    bool linear_triangle = false; // Aozora 0x03e (0x42a090): linear triangle wave, period_ms = half cycle
    double at(int64_t elapsed_ms) const;
    bool operator==(const Pulse& o) const {
        return from == o.from && to == o.to && period_ms == o.period_ms && serial == o.serial &&
               linear_triangle == o.linear_triangle;
    }
};

struct StandState {
    int row = -1, slot = 0, fade_ms = 0;
    double opacity = 1;
    ImageEffect effect;
    int alpha_ms = 0; // time of the last opacity change by 0x13a
    int alpha_easing = 0; // its easing (see ImageLayer::fade_easing)
    int blit = 0x80;      // 0x13a's mode as a blit flag (see ImageLayer::blit)
    Pulse pulse;      // 0x13b
    Pulse rotate_cycle; // Parfait Remake 0x109: as ImageLayer::rotate_cycle
    SpriteWave wave;  // 0x134
    SpriteBlur blur;  // 0x138
    Afterimage after; // 0x139
    // 0x121's fifth argument, % (0x120: 100), kept while the slot is filled (0x44b217): the
    // sprite's depth counter +0x240 (× 256 / 100), which sets its scale (0x473a8e) and its
    // place among the stands (0x4217b2).
    int depth = 100;
    // 0x052 / 0x128 (never called by マジこい！): the depth counter moves to `depth` over
    // depth_ms (0x4771e0); 0 = at once.
    int depth_ms = 0, depth_easing = 0;
    // Aozora 0x09b / Parfait 0x045 arg2: entrance slide direction (0=fade, 1=left -50, 2=right +50, 3=bottom +200).
    int slide_mode = 0;
    // マジこい！ 0x123 into a StandPos.dat slot with column 2 set (0x44b920 / 0x422310): the
    // record is gone in the exe; the sprite glides there and is then deleted (0x479420).
    bool leaving = false;
    // The slot 0x120 / 0x121 made the sprite in, this step (until the next frame): a 0x123 of the
    // same step glides it from there (walk-ins from the off-screen slots).
    int spawn_slot = -1;
    // Parfait CObjectManager::Commit (0x4216d0): stands share priority layer 2 and sort by creation order.
    int spawn_order = 0;
};

// Per-slot stand offset from builtin 0x127 (the exe's table at 0x6286ac).
// easing: 0 linear, 1 accelerate, 2 decelerate.
struct StandOffset {
    int x = 0, y = 0, move_ms = 0, easing = 0;
    bool queued = false; // 0x127 arg 4: the move went on the stand's queue (0x478940)
};

// An image (0x044) or SPM sprite (0x045) layer. fade_ms / move_ms / scale_ms are the
// durations over which the UI animates to the current values.
struct ImageLayer {
    std::string file;
    int x = 0, y = 0, frame = 0;
    int put_x = 0, put_y = 0; // record +0x98 / +0x9c: where 0x044 / 0x045 put it, then MoveLayer's target (0x44701a)
    // Where 0x044 / 0x045 made the sprite (at 100 %, unturned); a view made later starts there, so a
    // move / scale / turn the script gives in the same step glides from it. kNoShow: not shown so
    // (a loaded save, older generations): the view starts at the current values.
    static constexpr int kNoShow = -0x7fffffff;
    int show_x = kNoShow, show_y = kNoShow;
    int sprite_serial = 0; // changes when 0x044 / 0x045 make a new sprite (the slot was empty)
    // BALDR SKY ordinary occupied ShowImage/ShowSpm (Steam 0x44/0x45 -> Dive1 table slots
    // 0x43/0x44 -> 0x626fa0/0x627150): the handler rewrites this record, but makes a sprite only
    // when the slot 0x9c9500 + layer*12 is empty; an occupied show leaves the old sprite's look
    // and state alone. This optional snapshot is that live drawable, created only on an occupied
    // re-show; later explicit layer actions write both the record and the snapshot. Not saved:
    // restore rebuilds sprites from the record (EXE 0x5b8b20 via 0x5bc260). Null for ordinary
    // shows and other profiles.
    std::shared_ptr<ImageLayer> live;
    double opacity = 1;
    int fade_ms = 0, move_ms = 0, easing = 0;
    // 0x064's easing: its time with 0x10000 accelerates, 0x20000 decelerates (sprite 0x478544
    // compares the high half to each exactly).
    int fade_easing = 0;
    // The blit flag the sprite is drawn with (+0xcc): 0x064's mode 0-6 picks 0, 0x10, 0x20, 0x80,
    // 0x100, 0x200, 0x100000 (0x448947); stands start at 0x80 (0x4217f0). Its opacity is the value.
    int blit = 0x80;
    double scale_x = 1, scale_y = 1;
    int scale_ms = 0, scale_easing = 0;
    double angle = 0;   // degrees, around the layer's position (0x055 / 0x056)
    int rotate_ms = 0, rotate_easing = 0;
    // Sprite features マジこい！ never calls (record 0x57f1a8 + 0x1c4 × layer, sprite fields):
    // 0x068 (0x448d20): moved by (dx, dy) × (BGM position - from) / (to - from) while the BGM's
    //   position (ms, 0x43c040) is past `from` (sprite +0x644-+0x650, draw 0x473790).
    int bgm_from = 0, bgm_to = 0, bgm_dx = 0, bgm_dy = 0;
    // Aozora 0x040 (CScriptObject +0x1ac..+0x1b8, draw 0x4286c0): the same move, not held to
    //   from..to (the credits of Staffroll.bin scroll with the BGM).
    bool bgm_unclamped = false;
    // Aozora 0x035 (+0x90 / +0x94, 0x429820): a drift in 1/256 px a frame; 0x036 (+0x34 / +0x30,
    //   0x4298c0): a speed ((v << 8) / 100, 1/256 px a frame) along a direction (degrees); 0x03a
    //   (+0x12c, 0x429c70): a spin in 1/65536 turn a frame. Each moves to its value over its time
    //   and is added every frame (0x42a090); the view keeps the sums.
    int drift_x = 0, drift_y = 0, drift_ms = 0;
    int speed = 0, direction = 0, speed_ms = 0;
    int spin_rate = 0, spin_ms = 0, spin_easing = 0; // Majikoi 0x056 (0x4477f0), A 0x13c (EXE A-1 0x4be870 -> 0x4ebce0 / 0x4ecba0)
    // Aozora 0x03f (+0x19c..+0x1a8, draw 0x4286c0): a parallax against the screen scroll — with
    //   an x divisor the sprite's x is base + x mul × scroll x / x div and y ignores the scroll;
    //   else with a y divisor the same down y, x ignoring the scroll.
    int par_div_x = 0, par_div_y = 0, par_mul_x = 0, par_mul_y = 0;
    // Aozora 0x038 (0x429ae0, update +0xec..+0x100): the scale goes linearly from what it was to
    //   the new one over `bounce_frames` and back, for ever.
    int bounce_frames = 0, bounce_serial = 0;
    double bounce_from_x = 1, bounce_from_y = 1, bounce_to_x = 1, bounce_to_y = 1;
    // Aozora 0x065 (CVisual 0x432030): drawn into the background picture, under every sprite.
    bool bg_overlay = false;
    // 0x069: +0x65a, the sprite's update leaves its counters +0x2cc / +0x2e8 alone (0x4730xx).
    bool hold_counters = false;
    // 0x06a (0x448d80): +0x154 flip bits, 0x10000000 across (arg 1), 0x20000000 up-down (arg 2).
    int flip_bits = 0;
    // 0x06b (0x448dd0): +0x654 / +0x655, the sprite tiled across / down the screen: drawn from
    //   ((x + 10000000) % width) - width over the screen size + 2 widths.
    bool tile_x = false, tile_y = false;
    // 0x066 (0x448bb0): the sprite shows only inside this rectangle of the screen (left, top, right, bottom; counters
    //   +0x5c4 .. +0x618, read by 0x421630). All 0: everywhere.
    int args066[4] = {0, 0, 0, 0};
    int clip_ms = 0, clip_easing = 0;
    // 0x067 (0x448cd0): kept as the exe's record does; what the sprite does with them (+0xec-+0xf8) is not read.
    int args067[4] = {100, 100, 100, 100};
    // 0x057: the rotation goes from one angle to the other and back every `time`, for ever (counter
    // +0x304 in mode 4, 0x4774a0; it writes the plain angle's counter every frame, 0x4728cf).
    Pulse rotate_cycle; // degrees; period 0 = the plain angle above
    // Centre of scale and rotation, from the layer's top-left (0x082); the exe's -999999 (also
    // the default) is the middle of the picture.
    int center_x = -999999, center_y = -999999;
    double yaw = 0, pitch = 0; // 3D turn in degrees (0x058), drawn flat: width × |cos yaw|, height × |cos pitch|
    int turn_ms = 0;
    ImageEffect effect;
    // The sprite flags of 0x044 (argument 4) / 0x045 (argument 5), changed by 0x06d (exe sprite
    // +0x150): 0x80 / 0x02 / 0x40 / 0x01 put the sprite above the others (draw order 0x47fbc0,
    // Game::layer_z), 0x80 / 0x02 / 0x40 / 0x20 its draw group (+0x94, 0x47208b), 0x80 / 0x40
    // keep it out of the camera's zoom (0x4739ea), 0x100 starts an animation at a random frame,
    // 0x400 plays it once.
    int flags = 0;
    // The flags the sprite was made with, once 0x06d has changed `flags` (-1: the same): the draw
    // order (+0x98, 0x47fbc0) and group (+0x94, 0x471f70) are set only by the sprite's ctor, 0x06d
    // writes only the flag bits (+0x150). Not saved: loading makes the sprites again from the
    // record's flags.
    int order_flags = -1;
    int sort_flags() const { return order_flags >= 0 ? order_flags : flags; }
    Pulse pulse; // 0x065 (stands: 0x13b)
    // 0x054: the scale goes from (sx0, sy0) to (sx, sy) and back every `time`, for ever (both
    // scale counters in mode 4, 0x4770b0); period 0 = the plain scale above.
    Pulse scale_pulse_x, scale_pulse_y;
    // 0x05b with time 0 (record 0x57f270-0x57f278): the endless shake, rebuilt on load (0x4551e0).
    bool shake_endless = false;
    int shake_flags = 0, shake_amp = 0, shake_period = 0;
    SpriteWave wave; // 0x05c (stands: 0x134)
    SpriteBlur blur;
    int cut[4] = {0, 0, 0, 0}; // 0x04b: only this rectangle of the picture (left, top, right, bottom), put at the layer's place
    Afterimage after; // Majikoi A 0x149 (EXE A-1 0x4bfb60 -> 0x4e9130 / 0x4ed160)
    int value081_a = 0, value081_b = 0; // 0x081 (sprite +0x158 / +0x15c): added to the position (0x4737ca)
    int depth = 100; // stands: StandState::depth
    int depth_ms = 0, depth_easing = 0; // 0x128
    int spawn_order = 0; // stands: StandState::spawn_order (Parfait CObjectManager draw order)
    std::string mask_file;  // Aozora / Parfait: .fil or -msk.bmp alpha mask
    std::string patch_file; // Aozora: keyed BMP expression patch on a stand
    int patch_x = 0, patch_y = 0;
    int fill_w = 0, fill_h = 0; // Aozora 0x031: solid rectangle layer
    std::string text, text_font; // BALDR SKY 0x047, Parfait Remake 0x140: a line of text in a font of the game, in fill_color
    int text_gap = 0;            // BALDR SKY: that many pixels more after each letter
    // Aozora .ani sprites run their animation (CScriptObject +0x3c ticks, wrapping at the
    // animation's length, 0x42a090): the frames since it was shown; -1 = its first frame.
    int ani_ticks = -1;
    int step = -1; // Parfait Remake 0x13f: the one step of the animation that shows, -1 = it runs
    uint32_t fill_color = 0;

    bool is_spm() const;
    bool is_nmv() const;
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
    // Aozora's backlog line (CBackLog +0x6c / +0x70): the speaker's Char.dat row for its colour and
    // the face shown with the message (Stand.dat row or file); filled by add_history.
    int char_id = -1, face_row = -1;
    std::string face_file;
};

// SystemVoice: System.pac SystemVoice*.ogg (0x01e), name without extension. BgmVolume / Bgm2Volume /
// SeVolume: fade playing channel volume over fade_ms. Bgm2: second BGM/ambient layer (Aozora/Parfait).
enum class AudioKind { Bgm, Bgm2, Se, Voice, SystemVoice, SystemSe, BgmVolume, Bgm2Volume, SeVolume, BgmPause, BgmResume };

// has_name false means stop. BGM uses channel for the Bgm.dat row. Volume is 0..100.
struct AudioRequest {
    AudioKind kind = AudioKind::Se;
    int channel = 0;
    bool has_name = false;
    std::string name;
    int volume = 100;
    bool loop = false;
    int fade_ms = 0;
    int pitch = 100; // SE frequency %: the buffer's rate × pitch / 100 (CSE 0x420770)
    int voice_char = -1; // Voice: the message's Char.dat row (0x46c3b0, message +0x1c8)
    bool if_idle = false; // SE: only when the channel plays nothing (Aozora 0x0bc, 0x41e790)
    bool auto_only = false; // SE stop -1: only the sounds without a channel (0x17b, Parfait 0x065)
    // Bgm / Bgm2: play the current track again from the start (Parfait 0x070 / 0x071: CWave +0x14
    // 0x430000 stops it and plays from position 0); nothing when no track is set.
    bool restart = false;
    bool skip_intro = false; // Bgm/Bgm2: start from loop_start sample instead of 0
    int start_volume = 0;    // Fade-in start volume 0..100
};

struct StandShake {
    int slot = 0, ms = 0, amp_x = 0, amp_y = 0, period_ms = 16; // ms 0 = until stopped
    // マジこい！ 0x131 / 0x05b (0x44cc30 / 0x447de0 -> 0x477b90): (slot, time, flags, amplitude,
    // period, queued, wait), times in frames (time 0 = endless). Game::step_sprite_shake.
    bool exe_model = false;
    int frames = 0, flags = 0, amp = 0, period_frames = 1;
    bool queued = false; // argument 6: behind the sprite's queued actions (type 0x15)
    // Aozora 0x09e / 0x09f / 0x0a0: the stand's per-frame motion table (CStand states 6 / 7 / 8,
    // 0x42e3af / 0x42e3fc / 0x42e419): 6 jump, 7 nod, 8 sideways shake.
    int aozora_motion = 0;
    // Aozora 0x03b (CScriptObject_00429d00): layer shake with linear decay and phase step 0x200.
    bool aozora_layer_shake = false;
};

struct ScreenShake {
    int ms = 0, amp_x = 0, amp_y = 0, period_ms = 16;
    int flags = 0x3000;
    // マジこい！ 0x0f5 (0x443f70 -> 0x433810): (time, flags, amplitude, period, wait). frames =
    // time in frames (0 = endless), period in frames (at least 1); flags as passed, with 0x3000
    // added when neither bit is set (0x43381f): 0x1000 shakes the world picture (0x57eed8 /
    // 0x57eed4), 0x2000 the message window's group 0x10 (0x57eed0 / 0x57eecc). Game::step_shake.
    bool exe_model = false;
    int frames = 0, amp = 0, period_frames = 1;
    // Aozora 0x091 (CMain_0041dc70 → update 0x410af0): (time, amplitude, flags, wait); frames =
    // time × 3 / 5 (0 = endless), the amplitude falling linearly to 0 over them; flags with 0x18
    // added when neither bit is set: 1 random, 2 sideways, else up-down; 8 moves the world
    // (background and stands), 0x10 the message window and its text. Game::step_aozora_shake.
    bool aozora_model = false;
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

// Erases the entries of a map or set for which `gone` is true.
template <class Container, class Test>
void erase_where(Container& from, Test gone) {
    for (auto it = from.begin(); it != from.end();) it = gone(*it) ? from.erase(it) : std::next(it);
}

// Parfait Remake's planes (0x1a2-0x1a9): pictures of their own over the first one, for a split screen. Their stands, layers
// and groups are among the scene's, numbered from plane x kPlaneStep on; a plane's background is a layer there.
constexpr int kPlaneStep = 1000000, kPlaneBackground = 850000;
struct Plane {
    int background_row = -1;
    bool hidden = false;
    double x = 0, y = 0; // where it lies (0x1a6)
    int move_ms = 0, move_easing = 0;
    double dx = 0, dy = 0; // its own scroll
    int scroll_ms = 0, scroll_easing = 0;
};

// The whole picture (background, stands, layers): zoom around (cx, cy) (0x0ff), 3D turn (0x101)
// and offset (0x105); the background alone: zoom (0x0b0). Each with the time of its last change.
struct ScreenView {
    double zoom_x = 1, zoom_y = 1, cx = ScreenSize::w / 2, cy = ScreenSize::h / 2;
    int zoom_ms = 0, zoom_easing = 0;
    // BALDR SKY Steam 0x0ff: every call restarts the four zoom/centre counters
    // from their current values (Dive1 0x5c26d0 -> 0x4550e0/0x432520/0x429f00),
    // including a repeated target; the serial tells Game::present to do the same.
    int64_t zoom_serial = 0;
    double yaw = 0, pitch = 0;
    int turn_ms = 0;
    double dx = 0, dy = 0;
    int scroll_ms = 0, scroll_easing = 0;
    double bg_zoom_x = 1, bg_zoom_y = 1, bg_cx = ScreenSize::w / 2, bg_cy = ScreenSize::h / 2; // the background alone (0x0b0)
    int bg_zoom_ms = 0;
    // 0x0f1 (darken), 0x0f2 (white), 0x0f3 (multiply RGB), 0x0f4 (add RGB) — screen effects.
    double white = 0;
    int white_ms = 0, white_easing = 0;
    double darken = 1; // 1 = normal, 0 = black (0x0f1, blit 0x10)
    int darken_ms = 0, darken_easing = 0;
    int mul_r = 255, mul_g = 255, mul_b = 255, mul_ms = 0, mul_easing = 0; // 0x0f3
    int add_r = 0, add_g = 0, add_b = 0, add_ms = 0, add_easing = 0;       // 0x0f4
    double roll = 0;                                                       // 0x109
    int roll_ms = 0;
    // 0x107 CSpeedLineManager / 0x108 CRadialLineManager: the arguments the dispatcher passes on
    // (0x107: script args 0, 1, 3, 4, 5, 7, 8, 9 and wait 10, 0x444350 -> 0x4357c0, kept at
    // 0x632414-0x63242c; 0x108: args 0-6 and 8-11 and wait 12, 0x4443f0 -> 0x435900, kept at
    // 0x632430-0x632450). The lines themselves (SpeedLine.spm / RadialLine.spm objects spawned with
    // the LCG, 0x4847d0 / 0x485bc0) are not drawn yet: マジこい！ never calls either builtin.
    std::vector<int> speed_line_args, radial_line_args;
    int radial_line_serial = 0; // each 0x108 call
    int speed_line_serial = 0;  // each 0x107 call
    // 0x0b2: the background sprite's blit flag (0 until 0x0b2 makes it 0x10, colour × value;
    // a new background resets it, 0x4500e1) and its value 0-1 over its time and easing.
    int bg_blit = 0;
    double bg_value = 1;
    int bg_value_ms = 0, bg_value_easing = 0;
    // Parfait Remake 0x07e: where the background picture is put, the rest staying.
    double bg_x = 0, bg_y = 0;
    int bg_move_ms = 0, bg_move_easing = 0;
    // Where a scroll / the background's zoom was put at once since the last frame: one that takes
    // time and comes after it in the same step starts from there.
    bool scroll_put = false, bg_zoom_put = false;
    double scroll_put_x = 0, scroll_put_y = 0, bg_zoom_put_x = 1, bg_zoom_put_y = 1;
    // Aozora 0x06c (0x416600) & Parfait 0x02c (0x416db0): continuous brightness 0..200 (100 = normal,
    // <100 darken rgb * b/100, >100 whiten lerp(rgb, 255, (b-100)/100)) affecting BG and stands.
    double legacy_brightness = 100.0;
    int legacy_brightness_ms = 0, legacy_brightness_easing = 0;
    // 0x0f6: rows of the picture swaying sideways (0x4338d0: counters +0x370 amplitude px and
    // +0x38c speed, +0x3a8 frequency at once), over its time and easing.
    int wave_amp = 0, wave_freq = 0, wave_speed = 0;
    int wave_ms = 0, wave_easing = 0;
    // 0x0f8: the rows taken from source rows moved up / down (0x433cd0: counters +0x3f0 amplitude
    // px and +0x40c speed, +0x428 frequency at once; drawn by surface 0x510700 as its second wave).
    int vwave_amp = 0, vwave_freq = 0, vwave_speed = 0;
    int vwave_ms = 0, vwave_easing = 0;
    // 0x0f7 / 0x0f9: the same two waves for the picture's columns, after its rows (0x47d540: surface +0xac, 0x50ffc0;
    // counters +0x3b0 and +0x430). 0x0fa / 0x0fb: rate % of the rows / columns jump by up to that many pixels (+0x470, +0x4a8).
    struct ColumnWave {
        int amp = 0, freq = 0, speed = 0, ms = 0, easing = 0;
    } col_wave, col_vwave;
    struct Noise {
        int value = 0, rate = 0, ms = 0, easing = 0;
    } row_noise, col_noise;
    // 0x0fc: copies of the picture shifted along a pattern's directions (0x4344d0: +0x4e0 pattern
    // at once, counters +0x4e4 strength %, +0x500 distance px, +0x51c copies), over time / easing.
    int blur_pattern = 0, blur_strength = 0, blur_distance = 0, blur_copies = 0;
    int blur_ms = 0, blur_easing = 0;
    // 0x102 (0x4351b0 / 0x47d728): persistent feedback trail buffer when trail_alpha < 256
    // (alpha = a <= 0 ? 256 : 256 / (a + 1); zoom >= -24, speed <= 0x1800, angle in 1/65536 turns).
    int trail_alpha = 256, trail_zoom = 0, trail_speed = 0, trail_angle = 0;
    int trail_ms = 0, trail_easing = 0;
    // BALDR SKY Steam 0x106 (Dive1 0x5ebfa0 -> 0x5c3310, screen effect type 0x11): persistent
    // mosaic level over its time and easing (arg0's 0x10000 / 0x20000 bits). The current
    // animated level is the game's ScreenTweens mosaic tween (game.h); mosaic_serial
    // increments on every call so a same-level re-call still restarts the tween from the
    // current value, as the exe starters do. The renderer gates on the animated level
    // > 0 and divides both dimensions by level + 1 (Dive1 0x5c98f1..0x5c992a).
    int mosaic_level = 0, mosaic_ms = 0, mosaic_easing = 0;
    int64_t mosaic_serial = 0;
};

// A queued sprite action (exe sprite FIFO queue +0x110, 0x4792a0 / 0x479320 → 0x47a180), used when
// the `queued` argument of 0x064 / 0x065 / 0x130 / 0x13a / 0x13b is non-zero.
struct QueuedSpriteAction {
    enum class Kind { Clear, Fade, Pulse, Swing, Move, Scale, Rotate, Turn, Remove, Shake, Spin, Afterimage, RotateCycle, Clip };
    bool is_stand = false;
    int target = 0; // stand slot or image layer id
    Kind kind = Kind::Clear;
    double opacity = 1;
    int ms = 0, easing = 0, blit = 0x80;
    Pulse pulse;
    Turn3d turn;
    Afterimage after; // Majikoi A 0x149 (EXE A-1 0x4ed160, queue action 0x1b)
    int move_x = 0, move_y = 0; // Move: the stand's offset from its StandPos.dat place (0x127), a layer's place (0x04f)
    double a = 0, b = 0;        // Scale: x / y (0x053); Rotate: degrees (0x055); Turn: yaw / pitch (0x058)
    int clip[4] = {0, 0, 0, 0}; // Clip (0x066)
    // Not queued (layers): the sprite's queue is applied at once (0x475c50), then this starts now
    // from where the sprite is; kept in order with the queued ones of the same step.
    bool now = false;
    int shake_frames = 0, shake_flags = 0, shake_amp = 0, shake_period = 1; // Shake (0x131 / 0x05b)
    // Queued Fade / Pulse / Swing: the record takes the new value at once (2013 main.bin 0x5a31c3, 0x5a31ed), the
    // sprite keeps these until the action's turn comes.
    double old_opacity = 1;
    int old_blit = 0x80;
    Pulse old_pulse;
    Turn3d old_turn;
    bool had_turn = false;
};

// What the script has put on screen, independent of any UI toolkit.
class SceneState {
public:
    int background_row = -1;
    ImageEffect background_effect;
    // Aozora 0x063 (CVisual::Init 0x4325d0): raw effect & 0x7c0000 -> SpotB.png / SpotW.png / Cinema.png overlay.
    int background_spot = 0;
    // Aozora 0x065 (CMain_0041cda0 -> CVisual_00432030): up to 16 overlays composited into the background.
    struct BgOverlay {
        std::string file;
        int x = 0, y = 0;
    };
    std::vector<BgOverlay> bg_overlays;
    std::map<int, StandState> stands;          // slot → stand
    std::map<int, StandOffset> stand_offsets;  // slot → offset from StandPos.dat (0x127)
    int stand_hide_ms = 0;                     // fade-out for stands removed since the last render
    std::map<int, int> stand_hide_slides;      // 0x122 arg 1 per slot (-1: all): the slide-out (0x4220b0)
    // CVisual +0x660: the background object has run its update once (0x423bb0); until then
    // stands change at once (0x454c70).
    bool background_drawn = false;
    std::map<int, std::pair<double, int>> stand_rotations; // slot → (angle°, ms)
    struct StandScale { double x = 1, y = 1; int ms = 0; };
    std::map<int, StandScale> stand_scales; // Majikoi 0x129
    std::vector<StandShake> stand_shakes;      // started since the last render
    std::vector<std::pair<int, int>> stand_swaps; // 0x123: slots whose sprites swapped since the last render
    // 0x127 with time 0 and not queued since the last render, in order: (slot, x, y). The exe moves
    // the sprite at once (0x476340 with 0 frames), so a 0x123 glide in the same step starts there.
    std::vector<std::tuple<int, int, int>> stand_offset_snaps;
    struct LoopingSe {
        std::string name;
        int volume;
        int pitch; // % (100 = native); only ever set from a PlaySe pitch argument
        // Defensive ceiling for persisted pitch: observed script values are
        // 10..140, and the mixer advances step_ per output sample, so an
        // unbounded percent could make playback spin. 1000% (10x) is generous
        // headroom that keeps saved values always restorable.
        static constexpr int kMaxPitch = 1000;
    };
    static constexpr int LoopVoice = 500; // channels from here on: the looping voice of each character (BALDR SKY 0x195)
    std::map<int, LoopingSe> looping_se; // channel → looping sound kept for saves
    std::map<int, Turn3d> stand_turns;         // slot → 3D turn (0x12e)
    int next_sprite_serial = 0; // ImageLayer::sprite_serial
    int stand_spawn_serial = 0; // StandState::spawn_order (Parfait CObjectManager creation order)
    std::vector<StandShake> layer_shakes;      // 0x05b, slot = image layer; started since the last render
    std::vector<QueuedSpriteAction> queued_actions; // queued=1 actions of 0x064/0x065/0x130/0x13a/0x13b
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
    // Parfait: a day effect (0x019) outside System.bin sets CMain +0xcc; the first message after
    // it (state 4) autosaves while playing (0x41a2b0, 0x41e9d0).
    bool autosave_at_message = false;
    std::string speaker;
    int speaker_char = -1;    // 0x159 arg 0: Char.dat row whose FontColor the message is drawn in
    int save_char = -1;       // 0x016 ([0x6323d8]): the character whose FontColor colours the save comment
    MessageText message;
    int face_row = -1;          // Stand.dat row whose face goes in the window (-1 = none)
    std::string face_file;      // Face.pac file from an inline @H code; overrides face_row
    bool message_was_read = false;
    int message_serial = 0;     // bumped whenever message is replaced (the UI restarts typing)

    std::vector<Choice> choices;
    std::set<int> buttons;      // image layers registered as clickable (0x06c) for 0x0ab
    // Aozora 0x042 (CMain_0041bf50): +0x1cc clickable flag, +0x1d4 save-choice-point flag.
    // Majikoi 0x06c (0x448e10): +0xe0 clickable, +0x657 pixel_hit, +0x658 save point; S 0x146
    // (0x5885d0): +0x178 clickable, +0x27d7 pixel_hit (its transparent pixels do not count, 0x4f5440).
    struct ButtonMeta {
        bool clickable = true;
        bool save_point = false;
        bool pixel_hit = false;
    };
    std::map<int, ButtonMeta> button_meta;
    // 0x0ab (function, first button, cancel, time, keys; 0x44afe0): the function of the current
    // file run at once on (0 hover on / 1 hover off / 2 click / 3 cancel / 4 time out / 5, 6
    // wheel, layer) ([0x632274], -1 none); a right click cancels with -1 when the 3rd argument is
    // set and the menus are off (+0x118, 0x462152).
    int button_function = -1;
    bool button_exit = false; // Parfait Remake 0x067: that function ends the wait, giving button_exit_value
    int button_exit_value = -1;
    int plane = 0;                            // Parfait Remake 0x1a2: the plane the script draws on
    std::map<int, Plane> planes;              // number 0 only once it has moved
    std::map<int, std::string> script_tables; // Parfait Remake 0x026: tables of the scripts' own
    bool button_cancel = false;
    // RunChoice's first argument (0x44ae40: [0x632460] = arg & 0xff): the cancel button takes the
    // menu with R0 = -1 (0x463fb0 state 2).
    bool choice_cancel = false;
    int choice_default = 0; // RunChoice arg 1: the slot the keys start from ([0x632458] → +0x1cc)
    // The backlog's lines, newest last. The exe keeps [0x632878] of them (200, set at 0x4084ce) and
    // drops the oldest when a line is added past that (0x43b58a).
    // Parfait keeps 64 (0x41b050: `while (0x40 < count)` frees the oldest; saves hold 64).
    static inline size_t HistoryLimit = 200; // set per game by Engine::open
    std::vector<HistoryEntry> history;
    void add_history(HistoryEntry entry) {
        if (entry.char_id < 0) entry.char_id = speaker_char;
        if (entry.face_row < 0 && entry.face_file.empty()) entry.face_row = face_row, entry.face_file = face_file;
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
        TransitionMosaic = 8, TransitionTurn = 9, TransitionRuleCross = 10,
        TransitionTiles = 12, // Platinum 0x22 / 0x23 (10 and 11 are the blends of game.h)
        TransitionCells = 13  // BALDR FORCE 0x36 - 0x39: transition_dir 0 lozenges from the left, 1 hexagons in any order
    };
    // transition_dir is also CWaveFade's first argument / CScrollCrossFade's direction of the new
    // picture, transition_arg2 the second / the direction of the old one.
    int transition_kind = 0, transition_mode = 0, transition_dir = 0, transition_arg2 = 0, transition_easing = 0;
    // CFade's zoom (0x0c3 / 0x0c4): size in 1/256 (sx% × 256 / 100, ctor 0x495840) and centre.
    int transition_zoom_x = 256, transition_zoom_y = 256, transition_cx = 0, transition_cy = 0;
    int transition_zoom2_x = 256, transition_zoom2_y = 256, transition_cx2 = 400, transition_cy2 = 300; // Aozora 0x074 / 0x07b
    int transition_angle = 0, transition_angle2 = 0; // Aozora 0x075-0x07b: CFade / CCrossFade turn, 1/65536 of a turn
    bool transition_closes = false;
    std::optional<ScreenShake> screen_shake;
    // 0x433810 keeps the last 0x0f5's flags, endless amplitude (0 unless its time was 0) and period
    // frames at 0x6322e8 / 0x6322ec / 0x6322f0; a load starts that shake again (0x452068).
    int shake_flags = 0, shake_amp = 0, shake_period = 0;
    ScreenView screen;
    bool menus_enabled = true;       // 0x013 / 0x014: right-click menu, bars and shortcut keys
    std::set<int> hidden_faces;      // Parfait Remake 0x13c / 0x13b: characters without a face in the window, -1 = all
    bool cursor_hidden = false;      // Majikoi 0x012/0x011, Aozora 0x010/0x00f (0x4252c0/0x4252b0), Parfait 0x009/0x008
    int line_voice_volume = 100;                                  // Fossette 0x0ca: the voices' volume, percent
    int plain_x = 20, plain_y = 200, plain_width = 760;           // Fossette 0x0b7: the text's place without a window
    bool backlog_face_hidden = false; // Aozora 0x02e/0x02d: DAT_00a8641c (0x41c9e0: suppress face icon in backlog)
    // Aozora 0x04b (0x41c130): every sprite's +0x1dc and every emitter's +0x1c4 — their frame
    // stops (0x42a090 / 0x42abf0 return at once).
    bool sprites_paused = false;
    bool all_text_read = false;  // 0x02b / 0x02a: every line counts as read (skip goes through)
    bool stop_auto = false, stop_skip = false; // 0x023 / 0x025 (Aozora 0x021 stops both), for the UI to act on and reset
    bool stop_next_choice = false;             // Aozora 0x022 (CMain_0041b2a0): force-stop next-choice jump
    std::string movie_file;      // 0x00e: Movie folder file, while WaitKind::Movie
    int movie_volume = 100;
    int movie_start_ms = 0;      // Aozora 0x00c / Parfait 0x005 arg 2: initial seek position (ms)
    bool curtain_closed = false; // 0x6311b8: closed (0x0bb, 0x0d7 …) until a transition opens it or a background is set; saved
    // 0x57ee49: the screen is covered (a closing transition ended) until an opening one starts with
    // a background; drawn as the curtain and keeps stands still (0x454c70).
    bool screen_covered = false;
    uint32_t curtain_color = 0;  // its colour, 0xRRGGBB (exe 0x632160: black, or white for 0x0bd, 0x0c4 …)
    // Skip and Ctrl do not fast-forward while either is set (exe 0x4272ef): 0x029 / 0x028
    // (0x6311ba), and a skip jump 0x027 / 0x026 (0x6311b9).
    bool no_fast_forward = false, skip_jump = false;
    int skip_jump_func = -1;     // 0x027: target function in current script when skip is pressed (-1 = none)
    bool parfait_staff_lock = false;  // Parfait sys_vars[21] (DAT_00e99504): blocks skip/instant-transition, click jumps to label 4
    bool parfait_ending_skip = false; // Parfait sys_vars[23] (DAT_00e9950c): click jumps to label 1
    std::string system_table;    // 0x000: another System.dat to load (the engine takes and clears it)
    std::string event_name;      // Parfait Remake 0x053: the running event's title, for the save list
    std::string save_caption;    // 0x021: a slot's text without message window or choices (0x630cb8)
    int event_id = -1;           // Aozora 0x016 (DAT_00a86410) / Parfait 0x056 (DAT_00e99450): current Event.dat row
    int date_month = 0, date_day = 0, date_weekday = 0; // 0x01a: the story's date (0x6323cc …), weekday 0-6
    bool day_window_visible = false; // 0x01b / 0x01c (Majikoi/Aozora) & 0x017 / 0x018 (Parfait): CDayWindow HUD
    std::string info_message;        // Aozora 0x01f: CInfoMessage banner text
    int info_message_color = 0;      // 0 = green/cyan, non-zero = amber/red
    int info_message_serial = 0;     // bumped whenever a new CInfoMessage is triggered
    // Aozora 0x015 (CMessageBox, 0x41f500) and Baldr Sky / マジこい！ generation 0x015
    // (CMessageBox, 0x467790, builtin 0x5f388e -> 0x5f0260): the notice box text; the script
    // waits (state 0x800000 / wait 0x80000) until a click closes it.  Aozora draws MessageBox.png;
    // Baldr Sky draws the tiled InfoWindow.spm panel with System14 yellow text in draw_overlay().
    std::string info_box;
    // Aozora 0x061 / 0x062 (CHelpChip / CEventInfo 0x481f9c, init 0x40acf0): event summary panel.
    int aozora_event_chip = -1;
    int aozora_event_chip_x = 0, aozora_event_chip_y = 0;
    std::map<int, std::vector<int>> object_groups; // 0x090 / 0x091: CScriptObjectGroup -> layer ids

    // Aozora CScriptObjectSet (0x04e makes, 0x04f removes; vtable 0x4821dc, init 0x42a6b0,
    // update 0x42abf0): an emitter of CScriptObject sprites of one .ani (rain, sea light).
    // Ranges are picked with rand() for each sprite; Game::step_particles runs them.
    struct ParticleSet {
        std::string file;              // the .ani
        int anim_min = 0, anim_max = 0, flags = 0;
        int interval_min = -1, interval_max = -1; // 0x050: frames between sprites
        int interval_serial = 0;
        int alive[4] = {-100 * 256, -100 * 256, (ScreenSize::width + 100) * 256, (ScreenSize::height + 100) * 256}; // 0x051, 1/256 px
        int spawn[4] = {0, 0, ScreenSize::width, ScreenSize::height};      // 0x052: x0, y0, x1, y1
        int vel_frames = 0, vel_to[4] = {};   // 0x05b: speed min / max, direction min / max (degrees)
        int vel_serial = 0;
        int scale[4] = {0x100, 0x100, 0x100, 0x100}; // 0x05a: % x min / max, y min / max (y < 0: as x)
        int rot_min = 0, rot_max = 0;         // 0x053: degrees
        int spin_frames = 0, spin_to[2] = {}; // 0x05c: 1/65536 turn a frame, min / max
        int spin_serial = 0;
        int blit = 0, value = 0;              // 0x05d: blit flag and value × 256 / 100
        int fade_frames = 0, fade_serial = 0;
        // Majikoi A CScriptObjectGroup (0x17a..0x187, EXE A-1 0x4c1ca0..0x4c2db0, vtable 0x6062ac):
        // handlers pre-convert speed/scale to 1/256 and angle/spin to 1/65536 turn, and step via exe_trig().
        bool exe_units = false;
        bool rot_link = false; // 0x186 (EXE A-1 0x4c2ce0, +0x24d -> CScriptObject +0x27ed)
        int shake_flags = 0, shake_amp = 0, shake_period = 1; // 0x184 (EXE A-1 0x4c2a70)
        int serial = 0;                       // a new set (0x04e on an empty slot; 0x17a always)
    };
    std::map<int, ParticleSet> particle_sets;
    int particle_serial = 0;

    // Parfait (2005) 0x01c / 0x01d effect objects (Staff.ani, Cast.ani, StaffTitle.ani, StaffGiga.ani,
    // Ending10.ani, TitleSnow.ani, YuiPiano.bmp).
    struct ParfaitEffect {
        int slot = 0;
        int type = 0;
        int args[8] = {};
        int serial = 0;
    };
    std::map<int, ParfaitEffect> parfait_effects;
    int parfait_effect_serial = 0;
    bool snowing = false; // Platinum 0x01 / 0x02

    // BALDR FORCE 0x4d ...: the boxes texts stand in; the one written last has `message`, the others keep theirs.
    struct TextWindow {
        int kind = 0; // 0 a frame and a ground, 1 a ground, 2 / 3 nothing (3: the rows are centred)
        int box[4] = {}; // left, top, right, bottom
        int speaker = -1;
        std::string name, source;
    };
    std::map<int, TextWindow> text_windows;
    int text_window = 0;
    std::map<int, std::string> effect_files; // of parfait_effects
    std::string question;                    // BALDR FORCE 0x18

    // BALDR FORCE 0x0f ... 0x17: the terminal of the army's database (DatabaseInfo.dat).
    struct Database {
        bool open = false;
        std::vector<int> entries; // rows of the table; 100 is the way out
        int level = 0;            // how many of a row's pages may be read
        int chosen = -1, page = -1;
        int picture = -1;         // over all of it
        int prompt = 0;           // the key: 1 asked for, 2 it is right, 3 it is wrong
        int serial = 0;           // of what changed last
    } database;

    // Parfait (2005) 0x00c CSelectMap (0x4239f0 / 0x41eec0): 4 diamond map slots (day events or route choice).
    struct ParfaitMapSlot {
        int slot_event = -1;     // +0x1c: base event id (or 0..3 in route mode)
        int display_event = -1;  // +0x6c: displayed event id (after cond 5 substitute or 0xd4..0xde)
        int result_value = 0;    // value returned to ScriptVm::resume()
        int char0 = -1, char1 = -1;
        bool enabled = false;    // +0x68: clickable (false = darkened blit 0x10 alpha 0x60, click SE 3)
        bool seen = false;       // status 2/3 or route mode: show title tooltip on hover (0x41f660)
        std::string title;
    };
    std::vector<ParfaitMapSlot> parfait_map_slots;
    bool in_select_map = false;
    bool quit_requested = false; // MajikoiS 0x002(0) (EXE 0x569c50): immediate quit after exit skit or setup

    void clear_message();
    void reset();
};

} // namespace nexas
