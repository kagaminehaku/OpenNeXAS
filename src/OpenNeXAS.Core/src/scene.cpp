#include "scene.h"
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

MessageText MessageText::parse(const std::string& utf8) {
    MessageText m;
    m.source = utf8;
    const std::u32string s = utf8_to_utf32(utf8);
    m.text.reserve(s.size());
    m.pause.reserve(s.size());
    bool has_sizes = false;
    CharSize size;
    int pending_pause = 0;

    auto add = [&](char32_t c) {
        m.text += c;
        m.pause.push_back(pending_pause);
        pending_pause = 0;
        if (has_sizes) m.sizes.push_back(size);
    };

    for (size_t i = 0; i < s.size(); ++i) {
        char32_t c = s[i];
        if (c != U'@' || i + 1 >= s.size()) {
            add(c);
            continue;
        }
        switch (s[i + 1]) {
        case U'v': {
            size_t start = i + 2, stop = start;
            if (stop < s.size() && ascii_upper(s[stop])) ++stop;
            while (stop < s.size() && ascii_digit(s[stop]) && stop - start < 9) ++stop;
            m.voice = ascii(s, start, stop);
            i = stop - 1;
            break;
        }
        case U'n':
            add(U'\n');
            ++i;
            break;
        case U's':
            if (digits(s, i + 2, 4)) {
                // WW == 0 selects a preset from the exe's table; マジこい！ never uses that.
                int w = number(s, i + 2, 2), h = number(s, i + 4, 2);
                if (w > 0 && h > 0) {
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
            if (digits(s, i + 2, 4)) {
                // The exe adds N × 24 / 5 to the next glyph's start (0x46a0a4); see schedule().
                pending_pause += number(s, i + 2, 4) * 24 / 5;
                i += 5;
            } else {
                add(c);
            }
            break;
        case U'h':
        case U'H': {
            size_t start = i + 2, stop = start;
            while (stop < s.size() && (ascii_alnum(s[stop]) || s[stop] == U'_')) ++stop;
            if (stop > start) m.face = "F_" + ascii(s, start, stop) + ".png";
            i = stop - 1;
            break;
        }
        // The last of these in a message wins, as each one overwrites the exe's mode.
        case U'k': m.end = MessageEnd::Continue; ++i; break;
        case U'a': m.end = MessageEnd::Auto; ++i; break;
        case U'e': m.end = MessageEnd::AfterVoice; ++i; break;
        case U'@':
            add(U'@');
            ++i;
            break;
        default:
            add(c);
            break;
        }
    }
    return m;
}

MessageText MessageText::append(const std::string& more) const {
    MessageText part = parse(more);
    MessageText all = parse(source + more);
    all.voice = part.voice;
    all.face = part.face.empty() ? face : part.face;
    all.end = part.end;
    all.shown_before = static_cast<int>(text.size());
    return all;
}

// As the exe times its glyphs: each glyph starts at the message's running count (+0x1e4) and
// shows once that has gone down to 0 by 8 a frame (0x4673a1, 60 frames a second); after each
// glyph the count grows by 32 - speed, half of it for a half-width character (0x46ac53 /
// 0x46acb4), and by N x 24 / 5 for @wN (pause[]). So @w is in 1/100 s, and at speed 16 a
// full-width character takes 2 frames.
std::vector<int> MessageText::schedule(int speed, bool punctuation_wait) const {
    std::vector<int> times(text.size(), 0);
    int units = 0;
    int step = 32 - std::clamp(speed, 0, 32);
    for (size_t i = shown_before; i < text.size(); ++i) {
        units += pause[i];
        int frames = units > 0 ? (units + 7) / 8 : 0;
        times[i] = frames * 1000 / 60;
        char32_t c = text[i];
        if (c == U'\n') continue;
        bool half = c < 0x80 || (c >= 0xFF61 && c <= 0xFF9F);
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
    return ext == ".spm";
}

void SceneState::clear_message() {
    speaker.clear();
    message = MessageText{};
    ++message_serial;
    face_row = -1;
    face_file.clear();
}

double Pulse::at(int64_t elapsed_ms) const {
    if (period_ms <= 0 || from == to) return from;
    // The exe counts frames at 60 a second; c / T is the phase.
    int64_t frames = std::max<int64_t>(1, (static_cast<int64_t>(period_ms) * 60 + 500) / 1000);
    int64_t c = (elapsed_ms * 60 / 1000) % frames;
    double cosv = std::cos(2 * 3.14159265358979323846 * static_cast<double>(c) / static_cast<double>(frames));
    return to - (cosv + 1) / 2 * (to - from);
}

void SceneState::reset() {
    background_row = -1;
    background_effect = ImageEffect{};
    stands.clear();
    stand_offsets.clear();
    stand_rotations.clear();
    stand_shakes.clear();
    stand_turns.clear();
    layer_shakes.clear();
    screen = ScreenView{};
    menus_enabled = true;
    cursor_hidden = false;
    all_text_read = false;
    stop_auto = stop_skip = false;
    images.clear();
    window_visible = false;
    window_plain = false;
    clear_message();
    choices.clear();
    buttons.clear();
    pending_audio.clear();
    transition_ms = 0;
    transition_rule = transition_kind = transition_dir = transition_easing = 0;
    transition_closes = false;
    screen_shake.reset();
    curtain_closed = false;
    curtain_color = 0;
    no_fast_forward = skip_jump = false;
    save_caption.clear();
    date_month = date_day = date_weekday = 0;
}

} // namespace nexas
