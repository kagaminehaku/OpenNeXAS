# Architecture

OpenNeXAS reimplements the NeXAS engine. Everything the game does lives in the C++ core
(`src/OpenNeXAS.Core`, library `nexas_core`), sound decoding and mixing included; a frontend
only draws, sends the mixed sound to the device and forwards input. The C# Avalonia app (`src/OpenNeXAS.Player*`) is one such frontend.

```
 frontend (C# Avalonia: Windows, Linux, Android)          nexas_core (C++17)
 ─────────────────────────────────────────────           ─────────────────────────────────────────
 each frame:  step(dt) ──────────────────────────────►   Game   (src/game/, src/ui/)
              draw() → draw items ◄────────────────────     VM pacing, typewriter, auto/skip, waits
              events() → requests ◄───────────────────      animation clock (fades, moves, shakes,
 input:       pointer / wheel / key ─────────────────►      transitions), message window, bars,
 textures:    texture(id) → file + effect, read_file          choices, backlog, save/load, config,
              apply_effect / image decode / rule blend        extras screens, tooltips, cursor
 audio thread: audio_read → 44.1 kHz stereo ◄─────────    AudioMixer (src/media/audio_mixer.cpp):
                                                            Vorbis (stb_vorbis) and movie PCM, mixed
                                                          Engine (src/engine/engine.cpp)
                                                            archives, Config tables, asset lookup,
                                                            audio decisions, saves, global data
                                                          ScriptVm (src/vm/), SceneState,
                                                          MessageText, formats (src/formats/)
```

## The frame

1. `nexas_game_step(dt)` advances the game clock: typewriter, timers, auto / skip, and the VM
   when a wait ends.
2. `nexas_game_draw` returns the frame as an array of `NexasDrawItem` (`include/draw.h`), back to
   front:
   - sprite: a texture id plus source and destination rectangles, opacity, rotation and clip;
   - fill: a coloured rectangle;
   - text run: already laid out; `sx` is the character width, `sy` the height;
   - group: transitions. The items between GroupBegin and GroupEnd are the old picture, which the
     frontend renders once, then fades or wipes with a rule mask (`nexas_game_rule_blend`).
3. `nexas_game_events` returns requests as JSON:
   - window and cursor: `fullscreen`, `cursor`, `quit`;
   - files: `thumbnail {Path}`, `screenshot {Dir}`.
4. Input goes back with `nexas_game_pointer`, `nexas_game_wheel` and `nexas_game_key`, all in
   800×600 game coordinates. Key names follow Avalonia's `Key` enum.

Sound: the game's audio commands (play, stop, stopall, setvolume, master) go straight to its
`AudioMixer`, which decodes Ogg Vorbis with stb_vorbis and a movie's sound as 16-bit PCM, on
named channels (bgm, voice, sysvoice, se0…, movie). The frontend's audio thread pulls the mix with
`nexas_game_audio_read` (interleaved 44.1 kHz stereo floats) and only hands it to the device
(WaveOut, PulseAudio, AudioTrack). Whether the voice or BGM still plays is read from the mixer.

A texture id maps to `{Archive, File, Keyed, Effect}` (or `{Path}` for save thumbnails on disk).
The frontend decodes the file once, PNG/BMP with its toolkit and GRP or keyed BMP with
`nexas_image_decode`, and applies the effect with `nexas_image_apply_effect`.

Menu-style commands (start a script, save/load a slot, toggle auto/skip, list scripts or events)
go through `nexas_game_call` with JSON `{"Op": …}`. Engine queries are in `src/vm/engine_call.cpp`.

## Source layout (`src/OpenNeXAS.Core/src/`)

