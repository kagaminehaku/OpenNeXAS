#pragma once

#include "scene.h"

#include <cstdint>
#include <functional>
#include <utility>

namespace nexas {

// Layer queries reached by the Steam scripts, matched individually to older exe handlers
// (dispatcher jump table 0x5f607c; no blanket id offset):
//
//   0x08c (1 arg: layer)  -> table[0x08b] 0x5f43cd -> 0x626a60 -> vtable +0x64 (0x423540)
//   0x08d (1 arg: layer)  -> table[0x08c] 0x5f43dc -> 0x626ab0 -> vtable +0x68 (0x423550)
//   0x08e (1 arg: layer)  -> table[0x08d] 0x5f43f9 -> 0x6242c0 (LayerExists; handled elsewhere)
//   0x08f (2 args: a, b)  -> table[0x08e] 0x5f4418 -> 0x6242e0 (free layer in scan range)
//
// Width / height: 0x626a60 and 0x626ab0 look up the CScriptObject (sprite) at
// [0x9c9500 + layer * 12] (constructor 0x5fb768 installs vtable 0x704624), returning 0 when
// absent; they never read the layer record at 0x76fcf8. So an occupied ShowImage/ShowSpm,
// which rewrites the record but leaves the sprite (0x6270c8 / 0x627258), keeps reporting the
// old sprite's size. CScriptObject vtable +0x64 / +0x68 are 0x423540 / 0x423550, which load
// [this + 0x98] / [this + 0x9c]. Those fields are filled at 0x5dd53b / 0x5dd573 from the
// surface's virtual getters +0x398 / +0x3a0: 0x40f2b0 returns [surface + 0x1c] and 0x40f2d0
// returns [surface + 0x20]; 0x40f2f0 computes [surface + 0x20] * [surface + 0x1c] * 4, so
// +0x98 is the pixel width and +0x9c the pixel height. Script call sites use the results as
// width/height halves, e.g. 400 - 0x08c(layer) / 2 at op 43432 and 250 - 0x08d(layer) / 2
// at op 43444. The live snapshot is the sprite while a record has one; after restore the
// record has none and the rebuilt sprite uses the record.
//
// Range: layer records start at 0x76fcf8 with stride 0x1c4; record +0x60 (0x76fd58) is -1
// for an empty slot (0x6242c0 tests != -1; the array holds 1000 slots, 0x76fcf8 through
// 0x7de298). 0x6242e0(a, b) returns a when slot a is empty; otherwise it steps one slot at a
// time toward b (up when a < b, down when a > b), returning the first empty slot, and returns
// -1 if every slot through b is occupied. Scripts call 0x08f(400, 699) and 0x08f(100, 399)
// (ops 1107 and 1343) and use the stored result as a layer id (e.g. op 1208 loads var 9 for
// 0x053), so 0x08f is the first free layer id in the inclusive scan a -> b, or -1.
//
// Returns 0 for ids not handled here (including 0x08e, which has its own existing case).
inline int baldr_layer_query(const SceneState& scene, uint32_t id, int a, int b,
                             const std::function<std::pair<int, int>(const ImageLayer&)>& layer_size) {
    switch (id) {
    case 0x08c:
    case 0x08d: {
        auto it = scene.images.find(a);
        if (it == scene.images.end() || !layer_size) return 0;
        const auto size = layer_size(it->second.live ? *it->second.live : it->second);
        return id == 0x08c ? size.first : size.second;
    }
    case 0x08f:
        if (a <= b) {
            for (int i = a;; ++i) {
                if (!scene.images.count(i)) return i;
                if (i == b) break;
            }
        } else {
            for (int i = a;; --i) {
                if (!scene.images.count(i)) return i;
                if (i == b) break;
            }
        }
        return -1;
    default:
        return 0;
    }
}

} // namespace nexas
