# Engine notes

What まじこい.exe (Majikoi generation, image base 0x400000) has shown about the engine, with the
addresses to read it again. A value OpenNeXAS takes from here is the exe's, not a guess; what is
still measured on screenshots or not understood is listed at the end. The tools to read the exe
are in [tools.md](tools.md) ("tools\re").

## Entry points

| What | Where | Notes |
|---|---|---|
| Script VM step | 0x51fa10, opcode table 0x5201fc (60 cases) | registers R0-R3 at VM+0x1f8, pc at +0x208 |
| Builtin dispatcher | 0x43d620: `cmp eax,0x194; jmp [eax*4+0x440cf0]` | one slot per builtin id; result in R0 only via 0x43d99a / 0x43d74d |
| Text codes (@k, @a, @e, @s…) | switch at 0x469d80 | @k mode 2 (no click wait), @a 0x10, @e 0x20, @sWWHH character size |
| Image effects | switch at 0x422847 → a blit flag for the Direct3D draw (sprites 0x517230, picture alpha kept; 0x5177c0 for pictures without alpha, see Fade modes) | 1 darken (0x10), 2 whiten (0x20), 3 sepia and 5-8 grey × colour (0x1000, pixel shader 0x632d14), 4 grey (2, shader 0x632d18), 9 multiply (0x400, diffuse), 10 add (0x800, specular), 11 negative (0x8000, white quad INVDESTCOLOR / ZERO); flags 0x10000 / 0x20000 flip, 0x40000 inherit; any other number draws plainly (A-1 `0x4ad682`, S `0x4f0929`: `cmp eax, 0xa; ja`), and Majikoi S and A scripts do pass 100 |
| What the script waits for | 0x57eeec + type | screen 0x80, zoom 0x100, stand 0x200, window 0x400, SE 0x1000, BGM 0x4000, movie 0x8000, layer 0x200000 |
| Counters (tweens) | class CCounter, vtable 0x551808: step 0x41dea0, value 0x41e120 | mode 0 linear, 1 accelerate (total n(n+1)/2), 2 decelerate, 3/4 repeat (4: value from → to → from on the cos table 0x68b808, 0x41e15f), 5/6 one-shot |
| Play state block | 0x57f148, 0xb34bc bytes, reset by 0x438430 (builtin 0x001) | layers 0x57f148 + 0x1c4 n, system variables 0x6311bc, skip flags 0x6311b9/ba, date 0x6323cc, save caption 0x630cb8 |
| System.dat | loaded by 0x401fe0 → 0x40e110 → 0x411d60 into 0x64a658 | see below |

## System.dat

System.dat is a column table (`DatTable`) with one row. 0x411d60 copies it column by column into
one struct at 0x64a658: a string column takes 0x1c bytes (an MSVC `std::string`), a number 4.
So every column has a fixed address, and the code that reads a column shows what it is for.
`tools\re\sysdat.py` lists every column with its address and the instructions that use it.
`tools\re\ctx.py --cols` names the columns in a disassembly.

The columns OpenNeXAS reads (`GameProfile`, `src/engine/profile.cpp`). The positions are relative to the
message window object [0x64a424], whose methods +0x4c / +0x50 return its x / y:

| Column | マジこい！ | Read at | Meaning |
|---|---|---|---|
| 0-3 | まじこい.exe, MAJIKOI, title, Ver1.01.0 | | exe, id, title, version |
| 11, 12 | 800, 600 | | screen |
| 13 | | | font |
| 65, 66 | System.bin, 0 | | the script run first, and its function |
| 81-102 / 103-113 | *.dat / *.spm | | tables and sprites |
| 117, 118 | 19, 426 | 0x468788, 0x44f631 | message window |
| 119, 120 | 144, 28 | 0x44f647, 0x44f636 | text box, from the window: 0x44f660 creates it at window + (144, 28) |
| 121 | 616 | 0x44f62b | text box width |
| 122 | 12 | 0x4690a3 | first row's top below the text box (messages, type & 3) |
| 123, 124 | 5, 6 | 0x45ef2d, 0x45ef4d | click-wait icon animation, unread / read line |
| 125 | 7 | 0x45f0ea | ENTER mark animation (@p; マジこい！ has none) |
| 126, 127 | 734, 140 | 0x45f024 | click-wait icon, from the window |
| 128 | 8 | 0x45f085 | read-mark animation |
| 129, 130 | 732, -18 | 0x45f072 | read mark, from the window |
| 133, 134 | -20, -46 | 0x45d2f9 | face graphic, from the window |
| 187 | 195 | 0x481d97 | control bar x; it opens while the pointer is in x >= this, 600 - bar height <= y < 600 (0x481f40) |
| 190 | 505 | 0x4840c7 | system bar (right click) x |
| 191-194 | 35, 430, 36, 430 | 0x4818e0, 0x481867, 0x483650, 0x4835d7 | auto / skip bar animation, x |
| 432-435 | 22, 30, 0, 8 | 0x468f5f | message text size group 2: glyph width, height, spacing, line gap |
| 456 | 22 | 0x463d02 | choice item width per character |

Read but not yet used by OpenNeXAS: 135-137 (window slide-in, 0x41ea8c), 140-143 (a 140-410 range, 0x43aeb2), 146-149 (46, 26 twice: offsets from an
object at 0x64a43c, 0x43a928), 163-167 (0x4297a7), 168-179 (backlog, 0x4655d5-0x465719, see
"Interface layout"), 180-190 and 195-200 (the other bars, 0x481e10-0x484140).

## Interface layout

**UI ids are animations.** Every Interface id in System.dat and in Button.dat columns 3-5 is an
index into Interface.spm's animation table, not a frame: 0x41afb0 looks one up. The table follows
the image names: u32 version (1), u32 count, then per animation a cp932 name, u32 step count, two
i32 (0 here) and steps of (i32 duration, i32 frame). Interface.spm stores it twice, identically.
0x529c80 steps an animation: the counter moves on by 1 a frame, each step lasts duration + 1
frames (0x529b40 sums them), looping wraps it. `SpmAnimation`, `Engine::spm_animation`. A fixed
offset does not work: animations 9-123 are frames + 19, 124-162 + 16, then they vary (163 / 164
and 225 / 226 are swapped pairs).

**Part flag and alpha** (CAnime 0x52a330): a frame drawn with blit 0 takes each part's flag and
alpha × the value >> 8; a non-zero blit is used as it is, with the caller's value, and the part's
alpha is ignored. Both message window frames (Interface.spm frames 0 / 1) have alpha 0 and are
drawn with 0x80 (0x468a40), so only the second rule shows them (`draw_frame_blit`); every other
Interface.spm part is alpha 256.

**Message text** (text object type 1, ctor 0x468d30 from 0x4458d3): size group 2 of the window-type
table 0x57d288 (0x1c-byte entries, [2] the group), columns 432-435: CreateFontA cell 30 high, 22
wide (0x46781c), a row 30 + 8 below the last (0x46b916). The first row is column 122 below the
text box (0x4690a3); MessageLine (column 116) is 2 below each row's cell (0x46c660, 0x46c81f).
Each glyph is a GetGlyphOutlineA bitmap (format 6, GGO_GRAY8) put at the cell's top + tmAscent -
gmptGlyphOrigin.y and left + gmptGlyphOrigin.x (0x467917 → +0x13c / +0x140); CreateFontA gets the
cell height (positive, so GDI's cell height: em = height × unitsPerEm / (usWinAscent +
usWinDescent), tmAscent = height × usWinAscent / that sum), half the width, weight 900, SHIFTJIS
(0x46781c). The frontend (`GameCanvas.CellMetrics`) puts the baseline there from the font's OS/2
table. Bold option 1 / 2 ([0x632994]) widens each bitmap by 1 / 2 pixels, adding it to itself
shifted (0x4679b6).

**A message with no window** (0x43ab88): its text object is made at (20, 200), 760 wide, then
moved to y 280 less half its surface's height (0x43ac39), so its rows are centred on y 280.

**Click wait** (object updated at 0x45ee80, drawn at 0x45efe0): while the game is in play
(0x632cec & 1), its sub-state (0x57eeec) is 4 (click wait), the window exists and the message is
finished, the icon fades in by 32/256 a frame and its animation (123, or 124 if the line was read
before) moves on a frame; otherwise it fades out by 32 on the frame it stopped. It is drawn at the
window + (126, 127). A line read before also gets the read mark (128) at the window + (129, 130)
with the window's opacity. @p (sub-state 8, 0x46b040) shows the ENTER mark (125) after the next
glyph, its alpha going 0 → 256 → 0 by 8 a frame.

**Holding the button** (0x43a090, +0x104 / +0x108): every frame the left button is pressed or held
(0x57ef03 & 5) over the screen, with a message window up (not the plain CG window with row 151 on)
and the pointer on no bar button, or pad A is held (0x57ef0c & 0x100), a counter goes up; anything
else resets it. From 61 frames on the click wait goes on by itself every frame: 0x469c00 completes
the text on one frame and the next line comes on the next. `Game::step_hold` (pad A = the key bound
to row A).

**Auto / skip bar** (0x481820 / 0x4835d7): animation 191 / 193 at x 192 / 194; fully open its top
is column 12 less the frame's height (0x481cdc, 600 - 30), sliding up as it opens over (32 -
[0x632ac8]) / 2 frames. Its pin and close buttons are Button.dat rows 30-31 (skip 33-34), the speed
slider row 32 (35: x 130, y 15, width 175, knob animation 228), all placed from the bar.

**Bars sliding** (CControlBar 0x481d87, CSystemBar 0x4840b7, CAutoModeBar 0x481857 / CSkipModeBar):
each has a mode-0 counter of max(1, (32 - [0x632ac8]) × 8 / 16) = 8 frames (+0x7c / +0x8c), moved
forward once a frame while open (state 2) and back while closed (state 5); the bar is drawn at
y = 600 - its value scaled to the bar's height (0x4842c5) with alpha its value scaled to 256
(0x45a420). Its x comes from System.dat (control 0x64af74, system 0x64af80, auto 0x64af88).

**Choices** (0x463d02 lays them out, item ctor 0x462e80, draw 0x463850): the item width is the
longest choice's cp932 bytes × column 456 / 2 + 20, at least 300; x = (800 - width) / 2; the items
are 50 apart and centred on y = 600 × 180 / 600 (260 when no message window exists). Each item is
built in the ctor from System.dat columns 245-250, which hold Interface animations 80-85 (box
left / middle / right, glow left / middle / right; 0x462fb0). The choices are 16 slots (0x6308b8,
64 bytes each): AddChoice (0x0a8, 0x44ae00) writes its text to slot `value`, replacing it, and the
menu shows the filled slots in slot order; the item's slot (+0x9c) is what R0 gets.
- Textures (0x463072-0x463540): A (+0x100) is the item's width × frame 80's height; B (+0x3c, the
  glow) is width + w(85) - w(82) × h(83). Frames 81 (on A) and 84 (on B) are repeated from x =
  w(83) while x < B's width - w(85), w(84) apart; then 80 and 83 at 0, 82 and 85 at B's width -
  w(85). Each texture cuts what passes its edges.
- States (+0x90, update 0x463670, draw 0x463850; counters CCounter 0x551808): 1 waits
  max(1, (32 - [0x632ac8]) × slot × 2 / 16) frames (counter +0x74 from 0 to that); 0x4639c0 then
  fades A in with blit 0x80 from that counter's value to 256 over max(1, 32 - [0x632ac8]) frames
  (state 3), and makes the text; 2 is shown: A plain, B added (blit 0x2000) in the glow colour;
  0x463910 fades A out from where it is to 0 over the same frames (state 6) and lets the item go.
  [0x632ac8] is メニューの演出速度 (Button.dat row 95), 16 at start; the player takes it from the
  setting for every system object (`menu_speed`, `menu_frames`).
- Glow: counter +0x130 (8 frames, 0 → 256) up while +0x168 is set, else down; pulse +0x14c (mode
  4, 64 frames) every frame; colour = the pulse's value from the glow counter (at 0) to 0 (half
  way) × interface colour 0 (columns 361-363) / 255, each channel's low byte (0x4636e3; the save
  list's glow 0x460bb0 is the same).
- Text: a CString of type 8 (window-type table entry 3: size group 8 = columns 456-459, 22 × 30;
  speed 32, so it shows at once) at x + 10, y + (B's height - column 457) / 2 (0x463aa5), in
  interface colour 1 if this slot was picked here before, else colour 2 (0x463a74). It fades in
  over 6 frames (+0xd4 0 → 6, alpha +0xd4 × 256 / 6, 0x469109 / 0x46945f) and out the same way
  when the item fades out (0x469b40).
- Picked before (0x454990 / 0x4547d0): per script, entries of the last Line opcode's operand (VM
  +0x20c, set at 0x51fe48) and 16 bytes, one per slot; `GlobalData::chosen` keeps them as bits.
- The menu (0x463ff0): state 3 takes no input until every item is shown. Then the first shown
  item whose B rectangle holds the pointer gets +0x168 (the old one loses it) and SystemSE_Cursor
  plays; a click on it records it, puts its slot in R0, plays SystemSE_Select and closes the menu
  (0x464370: every item fades out on its own). A timed choice that runs out puts -2 in R0 and
  closes it the same way. RunChoice's second argument set (and 0x57eec9 clear) lets a right-click
  cancel: R0 = -1 and SystemSE_Cancel (マジこい！'s calls pass 0; not done).
- System sounds (0x409590): SystemSE_Cursor, Select, Cancel, Fail, Menu, Save, Start, Mascot
  (names at 0x55286c) from System.pac, at システム音 (Button.dat row 156, [0x632970]).

**Buttons** (CButton, ctor 0x458a90, update 0x459110, draw 0x459410, hit test 0x459a20;
`ExeButton` in game.h): a Button.dat row's head (+0xc variable, +0x10 value) and three pictures:
column 3 while the variable holds the value (or without a variable), column 4 while it holds
another, column 5 under the pointer. Every frame the hover counter +0x100 (8 frames, 0 → 256) moves
up while +0x15c is set, else down, and the pulse +0x11c (mode 4, 64 frames) moves on. Under the
owner's alpha 256 the picture alone is drawn at that alpha; at 256 the picture, then column 5 at the
hover counter's alpha, or without column 5 the picture again added (blit 0x2000) in the glow colour
(the pulse from the hover value to 0 × interface colour 0). The hit area is column 5's frame, else
column 3's (0x459bb0); config rows (kind 12) only between y column 42 and 600 - column 42 - 35.
The pointer entering one (0x42d982) gives it the hover (the old one loses it), shows its help and
plays SystemSE_Cursor. CSlider (draw 0x464ec0): the knob (column 3) at the track's x + value ×
width / maximum, drawn and then added in the glow colour; hit from 6 left of the track to 6 past
its end, 12 above and below (0x465200); dragging sets (x - track + width / max / 2) × max / width,
kept in 0..max (0x465320). A click (or A) on the hovered object runs the button switch (0x4294b0,
table at 0x42958f); every handler leaves through 0x42bd3c, which plays system sound [esp + 0x14]:
1 (SystemSE_Select) unless the handler set 3 (refused) — so config clicks play SystemSE_Select. A
button whose vt+0xd0 is set plays 3 and does nothing.

**The English まじこい.exe** (Majikoi! Love Me Seriously! Ver0.9.0e, `Majikoi.exe`; `ProgramText`): まじこい.exe byte for byte,
build time included (`0x4a82609f`), but for the texts in .rdata and 21 bytes of code:
- `0x454b2c`: the font list takes `lfCharSet` 0 instead of 0x80 (`0x454b29` tells the two programs apart), and `0x4677fa`:
  `CreateFontA` asks for `ANSI_CHARSET`. So a single byte 0xA1-0xDF is a Latin-1 character, not half-width kana, and
  MotoyaLMaruM.ttf has symbols there: 0xA9 ☆, 0xAA ○, 0xAB △, 0xAC □, 0xB2 ♪, 0xD7 ×. The scripts use them (`Ran-ran-ru` +
  0xB2), and the BGM title's note `0x553240` is 0xB2. The core still reads and lays them out as half-width kana (the same half
  cell) and hands them to the frontend as U+00A1-U+00DF (`set_latin_font`).
- `0x45fcef`, `0x45fdd1`, `0x45feb8`, `0x4600bc`, `0x46012e`: places and widths in the save list's panel (CSaveInfo). None of
  it shows: the texts are drawn from x 145 on, on a picture as wide as the panel (`0x45fba5`), and System.dat column 41 makes
  that 145. The panel is the thumbnail alone.
- System.dat columns 36 / 37 are empty: no brackets around a name in the backlog.

**Confirmation window** (CCheckWindow, ctor 0x459c60, update 0x45a090; `ConfirmWindow` in
`ui/confirm_window.cpp`): type 0 save, 1 load, 2 move a save, 3 delete one, 4 defaults, 5 / 6 previous / next
choice, 7 title, 8 quit. Its setting is the variable the ctor gives Button.dat row 67: rows 96-117 in
ON / OFF pairs (0 / 1 quick save / load use 100 / 102 outside the system screens); when it is 0 the
window goes at once answering yes (0x459df4). Shown: animation column 154 + type (9-17) at (column
163, column 164) = (185, 245), its alpha a mode-2 counter (steps 8, 7, … 1 of 36, 0 → 256), with
Button.dat 65 はい, 66 いいえ and 67 the "do not ask" check (ON while the variable is 0) on it. The
first of 65-67 under the pointer takes the hover with SystemSE_Cursor; a left click plays
SystemSE_Select: はい / いいえ answer and close, the check flips the variable; a right click plays
SystemSE_Cancel and answers no. Closing runs the same counter 256 → 0; the action waits until the
window is gone (0x4268c0 tests [0x64a4c0]). Uses: saving any slot (0), loading a saved one (1;
an empty one says 「%d番にはセーブされていません」), moving (2) and deleting (3) saves, デフォルト
に戻す (4), the control bar's previous / next choice (5 / 6; none to go back to: 「これ以上戻れ
ません」), the system bar's title (7) and quit (8).

**Backlog** (built at 0x4663b7, entries ctor 0x4653d0, update 0x465950, draw 0x465a10;
`Game::open_backlog` / `draw_backlog`):
- Record (0x43b530, from 0x4456a4): the text is column 36 + name + column 37 + "@n" + the message
  (the message alone without a name), kept with the voice; one text object shows it all.
- The newest entry's bottom is y 600 (column 12); each older entry's bottom is the next one's top
  (0x466564), no gap. Entries are 800 - column 42 (770) wide, at x 0.
- The text is a text object of type 0x10: bit 4 → window-type entry 4 → size group 2, the
  message font (22 × 30, rows 38 apart); at the entry + column 179 (144), column 121 (616) wide.
- Height = the text's extent (first row's top to the last row's cell bottom) + 22, the text centred
  (so 11 below the top) (0x4657ca). A minimum of column 61 + 24 applies only with the picture of
  columns 177 / 178, which マジこい！ turns off (x -800).
- Box: animation 169 (middle) repeated from below 168 (top) to above 170 (bottom) inside a clip
  rectangle, then the top and bottom; the entry under the pointer gets 171-173 over it the same way,
  with the alpha of its counter +0x178.
- Voice icon (only with a voice): animation 174 at the entry + (column 175, 20), y column 176, or
  the entry's middle when that is below 0; its frames are centred. Every entry steps it once when
  made and once a frame (0x4659df), looping.
- Fades (counters of vtable 0x551808: pos 0..frames, value = from + (to - from) × pos / frames,
  0x41e120): an entry's box and voice icon are drawn at its counter +0x74 (0 → 256), which counts
  up a frame from when it is made (state 3 → 2) and down after the backlog closes (state 6, deleted
  at 0); the pointer box at its own counter +0x178, up while the entry is under the pointer, else
  down. Both run over (32 - [0x632ac8]) × 8 / 16 frames, at least 1; [0x632ac8] is 16 (0x4080c6),
  so 8 frames. `Game::step_backlog`.
- The text is its own CString (vtable 0x554b4c, draw 0x469820, update 0x469360). Its window-type
  entry (0x57d288 + 0x1c × 4: 32, 103016, group 2, speed 32, 6 fade frames, mode 0) gives it 6
  fade frames (+0x1b0): made in state 3, it counts +0xd4 up a frame to 6 (then state 2) and draws
  at counter × 256 / 6; the entry closing calls its fade-out (vtable +8, 0x469b40: state 6, counter
  set to 6 and down to 0, then deleted), so the text fades over 6 frames each way while the box
  takes 8. The message's @s sizes go with the history line (`HistoryEntry::sizes`), the name line
  at the default size.
- History: [0x632878] lines, 200 (0x4084ce); adding one past that drops the oldest (0x43b58a).

**System-screen backdrop** (object 0x45eb60, made by 0x439cf0 when the backlog or another system
screen opens, order 103006; update 0x45ecc0, draw 0x45ed10): the screen filled with the colour of
System.dat columns 19, 20, 21 (red, green, blue; each × 16, at most 255) at alpha column 22 × 8,
then System.pac's Interlace.png (800 × 600) at alpha column 23 × 8, both × pos / frames of its
counter. The counter counts up (state 2) over 32 - [0x632ac8] frames (16) and down after the
screen closes (state 5), then the object is deleted. The exe copies columns 19-23 into the
settings at start (0x40808b-0x4080ec: 0x632acc-0x632adc). マジこい！: black at 128, Interlace at 128.

**System screens** (0x4395d0, mode in [0x57eef4]): 1 backlog (CBackLogManager 0x466380), 2 save
and 4 load (the CSaveMenuManager [0x64a3dc] made at start, +0x100 = the mode), 8 config
(CConfigMenu 0x45a600); every mode first makes the backdrop (0x439cf0) and, for 2 / 4 / 8, a
title bar (CTabBar 0x484590: animation column 237 + 0 save / 1 load / 2 config = 72 / 73 / 74,
280 × 35). RTTI names: CSaveMenu, CSaveInfo, CNewIcon, CSaveBar, CTabBar, CScrollBar, CSlider,
CButton, CCheckWindow, CSaveEditBox, CConfigMenu.

**Save list** (`SaveScreen` in `games/majikoi/majikoi_save_screen.cpp` draws what is below; open items are listed under
"Not from the exe yet"):
- CSaveBar (0x482450, [0x64a364]; made at start, 0x44e9d9, and closed while a system screen is open,
  so the save list shows the scroll bar instead, see "Scroll bar"): animation column 188 (33,
  SaveBar.png 30 × 600, all transparent) at x 800 -
  30 × its counter (0 → 1 over (32 - [0x632ac8]) / 2 frames), alpha × the counter (0x482760). In
  play it opens while the pointer is in the screen's right 30 px (column 42) and closes otherwise
  unless pinned (+0x100). Like the other menus it needs [0x57eec9] (`menus_enabled`), which is 0 at start-up (0x43672b) and
  on the way to the title (0x426fa9) until a script sets it (0x013): no bar over the logos. Buttons: Button.dat 14 up (animation 111) at y 0, 25 down (112) at 535,
  26 pin (113 / 114) at 570.
- Opening and closing (CSaveMenu 0x460830, 0x461070, 0x461130): item i waits max(1, (32 -
  [0x632ac8]) × i / 16) frames, then slides from the save bar's x (800, the bar being closed) to 0
  over 32 - [0x632ac8] frames, linear; closing, every item slides from 0 back to 800 over the same
  frames, and the title, tab and scroll bars count back down (state 6) while the backdrop fades.
- The tab bar's rows 36-40 scroll to slot 1, 25, 50, 75 or the first autosave (table 0x57ca08);
  41-43 switch the move / delete / comment mode ([0x57ee68] = 1 / 2 / 3, again: off) with their
  prompt (「移動（入れ替え）するデータを選択してください」 …); a right click leaves the mode with
  SystemSE_Cancel. Move takes a slot, says 「移動（入れ替え）先のデータを選択してください」, then
  the slot to swap with: confirmation 2, the saves change places (0x453150, NEW follows), SystemSE_Save.
  Delete asks confirmation 3 for a saved slot (0x453240), SystemSE_Save. Saving: 「%d番にセーブしまし
  た」 and SystemSE_Save (0x426b29). The NEW icon fades in by a mode-2 counter (8 … 1 of 36).
- Ten CSaveMenu (ctor 0x460330, objects [0x64a2e0 + 12 i]): item i is Button.dat row 15 + i
  (x 0, y 35 + 50 i) from the save bar, so at x 770 only its left 30 px show inside the bar; the
  save and load menus slide it to x 0 (states 2 / 3 / 4 of +0x90, counter +0x74 from the bar's
  x to 0 and back). Slot = i + [0x632828] (the scroll position).
- Draw (0x460ca0): box animation column 203 (42), or 204 (43) for a protected slot (0x460ccd →
  0x460d16, +0xd5f0 / +0xd5f4; 770 × 50), then the
  item's composed picture +0x3c at the box, then the number: slots 1-99 from the digits of columns
  205-214 (44-53, 8 × 10, centred) at y + 25, one digit at x + 15, two at x + 10 and x + 19;
  slot 100 on (autosaves) the AUTO label column 225 (64) at (x + 15, y + 19) and the number less
  99 from columns 215-224 (54-63) at y + 33. Each piece is drawn again with blit 0x2000 (added,
  vertex colour = the glow) for the glow.
- Glow (update 0x460830): counter +0xd5a8 (8 frames, 0 → 256) up while the item is under the
  pointer, else down; counter +0xd5c4 (mode 4, 64 frames: from + (to - from) × (1 - cos) / 2) is
  read from the first counter's value (pulse 0) to 0 (half way, 0x460bb0); colour = that ×
  columns 361-363 (192, 128, 0) / 255, each channel's low byte. The
  item marked for a move ([0x57ee68] = 1, [0x57ee64]) glows at the first counter, not pulsing.
- The picture (0x4611a0, texts drawn into it by 0x469a10): an empty slot shows
  「<<　ＮＯ　ＤＡＴＡ　>>」 (text type 0x20 → size group 9, columns 460-463: 14 × 17) centred
  between x 30 and 770, y (50 - 17) / 2, interface colour 9; a saved one its comment (column
  229: at most 44 cp932 bytes, `Engine::capture`; type 0x80 → group 12: 22 × 30) at x column 231
  (64), y (50 - 30) / 2, in the comment's FontColor or colour 7, and "%d/%02d/%02d
  %02d:%02d:%02d" (type 0x100 → group 13: 18 × 24) at x column 232 (560), y (50 - 24) / 2,
  colour 8. Column 230 (-1
  here) would add an in-game "%d/%d" date. Text types pick their size group through the
  window-type table 0x57d288 (entry = the type's bit, field 2 = the group; group g is columns
  424 + 4g … 427 + 4g).
- The last saved slot ([0x632844]) gets a NEW icon (CNewIcon 0x45f3c0): animation column 226
  (65) or 227 (66) at (15, 25) of the item, fading in over 36 frames, bobbing ±4 px over 48.
- CSaveInfo (0x45f640, made when the pointer enters an item: 0x42db10 → 0x43b270): the hovered
  slot's panel, a help-chip box (columns 251-259, animations 86-94: 10 × 10, the right ones 13
  wide and the bottom ones 14 high for the shadow; 0x45dc40 lays the top row, then rows from the
  top's height every middle height, then the bottom row at h - each piece's height, the right
  pieces at w - their own width over the middles; `draw_help_chip`) column 41 (340) wide and 110 high (140
  with column 40 set). 0x45e3d0 places a box of w × h about the item by an anchor: 0 / 1 centred
  above / below, 2 / 3 left / right of it and centred, 4 / 5 left-aligned above / below, 6 / 7
  right-aligned above / below, 2 px off the item; 0 / 1 keep 8 px inside the screen's width, 2-7
  inside its height. Items 1-5 use 7, items 6-10 use 6, the save bar's items 2. It fades in on a
  counter of mode 2 (steps 8, 7, … 1 of 36, 0x45f6ee); while it fades (states 3 / 6) the box
  is stretched about its centre to ± w × s / 512, ± h × s / 512 (toward zero), s the counter's
  value from 0x120 to 0x100 (0x45da60, shared with CEventInfo). Inside (0x45fae0, 0x45f840, column 40 = 0):
  the 133 × 100 thumbnail (columns 38 / 39) at (6, 5), or NoData (column 228 = 67) for an empty
  slot; the comment (type 0x200 → group 14, columns 480-483: 16 × 21; 16 × column 229 / 4 = 176
  wide, in the slot's FontColor or colour 7) at (150, 21), the date ("@c%d/%02d/%02d
  %02d:%02d:%02d", colour 8) at (145, 81); an empty slot 「<<　ＮＯ　ＤＡＴＡ　>>」 (type 0x20,
  colour 9) at (145, 50). Outside the save menu (the save bar in play) an empty slot's text sits
  at (145, 13) over the help "@c※左クリックでセーブ@n　右クリックでロード@n　　ホイールでデータ保護"
  (file offset 0x1529a0; or the A / B / C button version, [0x57eecb]) in colour 10 at (145, 41).
- The save bar in play (`Game::draw_save_bar`, `SaveScreen::draw_docked`): the ten items stay in
  state 0 (0x460875), at the bar's x with its alpha, so their left 30 px (box edge and number) show
  in the bar; states 1 / 3 are the list opening. A hovered item gets its panel to its left (anchor
  2). Its help line says what the clicks do: left saves (confirmation 0), right loads
  (confirmation 1), the wheel protects. The up / down buttons move the list as the scroll bar's
  arrows do; pin holds the bar open.
**Protected slots** ([0x632608]: the first 99 ints of the 0x6d8-byte global block, cleared at
start, 0x408433, and kept in the global file, 0x408ab4; `GlobalData::protected_slots`). The wheel
on a save item (the button switch's wheel handler 0x42ca80, rows 15-24, in play or in the save /
load list) flips the slot's flag (SE 1); on an autosave row (slot 100 on) it says
「このデータの保護は解除できません」 (SE 3). A protected slot is drawn with column 204's box. Clicking
one (0x42b10d): the move / delete / comment modes refuse it (SE 3); saving into it, from the list or
the save bar, says 「このデータは保護されています」 in the warning colour (0x42b874, 0x42ba43);
loading it works.

**Config menu** (CConfigMenu 0x45a600, update 0x45aa50, draw 0x45aae0; `ConfigScreen`): the four
pages (System.dat columns 233-236: animations 68-71, 770 wide, 690 / 970 / 427 / 607 high) are
one column drawn one page below the other at (+0xa0, 35 - [0x63282c]), [0x63282c] being the
scroll position kept between openings, clipped to (0, 35)-(800, 535) (0x45ab35). Its counter
(linear, (32 - [0x632ac8]) × 8 / 16 = 8 frames) slides it from x -48 to 0 and its alpha from 0 to
256. Every Button.dat row with a picture (column 3 or 5 set) whose head kind is 12 becomes a
CButton (0x458a90), 13 a CSlider (0x464970), at the menu's position + the row's X / Y (0x458cda).
The title bar is CTitleBar column 237 + 2 (74, CONFIG MENU) and the tab bar column 202 (38) with
rows 44-48 on it (0x4843c9), both as in the save list.

Button entry heads: each of the exe's 72-byte Button entries starts with 5 dwords that are not in
Button.dat (its 7 columns go to +0x14). The system init (0x4026a0) writes them for rows 0-199 into
a local array of 200 entries, copied at 0x40776b (`tools/re/btnheads.py` replays the stores):
+0 kind (0 scroll bar, 1 control bar, 2 save bar, 10 save items, 8 tab bars, 12 CButton, 13
CSlider, …), +4 / +8 flags, +0xc the setting's variable, +0x10 a button's value or a slider's
maximum. Rows from 200 are added after it (0x4077fb-0x407cf9): per text-colour character
(11) four rows from row 200 — R, G, B sliders (kind 13, maximum 16, into the character's colour)
and a default button — then one voice switch per voice character (29) from row 244 (= 200 + 4 ×
11), [0x57f13c] / [0x57f138] / [0x57f134] / [0x57f140] holding where each set starts. Then the
pages' heights are added to the rows' Y (0x407d19-0x407f12): page 0's to rows 120-151 and the
colour rows, pages 0 + 1 to rows 152-160 and the voice rows, pages 0-2 to rows 161-199; rows 68-119
stay on page 0. A button acts by its row in the button switch (0x42958f): the rows sharing a
variable form a radio group, each setting the variable to its value (0x42ba91); a check
(84, 85, 127, 128, 131, 132, 134, 151, 158-160) sets 1 when it is 0 and clears it otherwise
(0x42c2e9); 161-175 take a key (0x42bbae). Sliders and their maximums: 86-88 the backdrop
colour (16), 90 / 91 its alphas, 92-95 effect speeds (0x632abc-0x632ac8), 120 text speed
(0x63297c), 130 auto speed (0x632980), 150 the window's opacity (0x63298c), 152-157 volumes
(0x632960-0x632974), all 32; 133 skip speed (0x632984), 8. Defaults (0x407fd0-0x4081cd): auto 16,
skip 8, text 16, opacity 32, volumes 16 (32 at 0x4080f8, then 16 at the end, 0x4083bf), sample
message on (0x632954), 句読点 wait on, right click / wheel / B / C / CTRL /
SHIFT functions 1 / 4 / 1 / 4 / 4 / 2 (bit values: close window, auto, read skip, all skip);
some from System.dat (columns 14-18 cursor, quick-save bar, help, info, BGM title; 19-23 the
backdrop; 24-26 skip mode and rows 158 / 159).

What the sliders do:
- **Volumes** (152 master, 153 BGM, 154 SE, 155 voice, 156 system sounds; [0x632974] has no
  row and stays 32): every sound is linear in each value. BGM (0x41ce60) is its fade (+0x104,
  0..100) × 256 / 100 × BGM / 32 × its second fade (+0x120) / 256 × the track's own % (table
  +0x3c) / 100; SE (0x420690) the same without the track %; voice (0x425130) its fade × 256 / 100
  × voice / 32; system sounds (0x409590) system × 192 / 32, so 3/4 at full; the system voice
  (object 0x640910, 0x4097e3) [0x632974] × 256 / 32. The buffer setter (0x41acb0) multiplies by
  [0x57a644] = master × 256 / 32 (written at 0x523af0 when master changes), divides by 256 and
  sets 2000 × log10(v / 256) hundredths of a dB (-10000 at 0), i.e. amplitude v / 256. A movie
  (CMovie 0x41f590, DirectShow) takes its volume % × BGM / 32 × master / 32 itself. In the
  player the volumes are kept / 32 and multiplied (`AudioMixer` is linear).
- **ウィンドウの不透明度** (150): CMessageWindow's draw (0x468a40, vtable 0x553d1c slot 1) draws
  its frame at its counter (+0xd0) × opacity / 32 with blit 0x80; nothing else uses it but
  CNameWindow (0x45f160), whose counter runs to opacity × 4 (speaker name, not done).
- **演出速度** (92 screen, 93 stands, 94 window, 95 menus): a time t (1/100 s) becomes t × 3 / 5
  frames (1 for 1), then × (32 - speed) / 16. Screen: the transition classes (0x4539b0,
  0x494730-0x498900). Stands: 0x120-0x13a in their handlers (0x44b1e0-0x44d970), but not 0x130,
  0x131 or 0x13b. Window: CMessageWindow's counter, 0 → 256 when made (0x468730) and 256 → 0
  when closed (0x468aa0, state 6, then freed), over max(1, 32 - speed) frames; skipping finishes
  it (0x41de40). Menus: the interface speed above. The player scales the script's times in the
  VM (`ScriptVm::screen_ms` / `stand_ms`), so the waits follow.

