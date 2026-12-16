# Game compatibility

The state of every NeXAS game OpenNeXAS has been tried with. Update a game's row when something
changes (see [Updating](#updating) at the end).

| Status | Meaning |
|---|---|
| ✅ Plays through | Every scene was swept to its end (`tests\sweep.ps1`), with no builtin left unhandled |
| 🟢 Plays | Starts and its routes play, but not all of them were checked |
| 🟡 Starts | Boots to the title screen; the story was not tried yet |
| 🔧 In progress | The engine knows the game and runs its scripts headless, but the player does not open it yet |
| 🔴 Stops | Stops before the title screen |

## Games

- **Release**: the release OpenNeXAS was checked with.
- **VNDB**: the game's page, or that release's page (`r...`).
- **Generation**: the NeXAS generation the player reads the game as (`GameProfile::detect`; see
  [nexas-generations.md](nexas-generations.md) and [adding-a-game.md](adding-a-game.md),
  "Generations").

| Game | Japanese title | Release | VNDB | Generation | Status | Checked |
|---|---|---|---|---|---|---|
| Parfait ~Chocolat Second Brew~ Re-order | パルフェ ～ショコラ second brew～ Re-order | 2005-12-22 | [r1360](https://vndb.org/r1360) | Parfait | ✅ Plays through | 2026-12-16 |
| Kono Aozora ni Yakusoku o | この青空に約束を― | 2006-03-31 | [v182](https://vndb.org/v182) | Aozora | ✅ Plays through | 2026-12-16 |
| Maji de Watashi ni Koi Shinasai! (Ver1.01.0) | 真剣で私に恋しなさい！ | 2009-08-28 | [v1143](https://vndb.org/v1143) | Majikoi | ✅ Plays through | 2026-12-16 |
| Maji de Watashi ni Koishinasai! S (English patch) | 真剣で私に恋しなさい！Ｓ | 2012-01-27 | [v6245](https://vndb.org/v6245) | MajikoiS | 🔧 In progress | 2026-12-16 |

Other NeXAS games are not supported yet. Opening one shows what is missing. Try a game with
`tests\newgame.ps1 -Folder <game>` first ([adding-a-game.md](adding-a-game.md)).

## Details

### Parfait ~Chocolat Second Brew~ Re-order

- Sweep: 181/181 scenes end (18 ended, 163 left to another file), 39,306 lines.
- Builtins: 115/115 (`0x000..0x072`) handled.
- `nexas_api_test`: OK, 0 issues. Items drawn: Load 120, Config 233, Extras 113–262, Backlog 2.
- Read from the exe: a full function-by-function `Parfait.exe` audit (`P1`–`P10`, every item
  fixed). It covers:
  - `CTitle`: the background follows the local time, snow on day 25, intro and exit animations,
    SystemVoice;
  - `CSelectMap`: the diamond layout, the MapA/MapB Tuesday switch, `EventInfo.dat` conditions;
  - `CEventSheet` + `CEventSheetInfo`: 120 nodes and the 4-quarter `TabBar`;
  - `CDayEffect`: the 5-state machine, the 200×150 water ripple, the 20-piece frame;
  - `CExit` (`Exit.bmp`) and `CExtraMode`;
  - `ParfaitConfigScreen`: all switches, sliders, help tooltips and SystemVoice;
  - `CSaveMenu` / `CSaveInfo` (route names), `CBackLogManager`, all 6 bars;
  - the `0x01c` / `0x01d` ending effects (Cast, StaffTitle, StaffGiga, Staff, Ending01..06,
    Ribbon, Ending10, Snow, Piano);
  - every fade and transition (`0x020..0x03e`, including the rule crossfade and the wave);
  - BGM banks, loops and per-track factors.

  More in [nexas-generations.md](nexas-generations.md).

### Kono Aozora ni Yakusoku o

- Sweep: 175/175 scenes end, 45,008 lines.
- Builtins: every builtin the scripts call (199/199) is handled.
- `nexas_api_test`: OK, 0 issues. Items drawn: Load 531, Config 909, Extras 493–678, Backlog 306.
- Read from the exe: a full function-by-function `Aozora.exe` audit (`A1`–`A8`, every item fixed).
  It covers:
  - the 0x80-byte-cell `System.dat` and the fixed-record tables;
  - the screens: `AozoraSaveScreen`, `AozoraConfigScreen`, `AozoraBacklogScreen`,
    `AozoraExtrasScreen`, `AozoraEventChartScreen` (`EventSheet01/02.png`);
  - `CExit` (`Exit.png`), `CCheckWindow` (`01..06`), `CHelpChip` (9-slice), `CDayWindow`,
    `CInfoMessage`;
  - the bars, the instant menu (`0x894`) and the pinned state, which is saved;
  - BGM loop start, one-shot tracks and ducking;
  - all `@` text and input codes, drawn as the original draws them.

  More in [nexas-generations.md](nexas-generations.md).

### Maji de Watashi ni Koi Shinasai!

- Sweep: 210/210 scenes end (106 ended, 104 left to another file), 112,661 lines, 140 choices.
- The opening movie plays.
- Builtins: 0 unhandled ([builtins.tsv](builtins.tsv)).
- `nexas_api_test`: OK, 0 issues.
- Read from the exe:
  - the full `0x47bf20` world draw, with a second-pass audit (`K_world_draw`);
  - every `@` tag, ruby included;
  - ADPCM WAV;
  - `CBGMName`, `CDayWindow`, `PanicMode` (`PanicMode.bmp`), `CMouseCursor` (`Interface.spm`).

### Maji de Watashi ni Koishinasai! S

Checked with the English patch by Maji Translations installed (`Update2.pac`, `Update3.pac`).
The player does not open it yet: `GameProfile::playable()` stays false until the exe has been
read.

- Files: every archive checks out.
  - `arccheck`: 13/13 archives.
  - `oggcheck`: 34,455/34,455 files.
  - `datcheck`: 31 tables and 1,312 sprites.
  - `opcheck`: 264/264 scripts, no unknown opcode (61–66 added).
- What is in place: its own generation; the 740-column `System.dat`; the `Update*` override
  order; the S script container; `@v` voice tags.
- Headless runs:
  - the boot reaches the title, and the prologue plays 322/322 lines;
  - the sweep finishes 730 of 741 scenes (523 left to another file, 207 ended); the other 11
    loop in `y5_0000_0.bin`;
  - 48 builtins are still unhandled, plus the user functions `0x8000–0x8002` (Future Selection).
- Movies: `Movie\` 11/13 decode. `ED11` and `ED12` hit a >256 MiB `int` overflow in `Mpeg1Video`.
- Still to do, read from the exe through a memory dump:
  - UI layouts;
  - the remaining builtins;
  - the S save format;
  - `.nmv` drawing (all 248 containers parse; the JPEG and alpha pixels are not drawn yet);
  - `.mpg` playback from `Effect.pac`.

  More in [engine-notes.md](engine-notes.md), section "Majikoi S".

## Platforms

| Platform | Builds | Runs | Notes |
|---|---|---|---|
| Windows x64 | `build.ps1` (auto-detects VS / vcpkg) | yes (Debug and Release) | sound through NAudio WaveOut |
| Linux x64 | `build.ps1 -Linux` (CMake in WSL) / GitHub Actions | engine checked headless in WSL only | sound through libpulse-simple; no local WSL distro on current dev box |
| macOS arm64 / x64 | GitHub Actions (`.app`, ad-hoc signed, `tools/package-macos.sh`) | not yet runtime-tested | sound through SDL3 (`SdlAudioOutput.cs`); updates open the release page instead of replacing the app |
| Android arm64 / x86_64 | `build.ps1 -Android` / GitHub Actions (verified signed APK, 52.8 MB) | yes (testers' phones) | sound through AudioTrack; game folder in `/sdcard/OpenNeXAS/<game>` |

### Updates (from OpenShiina)

A release build checks GitHub for a newer release of `kagaminehaku/OpenNeXAS` once per run
(`src/OpenNeXAS.Player/UI/AppUpdater.cs`, through the library's dialog). *Settings > Storage >
Online* turns the check off.

- When it finds one, it shows the new version's notes with Update / Later / Skip this version.
- On Update it downloads the package for its platform. On Windows and Linux it puts it in place of
  the running program. On Android it hands the APK to the system installer (`AndroidUpdates.cs`,
  FileProvider, `REQUEST_INSTALL_PACKAGES`).
- Builds made by hand are `0.0.0-dev` (`Directory.Build.props`) and never check.

To build a release, run `.\build.ps1 -Configuration Release -Version X.Y.Z [-Linux] [-Android]`.
It stamps the version and writes these packages in `build\release\`:
- `OpenNeXAS-X.Y.Z-windows-x64.zip`;
- `-linux-x64.tar.gz` (a folder `OpenNeXAS/`);
- `-android.apk` (its version code is the build's hour).

The packages go on a GitHub release tagged `vX.Y.Z`, through `.github/workflows/release.yml`. That
workflow runs on `v*` tags or by hand (`workflow_dispatch`).

## Updating

After a change that can affect a game:

1. Run `tests\newgame.ps1 -Folder <game>`, or at least `tests\sweep.ps1` and `nexas_api_test`.
2. Update the game's row: its status, and the date in **Checked**.
3. Update its paragraph in [Details](#details): the sweep numbers, what was read from the exe, and
   what is still open.
4. When the builtins changed, regenerate [builtins.tsv](builtins.tsv) with `tests\builtins.ps1`.
