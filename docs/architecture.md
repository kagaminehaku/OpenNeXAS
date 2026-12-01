# Architecture

OpenNeXAS reimplements the NeXAS engine. Everything the game does lives in the C++ core
(`src/OpenNeXAS.Core`, library `nexas_core`); a frontend only draws, plays sound and forwards
input. The C# Avalonia app (`src/OpenNeXAS.Player*`) is one such frontend.

```
 frontend (C# Avalonia: Windows, Linux, Android)          nexas_core (C++17)
 ─────────────────────────────────────────────           ─────────────────────────────────────────
 each frame:  step(dt, voice playing, bgm playing) ───►   Game   (game.cpp, game_ui.cpp)
              draw() → draw items ◄────────────────────     VM pacing, typewriter, auto/skip, waits
              events() → requests ◄───────────────────      animation clock (fades, moves, shakes,
 input:       pointer / wheel / key ─────────────────►      transitions), message window, bars,
 textures:    texture(id) → file + effect, read_file          choices, backlog, save/load, config,
              apply_effect / image decode / rule blend        extras screens, tooltips, cursor
                                                          Engine (engine.cpp)
                                                            archives, Config tables, asset lookup,
                                                            audio decisions, saves, global data
                                                          ScriptVm, SceneState, MessageText,
                                                          DatTable, SpmFile, PAC/GRP/compression
```

## The frame

1. `nexas_game_step(dt, voice_playing, bgm_playing)` advances the game clock: typewriter, timers,
   auto / skip, and the VM when a wait ends.
2. `nexas_game_draw` returns the frame as an array of `NexasDrawItem` (`include/draw.h`), back to
   front:
   - sprite: a texture id plus source and destination rectangles, opacity, rotation and clip;
   - fill: a coloured rectangle;
   - text run: already laid out; `sx` is the character width, `sy` the height;
   - group: transitions. The items between GroupBegin and GroupEnd are the old picture, which the
     frontend renders once, then fades or wipes with a rule mask (`nexas_game_rule_blend`).
3. `nexas_game_events` returns requests as JSON:
   - audio: `play`, `stop`, `stopall`, `setvolume`, `master`;
   - window and cursor: `fullscreen`, `cursor`, `quit`;
   - files: `thumbnail {Path}`, `screenshot {Dir}`.
4. Input goes back with `nexas_game_pointer`, `nexas_game_wheel` and `nexas_game_key`, all in
   800×600 game coordinates. Key names follow Avalonia's `Key` enum.

A texture id maps to `{Archive, File, Keyed, Effect}` (or `{Path}` for save thumbnails on disk).
The frontend decodes the file once, PNG/BMP with its toolkit and GRP or keyed BMP with
`nexas_image_decode`, and applies the effect with `nexas_image_apply_effect`.

Menu-style commands (start a script, save/load a slot, toggle auto/skip, list scripts or events)
go through `nexas_game_call` with JSON `{"Op": …}`. Engine queries are in `engine_call.cpp`.

## Where things go

| Kind of work | Place |
|---|---|
| File formats, VM, builtins, text codes | `Engine`, `ScriptVm`, `formats.cpp`, `scene.cpp` |
| What the screen shows and when (layout, timing, animation, screens, input rules) | `Game` (`game.cpp`, `game_ui.cpp`) |
| Settings (config screen) | `Settings` (`settings.cpp`), `settings.json` shared by all games |
| Decoding pictures, drawing, sound output, window, file dialogs | the frontend |

A new game or engine version should need changes only in the core: its data (System.dat,
Button.dat, Interface.spm), and builtin or layout differences recorded per engine version.
`Engine::open` reads the folder's `GameProfile` (`profile.cpp`) first: the NeXAS generation
(Parfait, Aozora, Majikoi: different tables, sprites and builtin ids) and, for Majikoi, the
System.dat settings (screen, font, boot script, tables). `Game::open` refuses a generation that
does not play yet and says why. See [adding-a-game.md](adding-a-game.md).

## Tools

See [tools.md](tools.md) for all of them (`nexas_tools`, `tests/sweep.ps1`, `tests/newgame.ps1`).

- `nexas_run <game> [file] [function] [waits] [--sweep]`: runs the VM headless and prints every
  message, wait and choice. Its output was identical to the earlier C# VM's over 40,000 waits of マジこい！.
- `nexas_api_test <game> <save dir> [waits]`: exercises the C API. It boots System.bin, starts a
  new game and reaches CharSelect after 9,772 lines.

## Still in the frontend

- **Audio decoding and mixing**: NVorbis with a C# mixer, plus per-platform output (WaveOut,
  PulseAudio, AudioTrack). Moving it into the core needs a Vorbis decoder.
- **Glyph rasterisation**: the core lays text out, but the frontend's font draws the glyphs. MS
  Gothic is used where installed; other systems fall back to another font, so glyph shapes can
  differ.