0x157 and 0x158 are the message window's open and close, not a show flag and a text clear:
0x157 (handler 0x43ec6f → 0x43ad90) makes a CMessageWindow when none is open, its argument
(+0x9c, kept at [0x6323c8]) choosing the plain frame (0x64ae54) with row 151 on, and sets the
wait state [0x57eeec] = 0x400; 0x158 (0x450930) closes it (vtable +8, the fade above) with the
name window and the text (0x43acb0, 0x43af30, 0x43ae20, 0x43af80) and sets 0x800. The wait
check (0x43cb80, once a frame) lets the script go from 0x400 when the window exists with state
+0x90 = 2 (opened: 3 → 2 when its counter ends, 0x468a18) and from 0x800 when [0x64a424] is gone
(6 → freed, 0x4689e1). Both handlers do nothing while [0x57eedc] is set (0x43d50d: the exe
running a script again to rebuild its state). A message does not open the window: with none, its
text object is made at (20, 200), 760 wide (0x43ab88, or at [0x6323f8] / [0x6323fc] when
[0x632400] ≥ 0) instead of the window + columns 119 / 120, 121 wide (0x43a5d8); マジこい！ does
this once (ACT_A_OP line 23548, after a 0x158 with no 0x157). The player: `ScriptVm` opens /
closes `window_visible` and waits the fade's frames (`Busy::Window`), `window_plain` keeps the
argument, `Game::draw_message` draws a windowless message's text alone.

Auto and skip (0x43a2e4, once a frame): in auto mode ([0x632cec] = 0x400) or a message that
goes on by itself, counter +0xb0 goes up while the message window is open (its state not 0 or 3)
and the script waits; at (+0x1dc + 100) × (32 - auto speed) / 20 + 1 frames (no message
object: (32 - speed) × 150 / 20 + 1) the message moves on and the counter restarts, unless a
voice is still playing with row 132's variable (0x632910) at 0. +0x1dc is 2 for each glyph typed
(0x46b7c7, reset with the message at 0x469cee). Skipping ([0x632cec] = 0x800) sets [0x57eee0] to
skip speed + 1 (0x427255) and moves on whenever a frame counter reaches 9 - that
(0x43a373), so every max(1, 8 - skip speed) frames.

**Scroll bar** (CScrollBar, ctor 0x4829e0, update 0x482f10, draw 0x483050, textures 0x483390;
`ScrollBar` in `game.h` / `ui/game_ui.cpp`; one at a time, [0x64116c]): made with (total, shown, pos)
by the backlog (its height in pixels, 600, the bottom; 0x4665b5), the save / load list (119,
10, [0x632828]; 0x4396a5) and the config column (its height, 600 - column 42 - 70 = 500,
[0x63282c]; 0x439721). Button.dat row 0 is the bar, rows 1 / 2 its arrow buttons (CButton
children, 0x458a90, animations 111 / 112 at y 0 / 535). Counter +0x74 (linear, 8 frames)
slides it: x = 800 - column 42 × c, alpha 256 × c (state 3 → 2; closing, state 6 back and
deleted). Draw: the track column 180 (26, ScrollBar.png 30 × 600) at (x, 0); the thumb texture
(+0x164, column 42 wide, thumb long), composed of column 181 (27, top) at 0, column 182 (28)
repeated from the top piece's height while below thumb - the bottom's height, column 183 (29) at
thumb - its height, drawn at (x, top); then, while pos > 0, column 184 (30, up glow) at (x + row
1's X, row 14's Y), and while pos < total - shown column 185 (31) at (x + row 2's X, row 25's Y),
both at the alpha of counter +0x1a0 (mode 4, 64 frames, 0 → 256, stepped in state 2 only).
Track: y 35 to 35 + (600 - column 42 - 70) = 535; thumb = max(column 43 (64), track × shown /
total), top = 35 + (track - thumb) × pos / (total - shown) (35 when total = shown); shown is
kept ≤ total. Input, in the button switch (0x42958f, table 0x42c6e4 / 0x42c610): rows 1 and 14
scroll up (0x42ec60), 2 and 25 down (0x42edd0), as does a wheel notch (0x4287ca): pos ∓ 2 ×
the step of the open screen's entry in 0x57a800 (0x28-byte entries: mask, cursor rows, cursor
and scroll variables, step +0x14 = 40 px backlog / 1 row save and load / 40 px config, the menu
+0x1c refreshed after). Row 0 (the bar, hit 0x483350 on the track's rectangle): above the thumb
pos - shown (0x42ef20), below it pos + shown (0x42f150), on it (top ≤ y ≤ bottom) a drag: while
the left button is held ([0x57ef03] & 4; the three bytes 0x57ef01-03 are middle / right / left,
bits 1 pressed, 4 held, 2 released, 0x10 double, 0x4fff60), pos = pos at the press + (total -
shown) × (y - y at the press) / (track - thumb) (0x428624). The setter 0x483320 keeps pos in
[0, total - shown]. The save bar (CSaveBar) closes while a system screen is open ([0x632cec] =
0x40 is not in 0x401 and has no 8, 0x482889), so in the save list the right edge is this bar.

- Interface colours (0x4022c7): the exe builds 21 colours at 0x57ee70 (in .bss: the .data
  section's file part ends at 0x57e200, so nothing there is a constant) from System.dat columns
  361 + 3i, 362 + 3i, 363 + 3i as 0xRRGGBB. マジこい！: 0 (192, 128, 0) the save glow, 7 and 8
  yellow (255, 255, 0), 9 orange (255, 96, 0), 10 cyan, 11 white.

**Sample message** (row 129, サンプルメッセージ): the CConfigString of type 0 (update 0x45b7e0)
does nothing while [0x632954] is 0. While it is set and no text is shown, the next of System.dat
columns 27-31 that is not empty (マジこい！: これはサンプルメッセージです。 / オートモード時の間隔で表示
しています。速度調整にご利用下さい。; the index goes on to the next non-empty one, wrapping at 5)
becomes a text of type 0x2000 (window-type entry 13: size group 1 = columns 428-431, 20 × 27,
rows 14 apart; speed -1 = the text speed) at its page + ConfigString.dat row 0 (40, 219), moved
with the page each frame. Once typed (state 2) it counts frames; at (2 × glyphs + 100) × (32 -
auto speed) / 20 + 1 (the auto mode's wait, 0x45ba0a) it fades out (6 frames, 0x469b40) and the
next one starts on the following frame. `ConfigScreen::step_sample`.

- **Config strings and buttons 89 / 129 / 135 / 136** (CConfigMenu 0x45a600 makes a CConfigString,
  vtable 0x5535b4, ctor 0x45b6e0, for each ConfigString.dat row with x >= 0, its type = the row;
  page 1 height added to rows 0, 1 and 17+, page 3 height to rows 2-16, 0x407d96-0x407f46):
  - Row 0: the sample message (type `0x2000`, size group 1 = columns 428-431, width = System.dat 11,
    colour = character System.dat 497's FontColor via `0x64b4e0` at `0x45b8af`). Row 129 (`0x42c167`)
    flips `[0x632954]` and calls `0x45ae80(config, 0)` → `CConfigString::refresh` (`0x45bb90`),
    which frees the sample `CString` and resets its index and wait counter.
  - Rows 1-27 (`CConfigString::refresh` `0x45bb90`, `CConfigString::draw` `0x45ba90`): `CString` of
    type `0x800` (window-type entry 11: size group 11 = columns 468-471, `14 × 17`, spacing 0, gap 0,
    fade 1 frame), rendered at width `((col 468 + col 470) × cp932 bytes) >> 1` (`0x45be21`) and
    centred on `(ConfigString.x, ConfigString.y)` (`0x45bf17-0x45bf71`):
    - Row 1: font in use (`[0x6328b8]`, System.dat 13 at start) in white (`0x45bc32`).
    - Rows 2-5 (`0x45bc4a`): keyboard A/B/C/D (`[0x632898-0x63289b]`, defaults DIK Z/X/C/V) via
      full-width key-name table `0x57a8a0` (`0x53a640`), white.
    - Rows 6-9 (`0x45bc78`): gamepad buttons 1-4 (`[0x632884-0x632887] + 1`, formatted `"BUTTON%d"`),
      white. Clicking gamepad rows 165-168 with no pad (`0x42bbae`) says 「ジョイパッドが無効になっています」
      (warning colour) and plays SE 3.
    - Rows 10-16 (`0x45bcab`): shortcut keys (`[0x6328b0-0x6328b6]`, defaults DIK F1-F7) via `0x57a8a0`,
      white.
    - Rows 17+ (`0x45bcc4`): `FontColor.dat` character name (`0x64b624`) drawn in its live RGB
      (`min(255, v << 4)` from `0x64b504`, defaults from `FontColor.dat` columns 1-3 at `0x408b80`).
  - Fonts (`0x436b6f` → `EnumFontFamiliesA` callback `0x454ad0` / `0x454b00`): `FIXED_PITCH`
    (`lfPitchAndFamily & 1`), `SHIFTJIS_CHARSET` (`0x80`), `TRUETYPE_FONTTYPE` (`4`), name length
    `< 30`, not starting with `'@'`. Rows 135 / 136 step through that list (`0x42bfb9` / `0x42bdd2`).
  - Row 89 (`0x42c18a`, no picture in マジこい！) restores System.dat 19-21 into the backdrop colour.
  - `CSlider::draw` (`0x465019`): when grabbed by keyboard (`[[0x632ce8] + 0xec] == 2`), draws
    Button.dat columns 4 / 5 at `knob_x ∓ (24 + pulse(0..16))` with the hover counter's alpha.
  - `ConfigScreen` draws all rows 0-27 from `ConfigString.dat`, `FontColor.dat` defaults, and reads
    System.dat columns 14-26 defaults via `Settings::set_profile_defaults`.

**System voices of the menus** (0x4095d0, line in ecx): SystemVoice%02d%02d.ogg of (mascot, line +
1), the mascot being the argument or, when that is negative, [0x6329b8] (-1 at start, 0x4081b5;
set by the mascot buttons, rows from [0x57f140] with variable 0x6329b8, 0x42c552); nothing plays
while it is negative. マジこい！'s Mascot.dat rows are all empty and its Button.dat rows 273-309 have
no pictures, so no mascot can be chosen and the confirmations (lines 11 / 12) and the extras' mode
tabs (lines 6-10) stay silent, as in the player.

**Info line** (CInfoMessage, 0x43b3f0 → ctor 0x45e650, update 0x45e7c0, draw 0x45e890; row 80
情報メッセージ, [0x6328ec], System.dat 17 = 1 at start): a new one closes the one shown; an empty text
only closes. Colour: interface colour 18 when the call's flag is set (the extras' locked items),
else 16, or 17 for a sticky one (+0x10c: it restarts instead of closing). The box is column 464 ×
the text's cp932 bytes / 2 + 12 wide and column 465 + 8 high at the bottom left; it opens over a
mode-2 counter of 8 frames, growing from its middle line and 32 px in from each side, stays 0x80
frames, and closes the same way; it is filled with interface colour 19 at alpha 0x80 and outlined
at 0x100 (device methods +0x7c / +0x84); the text (type 0x40) sits at (6, 600 - h + 4).
`Game::info`.

**Autosaves** (builtin 0x2c, 0x4540f0; not while an extras 回想 / event plays, [0x57ee4a]): the
files Save101-Save119 move one down (from slot 118 to 100: DeleteFileA of the next file, MoveFileA,
the exe's slot n being file n + 1), the state is written to slot 99 (file 100: the save list's
first AUTO row) with 0x450a80, the list items on screen are refreshed and the info line says
オートセーブしました (0x55320c). 0xa9 / 0xab call it as well when their argument is set and
[0x57eec9] is (not done). The player stops the VM for no time at 0x2c and writes the save there
(`Game::autosave`, rows 100-119 = slots 100-119).

**Comment editing** (save list mode 3, CSaveEditBox 0x461960): a Windows EDIT control (style
0x50800080, subclassed by 0x525210, the message font) over the item with the comment ([0x6328b8]);
Enter reads it back (GetWindowTextA). The player asks the frontend for a text box (`edit` request,
`EditDone` call) and stores the text cut to column 229's bytes (44, cp932).

## Extras

CExtraMode (ctor 0x488870, update 0x489b90, vtable 0x55617c) is one screen for the CG, music, 回想
and event modes and the character mode: builtins 0x005-0x008 (0x44eeb0 / 0x44ef90 / 0x44f070, mode
0x1000 / 0x2000 / 0x4000 / 0x8000 in [0x632cec] and +0x9c) with an argument whose bits 0-4 say which
modes the mode bar may switch to ([0x57ee4c] + 4k; マジこい！ passes -1). The script waits in state
0x800000 until it closes. `ExtrasScreen` in `games/majikoi/majikoi_extras_screen.cpp`.

- **Data** (System.dat 92-113): CGMode.dat (32 Visual rows per CG), MusicMode.dat (Bgm.dat rows),
  ReplayMode.dat (Scene.dat rows; Scene.dat: 32 Visual rows per scene), EventMode.dat (Event.dat
  rows), BGMName.spm / PlayBGMName.spm / EventName.spm / CharIcon.spm, CharaMode*.dat / .spm.
- **Unlocks** are the scripts' global lists, set only by 0x162 (CG, by Visual row, [0x64b474]),
  0x164 (BGM, by Bgm.dat row, [0x64b4a4]), 0x166 (回想, by Scene.dat row, [0x64b48c]) and 0x168
  (events, by Event.dat row, [0x64b51c]); besides those, playing a track marks it heard in the
  0x164 list: 0x17e / 0x180 (0x442320 / 0x442500) and the second BGM's 0x17f / 0x181 (0x442410 /
  0x442600), each when the track arg is ≥ 0.
- **Page** (0x48b360): cols × rows items from System.dat 276-299 (columns, rows, first x / y, step
  x / y: CG and 回想 5 × 4 from (12, 64) every (152, 116), music and events 2 × 12 from (20, 56) every
  (380, 39)); item i shows entry first row × cols + i. The first row per mode is [0x632830] + 4k,
  kept between openings, moved by a scroll bar (0x48e050: total = rows of entries, shown = rows).
  Background: Visual.dat row of System.dat 264-267 (0, 725, 0, 0) set as the scene background
  (0x48f3b0). Title bar: CTitleBar 0x484590 type 3 + mode (column 237 + type). Mode bar
  (CExtraModeBar 0x482200): column 195 at x column 196, sliding down from y = -h, Button.dat rows
  60-64 on it (kind 0xf: `on` while the mode is allowed); a tab switches the mode (0x42afa4: stops the
  play list, 0x48b0b0, system voice line 6-10). Sound bar (CSoundBar 0x483e10): column 197 at x
  column 198, sliding up from the bottom, rows 49-54: hide the items (CExtraMode vt+0x10), previous
  track (0x48ed80), play (0x48ec00), next (0x48f1b0), stop, back to the title (closes). Bars and
  items fade / slide in over max(1, (32 - [0x632ac8]) × 8 / 16) frames.
- **Items** (CThumbnail 0x4939a0: state 3 fading in to 2; hover counter 8 frames to 192, pulse mode
  4 / 64 frames, glow = glow_colour; hit = (x, y) to + the box size): CCGThumbnail 0x487380 (box
  System.dat 268, frame 269 drawn under; the first seen picture's "T_" thumbnail — Visual column 9
  when set, else 8, as .bmp — cropped to the box and panned along its edges, a side every 64
  frames; hovered with more than one picture, "seen/total" in CGNo.spm digits), CBGMThumbnail
  0x486e20 (box 272; the track's BGMName.spm frame at the box's middle, PlayBGMName.spm while it
  plays), CReplayThumbnail 0x4933d0 (box 270, frame 271, the scene's pictures), CEventThumbnail
  0x4881a0 (box 273, EventName.spm at the middle, CharIcon.spm of Event.dat column 7).
- **Input** (state 2; mouse bytes 0x57ef03 left / 0x57ef02 right / 0x57ef01 middle): left on a
  seen item opens it (0x48bfa0, SE 1): a CG opens the viewer with its seen pictures, or those of every
  listed CG; a track plays (0x408e50, [0x6322bc]); a 回想 / event sets [0x57a754] / [0x57a758] and
  [0x57ee4a] and closes, and the wait check (0x43d305) then jumps to ReplayMode.bin (System.dat 71) /
  EventMode.bin (72) at the function ReplayMode.dat / EventMode.dat gives. Not seen: the info message
  一度も見たことがないＣＧです / …曲です / …シーンです / …イベントです and SE 3. Middle on a seen item
  marks it into the play list (CPlayList 0x492e10: System.dat 308's frame, numbered; list 0x64b7a0)
  or out of it. Right / B (0x48a763): empties the play list (0x48e790: markers gone, count 0,
  position at its end) when it has entries, else closes; SE 2 either way. When 0x007 / 0x008
  run again (System.bin 14 / 15 after a 回想 / event), the list's next entry runs at once (0x48e980).
- **Keys in the list** (state 2, 0x489e83 …; pad bits as below): with nothing hovered, any arrow
  hovers the item the keys last chose again (+0x2d0, 0x489fd9; 0x48be60 makes an item the hovered
  one, +0x2d0 = it, SystemSE_Cursor when it exists). Up on the top row scrolls the list a row up
  (0x483320, 0x48bba0) and keeps the place; at the top it goes to the end, then on to the last
  row. Down on the bottom row scrolls a row down and takes the item above when the place is
  empty; at the end it goes back to the top, then on to the first row. Otherwise, and left /
  right, 0x48f490 collects the existing items and 0x4302d0 picks the nearest that way: the nearest
  row (up / down) or column (left / right) beyond the item, or the far one when there is none
  (wrapping), then on it the item nearest in the other direction (the upper / left one on a tie).
  A (0x100) opens the hovered item as a left click does (0x48bfa0). `ExtrasScreen::key_move`.
- **CG viewer** ([0x632cec] = 0x20000, CExtraMode state 4, 0x48a80d; opened by 0x48bfa0: items
  hidden (vt+0x10, state 9), mode / sound bars sliding out (vt+8, state 5), title and scroll bars
  gone): 0x48eac0 sets the picture as the background, one larger than the screen offset by (size -
  screen) × pointer / screen, restarts the slideshow count +0x310 and, with argument 0, starts a
  crossfade: 0x432100 (20) → CCrossFade (ctor 0x494730: 20 × 3 / 5 × (32 - [0x632abc]) / 16 frames)
  and [0x641118] = it. While [0x641118] is set state 4 does nothing. Input, with "a control under
  the pointer" = the hovered object [0x632ce8] + 0x24 (the slideshow bar's): left click or pad bit
  0x100 (A) with none: the next picture with a crossfade, after the last back to the list (both SE
  1); right click or bit 0x200 (B): back (SE 2); with none, bit 0x40 (left) / 4 (right): previous /
  next without a crossfade (0x48f000 / 0x48f0c0 with 1: no wrap, nothing past the ends); wheel
  ([0x57ef18]) > 0 previous, < 0 next, also without. Slideshow: with the speed (row 59,
  [0x632988], 0-32, 0 at start) above 0 and no control under the pointer +0x310 counts; past (35 -
  speed) × 10 the next picture with a crossfade, after the last back to the list without a sound.
  Back (0x48bcf0): [0x632cec] = 0x1000, the title bar and scroll bar made again, the mode / sound
  bars to state 2, the items to state 3 (vt+0xc; their counter is long done, so at once), a
  crossfade, state 5. The pad bits ([0x57ef10], 0x524e30): 1 up, 4 right, 0x10 down, 0x40 left
  (diagonals set both neighbours), 0x100 A, 0x200 B.
- **Slideshow bar** (CSlideshowBar 0x4839d0, update 0x483c20; made by the CExtraMode ctor,
  0x488b23): column 199 (animation 40, 420 × 30) at x column 200 (380), y 600 - its counter's value
  of its height, alpha its value of 256; counter max(1, (32 - [0x632ac8]) × 8 / 16) frames, up in
  state 2, down in state 5 (as made). Button.dat rows 55-58 (CButton, kind 0x10) and 59 (CSlider,
  kind 0x11, [0x632988], maximum 32) at its place + their X / Y. State 5 → 2 while the mouse is in
  use ([0x57eecb]) and the pointer is at x ≥ column 200, 600 - column 42 ≤ y < 600; 2 → 5 when the
  mouse in use leaves that strip; always 2 while pinned ([0x632808], row 55) or +0x100 is set
  (vtable slot 6, 0x483de0; its caller not found); always 5 outside state 4. Once fully down, a
  kind 0x10 / 0x11 object keeping the hover lets go of it (0x42dc20). Buttons (switch 0x42958f):
  55 toggles [0x632808], 56 back to the list (0x48bcf0), 57 / 58 previous / next with a crossfade
  (0x48f000 / 0x48f0c0 with 0). [0x57eecb], the mouse in use (0x427090): set when the pointer
  moves or a button or the wheel is used, cleared after 0x80 frames without that ([0x57eec4]), by
  any pad / key bit, or when the window is inactive.
- **Event panel** (CEventInfo: ctor 0x45c130 via 0x43b1d0, update 0x45d8f0, draw 0x45cc80): the
  pointer entering a seen event item (vt slot 6, 0x488750) makes it (0x488780; again when a
  scroll refreshes the hovered item, 0x488735); leaving the item (0x488770 → 0x43b180) sends it to
  state 6, where its mode-2 counter runs back (0x41dfe4: the step grows by one, then comes off)
  and it goes. At x = the item's centre, y = its centre + 20 as the top (item y < 280) or - 20 as
  the bottom. 340 wide from x - 170, left ≥ 10; with right > 790 the left becomes 800 + 10 - 340
  and the right 790 (320 wide). Height 60, + text height + 5 for each of Event.dat columns 2 and 3
  that is set (CString +0x1fc - +0xa4 + +0x1a4: rows - 1 pitches + the cell); top ≥ 10, past 590
  the top becomes 600 + 10 - h and the bottom 590. Contents (type 0x400 CStrings, window-type entry
  10: size group 14, field 5 = 2 → +0x1c4: each row moved by (width - glyph width - last glyph x +
  first glyph x) / 2 at its end, 0x46c200), all at x 0 in the panel's width: column 1 in
  interface colour 12 at y 7; the type line at y 34 — the EventType.dat row of column 0 (name, R,
  G, B; its colour) and, when column 7 is set, "（" + the Char.dat names of columns 7-14 that are
  set, "，" before all but column 7's, + "）"; column 2 in colour 13 at y 61; column 3 in colour 14
  at 5 below that. Rules (the screen surface's rectangle and line, CD3DSurface vt+0x78 0x519970 /
  vt+0x88 0x516df0; the rectangle covers [x0, x1) × [y0, y1), vertices at - 0.5): black box (7, y
  - 1) to (w - 6, y + 2), interface colour 15 line x 8 to w - 8, at y 30, at 58 with column 2, and
  at 2 below column 2's text with column 3. Fading: the box as CSaveInfo's (0x45da60), rules and
  text (one texture, +0x124) at the counter's alpha with blit 0x80. マジこい！'s Event.dat sets only
  columns 0-2 and 5; EventType.dat has 回想イベント / 終了時イベント, both white.
- **Sound bar and play list** (button switch 0x42af13-0x42af70; list 0x64b7a0, count [0x64b7b8],
  position [0x64b7bc] / [0x64b7c0], "at its end" when not on an entry; track [0x6322bc]). Play
  (0x48ec00): with entries, the position goes to the first one, or to the playing track's entry
  (0x48f360: its MusicMode.dat index, 0 for no track, -1 when not listed) when that is listed,
  +0x314 = 0, and that entry's track (MusicMode.dat [0x64b594]) plays; without, the track again, or
  next when there is none. Next / previous (0x48f1b0 / 0x48ed80): with entries and the position
  on one, the next / previous entry, wrapping; otherwise the MusicMode.dat index after / before the
  track's (0x48f360), wrapping, skipping tracks not heard (list 0x164). Stop (0x42af4a): the BGM
  object goes at once, [0x6322bc] stays. Back to the title (0x42af70): the list emptied, then the
  screen closes. A music item clicked (0x48c3c5): [0x6322bc] = its track; listed, play as above,
  else the position to the end and the track plays (0x408e50, volume 100). Unmarking the entry the
  position is on moves it to the one before, the first to the last (0x48e5a2). In music mode with
  the position on an entry (0x489bcb), once a frame: no BGM object or its sound stopped → +0x314
  counts, past 180 the next entry; else when the sound has reached its end once (+0x88, counted
  at 0x52684d) and the object is not fading → 0x41c8d0 (400: 240 frames) fades it out.
- **Mode switch and page** (0x48b0b0, from a mode tab and at opening): the hovered item's object,
  the scroll bar, the title bar and the event panel let go (vt+8: their state 6, counting back),
  the items too (CThumbnail vt+8 0x484500 → state 6, counter back, then gone), [0x632cec] = the
  mode, state 6. State 6 counts +0xd4 to max(1, (32 - [0x632ac8]) × 8 / 16) (another switch starts
  it again), then 0x48b360: the page (background 0x48f3b0, scroll bar 0x48e050, items fading in,
  title bar 0x48e120) and a crossfade (0x432100 (20)) from the screen as it was; state 7 counts the
  same frames again, then 2. At opening (state 0) 0x48b0b0 and 0x48b360 run at once, so the screen
  opens with that crossfade from the game screen. Scrolling only refreshes the items (no fade).
  A mode tab (0x42afa4…): the mode shown: nothing; not allowed: SystemSE_Fail (0x42b143); else the
  play list emptied (0x48e790, the BGM plays on), 0x48b0b0, system voice line 6-10.
- **CG thumbnails**: only the first seen picture's thumbnail is loaded (+0x1c0, +0xd8 counting the
  seen ones); +0x2c4, the texture shown, is 0 from the ctor and never moves on (the update's reset
  at a pan side, 0x4874da, compares it with +0xd8), so there is no cycling.
- **CG entries of S and A** (S 0x4ee010 / 0x5379a4, A-1 0x506d6d): the low 16 bits of a CGMode.dat number are
  the Visual row, 0x40000000 keeps the picture out of the thumbnail (S: 815 of 1,178 numbers); it still counts
  in "seen/total" and shows in the viewer. The thumbnail shows its pictures in turn, 64 frames each
  (S 0x4ed9f0), the first seen when all seen ones are kept out. `ExtrasScreen::Item::thumbs`.
- **Play list markers** (CPlayList ctor 0x492e10, update 0x492e80, draw 0x492ef0): made when an
  entry is marked (0x48e6fd) at its cell; drawn while the cell is on the page at + System.dat
  300 + 2 × mode / 301 + 2 × mode (CG and 回想 16 / 0, music and events 8 / 0): column 308
  (animation 239, a speech bubble) and the entry's number (+0x100 = [0x632cf8] + 1; taking an entry
  out lowers the later ones' numbers and [0x632cf8], 0x48e6a8; 0x48e790 sets it to 0) in the
  digits of columns 309-318 (animations 240-249, 0x493260: decimal, no leading zeros), from x -
  (the width + 2 of every digit but the first) / 2, each the previous one's width + 2 on. State 3
  fades in by 32 a frame (blit 0x80), then +0xd4 = 0 and state 2 draws plain; a marker taken out
  (state 6) counts that 0 down by 32 and never reaches 0 again, so it is gone at once.
- **Character mode** (0x10000): no data in マジこい！ — CharaMode.dat, CharaModeBG.dat and the
  CharaMode*.spm sprites (System.dat 96, 97, 108-113) are in none of its archives, and Button.dat
  row 64 is empty, so the mode bar's ctor (0x482200, a CButton only for rows with column 3 or 5 ≥
  0) makes no tab for it.

## Scripts

See the comments in `src/script.cpp` (container and opcodes) and `src/script_vm.cpp` (each
builtin's case names the exe handler it follows). Times are 1/100 s: the exe converts them to
frames as (value & 0xffff) × 3 / 5, truncated, with the whole value 1 (no easing bits) giving one
frame, then × (32 - speed) / 16, truncated (0x448940 and the others); `frames_of` in
script_vm.cpp. Its counters (CCounter 0x41dea0 / 0x41e120) step once a frame: linear k / n,
accelerating (0x10000) k (k + 1) / (n (n + 1)), decelerating (0x20000) (2kn - k² + k) / (n (n + 1));
`Tween::at` does the same. FadeLayer / FadeStand / ScreenDarken / ScreenWhite take value × 256 /
100 with no clamp to 0-100.

## Text timing

Each glyph of a message gets the message's running count (+0x1e4) as its start (glyph ctor
0x4671c0, field +0xd4); a glyph shows once its start has gone down to 0 by 8 a frame (0x4673a1,
60 frames a second). After each glyph (a message's characters go through 0x46b380) the count
grows by 32 - speed, half of it for a half-width character, 4 × (32 - speed) after 、。… (cp932
81 41 / 81 42 / 81 63) while 句読点で少しウェイトがかかる (row 123, 0x632904, default on) is set
(0x46b743); +0x1dc grows by 2 for every glyph (the auto wait's length). `@wNNNN` adds N × 24 / 5
(0x46a0a4), so it is in 1/100 s like
the builtins' times. The speed is メッセージ速度, 0..32, default 16 (0x63297c, set at 0x407ffa):
a full-width character takes 2 frames at the default. With 既読メッセージは最速表示する (Button.dat
row 127) a line read before gets speed 32 and no @w (0x469027, +0x1d5). `MessageText::schedule`.

## Movies

0x00e PlayMovie(file, volume, start position) plays `Movie\<file>`: MPEG-1 system streams (Opening.mpg 1280 ×
720, 29.97 fps, MPEG-1 Layer II sound). The script waits (0x8000) until it ends or is skipped.

## Screen shake and the second row wave

**0x0f5** (0x43f59d → 0x443f70 → 0x433810) takes (time, flags, amplitude, period, wait); マジこい！
calls it 557 times, 393 of them as (50, 1, 8, 1, 0). Times become frames (1 stays 1, else
(v & 0xffff) × 3 / 5; the period at least 1). Unless fast-forwarding (0x57eedc), 0x433810 sets the
flags (+0x128, 0x3000 added when neither 0x1000 nor 0x2000 is set), the period (+0x12c), the
countdown (+0x130) and the second point (+0x144 / +0x148) to 0, and the amplitude counter (+0x10c)
from the amplitude to 0 over the time, or held at the amplitude when the time is 0 (then it shakes
until the next call). It also keeps the flags, the endless amplitude and the period at 0x6322e8 /
0x6322ec / 0x6322f0, which a load starts again (0x452068).

Each frame (0x427310) the amplitude counter steps (a skip or a click while the script waits finishes
it). With an amplitude and a period the countdown runs down; at its end a direction is picked from
the flags (0x14 / 0x12 / 0x0a / 0x0c: 0x2000 / 0x6000 / 0xa000 / 0xe000; 0x204 / 0x810 / 0x102 /
0x408: 0 / 0x4000 / 0x8000 / 0xc000; 0x80: the angle at +0x134; 1: a random angle from the LCG at
0x57a7e0; else the amplitude itself, in 1/65536 turns), and the offset goes from point A to point B
(the direction and its opposite in turn, ((cos / sin table + 2) × 256) >> 10) over the period with
e = ((cos[(countdown << 15) / period] + 4) × 128 >> 10) + 128: (x, y) = -((B - A) × e / 256) - A;
the first time over half a period. Flags 0x20 / 0x40 go round a circle each period instead
((-cos, sin) / (cos, sin) of (countdown << 16) / period), 0x100 / 0x200 / 0x400 / 0x800 swing on one
axis (-x, +x, -y, +y, |cos| of (countdown << 15) / period). The offset is (x, y) × amplitude / 256
(towards 0): with 0x1000 at 0x57eed8 / 0x57eed4, which move the world picture (0x47c47e), with
0x2000 at 0x57eed0 / 0x57eecc, which move group 0x10 (the message window and its name, 0x47dd7b).
`Game::start_exe_shake` / `step_shake`. The LCG is shared by other objects in the exe, so the
random directions are not the exe's sequence.

**0x0f8** (0x43f60d → 0x444080 → 0x433cd0) is not a shake: (time, amplitude, frequency, speed,
wait) drive the screen's second row wave (amplitude counter +0x3f0, speed counter +0x40c, frequency
+0x428 at once, easing in the time's 0x10000 / 0x20000 bits; type 5 for the wait). Its phase +0x42c
moves by speed << 6 a frame (0x427310's tail). The main draw passes it to surface 0x510260 /
0x510700 with 0x0f6's wave (0x47d3ff): screen row y shows the picture's row y - ((cos[(phase + 8 ·
frequency · y) & 0xffff] · amplitude + 0x200) >> 10), moved sideways by 0x0f6. マジこい！ calls it 4
times (ACT_A_OP, ACT_J_翔一シナリオ).

## Stands and layers (module audit, 2026-12-08)

- **0x127 OffsetStand** = (slot, time, x, y, queued, wait) (dispatcher 0x43fe44 → 0x44bfe0 →
  0x422f50): the slot record keeps the offset; queued puts the move on the sprite's queue
  (0x478940), else the queue is applied at once (0x475c50) and the move starts (0x476340); the
  time is × (32 - stand speed) / 16. マジこい！'s usual pair "(…, 0, 8, 1, 0)" then "(…, 0, 0, 1, ?)"
  dips the stand and brings it back without stopping the script. `QueuedSpriteAction::Kind::Move`.
- **Stands still or animated** (0x454c70): [0x64110c] is the CVisual (background) object (set by
  0x436110 when a background is made) and +0x660 is set by its update (0x423bb0). 0x454c70 is 1 —
  stands change at once — when there is no background object, it has not run yet, [0x57ee49] is
  set (a closing transition's destructor; cleared when an opening one starts with a background),
  or the screen darken (0x0f1, CMain +0x14c = 1) is at 0 / the white (0x0f2, = 2) at 100. In
  normal play (a background up) it is 0 and the stands animate. `ScriptVm::stands_still` (it reads
  the darken / white targets, not their counters). While a screen transition object [0x641118]
  exists, 0x120 finishes it first and 0x122 hides at once (the player's capture snaps stands).
- **0x123 MoveStand** = (from, to, time, noWait) (0x44b920): the two slot records and the two
  sprites swap (0x44e5d0), each going to its new slot's StandPos.dat place plus its own offset. The
  moving sprite's queue is applied first (0x475c50); both glide there decelerating (0x422310,
  0x20000) over time × 3/5 × (32 - stand speed) / 16 frames and the script waits on the target
  slot's position (wait code 1) unless noWait; when still, at once and no wait. A slot whose
  StandPos.dat column 2 is set (0, 1, 29, 30, 58, 59: x -400 / 1200) takes no record: the sprite
  glides there and is deleted (0x422310 → 0x479420). `SceneState::stand_swaps`,
  `StandState::leaving`.
- **0x120 / 0x121** slide mode = arg 2 / arg 5: a sprite made in an empty slot (CStand 0x4216a0)
  starts moved by it (1 / 2: x ∓ W/16; 3 / 4: y ∓ H/4; 5-8: x ∓ W/8 and y ∓ H/4) and glides in
  decelerating over its fade frames (0x4218b7); when still it appears at once with no slide. On a
  filled slot (0x44b1e0) only the row is written, and the effect when its argument is non-zero;
  opacity, blit, wave, afterimage and pulse stay, and the sprite crossfades to the new row over the
  show time (0x422440, 0 frames when still).
- **0x122 HideStand** = (slot | -1, slide, time, noWait) (0x44b610 → 0x4220b0): the sprite fades
  out (blit 0x80) while gliding decelerating to its place moved by the same table as the entry;
  when still it goes at once. `SceneState::stand_hide_slides`, `Game::Ghost::slide_x / _y`.
- **0x159 face row** (0x43a500): -2 = the row of the first stand on screen whose speaker is the
  message's character (0x423030 over ranges built at init from Char.dat columns 3-10: each Stand.dat
  row there extended to the run with its column 0); a face row that differs from the shown one
  switches every stand on screen with the same Stand.dat column 0 to it: a crossfade over
  12 × (32 - stand speed) / 16 frames (0x43a7cc → 0x422440), or a new sprite at once when still
  (0x43a7a2).
- **0x131 / 0x05b** = (slot, time, flags, amplitude, period, queued, wait) (0x44cc30 / 0x447de0 →
  0x477b90, stepped in 0x472470): the screen shake's model with the sprite's rounding; with no
  direction bit the angle is always random; fast-forward ends it. `Game::step_sprite_shake`.
- **0x06f** is WaitLayerMove (0x448f00: waits for the layer's move, or queues a wait marker); it
  removes nothing.

- **0x054 ScaleLayer2** = (layer, time, sx0, sy0, sx, sy, queued) (0x447580 → 0x4770b0): both scale
  counters in mode 4, from (sx0, sy0) to (sx, sy) and back every `time`, for ever; a plain 0x053
  ends it. `ImageLayer::scale_pulse_x / _y`.
- **Queued layer actions**: 0x04f (queued = arg 4), 0x053 (arg 4), 0x055 (arg 3), 0x058 (arg 4) go
  on the sprite's queue like 0x064 (0x478940); without it the queue is applied first (0x475c50).
  `QueuedSpriteAction::Kind::Move / Scale / Rotate / Turn`.
- **0x04e RemoveImage** arg 1 (0x446d80 → 0x479420): the record is cleared at once but the sprite is
  deleted only after its running and queued actions (queue action 0x37); 10 calls, after a queued
  fade-out. `QueuedSpriteAction::Kind::Remove`, `Game::dying_layers_`.
- **0x054** multiplies the plain scale (+0x25c / +0x278, which it never writes) by its pulse while
  that runs (draw 0x473790).
- **0x056 SpinLayer** = (layer, time, speed, queued, wait): the speed is in 1/100 degree a frame ((a << 16)
  / 36000 of a turn, 0x4477f0), reached over the time; the sprite's update adds it to the angle every
  frame (0x47289e), for ever. 0x055 ends it (0x4772b0). `ImageLayer::spin_rate`.
- **0x057 RotateLayerCycle** = (layer, time, from, to, queued) (0x4478f0 → 0x4774a0): from one angle to
  the other and back every `time`, for ever (counter +0x304, mode 4), starting at the phase nearest the
  angle shown; time 0 turns it to the middle. 0x055 and 0x056 end it. `ImageLayer::rotate_cycle`.
- **0x12b / 0x12e** (stands) queue like the layers' 0x055 / 0x058. S and A use it to swing a stand there and
  back (S: 48 of 84 rotations). The easing in the time's high half (0x10000 / 0x20000) counts for every
  move, scale, rotation and turn (S gives one often).
- **0x06c RegisterButton** = (layer, is button, clickable, pixel hit, save point) (0x448e10: +0x656, +0xe0,
  +0x657, +0x658); S 0x146 / A 0x152 the same without the save point (0x5885d0). A button that is not
  clickable still hovers; a click plays SystemSE_Fail (0x46230c, S 0x586487). With pixel hit the picture's
  transparent pixels do not count (0x479990, S 0x4f5440).
- **BALDR SKY Dive1** (the 2012 exe, dispatcher 0x5f12a2, table 0x5f3e14: these ids are 3 lower there) does
  0x055 / 0x056 / 0x057 / 0x06c the same way: 0x621c80, 0x621d90, 0x621e90 → 0x5d4780 (mode 4), 0x623480.
- **0x086 / 0x087** read the record's x / y, which MoveLayer also writes (0x44701a).
- **SPM layers** (0x045 / 0x084): the argument is an animation index; the sprite's timer steps once a
  frame (0x472470 → CAnime_StepFrame 0x529c80), each step lasting duration + 1 frames, looping
  unless layer flag 0x400 holds the last; 0x084 restarts the timer only when the new animation's
  length differs (0x47b530). `Game::animated`.
- **Saves** keep a layer's turn (0x058), spin (0x056), rotation cycle (0x057), breathing zoom (0x054) and its
  endless shake (0x05b with time 0, restarted on load), from the record 0x57f148 + 0x1c4 n that
  0x4551e0 rebuilds the sprite from.

### One script step, several actions (2026-12-09)

The exe runs every builtin at once on its sprites; the player used to draw only where a step left
the scene. Found with `NEXAS_STEPLOG` (nexas_run writes each step's builtins) over all 210 scenes:

- **0x044 / 0x045** make the sprite where they put it, at 100 %, unturned (0x47f6a0 / 0x47f760); a
  move, scale, rotation or turn of the same step runs from there (ACT_A_OP @3152: `#BG001.bmp` put at
  (-800, 0) and moved to (-800, -600) over 400 units: the pan from the roof down; @5121 the picture
  sliding out). `ImageLayer::show_x / show_y`. A new sprite only for an empty slot
  (`sprite_serial`).
- **Layer actions in order**: a non-queued 0x04f / 0x053 / 0x055 / 0x058 / 0x064 applies the
  sprite's queue at its end and starts now (0x475c50); queued ones join the queue (0x478940); both
  kept in script order (`QueuedSpriteAction::now`, `Game::run_sprite_actions`). E.g. ShowSpm >
  ScaleLayer(0, 0 %) > queued fades > queued ScaleLayer(100 %): a delayed pop-in (504 steps).
- **Removes after the queue**: the actions of the same sprite before a 0x04e / 0x126 with arg 1 run
  on it, then it leaves its slot and is deleted once they end: FadeLayer(20, 0) > RemoveImage(…, 1)
  fades out (516 steps); 0x126 EraseStand(slot, 1) is 0x44be50's 0x479420 path too (FadeStand >
  OffsetStand > EraseStand: slide-and-fade exits, 345 steps). `Game::dying_stands_`.
- **0x127 with time 0** moves the sprite at once (0x476340, 0 frames), before a 0x123 of the same
  step glides it (ACT_A_OP @4175: the robot dropped 600 below, slid across unseen, rose).
  `SceneState::stand_offset_snaps`.
- **Walk-ins**: 0x120 / 0x121 in a slot, then 0x123 to another in the same step: the sprite starts
  at the first slot's place (plus the entry slide) and the 0x123 glide takes it on (0x422310).
  `StandState::spawn_slot`, `Engine::stand_place`.

### Message lines, script buttons (2026-12-09)

- **Message lines** (0x46c660): per row, under its first glyph that is not a space (0x4682c0 skips
  them): that glyph's top + height (+ 2); a row of spaces only has none (`@s1010 @n@s4040…`).
- **Script buttons** (CSelectButtonManager 0x462250): the pointer on another button plays
  SystemSE_Cursor (0x4625b7), a click SystemSE_Select (0x462394; SystemSE_Fail on a disabled one,
  0x4623af), a cancel SystemSE_Cancel (0x46241c).

## Sound and text (module audit, 2026-12-08)

- **SE pitch**: 0x174 arg 3 / 0x175 arg 4 (%): the buffer plays at its rate × pitch / 100 (CSE
  0x420770 SetFrequency). `AudioRequest::pitch`, `AudioMixer::play(…, pitch)`.
- **Voice on going on** (0x43a43c): stopped only with row 160 on, fading over 12 frames (0x4250f0).
- **Voice ducking** (rows 158 / 159, [0x6328e0] / [0x6328e4]): CBGM / CSE each own a counter of 32
  frames from 0x100 to 0x80 (0x41c2e7, 0x41ff37) that moves up while a voice object exists
  ([0x640944]) and the row is on, else down; the volume is × it >> 8 (0x41ce60, 0x420690).
  `Game::step_duck`, `AudioMixer::set_duck`.
- **Voice switches** (rows 244-272, [0x64b4d4 + 4n]): the message voice (0x46c3b0) is not played,
  and the old one not stopped, when the speaker's Char.dat column 2 (in-memory +0x20, after the
  28-byte name string and column 1) names a switch that is off. `Engine::char_voice_switch_`.
- **@s00HH** (0x469ca0 case 's'): size group HH of the table at 0x64b318 (System.dat 420 + 4·HH
  width, 421 + 4·HH height, 422 / 423 spacing and row gap); HH 3 = the message's 22 × 30.
- **Keys** (0x524e30, tables 0x57cf00-0x57cf40): a held button fires once (the arrows repeat);
  Enter / NumpadEnter / Space are A, Esc / Backspace are B (row 184's function), Tab is D (not
  traced in play). The shortcuts are the 8 keys of 0x6328b0 (F1-F7, F9; rows 169-175); the
  player's own F5 / F9 / A / S / H were removed (the exe's F9 plays the "Ganbare" scene). The
  backlog takes Home / PgUp / PgDn / End (0x42f3b0 / 0x42ef20 / 0x42f150 / 0x42f4a0): top, a
  screen up, a screen down, the bottom.
- **Bar buttons** (control bar ctor 0x481d50, system bar, auto / skip bar): CButtons from Button.dat
  rows 3-13, 27-29, 30-35 — their picture at the row's place, the hover picture or glow, the pin's
  `on` picture while pinned, SystemSE_Cursor when the pointer enters one and SystemSE_Select on a
  click (0x42bd3c). `Game::bar_exe_button`.
- **Confirmations 0 / 1** (save / load, 0x459c60) take rows 96 / 98 only inside the save list (game
  mode 0x40) and 100 / 102 elsewhere (the save bar in play).
- **BGM title** (CBGMName 0x458450 / 0x458750): slides from x to x + 32 decelerating over 36 frames,
  title at y 4. **Info line** (0x45ea26): while shown, white added over its box (blit 0x100) at a
  triangle 0 → 64 → 0 every 64 frames (Avalonia's fill may draw it blended instead of added).

- **BGM volume** (0x41ce60): × Bgm.dat column 3 / 100 (30 for every マジこい！ track).
- **0x175 / 0x176** loop only when the channel is >= 0 and the last ("once") argument is 0 (CSE
  ctor 0x41fdd0); 0x174 never loops. Looping ones are kept for a load (0x62f438).
  0x176 is (channel, name, fade, volume, start volume, pan, pitch %, once): 0x44ab40 keeps argument
  3 as the volume (0x62f47c, what 0x178 sets) and 6 as the pitch (0x62f484). S 0x18b (0x56f040) and
  A 0x1a0 (A-1 0x4c3e80) take the same; there a looping play is ignored while the channel already
  has a looping sound (S 0x42cd70, A-1 0x4c45e0).
- **0x17b** with -1 closes only the sounds that have no channel (0x4208a0: CSE +0x9c < 0; S 0x190 →
  0x54dd90, A 0x1a5 → A-1 0x4a9750, Dive2 0x5dda05); the numbered ones go on.
- **0x160** is (index, value, save): dispatcher case 0x160 stores argument 1 and argument 2 asks for
  the system data to be written. System.bin #0 clears flags 14-18 with it at every start.
- **Message wrapping** (types 1, 2, 0x10): System.dat 33 on: an opening 「 / 『 / （ first on a row
  adds 999 / 1 / 100 to +0x1d8, its closing one anywhere takes it off (0x46aa3d); a new row starts
  one cell in while it is >= 1 (0x46b8d0). System.dat 32 on: with fewer than 4 cells left after a
  glyph and more text after them, when that glyph and the n after it are all of the two
  line-break classes (0x46bab0: ・：；！？゛゜‐’”）〕］｝〉》」』】、。，． / ‘“（〔［｛〈《「『【), the row ends
  there and its glyphs are stretched to the full width (0x46b940).
- **Saves** also keep the screen effects' end values (0x632158-0x632604, rebuilt by 0x451f40), the
  looping sounds and the BGM's script volume.
- **Curtain flags**: [0x6311b8] (saved) is set by closing transitions, cleared by opening ones when a
  background exists and by every 0x0ae / 0x0af (0x4500d0, 0x450310); [0x57ee49] is the screen
  covered, which only transitions touch. A load comes back closed when the background row is set
  and 0x6311b8 is (0x451f40). `SceneState::curtain_closed` / `screen_covered`.

## Transitions

Each transition builtin creates one class (`tools\re\classes.py <exe> <id>…`); its vtable entry 1
draws it. Opening ones clear the curtain flag 0x6311b8, closing ones set it and the colour
0x632160. All take a picture of the screen when they start (texture +0x3c) and draw only that
picture, over the curtain colour, until they end.

| Builtins | Class (vtable) | Draw |
|---|---|---|
| 0x0ba-0x0bd, 0x0c3, 0x0c4 | CFade (0x556824) | 0x495b60 |
| 0x0c0 | CCrossFade (0x556674) | 0x4949b0: at a zoom >= 100% and no turn the old picture copied as it is (0x494b24), the new one over it with 0x80 at the counter |
| 0x0cf, 0x0d0 | CMosaicFade (0x5569c4) | 0x496690 |
| 0x0d6, 0x0d7 | CScrollFade (0x556d14), ctor 0x497520 | 0x4978a0 |
| 0x0dc | CScrollCrossFade (0x556c44) | 0x497330 |
| 0x0e0, 0x0e1 | CCurtainFade (0x556754), ctor 0x495150 | 0x4955a0 |
| 0x0e2-0x0e5 | CRuleFade (0x556b74) | 0x496f70 |
| 0x0e7, 0x0e8 | CTurnFade (0x556eb4) | 0x497f70 |
| 0x0eb-0x0ee | CWaveFade (0x557054) | 0x498ad0 |

The time argument goes into a CCounter: `value(from, to)` (0x41e120) = from + (to - from) × cur /
total; the 0x10000 / 0x20000 bits of the time pick accelerate / decelerate.

**Blit flags** (the last two arguments of a surface draw, vtable +0x2c / +0x30; read from the
software versions in CMemorySurface, dispatch 0x51eb7a, vtable 0x557c0c). They write the
destination, they do not blend with it:

| Flag | Method | Destination |
|---|---|---|
| 0 | +0x158 0x50e9d0 | copy |
| 0x10 | +0x170 0x50e600 | src × v >> 8 per channel (towards black); v ≤ 0 black, v ≥ 256 copy |
| 0x20 | +0x174 0x50e500 | src + ((255 - src) × v >> 8) (towards white); v ≤ 0 copy, v ≥ 256 white |
| 0x80 | +0x17c 0x50e330 | src + ((dst - src) × (256 - v) >> 8); v = 128 (src >> 1) + (dst >> 1); v ≤ 0 dst, v ≥ 256 copy |
| 0x100 | +0x180 0x50e190 | min(255, dst + (src × v >> 8)) per channel; v ≥ 256 min(255, dst + src) |
| 0x200 | +0x184 0x50dfe0 | max(0, dst - (src × v >> 8)) per channel; v ≥ 256 max(0, dst - src) |
| 0x100000 | +0x17c, then +0x180 | 0x80, then 0x100 |

The constructors take a mode: 0 open from black, 1 open from white, 2 close to black, 3 close to
white (CFade 0x0ba 0, 0x0bb 2, 0x0bc / 0x0c3 1, 0x0bd / 0x0c4 3; CRuleFade 0x0e2 0, 0x0e3 2, 0x0e4 1,
0x0e5 3; CWaveFade 0x0eb 0, 0x0ec 2, 0x0ed 1, 0x0ee 3). The picture drawn is the screen as the
script left it when the builtin ran: the new screen for the opening ones, the old one for the
closing ones; CCrossFade and CScrollCrossFade have both. `Game::transition_blend` computes every
frame per pixel from those pictures; the register tricks (per-byte multiply, saturated subtract,
packed lerp, the divide by 360) were checked equal to its per-channel formulas on random values.

**CFade** (draw 0x495b60): flag 0x10 at the counter (mode 0) or 256 - counter (2), flag 0x20 at
256 - counter (1) or the counter (3). 0x0c3 / 0x0c4 also take a zoom (sx%, sy%, cx, cy); with 100%
(all but two calls in マジこい！) the draw is the plain one.

**CCrossFade** (0x0c0, draw 0x4949b0): screen cleared, old picture with flag 0x10 at 256 - counter,
new picture over it with flag 0x80 at the counter — the old one is darkened twice, so the middle of
a crossfade is darker than either picture.

**CRuleFade** (time, rule, noWait; ctor 0x496c10, draw 0x496f70): the file is
`Rule%02d.fil` with (rule & 0xffff) + 1 (System.pac has Rule01-17; the scripts pass 0-16), bits
0x10000 / 0x20000 flip it in x / y and 0x40000 inverts it (loader 0x514360, mask kept in the
picture's alpha), the last toggled for modes 1 and 3. With V the counter (modes 0, 3) or 256 -
counter (1, 2) and k = mask + 2V - 256 (0x503110 / 0x502fd0): black modes k ≤ 0 black, k ≥ 256
the picture, else picture × k >> 8; white modes k ≤ 0 the picture, k ≥ 256 white, else picture +
((255 - picture) × k >> 8).

**CWaveFade** (time, amplitude, frequency, noWait; both clamped to 0-9; ctor 0x498830, draw
0x498ad0): tables built at start (0x527d80): sin / cos of i / 65536 turns × 1024, √(a² + b²) × 1024
and atan2(b, a) in degrees × 1024 for a, b in 0-255 (distance 0x431760 and angle 0x4986e0 scale
larger values into them). Per screen pixel, from the centre: r, angle; amp = sin[(((r - P × 1024)
<< frequency) & ~7) × 8 / 360 & 0xffff] × (256 - P, or P in the white modes) >> (9 - amplitude);
the source is the pixel moved back by (cos, sin)[angle × 64 / 360] × amp (>> 10, + 512, >> 10),
darkened (whitened) by P; a source outside the picture leaves the screen's pixel as it was (the
first frame is black for mode 0, white for 1). At 360° the index is 65536 and the exe reads the
next table (cos[65536] = angle[0], sin[65536] = cos[0]).

**CMosaicFade** (0x0cf mode 0, 0x0d0 mode 2; draw 0x496690): k = 65 - P/4 (modes 0, 1) or P/4 + 1
(2, 3); the picture is stretched into (w / k) × (h / k) with flag 0x10 at P (0) or 256 - P (2) and
stretched back over the screen. The stretch blit (0x51e320) maps destination pixel i to source
i × source / destination (its DDA checked equal), after clipping the start.

**CTurnFade** (0x0e7 mode 0, 0x0e8 mode 1; time, direction 0-3, noWait; draw 0x497f70): screen
cleared, the picture turned about the centre and drawn with flag 0x10 at P (mode 0) or 256 - P
(1); direction 0 / 2 turn the yaw, 1 / 3 the pitch, by (P - 256) or (256 - P) × 64 (mode 0) and P
or -P × 64 (mode 1), 65536 a full turn.

**CFade zoom** (0x0c3 / 0x0c4: time, sx%, sy%, cx, cy, noWait; size = % × 256 / 100): the size goes
from the zoom to 256 opening, 256 to the zoom closing; the picture is stretched into cx - cx·s >> 8
… cx + (w - cx)·s >> 8 (likewise y), the screen cleared to black when the size is below 256.

**CScrollCrossFade** (0x0dc: time, new direction, old direction, noWait; ctor 0x497060, draw
0x497330): screen cleared; the old picture moves from 0 to its direction × screen size with flag
0x10 at 256 - counter (copied unchanged when its direction is 0), the new one from its direction ×
screen size to 0, blended over with flag 0x80 at the counter. Directions as CScrollFade.

**CScrollFade** (time, direction, noWait): direction 1-8 clockwise from right (0x4977c8: 1 (1,0),
2 (1,1), 3 (0,1), 4 (-1,1), 5 (-1,0), 6 (-1,-1), 7 (0,-1), 8 (1,-1)). Mode 0 (0x0d6) moves the
picture from direction × screen size to 0 drawn with flag 0x10 at the counter (0 → 256); mode 2
(0x0d7) from 0 to direction × screen size at 256 - counter.

**CCurtainFade** (time, noWait): counter P = 0 … screen width + 256; the picture is drawn, then per
20 px column at x, v = 256 - P + x (0x0e0) or P - x (0x0e1): v ≥ 256 the column is filled black,
0 < v ≤ 128 each 20 × 20 tile gets `CurtainFade.bmp` (System.pac, a 20 px grey ramp 255 → 8)
with flag 0x200 at 2v, 128 < v < 256 the ramp is first drawn into a 20 × 20 surface with flag 0x20
at 2v - 256 and that is drawn with flag 0x200 at 256. `Game::curtain_blend` does this per pixel;
the register tricks of the exe (per-byte multiply, saturated subtract) were checked equal to the
per-channel formulas on 200,000 random pixels.

## Draw order and the camera

Every sprite has a draw order (+0x98, smallest drawn first) and a draw group (+0x94). The main
draw (0x47bf20) draws the groups 0x02 and 0x80 (0x86 with its fifth argument) in order through
0x47e760, then the other groups over that picture (0x47d95e): 0x08 (flag 0x40, CSpeedLine 0x1925a,
CRadialLine 0x1925b) moved by both scroll (+0xe4…+0xf8, disabled by flag 0x08) and world shake
(masked by +0xfc, disabled by flag 0x10) under the message window (and included in save thumbnails),
0x10 (the message window 0x468774, its lines 0x46857a, flag 0x02 layers over it) moved by window
shake (0x57eed0/0x57eecc, disabled by flag 0x10), and 0x20 (flag 0x80, UI bars/menus) not moved.

| Sprite | Order |
|---|---|
| background (0x431810, base constructor 0x470dbf) | 1 |
| image layer n (0x044 / 0x045, 0x47f70d → 0x47fbc0) | n + 104019 with flag 0x80, + 103019 with 0x02, + 102002 with 0x40, + 101002 with 0x01, else n + 2 |
| stand in slot s (0x4217b2, every frame 0x421c44) | min(999 - depth, 999) × 100 + s + 1002 |
| message window (0x46877e) | 103011 |

So a layer without flag 1 is under the stands and one with it over them, both under the window.
The flags pick the group at 0x47208b: 0x80 → 0x20, 0x02 → 0x10, 0x40 → 0x08, 0x20 → 0x04, else
0x02. マジこい！ uses 0, 0x01, 0x400 and 0x401 on its layers, and 0x49 once (System.bin function
8, through 0x06d). The order (+0x98, 0x47fbc0) and group (+0x94, 0x471f70) are set only when the
sprite is made; 0x06d writes the record's flags and the sprite's flag bits (+0x150) only, so a
later 0x06d does not move it (`ImageLayer::order_flags`); a load makes the sprites again from the
record's flags. 0x081's pair is added to the sprite's position (0x4737ca).

**Depth.** 0x121's fifth argument (0x120: 100) is the stand's depth in % (not an opacity): kept in
the slot's record (0x6286f4, set only when the slot was empty, 0x44b25c) and given to the sprite
as its counter +0x240 (× 256 / 100). The draw (0x4739d5) scales every sprite without flag 0x80 /
0x40 by (camera zoom << 8) / depth about the camera's eye point, after its own scale. The camera
(0x632ce8) is reset from System.dat each time a background is made (0x431953): 48-49 (+0x330,
+0x34c), 50-53 the screen zoom and centre 0x0ff drives (+0x204, +0x220, +0x244, +0x260), 54 the
zoom (+0x1a4, 100 %), 55-56 the eye point (+0x1c0, +0x1dc: 400, 150), 57 on angles (× 65536 /
360). The eye point is those counters plus the scene group's +0xa4 / +0xa8, zeroed by the base
constructor 0x47b0a0. マジこい！ puts two stands at another depth (150 and 75).

**3D turns.** A sprite with an angle (counters +0x2cc 2D, +0x320 yaw, +0x374 pitch; 65536 a
turn) is drawn by surface +0x44 (Direct3D 0x5185e0) with its rectangle, pivot and the three
angles: D = 3 · max(w / 2, h / 2) (0x5186aa), each corner minus the pivot through
D3DXMatrixRotationYawPitchRoll(-yaw, pitch, angle) and D3DXVec3TransformCoord, then put at
x · D / (z + D) + pivot (rhw D / (z + D), 0x518847). The player sends such a sprite as a quad
(DrawKind::SpriteQuad) and the frontend maps the picture onto it. The screen's turn (0x101:
counters +0x2a0 yaw, +0x2bc pitch, +0x284 roll; 0x434fa0) goes through the same draw (+0x20,
0x518b30) for the world picture, about the centre of its zoomed rectangle (0x47d0e5); CTurnFade's
picture likewise (`Game::transition_blend`, through the inverse of the square-to-quad map).

**Sprite waves.** 0x05c (layer) and 0x134 (stand) (time, amplitude, frequency, speed) set a
sprite's wave A (0x477c50: counters +0x3c8 amplitude, +0x3e4 speed, +0x404 frequency, phase +0x408
= 0) or B (0x477dd0: +0x40c, +0x428, +0x444, phase +0x448 = 0), kind +0x400 = 0 (rows). The
sprite draw (0x474087) passes them to surface +0xc0 → +0xbc (0x50fdc0), the row wave of 0x0f6
placed at the sprite: A moves screen row y by (cos[(phaseA + 8 · freqA · y) & 0xffff] · ampA +
0x200) >> 10 sideways, B takes it from the sprite's row y - (cos[(phaseB + 8 · freqB · y) &
0xffff] · ampB + 0x200) >> 10, over the sprite's rows ± ampB; the strip is widened by ampA on
each side only when the sprite is as wide as the screen (0x473c35). Phases move by speed << 6 a
frame (0x472f8d, 0x473012). The player cuts the sprite into one-pixel rows in `draw_layer`.

**Fade modes.** 0x064 / 0x13a (layer, easing<<16 | time, mode, value %, queued, wait) set the
sprite's blit flag (+0xcc, stands start at 0x80) from the mode: 0, 0x10, 0x20, 0x80, 0x100,
0x200, 0x100000 for 0-6 (0x448947), and fade the value (counter +0x544) to value × 256 / 100.
The sprite is drawn with that flag at the value (0x473790; flags 0x10000000 / 0x20000000 from
+0x154 mirror it). The call is made on the sprite's own surface (ecx = +0x3c, the destination
pushed, 0x474068): plain +0x54 (0x512410) → +0x50 (0x51a7e0), scaled +0x4c (0x51a610), turned
+0x44 (0x5185e0); CAnime parts likewise call each part's +0x44 (0x52d1f0). With a texture source
(+0x24 & 1) and a render-target destination (& 0x10000) all of them end in the Direct3D draw
0x517230 (otherwise a CPU copy, 0x51d990). There (SetTexture / ALPHABLENDENABLE / SRCBLEND /
DESTBLEND at 0x5169e0, stage 0 ALPHAARG1 / ALPHAOP at 0x516940, ARG2 = DIFFUSE) the texture's own
alpha is always kept: 0 SRCALPHA / INVSRCALPHA, alpha = texture (0x517298); 0x80 the same with
alpha = texture × v (0x5173dd → 0x51777b); 0x10 colour × v, alpha = texture (0x51737c); 0x20
whitened by pixel shader 0x632d10 (`r0 = t0 + c1 · (1 - t0)`, alpha t0.a, 0x51740e); 0x100
SRCALPHA / ONE, alpha = texture × v (v capped at 255, 0x517497); 0x100000 the 0x80 draw, then the
0x100 one. マジこい！ uses 2 and 4 to flash buttons (CharSelect.bin, System.bin function 4) and 6 to
fade stands out (7 calls). The player draws them in `GameCanvas.DrawSprite` (aux).

