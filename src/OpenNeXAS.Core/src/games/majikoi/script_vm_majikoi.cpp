// The マジこい！ generation's builtins (まじこい.exe dispatcher 0x43d620).
#include "script_vm.h"
#include "baldr_layers.h"
#include "vm/script_vm_shared.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <memory>
#include <utility>

namespace nexas {

namespace {
// A clean copy of a BALDR occupied-show record for the existing sprite's live state; the copy
// never holds a snapshot itself (no cycles).
std::shared_ptr<ImageLayer> layer_snapshot(const ImageLayer& layer) {
    auto p = std::make_shared<ImageLayer>(layer);
    p->live.reset();
    return p;
}
// Write a record field on the layer and on its live drawable snapshot when one exists. A shared
// snapshot (e.g. a copied scene) is cloned first so other copies keep the old drawable.
template <class F>
void write_layer(ImageLayer& layer, F&& set) {
    set(layer);
    if (!layer.live) return;
    if (layer.live.use_count() > 1) layer.live = layer_snapshot(*layer.live);
    set(*layer.live);
}
const ImageLayer& shown_layer(const ImageLayer& layer) { return layer.live ? *layer.live : layer; }
} // namespace

// Returns true when the script has to wait (wait is filled in).
bool ScriptVm::call_builtin(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    if (generation == Generation::Aozora && fossette) return call_builtin_fossette(prog, id, argc, wait);
    if (generation == Generation::Aozora) return call_builtin_aozora(prog, id, argc, wait);
    if (generation == Generation::Parfait && platinum) return call_builtin_platinum(prog, id, argc, wait);
    if (generation == Generation::Parfait && force) return call_builtin_force(prog, id, argc, wait);
    if (generation == Generation::Parfait) return call_builtin_parfait(prog, id, argc, wait);
    if (generation == Generation::MajikoiS) return call_builtin_majikoi_s(prog, id, argc, wait);
    if (generation == Generation::MajikoiA) return call_builtin_majikoi_a(prog, id, argc, wait);
    argc = std::min(argc, static_cast<int>(args_.size()));
    std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);
    // BALDR SKY Dive1's RunChoice (0x6201f0) has only Dive2's last argument, whether to autosave here (0x635900).
    if (baldr_sky && id == builtin::RunChoice && args.size() == 1) args.insert(args.begin(), 3, Arg{});
    if (baldr_2009)
        if (auto waits = call_builtin_baldr_2009(prog, id, args, wait)) return *waits;
    if (sakahari)
        if (auto waits = call_builtin_sakahari(prog, id, args, wait)) return *waits;
    if (baldr_sky) return call_builtin_baldr(prog, id, args, wait);
    return call_builtin_majikoi(prog, id, args, wait);
}

