// Majikoi S (2012, Generation::MajikoiS) builtin dispatcher (まじこいＳ.exe FUN_00570b70,
// 429-case switch at 0x570c28, jump table 0x57bf4c).
// Every id used across all 264 scripts (169 builtins + 3 user-defined functions 0x8000-0x8002)
// is verified against the exe image from the memory dump (Phase B Task B3). Builtins whose exe handlers
// match まじこい.exe forward through kMajikoiSIdMap to ScriptVm::call_builtin_majikoi without
// duplicating code (docs/adding-a-game.md).
#include "script_vm.h"
#include "vm/script_vm_shared.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>

namespace nexas {
namespace {

struct MajikoiSIdMap {
    uint32_t s_id;
    uint32_t m1_id;
    uint32_t s_handler;
    uint32_t m1_handler;
};

// Verified {S id, Majikoi 1 id, S handler, Majikoi 1 handler} map (parsed by cmake/vm_cases.cmake).
static const MajikoiSIdMap kMajikoiSIdMap[] = {
    // System, UI flags, variables & global lists
    {0x000, builtin::LoadSystemTable,   0x56a160, 0x44e700},
    {0x001, builtin::ResetScene,        0x569d60, 0x438430},
    {0x003, builtin::PlayMovie,         0x569b70, 0x44f5c0},
    {0x004, builtin::Random,            0x569b20, 0x44f440},
    {0x00c, builtin::EnableMenus,       0x58d960, 0x44eb20},
    {0x00d, builtin::DisableMenus,      0x58d940, 0x44eb50},
    {0x013, builtin::OpenLoadMenu,      0x58dfb0, 0x44ec00},
    {0x014, builtin::OpenConfig,        0x58da80, 0x44ed70},
    {0x01b, builtin::SaveCaption,       0x50c510, 0x44ee70},
    {0x04a, builtin::SetSysVar,         0x57cc40, 0x44f940},
    {0x04b, builtin::GetSysVar,         0x57cbd0, 0x44f980},
    {0x04d, builtin::GetFlag,           0x57cb20, 0x44fa50},
    {0x04e, builtin::SetGlobalList162,  0x57cb90, 0x44fab0}, // CG seen
    {0x050, builtin::SetGlobalList164,  0x57cb70, 0x44fb60}, // BGM seen
    {0x052, builtin::SetGlobalList166,  0x57cb50, 0x44fc10}, // Replay seen
    {0x053, builtin::GetGlobalList166,  0x57caf0, 0x44fc60},
    {0x054, builtin::SetEventSeen,      0x57cb30, 0x44fcc0}, // Event seen
    {0x055, builtin::GetEventSeen,      0x57cae0, 0x44fd10},
    {0x05d, builtin::Message,           0x50d610, 0x43a500},
    {0x05e, builtin::AppendMessage,     0x50d300, 0x445900},
    {0x064, builtin::AllTextReadOff,    0x50ccc0, 0x454030}, // 既読チェック無効 = 0
    {0x065, builtin::AllTextReadOn,     0x50cca0, 0x454050}, // 既読チェック無効 = 1
    {0x068, builtin::StopAuto,          0x50ca20, 0x453ff0},
    {0x069, builtin::StopSkip,          0x50ca00, 0x454010},
    {0x06d, builtin::Background,        0x50bdb0, 0x4500d0},
    {0x06e, builtin::ClearBackground,   0x50bd10, 0x450310},
    // Screen transitions (CFade / CCrossFade / CMosaicFade / CScrollFade / CScrollCrossFade / CCurtainFade / CWaveFade)
    {0x079, builtin::Transition0ba,     0x50f4a0, 0x4444c0}, // CFade Black Open
    {0x07a, builtin::Transition0bb,     0x50f410, 0x444510}, // CFade Black Close
    {0x07d, builtin::Transition0bc,     0x50f240, 0x444560}, // CFade White Open
    {0x07e, builtin::Transition0bd,     0x50f1b0, 0x4445b0}, // CFade White Close
    {0x07f, builtin::Transition0c0,     0x50f100, 0x4446b0}, // CCrossFade
    {0x08e, builtin::Transition0cf,     0x50e7f0, 0x444c10}, // CMosaicFade Black Open
    {0x08f, builtin::Transition0d0,     0x50e780, 0x444c50}, // CMosaicFade Black Close
    {0x095, builtin::WipeIn,            0x50e4f0, 0x444df0}, // CScrollFade Black Open
    {0x096, builtin::WipeOut,           0x50e470, 0x444e30}, // CScrollFade Black Close
    {0x09b, builtin::Transition0dc,     0x50f6f0, 0x444f70}, // CScrollCrossFade
    {0x09f, builtin::TransitionE0,      0x50e0b0, 0x445070}, // CCurtainFade Black Open
    {0x0a0, builtin::TransitionE1,      0x50e040, 0x4450b0}, // CCurtainFade Black Close
    {0x0aa, builtin::Transition0eb,     0x50db70, 0x445370}, // CWaveFade Black Open
    {0x0ab, builtin::Transition0ec,     0x50daf0, 0x4453b0}, // CWaveFade Black Close
    {0x0ac, builtin::Transition0ed,     0x50da60, 0x4453f0}, // CWaveFade White Open
    {0x0ad, builtin::Transition0ee,     0x50d9e0, 0x445430}, // CWaveFade White Close
    // Screen effects (+0x40 shift from S to Majikoi 1)
    {0x0b1, builtin::ScreenDarken,      0x510fa0, 0x443240},
    {0x0b2, builtin::ScreenWhite,       0x510c00, 0x443560},
    {0x0b3, builtin::ScreenMultiply,    0x510820, 0x443890},
    {0x0b4, builtin::ScreenAdd,         0x510440, 0x443c00},
    {0x0b5, builtin::ScreenShake,       0x510390, 0x443f70},
    {0x0b6, builtin::ScreenWave,        0x510340, 0x444000}, // 水平ラスター
    {0x0b8, builtin::ScreenShake0f8,    0x5102a0, 0x444080}, // 水平波
    {0x0bf, builtin::ScreenZoom0ff,     0x510010, 0x4441a0},
    {0x0c0, builtin::ScreenRoll,        0x50ffb0, 0x444210},
    {0x0c2, builtin::ScreenEffect102,   0x50fee0, 0x4442d0}, // 残像
    {0x0c5, builtin::ScreenScroll,      0x50fdf0, 0x444310},
    // Stands
    {0x0e2, builtin::ShowStand,         0x549b80, 0x44b1e0},
    {0x0e4, builtin::HideStand,         0x546150, 0x44b610},
    {0x0e5, builtin::MoveStand,         0x548fe0, 0x44b900},
    {0x0e8, builtin::EraseStand,        0x545ec0, 0x44be70},
    {0x0e9, builtin::OffsetStand,       0x548ec0, 0x44bfe0},
    {0x0ed, builtin::RotateStand,       0x548740, 0x44c440},
    {0x0f0, builtin::TurnStand,         0x5481e0, 0x44c800},
    {0x0f3, builtin::ShakeStand,        0x547c40, 0x44cc30},
    {0x0fb, builtin::StandEffect139,    0x546ab0, 0x44d6f0}, // StandAfterimage
    {0x0fc, builtin::FadeStand,         0x546880, 0x44d970},
    {0x0fe, builtin::WaitStand,         0x545e50, 0x44dce0},
    // Layers & object groups
    {0x11c, builtin::ShowImage,         0x58c040, 0x445a50},
    {0x11d, builtin::ShowSpm,           0x58be30, 0x445c20},
    {0x128, builtin::RemoveImage,       0x58acb0, 0x446d80},
    {0x129, builtin::MoveLayer,         0x58ab50, 0x447000},
    {0x12d, builtin::ScaleLayer,        0x58a620, 0x447460},
    {0x12f, builtin::RotateLayer,       0x58a310, 0x4476e0},
    {0x131, builtin::RotateLayerCycle,  0x58a090, 0x4478f0},
    {0x132, builtin::TurnLayer,         0x589f10, 0x447a20},
    {0x135, builtin::ShakeLayer,        0x589a20, 0x447de0},
    {0x136, builtin::LayerWave,         0x5898c0, 0x447f70},
    {0x13e, builtin::FadeLayer,         0x588c80, 0x448940},
    {0x13f, builtin::PulseLayer,        0x588b20, 0x448af0},
    {0x149, builtin::WaitLayer,         0x587d70, 0x448e90},
    {0x161, builtin::GetLayerX,         0x588400, 0x4498a0},
    {0x162, builtin::GetLayerY,         0x5883c0, 0x4498f0},
    {0x169, builtin::LayerExists,       0x5881a0, 0x449a80},
    {0x16d, builtin::DeleteObjectGroup, 0x590600, 0x449c90},
    // Audio
    {0x17f, builtin::StopBgm,           0x5114a0, 0x442700},
    {0x180, builtin::FadeBgmVolume,     0x511650, 0x442800},
    {0x187, builtin::WaitBgm,           0x511340, 0x442a60},
    {0x18b, builtin::PlaySeChannelEx,   0x56f040, 0x44ab40},
    {0x190, builtin::StopSeNow,         0x56ec50, 0x44ad80},
};

// UTF-8 codepoint helpers: ScriptProgram converts CP932 strings to UTF-8, so 1 UTF-8 codepoint ==
// 1 Shift-JIS character (DBCS lead+trail pair or ASCII byte), matching EXE 0x56b1c0/0x56b2e0/0x56b320.
std::vector<size_t> utf8_offsets(const std::string& s) {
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

std::string lower_ascii_s(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

} // namespace

bool ScriptVm::call_builtin_majikoi_s(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    argc = std::min(argc, static_cast<int>(args_.size()));
    std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);

    // 0x18b PlaySeChannelEx (EXE 0x56f040 -> 0x42cd70, A-1 0x4c3e80 -> 0x4c45e0): a looping play is
    // ignored while its channel already has a looping sound.
    if (id == 0x18b && argc > 7 && args[0].value >= 0 && args[7].value == 0 && scene_.looping_se.count(args[0].value))
        return false;

    for (const auto& entry : kMajikoiSIdMap) {
        if (entry.s_id == id)
            return call_builtin_majikoi(prog, entry.m1_id, args, wait);
    }

    const int n = static_cast<int>(args.size());
    auto I = [&](int i) { return i < n ? args[i].value : 0; };
    auto S = [&](int i) -> const std::string& {
        static const std::string empty;
        if (i >= n) return empty;
        return args[i].is_string ? resolve_str(prog, args[i].value) : empty;
    };
    auto effect_args = [&](int i) {
        ImageEffect e;
        if (i < n) e = ImageEffect{I(i), i + 1 < n ? I(i + 1) : 100, i + 2 < n ? I(i + 2) : 100, i + 3 < n ? I(i + 3) : 100};
        return e;
    };

    r_[0] = 0;
    switch (id) {
    // --- System & UI flags ---
    case 0x002: // EXE 0x569c50: Quit(play_skit); 0 closes immediately, non-zero starts System.bin #1 exit skit
        scene_.menu_arg = n > 0 ? I(0) : 0;
        if (I(0) == 0) {
            scene_.quit_requested = true;
            wait = end();
            return true;
        }
        wait = {WaitKind::SystemMenu, static_cast<int>(builtin::Quit)};
        return true;
    case 0x005: // EXE 0x56a000: Wait(time, mode); time > 0 waits (0x4000), time == 0 waits for click (0x4)
        if (I(0) > 0) {
            wait = {WaitKind::Time, time_ms(I(0)), I(1)};
            return true;
        }
        wait = {WaitKind::Click, 0};
        return true;
    case 0x009: { // EXE 0x569d80: GetLocalTime(y,m,d,h,min,s) -> sys_vars[arg_i] (skips < 0)
        std::time_t t = std::time(nullptr);
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &t);
#else
        localtime_r(&t, &local);
#endif
        int parts[6] = {local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec};
        for (int i = 0; i < std::min(n, 6); ++i)
            if (I(i) >= 0) sys_vars_[I(i)] = parts[i];
        break;
    }
    case 0x00e: // EXE 0x58d920: EnableSave (セーブ無効 = 0) — UI guard flag, deliberate no-op in VM
    case 0x00f: // EXE 0x58da00: DisableSave(reason) (セーブ無効 = 1) — UI guard flag, deliberate no-op in VM
    case 0x011: // EXE 0x58d980: DisableReturnToTitle(reason) (タイトルへ戻る無効 = 1) — UI guard flag, no-op in VM
        break;
    case 0x015: { // EXE 0x58ea10: OpenExtraMode(mode_bit, mask) — 1=CG, 2=Music, 4=Replay, 8=Event (wait 0x200000)
        int mapped = I(0) == 1 ? builtin::OpenCgMode : I(0) == 2 ? builtin::OpenMusicMode
                   : I(0) == 4 ? builtin::OpenReplayMode : builtin::OpenEventMode;
        scene_.menu_arg = I(0);
        wait = {WaitKind::SystemMenu, mapped};
        return true;
    }
    case 0x018: // EXE 0x50c790: AutoSave(immediate) — if !replay && immediate != 0 writes autosave (0x5564a0)
        if (!replay && I(0) != 0) {
            scene_.autosave = true;
            wait = {WaitKind::Time, 0};
            return true;
        }
        break;
    case 0x019: // EXE 0x50c670: LoadLatestSave(only_if_flag) — UI boot continue check, no-op in VM
        break;
    case 0x01d: // EXE 0x50c540: PushPrevChoiceSave(immediate, caption) — records previous-choice jump caption
        if (I(0) != 0) scene_.save_caption = S(1);
        break;
    case 0x01e: // EXE 0x5712c6: GetConfigFlag(idx) -> [0x82a178 + idx*4] (0 = auto-save before choice; 0 in VM)
        r_[0] = 0;
        break;
    case 0x01f: // EXE 0x56b090: LoadScriptTable(slot, file) — auxiliary .dat table loader, UI/script helper no-op
    case 0x022: // EXE 0x56a900: OpenUrl(url, a, b) — survey browser link, deliberate no-op
        break;
    case 0x023: // EXE 0x56aae0: FileExists(name) -> 1 if present in archive manager (0x4e4150), else 0
        r_[0] = (file_exists && file_exists(S(0))) ? 1 : 0;
        break;
    case 0x035: // EXE 0x50c980: ResetMouseCursor (CMouseCursor::vt+0x10) — UI-only, deliberate no-op
        break;
    case 0x037: // EXE 0x50c9e0: EnableInput (入力無効 = 0)
        scene_.skip_jump = false;
        scene_.skip_jump_func = -1;
        break;
    case 0x038: // EXE 0x50c990: DisableInput(skip_bank, allow_lclick_skip) (入力無効 = 1)
        scene_.skip_jump = I(0) >= 0;
        scene_.skip_jump_func = I(0);
        break;

    // --- Script flow ---
    case 0x03d: { // EXE 0x58ef70 -> 0x55c1c0 -> 0x4e67e0: JumpFile(file, func, args...)
        std::string target_name = S(0);
        int fn = I(1);
        const ScriptProgram* target = loader_(target_name);
        if (!target) {
            log("0x03d: cannot load " + target_name);
            wait = end();
            return true;
        }
        auto it = target->functions.find(fn);
        if (it == target->functions.end()) {
            log("0x03d: " + target_name + " has no function " + std::to_string(fn));
            wait = end();
            return true;
        }
        calls_.clear();
        user_calls_.clear();
        dyn_strings_.clear();
        vars_by_program_.erase(target);
        str_vars_by_program_.erase(target);
        initialized_programs_.erase(target);
        enter(target);
        auto params = target->function_params.find(fn);
        auto defs = target->function_defaults.find(fn);
        if (params != target->function_params.end()) {
            for (size_t i = 0; i < params->second.size(); ++i) {
                int val = 2 + i < args.size() ? args[2 + i].value : 99999;
                if (val == 99999 && defs != target->function_defaults.end() && i < defs->second.size())
                    val = defs->second[i];
                (*vars_)[params->second[i]] = val;
            }
        }
        pc_ = it->second + 1;
        if (lower_ascii_s(target_name) == "system.bin") {
            scene_.images.clear();
            scene_.buttons.clear();
            scene_.stands.clear();
            scene_.choices.clear();
            scene_.window_visible = false;
        }
        break;
    }
    case 0x03e: { // EXE 0x58ee60: JumpEvent(event_row, args...)
        if (!event_entry) break;
        auto [file, fn] = event_entry(I(0));
        if (file.empty()) break;
        if (!start(file, fn)) { wait = end(); return true; }
        break;
    }
    case 0x03f: { // EXE 0x58edb0: JumpLocal(func, args...)
        int fn = I(0);
        auto it = prog.functions.find(fn);
        if (it == prog.functions.end()) {
            log("0x03f: " + prog.name + " has no function " + std::to_string(fn));
            wait = end();
            return true;
        }
        user_calls_.clear();
        auto params = prog.function_params.find(fn);
        auto defs = prog.function_defaults.find(fn);
        if (params != prog.function_params.end()) {
            for (size_t i = 0; i < params->second.size(); ++i) {
                int val = 1 + i < args.size() ? args[1 + i].value : 99999;
                if (val == 99999 && defs != prog.function_defaults.end() && i < defs->second.size())
                    val = defs->second[i];
                (*vars_)[params->second[i]] = val;
            }
        }
        pc_ = it->second + 1;
        break;
    }
    case 0x040: { // EXE 0x58f4c0: CallFile(file, func, args...)
        const ScriptProgram* target = loader_(S(0));
        if (target) call_function(target, I(1), args, 2);
        else log("0x040: cannot load " + S(0));
        break;
    }
    case 0x041: // EXE 0x58f320: CallLocal(func, args...)
        call_function(&prog, I(0), args, 1);
        break;
    case 0x042: // EXE 0x58f060: ReturnCall()
        if (!return_from_function()) { wait = end(); return true; }
        if (callback_depth_ >= 0 && static_cast<int>(calls_.size()) < callback_depth_) {
            wait = {WaitKind::Time, 0};
            return true;
        }
        break;

    // --- Variables ---
    case 0x04c: // EXE 0x57cbb0: SetGlobalFlag(idx, val, save) — value is arg 1, as Majikoi 1 0x160
        global_.flags[I(0)] = I(1);
        break;

    // --- Choices, buttons & message window ---
    case 0x056: { // EXE 0x5900f0: AddChoice(slot, text, flags); empty text removes slot
        const std::string& raw = S(1);
        if (raw.empty()) {
            scene_.choices.erase(std::remove_if(scene_.choices.begin(), scene_.choices.end(),
                                                [&](const Choice& o) { return o.value == I(0); }),
                                 scene_.choices.end());
            break;
        }
        Choice c{I(0), utf32_to_utf8(MessageText::parse(raw).text)};
        auto it = std::find_if(scene_.choices.begin(), scene_.choices.end(), [&](const Choice& o) { return o.value >= c.value; });
        if (it != scene_.choices.end() && it->value == c.value) *it = std::move(c);
        else scene_.choices.insert(it, std::move(c));
        break;
    }
    case 0x057: // EXE 0x5727c5 -> 0x5903d0: RunChoice(default_choice, cancellable, autosave, time_limit)
        if (!scene_.choices.empty()) {
            scene_.choice_default = I(0);
            scene_.choice_cancel = I(1) != 0;
            wait = {WaitKind::Choice, I(3) > 0 ? time_ms(I(3)) : 0};
            return true;
        }
        r_[0] = 0;
        break;
    case 0x058: { // EXE 0x572868 -> 0x5901c0: WaitButton(cb_file, cb_func, default, cancel, autosave, time_limit)
        for (auto it = scene_.buttons.begin(); it != scene_.buttons.end();)
            it = scene_.images.count(*it) ? std::next(it) : scene_.buttons.erase(it);
        scene_.button_function = n > 1 ? I(1) : -1;
        scene_.button_cancel = n > 3 && I(3) != 0;
        if (!scene_.buttons.empty()) { wait = {WaitKind::Button, 0}; return true; }
        r_[0] = -1;
        break;
    }
    case 0x05a: // EXE 0x57ca60: MessageWindow(style) — sets ウィンドウタイプ (no wait bit in S)
        scene_.window_visible = true;
        scene_.window_plain = I(0);
        break;
    case 0x05b: // EXE 0x57c910: ClearMessage() — hides message window & clears name/face/text
        scene_.window_visible = false;
        scene_.speaker.clear();
        scene_.face_row = -1;
        scene_.face_file.clear();
        scene_.message = {};
        break;
    case 0x062: // EXE 0x50d1a0: MessageBox(msg, is_win32_modal) — in-game CMessageBox / Win32 dialog; no-op in VM
        log("0x062 msgbox: " + S(0));
        break;
    case 0x06a: // EXE 0x50ca70: EndSkipToChoice / SetChapterTitle(title) — clears fast-forward flag, stores title
        if (!S(0).empty()) scene_.save_caption = S(0);
        break;

    // --- S-specific screen transitions (not 1:1 with Majikoi 1 arg layout) ---
    case 0x087: case 0x088: // EXE 0x50ec20 / 0x50eb90: CFade Zoom Black Open/Close (7 args, noWait = arg 6)
    case 0x089: case 0x08a: // EXE 0x50eaf0 / 0x50ea60: CFade Zoom White Open/Close (7 args, noWait = arg 6)
    case 0x08b: case 0x08c: // EXE 0x50e9c0 / 0x50e930: CFade Zoom White Open/Close (7 args, noWait = arg 6)
    case 0x08d:             // EXE 0x50e880: CCrossFade Zoom (12 args, noWait = arg 11)
    case 0x090: case 0x091: // EXE 0x50e6f0 / 0x50e680: CMosaicFade White Open/Close (2 args, noWait = arg 1)
    case 0x092: case 0x093: // EXE 0x50e5f0 / 0x50e580: CMosaicFade White Open/Close (2 args, noWait = arg 1)
    case 0x097: case 0x098: // EXE 0x50e3e0 / 0x50e360: CScrollFade White Open/Close (3 args, dir=arg1, noWait=arg2)
    case 0x099: case 0x09a: // EXE 0x50e2d0 / 0x50e250: CScrollFade White Open/Close (3 args, dir=arg1, noWait=arg2)
    case 0x0a5: {           // EXE 0x50f5d0: CRuleCrossFade(time, rule, noWait)
        bool closes = (id == 0x088 || id == 0x08a || id == 0x08c || id == 0x091 || id == 0x093 ||
                       id == 0x098 || id == 0x09a);
        bool white = (id == 0x089 || id == 0x08a || id == 0x08b || id == 0x08c ||
                      (id >= 0x090 && id <= 0x093) || (id >= 0x097 && id <= 0x09a));
        if (closes || scene_.background_row >= 0) scene_.curtain_closed = scene_.screen_covered = closes;
        if (closes) scene_.curtain_color = white ? 0xffffff : 0;
        int ms = I(0) > 0 ? screen_ms(I(0)) : 0;
        scene_.transition_ms = std::max(ms, 1);
        scene_.transition_closes = closes;
        scene_.transition_easing = (I(0) >> 16) & 3;
        scene_.transition_rule = (id == 0x0a5) ? I(1) : 0;
        scene_.transition_dir = (id >= 0x097 && id <= 0x09a) ? I(1) : 0;
        scene_.transition_arg2 = 0;
        scene_.transition_zoom_x = scene_.transition_zoom_y = 256;
        scene_.transition_cx = scene_.transition_cy = 0;
        if (id == 0x08d) {
            scene_.transition_kind = SceneState::TransitionCross;
            scene_.transition_mode = 0;
        } else if (id == 0x0a5) {
            scene_.transition_kind = SceneState::TransitionRule;
            scene_.transition_mode = 0;
        } else if (id >= 0x090 && id <= 0x093) {
            scene_.transition_kind = SceneState::TransitionMosaic;
            scene_.transition_mode = closes ? 3 : 1;
        } else if (id >= 0x097 && id <= 0x09a) {
            scene_.transition_kind = SceneState::TransitionScroll;
            scene_.transition_mode = closes ? 3 : 1;
        } else {
            scene_.transition_kind = SceneState::TransitionFade;
            scene_.transition_mode = white ? (closes ? 3 : 1) : (closes ? 2 : 0);
            if (n >= 6) {
                scene_.transition_zoom_x = (I(2) << 8) / 100;
                scene_.transition_zoom_y = (I(3) << 8) / 100;
                scene_.transition_cx = I(4);
                scene_.transition_cy = I(5);
            }
        }
        if (start_effect(Busy::Screen, 0, 0, ms, n > 0 && I(n - 1) == 0, wait)) return true;
        break;
    }
    case 0x0af: { // EXE 0x50f860 -> 0x551d10: ResetSceneTransition(time, noWait)
        int ms = I(0) > 0 ? time_ms(I(0)) : 0;
        scene_.screen = {};
        if (start_effect(Busy::Screen, 0, 0, ms, I(1) == 0, wait)) return true;
        break;
    }

    // --- S-specific screen effects (vertical raster/wave, noise, trail variants, mosaic) ---
    case 0x0b7: // EXE 0x5102f0 -> 0x520700: VerticalRaster(time, amp, wavelength, period, wait) (type 4)
    case 0x0b9: // EXE 0x510250 -> 0x5202e0: VerticalWave(time, amp, wavelength, period, wait) (type 6)
    case 0x0ba: // EXE 0x510200 -> 0x5200e0: HorizNoise(time, val, rate, wait) (type 7)
    case 0x0bb: // EXE 0x5101b0 -> 0x51fee0: VertNoise(time, val, rate, wait) (type 8)
    case 0x0c3: // EXE 0x50fe90 -> 0x51ee90: TrailScroll(time, level, speed, angle, wait) (type 0xf)
    case 0x0c4: // EXE 0x50fe40 -> 0x51ee90: TrailZoom(time, level, zoom, wait) (type 0xf)
    case 0x0c6: { // EXE 0x50fda0 -> 0x51eb90: ScreenMosaic(time, level, wait) (type 0x11)
        int ms = time_ms(I(0));
        if (id == 0x0c3 || id == 0x0c4) {
            int a = I(1);
            scene_.screen.trail_alpha = a <= 0 ? 256 : 256 / (a + 1);
            scene_.screen.trail_speed = (id == 0x0c3) ? I(2) : 0;
            scene_.screen.trail_angle = (id == 0x0c3) ? I(3) : 0;
            scene_.screen.trail_zoom = (id == 0x0c4) ? I(2) : 0;
            scene_.screen.trail_ms = ms;
            scene_.screen.trail_easing = (I(0) & 0x10000) ? 1 : (I(0) & 0x20000) ? 2 : 0;
        }
        int type = id == 0x0b7 ? 4 : id == 0x0b9 ? 6 : id == 0x0ba ? 7 : id == 0x0bb ? 8
                 : id == 0x0c6 ? 0x11 : 0xf;
        if (start_effect(Busy::Screen, 0, type, ms, n > 0 && I(n - 1) != 0, wait)) return true;
        break;
    }

    // --- S-specific stands ---
    case 0x0e6: { // EXE 0x549f00 -> 0x549bc0: ShowStandChange(slot, row, time, noWait, filter, p1)
        StandState& st = scene_.stands[I(0)];
        st.slot = I(0);
        st.row = I(1);
        st.effect = effect_args(4);
        int ms = stands_still() ? 0 : stand_ms(I(2));
        st.fade_ms = ms;
        if (start_effect(Busy::Stand, I(0), 0, ms, I(3) == 0, wait)) return true;
        break;
    }
    case 0x0eb: { // EXE 0x548af0: ScaleStand(slot, time, sx%, sy%, queued, wait)
        int ms = stand_ms(I(1));
        if (start_effect(Busy::Stand, I(0), 3, ms, I(5) != 0, wait)) return true;
        break;
    }
    case 0x10e: { // EXE 0x545820: GetStandCharId(slot) -> Char/Stand id or -1
        auto it = scene_.stands.find(I(0));
        r_[0] = (it != scene_.stands.end() && stand_char_id) ? stand_char_id(it->second.row) : -1;
        break;
    }
    case 0x115: { // EXE 0x5465e0: GetStandX(slot) -> stand X offset
        auto it = scene_.stand_offsets.find(I(0));
        r_[0] = it != scene_.stand_offsets.end() ? it->second.x : 0;
        break;
    }
    case 0x116: { // EXE 0x546540: GetStandY(slot) -> stand Y offset
        auto it = scene_.stand_offsets.find(I(0));
        r_[0] = it != scene_.stand_offsets.end() ? it->second.y : 0;
        break;
    }
    case 0x119: // EXE 0x546520: StandExists(slot) -> 1/0
        r_[0] = scene_.stands.count(I(0)) ? 1 : 0;
        break;

    // --- S-specific layers ---
    case 0x125: { // EXE 0x58b130: ShowVisualLayer(layer, visual_row, x, y, flags, filter, p1, p2, p3)
        ImageLayer layer;
        layer.file = "#visual:" + std::to_string(I(1));
        layer.x = layer.put_x = layer.show_x = I(2);
        layer.y = layer.put_y = layer.show_y = I(3);
        layer.flags = I(4);
        layer.effect = effect_args(5);
        if (auto old = scene_.images.find(I(0)); old != scene_.images.end()) layer.sprite_serial = old->second.sprite_serial;
        else layer.sprite_serial = ++scene_.next_sprite_serial;
        scene_.images[I(0)] = layer;
        break;
    }
    case 0x127: { // EXE 0x58af30: ShowNmvLayer(layer, file, x, y, flags) — .nmv / animated overlay object
        ImageLayer layer;
        layer.file = S(1);
        layer.x = layer.put_x = layer.show_x = I(2);
        layer.y = layer.put_y = layer.show_y = I(3);
        layer.flags = I(4);
        if (auto old = scene_.images.find(I(0)); old != scene_.images.end()) layer.sprite_serial = old->second.sprite_serial;
        else layer.sprite_serial = ++scene_.next_sprite_serial;
        scene_.images[I(0)] = layer;
        break;
    }
    case 0x134: // EXE 0x589bf0: SwingLayer(layer, time, yawA, pitchA, yawB, pitchB, queued) — no wait
        break;
    case 0x138: { // EXE 0x589600 (A 0x144, EXE A-1 0x4bf460): LayerWave2(layer, time, amp, wavelength, period, queued, wait)
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            SpriteWave& w = it->second.wave;
            w.raster_type = 0;
            w.b_amp = I(2); w.b_freq = I(3); w.b_speed = I(4);
            w.b_ms = time_ms(I(1)); w.b_easing = fade_easing(I(1)); ++w.b_serial;
        }
        if (start_effect(Busy::Layer, I(0), 0xc, time_ms(I(1)), I(6) != 0, wait)) return true;
        break;
    }
    case 0x146: // EXE 0x5885d0: SetLayerButton(layer, text, is_button, enabled, pixel_hit)
        if (I(2) != 0) scene_.buttons.insert(I(0));
        else scene_.buttons.erase(I(0));
        scene_.button_meta[I(0)] = {I(3) != 0, false, I(4) != 0}; // a click on a disabled one: 0x586487
        break;
    case 0x167: { // EXE 0x58c4f0: GetLayerWidth(layer) -> obj->width (+0x138)
        auto it = scene_.images.find(I(0));
        r_[0] = (it != scene_.images.end() && layer_size) ? layer_size(it->second).first : 0;
        break;
    }
    case 0x168: { // EXE 0x58c400: GetLayerHeight(layer) -> obj->height (+0x13c)
        auto it = scene_.images.find(I(0));
        r_[0] = (it != scene_.images.end() && layer_size) ? layer_size(it->second).second : 0;
        break;
    }

