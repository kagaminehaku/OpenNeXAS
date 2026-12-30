#pragma once

#include "audio_mixer.h"
#include "draw.h"
#include "engine.h"
#include "movie.h"
#include "settings.h"
#include "text_layout.h"

#include <algorithm>
#include <atomic>
#include <functional>
#include <future>
#include <map>
#include <set>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace nexas {

// A value animated over time: from → to between start and start + ms.
struct Tween {
    double from = 0, to = 0;
    int64_t start = 0;
    int ms = 0;
    int easing = 0; // 0 linear, 1 accelerate (quadratic in), 2 decelerate (quadratic out)

    double at(int64_t now) const;
    void set(double v) { from = to = v; ms = 0; }
    void go(double target, int64_t now, int duration, int ease = 0);
    bool done(int64_t now) const { return ms <= 0 || now >= start + ms; }
};

class GameScreen; // engine screens: save/load, config, extras (game_ui.cpp)
class ScrollBar;  // the exe's scroll bar (game_ui.cpp)
class ConfirmWindow; // the exe's confirmation window (game_ui.cpp)
struct ConfirmWindowDeleter {
    void operator()(ConfirmWindow* w) const;
};

// The value of an exe counter in mode 4 (vtable 0x551808, 0x41e15f) at pos of frames: from at 0,
// to at half way, along the exe's cos table: to - (to - from) × (cos × frames / 1024 + frames) /
// (2 × frames). The counter's pos wraps to 0 at frames (0x41def3).
int counter_cos(int pos, int frames, int from, int to);

// BALDR SKY Steam 0x106 mosaic (Dive1 0x5ebfa0 -> 0x5c3310, renderer 0x5c98f1): in place
// on a BGRA buffer, downscale to w / (level + 1) by h / (level + 1) and stretch back
// (stretch sampling: pixel i from source i * src / dst). level <= 0 leaves it unchanged.
void mosaic_blend_level(uint8_t* dst, int w, int h, int level);

// The interface colours (0x4022c7): 21 colours at 0x57ee70, colour i from System.dat columns
// 361 + 3i, 362 + 3i, 363 + 3i (red, green, blue) as 0xRRGGBB.
uint32_t ui_colour(const GameProfile& p, int i);

// The glow colour of a hovered save slot or choice (0x460bb0, 0x4636e3): the pulse counter (mode
// 4, 64 frames) taken from `on` (the hover counter's value, 0..256) at pulse 0 to 0 half way,
// times interface colour 0 (columns 361-363) / 255, each channel's low byte.
uint32_t glow_colour(const GameProfile& p, int on, int pulse);

class Game;
class OwnUi; // ui/own_ui.h
class PlatinumUi; // games/platinum/platinum_ui.h
class ForceUi;    // games/force/force_ui.h

// メニューの演出速度 ([0x632ac8], config row 95, 0-32, 16 at start, 0x4080c6): the system objects'
// counters run over 32 - it frames or a share of that (bars, backlog, backdrop, save list, config,
// extras, choices, info line). Game keeps it from the settings.
int menu_speed();
void set_menu_speed(int speed);
// max(1, (32 - [0x632ac8]) × num / den)
inline int menu_frames(int num, int den) { return std::max(1, (32 - menu_speed()) * num / den); }

// A CButton (ctor 0x458a90, update 0x459110, draw 0x459410, hit test 0x459a20): its row's three
// pictures — column 3 (`on`: shown while its setting holds the button's value, or always when it
// has no setting), column 4 (`off`: while the setting holds another value) and column 5 (`over`:
// under the pointer) — with the hover counter +0x100 (8 frames, 0 → 256, up while +0x15c is set,
// else down) and the pulse +0x11c (mode 4, 64 frames), both moved once a frame while shown.
struct ExeButton {
    int on = -1, off = -1, over = -1;
    bool hovered = false;
    int hover = 0, pulse = 0;

    static ExeButton of(const Json& def);
    void step() {
        hover = std::clamp(hover + (hovered ? 1 : -1), 0, 8);
        pulse = (pulse + 1) % 64;
    }
    int hover_value() const { return 256 * hover / 8; }

    // At (x, y) with the owner's alpha a (0..256). Under 256 the picture alone at a (blit 0x80);
    // at 256 the picture, then `over` at the hover counter's alpha, or without `over` the picture
    // again added in the glow colour (blit 0x2000).
    void draw(Game& g, DrawList& list, double x, double y, bool selected, int a) const;

    // Inside `over`'s rectangle, or `on`'s without it (0x459abc, 0x459bb0).
    bool hit(Game& g, double x, double y, double px, double py) const;
};

// The player: drives the VM in real time, animates the scene, lays out the message window, bars,
// choices, backlog and the engine's own screens, handles input, and hands the frontend a list of
// things to draw each frame plus requests (window, cursor). It decodes and mixes the sound; the
// frontend only decodes images, draws, forwards input and sends the mixed sound to the device.
class Game {
public:
    static inline const int& ScreenWidth = ScreenSize::width;
    // The exe places each GetGlyphOutlineA bitmap at row_top + tmAscent - gmptGlyphOrigin.y
    // (0x467983), with outline padding cancelled by CString's draw offset (-outline, 0x46994f);
    // the frontend's CellMetrics matches tmAscent directly, so there is no extra top offset.
    static constexpr double GlyphTop = 0;
    static inline const int& ScreenHeight = ScreenSize::height;

    Game();
    ~Game();

    bool open(const std::string& game_dir, const std::string& save_dir, const std::string& settings_path,
              const std::string& part = "");
    void set_unlock_all(bool on) { engine_.set_unlock_all(on); }
    // Why the last open() returned false.
    const std::string& open_error() const { return open_error_; }
    Engine& engine() { return engine_; }
    Settings& settings() { return settings_; }

    // --- Frontend loop ---
    void step(int dt_ms);
    void pointer(int type, double x, double y, int button); // type 0 move, 1 press, 2 release; button 0 L, 1 R, 2 M
    void wheel(double dy);
    void key(const std::string& name, bool down);
    const DrawList& draw();
    Json take_events();
    // The mixed sound, interleaved 44.1 kHz stereo; safe to call from the audio thread.
    int read_audio(float* out, int count) { return audio_.read(out, count); }
    Json texture_info(int id) const;
    // The texture id the movie's picture is drawn with; its pixels come from movie_frame().
    static constexpr int MovieTexture = 1 << 30;
    // The movie's current picture (BGRA, width * 4 bytes a row) and a number that changes with
    // it; false when no movie shows.
    bool movie_frame(const uint8_t** bgra, int* width, int* height, int* serial) const;
    Json call(const Json& request); // menu commands (see game_call in game.cpp)
    // One frame of a transition (DrawKind::GroupBegin aux / aux2): computed per pixel from the
    // transition's picture `pic` and, for CCrossFade, the group named by the item's length, `old`.
    void transition_blend(int aux, int cut, const uint8_t* pic, const uint8_t* old, uint8_t* dst, int pixels);
    static constexpr int ExeBlend = 0x40000000;
    static constexpr int BlendScreen = 10; // 0x0fc / 0x0f6 on the world picture, next to SceneState's transitions
    static constexpr int BlendDayWater = 11; // Parfait CDayEffect (0x4097cd / 0x4098d3) 200x150 water ripple heightfield
    int32_t* day_water_buf() { return day_water_; }
    int next_group_id() { return 0x3D000000 | ((++day_group_seq_) & 0xFFFFFF); }
    bool is_auto_mode() const { return auto_; }
    bool is_skip_mode() const { return fast(); }

