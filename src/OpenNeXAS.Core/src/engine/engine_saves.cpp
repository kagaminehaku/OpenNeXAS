#include "baldr_battle.h"
#include "engine/engine_internal.h"
#include <algorithm>
#include <cmath>
#include <charconv>
#include <limits>

namespace nexas {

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

static Json str_map(const std::map<int, std::string>& m) {
    Json j = Json::object();
    for (const auto& [k, v] : m) j[std::to_string(k)] = v;
    return j;
}

static std::map<int, std::string> str_map(const Json& j) {
    std::map<int, std::string> m;
    for (const auto& [k, v] : j.members()) m[key_int(k)] = v.as_string();
    return m;
}

void Engine::load_global() {
    GlobalData& g = vm_->global();
    g = GlobalData{};
    if (auto text = read_text_file(path_utf8(u8(save_dir_) / "global.json"))) {
        bool ok = false;
        Json j = Json::parse(*text, &ok);
        if (ok) {
            g.flags = int_map(j["Flags"]);
            for (const auto& [list, values] : j["Lists"].members()) g.lists[key_int(list)] = int_map(values);
            for (const auto& line : j["ReadLines"].items()) g.read_lines.insert(line.as_string());
            for (const auto& v : j["SeenVisuals"].items()) g.seen_visuals.insert(v.as_int());
            for (const auto& [key, bits] : j["Chosen"].members()) g.chosen[key] = bits.as_int();
            for (const auto& v : j["Protected"].items()) g.protected_slots.insert(v.as_int());
        } else {
            fprintf(stderr, "[save] cannot read global data\n");
        }
    }
    // EXE 0x57d290..0x57d2c5 (FUN_0057ccc0): Majikoi S initializes ButtonEx.dat global flags
    // (col 2 = flag index, col 4 = default: e.g. flag 2 = 1 for exit skit ON, flag 4 = 0).
    if (profile_.generation == Generation::MajikoiS || profile_.generation == Generation::MajikoiA) {
        if (auto tbl = load_table("ButtonEx.dat"); tbl && tbl->columns() >= 5) {
            for (int r = 0; r < tbl->count(); ++r) {
                int flag = tbl->get_int(r, 2);
                int def = tbl->get_int(r, 4);
                if (flag >= 0 && g.flags.find(flag) == g.flags.end()) g.flags[flag] = def;
            }
        }
    }
}

int Engine::global_flag(int index) const {
    const auto& flags = vm_->global().flags;
    auto it = flags.find(index);
    return it != flags.end() ? it->second : 0;
}

void Engine::set_global_flag(int index, int value) {
    vm_->global().flags[index] = value;
    save_global();
}

void Engine::reset_button_ex_defaults() {
    if (profile_.generation != Generation::MajikoiS && profile_.generation != Generation::MajikoiA) return;
    if (auto tbl = load_table("ButtonEx.dat"); tbl && tbl->columns() >= 5) {
        GlobalData& g = vm_->global();
        for (int r = 0; r < tbl->count(); ++r) {
            int flag = tbl->get_int(r, 2);
            if (flag >= 0) g.flags[flag] = tbl->get_int(r, 4);
        }
        save_global();
    }
}

Json Engine::button_ex_defs() {
    Json arr = Json::array();
    if (profile_.generation != Generation::MajikoiS && profile_.generation != Generation::MajikoiA) return arr;
    if (auto tbl = load_table("ButtonEx.dat"); tbl && tbl->columns() >= 12) {
        for (int r = 0; r < tbl->count(); ++r) {
            // S EXE 0x58468d / A-1 EXE 0x44fa60:8687-8706 & 0x4cc140: cols 8..10 are Interface.spm animation IDs.
            auto frame = [&](int col) {
                const SpmAnimation* a = spm_animation("Interface.spm", tbl->get_int(r, col));
                return a ? a->frame_at(0, false) : -1;
            };
            Json d = Json::object();
            d["Page"] = tbl->get_int(r, 1);
            d["Flag"] = tbl->get_int(r, 2);
            d["Value"] = tbl->get_int(r, 3);
            d["Default"] = tbl->get_int(r, 4);
            d["X"] = tbl->get_int(r, 5);
            d["Y"] = tbl->get_int(r, 6);
            d["Width"] = tbl->get_int(r, 7);
            d["On"] = frame(8);
            d["Off"] = frame(9);
            d["Extra"] = frame(10);
            d["Help"] = tbl->get_str(r, 11);
            arr.push_back(std::move(d));
        }
    }
    return arr;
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
        else for (const auto& c : scene_.choices)
            text += utf8_to_utf32(program_text_.get("【") + c.text + program_text_.get("】"));
    } else {
        text = utf8_to_utf32(scene_.save_caption);
    }
    // The save list shows at most System.dat column 229 (44) bytes of it (0x409ba0 counts cp932
    // bytes: the panel sizes it 16 px × 44 / 4 wide, 0x460111), cut at a whole character.
    {
        int limit = profile_.save_comment_bytes;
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
        fj["Marked"] = f.marked;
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
    if (!s.str_vars.empty()) {
        Json svars = Json::object();
        for (const auto& [name, m] : s.str_vars) svars[name] = str_map(m);
        vm["StrVars"] = std::move(svars);
    }
    if (!s.global_int_vars.empty()) vm["GlobalIntVars"] = int_map(s.global_int_vars);
    if (!s.global_str_vars.empty()) vm["GlobalStrVars"] = str_map(s.global_str_vars);
    if (!s.initialized_programs.empty()) {
        Json inits = Json::array();
        for (const auto& name : s.initialized_programs) inits.push_back(name);
        vm["InitializedPrograms"] = std::move(inits);
    }
    if (!s.user_calls.empty()) {
        Json ucalls = Json::array();
        for (const auto& uf : s.user_calls) {
            Json uj = Json::object();
            uj["Owner"] = uf.owner;
            uj["Uid"] = static_cast<int>(uf.uid);
            uj["Pc"] = uf.pc;
            uj["IntVars"] = int_map(uf.int_vars);
            uj["StrVars"] = str_map(uf.str_vars);
            ucalls.push_back(std::move(uj));
        }
        vm["UserCalls"] = std::move(ucalls);
    }
    if (battle_ && !battle_->commands().empty()) { // what the scene was made with
        Json lines = Json::array();
        for (const auto& line : battle_->commands()) {
            Json one = Json::array();
            for (int value : line) one.push_back(value);
            lines.push_back(std::move(one));
        }
        vm["Battle"] = std::move(lines);
        Json heat = Json::array();
        for (const auto& h : battle_->residual_heat()) {
            Json row = Json::array();
            for (int value : {h.id, h.mech, h.value, h.limit}) row.push_back(value);
            heat.push_back(std::move(row));
        }
        if (!heat.items().empty()) vm["BattleHeatV1"] = std::move(heat);
    }
    if (net_) vm["Net"] = net_lines(), vm["Arms"] = arms_lines();
    if (gear_ && gear_->ready()) {
        Json lines = Json::array(), names = Json::array();
        for (const auto& line : gear_->lines()) {
            Json one = Json::array();
            for (int value : line) one.push_back(value);
            lines.push_back(std::move(one));
        }
        for (const auto& set : gear_->sets) names.push_back(set.name);
        vm["Gear"] = std::move(lines);
        vm["GearSets"] = std::move(names);
    }
    if (!s.objects.empty()) {
        Json objects = Json::array();
        for (const auto& o : s.objects) {
            Json oj = Json::object();
            oj["Slot"] = o.slot;
            oj["Program"] = o.program;
            oj["Update"] = o.update;
            oj["Finish"] = o.finish;
            Json ovars = Json::object();
            for (const auto& [name, m] : o.vars) ovars[name] = int_map(m);
            oj["Vars"] = std::move(ovars);
            objects.push_back(std::move(oj));
        }
        vm["Objects"] = std::move(objects);
    }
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
        if (st.blur.strength != 0) sj["Blur"] = blur_to_json(st.blur);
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
    if (!scene_.stand_scales.empty() || !scene_.stand_rotations.empty()) {
        Json scales = Json::array(), angles = Json::array();
        for (const auto& [slot, s] : scene_.stand_scales) {
            Json sj = Json::object();
            sj["Slot"] = slot, sj["X"] = s.x, sj["Y"] = s.y;
            scales.push_back(std::move(sj));
        }
        for (const auto& [slot, r] : scene_.stand_rotations) {
            Json rj = Json::object();
            rj["Slot"] = slot, rj["Angle"] = r.first;
            angles.push_back(std::move(rj));
        }
        sc["StandScales"] = std::move(scales);
        sc["StandAngles"] = std::move(angles);
    }
    Json images = Json::object();
    for (const auto& [id, l] : scene_.images) images[std::to_string(id)] = layer_to_json(l);
    sc["Images"] = images;
    sc["WindowVisible"] = scene_.window_visible;
    sc["WindowPlain"] = scene_.window_plain;
    if (profile_.is_fossette()) {
        sc["LineVoiceVolume"] = scene_.line_voice_volume;
        sc["PlainX"] = scene_.plain_x, sc["PlainY"] = scene_.plain_y, sc["PlainWidth"] = scene_.plain_width;
    }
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
        if (s.bg_x != 0 || s.bg_y != 0) scr["bg_x"] = s.bg_x, scr["bg_y"] = s.bg_y;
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
        for (const auto& [name, w] : {std::pair{"col_wave", &s.col_wave}, std::pair{"col_vwave", &s.col_vwave}}) {
            if (w->amp == 0) continue;
            scr[name] = Json::array();
            for (int v : {w->amp, w->freq, w->speed}) scr[name].push_back(v);
        }
        for (const auto& [name, w] : {std::pair{"row_noise", &s.row_noise}, std::pair{"col_noise", &s.col_noise}}) {
            if (w->value == 0) continue;
            scr[name] = Json::array();
            for (int v : {w->value, w->rate}) scr[name].push_back(v);
        }
        scr["blur_pattern"] = s.blur_pattern;
        scr["blur_strength"] = s.blur_strength;
        scr["blur_distance"] = s.blur_distance;
        scr["blur_copies"] = s.blur_copies;
        scr["trail_alpha"] = s.trail_alpha;
        scr["trail_zoom"] = s.trail_zoom;
        scr["trail_speed"] = s.trail_speed;
        scr["trail_angle"] = s.trail_angle;
        if (profile_.is_baldr_sky()) scr["mosaic_level"] = s.mosaic_level;
        sc["Screen"] = scr;
        // Looping sounds (0x44aa00: 0x62f438 + channel × 0x50), started again on load.
        Json loops = Json::object();
        for (const auto& [ch, l] : scene_.looping_se) {
            Json j = Json::object();
            j["Name"] = l.name;
            j["Volume"] = l.volume;
            if (profile_.is_majikoi_family())
                j["Pitch"] = std::clamp(l.pitch, 1, SceneState::LoopingSe::kMaxPitch);
            loops[std::to_string(ch)] = j;
        }
        sc["LoopingSe"] = loops;
    }
    sc["MessageSource"] = scene_.message.source;
    // BALDR SKY: 0x15c turns a @k message into an explicit click wait at runtime; 0x15a appends
    // to the shown text, so keep how much of the parsed message was already visible.
    if (profile_.is_baldr_sky()) {
        sc["MessageEnd"] = static_cast<int>(scene_.message.end);
        sc["MessageShownBefore"] = static_cast<int>(scene_.message.shown_before);
    }
    sc["FaceRow"] = scene_.face_row;
    if (!scene_.hidden_faces.empty()) {
        Json hidden = Json::array();
        for (int who : scene_.hidden_faces) hidden.push_back(who);
        sc["HiddenFaces"] = hidden;
    }
    if (scene_.plane != 0) sc["Plane"] = scene_.plane;
    if (!scene_.planes.empty()) {
        Json planes = Json::array();
        for (const auto& [number, p] : scene_.planes) {
            Json o = Json::object();
            o["Number"] = number;
            o["BackgroundRow"] = p.background_row;
            o["Hidden"] = p.hidden;
            o["X"] = p.x;
            o["Y"] = p.y;
            o["Dx"] = p.dx;
            o["Dy"] = p.dy;
            planes.push_back(o);
        }
        sc["Planes"] = planes;
    }
    if (!scene_.script_tables.empty()) {
        Json tables = Json::array();
        for (const auto& [slot, name] : scene_.script_tables) {
            Json t = Json::object();
            t["Slot"] = slot;
            t["File"] = name;
            tables.push_back(t);
        }
        sc["ScriptTables"] = tables;
    }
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
    if (!scene_.event_name.empty()) sc["EventName"] = scene_.event_name;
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
            if (ps.exe_units) p["ExeUnits"] = true;
            if (ps.rot_link) p["RotLink"] = true;
            psets.push_back(std::move(p));
        }
        sc["ParticleSets"] = std::move(psets);
    }
    sc["DateMonth"] = scene_.date_month;
    sc["DateDay"] = scene_.date_day;
    sc["DateWeekday"] = scene_.date_weekday;
    sc["DayWindowVisible"] = scene_.day_window_visible; // Parfait CMain_ReadSaveSlot 0x41dbd0:390
    sc["InSelectMap"] = scene_.in_select_map;
    if (!scene_.text_windows.empty()) {
        Json windows = Json::array();
        for (const auto& [number, w] : scene_.text_windows) {
            Json j = Json::object();
            j["Number"] = number;
            j["Kind"] = w.kind;
            Json box = Json::array();
            for (int v : w.box) box.push_back(v);
            j["Box"] = std::move(box);
            j["Speaker"] = w.speaker;
            j["Name"] = w.name;
            j["Source"] = w.source;
            windows.push_back(std::move(j));
        }
        sc["TextWindows"] = std::move(windows);
        sc["TextWindow"] = scene_.text_window;
    }
    if (const auto& db = scene_.database; db.open) {
        Json j = Json::object(), entries = Json::array();
        for (int e : db.entries) entries.push_back(e);
        j["Entries"] = std::move(entries);
        j["Level"] = db.level;
        j["Chosen"] = db.chosen;
        j["Page"] = db.page;
        j["Picture"] = db.picture;
        j["Prompt"] = db.prompt;
        sc["Database"] = std::move(j);
    }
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
    if (profile_.has_aozora_scene() || profile_.generation == Generation::Parfait)
        font_col = (scene_.window_visible && !scene_.message.text.empty()) ? scene_.speaker_char : profile_.default_save_font_color;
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
    const Json& sc = save["Scene"];
    MessageText parsed_message;
    const bool parse_message_once = profile_.is_baldr_sky();
    if (parse_message_once) parsed_message = MessageText::parse(sc["MessageSource"].as_string());
    bool has_saved_message_end = false;
    MessageEnd saved_message_end = MessageEnd::Click;
    if (profile_.is_baldr_sky() && sc.has("MessageEnd")) {
        const Json& me = sc["MessageEnd"];
        if (me.type() != Json::Type::Number) return false;
        double value = me.as_double(-1);
        if (value < static_cast<int>(MessageEnd::Click) ||
            value > static_cast<int>(MessageEnd::AfterVoice) ||
            value != static_cast<double>(me.as_int(-1)))
            return false;
        has_saved_message_end = true;
        saved_message_end = static_cast<MessageEnd>(me.as_int());
    }
    bool has_saved_message_shown_before = false;
    int saved_message_shown_before = 0;
    if (profile_.is_baldr_sky() && sc.has("MessageShownBefore")) {
        const Json& sb = sc["MessageShownBefore"];
        if (sb.type() != Json::Type::Number) return false;
        double value = sb.as_double(-1);
        if (value < 0 || value > static_cast<double>(std::numeric_limits<int>::max()) ||
            value != static_cast<double>(sb.as_int(-1)))
            return false;
        int shown = sb.as_int();
        if (static_cast<size_t>(shown) > parsed_message.text.size()) return false;
        has_saved_message_shown_before = true;
        saved_message_shown_before = shown;
    }
    // Validate the common capture fields before changing the VM, audio or scene.
    // Older saves can omit generation-specific fields and effects.
    auto valid_position = [](const Json& frame) {
        double pc = frame["Pc"].as_double(-1);
        return pc >= 0 && pc <= std::numeric_limits<int>::max() && pc == std::floor(pc);
    };
    if (!valid_position(v) || v["Program"].as_string().empty() || !v["Calls"].is_array() ||
        !v["Registers"].is_array() || v["Registers"].size() != 4 || !v["Vars"].is_object() ||
        !v["SysVars"].is_object() || !v["ExprStack"].is_array() ||
        sc["BackgroundRow"].type() != Json::Type::Number || !sc["Choices"].is_array() ||
        !sc["History"].is_array() || !sc["Stands"].is_array() || !sc["Images"].is_object())
        return false;
    for (const auto& f : v["Calls"].items())
        if (!valid_position(f) || f["Program"].as_string().empty()) return false;
    for (const auto& f : v["UserCalls"].items())
        if (!valid_position(f) || f["Owner"].as_string().empty() || !f.has("Uid")) return false;
    auto valid_keys = [](const Json& map) {
        if (!map.is_object()) return false;
        for (const auto& [key, value] : map.members()) {
            int index;
            auto result = std::from_chars(key.data(), key.data() + key.size(), index);
            if (result.ec != std::errc{} || result.ptr != key.data() + key.size()) return false;
        }
        return true;
    };
    for (auto key : {"Images", "StandOffsets", "LoopingSe"})
        if (sc.has(key) && !valid_keys(sc[key])) return false;
    // Optional looping-SE pitch % of the Majikoi family; older saves omit it and restore at 100
    // (native). It must be a whole number within kMaxPitch (scripts use 10..140).
    if (profile_.is_majikoi_family() && sc.has("LoopingSe")) {
        for (const auto& [key, loop] : sc["LoopingSe"].members()) {
            if (!loop.is_object()) return false;
            if (!loop.has("Pitch")) continue;
            const Json& pitch = loop["Pitch"];
            if (pitch.type() != Json::Type::Number) return false;
            double value = pitch.as_double(-1);
            if (!std::isfinite(value) || value <= 0 ||
                value > static_cast<double>(SceneState::LoopingSe::kMaxPitch) ||
                value != std::floor(value))
                return false;
        }
    }
    for (auto key : {"SysVars", "GlobalIntVars", "GlobalStrVars"})
        if (v.has(key) && !valid_keys(v[key])) return false;
    for (auto key : {"Vars", "StrVars"})
        for (const auto& [name, vars] : v[key].members())
            if (!valid_keys(vars)) return false;
    VmSnapshot s;
    s.program = v["Program"].as_string();
    s.pc = v["Pc"].as_int();
    for (const auto& f : v["Calls"].items()) s.calls.push_back({f["Program"].as_string(), f["Pc"].as_int(), f["Marked"].as_bool()});
    if (!v["Calls"].items().empty() && !v["Calls"].items().front().has("Marked")) // an older save: the calls into other files
        for (size_t i = 0; i < s.calls.size(); ++i)
            s.calls[i].marked = s.calls[i].program != (i + 1 < s.calls.size() ? s.calls[i + 1].program : s.program);
    for (const auto& e : v["ExprStack"].items()) s.expr_stack.push_back(e.as_int());
    for (size_t i = 0; i < 4 && i < v["Registers"].size(); ++i) s.registers[i] = v["Registers"][i].as_int();
    for (const auto& [name, m] : v["Vars"].members()) s.vars[name] = int_map(m);
    if (v.has("StrVars"))
        for (const auto& [name, m] : v["StrVars"].members()) s.str_vars[name] = str_map(m);
    if (v.has("GlobalIntVars")) s.global_int_vars = int_map(v["GlobalIntVars"]);
    if (v.has("GlobalStrVars")) s.global_str_vars = str_map(v["GlobalStrVars"]);
    if (v.has("InitializedPrograms"))
        for (const auto& item : v["InitializedPrograms"].items()) s.initialized_programs.push_back(item.as_string());
    if (v.has("UserCalls")) {
        for (const auto& uj : v["UserCalls"].items()) {
            UserFrameSnapshot uf;
            uf.owner = uj["Owner"].as_string();
            uf.uid = static_cast<uint32_t>(uj["Uid"].as_int());
            uf.pc = uj["Pc"].as_int();
            uf.int_vars = int_map(uj["IntVars"]);
            uf.str_vars = str_map(uj["StrVars"]);
            s.user_calls.push_back(std::move(uf));
        }
    }
    if (v.has("Objects")) {
        for (const auto& oj : v["Objects"].items()) {
            ScriptObjectSnapshot o;
            o.slot = oj["Slot"].as_int();
            o.program = oj["Program"].as_string();
            o.update = oj["Update"].as_int(-1);
            o.finish = oj["Finish"].as_int(-1);
            for (const auto& [name, m] : oj["Vars"].members()) {
                if (!valid_keys(m)) return false;
                o.vars[name] = int_map(m);
            }
            s.objects.push_back(std::move(o));
        }
    }
    s.sys_vars = int_map(v["SysVars"]);
    s.last_line = v["LastLine"].as_int();
    s.parfait_choice = v["ParfaitChoice"].as_int();
    if (!vm_->restore(s)) return false;
    if (battle_) {
        std::vector<std::vector<int>> lines;
        if (v.has("Battle"))
            for (const auto& one : v["Battle"].items()) {
                lines.emplace_back();
                for (const auto& value : one.items()) lines.back().push_back(value.as_int());
            }
        if (gear_ && gear_->ready()) restore_gear(v);
        battle_->replay(lines);
        if (v["BattleHeatV1"].is_array())
            for (const auto& row : v["BattleHeatV1"].items())
                if (row.is_array() && row.items().size() == 4)
                    battle_->restore_heat({row[0].as_int(-1), row[1].as_int(-1), row[2].as_int(-1), row[3].as_int(-1)});
    }
    if (net_) replay_net(v), read_arms(v);

    stop_all_audio_ = true;
    bgm_row_ = -1;
    bgm2_row_ = -1;
    se_channels_.clear();
    se_request_volumes_.clear();
    voice_request_volume_ = 1;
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
        if (st.has("Blur")) state.blur = blur_from_json(st["Blur"]);
        if (st.has("Afterimage")) state.after = afterimage_from_json(st["Afterimage"]);
        scene_.stands[state.slot] = state;
    }
    if (sc.has("StandScales"))
        for (const auto& sj : sc["StandScales"].items()) scene_.stand_scales[sj["Slot"].as_int()] = {sj["X"].as_double(1), sj["Y"].as_double(1), 0};
    if (sc.has("StandAngles"))
        for (const auto& rj : sc["StandAngles"].items()) scene_.stand_rotations[rj["Slot"].as_int()] = {rj["Angle"].as_double(0), 0};
    for (const auto& [slot, o] : sc["StandOffsets"].members())
        scene_.stand_offsets[key_int(slot)] = StandOffset{o["X"].as_int(), o["Y"].as_int(), 0, o["Easing"].as_int()};
    for (const auto& [id, l] : sc["Images"].members()) {
        ImageLayer layer = layer_from_json(l);
        layer.fade_ms = 0;
        layer.move_ms = 0;
        layer.turn_ms = layer.clip_ms = 0;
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
    scene_.line_voice_volume = sc["LineVoiceVolume"].as_int(100);
    scene_.plain_x = sc["PlainX"].as_int(20), scene_.plain_y = sc["PlainY"].as_int(200), scene_.plain_width = sc["PlainWidth"].as_int(760);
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
        s.bg_x = scr["bg_x"].as_double();
        s.bg_y = scr["bg_y"].as_double();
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
        for (const auto& [name, w] : {std::pair{"col_wave", &s.col_wave}, std::pair{"col_vwave", &s.col_vwave}})
            if (scr.has(name)) w->amp = scr[name][0].as_int(), w->freq = scr[name][1].as_int(), w->speed = scr[name][2].as_int();
        for (const auto& [name, w] : {std::pair{"row_noise", &s.row_noise}, std::pair{"col_noise", &s.col_noise}})
            if (scr.has(name)) w->value = scr[name][0].as_int(), w->rate = scr[name][1].as_int();
        s.blur_pattern = scr["blur_pattern"].as_int(s.blur_pattern);
        s.blur_strength = scr["blur_strength"].as_int(s.blur_strength);
        s.blur_distance = scr["blur_distance"].as_int(s.blur_distance);
        s.blur_copies = scr["blur_copies"].as_int(s.blur_copies);
        s.trail_alpha = scr["trail_alpha"].as_int(s.trail_alpha);
        s.trail_zoom = scr["trail_zoom"].as_int(s.trail_zoom);
        s.trail_speed = scr["trail_speed"].as_int(s.trail_speed);
        s.trail_angle = scr["trail_angle"].as_int(s.trail_angle);
        if (profile_.is_baldr_sky() && scr.has("mosaic_level")) {
            // Validate before any narrowing cast (as_int on an out-of-range double is UB):
            // only a finite integral value in int range is taken, else the legacy 0.
            const Json& ml = scr["mosaic_level"];
            double v = ml.as_double(0);
            if (ml.type() == Json::Type::Number && std::isfinite(v) &&
                v >= static_cast<double>(std::numeric_limits<int>::min()) &&
                v <= static_cast<double>(std::numeric_limits<int>::max()) &&
                v == std::floor(v))
                s.mosaic_level = static_cast<int>(v);
        }
        s.mosaic_ms = s.mosaic_easing = 0;
        s.mosaic_serial = 0;
        scene_.screen = s; // every *_ms 0: put in place at once
    }
    scene_.looping_se.clear();
    for (const auto& [ch, l] : sc["LoopingSe"].members())
        scene_.looping_se[key_int(ch)] = {l["Name"].as_string(), l["Volume"].as_int(100),
                                          profile_.is_majikoi_family() ? l["Pitch"].as_int(100) : 100};
    if (parse_message_once) scene_.message = std::move(parsed_message);
    else scene_.message = MessageText::parse(sc["MessageSource"].as_string());
    if (has_saved_message_end) scene_.message.end = saved_message_end;
    if (has_saved_message_shown_before) {
        int shown = saved_message_shown_before;
        scene_.message.shown_before = shown;
        // Exactly as MessageText::append(): events before the already-shown prefix belong to it.
        auto& holds = scene_.message.holds;
        holds.erase(std::remove_if(holds.begin(), holds.end(),
                                   [shown](const MessageText::Hold& h) { return h.at < shown; }),
                    holds.end());
        auto& face_changes = scene_.message.face_changes;
        face_changes.erase(std::remove_if(face_changes.begin(), face_changes.end(),
                                          [shown](const MessageText::FaceChange& fc) { return fc.at < shown; }),
                           face_changes.end());
    }
    ++scene_.message_serial;
    scene_.face_row = sc["FaceRow"].as_int(-1);
    scene_.hidden_faces.clear();
    for (const auto& who : sc["HiddenFaces"].items()) scene_.hidden_faces.insert(who.as_int());
    scene_.plane = sc["Plane"].as_int();
    scene_.planes.clear();
    for (const auto& o : sc["Planes"].items()) {
        Plane& p = scene_.planes[o["Number"].as_int()];
        p.background_row = o["BackgroundRow"].as_int(-1);
        p.hidden = o["Hidden"].as_bool();
        p.x = o["X"].as_double(), p.y = o["Y"].as_double();
        p.dx = o["Dx"].as_double(), p.dy = o["Dy"].as_double();
    }
    scene_.script_tables.clear();
    for (const auto& t : sc["ScriptTables"].items()) scene_.script_tables[t["Slot"].as_int()] = t["File"].as_string();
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
    scene_.event_name = sc["EventName"].as_string();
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
            ps.exe_units = p["ExeUnits"].as_bool(false);
            ps.rot_link = p["RotLink"].as_bool(false);
            ps.serial = ++scene_.particle_serial;
            scene_.particle_sets[p["Slot"].as_int()] = std::move(ps);
        }
    }
    scene_.date_month = sc["DateMonth"].as_int();
    scene_.date_day = sc["DateDay"].as_int();
    scene_.date_weekday = sc["DateWeekday"].as_int();
    scene_.day_window_visible = sc["DayWindowVisible"].as_bool();
    scene_.in_select_map = sc["InSelectMap"].as_bool();
    scene_.text_windows.clear();
    scene_.text_window = sc["TextWindow"].as_int();
    if (sc["TextWindows"].is_array())
        for (const auto& j : sc["TextWindows"].items()) {
            SceneState::TextWindow w;
            w.kind = j["Kind"].as_int();
            if (j["Box"].is_array())
                for (size_t i = 0; i < 4 && i < j["Box"].size(); ++i) w.box[i] = j["Box"].items()[i].as_int();
            w.speaker = j["Speaker"].as_int();
            w.name = j["Name"].as_string();
            w.source = j["Source"].as_string();
            scene_.text_windows[j["Number"].as_int()] = std::move(w);
        }
    scene_.database = {};
    if (const Json& j = sc["Database"]; j.is_object()) {
        auto& db = scene_.database;
        db.open = true;
        if (j["Entries"].is_array())
            for (const auto& e : j["Entries"].items()) db.entries.push_back(e.as_int());
        db.level = j["Level"].as_int();
        db.chosen = j["Chosen"].as_int(-1);
        db.page = j["Page"].as_int(-1);
        db.picture = j["Picture"].as_int(-1);
        db.prompt = j["Prompt"].as_int();
    }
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
    // Aozora 0x423570:8712 and the Majikoi family (0x451f40's loop over 0x62f438 → 0x41fdd0, S
    // 0x5570fc, A-1 0x47c3c1, BALDR SKY Dive1 0x5bbdb1: each passes 0x32) restore
    // looping SE with a 30-frame (0x32 = 500 ms) fade-in, at the saved pitch %.
    int se_restore_fade = profile_.has_aozora_scene() || profile_.is_majikoi_family() ? restore_fade : 0;
    for (const auto& [ch, l] : scene_.looping_se) {
        scene_.pending_audio.push_back({AudioKind::Se, ch, true, l.name, l.volume, true, se_restore_fade,
                                        profile_.is_majikoi_family() ? l.pitch : 100});
        if (vm_->baldr_2009 && ch >= SceneState::LoopVoice) scene_.pending_audio.back().voice_char = ch - SceneState::LoopVoice;
    }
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
    if (save["Scene"].is_object()) info["EventName"] = save["Scene"]["EventName"];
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

