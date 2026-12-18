#include "engine.h"

namespace nexas {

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
//   Hit {X, Y} → {Id} (-1 = none)                             History → [{Speaker, Text, Voice}]
//   Button {Row}   Visual {Row}   Thumbnail {Row}   Voice {Name}
//   Cg   Music   EventList {Replay}   EventSeen {File, Function} → {Ok}
//   PlayBgm {Row, BgmPlaying} → audio commands               Volumes {Bgm, Se, Voice} → {Bgm}
//   Capture {AtChoice} → save | null      Restore {Save} → {Ok}
//   Save {Slot, AtChoice} → {Ok}          SaveInfo {Slot} → {Time, Summary, AtChoice} | null
//   Load {Slot} → {Ok, AtChoice}          SaveGlobal
Json Engine::call(const Json& r) {
    const std::string& op = r["Op"].as_string();

    if (op == "Frame") return frame(r["Skipping"].as_bool(), r["BgmPlaying"].as_bool());
    if (op == "Pieces") return layer_pieces(piece_layer(r));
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
    if (op == "Profile") return profile_.to_json();
    if (op == "History") return history();
    if (op == "Button") return button(r["Row"].as_int());
    if (op == "Visual") return visual_images(r["Row"].as_int());
    if (op == "Thumbnail") return visual_thumbnail(r["Row"].as_int());
    if (op == "Voice") return voice_file(r["Name"].as_string());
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