| Folder | What lives there |
|---|---|
| `src/formats/` | File format readers & codecs: PAC archives, GRP/image ops, compression, `.dat`/`.spm`, Shift-JIS/UTF-8 text, script loader, JSON |
| `src/vm/` | Script VM loop, program container, shared builtin helpers, and JSON engine calls (`script_vm.cpp`, `script_program.cpp`, `script_vm_shared.h`, `engine_call.cpp`) |
| `src/engine/` | `Engine`, `SceneState`/`MessageText`, `GameProfile`, `Settings`, `support_check`, and the C ABI boundary (`nexas_api.cpp`) |
| `src/media/` | Audio mixer (`audio_mixer.cpp`, `minimp3.cpp`) and MPEG/movie decoding (`mpeg_video.cpp`, `movie.cpp`) |
| `src/game/` | `Game` split by responsibility: VM driver, textures, transitions, line effects, text/typewriter, modes, saves, choices, bars, backlog, input, world/UI drawing, movies |
| `src/ui/` | Shared screen plumbing (`ui_shared.h`, `game_ui.cpp`, `confirm_window.cpp`) |
| `src/ui/classic/` | Shared UI kit and screens for Aozora (2006) & Parfait (2005): `classic_kit`, `ClassicSaveScreen`, `ClassicBacklogScreen`, `ClassicExtrasScreen` |
| `src/games/majikoi/` | Majikoi (2009) builtins (`script_vm_majikoi.cpp`) and screens (`majikoi_save_screen.cpp`, `majikoi_extras_screen.cpp`, `majikoi_config_screen.cpp`) |
| `src/games/majikoi_s/` | Majikoi S (2012) builtins (`script_vm_majikoi_s.cpp`); shares Majikoi screens via `GameProfile` column/button maps |
| `src/games/majikoi_a/` | Majikoi A (2016) builtins (`script_vm_majikoi_a.cpp`) |
| `src/games/aozora/` | Aozora (2006) builtins (`script_vm_aozora.cpp`), effects (`game_aozora.cpp`), config (`aozora_config_screen.cpp`), and event chart (`aozora_event_chart.cpp`); shares `ui/classic/` save/backlog/extras with Parfait |
| `src/games/parfait/` | Parfait (2005) builtins (`script_vm_parfait.cpp`), effects (`game_parfait.cpp`), title/map/day screens (`game_ui_parfait.cpp`), config (`parfait_config_screen.cpp`), and event sheet (`parfait_event_sheet.cpp`) |

## Where things go

| Kind of work | Place |
|---|---|
| File formats, VM, builtins, text codes | `src/formats/`, `src/vm/`, `src/engine/` (`Engine`, `SceneState`, `ScriptVm`) |
| What the screen shows and when (layout, timing, animation, screens, input rules) | `src/game/`, `src/ui/`, `src/ui/classic/`, `src/games/<game>/` |
| Settings (config screen) | `Settings` (`src/engine/settings.cpp`), `settings.json` in each game's save folder (the one earlier versions shared is copied once, `PlayerData.GameSettings`) |
| Decoding and mixing sound | `AudioMixer` (`src/media/audio_mixer.cpp`) |
| Decoding pictures, drawing, sending sound to the device, window, file dialogs | the frontend |

A new game or engine version should need changes only in the core: its data (System.dat,
Button.dat, Interface.spm), and builtin or layout differences recorded per engine version.
`Engine::open` reads the folder's `GameProfile` (`src/engine/profile.cpp`) first: the NeXAS generation
(Parfait, Aozora, Majikoi: different tables, sprites and builtin ids) and, for Majikoi, the
System.dat settings (screen, font, boot script, tables). `Game::open` refuses a generation that
does not play yet and says why. See [adding-a-game.md](adding-a-game.md).

**Shared and per generation.** What one engine generation's exe does on its own lives in that
generation's folder under `src/games/<game>/`; everything else is shared:

