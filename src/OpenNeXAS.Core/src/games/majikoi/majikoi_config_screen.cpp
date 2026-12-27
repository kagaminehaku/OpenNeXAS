// Majikoi config screen (CConfigMenu 0x45a600).
#include "game.h"
#include "sakahari.h"
#include "ui/ui_shared.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>

namespace nexas {

using namespace screen_ui;

namespace {

// --- Config (CConfigMenu 0x45a600; docs/engine-notes.md, "Config menu") ---
//
// The four pages (System.dat columns 233-236: animations 68-71, SYSTEM 690, MESSAGE 970, SOUND
// 427, KEY 607 high) are one column, scrolled inside y 35-535 from y 35 - the scroll position
// ([0x63282c], kept between openings); it slides in from x -48 at alpha 0 over 8 frames (0x45aa50).
// Each Button.dat row is a control centred at (X, Y) on its page (the exe makes a CButton or a
// CSlider per row, 0x45a7df). The title bar (column 239: CONFIG MENU) and the tab bar (column 202,
// rows 44-48 on it) slide in like the save list's; the scroll bar (ScrollBar above) is made for the
// column's height, 600 - column 42 - 70 = 500 px shown, 40 px a step (0x439721). Not from the exe
// yet: how a row's kind and page are chosen (the 0x14-byte head of the exe's Button entries), the
// radio / check / key-box behaviour and the setting each slider maps to (the auto speed, the
// window opacity).

class ConfigScreen : public GameScreen {
public:
    explicit ConfigScreen(Game& game)
        : GameScreen(game), opened_frame_(game.now() * 60 / 1000), scroll_(game.settings().config_scroll),
          bar_(game, &scroll_, static_cast<int>(page_top(game.profile().is_baldr_sky() ? 5 : 4)),
               static_cast<int>(H) - game.profile().ui_number(42, 30) - 70, 40) {
        config_strings_ = game_.engine().int_table("ConfigString.dat");
        if (game.profile().id == "MATERIALBRAVE" && config_strings_.size() > 10)
            config_strings_.erase(config_strings_.begin() + 10); // the gamepad's START, which Majikoi S has no row for
        font_colors_ = game_.engine().font_colors();
        if (game_.profile().is_fossette() && font_colors_.size() > GameProfile::FossetteColourGroups) font_colors_.resize(GameProfile::FossetteColourGroups);
        sample_color_group_ = game_.engine().char_color_group(game_.profile().ui_number(497, 476));
        build();
    }
    bool backdrop() const override { return true; }

    void draw(DrawList& list) override;
    void pointer(int type, double x, double y, int button) override;
    void wheel(double dy) override { bar_.wheel(dy); }
    bool key(const std::string& name) override;

private:
    enum class Kind { Slider, Radio, Check, Key, Button, GlobalFlagRadio };
    struct Control {
        int row;        // canonical Settings key (Majikoi 1 row, or 1000 + S row for S-only controls)
        Json def;
        Kind kind;
        int group;
        int index;
        double top;     // the page's top in the column
        int max_steps = 0;
        ExeButton button;
        // BALDR SKY rows: options keep their own group/default; sliders and colour rows use
        // the canonical Majikoi 1 keys above so Settings::option/slider() still drive the game.
        bool baldr = false;
        int baldr_default_index = -1;
        int baldr_default_check = -1; // -1 = use Settings::option(row)
        bool baldr_invert_check = false;
        double x() const { return def["X"].as_double(); }
        double y() const { return top + def["Y"].as_double(); }
        double width() const { return def["Width"].as_double(); }
        int on() const { return def["On"].as_int(-1); }
        int off() const { return def["Off"].as_int(-1); }
        int extra() const { return def["Extra"].as_int(-1); }
        std::string help() const { return def["Help"].as_string(); }
    };

    static constexpr double PageTop = 35;
    const double TabY = game_.profile().tab_bar_y(H), PageBottom = TabY; // 535 of 600
    static constexpr double ScrollX = 770;

    void build();
    void build_baldr();
    bool baldr() const { return game_.profile().is_baldr_sky(); }
    int page_count() const { return baldr() ? 5 : 4; }
    int tab_count() const { return baldr() ? 6 : 5; }
    int tab_row(int k) const { return baldr() ? 107 + k : 44 + k; }
    int page_frame_id(int page) const {
        return baldr() ? 65 + page : game_.profile().ui_number(233 + page, 68 + page);
    }
    int message_page() const { return baldr() ? 2 : 1; }
    int key_page() const { return baldr() ? 4 : 3; }
    int option_index(const Control& c) const;
    bool check_on(const Control& c) const;
    void set_check(const Control& c, bool on);
    void scroll_to(double v) { bar_.set(static_cast<int>(v)); }
    Control* control_at(double px, double py); // page coordinates
    int slider_steps(const Control& c) const;  // the slider's value as the exe keeps it, 0..maximum
    void step_controls();
    void hover(ExeButton* b);
    bool draw_spm_tab(DrawList& list, int k, const Json& row, double tab_x, double opacity);
    int tab_at(double x, double y); // the tab bar's button (rows 44-48) under the point, or -1
    double slider_value(int row) const;
    void set_slider(int row, double v, int max_steps);
    // 0x465320: value = (x - the track's x + width / maximum / 2) × maximum / width, kept in 0..maximum.
    void drag_slider(const Control& c, double x);
    void press_button(int row);
    void close_config() {
        capturing_ = -1;
        game_.settings().config_scroll = scroll_;
        game_.save_settings();
        close();
    }
    void add_system_voices(int first);
    double page_top(int page);   // a page's top in the column
    // The bars' and the column's counter, 0 → 1 over 8 frames; after closing it counts back to 0
    // (0x45aa64, state 6) and the menu goes.
    double slide() const {
        int64_t now = game_.now() * 60 / 1000;
        int n = menu_frames(8, 16);
        int64_t open = std::min<int64_t>(n, (closing_ < 0 ? now : closing_) - opened_frame_);
        if (closing_ >= 0) open = std::max<int64_t>(0, open - (now - closing_));
        return static_cast<double>(open) / n;
    }
    void begin_close() override {
        if (closing_ < 0) closing_ = game_.now() * 60 / 1000;
        hover(nullptr);
    }
    bool closed() const override { return closing_ >= 0 && slide() <= 0; }
    int64_t closing_ = -1;

    int64_t opened_frame_;
    int scroll_;
    ScrollBar bar_;
    std::vector<Control> controls_;
    int capturing_ = -1;
    Control* dragging_ = nullptr;
    int focus_ = -1;                // focused control index (keyboard nav / slider grab)
    bool grabbed_ = false;          // CSlider keyboard-grabbed state ([[0x632ce8]+0xec] == 2)
    int system_hover_ = -1;
    int64_t frame_ = -1;            // the 1/60 s frames the controls have been stepped to
    ExeButton* hovered_ = nullptr;
    std::array<ExeButton, 6> tabs_;  // the tab bar's CButtons, Button.dat rows 44-48 (Baldr 107-112)

