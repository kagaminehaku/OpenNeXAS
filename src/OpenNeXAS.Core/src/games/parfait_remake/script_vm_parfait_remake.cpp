// The builtins of Parfait Remake that Majikoi A's VM does not have (parfait_remake.h; id here = the script's + 0x400;
// 0x800 on: one Parfait Remake does not have either, + the number Aquarium gives it).
// Most of them are an older game's function that Majikoi A had dropped.
#include "opcodes.h"
#include "parfait_remake.h"
#include "script_vm.h"
#include "vm/script_vm_shared.h"

#include <algorithm>
#include <cstdlib>

namespace nexas {
bool ScriptVm::call_builtin_parfait_remake(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    argc = std::min(argc, static_cast<int>(args_.size()));
    std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);
    auto I = [&](int i) { return i < argc ? args[i].value : 0; };
    auto S = [&](int i) -> const std::string& {
        static const std::string empty;
        return i < argc && args[i].is_string ? resolve_str(prog, args[i].value) : empty;
    };
    auto majikoi = [&](uint32_t to) { return call_builtin_majikoi(prog, to, args, wait); };
    auto majikoi_s = [&](uint32_t to) {
        args_.insert(args_.end(), args.begin(), args.end());
        return call_builtin_majikoi_s(prog, to, static_cast<int>(args.size()), wait);
    };

    // A script's own table (SetConfigData), read again after a load.
    auto table = [&](int slot) -> const DatTable* {
        auto name = scene_.script_tables.find(slot);
        if (name == scene_.script_tables.end() || !load_script_table) return nullptr;
        auto& held = script_tables_[slot];
        if (held.first != name->second) held = {name->second, load_script_table(name->second)};
        return held.second.get();
    };
    auto motion = [&](Busy kind, int type, int ms, bool waits) { return start_effect(kind, I(0), type, ms, waits, wait); };
    // Characters start .. start + count of a text, as bytes.
    auto cut = [](const std::string& text, int start, int count) {
        const auto off = utf8_offsets(text);
        const int length = static_cast<int>(off.size()) - 1;
        start = std::clamp(start, 0, length);
        count = count < 0 ? length - start : std::min(count, length - start);
        return text.substr(off[start], off[start + count] - off[start]);
    };
    auto split = [&](const std::string& text, const std::string& by) {
        std::vector<std::string> parts;
        size_t from = 0;
        for (size_t at; !by.empty() && (at = text.find(by, from)) != std::string::npos; from = at + by.size())
            parts.push_back(text.substr(from, at - from));
        parts.push_back(text.substr(from));
        return parts;
    };

    // A new object of the scripts, in the place of what the layer had.
    auto new_layer = [&](int number, int x, int y, int flags) -> ImageLayer& {
        ImageLayer layer;
        layer.x = layer.put_x = layer.show_x = x;
        layer.y = layer.put_y = layer.show_y = y;
        layer.flags = flags;
        auto old = scene_.images.find(number);
        layer.sprite_serial = old != scene_.images.end() ? old->second.sprite_serial : ++scene_.next_sprite_serial;
        return scene_.images[number] = layer;
    };

