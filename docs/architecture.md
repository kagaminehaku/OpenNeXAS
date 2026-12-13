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
go through `nexas_game_call` with JSON `{"Op": …}`. Engine queries are in `src/engine/engine_call.cpp`.

## Source layout (`src/OpenNeXAS.Core/src/`)

| Folder | What lives there |
|---|---|
| `src/formats/` | File format readers & codecs: PAC archives, GRP/image ops, compression, `.dat`/`.spm`, Shift-JIS/UTF-8 text, script loader, JSON |
| `src/vm/` | Script VM loop, program container, and shared builtin helpers (`script_vm.cpp`, `script_program.cpp`, `script_vm_shared.h`) |
| `src/engine/` | `Engine`, `SceneState`/`MessageText`, `GameProfile`, `Settings`, `support_check`, and JSON engine calls |
| `src/media/` | Audio mixer (`audio_mixer.cpp`, `minimp3.cpp`) and MPEG/movie decoding (`mpeg_video.cpp`, `movie.cpp`) |
| `src/game/` | `Game` split by responsibility: VM driver, textures, transitions, line effects, text/typewriter, modes, saves, choices, bars, backlog, input, world/UI drawing, movies |
| `src/ui/` | Shared screen plumbing (`ui_shared.h`, `game_ui.cpp`, `confirm_window.cpp`) |
| `src/ui/classic/` | Shared UI kit and screens for Aozora (2006) & Parfait (2005): `classic_kit`, `ClassicSaveScreen`, `ClassicBacklogScreen`, `ClassicExtrasScreen` |
| `src/games/majikoi/` | Majikoi (2009) builtins (`script_vm_majikoi.cpp`) and screens (`majikoi_save_screen.cpp`, `majikoi_extras_screen.cpp`, `majikoi_config_screen.cpp`) |
| `src/games/aozora/` | Aozora (2006) builtins (`script_vm_aozora.cpp`), effects (`game_aozora.cpp`), config (`aozora_config_screen.cpp`), and event chart (`aozora_event_chart.cpp`) |
| `src/games/parfait/` | Parfait (2005) builtins (`script_vm_parfait.cpp`), effects (`game_parfait.cpp`), title/map/day screens (`game_ui_parfait.cpp`), config (`parfait_config_screen.cpp`), and event sheet (`parfait_event_sheet.cpp`) |
| `src/nexas_api.cpp` | C ABI boundary exported to frontends (`include/nexas_api.h`) |

## Where things go

| Kind of work | Place |
|---|---|
| File formats, VM, builtins, text codes | `src/formats/`, `src/vm/`, `src/engine/` (`Engine`, `SceneState`, `ScriptVm`) |
| What the screen shows and when (layout, timing, animation, screens, input rules) | `src/game/`, `src/ui/`, `src/ui/classic/`, `src/games/<game>/` |
| Settings (config screen) | `Settings` (`src/engine/settings.cpp`), `settings.json` shared by all games |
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
| Aozora (2006) | `games/aozora/script_vm_aozora.cpp` | `game_aozora.cpp` (shake, CMessageBox, emitters), `aozora_config_screen.cpp`, `aozora_event_chart.cpp`; shares `ui/classic/` save/backlog/extras with Parfait |
| Parfait (2005) | `games/parfait/script_vm_parfait.cpp` | `game_parfait.cpp` (effect objects, title, scenario start), `game_ui_parfait.cpp` (title, map, day effect), `parfait_config_screen.cpp`, `parfait_event_sheet.cpp`; shares `ui/classic/` save/backlog/extras with Aozora |

Shared: the VM loop and helpers (`vm/script_vm.cpp`, `vm/script_vm_shared.h`), formats (`formats/`),
audio/movie (`media/`), the draw list, transitions, layer / stand views (`game/`), and shared UI
plumbing (`ui/game_ui.cpp`, `ui/confirm_window.cpp`, `ui/ui_shared.h`, `ui/classic/`). A new game of
a known generation needs only its data; a new generation gets its own `games/<name>/` folder.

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
