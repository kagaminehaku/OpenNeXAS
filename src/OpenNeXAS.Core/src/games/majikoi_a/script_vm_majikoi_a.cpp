// Majikoi A (2016, Generation::MajikoiA) builtin dispatcher.
// The exe's dispatcher (A-1 dump, switch 0x49cd06, 451 cases, table 0x4a7b50) gives every id its
// own handler except 0x00f, 0x02e, 0x02f, 0x0e4 and 0x153 (the default, 0x49ce34). The S-aligned
// builtins forward through kMajikoiAIdMap to ScriptVm::call_builtin_majikoi_s without duplicating
// code; A-only ones are cased below. Ids neither mapped nor cased record in unhandled_.
#include "script_vm.h"
#include "vm/script_vm_shared.h"
#include "opcodes.h"

#include <algorithm>

namespace nexas {
namespace {

struct MajikoiAIdMap {
    uint32_t a_id;
    uint32_t s_id;
};

// DATA-proven {A id, Majikoi S id} map (147 entries; parsed by cmake/vm_cases.cmake).
static const MajikoiAIdMap kMajikoiAIdMap[] = {
    // +0 block (0x000..0x009)
    {0x000, 0x000}, // LoadSystemTable(file) -> int
    {0x001, 0x001}, // ResetScene()
    {0x002, 0x002}, // Quit(from_title)
    {0x003, 0x003}, // PlayMovie(file, vol, ?, ?)
    {0x004, 0x004}, // Random(max) -> int
    {0x005, 0x005}, // Wait(time, mode)
    {0x009, 0x009}, // GetLocalTime(y,m,d,h,min,s) -> sys_vars
    // +4 block (0x010..0x027 -> S 0x00c..0x023)
    {0x010, 0x00c}, // EnableMenus() (EXE A-1 0x4b9b30: メニュー表示 = 1, as S 0x58d960)
    {0x011, 0x00d}, // DisableMenus() (EXE A-1 0x4b9b50: メニュー表示 = 0, then hides the bar; S 0x58d940)
    {0x012, 0x00e}, // EnableSave() (EXE A-1 0x4b9bd0: セーブ無効 = 0, as S 0x58d920)
    {0x013, 0x00f}, // DisableSave(reason)
    {0x015, 0x011}, // DisableReturnToTitle(reason)
    {0x017, 0x013}, // OpenLoadMenu()
    {0x018, 0x014}, // OpenConfig()
    {0x019, 0x015}, // OpenExtraMode(mode_bit, mask)
    {0x01c, 0x018}, // AutoSave(immediate)
    {0x01d, 0x019}, // LoadLatestSave(only_if_flag) (EXE A-1 0x4c2f70, same body as S 0x50c670)
    {0x01f, 0x01b}, // SaveCaption(text)
    {0x021, 0x01d}, // PushPrevChoiceSave(immediate, caption)
    {0x022, 0x01e}, // GetConfigFlag(idx) -> int
    {0x023, 0x01f}, // LoadScriptTable(slot, file)
    {0x026, 0x022}, // OpenUrl(url, ?, ?)
    {0x027, 0x023}, // FileExists(name) -> 0/1
    // +6 block (0x03b..0x048 -> S 0x035..0x042)
    {0x03b, 0x035}, // ResetMouseCursor() (EXE A-1 0x4bb2b0: cursor object vt+0x10, as S 0x50c980)
    {0x03d, 0x037}, // EnableInput()
    {0x03e, 0x038}, // DisableInput(skip_bank, allow_lclick)
    {0x043, 0x03d}, // JumpFile(file, func, args...)
    {0x044, 0x03e}, // JumpEvent(event_row, args...)
    {0x045, 0x03f}, // JumpLocal(func, args...)
    {0x046, 0x040}, // CallFile(file, func, args...)
    {0x047, 0x041}, // CallLocal(func, args...)
    {0x048, 0x042}, // ReturnCall()
    // +8 block (0x052..0x072 -> S 0x04a..0x06a)
    {0x052, 0x04a}, // SetSysVar(idx, val)
    {0x053, 0x04b}, // GetSysVar(idx) -> int
    {0x054, 0x04c}, // SetGlobalFlag(idx, val, save)
    {0x055, 0x04d}, // GetGlobalFlag(idx) -> int
    {0x056, 0x04e}, // SetCgSeen(idx, val, save)
    {0x058, 0x050}, // SetBgmSeen(idx, val, save)
    {0x05a, 0x052}, // SetReplaySeen(idx, val, save)
    {0x05b, 0x053}, // GetReplaySeen(idx) -> int
    {0x05c, 0x054}, // SetEventSeen(idx, val, save)
    {0x05d, 0x055}, // GetEventSeen(idx) -> int
    {0x05e, 0x056}, // AddChoice(slot, text, flags)
    {0x05f, 0x057}, // RunChoice(default, cancel, autosave, time_limit) -> slot
    {0x060, 0x058}, // WaitButton(cb_file, cb_func, default, cancel, autosave, time_limit) -> layer/-1
    {0x062, 0x05a}, // MessageWindow(style)
    {0x063, 0x05b}, // ClearMessage()
    {0x065, 0x05d}, // Message(char, face, name, text)
    {0x066, 0x05e}, // AppendMessage(text)
    {0x06a, 0x062}, // MessageBox(msg, is_win32_modal)
    {0x06c, 0x064}, // EnableReadCheck()
    {0x06d, 0x065}, // DisableReadCheck()
    {0x070, 0x068}, // StopAuto()
    {0x071, 0x069}, // StopSkip()
    {0x072, 0x06a}, // EndSkipToChoice(title)
    // +9 block (0x076 -> S 0x06d)
    {0x076, 0x06d}, // Background(visual_row, filter, p1, p2, p3)
    // +11 (+0x0b) block (0x084..0x107 -> S 0x079..0x0fc)
    {0x084, 0x079}, // CFade Black Open (time, noWait)
    {0x085, 0x07a}, // CFade Black Close (time, noWait)
    {0x088, 0x07d}, // CFade White Open (time, noWait)
    {0x089, 0x07e}, // CFade White Close (time, noWait)
    {0x08a, 0x07f}, // CCrossFade(time, noWait)
    {0x092, 0x087}, // CFade Zoom Black Open (time, rot, sx, sy, cx, cy, noWait)
    {0x093, 0x088}, // CFade Zoom Black Close (time, rot, sx, sy, cx, cy, noWait)
    {0x094, 0x089}, // CFade Zoom White Open (time, rot, sx, sy, cx, cy, noWait)
    {0x095, 0x08a}, // CFade Zoom White Close (time, rot, sx, sy, cx, cy, noWait)
    {0x096, 0x08b}, // CFade Zoom White Open 2 (time, rot, sx, sy, cx, cy, noWait)
    {0x097, 0x08c}, // CFade Zoom White Close 2 (time, rot, sx, sy, cx, cy, noWait)
    {0x098, 0x08d}, // CCrossFade Zoom (time, from_rot/sx/sy/cx/cy, to_rot/sx/sy/cx/cy, noWait)
    {0x099, 0x08e}, // CMosaicFade Black Open (time, noWait)
    {0x09a, 0x08f}, // CMosaicFade Black Close (time, noWait)
    {0x09b, 0x090}, // CMosaicFade White Open (time, noWait)
    {0x09c, 0x091}, // CMosaicFade White Close (time, noWait)
    {0x09d, 0x092}, // CMosaicFade White Open 2 (time, noWait)
    {0x09e, 0x093}, // CMosaicFade White Close 2 (time, noWait)
    {0x0a0, 0x095}, // CScrollFade Black Open (time, dir, noWait)
    {0x0a1, 0x096}, // CScrollFade Black Close (time, dir, noWait)
    {0x0a2, 0x097}, // CScrollFade White Open (time, dir, noWait)
    {0x0a3, 0x098}, // CScrollFade White Close (time, dir, noWait)
    {0x0a4, 0x099}, // CScrollFade White Open 2 (time, dir, noWait)
    {0x0a5, 0x09a}, // CScrollFade White Close 2 (time, dir, noWait)
    {0x0a6, 0x09b}, // CScrollCrossFade(time, newDir, oldDir, noWait)
    {0x0aa, 0x09f}, // CCurtainFade Black Open (time, noWait)
    {0x0ab, 0x0a0}, // CCurtainFade Black Close (time, noWait)
    {0x0b0, 0x0a5}, // CRuleCrossFade(time, rule, noWait)
    {0x0b5, 0x0aa}, // CWaveFade Black Open (time, amp, freq, noWait)
    {0x0b6, 0x0ab}, // CWaveFade Black Close (time, amp, freq, noWait)
    {0x0b7, 0x0ac}, // CWaveFade White Open (time, amp, freq, noWait)
    {0x0b8, 0x0ad}, // CWaveFade White Close (time, amp, freq, noWait)
    {0x0ba, 0x0af}, // ResetSceneTransition(time, noWait)
    {0x0bc, 0x0b1}, // ScreenDarken(time, val%, wait)
    {0x0bd, 0x0b2}, // ScreenWhite(time, val%, wait)
    {0x0be, 0x0b3}, // ScreenMultiply(time, r, g, b, wait)
    {0x0bf, 0x0b4}, // ScreenAdd(time, r, g, b, wait)
    {0x0c0, 0x0b5}, // ScreenShake(time, flags, amp, period, wait)
    // EXE A-1 0x4b0a90..0x4b0d60, 0x4b1120, 0x4b11c0, 0x4b12e0: one screen-effect constructor each in
    // S's order, the same arities, wait 0x80 (trail 0xf with one shared constructor, mosaic 0x11).
    {0x0c1, 0x0b6}, // ScreenHorizRaster(time, amp, wavelength, period, wait)
    {0x0c2, 0x0b7}, // ScreenVertRaster(time, amp, wavelength, period, wait)
    {0x0c3, 0x0b8}, // ScreenHorizWave(time, amp, wavelength, period, wait)
    {0x0c4, 0x0b9}, // ScreenVertWave(time, amp, wavelength, period, wait)
    {0x0c5, 0x0ba}, // ScreenHorizNoise(time, val, rate, wait)
    {0x0c6, 0x0bb}, // ScreenVertNoise(time, val, rate, wait)
    {0x0ca, 0x0bf}, // ScreenZoom(time, sx%, sy%, cx, cy, wait)
    {0x0cd, 0x0c2}, // ScreenTrail(time, level, wait)
    {0x0ce, 0x0c3}, // ScreenTrailScroll(time, level, speed, angle, wait)
    {0x0cf, 0x0c4}, // ScreenTrailZoom(time, level, zoom, wait)
    {0x0d0, 0x0c5}, // ScreenScroll(time, dx, dy, wait)
    {0x0d1, 0x0c6}, // ScreenMosaic(time, level, wait)
    {0x0ed, 0x0e2}, // ShowStand(slot, row, slide, time, noWait, filter, p1, p2, p3)
    {0x0ef, 0x0e4}, // HideStand(slot/-1, slide, time, noWait)
    {0x0f0, 0x0e5}, // MoveStand(from, to, time, noWait)
    {0x0f1, 0x0e6}, // ShowStandChange(slot, row, time, noWait, filter, p1)
    {0x0f3, 0x0e8}, // EraseStand(slot/-1, afterQueue)
    {0x0f4, 0x0e9}, // OffsetStand(slot, time, x, y, queued, wait)
    {0x0f6, 0x0eb}, // ScaleStand(slot, time, sx%, sy%, queued, wait)
    {0x0f8, 0x0ed}, // RotateStand(slot, time, angle, queued, wait)
    {0x0fb, 0x0f0}, // TurnStand(slot, time, yaw, pitch, queued, wait)
    {0x0fe, 0x0f3}, // ShakeStand(slot, time, flags, amp, period, queued, wait)
    {0x106, 0x0fb}, // StandAfterimage(slot, time, interval, prio, life, blend, alpha, sx, sy, queued, wait)
    {0x107, 0x0fc}, // FadeStand(slot, time, blend, alpha%, queued, wait)
    // +12 (+0x0c) block (0x10a..0x174 -> S 0x0fe..0x168)
    {0x10a, 0x0fe}, // WaitStand(slot/-1, finishNow)
    {0x121, 0x115}, // GetStandX(slot) -> int
    {0x122, 0x116}, // GetStandY(slot) -> int
    {0x128, 0x11c}, // ShowImage(layer, file, x, y, flags, filter, p1, p2, p3)
    {0x129, 0x11d}, // ShowSpm(layer, file, anim, x, y, flags)
    {0x131, 0x125}, // ShowVisualLayer(layer, visual_row, x, y, flags, filter, p1, p2, p3)
    {0x133, 0x127}, // ShowNmvLayer(layer, file, x, y, flags)
    {0x134, 0x128}, // RemoveImage(layer/-1, afterQueue)
    {0x135, 0x129}, // MoveLayer(layer, time, x, y, queued, wait)
    {0x139, 0x12d}, // ScaleLayer(layer, time, sx%, sy%, queued, wait)
    {0x13b, 0x12f}, // RotateLayer(layer, time, angle, queued, wait)
    {0x13e, 0x132}, // TurnLayer(layer, time, yaw, pitch, queued, wait)
    {0x141, 0x135}, // ShakeLayer(layer, time, flags, amp, period, queued, wait)
    {0x142, 0x136}, // LayerWave(layer, time, amp, wavelength, period, queued, wait)
    {0x144, 0x138}, // LayerWave2 (EXE A-1 0x4bf460: ラスタータイプ = 0, 波振幅/波長/周期, wait 0x80000 type 0xc; S 0x589600)
    {0x14a, 0x13e}, // FadeLayer(layer, time, blend, alpha%, queued, wait)
    {0x14b, 0x13f}, // PulseLayer(layer, time, start%, end%, queued)
    {0x152, 0x146}, // SetLayerButton(layer, text, is_button, enabled, pixel_hit)
    {0x155, 0x149}, // WaitLayer(layer/-1, finishNow)
    {0x16d, 0x161}, // GetLayerX(layer) -> int
    {0x16e, 0x162}, // GetLayerY(layer) -> int
    {0x173, 0x167}, // GetLayerWidth(layer) -> int
    {0x174, 0x168}, // GetLayerHeight(layer) -> int
    // +14 (+0x0e) block (0x177..0x17b -> S 0x169..0x16d)
    {0x177, 0x169}, // LayerExists(layer) -> 0/1
    {0x17b, 0x16d}, // DeleteObjectGroup(group/-1)
    // +21 (+0x15) block (0x192..0x1ac -> S 0x17d..0x197)
    {0x192, 0x17d}, // PlayBgm(row, vol, pan, speed, ?)
    {0x193, 0x17e}, // PlayBgmEx(row, fade, vol, pan, speed, loopStart, loopEnd)
    {0x194, 0x17f}, // StopBgm(fade, wait)
    {0x195, 0x180}, // FadeBgmVolume(time, vol)
    {0x198, 0x183}, // FadeBgmPan(time, pan)
    {0x19c, 0x187}, // WaitBgm(pos, relative)
    {0x1a0, 0x18b}, // PlaySeChannelEx(ch, name, fade, vol, ?, pan, speed, once)
    {0x1a1, 0x18c}, // StopSe(ch/-1/-2, fade, wait)
    {0x1a2, 0x18d}, // FadeSeVolume(ch, time, vol)
    {0x1a3, 0x18e}, // FadeSePan(ch, time, pan)
    {0x1a5, 0x190}, // StopSeNow(ch/-1)
    {0x1ac, 0x197}, // StopLoopVoice()
    // +22 (+0x16) block (0x1ba..0x1c2 -> S 0x1a4..0x1ac)
    {0x1ba, 0x1a4}, // PlayVoiceFile(filename)
    {0x1bb, 0x1a5}, // StopVoice()
    {0x1bc, 0x1a6}, // WaitVoice()
    {0x1bf, 0x1a9}, // StrErase(str, pos, count) -> str
    {0x1c0, 0x1aa}, // StrSubstr(str, pos, count) -> str
    {0x1c1, 0x1ab}, // StrFind(hay, needle) -> char_idx/-1
    {0x1c2, 0x1ac}, // StrLen(str) -> char_count
};

} // namespace

bool ScriptVm::call_builtin_majikoi_a(const ScriptProgram& prog, uint32_t id, int argc, VmWait& wait) {
    // Track active BGM row for 0x19d GetCurrentBgm() (DATA: story BGM macro compares row != 0x19d()).
    if (id == 0x001 || id == 0x194) {
        current_bgm_row_ = -1;
    } else if (id == 0x192 || id == 0x193) {
        int clamped = std::min(argc, static_cast<int>(args_.size()));
        if (clamped > 0) current_bgm_row_ = args_[args_.size() - clamped].value;
    }

    for (const auto& entry : kMajikoiAIdMap) {
        if (entry.a_id == id)
            return call_builtin_majikoi_s(prog, entry.s_id, argc, wait);
    }

    argc = std::min(argc, static_cast<int>(args_.size()));
    std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);