    r_[0] = 0;
    switch (id) {
    case 0x409: return majikoi(builtin::GetDate); // the title's picture is one of day or night
    case 0x40a: r_[0] = 1; break; // a copy that may play
    case 0x40c: break;            // a line for the maker's log
    case 0x418: return majikoi(builtin::OpenSaveMenu);
    case 0x420: break; // no autosave waits to be loaded at the start
    case 0x426: scene_.script_tables[I(0)] = S(1); break;
    case 0x427: scene_.script_tables.erase(I(0)); break;
    case 0x428: case 0x429: { // (table, row, column)
        const DatTable* t = table(I(0));
        const bool inside = t && I(1) >= 0 && I(1) < t->count() && I(2) >= 0 && I(2) < t->columns();
        if (id == 0x429) r_[0] = alloc_str(inside ? t->get_str(I(1), I(2)) : std::string());
        else r_[0] = inside ? t->get_int(I(1), I(2)) : 0;
        break;
    }
    case 0x830: r_[0] = table(I(0)) ? table(I(0))->count() : 0; break;
    case 0x43f: return majikoi(builtin::ShowCursor);
    case 0x440: return majikoi(builtin::HideCursor);
    case 0x44f: // the number of the event that plays, for the event list and the save's text
        scene_.event_id = I(0);
        break;
    case 0x450: r_[0] = scene_.event_id; break;
    case 0x451: r_[0] = event_extra ? event_extra(I(0)) : -1; break;     // where the event happens (Event.dat column 6)
    case 0x452: r_[0] = event_char ? event_char(I(0), I(1)) : -1; break; // who is in it (from column 7 on)
    case 0x453: scene_.event_name = S(0); break;
    case 0x454: // (x, y, Event.dat row): the event's place and title beside the event list's button
        scene_.aozora_event_chip_x = I(0);
        scene_.aozora_event_chip_y = I(1);
        scene_.aozora_event_chip = I(2);
        break;
    case 0x455: scene_.aozora_event_chip = -1; break;
    case 0x45d: r_[0] = global_.seen_visuals.count(I(0)) ? 1 : 0; break;
    case 0x467: scene_.button_exit = true, scene_.button_exit_value = argc > 0 ? I(0) : -1; break; // the wait for a button ends
    case 0x46f: break; // (x, y, ?): the message window elsewhere, one line of one game
    case 0x46d: scene_.clear_message(); break; // the text goes, the window stays
    case 0x46e: // 0x5e28d0: a line shown without waiting now waits for the click
        if (scene_.message.text.empty()) break;
        scene_.message.end = MessageEnd::Click;
        wait = {WaitKind::Click, 0, 0, true};
        return true;
    // What only changes which of the player's functions work; ours always do.
    case 0x474: case 0x475: case 0x84c: case 0x84d: case 0x88c: case 0x88d: case 0x81f: break;
    case 0x88a: return majikoi(builtin::AllowFastForward);
    case 0x88b: return majikoi(builtin::NoFastForward);
    // (time, x %, y %, centre x, y, wait); the later games have it twice.
    case 0x47f: case 0x89b: return majikoi(builtin::BackgroundZoom);
    case 0x47e: // (time, x, y, wait), 99999 = where it is: the background picture alone moves
        if (I(1) != 99999) scene_.screen.bg_x = I(1);
        if (I(2) != 99999) scene_.screen.bg_y = I(2);
        scene_.screen.bg_move_ms = time_ms(I(0));
        scene_.screen.bg_move_easing = fade_easing(I(0));
        return start_effect(Busy::Zoom, 0, 0, scene_.screen.bg_move_ms, I(3) != 0, wait);
    case 0x482: return start_effect(Busy::Zoom, 0, 4, time_ms(I(0)), I(2) != 0, wait); // a flash of it: only its time
    case 0x484: return wait_effects(Busy::Zoom, 0, -1, false, wait);
    case 0x486: return wait_effects(Busy::Zoom, 0, 1, false, wait);
    case 0x488: return wait_effects(Busy::Zoom, 0, 3, false, wait);
    case 0x48b: r_[0] = scene_.background_row; break;
    case 0x48c: case 0x48d: // 0x5f3f40, 0x5f4030: the background picture's width, height
        if (background_size) r_[0] = id == 0x48c ? background_size().first : background_size().second;
        break;
    // 0x5f3af0 (time, value %, wait): the background's blit 0x10, from full to the value.
    case 0x481: return majikoi(builtin::BackgroundDarken);
    case 0x490: return majikoi(builtin::Transition0bc); // white fades (time, no wait)
    case 0x491: return majikoi(builtin::Transition0bd);
    // The same zoomed (time, x %, y %, centre x, y, no wait): Majikoi S's have an angle after the time.
    case 0x495: case 0x496: case 0x497: case 0x498:
        args.insert(args.begin() + std::min(argc, 1), Arg{});
        return majikoi_s(id == 0x495 ? 0x087 : id == 0x496 ? 0x088 : id == 0x497 ? 0x089 : 0x08a);
    // From one zoom to another (time, 2 x (x %, y %, centre x, y), no wait), with two angles there.
    case 0x49b:
        if (argc < 9) break;
        args.insert(args.begin() + 5, Arg{});
        args.insert(args.begin() + 1, Arg{});
        return majikoi_s(0x08d);
    // Rule fades (time, Rule%02d.fil, no wait).
    case 0x4b8: return majikoi(builtin::TransitionE2);
    case 0x4b9: return majikoi(builtin::TransitionE3);
    case 0x4ba: return majikoi(builtin::TransitionE4);
    case 0x4bb: return majikoi(builtin::TransitionE5);
    case 0x4a9: return majikoi(builtin::Transition0c0); // (time, no wait), drawn without its mosaic
    // The curtain from a side and the turning fade (time, direction, no wait): the plain ones.
    case 0x4b6: case 0x4b7: case 0x4bd: case 0x4c0:
        if (argc > 1) args.erase(args.begin() + 1);
        return majikoi(id == 0x4b6 ? builtin::TransitionE0 : id == 0x4b7 ? builtin::TransitionE1
                     : id == 0x4bd ? builtin::Transition0ba : builtin::Transition0bb);
    case 0x4c7: return majikoi(builtin::WaitTransition);
    case 0x8ed: return start_effect(Busy::Screen, 0, 1, time_ms(I(0)), I(2) != 0, wait); // sepia: only its time
    case 0x4e2: return majikoi(builtin::RadialLine);
    case 0x4d7: { // 0x5db370: (time, %, wait): how large the view shows everything, about its middle
        ScreenView& v = scene_.screen;
        v.zoom_x = v.zoom_y = I(1) / 100.0;
        v.zoom_ms = time_ms(I(0)), v.zoom_easing = fade_easing(I(0));
        return start_effect(Busy::Screen, 0, 0xa, v.zoom_ms, I(2) != 0, wait);
    }
    // Each waits for one kind of the screen's effects.
    case 0x4e5: case 0x4e6: case 0x4e7: case 0x4e8: case 0x4e9: case 0x4ea: case 0x4eb: case 0x4ec: case 0x4ed: case 0x4ee: case 0x4ef:
    case 0x4f0: case 0x4f1: case 0x4f2: case 0x4f3: case 0x4f4: case 0x4f5: case 0x4f6: case 0x4f7: case 0x4f8: case 0x4f9:
        return wait_effects(Busy::Screen, 0, static_cast<int>(id - 0x4e4), false, wait);
    case 0x4fa: r_[0] = static_cast<int>(-scene_.screen.dx); break;
    case 0x4fb: r_[0] = static_cast<int>(-scene_.screen.dy); break; // 0x5dbb60: how far the screen is scrolled down
    case 0x4fd: return majikoi(builtin::ShowStandEx);
    case 0x503: // (slot, time, x, y, queued, wait), 99999 = as it is
        if (argc > 3) {
            const StandOffset now = scene_.stand_offsets.count(I(0)) ? scene_.stand_offsets[I(0)] : StandOffset{};
            if (I(2) == 99999) args[2].value = now.x;
            if (I(3) == 99999) args[3].value = now.y;
        }
        return majikoi(builtin::OffsetStand);
    case 0x509: { // (slot, time, from, to, queued): from one angle to the other and back, for ever
        auto it = scene_.stands.find(I(0));
        if (it == scene_.stands.end()) break;
        const int ms = time_ms(I(1));
        const int serial = it->second.rotate_cycle.serial + 1;
        it->second.rotate_cycle = ms > 0 ? Pulse{static_cast<double>(I(2)), static_cast<double>(I(3)), ms, serial} : Pulse{};
        if (ms <= 0) scene_.stand_rotations[I(0)] = {(I(2) + I(3)) / 2.0, 0};
        break;
    }
    // Blurred, in blocks, cut: only their time.
    case 0x514: return motion(Busy::Stand, 0xc, stand_ms(I(1)), I(7) != 0);
    case 0x517: return motion(Busy::Stand, 0xf, stand_ms(I(1)), I(4) != 0);
    // Waits for a kind of a stand's motion (slot, -1 = any; whether it ends now).
    case 0x51b: return wait_effects(Busy::Stand, I(0), 0, I(1) != 0, wait);
    case 0x51c: return wait_effects(Busy::Stand, I(0), 1, I(1) != 0, wait);
    case 0x51d: return wait_effects(Busy::Stand, I(0), 3, I(1) != 0, wait);
    case 0x51e: return wait_effects(Busy::Stand, I(0), 2, I(1) != 0, wait);
    case 0x51f: case 0x520: case 0x521: case 0x522: case 0x523: case 0x524: case 0x525: case 0x526: case 0x527: case 0x528:
    case 0x529: case 0x52a: case 0x52b:
        return wait_effects(Busy::Stand, I(0), static_cast<int>(id - 0x51f) + 4, I(1) != 0, wait);
    case 0x52c: r_[0] = scene_.stands.count(I(0)) ? scene_.stands[I(0)].row : -1; break; // 0x5f1480: Stand.dat's row in the slot
    case 0x52d: r_[0] = stand_char_id ? stand_char_id(I(0)) : -1; break;
    // Where a stand is going, where it is now (the same here), its slot's place: x and y of each (0x5f1550-0x5f1810).
    case 0x52e: case 0x52f: case 0x530: case 0x531: case 0x532: case 0x533: {
        const bool vertical = (id - 0x52e) % 2 != 0, slot_only = id >= 0x532;
        if (!slot_only && !scene_.stands.count(I(0))) break;
        int x = 0, y = 0;
        if (stand_place) stand_place(I(0), x, y);
        if (auto it = scene_.stand_offsets.find(I(0)); !slot_only && it != scene_.stand_offsets.end()) x += it->second.x, y += it->second.y;
        r_[0] = vertical ? y : x;
        break;
    }
    // Eight characters each, 99999 = none, below 0 = all: whose face the message window shows (0x5dbd50).
    case 0x53b: case 0x53c:
        for (int i = 0; i < argc; ++i) {
            if (I(i) == 99999) continue;
            const int who = std::max(I(i), -1);
            if (id == 0x53c) scene_.hidden_faces.insert(who);
            else if (who < 0) scene_.hidden_faces.clear();
            else scene_.hidden_faces.erase(who);
        }
        break;
    // 0x5e40c0 (layer, file, animation, step, x, y, flags): one picture of an animation, standing still.
    case 0x53f: {
        const int step = I(3);
        if (argc > 3) args.erase(args.begin() + 3);
        const bool waits = majikoi(builtin::ShowSpm);
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) it->second.step = step;
        return waits;
    }
    case 0x540: { // (layer, font, text, x, y, r, g, b, flags, effect)
        ImageLayer& l = new_layer(I(0), I(3), I(4), I(8));
        l.text = S(2);
        l.text_font = S(1);
        l.fill_color = static_cast<uint32_t>((I(5) & 0xff) << 16 | (I(6) & 0xff) << 8 | (I(7) & 0xff));
        break;
    }
    case 0x542: { // (layer, left, top, right, bottom, r, g, b, flags, effect)
        ImageLayer& l = new_layer(I(0), I(1), I(2), I(8));
        l.fill_w = std::max(0, I(3) - I(1));
        l.fill_h = std::max(0, I(4) - I(2));
        l.fill_color = static_cast<uint32_t>((I(5) & 0xff) << 16 | (I(6) & 0xff) << 8 | (I(7) & 0xff));
        break;
    }
    case 0x97e: { // (layer, Stand.dat row, x, y, ?, flags, effect)
        ImageLayer& l = new_layer(I(0), I(2), I(3), I(5));
        l.file = "#stand:" + std::to_string(I(1));
        break;
    }
    // 0x5e63e0 (layer, time, x, y, queued, wait): pixels a frame in 1/100, for ever. 0x5e6530: the same along an angle.
    case 0x54b: case 0x54c:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            ImageLayer& l = it->second;
            if (id == 0x54b) {
                l.drift_x = I(2) * 256 / 100, l.drift_y = I(3) * 256 / 100, l.drift_ms = time_ms(I(1));
            } else {
                l.speed = I(2) * 256 / 100, l.speed_ms = time_ms(I(1));
                l.direction = static_cast<int>(static_cast<int64_t>(I(3)) * 65536 / 360);
            }
        }
        return motion(Busy::Layer, id == 0x54b ? 2 : 3, time_ms(I(1)), I(5) != 0);
    case 0x54f: return majikoi(builtin::ScaleLayer2);
    case 0x552: return majikoi(builtin::RotateLayerCycle);
    case 0x562: break; // cut to a rectangle: shown whole
    case 0x566: return majikoi(0x06a); // (layer, across, up-down): mirrored
    case 0x569: { // whether it is a button that can be pressed
        auto meta = scene_.button_meta.find(I(0));
        r_[0] = scene_.buttons.count(I(0)) != 0 && (meta == scene_.button_meta.end() || meta->second.clickable) ? 1 : 0;
        break;
    }
    // Waits for a kind of a layer's motion (layer, -1 = any; whether it ends now).
    case 0x56b: return wait_effects(Busy::Layer, I(0), -1, I(1) != 0, wait);
    case 0x56c: case 0x56d: case 0x56e: case 0x56f: case 0x570: case 0x571: case 0x572: case 0x573: case 0x574: case 0x575:
    case 0x576: case 0x577: case 0x578: case 0x579: case 0x57a: case 0x57b: case 0x57c: case 0x57d: case 0x57e:
        return wait_effects(Busy::Layer, I(0), static_cast<int>(id - 0x56c), I(1) != 0, wait);
    // A film on a layer, waited for to its end: Keiken Zero na Classmate, Ai Kiss FD, Aquarium.
    case 0x9c5: return wait_effects(Busy::Layer, I(0), 0x17, I(1) != 0, wait);
    case 0x55c: // 0x5e7b30: (layer, time, size, %, queued, wait): torn into columns; only its time
        return start_effect(Busy::Layer, I(0), 0xd, time_ms(I(1)), I(5) != 0, wait);
    case 0x580: return majikoi(builtin::LayerValue081); // 0x5e9420: (layer, x, y): where the picture's own corner lies
    case 0x581: case 0x582: return majikoi(builtin::LayerCenter); // of its size, of its turn (0x5e95d0)
    case 0x583: // (layer, animation, step, ?), below 0 = as it is
        if (I(1) >= 0) majikoi(builtin::SetSpmFrame);
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) it->second.step = argc > 2 ? I(2) : -1;
        break;
    case 0x584:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) r_[0] = it->second.frame;
        break;
    case 0x9ce: // how many animations it has
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end() && animation_count) r_[0] = animation_count(it->second.file);
        break;
    // The first number from one to the other (in steps) that no layer, no particle group has.
    case 0x58e: case 0x59e: {
        const int step = std::max(1, argc > 2 ? std::abs(I(2)) : 1), way = I(0) <= I(1) ? step : -step;
        r_[0] = -1;
        for (int at = I(0); way > 0 ? at <= I(1) : at >= I(1); at += way) {
            if (id == 0x58e ? scene_.images.count(at) != 0 : scene_.particle_sets.count(at) != 0) continue;
            r_[0] = at;
            break;
        }
        break;
    }
    case 0x5a0: break; // deletes an object of a kind no script makes
    // Planes (scene.h). From 100 on they hold what lies over everything: here layers of the first one.
    case 0x5a2:
        if (I(0) < 0) break;
        scene_.plane = I(0) < 100 ? I(0) : 0;
        if (scene_.plane != 0) scene_.planes[scene_.plane];
        break;
    case 0x5a3: { // 0x5b7750: deletes a plane (below 0: all) with what is on it, but not the first, not the current one
        if (I(0) == 0 || I(0) == scene_.plane) break;
        std::vector<int> gone;
        for (const auto& [number, p] : scene_.planes)
            if (number != 0 && number != scene_.plane && (I(0) < 0 || number == I(0))) gone.push_back(number);
        for (int number : gone) {
            auto on_it = [&](const auto& entry) { return entry.first / kPlaneStep == number; };
            erase_where(scene_.images, on_it);
            erase_where(scene_.stands, on_it);
            erase_where(scene_.stand_offsets, on_it);
            erase_where(scene_.particle_sets, on_it);
            erase_where(scene_.buttons, [&](int id_) { return id_ / kPlaneStep == number; });
            scene_.planes.erase(number);
        }
        break;
    }
    case 0x5a4: case 0x5a5: // 0x5b7d20, 0x5b7d80: shown, hidden
        if (auto it = scene_.planes.find(I(0)); it != scene_.planes.end()) it->second.hidden = id == 0x5a5;
        break;
    case 0x5a6: { // 0x5b7de0 (time, x, y, wait): the plane moves
        if (scene_.plane == 0 && !scene_.planes.count(0) && I(1) == 0 && I(2) == 0) break;
        Plane& p = scene_.planes[scene_.plane];
        p.x = I(1), p.y = I(2);
        p.move_ms = time_ms(I(0)), p.move_easing = fade_easing(I(0));
        return start_effect(Busy::Screen, 0, 0x16, p.move_ms, I(3) != 0, wait);
    }
    case 0x5a8: case 0x5a9: r_[0] = scene_.plane; break;
    case 0x5ae: { // (row, time): the track gives way to another
        std::vector<Arg> play(7, Arg{});
        play[0] = args.empty() ? Arg{-1, false} : args[0];
        play[1].value = I(1);
        play[2].value = play[4].value = 100;
        current_bgm_row_ = play[0].value;
        args = std::move(play);
        return majikoi_s(0x17e);
    }
    case 0x5b7: return majikoi_s(0x189);              // (name, volume, pan, speed, wait)
    case 0x5b8: return majikoi(builtin::PlaySeChannel); // (channel, name, volume, pan, speed, once)
    case 0x5bf: return majikoi(builtin::WaitSe);
    case 0x5c0:
        for (const auto& [key, until] : busy_)
            if (std::get<0>(key) == static_cast<int>(Busy::Se) && std::get<1>(key) == I(0) && until > now()) r_[0] = 1;
        break;
    case 0x5c4: // (character, file, ?)
        if (!args.empty()) args.erase(args.begin());
        return majikoi_s(0x1a4);
    case 0x5c1: // 0x5f2fb0: one of the system's seven sounds
        if (I(0) >= 0 && I(0) <= 6) scene_.pending_audio.push_back({AudioKind::SystemSe, I(0), true});
        break;
    case 0x5c7: break;
    case 0x5d2: { // 0x59e530 (what for, character): -1 the settings' character, -2 any
        const std::string name = system_voice_file ? system_voice_file(I(0), argc > 1 ? I(1) : -1) : std::string();
        if (!name.empty()) scene_.pending_audio.push_back({AudioKind::SystemVoice, 0, true, name, 100, false, 0});
        break;
    }
    case 0x5d7: r_[0] = alloc_str(cut(S(0), 0, I(1)) + S(2) + cut(S(0), I(1), -1)); break; // (text, place, what goes in there)
    case 0xa3f: { // Girls Frantic Clan (text, between, n): the nth part, and how many there are
        const auto parts = split(S(0), S(1));
        r_[0] = alloc_str(I(2) >= 0 && I(2) < static_cast<int>(parts.size()) ? parts[I(2)] : std::string());
        break;
    }
    case 0xa40: r_[0] = static_cast<int>(split(S(0), S(1)).size()); break;
    case 0xa4d: break; // a trophy of the shop's client
    default:
        ++unhandled_[id];
        break;
    }
    return false;
}

