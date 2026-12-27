#include "engine/engine_internal.h"

namespace nexas {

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
            if (v < 0) continue;
            v &= 0xffff; // the bits above are options (S 0x4ee242: 0x40000000 = not in the thumbnail)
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
    std::vector<std::string> keys;
    for (const std::string& p : profile_.patch_archives) keys.push_back(lower_ascii(p));
    for (const char* k : {"update5", "update4", "update3", "update2", "update", "classic", "reorder", "reorder2"})
        keys.push_back(k);
    keys.push_back(lower_ascii(profile_.script_archive));
    keys.push_back("script");
    for (const std::string& arc_key : keys) {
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

AssetRef Engine::menu_wallpaper(int row) {
    if (!profile_.is_parfait_remake() || row < 0) return {};
    if (!wallpapers_) wallpapers_ = load_table("MenuWallpaper.dat");
    if (!wallpapers_ || row >= wallpapers_->count()) return {};
    return find(wallpapers_->get_str(row, 0), {"System"});
}

std::vector<int> Engine::extras_tabs(const std::string& table) const {
    std::vector<int> tabs;
    if (!profile_.is_parfait_remake()) return tabs;
    const AssetRef ref = find(table, {"Config"});
    const auto data = ref.valid() ? read_file(ref.archive, ref.file) : std::nullopt;
    const auto rows = data ? DatTable::parse(data->data(), data->size()) : nullptr;
    for (int r = 0; rows && r < rows->count(); ++r) tabs.push_back(rows->get_int(r, 0));
    return tabs;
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
    if (AssetRef ref = find("T_" + name + ".png", {"Thumbnail"}); ref.valid()) return asset_json(ref);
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

std::vector<std::string> Engine::string_column(const std::string& name) const {
    std::vector<std::string> out;
    const auto table = load_table(name);
    for (int r = 0; table && r < table->count(); ++r) out.push_back(table->get_str(r, 0));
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
    // Majikoi 1 FontColor.dat has 4 columns [name, R, G, B]; Majikoi S/A have 5 [name, masked_name, R, G, B]
    // (0x44 bytes/row at EXE A-1 0x44fa60:8606-8642 / 0x494900).
    int rgb_col = (table->columns() >= 5 && table->is_string(1)) ? 2 : 1;
    for (int r = 0; r < table->count(); ++r)
        out.push_back({table->get_str(r, 0), table->get_int(r, rgb_col), table->get_int(r, rgb_col + 1), table->get_int(r, rgb_col + 2)});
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
    case Generation::MajikoiS:
        // Majikoi S clear/route/extra flags (non-destructive Unlock All overlay); leave ButtonEx.dat config flags (2, 4) untouched.
        for (int f = 0; f <= 8; ++f)
            if (f != 2 && f != 4) vm_->unlock_flags[f] = 1;
        // 9..46: the routes of the Future Selection (System.bin #21 and user function 0x8001): 3 = played to
        // the end, 0 = hidden or ？？？ (35 and 40: 燕 and 紋白, opened in a1_0612_1 / n1_0615_0).
        for (int f = 9; f <= 46; ++f) vm_->unlock_flags[f] = 3;
        // 50..82: the list of #33 / #34; 768..897: the exit skits of #31 / #32.
        for (int f = 50; f <= 82; ++f) vm_->unlock_flags[f] = 1;
        for (int f = 768; f <= 897; ++f) vm_->unlock_flags[f] = 1;
        break;
    case Generation::MajikoiA:
        if (profile_.is_parfait_remake()) {
            vm_->unlock_flags[19] = 1; // the prologue seen: the title asks where to start
            break;
        }
        // DATA System.bin / Script1..5.pac: 0 (OP/common), 7 (boot counter), 8/10/12/14/16 (A-1..A-5 route/clear bitmasks),
        // 768..999 (exit-skit & tutorial gallery flags in System.bin #32/#1). Leave ButtonEx (2, 4), 6, and tutorial cursors (9,11,13,15,17) untouched.
        vm_->unlock_flags[0] = 1;
        vm_->unlock_flags[7] = 1;
        for (int f : {8, 10, 12, 14, 16}) vm_->unlock_flags[f] = 0x7fffffff;
        for (int f = 768; f <= 999; ++f) vm_->unlock_flags[f] = 1;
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
    int col = profile_.rules.event_char_col;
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

} // namespace nexas