| Generation | Builtins (`ScriptVm::call_builtin*`) | `Game` & UI features of its own |
|---|---|---|
| マジこい！ (2009) | `games/majikoi/script_vm_majikoi.cpp` | `majikoi_save_screen.cpp`, `majikoi_extras_screen.cpp`, `majikoi_config_screen.cpp` |
| まじこいＳ (2012) | `games/majikoi_s/script_vm_majikoi_s.cpp` | Reuses Majikoi screens through `GameProfile::ui_number` / `ui_text` / `ui_button_row`, `.nmv` overlays (`formats/nmv.cpp`), archive movies |
| まじこいＡ (2016) | `games/majikoi_a/script_vm_majikoi_a.cpp` | Multi-part folder (`PackList.dat` per part); in progress |
| Aozora (2006) | `games/aozora/script_vm_aozora.cpp` | `game_aozora.cpp` (shake, CMessageBox, emitters), `aozora_config_screen.cpp`, `aozora_event_chart.cpp`; shares `ui/classic/` save/backlog/extras with Parfait |
| Parfait (2005) | `games/parfait/script_vm_parfait.cpp` | `game_parfait.cpp` (effect objects, title, scenario start), `game_ui_parfait.cpp` (title, map, day effect), `parfait_config_screen.cpp`, `parfait_event_sheet.cpp`; shares `ui/classic/` save/backlog/extras with Aozora |

Shared: the VM loop and helpers (`vm/script_vm.cpp`, `vm/script_vm_shared.h`), formats (`formats/`),
audio/movie (`media/`), the draw list, transitions, layer / stand views (`game/`), and shared UI
plumbing (`ui/game_ui.cpp`, `ui/confirm_window.cpp`, `ui/ui_shared.h`, `ui/classic/`). A new game of
a known generation needs only its data; a new generation gets its own `games/<name>/` folder.

## Per-generation rules and `generation` branches

**Rule:** New per-game **numbers** (limits, offsets, frame counts, fade durations, table columns,
system-voice IDs, colours) go into `GameProfile::Rules` (`include/profile.h`, populated by
`GameProfile::rules_for` in `src/engine/profile.cpp`, accessed as `profile().rules`), never into a
new `generation ==` branch. A new game or generation should mostly need its case in `rules_for`.

`Generation::Unknown` is a folder the profile could not identify (an unsupported NeXAS game, or a
renamed or modded install). It gets the `Rules` defaults, which are Majikoi's, the most complete
generation. Before Phase B, a few branches written as `!= Majikoi` sent Unknown down the
Aozora/Parfait values instead. Those values were the system SE ×1.0 scale, the last autosave
file 109, and the 16 ms auto-wait poll. Now Unknown follows Majikoi throughout.

Every `generation` branch across `src/OpenNeXAS.Core/src/` is classified below as either **number**
(moved to `GameProfile::Rules` or `GameProfile`) or **behaviour** (distinct code paths kept for
per-generation hooks):

