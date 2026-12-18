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
| Maji de Watashi ni Koishinasai! S (English patch) | 真剣で私に恋しなさい！Ｓ | 2012-01-27 | [v6245](https://vndb.org/v6245) | MajikoiS | 🟢 Plays | 2026-12-17 |
| Maji de Watashi ni Koishinasai! A-1 (Package Edition) | 真剣で私に恋しなさい！Ａ－１ | 2016-12-22 | [v20598](https://vndb.org/v20598) | MajikoiA | 🟢 Plays | 2026-12-18 |
| Maji de Watashi ni Koishinasai! A-2 (Package Edition) | 真剣で私に恋しなさい！Ａ－２ | 2016-12-22 | [v20599](https://vndb.org/v20599) | MajikoiA | 🟢 Plays | 2026-12-18 |
| Maji de Watashi ni Koishinasai! A-3 (Package Edition) | 真剣で私に恋しなさい！Ａ－３ | 2016-12-22 | [v20600](https://vndb.org/v20600) | MajikoiA | 🟢 Plays | 2026-12-18 |
| Maji de Watashi ni Koishinasai! A-4 (Package Edition) | 真剣で私に恋しなさい！Ａ－４ | 2016-12-22 | [v20601](https://vndb.org/v20601) | MajikoiA | 🟢 Plays | 2026-12-18 |
| Maji de Watashi ni Koishinasai! A-5 (Package Edition) | 真剣で私に恋しなさい！Ａ－５ | 2016-12-22 | [v20602](https://vndb.org/v20602) | MajikoiA | 🟢 Plays | 2026-12-18 |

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
**Playable (`GameProfile::playable() == true`)** — every engine subsystem was verified against an
memory dump of `まじこいＳ.exe` (Phase B, Tasks B0–B8); live visual/sound polish by a
human player is the only step left before promoting to ✅ Plays through.

- Files: every archive checks out (`arccheck` 13/13, `oggcheck` 34,455/34,455, `datcheck` 31 tables
  and 1,312 sprites, `opcheck` 264/264 scripts, `nmvcheck` 248/248 files / 7,656/7,656 frames).
- Builtins & VM:
  - 67-opcode VM (`0..66`, including `61 IntToStr`, `62 ReturnValue`, `63–65 JumpAbs*`, `66 StrToInt`),
    string variables, `__GLOBAL.bin` globals (`bit 30`), and user functions `0x8000–0x8002` (Future Selection).
  - **172/172** script-called IDs verified from `まじこいＳ.exe` (`0` unhandled builtins across 631,259 calls).
- Sweep: 730/741 scenes finish (`523 left`, `207 ended`, **0 unhandled builtins**); the other 11
  (`y5_0000_0.bin #11..#21`) are the interactive Staff Comments Room where `--sweep` always picks
  choice 0 ("Choose another staff member") instead of choice 1 ("Return to title").
- Media:
  - Movies: **37/37** decode cleanly (`Movie\` 13/13 incl. >256 MiB `ED11.mpg` & `ED12.mpg`, plus
    `Effect.pac` 24/24 PS and raw ES clips, archive-first playback).
  - `.nmv` overlay animations: **248/248** files (**7,656/7,656** frames) across all 4 variants
    `(0,4)`, `(3,3)`, `(3,4)`, `(4,4)` decoded by the standalone baseline JPEG decoder and verified
    against `.NET System.Drawing`.
- Saves & UI:
  - JSON save/restore persists `StrVars`, `GlobalIntVars`, `GlobalStrVars`, `InitializedPrograms`,
    and `UserCalls`; verified end-to-end on `a1_0500_0.bin` (exact state + 25-line continuation parity).
  - `nexas_api_test`: OK (`EXIT=0`, `Issues: 0`). Items drawn: Load 535, Config 394, Extras 70–97, Backlog 17.
  - Headless full-flow check passes cleanly: Boot (`System.bin #0`) → Birthday input + confirm → Title →
    Start → Prologue (`A1_0500_0.bin`, 322 lines) → Future Selection (`System.bin #21`, `0x8000–0x8002`) →
    route script (`B1_0900_0.bin`), plus Backlog (split `CBackLogVoice` + `CBackLog`), Save/Load, Config
    (4 pages, 12 colour groups, 76 voice switches), and Extras 0–3.

  More in [engine-notes.md](engine-notes.md), section "Majikoi S".

### Maji de Watashi ni Koishinasai! A (A-1 to A-5, Package Edition)

Checked with the 2016 5-in-1 Japanese Package Edition (`真剣で私に恋しなさい！Ａ`, unpatched; executables built `2015-11-24`).
**Playable (`GameProfile::playable() == true`)** — all five parts are detected and listed separately in the library with isolated save/settings directories (`MAJIKOI_A1` … `MAJIKOI_A5`), and every VM opcode, script-called builtin, `PackList.dat` archive rule, `System.dat` column, per-part save format, and UI screen was verified against memory dumps of `まじこいＡ－１/２/４/５.exe`; live visual/sound checks by a human player (and `CStand` eye-blink / `CLipsynch` mouth animation, left unimplemented so stands remain static) remain before promoting to ✅ Plays through.

- Files: all 23 `.pac` archives check out (`arccheck` 23/23, `datcheck` 27 tables and 1,826 sprites per part, `opcheck` 492/492 scripts across `Script1..5.pac`, `oggcheck` 57,066/57,066 `.ogg` files across `Voice1..5.pac` + `Bgm.pac` + `Se.pac`, `nmvcheck` 434/434 `.nmv` files / 12,191/12,191 frames in `Effect.pac`, `movie --entry` 26/26 `.mpg` clips in `Effect.pac`), mounted first-wins in `PackList.dat` row order with `"Config"` aliased to `まじこいＡ－<n>.pac` (`EXE A-1 0x59bc80`).
- Builtins & VM:
  - 69-opcode VM (`EXE A-1 0x591270`: `0..46` as Majikoi S, `47` unsigned `>>`, `48..57` `AddVar..ShlVar`, `58` unsigned `>>=`, `63..68` `IntToStr`, `ReturnValue`, `JumpAbs*`, `StrToInt`).
  - **181/181** script-called builtin IDs verified from the 451-case dispatcher (`EXE A-1 0x49cc50`, **0 unhandled builtins** across 1,488,222 call sites), including `0x13c` continuous layer spin, `0x145` vertical column-slice raster, `0x149` layer afterimage, `0x17a..0x187` `Sakura.spm` particles, `0x19a` immediate BGM stop, `0x19d` `GetCurrentBgm`, and `0x050`/`0x051` Event Mode multi-event playlist queries.
- Headless sweeps (`-Waits 50000`, 1,463 scenes across all 5 parts, **0 unhandled builtins**):
  - **A-1**: 296/296 scenes finish (`256 left`, `40 ended`, 0 loops), 41,521 lines, 84 choices.
  - **A-2**: 290/290 scenes finish (`250 left`, `40 ended`, 0 loops), 34,547 lines, 61 choices.
  - **A-3**: 257/257 scenes finish (`215 left`, `42 ended`, 0 loops), 33,489 lines, 72 choices.
  - **A-4**: 152/164 scenes finish (`122 left`, `30 ended`), 546,085 lines, 11,572 choices; the other 12 (`x4_0000_0.bin #1, #200, #2..#7, #17..#19, #201`) are standalone tutorial choice-0 (`聞いていく`) replay cycles.
  - **A-5**: 445/456 scenes finish (`412 left`, `33 ended`), 503,241 lines, 14,384 choices; the other 11 (`x5_0000_0.bin #1, #101, #2..#7, #17..#19`) are standalone tutorial choice-0 (`聞いていく` / `サービスをうけいていく`) replay cycles.
- Saves & UI:
  - Per-part save/restore (`<save_root>/MAJIKOI_A1..A5`) verified against `CSaveData` (`EXE A-1 0x476900, 0x47b060, 0x47e260`) with exact restored frame + 25-line continuation parity across all 5 parts.
  - `nexas_api_test --part` (`EXIT=0`, `Issues: 0` on all 5 parts), Items drawn:
    - **A-1**: Load 527, Config 397, Extras 76–99 (`94, 79, 99, 76`), Save bar 11, Backlog 9 (in-story probe: Save/Load 533, Config 400, Backlog 118, Extras `96, 107, 101, 338`).
    - **A-2**: Load 527, Config 405, Extras 75–99 (`99, 76, 97, 75`), Save bar 11, Backlog 9 (in-story probe: Save/Load 535, Config 409, Backlog 114, Extras `101, 104, 99, 337`).
    - **A-3**: Load 527, Config 407, Extras 72–101 (`94, 79, 101, 72`), Save bar 11, Backlog 9 (in-story probe: Save/Load 534, Config 410, Backlog 106, Extras `95, 106, 102, 333`).
    - **A-4**: Load 527, Config 399, Extras 78–101 (`99, 79, 101, 78`), Save bar 11, Backlog 9 (in-story probe: Save/Load 530, Config 399, Backlog 117, Extras `97, 103, 99, 336`).
    - **A-5**: Load 527, Config 401, Extras 67–109 (`88, 76, 109, 67`), Save bar 11, Backlog 9 (in-story probe: Save/Load 527, Config 398, Backlog 114, Extras `84, 97, 104, 322`).

  More in [engine-notes.md](engine-notes.md), section "Majikoi A".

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
