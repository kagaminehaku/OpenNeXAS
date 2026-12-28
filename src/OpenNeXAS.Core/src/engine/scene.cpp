#include "scene.h"
#include "force.h"
#include "text.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace nexas {

// --- MessageText ---

static bool digits(const std::u32string& s, size_t start, size_t count) {
    if (start + count > s.size()) return false;
    for (size_t i = start; i < start + count; ++i)
        if (s[i] < U'0' || s[i] > U'9') return false;
    return true;
}

static int number(const std::u32string& s, size_t start, size_t count) {
    int v = 0;
    for (size_t i = start; i < start + count; ++i) v = v * 10 + static_cast<int>(s[i] - U'0');
    return v;
}

static bool ascii_upper(char32_t c) { return c >= U'A' && c <= U'Z'; }
static bool ascii_digit(char32_t c) { return c >= U'0' && c <= U'9'; }
static bool ascii_alnum(char32_t c) { return ascii_upper(c) || ascii_digit(c) || (c >= U'a' && c <= U'z'); }

static std::string ascii(const std::u32string& s, size_t from, size_t to) {
    std::string out;
    for (size_t i = from; i < to; ++i) out += static_cast<char>(s[i]);
    return out;
}

static std::vector<CharSize>& size_groups() {
    static std::vector<CharSize> g;
    return g;
}

void MessageText::set_size_groups(std::vector<CharSize> groups) { size_groups() = std::move(groups); }
static MessageText::Dialect& dialect_state() {
    static MessageText::Dialect d = MessageText::Dialect::Aozora;
    return d;
}
void MessageText::set_dialect(Dialect d) { dialect_state() = d; }
MessageText::Dialect MessageText::dialect() { return dialect_state(); }
void MessageText::set_exe_codes(bool on) { dialect_state() = on ? Dialect::Majikoi : Dialect::Aozora; }
bool MessageText::exe_codes() { return dialect_state() == Dialect::Majikoi || dialect_state() == Dialect::Baldr; }