The other Direct3D draw, 0x5177c0 (surface +0x20 / +0x24 / +0x28 / +0x2c / +0x30), takes the
alpha from the diffuse alone for 0x80 (ALPHAARG1 = DIFFUSE, SELECTARG1, 0x5179e6 → 0x517a2a), and
for 0 copies with blending off (0x51782e). A sprite takes that path only when bit 4 of its +0x150
is set, which 0x46f410 does for a CScriptObject (0x47f960): a surface the script fills itself, such
as builtin 0x049's coloured box (0x446230), whose pixels have no alpha of their own. The screen's
own pictures (the world under a turn or zoom, 0x518b30) use it too. In D3D the value 2 means
TEXTURE as an argument and SELECTARG1 as an operation; the earlier reading took one for the other.

**Screen effects.** The camera object 0x632ce8 keeps one screen effect (+0x14c): 0xf1 type 1,
0x0f2 type 2, 0xf3 type 9, 0xf4 type 10, each with counters +0x150 / +0x16c / +0x188. The main
draw (0x47c0a4) turns it into a blit flag for the world picture (drawn again over the screen
before the second pass, so the message window is not touched): type 1 0x10 at the value while
below 256, type 2 0x20 at the value while above 0, type 9 0x400 with the colour of the three
counters unless all are 255, type 10 0x800 with the colour unless all are 0. マジこい！ uses only
0x0f2 (white flashes, value %; 100 is 256, which the Direct3D 0x20 draw turns into alpha 0 —
the player draws it white as the software blit 0x174 does). 0x0f2 also opens the curtain when
there is a background (0x44356e). 0x0b2 (time, value %, wait; 0x450510) gives the background
sprite blit 0x10 (starting at 256 when it had another) and fades its value; a new background
resets it (0x4500e1).

**0x0f6 and 0x0fc** are read by the main draw (0x47c2c7 …) with a dozen other counters of
0x632ce8 that make the world picture be drawn again in pieces (0x47cc21 …): 0x0fc (time,
pattern, strength %, distance, copies; 0x4344d0: +0x4e0 at once, counters +0x4e4 × 256 / 100,
+0x500, +0x51c) draws it, then for k = 1 … copies each direction of the pattern (table 0x57d678:
0 the four diagonals, 1 all eight and the centre, 2 the four sides, 3 left / right, 4 up / down)
again moved by k · distance / (copies + 1) with blit 0x80 at strength - (k - 1) · strength /
(copies + 1) (0x47d13c). 0x0f6 (time, amplitude, frequency, speed; 0x4338d0: counters +0x370,
+0x38c, +0x3a8 at once) then redraws it row by row through surface +0xa0 (0x510260, arguments
pushed at 0x47d3ff): row y shifted by (cos[(phase + 8 · frequency · y) & 0xffff] · amplitude +
0x200) >> 10 and stretched over the width plus the amplitude on each side; the phase +0x3ac moves
by speed << 6 every frame (0x4277d1). Surface +0xac (0x50ffc0) is the column twin; both take a
second wave on the source rows / columns and a random jitter (MSVC rand, seed 0x57c4a4) that
マジこい！ never sets. `Game::screen_blend` does both.

**Second pass.** The main draw walks the sprites once more in their order after the world picture
(0x47d95e) and draws groups 0x10, 0x20 and 0x08 (flags 0x02, 0x80, 0x40), so those layers are
outside the world's zoom, turn, waves, white and transitions, like the message window
(`Game::draw_second_pass`; in マジこい！ the title buttons, flags 0x49).

**Waves, turns and saves.** The sprite draw (0x473e21) takes a sprite with any angle (2D, yaw or
pitch, each counter masked to a turn) to the 3D draw (0x474649), which has no wave; a scaled one to
the scaled draws (0x4741f2), the others to the plain ones, each with a wave variant used while an
amplitude counter (+0x3c8, +0x40c, +0x44c) is above 0. 0x05c / 0x134 also write the wave into the
sprite's record (layers 0x57f148 + 0x1c4 × layer, +0x134 …; stands 0x6286a8 + 0xe4 × slot), which
saves keep and a load puts back into the counters (0x4551e0): saves keep the waves ("Wave").

**Button hover callback.** 0x0ab (function, first button, cancel, time, keys; handler 0x43eb81 →
0x44afe0) keeps the function in [0x632274]. The wait object (ctor 0x462100, update 0x462250) and
each button (0x47fc40) run it through 0x454ba0: function (code, layer) of the current file, stepped
to its end at once (0x51fa10 until 0), then the script goes on where it was. Codes: 0 the pointer
came onto a button, 1 it left one, 2 a button was clicked (before 0x0ab returns its layer), 3
cancel (right click when the third argument is set and the menus are off, +0x118; 0x0ab returns
-1), 4 the time ran out (time × 3 / 5 frames, +0x11c; マジこい！ passes 0), 5 / 6 the wheel up /
down with the focused button. System.bin function 4 scales a title button to 120 % with fade mode
2 and a pulse on 0, back on 1; CharSelect.bin uses its function 1. `ScriptVm::run_callback`,
`Game::button_callback`.

**Afterimages** (0x139, see `Afterimage`): (slot, time, interval, order, life, mode, p %, q %, r %,
queued, wait; handler 0x44d6f0, sprite 0x4782f0). The interval and the life are × 3 / 5 frames (1
stays 1); the counters +0x4ec / +0x50c / +0x528 go from where they are to p / q / r × 256 / 100
over the time (× (32 - stand effect speed) / 16) with its easing. The sprite's update (0x47311f)
counts frames (+0x4dc); at the interval it restarts and, while +0x4ec is above 0, makes a copy
(ctor 0x470e30 / 0x4716c0, flags | 0x20) at order + the stand's order - 1 with the mode's blit flag
(0x44d6f0's table, as 0x064) at alpha +0x4ec, the stand's scale and turn; the copy fades to 0
(0x4792a0) and scales its x by q / 256 and y by r / 256 (+0x25c x, +0x278 y; 0x478ae0) over its
life, then is deleted (0x479420, queued action 0x37). The copies keep coming after the time while
p stays above 0. マジこい！'s one call (ACT_B #110: 57, 10, 8, 0, 20, 3, 100, 300, 100) leaves a
copy every 4 frames that widens to 3 × over 12 frames as it fades.

**Culling.** Both device setups set D3DRS_CULLMODE (22) to D3DCULL_NONE (0x51629a, 0x5163fd), so a
picture turned past 90° shows its back, mirrored, as the player draws it.

**BGM fade-in.** 0x180's fade time goes to the BGM constructor (0x442500 → 0x4090f0 → 0x41c1d0),
which turns it into frames like the other times: 1 stays 1, else (v & 0xffff) × 3 / 5, at least
1 (0x41c575).

## In the exe, never used by マジこい！

Checked against the scripts (every `@` code in the parsed strings: マジこい！ uses only @v @n @s @k
@h @H @a @e @w) and the builtin counts in docs/builtins.tsv. Done means built from the exe and
untested by any script.

- Text codes (CString 0x469ca0; parsed this way only when `MessageText::exe_codes()`, i.e. for the
  マジこい！ generation — Aozora / Parfait keep the earlier guesses, their exes are not read):
  - `@c` (done): sets +0x1c4 from where it stands; each row from the one holding it is centred at
    its end by (width - glyph width - last glyph x + first glyph x) / 2 (0x46c200).
  - `@l` (done): +0x202, the voice starts with character -1 (no per-character switch / volume).
  - `@p` (done): type & 1 text stops (wait flag 8) until a click; `@tNNNN` (done): with a voice
    playing, until its position reaches NNNN × 10 ms (flag 0x40, position 0x43bef0), else as @p.
    A click while typing shows up to the next hold.
  - `@fNN` (done): each glyph fades in over NN × 3 / 5 frames from when it shows (CChar 0x467380).
  - `@r` (done): reading glyphs column 448 wide (half for one cp932 byte) and 449 high, column 450
    apart, 449 above the row, centred over the base. Not done: the base spread out when the reading
    is wider (the do-while after 0x46b... in case 'r').
- Builtins 0x066-0x06b (dispatcher 0x43e3f0-0x43e4ee):
  - 0x068 (done, 0x448d20): (layer, dx, dy, from, to): moved by (dx, dy) × (BGM ms - from) /
    (to - from) once the BGM's position (0x43c040: samples × 1000 / rate) is past `from`.
  - 0x069 (kept, 0x43e4..): +0x65a, the sprite's update leaves its counters +0x2cc / +0x2e8 alone;
    which player motion those are is not mapped, so the flag has no effect yet.
  - 0x06a (done, 0x448d80): flip bits +0x154: arg 1 → 0x10000000 (across), arg 2 → 0x20000000.
  - 0x06b (done, 0x448dd0): +0x654 / +0x655, tiled across / down from ((x + 10000000) % w) - w
    over the screen + 2 widths (draw 0x473790).
  - 0x066 (0x448bb0 → 0x478660: two counters +0x5c4 / +0x5e0 and flag +0x65b) and 0x067
    (0x448cd0 → 0x479470: +0xec-+0xf8, 100 when 0): arguments kept; their use in the draw not read.
- 0x052 / 0x128 (done, 0x447360 / 0x44c0a0): (sprite, time, depth %, queued, wait), the depth
  counter (0x4771e0) moves to depth × 256 / 100; layer wait type 4 (0x200000), stand type 2
  (0x200, stand speed). The queued form (0x478c10) moves at once here.
- The screen roll counter +0x284: written by 0x434ea0 via 0x444210 for builtin 0x100 (`ScreenRoll`,
  never called by マジこい！; 0x109 is `ScreenClipRect` 0x444480 → 0x435aa0). The screen
  shake's angle +0x134: written only as 0 (init 0x433xxx) and from saves, so 0 — as the player.
- 0x108 radial lines (done, `Game::start_radial / step_radial / draw_radial`): arguments (time,
  rate, cx, cy, radius, width, height, alpha %, life, R, G, B, wait), arg 7 passed in eax
  (0x43f989); 0x4443f0 and 0x435900 both scale it × 256 / 100, so the alpha is arg 7 × 256 / 100
  × 256 / 100. CRadialLineManager (ctor 0x484ad0, update 0x484dc0, set 0x4853a0) keeps 11 counters
  (rate, cx, cy, radius, width, height, alpha, life frames, R, G, B; cx / cy start at 400 / 300)
  moved to their targets over time × 3 / 5 frames with the time's easing bits. Each frame the
  rate's value is added to an accumulator and every 16 makes a CRadialLine (ctor 0x4847d0):
  angle = 2 × (LCG >> 16 & 0x7fff) (seed [0x57a7e0] × 0x343fd + 0x269ec3, shared with the shakes),
  placed at centre - cos / sin × radius (+0x200 >> 10); RadialLine.spm stretched to (width << 8)
  / frame width, (height << 8) / frame height, turned by the angle, drawn added (0x2000) in R / G
  / B × its alpha counter >> 8, each channel's low byte (the alpha from the alpha target to 0 over
  life frames, then gone); live lines take the current width, height and colour each frame. The
  manager goes when the rate is 0 with no lines, or the alpha / width / height counters reach 0.
  Drawn in group 0x08 of the second pass (order 0x1925b, under the message window, after world post-processing). Not done: the queued / skip details.