    // --- Used by the screens ---
    int64_t now() const { return now_; }
    int texture(const TextureKey& key);
    void draw_frame(DrawList& list, int frame, double x, double y, double opacity = 1, int32_t flags = 0,
                    const ImageEffect& effect = {});
    // draw_frame with the exe's blit flag (DrawItem::aux) and its colour (0x2000: 0xRRGGBB).
    void draw_frame_blit(DrawList& list, int frame, double x, double y, int32_t blit, uint32_t color, double opacity = 1);
    void draw_frame_stretched(DrawList& list, int frame, double x, double y, double w, double h, double opacity = 1);
    // Like draw_frame, with only the rows between clip_top and clip_bottom (screen y) drawn.
    void draw_frame_clipped(DrawList& list, int frame, double x, double y, double clip_top, double clip_bottom,
                            double opacity = 1);
    int interface_frame(int anim, int64_t ticks = 0); // the frame Interface animation `anim` shows, or -1
    bool frame_rect(int frame, double& x0, double& y0, double& x1, double& y1);
    // A screen's own CCrossFade (draw 0x4949b0): the pictures `old_pic` and `new_pic` (each drawn
    // once by the frontend and kept by its id while it is drawn) as the transition_blend frame at
    // `cut` (0..256): old darkened to 256 - cut, new over it at cut. new_group_id() gives the ids.
    int new_group_id() { return ++transition_serial_; }
    // The game world as it is drawn now (the picture a screen's opening crossfade starts from).
    DrawList world_picture() {
        DrawList l;
        draw_world(l);
        return l;
    }
    void draw_crossfade(DrawList& list, int old_id, const DrawList& old_pic, int new_id, const DrawList& new_pic, int cut);
    // Asks with the confirmation window of `type` (see game_ui.cpp) and runs `yes` once it is
    // answered yes and gone; at once when that confirmation is switched off in the config.
    void confirm(int type, std::function<void()> yes, std::function<void()> no = nullptr, bool in_list = true);
    bool confirming() const;
    OwnUi* own_ui() const { return own_ui_.get(); }
    // A system sound (0x409590): 0 SystemSE_Cursor, 1 Select, 2 Cancel, 3 Fail, 4 Menu, 5 Save,
    // 6 Start, 7 Mascot.
    void play_system_se(int k);
    // Aozora CChar_00405010(event_id) / Parfait CConfig_PlaySystemVoice_004085f0(event_id):
    // plays SystemVoice<char%02d><event_id+1%02d>.ogg at the configured SystemVoice volume.
    void play_system_voice(int event_id);
    void begin_exit(); // Aozora CExit (0x40b890) / Parfait CExit (0x40e030) 64-frame slide-in + voice wait -> quit
    void draw_texture(DrawList& list, const TextureKey& key, double x, double y, double w, double h,
                      double opacity = 1, int32_t flags = 0);
    void fill(DrawList& list, double x, double y, double w, double h, uint32_t argb, int32_t flags = 0);
    const std::vector<Engine::Piece>& frame_pieces(int frame);
    // The same for a frame of another SPM (BGMName.spm, CGNo.spm, …): its pieces, the frame an
    // animation shows, a draw with the exe's blit flag and colour, and the frame's extent.
    const std::vector<Engine::Piece>& spm_pieces(const std::string& file, int frame);
    int spm_frame(const std::string& file, int anim, int64_t ticks = 0);
    void draw_spm(DrawList& list, const std::string& file, int frame, double x, double y, double opacity = 1,
                  int32_t blit = 0, uint32_t color = 0);
    bool spm_rect(const std::string& file, int frame, double& x0, double& y0, double& x1, double& y1);
    void draw_asset(DrawList& list, const std::string& file, const std::string& mask_file, double x, double y,
                    double opacity = 1, int32_t blit = 0, uint32_t color = 0, bool keyed = false);
    void draw_asset_cropped(DrawList& list, const std::string& file, double sx, double sy, double sw, double sh,
                            double x, double y, double opacity = 1);
    void open_parfait_title(bool stop_all_audio = true);
    void start_parfait_scenario(const std::string& bin_file);
    void open_sub_screen(int menu_id, std::function<void()> on_done);
    void open_game_over(); // BALDR SKY, after a lost battle
    void open_battle_pause();
    void fight_again();
    void set_up_and_fight_again();
    int baldr_title_bar(int type);
    int virtual_frame_for(const std::string& file, int frame = -1, const std::string& mask_file = "", bool keyed = false);
    Json button_def(int row) { return engine_.button(profile().ui_button_row(row)); }
    Json raw_button_def(int row) { return engine_.button(row); }
    // The extras' music: a Bgm.dat row played as the exe's 0x408e50 does, its stop, and whether
    // the BGM channel is sounding.
    void play_bgm_row(int row);
    void start_extra(int mode, int entry);
    void autosave();
    // The state into the first of the files first..last, the others one further, the last one dropped.
    bool save_rotating(int first, int last);
    void play_volume_test(const std::string& channel, const std::string& name, double volume); // the settings' samples
    // Character text colour from FontColor.dat + Config RGB sliders 200-243 ([0x64b4ec], 0x408cd0).
    uint32_t char_font_colour(int char_id, uint32_t fallback = 0xFFFFFFu) const;
    void apply_text_gradient(TextStyle& s, uint32_t rgb) const;
    // Rows 135 / 136: the font before / after the one in use among the system's (the frontend's
    // list, "Fonts" call), handed to the frontend with a "font" request.
    void cycle_font(int d);
    // A text box over the screen (the exe's CSaveEditBox: a Windows EDIT control, 0x461960): the
    // frontend shows it at (x, y, w, h) with `text` and answers with the EditDone call; done(ok,
    // text) runs then. Input goes to the box while it is up.
    void edit_text(double x, double y, double w, double h, const std::string& text, int max_bytes,
                   std::function<void(bool, const std::string&)> done);
    bool editing() const { return static_cast<bool>(edit_done_); }
    void stop_bgm(int fade_ms = 0);
    bool bgm_playing() { return audio_.is_playing("bgm"); }
    // The sound object's +0x88: how often the BGM reached its end (0x52684d); -1 when none plays.
    int bgm_loops() { return audio_.loops("bgm"); }
    int bgm_position_ms() { return audio_.position_ms("bgm"); }
    int bgm_length_ms() { return audio_.length_ms("bgm"); }
    void show_help(const std::string& text, double x, double y, bool anchored = false);
    void hide_help();
    void status(const std::string& text);
    // The info line at the bottom left (CInfoMessage, 0x43b3f0 → 0x45e650): replaces the one shown;
    // "" only closes it. sticky stays until replaced (interface colour 17), warn uses colour 18,
    // else 16. Shown while 情報メッセージ (row 80) is on.
    void info(const std::string& text, bool sticky = false, bool warn = false);
    // A text of the program (ProgramText); n takes the place of its %d.
    std::string program_text(const std::string& japanese) const { return engine_.program_text().get(japanese); }
    std::string program_text(const std::string& japanese, int n) const;
    // The save bar in play: its left edge, and its pin (Aozora's save screens, game_ui_aozora.cpp).
    double save_bar_left() const { return save_bar_x(); }
    bool save_bar_pinned() const { return save_bar_pinned_; }
    void toggle_save_bar_pin();
    void apply_settings();
    void save_settings();
    // An audio command (play / stop / stopall / setvolume / master) goes to the mixer, anything
    // else to the frontend's events.
    void request(Json event);
    void close_screen();
    void run_next_choice_jump();
    bool start_script(const std::string& file, int function, const std::vector<int>& args = {});
    // The scripts of the logos and the title (Majikoi generation): the menus and bars are off until a script turns them on
    // (EnableMenus). EXE まじこい.exe 0x43672b: [0x57eec9] = 0 at start-up; 0x426fa9: = 0 on the way to the title.
    bool start_front_script(const std::string& file, int function);
    void return_to_title();
    bool save_slot(int slot);
    bool load_slot(int slot);
    void swap_slots(int a, int b);
    void delete_slot(int slot);
    bool can_save() const;
    void play_voice(const std::string& voice, int char_id = -1);
    std::string thumbnail_path(int slot) const;
    void continue_vm(std::optional<int> result = std::nullopt);
    bool playing_extra() const { return playing_extra_; }
    void set_playing_extra(bool on) { playing_extra_ = on; }