MessageText MessageText::parse(const std::string& utf8, const std::map<int, int>* vars) {
    if (dialect() == ForceDialect) return parse_force_text(utf8);
    MessageText m;
    const bool is_majikoi_s = dialect() == Dialect::MajikoiS;
    const bool is_baldr = dialect() == Dialect::Baldr;
    const bool is_majikoi = dialect() == Dialect::Majikoi || is_majikoi_s || is_baldr;
    const bool is_parfait = dialect() == Dialect::Parfait;
    const bool is_aozora = dialect() == Dialect::Aozora;
    const bool is_legacy = is_aozora || is_parfait;
    m.source = utf8;
    const std::u32string s = utf8_to_utf32(utf8);
    m.text.reserve(s.size());
    m.pause.reserve(s.size());
    bool has_sizes = false;
    bool has_speeds = false;
    bool has_colors = false;
    bool has_fades = false;
    CharSize size;
    int speed_ov = -1;
    int color_ov = -1;
    int fade_ov = -1;
    int pending_pause = 0;

    auto add = [&](char32_t c) {
        m.text += c;
        m.pause.push_back(pending_pause);
        pending_pause = 0;
        if (has_sizes) m.sizes.push_back(size);
        if (has_speeds) m.speed_overrides.push_back(speed_ov);
        if (has_colors) m.color_overrides.push_back(color_ov);
        if (has_fades) m.fade_overrides.push_back(fade_ov);
    };

    for (size_t i = 0; i < s.size(); ++i) {
        char32_t c = s[i];
        if (c != U'@' || i + 1 >= s.size()) {
            add(c);
            continue;
        }
        switch (s[i + 1]) {
        case U'V': // Material Brave: the voice of a line heard from one side, with @b
        case U'v': {
            size_t start = i + 2, stop = start;
            if (is_majikoi_s) {
                // DATA (Majikoi S): 33,122 @v tags across 264 scripts use [A-Za-z0-9_]+ (e.g. S050_A1_0001, S044_A1_0014_2).
                while (stop < s.size() &&
                       (ascii_upper(s[stop]) || ascii_digit(s[stop]) || (s[stop] >= U'a' && s[stop] <= U'z') || s[stop] == U'_') &&
                       stop - start < 24)
                    ++stop;
            } else {
                if (stop < s.size() && ascii_upper(s[stop])) ++stop;
                while (stop < s.size() && (ascii_digit(s[stop]) || (s[stop] >= U'a' && s[stop] <= U'z')) && stop - start < 16) ++stop;
            }
            m.voice = ascii(s, start, stop);
            i = stop - 1;
            break;
        }
        case U'b': { // Material Brave: @b-100 .. @b100, how far left or right the voice is
            size_t stop = i + 2;
            if (stop < s.size() && s[stop] == U'-') ++stop;
            while (stop < s.size() && ascii_digit(s[stop])) ++stop;
            i = stop - 1;
            break;
        }
        case U'n':
            // Parfait 0x427080:628-633: @n at the start of a row (+0xb0 == +0x20) is ignored.
            if (!is_parfait || (!m.text.empty() && m.text.back() != U'\n')) add(U'\n');
            ++i;
            break;
        case U's':
            if (digits(s, i + 2, 4)) {
                int w = number(s, i + 2, 2), h = number(s, i + 4, 2);
                // WW == 0 selects size group HH: マジこい！ reads it from System.dat (0x469ca0 case
                // 's': 0x64b318 + HH × 0x10); the older generations keep these presets.
                static constexpr CharSize kPresets[5] = {{0, 0}, {16, 22}, {22, 30}, {32, 42}, {48, 56}};
                const auto& groups = size_groups();
                if (w == 0 && !groups.empty() && h >= 0 && h < static_cast<int>(groups.size())) {
                    if (!has_sizes) {
                        m.sizes.assign(m.text.size(), CharSize{});
                        has_sizes = true;
                    }
                    size = groups[h];
                } else if (w == 0 && groups.empty() && h >= 0 && h < 5) {
                    if (!has_sizes) {
                        m.sizes.assign(m.text.size(), CharSize{});
                        has_sizes = true;
                    }
                    size = kPresets[h];
                } else if (w > 0 && h > 0) {
                    if (!has_sizes) {
                        m.sizes.assign(m.text.size(), CharSize{});
                        has_sizes = true;
                    }
                    size = CharSize{w, h};
                }
                i += 5;
            } else {
                add(c);
            }
            break;
        case U'w':
        case U't':
            if (s[i + 1] == U't' && digits(s, i + 2, 4)) {
                // Majikoi 0x469ca0 / Aozora 0x430560 / Parfait 0x427080: voice-synced hold (or click wait if unvoiced).
                m.holds.push_back({static_cast<int>(m.text.size()), number(s, i + 2, 4) * 10});
                i += 5;
            } else if (digits(s, i + 2, 4)) {
                // @w: 1/100 s pause (N * 24 / 5 glyph units).
                int val = number(s, i + 2, 4);
                pending_pause += val * 24 / 5;
                i += 5;
            } else if (is_legacy) {
                ++i;
            } else {
                add(c);
            }
            break;
        case U'h':
        case U'H': {
            if (is_legacy && s[i + 1] == U'H') { ++i; break; } // Aozora 0x430560 & Parfait 0x427080 drop uppercase @H
            size_t start = i + 2, stop = start;
            if (is_parfait) {
                // Parfait 0x427426: only [0-9A-Z_] belong to the @h suffix (never lowercase a-z).
                while (stop < s.size() && (ascii_upper(s[stop]) || ascii_digit(s[stop]) || s[stop] == U'_')) ++stop;
            } else {
                while (stop < s.size() && (ascii_alnum(s[stop]) || s[stop] == U'_')) ++stop;
            }
            if (stop > start) {
                std::string suf = ascii(s, start, stop);
                m.face_suffix = suf;
                m.face = "F_" + suf + ".png";
                m.face_changes.push_back({static_cast<int>(m.text.size()), suf});
            }
            i = stop - 1;
            break;
        }
        // The last of these in a message wins, as each one overwrites the exe's mode.
        case U'k': m.end = MessageEnd::Continue; ++i; break;
        case U'a': m.end = MessageEnd::Auto; ++i; break;
        case U'e': m.end = MessageEnd::AfterVoice; ++i; break;
        case U'c':
            if (m.center_from < 0) m.center_from = static_cast<int>(m.text.size());
            ++i;
            break;
        case U'l':
            if (is_majikoi) m.voice_no_char = true; // Aozora 0x430560 / Parfait 0x427080 have no @l (dropped)
            ++i;
            break;
        case U'd':
            if (is_majikoi) m.hidden = true; // Aozora 0x430560 / Parfait 0x427080 have no @d (dropped)
            ++i;
            break;
        case U'o':
            if (digits(s, i + 2, 3)) {
                if (is_legacy) m.voice_volume = number(s, i + 2, 3); // Aozora 0x430560 / Parfait 0x427080: voice volume %
                else m.outline_override = number(s, i + 2, 3);
                i += 4;
            } else if (is_legacy) {
                ++i;
            } else {
                add(c);
            }
            break;
        case U'f':
            if (digits(s, i + 2, 2)) {
                // Aozora 0x430560 / Parfait 0x427080: (units)*3/5 + (tens)*10; Majikoi 0x469ee0: NN*3/5.
                int f = is_legacy
                    ? std::max(1, static_cast<int>(s[i + 3] - U'0') * 3 / 5 + static_cast<int>(s[i + 2] - U'0') * 10)
                    : std::max(1, number(s, i + 2, 2) * 3 / 5);
                if (!has_fades) {
                    m.fade_overrides.assign(m.text.size(), -1);
                    has_fades = true;
                }
                fade_ov = f;
                m.fade_override = f;
                i += 3;
            } else if (is_legacy) {
                ++i;
            } else {
                add(c);
            }
            break;
        case U'm':
            if (digits(s, i + 2, 2)) {
                // 0x46a050: per-character text speed override (0..32)
                if (!has_speeds) {
                    m.speed_overrides.assign(m.text.size(), -1);
                    has_speeds = true;
                }
                speed_ov = std::clamp(number(s, i + 2, 2), 0, 32);
                i += 3;
            } else if (is_legacy) {
                ++i;
            } else {
                add(c);
            }
            break;
        case U'i':
            if (digits(s, i + 2, 2)) {
                int idx = number(s, i + 2, 2);
                if (is_legacy || is_baldr) {
                    // Aozora 0x430560:2373 / Parfait 0x427080:621: @iNN sets glyph colour from
                    // char/group NN, prints nothing. BALDR Dive1 0x5e37fa: @iNN reads packed RGB
                    // from the palette at 0x9d3810 (0x5f0350 bounds-checked vector lookup) into
                    // the glyph colour field (+0x114), also printing nothing.
                    if (!has_colors) {
                        m.color_overrides.assign(m.text.size(), -1);
                        has_colors = true;
                    }
                    color_ov = idx;
                    m.color_override = idx;
                } else {
                    // 0x469f00: integer variable interpolation (@iNN), Majikoi family only.
                    int val = 0;
                    if (vars) {
                        auto it = vars->find(idx);
                        if (it != vars->end()) val = it->second;
                    }
                    for (char ch : std::to_string(val)) add(static_cast<char32_t>(ch));
                }
                i += 3;
            } else if (is_legacy) {
                ++i;
            } else {
                add(c);
            }
            break;
        case U'g':
            if (is_legacy) {
                // Aozora 0x430560:2251 / Parfait 0x427080:537: @g followed by a single gaiji char.
                // Parfait GaijiFont01A.bmp maps @g－ to a full-cell continuous bar (U+2015 '―' joins cleanly).
                if (i + 2 < s.size()) {
                    char32_t gc = s[i + 2];
                    if (is_parfait && gc == U'－') gc = U'―';
                    add(gc);
                    i += 2;
                } else {
                    ++i;
                }
            } else if (digits(s, i + 2, 2)) {
                // 0x469ee5: inline glyph code (consume cleanly)
                i += 3;
            } else {
                add(c);
            }
            break;
        case U'r': {
            if (is_parfait) { ++i; break; } // Parfait 0x427080 has no @r (drops 2 chars)
            // Ruby / furigana: @r<base>@<reading>@ -> emit <base> and attach RubySpan for drawing above it.
            size_t mid = s.find(U'@', i + 2);
            size_t end = mid != std::u32string::npos ? s.find(U'@', mid + 1) : std::u32string::npos;
            if (mid != std::u32string::npos && end != std::u32string::npos) {
                int base_start = static_cast<int>(m.text.size());
                for (size_t k = i + 2; k < mid; ++k) add(s[k]);
                int base_len = static_cast<int>(m.text.size()) - base_start;
                if (base_len > 0 && end > mid + 1)
                    m.rubies.push_back({base_start, base_len, s.substr(mid + 1, end - (mid + 1))});
                i = end;
            } else if (is_aozora) {
                ++i;
            } else {
                add(c);
            }
            break;
        }
        case U'p':
            // Majikoi 0x469ca0 / Aozora 0x430560 / Parfait 0x427080: click wait inside the message (wait flag 8).
            m.holds.push_back({static_cast<int>(m.text.size()), -1});
            ++i;
            break;
        case U'@':
            if (is_majikoi) add(U'@'); // Aozora 0x430560 / Parfait 0x427080 have no @@ case (drops 2 chars)
            ++i;
            break;
        default:
            if (is_legacy) ++i; // Aozora / Parfait drop unknown @x (2 chars)
            else add(c);
            break;
        }
    }
    return m;
}