| File | Function | Kind | Rules field / Notes |
|---|---|---|---|
| `engine/engine.cpp` | `Engine::open` | number | `rules.history_limit` (200 / 100 / 64) |
| `engine/engine.cpp` | `Engine::stand_place` | number | `rules.stand_y_offset` (0 / 0 / +8) |
| `engine/engine.cpp` | `Engine::event_character` | number | `rules.event_char_col` (7 / 7 / 8) |
| `engine/engine.cpp` | `Engine::capture` | number | `profile_.save_comment_bytes`, `profile_.default_save_font_color` |
| `engine/settings.cpp` | `Settings::set_profile_defaults` | number | `rules.default_volume` (0.5 / 1.0 / 1.0) |
| `vm/script_program.cpp` | `ScriptProgram::analyse` | number | `rules.call_local_builtin` (0x16c / 0x0b8 / none) |
| `game/game.cpp` | `Game::step_cursor` | number | `rules.cursor_idle_hide_ms` (3000 / 5000 / 5000) |
| `game/game.cpp` | `Game::show_bgm_toast` | number | `rules.bgm_toast_note_y` (4 / 3 / 4) |
| `game/game_choices.cpp` | `Game::play_system_se` | number | `rules.system_se_scale` (192/256 / 1.0 / 1.0) |
| `game/game_draw_ui.cpp` | `Game::draw_message_items` | number | `rules.default_glyph_fade_frames` (0 / 6 / 6) |
| `game/game_draw_ui.cpp` | `Game::resolve_legacy_interface` | number | `rules.backlog_middle_frame`, `rules.backlog_bottom_frame` |
| `game/game_draw_world.cpp` | `Game::step_duck` | number | `rules.se_duck_step` (1 / 4 / 1) |
| `game/game_movie.cpp` | `Game::begin_exit` | number | `rules.exit_fade_ms` (1500 / 1500 / 2000), `rules.sysvoice_exit` (-1 / 15 / 14) |
| `game/game_saves.cpp` | `Game::autosave` | number | `rules.last_autosave_slot` (119 / 109 / 109) |
| `game/game_text.cpp` | `Game::apply_face_changes` | number | `rules.face_fade_ms` (0 / 200 / 333) |
| `game/game_text.cpp` | `Game::advance` | number | `rules.voice_kill_fade_ms` (200 / 0 / 200) |
| `game/game_text.cpp` | `Game::step` | number | `rules.wave_shift` (6 / 6 / 3), `rules.auto_wait_poll_ms` (250 / 16 / 16) |
| `game/game_transitions.cpp` | `Game::rule_blend` | number | `rules.white_transition_fill` (0 / 0 / 255) |
| `game/game_vm.cpp` | `Game::open_system_menu` | number | `rules.sysvoice_save`, `rules.sysvoice_load`, `rules.sysvoice_config` |
| `games/aozora/game_aozora.cpp` | `Game::step_aozora_shake` | number | `rules.shake_phase_step` (0x2000 / 0x2000 / 7282) |
| `games/majikoi/majikoi_save_screen.cpp` | `SaveScreen::rows_of` | number | `rules.save_list_rows` (119 / 109 / 109) |
| `ui/game_ui.cpp` | `ui_colour` | number | `rules.ui_save_comment_color` (0xFFFFFF / 0xD8F0FF / 0xFFFFFF) |
| `ui/game_ui.cpp` | `ScrollBar::width` | number | `layout.scroll_bar_width` |
| `ui/game_ui.cpp` | `LegacyConfigScreen::draw` | number | `rules.legacy_config_{panel_bg,border,track_bg,track_fill}` |
| `engine/engine.cpp` | `Engine` helpers (`find_visual_row`, `event_date`, `stand_pos`, `load_stand_table`), `open`, `read_any`, `find`, `load_table`, `stand_place`, `pieces`, `background`, `apply_stand_suffix`, `music_entries`, `event_entries`, `visual_thumbnail`, `font_colors`, `char_color_group`, `set_unlock_all`, `event_info`, `bgm_table_row`, `process_audio`, `capture`, `restore` | behaviour | Per-generation table schemas, archive/mask resolution, unlock flag indices, audio/save serialization |
| `engine/support_check.cpp` | `check_support` | behaviour | Majikoi variable-column `.dat` validation |
| `vm/script_program.cpp` | `normalize_opcode` | behaviour | Legacy opcode renumbering (Parfait/Aozora) |
| `vm/script_vm.cpp` | `screen_ms`, `stand_ms`, `resume`, `call_function`, `jump_local`, `return_from_function`, `show_message` | behaviour | Frame timing formula, sys-var arg/result routing, label search, top-level return, auto-face |
| `games/majikoi/script_vm_majikoi.cpp` | `call_builtin` | behaviour | Top-level dispatch to `call_builtin_aozora` / `call_builtin_parfait` |
| `game/game.cpp` | `active_control_buttons`, `active_system_buttons`, `open`, `apply_settings`, `update_cursor`, `step_cursor`, `toggle_panic_mode`, `draw_bgm_toast`, `draw_day_window` | behaviour | Bar button tables, pin/option wiring, cursor auto-hide rules, panic pause, toast/day-window drawing |
| `game/game_backlog.cpp` | `open_backlog` | behaviour | Dispatches classic generations to `ClassicBacklogScreen` |
| `game/game_bars.cpp` | `hover_bar_buttons`, `bar_button_at`, `bar_short_label`, `update_control_bar`, `save_bar_allowed`, `draw_save_bar`, `save_bar_pointer`, `handle_bar_click`, `run_bar_action`, `mode_bar`, `step_mode_bar_state`, `handle_mode_bar_click` | behaviour | Majikoi `Interface.spm` bars vs classic `aozora_draw_bar` / dock / option keys |
| `game/game_choices.cpp` | `show_choices`, `choice_at`, `pick_choice`, `close_choices`, `step_choice`, `draw_choice` | behaviour | Choice layout, triangular fade vs Majikoi counter, glow, backlog logging |
| `game/game_draw_ui.cpp` | `draw_message_items`, `resolve_legacy_interface`, `draw_overlay` | behaviour | Message frame/underline/name/wait-icon/mode-bar drawing, legacy `.ani` fallback, Aozora help chips |
| `game/game_draw_world.cpp` | `draw_layer`, `follow_wave`, `animated`, `second_pass`, `draw_second_pass`, `layer_z`, `stand_z`, `draw_world` | behaviour | Wave margin/follow, `.ani` tick driving, Z-order/second-pass, Aozora overlays/spot/emitters, Parfait effects |
| `game/game_input.cpp` | `pointer`, `wheel`, `handle_bound_key`, `key` | behaviour | Per-exe mouse/wheel/key/F9/skip-jump/hold-skip mappings |
| `game/game_modes.cpp` | `hover_button`, `run_input_function` | behaviour | Button hover SE, hold-to-skip vs toggle-skip input functions |
| `game/game_movie.cpp` | `start_movie`, `update_movie`, `draw`, `begin_exit`, `draw_exit`, `request` | behaviour | Movie fast-skip/volume/cursor, panic caret, exit screen animation, voice mute switches |
| `game/game_saves.cpp` | `save_slot`, `load_slot`, `show_restored`, `play_voice`, `play_system_voice` | behaviour | Aozora choice-undo stack, save/load info notice, voice volume scaling, system-voice option keys |
| `game/game_text.cpp` | `start_typing`, `on_typing_done`, `step_wait_icon`, `advance`, `step_hold`, `step` | behaviour | Typing pacing/stand wait, click-fast, 61-frame hold, shake/effect stepping, day-window toggle |
| `game/game_textures.cpp` | `toggle_save_bar_pin`, `show_help`, `draw_info` | behaviour | Pin option persistence, Aozora `HelpChip` sizing, `CInfoMessage` bar |
| `game/game_transitions.cpp` | `wave_blend` | behaviour | Aozora wave-wipe phase formula |
| `game/game_vm.cpp` | `can_save`, `return_to_title`, `continue_vm`, `run_next_choice_jump`, `start_extra`, `open_system_menu`, `present`, `update_stands` | behaviour | Extra-mode save/replay rules, title reset, replay script name, event chart, stand slide math |
| `games/aozora/game_aozora.cpp` | `draw_notice_box` | behaviour | Aozora-only `CMessageBox` guard |
| `games/majikoi/majikoi_save_screen.cpp` | `draw`, `pointer`, `draw_panel`, `group_style`, `draw_item` | behaviour | Legacy fallback styling inside `SaveScreen` |
| `games/majikoi/majikoi_extras_screen.cpp` | `page_of`, `opened_frame_`, `draw_item`, `draw_page`, `draw_bars`, `draw_panel`, `help_at` | behaviour | Legacy fallback styling inside `ExtrasScreen` |
| `ui/classic/classic_kit.cpp` | `ao_system`, `text_decoration` | behaviour | Parfait hardcoded button/bar table vs Aozora `System.dat`/`Button.dat` |
| `ui/confirm_window.cpp` | `step`, `draw`, `button_at`, `confirm` | behaviour | Per-generation `CCheckWindow` layout, animation, and option keys |
| `ui/game_ui.cpp` | `ui_colour`, `ScrollBar::{draw,track,in_button}`, `draw_help_chip`, `LegacyConfigScreen::draw`, `make_{save,config,extras}_screen`, `make_save_dock` | behaviour | Screen factory routing and legacy palette/widget fallback |

