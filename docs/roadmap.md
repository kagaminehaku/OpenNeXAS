# OpenNeXAS roadmap

An open reimplementation of the NeXAS visual novel engine. The C++ core runs the game's own
scripts; the Avalonia frontend only draws and plays sound. The reference is
真剣で私に恋しなさい！ (まじこい.exe): every value is read from the original executable, not
measured from screenshots. Details for each item, with the exe addresses it was read from, are in
[engine-notes.md](engine-notes.md).

Struck-through items are done; the others are still planned.

Status (13 Dec 2026): all three generations play end to end with complete function-by-function exe audits (`A1`–`A8`, `P1`–`P10`, `K_world_draw`) —
Majikoi 210 / 210 scenes (112,661 lines, 140 choices, 56,929 audio files),
Aozora 175 / 175 scenes (45,008 lines),
Parfait Re-order 181 / 181 scenes (39,306 lines).

## Foundation and file formats

- ~~.pac archives read and decompressed (`nexas_tools arccheck`)~~
- ~~Config .dat tables with column headers; System.dat read column by column where the exe reads it~~
- ~~.spm sprites, including the animation tables (UI ids are animation ids, not frames)~~
- ~~Game profile and generation detection (Parfait / Aozora / Majikoi)~~
- ~~Tools: nexas_tools (probe, arccheck, datcheck, dat, spm, opcheck, calls, code, scenes, extract, list), reverse-engineering scripts, scene sweep~~
- ~~Save / load of the engine state, read-line tracking, global flags~~

## Script VM

- ~~All 60 opcodes and every builtin Majikoi calls (158), each from its handler in the exe~~
- ~~Effect waits, global lists, timed choices, auto / skip stops, menus, cursor~~
- ~~System.bin hover callback (function 4): 0x0ab's function run on hover, click, cancel, wheel~~
- ~~0x139 afterimages: how the copies move and fade~~
- ~~Queued sprite actions (the `queued` flag of 0x064 / 0x065 / 0x130 / 0x13a / 0x13b)~~
- ~~0x102's effect (persistent screen trail feedback buffer; Majikoi's call `(50, 0, 0)` disables it)~~

## Graphics and effects

