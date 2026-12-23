#include "engine.h"

#include <algorithm>
#include <cstdlib>

namespace nexas {

Json asset_json(const AssetRef& ref); // engine_json.cpp

// Verified in the exe with pedis.py: the builtin dispatcher table is at 0x5f607c.
// Entry 0xa2 -> 0x5f4648 reads [esi] and [esi+4] and ignores [esi+8], calling 0x6234b0.
// Entry 0xa6 -> 0x5f4691 calls 0x623150 taking one argument.
// Display builtin 0x45 -> 0x5f3a1c -> 0x6272d0 uses its own layer table and literal filename,
// not the 0xa2 buffer table. Raw Pieces (Frame) semantics stay unchanged; PiecesAnim mirrors
// Game::animated's animation-id lookup at tick 0 and reports whether a file is missing, invalid,
// has an empty frame, or resolves to pieces.

static Json ok(bool value) {
    Json j = Json::object();
    j["Ok"] = value;
    return j;
}

static ImageLayer piece_layer(const Json& j) {
    ImageLayer l;
    l.file = j["File"].as_string();
    l.frame = j["Frame"].as_int();
    if (j.has("Effect")) l.effect = Engine::effect_from_json(j["Effect"]);
    return l;
}

// Operations (argument names are case-sensitive):
//   Open {GameDir, SaveDir} → {Ok, ScriptNames, Events}      Close      Profile → GameProfile::to_json
//   Start {File, Function} → {Ok}
//   Run → {Kind, Ms, Ended, Program, MessageWasRead}          Resume {Value?}
//   Frame {Skipping, BgmPlaying} → render state + one-shot events + audio commands
//   Pieces {File, Frame, Effect} → [{Archive, File, Src, Dest, Effect}]
//   PiecesAnim {File, Animation, Flags?, Effect?} → {Found, Status, Animation, Frame, Pieces}
//   Hit {X, Y} → {Id} (-1 = none)                             History → [{Speaker, Text, Voice}]
//   Button {Row}   Visual {Row}   Thumbnail {Row}   Voice {Name}   SeFile {Name}   BgmFile {Row}
//   Cg   Music   EventList {Replay}   EventSeen {File, Function} → {Ok}
//   PlayBgm {Row, BgmPlaying} → audio commands               Volumes {Bgm, Se, Voice} → {Bgm}
//   Capture {AtChoice} → save | null      Restore {Save} → {Ok}
//   Save {Slot, AtChoice} → {Ok}          SaveInfo {Slot} → {Time, Summary, AtChoice} | null
//   Load {Slot} → {Ok, AtChoice}          SaveGlobal
Json Engine::call(const Json& r) {
    const std::string& op = r["Op"].as_string();

    if (op == "Frame") return frame(r["Skipping"].as_bool(), r["BgmPlaying"].as_bool());
    if (op == "Pieces") return layer_pieces(piece_layer(r));
    if (op == "PiecesAnim") {
        ImageLayer layer = piece_layer(r);
        if (r.has("Animation")) layer.frame = r["Animation"].as_int(layer.frame);
        layer.flags = r["Flags"].as_int(0);
        const int requested = layer.frame;
        bool found = false, invalid = false, frame_empty = false;
        int display_frame = layer.frame;
        const SpmFile* spm = nullptr;
        if (layer.is_spm()) {
            AssetRef ref = find(layer.file, {"System", "Stand"});
            found = ref.valid();
            if (found) {
                spm = load_spm(layer.file);
                if (!spm) {
                    invalid = true;
                } else {
                    if ((profile().generation == Generation::Majikoi || profile().generation == Generation::MajikoiS) &&
                        layer.frame >= 0 && layer.frame < static_cast<int>(spm->animations.size())) {
                        // Same mapping as Game::animated at animation time 0.
                        int frame_index = spm->animations[layer.frame].frame_at(0, (layer.flags & 0x400) == 0);
                        if (frame_index >= 0) layer.frame = frame_index;
                    }
                    display_frame = layer.frame;
                    if (spm->is_ani && display_frame >= 0 && display_frame < static_cast<int>(spm->animations.size())) {
                        int frame_index = spm->animations[display_frame].frame_at(0, true);
                        if (frame_index >= 0) display_frame = frame_index;
                    }
                    if (!spm->frames.empty())
                        frame_empty = spm->frames[std::clamp(display_frame, 0, static_cast<int>(spm->frames.size()) - 1)].parts.empty();
                }
            }
        } else if (layer.is_nmv()) {
            AssetRef ref = find(layer.file, {"Effect", "System", "Visual", "Bg"});
            found = ref.valid();
            if (found) {
                const NmvFile* nmv = load_nmv(layer.file);
                if (!nmv) {
                    invalid = true;
                } else {
                    int frame_index = nmv->frame_at(0, (layer.flags & 0x400) == 0);
                    if (frame_index >= 0) {
                        layer.frame = frame_index;
                        display_frame = frame_index;
                    }
                }
            }
        } else if (layer.file.rfind("#visual:", 0) == 0) {
            int row = std::atoi(layer.file.c_str() + 8);
            const DatTable* visual = visual_table();
            if (visual && row >= 0 && row < visual->count())
                found = find(visual->get_str(row, 8), {"Visual", "Bg", "System"}).valid();
        } else {
            found = find(layer.file, {"System", "Visual", "Bg", "Stand", "Effect"}).valid();
        }
        Json pieces = layer_pieces(layer);
        Json out = Json::object();
        out["Found"] = found;
        out["Status"] = !found ? "missing" : invalid ? "invalid" : frame_empty ? "empty" : pieces.size() == 0 ? "unresolved" : "ok";
        out["Animation"] = requested;
        out["Frame"] = display_frame;
        out["Pieces"] = pieces;
        return out;
    }
    if (op == "Hit") {
        Json j = Json::object();
        j["Id"] = hit_button(r["X"].as_double(), r["Y"].as_double());
        return j;
    }
    if (op == "Run") {
        VmWait w = run();
        Json j = Json::object();
        j["Kind"] = static_cast<int>(w.kind);
        j["Ms"] = w.ms;
        j["Ended"] = vm_->is_ended();
        j["Program"] = vm_->program() ? vm_->program()->name : "";
        j["MessageWasRead"] = scene_.message_was_read;
        return j;
    }
    if (op == "Resume") {
        if (r.has("Value") && !r["Value"].is_null()) resume(r["Value"].as_int());
        else resume();
        return Json();
    }
    if (op == "Parts") {
        Json arr = Json::array();
        for (const auto& p : GameProfile::list_parts(r["GameDir"].as_string())) {
            Json item = Json::object();
            item["Id"] = p.id;
            item["Title"] = p.title;
            item["Exe"] = p.exe;
            item["SystemArchive"] = p.system_archive;
            item["Generation"] = generation_name(p.generation);
            item["Playable"] = p.playable;
            arr.push_back(std::move(item));
        }
        return arr;
    }
    if (op == "Open") {
        std::string part = r.has("Part") ? r["Part"].as_string() : "";
        Json j = ok(open(r["GameDir"].as_string(), r["SaveDir"].as_string(), part));
        j["ScriptNames"] = script_names();
        j["Events"] = events();
        return j;
    }
    if (op == "Close") {
        close();
        return Json();
    }
    if (op == "Start") return ok(start(r["File"].as_string(), r["Function"].as_int()));
    if (op == "Profile") {
        Json j = profile_.to_json();
        j["LatinFont"] = program_text_.latin();
        return j;
    }
    if (op == "History") return history();
    if (op == "Button") return button(r["Row"].as_int());
    if (op == "Visual") return visual_images(r["Row"].as_int());
    if (op == "Thumbnail") return visual_thumbnail(r["Row"].as_int());
    if (op == "Voice") return voice_file(r["Name"].as_string());
    // Resolve media for diagnostics without changing the playing track or draining pending audio.
    if (op == "SeFile" || op == "BgmFile") {
        AudioRequest audio;
        audio.kind = op == "SeFile" ? AudioKind::Se : AudioKind::Bgm;
        audio.has_name = true;
        audio.name = r["Name"].as_string();
        audio.channel = r["Row"].as_int();
        return asset_json(audio_file(audio));
    }
    if (op == "Cg") return cg_entries();
    if (op == "Music") return music_entries();
    if (op == "EventList") return event_entries(r["Replay"].as_bool());
    if (op == "EventSeen") return ok(event_seen(r["File"].as_string(), r["Function"].as_int()));
    if (op == "PlayBgm") {
        play_bgm(r["Row"].as_int());
        return process_audio(false, r["BgmPlaying"].as_bool());
    }
    if (op == "Volumes") {
        Json j = Json::object();
        j["Bgm"] = static_cast<double>(set_volumes(static_cast<float>(r["Bgm"].as_double(1)),
                                                   static_cast<float>(r["Se"].as_double(1)),
                                                   static_cast<float>(r["Voice"].as_double(1))));
        return j;
    }
    if (op == "Capture") return capture(r["AtChoice"].as_bool());
    if (op == "Restore") return ok(restore(r["Save"]));
    if (op == "Save") return ok(save_to(r["Slot"].as_int(), r["AtChoice"].as_bool()));
    if (op == "SaveInfo") return save_info(r["Slot"].as_int());
    if (op == "Load") {
        bool loaded = load_from(r["Slot"].as_int());
        Json j = ok(loaded);
        j["AtChoice"] = loaded && !scene_.choices.empty();
        return j;
    }
    if (op == "SaveGlobal") {
        save_global();
        return Json();
    }

    Json err = Json::object();
    err["Error"] = "unknown operation " + op;
    return err;
}

} // namespace nexas
