#include "baldr_battle.h"
#include "engine.h"
#include "game.h"
#include "opcodes.h"
#include "text.h"
#include "text_layout.h"

#include <algorithm>
#include <cmath>

namespace nexas {

void Engine::make_battle() {
    battle_.reset();
    if (!profile_.has_baldr_battle()) return;
    BaldrBattle::Files files;
    files.read = [this](const std::string& name) -> std::optional<std::vector<uint8_t>> {
        const AssetRef ref = find_anywhere(name);
        return ref.valid() ? read_file(ref.archive, ref.file) : std::nullopt;
    };
    files.sprite = [this](const std::string& name) { return load_spm(name); };
    battle_ = std::make_unique<BaldrBattle>(std::move(files), profile_.is_baldr_dive1()  ? BaldrFormat::Dive1
                                                              : profile_.is_baldr_divex() ? BaldrFormat::DiveX
                                                                                          : BaldrFormat::Dive2);
    vm_->battle_command = [this](uint32_t id, const std::vector<int>& args) -> std::optional<int> {
        int x = 0, y = 0;
        switch (id) {
        case builtin::ScreenScroll: battle_->leave_camera(); return std::nullopt; // the script's own way
        case 0x1d6: case 0x1d7: // 0x415ee0, 0x415f00: how far the screen is scrolled
            if (!battle_->camera(x, y)) x = static_cast<int>(-scene_.screen.dx), y = static_cast<int>(-scene_.screen.dy);
            return id == 0x1d6 ? x : y;
        case 0x1e3: // 0x586740
        case 0x1e5: { // 0x51ab90: the whole picture again
            if (id == 0x1e5) scene_.pending_audio.push_back({AudioKind::Se, -1, true, "MVOpenCombat", 100, false, 0});
            ScreenView& v = scene_.screen;
            v.zoom_x = v.zoom_y = 1;
            v.cx = ScreenSize::w / 2, v.cy = ScreenSize::h / 2;
            v.zoom_ms = 0;
            ++v.zoom_serial;
            battle_->see_from(static_cast<int>(-v.dx), static_cast<int>(-v.dy));
            break;
        }
        case 0x1f5: battle_->see_from(static_cast<int>(-scene_.screen.dx), static_cast<int>(-scene_.screen.dy)); break;
        default: break;
        }
        return battle_->command(id, args);
    };
    vm_->battle_acts = [this] {
        if (!battle_->live) battle_->finish_acting();
        return battle_->acting();
    };
    battle_->difficulty = [this] { return vm_->battle_difficulty_get ? vm_->battle_difficulty_get() : vm_->battle_difficulty; };
    vm_->battle_fights = [this] {
        if (battle_->fighting() && !battle_->played) battle_->win();
        return battle_->fighting();
    };
    vm_->battle_begins = [this] {
        fight_start_ = std::make_unique<FightStart>(FightStart{
            vm_->capture(), battle_->commands(), bgm_row_, static_cast<int>(bgm_request_volume_ * 100 + 0.5)});
    };
    vm_->battle_lost = [this] { return battle_->lost() && fight_start_; };
    vm_->battle_says = [this](int side, int face, const std::string& name, const std::string& text) {
        if (battle_->played && battle_->fighting()) battle_->talk.push_back({side, face, name, text});
    };
}

bool Engine::fight_again() {
    if (!battle_ || !fight_start_ || !vm_->restore(fight_start_->vm)) return false;
    battle_->replay(fight_start_->commands);
    battle_->command(0x1e2, {});
    vm_->wait_for_battle();
    if (fight_start_->bgm >= 0)
        scene_.pending_audio.push_back({AudioKind::Bgm, fight_start_->bgm, true, "", fight_start_->volume, false, 0});
    return true;
}

void Game::open_game_over() { screen_ = make_game_over_screen(*this, true, engine_.can_fight_again()); }

void Game::fight_again() {
    close_screen();
    engine_.fight_again();
    continue_vm();
}

void Game::step_battle() {
    BaldrBattle* battle = engine_.battle();
    if (!battle) return;
    battle->live = !fast();
    battle->played = true;
    step_battle_talk();
    if (!battle->shown() || engine_.scene().sprites_paused || screen_ || backlog_open_ || confirm_) return;
    battle->step();
    for (auto& s : battle->sounds)
        if (battle->live && (!s.name.empty() || s.channel >= 0))
            engine_.scene().pending_audio.push_back({AudioKind::Se, s.channel, !s.name.empty(), s.name, 100, s.channel >= 0, 0});
    battle->sounds.clear();
    int x = 0, y = 0;
    if (!battle->camera(x, y)) return;
    auto& screen = engine_.scene().screen;
    screen.dx = -x, screen.dy = -y;
    screen.scroll_ms = 0;
    view_.dx.set(-x), view_.dy.set(-y);
}

// The arena in its own places; draw_world moves it by the scroll and zooms it.
void Game::draw_battle(DrawList& list) {
    const BaldrBattle* battle = engine_.battle();
    if (!battle || !battle->shown()) return;
    const double kx = std::max(0.05, transition_ ? 1.0 : view_.zoom_x.at(now_)), ky = std::max(0.05, transition_ ? 1.0 : view_.zoom_y.at(now_));
    const double cx = view_.cx.at(now_), cy = view_.cy.at(now_), dx = view_.dx.at(now_), dy = view_.dy.at(now_);
    const double margin = 40 / std::min(kx, ky); // the screen may shake
    const double left = cx - cx / kx - dx - margin, right = cx + (ScreenWidth - cx) / kx - dx + margin;
    const double top = cy - cy / ky - dy - margin, bottom = cy + (ScreenHeight - cy) / ky - dy + margin;

    DrawItem& black = list.add(DrawKind::Fill);
    black.flags = DrawWorld;
    black.x = static_cast<float>(left), black.y = static_cast<float>(top);
    black.w = static_cast<float>(right - left), black.h = static_cast<float>(bottom - top);
    black.color = 0xFF000000;
    if (const AssetRef sheet = engine_.find_anywhere(battle->tile_file()); sheet.valid()) {
        const int picture = texture({sheet.archive, sheet.file, false, ImageEffect{}});
        for (const auto& t : battle->tiles()) {
            if (t.x >= right || t.x + t.w <= left || t.y >= bottom || t.y + t.h <= top) continue;
            DrawItem& item = list.add(DrawKind::Sprite);
            item.texture = picture;
            item.flags = DrawWorld;
            item.sx = static_cast<float>(t.sx), item.sy = static_cast<float>(t.sy);
            item.sw = item.w = static_cast<float>(t.w), item.sh = item.h = static_cast<float>(t.h);
            item.x = static_cast<float>(t.x), item.y = static_cast<float>(t.y);
        }
    }
    for (const auto& s : battle->sprites()) {
        const SpmFile* spm = engine_.load_spm(*s.file);
        if (!spm || s.frame < 0 || s.frame >= static_cast<int>(spm->frames.size())) continue;
        for (const SpmPart& p : spm->frames[s.frame].parts) { // 0x6d9060
            if (p.image < 0 || p.image >= static_cast<int>(spm->images.size())) continue;
            const AssetRef ref = engine_.find_anywhere(spm->images[p.image]);
            if (!ref.valid()) continue;
            double x0 = p.dest_left * s.zoom_x, x1 = p.dest_right * s.zoom_x, y0 = p.dest_top * s.zoom_y, y1 = p.dest_bottom * s.zoom_y;
            if (s.flip_x) std::tie(x0, x1) = std::pair{-x1, -x0};
            if (s.flip_y) std::tie(y0, y1) = std::pair{-y1, -y0};
            if (s.x + x1 < left || s.x + x0 > right || s.y + y1 < top || s.y + y0 > bottom) continue;
            const bool flip_x = s.flip_x != ((p.flag & 0x10000000) != 0), flip_y = s.flip_y != ((p.flag & 0x20000000) != 0);
            DrawItem& item = list.add(DrawKind::Sprite);
            item.flags = DrawWorld;
            item.sx = static_cast<float>(p.src_left), item.sy = static_cast<float>(p.src_top);
            item.sw = static_cast<float>(p.src_right - p.src_left), item.sh = static_cast<float>(p.src_bottom - p.src_top);
            item.x = static_cast<float>(s.x + x0), item.y = static_cast<float>(s.y + y0);
            item.w = static_cast<float>(x1 - x0), item.h = static_cast<float>(y1 - y0);
            ImageEffect effect;
            if (s.shadow) { // black, as thick as the picture's own alpha
                item.opacity = static_cast<float>(s.value);
                effect.flags = 1, effect.v1 = 0;
            } else if (s.blit == 0) {
                item.opacity = static_cast<float>(std::clamp(p.alpha, 0, 256) / 256.0 * std::clamp(s.value, 0.0, 1.0));
                const int own = p.flag & 0x0fffffff;
                if (own != 0 && own != 0x80) item.aux = own;
            } else {
                item.opacity = static_cast<float>(std::clamp(s.value, 0.0, 1.0));
                item.aux = s.blit == 0x80 ? 0 : s.blit;
                item.color = s.color;
            }
            item.texture = texture({ref.archive, ref.file, false, effect});
            if (!flip_x && !flip_y) continue;
            item.kind = static_cast<int32_t>(DrawKind::SpriteQuad);
            const float l = flip_x ? item.x + item.w : item.x, r = flip_x ? item.x : item.x + item.w;
            const float t = flip_y ? item.y + item.h : item.y, b = flip_y ? item.y : item.y + item.h;
            const float quad[8] = {l, t, r, t, r, b, l, b};
            std::copy(std::begin(quad), std::end(quad), item.quad);
        }
    }
}

// The keys of a fight: the arrows and the four buttons of the settings.
bool Game::battle_key(const std::string& name, bool down) {
    BaldrBattle* battle = engine_.is_open() ? engine_.battle() : nullptr;
    if (!battle || !battle->fighting()) return false;
    static constexpr std::pair<const char*, unsigned> kArrows[] = {
        {"Up", BaldrBattle::kKeyUp}, {"Down", BaldrBattle::kKeyDown}, {"Left", BaldrBattle::kKeyLeft}, {"Right", BaldrBattle::kKeyRight}};
    const std::pair<int, unsigned> buttons[] = {{Settings::KeyA, BaldrBattle::kKeyA}, {Settings::KeyB, BaldrBattle::kKeyB},
                                                {Settings::KeyC, BaldrBattle::kKeyC}, {Settings::KeyD, BaldrBattle::kKeyD}};
    unsigned key = 0;
    for (const auto& [arrow, bit] : kArrows)
        if (name == arrow) key = bit;
    for (const auto& [row, bit] : buttons)
        if (name == settings_.key(row)) key = bit;
    if (!key) return false;
    if (!down) battle->key(key, false);
    if (screen_ || backlog_open_ || confirm_) return false;
    if (down) battle->key(key, true);
    return true;
}

namespace {

// A talk's text without the message window's codes; `voice` is what @v names.
std::string plain_talk(const std::string& text, std::string* voice) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '@' || i + 1 >= text.size()) {
            out += text[i];
            continue;
        }
        const char code = text[++i];
        if (code == 'n') out += '\n';
        else if (code == 'v' || code == 'h') {
            std::string name;
            while (i + 1 < text.size() && (std::isalnum(static_cast<unsigned char>(text[i + 1])) || text[i + 1] == '_')) name += text[++i];
            if (code == 'v' && voice) *voice = name;
        } else if (code == 'r') { // base@reading@
            const size_t reading = text.find('@', i + 1), end = reading == std::string::npos ? reading : text.find('@', reading + 1);
            if (end == std::string::npos) continue;
            out += text.substr(i + 1, reading - i - 1);
            i = end;
        }
    }
    return out;
}

} // namespace

