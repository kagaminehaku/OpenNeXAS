#include "sakahari.h"

#include "opcodes.h"
#include "script_vm.h"

#include <algorithm>

namespace nexas {

std::unique_ptr<DatTable> sakahari_buttons(const DatTable& buttons) {
    // DATA (both tables, by place, picture and help text): 118 and 119 came later (two more questions to confirm), and
    // after the ten voice switches Majikoi goes on with more of them where this game has its system voices.
    constexpr int Rows = 263, MajikoiRows = 310, Added = 118, Voices = 254;
    if (buttons.count() != Rows) return nullptr;
    std::vector<int> from;
    for (int row = 0; row < MajikoiRows; ++row) {
        if (row < Added) from.push_back(row);
        else if (row >= Added + 2 && row < Voices) from.push_back(row - 2);
        else if (row >= SakahariSystemVoiceRow && row < SakahariSystemVoiceRow + SakahariSystemVoices)
            from.push_back(row - SakahariSystemVoiceRow + Voices - 2);
        else from.push_back(0); // an empty one
    }
    return buttons.with_rows(from);
}

// The builtins of Sakaagari Hurricane's scripts that Majikoi's never call. Ids are Majikoi's (ScriptProgram::load), and so
// are the addresses: the handlers of the two are the same ones.
std::optional<bool> ScriptVm::call_builtin_sakahari(const ScriptProgram& prog, uint32_t id, const std::vector<Arg>& args,
                                                    VmWait& wait) {
    const int n = static_cast<int>(args.size());
    auto I = [&](int i) { return i < n ? args[i].value : 0; };
    auto again = [&] {
        args_.insert(args_.end(), args.begin(), args.end());
        return n;
    };
    auto majikoi_a = [&](uint32_t to) { return call_builtin_majikoi_a(prog, to, again(), wait); };
    auto remake = [&](uint32_t to) { return call_builtin_parfait_remake(prog, to, again(), wait); };
    switch (id) {
    case 0x024: return false; // clears the wait state 0x800, which nothing here is in
    case 0x033: // called from the scene list ([0x57ee4a] and its row [0x57a754])
        r_[0] = replay ? 1 : 0;
        return false;
    case 0x050: return remake(0x54b); // 0x447110: a drift
    // Groups of sprites the engine makes itself: Majikoi A has the same ones, in the same order.
    case builtin::CreateObjectGroup:
        if (n > 1 && args[1].is_string) return majikoi_a(0x17a);
        return std::nullopt;
    case 0x092: case 0x093: case 0x094: case 0x095: case 0x096: case 0x097: case 0x098: case 0x099: case 0x09a: case 0x09b:
    case 0x09c: case 0x09d: // the last: whether the group is there
        return majikoi_a(id - 0x092 + 0x17c);
    case 0x09e: { // 0x443080 (slot, file, function every frame, function now, function at the end, up to 8 arguments)
        const ScriptProgram* program = n > 1 && args[1].is_string ? loader_(prog.str(I(1))) : nullptr;
        if (!program) return false;
        delete_script_object(I(0));
        script_objects_[I(0)] = ScriptObject{program, I(2), I(4), ++script_object_serial_, {}};
        std::vector<int> values;
        for (int i = 5; i < n; ++i) values.push_back(I(i));
        run_script_object(I(0), I(3), values);
        return false;
    }
    case 0x09f: // 0x443190 (slot, -1 = all)
        delete_script_object(I(0));
        return false;
    case 0x0a0: // whether the slot has one
        r_[0] = script_objects_.count(I(0)) ? 1 : 0;
        return false;
    case 0x124: { // 0x44bb80 (slot, Stand.dat row, effect, its 3 values): the stand changes at once
        StandState& st = scene_.stands[I(0)];
        st.slot = I(0);
        st.row = I(1);
        st.fade_ms = 0;
        st.leaving = false;
        if (I(2) != 0) st.effect = ImageEffect{I(2), I(3), I(4), I(5)};
        return false;
    }
    case 0x129: // 0x44c1d0 (slot, time, x %, y %, queued, wait): scaled
        scene_.stand_scales[I(0)] = {I(2) / 100.0, I(3) / 100.0, stand_ms(I(1))};
        return start_effect(Busy::Stand, I(0), 3, stand_ms(I(1)), I(5) != 0, wait);
    case 0x12d: return remake(0x509); // 0x44c6e0: rocking from one angle to the other
    case 0x14a: return wait_effects(Busy::Stand, I(0), 0xe, I(1) != 0, wait);
    case 0x14b: return remake(0x52c); // the row it shows
    case 0x14c: return remake(0x52e); // 0x44e1b0: its x
    case 0x150: return remake(0x532); // 0x44e470: x, y of the slot in StandPos.dat
    case 0x151: return remake(0x533);
    case 0x152: case 0x153: { // where it stands from there
        auto it = scene_.stand_offsets.find(I(0));
        r_[0] = it == scene_.stand_offsets.end() ? 0 : id == 0x152 ? it->second.x : it->second.y;
        return false;
    }
    case builtin::PlaySystemVoice: // 0x408fa0 (line): the chosen character's
        scene_.pending_audio.push_back({AudioKind::SystemVoice, I(0), false, "", 100, false, 0});
        return false;
    // Majikoi's function, which BALDR SKY's scripts call too.
    case 0x015: case 0x0e6: case 0x156: case 0x15b: case 0x178: return call_builtin_baldr(prog, id, args, wait);
    default: return std::nullopt;
    }
}

} // namespace nexas
