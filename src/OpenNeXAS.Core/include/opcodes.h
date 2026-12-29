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
// Majikoi S (2012) opcodes (DATA: 264 scripts in Update3.pac / Script.pac):
constexpr uint32_t IntToStr = 61;          // R[op & 3] = decimal string of R[op & 3] (DATA: 2,202 uses, op 0/1)
constexpr uint32_t ReturnValue = 62;       // return from user-defined function keeping R0 (DATA: 80 uses in 0x8000 user funcs)
constexpr uint32_t JumpAbs = 63;           // pc = operand + 1 (DATA: 844,442 uses)
constexpr uint32_t JumpAbsIfZero = 64;     // if R0 == 0: pc = operand + 1 (DATA: 424,605 uses)
constexpr uint32_t JumpAbsIfNonZero = 65;  // if R0 != 0: pc = operand + 1 (DATA: 372,673 uses)
constexpr uint32_t StrToInt = 66;          // R[op & 3] = atoi(string in R[op & 3]) (DATA: 58,534 uses, op 0)
// Majikoi A (2015 build, VM switch EXE A-1 0x591270) inserts two unsigned right shifts that no other
// generation has. They get ids past every file opcode; ScriptProgram::load maps A's 47 and 58 to them.
constexpr uint32_t ShrUnsigned = 0x100;    // R0 = (uint32)R1 >> R0 (EXE A-1 case 0x2f)
constexpr uint32_t ShrUnsignedVar = 0x101; // var = (uint32)var >> R (EXE A-1 case 0x3a)
constexpr uint32_t NoOp = 0x102;           // A's 59..62 reach the switch default (EXE A-1 0x591ffc)
} // namespace op

