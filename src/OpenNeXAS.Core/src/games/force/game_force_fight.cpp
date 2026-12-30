// BALDR FORCE's net (fight.h) in the engine and the player: its files, its sounds, its keys, its saves, its picture.
#include "engine.h"
#include "force.h"
#include "game.h"
#include "games/force/fight.h"
#include "engine/engine_internal.h"
#include "grp_image.h"
#include "text.h"
#include "ui/own_ui.h"

#include <algorithm>
#include <cstring>
#include <memory>

namespace nexas {

using force::Arms;
using force::Fight;

namespace {

constexpr int VoiceChannel = 90, DoorChannel = 91, FirstLoop = 100;

std::string base_name(const std::string& path) { return path.substr(path.rfind('/') + 1); }

} // namespace

// "Bmp/Meka/akira.spr": the folders beside the archives are archives as well, by their first part.
AssetRef Engine::net_file(const std::string& path) const {
    const std::string archive = lower_ascii(path.substr(0, path.find('/'))), file = base_name(path);
    const auto it = archives_.find(archive);
    const std::string key = lower_ascii(file);
    if (it == archives_.end() || (!it->second.by_name.count(key) && !it->second.loose_files.count(key))) return find_anywhere(file);
    return {archive, file};
}

// A picture of the net: the last colour of its palette is clear (0x401cb0).
std::optional<std::vector<uint8_t>> Engine::net_picture(const std::string& file) const {
    const AssetRef ref = find_anywhere(file);
    const auto data = ref.valid() ? read_file(ref.archive, ref.file) : std::nullopt;
    if (!data) return std::nullopt;
    const std::unique_ptr<GrpImage, void (*)(GrpImage*)> picture(grp_decode(data->data(), data->size()), grp_free);
    if (!picture) return std::nullopt;
    const auto pixels = grp_to_bgra(*picture);
    const size_t count = static_cast<size_t>(picture->width) * picture->height;
    if (pixels.size() < count * 4) return std::nullopt;
    std::vector<uint8_t> out(12 + count * 4);
    const uint32_t size[2] = {picture->width, picture->height};
    std::memcpy(out.data(), "NBGR", 4);
    std::memcpy(out.data() + 4, size, 8);
    for (size_t i = 0; i < count; ++i) {
        if (picture->bpp == 8 && picture->pixels[i] == 255) continue;
        std::memcpy(&out[12 + i * 4], &pixels[i * 4], 3);
        out[12 + i * 4 + 3] = 255;
    }
    return out;
}

std::unique_ptr<Fight> Engine::new_net() {
    Fight::Files files;
    files.read = [this](const std::string& path) -> std::optional<std::vector<uint8_t>> {
        const AssetRef ref = net_file(path);
        return ref.valid() ? read_file(ref.archive, ref.file) : std::nullopt;
    };
    files.size = [this](const std::string& path, int& width, int& height) {
        const AssetRef ref = net_file(path);
        return ref.valid() && size_of(ref, width, height);
    };
    files.texture = [this](const std::string& path, int how) { return net_texture ? net_texture(path, how) : -1; };
    files.sound = [this](const std::string& path, int number, bool loop) {
        if (!net_live) return;
        const int channel = number < 0 ? VoiceChannel : number == 1000 ? DoorChannel : loop ? FirstLoop + number : -1;
        if (channel >= 0) net_loops_.insert(channel);
        scene_.pending_audio.push_back({AudioKind::Se, channel, true, base_name(path), 100, loop, 0});
    };
    files.hush = [this](int number) {
        if (number < 0) {
            for (const int channel : net_loops_) scene_.pending_audio.push_back({AudioKind::Se, channel, false, "", 0, false, 0});
            net_loops_.clear();
        } else if (const int channel = number == 1000 ? DoorChannel : FirstLoop + number; net_loops_.erase(channel)) {
            scene_.pending_audio.push_back({AudioKind::Se, channel, false, "", 0, false, 0});
        }
    };
    return std::make_unique<Fight>(std::move(files));
}

void Engine::make_net() {
    net_.reset();
    forget_net();
    if (!profile_.is_force()) return;
    net_ = new_net();
    net_->start_records();
    vm_->net_command = [this](int id, const std::vector<int>& args, const std::string& text) {
        if (id == 0x87 && net_played) net_start_ = capture(false);
        return net_->command(id, args, text);
    };
    vm_->net_waits = [this] {
        if (!net_played && net_->fighting()) net_->win(); // nobody plays it
        if (!net_live) net_->finish();
        return net_->waiting();
    };
    vm_->net_arms = [this](int id) -> std::string {
        Arms& arms = net_->arms;
        if (id == 0x29) arms.start(), net_->start_records(), forget_net();
        const int making = arms.making;
        return id == 0x1e && arms.made() ? sjis_to_utf8(net_->attack_name(Arms::number(making))) : "";
    };
}

std::optional<std::vector<uint8_t>> Engine::net_text(const std::string& name) const {
    std::vector<std::string> part;
    size_t at = 0;
    while (part.size() < 4) {
        const size_t end = name.find('|', at);
        if (end == std::string::npos) return std::nullopt;
        part.push_back(name.substr(at, end - at));
        at = end + 1;
    }
    auto& font = net_fonts_[part[0]];
    if (!font) {
        font = std::make_shared<force::NetFont>();
        const AssetRef ref = net_file("Dat/" + part[0]);
        if (const auto data = ref.valid() ? read_file(ref.archive, ref.file) : std::nullopt)
            if (auto read = force::NetFont::read(*data)) *font = std::move(*read);
    }
    if (font->width <= 0) return std::nullopt;
    const auto rgb = [&](int i) { return static_cast<uint32_t>(std::strtoul(part[i].c_str(), nullptr, 16)); };
    return font->draw(name.substr(at), rgb(1), rgb(2), rgb(3));
}

bool Engine::dive_again() {
    const Json from = net_dive_;
    return !from.is_null() && restore(from);
}

bool Engine::fight_net_again() {
    const Json from = net_start_;
    if (from.is_null() || !restore(from)) return false;
    net_->command(0x87, {}, "");
    vm_->wait_for_battle();
    return true;
}

Json Engine::arms_lines() const {
    const Arms& arms = net_->arms;
    Json all = Json::object(), sets = Json::array(), rows = Json::array();
    for (const auto& set : arms.sets)
        for (const int n : set) sets.push_back(n);
    for (const auto& r : arms.rows)
        for (const int n : {r.state, r.level, r.practice, r.points, r.relief}) rows.push_back(n);
    all["Set"] = arms.set;
    all["Making"] = arms.making;
    all["Sets"] = std::move(sets);
    all["Rows"] = std::move(rows);
    Json met = Json::array(); // the machines that were met
    for (const auto& r : net_->records) met.push_back((r.met ? 1 : 0) | (r.known ? 2 : 0) | (r.pilot ? 4 : 0) | std::min(r.fights, 1 << 20) << 3);
    all["Met"] = std::move(met);
    return all;
}

void Engine::read_arms(const Json& vm) {
    Arms& arms = net_->arms;
    arms.start();
    net_->start_records();
    if (!vm.has("Arms")) return; // saved before they were kept
    const Json& all = vm["Arms"];
    if (all.has("Met") && all["Met"].items().size() == net_->records.size())
        for (size_t i = 0; i < net_->records.size(); ++i) {
            const int n = std::max(0, all["Met"].items()[i].as_int());
            net_->records[i] = {(n & 1) != 0, (n & 2) != 0, (n & 4) != 0, n >> 3};
        }
    const auto &sets = all["Sets"].items(), &rows = all["Rows"].items();
    if (sets.size() != Arms::Sets * Arms::Slots || rows.size() != Arms::All * 5) return;
    for (size_t i = 0; i < arms.rows.size(); ++i) {
        const auto at = [&](size_t n, int low, int high) { return std::clamp(rows[i * 5 + n].as_int(), low, high); };
        auto& r = arms.rows[i];
        r = {};
        r.state = at(0, 0, Arms::Had), r.level = at(1, 0, 2), r.practice = at(2, 0, 1 << 24);
        r.points = at(3, 0, 1 << 24), r.relief = at(4, 0, Arms::MostRelief);
    }
    for (size_t i = 0; i < sets.size(); ++i) {
        const int slot = static_cast<int>(i % Arms::Slots), place = Arms::place(sets[i].as_int());
        if (Arms::known(place) && (place >= Arms::Weapons) == (slot == Arms::Crash)) arms.sets[i / Arms::Slots][slot] = Arms::number(place);
    }
    arms.set = std::clamp(all["Set"].as_int(), 0, Arms::Sets - 1);
    arms.making = Arms::known(all["Making"].as_int()) ? all["Making"].as_int() : -1;
}

Json Engine::net_lines() const {
    Json lines = Json::array();
    for (const auto& [values, text] : net_->log()) {
        Json one = Json::object(), numbers = Json::array();
        for (int value : values) numbers.push_back(value);
        one["Do"] = std::move(numbers);
        if (!text.empty()) one["Text"] = text;
        lines.push_back(std::move(one));
    }
    return lines;
}

void Engine::replay_net(const Json& vm) {
    std::vector<std::pair<std::vector<int>, std::string>> lines;
    if (vm.has("Net"))
        for (const auto& one : vm["Net"].items()) {
            lines.emplace_back();
            for (const auto& value : one["Do"].items()) lines.back().first.push_back(value.as_int());
            if (one.has("Text")) lines.back().second = one["Text"].as_string();
        }
    net_->replay(lines);
}

// ---- The player ----

bool Game::net_fighting() const {
    const Fight* net = engine_.is_open() ? engine_.net() : nullptr;
    return net && net->fighting();
}

void Game::step_net() {
    Fight* net = engine_.net();
    if (!net) return;
    engine_.net_live = !fast();
    engine_.net_played = true;
    if (!engine_.net_texture)
        engine_.net_texture = [this](const std::string& path, int how) {
            const AssetRef ref = engine_.net_file(path);
            if (!ref.valid()) return -1;
            ImageEffect effect;
            if (how == 1) effect.flags = 1, effect.v1 = 0; // its shape in black
            if (how == 2) return texture({ref.archive, ref.file, false, effect});
            return texture({"@force", "sprite|" + ref.file, false, effect});
        };
    if (!net->here() || screen_ || backlog_open_ || confirm_ || (own_ui_ && own_ui_->asking())) return;
    if ((net_half_ = !net_half_)) return; // thirty a second
    if (fast() && !net->fighting()) return;
    net->step();
    present();
}

void Game::pass_net() {
    engine_.net_live = engine_.net_played = false;
    if (Fight* net = engine_.net(); net && net->fighting()) net->win();
}

void Game::draw_net(DrawList& list) {
    if (const Fight* net = engine_.net(); net && net->here()) net->draw(list);
}

void Game::pause_net() {
    Fight* net = engine_.net();
    if (!net || !own_ui_) return;
    net->let_keys_go();
    own_ui_->ask("戦闘を放棄しますか？", [this] {
        if (Fight* n = engine_.net()) n->lose();
    });
}

bool Game::net_key(const std::string& name, bool down) {
    Fight* net = practice_ ? practice_ : engine_.is_open() ? engine_.net() : nullptr;
    if (!net || !net->fighting() || (own_ui_ && own_ui_->asking())) return false;
    if (name == "Escape" && !screen_ && !backlog_open_ && !confirm_) {
        if (down) pause_net();
        return true;
    }
    static constexpr std::pair<const char*, unsigned> Arrows[] = {{"Up", Fight::Up}, {"Down", Fight::Down_}, {"Left", Fight::Left}, {"Right", Fight::Right}};
    const std::pair<int, unsigned> buttons[] = {{Settings::KeyA, Fight::AttackA}, {Settings::KeyB, Fight::AttackB},
                                                {Settings::KeyC, Fight::AttackC}, {Settings::KeyD, Fight::DashKey}};
    unsigned key = 0;
    for (const auto& [arrow, bit] : Arrows)
        if (name == arrow) key = bit;
    for (const auto& [row, bit] : buttons)
        if (name == settings_.key(row)) key = bit;
    if (!key) return false;
    if (!down) net->key(key, false);
    if ((screen_ && !practice_) || backlog_open_ || confirm_) return false;
    if (down) net->key(key, true);
    return true;
}

} // namespace nexas