void Game::step_battle_talk() {
    BaldrBattle* battle = engine_.battle();
    if (!battle || battle->talk.empty() || screen_ || backlog_open_ || confirm_) return;
    auto& t = battle->talk.front();
    if (t.frames++ == 0) {
        std::string voice;
        plain_talk(t.text, &voice);
        if (!voice.empty()) engine_.scene().pending_audio.push_back({AudioKind::Voice, 0, true, voice, 100, false, 0});
        return;
    }
    const int least = 60 + static_cast<int>(plain_talk(t.text, nullptr).size()); // three bytes a character
    if (t.frames > least && !(t.frames < 1200 && audio_.is_playing("voice"))) battle->talk.erase(battle->talk.begin());
}

// The gauges (CMainGauge 0x4712a0, CHpGauge 0x46f710, CHeatGauge 0x46cbf0, CBoostGauge 0x467590), the player's on the left and
// the target's on the right; the weapons; what is said.
void Game::draw_fight(DrawList& list) {
    BaldrBattle* battle = engine_.battle();
    if (!battle || !battle->fighting() || !battle->shown() || screen_) return;
    static const std::string kGauge = "BattleGauge.spm";
    const auto frame_of = [&](const std::string& file, int anim, int step) {
        const SpmFile* spm = engine_.load_spm(file);
        if (!spm || anim < 0 || anim >= static_cast<int>(spm->animations.size())) return -1;
        const auto& steps = spm->animations[anim].steps;
        return step >= 0 && step < static_cast<int>(steps.size()) ? steps[step].frame : -1;
    };
    // The first part of a bar, or of one that fills from the right.
    const auto bar = [&](int frame, double x, double y, double part, bool mirrored, double opacity = 1) {
        const size_t first = list.items.size();
        draw_spm(list, kGauge, frame, x, y, opacity);
        part = std::clamp(part, 0.0, 1.0);
        for (size_t i = first; i < list.items.size(); ++i) {
            DrawItem& item = list.items[i];
            const float w = std::floor(static_cast<float>(item.w * part));
            if (mirrored) { // the picture leans the other way
                const float l = item.x + item.w, r = item.x + item.w - w, t = item.y, b = item.y + item.h;
                item.kind = static_cast<int32_t>(DrawKind::SpriteQuad);
                const float quad[8] = {l, t, r, t, r, b, l, b};
                std::copy(std::begin(quad), std::end(quad), item.quad);
                item.x = r;
            }
            item.w = w, item.sw = w;
        }
    };
    TextStyle small;
    small.font_size = 12, small.char_width = 12, small.row_pitch = 16, small.max_row_width = 100000;
    small.outline = 1, small.gradient = false, small.bold = false;
    small.top = small.bottom = 0xFFFFFFFFu;

    const auto fighters = battle->fighters();
    const auto& screen = engine_.scene().screen;
    for (const auto& f : fighters) { // over their heads, and the mark on the target
        if (f.player) continue;
        const double x = f.x + screen.dx, y = f.y + screen.dy;
        if (x < -60 || x > ScreenWidth + 60 || y < -60 || y > ScreenHeight + 60) continue;
        if (f.target)
            for (int i = 0; i < 6; ++i) draw_spm(list, "LockCursor.spm", frame_of("LockCursor.spm", 1, i), x, y);
        const double gx = std::round(x - 32), gy = std::round(y - 48);
        draw_spm(list, kGauge, frame_of(kGauge, 12, 0), gx, gy);
        bar(frame_of(kGauge, 13, f.enemy ? 0 : 1), gx, gy, static_cast<double>(f.hp) / f.hp_max, false);
    }
    if (double x = 0, y = 0; battle->aims_at(x, y))
        for (int i = 0; i < 6; ++i) draw_spm(list, "LockCursor.spm", frame_of("LockCursor.spm", 1, i), x + screen.dx, y + screen.dy);
    const auto panel = [&](const BaldrBattle::Fighter& f, bool right) {
        const double x = right ? ScreenWidth : 0, side = right ? -1 : 1;
        const int m = right ? 1 : 0;
        draw_spm(list, kGauge, frame_of(kGauge, 0, 0 + m), x, 0);
        const auto place = [&](int frame, double dx, double y, double part) {
            if (!right) return bar(frame, x + dx, y, part, false);
            const size_t first = list.items.size();
            bar(frame, 0, y, part, true);
            for (size_t i = first; i < list.items.size(); ++i) { // 0 of the picture is its right end
                DrawItem& item = list.items[i];
                const float move = static_cast<float>(x - dx) - (item.quad[0]);
                item.x += move;
                for (int k = 0; k < 8; k += 2) item.quad[k] += move;
            }
        };
        draw_spm(list, kGauge, frame_of(kGauge, 0, 2 + m), x + side * 61, 6);
        draw_spm(list, kGauge, frame_of(kGauge, 0, 4 + m), x + side * 61, 25);
        // Every 1000 of its strength is a bar of its own.
        const int bars = (std::max(f.hp, 1) - 1) / 1000;
        const auto colour = [&](int k) { return frame_of(kGauge, 1, std::min(k, 11)); };
        if (bars > 0) place(colour(bars - 1), 61, 6, 1);
        const int of = std::min(1000, f.hp_max - bars * 1000);
        place(colour(bars), 61, 6, static_cast<double>(f.hp - bars * 1000) / std::max(1, bars > 0 ? 1000 : of));
        place(frame_of(kGauge, 3, f.overheated ? 2 : f.cooling ? 1 : 0), 61, 25, static_cast<double>(f.heat) / f.heat_max);
        draw_spm(list, kGauge, frame_of(kGauge, 0, 6 + m), x + side * 57, 36);
        const std::u32string name = utf8_to_utf32(f.mech->texts[0]);
        draw_text(list, name, {}, small, right ? x - 66 - text_width(name, small) : x + 66, 41);
        for (int i = 0; i < f.boosters_max; ++i) {
            const double px = x + side * (260 + i * 25);
            draw_spm(list, kGauge, frame_of(kGauge, 25, m), px, 40);
            if (i < f.boosters) draw_spm(list, kGauge, frame_of(kGauge, 25, 2 + m), px, 40);
        }
        if (f.force >= 10000) draw_text(list, std::string("FORCE"), small, right ? x - 48 : x + 10, 22);
    };
    for (const auto& f : fighters) {
        if (f.player) panel(f, false);
        else if (f.target) panel(f, true);
    }
    // The weapons its buttons have now.
    static const std::string kButton = "WeaponButton.spm";
    const auto hand = battle->hand();
    for (int i = 0; i < 3; ++i) {
        const double x = 8 + i * 166, y = ScreenHeight - 30;
        const auto* w = hand[i].weapon;
        draw_spm(list, kButton, frame_of(kButton, w ? 0 : 2, 0), x, y);
        if (!w) continue;
        const std::u32string name = utf8_to_utf32(w->texts[0]);
        draw_text(list, name, {}, small, x + 8, y + 3, 1 << 30, hand[i].used ? 0.45 : 1);
        if (hand[i].used) draw_spm(list, kButton, frame_of(kButton, 3, 0), x, y, 0.5);
        const size_t first = list.items.size();
        draw_spm(list, kButton, frame_of(kButton, 4, 0), x + 32, y + 19);
        const float part = std::min(1.0f, static_cast<float>(w->numbers[3]) / 40);
        for (size_t k = first; k < list.items.size(); ++k) list.items[k].w = list.items[k].sw = std::floor(list.items[k].sw * part);
    }
    if (const int combo = battle->combo(); combo > 1) {
        const std::string digits = std::to_string(combo);
        draw_spm(list, kGauge, frame_of(kGauge, 17, 0), 70, 130);
        double x = 70 - (static_cast<double>(digits.size()) - 1) * 12;
        for (const char c : digits) { // each in two halves
            for (int half = 0; half < 2; ++half) draw_spm(list, kGauge, frame_of(kGauge, 19, (c - '0') * 2 + half), x, 130);
            x += 24;
        }
    }
    if (const int left = battle->countdown(); left >= 0) { // Dive2 0x4903d0, 0x490e10, the places 0x762240
        TextStyle s = small;
        s.font_size = s.char_width = 32, s.row_pitch = 40;
        s.top = s.bottom = left > 1800 ? 0xFF00E0FFu : 0xFFFF0000u;
        const int parts[3] = {left / 3600 % 100, left / 60 % 60, left % 60 * 5 / 3};
        static constexpr int kAt[6] = {684, 700, 722, 738, 760, 776};
        for (int i = 0; i < 6; ++i)
            draw_text(list, std::string(1, static_cast<char>('0' + (i % 2 ? parts[i / 2] % 10 : parts[i / 2] / 10))), s, kAt[i], 80);
        draw_text(list, std::string(":"), s, 715, 78);
        draw_text(list, std::string("."), s, 753, 80);
    }
    if (const int left = battle->intro(); left > 0) {
        const double a = std::min({1.0, (BaldrBattle::kIntro - left) / 15.0, left / 15.0});
        static const std::string kOpen = "OpenCombat.spm";
        for (int anim = 0; anim < 5; ++anim)
            for (int i = 0; i < 2; ++i) draw_spm(list, kOpen, frame_of(kOpen, anim, i), ScreenWidth / 2, ScreenHeight / 2, a);
        for (int i = 0; i < 10; ++i) draw_spm(list, kOpen, frame_of(kOpen, 6, i), ScreenWidth / 2, ScreenHeight / 2, a);
    }
    if (!battle->talk.empty()) {
        const auto& t = battle->talk.front();
        const double y = ScreenHeight - 156;
        DrawItem& paper = list.add(DrawKind::Fill);
        paper.x = 22, paper.y = static_cast<float>(y), paper.w = 755, paper.h = 120;
        paper.color = 0xFF101C28, paper.opacity = 0.8f;
        TextStyle s = small;
        s.font_size = 18, s.char_width = 18, s.row_pitch = 24;
        draw_text(list, t.name, s, 40, y + 10);
        const std::string text = plain_talk(t.text, nullptr);
        double row = y + 38;
        for (size_t at = 0; at <= text.size(); row += 24) {
            const size_t end = std::min(text.find('\n', at), text.size());
            draw_text(list, text.substr(at, end - at), s, 52, row);
            at = end + 1;
        }
    }
}

} // namespace nexas