// BALDR SKY (Steam Script.pac). The Steam scripts use the newer builtin ids, while the
// Dive1 exe (2009-05-29) keeps its older dispatcher table at 0x5f607c
// (0x5f34f2 cmp eax, 0x192; 0x5f34fd jmp dword ptr [eax*4 + 0x5f607c]). Each id here is
// matched individually to its older slot by adjacent anchors, arity and behavior:
//   0x159 Message (4 args) -> table[0x157] -> 0x5f4709 -> 0x622ae0; 0x158 ClearMessage ->
//   table[0x156] -> 0x5f4775 -> 0x622940 (wait 0x800); 0x15e SetSysVar (2) -> table[0x15c] ->
//   0x5f5aad -> 0x61d6c0; 0x174 PlaySe (5) -> table[0x172] -> 0x5f5d26 -> 0x61cbe0;
//   0x177 StopSe (3) -> table[0x175] -> 0x5f5da3 -> 0x61caf0; 0x17b StopSeNow (1) ->
//   table[0x179] -> 0x5f5e03 -> 0x61ca60; 0x107 SpeedLine (11) -> table[0x105] -> 0x5ebfe0;
//   0x108 RadialLine (13) -> table[0x106] -> 0x5ec080. Low ids are identity-mapped
//   (0x003/0x00c/0x00e anchors): 0x00d (string, index) -> table[0x00d] -> 0x5f35d4 ->
//   0x5eefd0, value epilogue 0x5f603d.
bool ScriptVm::call_builtin_baldr(const ScriptProgram& prog, uint32_t id, const std::vector<Arg>& args, VmWait& wait) {
    const int n = static_cast<int>(args.size());
    auto I = [&](int i) { return i < n ? args[i].value : 0; };
    auto text = [&](int i) { return i < n && args[i].is_string ? prog.str(args[i].value) : std::string(); };
    // The builtins of the same engine that later games' VMs know under another number.
    auto again = [&] {
        args_.insert(args_.end(), args.begin(), args.end());
        return n;
    };
    auto remake = [&](uint32_t to) { return call_builtin_parfait_remake(prog, to, again(), wait); };
    auto majikoi_s = [&](uint32_t to) { return call_builtin_majikoi_s(prog, to, again(), wait); };
    // A layer's record is always written; its sprite is made only where there is none.
    auto show = [&](ImageLayer& layer) {
        const auto old = scene_.images.find(I(0));
        if (old != scene_.images.end()) {
            layer.sprite_serial = old->second.sprite_serial;
            layer.live = old->second.live ? old->second.live : layer_snapshot(old->second);
        } else {
            layer.sprite_serial = ++scene_.next_sprite_serial;
        }
        scene_.images[I(0)] = layer;
        r_[0] = 0;
    };
    auto placed = [&](int x, int y, int flags, int effect) {
        ImageLayer layer;
        layer.put_x = layer.show_x = layer.x = I(x);
        layer.put_y = layer.show_y = layer.y = I(y);
        layer.flags = I(flags);
        layer.effect = ImageEffect{I(effect), I(effect + 1), I(effect + 2), I(effect + 3)};
        return layer;
    };
    auto of_layer = [&](auto&& set) {
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) write_layer(it->second, set);
    };
    auto of_stand = [&](auto&& set) {
        if (auto it = scene_.stands.find(I(0)); it != scene_.stands.end()) set(it->second);
    };
    switch (id) {
    case 0x00d: {
        // (string, index) -> unsigned byte at index; 0 when the unsigned index is
        // out of range (0x5eefd0: jb against length at +0x14, then movzx byte).
        // Dive1 indexes raw script bytes; stored strings are UTF-8, so only
        // single-byte input (where the encodings coincide, as at every observed
        // Steam site) is handled here rather than guessing an encoding.
        r_[0] = 0;
        if (n > 0 && args[0].is_string) {
            const std::string& s = prog.str(I(0));
            int idx = I(1);
            bool single_byte = true;
            for (unsigned char c : s)
                if (c >= 0x80) { single_byte = false; break; }
            if (single_byte && idx >= 0 && idx < static_cast<int>(s.size()))
                r_[0] = static_cast<unsigned char>(s[static_cast<size_t>(idx)]);
        }
        break;
    }
    case 0x015: // Dive1 0x5f388e -> 0x5f0260: nonzero selects debug logging, no modal wait.
        r_[0] = 0;
        if (I(1) != 0) return false;
        scene_.info_box = n && args[0].is_string ? prog.str(I(0)) : "";
        wait = {WaitKind::Click, 0};
        return true;
    case 0x047: {
        // Dive1 table[0x44] 0x5f17dc -> 0x624620 -> 0x5f91e0 -> 0x5d9850: a line of text as a layer. (layer, font, text,
        // pixels between the letters, x, y, r, g, b, flags, effect and its three values)
        ImageLayer layer = placed(4, 5, 9, 10);
        layer.text_font = text(1);
        layer.text = text(2);
        layer.text_gap = I(3);
        layer.fill_color = static_cast<uint32_t>((I(6) & 0xff) << 16 | (I(7) & 0xff) << 8 | (I(8) & 0xff));
        show(layer);
        break;
    }
    // Dive2's addresses from here to 0x186.
    case 0x048: { // 0x63a020: as 0x047, one letter given by the two bytes of its Shift-JIS code (2, 3), no gap
        ImageLayer layer = placed(4, 5, 9, 10);
        std::string letter{static_cast<char>(I(2)), static_cast<char>(I(3))};
        layer.text = sjis_to_utf8(letter.substr(0, letter.find('\0')));
        layer.text_font = text(1);
        layer.fill_color = static_cast<uint32_t>((I(6) & 0xff) << 16 | (I(7) & 0xff) << 8 | (I(8) & 0xff));
        show(layer);
        break;
    }
    case 0x04b: { // 0x63a590 (layer, stand slot, left, top, right, bottom, x, y, flags, effect, 3 values): a piece of the stand
        ImageLayer layer = placed(6, 7, 8, 9);
        const auto stand = scene_.stands.find(I(1));
        if (stand != scene_.stands.end()) layer.file = "#stand:" + std::to_string(stand->second.row);
        for (int k = 0; k < 4; ++k) layer.cut[k] = I(2 + k);
        show(layer);
        break;
    }
    case 0x04d: { // 0x63aaf0 (layer, Stand.dat row, prefix, x, y, flags, effect, 3 values): the picture named after that row's face
        ImageLayer layer = placed(3, 4, 5, 6);
        layer.file = text(2) + (stand_face_file ? stand_face_file(I(1)) : std::string());
        show(layer);
        break;
    }
    case 0x035: // 0x6067f0, 0x606800: [0x832c8a] = 0 / 1, no face in the message window (CFace's draw 0x61ff10)
        r_[0] = 0;
        scene_.hidden_faces.erase(-1);
        break;
    case 0x036:
        r_[0] = 0;
        scene_.hidden_faces.insert(-1);
        break;
    case 0x03a: // 0x6069f0: skipping at full speed; 0x606830: the scene is being made again after a load. The scripts leave out
    case 0x03b: // the loops of their effects then, which here run with no time passing.
        r_[0] = 0;
        break;
    case 0x041: case 0x042: case 0x043: // 0x606ce0, 0x606d20, 0x606d60: red, green, blue of a row of FontColor.dat
        r_[0] = font_colour ? font_colour(I(0), static_cast<int>(id - 0x041)) << 4 : 0;
        break;
    case 0x059: { // 0x637830 (layer, time, yaw, pitch in 1/100 degree a frame, queued, wait): it goes on turning. An hour of it here.
        constexpr int Hour = 3600 * 1000;
        const double yaw = I(2) * 0.6 * 3600, pitch = I(3) * 0.6 * 3600;
        r_[0] = 0;
        if (scene_.images.count(I(0))) {
            of_layer([&](ImageLayer& l) { l.yaw = yaw, l.pitch = pitch, l.turn_ms = Hour; });
            queue_sprite_action(scene_, false, I(0), I(4) != 0, QueuedSpriteAction::Kind::Turn, Hour, 0, 0, 0, yaw, pitch);
        }
        if (start_effect(Busy::Layer, I(0), 8, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    }
    case 0x05d: // 0x637d70: as 0x05c, the columns
        of_layer([&](ImageLayer& l) { l.wave.raster_type = 1; });
        return call_builtin_majikoi(prog, builtin::LayerWave, args, wait);
    case 0x060: case 0x136: { // 0x6380d0, 0x631850 (layer / slot, time, pixels, % of the rows, queued, wait)
        const bool stand = id == 0x136;
        const int ms = stand ? stand_ms(I(1)) : time_ms(I(1));
        auto set = [&](auto& s) {
            s.wave.raster_type = 0;
            s.wave.noise = I(2), s.wave.noise_rate = I(3), s.wave.noise_ms = ms, s.wave.noise_easing = fade_easing(I(1));
        };
        r_[0] = 0;
        if (stand) of_stand(set);
        else of_layer(set);
        if (start_effect(stand ? Busy::Stand : Busy::Layer, I(0), stand ? 0xb : 0xd, ms, I(5) != 0, wait)) return true;
        break;
    }
    case 0x062: case 0x138: { // 0x6382f0, 0x631ad0 (layer / slot, time, pattern, strength %, distance, copies, queued, wait)
        const bool stand = id == 0x138;
        const int ms = stand ? stand_ms(I(1)) : time_ms(I(1));
        auto set = [&](auto& s) {
            s.blur = SpriteBlur{I(2), I(3) * 256 / 100, I(4), std::max(1, I(5)), ms, fade_easing(I(1))};
        };
        r_[0] = 0;
        if (stand) of_stand(set);
        else of_layer(set);
        if (start_effect(stand ? Busy::Stand : Busy::Layer, I(0), stand ? 0xc : 0xe, ms, I(7) != 0, wait)) return true;
        break;
    }
    case 0x063: return call_builtin_majikoi_a(prog, 0x149, again(), wait); // 0x638420: the copies it leaves behind
    case 0x07f: // 0x6391e0
        r_[0] = 0;
        return wait_effects(Busy::Layer, I(0), 0x11, I(1) != 0, wait);
    case 0x08a: case 0x08b: { // 0x639390, 0x6393d0: where the picture begins, from the layer's place
        auto it = scene_.images.find(I(0));
        r_[0] = it != scene_.images.end() && layer_box ? layer_box(it->second.live ? *it->second.live : it->second)[id - 0x08a] : 0;
        break;
    }
    case 0x14c: case 0x14d: r_[0] = stand_box ? stand_box(I(0))[id - 0x14c] : 0; break; // 0x632800, 0x632770: a stand's left, top
    case 0x154: case 0x155: r_[0] = stand_box ? stand_box(I(0))[id - 0x152] : 0; break; // 0x632640, 0x632690: its width, height
    case 0x0a1: case 0x0a2: case 0x0a6: // 0x635cc0, 0x635da0, 0x635b80 (CBufferObject): pictures kept read, and let go
        r_[0] = 0;
        break;
    case 0x0b3: // 0x6351a0 (time, value %, wait): the background whitens (blit 0x20), as 0x0b2 darkens it
        if (call_builtin_majikoi(prog, builtin::BackgroundDarken, args, wait)) {
            scene_.screen.bg_blit = 0x20;
            return true;
        }
        scene_.screen.bg_blit = 0x20;
        break;
    case 0x0c1: return remake(0x495); // 0x634130, 0x633890: out of black, to black, zoomed
    case 0x0c2: return remake(0x496);
    case 0x0c7: return remake(0x49b); // 0x634280, 0x634450: from one picture to the other, both zoomed; the second one turned too
    case 0x0ce: return majikoi_s(0x08d);
    case 0x0d1: return majikoi_s(0x090); // 0x634530, 0x633b50 (CMosaicFade): out of white, to white
    case 0x0d2: return majikoi_s(0x091);
    case 0x0f7: case 0x0f9: { // 0x603840, 0x6038e0 (time, pixels, frequency, speed, wait): 0x0f6 and 0x0f8 for the columns
        ScreenView::ColumnWave& w = id == 0x0f7 ? scene_.screen.col_wave : scene_.screen.col_vwave;
        w.amp = I(1), w.freq = I(2), w.speed = I(3), w.ms = time_ms(I(0)), w.easing = fade_easing(I(0));
        r_[0] = 0;
        if (start_effect(Busy::Screen, 0, id == 0x0f7 ? 4 : 6, w.ms, I(4) != 0, wait)) return true;
        break;
    }
    case 0x0fd: return remake(0x4d7); // 0x603a30 (time, %, wait): how large the view shows everything
    case 0x113: // 0x604020
        r_[0] = 0;
        return wait_effects(Busy::Screen, 0, 9, false, wait);
    case 0x170: // 0x62fa20 (character, file): a voice without a line
        r_[0] = 0;
        if (text(1).empty()) break;
        scene_.pending_audio.push_back({AudioKind::Voice, 0, true, text(1), 100, false, 0});
        scene_.pending_audio.back().voice_char = I(0);
        break;
    case 0x179: case 0x17a: // 0x5d68d0, 0x5d6910 (channel, time, value): a sound's pan, its speed. The mixer has neither.
        r_[0] = 0;
        break;
    case 0x186: return remake(0x5ae); // 0x6087f0 (Bgm.dat row, time): the track gives way to another
    case 0x08c:
    case 0x08d:
    case 0x08f:
        r_[0] = baldr_layer_query(scene_, id, I(0), I(1), layer_size);
        break;
    case 0x103:
    case 0x104: {
        r_[0] = 0;
        // Dive1 table[0x102] 0x5f6484 -> 0x5f5163 -> 0x5ebf50 -> 0x5c2de0, 4 args.
        // Anchors: script 0x102 ScreenEffect102 (3 args) -> table[0x100] 0x5f5125 ->
        // 0x5ebeb0 -> same 0x5c2de0; script 0x105 ScreenScroll (5) -> table[0x103]
        // 0x5f5182 -> 0x5ec680 (type 0x10); script 0x106 (3) -> table[0x104] 0x5f51a1 ->
        // 0x5ebfa0 (type 0x11). 0x5ebf50 passes (time, level, 0, 0, zoom) to 0x5c2de0:
        // [0x82423c] alpha = level <= 0 ? 256 : 256/(level+1); [0x824240] speed = 0;
        // [0x824244] and manager +0x3c4 angle = 0; [0x824248] and tween +0x38c = zoom
        // (renderer 0x5c84db/0x5c8584 clamps +0x38c >= -24; 0x5c84b2/0x5c8594 clamps +0x3a8
        // speed <= 0x1800). Type 0xf, waits (0x80) when arg3 != 0 (0x5ebf76).
        ScreenView& v = scene_.screen;
        int a = I(1);
        v.trail_alpha = a <= 0 ? 256 : 256 / (a + 1LL);
        // Steam 0x103 (5 args), between 0x102 (3) and 0x104 (4): Dive1 table[0x101]
        // 0x5f5140 -> 0x5ebf00 -> 0x5c2de0(time, level, degrees, speed, 0).
        // +0x3c4 uses turns (0x5c2e26..0x5c2e6a). The live +0x3a8 tween takes
        // raw speed (0x5c30cc), unlike the scaled copy at [0x824240].
        const bool scroll = id == 0x103;
        v.trail_zoom = scroll ? 0 : I(2);
        v.trail_speed = scroll ? I(3) : 0;
        v.trail_angle = scroll ? static_cast<int>(I(2) * 65536LL / 360) : 0;
        v.trail_ms = time_ms(I(0));
        v.trail_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 0xf, v.trail_ms, I(scroll ? 4 : 3) != 0, wait)) return true;
        break;
    }
    case 0x106: {
        r_[0] = 0;
        // Dive1 table[0x104] 0x5f51a1 -> 0x5ebfa0 -> 0x5c3310, 3 args (time, level, wait).
        // Anchors: script 0x102 (3) -> table[0x100] 0x5ebeb0, 0x103 (5) -> table[0x101]
        // 0x5ebf00, 0x104 (4) -> table[0x102] 0x5ebf50 (all type 0xf above); script 0x105
        // (5) -> table[0x103] 0x5ec680 (type 0x10); script 0x107 (11) -> table[0x105]
        // 0x5ebfe0. 0x5ebfa0 passes (time, level) to 0x5c3310: level stored at [0x824264]
        // (0x5c331c); time in plain frames ((v & 0xffff) * 3 / 5, 1 stays 1) with easing
        // bits 0x10000 / 0x20000 selecting starters 0x4550e0 / 0x432520 / 0x429f00
        // (0x5c336e / 0x5c33b9 / 0x5c33fd), no speed scaling, like 0x103/0x104's time_ms
        // above. Type 0x11; waits (0x80) when arg2 != 0 (0x5ebfbd..0x5ebfce).
        ScreenView& v = scene_.screen;
        v.mosaic_level = I(1);
        ++v.mosaic_serial;
        v.mosaic_ms = time_ms(I(0));
        v.mosaic_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 0x11, v.mosaic_ms, I(2) != 0, wait)) return true;
        break;
    }
    case 0x156: {
        // Dive1 table[0x154] 0x5f65cc -> 0x5f5a9e -> 0x61dac0, 1 arg, returns the value
        // (0x5f5aa8 jmp 0x5f602f). 0x61dac0: ([slot*0xe4 + 0x819258] >= 0), signed.
        // Anchors: script 0x157 MessageWindow (2) -> table[0x155] 0x5f4766 -> 0x622910
        // (wait 0x400); 0x158 ClearMessage -> table[0x156] 0x5f4775 -> 0x622940 (wait
        // 0x800); 0x159 Message (4) -> table[0x157] 0x5f4709 -> 0x622ae0; 0x15e SetSysVar
        // (2) -> table[0x15c] 0x5f5aad -> 0x61d6c0. 0x819258 is the 100-slot stand table
        // (0xe4-byte records; field +0 is the row: cleared to -1 at 0x5f83a6.., written by
        // ShowStand at 0x62047e, cleared by HideStand at 0x6201c8). Returns 1 if occupied.
        auto it = scene_.stands.find(I(0));
        r_[0] = it != scene_.stands.end() && it->second.row >= 0 ? 1 : 0;
        break;
    }
    // Between AppendMessage and SetSysVar, both zero-argument calls are distinct from
    // closing the window. Steam 0x15c follows @k and often immediately precedes 0x15b.
    case 0x15b: // Dive1 table[0x159] 0x622990 clears content, keeps the window open.
        r_[0] = 0;
        scene_.clear_message();
        break;
    case 0x15c: // table[0x15a] 0x6229c0 resets +0x148; 0x5f739e releases if no text.
        r_[0] = 0;
        if (scene_.message.text.empty()) break;
        scene_.message.end = MessageEnd::Click;
        wait = {WaitKind::Click, 0, 0, true};
        return true;
    case 0x178: {
        r_[0] = 0;
        // Dive1 table[0x176] 0x5f6654 -> 0x5f5dbe -> 0x61c9a0, 3 args, void, no wait.
        // Anchors: script 0x174 PlaySe (5) -> table[0x172] 0x5f5d26 -> 0x61cbe0; 0x175
        // PlaySeChannel (6) -> table[0x173] 0x5f5d4b -> 0x61cca0; 0x176 PlaySeChannelEx
        // (8) -> table[0x174] 0x5f5d73 -> 0x61cdc0; 0x177 StopSe (3) -> table[0x175]
        // 0x5f5da3 -> 0x61caf0; 0x17b StopSeNow (1) -> table[0x179] 0x5f5e03 -> 0x61ca60.
        // 0x61c9a0 stores arg2 at [0x82002c + ch*0x50] and calls 0x5fc010 on the channel
        // object [0x9c8cd8 + ch*0xc], tweening +0xec (volume; 0x5fc170 reads it * 256/100).
        // Args: (channel, time in 1/100 s, volume %). Same as Aozora 0x0be FadeSeVolume.
        int ch = I(0);
        int vol = I(2);
        scene_.pending_audio.push_back(
            {AudioKind::SeVolume, ch, true, "", vol, false, I(1) > 0 ? time_ms(I(1)) : 0});
        if (auto it = scene_.looping_se.find(ch); it != scene_.looping_se.end()) it->second.volume = vol;
        break;
    }
    case 0x18f: {
        r_[0] = 0;
        // Dive1 table[0x18d] 0x5f5fb0 -> 0x5f04e0, 0 args, void, no wait. Anchor:
        // script 0x18e StopBgmNow (0) -> table[0x18c] 0x5f5fa7 -> 0x5f04b0 clears
        // [0x82416c]/[0x824170] and releases the BGM object [0x9c8cb4] (tail
        // 0x58d0b0); 0x5f04e0 clears the BGM2 pair [0x824184]/[0x824188] and
        // releases the BGM2 object [0x9c8cc0] (tail 0x58d0d0, vtbl+0x2c).
        scene_.pending_audio.push_back({AudioKind::Bgm2, 0, false, "", 0, false, 0});
        break;
    }
    case 0x1e8: {
        r_[0] = 0;
        // Dive1 table[0x1db] 0x41c201 -> 0x587260: argc1, stores the raw arg to
        // [0x76d43c] (no clamp, no disk write). Steam neighbours 0x1e5-0x1ee match
        // Dive1 0x1d8-0x1e1 argc 0,1,1,1,0,2,4,0,1,1 (10 ids, local alignment only).
        battle_difficulty = I(0);
        if (battle_difficulty_set) battle_difficulty_set(battle_difficulty);
        break;
    }
    case 0x1e9: {
        // Dive1 table[0x1dc] 0x41c219 -> 0x587270: argc0, returns [0x76d43c]
        // (no xor before ret). Bound source is live; fallback field otherwise.
        r_[0] = battle_difficulty_get ? battle_difficulty_get() : battle_difficulty;
        break;
    }
    case 0x1a4: {
        // Steam 0x1a4 (0 args, expression result) -> Dive1 0x1a2 (0 args, handler
        // 0x41be3d): secondary dispatcher 0x41bce4 subtracts 0x193, bound 0xde, table
        // 0x41d6b8 slot 0x0f at 0x41d6f4; handler returns [0x833e80]. Neighbor alignment:
        // Steam 0x1a2..0x1a6 argc 1,0,0,1,2 -> Dive1 0x1a0..0x1a4 (0x41be21/0x41be34/
        // 0x41be3d/0x41be46/0x41be58; 0x1a5 args 0/1 toggle [0x76fa02]). Default 1 at
        // 0x58d823/0x58dc30; config descriptors 0x59ea83/0x59eae6 bind rows 650/651
        // (1/0). Shipped scripts call this before a conditional 0x02c SaveChoicePoint:
        // this is a script save point, not a selection event. 0x02c's exe guards
        // [0x76fa94]/[0x76fa02] (0x5eec50) and [0x824308]/[0x76fa02] (0x5bc910) remain
        // outside this mapping (replay is modeled in SaveChoicePoint).
        r_[0] = baldr_save_point_autosave_get ? baldr_save_point_autosave_get() : baldr_save_point_autosave;
        break;
    }
    case 0x10c: {
        r_[0] = 0;
        // Dive1 table[0x10a] 0x5f5290 -> 0x5ec1d0: zero-arg screen wait type 2
        // (wait state 0x80 at 0x76faa4, type at +0x150). The matching 0x0f5 starter
        // 0x5ec5f0 sets the same type at 0x5ec671; completion checks the amplitude
        // tween at 0x5f70c7 -> 0x4311d0. Wait for whatever remains of that effect.
        if (wait_effects(Busy::Screen, 0, 2, false, wait)) return true;
        break;
    }
    case 0xe6: {
        r_[0] = 0;
        // Steam 0xe6 (time, rule, noWait) -> Dive1 table[0xe4] 0x5f4dcc -> 0x621ff0 ->
        // starter 0x5c5750 -> ctor 0x6094b0 (vtable 0x705f7c, mask-cross class). Anchors:
        // Steam 0xe0/0xe1 (2 args) -> Dive1 0xde/0xdf (0x621ee0/0x6213b0, ctor 0x6081a0);
        // Steam 0xe2..0xe5 (3) -> Dive1 0xe0..0xe3 (ctor 0x6090d0, modes 0/2/1/3);
        // Steam 0xf0 (0 args) -> Dive1 0xee 0x621600. Handler 0x621ff0 clears the closes
        // byte [0x823068] (0x622005) and, when arg2==0, sets wait state 0x80 (0x62202f).
        if (scene_.background_row >= 0) scene_.curtain_closed = false;
        scene_.screen_covered = false;
        int ms = I(0) > 0 ? screen_ms(I(0)) : 0;
        scene_.transition_ms = std::max(ms, 1);
        scene_.transition_rule = I(1);
        scene_.transition_closes = false;
        scene_.transition_easing = (I(0) >> 16) & 3;
        scene_.transition_dir = 0;
        scene_.transition_arg2 = 0;
        scene_.transition_zoom_x = scene_.transition_zoom_y = 256;
        scene_.transition_cx = scene_.transition_cy = 0;
        scene_.transition_mode = 0;
        scene_.transition_kind = SceneState::TransitionRuleCross;
        if (start_effect(Busy::Screen, 0, 0, ms, I(2) == 0, wait)) return true;
        break;
    }
    case 0xfa:
    case 0xfb: {
        r_[0] = 0;
        // Steam 0xfa/0xfb (time, arg1, arg2, wait) -> Dive1 table[0xf8] 0x5f5025 /
        // table[0xf9] 0x5f5044 -> wrappers 0x5ebbc0/0x5ebc10 (arg3 setne wait; types 7/8
        // stored at [this+0x150], 0x5ebbf3/0x5ebc43) -> starters 0x5c1cf0/0x5c1ee0
        // (arg1/arg2 to [0x8241e4]/[0x8241e8] and [0x8241ec]/[0x8241f0]; arg0 time with
        // 0x10000/0x20000 easing bits). Anchors: Steam 0xf9 (5 args) -> Dive1 0xf7;
        // Steam 0xfc (6) -> Dive1 0xfa; Steam 0x102 (3) -> Dive1 0x100. Timing only:
        // the starters' pixel effect is not drawn.
        // Drawn now: pixels, and % of the rows (0xfa) or columns that jump.
        (id == 0xfa ? scene_.screen.row_noise : scene_.screen.col_noise) =
            ScreenView::Noise{I(1), I(2), time_ms(I(0)), fade_easing(I(0))};
        if (start_effect(Busy::Screen, 0, id == 0xfa ? 7 : 8, time_ms(I(0)), I(3) != 0, wait)) return true;
        break;
    }
    case 0x111:
    case 0x112:
        r_[0] = 0;
        // Steam 0x111/0x112 (0 args) wait for type 7/8 -> Dive1 0x10f 0x5f52cc /
        // 0x110 0x5f52d8 -> 0x5ec270/0x5ec290 (wait state 0x80, types 7/8 at
        // 0x5ec283/0x5ec2a3). Anchors: Steam 0x116 -> Dive1 0x114 (type 0xc),
        // Steam 0x11a -> Dive1 0x118 (type 0x10).
        if (wait_effects(Busy::Screen, 0, id == 0x111 ? 7 : 8, false, wait)) return true;
        break;
    default: return call_builtin_majikoi(prog, id, args, wait);
    }
    return false;
}

