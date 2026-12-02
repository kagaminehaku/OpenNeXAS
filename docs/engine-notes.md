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
| Image effects | switch at 0x422847 → a blit flag for the Direct3D draw 0x5177c0 | 1 darken (0x10), 2 whiten (0x20), 3 sepia and 5-8 grey × colour (0x1000, pixel shader 0x632d14), 4 grey (2, shader 0x632d18), 9 multiply (0x400, diffuse), 10 add (0x800, specular), 11 negative (0x8000, white quad INVDESTCOLOR / ZERO); flags 0x10000 / 0x20000 flip, 0x40000 inherit |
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

The columns OpenNeXAS reads (`GameProfile`, `src/profile.cpp`). The positions are relative to the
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
| 187 | 195 | 0x481d97 | control bar x |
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

**Message text** (text object type 1, ctor 0x468d30 from 0x4458d3): size group 2 of the window-type
table 0x57d288 (0x1c-byte entries, [2] the group), columns 432-435: CreateFontA cell 30 high, 22
wide (0x46781c), a row 30 + 8 below the last (0x46b916). The first row is column 122 below the
text box (0x4690a3); MessageLine (column 116) is 2 below each row's cell (0x46c660, 0x46c81f).

**Click wait** (object updated at 0x45ee80, drawn at 0x45efe0): while the game is in play
(0x632cec & 1), its sub-state (0x57eeec) is 4 (click wait), the window exists and the message is
finished, the icon fades in by 32/256 a frame and its animation (123, or 124 if the line was read
before) moves on a frame; otherwise it fades out by 32 on the frame it stopped. It is drawn at the
window + (126, 127). A line read before also gets the read mark (128) at the window + (129, 130)
with the window's opacity. @p (sub-state 8, 0x46b040) shows the ENTER mark (125) after the next
glyph, its alpha going 0 → 256 → 0 by 8 a frame.

**Auto / skip bar** (0x481820 / 0x4835d7): animation 191 / 193 at x 192 / 194; fully open its top
is column 12 less the frame's height (0x481cdc, 600 - 30), sliding up as it opens over (32 -
[0x632ac8]) / 2 frames. Its pin and close buttons are Button.dat rows 30-31 (skip 33-34), the speed
slider row 32 (35: x 130, y 15, width 175, knob animation 228), all placed from the bar.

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
  [0x632ac8] is メニューの演出速度 (Button.dat row 95), 16.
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
kept in 0..max (0x465320). Config clicks play nothing; a key assignment plays SystemSE_Select.

**Confirmation window** (CCheckWindow, ctor 0x459c60, update 0x45a090; `ConfirmWindow` in
game_ui.cpp): type 0 save, 1 load, 2 move a save, 3 delete one, 4 defaults, 5 / 6 previous / next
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

**Save list** (`SaveScreen` in game_ui.cpp draws what is below; open items are listed under
"Not from the exe yet"):
- CSaveBar (0x482450, [0x64a364]; made at start, 0x44e9d9, and closed while a system screen is open,
  so the save list shows the scroll bar instead, see "Scroll bar"): animation column 188 (33,
  SaveBar.png 30 × 600, all transparent) at x 800 -
  30 × its counter (0 → 1 over (32 - [0x632ac8]) / 2 frames), alpha × the counter (0x482760). In
  play it opens while the pointer is in the screen's right 30 px (column 42) and closes otherwise
  unless pinned (+0x100). Buttons: Button.dat 14 up (animation 111) at y 0, 25 down (112) at 535,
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
- Draw (0x460ca0): box animation column 203 (42, empty) or 204 (43, saved; 770 × 50), then the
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
  slot's panel, a help-chip box (columns 251-259, animations 86-94, drawn by 0x45dc40 with the
  right and bottom pieces one middle piece in from the edge) column 41 (340) wide and 110 high (140
  with column 40 set). 0x45e3d0 places a box of w × h about the item by an anchor: 0 / 1 centred
  above / below, 2 / 3 left / right of it and centred, 4 / 5 left-aligned above / below, 6 / 7
  right-aligned above / below, 2 px off the item; 0 / 1 keep 8 px inside the screen's width, 2-7
  inside its height. Items 1-5 use 7, items 6-10 use 6, the save bar's items 2. It fades in on a
  counter of mode 2 (steps 8, 7, … 1 of 36, 0x45f6ee). Inside (0x45fae0, 0x45f840, column 40 = 0):
  the 133 × 100 thumbnail (columns 38 / 39) at (6, 5), or NoData (column 228 = 67) for an empty
  slot; the comment (type 0x200 → group 14, columns 480-483: 16 × 21; 16 × column 229 / 4 = 176
  wide, in the slot's FontColor or colour 7) at (150, 21), the date ("@c%d/%02d/%02d
  %02d:%02d:%02d", colour 8) at (145, 81); an empty slot 「<<　ＮＯ　ＤＡＴＡ　>>」 (type 0x20,
  colour 9) at (145, 50). Outside the save menu (the save bar in play) an empty slot's text sits
  at (145, 13) under the help 「■左クリックでセーブ / 右クリックでロード / ホイールでデータ保護」
  (or the A / B / C button version, [0x57eecb]) in colour 10 at (145, 41).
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
skip 8, text 16, volumes and opacity 32, 句読点 wait on, right click / wheel / B / C / CTRL /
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
`ScrollBar` in game.h / game_ui.cpp; one at a time, [0x64116c]): made with (total, shown, pos)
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

