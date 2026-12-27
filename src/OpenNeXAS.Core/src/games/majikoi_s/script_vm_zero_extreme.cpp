// BALDR SKY ZERO EXTREME and Material Brave (both 2012) have Majikoi S's engine with the same 429 builtins (bszex.exe
// 0x571448, table 0x57c780; MaterialBrave.exe 0x620fdc, table 0x62b8e0). Here are the ones their scripts call and
// Majikoi S's never do. Most are Majikoi's under another number: S's order is Majikoi's with a few added or taken out,
// which gives one distance for each stretch of them; the kinds of what is waited for agree on both sides.
#include "script_vm.h"
#include "vm/script_vm_shared.h"
#include "opcodes.h"

#include <algorithm>

namespace nexas {
namespace {

struct Stretch {
    uint32_t first, last;
    int to_majikoi;
};
constexpr Stretch kStretches[] = {
    {0x066, 0x067, 0x028 - 0x066}, // スキップ無効 = 0 / 1
    {0x06f, 0x072, +0x41},         // the background's scale and brightness
    {0x094, 0x0a4, +0x41},         // changes of the picture
    {0x0b0, 0x0b0, +0x40},
    {0x0bb, 0x0ca, +0x40}, // the whole screen
    {0x0cb, 0x0da, +0x40}, // and waiting for it
    {0x0e0, 0x0fd, +0x3e}, // stands
    {0x11c, 0x123, -0xd8}, // layers
    {0x12a, 0x140, -0xda},
    {0x144, 0x162, -0xdb},
    {0x16c, 0x17c, -0xdc}, // groups of sprites, script objects
    {0x18a, 0x191, -0x15}, // sounds
};
constexpr uint32_t engine_builtins_s = 0x1ad;

} // namespace

uint32_t zero_extreme_to_majikoi(uint32_t id) {
    for (const Stretch& s : kStretches)
        if (id >= s.first && id <= s.last) return id + s.to_majikoi;
    return 0;
}

bool ScriptVm::call_builtin_zero_extreme(const ScriptProgram& prog, uint32_t id, std::vector<Arg> args, VmWait& wait) {
    const int n = static_cast<int>(args.size());
    auto I = [&](int i) { return i < n ? args[i].value : 0; };
    auto again = [&] {
        args_.insert(args_.end(), args.begin(), args.end());
        return static_cast<int>(args.size());
    };
    auto remake = [&](uint32_t to) { return call_builtin_parfait_remake(prog, to, again(), wait); };
    auto majikoi = [&](uint32_t to) {
        if (auto waits = call_builtin_sakahari(prog, to, args, wait)) return *waits;
        return call_builtin_baldr(prog, to, args, wait); // Majikoi's, and a few only BALDR SKY's scripts call
    };
    r_[0] = 0;
    if (id >= engine_builtins_s)
        if (auto waits = call_builtin_material_brave(prog, id, args, wait)) return *waits;
    switch (id) {
    case 0x00a: return false; // a line for the maker's log
    case 0x012: return remake(0x418); // 0x58ed60: the save screen, marking the entry フラグ[argument] names
    case 0x036: return majikoi(builtin::HideCursor);
    case 0x047: return remake(0x453); // 0x54b140: イベント名
    case 0x05c: // 0x57d110: how long the message window takes to open, 1/100 s, at the usual speed
        r_[0] = (32 - 24) * 5 / 3;
        return false;
    case 0x05f: return remake(0x46d); // 0x50cb60: the text goes, the window stays
    case 0x060: return remake(0x46e); // 0x50cd40: the line shown waits for the click
    case 0x06b: return false; // 0x50cab0: whether a jump to another choice is running, which reads no script here
    case 0x072: { // 0x50b940 (time, value %, wait): the background whitens (blit 0x20), as 0x071 darkens it
        const bool waits = majikoi(builtin::BackgroundDarken);
        scene_.screen.bg_blit = 0x20;
        return waits;
    }
    case 0x07b: return majikoi(builtin::Transition0bc); // 0x50f380 (time, no wait): out of white
    case 0x07c: return majikoi(builtin::Transition0bd); // 0x50f2f0: to white
    case 0x086: return remake(0x49b); // (time, both pictures' scale and centre, no wait)
    case 0x094: return remake(0x4a9);
    case 0x0d9: return false; // no handler
    case 0x0cb: case 0x0cd: case 0x0ce: case 0x0cf: case 0x0d0: case 0x0d3: case 0x0d4: case 0x0d5: case 0x0d7: case 0x0d8:
        return wait_effects(Busy::Screen, 0, static_cast<int>(id - 0x0ca), false, wait);
    case 0x0e0: return remake(0x4fa); // スクロールX座標
    case 0x0e1: return remake(0x4fb); // スクロールY座標
    case 0x0f8: return false; // 0x547da0 (slot, time, ラスタータイプ, ノイズ値, ノイズ率 ...): noise in a stand's lines, not drawn
    // 0x5468f0 .. 0x5463c0 (slot, queued): waits for one kind of a stand's movements
    case 0x0ff: case 0x103: case 0x105: case 0x107: case 0x108: case 0x109: case 0x10a: case 0x10b: case 0x10c:
        return wait_effects(Busy::Stand, I(0), id == 0x0ff ? 1 : static_cast<int>(id - 0x0fe), I(1) != 0, wait);
    case 0x100: return wait_effects(Busy::Stand, I(0), 3, I(1) != 0, wait);
    case 0x101: return wait_effects(Busy::Stand, I(0), 2, I(1) != 0, wait);
    case 0x104: return majikoi(builtin::WaitStandTurn);
    case 0x106: return majikoi(builtin::WaitStandShake);
    case 0x10d: return remake(0x52c); // 立ちキャラ: the row the slot shows
    case 0x113: return remake(0x532); // StandPos.dat's x and y of a slot
    case 0x114: return remake(0x533);
    case 0x11a: // 顔グラ非表示 = 0 / 1: no face in the message window
        scene_.hidden_faces.erase(-1);
        return false;
    case 0x11b:
        scene_.hidden_faces.insert(-1);
        return false;
    case 0x11e: return remake(0x53f);
    case 0x11f: return remake(0x540); // 0x58c2a0 (layer, font, text, x, y, r, g, b, flags ...)
    case 0x121: return remake(0x542); // 0x58c020 (layer, left, top, right, bottom, r, g, b, flags ...)
    case 0x12b: return remake(0x54c);
    case 0x126: { // 0x58cbc0 (layer, Stand.dat row, prefix, then as ShowImage): a picture named after that row's face
        const std::string file = stand_face_file ? stand_face_file(I(1)) : std::string();
        if (file.empty()) return false;
        args[1] = {alloc_str((n > 2 && args[2].is_string ? resolve_str(prog, I(2)) : std::string()) + file), true};
        args.erase(args.begin() + 2);
        return majikoi(builtin::ShowImage);
    }
    // (layer, queued): waits for one kind of a layer's movements
    case 0x14b: case 0x14c: case 0x14d: case 0x150: case 0x151: case 0x152: case 0x153: case 0x154: case 0x155: case 0x156:
    case 0x157: case 0x158: case 0x15a: case 0x15b:
        return wait_effects(Busy::Layer, I(0), static_cast<int>(id - 0x149), I(1) != 0, wait);
    case 0x15e: return false; // X軸回転中心点: always the same as the scale's centre (0x15d), which both use here
    case 0x185: return majikoi(builtin::StopBgmNow);
    case 0x196: // 0x546250 (character, file, ?): a voice that goes on under the lines
        if (n < 2 || !args[1].is_string || I(1) < 0) return false;
        scene_.pending_audio.push_back({AudioKind::Voice, 0, true, resolve_str(prog, I(1)), 100, false, 0});
        scene_.pending_audio.back().voice_char = I(0);
        return false;
    case 0x1a3: return remake(0x5d2); // 0x515840 (what for, character): a line of the menus
    default:
        if (const uint32_t to = zero_extreme_to_majikoi(id)) return majikoi(to);
        ++unhandled_[id];
        return false;
    }
}

} // namespace nexas
