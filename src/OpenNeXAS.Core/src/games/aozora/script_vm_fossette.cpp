// The builtins Fossette (2006-12-26) has over Aozora's (Fossette.exe dispatcher 0x41f58f, fossette.h: 0x800 + its number).
#include "script_vm.h"
#include "vm/script_vm_shared.h"

#include <algorithm>

namespace nexas {

bool ScriptVm::call_builtin_fossette(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    argc = std::min(argc, static_cast<int>(args_.size()));
    std::vector<Arg> args(args_.end() - argc, args_.end());
    auto I = [&](int i) { return i < argc ? args[i].value : 0; };
    // Aozora's builtin with other arguments.
    auto aozora = [&](uint32_t to, std::initializer_list<int> values) {
        args_.resize(args_.size() - argc);
        for (int v : values) {
            Arg a{};
            a.value = v;
            args_.push_back(a);
        }
        return call_builtin_aozora(prog, to, static_cast<int>(values.size()), wait);
    };
    // A shake has a width and a height; Aozora's has one size, and bits for the ways it goes.
    auto shake_flags = [](int x, int y, int mode) { return mode | (x > 0 ? 0x08 : 0) | (y > 0 ? 0x10 : 0); };

    switch (id) {
    case 0x091: // (time, x, y, mode, wait): 0x422f70
        return aozora(id, {I(0), std::max(I(1), I(2)), shake_flags(I(1), I(2), I(3)), I(4)});
    case 0x03b: // (id, time, x, y, ?, wait)
        return aozora(id, {I(0), I(1), std::max(I(2), I(3)), shake_flags(I(2), I(3), 1), I(5)});
    case 0x879: // (time, x %, y %, centre x, y, wait): 0x423650
        return aozora(0x093, {I(0), I(1), I(2), I(3), I(4), I(5)});
    case 0x8a8: return aozora(0x090, {}); // 0x423280: waits for the zoom
    case 0x064: // The title closes the screen, takes the background away and shows its sprites without opening it again.
        scene_.screen_covered = false;
        break;
    default: break;
    }
    if (id < 0x800) return call_builtin_aozora(prog, id, argc, wait);

    args_.resize(args_.size() - argc);
    r_[0] = 0;
    switch (id) {
    case 0x852: // 0x4255d0, 0x4255f0: an object's width and height
    case 0x853:
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end() && layer_size) {
            const auto size = layer_size(it->second);
            r_[0] = id == 0x852 ? size.first : size.second;
        }
        break;
    case 0x854: r_[0] = scene_.images.count(I(0)) != 0 ? 1 : 0; break; // 0x425610: is there such an object
    case 0x8e0: r_[0] = current_bgm_row_; break;                       // 0x4229e0
    case 0x8e1: r_[0] = current_bgm2_row_; break;                      // 0x4229f0
    case 0x8ca: scene_.line_voice_volume = I(0); break; // 0x4292d0
    case 0x8b7: // (x, y, width): 0x4246b0, 0x41f2ce: the message's place without a window; its own for a width below 0
        if (I(2) < 0) scene_.plain_x = 20, scene_.plain_y = 200, scene_.plain_width = 760;
        else scene_.plain_x = I(0), scene_.plain_y = I(1), scene_.plain_width = I(2);
        break;
    case 0x8cb: { // (frames, more): 0x4292e0: goes on when the message's counter is there; here from its first letter
        const auto times = scene_.message.schedule(16, false);
        wait = {WaitKind::Time, std::max(0, I(0) * 1000 / 60 - (times.empty() ? 0 : times.back()))};
        return true;
    }
    // Not done: 0x800 the tables of the parts about the earlier games (A_, P_, C_System.dat), 0x831, 0x85b / 0x85c the
    // emitter's other moves, 0x85f / 0x868 sprites loaded ahead, 0x8a1, 0x8e4 - 0x8e6 (the earlier
    // games themselves, where they are installed).
    default: break;
    }
    return false;
}

} // namespace nexas