MessageText MessageText::append(const std::string& more, const std::map<int, int>* vars) const {
    MessageText part = parse(more, vars);
    MessageText all = parse(source + more, vars);
    all.voice = part.voice;
    all.face = part.face.empty() ? face : part.face;
    all.face_suffix = part.face_suffix.empty() ? face_suffix : part.face_suffix;
    all.end = part.end;
    all.shown_before = static_cast<int>(text.size());
    all.voice_no_char = part.voice_no_char;
    all.holds.erase(std::remove_if(all.holds.begin(), all.holds.end(),
                                   [&](const Hold& h) { return h.at < all.shown_before; }),
                    all.holds.end());
    all.face_changes.erase(std::remove_if(all.face_changes.begin(), all.face_changes.end(),
                                          [&](const FaceChange& fc) { return fc.at < all.shown_before; }),
                           all.face_changes.end());
    // Keep all.voice_volume parsed from source+more so append without @o retains the earlier @oNNN (Parfait 0x428200).
    return all;
}

// As the exe times its glyphs: each glyph starts at the message's running count (+0x1e4) and
// shows once that has gone down to 0 by 8 a frame (0x4673a1, 60 frames a second); after each
// glyph the count grows by 32 - speed, half of it for a half-width character (0x46ac53 /
// 0x46acb4), and by N x 24 / 5 for @wN (pause[]). So @w is in 1/100 s, and at speed 16 a
// full-width character takes 2 frames.
std::vector<int> MessageText::schedule(int speed, bool punctuation_wait, bool ignore_overrides) const {
    std::vector<int> times(text.size(), 0);
    int units = 0;
    int default_step = 32 - std::clamp(speed, 0, 32);
    for (size_t i = shown_before; i < text.size(); ++i) {
        if (!ignore_overrides) units += pause[i];
        int frames = units > 0 ? (units + 7) / 8 : 0;
        times[i] = frames * 1000 / 60;
        char32_t c = text[i];
        if (c == U'\n') continue;
        int step = (!ignore_overrides && i < speed_overrides.size() && speed_overrides[i] >= 0)
            ? (32 - speed_overrides[i]) : default_step;
        bool half = c < 0x80 || (c >= 0xFF61 && c <= 0xFF9F) || c == 0xA5 || c == 0x203E; // one cp932 byte
        bool pause_after = punctuation_wait && (c == U'、' || c == U'。' || c == U'…');
        units += half ? step / 2 : pause_after ? 4 * step : step;
    }
    return times;
}

