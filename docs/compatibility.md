# Compatibility

What plays, per game and per platform. Re-check a game with `tests\newgame.ps1 -Folder <game>`
([adding-a-game.md](adding-a-game.md)) and update its row.

## Games

| Game | Generation | Plays | Checked | Notes |
|---|---|---|---|---|
| マジこい！ (真剣で私に恋しなさい！ Ver1.01.0, 2009) | Majikoi | yes | 2026-12-05: sweep 210/210 scenes end (106 ended, 104 left to another file), 112,661 lines, 140 choices; opening movie; `nexas_api_test` OK; single-file EXE verified | 0 unhandled builtins ([builtins.tsv](builtins.tsv)); full `@` tags incl. ruby, ADPCM WAV, `CBGMName`, `CDayWindow`, `PanicMode` (`PanicMode.bmp`), `CMouseCursor` (`Interface.spm`) |
| この青空に約束を― (2006) | Aozora | yes | 2026-12-05: sweep 175/175 scenes end, 45,008 lines; 100% of script-called builtins (199/199) handled; `nexas_api_test` OK (Load 339, Config 298, Extras 277–310, Backlog 254 items drawn) | 0x80B-cell `System.dat`, fixed-record tables, `.ani` UI synthesis (`SelectMenu.ani`, `DayWindow.ani`, `TitleBar.ani`, `ScrollBar.ani`, `BackLog.ani`, `SaveMenu.ani`, `CheckWindow01..06.png`, `TabBar.ani`), interactive `LegacyConfigScreen` / `Save/Load` tabs / `Extras` mode & sound bars / `ControlBar` & `SaveBar`, `Mouse.ani`, `Fake.bmp`, `Bgm2`, `@h` live stand swap ([nexas-generations.md](nexas-generations.md)) |
| パルフェ ～ショコラ second brew～ Re-order (2005) | Parfait | yes | 2026-12-05: sweep 181/181 scenes end, 81,726 lines; 115/115 builtins (`0x000..0x072`) handled; `nexas_api_test` OK (Title BGM peak 0.879, Load 83, Config 45, Extras 23–56 items drawn); visually verified `ParfaitTitleScreen` | Authentic `CTitle` (`TitleBG01/02`, `TitleSnow.ani`, 8-piece `TitleLine01..08`, `TitleLogo`, `Copyright` shadow, `TitleMenu.ani` + `TitleSubMenu.ani` + `TitlePac`, BGM row 5), `CSelectMap` (`SelectMapA/B/Name/Icon/Title.ani`), `CDayEffect` (`DayEffectBG/Frame/Stand/Name`), `0x01c`/`0x01d` Staff/Cast/Ending overlays, `DayWindow.ani`, `SelectMenu.ani`, `CheckWindow1..4.bmp`, interactive `LegacyConfigScreen` / `Save/Load` tabs / `Extras` bars / `ControlBar` & `SaveBar` ([nexas-generations.md](nexas-generations.md)) |

## Platforms

| Platform | Builds | Runs | Notes |
|---|---|---|---|
| Windows x64 | `build.ps1` | yes (Debug and Release) | sound through NAudio WaveOut |
| Linux x64 | `build.ps1 -Linux` (core with g++ in WSL) | engine checked headless in WSL only | sound through libpulse-simple; no GUI test yet |
| Android arm64 / x86_64 | `build.ps1 -Android` | never run | sound through AudioTrack; game folder in /sdcard/OpenNeXAS/<game> |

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
release tagged `vX.Y.Z`. There is no release workflow yet.
