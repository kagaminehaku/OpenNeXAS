#include "opcodes.h"
#include "script_vm.h"

namespace nexas {

// The builtins the 2009 editions of BALDR SKY need for one route to lead to the next. Ids are Dive2's; the addresses are
// Dive2's (2009-11-10) where nothing else is said.
std::optional<bool> ScriptVm::call_builtin_baldr_2009(const ScriptProgram& prog, uint32_t id, const std::vector<Arg>& args,
                                                      VmWait& wait) {
    if (battle_command) {
        auto I = [&](size_t i) { return i < args.size() ? args[i].value : 0; };
        if (id == 0x09e) { // 0x5f7b20 (slot, file, function every frame, function now, function at the end, arguments: 99999 none)
            const ScriptProgram* program = args.size() > 1 && args[1].is_string ? loader_(prog.str(args[1].value)) : nullptr;
            if (!program) return false;
            delete_script_object(I(0));
            script_objects_[I(0)] = ScriptObject{program, I(2), I(4), ++script_object_serial_, {}};
            std::vector<int> values;
            for (size_t i = 5; i < args.size() && args[i].value != 99999; ++i) values.push_back(args[i].value);
            run_script_object(I(0), I(3), values);
            return false;
        }
        if (id == 0x09f) {
            delete_script_object(I(0));
            return false;
        }
        if (id == 0x1b3) { // 0x586240 (side, ?, face, name, text)
            auto text = [&](size_t i) { return i < args.size() && args[i].is_string ? prog.str(args[i].value) : std::string(); };
            if (battle_says) battle_says(I(0), I(2), text(3), text(4));
            return false;
        }
        if (id == 0x1b6) { // 0x485190 (0 a chapter's name 2 done 3 not done, number, name): over the picture for a while
            if (training_says) training_says(I(0), I(1), args.size() > 2 && args[2].is_string ? prog.str(args[2].value) : std::string());
            return false;
        }
        if (gear_command) {
            std::vector<int> numbers;
            for (const Arg& a : args) numbers.push_back(a.value);
            if (const auto result = gear_command(id, numbers)) {
                r_[0] = *result;
                if (id == 0x1c3 && I(0) == 0) sys_vars_[2] = 0; // the survival mode begins with its first stage
                static const std::map<uint32_t, int> kWindows = { // DiveX's own are 0x800 + their number
                    {0x1c0, 0}, {0x1c3, 0}, {0xab3, 0}, {0x1b0, 1}, {0x1b2, 1}, {0x1e7, 2}, {0x1c1, 3}, {0x1c4, 4},
                    {0x1bc, 5}, {0x1bb, 5}, {0xabe, 6}, {0xabd, 7}, {0xabb, 8}, {0xab4, 9}};
                const auto one = kWindows.find(id);
                const int window = one == kWindows.end() ? -1 : one->second;
                if (window < 0 || !gear_window || !gear_window(window)) return false;
                wait = {WaitKind::SystemMenu, static_cast<int>(builtin::BaldrMenu) + window};
                return true;
            }
        }
        if (id == 0x1e7) return false; // 0x585db0: the window with how it went, after a won fight
        if (id == 0x1cc) { // 0x415a00: after a lost one
            if (!battle_lost || !battle_lost()) return false;
            wait = {WaitKind::SystemMenu, static_cast<int>(builtin::GameOver) + (I(0) == 0 ? 0 : 1)};
            return true;
        }
        std::vector<int> numbers;
        for (const Arg& a : args) numbers.push_back(a.value);
        if (const auto result = battle_command(id, numbers)) {
            r_[0] = *result;
            if (id == 0x1e2 && battle_fights && battle_fights()) {
                if (battle_begins) battle_begins();
                battle_waits_ = true;
                wait = {WaitKind::Time, 16};
                return true;
            }
            if (id != 0x275 || !battle_acts || !battle_acts()) return false;
            --pc_; // 0x587df0: until everybody has done what they were told; asked again every frame
            wait = {WaitKind::Time, 16};
            return true;
        }
    }
    switch (id) {
    case 0x002: { // 0x606440 (Dive1 0x5ec720): OpenSaveMenu(variable)
        // The variable is 0 here and 1 in what is saved (Dive1 0x5b8625 / 0x5b8656): a save made after a route ends goes on
        // as a new game with the other routes open (Clear.bin, variable 6). -1 at the end of a chapter.
        scene_.menu_arg = args.empty() ? -1 : args[0].value;
        if (scene_.menu_arg >= 0) sys_vars_[scene_.menu_arg] = 0;
        wait = {WaitKind::SystemMenu, static_cast<int>(builtin::OpenSaveMenu)};
        return true;
    }
    case 0x19f: { // 0x4193f0: a dive opens the black screen (CDiveEffect 0x4aed70). TODO: its tunnel; it only gets light here.
        if (!battle_command) return std::nullopt;
        scene_.pending_audio.push_back({AudioKind::Se, -1, true, "Dive", 100, false, 0});
        scene_.pending_audio.push_back({AudioKind::Se, -1, true, "MVDive", 100, false, 0});
        return call_builtin_majikoi(prog, builtin::Transition0ba, {{200, false}, {0, false}}, wait);
    }
    case 0x1a3: // 0x41c377: the setting 章終了時にセーブメニューを開くか確認する ([0x842840])
        r_[0] = !baldr_ask_to_save || baldr_ask_to_save() ? 1 : 0;
        return false;
    case 0x1c7: // 0x41acc0: a yes / no question
        // DATA: 104 of the 108 calls ask セーブしますか？; the others belong to what is not there yet (taking over saves,
        // the replay of a battle) and get a no.
        if (!args.empty() && args[0].is_string && prog.str(args[0].value) == "セーブしますか？") {
            wait = {WaitKind::SystemMenu, static_cast<int>(builtin::AskToSave)};
            return true;
        }
        r_[0] = 0;
        return false;
    case 0x1dd: // 0x414410: is Dive1 installed? Flag 23 keeps the answer; the first half's routes need it.
        r_[0] = baldr_dive1_installed ? 1 : 0;
        return false;
    case 0x1de: // 0x414800: has Dive1 saves to take over (0 no, 1 yes, 2 yes, and Dive2 has some)? They name places in Dive1's
        r_[0] = 0; // own scripts, so none here.
        return false;
    case 0x9ad: // Core Defender's 0x1ad: how a stage ended. The stages are not there; 2 goes on with the story.
        r_[0] = 2;
        return false;
    default:
        return std::nullopt;
    }
}

bool ScriptVm::stopped_at(uint32_t builtin) const {
    return program_ && pc_ > 0 && pc_ <= static_cast<int>(program_->ops.size()) && program_->ops[pc_ - 1] == op::Call &&
           (program_->operands[pc_ - 1] & 0xffffu) == builtin;
}

} // namespace nexas