    // Bar layout (System.dat / Button.dat): control bar at (195,570), system bar at (505,570).
    enum class BarAction { Pin, HideWindow, Voice, PrevChoice, Backlog, Auto, Skip, NextChoice, Save, Load, Event, Config,
                           Title, Exit, CloseMenu };
    struct BarButton {
        BarAction action;
        double x, width;
        int frame;
        int help_row;
    };
    static const std::vector<BarButton>& control_buttons();
    const std::vector<BarButton>& active_control_buttons() const;
    static const std::vector<BarButton>& system_buttons();
    const std::vector<BarButton>& active_system_buttons() const;
    double bar_height() const { return BarHeight; } // 30 px for Majikoi/Aozora/Parfait (0x4035c6: y >= 0x23a = 570)
    double bar_y() const { return ScreenHeight - bar_height(); }
    static constexpr double BarY = 570, BarHeight = 30;
    const GameProfile::Layout& layout() const { return engine_.profile().layout; }
    const GameProfile& profile() const { return engine_.profile(); }
    // Skipping that fast-forwards: toggle skip, hold-to-skip (Aozora/Parfait), or Aozora click-fast (0x10870).
    // Blocked by no_fast_forward / skip_jump, and hold-to-skip / click-fast respect unread-skip setting.
    bool fast() const {
        if (engine_.scene().no_fast_forward || engine_.scene().skip_jump || engine_.scene().parfait_staff_lock) return false;
        if (skip_) return true;
        if (hold_skip_) return skip_all_ || settings_.skip_unread() || engine_.scene().message_was_read;
        if (click_fast_) return engine_.scene().message_was_read;
        return false;
    }
    // [0x57eee0] == 9: skipping at skip speed 8, when the 0x102 trail is not drawn (0x47c550).
    bool trail_off_for_skip() const { return fast() && settings_.skip_speed + 1 == 9; }
    double control_bar_x() const { return layout().control_bar_x; }
    double system_bar_x() const { return layout().system_bar_x; }
    // c: the bar's slide counter, 0 → 1 (CControlBar / CSystemBar / CAutoModeBar: y = 600 - h × c,
    // alpha c).
    void draw_bar(DrawList& list, double x, int background, const std::vector<BarButton>& buttons, int hover,
                  double c = 1);
    // The bars' counters in frames (0x481d87 / 0x4840b7 / 0x481857: mode 0, max(1, (32 - [0x632ac8])
    // × 8 / 16) = 8 frames), moved once a frame toward open (state 2) or closed (state 5).
    // Aozora's bars move 5 px a frame over their 30 (CControlBar 0x409b50, CAutoModeBar 0x401110).
    int BarFrames() const { return !profile().is_majikoi_family() ? 6 : menu_frames(8, 16); } // Parfait 0x403634: 5 px/frame over 30 px
    int aozora_mode_hover_ = -1; // the auto bar's row under the pointer (28-30)
    bool mode_bar_dragging_ = false; // Parfait/Aozora AutoModeBar speed slider drag (0x412da0:1297)
    int control_slide_ = 0, system_slide_ = 0, mode_slide_ = 0;
    int64_t bar_frame_ = -1;
    bool mode_bar_skip_ = false; // the mode bar sliding out is the skip one
    int bar_button_at(double px, double py, double bar_x, const std::vector<BarButton>& buttons);
    // マジこい！'s bar buttons are CButtons (control bar ctor 0x481d50, system bar likewise): by
    // Button.dat row; hovered by the bar's hover index, stepped once a frame.
    std::map<int, ExeButton> bar_exe_buttons_;
    bool mode_bar_pinned_[2] = {false, false}; // auto / skip bar pins (0x632800 / 0x632804)
    ExeButton& bar_exe_button(int row);
    void hover_bar_buttons(const std::vector<BarButton>& buttons, int hover);
    void run_bar_action(BarAction action);

    // Debug mode (the frontend's Settings > Debug): every builtin the scripts call ("C id args")
    // and the VM's own notes ("~ text") go to `path`, which turns over to `path.1` past 32 MB.
    // An empty path stops it (game_debug.cpp).
    void set_debug_log(const std::string& path);

private:
    struct DebugLogFile;
    std::shared_ptr<DebugLogFile> debug_log_;
    // A sprite's shake (CActionObject +0x57c-+0x5c0, 0x477b90 / 0x472470).
    struct SpriteShake {
        int flags = 0, period = 1, countdown = 0, fixed = 0;
        int ax = 0, ay = 0, bx = 0, by = 0, toggle = 0;
        int from = 0, to = 0, total = 1, pos = 1;
        int ox = 0, oy = 0;
        bool aozora_model = false; // Aozora 0x03b (CScriptObject_00429d00): phase step 0x200
        int aozora_phase = 0;
        int amp() const { return from + static_cast<int>(static_cast<int64_t>(to - from) * pos / total); }
    };
    struct LayerView {
        ImageLayer layer;
        SpriteShake sshake;
        int motion = 0, motion_frame = 0; // Aozora stand motion table (StandShake::aozora_motion)
        Tween opacity, x, y, scale_x, scale_y, angle, yaw, pitch;
        Tween clip[4]; // 0x066
        // Aozora 0x035 / 0x036 / 0x03a: the rates and what they have added (1/256 px, 1/65536 turn)
        Tween drift_x, drift_y, speed, direction, spin;
        double moved_x = 0, moved_y = 0, turned = 0;
        int bounce_serial = 0, bounce_frame = 0; // Aozora 0x038: frames since it started
        Tween depth; // the depth counter (0x052 / 0x128); depth_set once it follows the layer
        bool depth_set = false;
        int64_t shake_start = -1;
        int shake_ms = 0, shake_ax = 0, shake_ay = 0, shake_period = 16;
        // 0x139's counters and frame count (+0x4ec / +0x50c / +0x528, +0x4dc)
        Afterimage after;
        Tween after_p, after_q, after_r;
        int after_count = 0;
        int64_t after_frame = -1;
        int64_t pulse_start = 0; // when layer.pulse started (its serial last seen below)
        int offset_x = 0, offset_y = 0; // a stand's 0x127 offset included in layer.x / layer.y
        int pulse_serial = 0;
        int64_t scale_pulse_start = 0; // 0x054
        int scale_pulse_serial = 0;
        bool angle_cycle = false; // 0x057: angle_pulse drives the angle
        Pulse angle_pulse;
        int64_t angle_cycle_start = 0;
        // 0x130: the 3D turn swings instead of following yaw / pitch
        bool swing = false;
        int swing_serial = 0;
        int64_t swing_start = 0;
        Pulse yaw_swing, pitch_swing;
        // SpriteWave (0x05c / 0x134): counters, phases and the serials last seen
        Tween a_amp, a_speed, b_amp, b_speed;
        int a_phase = 0, b_phase = 0, a_serial = 0, b_serial = 0;
        Tween noise, noise_rate;                         // SpriteWave::noise
        Tween blur_strength, blur_distance, blur_copies; // SpriteBlur
        int64_t wave_frame = -1;
        // FIFO queue of queued=1 actions (exe sprite +0x110, 0x4792a0 / 0x479320 → 0x47a180)
        std::deque<QueuedSpriteAction> queue;
        bool removed = false; // a queued 0x04e came up (0x479420 action 0x37)
        // マジこい！ script SPM layers (0x045 / 0x084): layer.frame is an animation index; its
        // timer +0xc8 steps once a frame (0x472470 -> CAnime_StepFrame 0x529c80).
        int anim = -1;
        int64_t anim_ticks = 0;
        int64_t nmv_start = -1; // Majikoi S .nmv playback start time (ms)
        double angle_at(int64_t now) const { return angle_cycle ? angle_pulse.at(now - angle_cycle_start) : angle.at(now); }
        double yaw_at(int64_t now) const { return swing ? yaw_swing.at(now - swing_start) : yaw.at(now); }
        double pitch_at(int64_t now) const { return swing ? pitch_swing.at(now - swing_start) : pitch.at(now); }
    };
    struct Ghost {
        ImageLayer layer;
        double x, y, angle;
        Tween opacity;
        int64_t z = 0; // the stand's draw order when it was replaced or removed
        Tween scale_x, scale_y; // 0x139's copies scale (about the middle); else 1
        bool around_center = false;
        Tween slide_x, slide_y; // 0x122's slide-out, added to x / y
    };
    // A choice item (CSelectMenu, vtable 0x5543f4; ctor 0x462e80, update 0x463670, draw
    // 0x463850), stepped once a 1/60 s frame.
    struct ChoiceView {
        int slot = 0;               // +0x9c: the AddChoice slot, also the value R0 gets
        double x = 0, y = 0, w = 0; // +0xa0, +0xa4; w: the box texture's width (+0x100)
        std::string text;
        bool chosen_before = false; // +0x169
        int state = 1;              // +0x90: 1 waiting, 3 fading in, 2 shown, 6 fading out
        // Counter +0x74 (mode 0): from + (to - from) × time / frames.
        int time = 0, frames = 1, from = 0, to = 0;
        bool hovered = false;       // +0x168
        int hover = 0;              // counter +0x130: 0..8 frames, 0 → 256
        int pulse = 0;              // counter +0x14c (mode 4): 0..63
        // Aozora CSelectMenu (0x42d090 / 0x42d1be): 16-frame triangular fade (total 136) + ClassicGlow (0..0xc0 ±0x20, pulse 0..0xc0 ±4).
        int ao_c = 0, ao_step = 16;
        int ao_on = 0, ao_pulse = 0, ao_dir = 4;
        bool ao_hov = false;
        bool text_made = false;     // its text object (+0x108, a CString of type 8)
        int text_state = 0;         // the CString's +0x90: 3 fading in, 2 shown, 6 fading out
        int text_fade = 0;          // the CString's +0xd4: 0..6
        int value() const { return from + static_cast<int>(static_cast<int64_t>(to - from) * time / frames); }
        void start(int f, int t, int n) { time = 0, frames = std::max(1, n), from = f, to = t; }
    };
    struct Picture {
        std::vector<DrawItem> items;
        std::string strings;
    };
    struct Transition {
        int id = 0, second_id = 0;
        int64_t start = 0;
        int ms = 0;
        int kind = 0;        // SceneState::Transition*
        int mode = 0;        // the exe constructor's mode
        int dir = 0;         // scroll direction 1-8; CWaveFade amplitude argument
        int arg2 = 0;        // CWaveFade frequency argument
        int zoom_x = 256, zoom_y = 256, cx = 0, cy = 0; // CFade's zoom
        // Aozora's zooming CCrossFade (0x074 / 0x07b): the old picture's zoom and centre (the new one's are above)
        int zoom2_x = 256, zoom2_y = 256, cx2 = 0, cy2 = 0;
        int angle = 0, angle2 = 0; // Aozora CFade / CCrossFade turn (0x40f000 / 0x409d50), 1/65536 of a turn
        int easing = 0;
        int rule_file = 0, rule_flags = 0; // CRuleFade: RuleNN.fil and flip x 1 / flip y 2 / invert 4
        bool closes = false;
        Picture picture;     // the new screen opening, the old one closing (TransitionPlain: old)
        Picture second;      // CCrossFade: the old screen
    };
    struct BacklogEntry {
        double y, height;   // in the backlog's own space (screen y = y - backlog_scroll_)
        std::string text;   // as the exe composes it: 【name】, a line break, the message
        std::string voice;
        int char_id = -1;
        std::vector<CharSize> sizes; // @s sizes per character of text (the name line keeps the default)
        int cursor = 0;     // the pointer box's counter +0x178: up a frame while under the pointer, else down
    };