## Multi-game folders

Some releases pack several independent NeXAS games into one directory that shares common media
archives (`Bgm.pac`, `Stand.pac`, `Visual.pac`, `System.pac`, `Effect.pac`, …) while giving each
part its own `System.dat` table archive (for example `まじこいＡ－１.pac` … `まじこいＡ－５.pac`),
its own `PackList.dat` naming `Script<n>` and `Voice<n>`, and its own executable.

- **Core part model (`GamePart`, `GameProfile::list_parts`)**: a part is a `(game_dir, system_archive)`
  pair. `GameProfile::list_parts(game_dir)` (exposed over the C API as `nexas_game_parts(game_dir)`
  and `{"Op": "Parts", "GameDir": …}` on `NexasEngine`) scans non-overlay `.pac` archives
  (excluding `Update*`, `Classic`, `Reorder*`) that hold a `System.dat` entry:
  - **Single-game folders** (`0` or `1` base `System.dat` archive, such as `Config.pac` or
    `Table.pac`): return one part with `system_archive = ""`, preserving the existing folder open path.
  - **Multi-game folders** (`2` or more base `System.dat` archives): return one part per archive
    with its `Id`, `Title`, `Exe`, `SystemArchive`, `Generation`, and `Playable` read from that
    part's `System.dat`.
