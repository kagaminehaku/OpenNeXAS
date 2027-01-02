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
    auto I = [&](size_t i) { return i < args.size() ? args[i].value : 0; };
    // The chapters: how often each was finished, less 1 (0: never begun), and the one that plays; kept with the scripts' variables.
    constexpr int ChapterNow = 0x42530000, Chapters = ChapterNow + 1;
    switch (id) {
    case 0x195: case 0x196: { // 0x421950, 0x421af0 (CLoopVoice): (character, file, volume, pan, speed) / (.., fade, volume, from, pan, speed)
        const std::string file = args.size() > 1 && args[1].is_string ? prog.str(args[1].value) : std::string();
        if (I(0) < 0 || file.empty()) return false;
        const bool fades = id == 0x196;
        const int channel = SceneState::LoopVoice + I(0), volume = I(fades ? 3 : 2);
        scene_.looping_se[channel] = {file, volume, 100};
        scene_.pending_audio.push_back({AudioKind::Se, channel, true, file, volume, true, fades && I(2) > 0 ? time_ms(I(2)) : 0});
        if (fades) scene_.pending_audio.back().start_volume = I(4);
        scene_.pending_audio.back().voice_char = I(0);
        return false;
    }
    case 0x197: case 0x19b: // 0x421860 (character, -1 all, fade, wait), 0x4217d0 (character): they stop
        for (auto it = scene_.looping_se.lower_bound(SceneState::LoopVoice); it != scene_.looping_se.end();) {
            if (I(0) >= 0 && it->first != SceneState::LoopVoice + I(0)) {
                ++it;
                continue;
            }
            scene_.pending_audio.push_back({AudioKind::Se, it->first, false, "", 100, false, id == 0x197 && I(1) > 0 ? time_ms(I(1)) : 0});
            it = scene_.looping_se.erase(it);
        }
        return false;
    case 0x198: { // 0x421710 (character, time, volume)
        const int channel = SceneState::LoopVoice + I(0);
        const auto it = scene_.looping_se.find(channel);
        if (it == scene_.looping_se.end()) return false;
        it->second.volume = I(2);
        scene_.pending_audio.push_back({AudioKind::SeVolume, channel, true, "", I(2), false, I(1) > 0 ? time_ms(I(1)) : 0});
        scene_.pending_audio.back().voice_char = I(0);
        return false;
    }
    case 0x19e: return false; // 0x412520: with a setting, the game goes on from the last save instead of its title
    case 0x1a0: { // 0x412570: a chapter begins; the one before it is finished
        int& now = sys_vars_[ChapterNow];
        if (now > 0) ++sys_vars_[Chapters + now - 1];
        now = I(0) + 1;
        if (I(0) >= 0 && sys_vars_[Chapters + I(0)] == 0) sys_vars_[Chapters + I(0)] = 1;
        return false;
    }
    case 0x1a1: { // 0x412680: the one that plays, -1 none
        const auto it = sys_vars_.find(ChapterNow);
        r_[0] = it == sys_vars_.end() ? -1 : it->second - 1;
        return false;
    }
    case 0x1a2: { // [0x832cb0 + 32 x chapter]: how often it was finished, -1 never begun
        const auto it = sys_vars_.find(Chapters + I(0));
        r_[0] = it == sys_vars_.end() ? -1 : it->second - 1;
        return false;
    }
    case 0x1a5: return false; // 0x412700: around a scene played again from the menu
    case 0x1a6: return false; // a table of the battles is read, which happens here when one begins
    // Dive2's recollection states outlive individual save slots. As with
    // SetGlobalList, the last argument requests persistence on change.
    case 0x1a7: {
        if (args.size() != 3 || I(0) < 0) return std::nullopt;
        int& slot = global_.lists[0x1a7][I(0)];
        if (slot != I(1)) {
            slot = I(1);
            if (I(2) != 0 && on_global_save) on_global_save();
        }
        return false;
    }
    case 0x1a8:
        if (args.size() != 1 || I(0) < 0) return std::nullopt;
        r_[0] = read_global_list(0x1a7, I(0));
        return false;
    case 0x1aa: return false; // 0x4126a0: the marks of the chapters begun since the last clear, for the route map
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