- ~~Every transition class computed per pixel: fade + zoom, cross-fade, rule, scroll, scroll cross-fade, curtain, wave, mosaic, turn~~
- ~~Draw order, stand depth and the camera (System.dat 54-56)~~
- ~~Fade blit modes; screen white, wave, blur; background darken~~
- ~~Sprite waves (0x05c / 0x134) and 3D turns in perspective, sprite and full screen~~
- ~~Image effects: grey, sepia, add, multiply, negative, flips~~
- ~~Movies: MPEG-1 video with Layer II sound~~
- ~~Draw group 0x40: the second pass used by the title buttons~~
- ~~Culling of a picture turned past 90° (none: D3DCULL_NONE)~~
- ~~Sprite wave: kept in saves; none on a turned sprite; the row cut of a scaled one~~
- ~~Screen shake 0x0f5 as the exe moves it (flags pick the direction, the amplitude dies away, world and message window offsets, endless shakes kept in saves)~~
- ~~0x0f8: the second row wave (rows moved up and down), not a shake~~
- ~~Module audit fixes: stand offsets (0x127 queued / wait), stand slot swap (0x123), entry slides (0x120 / 0x121), face row stand swap (0x159), sprite shakes (0x131 / 0x05b), 0x06f as a wait, crossfade blend, BGM track volume, SE loop flag, control bar zone~~
- ~~Message wrapping: indent under an opening bracket, line-break rule with row stretch~~
- ~~Saves keep screen effects, looping sounds and the BGM volume~~
- ~~Stands while a transition runs; the audit's high, medium and low items (ref code/organized/_audit/_SUMMARY.md, rounds 3-5)~~
- ~~Texture alpha~~ (sprites keep it in 0x517230, as the player does; 0x5177c0's diffuse-only alpha is for pictures without alpha). Second BGM kept in saves (0x451f40).
- ~~Speed and radial lines (0x107 / 0x108)~~, ~~second BGM 0x17f / 0x181 / 0x183 / 0x185~~, ~~config ink-box centring~~, ~~@l / @c / @p / @t / @f / @r~~, ~~choice keys~~ (all from the exe; Majikoi never calls the first two)

## Text and message window

- ~~Text timing and `@w` waits; read lines shown at once~~
- ~~Message font size group, row pitch, row inset, underlines~~
- ~~Click-wait icon, read mark and ENTER mark with their fades~~
- ~~Holding the button (or pad A) for 61 frames makes the text go on by itself~~
- ~~Glyph placement by GDI's tmAscent (GetGlyphOutline metrics; `GlyphTop` verified 0 in exe)~~
- ~~Speaker name (`CNameWindow` from System.dat cols 34–35, 138, 140–149, size group 7, per-character `FontColor` + 4-mode gradient `[0x632990]`)~~

## Interface

- ~~Control bar, system bar, auto / skip bar positions and buttons from Button.dat~~
- ~~Choice menu layout (width, spacing, centring)~~
- ~~Backlog: entries, voice icons, pointer box, fades, history of 200 lines~~
- ~~System-screen backdrop (colour + Interlace.png, fading in)~~
- ~~Inside a choice item: box caps, unselected offset, text position~~
- ~~Slide-in of the bars (control, system, auto / skip: 8 frames up and in)~~ (~~staggered entry of choice items~~)
- ~~Auto and skip speeds: the exe's waits (glyph count × auto speed, skip every 8 - speed frames)~~
- ~~Punctuation wait (、。… four times as long, on by default)~~
- ~~Scroll bar (backlog, save / load list, config): track, thumb, arrows and their glows, slide-in, clicks, wheel, dragging~~
- ~~Backlog: the text's own fade, `@s` sizes~~

## System screens

- ~~Save / load list: 99 slots + autosave rows, 10 shown, number digits, NO DATA / comment / date, hover glow, NEW icon, title bar, tab bar jumps~~
- ~~The shared backdrop under the backlog and the save / load list~~
- ~~Save / load: the hovered slot's panel with the thumbnail (CSaveInfo)~~
- ~~Save / load: slide-in, move / delete, overwrite and load confirmations, button hover look, edit comment~~
- ~~The save bar in play (right edge: opening, pinning, saving and loading from it), protecting slots~~
- ~~Autosaves (0x2c: the AUTO rows shift down, the newest on top)~~
- ~~Config menu: the four pages as one scrolling column, tabs jumping to each page, slide-in, title and tab bars, the shared backdrop~~
- ~~Config menu: which rows are buttons, radio groups, checks, key boxes or sliders, their pages and slider ranges; the exe's defaults~~
- ~~Config menu: the controls' own look and hover, what the opacity / volume / effect-speed values do, font type buttons, the sample message, the menu speed (row 95), the other config strings (rows 1-27, FontColor defaults, System.dat defaults)~~
- ~~Message window fading in and out at the window effect speed~~
- ~~0x157 / 0x158 as the exe's window open / close (the plain frame chosen by 0x157's argument, the script waiting for the fades, text without a window)~~
- ~~Confirmation dialogs (save, load, move, delete, defaults, previous / next choice, title, quit)~~
- ~~Info line at the bottom left (CInfoMessage): box, colours, opening / closing, sticky prompts~~
- ~~Confirmation dialogs: the system voice (needs a mascot; マジこい！ has none)~~
- ~~Extras: one screen for CG / music / 回想 / event modes — page layout, unlocks from the scripts' lists, thumbnails (panned CG thumbnails, track and event names), scroll bar, title / mode / sound bars, play list marks, CG viewer, 回想 and events run through ReplayMode.bin / EventMode.bin~~
- ~~Extras: slideshow bar, viewer input and crossfades, event info panel (character mode: no data in マジこい！)~~
- ~~Extras: sound bar play / previous / next and the play list (positions, auto advance after one loop)~~
- ~~Extras: mode switch (old page counting back, new page with a crossfade, opening crossfade), numbered play-list markers, click sounds (CG variant cycling and a scroll fade do not exist; tab voices are silent here)~~
- ~~Extras: keyboard moves in the list~~

## Audio

- ~~Ogg Vorbis decoding and mixing in the C++ core (stb_vorbis); every .ogg decodes to its exact sample count~~
- ~~BGM, SE, voice channels, volumes, voice-wait for auto mode~~
- ~~PlayBgm fade-in time unit (0x180): × 3 / 5 frames in the BGM constructor~~

## Platforms and other games

- ~~Windows desktop player~~
- Linux with a GUI (CI builds self-contained `linux-x64` via CMake; only tested headless in WSL so far)
- Android APK on a real device or emulator (signed APK with `arm64-v8a` + `x86_64` builds cleanly; runtime test pending)
- ~~Aozora generation (.ani sprites, 0x80-byte System.dat — native UI screens, `CHelpChip`, `@` codes, layout & input from `Aozora.exe`)~~
- ~~Parfait generation (Table.pac, *Info.dat records — native UI screens, `0x01c` effects, `@` codes, 20×30 font/wrap/shadow, bg modes 9–11, audio & input from `Parfait.exe`)~~

## Planned

- A Vulkan renderer of its own (as OpenShiina's, MoltenVK on macOS) in place of Avalonia's Skia:
  the per-pixel effects (rule, mosaic, wave, tinting, masks) computed on the GPU instead of the
  CPU, and room for upscalers (FSR 1, Anime4K). Today the core's draw list is drawn by
  `GameCanvas` through Avalonia (Skia on OpenGL ES / ANGLE / OpenGL) and the effects are computed
  on the CPU.
- Importing the original games' saves into OpenNeXAS's JSON saves (one way):
  1. the shared data first: unlocked CGs and music, read lines, global variables, config;
  2. then the slots: the original keeps the position as a label, a line and a call counter, so
     the scene is rebuilt by running the script from the label to the saved message.
  Needs real save files from each game to check against, byte by byte. Aozora's `Save%03d.dat`
  layout is already described by its exe audit (A3); cintaiakureader did the slot part for
  Majikoi S.