- 0x107 speed lines (done, `Game::start_speed / step_speed / draw_speed`): arguments (time, rate,
  angle °, speed, length, thickness, alpha %, R, G, B, wait); args 2 and 6 go in ecx / eax
  (0x43f93f / 0x43f943); the angle becomes degrees × 65536 / 360 (0x444390) and the alpha arg 6 ×
  256 / 100 twice over (0x444350, 0x4357c0). CSpeedLineManager (0x4860b0, update 0x486390, set
  0x486a60): 9 counters from 0 (rate, angle, speed, length, thickness, alpha, R, G, B) moved like
  the radial ones; each frame rate × speed is added up and every 1000 makes a CSpeedLine (when
  alpha, length and thickness are above 0) whose start (0x485cf9-0x485f3b, LCG [0x57a7e0]) is: angle
  0 x 0, y rnd(H + b) × 256 - b (b, the thickness, unshifted on this path); 0x4000 x rnd(W + b) ×
  256 - b × 256, y 0; 0x8000 x W × 256, y rnd(H + b) × 256 - b × 256; 0xc000 x as 0x4000, y H × 256;
  otherwise p = LCG % 100 against s = sin × 100 (+0x200 >> 10): below 0x4000 p < s top edge else
  left; below 0x8000 p < s top else right; below 0xc000 p ≥ -s right else bottom; above p < -s
  bottom else left. Every line moves by (cos, sin)[angle] × speed × 256 (+0x200 >> 10, 1/256 px) a
  frame with the current values and goes once past the screen by more than thickness + length.
  Drawn: SpeedLine.spm stretched (length << 8) / frame width, (thickness << 8) / frame height,
  turned by the angle, added (0x2000) in R / G / B × alpha >> 8; group 0x08, order 0x1925a.
- The second BGM (done): 0x17f now (0x442410), 0x181 with a fade (0x442600), 0x183 stop (0x4093e0,
  wait 0x4000), 0x185 volume (0x41c940 on 0x640938), on the player's Bgm2 channel.
- CAnime's checker surface (0x529da0): dead code here — +0x78 is set only inside 0x529da0, which
  the loader (0x52a120) calls only when +0x78 is already set.
- Config strings (done): centred on their ink box by the frontend (`DrawInkCentre`): CConfigString
  puts the CString at X - width / 2 + its +0x1e8, Y - height / 2 + its +0x1ec (0x45bf17-0x45bf71),
  width / height being the furthest glyph bitmap edges with the outline.

## Not from the exe yet

All Majikoi-generation gameplay, UI, text, config, save-list, extras, graphics, and VM items have
now been read from `まじこい.exe` and matched in OpenNeXAS. Remaining unexercised internals (no
Majikoi builtin calls them):

- Sprite depth counter animation (`0x4771e0`, called only by internal helpers `0x4473f0`, `0x44c145`,
  `0x4754e1`, `0x475f0a`, `0x478c3d`) and screen roll (`0x100`, `+0x284`) / screen clip rect (`0x109`,
  `+0x554..+0x5a8`): never called by マジこい！ scripts.
- (Done 2026-12-09) Saves keep the second BGM too (`Bgm2Row` / `Bgm2Volume`, 0x6322cc / 0x6322d0);
  a load starts both again at their script volumes with a fade time of 0x32 (0x451f40 through
  0x4090f0 / 0x409240: 50 units = 30 frames).
- 0x454c70's darken / white test reads the targets, not the counters. The bars' keyboard keep flag
  +0x100 (slot 6: 0x4821c0 control bar in normal play, 0x481d10 auto / skip bars) is not used:
  the player has no keyboard focus on the bars. (Done: queued 0x131 / 0x05b go behind the sprite's
  queue, type 0x15 waiting for the shake counter; the auto / skip bar shows only while the mouse
  in use is in its strip or it is pinned, 0x481a70 / 0x4837e0, [0x57eecb] cleared after 0x80
  idle frames or by a key.)
- 0x479a40 is not a hit test: it is a sprite's screen bounding box (scale about its centre, the
  camera's (zoom << 8) / depth about the eye, + the shake amplitudes, × 3 half-extents when
  turned), used by CStand when a stand changes picture to cut the crossfade's region. The player
  crossfades the two sprites themselves, so it has no counterpart.
- (Audited 2026-12-12, `K_world_draw.md`) `0x47bf20` world draw and the second pass (`0x47d95e`):
  fixed `ScreenScroll` (`0x105`) sign (`-I(1), -I(2)` per `0x47e760:3054`), moved world shake & scroll
  before zoom/3D turn per-object respecting creation flags `0x08` (no-scroll) / `0x10` (no-shake) so
  curtain/darken/white/transitions are never shifted, stretched `0x0f8` vertical wave by `±amp` (`0x510260`),
  ordered curtain/transitions/darken/white before `screen_blend` (with `blur_copies >= 1` and mutual exclusion
  of `0x0f1..0x0f4`), split second pass into group `0x08` (before message, included in thumbnails, with
  `CSpeedLine`/`CRadialLine`) and groups `0x10`/`0x20` (after message, excluded from thumbnails), wired
  `ScreenRoll` (`0x100`) into `turn_point`, handled `item.Aux` / `opaqueBlit` in `GameCanvas.DrawSpriteQuad`,
  and cleared `GameCanvas.DrawGroup` offscreen bitmaps to opaque black. Remaining unexercised `0x47bf20`
  features (0 calls in マジこい！): column waves `0x0f7`/`0x0f9`, jitter `0x0fa`/`0x0fb`, mosaic `0x106`,
  clip rect `0x109`, custom clear color `0x10a`, and 32×24 trail border (`0x103`/`0x104`).
