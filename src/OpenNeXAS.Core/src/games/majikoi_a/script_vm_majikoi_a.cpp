// Majikoi A (2016, Generation::MajikoiA) builtin dispatcher.
// The exe's dispatcher (A-1 dump, switch 0x49cd06, 451 cases, table 0x4a7b50) gives every id its
// own handler except 0x00f, 0x02e, 0x02f, 0x0e4 and 0x153 (the default, 0x49ce34). The S-aligned
// builtins forward through kMajikoiAIdMap to ScriptVm::call_builtin_majikoi_s without duplicating
// code; A-only ones are cased below. Ids neither mapped nor cased record in unhandled_.
#include "parfait_remake.h"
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
    {0x077, 0x06e}, // ClearBackground() (EXE A-1 0x4ca9a0; only A-1's single edition calls it)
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
    {0x11a, 0x10e}, // GetStandCharId(row) -> int (EXE A-1 0x4c4c40)
    {0x121, 0x115}, // GetStandX(slot) -> int
    {0x122, 0x116}, // GetStandY(slot) -> int
    {0x125, 0x119}, // StandExists(slot) -> 0/1 (EXE A-1 0x4c9030)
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

    if (scene_.plane != 0 && parfait_remake_draws(id)) { // another plane's: not shown
        args_.resize(args_.size() - std::min(argc, static_cast<int>(args_.size())));
        r_[0] = 0;
        return false;
    }
    if (id >= kParfaitRemakeBase) return call_builtin_parfait_remake(prog, id, argc, wait);
    for (const auto& entry : kMajikoiAIdMap) {
        if (entry.a_id == id)
            return call_builtin_majikoi_s(prog, entry.s_id, argc, wait);
    }

    argc = std::min(argc, static_cast<int>(args_.size()));
    std::vector<Arg> args(args_.end() - argc, args_.end());
    args_.resize(args_.size() - argc);

    const int n = static_cast<int>(args.size());
    auto I = [&](int i) { return i < n ? args[i].value : 0; };
    auto S = [&](int i) -> const std::string& {
        static const std::string empty;
        if (i >= n) return empty;
        return args[i].is_string ? resolve_str(prog, args[i].value) : empty;
    };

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
    // The single editions of A-4 and A-5 check a few of their engine's functions with these (program_code.h). The addresses
    // are A-5's main.bin's, which is the 2016 engine too.
    case 0x00b: { // 0x4c9610 -> 0x4ca230: CodeCrc(first, last, start, max size) -> CRC-32
        const ProgramCode* code = program_code ? program_code() : nullptr;
        r_[0] = code ? static_cast<int>(code->crc(I(0), I(1), I(2), I(3))) : 0;
        break;
    }
    case 0x00c: { // 0x4c9450: CodeSize(first, last) -> bytes from one function to the other
        const ProgramCode* code = program_code ? program_code() : nullptr;
        r_[0] = code ? static_cast<int>(code->address(I(1)) - code->address(I(0))) : 0;
        break;
    }
    case 0x00d: { // 0x4c9490: CodeByte(function, offset)
        const ProgramCode* code = program_code ? program_code() : nullptr;
        r_[0] = code ? code->byte(I(0), I(1)) : 0;
        break;
    }
    case 0x00e: { // 0x4c9660: CrcTable(n & 0xff), CRC-32's table (0x5ff098)
        uint32_t v = static_cast<uint32_t>(I(0)) & 0xffu;
        for (int bit = 0; bit < 8; ++bit) v = v & 1 ? 0xedb88320u ^ (v >> 1) : v >> 1;
        r_[0] = static_cast<int>(v);
        break;
    }
    case 0x029: // EXE A-1 0x4b7f80 (2013 main.bin 0x582aa0): FileCrc(file, kind) -> CRC-32, 0 when missing
        r_[0] = file_crc ? static_cast<int>(file_crc(S(0), I(1))) : 0;
        break;
    case 0x02a: // EXE A-1 0x4b8230 (2013 main.bin 0x582980): ProgramFile(n) -> str
        r_[0] = alloc_str(program_file ? program_file(I(0)) : std::string());
        break;
    case 0x050: // EXE A-1 0x508190: 1-based place of the playing entry in the Event Mode play list (or list size when unlisted)
        r_[0] = event_playlist_index ? event_playlist_index() : (event_mode ? 1 : 0);
        break;
    case 0x051: // EXE A-1 0x4b1fc0: number of entries in the Event Mode play list ([0x67ca2c], toggled at 0x5091d0)
        r_[0] = event_playlist_count ? event_playlist_count() : (event_mode ? 1 : 0);
        break;
    case 0x075: // EXE A-1 0x4b9e40 -> 0x49cb80: returns [0x6765c8], which 0x47aac0 sets only while it
        // re-runs the script silently up to the クイックジャンプID. The player restores a snapshot
        // instead, so the opening (System.bin #40 returns early on it) is never in that state.
        r_[0] = 0;
        break;
    case 0x13c: { // EXE A-1 0x4be870 -> 0x4ebce0 / 0x4ecba0 (update 0x4f33d0): SpinLayerRate(layer, time, speed, queued, wait)
        // 回転速度 = (speed << 16) / 36000 (1/65536 turn per 60 Hz frame); wait 0x80000 type 6.
        int ms = time_ms(I(1));
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            int rate = (I(2) << 16) / 36000;
            int easing = fade_easing(I(1));
            it->second.spin_rate = rate;
            it->second.spin_ms = ms;
            it->second.spin_easing = easing;
            QueuedSpriteAction q;
            q.is_stand = false;
            q.target = I(0);
            q.kind = QueuedSpriteAction::Kind::Spin;
            q.now = I(3) == 0;
            q.ms = ms;
            q.easing = easing;
            q.a = rate;
            scene_.queued_actions.push_back(q);
        }
        if (start_effect(Busy::Layer, I(0), 6, ms, I(4) != 0, wait)) return true;
        break;
    }
    case 0x145: { // EXE A-1 0x4bf5d0 -> 0x4e8b80 / 0x4ecf30 (draw 0x4eaee0 / 0x596670 / 0x5a80b0): LayerVertRaster
        // Identical to 0x144 (0x4bf460) except ラスタータイプ (+0x1768) = 1 (vertical column strips); wait 0x80000 type 0xc.
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            SpriteWave& w = it->second.wave;
            w.raster_type = 1;
            w.b_amp = I(2); w.b_freq = I(3); w.b_speed = I(4);
            w.b_ms = time_ms(I(1)); w.b_easing = fade_easing(I(1)); ++w.b_serial;
        }
        if (start_effect(Busy::Layer, I(0), 0xc, time_ms(I(1)), I(6) != 0, wait)) return true;
        break;
    }
    case 0x149: { // EXE A-1 0x4bfb60 -> 0x4e9130 / 0x4ed160 (update 0x4f33d0): LayerAfterimage(layer, time, interval, prio, life, mode, p%, sx%, sy%, queued, wait)
        int ms = time_ms(I(1));
        if (auto it = scene_.images.find(I(0)); it != scene_.images.end()) {
            Afterimage a;
            a.interval = sprite_frames(I(2));
            a.order = I(3);
            a.life = sprite_frames(I(4));
            a.life_easing = fade_easing(I(4));
            a.blit = fade_blit(I(5));
            a.p = (I(6) << 8) / 100;
            a.q = (I(7) << 8) / 100;
            a.r = (I(8) << 8) / 100;
            a.ms = ms;
            a.easing = fade_easing(I(1));
            a.serial = it->second.after.serial + 1;
            it->second.after = a;
            QueuedSpriteAction q;
            q.is_stand = false;
            q.target = I(0);
            q.kind = QueuedSpriteAction::Kind::Afterimage;
            q.now = I(9) == 0;
            q.ms = ms;
            q.easing = a.easing;
            q.after = a;
            scene_.queued_actions.push_back(q);
        }
        if (start_effect(Busy::Layer, I(0), 0xf, ms, I(10) != 0, wait)) return true;
        break;
    }
    // --- CScriptObjectGroup particle emitters (EXE A-1 0x4c1ca0..0x4c2db0, vtable 0x6062ac, update 0x4fdf20) ---
    case 0x17a: { // EXE A-1 0x4c1ca0 -> 0x4fdca0: CreateParticleGroup(id, file, anim_min, anim_max, flags)
        SceneState::ParticleSet p;
        p.exe_units = true;
        p.file = S(1);
        p.anim_min = I(2);
        p.anim_max = I(3);
        p.flags = I(4);
        p.serial = ++scene_.particle_serial;
        scene_.particle_sets[I(0)] = std::move(p);
        break;
    }
    case 0x17c: // EXE A-1 0x4c2090 -> 0x4fdc30: SetParticleInterval(id, min_time, max_time)
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end()) {
            it->second.interval_min = sprite_frames(I(1));
            it->second.interval_max = sprite_frames(I(2));
            ++it->second.interval_serial;
        }
        break;
    case 0x17d: // EXE A-1 0x4c2210 -> 0x4fd900: SetParticleClipRect(id, left, top, right, bottom)
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end())
            for (int k = 0; k < 4; ++k) it->second.alive[k] = I(1 + k) * 256;
        break;
    case 0x17e: // EXE A-1 0x4c2320 -> 0x4fd930: SetParticleSpawnRect(id, x0, y0, x1, y1)
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end())
            for (int k = 0; k < 4; ++k) it->second.spawn[k] = I(1 + k);
        break;
    case 0x17f: // EXE A-1 0x4c25a0 -> 0x4fd990: SetParticleDrift(id, vx0%, vx1%, vy0%, vy1%) (0 script calls)
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end()) {
            for (int k = 0; k < 4; ++k) it->second.vel_to[k] = (I(1 + k) << 8) / 100;
            it->second.vel_frames = 0;
            ++it->second.vel_serial;
        }
        break;
    case 0x180: // EXE A-1 0x4c2710 -> 0x4fd990: SetParticleVelocity(id, speed_min%, speed_max%, angle_min, angle_max)
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end()) {
            it->second.vel_to[0] = (I(1) << 8) / 100;
            it->second.vel_to[1] = (I(2) << 8) / 100;
            it->second.vel_to[2] = (I(3) * 0x10000) / 360;
            it->second.vel_to[3] = (I(4) * 0x10000) / 360;
            it->second.vel_frames = 0;
            ++it->second.vel_serial;
        }
        break;
    case 0x181: // EXE A-1 0x4c2430 -> 0x4fd9c0: SetParticleScale(id, sx0%, sx1%, sy0%, sy1%) (sy < 0 copies sx)
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end())
            for (int k = 0; k < 4; ++k) it->second.scale[k] = (I(1 + k) << 8) / 100;
        break;
    case 0x182: // EXE A-1 0x4c2880 -> 0x4fd9f0: SetParticleRotation(id, rot_min, rot_max)
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end()) {
            it->second.rot_min = (I(1) * 0x10000) / 360;
            it->second.rot_max = (I(2) * 0x10000) / 360;
        }
        break;
    case 0x183: // EXE A-1 0x4c2960 -> 0x4fda10: SetParticleSpin(id, spin_min, spin_max)
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end()) {
            it->second.spin_to[0] = (I(1) << 16) / 36000;
            it->second.spin_to[1] = (I(2) << 16) / 36000;
            it->second.spin_frames = 0;
            ++it->second.spin_serial;
        }
        break;
    case 0x184: // EXE A-1 0x4c2a70 -> 0x4fda30: SetParticleShake(id, flags, amp, period) (0 script calls)
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end()) {
            it->second.shake_flags = I(1);
            it->second.shake_amp = I(2);
            it->second.shake_period = std::max(1, I(3));
        }
        break;
    case 0x185: { // EXE A-1 0x4c2b80 -> 0x4fdaa0: FadeParticleGroup(id, time, mode, alpha%, wait)
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end()) {
            it->second.blit = fade_blit(I(2));
            it->second.value = (I(3) << 8) / 100;
            it->second.fade_frames = sprite_frames(I(1));
            ++it->second.fade_serial;
            int ms = time_ms(I(1));
            if (I(4) != 0 && ms > 0) { wait = {WaitKind::Time, ms}; return true; }
        }
        break;
    }
    case 0x186: // EXE A-1 0x4c2ce0: SetParticleRotLink(id, link) (0 script calls)
        if (auto it = scene_.particle_sets.find(I(0)); it != scene_.particle_sets.end())
            it->second.rot_link = (I(1) & 0xff) != 0;
        break;
    case 0x187: // EXE A-1 0x4c2db0: ParticleGroupExists(id) -> 0/1 (0 script calls)
        r_[0] = scene_.particle_sets.count(I(0)) ? 1 : 0;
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
