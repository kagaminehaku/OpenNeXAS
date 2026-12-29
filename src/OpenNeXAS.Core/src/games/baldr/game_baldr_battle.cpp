#include "baldr_battle.h"
#include "engine.h"
#include "game.h"
#include "opcodes.h"
#include "text.h"
#include "text_layout.h"

#include <algorithm>
#include <cmath>

namespace nexas {

static constexpr int kBaldrCounts = 1000010; // lists no script has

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
        const auto whole_picture = [this] {
            ScreenView& v = scene_.screen;
            v.zoom_x = v.zoom_y = 1;
            v.cx = ScreenSize::w / 2, v.cy = ScreenSize::h / 2;
            v.zoom_ms = 0;
            ++v.zoom_serial;
            battle_->see_from(static_cast<int>(-v.dx), static_cast<int>(-v.dy));
        };
        switch (id) {
        case builtin::ScreenScroll: battle_->leave_camera(); return std::nullopt; // the script's own way
        case 0x1d6: case 0x1d7: // 0x415ee0, 0x415f00: how far the screen is scrolled
            if (!battle_->camera(x, y)) x = static_cast<int>(-scene_.screen.dx), y = static_cast<int>(-scene_.screen.dy);
            return id == 0x1d6 ? x : y;
        case 0x1e3: // 0x586740
        case 0x1e5: // 0x51ab90: the whole picture again
            if (id == 0x1e5) scene_.pending_audio.push_back({AudioKind::Se, -1, true, "MVOpenCombat", 100, false, 0});
            whole_picture();
            break;
        case 0x1e2: { // (what kind of fight, which)
            const int kind = args.empty() ? 0 : args[0];
            baldr_mode = kind == 3 || kind == 4 || kind == 6 ? static_cast<BaldrMode>(kind) : BaldrMode::Story;
            if (kind != 3 || args.size() < 2) break;
            begin_survival(args[1] + (profile_.is_baldr_divex() ? 1 : 0));
            whole_picture();
            break;
        }
        case 0x1f5: battle_->see_from(static_cast<int>(-scene_.screen.dx), static_cast<int>(-scene_.screen.dy)); break;
        default: break;
        }
        return battle_->command(id, args);
    };
    gear_ = std::make_unique<BaldrGear>(battle_->format(), [this](const std::string& name) { return load_table(name); },
                                        [this](int row) { return battle_->mech_file(row); });
    battle_->gear = gear_.get();
    vm_->gear_reset = [this] { gear_->reset(battle_->difficulty()); };
    vm_->gear_command = [this](uint32_t id, const std::vector<int>& args) { return gear_command(id, args); };
    vm_->gear_window = [this](int kind) { return battle_->played && gear_->ready() && (kind != 1 || (!finding_ && !finds.empty())) && (kind != 2 || !grown.empty()); };
    vm_->training_says = [this](int kind, int number, const std::string& title) {
        lesson.kind = kind, lesson.number = number, lesson.title = title;
        ++lesson.serial;
        if (kind == 2) scene_.pending_audio.push_back({AudioKind::Se, -1, true, "Success", 100, false, 0});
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
            vm_->capture(), battle_->commands(), *gear_, bgm_row_, static_cast<int>(bgm_request_volume_ * 100 + 0.5)});
    };
    vm_->battle_lost = [this] { return battle_->lost() && fight_start_; };
    vm_->battle_says = [this](int side, int face, const std::string& name, const std::string& text) {
        if (battle_->played && battle_->fighting()) battle_->talk.push_back({side, face, name, text});
    };
}

// 0x51d150, 0x5395e0: a stage of the survival mode, with its place, its foes and its music.
void Engine::begin_survival(int stage) {
    const bool second = gear_ && gear_->on(BaldrGear::Plug::SurvivalNew);
    const SurvivalStage s = survival_stage(battle_->format(), second, stage, [this](const std::string& name) { return load_table(name); });
    const std::vector<int> line = battle_->survival_line(s);
    if (line[1] < 0) survived = {}, battle_->clear_record(); // the first one
    battle_->command(BaldrBattle::kSurvival, line);
    survival_stage_shown = stage;
    if (stage - 1 > baldr_count(BaldrCount::Survived, 0)) set_baldr_count(BaldrCount::Survived, 0, stage - 1); // those done
    scene_.pending_audio.push_back({AudioKind::Se, -1, true, "MVOpenCombat", 100, false, 0});
    scene_.screen.white = 0, scene_.screen.white_ms = 250; // the way from the last stage ends in white
    if (s.bgm >= 0 && s.bgm != bgm_row_) scene_.pending_audio.push_back({AudioKind::Bgm, s.bgm, true, "", 100, false, 0});
}