bool ScriptVm::call_builtin_on_plane(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    argc = std::min(argc, static_cast<int>(args_.size()));
    std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);
    const int first = scene_.plane * kPlaneStep, background = first + kPlaneBackground;
    auto I = [&](int i) { return i < argc ? args[i].value : 0; };
    auto call = [&](uint32_t to, const std::vector<Arg>& with) {
        args_.insert(args_.end(), with.begin(), with.end());
        on_plane_ = true;
        const bool waits = call_builtin_majikoi_a(prog, to, static_cast<int>(with.size()), wait);
        on_plane_ = false;
        return waits;
    };
    auto numbers = [](std::initializer_list<int> values) {
        std::vector<Arg> list;
        for (int v : values) list.push_back(Arg{v, false});
        return list;
    };

    if (scene_.plane != 0) {
        Plane& plane = scene_.planes[scene_.plane];
        switch (id) {
        case 0x076: { // the background (row, filter, 3 values): a layer below all others
            r_[0] = 0;
            plane.background_row = I(0);
            plane.dx = plane.dy = 0, plane.scroll_ms = 0;
            scene_.images.erase(background);
            if (I(0) < 0) return false;
            global_.seen_visuals.insert(I(0));
            const bool waits = call(0x131, numbers({background, I(0), 0, 0, 0, I(1), I(2), I(3), I(4)}));
            scene_.images[background].file = "#background:" + std::to_string(I(0));
            return waits;
        }
        case 0x077:
            r_[0] = 0;
            plane.background_row = -1;
            scene_.images.erase(background);
            return false;
        case 0x0d0: // its scroll (time, x, y, wait)
            r_[0] = 0;
            plane.dx = -I(1), plane.dy = -I(2);
            plane.scroll_ms = time_ms(I(0)), plane.scroll_easing = fade_easing(I(0));
            return start_effect(Busy::Screen, 0, 0x10, plane.scroll_ms, I(3) != 0, wait);
        case 0x47e: { // the background moves, is zoomed
            const auto at = scene_.images.find(background);
            if (at == scene_.images.end()) return false;
            return call(0x135, numbers({background, I(0), I(1) != 99999 ? I(1) : static_cast<int>(at->second.x),
                                        I(2) != 99999 ? I(2) : static_cast<int>(at->second.y), 0, I(3)}));
        }
        case 0x47f: case 0x89b:
            if (I(3) != -999999 && I(4) != -999999) call(0x581, numbers({background, I(3), I(4)}));
            return call(0x139, numbers({background, I(0), I(1), I(2), 0, I(5)}));
        case 0x48b: r_[0] = plane.background_row; return false;
        case 0x48c: return call(0x173, numbers({background}));
        case 0x48d: return call(0x174, numbers({background}));
        default: break;
        }
    }
    if (id < 0x0ed || (id >= 0x47c && id <= 0x48d) || id == 0x89b || argc == 0) return call(id, args); // of the first picture

    if (I(0) >= 0) {
        args[0].value += first;
        if (id == 0x0f0) args[1].value += first; // from one slot to the other
        return call(id, args);
    }
    // All stands, all layers, all groups: this plane's.
    std::vector<int> all;
    auto gather = [&](const auto& map) {
        for (const auto& entry : map)
            if (entry.first / kPlaneStep == scene_.plane && entry.first != background) all.push_back(entry.first);
    };
    if (id == 0x0ef || id == 0x0f3) gather(scene_.stands);
    else if (id == 0x134) gather(scene_.images);
    else if (id == 0x17b) gather(scene_.particle_sets);
    else return call(id, args);
    r_[0] = 0;
    bool waits = false;
    for (int number : all) {
        args[0].value = number;
        waits = call(id, args) || waits;
    }
    return waits;
}

} // namespace nexas
