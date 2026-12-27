// Helpers the generation dispatchers (script_vm_majikoi.cpp, script_vm_aozora.cpp,
// script_vm_parfait.cpp) share with script_vm.cpp. Internal to the VM.
#pragma once

#include "script_vm.h"

#include <cstdint>
#include <cstdio>
#include <string>

namespace nexas {

// The exe's frame count of a time argument: (value & 0xffff) × 3 / 5, truncated, except that the
// whole value 1 gives one frame (0x448940 and the other handlers: with easing bits set, 1 unit
// gives 0 frames).
inline int frames_of(int value) { return value == 1 ? 1 : (value & 0xffff) * 3 / 5; }

// The easing of a sprite fade (0x478544): the time's high half exactly 0x10000 accelerates,
// 0x20000 decelerates.
inline int fade_easing(int time) {
    uint32_t high = static_cast<uint32_t>(time) & 0xffff0000u;
    return high == 0x10000 ? 1 : high == 0x20000 ? 2 : 0;
}

// 0x064 / 0x13a's mode → the sprite's blit flag (table at 0x448947; other modes read past it).
inline int fade_blit(int mode) {
    static const int table[] = {0, 0x10, 0x20, 0x80, 0x100, 0x200, 0x100000};
    return mode >= 0 && mode < 7 ? table[mode] : 0x80;
}

inline std::string hex(uint32_t v) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%x", v);
    return buf;
}

// A sprite builtin's time in frames (0x44cc30 / 0x447de0): 1 stays 1, else (v & 0xffff) x 3 / 5.
inline int sprite_frames(int v) { return v == 1 ? 1 : (v & 0xffff) * 3 / 5; }

// A layer or stand action with the `queued` argument goes on the sprite's queue (0x478940: at once when the
// queue is empty and its counters are done); without it the queue is applied at once first
// (0x475c50). The layer record keeps the new value either way.
inline void queue_sprite_action(SceneState& scene, bool is_stand, int target, bool queued, QueuedSpriteAction::Kind kind,
                                int ms, int easing, int mx, int my, double a, double b) {
    QueuedSpriteAction q;
    q.is_stand = is_stand;
    q.target = target;
    q.kind = kind;
    q.now = !queued;
    q.ms = ms, q.easing = easing, q.move_x = mx, q.move_y = my, q.a = a, q.b = b;
    scene.queued_actions.push_back(q);
}

// UTF-8 codepoint helpers: ScriptProgram converts CP932 strings to UTF-8, so 1 UTF-8 codepoint ==
// 1 Shift-JIS character (DBCS lead+trail pair or ASCII byte), matching EXE 0x56b1c0/0x56b2e0/0x56b320.
inline std::vector<size_t> utf8_offsets(const std::string& s) {
    std::vector<size_t> off;
    for (size_t i = 0; i < s.size();) {
        off.push_back(i);
        unsigned char c = static_cast<unsigned char>(s[i]);
        size_t step = (c < 0x80) ? 1 : (c < 0xE0) ? 2 : (c < 0xF0) ? 3 : 4;
        i += std::min(step, s.size() - i);
    }
    off.push_back(s.size());
    return off;
}

} // namespace nexas
