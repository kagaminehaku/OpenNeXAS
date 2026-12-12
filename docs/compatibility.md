# Compatibility

What plays, per game and per platform. Re-check a game with `tests\newgame.ps1 -Folder <game>`
([adding-a-game.md](adding-a-game.md)) and update its row.

## Games

| Game | Generation | Plays | Checked | Notes |
|---|---|---|---|---|
| マジこい！ (真剣で私に恋しなさい！ Ver1.01.0, 2009) | Majikoi | yes | 2026-12-12: sweep 210/210 scenes end (106 ended, 104 left to another file), 112,661 lines, 140 choices; opening movie; `nexas_api_test` OK (0 issues); Desktop Release built | 0 unhandled builtins ([builtins.tsv](builtins.tsv)); full `0x47bf20` world draw & second-pass audit (`K_world_draw`), `@` tags incl. ruby, ADPCM WAV, `CBGMName`, `CDayWindow`, `PanicMode` (`PanicMode.bmp`), `CMouseCursor` (`Interface.spm`) |
| この青空に約束を― (2006) | Aozora | yes | 2026-12-12: sweep 175/175 scenes end, 45,008 lines; 100% of script-called builtins (199/199) handled; `nexas_api_test` OK (0 issues; Load 530, Config 908, Extras 491–676, Backlog 311 items drawn) | 0x80B-cell `System.dat`, fixed-record tables, exe-audited `AozoraSaveScreen` / `AozoraConfigScreen` / `AozoraBacklogScreen` / `AozoraExtrasScreen` (incl. keyboard nav) / bars / `CHelpChip` (`0x061`/`0x062`), full `Aozora.exe` text/input audit (`@t`/`@h`/`@o`/`@s`/`@i`/`@f`/`@g`/`@r` group 6, kinsoku/hanging indent, 8-way `[0xa8692c]` shadow, `CMessageLine`, `MessageIcon.ani` anim 2/3, `CFace` border) ([nexas-generations.md](nexas-generations.md)) |
| パルフェ ～ショコラ second brew～ Re-order (2005) | Parfait | yes | 2026-12-12: sweep 181/181 scenes end, 81,726 lines; 115/115 builtins (`0x000..0x072`) handled; `nexas_api_test` OK (0 issues; Title BGM peak 0.879, Load 119, Config 222, Extras 112–261 items drawn) | Full `Parfait.exe` audit (`P1`–`P3`): authentic `CTitle`, `CSelectMap`, `CDayEffect`, `CExtraMode`, `ParfaitConfigScreen`, `CSaveBar`/`CSaveMenu`/`CSaveInfo`, `CBackLogManager` (+ keyboard nav), `CControlBar`/`CAutoModeBar`, `CheckWindow1..4.bmp`, `0x01c`/`0x01d` Staff/Cast/Ending10/Snow/Piano + save state, 20×30 font/wrap/4-diagonal shadow, `@t`/`@p`/`@h`/`@f`/`@s`/`@i`/`@n`/`@g`/`@o`, bg modes 9/10/11, exe audio levels ([nexas-generations.md](nexas-generations.md)) |

## Platforms

| Platform | Builds | Runs | Notes |
|---|---|---|---|
| Windows x64 | `build.ps1` (auto-detects VS / vcpkg) | yes (Debug and Release) | sound through NAudio WaveOut |
| Linux x64 | `build.ps1 -Linux` (CMake in WSL) / GitHub Actions | engine checked headless in WSL only | sound through libpulse-simple; no local WSL distro on current dev box |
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
