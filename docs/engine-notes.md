# Engine notes

What まじこい.exe (Majikoi generation, image base 0x400000) has shown about the engine, with the
addresses to read it again. A value OpenNeXAS takes from here is the exe's, not a guess; what is
still measured on screenshots or not understood is listed at the end. The tools to read the exe
are in [tools.md](tools.md) ("tools\re").

## Entry points

| What | Where | Notes |
|---|---|---|
| Script VM step | 0x51fa10, opcode table 0x5201fc (60 cases) | registers R0-R3 at VM+0x1f8, pc at +0x208 |
| Builtin dispatcher | 0x43d620: `cmp eax,0x194; jmp [eax*4+0x440cf0]` | one slot per builtin id; result in R0 only via 0x43d99a / 0x43d74d |
| Text codes (@k, @a, @e, @s…) | switch at 0x469d80 | @k mode 2 (no click wait), @a 0x10, @e 0x20, @sWWHH character size |
| Image effects | switch at 0x422847 | 1 darken, 2 whiten, 3 sepia, 5-8 grey × colour, 9 multiply, 10 add, 11 grey; flags 0x10000 / 0x20000 flip, 0x40000 inherit |
| What the script waits for | 0x57eeec + type | screen 0x80, zoom 0x100, stand 0x200, window 0x400, SE 0x1000, BGM 0x4000, movie 0x8000, layer 0x200000 |
| Counters (tweens) | class CCounter, vtable 0x551808: step 0x41dea0, value 0x41e120 | mode 0 linear, 1 accelerate (total n(n+1)/2), 2 decelerate, 3/4 repeat (4: value from → to → from on the cos table 0x68b808, 0x41e15f), 5/6 one-shot |
| Play state block | 0x57f148, 0xb34bc bytes, reset by 0x438430 (builtin 0x001) | layers 0x57f148 + 0x1c4 n, system variables 0x6311bc, skip flags 0x6311b9/ba, date 0x6323cc, save caption 0x630cb8 |
| System.dat | loaded by 0x401fe0 → 0x40e110 → 0x411d60 into 0x64a658 | see below |

## System.dat

System.dat is a column table (`DatTable`) with one row. 0x411d60 copies it column by column into
one struct at 0x64a658: a string column takes 0x1c bytes (an MSVC `std::string`), a number 4.
So every column has a fixed address, and the code that reads a column shows what it is for.
`tools\re\sysdat.py` lists every column with its address and the instructions that use it.
`tools\re\ctx.py --cols` names the columns in a disassembly.

The columns OpenNeXAS reads (`GameProfile`, `src/profile.cpp`). The positions are relative to the
message window object [0x64a424], whose methods +0x4c / +0x50 return its x / y:

| Column | マジこい！ | Read at | Meaning |
|---|---|---|---|
| 0-3 | まじこい.exe, MAJIKOI, title, Ver1.01.0 | | exe, id, title, version |
| 11, 12 | 800, 600 | | screen |
| 13 | | | font |
| 65, 66 | System.bin, 0 | | the script run first, and its function |
| 81-102 / 103-113 | *.dat / *.spm | | tables and sprites |
| 117, 118 | 19, 426 | 0x468788, 0x44f631 | message window |
| 119, 120 | 144, 28 | 0x44f647, 0x44f636 | text box, from the window: 0x44f660 creates it at window + (144, 28) |
| 121 | 616 | 0x44f62b | text box width |
| 126, 127 | 734, 140 | 0x45f024 | click-wait animation, from the window |
| 129, 130 | 732, -18 | 0x45f072 | click-wait icon, from the window |
| 133, 134 | -20, -46 | 0x45d2f9 | face graphic, from the window |
| 187 | 195 | 0x481d97 | control bar x |
| 190 | 505 | 0x4840c7 | system bar (right click) x |
| 192 | 430 | 0x481867 | auto / skip bar x |

Read but not yet used by OpenNeXAS: 122 (12, added to the text y at a line break, 0x4690a3),
123-125 and 128 (Interface frames of the click-wait marks, 0x45ee4b-0x45ef4d), 135-137 (window
slide-in, 0x41ea8c), 140-143 (a 140-410 range, 0x43aeb2), 146-149 (46, 26 twice: offsets from an
object at 0x64a43c, 0x43a928), 163-167 (choices, 0x4297a7), 168-179 (backlog, 0x4655d5-0x465719),
180-200 (bar button frames and positions, 0x481e10-0x484140).

## Scripts

See the comments in `src/script.cpp` (container and opcodes) and `src/script_vm.cpp` (each
builtin's case names the exe handler it follows). Times are 1/100 s: the exe converts them ×3/5
to frames at 60 fps, × (32 - speed) / 16.

## Movies

0x00e PlayMovie(file, volume, ?) plays `Movie\<file>`: MPEG-1 system streams (Opening.mpg 1280 ×
720, 29.97 fps, MPEG-1 Layer II sound). The script waits (0x8000) until it ends or is skipped.

## Not from the exe yet

Measured against screenshots of the original, or not understood; each is a task:

- The name of the speaker: `SpeakerDX/DY` (168, 12 from the window) in `game.cpp`. The original
  shows the name in some places only; to be tested.
- The first text row's top inside the text box (`TextTopInset` 14) and the underline under each
  row (`RuleDY` 30, row pitch 46, font 26 / 22 advance in `TextStyle`).
- Click-wait animation frames 5-12 at 90 ms, the bars' y (570), the auto / skip bar's slider.
- The choice menu, backlog and screen layouts in `game_ui.cpp`.
- `@w` units, image effects 4 and 10, the hover callback (System.bin function 4).
- The fade-in time of 0x180 PlayBgm is taken in 1/100 s like the fades read in the exe (0x182
  0x41c8d0, 0x184 0x41c940, 0x177 0x4204d0); the BGM constructor's own conversion is not traced.
- The sprite flags of 0x044 / 0x045 / 0x06d (`ImageLayer::flags`) are kept but not drawn: the
  blend modes they pick (sprite +0x94 = 2, 4, 8, 0x10, 0x20 at 0x4720bd) are not identified.
- 0x081's value pair (sprite +0x158 / +0x15c, copied into the draw parameters at 0x4224bb) is
  kept but not drawn; マジこい！ only writes the default 0, 0.
- 3D turns (0x058, 0x12e, 0x130, 0x101) are drawn flat: width × |cos yaw|, height × |cos pitch|.
- 0x065 / 0x13b / 0x130 with `queued` set start after the sprite's queued actions (0x479320);
  マジこい！ never sets it, and OpenNeXAS starts them at once.
