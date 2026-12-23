#include "game/game_internal.h"
#include <array>

namespace nexas {

// --- Choices (CSelectMenu items; the menu 0x463bc0 / 0x463ff0) ---

// The six frames of a choice item: System.dat columns 245-250 hold Interface animations 80-85 (the
// ctor resolves them at 0x462fb0): box left / middle / right, glow left / middle / right.
static std::array<int, 6> choice_frames(Game& g) {
    std::array<int, 6> f{};
    for (int k = 0; k < 6; ++k) f[k] = g.interface_frame(g.profile().ui_number(245 + k, 80 + k));
    return f;
}

void Game::show_choices() {
    choices_.clear();
    hovered_choice_ = -1;
    choice_cursor_ = engine_.scene().choice_default;
    choices_were_ready_ = false;
    const auto& choices = engine_.scene().choices;
    // As the exe lays the items out (0x463d02): all as wide as the longest text's cp932 bytes x
    // column 456 / 2 + 20, at least 300, centred; 50 apart, centred on y 180 of 600 (260 when no
    // message window exists, which a choice always has here). The filled slots show in slot order
    // (SceneState::choices keeps them so).
    const GameProfile::Layout& l = layout();
    double width = 300;
    for (const auto& c : choices) {
        double bytes = 0; // cp932: one byte for ASCII and half-width kana, two otherwise
        for (char32_t ch : utf8_to_utf32(c.text)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
        width = std::max(width, std::floor(bytes * l.choice_char_width / 2) + 20);
    }
    double centre = ScreenHeight * 180 / 600;
    if (!profile().is_majikoi_family()) {
        // Parfait 0x424820 & Aozora 0x42d620: (cp932 bytes + 2) x 10 wide, at least 300, x = (800 - w) / 2;
        // centred on y 260 (0x104), 100 higher (160) while the message window exists.
        width = 300;
        for (const auto& c : choices) {
            int bytes = 0;
            for (char32_t ch : utf8_to_utf32(c.text)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
            width = std::max(width, (bytes + 2) * 10.0);
        }
        centre = engine_.scene().window_visible ? 160 : 260;
    }
    double left = std::floor((ScreenWidth - width) / 2);
    double span = 50.0 * (static_cast<double>(choices.size()) - 1);
    double top = centre - std::trunc(span / 2);
    bool ao = profile().generation == Generation::Aozora;
    bool pf = profile().generation == Generation::Parfait;
    bool legacy = ao || pf;
    bool legacy_fast = legacy && settings_.effect_speed(95) >= 32; // Aozora DAT_00a86894 / Parfait DAT_00e9a6d0
    for (size_t i = 0; i < choices.size(); ++i) {
        ChoiceView c;
        c.slot = choices[i].value;
        c.x = left;
        c.y = top + 50.0 * i;
        c.w = width;
        c.text = choices[i].text;
        c.chosen_before = engine_.choice_chosen(c.slot); // 0x463e2f
        if (legacy) {
            // Aozora 0x42ce40 / Parfait 0x4241c0: delay = slot * 2 (0 when instant menu enabled).
            if (legacy_fast) {
                c.state = 2, c.ao_c = 136, c.ao_step = 0;
                c.text_made = true, c.text_state = 2, c.text_fade = 6;
            } else {
                int wait = c.slot * 2;
                c.start(0, wait, std::max(1, wait));
                if (wait == 0) {
                    c.state = 3, c.ao_c = 0, c.ao_step = 16;
                    c.text_made = true, c.text_state = 3, c.text_fade = 0;
                }
            }
        } else {
            // Each item first waits (32 - [0x632ac8]) × slot × 2 / 16 frames, at least 1 (0x462fd0):
            // counter +0x74 from 0 to that.
            int wait = std::max(1, (32 - menu_speed()) * c.slot * 2 / 16);
            c.start(0, wait, wait);
        }
        choices_.push_back(std::move(c));
    }
}

bool Game::choices_ready() const {
    for (const auto& c : choices_)
        if (c.state != 2) return false;
    return !choices_.empty();
}

// The first shown item whose glow texture covers the point (0x464260, hit test 0x47b4c0: the
// item's place and its texture +0x3c's size). Aozora 0x42d830 tests Surface A (w x h[0], i.e. w x 40).
int Game::choice_at(double x, double y) {
    auto f = choice_frames(*this);
    double w80, h80, w82, h82, w83, h83, w85, h85;
    frame_size(f[0], w80, h80);
    frame_size(f[2], w82, h82);
    frame_size(f[3], w83, h83);
    frame_size(f[5], w85, h85);
    bool ao = profile().generation == Generation::Aozora;
    if (h83 <= 0) { w82 = w85 = 0; h83 = 40; }
    if (h80 <= 0) h80 = 40;
    for (size_t i = 0; i < choices_.size(); ++i) {
        const auto& c = choices_[i];
        double w = ao ? c.w : (c.w + w85 - w82);
        double h = ao ? h80 : h83;
        if (c.state == 2 && x >= c.x && x < c.x + w && y >= c.y && y < c.y + h) return static_cast<int>(i);
    }
    return -1;
}

// The pointer moved (0x46424a): over another shown item, the old one lets go of its glow and the
// new one takes it (+0x168, 0x4639a0) with SystemSE_Cursor; over none, the glow is let go.
void Game::hover_choice(double x, double y) {
    if (!choices_ready()) return; // the menu waits until every item has faded in (0x46401a)
    int hit = choice_at(x, y);
    if (hit == hovered_choice_) return;
    if (hovered_choice_ >= 0) choices_[hovered_choice_].hovered = false;
    hovered_choice_ = hit;
    if (hit < 0) return;
    choices_[hit].hovered = true;
    choice_cursor_ = choices_[hit].slot; // param[0x73]
    play_system_se(0);
}

// A click on the hovered item (0x4640d5): the choices go to the backlog (0x46410f: "【選択肢】@n"
// with "＞" on the picked one and "　" on the rest, 0x43b530), the choice is recorded (0x4547d0),
// its slot goes to R0 (0x4641e7), SystemSE_Select plays, the items fade out (0x464370), and the VM
// resumes at once (0x43cff4 checks CSelectMenu state 4 / 6).
void Game::pick_choice(double x, double y) {
    if (x >= 0) hover_choice(x, y); // x < 0: A on the hovered item
    if (hovered_choice_ < 0) return;
    int slot = choices_[hovered_choice_].slot;
    if (profile().generation != Generation::Parfait) { // Parfait's CSelectMenu writes no backlog line
        std::string log = program_text("【選択肢】@n");
        log.resize(log.size() - 2); // the row break is added with each choice
        for (const auto& c : choices_) {
            log += "\n";
            log += (c.slot == slot ? program_text("＞") : "　") + c.text;
        }
        engine_.scene().add_history({"", log, "", {}});
    }
    engine_.record_choice(slot);
    if (profile().generation == Generation::Aozora) {
        // Aozora 0x41ffb0:7228 (DAT_00a86878): if row 103 is ON, picking a choice stops Auto Mode.
        auto it = settings_.options.find(0x10878);
        if (it != settings_.options.end() && it->second != 0) auto_ = false;
    }
    play_system_se(1);
    close_choices();
    continue_vm(slot);
}

// 0x464370: every item fades out (0x463910: its counter from where it is to 0 over (32 -
// [0x632ac8]) frames; its text object hides, 0x469b40) on its own, and the menu lets go of them.
void Game::close_choices() {
    bool legacy = !profile().is_majikoi_family();
    bool legacy_fast = legacy && settings_.effect_speed(95) >= 32;
    for (auto& c : choices_) {
        c.state = legacy_fast ? 0 : 6;
        c.start(c.value(), 0, 32 - menu_speed());
        c.ao_c = legacy_fast ? 0 : 136;
        c.ao_step = legacy_fast ? 0 : 16;
        c.hovered = false;
        if (c.text_made) c.text_state = 6, c.text_fade = legacy_fast ? 0 : 6;
        if (!legacy_fast) closing_choices_.push_back(std::move(c));
    }
    choices_.clear();
    hovered_choice_ = -1;
}

// The keys (0x4644f0 / Aozora 0x42d4d0: up = 2, down = 4, left = 6 first, right = 8 last):
// 0 takes the current slot (+0x1cc, RunChoice arg 1 at first, the hovered one after a pointer hover);
// 2 / 4 the previous / next shown slot; 6 / 8 first / last shown slot. BALDR SKY wraps a
// failed 2 / 4 at an end to the opposite end (Dive1 dispatcher 0x5cfe40, fail path 0x5cfee2).
void Game::select_choice(int dir) {
    if (!choices_ready()) return;
    auto index_of = [&](int slot) {
        for (size_t i = 0; i < choices_.size(); ++i)
            if (choices_[i].slot == slot) return static_cast<int>(i);
        return -1;
    };
    int target = -1;
    if (dir == 0) {
        target = index_of(choice_cursor_);
    } else if (dir == 6) {
        target = choices_.empty() ? -1 : 0;
    } else if (dir == 8) {
        target = choices_.empty() ? -1 : static_cast<int>(choices_.size()) - 1;
    } else {
        int d = dir == 2 ? -1 : 1;
        for (int s = choice_cursor_ + d; s >= 0 && s < 16 && target < 0; s += d) target = index_of(s);
        if (target < 0 && (dir == 2 || dir == 4) && profile().is_baldr_sky())
            target = dir == 2 ? static_cast<int>(choices_.size()) - 1 : 0;
    }
    if (target < 0) return;
    choice_cursor_ = choices_[target].slot;
    if (hovered_choice_ >= 0) choices_[hovered_choice_].hovered = false;
    hovered_choice_ = target;
    choices_[target].hovered = true;
    play_system_se(0);
}

void Game::step_choices() {
    // Every item shown (state 3 → 2, 0x46423f): with the mouse not in use the current slot is taken.
    bool ready = choices_ready();
    if (ready && !choices_were_ready_ && !mouse_used_) select_choice(0);
    choices_were_ready_ = ready;
    for (auto& c : choices_) step_choice(c);
    for (auto& c : closing_choices_) step_choice(c);
    closing_choices_.erase(std::remove_if(closing_choices_.begin(), closing_choices_.end(),
                                          [](const ChoiceView& c) { return c.state == 0 && !c.text_made; }),
                           closing_choices_.end());
}

// One frame of an item (0x463670) and of its text object (CString 0x469360).
void Game::step_choice(ChoiceView& c) {
    // The text: +0xd4 up by 1 a frame to 6 while it fades in (state 3 → 2), down to 0 while it
    // fades out, then it is gone.
    if (c.text_made) {
        if (c.text_state == 3 && ++c.text_fade >= 6) c.text_state = 2;
        else if (c.text_state == 6 && --c.text_fade <= 0) c.text_made = false;
    }
    bool ao = profile().generation == Generation::Aozora;
    bool pf = profile().generation == Generation::Parfait;
    bool legacy = ao || pf;
    switch (c.state) {
    case 1: // waiting; then fade in
        if (c.time < c.frames) ++c.time;
        if (c.time >= c.frames) {
            c.state = 3;
            c.start(c.value(), 256, 32 - menu_speed());
            c.ao_c = 0, c.ao_step = 16; // Aozora 0x42d090 / Parfait 0x4243f0: 16-frame triangular fade (total 136)
            // its text: type 8 shows at once (speed 32, table 0x57d288) and fades in (0x469109)
            c.text_made = true;
            c.text_state = 3;
            c.text_fade = 0;
        }
        break;
    case 3:
        if (legacy) {
            if (c.ao_step > 0) c.ao_c += c.ao_step--;
            if (c.ao_step <= 0) c.state = 2, c.ao_c = 136;
        } else {
            if (c.time < c.frames) ++c.time;
            if (c.time >= c.frames) c.state = 2;
        }
        break;
    case 2: // the glow counter up under the pointer, else down; the pulse always on
        if (ao) {
            // Aozora CSelectMenu::Tick (0x42d1be): ClassicGlow (on 0..0xc0 ±0x20, pulse 0..0xc0 ±4).
            if (c.hovered != c.ao_hov) c.ao_pulse = 0, c.ao_dir = 4, c.ao_hov = c.hovered;
            if (c.hovered) {
                if (c.ao_on >= 0xc0) {
                    c.ao_pulse += c.ao_dir;
                    if (c.ao_pulse == 0 || c.ao_pulse == 0xc0) c.ao_dir = -c.ao_dir;
                } else c.ao_on += 0x20;
            } else if (c.ao_on >= 1) c.ao_on -= 0x20;
        } else if (pf) {
            // Parfait CSelectMenuItem::Update (0x4243f0): white additive ramp 0..0x80 (+0x10/-0x10).
            c.ao_on = std::clamp(c.ao_on + (c.hovered ? 0x10 : -0x10), 0, 0x80);
        } else {
            c.hover = std::clamp(c.hover + (c.hovered ? 1 : -1), 0, 8);
            c.pulse = (c.pulse + 1) % 64;
        }
        break;
    case 6:
        if (legacy) {
            if (c.ao_step > 0) c.ao_c = std::max(0, c.ao_c - c.ao_step--);
            if (c.ao_step <= 0) c.state = 0, c.ao_c = 0;
        } else {
            if (c.time < c.frames) ++c.time;
            if (c.time >= c.frames) c.state = 0;
        }
        break;
    default: break;
    }
}

void Game::draw_choice(DrawList& list, const ChoiceView& c) {
    bool ao = profile().generation == Generation::Aozora;
    bool pf = profile().generation == Generation::Parfait;
    bool legacy = ao || pf;
    double cx = c.x + (ao ? exe_shake_.world_x : 0.0); // Aozora 0x42cbe0: +DAT_004a79a0 / +DAT_004a799c
    double cy = c.y + (ao ? exe_shake_.world_y : 0.0);
    auto f = choice_frames(*this);
    double w[6], h[6];
    for (int k = 0; k < 6; ++k) frame_size(f[k], w[k], h[k]);
    bool has_interface = h[0] > 0 && h[3] > 0;
    double leg_alpha = legacy ? ((std::clamp(c.ao_c, 0, 136) << 8) / 136) / 256.0 : (c.value() / 256.0);
    if (!has_interface) {
        double alpha = c.state == 2 ? 1.0 : (c.state == 3 || c.state == 6 ? leg_alpha : 0.0);
        if (alpha > 0) {
            uint32_t bg = c.hovered ? 0xD8285090u : 0xC8102038u;
            fill(list, cx, cy, c.w, 40, bg);
            fill(list, cx, cy, c.w, 2, 0xCCFFFFFFu);
            fill(list, cx, cy + 38, c.w, 2, 0xCCFFFFFFu);
        }
        h[3] = 40;
    } else {
    double bw = c.w + w[5] - w[2];
    auto texture = [&](int left, int middle, int right, double tw, double th, int32_t blit, uint32_t colour,
                       double opacity) {
        size_t first = list.items.size();
        for (double x = w[3]; w[4] > 0 && x < bw - w[5]; x += w[4]) draw_frame_blit(list, middle, cx + x, cy, blit, colour, opacity);
        draw_frame_blit(list, left, cx, cy, blit, colour, opacity);
        draw_frame_blit(list, right, cx + bw - w[5], cy, blit, colour, opacity);
        for (size_t i = first; i < list.items.size(); ++i) { // the texture's own edges
            DrawItem& item = list.items[i];
            item.clip_x = static_cast<float>(cx), item.clip_y = static_cast<float>(cy);
            item.clip_w = static_cast<float>(tw), item.clip_h = static_cast<float>(th);
        }
    };
    if (ao) {
        // Aozora CSelectMenu::Show (0x42cbe0): Surface B (frames 3..5, with drop shadow) is drawn in ALL states.
        if (c.state == 2) {
            texture(f[3], f[4], f[5], bw, h[3], 0, 0, 1);
            int gv = std::max(0, c.ao_on - c.ao_pulse);
            if (gv > 0) {
                uint32_t glow = (static_cast<uint32_t>((gv * 192 / 255) & 0xff) << 16) |
                                (static_cast<uint32_t>((gv * 128 / 255) & 0xff) << 8);
                texture(f[3], f[4], f[5], bw, h[3], 0x2000, glow, 1);
            }
        } else if (c.state == 3 || c.state == 6) {
            texture(f[3], f[4], f[5], bw, h[3], 0x80, 0, leg_alpha);
        }
    } else if (pf) {
        // Parfait CSelectMenuItem::Draw (0x4245c0): box drawn at alpha, hover glow is white additive (blit 0x100).
        if (c.state == 2) {
            texture(f[0], f[1], f[2], c.w, h[0], 0, 0, 1);
            if (c.ao_on > 0) texture(f[0], f[1], f[2], c.w, h[0], 0x100, 0, c.ao_on / 256.0);
        } else if (c.state == 3 || c.state == 6) {
            texture(f[0], f[1], f[2], c.w, h[0], 0x80, 0, leg_alpha);
        }
    } else if (c.state == 2) {
        texture(f[0], f[1], f[2], c.w, h[0], 0, 0, 1);
        uint32_t glow = glow_colour(profile(), 256 * c.hover / 8, c.pulse);
        if (glow != 0) texture(f[3], f[4], f[5], bw, h[3], 0x2000, glow, 1);
    } else if (c.state == 3 || c.state == 6) {
        texture(f[0], f[1], f[2], c.w, h[0], 0x80, 0, c.value() / 256.0);
    }
    }
    if (c.text_made && c.text_fade > 0) {
        const GameProfile& p = profile();
        TextStyle s;
        s.char_width = ao ? (p.layout.aozora_size_groups[8][0] > 0 ? p.layout.aozora_size_groups[8][0] : 22)
                          : pf ? 20 : p.ui_number(456, 22);
        s.font_size = ao ? (p.layout.aozora_size_groups[8][1] > 0 ? p.layout.aozora_size_groups[8][1] : 30)
                         : pf ? 30 : p.ui_number(457, 30);
        s.row_pitch = s.font_size + p.ui_number(459, 0);
        s.max_row_width = ScreenWidth;
        if (ao) {
            // Aozora 0x42d0cf: unread = 0xffff00 (yellow), chosen_before = 0xffffff (white); ty = y + 6.
            uint32_t rgb = c.chosen_before ? 0xFFFFFFu : 0xFFFF00u;
            s.aozora_shadow = true;
            s.parfait_deco = settings_.option(144) > 0 ? 1 : settings_.option(147) > 0 ? 0 : 2;
            auto bit = settings_.options.find(0x10880);
            s.bold = (bit != settings_.options.end() && bit->second != 0);
            apply_text_gradient(s, rgb);
            draw_text(list, c.text, s, cx + 10, cy + 6 + GlyphTop, c.text_fade / 6.0);
        } else if (pf) {
            // Parfait 0x424429: always white 0xffffff, type 4 (20x30) at (x + 10, y + 6) with Parfait decoration.
            s.top = s.bottom = 0xFFFFFFFFu;
            s.gradient = false;
            s.outline = 0;
            s.parfait_shadow = true;
            s.parfait_deco = settings_.option(144) > 0 ? 1 : settings_.option(147) > 0 ? 0 : 2;
            auto bit = settings_.options.find(0x40000 + 0xa6bc);
            s.bold = (bit != settings_.options.end() && bit->second != 0);
            draw_text(list, c.text, s, cx + 10, cy + 6 + GlyphTop, c.text_fade / 6.0);
        } else {
            s.top = s.bottom = 0xFF000000u | ui_colour(p, c.chosen_before ? 1 : 2);
            s.gradient = false;
            s.outline = 0;
            double ty = cy + std::trunc((h[3] - s.font_size) / 2);
            draw_text(list, c.text, s, cx + 10, ty + GlyphTop, c.text_fade / 6.0);
        }
    }
}

void Game::draw_choices(DrawList& list) {
    if (backlog_open_ || window_hidden_) return; // Aozora 0x422070: hiding window hides choices too
    for (const auto& c : closing_choices_) draw_choice(list, c);
    for (const auto& c : choices_) draw_choice(list, c);
}

// SystemSE_* (names from 0x55286c, 16 bytes apart; sounds [0x6408d0 + 8k]) from System.pac, at システム音 (Button.dat
// row 156, [0x632970]); each has its own sound, so playing one again restarts it.
void Game::play_system_se(int k) {
    static const char* const names[] = {"Cursor", "Select", "Cancel", "Fail", "Menu", "Save", "Start", "Mascot"};
    if (k < 0 || k >= 8) return;
    std::string base = std::string("SystemSE_") + names[k];
    AssetRef ref = engine_.find(base + ".ogg", {"System"});
    if (!ref.valid()) ref = engine_.find(base + ".wav", {"System"});
    if (!ref.valid()) return;
    Json j = Json::object();
    j["Op"] = "play";
    j["Archive"] = ref.archive;
    j["File"] = ref.file;
    j["Channel"] = "sysse" + std::to_string(k);
    // Parfait (0x419c40) & Aozora (0x4181e0): vol * 0x100 >> 6 (no 3/4 factor); Majikoi (0x409591): 3/4.
    j["Volume"] = static_cast<double>(settings_.system_volume) * profile().rules.system_se_scale;
    j["Loop"] = false;
    j["FadeMs"] = 0;
    request(j);
}

} // namespace nexas
