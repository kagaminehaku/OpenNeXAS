#include "engine.h"
#include "compression.h"
#include "image_ops.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <cmath>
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

static std::optional<std::vector<uint8_t>> read_binary_file(const std::string& path) {
    std::ifstream in(u8(path), std::ios::binary | std::ios::ate);
    if (!in) return std::nullopt;
    auto sz = in.tellg();
    if (sz < 0) return std::nullopt;
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    if (sz > 0 && !in.read(reinterpret_cast<char*>(buf.data()), sz)) return std::nullopt;
    return buf;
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
    vm_->bgm_loop_start = [this](int row) -> int {
        int r = bgm_table_row(row);
        if (r < 0 || !bgm_ || bgm_->columns() < 3 || bgm_->is_string(2)) return 0;
        return bgm_->get_int(r, 2);
    };
    vm_->event_group_entry = [this](int group, int index) -> int {
        if (!event_group_ || group < 0 || group >= event_group_->count() || index < 0 || index >= 16) return -1;
        // Aozora EventGroup.dat (0x44B, 0x422410): col 0 is EventSheet scroll_y (155, 255...), cols 1..16 are event IDs.
        if (profile_.generation == Generation::Aozora)
            return (1 + index < event_group_->columns()) ? event_group_->get_int(group, 1 + index) : -1;
        int count = event_group_->get_int(group, 0);
        return index < count ? event_group_->get_int(group, 1 + index) : -1;
    };
    vm_->event_extra = [this](int row) -> int {
        if (!event_table_ || row < 0 || row >= event_table_->count()) return -1;
        return event_table_->get_int(row, 6);
    };
    vm_->event_char = [this](int row, int index) -> int {
        if (!event_table_ || row < 0 || row >= event_table_->count() || index < 0 || index >= 8) return -1;
        return event_table_->get_int(row, 7 + index);
    };
    vm_->event_date = [this](int row) -> std::pair<int, int> {
        if (profile_.generation != Generation::Parfait || !event_table_ || row < 0 || row >= event_table_->count()) return {0, 0};
        return {event_table_->get_int(row, 6), event_table_->get_int(row, 7)};
    };
    vm_->parfait_day_events = [this](int cur) -> std::vector<std::pair<int, std::string>> {
        std::vector<std::pair<int, std::string>> out;
        if (!event_table_) return out;
        int base = (cur / 4) * 4;
        for (int i = 0; i < 4; ++i) {
            int ev = base + i;
            if (ev >= 0 && ev < event_table_->count() && !event_table_->get_str(ev, 4).empty())
                out.emplace_back(ev, event_table_->get_str(ev, 1));
        }
        return out;
    };
    vm_->parfait_event_display = [this](int ev, int& char0, int& char1, std::string& title) -> bool {
        if (!event_table_ || ev < 0 || ev >= event_table_->count()) return false;
        char0 = event_table_->get_int(ev, 8);
        char1 = event_table_->get_int(ev, 9);
        title = event_table_->get_str(ev, 1);
        return true;
    };
    vm_->parfait_eval_map_slot = [this](int ev, const std::function<bool(int)>& is_done,
                                        const std::function<int(int)>& count_char) -> SceneState::ParfaitMapSlot {
        SceneState::ParfaitMapSlot s;
        s.slot_event = ev;
        s.display_event = ev;
        s.result_value = ev;
        if (!event_table_ || ev < 0 || ev >= event_table_->count()) return s;
        // Parfait.exe CSelectMapItem::Init (0x41f02e..0x41f185):
        // EventInfo[ev].char0 < 0 disables slot; else evaluate 6 (cond_type, cond_param) pairs at +0xb0..+0xdc.
        if (event_table_->get_int(ev, 8) < 0) return s;
        bool enabled = true;
        int disp = ev;
        for (int k = 0; k < 6; ++k) {
            int ctype = event_table_->get_int(disp, 10 + k * 2);
            int cparam = event_table_->get_int(disp, 11 + k * 2);
            if (ctype == -1) break;
            if (ctype == 2) {
                if (!is_done(cparam)) enabled = false;
            } else if (ctype == 3) {
                if (is_done(cparam)) enabled = false;
            } else if (ctype == 6) {
                if (count_char(cparam) < 3) enabled = false;
            } else if (ctype == 4) {
                int alt = (77 < event_table_->count()) ? event_table_->get_int(77, 11 + k * 2) : -1; // 0xdc416c
                if (!is_done(cparam) && !(alt >= 0 && is_done(alt))) enabled = false;
            } else if (ctype == 5) {
                if (!enabled) {
                    enabled = true;
                    disp = cparam;
                }
            }
        }
        s.enabled = enabled;
        s.display_event = disp;
        if (disp >= 0 && disp < event_table_->count()) {
            s.char0 = event_table_->get_int(disp, 8);
            s.char1 = event_table_->get_int(disp, 9);
            s.title = event_table_->get_str(disp, 1);
        }
        return s;
    };
    vm_->parfait_count_char_events = [this](int ch, const std::function<bool(int)>& is_done) -> int {
        if (!event_table_) return 0;
        int n = std::min(120, event_table_->count()), count = 0;
        for (int i = 0; i < n; ++i) {
            if (event_table_->get_int(i, 0) == 0 &&
                (event_table_->get_int(i, 8) == ch || event_table_->get_int(i, 9) == ch) && is_done(i))
                ++count;
        }
        return count;
    };
    vm_->stand_char_id = [this](int row) -> int {
        if (!stand_ || row < 0 || row >= stand_->count()) return -1;
        return stand_->get_int(row, 0);
    };
    // 0x423030 over the ranges the init builds (0x4290-0x4338): for each Char.dat row (the
    // speaker), each of columns 3-10 that holds a Stand.dat row gives the run of rows around it
    // with the same Stand.dat column 0; the first range holding the row names its speaker.
    vm_->stand_exit_slot = [this](int slot) {
        return profile_.generation == Generation::Majikoi && stand_pos_ && slot >= 0 && slot < stand_pos_->count() &&
               stand_pos_->columns() >= 3 && stand_pos_->get_int(slot, 2) != 0;
    };
    vm_->stand_row_speaker = [this](int row) -> int {
        if (!stand_ || row < 0 || row >= stand_->count()) return -1;
        if (!speaker_ranges_built_) {
            speaker_ranges_built_ = true;
            if (auto chars = load_table("Char.dat"); chars && chars->columns() >= 11) {
                for (int c = 0; c < chars->count(); ++c)
                    for (int col = 3; col <= 10; ++col) {
                        int r = chars->get_int(c, col);
                        if (r < 0 || r >= stand_->count()) continue;
                        int key = stand_->get_int(r, 0), lo = r, hi = r;
                        while (lo > 0 && stand_->get_int(lo - 1, 0) == key) --lo;
                        while (hi < stand_->count() - 1 && stand_->get_int(hi + 1, 0) == key) ++hi;
                        speaker_ranges_.push_back({c, lo, hi});
                    }
            }
        }
        for (const auto& [c, lo, hi] : speaker_ranges_)
            if (lo <= row && row <= hi) return c;
        return -1;
    };
    // Aozora (0x430560) & Parfait (0x427080) @h<SUFFIX>: find Stand.dat row for char_id whose suffix matches.
    vm_->stand_by_suffix = [this](int char_id, const std::string& suffix) -> int {
        if (!stand_ || suffix.empty()) return -1;
        std::string target = lower_ascii(suffix);
        for (int r = 0; r < stand_->count(); ++r) {
            if (char_id >= 0 && stand_->get_int(r, 0) != char_id) continue;
            if (profile_.generation == Generation::Parfait) {
                // Parfait.exe 0x4274c2: exact single-field match: ani!="" ? (patch!="" ? patch : ani) : face+2.
                std::string ani = (stand_->columns() > 3 && stand_->is_string(3)) ? stand_->get_str(r, 3) : "";
                std::string field;
                if (!ani.empty()) {
                    std::string patch = (stand_->columns() > 5 && stand_->is_string(5)) ? stand_->get_str(r, 5) : "";
                    field = !patch.empty() ? patch : ani;
                } else {
                    std::string face = (stand_->columns() > 2 && stand_->is_string(2)) ? stand_->get_str(r, 2) : "";
                    field = face.size() > 2 ? face.substr(2) : face;
                }
                if (field.empty()) continue;
                if (auto dot = field.rfind('.'); dot != std::string::npos) field.resize(dot);
                auto us = field.find('_');
                std::string after = lower_ascii(us != std::string::npos ? field.substr(us + 1) : field);
                if (after == target) return r;
                continue;
            }
            for (int c : {5, 3, 2, 1}) {
                if (c >= stand_->columns() || !stand_->is_string(c)) continue;
                std::string name = stand_->get_str(r, c);
                if (name.empty()) continue;
                if (auto dot = name.rfind('.'); dot != std::string::npos) name.resize(dot);
                auto us = name.find('_');
                std::string after = lower_ascii(us != std::string::npos ? name.substr(us + 1) : name);
                if (after == target) return r;
            }
        }
        return -1;
    };
    // Aozora 0x028 (CMain_0041b2e0): first/last Stand.dat row for char_id (stride 0x8c, col 0 = char_id).
    vm_->stand_char_range = [this](int char_id, bool find_last) -> int {
        if (!stand_ || stand_->count() <= 0) return 0;
        if (!find_last) {
            for (int r = 0; r < stand_->count(); ++r)
                if (stand_->get_int(r, 0) == char_id) return r;
            return 0;
        }
        for (int r = 0; r < stand_->count(); ++r) {
            if (stand_->get_int(r, 0) == char_id) {
                while (r + 1 < stand_->count() && stand_->get_int(r + 1, 0) == char_id) ++r;
                return r;
            }
        }
        return stand_->count() - 1;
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
    // CPack::MountDirectory (Aozora 0x437ef0): loose directories (e.g. Update/, Script/, Config/) act as fallback archives.
    for (const auto& entry : fs::directory_iterator(u8(game_dir), ec)) {
        if (!entry.is_directory(ec)) continue;
        std::string key = lower_ascii(path_utf8(entry.path().filename()));
        if (key.empty() || key == "save" || key == "screenshot") continue;
        Archive& arc = archives_[key];
        for (const auto& f : fs::recursive_directory_iterator(entry.path(), ec)) {
            if (!f.is_regular_file(ec)) continue;
            std::string fname = lower_ascii(path_utf8(f.path().filename()));
            if (!arc.by_name.count(fname)) arc.loose_files.emplace(fname, path_utf8(f.path()));
        }
        if (arc.by_name.empty() && arc.loose_files.empty()) archives_.erase(key);
    }
    if (archives_.empty()) return false;

    std::vector<std::string> archive_names;
    for (const auto& [name, arc] : archives_) archive_names.push_back(name);
    profile_ = GameProfile::detect(game_dir, [this](const std::string& n) { return read_any(n); }, archive_names);
    // Parfait 0x40 (64), Aozora 0x41a890:2163 (100), Majikoi (200).
    SceneState::HistoryLimit = profile_.generation == Generation::Parfait ? 64
                             : profile_.generation == Generation::Aozora  ? 100
                                                                          : 200;
    {
        std::vector<CharSize> groups;
        if (profile_.generation == Generation::Majikoi) {
            for (int h = 0; h < 15; ++h)
                groups.push_back(CharSize{profile_.number(420 + 4 * h, 0), profile_.number(421 + 4 * h, 0)});
            MessageText::set_dialect(MessageText::Dialect::Majikoi);
        } else if (profile_.generation == Generation::Parfait) {
            // Parfait 0x427080 case 's' (table 0x461db0): HH 0..6 presets.
            groups = {{0, 0}, {16, 24}, {18, 27}, {20, 30}, {24, 36}, {28, 42}, {32, 48}};
            MessageText::set_dialect(MessageText::Dialect::Parfait);
        } else {
            // Aozora 0x430560 case 's': 1-based into System.dat +0x578 (HH=1..6 -> group HH-1).
            groups.push_back(CharSize{0, 0});
            for (int g = 0; g < 6; ++g)
                groups.push_back(CharSize{profile_.layout.aozora_size_groups[g][0], profile_.layout.aozora_size_groups[g][1]});
            MessageText::set_dialect(MessageText::Dialect::Aozora);
        }
        MessageText::set_size_groups(std::move(groups));
    }
    vm_->generation = profile_.generation;
    vm_->result_sys_var = profile_.result_sys_var;
    std::copy(std::begin(profile_.call_arg_sys_vars), std::end(profile_.call_arg_sys_vars), vm_->call_arg_sys_vars);
    vm_->weekday_base = profile_.weekday_base;
    vm_->leap_year = profile_.leap_year;

    visual_ = load_table("Visual.dat");
    stand_ = load_table("Stand.dat");
    stand_pos_ = load_table("StandPos.dat");
    bgm_ = load_table("Bgm.dat");
    buttons_ = load_table("Button.dat");
    event_table_ = load_table("Event.dat");
    event_group_ = load_table("EventGroup.dat");
    cg_visuals_.clear();
    if (auto cg = load_table("CGMode.dat"))
        for (int r = 0; r < cg->count(); ++r)
            for (int c = 0; c < cg->columns() && !cg->is_string(c); ++c)
                if (cg->get_int(r, c) >= 0) cg_visuals_.insert(cg->get_int(r, c));
    load_global();
    set_unlock_all(unlock_all_);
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
    alpha_maps_.clear();
    rules_.clear();
    visual_.reset(); stand_.reset(); stand_pos_.reset(); bgm_.reset(); event_table_.reset(); event_group_.reset(); buttons_.reset();
    archives_.clear();
    profile_ = GameProfile();
    bgm_row_ = -1;
    bgm2_row_ = -1;
    voice_switches_built_ = false;
    char_voice_switch_.clear();
    speaker_ranges_built_ = false;
    speaker_ranges_.clear();
    game_dir_.clear();
}

std::optional<std::vector<uint8_t>> Engine::read_file(const std::string& archive, const std::string& name) const {
    if (archive == "@movie") return movie_sound_ ? std::optional<std::vector<uint8_t>>(*movie_sound_) : std::nullopt;
    auto arc = archives_.find(lower_ascii(archive));
    if (arc == archives_.end()) return std::nullopt;
    std::string key = lower_ascii(name);
    if (auto e = arc->second.by_name.find(key); e != arc->second.by_name.end() && arc->second.pac)
        return arc->second.pac->read_entry(*e->second);
    if (auto lf = arc->second.loose_files.find(key); lf != arc->second.loose_files.end())
        return read_binary_file(lf->second);
    return std::nullopt;
}

std::optional<std::vector<uint8_t>> Engine::read_any(const std::string& name) const {
    std::string key = lower_ascii(name);
    // Parfait.exe 0x418820: Update -> Classic -> Reorder -> Reorder2; Aozora 0x418830: Update5..Update.
    static const char* const kParfaitOverlays[] = {"update", "classic", "reorder", "reorder2"};
    static const char* const kDefaultOverlays[] = {"update5", "update4", "update3", "update2", "update", "classic", "reorder", "reorder2"};
    const bool pf = profile_.generation == Generation::Parfait || archives_.count("table") > 0;
    const char* const* list = pf ? kParfaitOverlays : kDefaultOverlays;
    size_t count = pf ? 4 : 8;
    for (size_t i = 0; i < count; ++i) {
        auto it = archives_.find(list[i]);
        if (it != archives_.end()) {
            if (auto e = it->second.by_name.find(key); e != it->second.by_name.end() && it->second.pac)
                return it->second.pac->read_entry(*e->second);
            if (auto lf = it->second.loose_files.find(key); lf != it->second.loose_files.end())
                return read_binary_file(lf->second);
        }
    }
    for (const auto& [arc_name, arc] : archives_) {
        if (auto e = arc.by_name.find(key); e != arc.by_name.end() && arc.pac)
            return arc.pac->read_entry(*e->second);
        if (auto lf = arc.loose_files.find(key); lf != arc.loose_files.end())
            return read_binary_file(lf->second);
    }
    for (const auto& [arc_name, arc] : archives_) {
        for (const auto& [entry, e] : arc.by_name)
            if (arc.pac && entry.size() > key.size() && entry.compare(entry.size() - key.size(), key.size(), key) == 0 &&
                (entry[entry.size() - key.size() - 1] == '/' || entry[entry.size() - key.size() - 1] == '\\'))
                return arc.pac->read_entry(*e);
    }
    return std::nullopt;
}

AssetRef Engine::find(const std::string& name, std::initializer_list<const char*> archives) const {
    if (name.empty()) return {};
    std::string key = lower_ascii(name);
    auto has_key = [&](const Archive& a) { return a.by_name.count(key) || a.loose_files.count(key); };
    // Parfait.exe 0x418820: Update -> Classic -> Reorder -> Reorder2; Aozora 0x418830: Update5..Update.
    static const char* const kParfaitOverlays[] = {"Update", "Classic", "Reorder", "Reorder2"};
    static const char* const kDefaultOverlays[] = {"Update5", "Update4", "Update3", "Update2", "Update", "Classic", "Reorder", "Reorder2"};
    const bool pf = profile_.generation == Generation::Parfait || archives_.count("table") > 0;
    const char* const* list = pf ? kParfaitOverlays : kDefaultOverlays;
    size_t count = pf ? 4 : 8;
    for (size_t i = 0; i < count; ++i) {
        auto arc = archives_.find(lower_ascii(list[i]));
        if (arc != archives_.end() && has_key(arc->second)) return {list[i], name};
    }
    for (const char* a : archives) {
        auto arc = archives_.find(lower_ascii(a));
        if (arc != archives_.end() && has_key(arc->second)) return {a, name};
    }
    return {};
}

static std::unique_ptr<DatTable> parse_aozora_table(const std::string& lower_name, const uint8_t* data, size_t size) {
    using K = DatTable::FixedKind;
    using F = DatTable::FixedField;
    auto I = [](size_t off) { return F{K::Int32, off, 4, 0}; };
    auto S = [](size_t off, size_t sz) { return F{K::SjisFixed, off, sz, 0}; };
    auto C = [](int32_t v) { return F{K::ConstInt, 0, 0, v}; };

    if (lower_name == "visual.dat") {
        // 0x54 (84B): i32 r,g,b; char image[32]; char patch[32]; i32 px, py -> mapped to Majikoi cols 0..11
        return DatTable::parse_fixed(data, size, 0x54,
            {I(0), I(4), I(8), C(0), C(0), C(0), C(0), C(0), S(12, 32), S(44, 32), I(76), I(80)});
    }
    if (lower_name == "stand.dat") {
        // 0x8c (140B): i32 char_id; char fil[32]; char face[32]; char ani[32]; char patch[32]; i32 px, py
        return DatTable::parse_fixed(data, size, 0x8c,
            {I(0), S(4, 32), S(36, 32), S(68, 32), C(0), S(100, 32), I(132), I(136)});
    }
    if (lower_name == "bgm.dat") {
        // 0x68 (104B): char file[32]; char title[64]; i32 flag; i32 vol
        return DatTable::parse_fixed(data, size, 0x68, {S(0, 32), S(32, 64), I(96), I(100)});
    }
    if (lower_name == "event.dat") {
        // 0x18c (396B): i32 kind; char title[64]; char label[128]; char summary[128]; char script[32]; i32 fn, extra, chars[8]
        return DatTable::parse_fixed(data, size, 0x18c,
            {I(0), S(4, 64), S(68, 128), S(196, 128), S(324, 32), I(356), I(360),
             I(364), I(368), I(372), I(376), I(380), I(384), I(388), I(392)});
    }
    if (lower_name == "eventgroup.dat") {
        // 0x44 (68B): i32 count; i32 events[16]
        std::vector<F> fields;
        for (size_t i = 0; i < 17; ++i) fields.push_back(I(i * 4));
        return DatTable::parse_fixed(data, size, 0x44, fields);
    }
    if (lower_name == "char.dat") {
        // 0x28 (40B): char name[32]; i32 color_group; i32 voice_group
        return DatTable::parse_fixed(data, size, 0x28, {S(0, 32), I(32), I(36)});
    }
    if (lower_name == "fontcolor.dat") {
        // 0x4c (76B): char name[64]; i32 r, g, b
        return DatTable::parse_fixed(data, size, 0x4c, {S(0, 64), I(64), I(68), I(72)});
    }
    if (lower_name == "cgmode.dat" || lower_name == "replaymode.dat") {
        std::vector<F> fields;
        for (size_t i = 0; i < 16; ++i) fields.push_back(I(i * 4));
        return DatTable::parse_fixed(data, size, 0x40, fields);
    }
    if (lower_name == "musicmode.dat" || lower_name == "eventmode.dat") {
        return DatTable::parse_fixed(data, size, 4, {I(0)});
    }
    if (lower_name == "configstring.dat" || lower_name == "systemvoice.dat") {
        return DatTable::parse_fixed(data, size, 8, {I(0), I(4)});
    }
    if (lower_name == "eventsheet.dat") {
        return DatTable::parse_fixed(data, size, 0x14, {I(0), I(4), I(8), I(12), I(16)});
    }
    return nullptr;
}

static std::unique_ptr<DatTable> parse_parfait_table(const std::string& lower_name, const uint8_t* data, size_t size) {
    using K = DatTable::FixedKind;
    using F = DatTable::FixedField;
    auto I = [](size_t off) { return F{K::Int32, off, 4, 0}; };
    auto S = [](size_t off, size_t sz) { return F{K::SjisFixed, off, sz, 0}; };
    auto C = [](int32_t v) { return F{K::ConstInt, 0, 0, v}; };

    if (lower_name == "visual.dat") {
        // VisualInfo.dat (148B): i32 r,g,b; char img[64]; char patch[64]; i32 px, py -> cols 0..11
        return DatTable::parse_fixed(data, size, 148,
            {I(0), I(4), I(8), C(0), C(0), C(0), C(0), C(0), S(12, 64), S(76, 64), I(140), I(144)});
    }
    if (lower_name == "stand.dat") {
        // StandInfo.dat (268B = 0x10c): i32 char_id; char fil[64]; char face[64]; char ani[64]; char patch[64]; i32 px, py
        return DatTable::parse_fixed(data, size, 268,
            {I(0), S(4, 64), S(68, 64), S(132, 64), C(0), S(196, 64), I(260), I(264)});
    }
    if (lower_name == "bgm.dat") {
        // BGMInfo.dat (136B): char file[64]; char title[64]; i32 flag; i32 vol
        return DatTable::parse_fixed(data, size, 136, {S(0, 64), S(64, 64), I(128), I(132)});
    }
    if (lower_name == "event.dat") {
        // EventInfo.dat (224B = 0xe0): month(0), day(4), x(8), y(12), icon(16), char0(20), char1(24), type(28),
        // title[64](32), script[64](96), route_hints[2] at 160..175, cond[6] pairs at 176..223.
        // Cols 0..9 + 10..21 (cond[6]) + 22..28 (sheet_x, sheet_y, icon, hint0_type, hint0_char, hint1_type, hint1_char).
        return DatTable::parse_fixed(data, size, 224, {
            I(28), S(32, 64), S(32, 64), C(0), S(96, 64), C(0), I(0), I(4), I(20), I(24),
            I(176), I(180), I(184), I(188), I(192), I(196), I(200), I(204), I(208), I(212), I(216), I(220),
            I(8), I(12), I(16), I(160), I(164), I(168), I(172)
        });
    }
    if (lower_name == "cgmode.dat" || lower_name == "replaymode.dat") {
        std::vector<F> fields;
        for (size_t i = 0; i < 16; ++i) fields.push_back(I(i * 4));
        return DatTable::parse_fixed(data, size, 64, fields);
    }
    return nullptr;
}

std::unique_ptr<DatTable> Engine::load_table(const std::string& name) const {
    std::string low = lower_ascii(name);
    if (profile_.generation == Generation::Parfait) {
        const char* mapped = nullptr;
        if (low == "visual.dat") mapped = "VisualInfo.dat";
        else if (low == "stand.dat") mapped = "StandInfo.dat";
        else if (low == "bgm.dat") mapped = "BGMInfo.dat";
        else if (low == "event.dat") mapped = "EventInfo.dat";
        else if (low == "cgmode.dat") mapped = "CGInfo.dat";
        else if (low == "replaymode.dat") mapped = "SceneInfo.dat";
        if (!mapped) return nullptr;
        AssetRef ref = find(mapped, {"Table"});
        auto data = ref.valid() ? read_file(ref.archive, ref.file) : std::nullopt;
        if (!data) return nullptr;
        return parse_parfait_table(low, data->data(), data->size());
    }
    AssetRef ref = find(name, {"Config"});
    auto data = ref.valid() ? read_file(ref.archive, ref.file) : std::nullopt;
    if (!data) return nullptr;
    if (profile_.generation == Generation::Aozora)
        return parse_aozora_table(low, data->data(), data->size());
    return DatTable::parse(data->data(), data->size());
}

const ScriptProgram* Engine::load_program(const std::string& name) {
    std::string key = lower_ascii(name);
    auto it = programs_.find(key);
    if (it != programs_.end()) return it->second.get();
    std::unique_ptr<ScriptProgram> program;
    AssetRef ref = find(name, {"Script"});
    if (ref.valid())
        if (auto data = read_file(ref.archive, ref.file))
            program = ScriptProgram::load(name, data->data(), data->size(), profile_.generation);
    return (programs_[key] = std::move(program)).get();
}

const SpmFile* Engine::load_spm(const std::string& name) {
    std::string key = lower_ascii(name);
    auto it = spms_.find(key);
    if (it != spms_.end()) return it->second.get();
    std::unique_ptr<SpmFile> spm;
    AssetRef ref = find(name, {"System", "Stand"});
    if (ref.valid())
        if (auto data = read_file(ref.archive, ref.file))
            spm = SpmFile::parse(data->data(), data->size());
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
    bgm2_row_ = -1;
    se_channels_.clear();
    se_request_volumes_.clear();
    voice_request_volume_ = 1;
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

// 0x139 per-slot afterimage record (0x628770 + slot × 0xe4).
static Json afterimage_to_json(const Afterimage& a) {
    Json j = Json::object();
    j["Interval"] = a.interval;
    j["Order"] = a.order;
    j["Life"] = a.life;
    j["LifeEasing"] = a.life_easing;
    j["Blit"] = a.blit;
    j["P"] = a.p;
    j["Q"] = a.q;
    j["R"] = a.r;
    return j;
}

static Afterimage afterimage_from_json(const Json& j) {
    Afterimage a;
    a.interval = j["Interval"].as_int();
    a.order = j["Order"].as_int();
    a.life = j["Life"].as_int();
    a.life_easing = j["LifeEasing"].as_int();
    a.blit = j["Blit"].as_int(0x80);
    a.p = j["P"].as_int();
    a.q = j["Q"].as_int();
    a.r = j["R"].as_int();
    if (a.interval > 0 && a.p > 0) a.serial = 1;
    return a;
}

Json Engine::pulse_to_json(const Pulse& p) {
    Json j = Json::object();
    j["From"] = p.from;
    j["To"] = p.to;
    j["PeriodMs"] = p.period_ms;
    j["Serial"] = p.serial;
    if (p.linear_triangle) j["LinearTriangle"] = true;
    return j;
}

Pulse Engine::pulse_from_json(const Json& j) {
    return Pulse{j["From"].as_double(1), j["To"].as_double(1), j["PeriodMs"].as_int(), j["Serial"].as_int(),
                 j["LinearTriangle"].as_bool(false)};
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
    // The rest of the exe's layer record (0x57f148 + 0x1c4 n) that 0x4551e0 rebuilds the sprite from.
    j["Yaw"] = l.yaw;
    j["Pitch"] = l.pitch;
    j["TurnMs"] = l.turn_ms;
    j["RotateFrom"] = l.rotate_from;
    j["Spin"] = l.spin;
    j["RotateSerial"] = l.rotate_serial;
    j["Depth"] = l.depth;
    j["ScalePulseX"] = pulse_to_json(l.scale_pulse_x);
    j["ScalePulseY"] = pulse_to_json(l.scale_pulse_y);
    if (l.bg_overlay) j["BgOverlay"] = true;
    if (l.shake_endless) {
        j["ShakeFlags"] = l.shake_flags;
        j["ShakeAmp"] = l.shake_amp;
        j["ShakePeriod"] = l.shake_period;
    }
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
    l.yaw = j["Yaw"].as_double();
    l.pitch = j["Pitch"].as_double();
    l.turn_ms = j["TurnMs"].as_int();
    l.rotate_from = j["RotateFrom"].as_double();
    l.spin = j["Spin"].as_double();
    l.rotate_serial = j["RotateSerial"].as_int();
    l.depth = j["Depth"].as_int(100);
    if (j.has("ScalePulseX")) l.scale_pulse_x = pulse_from_json(j["ScalePulseX"]);
    if (j.has("ScalePulseY")) l.scale_pulse_y = pulse_from_json(j["ScalePulseY"]);
    l.bg_overlay = j["BgOverlay"].as_bool(false);
    if (j.has("ShakeAmp")) {
        l.shake_endless = true;
        l.shake_flags = j["ShakeFlags"].as_int(), l.shake_amp = j["ShakeAmp"].as_int(), l.shake_period = j["ShakePeriod"].as_int();
    }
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
bool Engine::stand_place(int slot, int& x, int& y) const {
    if (profile_.generation == Generation::Aozora) {
        // Aozora.exe CStand (0x42ed10 / 0x482868): 33 slots (3 Z-rows x 11 cols), cols 0..1 off-screen.
        static const int kAozoraCols[11] = {-8, 8, -4, 4, -3, 3, -2, 2, -1, 1, 0};
        int col = ((slot % 11) + 11) % 11;
        x = ScreenWidth / 2 + kAozoraCols[col] * ScreenWidth / 8;
        y = 0;
        return true;
    }
    if (profile_.generation != Generation::Majikoi || !stand_pos_ || slot < 0 || slot >= stand_pos_->count()) return false;
    x = stand_pos_->get_int(slot, 0);
    y = stand_pos_->get_int(slot, 1);
    return true;
}

std::vector<std::pair<int, ImageLayer>> Engine::stands() {
    std::vector<std::pair<int, ImageLayer>> result;
    if (!stand_) return result;
    for (const auto& [slot_key, s] : scene_.stands) {
        if (s.row < 0 || s.row >= stand_->count()) continue;
        int x = ScreenWidth / 2;
        int y = ScreenHeight;
        ImageLayer layer;
        const std::string& spm = stand_->get_str(s.row, 3);
        if (profile_.generation == Generation::Aozora || profile_.generation == Generation::Parfait) {
            if (profile_.generation == Generation::Aozora) {
                // Aozora.exe CStand (0x42ed10 / 0x4355d0): 33 slots (3 Z-rows × 11 cols), table @ 0x482868.
                static const int kAozoraCols[11] = {-8, 8, -4, 4, -3, 3, -2, 2, -1, 1, 0};
                int col = ((s.slot % 11) + 11) % 11;
                x = ScreenWidth / 2 + kAozoraCols[col] * ScreenWidth / 8;
            } else {
                // Parfait.exe CStand: 14 slots (0..13), X offset table @ 0x460d78.
                // Parfait.exe CStand (0x461d80 / 0x461d9c): 7 stand slots (0..6).
                static const int kParfaitX[7] = {0, -200, 200, -300, 300, -100, 100};
                int idx = ((s.slot % 7) + 7) % 7;
                x = ScreenWidth / 2 + kParfaitX[idx];
            }
            const SpmFile* ani = !spm.empty() ? load_spm(spm) : nullptr;
            int frame_h = (ani && !ani->frames.empty()) ? (ani->frames[0].bottom - ani->frames[0].top) : 0;
            int base_y = ScreenHeight - frame_h;
            // Parfait CStand (0x425db0:433, 446): face patch uses base_y (600 - frame_h), then the
            // composited stand is placed at base_y + 8.
            y = base_y + (profile_.generation == Generation::Parfait ? 8 : 0);
            if (ani) {
                layer.file = spm;
                layer.frame = 0;
            }
            layer.mask_file = stand_->get_str(s.row, 1);
            if (stand_->columns() >= 8) {
                const std::string& patch = stand_->get_str(s.row, 5);
                if (!patch.empty()) {
                    layer.patch_file = patch;
                    layer.patch_x = stand_->get_int(s.row, 6) - ScreenWidth / 2;
                    layer.patch_y = stand_->get_int(s.row, 7) - base_y;
                }
            }
        } else {
            x = stand_pos_ ? stand_pos_->get_int(s.slot, 0) : ScreenWidth / 2;
            y = stand_pos_ ? stand_pos_->get_int(s.slot, 1) : ScreenHeight;
            if (!spm.empty() && load_spm(spm)) {
                layer.file = spm;
                layer.frame = stand_->get_int(s.row, 4);
            } else {
                layer.file = stand_->get_str(s.row, 1) + ".png";
            }
        }
        auto off = scene_.stand_offsets.find(s.slot);
        if (off != scene_.stand_offsets.end()) {
            x += off->second.x;
            y += off->second.y;
            layer.move_ms = off->second.move_ms;
            layer.easing = off->second.easing;
        }
        layer.x = x;
        layer.y = y;
        layer.opacity = s.opacity;
        layer.fade_ms = s.fade_ms;
        layer.effect = s.effect;
        if ((profile_.generation == Generation::Aozora || profile_.generation == Generation::Parfait) &&
            layer.effect.kind() == 0 &&
            (profile_.generation != Generation::Parfait || scene_.background_effect.kind() == 0) &&
            visual_ && scene_.background_row >= 0 && scene_.background_row < visual_->count()) {
            int r = visual_->get_int(scene_.background_row, 0);
            int g = visual_->get_int(scene_.background_row, 1);
            int b = visual_->get_int(scene_.background_row, 2);
            if (r >= 0 && g >= 0 && b >= 0 && (r < 255 || g < 255 || b < 255)) {
                layer.effect.flags = (layer.effect.flags & ~0xffff) | 9; // multiply ambient tint
                layer.effect.v1 = std::clamp(r, 0, 255);
                layer.effect.v2 = std::clamp(g, 0, 255);
                layer.effect.v3 = std::clamp(b, 0, 255);
            }
        }
        layer.pulse = s.pulse;
        layer.depth = s.depth;
        layer.depth_ms = s.depth_ms, layer.depth_easing = s.depth_easing;
        layer.spawn_order = s.spawn_order;
        layer.blit = s.blit;
        layer.wave = s.wave;
        result.emplace_back(s.slot, layer);
    }
    return result;
}

// What to draw for an image or SPM layer, relative to the layer position: source rectangles of
// files placed at destination rectangles. Each piece carries the layer's effect, which the UI
// applies to the whole bitmap (apply_effect); flips also mirror the rectangles here.
std::vector<Engine::Piece> Engine::pieces(const ImageLayer& layer, bool raw_frame) {
    std::vector<Piece> pieces;
    ImageEffect effect = layer.effect;
    effect.flags &= ~ImageEffect::InheritFlag;
    if ((profile_.generation == Generation::Aozora || profile_.generation == Generation::Parfait) && effect.kind() != 0)
        effect.flags |= ImageEffect::LegacyAvgGreyFlag;
    AssetRef mask;
    bool aozora_opaque = profile_.generation == Generation::Aozora && (layer.flags & 1) != 0;
    if (!layer.mask_file.empty() && !aozora_opaque) mask = find(layer.mask_file, {"Stand", "System"});
    if (!layer.is_spm()) {
        AssetRef ref = find(layer.file, {"System", "Visual", "Bg", "Stand"});
        int w, h;
        if (ref.valid() && size_of(ref, w, h)) {
            // Aozora CSurface_VFunc05_0044c5e0 / CScriptObject_004286c0: 24-bit BMP uses #000000 color-key
            // unless flags & 1 (opaque blit) is set.
            bool keyed = false;
            if (profile_.generation == Generation::Aozora && !aozora_opaque && !mask.valid() &&
                lower_ascii(ref.file).size() > 4 && lower_ascii(ref.file.substr(ref.file.size() - 4)) == ".bmp")
                keyed = true;
            pieces.push_back({ref, 0, 0, w, h, 0, 0, double(w), double(h), effect, mask, keyed});
        }
    } else if (const SpmFile* spm = load_spm(layer.file); spm && !spm->frames.empty()) {
        int fi = layer.frame;
        if (!raw_frame && spm->is_ani && fi >= 0 && fi < static_cast<int>(spm->animations.size())) {
            int af = spm->animations[fi].frame_at(std::max(0, layer.ani_ticks), true);
            if (af >= 0) fi = af;
        }
        const SpmFrame& frame = spm->frames[std::clamp(fi, 0, static_cast<int>(spm->frames.size()) - 1)];
        for (const auto& part : frame.parts) {
            if (part.image < 0 || part.image >= static_cast<int>(spm->images.size())) continue;
            AssetRef ref = find(spm->images[part.image], {"System", "Stand"});
            if (!ref.valid()) continue;
            int sw = part.src_right - part.src_left, sh = part.src_bottom - part.src_top;
            if (sw <= 0 || sh <= 0) continue;
            AssetRef pmask = aozora_opaque ? AssetRef{} : mask;
            bool keyed = false;
            if (!aozora_opaque && !pmask.valid() && spm->is_ani && lower_ascii(ref.file).size() > 4 &&
                lower_ascii(ref.file.substr(ref.file.size() - 4)) == ".bmp") {
                std::string stem = ref.file.substr(0, ref.file.size() - 4);
                pmask = find(stem + "-msk.fil", {"System", "Stand"});
                if (!pmask.valid()) pmask = find(stem + "-msk.bmp", {"System", "Stand"});
                if (!pmask.valid()) keyed = true; // 24-bit .ani BMP without mask uses #000000 color-key (e.g. Parfait Mouse.bmp)
            }
            pieces.push_back({ref, part.src_left, part.src_top, sw, sh, double(part.dest_left), double(part.dest_top),
                              double(part.dest_right - part.dest_left), double(part.dest_bottom - part.dest_top), effect, pmask, keyed});
            pieces.back().blit = part.flag & ~0x30000000;
            pieces.back().alpha = part.alpha;
        }
    }
    if (!layer.patch_file.empty()) {
        AssetRef pref = find(layer.patch_file, {"Stand", "System"});
        int pw, ph;
        if (pref.valid() && size_of(pref, pw, ph)) {
            if (!pieces.empty()) {
                // Pre-composite Aozora/Parfait stand face diff patch into the body texture before
                // mask & effect (matching CStand_0042ed10), so fading/crossfading fades body + face
                // as one uniform sprite with zero lingering eyes/mouth.
                Piece& base = pieces[0];
                base.patch = pref;
                base.patch_x = layer.patch_x - static_cast<int>(std::lround(base.dx)) + base.sx;
                base.patch_y = layer.patch_y - static_cast<int>(std::lround(base.dy)) + base.sy;
            } else {
                pieces.push_back({pref, 0, 0, pw, ph, double(layer.patch_x), double(layer.patch_y), double(pw), double(ph), effect, {}, true});
            }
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

static uint8_t paeth_predictor(int a, int b, int c) {
    int p = a + b - c;
    int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return static_cast<uint8_t>((pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c));
}

bool Engine::piece_opaque(const Piece& p, double lx, double ly) {
    if (lx < p.dx || lx >= p.dx + p.dw || ly < p.dy || ly >= p.dy + p.dh || p.dw <= 0 || p.dh <= 0) return false;
    int sx = p.sx + static_cast<int>((lx - p.dx) * p.sw / p.dw);
    int sy = p.sy + static_cast<int>((ly - p.dy) * p.sh / p.dh);
    if (sx < 0 || sy < 0) return false;

    std::string key = p.ref.archive + "/" + p.ref.file + "|" + p.mask.archive + "/" + p.mask.file + (p.keyed ? "|k" : "");
    auto it = alpha_maps_.find(key);
    if (it == alpha_maps_.end()) {
        AlphaMap map;
        int w = 0, h = 0;
        size_of(p.ref, w, h);
        map.w = w, map.h = h;
        if (p.mask.valid() && w > 0 && h > 0) {
            if (auto m = read_file(p.mask.archive, p.mask.file)) {
                if (m->size() >= static_cast<size_t>(w) * h)
                    map.alpha.assign(m->begin(), m->begin() + static_cast<ptrdiff_t>(w) * h);
            }
        } else if (auto d = read_file(p.ref.archive, p.ref.file); d && d->size() >= 33 && w > 0 && h > 0) {
            const uint8_t* b = d->data();
            size_t sz = d->size();
            static const uint8_t kPngSig[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
            if (std::memcmp(b, kPngSig, 8) == 0) {
                uint8_t bit_depth = b[24], color_type = b[25];
                std::vector<uint8_t> idat, trns;
                for (size_t pos = 8; pos + 12 <= sz;) {
                    uint32_t len = (uint32_t(b[pos]) << 24) | (uint32_t(b[pos + 1]) << 16) |
                                   (uint32_t(b[pos + 2]) << 8) | uint32_t(b[pos + 3]);
                    if (pos + 12 + len > sz) break;
                    if (std::memcmp(b + pos + 4, "IDAT", 4) == 0)
                        idat.insert(idat.end(), b + pos + 8, b + pos + 8 + len);
                    else if (std::memcmp(b + pos + 4, "tRNS", 4) == 0)
                        trns.assign(b + pos + 8, b + pos + 8 + len);
                    else if (std::memcmp(b + pos + 4, "IEND", 4) == 0)
                        break;
                    pos += 12 + len;
                }
                int bpp = (color_type == 6) ? 4 : (color_type == 4) ? 2 : (color_type == 3 && !trns.empty()) ? 1 : 0;
                if (bit_depth == 8 && bpp > 0 && !idat.empty()) {
                    size_t stride = static_cast<size_t>(w) * bpp;
                    size_t expected = (stride + 1) * static_cast<size_t>(h);
                    auto raw = deflate_decompress(idat.data(), idat.size(), expected);
                    if (raw.size() >= expected) {
                        std::vector<uint8_t> prev(stride, 0), cur(stride, 0);
                        map.alpha.resize(static_cast<size_t>(w) * h, 255);
                        for (int y = 0; y < h; ++y) {
                            const uint8_t* row = raw.data() + static_cast<size_t>(y) * (stride + 1);
                            uint8_t filter = row[0];
                            for (size_t x = 0; x < stride; ++x) {
                                uint8_t v = row[1 + x];
                                uint8_t left = x >= static_cast<size_t>(bpp) ? cur[x - bpp] : 0;
                                uint8_t up = prev[x];
                                uint8_t ul = x >= static_cast<size_t>(bpp) ? prev[x - bpp] : 0;
                                if (filter == 1) v = static_cast<uint8_t>(v + left);
                                else if (filter == 2) v = static_cast<uint8_t>(v + up);
                                else if (filter == 3) v = static_cast<uint8_t>(v + ((int(left) + int(up)) >> 1));
                                else if (filter == 4) v = static_cast<uint8_t>(v + paeth_predictor(left, up, ul));
                                cur[x] = v;
                            }
                            for (int x = 0; x < w; ++x) {
                                uint8_t a = 255;
                                if (color_type == 6) a = cur[static_cast<size_t>(x) * 4 + 3];
                                else if (color_type == 4) a = cur[static_cast<size_t>(x) * 2 + 1];
                                else if (color_type == 3) a = cur[x] < trns.size() ? trns[cur[x]] : 255;
                                map.alpha[static_cast<size_t>(y) * w + x] = a;
                            }
                            prev.swap(cur);
                        }
                    }
                }
            } else if (sz >= 54 && b[0] == 'B' && b[1] == 'M' && p.keyed) {
                int kw = 0, kh = 0;
                auto bgra = decode_keyed_bmp(b, sz, kw, kh);
                if (kw == w && kh == h && bgra.size() >= static_cast<size_t>(w) * h * 4) {
                    map.alpha.resize(static_cast<size_t>(w) * h);
                    for (size_t i = 0; i < map.alpha.size(); ++i) map.alpha[i] = bgra[i * 4 + 3];
                }
            }
        }
        it = alpha_maps_.emplace(std::move(key), std::move(map)).first;
    }
    const AlphaMap& m = it->second;
    if (m.alpha.empty()) return true;
    if (sx >= m.w || sy >= m.h) return false;
    return m.alpha[static_cast<size_t>(sy) * m.w + sx] != 0;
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
    if ((profile_.generation == Generation::Aozora || profile_.generation == Generation::Parfait) && bg.effect.kind() != 0)
        bg.effect.flags |= ImageEffect::LegacyAvgGreyFlag | ImageEffect::LegacySepiaScaleFlag;
    bg.spot_bits = scene_.background_spot;
    bg.image = find(visual_->get_str(row, 8), {"Visual", "Bg", "System"});
    bg.patch = find(visual_->get_str(row, 9), {"Visual", "Bg", "System"});
    if (bg.patch.valid()) {
        bg.patch_x = visual_->get_int(row, 10);
        bg.patch_y = visual_->get_int(row, 11);
        // Mirrored inside the base picture (+0xb8 / +0xbc: its size, 0x4247b8), not the screen
        // (0x4248ef-0x424911).
        int w, h, bw = ScreenWidth, bh = ScreenHeight;
        if ((bg.effect.flip_x() || bg.effect.flip_y()) && size_of(bg.patch, w, h)) {
            if (bg.image.valid()) size_of(bg.image, bw, bh);
            if (bg.effect.flip_x()) bg.patch_x = bw - bg.patch_x - w;
            if (bg.effect.flip_y()) bg.patch_y = bh - bg.patch_y - h;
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

AssetRef Engine::face() { return face_of(scene_.face_row, scene_.face_file); }

void Engine::apply_stand_suffix(const std::string& suffix, int fade_ms) {
    if (suffix.empty() || !vm_ || !vm_->stand_by_suffix) return;
    // Parfait.exe 0x427080:584: @h only applies when a Face portrait (DAT_00e9b6a8) is active.
    if (profile_.generation == Generation::Parfait && scene_.face_row < 0) return;
    int ch = (scene_.face_row >= 0 && vm_->stand_char_id) ? vm_->stand_char_id(scene_.face_row) : scene_.speaker_char;
    int matched = vm_->stand_by_suffix(ch, suffix);
    if (matched < 0) return;
    scene_.face_row = matched;
    scene_.face_file.clear();
    int mch = vm_->stand_char_id ? vm_->stand_char_id(matched) : ch;
    if (mch < 0) return;
    for (auto& [slot, st] : scene_.stands) {
        if (st.row != matched && vm_->stand_char_id && vm_->stand_char_id(st.row) == mch) {
            st.row = matched;
            st.fade_ms = fade_ms;
        }
    }
}

AssetRef Engine::face_of(int row, const std::string& file) const {
    AssetRef face;
    if (!file.empty()) {
        face = find(file, {"Face"});
        if (!face.valid() && file.size() > 4 && lower_ascii(file.substr(file.size() - 4)) == ".png")
            face = find(file.substr(0, file.size() - 4) + ".bmp", {"Face"});
    }
    if (!face.valid() && stand_ && row >= 0 && row < stand_->count()) face = find(stand_->get_str(row, 2), {"Face"});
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
    j["Face"] = asset_json(face());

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
    const size_t n = static_cast<size_t>(ScreenWidth) * ScreenHeight;
    // RuleNN.fil (Majikoi): u32 width, u32 height, one threshold byte per pixel (800x600).
    if (AssetRef rref = find(name, {"System"}); rref.valid()) {
        if (auto data = read_file(rref.archive, rref.file)) {
            auto u32 = [&](size_t o) { return (*data)[o] | ((*data)[o + 1] << 8) | ((*data)[o + 2] << 16) | ((*data)[o + 3] << 24); };
            if (data->size() >= 8 + n && u32(0) == ScreenWidth && u32(4) == ScreenHeight)
                mask.assign(data->begin() + 8, data->begin() + 8 + n);
        }
    } else {
        // FadeFilterNN.fil (Aozora/Parfait): raw 800x600 bytes, no header.
        snprintf(name, sizeof(name), "FadeFilter%02d.fil", rule);
        if (AssetRef fref = find(name, {"System"}); fref.valid()) {
            if (auto fdata = read_file(fref.archive, fref.file); fdata && fdata->size() >= n)
                mask.assign(fdata->begin(), fdata->begin() + n);
        }
    }
    return rules_[rule] = mask;
}

const std::vector<uint8_t>& Engine::curtain_tile() {
    if (curtain_tile_) return *curtain_tile_;
    std::vector<uint8_t> tile;
    // A 24-bit 20x20 BMP (bottom-up unless the height is negative).
    AssetRef cref = find("CurtainFade.bmp", {"System"});
    if (auto data = cref.valid() ? read_file(cref.archive, cref.file) : std::nullopt) {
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
            if (unlock_all_ || vm_->global().seen_visuals.count(v)) seen.push_back(v);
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
    if (!bgm_) return out;
    if (profile_.generation == Generation::Parfait) {
        // Parfait 0x4084f0: no MusicMode.dat; Extra Music lists rows 0..34 of BGMInfo.dat directly.
        int n = std::min(35, bgm_->count());
        for (int r = 0; r < n; ++r) {
            Json e = Json::object();
            e["Title"] = bgm_->get_str(r, 1);
            e["BgmRow"] = r;
            out.push_back(e);
        }
        return out;
    }
    auto table = load_table("MusicMode.dat");
    if (!table) return out;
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
    if (!table && replay) table = load_table("ReplayMode.dat");
    if (!table) return out;
    if (replay && profile_.generation == Generation::Parfait) {
        // Parfait SceneInfo.dat (0x419760): 18 rows of VisualInfo IDs, each launching Replay.bin fn r.
        for (int r = 0; r < table->count(); ++r) {
            Json j = Json::object();
            j["Title"] = "Scene " + std::to_string(r + 1);
            j["File"] = "Replay.bin";
            j["Function"] = r;
            out.push_back(j);
        }
        return out;
    }
    if (!event_table_) return out;
    for (int r = 0; r < table->count(); ++r) {
        int e = table->get_int(r, 0);
        if (e < 0 || e >= event_table_->count() || event_table_->get_str(e, 4).empty()) continue;
        Json j = Json::object();
        j["Title"] = event_table_->get_str(e, 2) + "  " + event_table_->get_str(e, 1);
        j["File"] = event_table_->get_str(e, 4);
        j["Function"] = event_table_->get_int(e, 5);
        if (replay && profile_.generation == Generation::Aozora && table->columns() > 1) {
            // Aozora ReplayMode.dat (0x40B): up to 16 event IDs per row ending at -1.
            Json evs = Json::array();
            for (int c = 0; c < table->columns(); ++c) {
                int id = table->get_int(r, c);
                if (id < 0) break;
                evs.push_back(id);
            }
            j["Events"] = std::move(evs);
        }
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
    std::set<std::string> seen;
    for (const char* arc_key : {"update5", "update4", "update3", "update2", "update", "classic", "reorder", "reorder2", "script"}) {
        auto arc = archives_.find(arc_key);
        if (arc == archives_.end()) continue;
        if (arc->second.pac) {
            for (const auto& e : arc->second.pac->entries()) {
                std::string name = sjis_to_utf8(e.name);
                std::string low = lower_ascii(name);
                if (low.size() > 4 && low.substr(low.size() - 4) == ".bin" && seen.insert(low).second)
                    out.push_back(name);
            }
        }
        for (const auto& [low, path] : arc->second.loose_files) {
            if (low.size() > 4 && low.substr(low.size() - 4) == ".bin" && seen.insert(low).second)
                out.push_back(path_utf8(u8(path).filename()));
        }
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

// Thumbnail.pac holds T_<Visual file> for Majikoi/Aozora and Thum_%03d.bmp (by VisualInfo row)
// for Parfait. Falls back to the full Visual/Bg image if a thumbnail is missing.
Json Engine::visual_thumbnail(int row) const {
    if (!visual_ || row < 0 || row >= visual_->count()) return Json();
    if (profile_.generation == Generation::Parfait) {
        char buf[32];
        snprintf(buf, sizeof(buf), "Thum_%03d.bmp", row);
        if (AssetRef ref = find(buf, {"Thumbnail"}); ref.valid()) return asset_json(ref);
    }
    std::string raw = visual_->get_str(row, 9).empty() ? visual_->get_str(row, 8) : visual_->get_str(row, 9);
    std::string name = raw;
    if (auto dot = name.rfind('.'); dot != std::string::npos) name = name.substr(0, dot);
    if (AssetRef ref = find("T_" + name + ".bmp", {"Thumbnail"}); ref.valid()) return asset_json(ref);
    if (!raw.empty()) {
        if (AssetRef ref = find(raw, {"Visual", "Bg"}); ref.valid()) return asset_json(ref);
        if (AssetRef ref = find(name + ".bmp", {"Visual", "Bg"}); ref.valid()) return asset_json(ref);
        if (AssetRef ref = find(name + ".png", {"Visual", "Bg"}); ref.valid()) return asset_json(ref);
    }
    return Json();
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

std::vector<Engine::FontColorEntry> Engine::font_colors() const {
    std::vector<FontColorEntry> out;
    if (profile_.generation == Generation::Parfait) { // no FontColor.dat: 0x460450 and the config's names
        static const char* const names[10] = {"仁", "由飛", "玲愛", "明日香", "かすり", "恵麻", "里伽子", "サブキャラ", "その他", ""};
        static const int rgb[10][3] = {{8, 15, 15}, {15, 12, 12}, {15, 8, 8}, {15, 12, 8}, {10, 15, 10},
                                       {15, 15, 8}, {14, 10, 14}, {13, 15, 13}, {15, 15, 15}, {15, 15, 0}};
        for (int k = 0; k < 10; ++k) out.push_back({names[k], rgb[k][0], rgb[k][1], rgb[k][2]});
        return out;
    }
    auto table = load_table("FontColor.dat");
    if (!table || table->columns() < 4) return out;
    for (int r = 0; r < table->count(); ++r)
        out.push_back({table->get_str(r, 0), table->get_int(r, 1), table->get_int(r, 2), table->get_int(r, 3)});
    return out;
}

int Engine::char_color_group(int char_id) const {
    if (profile_.generation == Generation::Parfait) {
        // A message's colour index ([0xe9a6f8 + i × 4]): 0x407d20 writes group 7 into 7-10, 8 into 11, 9 into 12.
        if (char_id < 0 || char_id > 12) return -1;
        return char_id <= 7 ? char_id : char_id <= 10 ? 7 : char_id - 3;
    }
    auto table = load_table("Char.dat");
    if (!table || char_id < 0 || char_id >= table->count() || table->columns() < 2) return -1;
    return table->get_int(char_id, 1);
}

int Engine::global_list(int list, int index) {
    return vm_->read_global_list(list, index);
}

void Engine::set_unlock_all(bool on) {
    unlock_all_ = on;
    vm_->unlock_all = on;
    vm_->unlock_flags.clear();
    if (!on) return;
    // Verified clear/Extra/route flags from each generation's System.bin (never written to global.json).
    switch (profile_.generation) {
    case Generation::Majikoi:
        // 0..4 main heroines, 5..11 sub-routes, 12 Last Route (Agave), 13 Tutorial, 19 OP seen.
        // Flags 14..18 are transient System.bin #0 effect flags and are intentionally untouched.
        for (int f = 0; f <= 13; ++f) vm_->unlock_flags[f] = 1;
        vm_->unlock_flags[19] = 1;
        break;
    case Generation::Aozora:
        // 0..5 heroines (Rinna..Saeri), 6 Akane cleared (2), 7 Extra unlocked (1), 8 Grand Ending cleared (2).
        for (int f = 0; f <= 5; ++f) vm_->unlock_flags[f] = 1;
        vm_->unlock_flags[6] = 2;
        vm_->unlock_flags[7] = 1;
        vm_->unlock_flags[8] = 2;
        break;
    case Generation::Parfait:
        // 0..5 heroines, 6 Prologue cleared.
        for (int f = 0; f <= 6; ++f) vm_->unlock_flags[f] = 1;
        break;
    default:
        break;
    }
}

int Engine::event_character(int event_row) const {
    if (!event_table_ || event_row < 0 || event_row >= event_table_->count()) return -1;
    // Parfait EventInfo.dat: col 8 = char0 (col 7 is day); Majikoi/Aozora Event.dat: col 7 = char0.
    int col = profile_.generation == Generation::Parfait ? 8 : 7;
    if (event_table_->columns() <= col) return -1;
    return event_table_->get_int(event_row, col);
}

Json Engine::event_info(int event_row) const {
    const DatTable* t = event_table_.get();
    if (!t || event_row < 0 || event_row >= t->count()) return Json();
    auto str = [&](int c) { return c < t->columns() && t->is_string(c) ? t->get_str(event_row, c) : std::string(); };
    auto num = [&](int c) { return c < t->columns() && !t->is_string(c) ? t->get_int(event_row, c) : -1; };
    Json j = Json::object();
    j["Name"] = str(1);
    j["Kind"] = num(0);
    j["Text"] = str(2);
    j["Text2"] = str(3);
    if (profile_.generation == Generation::Parfait) {
        // Parfait EventInfo.dat (0x419760): char0 = col 8, char1 = col 9; hardcoded character/type tables (0x46b9c8).
        static const char* const kPfChars[] = {"仁", "由飛", "玲愛", "明日香", "かすり", "恵麻", "里伽子", "絣", "涼子", "美里", "その他"};
        static const char* const kPfTypes[] = {"通常イベント", "ヒロインイベント", "サブイベント", "エンディング"};
        int kind = num(0);
        std::string type = (kind >= 0 && kind < 4) ? kPfTypes[kind] : "";
        int c0 = num(8), c1 = num(9);
        if (c0 >= 0) {
            type += "（";
            if (c0 < 11) type += kPfChars[c0];
            if (c1 >= 0 && c1 < 11) { type += "，"; type += kPfChars[c1]; }
            type += "）";
        }
        j["Type"] = type;
        j["TypeColour"] = 0xffffff;
        return j;
    }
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

static const char* kVoiceArchives[] = {"Update5", "Update4", "Update3", "Update2", "Update",
                                       "Voice", "Voice2", "Voice3", "Voice4"};

AssetRef Engine::audio_file(const AudioRequest& request) const {
    auto find_audio = [&](const std::string& base, std::initializer_list<const char*> archives) -> AssetRef {
        if (base.empty()) return {};
        if (AssetRef ref = find(base + ".ogg", archives); ref.valid()) return ref;
        if (AssetRef ref = find(base + ".wav", archives); ref.valid()) return ref;
        return find(base, archives); // in case BGM table already includes extension (e.g. Parfait .wav)
    };
    switch (request.kind) {
    case AudioKind::Bgm:
    case AudioKind::Bgm2: {
        int r = bgm_table_row(request.channel);
        if (r < 0) return {};
        return find_audio(bgm_->get_str(r, 0), {"Bgm"});
    }
    case AudioKind::Se:
        return request.has_name ? find_audio(request.name, {"Se"}) : AssetRef{};
    case AudioKind::Voice:
        if (!request.has_name || request.name.empty()) return {};
        for (const char* a : kVoiceArchives)
            if (AssetRef ref = find_audio(request.name, {a}); ref.valid()) return ref;
        return {};
    case AudioKind::SystemVoice: // .ogg, else .wav (exe 0x4095d0 / 0x405010 / 0x4085f0)
        if (AssetRef ref = find_audio(request.name, {"System"}); ref.valid()) return ref;
        for (const char* a : kVoiceArchives)
            if (AssetRef ref = find_audio(request.name, {a}); ref.valid()) return ref;
        return {};
    case AudioKind::BgmVolume:
    case AudioKind::Bgm2Volume:
    case AudioKind::SeVolume:
    case AudioKind::BgmPause:
    case AudioKind::BgmResume:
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

std::string Engine::bgm_title(int row) const {
    int r = bgm_table_row(row);
    if (r < 0 || !bgm_ || !bgm_->is_string(1)) return "";
    return bgm_->get_str(r, 1);
}

float Engine::set_volumes(float bgm, float se, float voice) {
    bgm_volume_ = bgm;
    se_volume_ = se;
    voice_volume_ = voice;
    return bgm_request_volume_ * bgm_volume_ * bgm_track_factor_;
}

std::vector<std::pair<std::string, float>> Engine::active_channel_volumes() const {
    std::vector<std::pair<std::string, float>> out;
    out.emplace_back("bgm", bgm_request_volume_ * bgm_volume_ * bgm_track_factor_);
    out.emplace_back("bgm2", bgm2_request_volume_ * bgm_volume_ * bgm2_track_factor_);
    out.emplace_back("voice", voice_request_volume_ * voice_volume_);
    for (const auto& [ch, req] : se_request_volumes_)
        out.emplace_back(ch, req * se_volume_);
    return out;
}

int Engine::bgm_table_row(int row) const {
    if (!bgm_ || row < 0) return -1;
    int r = row;
    if (profile_.generation == Generation::Parfait && bgm_bank_offset_ > 0 && row < 39 &&
        row + bgm_bank_offset_ < bgm_->count())
        r = row + bgm_bank_offset_;
    return r < bgm_->count() ? r : -1;
}

// Majikoi 0x41ce60, Aozora 0x402540, Parfait 0x4055e0: all three multiply BGM amplitude by
// Bgm.dat column 3 / 100.
float Engine::bgm_track_factor(int row) const {
    int r = bgm_table_row(row);
    if (r < 0 || !bgm_ || bgm_->columns() < 4 || bgm_->is_string(3))
        return 1;
    return std::max(0, bgm_->get_int(r, 3)) / 100.0f;
}

// Turns the scene's queued audio requests into mixer commands. While skipping, voices and
// one-shot sound effects are dropped; BGM changes still apply.
void Engine::reset_audio() {
    stop_all_audio_ = false;
    bgm_row_ = -1;
    bgm2_row_ = -1;
    se_channels_.clear();
    se_request_volumes_.clear();
    voice_request_volume_ = 1;
}

Json Engine::process_audio(bool skipping, bool bgm_playing) {
    Json out = Json::array();
    auto stop = [&](const std::string& channel, int fade) {
        Json j = Json::object();
        j["Op"] = "stop";
        j["Channel"] = channel;
        j["FadeMs"] = fade;
        out.push_back(j);
    };
    auto play = [&](const std::string& channel, const AssetRef& ref, double volume, bool loop, int fade, int bgm_row = -1,
                    int pitch = 100, int voice_switch = -1, bool if_idle = false, int loop_start = 0, int start_sample = 0,
                    double start_volume = -1.0) {
        Json j = asset_json(ref);
        if (if_idle) j["IfIdle"] = true;
        if (pitch != 100) j["Pitch"] = pitch;
        if (voice_switch >= 0) j["VoiceSwitch"] = voice_switch;
        if (loop_start > 0) j["LoopStart"] = loop_start;
        if (start_sample > 0) j["StartSample"] = start_sample;
        if (start_volume >= 0.0) j["StartVolume"] = start_volume;
        j["Op"] = "play";
        j["Channel"] = channel;
        j["Volume"] = volume;
        j["Loop"] = loop;
        j["FadeMs"] = fade;
        if (bgm_row >= 0) j["BgmRow"] = bgm_row;
        out.push_back(j);
    };
    auto bgm_loop_info = [&](int row, bool& loops, int& loop_start) {
        int r = bgm_table_row(row);
        int lp = (r >= 0 && bgm_ && bgm_->columns() >= 3 && !bgm_->is_string(2)) ? bgm_->get_int(r, 2) : 0;
        if (profile_.generation == Generation::Majikoi) {
            loops = true;
            loop_start = std::max(0, lp);
        } else {
            // Aozora Bgm.dat +0x60 (0x4026b2) & Parfait BGMInfo.dat +0x80 (0x405387): <0 = one-shot, >=0 = loop sample.
            loops = (lp >= 0);
            loop_start = std::max(0, lp);
        }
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
            if (request.restart) {
                if (bgm_row_ < 0) break;
                AudioRequest again = request;
                again.channel = bgm_row_;
                again.has_name = true;
                AssetRef ref = audio_file(again);
                if (ref.valid()) {
                    bool loops = true;
                    int loop_start = 0;
                    bgm_loop_info(bgm_row_, loops, loop_start);
                    play("bgm", ref, bgm_request_volume_ * bgm_volume_ * bgm_track_factor_, loops, 0, bgm_row_, 100, -1, false, loop_start, 0);
                    bgm_playing = true;
                }
            } else if (!request.has_name) {
                stop("bgm", request.fade_ms);
                bgm_row_ = -1;
                bgm_playing = false;
            } else if (request.channel != bgm_row_ || !bgm_playing) {
                int row = request.channel;
                bool loops = true;
                int loop_start = 0;
                bgm_loop_info(row, loops, loop_start);
                bgm_request_volume_ = static_cast<float>(volume);
                bgm_track_factor_ = bgm_track_factor(row);
                AssetRef ref = audio_file(request);
                if (ref.valid()) {
                    int start_smp = (request.skip_intro && loop_start > 0) ? loop_start : 0;
                    double start_vol = (request.fade_ms > 0 && request.start_volume > 0)
                        ? (std::clamp(request.start_volume, 0, 100) / 100.0) * bgm_volume_ * bgm_track_factor_ : -1.0;
                    play("bgm", ref, volume * bgm_volume_ * bgm_track_factor_, loops, request.fade_ms, row, 100, -1, false,
                         loop_start, start_smp, start_vol);
                    // Aozora 0x41eaf0 / Parfait 0x41b980:1434: one-shot tracks do not stay in bgm_row_ (neither saved nor blocking replay).
                    bgm_row_ = loops ? row : -1;
                    bgm_playing = true;
                } else {
                    bgm_row_ = loops ? row : -1;
                }
            }
            break;
        case AudioKind::Se: {
            if (!request.has_name) {
                if (request.channel >= 0) {
                    std::string ch = "se" + std::to_string(request.channel);
                    stop(ch, request.fade_ms);
                    se_request_volumes_.erase(ch);
                } else if (request.auto_only) { // Parfait 0x065: the channel-less sounds only
                    for (int k = 0; k < 8; ++k) {
                        std::string ch = "se-auto" + std::to_string(k);
                        stop(ch, request.fade_ms);
                        se_request_volumes_.erase(ch);
                    }
                } else { // -1: every channel (exe 0x44ac80 / 0x44ad80)
                    for (const auto& name : se_channels_) stop(name, request.fade_ms);
                    se_channels_.clear();
                    se_request_volumes_.clear();
                }
                break;
            }
            if (skipping && !request.loop) break;
            std::string channel = request.channel >= 0 ? "se" + std::to_string(request.channel)
                                                       : "se-auto" + std::to_string(auto_se_channel_++ % 8);
            AssetRef ref = audio_file(request);
            if (ref.valid()) {
                double start_vol = (request.fade_ms > 0 && request.start_volume > 0)
                    ? (std::clamp(request.start_volume, 0, 100) / 100.0) * se_volume_ : -1.0;
                play(channel, ref, volume * se_volume_, request.loop, request.fade_ms, -1, request.pitch, -1,
                     request.if_idle, 0, 0, start_vol);
                se_channels_.insert(channel);
                se_request_volumes_[channel] = static_cast<float>(volume);
            }
            break;
        }
        case AudioKind::SystemVoice: { // one channel (exe object 0x640910 / Aozora 0x405010 / Parfait 0x4085f0)
            if (skipping) { stop("sysvoice", 0); break; }
            AudioRequest req = request;
            if (!req.has_name || req.name.empty()) {
                // Aozora 0x01e (CChar_00405010) & Parfait 0x01b (CConfig_PlaySystemVoice_004085f0):
                // SystemVoice<char%02d><id+1%02d>.ogg when character >= 1.
                if (sysvoice_char_ < 1) break;
                char buf[32];
                std::snprintf(buf, sizeof(buf), "SystemVoice%02d%02d", sysvoice_char_, req.channel + 1);
                req.name = buf;
                req.has_name = true;
            }
            AssetRef ref = audio_file(req);
            float vol = profile_.generation == Generation::Majikoi ? 1.0f : sysvoice_volume_;
            if (ref.valid()) play("sysvoice", ref, vol, false, 0);
            else fprintf(stderr, "[audio] %s not found\n", req.name.c_str());
            break;
        }
        case AudioKind::SystemSe: { // Aozora 0x01d (CMain_0041b220 -> CChar_00405000)
            if (skipping) break;
            Json j = Json::object();
            j["Op"] = "sysse";
            j["Id"] = request.channel;
            out.push_back(j);
            break;
        }
        case AudioKind::BgmVolume: {
            bgm_request_volume_ = static_cast<float>(volume);
            Json j = Json::object();
            j["Op"] = "setvolume";
            j["Channel"] = "bgm";
            j["Volume"] = volume * bgm_volume_ * bgm_track_factor_;
            j["FadeMs"] = request.fade_ms;
            out.push_back(j);
            break;
        }
        case AudioKind::Bgm2:
            if (request.restart) {
                if (bgm2_row_ < 0) break;
                AudioRequest again = request;
                again.channel = bgm2_row_;
                again.has_name = true;
                AssetRef ref = audio_file(again);
                if (ref.valid()) {
                    bool loops = true;
                    int loop_start = 0;
                    bgm_loop_info(bgm2_row_, loops, loop_start);
                    play("bgm2", ref, bgm2_request_volume_ * bgm_volume_ * bgm2_track_factor_, loops, 0, -1, 100, -1, false, loop_start, 0);
                }
            } else if (!request.has_name) {
                stop("bgm2", request.fade_ms);
                bgm2_row_ = -1;
            } else if (request.channel != bgm2_row_) {
                int row = request.channel;
                bool loops = true;
                int loop_start = 0;
                bgm_loop_info(row, loops, loop_start);
                bgm2_request_volume_ = static_cast<float>(volume);
                bgm2_track_factor_ = bgm_track_factor(row);
                AssetRef ref = audio_file(request);
                if (ref.valid()) {
                    int start_smp = (request.skip_intro && loop_start > 0) ? loop_start : 0;
                    double start_vol = (request.fade_ms > 0 && request.start_volume > 0)
                        ? (std::clamp(request.start_volume, 0, 100) / 100.0) * bgm_volume_ * bgm2_track_factor_ : -1.0;
                    play("bgm2", ref, volume * bgm_volume_ * bgm2_track_factor_, loops, request.fade_ms, -1, 100, -1, false,
                         loop_start, start_smp, start_vol);
                }
                bgm2_row_ = loops ? row : -1;
            }
            break;
        case AudioKind::Bgm2Volume: {
            bgm2_request_volume_ = static_cast<float>(volume);
            Json j = Json::object();
            j["Op"] = "setvolume";
            j["Channel"] = "bgm2";
            j["Volume"] = volume * bgm_volume_ * bgm2_track_factor_;
            j["FadeMs"] = request.fade_ms;
            out.push_back(j);
            break;
        }
        case AudioKind::SeVolume: {
            std::string ch = "se" + std::to_string(request.channel);
            se_request_volumes_[ch] = static_cast<float>(volume);
            Json j = Json::object();
            j["Op"] = "setvolume";
            j["Channel"] = ch;
            j["Volume"] = volume * se_volume_;
            j["FadeMs"] = request.fade_ms;
            out.push_back(j);
            break;
        }
        case AudioKind::BgmPause:
        case AudioKind::BgmResume: {
            Json j = Json::object();
            j["Op"] = (request.kind == AudioKind::BgmPause) ? "pause" : "resume";
            j["Channel"] = request.channel == 1 ? "bgm2" : "bgm";
            out.push_back(j);
            break;
        }
        case AudioKind::Voice: {
            if (skipping) { stop("voice", 0); break; }
            AssetRef ref = audio_file(request);
            // Majikoi (0x46c3b0) & Aozora (0x42fe60): Char.dat col 2 names the voice switch index (0..11 in Aozora).
            // Parfait (0x427080:764): (&DAT_00e9a63c)[char_id] where char_id 1..10 map to Config 0x102..0x10b (0xa640..0xa664).
            int sw = -1;
            if (profile_.generation == Generation::Parfait) {
                if (request.voice_char >= 1 && request.voice_char <= 10) sw = request.voice_char - 1;
            } else {
                if (!voice_switches_built_) {
                    voice_switches_built_ = true;
                    if (auto chars = load_table("Char.dat"); chars && chars->columns() >= 3 && !chars->is_string(2))
                        for (int c = 0; c < chars->count(); ++c) char_voice_switch_.push_back(chars->get_int(c, 2));
                }
                if (request.voice_char >= 0 && request.voice_char < static_cast<int>(char_voice_switch_.size()))
                    sw = char_voice_switch_[request.voice_char];
            }
            if (ref.valid()) {
                voice_request_volume_ = static_cast<float>(volume);
                play("voice", ref, volume * voice_volume_, false, 0, -1, 100, sw);
            }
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
    if (save_dir_.empty() || archives_.empty() || unlock_all_) return;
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
    } else if (profile_.generation == Generation::Parfait && scene_.in_select_map) {
        text = U"【行き先選択】"; // Parfait 0x41d730:98
    } else if (!scene_.choices.empty()) {
        if (profile_.generation == Generation::Parfait) text = U"【選択肢】"; // Parfait 0x41d730:86
        else for (const auto& c : scene_.choices) text += U"【" + utf8_to_utf32(c.text) + U"】";
    } else {
        text = utf8_to_utf32(scene_.save_caption);
    }
    // The save list shows at most System.dat column 229 (44) bytes of it (0x409ba0 counts cp932
    // bytes: the panel sizes it 16 px × 44 / 4 wide, 0x460111), cut at a whole character.
    {
        int limit = profile_.generation == Generation::Aozora ? profile_.save_comment_bytes : profile_.number(229, 44);
        int bytes = 0;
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
    vm["ParfaitChoice"] = s.parfait_choice;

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
        if (st.after.interval > 0 && st.after.p > 0) sj["Afterimage"] = afterimage_to_json(st.after);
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
    sc["SpeakerChar"] = scene_.speaker_char;
    sc["SaveChar"] = scene_.save_char;
    sc["ShakeFlags"] = scene_.shake_flags; // 0x6322e8-0x6322f0, restarted on load (0x452068)
    sc["ShakeAmp"] = scene_.shake_amp;
    sc["ShakePeriod"] = scene_.shake_period;
    {
        // The screen effects' end values: the exe keeps them in its saved block (0x632158-
        // 0x632604) and builds them again on load (0x451f40), at once.
        const ScreenView& s = scene_.screen;
        Json scr = Json::object();
        scr["zoom_x"] = s.zoom_x;
        scr["zoom_y"] = s.zoom_y;
        scr["cx"] = s.cx;
        scr["cy"] = s.cy;
        scr["yaw"] = s.yaw;
        scr["pitch"] = s.pitch;
        scr["dx"] = s.dx;
        scr["dy"] = s.dy;
        scr["bg_zoom_x"] = s.bg_zoom_x;
        scr["bg_zoom_y"] = s.bg_zoom_y;
        scr["bg_cx"] = s.bg_cx;
        scr["bg_cy"] = s.bg_cy;
        scr["white"] = s.white;
        scr["darken"] = s.darken;
        scr["roll"] = s.roll;
        scr["bg_value"] = s.bg_value;
        scr["legacy_brightness"] = s.legacy_brightness;
        scr["mul_r"] = s.mul_r;
        scr["mul_g"] = s.mul_g;
        scr["mul_b"] = s.mul_b;
        scr["add_r"] = s.add_r;
        scr["add_g"] = s.add_g;
        scr["add_b"] = s.add_b;
        scr["bg_blit"] = s.bg_blit;
        scr["wave_amp"] = s.wave_amp;
        scr["wave_freq"] = s.wave_freq;
        scr["wave_speed"] = s.wave_speed;
        scr["vwave_amp"] = s.vwave_amp;
        scr["vwave_freq"] = s.vwave_freq;
        scr["vwave_speed"] = s.vwave_speed;
        scr["blur_pattern"] = s.blur_pattern;
        scr["blur_strength"] = s.blur_strength;
        scr["blur_distance"] = s.blur_distance;
        scr["blur_copies"] = s.blur_copies;
        scr["trail_alpha"] = s.trail_alpha;
        scr["trail_zoom"] = s.trail_zoom;
        scr["trail_speed"] = s.trail_speed;
        scr["trail_angle"] = s.trail_angle;
        sc["Screen"] = scr;
        // Looping sounds (0x44aa00: 0x62f438 + channel × 0x50), started again on load.
        Json loops = Json::object();
        for (const auto& [ch, l] : scene_.looping_se) {
            Json j = Json::object();
            j["Name"] = l.first;
            j["Volume"] = l.second;
            loops[std::to_string(ch)] = j;
        }
        sc["LoopingSe"] = loops;
    }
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
    sc["EventId"] = scene_.event_id;
    sc["BackgroundSpot"] = scene_.background_spot;
    if (!scene_.bg_overlays.empty()) {
        Json ovs = Json::array();
        for (const auto& ov : scene_.bg_overlays) {
            Json o = Json::object();
            o["File"] = ov.file;
            o["X"] = ov.x;
            o["Y"] = ov.y;
            ovs.push_back(std::move(o));
        }
        sc["BgOverlays"] = std::move(ovs);
    }
    if (!scene_.particle_sets.empty()) {
        Json psets = Json::array();
        for (const auto& [slot, ps] : scene_.particle_sets) {
            Json p = Json::object();
            p["Slot"] = slot;
            p["File"] = ps.file;
            p["AnimMin"] = ps.anim_min; p["AnimMax"] = ps.anim_max; p["Flags"] = ps.flags;
            p["IntMin"] = ps.interval_min; p["IntMax"] = ps.interval_max;
            Json alive = Json::array(), spawn = Json::array(), vel = Json::array(), scale = Json::array(), spin = Json::array();
            for (int k = 0; k < 4; ++k) {
                alive.push_back(ps.alive[k]);
                spawn.push_back(ps.spawn[k]);
                vel.push_back(ps.vel_to[k]);
                scale.push_back(ps.scale[k]);
            }
            spin.push_back(ps.spin_to[0]); spin.push_back(ps.spin_to[1]);
            p["Alive"] = std::move(alive); p["Spawn"] = std::move(spawn);
            p["Vel"] = std::move(vel); p["Scale"] = std::move(scale); p["Spin"] = std::move(spin);
            p["RotMin"] = ps.rot_min; p["RotMax"] = ps.rot_max;
            p["Blit"] = ps.blit; p["Value"] = ps.value;
            psets.push_back(std::move(p));
        }
        sc["ParticleSets"] = std::move(psets);
    }
    sc["DateMonth"] = scene_.date_month;
    sc["DateDay"] = scene_.date_day;
    sc["DateWeekday"] = scene_.date_weekday;
    sc["DayWindowVisible"] = scene_.day_window_visible; // Parfait CMain_ReadSaveSlot 0x41dbd0:390
    sc["InSelectMap"] = scene_.in_select_map;
    sc["MenuArg"] = scene_.menu_arg;
    if (!scene_.parfait_map_slots.empty()) {
        Json slots = Json::array();
        for (const auto& ms : scene_.parfait_map_slots) {
            Json j = Json::object();
            j["SlotEvent"] = ms.slot_event;
            j["DisplayEvent"] = ms.display_event;
            j["ResultValue"] = ms.result_value;
            j["Char0"] = ms.char0;
            j["Char1"] = ms.char1;
            j["Enabled"] = ms.enabled;
            j["Seen"] = ms.seen;
            j["Title"] = ms.title;
            slots.push_back(std::move(j));
        }
        sc["ParfaitMapSlots"] = std::move(slots);
    }
    if (!scene_.parfait_effects.empty()) {
        Json pfx = Json::array();
        for (const auto& [slot, fx] : scene_.parfait_effects) {
            Json e = Json::object();
            e["Slot"] = fx.slot;
            e["Type"] = fx.type;
            Json a = Json::array();
            for (int k = 0; k < 8; ++k) a.push_back(fx.args[k]);
            e["Args"] = std::move(a);
            pfx.push_back(std::move(e));
        }
        sc["ParfaitEffects"] = std::move(pfx);
    }

    Json save = Json::object();
    save["Version"] = 1;
    save["Time"] = now_iso();
    save["Summary"] = utf32_to_utf8(text);
    // Majikoi: scene_.save_char (0x016). Aozora (0x422860:7984): speaker_char when window open else System.dat +0x8c8 (13).
    // Parfait (0x41d730:60-113): speaker_char when window open else 0xb (11 = white).
    int font_col = scene_.save_char;
    if (profile_.generation == Generation::Aozora)
        font_col = (scene_.window_visible && !scene_.message.text.empty()) ? scene_.speaker_char : profile_.default_save_font_color;
    else if (profile_.generation == Generation::Parfait)
        font_col = (scene_.window_visible && !scene_.message.text.empty()) ? scene_.speaker_char : 0xb;
    save["FontColor"] = font_col;
    save["EventId"] = scene_.event_id;
    if (profile_.generation == Generation::Parfait) {
        auto rit = s.sys_vars.find(19); // Parfait DAT_00e994fc = sys_vars[19] (route id, 0x41d730:74)
        save["RouteId"] = rit != s.sys_vars.end() ? rit->second : 0;
    }
    save["AtChoice"] = at_choice;
    save["BgmRow"] = bgm_row_;
    save["BgmVolume"] = static_cast<int>(bgm_request_volume_ * 100 + 0.5);
    save["Bgm2Row"] = bgm2_row_; // [0x6322cc] / [0x6322d0]
    save["Bgm2Volume"] = static_cast<int>(bgm2_request_volume_ * 100 + 0.5);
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
    s.parfait_choice = v["ParfaitChoice"].as_int();
    if (!vm_->restore(s)) return false;

    stop_all_audio_ = true;
    bgm_row_ = -1;
    bgm2_row_ = -1;
    se_channels_.clear();
    se_request_volumes_.clear();
    voice_request_volume_ = 1;
    const Json& sc = save["Scene"];
    scene_.reset();
    scene_.background_row = sc["BackgroundRow"].as_int(-1);
    if (sc.has("BackgroundEffect")) scene_.background_effect = effect_from_json(sc["BackgroundEffect"]);
    for (const auto& st : sc["Stands"].items()) {
        // Parfait 0x41dbd0:358 / Aozora / Majikoi: restored stands appear immediately (fade_ms = 0, not replayed).
        StandState state{st["Row"].as_int(), st["Slot"].as_int(), 0, st["Opacity"].as_double(1),
                         st.has("Effect") ? effect_from_json(st["Effect"]) : ImageEffect{}};
        if (st.has("Pulse")) state.pulse = pulse_from_json(st["Pulse"]);
        state.depth = st["Depth"].as_int(100);
        state.blit = st["Blit"].as_int(0x80);
        if (st.has("Wave")) state.wave = wave_from_json(st["Wave"]);
        if (st.has("Afterimage")) state.after = afterimage_from_json(st["Afterimage"]);
        scene_.stands[state.slot] = state;
    }
    for (const auto& [slot, o] : sc["StandOffsets"].members())
        scene_.stand_offsets[key_int(slot)] = StandOffset{o["X"].as_int(), o["Y"].as_int(), 0, o["Easing"].as_int()};
    for (const auto& [id, l] : sc["Images"].members()) {
        ImageLayer layer = layer_from_json(l);
        layer.fade_ms = 0;
        layer.move_ms = 0;
        layer.turn_ms = 0;
        layer.rotate_ms = 0;
        layer.scale_ms = 0;
        if (layer.shake_endless) { // as 0x05b (layer, 0, flags, amplitude, period) again
            StandShake sh{key_int(id), 0, layer.shake_flags, layer.shake_amp, std::max(16, time_ms(layer.shake_period))};
            sh.exe_model = true;
            sh.frames = 0, sh.flags = layer.shake_flags, sh.amp = layer.shake_amp;
            sh.period_frames = std::max(1, layer.shake_period == 1 ? 1 : (layer.shake_period & 0xffff) * 3 / 5);
            scene_.layer_shakes.push_back(sh);
        }
        scene_.images[key_int(id)] = layer;
    }
    scene_.window_visible = sc["WindowVisible"].as_bool();
    scene_.window_plain = sc["WindowPlain"].as_bool();
    scene_.speaker = sc["Speaker"].as_string();
    scene_.speaker_char = sc["SpeakerChar"].as_int(-1);
    scene_.save_char = sc["SaveChar"].as_int(-1);
    scene_.shake_flags = sc["ShakeFlags"].as_int(0);
    scene_.shake_amp = sc["ShakeAmp"].as_int(0);
    scene_.shake_period = sc["ShakePeriod"].as_int(0);
    if (!sc["Screen"].is_null()) {
        ScreenView s;
        const Json& scr = sc["Screen"];
        s.zoom_x = scr["zoom_x"].as_double(s.zoom_x);
        s.zoom_y = scr["zoom_y"].as_double(s.zoom_y);
        s.cx = scr["cx"].as_double(s.cx);
        s.cy = scr["cy"].as_double(s.cy);
        s.yaw = scr["yaw"].as_double(s.yaw);
        s.pitch = scr["pitch"].as_double(s.pitch);
        s.dx = scr["dx"].as_double(s.dx);
        s.dy = scr["dy"].as_double(s.dy);
        s.bg_zoom_x = scr["bg_zoom_x"].as_double(s.bg_zoom_x);
        s.bg_zoom_y = scr["bg_zoom_y"].as_double(s.bg_zoom_y);
        s.bg_cx = scr["bg_cx"].as_double(s.bg_cx);
        s.bg_cy = scr["bg_cy"].as_double(s.bg_cy);
        s.white = scr["white"].as_double(s.white);
        s.darken = scr["darken"].as_double(s.darken);
        s.roll = scr["roll"].as_double(s.roll);
        s.bg_value = scr["bg_value"].as_double(s.bg_value);
        s.legacy_brightness = scr["legacy_brightness"].as_double(s.legacy_brightness);
        s.mul_r = scr["mul_r"].as_int(s.mul_r);
        s.mul_g = scr["mul_g"].as_int(s.mul_g);
        s.mul_b = scr["mul_b"].as_int(s.mul_b);
        s.add_r = scr["add_r"].as_int(s.add_r);
        s.add_g = scr["add_g"].as_int(s.add_g);
        s.add_b = scr["add_b"].as_int(s.add_b);
        s.bg_blit = scr["bg_blit"].as_int(s.bg_blit);
        s.wave_amp = scr["wave_amp"].as_int(s.wave_amp);
        s.wave_freq = scr["wave_freq"].as_int(s.wave_freq);
        s.wave_speed = scr["wave_speed"].as_int(s.wave_speed);
        s.vwave_amp = scr["vwave_amp"].as_int(s.vwave_amp);
        s.vwave_freq = scr["vwave_freq"].as_int(s.vwave_freq);
        s.vwave_speed = scr["vwave_speed"].as_int(s.vwave_speed);
        s.blur_pattern = scr["blur_pattern"].as_int(s.blur_pattern);
        s.blur_strength = scr["blur_strength"].as_int(s.blur_strength);
        s.blur_distance = scr["blur_distance"].as_int(s.blur_distance);
        s.blur_copies = scr["blur_copies"].as_int(s.blur_copies);
        s.trail_alpha = scr["trail_alpha"].as_int(s.trail_alpha);
        s.trail_zoom = scr["trail_zoom"].as_int(s.trail_zoom);
        s.trail_speed = scr["trail_speed"].as_int(s.trail_speed);
        s.trail_angle = scr["trail_angle"].as_int(s.trail_angle);
        scene_.screen = s; // every *_ms 0: put in place at once
    }
    scene_.looping_se.clear();
    for (const auto& [ch, l] : sc["LoopingSe"].members())
        scene_.looping_se[std::stoi(ch)] = {l["Name"].as_string(), l["Volume"].as_int(100)};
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
    // 0x451f40: with a background and the flag set the screen comes back closed, else open.
    scene_.screen_covered = scene_.curtain_closed && sc["BackgroundRow"].as_int(-1) >= 0;
    scene_.curtain_color = static_cast<uint32_t>(sc["CurtainColor"].as_int());
    scene_.no_fast_forward = sc["NoFastForward"].as_bool();
    scene_.skip_jump = sc["SkipJump"].as_bool();
    scene_.all_text_read = sc["AllTextRead"].as_bool();
    scene_.save_caption = sc["SaveCaption"].as_string();
    scene_.event_id = sc["EventId"].as_int(-1);
    scene_.background_spot = sc["BackgroundSpot"].as_int(0);
    scene_.bg_overlays.clear();
    if (const Json& ovs = sc["BgOverlays"]; ovs.is_array()) {
        for (const auto& o : ovs.items())
            scene_.bg_overlays.push_back({o["File"].as_string(), o["X"].as_int(), o["Y"].as_int()});
    }
    scene_.particle_sets.clear();
    if (const Json& psets = sc["ParticleSets"]; psets.is_array()) {
        for (const auto& p : psets.items()) {
            SceneState::ParticleSet ps;
            ps.file = p["File"].as_string();
            ps.anim_min = p["AnimMin"].as_int(); ps.anim_max = p["AnimMax"].as_int(); ps.flags = p["Flags"].as_int();
            ps.interval_min = p["IntMin"].as_int(-1); ps.interval_max = p["IntMax"].as_int(-1);
            ps.interval_serial = 1;
            for (int k = 0; k < 4; ++k) {
                if (p["Alive"].is_array() && k < static_cast<int>(p["Alive"].size())) ps.alive[k] = p["Alive"][k].as_int();
                if (p["Spawn"].is_array() && k < static_cast<int>(p["Spawn"].size())) ps.spawn[k] = p["Spawn"][k].as_int();
                if (p["Vel"].is_array() && k < static_cast<int>(p["Vel"].size())) ps.vel_to[k] = p["Vel"][k].as_int();
                if (p["Scale"].is_array() && k < static_cast<int>(p["Scale"].size())) ps.scale[k] = p["Scale"][k].as_int(0x100);
            }
            if (p["Spin"].is_array() && p["Spin"].size() >= 2) {
                ps.spin_to[0] = p["Spin"][0].as_int();
                ps.spin_to[1] = p["Spin"][1].as_int();
            }
            ps.vel_serial = ps.spin_serial = ps.fade_serial = 1;
            ps.rot_min = p["RotMin"].as_int(); ps.rot_max = p["RotMax"].as_int();
            ps.blit = p["Blit"].as_int(); ps.value = p["Value"].as_int();
            ps.serial = ++scene_.particle_serial;
            scene_.particle_sets[p["Slot"].as_int()] = std::move(ps);
        }
    }
    scene_.date_month = sc["DateMonth"].as_int();
    scene_.date_day = sc["DateDay"].as_int();
    scene_.date_weekday = sc["DateWeekday"].as_int();
    scene_.day_window_visible = sc["DayWindowVisible"].as_bool();
    scene_.in_select_map = sc["InSelectMap"].as_bool();
    scene_.menu_arg = sc["MenuArg"].as_int();
    scene_.parfait_map_slots.clear();
    if (const Json& slots = sc["ParfaitMapSlots"]; slots.is_array()) {
        for (const auto& j : slots.items()) {
            SceneState::ParfaitMapSlot ms;
            ms.slot_event = j["SlotEvent"].as_int(-1);
            ms.display_event = j["DisplayEvent"].as_int(-1);
            ms.result_value = j["ResultValue"].as_int();
            ms.char0 = j["Char0"].as_int(-1);
            ms.char1 = j["Char1"].as_int(-1);
            ms.enabled = j["Enabled"].as_bool();
            ms.seen = j["Seen"].as_bool();
            ms.title = j["Title"].as_string();
            scene_.parfait_map_slots.push_back(std::move(ms));
        }
    }
    scene_.parfait_effects.clear();
    if (const Json& pfx = sc["ParfaitEffects"]; pfx.is_array()) {
        for (const auto& e : pfx.items()) {
            SceneState::ParfaitEffect fx;
            fx.slot = e["Slot"].as_int();
            fx.type = e["Type"].as_int();
            if (e["Args"].is_array()) {
                const auto& a = e["Args"].items();
                for (size_t k = 0; k < 8 && k < a.size(); ++k) fx.args[k] = a[k].as_int(-1);
            }
            fx.serial = ++scene_.parfait_effect_serial;
            scene_.parfait_effects[fx.slot] = fx;
        }
    }

    // Both BGMs again at their script volumes (0x6322bc-0x6322d8), each with a fade time of 0x32
    // (0x451f40: 50 units = 30 frames, through 0x4090f0 / 0x409240), and the looping sounds.
    const int restore_fade = time_ms(0x32);
    int bgm = save["BgmRow"].as_int(-1);
    if (bgm >= 0)
        scene_.pending_audio.push_back({AudioKind::Bgm, bgm, true, "", save["BgmVolume"].as_int(100), false, restore_fade});
    int bgm2 = save["Bgm2Row"].as_int(-1);
    if (bgm2 >= 0)
        scene_.pending_audio.push_back({AudioKind::Bgm2, bgm2, true, "", save["Bgm2Volume"].as_int(100), true, restore_fade});
    // Aozora 0x423570:8712 restores looping SE with 30-frame (0x32 = 500 ms) fade-in.
    int se_restore_fade = profile_.generation == Generation::Aozora ? restore_fade : 0;
    for (const auto& [ch, l] : scene_.looping_se)
        scene_.pending_audio.push_back({AudioKind::Se, ch, true, l.first, l.second, true, se_restore_fade});
    return true;
}

bool Engine::save_to(int slot, bool at_choice, const std::vector<Json>* undo_stack) {
    Json save = capture(at_choice);
    if (save.is_null()) return false;
    if (undo_stack && !undo_stack->empty()) {
        // Aozora CMain_00422860:8154: save up to 3 most recent choice-undo snapshots alongside the slot.
        Json arr = Json::array();
        size_t start = undo_stack->size() > 3 ? undo_stack->size() - 3 : 0;
        for (size_t i = start; i < undo_stack->size(); ++i) arr.push_back((*undo_stack)[i]);
        save["UndoStack"] = std::move(arr);
    }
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
    if (save["Scene"].is_object()) { // the story's date at the save (Parfait's slots show it)
        info["DateMonth"] = save["Scene"]["DateMonth"];
        info["DateDay"] = save["Scene"]["DateDay"];
    }
    info["Summary"] = save["Summary"];
    info["Caption"] = save["Scene"].is_object() ? save["Scene"]["SaveCaption"] : Json("");
    int ev_id = save.has("EventId") ? save["EventId"].as_int(-1)
              : (save["Scene"].is_object() ? save["Scene"]["EventId"].as_int(-1) : -1);
    info["EventId"] = ev_id;
    if (save.has("RouteId")) info["RouteId"] = save["RouteId"];
    if (ev_id >= 0 && event_table_ && ev_id < event_table_->count() && event_table_->columns() > 1)
        info["EventTitle"] = event_table_->get_str(ev_id, 1);
    info["FontColor"] = save["FontColor"];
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
    save["FontColor"] = -1; // 0x453439: edited comment resets FontColor to -1 (default colour 7)
    return write_text_file(slot_path(slot), save.dump());
}

bool Engine::load_from(int slot, std::vector<Json>* undo_stack) {
    auto text = read_text_file(slot_path(slot));
    if (!text) return false;
    bool ok = false;
    Json save = Json::parse(*text, &ok);
    if (!ok || !restore(save)) return false;
    if (undo_stack) {
        undo_stack->clear();
        if (const Json& arr = save["UndoStack"]; arr.is_array()) {
            for (const auto& item : arr.items()) undo_stack->push_back(item);
        }
    }
    return true;
}

} // namespace nexas
