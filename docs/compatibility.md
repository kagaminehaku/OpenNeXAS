# Compatibility

What plays, per game and per platform. Re-check a game with `tests\newgame.ps1 -Folder <game>`
([adding-a-game.md](adding-a-game.md)) and update its row.

## Games

| Game | Generation | Plays | Checked | Notes |
|---|---|---|---|---|
| マジこい！ (真剣で私に恋しなさい！ Ver1.01.0, 2009) | Majikoi | yes | 2026-12-01: sweep 210/210 scenes end (106 ended, 104 left to another file), 112,661 lines, 140 choices; opening movie | 21 builtins without a case ([builtins.tsv](builtins.tsv)); see "Not from the exe yet" in [engine-notes.md](engine-notes.md) |
| この青空に約束を― (2006) | Aozora | no | 2026-12-01: all archives read | fixed-record tables, .ani sprites, other builtin ids |
| パルフェ (2005) | Parfait | no | 2026-12-01: all archives read | Table.pac `*Info.dat`, .bmp / .wav, other builtin ids |

## Platforms

| Platform | Builds | Runs | Notes |
|---|---|---|---|
| Windows x64 | `build.ps1` | yes (Debug and Release) | sound through NAudio WaveOut |
| Linux x64 | `build.ps1 -Linux` (core with g++ in WSL) | engine checked headless in WSL only | sound through libpulse-simple; no GUI test yet |
| Android arm64 / x86_64 | `build.ps1 -Android` | never run | sound through AudioTrack; game folder in /sdcard/OpenNeXAS/<game> |