    // --- S-specific audio ---
    case 0x17d: // EXE 0x511980: PlayBgm(row, vol, pan, speed, ?) — marks BGM heard in list 0x164
        if (I(0) >= 0) global_.lists[0x164][I(0)] = 1;
        scene_.pending_audio.push_back({AudioKind::Bgm, I(0), true, "", I(1), true, 0});
        bgm_started_ = now();
        bgm_wait_position_ = 0;
        break;
    case 0x17e: // EXE 0x5117f0: PlayBgmEx(row, fade, vol, pan, speed, loopStart, loopEnd) — marks heard in 0x164
        if (I(0) >= 0) global_.lists[0x164][I(0)] = 1;
        scene_.pending_audio.push_back({AudioKind::Bgm, I(0), true, "", I(2), true, I(1) > 0 ? time_ms(I(1)) : 0});
        bgm_started_ = now();
        bgm_wait_position_ = 0;
        break;
    case 0x183: // EXE 0x5115c0 -> 0x550390: FadeBgmPan(time, pan) — pan not modelled in mixer, no wait
        break;
    case 0x189: { // EXE 0x56ebc0 -> 0x54e480: PlaySeOneShot(name, vol, pan, speed, wait)
        scene_.pending_audio.push_back({AudioKind::Se, -1, true, S(0), I(1), false, 0, I(3) > 0 ? I(3) : 100});
        int ch = play_se(-1, S(0), false);
        if (I(4) != 0 && wait_effects(Busy::Se, ch, -1, false, wait)) return true;
        break;
    }
    case 0x18c: { // EXE 0x56ed30: StopSe(channel, fade, wait)
        int fade = I(1) > 0 ? time_ms(I(1)) : 0;
        if (I(0) < 0) scene_.looping_se.clear();
        else scene_.looping_se.erase(I(0));
        scene_.pending_audio.push_back({AudioKind::Se, I(0), false, "", 100, false, fade});
        VmWait ignore;
        wait_effects(Busy::Se, I(0), -1, true, ignore);
        if (start_effect(Busy::Se, I(0) < 0 ? 0 : I(0), 0, fade, I(2) != 0, wait)) return true;
        break;
    }
    case 0x18d: // EXE 0x56efe0 -> 0x54dfb0: FadeSeVolume(channel, time, vol)
        scene_.pending_audio.push_back({AudioKind::SeVolume, I(0), true, "", I(2), false, I(1) > 0 ? time_ms(I(1)) : 0});
        break;
    case 0x18e: // EXE 0x56ef70 -> 0x54df20: FadeSePan(channel, time, pan) — pan not modelled in mixer, no wait
        break;
    case 0x197: // EXE 0x545650 -> 0x54a790: StopLoopVoice() — destroys CLoopVoice (DAT_0083d478)
        scene_.pending_audio.push_back({AudioKind::Voice, -1, false, "", 0, false, 0});
        break;
    case 0x1a4: // EXE 0x50c1d0: PlayVoiceFile(filename)
        if (!S(0).empty())
            scene_.pending_audio.push_back({AudioKind::Voice, 0, true, S(0), 100, false, 0});
        break;
    case 0x1a5: // EXE 0x50c1a0: StopVoice()
        scene_.pending_audio.push_back({AudioKind::Voice, -1, false, "", 0, false, 0});
        break;
    case 0x1a6: // EXE 0x50c180: WaitVoice() (sets wait 0x1000000; audio finishes immediately in headless VM)
        break;