    r_[0] = 0;
    switch (id) {
    case 0x19d: // DATA (6,912 calls across Script1..5.pac): GetCurrentBgm() -> active Bgm.dat row or -1
        r_[0] = current_bgm_row_;
        break;
    case 0x007: // EXE A-1 0x4c9f30: 演出速度変更無効 = 0 (end of the opening, System.bin #41)
        effect_speed_locked = false;
        break;
    case 0x008: // EXE A-1 0x4c9f50: 演出速度変更無効 = 1 (start of the opening, System.bin #40)
        effect_speed_locked = true;
        break;
    case 0x050: // EXE A-1 0x508190: 1-based place of the playing entry in the Event Mode play list
    case 0x051: // EXE A-1 0x4b1fc0: number of entries in that list ([0x67ca2c], toggled at 0x5091d0)
        // EventMode.bin #1 shows "イベントモード終了" when the two are equal. The player plays one
        // event at a time, so the list holds that one entry while in Event Mode and none otherwise.
        r_[0] = event_mode ? 1 : 0;
        break;
    case 0x075: // EXE A-1 0x4b9e40 -> 0x49cb80: returns [0x6765c8], which 0x47aac0 sets only while it
        // re-runs the script silently up to the クイックジャンプID. The player restores a snapshot
        // instead, so the opening (System.bin #40 returns early on it) is never in that state.
        r_[0] = 0;
        break;
    case 0x19a: // EXE A-1 0x4af3f0: forget BGM番号 and stop CBgm at once (vt+0x24 = 0x4f6640, no fade)
        scene_.pending_audio.push_back({AudioKind::Bgm, -1, false, "", 100, false, 0});
        current_bgm_row_ = -1;
        break;
    default:
        ++unhandled_[id];
        return false;
    }
    return false;
}

} // namespace nexas