void Engine::restore_gear(const Json& vm) {
    std::vector<std::vector<int>> gear;
    std::vector<std::string> names;
    if (vm.has("Gear"))
        for (const auto& one : vm["Gear"].items()) {
            gear.emplace_back();
            for (const auto& value : one.items()) gear.back().push_back(value.as_int());
        }
    if (vm.has("GearSets"))
        for (const auto& one : vm["GearSets"].items()) names.push_back(one.as_string());
    gear_->restore(gear, names, battle_->difficulty ? battle_->difficulty() : 2);
}

bool Engine::load_gear(int slot) {
    const auto text = gear_ && gear_->ready() ? read_text_file(slot_path(slot)) : std::nullopt;
    if (!text) return false;
    bool ok = false;
    const Json save = Json::parse(*text, &ok);
    if (!ok) return false;
    restore_gear(save["Vm"]);
    return true;
}

bool Engine::load_from(int slot, std::vector<Json>* undo_stack) {
    auto text = read_text_file(slot_path(slot));
    if (!text) return false;
    bool ok = false;
    Json save = Json::parse(*text, &ok);
    if (!ok || !restore(save)) return false;
    forget_net();
    if (undo_stack) {
        undo_stack->clear();
        if (const Json& arr = save["UndoStack"]; arr.is_array()) {
            for (const auto& item : arr.items()) undo_stack->push_back(item);
        }
    }
    return true;
}

} // namespace nexas
