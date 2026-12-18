# Tools

Command-line tools built with the core (`build\cpp-Release\Release` or `build\cpp-Debug\Debug`).
They read a game folder (the folder with the .pac files) and never write to it. Output is UTF-8.
[adding-a-game.md](adding-a-game.md) says how they fit together.

## nexas_tools

`nexas_tools <command> <game folder> …`; exit code 0 when nothing failed, 2 when something did.
`calls` and `code` are for reading a builtin next to its handler in the exe (adding-a-game.md, "Builtins").

| Command | What it does |
|---|---|
| `probe` | The generation (Parfait, Aozora, Majikoi, MajikoiS) and the profile the player reads from System.dat: exe, title, screen, font, boot script, tables, sprites, message window and bar layout. Exit 2 when the game does not play or a `note:` was printed. |
| `arccheck` | Every entry of every .pac read and decompressed: entries, compression, size, ok/FAILED. |
| `oggcheck` | Every .ogg decoded by the core's decoder (stb_vorbis); each must give exactly the samples its last Ogg page's granule position says. Per archive ok/FAILED, then the formats and total length. マジこい！: 56,929 files, 62.5 hours, none failed. |
| `datcheck` | Every .dat and .spm parsed (a .dat System.dat does not name that is not a table is ignored), then System.dat by column. |
| `voicecheck` | Every character voice switch from `Char.dat` (or Parfait's 10 character slots) checked against the profile's default `Settings::voice_switch_on`: lists each switch and its characters, prints `switches used N, off by default M`, and exits 2 when `M > 0`. |
| `dat <file.dat>` | One table, every row and column (System.dat: one value per line with its column number). |
| `spm <file.spm> [anim]` | One sprite file: each animation (the ids System.dat and Button.dat use) with its name and steps, then each frame with its box and parts; with an id, that animation and its frames only. |
| `support` | What the player itself checks when a game opens (`support_check.h`), as JSON: opcodes past the 60, builtins the scripts call that the VM has no case for (the cases are listed from `script_vm_majikoi.cpp`, `script_vm_aozora.cpp` and `script_vm_parfait.cpp` at build time by `cmake/vm_cases.cmake`), @ codes the message parser does not know (and a hook for ones it only approximates; none at present), and tables that do not parse or whose columns differ from まじこい！'s; plus how many calls and codes were looked at. マジこい！: 224,900 calls, 69,194 codes, 0 issues, 0.6 s. |
| `opcheck [-a]` | Every script loaded; opcodes past the known 60; builtin ids without a name in `NEXAS_BUILTINS`, most used first (`-a`: every id with its name). |
| `exeinfo` | The game .exe's build date and its switch statements with 40 cases or more: the largest is the builtin dispatcher, the 60-case one the VM. |
| `calls <id hex> [n]` | The first n calls of one builtin with their arguments as pushed (numbers, "strings", ? for computed values) and what the script does with the result (`-> var`, `-> if`, `-> expression`). |
| `code <file> <from> [count]` | A stretch of one script's code: index, opcode, operand, builtin names and strings. |
| `scenes` | Every script function with message lines that is not a subroutine: file, function, lines, Event.dat title. The sweep's list. |
| `movie <file> [frame out folder]` | A Movie folder file opened as the player does (or `--entry <name>` for an in-archive `.mpg` such as Majikoi S `Effect.pac`): size, frame rate, sound, time to open, then every frame decoded and the speed (with a frame number and folder, that frame saved as a BMP). |
| `nmvcheck` | Every `.nmv` animation in the game's archives (`Effect.pac` in Majikoi S) parsed and every frame decoded to BGRA: files/frames ok/FAILED. |
| `extract <file> <out folder>` | One file as stored in its archive, decompressed. |
| `list [part of a name]` | The entries of every archive whose name contains it (all without), with their archive and size. |

## nexas_run

The script VM without a window: `nexas_run <game> [file] [function] [max waits] [--sweep]`.
Every line is clicked, the first choice and the first button are taken, the engine's own screens
(load, config, extras) close at once. Prints messages, waits, choices, backgrounds, stands, image
layers and audio, and at the end the builtins that ran without a case in the VM.

With `--sweep` it prints one line:
`[sweep] file function result messages choices waits ms unhandled` (tab-separated); result is
`ended`, `left <file>`, `out of waits` or `cannot start`.

Add `--media` to emit tab-separated `Voice`, `Se`, `Bgm`, `Visual`, `PiecesAnim` (animation ID and filename) and
`Rule` references on stderr at VM waits. Repeated references are expected. On macOS,
`python3 tests/baldr_sweep.py <game>` runs all scene entries in parallel, checks the sweep
status and queries distinct references against `build/core/libnexas_core.dylib`. The summary
omits script names and dialogue. Empty lookups are diagnostic: an empty sprite frame can be
intentional. This checks lookup, not decoding, playback, animation timing or every branch.
Use `--saves` to also save at the first message of each entry, advance, reload, and compare
the script, text and background row through the engine API. Saves go to a temporary directory.

Two additional macOS checks use the same build and temporary saves:

- `python3 tests/baldr_choices.py <game>` finds entries with choice waits, reloads each
  choice and compares the next wait for every option. It follows the first option to find
  subsequent choices within that entry.
- `python3 tests/baldr_lifecycle.py <game>` exercises player save and load requests, rejected
  script starts, and incomplete snapshots. It briefly limits the test process's file size to
  simulate an interrupted write, then checks that the previous save is intact.

`NEXAS_STEPLOG=<folder>` (with a sweep): each nexas_run writes `<folder>\<n>.log` with every
builtin it calls (`C id args`) and every return to the frame loop (`Y kind`): which builtins one
script step runs together, on which layer or stand.

## nexas_api_test

Smoke test of the C API as the frontend uses it: `nexas_api_test <game> <save folder> [max waits]`.

## tests\sweep.ps1

Every scene of `nexas_tools scenes` through `nexas_run --sweep`, in parallel. Writes
`logs\<n>.txt` and `summary.tsv`, prints how the scenes ended and the builtins without a case.
`-Only "<file>:<function>"`, `-Again <summary.tsv>`, `-Parallel`, `-Waits`.

## tests\builtins.ps1

`docs\builtins.tsv` from `opcheck -a`, the names and notes of `NEXAS_BUILTINS` and the cases of
`script_vm*.cpp`: every builtin id the scripts call, how often, the first file, and whether the VM
has a case for it. `-Folder <game> [-Out <file>]`.

## tools\re (Python 3 + capstone; pefile and Ghidra 12 for the exe comparison)

Reading the game's exe (32-bit PE): `python tools\re\<script>.py <exe> …`.

| Script | Does |
|---|---|
| `pedis.py <exe> <va> [count]` | disassembly from an address |
| `ctx.py <exe> <va> [before] [after] [--cols sysdat.txt]` | the instructions around an address, System.dat columns named |
| `sysdat.py <exe> <System.dat> <out.txt> [struct va]` | each System.dat column's address in the exe and the code that reads it (engine-notes.md) |
| `findstr.py <exe> <text>` | a string and the code that pushes its address |
| `findref.py <exe> <value hex> [value ...]` | dwords equal to a value, and code using it; several values in one pass, each line tagged |
| `findimm.py <exe> <imm>…` | cmp / sub / add / lea with these immediates |
| `findnear.py <exe> <a> <b> [window]` | places where two numbers appear a few instructions apart |
| `findop.py <exe> <regex>` | grep the whole .text disassembly |
| `findswitch.py <exe> <min cases>` | jump tables (`jmp [reg*4 + table]`) with their bound |
| `btnheads.py <exe>` | the heads of Button.dat rows 0-199 as the system init writes them (kind, variable, value / maximum) |
| `rtti.py <exe> [vtable…]` | the class name of a vtable (MSVC RTTI), or of every vtable: tells what object a handler works on |
| `imports.py <exe> [iat address…]` | the imported function at an IAT address (`call dword ptr [0x53e058]` → `lstrcmpiA`) |
| `mdmp_extract.py <dump.dmp> <out.exe>` | reconstruct a read-only PE image from a Windows MiniDump (`.DMP`) of a running game executable, preserving sections and resolving IAT thunks against dumped DLL exports (`imports.tsv`, `sections.txt`) |
| `ghidra\ApplyImportLabels.java` | Ghidra post-script that labels resolved IAT slots from `mdmp_extract.py`'s `imports.tsv` so decompiled calls show Win32/Direct3D API names |

System.dat itself: `nexas_tools extract <game> System.dat <folder>`.

### Comparing exes (Ghidra BSim)

What another exe shares with the one already read (a new game of the same generation, or an
older generation), so its functions can be named from マジこい！'s and only the changed ones read.

| Script | Does |
|---|---|
| `bsim_export.ps1 -Project <file.gpr> -Out <folder>` | Ghidra headless (read-only) over every program of a project: `<folder>\<program>.jsonl` with each function's BSim feature hashes (the decompiler's p-code features, as Ghidra's BSim uses), size, blocks and callees (`ghidra\ExportBsimFeatures.java`). `-Exe <exe>[,<exe>…]` instead imports and analyses exes into `<folder>\project` first. Finds Ghidra from `-Ghidra`, `GHIDRA_INSTALL_DIR` or `D:\GhidraRV\ghidra_*`. |
| `bsim_match.py <folder> <base> [--ref "ref code"] [--list <program> <file.tsv>]` | Each other program's functions against the base's: TF-IDF weighted features, cosine, "mutual" when each is the other's best; with `--ref`, the base's functions by `organized\` module and its library code set apart; `--list` writes every function with its best base match (to carry names over). |
| `vtable_match.py <folder> <exe A> <exe B>` | Classes both exes have by RTTI name and how similar their virtuals are (each against the most similar of the same class: slots move when a base class grows), plus the classes only one has. |

Measured 2026-12-09 against まじこい！ (VS 2008), from `nexasmaji.gpr`: Aozora (VS 2003) 156 of
1,109 engine functions at ≥ 0.8 (14 %), Parfait (VC6) 109 of 894 (12 %), nearly all framework
(surfaces, D3D / DIB draw, windows, wave streams, pack / zlib). Aozora has 104 of マジこい！'s 146
classes by name, but inside them only the framework stays (≥ 0.7); the game and interface classes
(CMessageWindow, CVisual, CButton, CSaveBar, CBackLog, CSE, the bars) score 0.2-0.35 and the VM,
sprites, fades and menus were rewritten. マジこい！ only: CCounter, CActionObject, CRuleFade,
CScriptObjectGroup …; Aozora only: CSprite, CScriptObjectSet, CFilterFade, CEventSheet … Parfait
has no RTTI.

Measured 2026-12-17 against まじこい！ from `majikoi_s.gpr` (`majikois_mem.exe`, 18,340 functions,
reconstructed via `mdmp_extract.py`): 4,687 non-library functions compared, **675 at ≥ 0.8** (533 at
≥ 0.9, 464 mutual best, 14.4 %). RTTI reports **170 classes** in Majikoi S vs 146 in Majikoi 1:
**129 exact-name shared** (plus 5 case renames: `CBgm`, `CBgmName`, `CBgmThumbnail`, `CMenuBg`,
`CSe`), 41 S-only (`CBackLogVoice`, `CQuickConfigBar`, `CNeXASMovie*`, `CLoopVoice`, `CTimeGauge`,
`CWaveDecodeNMV`, …), and 17 Majikoi-1-only (`CDayWindow`, `CExit`, `CWaveDecodeADPCM`, …).

## tests\newgame.ps1

All of the above for one game folder, with a report: see adding-a-game.md.
