#include "engine.h"
#include "image_ops.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace nexas {

static std::string lower_ascii(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

static fs::path u8(const std::string& s) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(s.begin(), s.end()));
#else
    return fs::u8path(s);
#endif
}

static std::string path_utf8(const fs::path& p) {
#if defined(__cpp_char8_t)
    auto s = p.u8string();
    return std::string(s.begin(), s.end());
#else
    return p.u8string();
#endif
}

static std::optional<std::string> read_text_file(const std::string& path) {
    std::ifstream in(u8(path), std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static bool write_text_file(const std::string& path, const std::string& text) {
    std::error_code ec;
    fs::create_directories(u8(path).parent_path(), ec);
    std::ofstream out(u8(path), std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << text;
    return static_cast<bool>(out);
}

static std::string now_iso() {
    std::time_t t = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &t);
#else
    localtime_r(&t, &local);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &local);
    return buf;
}

// Dictionary<int, …> keys are written as strings (System.Text.Json compatible).
static int key_int(const std::string& k) {
    try { return std::stoi(k); } catch (...) { return 0; }
}

Engine::Engine() {
    vm_ = std::make_unique<ScriptVm>([this](const std::string& name) { return load_program(name); }, scene_);
    vm_->random_seed = static_cast<uint32_t>(std::time(nullptr)); // as the exe (0x436705)
    vm_->event_entry = [this](int row) -> std::pair<std::string, int> {
        if (!event_table_ || row < 0 || row >= event_table_->count()) return {};
        return {event_table_->get_str(row, 4), event_table_->get_int(row, 5)};
    };
    vm_->se_length = [this](const std::string& name) {
        AudioRequest r;
        r.kind = AudioKind::Se;
        r.has_name = true;
        r.name = name;
        return sound_length(audio_file(r));
    };
}

// Ogg: the last page's granule position is the stream's length in samples; the Vorbis
// identification header (first packet) holds the rate.
int Engine::sound_length(const AssetRef& ref) const {
    if (!ref.valid()) return -1;
    auto data = read_file(ref.archive, ref.file);
    if (!data || data->size() < 64 || std::memcmp(data->data(), "OggS", 4) != 0) return -1;
    const auto& d = *data;
    size_t first = 27 + d[26]; // the packet after the segment table
    if (first + 16 > d.size() || d[first] != 1 || std::memcmp(&d[first + 1], "vorbis", 6) != 0) return -1;
    uint32_t rate = d[first + 12] | (d[first + 13] << 8) | (d[first + 14] << 16) | (static_cast<uint32_t>(d[first + 15]) << 24);
    for (size_t at = d.size() - 27; rate && at > 0; --at) {
        if (std::memcmp(&d[at], "OggS", 4) != 0) continue;
        int64_t granule = 0;
        for (int i = 7; i >= 0; --i) granule = granule << 8 | d[at + 6 + i];
        return granule > 0 ? static_cast<int>(granule * 1000 / rate) : -1;
    }
    return -1;
}

Engine::~Engine() { close(); }

// --- Files ---

bool Engine::open(const std::string& game_dir, const std::string& save_dir) {
    close();
    game_dir_ = game_dir;
    save_dir_ = save_dir;

    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(u8(game_dir), ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::string ext = lower_ascii(path_utf8(entry.path().extension()));
        if (ext != ".pac") continue;
        auto pac = PacArchive::open(path_utf8(entry.path()));
        if (!pac) {
            fprintf(stderr, "[engine] cannot open %s\n", path_utf8(entry.path().filename()).c_str());
            continue;
        }
        Archive arc;
        for (const auto& e : pac->entries()) arc.by_name.emplace(lower_ascii(sjis_to_utf8(e.name)), &e);
        arc.pac = std::move(pac);
        archives_[lower_ascii(path_utf8(entry.path().stem()))] = std::move(arc);
    }
    if (archives_.empty()) return false;

    std::vector<std::string> archive_names;
    for (const auto& [name, arc] : archives_) archive_names.push_back(name);
    profile_ = GameProfile::detect(game_dir, [this](const std::string& n) { return read_any(n); }, archive_names);
    vm_->weekday_base = profile_.weekday_base;
    vm_->leap_year = profile_.leap_year;

    visual_ = load_table("Visual.dat");
    stand_ = load_table("Stand.dat");
    stand_pos_ = load_table("StandPos.dat");
    bgm_ = load_table("Bgm.dat");
    buttons_ = load_table("Button.dat");
    event_table_ = load_table("Event.dat");
    cg_visuals_.clear();
    if (auto cg = load_table("CGMode.dat"))
        for (int r = 0; r < cg->count(); ++r)
            for (int c = 0; c < cg->columns() && !cg->is_string(c); ++c)
                if (cg->get_int(r, c) >= 0) cg_visuals_.insert(cg->get_int(r, c));
    load_global();
    return true;
}

void Engine::close() {
    if (!archives_.empty()) save_global();
    scene_.reset();
    scene_.history.clear();
    vm_->reset_state();
    programs_.clear();
    spms_.clear();
    sizes_.clear();
    rules_.clear();
    visual_.reset(); stand_.reset(); stand_pos_.reset(); bgm_.reset(); event_table_.reset(); buttons_.reset();
    archives_.clear();
    profile_ = GameProfile();
    bgm_row_ = -1;
    game_dir_.clear();
}

std::optional<std::vector<uint8_t>> Engine::read_file(const std::string& archive, const std::string& name) const {
    if (archive == "@movie") return movie_sound_ ? std::optional<std::vector<uint8_t>>(*movie_sound_) : std::nullopt;
    auto arc = archives_.find(lower_ascii(archive));
    if (arc == archives_.end()) return std::nullopt;
    auto e = arc->second.by_name.find(lower_ascii(name));
    if (e == arc->second.by_name.end()) return std::nullopt;
    return arc->second.pac->read_entry(*e->second);
}

std::optional<std::vector<uint8_t>> Engine::read_any(const std::string& name) const {
    std::string key = lower_ascii(name);
    for (const auto& [arc_name, arc] : archives_) {
        auto e = arc.by_name.find(key);
        if (e != arc.by_name.end()) return arc.pac->read_entry(*e->second);
    }
    for (const auto& [arc_name, arc] : archives_)
        for (const auto& [entry, e] : arc.by_name)
            if (entry.size() > key.size() && entry.compare(entry.size() - key.size(), key.size(), key) == 0 &&
                (entry[entry.size() - key.size() - 1] == '/' || entry[entry.size() - key.size() - 1] == '\\'))
                return arc.pac->read_entry(*e);
    return std::nullopt;
}

AssetRef Engine::find(const std::string& name, std::initializer_list<const char*> archives) const {
    if (name.empty()) return {};
    std::string key = lower_ascii(name);
    for (const char* a : archives) {
        auto arc = archives_.find(lower_ascii(a));
        if (arc != archives_.end() && arc->second.by_name.count(key)) return {a, name};
    }
    return {};
}

std::unique_ptr<DatTable> Engine::load_table(const std::string& name) const {
    auto data = read_file("Config", name);
    return data ? DatTable::parse(data->data(), data->size()) : nullptr;
}

const ScriptProgram* Engine::load_program(const std::string& name) {
    std::string key = lower_ascii(name);
    auto it = programs_.find(key);
    if (it != programs_.end()) return it->second.get();
    std::unique_ptr<ScriptProgram> program;
    if (auto data = read_file("Script", name)) program = ScriptProgram::load(name, data->data(), data->size());
    return (programs_[key] = std::move(program)).get();
}

const SpmFile* Engine::load_spm(const std::string& name) {
    std::string key = lower_ascii(name);
    auto it = spms_.find(key);
    if (it != spms_.end()) return it->second.get();
    std::unique_ptr<SpmFile> spm;
    auto data = read_file("System", name);
    if (!data) data = read_file("Stand", name);
    if (data) spm = SpmFile::parse(data->data(), data->size());
    return (spms_[key] = std::move(spm)).get();
}

const SpmAnimation* Engine::spm_animation(const std::string& file, int id) {
    const SpmFile* spm = load_spm(file);
    if (!spm || id < 0 || id >= static_cast<int>(spm->animations.size())) return nullptr;
    return &spm->animations[id];
}

bool Engine::size_of(const AssetRef& ref, int& width, int& height) {
    std::string key = lower_ascii(ref.archive + "/" + ref.file);
    auto it = sizes_.find(key);
    if (it == sizes_.end()) {
        std::pair<int, int> size{-1, -1};
        if (auto data = read_file(ref.archive, ref.file)) {
            int w = 0, h = 0;
            if (image_size(data->data(), data->size(), w, h)) size = {w, h};
        }
        it = sizes_.emplace(key, size).first;
    }
    width = it->second.first;
    height = it->second.second;
    return width >= 0;
}

// --- Script ---

bool Engine::start(const std::string& file, int function) {
    stop_all_audio_ = true;
    bgm_row_ = -1;
    scene_.reset();
    vm_->reset_state();
    return vm_->start(file, function);
}

VmWait Engine::run() {
    VmWait wait = vm_->run();
    // 0x000: another settings table, read only when it is not the one in use (exe lstrcmpiA)
    if (!scene_.system_table.empty()) {
        std::string want = lower_ascii(scene_.system_table);
        scene_.system_table.clear();
        if (want != lower_ascii(profile_.system_table))
            if (auto table = load_table(want)) {
                profile_.read_system(*table);
                profile_.system_table = want;
            }
    }
    return wait;
}

void Engine::resume() { vm_->resume(); }

void Engine::resume(int value) {
    scene_.choices.clear();
    vm_->resume(value);
}

// --- JSON helpers ---

Json Engine::effect_to_json(const ImageEffect& e) {
    Json j = Json::object();
    j["Flags"] = e.flags;
    j["V1"] = e.v1;
    j["V2"] = e.v2;
    j["V3"] = e.v3;
    return j;
}

// 0x05c / 0x134 keep a sprite's wave in its record (layers 0x57f148 + 0x1c4 × layer, +0x134 …;
// stands 0x6286a8 + 0xe4 × slot, +0xa0 …), which a load puts back into the sprite's counters at
// their values (0x4551e0): the wave goes on, its phases from 0.
static Json wave_to_json(const SpriteWave& w) {
    Json j = Json::array();
    for (int v : {w.a_amp, w.a_freq, w.a_speed, w.b_amp, w.b_freq, w.b_speed}) j.push_back(v);
    return j;
}

static SpriteWave wave_from_json(const Json& j) {
    SpriteWave w;
    int* f[] = {&w.a_amp, &w.a_freq, &w.a_speed, &w.b_amp, &w.b_freq, &w.b_speed};
    for (int i = 0; i < 6; ++i) *f[i] = j[i].as_int();
    w.a_serial = w.b_serial = 1;
    return w;
}

Json Engine::pulse_to_json(const Pulse& p) {
    Json j = Json::object();
    j["From"] = p.from;
    j["To"] = p.to;
    j["PeriodMs"] = p.period_ms;
    j["Serial"] = p.serial;
    return j;
}

Pulse Engine::pulse_from_json(const Json& j) {
    return Pulse{j["From"].as_double(1), j["To"].as_double(1), j["PeriodMs"].as_int(), j["Serial"].as_int()};
}

ImageEffect Engine::effect_from_json(const Json& j) {
    return ImageEffect{j["Flags"].as_int(), j["V1"].as_int(100), j["V2"].as_int(100), j["V3"].as_int(100)};
}

Json Engine::layer_to_json(const ImageLayer& l) {
    Json j = Json::object();
    j["File"] = l.file;
    j["X"] = l.x;
    j["Y"] = l.y;
    j["Frame"] = l.frame;
    j["PutX"] = l.put_x;
    j["PutY"] = l.put_y;
    j["Flags"] = l.flags;
    j["Opacity"] = l.opacity;
    j["FadeMs"] = l.fade_ms;
    j["FadeEasing"] = l.fade_easing;
    j["Blit"] = l.blit;
    j["MoveMs"] = l.move_ms;
    j["Easing"] = l.easing;
    j["ScaleX"] = l.scale_x;
    j["ScaleY"] = l.scale_y;
    j["ScaleMs"] = l.scale_ms;
    j["Angle"] = l.angle;
    j["CenterX"] = l.center_x;
    j["CenterY"] = l.center_y;
    j["RotateMs"] = l.rotate_ms;
    j["Effect"] = effect_to_json(l.effect);
    j["Pulse"] = pulse_to_json(l.pulse);
    j["Wave"] = wave_to_json(l.wave);
    j["Value081A"] = l.value081_a;
    j["Value081B"] = l.value081_b;
    return j;
}

ImageLayer Engine::layer_from_json(const Json& j) {
    ImageLayer l;
    l.file = j["File"].as_string();
    l.x = j["X"].as_int();
    l.y = j["Y"].as_int();
    l.frame = j["Frame"].as_int();
    l.put_x = j.has("PutX") ? j["PutX"].as_int() : l.x;
    l.put_y = j.has("PutY") ? j["PutY"].as_int() : l.y;
    l.flags = j["Flags"].as_int();
    l.opacity = j["Opacity"].as_double(1);
    l.fade_ms = j["FadeMs"].as_int();
    l.fade_easing = j["FadeEasing"].as_int();
    l.blit = j["Blit"].as_int(0x80);
    l.move_ms = j["MoveMs"].as_int();
    l.easing = j["Easing"].as_int();
    l.scale_x = j["ScaleX"].as_double(1);
    l.scale_y = j["ScaleY"].as_double(1);
    l.scale_ms = j["ScaleMs"].as_int();
    l.angle = j["Angle"].as_double();
    l.center_x = j["CenterX"].as_int(-999999);
    l.center_y = j["CenterY"].as_int(-999999);
    l.rotate_ms = j["RotateMs"].as_int();
    l.value081_a = j["Value081A"].as_int();
    l.value081_b = j["Value081B"].as_int();
    if (j.has("Effect")) l.effect = effect_from_json(j["Effect"]);
    if (j.has("Pulse")) l.pulse = pulse_from_json(j["Pulse"]);
    else l.effect = ImageEffect{0, 0, 0, 0};
    if (j.has("Wave")) l.wave = wave_from_json(j["Wave"]);
    return l;
}

static Json asset_json(const AssetRef& ref) {
    if (!ref.valid()) return Json();
    Json j = Json::object();
    j["Archive"] = ref.archive;
    j["File"] = ref.file;
    return j;
}

static Json message_json(const MessageText& m) {
    Json j = Json::object();
    j["Text"] = utf32_to_utf8(m.text);
    j["Source"] = m.source;
    Json pause = Json::array();
    for (int p : m.pause) pause.push_back(p);
    j["Pause"] = pause;
    if (!m.sizes.empty()) {
        Json sizes = Json::array();
        for (const auto& s : m.sizes) {
            Json pair = Json::array();
            pair.push_back(s.width);
            pair.push_back(s.height);
            sizes.push_back(pair);
        }
        j["Sizes"] = sizes;
    } else {
        j["Sizes"] = Json();
    }
    j["Voice"] = m.voice;
    j["Face"] = m.face;
    j["End"] = static_cast<int>(m.end);
    j["ShownBefore"] = m.shown_before;
    return j;
}

// --- Asset resolution ---

// Stand sprites, back to front. Stand.dat row = [char, name, face png, spm, frame]: the sprite
// is that frame of the .spm (base body + expression patches), with its origin (the feet) at
// StandPos.dat[slot].
std::vector<std::pair<int, ImageLayer>> Engine::stands() {
    std::vector<std::pair<int, ImageLayer>> result;
    if (!stand_) return result;
    for (const auto& [slot_key, s] : scene_.stands) {
        if (s.row < 0 || s.row >= stand_->count()) continue;
        int x = stand_pos_ ? stand_pos_->get_int(s.slot, 0) : ScreenWidth / 2;
        int y = stand_pos_ ? stand_pos_->get_int(s.slot, 1) : ScreenHeight;
        ImageLayer layer;
        auto off = scene_.stand_offsets.find(s.slot);
        if (off != scene_.stand_offsets.end()) {
            x += off->second.x;
            y += off->second.y;
            layer.move_ms = off->second.move_ms;
            layer.easing = off->second.easing;
        }
        const std::string& spm = stand_->get_str(s.row, 3);
        if (!spm.empty() && load_spm(spm)) {
            layer.file = spm;
            layer.frame = stand_->get_int(s.row, 4);
        } else {
            layer.file = stand_->get_str(s.row, 1) + ".png";
        }
        layer.x = x;
        layer.y = y;
        layer.opacity = s.opacity;
        layer.fade_ms = s.fade_ms;
        layer.effect = s.effect;
        layer.pulse = s.pulse;
        layer.depth = s.depth;
        layer.blit = s.blit;
        layer.wave = s.wave;
        result.emplace_back(s.slot, layer);
    }
    return result;
}

// What to draw for an image or SPM layer, relative to the layer position: source rectangles of
// files placed at destination rectangles. Each piece carries the layer's effect, which the UI
// applies to the whole bitmap (apply_effect); flips also mirror the rectangles here.
std::vector<Engine::Piece> Engine::pieces(const ImageLayer& layer) {
    std::vector<Piece> pieces;
    ImageEffect effect = layer.effect;
    effect.flags &= ~ImageEffect::InheritFlag;
    if (!layer.is_spm()) {
        AssetRef ref = find(layer.file, {"System", "Visual", "Stand"});
        int w, h;
        if (ref.valid() && size_of(ref, w, h)) pieces.push_back({ref, 0, 0, w, h, 0, 0, double(w), double(h), effect});
    } else if (const SpmFile* spm = load_spm(layer.file); spm && !spm->frames.empty()) {
        const SpmFrame& frame = spm->frames[std::clamp(layer.frame, 0, static_cast<int>(spm->frames.size()) - 1)];
        for (const auto& part : frame.parts) {
            if (part.image < 0 || part.image >= static_cast<int>(spm->images.size())) continue;
            AssetRef ref = find(spm->images[part.image], {"System", "Stand"});
            if (!ref.valid()) continue;
            int sw = part.src_right - part.src_left, sh = part.src_bottom - part.src_top;
            if (sw <= 0 || sh <= 0) continue;
            pieces.push_back({ref, part.src_left, part.src_top, sw, sh, double(part.dest_left), double(part.dest_top),
                              double(part.dest_right - part.dest_left), double(part.dest_bottom - part.dest_top), effect});
        }
    }

    if (!pieces.empty() && (effect.flip_x() || effect.flip_y())) {
        // The exe draws the composed sprite as one quad with swapped texture coordinates, so a flip
        // mirrors the whole sprite inside its bounds; each piece samples the mirrored bitmap.
        double left = pieces[0].dx, right = left + pieces[0].dw, top = pieces[0].dy, bottom = top + pieces[0].dh;
        for (const auto& p : pieces) {
            left = std::min(left, p.dx); right = std::max(right, p.dx + p.dw);
            top = std::min(top, p.dy); bottom = std::max(bottom, p.dy + p.dh);
        }
        for (auto& p : pieces) {
            int w, h;
            if (!size_of(p.ref, w, h)) continue;
            if (effect.flip_x()) { p.sx = w - (p.sx + p.sw); p.dx = left + right - (p.dx + p.dw); }
            if (effect.flip_y()) { p.sy = h - (p.sy + p.sh); p.dy = top + bottom - (p.dy + p.dh); }
        }
    }
    return pieces;
}

Json Engine::layer_pieces(const ImageLayer& layer) {
    Json out = Json::array();
    for (const auto& p : pieces(layer)) {
        Json j = Json::object();
        j["Archive"] = p.ref.archive;
        j["File"] = p.ref.file;
        Json src = Json::array();
        src.push_back(p.sx); src.push_back(p.sy); src.push_back(p.sw); src.push_back(p.sh);
        Json dest = Json::array();
        dest.push_back(p.dx); dest.push_back(p.dy); dest.push_back(p.dw); dest.push_back(p.dh);
        j["Src"] = src;
        j["Dest"] = dest;
        j["Effect"] = effect_to_json(p.effect);
        out.push_back(j);
    }
    return out;
}

// Visual.dat row: [8 params, base file, diff patch file, patch x, patch y]. The patch is a
// 24-bit BMP with black as the transparent colour; a flipped background mirrors its position.
Engine::BackgroundDraw Engine::background(int row, const ImageEffect& in_effect) {
    BackgroundDraw bg;
    if (!visual_ || row < 0 || row >= visual_->count()) return bg;
    bg.effect = in_effect;
    bg.effect.flags &= ~ImageEffect::InheritFlag;
    bg.image = find(visual_->get_str(row, 8), {"Visual", "System"});
    bg.patch = find(visual_->get_str(row, 9), {"Visual", "System"});
    if (bg.patch.valid()) {
        bg.patch_x = visual_->get_int(row, 10);
        bg.patch_y = visual_->get_int(row, 11);
        int w, h;
        if ((bg.effect.flip_x() || bg.effect.flip_y()) && size_of(bg.patch, w, h)) {
            if (bg.effect.flip_x()) bg.patch_x = ScreenWidth - bg.patch_x - w;
            if (bg.effect.flip_y()) bg.patch_y = ScreenHeight - bg.patch_y - h;
        }
    }
    return bg;
}

Json Engine::background_json(int row, const ImageEffect& in_effect) {
    BackgroundDraw bg = background(row, in_effect);
    if (!bg.image.valid() && !bg.patch.valid()) return Json();
    Json j = Json::object();
    j["Row"] = row;
    j["Effect"] = effect_to_json(bg.effect);
    j["Image"] = asset_json(bg.image);
    if (bg.patch.valid()) {
        Json p = asset_json(bg.patch);
        p["X"] = bg.patch_x;
        p["Y"] = bg.patch_y;
        j["Patch"] = p;
    }
    return j;
}

AssetRef Engine::face() {
    AssetRef face;
    if (!scene_.face_file.empty()) face = find(scene_.face_file, {"Face"});
    if (!face.valid() && stand_ && scene_.face_row >= 0 && scene_.face_row < stand_->count())
        face = find(stand_->get_str(scene_.face_row, 2), {"Face"});
    return face;
}

Json Engine::frame(bool skipping, bool bgm_playing) {
    Json j = Json::object();
    j["Ended"] = vm_->is_ended();
    j["Program"] = vm_->program() ? vm_->program()->name : "";
    j["Background"] = background_json(scene_.background_row, scene_.background_effect);
    j["BackgroundRow"] = scene_.background_row;

    Json stands_json = Json::array();
    for (const auto& [slot, layer] : stands()) {
        Json s = Json::object();
        s["Slot"] = slot;
        s["Layer"] = layer_to_json(layer);
        stands_json.push_back(s);
    }
    j["Stands"] = stands_json;
    Json images = Json::array();
    for (const auto& [id, layer] : scene_.images) {
        Json s = Json::object();
        s["Id"] = id;
        s["Layer"] = layer_to_json(layer);
        images.push_back(s);
    }
    j["Images"] = images;

    j["WindowVisible"] = scene_.window_visible;
    j["Speaker"] = scene_.speaker;
    j["Message"] = message_json(scene_.message);
    j["MessageWasRead"] = scene_.message_was_read;
    j["MessageSerial"] = scene_.message_serial;
    AssetRef face;
    if (!scene_.face_file.empty()) face = find(scene_.face_file, {"Face"});
    if (!face.valid() && stand_ && scene_.face_row >= 0 && scene_.face_row < stand_->count())
        face = find(stand_->get_str(scene_.face_row, 2), {"Face"});
    j["Face"] = asset_json(face);

    Json choices = Json::array();
    for (const auto& c : scene_.choices) {
        Json cj = Json::object();
        cj["Value"] = c.value;
        cj["Text"] = c.text;
        choices.push_back(cj);
    }
    j["Choices"] = choices;
    Json buttons = Json::array();
    for (int b : scene_.buttons) buttons.push_back(b);
    j["Buttons"] = buttons;
    j["HistoryCount"] = static_cast<int>(scene_.history.size());
    j["CurtainClosed"] = scene_.curtain_closed;
    j["CurtainColor"] = static_cast<int>(scene_.curtain_color);

    // One-shot events: handed over once.
    j["TransitionMs"] = scene_.transition_ms;
    j["TransitionRule"] = scene_.transition_rule;
    j["TransitionKind"] = scene_.transition_kind;
    j["TransitionDir"] = scene_.transition_dir;
    scene_.transition_ms = 0;
    scene_.transition_rule = 0;
    scene_.transition_kind = scene_.transition_dir = scene_.transition_easing = 0;
    scene_.transition_closes = false;
    j["StandHideMs"] = scene_.stand_hide_ms;
    scene_.stand_hide_ms = 0;
    if (scene_.screen_shake) {
        Json s = Json::object();
        s["Ms"] = scene_.screen_shake->ms;
        s["AmpX"] = scene_.screen_shake->amp_x;
        s["AmpY"] = scene_.screen_shake->amp_y;
        s["PeriodMs"] = scene_.screen_shake->period_ms;
        j["ScreenShake"] = s;
        scene_.screen_shake.reset();
    } else {
        j["ScreenShake"] = Json();
    }
    Json rotations = Json::array();
    for (const auto& [slot, r] : scene_.stand_rotations) {
        Json rj = Json::object();
        rj["Slot"] = slot;
        rj["Angle"] = r.first;
        rj["Ms"] = r.second;
        rotations.push_back(rj);
    }
    j["StandRotations"] = rotations;
    Json shakes = Json::array();
    for (const auto& s : scene_.stand_shakes) {
        Json sj = Json::object();
        sj["Slot"] = s.slot;
        sj["Ms"] = s.ms;
        sj["AmpX"] = s.amp_x;
        sj["AmpY"] = s.amp_y;
        sj["PeriodMs"] = s.period_ms;
        shakes.push_back(sj);
    }
    j["StandShakes"] = shakes;
    scene_.stand_shakes.clear();
    j["Audio"] = process_audio(skipping, bgm_playing);
    return j;
}

Json Engine::history() const {
    Json out = Json::array();
    for (const auto& h : scene_.history) {
        Json j = Json::object();
        j["Speaker"] = h.speaker;
        j["Text"] = h.text;
        j["Voice"] = h.voice;
        out.push_back(j);
    }
    return out;
}

int Engine::hit_button(double x, double y) {
    for (auto it = scene_.buttons.rbegin(); it != scene_.buttons.rend(); ++it) {
        auto layer = scene_.images.find(*it);
        if (layer == scene_.images.end()) continue;
        Json pieces = layer_pieces(layer->second);
        for (const auto& p : pieces.items()) {
            const Json& d = p["Dest"];
            double left = layer->second.x + d[0].as_double(), top = layer->second.y + d[1].as_double();
            if (x >= left && x < left + d[2].as_double() && y >= top && y < top + d[3].as_double()) return *it;
        }
    }
    return -1;
}

const std::vector<uint8_t>& Engine::rule_mask(int rule) {
    static const std::vector<uint8_t> none;
    if (rule <= 0) return none;
    auto it = rules_.find(rule);
    if (it != rules_.end()) return it->second;
    char name[32];
    snprintf(name, sizeof(name), "Rule%02d.fil", rule);
    std::vector<uint8_t> mask;
    // RuleNN.fil: u32 width, u32 height, one threshold byte per pixel (800x600).
    if (auto data = read_file("System", name)) {
        const size_t n = static_cast<size_t>(ScreenWidth) * ScreenHeight;
        auto u32 = [&](size_t o) { return (*data)[o] | ((*data)[o + 1] << 8) | ((*data)[o + 2] << 16) | ((*data)[o + 3] << 24); };
        if (data->size() >= 8 + n && u32(0) == ScreenWidth && u32(4) == ScreenHeight)
            mask.assign(data->begin() + 8, data->begin() + 8 + n);
    }
    return rules_[rule] = mask;
}

const std::vector<uint8_t>& Engine::curtain_tile() {
    if (curtain_tile_) return *curtain_tile_;
    std::vector<uint8_t> tile;
    // A 24-bit 20x20 BMP (bottom-up unless the height is negative).
    if (auto data = read_file("System", "CurtainFade.bmp")) {
        const auto& d = *data;
        auto u32 = [&](size_t o) { return d[o] | (d[o + 1] << 8) | (d[o + 2] << 16) | (static_cast<uint32_t>(d[o + 3]) << 24); };
        if (d.size() >= 54 && d[0] == 'B' && d[1] == 'M' && (d[28] | (d[29] << 8)) == 24) {
            int w = static_cast<int32_t>(u32(18)), h = static_cast<int32_t>(u32(22));
            uint32_t off = u32(10);
            int rows = h < 0 ? -h : h;
            size_t stride = (static_cast<size_t>(w) * 3 + 3) & ~static_cast<size_t>(3);
            if (w == 20 && rows == 20 && off + stride * rows <= d.size()) {
                tile.resize(20 * 20 * 3);
                for (int y = 0; y < 20; ++y) {
                    size_t row = off + stride * (h < 0 ? y : rows - 1 - y);
                    std::copy(d.begin() + row, d.begin() + row + 60, tile.begin() + y * 60);
                }
            }
        }
    }
    curtain_tile_ = std::move(tile);
    return *curtain_tile_;
}

// --- Extras (CG / music / replay / event modes) ---

// CGMode.dat: each row lists Visual.dat rows (variants) until -1; unlocked once any was shown.
Json Engine::cg_entries() {
    Json out = Json::array();
    auto table = load_table("CGMode.dat");
    if (!table) return out;
    for (int r = 0; r < table->count(); ++r) {
        Json rows = Json::array();
        Json seen = Json::array();
        for (int c = 0; c < table->columns(); ++c) {
            int v = table->get_int(r, c);
            if (v < 0) break;
            rows.push_back(v);
            if (vm_->global().seen_visuals.count(v)) seen.push_back(v);
        }
        if (rows.size() == 0) continue;
        Json e = Json::object();
        e["Visuals"] = rows;
        e["Seen"] = seen;
        out.push_back(e);
    }
    return out;
}

// MusicMode.dat rows → Bgm.dat rows, titled from Bgm.dat column 1.
Json Engine::music_entries() {
    Json out = Json::array();
    auto table = load_table("MusicMode.dat");
    if (!table || !bgm_) return out;
    for (int r = 0; r < table->count(); ++r) {
        int row = table->get_int(r, 0);
        if (row < 0 || row >= bgm_->count()) continue;
        Json e = Json::object();
        e["Title"] = bgm_->get_str(row, 1);
        e["BgmRow"] = row;
        out.push_back(e);
    }
    return out;
}

// Event lists: EventMode.dat (all story events) or Scene.dat (回想 scenes), each row pointing at
// an Event.dat row [type, title, label, ?, file, function, …].
Json Engine::event_entries(bool replay) {
    Json out = Json::array();
    auto table = load_table(replay ? "Scene.dat" : "EventMode.dat");
    if (!table || !event_table_) return out;
    for (int r = 0; r < table->count(); ++r) {
        int e = table->get_int(r, 0);
        if (e < 0 || e >= event_table_->count() || event_table_->get_str(e, 4).empty()) continue;
        Json j = Json::object();
        j["Title"] = event_table_->get_str(e, 2) + "  " + event_table_->get_str(e, 1);
        j["File"] = event_table_->get_str(e, 4);
        j["Function"] = event_table_->get_int(e, 5);
        out.push_back(j);
    }
    return out;
}

Json Engine::events() const {
    Json out = Json::array();
    if (!event_table_) return out;
    for (int r = 0; r < event_table_->count(); ++r) {
        if (event_table_->get_str(r, 4).empty()) continue;
        Json j = Json::object();
        j["Title"] = event_table_->get_str(r, 2) + " - " + event_table_->get_str(r, 1);
        j["File"] = event_table_->get_str(r, 4);
        j["Function"] = event_table_->get_int(r, 5);
        out.push_back(j);
    }
    return out;
}

Json Engine::script_names() const {
    Json out = Json::array();
    auto arc = archives_.find("script");
    if (arc == archives_.end()) return out;
    for (const auto& e : arc->second.pac->entries()) {
        std::string name = sjis_to_utf8(e.name);
        if (lower_ascii(name).size() > 4 && lower_ascii(name).substr(name.size() - 4) == ".bin") out.push_back(name);
    }
    return out;
}

// True once any message line of that event's function was read. Lines are recorded as
// "file:statement" (op 29), so collect the statement numbers inside the function.
bool Engine::event_seen(const std::string& file, int function) {
    const ScriptProgram* program = load_program(file);
    if (!program) return false;
    auto it = program->functions.find(function);
    if (it == program->functions.end()) return false;
    int start = it->second;
    int end = static_cast<int>(program->ops.size());
    for (int s : program->function_starts)
        if (s > start) { end = s; break; }
    const auto& read = vm_->global().read_lines;
    for (int i = start; i < end; ++i)
        if (program->ops[i] == op::Line && read.count(file + ":" + std::to_string(static_cast<int>(program->operands[i]))))
            return true;
    return false;
}

static std::string choice_key(const ScriptVm& vm) {
    return (vm.program() ? vm.program()->name : std::string()) + ":" + std::to_string(vm.last_line());
}

bool Engine::choice_chosen(int slot) {
    if (slot < 0 || slot >= 16) return false;
    const auto& chosen = vm_->global().chosen;
    auto it = chosen.find(choice_key(*vm_));
    return it != chosen.end() && (it->second >> slot & 1);
}

void Engine::record_choice(int slot) {
    if (slot >= 0 && slot < 16) vm_->global().chosen[choice_key(*vm_)] |= 1 << slot;
}

// Button.dat row: centre (X, Y), slider track width (-1 = not a slider), its frames and help
// text. Config controls use Interface.spm frame = Button.dat frame + 16.
Json Engine::button(int row) {
    if (!buttons_ || row < 0 || row >= buttons_->count()) return Json();
    // Columns 3-5 are Interface.spm animation ids (the exe looks them up with 0x41afb0); the UI
    // gets the frame each one shows (all of マジこい！'s button animations have one step).
    auto frame = [&](int col) {
        const SpmAnimation* a = spm_animation("Interface.spm", buttons_->get_int(row, col));
        return a ? a->frame_at(0, false) : -1;
    };
    Json j = Json::object();
    j["X"] = buttons_->get_int(row, 0);
    j["Y"] = buttons_->get_int(row, 1);
    j["Width"] = buttons_->get_int(row, 2);
    j["On"] = frame(3);
    j["Off"] = frame(4);
    j["Extra"] = frame(5);
    j["Help"] = buttons_->get_str(row, 6);
    return j;
}

Json Engine::visual_images(int row) { return background_json(row, ImageEffect{}); }

// Thumbnail.pac holds T_<Visual file> for every background/CG.
// "T_" + the picture's name, as a .bmp (0x424a30): column 9 (the second picture) when it is set,
// else column 8 (the CG thumbnail loader 0x487a00 checks the second name's length, record +0x50).
Json Engine::visual_thumbnail(int row) const {
    if (!visual_ || row < 0 || row >= visual_->count()) return Json();
    std::string name = visual_->get_str(row, 9).empty() ? visual_->get_str(row, 8) : visual_->get_str(row, 9);
    if (auto dot = name.rfind('.'); dot != std::string::npos) name = name.substr(0, dot);
    return asset_json(find("T_" + name + ".bmp", {"Thumbnail"}));
}

std::vector<std::vector<int>> Engine::int_table(const std::string& name) const {
    std::vector<std::vector<int>> out;
    auto table = load_table(name);
    if (!table) return out;
    for (int r = 0; r < table->count(); ++r) {
        std::vector<int> row;
        for (int c = 0; c < table->columns(); ++c) row.push_back(table->is_string(c) ? 0 : table->get_int(r, c));
        out.push_back(std::move(row));
    }
    return out;
}

int Engine::global_list(int list, int index) {
    const auto& lists = vm_->global().lists;
    auto l = lists.find(list);
    if (l == lists.end()) return 0;
    auto v = l->second.find(index);
    return v == l->second.end() ? 0 : v->second;
}

int Engine::event_character(int event_row) const {
    if (!event_table_ || event_row < 0 || event_row >= event_table_->count() || event_table_->columns() <= 7) return -1;
    return event_table_->get_int(event_row, 7);
}

Json Engine::event_info(int event_row) const {
    const DatTable* t = event_table_.get();
    if (!t || event_row < 0 || event_row >= t->count()) return Json();
    auto str = [&](int c) { return c < t->columns() && t->is_string(c) ? t->get_str(event_row, c) : std::string(); };
    auto num = [&](int c) { return c < t->columns() && !t->is_string(c) ? t->get_int(event_row, c) : -1; };
    Json j = Json::object();
    j["Name"] = str(1);
    j["Text"] = str(2);
    j["Text2"] = str(3);
    // The type line (0x45c683-0x45c869): the EventType.dat row of column 0 ([0x64b69c], 0x28-byte
    // rows: name, R, G, B), then when column 7 is set "（", the Char.dat names ([0x64b534]) of
    // columns 7-14 that are set, "，" before each but the first column, and "）".
    std::string type;
    int rgb = 0xffffff;
    auto types = load_table("EventType.dat");
    int kind = num(0);
    if (types && kind >= 0 && kind < types->count()) {
        type = types->get_str(kind, 0);
        auto byte = [&](int c) { return c < types->columns() ? types->get_int(kind, c) & 0xff : 0; };
        rgb = byte(1) << 16 | byte(2) << 8 | byte(3);
    }
    if (num(7) >= 0) {
        auto chars = load_table("Char.dat");
        type += "（";
        for (int k = 0; k < 8; ++k) {
            int c = num(7 + k);
            if (c < 0) continue;
            if (k > 0) type += "，";
            if (chars && c < chars->count()) type += chars->get_str(c, 0);
        }
        type += "）";
    }
    j["Type"] = type;
    j["TypeColour"] = rgb;
    return j;
}

// --- Audio ---

static const char* kVoiceArchives[] = {"Update", "Update2", "Update3", "Update4", "Update5",
                                       "Voice", "Voice2", "Voice3", "Voice4"};

AssetRef Engine::audio_file(const AudioRequest& request) const {
    switch (request.kind) {
    case AudioKind::Bgm:
        if (!bgm_ || request.channel < 0 || request.channel >= bgm_->count()) return {};
        return find(bgm_->get_str(request.channel, 0) + ".ogg", {"Bgm"});
    case AudioKind::Se:
        return request.has_name ? find(request.name + ".ogg", {"Se"}) : AssetRef{};
    case AudioKind::Voice:
        if (!request.has_name || request.name.empty()) return {};
        for (const char* a : kVoiceArchives)
            if (AssetRef ref = find(request.name + ".ogg", {a}); ref.valid()) return ref;
        return {};
    case AudioKind::SystemVoice: // .ogg, else .wav (exe 0x4095d0 formats both)
        if (AssetRef ref = find(request.name + ".ogg", {"System"}); ref.valid()) return ref;
        return find(request.name + ".wav", {"System"});
    case AudioKind::BgmVolume:
        return {};
    }
    return {};
}

Json Engine::voice_file(const std::string& voice) const {
    AudioRequest r;
    r.kind = AudioKind::Voice;
    r.has_name = true;
    r.name = voice;
    return asset_json(audio_file(r));
}

void Engine::play_bgm(int row) {
    scene_.pending_audio.push_back({AudioKind::Bgm, row, true, "", 100, false, 0});
}

float Engine::set_volumes(float bgm, float se, float voice) {
    bgm_volume_ = bgm;
    se_volume_ = se;
    voice_volume_ = voice;
    return bgm_request_volume_ * bgm_volume_;
}

// Turns the scene's queued audio requests into mixer commands. While skipping, voices and
// one-shot sound effects are dropped; BGM changes still apply.
Json Engine::process_audio(bool skipping, bool bgm_playing) {
    Json out = Json::array();
    auto stop = [&](const std::string& channel, int fade) {
        Json j = Json::object();
        j["Op"] = "stop";
        j["Channel"] = channel;
        j["FadeMs"] = fade;
        out.push_back(j);
    };
    auto play = [&](const std::string& channel, const AssetRef& ref, double volume, bool loop, int fade) {
        Json j = asset_json(ref);
        j["Op"] = "play";
        j["Channel"] = channel;
        j["Volume"] = volume;
        j["Loop"] = loop;
        j["FadeMs"] = fade;
        out.push_back(j);
    };
    if (stop_all_audio_) {
        Json j = Json::object();
        j["Op"] = "stopall";
        out.push_back(j);
        stop_all_audio_ = false;
        bgm_playing = false;
    }

    for (const auto& request : scene_.pending_audio) {
        double volume = std::clamp(request.volume, 0, 100) / 100.0;
        switch (request.kind) {
        case AudioKind::Bgm:
            if (!request.has_name) {
                stop("bgm", request.fade_ms);
                bgm_row_ = -1;
                bgm_playing = false;
            } else if (request.channel != bgm_row_ || !bgm_playing) {
                bgm_row_ = request.channel;
                bgm_request_volume_ = static_cast<float>(volume);
                AssetRef ref = audio_file(request);
                if (ref.valid()) {
                    play("bgm", ref, volume * bgm_volume_, true, request.fade_ms);
                    bgm_playing = true;
                }
            }
            break;
        case AudioKind::Se: {
            if (!request.has_name) {
                if (request.channel >= 0) {
                    stop("se" + std::to_string(request.channel), request.fade_ms);
                } else { // -1: every channel (exe 0x44ac80 / 0x44ad80)
                    for (const auto& name : se_channels_) stop(name, request.fade_ms);
                    se_channels_.clear();
                }
                break;
            }
            if (skipping && !request.loop) break;
            std::string channel = request.channel >= 0 ? "se" + std::to_string(request.channel)
                                                       : "se-auto" + std::to_string(auto_se_channel_++ % 8);
            AssetRef ref = audio_file(request);
            if (ref.valid()) {
                play(channel, ref, volume * se_volume_, request.loop, 0);
                se_channels_.insert(channel);
            }
            break;
        }
        case AudioKind::SystemVoice: { // one channel (exe object 0x640910), not while skipping
            if (skipping) break;
            AssetRef ref = audio_file(request);
            // Its volume is [0x632974] / 32 (0x4097e3): 32 from the start (0x408111), and no
            // config row sets it (row 157 has no control), so only master scales it.
            if (ref.valid()) play("sysvoice", ref, 1.0f, false, 0);
            else fprintf(stderr, "[audio] %s not found\n", request.name.c_str());
            break;
        }
        case AudioKind::BgmVolume: {
            bgm_request_volume_ = static_cast<float>(volume);
            Json j = Json::object();
            j["Op"] = "setvolume";
            j["Channel"] = "bgm";
            j["Volume"] = volume * bgm_volume_;
            j["FadeMs"] = request.fade_ms;
            out.push_back(j);
            break;
        }
        case AudioKind::Voice: {
            if (skipping) break;
            AssetRef ref = audio_file(request);
            if (ref.valid()) play("voice", ref, voice_volume_, false, 0);
            else fprintf(stderr, "[audio] voice %s.ogg not found\n", request.name.c_str());
            break;
        }
        }
    }
    scene_.pending_audio.clear();
    return out;
}

// --- Saves ---

std::string Engine::slot_path(int slot) const {
    char name[32];
    if (slot == 0) snprintf(name, sizeof(name), "quick.json");
    else snprintf(name, sizeof(name), "save%02d.json", slot);
    return path_utf8(u8(save_dir_) / name);
}

// The save list's move (0x453150: the two slots change places) and delete (0x453240).
bool Engine::swap_saves(int a, int b) {
    std::error_code ec;
    fs::path pa = u8(slot_path(a)), pb = u8(slot_path(b)), tmp = u8(slot_path(a) + ".swap");
    bool has_a = fs::exists(pa, ec), has_b = fs::exists(pb, ec);
    if (has_a) fs::rename(pa, tmp, ec);
    if (!ec && has_b) fs::rename(pb, pa, ec);
    if (!ec && has_a) fs::rename(tmp, pb, ec);
    return !ec;
}

bool Engine::delete_save(int slot) {
    std::error_code ec;
    fs::remove(u8(slot_path(slot)), ec);
    return !ec;
}

static Json int_map(const std::map<int, int>& m) {
    Json j = Json::object();
    for (const auto& [k, v] : m) j[std::to_string(k)] = v;
    return j;
}

static std::map<int, int> int_map(const Json& j) {
    std::map<int, int> m;
    for (const auto& [k, v] : j.members()) m[key_int(k)] = v.as_int();
    return m;
}

void Engine::load_global() {
    GlobalData& g = vm_->global();
    g = GlobalData{};
    auto text = read_text_file(path_utf8(u8(save_dir_) / "global.json"));
    if (!text) return;
    bool ok = false;
    Json j = Json::parse(*text, &ok);
    if (!ok) {
        fprintf(stderr, "[save] cannot read global data\n");
        return;
    }
    g.flags = int_map(j["Flags"]);
    for (const auto& [list, values] : j["Lists"].members()) g.lists[key_int(list)] = int_map(values);
    for (const auto& line : j["ReadLines"].items()) g.read_lines.insert(line.as_string());
    for (const auto& v : j["SeenVisuals"].items()) g.seen_visuals.insert(v.as_int());
    for (const auto& [key, bits] : j["Chosen"].members()) g.chosen[key] = bits.as_int();
    for (const auto& v : j["Protected"].items()) g.protected_slots.insert(v.as_int());
}

bool Engine::slot_protected(int slot) const { return vm_->global().protected_slots.count(slot) != 0; }

void Engine::set_slot_protected(int slot, bool on) {
    auto& set = vm_->global().protected_slots;
    if (on) set.insert(slot);
    else set.erase(slot);
    save_global();
}

void Engine::save_global() {
    if (save_dir_.empty() || archives_.empty()) return;
    const GlobalData& g = vm_->global();
    Json j = Json::object();
    j["Flags"] = int_map(g.flags);
    Json lists = Json::object();
    for (const auto& [list, values] : g.lists) lists[std::to_string(list)] = int_map(values);
    j["Lists"] = lists;
    Json lines = Json::array();
    std::vector<std::string> sorted(g.read_lines.begin(), g.read_lines.end());
    std::sort(sorted.begin(), sorted.end());
    for (const auto& l : sorted) lines.push_back(l);
    j["ReadLines"] = lines;
    Json seen = Json::array();
    for (int v : g.seen_visuals) seen.push_back(v);
    j["SeenVisuals"] = seen;
    Json chosen = Json::object();
    for (const auto& [key, bits] : g.chosen) chosen[key] = bits;
    j["Chosen"] = chosen;
    Json prot = Json::array();
    for (int v : g.protected_slots) prot.push_back(v);
    j["Protected"] = prot;
    if (!write_text_file(path_utf8(u8(save_dir_) / "global.json"), j.dump()))
        fprintf(stderr, "[save] cannot write global data\n");
}

// The current wait point as a save (same layout as the earlier C# saves).
Json Engine::capture(bool at_choice) {
    if (vm_->is_ended() || !vm_->program()) return Json();

    // The slot's text, as the exe writes it (0x450cda): the message window's text; without a
    // window, the choices as 【a】【b】; without either, the caption of 0x021.
    std::u32string text;
    if (scene_.window_visible && !scene_.message.text.empty()) {
        for (char32_t c : scene_.message.text) text += c == U'\n' ? U' ' : c;
    } else if (!scene_.choices.empty()) {
        for (const auto& c : scene_.choices) text += U"【" + utf8_to_utf32(c.text) + U"】";
    } else {
        text = utf8_to_utf32(scene_.save_caption);
    }
    // The save list shows at most System.dat column 229 (44) bytes of it (0x409ba0 counts cp932
    // bytes: the panel sizes it 16 px × 44 / 4 wide, 0x460111), cut at a whole character.
    {
        int limit = profile_.number(229, 44), bytes = 0;
        size_t keep = 0;
        for (; keep < text.size(); ++keep) {
            char32_t ch = text[keep];
            int n = ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
            if (bytes + n > limit) break;
            bytes += n;
        }
        text.resize(keep);
    }

    VmSnapshot s = vm_->capture();
    Json vm = Json::object();
    vm["Program"] = s.program;
    vm["Pc"] = s.pc;
    Json calls = Json::array();
    for (const auto& f : s.calls) {
        Json fj = Json::object();
        fj["Program"] = f.program;
        fj["Pc"] = f.pc;
        calls.push_back(fj);
    }
    vm["Calls"] = calls;
    Json stack = Json::array();
    for (int v : s.expr_stack) stack.push_back(v);
    vm["ExprStack"] = stack;
    Json regs = Json::array();
    for (int r : s.registers) regs.push_back(r);
    vm["Registers"] = regs;
    Json vars = Json::object();
    for (const auto& [name, m] : s.vars) vars[name] = int_map(m);
    vm["Vars"] = vars;
    vm["SysVars"] = int_map(s.sys_vars);
    vm["LastLine"] = s.last_line;

    Json sc = Json::object();
    sc["BackgroundRow"] = scene_.background_row;
    sc["BackgroundEffect"] = effect_to_json(scene_.background_effect);
    Json stands_json = Json::array();
    for (const auto& [slot, st] : scene_.stands) {
        Json sj = Json::object();
        sj["Row"] = st.row;
        sj["Slot"] = st.slot;
        sj["FadeMs"] = st.fade_ms;
        sj["Opacity"] = st.opacity;
        sj["Effect"] = effect_to_json(st.effect);
        sj["Pulse"] = pulse_to_json(st.pulse);
        sj["Depth"] = st.depth;
        sj["Blit"] = st.blit;
        sj["Wave"] = wave_to_json(st.wave);
        stands_json.push_back(sj);
    }
    sc["Stands"] = stands_json;
    Json offsets = Json::object();
    for (const auto& [slot, o] : scene_.stand_offsets) {
        Json oj = Json::object();
        oj["X"] = o.x;
        oj["Y"] = o.y;
        oj["MoveMs"] = o.move_ms;
        oj["Easing"] = o.easing;
        offsets[std::to_string(slot)] = oj;
    }
    sc["StandOffsets"] = offsets;
    Json images = Json::object();
    for (const auto& [id, l] : scene_.images) images[std::to_string(id)] = layer_to_json(l);
    sc["Images"] = images;
    sc["WindowVisible"] = scene_.window_visible;
    sc["WindowPlain"] = scene_.window_plain;
    sc["Speaker"] = scene_.speaker;
    sc["MessageSource"] = scene_.message.source;
    sc["FaceRow"] = scene_.face_row;
    sc["FaceFile"] = scene_.face_file.empty() ? Json() : Json(scene_.face_file);
    Json choices = Json::array();
    for (const auto& c : scene_.choices) {
        Json cj = Json::object();
        cj["Value"] = c.value;
        cj["Text"] = c.text;
        choices.push_back(cj);
    }
    sc["Choices"] = choices;
    Json hist = Json::array();
    for (size_t i = 0; i < scene_.history.size(); ++i) {
        Json hj = Json::object();
        hj["Speaker"] = scene_.history[i].speaker;
        hj["Text"] = scene_.history[i].text;
        if (!scene_.history[i].sizes.empty()) {
            Json sz = Json::array();
            for (const auto& c : scene_.history[i].sizes) sz.push_back(c.width * 100 + c.height);
            hj["Sizes"] = sz;
        }
        hj["Voice"] = scene_.history[i].voice.empty() ? Json() : Json(scene_.history[i].voice);
        hist.push_back(hj);
    }
    sc["History"] = hist;
    // Flags of the exe's play state block (0x57f148) that a save keeps with it.
    sc["CurtainClosed"] = scene_.curtain_closed;
    sc["CurtainColor"] = static_cast<int>(scene_.curtain_color);
    sc["NoFastForward"] = scene_.no_fast_forward;
    sc["SkipJump"] = scene_.skip_jump;
    sc["AllTextRead"] = scene_.all_text_read;
    sc["SaveCaption"] = scene_.save_caption;
    sc["DateMonth"] = scene_.date_month;
    sc["DateDay"] = scene_.date_day;
    sc["DateWeekday"] = scene_.date_weekday;

    Json save = Json::object();
    save["Version"] = 1;
    save["Time"] = now_iso();
    save["Summary"] = utf32_to_utf8(text);
    save["AtChoice"] = at_choice;
    save["BgmRow"] = bgm_row_;
    save["Vm"] = vm;
    save["Scene"] = sc;
    return save;
}

bool Engine::restore(const Json& save) {
    const Json& v = save["Vm"];
    VmSnapshot s;
    s.program = v["Program"].as_string();
    s.pc = v["Pc"].as_int();
    for (const auto& f : v["Calls"].items()) s.calls.push_back({f["Program"].as_string(), f["Pc"].as_int()});
    for (const auto& e : v["ExprStack"].items()) s.expr_stack.push_back(e.as_int());
    for (size_t i = 0; i < 4 && i < v["Registers"].size(); ++i) s.registers[i] = v["Registers"][i].as_int();
    for (const auto& [name, m] : v["Vars"].members()) s.vars[name] = int_map(m);
    s.sys_vars = int_map(v["SysVars"]);
    s.last_line = v["LastLine"].as_int();
    if (!vm_->restore(s)) return false;

    stop_all_audio_ = true;
    bgm_row_ = -1;
    const Json& sc = save["Scene"];
    scene_.reset();
    scene_.background_row = sc["BackgroundRow"].as_int(-1);
    if (sc.has("BackgroundEffect")) scene_.background_effect = effect_from_json(sc["BackgroundEffect"]);
    for (const auto& st : sc["Stands"].items()) {
        StandState state{st["Row"].as_int(), st["Slot"].as_int(), st["FadeMs"].as_int(), st["Opacity"].as_double(1),
                         st.has("Effect") ? effect_from_json(st["Effect"]) : ImageEffect{}};
        if (st.has("Pulse")) state.pulse = pulse_from_json(st["Pulse"]);
        state.depth = st["Depth"].as_int(100);
        state.blit = st["Blit"].as_int(0x80);
        if (st.has("Wave")) state.wave = wave_from_json(st["Wave"]);
        scene_.stands[state.slot] = state;
    }
    for (const auto& [slot, o] : sc["StandOffsets"].members())
        scene_.stand_offsets[key_int(slot)] = StandOffset{o["X"].as_int(), o["Y"].as_int(), 0, o["Easing"].as_int()};
    for (const auto& [id, l] : sc["Images"].members()) {
        ImageLayer layer = layer_from_json(l);
        layer.fade_ms = 0;
        layer.move_ms = 0;
        scene_.images[key_int(id)] = layer;
    }
    scene_.window_visible = sc["WindowVisible"].as_bool();
    scene_.window_plain = sc["WindowPlain"].as_bool();
    scene_.speaker = sc["Speaker"].as_string();
    scene_.message = MessageText::parse(sc["MessageSource"].as_string());
    ++scene_.message_serial;
    scene_.face_row = sc["FaceRow"].as_int(-1);
    scene_.face_file = sc["FaceFile"].as_string();
    scene_.message_was_read = true;
    for (const auto& c : sc["Choices"].items()) scene_.choices.push_back({c["Value"].as_int(), c["Text"].as_string()});
    scene_.history.clear();
    for (const auto& h : sc["History"].items()) {
        std::vector<CharSize> sizes;
        for (const auto& c : h["Sizes"].items()) sizes.push_back({c.as_int() / 100, c.as_int() % 100});
        scene_.add_history({h["Speaker"].as_string(), h["Text"].as_string(), h["Voice"].as_string(), sizes});
    }
    scene_.curtain_closed = sc["CurtainClosed"].as_bool();
    scene_.curtain_color = static_cast<uint32_t>(sc["CurtainColor"].as_int());
    scene_.no_fast_forward = sc["NoFastForward"].as_bool();
    scene_.skip_jump = sc["SkipJump"].as_bool();
    scene_.all_text_read = sc["AllTextRead"].as_bool();
    scene_.save_caption = sc["SaveCaption"].as_string();
    scene_.date_month = sc["DateMonth"].as_int();
    scene_.date_day = sc["DateDay"].as_int();
    scene_.date_weekday = sc["DateWeekday"].as_int();

    int bgm = save["BgmRow"].as_int(-1);
    if (bgm >= 0) play_bgm(bgm);
    return true;
}

bool Engine::save_to(int slot, bool at_choice) {
    Json save = capture(at_choice);
    if (save.is_null()) return false;
    if (!write_text_file(slot_path(slot), save.dump())) {
        fprintf(stderr, "[save] cannot write slot %d\n", slot);
        return false;
    }
    save_global();
    return true;
}

Json Engine::save_info(int slot) const {
    auto text = read_text_file(slot_path(slot));
    if (!text) return Json();
    bool ok = false;
    Json save = Json::parse(*text, &ok);
    if (!ok) return Json();
    Json info = Json::object();
    info["Time"] = save["Time"];
    info["Summary"] = save["Summary"];
    info["AtChoice"] = save["AtChoice"];
    return info;
}

bool Engine::set_save_comment(int slot, const std::string& text) {
    auto file = read_text_file(slot_path(slot));
    if (!file) return false;
    bool ok = false;
    Json save = Json::parse(*file, &ok);
    if (!ok) return false;
    save["Summary"] = text;
    return write_text_file(slot_path(slot), save.dump());
}

bool Engine::load_from(int slot) {
    auto text = read_text_file(slot_path(slot));
    if (!text) return false;
    bool ok = false;
    Json save = Json::parse(*text, &ok);
    return ok && restore(save);
}

} // namespace nexas
