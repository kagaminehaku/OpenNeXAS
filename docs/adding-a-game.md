# Adding a game

How a NeXAS game OpenNeXAS has not played yet is tried, fixed and recorded. マジこい！ went through
these steps; the sections below say what each finding of `tests/newgame.ps1` means and what to do.

## The steps at a glance

```
.\build.ps1                      # or: cmake --build build\cpp-Release --config Release
.\tests\newgame.ps1 -Folder "E:\NeXAS\<game>"
```

`tests/newgame.ps1` runs every step below that needs no one at the keyboard and writes
`newgame-<folder>\report.md`: what passed, and for each finding the section of this page to read.
Each tool's own output is kept next to it (`probe.txt`, `arccheck.txt`, `oggcheck.txt`, `datcheck.txt`,
`opcheck.txt`, `exeinfo.txt`, `boot.txt`, `sweep.txt`, `sweep\summary.tsv`). `-NoSweep` stops
before the sweep. Nothing is written into the game folder. The tools are described in
[tools.md](tools.md).

1. **The game** (`nexas_tools probe`): its NeXAS generation and the profile the player reads.
2. **Archives** (`nexas_tools arccheck`): every entry of every .pac comes out whole; then
   `nexas_tools oggcheck`: every .ogg decodes to exactly the samples its stream says.
3. **Tables and sprites** (`nexas_tools datcheck`): every .dat and .spm parses.
4. **Scripts** (`nexas_tools opcheck`): every script loads; opcodes and builtins the VM does not know.
   `nexas_tools support` gives what the player will report for the game: builtins without a VM
   case, @ codes it does not know or only approximates, and tables of another shape.
5. **The executable** (`nexas_tools exeinfo`): build date and the builtin dispatcher's size.
   Then how much of it is マジこい！'s code: `tools/re/bsim_export.ps1 -Exe <its exe>,<まじこい.exe>`,
   `bsim_match.py <out> mjk --ref "ref code" --list <exe> map.tsv` and `vtable_match.py` (tools.md,
   "Comparing exes"): functions at >= 0.8 take マジこい！'s names, the rest need reading.
6. **From the start** (`nexas_run` from the boot script): logos, title, the first scenes.
7. **The sweep** (`tests/sweep.ps1`): every scene run to its end.
8. **The docs**, once it plays through: compatibility.md, builtins.tsv, engine-notes.md.

Steps 6 and 7 run for all playable generations (Parfait, Aozora, Majikoi). See
[nexas-generations.md](nexas-generations.md) for the full cross-generation decompile reference.

## Generations

NeXAS changed its data formats and its builtin numbering over the years. The player reads the
generation from the folder before anything runs (`GameProfile::detect`, `src/engine/profile.cpp`) and
supports all three generations below:

| Generation | First met in | How it is told apart | Tables | Sprites | Script | Plays |
|---|---|---|---|---|---|---|
| Parfait | Parfait Re-order (2005, exe built 2005-03-14 / 2005-12) | Table.pac with `VisualInfo.dat`, no System.dat | `*Info.dat`, fixed-size records | `.ani` + `.bmp`/`.fil` (edge-only AA & color-key) | 25 opcodes, 115 builtins (`0x000..0x072`), message = `0x04d` | yes |
| Aozora | この青空に約束を― (2006, exe 2006-03-13) | System.dat of 0x80-byte string cells (exe, id, title…) | fixed-size records, no header | `.ani` + `.bmp`/`.png`/`.fil` (full-alpha) | 41 opcodes, 199 builtins (`0x000..0x0cd`), message = `0x0a4` | yes |
| Majikoi | マジこい！ (2009, exe 2009-08-12) | System.dat is a one-row 498-column table | column header (`DatTable`) | `.spm` + `.png`/`.bmp` | 60 opcodes, 405 builtins (`0x000..0x194`), message = `0x159` | yes |

What the three share: the .pac archives (all entries of all three read), and the script
container and its 60 opcodes (`opcheck` finds no unknown opcode in any of them). What differs: the
tables, the sprites, and the builtin ids, so the VM's builtins (`NEXAS_BUILTINS` in
`include/opcodes.h`) are the Majikoi generation's only.

## 1. The game

`nexas_tools probe` prints the generation and, for Majikoi, the profile read from System.dat
(Config.pac, one row):

| Column | Meaning | マジこい！ |
|---|---|---|
| 0, 1, 2, 3 | exe, id, title, version | まじこい.exe, MAJIKOI, 真剣で私に恋しなさい！ Ver1.01.0 |
| 11, 12 | screen size | 800, 600 |
| 13 | font | ＭＳ ゴシック |
| 65, 66 | boot script, function | System.bin, 0 |
| 81-102 | table files | Visual.dat … WatchFlg.dat |
| 103-113 | sprite files | Interface.spm … CharaModeBG.spm |
| 117-134, 187-192 | message window, text box, click-wait marks, face, bars | 19, 426 … |

