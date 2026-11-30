#pragma once

#include <cstdint>

namespace nexas {

// NeXAS VM opcodes, from the dispatch switch in まじこい.exe (0x51FA10).
// R0 is the accumulator, R1 the second operand; "vars" are the script file's variables.
namespace op {
constexpr uint32_t LoadImm = 0;       // R0 = operand
constexpr uint32_t Jump = 1;          // goto label (op 3) operand
constexpr uint32_t JumpIfZero = 2;    // if R0 == 0 goto label operand
constexpr uint32_t Label = 3;
constexpr uint32_t Push = 4;          // push R[operand]
constexpr uint32_t PushArg = 5;       // push builtin argument (R0; operand 0 int, 1 string index)
constexpr uint32_t Pop = 6;           // R[operand] = pop
constexpr uint32_t Call = 7;          // builtin (operand & 0xffff), argc = operand >> 16; R0 = result
constexpr uint32_t LoadVar = 8;       // R[operand] = vars[R[operand]]
constexpr uint32_t Add = 9;           // R0 = R1 + R0
constexpr uint32_t Sub = 10;          // R0 = R1 - R0
constexpr uint32_t Mul = 11;
constexpr uint32_t Div = 12;
constexpr uint32_t Mod = 13;
constexpr uint32_t StoreVar = 14;     // vars[operand] = R0
constexpr uint32_t LogicOr = 15;
constexpr uint32_t LogicAnd = 16;
constexpr uint32_t BitOr = 17;
constexpr uint32_t BitAnd = 18;
constexpr uint32_t BitXor = 19;
constexpr uint32_t BitNot = 20;       // R0 = ~R0
constexpr uint32_t CmpLe = 21;        // R0 = R0 <= R1
constexpr uint32_t CmpGe = 22;
constexpr uint32_t CmpLt = 23;
constexpr uint32_t CmpGt = 24;
constexpr uint32_t CmpEq = 25;
constexpr uint32_t CmpNe = 26;
constexpr uint32_t FuncStart = 27;    // function number = operand
constexpr uint32_t Return = 28;       // end of function
constexpr uint32_t Line = 29;         // statement marker (read-text tracking)
constexpr uint32_t GlobalLabel = 30;
constexpr uint32_t JumpGlobal = 31;   // goto op 30 with operand (searched from the start)
constexpr uint32_t FwdLabel = 32;
constexpr uint32_t JumpFwdIfZero = 33; // if R0 == 0 goto next op 32 with operand
constexpr uint32_t IncVar = 34;
constexpr uint32_t DecVar = 35;
constexpr uint32_t Label36 = 36;
constexpr uint32_t Jump36 = 37;       // goto op 36 (searched from the start)
constexpr uint32_t Label38 = 38;
constexpr uint32_t JumpFwd38IfZero = 39;
constexpr uint32_t Label41 = 41;
constexpr uint32_t Jump41 = 42;       // goto op 41 (searched from the start)
constexpr uint32_t LogicNot = 43;     // R0 = R0 == 0
constexpr uint32_t SourceLine = 44;
constexpr uint32_t Shr = 45;          // R0 = R1 >> R0
constexpr uint32_t Shl = 46;          // R0 = R1 << R0
constexpr uint32_t AddVar = 47;       // vars[operand] += R0 (47..56: compound assignment)
constexpr uint32_t SubVar = 48;
constexpr uint32_t MulVar = 49;
constexpr uint32_t DivVar = 50;
constexpr uint32_t ModVar = 51;
constexpr uint32_t OrVar = 52;
constexpr uint32_t AndVar = 53;
constexpr uint32_t XorVar = 54;
constexpr uint32_t ShrVar = 55;
constexpr uint32_t ShlVar = 56;
constexpr uint32_t Label57 = 57;
constexpr uint32_t JumpFwd57 = 58;
constexpr uint32_t JumpFwd38 = 59;
} // namespace op

// Builtin ids (op 7) identified in マジこい！ scripts; exe dispatcher 0x43d620 (table 0x440cf0).
// Time arguments are in 1/100 s (1 = one frame); "noWait" 0 means the script waits.
namespace builtin {
constexpr uint32_t OpenLoadMenu = 0x003;   // engine's own load screen
constexpr uint32_t OpenConfig = 0x004;     // engine's own settings screen
constexpr uint32_t OpenCgMode = 0x005;     // CG gallery (CGMode.dat)
constexpr uint32_t OpenMusicMode = 0x006;  // music room (MusicMode.dat / Bgm.dat)
constexpr uint32_t OpenReplayMode = 0x007; // 回想 list (ReplayMode.dat / Scene.dat)
constexpr uint32_t OpenEventMode = 0x008;  // event list (EventMode.dat / Event.dat)
constexpr uint32_t Quit = 0x00a;           // (0 = immediately, 1 = from the title) — exe 0x43d7e8
constexpr uint32_t Wait = 0x00f;           // (time, 0) — exe 0x44f570
constexpr uint32_t GetDate = 0x02e;        // (6 sys var indices) ← year, month, day, hour, minute, second
constexpr uint32_t ShowImage = 0x044;      // (layer, file, x, y, ?, effect, v1, v2, v3)
constexpr uint32_t ShowSpm = 0x045;        // (layer, spm file, frame, x, y, ?)
constexpr uint32_t RemoveImage = 0x04e;    // (layer | -1, 0)
constexpr uint32_t MoveLayer = 0x04f;      // (layer, time, x, y, 0, 0)
constexpr uint32_t ScaleLayer = 0x053;     // (layer, time, sx%, sy%, ?, ?)
constexpr uint32_t FadeLayer = 0x064;      // (layer, time, 3, alpha 0..100, 0, 0)
constexpr uint32_t RegisterButton = 0x06c; // (layer, ?, enabled?, 0, 1) layer becomes clickable for 0x0ab
constexpr uint32_t RemoveImage2 = 0x06f;   // (layer, 0)
constexpr uint32_t SetSpmFrame = 0x084;    // (layer, frame, -1)
constexpr uint32_t LayerExists = 0x08e;    // (layer) → 1 if the image layer exists
constexpr uint32_t AddChoice = 0x0a8;      // (value, text, 0)
constexpr uint32_t RunChoice = 0x0a9;      // (...) → chosen value
constexpr uint32_t WaitButton = 0x0ab;     // (...) → layer id of the clicked button, negative on cancel
constexpr uint32_t Background = 0x0ae;     // (Visual.dat row, effect, v1, v2, v3)
// Screen transitions (time, noWait): 0x0ba/0x0c0 open to the new picture, 0x0bb closes to black;
// 0x0d6/0x0d7 and 0x0e0-0x0e5 (time, rule, noWait) use Rule%02d.fil.
constexpr uint32_t Transition0ba = 0x0ba;
constexpr uint32_t Transition0bb = 0x0bb;
constexpr uint32_t Transition0c0 = 0x0c0;
constexpr uint32_t WipeIn = 0x0d6;
constexpr uint32_t WipeOut = 0x0d7;
constexpr uint32_t TransitionE0 = 0x0e0;
constexpr uint32_t TransitionE5 = 0x0e5;
constexpr uint32_t ScreenShake = 0x0f5;    // (time, ampX, ampY, period, wait) — exe 0x443f70
constexpr uint32_t ShowStand = 0x120;      // (slot, row, ?, time, noWait, effect, v1, v2, v3) — exe 0x44b1e0
constexpr uint32_t ShowStandEx = 0x121;    // (slot, row, x, y, opacity%, ?, time, noWait, effect, v1, v2, v3)
constexpr uint32_t HideStand = 0x122;      // (slot | -1, ?, time, noWait) — exe 0x44b610
constexpr uint32_t MoveStand = 0x123;      // (fromSlot, toSlot, ...)
// (slot, easing<<16 | time, dx, dy, wait, ?) — exe 0x44bfe0: offset from StandPos,
// easing 0x10000 accelerate / 0x20000 decelerate, time 0 = instant.
constexpr uint32_t OffsetStand = 0x127;
constexpr uint32_t RotateStand = 0x12b;    // (slot, time, angle°, flag, flag) — exe 0x44c480
constexpr uint32_t SpinStand = 0x12e;      // (slot, time, +angle°, …) relative rotation
constexpr uint32_t ShakeStand = 0x131;     // (slot, time (0 = endless), ampX, ampY, period, flag, flag) — exe 0x44cc30
constexpr uint32_t WaitStand = 0x13c;      // (slot | -1, 0) — wait for that stand's fade/motion
constexpr uint32_t MessageWindow = 0x157;  // (visible, 0)
constexpr uint32_t ClearMessage = 0x158;   // (0)
constexpr uint32_t Message = 0x159;        // (char, Stand.dat row for face | -1, name, text)
constexpr uint32_t AppendMessage = 0x15a;  // (text) — more text in the same window (exe 0x445900)
constexpr uint32_t SetSysVar = 0x15e;      // (index, value) — play-through state shared by all files
constexpr uint32_t GetSysVar = 0x15f;      // (index) → value
constexpr uint32_t SetFlag = 0x160;        // (index, ?, value) — global flags (unlocks), kept across saves
constexpr uint32_t GetFlag = 0x161;        // (index) → value
constexpr uint32_t JumpFile = 0x16a;       // (file, function, ...)
constexpr uint32_t CallLocal = 0x16c;      // (function, params...)
constexpr uint32_t CallFile = 0x16d;       // (file, function, params...) — Effect.bin
constexpr uint32_t CallLocal2 = 0x16e;     // like 0x16c
constexpr uint32_t PlaySe = 0x174;         // (name, volume, ?, 100, loop)
constexpr uint32_t PlaySeChannel = 0x175;  // (channel, name, volume, ?, 100, loop)
constexpr uint32_t StopSe = 0x177;         // (channel, fade, 0)
constexpr uint32_t PlayBgmNow = 0x17e;     // (Bgm.dat row, volume, 0, 100, 0) — no fade
constexpr uint32_t PlayBgm = 0x180;        // (Bgm.dat row, fade, volume, ...)
constexpr uint32_t StopBgm = 0x182;        // (fade, 0)
} // namespace builtin

} // namespace nexas