- **Opening and archive isolation (`Engine::open`, `nexas_game_open_part`)**: `Engine::open` and
  `Game::open` take an optional `part` selector (empty for single-game folders, or matching a
  part's `SystemArchive` stem or `Id`). `nexas_game_open` remains unchanged for single-game folders;
  `nexas_game_open_part` and `{"Op": "Open", "GameDir": …, "SaveDir": …, "Part": …}` open a chosen
  part. When a part defines an archive list (such as `PackList.dat`), `Engine::open` keeps only that
  part's `SystemArchive` and the archives named in its `PackList.dat` / `System.dat` (in table
  order until verified from code), so sibling parts' table, script, and voice archives are never
  mounted together.
- **Frontend library and save isolation (`GameLibrary`, `LibraryView`, `MainView`)**: UI only.
  When adding a folder, `GameLibrary` queries `nexas_game_parts`:
  - A single-part folder produces one `LibraryGame` (`Part = ""`) using the existing save directory
    `%APPDATA%/OpenNeXAS/<folder>`, with the game's `settings.json`.
  - A multi-part folder produces one `LibraryGame` per part, titled from `System.dat` and using that
    part's `.exe` icon, with saves, `global.json`, and `settings.json` isolated under
    `%APPDATA%/OpenNeXAS/<PartId>/` (keyed by `Id`, e.g. `MAJIKOI_A1` … `MAJIKOI_A5`).
- **Headless tools**: `nexas_tools`, `nexas_run`, `nexas_api_test`, `tests/sweep.ps1`, and
  `tests/builtins.ps1` accept `--part <id|archive>` (`-Part` in PowerShell) to target one part.

## Tools

See [tools.md](tools.md) for all of them (`nexas_tools`, `tests/sweep.ps1`, `tests/newgame.ps1`).

- `nexas_run <game> [file] [function] [waits] [--sweep]`: runs the VM headless and prints every
  message, wait and choice. Its output was identical to the earlier C# VM's over 40,000 waits of マジこい！.
- `nexas_api_test <game> <save dir> [waits]`: exercises the C API. It boots System.bin, starts a
  new game and reaches CharSelect after 9,772 lines; then it runs the player 20 s into the first
  lines and fails if the mixed sound stays silent.

## Still in the frontend

- **Glyph rasterisation**: the core lays text out, but the frontend's font draws the glyphs. MS
  Gothic is used where installed; other systems fall back to another font, so glyph shapes can
  differ.