The player starts the boot script System.dat names and places the message window, text box,
click-wait marks, face and bars where its columns say (`GameProfile::Layout`; which column is
which was read from the code that uses it, [engine-notes.md](engine-notes.md) "System.dat").
What is still measured on マジこい！ is listed there under "Not from the exe yet"; a game of the
same generation with another layout shows it in the screenshots, and the column is then worth
finding the same way (`tools\re\sysdat.py`, `nexas_tools dat <game> System.dat`).

### The profile

A `note:` line from `probe` on a generation that plays is a finding: System.dat names an .exe
that is not in the folder, a boot script that is not in Script.pac, or a column that does not
hold what it holds in マジこい！. Compare the two System.dat dumps column by column.

### Another generation

The folder is a NeXAS game of a generation that does not play yet. To make one play:

1. Its tables: write a reader for the record layout (the record size divides the file size; the
   fields show in `nexas_tools extract` + a hex dump) and map its fields to what the engine asks
   for (Visual, Stand, StandPos, Bgm, Event …).
2. Its sprites (.ani for Aozora) or plain images.
3. Its builtins: the dispatcher `exeinfo` finds ("builtin dispatcher?") is the jump table to
   read; each case's handler gives the id's meaning, as for マジこい！ (memory: nexas-vm-format).
   Start with the most used ids `opcheck` lists: the message builtin is always the top one.
4. Its boot: which script and function the exe runs first.
5. Its numbers: add a case in `GameProfile::rules_for` (`include/profile.h`, `src/engine/profile.cpp`)
   for any per-generation numeric constants (history limit, autosave count, fade durations, table
   column indices, system-voice IDs, etc.). **Rule:** new per-game numbers always go into
   `GameProfile::Rules` (`profile().rules`), never into a new `generation ==` branch — a new game
   should mostly need its column in that table.

Then give the profile what it needs and let `GameProfile::playable()` say yes for it.

### A later game of a series that already plays: map its builtin ids