// Builtin ids (op 7) identified in マジこい！ scripts; exe dispatcher 0x43d620 (table 0x440cf0).
// Time arguments are in 1/100 s (1 = one frame). Waits follow the exe: it sets 0x57eeec to the
// kind of thing the script waits for (screen 0x80, zoom 0x100, stand 0x200, layer 0x200000) and
// an effect type, which the Wait* builtins name (ScriptVm::busy_).
// One list, X(name, id): the constants and builtin::name() (nexas_tools opcheck) both come from it.
#define NEXAS_BUILTINS(X) \
    X(LoadSystemTable, 0x000)        /* (file) — exe 0x44e700: when it is not the System.dat in use (lstrcmpiA), reloads the settings from it (0x401fe0); マジこい！ names System.dat */ \
    X(ResetScene, 0x001)             /* () — exe 0x44eb70 → 0x438430: clears the play state (0x57f148, 0xb34bc bytes: layers, stands, system variables, skip flags) to its defaults */ \
    X(OpenLoadMenu, 0x003)           /* engine's own load screen */                                                                                                \
    X(OpenConfig, 0x004)             /* engine's own settings screen */                                                                                            \
    X(OpenCgMode, 0x005)             /* CG gallery (CGMode.dat) */                                                                                                 \
    X(OpenMusicMode, 0x006)          /* music room (MusicMode.dat / Bgm.dat) */                                                                                    \
    X(OpenReplayMode, 0x007)         /* 回想 list (ReplayMode.dat / Scene.dat) */                                                                                    \
    X(OpenEventMode, 0x008)          /* event list (EventMode.dat / Event.dat) */                                                                                  \
    X(Quit, 0x00a)                   /* (0 = immediately, 1 = from the title) — exe 0x43d7e8 */                                                                    \
    X(Random, 0x00c)                 /* (n) — exe 0x43d810: MSVC rand() % n (seed 0x57a7e0) into R0 */                                                             \
    X(PlayMovie, 0x00e)              /* (file.mpg, volume, start position) — exe 0x44f440 → CMovie 0x41f590, the script waits (0x8000); Movie folder; always from 0 */ \
    X(Wait, 0x00f)                   /* (time, 0) — exe 0x44f570 */                                                                                                \
    X(ShowCursor, 0x011)             /* () — exe: cursor object 0x640920, method +0xc sets its visible flag (+0x100) */                                            \
    X(HideCursor, 0x012)             /* () — method +0x10 clears it (endings) */                                                                                   \
    X(EnableMenus, 0x013)            /* () — 0x57eec9 = 1 (when the menu object exists): right-click menu, bars and shortcut keys */                               \
    X(DisableMenus, 0x014)           /* () — 0x57eec9 = 0 */                                                                                                       \
    X(SaveColour, 0x016)             /* (character) — exe 0x43d926: [0x6323d8] = the character whose FontColor the save list draws the slot's comment in (saved at 0x450cd3 as slot +0xd418; -1 = colour 7, reset by 0x438430); never called in マジこい！ */ \
    X(SetDate, 0x01a)                /* (month, day) — exe 0x43d9bb: the story's date (0x6323cc / 0x6323d0, in saves) and its weekday (0x4542e0, System.dat 63 / 64) */                \
    X(ShowDayWindow, 0x01b)          /* () — exe 0x43afd0: shows CDayWindow date HUD at System.dat cols 150/151 */                                                     \
    X(HideDayWindow, 0x01c)          /* () — exe 0x43b060: hides CDayWindow date HUD */                                                                                \
    X(PlaySystemVoice, 0x01e)        /* (line, character) — exe 0x4095d0: System.pac SystemVoice<character><line+1>.ogg (.wav), %02d each; not while skipping */   \
    X(SaveCaption, 0x021)            /* (text) — exe 0x43daa1: 0x630cb8, a slot's text when there is no message window and no choice menu (0x450dca) */                                \
    X(StopAuto, 0x023)               /* () — mode 0x632cec: auto (0x400) back to normal (1) */                                                                     \
    X(StopSkip, 0x025)               /* () — skip flag 0x57eedc cleared */                                                                                         \
    X(ClearSkipJump, 0x026)          /* () — 0x6311b9 = 0 */                                                                                                       \
    X(SetSkipJump, 0x027)            /* (function, flag) — exe 0x425d14: a skip key press jumps to that function of the file; always (-1, 1) in マジこい！, so never */ \
    X(AllowFastForward, 0x028)       /* () — 0x6311ba = 0 */                                                                                                       \
    X(NoFastForward, 0x029)          /* () — 0x6311ba = 1: skip and Ctrl do not fast-forward (exe 0x4272ef clears 0x57eee0) */                                     \
    X(AllTextReadOff, 0x02a)         /* () — 0x632454 = 0: skip-read uses the read flags again */                                                                  \
    X(AllTextReadOn, 0x02b)          /* () — 0x632454 = 1: every line counts as read (0x4542a0), for timed choices */                                              \
    X(SaveChoicePoint, 0x02c)        /* () — exe 0x4540f0: a 前の選択肢 point (not in replay / skip) */                                                                 \
    X(SaveChoicePointLater, 0x02d)   /* () — 0x6324ac = 1: one at the next wait (0x43a45c) */                                                                      \
    X(IsReplay, 0x034)               /* () → 1 while an event plays from the 回想/event lists (0x57ee4a) — skips the CharSelect jump */                              \
    X(GetDate, 0x02e)                /* (6 sys var indices) ← year, month, day, hour, minute, second */                                                            \
    X(ShowImage, 0x044)              /* (layer, file, x, y, sprite flags, effect, v1, v2, v3) — exe 0x445a50: the flags at +0x150 (0x06d changes them) */          \
    X(ShowSpm, 0x045)                /* (layer, spm file, animation, x, y, sprite flags) — exe 0x445c20 */                                                         \
    X(RemoveImage, 0x04e)            /* (layer | -1, 0) */                                                                                                         \
    /* Layer animations (layer, time, …, wait): the last argument set = the script waits (0x200000 + type). */                                                     \
    X(MoveLayer, 0x04f)              /* (layer, easing<<16 | time, x, y, queued, wait) — exe 0x447000, type 1 */                                                   \
    X(ScaleLayer, 0x053)             /* (layer, easing<<16 | time, sx%, sy%, queued, wait) — exe 0x447460, type 5 */                                               \
    X(ScaleLayer2, 0x054)            /* (layer, time, sx0%, sy0%, sx%, sy%, queued) — exe 0x447580, sprite 0x4770b0 (tweens +0x294/+0x2b0): from one to the other and back, for ever; always from 100% */ \
    X(RotateLayer, 0x055)            /* (layer, easing<<16 | time, angle°, queued, wait) — exe 0x4476e0, type 6 */                                                 \
    X(SpinLayer, 0x056)              /* (layer, time, speed in 1/100° a frame, queued, wait) — exe 0x4477f0, type 6 */                                             \
    X(RotateLayerCycle, 0x057)       /* (layer, time, from°, to°, queued) — exe 0x4478f0, sprite 0x4774a0: from one to the other and back every `time`, for ever; no wait */ \
    X(TurnLayer, 0x058)              /* (layer, easing<<16 | time, yaw°, pitch°, queued, wait) — exe 0x447a20, type 8: 3D turn (sprite 0x4775b0, as 0x12e) */      \
    X(ShakeLayer, 0x05b)             /* (layer, time (0 = endless), direction flags, amplitude, period, queued, wait) — exe 0x447de0, type 0xa (sprite 0x477b90, as 0x131) */ \
    X(LayerWave, 0x05c)              /* (layer, easing<<16 | time, amplitude px, frequency, speed, queued, wait) — exe 0x447f70 → sprite 0x477c50: the layer's rows sway sideways (SpriteWave A); type 0xb */                                            \
    X(FadeLayer, 0x064)              /* (layer, easing<<16 | time, mode 0-6, value %, queued, wait) — exe 0x448940, type 0x10: mode = blit flag 0, 0x10, 0x20, 0x80, 0x100, 0x200, 0x100000 (drawn as 3, 0x80) */                          \
    X(PulseLayer, 0x065)             /* (layer, time, from %, to %, queued) — exe 0x448a90 → sprite 0x478600, as 0x13b on a layer */                                                   \
    X(RegisterButton, 0x06c)         /* (layer, is button, clickable, pixel hit, save point) — exe 0x448e10: the layer takes the pointer in 0x0ab; not clickable: hovers, a click plays SystemSE 3; pixel hit: transparent pixels do not count */ \
    /* Waits for a layer animation (layer, finishNow): 0 = wait, else end it at once. */                                                                           \
    X(SetLayerFlags, 0x06d)          /* (layer, flags) — exe 0x43e52d: the flags 0x044 / 0x045 take (record +0x60, sprite +0x150) */                               \
    X(WaitLayer, 0x06e)              /* (layer, finishNow) — any animation of the layer */                                                                         \
    X(WaitLayerMove, 0x06f)          /* (layer, queued) — exe 0x448f00: waits for the layer's move (type 1); queued puts a wait marker on its queue; removes nothing */ \
    X(LayerValue081, 0x081)          /* (layer, a, b) — exe 0x4499b0: record +0xa0 / +0xa4, sprite +0x158 / +0x15c (copied into its draw parameters at 0x4224bb; meaning not found); マジこい！ only writes the default 0, 0 */ \
    X(LayerCenter, 0x082)            /* (layer, cx, cy) — exe 0x4499f0: transform centre of the layer (-999999 = its middle) */                                    \
    X(WaitLayerScale, 0x073)         /* (layer, finishNow) — type 5 */                                                                                             \
    X(WaitLayerRotate, 0x074)        /* (layer, finishNow) — type 6 */                                                                                             \
    X(WaitLayerFade, 0x07e)          /* (layer, finishNow) — type 0x10 */                                                                                          \
    X(SetSpmFrame, 0x084)            /* (layer, frame, -1) */                                                                                                      \
    X(GetLayerX, 0x086)              /* (layer) — exe 0x43e7db: layer record +0x98 */                                                                              \
    X(GetLayerY, 0x087)              /* (layer) — exe 0x43e7ef: layer record +0x9c */                                                                              \
    X(LayerExists, 0x08e)            /* (layer) → 1 if the image layer exists */                                                                                   \
    X(CreateObjectGroup, 0x090)      /* (group, ...) — exe 0x449b50: creates CScriptObjectGroup record */                                                              \
    X(DeleteObjectGroup, 0x091)      /* (group | -1) — exe 0x449c90: CScriptObjectGroup records 0x5ed6e8 (0x090 makes them; マジこい！ never does) */                   \
    X(AddChoice, 0x0a8)              /* (value, text, 0) */                                                                                                        \
    X(RunChoice, 0x0a9)              /* (a, b, time, c) → chosen value; time > 0: -2 when it runs out (exe 0x44ae40 / 0x4640a4) */                                 \
    X(WaitButton, 0x0ab)             /* (...) → layer id of the clicked button, negative on cancel */                                                              \
    X(Background, 0x0ae)             /* (Visual.dat row, effect, v1, v2, v3) */                                                                                    \
    /* The background sprite (0x64110c, made again by every 0x0ae): zoom and effects (0x100), waited for by 0x0b5 / 0x0b7. */                                      \
    X(ClearBackground, 0x0af)        /* () — exe 0x450310: frees the background sprite, background row (0x632280) = -1 */                                          \
    X(BackgroundZoom, 0x0b0)         /* (time, sx%, sy%, cx, cy, wait) — exe 0x450340, type 1; cx/cy -999999 = the middle */                                       \
    X(BackgroundDarken, 0x0b2)       /* (easing<<16 | time, value %, wait) — exe 0x450510: the background sprite drawn with blit 0x10 (colour × value), starting at 100 when it was not; type 3 */                                                       \
    X(WaitBackgroundZoom, 0x0b5)     /* () — type 1 */                                                                                                             \
    X(WaitBackgroundDarken, 0x0b7)   /* () — type 3 (0x0b2) */                                                                                                                                                                                           \
    /* Screen transitions (time, …, noWait), 0x80 type 0: noWait 0 = the script waits. */                                                                          \
    /* Opening to the new picture: 0x0ba 0x0bc 0x0c0 0x0c3 0x0cf 0x0d6 0x0dc 0x0e0-0x0e5 0x0e7 0x0eb 0x0ed; */                                                     \
    /* closing to black (0x6311b8 = 1): 0x0bb 0x0c4 0x0d0 0x0d7 0x0e1 0x0e8 0x0ec 0x0ee. */                                                                              \
    /* 0x0e2-0x0e5 (time, rule, noWait) use Rule%02d.fil; 0x0d6/0x0d7 (time, dir, noWait) scroll. */                                                               \
    X(Transition0ba, 0x0ba)          /* (time, noWait) */                                                                                                          \
    X(Transition0bb, 0x0bb)          /* (time, noWait) */                                                                                                          \
    X(Transition0bc, 0x0bc)          /* (time, noWait) — exe 0x444570 */                                                                                           \
    X(Transition0bd, 0x0bd)          /* (time, noWait) — exe 0x4445c0: as 0x0bb, closing to white (0x632160 = 0xffffff) */                                         \
    X(Transition0c0, 0x0c0)          /* (time, noWait) */                                                                                                          \
    X(Transition0c3, 0x0c3)          /* (time, sx%, sy%, cx, cy, noWait) — exe 0x4447d0 */                                                                         \
    X(Transition0c4, 0x0c4)          /* (time, sx%, sy%, cx, cy, noWait) — exe 0x444820, closes */                                                                 \
    X(Transition0cf, 0x0cf)          /* (time, noWait) — exe 0x444c10 */                                                                                           \
    X(Transition0d0, 0x0d0)          /* (time, noWait) — exe 0x444c50, closes */                                                                                   \
    X(WipeIn, 0x0d6)                 /* (time, direction 1-8, noWait) — CScrollFade opening */                                                                                       \
    X(WipeOut, 0x0d7)                /* (time, direction 1-8, noWait) — CScrollFade closing */                                                                                       \
    X(Transition0dc, 0x0dc)          /* (time, a, b, noWait) — exe 0x444f70 */                                                                                     \
    X(TransitionE0, 0x0e0)           /* (time, noWait) — CCurtainFade */                                                                                             \
    X(TransitionE1, 0x0e1)           /* (time, noWait) — CCurtainFade, closes */                                                                                             \
    X(TransitionE2, 0x0e2)           /* (time, rule, noWait) */                                                                                                    \
    X(TransitionE3, 0x0e3)           /* (time, rule, noWait) */                                                                                                    \
    X(TransitionE4, 0x0e4)           /* (time, rule, noWait) */                                                                                                    \
    X(TransitionE5, 0x0e5)           /* (time, rule, noWait) */                                                                                                    \
    X(Transition0e7, 0x0e7)          /* (time, a, noWait) — exe 0x445250 */                                                                                        \
    X(Transition0e8, 0x0e8)          /* (time, a, noWait) — exe 0x445290, closes */                                                                                \
    X(Transition0eb, 0x0eb)          /* (time, a, b, noWait) — exe 0x445350 */                                                                                     \
    X(Transition0ec, 0x0ec)          /* (time, a, b, noWait) — exe 0x445390, closes */                                                                             \
    X(Transition0ed, 0x0ed)          /* (time, a, b, noWait) — exe 0x4453e0 */                                                                                     \
    X(Transition0ee, 0x0ee)          /* (time, a, b, noWait) — exe 0x445420, closes */                                                                             \
    X(WaitTransition, 0x0f0)         /* () — waits for the screen transition (0x80 type 0) */                                                                      \
    /* Screen effects (time, …, wait), 0x80 + type: the last argument set = the script waits. */                                                                   \
    X(ScreenDarken, 0x0f1)           /* (easing<<16 | time, value %, wait) — exe 0x443240: screen effect type 1 (blit 0x10 darken) */                                  \
    X(ScreenWhite, 0x0f2)            /* (easing<<16 | time, value %, wait) — exe 0x443560: screen effect type 2 (0x632ce8 +0x14c), the picture under the window whitened by value (blit 0x20, 0x47c0f0); opens the curtain when there is a background */ \
    X(ScreenMultiply, 0x0f3)         /* (easing<<16 | time, r, g, b, wait) — exe 0x443890: screen effect type 9 (RGB colour multiply) */                               \
    X(ScreenAdd, 0x0f4)              /* (easing<<16 | time, r, g, b, wait) — exe 0x443c00: screen effect type 10 (RGB colour add) */                                   \
    X(ScreenShake, 0x0f5)            /* (time, flags, amplitude, period, wait) — exe 0x443f70 → 0x433810, stepped by 0x427310: direction from the flags (1 random), amplitude dying away over the time (0 = endless); type 2 */ \
    X(ScreenWave, 0x0f6)             /* (easing<<16 | time, amplitude px, frequency, speed, wait) — exe 0x444000 → 0x4338d0: the picture's rows sway sideways (surface +0xa0); type 3 */                                                                 \
    X(ScreenShake0f8, 0x0f8)         /* (easing<<16 | time, amplitude px, frequency, speed, wait) — exe 0x444080 → 0x433cd0: the second row wave, rows taken from source rows moved up / down (surface 0x510700); type 5 */ \
    X(ScreenBlur, 0x0fc)             /* (easing<<16 | time, pattern 0-4, strength %, distance px, copies, wait) — exe 0x444100 → 0x4344d0: copies of the picture shifted along the pattern's directions (0x47cf3f, table 0x57d678); type 9 */            \
    X(ScreenZoom0ff, 0x0ff)          /* (time, sx%, sy%, cx, cy, wait) — exe 0x4441a0 → 0x434ac0, type 0xc */                                                      \
    X(ScreenRoll, 0x100)             /* (time, angle°, wait) — exe 0x444210 → 0x434ea0, type 0xd (+0x284) */            \
    X(ScreenTurn, 0x101)             /* (time, yaw°, pitch°, wait) — exe 0x444260 → 0x434fa0, type 0xe */                                                          \
    X(ScreenEffect102, 0x102)        /* (time, a, wait) — exe 0x4442d0, type 0xf */                                                                                \
    X(ScreenScroll, 0x105)           /* (time, x, y, wait) — exe 0x4354c0, type 0x10: offset of the whole picture */                                               \
    X(SpeedLine, 0x107)              /* (args 0-10; 2 and 6 unused, wait 10) - exe 0x444350 -> 0x4357c0 -> CSpeedLineManager (SpeedLine.spm); group 0x08 */        \
    X(RadialLine, 0x108)             /* (args 0-12; 7 unused, wait 12) - exe 0x4443f0 -> 0x435900 -> CRadialLineManager (RadialLine.spm); group 0x08 */            \
    X(WaitScreenWhite, 0x10b)        /* () — type 1 (0x0f2) */                                                                                                                                                                             \
    X(WaitScreenWave, 0x10d)         /* () — type 3 (0x0f6) */                                                                                                                                                                                           \
    X(WaitScreenZoom0ff, 0x116)      /* () — type 0xc (0x0ff) */                                                                                                   \
    X(WaitScreenScroll, 0x11a)       /* () — type 0x10 (0x105) */                                                                                                  \
    /* Stands: show/hide (…, noWait) wait when noWait is 0; motions (…, wait) when the last */                                                                     \
    /* argument is set (0x200 + type). 0x13c/0x140/0x142/0x144 (slot | -1, finishNow) wait for them. */                                                            \
    X(ShowStand, 0x120)              /* (slot, row, slide direction 0-8, time, noWait, effect, v1, v2, v3) — exe 0x44b1e0 */                                       \
    X(ShowStandEx, 0x121)            /* (slot, row, x, y, depth %, slide direction 0-8, time, noWait, effect, v1, v2, v3) — exe 0x44b1e0 with depth in ecx (0x120: 100); x, y and depth only for an empty slot */                          \
    X(HideStand, 0x122)              /* (slot | -1, slide direction 0-8, time, noWait) — exe 0x44b610 */                                                           \
    X(MoveStand, 0x123)              /* (fromSlot, toSlot, ...) */                                                                                                 \
    X(EraseStand, 0x126)             /* (slot | -1, finishFirst) — exe 0x44be50: the stand record row = -1, its sprite freed at once (no fade) */                  \
    /* (slot, easing<<16 | time, dx, dy, queued, wait) — exe 0x44bfe0: offset from StandPos, type 1, */                                                                 \
    /* easing 0x10000 accelerate / 0x20000 decelerate, time 0 = instant. */                                                                                        \
    X(OffsetStand, 0x127)                                                                                                                                          \
    X(RotateStand, 0x12b)            /* (slot, easing<<16 | time, angle°, queued, wait) — exe 0x44c480, type 4 */                                                  \
    X(TurnStand, 0x12e)              /* (slot, easing<<16 | time, yaw°, pitch°, queued, wait) — exe 0x44c810, type 6: 3D turn (sprite 0x4775b0) */                 \
    X(ShakeStand, 0x131)             /* (slot, time (0 = endless), direction flags, amplitude, period, queued, wait) — exe 0x44cc30, type 8 */                     \
    X(StandWave, 0x134)              /* (slot, easing<<16 | time, amplitude px, frequency, speed, queued, wait) — exe 0x44d060 → sprite 0x477dd0: the stand's rows drawn from rows above / below (SpriteWave B); type 0xa */                             \
    X(StandEffect139, 0x139)         /* (slot, time, …, mode, a %, b %, c %, queued, wait) — exe 0x44d6f0 → sprite 0x4782f0: copies left behind every +0x4e0 frames (0x47311f, flags | 0x20) with the mode's blit flag, fading and scaling over their life; type 0xd */       \
    X(SwingStand, 0x130)             /* (slot, time, yawA°, pitchA°, yawB°, pitchB°, queued) — exe 0x44cac0 → sprite 0x477980: the 3D turn swings A → B → A every `time` (mode 4 counters +0x358 / +0x3ac); time 0 = the middle at once */ \
    X(PulseStand, 0x13b)             /* (slot, time, from %, to %, queued) — exe 0x44daf0 → sprite 0x478600: second opacity swinging from → to → from every `time` (counter mode 4) */ \
    X(FadeStand, 0x13a)              /* (slot, easing<<16 | time, mode, value %, queued, wait) — exe 0x44d970, type 0xe (sprite 0x478530, as 0x064) */                                                                                     \
    X(WaitStand, 0x13c)              /* (slot | -1, finishNow) — any motion of the stand */                                                                        \
    X(WaitStandRotate, 0x140)        /* (slot, finishNow) — type 4 (0x12b) */                                                                                      \
    X(WaitStandTurn, 0x142)          /* (slot, finishNow) — type 6 (0x12e) */                                                                                      \
    X(WaitStandShake, 0x144)         /* (slot, finishNow) — type 8 (0x131) */                                                                                      \
    X(MessageWindow, 0x157)          /* (plain, 0) — exe 0x43ad90: opens the message window (plain frame with row 151 on), waits 0x400 */                                                                                                            \
    X(ClearMessage, 0x158)           /* (0) — exe 0x450930: closes the message window, name and text, waits 0x800 */                                                                                                                     \
    X(Message, 0x159)                /* (char, Stand.dat row for face | -1, name, text) */                                                                         \
    X(AppendMessage, 0x15a)          /* (text) — more text in the same window (exe 0x445900) */                                                                    \
    X(SetSysVar, 0x15e)              /* (index, value) — play-through state shared by all files */                                                                 \
    X(GetSysVar, 0x15f)              /* (index) → value */                                                                                                         \
    X(SetFlag, 0x160)                /* (index, value, save) — global flags (unlocks), kept across saves */                                                        \
    X(GetFlag, 0x161)                /* (index) → value */                                                                                                         \
    /* Four global lists (exe arrays 0x64b474, 0x64b4a4, 0x64b48c, 0x64b51c): set (index, value, save) */                                                          \
    /* writes the system data when save is set; get (index) → value. 0x168 is indexed by Event.dat row. */                                                         \
    X(SetGlobalList162, 0x162)                                                                                                                                     \
    X(GetGlobalList162, 0x163)                                                                                                                                     \
    X(SetGlobalList164, 0x164)                                                                                                                                     \
    X(GetGlobalList164, 0x165)                                                                                                                                     \
    X(SetGlobalList166, 0x166)                                                                                                                                     \
    X(GetGlobalList166, 0x167)                                                                                                                                     \
    X(SetEventSeen, 0x168)           /* (Event.dat row, value, save) */                                                                                            \
    X(GetEventSeen, 0x169)           /* (Event.dat row) → value */                                                                                                 \
    X(JumpFile, 0x16a)               /* (file, function, ...) */                                                                                                   \
    X(JumpEvent, 0x16b)              /* (Event.dat row, params…) — exe 0x44a400: the row's file (column 4) and function (column 5) */                              \
    X(CallLocal, 0x16c)              /* (function, params...) */                                                                                                   \
    X(CallFile, 0x16d)               /* (file, function, params...) — Effect.bin */                                                                                \
    X(CallLocal2, 0x16e)             /* like 0x16c */                                                                                                              \
    X(ReturnFile, 0x16f)             /* () — exe 0x44a770: back to the file and place that called this one with 0x16d (record stack 0x62dfb8, top 0x632270) */     \
    X(PlaySe, 0x174)                 /* (name, volume, pan, pitch %, wait) — exe 0x44a950: channel -1, never loops */                                              \
    X(PlaySeChannel, 0x175)          /* (channel, name, volume, pan, pitch %, once) — exe 0x44aa00: loops when channel >= 0 and once == 0 (ctor 0x41fdd0) */        \
    X(PlaySeChannelEx, 0x176)        /* (channel, name, fade, volume, start volume, pan, pitch %, once) — exe 0x44ab40: loops as 0x175 */                         \
    X(StopSe, 0x177)                 /* (channel | -1, fade, 0) — exe 0x44ac80 */                                                                                  \
    X(StopSeNow, 0x17b)              /* (channel | -1 = the sounds without a channel) — exe 0x44ad80: clears the channel record, releases the sound (method +0x2c, as 0x18e for BGM) */ \
    X(WaitSe, 0x17c)                 /* (channel | -1) — exe 0x44adc0: the script waits until the channel stops (0x1000) */                                        \
    X(PlayBgmNow, 0x17e)             /* (Bgm.dat row, volume, 0, 100, 0) — no fade */                                                                              \
    X(PlayBgm, 0x180)                /* (Bgm.dat row, fade, volume, ...) */                                                                                        \
    X(StopBgm, 0x182)                /* (fade, 0) */                                                                                                               \
    X(FadeBgmVolume, 0x184)          /* (time, volume) — exe 0x41c940 on the BGM object 0x64092c */                                                                \
    X(StopBgmNow, 0x18e)             /* () — exe 0x440c17: releases the BGM object 0x64092c */                                                                     \
    X(WaitBgm, 0x192)                /* (position | ≤0, relative) — exe 0x4429d0, wait 0x4000 (0x43cf17): ≤0 until the BGM fade ends, else the BGM position in ms */ \
    /* end of the list */