// What the player gets between the battles (0x41a750 .. 0x413130).
std::optional<int> Engine::gear_command(uint32_t id, const std::vector<int>& args) {
    if (!gear_ || !gear_->ready()) return std::nullopt;
    auto I = [&](size_t i) { return i < args.size() ? args[i] : 0; };
    const bool weapon = I(0) >= 0 && I(0) < static_cast<int>(gear_->weapons.size());
    const auto page = [&](std::vector<int>& pages, int row, int kind) {
        if (row < 0 || row >= static_cast<int>(pages.size()) || pages[row] != 0) return;
        pages[row] = 1;
        finds.push_back({kind, row});
    };
    switch (id) {
    case 0x1af: // 0x41a750: the window for them opens
        finds.clear();
        finding_ = true;
        return 0;
    case 0x1b0: // 0x41a7e0: ... and closes
        finding_ = false;
        return 0;
    case 0x1b1: // 0x412f80 (kind, row, switched on, more rows): 0 a weapon, 2 a plug-in, 3 pages of the tutorial; DiveX 5 a mech, 6 coins
        if (I(0) == 0) {
            if (I(1) < 0 || I(1) >= static_cast<int>(gear_->weapons.size()) || gear_->weapons[I(1)].state >= 0) return 0;
            gear_->weapons[I(1)].state = 0;
            finds.push_back({0, I(1)});
        } else if (I(0) == 2) {
            const bool on = I(2) > 0;
            if (gear_->get_plug(I(1), on)) finds.push_back({2, I(1), on});
        } else if (I(0) == 3) {
            for (size_t i = 1; i < args.size(); ++i)
                if (args[i] >= 0) page(gear_->tutorials, args[i], 3);
        } else {
            finds.push_back({I(0), I(1)});
        }
        return 0;
    case 0x1b2: // 0x41a830: a page of the help
        if (!finding_) finds.clear();
        page(gear_->help, I(0), 4);
        if (!gear_->on(BaldrGear::Plug::Help) && !finding_) finds.clear();
        return 0;
    case 0x1cd: // 0x412950
        if (I(0) >= 0 && I(0) < static_cast<int>(gear_->plugs.size())) gear_->plugs[I(0)] = I(1);
        return 0;
    case 0x1ce: return gear_->flags(I(0));
    case 0x1cf: // 0x413080
        if (weapon) gear_->weapons[I(0)].state = I(1);
        return 0;
    case 0x1d0: return weapon ? gear_->weapons[I(0)].state : BaldrGear::kUnknown;
    case 0x1c3: // 0x412b90: the setup of the survival mode, 1 between two stages
        baldr_mode = BaldrMode::Survival;
        return 0;
    case 0x1c1: return 0; // 0x412840: the survival mode, with what the player has in a save
    case 0x1c4: { // 0x412880: how far it went
        const auto& r = battle_->record();
        survived.frames += r.frames, survived.points += r.points;
        survived.combo = std::max(survived.combo, r.combo);
        battle_->clear_record();
        return 0;
    }
    case 0x1e6: battle_->hold(I(0) != 0); return 0; // while the training explains
    case 0x1ee: // Dive2 0x59d370: the gauges are there and move while they act; only the training does this
        battle_->acts_count(I(0) != 0);
        if (I(0) != 0) baldr_mode = BaldrMode::Training;
        return 0;
    // The training (Dive2 0x412790 .. 0x413880).
    case 0x1bc: case 0x1bb: return 0; // its menu; at the end of the last chapter too
    case 0x1b8: lesson.framed = true, lesson.left = I(0), lesson.top = I(1), lesson.right = I(2), lesson.bottom = I(3); return 0;
    case 0x1b9: lesson.framed = false; return 0;
    case 0x1b4: lesson.framed = false, battle_->talk.clear(); return 0;
    case 0x1ba: set_baldr_count(BaldrCount::Trained, I(0), baldr_count(BaldrCount::Trained, I(0)) + 1); return 0;
    case 0x1d2: return baldr_count(BaldrCount::Trained, I(0)); // -1 one that is not there yet; here all are
    // DiveX: its modes and stories, the stages of the survival and of the hell mode.
    case 0xabe: baldr_mode = BaldrMode::Story; return 0;
    case 0xabd: case 0xabb: case 0xab4: return 0;
    case 0xabc: return baldr_count(BaldrCount::Survived, 0);
    case 0xab6: return 0;
    case 0xab3: baldr_mode = BaldrMode::Hell; return 0;
    case 0xabf: set_baldr_count(BaldrCount::HellTried, I(0), baldr_count(BaldrCount::HellTried, I(0)) + 1); return 0;
    case 0xac0: set_baldr_count(BaldrCount::HellWon, I(0), baldr_count(BaldrCount::HellWon, I(0)) + 1); return 0;
    // Recorded fights are not there: whether one is shown or taken, and its beginning and end.
    case 0x1c8: case 0x1c9: case 0x1ca: case 0x1cb: return 0;
    // The end of the fights; what the engine reads before it is needed; the marks over the mechs.
    case 0x1e1: case 0x1e4: case 0x1ec: case 0x1f1: case 0x1f4: return 0;
    case 0x20b: case 0x20c: case 0x20d: case 0x20e: case 0x22a: case 0x27b: return 0;
    case 0x1bf: case 0x1c2: return 0; // 0x41ab20: the setup menu is made; 0x1c0 waits for it
    case 0x1c0: baldr_mode = BaldrMode::Story; return 0;
    case 0x1e7: { // 0x585db0 -> 0x5325d0
        grown.clear();
        const auto& r = battle_->record();
        result = r;
        if (I(0) < 0) {
            survived.frames += r.frames, survived.points += r.points;
            survived.combo = std::max(survived.combo, r.combo);
        }
        if (battle_->played && r.frames > 0) {
            grown = gear_->grow(r.used, r.hand, gear_->on(I(0) < 0 ? BaldrGear::Plug::SurvivalGrowth : BaldrGear::Plug::Growth));
            battle_->clear_record();
        }
        if (I(0) < 0) grown.clear();
        return 0;
    }
    default: return std::nullopt;
    }
}

