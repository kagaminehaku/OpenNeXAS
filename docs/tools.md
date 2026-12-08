# Tools

Command-line tools built with the core (`build\cpp-Release\Release` or `build\cpp-Debug\Debug`).
They read a game folder (the folder with the .pac files) and never write to it. Output is UTF-8.
[adding-a-game.md](adding-a-game.md) says how they fit together.

## nexas_tools

`nexas_tools <command> <game folder> …`; exit code 0 when nothing failed, 2 when something did.
`calls` and `code` are for reading a builtin next to its handler in the exe (adding-a-game.md, "Builtins").

| Command | What it does |
|---|---|
| `probe` | The generation (Parfait, Aozora, Majikoi) and the profile the player reads from System.dat: exe, title, screen, font, boot script, tables, sprites, message window and bar layout. Exit 2 when the game does not play or a `note:` was printed. |
| `arccheck` | Every entry of every .pac read and decompressed: entries, compression, size, ok/FAILED. |
| `oggcheck` | Every .ogg decoded by the core's decoder (stb_vorbis); each must give exactly the samples its last Ogg page's granule position says. Per archive ok/FAILED, then the formats and total length. マジこい！: 56,929 files, 62.5 hours, none failed. |
| `datcheck` | Every .dat and .spm parsed (a .dat System.dat does not name that is not a table is ignored), then System.dat by column. |
| `dat <file.dat>` | One table, every row and column (System.dat: one value per line with its column number). |
| `spm <file.spm> [anim]` | One sprite file: each animation (the ids System.dat and Button.dat use) with its name and steps, then each frame with its box and parts; with an id, that animation and its frames only. |
| `support` | What the player itself checks when a game opens (`support_check.h`), as JSON: opcodes past the 60, builtins the scripts call that the VM has no case for (the cases are listed from `script_vm.cpp` at build time by `cmake/vm_cases.cmake`), @ codes the message parser does not know or does not do as the exe does (`@p` / `@t` / `@l` in the Majikoi generation), and tables that do not parse or whose columns differ from まじこい！'s; plus how many calls and codes were looked at. マジこい！: 224,900 calls, 69,194 codes, 0 issues, 0.6 s. |
| `opcheck [-a]` | Every script loaded; opcodes past the known 60; builtin ids without a name in `NEXAS_BUILTINS`, most used first (`-a`: every id with its name). |
| `exeinfo` | The game .exe's build date and its switch statements with 40 cases or more: the largest is the builtin dispatcher, the 60-case one the VM. |
| `calls <id hex> [n]` | The first n calls of one builtin with their arguments as pushed (numbers, "strings", ? for computed values) and what the script does with the result (`-> var`, `-> if`, `-> expression`). |
| `code <file> <from> [count]` | A stretch of one script's code: index, opcode, operand, builtin names and strings. |
| `scenes` | Every script function with message lines that is not a subroutine: file, function, lines, Event.dat title. The sweep's list. |
| `movie <file> [frame out folder]` | A Movie folder file opened as the player does: size, frame rate, sound, time to open, then every frame decoded and the speed (with a frame number and folder, that frame saved as a BMP). |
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

## nexas_api_test

Smoke test of the C API as the frontend uses it: `nexas_api_test <game> <save folder> [max waits]`.

## tests\sweep.ps1

Every scene of `nexas_tools scenes` through `nexas_run --sweep`, in parallel. Writes
`logs\<n>.txt` and `summary.tsv`, prints how the scenes ended and the builtins without a case.
`-Only "<file>:<function>"`, `-Again <summary.tsv>`, `-Parallel`, `-Waits`.

## tests\builtins.ps1

`docs\builtins.tsv` from `opcheck -a`, the names and notes of `NEXAS_BUILTINS` and the cases of
`script_vm.cpp`: every builtin id the scripts call, how often, the first file, and whether the VM
has a case for it. `-Folder <game> [-Out <file>]`.

## tools\re (Python 3 + capstone)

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

System.dat itself: `nexas_tools extract <game> System.dat <folder>`.

## tests\newgame.ps1

All of the above for one game folder, with a report: see adding-a-game.md.
