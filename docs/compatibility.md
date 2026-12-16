# Compatibility

What plays, per game and per platform. Re-check a game with `tests\newgame.ps1 -Folder <game>`
([adding-a-game.md](adding-a-game.md)) and update its row.

## Games

| Game | Generation | Plays | Checked | Notes |
|---|---|---|---|---|
| マジこい！ (真剣で私に恋しなさい！ Ver1.01.0, 2009) | Majikoi | yes | 2026-12-13: sweep 210/210 scenes end (106 ended, 104 left to another file), 112,661 lines, 140 choices; opening movie; `nexas_api_test` OK (0 issues); Desktop Release built | 0 unhandled builtins ([builtins.tsv](builtins.tsv)); full `0x47bf20` world draw & second-pass audit (`K_world_draw`), `@` tags incl. ruby, ADPCM WAV, `CBGMName`, `CDayWindow`, `PanicMode` (`PanicMode.bmp`), `CMouseCursor` (`Interface.spm`) |
| この青空に約束を― (2006) | Aozora | yes | 2026-12-13: sweep 175/175 scenes end, 45,008 lines; 100% of script-called builtins (199/199) handled; `nexas_api_test` OK (0 issues; Load 531, Config 909, Extras 493–678, Backlog 306 items drawn); Desktop Release built | Full function-by-function `Aozora.exe` audit (`A1`–`A8`, all items fixed): 0x80B-cell `System.dat`, fixed-record tables, exe-accurate `AozoraSaveScreen` / `AozoraConfigScreen` / `AozoraBacklogScreen` / `AozoraExtrasScreen` / `AozoraEventChartScreen` (`EventSheet01/02.png`), `CExit` (`Exit.png`), `CCheckWindow` (`01..06`), `CHelpChip` 9-slice, `CDayWindow`, `CInfoMessage`, bars + instant menu (`0x894`) + pin persistence, BGM loop-start/one-shot & ducking, full `@` text/input & rendering parity ([nexas-generations.md](nexas-generations.md)) |
| パルフェ ～ショコラ second brew～ Re-order (2005) | Parfait | yes | 2026-12-13: sweep 181/181 scenes end, 39,306 lines; 115/115 builtins (`0x000..0x072`) handled; `nexas_api_test` OK (0 issues; Load 120, Config 233, Extras 113–262, Backlog 2 items drawn); Desktop Release built | Full function-by-function `Parfait.exe` audit (`P1`–`P10`, all items fixed): authentic `CTitle` (local-time BG + day-25 snow + intro/exit anims + SystemVoice), `CSelectMap` (diamond layout, MapA/MapB Tuesday switch, `EventInfo.dat` conditions), `CEventSheet` + `CEventSheetInfo` (120 nodes + 4-quarter `TabBar`), `CDayEffect` (5-state machine + 200×150 water ripple + 20-piece frame), `CExit` (`Exit.bmp`), `CExtraMode`, `ParfaitConfigScreen` (all switches, sliders, help tooltips & SystemVoice), `CSaveMenu`/`CSaveInfo` (route names), `CBackLogManager`, all 6 bars, `0x01c`/`0x01d` ending effects (Cast/StaffTitle/StaffGiga/Staff/Ending01..06/Ribbon/Ending10/Snow/Piano), all fades/transitions (`0x020..0x03e` incl. rule crossfade & wave), BGM banks/loops/track factors ([nexas-generations.md](nexas-generations.md)) |
| 真剣で私に恋しなさい！Ｓ (Majikoi S, 2012) | MajikoiS | no *(Phase A headless VM only)* | 2026-12-16: `arccheck` 13/13 OK, `oggcheck` 34,455/34,455 OK, `datcheck` 31 tables + 1,312 sprites OK, `opcheck` 264/264 scripts (0 unknown ops); headless boot reaches title & prologue plays 322/322 lines; sweep 730/741 scenes finish (523 left, 207 ended, 11 loop in `y5_0000_0.bin`); `Movie\` 11/13 decode (`ED11`/`ED12` hit >256 MiB `int` overflow in `Mpeg1Video`) | `playable()` kept `false` pending Phase B (unpacked `まじこいＳ.exe` for Ghidra): UI layouts, 48 remaining builtins + `0x8000–0x8002` user funcs, S save format, `.nmv` JPEG/alpha pixel rendering (248/248 container-verified), and `Effect.pac` `.mpg` playback ([engine-notes.md](engine-notes.md)) |

## Platforms

| Platform | Builds | Runs | Notes |
|---|---|---|---|
| Windows x64 | `build.ps1` (auto-detects VS / vcpkg) | yes (Debug and Release) | sound through NAudio WaveOut |
| Linux x64 | `build.ps1 -Linux` (CMake in WSL) / GitHub Actions | engine checked headless in WSL only | sound through libpulse-simple; no local WSL distro on current dev box |
| macOS arm64 / x64 | GitHub Actions (`.app`, ad-hoc signed, `tools/package-macos.sh`) | not yet runtime-tested | sound through SDL3 (`SdlAudioOutput.cs`); updates open the release page instead of replacing the app |
| Android arm64 / x86_64 | `build.ps1 -Android` / GitHub Actions (verified signed APK, 52.8 MB) | not yet runtime-tested | sound through AudioTrack; game folder in `/sdcard/OpenNeXAS/<game>` |

### Updates (from OpenShiina)

A release build looks on GitHub once a run for a newer release of `kagaminehaku/OpenNeXAS`
(`src/OpenNeXAS.Player/UI/AppUpdater.cs`, the library's dialog; Settings > Storage > Online turns it
off): it offers the new version's notes, Update / Later / Skip this version, downloads the package
for its platform and puts it in place of the running program (Windows, Linux), or hands the APK to
Android's installer (`AndroidUpdates.cs`, FileProvider, `REQUEST_INSTALL_PACKAGES`). Builds made by
hand are `0.0.0-dev` (`Directory.Build.props`) and never look. A release is built with
`.\build.ps1 -Configuration Release -Version X.Y.Z [-Linux] [-Android]`, which stamps the version
and writes `build\release\OpenNeXAS-X.Y.Z-windows-x64.zip`, `-linux-x64.tar.gz` (a folder
`OpenNeXAS/`) and `-android.apk` (version code: the build's hour); those files go on a GitHub
release tagged `vX.Y.Z` via `.github/workflows/release.yml` (triggered on `v*` tags or `workflow_dispatch`).