void Engine::gear_of_fight() {
    if (fight_start_) *gear_ = fight_start_->gear;
}

bool Engine::fight_again(bool own_gear) {
    if (!battle_ || !fight_start_ || !vm_->restore(fight_start_->vm)) return false;
    if (own_gear) fight_start_->gear = *gear_;
    else *gear_ = fight_start_->gear;
    battle_->replay(fight_start_->commands);
    battle_->command(0x1e2, {});
    vm_->wait_for_battle();
    if (fight_start_->bgm >= 0)
        scene_.pending_audio.push_back({AudioKind::Bgm, fight_start_->bgm, true, "", fight_start_->volume, false, 0});
    return true;
}

int Engine::baldr_count(BaldrCount what, int row) const {
    const auto& lists = vm_->global().lists;
    const auto list = lists.find(kBaldrCounts + static_cast<int>(what));
    if (list == lists.end()) return 0;
    const auto one = list->second.find(row);
    return one == list->second.end() ? 0 : one->second;
}

void Engine::set_baldr_count(BaldrCount what, int row, int value) {
    vm_->global().lists[kBaldrCounts + static_cast<int>(what)][row] = value;
    save_global();
}

// The windows a script of BALDR SKY waits for.
void Game::open_baldr_menu(int kind) {
    const auto resume = [this] { continue_vm(); };
    const auto into = [this](int sys_var) { // what is chosen
        return [this, sys_var](int value) {
            engine_.vm().write_sys_var(sys_var, value);
            continue_vm();
        };
    };
    switch (kind) {
    case 0: screen_ = make_baldr_setup_screen(*this); break; // before a battle
    case 1: screen_ = make_baldr_finds_screen(*this); break; // what was found
    case 2: screen_ = make_baldr_result_screen(*this); break; // how the battle went
    case 3: // the survival mode, with the equipment of a save
        screen_ = make_save_screen(*this, false);
        gear_for_ = "Survival.bin";
        screen_->on_close = [this, resume] {
            gear_for_.clear();
            resume();
        };
        return;
    case 4: screen_ = make_baldr_survived_screen(*this); break;
    case 5: return open_training();
    case 6: screen_ = make_baldr_plate_screen(*this, false, into(15)); return;
    case 7: screen_ = make_baldr_plate_screen(*this, true, into(14)); return;
    case 8: screen_ = make_baldr_stage_screen(*this, false, into(2)); return;
    default: screen_ = make_baldr_stage_screen(*this, true, into(11)); return;
    }
    screen_->on_close = resume;
}

