#include "opcodes.h"
#include "script_vm.h"

namespace nexas {

// The builtins the 2009 editions of BALDR SKY need for one route to lead to the next. Ids are Dive2's; the addresses are
// Dive2's (2009-11-10) where nothing else is said.
std::optional<bool> ScriptVm::call_builtin_baldr_2009(const ScriptProgram& prog, uint32_t id, const std::vector<Arg>& args,
                                                      VmWait& wait) {
    if (battle_command) {
        std::vector<int> numbers;
        for (const Arg& a : args) numbers.push_back(a.value);
        if (const auto result = battle_command(id, numbers)) {
            r_[0] = *result;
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