    void present();                 // after the VM stops: update views from the scene
    void update_stands(bool instant = false);
    void update_images();
    struct TransitionStart {
        int ms = 0, rule = 0, kind = 0, mode = 0, dir = 0, arg2 = 0, easing = 0;
        int zoom_x = 256, zoom_y = 256, cx = 0, cy = 0;
        int zoom2_x = 256, zoom2_y = 256, cx2 = 0, cy2 = 0;
        int angle = 0, angle2 = 0;
        bool closes = false;
    };
    Picture take_picture();
    void begin_transition(const TransitionStart& s, Picture old);
    const std::vector<uint8_t>& rule_mask(int file, int flags);
    static int blend_aux(const Transition& t);
    void add_picture(DrawList& list, int id, const Picture& p, float opacity, int aux, int cut, int second);
    void start_typing();
    void finish_typing(bool forced = false);
    void on_typing_done();
    void schedule(int ms) { timer_at_ = now_ + std::max(1, ms); }
    int auto_wait_ms() const;
    int skip_interval_ms() const;
    int64_t message_start_ = 0; // when the current message started showing (the auto counter's start)
    int64_t auto_since_ = 0;    // when auto mode was last turned on
    int64_t baldr_auto_anchor_ = -1; // max(message_start_, auto_since_) for the BALDR row-713 auto counter
    int64_t baldr_auto_phase_at_ = 0; // CMain+0x148 equivalent: last threshold reset/crossing (0x5c0194)
    void advance();
    void set_click_wait(bool on);
    void step_wait_icon();
    // Interface.spm animation `anim` as it stands `ticks` frames in, looping.
    void draw_interface_anim(DrawList& list, int anim, int64_t ticks, double x, double y, double opacity);
    bool waits_for_voice() const;
    bool in_story() const;
    void toggle_auto();
    void toggle_skip();
    bool skip_refused(); // reading-only skip at an unread line: it does not start
    void run_input_function(int row, bool released = false);
    // Parfait Remake: every key and button does one of 27 things the player chose (parfait_remake_keys.cpp).
    bool run_key_command(const std::string& name, bool down); // false: a key with a fixed use
    void run_command(int command, bool down);
    int key_command(const std::string& name) const; // -1: a key with a fixed use
    bool key_is_right_click(const std::string& name) const;
    bool key_is_panic(const std::string& name) const;
    void hold_skip(bool on, bool all);
    void quick_save();
    void quick_load();
    bool command_skip_ = false; // skipping while a key is held
    std::string volume_test_bgm_;
    bool button_callback(int code, int layer); // whether it ended the wait for a button
    void hover_button(int id);
    void start_angle_cycle(LayerView& v, const Pulse& cycle);
    TextStyle object_text_style(const ImageLayer& layer) const;
    void hide_message_window();
    void toggle_panic_mode();
    void show_bgm_toast(const std::string& title);
    void step_bgm_toast();
    void draw_bgm_toast(DrawList& list);
    void draw_day_window(DrawList& list);
    void step_parfait_effects();
    void draw_parfait_effects(DrawList& list);
    void step_cursor();
    void draw_cursor(DrawList& list);
    bool handle_bound_key(const std::string& name);
    void show_choices();
    void pick_choice(double x, double y);
    void go_to_previous_choice();
    void show_restored(bool at_choice);
    void open_system_menu(int id);
    void open_backlog();
    void close_backlog();
    void backlog_pointer(int type, double x, double y, int button);
    void update_control_bar(double x, double y);
    bool handle_bar_click(double x, double y);
    bool handle_mode_bar_click(double x, double y);
    // The auto / skip bar as the exe lays it out (0x481820): its frame and place, and its first
    // Button.dat row (pin; then close, then the speed slider).
    struct ModeBar {
        int frame = -1;
        double x = 0, y = 0, height = 0;
        int row = 0;
    };
    ModeBar mode_bar();
    void frame_size(int frame, double& width, double& height);
    void update_cursor();
    int custom_cursors() const;
    int cursor_anim(int type) const;

    void draw_world(DrawList& list);
    void follow_wave(LayerView& view, const SpriteWave& wave);
    void follow_blur(LayerView& view, const SpriteBlur& blur);
    bool drawing_blur_ = false; // draw_layer is drawing a blurred sprite's copies
    void advance_wave(LayerView& view);
    void step_afterimages(int slot, LayerView& view, bool is_stand = true);
    void drop_dead_layers();
    void drop_dead_stands_();
    // The support check (support_check.h): run on another thread when a game opens, or its saved
    // result (support_check.json in the save folder) reused while the archives are unchanged.
    void start_support_check(const std::string& game_dir, const std::string& save_dir, const std::string& part = "");
    void poll_support_check();
    void stop_support_check();
    std::future<Json> support_future_;
    std::atomic<bool> support_cancel_{false};
    Json support_report_;
    std::string support_path_, support_key_;
    bool support_notice_ = false; // an info line is owed once the story runs
    ImageLayer animated(const LayerView& v) const;
    void drop_left_stands();
    void step_duck();
    int duck_bgm_ = 0, duck_se_ = 0; // frames of the voice duck counters (0..32)
    // force_first: start the first action now whatever runs (a non-queued action, 0x475c50 then
    // the action from where the sprite is).
    void step_queue(LayerView& view, bool flush = false, bool force_first = false);
    // The step's actions on layers and stands, in script order (non-queued ones start at once).
    void run_sprite_actions(SceneState& scene, bool before_views);
    std::vector<char> action_done_; // per scene.queued_actions entry: already run this step
    // The action of this kind a sprite still waits for: the first on its queue, else the first queued one of this step
    // (nullptr: none, or the step starts one at once). `pending`: it is on the queue from an earlier step.
    const QueuedSpriteAction* waiting_action(const SceneState& scene, const LayerView* view, bool is_stand, int target,
                                             QueuedSpriteAction::Kind kind, bool& pending) const;
    // The record as the sprite shows it now: opacity, blit and pulse as before the actions it waits for.
    void hold_waiting(const SceneState& scene, const LayerView* view, bool is_stand, int target, ImageLayer& layer) const;
    bool second_pass(int flags) const;
    bool save_bar_allowed() const;
    bool front_script_ = false; // start_front_script is at it
    void draw_save_bar(DrawList& list);
    double save_bar_x() const;
    bool save_bar_pointer(int type, double x, double y, int button);
    void draw_second_pass(DrawList& list, bool over_message);
    // The exe's draw order (sprite +0x98, smallest first): background 1, image layers by number
    // and flags (0x47fbc0), stands by depth and slot (0x4217b2), the message window 103011.
    int64_t layer_z(int id, int flags) const;
    int64_t stand_z(int slot, int depth, int spawn_order = 0) const;
    bool capturing_ = false; // true while take_picture() is capturing a snapshot (Aozora CScriptObject flag 0x08)
    void draw_layer(DrawList& list, const ImageLayer& layer, double x, double y, double opacity, double angle,
                    double scale_x, double scale_y, bool hovered, bool around_center = false,
                    const LayerView* view = nullptr, double yaw = 0, double pitch = 0);
    void cut_to_clip(DrawList& list, size_t first, const LayerView& v) const;
    void draw_message(DrawList& list);
    void draw_message_items(DrawList& list);
    void draw_baldr_dive1_notice(DrawList& list);
    void draw_bars(DrawList& list);
    void draw_choices(DrawList& list);
    void draw_backlog(DrawList& list);
    void draw_overlay(DrawList& list);