int MessageText::new_glyphs() const {
    int n = 0;
    for (size_t i = shown_before; i < text.size(); ++i)
        if (text[i] != U'\n') ++n;
    return n;
}

// --- Scene ---

bool ImageLayer::is_spm() const {
    if (file.size() < 4) return false;
    std::string ext = file.substr(file.size() - 4);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return ext == ".spm" || ext == ".ani";
}

bool ImageLayer::is_nmv() const {
    if (file.size() < 4) return false;
    std::string ext = file.substr(file.size() - 4);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return ext == ".nmv";
}

void SceneState::clear_message() {
    speaker.clear();
    speaker_char = -1;
    message = MessageText{};
    ++message_serial;
    face_row = -1;
    face_file.clear();
}

double Pulse::at(int64_t elapsed_ms) const {
    if (period_ms <= 0 || from == to) return from;
    // The exe counts frames at 60 a second; c / T is the phase.
    int64_t frames = std::max<int64_t>(1, (static_cast<int64_t>(period_ms) * 60 + 500) / 1000);
    if (linear_triangle) {
        // Aozora CScriptObject_Close_0042a090 (0x42a090:2168-2180): linear triangle wave, period_ms = half cycle.
        int64_t tick = (elapsed_ms * 60 / 1000) % (2 * frames);
        if (tick < frames) return from + (to - from) * static_cast<double>(tick) / static_cast<double>(frames);
        return to + (from - to) * static_cast<double>(tick - frames) / static_cast<double>(frames);
    }
    int64_t c = (elapsed_ms * 60 / 1000) % frames;
    double cosv = std::cos(2 * 3.14159265358979323846 * static_cast<double>(c) / static_cast<double>(frames));
    return to - (cosv + 1) / 2 * (to - from);
}