    // サンプルメッセージ (CConfigString type 0, update 0x45b7e0): while row 129's switch is on, the
    // strings of System.dat columns 27-31 (the empty ones skipped, in turn) are typed one at a time
    // as a text of type 0x2000 at ConfigString.dat row 0 (40, 219) of its page, at the text speed;
    // once typed, each stays the auto mode's wait ((2 × glyphs + 100) × (32 - auto speed) / 20 + 1
    // frames, 0x45ba0a) and fades out over 6 frames (0x469b40) while the next one starts.
    struct Sample {
        MessageText text;
        std::vector<int> times;
        int64_t start = 0, typed = -1, out = -1;
    };
    std::optional<Sample> sample_;
    std::vector<Sample> samples_out_;
    int sample_next_ = 0;
    std::vector<std::vector<int>> config_strings_;
    std::vector<Engine::FontColorEntry> font_colors_;
    int sample_color_group_ = -1;
    uint32_t font_color_rgb(int group) const;
    void draw_config_strings(DrawList& list, double left, double top, double c_open);
    void step_sample(int64_t frame);
    void draw_sample(DrawList& list, double x, double y, int64_t frame);
};

uint32_t ConfigScreen::font_color_rgb(int group) const {
    if (group < 0 || group >= static_cast<int>(font_colors_.size())) return 0xFFFFFFu;
    int base = 200 + 4 * group;
    auto ch = [&](int k) {
        int v = static_cast<int>(std::lround(slider_value(base + k) * 16));
        return static_cast<uint32_t>(std::clamp(v * 16, 0, 255));
    };
    uint32_t rgb = ch(0) << 16 | ch(1) << 8 | ch(2);
    return rgb == 0 ? 1 : rgb; // 0x408cd0: an all-zero colour gets blue 1
}

void ConfigScreen::step_sample(int64_t frame) {
    const Settings& s = game_.settings();
    const GameProfile& prof = game_.profile();
    samples_out_.erase(std::remove_if(samples_out_.begin(), samples_out_.end(),
                                      [&](const Sample& o) { return frame - o.out >= 6; }),
                       samples_out_.end());
    // Row 129 (0x42c167) flips [0x632954] and calls CConfigString::refresh (0x45bb90), which frees
    // the sample CString and resets its index and wait counter.
    if (s.option(129) == 0) {
        sample_.reset();
        samples_out_.clear();
        sample_next_ = 0;
        return;
    }
    if (sample_) {
        Sample& cur = *sample_;
        int elapsed = static_cast<int>((frame - cur.start) * 1000 / 60);
        if (cur.typed < 0 && (cur.times.empty() || elapsed >= cur.times.back())) cur.typed = frame;
        if (cur.typed >= 0) {
            int glyphs = cur.text.new_glyphs();
            int wait = (2 * glyphs + 100) * (32 - std::clamp(s.auto_speed, 0, 32)) / 20 + 1;
            if (frame - cur.typed >= wait) {
                cur.out = frame;
                samples_out_.push_back(std::move(cur));
                sample_.reset();
            }
        }
        return;
    }
    auto text_of = [&](int i) { return prof.ui_text(27 + i, ""); };
    if (text_of(sample_next_).empty()) return; // 0x45b885
    Sample next;
    next.text = MessageText::parse(text_of(sample_next_));
    next.times = next.text.schedule(s.text_speed, s.option(Settings::PunctuationWaitRow) == 0);
    next.start = frame;
    sample_ = std::move(next);
    for (int k = 0; k < 5; ++k) { // the next non-empty one (0x45b960)
        sample_next_ = (sample_next_ + 1) % 5;
        if (!text_of(sample_next_).empty()) break;
    }
}

// The sample message (type 0x2000 → size group 1, columns 428-431: 20 × 27, gap 14; width =
// System.dat column 11 = 800, colour = character System.dat column 497's FontColor, 0x45b8af).
void ConfigScreen::draw_sample(DrawList& list, double x, double y, int64_t frame) {
    const GameProfile& prof = game_.profile();
    TextStyle st;
    st.char_width = prof.ui_number(428, 20) + prof.ui_number(430, 0);
    st.font_size = prof.ui_number(429, 27);
    st.row_pitch = st.font_size + prof.ui_number(431, 14);
    st.max_row_width = prof.width;
    uint32_t rgb = font_color_rgb(sample_color_group_);
    st.top = st.bottom = 0xFF000000u | rgb;
    st.gradient = false;
    auto draw_one = [&](const Sample& smp, double alpha) {
        int elapsed = static_cast<int>((frame - smp.start) * 1000 / 60), visible = 0;
        while (visible < static_cast<int>(smp.times.size()) && smp.times[visible] <= elapsed) ++visible;
        draw_text(list, smp.text.text, smp.text.sizes, st, x, y + Game::GlyphTop, visible, alpha);
    };
    for (const auto& o : samples_out_) draw_one(o, static_cast<double>(256 * (6 - (frame - o.out)) / 6) / 256);
    if (sample_) draw_one(*sample_, 1);
}

// How まじこい.exe treats each config row. The heads of Button.dat rows 0-199 are filled by the
// system init (0x4026a0, copied at 0x40776b; tools/re/btnheads.py): +0 the kind (12 CButton, 13
// CSlider), +0xc the setting's variable, +0x10 a button's value or a slider's maximum; rows 200 on
// are added at 0x4077fb-0x407cf9: per character 4 text-colour rows from row 200 (R / G / B
// sliders, maximum 16, and a default button), then one voice switch each (from row 200 + 4 × the
// colour characters = 244). A button acts by its row in the button switch (0x42958f): the rows
// sharing a variable are a radio group, each setting it to its value (0x42ba91); a check toggles
// its variable between 0 and 1 (0x42c2e9); rows 161-175 take a key (0x42bbae); 89, 129, 135, 136
// and the colour defaults have their own handlers. The config menu makes a control for every
// kind-12 / 13 row with a picture (column 3 or 5, 0x45a7ad), on the page whose height the system
// init added to its Y (0x407d19-0x407f12: rows 120-151 and the colour rows below SYSTEM, 152-160
// and the voice rows below MESSAGE, 161-199 below SOUND).
namespace config_rows {
constexpr int ColourFirst = 200, ColourCharacters = 11, VoiceFirst = ColourFirst + 4 * ColourCharacters, VoiceLast = 272;

int slider_max(int row) {
    if (row >= ColourFirst && row < VoiceFirst) return (row - ColourFirst) % 4 < 3 ? 16 : 0;
    switch (row) {
    case 86: case 87: case 88: return 16;  // the backdrop's colour (0x632acc-0x632ad4)
    case 90: case 91: case 92: case 93: case 94: case 95:
    case 120: case 130: case 150: case 152: case 153: case 154: case 155: case 156: case 157: return 32;
    case 133: return 8;                     // skip speed (0x632984)
    default: return 0;
    }
}

bool check(int row) {
    switch (row) {
    case 84: case 85: case 127: case 128: case 131: case 132: case 134: case 151: case 158: case 159: case 160: return true;
    default: return row >= VoiceFirst && row <= VoiceLast;
    }
}

// The radio groups' rows, in row order (each group shares one variable).
const std::vector<std::vector<int>>& radio_groups() {
    static const std::vector<std::vector<int>> g = [] {
        std::vector<std::vector<int>> v = {{68, 69, 70}, {71, 72, 73}, {121, 122}, {123, 124}, {125, 126},
                                           {137, 138, 139, 140}, {141, 142, 143}, {144, 145, 146}, {147, 148, 149}};
        for (int r = 74; r <= 118; r += 2)
            if (r < 84 || r > 95) v.push_back({r, r + 1}); // 74-83 and 96-119 in pairs
        for (int r = 176; r <= 196; r += 4) v.push_back({r, r + 1, r + 2, r + 3});
        return v;
    }();
    return g;
}

int page(int row) {
    if (row >= 68 && row <= 119) return 0;
    if ((row >= 120 && row <= 151) || (row >= ColourFirst && row < VoiceFirst)) return 1;
    if ((row >= 152 && row <= 160) || (row >= VoiceFirst && row <= VoiceLast)) return 2;
    if (row >= 161 && row <= 199) return 3;
    return -1;
}
} // namespace config_rows

// Majikoi S config rows (Button.dat 88..384, verified against Button.dat dump and CConfigMenu 0x4fb930).
// Shared settings map to Majikoi 1 canonical keys; S-only controls keep 1000 + raw_row.
namespace config_rows_s {
struct RowSpec {
    int page = -1;
    int key = -1;
    int group = -1;
    int index = 0;
    int slider_max = 0;
    bool is_check = false;
    bool is_key = false;
    bool is_radio = false;
};

struct RadioDef {
    int first;
    int count;
    int canonical_group;
};

const std::vector<RadioDef>& radios() {
    static const std::vector<RadioDef> r = {
        {88, 3, Settings::ScreenModeRow},  // fullscreen / aspect / window
        {91, 2, 1091},                     // boot auto-load
        {93, 2, Settings::QuickSaveBarRow}, // quick save panel ([0x82a0d8] / [0x67c518])
        {95, 2, 1095},                     // quick config panel
        {97, 2, 1097},                     // NEW icon
        {99, 2, Settings::HelpRow},        // help chip
        {101, 2, 80},                      // info messages
        {103, 2, 1103},                    // voice gauge
        {105, 2, 1105},                    // auto gauge
        {107, 2, Settings::BgmTitleRow},   // BGM title toast
        {109, 2, 1109},                    // loading icon
        {118, 5, Settings::CursorRow},     // cursor A / B / C / D / OS
        {123, 3, 1123},                    // wheel scroll speed
        {137, 2, 96},                      // confirm save
        {139, 2, 98},                      // confirm load
        {141, 2, 100},                     // confirm qsave
        {143, 2, 102},                     // confirm qload
        {145, 2, 104},                     // confirm move
        {147, 2, 106},                     // confirm delete
        {149, 2, 108},                     // confirm defaults
        {151, 2, 110},                     // confirm prev choice
        {153, 2, 112},                     // confirm next choice
        {155, 2, 1155},                    // confirm quick jump
        {157, 2, 114},                     // confirm title
        {159, 2, 116},                     // confirm quit
        {161, 2, 1161},                    // autosave on choice
        {163, 2, 1163},                    // autosave before load
        {165, 2, 1165},                    // autosave on overwrite
        {168, 2, Settings::SkipModeRow},   // all / read-only skip
        {170, 2, Settings::PunctuationWaitRow},
        {172, 2, Settings::UnderlineRow},
        {186, 2, 1186},                    // stop next-choice on unread
        {191, 4, 137},                     // text gradient
        {195, 3, 141},                     // text bold
        {198, 3, 144},                     // text outline
        {201, 3, 147},                     // text shadow
        {205, 2, 1205},                    // read icon
        {207, 2, 1207},                    // wait icon
        {237, 4, Settings::RightClickRow},
        {241, 4, Settings::WheelRow},
        {245, 4, Settings::BButtonRow},
        {249, 4, Settings::CButtonRow},
        {253, 4, Settings::CtrlRow},
        {257, 4, Settings::ShiftRow},
    };
    return r;
}

constexpr int ColourFirst = 261;

RowSpec classify(int raw, int colours = 12, int voices = 76) {
    RowSpec s;
    const int voice_first = ColourFirst + 4 * colours;
    if (raw >= 88 && raw <= 166) s.page = 0;
    else if ((raw >= 167 && raw <= 210) || (raw >= ColourFirst && raw < voice_first)) s.page = 1;
    else if ((raw >= 211 && raw <= 221) || (raw >= voice_first && raw < voice_first + voices)) s.page = 2;
    else if (raw >= 222 && raw <= 260) s.page = 3;
    else return s;

    // The characters' font colours (S: 12 groups, 261..308 -> canonical 200..247).
    if (raw >= ColourFirst && raw < voice_first) {
        s.key = 200 + (raw - ColourFirst);
        s.group = s.key;
        s.slider_max = ((raw - ColourFirst) % 4 < 3) ? 16 : 0;
        return s;
    }
    // The characters' voice switches (S: 76, 309..384).
    if (raw >= voice_first) {
        s.key = 1309 + (raw - voice_first);
        s.group = s.key;
        s.is_check = true;
        return s;
    }
    // Sliders
    switch (raw) {
    case 127: s.key = 86; s.slider_max = 16; break;
    case 128: s.key = 87; s.slider_max = 16; break;
    case 129: s.key = 88; s.slider_max = 16; break;
    case 131: s.key = 90; s.slider_max = 32; break;
    case 132: s.key = 91; s.slider_max = 32; break;
    case 133: s.key = 92; s.slider_max = 32; break;
    case 134: s.key = 93; s.slider_max = 32; break;
    case 135: s.key = 94; s.slider_max = 32; break;
    case 136: s.key = 95; s.slider_max = 32; break;
    case 167: s.key = 120; s.slider_max = 32; break;
    case 179: s.key = 130; s.slider_max = 32; break;
    case 183: s.key = 133; s.slider_max = 8; break;
    case 204: s.key = 150; s.slider_max = 32; break;
    case 211: s.key = 152; s.slider_max = 32; break;
    case 212: s.key = 153; s.slider_max = 32; break;
    case 213: s.key = 154; s.slider_max = 32; break;
    case 214: s.key = 155; s.slider_max = 32; break;
    case 215: s.key = 1215; s.slider_max = 32; break;
    case 216: s.key = 156; s.slider_max = 32; break;
    case 217: s.key = 1217; s.slider_max = 32; break;
    case 220: s.key = 157; s.slider_max = 32; break;
    default: break;
    }
    if (s.slider_max > 0) {
        s.group = s.key;
        return s;
    }
    // Checkboxes
    switch (raw) {
    case 174: s.key = Settings::ReadTextAtOnceRow; s.is_check = true; break;
    case 175: s.key = 128; s.is_check = true; break;
    case 180: s.key = 131; s.is_check = true; break;
    case 181: s.key = 132; s.is_check = true; break;
    case 184: s.key = 134; s.is_check = true; break;
    case 209: s.key = Settings::SimpleCgWindowRow; s.is_check = true; break;
    case 218: s.key = 158; s.is_check = true; break;
    case 219: s.key = 159; s.is_check = true; break;
    case 221: s.key = 160; s.is_check = true; break;
    case 111: case 112: case 113: case 114: case 115: case 116: case 117: case 126:
    case 176: case 177: case 182: case 185: case 210:
        s.key = 1000 + raw;
        s.is_check = true;
        break;
    default: break;
    }
    if (s.is_check) {
        s.group = s.key;
        return s;
    }
    // Key bindings (222..236 -> canonical 161..175)
    if (raw >= 222 && raw <= 236) {
        s.key = 161 + (raw - 222);
        s.group = s.key;
        s.is_key = true;
        return s;
    }
    // Radios
    for (const auto& r : radios()) {
        if (raw >= r.first && raw < r.first + r.count) {
            s.key = r.canonical_group + (raw - r.first);
            s.group = r.canonical_group;
            s.index = raw - r.first;
            // S EXE 0x58279c..0x5828a8 ([0x82a1e8], rows 191..194) & A-1 EXE 0x4543b0..0x4544bc ([0x67c628], rows 204..207):
            // Button.dat orders X left-to-right as 無効(0), 明るめ(3), 標準(2), 暗め(1) while keeping mode values 0..3 (0x503b48 / 0x4dd839).
            if (r.first == 191) {
                static constexpr int kGradValues[4] = {0, 3, 2, 1};
                s.index = kGradValues[raw - 191];
            }
            s.is_radio = true;
            return s;
        }
    }
    // Action buttons
    switch (raw) {
    case 130: s.key = 89; break;   // reset backdrop colour
    case 178: s.key = 129; break;  // sample message toggle
    case 189: s.key = 135; break;  // previous font
    case 190: s.key = 136; break;  // next font
    default: s.key = 1000 + raw; break;
    }
    s.group = s.key;
    return s;
}
} // namespace config_rows_s

// Majikoi A config rows (EXE A-1 0x44fa60 fills 275 fixed Button entries, 0x48 bytes each, then
// adds rows by loop; CConfigMenu 0x4cdbf0:10526 and CButton::Draw 0x4cc140 skip any row whose On and
// Extra animations are both -1). The fixed rows are S's (173 pairs, 0 var conflicts) moved by the
// rows A inserts:
//   - 91..98: window size radios ([0x67bf68] = 1..8, EXE A-1 0x44fa60 / 0x4cc140:10029; rows 92..96
//     have anims 247..256 for 640x480..1600x1200, while 91, 97, 98 have -1 anims and are skipped);
//   - 119: unfocused window run check ([0x67c53c], default System.dat col 111 = 1, EXE A-1 0x45254a /
//     0x4943a5 / 0x4952a0:8934; stored at 3119);
//   - 176..179: stand eye-blink / voice lip-sync radios ([0x67c6c8] / [0x67c6cc], -1 anims in Button.dat);
//   - 222: show CFace even when a stand of the same character is on screen ([0x67c6c4] with System.dat
//     col 172, EXE A-1 0x454a0e / 0x4945df / 0x4cfa20; stored at 3222).
// Dynamic blocks from 0x113 (275) (EXE A-1 0x44fa60:8606-8706, 0x4cdbf0:10531-10596):
//   - 4 rows per FontColor.dat row (0x12 R/G/B sliders max 16 + 0x10 default button, 15 * 4 = 60);
//   - System.dat col 705 voice switches ([0x676960 + 4*sw]), followed by a 2nd col 705 run of "？？？"
//     masked-name switches for unmet characters (not shown here, matching config_rows_s);
//   - 2 * SystemVoice.dat rows ([0x677dec] -> [0x67c678], col 218: 2 rows -> 4 Button.dat tail rows with
//     out-of-range anims 509..510 -> frame -1, not drawn) and 2 * Mascot.dat rows ([0x677e0c] ->
//     [0x676950 + 4*n], col 220: 0 rows in all 5 parts), then ButtonEx.dat ([0x677e6c] -> [0x67663c], 4 rows).
namespace config_rows_a {
constexpr int ColourFirst = 275;

// Majikoi S row for a fixed A row, or -1 for a row S does not have.
int to_s(int row) {
    if (row >= 88 && row <= 90) return row;
    if (row >= 99 && row <= 118) return row - 8;
    if (row >= 120 && row <= 175) return row - 9;
    if (row >= 180 && row <= 221) return row - 13;
    if (row >= 223 && row <= 274) return row - 14;
    return -1;
}

config_rows_s::RowSpec classify(int row, int colours, int voices) {
    config_rows_s::RowSpec s;
    if (int sr = to_s(row); sr >= 0) {
        s = config_rows_s::classify(sr);
        return s;
    }
    if (row >= ColourFirst && row < ColourFirst + 4 * colours) {
        s.page = 1;
        s.key = 200 + (row - ColourFirst);
        s.group = s.key;
        s.slider_max = ((row - ColourFirst) % 4 < 3) ? 16 : 0;
        return s;
    }
    int vfirst = ColourFirst + 4 * colours;
    if (row >= vfirst && row < vfirst + voices) {
        s.page = 2;
        s.key = 1309 + (row - vfirst); // the same keys as S's switches (Game::request, Settings defaults)
        s.group = s.key;
        s.is_check = true;
        return s;
    }
    // EXE A-1 0x44fa60 / 0x4cc140: rows 91..98 are window-size radios ([0x67bf68]); build() skips 91, 97, 98 (-1 anims).
    if (row >= 91 && row <= 98) {
        s.page = 0;
        s.key = 3091 + (row - 91);
        s.group = 3091;
        s.index = row - 91;
        s.is_radio = true;
        return s;
    }
    // Rows 176..179 have -1 anims in Button.dat (skipped). Rows 119 ([0x67c53c]) and 222 ([0x67c6c4]) are checks.
    if (row == 119 || row == 222) {
        s.page = row == 119 ? 0 : 1;
        s.key = 3000 + row;
        s.group = s.key;
        s.is_check = true;
    }
    return s;
}
} // namespace config_rows_a

int ConfigScreen::option_index(const Control& c) const {
    const Settings& s = game_.settings();
    if (c.baldr) {
        if (auto it = s.options.find(c.group); it != s.options.end()) return it->second;
        if (c.baldr_default_index >= 0) return c.baldr_default_index;
    }
    return s.option(c.group);
}

bool ConfigScreen::check_on(const Control& c) const {
    const Settings& s = game_.settings();
    if (!c.baldr) return s.option(c.row) != 0;
    if (auto it = s.options.find(c.row); it != s.options.end())
        return (it->second != 0) != c.baldr_invert_check;
    if (c.baldr_default_check >= 0) return c.baldr_default_check != 0;
    return (s.option(c.row) != 0) != c.baldr_invert_check;
}

void ConfigScreen::set_check(const Control& c, bool on) {
    bool raw = c.baldr && c.baldr_invert_check ? !on : on;
    game_.settings().options[c.row] = raw ? 1 : 0;
}

// BALDR SKY Dive1/Dive2 config rows: Button.dat 587-891 (five pages) and the Dive1
// CConfigMenu/system-init heads documented in docs/adding-a-game.md. Controls keep the
// exe's head kind, maximum and radio/check/toggle behaviour; the five-page layout, tab
// rows 107-112, ConfigString rows 1-34 and the dynamic colour/voice rows are in the raw file.
void ConfigScreen::build_baldr() {
    auto add = [&](int raw, int page, Kind kind, int row, int group, int index, int max,
                   int def_index, int def_check, bool invert) {
        if (page < 0 || page >= page_count()) return;
        Json d = game_.raw_button_def(raw);
        if (d.is_null() || (d["On"].as_int(-1) < 0 && d["Extra"].as_int(-1) < 0)) return;
        controls_.push_back({row, d, kind, group, index, page_top(page), max});
        Control& c = controls_.back();
        c.baldr = true;
        c.baldr_default_index = def_index;
        c.baldr_default_check = def_check;
        c.baldr_invert_check = invert;
        c.button = ExeButton::of(d);
    };
    auto slider = [&](int raw, int page, int key, int max) {
        add(raw, page, Kind::Slider, key, key, 0, max, -1, -1, false);
    };
    auto radio = [&](int raw, int page, int group, int index, int def_index) {
        add(raw, page, Kind::Radio, group, group, index, 0, def_index, -1, false);
    };
    auto pair = [&](int raw, int page, int group, int def_index) {
        radio(raw, page, group, 0, def_index);
        radio(raw + 1, page, group, 1, def_index);
    };
    auto check = [&](int raw, int page, int key, int def_check, bool invert = false) {
        add(raw, page, Kind::Check, key, key, 0, 0, -1, def_check, invert);
    };
    auto button = [&](int raw, int page, int key) {
        add(raw, page, Kind::Button, key, key, 0, 0, -1, -1, false);
    };
    auto key_row = [&](int raw, int page, int key) {
        add(raw, page, Kind::Key, key, key, 0, 0, -1, -1, false);
    };

    // Page 0: System (raw 587-659).
    for (int i = 0; i < 3; ++i) radio(587 + i, 0, Settings::ScreenModeRow, i, 2);
    for (int i = 0; i < 5; ++i) radio(590 + i, 0, Settings::CursorRow, i, 0);
    for (int i = 0; i < 3; ++i) radio(595 + i, 0, 595, i, 1); // wheel speed (values 1/2/4)
    pair(598, 0, 598, 1);                                      // auto load (default off = title)
    pair(600, 0, Settings::QuickSaveBarRow, 0);                // quick save panel
    pair(602, 0, 602, 0);                                      // quick config panel
    pair(606, 0, Settings::HelpRow, 0);
    pair(608, 0, 80, 0);                                       // info messages
    pair(610, 0, Settings::BgmTitleRow, 1);
    check(612, 0, 1126, -1);                                   // hide cursor when idle
    check(613, 0, 613, 1);                                     // ask to save at chapter end
    check(614, 0, 614, 0);                                     // keep running while inactive
    check(615, 0, 615, 0);                                     // keep sounds while inactive
    slider(616, 0, 86, 16); slider(617, 0, 87, 16); slider(618, 0, 88, 16);
    button(619, 0, 89);                                        // reset menu colour
    slider(620, 0, 90, 32); slider(621, 0, 91, 32);            // menu opacity / interlacing
    slider(622, 0, 92, 32); slider(623, 0, 93, 32);
    slider(624, 0, 94, 32); slider(625, 0, 95, 32);            // effect speeds
    const int confirm_groups[11] = {96, 98, 100, 102, 104, 106, 108, 110, 112, 114, 116};
    for (int i = 0; i < 11; ++i) pair(626 + 2 * i, 0, confirm_groups[i], 0);
    const int autosave_default[6] = {0, 0, 0, 1, 1, 1};
    for (int i = 0; i < 6; ++i) pair(648 + 2 * i, 0, 648 + 2 * i, autosave_default[i]);

    // Page 1: Battle (raw 660-698).
    for (int i = 0; i < 5; ++i) radio(660 + i, 1, 660, i, 2); // difficulty
    check(665, 1, 665, 1);                                     // reduce SFX in battle dialog
    check(666, 1, 666, 0);                                     // only voices in battle dialog
    check(667, 1, 667, 0);                                     // don't draw menu when paused
    pair(668, 1, 668, 0);                                      // speed lines
    pair(670, 1, 670, 0);                                      // motion blur
    pair(672, 1, 672, 0);                                      // screen effects
    for (int i = 0; i < 4; ++i) radio(674 + i, 1, 674, i, 1); // simultaneous SFX (default 64)
    check(678, 1, 678, 1);                                     // transparent map objects
    for (int i = 0; i < 4; ++i) check(679 + i, 1, 679 + i, i < 3 ? 1 : 0); // equipment menu
    for (int i = 0; i < 8; ++i) check(683 + i, 1, 683 + i, 1); // shortcut bar conditions
    for (int i = 0; i < 4; ++i) check(695 + i, 1, 695 + i, 1);

    // Page 2: Message (raw 699-737 and colour rows 800-867).
    slider(699, 2, 120, 32);                                   // text speed
    pair(700, 2, Settings::SkipModeRow, 1);                     // all text / read only
    pair(702, 2, Settings::PunctuationWaitRow, 0);
    pair(704, 2, Settings::UnderlineRow, 0);
    check(706, 2, 706, 1); check(707, 2, 707, 0);
    check(708, 2, 708, 0); check(709, 2, 709, 0);
    button(710, 2, 129);                                       // sample text on/off
    slider(711, 2, 130, 32);                                   // auto speed
    check(712, 2, 712, 0); check(713, 2, 713, 0);               // auto-mode choices / voice wait
    slider(714, 2, 133, 8);                                   // skip speed
    check(715, 2, 715, 0);                                     // skip-mode choices
    // 716/717 (font prev/next) have no picture in the Steam table, so CConfigMenu skips them.
    for (int i = 0; i < 4; ++i) radio(718 + i, 2, 137, i, 3);  // text gradient
    for (int i = 0; i < 3; ++i) radio(722 + i, 2, 722, i, 0);  // text width normal/big/max
    for (int i = 0; i < 3; ++i) radio(725 + i, 2, 144, i, 1);  // outline none/min/max
    for (int i = 0; i < 3; ++i) radio(728 + i, 2, 147, i, 1);  // shadow none/min/max
    slider(731, 2, 150, 32);                                   // window opacity
    radio(733, 2, 733, 0, 0); radio(734, 2, 733, 1, 0);        // read-status icon display/hide
    radio(735, 2, 735, 0, 0); radio(736, 2, 735, 1, 0);        // input-cursor icon display/hide
    check(737, 2, 737, 1);                                     // all messages in the "Others" colour
    const int colors = static_cast<int>(font_colors_.size());
    for (int g = 0; g < colors; ++g) {
        for (int k = 0; k < 3; ++k) slider(800 + 4 * g + k, 2, 200 + 4 * g + k, 16);
        button(800 + 4 * g + 3, 2, 203 + 4 * g);
    }

    // Page 3: Sound (raw 738-753 and the 17 character voice switches at 868-884).
    slider(738, 3, 152, 32); slider(739, 3, 153, 32);           // master / BGM
    slider(740, 3, 154, 32); slider(741, 3, 155, 32);           // SFX / voice
    slider(742, 3, 742, 32); slider(743, 3, 743, 32);
    slider(744, 3, 744, 32); slider(745, 3, 156, 32);           // system SFX
    slider(746, 3, 746, 32); slider(747, 3, 747, 32);
    slider(748, 3, 748, 32);                                   // mascot voice (Steam row)
    check(749, 3, 158, -1); check(750, 3, 159, -1);             // duck BGM / SFX during voice
    slider(751, 3, 751, 32);                                   // voice playback speed (Steam row)
    check(753, 3, 160, -1, true);                              // inverted: Dive1 head 729 value 0 (0x5a0f8a), var [0x833c88]=1 (0x58d958), draw cmp 0x5d1797
    for (int i = 0; i < 17; ++i) check(868 + i, 3, 244 + i, -1);
    // 885-891 (SystemVoice rows) have no picture and are skipped by the exe's control loop.

    // Page 4: Input (raw 754-799).
    for (int i = 0; i < 4; ++i) key_row(754 + i, 4, 161 + i);   // A-D
    for (int i = 0; i < 4; ++i) key_row(758 + i, 4, 165 + i);   // gamepad A-D
    key_row(762, 4, 1762);                                     // gamepad Start
    for (int i = 0; i < 7; ++i) key_row(763 + i, 4, 169 + i);   // panic..config
    const int fn_groups[6] = {Settings::RightClickRow, Settings::WheelRow, Settings::BButtonRow,
                              Settings::CButtonRow, Settings::CtrlRow, Settings::ShiftRow};
    const int fn_defaults[6] = {4, 2, 4, 2, 2, 1};
    for (int g = 0; g < 6; ++g)
        for (int i = 0; i < 5; ++i) radio(770 + 5 * g + i, 4, fn_groups[g], i, fn_defaults[g]);
}

void ConfigScreen::build() {
    controls_.clear();
    if (baldr()) {
        build_baldr();
        // Dive1 has one check for each of these two icons, where Dive2 has a pair of buttons (show / hide).
        if (game_.profile().is_baldr_dive1())
            for (Control& c : controls_)
                if (c.row == 733 || c.row == 735) {
                    c.kind = Kind::Check;
                    c.baldr_default_check = 1;
                    c.baldr_invert_check = true;
                }
    } else if (game_.profile().is_majikoi_s_family()) {
        const bool is_a = game_.profile().generation == Generation::MajikoiA;
        const int colours = static_cast<int>(font_colors_.size());
        const int voices = game_.profile().voice_switch_count;
        const int last = is_a ? config_rows_a::ColourFirst + 4 * colours + voices - 1
                              : config_rows_s::ColourFirst + 4 * colours + voices - 1;
        for (int raw = 88; raw <= last; ++raw) {
            auto spec = is_a ? config_rows_a::classify(raw, colours, voices) : config_rows_s::classify(raw, colours, voices);
            if (spec.page < 0) continue;
            Json d = game_.raw_button_def(raw);
            if (d.is_null() || (d["On"].as_int(-1) < 0 && d["Extra"].as_int(-1) < 0)) continue;
            double top = page_top(spec.page);
            Kind kind = Kind::Button;
            if (spec.slider_max > 0) kind = Kind::Slider;
            else if (spec.is_check) kind = Kind::Check;
            else if (spec.is_key) kind = Kind::Key;
            else if (spec.is_radio) kind = Kind::Radio;
            controls_.push_back({spec.key, d, kind, spec.group, spec.index, top, spec.slider_max});
            controls_.back().button = ExeButton::of(d);
        }
        // Who speaks in the menus (DATA: only ZERO EXTREME and Material Brave have more than one): after the voice
        // switches, a second set of them for characters not met yet.
        if (!is_a) add_system_voices(config_rows_s::ColourFirst + 4 * colours + 2 * voices);
        // EXE 0x58468d: ButtonEx.dat adds extra config radio buttons backed by global flags (DAT_0083a5e0):
        // col 1 = page, col 2 = global flag index, col 3 = value, col 5..11 = X, Y, Width, On, Off, Extra, Help.
        Json ex = game_.engine().button_ex_defs();
        int ex_idx = 0;
        for (const auto& d : ex.items()) {
            int pg = d["Page"].as_int(-1);
            int flag = d["Flag"].as_int(-1);
            int val = d["Value"].as_int(0);
            int on = d["On"].as_int(-1);
            int extra = d["Extra"].as_int(-1);
            if (pg >= 0 && pg < 4 && flag >= 0 && (on >= 0 || extra >= 0)) {
                controls_.push_back({2000 + ex_idx, d, Kind::GlobalFlagRadio, flag, val, page_top(pg), 0});
                controls_.back().button = ExeButton::of(d);
            }
            ++ex_idx;
        }
    } else {
        using namespace config_rows;
        for (int row = 68; row <= VoiceLast; ++row) {
            int pg = page(row);
            if (pg < 0) continue;
            Json d = game_.button_def(row);
            if (d.is_null() || (d["On"].as_int(-1) < 0 && d["Extra"].as_int(-1) < 0)) continue;
            double top = page_top(pg);
            size_t before = controls_.size();
            if (int m = slider_max(row); m > 0) {
                controls_.push_back({row, d, Kind::Slider, row, 0, top, m});
            } else if (check(row)) {
                controls_.push_back({row, d, Kind::Check, row, 0, top, 0});
            } else if (row >= 161 && row <= 175) {
                controls_.push_back({row, d, Kind::Key, row, 0, top, 0});
            } else {
                Kind kind = Kind::Button;
                int first = row, index = 0;
                for (const auto& g : radio_groups()) {
                    auto it = std::find(g.begin(), g.end(), row);
                    if (it == g.end()) continue;
                    kind = Kind::Radio;
                    first = g.front();
                    index = static_cast<int>(it - g.begin());
                }
                controls_.push_back({row, d, kind, first, index, top, 0});
            }
            if (controls_.size() > before) controls_.back().button = ExeButton::of(d);
        }
        if (game_.profile().is_sakahari()) add_system_voices(SakahariSystemVoiceRow);
    }
    for (int k = 0; k < tab_count(); ++k) tabs_[k] = ExeButton::of(game_.button_def(tab_row(k)));
    hovered_ = nullptr;
}

// One of the characters of SystemVoice.dat, each with its row from `first` on. The last one is nobody.
void ConfigScreen::add_system_voices(int first) {
    auto speakers = game_.engine().load_table("SystemVoice.dat");
    if (!speakers || speakers->count() < 3) return;
    for (int k = 0; k < speakers->count(); ++k) {
        const int flag = speakers->get_int(k, 1); // the story of a character opens it
        if (flag >= 0 && game_.engine().vm().read_global_flag(flag) == 0) continue;
        Json d = game_.raw_button_def(first + k);
        if (d.is_null() || (d["On"].as_int(-1) < 0 && d["Extra"].as_int(-1) < 0)) continue;
        controls_.push_back({SakahariSystemVoiceRow + k, d, Kind::Radio, SakahariSystemVoiceRow,
                             !game_.profile().is_sakahari() && k == speakers->count() - 1 ? -1 : k, page_top(2), 0});
        controls_.back().button = ExeButton::of(d);
    }
}

// The pages' heights from their frames (Baldr: anims 65-69; Majikoi columns 233-236); the
// column is all pages one below the other.
double ConfigScreen::page_top(int page) {
    double top = 0;
    for (int k = 0; k < page; ++k) {
        const auto& p = game_.frame_pieces(game_.interface_frame(page_frame_id(k)));
        if (!p.empty()) top += p[0].dh;
    }
    return top;
}

double ConfigScreen::slider_value(int row) const {
    const Settings& s = game_.settings();
    switch (row) {
    case 120: return std::clamp(s.text_speed / 32.0, 0.0, 1.0);
    case 130: return std::clamp(s.auto_speed / 32.0, 0.0, 1.0);
    case 133: return std::clamp(s.skip_speed / 8.0, 0.0, 1.0);
    case 150: return s.window_opacity;
    case 152: return s.master_volume;
    case 153: return s.bgm_volume;
    case 154: return s.se_volume;
    case 155: return s.voice_volume;
    case 156: return s.system_volume;
    default: {
        int color_end = 200 + 4 * static_cast<int>(font_colors_.size());
        if (row >= 200 && row < color_end) { // FontColor.dat defaults (0x408b80)
            auto it = s.sliders.find(row);
            if (it != s.sliders.end()) return it->second;
            int idx = (row - 200) / 4, ch = (row - 200) % 4;
            if (idx < static_cast<int>(font_colors_.size()) && ch < 3) {
                int v = ch == 0 ? font_colors_[idx].r : ch == 1 ? font_colors_[idx].g : font_colors_[idx].b;
                return std::clamp(v, 0, 16) / 16.0;
            }
            return 1;
        }
        return s.slider(row);
    }
    }
}

void ConfigScreen::set_slider(int row, double v, int max_steps) {
    Settings& s = game_.settings();
    // The exe keeps a slider's value as a whole number from 0 to its maximum (the row's head).
    if (max_steps > 0) v = std::round(std::clamp(v, 0.0, 1.0) * max_steps) / max_steps;
    switch (row) {
    case 120: s.text_speed = static_cast<int>(std::lround(std::clamp(v, 0.0, 1.0) * 32)); break;
    case 130: s.auto_speed = static_cast<int>(std::lround(std::clamp(v, 0.0, 1.0) * 32)); break;
    case 133: s.skip_speed = static_cast<int>(std::lround(std::clamp(v, 0.0, 1.0) * 8)); break;
    case 150: s.window_opacity = v; break;
    case 152: s.master_volume = static_cast<float>(v); break;
    case 153: s.bgm_volume = static_cast<float>(v); break;
    case 154: s.se_volume = static_cast<float>(v); break;
    case 155: s.voice_volume = static_cast<float>(v); break;
    case 156: s.system_volume = static_cast<float>(v); break;
    default: s.sliders[row] = v; break;
    }
    game_.apply_settings();
}

void ConfigScreen::drag_slider(const Control& c, double x) {
    int m = c.max_steps, w = static_cast<int>(c.width());
    if (m <= 0 || w <= 0) return;
    int v = (static_cast<int>(std::floor(x)) - static_cast<int>(c.x()) + w / m / 2) * m / w;
    set_slider(c.row, std::clamp(v, 0, m) / static_cast<double>(m), m);
}

void ConfigScreen::press_button(int row) {
    // Row 89 (0x42c18a): restore backdrop colour from System.dat columns 19-21.
    if (row == 89)
        for (int r = 86; r <= 88; ++r) game_.settings().sliders.erase(r);
    // サンプルメッセージ (row 129, 0x42c167): flips [0x632954] and calls CConfigString::refresh(0)
    // (0x45ae80 → 0x45bb90), which deletes the active sample and resets the index.
    if (row == 129) {
        game_.settings().options[129] = game_.settings().option(129) ? 0 : 1;
        sample_.reset();
        samples_out_.clear();
        sample_next_ = 0;
    }
    // 文字のフォントタイプ (rows 135 / 136, 0x42bfb9 / 0x42bdd2).
    if (row == 135 || row == 136) game_.cycle_font(row == 135 ? -1 : 1);
    // デフォルト after each character's R/G/B sliders (0x408b80).
    int color_end = 200 + 4 * static_cast<int>(font_colors_.size());
    if (row >= 203 && row < color_end && (row - 203) % 4 == 0)
        for (int r = row - 3; r < row; ++r) game_.settings().sliders.erase(r);
}

// The control under a point of the column: a slider from 6 left of its track to 6 past its end,
// 12 above and below its line (0x465200); a button inside its picture (ExeButton::hit).
ConfigScreen::Control* ConfigScreen::control_at(double px, double py) {
    for (auto& c : controls_) {
        bool hit = c.kind == Kind::Slider
                       ? px >= c.x() - 6 && px < c.x() + c.width() + 6 && py >= c.y() - 12 && py < c.y() + 12
                       : c.button.hit(game_, c.x(), c.y(), px, py);
        if (hit) return &c;
    }
    return nullptr;
}

int ConfigScreen::slider_steps(const Control& c) const {
    int m = c.max_steps;
    return static_cast<int>(std::lround(std::clamp(slider_value(c.row), 0.0, 1.0) * m));
}

// Once a frame, as the menu's buttons and sliders do (0x459110).
void ConfigScreen::step_controls() {
    int64_t now = game_.now() * 60 / 1000;
    if (frame_ < 0) frame_ = now;
    for (; frame_ < now; ++frame_) {
        for (auto& c : controls_) c.button.step();
        for (auto& t : tabs_) t.step();
    }
}

// The pointer entering a control (0x42d982): it takes the hover (+0x15c, the old one lets go),
// SystemSE_Cursor plays and its help shows.
void ConfigScreen::hover(ExeButton* b) {
    if (b == hovered_) return;
    if (hovered_) hovered_->hovered = false;
    hovered_ = b;
    if (!b) return;
    b->hovered = true;
    game_.play_system_se(0);
}

// The tab bar (CTabBar 0x484510, column 202) at (30 × c - 30, 535); its buttons at their X on it.
int ConfigScreen::tab_at(double x, double y) {
    double tab_x = 30 * slide() - 30;
    for (int k = 0; k < tab_count(); ++k) {
        Json d = game_.button_def(tab_row(k));
        if (d.is_null()) continue;
        double bx = tab_x + d["X"].as_double();
        if (baldr()) {
            // Pictureless Steam tabs: approximate the active area with the row spacing.
            double by = d["Y"].as_double();
            double pitch = game_.raw_button_def(108)["X"].as_double() - game_.raw_button_def(107)["X"].as_double();
            if (x >= bx && x < bx + pitch && y >= by && y < H - game_.profile().ui_number(42, 30)) return k;
        } else if (tabs_[k].hit(game_, bx, TabY, x, y)) {
            return k;
        }
    }
    return -1;
}

// A tab of BALDR SKY's settings from TabBar.spm: the button (0 and 1, the wide one) and the names from 29 on, as the save
// list's from 21 on.
bool ConfigScreen::draw_spm_tab(DrawList& list, int k, const Json& row, double tab_x, double opacity) {
    if (row["On"].as_int(-1) >= 0) return false;
    const int box = game_.spm_frame("tabbar.spm", k == tab_count() - 1 ? 1 : 0), name = game_.spm_frame("tabbar.spm", 29 + k);
    double x0, y0, x1, y1, u0, v0, u1, v1;
    if (box < 0 || name < 0 || !game_.spm_rect("tabbar.spm", box, x0, y0, x1, y1) ||
        !game_.spm_rect("tabbar.spm", name, u0, v0, u1, v1))
        return false;
    const double x = tab_x + row["X"].as_double(), y = row["Y"].as_double();
    game_.draw_spm(list, "tabbar.spm", box, x, y, opacity);
    game_.draw_spm(list, "tabbar.spm", name, x + (x1 - x0 - (u1 - u0)) / 2 - u0, y + (y1 - y0 - (v1 - v0)) / 2 - v0, opacity);
    return true;
}

// Key names as まじこい.exe's table 0x57a8a0 displays them (full-width letters, digits, F-keys).
static std::string key_label(const std::string& key) {
    if (key.empty()) return "";
    if (key.size() == 1 && key[0] >= 'A' && key[0] <= 'Z') {
        char32_t ch = 0xFF21 + (key[0] - 'A');
        return utf32_to_utf8(std::u32string(1, ch));
    }
    if (key.size() == 2 && key[0] == 'D' && key[1] >= '0' && key[1] <= '9') {
        char32_t ch = 0xFF10 + (key[1] - '0');
        return utf32_to_utf8(std::u32string(1, ch));
    }
    if (key.size() >= 2 && key[0] == 'F' && std::isdigit(static_cast<unsigned char>(key[1]))) {
        std::u32string u(1, 0xFF26);
        for (size_t i = 1; i < key.size(); ++i)
            u.push_back(std::isdigit(static_cast<unsigned char>(key[i])) ? 0xFF10 + (key[i] - '0') : static_cast<char32_t>(key[i]));
        return utf32_to_utf8(u);
    }
    if (key.rfind("NumPad", 0) == 0 && key.size() == 7 && key[6] >= '0' && key[6] <= '9') {
        char32_t ch = 0xFF10 + (key[6] - '0');
        return utf32_to_utf8(std::u32string(1, ch)) + "（テンキー）";
    }
    if (key == "OemMinus") return "－";
    if (key == "OemPlus") return "＝";
    if (key == "OemOpenBrackets") return "［";
    if (key == "OemCloseBrackets") return "］";
    if (key == "OemSemicolon") return "；";
    if (key == "OemComma") return "，";
    if (key == "OemPeriod") return "．";
    if (key == "OemQuestion") return "／";
    if (key == "OemBackslash" || key == "OemPipe") return "バックスラッシュ";
    if (key == "Return" || key == "Enter") return "Enter";
    if (key == "Escape") return "Esc";
    return key;
}

// CConfigString rows 1..27 (ctor 0x45b6e0, refresh 0x45bb90, draw 0x45ba90): type 0x800 → size
// group 11 (System.dat columns 468-471: 14 × 17, spacing 0, gap 0), centred on each row's (x, y)
// in ConfigString.dat (page 1 added to rows 0, 1 and 17+, page 3 to rows 2-16; 0x407d96-0x407f46).
void ConfigScreen::draw_config_strings(DrawList& list, double left, double top, double c_open) {
    const Settings& s = game_.settings();
    const GameProfile& prof = game_.profile();
    int cw = prof.ui_number(468, 14), ch = prof.ui_number(469, 17), sp = prof.ui_number(470, 0), gap = prof.ui_number(471, 0);
    bool is_baldr = baldr();
    double msg_top = page_top(message_page()), key_top = page_top(key_page());
    const char* press_key = game_.engine().program_text().latin() ? "Press a key" : "キーを押してください";
    const size_t key_last = is_baldr ? 17 : 16; // ConfigString rows 2..17 keys in Baldr (16 bindings)
    for (size_t row = 1; row < config_strings_.size(); ++row) {
        if (config_strings_[row].size() < 2 || config_strings_[row][0] < 0) continue;
        double cx = left + config_strings_[row][0];
        double cy = top + config_strings_[row][1] + (row >= 2 && row <= key_last ? key_top : msg_top);
        std::string text;
        uint32_t rgb = 0xFFFFFFu;
        if (row == 1) {
            text = s.font.empty() ? prof.ui_text(13, "ＭＳ ゴシック") : s.font;
        } else if (row >= 2 && row <= 5) {
            int btn = 159 + static_cast<int>(row); // Button.dat 161-164 (A-D)
            text = capturing_ == btn ? press_key : game_.program_text(key_label(s.key(btn)));
        } else if (row >= 6 && row <= 9) {
            // 0x45bc78: [0x632884 + i] + 1. The init sets [0x632884 + i] = i (0x4082c0); only a
            // pad button pressed on the row changes it (0x428c53), and the player has no pad.
            text = "BUTTON" + std::to_string(row - 5);
        } else if (is_baldr && row == 10) {
            text = "START"; // gamepad action (raw row 762); no gamepad binding available
        } else if ((is_baldr && row >= 11 && row <= 17) || (!is_baldr && row >= 10 && row <= 16)) {
            int btn = is_baldr ? 169 + static_cast<int>(row) - 11 : 159 + static_cast<int>(row);
            text = capturing_ == btn ? press_key : game_.program_text(key_label(s.key(btn)));
        } else {
            int idx = static_cast<int>(row) - (is_baldr ? 18 : 17);
            if (idx < 0 || idx >= static_cast<int>(font_colors_.size())) continue;
            text = font_colors_[idx].name;
            rgb = font_color_rgb(idx);
        }
        if (text.empty()) continue;
        TextStyle st;
        st.char_width = cw + sp;
        st.font_size = ch;
        st.row_pitch = ch + gap;
        st.max_row_width = W;
        st.top = st.bottom = 0xFF000000u | rgb;
        st.gradient = false;
        int bytes = 0;
        for (char32_t u : utf8_to_utf32(text)) bytes += u < 0x80 || (u >= 0xFF61 && u <= 0xFF9F) ? 1 : 2;
        double tw = ((cw + sp) * bytes) / 2.0; // 0x45be21
        // Full opacity here: ConfigScreen::draw scales every text by the slide once (0x45ba90:
        // alpha = 256 + x · 256 / 48 with x = -48 + 48 · c_open, i.e. 256 · c_open).
        (void)tw; // the earlier cell-width estimate (0x45be21 is only the texture's width)
        // Centred on its ink box by the frontend (DrawInkCentre; CConfigString 0x45bf17-0x45bf71).
        draw_text(list, text, st, cx, cy, 1.0, DrawInkCentre);
    }
}

void ConfigScreen::draw(DrawList& list) {
    Settings& s = game_.settings();
    const GameProfile& prof = game_.profile();
    double c_open = slide();
    step_controls();
    int a = static_cast<int>(256 * c_open); // the menu's alpha (CConfigMenu +0x90)

    // The column (0x45aae0): the pages one below the other, clipped to y 35-535, at x -48 + 48
    // × the counter and its alpha (four pages, or five in BALDR SKY).
    size_t first = list.items.size();
    double top = PageTop - scroll_, left = -48 + 48 * c_open;
    for (int page = 0; page < page_count(); ++page)
        game_.draw_frame(list, game_.interface_frame(page_frame_id(page)), left, top + page_top(page), c_open);
    for (size_t ci = 0; ci < controls_.size(); ++ci) {
        const auto& c = controls_[ci];
        double x = left + c.x(), y = top + c.y();
        switch (c.kind) {
        case Kind::Slider: {
            // CSlider (0x464ec0): the knob (column 3) at the track's x + value × width / maximum;
            // shown, drawn and then added in the glow colour, else at the menu's alpha. When grabbed
            // by keyboard (0x465019), draws Button.dat cols 4 / 5 at kx ∓ (24 + pulse 0..16).
            int m = c.max_steps;
            double kx = x + (m > 0 ? slider_steps(c) * static_cast<int>(c.width()) / m : 0);
            if (a < 256) {
                game_.draw_frame(list, c.on(), kx, y, a / 256.0);
            } else {
                game_.draw_frame(list, c.on(), kx, y);
                uint32_t glow = glow_colour(prof, c.button.hover_value(), c.button.pulse);
                if (glow) game_.draw_frame_blit(list, c.on(), kx, y, 0x2000, glow);
                if (grabbed_ && static_cast<int>(ci) == focus_) {
                    double d = 24 + counter_cos(c.button.pulse, 64, 0, 16);
                    double alpha = c.button.hover_value() / 256.0;
                    if (c.off() >= 0) game_.draw_frame(list, c.off(), kx - d, y, alpha);
                    if (c.extra() >= 0) game_.draw_frame(list, c.extra(), kx + d, y, alpha);
                }
            }
            break;
        }
        case Kind::Radio: c.button.draw(game_, list, x, y, option_index(c) == c.index, a); break;
        case Kind::GlobalFlagRadio:
            c.button.draw(game_, list, x, y, game_.engine().global_flag(c.group) == c.index, a);
            break;
        case Kind::Check: c.button.draw(game_, list, x, y, check_on(c), a); break;
        case Kind::Button: c.button.draw(game_, list, x, y, true, a); break;
        case Kind::Key:
            c.button.draw(game_, list, x, y, true, a);
            break;
        }
    }
    draw_config_strings(list, left, top, c_open);
    int64_t now_frame = game_.now() * 60 / 1000;
    step_sample(now_frame);
    if (game_.profile().generation == Generation::MajikoiS && !config_strings_.empty() && config_strings_[0].size() >= 2 &&
        config_strings_[0][0] < 0)
        ; // ZERO EXTREME has no sample
    else if (!config_strings_.empty() && config_strings_[0].size() >= 2 && config_strings_[0][0] >= 0)
        draw_sample(list, left + config_strings_[0][0], top + page_top(message_page()) + config_strings_[0][1], now_frame);
    else
        draw_sample(list, left + 40, top + page_top(message_page()) + 219, now_frame);
    for (size_t i = first; i < list.items.size(); ++i) {
        if (list.items[i].kind == static_cast<int32_t>(DrawKind::Text)) list.items[i].opacity *= static_cast<float>(c_open);
        list.items[i].clip_x = 0;
        list.items[i].clip_y = static_cast<float>(PageTop);
        list.items[i].clip_w = static_cast<float>(W); // the device clip (0, 35)-(800, 535) at 0x45ab35
        list.items[i].clip_h = static_cast<float>(PageBottom - PageTop);
    }

    // The scroll bar (made for the column at 0x43973e).
    bar_.draw(list, c_open, game_.now() * 60 / 1000 - opened_frame_);

    // The tab bar (CTabBar 0x484510, column 202) at (30 × c - 30, 535) with rows 44-48 on it: the
    // pages' tabs and デフォルトに戻す; the system bar; the title bar (column 237 + 2) at
    // (0, 35 × c - 35).
    double tab_x = 30 * c_open - 30;
    // BALDR SKY's rows have no pictures: draw_spm_tab puts them together.
    const bool from_spm = baldr() && game_.spm_frame("tabbar.spm", 0) >= 0;
    if (!from_spm) game_.draw_frame(list, game_.interface_frame(prof.ui_number(202, 38)), tab_x, TabY, c_open);
    for (int k = 0; k < tab_count(); ++k) {
        Json d = game_.button_def(tab_row(k));
        if (from_spm && !d.is_null() && draw_spm_tab(list, k, d, tab_x, c_open)) continue;
        if (!d.is_null()) tabs_[k].draw(game_, list, tab_x + d["X"].as_double(), TabY, true, a);
    }
    game_.draw_bar(list, game_.system_bar_x(), game_.interface_frame(prof.ui_number(189, 34)), Game::system_buttons(), system_hover_);
    game_.draw_frame(list, game_.interface_frame(prof.ui_number(239, 74)), 0, 35 * c_open - 35, c_open);
}

void ConfigScreen::pointer(int type, double x, double y, int button) {
    if (closing_ >= 0) return;
    double py = y - PageTop + scroll_; // page coordinates
    // A control of the column takes the pointer between y column 42 and 600 - column 42 - 35
    // (0x459a6e, 0x465244).
    double edge = game_.profile().ui_number(42, 30);
    bool in_page = y >= edge && y < H - edge - 35 && x >= 0 && x < W;
    if (type == 2) {
        dragging_ = nullptr;
        bar_.release();
        return;
    }
    if (type == 0) {
        if (dragging_) {
            drag_slider(*dragging_, x);
            return;
        }
        if (bar_.drag(y)) return;
        system_hover_ = game_.bar_button_at(x, y, game_.system_bar_x(), Game::system_buttons());
        std::string help;
        Control* over = in_page ? control_at(x, py) : nullptr;
        int tab = over ? -1 : tab_at(x, y);
        if (over) {
            int idx = static_cast<int>(over - controls_.data());
            if (grabbed_ && idx != focus_) grabbed_ = false;
            focus_ = idx;
        } else if (grabbed_ && tab >= 0) {
            grabbed_ = false;
        }
        hover(over ? &over->button : tab >= 0 ? &tabs_[tab] : nullptr);
        if (over) {
            help = over->help();
        } else if (tab >= 0) {
            help = game_.button_def(tab_row(tab))["Help"].as_string();
        } else if (system_hover_ >= 0) {
            help = game_.button_def(Game::system_buttons()[system_hover_].help_row)["Help"].as_string();
        } else {
            help = bar_.help(x, y, slide());
        }
        game_.show_help(help, x, y);
        return;
    }

    if (button == 1) {
        close_config();
        return;
    }
    if (button != 0) return;

    if (Control* c = in_page ? control_at(x, py) : nullptr) {
        capturing_ = -1;
        grabbed_ = false;
        focus_ = static_cast<int>(c - controls_.data());
        Settings& s = game_.settings();
        // Gamepad buttons (rows 165-168, 0x42bbae): with no gamepad connected, refuse (SE 3) and
        // show 「ジョイパッドが無効になっています」 in the warning colour.
        if (c->kind == Kind::Key && ((c->row >= 165 && c->row <= 168) || c->row == 1762)) {
            game_.info(game_.program_text("ジョイパッドが無効になっています"), false, true);
            game_.play_system_se(3);
            return;
        }
        // Every row's handler leaves the button switch through 0x42bd3c, which plays the system
        // sound [esp + 0x14]: 1 (SystemSE_Select) unless the handler set 3 (refused).
        game_.play_system_se(1);
        switch (c->kind) {
        case Kind::Slider:
            dragging_ = c;
            drag_slider(*c, x);
            break;
        case Kind::Radio:
            s.options[c->group] = c->index;
            game_.apply_settings();
            break;
        case Kind::GlobalFlagRadio:
            game_.engine().set_global_flag(c->group, c->index);
            break;
        case Kind::Check:
            set_check(*c, !check_on(*c));
            if (c->baldr) game_.apply_settings();
            break;
        case Kind::Button: press_button(c->row); break;
        case Kind::Key: capturing_ = c->row; break;
        }
        return;
    }

    // The tabs and デフォルトに戻す.
    if (int tab = tab_at(x, y); tab >= 0) {
        game_.play_system_se(1); // 0x42bd3c
        if (tab == tab_count() - 1) { // after confirmation 4 (0x42ac6b)
            Game& game = game_;
            game_.confirm(4, [&game] {
                game.settings().reset_to_defaults();
                game.engine().reset_button_ex_defaults();
                game.apply_settings();
            });
        } else {
            scroll_to(page_top(tab)); // a tab scrolls the column to its page
        }
        return;
    }

    int b = game_.bar_button_at(x, y, game_.system_bar_x(), Game::system_buttons());
    if (b >= 0) {
        auto action = Game::system_buttons()[b].action;
        Game& game = game_;
        close_config(); // destroys this screen
        if (action != Game::BarAction::CloseMenu) game.run_bar_action(action);
        return;
    }

    bar_.press(x, y, slide());
}

bool ConfigScreen::key(const std::string& name) {
    if (capturing_ >= 0) {
        Settings& s = game_.settings();
        if (name == "Back" || name == "Delete") s.keys.erase(capturing_);
        else if (name != "Escape") s.keys[capturing_] = name;
        capturing_ = -1;
        return true;
    }
    if (grabbed_ && focus_ >= 0 && focus_ < static_cast<int>(controls_.size())) {
        const Control& c = controls_[focus_];
        if (name == "Left" || name == "Right") {
            int m = c.max_steps;
            if (m > 0) {
                int v = std::clamp(slider_steps(c) + (name == "Right" ? 1 : -1), 0, m);
                set_slider(c.row, v / static_cast<double>(m), m);
                game_.play_system_se(0);
            }
            return true;
        }
        if (name == "Return" || name == "Enter" || name == "Space" || name == "Escape") {
            grabbed_ = false;
            game_.play_system_se(name == "Escape" ? 2 : 1);
            return true;
        }
        return false;
    }
    if (name == "Up" || name == "Down") {
        if (controls_.empty()) return false;
        int n = static_cast<int>(controls_.size());
        focus_ = focus_ < 0 ? 0 : (focus_ + (name == "Down" ? 1 : -1) + n) % n;
        Control& c = controls_[focus_];
        hover(&c.button);
        if (c.y() < scroll_ + 20) scroll_to(std::max(0.0, c.y() - 40));
        else if (c.y() > scroll_ + (PageBottom - PageTop) - 20) scroll_to(c.y() - (PageBottom - PageTop) + 40);
        return true;
    }
    if ((name == "Return" || name == "Enter" || name == "Space") && focus_ >= 0 && focus_ < static_cast<int>(controls_.size())) {
        Control& c = controls_[focus_];
        if (c.kind == Kind::Slider) {
            grabbed_ = true;
            hover(&c.button);
            game_.play_system_se(1);
            return true;
        }
        if (c.kind == Kind::Key && ((c.row >= 165 && c.row <= 168) || c.row == 1762)) {
            game_.info(game_.program_text("ジョイパッドが無効になっています"), false, true);
            game_.play_system_se(3);
            return true;
        }
        game_.play_system_se(1);
        Settings& s = game_.settings();
        switch (c.kind) {
        case Kind::Radio: s.options[c.group] = c.index; game_.apply_settings(); break;
        case Kind::GlobalFlagRadio: game_.engine().set_global_flag(c.group, c.index); break;
        case Kind::Check:
            set_check(c, !check_on(c));
            if (c.baldr) game_.apply_settings();
            break;
        case Kind::Button: press_button(c.row); break;
        case Kind::Key: capturing_ = c.row; break;
        case Kind::Slider: break;
        }
        return true;
    }
    if (name == "Escape") {
        close_config();
        return true;
    }
    return false;
}

} // namespace

std::unique_ptr<GameScreen> make_majikoi_config_screen(Game& game) {
    return std::make_unique<ConfigScreen>(game);
}

} // namespace nexas