    Engine engine_;
    Settings settings_;

    // The movie of a 0x00e: opened on a thread (reading the file and decoding its sound take
    // seconds), then played on the frame clock; a click or Escape ends it.
    std::unique_ptr<Movie> movie_;
    std::future<std::unique_ptr<Movie>> movie_loading_;
    int64_t movie_start_ = -1;
    int movie_volume_ = 100;
    bool end_movie_quietly_ = false;
    void start_movie(const std::string& file, int volume);
    void update_movie();
    void end_movie();
    void draw_movie(DrawList& list);
    std::string settings_path_;
    int64_t now_ = 0;
    AudioMixer audio_;

    std::optional<WaitKind> waiting_;
    int wait_skip_mode_ = 0; // Wait(time, mode): 0=click+skip, 1=skip only, 2=unskippable
    int bgm_wait_target_ = -1; // WaitKind::BgmPos target ms (0 = wait for BGM to end)
    int64_t timer_at_ = -1;
    bool auto_ = false, skip_ = false, skip_all_ = false;
    bool hold_skip_ = false; // Aozora 0x410a20: hold-to-skip separate from toggle skip so Auto Mode survives
    bool click_fast_ = false; // Aozora 0x41a070 / 0x410a20 (0x10870): click fast-forward read effects
    bool cursor_key_hidden_ = false; // Aozora 0x410800: keyboard press hides cursor immediately until pointer moves
    bool window_hidden_ = false, bar_pinned_ = false, system_bar_ = false, control_bar_ = false;
    // The touch bar's Menu (Aozora / Parfait): the control bar held open, as if pinned, until a
    // tap lands off it or one of its buttons runs. Not saved; not from the exe (no touch there).
    bool touch_menu_ = false;
    int bar_hover_ = -1, system_hover_ = -1;
    bool playing_extra_ = false;
    int extra_mode_ = 0; // 2 = ReplayMode, 3 = EventMode (Aozora 0x02b vs 0x02c)
    int last_extra_entry_ = -1; // Aozora 0x40d682: restore cursor in ExtraMode on return
    std::pair<int, int> extra_pick_{-1, -1};
    int lesson_seen_ = 0;
    double lesson_from_ = 0;
    std::string gear_for_; // the load screen only gives its equipment to this script (BALDR SKY's survival mode)
    bool script_save_ = false; // the save screen a BALDR SKY script opened is there
    std::function<void(bool, const std::string&)> edit_done_;
    std::vector<std::string> fonts_;
    mutable std::vector<Engine::FontColorEntry> font_colors_;
    mutable bool font_colors_loaded_ = false;
    mutable std::map<int, int> char_color_groups_; // the extras' 回想 / event picked (mode, entry)
    std::vector<Json> choice_points_;
    std::string last_voice_;
    int last_voice_char_ = -1;
    int last_voice_volume_ = 100;
    std::map<std::string, bool> held_;

    // typewriter
    int typed_serial_ = -1;
    bool typing_ = false;
    bool typing_forced_done_ = false;
    bool typing_read_at_once_ = false;
    int read_mark_alpha_ = 0;   // Parfait ModeIcon.ani anim 2 (0x420475: +-32/frame)
    int face_alpha_ = 256;      // Parfait CFace 4-frame fade (0x4108d0: +-64/frame)
    std::string face_key_;
    int64_t type_start_ = 0;
    std::vector<int> char_times_;
    int shown_chars_ = 0;
    size_t hold_next_ = 0;      // the next MessageText::holds entry
    int64_t hold_since_ = -1;   // when the text stopped at it, -1 while typing on
    bool hold_voice_ = false;   // @t waiting for the voice (not a click)
    size_t face_change_next_ = 0; // Parfait @h segment changes (0x427080:571-619)
    void apply_face_changes(int up_to);
    void release_hold();
    bool click_wait_ = false;
    // The click-wait icon as the exe steps it each frame (0x45ee80): alpha 0..256, the 1/60 s
    // frame the stepping reached, and the animation counters of the unread / read icon.
    struct WaitIcon {
        int64_t frame = -1;
        int alpha = 0;
        int64_t ticks[2] = {0, 0};
    } wait_icon_;
    // The message window's frame fading in when the window opens (CMessageWindow 0x468730:
    // counter +0x74 from 0 to 256) and out when it closes (0x468aa0: 256 to 0), each over
    // max(1, 32 - ウィンドウの演出速度) frames; 0..1 here.
    bool window_open_ = false;
    Tween window_fade_;