void SceneState::reset() {
    background_row = -1;
    background_effect = ImageEffect{};
    background_spot = 0;
    bg_overlays.clear();
    stands.clear();
    stand_offsets.clear();
    stand_rotations.clear();
    stand_scales.clear();
    stand_shakes.clear();
    stand_turns.clear();
    layer_shakes.clear();
    queued_actions.clear();
    screen = ScreenView{};
    menus_enabled = true;
    cursor_hidden = false;
    hidden_faces.clear();
    button_exit = false;
    plane = 0;
    planes.clear();
    line_voice_volume = 100;
    plain_x = 20, plain_y = 200, plain_width = 760;
    backlog_face_hidden = false;
    sprites_paused = false;
    save_char = -1; // 0x438430: [0x6323d8] = -1
    looping_se.clear(); // 0x62f438, inside the cleared block
    stand_swaps.clear();
    stand_offset_snaps.clear();
    stand_hide_slides.clear();
    background_drawn = false;
    stand_spawn_serial = 0;
    shake_flags = shake_amp = shake_period = 0;
    all_text_read = false;
    stop_auto = stop_skip = stop_next_choice = false;
    images.clear();
    window_visible = false;
    window_plain = false;
    clear_message();
    choices.clear();
    buttons.clear();
    button_meta.clear();
    pending_audio.clear();
    text_windows.clear();
    text_window = 0;
    effect_files.clear();
    question.clear();
    database = Database{};
    transition_ms = 0;
    transition_rule = transition_kind = transition_dir = transition_easing = 0;
    transition_closes = false;
    screen_shake.reset();
    curtain_closed = false;
    screen_covered = false;
    curtain_color = 0;
    no_fast_forward = skip_jump = false;
    skip_jump_func = -1;
    parfait_staff_lock = false;
    parfait_ending_skip = false;
    movie_file.clear();
    movie_volume = 100;
    movie_start_ms = 0;
    save_caption.clear();
    event_name.clear();
    event_id = -1;
    date_month = date_day = date_weekday = 0;
    day_window_visible = false;
    info_message.clear();
    info_box.clear();
    aozora_event_chip = -1;
    info_message_color = 0;
    object_groups.clear();
    particle_sets.clear();
    parfait_effects.clear();
    parfait_map_slots.clear();
    in_select_map = false;
    quit_requested = false;
}

} // namespace nexas