- The screen shake's angle +0x134 for flag `0x80` (taken as 0; never passed by マジこい！), and the
  LCG at `0x57a7e0` being shared with other objects (the random directions differ from the exe's).
- Texture alpha (settled 2026-12-09, see Fade modes): sprites and stands keep their texture's
  alpha in 0x517230 (ALPHAARG1 = TEXTURE; × v for 0x80 / 0x100), which the player matches
  (`GameCanvas.DrawSprite`: picture alpha × opacity; DrawFadeTint keeps the alpha for 0x10 /
  0x20; DrawPlus adds src × alpha × v). The diffuse-only 0x5177c0 path is for pictures with no
  alpha of their own (CScriptObject boxes, the world picture). Blit 0 on a sprite keeps the
  texture's alpha at full strength and ignores v (0x517298); the player matches it: a layer with
  blit 0 is sent as aux 1 (`draw_layer`), drawn without the opacity. Not checked: the per-row wave
  path +0xc0 / +0xc4 (0x50f680 → +0xc8) and the CPU fallbacks (0x51d990, 0x51ea30), used only when
  a source is not a texture or a shader is missing. No ALPHATESTENABLE is set anywhere.
- `0x200` (subtract, `0x517b2f` 3-pass invert-add-invert) and `0` (opaque copy, `0x51782e`) of
  0x5177c0 are implemented.

Verified from the exe and matched in the player (closed from the list above):
- Speaker name (`CNameWindow` vtable `0x553dec`: ctor `0x45f140`, update `0x45f270`, draw `0x45f380`,
  placement `0x43a864-0x43aa6f`): hidden when `CMessageWindow` is null, speaker is empty, or plain CG
  window (`0x157(1)` with row 151 on, sets `[name_CString + 0x200] = 1`); window at System.dat
  140/141 (with face) or 142/143 (no face), frame col 138 (`-1` none in Majikoi), text type 4 → size
  group 7 (cols 452–455: `22 × 30`, wrapped in cols 34/35) at window + 146/147 or 148/149 (centred
  when col 144/145 is set), drawn in the character's `FontColor` (`[0x64b4ec][char_id]` at `0x43aa17`).
- Character text gradient (`0x467dbd`, row 137 `[0x632990]`): 4 modes shift each RGB channel of
  `FontColor` by `(top_delta, bottom_delta)` — mode 0 `(0, 0)`, mode 1 `(0, -0x80)`, mode 2 default
  `(+0x40, -0x40)`, mode 3 `(+0x80, 0)` (table `{0,0, 0,-0x80, 0x40,-0x40, 0x80,0}`) — applied to both dialogue text and `CNameWindow`.
- `GlyphTop = 0`: `0x44f631` (`426 + 28`), `0x4690a3` (`+12` inset), `0x467983` (`tmAscent -
  gmptGlyphOrigin.y`), and outline padding `0x467c13` (`+outline`) vs draw offset `0x46994f`
  (`-outline`) cancel to 0; verified against GDI `CreateFontA(30, 11, ..., SHIFTJIS, "ＭＳ ゴシック")`
  (`tmAscent = 26`, matching `GameCanvas.CellMetrics`).
- Windowless text (`0x43ab88`, `0x43ac39`, `0x46b16f`): `CString` surface height = `extent +
  row_inset + shadow_px + 2 × outline_px + 16`; `box_y = 280 - surface_h / 2`.
- Config font filter (`0x436b6f` → `0x454ad0` / `0x454b00`): Windows `EnumFontFamilies` filters
  `FIXED_PITCH` (`lfPitchAndFamily & 1`), `SHIFTJIS_CHARSET` (`0x80`), `TRUETYPE_FONTTYPE` (`4`),
  `< 30` cp932 bytes, not `'@'`-prefixed; keyboard slider grab arrows (`CSlider::draw` `0x465019`,
  cols 4/5 at `knob_x ∓ (24 + counter_cos(pulse, 64, 0, 16))` with hover alpha) wired in `ConfigScreen`.
- Save list: the comment's colour is slot `+0xd418` = `[0x6323d8]` copied by the save at `0x450cd3`
  (read at `0x46152f` / `0x46002f` as a character for its FontColor, `-1` = colour 7, reset to `-1` on
  comment edit at `0x453439`). Only builtin `0x016` sets it (`0x43d926`, arg 0); `0x438430` resets it
  to `-1`. マジこい！ never calls `0x016`, so its comments are always colour 7. (`[0x632430]`-`[0x632450]`,
  pushed at `0x45309e`, are the `0x108` radial lines' arguments, rebuilt on load by `0x4853a0`.)
  `SceneState::save_char`, saved as "FontColor"; exact `CSaveEditBox` rect (`0x461960-0x461a70`: `x = col231 - 2`, `y = item_y + (50 -
  col473)/2 - 2`, `w = ((col472 + col474) × col229)/2 + 4`, `h = col473 + 4`).
- Extras: `CSlideshowBar` vtable slot 6 (`0x483de0`, shared in vtables `0x551918` / `0x555634`) is
  the keyboard-focus keep-open callback (`+0x100 = 1`); event panel line (`vt+0x88` `0x516df0` →
  `vt+0x90` `0x519490`) emits `D3DPT_LINELIST` with integer endpoints `(x0, y0)` to `(x1, y1)`.
- Second pass group `0x08` (`0x427739-0x4277cb`, `0x43381f`, `0x47d95e`): `0x0f5` shake flags bit
  `0x1000` writes `(0x57eed8, 0x57eed4)` (x, y: the world picture, and group `0x08` unless layer flag
  `0x08` is set) and `0x2000` writes `(0x57eed0, 0x57eecc)` (group `0x10`); when neither bit is
  passed, both (`0x3000`) are set. See "Screen shake and the second row wave".
- `0x139` afterimages (`0x4702fb-0x470373`, `0x628770`): confirmed sprite ctor initialises counters
  `+0x4ec/+0x50c/+0x528` to 0 (`from=0, to=0, pos=1, total=1`); per-slot record persisted in save JSON.
- Queued sprite actions (`0x4792a0` / `0x479320` → `0x47a180`): per-sprite FIFO queue (`LayerView::queue`)
  wired for `queued != 0` on `0x064` / `0x065` / `0x130` / `0x13a` / `0x13b`. The same action
  without `queued` first applies every queued one at once at its end (`0x475c50`: each one's
  counters finished, `0x41de40`), in order, then starts (`Game::step_queue(view, true)`).
  The layer / stand record takes the new opacity, mode, pulse or swing at once, queued or not (fade layer, 2013 Majikoi A
  `main.bin 0x5a3120`: mode written at `0x5a31c3`, alpha at `0x5a31ed`, `queued` tested only at `0x5a322f`); the sprite keeps
  its old look until the action comes up (`Game::hold_waiting`), then stays at the new one. `System.bin #20` of Majikoi A (character
  select) needs it: each picture is faded to 0, then queued to 100 %, then queued to mode 1 at 70 % (dimmed).
- `0x102` screen trail (`0x4442d0` → `0x4351b0`, draw `0x47d728-0x47d945`): persistent feedback buffer
  (`Game::trail_frame_`) active when `trail_alpha < 256` (`a <= 0 ? 256 : 256 / (a + 1)`), blending
  new frame over shifted/zoomed prior frame with blit `0x80` (no-op for Majikoi's `(50, 0, 0)` call).
  Skipping at skip speed 8 ([0x57eee0] == 9) reads the alpha as 256: no trail (0x47c550).
- Choices (`0x46410f`, `0x43cff4`): clicking logs `"【選択肢】@n"` with `"＞"` on the picked slot
  and `"　"` on the rest to the backlog (`0x43b530`), and the VM resumes at once while `CSelectMenu`
  state 4 / 6 fades the items out.
- Backlog wheel (`0x4287ca` → `0x42edd0`): wheel-down only scrolls the backlog and never closes it;
  in play (`0x43a3b4`) wheel-down advances click-wait.
- Info line (`0x43b3f0` callers, `0x45eaa0`): only the 4 save-list mode prompts (`0x42ab49`,
  `0x42abbb`, `0x42ac14`, `0x42b180`) pass sticky `cl = 1`; its `CString` (type `0x40`) has its own
  6-frame fade in and out.
- Save panel (`CSaveInfo` vtable `0x554054`: `0x45d8f0` / `0x45dc10`, `0x45feca`) and save bar
  (`0x482450`, `0x42c7b0`): panel fades out via `Mode2Counter::back()` on leave; docked empty-slot
  help uses type `0x20` (size group 9); docked right-click opens load confirmation 1 (SE 1) or warns
  empty (SE 3); `CSaveBar` draw order `0x19a3b` (same as `CSlideshowBar`), above world/transitions.
- `0x57d288` field 4 (`6` vs `1`) is fade frames (`+0x1b0`), not outline; all `CString`s use the
  outline/shadow settings `[0x632998]` / `[0x63299c]` (`0x468ea5`).
- Extras (`0x4302d0`, `0x493200` / `0x493230`, `0x4839d0` vs `0x494730`, `0x489d55`): key tie-break
  picks the lower / righter item (`candidate > best`, `0x43055c` / `0x430814` / `0x430aba` /
  `0x430d67`); `CPlayList` markers fade out over 8 frames when unmarked / cleared (`0x493200`) and
  fade back in when returning from the viewer (`0x493230`); `CSlideshowBar` order `0x19a3b` sits
  above `CCrossFade` order 0; `[0x632ce8] + 0xe8` is the per-frame UI input-consumed flag (`0x4287b7`).
- Scaled sprite wave (`0x4741f2` → `0x510260`): cuts destination screen rows one pixel high after
  sprite and camera depth scaling, with a DDA back to source rows.


## Aozora and Parfait builtins against their exes (2026-12-09)

The builtins the scripts use most (Aozora 52 ids = 98 % of calls, Parfait 37) read from each exe's
dispatcher (`ref code/organized_aozora` 0x420853, `organized_parfait` 0x41b3e3; tools/re/exebody.py,
plcase.py, argcmp.py, fbody.py). Fixed:

- **Window open / close**: Aozora 0x0a2 / 0x0a3 and Parfait 0x04b / 0x04c wait for the window
  (states 0x200 / 0x400); it fades over 12 frames whose steps fall 12..1 out of 78, decelerating
  (Aozora 0x424850 / 0x4246d0 / 0x424770; Parfait's ctor 0x41ff86 the same).
- **Screen shake**: Aozora 0x091 = (time, amplitude, flags, wait), Parfait 0x040 / 0x041 / 0x042 =
  (amplitude, time, wait, dir) with flags 1 << dir | 0x18 / 8 / 0x10; time × 3 / 5 frames (0 = for
  ever), linear decay; flag 1 a random offset each frame (Parfait 0x412b90: every script call has
  dir 0), 2 sideways, else up-down on the cos table; 8 the world, 0x10 the window.
  `ScreenShake::aozora_model`, `Game::step_aozora_shake`.
- **Stand motions** (Aozora 0x09e / 0x09f / 0x0a0): CStand states 6 / 7 / 8 (0x42e810-0x42e830),
  per-frame tables: jump 16 frames y − [0,3,5,6,7,8,8,7,6,5,3,0,−2,−3,−2,−1] (0x482798), nod
  20 frames y + [0,2,4,5,6,7,8,8,8,8,8,8,8,8,8,6,4,3,2,1] (0x482740), sideways 20 frames
  x + [0,3,5,6,7,6,5,3,0,−2,−3,−4,−3,−2,0,1,2,1,0,−1] (0x4826e8); the script waits unless noWait.
  `StandShake::aozora_motion`.
- **SE channels**: Aozora 0x0bc and Parfait 0x061 / 0x062 make the channel's object only when it
  has none (0x41e790; [0xe9b6c8]): a sound still playing there is not replaced
  (`AudioRequest::if_idle`). Aozora 0x0ba and Parfait 0x060 with their wait argument wait for that
  sound alone, not every channel.
- Aozora 0x03d with wait 2 fades and then removes; 0x0cd WaitBgm adds with arg 1 0, sets otherwise.

Parfait's remaining builtins (2026-12-10, the ids outside the top 37, `organized_parfait` dispatcher):

- **Autosaves**: 0x00c (map select) and 0x00e (RunChoice) make their menu and then autosave
  (0x41e9d0: Save100 → Save109 shifted, 10 kept; the save list has 109 rows, 0x41e320). 0x019 (day
  effect) outside System.bin sets CMain +0xcc, and the first message after it (state 4) autosaves
  while playing (0x41a2b0). `SceneState::autosave_at_message`.
- **BGM objects**: BGM [0xe9b70c] (0x066 / 0x068 play, 0x06a fade-out, 0x06c volume, 0x06e stop,
  0x070) and BGM2 [0xe9b708] (0x067 / 0x069 / 0x06b / 0x06d / 0x06f / 0x071). A play of the
  track already set does nothing; playing marks the track heard ([0xe9a518], 0x407ed0).
  0x070 / 0x071 are not pause / resume: 0x4055d0 calls CWave +0x14 (0x430000), which stops the
  track and plays it again from the start (`AudioRequest::restart`); pause is +0x10 (0x42ffa0),
  used only by the panic screen. 0x06b never waits. 0x072 WaitBgm: a positive time adds to the
  last target (+0x48, reset by a play) and waits for the BGM to reach it (state 0x1000); 0 or
  less waits for the BGM object to be gone.
- 0x065 StopSe(-1) closes only the sounds that have no channel (+0x1c < 0).
- 0x008 / 0x009: the mouse cursor's +0x5c (fade out while [0x489cbc] is set, 0x420700), not a scene
  reset (`SceneState::cursor_autohide`, not drawn yet).
- Stands: 0x046 effect 1 / 2 slides the sprite 50 px left / right while it fades (0x425ab0);
  0x047 glides the sprite to the new slot over time × 3 / 5 frames (state 5, 0x425b40);
  0x048 / 0x049 / 0x04a are CStand states 6 / 7 / 8 with Aozora's tables (0x426780-0x4267a0).
- Choices (CSelectMenu_Init 0x424820): (cp932 bytes + 2) × 10 wide, at least 300, x = (800 - w) / 2,
  centred on y 260, or 160 while the message window exists; no backlog line. The backlog keeps 64
  lines (0x41b050).
- 0x01c effect types 0 / 1 / 2 only load their picture: their update and draw slots are 0x41ed30
  (`ret`), so nothing is drawn.
- Read and matching: the transitions 0x020-0x03e (the exe passes wait 1 and tests the script's
  last argument; zoom 100 at (400, 300) for 0x020-0x023 / 0x028-0x02d), 0x044 screen zoom, 0x04f
  (clears the text, name, face and icon, window stays), 0x016 / 0x01a / 0x056 / 0x057 / 0x05e date
  and event, 0x053 / 0x054 flags, 0x058 / 0x059 / 0x05a event done / status / CG seen, 0x05b,
  0x00a / 0x00b (menus), 0x005 movie, 0x000 title.

Aozora's remaining builtins (2026-12-10, outside the top 52; tools/re/aozcase.py prints the exe
case, its CMain handler and the player's case; tools/re/ghidra/DecompileAt.java decompiles what
Ghidra's export missed, e.g. 0x42a6b0 / 0x42abf0):

- **CScriptObjectSet** (0x04e-0x053, 0x05a-0x05d; were no-ops): an emitter of CScriptObject sprites
  of one .ani (Rain.ani, SeaLight05.ani; init 0x42a6b0, update 0x42abf0). 0x04e (id, ani, anim
  min, max, flags) makes it for an empty slot; 0x04f (id | -1) removes it and its sprites; 0x050
  (id, min, max) frames between sprites (the countdown starts at once); 0x051 the rectangle the
  sprites live in (<< 8, default -100..W+100); 0x052 the one they start in; 0x053 start angle
  range (degrees); 0x05a % scale ranges (y < 0: as x; all 0x100 = none); 0x05b (time, speed min,
  max, direction min, max, wait) and 0x05c (time, spin min, max, wait) move their ranges over
  time × 3 / 5 frames; 0x05d (time, mode, value, wait) fades every sprite and sets the next ones'
  blit / value (0x42b130). Each frame: the ranges step, sprites out of the rectangle go (a set
  with no speed drops a sprite once its fade ended), and when the countdown reaches 1 a sprite
  starts at a random place with random anim, speed ((v << 8) / 100, 1/256 px a frame), direction
  (× 65536 / 360), scale, angle, spin (1/65536 turn a frame) and the set's blit and value; a set
  with no speed fades each new sprite to 0 over 100 units. Sprites move x += cos × speed >> 16,
  y += sin × speed >> 16 on the cos / sin tables (0xa8ab00 / 0xacab00), turn by their spin and run
  their .ani (0x42a090). On 0x05d a moving set with no sprite first runs until one has crossed its
  rectangle. `SceneState::ParticleSet`, `Game::step_particles` / `draw_particles` (drawn as the
  set's layer; CScriptObject's own draw 0x4286c0 is not read: drawn like the 0x030 layers).
  Checked headless (tools/re/probe_particles.py): the grand ending's sea light keeps ~60 sprites.
- **.ani animation**: an Aozora .ani sprite runs its animation, looping (+0x3c, 0x42a090);
  the player showed the first frame only (`ImageLayer::ani_ticks`).
- 0x0bf StopSeNow(-1) closes only the sounds with no channel (0x41e9d0), as Parfait's 0x065;
  0x0bb, like 0x0bc, makes the channel's sound only when it has none (0x41e6a0).
- **Zooming crossfade** 0x074 / 0x07b (were reading the wrong arguments): CMain_004166e0 (time,
  turn 1, zoom 1, centre 1, turn 2, zoom 2, centre 2); 0x074 passes (time, 0, a1..a4, 0, a5..a8).
  CCrossFade's draw (0x409d50, p the counter): the old picture zoomed from 256 to set 2 about
  centre 2, copied while at least 256, else on black with flag 0x10 at 256 - p; the new one
  zoomed from set 1 to 256 about centre 1 over it at alpha p. Scripts mostly (50, 150, 150, 400,
  300, 100, 100, 400, 300, 1): the new scene arrives from 150 %. The turns are not drawn.
- **Screen trail** 0x094 (time, level, wait): the world picture drawn over the last frame with
  blit 0x80 at 0x100 / level (level < 1: none), linear over time × 3 / 5 frames (0x41df40, used at
  0x426281) — Majikoi 0x102's feedback with no zoom or speed.
- CBufferObject 0x055-0x059 (vtable 0x48223c; types 1 / 2 / 3 load an .ani, a 0xa33f54 row or a
  stand table row, 0x402b50) only keeps pictures loaded: its update and draw slots are 0x40a660
  (`ret`). Staffroll.bin preloads the credits with it; nothing to draw.
- Read and matching: 0x027 (autosave flag), 0x093 screen zoom, 0x044 / 0x09a / 0x090 waits, 0x0a0
  stand shake, 0x042 button record, 0x0b6 JumpLocal (CDSound_00439220 is the function lookup),
  0x0ab / 0x0b0 / 0x0b3 lists, 0x02b, 0x00b rand, 0x0a1, 0x0c8, 0x0b8, 0x064, 0x031 (r << 16 |
  g << 8 | b), 0x019.

The rest of the usage list (2026-12-10, every id the scripts call now read):

- **0x015 notice box** (7 calls, "…のシステムボイスが使用可能になりました"): a CMessageBox (0x41f500,
  vtable 0x480ea4), not the message window: MessageBox.png at System.dat +0x504 / +0x508 (200,
  260) drawn with blit 0x80 at 0xe0 × a 6-frame decelerating fade (steps 6..1 of 21, 0x4242c0),
  its text at y = (box height - text height - 10) / 2 down (0x424360); the script waits (state
  0x800000) and a click closes it the same way (0x424330). `SceneState::info_box`,
  `Game::draw_notice_box` (the text object's font and x are not read: the message font, centred).
- **0x040** (id, from ms, to ms, dx, dy): the sprite moves by (BGM position - from) × d /
  (to - from) while a BGM plays, not held to from..to (0x41bea0, draw 0x4286c0): the credits of
  Staffroll.bin and the grand ending scroll with the music (`ImageLayer::bgm_unclamped`, Majikoi
  0x068's move without the clamp).
- **Sprite motion** 0x035 (id, time, x, y, wait: a drift in 1/256 px a frame, 0x429820), 0x036
  (id, time, speed, direction°, wait: (speed << 8) / 100 along the direction, 0x4298c0), 0x03a
  (id, time, spin in 1/65536 turn a frame, wait, 0x429c70): each rate moves linearly to its value
  over time × 3 / 5 frames and is added every frame (0x42a090). `LayerView::drift_* / speed /
  direction / spin`, `moved_x / moved_y / turned`. Were no-ops.
- Read and matching: 0x0aa / 0x0ac / 0x0ae lists, 0x021 / 0x022 stop auto / skip, 0x03c, 0x00c,
  0x01e, 0x060, 0x043, 0x04a, 0x04c / 0x04d, 0x098, 0x000, 0x0c2 / 0x0c6 / 0x0c9 / 0x0cb /
  0x0cc, 0x023 / 0x024, 0x002-0x009 (0x004 opens CEventInfo), 0x0a6, 0x029, 0x020, 0x017 / 0x018.

The last open ids (2026-12-10):

- 0x03f (id, x div, y div, x mul, y mul): with an x divisor the sprite's x is base + x mul ×
  scroll x / x div and its y ignores the screen scroll; else with a y divisor the same down y
  (draw 0x4286c0; +0xf0 / +0x104 always equal the scroll +0xe0 / +0xf4, 0x410af0).
- 0x038 (id, time, x %, y %): the scale goes linearly from what it was to the new value over
  time × 3 / 5 frames and back, for ever (0x429ae0, update +0xec..+0x100).
- 0x041 (id, across, down): the sprite tiled over the screen (draw 0x4286c0 +0x1c0 / +0x1c4,
  Majikoi 0x06b's tiling).
- 0x04b (on): every sprite's and emitter's frame stops (+0x1dc / +0x1c4, 0x41c130); the player
  holds animation, drift / speed / spin, bounce and the emitters (its tweens go on).
- 0x065 (file, x, y): the overlay is part of the background picture (CVisual 0x432030), drawn
  under every sprite at (x, y) (was drawn over the stands).
- 0x075-0x07a turn: CFade's +0x78 in 1/65536 of a turn, × (256 - counter) >> 8 opening and
  × counter closing, about the centre, screen cleared to black (0x40f000); used once (0x076
  (20, 4000, …) in 凛奈09.bin).
- 0x092 matches: its rows are stretched over -dx - a … W - dx + a as Majikoi 0x0f6.

- 0x061 / 0x062 (`CHelpChip` / `CEventInfo` 0x481f9c, init 0x40acf0, `aozora_draw_event_chip`): draws the
  event panel (title, kind, character names, summaries) at `(x, y)` until 0x062 clears it (`SceneState::help_chip_event`).

Not done: 0x07b's turns (no script calls it).

Found, not changed: Aozora 0x02d / 0x02e are a backlog flag (unused); 0x030 / 0x02f (like マジこい！'s
0x044 / 0x045) rewrite the record but make a sprite only for an empty slot, so a script showing on a
filled slot keeps the old picture in the exe; Parfait 0x01c makes an effect only for an empty slot
(the player keeps effects until 0x01d, so their own lifetimes are not read); Parfait 0x006's
canSkip argument; 0x0c1 / 0x068 start no BGM while skipping.

## Aozora and Parfait screens against their exes (audit started 2026-12-11)

The builtins are done (above); the engine's own screens are not. The player draws Aozora's and
Parfait's save / load, extras and backlog with マジこい！'s screens (`SaveScreen`, `ExtrasScreen`,
`Game::draw_backlog`) plus `legacy` tweaks, and their config with `LegacyConfigScreen`; their exes
have screens of their own. Classes (Aozora RTTI; vtable slots 0 init, 2 update, 3 draw, 5 close;
tools/re/ghidra/DecompileAt.java decompiles the slots Ghidra's export missed):

| Screen | Aozora.exe | Player now | Gap |
|---|---|---|---|
| Save / load | CSaveBar 0x48186c (always made, [0xa87518], 0x4199ef); a CSaveMenu 0x48192c per slot (made at 0x417c98; init 0x428340, update 0x427b90, draw 0x427650, close 0x427ad0); CSaveInfo 0x481ffc on hover (init 0x426ff0) | `ClassicSaveScreen` (`ui/classic/save_screen.cpp`, 2026-12-11) | done; see below |
| Config | CConfigMenu 0x48198c (init 0x408e50, update 0x408cd0, draw 0x409290, open 0x409440) | `AozoraConfigScreen` (`games/aozora/aozora_config_screen.cpp`) | done; see below |
| Backlog | CBackLogManager 0x480de4 (init 0x402000, update 0x402260, close 0x401e60), CBackLog 0x480404 per line (init 0x401570, draw 0x401820) | `ClassicBacklogScreen` (`ui/classic/backlog_screen.cpp`) | done; see below |
| Extras | CExtraMode 0x4820bc (init 0x40b930, update 0x40d630, page 0x40cf10), CExtraModeBar 0x4817ac, thumbnails 0x48098c / 0x480a4c / 0x480aac | `ClassicExtrasScreen` (`ui/classic/extras_screen.cpp`) | done; see below |
| Bars | CControlBar 0x48168c, CSystemBar 0x4816ec, CAutoModeBar 0x48174c, CSoundBar 0x48180c, CTabBar 0x4818cc, CTitleBar 0x4809ec | `aozora_draw_bar` (`ui/classic/classic_kit.cpp`) + the screens' parts | done; see below |
| Message / name window | CMessageWindow 0x481e1c, CNameWindow 0x481e7c, CMessageLine 0x424490, CModeIcon 0x424c30, CString 0x430560 | shared `draw_message_items` (`game/game_draw_ui.cpp`) + Aozora dialect | done (`A1_text_message`, 2026-12-12) |

The save bar and save / load list (`ui/classic/save_screen.cpp`, written from Aozora.exe 2026-12-11):
- Button.dat in Aozora is 180-byte records (the exe keeps each after a 0x14-byte header, 200 apart
  at [0xa33f3c]): x, y, the .ani name (32 bytes), three animation ids (-1 = none), the help text.
  The save bar's buttons are rows 12 (up, (0, 0)), 23 (down, (0, 535)), 24 (pin, (0, 570),
  animations 2 / 3 pinned); the ten items rows 13-22 (x 0, y 35 + 50 i, SaveMenu.ani).
- CSaveBar (vtable 0x48186c; init 0x426bb0, update 0x426d20, draw 0x4099e0): SaveBar.png at (x, 0)
  at alpha (W - x) × 256 / bw (bw = System.dat +0x398 = 30); x moves 5 px a frame between W and
  W - bw, so the player's bar counter runs over 6 frames in Aozora. Shown while the pointer is in
  the right bw px, pinned, or a system screen is open.
- CSaveMenu (vtable 0x48192c; init 0x428340, update 0x427b90, draw 0x427650, close 0x427ad0,
  hover 0x427b40 / 0x427b60, contents 0x427ee0): state 0 follows the bar (docked; no contents);
  0x423000 (open, CMain +0x120 = load) puts each in state 1 for its index's frames, then state 2
  slides x = W - (W - bw) × p / 78 - bw with p by steps 12..1; state 4 (close) x = bar x - p × W /
  78, p back down by 12..1. Drawn: SaveMenu.ani animation [0xa86628 + page + i] (1 = protected),
  then again with blit 0x2000 in (v × R / 255, v × G / 255, v × B / 255), v = +0x78 - +0x70 (+0x78
  up 0x20 a frame to 0xc0 while hovered, then +0x70 bouncing 0..0xc0 by 4; down 0x20 a frame
  after), RGB = System.dat +0x56c..+0x574 (192, 128, 0); the contents in states 1-4; the number
  from SaveMenuNo.ani (animation 0 at (+15, +25), or (+10 / +19, +25); from slot 100 'A'
  (animation 2) at (+15, +19) and animation 1's digits at +33), each plain and glowing.
- The contents (0x427ee0, text drawn by 0x405090: with [0xa8692c] = 0 a shadow 2 px right and
  down at 3/4 alpha, then the text): an empty slot 「<<　ＮＯ　ＤＡＴＡ　>>」 (0xff6000, type 0x20 =
  group 9) at x (W - 2 bw - bytes × group 9 width / 2) / 2 + bw, y (50 - group 9 size) / 2; a
  saved one the comment (save +0x4bf0, type 0x80 = group 12, its character's colour) at x +0x54c
  (64) and the date (0xffff00, type 0x100 = group 13) at x +0x550 (560), each at (50 - size) / 2.
  +0x548 (a "%d/%d" progress) is -1 in Aozora.
- 0x423000 also makes CScrollBar (vtable 0x480464; init 0x42b5c0, update 0x42b250, draw 0x42b340,
  close 0x42b4f0) at (W - bw, 35)-(W, H - bw - 35), 109 rows, 10 shown, position [0xa868dc]:
  ScrollBar.ani 0 / 1 repeated / 2 for the track, 3 / 4 / 5 for the thumb (10 × 500 / 109 + 1
  high); it waits a frame, slides in 6 frames (x + bw - 5 c, alpha c / 5), then pulses animations
  6 / 7 (0 ↔ 0x80 by 4) at the up / down buttons while the list can move that way. And CTitleBar
  (vtable 0x4809ec; 0x431db0, 0x431e20, 0x431d00, 0x431d90): TitleBar.ani 0 (save) / 1 (load) at
  (0, c × 35 / 36 - 35), alpha c / 36, c by 8..1 to 36 and back.
- Input (CMain 0x412190, 0x412bb0 / 0x412ec0, 0x412fd0, 0x414080, 0x415a0e): the wheel and the up /
  down buttons move the list 2 rows; the third button moves it 10 on those buttons and toggles a
  slot's protection on an item; a left click saves (below row 99; confirmation 0) in play and the
  save list, loads in the load list (confirmation 1, or "%d番にはセーブされていません" /
  "AUTO %d番…" and SE 3 for an empty one); a right click on an item in play loads.
- CSaveInfo (vtable 0x481ffc; init 0x426ff0, draw 0x426f10, box 0x40fbe0 / 0x40fb00): centred on
  (604, y) — in play the item's middle, in the list 70 below the first five items' bottom or 70
  above the others' top — 340 × 140, kept 8 px inside the screen; a HelpChip.ani box stretched
  from 0x120 / 0x100 at alpha c / 21 (c by 6..1); the 133 × 100 thumbnail (NoData.bmp when empty)
  at (6, 35); texts of type 0x20: the event's title (event table +4, or 「－」) at (10, 6) in
  0xffff00, the comment at (152, 46) in its character's colour, the date at (164, 106) in 0xffff00
  (both 180 wide); empty: 「<<　ＮＯ　ＤＡＴＡ　>>」 at (162, 75) in the list, or at (162, 55) over
  「※左クリックでセーブ@n　右クリックでロード」 (0x482588; 0x482560 with a pad) at (166, 86) in 0x00ffff
  in play.
- CNewIcon (vtable 0x4825dc; init 0x425670, update 0x425730, draw 0x4256b0, close 0x425700): made by
  an item whose slot is the last saved ([0xa86918]; the player takes the newest save) while the item
  is at x 0 (NewIcon.ani 1 at x + 0x1c) or docked at W - bw (0 at x - 4); scale 0x200 - c × 256 /
  36 about its place and alpha c / 36, c by 8 … 1 to 36 in and back out; in between it moves 1 px
  every 6 frames, 3 down then 3 up.
- CSaveInfo's update (0x40fac0) and close (0x40acd0): c by 6 … 1 to 21; closing sets c 21 and takes
  6 … 1 back off.
- CScrollBar input (CMain 0x41313b, 0x42b500, drag 0x415603): a press on the bar above the thumb
  pages back, below it pages on (0x4122a0 / 0x4123c0: the save list 10, the config 400 back and its
  shown height on, the backlog 480 px, the extras their shown rows), on the thumb drags: pos = pos at
  the press + (y - y at the press) × total / 500.
- Not read: what the save / load confirmation does after saving.

Shared parts (`ui/classic/classic_kit.h`, `ui/classic/classic_kit.cpp`):
- Button.dat (180-byte records: x, y, .ani, three animation ids, help) is read raw; the exe's
  200-byte table adds a header of type, state masks, a variable and a value (the boot table
  0x407e60-0x408dc0, local_8388 + row × 200). CButton (vtable 0x4802d4, draw 0x403090, hit
  0x403340): its first animation while its variable holds its value (or it has none / no second
  animation), else the second; under the parent's alpha 256 the picture alone at that alpha;
  at 256 the picture then the hover picture (third id) at the glow, or the picture again with
  blit 0x2000 in the glow colour. Hover (0x402fb0): +0x20 a frame to 0xc0, then a pulse 0 ↔ 0xc0
  by 4 (sliders 0 ↔ 0x80); entering / leaving resets the pulse. Draw call 0x5c is a rectangle
  outline (CCGThumbnail draws a white one 1 px out and a black one 2 px out).
- CString font types map to System.dat size groups (0x4313e0's table): 1, 2, 0x10 → 2; 4 → 7;
  8 → 8; 0x20 → 9; 0x40 → 10; 0x80 → 12; 0x100 → 13; 0x200, 0x400 → 14; 0x800 → 11;
  0x1000 → 15. Text surfaces (0x405090) take [0xa8692c] (文字装飾; its start value is 1): 0 a
  shadow 2 px down-right, 1 an 8-way 1 px outline, both black at 3/4 alpha; 2 none.
- CTabBar (0x431c20): shown once the menu is in (the save list's items still, 0x4111f5; the
  config at state 2, 0x411656): animation 1 with rows 35-39 (first rows 0 / 24 / 49 / 74 / 99,
  0x496694) or 0 with rows 31-34 (scroll to that page's top, 0x408e30); x -bw → 0, 5 px a frame,
  at y H - bw - 35. CSystemBar (0x431a20): SystemBar.png at System.dat +0x534, y H → H - bw;
  rows 25 / 26 / 27 title / exit / close. Both show and hide with the menu. The save bar also
  stays out in every menu ([0x4a79c0] & 0x1fc0f0b8), its up / down buttons moving that menu.

The config (`AozoraConfigScreen`): ConfigMenu01-04.png (03_ while global flag 6 is 0) one under
the other (590 / 770 / 450 / 430), x -48 → 0 by 6 a frame (alpha x × 256 / 48 + 256), clipped
to y 35 - 535, scrolled ([0xa868e0]) 80 px by the wheel and the bar's arrows; the controls are
rows 52-218 placed on their page (0x408e50 adds the pages above: 93-114 and 147-198 to page 2,
115-122 and 199-218 to page 3, 123-146 to page 4). Rows 52-146 bind to the variables of the
boot table (`kBindings`); the player maps them onto its settings (`ao_var` / `set_ao_var`) and
keeps the others (window-inactive behaviour, quick save bar, the confirmations, bold, system
voice volume, voice-continue, the voice checks 199-210, the system voice 211-218) as the exe's
start values in Settings::options. Sliders (CSlider 0x480334, draw 0x42dd30): the knob at x +
width × value / range, hit 6 px beside and 12 px above / below the track. CConfigString
(0x409780): the font, the A / B / C keys, the characters' names (in their colours) centred on
ConfigString.dat's points in type 0x800; the pad's buttons as "BUTTON%d" ([0xa867dc], starting 0 /
1 / 2). Sliders take ((width / range) / 2 + x - the track's x) × range / width (0x42e040). Rows
123-128 (0x413b3x) put up a CMessageBox 「Ａボタンに割り当てるキーを押してください@n（右クリック、ＥＳ
Ｃキーでキャンセル）」 (and its B / C / ボタン forms) and wait (CMain +0x134, 0x4156b0): a right click or
Escape cancels (SE 2); a key goes to that row, the row that had it taking its old one, SE 1 (the
keyboard defaults are Z / X / C, 0x408698). The pad rows wait for a pad button, which the player has
no input for. A system voice (rows 211-218) whose SystemVoice.dat flag (+4) is still 0 says
「クリアしないと使用できません」 with SE 3 (0x413ed3).

The backlog (`ClassicBacklogScreen`, `ui/classic/backlog_screen.cpp`): lines newest at the bottom, each max(text + 0x16, face +
0x18) high, BackLog.ani 0 / 1 tiled from the screen's top / 2, two white outlines under the
pointer (counter 0x10 a frame to 0x80, System.dat +0x50c-+0x518 insets), the face (Stand.dat's,
+0x524 / +0x528) in a black outline, the voice icon (animation 3) at +0x51c / +0x520, the text
(type 0x10, +0x52c, +0x4bc wide) centred in its character's colour or 0xffff00; fades 0x20 a
frame; CScrollBar over the lines (600 shown, 80 px steps); a click plays the line's voice (SE 3
without one). HistoryEntry now keeps the speaker and face for it.

The extras (`ClassicExtrasScreen`, `ui/classic/extras_screen.cpp`, 0x40cf10): modes CG / 回想 (20 CCGThumbnails at 12 + 152 (i %
5), 64 + 116 (i / 5), 4 rows shown) and music / event (24 items at 20 + 380 (i % 2), 60 + 40 (i
/ 2), 12 shown); TitleBar.ani 3-6; CExtraModeBar (ExtraModeBar.png at +0x53c, y -bw → 0, rows
45-48 CG / music / 回想 / event) and CSoundBar (SoundBar.png at +0x540, y H → H - bw, rows 40-44
previous / play / next / stop / back). Thumbnails fade 0x20 a frame and cycle their seen
pictures every 64 frames; unseen entries say 「一度も見たことがないＣＧです」 / 「…曲です」 /
「…シーンです」 with SE 3. A CG opens its pictures one at a time (a click on, a right click back;
the pointer within 20 px of an edge pans up to 8 px a frame). A seen event under the pointer shows
CEventInfo (init 0x40acf0, made by 0x41a580 from 0x40cd60): 340 wide about the plate's middle, 20
below it (items above y 0x118) or 20 above, kept 10 px inside; 60 high plus each summary's height + 5;
the title at (0, 7) in 0xffff00, white lines at 30 and 58, the kind ([0x4965e8]: 通常 / 重要 / 強制 /
条件付き強制 / キャラルート イベント, エピローグ, 特別イベント) with 「（name，name）」 at (0, 34) in its
colour ([0x480928]), the summaries at 61 (0x00ffff) and below (white), all type 0x400; fading like
CSaveInfo. Keyboard/pad navigation (`ClassicExtrasScreen::key`): arrows move selection / flip pages,
Enter opens/plays, Escape closes.

The bars in play: CControlBar (ControlBar.png at +0x530, rows 1-11, row 1 the pin), CSystemBar
and CAutoModeBar (AutoModeBar.png at +0x538, rows 28 pin / 29 auto off / 30 the speed slider,
0-32 over 175 px) all at y H - bw × c, c over 6 frames (5 px a frame); the control bar shows for
the pointer in the strip x ≥ its x, y ≥ H - bw (0x409b50); the auto bar only in auto mode.

Aozora text, message window & input (`A1_text_message`, 2026-12-12, `Aozora.exe` `0x430560`/`0x4301c0`/`0x403580`/`0x4108d0`):
- `@` codes (`MessageText::Dialect::Aozora`): `@tNNNN` voice-synced hold (`NNNN * 10` ms, or click wait if unvoiced),
  `@p` click-wait, `@h<SUFFIX>` deferred per segment in `Game::apply_face_changes` (12-frame / 200 ms crossfade `0x42f5d0`),
  `@oNNN` voice volume %, `@s00HH` 1-based from System.dat `+0x578` groups 0..5 (`18×24..32×48`),
  `@iNN` per-glyph character colour (including across `@k` + `0x0a5` `append_message`), `@fNN` `(units)*3/5 + (tens)*10` + default 6-frame glyph fade (`0x4313e0`),
  `@g<char>` gaiji glyph, `@r` ruby using System.dat group 6 (`10×10`, gap `0`, atomic wrap, `y - ruby_h - 1`), unknown `@x` dropped.
- Layout & decoration: kinsoku (with `…`, `0x42f9e0`) + hanging indent (`「`/`『`, `0x4301c0`) unconditionally on,
  `@n` ignored immediately after auto-wrap, windowless text centred (`0x42fd90`), `[0xa8692c]` 8-way 1 px outline / `(+2,+2)` shadow at 75% alpha on messages, names, and ruby (`0x403580`),
  `[0xa86884]` `+0x40/-0x40` gradient on `ao_text` UI text, `CMessageLine` two-line underline (`+0x554`/`+0x560`),
  `MessageIcon.ani` anim 3 read mark & anim 2 `@p`/unvoiced-`@t` pulse, `CFace` 1 px black border (`0x40eca0`),
  `CNameWindow` group 7 font hidden whenever `window_plain != 0`.
- Auto-wait & input: auto-wait counts from last glyph (`0x41a070`), typing waits for stand fades/slides (`0x403f90`),
  right-click hides window (or exits auto mode, `0x410f90:736`), middle-click/C/Ctrl/Shift skip hold-only (`0x4108d0`),
  no F2 toggle-skip or 61-frame left-click hold, `[0xa8687c]` wired to stop-voice-on-click (`options[160]`).

Parfait's screens (`ui/classic/`, `games/parfait/parfait_config_screen.cpp`, `games/parfait/parfait_event_sheet.cpp`, read from `Parfait.exe` 2026-12-12):
- Save bar, save/load list (`CSaveBar` 0x403770/0x403af0, `CSaveMenu` 0x41e320/0x422540/0x422870, `CSaveInfo` 0x4219b2-0x421f8b):
  109 rows (99 slots + 10 autosaves), `SaveBar.bmp` + `LockButton.ani` frame 1 at y 0x238, `SaveBarButton.ani` frames 0-2,
  `SaveMenu.bmp` + additive hover glow (0x4222f0: +0x10/frame to 0x80), `SaveMenuNo.ani` added at 0xe0, contents at (0x52 - 5*len, 10) date,
  (0x7c, 10) comment in character colour (`0x460450` / `0x407d20`), (0x250, 0xf) timestamp in 0xffff00; `TitleBar.ani` 0 frames 0/1/2,
  `TabBar.ani` 0 frames 1/0/2, `SystemBar.bmp` at x 0x208, `ScrollBar.ani` 0/1/2, `NewIcon.ani` 0.
- Config (`ParfaitConfigScreen`, `CConfigMenu` 0x408850/0x408c20/0x408c80/0x408fc0, controls 0x408e00, table 0x46bd50):
  `ConfigMenu.bmp` + `-msk.fil` (770 × 2460) clipped to y 35..535, rows 0xab..0x136 (`ConfigMenuButton.ani` dimmed at blit 0x10 when off,
  `CheckButton.ani` / `RadioButton.ani` / `Slider.ani`), `CSlider::drag` `0x425330 -> 0x425380` (`((w / range) / 2 + x - track_x) * range / w`),
  16 value strings at `0x460570` (`0x409030`, 4-diagonal outline `0x4086b0` controlled by `[0xe9aef0]`), tab jumps `0x478190` (0 / 720 / 1440 / 1920).
- Backlog (`ClassicBacklogScreen` Parfait path, `CBackLogManager` 0x460998: 0x404c60/0x404e90/0x405050, `CBackLog` 0x4603e0: 0x404250/0x404490/0x404520):
  64 entries (`0x41b050`), 770 wide, `max(text_h + 0x16, face ? 0x7c : 0)` high, `BackLog.ani` frames 0..6, face at x 0x40, voice anim 1 at x 0x20,
  text type 8 (20×30, gap 8) at x 0xb4 width 0x280, scroll bar `total + 600` with 600 shown, keyboard Up/Down (wrap + recentre `0x405110`), Left/Right (±4), Enter/click plays voice + SE 1 or SE 3.
- Extras (`ClassicExtrasScreen` Parfait path, `CExtraMode` 0x40e1b0/0x40f540/0x40f640, `CCGThumbnail` 0x40fed0/0x40ffd0, `CBGMThumbnail` 0x4103c0/0x410530, `CSoundBar` 0x403c20):
  3 modes (CG 0x800000, Music 0x1000000, Replay 0x2000000) over `VISUAL_EXTRAMODE.bmp` (Visual row 0x16b);
  `ExtraModeButton.ani` frames 0-2 at x 426 / 538 / 650 (table `0x472650`), y sliding -22 ↔ +2 by 4 px/frame (`0x40e3d5`);
  `TitleBar.ani` 0 frames 3/4/5; `SoundBar.bmp` + `-msk.fil` at x 0x208 with 5 buttons (`0x472330`, `ControlBarButton.ani` frames 1,1,1,1,2);
  CG/Replay 5×4 grid at `(12 + 152*(i%5), 64 + 116*(i/5))` with 1px white + 2px black outlines, 50% unseen `ExtraModeCGThumbnail.bmp`, cyan `0x00ffff` additive hover;
  Music 2×12 grid at `(20 + 380*(i%2), 60 + 40*(i/2))` with `ExtraModeBGMThumbnail.bmp` + `-msk.fil` (white tint blit 0x20 on hover) and `ExtraModeBGMName.ani` frame `entry` shadow 0x200 + add 0x100.
- In-play bars & confirmations (`ui/classic/classic_kit.cpp`, `game/game_bars.cpp`, `ui/confirm_window.cpp`):
  `CControlBar` (0x4033c0/0x4035b5: x 0xd8, strip 570..600, 5 px/frame = 6 frames, `ControlBar.bmp` + `-msk.fil`, `LockButton.ani` 0 at (0,0), 10 buttons `0x46bdf0`),
  `CAutoModeBar` (0x402e90/0x403150: x 0x1c8, auto mode only, `AutoModeBar.bmp` + `-msk.fil`, `LockButton.ani` 0, pin/off + speed slider 0x1c at rel (114, 15) width 156 `Slider.ani`),
  `CheckWindow` (0x406b60..0x40730d: `CheckWindow1..4.bmp` for save/load/title/quit linked to `[0xe9a6d4..e8]`, centered at (400,300) anchor (w/2-5, h/2-5),
  6-frame decelerating fade 1.25→1.0 / 1.0→0.875, `CheckButton.ani` at (+0x36,+0x5e), `YesNoButton.ani` 0/1/2 at (0x12d,0x12a)/(0x195,0x12a)/(0x11f,0x147) with additive `0x100` glow).
- Text & message window (`engine/scene.cpp`, `formats/text_layout.cpp`, `engine/profile.cpp`, `game/game_text.cpp`, `game/game_draw_ui.cpp`, `P1` #1–#14):
  `MessageText::Dialect::Parfait` (`0x427080`): `@tNNNN` voice-synced hold (`NNNN*10` ms), `@p` click-wait, `@h<SUFFIX>` deferred per segment (`face_changes`, 20-frame / 333 ms crossfade `0x425bf0`),
  `@fNN` `(units)*3/5 + (tens)*10` + default 6-frame per-glyph fade (`0x4267e0:112`), `@s00HH` presets from `0x461db0` (16×24..32×48), `@iNN` glyph colour group `[0xe9a6f8 + NN*4]`,
  `@n` ignored at row start (`0x427080:628`), `@g<char>` emits gaiji char, `@oNNN` voice volume %, unknown `@x` dropped;
  20×30 font with 8 px row gap (`0x4267e0` kinds 1/2/4/8), post-glyph kinsoku wrap without stretch (`0x427910`, no-head `0x479204`), centring `((limit - last) + 0x10 + first)/2 - w` (`0x428130`, on for windowless text),
  and 75% 4-diagonal `(±1,±1)` / `(+2,+2)` shadow controlled by `[0xe9aef0]` (`0x4061a0`).
- Auto-wait, input & small Parfait items (`game/game_text.cpp`, `game/game_input.cpp`, `engine/engine.cpp`, `vm/script_vm.cpp`, `P1` #15–#17, `P2` #11, `P3` #4/#10/#11):
  auto-wait starts when the last glyph appears (`0x41a2b0`), typing waits for stand fades/slides (`0x406010`), right-click hides window (`0x411c90`),
  middle-click/C/Ctrl skip hold-only (`0x412b30`), wheel-down no-op in story (`0x414190`), keys limited to arrows + A/B/C + F1 panic (`0x409470`),
  stand y + 8 (`0x425db0`), plain `(time * 3) / 5` frames without effect-speed scaling, forward-only `jump_local` with `label | 0xffff` (`0x40b5b0`),
  and `0x008`/`0x009` (`0x4207e0`/`0x4207f0`: ShowCursor/HideCursor `+0x5c = 1/0`, with 300-frame idle auto-hide `0x412990`).
- Ending effects `0x01c`/`0x01d` & save persistence (`games/parfait/game_parfait.cpp`, `engine/engine.cpp`, `P3` #5/#7, `P2` #10):
  runtime `ParfaitEffectView` state machine stepped at 60 fps (`+4`/`-4` fade, `0x01d` transitions to closing state 2);
  type 6 (`0x40ccb0`/`0x40cd90`/`0x40cdc0`: `Staff.ani` credit roll accumulating `DAT_00e99508`, scrolling with BGM `/ 0x1de20`, shadow `(+3,+3)` blit `0x200` + frame `0x100`),
  type 3 (`Cast.ani` 24-frame slide/fade + shadow `0x40c8f0`), type 5 (`Staff.ani` 4-corner shadow + `±16` px rise `0x40cb60`),
  types 8/9 (`StaffTitle.ani`/`StaffGiga.ani` fade + shadow), type 10 (`Ending10.ani` `0x40c190`/`0x40c210`/`0x40c290` blit `0x10`),
  type 11 (`TitleSnow.ani` 100 flakes `0x40c2c0`/`0x460720`), type 12 (`YuiPiano.bmp` vertical scroll `0x40c4c0`/`0x40c520`/`0x40c580`);
  `DayWindowVisible` and `ParfaitEffects` persisted in saves (`0x41dbd0`).
- Background modes 9/10/11 & audio levels (`games/parfait/script_vm_parfait.cpp`, `formats/image_ops.cpp`, `game/game_vm.cpp`, `P3` #8/#9, `P2` #9):
  Parfait `0x01e` modes 9 = negative (`0x434e60`), 10 = 5-pass 3×3 blur (`0x437560`), 11 = dusk vignette (`0x42a720`: grey × `0xc8c0c0` on y 100..499, 64-row fade on 36..99 & 500..563, black outside);
  Parfait audio has no master factor (`master = 1.0`), BGM/SE/Voice/System default `0x40` = 1.0, SE halved (`sar 1` in `0x423910`), SystemSE without 3/4 factor (`0x419c40`).

## Cross-Generation Decompile Audit (2026-12-05: Parfait 2005 / Aozora 2006 / Majikoi 2009)

Full decompiled codebases for all three generations are organized in `ref code/organized_parfait/`
(1,676 functions), `ref code/organized_aozora/` (1,981 functions), and `ref code/organized/`
(5,941 functions), with a consolidated cross-generation engineering reference in
[nexas-generations.md](nexas-generations.md). Key verified additions:
- **Audio codecs & channels**: MS ADPCM (`0x0002`, `CWaveDecodeADPCM 0x4fea30`) and IMA/DVI ADPCM
  (`0x0011`) WAV decoding, `AudioMixer::set_paused` (`PauseBgm`/`ResumeBgm`), `AudioKind::SeVolume`,
  and dual BGM (`bgm2`) for Aozora (`0x0c2/0x0c4/0x0c6/0x0c8/0x0ca`) & Parfait (`0x067/0x069/0x06b/0x06d/0x06f`).
- **Inline `@` text codes**: full 18-tag support including `@r<base>@<reading>@` ruby/furigana rendering,
  `@c`/`@l` alignment, `@d`, `@oNNN`, `@fNN`, `@mNN`, `@iNN`, `@gNN`, `@s00NN` presets, and `@h<SUFFIX>`
  mid-dialogue stand/face expression swap on Aozora (`0x430560`) & Parfait (`0x427080`).
- **Alpha & color-key fidelity**: edge-only premultiplied AA `.fil` detection (`!has_255 && non_zero * 4 < pixels`)
  for ParfaitRO stands, and `#000000` color-key (`Keyed = true`) for 24-bit `.ani` BMP sprites without
  separate `-msk.fil`/`-msk.bmp` (e.g. Parfait `Mouse.ani` → `Mouse.bmp`).
- **Cross-generation UI & builtins**: `CBGMName` toast, `CDayWindow` (`0x01a..0x01c` Majikoi/Aozora,
  `0x016..0x018` Parfait), `CInfoMessage` (`0x01f` Aozora), `PanicMode` (`PanicMode.bmp` → `Fake.bmp`
  fallback), animated `CMouseCursor` (`Interface.spm` + `Mouse.ani`), Parfait overlay order
  (`Update > Classic > Reorder > Reorder2`), and all remaining Aozora/Parfait transitions
  (`CScrollFade`, `CScrollCrossFade`, `CFilterFade`, `CFilterCrossFade`, `CWaveFade`, `CFade`, `CCrossFade`, `StandCharRange 0x028`).

## Full Function-by-Function Parity Audit (2026-12-13: Aozora `A1`–`A8` & Parfait `P1`–`P10`)

All 33 task batches derived from the full 14-report exe audit (`Aozora.exe` `A1`–`A8` and `Parfait.exe` `P1`–`P10`) are implemented:
- **Aozora (2006)**: VM opcodes & builtins (`0x024` SkipJump, `0x042` `CSelectButtonManager`, `0x061` `CEventInfo`, `0x063` spot/cinema bits, `0x082`/`0x083` stand slide/swap), BGM `loop_start` & one-shot tracks + voice ducking, `CCheckWindow` (`01..06` exact layout/glow/keyboard/SystemVoice 12), `CHelpChip` 9-slice +5 px exterior shadow & 6-frame zoom/fade, `CDayWindow` (`System.dat +0x4ec..+0x500`), `CInfoMessage` (`n=6, total=21, h=28, y=576`), `CSelectMenu` (`0x42ce40`), `AozoraEventChartScreen` (`0x40b750`, `EventSheet01/02.png` + `EventSheet.dat` + `CEventInfo`), `CExit` (`0x40b890`, `Exit.png` 64-frame decel + exit voice), instant menu `0x894` across all 9 bars, pixel-alpha hit-test (`piece_opaque`), and persisted bar pin flags (`0x10838/3c/40`).
- **Parfait (2005)**: Archive priority (`Update > Classic > Reorder > Reorder2`), all transitions `0x020..0x03e` (`CScrollFade`, `CScrollCrossFade`, `CFilterFade`, `CFilterCrossFade` `TransitionRuleCross`, `CWaveFade`, mosaic & white modes, `0x02c` 0..200 darken/whiten), BGM banks (`+39` Classic), `loop_start`, one-shot tracks, track volume factors & SystemVoice volume (`0xaed0`), `CTitle` (local-time day/night BG, linear pan, day-25 100-flake snow, `TitleSubMenu` `y = 388 + i*34`, 32-frame rise & additive `0x100` hover, scenario fade-out), `CSelectMap` (diamond layout, Tuesday `SelectMapB`, `EventInfo.dat` condition evaluator & heroine route mapping), `CEventSheet` + `CEventSheetInfo` (`0x40d8c0`/`0x40ce60`, 120 nodes + 4-quarter `TabBar` frame 2), `CDayEffect` (`0x409360..0x409ee0`, 5-state machine + 200×150 water ripple heightfield + 20-piece `DayEffectFrame.ani`), `0x01c` ending effects (`Cast.ani` staggered stretch, `StaffTitle`/`StaffGiga` 32f decel, `Staff.ani` shared `CMain+0x48` sync, `Ending01..06.bmp` scroll, green ribbon `0x004000` + 64 gradient cols, `TitleSnow.ani` spawner/scale), `CExit` (`0x40e030`, `Exit.bmp` 64-frame decel + shadow + exit voice), full Config help tooltips (`0x46bd50`), `CSelectMenu` style, and route names in `CSaveMenu`/`CSaveInfo`.

## Majikoi S (2012, `Generation::MajikoiS`)

Phase B analysis from the memory dump (`E:\NeXAS\MajikoiS\まじこいＳ.DMP`, base `0x400000`, `System.dat` struct at `0x0083a680..0x0083bd08`).
Labels: `EXE <addr>` (verified from decompiled code in the dump) and `DATA` (from game `.dat`/`.spm`/`.bin`/`.pac` files).

### System.dat column map (`Config.pac/System.dat`: 1 row × 740 columns, loaded into `0x0083a680..0x0083bd08` at `EXE 0x514e80`)

| S columns | Dump contents | Majikoi 1 equivalent | Label |
|---|---|---|---|
| 0–6 | `まじこいＳ.exe`, `MAJIKOI_S`, `真剣で私に恋しなさい！Ｓ`, `1.00`, disc id, disc prompt, company path | 0–6 | `EXE 0x514f76`, `0x51d660` (`0x51c76f` disc, `0x51d6d3` save path) |
| 7–14 | empty strings `""` | — | `EXE 0x4478f8` (col 7 URL/patch) |
| 15–16 | auto-update prompt and update-failed message | — | `EXE 0x51ba80`, `0x449d90` |
| 17–18 | `PanicMode.bmp`, `無題 - メモ帳` | 7–8 | `EXE 0x5517bd`, `0x5518c4` |
| 19–21 | `0`, `"00000000000000000000"`, `1` | — | `EXE 0x513bc7`, `0x52b6e6`, `0x51d72e` |
| 22–23 | `800`, `600` (base screen size) | 11–12 | `EXE 0x42f52f`, `0x51d7e0` (167 / 174 xrefs) |
| 24–41 | `1024,1024` (surface cap), `320×240 .. 1600×1200`, `-1,-1,-1,-1` (window size list) | — | `EXE 0x4f1fa1` (24–25), `0x514549` / `0x51d7ee` (26–41) |
| 43–44 | `150`, `600` (stand base X / Y offset) | — | `EXE 0x54d1e2`, `0x54d1fe` |
| 45–56 | Camera defaults (`99999` = keep): pan X/Y (`0,0`), scale X/Y % (`100,100`), center X/Y (`400,300`), zoom % (`100`), eye X/Y (`400,150`), rot X/Y/Z deg (`0,0,0`) | 46–56 | `EXE 0x50bdb0`, `0x55b3f0` (S has no `CDayWindow`) |
| 57–68 | 6 `(script, func)` pairs: `57/58` boot (`#0`), `59/60` title/reset (`#1`), `61/62` alt boot (`#2`), `63/64` preload A (`#3`), `65/66` preload B (`#4`), `67/68` return-to-title (`#11`) | 65–70 | `EXE 0x51db07`, `0x51662e`, `0x51db1a`, `0x516ab5`, `0x516ae8`, `0x55d48a` |
| 69–72 | `ReplayMode.bin` #0, `EventMode.bin` #0 | 71–72 | `EXE 0x570781`, `0x5707be`, `0x58eb74`, `0x58ec75` |
| 73–136 | 32 archive pairs `(name, type)` (stride `0x20`): `Update8..Update` (0), `Config..Script` (1), `Voice..Se` (2), `Movie, Effect` (3), + 12 empty | 73–80 | `EXE 0x514f94`, `0x51c8be` |
| 137–198 | Config default ints copied to `0x82a0d0..0x82a1c4`: incl. `158–162` (`0,0,0,16,16`) backdrop RGB/alpha/interlace, `165` (`24`) window speed, `179–181` (`1,0,0`) choice auto-save flags (`0x01e`) | 14–26 | `EXE 0x57ccc0` (`0x57ccfe..0x57cf83`), `0x5291b3` (backdrop reset) |
| 199 | `"ＭＳ ゴシック"` (default font face) | 13 | `EXE 0x57ccc0`, `0x56dcc7` |
| 200–220 | Config default ints copied to `0x82a1e8..0x82a238`: incl. `207` (`1`) hide-name flag, `208` (`0`) force default color, `209–215` (`32,24,32,32,32,32,32`) Master/BGM/SE/Voice/Movie/SysSE/SysVoice volumes | — | `EXE 0x57ccc0` (`0x57cf8f..0x57d071`), `0x54f570` |
| 221–241 | Key labels `Ｚ,Ｘ,Ｃ,Ｖ`, pad buttons `0..3`, `Ｆ１..Ｆ７`, and 6 input-function defaults `1,4,1,4,4,2` | — | `EXE 0x57d07d..0x57d1c5` |
| 242–265 | 24 `.dat` table filenames (`Visual.dat` … `WatchFlg.dat`, adding `ButtonEx.dat`, `SystemVoiceFileName.dat`, `Key.dat`) | 81–102 | `EXE 0x515108..0x5155e0`, `0x5840f9`, `0x53c64e` |
| 266–276 | 11 `.spm` sprite filenames (`Interface.spm` … `CharaModeBG.spm`) | 103–113 | `EXE 0x51c550`, `0x565f5d`, `0x5873ad`, `0x53ca2f..0x53cd01` |
| 277–285 | `277` face prefix `""`, `278` kinsoku (`1`), `279` hang-indent (`1`), `280` max mascots (`3`), `281–284` msg window anims (`0,-1,2,-1`), `285` plain/full anim (`4`) | 32–33, 114–116 | `EXE 0x50ac54`, `0x4ffd98`, `0x5006e4`, `0x51dbdb`, `0x53ef80`, `0x502e50` |
| 286–291 | Message window `(0, 425)`, text box `(+170, +40)` width `600`, row inset `0` | 117–122 | `EXE 0x53f453`, `0x559087`, `0x56a0c2`, `0x502b3d` |
| 292–296 | Click-wait / read / enter-mark anims `10, 11, 12`, position `(+760, +140)` relative to window | 123–127 | `EXE 0x586970` (`0x5869a3..0x586d0a`) |
| 297–299 | Read mark anim `13`, position `(+750, -10)` relative to window | 128–130 | `EXE 0x586b61`, `0x586a0a..0x586a0f` |
| 300–305 | `300` face frame anim (`-1`), `301–302` face offset `(+0, -30)` from msg window; `303–305` mascot X-min (`+50`), X-max (`-58`), Y (`+0`) | 133–134 | `EXE 0x50ab40` (face), `0x512320` / `0x53f64f` (mascot) |
| 306–323 | `306` separate name window (`1`), `307–308` prefix/suffix (`""`), `309–312` anims (`-1`), `313` centered flag (`1`), `314–317` window pos `(120,425)`, `318–319` center flags (`1,1`), `320–323` text offset `(+108, +24)` | 138–149 | `EXE 0x541f80`, `0x542120`, `0x5592fc..0x55942b` |
| 324–331 | Voice gauge anims `14, 15` at `(19, 576)`, auto-wait gauge anims `16, 17` at `(200, 576)` | — | `EXE 0x568fc0` |
| 332–343 | Confirmation window 10 anims `18..27`, pos `(185, 245)` | 154–164 | `EXE 0x527294`, `0x544530` |
| 344–346 | Notice / MessageBox anim `28`, pos `(200, 260)` | — | `EXE 0x503090` |
| 347–348 | Backlog name brackets `"【"`, `"】"` | 36–37 | `EXE 0x50cf90` |
| 349–361 | `CBackLogVoice`: box anims `29..34`, speaker anim `41`, panel anim `9`, box X `0`, voice icon offset `(14, -1)` (`-1` = center), face offset `(-1, -1)` | 174–176 | `EXE 0x504cd0`, `0x505550`, `0x5044f0` |
| 362–370 | `CBackLog`: box anims `35..40`, box X `135`, text X inset `+10` (text at `145`), vertical pad `12` × 2 | 168–173, 179 | `EXE 0x506070`, `0x5056a3` |
| 371–376 | `CScrollBar`: width `30`, min thumb `64`, anims `42..45` | 42–43, 180–183 | `EXE 0x4ef150`, `0x4ef480` |
| 377–395 | Bars: control `46`/`195`, save `47`, system `48`/`505`, auto `49`/`430`, skip `50`/`430`, quick-config anim `275`, extra `55`/`368`, sound `53`/`480`, slideshow `54`/`380`, tab bar `51,52` height `535` | 187–194 | `EXE 0x566a30..0x568ca0` |
| 396–442 | Save list (`423` = 10/page, `424–426` small thumb X `40` `48×36`, `427–432` num/caption X `100` max `40` B/date X `560`) & preview (`433–441` anims `81,83`, width `400`, thumb `144×108`, 3 lines, comment Y `86`) | 203–236 | `EXE 0x540310`, `0x540a40`, `0x5413f0`, `0x509670`, `0x509ee0` |
| 443–447 | Config sample message lines (`"これはサンプルメッセージです。"`, `"オートモード時の間隔で表示しています。速度調整にご利用下さい。"`) | 27–28 | `EXE 0x50b5a8` |
| 448–536 | Choice metrics (`466` min width `300`, `467` row step `50`), Extra grids (`494–499` CG 5×4 `(12,64)` step `152×116`; `500–505` Music 2×13 `(20,45)` step `380×40`; `506–511` Replay 5×4; `512–517` Event 2×13; `518–525` badge offsets) | 237–318 | `EXE 0x507ee0`, `0x53a9e0`, `0x4ed300` |
| 537–578 | Extra / CharaMode 7×3 `(x, y)` widget positions | 319–360 | `EXE 0x53b043`, `0x53c26a` |
| 579–641 | 19 RGB interface colours (`579–637`) + 4 text fade alpha levels (`638–641`: `64, 128, 192, 255`) | 364–419 | `EXE 0x5156b6`, `0x4ecef3`, `0x501035` |
| 642–729 | 22 font groups (stride 4: `w, h, spacing, gap`): 0–5 text sizes (`650–653` = group 2 default `22×30` gap `4`), 6 ruby (`10×10`), 7 name (`22×30`), 8 choice (`22×30`), 10 help (`14×21`), 11 config (`14×17`), 12–15 save slot, 16–19 save preview | 420–497 | `EXE 0x5029cd`, `0x56dcd4`, `0x5018fb`, `0x5593a7`, `0x50801b`, `0x50a8c7`, `0x50b2f1`, `0x540382`, `0x509ee0` |
| 730–739 | Feature flags (`730–737`) + `738` = `76` (config voice-mute character count) + `739` = `102` (default/narrator character colour index) | — | `EXE 0x5010ed`, `0x543bef`, `0x5840b1`, `0x5064e2`, `0x513ccd` |

### Archive override order (`DATA`)

`System.dat` cols 73–88 list patch archives `Update8` … `Update` in descending priority, followed by base archives cols 89–112 (`Config`, `System`, `Script`, `Voice`, `Stand`, `Face`, `Thumbnail`, `Bgm`, `Visual`, `Se`, `Movie`, `Effect`). Entry-by-entry hash comparison on `E:\NeXAS\MajikoiS`:
- `Update3.pac` vs `Script.pac`: 264/264 identical filenames; 256 differ in size & SHA-256 hash (`Update3.pac` holds the English-patched scripts, e.g. `a1_0500_0.bin` 1,984,455 B vs 1,980,829 B), 8 are byte-identical (`__global.bin`, `eventmode.bin`, `replaymode.bin`, `system.bin`, `w1_0000_0.bin`, `x1_0000_0.bin`, `大港祭.bin`, `豊田.bin`).
- `Update2.pac` vs `Config.pac`: 5/5 overlapping tables (`bgm.dat`, `button.dat`, `buttonex.dat`, `eventtype.dat`, `system.dat`) all differ in size & hash (`Update2/system.dat` 6,610 B has English sample text vs `Config/system.dat` 6,856 B Japanese).
- `Update2.pac` vs `System.pac`: 322/322 overlapping UI assets differ in size & hash.
- `Update2.pac` vs `Visual.pac`: 16/16 overlapping visuals differ in size & hash, plus 4 unique files in `Update2.pac`.
- `Update3.pac` vs `Update2.pac`: 0 overlapping entries.
- `Engine::find` / `Engine::read_any` use `profile_.patch_archives` / `profile_.archive_order` for `Generation::MajikoiS`, leaving Majikoi / Aozora / Parfait overlay order unchanged.

### Script `.bin` container layout (`EXE 0x4e67e0`)

Every Majikoi S script in `Script.pac` and `Update3.pac` (264/264 files, 28,119,220 main codes, 0 parse failures) uses a two-code-block layout parsed by `Script::parse_majikoi_s` (`CScript::Load` `EXE 0x4e67e0`, plus 16-byte all-zero `__GLOBAL.bin` loaded once at `EXE 0x4e685e`):
```text
u32 init_code_count;  init_code_count * {u32 op, u32 val}   // variable initializer block (e.g. 4,583 ops in System.bin)
u32 main_code_count;  main_code_count * {u32 op, u32 val}   // main bytecode (e.g. 20,705 ops in System.bin)
u32 str_count;        str_count * NUL-terminated CP932 strings
u32 int_var_count;    int_var_count * NUL-terminated names ('SC', 'SC[1]', ...)
u32 str_var_count;    str_var_count * NUL-terminated names ('NAME', ...)
u32 fn_count;         fn_count * {i32 id, i32 param_vars[8], i32 param_defaults[8]} (68 B each)
// Optional trailing user-defined functions (called as builtin 0x8000 + uid; uid in {0, 1, 2}):
while (pos < size):
    u32 uid;
    <same chunk structure>
```
- **English patch quirk (`Update3.pac`, `DATA`)**: In 89/264 files (e.g. `b1_0900_0.bin`, `o2_*.bin`), the English patcher corrupted `int_var_count` from `0x0129` (297) to `0x2029` (8,233) while keeping 297 NUL-terminated names. `Script.pac` has `0x0129` in all 89. `parse_majikoi_s` validates the full chunk tail and falls back from `0x2029` to `0x0129`, giving 264/264 exact-EOF parses on both `Script.pac` and `Update3.pac`.
- **`init_codes` (`EXE 0x4e67e0:1272-1286`)**: `CScript::Load` clears `int_vars` and `str_vars` for the newly loaded file (including on `JumpFile` `0x03d` → `EXE 0x58ef70` → `0x55c1c0` → `0x4e67e0`; `CallFile`/`CallLocal` `0x040`/`0x041` `EXE 0x58f4c0`/`0x58f320` push and `ReturnCall` `0x042` `EXE 0x58f060` restores them), then runs `init_codes` through the VM switch with jumps/returns disabled (`[this+0x58c] == 0`) before `main_codes` start.

### New opcodes 61–66 and string VM ops (`EXE 0x4e5920`, 67-case switch at `0x4e5a89`, jump table `0x4e66c8`)

All 6 opcodes past 59 and all string/variable VM rules are verified directly from `FUN_004e5920`:

| Opcode | Name | Count | Operands | Stack effect | Semantics & `EXE` evidence |
|---|---|---:|---|---|---|
| 61 | `IntToStr` | 2,202 (+861 in user fns) | `0` (×1,292), `1` (×910) | `0` | `EXE 0x4e64e6`: converts signed int in `R[op & 3]` to decimal string (`FUN_0040dfa0`), stores into a rotating 3-slot temp string (`FUN_004e4910`), writes handle back to `R[op & 3]`. |
| 62 | `ReturnValue` | 80 (user fns only) | `0` (or non-0 for string) | `0` | `EXE 0x4e65a5` + `0x4e5830`: if `operand != 0`, resolves `R0` in the callee's string table and copies it into a temp string slot (`FUN_004e4910(0)`) before tearing down the user-function frame (`0x4e5830`), leaving `R0` intact for the caller. |
| 63 | `JumpAbs` | 844,442 (+13,022) | target index | `0` | `EXE 0x4e61c3` + `0x4e65ce`: sets `*pc_ptr = operand`, post-step `+1` executes `operand + 1`. |
| 64 | `JumpAbsIfZero` | 424,605 (+11,663) | target index | `0` | `EXE 0x4e61a4` + `0x4e65ce`: if `R0 == 0`, sets `*pc_ptr = operand`, post-step `+1` executes `operand + 1`. |
| 65 | `JumpAbsIfNonZero` | 372,673 (+1,319) | target index | `0` | `EXE 0x4e61b1` + `0x4e65ce`: if `R0 != 0`, sets `*pc_ptr = operand`, post-step `+1` executes `operand + 1`. |
| 66 | `StrToInt` | 58,534 | `0` | `0` | `EXE 0x4e6530` → `0x434dc0` → `0x413790`/`0x4138b0`: resolves `R[op & 3]`; if `len > 2 && "0x"` (lowercase `'x'`), parses hex digits; else strict `boost::lexical_cast<int>` (no whitespace, optional `+`/`-`, ASCII digits, strict 32-bit signed range `[-2147483648, 2147483647]`). On parse failure or overflow, SEH catch at `EXE 0x4e6564` leaves `R[op & 3]` **unchanged**. |

- **String & variable VM rules (`EXE 0x4e4750`, `0x4e4870`, `0x4e4910`, `0x4e4bd0`, `0x4e5920`)**:
  - `Add` operand `1` (`EXE 0x4e5dee`): `R1 + R0` string concat into temp string; `CmpEq` / `CmpNe` operand `1` (`EXE 0x4e6066`/`0x4e60bb`): string equality/inequality.
  - `LoadVar` (`op 8`, `EXE 0x4e5dcc`): integer variables only (`FUN_004e4870`); string variable handles (`bit 31`) are loaded via `LoadImm` and dereferenced by `resolve_str` (`FUN_004e4bd0`).
  - Indirect variable ops (`operand == -1`, `EXE 0x4e5ef5`, `0x4e6150..0x4e64e0`): `StoreVar`, `IncVar`, `DecVar`, `AddVar..ShlVar` use `R0` as index and `R1` as RHS value; `StoreVar`/`AddVar` with negative index (`bit 31`) write/append `str_vars`.
  - Variable scopes: `bit 30` (`0x40000000`) addresses `__GLOBAL.bin` global int/string vars (`EXE 0x4e4877`, `0x4e4791`); temp strings use a 3-slot rotating ring at the tail of `str_vars` (`EXE 0x4e4910`, handles `-1..-3`); user-defined functions (`op 7` with `id & 0x8000`, `EXE 0x4e5c45..0x4e5d40`, `0x4e5710`) push a separate frame with its own bytecode, string literal table, and local int/str var slices (args bound sequentially by `is_string`).

### Other formats (Task A7, read-only)

- **Saves (`Save\Save%03d.dat`) — `EXE 0x555950`, `0x5564a0`, `0x558400`, `0x552e10`, `0x553220`**:
  - Original exe format (`EXE 0x555950` write / `0x558400` read): 5 zlib blocks (`u32 raw_size, u32 comp_size, zlib`, skipped if `raw == 0`):
    0. Named metadata container (`FUN_004e42d0` zlib: caption, timestamp, `EventId`, `FontColor` default `col[739] = 102`).
    1. `48×36` BGRA small thumbnail (`System.dat` cols `425–426`).
    2. `144×108` BGRA preview thumbnail (`System.dat` cols `436–437`).
    3. Named system/script state container (`DAT_00829624`, `pc`/`sub_pc`, int/str vars `0x4e8150`, call stack `0x4e79a0`, face, choices, objects, BGM/SE).
    4. Zlib array of `0x410`-byte (1,040 B) backlog entries.
    - Trailing undo/backlog-jump section (`EXE 0x556130..0x5562e0`, `0x558400` L1041–1087): `u32 undo_count` (`DAT_0083a4f8`), followed by `undo_count` × 3-part snapshots `(named state container, compressed 0x410-byte backlog entries, compressed u32 int array)`.
    - **Two corrections vs `cint/save-format-s.md` (`EXE`)**: (1) `Save100.dat` (`EXE 0x5564a0`) is NOT a separate quick-save slot; `Save100..Save120` are 20 rolling auto-saves (`119→120..100→101`) with `Save100` being the newest auto-save (or backup of an overwritten manual slot `1..99` at `0x555950` L414–416). (2) The trailing `u32 0` / small blocks observed by `cint` are the per-snapshot `(backlog, u32 array)` tail of the undo vector, not a separate file trailer.
  - OpenNeXAS JSON saves (`engine_saves.cpp` / `script_vm.cpp`): persists Majikoi S `StrVars`, `GlobalIntVars`, `GlobalStrVars`, `InitializedPrograms` (preventing `init_codes` re-execution from clobbering restored vars), and `UserCalls` alongside standard `Vars`, `SysVars`, `Images` (incl. `.nmv`), `Stands`, `BgmRow`, `LoopingSe`, and `History`. Backwards-compatible with Majikoi/Aozora/Parfait saves (fields omitted when empty).
- **`.nmv` overlay animations (`Effect.pac`, 248 files, 7,656 frames) — `EXE 0x4c1ca0`, `0x4c2c50`, `0x4c27e0`, `0x456d53`, `0x4ff020`, `DATA`**:
  - Container framing (`NmvFile` in `include/nmv.h`, `src/formats/nmv.cpp`): `u16 flag`, `'GraF'` (`u32 w, u32 h, u8 bpp, u32 size, payload[size]` at `t = 0`), then `'GraK'` (`u32 time_ms, u32 size, payload[size]`). Variants across all 248 files: `(3, 4)` × 150 (5,336 f), `(3, 3)` × 49 (1,184 f), `(4, 4)` × 41 (1,097 f), `(0, 4)` × 8 (39 f).
  - Exact pixel decoding verified from `まじこいＳ.exe` (all variants output to a bottom-up Windows DIB):
    - **JPEG channel order (`EXE 0x456d53`, verified on `花火1赤_h.nmv` vs `花火1青_h.nmv`)**: `まじこいＳ.exe` runs libjpeg with `JCS_RGB` (`[R_jpg, G_jpg, B_jpg]`) and writes those 3 bytes straight into Windows BGR DIB `[B, G, R]` without swapping; OpenNeXAS writes `[R_jpg, G_jpg, B_jpg]` directly into BGRA `[B, G, R]`.
    - **Flag 0 (`EXE 0x4c1ca0`)**: zlib-inflate to bottom-up DIB, horizontal byte Sub delta per row (`r[x] += r[x - bpp]`), flip Y (**no** RGB inversion).
    - **Flag 3 (`EXE 0x4c2c50`)**: zlib-inflate; for `bpp == 4`, `buf[0..w*h-1]` is bottom-up horizontal-Sub alpha (`y_screen` pairs with `buf[(h-1-y)*w]`) and `buf[w*h..end]` is top-down 3-ch baseline JPEG; for `bpp == 3`, `buf` is top-down 3-ch baseline JPEG (`A = 255`).
    - **Flag 4 (`EXE 0x4c27e0`)**: uncompressed; for `bpp == 4`, `u32 alpha_len` + top-down 1-ch grayscale alpha JPEG + top-down 3-ch color JPEG (opposite order to `cint/NmvFile.swift`).
  - **Object behavior (`EXE 0x4ff020`)**: initial alpha = `0x100` (opaque), `(flags & 0x400) == 0` loops / `!= 0` one-shot, `0x167`/`0x168` return `GraF` `w`/`h` (`Engine::layer_size`), no magic `_h`/`_a` filename scaling or blend rules (scripts call `ScaleLayer` `0x12d` / `SetLayerBlend` `0x14d`). Frames render via virtual archive `"@nmv"` (`Engine::read_file` → premultiplied `"NBGR"` → `nexas_image_decode`, LRU-capped at 96 frames in `GameCanvas`).
  - **Standalone baseline JPEG decoder (`src/formats/nmv.cpp`)**: zero external dependencies; verified all **248/248 files, 7,656/7,656 frames** (`0` failures) against `.NET System.Drawing` (`(0,4)` 0 diff; `(3,4)` 0 alpha diff / 99.986% RGB ≤ 2 / 0 > 4; `(4,4)` max alpha diff 1 / max RGB diff 3; `(3,3)` max RGB diff 4 / 0 > 4).
- **`Movie\` (13 files) and `Effect.pac` `.mpg` (24 files) — `EXE 0x54f45a`, `DATA`**:
  - `Mpeg1Video` (`src/media/mpeg_video.h/.cpp`) bit offsets (`VideoLength`, `m_bit`, `m_end`, slice positions, `NextStartCode`, `SliceDecoder`) promoted to `int64_t` so streams >256 MiB (`ED11.mpg` 322.9 MB / `ED12.mpg` 283.0 MB) do not overflow `length * 8`.
  - `Movie::open_memory` (`src/media/movie.h/.cpp`) decodes both MPEG-1 PS (`00 00 01 BA`) and raw MPEG-1 Elementary Video Streams (`00 00 01 B3`, video-only, no audio) directly from memory.
  - `Game::play_movie` (`src/game/game_movie.cpp`, matching `EXE 0x54f45a`): for `MajikoiS`, looks up `<file>` in archives (`Effect`, `Movie`) first via `Movie::open_memory`, falling back to `Movie/<file>` on disk; volume scales by `bgm_volume * movie_volume / 100` (`EXE 0x54f570`).
  - Verified **47 / 47** `.mpg` clips across all 4 games with 0 failures (`nexas_tools movie`): Majikoi 7/7, Aozora 2/2, Parfait 1/1 (exact frame counts unchanged), Majikoi S `Movie\` **13/13** (`ED11.mpg` 8,849 f, `ED12.mpg` 8,836 f, `ED07.mpg` 10,423 f, `ED01–06/08–10` 8,836 f each, `OP.mpg` 2,774 f), and Majikoi S `Effect.pac` **24/24** (`a1_01..a1_20.mpg` + 4 named clips, including all video-only raw ES clips).

### UI screens & `Button.dat` shifts (Task B8, `EXE` + `DATA`)

Majikoi S keeps the Majikoi 1 UI screen classes (`CMessageWindow` `0x53eee0`, `CBackLogManager` `0x506ec0` + `CBackLogVoice` `0x5044f0`, `CSaveMenu` `0x540310`, `CConfigMenu` `0x4fb930`, `CExtraMode` `0x538900`, `CSelectMenuManager` `0x507ee0`, `CSelectButtonManager` `0x558d00`, `CConfirmWindow` `0x544530`, `CScrollBar` `0x4ef150`, and bars `0x566a30..0x568ca0`), with four key differences handled via `GameProfile::is_majikoi_family()`, `ui_number()`, `ui_text()`, and `ui_button_row()`:
- **Shifted `System.dat` columns**: all shared UI columns (anims, colours, 22 font groups, save metrics, extra grids, cursor anims `477..480` = 4 custom types + OS) map cleanly through `ui_number()` / `ui_text()`.
- **Shifted `Button.dat` rows (465 rows)**: `0..24` (`+0`) ScrollBar/ControlBar/SaveBar up/slots `0..9` (S adds 10 unused slot rows `25..34`); `35..45` (`+10` vs M1 `25..35`) SaveBar down/pin, SystemBar, Auto/Skip bars; `46..55` S-only `CQuickConfigBar`; `56..87` (`+20` vs M1 `36..67`) Save/Config TabBars, Sound/SlideShow/ExtraMode bars, and ConfirmWindow (`85..87`).
- **Config screen (`Button.dat` rows `88..384`)**: 4 pages (`Interface.spm` anims `84..87`: SYSTEM `1400 px`, MESSAGE `1210 px`, SOUND `620 px`, KEY `650 px`), 12 character font colour groups (`261..308`, `ConfigString.dat` rows `17..28`), and 76 character voice switches (`309..384`), mapped to canonical `Settings` keys in `majikoi_config_screen.cpp`.
- **Split backlog (`CBackLogVoice` + `CBackLog`)**: each entry draws the left 135 px voice column at `x = col[357] = 0` (`Interface.spm` anims `29..34`) and the right 635 px text box at `x = col[368] = 135` (`anims 35..40`), with text at `x = 145` and voice icon at `(14, centered)`.
- **ConfirmWindow**: 10 animations (`18..27`), inserting quick-jump at `25` so title/quit shift to `26..27` (`ui_number(161..162)`).
- **Scripted screens**: Birthday input, Title screen, and Future Selection (`System.bin #21`, user functions `0x8000..0x8002`) run directly through the VM and `CSelectButtonManager`.

### Character voice switches (`EXE 0x57d2c7`, `0x5013f2`, `0x56f949`, `0x584487`)

- `System.dat` col `738` (`DAT_0083bd00` = `76`) is the number of per-character voice switches (`DAT_0083a630[0..75]`).
- `FUN_0057ccc0` (`EXE 0x57d2c7..0x57d2eb`) initializes every entry of `DAT_0083a630[0..75]` to `1` (ON).
- Message `@v` playback (`EXE 0x5013db..0x5013fc`) and `PlayVoice` (`EXE 0x56f938..0x56f953`) look up `sw = Char.dat[char_id].col[2]` (`[0x83bd08 + char_id * 0x48 + 0x20]`) and skip playback only when `sw >= 0 && DAT_0083a630[sw] == 0`.
- `CConfigMenu` (`EXE 0x584487` / `0x58449e`) binds `Button.dat` rows `309..384` (and `385..460` unmet `???` duplicates) to `DAT_0083a630[sw]`.
- In `OpenNeXAS`, Majikoi S stores these 76 switches at `Settings::options[1309 + sw]` (defaulting all 76 to `1` in `Settings::set_profile_defaults`) and checks `1309 + sw` in `Game::request`, avoiding the Majikoi 1 `244..272` (29-switch) range that previously defaulted switches `29..75` (including tutorial speakers Iyo `Char 42 -> sw 37` and Kosugi `Char 44 -> sw 39` in `x2_0001_0.bin`) to muted (`0`).

### Exit skit & `ButtonEx.dat` (`EXE 0x516490`, `0x55cd31`, `0x569c50`, `0x544504`, `0x57d298`, `0x58468d`)

- `System.dat` cols `59/60` (`0x83a964`/`0x83a980` = `"System.bin"`, `1`) name the exit-skit script, guarded by the re-entrancy flag `DAT_0082956e` (`Game::in_exit_skit_`).
- `ButtonEx.dat` (4 rows) defines two extra radio pairs stored in global flags (`DAT_0083a5e0`), initialized to `col 4` defaults in `FUN_0057ccc0` (`EXE 0x57d290..0x57d2c5`) and added to `CConfigMenu` (`EXE 0x58468d`):
  - SYSTEM page (`y = 320`): global flag `2` (default `1` ON) — `"ゲーム終了時にキャラ掛け合いを表示します / しません"` (exit skit toggle).
  - MESSAGE page (`y = 580`): global flag `4` (default `0` OFF) — stop next-choice jump at OP/ED.
- `System.bin #1` checks `GetFlag(2)` (`0x04d(2)`): if `0`, calls `Quit(0)` immediately; if `1`, resets scene/effects, picks a random skit `1..130` via `Random(130)` (`0x004`), disables Save (`0x00f`) and Return to Title (`0x011`), calls `Y1_0000_0.bin` `#(1 + r)` (`CallFile` `0x040`), and ends with `Quit(0)` (`0x002(0)`).
- Every quit path verified from `まじこいＳ.exe`:
  1. **Title Exit button** (`System.bin @3003` → `0x002(1)` → `EXE 0x569c50(1)`): no confirmation dialog; starts `System.bin #1` and closes only on `Quit(0)`.
  2. **SystemBar Exit** (`Button.dat` row `38` → `CConfirmWindow` mode `9` `EXE 0x5444e0..0x544510` → mode `0x800` `EXE 0x55cd31..0x55cdbc`): shows confirm (when `[0x82a174]` / Config row `116` is ON), then starts `System.bin #1`; if already in the exit skit (`DAT_0082956e != 0`), skips confirm and closes immediately.
  3. **Window close X / Alt+F4** (`CMainWindow::OnClose` `EXE 0x516490..0x5166e0`, routed via `{"Op":"RequestClose"}`): shows confirm if `[0x82a174]` is ON and `!in_exit_skit_`, then closes PanicMode (`0x551a00`) / UI (`0x517060`) and starts `System.bin #1`; a second close during the exit skit skips confirm and closes immediately.
  4. **Direct `Quit(0)`** (`0x002(0)` at the end of `System.bin #1` or `@20652`): closes immediately without starting the skit.
  5. **During the skit**: left-click advances dialogue and skip fast-forwards to `Quit(0)`; no dedicated Exit keyboard shortcut exists besides Alt+F4.

### ZERO EXTREME and Material Brave (`script_vm_zero_extreme.cpp`, `material_brave.cpp`, `script_vm_material_brave.cpp`)

`bszex.exe` dispatches at `0x571448` (table `0x57c780`), `MaterialBrave.exe` at `0x620fdc` (table `0x62b8e0`): 429 cases, Majikoi
S's numbers. They call many that Majikoi S's scripts never do. Those are Majikoi's under another number; the distance is the same
for a whole stretch:

| Majikoi S engine | Majikoi | What |
| --- | --- | --- |
| `0x06f`..`0x072`, `0x094`..`0x0a4` | +`0x41` | the background and its changes |
| `0x0b0`, `0x0bb`..`0x0da` | +`0x40` | the whole screen |
| `0x0e0`..`0x0fd` | +`0x3e` | stands |
| `0x11c`..`0x123` | -`0xd8` | layers |
| `0x12a`..`0x140` | -`0xda` | |
| `0x144`..`0x162` | -`0xdb` | |
| `0x16c`..`0x17c` | -`0xdc` | groups of sprites, script objects |
| `0x18a`..`0x191` | -`0x15` | sounds |

- `System.dat`: ZERO EXTREME has Majikoi S's 740 columns, Material Brave 757 with a few put in between
  (`material_brave_columns`); its `Button.dat` rows are shifted the same way (`material_brave_buttons`). Strings in the table's
  struct are 28 bytes long. Column 395 is the height of the bar of tabs, 423 the rows of the save list.
- `ConfigString.dat` row 0 is -1 -1 in ZERO EXTREME: no sample message. Material Brave's row 10 is the gamepad's START, which
  Majikoi S has not.
- `SystemVoice.dat` has 26 lines for a speaker in Material Brave.
- Text codes only Material Brave has: `@V` (a voice, as `@v`) and `@b-100`..`@b100` after it, the side it comes from.
- Material Brave's own builtins, `0x1ad`..`0x303`, are in a second table (`0x4f68c2`, table `0x4fc95c`). The days: `0x1ad` starts a
  chapter (`[0x7f2bb4]`, day 1), `0x1ae` reads it, `0x1b1` / `0x1b2` the day (`[0x7f2bb8]`), `0x2d3` / `0x2d4` the days left
  (`[0x7f629c]`), `0x2d1` / `0x2d2` one more, one less. `DayFlow.bin` chooses the next part of the story from these.
- Exploring: `0x2b7` (function, once, kind, two values) names the function an event calls; kinds seen: 0 the player asks to stop,
  1 out of stamina, 3 a place reached, 6 a treasure, 7 and 9 what a quest looks for. `0x2ad` walks, `0x2bc` gives the function of the
  event that ended the walk, `0x2b9` drops an event, `0x2b0` ends the exploring. Here `0x2bc` gives the places in the order they were
  named, then the function that ends the exploring.
- `0x1c8` (5, -1) opens the free time of a day; here the day ends (`DayFlow.bin` #3).

## BALDR SKY, the editions of 2009 (`GameProfile::baldr_2009`)

`BaldrSky.exe` of 2009-03-12 (Dive1) and 2009-11-10 (Dive2); not the Steam release, which comes with `BaldrUtil.dll`. The code is
in `baldr_dive1.cpp`, `baldr_dive1_notice.cpp` and `script_vm_baldr_2009.cpp`.

- **Dispatchers**: Dive1 `0x5f12a2`, 401 cases, table `0x5f3e14`, and for the battles (from `0x191`) `0x41b609`, 223, `0x41cfd8`; Dive2
  `0x60b160`, 405, `0x60df94`, and (from `0x195`) `0x41c22a`, 245, `0x41de40`.
- **Dive1's ids**: Dive2 only added builtins, 4 and 22 (`baldr_dive1_builtin`), so Dive1's scripts are loaded with Dive2's numbers.
  Its `RunChoice` (`0x0a6`, Dive2 `0x0a9`) has one argument, whether to autosave: Dive2's fourth. The Dive1 inside the Steam
  release has 403 cases and is not taken for this one: `System.bin` calls JumpFile as `0x166` only here.
- **Dive1's `Button.dat`** has 868 rows, Dive2's 892: `baldr_dive1_buttons` puts them at Dive2's numbers. Rows 715 / 716 are one check
  each where Dive2 has a pair of buttons (733-736).
- **`0x002` OpenSaveMenu(variable)** (Dive2 `0x606440`, Dive1 `0x5ec720`): the script variable is 0 in the game and 1 in the file saved
  from this menu (Dive1 `0x5b8625` / `0x5b8656`). `Clear.bin` saves with variable 6: loaded, it starts a new game with variables 15 on
  kept, which open the other routes. The chapters pass -1.
- **`0x1a3`** (`0x41c377`): the setting "ask whether to save at the end of a chapter"; **`0x1c7`** (`0x41acc0`): a yes / no question.
- **`0x1dd`** (`0x414410`): 1 when Dive1 is installed (`DIRECTORY` of `HKCU\Software\GIGA\BALDRSKY`; here `find_baldr_dive1`). System.bin #0
  keeps it in flag 23, which the scripts of the first half ask for. **`0x1de`** (`0x414800`): Dive1's saves to take over, 0 / 1 / 2.

- **Where a background lies** (`CVisual`, Dive1 `0x602d30`): `Visual.dat` columns 3 and 4 are the point of the picture at the screen's
  top left (counted from the other side when it is mirrored), 5 and 6 how much of the screen's scroll it takes part in and 7 how much
  of its zoom, in percent. Drawn at -scroll x percent - point (`0x5c58be`..`0x5c58fd`). The whole Majikoi line has these columns; Majikoi's
  own rows are all 0 and 100. The scroll of 400 to the left at the start of Dive1 shows the left end of a picture 1200 wide.
- **`0x047`** (layer, font, text, gap, x, y, r, g, b, flags, effect, three values; Dive1 `0x624620`): a line of text as a layer, in a
  `.fnt` of `System.pac`. The story of Dive1 begins with these lines on a white screen. The fonts are older than Parfait Remake's
  (`0x6d2ef0`): "FNT" and a byte, 1, the number of glyphs, then top, width, height and place of the pixels (0: none) of each, 189 for each
  first byte, the one-byte letters first; nothing packed. The picture is as high as its letters and begins at the highest one
  (`0x6d1f80`), a letter stands half the gap further right, except `、` and `。` (`0x6d2760`).
- **The lines under the text** are made only while the message window is wholly open (まじこい.exe `0x43a215`: state 2).
- **Lines that jump** (Dive2 numbers from here on): `0x0fa` rows, `0x0fb` columns (time, pixels n, % of the lines, wait); such a line is moved by
  rand % 2n - n. `0x0f7` and `0x0f9` are the waves `0x0f6` and `0x0f8` for the columns. The rows go first, then the columns (`0x47d3ff`,
  `0x47d540`). `0x060` (a layer) and `0x136` (a stand) do the rows of one picture.
- **Blur of one picture**, `0x062` (layer) and `0x138` (stand): time, pattern, strength %, distance, copies. Copy k of n lies k x distance / n
  along each direction of the pattern, its strength b - (k - 1) x b / n (`0x5ebcfe`); the patterns are those of the screen's `0x0fc`.
- **More layers**: `0x048` one letter by its two Shift-JIS bytes, `0x04b` a rectangle out of a stand (`0x63a590`), `0x04d` the picture named by a
  prefix and the face of a row of `Stand.dat` (`FW_`: the windows of a call, `0x63aaf0`).
- **Looping voices** (CLoopVoice): `0x195`, `0x196` start one for a character, `0x197`, `0x19b` stop, `0x198` changes the volume.
- **Chapters**: `0x1a0` begins one and counts the one before it as finished, `0x1a1` tells which plays, `0x1a2` how often one was finished
  (-1: never begun, `[0x832cb0 + 32 x chapter]`); `Clear.bin` decides with it.

### The battle (`baldr_battle.h`, `baldr_waz.h`; addresses of Dive1's `BaldrSky.exe` of 2009-03-12)

- Builtins 0x1e0..0x285. 0x1e0 begins a battle (`0x585d20`), 0x1f3 loads the arena (a row of `MapGroup.grp`), 0x211 puts a
  mech there, 0x214..0x232 set and ask, 0x234..0x274 add a step to what a mech is to do, 0x233 starts everybody's, 0x275 waits
  until all of them are done.
- Files: `.waz` (attacks: blocks of 67 slots of events in frames), `.mek` (a mech: numbers, the attacks of its 28 motions, its
  weapons), `.grp` (lists of files). Everything that moves is an object with a running block: a mech (kind 0), a shot, an effect.
- Positions and speeds are px x 1024, angles degrees x 1024 with 0 down the screen: x = -sin, y = cos. What moves an object is the
  sum of six vectors, each with its rate in percent (slots 23..31): its attack's, its way, the search dash, the knock back, up and
  the push (`0x519730`).
- What an attack leaves behind (rates, speed, turning, counters) goes back to its first value when a motion or a weapon starts
  (`0x525e40`..`0x525f90`), not when the attack changes its block.
- A mech is hit at the boxes 10 to 12 of its picture, or at its body: box 13 of the first picture of its first animation
  (`0x537da0`). Its own attack is in the boxes 0 to 9, whose first number says how high they are (`0x55e5b0`); a shot's is in 0 to 3
  and as high as box 4.
- A hit (`CEventHit`) names the side it is for, how often, the damage as a term, the pause of both and one of four reactions
  (`CEventNokezori`: on the ground, in the air, from the air, lying), which knock the mech back, throw it or leave it lying.
- With no fight going on (`[0x7a909c]` = 0) nothing stops anybody: no walls, and the mechs go through each other (`0x52c7a0`).
- When the change slot (66) of a frame names another block, that block's first frame runs in the same step, move and all
  (`0x52c690` puts the object at the end of the list again, `0x52bc10` skips the advance). Of several changes on one frame the first
  whose conditions hold is taken. The change is a term: v[1] what (0 block, 1 attack, 2 a motion's attack, 3 weapon, 4 gone), v[2]
  which block (0 the next, 1 the one in v[6], 2 none: the attack ends).

### The fights (`baldr_battle_fight.cpp`, `baldr_battle_mind.cpp`)

- A script clears the waves (0x27e) and the goals (0x280), adds them and starts with 0x1e2, which waits until a goal ends the fight.
  0x27d is a wave: (delay, how many, side, mech, level, hp %, z, id). 0x27f is a goal: (result, priority, event, a, b, linked).
  Events: 0 the time, 2 hp under a percent, 3 hp gone, 4 knocked down, 5 destroyed, 6 all enemies gone, 7 how many are left, 9 woke
  up, 10 the combo is over, 11 / 12 nearer / farther than so many px, 13 a weapon used, 14 the length of a combo, 17 a thing of the
  arena under a percent, 18 a thing broken, 19 a thing broken by a mech, 20 how many are broken, 21 how many of SILPHA's bombs hit;
  1 is the countdown. linked < 0: only noted, the script's
  own function (0x09e, every frame) sees it with 0x284; 0: ends the fight (after 100 frames for the hero's end, 200 for the last
  enemy's); > 0: after so many frames. Of the goals that are met the one with the highest priority wins.
- 0x284 is the result of the goal that ended it. After a won fight 0x1e7 shows how it went; after a lost one 0x1cc(0) is GAME OVER
  with a menu (`CGameOver`, `0x4f26a0`) that never goes on in the story; 0x1cc(1) only shows the words.
- 0x283 (Dive2 `0x520040`) is a goal that is met when up to six others are. A goal of kind 2 or 6 is asked at once when it is added
  (`0x51ffdf`). 0x1e5 only opens the fight; it begins at 0x1e2, and a scene may be acted between the two.
- **Things of the arena** (Dive2's `CMapObject2`, `0x57f960`): a row of `MapGroup.grp` has records (picture, group, attack); every
  picture of the arena that is named there is a live object with that attack (`MapObj.waz`), numbered from 0. Slot 33 is what it
  stands. It is in the way of mechs and shots with box 0, as high as box 4, and is hit by what has bit 4 in what it hits. 0x1fc adds
  one, 0x1fd names it, 0x1fe lets it go, 0x1ff takes it away, 0x200 makes a side aim at it, 0x201 says whether it can be hit, 0x203
  asks for its hp percent.
- 0x228: a mech that is beaten but not destroyed, it lies there. 0x229: ... and is aimed at all the same (Dive2 `0x560d30`). One that
  went away (0x267) is no enemy any more.
- 0x1d3 / 0x1d4 / 0x1d5 (Dive2 only): the clock at the right, in frames; red for the last half minute.
- Levels: an enemy's own + 2 x the difficulty (0 to 4), the hero's and the allies' + 4 (table `0x7871a0`).
- Motions: 0 stand, 1 walk, 2 run, 3 search dash, 4 boost dash, 5 jump, 6 land, 7 stagger, 8 thrown, 9 slammed, 10 down, 11 wake up,
  12 pose. A dash has three parts (starts, goes on, stops), each an attack of its own or a picture for each way.
- Every attack gives a little strength, (its rank + 1) x 100 of 10000 (`0x538e05`, Dive2 `0x5548e5`), what it hits gives more.
- Heat goes to 8000: over it the mech cannot attack until it is cool again. A weapon can follow another once the running one has
  hit or says so (slot 44); a weapon already used in the combo is not taken again.
- The computer's mechs have thoughts in the `.mek` (section 3): one list to move, one to attack, each thought with its condition, a chance
  by difficulty, limits (distance, height, facing, hp, heat) and what ends it.
- **Dive2 and DiveX** have the same files with more in them: Dive2's `.waz` has 69 slots and DiveX's 72 where Dive1's has 67 (`BaldrFormat`, read into one
  order), the `.mek` more numbers. New are mechs that hover (Dive2 `0x557d8f`; they walk in the air) and the guard, which takes the
  blows first and comes back after a while (Dive2 `0x55287c`).
- Slot 35 is the armour of an attack, slot 47 a charge: it uses up the heat its weapon has made and makes the blow stronger (Dive1
  `0x52aebb`).
- The edge of the arena stops who goes out, never who comes back (Dive2 `0x548a43`): an attack may go through walls.

### What the hero has (`baldr_gear.cpp`, `baldr_setup.cpp`, `baldr_result.cpp`; addresses of Dive2)

- Plug-ins: `PlugIn.dat` (kind, owned, on, cost, name, text; kind 0 a heading, 1 a switch, 2 one of the options below it, 3 an
  option) in the order of `PlugInList.dat`. Each has flags: 1 not there, 2 there, 4 on, 8 off, 16 locked until it is paid for, 32
  free, 64 new. Dive1 and Dive2 number them alike, DiveX does not (`kPlugs`).
- 0x1af .. 0x1b0 is the window for what was found; 0x1b1(kind, row, on) gives it: 0 a weapon, 2 a plug-in, 3 pages of the training,
  DiveX's 5 a mech and 6 coins. 0x1b2 is a page of the help. 0x1ce asks for a plug-in's flags, 0x1cd sets them, 0x1cf / 0x1d0 the same
  for a weapon. 0x1bf and 0x1c0 make and open the setup before a battle, 0x1c2 and 0x1c3 that of the survival mode.
- `Weapon.dat`: what a weapon costs and how much others must have been used (level x its experience) before it can be developed.
- A weapon's experience (`0x5325d0`): what its blows, hits and kills brought in the fights since the last 0x1e7; its row of the `.mek`
  says how much a level takes, the third level twice that. Heat comes off with the number of its uses.
- Points of a kill: the mech's worth x (level + 10) / 10, more with a longer combo, for a force crash and when one combo
  kills several.
- The equipment has fourteen places: near, with the search dash, from far, with the boost dash (A, B, C each), and the two force crashes.
- Effects of the plug-ins in a fight: the dashes and force crashes themselves, search cancel, EX cancel (a booster, two after a force
  crash), super cancel, boosters, strength (1000 each), force gauges, repair after a fight or a kill, fast fall, down escape and so on;
  see `BaldrGear::Plug` and where `on(Plug::…)` is asked.

- 0x066(layer, time, left, top, right, bottom, queued, wait) (`mjk.exe 0x448bb0`): the sprite shows only inside that rectangle of the screen,
  which moves there in that time; all 0: everywhere. The BALDR SKY games let pictures unfold with it, thousands of times.

### Survival, training and DiveX's modes (`baldr_survival.cpp`, `baldr_modes.cpp`)

- 0x1e2(kind, which): 0 a fight of the story, 3 a stage of the survival mode, 4 one of the training, 6 one of the hell mode.
- **Survival** (`Survival.bin`, Dive2 `CSurvival` `0x539e10`, a stage is put together at `0x5395e0`): the program itself, no script,
  picks the arena, the music, the enemies, their levels and minds. The goals are always the same: nobody is left, or the hero falls.
  0x1c1 asks for the save whose equipment is taken, 0x1c4 shows the result. In DiveX the script counts from 0.
- **Training**: 0x1bc is the menu, 0x1bb the end of the last chapter. `Tutorial.bin` runs the chapters; system variable 0 is the
  chapter, 1 the one that is loaded. 0x1ba counts a chapter as done, 0x1d2 asks for that (below 0: not to be had yet). 0x1b6(0,
  number, name) shows a chapter's name, 0x1b6(2) SUCCESS, 0x1b6(3) FAILURE; 0x1b8 puts a frame around a part of the screen, 0x1b9
  takes it away. 0x1ee(1) (Dive2 `0x59d370`): the gauges are there while the mechs act, and what they do costs heat and hurts
  (`0x5580ca`). 0x1e6(1): everybody stands still while something is explained.
- Steps that are acted: 0x260(id, weapon, variant, heat): the heat it makes, -998 the weapon's own (`0x5548df`). 0x26a(id, frames, keys)
  holds buttons down, 0x100 the first. 0x274(id, n) waits until the heat is down to n hundreds.
- **DiveX**: 0xabe is the choice of a mode (system variable 15: 0 stories, 1 BaldrQuest, 2 shop, 3 tournament, 4 hell, 5 survival, -1
  title), 0xabd that of a story (14), 0xabb that of a survival stage (2; 0xabc how many were reached), 0xab4 that of a hell stage (11).
  `HellConfig.dat`: name, when it opens, map, eight mechs, how many of each, .., text (column 22). 0xabf / 0xac0 count a stage as tried
  / done.
- DiveX's waves come one after another (`0x5eb3f0`): 0x27d(when no more than so many are left, after so many frames, side, mech, level,
  hp %, z, place, mind, at once when nobody is left). Sides in its commands count from 1 (0x200 too).
- DiveX's `CEventStatus` (`0x641430`, slot 71 of its `.waz`; `0x641480`): an attack changes numbers of the one who makes it (bit 1) or of the one
  it hits (bit 2) for some frames. The same change again starts anew (1), is not taken (2) or comes on top (3). `0x6204c0` adds them
  up: strength of blows and shots, what they do to it, its speeds, how fast it cools.

### DiveX and Core Defender (`baldr_kin.cpp`)

- `BaldrSkyDX.exe` dispatches at `0x78047c` (706 cases, table `0x7836f4`), the battles' half at `0x449d87` (table `0x44bea4`, from
  `0x19a` on). 399 of Dive2's 405 and 236 of its 245 battle builtins are there, in the same order; `baldr_divex_builtin` has the
  stretches. DiveX's scripts are Majikoi S's kind (string variables, functions of their own, opcodes 61-66), so
  `ScriptVm::string_scripts` turns that half of the VM on for a Majikoi engine.
- DiveX's `System.dat` has 505 columns: Dive2's 496 with nine more at 7..15, the address of the updates. `Button.dat` has 1111
  rows, Core Defender's 234 (`baldr_divex_buttons`, `core_defender_buttons`).
- Core Defender dispatches at `0x4d90f2` (403 cases): Dive2's without `0x02d` and `0x0aa`. From `0x193` on the stages have
  builtins of their own, read as `0x800` + the number: `0x1ad` tells how a stage ended (1 lost, 2 won: `Battle_Stage_01.bin`).
- CTitleBar (Dive2 `0x447890`) puts the bar together from `TitleBar.spm`: 0 the bar, 6 the sign, 7 an arrow, 9..15 the names. The
  places here are those in Core Defender's `TitleBar.png`, which has the finished bars. `TabBar.spm`: 0 / 1 the two buttons, 21..28
  the names of the save list's tabs, 29..34 those of the settings.

## Majikoi A (2016, `Generation::MajikoiA` — Executable & Data Reference)

Verified on the 2016 5-in-1 Package Edition (`真剣で私に恋しなさい！Ａ`, Japanese, unpatched; five executables `まじこいＡ－１.exe` … `まじこいＡ－５.exe` built `2015-11-24 13:24:01 UTC`, timestamp `0x565464f1`, memory dumps of A-1, A-2, A-4, and A-5).
`GameProfile::playable()` is `true` for all five parts (`MAJIKOI_A1` … `MAJIKOI_A5`).

### Multi-part folder & `PackList.dat` (`EXE A-1 0x48b450, 0x4719c0, 0x59bc80`)

One folder holds all five games (`MAJIKOI_A1` … `MAJIKOI_A5`, 23 `.pac` archives, compression mode 4, no `Config.pac` and no `Movie\` folder):
- **Shared archives (8)**: `Bgm.pac` (95 entries), `Effect.pac` (460 entries: 26 `.mpg` + 434 `.nmv`), `Face.pac` (4,196 entries), `Se.pac` (761 entries), `Stand.pac` (9,960 entries), `System.pac` (576 entries), `Thumbnail.pac` (2,202 entries), `Visual.pac` (3,536 entries).
- **Per-part archives (5 × 3 = 15)**:
  - `まじこいＡ－１..５.pac`: 27 `.dat` tables each (`System.dat` 6,643–6,645 B, `PackList.dat` 14×2, `Visual.dat`, `Stand.dat`, `StandPos.dat`, `Char.dat`, `Bgm.dat`, `Button.dat`, `ButtonEx.dat`, `SystemVoiceFileName.dat`, `Key.dat`, `WatchFlg.dat`, etc.).
  - `Script1..5.pac`: `90`, `106`, `94`, `66`, and `136` `.bin` files (`492` total).
  - `Voice1..5.pac`: `12,055`, `11,656`, `10,448`, `9,333`, and `12,718` `.ogg` files (`56,210` voice files total).
- **`PackList.dat` (`col[207]` of `System.dat`, `EXE A-1 0x48b450, 0x4719c0, 0x471800, 0x59bc80`)**: 14 rows × 2 columns `(archive_stem, type_code)`:
  `Update<n> (0), Update (0), Config (0), System (0), Script<n> (0), Voice<n> (0), Stand (0), Face (0), Thumbnail (0), Bgm (0), Visual (0), Se (0), Effect (0), Movie (0)`.
  - `CPack::Mount` (`0x59bc80`, `0x59b9b0`, `0x59bba0`) aliases `"Config.pac"` (`0x59be47`) to `"<exe_stem>.pac"` (`"まじこいＡ－<n>.pac"`), ignores missing `.pac` files (`0x59be85` returns `0`), and inserts lowercased entry names **first-wins** (`0x59c5b6` / `0x41afd0`).
  - Bootstrap `0x48b450` mounts `"Config.pac"` first to read `System.dat` (`0x48db90`) and `PackList.dat` (`0x493720`), resets, mounts `PackList.dat` rows up to the first `type != 0` row, and reloads `.dat` tables; runtime `0x4719c0` mounts all 14 rows in row order (`type 0` optional, `type 1` disc-prompted via `col 8`/`6`/`9`, `type 2..3` skipped on `[0x676537]`, `type 3` loose-folder fallback `0x59c650`).

### Parfait Remake (`parfait_remake.h`)

Read from the game's program (built 2021-02-17, base `0x400000`) and data.

- **Opcodes**: `0x749d5c`, 73 cases, table `0x74ad68`. 0-68 are Majikoi A's; 71 / 72 compare an argument with its least
  and greatest value and only report one outside them.
- **Builtins**: dispatcher `0x5c495d`, 476 cases, table `0x5cece0`. The order is Majikoi A's with functions added and
  removed, so the ids move in steps. Those Majikoi A has too get its ids as a script is loaded; the others keep theirs
  + `0x400` (`call_builtin_parfait_remake`). Most of those are functions of the first Majikoi or Majikoi S.
- **`__global.bin`** has a layout of its own: two variables' names, no code. A function's number can go past 64 (130 in
  `Title.bin`).
- **System.dat**: 947 columns. Majikoi A's 707 are picked out of them; each of the 22 fonts has 8 numbers instead of 4.
  `Char.dat`, `Stand.dat`, `CGMode.dat`, `ReplayMode.dat` and `MusicMode.dat` have one or two columns more.
- **Interface**: no `Interface.spm` but a file for each part, its animations numbered from 0 and named as in Majikoi A's.
  They are joined, file n from animation 300 n on. An animation's number is not its first frame's in `Title_Parts01.spm`,
  so the click test looks the frame up (`Engine::still`).
- **System voice** (`0x59e530`): `SystemVoiceFileName.dat` has 19 rows for each character of `SystemVoice.dat` and up to 16
  files a row, one of them picked at random. `System.dat` column 189 is who speaks, -2 = anyone.
- **Its own columns and rows**: the screens below read what Majikoi A's tables have no place for. The table as it is follows
  Majikoi A's part: `System.dat` column n is 707 + n, `Button.dat` row n is 465 + n.
- **Backdrop**: `MenuWallpaper.dat` names a picture behind each system screen: 0 backlog, 1 save panel, 2 save, 3 load,
  4 settings. The colour under it has alpha 0.
- **Save and load** (`0x605720`, an item `0x6040f0` / `0x602e70`): 12 items a page (`Button.dat` 38-49, columns 421 / 422
  their size) and 13 pages (rows 80-92): 120 saves, 24 autosaves, 12 quick saves; rows 93-95 move, delete and edit. In an
  item: the event's name at (38, 5), a line under it, the thumbnail (465-468), the comment (472, 473; 475 rows), the date
  (476, 477) and the number at the top left. The panel in play shows 12 saves (rows 16-27).
- **Texts**: a font's four further numbers are gradient, weight, outline and shadow, -1 = what the player chose (`0x6140e0`).
- **Choices** (`0x608b10`): centred in the height above the message window, or above the bar without one.
- **Extras**: `0x019(mode, modes)` opens one and names the modes its bar may switch to (-1 = all in every script). The first
  column of `CGMode.dat` and `ReplayMode.dat` is the tab an entry stands on; columns 563-565 are how many tabs CG, replay and
  event have (6, 1, 0), 580-582 / 599-601 / 612-614 their place and step, drawn from `ExtraModeTabButton.spm` and, for the
  one shown, `ExtraModeTabSelectButton.spm`. The replay's background is the music mode's with its title laid over it
  (`Visual.dat`'s patch). Thumbnails are `T_<name>.png`.
- **Sound bar** (`0x635be0`): the track's title (`BGMTitle.spm`) at (5, 12), its gauge (column 398) as far as it has got, and
  played / whole time from (412, 413) on with the digits, colon and slash of columns 400-411, 414 and 415 apart.
- **Settings** (`CConfigMenu` `0x5f6f58`): nine pages (`Config.spm` animations 0-8) one below the other under the title and the tab bar
  (column 419, rows 96-106); a tab moves to its page (`0x5f8a70`). The controls' table is filled at `0x549000-0x5537a0`: kind, variable
  and value for each row from 129 on; `ButtonEX.dat` adds rows that set a script's flag. Defaults are columns 99-229.
- **Keys**: each has one of 27 actions, a bit each, in the order of rows 297-326 (`Command.spm`). Rows 327-408 are the keys
  (`KeyboardButton.spm`, defaults in `KeyCommand.dat`), 421-428 mouse buttons and gestures, 430-439 touch, 441-455 the pad.

### The games around Parfait Remake (`giga_games.cpp`)

The same engine a little earlier or later. What a script calls and the rows and columns of the tables are turned into Parfait
Remake's as they are read; a game is known by the number of columns of its `System.dat`.

| Game | Builtins: dispatcher, cases | `System.dat` | `Button.dat` | Screen |
|---|---|---|---|---|
| Oni Ama | `0x5b4dae`, 473 | 947 | 469 rows | 1280 x 720 |
| Keiken Zero na Classmate | `0x5d3542`, 480 | 971 | 525 | 1920 x 1080 |
| Tonari ni Kanojo no Iru Shiawase, summer | `0x6011a7`, 529 | 1097 | 548 | 1280 x 720 |
| Ai Kiss FD: Nanase After | `0x60b6a7`, 557 | 1111 | 553 | 1280 x 720 |
| Girls Frantic Clan | `0x612eb7`, 577 | 1116 | 569 | 1920 x 1080 |
| Aquarium | `0x61f9b7`, 601 | 1139 | 553 | 1920 x 1080 |
| Amaekata wa Kanojo Nari ni | `0x49afe8`, 467 | 842 | 496 | 1280 x 720 |

- **Builtin ids**: each engine added some in between. Those Parfait Remake lacks are numbered `kGigaOwn` + Aquarium's id, the
  newest engine's; one that Aquarium lacks too gets `kGigaOwn + 0x300` + its own.
- **`Button.dat`**: from Keiken Zero na Classmate on a row of -99999 ends each group of buttons. The last five groups have one row
  for each heroine, so their lengths differ. `CGMode.dat` has 50 columns there instead of 34.
- **`Visual.dat`** columns 3 and 4 are the point of the picture that stands at the screen's top left (a picture larger than the screen); 5 to 7
  are explained under BALDR SKY.
- **Settings**: the pages begin at column 420 + the height of the tab bar (`0x5f7292`).
- **Scripts** may be UTF-8, may have the header `VER-1.00` and may number their functions past 255 (266 in Girls Frantic Clan). A script
  is also named without its ending.
- **Tables for scripts** (`0x426`-`0x429`, `0x830`): a script opens any `.dat` file, as it is in the archive, and reads its cells and
  its count of rows. Girls Frantic Clan keeps its whole game in them.
- **Planes** (`0x5a2` chooses, `0x5a3` deletes, `0x5a4` / `0x5a5` show and hide, `0x5a6` moves, `0x5a8` tells the current one; addresses of
  Parfait Remake): the background, stands, layers and groups made while a plane is chosen are that plane's, and so are a scroll and "all"
  (-1) in a call. The planes are drawn in the order of their numbers (`0x628950`), each on a surface of its own. A layer with flag `0x2000` is
  not drawn (group `0x80`, `0x630580`): it is the shape its plane is cut to, `picture x (1 - shape) + plane x shape`, black where the plane is
  empty. A plane's place moves its sprites except those with flag `0x800` or `0x80` (`0x61d46a`); `0x88` keeps one from the scroll, `0x90`
  from the shake. In a scene the numbers of plane n's sprites begin at n x 1,000,000 (`kPlaneStep`). Planes from 100 on hold what lies over
  everything and are drawn as layers of plane 0.
- **Amaekata wa Kanojo Nari ni** is the oldest of them: one `Interface.spm` (and `KeyboardButton.spm`) for all of the interface, whose
  animations are numbered through, and 22 fonts of four columns where Parfait Remake has 23 of eight; number 12 is the one more.
- **Translations in GBK**: the Chinese copy has scripts and tables in GBK beside file names in Shift-JIS, in one file. A file counts as GBK when
  its text reads as that and not as Shift-JIS; in it a string that reads as plain Shift-JIS stays so (`TextEncoding`).
- **Patches**: a script that cannot be read in the archive that comes first (`UpdateN.pac`) is taken from `Script.pac`.
- **`0x467 ExitSelectButton(value)`** ends the wait for a button from inside the function called for it.
- **`0x569`** tells whether a layer is a button that can be pressed, **`0x584` / `0x9ce`** the frame an animation has reached and how
  many it has.
- **A jump keeps the calls** (`0x63e640`, `0x63e6c0`): only `CallFile` (`0x63e7c0`), `CallLocal` and `Return` (`0x63eb20`) touch the depth. Girls
  Frantic Clan calls a chapter from `01GamePhase.bin`; the chapter ends with a jump to `adv.bin`, and the `Return` there goes back.
- **Text objects** (`0x540`: layer, font, text, place, colour) are drawn with the engine's bitmap fonts (`fnt_font.cpp`). A `.fnt` is `FNT\0`, the
  cell's size (after `DATA VER-`, a version and the font's name in the newer ones), a packed table with each glyph's place, size and offset, and the
  glyphs as brightness and alpha, their dark edge drawn in, in the order of Shift-JIS, 189 for each first byte.
- **Mirrored parts**: a part of an `.spm` frame with `0x10000000` / `0x20000000` in its flag is mirrored in its own place.
- A scroll or a zoom that takes no time and one that takes time after it, in the same step: the second begins where the first put it.

### Editions sold one part at a time (2013-2016) and SPARK! (`GameProfile::engine_builtins`)

Read from each edition's `main.bin` (the engine; base `0x400000`) and data. SPARK!'s `.exe` is A-5's engine, address for address.

| Edition | Engine built | Builtins: dispatcher, cases, table | Opcodes | `System.dat` | Archives |
|---|---|---|---|---|---|
| A-1 | 2013-01-10 | `0x582ed8`, 441, `0x58e6c4` | 67, Majikoi S's | 753 columns | `Script.pac`, `System.pac` ... |
| A-2 | 2013-06-18 | `0x584804`, 443, `0x59006c` | 67 | 694 columns | `Script2.pac` ... |
| A-3 | 2014-01-23 | `0x586d14`, 445, `0x592600` | 67 | 707 columns | `Script3.pac` ... |
| A-4 | 2014-10-20 | `0x49c146`, 449, `0x4a6f14` | 69, the 2016 ones | 707 columns | `Script4.pac` ... |
| A-5, SPARK!, 2016 bundle | 2015-11-24 | `0x49cd06`, 451, `0x4a7b50` | 69 | 707 columns | `Script5.pac` / `Script.pac` / the bundle's |

- **Builtin ids**: each engine only added some, which moved the ids after them up. Added (in the newer engine's numbers): A-2 `0x026`,
  `0x06f`; A-3 `0x04c`, `0x04d`; A-4 `0x00b..0x00e`; A-5 `0x175`, `0x176`. `ScriptProgram::load` applies the ones an edition lacks, in that
  order, so the VM sees 2016 numbers only. Ids with bit 15 (a script's own functions) stay.
- **Which engine**: A-1 and A-2 by the columns, A-3 by its opcodes (64, never 67 / 68; from A-4 on the other way round), A-4 by its id
  with the system data in `Config.pac` (the bundle's A-4 has `まじこいＡ－４.pac` and the 2016 numbers).
- **Columns** (`majikoi_a_columns` turns both into the 707 below; every value the editions share is the same): A-2 lacks 25..36 and 69.
  A-1 is A-2 without 1..4 (its id is in column 1) and without 194 (`PackList.dat`); its 32 archives (name, kind) stand in columns
  81..144, as in Majikoi S.
- **Archives**: `PackList.dat` of A-3 to A-5 has 60 rows, `System5, System4 .. System2, System` and so on for each kind, A-2's 30, SPARK!'s 20;
  the first archive that has a file wins.
- SPARK!'s id is `MAJIKOI_BS`.
- **`0x029 FileCrc(file, kind)`** (2016 id; A-3 `0x582aa0`, `EXE A-1 0x4b7f80`): CRC-32 of a file, 0 when it is missing. Kind 0: in the
  archives, 1: in the game folder, 2 / 3: in `Save\` / `ScreenShot\`.
- **`0x02a ProgramFile(n)`** (A-3 `0x582980`, `EXE A-1 0x4b8230`): 0 = the running engine's own file name, 1..4 = `System.dat`'s column n
  (`StartUpTool.exe`, `Filechk.exe`, `AutoUpdate.exe`, `Uninstall.exe`).
- **`0x00b CodeCrc(first, last, start, max size)`** (A-5 `0x4ca230`), **`0x00c CodeSize(first, last)`** (`0x4c9450`), **`0x00d CodeByte(n, offset)`**
  (`0x4c9490`), **`0x00e CrcTable(n)`** (`0x4c9660`): the engine keeps a list of a few of its own functions (A-4 3, A-5 10), and these
  read their code. `ProgramCode` (`program_code.cpp`) reads the same bytes from the folder's `main.bin` (`GameFiles` finds it).
- System.bin #0 compares files with numbers in the script and quits with ファイルが破損しています when one differs: A-1 `StartUpTool.exe` and
  `まじこいＡ－１.exe`, A-2 `StartUpTool.exe` and `main.bin`, A-3 to A-5 `Config.pac` as well. The scenes of A-1 to A-3 start with the same
  check, those of A-4 and A-5 with one of the engine's code.
  `GameFiles` (`game_files.cpp`) reads those names and numbers out of System.bin; when a file is not there under its name, the `.exe` or
  `.bin` of the folder with that number is taken for it.
- **`0x11a GetStandCharId(row)`** (`EXE A-1 0x4c4c40`; Majikoi S `0x10e`, `0x545820`) takes a `Stand.dat` row, not a stand slot: records
  of 100 bytes (S 0x5c), the first number, -1 outside the table. A-3's `h1_0728_0.bin`, SPARK! and
  Majikoi S call it.
- The script archives also hold leftovers from the making (A-3: 50 of 144, some in another numbering) that nothing starts.

**Cut scripts (`DATA`, the A-1 English patch's `Update3.pac`)**: 34 of its 86 scripts end one byte before the end of the last int
variable's name; the string variables' names and the function table are gone. In the game's own copies of the 34 no function has
a parameter, so nothing is missed without the table (`parse_majikoi_s_chunk`, `may_be_cut`).

### 707-column `System.dat` map (`EXE A-1 0x6769b0..0x677d2c`)

Detected by `columns() == 707 && is_string(5) && col[5].rfind("MAJIKOI_A", 0) == 0` (`sysdat_a1_refs.txt`). Relative to Majikoi S's 740-column `System.dat`, Majikoi A externalizes the 64-column inline archive table (`S[73..136]`) into `PackList.dat` and shifts remaining blocks piecewise:

| A columns | S columns | Shift (`A - S`) | Contents (`EXE A-1`) |
|---|---|---|---|
| `0..4` | `0` (+4 new) | — | Five tool exe names: `0` `まじこいＡ－n.exe` (`0x48b516`), `1` `StartUpTool.exe`, `2` `Filechk.exe`, `3` `AutoUpdate.exe` (`0x470e32`), `4` `Uninstall.exe` |
| `5..24` | `1..20` | `+4` | `5`: `MAJIKOI_A<n>` (`0x488a46`), `6`: `真剣で私に恋しなさい！Ａ－<n>` (`0x471a8c`), `7`: `1.00` (`0x42607b`), `8`: disc volume label (`0x4718cb`), `9`: disc message (`0x471aaa`), `10`: `みなとそふと\真剣で私に恋しなさい！Ａ－<n>\` (`0x472936`), `19..20`: auto-update prompts (`0x470d40`, `0x428910`), `21..22`: `PanicMode.bmp` / `無題 - メモ帳` (`0x475030`), `23`: debug flag `0` (`0x480538`), `24`: ASCII title (`0x44c0b8`, `0x4959f0`) |
| `25..36` | — | A-only | 16-byte product GUID (`25..35`: `16783919, 49286, 13828, 158, 159, 0, 96, 82, 3, 106, 216`, `EXE A-1 0x498ff0`) and product ID (`36`: `1752922444`, 0 code refs); unused by player |
| `37..60` | `21..44` | `+16` | `37`: save-folder location flag `1` (`0x4729bc`), `38..39`: base resolution `800×600` (`0x46a531`), `40..41`: surface cap `1024×1024` (`0x488d13`), `42..57`: 8 window sizes (`320×240` .. `1600×1200`, `-1×-1`×2, `0x45ab70`, `0x488d2b`), `59..60`: `CStand` pivot Y `150, 600` (`0x4abf5b`) |
| `61..68` | — | A-only | `CStand` eye-blink & `CLipsynch` defaults (`EXE A-1 0x4aa980, 0x4ab580, 0x4ac4a0, 0x4aaee0`): `61..62` blink interval min/max `75, 300` (`1/100 s`), `63` blink step `10`, `64` double-blink pause `20`, `65` double-blink chance `50` (5%), `66` lip-sync amplitude threshold `150` (`983/65536`), `67` lip-sync step `8`, `68` end margin `20` |
| `69` | — | A-only | Automatic `CStand` expression sync on `@h`/`@H` face codes (`0` = disabled, `EXE A-1 0x4740a0, 0x4baca0, 0x4baf90, 0x4c5830, 0x4c6430, 0x4e69b0`) |
| `70..97` | `45..72` | `+25` | **12 camera defaults** (`70..81`, `EXE A-1 0x46e640, 0x4ca5d0`: scroll `0, 0` incl. `71` scroll Y `0x46e7b0`, scale `100, 100`, center `400, 300`, zoom `100`, eye `400, 150`, rot `0, 0, 0`), 6 `(script, func)` slots (`82..93`: `System.bin` `#0, #1, #2, #3, #4, #11`), `ReplayMode.bin #0` (`94..95`), `EventMode.bin #0` (`96..97`) |
| `98..118` | *(replaces `137..154`)* | — | **21 SYSTEM Config defaults** (`EXE A-1 0x4942e0` at `0x49431e..0x4943f5`): `98` screen mode `2` (`[0x67c510]`, `0x48a3e0`), `99` boot auto-load `0` (`[0x67c514]`, `0x4c2f70`), `100` quick-save bar `1` (`[0x67c518]`, `0x475590`), `101` quick-config/PanicMode `1` (`[0x67c51c]`, `0x474e80`), `102` `NEW` save icon `1` (`[0x67c520]`, `0x4d5b20`), `103` `CHelpChip` `1` (`[0x67c524]`, `0x487e10`), `104` `CInfoMessage` `1` (`[0x67c528]`, `0x488200`), `105` voice gauge `0` (`[0x67c52c]`, `0x4aef30`), `106` auto gauge `0` (`[0x67c530]`, `0x473a60`), `107` `CBgmName` toast `0` (`[0x67c534]`, `0x4af840`, OFF in A vs ON in S), `108` `CLoading` `1` (`[0x67c538]`, `0x48a130`), **`109` blink disable `0`** (`[0x67c6c8]`, `0x4ab580`), **`110` lip-sync disable `0`** (`[0x67c6cc]`, `0x4ab580`), **`111` unfocused window run `1`** (`[0x67c53c]`, `0x4952a0`, Config row `119`), `112` unfocused audio `1` (`[0x67c540]`, `0x488dd0`), `113` fullscreen `ClipCursor` `0` (`[0x67c544]`, `0x48a260`), `114` fullscreen minimize on focus loss `0` (`[0x67c548]`, `0x488dd0`), `115` auto-hide cursor `0` (`[0x67c54c]`, `0x489680`), `116` screensaver block `1` (`[0x67c550]`, `0x46e0c0`), `117` filtered save thumb `1` (`[0x67c554]`, `0x476d70`), `118` lock window resize border `0` (`[0x67c6d0]`, `0x488a00`) |
| `119..171` | `155..207` | `-36` | `119`: default mouse cursor `4` = OS cursor (`[0x67c558]`, `0x494400`, vs `0` in S), backdrop RGB/alpha/interlace (`122..126`), window speed (`129`), confirm & choice auto-save flags (`131..145`), font `"ＭＳ ゴシック"` (`163`, `0x5020d5`), hide-name (`171`) |
| `172` | — | A-only | `CFace` duplicate-stand suppression policy `1` (`EXE A-1 0x4945df, 0x472772, 0x4cfa20`: `-1` always hide face when character's stand is on screen, `2` always show face, `1` controlled by Config row `222` `[0x67c6c4]`, default `1` = show) |
| `173..206` | `208..241` | `-35` | `173`: audio flag `0`, `174..180`: default volumes (`32,24,32,32,32,32,32`), `185`: system voice char `-1` (`[0x67c678]`), key labels `Ｚ,Ｘ,Ｃ,Ｖ`, pad `0..3`, `Ｆ１..Ｆ７`, input functions `1,4,1,4,4,2` (`0x4942e0`) |
| `207..231` | `242..265` (+1) | `-35`..`-34` | **25 `.dat` table names** (`PackList.dat` at `207` followed by S's 24 tables `Visual.dat` .. `WatchFlg.dat`, `EXE A-1 0x48b524..0x48bb9d, 0x50cb30`) |
| `232..242` | `266..276` | `-34` | **11 `.spm` sprite names** (`Interface.spm` .. `CharaModeBG.spm`, `EXE A-1 0x471515, 0x506061..0x50d260`) |
| `243..352` | `277..386` | `-34` | Message window `(0, 436)`, text `(+170, +34)` width `600`, click-wait/read anims, face `(+0, -35)`, name window `(120, 430)`, gauges, confirm anims `18..27` at `(185, 245)`, `CBackLogVoice` (`x = 0`) + `CBackLog` (`x = 135`), `CScrollBar`, control/save/system/auto/skip bars, `352` quick-config bar anim `287` (`0x4ff314`) |
| `353` | — | A-only | Allow `CQuickConfigBar` / PanicMode shortcut (`[0x67c51c]`) while a system menu is open (`1`, `EXE A-1 0x474e80`) |
| `354..696` | `387..729` | `-33` | Extra/sound/slideshow/tab bars, save list & preview (`398` = 40-byte comment `0x4d3a30`), sample lines, config page anims `84..87` (`415..418`), choice metrics, cursors `111..114` (`444..447`), extra grids (`268..286`), 19 RGB UI colours (`546..604`), 4 fade alphas (`605..608`), **22 font groups** (`609..696`) |
| `697..706` | `730..739` | `-33` | `697`: script benchmark/auto-loop mode `0` (`EXE A-1 0x4831f1, 0x4a8b19, 0x4cb353, 0x4e1b60..0x4e1e65`), `698..703`: missing-asset error log selectors (`698` CG `1` `0x4ad444, 0x4fc8ab`; `699` stand `1` `0x4ab95d`; `700` unused `1`; `701` BGM `1` `0x499841`; `702` SE/loop-voice `1` `0x49a96b, 0x4a9c77`; `703` voice `0` `0x4af083`), `704`: unused `3` (0 refs), **`705` = `voice_switch_count`** (`59, 67, 69, 61, 63`, `0x455cea`), **`706` = `default_save_font_color`** (`120`, `0x4ce604`) |

- **`Interface.spm` animation shift (`DATA`)**: `System.pac/Interface.spm` has **509 animations** (`525` frames, `63` images, vs S's 437 animations). Animations `0..244` match Majikoi S 1-for-1; Majikoi A inserts **12 window-size radio button animations at `245..256`**, shifting every animation ID `>= 245` by **`+12`** (quick-config bar `275 -> 287`, cursors `256..259 -> 268..271`, voice play/stop icons `376..377 -> 388..389`).
- **Cross-part differences (`DATA`)**: across all 707 columns of A-1..A-5, **699 columns are byte-identical**; only **8 columns** vary per part (`0` exe name, `5`/`8` ID `MAJIKOI_A1..5`, `6` title, `9` disc prompt, `10` registry/save company path, `24` a 20-digit string, and `705` `voice_switch_count` = `59, 67, 69, 61, 63`).

### Script container, opcodes, and 181 builtins (`EXE A-1`)

- **Container & opcodes (`DATA` + `EXE A-1 0x591270`)**: `Script::parse_majikoi_s` loads **492/492** `.bin` scripts across `Script1..5.pac` (`62,487,669` main codes, `0` parse failures). Opcodes above 59 that occur in scripts are **`63, 65, 66, 67, 68`** (Majikoi S's `61, 63..66` shifted by `+2`), while `47` and `58` shift `48..57` (`AddVar..ShlVar`) by `+1`; see "VM opcodes from the exe" below.
- **Builtin ID map (`EXE A-1 0x49cc50`)**: scripts call **181 unique builtin IDs** (`0x000..0x1c2`; `1,488,222` total call sites across A-1..A-5), **181/181** verified and handled (`0` unhandled builtins). Of these, `162` align piecewise onto Majikoi S with 100% identical arity (`+0` on `0x000..0x009`, `+4` on `0x010..0x027`, `+6` on `0x03b..0x048`, `+8` on `0x052..0x072`, `+9` on `0x076`, `+11` on `0x084..0x107`, `+12` on `0x10a..0x174`, `+14` on `0x177..0x17b`, `+21` on `0x192..0x1ac`, `+22` on `0x1ba..0x1c2`), and `19` are not called in Majikoi S:
  - **148 initial builtins** in `games/majikoi_a/script_vm_majikoi_a.cpp`: `147` S-aligned entries forwarding through `kMajikoiAIdMap[]` to `ScriptVm::call_builtin_majikoi_s`, plus **`0x19d GetCurrentBgm() -> row|-1`** (6,912 story BGM macro sites `if (row != 0x19d()) { StopBgm; PlayBgmEx; }`).
  - **33 builtins verified from `EXE A-1` and implemented** (see "Executables from memory dumps" below): 18 IDs not called in S (`0x007, 0x008`, `0x050, 0x051`, `0x075`, `0x13c`, `0x145, 0x149`, 9 `Sakura.spm` particle ops in `0x17a..0x187`, `0x19a`) and 15 S-matched IDs (`0x010..0x012`, `0x01d`, `0x03b`, `0x0c1..0x0c6`, `0x0ce..0x0cf`, `0x0d1`, `0x144`).

### Executables from memory dumps (`EXE`, A-1, A-2, A-4, A-5)

Images rebuilt with `tools/re/mdmp_extract.py` from the user's dumps (`まじこいＡ－１/２/４/５.DMP`; 50/50 random pages byte-identical to each dump, 284/284 imports resolved). Ghidra project `majikoi_a` holds A-1.
- **The five parts run one program.** The game code (`.text`, `0x401000..0x5f3fff`, 2,043,904 B) is byte-identical across A-1, A-2, A-4 and A-5; `.rdata` differs only in the import address table (`0x5f4000..0x5f44ab`, DLL addresses of each run). A-3's exe has the same timestamp and version (1.3.1.2). Everything per part lives in the data (`まじこいＡ－n.pac`, `Script<n>.pac`, `Voice<n>.pac`): per-part `Button.dat` (457..477 rows; the trailing rows shift with the CG grid), `Char.dat`, `FontColor.dat`, `CGMode` / `EventMode` / `MusicMode` / `ReplayMode.dat`, `System.dat` (8 columns). Code must take row numbers from the tables, never from one part.
- **VM opcodes from the exe** (`EXE A-1 0x591270`, 69-case switch `0x591436`, table `0x5920f8`, case by case against Majikoi S's `0x4e5920`):

| A opcode | Does | Majikoi S |
|---|---|---|
| `0..46` | as S | `0..46` |
| `47` | `R0 = (uint32)R1 >> R0` (new; 0 uses in scripts) | — |
| `48..57` | `AddVar` … `ShlVar` (compound assignment) | `47..56` |
| `58` | `var = (uint32)var >> R` (new; 0 uses) | — |
| `59..62` | switch default (nothing) | `57..60` |
| `63..68` | `IntToStr`, `ReturnValue`, `JumpAbs`, `JumpAbsIfZero`, `JumpAbsIfNonZero`, `StrToInt` | `61..66` |

  Scripts use `48` 1,134 times (`AddVar`), `49` 14 times (`SubVar`) and `55` 45 times (`XorVar`, flag toggles in `System.bin`); the data-only build ran them as `SubVar`, `MulVar` and `ShrVar`. `ScriptProgram::load` now maps them (`normalize_opcode`). Case 6 (`Pop` into a register) skips an empty stack where S reports an error.
- **Builtin dispatcher** (`EXE A-1 0x49cc50`, switch `0x49cd06`, 451 cases `0x000..0x1c2`, table `0x4a7b50`): every id has its own handler except `0x00f, 0x02e, 0x02f, 0x0e4, 0x153` (default `0x49ce34`, none called by scripts). All 162 `{A id, S id}` pairs of `kMajikoiAIdMap` read the same number of arguments and agree on returning a value (`ref code` check against S's `0x570b70`).
- **Builtins verified from the exe** (engine-variable names read from the dump's `std::string` keys):

| A id | Handler | Does | Player |
|---|---|---|---|
| `0x007` / `0x008` | `0x4c9f30` / `0x4c9f50` | `演出速度変更無効` = 0 / 1 (end / start of the opening, `System.bin #41` / `#40`) | `effect_speed_locked`: HideStand / MoveStand take their time unscaled (S reads the variable there, `0x546150` / `0x548fe0`) |
| `0x010` / `0x011` / `0x012` | `0x4b9b30` / `0x4b9b50` / `0x4b9bd0` | `メニュー表示` = 1; `メニュー表示` = 0 and the bar hides; `セーブ無効` = 0 | S `0x00c` / `0x00d` / `0x00e` |
| `0x01d` | `0x4c2f70` | load the latest save (same body as S `0x50c670`) | S `0x019` |
| `0x03b` | `0x4bb2b0` | cursor object vt+0x10 (as S `0x50c980`) | S `0x035` |
| `0x050` / `0x051` | `0x508190` / `0x4b1fc0` | place of the playing entry (1-based; or `count` when playing an unlisted event) / number of entries in the Event Mode play list (`[0x67ca2c]`, toggled on middle-click at `0x5091d0`); `EventMode.bin #1` shows `イベントモード終了` when equal | `extras_playlist_index(3)` / `extras_playlist_count(3)` (`0 / 0` when playlist is empty; steps through queued events via `0x019(8, -1)`) |
| `0x075` | `0x4b9e40` → `0x49cb80` | returns `[0x6765c8]`, set only while `0x47aac0` silently re-runs the script up to `クイックジャンプID` | 0 (the player restores snapshots) |
| `0x0c1..0x0c6`, `0x0ce`, `0x0cf`, `0x0d1` | `0x4b0a90..0x4b0d60`, `0x4b1120`, `0x4b11c0`, `0x4b12e0` | one screen-effect constructor each in S's order, same arities, wait `0x80` (trail `0xf`, mosaic `0x11`) | S `0x0b6..0x0bb`, `0x0c3`, `0x0c4`, `0x0c6` |
| `0x144` | `0x4bf460` | `ラスタータイプ` = 0, `波振幅 / 波波長 / 波周期`, wait `0x80000` type `0xc` (S `0x589600`) | S `0x138` |
| `0x19a` | `0x4af3f0` | forget `BGM番号`, `CBgm` (RTTI) vt+0x24 (`0x4f6640`): every track stops at once | BGM stop without fade; `0x19d` then returns -1 |

- **Implemented from the exe in Phase B** (used by few scripts):
  - `0x13c(layer, time, speed, queued, wait)` (`0x4be870`, `0x4ebce0`, `0x4ecba0`, `0x4f4440`): `回転速度` = speed × 65536 / 36000, a continuous spin, wait `0x80000` type 6 (15 calls).
  - `0x145(layer, period, amp, speed, axis, fade_time, wait)` (`0x4bf5d0`, `0x4ec010`, `0x5a80b0`): as `0x144` with `ラスタータイプ` = 1 (1 px vertical column slices, 2 calls in `A3/g1_1031_2.bin`).
  - `0x149(layer, count, interval, priority, fade, mode, param %, sx %, sy %, queued, wait)` (`0x4bfb60`, `0x4e9130`, `0x4ed160`, `0x4f33d0`): an afterimage on a layer (`残像間隔`, `残像優先度`, `残像フェード時間`, `残像描画モード` from `{0, 0x10, 0x20, 0x80, 0x100, 0x200, 0x100000}[mode]`, `残像描画パラメータ`, `残像X/Y軸拡大率` × 256 / 100), wait type `0xf` (4 calls).
  - `0x17a..0x187` (`0x4c1ca0..0x4c2dd0`, `CParticle` vtable `0x60623c`, `0x4fcbd0` / `0x4fdf20` / `0x4fdca0`): the `Sakura.spm` particle group (8 calls each to 9 builtins in `A1/c1_0999_0.bin`, `A3/h1_0500_0.bin`).

### `CStand` eye-blink, `CLipsynch`, and `CGFont` (`EXE A-1`)

- **Defaults and hidden Config rows (`0x4942e0`, `0x4cdbf0`)**:
  - `EXE A-1 0x4942e0` initializes `[0x67c6c8]` (blink disable, Config rows `176..177`) from `System.dat` col `109 = 0` and `[0x67c6cc]` (lip-sync disable, Config rows `178..179`) from col `110 = 0`, so **both eye-blink and voice lip-sync are ON by default** in all five parts.
  - In all five parts' `Button.dat`, rows `176..179` carry animation IDs `-1, -1, -1`, which `CConfigMenu` (`0x4cdbf0`) skips creating, so the user cannot toggle them off in Config.
- **`Stand.dat` + `SPM VER-2.00` sub-state lookup (`0x4ab580`, `0x401a40`)**:
  - Each `100`-byte `Stand.dat` record at `[0x677dbc]` holds `+0x00` `char_id`, `+0x3c` `.spm` filename (`Stand.pac/*.spm`), `+0x58` `pose_group` (`col 4`), `+0x5c` `default_eye` (`col 5`, `-1` = none), and `+0x60` `default_mouth` (`col 6`, `-1` = none).
  - `0x401a40` resolves `(pose_group, eye, mouth)` to the picture `animation[pose_group].step[eye].page[mouth]` of the `.spm`.
- **`CStand` automatic eye-blink (`0x4aa980`, `0x4ab580`, `0x4ac4a0`)**:
  - Runs on every active `CStand` while `[0x67c6c8] == 0` and `default_eye == 0`.
  - Waits a random interval between `System.dat` cols `61..62` (`75..300` units → `45..179` frames at 60 Hz via `0x4695f0`), steps through closing/opening eye sub-states every col `63` (`10` units → `6` frames), and with probability `col 65 / 1000` (`50 / 1000 = 5%`) performs a double-blink after col `64` (`20` units → `12` frames).
- **`CLipsynch` (`vtable 0x5fabac`, `0x480cd0..0x480e30`, `0x4aaaf0`, `0x4aaee0`)**:
  - Runs on an active `CStand` while `[0x67c6cc] == 0`, `default_mouth >= 0`, a `CVoice` stream is active (`[0x679528] != 0`), and `Stand.dat.char_id` appears in the engine variable `"ボイスキャラ番号リスト"` (`0x4aaaf0`).
  - Every `0x4695f0(col 67 = 8) = 4` frames (stopping `col 68 = 20` units before the end of the voice buffer), `CStand` (`0x4aaee0`) samples the decoded `CVoice` PCM amplitude (`0x4ae8d0` → `0x58b180`) against `(col 66 << 16) / 10000` (`col 66 = 150` → `983 / 65536`) to choose the mouth sub-state and spawns a `CLipsynch(stand, mouth_state, target_voice_pos)` (`0x480d80`).
  - `CLipsynch::Update` (`0x480cd0`) polls the live hardware playback cursor `0x4ae800()` each frame and, once it reaches `target_voice_pos`, writes `*(stand + 0x2880) = mouth_state` (`0x480d20`) and destroys itself (`0x480de0`).
  - **Majikoi A does not use either:** all 30,838 `Stand.dat` rows of every part have `-1` in cols 5 and 6 (blinking needs an eye of exactly 0, lip-sync a mouth >= 0), and the stands' `.spm` hold one step and one page an animation. The picture a stand shows is `animation[col 4].step[eye].page[mouth]` (`0x401a40`); the u32 before the animation count of `SPM VER-2.00` is the page count (1 in every file seen), which `SpmFile::parse` reads past. Nothing to draw, so the player has neither.
- **`CGFont` (`vtable 0x63142c`) and `CGFontManager` (`vtable 0x631434`, `0x5aac50..0x5aafa0`, `0x573130`, `0x572ec0`, `0x4f5140`)**:
  - `CGFontManager` (`0x5aac50`, `Get` `0x5aafa0`, `Clear` `0x5aaa90`) is a thread-safe (`CCriticalSection` at `+4`) red-black-tree cache of `CGFont` objects (`0x41a3b0`, `Open` `0x573130`, `Parse` `0x572ec0`) wrapped in `std::shared_ptr` by `0x4f5140`.
  - `CGFont::Parse` (`0x572ec0`) reads `"FNT\0"` bitmap font files (`glyph_w` at `+0x28`, `glyph_h` at `+0x2c`, a `12`-byte-per-glyph file-offset directory at `+0x04..+0x0c`, and a `16`-byte-per-glyph surface cache vector at `+0x14..+0x1c`).
  - **Unused by Majikoi A data (`DATA`)**: none of the 23 `.pac` archives in `真剣で私に恋しなさい！Ａ` contain any `.fnt` file (`0` matches). All dialogue and UI strings continue to render through Win32 GDI `CFont` (`System.dat` col `163 = "ＭＳ ゴシック"`, `CString` `0x4e41d0` / `0x4e2160`, 22 font size groups `cols 609..696`), unchanged from Majikoi S.

### Config, Saves, UI screens, and Extras (`EXE A-1`)

- **`CConfigMenu` (`0x4cdbf0`) and `Button.dat` page heights (`0x44fa60`)**:
  - `Button.dat` has `457 / 473 / 477 / 461 / 465` rows across A-1..A-5 (`275 + 4 * 15 FontColor + 2 * col_705 + 4 SystemVoice`).
  - Relative to Majikoi S (`88..260`), A shifts fixed Config rows `+8` on `99..118` (`8` window-size radios `91..98` `[0x67bf68]`, where `92..96` use anims `247..256` and `91, 97, 98` carry `-1`), `+9` on `120..175` (row `119` `[0x67c53c]` unfocused window execution), `+13` on `180..221` (rows `176..179` `[0x67c6c8]` blink / `[0x67c6cc]` lip-sync, `-1` anims), and `+14` on `223..274` (row `222` `[0x67c6c4]` + `System.dat` col `172 = 1`: hides `CFace` when an active `CStand` shares `Stand.dat[row].col[0]`, `EXE A-1 0x4cfa20, 0x472772`).
  - After the `15 × 4` `FontColor.dat` rows (`275..334`, 5-column `[name, masked_name, R, G, B]`) come two runs of `col 705` voice rows on `SOUND`: the named voice switches (`[0x676960 + 4*sw]`) and a second `col 705` run (`[0x676648]`, `0x44fa60:8645-8656`, `0x4cdbf0:10533-10550`) of `"？？？"` masked-name switches at identical `(X, Y)` for unmet characters (`0x474f00(sw) == 0`), followed by `2 × 2` `SystemVoice.dat` rows (`[0x677dec] -> [0x67c678]`, out-of-range anims `509..510`), `0` `Mascot.dat` rows (`[0x677e0c] -> [0x676950]`), and `4` `ButtonEx.dat` rows (`flag 2` default `1` on `SYSTEM` page `0`, `flag 4` default `0` on `MESSAGE` page `1`).
- **Per-part saves (`CSaveData` `0x476900, 0x47b060, 0x47dff0, 0x47e260`, `Config.dat` `0x494980`)**:
  - Matches Majikoi S's `Save\Save%03d.dat` (`99` user slots + `20` autosaves `100..119`, `col 706 = 120` narrator colour) and `Save\Config.dat` (`magic 0x6e`, `col 6` title, `col 705` voice flags, `15 × 3` `FontColor`), stored per part under `<save_root>/MAJIKOI_A1..A5`.
- **UI screens, Replay/Event parameter binding, and Event Mode playlist (`0x4d4900, 0x4db0a0, 0x4cd3c0, 0x50c8d0, 0x4a8fdf, 0x5091d0`)**:
  - `CSaveMenu` (`0x4d4900`), split `CBackLogVoice` + `CBackLog` (`0x4db0a0`), `CCheckWindow` (`0x4cd3c0`), 11 of 12 `C*Bar` classes (`0x4fe690..0x501a70`; `CQuickConfigBar` `rows 46..55`, anim `287` at `col 352` remains unimplemented as in Majikoi S), and `CExtraMode` (`0x50c8d0`, reading dynamic per-part `CGMode` / `MusicMode` / `ReplayMode` / `EventMode.dat`; `CharaMode.dat` has `0` rows) share Majikoi S's layouts via `ui_number` / `ui_text` / `ui_button_row`.
  - Launching Replay or Event Mode (`0x4a8fdf..0x4a9044` -> `0x58eec0`) starts `ReplayMode.bin #0` (`cols 94..95`) or `EventMode.bin #0` (`cols 96..97`) with `table[entry][0]` bound directly to `function_params[0][0]` (`var[44]` in A, `var[297]` in S) without wiping VM globals.
  - Middle-clicking entries in Event Mode toggles `CPlayList` (`0x5091d0`, `[0x67ca28]`, count `[0x67ca2c]`, iterator `[0x67ca34]`), queried by `0x050` (`0x508190`) and `0x051` (`0x4b1fc0`) so `EventMode.bin #1` chains all queued events through `0x019(8, -1)` before showing `イベントモード終了` and returning to Event Mode.

### Headless sweeps & standalone tutorial loops (`DATA`)

All five parts boot cleanly from `System.bin #0` through the title screen (`base1.png`, `TitleMenu_0..5.png`) and route selection into route dialogue, and complete `-Waits 50000` sweeps across all **1,463** scenes (`A-1: 296/296`, `A-2: 290/290`, `A-3: 257/257`, `A-4: 152/164`, `A-5: 445/456`).
Every one of the **23** `out of waits` scenes is a standalone tutorial replay loop in `x4_0000_0.bin` (12 scenes) and `x5_0000_0.bin` (11 scenes):
- In real play, `System.bin` calls `x<n>_0000_0.bin` via `CallFile` (`0x046`), so `ReturnCall` (`0x048`) pops `calls_` back to `System.bin`. In standalone scene sweeps (`calls_` empty), `ScriptVm::return_from_function()` steps to the next `FuncStart` (`op 27`) in the file.
- In `x1_0000_0.bin` (`#100, #101` at EOF) and `x2..x3_0000_0.bin` (`JumpLocal 102` to `#102` at EOF), Choice `0` reaches EOF and ends (`0` loops).
- In **`x4_0000_0.bin` (`#1, #200, #2, #3, #4, #5, #6, #7, #17, #18, #19, #201`)**, the tutorial body `#200` (`@12627..44073`) sits *before* `#2` (`@44074`) and ends with `44072: ReturnCall(0x048)`, stepping into `#2 -> JumpLocal(99) -> #99 (@139194 RunChoice 0="聞いていく") -> #101 -> 139324: JumpLocal(200)` (52 waits/cycle; `#7` enters `#200` via `#301`, `#18` advances to `#19 -> #99`, `#201` advances to `#99`).
- In **`x5_0000_0.bin` (`#1, #101, #2, #3, #4, #5, #6, #7, #17, #18, #19`; tail scenes `#93, #94, #102` end cleanly)**, the tutorial body `#101` (`@6309..24924`) sits *before* `#2` (`@24925`) and ends with `24923: ReturnCall(0x048)`, stepping into `#2 (@30818 RunChoice 0="聞いていく") -> #21 -> 30948: JumpLocal(101)` (39 waits/cycle; `#3..#7, #17` enter `#101` via `#31..#81`, `#18` advances to `#19`, `#19` enters `#101` via `#91` on `0="サービスをうけいていく"`).

### Media and `Launcher.dat` (`DATA` / static `EXE Launcher.exe`)

- **Media & archives (`DATA`)**:
  - `Effect.pac` `.mpg` (`nexas_tools movie --entry`): **26/26** clips decode cleanly (`800×600`, `30.000 fps`, `6,227` frames total; 15 with `44100 Hz × 2` stereo audio including the 130.0 s `京大勝利.mpg` ending movie, 11 silent battle/eyecatch clips).
  - `Effect.pac` `.nmv` (`nexas_tools nmvcheck`): **434/434** files (**12,191/12,191** frames, `0` failed) across the same 4 `(flag, bpp)` variants as Majikoi S: `(0, 4)` × 12, `(3, 3)` × 119, `(3, 4)` × 227, `(4, 4)` × 76.
  - Audio (`nexas_tools oggcheck`): **57,066/57,066** `.ogg` files decode with `0` granule mismatches (`Bgm.pac` 95, `Se.pac` 761, `Voice1..5.pac` `12,055 + 11,656 + 10,448 + 9,333 + 12,718 = 56,210`; `14.9–20.9` hours per part).
- **`Launcher.dat` (`485,669 B`, `EXE Launcher.exe 0x414b60, 0x416a60, 0x416e76, 0x4174ef`)**:
  - Custom 2-entry obfuscated archive (`u32 count ^ 0x26aca46e = 2`, followed by two 21-byte CRC-64 directory records and 8 zero bytes, with payloads block-XORed by the ASCII entry path):
    1. `Launcher/Launcher.csv` (`offset 54`, `706 B`, CP932): configures a `480×540` launcher window (`d3dx9_35.dll`), 5 launch buttons (`まじこいＡ－１..５.exe`), 5 per-part config buttons (`StartUpTool.exe -p まじこいＡ－１..５`), `readme.txt`, `Filechk.exe`, `Uninstall.exe`, and `終了`.
    2. `Launcher/Setup.png` (`offset 760`, `484,909 B`, `470×470` 8-bit RGB): single composite banner image for the launcher window (each `まじこいＡ－n.exe` carries its own distinct per-part `.rsrc` icon, which the OpenNeXAS library already uses).

## Fossette (`Fossette.exe`, 2006-12-26)

- **Builtins**: 231 (`0x41f58f`, table `0x420bd8`) against Aozora's 206 (`0x42089e`), in the same order. `fossette_builtin` gives
  Aozora's number; what Aozora has not becomes `0x800` + the number and is in `script_vm_fossette.cpp`. `0x005`-`0x009` open CG,
  music, replay, event and character mode; `0x0ca` is the voices' volume for the lines that follow, `0x0b7` the text's place without
  a window, `0x0cb` goes on when the message has shown for so many frames.
- **System.dat**: one record of 4300 bytes. Its numbers from `0x9b0` on are those of Majikoi's columns 114 to 497 without the ones
  it has not (`fossette_system`, stretch by stretch); 28 names of 64 bytes from `0x2b0`, of which `0x770` / `0x7b0` / `0x7f0` are the
  sprites of the tracks' names, the events' names and the characters' icons.
- **Tables**: records of a fixed size as Aozora's, without a header: Visual 148, Stand 104, BGM 104, Event 396, Char 40, FontColor
  76, CGMode 64, one number in MusicMode, EventMode and ReplayMode. Button.dat has 152 records in Majikoi's order, some left out.
- **Sprites**: `SPM VER-1.00` is laid out as 2.00 without the table of animations, which is in the `.spc` file of the same name.
- **Stands**: a frame of the sprite for each row (column 4), its `.bmp` body masked by the `.fil` of the same name, the face put on
  the body. Their place is measured from the bottom of the screen.
- **Settings**: rows 200-243 are 11 colours, the voices follow; FontColor.dat has 28 rows.

## Sakaagari Hurricane (`Sakahari.exe`, 2008-09-03)

- **Builtins**: 398 (`0x44d9c8`, table `0x450c3c`) against Majikoi's 405 (`0x43d72d`). Handler by handler they are the same, in the
  same order; Majikoi added `0x02a`, `0x02b`, `0x02d`, `0x04d`, `0x0aa`, `0x170`, `0x171`. The scripts are read with Majikoi's numbers
  (`ScriptProgram::load`), so every number below is Majikoi's.
- **Shorter calls**: AddChoice has no condition, RunChoice no arguments, PlaySystemVoice only the line (the character is the setting's).
- **Script objects** (`0x09e` / `0x09f` / `0x0a0`, `0x443080`, class at `0x554dd4`): (slot, file, function every frame, function now,
  function at the end, 8 arguments). Each has an interpreter and variables of its own; a step runs its function to the end whatever
  it asks to wait for (`0x47afa0` keeps the wait state). `EffectIcon.bin` moves the icons over the characters' heads this way.
- **Sprite groups** (`0x090`-`0x09d`): Majikoi A's `0x17a`-`0x187`, in the same order.
- **Calls** (`0x16d`, `0x16e`): both leave a record (`0x632270`, up to 16), and `0x16f` goes back to the last one, through any plain
  calls (`0x16c`) made since. The map (`AreaSelect.bin`) leaves its endless loop like that. `0x16a` passes eight arguments on.
- **Stands**: `0x129` scales (`0x44c1d0`), `0x12d` rocks between two angles (`0x44c6e0`), `0x124` changes the row at once
  (`0x44bb80`); `0x14b` the row in a slot, `0x150` / `0x151` the slot's place, `0x152` / `0x153` the offset from it.
- **System.dat**: Majikoi's columns, 2 less from 71 on (as BALDR SKY). Column 62 stands before the name of a face's file in the
  message window (`0x45d3c0`), not in the backlog; it is `#` here and in BALDR SKY, whose `#F_*.png` are the large faces.
  Column 131 is the frame behind the face (`0x45d490`, -1 in all of them).
- **Button.dat**: 263 rows. Majikoi's 118 and 119 are missing, and 252-257 choose who speaks in the menus (`SystemVoice.dat`:
  character, the global flag that opens it; nobody at first).
- **A translation beside the game**: its exe is the game's with other archive names written over the old ones (`School` for
  `Config`, `PileUp` for `Update`; Fossette's has `FARMER` for `Update`). `GameProfile::copy_archives` compares the two exes at the
  places where those names stand.

## Platinum (`Platinum.exe`, 2001)

Before Parfait: 56 builtins (`0x40eb6e`, table `0x40f7c8`), and no `System.dat`, `Config.dat` or `Button.dat`. Known by `Table.pac` with
a `ScriptInfo.dat`. The core reads it as `Generation::Parfait` with parts of its own in `src/games/platinum/`.

- **Scripts** (`parse_platinum_script`): 16 bytes (0, 0, number of functions, bytes of code), where each function starts in the code
  (-1: none), the code. An instruction is a 16-bit opcode and a 32-bit value; a text (`0x0b`) has its length there and its bytes
  behind it, a number is `0x0c`. It is a machine with a stack: `0x05` jump, `0x06` jump if zero, `0x15` add, `0x1b`-`0x20` compare (<, <=, >, >=, ==, !=),
  `0x21` and, `0x24` or, `0x400` + n the builtin n with so many arguments. The parser turns them into the other games' opcodes.
  `platinum_front_script` stands for what the exe does before the title: the maker's name and `Opening.mpg`.
- **Builtins**: `0x00` date, `0x01` / `0x02` snow, `0x08` / `0x0a` an object of an `.ani` with a movement, `0x0f` / `0x10` flags, `0x11`
  opens a replay, `0x12` background by file, `0x14`-`0x1b` fades (even ones open, odd ones close; 8 or 2 of 256 a frame), `0x1c` /
  `0x1d` light and half dark, `0x1e` / `0x1f` cross fade, `0x20` / `0x21` the curtain with `BoxFade.bmp`, `0x22` / `0x23` 48 tiles
  (`0x40c570`), `0x24` shake, `0x25`-`0x27` stands, `0x28` / `0x29` window, `0x2a` message, `0x2b` a speaker's name, `0x2c` choice of
  two, `0x2e` / `0x2f` go to a script or a function for good, `0x30`-`0x33` sound, `0x34`-`0x37` music. Flag 237 shows the date, 236
  lets the snow start lower.
- **Tables** (`platinum_table`): the game names pictures by file, so `Visual.dat` and `Stand.dat` are made from the archives' lists;
  `CGInfo.dat`, `BGMInfo.dat` and `SceneInfo.dat` have cells of fixed size.
- **Fonts** (`Font.pac`, `0x41a870`): width of a one-byte letter at 36, height at 40, from 48 on the glyphs' places: 256 for one byte,
  8192 for the first bytes `0x80`-`0x9f`, 8192 for `0xe0`-`0xff`; then the glyphs, 2 bits a pixel, lowest bits and lowest row first:
  3 is the letter, 1 and 2 its edge, 2 its shadow too.
- **Windows** (`WindowChip.bmp`): eight frames; magenta is the player's colour with the player's opacity, black is clear. Letters and
  windows are pictures of the archive `@platinum`, made as they are asked for (`Engine::platinum_picture`).
- **Pictures**: black is clear in every `.ani`. A stand has its place in its own picture; slot 1 is 160 px to the left, 2 to the right.

## BALDR FORCE EXE (`BaldrForce.exe`, 2003)

211 builtins (switch at `0x465482`). Known by `Table.pac` with `ChapterFlowInfo.dat` and `FlowInfo.dat`. Read as `Generation::Parfait` with
parts of its own in `src/games/force/`; the parser of the scripts is Platinum's (`parse_platinum_script`), with `0x07` jump if not zero,
`0x0d` a local, `0x0f` assign, `0x10` / `0x11` / `0x14` subtract, multiply, divide.

- **Archives**: a file is looked for in `Exe.pac` first, then in `Update.pac`, then in its own archive.
- **The game around the story** is in `Title.bin`: #1 shows the title (`0x02`) and goes by its answer in flag 63, #2 the scenes, #4 a
  game that is over, #5 the credits. `0x05` opens `ReplayNN.bin`, `0x06` ends it. `0x18` is a question, `0x19` offers to save between
  chapters; such a save goes on behind the call.
- **Windows**: `0x4d`-`0x50` boxes by number (a frame and a ground, a ground, nothing, nothing with centred rows), `0x53` a message in one
  of them, `0x57` the name of a speaker, `0x58`-`0x5b` a choice, `0x51` / `0x5d` / `0x52` the box for things found.
- **Texts**: `@r` letters with others over them, `@s` size, `@m` speed (4, 2, 1, 1/2 frames a letter, at once), `@v` voice, `@f` the face:
  its first digit and its last two name the picture beside the text, all of it the stand's `.ani`.
- **Pictures**: `0x2c` a row of `VisualInfo.dat`, `0x2e`-`0x3a` fades (black, white, half dark, curtain, lozenges, hexagons), `0x3c`
  cross fade, `0x3d`-`0x3f` shakes, `0x47`-`0x4c` stands, `0x40`-`0x46` heartbeat, into the net, out of it, thrown out, a chapter's name, its
  end, a download, `0x79`-`0x82` pictures of the credits.
- **The army's database** (`0x470a60`): `0x0f` opens the terminal, `0x15`-`0x17` ask for the key, `0x14` the level (how many of a row's
  pages may be read; 5 opens the sixth entry, 6 and more show another's pictures), `0x10` the list (100 is the way out), `0x11` waits for
  a choice and shows its pages, `0x13` gives it. `DatabaseInfo.dat` has rows of 4116 bytes: face, name, four pages of 1024.
- **The net** (`0x83`-`0xd0`, `src/games/force/fight*.cpp`), 30 steps a second:
  - `0x84` goes in, `0x85` out; `0x98` loads a map of `Bmp/Map` (a ground of 16 x 16 tiles, walls and floors, eight areas, sixteen
    places to come from, things), `0xa2` moves its doors by a table of the exe. `0xa4` / `0xa7` set up machines (0-79 at `0x4cac80`),
    slot 0 is the player.
  - What is acted waits in a queue for each machine (`0xba` goes, `0xbb` turns, `0xbc` attacks, `0xbd` an animation, `0xbe`-`0xc1`
    dies, comes and goes); `0xc2` begins them all, `0xc3` waits. Nothing is in a machine's way meanwhile.
  - `0x9a`-`0xa0` where the picture is, how near, how fast it moves and whom it follows.
  - `0xca` / `0xcd` enemies that come one after another, `0xce` / `0xcf` the ends (0 time, 1 life in per cent, 2 beaten, 3 dying,
    4 gone), `0x87` fights. A fight is over 40 steps after the last enemy; `0xd0` is then -1, or the end that was reached.
  - `0x8f`-`0x93` effects that come again and again, at a place or with a machine.
- **Files of a machine**: `Bmp/Meka/NAME.spr` (packed: pictures, frames of pieces with 32 boxes, 512 animations; box 0 the body, 4 its
  height, 13 its feet), `Dat/Waza/NAME.waz` (attacks: blocks of 396 bytes with steps of 48), `Dat/Cpu/NAME.cpu` (moves, rows of attacks,
  answers), `Dat/BatVoice/NAME.dat`. Shots are `Dat/Waza/Tama.dat` with `Bmp/Effect/Effect.spr`. In the pictures the last colour of
  the palette is clear.
- **A machine** has 2080 points of life in each of its bars, heat up to 130 (then it cools, and attacks need it to), and 10000 for the
  force crash. Six vectors move it: its own way, its weight, thrown back, its attack, pushed, the search dash. Whoever beats an enemy
  gets life back a little at a time.
- **Weapons** (`arms.*`, `force_equipment.cpp`; the screen is `0x47adc0`). `0x0c` is the menu before a fight, `0x1e` says that what was
  being made is there. 24 bytes for each row of the player's `.waz` from `0x7ca0fc`: state (1 unknown, 2 can be made, 5 had), level,
  uses, practice, points, relief; weapon n has the rows 3n to 3n + 2, one for each level, the force crashes are 192 to 212. Ten sets
  of thirteen are at `0x7c9ff2`: near, far, with the search dash and with the dash for A, B and C, then the crash.
  - A use gives points by what the attack is worth and by the combo (less the more often it is used), and practice, 10 at first and
    one less each time. After a fight a nineteenth of the damage is added and half of it all is kept; 10000 points are a level.
    Uses also take away heat, down to a third of it (`0x44dae0`). `0x44dd90` opens a weapon when others have practice enough.
  - The crashes are found: items 29 to 49 of `ItemInfo.dat`. What a weapon does is told in `EquipmentInfo.dat`, rows of 240 bytes: 63
    weapons, an empty one, the crashes.
  - What it does is shown on the map `09_01_00` (`0x42ee40`), on machine 14: words `+0x34` and `+0x38` of the attack are how far off and
    how high that one is.
  - Practice (`0x42f3f0`, `force_practice.cpp`) is on that map too. The other machine has seven bars and never dies; when the player's
    heat is back at 0 it is whole again and the force crash is ready. `0x452510` draws the table: hits and damage of each slot since the
    combo began, 100 for a bar of life.
- **The machines that were met** (`0x427260`, a card `0x428660`; `force_information.cpp`): 24 bytes each from `0x7cbd1c`: met (`0xa4` loads
  it), its name known (its gauge was there), its pilot known (`0x8a`), how often it was fought. The table of the machines has 532 bytes
  each from `0x4cacac`, their names from `0x4caba8`; `+0x104` the face of the pilot, `+0x106` what it is, `+0x10d` the distance it likes,
  `+0x10e` after how many fights the comment is told, twice as many the life, three times the armour, four times the defence (the first
  numbers of its `.cpu`). The comments are a table the code puts on its stack. For "UNKNOWN" the program takes the wrong part of
  `Parts.grp` (a name was put there later); here it is the right one.
- **Small letters**: `Dat/Fnt10x10.fnt`, `Fnt12x12.fnt` (`0x414ed0`): "FNT", width and height, then packed as the sprites are: 160
  letters of one byte, the others by ranges of Shift-JIS (`0x4155d0`), one bit a point.
- **A lost fight** ends in `Title.bin` #4, whose `0x0e` is the menu with `GameOver.ani` over it (`0x484f00`, kind 4): the fight again
  (slot 998 in the game, written by `0x87`), the menu before it (slot 997, written by `0x0c` and whenever that menu changes something),
  load, title. Here both are kept in memory (`Engine::fight_net_again`, `dive_again`), without what the lost fight gave the weapons.
- **Fonts and letters** are Platinum's: `g0612` (letters over others), `g0816`, `g1224`, `g1632`.