// From the title, at the end of the last chapter, or with Escape during one.
void Game::open_training() {
    screen_ = make_baldr_training_screen(
        *this,
        [this](int chapter) {
            engine_.first_sys_vars = {{0, chapter}, {1, -1}};
            engine_.lesson = {};
            start_script("Tutorial.bin", 0);
            engine_.baldr_mode = Engine::BaldrMode::Training;
        },
        [this] {
            if (engine_.baldr_mode == Engine::BaldrMode::Training) return_to_title();
            else continue_vm();
        });
}

void Game::open_game_over() { screen_ = make_game_over_screen(*this, true, engine_.can_fight_again()); }

void Game::open_battle_pause() {
    play_system_se(1);
    if (BaldrBattle* battle = engine_.battle()) battle->let_keys_go();
    screen_ = make_battle_pause_screen(*this, engine_.can_fight_again() && engine_.baldr_mode != Engine::BaldrMode::Survival);
    screen_->on_close = [] {};
}

void Game::set_up_and_fight_again() {
    engine_.gear_of_fight();
    screen_ = make_baldr_setup_screen(*this);
    screen_->on_close = [this] {
        engine_.fight_again(true);
        continue_vm();
    };
}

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
    const BaldrGear& gear = *engine_.gear();
    int speed = 100; // the plug-in 戦闘速度変更
    if (battle->fighting() && gear.on(BaldrGear::Plug::Faster))
        speed = gear.on(BaldrGear::Plug::Faster20) ? 200 : gear.on(BaldrGear::Plug::Faster15) ? 150 : gear.on(BaldrGear::Plug::Faster12) ? 120 : 100;
    for (battle_steps_ += speed; battle_steps_ >= 100; battle_steps_ -= 100) battle->step();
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
    if (battle && name == "Escape" && engine_.baldr_mode == Engine::BaldrMode::Training && !screen_ && !backlog_open_ && !confirm_) {
        if (!down) return true;
        play_system_se(1);
        open_training();
        return true;
    }
    if (!battle || !battle->fighting()) return false;
    if (name == "Escape" && !screen_ && !backlog_open_ && !confirm_) {
        if (down) open_battle_pause();
        return true;
    }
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
    const bool training = engine_.baldr_mode == Engine::BaldrMode::Training;
    if (!battle || !(battle->fighting() || training) || !battle->shown() || screen_) return;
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

    auto fighters = battle->fighters();
    if (training && !battle->fighting()) // nobody aims there
        if (const auto foe = std::find_if(fighters.begin(), fighters.end(), [](const auto& f) { return f.enemy; }); foe != fighters.end()) foe->target = true;
    const auto& screen = engine_.scene().screen;
    const BaldrGear& gear = *engine_.gear();
    const auto shows = [&](int plug) { return !gear.ready() || gear.shows(plug); };
    for (const auto& f : fighters) { // over their heads, and the mark on the target
        if (f.player) continue;
        const double x = f.x + screen.dx, y = f.y + screen.dy;
        if (x < -60 || x > ScreenWidth + 60 || y < -60 || y > ScreenHeight + 60) continue;
        if (f.target && battle->fighting())
            for (int i = 0; i < 6; ++i) draw_spm(list, "LockCursor.spm", frame_of("LockCursor.spm", 1, i), x, y);
        if (!shows(f.enemy ? 59 : 51) && !shows(f.enemy ? 82 : 75)) continue;
        const double gx = std::round(x - 32), gy = std::round(y - 48);
        draw_spm(list, kGauge, frame_of(kGauge, 12, 0), gx, gy);
        bar(frame_of(kGauge, 13, f.enemy ? 0 : 1), gx, gy, static_cast<double>(f.hp) / f.hp_max, false);
    }
    if (double x = 0, y = 0; battle->aims_at(x, y))
        for (int i = 0; i < 6; ++i) draw_spm(list, "LockCursor.spm", frame_of("LockCursor.spm", 1, i), x + screen.dx, y + screen.dy);
    const auto panel = [&](const BaldrBattle::Fighter& f, bool right) {
        const double x = right ? ScreenWidth : 0, side = right ? -1 : 1;
        const int m = right ? 1 : 0, first_plug = right ? 43 : 34; // of its gauges: the whole, the strength, .., the name
        if (!shows(first_plug)) return;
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
        if (shows(first_plug + 4)) { // CForceGauge 0x46b860: up its picture's side, then along below it
            static constexpr double kAt[2][2] = {{3, 8}, {7, 46}};
            for (int i = 0; i < 2 && i * 10000 < f.force_max; ++i) {
                const double gx = x + side * kAt[i][0], gy = kAt[i][1];
                const auto part_of = [&](int step, double part, double opacity) {
                    const size_t first = list.items.size();
                    draw_spm(list, kGauge, frame_of(kGauge, 5, step), right ? 0 : gx, gy, opacity);
                    for (size_t k = first; k < list.items.size(); ++k) {
                        DrawItem& item = list.items[k];
                        if (i == 0) {
                            const float h = std::floor(static_cast<float>(item.h * part));
                            item.sy += item.h - h, item.y += item.h - h, item.h = item.sh = h;
                        } else {
                            item.w = item.sw = std::floor(static_cast<float>(item.w * part));
                        }
                        if (!right) continue;
                        const float l = static_cast<float>(gx) - item.x, r = l - item.w, t = item.y, b = item.y + item.h; // the other way round
                        item.kind = static_cast<int32_t>(DrawKind::SpriteQuad);
                        const float quad[8] = {l, t, r, t, r, b, l, b};
                        std::copy(std::begin(quad), std::end(quad), item.quad);
                        item.x = r;
                    }
                };
                draw_spm(list, kGauge, frame_of(kGauge, 5, i + m * 2), gx, gy);
                const double part = std::clamp((f.force - i * 10000) / 10000.0, 0.0, 1.0);
                part_of(4 + i, part, 1);
                if (part >= 1) part_of(6 + i, 1, 0.5 + 0.5 * std::sin(now_ * 0.012));
            }
        }
        if (shows(first_plug + 1)) draw_spm(list, kGauge, frame_of(kGauge, 0, 2 + m), x + side * 61, 6);
        if (shows(first_plug + 3)) draw_spm(list, kGauge, frame_of(kGauge, 0, 4 + m), x + side * 61, 25);
        // Every 1000 of its strength is a bar of its own.
        const int bars = (std::max(f.hp, 1) - 1) / 1000;
        const auto colour = [&](int k) { return frame_of(kGauge, 1, std::min(k, 11)); };
        if (shows(first_plug + 1) && bars > 0) place(colour(bars - 1), 61, 6, 1);
        const int of = std::min(1000, f.hp_max - bars * 1000);
        if (shows(first_plug + 1))
            place(colour(bars), 61, 6, static_cast<double>(f.hp - bars * 1000) / std::max(1, bars > 0 ? 1000 : of));
        if (shows(first_plug + 3))
            place(frame_of(kGauge, 3, f.overheated ? 2 : f.cooling ? 1 : 0), 61, 25, static_cast<double>(f.heat) / f.heat_max);
        if (shows(first_plug + 7)) {
            draw_spm(list, kGauge, frame_of(kGauge, 0, 6 + m), x + side * 57, 36);
            const std::u32string name = utf8_to_utf32(f.mech->texts[0]);
            draw_text(list, name, {}, small, right ? x - 66 - text_width(name, small) : x + 66, 41);
        }
        for (int i = 0; shows(first_plug + 5) && i < f.boosters_max; ++i) {
            const double px = x + side * (260 + i * 25);
            draw_spm(list, kGauge, frame_of(kGauge, 25, m), px, 40);
            if (i < f.boosters) draw_spm(list, kGauge, frame_of(kGauge, 25, 2 + m), px, 40);
        }
        if (shows(first_plug + 6) && f.guard_max > 0 && f.guard > 0) // the armour, under the heat
            place(frame_of(kGauge, 1, 6), 61, 33, static_cast<double>(f.guard) / f.guard_max);
        if (!right && shows(42)) draw_text(list, "フォース " + std::to_string(gear.points + battle->record().points), small, x + 66, 60);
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
    if (const int combo = battle->combo(); combo > 1 && (shows(89) || shows(104))) {
        const std::string digits = std::to_string(combo);
        draw_spm(list, kGauge, frame_of(kGauge, 17, 0), 70, 130);
        double x = 70 - (static_cast<double>(digits.size()) - 1) * 12;
        for (const char c : digits) { // each in two halves
            for (int half = 0; half < 2; ++half) draw_spm(list, kGauge, frame_of(kGauge, 19, (c - '0') * 2 + half), x, 130);
            x += 24;
        }
        if (shows(105)) {
            const std::u32string damage = utf8_to_utf32(std::to_string(battle->hits_of_combo()) + " DAMAGE");
            draw_text(list, damage, {}, small, 70 - text_width(damage, small) / 2, 178);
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
    if (const int left = battle->intro(); left > 0 && battle->survival()) { // STAGE and its number, each lit up once
        const double a = std::min({1.0, (BaldrBattle::kIntro - left) / 15.0, left / 15.0});
        const double lit = std::clamp((left - 55) / 30.0, 0.0, 1.0) * a;
        static const std::string kStage = "SurvivalStage.spm";
        const std::string digits = std::to_string(engine_.survival_stage_shown);
        for (int light = 0; light < 2; ++light) {
            const double part = light ? lit : a;
            if (part <= 0) continue;
            for (int y : {220, 396}) draw_spm(list, kStage, frame_of(kStage, light * 3, 0), 400, y, part);
            for (int i = 0; i < 5; ++i) draw_spm(list, kStage, frame_of(kStage, light * 3 + 1, i), 260 + i * 70, 252, part);
            double x = 400 - (static_cast<double>(digits.size()) - 1) * 21;
            for (const char c : digits) draw_spm(list, kStage, frame_of(kStage, light * 3 + 2, c - '0'), x, 326, part), x += 42;
        }
    } else if (left > 0) {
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

void Game::draw_training(DrawList& list) {
    const auto& lesson = engine_.lesson;
    if (!engine_.battle() || screen_) return;
    if (lesson.framed) {
        const float l = static_cast<float>(lesson.left), t = static_cast<float>(lesson.top), r = static_cast<float>(lesson.right), b = static_cast<float>(lesson.bottom);
        const float at[4][4] = {{l, t, r - l, 3}, {l, b - 3, r - l, 3}, {l, t, 3, b - t}, {r - 3, t, 3, b - t}};
        for (const auto& side : at) {
            DrawItem& item = list.add(DrawKind::Fill);
            item.x = side[0], item.y = side[1], item.w = side[2], item.h = side[3];
            item.color = 0xFFFF0000, item.opacity = static_cast<float>(0.75 + 0.25 * std::cos(now_ * 0.012));
        }
    }
    if (lesson.serial != lesson_seen_) lesson_seen_ = lesson.serial, lesson_from_ = now_;
    const double frames = (now_ - lesson_from_) * 60 / 1000.0, last = lesson.kind == 0 ? 300 : 130;
    if (lesson.kind < 0 || frames >= last) return;
    const double part = std::min({1.0, frames / 16, (last - frames) / 16});
    static const std::string kSheet = "TutorialMessage.spm";
    if (lesson.kind != 0) { // SUCCESS, FAILURE: out of the middle
        const SpmFile* spm = engine_.load_spm(kSheet);
        const int anim = lesson.kind == 2 ? 19 : 20;
        if (!spm || anim >= static_cast<int>(spm->animations.size()) || spm->animations[anim].steps.empty()) return;
        const size_t first = list.items.size();
        draw_spm(list, kSheet, spm->animations[anim].steps[0].frame, 400, 220, part);
        const double wide = std::min(1.0, frames / 16);
        for (size_t i = first; i < list.items.size(); ++i) {
            DrawItem& item = list.items[i];
            item.x = static_cast<float>(400 + (item.x - 400) * wide), item.w = static_cast<float>(item.w * wide);
        }
        return;
    }
    const auto picture = [&](int anim, double x, double y) {
        const SpmFile* spm = engine_.load_spm(kSheet);
        if (spm && anim < static_cast<int>(spm->animations.size()) && !spm->animations[anim].steps.empty())
            draw_spm(list, kSheet, spm->animations[anim].steps[0].frame, x, y, part);
    };
    const double x = -(1 - std::min(1.0, frames / 16)) * 200;
    picture(18, x + 45, 122), picture(17, x + 45, 122), picture(0, x + 74, 136);
    TextStyle s;
    s.font_size = s.char_width = 14, s.row_pitch = 20, s.max_row_width = 100000;
    s.outline = 1, s.gradient = false, s.bold = false, s.top = s.bottom = 0xFFFFFFFFu;
    draw_text(list, "LESSON " + std::to_string(lesson.number), s, x + 80, 90, 1 << 30, part);
    s.font_size = s.char_width = 20;
    draw_text(list, lesson.title, s, x + 80, 110, 1 << 30, part);
}

} // namespace nexas