    // scene views
    std::map<int, LayerView> stand_views_, layer_views_;
    struct PlaneView { Tween x, y, dx, dy; };
    std::map<int, PlaneView> plane_views_; // Parfait Remake's planes (scene.h)
    std::vector<Ghost> ghosts_;
    // Layers removed by 0x04e with arg 1 while busy: drawn until their queue has run (0x479420).
    std::vector<std::pair<int, LayerView>> dying_layers_;
    std::vector<std::pair<int, LayerView>> dying_stands_; // 0x126 with arg 1, by slot (0x44be50)
    std::optional<Engine::BackgroundDraw> background_;
    std::optional<Transition> transition_;
    int transition_serial_ = 0;
    std::map<int, std::vector<uint8_t>> rule_masks_; // RuleNN.fil with its flip / invert flags
    std::vector<uint8_t> wave_frame_; // CWaveFade keeps the pixels it does not write between frames
    std::vector<uint8_t> trail_frame_; // 0x102 persistent feedback buffer ([esi + 0x14], 0x47d728)
    int32_t day_water_[200 * 150] = {}; // Parfait CDayEffect (0x409a00) 200x150 water heightfield
    int day_group_seq_ = 0;
    int wave_for_ = 0;
    void wave_blend(int mode, int cut, int amp_arg, int freq, const uint8_t* pic, uint8_t* dst, int n);
    void screen_blend(int phase, const uint8_t* pic, uint8_t* dst, int n);
    void column_blend(uint8_t* dst, int w, int h, uint32_t seed) const;
    int64_t shake_start_ = -1; // Aozora / Parfait shakes (their own model, not read here)
    int shake_ms_ = 0, shake_ax_ = 0, shake_ay_ = 0, shake_period_ = 16, shake_flags_ = 0x3000;
    // マジこい！'s screen shake (CMain +0x10c-+0x148, started by 0x433810, stepped by 0x427310).
    struct ExeShake {
        int flags = 0x3000, period = 1, countdown = 0;
        int ax = 0, ay = 0, bx = 0, by = 0, toggle = 0; // +0x13c / +0x140, +0x144 / +0x148, +0x138
        int from = 0, to = 0, total = 1, pos = 1;        // the amplitude counter +0x10c
        int world_x = 0, world_y = 0, win_x = 0, win_y = 0; // 0x57eed8 / d4, 0x57eed0 / cc
    } exe_shake_;
    // Aozora's screen shake (CMain +0x58 amplitude, +0x5c / +0x60 frames, +0x64 flags; the phase
    // 0xa889d0 is global). step_aozora_shake writes its offsets into exe_shake_'s world / window.
    struct AozoraShake {
        int amp = 0, total = 0, left = 0, flags = 0;
    } ao_shake_;
    int ao_shake_phase_ = 0;
    void step_aozora_shake();
    // Aozora CScriptObjectSet emitters (SceneState::particle_sets) and their sprites: position
    // in 1/256 px, speed / direction (CScriptObject +0x34 / +0x30, 0x4298c0), angle and spin in
    // 1/65536 turn (+0x118 / +0x12c), opacity 0-256 with its fade (+0x44, 0x429de0).
    struct Particle {
        int x = 0, y = 0, speed = 0, dir = 0, angle = 0, spin = 0;
        int scale_x = 256, scale_y = 256;
        int op = 0, op_from = 0, op_to = 0, op_frames = 0, op_pos = 0, blit = 0;
        int anim = 0, ticks = 0;
        bool rot_link = false;
    };
    struct Emitter {
        int serial = 0, countdown = -1;
        int interval_serial = 0, vel_serial = 0, spin_serial = 0, fade_serial = 0;
        int vel_pos = 0, vel_total = 0, vel_from[4] = {}, vel_cur[4] = {};
        int spin_pos = 0, spin_total = 0, spin_from[2] = {}, spin_cur[2] = {};
        int blit = 0, value = 0;
        std::vector<Particle> parts;
    };
    std::map<int, Emitter> emitters_;
    uint32_t particle_rng_ = 1; // CRT rand() (the exe's 0x44ffb7)
    int particle_rand(int lo, int hi);
    void step_particles();
    int battle_steps_ = 0; // hundredths of one of its steps
    void step_battle(); // src/games/baldr/game_baldr_battle.cpp
    void draw_battle(DrawList& list);
    void draw_fight(DrawList& list); // the gauges over it
    void draw_training(DrawList& list); // what a chapter of the training shows over them
    void open_baldr_menu(int kind);     // builtin::BaldrMenu + kind
    void open_training();
    bool battle_key(const std::string& name, bool down); // true: the fight has it
    void step_battle_talk();
    // BALDR FORCE's net (src/games/force/game_force_fight.cpp).
    void step_net();
    void pass_net(); // nobody plays it
    void draw_net(DrawList& list);
    bool net_key(const std::string& name, bool down);
    void pause_net();
    bool net_fighting() const;
    bool net_half_ = false;
    force::Fight* practice_ = nullptr; // on its own screen, which has it
    bool step_emitter(const SceneState::ParticleSet& set, Emitter& e); // false: a sprite left the set's rectangle
    void draw_particles(DrawList& list, int id);
    // Aozora's CMessageBox (0x015): the text it shows, open or closing, and its fade (6 frames
    // whose steps fall 6..1 of 21, to alpha 0xe0; 0x424360 / 0x4242c0 / 0x424330).
    std::string notice_text_;
    bool notice_open_ = false;
    Tween notice_fade_;
    void draw_notice_box(DrawList& list);
    uint32_t shake_rng_ = 1; // the LCG at 0x57a7e0 (shared by other objects in the exe)
    // A CCounter (0x41dea0 / 0x41e120): pos 0..total frames; mode 0 linear, 1 accelerating, 2
    // decelerating (n (n + 1) / 2 steps); value from + (to - from) × done / all, toward zero.
    struct LineCounter {
        int from = 0, to = 0, total = 1, pos = 1, mode = 0;
        int value() const {
            int64_t n = total, k = std::min(pos, total), num = k, den = n;
            if (mode == 1) num = k * (k + 1), den = n * (n + 1);
            else if (mode == 2) num = 2 * k * n - k * k + k, den = n * (n + 1);
            return from + static_cast<int>(static_cast<int64_t>(to - from) * num / std::max<int64_t>(1, den));
        }
        void go(int target, int frames, int m) {
            from = value(), to = target, total = std::max(1, frames), pos = frames <= 0 ? 1 : 0, mode = m;
        }
        void step() { if (pos < total) ++pos; }
        bool done() const { return pos >= total; }
    };
    // 0x108 radial lines (CRadialLineManager 0x484ad0 / 0x484dc0 / 0x4853a0, CRadialLine
    // 0x4847d0 / 0x484a00): counters rate, cx, cy, radius, width, height, alpha, life, R, G, B.
    struct RadialLine {
        int x = 0, y = 0, angle = 0, w = 256, h = 256, r = 0, g = 0, b = 0;
        LineCounter alpha;
    };
    struct RadialLines {
        bool active = false;
        int serial = 0, acc = 0;
        LineCounter c[11];
        std::vector<RadialLine> lines;
    };
    RadialLines radial_;
    // 0x107 speed lines (CSpeedLineManager 0x4860b0 / 0x486390 / 0x486a60, CSpeedLine 0x485bc0 /
    // 0x485f60 / 0x486000): counters rate, angle, speed, length, thickness, alpha, R, G, B.
    struct SpeedLine {
        int x = 0, y = 0; // 1/256 px
    };
    struct SpeedLines {
        bool active = false;
        int serial = 0, acc = 0;
        LineCounter c[9];
        std::vector<SpeedLine> lines;
    };
    SpeedLines speed_;
    void start_speed(const std::vector<int>& a);
    void step_speed();
    void draw_speed(DrawList& list);
    void start_radial(const std::vector<int>& a);
    void step_radial();
    void draw_radial(DrawList& list);
    int64_t shake_frame_ = -1;
    void start_exe_shake(int flags, int frames, int amp, int period);
    bool left_held_ = false, key_a_held_ = false; // the hold to go on (0x43a090)
    std::set<std::string> keys_down_;             // keys held, to drop the OS's repeats (0x524e30)
    std::set<std::string> fade_suppressed_keys_;  // BALDR: keys first pressed during the backlog
                                                  // closing fade; their downs are ignored until
                                                  // key-up (cleared with keys_down_ in key())
    int hold_frames_ = 0;
    void step_hold();
    void queue_shake(LayerView& v, const StandShake& s);
    void start_sprite_shake(SpriteShake& s, int frames, int flags, int amp, int period);
    void step_sprite_shake(SpriteShake& s);
    void step_shake();
    // The whole picture (SceneState::screen): zoom around (cx, cy), 3D turn, offset.
    struct ScreenTweens {
        Tween zoom_x, zoom_y, cx, cy, yaw, pitch, dx, dy, bg_zoom_x, bg_zoom_y, bg_x, bg_y, white, darken, bg_value, legacy_brightness, wave_amp, wave_speed;
        Tween vwave_amp, vwave_speed;       // 0x0f8: +0x3f0, +0x40c
        int vwave_freq = 0, vwave_phase = 0; // 0x0f8: +0x428, +0x42c
        struct Column { // 0x0f7, 0x0f9
            Tween amp, speed;
            int freq = 0, phase = 0;
        } col_wave, col_vwave;
        Tween row_noise, row_noise_rate, col_noise, col_noise_rate; // 0x0fa, 0x0fb
        Tween mul_r, mul_g, mul_b, add_r, add_g, add_b, roll; // 0x0f3 / 0x0f4 / 0x109
        Tween blur_strength, blur_distance, blur_copies; // 0x0fc
        Tween trail_alpha, trail_zoom, trail_speed;      // 0x102
        Tween mosaic_level;                              // 0x106 (BALDR SKY Steam)
        int64_t zoom_serial = 0;                         // last applied ScreenView zoom serial
        int64_t mosaic_serial = 0;                       // last applied ScreenView serial
        int blur_pattern = 0;
        int trail_angle = 0;
        int bg_blit = 0;
        int wave_freq = 0, wave_phase = 0; // 0x0f6: +0x3a8, +0x3ac
        int64_t wave_frame = 0;            // the 1/60 s frames the phase has advanced through
        double bg_cx = ScreenSize::w / 2, bg_cy = ScreenSize::h / 2;
        ScreenTweens() {
            zoom_x.set(1); zoom_y.set(1); cx.set(ScreenSize::w / 2); cy.set(ScreenSize::h / 2);
            bg_zoom_x.set(1); bg_zoom_y.set(1); bg_value.set(1); legacy_brightness.set(100);
            darken.set(1); mul_r.set(255); mul_g.set(255); mul_b.set(255); trail_alpha.set(256);
        }
    } view_;
    bool curtain_ = false;
    uint32_t curtain_color_ = 0; // 0xRRGGBB
    int hovered_button_ = -1;
    std::vector<ChoiceView> choices_;
    std::vector<ChoiceView> closing_choices_; // items fading out after the pick (0x464370)
    int hovered_choice_ = -1;
    int choice_cursor_ = 0;       // the menu's current slot (+0x1cc)
    bool choices_were_ready_ = false;
    void select_choice(int dir);  // 0x4644f0
    int64_t choice_frame_ = -1;
    void step_choices();
    void step_choice(ChoiceView& c);
    void close_choices();
    void draw_choice(DrawList& list, const ChoiceView& c);
    bool choices_ready() const; // every item shown (0x46401a)
    int choice_at(double x, double y);
    void hover_choice(double x, double y);