namespace builtin {
#define NEXAS_BUILTIN_CONSTANT(n, value) constexpr uint32_t n = value;
NEXAS_BUILTINS(NEXAS_BUILTIN_CONSTANT)
#undef NEXAS_BUILTIN_CONSTANT

// Synthetic WaitKind::SystemMenu ids for legacy generation hardcoded screens (outside 0x000..0x1ff).
constexpr uint32_t ParfaitTitle = 0x1000;
constexpr uint32_t ParfaitSelectMap = 0x1001;
constexpr uint32_t ParfaitDayEffect = 0x1002;
constexpr uint32_t OpenSaveMenu = 0x1003;
constexpr uint32_t GameOver = 0x1005; // after a lost battle; 0x1006: only the words
constexpr uint32_t BaldrMenu = 0x1010; // BALDR SKY: 0 the setup before a battle, 1 what was found, 2 how the battle went
constexpr uint32_t AskToSave = 0x1004; // the confirmation window "セーブしますか？"; answers 1 / 0

// The name of an identified builtin, nullptr for an id not identified yet.
inline const char* name(uint32_t id) {
#define NEXAS_BUILTIN_NAME(n, value) if (id == value) return #n;
    NEXAS_BUILTINS(NEXAS_BUILTIN_NAME)
#undef NEXAS_BUILTIN_NAME
    return nullptr;
}
} // namespace builtin

} // namespace nexas
