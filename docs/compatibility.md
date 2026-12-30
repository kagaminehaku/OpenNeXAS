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

- **Language**: the language of the copy that was tried, read from its story and menus. Other editions and translations of the
  same game may behave differently.
- **Release**: the release OpenNeXAS was checked with.
- **VNDB**: the game's page, or that release's page (`r...`).
- **Generation**: the NeXAS generation the player reads the game as (`GameProfile::detect`; see
  [nexas-generations.md](nexas-generations.md) and [adding-a-game.md](adding-a-game.md),
  "Generations").

| Game | Japanese title | Language | Release | VNDB | Generation | Status | Checked |
|---|---|---|---|---|---|---|---|
| Parfait ~Chocolat Second Brew~ Re-order | パルフェ ～ショコラ second brew～ Re-order | Japanese | 2005-12-22 | [r1360](https://vndb.org/r1360) | Parfait | ✅ Plays through | 2026-12-16 |
| Kono Aozora ni Yakusoku o | この青空に約束を― | Japanese | 2006-03-31 | [v182](https://vndb.org/v182) | Aozora | ✅ Plays through | 2026-12-16 |
| Maji de Watashi ni Koi Shinasai! (Ver1.01.0) | 真剣で私に恋しなさい！ | Japanese | 2009-08-28 | [v1143](https://vndb.org/v1143) | Majikoi | ✅ Plays through | 2026-12-16 |
| Majikoi! Love Me Seriously! (English, Ver0.9.0e) | 真剣で私に恋しなさい！ | English (official) | 2020-12-25 | [r64729](https://vndb.org/r64729) | Majikoi | 🟢 Plays | 2026-12-23 |
| Maji de Watashi ni Koishinasai! S (English patch) | 真剣で私に恋しなさい！Ｓ | English (fan patch) | 2012-01-27 | [v6245](https://vndb.org/v6245) | MajikoiS | 🟢 Plays | 2026-12-17 |
| Maji de Watashi ni Koishinasai! A-1 (sold alone) | 真剣で私に恋しなさい！Ａ－１ | Japanese; also with the English and the Spanish fan patch | 2013 | [r20967](https://vndb.org/r20967) | MajikoiA | 🟢 Plays | 2026-12-22 |
| Maji de Watashi ni Koishinasai! A-2 (sold alone) | 真剣で私に恋しなさい！Ａ－２ | English (fan patch) | 2013 | [r25327](https://vndb.org/r25327) | MajikoiA | 🟢 Plays | 2026-12-22 |
| Maji de Watashi ni Koishinasai! A-3 (sold alone) | 真剣で私に恋しなさい！Ａ－３ | Japanese | 2014 | [r25328](https://vndb.org/r25328) | MajikoiA | 🟢 Plays | 2026-12-22 |
| Maji de Watashi ni Koishinasai! A-4 (sold alone) | 真剣で私に恋しなさい！Ａ－４ | Japanese | 2014 | [r27809](https://vndb.org/r27809) | MajikoiA | 🟢 Plays | 2026-12-22 |
| Maji de Watashi ni Koishinasai! A-5 (sold alone) | 真剣で私に恋しなさい！Ａ－５ | Japanese | 2016 | [r27810](https://vndb.org/r27810) | MajikoiA | 🟢 Plays | 2026-12-22 |
| Maji de Watashi ni Koishinasai!! SPARK | 真剣で私に恋しなさい！番外編 ―ＳＰＡＲＫ！― | Japanese | 2016 | [r48097](https://vndb.org/r48097) | MajikoiA | 🟢 Plays | 2026-12-22 |
| Maji de Watashi ni Koishinasai! A Plus Disk | 真剣で私に恋しなさい！Ａ プラスディスク | Japanese | 2016-12-22 | [v20604](https://vndb.org/v20604) | MajikoiA | 🟢 Plays | 2026-12-23 |
| Parfait Remake | パルフェリメイク | Japanese | 2021 | [r90428](https://vndb.org/r90428) | MajikoiA | 🟡 Playable; some settings do nothing yet | 2026-12-28 |
| Oni Ama | おにあま | Japanese | 2019 | — | MajikoiA | 🟢 Plays | 2026-12-28 |
| Keiken Zero na Classmate | 経験ゼロなクラスメイト | Japanese | 2021 | — | MajikoiA | 🟢 Plays | 2026-12-28 |
| Tonari ni Kanojo no Iru Shiawase: summer | — | Japanese | 2022 | — | MajikoiA | 🟢 Plays | 2026-12-28 |
| Ai Kiss FD: Nanase After | アイキスFD 七瀬アフター | Japanese | 2022 | — | MajikoiA | 🟢 Plays | 2026-12-28 |
| Girls Frantic Clan | ガールズフランティッククラン | Japanese | 2022 | — | MajikoiA | 🟢 Plays | 2026-12-28 |
| Aquarium | — | English and Japanese (both in the game) | 2023 | — | MajikoiA | 🟢 Plays | 2026-12-28 |
| Amaekata wa Kanojo Nari ni | — | Chinese (fan patch) | 2016 | — | MajikoiA | 🟢 Plays | 2026-12-28 |
| Platinum | プラチナ | Japanese | 2001 | — | Parfait (its own scripts and screens) | 🟢 Plays | 2026-12-28 |
| BALDR FORCE EXE | バルドフォース エグゼ | Japanese | 2003 | — | Parfait (its own scripts and screens) | 🟡 Plays with its fights and weapons; no survival or hell mode | 2026-12-30 |
| Fossette -Café au Le Ciel Bleu- | フォセット | Japanese; also with the Chinese fan patch | 2006 | — | Aozora / Majikoi | 🟢 Plays | 2026-12-28 |
| Sakaagari Hurricane | さかあがりハリケーン | Japanese; also with the Chinese fan patch | 2008 | — | Majikoi | 🟢 Plays | 2026-12-28 |
| BALDR SKY ZERO EXTREME | BALDR SKY ZERO EXTREME | Japanese | 2013 | — | Majikoi S | 🟢 Plays | 2026-12-28 |
| Material Brave | マテリアルブレイブ | Japanese | 2012 | — | Majikoi S | 🟡 Story plays, exploring and battles are passed over | 2026-12-28 |
| BALDR SKY Dive1 "Lost Memory" (2009) | BALDR SKY Dive1 “Lost Memory” | Japanese | 2009-03-27 | [r2540](https://vndb.org/r2540) | Majikoi | 🟡 Story with its fights and equipment, survival and training play | 2026-12-29 |
| BALDR SKY Dive2 "RECORDARE" (2009) | BALDR SKY Dive2 “RECORDARE” | Japanese story, Chinese menus (fan patch) | 2009-11-27 | [r3727](https://vndb.org/r3727) | Majikoi | 🟡 Story with its fights and equipment, survival and training play | 2026-12-29 |
| BALDR SKY DiveX "DREAM WORLD" | BALDR SKY DiveX “DREAM WORLD” | Japanese story, Chinese menus (fan patch) | 2010 | — | Majikoi | 🟡 Stories, fights, survival, Hell mode and training play; no BaldrQuest, tournament or shop | 2026-12-29 |
| BALDR SKY Core Defender | バルドスカイ コアディフェンダー | Japanese | 2010 | — | Majikoi | 🟡 Story plays, the stages are passed over | 2026-12-28 |
| BALDR SKY (Steam, Dive1+Dive2) | BALDR SKY | Not noted (the release has English and Chinese) | 2019-12-20 | [v1913](https://vndb.org/v1913) | Majikoi | 🟡 Starts | 2026-12-20 |
| Maji de Watashi ni Koishinasai! A-1 (Package Edition) | 真剣で私に恋しなさい！Ａ－１ | Japanese | 2016-12-22 | [v20598](https://vndb.org/v20598) | MajikoiA | 🟢 Plays | 2026-12-18 |
| Maji de Watashi ni Koishinasai! A-2 (Package Edition) | 真剣で私に恋しなさい！Ａ－２ | Japanese | 2016-12-22 | [v20599](https://vndb.org/v20599) | MajikoiA | 🟢 Plays | 2026-12-18 |
| Maji de Watashi ni Koishinasai! A-3 (Package Edition) | 真剣で私に恋しなさい！Ａ－３ | Japanese | 2016-12-22 | [v20600](https://vndb.org/v20600) | MajikoiA | 🟢 Plays | 2026-12-18 |
| Maji de Watashi ni Koishinasai! A-4 (Package Edition) | 真剣で私に恋しなさい！Ａ－４ | Japanese | 2016-12-22 | [v20601](https://vndb.org/v20601) | MajikoiA | 🟢 Plays | 2026-12-18 |
| Maji de Watashi ni Koishinasai! A-5 (Package Edition) | 真剣で私に恋しなさい！Ａ－５ | Japanese | 2016-12-22 | [v20602](https://vndb.org/v20602) | MajikoiA | 🟢 Plays | 2026-12-18 |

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

### Majikoi! Love Me Seriously!

The first Majikoi in English: the same program with its texts translated ([engine-notes.md](engine-notes.md), "The English
まじこい.exe"). Checked headless; the pictures still need a player's eye.

- Sweep: 210/210 scenes end (106 ended, 104 left to another file), 112,650 lines, 140 choices. `support`: 0 issues.
- All 56,924 `.ogg` files decode. Save and load come back to the same line.
- The font in the game's folder (`MotoyaLMaruM.ttf`) is used as it is; it does not have to be installed.
- **Keep `Majikoi.exe`** in the folder: the info lines, the key names and the save list's texts are read from it. Without it
  they are Japanese.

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

### BALDR SKY Dive1 and Dive2 (the editions of 2009)

Checked with both games as sold in 2009 (`BaldrSky.exe` of 2009-03-12 and 2009-11-10), Dive1 in a folder inside Dive2's. The
Steam release is the next section; nothing here changes it. Checked headless: pictures and sound need a player's eye and ear.

- Dive1 shows the battle scenes of its story (the arena, the mechs that walk, shoot, hit and fall, the camera that goes with
  them), and **its fights are played**: the arrows to run, Z, X and C for the weapons, V to dash at the enemy and with an arrow to
  boost that way (the buttons of the settings), heat, combos, allies, waves, talk during a fight, and GAME OVER with RETRY. Every scene with a fight was played by a script that presses keys: fights are won, lost and tried again without a stop.
  How it feels under the hands, and the sound, need a player.
- **Between the fights** there are the setup (equipment with its twenty sets, development of new weapons, plug-ins), the window for
  what the story gives, and the window that tells how a fight went. Weapons get experience, levels and less heat with use, points
  (フォース) buy weapons and plug-ins, and all of it is kept with a saved game. A save from before this has the first weapons and the
  plug-ins that a hero of the first chapters has. ESC or the right button stops a fight: again, change the equipment, load, title.
  The setup is laid out by hand with the game's own pictures; the original has the same parts in windows that slide in.
  Of the plug-ins that show something in a fight only those of the main gauges, the names, the points and the combo do so.
- **The survival mode** starts from the title with the equipment of a saved game: one stage after another, each with its arena, its
  music and its enemies, the hero's strength as it was after the last one. The pause has RETIRE there; at the end the best three
  results are shown. A script that presses keys fought 290 fights of it in Dive1 and 285 in Dive2 without a stop.
- **The training** (チュートリアル): the menu with all its chapters (22 in Dive1, 26 in Dive2), each done chapter marked, one going on into
  the next; what is shown in them costs heat and strength as in a fight. ESC or the right button opens the menu again. All
  chapters can be chosen from the start. All were clicked through to their end.
- The dive into the net only gets light, without its tunnel.
- **Dive2 has its battle scenes and its fights too**, on the same code. The doors, boxes and cores of an arena stand in the way and can
  be broken in both games, some fights have a clock, and the bombs, the goals and the enemies that flee are there. A script that
  presses keys played every scene of Dive2 with a fight, with the hero's hits made stronger: most chapters go on into the next one;
  where it did not finish, it did not find its way round a building or was too weak.
- The 36 scenes of Dive1 with a battle in them were run to their end or their next choice without a stop.
- Dive1: all 143 scenes run (54,355 lines, 14 choices); Dive2: all 198 (84,017 lines, 22 choices). Neither has an unknown
  opcode or text code. `nexas_tools support` still lists 18 / 61 builtins without a case, most of them the battles'.
- Drawn since 2026-12-31: the faces in the windows of a call, the lines that jump and the waves of the picture on the way into the net,
  the blur, noise and trail of single pictures, white mosaic, a voice that goes on in a loop, how often each chapter was finished. Seen
  as single pictures, not next to the original. Still missing in the story: the card with a chapter's title, the one at its
  end, and the sign of a call (`0x1ac`, `0x1ad`, `0x1ae`).
- Played from the boot script on the player core with skip on, in both: the first route to its end, the clear data saved from the
  menu the script opens, loaded, and on into the second route.
- Title, config (all pages), save list and confirmation window of Dive1 use its own pictures and rows.
- **Dive2 needs Dive1** for the first half: its pictures and voices (114 backgrounds and 15,290 voice files of what the scenes ask
  for are only there) and the routes themselves. Put Dive1's folder inside Dive2's or beside it, under any name; the title
  then reads DIVE2+DIVE1. Without it the game starts with a later route, as the original does.
- Dive1's saves cannot be taken over into Dive2: they name places in Dive1's scripts. The first half can be played in Dive2.
- One voice file the scripts name (`19900084`) is in neither game.
- The Chinese patch V1.01 keeps its text in its own program: with it the menus are Chinese (`Update.pac`) and the story Japanese.

More in [engine-notes.md](engine-notes.md), section "BALDR SKY, the editions of 2009".

### BALDR SKY (Steam, Dive1+Dive2)

Checked with the Steam release (`BALDRSKYDIVE2` v1.06, `BaldrSky.exe` built 2010-02-26;
`Dive1/BaldrSky.exe` built 2009-05-29 used for exe verification) on macOS arm64.

- Files: `arccheck` 14/14 archives ok, `datcheck` 508 tables and 1,445/1,445 sprites ok (including
  `SPM VER-2.00` hitbox bitmasks verified from `Dive1/BaldrSky.exe` `0x6b65f1..0x6b667e`), `opcheck`
  215/215 scripts loaded with all opcodes `0–59` known, `oggcheck` 44,800/44,803 ok (3 files have a
  stream granule/sample count mismatch).
- Profile & UI: 496-column `System.dat` (omitting Majikoi 1's cols `69–70`, shifting `ReplayMode.bin..end`
  by `-2`) and Baldr Sky `Button.dat` row mapping (`ControlBar` at row 60, `SaveTabBar` at 99,
  `SoundBar..ConfirmWindow` at `568..586`).
- Fresh BALDR SKY settings default window opacity to 0.5 unless an explicit `WindowOpacity`
  value is saved (`ec11662`): Dive1 default routine `0x58d7e0` sets row-150 `[0x833d00]` to
  32 at `0x58d913`, then 16 at `0x58dbbe` (16/32); other generations keep 1.0.
- Return to title uses `System.dat` columns 67/68 (`System.bin #1`, Dive1
  `0x5ea516..0x5ea524`). The player loads the bundled TrueType face from the active folder
  using column 13 (`0x58d803..0x58d81e`, `0x61a9ed..0x61aa23`), with system fallback for
  missing glyphs. An offscreen macOS reopen test resolved the custom face and mixed-script text.
- `tests/baldr_sweep.py` combined integration (10,000 waits per entry): 192 entries (73
  ended, 119 left), 78,684 messages, 20 choices, 146,556 waits (+4 SE, +17,091 indexed
  polling, +113 mask) and 192 reloads. Baseline `46f4fb2` was 99 ended/93 left and 146,477
  waits; noise-only was 73/119 and 146,551 (+74 net); shake added +5 → 146,556. The 26
  classification changes come from the restored `0x111` wait after a depth-zero file change
  triggering the `nexas_run.cpp` boundary stop earlier; all 192 entries had 0 per-entry
  message/choice count differences. This is not proof of full playthrough and needs no
  runner edit. No start failures, crashes, timeouts or exhausted wait budgets. Each entry
  starts independently and takes the first option; this does not establish complete route
  progression.
- `--saves`: 192/192 first-message saves restored the same program, text and background row
  after advancing. This exercises the engine API separately from the interactive save screen.
- Media baseline: 706/706 background rows and 15/15 transition masks resolved (Dive1
  `0x6095e9..0x609600` formats the mask filename). At animation tick zero, 17/551 distinct
  image/animation pairs in one entry refer to four sprite files absent from the
  supplied archives. 6,500/39,530 distinct voice keys failed lookup across 56 entries.
- With the Dive1 archive fallback, 39,529/39,530 voice keys resolve. 42 sampled fallback
  reads matched the PAC bytes. The root archive wins ties; both duplicates are byte-identical
  in this release. Dive1 mounts PACs at `0x5b73c9`; the Steam wrapper calls `InitDive1`
  (`0xbc1268`, `BaldrUtil.dll` `0x100039f0..0x10003abf`) to register the subdirectory.
  Music: 70/70 rows resolved. Sound effects improved from 811 to 850/850 by replacing
  extensions (`0x5fc7bd`, `0x5fc887`) and searching mounted archives (`0x6b7cd7`).
- API baseline: Load 630, Config 237, Extras 143/136/160/143 and Backlog 88 draw items.
  The save bar count stayed at 90 before and after hover. The original `EXIT=0` only
  checked audio, drawing and debug activity: the VM stopped at movie wait 0, with zero
  messages and a failed slot reload. Draw counts alone do not verify button mappings.
- `nexas_api_test` now resumes movies (`0x5f00c9`), hits a visible title button and checks
  the saved message after reload. With 500 waits: exit 0, two movies, 227 click waits, save
  metadata and restored text verified. With one wait it correctly returns 2.
- The real-time player test also uses the title hit coordinates, waits for a visible message
  and nonempty history, then verifies slot metadata. Draw counts changed from 14 in play
  to 62 with the save bar and 60 on hover. Backlog drew 108 items. These are smoke checks;
  the counts alone do not establish visual accuracy. Extras now uses press coordinates
  and retains item animation state on scroll (Dive1 `0x5d1af0`, `0x60a970`).
- Config uses the Steam five-page layout and raw control rows 587–891 (Dive1
  `0x601ea0`, `0x6024a2`). The smoke test drew 378 items. Pictureless tab hit areas
  are approximate. The difficulty pair below is wired to option 660, but there is
  still no combat engine, so the other battle settings have no combat effect and
  the test does not validate every setting or binding.
- Boots through `Opening.mpg`, warning screen, and title screen (`TitleMenu3.spm` bit-0 hitboxes
  clickable, `Transition0ba` clears `screen_covered` per `0x5c13b0`) into dialogue.
- Last verified `support` (exit 2 expected): unmodified `1776e1f` had 215 scripts, 302,492 calls, 257 unhandled IDs (71 below `0x195`, 11,798 calls) and zero unknown text codes; the patch on top of `1776e1f` has 256 unresolved IDs, with only `0x1a4` (70 sites) removed and pre-combat counts unchanged. This supersedes the historical post-`a2a1636` count of 260/72/11,801. `opcheck` counts unnamed IDs separately from missing VM cases.
- The two reported `@M` occurrences were ruby readings. The scanner now consumes both
  `@r` delimiters (Dive1 `0x5e4108`, `0x5e41dd`, `0x5e4245`); zero unknown text codes remain.
- Steam-specific cases: modal notices (`0x015`, Dive1 `0x5f388e` → `0x467790`, drawn
  without fade), trail zoom (`0x104` → `0x5ebf50`), stand occupancy (`0x156` → `0x61dac0`)
  and SE channel volume (`0x178` → `0x61c9a0`). Layer width and height (`0x08c/08d` →
  `0x626a60/0x626ab0`) measure the live sprite object when one exists (see `1213d41` below).
  Free-layer search (`0x08f` →
  `0x6242e0`) includes both endpoints in either direction. Steam `0x15b` clears content
  without closing the window (`0x622990`); `0x15c` waits after continuing text and resets
  the auto delay (`0x6229c0`, `0x5f739e`). The player uses nonempty text as a proxy for
  the original text object.
- `54bdebe` implements Steam `0xe6` mask-cross transition `(time, rule, noWait)` (Dive1 slot
  `0xe4` → `0x5f4dcc` → `0x621ff0`; wait state `0x80` at `0x62202f`, no unconditional wait
  when `noWait` is set); `baldr_effects_test` covers it.
- `4f9e29b` implements BALDR SKY ruby atomic spans (`0x5e408e`; atomic max width
  `0x5e424c..0x5e4284`, advance `0x5e4706`), reducing 29 overlaps to 0; `text_layout_ruby_test`
  covers it. It also adds `707` read-at-once setting, text speed 32 and scripted holds
  (Dive1 parser `0x5e35d0`, speed init `0x5e50ac..0x5e50db`, row `707`/`[0x833c70]`), tested
  by `baldr_typing_test`.
- `91d867f` wraps BALDR SKY keyboard Up/Down choice navigation at visible edges (Dive1
  dispatcher `0x5cfe40`, fail path `0x5cfee2`); `tests/baldr_choice_keys.py` verifies edge
  wraps and ordinary moves.
- `a141c4b` implements Steam `0x00d` `(string, index)` ASCII byte lookup with bounds check
  (Dive1 slot `0x00d` → `0x5f35d4` → `0x5eefd0`, epilogue `0x5f603d`). All 778 static sites
  are covered; integration gains 17,091 extra scripted 50 ms polling waits; non-ASCII input is
  `0/778` (no non-ASCII static sites), so non-ASCII parity remains unverified.
- Choice waits stop Auto Mode or Skip Mode after selection when Steam Button.dat rows `712`
  or `715` are set (Dive1 `0x5f764a..0x5f775d`, `[0x833c7c]`/`[0x833c80]`; zero keeps them
  running); selection, cancel and timeout share the path.
- Directional trails: all eight Steam `0x103` calls take five arguments between `0x102`
  (three) and `0x104` (four). Dive1 table slot `0x101`, `0x5f5140` → `0x5ebf00` →
  `0x5c2de0`, converts degrees to 65536 units per turn (`0x5c2e26`), tweens raw speed
  (`0x5c30cc`), clears zoom and optionally waits on type `0xf` (`0x5ebf29`).
  `baldr_effects_test` checks VM state, timing and switching trail modes; pixel parity
  is unverified.
- `tests/baldr_choices.py` verified 20 choice saves in 18 entries. All 41 options matched
  the next wait after reload. `tests/baldr_lifecycle.py` passed 25 lifecycle checks including
  a forced short write preserving the previous slot; save writes replace the destination only
  after close. `tests/baldr_modes.py` passed 18 mode checks; keyboard navigation, 9 global
  persistence checks, save tabs and movie input checks passed. `baldr_opacity` passed 37
  checks; mosaic, effects, typing and ruby suites passed. Probe, datcheck and
  `nexas_api_test` with 500 waits passed.
- `bbd0aba` added `tests/baldr_reload_state.py` (12 entries, 960 checks) and optional validated
  `Scene.MessageEnd` for click waits (Steam `0x15c`, Dive1 slot `0x15a` → `0x6229c0`;
  `0x5ba27a`, `0x5bc409`, `0x5bc498`); click-wait mismatches fell from 105 to 0.
- `759cb87` adds optional validated `Scene.MessageShownBefore` for appended prefixes.
  Combined reload-state checks: 960 reloads with 0 mismatches, legacy 1/1 and invalid 10/10;
  tiled layers: 4, top `408→408`, bad types 3/3. Full redraw 31/180 frames.
- `284e4f2` fixes BALDR SKY `SetFlag` `0x160`: it stores its second argument (30 clears in
  the scripts). Dive1 slot `0x15e` → `0x5f5adf` → `0x61d6f0` stores at `0x61d745`; the third
  argument requests the `0x58e880` save/update callback, which runs conditionally when the
  stored value changes. `29b2432` now binds that callback to immediate persistence while
  the engine is open; global data also persists at script end and save points.
- `00f1883` implements Steam `0x177` (`StopSe`) waits for tracked looping targets, covering
  all 3 observed waits. Dive1 `0x5f74bf` → `0x5fc580` waits for active flagged SEs (`+0xe8`);
  waits require BALDR SKY, nonzero third argument, channel >= 0, fade > 0 and an active
  tracked looping channel. Other channels and zero-tick cases remain limitations.
- `38bc0cd` restores five BALDR SKY sound slider defaults (Steam rows `742`, `743`, `744`,
  `746`, `747` = 32/32 = 1.0) on first use and reset; Dive1 heads 721–723, 725, 726 (kind 13,
  max 32) final-store 32 in `0x58d7e0` (`[0x833e64]` `0x58dbd2`, `[0x833e68]` `0x58dbd7`,
  `[0x833e6c]` `0x58dbdc`, `[0x833ce8]` `0x58d90e`, `[0x833e70]` `0x58dbe1`). Saved values
  override; Steam-only rows `748`/`751` have no Dive1 counterpart and keep the 0.5 fallback;
  other profiles keep their fallback. `baldr_opacity` covers fresh, reset, saved and profile
  isolation cases.
- `0e61874` releases one voiced BALDR text hold per manual advance (Dive1 step `0x5e51f0`,
  caller `0x5c01f6` → `0x5c0278`; seek `0x5e523c` when position < target*10 at `0x5e5226`;
  restore saved wait `0x5e5241`; resume `0x5e5276`). Other Majikoi-family profiles keep
  their previous path until verified; `baldr_typing_test` covers voiced, unvoiced and
  profile-isolation cases.
- `6131578` persists BALDR tiled-layer flags as optional strict `TileX`/`TileY` booleans
  missing or non-bool legacy values stay untiled (Steam `0x06b` → Dive1 slot `0x06a`
  `0x5f40aa` → `0x6261c0`; record `+0x75/+0x76`, sprite `+0x628/+0x629`).
  `tests/baldr_reload_state.py` adds tiled save/load, legacy and invalid-value checks.
- `6f88316` honors Steam Button.dat row `713` (`[0x833c84]`, default 0) for BALDR SKY voice
  waits: nonzero lets Auto Mode/`@a` advance at the auto threshold while voice plays
  (Dive1 `0x5c0177`, `0x5c0194`, voice flag `[ecx+0x1ac]` and channel `[0x9c8ccc]` at
  `0x5c017f..0x5c0192`); zero waits for voice. `@e` (state `0x20`) outside Auto still
  waits for voice (`0x5c0241..0x5c026e`); inside Auto with row 713 set, the auto timer
  advances at voice end or its threshold, whichever comes first (`0x5c0241..0x5c0278`).
  Other profiles ignore row 713; `baldr_typing_test` covers the matrix.
- `65cd500` implements Steam `0xfa/0xfb` noise timers and `0x111/0x112` waits, TIMING
  ONLY (the pixel effect is not drawn). `0xfa/0xfb` (time, arg1, arg2, wait) → Dive1
  table `0xf8`/`0xf9` (`0x5f5025`/`0x5f5044`) → `0x5ebbc0`/`0x5ebc10` (type 7/8 at
  `[this+0x150]`, `0x5ebbf3`/`0x5ebc43`) → starters `0x5c1cf0`/`0x5c1ee0` (args to
  `[0x8241e4]/[0x8241e8]` and `[0x8241ec]/[0x8241f0]`; time with `0x10000`/`0x20000`
  easing bits). `0x111/0x112` → Dive1 `0x10f`/`0x110` (`0x5f52cc`/`0x5f52d8`) →
  `0x5ec270`/`0x5ec290` (wait `0x80`, types at `0x5ec283`/`0x5ec2a3`). Anchors: Steam
  `0xf9` (5 args) → Dive1 `0xf7`; `0xfc` (6) → `0xfa`; `0x102` (3) → `0x100`; `0x116` →
  `0x114` (type `0xc`); `0x11a` → `0x118` (type `0x10`). `baldr_effects_test` checks waits.
- `251e33d` makes Steam `0x10c` wait for remaining BALDR screen shake time (Dive1
  table[`0x10a`] `0x5f5290` → `0x5ec1d0`: zero-arg screen wait type 2, wait state `0x80`
  at `0x76faa4`, type at `+0x150`). The `0x0f5` starter `0x5ec5f0` sets the same type at
  `0x5ec671`; completion checks the amplitude tween at `0x5f70c7` → `0x4311d0`. Empty when
  no shake, finished, or endless; `baldr_effects_test` covers remaining time and isolation.
- `e4af711` implements Steam `0x176` extended SE playback (Dive1 slot `0x174` `0x5f5d73`
  → `0x61cdc0`; ctor `0x5fc600`; 8 args: channel, name, fade, volume, start, pan, pitch %,
  once). The callee stores volume at loop record `+0x44` (`0x61ce26`) and pitch at `+0x4c`
  (`0x61ce2c`); fade is 1/100 s converted to frames at `0x5fc9e9`; `0x178` volume fade
  keeps saved pitch. Pan and nonzero start volume are unmodelled (faded play starts from
  silence in the mixer). BALDR SKY persists/restores looping-SE pitch with a 500 ms
  (`0x32`, 30-frame) fade-in on reload (Dive1 `0x5bbdb1`), validates finite integral
  `1..1000` (observed script values `10..140`; 1000% is a defensive ceiling against
  mixer spin), defaults legacy saves to 100 and leaves other profiles at native pitch.
- `61139dc` renders and persists Steam `0x106` mosaic before trail feedback (Dive1 table
  [`0x104`] `0x5f51a1` → `0x5ebfa0` → `0x5c3310`, 3 args: time, level, wait; level stored
  at `[0x824264]` `0x5c331c`; time in plain frames `(v & 0xffff) * 3 / 5`, 1 stays 1;
  easing bits `0x10000`/`0x20000` select starters `0x4550e0`/`0x432520`/`0x429f00` at
  `0x5c336e`/`0x5c33b9`/`0x5c33fd`; type `0x11`; wait `0x80` when arg2 != 0 at
  `0x5ebfbd..0x5ebfce`). Renderer `0x5c98f1` gates level > 0 at `0x5c9840`, divides both
  dimensions by level + 1 at `0x5c9911`/`0x5c992a` and runs before the trail block at
  `0x5c9995`. The exe's 32/24 border padding (`0x5c8977`/`0x5c897f`, 864x648) applies only
  while trail alpha is active (manager `+0x370` checked at `0x5c896f`, zero borders at
  `0x5c8834` when 256 or skipping); the player always mosaics the plain picture with no
  trail padding. `mosaic_level` persists for BALDR SKY only (validated finite integer in
  int range, legacy 0) and each call restarts the tween; `baldr_effects_test` and
  `tests/baldr_mosaic.py` cover behavior.
- `975f053` restores the four manual BALDR save/load jump tabs (Dive1 rows 92..95 = Steam
  99..102; `tabbar.spm`
  frame 0 79x25, label animations 21..28, Dive1 jump indices `0,24,49,74,99` at `0x6155a2`,
  surface/hit `0x445900`, AUTO gate `0x4351c2`). AUTO and the three edit controls remain
  gated; `tests/baldr_save_tabs.py` covers jumps, boundaries, gated controls and slot
  stability.
- `29b2432` persists changed BALDR globals immediately when the save argument is nonzero:
  `0x160` (flag, Dive1 `0x61d6f0`, change/store `0x61d724`/`0x61d745`, callback `0x58e880`
  at `0x61d74a`) and lists `0x162/0x164/0x166/0x168` (Dive1 `0x61d7a0`/`0x61d850`/
  `0x61d900`/`0x61d9b0`; `0x168` has 0 shipped setter sites, paired getter `0x169` live).
  Unchanged values and zero/missing save arguments do not write; other profiles keep direct
  assignment. The callback is bound only while the engine is open. `baldr_effects_test`
  and `tests/baldr_global.py` (9 global checks) cover it.
- `4e4575e` keeps BALDR movies playing on middle mouse press: only left/right buttons end
  the movie wait (Dive1 `0x5f75d1` tests bytes `[0x76fac4]`/`[0x76fabb]`; middle
  `[0x76faba]` does not end it). Other profiles' behavior is unchanged;
  `tests/baldr_movie_input.py` checks left/right end and middle survives.
- `3e71cda` makes `tests/baldr_mosaic.py` use portable temporary save directories with no
  machine-specific temp root.
- `7039fb4` stops secondary BGM immediately on Steam `0x18f` (3 sites; Dive1 table[`0x18d`]
  `0x5f5fb0` → `0x5f04e0`, 0 args, no wait; clears pair `[0x824184]`/`[0x824188]` at `0x5f04e0`
  and releases `[0x9c8cc0]` via tail `0x58d0d0`). The `[0x76fa94]` gate is not modelled, as in
  the neighbouring `0x18e` stop; `baldr_effects_test` covers it.
- `ddf9887` binds the combat difficulty pair: Steam `0x1e8` (setter, 1 arg) / `0x1e9` (getter,
  0 args, returns the value) → Dive1 `0x1db`/`0x1dc` (handlers `0x41c201`/`0x41c219` in secondary
  table `0x41d6b8` → `0x587260`/`0x587270`, global `[0x76d43c]`; no clamp and no disk write
  in the setter).
  Live-bound to settings option 660, the Config radio group `660..664` with default 2;
  persistence rides the normal settings save. Static sites: 1 setter, 995 getters; the setter
  is covered by the native `baldr_effects_test` check only. `tests/baldr_difficulty.py` (fresh
  temporary dirs, real Game layer) checks absent/0/2/4 round-trips and the
  difficulty-dependent next call. This is config state, not a combat outcome.
- `c4d23c2` draws the row 753 voice-stop check inverted, visual state only (Steam row 753/canonical
  160; Dive1 head 729 value 0 at `0x5a0f8a`, var `[0x833c88]`=1 at `0x58d958`, draw compare
  `0x5d1797`); the engine gate itself is unchanged (nonzero var stops voice, compare `0x5c02a4`).
  `tests/baldr_voice_check.py` compares the 15x15 sprite offsets for rows 749/750/753 across
  fresh, clicked, saved and reset states.
- `c4d213a` (`tests/baldr_combat.py`) counts executed IDs in the numeric range `0x195..0x285`.
  That range does not show that every ID in it is combat, and the `0x274` tail split is likewise
  only a counting boundary. Under the sweep policy: 139/192 entries, 148 IDs, 38,837 calls —
  38,842 before the difficulty pair, explained by `0x1e9` +1 (331 executions in total) and
  `0x212` −6 — with stable argc per ID. Statically the range has 188 used IDs / 54,056 calls.
  Other IDs in the range have no VM case and return the default 0; that default return is not
  a correct combat outcome, and combat itself is not implemented. ID mapping is
  segment-by-segment: Dive1 secondary dispatch is `0x41bce4` (table `0x41d6b8`, bound `0xde`),
  and the Steam↔Dive1 gap is +2 at the secondary start but +13 by difficulty
  (`0x1e8`→`0x1db`), so no blanket offset applies.
- `f288651` adds a numeric segment regression to `tests/baldr_combat.py` for Steam
  `0x1e6..0x1ea`: 178/357/0/331/120 calls, local argc sets and argument fingerprints. This
  segment aligns locally with Dive1 `0x1d9..0x1dd` (Steam `0x1e5..0x1ee` ↔ Dive1 `0x1d8..0x1e1`,
  argc 0,1,1,1,0,2,4,0,1,1; secondary dispatcher `0x41bce4` subtracts `0x193`, bound `0xde`,
  table `0x41d6b8`), anchored by difficulty `0x1e8`/`0x1e9` → Dive1 `0x1db`/`0x1dc` (slots
  `0x48`/`0x49` at `0x41d7d8`/`0x41d7dc`; handlers `0x41c201`/`0x41c219` → `0x587260`/`0x587270`,
  global `[0x76d43c]`). The other checked handlers are `0x1e6`→`0x1d9` (`0x41c1d7`, stores
  `[0x76e1cc]`; gate `0x41df20` reads it at `0x41df4b`), `0x1e7`→`0x1da` (`0x41c1e9` →
  `0x587220`), and `0x1ea`→`0x1dd` (`0x41c228` → `0x5871c0` → `0x506650`, constructs manager
  `[0x76b794]`; kind 0 ctor `0x51ca70`). This is execution/arity evidence only: no gameplay
  is implemented, no flags are wired, and the offset remains segment-local (no blanket offset).
- Header-only combat input and clock code (`86e80ef`) and the arena/unit format readers
  (`b0424c0`, with unit section 1 added by `2274852`) are not called by the player or the VM
  yet. The input code covers keyboard masks and edge/repeat handling (61 checks; keyboard
  `0x688120`, hub `0x6a6f20`, repeat `0x6a6f70`); the clock code covers the update-schedule
  segment (24 checks; `0x5eb77d..0x5eb8dc` in `0x5eb440`, gate predicate `0x41df20` used at
  `0x5eb8b0`). A caller would still have to supply binding tables and state, and to resolve the
  clock's half-phase (unwritten in ctor `0x5eaa10`/init `0x5fa370`), its kind-only speed gate,
  and the reported-only skip `0x5c7f30(0xce)` at `0x5eb842`. The arena reader (parser
  `0x42c560`, loader dispatch `0x566690`; index `0x565a50`/`0x564ac0`/`0x517ce0`) passes 203/203
  checks over a 353-row index with 203 present rows, with section contents kept opaque (section C
  cut at the first `(0,0)` record, `0x42c990..0x42c9e5`). The unit reader now covers sections 0
  and 1: section 0 uses loader `0x5674f0`, ctor `0x56ad00`, readers `0x6b7b10`/`0x6b7970` and
  bounded reads `0x56765f..0x5677f7`; section 1 uses loader `0x5696b0`, which seeks header[1]
  via `0x56b320`, resizes to 28 elements (`0x56c040` at `0x5697a5`) and reads 28 × 8-byte records
  (`0x53f740`/`0x6b7970` at `0x5697b0..0x5697ca`), while header offsets 0..5 are read at
  `0x569608..0x569621` (`0x56c180`, `0x6b7c40`). Corpus checks pass 88/88 files with 2,464 records
  and 0 padding; padding after the fixed 224-byte section-1 payload before header[2] is kept
  opaque, and header words 3..5, later sections and record meanings remain uninterpreted. The
  reader is stricter than the exe, which does not consult header[2] for the fixed 224-byte read:
  the payload must fit inside header[2] and the file. ASan/UBSan checks passed.
- `39e7126`: Steam `0x02c` autosave yield now resumes on the next frame instead of stopping on
  a hidden click (Dive1 slot `0x02c` `0x5f37b6` → `0x5eec50` → `0x5bc910`; synchronous write,
  no wait state). `tests/baldr_autosave.py` (disposable save) explicitly bypasses the dormant
  `0x1a4` gate at a real `0x02c` instruction — all 70 shipped sites are gated and 0 are reached
  by the sweep. At `39e7126` no new autosaves were enabled; the `0x1a4` gate, replay/skip
  behaviour and rotation were still unverified (updated below).
- `1213d41` preserves the live sprite on occupied reuse: Steam `0x44`/`0x45` (Dive1 slots
  `0x43`/`0x44` → `0x626fa0`/`0x627150`) always rewrite the stored layer record, but make a new
  sprite only for an empty slot (occupied skips at `0x6270c8`/`0x627258`), so the old sprite's
  look and state survive. Later explicit layer actions update both the record and the live
  snapshot; `0x08c`/`0x08d` measure the live object (`0x626a60`/`0x626ab0`); restore rebuilds
  the sprite from the saved record (`0x5bc260` → `0x5b8b20`). `baldr_sprite_reuse_test` covers
  11 synthetic groups. The `[0x76fa94]` skip-path is not modelled and flagged removal is not
  verified.
- `b19dd48` adds a BALDR-only dedicated control bar for Steam rows 60–70 (11 buttons; Dive1
  construction `0x4323c0`/`0x4397d0` reading records at table `0x7534b8`; height 29 px; pin at
  `0x439323` switches frame 6 with FlipY when unpinned / frame 5 when pinned). Rendering and
  hit-testing use these records. `tests/baldr_control_bar.py` verifies 22 idle / 24 hover draw
  items for all 11 buttons and that Save opens with no advance or history change. Other bars
  and disabled-button visuals are not covered here.
- `1f6771e` restarts all four BALDR SKY Steam `0x0ff` screen-zoom/centre counters from their
  current values on every call, including repeated targets (Dive1 slot `0x0fd` `0x5f50c4` →
  `0x5ebd60` → `0x5c26d0`; starters `0x4550e0`/`0x432520`/`0x429f00`; `Game::present` uses a
  BALDR-only zoom serial). `tests/baldr_zoom.py` (fresh temporary save directories) covers 8
  numeric checks including repeated-target restart, time-0 snap, restore, background reset and
  profile isolation: private builds failed 3/8 before the fix and pass 8/8 after; native
  `baldr_effects_test` also passed. Combined high-bit easing (`0x10000|0x20000`) is not checked.
  Real-script relevance is timing-dependent: 861 calls observed; of 44 same-target no-wait pairs,
  42 were already finished by timers; the strongest candidate (12 click waits + 266 ms in 10 s)
  gives no guaranteed trigger; the controlled test confirmed the restart.
- `ff30149` makes BALDR `@iNN` render glyph colours instead of stray digits (Dive1 handler
  `0x5e37fa`, palette `0x58d660`/`0x58d4b0`; live text length 11→9 and reload 9; draw checks
  40/39 before and after). `tests/baldr_message_tags.py`.
- `0e8de20` restores BALDR Auto/Skip bar pin/close hover and clicks (Dive1 `0x436ad0`/`0x43f760`;
  raw frame 6 with no external FlipY; transitions simplified). `tests/baldr_mode_bar.py`.
  Final integration at `0e8de20`: clean Release rebuild, 30 checks plus separate mosaic passed,
  baseline counts unchanged including 960/0 mismatches, support expected exit 2; desktop
  build/publish succeeded with NU1903, signed app verified with matching UUID, and nine
  packaged-core tests passed (prior six plus zoom, mode bar, message tags; autosave and message
  tags use an external `nexas_tools` helper).
- Verified fix: BALDR Auto Mode with row 713 checked may release a voiced `@t`
  hold early on an auto-threshold crossing (wait `0x40` at `0x5e48b2`; `0x5c00f7` clears `bl`;
  `0x5c0177`→`0x5c0194` resets counter/sets `bl`; `0x5c0204..0x5c0278`→`0x5e51f0` seeks
  target via `0x5e523c` and resumes). Natural target/voice end and manual release remain
  possible; repeated crossings and late holds use the reset phase, and the post-seek final
  wait schedules a fresh interval. `baldr_typing_test` covers two holds, late hold, speed
  32/16, row-713-off and non-BALDR controls. Verified through the core mixer only; no desktop
  audio-device test.
- Patch on top of `1776e1f` integration: clean Release rebuild; 7 new regressions passed
  plus separate mosaic; 29/30 prior checks passed unchanged. The support check expected 257
  unresolved IDs on unmodified `1776e1f`; the patch on top of `1776e1f` has 256, verified
  separately, with only `0x1a4` removed. Baseline 960/0 mismatch counts unchanged. Verified:
  BALDR script-checkpoint autosave option (Steam `0x1a4` → Dive1 `0x1a2` → `[0x833e80]`,
  setting 650) persists/reloads and disables through Config; unbound Down is ignored while
  the window is hidden; keyboard decide activates a hovered title button like a pointer
  click; clicks/keys begun during backlog close do not advance or reopen, while later
  repeats work; Auto/Skip cancellation clears pending ordinary Click deadlines, including
  skip timers in that scope, and Skip right-click clears toggled Skip Mode without opening
  the system menu; save/load dialog prompts, hitboxes, selection feedback and cancellation
  corrected. Limits: cancellation coverage is ordinary wait timers only (not scripted
  `@a`/`@e`, explicit Time or Choice timeouts); some original savepoint guards remain
  unmodelled (`0x5eec50`/`0x5bc910`: `[0x76fa94]`, `[0x76fa02]`, `[0x824308]`; `[0x76fa94]`
  is NextChoice fast-forward, not ordinary Skip); dialog feedback checks settled visual
  state, not its tween. All nine confirmation types show the program's own question (the same
  text in Dive1 and Dive2).
- Next leads: further segment-by-segment secondary-dispatch mapping and any wiring decision for
  the header-only input/clock and the unwired arena/unit readers (unit record meanings, header
  words 3..5 and later sections are still uninterpreted; arena sections remain opaque); empty
  scroll arrows are not proven hittable in the exe; AUTO and edit tabs remain gated pending
  verified policies; overwrite backup `0x5b9e7e` gated `0x833e90` (group 658 default OFF, enabled
  case missing; requires safe rotation and thumbnail rollback); combined high-bit zoom easing
  (`0x10000|0x20000`) is unchecked. Append all-read checks and replay-clock checks observed no
  affected waits.
- **Version constraint:** the Steam scripts and Dive1 dispatch table are not interchangeable.
  For example, `0x03b` has zero arguments and an expression result in the scripts, but
  Dive1 `0x5f3910..0x5f3926` passes three strings to `0x5ef0f0`. Both `0x03a` and `0x03b`
  ran 15,862 times in the baseline sweep. Verify the mapping before implementing either.
  The zero-argument `0x1dd` calls also differ: Dive1 subtracts `0x193` at `0x41bce4`,
  then `0x41c228..0x41c241` takes two arguments and returns zero. The Steam presence
  check remains unverified and separate from archive lookup.
- Other blocked mappings: Steam `0x043/1`, `0x048/14`, `0x066/8`, `0x15c/0` conflict with
  Dive1 `0x5f39c8` (9 arguments), `0x5f3acf` (13), `0x5f4036` (5), `0x5f5aad` (2).
  The `0x047` bitmap overlay also needs a verified dispatcher: Dive1 passes the third
  argument as a byte at `0x5f3ab4`, whereas Steam passes a string. Steam divides both
  `0x08c` and `0x08d` results by two in coordinate calculations; Dive1 `0x08d` is a boolean
  (`0x6242c0`). Do not infer a uniform ID offset or count default returns as support.
- **Dive1 alone** (id `BALDRSKY`) is listed but does not start: its builtin ids and `Button.dat` rows differ from
  Dive2's.
- **Not implemented:** the real-time 2D mecha combat engine. Except for the difficulty pair
  `0x1e8`/`0x1e9`, IDs in the numeric `0x195..0x285` range have no VM case and return the
  default `0`; that is not a correct combat outcome, and combat is not playable yet. `f288651`
  adds trace/arity regression checks only (for example `0x1e6`, `0x1e7`, `0x1ea` remain
  unimplemented), and `2274852` adds section-1 unit parsing without wiring it into the VM.

### Maji de Watashi ni Koishinasai! A (A-1 to A-5, Package Edition)

Checked with the 2016 5-in-1 Japanese Package Edition (`真剣で私に恋しなさい！Ａ`, unpatched; executables built `2015-11-24`).
**Playable (`GameProfile::playable() == true`)** — all five parts are detected and listed separately in the library with isolated save/settings directories (`MAJIKOI_A1` … `MAJIKOI_A5`), and every VM opcode, script-called builtin, `PackList.dat` archive rule, `System.dat` column, per-part save format, and UI screen was verified against memory dumps of `まじこいＡ－１/２/４/５.exe`; live visual/sound checks by a human player remain before promoting to ✅ Plays through. (The engine can make stands blink and move their lips, but no stand of this game is set up for it: `Stand.dat` cols 5 and 6 are -1 in every row.)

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

### Parfait Remake

Its engine is Majikoi A's some years on (476 builtins, 947 `System.dat` columns, 1280 x 720). Its scripts and tables are
turned into Majikoi A's as they are read: [engine-notes.md](engine-notes.md#parfait-remake-parfait_remakeh). Checked
headless; pictures and sound still need a player's eye and ear.

- Sweep: 179/179 scenes end, 38,728 lines. `support`: 168 scripts, 0 issues (functions a script defines itself included).
- Seen in drawn frames: the opening and the title with all its buttons, the map where the next event is picked, message
  window with faces, choices, backlog, control bar, the window that asks before leaving, the save and load lists with their
  panel, the CG list with a tab for each heroine, the music mode and the replay. A save loads back to the same line.
- The nine settings pages, with an action dragged onto a key or a mouse button; the keys act in the story.
- Not done: these settings are kept but change nothing: what the window does in the background, updating, the loading picture, the voice's
  and auto mode's time, the quick settings panel, the sample of the message window, the way a click or a voice goes on with the text,
  one colour for all text, panned voices, gestures, touch, the two extra mouse buttons and the pad. Suspend, minimise, changing the
  focus and TIPS do nothing on a key either.

### The games around Parfait Remake

Seven games on Parfait Remake's engine, a little earlier or later: [engine-notes.md](engine-notes.md#the-games-around-parfait-remake-giga_gamescpp).
Checked headless; pictures and sound still need a player's eye and ear. `support` finds 0 issues in all but one and `nexas_api_test` passes.

| Game | Scenes that end | The others |
|---|---|---|
| Oni Ama | 30 of 31 | `_test.bin`, the makers' own |
| Keiken Zero na Classmate | 36 of 36 | |
| Tonari ni Kanojo no Iru Shiawase, summer | 12 of 13 | `massage.bin` waits for a button the sweep does not press |
| Ai Kiss FD: Nanase After | 12 of 12 | |
| Girls Frantic Clan | 268 of 269 | `test.bin`, the makers' own |
| Aquarium | 127 of 127 | |
| Amaekata wa Kanojo Nari ni | 96 of 96 | |

- Seen in drawn frames, for each: the title, the first scenes, the save list, all nine settings pages, the CG, music and replay lists.
- **Girls Frantic Clan** is a role-playing game made in the scripts: the opening chapters, the town, quests that unlock one another, status,
  shop, party, and a turn-based battle from the first move to the level-up screen were played through headless.
- **Amaekata wa Kanojo Nari ni** was checked with a Chinese translation over it. One script of that copy's `Update2.pac`
  (`09dlシナリオ.bin`) is damaged, which `support` reports; the game's own copy of it is read instead.
- Split screens (Oni Ama, Keiken Zero, Aquarium, Amaekata): both halves were seen in drawn frames, cut along the line between them.
- Films: `.mp4` and `.wmv` are decoded by Windows (Media Foundation) and are passed over on Linux and Android. Aquarium's chapter film
  was played through headless: every picture in its time, the scene goes on after it.
- Not done: films as a layer of the scene (the one behind Aquarium's title, `sky01.wmv` and the like);
  the settings that do nothing in Parfait Remake do nothing here either.

### Maji de Watashi ni Koishinasai! A-1 to A-5 sold alone, and SPARK!

The parts as they came out one at a time (2013 to 2016), each in a folder of its own with its engine in `main.bin`, and
番外編 ―ＳＰＡＲＫ！―. Checked headless; pictures and sound still need a player's eye and ear.

- `nexas_tools support`: 0 issues in all six; `nexas_api_test` passes on all six (load, config, extras, save bar, backlog).
- Sweeps, 0 unhandled builtins. Against the same part of the 2016 bundle, every scene that is in both ends in the same place
  after the same number of lines and choices:

  | Edition | Scenes | Finish | Lines | In the bundle too |
  |---|---|---|---|---|
  | A-1 | 293 | 293 | 41,486 | 292 |
  | A-2 | 287 | 287 | 34,505 | 286 |
  | A-3 | 258 | 258 | 33,724 | 251 |
  | A-4 | 161 | 149 | | 160 |
  | A-5 | 453 | 442 | | 452 |
  | SPARK! | 9 | 9 | 769 | |

  The 12 scenes of A-4 and 11 of A-5 that do not finish are the bundle's: the tutorial's first choice, taken again and again.
- **Keep the game's own files.** The scripts of A-1 to A-5 check some of them and quit with
  ファイルが破損しています when one is missing, renamed or changed: A-1 `StartUpTool.exe` and `まじこいＡ－１.exe`, the others
  `StartUpTool.exe` and `main.bin`, A-3 to A-5 also `Config.pac`. The programs may have other names: the player finds them by
  their content (`Config.pac` must keep its name).
- A-1 with the English patch (`Update2.pac`, `Update3.pac`): 293/293 scenes finish, 41,486 lines, as without it. Up to 0.1.1.7
  New Game stopped on a black screen (#9): 34 of the patch's 86 scripts are cut short and were refused. The Spanish patch
  (2026-01-06) has the same cut scripts and finishes the same 293 scenes. Its accented letters are half-width katakana codes
  that only its own font draws as letters: its `Instalar GrisaiaCustom.ttf` has to lie in the game's folder, and is then used
  without installing it.

### Maji de Watashi ni Koishinasai! A Plus Disk

`MAJIKOI_AP`: the 2016 engine of the bundle and the tables of the A-5 sold alone. Checked headless.

- `support`: 0 issues; all 6,591 `.ogg` files decode. Save and load come back to the same line.
- Sweep: 108 of 129 scenes finish, 0 unhandled builtins. The other 21 are the tutorial and the staff's messages
  (`x6_0000_0.bin`, `w6_0000_0.bin`): the first choice, "again", is taken again and again.

## Platforms

| Platform | Builds | Runs | Notes |
|---|---|---|---|
| Windows x64 | `build.ps1` (auto-detects VS / vcpkg) | yes (Debug and Release) | sound through NAudio WaveOut |
| Linux x64 | `build.ps1 -Linux` (CMake in WSL) / GitHub Actions | engine checked headless in WSL only | sound through libpulse-simple; no local WSL distro on current dev box |
| macOS arm64 / x64 | GitHub Actions (`.app`, ad-hoc signed, `tools/package-macos.sh`) | not yet runtime-tested | sound through SDL3 (`SdlAudioOutput.cs`); updates open the release page instead of replacing the app |
| Android arm64 / x86_64 | `build.ps1 -Android` / GitHub Actions (verified signed APK, 52.8 MB) | yes (testers' phones) | sound through AudioTrack; game folder in `/sdcard/OpenNeXAS/<game>`; library, settings and saves in `/sdcard/OpenNeXAS/Saves` (`AndroidStorage.cs`; the app's private folder until storage access is given, copied over once) |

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

## BALDR SKY ZERO EXTREME (2013) and Material Brave (2012)

Read with Majikoi S's engine: both programs have the same 429 builtins. Frames were drawn without a window and looked at; the
program itself, with its sound, has not been run with these games yet.

- **ZERO EXTREME**: all 5 scenes run (8 scripts, 3,178 calls, nothing unknown). Title, settings, story, confirmation window and the
  save list (12 rows, as in the game) are drawn from its own tables. It is a book of stories; there are no battles in it.
- **Material Brave**: from the first chapter to the credits and back to the title the story runs in one go: 13 chapters, every
  day of each, about 14,600 lines. **Not there:** walking on the island, the 3D battles, the free time of a day (talks with the
  heroines, errands, equipment) and what they lead to. The script goes on as if every place of the story had been reached and
  every battle won, and each day's free time ends at once, so the routes that hang on the heroines are not reached.
- The start-up check lists the builtins of Material Brave's battles as not supported.
- The row for the window's size in Material Brave's settings is empty, and the button for the gamepad's START cannot be set.

## Platinum (2001)

The oldest game here: 640 x 480, scripts of another format, and screens that are in the machine code of `Platinum.exe`. Frames
were drawn without a window and looked at; the program itself, with its sound, has not been run with this game yet.

- All 141 scripts run to their end, and six games played from the first script with choices made at random ended at the title.
  The opening movie, title, story, choices, date, menu, save list, settings, credits, CG mode, replay mode and sound mode work.
- The hero's names are typed into a text box; the game's own table of letters is not there.
- The six ways for a message to appear (表示方法) can be chosen, but the letters always come one after the other.
- The title's snow and the way the entries of the sound mode come in are not measured from the game.

## BALDR FORCE EXE (2003)

Between Platinum and Parfait: 640 x 480, Platinum's format of scripts with 211 builtins, and screens that are in the machine code of
`BaldrForce.exe`. Frames were drawn without a window and looked at; the program itself, with its sound, has not been run with this
game yet.

- All 301 scripts run to their end, and eight games played from New Game with choices made at random came to an ending, its
  credits and the save that is offered after it. Title, story, choices, chapter titles, the army's database, the menu at the side,
  saves, backlog, settings, CG mode, scene mode and sound mode work.
- The net: its maps with their doors, the machines that walk, talk and shoot in the scenes, and the fights. The machines, their
  attacks and the computer's moves are the game's own files. A program that presses the keys played the 56 scripts
  with fights: in 53 of them fights ended, over 140 in all, won or lost, and the story went on by how they ended. One boss
  was too much for it, and two scripts (`bachelor01`, `ryan01`) were not reached with a player. How the fights feel and sound
  has not been checked by a person.
- The menu before a fight, with its saves, and the weapons: thirteen are carried, in ten sets, out of 63 and 21 force crashes. A
  machine shows what each does. They get better with use (three levels, less heat), which opens others; one at a time is made and
  is there before the next fight. The saves keep them; a save made before they were there has the thirteen of the start. A left
  click chooses, a right click (or Tab) describes; the arrow keys and Enter work as well.
- Practice before a fight: against a machine that only stands there, with what each weapon hits. Nothing learned there is kept.
- The list of the machines that were met, with what is known of each: more of it is told the more often it was fought. Their names
  and what is said of them are read from the game's own `BaldrForce.exe`; without it (or with another build) only the English names
  are there. The saves keep what was met; a save made before the list was there begins with the machines of the start.
- **Not there:** the survival mode and the hell mode. The
  gauges are simpler than the game's: no counter of hits, no score.
- A lost fight can be tried again, from its start or from the menu before it.
- The keys of a fight are those of the settings for A, B, C and D (Z, X, C, V): three for attacks, by how far the enemy is and
  whether the machine dashes, and one for the dash. Escape or the right button gives a fight up.
- Skipping to the next choice counts a fight as won.
- The scenario map is missing from the menu at the side.
- Going into the net and out of it, the heartbeat and the end of a chapter are simpler than the game's own.
- The settings have four of the game's seven pages, with how hard the fights are among the first; the others are for the fights,
  the keys and the gamepad.

## Fossette (2006)

Between Aozora and Majikoi: the scripts and the scene are Aozora's, the interface is Majikoi's. Frames were drawn without a
window and looked at; the program itself, with its sound, has not been run with this game yet.

- All scripts but two run from their start to their end; the two have no function 0. Title, list of
  stories, story, settings, save list, CG mode, music mode, replay mode and the quiz's title are right.
- Memorial mode shows the CGs, music and scenes of Parfait, Chocolat and Aozora where they are installed. It is not there, and
  neither is the viewer of characters.
- In the settings the rows for the speed of effects and for the letters' shadow and outline do nothing yet.
- A few movements of the title's sprites are left out.
- With a translation in the same folder the game has two parts: its own `Fossette.exe` and the translation's. In the Chinese
  one the menus and most scenes are Chinese; the scenes it has left in Japanese (42 of the 129 looked at) stay so.

## BALDR SKY DiveX and Core Defender (2010)

Both have the engine of BALDR SKY Dive2 (2009) with a few things put in or left out; their scripts and tables are turned into
Dive2's as they are read. Frames were drawn without a window and looked at; the program itself, with its sound, has not been run
with these games yet.

- **DiveX**: all 204 scenes run and a walk through each of the three parts tried goes on for more than 21,000 lines. Title,
  settings, story and save list are right. **The fights of its story are played** (as in Dive1 and Dive2, with the guard that
  only DiveX has); the eight scenes with one were played by a script that presses keys, without a stop. An attack can change
  what a mech can do for a while (slower, weaker, and so on).
  START opens the choice of the modes: the eleven stories, **the survival mode** (from the first stage or every fifth one that was
  reached) and **the Hell mode** with its 80 stages. All stages can be chosen from the start; the original opens them one after another.
  The script, its hits made stronger, fought its way through all stages but one: in 大量：アイビーム the flying eyes got behind the walls, out of
  its reach. **Not there:** BaldrQuest, the tournament and the room where things are bought.
- **Core Defender**: all 14 scenes run, one leading to the next. The stages (its tower defence) are not there: each counts as
  won. The settings page is not right yet: Core Defender has fewer rows, and controls it has not are drawn at wrong places.
- The bars with the menu's name and the tabs at the bottom of the settings are now drawn for all BALDR SKY games of 2009 and
  2010, in their final place (the exe slides the parts in).

## Sakaagari Hurricane (2008)

Majikoi's engine a year earlier. Checked on 2026-12-28 without the player's window: every script and table is read (118,806 calls,
none unknown), all 115 scenes run to where they lead, and these were drawn and looked at: title, story, the characters' icons, the
map of the common route, the four settings pages, saves, the four extras. Sound was not listened to.

- A copy with its Chinese translation beside it (`坂上台风.exe`, `School.pac`, `PileUp*.pac`) is listed as two games, and both play.
- Not done: the game saves by itself at the next stop after the script asks for it; here it saves where it is asked.