    // --- String manipulation (character-indexed, EXE 0x56b1c0..0x56b3a0) ---
    case 0x1a9: { // EXE 0x56b3a0: StrErase(str, pos, count)
        const std::string& src = S(0);
        auto off = utf8_offsets(src);
        int len = static_cast<int>(off.size()) - 1;
        int pos = std::clamp(I(1), 0, len);
        int cnt = I(2) < 0 ? (len - pos) : std::min(I(2), len - pos);
        std::string out = src.substr(0, off[pos]) + src.substr(off[pos + cnt]);
        r_[0] = alloc_str(std::move(out));
        break;
    }
    case 0x1aa: { // EXE 0x56b330: StrSubstr(str, pos, count)
        const std::string& src = S(0);
        auto off = utf8_offsets(src);
        int len = static_cast<int>(off.size()) - 1;
        int pos = std::clamp(I(1), 0, len);
        int cnt = I(2) < 0 ? (len - pos) : std::min(I(2), len - pos);
        r_[0] = alloc_str(src.substr(off[pos], off[pos + cnt] - off[pos]));
        break;
    }
    case 0x1ab: { // EXE 0x56b1c0: StrFind(haystack, needle) -> character index or -1
        const std::string& hay = S(0);
        const std::string& ndl = S(1);
        size_t pos = hay.find(ndl);
        if (pos == std::string::npos) {
            r_[0] = -1;
        } else {
            auto off = utf8_offsets(hay);
            int idx = static_cast<int>(std::lower_bound(off.begin(), off.end(), pos) - off.begin());
            r_[0] = idx;
        }
        break;
    }
    case 0x1ac: { // EXE 0x56b320 -> 0x56b2a0: StrLen(str) -> character count
        auto off = utf8_offsets(S(0));
        r_[0] = static_cast<int>(off.size()) - 1;
        break;
    }

    default:
        ++unhandled_[id];
        break;
    }
    return false;
}

} // namespace nexas