    // backlog
    bool backlog_open_ = false;
    std::vector<BacklogEntry> backlog_;
    int backlog_scroll_ = 0;
    double backlog_height_ = 0;
    // Its scroll bar (made with the backlog, 0x4665c6): the slide counter (0 → SlideFrames() while
    // open, back to 0 after closing) and the frames the arrow glows have pulsed.
    std::unique_ptr<ScrollBar> backlog_bar_;
    int backlog_bar_slide_ = 0;
    int64_t backlog_bar_pulse_ = 0;
    int backlog_hover_ = -1;
    int64_t backlog_opened_frame_ = 0; // the 1/60 s frame it opened on: the voice icons step from there
    // The entries' fade (+0x74), stepped once a frame (step_backlog): up while open, down after
    // closing; the backlog is drawn until it is back at 0.
    bool backlog_shown_ = false;
    int64_t backlog_frame_ = -1;
    int backlog_fade_ = 0;
    // The entries' text (CString type 0x10): its window-type entry gives it 6 fade frames
    // (0x57d298 + 0x1c × 4); it fades in over them and, on close, out (0x469b40) while the boxes
    // take their 8.
    static constexpr int BacklogTextFrames = 6;
    int backlog_text_fade_ = 0;
    // The save bar in play (CSaveBar 0x482450 / 0x482760): its counter (0 → (32 - [0x632ac8]) / 2
    // frames), pinned (+0x100), the up / down / pin buttons (Button.dat 14, 25, 26) and the save
    // list's items docked in it.
    // Aozora's bar moves 5 px a frame over its width (30, System.dat +0x398; CSaveBar 0x426d20).
    int SaveBarFrames() const { return !profile().is_majikoi_family() ? 6 : menu_frames(1, 2); } // Parfait's 0x403950 too
    int save_bar_slide_ = 0;
    bool save_bar_pinned_ = false;
    ExeButton save_bar_buttons_[3];
    bool save_bar_buttons_made_ = false;
    std::unique_ptr<GameScreen> save_dock_;
    void step_backlog();
    // The system-screen backdrop (0x45eb60, counter +0x74): up while the backlog or a system
    // screen is open, down after (step_backlog); drawn while above 0.
    int backdrop_ = 0;
    int wallpaper_ = -1; // the row of MenuWallpaper.dat on it
    void draw_backdrop(DrawList& list);
    void draw_backlog_box(DrawList& list, int top, int middle, int bottom, double y, double height, double opacity, double x = 0);

    std::unique_ptr<GameScreen> screen_;
    std::vector<std::unique_ptr<GameScreen>> closing_screens_; // drawn until they have slid out
    std::unique_ptr<ConfirmWindow, ConfirmWindowDeleter> confirm_;
    int64_t confirm_frame_ = -1;
    void step_confirm();
    void draw_confirm(DrawList& list);
    void confirm_pointer(int type, double x, double y, int button);
    void confirm_key(const std::string& name);

    std::string help_text_;
    double help_x_ = 0, help_y_ = 0;
    // Aozora CHelpChip (0x40ff30 / 0x40fac0 / 0x40fb00): 6-frame decelerating zoom/fade 9-slice chips.
    struct HelpChipView {
        std::string text;
        double x0 = 0, y0 = 0, w = 0, h = 0;
        int c = 0, step = 6;
        bool closing = false;
    };
    std::vector<HelpChipView> help_chips_;
    void step_help_chips();
    std::string status_text_;
    struct Info {
        std::string text;
        uint32_t colour = 0;
        bool sticky = false;
        int64_t start = -1;   // frame it opened
        int64_t closing = -1; // frame it began to close (-1: not)
    };
    std::vector<Info> infos_; // the one shown, plus ones still closing
    void draw_info(DrawList& list);
    std::string open_error_;
    int64_t status_until_ = 0;
    int cursor_type_ = -1;
    bool cursor_canvas_ = false; // true when drawing animated Interface.spm / Mouse.ani cursor in-canvas
    bool cursor_ani_ = false;    // true when cursor comes from Aozora/Parfait Mouse.ani
    bool pointer_seen_ = false;
    int info_message_serial_ = 0;
    int cursor_alpha_ = 256;
    // Parfait (2005) 0x01c effect runtime views (fade/slide/scroll/snow state machine, 0x40be40..0x40cdc0).
    struct ParfaitEffectView {
        SceneState::ParfaitEffect fx;
        int state = 0;       // 0 opening, 1 active, 2 closing
        int alpha = 0;       // 0..256
        int tick = 0;        // animation / frame counter
        int decel_c = 0, decel_step = 0, decel_max = 1; // decelerating counter (type 5: 32f/528, type 9: 16f/136)
        double x = 0, y = 0;
        int x_fixed = 0, y_fixed = 0, vx_fixed = 0, vy_fixed = 0; // 1/256 px fixed-point (types 8, 12)
        int start_y = 0, bgm_start_ms = 0, staff_anim = 0, staff_frame = 0;
        struct Glyph { int delay = 0, state = 0, c = 0, step = 0; }; // type 3 per-glyph state (0x40c7c0)
        std::vector<Glyph> glyphs;
        struct Flake { double x = 0, y = 0; int speed = 0x80, alpha = 0; }; // type 11 snow (0x429640)
        std::vector<Flake> flakes;
        uint32_t rng_seed = 0x13579bdfu;
        int spawn_tick = 0;
    };
    std::map<int, ParfaitEffectView> parfait_fx_views_;
    int pf_staff_cursor_ = 600; // DAT_00e99508: accumulated height of Staff.ani roll (0x40ccb0)
    int pf_bgm_anchor_ms_ = 0;  // CMain+0x48: shared BGM sync timestamp for Type 6 Staff.ani roll (0x40cd79)
    int64_t cursor_ticks_ = 0;
    int64_t cursor_frame_ = -1;
    int64_t last_pointer_move_ = 0;
    bool mouse_used_ = false, mode_bar_shown_ = false; // [0x57eecb]; the auto / skip bar's state 2
    int mouse_idle_ = 0;
    void step_mode_bar_state();
    double pointer_x_ = 0, pointer_y_ = 0;

    // Panic mode (boss key F1: PanicMode.bmp / Fake.bmp fullscreen + window title col 8 + mute/pause).
    bool panic_mode_ = false;
    int panic_blink_ = 0;       // Aozora 0x410750: 0..63 (caret drawn when < 32)
    int64_t panic_blink_ms_ = 0;

    // CExit (Aozora 0x40b890 Exit.png / Parfait 0x40e030 Exit.bmp): 64-frame decel (total 2080) + exit voice wait.
    // Majikoi S (EXE 0x516490 / 0x55cd53 / 0x569c50): DAT_0082956e tracks whether System.bin #1 exit skit is running.
    bool exiting_ = false;
    bool exit_sent_ = false;
    bool in_exit_skit_ = false;
    int exit_c_ = 0, exit_step_ = 0;
    int64_t exit_frame_ = -1;
    bool start_exit_skit();
    void finish_exit();
    void draw_exit(DrawList& list);

    // CBGMName (0x458450 / 0x458750): top-right BGM track title toast with bouncing '♪' for 160 frames.
    struct BgmToast {
        std::string title;
        int frame = 0;      // 0..160 visible, then closing
        int fade = 0;       // 0..6
        bool closing = false;
        int note_y = 4;     // bounces on exact exe frames
    };
    std::optional<BgmToast> bgm_toast_;
    int64_t bgm_toast_frame_ = -1;

