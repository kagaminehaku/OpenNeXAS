# Tools

Command-line tools built with the core (`build\cpp-Release\Release` or `build\cpp-Debug\Debug`).
They read a game folder (the folder with the .pac files) and never write to it. Output is UTF-8.
[adding-a-game.md](adding-a-game.md) says how they fit together.

## nexas_tools

`nexas_tools <command> <game folder> …`; exit code 0 when nothing failed, 2 when something did.
`calls` and `code` are for reading a builtin next to its handler in the exe (adding-a-game.md, "Builtins").

| Command | What it does |
|---|---|
| `probe` | The generation (Parfait, Aozora, Majikoi) and the profile the player reads from System.dat: exe, title, screen, font, boot script, tables, sprites, message window. Exit 2 when the game does not play or a `note:` was printed. |
| `arccheck` | Every entry of every .pac read and decompressed: entries, compression, size, ok/FAILED. |
| `datcheck` | Every .dat and .spm parsed (a .dat System.dat does not name that is not a table is ignored), then System.dat by column. |
| `dat <file.dat>` | One table, every row and column (System.dat: one value per line with its column number). |
| `opcheck [-a]` | Every script loaded; opcodes past the known 60; builtin ids without a name in `NEXAS_BUILTINS`, most used first (`-a`: every id with its name). |
| `exeinfo` | The game .exe's build date and its switch statements with 40 cases or more: the largest is the builtin dispatcher, the 60-case one the VM. |
| `calls <id hex> [n]` | The first n calls of one builtin with their arguments as pushed (numbers, "strings", ? for computed values) and what the script does with the result (`-> var`, `-> if`, `-> expression`). |
| `code <file> <from> [count]` | A stretch of one script's code: index, opcode, operand, builtin names and strings. |
| `scenes` | Every script function with message lines that is not a subroutine: file, function, lines, Event.dat title. The sweep's list. |
| `movie <file> [frame out folder]` | A Movie folder file opened as the player does: size, frame rate, sound, time to open, then every frame decoded and the speed (with a frame number and folder, that frame saved as a BMP). |
| `extract <file> <out folder>` | One file as stored in its archive, decompressed. |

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

## tests\newgame.ps1

All of the above for one game folder, with a report: see adding-a-game.md.