A sequel or fan disc on a newer exe (for example Majikoi S after マジこい！) usually renumbers its
builtins but keeps most of their handlers. In that case, do not write a new dispatcher from
scratch. Give the new generation an **id map**: new id → the id of the game that already plays.
Only the builtins with no counterpart get their own `case`. This is how
[cintaiakureader](https://github.com/FiqriAulia/cintaiakureader) (Swift, MIT) runs Majikoi S:
`callS()` in `PlayerEngine+MajikoiS.swift` translates most S ids and passes them to the first
game's `callCore`.

Build the map from the exe, not from names:

1. Find both dispatchers (`exeinfo`). List each case's handler (`tools/re/findswitch.py`).
2. Match the handlers. Run `bsim_export.ps1 -Exe <new exe>,<old exe>`, then
   `bsim_match.py <out> <old> --list <new> map.tsv` (tools.md, "Comparing exes"). A *mutual* best
   match with high similarity is a candidate pair.
3. For each candidate pair, compare what the case reads and passes: the argument count and order
   (`param_3[i]`), the units (frames or ms, ×3/5), and the globals it writes.
   - If they match, it is a map entry.
   - If they differ only in argument order or units, write a small adapter: reorder and convert,
     then call the old handler.
   - Anything else gets its own `case`.
4. Keep the map in the new generation's VM file, one row per id, with both exe addresses:
   `{new id, old id, new handler, old handler}`. The new dispatcher looks an id up in the map
   first and falls through to its own `case`s.
5. Teach the support check about mapped ids. `cmake/vm_cases.cmake` only reads `case` labels, so a
   mapped id would otherwise show as unhandled.
6. Check with the sweep and `tests/builtins.ps1` as for any builtin.

This saves most of the work within a series. It helps far less across generations: the UI
screens, the effect objects and the save layouts change much more than the builtins do. The
`vtable_match.py` report shows how many classes two exes share before you start.

## 2. Archives

Every entry of every .pac is read and decompressed; `FAILED` names the entries that come out
empty or of the wrong size. All entries of the three games in E:\NeXAS read. A failure is a
compression or a .pac layout the reader does not know: compare with GARbro's NeXAS code
(`E:\GrandCrossMove\source\GARbro\ArcFormats\Nexas\`).

`oggcheck` then decodes every .ogg with the core's decoder (stb_vorbis): each must give exactly
the samples per channel that its last Ogg page's granule position says. マジこい！'s 56,929 files
(62.5 hours) all do. A failure is a file the decoder cannot read, or one that is not Ogg Vorbis
under an .ogg name.

## 3. Tables and sprites

Each .dat and .spm parsed. For the Majikoi generation a .dat System.dat does not name and that is
not a table is listed as ignored (マジこい！'s `TDM45.dat` is a stack dump a developer tool left
in Config.pac). A table System.dat names that does not parse, or an .spm that does not, is a
finding: dump it with `nexas_tools extract` and compare its layout with `formats.h`.

## 4. Scripts

Every script of Script.pac loaded as the VM loads it. An unknown opcode (past 59) is a finding:
find it in the exe's VM switch (the 60-case switch `exeinfo` marks "VM opcodes?") and add it to
`opcodes.h` and `ScriptVm::run`. Builtins without a name are only listed here; what matters is
whether a run reaches them (steps 6 and 7).

## 5. The executable

The build date and the switches compiled to jump tables. The largest is the builtin dispatcher
(まじこい.exe: 405 cases at 0x43d72d, table 0x440cf0); the VM's opcode switch has 60 cases
(0x51fa4d). Read only the exe the maker shipped; nothing here runs it.

## It stops

From the start (`boot.txt`): the boot script does not start (its file or function is missing),
or no line shows in the waits given. Read `boot.txt` from the end: the last lines before the
script ended or looped name the builtin it waits on.

In the sweep: a scene ends `ended` (its function returned) or `left <file>` (the script went on in
another file, e.g. CharSelect.bin after a heroine event). `out of waits` is a scene that ran the
waits given without ending: usually a loop polling a builtin the VM answers with 0. Run it alone
(`build\cpp-Release\Release\nexas_run.exe "<game>" <file> <function> 20000`) and read the end of
its output. `tests/sweep.ps1 -Again <summary.tsv>` runs only the scenes that did not end.

## Builtins

The builtins a run called that the VM has no case for (`ScriptVm::unhandled`): they did nothing
and returned 0. The sweep lists them with how often they ran and in how many scenes; it runs the
story scenes only, so `tests\builtins.ps1` writes the full list from every script
([builtins.tsv](builtins.tsv): name, calls, first file, case or not). For each,
most calls first: find its handler through the dispatcher table (`exeinfo`), name it in
`NEXAS_BUILTINS` and give it a case in `ScriptVm::call_builtin`, or, when it only matters to the
original's own UI, a case that does nothing on purpose (so it no longer shows here).

How to read one: `nexas_tools calls <game> <id>` shows its arguments and whether the script uses
the result; the case at `[0x440cf0 + id*4]` in まじこい.exe shows which argument goes where, and
the function it calls whether the script waits. A builtin returns a value only when its case
leaves through 0x43d99a or 0x43d74d (`esi` → R0); every other case returns 0.

The waits follow one scheme: the handler sets 0x57eeec to what the script waits for and an
effect type next to it — screen 0x80 (type 0 = transitions, 2 = shake …), zoom 0x100, stand
0x200 (+0xc0), layer 0x200000 (+0xc8, layer at +0xcc). Transitions and stand show/hide wait when
their last argument is 0; the other effects when it is set. Builtins without arguments, or
(target, finishNow), wait for one type (`WaitLayerFade` = layer type 0x10 …). `ScriptVm` keeps
when each (kind, target, type) ends (`busy_`) on the game's frame clock, so these waits last as
long as the exe's.

Two more things the handlers show: many effects act through one sprite method shared by
layers and stands (0x064 and 0x13a both call 0x478530, 0x055 and 0x12b 0x4772b0 …), so an
effect identified for one is identified for the other; and the method +0x2c of the exe's
objects releases them (BGM 0x18e, SE 0x17b, stands 0x126).

マジこい！ on 2026-12-01: every one of its 210 scenes ends with the same lines as before, and all
158 builtins its scripts call have a case ([builtins.tsv](builtins.tsv)). Of those, 0x081 stores
a value pair whose drawing is not found (マジこい！ only writes the default 0, 0).

How the 21 read on 2026-12-01 were found is in their notes in `NEXAS_BUILTINS`. Two tools
helped: `tools\re\rtti.py` names the exe's classes from their vtables (MSVC RTTI: `CScriptObject`,
`CNameWindow`, `CSpeedLine` …), and the dispatcher's handlers show which table or object a
builtin works on.

Timed but not drawn: 0x0f2 / 0x0b2 (background effects), 0x0f6, 0x0fc, 0x102 (screen effects),
0x05c (layer), 0x134 / 0x139 (stand). The transitions are drawn as a crossfade (or the rule
wipe they name); 3D turns flat (|cos| of the angle).

## The player smoke test's UI rules

`nexas_api_test` runs the player as the frontend does. For BALDR SKY to pass, the
title start must be found by hit testing (not a fixed coordinate), `State` must say `CanSave`,
`History` must be non-empty, `SaveSlot` and `SaveInfo` must give a real save, and the draw must
change for the save bar and its hover panel. The fixed legacy click is not enough: a title click
that misses leaves the old bar/backlog counts unchanged.

BALDR SKY is the reference for checking these rules in the exe instead of guessing:

- Steam `System.bin` #1 @3613 calls `0x06c/5` with layer 50, @4085 calls `0x0ab/5`, and @4094
  compares the returned layer with 50. The engine's title frame hit test finds layer 50 at
  (400, 235); its SPM frame's bit-0 hitbox is loaded at Dive1 `0x6b65f1..0x6b667e`.
- Dive1 (`Dive1/BaldrSky.exe`) builtin dispatcher: `0x5f34fd` (`jmp [eax*4+0x5f607c]`,
  bound `0x192`). Script wait state is `[0x76faa4]`, dispatched at `0x5f7050`: click wait
  `0x6229c9` writes 4; PlayMovie (`0x0e`) `0x5f35f7 -> 0x5f0040 -> 0x5f00c9` writes 0x8000;
  OpenLoadMenu (`0x03`) `0x5f3541 -> 0x5ee920 -> 0x5ee949` writes 0x100000.
- The Dive1 table's ids are not the Steam-script ids. Dive1 slot `0x0ab` (`0x5f46fd` ->
  `0x622f30` -> `0x5bfe00`) clears the two `CEventInfo` singletons (ctor `0x603e00`, vtable
  `0x7054a4`), not WaitButton. Dive1's `CSelectButtonManager` case is `0x0a9` (`0x5f46c3` ->
  `0x623040`): it creates the 0x100-byte manager (ctor `0x5fe7d0`, vtable `0x704a5c`) and sets
  wait type 0x40000 at `0x6230b4`. Check the handler body, not the id.
- The support report lists the first script of each unsupported id/code, which can contain
  story names; `nexas_api_test` prints only its aggregate counts and never prints dialogue,
  script names or save summaries.

BALDR SKY config screen (`Dive1/BaldrSky.exe`, 2009-05-29; `majikoi_config_screen.cpp`):
- `CConfigMenu` vtable `0x705034`, ctor `0x601ea0` (five page frames from the base animation
  `[0x9d338c]` = 65 → 65..69 System/Battle/Message/Sound/Input, heights 1140/580/1180/660/700).
  It makes controls for `Button.dat` entries with head kind 12 (`CButton`) / 13 (`CSlider`)
  when `On (+0x20) >= 0 || Extra (+0x28) >= 0` (`0x6024a2`, skipping rows with both -1).
- System init `0x58fa40..0x5a2b03` fills 776 local heads (copied to rows 0..775 at
  `0x5a22f7`), then dynamic rows: 17×4 font-colour rows from `0x5a239b` (R/G/B sliders max
  16, default button), 17 per-character voice switches `0x5a2619` (toggle, default 1),
  7 `SystemVoice.dat` rows `0x5a26d6`, and 24 mascot rows `0x5a27a1` (not present in the
  Steam `Button.dat`). Page offsets in `0x5a2873..0x5a2a8f` place controls on the five pages.
- Config defaults/copy `0x58d7e0` (System.dat cols 19-23 → menu RGB/opacity/interlacing,
  24-26 → skip mode, etc.); `CButton`/`CSlider` vtable ctor `0x5d1ca0`/`0x5d0d10`;
  click switch `0x614ad0`, jump table `0x618598`, per-row group bytes `0x61876c`
  (generic radio group 108, toggle 109, default button 110, difficulty 111, sample 112,
  key bindings 113/114/115, dynamic rows >0x307 at `0x617de5`).
- Steam `Config.pac/Button.dat` has the 5-page config controls at raw rows 587-891 (587-659
  System, 660-698 Battle, 699-737 and 800-867 Message, 738-753 and 868-884 Sound, 754-799
  Input; 7 SystemVoice rows 885-891 have no pictures and are skipped). Steam inserts
  rows within the static controls and drops the 24 Dive1 mascot rows. Match each group
  separately. The six pictureless tab rows 107-112 give positions but no hit masks;
  the player approximates their clickable area using the tab spacing and footer.

## When it plays through

Record the game in GAMES.md (its line `[x]`), in [compatibility.md](compatibility.md) (its
row), and here: the generation, what had to change, and what the sweep still lists. Regenerate
[builtins.tsv](builtins.tsv) when its builtins changed.
