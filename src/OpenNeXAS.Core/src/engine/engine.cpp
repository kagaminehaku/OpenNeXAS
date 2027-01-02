#include "baldr_battle.h"
#include "engine/engine_internal.h"
#include "baldr_dive1.h"
#include "baldr_kin.h"
#include "fossette.h"
#include "platinum.h"
#include "force.h"
#include "parfait_remake.h"
#include "material_brave.h"
#include "sakahari.h"

#include "text.h"
#include "text_layout.h"
#include <iterator>

#include <utility>
#include <zlib.h>

#include <random>

namespace nexas {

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
    vm_->stand_face_file = [this](int row) {
        return stand_ && row >= 0 && row < stand_->count() ? stand_->get_str(row, 2) : std::string();
    };
    vm_->stand_char_id = [this](int row) -> int {
        if (!stand_ || row < 0 || row >= stand_->count()) return -1;
        return stand_->get_int(row, 0);
    };
    // 0x423030 over the ranges the init builds (0x4290-0x4338): for each Char.dat row (the
    // speaker), each of columns 3-10 that holds a Stand.dat row gives the run of rows around it
    // with the same Stand.dat column 0; the first range holding the row names its speaker.
    vm_->stand_exit_slot = [this](int slot) {
        if (slot >= kPlaneStep) slot %= kPlaneStep;
        return profile_.is_majikoi_family() && stand_pos_ && slot >= 0 && slot < stand_pos_->count() &&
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
    vm_->file_exists = [this](const std::string& name) { // in any archive
        const std::string key = lower_ascii(name);
        return std::any_of(archives_.begin(), archives_.end(),
                           [&](const auto& a) { return a.second.by_name.count(key) || a.second.loose_files.count(key); });
    };
    vm_->layer_size = [this](const ImageLayer& layer) { return layer_size(layer); };
    vm_->layer_box = [this](const ImageLayer& layer) { return layer_box(layer); };
    vm_->font_colour = [this](int row, int channel) {
        const auto colours = font_colors();
        if (row < 0 || row >= static_cast<int>(colours.size())) return 0;
        const FontColorEntry& c = colours[static_cast<size_t>(row)];
        return channel == 0 ? c.r : channel == 1 ? c.g : c.b;
    };
    vm_->stand_box = [this](int slot) {
        for (const auto& [s, layer] : stands()) {
            if (s != slot) continue;
            auto box = layer_box(layer);
            box[0] += layer.x, box[1] += layer.y;
            return box;
        }
        return std::array<int, 4>{};
    };
    vm_->file_crc = [this](const std::string& name, int kind) -> uint32_t {
        if (kind == 1) return files().crc(name);
        AssetRef ref = kind == 0 ? find(name, {}) : AssetRef{}; // 2 / 3 (Save, ScreenShot folders): no script asks
        auto data = ref.valid() ? read_file(ref.archive, ref.file) : std::nullopt;
        return data ? static_cast<uint32_t>(crc32(0, data->data(), static_cast<uInt>(data->size()))) : 0;
    };
    vm_->stand_place = [this](int slot, int& x, int& y) { return stand_place(slot, x, y); };
    vm_->load_script_table = [this](const std::string& name) -> std::shared_ptr<DatTable> { // as the game has it, no column moved
        const AssetRef ref = find(name, {"Config"});
        auto data = ref.valid() ? read_file(ref.archive, ref.file) : std::nullopt;
        return data ? DatTable::parse(data->data(), data->size()) : nullptr;
    };
    vm_->animation_count = [this](const std::string& file) {
        const SpmFile* spm = load_spm(file);
        return spm ? static_cast<int>(spm->animations.size()) : 0;
    };
    vm_->background_size = [this]() -> std::pair<int, int> {
        int w = 0, h = 0;
        if (visual_ && scene_.background_row >= 0 && scene_.background_row < visual_->count())
            size_of(find(visual_->get_str(scene_.background_row, 8), {"Visual", "Bg", "System"}), w, h);
        return {w, h};
    };
    // Rows of up to 16 names for each character of SystemVoice.dat (the first ones are empty).
    vm_->system_voice_file = [this](int kind, int character) {
        std::vector<std::string> names;
        auto table = load_table("SystemVoiceFileName.dat");
        const int lines = profile_.system_voice_lines;
        if (!table || kind < 0 || kind >= lines) return std::string();
        if (character == -1) character = system_voice_character_;
        if (character == -1) return std::string(); // nobody; -2: any of them
        for (int r = kind; r < table->count(); r += lines)
            for (int c = 0; (character < 0 || r / lines == character) && c < table->columns(); ++c)
                if (!table->get_str(r, c).empty()) names.push_back(table->get_str(r, c));
        return names.empty() ? std::string() : names[std::random_device{}() % names.size()];
    };
    vm_->program_file = [this](int index) { return files().program(index); };
    vm_->program_code = [this] { return &files().code(); };
}

GameFiles& Engine::files() {
    if (!files_) files_ = std::make_unique<GameFiles>(game_dir_, profile_, load_program(profile_.boot_script));
    return *files_;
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

bool Engine::open(const std::string& game_dir, const std::string& save_dir, const std::string& part) {
    close();
    game_dir_ = game_dir;
    save_dir_ = save_dir;

    std::string sys_arc = GameProfile::resolve_part_archive(game_dir, part);
    if (sys_arc == "__invalid_part__") return false;
    const auto copy = GameProfile::copy_archives(game_dir, sys_arc); // a game and its translation in one folder
    if (!copy.empty()) sys_arc.clear();

    std::error_code ec;
    auto mount_pac = [&](const fs::path& p, const std::string& name = {}) {
        auto pac = PacArchive::open(path_utf8(p));
        if (!pac) {
            fprintf(stderr, "[engine] cannot open %s\n", path_utf8(p.filename()).c_str());
            return;
        }
        Archive arc;
        arc.pac = std::move(pac);
        for (const auto& e : arc.pac->entries())
            arc.by_name.emplace(lower_ascii(e.file_name()), Archive::Entry{arc.pac.get(), &e});
        archives_[name.empty() ? lower_ascii(path_utf8(p.stem())) : name] = std::move(arc);
    };
    // Baldr Sky Dive2 (Steam): Dive1/Visual.pac and Dive1/Voice.pac overlay the root archives.
    // Root Dive2 exe: .rdata VA 0x7039cc/0x703a9c "Visual.pac"/"Voice.pac",
    // VA 0x719620/0x71962c next to VA 0x7195fc "Software\GIGA\BALDRSKY" and VA 0x719614
    // "DIRECTORY"; its .patch imports BaldrUtil.dll!InitDive1 at VA 0xbc1268. InitDive1
    // (BaldrUtil.dll VA 0x100039f0) builds <cwd>\Dive1\ (GetCurrentDirectoryW at 0x10003a14,
    // L"\Dive1\" at 0x100068cc) and writes it to DIRECTORY (RegSetValueExW at 0x10003abf).
    // Dive1 0x5b73a0..0x5b73c9 builds the local PAC path and mounts it via 0x6ba050.
    auto mount_dive1 = [&](const fs::path& folder) {
        for (const auto& f : fs::directory_iterator(folder, ec)) {
            if (!f.is_regular_file(ec)) continue;
            std::string stem = lower_ascii(path_utf8(f.path().stem()));
            if (lower_ascii(path_utf8(f.path().extension())) != ".pac" || (stem != "visual" && stem != "voice")) continue;
            auto pac = PacArchive::open(path_utf8(f.path()));
            if (!pac) {
                fprintf(stderr, "[engine] cannot open %s\n", path_utf8(f.path()).c_str());
                continue;
            }
            Archive& arc = archives_[stem];
            arc.extra_pacs.push_back(std::move(pac));
            PacArchive* extra = arc.extra_pacs.back().get();
            for (const auto& e : extra->entries())
                arc.by_name.emplace(lower_ascii(e.file_name()), Archive::Entry{extra, &e});
        }
    };
    fs::path dive1;

    if (!sys_arc.empty()) {
        // Multi-game folder: detect the chosen part's profile first, then mount only the archives
        // named by its System.dat / PackList.dat (plus its own System.dat archive).
        std::map<std::string, fs::path> disk_pacs;
        for (const auto& entry : fs::directory_iterator(u8(game_dir), ec)) {
            if (!entry.is_regular_file(ec)) continue;
            if (lower_ascii(path_utf8(entry.path().extension())) != ".pac") continue;
            disk_pacs[lower_ascii(path_utf8(entry.path().stem()))] = entry.path();
        }
        auto sys_it = disk_pacs.find(lower_ascii(sys_arc));
        if (sys_it == disk_pacs.end()) return false;
        mount_pac(sys_it->second);
        // EXE A-1 0x48b450: read System.dat / PackList.dat from Config (<part>.pac) first, then mount
        // only this part's patch_archives (if present on disk) and reload System.dat / PackList.dat.
        profile_ = GameProfile::detect(game_dir, [this](const std::string& n) { return read_any(n); }, {sys_arc}, sys_arc);
        bool mounted_patch = false;
        for (const std::string& patch : profile_.patch_archives) {
            auto dit = disk_pacs.find(lower_ascii(patch));
            if (dit != disk_pacs.end()) {
                mount_pac(dit->second);
                mounted_patch = true;
            }
        }
        if (mounted_patch)
            profile_ = GameProfile::detect(game_dir, [this](const std::string& n) { return read_any(n); }, {sys_arc}, sys_arc);
        // Keep only sys_arc and the archives named in profile_.archive_order.
        std::set<std::string> allowed = {lower_ascii(sys_arc)};
        for (const auto& a : profile_.archive_order) allowed.insert(lower_ascii(a));
        for (auto it = archives_.begin(); it != archives_.end();) {
            if (!allowed.count(it->first)) it = archives_.erase(it);
            else ++it;
        }
        for (const auto& low : allowed) {
            if (!archives_.count(low)) {
                auto dit = disk_pacs.find(low);
                if (dit != disk_pacs.end()) mount_pac(dit->second);
            }
        }
        for (const auto& entry : fs::directory_iterator(u8(game_dir), ec)) {
            if (!entry.is_directory(ec)) continue;
            std::string key = lower_ascii(path_utf8(entry.path().filename()));
            if (key.empty() || key == "save" || key == "screenshot" || !allowed.count(key)) continue;
            Archive& arc = archives_[key];
            for (const auto& f : fs::recursive_directory_iterator(entry.path(), ec)) {
                if (!f.is_regular_file(ec)) continue;
                std::string fname = lower_ascii(path_utf8(f.path().filename()));
                if (!arc.by_name.count(fname)) arc.loose_files.emplace(fname, path_utf8(f.path()));
            }
            if (arc.by_name.empty() && arc.loose_files.empty()) archives_.erase(key);
        }
        if (archives_.empty()) return false;
    } else {
        for (const auto& [name, path] : copy) mount_pac(u8(path), name);
        for (const auto& entry : fs::directory_iterator(u8(game_dir), ec)) {
            if (!copy.empty() || !entry.is_regular_file(ec)) continue;
            std::string ext = lower_ascii(path_utf8(entry.path().extension()));
            if (ext != ".pac") continue;
            mount_pac(entry.path());
        }
        // CPack::MountDirectory (Aozora 0x437ef0): loose directories (e.g. Update/, Script/, Config/) act as fallback archives.
        for (const auto& entry : fs::directory_iterator(u8(game_dir), ec)) {
            if (!entry.is_directory(ec)) continue;
            std::string key = lower_ascii(path_utf8(entry.path().filename()));
            if (key == "dive1") dive1 = entry.path();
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
        const fs::path sold_dive1 = profile_.baldr_2009 && !profile_.is_baldr_dive1() ? find_baldr_dive1(u8(game_dir)) : fs::path();
        vm_->baldr_dive1_installed = !sold_dive1.empty();
        if (dive1.empty()) dive1 = sold_dive1;
        if (profile_.is_baldr_sky() && !dive1.empty()) mount_dive1(dive1);
    }
    ScreenSize::set(profile_.width, profile_.height);
    program_text_ = profile_.generation == Generation::Majikoi && !profile_.exe.empty()
                        ? ProgramText(path_utf8(u8(game_dir) / u8(profile_.exe))) : ProgramText();
    set_latin_font(program_text_.latin());
    // Parfait 0x40 (64), Aozora 0x41a890:2163 (100), Majikoi (200).
    SceneState::HistoryLimit = profile_.rules.history_limit;
    {
        std::vector<CharSize> groups;
        if (profile_.generation == Generation::Majikoi && !profile_.is_fossette()) {
            for (int h = 0; h < 15; ++h)
                groups.push_back(CharSize{profile_.number(420 + 4 * h, 0), profile_.number(421 + 4 * h, 0)});
            // BALDR SKY shares Majikoi's message syntax except @iNN: Dive1 0x5e35d0 dispatches
            // 'i' to 0x5e37fa, which selects a packed RGB entry from 0x9d3810 and emits no text.
            MessageText::set_dialect(profile_.is_baldr_sky() ? MessageText::Dialect::Baldr
                                                             : MessageText::Dialect::Majikoi);
        } else if (profile_.generation == Generation::MajikoiS) {
            // Verified against System.dat cols 642..701 (stride 4, 1-based @s index matches Majikoi 1 cols 424..479).
            groups.push_back(CharSize{0, 0});
            for (int h = 1; h < 15; ++h)
                groups.push_back(CharSize{profile_.number(638 + 4 * h, 0), profile_.number(639 + 4 * h, 0)});
            MessageText::set_dialect(MessageText::Dialect::MajikoiS);
        } else if (profile_.generation == Generation::MajikoiA) {
            // DATA: Majikoi A font groups sit at cols 609..668 (-33 shift from S cols 642..701).
            groups.push_back(CharSize{0, 0});
            for (int h = 1; h < 15; ++h)
                groups.push_back(CharSize{profile_.number(605 + 4 * h, 0), profile_.number(606 + 4 * h, 0)});
            MessageText::set_dialect(MessageText::Dialect::MajikoiS);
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
    vm_->generation = profile_.has_aozora_scene() ? Generation::Aozora : profile_.generation;
    vm_->fossette = profile_.is_fossette();
    vm_->platinum = profile_.is_platinum();
    if ((vm_->force = profile_.is_force())) {
        MessageText::set_dialect(MessageText::ForceDialect);
        vm_->item_name = [this](int item) { // DATA: rows of 292 bytes, the name at 4
            const auto table = read_any("ItemInfo.dat");
            std::string name;
            for (size_t i = static_cast<size_t>(item) * 292 + 4; item >= 0 && table && i < table->size() && (*table)[i]; ++i) name += static_cast<char>((*table)[i]);
            return sjis_to_utf8(name);
        };
        vm_->chapter_name = [this](int chapter) { // rows of 156 bytes: what the chapter is called at 36, its title at 68
            const auto table = read_any("ChapterFlowInfo.dat");
            auto cell = [&](size_t at, size_t size) {
                std::string s;
                for (size_t i = at; table && i < std::min(table->size(), at + size) && (*table)[i]; ++i) s += static_cast<char>((*table)[i]);
                return sjis_to_utf8(s);
            };
            const size_t row = static_cast<size_t>(std::max(0, chapter)) * 156;
            return cell(row + 36, 16) + "　" + cell(row + 68, 32);
        };
    }
    if (vm_->platinum) vm_->name_hero(platinum::Surname, platinum::GivenName);
    vm_->jumps_keep_calls = profile_.is_parfait_remake();
    vm_->baldr_sky = profile_.uses_baldr_steam_builtins();
    if (profile_.is_read_as_dive2()) vm_->baldr_sky = true; // its scripts are loaded with Dive2's numbers
    vm_->baldr_2009 = profile_.baldr_2009;
    vm_->string_scripts = profile_.is_baldr_divex();
    vm_->sakahari = profile_.is_sakahari() || profile_.is_baldr_divex() || profile_.is_core_defender();
    vm_->result_sys_var = profile_.result_sys_var;
    std::copy(std::begin(profile_.call_arg_sys_vars), std::end(profile_.call_arg_sys_vars), vm_->call_arg_sys_vars);
    vm_->weekday_base = profile_.weekday_base;
    vm_->leap_year = profile_.leap_year;
    // BALDR SKY combat difficulty fallback (Steam 0x1e8/0x1e9, [0x76d43c]):
    // a fresh session starts at the exe config-copy default 2 (0x58dc54);
    // the game layer's bound source, when present, overrides this field.
    vm_->battle_difficulty = 2;
    // BALDR SKY script save-point autosave switch fallback (Steam 0x1a4 -> Dive1 0x1a2 ->
    // [0x833e80]): fresh default 1 (0x58d823/0x58dc30), overridden by the game layer binding.
    vm_->baldr_save_point_autosave = 1;

    visual_ = load_table("Visual.dat");
    stand_ = load_table("Stand.dat");
    if (profile_.is_platinum()) name_platinum_rows();
    stand_pos_ = load_table("StandPos.dat");
    bgm_ = load_table("Bgm.dat");
    buttons_ = load_table("Button.dat");
    if (profile_.is_baldr_dive1() && buttons_)
        if (auto rows = baldr_dive1_buttons(*buttons_)) buttons_ = std::move(rows);
    if (profile_.is_baldr_divex() && buttons_)
        if (auto rows = baldr_divex_buttons(*buttons_)) buttons_ = std::move(rows);
    if (profile_.is_core_defender() && buttons_)
        if (auto rows = core_defender_buttons(*buttons_)) buttons_ = std::move(rows);
    if (profile_.is_sakahari() && buttons_)
        if (auto rows = sakahari_buttons(*buttons_)) buttons_ = std::move(rows);
    if (profile_.id == "MATERIALBRAVE" && buttons_)
        if (auto rows = material_brave_buttons(*buttons_)) buttons_ = std::move(rows);
    event_table_ = load_table("Event.dat");
    event_group_ = load_table("EventGroup.dat");
    cg_visuals_.clear();
    if (auto cg = load_table("CGMode.dat"))
        for (int r = 0; r < cg->count(); ++r)
            for (int c = 0; c < cg->columns() && !cg->is_string(c); ++c)
                if (cg->get_int(r, c) >= 0) cg_visuals_.insert(cg->get_int(r, c));
    load_global();
    set_unlock_all(unlock_all_);
    // Immediate persistence for changed 0x160/0x162/0x164/0x166/0x168 values with a nonzero
    // third argument (exe 0x58e880); cleared in close() so no callback outlives the open engine.
    vm_->on_global_save = [this] { save_global(); };
    make_battle();
    make_net();
    return true;
}

void Engine::close() {
    if (!archives_.empty()) save_global();
    vm_->on_global_save = nullptr;
    vm_->battle_command = nullptr;
    vm_->battle_acts = nullptr;
    vm_->battle_fights = vm_->battle_lost = nullptr;
    vm_->battle_begins = nullptr;
    vm_->battle_says = nullptr;
    vm_->gear_command = nullptr;
    vm_->gear_reset = nullptr;
    vm_->gear_window = nullptr;
    fight_start_.reset();
    battle_.reset();
    net_.reset();
    net_loops_.clear();
    net_texture = nullptr;
    net_played = net_live = false;
    vm_->net_command = nullptr;
    vm_->net_waits = nullptr;
    gear_.reset();
    vm_->battle_difficulty_get = nullptr;
    vm_->battle_difficulty_set = nullptr;
    vm_->battle_difficulty = 2;
    vm_->baldr_save_point_autosave_get = nullptr;
    vm_->baldr_ask_to_save = nullptr;
    vm_->baldr_save_point_autosave = 1;
    scene_.reset();
    scene_.history.clear();
    vm_->reset_state();
    programs_.clear();
    files_.reset();
    spms_.clear();
    sizes_.clear();
    alpha_maps_.clear();
    rules_.clear();
    visual_.reset(); stand_.reset(); stand_pos_.reset(); bgm_.reset(); event_table_.reset(); event_group_.reset(); buttons_.reset(); wallpapers_.reset();
    archives_.clear();
    nmvs_.clear();
    nmv_lru_.clear();
    profile_ = GameProfile();
    bgm_row_ = -1;
    bgm2_row_ = -1;
    voice_switches_built_ = false;
    char_voice_switch_.clear();
    speaker_ranges_built_ = false;
    speaker_ranges_.clear();
    fonts_.clear();
    platinum_fonts_.clear();
    game_dir_.clear();
}

std::optional<std::vector<uint8_t>> Engine::read_file(const std::string& archive, const std::string& name) const {
    if (archive == "@movie") return movie_sound_ ? std::optional<std::vector<uint8_t>>(*movie_sound_) : std::nullopt;
    if (archive == "@text") { // a text object's line: "font|colour|text" or "font|colour,gap|text" (Engine::pieces)
        const size_t a = name.find('|'), b = a == std::string::npos ? a : name.find('|', a + 1);
        const FntFont* font = b == std::string::npos ? nullptr : load_font(name.substr(0, a));
        if (!font) return std::nullopt;
        char* end = nullptr;
        const auto colour = static_cast<uint32_t>(std::strtoul(name.c_str() + a + 1, &end, 16));
        return font->draw(name.substr(b + 1), colour, *end == ',' ? std::atoi(end + 1) : 0);
    }
    if (archive == "@platinum") return platinum_picture(name);
    if (archive == "@force" && name.rfind("sprite|", 0) == 0) return net_picture(name.substr(7));
    if (archive == "@force" && name.rfind("text|", 0) == 0) return net_text(name.substr(5));
    if (archive == "@force") { // "visual|row"
        auto data = force_visual(std::atoi(name.c_str() + std::min<size_t>(7, name.size())), [this](const std::string& n) { return read_any(n); });
        return data.empty() ? std::nullopt : std::make_optional(std::move(data));
    }
    if (archive == "@nmv") {
        size_t hash = name.rfind('#');
        if (hash == std::string::npos || hash == 0 || hash + 1 >= name.size()) return std::nullopt;
        std::string file = name.substr(0, hash);
        int frame = std::atoi(name.c_str() + hash + 1);
        const NmvFile* nmv = load_nmv(file);
        if (!nmv) return std::nullopt;
        std::vector<uint8_t> bgra;
        if (!nmv->decode_frame(frame, bgra)) return std::nullopt;
        // Premultiply RGB by alpha for Avalonia WriteableBitmap (AlphaFormat.Premul).
        const size_t npix = static_cast<size_t>(nmv->width) * nmv->height;
        for (size_t i = 0; i < npix; ++i) {
            uint32_t a = bgra[i * 4 + 3];
            if (a == 255) continue;
            bgra[i * 4 + 0] = static_cast<uint8_t>((bgra[i * 4 + 0] * a + 127) / 255);
            bgra[i * 4 + 1] = static_cast<uint8_t>((bgra[i * 4 + 1] * a + 127) / 255);
            bgra[i * 4 + 2] = static_cast<uint8_t>((bgra[i * 4 + 2] * a + 127) / 255);
        }
        std::vector<uint8_t> out(12 + bgra.size());
        std::memcpy(out.data(), "NBGR", 4);
        uint32_t w = static_cast<uint32_t>(nmv->width);
        uint32_t h = static_cast<uint32_t>(nmv->height);
        std::memcpy(out.data() + 4, &w, 4);
        std::memcpy(out.data() + 8, &h, 4);
        std::memcpy(out.data() + 12, bgra.data(), bgra.size());
        return out;
    }
    auto arc = archives_.find(lower_ascii(archive));
    if (arc == archives_.end()) return std::nullopt;
    std::string key = lower_ascii(name);
    if (auto e = arc->second.by_name.find(key); e != arc->second.by_name.end())
        return e->second.pac->read_entry(*e->second.entry);
    if (auto lf = arc->second.loose_files.find(key); lf != arc->second.loose_files.end())
        return read_binary_file(lf->second);
    return std::nullopt;
}

std::optional<std::vector<uint8_t>> Engine::read_any(const std::string& name) const {
    std::string key = lower_ascii(name);
    if ((profile_.generation == Generation::MajikoiS || profile_.generation == Generation::MajikoiA) &&
        !profile_.archive_order.empty()) {
        // EXE S 0x514f94 / EXE A-1 0x4719c0 & 0x59bc80 (first-wins CPack hash table in PackList.dat row order):
        // patch archives checked first, then base archives in table order.
        for (const std::string& ord : profile_.archive_order) {
            auto it = archives_.find(lower_ascii(ord));
            if (it != archives_.end()) {
                if (auto e = it->second.by_name.find(key); e != it->second.by_name.end())
                    return e->second.pac->read_entry(*e->second.entry);
                if (auto lf = it->second.loose_files.find(key); lf != it->second.loose_files.end())
                    return read_binary_file(lf->second);
            }
        }
    } else {
        // Parfait.exe 0x418820: Update -> Classic -> Reorder -> Reorder2; Aozora 0x418830: Update5..Update.
        static const char* const kParfaitOverlays[] = {"update", "classic", "reorder", "reorder2"};
        if (profile_.is_force())
            if (const AssetRef ref = find_force(name, {}); ref.valid()) return read_file(ref.archive, ref.file);
        static const char* const kDefaultOverlays[] = {"update5", "update4", "update3", "update2", "update", "classic", "reorder", "reorder2"};
        const bool pf = profile_.generation == Generation::Parfait || archives_.count("table") > 0;
        const char* const* list = pf ? kParfaitOverlays : kDefaultOverlays;
        size_t count = pf ? 4 : 8;
        for (size_t i = 0; i < count; ++i) {
            auto it = archives_.find(list[i]);
            if (it != archives_.end()) {
                if (auto e = it->second.by_name.find(key); e != it->second.by_name.end())
                    return e->second.pac->read_entry(*e->second.entry);
                if (auto lf = it->second.loose_files.find(key); lf != it->second.loose_files.end())
                    return read_binary_file(lf->second);
            }
        }
    }
    for (const auto& [arc_name, arc] : archives_) {
        if (auto e = arc.by_name.find(key); e != arc.by_name.end())
            return e->second.pac->read_entry(*e->second.entry);
        if (auto lf = arc.loose_files.find(key); lf != arc.loose_files.end())
            return read_binary_file(lf->second);
    }
    for (const auto& [arc_name, arc] : archives_) {
        for (const auto& [entry, e] : arc.by_name)
            if (entry.size() > key.size() && entry.compare(entry.size() - key.size(), key.size(), key) == 0 &&
                (entry[entry.size() - key.size() - 1] == '/' || entry[entry.size() - key.size() - 1] == '\\'))
                return e.pac->read_entry(*e.entry);
    }
    return std::nullopt;
}

static const char* const kDefaultOverlays[] = {"Update5", "Update4", "Update3", "Update2", "Update", "Classic", "Reorder", "Reorder2"};

AssetRef Engine::find(const std::string& name, std::initializer_list<const char*> archives) const {
    if (name.empty()) return {};
    if (profile_.is_force()) return find_force(name, archives);
    std::string key = lower_ascii(name);
    auto has_key = [&](const Archive& a) { return a.by_name.count(key) || a.loose_files.count(key); };
    if (profile_.generation == Generation::MajikoiS || profile_.generation == Generation::MajikoiA) {
        // EXE S 0x514f94 / EXE A-1 0x48b450 & 0x59bc80: patch archives checked before requested base archives.
        for (const std::string& p : profile_.patch_archives) {
            auto arc = archives_.find(lower_ascii(p));
            if (arc != archives_.end() && has_key(arc->second)) return {p, name};
        }
    } else {
        // Parfait.exe 0x418820: Update -> Classic -> Reorder -> Reorder2; Aozora 0x418830: Update5..Update.
        static const char* const kParfaitOverlays[] = {"Update", "Classic", "Reorder", "Reorder2"};
        const bool pf = profile_.generation == Generation::Parfait || archives_.count("table") > 0;
        const char* const* list = pf ? kParfaitOverlays : kDefaultOverlays;
        size_t count = pf ? 4 : 8;
        for (size_t i = 0; i < count; ++i) {
            auto arc = archives_.find(lower_ascii(list[i]));
            if (arc != archives_.end() && has_key(arc->second)) return {list[i], name};
        }
    }
    for (const char* a : archives) {
        const std::string want = lower_ascii(a);
        if (profile_.generation == Generation::MajikoiA) {
            // The single editions of Majikoi A keep their files in numbered archives (System3.pac ...): PackList.dat
            // lists System5 .. System2, System, and the first one that has the file wins (EXE A-1 0x4719c0 / 0x59bc80).
            for (const std::string& ord : profile_.archive_order) {
                const std::string low = lower_ascii(ord);
                if (low.size() != want.size() + 1 || low.compare(0, want.size(), want) != 0 || low.back() < '1' || low.back() > '9') continue;
                auto arc = archives_.find(low);
                if (arc != archives_.end() && has_key(arc->second)) return {ord, name};
            }
        }
        auto arc = archives_.find(want);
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
        auto data = profile_.is_platinum() ? std::make_optional(platinum_table(
                                                 mapped, [this](const std::string& a) { return archive_files(a); },
                                                 [this](const std::string& n) { return read_any(n); }))
                    : profile_.is_force() ? std::make_optional(force_table(mapped, [this](const std::string& n) { return read_any(n); }))
                    : ref.valid() ? read_file(ref.archive, ref.file) : std::nullopt;
        if (!data) return nullptr;
        return parse_parfait_table(low, data->data(), data->size());
    }
    AssetRef ref = !profile_.system_archive.empty() ? find(name, {profile_.system_archive.c_str(), "Config"})
                                                    : find(name, {"Config"});
    auto data = ref.valid() ? read_file(ref.archive, ref.file) : std::nullopt;
    if (!data) return nullptr;
    if (profile_.generation == Generation::Aozora)
        return parse_aozora_table(low, data->data(), data->size());
    if (profile_.is_fossette()) return fossette_table(low, data->data(), data->size());
    auto table = DatTable::parse(data->data(), data->size());
    return profile_.is_parfait_remake() ? parfait_remake_table(low, std::move(table), profile_.giga_game()) : std::move(table);
}

const ScriptProgram* Engine::load_program(const std::string& script) {
    // Parfait Remake's engine, the training and the hell mode of BALDR SKY: a script may be named without its ending.
    const std::string name = (profile_.is_parfait_remake() || profile_.baldr_2009) && script.find('.') == std::string::npos ? script + ".bin" : script;
    std::string key = lower_ascii(name);
    auto it = programs_.find(key);
    if (it != programs_.end()) return it->second.get();
    std::unique_ptr<ScriptProgram> program;
    if (profile_.is_platinum() && key == "system.bin") return (programs_[key] = platinum_front_script()).get();
    AssetRef ref = find(name, {profile_.script_archive.c_str(), "Script"});
    // Localized Dive X scripts may name a PAC member using GBK even when
    // the directory as a whole is Shift-JIS. Only consider unambiguous
    // exact matches for a missing flat script name. Never use a prefix.
    if (!ref.valid() && profile_.is_baldr_divex() && key.size() > 4 &&
        key.substr(key.size() - 4) == ".bin" && name.find_first_of("/\\:") == std::string::npos) {
        for (size_t i = 0; i <= std::size(kDefaultOverlays); ++i) {
            const char* folder = i < std::size(kDefaultOverlays) ? kDefaultOverlays[i] : profile_.script_archive.c_str();
            auto folderIt = archives_.find(lower_ascii(folder));
            if (folderIt == archives_.end() || !folderIt->second.pac) continue;
            const auto& arc = folderIt->second;
            std::string match;
            for (const auto& member : arc.pac->entries()) {
                const auto& raw = member.name;
                if (member.utf8 || raw.find_first_of("/\\:") != std::string::npos ||
                    raw.size() < 5 || lower_ascii(raw.substr(raw.size() - 4)) != ".bin") continue;
                const std::string alt = gbk_to_utf8(raw);
                if (alt.find("\xef\xbf\xbd") != std::string::npos || lower_ascii(alt) != key) continue;
                const auto file = member.file_name();
                if (file.find_first_of("/\\:") != std::string::npos) continue;
                const auto at = arc.by_name.find(lower_ascii(file));
                if (!match.empty() || at == arc.by_name.end() || at->second.entry != &member) return nullptr;
                match = file;
            }
            if (!match.empty()) { ref = {folder, match}; break; }
        }
    }

    if (ref.valid())
        if (auto data = read_file(ref.archive, ref.file))
            program = ScriptProgram::load(name, data->data(), data->size(), profile_.generation, profile_.engine_builtins);
    // A patch's copy that is damaged (the Chinese one of Amaekata has one cut to 77 bytes): the game's own.
    if (ref.valid() && !program && lower_ascii(ref.archive) != "script")
        if (auto data = read_file("Script", ref.file))
            program = ScriptProgram::load(name, data->data(), data->size(), profile_.generation, profile_.engine_builtins);
    return (programs_[key] = std::move(program)).get();
}

const SpmFile* Engine::load_spm(const std::string& name) {
    std::string key = lower_ascii(name);
    auto it = spms_.find(key);
    if (it != spms_.end()) return it->second.get();
    auto load = [this](const std::string& file) {
        std::unique_ptr<SpmFile> spm;
        AssetRef ref = find(file, {"System", "Stand"});
        if (!ref.valid() && battle_) ref = find_anywhere(file);
        if (ref.valid())
            if (auto data = read_file(ref.archive, ref.file))
                spm = SpmFile::parse(data->data(), data->size());
        if (spm && spm->version_1)
            if (const AssetRef table = find(file.substr(0, file.size() - 4) + ".spc", {"System", "Stand"}); table.valid())
                if (auto data = read_file(table.archive, table.file)) spm->read_spc(data->data(), data->size());
        return spm;
    };
    const bool whole = profile_.is_parfait_remake() && key == "interface.spm";
    return (spms_[key] = whole ? parfait_remake_interface(load, giga_one_interface(profile_.giga_game())) : load(name)).get();
}

AssetRef Engine::find_anywhere(const std::string& name) const {
    const std::string key = lower_ascii(name);
    const auto has = [&](const Archive& a) { return a.by_name.count(key) || a.loose_files.count(key); };
    for (int n = 9; n >= 1; --n) // the last update first
        if (const auto it = archives_.find(n == 1 ? "update" : "update" + std::to_string(n)); it != archives_.end() && has(it->second))
            return {it->first, name};
    for (const auto& [archive, a] : archives_)
        if (has(a)) return {archive, name};
    return {};
}

const SpmAnimation* Engine::spm_animation(const std::string& file, int id) {
    const SpmFile* spm = load_spm(file);
    if (!spm || id < 0 || id >= static_cast<int>(spm->animations.size())) return nullptr;
    return &spm->animations[id];
}

const NmvFile* Engine::load_nmv(const std::string& name) const {
    std::string key = lower_ascii(name);
    auto it = nmvs_.find(key);
    if (it != nmvs_.end()) return it->second.get();
    std::unique_ptr<NmvFile> nmv;
    AssetRef ref = find(name, {"Effect", "System", "Visual", "Bg"});
    if (ref.valid())
        if (auto data = read_file(ref.archive, ref.file))
            nmv = NmvFile::parse(std::move(*data));
    if (nmv_lru_.size() >= 16) {
        nmvs_.erase(nmv_lru_.front());
        nmv_lru_.erase(nmv_lru_.begin());
    }
    nmv_lru_.push_back(key);
    return (nmvs_[key] = std::move(nmv)).get();
}

ImageLayer Engine::still(const ImageLayer& layer) {
    ImageLayer out = layer;
    if (!profile_.is_majikoi_family() || !layer.is_spm()) return out;
    const SpmAnimation* anim = spm_animation(layer.file, layer.frame);
    if (!anim || anim->steps.empty()) return out;
    const int first = anim->steps[layer.step >= 0 && layer.step < static_cast<int>(anim->steps.size()) ? layer.step : 0].frame;
    if (first >= 0) out.frame = first;
    return out;
}

std::pair<int, int> Engine::layer_size(const ImageLayer& layer) {
    const auto box = layer_box(layer);
    return {box[2], box[3]};
}

std::array<int, 4> Engine::layer_box(const ImageLayer& layer) {
    if (layer.is_nmv()) {
        if (const NmvFile* nmv = load_nmv(layer.file)) return {0, 0, nmv->width, nmv->height};
        return {};
    }
    auto ps = pieces(still(layer));
    if (ps.empty()) return {};
    double l = 1e9, t = 1e9, r = -1e9, b = -1e9;
    for (const auto& p : ps) {
        l = std::min(l, p.dx); t = std::min(t, p.dy);
        r = std::max(r, p.dx + p.dw); b = std::max(b, p.dy + p.dh);
    }
    return {static_cast<int>(std::lround(l)), static_cast<int>(std::lround(t)), static_cast<int>(std::lround(r - l)),
            static_cast<int>(std::lround(b - t))};
}

const FntFont* Engine::load_font(const std::string& file) const {
    auto [it, added] = fonts_.try_emplace(lower_ascii(file));
    if (added) {
        const AssetRef ref = find(file, {"System"});
        if (auto data = ref.valid() ? read_file(ref.archive, ref.file) : std::nullopt) it->second = FntFont::parse(std::move(*data));
    }
    return it->second.get();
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

bool Engine::can_start(const std::string& file, int function) {
    const ScriptProgram* program = load_program(file);
    return program && program->functions.find(function) != program->functions.end();
}

bool Engine::start(const std::string& file, int function) {
    if (!can_start(file, function)) return false;
    stop_all_audio_ = true;
    bgm_row_ = -1;
    bgm2_row_ = -1;
    se_channels_.clear();
    se_request_volumes_.clear();
    voice_request_volume_ = 1;
    scene_.reset();
    vm_->reset_state();
    const bool started = vm_->start(file, function);
    for (const auto& [id, value] : std::exchange(first_sys_vars, {})) vm_->write_sys_var(id, value);
    return started;
}

bool Engine::start(const std::string& file, int function, const std::vector<int>& args) {
    stop_all_audio_ = true;
    bgm_row_ = -1;
    bgm2_row_ = -1;
    se_channels_.clear();
    se_request_volumes_.clear();
    voice_request_volume_ = 1;
    scene_.reset();
    return vm_->start_with_args(file, function, args);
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

} // namespace nexas