bool ScriptVm::call_builtin_majikoi(const ScriptProgram& prog, uint32_t id, const std::vector<Arg>& args, VmWait& wait) {
    const int n = static_cast<int>(args.size());
    auto I = [&](int i) { return i < n ? args[i].value : 0; };
    auto S = [&](int i) -> const std::string& {
        static const std::string empty;
        if (i >= n || !args[i].is_string) return empty;
        return (generation == Generation::MajikoiS || generation == Generation::MajikoiA)
                   ? resolve_str(prog, args[i].value)
                   : prog.str(args[i].value);
    };
    // Effect flags followed by its three values (see ImageEffect).
    auto effect_args = [&](int i) {
        ImageEffect e;
        if (i < n) e = ImageEffect{I(i), i + 1 < n ? I(i + 1) : 100, i + 2 < n ? I(i + 2) : 100, i + 3 < n ? I(i + 3) : 100};
        return e;
    };
    // BALDR SKY show record: the record is always rewritten; an occupied show keeps ONE live
    // drawable snapshot of the existing sprite (0x626fa0 / 0x627150 make a sprite only for an
    // empty slot). Ordinary empty-slot shows and other profiles leave live null.
    auto finish_show = [&](ImageLayer& layer, int layer_id) {
        auto old = scene_.images.find(layer_id);
        if (old != scene_.images.end()) {
            layer.sprite_serial = old->second.sprite_serial;
            if (baldr_sky) layer.live = old->second.live ? old->second.live : layer_snapshot(old->second);
        } else {
            layer.sprite_serial = ++scene_.next_sprite_serial;
        }
        scene_.images[layer_id] = layer;
    };

    r_[0] = 0;
    switch (id) {
    case builtin::Wait:
        if (I(0) > 0) { wait = {WaitKind::Time, time_ms(I(0))}; return true; }
        break;

    case builtin::ShowImage: {
        ImageLayer layer;
        layer.file = S(1);
        layer.x = I(2);
        layer.y = I(3);
        layer.flags = I(4);
        layer.put_x = layer.show_x = layer.x;
        layer.put_y = layer.show_y = layer.y;
        layer.effect = effect_args(5);
        // A new sprite only for an empty slot (0x5f39c8 -> 0x626fa0 check at 0x6270b6..0x6270c8).
        finish_show(layer, I(0));
        break;
    }
    case builtin::ShowSpm: {
        ImageLayer layer;
        layer.file = S(1);
        layer.x = I(3);
        layer.y = I(4);
        layer.frame = I(2);
        layer.flags = I(5);
        layer.put_x = layer.show_x = layer.x;
        layer.put_y = layer.show_y = layer.y;
        // A new sprite only for an empty slot (0x5f39f8 -> 0x627150 check at 0x627246..0x627258).
        finish_show(layer, I(0));
        break;
    }
    // A second opacity swinging between two values (sprite 0x478600); the script does not wait.
    // With `queued` (I(4)) set, pushes onto the sprite's FIFO queue (0x479320).
    case builtin::PulseLayer:
    case builtin::PulseStand: {
        bool is_stand = id == builtin::PulseStand;
        if (!is_stand) {
            if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
                ImageLayer& l = it->second;
                const Pulse cur = shown_layer(l).pulse;
                int serial = cur.serial + 1;
                Pulse next = I(1) > 0 ? Pulse{I(2) / 100.0, I(3) / 100.0, time_ms(I(1)), serial}
                                      : Pulse{1.0, 1.0, 0, serial};
                if (I(4) != 0) {
                    QueuedSpriteAction q;
                    q.is_stand = false;
                    q.target = I(0);
                    q.kind = QueuedSpriteAction::Kind::Pulse;
                    q.pulse = next;
                    q.old_pulse = cur;
                    scene_.queued_actions.push_back(q);
                } else {
                    scene_.queued_actions.push_back({false, I(0), QueuedSpriteAction::Kind::Clear});
                }
                write_layer(l, [&](ImageLayer& x) { x.pulse = next; });
            }
            break;
        }
        if (auto it = scene_.stands.find(I(0)); it != scene_.stands.end()) {
            Pulse& p = it->second.pulse;
            int serial = p.serial + 1;
            // Exe 0x478635 + 0x473cf4: time == 0 marks the pulse counter done, so draw skips multiplying by pulse (factor 1).
            Pulse next = I(1) > 0 ? Pulse{I(2) / 100.0, I(3) / 100.0, time_ms(I(1)), serial}
                                  : Pulse{1.0, 1.0, 0, serial};
            if (I(4) != 0) {
                QueuedSpriteAction q;
                q.is_stand = true;
                q.target = I(0);
                q.kind = QueuedSpriteAction::Kind::Pulse;
                q.pulse = next;
                q.old_pulse = std::exchange(p, next);
                scene_.queued_actions.push_back(q);
            } else {
                p = next;
                scene_.queued_actions.push_back({true, I(0), QueuedSpriteAction::Kind::Clear});
            }
        }
        break;
    }
    // 0x066-0x06b (never called by マジこい！; see ImageLayer). Arguments as the dispatcher passes
    // them (0x43e3f0-0x43e4ee).
    case 0x066: { // (layer, time, left, top, right, bottom, queued, wait)
        const int ms = time_ms(I(1)), easing = fade_easing(I(1));
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            write_layer(it->second, [&](ImageLayer& l) { for (int k = 0; k < 4; ++k) l.args066[k] = I(2 + k); });
            write_layer(it->second, [&](ImageLayer& l) { l.clip_ms = ms, l.clip_easing = easing; });
            queue_sprite_action(scene_, false, I(0), I(6) != 0, QueuedSpriteAction::Kind::Clip, ms, easing, 0, 0, 0, 0);
            for (int k = 0; k < 4; ++k) scene_.queued_actions.back().clip[k] = I(2 + k);
        }
        if (start_effect(Busy::Layer, I(0), 0x11, ms, I(7) != 0, wait)) return true;
        break;
    }
    case 0x067:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            write_layer(it->second, [&](ImageLayer& l) { for (int k = 0; k < 4; ++k) l.args067[k] = I(1 + k); });
        }
        break;
    case 0x068:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            write_layer(it->second, [&](ImageLayer& l) {
                l.bgm_dx = I(1), l.bgm_dy = I(2), l.bgm_from = I(3), l.bgm_to = I(4);
            });
        }
        break;
    case 0x069:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            write_layer(it->second, [&](ImageLayer& l) { l.hold_counters = I(1) != 0; });
        }
        break;
    case 0x06a:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            write_layer(it->second, [&](ImageLayer& l) {
                l.flip_bits = (I(1) != 0 ? 0x10000000 : 0) | (I(2) != 0 ? 0x20000000 : 0);
            });
        }
        break;
    case 0x06b:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            write_layer(it->second, [&](ImageLayer& l) { l.tile_x = I(1) != 0; l.tile_y = I(2) != 0; });
        }
        break;
    case builtin::SetLayerFlags:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            write_layer(it->second, [&](ImageLayer& l) {
                if (l.order_flags < 0) l.order_flags = l.flags;
                l.flags = I(1);
            });
        }
        break;
    // The record's x / y (+0x98 / +0x9c: set by 0x044 / 0x045 and MoveLayer's target); 0 for no layer.
    case builtin::GetLayerX:
    case builtin::GetLayerY:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end())
            r_[0] = id == builtin::GetLayerX ? it->second.put_x : it->second.put_y;
        break;
    // 0x090 / 0x091: CScriptObjectGroup records (exe 0x449b50 / 0x449c90).
    case builtin::CreateObjectGroup: {
        int group = I(0);
        auto& members = scene_.object_groups[group];
        for (int k = 1; k < n; ++k)
            if (I(k) >= 0) members.push_back(I(k));
        break;
    }
    case builtin::DeleteObjectGroup: {
        int group = I(0);
        if (group < 0) {
            for (const auto& [g, ids] : scene_.object_groups)
                for (int lid : ids) scene_.images.erase(lid);
            scene_.object_groups.clear();
            scene_.particle_sets.clear(); // Majikoi A 0x17b (EXE A-1 0x4c1e40: erases all CScriptObjectGroup emitters)
        } else {
            if (auto it = scene_.object_groups.find(group); it != scene_.object_groups.end()) {
                for (int lid : it->second) scene_.images.erase(lid);
                scene_.object_groups.erase(it);
            }
            scene_.particle_sets.erase(group); // Majikoi A 0x17b (EXE A-1 0x4c1e40: erases CScriptObjectGroup emitter)
        }
        break;
    }
    case builtin::SetSpmFrame: {
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) write_layer(it->second, [&](ImageLayer& l) { l.frame = I(1); });
        break;
    }
    // Layer animations (layer, time, …, wait): the exe waits (0x200000 + type) when the last
    // argument is set; 0x06e/0x073/0x074/0x07e wait for them later.
    case builtin::FadeLayer: {
        auto it = scene_.images.find(I(0));
        int ms = time_ms(I(1));
        if (it != scene_.images.end()) {
            ImageLayer& l = it->second;
            double op = I(3) * 256 / 100 / 256.0; // 0x448940 / 0x44d970: (v × 256) / 100, not clamped
            int easing = fade_easing(I(1)), blit = fade_blit(I(2));
            if (I(4) != 0) {
                QueuedSpriteAction q;
                q.is_stand = false;
                q.target = I(0);
                q.kind = QueuedSpriteAction::Kind::Fade;
                q.opacity = op;
                q.ms = ms;
                q.easing = easing;
                q.blit = blit;
                const ImageLayer& cur = shown_layer(l);
                q.old_opacity = cur.opacity;
                q.old_blit = cur.blit;
                scene_.queued_actions.push_back(q);
                write_layer(l, [&](ImageLayer& x) { x.opacity = op; x.blit = blit; });
            } else {
                write_layer(l, [&](ImageLayer& x) {
                    x.opacity = op;
                    x.fade_ms = ms;
                    x.fade_easing = easing;
                    x.blit = blit;
                });
                QueuedSpriteAction q;
                q.target = I(0);
                q.kind = QueuedSpriteAction::Kind::Fade;
                q.now = true;
                q.opacity = op, q.ms = ms, q.easing = easing, q.blit = blit;
                scene_.queued_actions.push_back(q);
            }
        }
        if (start_effect(Busy::Layer, I(0), 0x10, ms, I(5) != 0, wait)) return true;
        break;
    }
    case builtin::MoveLayer: { // (layer, time, x, y, queued, wait): 0x447000
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            write_layer(it->second, [&](ImageLayer& l) {
                l.x = I(2);
                l.y = I(3);
                l.put_x = I(2); // the record's x / y (0x44701a), read by 0x086 / 0x087
                l.put_y = I(3);
                l.move_ms = time_ms(I(1));
            });
            queue_sprite_action(scene_, false, I(0), I(4) != 0, QueuedSpriteAction::Kind::Move, time_ms(I(1)), fade_easing(I(1)), I(2), I(3), 0, 0);
        }
        if (start_effect(Busy::Layer, I(0), 1, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    }
    case builtin::RotateLayer: // (layer, time, angle, queued, wait): 0x4476e0; ends a 0x056 and a 0x057 (0x4772b0)
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            write_layer(it->second, [&](ImageLayer& l) {
                l.angle = I(2);
                l.rotate_ms = time_ms(I(1));
                l.spin_rate = l.spin_ms = l.spin_easing = 0; // S 0x58a310 / A 0x4be6c0: 回転速度 = 0
                l.rotate_cycle = Pulse{};
            });
            queue_sprite_action(scene_, false, I(0), I(3) != 0, QueuedSpriteAction::Kind::Rotate, time_ms(I(1)),
                                fade_easing(I(1)), 0, 0, I(2), 0);
        }
        if (start_effect(Busy::Layer, I(0), 6, time_ms(I(1)), I(4) != 0, wait)) return true;
        break;
    // (layer, time, speed, queued, wait): 0x4477f0 -> 0x4773a0. The speed, in 1/100 degree a frame, is reached
    // over the time; every frame the sprite's update adds it to the angle (0x47289e), for ever.
    case builtin::SpinLayer:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            int rate = (I(2) << 16) / 36000;
            write_layer(it->second, [&](ImageLayer& l) {
                l.spin_rate = rate;
                l.spin_ms = time_ms(I(1));
                l.spin_easing = fade_easing(I(1));
                l.rotate_cycle = Pulse{};
            });
            queue_sprite_action(scene_, false, I(0), I(3) != 0, QueuedSpriteAction::Kind::Spin, time_ms(I(1)),
                                fade_easing(I(1)), 0, 0, rate, 0);
        }
        if (start_effect(Busy::Layer, I(0), 6, time_ms(I(1)), I(4) != 0, wait)) return true;
        break;
    case builtin::TurnLayer: {
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            write_layer(it->second, [&](ImageLayer& l) {
                l.yaw = I(2);
                l.pitch = I(3);
                l.turn_ms = time_ms(I(1));
            });
            // (layer, time, yaw, pitch, queued, wait): 0x447a20
            queue_sprite_action(scene_, false, I(0), I(4) != 0, QueuedSpriteAction::Kind::Turn, time_ms(I(1)), fade_easing(I(1)), 0, 0, I(2), I(3));
        }
        if (start_effect(Busy::Layer, I(0), 8, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    }
    case builtin::ShakeLayer: {
        int ms = I(1) == 0 ? 0 : time_ms(I(1)); // time 0 shakes until stopped
        // (layer, time, flags, amplitude, period, queued, wait): 0x447de0 -> 0x477b90.
        StandShake sh{I(0), ms, I(2), I(3), std::max(16, time_ms(I(4)))};
        sh.exe_model = true;
        sh.frames = sprite_frames(I(1)), sh.flags = I(2), sh.amp = I(3), sh.period_frames = std::max(1, sprite_frames(I(4)));
        sh.queued = I(5) != 0;
        scene_.layer_shakes.push_back(sh);
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            write_layer(it->second, [&](ImageLayer& l) {
                l.shake_endless = I(1) == 0 && I(3) != 0;
                l.shake_flags = I(2), l.shake_amp = I(3), l.shake_period = I(4);
            });
        }
        if (start_effect(Busy::Layer, I(0), 0xa, ms, I(6) != 0, wait)) return true;
        break;
    }
    // Not drawn yet: only its time, so the script waits as long as the exe's.
    case builtin::LayerWave:
        // exe 0x447f70 → sprite 0x477c50 (layer, time, amplitude, frequency, speed, queued, wait)
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            ImageLayer& l = it->second;
            int serial = shown_layer(l).wave.a_serial + 1;
            write_layer(l, [&](ImageLayer& x) {
                x.wave.a_amp = I(2); x.wave.a_freq = I(3); x.wave.a_speed = I(4);
                x.wave.a_ms = time_ms(I(1)); x.wave.a_easing = fade_easing(I(1)); x.wave.a_serial = serial;
            });
        }
        if (start_effect(Busy::Layer, I(0), 0xb, time_ms(I(1)), I(6) != 0, wait)) return true;
        break;
    case builtin::WaitLayer:
    case builtin::WaitLayerScale:
    case builtin::WaitLayerRotate:
    case builtin::WaitLayerFade: {
        int type = id == builtin::WaitLayerScale ? 5 : id == builtin::WaitLayerRotate ? 6 : id == builtin::WaitLayerFade ? 0x10 : -1;
        if (wait_effects(Busy::Layer, I(0), type, I(1) != 0, wait)) return true;
        break;
    }

    // Screen transitions (time, …, noWait), 0x80 type 0 (exe 0x4444c0, 0x444510, …): the
    // script waits when the last argument is 0. Some close the screen to black (0x6311b8 = 1),
    // the others open it with the new picture. Drawn as a crossfade, or a rule wipe for those
    // that take a Rule%02d.fil number.
    case builtin::Transition0ba:
    case builtin::Transition0bb:
    case builtin::Transition0bc:
    case builtin::Transition0bd:
    case builtin::Transition0c0:
    case builtin::Transition0c3:
    case builtin::Transition0c4:
    case builtin::Transition0cf:
    case builtin::Transition0d0:
    case builtin::WipeIn:
    case builtin::WipeOut:
    case builtin::Transition0dc:
    case builtin::TransitionE0: case builtin::TransitionE1: case builtin::TransitionE2:
    case builtin::TransitionE3: case builtin::TransitionE4: case builtin::TransitionE5:
    case builtin::Transition0e7:
    case builtin::Transition0e8:
    case builtin::Transition0eb:
    case builtin::Transition0ec:
    case builtin::Transition0ed:
    case builtin::Transition0ee: {
        // Closing ones set 0x6311b8 and the colour 0x632160: white for 0x0bd, 0x0c4, 0x0e5, 0x0ee,
        // black for the others (each handler, 0x4444c0-0x445470).
        bool white = id == builtin::Transition0bd || id == builtin::Transition0c4 || id == builtin::TransitionE5 ||
                     id == builtin::Transition0ee;
        bool closes = white || id == builtin::Transition0bb || id == builtin::WipeOut || id == builtin::Transition0d0 ||
                      id == builtin::TransitionE1 || id == builtin::TransitionE3 || id == builtin::Transition0e8 ||
                      id == builtin::Transition0ec;
        // Opening transitions clear the saved curtain flag only when a background exists
        // (Majikoi 0x4444c0 / Baldr Sky Dive1 0x621680), while always clearing the live
        // screen_covered flag (Baldr Sky Dive1 0x5c13b0) so layer-only screens uncover cleanly.
        if (closes || scene_.background_row >= 0) scene_.curtain_closed = closes;
        scene_.screen_covered = closes;
        if (closes) scene_.curtain_color = white ? 0xffffff : 0;
        int ms = I(0) > 0 ? screen_ms(I(0)) : 0;
        scene_.transition_ms = std::max(ms, 1);
        bool ruled = id >= builtin::TransitionE2 && id <= builtin::TransitionE5;
        scene_.transition_rule = ruled ? I(1) : 0;  // the raw argument; Game derives file and flags
        scene_.transition_closes = closes;
        scene_.transition_easing = (I(0) >> 16) & 3;
        scene_.transition_dir = 0;
        scene_.transition_arg2 = 0;
        scene_.transition_zoom_x = scene_.transition_zoom_y = 256;
        scene_.transition_cx = scene_.transition_cy = 0;
        // The class each builtin creates (tools/re/classes.py) and the mode its handler passes
        // (0x431ce0 / 0x431d90 / 0x431e40 / 0x431ef0, 0x432d00 / 0x432da0 / 0x432e30 / 0x432ed0).
        scene_.transition_mode = 0;
        switch (id) {
        case builtin::Transition0ba: case builtin::Transition0bb: case builtin::Transition0bc:
        case builtin::Transition0bd: case builtin::Transition0c3: case builtin::Transition0c4:
            // CFade. 0x0c3 / 0x0c4 also take a zoom (sx%, sy%, cx, cy); マジこい！ passes 100%
            // (no zoom) in all but two calls, and the zoomed draw is not read yet.
            scene_.transition_kind = SceneState::TransitionFade;
            scene_.transition_mode = id == builtin::Transition0ba ? 0 : id == builtin::Transition0bb ? 2
                                   : id == builtin::Transition0bc || id == builtin::Transition0c3 ? 1 : 3;
            if (id == builtin::Transition0c3 || id == builtin::Transition0c4) {
                scene_.transition_zoom_x = (I(1) << 8) / 100;
                scene_.transition_zoom_y = (I(2) << 8) / 100;
                scene_.transition_cx = I(3);
                scene_.transition_cy = I(4);
            }
            break;
        case builtin::Transition0c0:                                      // CCrossFade (time, noWait)
            scene_.transition_kind = SceneState::TransitionCross;
            break;
        case builtin::TransitionE2: case builtin::TransitionE3:           // CRuleFade (time, rule, noWait)
        case builtin::TransitionE4: case builtin::TransitionE5:
            scene_.transition_kind = SceneState::TransitionRule;
            scene_.transition_mode = id == builtin::TransitionE2 ? 0 : id == builtin::TransitionE3 ? 2
                                   : id == builtin::TransitionE4 ? 1 : 3;
            break;
        case builtin::WipeIn: case builtin::WipeOut:                      // CScrollFade (time, direction, noWait)
            scene_.transition_kind = SceneState::TransitionScroll;
            scene_.transition_mode = id == builtin::WipeIn ? 0 : 2;
            scene_.transition_dir = I(1);
            break;
        case builtin::TransitionE0: case builtin::TransitionE1:           // CCurtainFade (time, noWait)
            scene_.transition_kind = SceneState::TransitionCurtain;
            scene_.transition_mode = id == builtin::TransitionE0 ? 0 : 2;
            break;
        case builtin::Transition0eb: case builtin::Transition0ec:          // CWaveFade (time, amplitude, frequency, noWait)
        case builtin::Transition0ed: case builtin::Transition0ee:
            scene_.transition_kind = SceneState::TransitionWave;
            scene_.transition_mode = id == builtin::Transition0eb ? 0 : id == builtin::Transition0ec ? 2
                                   : id == builtin::Transition0ed ? 1 : 3;
            scene_.transition_dir = std::clamp(I(1), 0, 9);   // ctor 0x498830: both clamped to 0..9
            scene_.transition_arg2 = std::clamp(I(2), 0, 9);
            break;
        case builtin::Transition0dc:                                      // CScrollCrossFade (time, newDir, oldDir, noWait)
            scene_.transition_kind = SceneState::TransitionScrollCross;
            scene_.transition_dir = I(1);
            scene_.transition_arg2 = I(2);
            break;
        case builtin::Transition0cf: case builtin::Transition0d0:          // CMosaicFade (time, noWait)
            scene_.transition_kind = SceneState::TransitionMosaic;
            scene_.transition_mode = id == builtin::Transition0cf ? 0 : 2; // 0x4321c0 / 0x432260
            break;
        case builtin::Transition0e7: case builtin::Transition0e8:          // CTurnFade (time, direction 0-3, noWait)
            scene_.transition_kind = SceneState::TransitionTurn;
            scene_.transition_mode = id == builtin::Transition0e7 ? 0 : 1; // 0x433000 / 0x4330a0
            scene_.transition_dir = I(1);
            break;
        default:
            scene_.transition_kind = SceneState::TransitionPlain;
            break;
        }
        if (start_effect(Busy::Screen, 0, 0, ms, n > 0 && I(n - 1) == 0, wait)) return true;
        break;
    }
    case builtin::WaitTransition:
        if (wait_effects(Busy::Screen, 0, 0, false, wait)) return true;
        break;

    // Screen effects (time, …, wait), 0x80 + type: the script waits when the last argument is set.
    case builtin::ScreenShake: {
        // (time, flags, amplitude, period, wait): 0x43f59d -> 0x443f70 -> 0x433810. Times in
        // frames: 1 stays 1, else (v & 0xffff) x 3 / 5; time 0 shakes until the next call.
        auto frames = [](int v) { return v == 1 ? 1 : (v & 0xffff) * 3 / 5; };
        int flags = I(1);
        if ((flags & 0x3000) == 0) flags |= 0x3000; // 0x43381f
        int dur = frames(I(0)), period = std::max(1, frames(I(3)));
        ScreenShake sh;
        sh.exe_model = true;
        sh.flags = flags, sh.frames = dur, sh.amp = I(2), sh.period_frames = period;
        sh.ms = dur * 1000 / 60;
        scene_.screen_shake = sh;
        scene_.shake_flags = flags, scene_.shake_amp = dur < 1 ? I(2) : 0, scene_.shake_period = period;
        if (start_effect(Busy::Screen, 0, 2, sh.ms, I(4) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenShake0f8: {
        // (time, amplitude px, frequency, speed, wait): 0x43f60d -> 0x444080 -> 0x433cd0, the
        // second row wave of the screen (amplitude +0x3f0 and speed +0x40c counters, frequency
        // +0x428 at once; easing in the time's 0x10000 / 0x20000 bits). Not a shake.
        ScreenView& v = scene_.screen;
        v.vwave_amp = I(1);
        v.vwave_freq = I(2);
        v.vwave_speed = I(3);
        v.vwave_ms = time_ms(I(0));
        v.vwave_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 5, v.vwave_ms, I(4) != 0, wait)) return true;
        break;
    }
    // The background sprite (made again by every 0x0ae, so a new background is not zoomed):
    // zoom around (cx, cy) (-999999 = the middle).
    case builtin::BackgroundZoom: {
        ScreenView& v = scene_.screen;
        v.bg_zoom_x = I(1) / 100.0;
        v.bg_zoom_y = I(2) / 100.0;
        v.bg_cx = I(3); // -999999: half the background sprite's size, taken by Game (0x450340)
        v.bg_cy = I(4);
        v.bg_zoom_ms = time_ms(I(0));
        if (v.bg_zoom_ms <= 0) v.bg_zoom_put = true, v.bg_zoom_put_x = v.bg_zoom_x, v.bg_zoom_put_y = v.bg_zoom_y;
        if (start_effect(Busy::Zoom, 0, 1, v.bg_zoom_ms, I(5) != 0, wait)) return true;
        break;
    }
    case builtin::ClearBackground:
        scene_.background_row = -1;
        scene_.background_drawn = false;
        scene_.curtain_closed = false; // 0x450310 (the screen itself stays covered)
        break;
    // The whole picture: zoom around (cx, cy), 3D turn, offset.
    case builtin::ScreenZoom0ff: {
        ScreenView& v = scene_.screen;
        v.zoom_x = I(1) / 100.0;
        v.zoom_y = I(2) / 100.0;
        v.cx = I(3) == -999999 ? ScreenSize::width / 2 : I(3);
        v.cy = I(4) == -999999 ? ScreenSize::height / 2 : I(4);
        v.zoom_ms = time_ms(I(0));
        v.zoom_easing = fade_easing(I(0));
        // Dive1 0x5c26d0 always restarts the four counters from their current
        // values, even when the target repeats; only BALDR scripts use this shift.
        if (baldr_sky) ++v.zoom_serial;
        if (start_effect(Busy::Screen, 0, 0xc, v.zoom_ms, I(5) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenTurn:
        scene_.screen.yaw = I(1);
        scene_.screen.pitch = I(2);
        scene_.screen.turn_ms = time_ms(I(0));
        if (start_effect(Busy::Screen, 0, 0xe, time_ms(I(0)), I(3) != 0, wait)) return true;
        break;
    case builtin::ScreenScroll:
        // 0x47e760:3054-3058 subtracts scroll_x / scroll_y from every world object's offset.
        scene_.screen.dx = -I(1);
        scene_.screen.dy = -I(2);
        scene_.screen.scroll_ms = time_ms(I(0));
        scene_.screen.scroll_easing = fade_easing(I(0));
        if (scene_.screen.scroll_ms <= 0)
            scene_.screen.scroll_put = true, scene_.screen.scroll_put_x = scene_.screen.dx, scene_.screen.scroll_put_y = scene_.screen.dy;
        if (start_effect(Busy::Screen, 0, 0x10, time_ms(I(0)), I(3) != 0, wait)) return true;
        break;
    case builtin::SpeedLine: {
        // 0x107 (time, rate, angle °, speed, length, thickness, alpha %, R, G, B, wait): args 2 and 6
        // go in ecx / eax (0x43f93f / 0x43f943); 0x444350 → 0x4357c0 → 0x486a60. Game::start_speed.
        scene_.screen.speed_line_args = {I(0), I(1), I(2), I(3), I(4), I(5), I(6), I(7), I(8), I(9)};
        ++scene_.screen.speed_line_serial;
        if (start_effect(Busy::Screen, 0, 0x12, time_ms(I(0)), I(10) != 0, wait)) return true;
        break;
    }
    case builtin::RadialLine: {
        // 0x108 (time, rate, cx, cy, radius, width, height, alpha %, life, R, G, B, wait): arg 7 goes
        // in eax (0x43f989); 0x4443f0 → 0x435900 → 0x4853a0. Game::start_radial.
        scene_.screen.radial_line_args = {I(0), I(1), I(2), I(3), I(4), I(5), I(6), I(7), I(8), I(9), I(10), I(11)};
        ++scene_.screen.radial_line_serial;
        if (start_effect(Busy::Screen, 0, 0x13, time_ms(I(0)), I(12) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenRoll: {
        // 0x100 (exe 0x444210 → 0x434ea0, type 0xd): screen roll angle counter (+0x284)
        int ms = time_ms(I(0));
        scene_.screen.roll = I(1);
        scene_.screen.roll_ms = ms;
        if (start_effect(Busy::Screen, 0, 0xd, ms, n > 2 && I(2) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenDarken: {
        // 0x0f1 (exe 0x443240): screen effect enum +0x14c = 1 (blit 0x10 darken to value %; mutually exclusive with 0x0f2..0x0f4)
        if (scene_.background_row >= 0) scene_.curtain_closed = scene_.screen_covered = false;
        scene_.screen.white = 0; scene_.screen.white_ms = 0;
        scene_.screen.mul_r = scene_.screen.mul_g = scene_.screen.mul_b = 255; scene_.screen.mul_ms = 0;
        scene_.screen.add_r = scene_.screen.add_g = scene_.screen.add_b = 0; scene_.screen.add_ms = 0;
        scene_.screen.darken = I(1) * 256 / 100 / 256.0; // × 256 / 100, not clamped
        scene_.screen.darken_ms = time_ms(I(0));
        scene_.screen.darken_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 1, scene_.screen.darken_ms, n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenWhite: {
        // exe 0x443560: screen effect enum +0x14c = 2 at value % (counter +0x150, × 256 / 100); a picture
        // under the curtain (background row 0x632280 ≥ 0) opens it (0x6311b8 = 0).
        if (scene_.background_row >= 0) scene_.curtain_closed = scene_.screen_covered = false;
        scene_.screen.darken = 1; scene_.screen.darken_ms = 0;
        scene_.screen.mul_r = scene_.screen.mul_g = scene_.screen.mul_b = 255; scene_.screen.mul_ms = 0;
        scene_.screen.add_r = scene_.screen.add_g = scene_.screen.add_b = 0; scene_.screen.add_ms = 0;
        scene_.screen.white = I(1) * 256 / 100 / 256.0; // × 256 / 100, not clamped
        scene_.screen.white_ms = time_ms(I(0));
        scene_.screen.white_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0; // bits (0x4435fe)
        if (start_effect(Busy::Screen, 0, 1, time_ms(I(0)), n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenMultiply: {
        // 0x0f3 (exe 0x443890): screen effect enum +0x14c = 9 (RGB multiply, 0..255)
        if (scene_.background_row >= 0) scene_.curtain_closed = scene_.screen_covered = false;
        scene_.screen.darken = 1; scene_.screen.darken_ms = 0;
        scene_.screen.white = 0; scene_.screen.white_ms = 0;
        scene_.screen.add_r = scene_.screen.add_g = scene_.screen.add_b = 0; scene_.screen.add_ms = 0;
        scene_.screen.mul_r = std::clamp(I(1), 0, 255);
        scene_.screen.mul_g = std::clamp(I(2), 0, 255);
        scene_.screen.mul_b = std::clamp(I(3), 0, 255);
        scene_.screen.mul_ms = time_ms(I(0));
        scene_.screen.mul_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 1, scene_.screen.mul_ms, n > 4 && I(4) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenAdd: {
        // 0x0f4 (exe 0x443c00): screen effect enum +0x14c = 10 (RGB additive tint, 0..255)
        if (scene_.background_row >= 0) scene_.curtain_closed = scene_.screen_covered = false;
        scene_.screen.darken = 1; scene_.screen.darken_ms = 0;
        scene_.screen.white = 0; scene_.screen.white_ms = 0;
        scene_.screen.mul_r = scene_.screen.mul_g = scene_.screen.mul_b = 255; scene_.screen.mul_ms = 0;
        scene_.screen.add_r = std::clamp(I(1), 0, 255);
        scene_.screen.add_g = std::clamp(I(2), 0, 255);
        scene_.screen.add_b = std::clamp(I(3), 0, 255);
        scene_.screen.add_ms = time_ms(I(0));
        scene_.screen.add_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 1, scene_.screen.add_ms, n > 4 && I(4) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenWave: {
        // exe 0x444000 → 0x4338d0 (time, amplitude px, frequency, speed, wait): the amplitude and
        // speed counters go to their values (easing: the time's 0x10000 / 0x20000 bits), the
        // frequency is set at once.
        ScreenView& v = scene_.screen;
        v.wave_amp = I(1);
        v.wave_freq = I(2);
        v.wave_speed = I(3);
        v.wave_ms = time_ms(I(0));
        v.wave_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 3, v.wave_ms, n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenBlur: {
        // exe 0x444100 → 0x4344d0 (time, pattern, strength %, distance px, copies, wait): the
        // pattern is set at once, copies clamped >= 1, the other three are counters (easing: the time's bits).
        ScreenView& v = scene_.screen;
        v.blur_pattern = I(1);
        v.blur_strength = I(2);
        v.blur_distance = I(3);
        v.blur_copies = std::max(1, I(4));
        v.blur_ms = time_ms(I(0));
        v.blur_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 9, v.blur_ms, n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::ScreenEffect102: {
        // exe 0x4442d0 → 0x4351b0 (time, a, wait): persistent feedback buffer when alpha < 256;
        // alpha = a <= 0 ? 256 : 256 / (a + 1), zoom = 0, speed = 0, angle = 0.
        ScreenView& v = scene_.screen;
        int a = I(1);
        v.trail_alpha = a <= 0 ? 256 : 256 / (a + 1);
        v.trail_zoom = 0;
        v.trail_speed = 0;
        v.trail_angle = 0;
        v.trail_ms = time_ms(I(0));
        v.trail_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        if (start_effect(Busy::Screen, 0, 0xf, v.trail_ms, n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::WaitScreenWhite:
    case builtin::WaitScreenWave:
    case builtin::WaitScreenZoom0ff:
    case builtin::WaitScreenScroll: {
        int type = id == builtin::WaitScreenWhite ? 1 : id == builtin::WaitScreenWave ? 3 : id == builtin::WaitScreenZoom0ff ? 0xc : 0x10;
        if (wait_effects(Busy::Screen, 0, type, false, wait)) return true;
        break;
    }
    case builtin::BackgroundDarken: {
        // exe 0x450510: the background sprite's blit becomes 0x10 at full value if it was not,
        // then its value fades to value % (sprite 0x478530: easing when the time's high half is
        // exactly 0x10000 / 0x20000).
        ScreenView& v = scene_.screen;
        v.bg_blit = 0x10; // Game starts it at full value when it changes
        v.bg_value = std::max(0, I(1)) / 100.0;
        v.bg_value_ms = time_ms(I(0));
        v.bg_value_easing = fade_easing(I(0));
        if (start_effect(Busy::Zoom, 0, 3, v.bg_value_ms, n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::WaitBackgroundZoom:
    case builtin::WaitBackgroundDarken:
        if (wait_effects(Busy::Zoom, 0, id == builtin::WaitBackgroundZoom ? 1 : 3, false, wait)) return true;
        break;

    case builtin::ScaleLayer2: { // (layer, time, sx0%, sy0%, sx%, sy%, queued)
        // 0x447580 -> 0x4770b0: both scale counters in mode 4, from sx0 / sy0 to sx / sy and
        // back every `time` frames, for ever; time 0 finishes them. マジこい！ stops one with
        // (…, 100, 100, 100, 100).
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            ImageLayer& l = it->second;
            int ms = I(1) > 0 ? time_ms(I(1)) : 0;
            int serial = shown_layer(l).scale_pulse_x.serial + 1;
            Pulse px{I(2) / 100.0, I(4) / 100.0, ms, serial}, py{I(3) / 100.0, I(5) / 100.0, ms, serial};
            write_layer(l, [&](ImageLayer& x) { x.scale_pulse_x = px; x.scale_pulse_y = py; });
            // The plain scale (+0x25c / +0x278) is not touched: the draw multiplies it by the
            // pulse while that runs (0x473790).
        }
        break;
    }
    case builtin::LayerCenter: { // (layer, cx, cy), -999999 = the middle (exe 0x4499f0)
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            write_layer(it->second, [&](ImageLayer& l) { l.center_x = I(1); l.center_y = I(2); });
        }
        break;
    }
    case builtin::RotateLayerCycle: { // (layer, time, from°, to°, queued)
        // 0x4478f0 -> 0x4774a0: from one angle to the other and back every `time`, for ever; time 0
        // turns it to the middle of the two. The script does not wait.
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            ImageLayer& l = it->second;
            int ms = time_ms(I(1));
            int serial = shown_layer(l).rotate_cycle.serial + 1;
            if (ms > 0) {
                Pulse cycle{static_cast<double>(I(2)), static_cast<double>(I(3)), ms, serial};
                write_layer(l, [&](ImageLayer& x) { x.rotate_cycle = cycle; });
            } else {
                write_layer(l, [&](ImageLayer& x) {
                    x.angle = (I(2) + I(3)) / 2.0;
                    x.rotate_ms = 0;
                    x.rotate_cycle = Pulse{};
                });
            }
            QueuedSpriteAction q;
            q.target = I(0);
            q.kind = ms > 0 ? QueuedSpriteAction::Kind::RotateCycle : QueuedSpriteAction::Kind::Rotate;
            q.now = I(4) == 0;
            q.pulse = l.rotate_cycle;
            q.a = l.angle;
            scene_.queued_actions.push_back(q);
        }
        break;
    }
    case builtin::ScaleLayer: {
        auto it = scene_.images.find(I(0));
        if (it != scene_.images.end()) {
            ImageLayer& l = it->second;
            // A plain scale ends a 0x054 breathing (its counters back in mode 0).
            const ImageLayer& cur = shown_layer(l);
            bool had_pulse = cur.scale_pulse_x.period_ms > 0;
            int serial = cur.scale_pulse_x.serial + 1;
            write_layer(l, [&](ImageLayer& x) {
                if (had_pulse) {
                    x.scale_pulse_x = Pulse{1, 1, 0, serial};
                    x.scale_pulse_y = Pulse{1, 1, 0, serial};
                }
                x.scale_x = I(2) / 100.0;
                x.scale_y = I(3) / 100.0;
                x.scale_ms = time_ms(I(1));
            });
            // (layer, time, sx, sy, queued, wait): 0x447460
            queue_sprite_action(scene_, false, I(0), I(4) != 0, QueuedSpriteAction::Kind::Scale, time_ms(I(1)), fade_easing(I(1)), 0, 0, I(2) / 100.0,
                                I(3) / 100.0);
        }
        if (start_effect(Busy::Layer, I(0), 5, time_ms(I(1)), I(5) != 0, wait)) return true;
        break;
    }
    case builtin::WaitLayerMove:
        // 0x448f00: (layer, queued). Not queued: the script waits for the layer's move (sub-state
        // 0x200000, type 1); queued: a wait marker (0x1f) goes on the sprite's queue instead.
        // Nothing is removed. マジこい！ calls it 127 times, always (layer, 0).
        if (I(1) == 0 && wait_effects(Busy::Layer, I(0), 1, false, wait)) return true;
        break;
    case builtin::RemoveImage: {
        // 0x446d80: the record is cleared at once; with arg 1 the sprite goes through 0x479420,
        // which deletes it only after its running and queued actions (queue action 0x37).
        auto remove_after_queue = [&](int layer) {
            if (I(1) == 0) return;
            QueuedSpriteAction q;
            q.target = layer;
            q.kind = QueuedSpriteAction::Kind::Remove;
            scene_.queued_actions.push_back(q);
        };
        if (I(0) < 0) {
            log("remove all layers (0x" + hex(id) + ")");
            for (const auto& [layer, _] : scene_.images) remove_after_queue(layer);
            scene_.images.clear();
            scene_.buttons.clear();
        } else {
            if (scene_.images.count(I(0))) remove_after_queue(I(0));
            scene_.images.erase(I(0));
            scene_.buttons.erase(I(0));
        }
        break;
    }

    case builtin::AddChoice: {
        // The text goes to slot I(0) of 16 (0x44ae00: 0x6308b8 + 64 × slot), replacing what the
        // slot held; the choice shows the filled slots in slot order (0x463d02) and the slot is
        // the value R0 gets (0x4641d9).
        Choice c{I(0), utf32_to_utf8(MessageText::parse(S(1)).text)};
        auto it = std::find_if(scene_.choices.begin(), scene_.choices.end(), [&](const Choice& o) { return o.value >= c.value; });
        if (it != scene_.choices.end() && it->value == c.value) *it = std::move(c);
        else scene_.choices.insert(it, std::move(c));
        break;
    }
    case builtin::RunChoice:
        // (a, b, time, c): with a time the choice runs out and returns -2, the choices kept for
        // the script's next round (timed choices loop on it with a timer animation).
        if (!scene_.choices.empty()) {
            scene_.choice_cancel = (I(0) & 0xff) != 0;
            scene_.choice_default = I(1);
            wait = {WaitKind::Choice, I(2) > 0 ? time_ms(I(2)) : 0};
            return true;
        }
        break;

    case builtin::Background:
        scene_.background_row = I(0);
        scene_.background_drawn = false; // a new CVisual (0x436110)
        scene_.curtain_closed = false;   // 0x4500d0 (the screen itself stays covered)
        // a new background resets bg zoom/tint AND screen scroll/zoom/turn/roll (0x4500d0 -> 0x431810)
        scene_.screen.bg_zoom_x = scene_.screen.bg_zoom_y = 1;
        scene_.screen.bg_zoom_ms = 0;
        scene_.screen.bg_x = scene_.screen.bg_y = 0;
        scene_.screen.bg_move_ms = 0;
        scene_.screen.bg_blit = 0; // and drawn as it is (0x4500e1)
        scene_.screen.bg_value = 1;
        scene_.screen.bg_value_ms = 0;
        scene_.screen.dx = scene_.screen.dy = 0;
        scene_.screen.scroll_put = scene_.screen.bg_zoom_put = true;
        scene_.screen.scroll_put_x = scene_.screen.scroll_put_y = 0;
        scene_.screen.bg_zoom_put_x = scene_.screen.bg_zoom_put_y = 1;
        scene_.screen.scroll_ms = scene_.screen.scroll_easing = 0;
        scene_.screen.zoom_x = scene_.screen.zoom_y = 1;
        scene_.screen.cx = ScreenSize::w / 2;
        scene_.screen.cy = ScreenSize::h / 2;
        scene_.screen.zoom_ms = scene_.screen.zoom_easing = 0;
        scene_.screen.yaw = scene_.screen.pitch = 0;
        scene_.screen.turn_ms = 0;
        scene_.screen.roll = 0;
        scene_.screen.roll_ms = 0;
        scene_.background_effect = effect_args(1);
        global_.seen_visuals.insert(I(0));
        log("bg " + std::to_string(I(0)));
        break;
    case builtin::ShowStand:
    case builtin::ShowStandEx: {
        bool ex = id == builtin::ShowStandEx;
        int slot = I(0);
        bool still = stands_still();
        int ms = still ? 0 : stand_ms(ex ? I(6) : I(3));
        bool no_wait = (ex ? I(7) : I(4)) != 0;
        // A stand entering an empty slot starts at the given offset (0x120: none).
        // A stand entering an empty slot takes the offset and depth (0x121's fifth argument, 0x120
        // 100) into the slot's record (0x44b25c); a filled slot keeps them.
        int depth = 100;
        if (auto it = scene_.stands.find(slot); it != scene_.stands.end()) {
            depth = it->second.depth;
        } else {
            scene_.stand_offsets[slot] = StandOffset{ex ? I(2) : 0, ex ? I(3) : 0, 0, 0};
            forget_stand_motion(slot); // a new sprite: not rotated or turned
            if (ex) depth = I(4);
        }
        ImageEffect effect = effect_args(ex ? 8 : 5);
        bool has_effect = I(ex ? 8 : 5) != 0;
        // A stand without an effect takes the background's when it carries 0x40000 (0x422779).
        if (effect.flags == 0 && (scene_.background_effect.flags & ImageEffect::InheritFlag) != 0)
            effect = scene_.background_effect;
        bool entering = !scene_.stands.count(slot);
        if (entering) {
            scene_.stands[slot] = StandState{I(1), slot, ms, 1.0, effect};
            scene_.stands[slot].depth = depth;
            // The slide mode (0x120 arg 2, 0x121 arg 5; dispatcher 0x43d620): a sprite made in an
            // empty slot starts moved by it and glides in over the fade (CStand 0x4216a0).
            scene_.stands[slot].slide_mode = still ? 0 : ex ? I(5) : I(2);
            scene_.stands[slot].spawn_slot = slot;
        } else {
            // 0x44b1e0 on a filled slot writes only the row, and the effect when one is given;
            // opacity, blit, wave, afterimage and pulse stay. The sprite crossfades to the new
            // row over the show time (0x422440), at once when stands are still.
            StandState& st = scene_.stands[slot];
            st.row = I(1);
            st.fade_ms = ms;
            st.leaving = false;
            if (has_effect) st.effect = effect;
        }
        if (start_effect(Busy::Stand, slot, 0, ms, !no_wait, wait)) return true;
        break;
    }
    case builtin::HideStand: {
        // (slot | -1, slide, time, noWait) (0x44b610): the sprite fades out while sliding away
        // by the entry table (0x4220b0); at once when stands are still.
        int ms = stands_still() ? 0 : effect_speed_locked ? time_ms(I(2)) : stand_ms(I(2));
        if (I(0) < 0) scene_.stands.clear();
        else scene_.stands.erase(I(0));
        forget_stand_motion(I(0));
        scene_.stand_hide_ms = ms;
        if (ms > 0 && I(1) >= 1 && I(1) <= 8) scene_.stand_hide_slides[I(0)] = I(1);
        if (start_effect(Busy::Stand, I(0), 0, ms, I(3) == 0, wait)) return true;
        break;
    }
    // (slot | -1, finishNow): wait for that stand's motions (0x13c: any of them).
    case builtin::WaitStand:
    case builtin::WaitStandRotate:
    case builtin::WaitStandTurn:
    case builtin::WaitStandShake: {
        int type = id == builtin::WaitStandRotate ? 4 : id == builtin::WaitStandTurn ? 6 : id == builtin::WaitStandShake ? 8 : -1;
        if (wait_effects(Busy::Stand, I(0), type, I(1) != 0, wait)) return true;
        break;
    }
    case builtin::OffsetStand: {
        int timing = I(1);
        int ms = stand_ms(timing);
        // (slot, time, x, y, queued, wait): dispatcher 0x43fe44 -> 0x44bfe0 -> 0x422f50. The slot
        // record keeps the offset either way; queued puts the move on the stand's queue
        // (0x478940), else the queue is applied at once and the move starts (0x475c50, 0x476340).
        bool queued = I(4) != 0;
        scene_.stand_offsets[I(0)] = StandOffset{I(2), I(3), ms, (timing >> 16) & 0xffff, queued};
        if (ms == 0 && !queued) scene_.stand_offset_snaps.emplace_back(I(0), I(2), I(3));
        QueuedSpriteAction q;
        q.is_stand = true;
        q.target = I(0);
        q.kind = queued ? QueuedSpriteAction::Kind::Move : QueuedSpriteAction::Kind::Clear;
        q.ms = ms, q.easing = (timing >> 16) & 0xffff, q.move_x = I(2), q.move_y = I(3);
        scene_.queued_actions.push_back(q);
        if (start_effect(Busy::Stand, I(0), 1, ms, I(5) != 0, wait)) return true;
        break;
    }
    case builtin::RotateStand: // (slot, time, angle, queued, wait): 0x44c480 -> 0x4772b0 / 0x478c80
        scene_.stand_rotations[I(0)] = {static_cast<double>(I(2)), stand_ms(I(1))};
        queue_sprite_action(scene_, true, I(0), I(3) != 0, QueuedSpriteAction::Kind::Rotate, stand_ms(I(1)), fade_easing(I(1)), 0, 0, I(2), 0);
        if (start_effect(Busy::Stand, I(0), 4, stand_ms(I(1)), n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    // A swinging 3D turn: two mode-4 counters from A to B and back every `time`; the script does
    // not wait. Time 0 sets the turn to the middle of A and B at once (0x4779c7).
    case builtin::SwingStand: {
        Turn3d t;
        if (I(1) == 0) {
            t.yaw = (I(2) + I(4)) / 2.0;
            t.pitch = (I(3) + I(5)) / 2.0;
        } else {
            t.swing = true;
            t.yaw = I(2);
            t.pitch = I(3);
            t.yaw_b = I(4);
            t.pitch_b = I(5);
            t.ms = time_ms(I(1));
        }
        auto old = scene_.stand_turns.find(I(0));
        t.serial = old == scene_.stand_turns.end() ? 1 : old->second.serial + 1;
        if (I(6) != 0) {
            QueuedSpriteAction q;
            q.is_stand = true;
            q.target = I(0);
            q.kind = QueuedSpriteAction::Kind::Swing;
            q.turn = t;
            q.had_turn = old != scene_.stand_turns.end();
            if (q.had_turn) q.old_turn = old->second;
            scene_.stand_turns[I(0)] = t;
            scene_.queued_actions.push_back(q);
        } else {
            scene_.stand_turns[I(0)] = t;
            scene_.queued_actions.push_back({true, I(0), QueuedSpriteAction::Kind::Clear});
        }
        break;
    }
    case builtin::LayerValue081:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            write_layer(it->second, [&](ImageLayer& l) { l.value081_a = I(1); l.value081_b = I(2); });
        }
        break;
    case builtin::TurnStand: // 3D turn, the stand version of 0x058: 0x44c810 -> 0x4775b0 / 0x478dd0
        scene_.stand_turns[I(0)] = Turn3d{static_cast<double>(I(2)), static_cast<double>(I(3)), stand_ms(I(1))};
        queue_sprite_action(scene_, true, I(0), I(4) != 0, QueuedSpriteAction::Kind::Turn, stand_ms(I(1)), fade_easing(I(1)), 0, 0, I(2), I(3));
        if (start_effect(Busy::Stand, I(0), 6, stand_ms(I(1)), n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    case builtin::ShakeStand:
    {
        // (slot, time, flags, amplitude, period, queued, wait): 0x44cc30 -> 0x477b90. Times in
        // frames, not scaled by the effect speed; queued: behind the sprite's queue (type 0x15).
        StandShake sh{I(0), I(1) == 0 ? 0 : time_ms(I(1)), I(2), I(3), std::max(16, time_ms(I(4)))};
        sh.exe_model = true;
        sh.frames = sprite_frames(I(1)), sh.flags = I(2), sh.amp = I(3), sh.period_frames = std::max(1, sprite_frames(I(4)));
        sh.queued = I(5) != 0;
        scene_.stand_shakes.push_back(sh);
    }
        // time 0 shakes until stopped: nothing to wait for
        if (start_effect(Busy::Stand, I(0), 8, I(1) == 0 ? 0 : time_ms(I(1)), n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    // 0x052 (0x447360) / 0x128 (0x44c0a0): (sprite, time, depth %, queued, wait), never called by
    // マジこい！: the depth counter moves to depth × 256 / 100 (0x4771e0; the queued form is not
    // modelled, it moves at once here too). Waits: layer type 4 (0x200000), stand type 2 (0x200).
    case 0x052:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            write_layer(it->second, [&](ImageLayer& l) {
                l.depth = I(2);
                l.depth_ms = time_ms(I(1));
                l.depth_easing = fade_easing(I(1));
            });
        }
        if (start_effect(Busy::Layer, I(0), 4, time_ms(I(1)), I(4) != 0, wait)) return true;
        break;
    case 0x128:
        if (auto it = scene_.stands.find(I(0)); it != scene_.stands.end()) {
            it->second.depth = I(2);
            it->second.depth_ms = stand_ms(I(1));
            it->second.depth_easing = fade_easing(I(1));
        }
        if (start_effect(Busy::Stand, I(0), 2, stand_ms(I(1)), I(4) != 0, wait)) return true;
        break;
    case builtin::FadeStand: { // the stand version of 0x064
        auto it = scene_.stands.find(I(0));
        int ms = stand_ms(I(1));
        if (it != scene_.stands.end()) {
            double op = I(3) * 256 / 100 / 256.0; // 0x448940 / 0x44d970: (v × 256) / 100, not clamped
            int easing = fade_easing(I(1)), blit = fade_blit(I(2));
            if (I(4) != 0) {
                QueuedSpriteAction q;
                q.is_stand = true;
                q.target = I(0);
                q.kind = QueuedSpriteAction::Kind::Fade;
                q.opacity = op;
                q.ms = ms;
                q.easing = easing;
                q.blit = blit;
                q.old_opacity = std::exchange(it->second.opacity, op);
                q.old_blit = std::exchange(it->second.blit, blit);
                scene_.queued_actions.push_back(q);
            } else {
                it->second.opacity = op;
                it->second.alpha_ms = ms;
                it->second.alpha_easing = easing;
                it->second.blit = blit;
                scene_.queued_actions.push_back({true, I(0), QueuedSpriteAction::Kind::Clear});
            }
        }
        if (start_effect(Busy::Stand, I(0), 0xe, ms, I(5) != 0, wait)) return true;
        break;
    }
    // Not drawn yet: only their time.
    case builtin::StandWave:
        // exe 0x44d060 → sprite 0x477dd0 (slot, time, amplitude, frequency, speed, queued, wait)
        if (auto it = scene_.stands.find(I(0)); it != scene_.stands.end()) {
            SpriteWave& w = it->second.wave;
            w.b_amp = I(2); w.b_freq = I(3); w.b_speed = I(4);
            w.b_ms = stand_ms(I(1)); w.b_easing = fade_easing(I(1)); ++w.b_serial;
        }
        if (start_effect(Busy::Stand, I(0), 0xa, stand_ms(I(1)), n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    case builtin::StandEffect139: {
        auto frames = [](int v) { return v == 1 ? 1 : (v & 0xffff) * 3 / 5; }; // 0x44d742
        if (auto it = scene_.stands.find(I(0)); it != scene_.stands.end() && n >= 9) {
            Afterimage& a = it->second.after;
            a.interval = frames(I(2));
            a.order = I(3);
            a.life = frames(I(4));
            a.life_easing = fade_easing(I(4));
            a.blit = fade_blit(I(5));
            a.p = I(6) * 256 / 100;
            a.q = I(7) * 256 / 100;
            a.r = I(8) * 256 / 100;
            a.ms = stand_ms(I(1));
            a.easing = fade_easing(I(1));
            ++a.serial;
        }
        if (start_effect(Busy::Stand, I(0), 0xd, stand_ms(I(1)), n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }
    case builtin::MoveStand: {
        // (from, to, time, noWait): 0x44b920 swaps the two slot records (0x6286a8 + slot × 0xe4)
        // and the two sprites (0x44e5d0), each going to its new slot's StandPos.dat place plus its
        // own offset. The moving sprite's queue is applied first (0x475c50); both glide there
        // decelerating (0x422310, 0x20000) over the time × the stand speed and the script waits
        // for the target slot's position (wait code 1) unless noWait; when stands are still
        // (0x454c70 = 1) they are put there at once and nobody waits.
        int from = I(0), to = I(1);
        bool still = stands_still();
        int ms = still ? 0 : effect_speed_locked ? time_ms(I(2)) : stand_ms(I(2));
        if (from != to) {
            if (!still && scene_.stands.count(from)) scene_.queued_actions.push_back({true, from, QueuedSpriteAction::Kind::Clear});
            auto swap_maps = [&](auto& m) {
                auto a = m.find(from), b = m.find(to);
                bool ha = a != m.end(), hb = b != m.end();
                auto va = ha ? a->second : typename std::decay_t<decltype(m)>::mapped_type{};
                auto vb = hb ? b->second : typename std::decay_t<decltype(m)>::mapped_type{};
                if (ha) m.erase(from);
                if (hb) m.erase(to);
                if (ha) m[to] = va;
                if (hb) m[from] = vb;
            };
            swap_maps(scene_.stands);
            swap_maps(scene_.stand_offsets);
            swap_maps(scene_.stand_rotations);
            swap_maps(scene_.stand_scales);
            swap_maps(scene_.stand_turns);
            if (auto it = scene_.stands.find(to); it != scene_.stands.end()) it->second.slot = to, it->second.fade_ms = 0;
            if (auto it = scene_.stands.find(from); it != scene_.stands.end()) it->second.slot = from, it->second.fade_ms = 0;
            for (int s : {from, to}) {
                if (!scene_.stands.count(s)) continue;
                StandOffset& o = scene_.stand_offsets[s];
                o.move_ms = ms;
                o.easing = 2;
                o.queued = false;
                // A StandPos.dat slot with column 2 set (the off-screen ones) takes no record: the
                // sprite glides there and is then deleted (0x44b920, 0x422310 -> 0x479420).
                if (stand_exit_slot && stand_exit_slot(s)) scene_.stands[s].leaving = true;
            }
            scene_.stand_swaps.push_back({from, to});
            if (scene_.stands.count(to) && start_effect(Busy::Stand, to, 1, ms, I(3) == 0, wait)) return true;
        }
        break;
    }
    case builtin::EraseStand: // at once, no fade
        // (slot | -1, afterQueue) (0x44be50): with arg 1 a busy sprite is deleted only after its
        // running and queued actions (queue action 0x37), as 0x04e's.
        if (I(1) != 0)
            for (const auto& [slot, st] : scene_.stands)
                if (I(0) < 0 || slot == I(0)) {
                    QueuedSpriteAction q;
                    q.is_stand = true;
                    q.target = slot;
                    q.kind = QueuedSpriteAction::Kind::Remove;
                    scene_.queued_actions.push_back(q);
                }
        if (I(0) < 0) scene_.stands.clear();
        else scene_.stands.erase(I(0));
        forget_stand_motion(I(0));
        scene_.stand_hide_ms = 0;
        break;

    // 0x157 (plain, ?) opens the message window when none is (0x43ad90 → CMessageWindow 0x468730,
    // which fades in), its argument choosing the plain frame; 0x158 closes it (0x450930: the
    // window's close 0x468aa0, which fades out, and its name and text). The script waits in state
    // 0x400 until the window has opened (+0x90 = 2) and in 0x800 until it is gone (0x43ce05 /
    // 0x43ceb9). Both are skipped while the exe replays a script to rebuild its state ([0x57eedc]).
    case builtin::MessageWindow: {
        if (scene_.window_visible) {
            if (wait_effects(Busy::Window, 0, 0, false, wait)) return true; // still opening
            break;
        }
        scene_.window_visible = true;
        scene_.window_plain = I(0) != 0;
        int frames = std::max(1, 32 - std::clamp(window_effect_speed, 0, 32));
        if (start_effect(Busy::Window, 0, 0, frames * 1000 / 60, true, wait)) return true;
        break;
    }
    case builtin::ClearMessage: {
        scene_.clear_message();
        if (!scene_.window_visible) break;
        scene_.window_visible = false;
        busy_.erase(std::make_tuple(static_cast<int>(Busy::Window), 0, 0));
        int frames = std::max(1, 32 - std::clamp(window_effect_speed, 0, 32));
        if (start_effect(Busy::Window, 0, 1, frames * 1000 / 60, true, wait)) return true;
        break;
    }
    case builtin::Message:
        return show_message(I(0), I(1), S(2), S(3), wait);
    case builtin::AppendMessage:
        return append_message(S(0), wait);

    case builtin::SetSysVar: sys_vars_[I(0)] = I(1); break;
    case builtin::GetSysVar: {
        auto it = sys_vars_.find(I(0));
        r_[0] = it == sys_vars_.end() ? 0 : it->second;
        break;
    }
    // The exe's four global lists (index, value, save) / (index) → value; global like the flags.
    // Dive1 table slots 0x160/0x162/0x164/0x166 -> 0x61d7a0/0x61d850/0x61d900/0x61d9b0 store
    // only on a change and call 0x58e880 when the save byte is nonzero; missing arguments keep
    // zero defaults. Steam 0x168 has 0 shipped setter sites (paired getter 0x169 is present);
    // other profiles keep the direct assignment.
    case builtin::SetGlobalList162:
    case builtin::SetGlobalList164:
    case builtin::SetGlobalList166:
    case builtin::SetEventSeen: {
        if (!baldr_sky) {
            global_.lists[static_cast<int>(id)][I(0)] = I(1);
            break;
        }
        int& slot = global_.lists[static_cast<int>(id)][I(0)];
        const int value = I(1);
        if (slot != value) {
            slot = value;
            if (I(2) != 0 && on_global_save) on_global_save();
        }
        break;
    }
    case builtin::GetGlobalList162:
    case builtin::GetGlobalList164:
    case builtin::GetGlobalList166:
    case builtin::GetEventSeen: {
        r_[0] = read_global_list(static_cast<int>(id) - 1, I(0));
        break;
    }
    // UI state the scripts switch around endings and timed choices.
    case builtin::ShowCursor: scene_.cursor_hidden = false; break;
    case builtin::HideCursor: scene_.cursor_hidden = true; break;
    case builtin::EnableMenus: scene_.menus_enabled = true; break;
    case builtin::DisableMenus: scene_.menus_enabled = false; break;
    case builtin::StopAuto: scene_.stop_auto = true; break;
    case builtin::StopSkip: scene_.stop_skip = true; break;
    case builtin::AllTextReadOn: scene_.all_text_read = true; break;
    case builtin::AllTextReadOff: scene_.all_text_read = false; break;
    // A skip key press jumping to a function (exe 0x425d14): function >= 0 jumps when skipping.
    case builtin::SetSkipJump:
        scene_.skip_jump = true;
        scene_.skip_jump_func = I(0);
        break;
    case builtin::ClearSkipJump:
        scene_.skip_jump = false;
        scene_.skip_jump_func = -1;
        break;
    case builtin::NoFastForward: scene_.no_fast_forward = true; break;
    case builtin::AllowFastForward: scene_.no_fast_forward = false; break;
    case builtin::Random: {
        int m = I(0);
        random_seed = random_seed * 0x343fd + 0x269ec3;
        int v = static_cast<int>((random_seed >> 16) & 0x7fff);
        r_[0] = m != 0 ? v % m : 0; // the exe divides anyway (idiv), 0 would fault
        break;
    }
    // Another settings table: the engine reloads the profile from it when it is not the one in use.
    case builtin::LoadSystemTable:
        scene_.system_table = S(0);
        break;
    // The play state back to its defaults (exe 0x438430 on 0x57f148..0x632604): layers, stands,
    // background, message, choices, curtain, skip flags, system variables and the effects under
    // way. Script variables (in the VM object) and the global data stay, and so do the menus and
    // cursor flags (0x57eec9, 0x640920, outside the block).
    case builtin::ResetScene: {
        bool menus = scene_.menus_enabled, cursor = scene_.cursor_hidden;
        auto audio = std::move(scene_.pending_audio);
        auto history = std::move(scene_.history);
        scene_.reset();
        scene_.menus_enabled = menus;
        scene_.cursor_hidden = cursor;
        scene_.pending_audio = std::move(audio);
        scene_.history = std::move(history);
        sys_vars_.clear();
        busy_.clear();
        if (gear_reset) gear_reset();
        break;
    }
    case builtin::SaveCaption:
        scene_.save_caption = S(0);
        break;
    // (month, day): the weekday is the days before the month + day + System.dat 63 - 1, mod 7
    // (exe 0x4542e0, month lengths with February 28 or, System.dat 64 set, 29).
    case builtin::SetDate: {
        static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        int month = I(0), before = 0;
        for (int m = 1; m < month && m <= 12; ++m) before += days[m - 1] + (m == 2 && leap_year ? 1 : 0);
        scene_.date_month = month;
        scene_.date_day = I(1);
        scene_.date_weekday = ((before + I(1) + weekday_base - 1) % 7 + 7) % 7;
        break;
    }
    case builtin::ShowDayWindow:
        scene_.day_window_visible = true;
        break;
    case builtin::HideDayWindow:
        scene_.day_window_visible = false;
        break;
    case builtin::JumpEvent: {
        if (!event_entry) break;
        auto [file, function] = event_entry(I(0));
        if (file.empty()) break;
        log("jump event " + std::to_string(I(0)) + ": " + file + " #" + std::to_string(function));
        if (!start(file, function)) { wait = end(); return true; }
        break;
    }
    // 前の選択肢 points: the game layer keeps one at every choice already.
    // An autosave (0x4540f0) unless an extras 回想 / event is playing ([0x57ee4a]): the VM stops
    // for no time so the player saves the state right after this call.
    case builtin::SaveChoicePoint:
        if (!replay) {
            scene_.autosave = true;
            wait = {WaitKind::Time, 0};
            return true;
        }
        break;
    case builtin::SaveChoicePointLater:
        break;
    // (file, volume, start position): the script waits until it ends (exe 0x8000). Every call starts at 0.
    case builtin::PlayMovie:
        scene_.movie_file = S(0);
        scene_.movie_volume = I(1);
        if (!scene_.movie_file.empty()) { wait = {WaitKind::Movie, 0}; return true; }
        break;
    case builtin::IsReplay:
        r_[0] = replay ? 1 : 0;
        break;
    // (index, value, save): dispatcher case 0x160 (Dive1 0x5f5adf -> 0x61d6f0) stores arg 1 and writes the
    // system data (0x4454c0, Dive1 0x58e880) when the value changes and arg 2 is not 0.
    case builtin::SetFlag: {
        int& slot = global_.flags[I(0)];
        if (slot != I(1)) {
            slot = I(1);
            if (I(2) != 0 && on_global_save) on_global_save();
        }
        break;
    }
    case builtin::GetFlag: {
        r_[0] = read_global_flag(I(0));
        break;
    }
    case builtin::GetDate: {
        std::time_t now = std::time(nullptr);
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &now);
#else
        localtime_r(&now, &local);
#endif
        int parts[6] = {local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec};
        for (int i = 0; i < std::min(n, 6); ++i) sys_vars_[I(i)] = parts[i];
        break;
    }

    case builtin::RegisterButton: // (layer, is button, clickable, pixel hit, save point): 0x448e10
        if (I(1) != 0) scene_.buttons.insert(I(0));
        else scene_.buttons.erase(I(0));
        scene_.button_meta[I(0)] = {I(2) != 0, I(4) != 0, I(3) != 0};
        break;
    case builtin::LayerExists:
        r_[0] = scene_.images.count(I(0)) ? 1 : 0;
        break;
    case builtin::WaitButton: {
        for (auto it = scene_.buttons.begin(); it != scene_.buttons.end();)
            it = scene_.images.count(*it) ? std::next(it) : scene_.buttons.erase(it);
        scene_.button_function = n > 0 ? I(0) : -1;
        scene_.button_cancel = n > 2 && I(2) != 0 && !scene_.menus_enabled;
        if (!scene_.buttons.empty()) { wait = {WaitKind::Button, 0}; return true; }
        log("0x0ab with no buttons");
        r_[0] = -1;
        break;
    }
    case builtin::OpenLoadMenu:
    case builtin::OpenConfig:
    case builtin::OpenCgMode:
    case builtin::OpenMusicMode:
    case builtin::OpenReplayMode:
    case builtin::OpenEventMode:
    case builtin::Quit:
        scene_.menu_arg = n > 0 ? I(0) : -1;
        wait = {WaitKind::SystemMenu, static_cast<int>(id)};
        return true;

    case builtin::JumpFile: {
        std::string file = S(0);
        log("jump file " + file + " #" + std::to_string(I(1)));
        if (!start(file, I(1))) { wait = end(); return true; }
        std::vector<int> values; // up to eight (0x44a390)
        for (int i = 2; i < n; ++i) values.push_back(I(i));
        bind_parameters(I(1), values);
        break;
    }
    case builtin::CallLocal:
        call_function(&prog, I(0), args, 1);
        break;
    // Both leave a record for ReturnFile (0x632270, 0x62dfb8; 0x44a590, 0x44a690).
    case builtin::CallLocal2:
    case builtin::CallFile: {
        const ScriptProgram* other = id == builtin::CallFile ? loader_(S(0)) : &prog;
        const size_t depth = calls_.size();
        if (other) call_function(other, I(id == builtin::CallFile ? 1 : 0), args, id == builtin::CallFile ? 2 : 1);
        if (calls_.size() > depth) calls_.back().marked = true;
        break;
    }
    case builtin::ReturnFile: {
        // Back to the last CallFile or CallLocal2, leaving the plain local calls made since; nothing when there was
        // none (exe: no record at 0x632270).
        size_t k = calls_.size();
        while (k > 0 && !calls_[k - 1].marked) --k;
        if (k == 0) break;
        calls_.resize(k);
        return_from_function();
        break;
    }

    // A CSE loops when its channel is >= 0 and its "once" argument is 0 (ctor 0x41fdd0); 0x174
    // has channel -1 and never loops (0x44a950). The looping ones are also kept for a load
    // (0x44aa00: 0x62f438 + channel × 0x50).
    case builtin::PlaySe: { // with arg 4 the script waits until this sound ends (0x1000)
        scene_.pending_audio.push_back({AudioKind::Se, -1, true, S(0), I(1), false, 0, I(3) > 0 ? I(3) : 100});
        int ch = play_se(-1, S(0), false);
        if (I(4) != 0 && wait_effects(Busy::Se, ch, -1, false, wait)) return true;
        break;
    }
    case builtin::PlaySeChannel: { // (channel, name, volume, ?, pitch %, once)
        bool loop = I(0) >= 0 && I(5) == 0;
        if (loop) scene_.looping_se[I(0)] = {S(1), I(2),
                                             I(4) > 0 ? std::min(I(4), SceneState::LoopingSe::kMaxPitch) : 100};
        else if (I(0) >= 0) scene_.looping_se.erase(I(0));
        scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), I(2), loop, 0, I(4) > 0 ? I(4) : 100});
        play_se(I(0), S(1), loop);
        break;
    }
    // (channel, name, fade, volume, start volume, pan, pitch %, once): 0x44ab40 (S 0x56f040, A-1
    // 0x4c3e80) keeps the volume (arg 3, 0x62f47c) and the pitch (arg 6, 0x62f484) for a load, and
    // the CSE fades from arg 4 to it over arg 2 (1/100 s). Pan is not modelled in the mixer.
    case builtin::PlaySeChannelEx: {
        bool loop = I(0) >= 0 && I(7) == 0;
        const int pitch = I(6) > 0 ? std::min(I(6), SceneState::LoopingSe::kMaxPitch) : 100;
        if (loop) scene_.looping_se[I(0)] = {S(1), I(3), pitch};
        else if (I(0) >= 0) scene_.looping_se.erase(I(0));
        scene_.pending_audio.push_back({AudioKind::Se, I(0), true, S(1), I(3), loop, I(2) > 0 ? time_ms(I(2)) : 0, pitch});
        scene_.pending_audio.back().start_volume = I(4);
        play_se(I(0), S(1), loop);
        break;
    }
    case builtin::StopSe: { // (channel, fade, wait): fade in 1/100 s (exe 0x4204d0)
        int fade = I(1) > 0 ? time_ms(I(1)) : 0;
        // BALDR SKY 0x177 -> Dive1 table slot 0x175 (0x5f5da3 -> 0x61caf0): arg2 sets
        // wait state 0x1000 (0x61cbce). The wait loop (0x5f74ff -> 0x5fc580) ends when no
        // CSe has its wait byte +0xe8 set; an active CSe clears it when the stop fade
        // counter +0xec finishes. Proven subset: single tracked looping SE channel >= 0
        // with a non-zero fade. Inactive/non-looping channels, zero fade, channel < 0 and
        // other profiles keep the immediate path.
        bool wait_se = baldr_sky && I(2) != 0 && I(0) >= 0 && fade > 0 &&
                       scene_.looping_se.count(I(0)) != 0;
        if (I(0) < 0) scene_.looping_se.clear();
        else scene_.looping_se.erase(I(0));
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 100, false, fade});
        VmWait ignore;
        wait_effects(Busy::Se, I(0), -1, true, ignore);
        if (start_effect(Busy::Se, I(0) < 0 ? 0 : I(0), 0, fade, wait_se, wait)) return true;
        break;
    }
    case builtin::PlayBgm: // (Bgm.dat row, fade, volume, ...): fade in 1/100 s as 0x182 / 0x184
        // 0x442500 (and 0x442320 for 0x17e): the track is marked heard ([0x64b4a4] = list 0x164).
        if (I(0) >= 0) global_.lists[0x164][I(0)] = 1;
        scene_.pending_audio.push_back({AudioKind::Bgm, I(0), true, "", I(2), true, I(1) > 0 ? time_ms(I(1)) : 0});
        bgm_started_ = now();
        bgm_wait_position_ = 0;
        break;
    // (channel | -1), 0x44ad80: -1 closes only the sounds that have no channel (0x4208a0: CSE +0x9c
    // < 0; S 0x54dd90, A-1 0x4a9750), the numbered ones go on.
    case builtin::StopSeNow: {
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 100, false, 0});
        scene_.pending_audio.back().auto_only = true;
        VmWait ignore;
        if (I(0) >= 0) {
            scene_.looping_se.erase(I(0));
            wait_effects(Busy::Se, I(0), -1, true, ignore);
        } else {
            for (int k = 0; k < AutoSeChannels; ++k) wait_effects(Busy::Se, FirstAutoSe + k, -1, true, ignore);
        }
        break;
    }
    // The script waits until the channel (-1: every channel) has stopped (exe 0x44adc0, 0x1000).
    case builtin::WaitSe:
        if (wait_effects(Busy::Se, I(0), -1, false, wait)) return true;
        break;
    case builtin::PlaySystemVoice: {
        if (I(1) < 0) break; // the character chosen in the config (0x6329b8): no script of マジこい！ asks for it
        char name[32];
        snprintf(name, sizeof(name), "SystemVoice%02d%02d", I(1), I(0) + 1);
        scene_.pending_audio.push_back({AudioKind::SystemVoice, 0, true, name, 100, false, 0});
        break;
    }
    // (time, volume): the BGM's volume fades to `volume` (exe 0x41c940, 1/100 s).
    case builtin::FadeBgmVolume:
        scene_.pending_audio.push_back({AudioKind::BgmVolume, -1, true, "", I(1), false, I(0) > 0 ? time_ms(I(0)) : 0});
        break;
    // (position, relative): ≤ 0 waits until the BGM fade-out ends (0x64b73c), else until the BGM
    // has played that long (ms, exe 0x43c040), relative ones from the position waited for last.
    case builtin::WaitBgm: {
        if (I(0) <= 0) {
            bgm_wait_position_ = -1;
            if (wait_effects(Busy::Bgm, 0, 0, false, wait)) return true;
            break;
        }
        bgm_wait_position_ = I(1) != 0 && bgm_wait_position_ > 0 ? bgm_wait_position_ + I(0) : I(0);
        int64_t left = bgm_started_ + bgm_wait_position_ - now();
        if (left > 0) { wait = {WaitKind::Time, static_cast<int>(left)}; return true; }
        break;
    }
    case builtin::StopBgmNow:
        scene_.pending_audio.push_back({AudioKind::Bgm, -1, false, "", 100, false, 0});
        break;
    case builtin::PlayBgmNow:
        if (I(0) >= 0) global_.lists[0x164][I(0)] = 1; // 0x442320
        scene_.pending_audio.push_back({AudioKind::Bgm, I(0), true, "", I(1), false, 0});
        bgm_started_ = now();
        bgm_wait_position_ = 0;
        break;
    // (fade, wait): fade in 1/100 s (exe 0x41c8d0); with wait set the script waits for the end of
    // the fade, as 0x192 (-1) does (exe 0x442700).
    case builtin::StopBgm: {
        int fade = I(0) > 0 ? time_ms(I(0)) : 0;
        scene_.pending_audio.push_back({AudioKind::Bgm, -1, false, "", 100, false, fade});
        if (start_effect(Busy::Bgm, 0, 0, fade, I(1) != 0, wait)) return true;
        break;
    }
    case builtin::SaveColour: scene_.save_char = I(0); break; // 0x43d926: [0x6323d8] = arg 0
    // The second BGM (object 0x640938, [0x6322cc] row / [0x6322d0] volume), never called by
    // マジこい！: 0x17f now (0x442410) and 0x181 with a fade (0x442600) mark the track heard as the
    // first BGM's do; 0x183 (0x4093e0) stops it, waiting (0x4000) with arg 1; 0x185 fades its
    // volume (0x41c940 on 0x640938).
    case 0x17f:
        if (I(0) >= 0) global_.lists[0x164][I(0)] = 1;
        scene_.pending_audio.push_back({AudioKind::Bgm2, I(0), true, "", I(1), true, 0});
        break;
    case 0x181:
        if (I(0) >= 0) global_.lists[0x164][I(0)] = 1;
        scene_.pending_audio.push_back({AudioKind::Bgm2, I(0), true, "", I(2), true, I(1) > 0 ? time_ms(I(1)) : 0});
        break;
    case 0x183: {
        int fade = I(0) > 0 ? time_ms(I(0)) : 0;
        scene_.pending_audio.push_back({AudioKind::Bgm2, 0, false, "", 0, false, fade});
        if (start_effect(Busy::Bgm, 1, 0, fade, I(1) != 0, wait)) return true;
        break;
    }
    case 0x185:
        scene_.pending_audio.push_back({AudioKind::Bgm2Volume, 0, true, "", I(1), false, I(0) > 0 ? time_ms(I(0)) : 0});
        break;
    default:
        ++unhandled_[id];
        break;
    }
    return false;
}


} // namespace nexas