## Scripts

See the comments in `src/script.cpp` (container and opcodes) and `src/script_vm.cpp` (each
builtin's case names the exe handler it follows). Times are 1/100 s: the exe converts them ×3/5
to frames at 60 fps, × (32 - speed) / 16.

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

0x00e PlayMovie(file, volume, ?) plays `Movie\<file>`: MPEG-1 system streams (Opening.mpg 1280 ×
720, 29.97 fps, MPEG-1 Layer II sound). The script waits (0x8000) until it ends or is skipped.

## Transitions

Each transition builtin creates one class (`tools\re\classes.py <exe> <id>…`); its vtable entry 1
draws it. Opening ones clear the curtain flag 0x6311b8, closing ones set it and the colour
0x632160. All take a picture of the screen when they start (texture +0x3c) and draw only that
picture, over the curtain colour, until they end.

| Builtins | Class (vtable) | Draw |
|---|---|---|
| 0x0ba-0x0bd, 0x0c3, 0x0c4 | CFade (0x556824) | 0x495b60 |
| 0x0c0 | CCrossFade (0x556674) | 0x4949b0 |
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
0x47e760, then the other groups over that picture (0x47d95e): 0x10 (the message window 0x468774,
its lines 0x46857a) moved by the screen shake, 0x20 not moved, 0x08 moved by the camera
(+0xe4 … +0xf8).

| Sprite | Order |
|---|---|
| background (0x431810, base constructor 0x470dbf) | 1 |
| image layer n (0x044 / 0x045, 0x47f70d → 0x47fbc0) | n + 104019 with flag 0x80, + 103019 with 0x02, + 102002 with 0x40, + 101002 with 0x01, else n + 2 |
| stand in slot s (0x4217b2, every frame 0x421c44) | min(999 - depth, 999) × 100 + s + 1002 |
| message window (0x46877e) | 103011 |

So a layer without flag 1 is under the stands and one with it over them, both under the window.
The flags pick the group at 0x47208b: 0x80 → 0x20, 0x02 → 0x10, 0x40 → 0x08, 0x20 → 0x04, else
0x02. マジこい！ uses 0, 0x01, 0x400 and 0x401 on its layers, and 0x49 once (System.bin function
8, through 0x06d). 0x081's pair is added to the sprite's position (0x4737ca).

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
The sprite is drawn with that flag at the value (0x473cc0 → surface +0x30 → +0x2c; flags
0x10000000 / 0x20000000 from +0x154 mirror it). The Direct3D draw (0x5177c0, SetTexture /
ALPHABLENDENABLE / SRCBLEND / DESTBLEND at 0x5169e0, alpha argument and operation at 0x516940):
0x80 SRCALPHA / INVSRCALPHA at v; 0x10 blending off, colour × v; 0x20 blending off, then an
untextured white quad at alpha v; 0x100 SRCALPHA / ONE at v (min 255); 0x100000 the 0x80 draw,
then the 0x100 one. マジこい！ uses 2 and 4 to flash buttons (CharSelect.bin, System.bin function
4) and 6 to fade stands out (7 calls). The player draws them in `GameCanvas.DrawSprite` (aux).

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

## Not from the exe yet

Measured against screenshots of the original, or not understood; each is a task:

- The name of the speaker: `SpeakerDX/DY` (168, 12 from the window) in `game.cpp`. The original
  shows the name in some places only; to be tested.
- Where the glyphs sit inside the 30 px cell (`GlyphTop` 2): the exe places each
  GetGlyphOutline bitmap by its own metrics.
- A choice: whether the VM goes on at the click or after the items have faded out (it goes on at
  the click here; the items keep fading); the line the exe adds to the backlog for it (0x43b530
  with "＞", 0x4641b4).
- The backlog text's own fade: the text object (type 0x10) draws itself; the player gives it the
  entry's fade. @s sizes in the backlog text (the history keeps the plain text). The wheel
  closing the backlog at its bottom: 0x42edd0 only scrolls (the in-play wheel handlers at
  0x427371-0x42817d are not read).
- A message shown with no window (0x43ab88): the player draws its text at (20, 200) without
  the click-wait icon, read mark or name; what the exe draws there besides the text is not read.
- The config menu: the interface speed (row 95) stays 16; buttons 89, 129, 135 / 136 (font type)
  and the colour defaults; a slider grabbed with the keyboard (+0xec = 2: its arrows, columns 4
  and 5, 16 px out at the pulse); defaults read from System.dat columns are kept as マジこい！'s
  values in `Settings`. The extras (CExtraMode, ctor 0x488870) and the CG gallery in
  `game_ui.cpp` are stand-ins.
- Whether the D3D draw clamps an alpha of 256 with blit 0x80: 0x5177c0 builds the vertex colour
  as alpha << 24 | 0xffffff, which would make 256 transparent; the player draws 256 as opaque.
- The save list: editing a comment (mode 3, CSaveEditBox, a Windows dialog); protected slots
  ([0x632608], "このデータは保護されています"); the panel when the pointer leaves it (state 6 of a
  mode-2 counter that has run out of steps never reaches 0; the player drops it at once); the
  outline of its texts (window-type field 4: 6 or 1); the comment's colour from the slot's
  FontColor (+0xd418 / +0xd588: saves do not keep it, colour 7 is used); the save bar in play
  (opening by the right edge, pinning, the panel's help text, saving with a click there);
  autosaves are not written, so rows 100-119 stay empty; "119 rows" is the scroll bar's argument
  at 0x4396a5, read as the row count.
- The info line (CInfoMessage, 0x43b3f0, bottom left, Button.dat 80): the player shows the exe's
  texts with its own status line.
- The confirmations' system voice: types 0-3 play SystemVoice<mascot>12 (0x4095d0 with line 11)
  when a mascot character is chosen ([0x6329b8]); not done.
- The bars' slide-in.
- The hover callback (System.bin function 4).
- The fade-in time of 0x180 PlayBgm is taken in 1/100 s like the fades read in the exe (0x182
  0x41c8d0, 0x184 0x41c940, 0x177 0x4204d0); the BGM constructor's own conversion is not traced.
- The draw groups (see "Draw order"): every sprite is drawn in the one pass. A 0x40 layer (the
  title buttons, System.bin function 2 → 8, flags 0x49) belongs in the second pass at (0x57eed4,
  0x57eed8) minus +0xe4 / +0xe8 (camera parallax off with flag 8); those offsets come from
  0x427310 (bits 0x1000 / 0x2000), and where the transitions' group 1 is drawn is not read.
- 0x139 (slot, time, interval, z, b, mode, p %, q %, r %, queued, wait; one call, ACT_B #110)
  leaves copies of the stand behind: sprite 0x4782f0 sets +0x4e0 interval (frames), +0x4e4 (I3),
  +0x508 (I4), +0x4e8 the mode's blit flag, counters +0x4ec / +0x50c / +0x528 to p / q / r ×
  256 / 100; every interval frames while +0x4ec is above 0 the update (0x473179) makes a sprite
  with flags | 0x20 at order +0x4e4 + own order - 1 (ctor 0x470e30 / 0x4716c0). How the copies
  move and fade (their own update) is not read, so 0x139 only waits its time.
- A sprite wave's (0x05c / 0x134) save is not kept, and its rows are cut before the sprite's own
  scale and turn.
- 0x102's effect (+0x2d8 below 256, with +0x2f4, +0x310, angle +0x32c) is not read: マジこい！'s
  only call, (50, 0, 0), sets +0x2d8 to 256, which draws nothing (0x103 with all its arguments
  is never called).
- 0x064 / 0x13a: the exe's Direct3D draw (0x5177c0) takes only the opacity v as alpha for
  0x80 / 0x20 / 0x100 / 0x100000 (texture stage alpha = diffuse), where the player keeps the
  picture's own alpha as well; 0x200 (subtract) and 0 (copy) are drawn as 0x80.
- The depth counter's own animation (sprite 0x4771e0) is not driven by any builtin found.
- Whether Direct3D's default culling hides a picture turned past 90° is not read, so it is drawn
  mirrored. The screen's roll counter (+0x284) is not driven by any builtin マジこい！ calls.
- 0x065 / 0x13b / 0x130 with `queued` set start after the sprite's queued actions (0x479320);
  マジこい！ never sets it, and OpenNeXAS starts them at once.