    // CDayWindow (0x45c000 / 0x45c060): date HUD alpha 0..256 stepped ±32/frame.
    int day_window_alpha_ = 0;
    int64_t line_fx_frame_ = -1;
    int64_t line_fx_ticks_ = 0;

    struct VirtualFrameKey {
        std::string file;
        int frame = -1;
        std::string mask_file;
        bool keyed = false;
        bool operator<(const VirtualFrameKey& o) const {
            if (file != o.file) return file < o.file;
            if (frame != o.frame) return frame < o.frame;
            if (mask_file != o.mask_file) return mask_file < o.mask_file;
            return keyed < o.keyed;
        }
    };
    std::map<TextureKey, int> texture_ids_;
    std::vector<TextureKey> textures_;
    std::map<int, std::vector<Engine::Piece>> frame_pieces_;
    std::map<std::pair<std::string, int>, std::vector<Engine::Piece>> spm_pieces_;
    std::map<VirtualFrameKey, int> virtual_frame_ids_;
    int next_virtual_frame_ = 100000;
    int resolve_legacy_interface(int anim, int64_t ticks);
    std::vector<Json> events_;
    DrawList list_;

    std::unique_ptr<OwnUi> own_ui_; // Platinum, BALDR FORCE; null in another game

    friend class GameScreen;
    friend class PlatinumUi;
    friend class ForceUi;
};

// An engine screen drawn over the game (save/load, config, extras lists, CG gallery).
class GameScreen {
public:
    explicit GameScreen(Game& game) : game_(game) {}
    virtual ~GameScreen() = default;
    virtual void draw(DrawList& list) = 0;
    virtual void pointer(int type, double x, double y, int button) = 0;
    virtual void wheel(double dy) { (void)dy; }
    // The save list's items docked in the save bar in play (SaveScreen only).
    virtual void draw_docked(DrawList& list, double x, double alpha) { (void)list; (void)x; (void)alpha; }
    virtual bool key(const std::string& name) { (void)name; return false; }
    // A system screen of the exe (save, load, config): drawn over the system-screen backdrop.
    virtual bool backdrop() const { return false; }
    // Its row of MenuWallpaper.dat (Engine::menu_wallpaper); -1: none.
    virtual int wallpaper() const { return -1; }
    // The exe's system screens slide their bars and items back out when they close (state 6 of
    // each object): begin_close() starts that, and Game keeps drawing the screen (without input)
    // until closed() says it is gone.
    virtual void begin_close() {}
    virtual bool closed() const { return true; }
    // Aozora / Parfait's backlog (CBackLogManager) is a screen: the touch bar's Log closes it.
    virtual bool is_backlog() const { return false; }
    std::function<void()> on_close;

protected:
    void close();
    Game& game_;
};


// --- The scroll bar (CScrollBar 0x4829e0; docs/engine-notes.md, "Scroll bar") ---
//
// One bar on the screen's right edge, made by the backlog (its height in pixels, 600 shown, 40 px
// a step), the save / load list (119 rows, 10 shown, 1 row) and the config column (its height,
// 500 shown, 40 px). It slides in like the other bars: x = 800 - 30 × c, alpha c, c going 0 → 1
// over (32 - [0x632ac8]) × 8 / 16 = 8 frames (0x482f10). Drawn (0x483050): its arrow buttons
// (CButton children, Button.dat rows 1 and 2), the track (column 180) at (x, 0), the thumb, then
// the arrow glows (columns 184 / 185 at row 1 / 2's x and row 14 / 25's y) at a pulse (mode 4, 64
// frames, 0 → 256, counted once the slide is over) while the list can still scroll that way. The
// thumb (0x483390) is columns 181 / 182 / 183: the top piece, the middle one repeated, the bottom
// one at the end, max(column 43, track × shown / total) long; the track is y 35 to 600 - column
// 42 - 35 (+0xbc = 500), the thumb at 35 + (track - thumb) × pos / (total - shown). Clicks (the
// button switch at 0x42958f): an arrow (rows 1 / 14 up, 2 / 25 down) or a wheel notch moves 2
// steps (the screen's entry in 0x57a800, +0x14; 0x42ec60, 0x42edd0); the track above or below the
// thumb one page (0x42ef20, 0x42f150); a press on the thumb drags it while the left button is
// held: pos = pos at the press + (total - shown) × (y - y at the press) / (track - thumb)
// (0x428624). The position stays in [0, total - shown] (0x483320).
class ScrollBar {
public:
    ScrollBar(Game& game, int* pos, int total, int shown, int step);
    int max() const { return total_ - shown_; }
    void set(int v);
    void wheel(double dy);
    // c: the slide counter (0 → 1); frames: frames since the bar was made.
    void draw(DrawList& list, double c, int64_t frames);
    // A left press: true when it hit the bar (an arrow, the track or the thumb).
    bool press(double px, double py, double c);
    // A pointer move: true while the thumb is dragged.
    bool drag(double py);
    void release() { dragging_ = false; }
    // The help line (Button.dat column 6) of the arrow under the pointer, or "".
    std::string help(double px, double py, double c);

    static int SlideFrames() { return menu_frames(8, 16); }

private:
    static constexpr int TrackTop = 35;
    int width() const;
    double x(double c) const;
    int track() const;
    int thumb_length() const;
    int thumb_top() const;
    int height(int frame);
    bool in_button(int row, double x, double px, double py);
    void draw_glow(DrawList& list, int anim, int x_row, int y_row, double x, double alpha);

    Game& game_;
    int* pos_;
    int total_, shown_, step_;
    bool dragging_ = false;
    int drag_pos_ = 0, drag_y_ = 0;
    ExeButton arrows_[2];      // Button.dat rows 1 (up) and 2 (down)
    int64_t stepped_ = -1;     // the frame the arrows have been stepped to
};

std::unique_ptr<GameScreen> make_save_screen(Game& game, bool save);
std::unique_ptr<GameScreen> make_save_dock(Game& game);
std::unique_ptr<GameScreen> make_config_screen(Game& game);
std::unique_ptr<GameScreen> make_game_over_screen(Game& game, bool menu, bool again); // baldr_game_over.cpp
std::unique_ptr<GameScreen> make_battle_pause_screen(Game& game, bool again);
std::unique_ptr<GameScreen> make_baldr_setup_screen(Game& game);  // baldr_setup.cpp: before a battle
std::unique_ptr<GameScreen> make_baldr_finds_screen(Game& game);  // baldr_result.cpp: what was found
std::unique_ptr<GameScreen> make_baldr_result_screen(Game& game); // ... and how a battle went
std::unique_ptr<GameScreen> make_baldr_survived_screen(Game& game); // ... or the survival mode
// baldr_modes.cpp: the training's chapters; DiveX's modes or stories (-1: back); the stages of its hell or survival mode.
std::unique_ptr<GameScreen> make_baldr_training_screen(Game& game, std::function<void(int)> pick, std::function<void()> leave);
std::unique_ptr<GameScreen> make_baldr_plate_screen(Game& game, bool stories, std::function<void(int)> pick);
std::unique_ptr<GameScreen> make_baldr_stage_screen(Game& game, bool hell, std::function<void(int)> pick);
// The extras (CExtraMode): mode 0 CG, 1 music, 2 回想, 3 event; allowed: bit k for mode k; play(mode,
// entry): a 回想 or event picked, to run once the screen has closed.
std::unique_ptr<GameScreen> make_extras_screen(Game& game, int mode, int allowed, std::function<void(int, int)> play);
std::unique_ptr<GameScreen> make_parfait_title_screen(Game& game);
std::unique_ptr<GameScreen> make_parfait_select_map_screen(Game& game, const std::vector<Choice>& choices, bool is_map,
                                                           std::function<void(int)> pick);
std::unique_ptr<GameScreen> make_parfait_day_effect_screen(Game& game);
std::unique_ptr<GameScreen> make_parfait_event_sheet_screen(Game& game);
std::unique_ptr<GameScreen> make_aozora_event_chart_screen(Game& game, int focus_row);
// The play list's next entry after the one played last in that mode (-1: none; 0x48e980).
int extras_next_listed(int mode);
int extras_playlist_index(int mode);
int extras_playlist_count(int mode);
void extras_clear_playlist();
void extras_reset();

} // namespace nexas
